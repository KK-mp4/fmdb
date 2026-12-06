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
}
