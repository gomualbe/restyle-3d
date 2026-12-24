//! What a Windows program gets from its linker: the stack the game's code needs, and the icon.

use std::path::Path;
use std::process::Command;

fn main() {
    println!("cargo:rerun-if-changed=build.rs");
    println!("cargo:rerun-if-changed=../packaging/icon.rc");
    println!("cargo:rerun-if-changed=../packaging/icon.ico");
    if std::env::var("CARGO_CFG_TARGET_FAMILY").as_deref() != Ok("windows") {
        return;
    }
    // the main thread runs the game, on 8 MiB like Zakuro's own program
    let stack = 8 << 20;
    match std::env::var("CARGO_CFG_TARGET_ENV").as_deref() {
        Ok("msvc") => println!("cargo:rustc-link-arg-bins=/STACK:{stack}"),
        _ => println!("cargo:rustc-link-arg-bins=-Wl,--stack,{stack}"),
    }
    let windres = Path::new("../third_party/llvm-mingw/bin/x86_64-w64-mingw32-windres.exe");
    // each linker with the kind of file it knows
    let msvc = std::env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc");
    let (kind, name) = if msvc { ("res", "icon.res") } else { ("coff", "icon.o") };
    let object = Path::new(&std::env::var("OUT_DIR").unwrap()).join(name);
    let made = Command::new(windres.canonicalize().unwrap_or_else(|_| windres.into()))
        .args(["-O", kind, "-i", "icon.rc", "-o"])
        .arg(&object)
        .current_dir("../packaging")
        .status();
    match made {
        Ok(status) if status.success() => println!("cargo:rustc-link-arg-bins={}", object.display()),
        other => println!("cargo:warning=no icon in the program, windres: {other:?}"),
    }
}
