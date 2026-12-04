use std::{
    env, fs,
    path::{Path, PathBuf},
    process::Command,
};

fn query(key: &str) -> Option<String> {
    let out = Command::new("qmake6").args(["-query", key]).output().ok()?;
    if !out.status.success() {
        return None;
    }
    let value = String::from_utf8(out.stdout).ok()?.trim().to_owned();
    (!value.is_empty()).then_some(value)
}

fn env_path(key: &str) -> Option<PathBuf> {
    env::var_os(key).map(PathBuf::from)
}

fn collect_cpp(dir: &Path, files: &mut Vec<PathBuf>) {
    let Ok(entries) = fs::read_dir(dir) else {
        return;
    };
    for entry in entries.flatten() {
        let path = entry.path();
        if path.is_dir() {
            collect_cpp(&path, files);
        } else if path.extension().is_some_and(|ext| ext == "cpp") {
            files.push(path);
        }
    }
}

fn main() {
    println!("cargo:rerun-if-changed=cpp");
    println!("cargo:rerun-if-env-changed=QT6_INCLUDE_DIR");
    println!("cargo:rerun-if-env-changed=QT6_LIB_DIR");
    println!("cargo:rerun-if-env-changed=LAYERSHELLQT_INCLUDE_DIR");
    println!("cargo:rerun-if-env-changed=LAYERSHELLQT_LIB_DIR");

    let include = env_path("QT6_INCLUDE_DIR")
        .or_else(|| query("QT_INSTALL_HEADERS").map(PathBuf::from))
        .expect("Qt 6 headers not found: install qt6-base or set QT6_INCLUDE_DIR");
    let lib = env_path("QT6_LIB_DIR")
        .or_else(|| query("QT_INSTALL_LIBS").map(PathBuf::from))
        .expect("Qt 6 libraries not found: install qt6-base or set QT6_LIB_DIR");
    let layershell_include =
        env_path("LAYERSHELLQT_INCLUDE_DIR").unwrap_or_else(|| "/usr/include".into());
    let layershell_lib = env_path("LAYERSHELLQT_LIB_DIR").unwrap_or_else(|| "/usr/lib".into());

    let mut sources = Vec::new();
    collect_cpp(Path::new("cpp"), &mut sources);

    let mut build = cc::Build::new();
    build
        .cpp(true)
        .std("c++20")
        .files(sources)
        .include("cpp")
        .include(&include)
        .include(include.join("QtCore"))
        .include(include.join("QtGui"))
        .include(include.join("QtWidgets"))
        .include(include.join("QtNetwork"))
        .include(&layershell_include)
        .flag("-fPIC");
    build.compile("ashell_qt_ui");

    for dir in [&lib, &layershell_lib] {
        println!("cargo:rustc-link-search=native={}", dir.display());
        println!("cargo:rustc-link-arg=-Wl,-rpath,{}", dir.display());
        println!("cargo:rerun-if-changed={}", dir.display());
    }
    for lib in [
        "Qt6Widgets",
        "Qt6Network",
        "Qt6Gui",
        "Qt6Core",
        "LayerShellQtInterface",
        "stdc++",
    ] {
        println!("cargo:rustc-link-lib=dylib={lib}");
    }
}
