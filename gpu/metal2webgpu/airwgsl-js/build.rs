//! What this module is built from, as a number in it (m2w_source): the AirWgsl commit, its patches and src/lib.rs.
//! source-id.mjs computes the same from the checkout, so a module older than the patches is told.
use std::{fs, path::Path};

fn main() {
    let dir = std::env::var("CARGO_MANIFEST_DIR").unwrap();
    let dir = Path::new(&dir);
    let mut files: Vec<_> = fs::read_dir(dir.join("../patches/airwgsl")).expect("patches/airwgsl")
        .map(|e| e.unwrap().path()).filter(|p| p.extension().is_some_and(|x| x == "patch")).collect();
    files.sort();
    files.push(dir.join("src/lib.rs"));
    let mut h: u64 = 0xcbf2_9ce4_8422_2325;   // FNV-1a
    let mut add = |b: &[u8]| for &x in b { h = (h ^ u64::from(x)).wrapping_mul(0x100_0000_01b3); };
    let sh = fs::read_to_string(dir.join("source.sh")).expect("source.sh");
    let rev = sh.lines().find_map(|l| l.strip_prefix("AIRWGSL_REV=")).expect("AIRWGSL_REV");
    add(rev.split_whitespace().next().unwrap().as_bytes());
    for f in &files {
        println!("cargo:rerun-if-changed={}", f.display());
        add(&fs::read(f).unwrap());
    }
    println!("cargo:rerun-if-changed={}", dir.join("source.sh").display());
    println!("cargo:rustc-env=AIRWGSL_JS_SOURCE={h:016x}");
}
