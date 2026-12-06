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

## 4. Operation

The ten-board powered assembly has not been validated. Use the approved laboratory wiring and commissioning procedure before energizing. Do not bypass identity, calibration, communication or protection interlocks.
