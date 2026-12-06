# Simulation versus embedded implementation

> Written for V3. It applies unchanged to V4 (same control law, parameters and
> architecture), with one exception: the HRTIM driver `hrtim.c` now carries a
> local patch for the SYNC output (`CHANGELOG.md`).

Every difference between the MATLAB/Simulink reference and the V3 firmware.
None of them changes the control law; none was introduced silently.

## 1. Values kept identical

| Quantity | Reference | V3 |
|---|---|---|
| Consensus gain k_v | 0.2 | 0.2 |
| Voltage deadband | 0.1 V | 0.1 V |
| Current scale Iscale | 1.0 A | 1.0 A |
| Direction function | `tanh` | `tanhf` (exact library function) |
| Saturation | 0..1 | 0..1 |
| Modules | 2 arms x 5 | 2 arms x 5 |
| Fundamental | 50 Hz | 50 Hz |
| Modulation index | `m = 1` | 1.0 by default; 0.9 in the bench environments (`MMC_MODULATION_PERMILLE`) |
| Switching frequency | 200 kHz (`twist_parameters.m`) | 200 kHz |
| Dead time | 200 ns | 200 ns |
| Data sampling | 20 kHz | 20 kHz (ADC decimation 10) |
| VDC, L_arm, R, C_m, C_bus | 48 V, 20 mH, 15 ohm, 1868.4 uF, 4400 uF | recorded in `params.hpp` (plant values, not used by the firmware) |

Note on the parameter file: the line `m = 1;034;` evaluates to `m = 1` in
MATLAB (the `034;` is a separate statement). V3 uses 1.0.

## 2. Differences

| # | Topic | Simulation | Embedded V3 | Why |
|---|---|---|---|---|
| 1 | Control period | `f_control` = 10 kHz (100 us) | 400 us (2.5 kHz) | Project requirement; one RS485 round of ten boards must fit in a period |
| 2 | Arithmetic | double precision | single precision (`float`, FPU) | MCU. Measured difference on 48 917 MATLAB vectors: at most 1.8e-7 in duty |
| 3 | Neighbour voltages | continuous signals, same instant | sampled once per period, sent as 12-bit codes (39.07 mV per step, 0..160 V), used one period later | RS485 transport |
| 4 | Deadband on quantised values | error is continuous | error is a multiple of 19.54 mV; the deadband therefore acts at abs(error) <= 97.7 mV (5 steps), next value 117.2 mV | Consequence of #3. Float and double take the same branch for every quantised value (tested) |
| 5 | Own capacitor voltage | exact | the module uses its own value as it appears in its frame (quantised), so that every module computes on the same round snapshot | Coherent snapshot |
| 6 | Arm current | arm current signal | each module measures its own `-I2_LOW`, 12-bit over +/-10 A (4.88 mA per step) | Decentralised: local current only. Sensor sign not yet verified |
| 7 | Reference | sine block | SM1 generates `sin(2*pi*50*t)` in steps of 400 us (7.2 deg per step) and broadcasts it as a signed 16-bit code; every module derives its arm reference `0.5(1 -/+ s)` | Common reference over the bus |
| 8 | Carrier | PWM Generator block, phase from parameter file | HRTIM, centre-aligned carrier ("UpDwn"), phase by timer reset offset | Hardware timer. Carrier shape of the Simulink block not compared |
| 9 | Carrier phases | per-module phase | upper arm 0/72/144/216/288 deg, lower arm 36/108/180/252/324 deg | As specified for this task |
| 10 | Delay | none | one control period between measurement and use, plus PWM update at the next carrier period | Sampled system |
| 11 | Solver step | 0.5 us | not applicable | - |
| 12 | Sensors | ideal | uncalibrated on our two boards (OwnTech default conversion) | Calibration not yet measured |
| 13 | Protections | none in the control function | invalid input rejected, over-voltage 15 V, over-current 8 A, precharge window 2.5..12.5 V (6..12.5 V up to V4), watchdogs | Embedded safety; thresholds are provisional bench values |

## 3. Communication budget (calculated, not measured)

Frame: 16 bytes, 8N1 -> 160 bits, plus driver-enable lead-in and lead-out
(2 x 31 sample times).

| RS485 option | Frame time | Two boards | Ten boards | Period |
|---|---|---|---|---|
| 10.625 Mbaud (default) | 15.4 us | 66 us | 270 us | 400 us |
| 21.25 Mbaud (`SPEED_20M`) | 7.9 us | 51 us | 194 us | 400 us |

Round = 25 us guard after the control tick + one frame per board + 10 us
allowed per reply for interrupt entry, CRC and transmit start. The 10 us
figure is an engineering estimate. The firmware measures the real values
with the DWT counter (console command `t`): control step, receive interrupt,
tick-to-first-frame and tick-to-last-frame. Two boards give the per-reply
turnaround of these two boards; they do not validate a ten-node bus.

Margin to check on hardware: the control step of a Follower must end before
the first frame of the round arrives (guard 25 us + frame 15.4 us after the
tick), because the receive interrupt preempts the control interrupt.

## 4. Two-board diagnostic mode

SM3..SM10 are virtual. Their capacitor voltage is a deterministic triangular
wave around the nominal 9.6 V code: 246 +/- 8 codes (about +/-0.31 V), period
250 control periods (100 ms), shifted by 25 periods per module id, computed
from the round sequence number so that both boards obtain the same values.
Their current is 0 A. They exist only inside each board: they are never
transmitted, never answer a discovery poll, and are filled in only when the
physical round is complete. Optional builds (`diag2i_*`) replace the measured
arm current by a virtual one, 2 A x sine reference, to make the correction
visible without a power circuit.
