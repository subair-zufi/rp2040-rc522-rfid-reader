//! RFID Reader Config — desktop app for the RP2040 + RC522 reader.
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::sync::mpsc::{self, Receiver, Sender};
use std::thread;

use eframe::egui;
use rfid_config::link::{self, LinkError, PortInfo};
use rfid_config::protocol::{self, Mode, VALUE_MAX};

mod secret {
    include!(concat!(env!("OUT_DIR"), "/secret.rs"));
}

enum Job {
    Connect(String),
    #[cfg(not(feature = "public"))]
    Provision,
    SetMode(Mode),
    Write(String),
    Read,
    Disconnect,
}

enum Event {
    Connected { chip: String, fw: String, mode: Mode },
    NeedsProvision,
    NotYours,
    Disconnected,
    ModeSaved(Mode),
    Written { uid: String },
    ReadDone(Option<String>),
    Failed(String),
}

/// Owns the serial link; runs jobs off the UI thread so the window never freezes.
fn worker(master: [u8; 32], jobs: Receiver<Job>, events: Sender<Event>, ctx: egui::Context) {
    let mut port_name: Option<String> = None;
    let mut link = None;
    let send = |e: Event| {
        let _ = events.send(e);
        ctx.request_repaint();
    };
    for job in jobs {
        match job {
            Job::Connect(name) => {
                link = None;
                port_name = Some(name.clone());
                match link::open(&name) {
                    Err(e) => send(Event::Failed(e.to_string())),
                    Ok(mut l) => match l.authenticate(&master) {
                        Ok(id) => {
                            send(Event::Connected {
                                chip: hex::encode(id.chip_id),
                                fw: id.fw,
                                mode: id.mode,
                            });
                            link = Some(l);
                        }
                        Err(LinkError::NotProvisioned) => {
                            // Keep the port open so "Provision this reader" can use it.
                            send(Event::NeedsProvision);
                            link = Some(l);
                        }
                        Err(LinkError::NotYourReader) => send(Event::NotYours),
                        Err(e) => send(Event::Failed(e.to_string())),
                    },
                }
            }
            Job::Disconnect => {
                link = None;
                send(Event::Disconnected);
            }
            job => {
                let Some(l) = link.as_mut() else {
                    send(Event::Failed("not connected".into()));
                    continue;
                };
                let result = match job {
                    #[cfg(not(feature = "public"))]
                    Job::Provision => l.provision(&master).map(|id| Event::Connected {
                        chip: hex::encode(id.chip_id),
                        fw: id.fw,
                        mode: id.mode,
                    }),
                    Job::SetMode(m) => l.set_mode(m).map(|_| Event::ModeSaved(m)),
                    Job::Write(v) => l.write_value(&v).map(|uid| Event::Written { uid }),
                    Job::Read => l.read_value().map(Event::ReadDone),
                    Job::Connect(_) | Job::Disconnect => unreachable!(),
                };
                match result {
                    Ok(ev) => send(ev),
                    Err(LinkError::Io(e)) => {
                        link = None;
                        let p = port_name.clone().unwrap_or_default();
                        send(Event::Failed(format!("lost the reader on {p}: {e}")));
                        send(Event::Disconnected);
                    }
                    Err(e) => send(Event::Failed(e.to_string())),
                }
            }
        }
    }
}

#[derive(PartialEq)]
enum Status {
    Disconnected,
    Connected { chip: String, fw: String },
    NeedsProvision,
    NotYours,
}

struct ConfigApp {
    jobs: Option<Sender<Job>>,
    events: Option<Receiver<Event>>,
    ports: Vec<PortInfo>,
    selected: Option<String>,
    status: Status,
    mode: Mode,
    value: String,
    message: String,
    message_is_error: bool,
    busy: bool,
}

impl ConfigApp {
    fn new(cc: &eframe::CreationContext<'_>) -> Self {
        let (jobs, events) = match secret::MASTER {
            Some(master) => {
                let (jtx, jrx) = mpsc::channel();
                let (etx, erx) = mpsc::channel();
                let ctx = cc.egui_ctx.clone();
                thread::spawn(move || worker(master, jrx, etx, ctx));
                (Some(jtx), Some(erx))
            }
            None => (None, None),
        };
        let mut app = ConfigApp {
            jobs,
            events,
            ports: vec![],
            selected: None,
            status: Status::Disconnected,
            mode: Mode::Uid,
            value: String::new(),
            message: String::new(),
            message_is_error: false,
            busy: false,
        };
        app.refresh_ports();
        app
    }

    fn refresh_ports(&mut self) {
        self.ports = link::list_ports();
        let still_there = self.selected.as_ref().is_some_and(|s| self.ports.iter().any(|p| &p.name == s));
        if !still_there {
            self.selected = self.ports.iter().find(|p| p.is_rp2040).map(|p| p.name.clone());
        }
    }

    fn run(&mut self, job: Job, note: &str) {
        let Some(tx) = self.jobs.clone() else { return };
        self.busy = true;
        self.info(note);
        let _ = tx.send(job);
    }

    fn info(&mut self, m: &str) {
        self.message = m.to_string();
        self.message_is_error = false;
    }

    fn error(&mut self, m: &str) {
        self.message = m.to_string();
        self.message_is_error = true;
    }

    fn drain_events(&mut self) {
        let Some(rx) = &self.events else { return };
        let evs: Vec<Event> = rx.try_iter().collect();
        for ev in evs {
            self.busy = false;
            match ev {
                Event::Connected { chip, fw, mode } => {
                    self.mode = mode;
                    self.status = Status::Connected { chip, fw };
                    self.info("Connected.");
                }
                Event::NeedsProvision => {
                    self.status = Status::NeedsProvision;
                    if cfg!(feature = "public") {
                        self.error("This reader hasn't been set up for this app. Ask whoever supplied it to set it up.");
                    } else {
                        self.info("This reader has no key yet. Provision it to lock it to this app.");
                    }
                }
                Event::NotYours => {
                    self.status = Status::NotYours;
                    self.error("This reader is not locked to your key. The app won't work with it.");
                }
                Event::Disconnected => self.status = Status::Disconnected,
                Event::ModeSaved(m) => {
                    self.mode = m;
                    self.info(match m {
                        Mode::Uid => "Saved: the reader now types the card UID.",
                        Mode::Value => "Saved: the reader now types the written value (UID if a card has none).",
                    });
                }
                Event::Written { uid } => self.info(&format!("Written to card {uid}.")),
                Event::ReadDone(Some(v)) => self.info(&format!("Card value: {v}")),
                Event::ReadDone(None) => self.info("This card has no written value."),
                Event::Failed(e) => self.error(&e),
            }
        }
    }
}

impl eframe::App for ConfigApp {
    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        self.drain_events();
        egui::CentralPanel::default().show(ui, |ui| {
            ui.heading("RFID Reader Config");
            ui.add_space(6.0);

            if self.jobs.is_none() {
                ui.colored_label(
                    egui::Color32::RED,
                    "No secret key built in. Run `cargo run --bin genkey` in app/, then rebuild.",
                );
                return;
            }

            // --- Reader --------------------------------------------------
            ui.group(|ui| {
                ui.label(egui::RichText::new("Reader").strong());
                ui.horizontal(|ui| {
                    let current = self
                        .selected
                        .as_ref()
                        .and_then(|s| self.ports.iter().find(|p| &p.name == s))
                        .map(|p| p.label.clone())
                        .unwrap_or_else(|| "Select a port…".into());
                    egui::ComboBox::from_id_salt("port")
                        .selected_text(current)
                        .width(320.0)
                        .show_ui(ui, |ui| {
                            for p in &self.ports {
                                ui.selectable_value(&mut self.selected, Some(p.name.clone()), &p.label);
                            }
                        });
                    if ui.button("⟳").on_hover_text("Refresh ports").clicked() {
                        self.refresh_ports();
                    }
                    let connected = matches!(self.status, Status::Connected { .. } | Status::NeedsProvision);
                    if connected {
                        if ui.add_enabled(!self.busy, egui::Button::new("Disconnect")).clicked() {
                            self.run(Job::Disconnect, "");
                        }
                    } else if ui
                        .add_enabled(!self.busy && self.selected.is_some(), egui::Button::new("Connect"))
                        .clicked()
                    {
                        let p = self.selected.clone().unwrap();
                        self.run(Job::Connect(p), "Connecting…");
                    }
                });
                match &self.status {
                    Status::Disconnected => {
                        ui.label("Not connected.");
                    }
                    Status::Connected { chip, fw } => {
                        ui.colored_label(
                            egui::Color32::from_rgb(0, 140, 60),
                            format!("✔ Connected: reader {chip}, firmware {fw}, locked to you"),
                        );
                    }
                    Status::NeedsProvision => {
                        ui.horizontal(|ui| {
                            ui.label("This reader has no key yet.");
                            #[cfg(not(feature = "public"))]
                            if ui.add_enabled(!self.busy, egui::Button::new("Provision this reader")).clicked() {
                                self.run(Job::Provision, "Provisioning…");
                            }
                        });
                    }
                    Status::NotYours => {
                        ui.colored_label(egui::Color32::RED, "✘ Not your reader");
                    }
                }
            });

            let ready = matches!(self.status, Status::Connected { .. }) && !self.busy;
            ui.add_space(6.0);

            // --- Output mode ---------------------------------------------
            ui.add_enabled_ui(ready, |ui| {
                ui.group(|ui| {
                    ui.label(egui::RichText::new("Output mode").strong());
                    let mut m = self.mode;
                    ui.radio_value(&mut m, Mode::Uid, "Card UID (default)");
                    ui.radio_value(&mut m, Mode::Value, "Written value (falls back to UID)");
                    if m != self.mode {
                        self.run(Job::SetMode(m), "Saving…");
                    }
                });
            });
            ui.add_space(6.0);

            // --- Write card ----------------------------------------------
            ui.add_enabled_ui(ready, |ui| {
                ui.group(|ui| {
                    ui.label(egui::RichText::new("Write card").strong());
                    ui.horizontal(|ui| {
                        ui.add(egui::TextEdit::singleline(&mut self.value).desired_width(320.0).hint_text("Value to store on the card"));
                        ui.label(format!("{} / {VALUE_MAX}", self.value.chars().count()));
                    });
                    let check = protocol::validate_value(&self.value);
                    if let Err(e) = &check {
                        ui.colored_label(egui::Color32::RED, e.to_string());
                    }
                    ui.horizontal(|ui| {
                        if ui.add_enabled(check.is_ok() && !self.value.is_empty(), egui::Button::new("Write")).clicked() {
                            let v = self.value.clone();
                            self.run(Job::Write(v), "Tap a card on the reader now…");
                        }
                        if ui.button("Read card").clicked() {
                            self.run(Job::Read, "Tap a card on the reader now…");
                        }
                    });
                });
            });

            ui.add_space(10.0);
            if !self.message.is_empty() {
                let color = if self.message_is_error { egui::Color32::RED } else { ui.visuals().text_color() };
                ui.colored_label(color, &self.message);
            }
            if self.busy {
                ui.spinner();
            }
        });
    }
}

fn main() -> eframe::Result {
    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_inner_size([520.0, 420.0])
            .with_title("RFID Reader Config"),
        ..Default::default()
    };
    eframe::run_native("RFID Reader Config", options, Box::new(|cc| Ok(Box::new(ConfigApp::new(cc)))))
}
