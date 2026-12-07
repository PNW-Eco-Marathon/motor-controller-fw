# Pantheta Leo motor controller

[easycontroller2]: https://github.com/pgrady3/EasyController2
[easycontroller2-blog]: https://duke-ev.org/blog/2019/11/24/easycontroller2-a-simple-bldc-motor-controller
[teensy40]: https://www.pjrc.com/store/teensy40.html
[teensy-cores]: https://github.com/PaulStoffregen/cores
[teensy-loader-cli]: https://github.com/PaulStoffregen/teensy_loader_cli
[arm-gcc]: https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads
[python]: https://www.python.org/downloads/
[git]: https://git-scm.com/downloads
[freertos]: https://www.freertos.org/
[l6387ed]: https://www.digikey.com/en/products/detail/stmicroelectronics/L6387ED/1665597
[repo]: https://github.com/PNW-Eco-Marathon/motor-controller-fw
[issues]: https://github.com/PNW-Eco-Marathon/motor-controller-fw/issues

[schematic-pdf]: docs/hardware/PCB_Schematics_Final.pdf
[equations-pdf]: docs/SEM_firmware_equations_and_architecture.pdf
[sinusoid-pdf]: https://github.com/PNW-Eco-Marathon/motor-controller-fw/blob/test/docs/SINUSOID_DRIVE.pdf
[overview-pdf]: docs/system_overview.pdf
[license]: LICENSE

Motor controller hardware and firmware for **Pantheta Leo**, the Purdue Northwest car in the Shell Eco-marathon 2026 Prototype class.

The board drives a 48 V, 1000 W brushless motor from a 48 V, 10 Ah battery. A Teensy 4.0 reads the throttle and the motor's hall sensors and switches six MOSFETs to turn the motor. This is a legacy project that the team improves each year. With this year's changes, the car went from 74.6 mi/kWh last year to 99.4 mi/kWh.

![The controller board, top side](docs/images/pcb_top.jpg)

## Table of contents

- [Introduction](#introduction)
  - [Words used in this document](#words-used-in-this-document)
  - [Project status](#project-status)
- [Getting started](#getting-started)
  - [Prerequisites](#prerequisites)
  - [Installation](#installation)
- [Documentation](#documentation)
  - [How the system works](#how-the-system-works)
  - [Hardware](#hardware)
    - [Schematic sheets](#schematic-sheets)
    - [Connectors](#connectors)
    - [Teensy 4.0 pin map](#teensy-40-pin-map)
    - [Known board issue: two bodge wires](#known-board-issue-two-bodge-wires)
    - [Bill of materials](#bill-of-materials)
  - [Firmware](#firmware)
    - [Tasks](#tasks)
    - [How the motor is driven](#how-the-motor-is-driven)
    - [Safety behavior](#safety-behavior)
    - [Hall sensor setup](#hall-sensor-setup)
    - [Settings you may need to change](#settings-you-may-need-to-change)
  - [Operating the controller](#operating-the-controller)
    - [Before you power up](#before-you-power-up)
    - [First power-up on a new motor](#first-power-up-on-a-new-motor)
    - [Reading the status line](#reading-the-status-line)
    - [Serial commands](#serial-commands)
  - [Current measurement (in progress)](#current-measurement-in-progress)
  - [Bench tests](#bench-tests)
    - [Hall sensor log](#hall-sensor-log)
    - [Sine wave test](#sine-wave-test)
  - [Using VS Code](#using-vs-code)
  - [Where it is used](#where-it-is-used)
  - [Repository layout](#repository-layout)
  - [More documents](#more-documents)
- [Contribution](#contribution)
- [Acknowledgement](#acknowledgement)
- [License](#license)
- [Citation](#citation)
- [Contact](#contact)

## Introduction

This repository holds everything needed to build, flash and test the Pantheta Leo motor controller:

- the schematic and PCB layout ([PDF][schematic-pdf])
- the C firmware for the Teensy 4.0, which runs on FreeRTOS
- Python and MATLAB scripts to flash the board, watch it run and record current data
- standalone bench test programs for checking the hall sensors and the gate signals without the motor running

The motor control method is the same one used by Duke Electric Vehicles' [EasyController2][easycontroller2]: read the hall sensors, look up which two motor wires to power, and set the power level from the throttle. This repository moves that method onto FreeRTOS, keeps the original sketch's hall sensor auto-setup and saves its result in flash, and adds stall protection and current logging.

### Words used in this document

| Word | Meaning here |
| --- | --- |
| BLDC motor | Brushless DC motor. It has three wires (phases A, B and C) and no brushes, so the controller must decide which wires to power as the motor turns. |
| Hall sensor | A small magnetic sensor inside the motor. The motor has three. Together they tell the controller where the magnets are, as a number from 1 to 6. |
| Commutation | Switching power to the next pair of motor wires as the motor turns. This board does it in six steps per electrical turn, also called trapezoidal or six-step drive. |
| PWM | Pulse width modulation. The board switches power on and off 8000 times per second. The fraction of time it is on (the duty) sets how hard the motor pushes. |
| MOSFET | The power switch. The board has six: one "high side" switch that connects each motor wire to the battery, and one "low side" switch that connects it to ground. |
| Gate driver | A chip ([L6387ED][l6387ed]) that turns the Teensy's 3.3 V signals into signals strong enough to switch the MOSFETs. |
| Pole pair | One north and one south magnet in the motor. This motor has 23 pole pairs (46 magnets). |
| Electrical turn | One full cycle of the six hall states. With 23 pole pairs, one turn of the wheel is 23 electrical turns. |
| Bootstrap capacitor | A capacitor that stores charge so the gate driver can switch on a high side MOSFET, whose source sits at the motor wire voltage instead of ground. |
| TVS diode | A part that absorbs short voltage spikes on the battery line. |
| VDD | The gate driver supply voltage, made on the board from the battery. |
| Interrupt | A signal that makes the Teensy stop what it is doing and run a short piece of code at once, here when a hall sensor changes. |
| Task | A FreeRTOS job that runs on its own schedule. When two tasks are ready, the one with the higher priority runs first. |
| COM port | The name Windows gives the Teensy's USB serial connection, for example `COM5`. |

### Project status

| Part | Status |
| --- | --- |
| Six-step motor drive from throttle | Working, used on the car |
| Hall sensor auto-setup, saved in flash | Working |
| Stall and power-up protection | Working |
| Current measurement | In progress. Firmware is ready; sensing hardware is wired on a test bench only (see [Current measurement](#current-measurement-in-progress)). |
| Feedback control (closed-loop current or speed) | Planned for this year |
| Sine wave drive | Bench test only (see [Sine wave test](#sine-wave-test)) |
| New PCB revision | Not made yet. The current board needs two bodge wires (see [Known board issue](#known-board-issue-two-bodge-wires)). |

## Getting started

These steps take you from a fresh computer to a Teensy running the motor firmware. They were written for Windows, which is what the team uses. The same commands work on Linux and macOS, except where a step says otherwise.

### Prerequisites

Install these first:

1. **[Arm GNU Toolchain][arm-gcc], version 15.2, for `arm-none-eabi`.** This is the C compiler for the Teensy. After installing, make sure `arm-none-eabi-gcc` runs from a terminal. If it is not on your `PATH`, set the environment variable `ARM_TOOLCHAIN_DIR` to the toolchain folder (the one that contains `bin`).
2. **[Python 3][python].** Used by the build and flash script.
3. **[Git][git].** Used to clone this repository. CMake also uses it once, on the first build, to download the Teensy core library ([PaulStoffregen/cores][teensy-cores], tag 1.62). That first build needs an internet connection.
4. **A Teensy 4.0 and a micro USB data cable.** Some cheap cables carry power only and will not work.

The Python packages (CMake, Ninja and pyserial) are installed in step 3 below.

To flash the Teensy, Windows users need nothing extra: `teensy_loader_cli.exe` is included in `tools/teensy_loader_cli/`. On Linux or macOS, install [teensy_loader_cli][teensy-loader-cli] or Teensyduino, or point the `TEENSY_TOOLS` environment variable at the folder that holds `teensy_loader_cli`.

Optional:

- `matplotlib` (`pip install matplotlib`) for the hall sensor plot script
- MATLAB for the live current plot (`scripts/live_current_plot.m`)
- VS Code, if you want one-click build and flash buttons (see [Using VS Code](#using-vs-code))

### Installation

1. Clone the repository and go into it:

   ```bash
   git clone https://github.com/PNW-Eco-Marathon/motor-controller-fw.git
   cd motor-controller-fw
   ```

2. (Optional) Create a Python virtual environment so the packages stay inside this project:

   ```bash
   python -m venv .venv
   ```

   Then turn it on. The command depends on your terminal:

   | Terminal | Command |
   | --- | --- |
   | Windows PowerShell | `.venv\Scripts\Activate.ps1` |
   | Windows Command Prompt | `.venv\Scripts\activate.bat` |
   | Git Bash, Linux or macOS | `source .venv/Scripts/activate` on Windows, `source .venv/bin/activate` elsewhere |

   If PowerShell says running scripts is disabled, run `Set-ExecutionPolicy -Scope CurrentUser RemoteSigned` once, then try again.

3. Install the Python packages:

   ```bash
   pip install -r requirements.txt
   ```

4. Check that the script can find all the tools:

   ```bash
   python scripts/sem_tool.py info
   ```

   It prints the path it found for CMake, Ninja, the compiler (`gcc (PATH)`) and the Teensy loader (`loader_cli`). If one of these shows `None`, go back to [Prerequisites](#prerequisites). If you set `ARM_TOOLCHAIN_DIR` instead of adding the compiler to `PATH`, `gcc (PATH)` shows `None` and that is fine.

5. Build the firmware:

   ```bash
   python scripts/sem_tool.py build
   ```

   The first build takes longer because it downloads the Teensy core. When it finishes, the file to flash is `build/sem_motor_controller.hex`, and the script prints how much flash memory the program uses.

6. Plug the Teensy into the computer with the USB cable and flash it:

   ```bash
   python scripts/sem_tool.py flash
   ```

   The script reboots the Teensy into its loader over USB, so you normally do not need to press the button on the Teensy. If flashing stalls, press the button once.

7. Open the serial monitor to see the board's status:

   ```bash
   python scripts/sem_tool.py monitor
   ```

   The script finds the Teensy's COM port by itself. If you have more than one Teensy plugged in, give the port: `python scripts/sem_tool.py monitor --port COM5`. Press `Ctrl+]` to quit.

The firmware is now running. Before you connect the battery and motor, read [Operating the controller](#operating-the-controller).

Other script commands you may need:

| Command | What it does |
| --- | --- |
| `python scripts/sem_tool.py build --debug` | Build with less optimization, for stepping through code in a debugger |
| `python scripts/sem_tool.py rebuild` | Delete the build folder and build from scratch |
| `python scripts/sem_tool.py clean` | Delete the build folder |
| `python scripts/sem_tool.py erase` | Load a blank program onto the Teensy. The motor outputs stay off. USB still works, so you can flash again without pressing the button. |
| `python scripts/sem_tool.py flash --target hall_log` | Flash a bench test instead of the motor firmware (see [Bench tests](#bench-tests)) |

## Documentation

### How the system works

![Block diagram of the controller](docs/system_overview.png)

1. The rider presses the throttle. The Teensy reads it as a voltage.
2. The three hall sensors in the motor tell the Teensy where the magnets are.
3. The Teensy looks up which two motor wires to power for that magnet position. It learns this table once and saves it in flash (the "Memory" box).
4. It sends switch signals through the gate drivers to the MOSFETs. One motor wire is connected to the battery with PWM, one is connected to ground, and the third is left off.
5. The motor turns, the hall sensors change, and the Teensy moves to the next step. This repeats six times per electrical turn.
6. Over USB, a PC can show status once a second and record current data.

The current sensor box in the diagram is not on the PCB yet. See [Current measurement](#current-measurement-in-progress).

### Hardware

The board was designed by Jonathan Santiago and Samudra Gargo Bhattacharya. The full schematic and layout are in [docs/hardware/PCB_Schematics_Final.pdf][schematic-pdf].

![PCB layout, top and bottom copper](docs/images/pcb_layout.png)

#### Schematic sheets

| Sheet | What is on it |
| --- | --- |
| [Power stage](docs/images/sch_3_power_stage.png) | Battery input through fuse F1 (holder 3557-2). Bulk capacitors C4, C13 and C14. CR4 (P6KE68CA), which clamps voltage spikes above about 68 V. Six MOSFETs (IPP095N20NM6, rated 200 V): Q1 to Q3 are the high side switches for phases A, B and C, and Q4 to Q6 are the low side switches. R1 to R6 are the gate resistors. |
| [Gate driver connectors](docs/images/sch_1_gate_driver_connectors.png) | Three L6387ED gate drivers, one per phase. Each sits on a small SOIC-8 adapter board that plugs into two 4-pin headers: an input header (J5, J7, J9) and an output header (J6, J8, J10). C1, C2 and C3 are the bootstrap capacitors that let each driver switch its high side MOSFET. |
| [Voltage regulators](docs/images/sch_4_regulators.png) | B2 (SRH05S12 DC/DC converter) makes VDD, the gate driver supply, from the battery. U1 (L78L05) makes 5 V from VDD for the Teensy, hall sensors and throttle. C5 to C8 are filter capacitors. |
| [Teensy](docs/images/sch_2_teensy.png) | The Teensy 4.0 (B1) and its signal connections. See [Teensy 4.0 pin map](#teensy-40-pin-map). |
| [Hall input](docs/images/sch_5_hall_input.png) | Hall connector J2. R7 to R9 pull the hall lines up to 5 V. R10 to R12 with C9 to C11 filter out noise before the signals reach the Teensy. |
| [Throttle](docs/images/sch_6_throttle.png) | Throttle connector J3. The 47 kΩ resistor and R14 divide the throttle voltage down for the Teensy's 3.3 V input, and C12 filters it. |

#### Connectors

| Ref | Part | Pin | Signal |
| --- | --- | --- | --- |
| J4 | 2-pin screw terminal | 1 | Battery + (to fuse F1) |
| | | 2 | Battery − (GND) |
| J1 | 3-pin screw terminal | 1 | Motor phase A |
| | | 2 | Motor phase B |
| | | 3 | Motor phase C |
| J2 | TE 1586037-6 (hall sensors) | 1 | GND |
| | | 2 | 5 V supply to the hall sensors |
| | | 3 | Hall C |
| | | 4 | Hall B |
| | | 5 | Hall A |
| | | 6 | Not connected |
| J3 | TE 1586037-4 (throttle) | 1 | Not connected |
| | | 2 | 5 V supply to the throttle |
| | | 3 | Throttle signal |
| | | 4 | GND |
| J5, J7, J9 | Gate driver input, phases A, B, C | 1 | Low side control from the Teensy |
| | | 2 | High side control from the Teensy |
| | | 3 | VDD |
| | | 4 | GND |
| J6, J8, J10 | Gate driver output, phases A, B, C | 1 | Bootstrap capacitor (C1, C2, C3) |
| | | 2 | High side MOSFET gate |
| | | 3 | Phase output (motor wire) |
| | | 4 | Low side MOSFET gate |

Check the J2 and J3 pin numbers against the silkscreen and the [schematic][schematic-pdf] before you crimp a new harness.

#### Teensy 4.0 pin map

These are the pins the firmware uses. They are set in [libs/bsp/teensy40/bsp.h](libs/bsp/teensy40/bsp.h). For the Teensy's own pin card, see the [PJRC Teensy 4.0 page][teensy40].

| Teensy pin | Signal | Direction | Notes |
| --- | --- | --- | --- |
| 23 | Phase A high side (CTRL_AH) | Out | PWM, 8 kHz |
| 5 | Phase A low side (CTRL_AL) | Out | On/off. Bodge wire on the current board, see below |
| 22 | Phase B high side (CTRL_BH) | Out | PWM, 8 kHz |
| 9 | Phase B low side (CTRL_BL) | Out | On/off |
| 4 | Phase C high side (CTRL_CH) | Out | PWM, 8 kHz. Bodge wire on the current board, see below |
| 10 | Phase C low side (CTRL_CL) | Out | On/off |
| 6 | Hall A | In | |
| 7 | Hall B | In | |
| 8 | Hall C | In | |
| 15 (A1) | Throttle | Analog in | 0 to 3.3 V |
| 14 (A0), 16 (A2), 17 (A3) | Current sense | Analog in | Bench only for now |
| 13 | Orange LED on the Teensy | Out | Toggles every 500 ms while the firmware runs |
| 18, 19 | Reserved | | For a planned I2C current/power monitor |
| 0, 1 | Reserved | | For planned CAN telemetry |
| VIN | 5 V from U1 | Power | |

All Teensy 4.0 pins are 3.3 V only. Do not connect 5 V signals directly to them.

#### Known board issue: two bodge wires

On the current board, the copper traces for the phase A low side and the phase C high side signals reach the wrong Teensy pins (pins 20 and 21). The schematic is correct and shows pins 5 and 4; only the copper is wrong. Two wires soldered on the back of the board connect them to the right pins (5 and 4). The firmware drives pins 5 and 4.

If you build a new copy of this board, add the same two wires, or the motor will not run. A new board revision that fixes the traces has not been made yet.

#### Bill of materials

Part numbers that appear on the schematic:

| Ref | Part |
| --- | --- |
| B1 | Teensy 4.0 |
| B2 | SRH05S12 DC/DC converter |
| U1 | L78L05ACZTR 5 V regulator |
| Q1 to Q6 | IPP095N20NM6AKSA1 MOSFET |
| Gate drivers (3) | [STMicroelectronics L6387ED][l6387ed], on SOIC-8 adapter boards |
| CR4 | P6KE68CA TVS diode |
| F1 | 3557-2 fuse holder |
| J2 | TE 1586037-6 |
| J3 | TE 1586037-4 |
| 47K | 47 kΩ resistor |
| R1 to R12, R14, C1 to C14, fuse rating | See BOM. The full BOM with values will be added to this repository. |

### Firmware

The firmware is written in C11 and runs on FreeRTOS. It is built with CMake. The code is split into layers so that only one folder knows about the Teensy's pins:

| Folder | What it does |
| --- | --- |
| `src/main.c` | Starts the tasks, reads commands from USB, prints the status line |
| `src/tasks/motor_control/` | Reads the throttle and hall sensors and drives the MOSFETs |
| `src/tasks/current_measyrement/` | Samples the current sense inputs (the folder name is spelled `measyrement` in the code) |
| `libs/bsp/teensy40/` | Board support: pin numbers, PWM, flash storage, USB serial |
| `libs/hal/adc/` | Driver for the Teensy's analog-to-digital converters |
| `libs/middleware/rtos/` | FreeRTOS setup and the error handler |
| `libs/middleware/freertos/` | The FreeRTOS kernel, version 11.2.0, unchanged |

#### Tasks

| Task | Priority (higher runs first) | Runs every | Job |
| --- | --- | --- | --- |
| `motor` | 4 | 1 ms | Read the throttle, update the PWM duty, check for stalls |
| `current_meas` | 3 | 1 ms | Sample the current inputs, or run a capture or stream when asked |
| `print` | 2 | 10 ms (status once per second) | Answer USB commands and print the status line |
| `led` | 1 | 500 ms | Blink the LED so you can see the firmware is alive |

The motor steps do not wait for the `motor` task. Each change on a hall sensor triggers an interrupt, which switches to the next step at once. Printing over USB can block a task for up to 120 ms, so a task-only design could miss steps.

#### How the motor is driven

1. The throttle is read as a number from 0 to 1023. Below 150 (about 0.48 V at the Teensy pin) the throttle counts as 0. At 710 (about 2.29 V) and above it counts as full. In between it maps to a duty from 0 to 255.
2. The three hall sensors are read four times and a majority vote picks each value. This rejects short noise spikes.
3. The hall value (1 to 6) is looked up in the saved table to get the motor step (0 to 5).
4. Each step turns on one high side MOSFET with PWM at the throttle's duty and one low side MOSFET fully on:

   | Step | Low side on | High side PWM |
   | --- | --- | --- |
   | 0 | A | B |
   | 1 | A | C |
   | 2 | B | C |
   | 3 | B | A |
   | 4 | C | A |
   | 5 | C | B |

5. When the outputs change, the firmware turns off the old switches before it turns on the new ones, so the high and low side of one phase are never on together.

A duty of 0 turns all six MOSFETs off.

#### Safety behavior

- **No start with throttle held.** After power-up, the outputs stay off until the throttle has been seen at 0 once. The same rule applies after a stall and after a hall re-setup.
- **Stall protection.** If the throttle is above 0 but no hall sensor changes for 500 ms, the motor is stuck or a hall wire is loose. The firmware turns all outputs off and keeps them off until you release the throttle to 0. The status line shows `STALLED` and the stall count goes up by one.
- **Throttle read error.** If the throttle input cannot be read, the firmware treats it as 0 and the motor stops.
- **Bad hall table.** If the hall setup gives a table that cannot be right (a sensor stuck high or low, or the wheel moved during setup), the firmware does not save it and the motor stays off.

#### Hall sensor setup

Every motor's hall sensors line up a little differently with its coils, so the firmware learns the hall table instead of using a fixed one. It does this once and saves it in the Teensy's flash memory.

- **First boot with no saved table:** the firmware waits until the throttle is at 0 and the wheel has been still for 500 ms. Then it moves the motor slowly through all six steps (about 2.4 seconds at a duty of 20 out of 255) and records the hall value at each one. If the table passes its checks, it is saved.
- **Every boot after that:** the saved table is loaded and the motor is ready as soon as the throttle has been at 0 once.
- **After changing the motor or rewiring the phase or hall wires:** send `h` over USB to run the setup again (see [Serial commands](#serial-commands)).

The wheel moves during setup. Keep hands clear and lift the driven wheel off the ground.

#### Settings you may need to change

All motor settings are in [src/tasks/motor_control/motor_control.h](src/tasks/motor_control/motor_control.h):

| Setting | Value | What it does |
| --- | --- | --- |
| `MOTOR_PWM_FREQ_HZ` | 8000 | PWM frequency of the high side switches |
| `MOTOR_POLE_PAIRS` | 23 | Pole pairs of the motor, measured with the [hall sensor log](#hall-sensor-log) |
| `MOTOR_THROTTLE_LOW` | 150 | Throttle reading (0 to 1023) that counts as 0 |
| `MOTOR_THROTTLE_HIGH` | 710 | Throttle reading that counts as full |
| `MOTOR_IDENTIFY_DUTY` | 20 | Duty (out of 255) used during hall setup |
| `MOTOR_STALL_TIMEOUT_MS` | 500 | Time with throttle on and no hall change before the stall trip |
| `MOTOR_HALL_NVM_MAGIC` | `0x4C414831` | Change this number to force every board to redo hall setup after a firmware update |

The CPU speed is set in [CMakeLists.txt](CMakeLists.txt) as `TEENSY_F_CPU` (600 MHz). The firmware version is in [version.txt](version.txt).

### Operating the controller

#### Before you power up

- The battery is 48 V and can deliver enough current to burn wires and boards. Always use the fuse in F1.
- Connect the battery last and disconnect it first.
- Check the battery polarity at J4 before connecting. The board has no reverse polarity protection.
- Lift the driven wheel off the ground for the first power-up and for any hall setup.
- Keep the throttle at 0 while connecting.

#### First power-up on a new motor

1. Flash the firmware (see [Installation](#installation)).
2. With the battery disconnected, connect the motor phase wires to J1, the hall connector to J2 and the throttle to J3.
3. Lift the driven wheel off the ground.
4. Connect USB and start the monitor: `python scripts/sem_tool.py monitor`.
   On a board with no saved hall table, the monitor shows `hall identification failed - motor stays OFF ('h' to retry)` soon after the Teensy boots. This is expected: the firmware tried the hall setup while only USB power was connected, so the motor could not move.
5. Connect the battery at J4.
6. With the throttle at 0 and the wheel still, type `h` in the monitor. The wheel turns a little for about 2.4 seconds. The monitor then shows `hall table identified and saved to flash`.
7. If it shows `hall identification failed` again, check the hall wiring at J2 and send `h` to try again. If it shows `hall identify rejected: motor not stopped`, release the throttle, wait for the wheel to stop and send `h` again.
8. Press the throttle slowly. The wheel should turn smoothly. If it runs rough or vibrates, release the throttle, disconnect the battery and check the phase and hall wiring.
9. If the wheel turns the wrong way, disconnect the battery, swap any two of the three motor phase wires at J1, reconnect the battery and send `h` to learn the new table.

#### Reading the status line

Once a second, the monitor prints one line for each current input and one line for the motor. The motor line has these fields:

| Field | Meaning |
| --- | --- |
| `thr` | Throttle duty, 0 to 255 |
| `adc` | Raw throttle reading, 0 to 1023 |
| `hall` | Hall value, 1 to 6. A 0 or 7 means a hall sensor is unplugged or shorted. |
| `state` | Motor step, 0 to 5. 255 means all outputs are off. |
| `edges` | Number of hall changes since power-up. It should go up while the wheel turns. |
| `stalls` | Number of stall trips since power-up |
| `table` | Where the hall table came from: `flash`, `identified` (this boot) or `NONE` (motor stays off) |

At the end of the line, `(release throttle to arm)` means the throttle must go to 0 before the motor will run. `STALLED - outputs off` means a stall trip happened. Release the throttle to clear it.

#### Serial commands

Type a single letter in the monitor. You do not need to press Enter.

| Key | What it does |
| --- | --- |
| `h` | Run the hall setup again and save the new table. Only accepted when the throttle is at 0 and the wheel is still. The wheel will move. |
| `c` | Record 3 seconds of current input A0 at 80,000 samples per second. Use `python scripts/sem_tool.py capture` instead; it sends this command and saves the data to a CSV file in `captures/`. |
| `s` | Start a live binary stream of all three current inputs. Used by `scripts/live_current_plot.m` and `python scripts/sem_tool.py stream`. |
| `x` | Stop the stream |

### Current measurement (in progress)

The firmware can already measure motor current on three analog inputs: A0 (pin 14), A2 (pin 16) and A3 (pin 17). The current sense parts (a shunt resistor and amplifier) are not on the PCB yet. For now they are wired by hand on the test bench:

![Bench setup with hand-wired current sensing](docs/images/bench_setup.jpg)

Each input expects 0 to 3.3 V, with 1.65 V meaning zero current. The firmware converts the voltage to current with this formula (the status line shows the result in milliamps):

```text
current (A) = (V_pin - 1.65 V) / (amplifier gain x shunt resistance)
```

For example, with the A0 settings (gain 50, shunt 1 mΩ), a pin voltage of 1.75 V gives (1.75 - 1.65) / (50 x 0.001) = 2 A.

The gains (50, 20 and 100 for A0, A2 and A3) and the 1 mΩ shunt value are bench settings. Change them in [src/tasks/current_measyrement/current_measurement.c](src/tasks/current_measyrement/current_measurement.c) to match your parts. If you change them, also change these in [scripts/sem_tool.py](scripts/sem_tool.py), or the CSV files will show the wrong current: `CAPTURE_SHUNT_OHMS` (shunt), `CAPTURE_AMP_GAIN` (A0 gain, used by both capture and stream) and the A2 and A3 entries of `STREAM_AMP_GAINS`.

Ways to record current:

| Tool | Command | Result |
| --- | --- | --- |
| Capture | `python scripts/sem_tool.py capture` | 3 seconds of A0 at 80 kHz, saved to `captures/*.csv` |
| Stream test | `python scripts/sem_tool.py stream --seconds 10` | All three inputs at 4 kHz (each value is the average of 10 samples taken at 40 kHz) |
| Live plot | Open `scripts/live_current_plot.m` in MATLAB and press Run | Oscilloscope-style live plot of all three inputs, saved when you press Stop |

### Bench tests

These are small standalone programs for checking the hardware without running the full motor firmware. They do not use FreeRTOS. Flashing one replaces the motor firmware, so flash `sem_motor_controller` again when you are done (`python scripts/sem_tool.py flash`).

#### Hall sensor log

This test is on the [`test` branch](https://github.com/PNW-Eco-Marathon/motor-controller-fw/tree/test/test/hall_log) until that branch is merged into `main`.

Logs every hall sensor change over USB. All six MOSFETs stay off the whole time, so the motor is never driven. Use it to check the hall wiring and to count the motor's pole pairs.

1. Flash it:

   ```bash
   python scripts/sem_tool.py flash --target hall_log
   ```

2. Put a mark on the wheel or shaft.
3. Start the capture and turn the wheel by hand exactly one full turn in one direction, then press Enter:

   ```bash
   python scripts/hall_plot.py --revs 1
   ```

4. The script plots the hall values and prints the number of hall steps and electrical cycles it counted. Pole pairs = hall steps / (6 x turns). For this motor, one turn gives 138 steps, and 138 / 6 = 23 pole pairs.

With working hall sensors, the values follow the order 1, 3, 2, 6, 4, 5 (or the reverse), and 0 and 7 never appear.

#### Sine wave test

Makes three sine-shaped PWM signals, 120° apart, on the three high side pins (23, 22 and 4) so you can look at them on an oscilloscope. Leave the motor and the battery disconnected and probe the Teensy pins. The low side pins stay off unless you press the `l` key, which only works in the default DPWM mode.

```bash
python scripts/sem_tool.py flash --target sine_test
python scripts/sem_tool.py monitor
```

The PWM runs at 40 kHz, so put a simple RC filter on each probe (for example 1 kΩ and 100 nF) to see the sine shape. Pin 2 goes high at the start of each cycle and can be used as the scope trigger. The full key list and the safety rules are in the comment at the top of [test/sine_lut/sine_test.c](test/sine_lut/sine_test.c). The method is explained in [docs/SINUSOID_DRIVE.pdf][sinusoid-pdf].

### Using VS Code

1. Open `SEM_motor_controller.code-workspace` in VS Code.
2. Copy the project's VS Code settings into place:

   ```bash
   python scripts/sem_tool.py setup-vscode
   ```

3. Open the command palette (`Ctrl+Shift+P`), choose **Tasks: Run Task**, and pick one of: Build, Build (Debug -Og), Rebuild, Flash, Erase, Monitor, Flash + Monitor, Capture current to CSV, Flash Sine Test, Flash Sine Test + Monitor, or Tool info. `Ctrl+Shift+B` runs Build.

### Where it is used

The controller runs in Pantheta Leo. This photo shows the board installed and wired in the car:

![The controller installed in the car](docs/images/installed_in_car.jpg)

### Repository layout

```text
motor-controller-fw/
├── src/                     Application: main.c and the motor and current tasks
├── libs/
│   ├── bsp/teensy40/        Pin map and board functions
│   ├── hal/adc/             Analog input driver
│   └── middleware/          FreeRTOS kernel and setup
├── test/
│   ├── hall_log/            Bench test: hall sensor logger
│   └── sine_lut/            Bench test: sine wave PWM
├── scripts/                 sem_tool.py (build, flash, monitor), hall_plot.py, live_current_plot.m
├── tools/                   teensy_loader_cli for Windows, source of the blank program used by erase
├── docs/                    PDFs, schematic, images
├── cmake/                   Teensy core and firmware build rules
├── vscode/                  VS Code tasks and settings (copied by setup-vscode)
├── CMakeLists.txt
├── toolchain.cmake
├── requirements.txt
└── version.txt
```

### More documents

| File | Contents |
| --- | --- |
| [docs/hardware/PCB_Schematics_Final.pdf][schematic-pdf] | Schematic sheets and PCB layout |
| [docs/SEM_firmware_equations_and_architecture.pdf][equations-pdf] | The equations and structure behind the firmware |
| [docs/SINUSOID_DRIVE.pdf][sinusoid-pdf] | Notes on the sine wave drive (on the `test` branch until it is merged) |
| [docs/system_overview.pdf][overview-pdf] | The block diagram shown above |

## Contribution

Bug reports and questions are welcome in the [issue tracker][issues]. To change the code:

1. Fork the repository and create a branch from `main`.
2. Format any C file you changed with the project's `.clang-format` settings: `clang-format -i src/main.c` (use your file's path).
3. Build with no new compiler warnings.
4. If you changed anything that touches the motor outputs, test it on the bench with the wheel off the ground before running it on the car.
5. Open a pull request that says what you changed and how you tested it.

## Acknowledgement

- **Hardware design:** Jonathan Santiago and Samudra Gargo Bhattacharya
- **Original motor control sketch (`SEM_edited.ino`):** Dylan Avery and Samudra Gargo Bhattacharya, based on [EasyController2][easycontroller2] by Duke Electric Vehicles ([project write-up][easycontroller2-blog])
- **FreeRTOS firmware, tools and bench tests:** Samudra Gargo Bhattacharya and Athanos Vasilogu
- **Third-party code in this repository:**
  - [FreeRTOS][freertos] kernel V11.2.0, MIT license, in `libs/middleware/freertos/`
  - [Teensy core library][teensy-cores] by PJRC, downloaded at build time, under its own license
  - [teensy_loader_cli][teensy-loader-cli] by PJRC, GPL-3.0 license, in `tools/teensy_loader_cli/`. It is a separate program that this project runs, and it keeps its own license.

## License

This project is released under the MIT license. See [LICENSE][license]. The third-party code listed above keeps its own license.

## Citation

If you use this work in a report or paper, you can cite it as:

```bibtex
@misc{pantheta_leo_motor_controller_2026,
  author       = {{Pantheta Leo Team, Purdue University Northwest}},
  title        = {Pantheta Leo Motor Controller: Hardware and Firmware},
  year         = {2026},
  howpublished = {\url{https://github.com/PNW-Eco-Marathon/motor-controller-fw}}
}
```

## Contact

Samudra Gargo Bhattacharya, GitHub: [Samudra-Gargo](https://github.com/Samudra-Gargo), email: samudra6289@gmail.com
