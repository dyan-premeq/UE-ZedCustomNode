param(
    [string]$EngineDir = "D:\UnrealEngine",
    [string]$TempPackageDir = "V:\_ue_temp\ZedCustomNode_Pkg"
)

$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$UpluginPath = Join-Path $RepoRoot "ZedCustomNode.uplugin"
$RunUAT = Join-Path $EngineDir "Engine\Build\BatchFiles\RunUAT.bat"

if (-not (Test-Path $RunUAT)) {
    throw "RunUAT.bat not found at: $RunUAT"
}

if (Test-Path $TempPackageDir) {
    Remove-Item $TempPackageDir -Recurse -Force
}

Write-Host "Building ZedCustomNode against $EngineDir ..." -ForegroundColor Cyan
& $RunUAT BuildPlugin -Plugin="$UpluginPath" -Package="$TempPackageDir" -TargetPlatforms=Win64 -Rocket
if ($LASTEXITCODE -ne 0) {
    throw "RunUAT BuildPlugin failed with exit code $LASTEXITCODE"
}

$SrcBin = Join-Path $TempPackageDir "Binaries"
$DstBin = Join-Path $RepoRoot "Binaries"
if (Test-Path $DstBin) {
    Remove-Item $DstBin -Recurse -Force
}
Copy-Item $SrcBin $DstBin -Recurse -Force
Remove-Item $TempPackageDir -Recurse -Force -ErrorAction SilentlyContinue

Write-Host "Build succeeded! Binaries installed to: $DstBin" -ForegroundColor Green
Get-ChildItem (Join-Path $DstBin "Win64") | Select-Object Name, Length
