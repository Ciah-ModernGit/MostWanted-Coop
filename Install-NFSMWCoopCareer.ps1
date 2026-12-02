param(
    [Parameter(Position = 0)]
    [string]$GameDirectory
)

$ErrorActionPreference = 'Stop'
$ProjectRoot    = Split-Path -Parent $MyInvocation.MyCommand.Path
$PluginSource   = Join-Path $ProjectRoot 'build\NFSMWCoopCareer.asi'
$TestsExe       = Join-Path $ProjectRoot 'build\CoopCoreTests.exe'
$ConfigSource   = Join-Path $ProjectRoot 'config\NFSMWCoopCareer.ini'
$ControlsSource = Join-Path $ProjectRoot 'config\NFSMWCoopCareer_Controls.ini'

function Stop-WithMessage([string]$Message) {
    Write-Host "[ERROR] $Message" -ForegroundColor Red
    exit 1
}

if (-not (Test-Path -LiteralPath $PluginSource -PathType Leaf)) {
    Stop-WithMessage 'build\NFSMWCoopCareer.asi was not found. Run build.bat first.'
}
if (-not (Test-Path -LiteralPath $TestsExe -PathType Leaf)) {
    Stop-WithMessage 'build\CoopCoreTests.exe was not found. Run build.bat first.'
}
if (-not (Test-Path -LiteralPath $ConfigSource -PathType Leaf)) {
    Stop-WithMessage 'config\NFSMWCoopCareer.ini is missing from SOURCE_CODE\config.'
}

if ([string]::IsNullOrWhiteSpace($GameDirectory)) {
    $ParentCandidate = Split-Path -Parent $ProjectRoot
    if ($ParentCandidate -and (Test-Path -LiteralPath (Join-Path $ParentCandidate 'speed.exe') -PathType Leaf)) {
        $GameDirectory = $ParentCandidate
    } else {
        $GameDirectory = Read-Host 'Enter the folder containing speed.exe (NFSMW 2005 PC v1.3)'
    }
}
if ([string]::IsNullOrWhiteSpace($GameDirectory)) {
    Stop-WithMessage 'No game folder was provided.'
}

try {
    $GameDirectory = (Resolve-Path -LiteralPath $GameDirectory).Path
} catch {
    Stop-WithMessage "Game folder does not exist: $GameDirectory"
}

$GameExe = Join-Path $GameDirectory 'speed.exe'
if (-not (Test-Path -LiteralPath $GameExe -PathType Leaf)) {
    Stop-WithMessage "speed.exe was not found in: $GameDirectory"
}

Write-Host ''
Write-Host '[CHECK] Running verification suite and NFSMW v1.3 binary signature audit...' -ForegroundColor Cyan
Push-Location $ProjectRoot
try {
    & $TestsExe $GameExe
    $TestExitCode = $LASTEXITCODE
} finally {
    Pop-Location
}
if ($TestExitCode -ne 0) {
    Stop-WithMessage "Tests failed (exit code $TestExitCode). No plugin files have been copied."
}

$ScriptDirectory = Join-Path $GameDirectory 'scripts'
if (-not (Test-Path -LiteralPath $ScriptDirectory -PathType Container)) {
    New-Item -ItemType Directory -Path $ScriptDirectory -Force | Out-Null
}

# Remove any stray duplicate ASI in game root so Ultimate ASI Loader loads only scripts\NFSMWCoopCareer.asi
$RootPlugin = Join-Path $GameDirectory 'NFSMWCoopCareer.asi'
if (Test-Path -LiteralPath $RootPlugin -PathType Leaf) {
    Remove-Item -LiteralPath $RootPlugin -Force
    Write-Host "[CLEAN] Removed duplicate root plugin: $RootPlugin" -ForegroundColor Yellow
}

Copy-Item -LiteralPath $PluginSource -Destination (Join-Path $ScriptDirectory 'NFSMWCoopCareer.asi') -Force
Write-Host "[INSTALLED] $(Join-Path $ScriptDirectory 'NFSMWCoopCareer.asi')" -ForegroundColor Green

$DestConfig = Join-Path $ScriptDirectory 'NFSMWCoopCareer.ini'
if (-not (Test-Path -LiteralPath $DestConfig -PathType Leaf)) {
    Copy-Item -LiteralPath $ConfigSource -Destination $DestConfig -Force
    Write-Host "[INSTALLED] $DestConfig" -ForegroundColor Green
}

$DestControls = Join-Path $ScriptDirectory 'NFSMWCoopCareer_Controls.ini'
if ((Test-Path -LiteralPath $ControlsSource -PathType Leaf) -and -not (Test-Path -LiteralPath $DestControls -PathType Leaf)) {
    Copy-Item -LiteralPath $ControlsSource -Destination $DestControls -Force
    Write-Host "[INSTALLED] $DestControls" -ForegroundColor Green
}

# Sync dist\ release bundle as well
$DistDirectory = Join-Path $ProjectRoot 'dist'
if (-not (Test-Path -LiteralPath $DistDirectory -PathType Container)) {
    New-Item -ItemType Directory -Path $DistDirectory -Force | Out-Null
}
Copy-Item -LiteralPath $PluginSource -Destination (Join-Path $DistDirectory 'NFSMWCoopCareer.asi') -Force
Copy-Item -LiteralPath $ConfigSource -Destination (Join-Path $DistDirectory 'NFSMWCoopCareer.ini') -Force

Write-Host ''
Write-Host '[DONE] NFSMW Co-op Career Split Screen v1.1.0 is ready!' -ForegroundColor Green
exit 0
