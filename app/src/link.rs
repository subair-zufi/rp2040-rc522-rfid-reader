//! Talks to the reader over its USB serial port.

use std::io::{self, Read, Write};
use std::time::{Duration, Instant};

use crate::protocol::{self, DeviceId, Mode, ValueError};

/// Raspberry Pi USB vendor ID (RP2040 boards running arduino-pico).
pub const RP2040_VID: u16 = 0x2E8A;

#[derive(Debug)]
pub enum LinkError {
    Io(io::Error),
    Timeout,
    /// The reader answered, but couldn't prove it holds our key.
    NotYourReader,
    /// The reader has never been provisioned with a key.
    NotProvisioned,
    /// The reader replied `@ERR <msg>`.
    Device(String),
    Unexpected(String),
    Invalid(ValueError),
}

impl std::fmt::Display for LinkError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            LinkError::Io(e) => write!(f, "serial port error: {e}"),
            LinkError::Timeout => write!(f, "the reader didn't answer"),
            LinkError::NotYourReader => write!(f, "not your reader (key check failed)"),
            LinkError::NotProvisioned => write!(f, "this reader hasn't been provisioned yet"),
            LinkError::Device(m) => match m.as_str() {
                "timeout" => write!(f, "no card was tapped within 10 seconds"),
                "locked" => write!(f, "the reader is locked; connect again"),
                "write not-classic" => write!(f, "this card isn't a MIFARE Classic card"),
                "write auth" => write!(f, "card refused the default key"),
                "write verify" => write!(f, "write didn't verify; keep the card still and retry"),
                _ => write!(f, "reader error: {m}"),
            },
            LinkError::Unexpected(l) => write!(f, "unexpected reply: {l}"),
            LinkError::Invalid(e) => write!(f, "{e}"),
        }
    }
}

impl std::error::Error for LinkError {}

impl From<io::Error> for LinkError {
    fn from(e: io::Error) -> Self {
        LinkError::Io(e)
    }
}

pub type Result<T> = std::result::Result<T, LinkError>;

pub struct Link<P: Read + Write> {
    port: P,
    buf: Vec<u8>,
    authed: bool,
    reply_timeout: Duration,
    card_timeout: Duration,
}

impl<P: Read + Write> Link<P> {
    pub fn new(port: P) -> Self {
        Link {
            port,
            buf: Vec::new(),
            authed: false,
            reply_timeout: Duration::from_secs(3),
            card_timeout: Duration::from_secs(12),
        }
    }

    pub fn with_timeouts(mut self, reply: Duration, card: Duration) -> Self {
        self.reply_timeout = reply;
        self.card_timeout = card;
        self
    }

    pub fn port(&self) -> &P {
        &self.port
    }

    pub fn is_authenticated(&self) -> bool {
        self.authed
    }

    fn send(&mut self, line: &str) -> Result<()> {
        self.port.write_all(line.as_bytes())?;
        self.port.write_all(b"\n")?;
        self.port.flush()?;
        Ok(())
    }

    /// Next protocol line ('@...'), skipping the reader's diagnostic output.
    fn recv(&mut self, timeout: Duration) -> Result<String> {
        let deadline = Instant::now() + timeout;
        loop {
            while let Some(i) = self.buf.iter().position(|&b| b == b'\n') {
                let raw: Vec<u8> = self.buf.drain(..=i).collect();
                let line = String::from_utf8_lossy(&raw).trim_end().to_string();
                if protocol::is_protocol_line(&line) {
                    return Ok(line);
                }
            }
            if Instant::now() >= deadline {
                return Err(LinkError::Timeout);
            }
            let mut chunk = [0u8; 256];
            match self.port.read(&mut chunk) {
                Ok(0) => {}
                Ok(n) => self.buf.extend_from_slice(&chunk[..n]),
                Err(e) if e.kind() == io::ErrorKind::TimedOut => {}
                Err(e) if e.kind() == io::ErrorKind::WouldBlock => {}
                Err(e) => return Err(e.into()),
            }
        }
    }

    /// Sends a command and returns the reply, turning `@ERR x` into an error.
    fn call(&mut self, line: &str, timeout: Duration) -> Result<String> {
        self.send(line)?;
        let reply = self.recv(timeout)?;
        if let Some(msg) = reply.strip_prefix("@ERR ") {
            return Err(LinkError::Device(msg.to_string()));
        }
        Ok(reply)
    }

    fn expect_ok(&mut self, line: &str) -> Result<()> {
        let t = self.reply_timeout;
        match self.call(line, t)?.as_str() {
            "@OK" => Ok(()),
            other => Err(LinkError::Unexpected(other.to_string())),
        }
    }

    fn hello(&mut self) -> Result<DeviceId> {
        self.authed = false;
        self.buf.clear();
        let t = self.reply_timeout;
        let reply = self.call("@HELLO", t)?;
        protocol::parse_id(&reply).ok_or(LinkError::Unexpected(reply))
    }

    /// Mutual challenge-response. Fails with `NotYourReader` unless the reader
    /// proves it holds `HMAC(master, chipID)`.
    pub fn authenticate(&mut self, master: &[u8; 32]) -> Result<DeviceId> {
        let id = self.hello()?;
        if !id.provisioned {
            return Err(LinkError::NotProvisioned);
        }
        let k = protocol::device_key(master, &id.chip_id);
        let nonce_a: [u8; 8] = rand::random();
        let mine = protocol::app_proof(&k, &id.nonce);
        let t = self.reply_timeout;
        let reply = match self.call(&format!("@AUTH {} {}", hex::encode(nonce_a), hex::encode(mine)), t) {
            Ok(r) => r,
            Err(LinkError::Device(m)) if m == "auth" => return Err(LinkError::NotYourReader),
            Err(e) => return Err(e),
        };
        let theirs = reply
            .strip_prefix("@OK ")
            .and_then(|h| hex::decode(h).ok())
            .ok_or_else(|| LinkError::Unexpected(reply.clone()))?;
        if theirs != protocol::dev_proof(&k, &nonce_a) {
            return Err(LinkError::NotYourReader);
        }
        self.authed = true;
        Ok(id)
    }

    /// Stores this reader's key on it (first time only), then authenticates.
    pub fn provision(&mut self, master: &[u8; 32]) -> Result<DeviceId> {
        let id = self.hello()?;
        let k = protocol::device_key(master, &id.chip_id);
        self.expect_ok(&format!("@PROV {}", hex::encode(k)))?;
        self.authenticate(master)
    }

    pub fn get_mode(&mut self) -> Result<Mode> {
        let t = self.reply_timeout;
        let reply = self.call("@GET", t)?;
        match reply.as_str() {
            "@CFG mode=uid" => Ok(Mode::Uid),
            "@CFG mode=value" => Ok(Mode::Value),
            _ => Err(LinkError::Unexpected(reply)),
        }
    }

    pub fn set_mode(&mut self, mode: Mode) -> Result<()> {
        self.expect_ok(&format!("@MODE {}", mode.wire()))
    }

    /// Waits for a card tap on the reader, writes `value`, and returns the card's UID (hex).
    pub fn write_value(&mut self, value: &str) -> Result<String> {
        protocol::validate_value(value).map_err(LinkError::Invalid)?;
        let t = self.card_timeout;
        let reply = self.call(&format!("@WRITE {}", hex::encode(value)), t)?;
        reply
            .strip_prefix("@OK written ")
            .map(str::to_string)
            .ok_or(LinkError::Unexpected(reply))
    }

    /// Waits for a card tap and returns its stored value, if any.
    pub fn read_value(&mut self) -> Result<Option<String>> {
        let t = self.card_timeout;
        let reply = self.call("@READ", t)?;
        if reply == "@VAL none" {
            return Ok(None);
        }
        reply
            .strip_prefix("@VAL ")
            .and_then(|h| hex::decode(h).ok())
            .and_then(|b| String::from_utf8(b).ok())
            .map(Some)
            .ok_or(LinkError::Unexpected(reply))
    }
}

/// A serial port seen on this computer.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PortInfo {
    pub name: String,
    pub label: String,
    pub is_rp2040: bool,
}

/// Lists serial ports, RP2040 boards first.
pub fn list_ports() -> Vec<PortInfo> {
    let mut ports: Vec<PortInfo> = serialport::available_ports()
        .unwrap_or_default()
        .into_iter()
        .filter(|p| !p.port_name.starts_with("/dev/tty.")) // macOS: use the /dev/cu.* twin
        .map(|p| {
            let (is_rp2040, label) = match &p.port_type {
                serialport::SerialPortType::UsbPort(u) => (
                    u.vid == RP2040_VID,
                    format!("{} ({})", p.port_name, u.product.clone().unwrap_or_else(|| "USB".into())),
                ),
                _ => (false, p.port_name.clone()),
            };
            PortInfo { name: p.port_name, label, is_rp2040 }
        })
        .collect();
    ports.sort_by_key(|p| !p.is_rp2040);
    ports
}

/// Opens a reader's serial port (115200 baud, DTR on so the firmware sees a session).
pub fn open(port_name: &str) -> Result<Link<Box<dyn serialport::SerialPort>>> {
    let mut port = serialport::new(port_name, 115_200)
        .timeout(Duration::from_millis(100))
        .open()
        .map_err(|e| LinkError::Io(e.into()))?;
    port.write_data_terminal_ready(true).map_err(|e| LinkError::Io(e.into()))?;
    Ok(Link::new(port))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::protocol::{self, Mode};
    use std::collections::VecDeque;
    use std::io::{self, Read, Write};

    const CHIP: [u8; 8] = [0xE6, 0x61, 0x38, 0x52, 0x83, 0x3A, 0x55, 0x2F];
    const NONCE_D: [u8; 8] = [9, 8, 7, 6, 5, 4, 3, 2];

    fn master() -> [u8; 32] {
        [0x42; 32]
    }

    /// Simulates the firmware's command handling closely enough to exercise Link.
    struct FakeReader {
        key: Option<[u8; 32]>,
        lie: bool, // answer with a wrong device proof (someone else's reader)
        mode: Mode,
        authed: bool,
        card_value: Option<String>,
        inbox: Vec<u8>,
        outbox: VecDeque<u8>,
        sent: Vec<String>,
    }

    impl FakeReader {
        fn new(key: Option<[u8; 32]>) -> Self {
            FakeReader {
                key, lie: false, mode: Mode::Uid, authed: false, card_value: None,
                inbox: vec![], outbox: VecDeque::new(), sent: vec![],
            }
        }
        fn say(&mut self, s: &str) {
            // Interleave a heartbeat line, like the real firmware can.
            self.outbox.extend(b"VersionReg=0x92  CommandReg=0x20  antennaField=ON\r\n");
            self.outbox.extend(s.as_bytes());
            self.outbox.extend(b"\r\n");
        }
        fn handle(&mut self, line: &str) {
            self.sent.push(line.to_string());
            let parts: Vec<&str> = line.split(' ').collect();
            match parts[0] {
                "@HELLO" => {
                    let m = if self.mode == Mode::Value { "value" } else { "uid" };
                    let p = if self.key.is_some() { 1 } else { 0 };
                    self.say(&format!("@ID {} {} 2.0 {p} {m}", hex::encode(CHIP), hex::encode(NONCE_D)));
                }
                "@PROV" => {
                    self.key = Some(hex::decode(parts[1]).unwrap().try_into().unwrap());
                    self.say("@OK");
                }
                "@AUTH" => {
                    let k = self.key.unwrap();
                    let nonce_a: [u8; 8] = hex::decode(parts[1]).unwrap().try_into().unwrap();
                    if hex::encode(protocol::app_proof(&k, &NONCE_D)) != parts[2] {
                        return self.say("@ERR auth");
                    }
                    self.authed = true;
                    let mut d = protocol::dev_proof(&k, &nonce_a);
                    if self.lie { d[0] ^= 1; }
                    self.say(&format!("@OK {}", hex::encode(d)));
                }
                _ if !self.authed => self.say("@ERR locked"),
                "@GET" => {
                    let m = self.mode.wire();
                    self.say(&format!("@CFG mode={m}"));
                }
                "@MODE" => {
                    self.mode = if parts[1] == "value" { Mode::Value } else { Mode::Uid };
                    self.say("@OK");
                }
                "@WRITE" => {
                    self.card_value = Some(String::from_utf8(hex::decode(parts[1]).unwrap()).unwrap());
                    self.say("@OK written 025b2704");
                }
                "@READ" => match self.card_value.clone() {
                    Some(v) => self.say(&format!("@VAL {}", hex::encode(v))),
                    None => self.say("@VAL none"),
                },
                _ => self.say("@ERR unknown"),
            }
        }
    }

    impl Read for FakeReader {
        fn read(&mut self, buf: &mut [u8]) -> io::Result<usize> {
            if self.outbox.is_empty() {
                return Err(io::ErrorKind::TimedOut.into());
            }
            let n = buf.len().min(self.outbox.len());
            for b in buf.iter_mut().take(n) {
                *b = self.outbox.pop_front().unwrap();
            }
            Ok(n)
        }
    }

    impl Write for FakeReader {
        fn write(&mut self, buf: &[u8]) -> io::Result<usize> {
            self.inbox.extend_from_slice(buf);
            while let Some(i) = self.inbox.iter().position(|&b| b == b'\n') {
                let line: Vec<u8> = self.inbox.drain(..=i).collect();
                let line = String::from_utf8(line).unwrap();
                self.handle(line.trim_end());
            }
            Ok(buf.len())
        }
        fn flush(&mut self) -> io::Result<()> {
            Ok(())
        }
    }

    fn provisioned() -> FakeReader {
        FakeReader::new(Some(protocol::device_key(&master(), &CHIP)))
    }

    #[test]
    fn authenticates_own_reader() {
        let mut link = Link::new(provisioned());
        let id = link.authenticate(&master()).unwrap();
        assert_eq!(id.chip_id, CHIP);
        assert!(link.is_authenticated());
    }

    #[test]
    fn rejects_reader_with_wrong_proof() {
        let mut fake = provisioned();
        fake.lie = true;
        let mut link = Link::new(fake);
        assert!(matches!(link.authenticate(&master()), Err(LinkError::NotYourReader)));
        assert!(!link.is_authenticated());
    }

    #[test]
    fn rejects_reader_keyed_by_someone_else() {
        let mut link = Link::new(FakeReader::new(Some([7u8; 32])));
        assert!(matches!(link.authenticate(&master()), Err(LinkError::NotYourReader)));
    }

    #[test]
    fn unprovisioned_reader_reports_it() {
        let mut link = Link::new(FakeReader::new(None));
        assert!(matches!(link.authenticate(&master()), Err(LinkError::NotProvisioned)));
    }

    #[test]
    fn provision_then_authenticated() {
        let mut link = Link::new(FakeReader::new(None));
        link.provision(&master()).unwrap();
        assert!(link.is_authenticated());
        assert_eq!(link.port().key, Some(protocol::device_key(&master(), &CHIP)));
    }

    #[test]
    fn mode_round_trip() {
        let mut link = Link::new(provisioned());
        link.authenticate(&master()).unwrap();
        assert_eq!(link.get_mode().unwrap(), Mode::Uid);
        link.set_mode(Mode::Value).unwrap();
        assert_eq!(link.get_mode().unwrap(), Mode::Value);
    }

    #[test]
    fn write_and_read_value() {
        let mut link = Link::new(provisioned());
        link.authenticate(&master()).unwrap();
        assert_eq!(link.read_value().unwrap(), None);
        assert_eq!(link.write_value("EMP-0042").unwrap(), "025b2704");
        assert_eq!(link.read_value().unwrap(), Some("EMP-0042".to_string()));
    }

    #[test]
    fn invalid_value_never_reaches_reader() {
        let mut link = Link::new(provisioned());
        link.authenticate(&master()).unwrap();
        assert!(matches!(link.write_value("a\nb"), Err(LinkError::Invalid(_))));
        assert!(!link.port().sent.iter().any(|l| l.starts_with("@WRITE")));
    }

    #[test]
    fn device_error_is_surfaced() {
        let mut link = Link::new(provisioned()); // not authenticated yet
        match link.get_mode() {
            Err(LinkError::Device(msg)) => assert_eq!(msg, "locked"),
            other => panic!("expected device error, got {other:?}"),
        }
    }

    #[test]
    fn silent_port_times_out() {
        struct Silent;
        impl Read for Silent {
            fn read(&mut self, _: &mut [u8]) -> io::Result<usize> {
                Err(io::ErrorKind::TimedOut.into())
            }
        }
        impl Write for Silent {
            fn write(&mut self, b: &[u8]) -> io::Result<usize> { Ok(b.len()) }
            fn flush(&mut self) -> io::Result<()> { Ok(()) }
        }
        let mut link = Link::new(Silent).with_timeouts(Duration::from_millis(50), Duration::from_millis(50));
        assert!(matches!(link.authenticate(&master()), Err(LinkError::Timeout)));
    }
}
