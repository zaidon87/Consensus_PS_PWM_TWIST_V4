# Audit: V2 project and reference translations

> Written for V3. It applies unchanged to V4 (same control law, parameters and
> architecture), with one exception: the HRTIM driver `hrtim.c` now carries a
> local patch for the SYNC output (`CHANGELOG.md`).

All findings come from reading source code. Nothing in this document was
observed on hardware.

## 1. The reference: MATLAB function `hb_sm_local_ctrl_neighbor`

Extracted from the Simulink model (`MATLAB_reference/extracted/`); the ten
MATLAB Function blocks of the model hold byte-identical code.

```
err = 0.5*(Vc_prev + Vc_next) - Vc_i;      if abs(err) < 0.1, err = 0
dir = tanh(i_arm / 1.0)
m_i = min(max(m_arm + 0.2*err*dir, 0), 1)
```

Output: a continuous duty in [0, 1] for a phase-shifted PWM block. No sorting,
no ranking, no insertion count.

## 2. Ayoub's translations compared with the reference

### Branch `Consensus_PWM` (`bd602a4`, `src/main.cpp` lines 617-653)

| Item | MATLAB reference | `Consensus_PWM` | Effect |
|---|---|---|---|
| Gain k_v | 0.2 | `MMC_CONSENSUS_K_V = 0.01F` | Balancing action 20 times weaker |
| Direction term | `tanh(i)` | rational approximation `x(27+x^2)/(27+9x^2)`, clipped to +/-1 for abs(x) >= 3 | Different curve (e.g. error of about 2 % near abs(x) = 2); not the reference function |
| Control period | - | 200 us | Differs from our 400 us target |
| Carrier phases | 360/N inside an arm, lower arm offset by 180/N | `360*rank/N`, no lower-arm offset | Upper and lower carriers coincide instead of interleaving |
| Incomplete data | - | Power is applied "without requiring a complete reception window"; incomplete exchanges raise no fault | A module can modulate on missing or old neighbour values |
| Board identity | - | UID table and calibration of Ayoub's boards | Not applicable to our boards |

Same as ours and kept: V_HIGH as capacitor voltage, `-I2_LOW` as arm current,
LEG2 as PWM leg, sequential RS485 token.

### Branch `phase_hackathon_Consensus` (`d44e5aa`)

Not a translation of the reference at all: it computes a priority score with
an additional neighbour-order term (`K_NEIGHBOR_ORDER = 0.02`) and then
selects the top-N modules to insert. That is a ranking / NLM-like gate
assignment, which the reference strategy explicitly does not use.

**Conclusion:** neither branch implements our control law. V3 takes from
these repositories the hardware and communication infrastructure only.

## 3. Defects found in the local V2 project

The V2 control law itself is correct (k_v 0.2, deadband 0.1, `std::tanh`).
The defects are around it.

| # | V2 defect | Consequence | V3 correction |
|---|---|---|---|
| 1 | UID table lists Ayoub's boards (`0x0033004C`, ...) | Our boards print "Unknown board, no gate or comm startup": V2 cannot run on them | Board registry with our two UIDs; one image per board, checked at start-up |
| 2 | `calibrate()` applies Ayoub's coefficients to module ids 1 and 6 | Wrong measurements on any other PCB | No foreign coefficients; calibration is per board and marked "not established"; power stage locked without it |
| 3 | Built for TWIST V1.4.1; upstream SYNC driver uses PB6 for any other shield | On V1.4.2 the SYNC input would be configured on the CAN TX pin: Followers would never be synchronised | V1.4.2 shield files; one-line local patch selecting PB2 |
| 4 | RS485 at `SPEED_20M` = 21.25 Mbaud | 6 % above the 20 Mbps transceiver rating | Default 10.625 Mbaud; 21.25 Mbaud is an explicit option |
| 5 | Arm current taken from the frame of SM1 (upper) or SM6 (lower) | Not "local arm-current information"; a single sensor failure affects a whole arm; violates the decentralised specification | Each module uses its own current measurement |
| 6 | No frame resynchronisation; receive DMA is circular over exactly one frame | One lost or extra byte shifts every later frame permanently | Alignment checked at every control tick while the bus is idle; DMA re-armed, event counted |
| 7 | Watchdog only active while gates are on; no detection of a missing SYNC | A Follower whose SYNC stops just freezes silently | Independent watchdog thread on the kernel tick; reports tick loss in every mode |
| 8 | Follower replies from the receive interrupt even if its control task is dead | A frozen board keeps sending its last (stale) sample, and the bus looks healthy | Reply withheld unless the control tick is fresh; SM1 then sees a missing module |
| 9 | `Power` mode is broadcast even by dry-run builds; gate behaviour depends only on each board's compile-time option | Mixing builds can drive gates on some boards | Separate `DryRun` mode on the wire; `Power` only when all ten boards report power-ready; gate-start code absent from images without an unlocked power stage |
| 10 | `k_busy_wait(25)` (a kernel timing service) inside the control task, fixed length | Kernel call in the critical path; always 25 us regardless of the step duration | Guard measured with the DWT counter from the tick; only the remainder is waited |
| 11 | No virtual modules | With two boards no round is ever complete, so nothing can be exercised | Eight explicitly virtual modules, generated locally, never on the bus, reported separately |
| 12 | A start needs only `p` | Accidental start | Arm (`a`) then start (`p`) within 10 s, only on a healthy, discovered bus |
| 13 | MCUboot auto-confirmation left at the OwnTech default | A faulty image becomes permanent | Auto-confirmation disabled |
| 14 | No execution-time or latency instrumentation beyond the control step in microseconds | Communication budget cannot be measured | DWT figures: control step, receive interrupt, tick-to-first-frame, tick-to-last-frame, SM1 transmit delay |
| 15 | `std::atomic` and `<cmath>` double-precision `std::tanh` overloads | Depends on library configuration | Own lock-free wrapper; `tanhf` explicitly |

## 4. Driver audit (read in source, unmodified in V3 unless stated)

- **HRTIM** (`hrtim.c`): timer A is the phase-shift reference and cannot be
  shifted (`hrtim_phase_shift_set`); timer C resets on a master compare, so
  LEG2 can take the module phase. The Master emits one SYNC pulse per control
  period by switching PB1 to its alternate function for 1 us inside the
  control callback. A Follower enables the SYNC interrupt and its control
  task runs from that interrupt: no SYNC, no control task.
- **RS485** (`Rs485.cpp`): USART3, driver-enable in hardware, transmit DMA in
  normal mode, receive DMA circular with an interrupt every `data_size`
  bytes, registered as a zero-latency interrupt (it preempts the control
  interrupt). The driver has no framing, no error handling and no
  resynchronisation; V3 adds these outside the driver.
- **SYNC** (`SyncCommunication.cpp`): pin selection defect for V1.4.2,
  patched locally (PB2).
- **Shield** (`twist_v1_4_2.overlay`): carrier 200 kHz by default, centre
  aligned ("UpDwn"), default dead time 100 ns (V3 sets 200 ns), USART3 at
  10 625 000 baud, SCIN on PB2, SCOUT on PB1, CAN TX on PB6.
