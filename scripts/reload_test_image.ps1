# Replace a running, unconfirmed test image by another test image.
#
# flash_test_image.py only uploads when slot 0 holds the preserved original
# firmware. When a test image is running, this wrapper first returns the board
# to the original firmware (bootloader entry, then a reset: MCUboot reverts an
# unconfirmed image), then calls flash_test_image.py normally. Every check of
# flash_test_image.py still applies. Nothing is confirmed.
#
#   powershell -ExecutionPolicy Bypass -File scripts\reload_test_image.ps1 `
#       -Board SM1 -Environment comm2_master -Mcumgr <path> -ApprovalRef "..."
param(
    [Parameter(Mandatory)][ValidateSet("SM1", "SM2")][string]$Board,
    [Parameter(Mandatory)][string]$Environment,
    [Parameter(Mandatory)][string]$Mcumgr,
    [Parameter(Mandatory)][string]$ApprovalRef
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$python = Join-Path $env:USERPROFILE ".platformio\penv\Scripts\python.exe"
$flash = Join-Path $root "scripts\flash_test_image.py"
$serial = @{ SM1 = "423250070032002C"; SM2 = "423250070032003B" }[$Board]

function Get-Port {
    $dev = Get-PnpDevice -PresentOnly -Class Ports -ErrorAction SilentlyContinue |
        Where-Object { (Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_Parent -ErrorAction SilentlyContinue).Data -like "*$serial" }
    if (@($dev).Count -ne 1) { throw "$Board : expected exactly one serial port" }
    if ($dev.FriendlyName -notmatch '\((COM\d+)\)') { throw "$Board : no COM port name" }
    $matches[1]
}

function Invoke-Flash {
    $out = & $python $flash --board $Board --environment $Environment --mcumgr $Mcumgr --execute --approval-ref $ApprovalRef
    $script:flashExit = $LASTEXITCODE
    foreach ($line in $out) {
        if ($line -match '"event": "([^"]+)"') {
            $event = $matches[1]
            if ($line -match '"reason": "([^"]+)"') { "$event : $($matches[1])" }
            elseif ($line -match '"slots": (.*)\}$') { "$event $($matches[1])" }
            elseif ($line -match '"embedded_digest": "([^"]+)"') { "$event digest=$($matches[1])" }
            else { $event }
        } else { $line }
    }
}

Invoke-Flash
if ($flashExit -ne 0) {
    "--- returning $Board to the original firmware (MCUboot revert) ---"
    $port = Get-Port
    $conn = "dev=$port,baud=115200,mtu=128"
    & $Mcumgr --conntype serial --connstring $conn -t 4 -r 3 image list
    if ($LASTEXITCODE -ne 0) { throw "$Board : not in the MCUboot serial recovery; restart the board by hand" }
    & $Mcumgr --conntype serial --connstring $conn -t 4 -r 3 reset
    Start-Sleep -Seconds 30
    Invoke-Flash
    if ($flashExit -ne 0) { throw "$Board : upload failed (exit $flashExit)" }
}
"$Board : $Environment running as a test image"
