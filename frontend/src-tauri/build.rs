fn main() {
    // встроенный zip бэкенда (portable nivora-launcher.exe) подключается,
    // только если build_windows_exe.sh / CI его подготовили; без архива
    // сборка не падает на include_bytes!, а приложение ищет бэкенд рядом с
    // собой (установщик) и честно сообщает, если его нет
    println!("cargo::rustc-check-cfg=cfg(embedded_backend)");
    let archive = std::path::Path::new("resources/backend/nivora-launcher-backend.zip");
    println!("cargo:rerun-if-changed=resources/backend/nivora-launcher-backend.zip");
    let target_windows = std::env::var("CARGO_CFG_WINDOWS").is_ok();
    if target_windows && archive.is_file() {
        println!("cargo:rustc-cfg=embedded_backend");
    } else if target_windows
        && std::env::var("NIVORA_REQUIRE_EMBEDDED_BACKEND").as_deref() == Ok("1")
    {
        panic!(
            "NIVORA_REQUIRE_EMBEDDED_BACKEND=1, но {} не найден",
            archive.display()
        );
    }
    build_native();
    tauri_build::build()
}

fn build_native() {
    let manifest = std::path::PathBuf::from(std::env::var("CARGO_MANIFEST_DIR").unwrap());
    let native = manifest.join("src/rust_engine/native");
    let cpp_sources = [
        "world_preview.cpp",
        "mod_audit.cpp",
        "autotune_core.cpp",
        "niv_json.cpp",
        "server_core.cpp",
        "modpacks_core.cpp",
    ];
    let c_sources = ["miniz.c", "miniz_tinfl.c", "miniz_tdef.c"];
    for source in cpp_sources.iter().chain(c_sources.iter()) {
        println!("cargo:rerun-if-changed={}", native.join(source).display());
    }
    // cc выбирает тулчейн под TARGET: под x86_64-pc-windows-msvc это clang-cl
    // и llvm-ar (COFF, читается lld-link); хостовые c++/g++ дают ELF-объекты,
    // на которых lld-link отвечает unknown file type. C-файлы отдельно:
    // clang отвергает -std=c++17 при компиляции C.
    let mut cpp = cc::Build::new();
    cpp.cpp(true).include(&native).opt_level(2).std("c++17");
    for source in cpp_sources {
        cpp.file(native.join(source));
    }
    let mut cbuild = cc::Build::new();
    cbuild.include(&native).opt_level(2);
    for source in c_sources {
        cbuild.file(native.join(source));
    }
    let cxx_override = std::env::var("NIVORA_CXX").ok();
    let ar_override = std::env::var("NIVORA_AR").ok();
    if let Some(cxx) = &cxx_override {
        cpp.compiler(cxx);
        cbuild.compiler(cxx);
    }
    if let Some(ar) = &ar_override {
        cpp.archiver(ar);
        cbuild.archiver(ar);
    }
    cpp.compile("worldpreview");
    cbuild.compile("worldpreviewc");
    if std::env::var("CARGO_CFG_WINDOWS").is_err() {
        println!("cargo:rustc-link-lib=dylib=stdc++");
    }
}
