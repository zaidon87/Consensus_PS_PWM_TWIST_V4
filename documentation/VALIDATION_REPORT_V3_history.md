# Validation report

Date: 2026-12-06. Each result below states its kind:

- **THEORY** - calculated on paper or in a compile-time constant
- **HOST** - C++ compiled and run on the PC (g++ 13.3.0), no board involved
- **MATLAB** - produced by MATLAB R2024a from the original function
- **BUILD** - compilation and static inspection of the firmware binaries
- **HARDWARE** - measured on a board

HARDWARE results exist only in section 7 (session of 2026-12-06, in progress).
Sections 1 to 6 were written before any image was loaded.

## 1. Control law against MATLAB (MATLAB + HOST)

The original function was extracted from the model (ten identical copies) and
run unmodified in MATLAB on 48 917 input vectors; the same vectors, bit for
bit, were fed to the firmware function `mmc::local_consensus_duty`.

| Check | Result |
|---|---|
| Specification example, i = +1 A | MATLAB 0.5761594, C++ 0.5761594 |
| Specification example, i = 0 A | MATLAB 0.5000000, C++ 0.5000000 |
| Specification example, i = -1 A | MATLAB 0.4238406, C++ 0.4238406 |
| 48 917 vectors (examples, structured sweep, 20 000 random, 20 000 bus-quantised, saturation) | max abs(C++ float - MATLAB double) = **1.78e-7** |
| Vectors taking a different deadband branch than MATLAB | **0** |

Files: `MATLAB_reference/generate_vectors.m`,
`validation_results/matlab_vectors.csv`, `validation_results/host_tests.log`.

## 2. Host tests of the core (HOST): 83 474 checks, 0 failures

`tests/host_tests.cpp`, run by `scripts/run_host_tests.ps1`. The code under
test is the same `lib/mmc_core` that is compiled into the firmware.

| Area | What is checked |
|---|---|
| Current sign | positive, negative and zero current; odd symmetry |
| Voltages | equal voltages give exactly `m_arm`; only the neighbour average matters |
| Deadband | strict `<` as in MATLAB; values on both sides; exact float boundary; for every bus-quantised error, float and double take the same branch (closest quantised error is 2.3 mV from 0.1 V) |
| Saturation | clamps at 0 and 1 |
| Precision | 166 617 cases, max abs(float - double) = 7.2e-8 |
| Invalid inputs | NaN, infinity, out-of-range reference or negative voltage are refused |
| Topology | the ten rows of the neighbour / phase table; rings never cross arms; 72 deg = 1 us, 36 deg = 0.5 us at 200 kHz |
| Protocol | encode/decode; all 128 single-bit errors and 3 825 two-byte bursts rejected by the CRC; a frame shifted by any number of bytes never decodes; invalid ids, modes and flags refused; quantisation round trips; sequence wrap-around |
| Virtual modules | deterministic, bounded, never filled in when a physical frame is missing |
| Token logic | reply order, duplicate, stale and repeated frames, wrong round, echo, discovery poll, id not physical |
| Ten simulated boards | silent start-up, discovery, start refused without arming, each board's duty equals the law applied to its own ring and its own current; missing frame, CRC error, replayed stale frame, fault on one board, operator stop on a Follower and on SM1: every board stops and nothing restarts by itself; recovery after rediscovery |
| SYNC interruption | a board whose control task stops falls silent; all others stop; recovery |
| Power interlocks | Power only when ten boards are power-capable and precharged; one board without power stage forces DryRun; cold capacitors refuse the start |
| Two boards + eight virtual | physical mask 0x003 and virtual mask 0x3FC kept apart; SM1 uses SM5 (virtual) and SM2 (RS485), SM2 uses SM1 (RS485) and SM3 (virtual); unplugging SM2 stops SM1 and removes the virtual data; a frame claiming a virtual id is rejected by both boards; virtual arm current produces a visible correction; gates never enabled |
| Two-node communication test | bus healthy, missing neighbour detected, arm and start refused |

These tests exercise logic. They contain no timing and no electrical model:
the simulated bus delivers frames instantly and in order.

## 3. Firmware builds (BUILD)

PlatformIO Core 6.2.0, `ststm32@19.0.0`, Zephyr 4.0.0, GCC ARM 12.3.1.
Nine environments, all successful; no warning in the project's own sources.

| Environment | Module | Role | Flash B | RAM B | SHA-256 of `firmware.mcuboot.bin` |
|---|---|---|---|---|---|
| `diag2_master` | SM1 | Master | 103 291 | 45 078 | `8a71609179506a1337e70934edea7cf7cb969011e40a5b237ca064ba8e11ee80` |
| `diag2_follower` | SM2 | Follower | 102 835 | 45 085 | `c0c12236f6d4bc9f21d2898ce94f3044ab42c04288ba801900db68d09788f232` |
| `diag2i_master` | SM1 | Master | 103 295 | 45 078 | `f881cfb891e1037f654436ed3c72cd382ec833cd94e442a36d946ded0c9f2c28` |
| `diag2i_follower` | SM2 | Follower | 102 835 | 45 085 | `5a939e197cda37de65de1d12edc6db2e65e87269b5f01127d0eb4f5cf1d94d88` |
| `comm2_master` | SM1 | Master | 103 319 | 45 078 | `24803d550168845cf3b63d81cd345a65c47d9b3c77c9d4c1cbb09a6193bda6d9` |
| `comm2_follower` | SM2 | Follower | 102 867 | 45 085 | `3febcbf50923d05681b463ee7790d7d50b66dc9ec2d3b09b47f0d549922f2978` |
| `full_sm1` | SM1 | Master | 103 263 | 45 078 | `739a86525e0e68701db1f4fa0484d0d34d1a311742b49762364570a4e2a3de3a` |
| `full_sm2` | SM2 | Follower | 102 815 | 45 085 | `15b7bf48837d640527c366fc73ad0e5d29f9684eb416230a3943a90dd5cb1952` |
| `full_sm1_power_stage` | SM1 | Master | 103 267 | 45 078 | `7b1ef6eb02c41be7888830ccace03acbd6a6ffa5a5e5e72ce25adf7100ce99bb` |

Slot size 227 328 bytes; RAM 131 072 bytes. Location:
`build_logs/<environment>/` (`firmware.mcuboot.bin`, `firmware.elf`,
`firmware.bin`, `effective.config`, `build-info.txt`, `SHA256SUMS.txt`).

Static checks passed on every image (`scripts/build.ps1`):

- MCUboot signature valid;
- MCUboot auto-confirmation absent from the configuration and from the ELF;
- shield is TWIST V1.4.2;
- role: exactly one of `initMaster` / `initSlave` is linked;
- **`PowerAPI::start` is not linked**: no image can enable a gate driver,
  including `full_sm1_power_stage` (locked: no calibration);
- `tanhf`, the watchdog, the fault trip and seven `PowerAPI::stop` call sites
  are present;
- sources unchanged during the build (SHA-256 manifest before and after).

## 4. Calculated figures (THEORY)

| Item | Value |
|---|---|
| Frame time at 10.625 Mbaud | 15.4 us |
| Round, two boards | 66 us of 400 us |
| Round, ten boards | 270 us of 400 us (194 us at 21.25 Mbaud) |
| Carrier periods per control period | 80 |
| Watchdog detection time | 3 to 5 ms after the last control tick |

The 10 us per-reply turnaround inside these figures is an estimate.

## 5. Not validated (needs hardware and your authorisation)

| Item | Why it is open |
|---|---|
| PCB revision and SPIN version of both boards | not readable by software |
| RS485 and SYNC working from USB power alone | auxiliary supply question, `HARDWARE_SETUP.md` section 3 |
| SYNC pulse reaching SM2 on PB2 | patch based on reading the device tree |
| RS485 at 10.625 Mbaud: error rate, termination, echo behaviour | never run |
| Frame resynchronisation and UART error handling on the real DMA | written from the driver source, never run |
| Control-step duration, receive-interrupt duration, turnaround, WCET | DWT instrumentation is built in, nothing measured |
| Guard time sufficient (control step ends before the first frame) | depends on the measured step duration |
| Carrier phase of LEG2 (72 deg on SM2) and 200 ns dead time | needs an oscilloscope and enabled outputs: not in this phase |
| Current sensor sign (`-I2_LOW`) and reference sign convention | needs a powered measurement |
| Sensor calibration of both boards | not measured |
| Ten-node bus timing and signal integrity | two boards cannot show it |
| Capacitor balancing | needs the power circuit; out of scope of this phase |

## 6. Next steps, in order

1. Read the silkscreen of both TWIST boards and both SPIN boards; confirm
   V1.4.2 and the SPIN version.
2. Decide the supply for the first test (USB only, or 6 V / 2 A auxiliary on
   `6 V` / `DGND` with the feeder disconnected) against the OwnTech
   documentation of the V1.4.2 PCB.
3. With your explicit approval: load `comm2_master` on board ...2C and
   `comm2_follower` on board ...3B, RJ45 connected, nothing on the power
   terminals. Read `u`, `s`, `t` on both consoles.
4. Expected if healthy: SM2 `tick=present`; SM1 `bus_ready=1`,
   `mask=0x003`; error counters at zero and stable; timing figures recorded.
5. Interruption tests: unplug and replug the RJ45; SM1 must return to
   discovery, SM2 must report the tick loss.
6. Then `diag2_*` (arm + start in DryRun, `CALC` line shows which inputs are
   physical and which are virtual), then `diag2i_*`.
7. Record every measured figure in this report as HARDWARE.

Images are loaded as MCUboot test images: without confirmation the previous
firmware returns at the next restart.

## 7. Hardware session 2026-12-06 (HARDWARE, in progress)

Authorised by the user for the communication-only test: USB power only, RJ45
connected, nothing on the power terminals. Silkscreen of both TWIST boards
read by the user: V1.4.2. Evidence: `validation_results/hardware/`.

| Step | Result |
|---|---|
| USB enumeration | SM1 `423250070032002C` on COM17, SM2 `423250070032003B` on COM9 |
| Offline image checks before upload | passed for `comm2_master` and `comm2_follower` (hashes, signature, role, UID constant, no output-enable code) |
| SM2: bootloader entry, slot listing | slot 0 = preserved original `b53d1b4e...`, active + confirmed |
| SM2: upload of `comm2_follower` | slot 1 = `bbe335d8...`, marked pending (one test boot), reset |
| SM2: console `u` | `SM2 FOLLOWER ... carrier_phase_deg=72 ring: prev=SM1 next=SM3`, `UID=0032003B-42325007-20303853 ... identity=ok`, power stage "disabled in this image (no gate-start code)", `DWT timer ok` |
| SM2: console `s` | `mode=Idle run=0 gate=0 fault=0x00 tick=ABSENT ticks=0`; no frame received or sent; all error counters 0 |
| SM2: console `t` | all zero (no control tick yet: the SYNC source, SM1, is not running V3) |
| **SM1: upload of `comm2_master`** | **NOT DONE.** Windows cannot configure COM17 ("A device attached to the system is not functioning", error 31). The board has been enumerated since 2026-12-05 21:54 without re-arrival; its USB serial function no longer answers control requests, so the software bootloader entry cannot be sent. Nothing was written to SM1. |

Observations:

- The first upload attempt on SM2 appeared to stall; the image had in fact
  been written (the second attempt found it in slot 1) and the board had
  returned to its original firmware. The original firmware then answered
  `STM32 UID96 ...: 0032003b 42325007 20303853; assigned SM2`. The second
  attempt completed normally (13 s upload).
- SM2 holds OwnTech calibration data in its persistent storage ("Parameters
  for ADC ... have been retrieved from flash", e.g. gain 0.029844 / offset
  0.220659 on ADC 1 channel 9). Their origin and validity are unknown; the V3
  power-stage lock does not depend on them.
- The SM2 image is a one-boot test image: any restart of SM2 returns it to
  the original firmware.

Not yet obtained: RS485 exchange, hardware SYNC, packet counters under
traffic, CRC errors, communication timing. They need SM1.

### Session continuation, 2026-12-06 01:13 to 01:17 (HARDWARE)

- SM1: every USB control request on COM17 failed immediately (Win32
  `SetCommState` / `EscapeCommFunction`, error 31), so the 1200-baud
  bootloader entry could not be sent. A host-side restart of the USB device
  node (elevated `pnputil /restart-device`) made the board re-enumerate as
  "Unknown USB Device (Device Descriptor Request Failed)" on hub port 4. The
  USB stack of the firmware running on SM1 is hung; only a physical restart
  (USB unplug/replug or reset button) can recover it. Nothing was written to
  SM1. The firmware running on SM1 is the one that was on the board before
  this project (slot 0, not V3).
- SM2: unchanged, still running `comm2_follower` (enumerated since 01:09:21,
  `tick=ABSENT`, counters zero).
- One minute of enumeration polling after the requested restart showed no
  re-arrival of either board: the physical restart of SM1 has not happened yet.
- No RS485, SYNC, latency, fault-recovery, `diag2` or `diag2i` test could be
  run. V4 was therefore not created (its creation is conditional on these
  tests passing).

### Session continuation, 2026-12-06 01:19 to 01:45 local (HARDWARE)

Set-up: both boards on USB only, one RJ45 cable between them, nothing else
connected. Evidence files: `validation_results/hardware/20261206T0020*` to
`20261206T0039*`.

- SM1 re-enumerated after a physical restart (01:19:47). UID read from the
  running original firmware: `0032002c 42325007 20303853`. `comm2_master`
  (digest `ad59066d...125d`) uploaded as a test image; console `u` reports
  `identity=ok`, power stage "disabled in this image (no gate-start code)".
- SM2 was restarted at the same time and was found in the MCUboot serial
  recovery. After a reset it reverted to the original firmware (UID
  `0032003b 42325007 20303853` in the boot banner); `comm2_follower` (digest
  `bbe335d8...091d`) was uploaded again as a test image.
- **RS485, SM1 to SM2: works on USB power alone.** SM2 received about 2,550
  frames per second (the expected 2,500 per second within the accuracy of the
  sampling interval); `uart=0`. 874 CRC errors in 950,000 frames, all in the
  first minutes together with 40 frame re-synchronisations, none in the last
  10 s sampled.
- **RS485, SM2 to SM1: works** (SM1 `rx=3088`, `crc=0`, `rx_err=0`), but SM2
  replied only about 15 times per second because of the next point.
- **Hardware SYNC: FAILED in this configuration.** SM2 received about 13
  control ticks per second instead of 2,500 (`tick=ABSENT`,
  `ticks=4827 tick_losses=4016` after 6 minutes). SM2 correctly withheld its
  replies when its tick was not fresh (`withheld=944918`), so no round was
  complete and Discovery never finished (`mask=0x001`, expected `0x003`).
- SM1 timing (measured, DWT): control step 30.7 us, master transmit delay
  25.8 us, no overrun. No latency figure for a complete round exists yet.
- Analysis (from the driver source, not yet measured): the OwnTech driver
  connects the SYNC pin PB1 to the HRTIM synchronisation output only for the
  duration of `k_busy_wait(1)` at the start of the HRTIM interrupt, while the
  HRTIM emits its pulse (16 HRTIM clock periods, under 0.1 us) at the timer
  roll-over that triggers this interrupt, i.e. before the window opens. The
  next pulse is 5 us later. A pulse passes only when the interrupt is entered
  late. Because RS485 works on USB power, a missing auxiliary supply is not
  the first suspect for SYNC; this is not yet proven.
- Firmware defect found: the V3 `prj.conf` lacked the upstream options
  `CONFIG_RETAINED_MEM`, `CONFIG_RETENTION`, `CONFIG_RETENTION_BOOT_MODE`.
  Images built without them ignore the 1200-baud bootloader request, so a
  running V3 image could only be replaced after a physical restart. Corrected;
  all nine environments rebuilt (static checks passed).
- Diagnostics added to every image (no output-enable code): console key `r`
  (HRTIM register read-back: carrier period, control period, carrier phase,
  dead time, output-enable status, SYNC timing statistics) and, on SM1,
  key `w` (switches the SYNC output between the driver window and an extended
  window that lasts until the next roll-over).
- Not yet done: upload of the rebuilt images (the boards must be restarted by
  hand once), SYNC A/B test, latency, fault recovery, `diag2`, `diag2i`.
