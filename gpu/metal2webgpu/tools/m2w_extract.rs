// Built as an example of AirWgsl (AGPL-3.0): copy into AirWgsl/examples/ (see ../README.md).
//! (metal2webgpu survey, not part of AirWgsl) Extract the AIR modules of a list of metallibs into the corpus layout
//! wgsl_gate reads (OUT/system/modules.tsv, OUT/system/bitcode/<sha256>.bc), and list every air.* name the modules'
//! IR uses (OUT/names.txt) for an intrinsic table.
//!
//! Usage: `m2w_extract METALLIBS.txt OUT_DIR`
use std::collections::BTreeSet;
use std::fmt::Write as _;
use std::io::Write as _;


/// A content key for the module file name (the gate only needs a unique name; sha256 is private to the crate).
fn key(m: &[u8]) -> String {
    use std::hash::{Hash, Hasher};
    let mut a = std::collections::hash_map::DefaultHasher::new();
    let mut b = std::collections::hash_map::DefaultHasher::new();
    m.hash(&mut a);
    0x5eedu64.hash(&mut b);
    m.hash(&mut b);
    format!("{:016x}{:016x}", a.finish(), b.finish())
}

fn main() {
    let a: Vec<String> = std::env::args().collect();
    let list = std::fs::read_to_string(&a[1]).unwrap();
    let out = std::path::PathBuf::from(&a[2]);
    std::fs::create_dir_all(out.join("system/bitcode")).unwrap();
    let mut tsv = String::from("#path\tlocation\tentry\ttype\tmodule_sha256\toffset\tsize\n");
    let mut names = BTreeSet::new();
    let (mut libs, mut funcs, mut mods) = (0, 0, BTreeSet::new());
    for path in list.lines().filter(|l| !l.is_empty()) {
        let Ok(data) = std::fs::read(path) else { continue };
        let found: Vec<(usize, airwgsl::mtlb::Metallib)> = match airwgsl::parse_metallib(&data) {
            Ok(m) => vec![(0, m)],
            Err(_) => airwgsl::mtlb::embedded_metallibs(&data, &[]),
        };
        for (at, lib) in found {
            libs += 1;
            for f in &lib.functions {
                let Some(m) = f.module else { continue };
                if f.alias_of.is_some() {
                    continue;
                }
                let sha = key(m);
                funcs += 1;
                let _ = writeln!(tsv, "{}\t{}\t{}\t{}\t{}\t0\t{}", path, at, f.name, f.function_type, sha, m.len());
                if mods.insert(sha.clone()) {
                    let p = out.join("system/bitcode").join(format!("{}.bc", sha));
                    std::fs::write(&p, m).unwrap();
                    if let Ok(md) = airwgsl::parse_bitcode(m) {
                        let text = airwgsl::ir::print::print_module(&md);
                        for (i, _) in text.match_indices("air.") {
                            let s = &text[i..];
                            let n: String = s.chars().take_while(|c| c.is_ascii_alphanumeric() || *c == '_' || *c == '.').collect();
                            names.insert(n.trim_end_matches('.').to_string());
                        }
                    }
                }
            }
        }
    }
    std::fs::write(out.join("system/modules.tsv"), tsv).unwrap();
    let mut f = std::fs::File::create(out.join("names.txt")).unwrap();
    for n in &names {
        writeln!(f, "{}", n).unwrap();
    }
    eprintln!("{} libraries, {} functions, {} distinct modules, {} air.* names", libs, funcs, mods.len(), names.len());
}
