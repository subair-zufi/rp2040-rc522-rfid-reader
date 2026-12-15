//! Bench test against a real reader, using the same code as the app.
//!   cargo run --example bench -- <port> status|provision|mode <uid|value>|write <text>|read
//! `write` and `read` keep asking for up to 2 minutes, so there's time to tap a card.
use std::time::{Duration, Instant};

use rfid_config::link::{self, LinkError};
use rfid_config::protocol::Mode;

mod secret {
    include!(concat!(env!("OUT_DIR"), "/secret.rs"));
}

fn main() -> Result<(), Box<dyn std::error::Error>> {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let master = secret::MASTER.ok_or("no secret.key built in")?;
    let (port, cmd) = (&args[0], args[1].as_str());
    let mut l = link::open(port)?;

    if cmd == "provision" {
        let id = l.provision(&master)?;
        println!("provisioned + authenticated: chip {}", hex::encode(id.chip_id));
        return Ok(());
    }
    let id = l.authenticate(&master)?;
    println!("authenticated: chip {} fw {} mode {:?}", hex::encode(id.chip_id), id.fw, id.mode);

    let until = Instant::now() + Duration::from_secs(120);
    let retry_card = |r: &Result<(), LinkError>| {
        matches!(r, Err(LinkError::Device(m)) if m == "timeout") && Instant::now() < until
    };
    match cmd {
        "status" => println!("mode: {:?}", l.get_mode()?),
        "mode" => {
            let m = if args[2] == "value" { Mode::Value } else { Mode::Uid };
            l.set_mode(m)?;
            println!("mode now: {:?}", l.get_mode()?);
        }
        "write" => loop {
            println!("waiting for a card tap…");
            let r = l.write_value(&args[2]).map(|uid| println!("written to card {uid}"));
            if !retry_card(&r) { r?; break; }
        },
        "read" => loop {
            println!("waiting for a card tap…");
            let r = l.read_value().map(|v| println!("card value: {v:?}"));
            if !retry_card(&r) { r?; break; }
        },
        _ => return Err(format!("unknown command {cmd}").into()),
    }
    Ok(())
}
