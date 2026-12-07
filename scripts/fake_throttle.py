#!/usr/bin/env python3
"""
Fake throttle: a slider window that stands in for the hall throttle on pin 15, for a bench with
only the Teensy (no throttle, no pot). Talks to the sine_test image over USB serial.

    python scripts/sem_tool.py flash --target sine_test
    python scripts/fake_throttle.py            # finds the Teensy by USB VID
    python scripts/fake_throttle.py --port COM7

Protocol (see test/sine_lut/sine_test.c): "t<0..1000>\\r" sets the throttle in 0.1 % steps,
"t\\r" hands control back to pin 15. Mode buttons send the normal one-key commands.

Keys: Up/Down = +/-1 %, PgUp/PgDn = +/-10 %, Space or 0 = throttle to 0, s = stop/start.
Closing the window sets 0 and releases the fake throttle (outputs go OFF).
"""
import argparse
import queue
import sys
import threading
import time
import tkinter as tk
from tkinter import ttk

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.exit("pyserial missing: pip install -r requirements.txt")

TEENSY_VID = 0x16C0
SEND_PERIOD_MS = 20  # at most 50 updates per second while dragging


def find_teensy_port():
    for p in list_ports.comports():
        if p.vid == TEENSY_VID:
            return p.device
    return None


class FakeThrottle:
    def __init__(self, root, link):
        self.root = root
        self.link = link
        self.lines = queue.Queue()
        self.sent_pm = None
        self.alive = True

        root.title("Fake throttle - sine_test")
        root.resizable(False, False)
        frm = ttk.Frame(root, padding=12)
        frm.grid()

        self.value = tk.DoubleVar(value=0.0)
        self.label = ttk.Label(frm, text="0.0 %", font=("Segoe UI", 28, "bold"), width=8, anchor="center")
        self.label.grid(row=0, column=0, rowspan=2, padx=(0, 12))

        self.scale = tk.Scale(frm, from_=100.0, to=0.0, resolution=0.1, orient="vertical", length=300,
                              showvalue=False, variable=self.value, width=28, command=lambda _v: self.on_move())
        self.scale.grid(row=0, column=1, rowspan=2)

        btns = ttk.Frame(frm)
        btns.grid(row=0, column=2, sticky="n", padx=(12, 0))
        ttk.Button(btns, text="Throttle 0", command=self.zero).grid(row=0, column=0, sticky="ew", pady=2)
        for i, pct in enumerate((25, 50, 75, 100)):
            ttk.Button(btns, text=f"{pct} %", command=lambda p=pct: self.set_pct(p)).grid(
                row=1 + i, column=0, sticky="ew", pady=2)
        ttk.Separator(btns).grid(row=5, column=0, sticky="ew", pady=8)
        for i, (name, key) in enumerate((("sine", "1"), ("svpwm", "2"), ("dpwm", "3"))):
            ttk.Button(btns, text=f"mode {name}", command=lambda k=key: self.send(k)).grid(
                row=6 + i, column=0, sticky="ew", pady=2)
        ttk.Button(btns, text="low sides arm / off", command=lambda: self.send("l")).grid(
            row=9, column=0, sticky="ew", pady=2)
        ttk.Button(btns, text="stop / start", command=lambda: self.send("s")).grid(row=10, column=0, sticky="ew", pady=2)
        ttk.Button(btns, text="status", command=lambda: self.send("?")).grid(row=11, column=0, sticky="ew", pady=2)

        self.status = tk.Text(frm, width=96, height=6, font=("Consolas", 9), state="disabled", wrap="word")
        self.status.grid(row=2, column=0, columnspan=3, pady=(12, 0))

        root.bind("<Up>", lambda _e: self.nudge(1.0))
        root.bind("<Down>", lambda _e: self.nudge(-1.0))
        root.bind("<Prior>", lambda _e: self.nudge(10.0))
        root.bind("<Next>", lambda _e: self.nudge(-10.0))
        root.bind("<space>", lambda _e: self.zero())
        root.bind("0", lambda _e: self.zero())
        root.bind("s", lambda _e: self.send("s"))
        root.protocol("WM_DELETE_WINDOW", self.close)

        threading.Thread(target=self.reader, daemon=True).start()
        self.send_throttle(force=True)  # take over at 0 %
        root.after(SEND_PERIOD_MS, self.tick)

    # ---- serial -------------------------------------------------------------------------
    def send(self, text):
        try:
            self.link.write(text.encode("ascii"))
        except serial.SerialException as exc:
            self.show(f"[serial write failed: {exc}]")

    def send_throttle(self, force=False):
        pm = int(round(self.value.get() * 10.0))
        if force or pm != self.sent_pm:
            self.send(f"t{pm}\r")
            self.sent_pm = pm

    def reader(self):
        buf = b""
        while self.alive:
            try:
                chunk = self.link.read(256)
            except serial.SerialException as exc:
                self.lines.put(f"[serial read failed: {exc}]")
                return
            if not chunk:
                continue
            buf += chunk
            *done, buf = buf.split(b"\n")
            for raw in done:
                line = raw.decode("ascii", "replace").strip()
                if line:
                    self.lines.put(line)

    # ---- ui -----------------------------------------------------------------------------
    def on_move(self):
        self.label.config(text=f"{self.value.get():.1f} %")

    def set_pct(self, pct):
        self.value.set(max(0.0, min(100.0, pct)))
        self.on_move()

    def nudge(self, delta):
        self.set_pct(round(self.value.get() + delta, 1))

    def zero(self):
        self.set_pct(0.0)
        self.send_throttle(force=True)  # don't wait for the next tick

    def show(self, line):
        self.status.config(state="normal")
        self.status.insert("end", line + "\n")
        self.status.delete("1.0", "end-60l")  # keep the last lines only
        self.status.see("end")
        self.status.config(state="disabled")

    def tick(self):
        self.send_throttle()
        while not self.lines.empty():
            self.show(self.lines.get_nowait())
        if self.alive:
            self.root.after(SEND_PERIOD_MS, self.tick)

    def close(self):
        self.alive = False
        try:
            self.link.write(b"t0\r")  # throttle to 0 ...
            self.link.flush()
            time.sleep(0.05)
            self.link.write(b"t\r")   # ... then back to pin 15 (OFF if nothing is connected)
            self.link.flush()
        except serial.SerialException:
            pass
        self.link.close()
        self.root.destroy()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="serial port (default: first Teensy found)")
    args = ap.parse_args()

    port = args.port or find_teensy_port()
    if not port:
        sys.exit("no Teensy found: plug it in (flashed with sine_test) or pass --port COMx")
    try:
        link = serial.Serial(port, 115200, timeout=0.05)  # USB CDC: baud is ignored
    except serial.SerialException as exc:
        sys.exit(f"cannot open {port}: {exc} (is a serial monitor already open?)")

    root = tk.Tk()
    FakeThrottle(root, link)
    root.mainloop()


if __name__ == "__main__":
    main()
