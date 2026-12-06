# Validation report - Consensus_PS_PWM_TWIST_V4

Date: 2026-12-06. Each result states its kind:

- **THEORY** - calculated, or a compile-time constant
- **MATLAB** - produced by MATLAB R2024a from the original, unmodified function
- **HOST** - C++ compiled and run on the PC (g++ 13.3.0), no board involved
- **BUILD** - compilation and static inspection of the firmware binaries
- **HARDWARE** - measured on the two physical boards

Scope of the HARDWARE results: **two boards, USB power only, one RJ45 cable,
nothing on the power terminals, every PWM output disabled.** They validate
the communication, the synchronisation, the timing of two nodes and the
on-target computation. They do **not** validate a ten-node bus, the power
stage, or capacitor balancing (section 8).

The step-by-step history of the session, including the failures that led to
the corrections, is in `documentation/VALIDATION_REPORT_V3_history.md`.

## 1. Summary

| Test | Kind | Result |
|---|---|---|
| Control law against the original MATLAB function, 48 917 vectors | MATLAB + HOST | max difference 1.78e-7, no deadband-branch mismatch |
| Control law computed on the boards (ARM build), 12 vectors | MATLAB + HARDWARE | max difference 8.8e-8; SM1 and SM2 bit-identical |
| Core logic (law, topology, protocol, token, ten-board and two-board scenarios) | HOST | 83 478 checks, 0 failures |
| Nine firmware images | BUILD | all build; all static checks pass; no gate-start code in any image |
| V4 build identical to the images tested | BUILD | embedded digests identical for all nine environments |
| Board identity (UID check at start-up) | HARDWARE | `identity=ok` on both boards |
| RS485 both directions at 10.625 Mbaud | HARDWARE | 314 875 consecutive rounds, 0 CRC / framing / UART errors |
| Hardware SYNC (SM1 PB1 to SM2 PB2) | HARDWARE | 2 500 ticks/s, 0 tick losses in steady state (after correction, section 5) |
| PS-PWM configuration read back from the HRTIM registers | HARDWARE | 200 kHz, 400 us, phase 0 / 72 deg, dead time 200 ns, up-down carrier |
| All PWM outputs disabled, idle and in DryRun | HARDWARE | `OENR=0`, `gate=0` in every capture |
| Control-step time and round latency | HARDWARE | step 37.7 us max (SM1), 27.0 us (SM2); round complete 77.8 us after the tick |
| Discovery, protected arm + start, DryRun (`diag2`, `diag2i`) | HARDWARE | pass; each duty equals the law applied to the printed inputs |
| Loss of SM1 (bus + SYNC) while running | HARDWARE | SM2 stops and latches `0x20`; SM1 refuses a start until cleared |
| Loss of SM2 while running | HARDWARE | SM1 leaves DryRun, rediscovers, does not restart by itself |
| Restart of SM1 accepted by SM2 | HARDWARE | immediate (after correction, section 5) |

## 2. Control law against MATLAB (MATLAB + HOST)

The function `hb_sm_local_ctrl_neighbor` was extracted from the Simulink
model (ten byte-identical copies) and run unmodified on 48 917 input vectors;
the same vectors were fed to `mmc::local_consensus_duty`.

| Check | Result |
|---|---|
| Specification example, i = +1 A | MATLAB 0.5761594, C++ 0.5761594 |
| Specification example, i = 0 A | MATLAB 0.5000000, C++ 0.5000000 |
| Specification example, i = -1 A | MATLAB 0.4238406, C++ 0.4238406 |
| 48 917 vectors | max abs(C++ float - MATLAB double) = **1.78e-7** |
| Different deadband branch than MATLAB | **0** |

Files: `MATLAB_reference/generate_vectors.m`,
`validation_results/matlab_vectors.csv`, `validation_results/host_tests.log`.

### On the boards (MATLAB + HARDWARE)

Console key `v` evaluates the same function, in the image that runs on the
board, on twelve fixed inputs. `MATLAB_reference/on_target_vectors.m` gives
the reference. Table: `validation_results/on_target_selftest.md`.

- maximum difference **8.8e-8** (one unit in the last place of a float near
  0.5 is 6e-8);
- the three specification examples: 0.576159418, 0.500000000, 0.423840582;
- SM1 and SM2 print identical bit patterns.

In DryRun the `CALC` line prints the duty with its inputs. Checked by hand
against the law (printed values are rounded to 1 mV / 1 mA):

| Board, image | m_arm | vc_self | vc_prev | vc_next | i_arm | printed duty | law |
|---|---|---|---|---|---|---|---|
| SM1, diag2 | 0.999 | 0.391 | 9.573 (SM5 virtual) | 0.313 (SM2 RS485) | -1.648 (ADC) | 0.154 | 0.1536 |
| SM1, diag2i | 0.684 | 0.391 | 9.455 (virtual) | 0.313 (RS485) | -0.737 (virtual) | 0.120 | 0.1203 |
| SM2, diag2i | 0.376 | 0.274 | 0.391 (SM1 RS485) | 9.690 (SM3 virtual) | +0.496 (virtual) | 0.814 | 0.8135 |
| SM2, diag2i | 0.797 | 0.274 | 0.391 (RS485) | 9.338 (virtual) | -1.187 (virtual) | 0.035 | 0.0353 |

The voltages and the ADC current here are uncalibrated readings of
unpowered sensors (a current of -1.6 A is an offset, not a current). They
show that the data path and the arithmetic are right, nothing about the
power circuit.

## 3. Host tests (HOST): 83 478 checks, 0 failures

`tests/host_tests.cpp`, run by `scripts/run_host_tests.ps1`; the code under
test is the `lib/mmc_core` compiled into the firmware. Areas: current sign,
deadband (strict `<`, float boundary), saturation, precision, invalid inputs,
ring topology and carrier phases, frame encode/decode and CRC (all single-bit
errors and two-byte bursts rejected), token order, ten simulated boards
(discovery, protected start, missing/corrupt/stale frame, fault, stop, SYNC
interruption, recovery), power interlocks, two boards + eight virtual
modules, two-node communication test, and (new in V4) acceptance of a
restarted SM1. These tests contain no timing and no electrical model.

## 4. Firmware builds (BUILD)

PlatformIO Core 6.2.0, `ststm32@19.0.0`, Zephyr 4.0.0, GCC ARM 12.3.1.

| Environment | Module | Role | Flash B | RAM B | Embedded image digest | SHA-256 of `firmware.mcuboot.bin` |
|---|---|---|---|---|---|---|
| `diag2_master` | SM1 | Master | 106683 | 45150 | `00f4a3faf1a62f155fbd1a65d74e08146fb936174ea5878a497bfcf9318e6742` | `338a5897f083c5edd4c021e3ce8003b8e2d74d939e7e57fc67b39f829e8d94b2` |
| `diag2_follower` | SM2 | Follower | 106139 | 45161 | `bcf3df8614c01e8b6b314946fe81af9d53e1ffad955df52916daf0ef44ba4352` | `2da0d1416d279be15d7c210efac80e2e1cc3501b7eec2779e6db9d3e589ffc0d` |
| `diag2i_master` | SM1 | Master | 106687 | 45150 | `d1d12dfc2fb24e761cf0c5f6c60590ec17a8554097de60719e1a56e0e82aaf76` | `086688a32030caf1eab2bce40627950a0a4a1168229015e06dcd0b507ec6db63` |
| `diag2i_follower` | SM2 | Follower | 106139 | 45161 | `4499493573b852e1f9855521e706c9ba06ae6ec0bdb8f8235dee9db90c9945b1` | `cb568c0eb316f2335053daf50c2aa5c3ee357209d0f7a17384fb5c74e3ee3fef` |
| `comm2_master` | SM1 | Master | 106707 | 45150 | `29a121dc32175ba303f8b8ab06020a0107e74422cd73d2984f3f4b94c4d9df6c` | `43bbd77a4d2d52d42e730a4bfc8d9b539ecefc236c920d871fd780c946fd6b0a` |
| `comm2_follower` | SM2 | Follower | 106171 | 45161 | `aea04a95bca971f3e7ad93dd9ebca1d4daa2d5ba72ff9baa0ca181c2bad563b0` | `ce24e5d1df0bc79b46fd4bcc414f5fce9eca1e0b80c1f2d8a400a276c80cf387` |
| `full_sm1` | SM1 | Master | 106655 | 45150 | `6f71ed20b8001c47a3e3b7252f95e684a806346b5f4c4115b55056975591ed11` | `4474bb24b924c15d8d6c033fa780ebadaa16b44a9cfbf65ca9de07e6e8d9a9e1` |
| `full_sm2` | SM2 | Follower | 106123 | 45161 | `a974c0aa00d579149647fdfe32c51581339c369d674fa88ce1184458bd4afd6d` | `1dad596b296a85343688cc144e02824c0111ec9b0e0bb0b4b2460c7f5395ac6a` |
| `full_sm1_power_stage` | SM1 | Master | 106655 | 45150 | `57c93f19f2c0b75f83c553f782ebfeb8bfcd98ba52bb4dd4b96c11fcb0ca4ab7` | `900bb1aa0b7b30cea24589eb92292f4ac700efe6714a8a791f755fe2fbcad182` |

Slot size 227 328 bytes; RAM 131 072 bytes. Binaries:
`build_logs/<environment>/`.

Static checks, all passed on every image (`scripts/build.ps1`): MCUboot
signature valid; auto-confirmation absent; shield TWIST V1.4.2; exactly one of
`initMaster` / `initSlave` linked; **`PowerAPI::start` not linked** (no image
can enable a gate driver, including `full_sm1_power_stage`, which is built
locked because no board has a calibration); `tanhf`, watchdog, fault trip and
seven `PowerAPI::stop` call sites present; sources unchanged by the build.

Reproducibility: the images loaded on the boards for sections 5 to 7 were
built in the working tree before it was copied to V4. Rebuilding in V4, in a
different build directory, gave the same embedded digest for all nine
environments. The four `diag2*` images and the two `comm2` images listed
above are therefore exactly the ones tested.

The `full_*` images (ten-board deployment) were built and statically checked
only. They were **not run**: they expect ten boards.

## 5. Problems found on the boards and corrected

| # | Symptom (HARDWARE) | Cause | Correction | Result (HARDWARE) |
|---|---|---|---|---|
| 1 | SM2 received about 13 SYNC ticks per second instead of 2 500; RS485 worked | The OwnTech driver connects the SYNC pin (PB1) to the HRTIM for the duration of `k_busy_wait(1)` (measured: 1.7 us) at the start of the interrupt. The HRTIM pulse is emitted at the timer roll-over that raised the interrupt, i.e. before the window opens; the next one is 5 us later | Local patch in the vendored `hrtim.c`: the pin stays connected until the next master-timer roll-over, and is not connected while a pulse may be in progress. Selectable at run time (key `w` on SM1) | Same boards, same cable, same supply: upstream window 13 ticks/s; patched window 2 500 ticks/s, 0 losses |
| 2 | With a first version of patch 1, about 2 extra ticks per second on SM2 | Pin connected in the middle of a pulse: a truncated pulse, then the full one 5 us later | The "not while a pulse may be in progress" part of patch 1 | 0 extra ticks in 314 875 periods |
| 3 | A running V3 image could not be replaced over USB | `prj.conf` lacked the upstream options `CONFIG_RETAINED_MEM`, `CONFIG_RETENTION`, `CONFIG_RETENTION_BOOT_MODE` | Options restored | Bootloader entry by 1200-baud transition works from every V4 image |
| 4 | After a restart of SM1, SM2 rejected its frames for 4.4 s (up to 13 s possible) | SM2 rejected sequence numbers lower than the last one seen | SM2 forgets the old sequence number after 10 ms without an accepted SM1 frame (`FollowerBus::forget_master`, host test added) | SM2 answers the restarted SM1 at once |

Auxiliary supply: with USB power alone, RS485 and SYNC both work on these two
boards once correction 1 is in place. The 6 V auxiliary supply was not
needed and was never connected.

## 6. Communication and timing (HARDWARE)

Images `comm2_master` / `comm2_follower` (final), 120 s:

| Quantity | SM1 | SM2 |
|---|---|---|
| Control ticks in the interval | 314 875 | 309 122 |
| Frames received / transmitted in the interval | 314 875 / 314 875 | 309 122 / 309 122 |
| CRC, framing, UART, id, token errors | 0 | 0 |
| Incomplete rounds in the interval | 0 | 0 |
| Tick losses in the interval | 0 | 0 |

(The two intervals differ because the two consoles are read one after the
other.) Earlier 60 s runs of intermediate builds gave the same picture
(165 558 and 161 854 rounds, no error).

Timing, DWT cycle counter, maxima over the runs:

| Quantity | comm2 (idle) | diag2 / diag2i (DryRun) |
|---|---|---|
| Control step, SM1 (includes the transmit guard wait) | 30.8 us | 37.7 us |
| Control step, SM2 | 16.8 us | 27.0 us |
| SM1 tick to start of SM1 transmission (guard 25 us) | 25.9 us | 32.7 us |
| SM2 tick to SM1 frame received | 46.0 us | 52.7 us |
| SM1 tick to SM2 reply received (round complete) | 70.4 us | 77.8 us |
| Receive interrupt, SM1 / SM2 | 4.0 us / 10.5 us | 4.0 us / 10.5 us |
| Control-step overruns | 0 | 0 |

The calculated two-board round was 66 us (THEORY); measured 70 to 78 us. The
SM2 tick is 5 us later than the SM1 tick (the SYNC pulse leaves at the next
carrier roll-over); this delay is constant. In DryRun the SM1 control step
(32.7 us before transmission) exceeds the 25 us guard, so the round starts
when the step ends; nothing is lost, but the margin assumed in the ten-board
budget (270 us of 400 us, THEORY) is 8 us smaller than calculated.

## 7. PS-PWM configuration and safety state (HARDWARE, register read-back)

Console key `r`, both boards, idle and in DryRun:

| Item | SM1 | SM2 |
|---|---|---|
| Master timer period | 13 600 counts = 5.000 us (200 kHz) | same |
| Repetition | 80 carrier periods = 400 us | same |
| Carrier of LEG2 (timer C) | reset on master period: 0 deg | reset on master CMP2 = 2 720 counts: 72.0 deg |
| Counting mode | up-down | up-down |
| Dead time LEG2, rising / falling | 199 / 199 ns (200 ns requested) | same |
| SYNC | output, patched window | input on PB2, master timer reset on SYNC |
| Output enable status `OENR` | `0x00000000` | `0x00000000` |

(The `carrier_hz=199985` printed by the firmware comes from integer rounding
of the count duration; 13 600 counts at 170 MHz x 32 / 2 is exactly 5 us.)

This is the configuration the timers hold. The carrier phase and the dead
time were **not measured electrically**: that needs enabled outputs and an
oscilloscope, which this phase excludes.

Fault handling:

| Test | Observed |
|---|---|
| SM1 restarted while both boards are in DryRun | SM2: `run=0`, `fault=0x20` (SYNC lost), `wdg_trips=1`. SM1 after restart: `healthy=0`, `start_ready=0` until SM2 is stopped and cleared (`i`, `c`), then `start_ready=1` |
| SM2 restarted while both boards are in DryRun | SM1: `run=0`, mode Idle, 90 850 incomplete periods counted, rediscovery, `start_ready=1`; no automatic restart |
| SM2 absent, SM1 idle | SM1 returns to discovery and recovers, no fault latched |
| Clear of a latched fault on a stopped board | accepted ("Fault latch cleared"). The refusal of a clear on a running board is covered by the host tests only |
| Arm + start | `Armed: ... DryRun mode: gates stay disabled`, `Started`, `gate=0` |

The losses were produced by restarting a board into its bootloader. The RJ45
cable was not unplugged.

## 8. Not validated

| Item | Status |
|---|---|
| Ten physical boards on the bus (timing, signal integrity, termination) | not testable with two boards. 270 us of 400 us is a calculation |
| `full_sm1`, `full_sm2` images | built and statically checked, never run |
| Boards SM3 to SM10 | UIDs unknown; no image exists for them (`include/boards.hpp`) |
| Gate drivers, PWM outputs, carrier phase and dead time at the pins | outputs never enabled |
| Capacitor balancing, any behaviour of the power circuit | not tested; no DC link was ever connected |
| Sensor calibration of both boards | not measured. Each board holds calibration values of unknown origin in its flash storage, which the OwnTech layer loads at start-up; the firmware treats them as not established |
| Current sensor sign (`-I2_LOW`) and reference sign convention | needs a powered measurement |
| RS485 at 21.25 Mbaud | not tested (exceeds the transceiver rating) |
| Physical unplugging of the RJ45 cable | not done; loss tests used a board restart |
| Long-duration error rate | longest run 120 s |
| Operation with the 6 V auxiliary supply or the DC feeder | never connected |
| SPIN board version | assumed `spin@1_2_0`; TWIST silkscreen V1.4.2 read by the user |

## 9. State of the boards at the end of the session

Both boards run the V4 `comm2` images as MCUboot **test** images
(unconfirmed). The firmware that was on each board before this project is
intact in the other slot and returns at the next restart or power cycle
(SM1 digest `590efea9...627f`, SM2 digest `b53d1b4e...a8dd`). No image was
ever confirmed.

## 10. Evidence

`validation_results/hardware/`: one file per console capture and one folder
per upload (image checks, slot listings before and after, upload log), all
time-stamped in UTC. Captures named `v4_comm2_*`, `diag2f_*`, `diag2i_*`,
`fault1_*`, `fault2_*` and `syncAB_*` support sections 5 to 7.
