# Hardware set-up

Facts are marked by their source: *measured* (hardware session of
2026-12-06, two boards), *source* (read in driver or device-tree code),
*reference tutorial* (Ayoub's / Ana's documentation), *unresolved*.

## 1. Boards

| | Board A | Board B |
|---|---|---|
| Role | SM1, Master (bus + SYNC) | SM2, Follower |
| USB serial number | `423250070032002C` | `423250070032003B` |
| STM32 unique ID (*measured*, printed by the firmware) | `0032002C-42325007-20303853` | `0032003B-42325007-20303853` |
| COM port during the session | COM17 | COM9 |
| TWIST PCB revision (silkscreen, read by the user) | V1.4.2 | V1.4.2 |
| Sensor calibration | not established | not established |

COM port numbers can change; the tools select a board by its USB serial
number. The firmware checks the first word of the unique ID at start-up and
refuses to run on the wrong board. The SPIN version is assumed to be
`spin@1_2_0` (*unresolved*: not read on the board).

SM3 to SM10: not registered. Their UIDs are unknown.

## 2. Connections for the two-board tests (as validated)

1. USB cable from each board to the PC (power, console, firmware loading).
2. One RJ45 cable between the two TWIST boards (RS485 and SYNC).
3. **Nothing else.** No DC link, no capacitor bank, no load, nothing on
   V_HIGH, V_LOW1, V_LOW2, no auxiliary supply.

*Measured:* in this configuration RS485 (10.625 Mbaud, both directions) and
SYNC work. The 6 V auxiliary supply is not required for these tests and was
never connected.

### Signals (*source*: `twist_v1_4_2.overlay`, drivers; configuration read back on the boards)

| Function | MCU pin | Notes |
|---|---|---|
| RS485 TX / RX | PC10 / PC11 (USART3) | DMA1 channel 6 (TX), channel 7 (RX, circular, one frame) |
| RS485 driver enable | PB14 | hardware-driven |
| SYNC output (SM1) | PB1 (HRTIM SCOUT) | one pulse per control period, at the first carrier roll-over after the control tick (local patch, `SOURCE_MANIFEST.md`) |
| SYNC input (Followers) | PB2 (HRTIM SCIN) | resets the HRTIM master timer and starts the control task; the Follower tick is 5 us after the SM1 tick |
| PWM used | LEG2 = HRTIM timer C, SPIN pins 2 / 4 | LEG1 (timer A) is the phase reference, never shifted |
| LEG2 capacitor switch / current sensor | pins 56 / 25 | capacitor disconnected at start-up |

## 3. Loading a diagnostic image

Images are loaded as MCUboot **test** images: they run until the next
restart, then the previous firmware returns. Nothing is confirmed.

```powershell
# from the project folder; <mcumgr> is the path of mcumgr.exe
$py = "$env:USERPROFILE\.platformio\penv\Scripts\python.exe"

# dry run (default): offline checks only, nothing is sent to the board
& $py scripts\flash_test_image.py --board SM1 --environment comm2_master --mcumgr <mcumgr>

# upload (board running its original firmware)
& $py scripts\flash_test_image.py --board SM1 --environment comm2_master --mcumgr <mcumgr> --execute --approval-ref "<who approved, when>"

# replace a running test image by another one
powershell -ExecutionPolicy Bypass -File scripts\reload_test_image.ps1 -Board SM2 -Environment diag2_follower -Mcumgr <mcumgr> -ApprovalRef "<...>"
```

The upload tool refuses: an image for the other board, a power-stage
environment, an image containing output-enable or confirmation code, a board
whose slot 0 is not the preserved original firmware.

Reading the consoles (captures are saved in `validation_results/hardware/`):

```powershell
& $py scripts\console_query.py --board SM1 --keys u,r,s,t
& $py scripts\console_query.py --board SM1 --dryrun-keys --keys a,p,s   # DryRun start, diag2 images
```

Notes from the session (*measured*):

- A board running an image built **before V4** ignores the bootloader
  request; restart it by hand once (USB unplug / replug or RESET).
- After a physical restart with an unconfirmed test image, board SM2 was
  found waiting in the MCUboot serial recovery; `mcumgr reset` made it revert
  and start its original firmware. `reload_test_image.ps1` does this.
- The firmware that was on board SM1 before this project stopped answering
  on USB after several hours (Windows error 31, then "Device Descriptor
  Request Failed"). A USB unplug / replug restored it. This concerns that
  older firmware, not a V4 image.
- Opening a console port occasionally fails once with Windows error 31
  directly after another access; retry.

## 4. Expected readings (two boards, healthy)

| Console | Expect |
|---|---|
| `u` | `identity=ok`; `power stage: disabled in this image (no gate-start code)` |
| `s` on SM2 | `tick=present`, `tick_losses` constant |
| `s` on SM1 | `mask=0x003`, `bus_ready=1`; with `diag2*`: `start_ready=1`, `VIRTUAL mask=0x3fc` |
| `s`, error counters | `crc`, `uart`, `rx_err`, `token` constant; `rx` and `tx` advance by 2 500 per second |
| `r` | `carrier_hz` about 200 000, `control_period_us=400`, phase 0 (SM1) / 72 000 mdeg (SM2), dead time about 200 ns, `OENR=00000000` |
| `t` | control step 31 to 38 us (SM1), 17 to 27 us (SM2); round complete 70 to 78 us after the tick; `overruns=0` |

If `tick=ABSENT` on SM2 while `rx` advances: check with `r` on SM1 that the
SYNC window is "until next roll-over"; key `w` switches it.

## 5. Unresolved points (before any powered test)

1. **Supply for powered operation.** The reference tutorials power the TWIST
   either from the high-side feeder or, as the recommended MMC configuration,
   from an external auxiliary supply of 6 V with the current limit at 2 A on
   the `6 V` and `DGND` pins, feeder disconnected (*reference tutorial*:
   `Ayoub-Farah/MMC`, `MMC_documentation/phase_openloop_CVB_test_tutorial.md`,
   `module_HF_test_tutorial.md`). Its compatibility with a connected USB cable
   on the V1.4.2 PCB was not verified. Not connected so far.
2. **RJ45 pin assignment, cable type, RS485 termination** for ten nodes. Two
   nodes on one ordinary cable work without error; a ten-node bus is not
   covered by that.
3. **Transceiver rating.** 20 Mbps (MAX33046E per the earlier schematic
   review; to be confirmed on the PCB). The default 10.625 Mbaud is within
   it; the 21.25 Mbaud option (`-DMMC_RS485_SPEED=2`) exceeds it.
4. **Current sensor polarity.** Arm current = `-I2_LOW`, as in the
   CVB_dencentralized code. Not verified. It decides the sign of the
   balancing action.
5. **Calibration.** Neither board has a calibration measured for this
   project. Each board loads values of unknown origin from its flash storage
   at start-up. With unpowered sensors the boards read about 0.3 V and
   -1.5 A: offsets, not measurements.
6. **Carrier phase and dead time at the pins.** Verified in the timer
   registers only.

## 6. Power stage

- No image built today contains gate-start code (checked on every ELF by
  `scripts/build.ps1`, and read back on the boards: `OENR=0`).
- The firmware starts in Idle; `shield.power.stop(ALL)` is the first action.
- Power operation would additionally need: ten registered boards, the
  ten-board build with `MMC_POWER_STAGE_ENABLE=1`, a calibration measured on
  each board, every capacitor inside the precharge window, and the
  arm-then-start sequence on SM1.
- The tools, environments and deployment guide for that are in
  `MMC_10_BOARDS_CONSENSUS.md` (prepared after the V4 session; not run on
  hardware). The unresolved points of section 5 still apply.

## 7. What the two boards showed and cannot show

Showed: SYNC reception on SM2, RS485 exchange SM1 <-> SM2 with CRC and
sequence checks, discovery, loss detection and recovery, control-step and
reception timing on these two boards, the Consensus computation with one real
and one virtual neighbour, the PS-PWM timer configuration.

Cannot show: timing or signal integrity of a ten-node bus, capacitor
balancing, or any behaviour of the power circuit.
