# Firmware build and diagnostic workflow

## Prerequisites

Original build environment: Windows, PlatformIO Core 6.2.0, `ststm32@19.0.0`, Zephyr 4.0.0, GCC ARM 12.3.1. Install the pinned platform in the default PlatformIO home. The OwnTech core is included. MATLAB is optional for building the firmware; WSL is required only for the Windows host-test wrapper. `mcumgr` is not bundled.

## Build without hardware

From the repository root in PowerShell, select a short writable build path without spaces (change `C:\MMC_V4_build` if needed):

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -BuildDir C:\MMC_V4_build
```

The original script defaults to `G:\MMC_V4_build`. The build script performs static checks and writes the firmware artifacts under `build_logs/`. It does not open a serial port or upload firmware. Preserve the supplied build logs before rebuilding if historical comparison is needed.

## Choose an environment

| Pair or environment | Purpose | Original validation |
|---|---|---|
| `comm2_master`, `comm2_follower` | SM1/SM2 RS485 and SYNC only; cannot start | Physical boards |
| `diag2_master`, `diag2_follower` | SM1/SM2 physical, SM3-SM10 virtual, DryRun | Physical boards |
| `diag2i_master`, `diag2i_follower` | Same, with virtual sinusoidal arm current | Physical boards |
| `full_sm1`, `full_sm2` | Ten-board configuration | Build/static only |
| `full_sm1_power_stage` | Power requested but calibration interlock locks output | Build/static only |
| `bench_consensus_sm<k>` | Ten-board converter, Consensus balancing, built with `scripts/bench_build.py` ([ten-board guide](../MMC_10_BOARDS_CONSENSUS.md)) | Not built, not run |

The images are board-specific. Do not flash an image built for another board. For the validated USB-only setup, identity checks, guarded loading and console commands, use [HARDWARE_SETUP.md](../HARDWARE_SETUP.md). Do not connect any power terminals for these tests.

## Code reading order

1. `lib/mmc_core/include/mmc/params.hpp` — configuration and units.
2. `lib/mmc_core/include/mmc/consensus.hpp` — neighbour topology and local duty law.
3. `lib/mmc_core/include/mmc/protocol.hpp` and `node.hpp` — frames, rounds, state and fault logic.
4. `src/control.cpp`, `src/rs485_link.cpp`, `src/pspwm.cpp` — integration with physical firmware.
5. `src/protection.cpp`, `src/hrtim_diag.cpp`, `src/main.cpp` — safety, diagnostics and application lifecycle.
6. `platformio.ini`, `include/app_config.hpp`, `include/boards.hpp` — build environments and board registry.

See [the original V4 overview](README_V4_original.md) for additional console commands and [the validation report](../VALIDATION_REPORT.md) for test limits.
