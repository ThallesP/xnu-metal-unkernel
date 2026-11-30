# AirWgsl

AirWgsl compiles Metal shaders to WGSL. Its input is AIR, the LLVM bitcode a
Metal library stores for each function, and its output is WGSL for WebGPU,
with what a WebGPU pipeline needs to use it.

It is the shader compiler of
[WebMetal](https://github.com/BrowserPorts/WebMetal), which implements Metal
on WebGPU.

- Used by: [WebMetal](https://github.com/BrowserPorts/WebMetal), as a pinned
  dependency of its host executor
- Also a submodule of:
  [unixnu-gex](https://github.com/BrowserPorts/unixnu-gex), at
  `third_party/AirWgsl`, and
  [UniXNU](https://github.com/BrowserPorts/UniXNU) (branch `webmetal`), at
  `kits/AirWgsl`

## What it does

`compile` is the only entry point. It takes a pipeline's AIR modules and the
state that changes the generated code, and returns:

- the WGSL
- the binding layout the executor builds
- the pass structure
- reflection
- the WebGPU features and limits the result needs

Its only failure is a `Refusal`. There is no fallback path and no best-effort
mode: a shader that cannot be translated exactly is refused, with the
construct named.

The crate also reads the containers: `parse_metallib` reads a Metal library
and `parse_bitcode` an LLVM bitcode module. It has no dependencies, and it
builds for native targets and for wasm32 alike.

## Layout

| path | what it is |
|------|------------|
| `src/` | the `airwgsl` crate: the bitcode reader, the AIR metadata decoder, the passes, an interpreter, and the WGSL writer. `src/api.rs` is the compiler's interface |
| `examples/` | the tools and checks, each with its usage in its header. `airdis FILE` prints a bitcode module in LLVM's textual form |
| `corpus/` | scripts that generate a corpus of Metal shaders and compile it with Xcode's Metal compiler, and that survey a corpus of your own system's shaders |
| `tables/` | the specification tables (numerics), each row with its source, the scripts that take the measurements their rows may cite (`tables/measure/`), and `check.py`, which verifies them and, when you supply the intrinsic table, its grammar |
| `tests/` | the tests, by area |
| `tools/` | `extract-system-metallibs.py`, `gen-llvm-intrinsics.py`, which writes `src/bitcode/llvm_intrinsics.rs` from LLVM's intrinsic tables, and `metal-reflection/`, which compares the crate's reflection with real Metal's |

## Building

The compiler names the family of every `air.*` construct it refuses, from
the intrinsic table: the `air.*` names of the target's Metal compiler and
their families. That table is taken from Apple's compiler, so it is not part
of the repository. You supply it, and `AIRWGSL_INTRINSICS` names it;
`build.rs` describes its fields. The build fails without it.

AirWgsl is one Cargo package:

```sh
AIRWGSL_INTRINSICS=<intrinsics.toml> cargo build --release
```

Building the corpus needs a Mac with Xcode's Metal toolchain.

What real Metal returned or reported on a Mac is not part of the repository
either; you record it on your own Mac and name where it is:

- `AIRWGSL_METAL_OUTPUTS`: a directory with `metal-pack.txt`,
  `metal-precise-special.txt` and `function-constants.txt`, as
  `tests/num/metal/pack.swift`, `special.swift` and
  `tests/canon/metal/function_constants.swift` write them, for the tests that
  compare with Metal. It is read when the crate is built. Without it those
  tests are ignored, and the reason names the variable.
- `WEBMETAL_REFERENCE`: a run of WebMetal's reference harness
  (`tests/reference`, `wmref run --out RUN`), for the tests that replay its
  cases and compare with what Metal recorded.
- `AIRWGSL_MEASUREMENTS` (or `tables/check.py --measurements`): a directory of
  the measurement records the scripts in `tables/measure/` write. Without it
  `check.py` reports the citations of measurements as skipped.

The canonicalization tests assemble their IR fixtures (`tests/canon/ir/*.ll`)
when the crate is built, with the `llvm-as` of LLVM 21 that `AIRWGSL_LLVM_AS`
names; without it those tests are ignored, saying so.

Four generated files are committed, because their generators are Python
scripts a Cargo build does not assume, and one needs LLVM's headers and
another fetched, pinned specifications: `src/bitcode/llvm_intrinsics.rs`
(`tools/gen-llvm-intrinsics.py`, from LLVM 21.1.8's `IntrinsicEnums.inc` and
`IntrinsicImpl.inc`), `src/num/wgsl/srgb.wgsl` (`src/num/gen_srgb.py`) and
`src/num/wgsl/xfconst.wgsl` (`src/num/gen_consts.py`), both computed exactly
from their definitions, and `tables/numerics.toml`
(`tables/gen/gen_numerics.py --cache DIR`, from the pinned MSL and WGSL
specifications). Running a generator again gives the committed bytes.

## Making the inputs

The scripts below make the inputs from your own root file system and your own
Mac. Each takes `--help`. They were checked on iPadOS 17.7.11 (21H461) and
macOS 27.0.1. Their outputs go where you tell them, or by default to paths
Git ignores. They need Python 3.11 or newer; the root-reading ones need
LLVM 21's `llvm-dis` (`--llvm-dis` or `LLVM_DIS`) and the `ipsw` tool.

- `tools/extract-system-metallibs.py ROOT OUT`: every AIR module of the root,
  with `index.tsv`, `units.tsv` and `modules.tsv`.
- `tables/gen/survey_corpus.py --index OUT --llvm-dis PATH --out CACHE/survey-root.json`:
  the survey of that corpus.
- `tables/gen/frontend_names.py --root ROOT --build LABEL --ipsw PATH --cache CACHE --out CACHE/frontend-names.json`:
  the compiler's images and their `air.*` strings. `LABEL` names the build
  (for example `"iPadOS 17.7.11 (21H461)"`).
- `tables/measure/air_grammar.py --cache CACHE`: the compiler's AIR function
  tables (`CACHE/air-functions.json`) and the record
  `tables/measure/air_grammar.toml`.
- `tables/measure/air_probe.py --llvm-dis PATH --work DIR`: which `air.*`
  functions your Metal front end emits (`tables/measure/air_probe.toml`).
  `reflect_private.swift` and `stage_mac.swift` there write the other
  records; `tests/num/metal/pack.swift` and `special.swift` write Metal's
  outputs for `AIRWGSL_METAL_OUTPUTS`.
- `corpus/generate.py`, `corpus/build.py`, `corpus/survey.py` and
  `tables/gen/generated_names.py --build DIR --out CACHE/generated-names.json`:
  the generated corpus and its names.
- `tables/gen/gen_intrinsics.py --cache CACHE --questions FILE`: the intrinsic
  table, by default `tables/intrinsics.toml`, for `AIRWGSL_INTRINSICS`. The
  questions file holds the `[[question]]` rows the table carries.
- `corpus/pipeline.py ROOT OUT` runs the corpus steps in one go, and
  `corpus/families.py` and `corpus/coverage.py` report how the generated
  corpus covers the compiler's families.

## Using it

Add the crate to a Cargo project and call `airwgsl::compile`. WebMetal's host
executor is the user it was written for: it hands over the AIR modules a
guest registered and the pipeline's state, and builds its WebGPU pipelines
from what comes back.

## Licence

GNU Affero General Public License, version 3 only (`LICENSE`). `NOTICE` lists
the code adapted from other projects and their licences: the LLVM Project,
and the Microsoft D3D11 fixed function tessellator reference, by way of Mesa.

## Contributing

This repository takes no pull requests and no issues. Both are turned off
for the BrowserPorts organisation.
