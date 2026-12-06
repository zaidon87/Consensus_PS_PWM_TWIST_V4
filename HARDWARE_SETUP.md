# Hardware setup — 10-board MMC

## 1. Firmware target

- Board: OwnTech TWIST V1.4.2; SPIN target `spin@1_2_0`.
- Upper arm: SM1–SM5.
- Lower arm: SM6–SM10.
- SM1: RS485 and hardware SYNC master. SM2–SM10: followers.
- Active PWM leg: LEG2.
- USB serial console: 115200 baud.

![Logical module assignment and carrier phases](images/consensus_rings.svg)

*Module assignment and carrier phases from the firmware. This is not a wiring diagram.*

## 2. Configured signals

| Function | Firmware / device-tree assignment |
|---|---|
| RS485 TX / RX | PC10 / PC11 (USART3) |
| SYNC output | PB1 (SM1) |
| SYNC input | PB2 (SM2–SM10) |
| PWM | LEG2, HRTIM timer C, SPIN pins 2 / 4 |
| Capacitor voltage input | V_HIGH |
| Current input | I2_LOW |
| Arm current in firmware | -I2_LOW |

Source: `zephyr/boards/shields/twist/twist_v1_4_2.overlay`, `src/pspwm.cpp` and `src/measurements.cpp`.

## 3. Prepare the boards

1. Keep the DC link disconnected during programming.
2. Connect one board to the PC by USB.
3. Register its module number and enter its measured calibration.
4. Build and load its corresponding firmware image.

See [README.md](README.md) for commands.

SM1 and SM2 are registered in `include/boards.hpp`. SM3–SM10 still require registration. All ten boards require measured calibration.

## 4. DC supplies and oscilloscope

Reference: [Ayoub-Farah / Hackathon Lille / CVB_dencentralized — hardware setup](https://github.com/Ayoub-Farah/Hackathon_Lille_Code/blob/37d9f3e900585040bab1e5fe122f7f0de4e4b60a/src/README.md).

### Equipment and connection points

| Equipment | Reference arrangement / project application |
|---|---|
| Main DC supply | 48 V / 5 A supply specified in the Lille equipment list. The current-limit setting for this MMC must be approved separately; 5 A is the source rating, not a startup setting. |
| Auxiliary supplies | Independent 6 V DC supply for each TWIST, connected to its 6 V and DGND pins. The Lille tutorial specifies capacity above 0.5 A and external auxiliary operation with the feeder disconnected. Confirm isolation, board revision and USB compatibility before connecting. |
| Communication | RJ45 cables for board communication; use the approved ten-node RS485/SYNC wiring. |
| Oscilloscope | PicoScope 4444 or suitable differential measuring equipment. |
| Voltage measurement | Differential voltage adapters/probes. |
| Current measurement | Current probe on the selected arm conductor. |

The Lille document describes a five-module stack with LEG1 and a separate central controller. This project has two five-module arms, SM1 as master and **LEG2** active (`src/pspwm.cpp`). Do not copy the LEG1 power wiring or its controller arrangement directly. The DC supply must connect to the approved DC-link terminals of the complete MMC, not directly to individual capacitor terminals. No PCB modification is prescribed here.

### Oscilloscope measurements

| Quantity | Measurement points |
|---|---|
| Individual capacitor voltage | Differential measurement across VHIGH and local GND of the selected TWIST. |
| Upper/lower arm current | Current probe around one conductor of the selected arm. |
| Upper/lower arm voltage | Differential measurement across the two ends of the selected arm. |

These are the stack measurements specified in the Lille tutorial, applied to the two-arm topology. Select the probe ratings and acquisition settings for the actual circuit and measurement objective. Do not join floating module grounds with oscilloscope ground clips; use appropriately rated differential/isolated measurements. Connect instruments with supplies off and capacitors discharged.

- [Lille reference: DC and stack connections](https://github.com/user-attachments/assets/ae3bf984-800b-426d-9439-370ea5f45de4)
- [Lille reference: voltage and current probe arrangement](https://github.com/user-attachments/assets/2417675d-3c91-4788-a488-e856fa2a799a)

The linked figures are original single-stack reference illustrations, not wiring diagrams approved for this ten-board LEG2 project. The exact full-phase DC-link wiring, isolation and measurement layout must be confirmed by the laboratory team.

## 5. Operation

The ten-board powered assembly has not been validated. Use the approved laboratory wiring and commissioning procedure before energizing. Do not bypass identity, calibration, communication or protection interlocks.
