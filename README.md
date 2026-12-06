# Consensus PS-PWM on OwnTech TWIST — V4

Local neighbour-consensus capacitor-voltage balancing and phase-shifted PWM (PS-PWM) for a single-phase modular multilevel converter (MMC), implemented in C++ on OwnTech SPIN + TWIST V1.4.2.

**Repository status:** Partial import: the MATLAB scripts, extracted controller, feeder data, C++ consensus kernel, parameters, RS485 frame protocol, original LGPL-2.1 license and selected validation records are available. This is not yet a complete or buildable firmware repository. The switched Simulink model, application sources, hardware integration, remaining tests and build artifacts have not been fully imported.

## Architecture

Two logical neighbour rings, five submodules per arm. Each submodule computes its own duty cycle from its local capacitor voltage, two neighbour voltages, local arm current and common arm reference. SM1 manages shared RS485 communication, hardware synchronization and the common sine reference.

```mermaid
flowchart TB
    REF[SM1: common sine reference and hardware SYNC]
    BUS[Shared RS485 bus: coherent measurement rounds]
    REF --> BUS
    BUS --> U1
    BUS --> L1
    subgraph U[Upper arm — logical ring]
        direction LR
        U1[SM1: 0 deg] --- U2[SM2: 72 deg] --- U3[SM3: 144 deg] --- U4[SM4: 216 deg] --- U5[SM5: 288 deg] --- U1
    end
    subgraph L[Lower arm — logical ring]
        direction LR
        L1[SM6: 36 deg] --- L2[SM7: 108 deg] --- L3[SM8: 180 deg] --- L4[SM9: 252 deg] --- L5[SM10: 324 deg] --- L1
    end
```

## Local control law

```cpp
float error = 0.5f * (vc_prev + vc_next) - vc_self;
if (fabsf(error) < 0.1f) error = 0.0f;
float direction = tanhf(i_arm / 1.0f);
float duty = m_arm + 0.2f * error * direction;
return fminf(1.0f, fmaxf(0.0f, duty));
```

| Parameter | Value |
|---|---:|
| Submodules | 5 per arm, 10 total |
| Reference frequency | 50 Hz |
| Consensus gain | 0.2 V^-1 |
| Voltage deadband | 0.1 V |
| Current scaling | 1 A |
| PS-PWM frequency | 200 kHz |
| Embedded control period | 400 us |
| Model control period | 100 us |
| ADC sampling | 20 kHz |
| Intra-arm phase / lower-arm offset | 72 deg / 36 deg |
| Requested dead time | 200 ns |
| RS485 rate | 10.625 Mbaud |

## Validation results

Reported results from the V4 project package:

| Test | Result |
|---|---|
| Host checks | 83,478 checks, zero failures |
| C++ vs MATLAB | 48,917 vectors; max duty error 1.78e-7 |
| On-target arithmetic | 12 vectors; max duty error 8.84e-8 |
| Firmware builds | 9 configurations |
| RS485 | 314,875 SM1 rounds; zero recorded communication errors |
| SYNC | 2,500 ticks/s; zero steady-state tick losses after patch |
| Maximum control step | SM1 37.7 us; SM2 27.0 us |
| Maximum two-board round completion | 77.8 us of 400 us |

**Validation scope:** Two physical boards, USB power only, PWM outputs disabled. Ten-board operation and electrical capacitor balancing are not validated. PWM configuration was checked through register read-back, not electrical measurement. This is a research prototype, not a power-ready controller.

## Available MATLAB test

From the repository root in MATLAB:

```matlab
cd MATLAB_reference
test_consensus_firmware
```

This test checks controller arithmetic only. It does not simulate the switched converter.

## Available reference and evidence

- [Original Simulink model in the reference repository](https://github.com/zaidon87/MMC_phase_hackathon_circuit4_HAAS_Consensus1/blob/a73f4634a74b52905fe6161615a12c0b87225edf/MMC_models/MMC_phase_hackathon_circuit4_HAAS_Consensus1.slx). Its Git blob SHA matches the model in the V4 archive. The binary has not been copied into this repository.
- [Extracted original MATLAB controller](MATLAB_reference/extracted/hb_sm_local_ctrl_neighbor.m) and [provenance](MATLAB_reference/extracted/PROVENANCE.txt).
- [C++ consensus kernel](lib/mmc_core/include/mmc/consensus.hpp), [parameters](lib/mmc_core/include/mmc/params.hpp), [RS485 frame protocol](lib/mmc_core/include/mmc/protocol.hpp).
- [Recorded host validation log](validation_results/host_tests_repository_check.log) and [on-target arithmetic comparison](validation_results/on_target_selftest.md). The full numerical vector dataset and host-test code are still pending import.

## Planned repository contents

- `lib/mmc_core/`: control law, protocol, topology and node logic.
- `src/`, `include/`: embedded firmware and configuration.
- `MATLAB_reference/`: original Simulink model and numerical references.
- `tests/`, `scripts/`: host tests and diagnostic tools.
- `documentation/`, `hardware/`: implementation and setup notes.
- `validation_results/`, `build_logs/`: recorded evidence and firmware artifacts.

The [original LGPL-2.1 license](LICENSE) is included. Third-party notices must be retained with the remaining source import. Review redistribution permissions and board-specific identifiers before publishing the complete archive.
