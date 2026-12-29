$ErrorActionPreference = 'Stop'

$RepoRoot = Split-Path -Parent $PSScriptRoot
$ModFile = Join-Path $RepoRoot 'dynamic-island-for-windows.wh.cpp'
$BuildDir = Join-Path $PSScriptRoot '.build'
$OutHeader = Join-Path $BuildDir 'waveform_core.hpp'
$TestSrc = Join-Path $PSScriptRoot 'waveform_core_tests.cpp'
$OutExe = Join-Path $BuildDir 'waveform_core_tests.exe'
$Compiler = 'C:\Program Files\Windhawk\Compiler\bin\clang++.exe'

if (-not (Test-Path $BuildDir)) {
    New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
}

$lines = [System.IO.File]::ReadAllLines($ModFile, [System.Text.UTF8Encoding]::new($false))

$startIdx = -1
$endIdx = -1
for ($i = 0; $i -lt $lines.Length; $i++) {
    $trimmed = $lines[$i].Trim()
    if ($startIdx -lt 0 -and $trimmed -eq '// ==WaveformCore begin==') {
        $startIdx = $i
    } elseif ($startIdx -ge 0 -and $trimmed -eq '// ==WaveformCore end==') {
        $endIdx = $i
        break
    }
}

if ($startIdx -lt 0 -or $endIdx -lt $startIdx) {
    Write-Error 'Failed to extract WaveformCore'
    exit 1
}

$preamble = @(
    '#pragma once'
    '#include <algorithm>'
    '#include <array>'
    '#include <cmath>'
    '#include <cstddef>'
    '#include <cstdint>'
    ''
)

$headerLines = @()
$headerLines += $preamble
$headerLines += $lines[$startIdx..$endIdx]
$headerText = ($headerLines -join "`r`n") + "`r`n"

[System.IO.File]::WriteAllText($OutHeader, $headerText, [System.Text.UTF8Encoding]::new($false))

& $Compiler -std=c++23 -Wall -Wextra -static -DNOMINMAX -o $OutExe $TestSrc
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

& $OutExe
exit $LASTEXITCODE
