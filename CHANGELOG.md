# Changelog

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
