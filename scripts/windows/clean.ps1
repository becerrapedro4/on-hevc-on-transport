#!/usr/bin/env pwsh
# ON Windows Clean Script
# Cleans build artifacts and packaged outputs
#
# Usage: .\clean.ps1

Write-Host "=== ON Windows Clean ===" -ForegroundColor Cyan
Write-Host ""

# Source VS environment (needed for cmake detection)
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

# Clean build directory
$buildDir = Join-Path (Get-Location) "build"
if (Test-Path $buildDir) {
    Write-Host "Removing build directory: $buildDir" -ForegroundColor Cyan
    Remove-Item -Path $buildDir -Recurse -Force 2>&1
    Write-Host "  Removed." -ForegroundColor Green
} else {
    Write-Host "Build directory not found - nothing to clean." -ForegroundColor Yellow
}

# Clean dist directory
$distDir = Join-Path (Get-Location) "dist"
if (Test-Path $distDir) {
    Write-Host "Removing dist directory: $distDir" -ForegroundColor Cyan
    Remove-Item -Path $distDir -Recurse -Force 2>&1
    Write-Host "  Removed." -ForegroundColor Green
} else {
    Write-Host "Dist directory not found - nothing to clean." -ForegroundColor Yellow
}

# Clean specific artifacts
$artifacts = @(
    "core/test_basic",
    "core/test_basic.exe"
)

foreach ($artifact in $artifacts) {
    if (Test-Path $artifact) {
        Write-Host "Removing: $artifact" -ForegroundColor Cyan
        Remove-Item -Path $artifact -Force 2>&1
    }
}

Write-Host ""
Write-Host "=== Clean Complete ===" -ForegroundColor Green
Write-Host "Run .\configure.ps1 to reconfigure, then .\build.ps1 to rebuild." -ForegroundColor Cyan
