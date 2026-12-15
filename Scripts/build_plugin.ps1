param(
    [string]$EngineDir = "",
    [string]$TempPackageDir = ""
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($EngineDir)) {
    if (-not [string]::IsNullOrWhiteSpace($env:UE_ROOT)) {
        $EngineDir = $env:UE_ROOT
    } else {
        $regPath = "HKCU:\Software\Epic Games\Unreal Engine\Builds"
        if (Test-Path $regPath) {
            $props = (Get-ItemProperty $regPath).PSObject.Properties | Where-Object {
                $_.Name -notlike "PS*" -and (Test-Path (Join-Path $_.Value "Engine\Build\BatchFiles\RunUAT.bat"))
            }
            if (@($props).Count -eq 1) {
                $EngineDir = $props[0].Value
            }
        }
    }
}

if ([string]::IsNullOrWhiteSpace($EngineDir)) {
    throw "Unable to auto-detect Unreal Engine directory. Pass -EngineDir '<UE_ROOT>' or set UE_ROOT."
}

if ([string]::IsNullOrWhiteSpace($TempPackageDir)) {
    $TempPackageDir = Join-Path ([System.IO.Path]::GetTempPath()) "ZedCustomNode_Pkg"
}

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
