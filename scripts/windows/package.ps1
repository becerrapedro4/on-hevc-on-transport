#!/usr/bin/env pwsh
# ON Windows Package Script
# Packages built applications and installers
#
# Usage: .\package.ps1
#        .\package.ps1 -IncludeInstaller

Write-Host "=== ON Windows Package ===" -ForegroundColor Cyan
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
    Write-Error "Visual Studio 2022 not found. Cannot package."
    return
}

& cmd /c "$vsVars x64" > $null 2>&1

# Build directory
$buildDir = Join-Path (Get-Location) "build"

Write-Host "Ensuring build is up-to-date..." -ForegroundColor Cyan
& cmake --build $buildDir --config Release 2>&1 | Out-Null

if ($LASTEXITCODE -ne 0) {
    Write-Error "Build failed before packaging could start."
    return
}

# Define output directories
$distDir = Join-Path (Get-Location) "dist"
$winDistDir = Join-Path $distDir "windows"
$androidDistDir = Join-Path $distDir "android"

# Create distribution directories
if (-not (Test-Path $distDir)) {
    New-Item -ItemType Directory -Path $distDir | Out-Null
}
if (-not (Test-Path $winDistDir)) {
    New-Item -ItemType Directory -Path $winDistDir | Out-Null
}

# Copy built libraries and executables
Write-Host "Copying built artifacts..." -ForegroundColor Cyan

# Copy core library
$coreLib = Join-Path $buildDir "lib\on_core.a"
if (Test-Path $coreLib) {
    Copy-Item -Path $coreLib -Destination $winDistDir -Force
    Write-Host "  Copied: on_core.a" -ForegroundColor Green
}

# Copy any executables
$exeDir = Join-Path $buildDir "bin"
if (Test-Path $exeDir) {
    Get-ChildItem -Path $exeDir -Filter "*.exe" | ForEach-Object {
        Copy-Item -Path $_.Destination -Destination (Join-Path $winDistDir $_.Name) -Force
        Write-Host "  Copied: $($_.Name)" -ForegroundColor Green
    }
}

# If --include-installer flag, create setup executable note
if ($args.Contains("-IncludeInstaller")) {
    Write-Host "Installer generation noted (requires NSIS or WiX)" -ForegroundColor Cyan
    Write-Host "  To create NSIS installer:" -ForegroundColor Gray
    Write-Host "  1. Install NSIS: choco install nsis" -ForegroundColor Gray
    Write-Host "  2. Create .nsi script defining ON-Setup-x64.exe" -ForegroundColor Gray
    Write-Host "  3. Generate: makensisx ON-Studio.nsi" -ForegroundColor Gray
    Write-Host "  4. Include runtime libraries: vcruntime140.dll, etc." -ForegroundColor Gray
}

# List packaged files
Write-Host ""
Write-Host "Packaged files in $winDistDir:" -ForegroundColor White
Get-ChildItem -Path $winDistDir | ForEach-Object {
    Write-Host "  $($_.Name) ($($_.Length -replace ' bytes', '' / 1024 / 1024) MB)" -ForegroundColor Gray
}

Write-Host ""
Write-Host "Package complete." -ForegroundColor Green
Write-Host "  Windows dist: $winDistDir" -ForegroundColor Cyan
Write-Host "  Android dist: $androidDistDir (not built on Windows)" -ForegroundColor Gray
Write-Host "  Re-run with -IncludeInstaller for installer notes" -ForegroundColor Cyan
