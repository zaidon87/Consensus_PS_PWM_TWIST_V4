# Hardware setup — 10-board MMC

## Boards and connections

- Ten OwnTech TWIST V1.4.2 + SPIN modules. The firmware targets spin@1_2_0;
  verify the physical SPIN revision before deployment.
- Upper arm: SM1–SM5. Lower arm: SM6–SM10. SM1 is the communication/SYNC master.
- The logical neighbour rings operate over a shared RJ45 RS485 bus. Use the
  approved ten-node cable, pinout and termination design; do not assume a
  two-node cable arrangement establishes ten-node compatibility.
- The original power circuit uses LEG2 (VLOW2/GND), VLOW1 open, arm inductors,
  protection diodes, DC bus capacitors and the 15 Ω load. Each module has
  1868.4 µF across VHIGH/GND.
- The original design specifies a 6 V auxiliary supply per board, feeder
  disconnected. Confirm appropriate isolation and compatibility with USB
  before connecting supplies, PC or power terminals.
- Program the boards individually by USB with the DC link disconnected.
  Refer to [README.md](README.md) for software installation and loading.

This is a hardware configuration summary, not a complete electrical schematic.
Use the approved laboratory schematic and commissioning procedure.

![Ten-node RS485 and hardware SYNC communication](images/rs485_sync_network.svg)

*Figure 1 — Shared communication path and SM1 master role. The diagram does not specify RJ45 pinout, termination or isolation.*

## Hardware signal assignments

![TWIST V1.4.2 and SPIN functional interfaces](images/twist_interfaces.svg)

*Figure 2 — Functional interface diagram based on the firmware and device tree, not the physical connector placement.*

| Signal | Pin / channel |
|---|---|
| RS485 TX/RX | PC10 / PC11 (USART3) |
| RS485 driver enable | PB14 |
| SYNC output, SM1 | PB1 (HRTIM SCOUT) |
| SYNC input, SM2–SM10 | PB2 (HRTIM SCIN) |
| PWM | LEG2, HRTIM timer C, SPIN pins 2 / 4 |
| Capacitor switch / current sensor | Pins 56 / 25 |
| Capacitor voltage | V_HIGH |
| Arm current | -I2_LOW |

## Module registry

| Module | Role | Registered UID word 0 |
|---|---|---|
| SM1 | Upper arm, master | 0032002C |
| SM2 | Upper arm, follower | 0032003B |
| SM3–SM5 | Upper arm, followers | Assign individually |
| SM6–SM10 | Lower arm, followers | Assign individually |

No board has established sensor calibration in the supplied registry.
Register SM3–SM10 and measure the calibration of all ten boards before
building the operational firmware.

## Firmware limits and operating prerequisites

| Parameter | Setting |
|---|---:|
| Nominal DC link | 48 V |
| Nominal capacitor voltage | 9.6 V |
| Start capacitor-voltage window | 2.5–12.5 V |
| Running overvoltage threshold | 15 V |
| Running undervoltage threshold | 2 V |
| Current protection limit | 8 A |
| PWM duty limit | 0.95 |
| Configured dead time | approximately 200 ns |

Do not energize until the responsible laboratory team has approved the complete
power circuit and startup procedure, including precharge and resonance risks.
The ten-board powered setup has not been commissioned. Confirm the current
sensor sign, measured calibration, ten-node communication, carrier phase/dead
time at the pins and supply isolation/USB compatibility. The firmware blocks
operation on identity mismatch, missing calibration or unsatisfied startup
conditions; retain all protections.
