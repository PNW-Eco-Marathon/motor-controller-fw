"""Implementation chapters (6 to 18) for make_equations_pdf.py.

Code excerpts are read from the source files at build time, with their real line numbers,
so the PDF always matches the code it was built from. If a marker line can no longer be
found, the build stops and names it: update the marker below.
"""
import os
from xml.sax.saxutils import escape

from reportlab.lib import colors
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.units import inch
from reportlab.graphics.shapes import Drawing, Rect, String
from reportlab.platypus import (Paragraph, Spacer, Table, TableStyle, PageBreak, KeepTogether, CondPageBreak,
                                Preformatted)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def chapters(g):
    """g: the namespace of make_equations_pdf.py (styles, colors and drawing helpers)."""
    S, W = g["S"], g["W"]
    P, ref_table = g["P"], g["ref_table"]
    box, arrow, poly_arrow, txt, band = g["box"], g["arrow"], g["poly_arrow"], g["txt"], g["band"]
    INK, MUTED, LINE, ACCENT, EQBG = g["INK"], g["MUTED"], g["LINE"], g["ACCENT"], g["EQBG"]
    C_APP, C_MW, C_BSP, C_HAL, C_CORE, C_HW, C_WARN = (g["C_APP"], g["C_MW"], g["C_BSP"], g["C_HAL"],
                                                       g["C_CORE"], g["C_HW"], g["C_WARN"])

    S.setdefault("codeblk", ParagraphStyle("codeblk", fontName="Mono", fontSize=7.2, leading=8.9, textColor=INK))
    S.setdefault("codehead", ParagraphStyle("codehead", fontName="Body-B", fontSize=8.2, leading=10.5,
                                            textColor=ACCENT, spaceBefore=4, spaceAfter=2))

    def C(t):  # inline code, escaped
        return f'<font name="Mono" size="8.3">{escape(t)}</font>'

    def B(t, st="body"):  # body paragraph
        return P(t, st)

    def h1(t):
        return P(t, "h1")

    def h2(t):  # keeps a heading off the bottom of a page
        return [CondPageBreak(2.2 * inch), P(t, "h2")]

    def bullets(items, st="body"):
        return [P("•&nbsp;&nbsp;" + it, st) for it in items]

    def steps(items, st="body"):
        return [P(f"{n}.&nbsp;&nbsp;{it}", st) for n, it in enumerate(items, 1)]

    def table(rows, widths):
        t = ref_table([[r if isinstance(r, str) else str(r) for r in row] for row in rows], widths)
        return [t, Spacer(1, 8)]

    # ------------------------------------------------------------------ code excerpts
    def excerpt(path, start, end=None, count=None, what=None):
        """Lines of `path` from the first line containing `start` to the next line containing
        `end` (inclusive), or `count` lines. `what` is the plain explanation under it."""
        full = os.path.join(ROOT, path)
        with open(full, encoding="utf-8") as f:
            lines = f.read().splitlines()
        # a start marker beginning with "=" must match a whole line (skips forward declarations)
        first = next((n for n, l in enumerate(lines)
                      if (l == start[1:] if start.startswith("=") else start in l)), None)
        if first is None:
            raise SystemExit(f"excerpt marker not found in {path}: {start!r}")
        if end is not None:
            last = next((n for n in range(first + 1, len(lines))
                         if (lines[n] == "}" if end == "}" else end in lines[n])), None)
            if last is None:
                raise SystemExit(f"excerpt end marker not found in {path}: {end!r}")
        else:
            last = first + (count or 1) - 1
        body = lines[first:last + 1]
        indent = min((len(l) - len(l.lstrip()) for l in body if l.strip()), default=0)
        width = len(str(last + 1))
        text = "\n".join(f"{n:>{width}}  {l[indent:]}" for n, l in zip(range(first + 1, last + 2), body))
        pre = Preformatted(text, S["codeblk"], maxLineLength=112, newLineChars=" " * (width + 4))
        t = Table([[pre]], colWidths=[W])
        t.setStyle(TableStyle([("BACKGROUND", (0, 0), (-1, -1), EQBG), ("LEFTPADDING", (0, 0), (-1, -1), 7),
                               ("RIGHTPADDING", (0, 0), (-1, -1), 5), ("TOPPADDING", (0, 0), (-1, -1), 5),
                               ("BOTTOMPADDING", (0, 0), (-1, -1), 5), ("LINEBEFORE", (0, 0), (0, -1), 2, ACCENT)]))
        parts = [P(f"{escape(path)}, lines {first + 1} to {last + 1}", "codehead"), t]
        if what:
            parts.append(P("<b>What it does:</b> " + what, "small"))
        parts.append(Spacer(1, 6))
        return KeepTogether(parts) if (last - first) < 45 else parts

    def add(story, x):
        # a code block that follows a heading pulls the heading along, so a heading never ends a page
        if (isinstance(x, KeepTogether) and story and isinstance(story[-1], Paragraph)
                and story[-1].style.name == "h2"):
            x = KeepTogether([story.pop()] + list(x._content))
        if isinstance(x, list):
            story.extend(x)
        else:
            story.append(x)

    # ------------------------------------------------------------------ figures
    def fig_layers():
        d = Drawing(W, 236)
        rows = [("Application (src/)", "main.c: starts everything, USB commands, status text", C_APP),
                ("Tasks (src/tasks/)", "motor_control, current_measurement: one folder and one library per task", C_APP),
                ("Middleware (libs/middleware/)", "rtos: FreeRTOS glue, panic, console lock   |   freertos: the kernel, unchanged", C_MW),
                ("Board support (libs/bsp/teensy40/)", "the ONLY place that knows pin numbers: gates, halls, LED, flash, USB console", C_BSP),
                ("Chip driver (libs/hal/adc/)", "i.MX RT1062 ADC1/ADC2: single reads, DMA capture, DMA stream. No pin numbers", C_HAL),
                ("Teensy core (downloaded at build)", "startup, clocks, USB stack, analogWrite, attachInterrupt, EEPROM emulation", C_CORE),
                ("Hardware", "Teensy 4.0 (i.MX RT1062, Cortex-M7, 600 MHz) on the controller PCB", C_HW)]
        h = 30
        for k, (t, l, fill) in enumerate(rows):
            y = 236 - (k + 1) * (h + 3)
            d.add(Rect(0, y, W, h, rx=4, ry=4, fillColor=fill, strokeColor=LINE, strokeWidth=0.6))
            d.add(String(8, y + 18, t, fontName="Body-B", fontSize=8.4, fillColor=INK))
            d.add(String(8, y + 7, l, fontName="Body", fontSize=7.2, fillColor=MUTED))
        return d

    def fig_boot():
        d = Drawing(W, 300)
        items = [("Power on / reset", "Teensy core ResetHandler: clocks, RAM, USB, SysTick at 1 kHz", colors.white),
                 ("bsp_init()", "status LED pin to output, LED off", C_BSP),
                 ("motor_control_init()", "all 6 gate pins LOW first, 8 kHz PWM, hall pins + interrupt (inert), throttle ADC2", C_HW),
                 ("current_measurement_init()", "ADC1 calibrated with 4x averaging, pads A0/A2/A3 set to analog", C_HAL),
                 ("create_task() x 4", "led (1), print (2), current_meas (3), motor (4): memory from the FreeRTOS heap", C_APP),
                 ("rtos_start()", "console mutex, patch SVC/PendSV/SysTick vectors, vTaskStartScheduler()", C_MW),
                 ("Scheduler running", "highest ready task runs first: motor task loads or learns the hall table", C_APP)]
        h, gap = 34, 9
        for k, (t, l, fill) in enumerate(items):
            y = 300 - (k + 1) * h - k * gap + 6
            box(d, 60, y, W - 120, h, t, [l], fill=fill, tsize=8.6, lsize=7.0)
            if k:
                arrow(d, W / 2, y + h + gap, W / 2, y + h, w=1.1)
        return d

    def fig_priority():
        d = Drawing(W, 250)
        lv = [("Hall interrupt", "NVIC level 8 (core default 128), every hall edge, no RTOS calls", C_HW, W),
              ("SysTick interrupt", "1 kHz: Teensy millis() + FreeRTOS tick", C_HW, W),
              ("timer service (7)", "created by FreeRTOS, unused by our code", C_CORE, W * 0.70),
              ("motor (4)", "1 ms: throttle, safety, hall table, output refresh", C_APP, W * 0.96),
              ("current_meas (3)", "1 ms: A0/A2/A3, capture, stream", C_HAL, W * 0.88),
              ("print (2)", "10 ms poll: USB commands, status, stream packets", C_BSP, W * 0.80),
              ("led (1)", "500 ms: heartbeat", colors.white, W * 0.64),
              ("idle (0)", "runs when nothing else is ready", C_CORE, W * 0.58)]
        h = 24
        for k, (t, l, fill, w) in enumerate(lv):
            y = 250 - (k + 1) * (h + 5)
            d.add(Rect(0, y, w, h, rx=3, ry=3, fillColor=fill, strokeColor=LINE, strokeWidth=0.6))
            d.add(String(7, y + 8.5, t, fontName="Body-B", fontSize=8.2, fillColor=INK))
            d.add(String(118, y + 8.5, l, fontName="Body", fontSize=7.2, fillColor=MUTED))
        txt(d, 0, 4, "Top = most urgent. An interrupt stops any task; a ready task stops every task below it.",
            size=7.0, color=MUTED)
        return d

    def fig_adc_chain():
        d = Drawing(W, 110)
        names = [("PIT3", ["timer, 24 MHz", "fires at 80 / 40 kHz"]), ("XBAR", ["routes the", "trigger signal"]),
                 ("ADC_ETC", ["starts 1 or 3", "conversions"]), ("ADC1", ["12-bit", "conversion"]),
                 ("DMA ch. 31", ["copies results", "no CPU needed"]), ("RAM2 buffer", ["480 KB capture /", "128 KB ring"])]
        bw = 74
        gp = (W - 6 * bw) / 5
        for k, (t, ls) in enumerate(names):
            x = k * (bw + gp)
            box(d, x, 44, bw, 50, t, ls, fill=C_HAL if k < 4 else C_BSP, tsize=8.4, lsize=6.8)
            if k:
                arrow(d, x - gp, 69, x, 69, w=1.1)
        txt(d, 0, 22, "Once started, the whole chain runs in hardware: the CPU only checks progress once per millisecond.",
            size=7.2, color=MUTED)
        txt(d, 0, 10, "Capture: 1 conversion (A0) per trigger.  Stream: 3 chained conversions (A0, A2, A3) per trigger.",
            size=7.2, color=MUTED)
        return d

    def fig_packet():
        d = Drawing(W, 70)
        fields = [("magic", "u16  0xA55A", 2), ("count", "u16", 2), ("seq", "u32  frame no.", 4),
                  ("flags", "u16  bit0=gap", 2), ("sum", "u16", 2), ("samples[count]", "u16 each: A0, A2, A3, A0 ...", 8)]
        unit = W / 20
        x = 0
        for t, l, n in fields:
            w = n * unit
            box(d, x, 22, w - 2, 40, t, [l], fill=C_APP if t != "samples[count]" else C_HAL, tsize=8.2, lsize=6.6)
            x += w
        txt(d, 0, 8, "12-byte header, then 2 x count bytes. All values little-endian.", size=7.2, color=MUTED)
        return d

    story = []
    story.append(PageBreak())

    # ================================================================== 6
    story.append(h1("6. The program from A to Z: how to read the rest"))
    add(story, B(
        "Sections 1 to 5 explain what the controller does and the math behind it. Sections 6 to 19 explain how the "
        "program is built, piece by piece, so a new team member who knows basic C can find, read and change any part "
        "of it. Each section starts with a plain summary, then shows the real code with its file name and line numbers, "
        "followed by what that code does."))
    add(story, B(
        "The code excerpts are copied from the source files every time this PDF is built (" + C("docs/make_equations_pdf.py") +
        "), so the line numbers match the branch the PDF was built from. To rebuild it after changing the code, run "
        + C("python docs/make_equations_pdf.py docs/SEM_firmware_equations_and_architecture.pdf") +
        " (needs " + C("pip install reportlab pymupdf") + ")."))
    add(story, h2("6.1 Where things are"))
    add(story, table([
        ["Folder or file", "What is in it"],
        [C("src/main.c"), "The start of the program: creates the tasks, answers USB commands, prints status, sends captures and streams."],
        [C("src/freertos_config/FreeRTOSConfig.h"), "All FreeRTOS settings (tick rate, heap size, priorities, safety checks)."],
        [C("src/tasks/motor_control/"), "Throttle, hall sensors, commutation, hall table learning and storage, stall protection."],
        [C("src/tasks/current_measyrement/"), "Current measurement on A0, A2, A3: 1 kHz readings, capture, stream. (Folder name is spelled this way.)"],
        [C("libs/bsp/teensy40/"), "Board support: pin numbers, gate outputs, hall inputs, LED, flash storage, USB console."],
        [C("libs/hal/adc/"), "Driver for the two analog-to-digital converters of the chip, including timer and DMA sampling."],
        [C("libs/middleware/rtos/"), "Glue between FreeRTOS and the Teensy core, fault handler (panic), console lock."],
        [C("libs/middleware/freertos/"), "The FreeRTOS kernel V11.2.0 itself. Never edited."],
        [C("test/"), "Standalone bench programs: hall_log, sine_lut (sine_test), gates_off. Section 16."],
        [C("scripts/"), "PC tools: sem_tool.py (build, flash, monitor, capture), hall_plot.py, live_current_plot.m, fake_throttle.py."],
        [C("cmake/, CMakeLists.txt, toolchain.cmake"), "Build rules. Section 7."],
        [C("tools/"), "teensy_loader_cli for Windows, and blank.c (the image used by erase)."],
    ], [2.3 * inch, W - 2.3 * inch]))
    add(story, h2("6.2 Layers: who may talk to whom"))
    add(story, B(
        "The code is stacked in layers. A layer only calls the layers below it. The most important rule: only the board "
        "support layer knows pin numbers. The motor code says \"turn on phase A high side\", and " + C("bsp.c") +
        " decides that this means pin 23. Moving a pin is therefore a one-line change in " + C("bsp.h") + "."))
    story.append(fig_layers())
    story.append(P("Figure 6.1: the software layers, top (application) to bottom (hardware).", "caption"))

    # ================================================================== 7
    story.append(CondPageBreak(3 * inch))
    story.append(h1("7. Building and flashing"))
    add(story, B(
        "You never call the compiler yourself. " + C("python scripts/sem_tool.py build") + " runs CMake, which runs the ARM "
        "compiler on every file and produces " + C("build/sem_motor_controller.hex") + ", the file the Teensy loads. The "
        "README has the install steps; this section explains what happens inside."))
    add(story, h2("7.1 What a build does, step by step"))
    add(story, steps([
        C("sem_tool.py build") + " runs " + C("cmake -S . -B build -G Ninja") + " the first time (configure), then "
        + C("cmake --build build") + ".",
        C("toolchain.cmake") + " finds " + C("arm-none-eabi-gcc") + " (from " + C("ARM_TOOLCHAIN_DIR") + ", " + C("DEV_TOOLS")
        + " or " + C("PATH") + ") and sets the Cortex-M7 flags: " + C("-mcpu=cortex-m7 -mfloat-abi=hard -mfpu=fpv5-d16") + ".",
        C("cmake/teensy4_core.cmake") + " downloads the PJRC Teensy core (git tag 1.62) once into " + C("build/_deps")
        + " and builds it as a library. Our code uses its startup code, USB stack and linker script " + C("imxrt1062.ld") + ".",
        C("FreeRTOS_Kernel_import.cmake") + " builds the kernel with port " + C("GCC_ARM_CM4F") + " and heap scheme "
        + C("heap_4") + ". (The CM4F port is the correct one for this Cortex-M7; the CM7 port is only for early silicon.)",
        C("versioning.cmake") + " reads " + C("version.txt") + " and the git hash and writes " + C("build/generated/version.h") + ".",
        "Each folder builds one static library (" + C("hal_adc") + ", " + C("bsp_teensy40") + ", " + C("rtos") + ", "
        + C("motor_control") + ", " + C("current_measurement") + "), and " + C("main.c") + " is linked with all of them.",
        C("cmake/firmware_targets.cmake") + " turns the linked " + C(".elf") + " into " + C(".hex") + " and " + C(".bin")
        + ", writes a " + C(".map") + " file and prints the memory use.",
    ]))
    add(story, B("Our own code is compiled with strict warnings (" + C("-Wall -Wextra -Wshadow") + " and more, see "
                 + C("PROJECT_WARNINGS") + " in " + C("CMakeLists.txt") + "). A new warning usually points at a real bug."))
    add(story, h2("7.2 What flashing does"))
    add(story, steps([
        C("sem_tool.py flash") + " builds first, then looks for the Teensy's USB serial port by its USB vendor ID (0x16C0).",
        "It opens that port at 134 baud. The Teensy core treats this as \"reboot into the bootloader\", so no button press is needed.",
        "It runs " + C("teensy_loader_cli --mcu=TEENSY40 -w -v build/sem_motor_controller.hex") + ", which waits for the "
        "bootloader, writes the file and restarts the board.",
        "If the soft reboot fails (for example the board runs a crashed program), press the white button on the Teensy once.",
    ]))
    add(story, B(C("sem_tool.py erase") + " loads " + C("tools/blank/blank.c") + " instead: a program that does nothing except "
                 "keep USB alive, so the next flash still works without the button. The saved hall table lives in a separate flash area "
                 "(EEPROM emulation) and is expected to survive flashing; section 5 lists this as a point to confirm."))

    # ================================================================== 8
    story.append(CondPageBreak(3 * inch))
    story.append(h1("8. Boot: from power-on to a running motor task"))
    add(story, B(
        "Before " + C("main()") + " runs, the Teensy core's startup code sets the clocks to 600 MHz, copies variables into "
        "RAM, starts USB and starts the 1 kHz SysTick timer. " + C("main()") + " then prepares the hardware in a safe "
        "order, creates the tasks and hands control to FreeRTOS. It never returns."))
    story.append(fig_boot())
    story.append(P("Figure 8.1: boot order. The gate pins are made safe before anything else that touches the power stage.", "caption"))
    add(story, excerpt("src/main.c", "int main(void)", end="rtos_start();",
                       what="Each " + C("create_task()") + " call reserves a stack and a task control block from the "
                       "FreeRTOS heap and marks the task ready. Nothing runs yet. " + C("rtos_start()") + " starts the "
                       "scheduler, which immediately switches to the highest-priority ready task: " + C("motor") + ". "
                       "If any task cannot be created (heap too small), " + C("create_task()") + " calls "
                       + C("rtos_panic()") + " and the LED flashes fast (section 9.8)."))
    add(story, excerpt("src/main.c", "static void create_task(", end="}",
                       what="A small wrapper so a failed task creation can never be ignored."))

    # ================================================================== 9
    story.append(CondPageBreak(3 * inch))
    story.append(h1("9. The RTOS: tasks, priorities and timing"))
    add(story, h2("9.1 Why an RTOS"))
    add(story, B(
        "The first version was an Arduino sketch with one big loop: read the halls, set the outputs, print, repeat. "
        "Printing over USB can block for up to 120 ms. During that time the loop could not react to the motor, which is "
        "dangerous at speed. FreeRTOS splits the work into tasks with priorities. A more urgent task always interrupts "
        "a less urgent one, so slow work (printing) can never delay fast work (driving the motor)."))
    add(story, B(
        "<b>Key words.</b> A <i>task</i> is a C function with its own stack that runs in an endless loop, as if it had the "
        "CPU to itself. The <i>scheduler</i> decides which task runs. FreeRTOS here is <i>preemptive</i>: the highest-priority "
        "task that is ready always runs, and it takes the CPU away from a lower one immediately. A task gives the CPU away "
        "when it waits (for example " + C("vTaskDelayUntil()") + "). The <i>tick</i> is a 1 ms timer interrupt that wakes "
        "waiting tasks. An <i>interrupt</i> (ISR) is hardware calling a function directly; it runs above all tasks."))
    add(story, h2("9.2 The settings that matter"))
    add(story, table([
        ["Setting (FreeRTOSConfig.h)", "Value", "What it means for us"],
        [C("configUSE_PREEMPTION"), "1", "A higher-priority task takes over immediately when it becomes ready."],
        [C("configUSE_TIME_SLICING"), "1", "Tasks with the same priority share the CPU each tick. (Ours all have different priorities.)"],
        [C("configTICK_RATE_HZ"), "1000", "1 tick = 1 ms. All periods are whole milliseconds. The tick is shared with the Teensy core (9.7)."],
        [C("configMAX_PRIORITIES"), "8", "Priorities 0 (lowest) to 7. We use 1 to 4; 0 is idle, 7 is the timer task."],
        [C("configMINIMAL_STACK_SIZE"), "256 words", "Stack for the idle task. Stack sizes are in 32-bit words: 256 words = 1 KB."],
        [C("configTOTAL_HEAP_SIZE"), "64 KB", "Memory for task stacks, task blocks and the mutex. Placed in fast DTCM RAM. Scheme heap_4."],
        [C("configCHECK_FOR_STACK_OVERFLOW"), "2", "On every task switch, checks the stack end pattern. Overflow leads to a panic (9.8)."],
        [C("configUSE_MALLOC_FAILED_HOOK"), "1", "If the heap runs out, panic instead of continuing with a NULL pointer."],
        [C("configASSERT"), "panic", "Internal kernel checks also end in " + C("rtos_panic()") + "."],
        [C("configUSE_NEWLIB_REENTRANT"), "1", "Each task gets its own C library state, so " + C("printf") + " with " + C("%f") + " is safe in several tasks."],
        [C("configGENERATE_RUN_TIME_STATS"), "1", "Counts CPU time per task using " + C("micros()") + ". Not printed yet; available for measuring CPU load."],
        [C("configKERNEL_INTERRUPT_PRIORITY"), "15", "The kernel's own interrupts run at the lowest NVIC priority."],
        [C("configMAX_SYSCALL_INTERRUPT_PRIORITY"), "2", "Interrupts at NVIC level 2 to 15 may call FreeRTOS " + C("...FromISR()") + " functions and are masked in critical sections. Levels 0 and 1 are never masked."],
    ], [2.5 * inch, 0.72 * inch, W - 3.22 * inch]))
    add(story, h2("9.3 The tasks and why they have these priorities"))
    story.append(fig_priority())
    story.append(P("Figure 9.1: everything that can run, from most to least urgent.", "caption"))
    add(story, table([
        ["Task", "Priority", "Period", "Stack", "Defined in", "Why this priority"],
        [C("motor"), "4", "1 ms", "512 words (2 KB)", C("motor_control.h"), "Safety-critical: throttle, stall cut-off. Must never wait for anything else."],
        [C("current_meas"), "3", "1 ms", "512 words", C("current_measurement.h"), "Regular sampling; it owns ADC1. Less critical than the motor."],
        [C("print"), "2", "10 ms poll, status 1 s", "512 words", C("main.c (HELLO_*)"), "USB can block for a long time, so it sits below all real-time work."],
        [C("led"), "1", "500 ms", "256 words", C("main.c (LED_*)"), "Only shows the program is alive."],
    ], [1.05 * inch, 0.62 * inch, 0.9 * inch, 0.95 * inch, 1.4 * inch, W - 4.92 * inch]))
    add(story, B("The commutation itself is not a task. It runs in the hall interrupt, above every task (9.5). The motor task "
                 "only changes the duty and checks safety 1000 times a second."))
    add(story, excerpt("src/tasks/motor_control/motor_control.h", "#define MOTOR_CONTROL_STACK_WORDS", count=3,
                       what="Each task module publishes its own stack size, priority and period. " + C("main.c")
                       + " uses these names when it creates the task, so the numbers live next to the code they belong to."))
    add(story, h2("9.4 Running at a fixed rate"))
    add(story, excerpt("src/tasks/current_measyrement/current_measurement.c", "TickType_t              last_wake", end="vTaskDelayUntil",
                       what=C("vTaskDelayUntil()") + " sleeps until exactly one period after the previous wake-up. "
                       "Plain " + C("vTaskDelay(1)") + " would sleep 1 ms after the work finished, so the rate would drift "
                       "with the work time. While the task sleeps, lower-priority tasks get the CPU."))
    add(story, B("After a long job (the 3 s capture, the 2.4 s hall learning) the code sets " + C("last_wake = xTaskGetTickCount()")
                 + ". Without that, " + C("vTaskDelayUntil()") + " would try to catch up on thousands of missed periods at once."))
    add(story, h2("9.5 The hall interrupt"))
    add(story, excerpt("src/tasks/motor_control/motor_control.c", "static void hall_isr(void)", end="}",
                       what="Called by the hardware on any edge of any of the three hall pins. It counts the edge and, "
                       "when the motor is running, calls " + C("commutate()") + ": read the halls, look up the step, switch "
                       "the MOSFETs. It never calls FreeRTOS, never waits and never prints."))
    add(story, B(
        "<b>Its priority.</b> The Teensy core gives every interrupt NVIC priority 128, which is level 8 of 16 (lower number "
        "= more urgent). Level 8 is inside the range FreeRTOS masks (2 to 15), so " + C("taskENTER_CRITICAL()") + " holds "
        "the hall interrupt off for a few microseconds. The motor task relies on that (9.6). The hall pins share one "
        "interrupt line on this chip (" + C("IRQ_GPIO6789") + "); " + C("attachInterrupt()") + " in " + C("bsp_hall_init()")
        + " sets it up."))
    add(story, h2("9.6 Sharing data between tasks and the interrupt"))
    add(story, B("Two pieces of code running \"at the same time\" must never see a half-written value. The program uses four "
                 "simple patterns, and nothing else:"))
    add(story, table([
        ["Pattern", "Where", "How it works"],
        ["Snapshot", C("motor_control_get_snapshot()") + ", " + C("current_measurement_get_snapshot()"),
         "The owning task fills a whole struct, then copies it in one go inside a critical section. Readers copy it out the same way. Nobody reads a struct while it changes."],
        ["Critical section", C("taskENTER_CRITICAL()") + " in the motor task",
         "Interrupts at level 2 to 15 (including the hall interrupt) are held off while the duty is updated and the outputs are refreshed. Keep these sections to a few lines."],
        ["volatile flag", C("s_identify_request") + ", " + C("s_capture_state") + ", " + C("s_stream_state"),
         "One side sets a flag, the owning task acts on it at its next period. " + C("volatile") + " makes the compiler read it from memory every time."],
        ["Mutex", "USB console", "Every USB write takes the console mutex, so lines from two tasks never mix. Never print from an interrupt."],
        ["One owner per peripheral", "ADC1: current task. ADC2: motor task.", "An ADC has one result register, so two tasks may never use the same ADC. That is why the throttle is on ADC2."],
    ], [1.05 * inch, 1.95 * inch, W - 3.0 * inch]))
    add(story, excerpt("src/tasks/motor_control/motor_control.c", "/* new duty + refresh; masked against the hall ISR", end="taskEXIT_CRITICAL();",
                       what="The motor task changes the duty and refreshes the outputs while the hall interrupt is held off. "
                       "Without this, a hall edge in the middle could switch to a new step with half-updated values."))
    add(story, excerpt("src/tasks/motor_control/motor_control.c", "void motor_control_get_snapshot(", end="taskEXIT_CRITICAL();",
                       what="The snapshot pattern from the reader's side: a whole-struct copy inside a critical section. "
                       "The print task uses it to build the status line."))
    add(story, B("<b>Memory barrier.</b> Before the motor task sets " + C("s_running = true") + " it executes " + C("dmb")
                 + " (data memory barrier). This guarantees the hall table is completely written to memory before the "
                 "interrupt is allowed to use it."))
    add(story, h2("9.7 How FreeRTOS and the Teensy core share the hardware"))
    add(story, B(
        "The Teensy core already uses the SysTick timer at 1 kHz for " + C("millis()") + " and " + C("micros()")
        + ", and keeps the interrupt table in RAM. FreeRTOS needs SysTick too. Instead of letting FreeRTOS reprogram it "
        "(which would break " + C("millis()") + "), " + C("rtos.c") + " shares it: one interrupt does both jobs."))
    add(story, excerpt("libs/middleware/rtos/rtos.c", "static void rtos_systick_isr(void)", end="vTaskStartScheduler();",
                       what=C("rtos_systick_isr()") + " runs the Teensy bookkeeping, then the FreeRTOS tick once the scheduler "
                       "runs. The empty " + C("vPortSetupTimerInterrupt()") + " stops FreeRTOS from reprogramming SysTick. "
                       + C("rtos_start()") + " creates the console mutex, then writes the FreeRTOS handlers for SVC, PendSV "
                       "and SysTick into the RAM vector table and starts the scheduler."))
    add(story, B("Also in " + C("rtos.c") + ": " + C("__malloc_lock()") + " and " + C("__malloc_unlock()") + " pause the scheduler "
                 "while the C library allocates memory (" + C("printf") + " with " + C("%f") + " does), so two tasks never "
                 "change the C library heap at the same time."))
    add(story, h2("9.8 When something goes wrong: rtos_panic()"))
    add(story, excerpt("libs/middleware/rtos/rtos.c", "void rtos_panic(const char *reason", end="}",
                       what="Turns all interrupts off (so the hall interrupt stops switching too), stores the reason, file "
                       "and line in global variables a debugger can read, and flashes the LED at about 10 Hz forever."))
    add(story, table([
        ["What happened", "Who calls rtos_panic()", "Reason stored"],
        ["A task used more stack than it has", C("vApplicationStackOverflowHook()"), "the task name, file \"stack overflow\""],
        ["The FreeRTOS heap is full", C("vApplicationMallocFailedHook()"), "\"malloc failed\""],
        ["A kernel check failed", C("configASSERT") + " via " + C("rtos_assert_failed()"), "\"configASSERT\" + file and line"],
        ["A task could not be created", C("create_task()") + " in main.c", "\"task create failed\""],
        ["The scheduler did not start", C("rtos_start()"), "\"scheduler start failed\""],
    ], [2.2 * inch, 2.4 * inch, W - 4.6 * inch]))
    add(story, B("Recovery: power-cycle or reflash. To find the cause, attach a debugger and read " + C("g_rtos_panic_reason")
                 + ", " + C("g_rtos_panic_file") + " and " + C("g_rtos_panic_line") + ". A stack overflow usually means a task "
                 "needs a bigger " + C("..._STACK_WORDS") + "."))

    # ================================================================== 10
    story.append(CondPageBreak(3 * inch))
    story.append(h1("10. Board support: pins, gates, flash and USB"))
    add(story, B("Everything that depends on how the Teensy is wired to the PCB lives in " + C("libs/bsp/teensy40/")
                 + ". The rest of the program calls functions like " + C("bsp_gate_write()") + " and never sees a pin number."))
    add(story, excerpt("libs/bsp/teensy40/bsp.h", "/* Gate driver: H = high side", end="#define BSP_PIN_GATE_CL",
                       what="The six gate pins. High sides must be PWM-capable pins (FlexPWM). The comments note the two "
                       "bodge wires on the current board: the PCB traces reach pins 20 and 21, and wires on the back connect "
                       "them to 5 and 4. Pins 20 and 21 are left as inputs and never driven."))
    add(story, h2("10.1 Switching the MOSFETs safely"))
    add(story, excerpt("libs/bsp/teensy40/bsp.c", "void bsp_gate_write(", end="/* 2) make", what=None))
    add(story, B("<b>What it does:</b> break-before-make. Everything that must turn off is switched off first (shown above), and only then "
                 "is anything new switched on (the \"make\" half that follows has the same shape, with " + C("HIGH") + " and the duty). A high side and the low side of the same phase are never on together, which "
                 "would short the battery (shoot-through). High sides get a PWM duty with " + C("analogWrite()")
                 + " (0 to 255); low sides are simply on or off. This function is not reentrant: only " + C("motor_control.c")
                 + " calls it, inside the interrupt or a critical section.", "small"))
    add(story, h2("10.2 Flash storage (EEPROM emulation)"))
    add(story, B("The Teensy has no real EEPROM. The core emulates 1080 bytes of it in flash. " + C("bsp_nvm_read()")
                 + " and " + C("bsp_nvm_write()") + " wrap it with range checks. Writing only rewrites bytes that changed, but "
                 "a flash erase disables interrupts for up to tens of milliseconds, so the firmware only writes while the "
                 "motor is off. Only the hall table is stored there (section 12.4)."))
    add(story, h2("10.3 USB console"))
    add(story, B("The Teensy appears on the PC as a USB serial (CDC) port. " + C("bsp_debug_printf()") + " formats into a "
                 "256-byte buffer and writes it under the console lock. " + C("bsp_debug_is_connected()")
                 + " is true only when a PC program has the port open (the DTR line is set), so the stream stops when the "
                 "PC closes the port. Never print from an interrupt: printing can block, and the lock is a FreeRTOS mutex."))

    # ================================================================== 11
    story.append(CondPageBreak(3 * inch))
    story.append(h1("11. The ADC driver"))
    add(story, B("The i.MX RT1062 has two 12-bit ADCs. " + C("libs/hal/adc/") + " drives them at register level and knows "
                 "nothing about pins (the BSP passes in which channel and pad to use). It offers three ways to sample:"))
    add(story, table([
        ["Mode", "Function", "Used for", "How"],
        ["Single read", C("hal_adc_read()"), "Throttle (ADC2) every 1 ms; A0/A2/A3 (ADC1) every 1 ms",
         "Software starts one conversion and waits for it (about 20 µs with 4x hardware averaging)."],
        ["Capture", C("hal_adc_capture_start()"), "3 s of A0 at 80 kHz", "Timer + DMA fill a buffer once. No CPU used while it runs."],
        ["Stream", C("hal_adc_stream_start()"), "A0, A2, A3 at 40 kHz, forever", "Timer + DMA fill a ring buffer that wraps around."],
    ], [0.85 * inch, 1.45 * inch, 1.9 * inch, W - 4.2 * inch]))
    story.append(fig_adc_chain())
    story.append(P("Figure 11.1: the hardware chain used by capture and stream.", "caption"))
    add(story, B("Rules from " + C("hal_adc.h") + " you must keep: each ADC has one owner task; capture and stream use PIT "
                 "channel 3 and DMA channel 31, so nothing else may use them; DMA buffers must be 32-byte aligned and must "
                 "not share a cache line with other data, because the CPU cache and the DMA do not see each other's writes. "
                 "That is why the capture buffer is declared like this:"))
    add(story, excerpt("src/tasks/current_measyrement/current_measurement.c", "/* RAM2 (cached, DMA buffer)", count=3,
                       what="A 480 KB buffer placed in RAM2 (" + C(".dmabuffers") + " section), aligned to 32 bytes. The "
                       "stream reuses the start of the same buffer as its ring, because a capture and a stream never run "
                       "together."))

    # ================================================================== 12
    story.append(CondPageBreak(3 * inch))
    story.append(h1("12. Motor control, line by line"))
    add(story, B("File: " + C("src/tasks/motor_control/motor_control.c") + ". The method is six-step (trapezoidal) "
                 "commutation from EasyController2. Section 1.1 shows the idea; the equations are E1 to E15 in section 2."))
    add(story, h2("12.1 From step number to transistors"))
    add(story, excerpt("src/tasks/motor_control/motor_control.c", "static void write_pwm(uint8_t motor_state", end="        default: /* All off */",
                       what="Each step (0 to 5) powers one phase high with PWM and one phase low, fully on. Duty 0 or an "
                       "invalid step turns everything off. This table is the whole \"drive\" of the motor."))
    add(story, h2("12.2 Reading the halls and the throttle"))
    add(story, excerpt("src/tasks/motor_control/motor_control.c", "static uint8_t get_halls(void)", end="    return (uint8_t)(hall & 0x7U);",
                       what="Reads the three hall pins four times. A pin counts as 1 if it read 1 at least twice. This "
                       "majority vote ignores a short noise spike from the switching MOSFETs (equation E4)."))
    add(story, excerpt("src/tasks/motor_control/motor_control.c", "static uint8_t read_throttle(uint16_t *adc10_out)", end="    return (uint8_t)adc;",
                       what="Reads the throttle on ADC2, shifts 12-bit down to 10-bit so the original sketch's limits "
                       "150 and 710 still apply, and scales that range to a duty of 0 to 255 (equation E2). A failed read "
                       "returns 0, so the motor stops."))
    add(story, h2("12.3 One commutation step"))
    add(story, excerpt("src/tasks/motor_control/motor_control.c", "static void commutate(void)", end="    s_last_state =",
                       what="Halls to step to outputs. Called from the hall interrupt on every edge, and from the motor "
                       "task every 1 ms inside a critical section, so it never runs twice at once."))
    add(story, h2("12.4 Learning and storing the hall table"))
    add(story, excerpt("src/tasks/motor_control/motor_control.c", "static void identify_halls(void)", end="    write_pwm(0U, 0U); /* Turn phases off */",
                       what="For each of the six steps, switch between step i and i+1 every millisecond for 400 ms at a low "
                       "duty (20 of 255). The rotor settles half-way between them, then the halls are read. The +2 maps that "
                       "half step to the step that drives the rotor forward. Total time about 2.4 s."))
    add(story, B(C("hall_table_valid()") + " then rejects a table that cannot be right: codes 0 and 7 must be unused, codes 1 to "
                 "6 must map to the six steps exactly once, and neighbouring steps must differ in exactly one hall bit (equation "
                 "E8). A good table is stored in flash as a " + C("hall_record_t") + ": a magic number "
                 + C("MOTOR_HALL_NVM_MAGIC") + ", the 8-byte table and a CRC-8. On boot it is only used if the magic, the CRC "
                 "and the validity check all pass. A failed learn erases the magic, so an old table is never used silently."))
    add(story, h2("12.5 The motor task loop"))
    add(story, excerpt("src/tasks/motor_control/motor_control.c", "        /* Release latch: after boot", end="            s_stall_count++;",
                       what="Three safety rules in a few lines. The motor may only drive when the table is valid, the "
                       "throttle has been released once since power-up (" + C("wait_release") + "), no stall is latched, and "
                       "the throttle is above 0. The stall timer restarts on every hall edge; 500 ms of driving with no edge "
                       "latches a stall until the throttle goes back to 0."))
    add(story, B("Each period the loop also: counts hall edges to detect standstill (throttle 0 and no edge for 500 ms), "
                 "handles an " + C("h") + " request only at standstill, refreshes the outputs under a critical section "
                 "(9.6), and publishes the snapshot."))

    # ================================================================== 13
    story.append(CondPageBreak(3 * inch))
    story.append(h1("13. Current measurement"))
    add(story, B("File: " + C("src/tasks/current_measyrement/current_measurement.c") + ". The sensing hardware is not on the "
                 "PCB yet (bench only); the firmware is ready. Equations E16 to E30 in section 3 cover the conversion to amps, "
                 "the gain choice, the filter and the stream math."))
    add(story, table([
        ["Mode", "Started by", "What the task does every 1 ms"],
        ["Normal", "always", "Reads A0, A2, A3 once each (4x hardware averaging), converts to volts and mA, low-pass filters, tracks min/max."],
        ["Capture", C("c") + " over USB", "Switches ADC1 to no averaging, starts the 80 kHz DMA capture, waits up to 6 s (twice the nominal 3 s), stops, "
         "recalibrates ADC1 for normal mode, computes the checksum. The snapshot pauses for those 3 s."],
        ["Stream", C("s") + " over USB, " + C("x") + " to stop", "Starts the 40 kHz 3-channel DMA ring, then each period checks the ring is still moving "
         "(no movement for 100 ms or a DMA error = failed) and updates the snapshot from the newest 10-sample average."],
    ], [0.8 * inch, 1.1 * inch, W - 1.9 * inch]))
    add(story, excerpt("src/tasks/current_measyrement/current_measurement.c", "=static float current_meas_raw_to_milliamps(uint16_t raw, float gain)", end="}",
                       what="Volts at the pin minus the 1.65 V zero point, divided by gain times shunt resistance (equation "
                       "E16). The 1 mΩ shunt and the gains are bench values; change them here and in the PC tools."))
    add(story, B("The stream has a single reader: the print task calls " + C("current_measurement_stream_read()") + " to take "
                 "new frames out of the ring. If it falls more than 100 ms behind, frames are lost, the next packet carries "
                 "the gap flag, and the frame number jumps so the PC still knows the time of every sample."))

    # ================================================================== 14
    story.append(CondPageBreak(3 * inch))
    story.append(h1("14. Talking to the PC: the USB protocol"))
    add(story, B("Everything goes over the one USB serial port. The PC sends single characters; the board answers with "
                 "text lines, and with binary data for capture and stream. Only one program can have the port open at a time."))
    add(story, table([
        ["PC sends", "Board does", "Board answers"],
        [C("h"), "Re-learn the hall table, only at standstill (motor moves ~2.4 s)",
         C("hall table identified and saved to flash") + ", or " + C("hall identification failed - motor stays OFF ('h' to retry)")
         + ", or " + C("hall identify rejected: motor not stopped (throttle 0, wheel still)")],
        [C("c"), "One 3 s capture of A0 at 80 kHz", C("SEMCAP,<count>,<rate_hz>,<elapsed_ms>,<checksum>") + " then count x u16, or " + C("SEMCAP_ERR")],
        [C("s"), "Start the 3-channel stream", C("SEMSTREAM,<rate_hz>,<channels>") + " then binary packets, or " + C("SEMSTREAM_ERR")],
        [C("x"), "Stop the stream", "Status text resumes"],
        ["(nothing)", "Normal operation", "Status lines once per second (README: Reading the status line)"],
    ], [0.7 * inch, 2.2 * inch, W - 2.9 * inch]))
    add(story, h2("14.1 Stream packet format"))
    story.append(fig_packet())
    story.append(P("Figure 14.1: one stream packet. Packets follow each other with no gaps.", "caption"))
    add(story, excerpt("src/main.c", "typedef struct /* naturally aligned", end="_Static_assert(sizeof(stream_packet_t)",
                       what="The packet as a C struct. The compile-time checks guarantee the header is exactly 12 bytes "
                       "with no padding, and that a 10-sample average spans whole PWM periods (equation E28). " + C("seq")
                       + " is the frame number since the stream started (time = seq / 4000 s); " + C("sum") + " lets the PC "
                       "check it is still in sync."))

    # ================================================================== 15
    story.append(CondPageBreak(3 * inch))
    story.append(h1("15. PC tools"))
    add(story, table([
        ["Tool", "Command", "What it does"],
        [C("sem_tool.py"), C("build / rebuild / clean"), "Configure and build with CMake and Ninja (" + C("--debug") + " for -Og)."],
        ["", C("flash [--target NAME]"), "Build, soft-reboot over 134 baud, load the .hex with teensy_loader_cli (7.2)."],
        ["", C("erase"), "Load the blank image."],
        ["", C("monitor [--port COMx]"), "Serial terminal (pyserial miniterm). Ctrl+] quits."],
        ["", C("capture"), "Sends " + C("c") + ", checks count and checksum, writes " + C("captures/current_<date>.csv") + " with time_s, raw, volts, amps."],
        ["", C("stream [--seconds N]"), "Sends " + C("s") + ", checks packet rate, gaps and sync, then sends " + C("x") + "."],
        ["", C("info / setup-vscode"), "Shows where it found each tool / copies VS Code tasks into .vscode/."],
        [C("hall_plot.py"), C("--revs 1"), "Reads the hall_log image's output, counts edges and net steps, flags bad transitions, plots them. Pole pairs = net steps / (6 x turns)."],
        [C("live_current_plot.m"), "Run in MATLAB", "Oscilloscope-style live plot of the 3-channel stream; Save writes .csv, .mat, .fig and .png to captures/. Set " + C("port") + " at the top."],
        [C("fake_throttle.py"), C("[--port COMx]"), "Slider window that replaces the throttle for the sine_test image (sends " + C("t<0..1000>") + ")."],
    ], [1.45 * inch, 1.6 * inch, W - 3.05 * inch]))
    add(story, B("The conversion constants in " + C("sem_tool.py") + " (" + C("CAPTURE_SHUNT_OHMS") + ", "
                 + C("CAPTURE_AMP_GAIN") + ", " + C("STREAM_AMP_GAINS") + ") and at the top of " + C("live_current_plot.m")
                 + " must match " + C("current_measurement.c") + ". They are not shared automatically."))

    # ================================================================== 16
    story.append(CondPageBreak(3 * inch))
    story.append(h1("16. Bench test programs"))
    add(story, B("Small programs that replace the motor firmware on the Teensy for one test. They use the Teensy core "
                 "directly, without FreeRTOS, so they are easy to read. Flash one with "
                 + C("python scripts/sem_tool.py flash --target NAME") + " and flash the motor firmware again afterwards."))
    add(story, table([
        ["Target", "Folder", "Drives the MOSFETs?", "Use it to"],
        [C("hall_log"), C("test/hall_log/"), "No, all gates LOW", "Check hall wiring and count pole pairs. Prints every hall edge with a microsecond time stamp; "
         + C("r") + " resets, " + C("u") + " toggles pull-ups, " + C("q") + " quiets the edge lines."],
        [C("sine_test"), C("test/sine_lut/"), "High sides with sine PWM at 40 kHz; low sides only if " + C("l") + " is pressed",
         "Look at sine, SVPWM or DPWM waveforms on a scope with no motor. Keys 1/2/3 pick the mode, +/- the frequency, [ ] the amplitude, s stops. Pin 2 is the scope trigger."],
        [C("gates_off"), C("test/gates_off/"), "No: holds all six LOW", "Tell hardware faults from firmware faults: if the board still draws current with this image, the cause is hardware."],
        [C("blank"), C("tools/blank/"), "No", "Used by " + C("erase") + "."],
    ], [0.8 * inch, 1.3 * inch, 1.45 * inch, W - 3.55 * inch]))

    # ================================================================== 17
    story.append(CondPageBreak(3 * inch))
    story.append(h1("17. How to change things"))
    add(story, h2("17.1 Add a new task"))
    add(story, steps([
        "Create " + C("src/tasks/<name>/") + " with " + C("<name>.c") + ", " + C("<name>.h") + " and a " + C("CMakeLists.txt")
        + " (copy the one in " + C("motor_control/") + " and change the names).",
        "In the header, define " + C("<NAME>_STACK_WORDS") + ", " + C("<NAME>_PRIORITY") + " and " + C("<NAME>_PERIOD_MS")
        + ", plus an " + C("_init()") + " function and the task function " + C("void <name>_task(void *arg)") + ".",
        "In " + C("src/tasks/CMakeLists.txt") + ", add " + C("add_subdirectory(<name>)") + " and the library name to the "
        + C("tasks") + " list.",
        "In " + C("main.c") + ", call the init function before " + C("rtos_start()") + " and add a " + C("create_task(...)") + " line.",
        "Pick the priority by urgency: below the motor task (4) unless it is more safety-critical than the motor. Priority 7 "
        "is taken by the timer task.",
        "Write the task as an endless loop with " + C("vTaskDelayUntil()") + ". Share results with a snapshot (9.6). Never "
        "busy-wait, and never use an ADC another task owns.",
        "Start with 512 words of stack. If the LED flashes fast with \"stack overflow\", increase it.",
    ]))
    add(story, h2("17.2 Other common changes"))
    add(story, table([
        ["Change", "Where", "Watch out for"],
        ["Move a pin", C("libs/bsp/teensy40/bsp.h") + " (and " + C("bsp.c") + " for analog inputs)", "High sides need PWM-capable pins. Pins 0, 1, 18, 19 are reserved for CAN and I2C. All pins are 3.3 V only."],
        ["Throttle range", C("MOTOR_THROTTLE_LOW / HIGH") + " in motor_control.h", "10-bit counts. Read " + C("adc") + " in the status line with the throttle at rest and at full."],
        ["PWM frequency", C("MOTOR_PWM_FREQ_HZ"), "A " + C("_Static_assert") + " in main.c needs 10 x f to be a multiple of 40 000 (f a multiple of 4 kHz). Gate driver and MOSFET heating change too."],
        ["Stall time", C("MOTOR_STALL_TIMEOUT_MS"), "Must be longer than the slowest hall edge spacing and long enough to start uphill."],
        ["Force every board to re-learn", C("MOTOR_HALL_NVM_MAGIC"), "Change the number; the stored tables no longer match."],
        ["Shunt or gains", C("current_measurement.c") + ", " + C("sem_tool.py") + ", " + C("live_current_plot.m"), "Change all three, or the PC shows wrong amps."],
        ["New USB command", C("command_poll()") + " in main.c", "Pick an unused letter. Do the work in the owning task through a flag, not in the print task."],
    ], [1.25 * inch, 2.1 * inch, W - 3.35 * inch]))

    # ================================================================== 18
    story.append(CondPageBreak(3 * inch))
    story.append(h1("18. Troubleshooting"))
    add(story, table([
        ["What you see", "Likely cause", "What to do"],
        ["LED flashes fast (~10 Hz)", "rtos_panic(): stack overflow, heap full, failed check", "Read g_rtos_panic_reason with a debugger; raise the task's stack size."],
        ["LED does not blink, no COM port", "Blank image, crashed early, or bad cable", "Try another data cable; press the Teensy button and flash."],
        [C("table=NONE") + ", identification failed", "Learned with no motor power, or hall wiring", "Connect the battery, wheel still, send " + C("h") + ". Check J2 if it fails again."],
        [C("hall=0") + " or " + C("hall=7"), "A hall sensor unplugged or shorted", "Check the hall connector and 5 V supply. Use the hall_log image."],
        [C("(release throttle to arm)") + " stays", "Throttle reads above 150 at rest", "Check " + C("adc") + " in the status line; adjust MOTOR_THROTTLE_LOW."],
        [C("STALLED") + " while driving", "No hall edge for 500 ms with throttle on", "Wheel blocked, too much load, or a hall wire loose. Release the throttle to re-arm."],
        [C("ADC ERROR") + " / " + C("CLIPPED"), "ADC init failed / reading at 0 or full scale", "Check the sense amp supply and wiring; for CLIPPED the gain is too high for that current."],
        ["capture or stream: port in use", "The monitor has the port open", "Close the monitor (Ctrl+]) first."],
        ["Stream shows gaps", "The PC reads too slowly", "Close other programs on the port; the frame number still gives correct times."],
        ["Build: arm-none-eabi-gcc not found", "Toolchain not on PATH", "Set ARM_TOOLCHAIN_DIR or add the toolchain's bin to PATH."],
        ["Build: Teensy core download fails", "No internet on first configure", "Connect once, or pass " + C("-DTEENSY_CORE_DIR=<path to cores/teensy4>") + "."],
        ["Flash waits forever", "Soft reboot did not reach the board", "Press the white button on the Teensy once."],
    ], [1.6 * inch, 2.05 * inch, W - 3.65 * inch]))

    # ================================================================== 19
    story.append(PageBreak())
    story.append(h1("19. Glossary"))
    add(story, table([
        ["Term", "Meaning"],
        ["ADC", "Analog-to-digital converter: turns a voltage (0 to 3.3 V) into a number (0 to 4095)."],
        ["BSP", "Board support package: the code that knows how this board is wired."],
        ["Commutation", "Switching to the next pair of motor wires as the rotor turns."],
        ["Critical section", "A few lines during which interrupts (level 2 to 15) and task switches are held off."],
        ["DMA", "Direct memory access: hardware that copies data (here ADC results to RAM) without the CPU."],
        ["DTCM / RAM2", "Fast RAM next to the CPU (heap, variables) / larger RAM used for the DMA buffers."],
        ["Duty", "Fraction of each PWM period a switch is on, 0 to 255 here."],
        ["EEPROM emulation", "1080 bytes of flash used like a small non-volatile memory (hall table)."],
        ["Heap / stack", "Heap: memory handed out at run time (task stacks). Stack: each task's own working memory for local variables and calls."],
        ["ISR / interrupt", "A function the hardware calls immediately when an event happens, above all tasks."],
        ["Mutex", "A lock only one task can hold at a time (used for the USB console)."],
        ["NVIC", "The Cortex-M interrupt controller. Lower priority number = more urgent."],
        ["PIT / XBAR / ADC_ETC", "Chip blocks: periodic timer / signal router / ADC trigger controller (figure 11.1)."],
        ["Preemptive", "A higher-priority task takes the CPU from a lower one immediately."],
        ["Snapshot", "A complete copy of a module's latest values, copied in one go."],
        ["Tick", "The 1 ms timer interrupt that drives FreeRTOS timing."],
        ["volatile", "C keyword: always read the variable from memory, because an interrupt or another task may change it."],
    ], [1.5 * inch, W - 1.5 * inch]))
    return story
