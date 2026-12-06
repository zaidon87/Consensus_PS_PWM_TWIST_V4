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

Primary hardware reference: [Ana Haas — full single-phase MMC educational prototype](https://github.com/analuhaas/examples/blob/a38698c44d977352fddeb0f5e667bc55b1958719/MMC/Educational_prototype/phase_NLM_with_cvb/README.md#phase-setup). The power circuit reference is the full phase, not the single-arm CVB stack.

### Reference hardware

![Ana's full-phase circuit — original NLM prototype](https://github.com/analuhaas/examples/blob/a38698c44d977352fddeb0f5e667bc55b1958719/MMC/Educational_prototype/phase_NLM_with_cvb/figures/MMC_phase_electrical_circuit.png?raw=true)

*Original circuit from Ana's documentation. This is a topology reference, not an approved LEG2 wiring drawing.*

[Detailed hardware connection diagram](https://github.com/analuhaas/examples/blob/a38698c44d977352fddeb0f5e667bc55b1958719/MMC/Educational_prototype/phase_NLM_with_cvb/figures/MMC_phase_experimental_electrical_circuit.png) · [Photograph of the experimental setup](https://github.com/analuhaas/examples/blob/a38698c44d977352fddeb0f5e667bc55b1958719/MMC/Educational_prototype/phase_NLM_with_cvb/figures/MMC_phase_setup.png)

| Equipment | Project design / reference |
|---|---|
| TWIST + SPIN | 10 modules, five per arm; SM1 is master |
| DC link | 48 V nominal total in our model; Ana lists two 48 V-rated sources. Do not interpret that equipment rating as a 96 V link setting. |
| DC-link capacitors and protection diodes | Split DC-link and protection arrangement from Ana's circuit |
| Arm inductors | 20 mH each in our model; Ana's educational prototype lists about 30 mH |
| Load | 15 ohms in both references |
| Module capacitance | 1868.4 µF in our model; Ana's educational prototype uses approximately 1300 µF total |
| Auxiliary power | 6 V per module at the 6 V and DGND pins. Ana's shared per-stack supply arrangement requires the documented board hardware modifications and verified isolation. Do not parallel unmodified floating modules' supplies. |
| Oscilloscope | PicoScope or equivalent; differential voltage probes and current probes |
| Communication | RS485 and hardware SYNC; RJ45 cabling according to verified board wiring |

Model values are from `lib/mmc_core/include/mmc/params.hpp`. They are not measured component values or commissioning settings.

### Adaptation to Consensus PS-PWM

Ana's NLM tutorial uses LEG1 / VLOW1. Our firmware and [Ayoub's Consensus_PWM implementation](https://github.com/Ayoub-Farah/Hackathon_Lille_Code/blob/bd602a4a73b1d15c33e8102eabc16d32319af807/src/main.cpp) use LEG2 / VLOW2, PWMC, I2_LOW and -I2_LOW as arm current. PWMA remains the synchronization reference.

Retain Ana's full-phase topology, but the power-terminal orientation, auxiliary supply isolation, PCB modification compatibility with TWIST V1.4.2, precharge circuit and protection settings must be confirmed for LEG2 before energizing. Our SM1 replaces the separate supervisor in Ana's reference. Do not copy the LEG1 connection drawing literally.

### Oscilloscope measurements

| Quantity | Measurement points |
|---|---|
| Capacitor voltage | Across VHIGH and local GND of each selected module, using differential measurement |
| Upper and lower arm voltages | Across the respective stack ends, using differential measurement |
| Upper and lower arm currents | Current probe on one conductor of the respective arm |
| Phase voltage | Across the load terminals, using differential measurement |
| Phase current | Current probe on one load conductor |

Use suitably rated differential/isolated probes; never join floating module grounds through oscilloscope ground clips. Connect instruments only with supplies off and capacitors discharged. Select acquisition settings for the 200 kHz PS-PWM and 50 Hz fundamental; Ana's NLM settings are not automatically applicable.

## 5. Operation

The ten-board powered assembly has not been validated. Use the approved laboratory wiring and commissioning procedure before energizing. Do not bypass identity, calibration, communication or protection interlocks.
