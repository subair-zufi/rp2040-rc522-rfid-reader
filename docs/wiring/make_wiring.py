#!/usr/bin/env python3
"""Generates docs/wiring.svg (RP2040-Zero + RC522 + LED + active buzzer).

Run:  python3 docs/wiring/make_wiring.py
Then render the PNG (needs Google Chrome):
      docs/wiring/render.sh
Wires that cross get a small "hop" so it's clear they are NOT connected;
solid dots mark real joints.
"""
from pathlib import Path

W, H, OY = 1240, 820, 0          # canvas, and vertical offset under the title
HOP = 7                           # hop radius
FONT = "Helvetica, Arial, sans-serif"

C = {  # wire colours
    "3v3": "#f76707", "5v": "#e03131", "gnd": "#212529",
    "sda": "#7048e8", "sck": "#1971c2", "mosi": "#2b8a3e", "miso": "#0b7285",
    "rst": "#a61e4d", "led": "#e64980", "buz": "#66a80f", "part": "#495057",
}

out: list[str] = []
drawn: list[tuple] = []            # segments already drawn: (vertical?, fixed, lo, hi)


def y(v):
    return v + OY


def wire(points, color, width=3.5):
    """Orthogonal polyline; hops over crossings with earlier wires."""
    pts = [(x, y(v)) for x, v in points]
    d = f"M{pts[0][0]},{pts[0][1]}"
    for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
        vertical = x1 == x2
        fixed, a, b = (x1, y1, y2) if vertical else (y1, x1, x2)
        lo, hi = min(a, b), max(a, b)
        hits = []
        for v2, f2, lo2, hi2 in drawn:
            if v2 != vertical and lo + 2 < f2 < hi - 2 and lo2 + 2 < fixed < hi2 - 2:
                hits.append(f2)
        hits.sort(reverse=b < a)
        step = 1 if b > a else -1
        for h in hits:
            s, e = h - step * HOP, h + step * HOP
            if vertical:
                d += f" L{x1},{s} A{HOP},{HOP} 0 0 {1 if step > 0 else 0} {x1},{e}"
            else:
                d += f" L{s},{y1} A{HOP},{HOP} 0 0 {1 if step > 0 else 0} {e},{y1}"
        d += f" L{x2},{y2}"
        drawn.append((vertical, fixed, lo, hi))
    out.append(f'<path d="{d}" fill="none" stroke="{color}" stroke-width="{width}" '
               f'stroke-linejoin="round" stroke-linecap="round"/>')


def dot(x, v, color):
    out.append(f'<circle cx="{x}" cy="{y(v)}" r="5.5" fill="{color}"/>')


def text(x, v, s, size=14, anchor="start", weight="normal", color="#212529", extra=""):
    out.append(f'<text x="{x}" y="{y(v)}" font-family="{FONT}" font-size="{size}" '
               f'text-anchor="{anchor}" font-weight="{weight}" fill="{color}" {extra}>{s}</text>')


def pad(x, v, used):
    fill = "#f2c14e" if used else "#c9a227"
    out.append(f'<circle cx="{x}" cy="{y(v)}" r="8" fill="{fill}" stroke="#8a6d1d" stroke-width="1.5"/>')
    out.append(f'<circle cx="{x}" cy="{y(v)}" r="3" fill="#5c4813"/>')


# ---------------------------------------------------------------- RP2040-Zero
LEFT = [("5V", 160), ("GND", 188), ("3V3", 216), ("29", 244), ("28", 272),
        ("27", 300), ("26", 328), ("15", 356)]
RIGHT = [("GP0", 160), ("GP1", 188), ("GP2", 216), ("GP3", 244), ("GP4", 272),
         ("GP5", 300), ("GP6", 328), ("GP7", 356)]
USED_L = {"5V", "GND", "3V3"}
USED_R = {"GP0", "GP1", "GP2", "GP3", "GP4", "GP5", "GP6"}


def rp2040():
    out.append(f'<rect x="372" y="{y(92)}" width="76" height="46" rx="8" fill="#ced4da" stroke="#868e96" stroke-width="2"/>')
    out.append(f'<rect x="300" y="{y(120)}" width="220" height="320" rx="16" fill="#1d3a8a" stroke="#0b1f55" stroke-width="2"/>')
    out.append(f'<rect x="372" y="{y(112)}" width="76" height="30" rx="6" fill="#adb5bd" stroke="#868e96" stroke-width="2"/>')
    text(410, 104, "USB-C", 11, "middle", color="#495057")
    out.append(f'<rect x="380" y="{y(250)}" width="60" height="60" rx="4" fill="#111"/>')
    text(410, 284, "RP2040", 11, "middle", color="#adb5bd")
    text(410, 345, "RP2040-Zero", 17, "middle", "bold", "#ffffff")
    text(410, 365, "Waveshare", 12, "middle", color="#a5b4fc")
    for name, v in LEFT:
        pad(300, v, name in USED_L)
        text(316, v + 5, name, 13, "start", "bold" if name in USED_L else "normal",
             "#ffffff" if name in USED_L else "#a5b4fc")
    for name, v in RIGHT:
        pad(520, v, name in USED_R)
        text(504, v + 5, name, 13, "end", "bold" if name in USED_R else "normal",
             "#ffffff" if name in USED_R else "#a5b4fc")
    for i, name in enumerate(["14", "13", "12", "11", "10", "9", "8"]):
        x = 318 + i * 30.7
        pad(round(x), 440, False)
        text(round(x), 426, name, 10, "middle", color="#a5b4fc")


# ---------------------------------------------------------------- RC522
HEADER = [("SDA", 150), ("SCK", 180), ("MOSI", 210), ("MISO", 240), ("IRQ", 270),
          ("GND", 300), ("RST", 330), ("3.3V", 360)]


def rc522():
    out.append(f'<rect x="800" y="{y(112)}" width="380" height="306" rx="10" fill="#1c7ed6" stroke="#0b4f8a" stroke-width="2"/>')
    for i in range(4):
        m = i * 14
        out.append(f'<rect x="{985 + m}" y="{y(132 + m)}" width="{175 - 2 * m}" height="{226 - 2 * m}" rx="{28 - 4 * i}" '
                   f'fill="none" stroke="#a5d8ff" stroke-width="3" opacity="0.9"/>')
    text(1072, 392, "RFID-RC522", 17, "middle", "bold", "#ffffff")
    text(1072, 408, "13.56 MHz", 11, "middle", color="#d0ebff")
    out.append(f'<rect x="912" y="{y(318)}" width="46" height="46" rx="3" fill="#111"/>')
    for name, v in HEADER:
        pad(820, v, name != "IRQ")
        text(836, v + 5, name, 13, "start", "bold", "#ffffff" if name != "IRQ" else "#a5d8ff")
    text(872, 275, "(not used)", 11, color="#d0ebff")


# ---------------------------------------------------------------- wires
def wires():
    # Signals RP2040 -> RC522
    wire([(520, 188), (600, 188), (600, 150), (820, 150)], C["sda"])
    wire([(520, 216), (625, 216), (625, 180), (820, 180)], C["sck"])
    wire([(520, 244), (650, 244), (650, 210), (820, 210)], C["mosi"])
    wire([(520, 272), (675, 272), (675, 240), (820, 240)], C["miso"])
    wire([(520, 160), (545, 160), (545, 100), (740, 100), (740, 330), (820, 330)], C["rst"])
    # Grounds onto one rail
    wire([(300, 188), (230, 188), (230, 760), (780, 760)], C["gnd"])
    # 5V to the buzzer (+)
    wire([(300, 160), (200, 160), (200, 480), (430, 480), (430, 494)], C["5v"])
    # 3V3 up, over the top and round the RC522 to its 3.3V pin
    wire([(300, 216), (262, 216), (262, 70), (1215, 70), (1215, 450), (795, 450), (795, 360), (820, 360)], C["3v3"])
    wire([(820, 300), (780, 300), (780, 760)], C["gnd"])
    # LED: GP5 -> 330R -> LED -> GND
    wire([(520, 300), (640, 300), (640, 760)], C["led"])
    # Buzzer: GP6 -> 1k -> NPN base
    wire([(520, 328), (540, 328), (540, 620), (470, 620)], C["buz"])
    # Buzzer (-) -> collector, emitter -> GND
    wire([(430, 546), (430, 592)], C["part"], 3)
    wire([(430, 648), (430, 760)], C["gnd"])
    for x in (430, 640):
        dot(x, 760, C["gnd"])


# ---------------------------------------------------------------- parts
def resistor(x, v_top, label):
    out.append(f'<rect x="{x - 9}" y="{y(v_top)}" width="18" height="56" rx="3" fill="#f1e3c6" stroke="#8a6d1d" stroke-width="2"/>')
    for i, col in enumerate(["#862e9c", "#212529", "#e8590c"] if label.startswith("330") else ["#8a4b08", "#212529", "#e03131"]):
        out.append(f'<rect x="{x - 9}" y="{y(v_top + 10 + i * 9)}" width="18" height="5" fill="{col}"/>')
    text(x + 16, v_top + 33, label, 14, "start", "bold")


def led(x):
    v = 595
    out.append(f'<polygon points="{x - 17},{y(v)} {x + 17},{y(v)} {x},{y(v + 30)}" fill="#ff8787" stroke="#c92a2a" stroke-width="2.5"/>')
    out.append(f'<line x1="{x - 17}" y1="{y(v + 31)}" x2="{x + 17}" y2="{y(v + 31)}" stroke="#c92a2a" stroke-width="3"/>')
    for k in (0, 12):
        out.append(f'<line x1="{x + 20}" y1="{y(v + 8 + k)}" x2="{x + 34}" y2="{y(v - 4 + k)}" stroke="#c92a2a" stroke-width="2"/>')
        out.append(f'<polygon points="{x + 36},{y(v - 6 + k)} {x + 28},{y(v - 4 + k)} {x + 33},{y(v + 2 + k)}" fill="#c92a2a"/>')
    text(x + 40, v + 2, "LED", 14, "start", "bold")
    text(x + 40, v + 19, "long leg (+) up", 11.5, color="#495057")
    text(x + 40, v + 34, "short leg (−) down", 11.5, color="#495057")


def buzzer():
    cx, cv = 430, 520
    out.append(f'<circle cx="{cx}" cy="{y(cv)}" r="26" fill="#212529" stroke="#000" stroke-width="2"/>')
    out.append(f'<circle cx="{cx}" cy="{y(cv)}" r="6" fill="#495057"/>')
    text(cx + 14, cv - 12, "+", 15, "middle", "bold", "#ffffff")
    text(cx - 36, cv - 4, "Active", 14, "end", "bold")
    text(cx - 36, cv + 13, "buzzer", 14, "end", "bold")


def npn():
    cx, cv = 450, 620
    out.append(f'<circle cx="{cx}" cy="{y(cv)}" r="31" fill="#ffffff" stroke="{C["part"]}" stroke-width="2.5"/>')
    out.append(f'<line x1="470" y1="{y(cv - 18)}" x2="470" y2="{y(cv + 18)}" stroke="#212529" stroke-width="5"/>')
    out.append(f'<line x1="470" y1="{y(cv - 8)}" x2="430" y2="{y(cv - 28)}" stroke="#212529" stroke-width="3"/>')
    out.append(f'<line x1="470" y1="{y(cv + 8)}" x2="430" y2="{y(cv + 28)}" stroke="#212529" stroke-width="3"/>')
    # emitter arrow (pointing out, towards the emitter lead)
    out.append(f'<polygon points="432,{y(cv + 29)} 448,{y(cv + 28)} 440,{y(cv + 16)}" fill="#212529"/>')
    text(488, cv - 8, "B", 14, "start", "bold")
    text(418, cv - 30, "C", 14, "end", "bold")
    text(418, cv + 44, "E", 14, "end", "bold")
    text(484, cv + 46, "NPN transistor", 13, "start", "bold")
    text(484, cv + 63, "S8050 or 2N2222", 12, "start", color="#495057")


def labels():
    text(30, 36, "RFID reader wiring", 24, "start", "bold")
    text(262, 36, "RP2040-Zero  ·  RC522  ·  external LED  ·  active buzzer", 16, color="#495057")
    text(752, 94, "RST → GP0", 12, "start", "bold", C["rst"])
    text(1000, 64, "3V3 → RC522 3.3V", 13, "start", "bold", C["3v3"])
    text(207, 500, "5V", 13, "start", "bold", C["5v"])
    text(520, 808, "GND — all grounds joined", 14, "middle", "bold")
    text(648, 318, "GP5 → LED", 12, "start", "bold", C["led"])
    text(548, 400, "GP6 → buzzer", 12, "start", "bold", C["buz"])


def notes():
    x, v = 850, 500
    out.append(f'<rect x="{x - 20}" y="{y(v - 28)}" width="400" height="300" rx="10" fill="#f8f9fa" stroke="#dee2e6" stroke-width="1.5"/>')
    lines = [
        ("⚠  RC522 runs on 3V3 only, never 5V", "bold", "#c92a2a"),
        ("", "normal", "#212529"),
        ("Transistor pins (TO-92, flat face toward", "normal", "#212529"),
        ("you, legs down): E  B  C  left to right.", "normal", "#212529"),
        ("A BC547 is the reverse: C  B  E.", "normal", "#212529"),
        ("", "normal", "#212529"),
        ("3-pin buzzer module (VCC / I/O / GND)?", "bold", "#212529"),
        ("Skip the transistor and the 1 kΩ:", "normal", "#212529"),
        ("VCC → 5V,  I/O → GP6,  GND → GND.", "normal", "#212529"),
        ("", "normal", "#212529"),
        ("Wires that hop over each other are", "normal", "#495057"),
        ("not connected. Dots are joints.", "normal", "#495057"),
    ]
    for i, (s, w, col) in enumerate(lines):
        text(x, v + i * 21, s, 14, "start", w, col)
    text(x - 8, v + 250, "Power-on: 1 beep + blink = LED and buzzer wired OK", 12, color="#2b8a3e", extra='font-style="italic"')


rp2040()
rc522()
wires()
resistor(540, 495, "1 kΩ")
resistor(640, 485, "330 Ω")
led(640)
buzzer()
npn()
labels()
notes()

svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">\n'
       f'<rect width="{W}" height="{H}" fill="#ffffff"/>\n' + "\n".join(out) + "\n</svg>\n")
dest = Path(__file__).resolve().parent.parent / "wiring.svg"
dest.write_text(svg, encoding="utf-8")
print(f"wrote {dest}")
