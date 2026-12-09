"""Build 'SEM motor controller firmware - equations and architecture' PDF."""
import sys
from reportlab.lib import colors
from reportlab.lib.enums import TA_CENTER, TA_LEFT
from reportlab.lib.pagesizes import letter
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.units import inch
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.graphics.shapes import Drawing, Rect, Line, Polygon, String, Group
from reportlab.platypus import (BaseDocTemplate, Frame, PageTemplate, Paragraph, Spacer, Table,
                                TableStyle, PageBreak, KeepTogether, CondPageBreak)
from reportlab.platypus.tableofcontents import TableOfContents

OUT = sys.argv[1]
F = "C:/Windows/Fonts/"
pdfmetrics.registerFont(TTFont("Body", F + "segoeui.ttf"))
pdfmetrics.registerFont(TTFont("Body-B", F + "segoeuib.ttf"))
pdfmetrics.registerFont(TTFont("Body-I", F + "segoeuii.ttf"))
pdfmetrics.registerFont(TTFont("Body-BI", F + "segoeuiz.ttf"))
pdfmetrics.registerFont(TTFont("Math", F + "cambria.ttc", subfontIndex=0))
pdfmetrics.registerFont(TTFont("Math-I", F + "cambriai.ttf"))
pdfmetrics.registerFont(TTFont("Math-B", F + "cambriab.ttf"))
pdfmetrics.registerFont(TTFont("Math-BI", F + "cambriaz.ttf"))
pdfmetrics.registerFont(TTFont("Mono", F + "consola.ttf"))
pdfmetrics.registerFont(TTFont("Mono-B", F + "consolab.ttf"))
from reportlab.pdfbase.pdfmetrics import registerFontFamily
registerFontFamily("Body", normal="Body", bold="Body-B", italic="Body-I", boldItalic="Body-BI")
registerFontFamily("Math", normal="Math", bold="Math-B", italic="Math-I", boldItalic="Math-BI")
registerFontFamily("Mono", normal="Mono", bold="Mono-B", italic="Mono", boldItalic="Mono-B")

# ---------------------------------------------------------------- palette
INK = colors.HexColor("#1F2933")
MUTED = colors.HexColor("#52606D")
LINE = colors.HexColor("#9AA5B1")
ACCENT = colors.HexColor("#1D4E89")
EQBG = colors.HexColor("#F1F5F9")
C_APP = colors.HexColor("#DCEBFA")
C_MW = colors.HexColor("#E6E1F7")
C_BSP = colors.HexColor("#DDF2E3")
C_HAL = colors.HexColor("#FCEBD2")
C_CORE = colors.HexColor("#ECEFF3")
C_HW = colors.HexColor("#F7DCDC")
C_EXT = colors.HexColor("#FFFFFF")
C_WARN = colors.HexColor("#FDECEC")

# ---------------------------------------------------------------- styles
S = {}
S["body"] = ParagraphStyle("body", fontName="Body", fontSize=9.5, leading=13.2, textColor=INK, spaceAfter=5)
S["small"] = ParagraphStyle("small", parent=S["body"], fontSize=8.3, leading=11, spaceAfter=2)
S["cell"] = ParagraphStyle("cell", parent=S["body"], fontSize=8.3, leading=10.6, spaceAfter=0)
S["cellb"] = ParagraphStyle("cellb", parent=S["cell"], fontName="Body-B")
S["title"] = ParagraphStyle("title", fontName="Body-B", fontSize=24, leading=29, textColor=INK, spaceAfter=6)
S["subtitle"] = ParagraphStyle("subtitle", fontName="Body", fontSize=12, leading=16, textColor=MUTED, spaceAfter=18)
S["h1"] = ParagraphStyle("h1", fontName="Body-B", fontSize=15, leading=19, textColor=ACCENT, spaceBefore=4, spaceAfter=8)
S["h2"] = ParagraphStyle("h2", fontName="Body-B", fontSize=11.5, leading=15, textColor=INK, spaceBefore=8, spaceAfter=4)
S["eqtitle"] = ParagraphStyle("eqtitle", fontName="Body-B", fontSize=9.8, leading=13, textColor=INK, spaceBefore=6, spaceAfter=3)
S["eq"] = ParagraphStyle("eq", fontName="Math", fontSize=11.5, leading=16, alignment=TA_CENTER, textColor=INK)
S["code"] = ParagraphStyle("code", fontName="Mono", fontSize=7.8, leading=10, textColor=MUTED, spaceAfter=1)
S["caption"] = ParagraphStyle("caption", parent=S["small"], textColor=MUTED, alignment=TA_LEFT, spaceBefore=3, spaceAfter=8)
S["toc1"] = ParagraphStyle("toc1", fontName="Body", fontSize=10, leading=15, leftIndent=0, textColor=INK)
S["toc2"] = ParagraphStyle("toc2", fontName="Body", fontSize=9, leading=12.5, leftIndent=14, textColor=MUTED)


def P(t, st="body"):
    return Paragraph(t, S[st])


def M(t):  # inline math
    return f'<font name="Math">{t}</font>'


def C(t):  # inline code
    return f'<font name="Mono" size="8.3">{t}</font>'


# ---------------------------------------------------------------- doc with TOC + footer
class Doc(BaseDocTemplate):
    def __init__(self, fn, **kw):
        super().__init__(fn, pagesize=letter, leftMargin=0.75 * inch, rightMargin=0.75 * inch,
                         topMargin=0.7 * inch, bottomMargin=0.7 * inch,
                         title="SEM motor controller firmware: equations, architecture and implementation",
                         author="SEM motor controller team", **kw)
        fr = Frame(self.leftMargin, self.bottomMargin, self.width, self.height, id="f")
        self.addPageTemplates([PageTemplate(id="p", frames=[fr], onPage=self.footer)])

    def footer(self, c, doc):
        c.saveState()
        c.setFont("Body", 7.5)
        c.setFillColor(MUTED)
        c.drawString(self.leftMargin, 0.42 * inch, "SEM motor controller firmware (Teensy 4.0): equations, architecture and implementation")
        c.drawRightString(letter[0] - self.rightMargin, 0.42 * inch, f"{doc.page}")
        c.restoreState()

    def afterFlowable(self, f):
        if isinstance(f, Paragraph) and f.style.name in ("h1", "h2"):
            lvl = 0 if f.style.name == "h1" else 1
            key = f"k{id(f)}"
            self.canv.bookmarkPage(key)
            self.canv.addOutlineEntry(f.getPlainText(), key, level=lvl, closed=False)
            self.notify("TOCEntry", (lvl, f.getPlainText(), self.page, key))


W = letter[0] - 1.5 * inch  # content width

# ---------------------------------------------------------------- diagram helpers


def box(d, x, y, w, h, title, lines=(), fill=C_EXT, stroke=LINE, tsize=8.2, lsize=6.9, bold=True, align="c", sw=0.8):
    d.add(Rect(x, y, w, h, rx=4, ry=4, fillColor=fill, strokeColor=stroke, strokeWidth=sw))
    n = len(lines)
    total = tsize + 2 + n * (lsize + 2.1)
    ty = y + h / 2 + total / 2 - tsize
    if align == "c":
        d.add(String(x + w / 2, ty, title, fontName="Body-B" if bold else "Body", fontSize=tsize, fillColor=INK, textAnchor="middle"))
    else:
        d.add(String(x + 6, ty, title, fontName="Body-B" if bold else "Body", fontSize=tsize, fillColor=INK))
    yy = ty - tsize + 1.5
    for ln in lines:
        yy -= lsize + 1.2
        if align == "c":
            d.add(String(x + w / 2, yy, ln, fontName="Body", fontSize=lsize, fillColor=MUTED, textAnchor="middle"))
        else:
            d.add(String(x + 6, yy, ln, fontName="Body", fontSize=lsize, fillColor=MUTED))


def band(d, x, y, w, h, label, fill):
    d.add(Rect(x, y, w, h, rx=5, ry=5, fillColor=fill, strokeColor=None))
    d.add(String(x + 7, y + h - 11, label, fontName="Body-B", fontSize=7.6, fillColor=ACCENT))


def arrow(d, x1, y1, x2, y2, label=None, color=MUTED, lx=0, ly=0, both=False, w=0.9, lsize=6.6, anchor="middle", dash=None):
    import math
    ln = Line(x1, y1, x2, y2, strokeColor=color, strokeWidth=w)
    if dash:
        ln.strokeDashArray = dash
    d.add(ln)

    def head(xa, ya, xb, yb):
        a = math.atan2(yb - ya, xb - xa)
        s = 5.2
        p1 = (xb - s * math.cos(a - 0.4), yb - s * math.sin(a - 0.4))
        p2 = (xb - s * math.cos(a + 0.4), yb - s * math.sin(a + 0.4))
        d.add(Polygon([xb, yb, p1[0], p1[1], p2[0], p2[1]], fillColor=color, strokeColor=color, strokeWidth=0.5))
    head(x1, y1, x2, y2)
    if both:
        head(x2, y2, x1, y1)
    if label:
        d.add(String((x1 + x2) / 2 + lx, (y1 + y2) / 2 + ly, label, fontName="Body", fontSize=lsize, fillColor=INK, textAnchor=anchor))


def poly_arrow(d, pts, label=None, lpos=None, color=MUTED, lsize=6.6, anchor="middle"):
    for i in range(len(pts) - 2):
        d.add(Line(pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1], strokeColor=color, strokeWidth=0.9))
    arrow(d, pts[-2][0], pts[-2][1], pts[-1][0], pts[-1][1], color=color)
    if label and lpos:
        d.add(String(lpos[0], lpos[1], label, fontName="Body", fontSize=lsize, fillColor=INK, textAnchor=anchor))


def diamond(d, cx, cy, w, h, text, lines=()):
    d.add(Polygon([cx, cy + h / 2, cx + w / 2, cy, cx, cy - h / 2, cx - w / 2, cy], fillColor=colors.HexColor("#FFF7E0"),
                  strokeColor=colors.HexColor("#C9A227"), strokeWidth=0.8))
    d.add(String(cx, cy + (2 if lines else -2.5), text, fontName="Body-B", fontSize=7.3, fillColor=INK, textAnchor="middle"))
    for i, ln in enumerate(lines):
        d.add(String(cx, cy - 7 - 8 * i, ln, fontName="Body", fontSize=6.5, fillColor=MUTED, textAnchor="middle"))


def txt(d, x, y, t, size=6.8, color=INK, anchor="start", font="Body"):
    d.add(String(x, y, t, fontName=font, fontSize=size, fillColor=color, textAnchor=anchor))


# ================================================================= ABSTRACT DIAGRAMS
C_SENSE = C_HAL     # orange: sensing
C_THINK = C_APP     # blue: deciding
C_POWER = C_HW      # red: power
C_MOVE = C_BSP      # green: motion / ready
TS, LS = 9.2, 7.4   # title / line font sizes for the abstract figures


def fig_overview():
    w, h = W, 330
    d = Drawing(w, h)
    big, ln = 9.6, 7.6
    # inputs / memory
    box(d, 0, 170, 100, 54, "Rider", ["throttle: how hard"], fill=colors.white, tsize=big, lsize=ln)
    box(d, 140, 272, 170, 46, "Memory", ["hall map, learned once and saved"], fill=C_MOVE, tsize=big, lsize=ln)
    box(d, 330, 272, 100, 46, "Battery", [], fill=colors.white, tsize=big)
    # brain
    box(d, 130, 140, 190, 110, "Teensy: the brain", ["1. where are the magnets?", "2. which 2 coils, how hard?",
        "3. safe? (stall, power-up)", "", "decides in microseconds"], fill=C_THINK, tsize=10.5, lsize=ln)
    # power + motor
    box(d, 345, 170, 85, 54, "Switches", ["MOSFETs"], fill=C_POWER, tsize=big, lsize=ln)
    box(d, 450, 170, 54, 54, "Motor", ["spins"], fill=C_MOVE, tsize=big, lsize=ln)
    box(d, 440, 70, 64, 50, "Hall", ["sensors"], fill=C_SENSE, tsize=big, lsize=ln)
    box(d, 330, 70, 100, 50, "Current", ["sensor (shunt + amp)"], fill=C_SENSE, tsize=big, lsize=ln)
    box(d, 0, 70, 100, 50, "PC", ["status, live plots"], fill=colors.white, tsize=big, lsize=ln)
    # arrows
    A = dict(w=1.5, lsize=7.4)
    arrow(d, 100, 197, 130, 197, **A)
    arrow(d, 225, 272, 225, 250, "uses", lx=4, anchor="start", **A)
    arrow(d, 380, 272, 380, 224, "power", lx=4, anchor="start", **A)
    arrow(d, 320, 197, 345, 197, **A)
    txt(d, 332, 232, "switch", size=7.4, anchor="middle")
    txt(d, 332, 224, "signals", size=7.4, anchor="middle")
    arrow(d, 430, 197, 450, 197, **A)
    arrow(d, 477, 170, 477, 120, "magnets move", lx=-4, anchor="end", **A)
    poly_arrow(d, [(472, 70), (472, 44), (260, 44), (260, 140)], "where the magnets are", (370, 32), lsize=7.6)
    arrow(d, 380, 170, 380, 120, "", **A)
    poly_arrow(d, [(330, 95), (290, 95), (290, 140)], "amps", (310, 99), lsize=7.6)
    poly_arrow(d, [(150, 140), (150, 95), (100, 95)], "USB", (125, 99), lsize=7.6)
    txt(d, w / 2, 8, "Closed loop: rotor motion -> hall state change -> next commutation step -> continued rotation.",
        size=7.6, anchor="middle", color=ACCENT, font="Body-B")
    return d


def fig_turning():
    w, h = W, 300
    d = Drawing(w, h)
    bw_, bh_ = 175, 58
    xl, xr = 55, 285
    yt, yb = 150, 40
    box(d, xr, 236, bw_, 50, "Rider: throttle", ["how hard to push, 0..100 %"], fill=colors.white, tsize=TS, lsize=LS)
    box(d, 0, 236, 220, 50, "Safety, always watching", ["no hall change while pushing -> cut power", "after power-up: wait for throttle = 0"],
        fill=C_WARN, tsize=TS, lsize=LS)
    box(d, xl, yt, bw_, bh_, "1. Read the hall sensors", ["where are the magnets now?"], fill=C_SENSE, tsize=TS, lsize=LS)
    box(d, xr, yt, bw_, bh_, "2. Pick 2 coils + strength", ["which coils: from the saved hall map", "strength: from the throttle"], fill=C_THINK, tsize=TS, lsize=LS)
    box(d, xr, yb, bw_, bh_, "3. Switch the power", ["MOSFETs connect the battery", "to those 2 coils"], fill=C_POWER, tsize=TS, lsize=LS)
    box(d, xl, yb, bw_, bh_, "4. Motor spins", ["coils pull the magnets", "rotor moves on 60 deg"], fill=C_MOVE, tsize=TS, lsize=LS)
    arrow(d, xl + bw_, yt + bh_ / 2, xr, yt + bh_ / 2, w=1.4)
    arrow(d, xr + bw_ / 2, yt, xr + bw_ / 2, yb + bh_, w=1.4)
    arrow(d, xr, yb + bh_ / 2, xl + bw_, yb + bh_ / 2, w=1.4)
    arrow(d, xl + bw_ / 2, yb + bh_, xl + bw_ / 2, yt, w=1.4)
    txt(d, xl + bw_ / 2 - 6, 125, "magnets moved,", size=7.2, anchor="end")
    txt(d, xl + bw_ / 2 - 6, 115, "hall pattern changes", size=7.2, anchor="end")
    arrow(d, xr + bw_ / 2, 236, xr + bw_ / 2, yt + bh_, w=1.2)
    arrow(d, 220, 250, xr, yt + 46, w=1.0, color=colors.HexColor("#B04A4A"))
    txt(d, 240, 208, "can force power to 0", size=6.8, color=colors.HexColor("#B04A4A"), anchor="end")
    txt(d, w / 2, 124, "repeats 6 times", size=7.4, anchor="middle", color=ACCENT, font="Body-B")
    txt(d, w / 2, 114, "per electrical turn", size=7.4, anchor="middle", color=ACCENT, font="Body-B")
    txt(d, 0, 6, "Steps 1 to 3 run instantly, inside the hall interrupt, every time a hall sensor changes. "
        "The throttle and safety checks are refreshed 1000 times a second.", size=7.0, color=MUTED)
    return d


def fig_powerup():
    w, h = W, 300
    d = Drawing(w, h)
    cx = 250
    box(d, cx - 70, 262, 140, 32, "Power on", [], fill=colors.white, tsize=TS)
    arrow(d, cx, 262, cx, 246)
    diamond(d, cx, 218, 190, 56, "Hall map saved", ["in memory?"])
    arrow(d, cx + 95, 218, 360, 218, "yes", ly=4, lsize=7.2)
    box(d, 360, 196, 144, 44, "Use the saved map", ["no motor movement, instant"], fill=C_MOVE, tsize=TS, lsize=LS)
    arrow(d, cx, 190, cx, 172, "no (first time)", lx=5, anchor="start", lsize=7.2)
    box(d, cx - 75, 130, 150, 42, "Wait until still", ["wheel not turning, throttle off"], fill=colors.white, tsize=TS, lsize=LS)
    arrow(d, cx, 130, cx, 114)
    box(d, cx - 75, 62, 150, 52, "Learn the motor (~2.4 s)", ["nudge it to 6 positions,", "note the hall pattern at each"], fill=C_SENSE, tsize=TS, lsize=LS)
    arrow(d, cx + 75, 88, 360, 88, "ok", ly=4, lsize=7.2)
    box(d, 360, 70, 144, 36, "Save map to memory", [], fill=C_MOVE, tsize=TS)
    arrow(d, cx - 75, 88, 125, 88, "fails", ly=4, lsize=7.2)
    box(d, 0, 66, 125, 44, "Stay off", ["fix wiring, 'h' to retry"], fill=C_WARN, tsize=TS, lsize=LS)
    box(d, 360, 130, 144, 42, "Wait for throttle = 0", ["then ready to drive"], fill=C_THINK, tsize=TS, lsize=LS)
    arrow(d, 432, 196, 432, 172, w=1.1)
    arrow(d, 432, 106, 432, 130, w=1.1)
    txt(d, 0, 30, "Learning only happens when nothing valid is saved (first power-up, or after a failed re-learn).", size=7.0, color=MUTED)
    txt(d, 0, 18, "Sending 'h' over USB while the wheel is still re-learns on purpose, e.g. after changing the motor.", size=7.0, color=MUTED)
    return d


def fig_stall():
    w, h = W, 150
    d = Drawing(w, h)
    box(d, 0, 50, 115, 48, "Throttle pressed", ["coils powered"], fill=C_THINK, tsize=TS, lsize=LS)
    arrow(d, 115, 74, 132, 74)
    diamond(d, 200, 74, 136, 64, "Wheel turning?", ["hall change within 0.5 s"])
    arrow(d, 268, 74, 288, 74, "no", ly=4, lsize=7.2)
    box(d, 288, 50, 100, 48, "Cut all power", ["count the stall"], fill=C_WARN, tsize=TS, lsize=LS)
    arrow(d, 388, 74, 404, 74)
    box(d, 404, 50, 100, 48, "Rider lets go", ["throttle = 0 -> armed"], fill=colors.white, tsize=TS, lsize=LS)
    poly_arrow(d, [(200, 106), (200, 126), (57, 126), (57, 98)], "yes: keep driving", (128, 130), lsize=7.2)
    poly_arrow(d, [(454, 50), (454, 22), (57, 22), (57, 50)], "press again to retry", (250, 12), lsize=7.2)
    return d


def fig_current():
    w, h = W, 175
    d = Drawing(w, h)
    bw_ = 76
    gap = (w - 6 * bw_) / 5
    steps = [("Shunt", ["tiny resistor in the", "motor current path"], colors.white),
             ("Small voltage", ["I x R", "1 mOhm: 1 mV per A"], colors.white),
             ("Amplifier", ["x G, centred", "on 1.65 V"], C_SENSE),
             ("Teensy ADC", ["voltage -> number", "0 .. 4095"], C_THINK),
             ("Firmware", ["number -> amps", "(equation E16)"], C_THINK),
             ("PC", ["status line,", "live plot"], colors.white)]
    for k, (t, ls, f) in enumerate(steps):
        x = k * (bw_ + gap)
        box(d, x, 100, bw_, 54, t, ls, fill=f, tsize=8.4, lsize=6.8)
        if k:
            arrow(d, x - gap, 127, x, 127, w=1.2)
    ax = 2 * (bw_ + gap)
    chans = [("A3:  G = 100", "+/- 16.5 A, finest steps"), ("A0:  G = 50", "+/- 33 A"), ("A2:  G = 20", "+/- 82.5 A, coarsest")]
    for k, (t, l) in enumerate(chans):
        x = 60 + k * 132
        box(d, x, 18, 124, 40, t, [l], fill=colors.HexColor("#FFF7E0"), tsize=8.2, lsize=6.8)
    poly_arrow(d, [(ax + bw_ / 2, 100), (ax + bw_ / 2, 76), (252, 76), (252, 58)], None)
    txt(d, ax + bw_ / 2 + 4, 82, "three amplifiers with different gains", size=6.8)
    txt(d, 0, 4, "Bigger gain = finer steps but a smaller range before the amplifier output hits 0 V or 3.3 V (section 3.2).", size=7.0, color=MUTED)
    return d


def fig_workers():
    w, h = W, 140
    d = Drawing(w, h)
    bw_ = (w - 4 * 8) / 5
    ws = [("Reflex", ["hall interrupt", "the instant a hall changes:", "power the next 2 coils"], C_POWER),
          ("Motor brain", ["every 1 ms", "throttle, safety,", "hall map memory"], C_THINK),
          ("Current meter", ["every 1 ms", "reads A0, A2, A3", "fast capture / stream"], C_SENSE),
          ("Messenger", ["talks to the PC", "over USB", "commands c, s, x, h"], colors.white),
          ("Heartbeat", ["blinks the LED", "every 0.5 s", "(still alive)"], colors.white)]
    for k, (t, ls, f) in enumerate(ws):
        box(d, k * (bw_ + 8), 30, bw_, 66, t, ls, fill=f, tsize=8.8, lsize=6.9)
    arrow(d, 10, 116, w - 10, 116, w=1.2)
    txt(d, 10, 122, "most urgent: interrupts everything", size=7.0, anchor="start")
    txt(d, w - 10, 122, "least urgent: runs when idle", size=7.0, anchor="end")
    txt(d, 0, 10, "They share information through small snapshots, copied in one go so no one reads a half-updated value.",
        size=7.0, color=MUTED)
    return d


# ================================================================= equations
class Eq:
    n = 0


def eq(title, formula, symbols=(), code=None, example=None, note=None, label=None):
    Eq.n += 1
    tag = label or f"E{Eq.n}"
    parts = [P(f'<font color="#1D4E89">{tag}</font>&nbsp;&nbsp;{title}', "eqtitle")]
    t = Table([[Paragraph(formula, S["eq"])]], colWidths=[W])
    t.setStyle(TableStyle([("BACKGROUND", (0, 0), (-1, -1), EQBG), ("TOPPADDING", (0, 0), (-1, -1), 6),
                           ("BOTTOMPADDING", (0, 0), (-1, -1), 7), ("LEFTPADDING", (0, 0), (-1, -1), 8),
                           ("RIGHTPADDING", (0, 0), (-1, -1), 8)]))
    parts.append(t)
    if symbols:
        rows = [[Paragraph(M(a), S["cell"]), Paragraph(b, S["cell"])] for a, b in symbols]
        st = Table(rows, colWidths=[1.25 * inch, W - 1.25 * inch])
        st.setStyle(TableStyle([("VALIGN", (0, 0), (-1, -1), "TOP"), ("TOPPADDING", (0, 0), (-1, -1), 1.2),
                                ("BOTTOMPADDING", (0, 0), (-1, -1), 1.2), ("LEFTPADDING", (0, 0), (-1, -1), 8)]))
        parts.append(Spacer(1, 3))
        parts.append(st)
    if example:
        parts.append(Spacer(1, 2))
        parts.append(P("<b>Example:</b> " + example, "small"))
    if note:
        parts.append(P("<b>Note:</b> " + note, "small"))
    if code:
        parts.append(P(code, "code"))
    parts.append(Spacer(1, 6))
    return KeepTogether(parts)


def ref_table(rows, widths, header=True):
    data = [[Paragraph(c, S["cellb"] if (header and i == 0) else S["cell"]) for c in r] for i, r in enumerate(rows)]
    t = Table(data, colWidths=widths, repeatRows=1 if header else 0)
    style = [("VALIGN", (0, 0), (-1, -1), "TOP"), ("GRID", (0, 0), (-1, -1), 0.4, LINE),
             ("TOPPADDING", (0, 0), (-1, -1), 3), ("BOTTOMPADDING", (0, 0), (-1, -1), 3)]
    if header:
        style.append(("BACKGROUND", (0, 0), (-1, 0), EQBG))
    t.setStyle(TableStyle(style))
    return t


def i(v):  # italic math variable
    return f"<i>{v}</i>"


# ================================================================= story
story = []
story.append(Spacer(1, 30))
story.append(P("SEM motor controller firmware", "title"))
story.append(P("How it works, every equation it uses, and how the program is built from A to Z (Teensy 4.0, branch test)", "subtitle"))
story.append(P(
    "Section 1 explains in plain terms what the controller does: how it turns the motor, what happens at power-up, how it "
    "protects itself, how it measures current, and how the work is split up inside the Teensy. Sections 2 and 3 then list "
    "every equation the firmware uses, with its symbols, the real constants from the code, a worked example and the "
    "function where it lives. Section 3.2 shows how the current-sense shunt and amplifier gain are chosen and checks the "
    "values in the code against those rules. Sections 6 to 19 walk through the whole program for a new team member: "
    "the build, the boot order, the RTOS tasks and priorities, every module with real code excerpts, the USB protocol, "
    "the PC tools, the bench tests, how to change things, troubleshooting and a glossary."))
story.append(Spacer(1, 6))
toc = TableOfContents()
toc.levelStyles = [S["toc1"], S["toc2"]]
story.append(Paragraph("Contents", ParagraphStyle("tochead", parent=S["h2"])))
story.append(toc)
story.append(Spacer(1, 10))
story.append(P("<b>Conventions.</b> " + M("⌊<i>x</i>⌋") + " is integer (truncating) division as done in C; "
               + M("clamp(<i>x</i>, <i>a</i>, <i>b</i>)") + " limits " + M("<i>x</i>") + " to [" + M("<i>a</i>, <i>b</i>") + "]; "
               + M("⊕") + " is bitwise XOR; " + M("∧") + " is logical AND; times are in ms unless stated; ADC counts are raw integers.", "small"))
story.append(PageBreak())

# ---- 1 architecture (abstract)
story.append(P("1. How the controller works", "h1"))
story.append(P("The whole controller on one page. The figures after it zoom into each part.", "body"))
story.append(fig_overview())
story.append(P("Figure 0. System overview. Inputs (throttle, hall sensors, phase current) are processed by the Teensy 4.0, which drives "
               "the three-phase MOSFET bridge using the hall-to-step table held in non-volatile memory.", "caption"))
story.append(PageBreak())
story.append(P("1.1 Turning the motor", "h2"))
story.append(P("The motor has three coils and a ring of magnets. Three hall sensors tell the controller roughly where the "
               "magnets are. The controller's whole job is a loop: look where the magnets are, power the two coils that will "
               "pull them forward, and as soon as they move, do it again for the next position."))
story.append(fig_turning())
story.append(P("Figure 1. Six-step commutation loop. Rotor position from the hall sensors selects the energised phase pair; "
               "the throttle sets only the PWM duty cycle applied to that pair.", "caption"))
story.append(PageBreak())

story.append(P("1.2 Power-up: remember or learn", "h2"))
story.append(P("Which coils to power for each hall pattern depends on how the motor and sensors are wired, so the controller has "
               "to learn it once. It saves what it learned, so every later power-up starts instantly."))
story.append(fig_powerup())
story.append(P("Figure 2. Power-up sequence. A valid stored hall table is loaded from flash; otherwise identification runs at "
               "standstill and the result is saved. Drive remains disabled until the throttle is observed at zero.", "caption"))

story.append(P("1.3 Stall protection", "h2"))
story.append(P("If the coils are powered but the wheel does not turn, all the current goes into heat. The controller notices "
               "that the hall sensors stopped changing and cuts the power."))
story.append(fig_stall())
story.append(P("Figure 3. Stall protection. If no hall transition occurs for 500 ms while drive is commanded "
               "(MOTOR_STALL_TIMEOUT_MS), PWM output is disabled and latched off until the throttle is released.", "caption"))
story.append(PageBreak())

story.append(P("1.4 Measuring current", "h2"))
story.append(P("The current is too large to measure directly, so it flows through a very small resistor (the shunt). The tiny "
               "voltage across it is amplified, read by the Teensy as a number, and turned back into amps."))
story.append(fig_current())
story.append(P("Figure 4. Current measurement chain: shunt resistor, current-sense amplifier with 1.65 V reference, "
               "ADC conversion, and scaling to amperes.", "caption"))

story.append(P("1.5 Who does what inside the Teensy", "h2"))
story.append(P("The work is split into separate jobs that run side by side. The more urgent a job, the sooner it gets the processor."))
story.append(fig_workers())
story.append(P("Figure 5. Firmware execution contexts, ordered by priority from the hall interrupt down to the "
               "lowest-priority FreeRTOS task.", "caption"))
story.append(CondPageBreak(3 * inch))

# ---- 2 motor control equations
story.append(P("2. Motor control equations", "h1"))
story.append(P("File: src/tasks/motor_control/motor_control.c (+ .h for the constants)."))
story.append(eq("Throttle ADC, 12-bit to 10-bit",
                f"{i('a')}<sub>10</sub> = ⌊ {i('r')}<sub>12</sub> / 4 ⌋ = {i('r')}<sub>12</sub> ≫ 2",
                [(f"{i('r')}<sub>12</sub>", "ADC2 reading of the throttle (pin 15 / A1), 0..4095, 4x hardware averaging"),
                 (f"{i('a')}<sub>10</sub>", "same value on the 10-bit scale of the original Arduino sketch, 0..1023")],
                "read_throttle()", note="Keeps the sketch's THROTTLE_LOW / HIGH numbers valid."))
story.append(eq("Throttle to duty",
                f"{i('d')} = clamp( ⌊ ({i('a')}<sub>10</sub> − 150) · 256 / (710 − 150) ⌋ , 0 , 255 )",
                [(f"{i('d')}", "commanded duty, 0..255 (0 = all transistors off)"),
                 ("150, 710", "MOTOR_THROTTLE_LOW / HIGH in 10-bit counts, i.e. " + M("150·4·3.3/4095 ≈ 0.48 V") + " and " + M("≈ 2.29 V"))],
                "read_throttle()", example=M("a<sub>10</sub> = 430 → ⌊280·256/560⌋ = 128") + " → 50.2 % duty. Below 0.48 V the duty is 0; above 2.29 V it is 255.",
                note="An ADC error returns " + M("d = 0") + " and sets adc_ok = false (motor off)."))
story.append(eq("High-side PWM",
                f"{i('f')}<sub>PWM</sub> = 8 kHz ,  {i('T')}<sub>PWM</sub> = 125 µs ,  {i('D')} = {i('d')} / 255",
                [(f"{i('D')}", "fraction of each period the active high side is on (analogWrite, 8-bit)"),
                 ("low sides", "plain on / off, never PWM; the active low side is on for the whole sector")],
                "bsp_gate_init(MOTOR_PWM_FREQ_HZ), bsp_gate_write()",
                note="Break-before-make: bsp_gate_write() switches off whatever turns off before turning anything on."))
story.append(eq("Hall oversampling (majority vote)",
                f"{i('b')}<sub>{i('k')}</sub> = 1  if  Σ<sub>{i('n')}=1..4</sub> {i('h')}<sub>{i('k')}</sub>[{i('n')}] ≥ 4 / 2 ,  otherwise 0",
                [(f"{i('h')}<sub>{i('k')}</sub>[{i('n')}]", "sample " + M("n") + " of hall pin " + M("k") + " (pins 6, 7, 8), read back to back"),
                 ("4", "MOTOR_HALL_OVERSAMPLE")],
                "get_halls()", note="A 2-of-4 tie counts as 1, so the vote leans towards 1. An odd sample count "
                "(3 or 5) would have no ties."))
story.append(eq("Hall code",
                f"{i('H')} = {i('b')}<sub>1</sub> + 2 {i('b')}<sub>2</sub> + 4 {i('b')}<sub>3</sub> ,   {i('H')} ∈ {{1 … 6}} for 120° halls",
                [(f"{i('H')}", "3-bit hall code; 0 (000) and 7 (111) mean a missing or shorted sensor")],
                "get_halls()"))
story.append(eq("Commutation",
                f"{i('s')} = {i('T')}[{i('H')}] ,   outputs = write_pwm({i('s')}, {i('d')}<sub>applied</sub>)",
                [(f"{i('T')}[ ]", "hall table s_hall_to_motor[8]: hall code → motor state 0..5, 255 = unused"),
                 (f"{i('s')}", "state: 0 = A low / B high, 1 = A low / C high, 2 = B low / C high, 3 = B low / A high, 4 = C low / A high, 5 = C low / B high")],
                "commutate(), write_pwm()  (called from the hall ISR and from the 1 ms loop)",
                note="An invalid state or " + M("d = 0") + " turns all six transistors off."))
story.append(eq("Hall identification",
                f"hold state  {i('i')} + ½  for 400 ms ,   {i('T')}[ {i('H')}<sub>{i('i')}</sub> ] = ({i('i')} + 2) mod 6 ,   {i('i')} = 0 … 5",
                [("½ state", "alternate states " + M("i") + " and " + M("i+1") + " every 1 ms (200 cycles = 400 ms) so the rotor settles midway"),
                 (f"{i('H')}<sub>{i('i')}</sub>", "hall code read at the end of step " + M("i")),
                 ("+2", "the drive state is 1.5 states = 1.5 × 60° = 90° electrical ahead of the rotor"),
                 ("duty", "MOTOR_IDENTIFY_DUTY = 20 / 255; total time 6 × 400 ms = 2.4 s")],
                "identify_halls()"))
story.append(eq("Hall table validity (120° sensors)",
                f"{i('T')}[0] = {i('T')}[7] = 255 ,   {{ {i('T')}[1..6] }} = {{0 … 5}} ,   popcount( {i('h')}({i('s')}) ⊕ {i('h')}({i('s')}+1 mod 6) ) = 1  ∀ {i('s')}",
                [(f"{i('h')}({i('s')})", "hall code that maps to state " + M("s") + " (inverse of " + M("T") + ")"),
                 ("popcount = 1", "tested as " + M("x ≠ 0 ∧ (x &amp; (x − 1)) = 0") + ": exactly one hall changes per 60° step")],
                "hall_table_valid()",
                example="Of all 720 ways to assign the six states to codes 1..6, exactly 12 pass (6 rotations × 2 directions). "
                        "A table read while the rotor was moving, a stuck sensor, or any use of 000 / 111 is rejected."))
story.append(eq("Stored record check (CRC-8)",
                f"{i('c')} ← 0 ;  for each byte {i('x')}:  {i('c')} ← {i('c')} ⊕ {i('x')} ;  8 times: {i('c')} ← ({i('c')} ≪ 1) ⊕ (0x07 if MSB({i('c')}) = 1)",
                [("polynomial", M("x<super>8</super> + x<super>2</super> + x + 1") + " (0x07), init 0, no reflection, no final XOR (CRC-8/SMBUS)"),
                 ("bytes", "magic (4 B) + table (8 B) = 12 B; result stored in the 13th byte")],
                "hall_record_crc()",
                note="Record = 16 B at NVM offset 0 (magic 0x4C414831, table, CRC, 3 padding bytes zeroed). A load is accepted only if magic, CRC and E8 all pass."))
story.append(eq("NVM capacity (Teensy 4.0 EEPROM emulation)",
                f"{i('N')}<sub>NVM</sub> = E2END + 1 = 0x437 + 1 = 1080 B ,   offset + 16 ≤ 1080",
                [("flash area", "15 sectors × 4 KB at 0x601F0000; each byte write appends a 16-bit entry, a sector is erased when its 2048 entries are used"),
                 ("wear", "unchanged bytes are skipped, so re-saving an identical table writes nothing")],
                "bsp_nvm_read() / bsp_nvm_write(), _Static_assert in motor_control.c and bsp.c"))
story.append(eq("Throttle released and standstill",
                f"released = adc_ok ∧ ({i('d')} = 0) ,    idle = released ∧ ({i('t')} − {i('t')}<sub>last edge</sub> ≥ 500 ms)",
                [(f"{i('t')}<sub>last edge</sub>", "tick of the last change of the hall edge counter"),
                 ("500 ms", "MOTOR_IDLE_MS")],
                "throttle_released(), wait_for_standstill(), loop step 3",
                note="Gates the boot identification and the 'h' re-identify request, and re-arms after a stall. "
                     "A wheel turning slower than one hall edge per 500 ms looks stopped."))
story.append(eq("Stall detection (AN3453 §5.2)",
                f"stall  if  drive ∧ ({i('t')} − {i('t')}<sub>ref</sub> ≥ 500 ms) ;   {i('t')}<sub>ref</sub> ← {i('t')}  on every hall edge or whenever ¬drive",
                [("500 ms", "MOTOR_STALL_TIMEOUT_MS; detection latency 500 ms + at most 1 ms"),
                 ("effect", "all gates off, latched; stall_count + 1; cleared by released (E11)")],
                "motor_control_task() step 7",
                example="Each electrical revolution gives 3 halls × 2 edges = 6 edges, so the slowest speed that never trips is "
                        + M("f<sub>e,min</sub> = 1 / (6 × 0.5 s) = 0.33 Hz") + " electrical = " + M("20 / p") + " rpm for "
                        + M("p") + " pole pairs."))
story.append(eq("Drive enable and applied duty",
                f"drive = running ∧ ¬wait_release ∧ ¬stalled ∧ ({i('d')} &gt; 0) ,    {i('d')}<sub>applied</sub> = drive ? {i('d')} : 0",
                [("running", "a valid hall table is in use"),
                 ("wait_release", "true after power-up and after re-identification until released (E11)")],
                "motor_control_task() steps 6 and 8"))

# ---- 3 current measurement
story.append(CondPageBreak(2.5 * inch))
story.append(P("3. Current measurement equations", "h1"))
story.append(P("Files: src/tasks/current_measyrement/current_measurement.c, libs/hal/adc/hal_adc.c, scripts/sem_tool.py and live_current_plot.m (same formulas on the PC)."))
story.append(P("3.1 From current to an ADC number and back", "h2"))
story.append(eq("ADC counts to volts",
                f"{i('V')} = {i('r')} · 3.3 / 4095",
                [(f"{i('r')}", "12-bit reading 0..4095"), ("3.3 V", "HAL_ADC_VREF_V (Teensy 4.0 ADC reference = 3.3 V supply)")],
                "hal_adc_raw_to_volts()", example=M("1 count = 0.806 mV") + "; " + M("r = 2048 → 1.650 V") + "."))
story.append(eq("Zero-current midpoint",
                f"{i('V')}<sub>mid</sub> = 3.3 / 2 = 1.65 V",
                [], "CURRENT_MEAS_MIDPOINT_V", note="Assumes the amplifier output is biased to mid-supply at 0 A. It is not measured or calibrated at start-up."))
story.append(eq("Voltage to current",
                f"{i('I')} [mA] = ( {i('V')} − {i('V')}<sub>mid</sub> ) / ( {i('G')} · {i('R')}<sub>shunt</sub> ) · 1000",
                [(f"{i('G')}", "amplifier gain: A0 = 50, A2 = 20, A3 = 100 (V/V)"),
                 (f"{i('R')}<sub>shunt</sub>", "0.001 Ω (marked \"example\" in the code: confirm against the board)")],
                "current_meas_raw_to_milliamps()",
                example="Full scale " + M("± 1.65 / (G R)") + ": A0 ± 33 A, A2 ± 82.5 A, A3 ± 16.5 A. One count is 16.1 mA (A0), 40.3 mA (A2), 8.06 mA (A3)."))
story.append(P("3.2 Choosing the shunt resistor and the amplifier gain", "h2"))
story.append(P("The design reason for the values in the code (1 mΩ, gains 50 / 20 / 100) is not recorded anywhere in the "
               "repository, and the code marks the 1 mΩ as an example value. So this section gives the design equations used to "
               "choose a shunt and a gain, shows what the current values give when put through them, and lists what is "
               "still needed to confirm the choice."))
story.append(eq("Amplifier output",
                f"{i('V')}<sub>out</sub> = {i('V')}<sub>mid</sub> + {i('G')} · {i('R')} · {i('I')}",
                [(f"{i('G')} · {i('R')}", "the transfer factor in volts per amp. With R = 1 mΩ: 20, 50 or 100 mV/A")],
                "inverse of E16",
                note="The output must stay inside 0..3.3 V (in practice a little less: real amplifier outputs do not reach the rails)."))
story.append(eq("Usable current range, and the gain rule",
                f"{i('I')}<sub>FS</sub> = ± {i('V')}<sub>mid</sub> / ({i('G')} {i('R')}) = ± 1.65 V / ({i('G')} {i('R')})   →   "
                f"{i('G')} {i('R')} ≤ 1.65 V / ( {i('k')} · {i('I')}<sub>peak</sub> )",
                [(f"{i('I')}<sub>peak</sub>", "highest current to measure (start-up / stall peak)"),
                 (f"{i('k')}", "headroom for spikes, for example 1.2 to 1.5")],
                None,
                example="to measure " + M("I<sub>peak</sub> = 25 A") + " with " + M("k = 1.3") + ": " + M("G R ≤ 1.65 / 32.5 = 50.8 mV/A")
                        + ", so " + M("G = 50") + " with " + M("R = 1 mΩ") + " (50 mV/A) fits. (Illustration: the real peak current is not recorded.)"))
story.append(eq("Resolution: amps per ADC count",
                f"Δ{i('I')} = ( 3.3 V / 4095 ) / ( {i('G')} {i('R')} ) = 0.806 mV / ( {i('G')} {i('R')} )",
                [], None, note="Bigger " + M("G R") + " gives finer steps, but a smaller range (E18). That is the main trade-off."))
story.append(eq("Noise in amps",
                f"σ<sub>{i('I')}</sub> = σ<sub>counts</sub> · Δ{i('I')} ,   σ<sub>counts</sub> ≈ 3.7 raw ,  ≈ 1.2 after 10× averaging",
                [("3.7 / 1.2", "measured ADC noise in counts rms, from current_measurement.h")],
                None, example="A0 (" + M("G = 50") + "): " + M("3.7 × 16.1 mA ≈ 60 mA") + " rms raw, about 19 mA in the 4 kHz stream."))
story.append(eq("Shunt power and efficiency loss",
                f"{i('P')} = {i('I')}<sub>rms</sub><super>2</super> {i('R')} ,   {i('P')}<sub>peak</sub> = {i('I')}<sub>peak</sub><super>2</super> {i('R')} ,   "
                f"loss fraction = {i('I')} {i('R')} / {i('V')}<sub>bus</sub>",
                [("rating", "pick a shunt rated for at least about 2 × the continuous power")],
                None, example="20 A through 1 mΩ: " + M("P = 0.4 W") + ", 20 mV dropped. A bigger R is more accurate (E22) but wastes more power."))
story.append(eq("Errors that do not come from the ADC",
                f"{i('I')}<sub>err</sub> = {i('V')}<sub>os</sub> / {i('R')}   ,   {i('I')}<sub>err</sub> = Δ{i('V')}<sub>mid</sub> / ({i('G')} {i('R')})   ,   "
                f"Δ{i('I')}/{i('I')} = Δ{i('R')}/{i('R')} + Δ{i('G')}/{i('G')}",
                [(f"{i('V')}<sub>os</sub>", "amplifier input offset voltage. The gain cancels out, so only a bigger R reduces this error"),
                 (f"Δ{i('V')}<sub>mid</sub>", "error in the assumed 1.65 V zero point (not calibrated in the firmware)"),
                 (f"Δ{i('R')}, Δ{i('G')}", "shunt and gain tolerances: they scale every reading")],
                None,
                example="a 10 mV error in the zero point reads as 0.5 A (G = 20), 0.2 A (G = 50) or 0.1 A (G = 100); "
                        "a 100 µV offset in 1 mΩ is 0.1 A at any gain."))
story.append(P("<b>What the values in the code give</b> (R = 1 mΩ, from E18 to E22):", "body"))
story.append(ref_table([
    ["Channel", "Gain", "G · R", "Range", "1 count", "Noise raw / avg", "Shunt power at full range", "Suits"],
    ["A3 (pin 17)", "100", "100 mV/A", "± 16.5 A", "8.1 mA", "30 / 10 mA", "0.27 W", "small currents, finest steps"],
    ["A0 (pin 14)", "50", "50 mV/A", "± 33 A", "16.1 mA", "60 / 19 mA", "1.1 W", "middle range"],
    ["A2 (pin 16)", "20", "20 mV/A", "± 82.5 A", "40.3 mA", "149 / 48 mA", "6.8 W", "big peaks. A 1 mΩ shunt would have to take 6.8 W at full range, so the shunt rating sets the limit, not the amplifier"],
], [0.75 * inch, 0.42 * inch, 0.72 * inch, 0.66 * inch, 0.62 * inch, 0.85 * inch, 0.8 * inch, W - 4.82 * inch]))
story.append(Spacer(1, 8))
_proc = [P("<b>How to choose them (procedure)</b>", "body")]
for n, t in enumerate([
        "Find the peak current " + M("I<sub>peak</sub>") + " (start-up / stall) and the continuous current " + M("I<sub>rms</sub>") + ", from the motor data or a capture.",
        "Choose the shunt " + M("R") + ": as large as the power loss allows (E21), because a larger R makes the offset error smaller (E22). Check the power rating at " + M("I<sub>peak</sub>") + ".",
        "Choose the gain: the largest available gain with " + M("G ≤ 1.65 V / (k I<sub>peak</sub> R)") + " (E18).",
        "Check that 1 count and the noise (E19, E20) are small enough for the smallest current you care about.",
        "On the bench: measure the output at 0 A (real " + M("V<sub>mid</sub>") + ") and at one known current (real " + M("G R") + "), and put the measured numbers in the code."], 1):
    _proc.append(P(f"{n}. {t}", "small"))
_proc.append(Spacer(1, 4))
_proc.append(P("<b>Still needed to confirm the choice:</b> the motor's peak and continuous current, the shunt actually fitted "
               "(value, power rating, tolerance) and the amplifier part (which gains it offers). Until then the 1 mΩ in the "
               "code is a placeholder and every current reading scales with it.", "small"))
story.append(KeepTogether(_proc))
story.append(Spacer(1, 6))
story.append(P("3.3 Filtering, capture and streaming", "h2"))
story.append(eq("Display low-pass filter",
                f"{i('y')}<sub>{i('n')}</sub> = {i('y')}<sub>{i('n')}−1</sub> + α ( {i('x')}<sub>{i('n')}</sub> − {i('y')}<sub>{i('n')}−1</sub> ) ,   α = 0.05 ,  {i('T')}<sub>s</sub> = 1 ms",
                [("τ", M("−T<sub>s</sub> / ln(1 − α) = 19.5 ms") + " (≈ " + M("T<sub>s</sub>/α = 20 ms") + ")"),
                 (f"{i('f')}<sub>c</sub>", M("1 / (2π τ) ≈ 8.2 Hz")), ("first sample", M("y = x") + " (no start-up ramp)")],
                "current_meas_update(), current_meas_update_extra()  (volts_filt)"))
story.append(eq("Capture length and timeout",
                f"{i('t')}<sub>cap</sub> = {i('N')} / {i('f')} = 240000 / 80 kHz = 3 s ,   timeout = 2 {i('t')}<sub>cap</sub> ,   memory = 2 {i('N')} = 480 KB",
                [("80 kHz", "10 samples per 8 kHz PWM period"), ("check", "elapsed_ms is measured so the PC can verify the real rate")],
                "current_measurement_task() capture path"))
story.append(eq("Hardware sample-rate timer (PIT3)",
                f"LDVAL = 24 MHz / {i('f')} − 1 ,   {i('f')}<sub>actual</sub> = 24 MHz / (LDVAL + 1) ,   {i('f')} ≤ 12 MHz",
                [("80 kHz", "LDVAL = 299 (capture)"), ("40 kHz", "LDVAL = 599 (stream)")],
                "hal_adc_pit_start()", note="Rates that do not divide 24 MHz are rounded down to the next achievable rate."))
story.append(eq("Conversion time budget",
                f"3 × ≈ 5.6 µs = 16.8 µs &lt; 1 / 40 kHz = 25 µs ,   but &gt; 1 / 80 kHz = 12.5 µs",
                [], "current_measurement.h comment", note="Why the 3-channel stream runs at 40 kHz while the 1-channel capture can run at 80 kHz."))
story.append(eq("Stream block average",
                f"{i('y')} = ⌊ ( Σ<sub>{i('j')}=1..{i('M')}</sub> {i('x')}<sub>{i('j')}</sub> + {i('M')}/2 ) / {i('M')} ⌋ ,   {i('M')} = 10 ,   {i('f')}<sub>out</sub> = 40 kHz / 10 = 4 kHz",
                [("noise", "white noise falls by " + M("√10 ≈ 3.2") + " (≈ 3.7 → 1.2 counts rms)"), ("+ M/2", "rounds to nearest instead of truncating")],
                "current_meas_stream_block_mean()"))
story.append(eq("Averaging block must span whole PWM periods",
                f"( {i('M')} · {i('f')}<sub>PWM</sub> ) mod {i('f')}<sub>raw</sub> = 0   →   10 · 8000 / 40000 = 2 periods exactly",
                [], "_Static_assert in main.c", note="Otherwise the PWM ripple beats with the block length and shows up as a slow wave."))
story.append(eq("Stream ring sizing",
                f"{i('t')}<sub>slack</sub> = 16384 / 40 kHz = 409.6 ms &gt; 2 × 100 ms ,   bytes = 16384 × 4 × 2 = 128 KiB",
                [("4 slots", "3 results + 1 unused per frame (HAL_ADC_STREAM_FRAME_SLOTS)"),
                 ("100 ms", "CURRENT_MEAS_STREAM_MAX_GAP_MS: slower reader → gap flagged and resync")],
                "_Static_assert in current_measurement.c"))
story.append(eq("Lost-frame estimate after a gap",
                f"frames = Δticks · 1 ms · {i('f')}<sub>raw</sub> / 1000",
                [], "current_measurement_stream_read()", note="Used to keep the frame number (time = seq / 4 kHz) continuous across a gap."))
story.append(eq("Packet and capture checksums",
                f"sum<sub>16</sub> = Σ samples mod 2<super>16</super> ,   checksum<sub>cap</sub> = Σ samples mod 2<super>32</super> ,   packet = 12 + 2 · count B",
                [("count", "≤ 255 values = 85 frames × 3 channels"), ("header", "magic 0xA55A, count, seq, flags (bit0 = gap), sum")],
                "stream_service() in main.c, capture path in current_measurement.c"))

# ---- 5 constants
story.append(CondPageBreak(3 * inch))
story.append(P("4. Constants used above", "h1"))
story.append(ref_table([
    ["Constant", "Value", "Where"],
    ["MOTOR_PWM_FREQ_HZ", "8000", "motor_control.h"],
    ["MOTOR_THROTTLE_LOW / HIGH", "150 / 710 (10-bit)", "motor_control.h"],
    ["MOTOR_HALL_OVERSAMPLE", "4", "motor_control.h"],
    ["MOTOR_IDENTIFY_DUTY / CYCLES", "20 / 200 (x 2 ms)", "motor_control.h"],
    ["MOTOR_IDLE_MS", "500", "motor_control.h"],
    ["MOTOR_STALL_TIMEOUT_MS", "500", "motor_control.h"],
    ["MOTOR_HALL_NVM_OFFSET / MAGIC", "0 / 0x4C414831", "motor_control.h"],
    ["MOTOR_CONTROL_PERIOD_MS / PRIORITY", "1 / 4", "motor_control.h"],
    ["HAL_ADC_VREF_V / MAX_RAW", "3.3 / 4095", "hal_adc.h"],
    ["HAL_ADC_CAPTURE_PIT_CLOCK_HZ", "24 000 000", "hal_adc.c"],
    ["CURRENT_MEAS_SHUNT_RESISTANCE_OHMS", "0.001 (placeholder)", "current_measurement.c"],
    ["CURRENT_MEAS_AMP_GAIN (A0 / A2 / A3)", "50 / 20 / 100", "current_measurement.c"],
    ["CURRENT_MEAS_FILTER_ALPHA", "0.05", "current_measurement.c"],
    ["CURRENT_MEAS_CAPTURE_RATE_HZ / SAMPLES", "80 000 / 240 000", "current_measurement.h"],
    ["CURRENT_MEAS_STREAM_RATE_HZ / AVERAGE", "40 000 / 10", "current_measurement.h"],
    ["CURRENT_MEAS_STREAM_RING_FRAMES / MAX_GAP_MS", "16 384 / 100", "current_measurement.h"],
    ["configTICK_RATE_HZ / TOTAL_HEAP_SIZE", "1000 / 64 KB", "FreeRTOSConfig.h"],
], [2.75 * inch, 1.6 * inch, W - 4.35 * inch]))

# ---- 6 open points
story.append(Spacer(1, 10))
story.append(P("5. Points to confirm on the hardware", "h1"))
story.append(ref_table([
    ["Item", "Why it matters"],
    ["Shunt 0.001 Ω and gains 50 / 20 / 100", "Design reason not recorded and the shunt is marked as an example value; every current scales with G·R. See section 3.2 for how to choose and confirm them."],
    ["1.65 V zero-current point", "Assumed, not calibrated: a 10 mV error reads as 0.1 to 0.5 A depending on the gain (E22)."],
    ["Stall timeout 500 ms", "Must allow pulling away under load (hill start) but limit time at stall current."],
    ["Hall vote tie rule (E4)", "2 of 4 counts as 1; harmless with clean halls, slightly biased with noisy ones."],
    ["EEPROM area after reflashing", "Expected to survive Teensy Loader; check the status line shows table=flash after a reflash."],
], [2.0 * inch, W - 2.0 * inch]))

# ---- 6..19 implementation chapters (docs/implementation_chapters.py)
from implementation_chapters import chapters  # noqa: E402
story.extend(chapters(globals()))


def build():
    doc = Doc(OUT)
    doc.multiBuild(story)
    # the overview figure on its own, for slides
    import os
    from reportlab.graphics import renderPDF
    fig_pdf = os.path.join(os.path.dirname(os.path.abspath(OUT)), "system_overview.pdf")
    renderPDF.drawToFile(fig_overview(), fig_pdf)
    try:
        import pymupdf
        pymupdf.open(fig_pdf)[0].get_pixmap(dpi=200).save(fig_pdf[:-4] + ".png")
    except ImportError:
        pass


build()
print("ok", Eq.n)
