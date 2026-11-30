//! The intrinsic table: the `air.*` names of the target's Metal compiler, each with its family, and each family with
//! its decision. The compiler names the family of every `air.*` construct it refuses (`src/wgsl/tracked.rs`), so every
//! build reads the table. It is not part of the repository: the user supplies it, and `AIRWGSL_INTRINSICS` names its
//! path. The build fails when the variable is missing or the file holds no families or functions.
//!
//! The table is TOML. The compiler reads these arrays of tables, each field a quoted string on a `key = "value"` line:
//!
//! - `[[family]]`: `id`, `decision` (`native`, `numerics`, `lowering`, `emulation`, `metadata`, `refusal`,
//!   `device-unsupported` or `not-from-msl`) and, for a family a package lowers, `owner`;
//! - `[[function]]`: `name`, an `air.*` function of the compiler's tables without its type suffixes, and `family`;
//! - `[[name]]`: `name`, any other `air.*` name (metadata strings, named metadata, the compiler's other strings), and
//!   `family`.
//!
//! `tables/check.py` checks the rest of its grammar (`[grammar]`, `[[domain]]`, the functions' `slots` and `air`
//! versions, the names' `kind` and `sources`).
//!
//! The outputs Metal recorded for the numerics tests are not part of the repository either: `AIRWGSL_METAL_OUTPUTS`
//! names a directory holding `metal-pack.txt`, `metal-precise-special.txt` and `function-constants.txt`, as
//! tests/num/metal/pack.swift, special.swift and tests/canon/metal/function_constants.swift write them on the user's
//! Mac. When it is set the tests that compare with Metal are built to run (`cfg(airwgsl_metal_outputs)`); when it is
//! not they are ignored, saying why. A directory that lacks one of the files stops the build.
//!
//! `WEBMETAL_REFERENCE` names a run of WebMetal's reference harness (tests/reference) recorded on the user's Mac; the
//! tests that compare with its outputs are built to run with it (`cfg(airwgsl_metal_reference)`) and are ignored,
//! saying why, without it.
//!
//! The canonicalization tests' IR fixtures (tests/canon/ir/*.ll) are assembled here by the `llvm-as` of LLVM 21 that
//! `AIRWGSL_LLVM_AS` names, into `$OUT_DIR/canon-ir` (`cfg(airwgsl_llvm_as)`); without it those tests are ignored,
//! saying why. An `llvm-as` that fails stops the build.

use std::env;
use std::fs;

fn main() {
    println!("cargo:rerun-if-changed=build.rs");
    metal_outputs();
    metal_reference();
    canon_ir();
    println!("cargo:rerun-if-env-changed=AIRWGSL_INTRINSICS");
    let path = match env::var("AIRWGSL_INTRINSICS") {
        Ok(v) if !v.is_empty() => v,
        _ => panic!(
            "AIRWGSL_INTRINSICS is not set: the build needs the intrinsic table, a TOML file the user supplies (its \
             fields are described in build.rs). Set AIRWGSL_INTRINSICS to its path."
        ),
    };
    let file = fs::canonicalize(&path)
        .unwrap_or_else(|e| panic!("the intrinsic table {path} (AIRWGSL_INTRINSICS) cannot be opened: {e}"));
    println!("cargo:rerun-if-changed={}", file.display());
    let text = fs::read_to_string(&file)
        .unwrap_or_else(|e| panic!("the intrinsic table {path} (AIRWGSL_INTRINSICS) cannot be read: {e}"));
    for array in ["[[family]]", "[[function]]", "[[name]]"] {
        if !text.lines().any(|l| l.trim() == array) {
            panic!("the intrinsic table {path} (AIRWGSL_INTRINSICS) has no {array} rows");
        }
    }
    println!("cargo:rustc-env=AIRWGSL_INTRINSICS_FILE={}", file.display());
}

fn metal_outputs() {
    println!("cargo:rustc-check-cfg=cfg(airwgsl_metal_outputs)");
    println!("cargo:rerun-if-env-changed=AIRWGSL_METAL_OUTPUTS");
    let Ok(path) = env::var("AIRWGSL_METAL_OUTPUTS") else { return };
    if path.is_empty() {
        return;
    }
    let dir = fs::canonicalize(&path)
        .unwrap_or_else(|e| panic!("Metal's outputs {path} (AIRWGSL_METAL_OUTPUTS) cannot be opened: {e}"));
    for name in ["metal-pack.txt", "metal-precise-special.txt", "function-constants.txt"] {
        let file = dir.join(name);
        if !file.is_file() {
            panic!("Metal's outputs {path} (AIRWGSL_METAL_OUTPUTS) have no {name}");
        }
        println!("cargo:rerun-if-changed={}", file.display());
    }
    println!("cargo:rustc-cfg=airwgsl_metal_outputs");
    println!("cargo:rustc-env=AIRWGSL_METAL_OUTPUTS_DIR={}", dir.display());
}

fn canon_ir() {
    println!("cargo:rustc-check-cfg=cfg(airwgsl_llvm_as)");
    println!("cargo:rerun-if-env-changed=AIRWGSL_LLVM_AS");
    let Ok(llvm_as) = env::var("AIRWGSL_LLVM_AS") else { return };
    if llvm_as.is_empty() {
        return;
    }
    let src = std::path::Path::new(&env::var("CARGO_MANIFEST_DIR").unwrap()).join("tests/canon/ir");
    let out = std::path::Path::new(&env::var("OUT_DIR").unwrap()).join("canon-ir");
    fs::create_dir_all(&out).unwrap();
    println!("cargo:rerun-if-changed={}", src.display());
    let mut entries: Vec<_> = fs::read_dir(&src).unwrap().map(|e| e.unwrap().path()).collect();
    entries.sort();
    for ll in entries.iter().filter(|p| p.extension().is_some_and(|e| e == "ll")) {
        println!("cargo:rerun-if-changed={}", ll.display());
        let bc = out.join(ll.with_extension("bc").file_name().unwrap());
        // From the fixtures' directory with the file's own name, which the bitcode records as its source file name.
        let status = std::process::Command::new(&llvm_as)
            .current_dir(&src)
            .arg(ll.file_name().unwrap())
            .arg("-o")
            .arg(&bc)
            .status()
            .unwrap_or_else(|e| panic!("{llvm_as} (AIRWGSL_LLVM_AS) cannot be run: {e}"));
        if !status.success() {
            panic!("{llvm_as} (AIRWGSL_LLVM_AS) could not assemble {}: {status}", ll.display());
        }
    }
    println!("cargo:rustc-cfg=airwgsl_llvm_as");
    println!("cargo:rustc-env=AIRWGSL_CANON_IR_DIR={}", out.display());
}

fn metal_reference() {
    println!("cargo:rustc-check-cfg=cfg(airwgsl_metal_reference)");
    println!("cargo:rerun-if-env-changed=WEBMETAL_REFERENCE");
    let Ok(path) = env::var("WEBMETAL_REFERENCE") else { return };
    if path.is_empty() {
        return;
    }
    let dir = fs::canonicalize(&path)
        .unwrap_or_else(|e| panic!("Metal's reference outputs {path} (WEBMETAL_REFERENCE) cannot be opened: {e}"));
    if !dir.join("release").is_dir() {
        panic!("Metal's reference outputs {path} (WEBMETAL_REFERENCE) have no release directory");
    }
    println!("cargo:rerun-if-changed={}", dir.display());
    println!("cargo:rustc-cfg=airwgsl_metal_reference");
    println!("cargo:rustc-env=AIRWGSL_METAL_REFERENCE_DIR={}", dir.display());
}
