# Consensus PS-PWM on OwnTech TWIST — V4

Local neighbour-consensus capacitor-voltage balancing and phase-shifted PWM (PS-PWM) for a single-phase modular multilevel converter (MMC), implemented in C++ on OwnTech SPIN + TWIST V1.4.2.

**Validation status:** two physical boards, USB power only, PWM outputs disabled. Communication, synchronization, embedded arithmetic and timing have been tested. Ten-board operation and electrical capacitor balancing are **not validated**. This is a research prototype, not a power-ready controller.

## 1. Architecture

The proposed converter has two logical neighbour rings, each with five submodules. Every submodule calculates its own duty cycle. SM1 also manages the shared RS485 bus, hardware synchronization and common sine reference; the remaining nodes are followers. The logical rings describe the control dependencies, not separate physical buses.

```mermaid
flowchart TB
    REF[SM1: common sine reference and hardware SYNC]
    BUS[Shared RS485 bus: coherent measurement rounds]
    REF --> BUS
    BUS --> U
    BUS --> L
    subgraph U[Upper arm — logical ring]
        direction LR
        U1[SM1: 0 deg] --- U2[SM2: 72 deg] --- U3[SM3: 144 deg] --- U4[SM4: 216 deg] --- U5[SM5: 288 deg] --- U1
    end
    subgraph L[Lower arm — logical ring]
        direction LR
        L1[SM6: 36 deg] --- L2[SM7: 108 deg] --- L3[SM8: 180 deg] --- L4[SM9: 252 deg] --- L5[SM10: 324 deg] --- L1
    end
```

Each controller uses its own capacitor voltage, two neighbour voltages, local arm current and common arm reference. There is no central capacitor-voltage sorting or nearest-level modulation.

### Local control law

```cpp
float error = 0.5f * (vc_prev + vc_next) - vc_self;
if (fabsf(error) < 0.1f) error = 0.0f;
float direction = tanhf(i_arm / 1.0f);
float duty = m_arm + 0.2f * error * direction;
return fminf(1.0f, fmaxf(0.0f, duty));
```

Implementation: [`consensus.hpp`](lib/mmc_core/include/mmc/consensus.hpp). The authoritative reference is the extracted MATLAB function [`hb_sm_local_ctrl_neighbor.m`](MATLAB_reference/extracted/hb_sm_local_ctrl_neighbor.m).

| Parameter | Value |
|---|---:|
| Submodules | 5 per arm, 10 total |
| Reference frequency | 50 Hz |
| Consensus gain | 0.2 V^-1 |
| Voltage deadband | 0.1 V (strict inequality) |
| Current scaling | 1 A |
| PS-PWM frequency | 200 kHz |
| Embedded control period | 400 us (2.5 kHz) |
| Model control period | 100 us (10 kHz) |
| ADC sampling | 20 kHz |
| Intra-arm carrier phase / lower-arm offset | 72 deg / 36 deg |
| Requested dead time | 200 ns |
| RS485 rate | 10.625 Mbaud |
| Reference plant DC link / nominal SM voltage | 48 V / 9.6 V (not energized in V4 tests) |

See [`params.hpp`](lib/mmc_core/include/mmc/params.hpp) and [simulation versus embedded implementation](documentation/SIMULATION_VS_EMBEDDED.md), including quantization and the one-period measurement delay.

## 2. Quick start — no hardware required

Install a C++20-capable g++ (the original tests used GCC 13.3; reproduced with GCC 14.2). From the repository root in Linux or WSL:

```bash
bash scripts/run_host_tests.sh
```

Expected final lines:

```text
83478 checks, 0 failures
ALL HOST TESTS PASSED
```

On Windows with WSL Ubuntu 24.04, the supplied alternative is:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\run_host_tests.ps1
```

The tests exercise the same hardware-independent core that is compiled into the firmware. They are not an electrical simulation and do not require MATLAB or any connected board. The 48,917 MATLAB reference vectors are included.

## 3. MATLAB and embedded firmware

| Task | Instructions |
|---|---|
| Open original Simulink model; regenerate numerical references | [MATLAB guide](MATLAB_reference/README.md) |
| Build firmware with PlatformIO / Zephyr | [Firmware guide](documentation/FIRMWARE_GUIDE.md) |
| Two-board USB-only setup and guarded test-image loading | [Hardware setup](HARDWARE_SETUP.md) |
| Review validation evidence | [Validation index](validation_results/README.md) |
| Understand V4 corrections | [Changelog](CHANGELOG.md) |

## 4. Validation results

| Test | Result | Evidence type |
|---|---|---|
| Host tests | 83,478 checks, zero failures | Host, independently rerun |
| C++ vs original MATLAB | 48,917 vectors; max absolute duty error 1.78e-7 | MATLAB vectors + host |
| On-target arithmetic | 12 vectors; max absolute duty error 8.84e-8 | Recorded hardware + MATLAB |
| Firmware builds | 9 configurations; all passed static checks | Supplied build records |
| RS485 | 314,875 SM1 rounds; zero recorded communication errors | Recorded two-board hardware |
| SYNC | 2,500 ticks/s; zero steady-state tick losses after patch | Recorded two-board hardware |
| Maximum control step | SM1 37.7 us; SM2 27.0 us | Recorded DryRun timing |
| Maximum two-board round completion | 77.8 us of 400 us | Recorded DryRun timing |
| PWM configuration | 200 kHz, 0/72 deg; output enable register zero | Recorded register read-back, not electrical measurement |
| Ten-board communication budget | 270 us of 400 us (nominal estimate) | Theory only |

Full evidence and limitations: [validation report](VALIDATION_REPORT.md). The firmware was not rebuilt or flashed during repository packaging; original firmware artifacts and checksums are retained.

## 5. Repository map

| Path | Purpose |
|---|---|
| `lib/mmc_core/` | Control law, parameters, protocol, topology and node logic |
| `src/`, `include/` | Embedded application, measurements, PWM, RS485 and protection |
| `zephyr/`, `owntech/` | Vendored OwnTech drivers and board definitions |
| `platformio.ini` | Nine board-specific build environments |
| `MATLAB_reference/` | Original model, parameters and numerical reference generation |
| `tests/`, `scripts/` | Host tests, build and guarded diagnostic tools |
| `build_logs/` | Original binaries, build logs and integrity manifests |
| `validation_results/` | Numerical vectors, host tests and hardware captures |
| `documentation/`, `hardware/` | Implementation, audit and setup notes |

## 6. Safety and scope

All supplied images have gate-start code excluded, including the locked power-stage configuration. Diagnostic images use unconfirmed MCUboot test slots. Board-specific UIDs and calibration interlocks must not be bypassed. The two-board test uses only USB and the RJ45 connection; no power terminals are connected. Before any powered test, register the remaining boards, validate calibration and current sign, verify electrical PWM timing using an approved safe procedure, and measure the ten-node bus. See [section 8 of the validation report](VALIDATION_REPORT.md#8-not-validated).

## 7. Provenance and license

The original MATLAB reference, OwnTech infrastructure and local changes are documented in [SOURCE_MANIFEST.md](SOURCE_MANIFEST.md). The supplied [LGPL-2.1 license](LICENSE) and original source notices are preserved. No new license is imposed. Review third-party redistribution permissions and board-specific identifiers before making this repository public.
