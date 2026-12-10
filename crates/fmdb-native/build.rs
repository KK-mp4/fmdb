use std::{env, fs, path::PathBuf};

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

    build_mc112_program(&root);
    let mut engine = dryhb_build(&root, "dryhb-26.3");
    engine
        .define("MAXBE", "(1<<20)")
        .compile("fmdb_mc263_core_tnt");
}

/// Both Dryhb adapters compile unchanged GNU C with Clang on MSVC, GCC/Clang elsewhere.
/// Clang-cl uses cc's Visual Studio/SDK discovery, producing native MSVC-compatible objects.
fn dryhb_build(root: &std::path::Path, name: &str) -> cc::Build {
    let engine = root.join("vendor/engines").join(name);
    println!("cargo:rerun-if-changed={}", engine.display());
    println!(
        "cargo:rerun-if-changed={}",
        root.join("vendor/engines/compat.h").display()
    );
    println!("cargo:rerun-if-env-changed=FMDB_ENGINE_CC");
    let mut build = cc::Build::new();
    if let Some(compiler) = env::var_os("FMDB_ENGINE_CC") {
        build.compiler(compiler);
    } else if env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc") {
        build.compiler("clang-cl");
    }
    build
        .file(engine.join("adapter/adapter.c"))
        .include(engine.join("upstream"))
        .define("BX", "192")
        .define("BY", "192")
        .define("BZ", "192")
        .opt_level(2)
        .warnings(false);
    if env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc") {
        build.flag("/clang:-ffp-contract=off");
    } else {
        build.flag("-ffp-contract=off");
    }
    build
}

/// The trace driver is embedded into the Rust binary and extracted at runtime, so installed/copied CLIs work too.
fn build_mc112_program(root: &std::path::Path) {
    let build = dryhb_build(root, "dryhb-1.12.2");
    let out = PathBuf::from(env::var("OUT_DIR").unwrap());
    let msvc = env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc");
    let windows = env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("windows");
    let program = out.join(if windows {
        "umcases_mc112.exe"
    } else {
        "umcases_mc112"
    });
    let compiler = build.get_compiler();
    let mut command = compiler.to_command();
    let engine = root.join("vendor/engines/dryhb-1.12.2");
    command.arg(engine.join("adapter/adapter.c"));
    if msvc {
        command
            .arg(format!("/Fe{}", program.display()))
            .arg(format!("/Fo{}", out.join("umcases_mc112.obj").display()))
            .args(["/link", "/STACK:16777216"]);
    } else {
        command.arg("-o").arg(&program).arg("-lm");
    }
    let status = command
        .status()
        .expect("run the C compiler for MC1.12/Core_tnt");
    assert!(status.success(), "compiling MC1.12/Core_tnt failed");
    println!("cargo:rustc-env=FMDB_UMCASES_MC112={}", program.display());
}
