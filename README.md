# MMC — 10 TWIST boards | Neighbour Consensus + PS-PWM

Single-phase modular multilevel converter (MMC), five submodules per arm.
One OwnTech TWIST V1.4.2 + SPIN controller per submodule. SM1 provides the
50 Hz open-loop reference, RS485 communication master and hardware SYNC.
Every module computes its own capacitor-balancing duty correction using its
local capacitor voltage, its two logical ring neighbours and its local arm
current. No external central controller or P/Q outer loop is required.

![Single-phase MMC Circuit 4 electrical topology](images/mmc_architecture.svg)

*Figure 1 — Simplified power circuit redrawn from the original Simulink model (`system_32993`, arm subsystems `system_33002` and `system_34614`). The model contains two 2 mF split-link capacitor blocks, a 15 Ω load and two 20 mH / 0.2 Ω arm branches. This figure is not a final hardware wiring diagram.*

[Original Circuit 4 reference schematic (Ayoub-Farah/MMC)](https://github.com/Ayoub-Farah/MMC/blob/7c7d246efcb57bcfc83f53e415ac77119ef8c582/MMC_documentation/phase_openloop_CVB_test_tutorial.md). The reference tutorial uses LEG1; this firmware uses LEG2.

## 1. Project structure

```text
src/                 Embedded application, control, PWM, RS485, sensors, protection
include/             Module identity, calibration and application settings
lib/mmc_core/        Consensus algorithm, parameters, protocol and node control
owntech/boards/      PlatformIO SPIN board definition
zephyr/              Board/shield configuration and OwnTech drivers
scripts/
  bench_register.py  Register boards and measured sensor calibration
  bench_build.py     Build and verify board-specific firmware
  bench_flash.py     Load firmware using MCUboot
  bench_common.py    Shared deployment helpers
platformio.ini       Ten operational build environments
images/              Technical illustrations (SVG)
HARDWARE_SETUP.md    Hardware connections and commissioning prerequisites
LICENSE              Original license
```

## 2. MMC configuration

| Parameter | Value |
|---|---|
| Topology | Single-phase, 5 upper + 5 lower submodules |
| DC link (nominal) | 48 V |
| Capacitor voltage (nominal) | 9.6 V |
| Capacitance per submodule | 1868.4 µF |
| Load | 15 Ω |
| Reference | 50 Hz, open loop, M = 0.9 |
| Carrier | 200 kHz, PS-PWM |
| Control period | 400 µs |
| Maximum duty | 0.95 |
| Consensus voltage deadband | 0.1 V |
| Communication | RS485 at 10.625 Mbaud + hardware SYNC |
| Power leg | LEG2 |

Upper logical ring: SM1 – SM2 – SM3 – SM4 – SM5 – SM1.  
Lower logical ring: SM6 – SM7 – SM8 – SM9 – SM10 – SM6.

![Two independent logical neighbour rings](images/consensus_rings.svg)

*Logical graph only, not a physical wiring diagram. Each module has exactly two neighbours within its own arm.*

| Upper | Carrier phase | Lower | Carrier phase |
|---|---:|---|---:|
| SM1 (Master) | 0° | SM6 | 36° |
| SM2 | 72° | SM7 | 108° |
| SM3 | 144° | SM8 | 180° |
| SM4 | 216° | SM9 | 252° |
| SM5 | 288° | SM10 | 324° |

![Local neighbour-Consensus and PS-PWM control](images/local_consensus_control.svg)

*Figure 2 — Local duty correction from the two neighbour voltages, local voltage and signed arm current; the hardware duty limit and gate interlock are separate.*

## 3. Install the software (Windows)

![Installation and deployment sequence](images/deployment_workflow.svg)

*Figure 3 — Follow these steps in order; board registration and calibration precede the build.*

Install Git, Visual Studio Code and its PlatformIO IDE extension (PlatformIO
Core 6.x). The STM32 platform is pinned to ststm32@19.0.0; PlatformIO installs
the required Zephyr/GCC packages. Obtain the OwnTech-compatible mcumgr.exe
from the OwnTech core distribution (not included here).

Open PowerShell:

```powershell
git clone --branch Consensus_PS_PWM_TWIST_V4-mmc-10-boards-consensus --single-branch https://github.com/zaidon87/Consensus_PS_PWM_TWIST_V4.git C:\MMC10
cd C:\MMC10
$py = "$env:USERPROFILE\.platformio\penv\Scripts\python.exe"
& $py -m pip install pyserial
& $py -m platformio --version
$mcumgr = "C:\path\to\mcumgr.exe"  # Replace with the actual location
```

Open C:\MMC10 as the project folder in VS Code. Use the PlatformIO Python
for every command below. Do not use the generic PlatformIO Upload button:
use the board-specific guarded MCUboot loader.

## 4. Connect and register the boards

Keep the DC link disconnected during programming. Consult
[HARDWARE_SETUP.md](HARDWARE_SETUP.md) for the approved wiring requirements.

Connect each board individually over USB. SM1 and SM2 are already assigned;
SM3–SM10 must be registered. Check the registry, then plug in only the
unregistered board intended for each module:

```powershell
& $py scripts/bench_register.py list
& $py scripts/bench_register.py uid --module 3
```

Repeat the registration command with module numbers 4 through 10, one physical
board at a time. Use --replace only when deliberately replacing an assigned
board. Registry: include/boards.hpp.

## 5. Enter the measured sensor calibration

Each board requires its own measured V_HIGH and I2_LOW gain and offset
(value = gain × raw + offset). I2_LOW is positive leaving VLOW2; the firmware
uses i_arm = -I2_LOW. Verify this convention and measure the coefficients
using the approved laboratory calibration procedure.

```powershell
# Syntax only: substitute the four measured numerical coefficients and actual method/operator.
& $py scripts/bench_register.py calibration --module 3 --v-high <gain> <offset> --i2-low <gain> <offset> --method "<method>" --operator "<name>"
& $py scripts/bench_register.py list
```

Repeat for SM1–SM10. Do not enter guessed values. The registration script
records the coefficients in include/boards.hpp and the calibration record in
bench/board_log.md. All ten must be registered and calibrated before the
operational build can succeed.

## 6. Build the MMC firmware

```powershell
& $py scripts/bench_build.py --stage consensus
```

The script compiles and verifies all ten images. To build just one registered
and calibrated module, add --modules 3 (or the required module number).
Environments: bench_consensus_sm1 through bench_consensus_sm10.
Generated images: build_logs/bench_consensus_smN/firmware.mcuboot.bin.
These directories are generated locally, not supplied as stale binaries.

## 7. Load the firmware on each board

Use the approved laboratory deployment procedure, with the DC link
disconnected. Connect the intended registered board by USB and substitute
the actual approval reference. Example for SM1:

```powershell
& $py scripts/bench_flash.py --module 1 --stage consensus --mcumgr $mcumgr --execute --approval-ref "<approved by, date>"
```

Repeat for module numbers 2 through 10. The loader verifies the board identity,
image, calibration and role. By default, MCUboot loads an unconfirmed image
that reverts on restart; maintain the approved auxiliary-power arrangement
if moving USB between modules. Persistent loading (--permanent) requires
explicit authorization and an established recovery procedure.

```powershell
& $py scripts/bench_flash.py --status
```

## 8. Operate the MMC

Use the SM1 USB console at 115200 baud. Before energization, the laboratory
team must approve the complete wiring, ten-node RS485 termination, isolation,
auxiliary supply/USB compatibility, current polarity and measured sensor
calibration. The ten-board powered configuration has not been commissioned.

| Key | Action |
|---|---|
| u | Firmware configuration and power-stage status |
| s | System status, communication, faults and measurements |
| r | Carrier configuration |
| t | Control timing |
| a | Arm (only if all startup conditions are satisfied) |
| p | Start after successful arming |
| i | Stop |
| c | Clear latched fault only after resolving its cause |

All ten modules must run the same Consensus-enabled configuration. Do not
bypass the firmware interlocks or substitute unverified calibration values.
Follow the laboratory's physical isolation, shutdown and capacitor-discharge
procedures. See [HARDWARE_SETUP.md](HARDWARE_SETUP.md) for operating limits.

## Source and license

The original embedded C/C++ control code, board registry, communication,
PWM, protection, OwnTech/Zephyr source and four deployment scripts are
retained unchanged. OwnTech infrastructure derives from
Ayoub-Farah/Hackathon_Lille_Code (CVB_dencentralized, 37d9f3e); TWIST V1.4.2
shield files derive from Ayoub-Farah/MMC (7c7d246). Local SYNC/HRTIM and
MCUboot changes are retained. The mathematical reference is
zaidon87/MMC_phase_hackathon_circuit4_HAAS_Consensus1 (a73f463).
See the original [license](LICENSE). The previous complete research archive
remains available in commit [2705334](../../commit/270533455742f1b784780e7cebee233e3be17d62).
