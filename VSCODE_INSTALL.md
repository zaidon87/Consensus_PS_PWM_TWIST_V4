# MMC — VS Code programming tasks (Windows)

This add-on is for `Consensus_PS_PWM_TWIST_V4-mmc-10-boards-consensus`. It also works with the supplied `MMC_10_boards_consensus.zip` source layout. It does not replace or modify the embedded firmware or Python scripts.

## Install

1. Install VS Code and the PlatformIO IDE extension. Open the existing MMC project folder (the folder containing `platformio.ini`) and let PlatformIO finish initializing. Obtain the OwnTech-compatible `mcumgr.exe` separately.
2. The tasks are already included in this repository at `.vscode/tasks.json`. Open the project as a trusted workspace only if you trust the source.
3. Press **Ctrl+Shift+P**, select **Tasks: Run Task**, and type `MMC`. Run **00 Install pyserial**, then **01 PlatformIO version**. The tasks use `%USERPROFILE%\.platformio\penv\Scripts\python.exe`; adjust the command in tasks.json if PlatformIO was installed at another location.

## Program the modules

Keep the main DC link disconnected. Connect one intended board by USB at a time; follow the laboratory-approved isolation and auxiliary-supply procedure.

1. Run **02 List boards**. SM1 and SM2 are already assigned in the supplied registry; verify their actual UIDs. Run **03 Register board UID** for each unregistered board, selecting its module number. Do not register a different board under an existing identity.
2. Run **04 Enter measured calibration** for each board, using its measured V_HIGH and I2_LOW gain and offset, method and operator. This task records measurements; it does not perform calibration.
3. Select **MMC | SM01 (Master) | Build** (or the matching SM02–SM10 Follower task), or **05 Build all 10 boards** after all required records are present.
4. Select the corresponding **Upload (one boot)** task. Enter the actual mcumgr.exe path and laboratory loading approval when prompted. The existing bench_flash.py checks identity, calibration and the verified image. This is a temporary image and may revert at the next restart.
5. Select the matching **Monitor (read status)** task. It sends `u,s,r,t` using bench_console.py at 115200 baud and exits. Close other serial monitors first. It is not a continuous waveform acquisition.
6. Repeat for each board. Use **Upload permanent (approved only)** only with explicit laboratory approval and an established recovery procedure. After any registry/calibration change, rebuild the affected images before loading.

## Important

- Use **Tasks: Run Task**, not the generic PlatformIO Upload button. These are native VS Code tasks invoking the existing guarded scripts; they do not customize the PlatformIO Project Tasks tree.
- This add-on intentionally does not include an energize/start task. For hardware commissioning and operation, use the project's README and HARDWARE_SETUP with the laboratory team.
- No fabricated board UIDs or calibration data are included. `mcumgr.exe` and compiled binaries are not included.
- The task definitions were checked against the supplied scripts' command-line arguments. VS Code execution, compilation, flashing and powered hardware were not tested in this environment.
