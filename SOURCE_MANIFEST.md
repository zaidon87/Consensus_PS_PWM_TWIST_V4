# Source manifest

Where every part of this project comes from. All external repositories were
cloned read-only; nothing was committed or pushed to any of them.

## 1. Reference repositories and commits

| Repository | Branch | Commit | Used for |
|---|---|---|---|
| `Ayoub-Farah/Hackathon_Lille_Code` | `CVB_dencentralized` | `37d9f3e900585040bab1e5fe122f7f0de4e4b60a` | OwnTech core tree (`zephyr/`), RS485/SYNC/HRTIM drivers, token order. **Infrastructure base of V3 and V4.** |
| `Ayoub-Farah/Hackathon_Lille_Code` | `Consensus_PWM` | `bd602a4a73b1d15c33e8102eabc16d32319af807` | Read for hardware/communication usage only. Its Consensus code was **not** copied (see `documentation/AUDIT.md`). |
| `Ayoub-Farah/Hackathon_Lille_Code` | `phase_hackathon_Consensus` | `d44e5aa76038761ac4e79ac8ada8509182071bb6` | Read to identify errors only. Nothing copied. |
| `Ayoub-Farah/MMC` | `github_issues_update` | `7c7d246efcb57bcfc83f53e415ac77119ef8c582` | TWIST V1.4.2 shield overlay and configuration; hardware set-up tutorials. |
| `analuhaas/examples` | `mmc_arm_tutorials` | `00ca5d1094f61bcf3a35ca170d19fdba11c91073` | TWIST/MMC tutorials (hardware set-up, auxiliary supply). Read only; no code copied. |
| `zaidon87/MMC_phase_hackathon_circuit4_HAAS_Consensus1` | default | `a73f4634a74b52905fe6161615a12c0b87225edf` | **Authoritative mathematical reference** (Simulink model and parameter files). |
| `docs.owntech.org` | - | consulted online | API documentation. |

## 2. Our own work (written for this project)

| Path | Content |
|---|---|
| `lib/mmc_core/include/mmc/params.hpp` | Research parameters, each traced to the MATLAB files |
| `lib/mmc_core/include/mmc/consensus.hpp` | Control law: our translation of the MATLAB function, ring topology, carrier phases |
| `lib/mmc_core/include/mmc/protocol.hpp` | 16-byte frame, CRC-16, quantisation, round assembly, virtual measurements |
| `lib/mmc_core/include/mmc/node.hpp` | Follower token logic and per-period controller (supervision, protected start) |
| `include/app_config.hpp`, `include/boards.hpp` | Build configuration; board registry (our two boards only) |
| `src/*.cpp`, `src/*.hpp` | Firmware glue: RS485 link, watchdog, measurements, PS-PWM, control step, console, HRTIM read-back (`hrtim_diag`) |
| `src/support/atomic.hpp`, `src/support/spsc_queue.hpp` | Lock-free helpers (ours, from the earlier clean project) |
| `tests/`, `scripts/` | Host tests, bus simulation, build and extraction scripts, guarded upload and console capture tools |
| `MATLAB_reference/generate_vectors.m`, `on_target_vectors.m` | Generate the MATLAB reference vectors (host comparison, on-target self-test) |
| `MMC_10_BOARDS_CONSENSUS.md`, `scripts/bench_*.py` | Ten-board guide and tools (after V4). `bench_flash.py` reuses the loading sequence of `flash_test_image.py` |

The protocol layout and the sequential token order descend from our V2
project, which took them from the CVB_dencentralized benchmark. No line of
Ayoub's Consensus translations (gain 0.01, rational tanh approximation,
priority-score ranking) is present.

## 3. MATLAB reference (`MATLAB_reference/`)

| File | Origin |
|---|---|
| `MMC_phase_hackathon_circuit4_HAAS_Consensus1.slx` | Original model, unmodified. SHA-256 `7d0ac73ad9a621593e05b3cca47affd1316b3b9833434b700844431b9a9abe03` |
| `param_phase_circuit4_20260216.m`, `twist_parameters.m`, `feeder_current.mat` | Original parameter files, unmodified |
| `extracted/hb_sm_local_ctrl_neighbor.m` | Extracted, unmodified, from the model by `scripts/extract_matlab_function.ps1`. Ten MATLAB Function blocks hold it; all ten are byte-identical. SHA-256 (LF) `4b371c36729fb988f69d729131a4deddcd9ceea7e858df28847d5235b990c208` |
| `extracted/PROVENANCE.txt` | Written by the extraction script |
| `generate_vectors.m`, `on_target_vectors.m` | Ours |
| `run_original_model.m`, `consensus_firmware_step.m`, `test_consensus_firmware.m`, `verify_inputs.m` | Carried over from V2 for traceability; not used by the V3/V4 tests |

## 4. OwnTech core (`zephyr/`, `owntech/`)

Base: `Hackathon_Lille_Code@37d9f3e` (`CVB_dencentralized`), directory `zephyr/`.
Compared file by file after line-ending normalisation (done for V3): 149
files, of which 141 were identical to upstream. V4 adds one local patch
(`hrtim.c`), so **140 are identical to upstream**. The remaining nine:

| File | Status | Reason |
|---|---|---|
| `zephyr/boards/shields/twist/twist_v1_4_2.overlay` | added, identical to `Ayoub-Farah/MMC@7c7d246` | TWIST V1.4.2 shield (upstream CVB branch only has 1.4.1) |
| `zephyr/boards/shields/twist/twist_v1_4_2.conf` | added, identical to `Ayoub-Farah/MMC@7c7d246` | same |
| `zephyr/boards/shields/twist/Kconfig.shield` | local patch | declares `SHIELD_TWIST_V1_4_2` |
| `zephyr/modules/owntech_communication/zephyr/src/SyncCommunication.cpp` | **local patch (one line)** | SYNC input on PB2 for V1.4.2 as well as V1.4.1; upstream falls back to PB6, which is the CAN TX pin on V1.4.2 |
| `zephyr/modules/owntech_spin_api/zephyr/Kconfig` | local patch | adds `CONFIG_OWNTECH_MCUBOOT_AUTO_CONFIRM` |
| `zephyr/modules/owntech_spin_api/zephyr/src/hardware_auto_configuration.cpp` | local patch | MCUboot image auto-confirmation made optional (disabled here) |
| `zephyr/modules/owntech_hrtim_driver/zephyr/src/hrtim.c` | **local patch (V4)**, marked `LOCAL PATCH` in the file | SYNC output window held until the next master-timer roll-over (`hrtim_sync_out_until_rollover`); with the flag at 0 the code path is the upstream one. Reason and measurements: `VALIDATION_REPORT.md` section 5 |
| `zephyr/CMakeLists.txt` | rewritten | lists the project sources, board `spin@1_2_0`, shield `twist_v1_4_2` |
| `zephyr/prj.conf` | rewritten | minimal configuration; keeps upstream `CONFIG_ZERO_LATENCY_IRQS=y` and (V4) the upstream retained boot-mode options |

Not taken from upstream: `zephyr/boards/nucleo_g474re.*` (unused board).

The RS485 driver (`Rs485.cpp`, `Rs485Communication.*`) and the task, shield
and sensor APIs are **unmodified**. The HRTIM driver (`hrtim.c`) carries the
one local patch listed above.
`owntech/boards/spin.json` and `LICENSE` are the upstream files.

Re-check at any time: compare `zephyr/` with a clone of the commit above
(normalise CRLF/LF first).

## 5. Toolchain (pinned or recorded)

| Tool | Version |
|---|---|
| PlatformIO platform | `ststm32@19.0.0` (pinned in `platformio.ini`) |
| Zephyr (framework-zephyr) | 4.0.0 (`3.40000.0`) |
| GCC ARM | 12.3.1 (`toolchain-gccarmnoneeabi 1.120301.0`) |
| PlatformIO Core | 6.x in `%USERPROFILE%\.platformio\penv` (exact version in `build_logs/BUILD_SUMMARY.md`) |
| Python (penv) | 3.11.7 |
| Git | 2.50.0 |
| MATLAB | R2024a (24.1.0.2537033) |
| Host compiler | g++ 13.3.0 (Ubuntu 24.04 under WSL), `-std=c++20 -Wall -Wextra -Werror -Wdouble-promotion` |

## 6. Tools not bundled

| Tool | Note |
|---|---|
| `mcumgr` | Needed only to load an image. Not bundled. The session used the copy inside the V2 project (`Consensus_PS_PWM_TWIST_2Boards_Test/owntech/third_party/mcumgr.exe`, SHA-256 `ad22db90b7851fba3048b70ac6a30cd45f2244504f4549bc0d4dd7f2bf02b30e`), read-only |
| PlatformIO packages | Downloaded by PlatformIO from the pinned platform version |

## 7. Relation to V2 and V3

V4 was created as a copy of the V3 working tree at the end of the hardware
session of 2026-12-06, then renamed. V3 was afterwards returned to its
sources as delivered (its rebuilt `comm2` images have the original digests
`ad59066d...125d` and `bbe335d8...091d`); it additionally keeps the evidence
files and report notes of the session. V2 was never modified. Ana's and
Ayoub's repositories were only read.