# Builds and runs the host-side tests of lib/mmc_core with g++ inside WSL.
# No hardware is involved. Log: validation_results\host_tests.log
param([string]$Distro = 'Ubuntu-24.04')
$root = Split-Path -Parent $PSScriptRoot
$results = Join-Path $root 'validation_results'
New-Item -ItemType Directory -Force $results | Out-Null

$drive = $root.Substring(0, 1).ToLower()
$script = '/mnt/' + $drive + $root.Substring(2).Replace('\', '/') + '/scripts/run_host_tests.sh'

$output = & wsl -d $Distro -e bash $script
$code = $LASTEXITCODE
$header = "Host-side test run (no hardware). Date: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')"
[IO.File]::WriteAllLines((Join-Path $results 'host_tests.log'), [string[]](@($header) + $output))
$output | ForEach-Object { Write-Output $_ }
exit $code
