# Copyright Moon Punch Games. All Rights Reserved.
# Check the opt-in 1000-actor exact stress capture from one Saved/Trial directory.
param([Parameter(Mandatory)][string]$CaseFolder)
$ErrorActionPreference = 'Stop'

function Read-StorageTable([string]$Name) {
    $rows = @(Import-Csv -LiteralPath (Join-Path $CaseFolder "$Name.csv"))
    if (!$rows.Count) { throw "No $Name samples in $CaseFolder" }
    $rows
}
function Read-StorageRecord([string]$Name) {
    $rows = @(Read-StorageTable $Name)
    if ($rows.Count -ne 1) { throw "Expected one $Name record" }
    $rows[0]
}
function Test-StorageValue($Record, [string]$Name, [long]$Expected) {
    if ($Record.$Name -notmatch '^\d+$' -or [long]$Record.$Name -ne $Expected) {
        throw "$Name expected $Expected, measured $($Record.$Name)"
    }
}

$s = Read-StorageRecord 'ResidencySummary'
$life = Read-StorageRecord 'Retirement'
$rows = @(Read-StorageTable 'Residency')
$events = @(Read-StorageTable 'Stress')
if ($events.Count -ne 240 -or $rows.Count -lt 245 -or $rows.Count -gt 301) { throw 'Incomplete storage coverage' }
Test-StorageValue $s 'samples' $rows.Count
Test-StorageValue $s 'limit' 512MB
Test-StorageValue $s 'published' 241
Test-StorageValue $life 'retired' 1
Test-StorageValue $life 'verified' 241
Test-StorageValue $life 'final_revision' $s.revision
Test-StorageValue $life 'verified_revision' $s.revision
Test-StorageValue $events[-1] 'revision' $s.revision
foreach ($field in 'bad_stamps','reserved_bytes','conflicts','early_reads') { Test-StorageValue $life $field 0 }
Test-StorageValue $life 'released' $life.reads
Test-StorageValue $life 'uploads' ([long]$life.uploaded+[long]$life.discarded)
if ([long]$s.pool) {
    Test-StorageValue $s 'pool' 1MB
    if (![long]$s.page_assets -or ![long]$s.peak_reserved -or ![long]$life.uploaded -or ![long]$life.reads -or
        $events[120].fallback -ne '1' -or $events[-1].paged -ne '1') { throw 'Expected a verified cold miss and recovery' }
}
if ([long]$s.peak_reserved -gt [long]$s.pool) { throw 'Streaming reservation over budget' }

$monotone = 'published','revision','proxy_peak','immutable_peak','history_peak','transient_peak','gpu_issued','packet_issued','upload_issued'
$required = @('frame','assets','inputs','players','cache','stream','diagnostics','cpu','reserved') + $monotone
$peakCPU = $peakReserved = 0L
for ($i=0; $i -lt $rows.Count; ++$i) {
    $r = $rows[$i]
    foreach ($field in $required) {
        if ($r.$field -notmatch '^\d+$') { throw "Invalid $field at tick $i" }
    }
    Test-StorageValue $r 'frame' $i
    Test-StorageValue $r 'assets' $s.assets
    Test-StorageValue $r 'cpu' ([long]$r.inputs+[long]$r.players+[long]$r.cache+[long]$r.stream+[long]$r.diagnostics)
    if (![long]$r.inputs -or ![long]$r.players -or ![long]$r.cache) { throw "Missing CPU storage at tick $i" }
    if ($i -lt 240) {
        Test-StorageValue $events[$i] 'frame' $i
        foreach ($field in 'failed','ticket_conflicts','premature_reads') { Test-StorageValue $events[$i] $field 0 }
    }
    if ($i) {
        foreach ($field in $monotone) {
            if ([long]$r.$field -lt [long]$rows[$i-1].$field) { throw "$field reset at tick $i" }
        }
    }
    $peakCPU = [math]::Max($peakCPU,[long]$r.cpu)
    $peakReserved = [math]::Max($peakReserved,[long]$r.reserved)
}
Test-StorageValue $s 'peak_cpu' $peakCPU
Test-StorageValue $s 'peak_reserved' $peakReserved
foreach ($field in $monotone) {
    $name = $field -replace '^(.+)_peak$','peak_$1'
    if (![long]$rows[-1].$field) { throw "No measured $field" }
    Test-StorageValue $s $name $rows[-1].$field
}
$padding = (4L*[long]$s.published+[long]$life.uploads)*65536L
$parts = [long]$s.assets+$peakCPU+$peakReserved+[long]$s.peak_proxy+[long]$s.peak_immutable+[long]$s.peak_history+[long]$s.peak_transient
$bound = [long]$s.assets+[long]$s.page_assets+[long]$s.pool+2L*($peakCPU+[long]$s.peak_proxy)+[long]$s.gpu_issued+
         [long]$s.packet_issued+2L*[long]$s.upload_issued+$padding
Test-StorageValue $s 'peak_parts' $parts
Test-StorageValue $s 'padding' $padding
Test-StorageValue $s 'charged' $bound
if ($parts -gt $bound -or $bound -gt [long]$s.limit -or $s.pass -ne '1') { throw "Failed storage budget in $CaseFolder" }
$s
