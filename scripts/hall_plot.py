#!/usr/bin/env python3
"""
hall_plot.py - capture hall sensor edges from the `hall_log` bench image, count them, plot them.

    python scripts/sem_tool.py flash --target hall_log      (once)
    python scripts/hall_plot.py --revs 1                   (capture: Enter or Ctrl+C to stop)
    python scripts/hall_plot.py --csv captures/hall_....csv --revs 1   (re-plot a saved capture)

Pole pairs: mark the shaft, start the capture, turn the shaft by hand exactly --revs full turns
in one direction, press Enter. pole pairs = |net steps| / (6 * revs).
Spinning the motor instead: give --rpm, pole pairs = electrical Hz * 60 / rpm.

Needs: pip install pyserial matplotlib
"""
import argparse
import csv
import os
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CAPTURE_DIR = os.path.join(ROOT, "captures")
TEENSY_VID = 0x16C0

# position of each hall state in the 120-deg cycle 1-3-2-6-4-5 (None = invalid 0 / 7)
CYCLE = [1, 3, 2, 6, 4, 5]
POS = {s: i for i, s in enumerate(CYCLE)}


# --------------------------------------------------------------------------------------
# capture
# --------------------------------------------------------------------------------------
def find_port():
    from serial.tools import list_ports
    for p in list_ports.comports():
        if p.vid == TEENSY_VID:
            return p.device
    return None


def capture(port, seconds):
    """Returns (events, status) with events = [(t_s, state)], t from the reset."""
    import serial

    port = port or find_port()
    if not port:
        sys.exit("no Teensy serial port found (is hall_log flashed and plugged in?)")
    ser = serial.Serial(port, 115200, timeout=0.1)
    time.sleep(0.2)
    ser.reset_input_buffer()
    ser.write(b"r")  # reset counters + time on the board

    stop = threading.Event()
    if seconds is None:
        def wait_enter():
            try:
                input()
            except EOFError:
                pass
            stop.set()
        threading.Thread(target=wait_enter, daemon=True).start()
        print(f"capturing on {port}: turn the shaft, press Enter to stop")
    else:
        print(f"capturing on {port} for {seconds} s")

    events = []
    status = None
    started = False
    t_end = None if seconds is None else time.time() + seconds
    buf = b""
    try:
        while not stop.is_set() and (t_end is None or time.time() < t_end):
            buf += ser.read(4096)
            *lines, buf = buf.split(b"\n")
            for raw in lines:
                parts = raw.decode(errors="replace").strip().split(",")
                kind = parts[0]
                if kind == "R":
                    started = True
                    events = [(0.0, int(parts[2]))]
                elif not started:
                    continue  # anything still queued from before the reset
                elif kind == "H" and len(parts) == 3:
                    events.append((int(parts[1]) * 1e-6, int(parts[2])))
                elif kind == "S" and len(parts) == 7:
                    status = dict(zip(("t", "state", "edges", "net", "bad", "dropped"), map(int, parts[1:])))
                    print(f"\r  t={status['t'] / 1e6:6.1f} s  state={status['state']}  edges={status['edges']}"
                          f"  net={status['net']:+d}  bad={status['bad']}  dropped={status['dropped']}   ",
                          end="", flush=True)
    except KeyboardInterrupt:
        pass
    print()
    ser.close()
    if not started:
        sys.exit("no reset reply from the board: is the hall_log image running?")
    return events, status


def save_csv(events):
    os.makedirs(CAPTURE_DIR, exist_ok=True)
    path = os.path.join(CAPTURE_DIR, time.strftime("hall_%Y%m%d_%H%M%S.csv"))
    with open(path, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["t_s", "state", "h1", "h2", "h3"])
        for t, s in events:
            w.writerow([f"{t:.6f}", s, s & 1, (s >> 1) & 1, (s >> 2) & 1])
    print(f"saved {path}")
    return path


def load_csv(path):
    with open(path, newline="") as f:
        return [(float(r["t_s"]), int(r["state"])) for r in csv.DictReader(f)]


# --------------------------------------------------------------------------------------
# analysis
# --------------------------------------------------------------------------------------
def analyse(events):
    """Net steps along 1-3-2-6-4-5, cumulative position, and everything that looks wrong."""
    seen = {}
    pos = [0]  # cumulative steps after each event
    net = 0
    bad = []
    last = events[0][1] if events and events[0][1] in POS else None  # last VALID state
    for (t0, a), (t1, b) in zip(events, events[1:]):
        seen[b] = seen.get(b, 0) + 1
        if b not in POS:
            bad.append((t1, a, b, "invalid state 0/7"))
        elif last is not None:
            # step between valid states, so a short glitch through 0/7 does not lose a step
            d = (POS[b] - POS[last]) % 6
            if d == 1:
                net += 1
            elif d == 5:
                net -= 1
            elif d != 0:
                bad.append((t1, a, b, f"jump of {d} steps (missed edge?)"))
            last = b
        else:
            last = b
        pos.append(net)
    if events:
        seen[events[0][1]] = seen.get(events[0][1], 0) + 1
    return net, pos, bad, seen


def report(events, net, bad, seen, revs, rpm):
    print("\n---- hall analysis ----")
    print(f"edges: {len(events) - 1}, net steps: {net:+d} "
          f"({'forward 1-3-2-6-4-5' if net >= 0 else 'reverse 1-5-4-6-2-3'})")
    print(f"states seen: {dict(sorted(seen.items()))}")
    if 0 in seen or 7 in seen:
        print("  ! states 0 / 7 seen: a hall wire is open / shorted, pull-ups missing ('u' on the board),"
              " or these are 60-deg halls")
    missing = [s for s in CYCLE if s not in seen]
    if missing and len(events) > 12:
        print(f"  ! valid states never seen: {missing} -> one hall stuck or miswired")
    if bad:
        print(f"  ! {len(bad)} suspicious transitions, first few:")
        for t, a, b, why in bad[:5]:
            print(f"      t={t:.4f} s  {a} -> {b}  {why}")

    cycles = abs(net) / 6.0
    print(f"electrical cycles: {cycles:.2f}")
    result = None
    if revs:
        pp = cycles / revs
        result = pp
        print(f"turns: {revs}  ->  pole pairs = {cycles:.2f} / {revs} = {pp:.2f}"
              f"  ->  {round(pp)} pole pairs ({2 * round(pp)} magnet poles)")
        if abs(pp - round(pp)) > 0.15:
            print("  ! not close to a whole number: count the turns again / turn exactly to the mark")
    if rpm and len(events) > 13:
        # electrical frequency from the last whole cycles in the capture
        t_span = events[-1][0] - events[1][0]
        f_el = (len(events) - 2) / 6.0 / t_span if t_span > 0 else 0.0
        pp = f_el * 60.0 / rpm
        result = result or pp
        print(f"electrical {f_el:.1f} Hz at {rpm} rpm  ->  pole pairs = {pp:.2f}")
    if not revs and not rpm:
        print("give --revs N (turns you made) or --rpm R to get the pole pairs")
    return result


# --------------------------------------------------------------------------------------
# plot
# --------------------------------------------------------------------------------------
def plot(events, pos, bad, title):
    import matplotlib.pyplot as plt

    t = [e[0] for e in events]
    t_end = t[-1] if len(t) > 1 else 1.0
    tt = t + [t_end]  # extend the last level to the end for the step plot
    fig, axes = plt.subplots(5, 1, sharex=True, figsize=(12, 8),
                             gridspec_kw={"height_ratios": [1, 1, 1, 1.5, 2]})
    names = ("HALL_1 (pin 6)", "HALL_2 (pin 7)", "HALL_3 (pin 8)")
    colors = ("tab:blue", "tab:red", "tab:green")
    for bit, (ax, name, c) in enumerate(zip(axes[:3], names, colors)):
        lv = [(e[1] >> bit) & 1 for e in events]
        ax.step(tt, lv + [lv[-1]], where="post", color=c)
        ax.set_ylim(-0.2, 1.2)
        ax.set_yticks([0, 1])
        ax.set_ylabel(name, rotation=0, ha="right", va="center")

    states = [e[1] for e in events]
    axes[3].step(tt, states + [states[-1]], where="post", color="k")
    axes[3].set_yticks(range(8))
    axes[3].set_ylabel("state", rotation=0, ha="right", va="center")
    for tb, _, _, _ in bad:
        axes[3].axvline(tb, color="orange", alpha=0.5)

    cyc = [p / 6.0 for p in pos]
    axes[4].step(tt, cyc + [cyc[-1]], where="post", color="tab:purple")
    axes[4].set_ylabel("electrical\ncycles", rotation=0, ha="right", va="center")
    axes[4].set_xlabel("time [s]")
    axes[4].grid(True, alpha=0.3)
    for ax in axes:
        ax.grid(True, axis="x", alpha=0.3)
    fig.suptitle(title)
    fig.tight_layout()
    plt.show()


def main():
    ap = argparse.ArgumentParser(description="Capture / analyse / plot hall sensor edges (hall_log image)")
    ap.add_argument("--port", help="serial port (default: first Teensy found)")
    ap.add_argument("--seconds", type=float, help="capture for a fixed time instead of until Enter")
    ap.add_argument("--csv", help="analyse + plot a saved capture instead of capturing")
    ap.add_argument("--revs", type=float, help="full mechanical turns made during the capture")
    ap.add_argument("--rpm", type=float, help="known shaft speed during the capture (if spun instead of turned)")
    ap.add_argument("--no-plot", action="store_true")
    args = ap.parse_args()

    if args.csv:
        events = load_csv(args.csv)
        src = os.path.basename(args.csv)
    else:
        events, status = capture(args.port, args.seconds)
        if status and status["dropped"]:
            print(f"  ! board dropped {status['dropped']} edges: counts below are incomplete")
        src = os.path.basename(save_csv(events))

    if len(events) < 2:
        sys.exit("no hall edges captured: turn the shaft (or try 'u' pull-ups in the monitor)")
    net, pos, bad, seen = analyse(events)
    pp = report(events, net, bad, seen, args.revs, args.rpm)
    if not args.no_plot:
        title = f"{src}: {len(events) - 1} edges, net {net:+d} steps = {abs(net) / 6:.2f} el. cycles"
        if pp:
            title += f", pole pairs ~ {pp:.2f}"
        plot(events, pos, bad, title)


if __name__ == "__main__":
    main()
