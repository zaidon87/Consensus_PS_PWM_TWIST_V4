# Hardware files in use

No hardware design file is stored here; this folder records which hardware
descriptions the firmware is built against.

| Item | File | Origin |
|---|---|---|
| MCU board | `owntech/boards/spin.json`, board `spin@1_2_0` | `Hackathon_Lille_Code@37d9f3e` |
| Shield | `zephyr/boards/shields/twist/twist_v1_4_2.overlay` and `.conf` | identical to `Ayoub-Farah/MMC@7c7d246` |
| SYNC pins | SCOUT PB1, SCIN PB2 | overlay; driver patched locally for V1.4.2 |
| RS485 | USART3 PC10/PC11, DE PB14 | overlay and `Rs485.cpp` |
| PWM leg | LEG2: pins 2/4, capacitor switch pin 56, current sensor pin 25 | overlay |

Board identities, connections and the open electrical questions are in
`HARDWARE_SETUP.md` at the project root. The PCB revision and the SPIN
version of the two boards have not been confirmed by inspection.
