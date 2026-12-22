$ErrorActionPreference = 'Stop'

$RepoRoot = Split-Path -Parent $PSScriptRoot
$ModFile = Join-Path $RepoRoot 'dynamic-island-for-windows.wh.cpp'
$BuildDir = Join-Path $PSScriptRoot '.build'
$OutHeader = Join-Path $BuildDir 'localsend_core.hpp'
$TestSrc = Join-Path $PSScriptRoot 'localsend_tests.cpp'
$OutExe = Join-Path $BuildDir 'localsend_tests.exe'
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

$sharedJson = Extract-Section -AllLines $lines -StartPattern 'namespace SharedJson {' -EndPattern '} // namespace SharedJson'
if ($null -eq $sharedJson) {
    Write-Error 'Failed to extract namespace SharedJson from dynamic-island-for-windows.wh.cpp'
    exit 1
}

$localSendCore = Extract-Section -AllLines $lines -StartPattern '// ==LocalSendCore begin==' -EndPattern '// ==LocalSendCore end=='
if ($null -eq $localSendCore) {
    Write-Error 'Failed to extract // ==LocalSendCore begin== .. // ==LocalSendCore end== from dynamic-island-for-windows.wh.cpp'
    exit 1
}

$preamble = @(
    '#pragma once'
    '#ifndef NOMINMAX'
    '#define NOMINMAX'
    '#endif'
    '#ifndef UNICODE'
    '#define UNICODE'
    '#endif'
    '#ifndef _UNICODE'
    '#define _UNICODE'
    '#endif'
    '#ifndef SECURITY_WIN32'
    '#define SECURITY_WIN32'
    '#endif'
    '#include <winsock2.h>'
    '#include <windows.h>'
    '#include <ws2ipdef.h>'
    '#include <iphlpapi.h>'
    '#include <winhttp.h>'
    '#include <wincrypt.h>'
    '#include <shlobj.h>'
    '#include <security.h>'
    '#ifndef SCHANNEL_USE_BLACKLISTS'
    '#define SCHANNEL_USE_BLACKLISTS'
    '#endif'
    '#include <schannel.h>'
    '#include <ncrypt.h>'
    '#include <bcrypt.h>'
    '#include <algorithm>'
    '#include <array>'
    '#include <atomic>'
    '#include <cctype>'
    '#include <chrono>'
    '#include <climits>'
    '#include <cmath>'
    '#include <condition_variable>'
    '#include <cstdint>'
    '#include <cstdio>'
    '#include <cstdlib>'
    '#include <cstring>'
    '#include <cwchar>'
    '#include <deque>'
    '#include <functional>'
    '#include <memory>'
    '#include <mutex>'
    '#include <optional>'
    '#include <set>'
    '#include <string>'
    '#include <string_view>'
    '#include <thread>'
    '#include <unordered_map>'
    '#include <utility>'
    '#include <vector>'
    ''
)

$headerLines = @()
$headerLines += $preamble
$headerLines += $sharedJson
$headerLines += ''
$headerLines += $localSendCore
$headerText = ($headerLines -join "`r`n") + "`r`n"

[System.IO.File]::WriteAllText($OutHeader, $headerText, [System.Text.UTF8Encoding]::new($false))

& $Compiler -std=c++23 -Wall -Wextra -static -DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -DSECURITY_WIN32 -o $OutExe $TestSrc -lws2_32 -liphlpapi -lwinhttp -lcrypt32 -lsecur32 -lncrypt -lbcrypt -lshell32
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

& $OutExe
exit $LASTEXITCODE
