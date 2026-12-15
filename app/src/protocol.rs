//! Pure protocol logic shared with the firmware (see design spec).

use hmac::{Hmac, KeyInit, Mac};
use sha2::Sha256;

/// Longest value a card can hold (firmware `CARD_VALUE_MAX`).
pub const VALUE_MAX: usize = 46;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Mode {
    Uid,
    Value,
}

impl Mode {
    pub fn wire(self) -> &'static str {
        match self {
            Mode::Uid => "uid",
            Mode::Value => "value",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum ValueError {
    TooLong(usize),
    BadChar(char),
}

impl std::fmt::Display for ValueError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            ValueError::TooLong(n) => write!(f, "too long: {n} / {VALUE_MAX} characters"),
            ValueError::BadChar(c) => write!(f, "can't be typed by the reader: {c:?}"),
        }
    }
}

/// What the reader says about itself in its `@ID` line.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DeviceId {
    pub chip_id: [u8; 8],
    pub nonce: [u8; 8],
    pub fw: String,
    pub provisioned: bool,
    pub mode: Mode,
}

fn hmac(key: &[u8], parts: &[&[u8]]) -> [u8; 32] {
    let mut mac = <Hmac<Sha256> as KeyInit>::new_from_slice(key).expect("HMAC takes any key length");
    for p in parts {
        mac.update(p);
    }
    mac.finalize().into_bytes().into()
}

/// Per-reader key: `HMAC-SHA256(master, chipID)`.
pub fn device_key(master: &[u8; 32], chip_id: &[u8; 8]) -> [u8; 32] {
    hmac(master, &[chip_id])
}

/// Proof the app sends: `HMAC(K, "APP" || nonceD)`.
pub fn app_proof(k: &[u8; 32], nonce_d: &[u8; 8]) -> [u8; 32] {
    hmac(k, &[b"APP", nonce_d])
}

/// Proof the reader must return: `HMAC(K, "DEV" || nonceA)`.
pub fn dev_proof(k: &[u8; 32], nonce_a: &[u8; 8]) -> [u8; 32] {
    hmac(k, &[b"DEV", nonce_a])
}

/// Same rule as the firmware: at most 46 printable ASCII characters (0x20-0x7E).
pub fn validate_value(s: &str) -> Result<(), ValueError> {
    if let Some(c) = s.chars().find(|c| !(' '..='~').contains(c)) {
        return Err(ValueError::BadChar(c));
    }
    let n = s.len();
    if n > VALUE_MAX {
        return Err(ValueError::TooLong(n));
    }
    Ok(())
}

fn hex8(s: &str) -> Option<[u8; 8]> {
    let v = hex::decode(s).ok()?;
    v.try_into().ok()
}

/// Parses `@ID <chip16> <nonce16> <fw> <0|1> <uid|value>`.
pub fn parse_id(line: &str) -> Option<DeviceId> {
    let mut it = line.trim_end().split(' ');
    if it.next()? != "@ID" {
        return None;
    }
    let chip_id = hex8(it.next()?)?;
    let nonce = hex8(it.next()?)?;
    let fw = it.next()?.to_string();
    let provisioned = match it.next()? {
        "1" => true,
        "0" => false,
        _ => return None,
    };
    let mode = match it.next()? {
        "uid" => Mode::Uid,
        "value" => Mode::Value,
        _ => return None,
    };
    Some(DeviceId { chip_id, nonce, fw, provisioned, mode })
}

/// Protocol lines start with '@'; everything else is the reader's diagnostic log.
pub fn is_protocol_line(line: &str) -> bool {
    line.starts_with('@')
}

#[cfg(test)]
mod tests {
    use super::*;

    fn master() -> [u8; 32] {
        let mut m = [0u8; 32];
        for (i, b) in m.iter_mut().enumerate() {
            *b = i as u8;
        }
        m
    }
    const CHIP: [u8; 8] = [1, 2, 3, 4, 5, 6, 7, 8];
    const NONCE_D: [u8; 8] = [0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77];
    const NONCE_A: [u8; 8] = [0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff];

    #[test]
    fn device_key_matches_shared_vector() {
        assert_eq!(
            hex::encode(device_key(&master(), &CHIP)),
            "5ea9633fb4bd1788197520638af1f7a6f31ebe0ab983ff0f1f20db34c8b804b0"
        );
    }

    #[test]
    fn proofs_match_shared_vectors() {
        let k = device_key(&master(), &CHIP);
        assert_eq!(
            hex::encode(app_proof(&k, &NONCE_D)),
            "a553fed68c401f092d9c97794fbf3fa39e0ed9c95099e7056808b12d7c59f8b4"
        );
        assert_eq!(
            hex::encode(dev_proof(&k, &NONCE_A)),
            "aefddf5e0631ef9ee6be8f10e53b7b94d551292384c07c8e97ba3e3be5f43374"
        );
    }

    #[test]
    fn validate_value_limits() {
        assert_eq!(validate_value(&"x".repeat(46)), Ok(()));
        assert_eq!(validate_value(&"x".repeat(47)), Err(ValueError::TooLong(47)));
        assert_eq!(validate_value("a\n"), Err(ValueError::BadChar('\n')));
        assert_eq!(validate_value("café"), Err(ValueError::BadChar('é')));
        assert_eq!(validate_value(" ~EMP-0042"), Ok(()));
        assert_eq!(validate_value(&"é".repeat(47)), Err(ValueError::BadChar('é')));
    }

    #[test]
    fn parses_id_line() {
        let id = parse_id("@ID 0102030405060708 0011223344556677 2.0 1 value").unwrap();
        assert_eq!(id.chip_id, CHIP);
        assert_eq!(id.nonce, NONCE_D);
        assert_eq!(id.fw, "2.0");
        assert!(id.provisioned);
        assert_eq!(id.mode, Mode::Value);

        let id = parse_id("@ID 0102030405060708 0011223344556677 2.0 0 uid").unwrap();
        assert!(!id.provisioned);
        assert_eq!(id.mode, Mode::Uid);

        assert!(parse_id("@ID 0102 0011223344556677 2.0 0 uid").is_none());
        assert!(parse_id("@OK").is_none());
    }

    #[test]
    fn ignores_non_protocol_lines() {
        assert!(!is_protocol_line("VersionReg=0x92  CommandReg=0x20"));
        assert!(!is_protocol_line("  -> Field ON. Tap an ISO14443A card now."));
        assert!(is_protocol_line("@OK"));
        assert!(is_protocol_line("@VAL none\r"));
    }

    #[test]
    fn mode_wire_names() {
        assert_eq!(Mode::Uid.wire(), "uid");
        assert_eq!(Mode::Value.wire(), "value");
    }
}
