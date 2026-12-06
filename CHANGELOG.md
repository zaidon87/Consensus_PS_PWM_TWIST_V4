# Changelog

## Ten-board Consensus release branch - 2026-12-06 (not run on hardware)

Deployment branch `mmc-10-boards-consensus`: the bench package below reduced
to the single operating configuration. Firmware sources are identical to
branch `bench-10-boards`.

- `platformio.ini`: only `bench_consensus_sm1..10` remain; the `bench_dry_*`
  and `bench_pspwm_*` environments stay on branch `bench-10-boards`.
- `MMC_10_BOARDS_CONSENSUS.md` replaces `BENCH_10_BOARDS.md`: deployment and
  operation only, no staged test procedure.
- Tools accept `--stage consensus` only.
- Two-board check, 2026-12-06 (USB power, no gate-start code): the sources
  build with the Zephyr toolchain; images loaded on SM1 and SM2 with
  `bench_flash.py`; identity, reference settings and `MEAN-20ms` confirmed;
  RS485 and SYNC in both directions with zero errors. Open point: the SM1
  console stopped answering once after a burst of pasted input (control
  unaffected); use `scripts/console_query.py` rather than pasting text.

## Bench package for ten boards - 2026-12-06 (after V4, not run on hardware)

Prepared for the single-phase 5 + 5 module bench. The control law, the
protocol, the drivers and every interlock are unchanged. The outer loop stays
open: fixed 50 Hz sine reference from SM1. Firmware sources were syntax-checked
against stub headers only; they were not compiled with the Zephyr toolchain.

### Additions

- `BENCH_10_BOARDS.md`: wiring differences, registration, calibration, staged
  test procedure (dry, PS-PWM without balancing, Consensus).
- `platformio.ini`: environments `bench_dry_sm<k>`, `bench_pspwm_sm<k>`,
  `bench_consensus_sm<k>` (k = 1..10), section `[bench]`. `default_envs`
  unchanged.
- `scripts/bench_register.py`, `bench_build.py`, `bench_flash.py`,
  `bench_common.py`: board registry in `include/boards.hpp`, verified builds,
  guarded loading of test images on any registered board.
- Console: line `MEAN-20ms` in `s` (20 ms mean of the local voltage and arm
  current); reference settings in `u`.
- Host tests: precharge window, balancing disabled, reference amplitude
  (83 491 checks, was 83 478).

### Changes

- `params.hpp`: lower limit of the precharge window 6.0 V -> 2.5 V. With the
  gates blocked, ten capacitors in series on 48 V reach 4.8 V at most, so the
  former limit refused every Power start.
- `params.hpp`: `MMC_MODULATION_PERMILLE` (default 1000, the model value; the
  bench environments use 900) and `MMC_DUTY_MAX_PERMILLE` (default 950).
- `pspwm.cpp`: the PWM stage limits the duty to `pwm_duty_max` (was 1.0). The
  control law still saturates at 0..1. No effect on the V4 images, which
  never drive a gate.

## V4 - 2026-12-06

Created from V3 after the two-board hardware session (USB power only, PWM
outputs disabled). V2 and V3 are unchanged. The control law, its parameters,
the ring topology and the carrier phases are **unchanged** from V3.

### Corrections

- **SYNC output (SM1).** Local patch in the vendored OwnTech driver
  `zephyr/modules/owntech_hrtim_driver/zephyr/src/hrtim.c`: the SYNC pin stays
  connected to the HRTIM until the next master-timer roll-over, and is not
  connected while a pulse may be in progress. With the upstream 1 us window
  the Follower received about 13 ticks per second instead of 2 500. Default
  on (`MMC_SYNC_MODE_DEFAULT=1` in `include/app_config.hpp`); the upstream
  behaviour remains selectable at run time (console key `w`).
- **Bootloader entry.** `zephyr/prj.conf`: upstream options
  `CONFIG_RETAINED_MEM`, `CONFIG_RETENTION`, `CONFIG_RETENTION_BOOT_MODE`
  restored. Without them a running image ignored the 1200-baud request.
- **Restart of SM1.** A Follower forgets the last sequence number after 10 ms
  without an accepted SM1 frame (`FollowerBus::forget_master` in
  `lib/mmc_core/include/mmc/node.hpp`, used by `src/rs485_link.cpp`,
  `master_silence_ticks` in `include/app_config.hpp`). Before, a restarted
  SM1 was rejected for up to 13 s.

### Additions

- `src/hrtim_diag.hpp/.cpp`: HRTIM register read-back (console key `r`) and
  SYNC window selection (key `w`). Reads registers only; no output enable.
- Console key `v`: control-law self-test on twelve fixed inputs.
- `MATLAB_reference/on_target_vectors.m` and
  `validation_results/on_target_matlab.csv`, `on_target_selftest.md`.
- `scripts/reload_test_image.ps1`: replaces a running test image by another.
- `scripts/console_query.py`: keys `r`, `v`, `w`; arm / start / stop / clear
  accepted only with `--dryrun-keys` and only after the board reports an
  image without gate-start code.
- Host test: acceptance of a restarted SM1 (83 478 checks, was 83 474).
- `validation_results/hardware/`: evidence of the session.
- `CHANGELOG.md`; `VALIDATION_REPORT.md` rewritten with the hardware results
  (the V3 report is kept as `documentation/VALIDATION_REPORT_V3_history.md`).

### Unchanged

- `lib/mmc_core/include/mmc/consensus.hpp`, `params.hpp`, `protocol.hpp`.
- RS485 driver, shield files, task and sensor APIs.
- No image contains gate-start code.

## V3

Independent corrected successor of V2: hardware-free core shared with the
host tests, control law checked against the original MATLAB function, board
UID check, MCUboot auto-confirmation disabled. Built and host-tested only.
Its first hardware run is the session described above.

## V2

Earlier project, kept as it was. Its defects are listed in
`documentation/AUDIT.md`.
