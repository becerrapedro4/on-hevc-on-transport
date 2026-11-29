#!/usr/bin/env pwsh
# ON Windows Build Script
# Builds the ON project using CMake + Visual Studio 2022
#
# Usage: .\build.ps1
#        .\build.ps1 -Configuration Debug   (overrides Release)

Write-Host "=== ON Windows Build ===" -ForegroundColor Cyan
Write-Host ""

# Determine build configuration
$config = "Release"
if ($args.Contains("-Configuration")) {
    $configIndex = $args.IndexOf("-Configuration")
    if ($args.Count > $configIndex + 1) {
        $config = $args[$configIndex + 1]
    }
}
Write-Host "Build configuration: $config" -ForegroundColor Cyan

# Source VS environment (same as configure)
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
    Write-Error "Visual Studio 2022 not found. Aborting."
    return
}

& cmd /c "$vsVars x64" > $null 2>&1

# Build directory
$buildDir = Join-Path (Get-Location) "build"
$cmakeGenerator = "Visual Studio 17 2022"
$cmakeArch = "x64"

# Run CMake build
Write-Host "Running CMake build ($config mode)..." -ForegroundColor Cyan
& cmake --build $buildDir --config $config 2>&1

if ($LASTEXITCODE -ne 0) {
    Write-Error "Build failed! Check the output above."
    return
}

Write-Host ""
Write-Host "=== Build Successful ===" -ForegroundColor Green

# List built targets
Write-Host "Built targets:" -ForegroundColor White
& cmake --build $buildDir --config $config --target all 2>&1 | Select-String "Target\|Built" | ForEach-Object { Write-Host "  $_" -ForegroundColor Gray }

# Show key executables
Write-Host ""
Write-Host "Key executables:" -ForegroundColor White
$exeDir = Join-Path $buildDir "bin"
if (Test-Path $exeDir) {
    Get-ChildItem -Path $exeDir -Filter "*.exe" 2>/dev/null | ForEach-Object {
        Write-Host "  $($_.Name)" -ForegroundColor Green
    }
}

$libDir = Join-Path $buildDir "lib"
if (Test-Path $libDir) {
    Get-ChildItem -Path $libDir -Filter "*.lib" 2>/dev/null | ForEach-Object {
        Write-Host "  $($_.Name)" -ForegroundColor Green
    }
}

Write-Host ""
Write-Host "To run tests: .\test.ps1" -ForegroundColor Cyan
Write-Host "To package: .\package.ps1" -ForegroundColor Cyan
Write-Host "To clean: .\clean.ps1" -ForegroundColor Cyan
