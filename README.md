# MMC — 10 TWIST boards | Neighbour Consensus + PS-PWM

Single-phase modular multilevel converter (MMC), five submodules per arm.
The firmware targets one OwnTech TWIST V1.4.2 + SPIN controller per submodule. SM1 provides the
50 Hz open-loop reference, RS485 communication master and hardware SYNC.
Every module computes its own capacitor-balancing duty correction using its
local capacitor voltage, its two logical ring neighbours and its local arm
current. No external central controller or P/Q outer loop is required.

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
  bench_console.py   Read board status and send console commands
  bench_common.py    Shared deployment helpers
platformio.ini       Ten operational build environments
images/              Technical illustrations (SVG)
HARDWARE_SETUP.md    Hardware connections and commissioning prerequisites
LICENSE              Original license
```

## 2. MMC configuration (firmware settings)

| Parameter | Value |
|---|---|
| Topology | Single-phase, 5 upper + 5 lower submodules |
| DC link (model nominal) | 48 V |
| Capacitor voltage (model nominal) | 9.6 V |
| Reference | 50 Hz, open loop, M = 0.9 |
| Carrier | 200 kHz, PS-PWM |
| Control period | 400 µs |
| Maximum duty | 0.95 |
| Consensus voltage deadband | 0.1 V |
| Communication | RS485 at 10.625 Mbaud + hardware SYNC |
| Power leg | LEG2 |

### Master and followers

![SM1 master and SM2–SM10 followers](images/master_followers.svg)

*Functional communication diagram. Not a physical wiring schematic.*

| Function | SM1 (Master) | SM2–SM10 (Followers) |
|---|---|---|
| 50 Hz reference generation | Yes | — |
| Hardware SYNC | Output | Input |
| RS485 role | Master | Follower |
| Local Consensus balancing | Yes | Yes |
| PS-PWM | Yes | Yes |
| Voltage and current measurements | Yes | Yes |

All boards use the same source code (`src/main.cpp`). The module-specific build environment in `platformio.ini` selects the module ID and role. Each firmware image has its own registered UID, sensor calibration and carrier phase.

Upper logical ring: SM1 – SM2 – SM3 – SM4 – SM5 – SM1.  
Lower logical ring: SM6 – SM7 – SM8 – SM9 – SM10 – SM6.

![Two independent logical neighbour rings](images/consensus_rings.svg)

*Figure 1 — Logical neighbour rings and configured carrier phases, directly from consensus.hpp. Not physical wiring.*

| Upper | Carrier phase | Lower | Carrier phase |
|---|---:|---|---:|
| SM1 (Master) | 0° | SM6 | 36° |
| SM2 | 72° | SM7 | 108° |
| SM3 | 144° | SM8 | 180° |
| SM4 | 216° | SM9 | 252° |
| SM5 | 288° | SM10 | 324° |

## 3. Install the software (Windows)

**VS Code graphical task menu:** Follow [VSCODE_INSTALL.md](VSCODE_INSTALL.md) to register, calibrate, build, upload and monitor each board using the included `.vscode/tasks.json`. Open `Tasks: Run Task` and search `MMC`. The manual PowerShell commands below remain available.

![Installation and deployment sequence](images/deployment_workflow.svg)

*Figure 2 — Installation sequence.*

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

Keep the DC link disconnected during programming. See
[HARDWARE_SETUP.md](HARDWARE_SETUP.md) for firmware interfaces. Use the laboratory-approved wiring.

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
Environments: `bench_consensus_sm1` (Master), `bench_consensus_sm2` through `bench_consensus_sm10` (Followers). One source code, ten board-specific firmware images.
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
that reverts on restart; follow the approved programming procedure when moving USB between modules. Persistent loading (--permanent) requires
explicit authorization and an established recovery procedure.

```powershell
& $py scripts/bench_flash.py --status
```

## 8. Operate the MMC

For DC supply preparation and differential oscilloscope measurements, see [Hardware setup — DC supplies and oscilloscope](HARDWARE_SETUP.md#4-dc-supplies-and-oscilloscope), based on Ana Haas's full-phase hardware reference and Ayoub's LEG2 Consensus PWM implementation.

Use the SM1 USB console at 115200 baud. Do not energize until the laboratory team has approved the complete electrical setup and commissioning. The ten-board powered configuration has not been validated.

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

### PowerShell console (optional)

Close the Serial Monitor before using [bench_console.py](scripts/bench_console.py).
The script finds the registered board by UID.

```powershell
# Read status and configuration
& $py scripts/bench_console.py --module 1 --keys u,s
# Read carrier configuration and timing
& $py scripts/bench_console.py --module 1 --keys r,t
# Stop
& $py scripts/bench_console.py --module 1 --keys i
```

Only after approved commissioning and when all startup conditions are satisfied,
SM1 accepts arm and start with explicit permission:

```powershell
& $py scripts/bench_console.py --module 1 --keys a,p --allow-start
```

The script sends `p` in this sequence only after receiving "Armed".
Console output is saved locally in `bench/logs/`.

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
