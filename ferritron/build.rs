// Compiles the C++ DSP core (../src/endless_grin.h) behind a tiny C ABI.
fn main() {
    println!("cargo::rerun-if-changed=src/ffi.cpp");
    println!("cargo::rerun-if-changed=../src/endless_grin.h");
    let mut build = cc::Build::new();
    build
        .cpp(true)
        .file("src/ffi.cpp")
        .include("../src")
        .opt_level(3);
    if build.get_compiler().is_like_msvc() {
        build.flag("/std:c++17").flag("/EHsc");
    } else {
        build.flag("-std=c++17");
    }
    // On Windows-GNU, link libstdc++ statically so the plugin needs no
    // MinGW runtime DLLs on the DAW machine.
    let target = std::env::var("TARGET").unwrap_or_default();
    if target.contains("windows") && target.contains("gnu") {
        build.cpp_link_stdlib(None);
        build.compile("endless_grin_dsp");
        // rustc does not search GCC's lib dir; ask the compiler where
        // libstdc++.a lives and add that directory.
        let cxx = build.get_compiler().path().to_path_buf();
        if let Ok(out) = std::process::Command::new(&cxx)
            .arg("-print-file-name=libstdc++.a")
            .output()
        {
            let path = String::from_utf8_lossy(&out.stdout).trim().to_string();
            if let Some(dir) = std::path::Path::new(&path).parent() {
                println!("cargo::rustc-link-search=native={}", dir.display());
            }
        }
        println!("cargo::rustc-link-lib=static=stdc++");
        println!("cargo::rustc-link-lib=static=gcc_eh");
    } else {
        build.compile("endless_grin_dsp");
    }
}
