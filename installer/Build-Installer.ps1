[CmdletBinding()]
param(
    [string]$SensorServiceRoot,
    [string]$InnoCompiler,
    [switch]$IncludePawnIO,
    [string]$PawnIOInstaller
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$shared=& (Join-Path $root 'tools\Resolve-SensorService.ps1') -VersionFile (Join-Path $root 'sensor-service.version') -LocalRoot $SensorServiceRoot
$argsForInstaller=@{IncludePawnIO=$IncludePawnIO}
if($InnoCompiler){$argsForInstaller.InnoCompiler=$InnoCompiler}
if($PawnIOInstaller){$argsForInstaller.PawnIOInstaller=$PawnIOInstaller}
& (Join-Path $shared 'installer\Build-Installer.ps1') @argsForInstaller
if($LASTEXITCODE -ne 0){throw 'Shared Sensor Service installer build failed.'}
$version=(Get-Content -LiteralPath (Join-Path $root 'sensor-service.version') -Raw).Trim()
$name="PC-Stats-SensorService-Setup-$version-win-x64.exe"
$source=Join-Path $shared "installer\output\$name"
$hashFile="$source.sha256"
if(-not (Test-Path -LiteralPath $source -PathType Leaf) -or -not (Test-Path -LiteralPath $hashFile -PathType Leaf)){throw 'Shared installer or checksum is missing.'}
$actual=(Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash.ToLowerInvariant()
$expected=(Get-Content -LiteralPath $hashFile -Raw).Trim().Split(' ')[0]
if($actual -ne $expected){throw 'Shared installer checksum mismatch.'}
# Compatibility: preserve the old output folder, but never duplicate the source.
$output=Join-Path $PSScriptRoot 'output'
New-Item -ItemType Directory -Path $output -Force | Out-Null
Copy-Item -LiteralPath $source,$hashFile -Destination $output -Force
Get-Item -LiteralPath (Join-Path $output $name) | Select-Object FullName,Length
