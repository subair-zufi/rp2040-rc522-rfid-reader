//! Creates the master secret, once:
//!     cargo run --bin genkey
//! It writes secret.key next to Cargo.toml and refuses to overwrite an existing
//! one: readers provisioned with a key only work with an app built from that
//! same file, so losing or replacing it locks you out of them. Back it up.
use std::fs::OpenOptions;
use std::io::Write;
use std::path::Path;

fn main() {
    let path = Path::new(env!("CARGO_MANIFEST_DIR")).join("secret.key");
    let mut file = match OpenOptions::new().write(true).create_new(true).open(&path) {
        Ok(f) => f,
        Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => {
            eprintln!("{} already exists; not overwriting it.", path.display());
            std::process::exit(1);
        }
        Err(e) => {
            eprintln!("can't create {}: {e}", path.display());
            std::process::exit(1);
        }
    };
    let key: [u8; 32] = rand::random();
    writeln!(file, "{}", hex::encode(key)).expect("write secret.key");
    println!("Wrote {}. Back it up somewhere safe, then rebuild the app.", path.display());
}
