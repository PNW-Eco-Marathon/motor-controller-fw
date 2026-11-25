#!/usr/bin/env python3
"""
sem_tool.py - build / flash / erase / monitor for the SEM motor controller (Teensy 4.0)

    python scripts/sem_tool.py build   [--debug]
    python scripts/sem_tool.py rebuild [--debug]
    python scripts/sem_tool.py clean
    python scripts/sem_tool.py flash   [--no-build]
    python scripts/sem_tool.py erase   [--no-build]
    python scripts/sem_tool.py monitor [--port COM5]
    python scripts/sem_tool.py capture [--port COM5]   (saves current samples to captures/*.csv)
    python scripts/sem_tool.py stream  [--port COM5] [--seconds 10]   (4 kHz averaged live stream test)
    python scripts/sem_tool.py info
    python scripts/sem_tool.py setup-vscode   (copies vscode/*.json -> .vscode/)

Flashing uses teensy_loader_cli if found, otherwise Teensyduino's teensy_post_compile +
Teensy Loader GUI. Override the search with the TEENSY_TOOLS environment variable
(directory that contains teensy_loader_cli and/or teensy_post_compile).
"""
import argparse
import glob
import os
import platform
import shutil
import stat
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_BUILD_DIR = os.path.join(ROOT, "build")
FIRMWARE = "sem_motor_controller"
BLANK = "blank"
MCU = "TEENSY40"
TEENSY_VID = 0x16C0
EXE = ".exe" if os.name == "nt" else ""
FLASH_SIZE_KB = 1984  # Teensy 4.0 program flash

CAPTURE_DIR = os.path.join(ROOT, "captures")
CAPTURE_TIMEOUT_S = 20
# Must match current_meas_raw_to_milliamps() in current_measurement.c
CAPTURE_ADC_VREF_V = 3.3
CAPTURE_ADC_MAX_RAW = 4095
CAPTURE_SENSOR_MIDPOINT_V = CAPTURE_ADC_VREF_V / 2  # 1.65 V, zero current
CAPTURE_SHUNT_OHMS = 0.001  # 1 mOhm, same as CURRENT_MEAS_SHUNT_RESISTANCE_OHMS
CAPTURE_AMP_GAIN = 50.0
STREAM_AMP_GAINS = (CAPTURE_AMP_GAIN, 20.0, 100.0)  # A0, A2, A3: same as CURRENT_MEAS_AMP_GAIN*
STREAM_NAMES = ("A0", "A2", "A3")

# Emoji output must never crash the tool (e.g. output piped through cmake on a cp1252 console)
for _stream in (sys.stdout, sys.stderr):
    try:
        _stream.reconfigure(encoding="utf-8", errors="replace")
    except (AttributeError, ValueError):
        pass

# command -> (emoji, label) for the result banner
RESULT_STYLE = {
    "build":        ("🔨", "BUILD"),
    "rebuild":      ("💣", "REBUILD"),
    "clean":        ("🗑️", "CLEAN"),
    "flash":        ("⚡", "FLASH"),
    "erase":        ("🧹", "ERASE"),
    "capture":      ("💾", "CAPTURE"),
    "setup-vscode": ("🛠️", "VS CODE SETUP"),
}


# --------------------------------------------------------------------------------------
# helpers
# --------------------------------------------------------------------------------------
def log(msg):
    print(f"[sem_tool] {msg}", flush=True)


def run(cmd, check=True):
    log(" ".join(f'"{c}"' if " " in c else c for c in cmd))
    result = subprocess.run(cmd)
    if check and result.returncode != 0:
        log(f"FAILED (exit {result.returncode})")
        sys.exit(result.returncode)
    return result.returncode


def teensy_tool_dirs():
    """Candidate directories that may contain the PJRC command line tools."""
    dirs = []
    if os.environ.get("TEENSY_TOOLS"):
        dirs.append(os.environ["TEENSY_TOOLS"])
    # Bundled with the project (no Arduino/Teensyduino needed)
    bundled = os.path.join(ROOT, "tools", "teensy_loader_cli")
    if platform.system() == "Windows":
        dirs.append(os.path.join(bundled, "windows-x64"))
    dirs.append(bundled)
    home = os.path.expanduser("~")
    system = platform.system()
    if system == "Windows":
        local = os.environ.get("LOCALAPPDATA", os.path.join(home, "AppData", "Local"))
        dirs += sorted(glob.glob(os.path.join(local, "Arduino15", "packages", "teensy", "tools", "teensy-tools", "*")), reverse=True)
        for pf in (os.environ.get("ProgramFiles(x86)"), os.environ.get("ProgramFiles")):
            if pf:
                dirs.append(os.path.join(pf, "Arduino", "hardware", "tools"))
    elif system == "Darwin":
        dirs += sorted(glob.glob(os.path.join(home, "Library", "Arduino15", "packages", "teensy", "tools", "teensy-tools", "*")), reverse=True)
    else:
        dirs += sorted(glob.glob(os.path.join(home, ".arduino15", "packages", "teensy", "tools", "teensy-tools", "*")), reverse=True)
    return [d for d in dirs if os.path.isdir(d)]


def find_tool(name):
    for d in teensy_tool_dirs():
        p = os.path.join(d, name + EXE)
        if os.path.isfile(p):
            return p
    return shutil.which(name)


# --------------------------------------------------------------------------------------
# build
# --------------------------------------------------------------------------------------
def configure(build_dir, build_type):
    cache = os.path.join(build_dir, "CMakeCache.txt")
    needs = not os.path.isfile(os.path.join(build_dir, "build.ninja"))
    if not needs and os.path.isfile(cache):
        with open(cache, encoding="utf-8", errors="ignore") as f:
            needs = f"CMAKE_BUILD_TYPE:STRING={build_type}" not in f.read()
    if needs:
        run(["cmake", "-S", ROOT, "-B", build_dir, "-G", "Ninja", f"-DCMAKE_BUILD_TYPE={build_type}"])


def build(build_dir, build_type, targets=None):
    configure(build_dir, build_type)
    cmd = ["cmake", "--build", build_dir]
    for t in targets or []:
        cmd += ["--target", t]
    run(cmd)


def _force_remove(func, path, _exc):
    """rmtree error handler: git marks pack files read-only, which Windows refuses to delete."""
    os.chmod(path, stat.S_IWRITE | stat.S_IREAD)
    func(path)


def clean(build_dir):
    if os.path.isdir(build_dir):
        log(f"removing {build_dir}")
        if sys.version_info >= (3, 12):
            shutil.rmtree(build_dir, onexc=_force_remove)
        else:
            shutil.rmtree(build_dir, onerror=_force_remove)


# --------------------------------------------------------------------------------------
# flash
# --------------------------------------------------------------------------------------
def soft_reboot_to_bootloader():
    """
    Ask the running firmware to jump into the HalfKay bootloader.
    The Teensy core reboots into the bootloader when its USB serial port is opened at
    134 baud. Works on Windows too (teensy_loader_cli's own -s doesn't on Win32).
    Returns True if a request was sent.
    """
    try:
        import serial
    except ImportError:
        log("pyserial missing (pip install pyserial) -> can't soft reboot, press the button")
        return False
    port = find_teensy_port()
    if not port:
        log("no running Teensy serial port found -> press the white button on the Teensy")
        return False
    log(f"soft reboot via {port} @134 baud")
    try:
        s = serial.Serial(port, 134)
        time.sleep(0.1)
        s.close()
    except Exception:  # port vanishes as the board reboots, that's expected
        pass
    return True


def load_hex(hex_path):
    if not os.path.isfile(hex_path):
        log(f"hex not found: {hex_path} (run build first)")
        sys.exit(1)

    loader = find_tool("teensy_loader_cli")
    if loader:
        log(f"using {loader}")
        soft_reboot_to_bootloader()
        log("waiting for bootloader (press the white button if nothing happens) ...")
        # -w wait for the bootloader to appear, -v verbose
        run([loader, f"--mcu={MCU}", "-w", "-v", hex_path])
        log("done - board is running the new image")
        return

    post = find_tool("teensy_post_compile")
    if post:
        tools_dir = os.path.dirname(post)
        log(f"teensy_loader_cli not found, using Teensy Loader via {post}")
        stem = os.path.splitext(os.path.basename(hex_path))[0]
        run([post, f"-file={stem}", f"-path={os.path.dirname(hex_path)}", f"-tools={tools_dir}", f"-board={MCU}", "-reboot"])
        log("Teensy Loader window will program the board (press the button if it asks)")
        return

    log("no Teensy loader found. Expected tools/teensy_loader_cli/windows-x64/teensy_loader_cli.exe,")
    log("or teensy_loader_cli on PATH, or TEENSY_TOOLS=<dir>. See `sem_tool.py info`.")
    sys.exit(1)


# --------------------------------------------------------------------------------------
# monitor
# --------------------------------------------------------------------------------------
def find_teensy_port():
    try:
        from serial.tools import list_ports
    except ImportError:
        log("pyserial missing: pip install pyserial")
        sys.exit(1)
    for p in list_ports.comports():
        if p.vid == TEENSY_VID:
            return p.device
    return None


def monitor(port, baud):
    if not port:
        for _ in range(20):  # board may still be enumerating after a flash
            port = find_teensy_port()
            if port:
                break
            time.sleep(0.25)
    if not port:
        log("no Teensy serial port found (is the app running with USB_SERIAL?)")
        sys.exit(1)
    log(f"opening {port}  (Ctrl+] to quit)")
    run([sys.executable, "-m", "serial.tools.miniterm", "--raw", "--eol", "CRLF", port, str(baud)], check=False)


# --------------------------------------------------------------------------------------
# capture: ask the board for one current capture and save it as a CSV file
# --------------------------------------------------------------------------------------
def capture(port):
    import csv
    import struct
    from datetime import datetime

    import serial

    port = port or find_teensy_port()
    if not port:
        log("no Teensy serial port found (is it plugged in and running the firmware?)")
        sys.exit(1)

    try:
        link = serial.Serial(port, 115200, timeout=1)
    except serial.SerialException:
        log(f"{port} is in use: close the serial monitor (Ctrl+] in its terminal) and try again")
        sys.exit(1)

    with link:
        link.reset_input_buffer()
        link.write(b"c")
        log("capturing current...")

        # Normal status text can arrive first: skip everything before the header line
        received = b""
        header = None
        deadline = time.monotonic() + CAPTURE_TIMEOUT_S
        while header is None and time.monotonic() < deadline:
            received += link.read(4096)
            start = received.find(b"SEMCAP")
            end = received.find(b"\r\n", start) if start >= 0 else -1
            if end >= 0:
                header = received[start:end].decode("ascii", "replace")
                received = received[end + 2:]
        if header is None:
            log("no capture received: flash the latest firmware and try again")
            sys.exit(1)
        if header.startswith("SEMCAP_ERR"):
            log("the board reported that the capture failed")
            sys.exit(1)

        _, count, rate_hz, elapsed_ms, checksum = header.split(",")
        count, rate_hz, elapsed_ms, checksum = int(count), int(rate_hz), int(elapsed_ms), int(checksum)

        log("transferring...")
        needed = count * 2
        deadline = time.monotonic() + CAPTURE_TIMEOUT_S
        while len(received) < needed and time.monotonic() < deadline:
            received += link.read(65536)

    if len(received) < needed:
        log(f"transfer incomplete: got {len(received)} of {needed} bytes. Nothing was saved.")
        sys.exit(1)

    samples = struct.unpack(f"<{count}H", received[:needed])
    if (sum(samples) & 0xFFFFFFFF) != checksum:
        log("data was corrupted during transfer. Nothing was saved.")
        sys.exit(1)

    # The board measures the capture time, so a slower real rate still gets a correct time column
    measured_hz = count / (elapsed_ms / 1000.0) if elapsed_ms > 0 else float(rate_hz)
    sample_hz = rate_hz
    if abs(measured_hz - rate_hz) > (rate_hz * 0.01):
        log(f"WARNING: sampled at about {measured_hz:.0f} Hz instead of {rate_hz} Hz")
        sample_hz = measured_hz

    os.makedirs(CAPTURE_DIR, exist_ok=True)
    path = os.path.join(CAPTURE_DIR, datetime.now().strftime("current_%Y%m%d_%H%M%S.csv"))
    with open(path, "w", newline="") as f:
        out = csv.writer(f)
        out.writerow(["time_s", "raw", "volts", "amps"])
        for i, raw in enumerate(samples):
            volts = raw * CAPTURE_ADC_VREF_V / CAPTURE_ADC_MAX_RAW
            amps = (volts - CAPTURE_SENSOR_MIDPOINT_V) / (CAPTURE_AMP_GAIN * CAPTURE_SHUNT_OHMS)
            out.writerow([f"{i / sample_hz:.7f}", raw, f"{volts:.4f}", f"{amps:.3f}"])

    log(f"saved {count} samples ({count / sample_hz:.1f} s at {sample_hz:.0f} Hz) to:")
    log(f"  {path}")


# --------------------------------------------------------------------------------------
# stream: continuous binary ADC stream test (rate, gaps, sync). Packet format: src/main.c
# --------------------------------------------------------------------------------------
STREAM_MAGIC = b"\x5a\xa5"  # u16 0xA55A little-endian
STREAM_HEADER_LEN = 12      # magic, count, seq, flags, sum
STREAM_MAX_SAMPLES = 256
STREAM_FLAG_GAP = 0x0001


def stream_parse(buf):
    """Pull complete packets out of buf. Returns (packets, rest, sync_errors).
    Each packet is (seq, gap, samples tuple). Bytes before a valid packet are skipped."""
    import struct

    packets, sync_errors, pos = [], 0, 0
    while True:
        start = buf.find(STREAM_MAGIC, pos)
        if start < 0:
            # keep a possible half magic at the end
            return packets, buf[-1:] if buf.endswith(STREAM_MAGIC[:1]) else b"", sync_errors
        if len(buf) - start < STREAM_HEADER_LEN:
            return packets, buf[start:], sync_errors
        _, count, seq, flags, chk = struct.unpack_from("<HHIHH", buf, start)
        if not (1 <= count <= STREAM_MAX_SAMPLES):
            sync_errors += 1
            pos = start + 1
            continue
        end = start + STREAM_HEADER_LEN + count * 2
        if len(buf) < end:
            return packets, buf[start:], sync_errors
        samples = struct.unpack_from(f"<{count}H", buf, start + STREAM_HEADER_LEN)
        if (sum(samples) & 0xFFFF) != chk:
            sync_errors += 1
            pos = start + 1
            continue
        packets.append((seq, bool(flags & STREAM_FLAG_GAP), samples))
        pos = end


def stream(port, seconds):
    import serial

    port = port or find_teensy_port()
    if not port:
        log("no Teensy serial port found (is it plugged in and running the firmware?)")
        sys.exit(1)
    try:
        link = serial.Serial(port, 115200, timeout=0.05)
    except serial.SerialException:
        log(f"{port} is in use: close the serial monitor (Ctrl+] in its terminal) and try again")
        sys.exit(1)

    with link:
        link.reset_input_buffer()
        link.write(b"s")

        # Status text can arrive first: skip everything up to the header line
        received, rate_hz = b"", None
        deadline = time.monotonic() + 5
        while rate_hz is None and time.monotonic() < deadline:
            received += link.read(4096)
            if b"SEMSTREAM_ERR" in received:
                log("the board reported that the stream failed to start")
                sys.exit(1)
            start = received.find(b"SEMSTREAM,")
            end = received.find(b"\r\n", start) if start >= 0 else -1
            if end >= 0:
                fields = received[start + 10:end].split(b",")
                if len(fields) != 2 or int(fields[1]) != len(STREAM_NAMES):
                    log("unexpected stream format: flash the latest firmware and try again")
                    link.write(b"x")
                    sys.exit(1)
                rate_hz = int(fields[0])
                received = received[end + 2:]
        if rate_hz is None:
            log("no stream header received: flash the latest firmware and try again")
            sys.exit(1)

        log(f"streaming at {rate_hz} Hz, Ctrl+C to stop" + (f" (or after {seconds} s)" if seconds else ""))
        total = gaps = sync_errors = 0
        expected_seq = None
        t0 = t_report = time.monotonic()
        n_report = 0
        channels = len(STREAM_NAMES)
        last = (2048,) * channels
        try:
            while not seconds or (time.monotonic() - t0) < seconds:
                received += link.read(65536)
                packets, received, errs = stream_parse(received)
                sync_errors += errs
                for seq, gap, samples in packets:
                    if gap or (expected_seq is not None and seq != expected_seq):
                        gaps += 1
                    frames = len(samples) // channels
                    expected_seq = seq + frames
                    total += frames
                    n_report += frames
                    last = samples[-channels:]
                now = time.monotonic()
                if now - t_report >= 1.0:
                    readings = []
                    for name, gain, raw in zip(STREAM_NAMES, STREAM_AMP_GAINS, last):
                        volts = raw * CAPTURE_ADC_VREF_V / CAPTURE_ADC_MAX_RAW
                        amps = (volts - CAPTURE_SENSOR_MIDPOINT_V) / (gain * CAPTURE_SHUNT_OHMS)
                        readings.append(f"{name} raw={raw:4d} ({volts:.3f} V, {amps * 1000:.1f} mA)")
                    log(f"{n_report / (now - t_report):8.0f} frames/s  gaps={gaps}  sync_errors={sync_errors}  "
                        + "  ".join(readings))
                    t_report, n_report = now, 0
        except KeyboardInterrupt:
            pass
        finally:
            link.write(b"x")

    elapsed = time.monotonic() - t0
    log(f"received {total} frames in {elapsed:.1f} s ({total / max(elapsed, 1e-9):.0f}/s), "
        f"gaps={gaps}, sync_errors={sync_errors}")


# --------------------------------------------------------------------------------------
# result banner
# --------------------------------------------------------------------------------------
def find_objdump(build_dir):
    """arm-none-eabi-objdump next to the objcopy CMake picked (same toolchain)."""
    cache = os.path.join(build_dir, "CMakeCache.txt")
    if os.path.isfile(cache):
        with open(cache, encoding="utf-8", errors="ignore") as f:
            for line in f:
                if line.startswith("CMAKE_OBJCOPY:"):
                    objcopy = line.split("=", 1)[1].strip()
                    objdump = objcopy.replace("objcopy", "objdump")
                    if os.path.isfile(objdump):
                        return objdump
    return shutil.which("arm-none-eabi-objdump")


def elf_sections(elf_path, objdump):
    """[(name, size, vma, lma, flags)] for allocated sections."""
    out = subprocess.run([objdump, "-h", elf_path], capture_output=True, text=True).stdout.splitlines()
    sections = []
    for i, line in enumerate(out):
        parts = line.split()
        if len(parts) >= 6 and parts[0].isdigit() and i + 1 < len(out):
            flags = out[i + 1]
            if "ALLOC" in flags:
                sections.append((parts[1], int(parts[2], 16), int(parts[3], 16), int(parts[4], 16), flags))
    return sections


def memory_usage_lines(build_dir, name):
    """Flash usage of the program image, from the linked ELF."""
    elf = os.path.join(build_dir, name + ".elf")
    objdump = find_objdump(build_dir)
    if not (os.path.isfile(elf) and objdump):
        return []
    secs = elf_sections(elf, objdump)

    def used(lo, hi, use_lma=False):
        return sum(sz for (_, sz, vma, lma, fl) in secs
                   if lo <= (lma if use_lma else vma) < hi and (not use_lma or "LOAD" in fl))

    kb = 1024
    flash = used(0x60000000, 0x60000000 + FLASH_SIZE_KB * kb, use_lma=True)

    def row(label, value, total, note):
        pct = 100.0 * value / total if total else 0.0
        filled = int(round(pct / 5))                                  # 20-char bar
        bar = "█" * filled + "░" * (20 - filled)
        return f" {label:<6}{value / kb:7.1f} KB / {total / kb:6.0f} KB  {pct:5.1f}%  {bar}  {note}"

    return [
        "=" * 60,
        "📊 Memory usage",
        row("FLASH", flash, FLASH_SIZE_KB * kb, "program image"),
    ]


def print_banner(ok, command, elapsed_s, details=None, exit_code=0):
    emoji, label = RESULT_STYLE[command]
    line = "=" * 60
    print(line, flush=True)
    if ok:
        print(f"  ✅ {emoji}  {label} SUCCEEDED   ⏱️  {elapsed_s:.1f} s", flush=True)
    else:
        print(f"  ❌ {emoji}  {label} FAILED (exit {exit_code})   ⏱️  {elapsed_s:.1f} s", flush=True)
    for d in details or []:
        print(f"  {d}", flush=True)
    print(line, flush=True)


# --------------------------------------------------------------------------------------
def setup_vscode():
    src = os.path.join(ROOT, "vscode")
    dst = os.path.join(ROOT, ".vscode")
    os.makedirs(dst, exist_ok=True)
    for f in sorted(glob.glob(os.path.join(src, "*.json"))):
        target = os.path.join(dst, os.path.basename(f))
        if os.path.exists(target):
            log(f"keeping existing {target}")
            continue
        shutil.copy2(f, target)
        log(f"created {target}")


def info():
    log(f"project root : {ROOT}")
    log(f"cmake        : {shutil.which('cmake')}")
    log(f"ninja        : {shutil.which('ninja')}")
    log(f"gcc (PATH)   : {shutil.which('arm-none-eabi-gcc')}")
    log(f"DEV_TOOLS    : {os.environ.get('DEV_TOOLS')}")
    log(f"ARM_TOOLCHAIN_DIR : {os.environ.get('ARM_TOOLCHAIN_DIR')}")
    log(f"tool dirs    : {teensy_tool_dirs()}")
    log(f"loader_cli   : {find_tool('teensy_loader_cli')}")
    log(f"post_compile : {find_tool('teensy_post_compile')}")
    try:
        log(f"teensy port  : {find_teensy_port()}")
    except SystemExit:
        pass


def main():
    ap = argparse.ArgumentParser(description="SEM motor controller build tool (Teensy 4.0)")
    ap.add_argument("command", choices=["build", "rebuild", "clean", "flash", "erase", "monitor", "capture", "stream", "info", "setup-vscode"])
    ap.add_argument("--build-dir", default=DEFAULT_BUILD_DIR)
    ap.add_argument("--debug", action="store_true", help="Debug build (-Og) instead of Release (-O2)")
    ap.add_argument("--no-build", action="store_true", help="flash/erase: don't build first")
    ap.add_argument("--target", default=FIRMWARE, help="flash: image to load (e.g. sine_test bench image)")
    ap.add_argument("--port", default=None, help="monitor/capture/stream: serial port (auto-detected)")
    ap.add_argument("--seconds", type=float, default=0, help="stream: stop after this many seconds (0 = Ctrl+C)")
    ap.add_argument("--baud", type=int, default=115200)
    args = ap.parse_args()

    build_type = "Debug" if args.debug else "Release"
    bdir = os.path.abspath(args.build_dir)

    if args.command not in RESULT_STYLE:  # monitor / info: no banner
        run_command(args, bdir, build_type)
        return

    start = time.monotonic()
    try:
        run_command(args, bdir, build_type)
    except SystemExit as e:
        code = e.code if isinstance(e.code, int) else 1
        if code != 0:
            print_banner(False, args.command, time.monotonic() - start, exit_code=code)
        raise
    except KeyboardInterrupt:
        print("\n  ⛔ cancelled", flush=True)
        sys.exit(130)

    details = []
    if args.command == "flash":
        details.append("🚀 board is running the new firmware")
    if args.command == "erase":
        details.append("💡 board is blank (LED off), next flash works without the button")
    if args.command in ("build", "rebuild", "flash"):
        for line in memory_usage_lines(bdir, args.target if args.command == "flash" else FIRMWARE):
            print(line, flush=True)

    print_banner(True, args.command, time.monotonic() - start, details)


def run_command(args, bdir, build_type):
    if args.command == "build":
        build(bdir, build_type)
    elif args.command == "rebuild":
        clean(bdir)
        build(bdir, build_type)
    elif args.command == "clean":
        clean(bdir)
    elif args.command == "flash":
        if not args.no_build:
            build(bdir, build_type, [args.target])
        load_hex(os.path.join(bdir, args.target + ".hex"))
    elif args.command == "erase":
        if not args.no_build:
            build(bdir, build_type, [BLANK])
        log("erasing application: loading blank image (LED will stay off)")
        load_hex(os.path.join(bdir, BLANK + ".hex"))
    elif args.command == "monitor":
        monitor(args.port, args.baud)
    elif args.command == "capture":
        capture(args.port)
    elif args.command == "stream":
        stream(args.port, args.seconds)
    elif args.command == "info":
        info()
    elif args.command == "setup-vscode":
        setup_vscode()


if __name__ == "__main__":
    main()
