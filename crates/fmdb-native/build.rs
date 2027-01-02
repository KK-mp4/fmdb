use std::{env, fs, path::PathBuf};

#[path = "src/limits.rs"]
mod limits;

fn main() {
    // clang-cl needs the same SDK include/library environment as cl.exe. cc discovers
    // Visual Studio even when Cargo is launched from an ordinary PowerShell window.
    if env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc") {
        let tools = cc::windows_registry::find_tool(&env::var("TARGET").unwrap(), "cl.exe")
            .expect("install Visual Studio C++ Build Tools and a Windows SDK");
        let command = tools.to_command();
        for (key, value) in command.get_envs() {
            if let Some(value) = value {
                env::set_var(key, value);
            }
        }
    }
    let root = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap()).join("../..");
    println!("cargo:rerun-if-env-changed=FMDB_SIMULATOR_SOURCE");
    let source = env::var_os("FMDB_SIMULATOR_SOURCE")
        .map(PathBuf::from)
        .unwrap_or_else(|| root.join("vendor/engines/xcom-1.12.2/upstream"))
        .join("src");
    let adapter = root.join("vendor/engines/xcom-1.12.2/adapter");
    let output = PathBuf::from(env::var("OUT_DIR").unwrap()).join("simulator");
    fs::create_dir_all(&output).unwrap();
    println!("cargo:rerun-if-changed={}", source.display());
    println!("cargo:rerun-if-changed={}", adapter.display());
    let mut build = cc::Build::new();
    build
        .cpp(true)
        .std("c++17")
        .define("FMDB_MAX_BLOCKS", limits::MAX_BLOCKS.to_string().as_str())
        .include(&output)
        .include(&adapter);
    for entry in fs::read_dir(source).expect("vendored simulator sources are required") {
        let path = entry.unwrap().path();
        let name = path.file_name().unwrap();
        let dest = output.join(name);
        let patch_source = match name.to_str() {
            Some("simulator.h") => Some(include_str!(
                "../../vendor/engines/xcom-1.12.2/adapter/hooks.patch"
            )),
            Some("simulator.cpp") => Some(include_str!(
                "../../vendor/engines/xcom-1.12.2/adapter/piston-move.patch"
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

    build_program(&root, "dryhb-b1.7.3", "umcases_mcb173", "FMDB_UMCASES_MCB173");
    build_program(&root, "dryhb-1.5", "umcases_mc15", "FMDB_UMCASES_MC15");
    build_program(&root, "dryhb-1.8.9", "umcases_mc18", "FMDB_UMCASES_MC18");
    build_program(&root, "dryhb-1.12.2", "umcases_mc112", "FMDB_UMCASES_MC112");
    for (name, lib, stem, variable) in [
        (
            "dryhb-1.15.2",
            "fmdb_mc115_core_tnt",
            "umcases_mc115",
            "FMDB_UMCASES_MC115",
        ),
        (
            "dryhb-26.3",
            "fmdb_mc263_core_tnt",
            "umcases_mc263",
            "FMDB_UMCASES_MC263",
        ),
    ] {
        let mut engine = dryhb_build(&root, name);
        engine.define("MAXBE", "(1<<20)").compile(lib);
        build_program(&root, name, stem, variable);
    }
}

/// Both Dryhb adapters compile GNU C with Clang on MSVC, GCC/Clang elsewhere.
/// Clang-cl uses cc's Visual Studio/SDK discovery, producing native MSVC-compatible objects.
fn dryhb_build(root: &std::path::Path, name: &str) -> cc::Build {
    let engine = root.join("vendor/engines").join(name);
    // Compile patched copies; the pinned upstream files remain unchanged.
    let source = PathBuf::from(env::var("OUT_DIR").unwrap()).join(name);
    fs::create_dir_all(source.join("engine")).unwrap();
    let driver = engine.join("upstream/drv_cases.c");
    let driver_copy = source.join("drv_cases.c");
    let uses_trace = matches!(
        name,
        "dryhb-b1.7.3" | "dryhb-1.5" | "dryhb-1.8.9" | "dryhb-1.12.2"
    );
    if uses_trace {
        let original = fs::read_to_string(&driver).unwrap().replace("\r\n", "\n");
        // The Beta driver reads its start file differently, so it carries its own capacity patch.
        let patch_path = if name == "dryhb-b1.7.3" {
            engine.join("adapter/driver-capacity.patch")
        } else {
            root.join("vendor/engines/driver-capacity.patch")
        };
        println!("cargo:rerun-if-changed={}", patch_path.display());
        let capacity_patch = fs::read_to_string(patch_path).unwrap().replace("\r\n", "\n");
        let capacity_patch = diffy::Patch::from_str(&capacity_patch).expect("valid driver patch");
        fs::write(
            driver_copy,
            diffy::apply(&original, &capacity_patch)
                .expect("driver capacity patch no longer applies; review upstream changes"),
        )
        .unwrap();
    } else {
        fs::copy(driver, driver_copy).unwrap();
    }
    // Beta 1.7.3 has no anvils, so its engine has no anvil patch.
    let anvil_patch = (name != "dryhb-b1.7.3").then(|| {
        fs::read_to_string(engine.join("adapter/ignore-anvil-damage.patch")).unwrap()
    });
    for entry in fs::read_dir(engine.join("upstream/engine")).unwrap() {
        let path = entry.unwrap().path();
        if path.extension().is_some_and(|extension| extension == "h") {
            let target = source.join("engine").join(path.file_name().unwrap());
            if let Some(patch) = anvil_patch
                .as_deref()
                .filter(|_| path.file_name().is_some_and(|name| name == "ument.h"))
            {
                let patch =
                    diffy::Patch::from_str(patch).expect("valid anvil-damage adapter patch");
                let original = fs::read_to_string(&path).unwrap().replace("\r\n", "\n");
                fs::write(
                    target,
                    diffy::apply(&original, &patch)
                        .expect("anvil-damage patch no longer applies; review upstream changes"),
                )
                .unwrap();
            } else if path
                .file_name()
                .is_some_and(|name| name == "umengine.h" || name == "bengine.h")
            {
                let original = fs::read_to_string(&path).unwrap().replace("\r\n", "\n");
                let sequence_patch =
                    fs::read_to_string(engine.join("adapter/starting-sequence.patch")).unwrap();
                let sequence_patch =
                    diffy::Patch::from_str(&sequence_patch).expect("valid startup power patch");
                fs::write(
                    target,
                    diffy::apply(&original, &sequence_patch)
                        .expect("startup power patch no longer applies; review upstream changes"),
                )
                .unwrap();
            } else {
                fs::copy(&path, target).unwrap();
            }
        }
    }
    println!("cargo:rerun-if-changed={}", engine.display());
    println!(
        "cargo:rerun-if-changed={}",
        root.join("vendor/engines/compat.h").display()
    );
    println!("cargo:rerun-if-env-changed=FMDB_ENGINE_CC");
    println!(
        "cargo:rerun-if-changed={}",
        root.join("vendor/engines/starting-sequence.h").display()
    );
    let mut build = cc::Build::new();
    if let Some(compiler) = env::var_os("FMDB_ENGINE_CC") {
        build.compiler(compiler);
    } else if env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc") {
        build.compiler("clang-cl");
    }
    let box_edge = if uses_trace {
        limits::DRYHB_BOX_EDGE
    } else {
        limits::DRYHB_MODERN_BOX_EDGE
    }
    .to_string();
    build
        .file(engine.join("adapter/adapter.c"))
        .include(&source)
        .define("BX", box_edge.as_str())
        .define("BY", box_edge.as_str())
        .define("BZ", box_edge.as_str())
        .opt_level(2)
        .warnings(false);
    if uses_trace {
        build.define("FMDB_MAX_BLOCKS", limits::MAX_BLOCKS.to_string().as_str());
    }
    if env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc") {
        build.flag("/clang:-ffp-contract=off");
    } else {
        build.flag("-ffp-contract=off");
    }
    build
}

/// The trace/worker helpers are embedded into the Rust binary and extracted at runtime, so installed/copied CLIs work too.
fn build_program(root: &std::path::Path, name: &str, stem: &str, variable: &str) {
    let mut build = dryhb_build(root, name);
    if matches!(name, "dryhb-1.15.2" | "dryhb-26.3") {
        build
            .define("MAXBE", "(1<<20)")
            .define("FMDB_ENGINE_WORKER", "1");
    }
    let out = PathBuf::from(env::var("OUT_DIR").unwrap());
    let msvc = env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc");
    let windows = env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("windows");
    let program = out.join(if windows {
        format!("{stem}.exe")
    } else {
        stem.into()
    });
    let compiler = build.get_compiler();
    let mut command = compiler.to_command();
    let engine = root.join("vendor/engines").join(name);
    command.arg(engine.join("adapter/adapter.c"));
    if msvc {
        command
            .arg(format!("/Fe{}", program.display()))
            .arg(format!("/Fo{}", out.join(format!("{stem}.obj")).display()))
            .args(["/link", "/STACK:16777216"]);
    } else {
        command.arg("-o").arg(&program).arg("-lm");
    }
    let status = command
        .status()
        .expect("run the C compiler for the engine helper");
    assert!(status.success(), "compiling {name} helper failed");
    println!("cargo:rustc-env={variable}={}", program.display());
}
