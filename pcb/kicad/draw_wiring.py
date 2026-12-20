"""Wiring diagram (images/wiring.png) from geometry.json, which gen_board.py writes.  python3 draw_wiring.py OUT.png"""
import json, sys
import cairosvg

geo = json.load(open("geometry.json"))
W, H = geo["board"]
S, X, Y = 15, 40, 110
COLOR = {"GND": "#5b8def", "5VSB": "#b072ee", "VSYS": "#dd5f9b", "+12V": "#f0be4a", "FAN_12V": "#f0be4a", "PS_ON": "#4fcf8a", "FAN_PWM": "#f98a3c",
         "FAN_TACH": "#35c5d3", "GP18": "#f26b6b", "GP19": "#f26b6b"}
LEGEND = [("GND", "GND"), ("5VSB", "5VSB"), ("VSYS", "VSYS"), ("+12V", "+12V"), ("PS_ON", "PS_ON"), ("FAN_PWM", "FAN_PWM"),
          ("FAN_TACH", "FAN_TACH"), ("GP18", "buzzer"), ("", "signals")]
px = lambda p: (X + p[0] * S, Y + p[1] * S)
pads = {p[0]: p for p in geo["pads"]}
out = []


def text(x, y, s, size=14, color="#fff", anchor="middle", extra=""):
    s = s.replace("&", "&amp;").replace("<", "&lt;")
    out.append(f'<text x="{x:.1f}" y="{y:.1f}" font-family="DejaVu Sans, sans-serif" font-size="{size}" fill="{color}" '
               f'text-anchor="{anchor}" {extra}>{s}</text>')


def box(x1, y1, x2, y2, fill="none"):
    (a, b), (c, d) = px((x1, y1)), px((x2, y2))
    out.append(f'<rect x="{a:.1f}" y="{b:.1f}" width="{c - a:.1f}" height="{d - b:.1f}" fill="{fill}" stroke="#fff" stroke-width="2"/>')


def at(name, dx=0, dy=0, s="", **kw):   # text beside a pad
    x, y = px(pads[name][1:3])
    text(x + dx, y + dy, s, **kw)


width, height = W * S + 2 * X, Y + H * S + 130
text(width / 2, 50, "BC-250 power board v13 \u2014 57.5 \u00d7 72 mm, top view", 19, "#111")
text(width / 2, 76, "(traces on bottom, dashed = top)", 17, "#111")
out.append(f'<rect x="{X}" y="{Y}" width="{W * S}" height="{H * S}" rx="10" fill="#1f5f39" stroke="#0d3320" stroke-width="4"/>')
p21, p1 = pads["U1.21"], pads["U1.1"]
box(p21[1] - 1.6, p21[2] - 1.9, p1[1] + 1.6, p1[2] + 1.9, "#2f6f4a")
a24, a1 = pads["J5.24"], pads["J5.1"]
box(a1[1] - 2.6, a24[2] - 2.8, a1[1] + 7.6, a1[2] + 2.8)
mid = (a24[2] + a1[2]) / 2
box(a1[1] + 7.6, mid - 1.7, a1[1] + 9, mid + 1.7)
for layer in "BF":
    for net, w, pts, lay in geo["traces"]:
        if lay != layer:
            continue
        line = " ".join("%.1f,%.1f" % px(p) for p in pts)
        dash = 'stroke-dasharray="9 6" opacity=".75"' if lay == "F" else ""
        out.append(f'<polyline points="{line}" fill="none" stroke="{COLOR.get(net, "#cfd6d1")}" stroke-width="{w * 11:.1f}" '
                   f'stroke-linejoin="round" {dash}/>')
for name, x, y, size, drill, net in geo["pads"]:
    a, b = px((x, y))
    out.append(f'<circle cx="{a:.1f}" cy="{b:.1f}" r="{size * S / 2:.1f}" fill="{"#d9a94a" if net else "#a08d5d"}"/>'
               f'<circle cx="{a:.1f}" cy="{b:.1f}" r="{drill * S / 2:.1f}" fill="#1c1c1c"/>')
for x, y, r in geo["mount"]:
    a, b = px((x, y))
    out.append(f'<circle cx="{a:.1f}" cy="{b:.1f}" r="{r * S}" fill="#f2f2f2" stroke="#888" stroke-width="2"/>')
text(X + W * S / 2, Y + 24, "BACK \u2014 honeycomb wall", 13, "#bfe3cb")
cx = (px(p21[1:3])[0] + px(p1[1:3])[0]) / 2
text(cx, Y + 490, "Pico 2 WH", 16, extra='font-weight="bold"')
text(cx, Y + 512, "(on headers)", 14)
text(cx, Y + 560, "USB \u2193", 16, extra='font-weight="bold"')
at("Q1.E", -20, 5, "Q1 (E B C)", anchor="end")
at("R1.2", -18, -16, "R1 1k")
at("R2.2", 0, 36, "R2 10k")
at("R3.2", 14, -40, "R3 220\u03a9", anchor="start")
at("D1.A", -50, -22, "D1 1N5819")
for pin, s in ((10, "10 12V"), (9, "9 5VSB"), (1, "1"), (12, "12")):
    at(f"J5.{pin}", -32, 5, s, size=12, color="#f3e2a0", anchor="end")
for pin, s in ((24, "24"), (16, "16 PS_ON"), (15, "15 GND")):
    at(f"J5.{pin}", 32, 5, s, size=12, color="#f3e2a0", anchor="start")
bx, by = px((a1[1] + 8.6, mid))
text(bx, by, "latch", 12, extra=f'transform="rotate(-90 {bx} {by})"')
at("J1.2", 0, -24, "J1 button")
at("J2.1", 0, 34, "J2 TPM 9")
at("J4.2", -10, -24, "J4 \u2192 J4003")
at("J3.2", 8, 46, "J3 fan 2")
at("C1.-", 60, 5, "C1 100 \u00b5F")
at("C1.+", -13, -8, "+")
at("C2.1", 46, -14, "C2 100 nF")
at("F1.2", -4, 32, "F1")
at("J6.1", 18, -4, "J6 buzzer", anchor="start")
at("J6.1", 18, 14, "either way round", size=11, color="#bfe3cb", anchor="start")
text(X + 620, Y + H * S - 6, "FRONT \u2014 open side", 13, "#bfe3cb")
for i, (net, name) in enumerate(LEGEND):
    lx, ly = X + 190 + (i // 3) * 190, Y + H * S + 45 + (i % 3) * 28
    out.append(f'<line x1="{lx}" y1="{ly}" x2="{lx + 38}" y2="{ly}" stroke="{COLOR.get(net, "#cfd6d1")}" stroke-width="7"/>')
    text(lx + 48, ly + 5, name, 15, "#111", "start")
svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}"><rect width="100%" height="100%" fill="#fff"/>'
       + "".join(out) + "</svg>")
cairosvg.svg2png(bytestring=svg.encode(), write_to=sys.argv[1])
