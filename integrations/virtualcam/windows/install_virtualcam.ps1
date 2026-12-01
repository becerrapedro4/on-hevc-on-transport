# Install ON Virtual Camera (DirectShow filter) on Windows.
# Run as Administrator.

param(
    [string]$DllPath = ".\on_virtualcam_ds.dll"
)

if (-not (Test-Path $DllPath)) {
    Write-Error "DLL not found: $DllPath"
    exit 1
}

$regsvr = "$env:SystemRoot\System32\regsvr32.exe"
& $regsvr /s $DllPath
if ($LASTEXITCODE -ne 0) {
    Write-Error "regsvr32 failed (exit $LASTEXITCODE). Run as Administrator."
    exit $LASTEXITCODE
}
Write-Host "ON Virtual Camera registered. Start on_virtualcam --pipe-name '\\\\.\\pipe\\on_virtualcam' then open any app using cameras."