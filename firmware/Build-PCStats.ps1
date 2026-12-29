[CmdletBinding()]
param(
    [switch]$Flipped,
    [ValidateSet('N','R','C')]
    [string]$Board = 'N',
    [ValidatePattern('^COM[1-9][0-9]*$')]
    [string]$UploadPort,
    [string]$Pio,
    [string]$WebRepo,
    [string]$Python,
    [switch]$WebFlash,
    [switch]$Publish
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
if ($Publish -and -not $WebFlash) { throw '-Publish requires -WebFlash.' }
if ($WebFlash) {
    if ($UploadPort) { throw '-WebFlash builds all six variants; do not combine with device upload.' }
    $project = Split-Path $root -Parent
    if (-not $WebRepo) { $WebRepo = Join-Path (Split-Path $project -Parent) 'ESP32-Web-Flasher-Live' }
    $publisher = Join-Path $WebRepo 'tools\build_web_firmware.py'
    if (-not (Test-Path -LiteralPath $publisher -PathType Leaf)) { throw 'Update the ESP32-Web-Flasher repository first or specify -WebRepo.' }
    if (-not $Python) { $Python = if (Get-Command py -ErrorAction SilentlyContinue) { 'py' } else { 'python' } }
    Write-Host 'WebFlash: building all N/R/C normal and flipped releases. Board/Flipped options apply only to local builds.'
    $arguments = @('-B', $publisher, '--projects', 'stats', '--stats', $project, '--flasher', $WebRepo, '--webflash')
    if ($Pio) { $arguments += @('--pio', $Pio) }
    if ($Publish) { $arguments += '--publish' }
    & $Python @arguments
    if ($LASTEXITCODE -ne 0) { throw 'Web flasher release stopped. Do not publish incomplete binaries.' }
    return
}
$envName = switch ($Board) {
    'N' { 'pcstats' }
    'R' { 'pcstats_r' }
    'C' { 'pcstats_c' }
}
if ($Flipped) { $envName += '_flipped' }

if (-not $Pio) {
    $command = Get-Command pio, platformio -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($command) { $Pio = $command.Source }
    else {
        $core = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } else { Join-Path $HOME '.platformio' }
        $Pio = Join-Path $core 'penv\Scripts\platformio.exe'
    }
}
if (-not (Test-Path -LiteralPath $Pio -PathType Leaf)) {
    throw 'PlatformIO not found. Install PlatformIO or provide -Pio with its full executable path.'
}
& $Pio run -d $root -e $envName
if ($LASTEXITCODE -ne 0) { throw 'PC Stats firmware build failed. Do not flash a previous binary.' }
$buildDir = Join-Path $root ".pio\build\$envName"
$bin = Join-Path $buildDir 'firmware.bin'
if (-not (Test-Path -LiteralPath $bin -PathType Leaf)) { throw 'Build output firmware.bin not found' }
$size = (Get-Item -LiteralPath $bin).Length
Write-Host "Built $envName : $size bytes at $bin"
if ($UploadPort) {
    Write-Host "Uploading the full firmware layout to $UploadPort. Confirm this is the board in ROM download mode." -ForegroundColor Yellow
    # The caller explicitly chose the port; no auto-probing or upload to another device.
    & $Pio run -d $root -e $envName -t upload --upload-port $UploadPort
    if ($LASTEXITCODE -ne 0) { throw 'Upload failed. Check the ROM COM port and retry explicitly.' }
    Write-Host 'Upload finished. Reset or unplug/reconnect the display if it stays in ROM mode.'
}
