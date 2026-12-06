# Reproducible build of every firmware image, with static integrity checks.
#
#   powershell -ExecutionPolicy Bypass -File scripts\build.ps1
#   powershell -ExecutionPolicy Bypass -Command "& '.\scripts\build.ps1' -Environments diag2_master,diag2_follower"
#
# BUILD ONLY: this script never uploads, never opens a serial port and never
# resets a board.
#
# The build directory is outside the project and short, because the CMake
# file-API reply names exceed the Windows path limit otherwise.
# Results: build_logs\<environment>\ (binaries, hashes, checks) and
# build_logs\build.log, build_logs\BUILD_SUMMARY.md.
param(
    [string[]]$Environments = @("diag2_master", "diag2_follower", "diag2i_master",
                                "diag2i_follower", "comm2_master", "comm2_follower",
                                "full_sm1", "full_sm2", "full_sm1_power_stage"),
    [string]$BuildDir = "G:\MMC_V4_build"
)

$ErrorActionPreference = "Stop"
$projectRoot = [IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot)).TrimEnd('\')
$BuildDir = [IO.Path]::GetFullPath($BuildDir).TrimEnd('\')
if ($BuildDir -match '\s') { throw "The build directory must not contain spaces: $BuildDir" }
$pioHome = Join-Path $env:USERPROFILE ".platformio"
$pio = Join-Path $pioHome "penv\Scripts\pio.exe"
$python = Join-Path $pioHome "penv\Scripts\python.exe"
$imgtool = Join-Path $pioHome "packages\framework-zephyr\_pio\bootloader\mcuboot\scripts\imgtool.py"
$key = Join-Path $pioHome "packages\framework-zephyr\_pio\bootloader\mcuboot\root-rsa-2048.pem"
$toolchain = Join-Path $pioHome "packages\toolchain-gccarmnoneeabi\bin"
$nm = Join-Path $toolchain "arm-none-eabi-nm.exe"
$objdump = Join-Path $toolchain "arm-none-eabi-objdump.exe"
$size = Join-Path $toolchain "arm-none-eabi-size.exe"
foreach ($tool in @($pio, $python, $imgtool, $key, $nm, $objdump, $size)) {
    if (-not (Test-Path -LiteralPath $tool)) { throw "Missing tool: $tool" }
}

# Physical boards by module id (USB serial numbers). UIDs: include\boards.hpp.
$usbSerial = @{ 1 = "423250070032002C"; 2 = "423250070032003B" }
$deployments = @{ 0 = "two-board diagnostic"; 1 = "two-node comm test"; 2 = "ten-board" }

function Get-SourceManifest {
    $files = foreach ($dir in @("src", "include", "lib", "zephyr", "owntech")) {
        Get-ChildItem -LiteralPath (Join-Path $projectRoot $dir) -Recurse -File
    }
    $files += Get-Item -LiteralPath (Join-Path $projectRoot "platformio.ini")
    $files | Sort-Object FullName | ForEach-Object {
        "$((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLower())  $($_.FullName.Substring($projectRoot.Length + 1).Replace('\', '/'))"
    }
}

# ---- 1. Build (no upload target) --------------------------------------------
$outRoot = Join-Path $projectRoot "build_logs"
New-Item -ItemType Directory -Force -Path $outRoot | Out-Null
$manifestBefore = Get-SourceManifest
$log = Join-Path $outRoot "build.log"
$envArgs = ($Environments | ForEach-Object { "-e $_" }) -join " "
$env:PLATFORMIO_BUILD_DIR = $BuildDir
& $env:ComSpec /c "`"$pio`" run -d `"$projectRoot`" $envArgs > `"$log`" 2>&1"
if ($LASTEXITCODE -ne 0) { throw "Build failed, see $log" }
$manifestAfter = Get-SourceManifest
if (Compare-Object $manifestBefore $manifestAfter) { throw "Sources changed during the build" }
$manifestAfter | Set-Content -LiteralPath (Join-Path $outRoot "source-manifest.sha256") -Encoding ASCII

$versions = @(
    "PlatformIO Core: $((& $pio --version) -join ' ')",
    "Platform: ststm32@19.0.0 (pinned in platformio.ini)",
    "Compiler: $((& (Join-Path $toolchain 'arm-none-eabi-gcc.exe') --version)[0])",
    "Python: $((& $python --version) -join ' ')"
)

# ---- 2. Collect and verify ---------------------------------------------------
$iniText = Get-Content -LiteralPath (Join-Path $projectRoot "platformio.ini") -Raw
$confirmPattern = '_img_validation|boot_write_img_confirmed|boot_set_confirmed|boot_is_img_confirmed'
$summary = @()
$failures = @()
foreach ($environment in $Environments) {
    $sectionPattern = '(?ms)^\[env:' + [regex]::Escape($environment) + '\][^\n]*\n(.*?)(?=^\[|\z)'
    $section = [regex]::Match($iniText, $sectionPattern).Groups[1].Value
    if (-not $section) { throw "Environment not found in platformio.ini: $environment" }
    $moduleId = [int]([regex]::Match($section, '-DMMC_MODULE_ID=(\d+)').Groups[1].Value)
    $deployment = [int]([regex]::Match($section, '-DMMC_DEPLOYMENT=(\d+)').Groups[1].Value)
    $powerFlag = [bool]($section -match '-DMMC_POWER_STAGE_ENABLE=1')
    $currentMatch = [regex]::Match($section, '-DMMC_DIAG_ARM_CURRENT_MA=(\d+)')
    $virtualCurrent = if ($currentMatch.Success) { [int]$currentMatch.Groups[1].Value } else { 0 }
    $isMaster = $moduleId -eq 1
    $upper = $moduleId -le 5
    $base = if ($upper) { 0 } else { 5 }
    $position = $moduleId - 1 - $base
    $phase = $position * 72 + $(if ($upper) { 0 } else { 36 })
    $prev = $base + (($position + 4) % 5) + 1
    $next = $base + (($position + 1) % 5) + 1
    $expectedRole = if ($isMaster) { "Master" } else { "Follower" }

    $build = Join-Path $BuildDir $environment
    $dest = Join-Path $outRoot $environment
    if (Test-Path -LiteralPath $dest) { Remove-Item -LiteralPath $dest -Recurse -Force }
    New-Item -ItemType Directory -Path $dest | Out-Null
    foreach ($name in @("firmware.bin", "firmware.elf", "firmware.mcuboot.bin")) {
        Copy-Item -LiteralPath (Join-Path $build $name) -Destination $dest
    }
    Copy-Item -LiteralPath (Join-Path $build "zephyr\.config") -Destination (Join-Path $dest "effective.config")

    $elf = Join-Path $dest "firmware.elf"
    $image = Join-Path $dest "firmware.mcuboot.bin"
    $config = Get-Content -LiteralPath (Join-Path $dest "effective.config")
    $symbols = & $nm -C $elf
    $disassembly = Join-Path $build "firmware.disassembly.txt"
    & $env:ComSpec /c "`"$objdump`" -d -C `"$elf`" > `"$disassembly`""

    # MCUboot signature and embedded image digest
    $verify = & $python $imgtool verify -k $key $image 2>&1 | Out-String
    $signed = [bool]($verify -match 'Image was correctly validated')
    $digest = ([regex]::Match($verify, 'Image digest:\s*([0-9a-f]{64})')).Groups[1].Value

    # MCUboot auto-confirmation must be absent from configuration and ELF
    $autoConfirmOff = [bool]($config -match '^# CONFIG_OWNTECH_MCUBOOT_AUTO_CONFIRM is not set') -and
                      -not [bool]($config -match '^CONFIG_OWNTECH_MCUBOOT_AUTO_CONFIRM=y')
    $confirmSymbols = @($symbols | Select-String -Pattern $confirmPattern).Count +
                      @(Select-String -LiteralPath $disassembly -Pattern $confirmPattern).Count
    $zeroLatency = [bool]($config -match '^CONFIG_ZERO_LATENCY_IRQS=y')
    $shield142 = [bool]($config -match '^CONFIG_SHIELD_TWIST_V1_4_2=y')

    # Role: exactly one of the two synchronisation initialisers is linked
    $hasMaster = [bool]($symbols -match 'SyncCommunication::initMaster')
    $hasSlave = [bool]($symbols -match 'SyncCommunication::initSlave')
    $role = if ($hasMaster -and -not $hasSlave) { "Master" } elseif ($hasSlave -and -not $hasMaster) { "Follower" } else { "UNDETERMINED" }

    # Protection code that must be present in every image
    $stopCalls = @(Select-String -LiteralPath $disassembly -Pattern '\sbl?\S*\s.*<PowerAPI::stop\(').Count
    $hasWatchdog = [bool]($symbols -match 'mmc::protection::.*watchdog')
    $hasTrip = [bool]($symbols -match 'mmc::protection::trip')
    $hasTanh = [bool]($symbols -match '\btanhf\b')

    # Gate-start code: must be absent unless the power stage is unlocked
    $gateStartLinked = [bool]($symbols -match 'PowerAPI::start\(')
    $powerStage = if (-not $powerFlag) { "disabled (no gate-start code)" }
                  elseif ($gateStartLinked) { "UNLOCKED" } else { "requested, LOCKED (no board calibration)" }

    $sizes = ((& $size $elf)[1] -split '\s+') | Where-Object { $_ -ne '' }
    $flashBytes = [int]$sizes[0] + [int]$sizes[1]
    $ramBytes = [int]$sizes[1] + [int]$sizes[2]

    $row = [pscustomobject]@{
        Environment       = $environment
        Module            = "SM$moduleId"
        Role              = $role
        Deployment        = $deployments[$deployment]
        Arm               = $(if ($upper) { "upper" } else { "lower" })
        PhaseDeg          = $phase
        Neighbours        = "SM$prev, SM$next"
        VirtualCurrent_mA = $virtualCurrent
        UsbSerial         = $(if ($usbSerial.ContainsKey($moduleId)) { $usbSerial[$moduleId] } else { "unassigned" })
        PowerStage        = $powerStage
        GateStartLinked   = $gateStartLinked
        SignatureVerified = $signed
        AutoConfirmOff    = $autoConfirmOff
        ConfirmCodeInElf  = $confirmSymbols
        StopCalls         = $stopCalls
        FlashBytes        = $flashBytes
        RamBytes          = $ramBytes
        EmbeddedImageHash = $digest
        McubootFileSha256 = (Get-FileHash -LiteralPath $image -Algorithm SHA256).Hash.ToLower()
    }
    $summary += $row
    $row | Format-List | Out-String | Set-Content -LiteralPath (Join-Path $dest "build-info.txt") -Encoding ASCII
    Get-ChildItem -LiteralPath $dest -File | Sort-Object Name | ForEach-Object {
        "$((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLower())  $($_.Name)"
    } | Set-Content -LiteralPath (Join-Path $dest "SHA256SUMS.txt") -Encoding ASCII

    if (-not $signed) { $failures += "${environment}: MCUboot signature not verified" }
    if (-not $autoConfirmOff) { $failures += "${environment}: auto-confirm is not disabled" }
    if ($confirmSymbols -ne 0) { $failures += "${environment}: image-confirmation code present in the ELF" }
    if (-not $zeroLatency) { $failures += "${environment}: CONFIG_ZERO_LATENCY_IRQS is not enabled (required by the OwnTech drivers)" }
    if (-not $shield142) { $failures += "${environment}: shield is not TWIST V1.4.2" }
    if ($role -ne $expectedRole) { $failures += "${environment}: role is $role, expected $expectedRole" }
    if ($gateStartLinked) { $failures += "${environment}: gate-start code present although no board has a calibration" }
    if (-not $hasTanh) { $failures += "${environment}: Consensus tanhf not linked" }
    if ($stopCalls -lt 3 -or -not $hasWatchdog -or -not $hasTrip) { $failures += "${environment}: protection code missing (stop calls=$stopCalls, watchdog=$hasWatchdog, trip=$hasTrip)" }
    if ($flashBytes + 0x200 -gt 0x37800) { $failures += "${environment}: image does not fit the MCUboot slot" }
}

$summary | Export-Csv -LiteralPath (Join-Path $outRoot "verification-summary.csv") -NoTypeInformation -Encoding UTF8

$table = @("# Build summary", "",
           "Generated by scripts/build.ps1 on $(Get-Date -Format 'yyyy-MM-dd HH:mm'). Compilation results only:",
           "**no image listed here has been loaded on a board.**", "") +
         ($versions | ForEach-Object { "- $_" }) +
         @("", "Image: ``build_logs/<environment>/firmware.mcuboot.bin`` (signed MCUboot image).", "",
           "| Environment | Module | Role | Deployment | Carrier phase | Ring neighbours | Virtual current | Board USB serial | Power stage | Flash B | RAM B | Embedded image digest | File SHA-256 |",
           "|---|---|---|---|---|---|---|---|---|---|---|---|---|")
foreach ($r in $summary) {
    $table += "| ``$($r.Environment)`` | $($r.Module) | $($r.Role) | $($r.Deployment) | $($r.PhaseDeg) deg | $($r.Neighbours) | $($r.VirtualCurrent_mA) mA | $($r.UsbSerial) | $($r.PowerStage) | $($r.FlashBytes) | $($r.RamBytes) | ``$($r.EmbeddedImageHash)`` | ``$($r.McubootFileSha256)`` |"
}
$table += @("", "Static checks applied to every image: MCUboot signature valid; MCUboot auto-confirmation",
            "absent (configuration and ELF); shield TWIST V1.4.2; role (exactly one SYNC initialiser);",
            "no ``PowerAPI::start`` (gate-start) code; ``tanhf`` linked; stop calls, watchdog and fault trip",
            "present; image fits the MCUboot slot.")
$table | Set-Content -LiteralPath (Join-Path $outRoot "BUILD_SUMMARY.md") -Encoding ASCII

$summary | Format-Table Environment, Module, Role, PowerStage, SignatureVerified, AutoConfirmOff, ConfirmCodeInElf, StopCalls, FlashBytes, RamBytes -AutoSize | Out-String -Width 240 | Write-Output
if ($failures.Count -ne 0) {
    $failures | ForEach-Object { Write-Output "FAILED CHECK: $_" }
    throw "Static build-integrity checks failed"
}
Write-Output "Sources unchanged by the build. All static build-integrity checks passed."
Write-Output "Firmware: $outRoot"
