use std::{env, fs, path::PathBuf};

fn main() {
    let root = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap()).join("../..");
    println!("cargo:rerun-if-env-changed=FMDB_SIMULATOR_SOURCE");
    let source = env::var_os("FMDB_SIMULATOR_SOURCE")
        .map(PathBuf::from)
        .unwrap_or_else(|| root.join("vendor/simulator/upstream"))
        .join("src");
    let adapter = root.join("vendor/simulator/adapter");
    let output = PathBuf::from(env::var("OUT_DIR").unwrap()).join("simulator");
    fs::create_dir_all(&output).unwrap();
    println!("cargo:rerun-if-changed={}", source.display());
    println!("cargo:rerun-if-changed={}", adapter.display());
    let mut build = cc::Build::new();
    build
        .cpp(true)
        .std("c++17")
        .include(&output)
        .include(&adapter);
    for entry in fs::read_dir(source).expect("vendored simulator sources are required") {
        let path = entry.unwrap().path();
        let name = path.file_name().unwrap();
        let dest = output.join(name);
        let patch_source = match name.to_str() {
            Some("simulator.h") => Some(include_str!("../../vendor/simulator/adapter/hooks.patch")),
            Some("simulator.cpp") => Some(include_str!(
                "../../vendor/simulator/adapter/piston-move.patch"
            )),
            _ => None,
        };
        if let Some(patch_source) = patch_source {
            let patch = diffy::Patch::from_str(patch_source).expect("valid simulator hook patch");
            let original = fs::read_to_string(&path).unwrap().replace("\r\n", "\n");
            fs::write(
                &dest,
                diffy::apply(&original, &patch)
                    .expect("simulator adapter patch no longer applies; review upstream changes"),
            )
            .unwrap();
        } else {
            fs::copy(&path, &dest).unwrap();
        }
        if path.extension().is_some_and(|x| x == "cpp") && name != "main.cpp" {
            build.file(dest);
        }
    }
    build.file(adapter.join("adapter.cpp"));
    build.flag_if_supported("/utf-8");
    build.flag_if_supported("-Wno-unused-parameter");
    build.compile("fmdb_simulator");

    // MC26.3/Core_tnt engine: fmdb's C entry point includes the engine's own sources unchanged. The engine is GCC/POSIX C
    // (statement expressions, strtok_r, clock_gettime), so it is only built where that compiles; elsewhere
    // `mc263_core_tnt::trial` reports that the engine is unavailable.
    println!("cargo::rustc-check-cfg=cfg(mc263_engine)");
    if env::var("CARGO_CFG_TARGET_ENV").as_deref() != Ok("msvc") {
        build_mc112_program(&root);
        let engine = root.join("ai/engines/MC26.3/Core_tnt/c");
        let adapter = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap()).join("adapters/mc263_core_tnt.c");
        println!("cargo:rerun-if-changed={}", engine.display());
        println!("cargo:rerun-if-changed={}", adapter.display());
        cc::Build::new()
            .file(adapter)
            .include(&engine)
            .define("BX", "192")
            .define("BY", "192")
            .define("BZ", "192")
            .define("MAXBE", "(1<<20)")
            .opt_level(2)
            .flag_if_supported("-ffp-contract=off")
            .warnings(false)
            .compile("fmdb_mc263_core_tnt");
        println!("cargo:rustc-cfg=mc263_engine");
    }
}

/// MC1.12/Core_tnt is driven as a program: compile fmdb's `adapters/mc112_core_tnt.c` (the engine's driver plus a push
/// counter, engine files included unchanged) into `OUT_DIR` with a 192^3 box (the engine's `build.sh` uses 96^3) and tell the
/// crate where it is (`FMDB_UMCASES_MC112`).
fn build_mc112_program(root: &std::path::Path) {
    let engine = root.join("ai/engines/MC1.12/Core_tnt/c");
    let adapter = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap()).join("adapters/mc112_core_tnt.c");
    println!("cargo:rerun-if-changed={}", engine.display());
    println!("cargo:rerun-if-changed={}", adapter.display());
    let program = PathBuf::from(env::var("OUT_DIR").unwrap()).join("umcases_mc112");
    let compiler = cc::Build::new().get_compiler();
    let mut command = compiler.to_command();
    command
        .args(["-O2", "-ffp-contract=off", "-w", "-DBX=192", "-DBY=192", "-DBZ=192"])
        .arg("-I")
        .arg(&engine)
        .arg("-o")
        .arg(&program)
        .arg(&adapter)
        .arg("-lm");
    let status = command.status().expect("run the C compiler for MC1.12/Core_tnt");
    assert!(status.success(), "compiling MC1.12/Core_tnt failed");
    println!("cargo:rustc-env=FMDB_UMCASES_MC112={}", program.display());
}
