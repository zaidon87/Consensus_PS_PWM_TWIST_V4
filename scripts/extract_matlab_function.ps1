# Extracts the MATLAB Function hb_sm_local_ctrl_neighbor from the original
# Simulink model (read only) and checks that every chart holds the same code.
# Output: MATLAB_reference\extracted\hb_sm_local_ctrl_neighbor.m + provenance.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$model = Join-Path $root 'MATLAB_reference\MMC_phase_hackathon_circuit4_HAAS_Consensus1.slx'
$out = Join-Path $root 'MATLAB_reference\extracted'
New-Item -ItemType Directory -Force $out | Out-Null

Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead($model)
$scripts = @()
try {
    foreach ($entry in $zip.Entries) {
        if ($entry.FullName -notlike 'simulink/stateflow/chart_*.xml') { continue }
        $reader = New-Object IO.StreamReader($entry.Open(), [Text.Encoding]::UTF8)
        $text = $reader.ReadToEnd()
        $reader.Dispose()
        if ($text -notmatch '<P Name="name">hb_sm_local_ctrl_neighbor</P>') { continue }
        $xml = [xml]$text
        $node = $xml.SelectSingleNode('//eml/P[@Name="script"]')
        if ($null -eq $node) { throw "No script in $($entry.FullName)" }
        $scripts += [pscustomobject]@{ Chart = $entry.FullName; Code = $node.InnerText.Replace("`r`n", "`n") }
    }
} finally { $zip.Dispose() }

if ($scripts.Count -eq 0) { throw 'Function not found in the model' }
$distinct = @($scripts | Select-Object -ExpandProperty Code -Unique)
if ($distinct.Count -ne 1) { throw "The charts hold $($distinct.Count) different versions of the function" }

$code = $distinct[0]
$utf8 = New-Object Text.UTF8Encoding($false)
[IO.File]::WriteAllText((Join-Path $out 'hb_sm_local_ctrl_neighbor.m'), $code, $utf8)

$sha = [Security.Cryptography.SHA256]::Create()
$modelHash = (Get-FileHash $model -Algorithm SHA256).Hash.ToLower()
$codeHash = -join ($sha.ComputeHash($utf8.GetBytes($code)) | ForEach-Object { $_.ToString('x2') })
$lines = @(
    'Extracted, unmodified, from the MATLAB Function blocks of the original model.',
    "Model: MATLAB_reference/MMC_phase_hackathon_circuit4_HAAS_Consensus1.slx",
    "Model SHA-256: $modelHash",
    "Function SHA-256 (LF line endings): $codeHash",
    "Charts holding this function: $($scripts.Count) (all identical)"
) + ($scripts | ForEach-Object { "  $($_.Chart)" })
[IO.File]::WriteAllText((Join-Path $out 'PROVENANCE.txt'), ($lines -join "`n") + "`n", $utf8)
$lines | ForEach-Object { Write-Output $_ }
