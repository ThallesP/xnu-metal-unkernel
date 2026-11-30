// Built as an example of AirWgsl (third_party/AirWgsl; AGPL-3.0-only as built): scan.sh copies it into the patched tree.
//! Every function of a list of metallibs, translated on its own (function constants zero, no bindings), counted by what it is
//! refused for. A pipeline's stages and the functions linked into stages (visible ones) are counted apart: a visible
//! function is translated as part of the stages that call it, not by itself; it is read, canonicalized and decoded here.
//!
//! Usage: `scan METALLIBS.txt OUT.tsv [THREADS] [FUNCTIONS.tsv]`   (AW_FEATURES, AW_WGSL: the host's features and WGSL language features, comma separated;
//! AW_NAMES: a file for every air.* name the modules use, for tools/intrinsics_table.py)
use airwgsl::HostCaps;
use airwgsl::wgsl::{self, hooks, tracked};
use std::collections::{BTreeMap, HashSet};
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::sync::Mutex;
use std::sync::atomic::{AtomicUsize, Ordering};

static NAMES: Mutex<std::collections::BTreeSet<String>> = Mutex::new(std::collections::BTreeSet::new());

fn key(m: &[u8]) -> u64 {
    use std::hash::{Hash, Hasher};
    let mut a = std::collections::hash_map::DefaultHasher::new();
    m.hash(&mut a);
    a.finish()
}

fn zero_constants(air: &airwgsl::air::AirModule) -> Vec<airwgsl::api::FunctionConstant> {
    let Ok(dl) = airwgsl::ir::layout::DataLayout::parse(&air.ir.datalayout) else { return Vec::new() };
    air.function_constants
        .iter()
        .map(|c| airwgsl::api::FunctionConstant {
            index: c.index as u64,
            name: None,
            data_type: airwgsl::passes::specialize::data_type(&c.type_name).unwrap_or(0),
            value: vec![0; dl.store_size(&air.ir.types, air.ir.globals[c.global as usize].value_type).unwrap_or(0) as usize],
        })
        .collect()
}

/// (kind of function, "ok" or the tracked item, a hash of its WGSL)
fn one(bc: &[u8], name: &str, rules: &hooks::Rules, host: &HostCaps) -> (&'static str, String, u64) {
    let (k, w, src) = translate(bc, name, rules, host);
    (k, w, if src.is_empty() { 0 } else { key(src.as_bytes()) })
}

fn translate(bc: &[u8], name: &str, rules: &hooks::Rules, host: &HostCaps) -> (&'static str, String, String) {
    let item = |r: &airwgsl::Refusal| tracked::item_of(r).map(|(n, i)| format!("{:?}:{}", n, i).to_lowercase()).unwrap_or_else(|| "untracked".into());
    let m = match airwgsl::parse_bitcode(bc) {
        Ok(m) => {
            if std::env::var_os("AW_NAMES").is_some() {
                let text = airwgsl::ir::print::print_module(&m);
                let mut names = NAMES.lock().unwrap();
                for (i, _) in text.match_indices("air.") {
                    let n: String = text[i..].chars().take_while(|c| c.is_ascii_alphanumeric() || *c == '_' || *c == '.').collect();
                    names.insert(n.trim_end_matches('.').to_string());
                }
            }
            m
        }
        Err(e) => return ("unread", format!("bitcode: {}", e.to_string().chars().take(50).collect::<String>()), String::new()),
    };
    let air = match airwgsl::air::AirModule::decode(m) {
        Ok(a) => a,
        Err(r) => return ("unread", item(&tracked::name_item(r)), String::new()),
    };
    let Some(fi) = air.ir.function_by_name(name).map(|f| f as u32).or(if air.entry_points.len() == 1 { Some(air.entry_points[0].function) } else { None }) else {
        return ("library", "ok".into(), String::new());
    };
    let Some(e) = air.entry_points.iter().find(|e| e.function == fi) else { return ("library", "ok".into(), String::new()) };
    let kind = match e.stage.function_type() {
        1 => "vertex",
        2 => "fragment",
        3 => "kernel",
        5 => "visible",
        6 => "intersection",
        _ => "mesh/object",
    };
    if kind == "visible" {
        return (kind, "ok".into(), String::new());
    }
    // calls through function tables, of which none is linked here: the rest of the function is what is measured
    let mut air = air.clone();
    if airwgsl::passes::tables::used(&air.ir) {
        airwgsl::passes::tables::lower(&mut air.ir, &[]);
    }
    let made = || wgsl::canonical_input(&air, &[], &e.name, e.stage.function_type(), &zero_constants(&air));
    let mut inp = match made() {
        Ok(i) => i,
        Err(r) => return (kind, item(&tracked::name_item(r)), String::new()),
    };
    // argument buffers: the handles as arguments, two elements of an array indexed at run time
    let paths = match wgsl::flatten_arguments(&mut inp, &[]) {
        Ok(p) => p,
        Err(r) => return (kind, item(&r), String::new()),
    };
    if paths.iter().any(|p| !p.array.is_empty()) {
        let buffers = paths.iter().filter(|p| !p.array.is_empty()).map(|p| airwgsl::api::BufferSlot { index: p.slot as u64 + 1, alias_group: None, also_vertex_or_index_buffer: false }).collect();
        let b = airwgsl::api::StageBindings { stage: inp.stage, buffers, textures: vec![], samplers: vec![], argument_buffers: vec![] };
        let Ok(i) = made() else { unreachable!() };
        inp = i;
        if let Err(r) = wgsl::flatten_arguments(&mut inp, &[b]) {
            return (kind, item(&r), String::new());
        }
    }
    match wgsl::compile_entry(&inp, host, rules, [64, 1, 1], &[4096; 31]) {
        Ok((src, _)) => {
            let mut caps = naga::valid::Capabilities::default() | naga::valid::Capabilities::SHADER_FLOAT16_IN_FLOAT32;
            if src.contains("enable f16;") {
                caps |= naga::valid::Capabilities::SHADER_FLOAT16;
            }
            // (naga's WGSL has the subgroup functions without their directives, and no subgroupElect)
            let text: String = src.lines().filter(|l| !l.starts_with("enable subgroups") && !l.contains("subgroup_uniformity")).map(|l| format!("{l}\n")).collect::<String>().replace("subgroupElect()", "subgroupAll(true)");
            caps |= naga::valid::Capabilities::SUBGROUP | naga::valid::Capabilities::SUBGROUP_BARRIER;
            match naga::front::wgsl::parse_str(&text) {
                Ok(m) if naga::valid::Validator::new(naga::valid::ValidationFlags::all(), caps).validate(&m).is_ok() => (kind, "ok".into(), src),
                _ => (kind, "naga-rejected".into(), String::new()),
            }
        }
        Err(r) => (kind, item(&r), String::new()),
    }
}

fn main() {
    let a: Vec<String> = std::env::args().collect();
    let list: Vec<String> = std::fs::read_to_string(&a[1]).unwrap().lines().filter(|l| !l.is_empty()).map(String::from).collect();
    let threads: usize = a.get(3).and_then(|s| s.parse().ok()).unwrap_or(4);
    let (next, seen) = (AtomicUsize::new(0), Mutex::new(HashSet::new()));
    let counts: Mutex<BTreeMap<(&'static str, String), (u64, String)>> = Mutex::new(BTreeMap::new());
    let each = Mutex::new(Vec::new());
    std::panic::set_hook(Box::new(|_| {}));
    std::thread::scope(|s| {
        for _ in 0..threads {
            s.spawn(|| {
                let rules = hooks::registered();
                let mut host = HostCaps::default();
                for f in std::env::var("AW_FEATURES").unwrap_or_else(|_| "shader-f16".into()).split(',') {
                    host.features.insert(f.into());
                }
                for f in std::env::var("AW_WGSL").unwrap_or_default().split(',') {
                    host.wgsl_language_features.insert(f.into());
                }
                loop {
                    let k = next.fetch_add(1, Ordering::Relaxed);
                    let Some(path) = list.get(k) else { break };
                    let Ok(data) = std::fs::read(path) else { continue };
                    let libs: Vec<airwgsl::mtlb::Metallib> = match airwgsl::parse_metallib(&data) {
                        Ok(m) => vec![m],
                        Err(_) => airwgsl::mtlb::embedded_metallibs(&data, &[]).into_iter().map(|(_, l)| l).collect(),
                    };
                    let short = path.rsplit('/').find(|p| p.contains('.')).unwrap_or(path);
                    let lib = path.split('/').find(|p| p.ends_with(".framework")).unwrap_or(short).replace(".framework", "");
                    if libs.is_empty() {
                        *counts.lock().unwrap().entry(("metallib", "unread".into())).or_insert((0, lib.clone())) = (1, lib.clone());
                    }
                    for l in &libs {
                        for f in &l.functions {
                            let Some(m) = f.module else { continue };
                            if f.alias_of.is_some() || !seen.lock().unwrap().insert((key(m), f.name.clone())) {
                                continue;
                            }
                            let (kind, what, wgsl) = catch_unwind(AssertUnwindSafe(|| one(m, &f.name, &rules, &host))).unwrap_or(("crash", "crash".into(), 0));
                            let mut c = counts.lock().unwrap();
                            let e = c.entry((kind, what.clone())).or_insert((0, format!("{}:{}", lib, f.name)));
                            e.0 += 1;
                            drop(c);
                            if a.len() > 4 {
                                each.lock().unwrap().push(format!("{}\t{}\t{}\t{}\t{:016x}", lib, f.name, kind, what, wgsl));
                            }
                        }
                    }
                }
            });
        }
    });
    let mut out = String::from("#kind\tresult\tfunctions\texample\n");
    for ((k, w), (n, e)) in counts.lock().unwrap().iter() {
        out += &format!("{}\t{}\t{}\t{}\n", k, w, n, e);
    }
    std::fs::write(&a[2], out).unwrap();
    if let Ok(p) = std::env::var("AW_NAMES") {
        let v: Vec<String> = NAMES.lock().unwrap().iter().cloned().collect();
        std::fs::write(p, v.join("\n") + "\n").unwrap();
    }
    if let Some(p) = a.get(4) {
        let mut v = each.lock().unwrap().clone();
        v.sort();
        std::fs::write(p, v.join("\n") + "\n").unwrap();
    }
}
