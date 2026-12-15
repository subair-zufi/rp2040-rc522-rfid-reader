// Compiles the master secret into the app. It comes from the RFID_MASTER_KEY
// environment variable (CI) or from `secret.key` (64 hex chars, gitignored).
// Without either the app still builds, but refuses to connect, so
// `cargo run --bin genkey` can run on a fresh checkout. A `public` build
// (the downloadable app) refuses to build without a key.
use std::{env, fs, path::Path};

fn main() {
    println!("cargo:rerun-if-changed=secret.key");
    println!("cargo:rerun-if-env-changed=RFID_MASTER_KEY");
    let out = Path::new(&env::var("OUT_DIR").unwrap()).join("secret.rs");
    let key = env::var("RFID_MASTER_KEY")
        .ok()
        .filter(|s| !s.trim().is_empty())
        .or_else(|| fs::read_to_string("secret.key").ok().filter(|s| !s.trim().is_empty()));
    let code = match key {
        Some(s) => {
            let s = s.trim();
            let bytes = hex::decode(s).ok().filter(|b| b.len() == 32).unwrap_or_else(|| {
                panic!("the master key must be exactly 64 hex characters (32 bytes)")
            });
            format!("pub const MASTER: Option<[u8; 32]> = Some({bytes:?});\n")
        }
        None if env::var_os("CARGO_FEATURE_PUBLIC").is_some() => {
            panic!("a public build needs the master key: set RFID_MASTER_KEY or create secret.key")
        }
        None => "pub const MASTER: Option<[u8; 32]> = None;\n".to_string(),
    };
    fs::write(out, code).unwrap();
}
