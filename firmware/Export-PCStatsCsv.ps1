# Live: .\Export-PCStatsCsv.ps1 -Port COM12 [-Date 2026-12-29 | -Flash | -Sd]
# List: .\Export-PCStatsCsv.ps1 -Port COM12 -ListDays
# Info: .\Export-PCStatsCsv.ps1 -Port COM12 -Status
# CI:   .\Export-PCStatsCsv.ps1 -InputPath .\fixture.csv -OutputPath .\checked.csv
[CmdletBinding(DefaultParameterSetName='Serial')]
param(
    [Parameter(Mandatory=$true,ParameterSetName='Serial')]
    [ValidatePattern('^COM[1-9][0-9]*$')][string]$Port,
    [Parameter(Mandatory=$true,ParameterSetName='File')]
    [ValidateScript({ Test-Path -LiteralPath $_ -PathType Leaf })][string]$InputPath,
    [Parameter(ParameterSetName='Serial')]
    [ValidatePattern('^(\d{4}-\d{2}-\d{2}|unsynced)$')][string]$Date,
    [Parameter(ParameterSetName='Serial')][switch]$Flash,
    [Parameter(ParameterSetName='Serial')][switch]$Sd,
    [Parameter(ParameterSetName='Serial')][switch]$ListDays,
    [Parameter(ParameterSetName='Serial')][switch]$Status,
    [string]$OutputPath = (Join-Path (Get-Location).Path ("PCStats_{0}.csv" -f (Get-Date -Format 'yyyy-MM-dd_HHmmss')))
)
$ErrorActionPreference = 'Stop'
$legacyHeader = 'run,boot,event,uptime_ms,reset_reason,cpu_temp_c,cpu_load_pct,gpu_temp_c,gpu_load_pct,ram_pct,vram_pct'
$extendedHeader = $legacyHeader + ',gpu_cable_a_c,gpu_cable_b_c,utc_epoch_ms'
$dailyHeader = 'segment,boot,uptime_ms,utc_epoch_ms,cpu_temp_c,cpu_load_pct,gpu_temp_c,gpu_load_pct,ram_pct,vram_pct,gpu_cable_a_c,gpu_cable_b_c,event,event_value'
$csv = ''
$limit = 20MB
$mode = 'csv'
$command = 'getcsv'
if ($PSCmdlet.ParameterSetName -eq 'Serial') {
    $choices = [int][bool]$Date + [int][bool]$Flash + [int][bool]$Sd + [int][bool]$ListDays + [int][bool]$Status
    if ($choices -gt 1) { throw 'Choose only one of -Date, -Flash, -Sd, -ListDays or -Status.' }
    if ($Date) {
        if ($Date -ne 'unsynced') {
            try { $parsed=[DateTime]::ParseExact($Date,'yyyy-MM-dd',[Globalization.CultureInfo]::InvariantCulture) }
            catch { throw 'Invalid UTC date. Use yyyy-MM-dd.' }
            if ($parsed -lt [DateTime]'2020-01-01' -or $parsed -gt [DateTime]'2100-01-01') { throw 'Date outside supported range.' }
        }
        $command="getcsv $Date"
    } elseif($Flash){$command='getcsv flash'}
    elseif($Sd){$command='getcsv sd'}
    elseif($ListDays){$command='listdays';$mode='list'}
    elseif($Status){$command='logstatus';$mode='status'}
}
if ($PSCmdlet.ParameterSetName -eq 'File') {
    $inputFull=[IO.Path]::GetFullPath($InputPath)
    if ((Get-Item -LiteralPath $inputFull).Length -gt $limit) { throw 'CSV exceeds bounded export size.' }
    $csv = [IO.File]::ReadAllText($inputFull,[Text.Encoding]::ASCII)
} else {
    $serial = [IO.Ports.SerialPort]::new($Port,115200,[IO.Ports.Parity]::None,8,[IO.Ports.StopBits]::One)
    $serial.Handshake = [IO.Ports.Handshake]::None
    $serial.DtrEnable = $true
    $serial.ReadTimeout = 100
    $serial.WriteTimeout = 2000
    $serial.Encoding = [Text.Encoding]::ASCII
    $data = [Text.StringBuilder]::new()
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $lastDataAt = -1
    $complete = $false
    $tail = ''
    try {
        $serial.Open()
        Start-Sleep -Milliseconds 300
        $serial.DiscardInBuffer()
        $serial.Write("$command`n")
        while ($clock.ElapsedMilliseconds -lt 600000) {
            if ($serial.BytesToRead -gt 0) {
                $chunk = $serial.ReadExisting()
                if ($data.Length + $chunk.Length -gt $limit) { throw 'Response exceeds bound; no file saved.' }
                [void]$data.Append($chunk)
                $lastDataAt = $clock.ElapsedMilliseconds
                $tail += $chunk
                if ($tail.Length -gt 512) { $tail = $tail.Substring($tail.Length-512) }
                if ($tail -match '(?m)^ERROR [^\r\n]+\r?\n$') { throw ("Device: "+$Matches[0].Trim()) }
                if ($mode -eq 'csv') {
                    # Both old 11/14-column flash reports and new daily report terminators.
                    if ($tail -match '(?m)^(?:\d+,\d+,export_end(?:,*)|\d+,00000000,0,+export_end,\d+)\r?\n$') {$complete=$true;break}
                } elseif ($mode -eq 'list') {
                    if ($tail -match '(?m)^DAYS_END\r?\n$') {$complete=$true;break}
                } elseif ($tail -match '(?m)^LOG backend=[^\r\n]+\r?\n$') {$complete=$true;break}
            } elseif ($lastDataAt -ge 0 -and ($clock.ElapsedMilliseconds - $lastDataAt) -gt 20000) {
                throw 'Incomplete response: USB stream stopped before completion. No file saved.'
            } elseif ($lastDataAt -lt 0 -and $clock.ElapsedMilliseconds -gt 30000) {
                throw 'No reply. Check COM port, close other serial tools, and verify preview.3 for new commands.'
            }
            Start-Sleep -Milliseconds 15
        }
    } finally {
        if ($serial.IsOpen) {$serial.Close()}
        $serial.Dispose()
    }
    if (-not $complete) {throw 'Incomplete response: timed out before completion. No file saved.'}
    $csv=$data.ToString()
}
if ($mode -eq 'status') {
    if ($csv -notmatch '^LOG backend=(SD|FLASH|NONE) healthy=[01] sd_mounted=[01] sd_failed=[01] pending=\d+ gaps=\d+ interval_ms=60000 loss_ms=6000\r?\n$') {throw 'Invalid storage status response.'}
    Write-Output $csv.Trim()
    return
}
if ($mode -eq 'list') {
    $lines=@($csv.TrimEnd([char[]]"`r`n") -split '\r?\n')
    if ($lines[-1] -cne 'DAYS_END') {throw 'Incomplete date list.'}
    foreach($line in $lines | Select-Object -SkipLast 1){
        if ($line -notmatch '^DAY (\d{4}-\d{2}-\d{2}|unsynced)$') {throw 'Invalid date list.'}
        Write-Output $Matches[1]
    }
    return
}
if (-not $csv.EndsWith("`n")) {throw 'Incomplete CSV: last line not terminated. No file saved.'}
$lines=@($csv -split "\r?\n")
if ($lines.Count -lt 3 -or $lines[-1] -ne ''){throw 'CSV has no completion row.'}
# Keep interior blank rows so corrupt streams cannot silently pass validation.
$lines=@($lines[0..($lines.Count-2)])
$expectedHeader=$lines[0]
$daily=$expectedHeader -ceq $dailyHeader
if (-not $daily -and $expectedHeader -cne $legacyHeader -and $expectedHeader -cne $extendedHeader) {throw 'Unexpected response: unsupported PC Stats CSV.'}
if (($Flash -and $daily) -or (($Date -or $Sd) -and -not $daily)) {throw 'Device returned the wrong storage format.'}
$columns=$expectedHeader.Split(',').Count
$events=@('sample','boot','new_run','telemetry_lost','telemetry_resumed','export_end')
if ($columns -eq 14){$events+=@('cable_sample','time_sync','cable_fault','cable_gap_warning')}
$samples=0;$boots=0
$marker=$lines[-1].Split(',')
$eventColumn=if($daily){12}else{2}
if($marker.Count -ne $columns -or $marker[$eventColumn] -cne 'export_end'){throw 'Missing final export_end row; no file saved.'}
if($daily){
    if($marker[0] -notmatch '^\d{1,5}$' -or $marker[13] -notmatch '^\d+$' -or $marker[1] -cne '00000000' -or $marker[2] -cne '0'){throw 'Invalid daily completion marker.'}
    $day=[int]$marker[0]
    if($day -ne 0 -and ($day -lt 18262 -or $day -gt 47482)){throw 'Invalid recording date ID.'}
    $endIndex=$csv.LastIndexOf($lines[-1],[StringComparison]::Ordinal)
    if($endIndex -lt 0 -or [Text.Encoding]::ASCII.GetByteCount($csv.Substring(0,$endIndex)) -ne [long]$marker[13]){throw 'Daily CSV byte count mismatch; no file saved.'}
    if($Date){
        $want=if($Date -eq 'unsynced'){0}else{[int](($parsed-[DateTime]'1970-01-01').TotalDays)}
        if($day -ne $want){throw 'Device exported a different recording date.'}
    }
}
for($i=1;$i -lt $lines.Count;$i++){
    $fields=$lines[$i].Split(',')
    if($fields.Count -ne $columns){throw "Malformed CSV row: expected $columns fields; got $($fields.Count)."}
    $event=$fields[$eventColumn]
    if($event -cnotin $events -or ($event -ceq 'export_end' -and $i -ne $lines.Count-1)){throw "Unexpected record type in CSV: $event."}
    if($daily){
        if($fields[0] -cne $marker[0] -or $fields[1] -notmatch '^[0-9A-Fa-f]{8}$' -or $fields[2] -notmatch '^\d+$' -or $fields[13] -notmatch '^\d+$'){throw 'Invalid daily recording row.'}
        if($event -cne 'export_end'){
            if($day -eq 0){if($fields[3] -ne ''){throw 'Unexpected UTC in unsynchronised data.'}}
            elseif($fields[3] -notmatch '^\d+$' -or [Math]::Floor([double]$fields[3]/86400000) -ne $day){throw 'UTC timestamp does not match selected day.'}
            for($j=4;$j -le 11;$j++){if($fields[$j] -ne '' -and $fields[$j] -notmatch '^\d+\.\d$'){throw 'Invalid telemetry field.'}}
        }
    } elseif($fields[0] -notmatch '^\d+$' -or $fields[1] -notmatch '^\d+$'){throw 'Malformed run or boot identifier.'}
    if($event -ceq 'sample'){$samples++}
    if($event -ceq 'boot'){$boots++}
}
$fullPath=[IO.Path]::GetFullPath($OutputPath)
$temp="$fullPath.$([Guid]::NewGuid().ToString('N')).partial"
try {
    [IO.File]::WriteAllText($temp,$csv,[Text.Encoding]::ASCII)
    Move-Item -LiteralPath $temp -Destination $fullPath -Force
} finally {if(Test-Path -LiteralPath $temp){Remove-Item -LiteralPath $temp -Force}}
Write-Host ("Saved {0} samples and {1} boot markers to {2} ({3} columns; {4})" -f $samples,$boots,$fullPath,$columns,$(if($daily){'SD day'}else{'flash journal'}))
Write-Host 'Uptime is per-boot; UTC is populated only where the device has valid time information.'
