# Blue Battery - Copyright (C) 2026 LordFaisal
# SPDX-License-Identifier: GPL-3.0-only
# Additional attribution term (GPL section 7(b)): see NOTICE.
# Builds build\BlueBattery.exe with MinGW-w64 (g++) and CMake.
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
cmake -S $root -B "$root\build" -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=MinSizeRel
if ($LASTEXITCODE) { exit $LASTEXITCODE }
cmake --build "$root\build" --parallel
if ($LASTEXITCODE) { exit $LASTEXITCODE }
Get-Item "$root\build\BlueBattery.exe" | Select-Object FullName, Length
