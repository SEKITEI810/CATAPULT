//! Compiles the VST3 shim against the developer's own copy of the VST3 SDK.
//!
//! Ferritron does not ship the SDK: it is found by Ferritron's rule
//! (`ferritron_build::sdk`: `VST3_SDK_DIR`, `sdk.toml`, the managed folder).

const HINT: &str = "Or build without VST3: ferritron = { ..., default-features = false, features = [\"clap\"] }";

fn main() {
    ferritron_build::rerun_if_changed(["shim/vst3_shim.cpp"]);
    let sdk = ferritron_build::sdk_with_hint("vst3", HINT);
    let ara = ferritron_build::ara_sdk_dir();
    if ferritron_build::skip_native() {
        return;
    }
    let mut build = cc::Build::new();
    build.cpp(true).std("c++17").flag_if_supported("/EHsc").include(&sdk).include(ferritron_build::abi_include()).file("shim/vst3_shim.cpp");
    // Local patch (ENDLESS GRIN cross-build): on Windows-GNU link libstdc++
    // statically so plugins need no MinGW runtime DLLs on the DAW machine.
    let windows_gnu = std::env::var("CARGO_CFG_TARGET_OS").is_ok_and(|o| o == "windows")
        && std::env::var("CARGO_CFG_TARGET_ENV").is_ok_and(|e| e == "gnu");
    if windows_gnu {
        build.cpp_link_stdlib(None);
        let cxx = build.get_compiler().path().to_path_buf();
        if let Ok(out) = std::process::Command::new(&cxx).arg("-print-file-name=libstdc++.a").output() {
            let path = String::from_utf8_lossy(&out.stdout).trim().to_string();
            if let Some(dir) = std::path::Path::new(&path).parent() {
                println!("cargo::rustc-link-search=native={}", dir.display());
            }
        }
        println!("cargo::rustc-link-lib=static=stdc++");
        println!("cargo::rustc-link-lib=static=gcc_eh");
    }
    if let Some(ara) = &ara {
        build.include(ara).define("FERRITRON_HAVE_ARA", None);
    }
    for flag in ferritron_build::shipping_shim_flags() {
        build.flag_if_supported(flag);
    }
    // BL-7: a shim compiled before with the same inputs is taken from Ferritron's cache.
    let mut inputs = vec![std::path::PathBuf::from("shim/vst3_shim.cpp"), ferritron_build::abi_include(), sdk.join("pluginterfaces")];
    inputs.extend(ara.iter().map(|a| a.join("ARA_API")));
    let cache = ferritron_build::ShimCache::new("ferritron_vst3_shim", &inputs, build.get_compiler().path(), true);
    if !cache.restore() {
        build.compile("ferritron_vst3_shim");
        cache.store();
    }
    if ferritron_build::target_windows() {
        println!("cargo::rustc-link-lib=user32"); // DPI queries
    }
}
