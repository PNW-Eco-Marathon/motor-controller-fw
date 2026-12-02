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
                         title="SEM motor controller firmware: equations and architecture",
                         author="SEM motor controller team", **kw)
        fr = Frame(self.leftMargin, self.bottomMargin, self.width, self.height, id="f")
        self.addPageTemplates([PageTemplate(id="p", frames=[fr], onPage=self.footer)])

    def footer(self, c, doc):
        c.saveState()
        c.setFont("Body", 7.5)
        c.setFillColor(MUTED)
        c.drawString(self.leftMargin, 0.42 * inch, "SEM motor controller firmware (Teensy 4.0): equations and architecture")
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


# ================================================================= DIAGRAM 1: layers
def diagram_layers():
    w, h = W, 560
    d = Drawing(w, h)
    # PC tools
    box(d, 0, 520, w, 36, "PC (USB serial)", ["sem_tool.py: status, capture 'c', stream 's'/'x', re-identify 'h'   |   live_current_plot.m: live A0/A2/A3 plot (MATLAB)"],
        fill=colors.HexColor("#F8FAFC"))
    # MCU frame
    d.add(Rect(0, 112, w, 396, rx=6, ry=6, fillColor=None, strokeColor=ACCENT, strokeWidth=1.3))
    txt(d, 8, 496, "Teensy 4.0: NXP i.MX RT1062, Cortex-M7 600 MHz", size=8.4, color=ACCENT, font="Body-B")
    # layer bands
    bx, bw = 8, w - 16
    band(d, bx, 404, bw, 86, "APPLICATION TASKS  (src/)", C_APP)
    cw = (bw - 14 - 3 * 8) / 4
    xs = [bx + 7 + i * (cw + 8) for i in range(4)]
    box(d, xs[0], 410, cw, 64, "motor_control", ["priority 4, every 1 ms", "six-step commutation", "hall table (flash), stall", "hall ISR commutates"], fill=colors.white)
    box(d, xs[1], 410, cw, 64, "current_measurement", ["priority 3, every 1 ms", "A0 / A2 / A3 -> mA", "capture 80 kHz, 3 s", "stream 40 kHz -> 4 kHz"], fill=colors.white)
    box(d, xs[2], 410, cw, 64, "print / command (main.c)", ["priority 2", "commands c s x h", "status text 1 Hz", "stream packets to USB"], fill=colors.white)
    box(d, xs[3], 410, cw, 64, "led (main.c)", ["priority 1", "toggle every 500 ms", "(alive indicator)"], fill=colors.white)

    band(d, bx, 344, bw, 54, "MIDDLEWARE  (libs/middleware)", C_MW)
    hw2 = (bw - 14 - 8) / 2
    box(d, bx + 7, 349, hw2, 34, "FreeRTOS kernel V11.2.0", ["tick 1 kHz, heap 64 KB in DTCM, preemptive"], fill=colors.white)
    box(d, bx + 7 + hw2 + 8, 349, hw2, 34, "rtos.c (glue)", ["shared SysTick with Teensy millis(), panic LED, USB print mutex"], fill=colors.white)

    band(d, bx, 280, bw, 58, "BOARD SUPPORT  (libs/bsp/teensy40/bsp.c)", C_BSP)
    items = [("gate PWM", ["6 pins, 8 kHz", "break-before-make"]), ("hall pins + ISR", ["pins 6, 7, 8", "CHANGE interrupt"]),
             ("NVM", ["bsp_nvm_read / write", "1080 B in flash"]), ("debug USB", ["printf + mutex", "read char"]),
             ("ADC input map", ["A0, A2, A3", "throttle = A1"])]
    iw = (bw - 14 - 4 * 6) / 5
    for i, (t, l) in enumerate(items):
        box(d, bx + 7 + i * (iw + 6), 284, iw, 38, t, l, fill=colors.white, lsize=6.3)

    band(d, bx, 218, bw, 56, "HARDWARE ABSTRACTION  (libs/hal/adc/hal_adc.c)", C_HAL)
    items = [("single conversion", ["polled, 4x HW averaging"]), ("capture (one-shot)", ["PIT3 > XBAR > ETC > DMA31"]),
             ("stream (ring)", ["3 chained conversions"]), ("raw -> volts", ["V = raw x 3.3 / 4095"])]
    iw = (bw - 14 - 3 * 6) / 4
    for i, (t, l) in enumerate(items):
        box(d, bx + 7 + i * (iw + 6), 223, iw, 34, t, l, fill=colors.white, lsize=6.3)

    band(d, bx, 166, bw, 46, "PJRC TEENSY CORE 1.62  (fetched by CMake)", C_CORE)
    txt(d, bx + 7, 184, "startup + clocks, analogWrite / analogWriteFrequency (FlexPWM), attachInterrupt (GPIO),", size=6.8, color=MUTED)
    txt(d, bx + 7, 174, "usb_serial (CDC), eeprom.c (EEPROM emulation in flash), linker script imxrt1062.ld", size=6.8, color=MUTED)

    band(d, bx, 118, bw, 42, "ON-CHIP PERIPHERALS", C_HW)
    per = ["FlexPWM2/4", "GPIO", "ADC1", "ADC2", "PIT3", "XBAR, ETC", "eDMA 31", "flash", "USB"]
    pw = (bw - 14 - 8 * 4) / 9
    for i, t in enumerate(per):
        box(d, bx + 7 + i * (pw + 4), 122, pw, 20, t, [], fill=colors.white, tsize=6.4)

    # external hardware (order chosen so the arrows do not cross)
    ew = (w - 3 * 8) / 4
    ext = [("Gate driver + 6 MOSFETs", ["AH 23  BH 22  CH 4 (PWM)", "AL 5  BL 9  CL 10 (on/off)", "-> 3-phase BLDC motor"]),
           ("Hall sensors (120 deg)", ["pins 6, 7, 8", "code 1..6 valid", "000 / 111 = fault"]),
           ("Current-sense amps", ["A0 pin 14  G = 50", "A2 pin 16  G = 20", "A3 pin 17  G = 100"]),
           ("Throttle", ["pin 15 = A1 -> ADC2", "150..710 (10-bit)", "= 0.48..2.29 V"])]
    for i, (t, ls) in enumerate(ext):
        box(d, i * (ew + 8), 14, ew, 62, t, ls, fill=colors.HexColor("#FAFAFA"))

    def pxc(i):
        return bx + 7 + i * (pw + 4) + pw / 2

    def exc(i):
        return i * (ew + 8) + ew / 2
    arrow(d, pxc(0), 122, exc(0), 76)
    txt(d, exc(0) + 4, 84, "PWM, on/off", size=6.5)
    arrow(d, exc(1), 76, pxc(1), 122)
    txt(d, exc(1) + 4, 84, "hall edges", size=6.5)
    arrow(d, exc(2), 76, pxc(2), 122)
    txt(d, exc(2) + 4, 84, "0..3.3 V, 1.65 V = 0 A", size=6.5)
    arrow(d, exc(3), 76, pxc(3), 122)
    txt(d, exc(3) + 4, 84, "0..3.3 V", size=6.5)
    # USB to PC, routed along the right edge inside the frame
    ux = w - 3.5
    usb_r = bx + 7 + 8 * (pw + 4) + pw
    d.add(Line(usb_r, 132, ux, 132, strokeColor=MUTED, strokeWidth=0.9))
    arrow(d, ux, 132, ux, 520)
    txt(d, ux - 4, 512, "USB CDC", size=6.6, anchor="end")
    return d


# ================================================================= DIAGRAM 2: runtime
def diagram_runtime():
    w, h = W, 400
    d = Drawing(w, h)
    # columns
    col = [0, 172, 344]
    cw = 160
    # interrupt / hardware level
    box(d, col[0], 300, cw, 92, "Hall CHANGE interrupt", ["GPIO6789 IRQ, NVIC priority 128", "(masked by FreeRTOS critical", "sections: BASEPRI 0x20)", "s_hall_edges++", "if s_running: commutate()"],
        fill=C_HW)
    box(d, col[1], 300, cw, 92, "motor task (prio 4, 1 kHz)", ["read throttle (ADC2)", "standstill / 'h' request", "release latch + stall check", "critical: s_duty, commutate()", "publish motor snapshot"], fill=C_APP)
    box(d, col[2], 300, cw, 92, "PIT3 + ADC_ETC + DMA31", ["hardware only, no CPU", "capture: 80 kHz -> RAM2", "stream: 40 kHz x 3 ch -> ring", "(started/stopped by the", "current task)"], fill=C_HW)

    # shared data row
    box(d, col[0], 168, cw, 96, "shared with ISR", ["s_duty (0..255)", "s_running", "s_hall_to_motor[8]", "s_hall_edges", "s_last_hall / s_last_state"], fill=colors.HexColor("#FFF7E0"))
    box(d, col[1], 168, cw, 96, "motor snapshot", ["throttle, hall, state, edges", "halls_identified / from_flash", "wait_release, stalled,", "stall_count, adc_ok", "copied under critical section"], fill=colors.HexColor("#FFF7E0"))
    box(d, col[2], 168, cw, 96, "current snapshot + ring", ["raw, volts, filtered volts, mA", "min / max, counts (A0)", "A2, A3 extra channels", "capture buffer (480 KB RAM2)", "stream ring 16384 frames"], fill=colors.HexColor("#FFF7E0"))

    box(d, col[1], 40, cw, 92, "print / command task (prio 2)", ["polls USB every 10 ms", "c capture  s/x stream  h hall-id", "1 Hz status lines", "sends SEMCAP / SEMSTREAM", "binary data"], fill=C_APP)
    box(d, col[2], 40, cw, 92, "current task (prio 3, 1 kHz)", ["A0 (+A2, A3) software reads", "raw -> V -> mA, low-pass", "starts capture / stream", "watches stream stall", "publishes snapshot"], fill=C_APP)
    box(d, col[0], 40, cw, 92, "led task (prio 1)", ["toggles LED every 500 ms"], fill=C_APP)
    box(d, col[0] + 30, 2, cw - 60, 22, "USB CDC -> PC", [], fill=colors.white, tsize=7)

    # arrows
    arrow(d, col[0] + cw / 2, 300, col[0] + cw / 2, 264, "reads / writes", lx=-4, anchor="end")
    arrow(d, col[1] + 20, 300, col[0] + cw - 4, 250)
    txt(d, col[0] + cw - 8, 280, "motor task writes", size=6.6, anchor="end")
    txt(d, col[0] + cw - 8, 272, "(critical section)", size=6.6, anchor="end")
    arrow(d, col[1] + cw / 2, 300, col[1] + cw / 2, 264, "publishes", lx=4, anchor="start")
    arrow(d, col[2] + cw / 2, 300, col[2] + cw / 2, 264, "DMA writes", lx=4, anchor="start")
    arrow(d, col[2] + cw / 2, 132, col[2] + cw / 2, 168, "publishes / reads", lx=4, anchor="start")
    arrow(d, col[1] + cw / 2, 168, col[1] + cw / 2, 132, "get_snapshot()", lx=4, anchor="start")
    arrow(d, col[2] + 10, 168, col[1] + cw - 10, 132, "snapshot, stream_read()", lx=6, ly=-10, anchor="start")
    arrow(d, col[1] + 30, 40, col[0] + cw - 30, 24, "text + binary", lx=-6, ly=6, anchor="end")
    poly_arrow(d, [(col[1] + 2, 115), (col[1] - 6, 115), (col[1] - 6, 290), (col[1] + 4, 300)], color=ACCENT)
    d.add(Rect(col[1] - 13, 196, 14, 13, rx=2, ry=2, fillColor=colors.white, strokeColor=ACCENT, strokeWidth=0.6))
    txt(d, col[1] - 6, 199.5, "'h'", size=6.6, color=ACCENT, anchor="middle", font="Body-B")
    return d


# ================================================================= DIAGRAM 3: boot flow
def diagram_boot():
    w, h = W, 470
    d = Drawing(w, h)
    cx = 150
    box(d, cx - 70, 434, 140, 32, "motor task starts", ["s_running = false (ISR inert)"], fill=C_APP, tsize=7.8, lsize=6.4)
    arrow(d, cx, 434, cx, 422)
    box(d, cx - 80, 392, 160, 30, "hall_table_load()", ["read 16 B at NVM offset 0"], fill=colors.white)
    arrow(d, cx, 392, cx, 376)
    diamond(d, cx, 350, 190, 52, "magic ok, CRC ok,", ["table valid (E8)?"])
    # yes -> right
    arrow(d, cx + 95, 350, 330, 350, "yes", ly=4)
    box(d, 330, 330, 168, 40, "use stored table", ["from_flash = true", "no motor movement"], fill=C_BSP)
    # no -> down
    arrow(d, cx, 324, cx, 300, "no (first boot / erased / corrupt)", lx=6, anchor="start")
    box(d, cx - 95, 262, 190, 38, "wait_for_standstill()", ["throttle released AND no hall edge", "for 500 ms (E11)"], fill=colors.white)
    arrow(d, cx, 262, cx, 246)
    box(d, cx - 95, 208, 190, 38, "identify_halls()  ~2.4 s", ["hold half states i+0.5, i = 0..5 (E7)", "motor moves at duty 20/255"], fill=colors.white)
    arrow(d, cx, 208, cx, 192)
    diamond(d, cx, 166, 150, 50, "table valid (E8)?")
    arrow(d, cx + 75, 166, 330, 166, "yes", ly=4)
    box(d, 330, 146, 168, 40, "hall_table_save()", ["CRC-8 (E9), 16 B record", "unchanged bytes not rewritten"], fill=C_BSP)
    arrow(d, cx, 141, cx, 118, "no", lx=5, anchor="start")
    box(d, cx - 95, 80, 190, 38, "hall_table_forget()", ["magic := 0 (next boot identifies)", "motor stays OFF ('h' to retry)"], fill=C_WARN)
    # merge into run
    box(d, 300, 6, 198, 52, "running loop (1 ms)", ["s_running = table valid", "wait_release = true", "(outputs off until throttle = 0)"], fill=C_APP)
    poly_arrow(d, [(414, 330), (414, 300), (510, 300), (510, 70), (470, 58)], color=MUTED)
    arrow(d, 414, 146, 414, 58)
    poly_arrow(d, [(cx, 80), (cx, 32), (300, 32)], "s_running = false", (cx + 4, 36), anchor="start")
    return d


# ================================================================= DIAGRAM 4: drive state machine
def diagram_states():
    w, h = W, 218
    d = Drawing(w, h)
    bw_, bh_ = 138, 52
    pos = {"OFF": (10, 160), "WAIT": (183, 160), "RUN": (356, 160), "STALL": (356, 24), "IDENT": (183, 24)}
    box(d, *pos["OFF"], bw_, bh_, "NO TABLE", ["s_running = false", "all gates off"], fill=C_WARN)
    box(d, *pos["WAIT"], bw_, bh_, "WAIT RELEASE", ["after boot / re-identify", "duty forced to 0"], fill=colors.HexColor("#FFF7E0"))
    box(d, *pos["RUN"], bw_, bh_, "ARMED / DRIVING", ["duty = throttle (E2)", "stall window running"], fill=C_BSP)
    box(d, *pos["STALL"], bw_, bh_, "STALLED", ["all gates off, latched", "stall_count++"], fill=C_WARN)
    box(d, *pos["IDENT"], bw_, bh_, "IDENTIFYING", ["~2.4 s, motor off except", "identification pulses"], fill=C_HAL)
    # top row
    arrow(d, 148, 192, 183, 192, "valid table", ly=4)
    txt(d, 165.5, 180, "(at boot)", size=6.0, color=MUTED, anchor="middle")
    arrow(d, 321, 192, 356, 192, "throttle = 0", ly=4)
    txt(d, 338.5, 180, "(valid ADC)", size=6.0, color=MUTED, anchor="middle")
    # stall loop
    arrow(d, 470, 160, 470, 76)
    txt(d, 474, 124, "driving, no hall", size=6.6)
    txt(d, 474, 116, "edge for 500 ms", size=6.6)
    txt(d, 474, 108, "(E12)", size=6.6)
    arrow(d, 410, 76, 410, 160, "throttle = 0", lx=-4, anchor="end")
    # identification
    arrow(d, 225, 160, 225, 76)
    txt(d, 221, 124, "'h' at", size=6.6, anchor="end")
    txt(d, 221, 116, "standstill", size=6.6, anchor="end")
    arrow(d, 368, 160, 321, 66)
    txt(d, 352, 104, "'h' at standstill", size=6.6, anchor="start")
    txt(d, 352, 96, "(throttle 0)", size=6.6, anchor="start")
    arrow(d, 280, 76, 280, 160, "success", lx=4, anchor="start")
    arrow(d, 100, 160, 183, 66)
    txt(d, 120, 104, "'h' retry", size=6.6, anchor="end")
    poly_arrow(d, [(183, 40), (50, 40), (50, 160)], "fail", (54, 96), anchor="start")
    txt(d, 0, 4, "Standstill = valid throttle reading of 0 AND no hall edge for 500 ms (E11). 'h' while moving or STALLED (throttle held) is rejected.",
        size=6.6, color=MUTED)
    return d


# ================================================================= DIAGRAM 5: 1 ms loop
def diagram_loop():
    w, h = W, 300
    d = Drawing(w, h)
    steps = [("1", "read throttle", "ADC2 -> adc10 -> duty d (E1, E2); ADC error -> d = 0, adc_ok = false"),
             ("2", "hall edges", "edge_seen = edge counter changed since last ms; remember time of last edge"),
             ("3", "standstill flag", "idle = released AND (t - t_last_edge >= 500 ms)   (E11)"),
             ("4", "'h' request?", "if requested AND idle: motor off, identify (2.4 s), save / forget, wait_release = true"),
             ("5", "release latch", "if released: wait_release = false, stalled = false"),
             ("6", "drive decision", "drive = running AND NOT wait_release AND NOT stalled AND d > 0   (E13)"),
             ("7", "stall window", "reset at every edge or when not driving; trip after 500 ms   (E12)"),
             ("8", "outputs", "critical section: s_duty = drive ? d : 0; commutate() (E4-E6)"),
             ("9", "snapshot", "copy state for the print task (critical section)")]
    y = h - 30
    for n, t, desc in steps:
        d.add(Rect(0, y, 18, 22, rx=3, ry=3, fillColor=ACCENT, strokeColor=None))
        txt(d, 9, y + 7.5, n, size=8, color=colors.white, anchor="middle", font="Body-B")
        d.add(Rect(22, y, 110, 22, rx=3, ry=3, fillColor=C_APP, strokeColor=None))
        txt(d, 28, y + 7.5, t, size=7.6, font="Body-B")
        txt(d, 140, y + 7.5, desc, size=7.0, color=INK)
        y -= 29
    txt(d, 0, 4, "Runs every 1 ms (vTaskDelayUntil). The hall ISR can commutate between ticks; steps 8 and 9 mask it.", size=6.8, color=MUTED)
    return d


# ================================================================= DIAGRAM 6: current chain
def diagram_current():
    w, h = W, 285
    d = Drawing(w, h)
    y0 = 170
    bwid = 74
    chain = [("shunt", ["R = 1 m\u03A9", "(placeholder)"]), ("amplifier", ["gain G", "+1.65 V bias"]), ("pin A0/A2/A3", ["0..3.3 V"]),
             ("ADC1 12-bit", ["0..4095", "~5.6 us / conv"]), ("ADC_ETC", ["chain of 3", "(stream)"]), ("eDMA ch 31", ["frame -> ring", "no CPU"])]
    for i, (t, ls) in enumerate(chain):
        x = i * (bwid + 11)
        box(d, x, y0, bwid, 46, t, ls, fill=C_HW if i >= 3 else colors.HexColor("#FAFAFA"), tsize=7.4, lsize=6.4)
        if i:
            arrow(d, x - 11, y0 + 23, x, y0 + 23)
    box(d, 3 * (bwid + 11), y0 + 66, bwid + 85, 34, "PIT3 trigger, 24 MHz clock", ["LDVAL = 24 MHz / f - 1  (E19)"], fill=C_HW, tsize=7.2, lsize=6.4)
    arrow(d, 3 * (bwid + 11) + 37, y0 + 66, 3 * (bwid + 11) + 37, y0 + 46, "via XBAR", lx=4, anchor="start")
    # lower row: stream path
    y1 = 80
    low = [("RAM2 ring", ["16384 frames", "409.6 ms slack (E23)"]), ("block mean", ["M = 10 -> 4 kHz", "rounded (E21)"]),
           ("stream packet", ["12 B header +", "<= 255 samples (E25)"]), ("USB CDC", ["print task"]), ("PC", ["sem_tool.py", "live_current_plot.m"])]
    for i, (t, ls) in enumerate(low):
        x = w - (i + 1) * (bwid + 14) + 14
        box(d, x, y1, bwid, 46, t, ls, fill=colors.white if i < 4 else colors.HexColor("#FAFAFA"), tsize=7.4, lsize=6.4)
        if i:
            arrow(d, x + bwid + 14, y1 + 23, x + bwid, y1 + 23)
    poly_arrow(d, [(5 * (bwid + 11) + bwid / 2, y0), (5 * (bwid + 11) + bwid / 2, y0 - 22), (w - bwid / 2, y0 - 22), (w - bwid / 2, y1 + 46)])
    # software path
    d.add(Rect(0, 2, w, 56, rx=4, ry=4, fillColor=C_APP, strokeColor=LINE, strokeWidth=0.8))
    txt(d, 8, 44, "1 kHz software path (current task, when no capture / stream owns ADC1)", size=7.6, font="Body-B")
    txt(d, 8, 28,"hal_adc_read()  ->  V = raw x 3.3 / 4095 (E14)  ->  I = (V - 1.65) / (G x R) (E16)  ->  low-pass y += 0.05 (x - y) (E17)  ->  snapshot  ->  1 Hz status line", size=7.0)
    txt(d, 8, 14, "capture: one channel (A0) at 80 kHz for 3 s straight into RAM2 (E18), then sent as SEMCAP + binary", size=7.0, color=MUTED)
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
story.append(P("Equations and program architecture, as implemented on branch samudra_dev (Teensy 4.0, FreeRTOS)", "subtitle"))
story.append(P(
    "This document lists every equation the firmware uses, grouped by subsystem, and draws how the program is put together: "
    "the software layers, the tasks and the interrupt, the motor-control start-up and run logic, and the current-measurement "
    "signal chain. Each equation gives its symbols, the constants actually used in the code, a worked example and the file and "
    "function where it lives, so it can be checked against the source."))
story.append(P(
    "Scope: the six-step hall motor control with the stored hall table and stall detection, current measurement (A0, A2, A3) "
    "with capture and streaming, and the sinusoidal look-up-table bench test (test/sine_lut), which follows Microchip AN3453. "
    "Section 7 maps the AN3453 equations to what the firmware does."))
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

# ---- 1 architecture
story.append(P("1. Program architecture", "h1"))
story.append(P("1.1 Software layers and hardware", "h2"))
story.append(P("Each layer only calls the one below it. Application code never touches registers directly: pins and "
               "peripherals go through the BSP, the ADC through the HAL, and both sit on the PJRC Teensy core."))
story.append(diagram_layers())
story.append(P("Figure 1. Layers from the PC tools down to the motor. Pin numbers are Teensy 4.0 pin numbers.", "caption"))
story.append(PageBreak())

story.append(P("1.2 Tasks, interrupt and shared data", "h2"))
story.append(P("Four FreeRTOS tasks plus the hall interrupt. Higher number = higher priority. Data moves between them only "
               "through snapshots copied inside critical sections, so no task ever reads a half-written value. The hall "
               "interrupt runs at NVIC priority 128, which the FreeRTOS critical sections mask (BASEPRI 0x20), so the motor "
               "task can update the outputs without racing the interrupt."))
story.append(diagram_runtime())
story.append(P("Figure 2. Runtime view. Yellow boxes are shared data; red boxes run without the scheduler.", "caption"))
story.append(ref_table([
    ["Task / ISR", "Priority", "Period", "Stack", "Owns"],
    ["hall ISR", "NVIC 128", "every hall edge", "main stack", "commutation between task ticks"],
    ["motor", "4", "1 ms", "512 words", "ADC2 (throttle), gate pins, hall table, NVM writes"],
    ["current_meas", "3", "1 ms", "512 words", "ADC1, PIT3, DMA 31, capture buffer"],
    ["print / command", "2", "10 ms poll, 1 s status", "512 words", "USB output (only writer while streaming)"],
    ["led", "1", "500 ms", "256 words", "LED pin"],
], [1.15 * inch, 0.75 * inch, 1.3 * inch, 0.85 * inch, W - 4.05 * inch]))
story.append(PageBreak())

story.append(P("1.3 Motor control: start-up", "h2"))
story.append(P("The hall table is read from flash at power-up. Identification (motor moves) only happens when no valid table "
               "is stored, and only at standstill, because whatever it finds is saved and reused on every later boot."))
story.append(diagram_boot())
story.append(P("Figure 3. Start-up flow in motor_control_task(). Green = flash access, red = failure path.", "caption"))
story.append(PageBreak())

story.append(P("1.4 Motor control: drive states", "h2"))
story.append(diagram_states())
story.append(P("Figure 4. When the outputs may be driven. Leaving WAIT RELEASE and STALLED both need a valid throttle "
               "reading of 0, so an ADC error (which also reads 0) cannot re-arm the motor.", "caption"))
story.append(P("1.5 Motor control: one 1 ms loop", "h2"))
story.append(diagram_loop())
story.append(P("Figure 5. Order of operations in each period of motor_control_task().", "caption"))
story.append(PageBreak())

story.append(P("1.6 Current measurement signal chain", "h2"))
story.append(P("Two paths share ADC1: a 1 kHz software path for the status line, and hardware-timed capture / stream paths "
               "that run with no CPU involvement until the data is sent to the PC."))
story.append(diagram_current())
story.append(P("Figure 6. From the shunt to the PC. Red boxes are on-chip hardware.", "caption"))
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

# ---- 4 sine test
story.append(CondPageBreak(2.5 * inch))
story.append(P("4. Sinusoidal look-up-table test (test/sine_lut)", "h1"))
story.append(P("A separate bench firmware (not the motor firmware) that produces AN3453-style sinusoidal, SVPWM and "
               "DPWM phase voltages for the scope. Table generated by gen_sine_lut.py, played by sine_test.c."))
story.append(eq("Phase voltages",
                f"{i('v')}<sub>{i('k')}</sub>(θ) = sin( θ − {i('k')} · 120° ) ,   {i('k')} = 0, 1, 2",
                [], "gen_sine_lut.py phase_voltages()"))
story.append(eq("Stored waveform g(θ) for each mode",
                f"sine:  {i('g')} = ½ {i('v')}<sub>0</sub><br/>svpwm:  {i('g')} = ½ ( {i('v')}<sub>0</sub> − (max {i('v')} + min {i('v')}) / 2 )<br/>dpwm:  {i('g')} = ½ ( {i('v')}<sub>0</sub> − min {i('v')} )",
                [("svpwm", "min-max (third-harmonic) injection; same line-to-line voltage as sine"),
                 ("dpwm", "bottom-clamped: each phase sits at 0 for 120° (the AN3453 Fig. 2-3 \"saddle\")")],
                "gen_sine_lut.py g_value()"))
story.append(eq("Table quantisation (Q15)",
                f"{i('q')}[{i('n')}] = clamp( round( {i('g')}(2π {i('n')} / {i('N')}) · 32768 ), −32768, 32767 ) ,   {i('N')} = 192",
                [(f"{i('N')}", "steps per electrical cycle, multiple of 6 (192 = 6 sectors × 32, as AN3453)")],
                "gen_sine_lut.py make_table() → sine_lut.h"))
story.append(eq("Phase accumulator",
                f"Δφ = ⌊ {i('f')}<sub>e</sub> · 2<super>32</super> / 20000 ⌋ ,   φ ← φ + Δφ (mod 2<super>32</super>) ,   {i('n')}<sub>A</sub> = ( φ · {i('N')} ) ≫ 32",
                [(f"{i('f')}<sub>e</sub>", "electrical frequency 1..1000 Hz"), ("20000", "duty updates per second (SINE_TEST_UPDATE_HZ)")],
                "update_phase_inc(), update loop in sine_test.c",
                example=M("f<sub>e</sub> = 50 Hz → Δφ = 10 737 418") + "; 400 updates per electrical cycle."))
story.append(eq("120° phase offsets",
                f"{i('n')}<sub>B</sub> = ( {i('n')}<sub>A</sub> + 2{i('N')}/3 ) mod {i('N')} ,   {i('n')}<sub>C</sub> = ( {i('n')}<sub>A</sub> + {i('N')}/3 ) mod {i('N')}   (B and C swap for reverse)",
                [], "phase_indices()"))
story.append(eq("Duty counts",
                f"duty = clamp( {i('o')} + {i('q')} · {i('m')}<sub>‰</sub> · 4096 / (32768 · 1000) , 0 , 4095 )",
                [(f"{i('o')}", "2048 for sine / svpwm (centred), 0 for dpwm"),
                 (f"{i('m')}<sub>‰</sub>", "modulation index in 1/1000; max 1000 (sine) or 1154 = 2/√3 (svpwm, dpwm)")],
                "duty_at()", example="sine, " + M("m = 0.9") + ", peak " + M("q = 16384 → 2048 + 1843 = 3891") + " of 4095."))
story.append(eq("Centre-aligned pulse",
                f"on for  [ ({i('P')} − {i('d')}) / 2 ,  ({i('P')} + {i('d')}) / 2 )  of each period {i('P')} ,   {i('f')}<sub>PWM</sub> = 40 kHz",
                [], "FlexPWM set-up in sine_test.c", note="The three FlexPWM submodules (FlexPWM4 SM0/SM1, FlexPWM2 SM0) are synchronised to start each period together, "
                     "so every phase's pulse is centred in the same period (AN3453 also uses centre-aligned 40 kHz)."))
story.append(eq("Potentiometer filter and scaling",
                f"{i('s')} ← {i('s')} + {i('r')} − ⌊{i('s')}/8⌋ ,   {i('r')}<sub>f</sub> = {i('s')}/8 ,   out = ({i('r')}<sub>f</sub> − 62) · scale / (4033 − 62)",
                [("filter", "IIR with α = 1/8 at 100 Hz: τ = −10 ms / ln(7/8) ≈ 75 ms"),
                 ("62 / 4033", "0.05 V / 3.25 V dead-bands; frequency mode: " + M("f = 1 + out(199)") + " Hz")],
                "pot_service(), pot_scale()"))

# ---- 5 constants
story.append(CondPageBreak(3 * inch))
story.append(P("5. Constants used above", "h1"))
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
    ["SINE_LUT_STEPS / Q15", "192 / 32768", "sine_lut.h"],
    ["SINE_TEST_PWM_FREQ_HZ / BITS / UPDATE_HZ", "40 000 / 12 / 20 000", "sine_test.c"],
    ["configTICK_RATE_HZ / TOTAL_HEAP_SIZE", "1000 / 64 KB", "FreeRTOSConfig.h"],
], [2.75 * inch, 1.6 * inch, W - 4.35 * inch]))

# ---- 6 open points
story.append(Spacer(1, 10))
story.append(P("6. Points to confirm on the hardware", "h1"))
story.append(ref_table([
    ["Item", "Why it matters"],
    ["Shunt resistance 0.001 Ω", "Marked as an example value in the code; every current in E16 scales with it."],
    ["1.65 V zero-current point", "Assumed, not calibrated. An offset error shows up directly as a constant current error."],
    ["Stall timeout 500 ms", "Must allow pulling away under load (hill start) but limit time at stall current."],
    ["Hall vote tie rule (E4)", "2 of 4 counts as 1; harmless with clean halls, slightly biased with noisy ones."],
    ["EEPROM area after reflashing", "Expected to survive Teensy Loader; check the status line shows table=flash after a reflash."],
], [2.0 * inch, W - 2.0 * inch]))

# ---- 7 AN3453 cross reference
story.append(CondPageBreak(3 * inch))
story.append(P("7. Microchip AN3453 equations and where they apply", "h1"))
story.append(ref_table([
    ["AN3453", "Equation", "In this firmware"],
    ["Eq. 3-1", "Compare = CLK / (f<sub>hall</sub> × N)  (subdivide each hall period)", "Not used. The motor runs six-step; the sine test uses a free-running phase accumulator (E29) instead of hall timing."],
    ["Eq. 3-2", "TMR4 period = (N + 1) / CLK", "Not used (same reason)."],
    ["Table 2-1", "SVPWM switching times T0, T1, T2 per sector", "Realised as the svpwm / dpwm tables (E27, E28) instead of computing T0, T1, T2 at run time."],
    ["Eq. 4-1", "DMA source size = element size × elements", "Not used; duties are written by the CPU at 20 kHz."],
    ["Eq. 4-2", "PR = CLK / (f<sub>sw</sub> × prescale × 2) − 1  (centre-aligned)", "Same idea in the sine test: 40 kHz centre-aligned FlexPWM (E32)."],
    ["Eq. 4-3", "duty register = PR × duty % / 100", "E3 (motor, 8-bit) and E31 (sine test, 12-bit)."],
    ["Eq. 5-1", "I = (V<sub>DD</sub> − V<sub>BIAS</sub>) / (R<sub>SHUNT</sub> × A<sub>V</sub>)", "E16, with V<sub>mid</sub> = 1.65 V as the bias, per channel gain."],
    ["Eq. 5-2", "PR2 = CLK / (hall period × prescale × postscale)  (stall timer)", "E12: software window MOTOR_STALL_TIMEOUT_MS in the 1 kHz task, reset on every hall edge (all three halls, not only Hall B)."],
    ["§ 5.1", "Overcurrent: comparator vs DAC every 50 ms, 500 ms start-up blank", "Not implemented yet. The A0 / A2 / A3 measurements (E14-E16) are available for it."],
], [0.75 * inch, 2.45 * inch, W - 3.2 * inch]))


def build():
    doc = Doc(OUT)
    doc.multiBuild(story)


build()
print("ok", Eq.n)
