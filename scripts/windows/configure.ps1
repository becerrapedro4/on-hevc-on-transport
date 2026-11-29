#!/usr/bin/env pwsh
# ON Windows Build Configuration Script
# Configures CMake for Visual Studio 2022 Release build
#
# Prerequisites:
# - Visual Studio 2022 Build Tools (or Community/Professional)
# - C++ workload installed
# - PowerShell 7+ recommended
# - On first run, may need: vcpkg bootstrap

Write-Host "=== ON Windows Build Configuration ===" -ForegroundColor Cyan
Write-Host ""

# Detect Visual Studio installation
function Find-VSInstallation {
    # Try VS Developer Command Prompt first
    $vsVars = $env:VS170COMNTOOLS + "..\IDE\vc\auxiliary\buildtools\vcvarsall.bat"
    if (Test-Path $vsVars) {
        Write-Host "Found Visual Studio 2022 environment" -ForegroundColor Green
        return $vsVars
    }

    # Check common VS Install locations
    $commonPaths = @(
        "C:\Program Files\Microsoft Visual Studio\2022\Community\",
        "C:\Program Files\Microsoft Visual Studio\2022\Professional\",
        "C:\Program Files\Microsoft Visual Studio\2022\Build Tools\"
    )

    foreach ($path in $commonPaths) {
        if (Test-Path $path) {
            $vs_path = Join-Path $path "Common7\IDE\"
            if (Test-Path (Join-Path $vs_path "vcvarsall.bat")) {
                Write-Host "Found Visual Studio 2022 at: $path" -ForegroundColor Green
                return Join-Path $path "Common7\IDE\vcvarsall.bat"
            }
        }
    }

    Write-Warning "Visual Studio 2022 not found in standard locations"
    Write-Host "Please ensure VS 2022 Build Tools are installed and accessible" -ForegroundColor Yellow
    return $null
}

# Detect vcpkg installation
function Find-vcpkg {
    $possiblePaths = @(
        "C:\src\vcpkg\vcpkg.exe",
        "C:\tools\vcpkg\vcpkg.exe",
        "$env:USERPROFILE\src\vcpkg\vcpkg.exe"
    )

    foreach ($path in $possiblePaths) {
        if (Test-Path $path) {
            Write-Host "Found vcpkg at: $path" -ForegroundColor Green
            return $path
        }
    }

    # Ask if user wants to install vcpkg
    $answer = Read-Host "vcpkg not found. Install vcpkg now (y/n)?"
    if ($answer -eq 'y') {
        $gitCmd = "git clone https://github.com/microsoft/vcpkg.git $env:USERPROFILE\src\vcpkg"
        Write-Host "Cloning vcpkg..." -ForegroundColor Cyan
        & git $gitCmd | Out-Null
        Write-Host "vcpkg installed to $env:USERPROFILE\src\vcpkg" -ForegroundColor Green
        # Bootstrap vcpkg
        & "$env:USERPROFILE\src\vcpkg\vcpkg.exe" integrate powershell | Out-Null
        return "$env:USERPROFILE\src\vcpkg\vcpkg.exe"
    }

    Write-Warning "Skipping vcpkg integration - dependencies will be system-only"
    return $null
}

# Main configuration
$vsVars = Find-VSInstallation
if (-not $vsVars) {
    Write-Error "Cannot proceed without Visual Studio 2022. Aborting."
    return
}

# Source VS environment
Write-Host "Setting up Visual Studio environment..." -ForegroundColor Cyan
& cmd /c "$vsVars x64" /output Spielzeit:$($env:TEMP)\vs_setup.log 2>&1

# Set CMake generator
$cmakeGenerator = "Visual Studio 17 2022"
$cmakeArch = "x64"
$buildType = "Release"

Write-Host "Using CMake generator: $cmakeGenerator" -ForegroundColor Cyan
Write-Host "Using architecture: $cmakeArch" -ForegroundColor Cyan
Write-Host "Using build type: $buildType" -ForegroundColor Cyan

# Create build directory if it doesn't exist
$buildDir = Join-Path (Get-Location) "build"
if (-not (Test-Path $buildDir)) {
    New-Item -ItemType Directory -Path $buildDir | Out-Null
    Write-Host "Created build directory: $buildDir" -ForegroundColor Green
}

# Set vcpkg path if available
$vcpkgPath = Find-vcpkg

# Run CMake configure
$cmakeCmd = "cmake -G `"$cmakeGenerator`" -A `$cmakeArch -DCMAKE_BUILD_TYPE=$buildType"
if ($vcpkgPath) {
    $cmakeCmd += " -DCMAKE_TOOLCHAIN_FILE=$vcpkgPath\scripts\buildsystems\vcpkg.cmake"
    Write-Host "Using vcpkg for dependency management" -ForegroundColor Cyan
}

Write-Host "Running CMake configure..." -ForegroundColor Cyan
set -e  # Don't exit on error for better logging
& cmake $cmakeCmd .. 2>&1 | Write-Output

if ($LASTEXITCODE -ne 0) {
    Write-Error "CMake configure failed! Check the output above."
    return
}

Write-Host ""
Write-Host "=== Configuration Complete ===" -ForegroundColor Green
Write-Host ""
Write-Host "Build directory: $buildDir" -ForegroundColor White
Write-Host "To build: Run .\build.ps1" -ForegroundColor White
Write-Host "To test: Run .\test.ps1" -ForegroundColor White
Write-Host "To clean: Run .\clean.ps1" -ForegroundColor White
Write-Host "To package: Run .\package.ps1" -ForegroundColor White
