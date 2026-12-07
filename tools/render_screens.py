"""Render the SliceOled screens (Radio RX / TX, Meters, Health and Setup) to PNG on a PC.

Mirrors the drawing code in SliceOled/UI.cpp and uses the same GFX fonts, so
the pictures match the display pixel for pixel (apart from tiny differences in
how triangles are filled). Used to make the screenshots in the README.

    python tools/render_screens.py        (needs Pillow: pip install pillow)

Writes docs/screen-rx.png, screen-tx.png, screen-meters.png, screen-health.png
screen-setup.png, screen-wifi.png and screen-vfo.png.
"""
import math
import os
import re

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SKETCH = os.path.join(ROOT, "SliceOled")
W = H = 360
CX, CY = W // 2, H // 2


# ---- fonts (Adafruit GFXfont headers) ----
class Font:
    def __init__(self, name):
        src = open(os.path.join(SKETCH, name + ".h"), encoding="utf-8").read()
        bm = re.search(r"Bitmaps\[\][^{]*\{(.*?)\};", src, re.S).group(1)
        self.bitmap = [int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]+", bm)]
        gl = re.search(r"Glyphs\[\][^{]*\{(.*?)\};", src, re.S).group(1)
        self.glyphs = [tuple(int(v) for v in g.split(",")) for g in re.findall(r"\{([-\d,\s]+)\}", gl)]
        self.first = 0x20


FONTS = {n: Font(n) for n in ["FreeSans9pt7b", "FreeSans12pt7b", "FreeSansBold12pt7b",
                              "FreeSansBold18pt7b", "FreeSansBold24pt7b"]}
F9, F12, B12, B18, B24 = (FONTS[n] for n in ["FreeSans9pt7b", "FreeSans12pt7b", "FreeSansBold12pt7b",
                                               "FreeSansBold18pt7b", "FreeSansBold24pt7b"])


def rgb(h):
    return ((h >> 16) & 255, (h >> 8) & 255, h & 255)


BLACK = (0, 0, 0)
TEXT, MUTED, DIM, LABEL, WARN = rgb(0xF1EFE8), rgb(0x888780), rgb(0x444441), rgb(0xB4B2A9), rgb(0xF09595)
SEG_OFF, RX_COL, OVER_COL = rgb(0x262624), rgb(0x5DCAA5), rgb(0xF0997B)
TX_COL, PWR_COL, OK_COL = rgb(0xF09595), rgb(0xFAC775), rgb(0x97C459)


def lround(v):
    return int(math.floor(v + 0.5)) if v >= 0 else -int(math.floor(-v + 0.5))


class Screen:
    def __init__(self):
        self.img = Image.new("RGB", (W, H), BLACK)
        self.d = ImageDraw.Draw(self.img)
        self.px = self.img.load()

    # -- primitives --
    def pixel(self, x, y, c):
        if 0 <= x < W and 0 <= y < H:
            self.px[x, y] = c

    def fill_rect(self, x, y, w, h, c):
        if w > 0 and h > 0:
            self.d.rectangle([x, y, x + w - 1, y + h - 1], fill=c)

    def fill_tri(self, a, b, c, col):
        self.d.polygon([a, b, c], fill=col)

    def fill_round_rect(self, x, y, w, h, r, c):
        self.d.rounded_rectangle([x, y, x + w - 1, y + h - 1], radius=r, fill=c)

    def circle(self, x, y, r, c, fill=False):
        if fill:
            self.d.ellipse([x - r, y - r, x + r, y + r], fill=c)
        else:
            self.d.ellipse([x - r, y - r, x + r, y + r], outline=c)

    # -- text, as Arduino_GFX does it --
    def text_width(self, s, f):
        x, maxx = 0, -1
        for ch in s:
            g = f.glyphs[ord(ch) - f.first]
            off, gw, gh, adv, xo, yo = g
            if gw and gh:
                maxx = max(maxx, x + xo + gw - 1)
            x += adv
        return maxx + 1

    def text(self, s, x, base, f, col):
        for ch in s:
            off, gw, gh, adv, xo, yo = f.glyphs[ord(ch) - f.first]
            bit, bits = 0, 0
            for yy in range(gh):
                for xx in range(gw):
                    if not (bit & 7):
                        bits = f.bitmap[off]
                        off += 1
                    if bits & 0x80:
                        self.pixel(x + xo + xx, base + yo + yy, col)
                    bits = (bits << 1) & 0xFF
                    bit += 1
            x += adv

    def text_c(self, s, cx, base, f, col):
        self.text(s, cx - self.text_width(s, f) // 2, base, f, col)


def polar(deg, r):
    a = deg * math.pi / 180.0
    return CX + lround(r * math.sin(a)), CY - lround(r * math.cos(a))


ARC_START, ARC_SWEEP, ARC_R0, ARC_R1, SEGS = -135.0, 270.0, 148, 172, 45


def sector(s, a0, a1, r0, r1, col):
    steps = max(1, math.ceil((a1 - a0) / 2.0))
    for i in range(steps):
        aa, ab = a0 + (a1 - a0) * i / steps, a0 + (a1 - a0) * (i + 1) / steps
        o1, o2, i1, i2 = polar(aa, r1), polar(ab, r1), polar(aa, r0), polar(ab, r0)
        s.fill_tri(o1, o2, i1, col)
        s.fill_tri(i1, o2, i2, col)


def frac_to_deg(f):
    return ARC_START + ARC_SWEEP * f


def arc_gauge(s, value, peak, col_fn):
    step, gap = ARC_SWEEP / SEGS, 1.6
    for i in range(SEGS):
        mid = (i + 0.5) / SEGS
        lit = value is not None and mid <= value
        a0, a1 = ARC_START + i * step + gap / 2, ARC_START + (i + 1) * step - gap / 2
        sector(s, a0, a1, ARC_R0, ARC_R1, col_fn(mid) if lit else SEG_OFF)
    if peak is not None and peak > 0.01:
        a = frac_to_deg(min(peak, 1.0))
        sector(s, a - 0.9, a + 0.9, ARC_R0 - 3, ARC_R1 + 3, TEXT)


def arc_label(s, frac, txt, col):
    x, y = polar(frac_to_deg(frac), 131)
    s.text_c(txt, x, y + 6, F9, col)


def hbar(s, cx, y, half_w, h, value, peak, col_fn):
    n = 24
    seg_w = (2.0 * half_w) / n
    for i in range(n):
        mid = (i + 0.5) / n
        lit = value is not None and mid <= value
        x0 = cx - half_w + int(i * seg_w) + 1
        s.fill_rect(x0, y, max(1, int(seg_w) - 2), h, col_fn(mid) if lit else SEG_OFF)
    if peak is not None and peak > 0.01:
        x = cx - half_w + int(min(peak, 1.0) * 2 * half_w)
        s.fill_rect(x - 1, y - 3, 3, h + 6, TEXT)


def clamp(v, lo, hi):
    return max(lo, min(hi, v))


def s_frac(dbm):
    f = (dbm + 127) / 54 * 0.6 if dbm <= -73 else 0.6 + (dbm + 73) / 60 * 0.4
    return clamp(f, 0, 1)


def s_col(f): return RX_COL if f <= 0.6 else OVER_COL
def pwr_col(f): return PWR_COL if f <= 0.9 else WARN
def swr_frac(v): return clamp((v - 1) / 2, 0, 1)
def swr_col(f): return OK_COL if f < 0.25 else (PWR_COL if f < 0.5 else WARN)
def mic_frac(db): return clamp((db + 40) / 45, 0, 1)
def mic_col(f): return RX_COL if f < 30 / 45 else (OK_COL if f <= 40 / 45 else WARN)


def badge(s, cx, y, txt, bg):
    w = s.text_width(txt, B12) + 22
    s.fill_round_rect(cx - w // 2, y - 14, w, 28, 14, bg)
    s.text_c(txt, cx, y + 8, B12, BLACK)


def slice_header(s, y, col, letter, mode):
    mw = s.text_width(mode, B12) if mode else 0
    total = 26 + (8 + mw if mw else 0)
    x0 = CX - total // 2
    s.fill_round_rect(x0, y - 19, 26, 26, 6, col)
    s.text_c(letter, x0 + 13, y, B12, BLACK)
    if mw:
        s.text(mode, x0 + 34, y, B12, col)


def fmt_freq(mhz):
    hz = lround(mhz * 1e6)
    return "%d.%03d.%03d" % (hz // 1000000, (hz // 1000) % 1000, hz % 1000)


def dots(s, active, count=4):
    for i in range(count):
        x, y = CX + i * 16 - (count - 1) * 8, H - 24
        s.circle(x, y, 4, TEXT if i == active else MUTED, fill=(i == active))


def draw_rx(disp_dbm, peak_dbm, letter, mode, mhz, station):
    s = Screen()
    arc_gauge(s, s_frac(disp_dbm), s_frac(peak_dbm), s_col)
    labs = ["1", "3", "5", "7", "9", "+20", "+40", "+60"]
    dbm = [-121, -109, -97, -85, -73, -53, -33, -13]
    for i in range(8):
        arc_label(s, s_frac(dbm[i]), labs[i], LABEL if i < 5 else OVER_COL)
    slice_header(s, 110, RX_COL, letter, mode)
    d = peak_dbm
    txt = "S%d" % clamp(math.floor((d + 127) / 6), 0, 9) if d <= -73 else "S9+%d" % lround(d + 73)
    s.text_c(txt, CX, 170, B24, OVER_COL if d > -73 else TEXT)
    s.text_c("%.0f dBm" % d, CX, 196, F12, MUTED)
    s.text_c(fmt_freq(mhz), CX, 238, B18, TEXT)
    if s.text_width(station, F9) < 140:
        s.text_c(station, CX, 262, F9, MUTED)
    badge(s, CX, 296, "RX", RX_COL)
    dots(s, 0)
    return s.img


def draw_tx(fwd_w, peak_w, fs, swr, mic_db, mic_peak, letter, mode, mhz):
    s = Screen()
    arc_gauge(s, clamp(fwd_w / fs, 0, 1), clamp(peak_w / fs, 0, 1), pwr_col)
    for i in range(5):
        arc_label(s, i / 4, "%.0f" % (fs * i / 4), WARN if i == 4 else LABEL)
    slice_header(s, 106, TX_COL, letter, mode)
    s.text_c(("%.1f W" if peak_w < 10 else "%.0f W") % peak_w, CX, 158, B24, PWR_COL)
    s.text("SWR", CX - 85, 186, F9, MUTED)
    sf = swr_frac(swr)
    t = "%.2f" % swr
    s.text(t, CX + 85 - s.text_width(t, B12), 188, B12, swr_col(sf))
    hbar(s, CX, 196, 85, 9, sf, None, swr_col)
    s.text("MIC", CX - 85, 228, F9, MUTED)
    t = "%.0f dB" % mic_peak
    s.text(t, CX + 85 - s.text_width(t, B12), 230, B12, mic_col(mic_frac(mic_peak)))
    hbar(s, CX, 238, 85, 9, mic_frac(mic_db), mic_frac(mic_peak), mic_col)
    s.text_c(fmt_freq(mhz), CX, 270, F12, TEXT)
    badge(s, CX, 300, "TX", TX_COL)
    dots(s, 0)
    return s.img


def fw_version():
    src = open(os.path.join(SKETCH, "version.h"), encoding="utf-8").read()
    return re.search(r'FW_VERSION\s+"([^"]+)"', src).group(1)


def draw_setup(ip, nickname, model, radio_ip):
    s = Screen()
    s.circle(CX, CY, 173, DIM)
    s.text_c("setup", CX, 66, F9, MUTED)
    s.text_c("To choose your radio, open", CX, 104, F9, TEXT)
    s.text_c("a web browser and go to", CX, 126, F9, TEXT)
    s.text_c(ip, CX, 172, B18 if s.text_width(ip, B18) <= 300 else B12, RX_COL)
    s.text_c("or  sliceoled.local", CX, 200, F12, MUTED)
    s.fill_rect(CX - 110, 220, 220, 1, DIM)
    name = (nickname or "radio") + ("  " + model if model else "")
    s.text_c(name, CX, 248, B12, TEXT)
    s.text_c(radio_ip, CX, 272, F9, MUTED)
    s.text_c("version " + fw_version(), CX, 306, F9, MUTED)
    dots(s, 3)
    return s.img


def draw_wifi_setup(ap_name):
    s = Screen()
    s.circle(CX, CY, 173, DIM)
    s.text_c("setup", CX, 66, F9, MUTED)
    s.text_c("Wi-Fi setup", CX, 102, B12, TEXT)
    s.text_c("On your phone, join Wi-Fi", CX, 132, F9, TEXT)
    s.text_c(ap_name, CX, 166, B18, RX_COL)
    s.text_c("then open", CX, 196, F9, TEXT)
    s.text_c("192.168.4.1", CX, 230, B18, RX_COL)
    s.text_c("and choose your network", CX, 262, F9, MUTED)
    s.text_c("version " + fw_version(), CX, 306, F9, MUTED)
    dots(s, 3)
    return s.img


ROW_HALF = 112


def comp_frac(db): return clamp(db / 25, 0, 1)
def comp_col(f): return OK_COL if f <= 15 / 25 else (PWR_COL if f <= 20 / 25 else WARN)


def row_text(s, y, label, value, col):
    s.text(label, CX - ROW_HALF, y, F9, MUTED)
    s.text(value, CX + ROW_HALF - s.text_width(value, B12), y, B12, col)


def draw_meters(tx, s_dbm, s_peak, fwd_w, peak_w, fs, mic_db, mic_peak, comp, comp_peak):
    s = Screen()
    s.circle(CX, CY, 173, DIM)
    s.text_c("meters", CX, 58, F9, MUTED)
    y0, dy, bh = 98, 52, 12
    if tx or s_peak is None:
        row_text(s, y0, "S-METER", "--", MUTED)
        hbar(s, CX, y0 + 8, ROW_HALF, bh, None, None, s_col)
    else:
        d = s_peak
        t = "S%d" % clamp(math.floor((d + 127) / 6), 0, 9) if d <= -73 else "S9+%d" % lround(d + 73)
        row_text(s, y0, "S-METER", t, OVER_COL if d > -73 else TEXT)
        hbar(s, CX, y0 + 8, ROW_HALF, bh, s_frac(s_dbm), s_frac(s_peak), s_col)
    if tx:
        row_text(s, y0 + dy, "RF POWER", ("%.1f W" if peak_w < 10 else "%.0f W") % peak_w, PWR_COL)
        hbar(s, CX, y0 + dy + 8, ROW_HALF, bh, clamp(fwd_w / fs, 0, 1), clamp(peak_w / fs, 0, 1), pwr_col)
    else:
        row_text(s, y0 + dy, "RF POWER", "--", MUTED)
        hbar(s, CX, y0 + dy + 8, ROW_HALF, bh, None, None, pwr_col)
    row_text(s, y0 + 2 * dy, "MIC", "%.0f dB" % mic_peak, mic_col(mic_frac(mic_peak)))
    hbar(s, CX, y0 + 2 * dy + 8, ROW_HALF, bh, mic_frac(mic_db), mic_frac(mic_peak), mic_col)
    if tx:
        row_text(s, y0 + 3 * dy, "COMP", "%.0f dB" % comp_peak, comp_col(comp_frac(comp_peak)))
        hbar(s, CX, y0 + 3 * dy + 8, ROW_HALF, bh, comp_frac(comp), comp_frac(comp_peak), comp_col)
    else:
        row_text(s, y0 + 3 * dy, "COMP", "--", MUTED)
        hbar(s, CX, y0 + 3 * dy + 8, ROW_HALF, bh, None, None, comp_col)
    badge(s, CX, 306, "TX" if tx else "RX", TX_COL if tx else RX_COL)
    dots(s, 1)
    return s.img


def volt_col(v): return WARN if (v < 12.5 or v > 14.8) else (PWR_COL if v < 13.0 else OK_COL)
def temp_col(c): return WARN if c > 70 else (PWR_COL if c > 55 else TEXT)


def draw_health(name, supply, tx_low, pa_amps, pa_temp, fet_temp, fan, pa_status, state="RX"):
    s = Screen()
    s.circle(CX, CY, 173, DIM)
    s.text_c("radio health", CX, 58, F9, MUTED)
    s.text_c(name, CX, 92, B12, TEXT)
    rows = [("Supply", "%.2f V" % supply, volt_col(supply))]
    if tx_low is not None: rows.append(("TX low", "%.2f V" % tx_low, volt_col(tx_low)))
    if pa_amps is not None: rows.append(("PA current", "%.1f A" % pa_amps, TEXT))
    rows.append(("PA temp", "%.0f C" % pa_temp, temp_col(pa_temp)))
    if fet_temp is not None: rows.append(("PA FETs", "%.0f C" % fet_temp, temp_col(fet_temp)))
    rows.append(("Fan", "%.0f rpm" % fan, TEXT))
    n = len(rows)
    dy = min(34, 140 // (n - 1)) if n > 1 else 0
    y = 130 + (140 - dy * (n - 1)) // 2
    for label, value, col in rows:
        s.text(label, CX - ROW_HALF, y, F12, MUTED)
        s.text(value, CX + ROW_HALF - s.text_width(value, B12), y, B12, col)
        y += dy
    if pa_status is not None and pa_status > 0:
        badge(s, CX, 306, "PA FAULT %X" % pa_status, WARN)
    elif pa_status == 0:
        badge(s, CX, 306, "PA OK", OK_COL)
    else:
        badge(s, CX, 306, state, {"TX": TX_COL, "RX": RX_COL}.get(state, PWR_COL))
    dots(s, 2)
    return s.img


# ---- VFO mode (mirrors drawVfo / vfoButtonRect) ----
VFO_COL, BTN_BG = rgb(0x4FC3F7), rgb(0x1C2B33)
SLOT_DEG, SLOT_R, BTN_W, BTN_H = [180, 140, 220, 100, 260], 128, 78, 38


def ring(s, x, y, r, thick, col):
    for i in range(thick):
        s.circle(x, y, r - i, col)


def button_rect(i):
    a = SLOT_DEG[i % len(SLOT_DEG)] * math.pi / 180
    cx = W // 2 + lround(SLOT_R * math.sin(a))
    cy = H // 2 - lround(SLOT_R * math.cos(a))
    return cx - BTN_W // 2, cy - BTN_H // 2, BTN_W, BTN_H


def draw_vfo(disp_dbm, peak_dbm, letter, mode, hz, buttons):
    s = Screen()
    ring(s, CX, CY, 177, 4, VFO_COL)
    hbar(s, CX, 62, 70, 7, s_frac(disp_dbm), s_frac(peak_dbm), s_col)
    slice_header(s, 100, VFO_COL, letter, mode)
    s.text_c("%d.%03d.%03d" % (hz // 1000000, (hz // 1000) % 1000, hz % 1000), CX, 170, B24, TEXT)
    s.text_c("tap here to exit", CX, 200, F9, DIM)
    badge(s, CX, 232, "VFO", VFO_COL)
    for i, (label, on) in enumerate(buttons):
        x, y, w, h = button_rect(i)
        s.fill_round_rect(x, y, w, h, h // 2, BTN_BG)
        s.d.rounded_rectangle([x, y, x + w - 1, y + h - 1], radius=h // 2, outline=VFO_COL if on else DIM)
        s.text_c(label, x + w // 2, y + h // 2 + 6, F9, TEXT if on else DIM)
    return s.img


def framed(img, scale=2, pad=36):
    """Round screen inside a dark bezel, enlarged for the README."""
    big = img.resize((W * scale, H * scale), Image.NEAREST)
    size = W * scale + 2 * pad
    ss = 4  # supersampled masks for smooth edges
    out = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    bezel = Image.new("L", (size * ss, size * ss), 0)
    ImageDraw.Draw(bezel).ellipse([0, 0, size * ss - 1, size * ss - 1], fill=255)
    out.paste((38, 38, 40, 255), (0, 0), bezel.resize((size, size), Image.LANCZOS))
    ring = Image.new("L", (size * ss, size * ss), 0)
    ImageDraw.Draw(ring).ellipse([6 * ss, 6 * ss, (size - 6) * ss - 1, (size - 6) * ss - 1], fill=255)
    out.paste((20, 20, 21, 255), (0, 0), ring.resize((size, size), Image.LANCZOS))
    m = Image.new("L", (W * scale * ss, H * scale * ss), 0)
    ImageDraw.Draw(m).ellipse([0, 0, W * scale * ss - 1, H * scale * ss - 1], fill=255)
    out.paste(big, (pad, pad), m.resize((W * scale, H * scale), Image.LANCZOS))
    return out


if __name__ == "__main__":
    docs = os.path.join(ROOT, "docs")
    os.makedirs(docs, exist_ok=True)
    rx = draw_rx(disp_dbm=-66, peak_dbm=-61, letter="A", mode="USB", mhz=14.225, station="SmartSDR-Win")
    tx = draw_tx(fwd_w=72, peak_w=86, fs=120, swr=1.32, mic_db=-12, mic_peak=-6, letter="A", mode="USB", mhz=14.225)
    framed(rx).save(os.path.join(docs, "screen-rx.png"))
    framed(tx).save(os.path.join(docs, "screen-tx.png"))
    setup = draw_setup(ip="192.168.1.142", nickname="Shack", model="FLEX-6600", radio_ip="192.168.1.50")
    framed(setup).save(os.path.join(docs, "screen-setup.png"))
    meters = draw_meters(tx=True, s_dbm=None, s_peak=None, fwd_w=78, peak_w=92, fs=120,
                         mic_db=-14, mic_peak=-5, comp=7, comp_peak=10)
    framed(meters).save(os.path.join(docs, "screen-meters.png"))
    health = draw_health(name="Shack  FLEX-6600", supply=13.95, tx_low=13.41, pa_amps=None,
                         pa_temp=34, fet_temp=None, fan=1050, pa_status=None, state="RX")
    framed(health).save(os.path.join(docs, "screen-health.png"))
    framed(draw_wifi_setup("SliceOled-3F2A")).save(os.path.join(docs, "screen-wifi.png"))
    vfo = draw_vfo(disp_dbm=-82, peak_dbm=-79, letter="A", mode="USB", hz=14225300,
                   buttons=[("100 Hz", True), ("SLICE", True), ("EXIT", True)])
    framed(vfo).save(os.path.join(docs, "screen-vfo.png"))
    print("wrote docs/screen-rx/tx/meters/health/setup/wifi/vfo.png")
