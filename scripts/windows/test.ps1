#!/usr/bin/env pwsh
# ON Windows Test Script
# Runs unit tests and basic functionality checks
#
# Usage: .\test.ps1

Write-Host "=== ON Windows Tests ===" -ForegroundColor Cyan
Write-Host ""

# Source VS environment
function Find-VSInstallation {
    $vsVars = $env:VS170COMNTOOLS + "..\IDE\vc\auxiliary\buildtools\vcvarsall.bat"
    if (Test-Path $vsVars) { return $vsVars }
    $commonPaths = @(
        "C:\Program Files\Microsoft Visual Studio\2022\Community\",
        "C:\Program Files\Microsoft Visual Studio\2022\Professional\",
        "C:\Program Files\Microsoft Visual Studio\2022\Build Tools\"
    )
    foreach ($path in $commonPaths) {
        if (Test-Path $path) {
            return Join-Path $path "Common7\IDE\vcvarsall.bat"
        }
    }
    return $null
}

$vsVars = Find-VSInstallation
if (-not $vsVars) {
    Write-Error "Visual Studio 2022 not found. Cannot run tests."
    return
}

& cmd /c "$vsVars x64" > $null 2>&1

# Build directory
$buildDir = Join-Path (Get-Location) "build"

Write-Host "Building test binaries..." -ForegroundColor Cyan
& cmake --build $buildDir --config Release 2>&1 | Out-Null

if ($LASTEXITCODE -ne 0) {
    Write-Error "Build failed before testing could start."
    return
}

# Run the basic unit test if it exists
$testBin = Join-Path $buildDir "test_basic.exe"
if (Test-Path $testBin) {
    Write-Host "Running basic unit test..." -ForegroundColor Cyan
    & $testBin 2>&1
    $exitCode = $LASTEXITCODE
    Write-Host ""
    if ($exitCode -eq 0) {
        Write-Host "=== All basic tests PASSED ===" -ForegroundColor Green
    } else {
        Write-Host "=== Basic tests FAILED ===" -ForegroundColor Red
    }
} else {
    Write-Warning "test_basic.exe not found in build directory"
    Write-Host "Available targets:" -ForegroundColor Cyan
    & cmake --build $buildDir --config Release --target help 2>&1 | Select-String "Available" | ForEach-Object { Write-Host "  $_" -ForegroundColor Gray }
}

Write-Host ""
Write-Host "Test categories that should be run (per TEST_PLAN.md):" -ForegroundColor Cyan
Write-Host "  1. Packet corruption / loss / jitter analysis" -ForegroundColor Gray
Write-Host "  2. Codec benchmark" -ForegroundColor Gray
Write-Host "  3. Multistream stress test" -ForegroundColor Gray
Write-Host "  4. Security tests" -ForegroundColor Gray
Write-Host "  5. Long-duration tests" -ForegroundColor Gray
Write-Host "  6. NACK/retransmission tests" -ForegroundColor Gray
Write-Host "  7. Congestion control tests" -ForegroundColor Gray

Write-Host ""
Write-Host "To run from build directory: .\test.ps1" -ForegroundColor Cyan
Write-Host "To also build first: .\build.ps1 -Configuration Release && .\test.ps1" -ForegroundColor Cyan
