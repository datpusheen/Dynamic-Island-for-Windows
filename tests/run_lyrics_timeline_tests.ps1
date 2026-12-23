$ErrorActionPreference = 'Stop'

$RepoRoot = Split-Path -Parent $PSScriptRoot
$ModFile = Join-Path $RepoRoot 'dynamic-island-for-windows.wh.cpp'
$BuildDir = Join-Path $PSScriptRoot '.build'
$OutHeader = Join-Path $BuildDir 'lyrics_timeline_core.hpp'
$TestSrc = Join-Path $PSScriptRoot 'lyrics_timeline_tests.cpp'
$OutExe = Join-Path $BuildDir 'lyrics_timeline_tests.exe'
$Compiler = 'C:\Program Files\Windhawk\Compiler\bin\clang++.exe'

if (-not (Test-Path $BuildDir)) {
    New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
}

$lines = [System.IO.File]::ReadAllLines($ModFile, [System.Text.UTF8Encoding]::new($false))

function Extract-Section {
    param(
        [string[]]$AllLines,
        [string]$StartPattern,
        [string]$EndPattern
    )
    $startIdx = -1
    $endIdx = -1
    for ($i = 0; $i -lt $AllLines.Length; $i++) {
        if ($startIdx -lt 0 -and $AllLines[$i].Trim() -eq $StartPattern) {
            $startIdx = $i
        } elseif ($startIdx -ge 0 -and $AllLines[$i].Trim() -eq $EndPattern) {
            $endIdx = $i
            break
        }
    }
    if ($startIdx -lt 0 -or $endIdx -lt $startIdx) {
        return $null
    }
    return $AllLines[$startIdx..$endIdx]
}

$mediaTimeline = Extract-Section -AllLines $lines -StartPattern '// ==MediaTimelineCore begin==' -EndPattern '// ==MediaTimelineCore end=='
if ($null -eq $mediaTimeline) {
    Write-Error 'Failed to extract MediaTimelineCore'
    exit 1
}

$lyricsModel = Extract-Section -AllLines $lines -StartPattern '// ==LyricsModelCore begin==' -EndPattern '// ==LyricsModelCore end=='
if ($null -eq $lyricsModel) {
    Write-Error 'Failed to extract LyricsModelCore'
    exit 1
}

$lyricsYaml = Extract-Section -AllLines $lines -StartPattern '// ==LyricsYamlCore begin==' -EndPattern '// ==LyricsYamlCore end=='
if ($null -eq $lyricsYaml) {
    Write-Error 'Failed to extract LyricsYamlCore'
    exit 1
}

$karaokeTiming = Extract-Section -AllLines $lines -StartPattern '// ==KaraokeTimingCore begin==' -EndPattern '// ==KaraokeTimingCore end=='
if ($null -eq $karaokeTiming) {
    Write-Error 'Failed to extract KaraokeTimingCore'
    exit 1
}

$preamble = @(
    '#pragma once'
    '#include <algorithm>'
    '#include <climits>'
    '#include <cmath>'
    '#include <cstdint>'
    '#include <cstdlib>'
    '#include <cwchar>'
    '#include <cwctype>'
    '#include <string>'
    '#include <utility>'
    '#include <vector>'
    ''
)

$headerLines = @()
$headerLines += $preamble
$headerLines += $mediaTimeline
$headerLines += ''
$headerLines += $lyricsModel
$headerLines += ''
$headerLines += $lyricsYaml
$headerLines += ''
$headerLines += $karaokeTiming
$headerLines += '}  // namespace KaraokeTiming'
$headerText = ($headerLines -join "`r`n") + "`r`n"

[System.IO.File]::WriteAllText($OutHeader, $headerText, [System.Text.UTF8Encoding]::new($false))

& $Compiler -std=c++23 -Wall -Wextra -static -DUNICODE -D_UNICODE -DNOMINMAX -o $OutExe $TestSrc
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

& $OutExe
exit $LASTEXITCODE
