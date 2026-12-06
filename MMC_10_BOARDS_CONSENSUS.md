# Ten-board single-phase MMC — Neighbour-Consensus PS-PWM

## 1. Project overview

Zaid's neighbour-Consensus capacitor-voltage balancing with phase-shifted
carriers (PS-PWM), implemented on ten OwnTech TWIST boards, one per submodule
(SM), arranged as five modules in the upper arm and five in the lower arm.

The outer loop is open. SM1 generates a fixed 50 Hz sinusoidal reference and
broadcasts it over RS485. There is no P/Q, current or energy controller.
Neighbour-Consensus balancing is enabled on every module. Each module
calculates its own duty cycle from the shared reference, its capacitor voltage,
the capacitor voltages of its two ring neighbours and its local arm current.
SM1 is the communication and hardware SYNC master; no additional central
controller is required.

Validation status:

| Item | State |
|---|---|
| Control law and protocol | Host tests: 83 491 checks, 0 failures |
| Firmware build | These sources were built with the PlatformIO / Zephyr toolchain on 2026-12-06 (images of SM1 and SM2 without the power stage, branch `bench-10-boards`) |
| Two boards, USB power, no gate-start code (2026-12-06) | Images loaded with `bench_flash.py`; identity, reference settings (M = 0.9, duty limit 0.95, start window 2.5–12.5 V) and the `MEAN-20ms` line confirmed on SM1 and SM2; RS485 and SYNC in both directions with zero errors; control step 30.6 µs on the master and about 16 µs on the follower, of 400 µs; start without arming refused |
| This configuration (ten boards, gates driven, Consensus balancing) | Not yet run on hardware: gate drive, ten-node bus, start under power, current polarity and calibration are first exercised on the ten-board bench |

## 2. System parameters

| Parameter | Value |
|---|---|
| Converter | Single-phase MMC |
| Submodules | 10 (5 per arm) |
| Board | OwnTech TWIST V1.4.2 with SPIN |
| Nominal DC link | 48 V |
| Auxiliary supply | 6 V per board, feeder disconnected |
| Total capacitance per SM | 1868.4 µF on VHIGH / GND |
| Nominal capacitor voltage | 9.6 V (Vdc / 5 at 48 V) |
| Load | 15 Ω |
| Fundamental frequency | 50 Hz |
| Switching frequency | 200 kHz per module |
| Control period | 400 µs (2.5 kHz) |
| Modulation index | 0.9 |
| Maximum PWM duty | 0.95 |
| Dead time | Approximately 200 ns (configured target) |
| Consensus deadband | 0.1 V |
| Power leg | LEG2, VLOW2 / GND |
| Capacitor voltage channel | V_HIGH |
| Arm current channel | I2_LOW, with sign conversion |
| Communication | RS485 and hardware SYNC |
| Start voltage window | 2.5–12.5 V per capacitor |
| Running overvoltage limit | 15 V |
| Running undervoltage limit | 2 V |
| Current limit (firmware protection) | 8 A |

## 3. Hardware architecture

- Ten TWIST V1.4.2 boards with SPIN; the firmware is specific to this revision.
- SM1–SM5 form the upper arm; SM6–SM10 form the lower arm. Maintain the module numbering along the stack.
- Use LEG2 for the series power connection: VLOW2 towards DC+ and GND towards DC−. VLOW1 stays open. LEG1 is the HRTIM phase reference; LEG2 supports the required phase shifts.
- The ten boards share an RJ45 daisy chain. SM1 is the RS485 and SYNC master.
- Retain the protection diodes, DC bus capacitors, arm inductors, extra capacitor bank and 15 Ω load of the original power circuit.
- Supply each board from its 6 V auxiliary supply, with the feeder disconnected.
- Use USB to program individual boards and connect the PC to SM1 for the system console.
- If a hardware filter is fitted to I1_LOW, it does not apply to I2_LOW. The LEG2 current measurement must be suitable for the balancing algorithm.

This description is not a complete electrical wiring schematic. Use the approved power-circuit design and laboratory safety procedures. Deployment and energization require the responsible laboratory team's authorization.

## 4. Local control and synchronization

The balancing algorithm uses the two logical neighbour rings:

```text
Upper arm: SM1 — SM2 — SM3 — SM4 — SM5 — SM1
Lower arm: SM6 — SM7 — SM8 — SM9 — SM10 — SM6
```

The rings describe logical neighbour relationships over the shared RS485 bus,
not separate physical ring wiring. Each module applies its local balancing
correction to the common arm modulation reference, using its measured current
and capacitor-voltage deviation relative to its two neighbours. The 0.1 V
deadband is local to the balancing law.

SM1 issues a hardware SYNC pulse every 400 µs. The PS-PWM carrier phases are:

| Upper arm | Phase | Lower arm | Phase |
|---|---:|---|---:|
| SM1 | 0° | SM6 | 36° |
| SM2 | 72° | SM7 | 108° |
| SM3 | 144° | SM8 | 180° |
| SM4 | 216° | SM9 | 252° |
| SM5 | 288° | SM10 | 324° |

The configured carrier frequency is 200 kHz, corresponding to a 5 µs carrier
period and a nominal interleaved switching-ripple frequency of 1 MHz per arm.
The PWM duty limit is 95% to accommodate the bootstrap supply.

## 5. Software prerequisites

- PlatformIO Core 6.x with `ststm32@19.0.0`.
- PlatformIO Python: `%USERPROFILE%\.platformio\penv\Scripts\python.exe` on Windows or `~/.platformio/penv/bin/python` on Linux.
- `mcumgr`, available in the OwnTech core under `owntech/third_party/` (not bundled with the package).
- Serial terminal configured at 115200 baud.

## 6. Board registration

Connect one board at a time. Register its UID with its assigned module number.
For example, for SM3:

```sh
python scripts/bench_register.py uid --module 3
python scripts/bench_register.py list
```

The registry is stored in `include/boards.hpp`. SM1 and SM2 are already
assigned to Zaid's boards (`…0032002C`, `…0032003B`). Use `--replace` when
assigning a different board to an existing module. Repeat registration for
all ten modules. Each firmware image is bound to the corresponding board UID;
an incorrect identity prevents operation and reports `identity=MISMATCH`.

## 7. Sensor calibration

The power stage remains locked until the individual board's measured
calibration coefficients have been entered. The conversion is linear:
`value = gain × raw + offset`.

| Channel | Meaning | Convention |
|---|---|---|
| `V_HIGH` | Capacitor voltage | Volts |
| `I2_LOW` | LEG2 current | Positive when leaving VLOW2 (OwnTech buck convention) |

The firmware uses `i_arm = -I2_LOW`, positive when the arm current charges the
capacitor. Correct current polarity is essential for stable balancing.
Use board-specific LEG2 coefficients; I1_LOW coefficients must not be reused.

Example registration for SM3:

```sh
python scripts/bench_register.py calibration --module 3 --v-high <gain> <offset> --i2-low <gain> <offset> --method "<calibration method>" --operator "<name>"
```

Calibration entries are recorded in `bench/board_log.md`.

## 8. Firmware configuration and deployment

Use only the Consensus-enabled operating configuration for all ten boards:
`bench_consensus_sm1` through `bench_consensus_sm10`.
The existing command-line argument `--stage consensus` is retained to match
the original build and deployment tools. No alternative operating configuration
is described in this guide.

Compile the Consensus firmware:

```sh
python scripts/bench_build.py --stage consensus
```

The existing flashing tool accepts the following command format for the
registered module (example: SM1). Keep the DC link disconnected during
programming and obtain the required approval before flashing.

```sh
python scripts/bench_flash.py --module 1 --stage consensus --mcumgr <path> --execute --approval-ref "<name, date>"
```

Repeat with the corresponding module number for SM2–SM10. The default MCUboot
image is temporary: after a restart, the previous firmware returns. Keep the
6 V auxiliary supply on when moving the USB cable between boards. The tool
also exposes `--permanent` for persistent deployment; use only with explicit
laboratory authorization and an established recovery procedure. Retain all
existing UID, calibration, approval and power-stage interlocks.

## 9. Operational conditions and protection

The nominal capacitor voltage during operation is Vdc / 5. With the gates
blocked, diode precharge at a 48 V DC link gives a theoretical 4.8 V per
capacitor before diode drops, assuming equal voltage sharing. Every capacitor
must be within the 2.5–12.5 V start window before the firmware permits arming.

The original design identifies a potential resonant startup overvoltage at
48 V. Its calculated reduced-voltage startup recommendation is 36 V with a
2–3 A supply current limit; these are design estimates, not guaranteed safe
operating conditions. Do not energize an unapproved or uncommissioned setup.
The bootstrap duty limit, sensor calibration and current polarity requirements
remain applicable.

All ten boards must run the same Consensus-enabled configuration (`balance=1`).
The normal power-stage commands are protected by the firmware's arm-then-start
interlock. Do not bypass these protections.

| Console command | Function |
|---|---|
| `s` | System status, communication state, faults and measurements |
| `u` | Firmware configuration, balancing state and power-stage status |
| `t` | Control and communication timing |
| `r` | Carrier configuration |
| `a` | Arm, subject to all startup conditions |
| `p` | Start after successful arming |
| `i` | Stop |
| `c` | Clear a latched fault after its cause is removed |

A stop from SM1 stops all modules. A stop from a follower stops that module
and propagates through its fault flag. Overvoltage, undervoltage, overcurrent,
a lost frame, lost SYNC or a control overrun blocks the gates.

| Fault flag (hexadecimal) | Meaning |
|---|---|
| 01 | Sensor |
| 02 | Limit |
| 04 | Watchdog |
| 08 | Local stop |
| 20 | SYNC lost |

Do not restart until the cause of the fault has been resolved. DC supply OFF
remains the physical shutdown option. Follow the laboratory's isolation and
capacitor-discharge procedure before handling the power circuit.

## 10. Firmware files and configuration

| File or directory | Purpose |
|---|---|
| `platformio.ini` | Board-specific Consensus build environments and `[bench]` settings |
| `lib/mmc_core/` | Core control algorithm and communication protocol |
| `lib/mmc_core/include/mmc/params.hpp` | Start voltage window, modulation amplitude and control parameters |
| `include/boards.hpp` | Module UID and calibration registry |
| `lib/mmc_core/include/mmc/consensus.hpp` | Local neighbour-Consensus control law |
| `src/pspwm.cpp` | Phase-shifted PWM and duty limitation |
| `src/control.cpp`, `control.hpp` | Local control and measurement processing |
| `src/main.cpp` | Application and console interface |
| `scripts/bench_register.py` | Board registration and calibration |
| `scripts/bench_build.py` | Firmware compilation |
| `scripts/bench_flash.py` | Firmware deployment |
| `bench/board_log.md` | Board calibration records |

Retain `MMC_MODULATION_PERMILLE=900` for the bench and
`MMC_DUTY_MAX_PERMILLE=950` for the PWM output. The lower start-voltage limit
is 2.5 V. The control law, communication protocol, RS485 and HRTIM drivers,
and all firmware interlocks remain part of the project.
