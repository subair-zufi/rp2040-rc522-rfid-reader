// Compiles the master secret from `secret.key` (64 hex chars, gitignored) into
// the app. Without the file the app still builds, but refuses to connect, so
// `cargo run --bin genkey` can run on a fresh checkout.
use std::{env, fs, path::Path};

fn main() {
    println!("cargo:rerun-if-changed=secret.key");
    let out = Path::new(&env::var("OUT_DIR").unwrap()).join("secret.rs");
    let code = match fs::read_to_string("secret.key") {
        Ok(s) if !s.trim().is_empty() => {
            let s = s.trim();
            let bytes = hex::decode(s).ok().filter(|b| b.len() == 32).unwrap_or_else(|| {
                panic!("secret.key must hold exactly 64 hex characters (32 bytes)")
            });
            format!("pub const MASTER: Option<[u8; 32]> = Some({bytes:?});\n")
        }
        _ => "pub const MASTER: Option<[u8; 32]> = None;\n".to_string(),
    };
    fs::write(out, code).unwrap();
}
