# Copyright Moon Punch Games. All Rights Reserved.

# Recheck the retained evidence without requiring Unreal, a GPU or any installed project.
param([string]$Evidence = "$PSScriptRoot/Evidence/Qualification", [switch]$RequirePerformance)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem

function Read-TrialRows([IO.Compression.ZipArchive]$Archive, [string]$Name) {
    $entry = $Archive.GetEntry($Name)
    if (!$entry) { throw "Missing $Name" }
    $reader = [IO.StreamReader]::new($entry.Open())
    try { $reader.ReadToEnd() | ConvertFrom-Csv } finally { $reader.Dispose() }
}

$builds = Import-Csv "$Evidence/Builds.csv"
$automation = @(Import-Csv "$Evidence/Automation.csv")
foreach ($mode in 'FinalCPU','FinalGPU','Installed') {
    $runs = if ($mode -eq 'Installed') { Import-Csv "$Evidence/Installed.csv" } else { $automation | Where-Object mode -eq $mode }
    $expected = if ($mode -eq 'FinalGPU') { 55 } else { 48 }
    if ($runs.Count -ne $expected -or @($runs.test | Sort-Object -Unique).Count -ne $expected -or
        ($runs | Where-Object result -ne 'Success')) { throw "Missing or failed automation in $mode" }
}
foreach ($suite in 'Prepared','Repeat') {
    $views = @(Import-Csv "$Evidence/$suite/ViewMatrix.csv")
    $loads = @(Import-Csv "$Evidence/$suite/ViewPipelines.csv")
    if ($views.Count -ne 7 -or $loads.Count -ne 7 -or ($views | Measure-Object ImageMatches -Sum).Sum -ne 20 -or
        ($views | Where-Object { $_.Status -ne 'Passed' -or $_.GPUStamps -ne 231 }) -or
        ($loads | Where-Object { $_.ReadGroups -ne $_.Retired -or $_.Remaining -ne 0 -or $_.Contacts -ne 1 -or
             $_.AnimationLate -ne 0 -or $_.AnimationMisses -ne 0 -or $_.MissingShaders -ne 0 })) {
        throw "Incomplete views in $suite"
    }
}
function Test-TrialReservationExceeded($Row) {
    [double]$Row.game95 -gt 2 -or [double]$Row.render95 -gt 2 -or
        [double]$Row.gpu95 -gt 4 -or [long]$Row.peakUpload -gt 8MB
}
$metrics = foreach ($suite in 'Initial','Timing','Warm','Small','SmallRepeat','SmallStress','Stress') {
    $folder = Join-Path $Evidence $suite
    $rows = @(Import-Csv "$folder/Comparison.csv")
    $stress = $suite.EndsWith('Stress')
    $config = if ($suite -eq 'Timing') { 'Development' } else { 'Shipping' }
    $exe = @($builds | Where-Object { $_.config -eq $config -and $_.file -like '*.exe' })
    $runs = if ($stress -or $config -eq 'Development') { 1 } elseif ($suite -eq 'SmallRepeat') { 3 } else { 2 }
    $expected = if ($stress) { 33 } else { 4*$runs }
    $total = if ($suite.StartsWith('Small')) { 1000 } else { 5000 }
    if ($exe.Count -ne 1 -or $rows.Count -ne $expected) { throw "Incomplete $suite" }
    $frames = [IO.Compression.ZipFile]::OpenRead((Resolve-Path "$folder/Frames.zip").Path)
    $seen = @{}
    $hashes = @{}
    try {
        foreach ($case in $rows) {
            $id = "$($case.method)-$($case.percent)-$($case.run)"
            $key = [int]$case.percent
            if ($case.binary -ne $exe[0].sha256 -or $case.actors -ne $total -or $seen[$id] -or
                $key -lt 0 -or $key -gt 100 -or $key%10 -or (!$stress -and $key) -or
                $case.method -notin 'Direct','Shared','Selector','Texture' -or ($stress -and $case.method -eq 'Texture') -or
                [int]$case.run -lt 1 -or [int]$case.run -gt $runs) { throw "Bad case $suite/$id" }
            $seen[$id] = $true
            $life = Read-TrialRows $frames "$id/Retirement.csv"
            $events = @(Read-TrialRows $frames "$id/Stress.csv")
            $samples = @(Read-TrialRows $frames "$id/Frames-$total-$($case.method)-Mixed-$key.csv")
            $hit = $total*$key/200
            if ($life.retired -ne 1 -or $life.bad_stamps -ne 0 -or $life.reads -ne $life.released -or
                $life.reserved_bytes -ne 0 -or $life.conflicts -ne 0 -or $life.early_reads -ne 0 -or
                $life.verified -ne $case.gpuVerified -or ($case.method -ne 'Texture' -and $life.verified -ne 241) -or
                $events.Count -ne 240 -or $samples.Count -ne 240 -or $events[-1].event_hash -ne $case.eventHash -or
                $samples[-1].commandHash -ne $case.commandHash -or $events[119].contacts -ne 0 -or
                $events[120].contacts -ne $hit -or $events[-1].contacts -ne $hit -or $events[-1].interruptions -ne $hit -or
                ($stress -and ($events[120].fallback -ne 1 -or $events[-1].paged -ne 1))) { throw "Bad retirement or cues in $suite/$id" }
            $stream = for ($i=0; $i -lt 240; ++$i) {
                $e = $events[$i]
                if ($e.frame -ne $i -or $samples[$i].frame -ne $i -or $e.premature_reads -ne 0 -or $e.ticket_conflicts -ne 0) {
                    throw "Bad frame $suite/$id/$i"
                }
                "$($samples[$i].commandHash)/$($e.steps)/$($e.contacts)/$($e.event_hash)"
            }
            $sequence = $stream -join ','
            if ($hashes.ContainsKey($key) -and $hashes[$key] -ne $sequence) { throw "Replay mismatch in $suite/$id" }
            $hashes[$key] = $sequence
        }
    } finally { $frames.Dispose() }
    [pscustomobject]@{
        suite=$suite; runs=$rows.Count
        frameFailures=@($rows | Where-Object withinLimits -ne 'True').Count
        noisyPairs=@($rows | Where-Object repeatable -eq 'False').Count
        overReservation=@($rows | Where-Object { Test-TrialReservationExceeded $_ }).Count
    }
}
$metrics
$providers = foreach ($suite in 'Shipping','Adjacent','FinalProviders') {
    $rows = @(Import-Csv "$Evidence/$suite/Combined.csv")
    $cloth = @(Import-Csv "$Evidence/$suite/Garments.csv")
    if ($rows.Count -ne 24 -or $cloth.Count -ne 24 -or ($cloth | Where-Object {
        $_.frames -ne 240 -or [double]$_.peak_seam_gap_cm -gt 0.001 -or [double]$_.peak_penetration_cm -gt 0.001
    })) { throw "Incomplete provider or garment result in $suite" }
    $frames = [IO.Compression.ZipFile]::OpenRead((Resolve-Path "$Evidence/$suite/ProviderFrames.zip").Path)
    try {
        $streams = @{}
        foreach ($row in $rows) {
            $id = $row.caseId
            $batch = "Combined-$($row.run)/$id"
            $n, $mode, $phase = $id.Split('-')
            $key = "$n-$phase"
            $p = @(Read-TrialRows $frames "$batch/ProviderCrowd.csv")
            $f = @(Read-TrialRows $frames "$batch/Frames-$id--1.csv")
            if ($p.Count -ne 240 -or $f.Count -ne 240 -or $f[-1].commandHash -ne $row.hash -or
                $p[-1].falls -ne 1 -or $p[-1].physical_joins -ne 1 -or $p[-1].recoveries -ne 1) {
                throw "Incomplete provider capture in $suite/$batch"
            }
            $replay = for ($i=0; $i -lt 240; ++$i) {
                $actor = $p[$i]
                $transfers = if ($i -lt 117) { 0 } else { [int]$n/500 - 1 }
                if ($actor.frame -ne $i -or $f[$i].frame -ne $i -or $actor.actors -ne $n -or
                    $actor.transfers -ne $transfers -or $actor.interrupted_owner -ne 'giver' -or
                    [double]$actor.seam_gap_cm -gt 0.001 -or [double]$actor.penetration_cm -gt 0.001 -or
                    [double]$actor.swept_width_cm -le 0 -or [double]$actor.swept_depth_cm -le 0 -or
                    [double]$actor.swept_height_cm -le 0) { throw "Provider mismatch in $suite/$batch/$i" }
                $f[$i].commandHash
            }
            $sequence = $replay -join ','
            if ($streams.ContainsKey($key) -and $streams[$key] -ne $sequence) { throw "Provider replay mismatch in $suite/$batch" }
            $streams[$key] = $sequence
        }
        if ($streams.Count -ne 6) { throw "Incomplete provider matrix in $suite" }
    } finally { $frames.Dispose() }
    foreach ($pair in $rows | Group-Object caseId) {
        if ($pair.Count -ne 2 -or $pair.Group[0].hash -ne $pair.Group[1].hash) { throw "Provider mismatch in $suite" }
    }
    [pscustomobject]@{
        suite=$suite; runs=$rows.Count
        frameFailures=@($rows | Where-Object withinFrameLimits -ne 'True').Count
        noisyPairs=@($rows | Where-Object { $_.run -eq 2 -and $_.withinNoise -ne 'True' }).Count
        overReservation=@($rows | Where-Object { Test-TrialReservationExceeded $_ }).Count
    }
}
$providers
# Report the observed small fixture separately. Never use this subset to waive a failing release check.
$attacks = @($metrics | Where-Object suite -eq 'SmallStress')
$small = @(Import-Csv "$Evidence/FinalProviders/Combined.csv" | Where-Object caseId -like '1000-*')
$passes = $small.Count -eq 8 -and $attacks.Count -eq 1 -and $attacks[0].runs -eq 33 -and
    !$attacks[0].frameFailures -and !$attacks[0].overReservation -and
    !($small | Where-Object { $_.withinFrameLimits -ne 'True' -or $_.withinNoise -ne 'True' -or
        (Test-TrialReservationExceeded $_) })
Write-Host "1,000 actors, attack sweep and final paired provider timing within reservations: $passes"
$pixels = @(Import-Csv "$Evidence/Shipping/PixelComparison.csv")
if ($pixels.Count -ne 5) { throw 'Incomplete native reference captures' }
$outliers = ($pixels | Measure-Object edgeSamplesOver1Px -Sum).Sum
Write-Host "Reference edges over 1 px: $outliers"
if ($RequirePerformance -and ($outliers -or (($metrics + $providers) | Where-Object {
    $_.noisyPairs -or $_.frameFailures -or $_.overReservation
}))) { throw 'Performance or image limits exceeded. See the individual results.' }
