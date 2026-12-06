# Consensus_PS_PWM_TWIST_V4

Decentralised single-phase MMC on OwnTech SPIN + TWIST V1.4.2:
**Ring Neighbour Consensus capacitor balancing + phase-shifted PWM (PS-PWM)**.

V4 is an independent project. It is V3 plus the corrections found during the
two-board hardware session of 2026-12-06 (`CHANGELOG.md`). V2 and V3 are left
untouched next to it. The control law is our own translation of the original
MATLAB function; the hardware and communication infrastructure comes from the
OwnTech `CVB_dencentralized` benchmark.

> **Status.** Validated on **two boards, USB power only, all PWM outputs
> disabled**: board identity, RS485 in both directions, hardware SYNC,
> timing, PS-PWM timer configuration (register read-back), the control law
> computed on the boards against MATLAB, protected start in DryRun and loss
> handling. **Not validated:** ten boards, the power stage, capacitor
> balancing. No image built today contains gate-start code. Details and
> limits: `VALIDATION_REPORT.md`.

## Control law (each module, every 400 us)

```cpp
error = 0.5f * (vc_prev + vc_next) - vc_self;
if (fabsf(error) < 0.1f) error = 0.0f;
direction = tanhf(i_arm / 1.0f);
duty = m_arm + 0.2f * error * direction;
return fminf(1.0f, fmaxf(0.0f, duty));
```

`lib/mmc_core/include/mmc/consensus.hpp`, unchanged since V3. A module uses
only its own capacitor voltage, its two ring neighbours' voltages, its own
arm current and the common reference. Nothing is computed centrally; there is
no sorting, no NLM and no binary insertion command. The reference is the
MATLAB function `hb_sm_local_ctrl_neighbor` inside the original Simulink
model (`MATLAB_reference/`).

| Module | Previous | Next | Carrier phase |
|---|---|---|---|
| SM1 | SM5 | SM2 | 0 deg |
| SM2 | SM1 | SM3 | 72 deg |
| SM3 | SM2 | SM4 | 144 deg |
| SM4 | SM3 | SM5 | 216 deg |
| SM5 | SM4 | SM1 | 288 deg |
| SM6 | SM10 | SM7 | 36 deg |
| SM7 | SM6 | SM8 | 108 deg |
| SM8 | SM7 | SM9 | 180 deg |
| SM9 | SM8 | SM10 | 252 deg |
| SM10 | SM9 | SM6 | 324 deg |

SM1 is also the bus and SYNC Master: it sends the SYNC pulse, opens each
RS485 round and broadcasts the common sine reference. It computes its own
duty exactly like the others.

## Layout

| Path | Content |
|---|---|
| `lib/mmc_core/` | Hardware-free core (parameters, control law, protocol, controller). Compiled into the firmware **and** into the host tests |
| `src/`, `include/` | Firmware glue, build configuration, board registry |
| `zephyr/`, `owntech/` | OwnTech core from `CVB_dencentralized`, RS485 / SYNC / HRTIM drivers, TWIST V1.4.2 shield (local differences listed in `SOURCE_MANIFEST.md`) |
| `platformio.ini` | Master, Follower, two-board diagnostic and ten-board configurations |
| `tests/` | Host tests and bus simulation |
| `MATLAB_reference/` | Original Simulink model, parameter files, extracted function, vector generators |
| `scripts/` | Build, host tests, MATLAB extraction, guarded upload, console capture |
| `build_logs/` | Compiled firmware binaries with hashes, build log and summary |
| `validation_results/` | MATLAB vectors, host test log, on-target comparison, hardware evidence |
| `documentation/` | `AUDIT.md` (V2 defects, Ayoub's translations), `SIMULATION_VS_EMBEDDED.md`, `VALIDATION_REPORT_V3_history.md` |
| `hardware/` | Notes on the shield files in use |
| `HARDWARE_SETUP.md` | Connections and laboratory procedure |
| `SOURCE_MANIFEST.md`, `VALIDATION_REPORT.md`, `CHANGELOG.md` | Provenance, results and limits, changes since V3 |

## Firmware images

| Environment | Board | Purpose | Run on hardware |
|---|---|---|---|
| `comm2_master`, `comm2_follower` | SM1 (…2C), SM2 (…3B) | RS485 + SYNC test; no virtual module, cannot start | yes |
| `diag2_master`, `diag2_follower` | same | Two-board diagnostic: SM3..SM10 virtual, DryRun | yes |
| `diag2i_master`, `diag2i_follower` | same | Same, with a virtual arm current (2 A x sine) | yes |
| `full_sm1`, `full_sm2` | same | Ten-board deployment (expects ten boards) | no, built only |
| `full_sm1_power_stage` | SM1 | Power stage requested; built **locked** (no calibration) | no, built only |

Adding SM3..SM10: register each board's UID in `include/boards.hpp`, then
copy `[env:full_sm2]` in `platformio.ini` with the new `MMC_MODULE_ID`. The
UIDs of those boards are not known today, so no image exists for them.

## Reproduce

Requirements: Windows, PlatformIO Core with `ststm32@19.0.0` installed in
`%USERPROFILE%\.platformio` (it provides Zephyr 4.0.0 and GCC ARM 12.3.1),
WSL with g++ 13 for the host tests, MATLAB R2024a for the reference vectors
(optional: the vectors are stored). The OwnTech core is inside the project;
nothing is downloaded at build time besides the PlatformIO packages.

```powershell
# 1. Extract the MATLAB function from the model and check the ten copies
powershell -ExecutionPolicy Bypass -File scripts\extract_matlab_function.ps1
# 2. Regenerate the MATLAB references (optional)
matlab -batch "run('MATLAB_reference/generate_vectors.m')"
matlab -batch "run('MATLAB_reference/on_target_vectors.m')"
# 3. Host tests (C++ against MATLAB, protocol, bus scenarios)
powershell -ExecutionPolicy Bypass -File scripts\run_host_tests.ps1
# 4. Build every image and run the static checks (never uploads)
powershell -ExecutionPolicy Bypass -File scripts\build.ps1
```

`build.ps1` uses a short build directory (`G:\MMC_V4_build` by default,
`-BuildDir` to change) because the project path is too long for CMake on
Windows. A plain `pio run` inside the project fails for that reason. A
rebuild gives the embedded image digests listed in `VALIDATION_REPORT.md`.

Loading on a board (diagnostic images only, always as an unconfirmed MCUboot
test image): `scripts/flash_test_image.py` and `scripts/reload_test_image.ps1`,
described in `HARDWARE_SETUP.md`. `mcumgr` is not bundled; pass its path.

## Console (USB serial, 115200)

| Key | Action |
|---|---|
| `s` | Status. Lines are tagged by origin: `PHYS-ADC` (this board's sensors), `PHYS-RS485` (frames really received), `VIRTUAL` (simulated modules), `CALC` (computed duty and its inputs) |
| `t` / `z` | DWT timing figures / reset their maxima |
| `u` | Identity: module, UID check, deployment, parameters |
| `r` | HRTIM register read-back: carrier, control period, carrier phase, dead time, output-enable status, SYNC configuration |
| `v` | Control-law self-test on fixed inputs (compare with `validation_results/on_target_matlab.csv`) |
| `w` | SM1 only: switch the SYNC output window between the patched one (default) and the upstream one |
| `a` then `p` | SM1 only: arm, then start within 10 s (DryRun in every image built today) |
| `i` | Stop |
| `c` | Clear latched faults (refused while running) |

## Safety summary

- Outputs stopped at start-up; Idle until an explicit arm + start on SM1.
- Gate-start code is compiled only for a ten-board build with the power-stage
  flag **and** a calibration measured on that board. None exists today.
- An image runs only on the board whose UID it was built for.
- Any missing, corrupt, duplicate or stale frame stops every module for that
  period and sends SM1 back to discovery; nothing restarts by itself.
- A Follower that loses the SYNC pulse falls silent (it never sends a stale
  sample), stops and latches a fault if it was running.
- MCUboot auto-confirmation is disabled: a loaded image is a test image and
  the previous firmware returns at the next restart.

## Before the full MMC laboratory stage

In this order: register the eight other boards; measure a calibration on
every board; check the current-sensor sign; check carrier phase and dead time
at the pins with an oscilloscope on an unpowered stage; run the ten-node bus
and read its timing and error counters; only then consider the power stage.
See `VALIDATION_REPORT.md` section 8 and `HARDWARE_SETUP.md`.
