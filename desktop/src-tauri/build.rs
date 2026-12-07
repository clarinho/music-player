fn main() {
    println!("cargo:rustc-env=LOCALMUSIC_TARGET={}", std::env::var("TARGET").unwrap());
    tauri_build::build()
}
