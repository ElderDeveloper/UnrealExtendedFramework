# Copyright Moon Punch Games. All Rights Reserved.

# Replay one exact, 1,000-actor D3D12 qualification. No editor, driver or game required.
# Each directory must contain Comparison.csv, Decisions.csv and a Frames.zip with
# one flat subdirectory per case. Never trust a summary without checking its raw data.
param(
    [string]$Evidence = "$PSScriptRoot/Evidence/CurrentHardware/Scheduled",
    [ValidateSet('AboveNormal','Default')][string]$LaunchPriority = 'AboveNormal',
    [ValidateSet('Direct','Shared','Selector')][string[]]$SupportedMethods = ('Direct','Shared','Selector'),
    [int[]]$SupportedRatios = (0,10,20,30,40,50,60,70,80,90,100),
    [switch]$RequirePreparation, [switch]$RequireIdle, [switch]$RequireLoadSample, [switch]$RequirePrimedPairs,
    [ValidateRange(0,100)][int]$DiagnosticSweepThrough = 100,
    [string]$ExpectedSHA256 = ''
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
if (!$SupportedMethods.Count -or @($SupportedMethods | Sort-Object -Unique).Count -ne $SupportedMethods.Count) {
    throw 'Select at least one distinct presentation method.'
}
$allRatios = @(0,10,20,30,40,50,60,70,80,90,100)
if (!$SupportedRatios.Count -or ($SupportedRatios | Where-Object { $_ -notin $allRatios }) -or
    @($SupportedRatios | Sort-Object -Unique).Count -ne $SupportedRatios.Count) {
    throw 'Select distinct attack percentages in tens from 0 to 100.'
}
$excluded = @($allRatios | Where-Object { $_ -notin $SupportedRatios })
if ($excluded.Count) { Write-Warning "Outside the requested timing envelope: $($excluded -join ', ') percent. Replay checks still apply." }

# Every actor crosses its half-second step marker once per second. Use the fixed
# phase generator to verify the actual count at each tick, including the cut.
$steps = [int[]]::new(240)
for ($i=0; $i -lt 1000; ++$i) {
    $offset = if ($i%100 -ge 70) { ($i+0.314159)/1000 } else { ($i%16)/16.0 }
    $first = [int][math]::Ceiling((0.5-$offset)*60-1e-7)
    if ($first -le 0) { $first+=60 }
    for ($f=$first; $f -lt 240; $f+=60) { ++$steps[$f] }
}
for ($f=1; $f -lt 240; ++$f) { $steps[$f]+=$steps[$f-1] }

function Get-DeviceRows([IO.Compression.ZipArchive]$Zip, [string]$Path, [string]$CopyTo = '') {
    $entry = $Zip.GetEntry($Path)
    if (!$entry -or !$entry.Length -or $entry.Length -gt 16MB) { throw "Missing or invalid $Path" }
    # Copy only explicitly named CSVs. No path supplied by the archive is used for extraction.
    if ($CopyTo) {
        $file = Join-Path $CopyTo (Split-Path $Path -Leaf)
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,$file,$false)
        Import-Csv -LiteralPath $file
    } else {
        $reader = [IO.StreamReader]::new($entry.Open())
        try { $reader.ReadToEnd() | ConvertFrom-Csv } finally { $reader.Dispose() }
    }
}

function Test-DeviceValue($Object, [string]$Field, $Expected) {
    if ([string]::IsNullOrEmpty($Object.$Field) -or $Object.$Field -ne [string]$Expected) {
        throw "$label $Field expected $Expected, observed $($Object.$Field)"
    }
}

function Test-DeviceTrace($Frames,$Events,$Plans,$Summary,$Result) {
    $percent = [int]$Result.percent
    $miss = $suite -ne 'Warm'
    $select = $Result.method -eq 'Selector'
    if ($Frames.Count -ne 240 -or $Events.Count -ne 240 -or ($select -and $Plans.Count -ne 240)) {
        throw "Missing ticks in $label"
    }
    $previous = 1
    $fallback = 0
    $replay = for ($i=0; $i -lt 240; ++$i) {
        $row = $Frames[$i]
        $ev = $Events[$i]
        $admitted = if ($i -ge 93) { 10*$percent } else { 0 }
        $hit = if ($i -ge 120) { 5*$percent } else { 0 }
        if ($row.frame -ne "$i" -or $ev.frame -ne "$i" -or $row.instances -ne '1000' -or
            $row.sourceSeconds -notmatch '^\d+(\.\d+)?$' -or [math]::Abs([double]$row.sourceSeconds-$i/60.0) -gt 1e-8 -or
            $row.layered -ne [string]($admitted-$hit) -or $ev.admitted -ne "$admitted" -or $ev.steps -ne [string]$steps[$i] -or
            $ev.interruptions -ne "$hit" -or $ev.contacts -ne "$hit" -or $ev.texture_bytes -ne '0' -or
            $ev.event_hash -notmatch '^[0-9a-f]{8}$' -or $row.commandHash -notmatch '^[0-9a-f]{8}$' -or
            $ev.failed -ne '0' -or $ev.ticket_conflicts -ne '0' -or $ev.premature_reads -ne '0' -or
            $ev.fallback -notin '0','1' -or $ev.fallback -ne $row.pageFallback -or $ev.paged -notin '0','1' -or
            $ev.revision -notmatch '^\d+$' -or $row.reused -notin '0','1') { throw "Invalid replay in $label at tick $i" }
        if ((!$miss -or $i -lt 120) -and ($ev.fallback -ne '0' -or $ev.paged -ne '0' -or $ev.read_groups -ne '0')) {
            throw "Unexpected streaming in $label at tick $i"
        }
        if ($miss -and $i -ge 120 -and ($ev.fallback -eq $ev.paged -or
            ($i -eq 120 -and $ev.fallback -ne '1') -or ($i -eq 239 -and $ev.paged -ne '1'))) {
            throw "Missing cold fallback or recovery in $label at tick $i"
        }
        $fallback += [int]$ev.fallback
        foreach ($field in 'frameMs','gameMs','renderMs','gpuMs','submitMs','poses','paletteBytes','uploadBytes') {
            if ($row.$field -notmatch '^\d+(\.\d+)?$') { throw "Invalid $field in $label at tick $i" }
        }
        if ([int]$row.poses -lt 1 -or [int]$row.poses -gt 1000 -or [long]$row.paletteBytes -ne 336*[int]$row.poses -or
            ($Result.method -eq 'Direct' -and $row.poses -ne '1000') -or
            ($row.reused -eq '1' -and ([int]$ev.revision -ne $previous -or [long]$row.uploadBytes)) -or
            ($row.reused -eq '0' -and ([int]$ev.revision -le $previous -or ![long]$row.uploadBytes))) {
            throw "Invalid packet in $label at tick $i"
        }
        $previous = [int]$ev.revision
        if ($select) {
            $p = $Plans[$i]
            if ($p.frame -ne "$i" -or $p.revision -ne $ev.revision -or $p.poses -ne $row.poses -or
                $p.upload_B -ne $row.uploadBytes -or $p.palette_B -ne $row.paletteBytes -or $p.fallback -ne $ev.fallback -or
                $p.stage -notin 'warm','unavailable','forced_direct','forced_shared','observe','deficit_probe','automatic' -or
                $p.shared -notin '0','1' -or ($p.stage -eq 'forced_shared' -and $p.shared -ne '1') -or
                ($p.shared -eq '1' -and $p.stage -ne 'forced_shared' -and
                    ($p.stage -ne 'automatic' -or $p.measured -ne '1' -or $p.feasible -ne '1'))) {
                throw "Invalid selector action in $label at tick $i"
            }
        }
        "$($row.commandHash)/$($ev.event_hash)/$($ev.steps)/$($ev.contacts)"
    }
    $trace = $replay -join ','
    if ($references.ContainsKey($percent) -and $references[$percent] -cne $trace) { throw "Replay disagreement in $label" }
    $references[$percent] = $trace
    Test-DeviceValue $Result 'fallbackFrames' $fallback
    Test-DeviceValue $Result 'steps' $steps[-1]
    Test-DeviceValue $Result 'contact' (5*$percent)
    Test-DeviceValue $Result 'interrupted' (5*$percent)
    Test-DeviceValue $Result 'admitted' (10*$percent)
    Test-DeviceValue $Result 'eventHash' $Events[-1].event_hash
    Test-DeviceValue $Result 'commandHash' $Frames[-1].commandHash
    Test-DeviceValue $Summary 'commandHash' $Frames[-1].commandHash
}

function Test-DevicePasses($Passes,$Life,$Events,$Result) {
    if ($Life.Count -ne 1) { throw "Expected one retirement record in $label" }
    $end = $Life[0]
    Test-DeviceValue $end 'retired' 1
    foreach ($field in 'bad_stamps','conflicts','early_reads','reserved_bytes','discarded') { Test-DeviceValue $end $field 0 }
    Test-DeviceValue $end 'final_revision' $Events[-1].revision
    Test-DeviceValue $end 'verified_revision' $Events[-1].revision
    Test-DeviceValue $end 'reads' $end.released
    Test-DeviceValue $end 'uploads' $end.uploaded
    Test-DeviceValue $Result 'readGroups' $end.reads
    Test-DeviceValue $Result 'uploads' $end.uploaded
    if ($suite -ne 'Warm' -and ([int]$end.reads -le 0 -or [int]$end.uploaded -le 0)) { throw "Missing streamed pages in $label" }

    # Initial revision 1 precedes tick zero. Reusing a packet for several epochs
    # only needs the original solve stamp. A cut can skip a staged revision.
    $submitted = [Collections.Generic.HashSet[string]]::new()
    [void]$submitted.Add('1')
    foreach ($tick in $Events) { [void]$submitted.Add($tick.revision) }
    $verified = [Collections.Generic.HashSet[string]]::new()
    $views = [Collections.Generic.HashSet[string]]::new()
    $shaders = [Collections.Generic.HashSet[string]]::new()
    $bindings = $peakVertices = $peakDrawn = $stampCount = 0
    foreach ($p in $Passes) {
        if (!$submitted.Contains($p.revision)) { throw "Unknown GPU revision $($p.revision) in $label" }
        if ($p.shader -eq 'EAnimGPU') {
            if ($p.verified -ne '1') { throw "Bad GPU stamp in $label" }
            [void]$verified.Add($p.revision)
            ++$stampCount
        } elseif ($p.shader -eq 'EAnimView') {
            [void]$views.Add($p.revision)
        } elseif ([int]$p.frame -lt 240 -and [int]$p.drawn -gt 0 -and [int]$p.vertices -gt 0) {
            ++$bindings
            [void]$shaders.Add($p.shader)
            $peakVertices = [math]::Max($peakVertices,[int]$p.vertices)
            $peakDrawn = [math]::Max($peakDrawn,[int]$p.drawn)
        }
    }
    if (!$submitted.SetEquals($verified) -or !$submitted.SetEquals($views) -or $peakDrawn -ne 1000 -or
        !$shaders.Contains('EAnimVelocity') -or !$shaders.Contains('EAnimBasePass') -or !$shaders.Contains('EAnimShadow')) {
        throw "Missing view, GPU revision or raster binding in $label"
    }
    Test-DeviceValue $end 'verified' $stampCount
    Test-DeviceValue $Result 'gpuVerified' $stampCount
    Test-DeviceValue $Result 'peakBindingVertices' $peakVertices
    Test-DeviceValue $Result 'peakDrawn' $peakDrawn
    Test-DeviceValue $Result 'bindings' $bindings
    Test-DeviceValue $Result 'shaders' (($shaders | Sort-Object) -join '/')
}

function Get-DeviceTiming($Frames,$Summary,$Result) {
    # Reproduce AnimationTrialMode's 210 warm samples and exact percentile indices.
    $warm = $Frames[30..239]
    $costs = @{}
    foreach ($field in 'frameMs','gameMs','renderMs','gpuMs','submitMs') {
        [double[]]$values = $warm.$field
        [array]::Sort($values)
        $costs[$field]=$values
    }
    $peakUpload = ($Frames | Measure-Object uploadBytes -Maximum).Maximum
    Test-DeviceValue $Result 'peakUpload' ([long]$peakUpload)
    Test-DeviceValue $Result 'peakPalettes' ([long]($Frames | Measure-Object paletteBytes -Maximum).Maximum)
    $run = $worst = 0
    $elapsed = $recovery = 0.0
    foreach ($sample in $warm) {
        if ([double]$sample.frameMs -gt 16.67) {
            ++$run
            $elapsed += [double]$sample.frameMs
            $worst = [math]::Max($worst,$run)
            $recovery = [math]::Max($recovery,$elapsed)
        } else { $run=0; $elapsed=0.0 }
    }
    $actual = @{
        p50=$costs.frameMs[105];p95=$costs.frameMs[199];p99=$costs.frameMs[207];max=$costs.frameMs[-1]
        game95=$costs.gameMs[199];render95=$costs.renderMs[199];gpu95=$costs.gpuMs[199]
        recoveryMs=$recovery;overruns=$worst
    }
    foreach ($key in $actual.Keys) {
        # Summaries store three decimals. Frame CSVs retain six.
        if ($Summary.$key -notmatch '^\d+(\.\d+)?$' -or [math]::Abs([double]$Summary.$key-$actual[$key]) -gt .00061) {
            throw "Raw $key disagrees with summary in $label"
        }
        Test-DeviceValue $Result $key $Summary.$key
    }
    if ($actual.p95 -le 0 -or $actual.game95 -le 0 -or $actual.render95 -le 0 -or $actual.gpu95 -le 0) {
        throw "Missing timing in $label"
    }
    Test-DeviceValue $Summary 'instances' 1000
    Test-DeviceValue $Summary 'workload' 'Mixed'
    Test-DeviceValue $Result 'peakMiB' $Summary.peakMiB
    $reported = [double]$Summary.p95 -le 16.67 -and [double]$Summary.p99 -le 20 -and [double]$Summary.max -le 33.34 -and
        [int]$Summary.overruns -le 2 -and [double]$Summary.recoveryMs -le 50
    Test-DeviceValue $Result 'withinLimits' $reported
    $checks = @{
        p95=16.67;p99=20;max=33.34;overruns=2;recoveryMs=50
        game95=2;render95=2;gpu95=4
    }
    $failed = @(foreach ($key in $checks.Keys) {
        if ($actual[$key] -gt $checks[$key]) { "$key=$($actual[$key])" }
    })
    if ($peakUpload -gt 8MB) { throw "Upload budget exceeded in $label" }
    $change = 0.0
    $rawChange = 0.0
    if ($suite -eq 'Warm') {
        if ($Result.run -eq '1') {
            $firstP95[$Result.method] = [double]$Summary.p95
            $firstRawP95[$Result.method] = [double]$actual.p95
        } else {
            $base95 = $firstP95[$Result.method]
            $change = 100*[math]::Abs([double]$Summary.p95-$base95)/$base95
            Test-DeviceValue $Result 'repeatable' ($change -le 5)
            # Validate the archived comparison above at its published precision.
            # Also reject a spread hidden by rounding both p95s to milliseconds with three decimals.
            $rawBase = $firstRawP95[$Result.method]
            $rawChange = 100*[math]::Abs([double]$actual.p95-$rawBase)/$rawBase
            if ($change -gt 5 -or $rawChange -gt 5) {
                $failed += "p95 change=$([math]::Round($change,4))% raw=$([math]::Round($rawChange,4))%"
            }
        }
    }
    if ($Result.changePercent -notmatch '^\d+(\.\d+)?$' -or [math]::Abs($change-[double]$Result.changePercent) -gt .000051) {
        throw "Wrong p95 difference in $label"
    }
    $timed = $Result.method -in $SupportedMethods -and
        ($suite -eq 'Warm' -or ($suite -eq 'Stress' -and [int]$Result.percent -in $SupportedRatios))
    if ($failed.Count) {
        $message = "$label $($failed -join ', ')"
        if ($timed) { $violations.Add($message) } else { Write-Warning "Diagnostic timing only: $message" }
    }
    [pscustomobject]@{
        suite=$suite; caseId=$id; timed=$timed; p95=$actual.p95; p99=$actual.p99; maximum=$actual.max
        game95=$actual.game95; render95=$actual.render95; gpu95=$actual.gpu95; peakUpload=$peakUpload
        changePercent=[math]::Round($rawChange,4); limitFailures=$failed.Count
    }
}

# Explicitly replay a contiguous prefix from an interrupted sweep. Verify all
# three paths at every captured ratio and fail qualification even if they pass.
if ($DiagnosticSweepThrough -notin $allRatios) { throw 'Expected a sweep endpoint in tens.' }
if ($DiagnosticSweepThrough -lt 100) {
    $allRatios = @($allRatios | Where-Object { $_ -le $DiagnosticSweepThrough })
    $SupportedRatios = $allRatios
    $SupportedMethods = 'Direct','Shared','Selector'
    Write-Host "Incomplete sweep through $DiagnosticSweepThrough percent. Diagnostic replay only."
}
$references = @{}
$firstP95 = @{}
$firstRawP95 = @{}
$violations = [Collections.Generic.List[string]]::new()
$binary = $ExpectedSHA256
$peakCharge = 0L
$temp = (Resolve-Path -LiteralPath $env:TEMP).Path
$name = 'EA-VerifyDevice-'+[guid]::NewGuid().ToString('N')
$work = (New-Item -ItemType Directory -Path (Join-Path $temp $name)).FullName
try {
    $timings = foreach ($suite in 'Warm','Stress','Storage') {
        $folder = Join-Path $Evidence $suite
        $out = (New-Item -ItemType Directory -Path (Join-Path $work $suite)).FullName
        $ratios = if ($suite -eq 'Stress') { $allRatios } elseif ($suite -eq 'Warm') { 0 } else { 100 }
        $runs = if ($suite -eq 'Warm') { 2 } else { 1 }
        $expected = @(foreach ($method in 'Direct','Shared','Selector') {
            foreach ($ratio in $ratios) {
                foreach ($run in 1..$runs) { "$method-$ratio-$run" }
            }
        })
        $rows = @(Import-Csv -LiteralPath "$folder/Comparison.csv")
        if ($rows.Count -ne $expected.Count) { throw "Expected $($expected.Count) cases in $suite" }
        Copy-Item -LiteralPath "$folder/Comparison.csv" -Destination $out
        $matrix = @{}
        foreach ($r in $rows) {
            $id = "$($r.method)-$($r.percent)-$($r.run)"
            if (!$binary) { $binary = $r.binary }
            if ($RequireLoadSample -and ($r.cpuBefore -notmatch '^\d+$' -or $r.gpuBefore -notmatch '^\d+$' -or
                [int]$r.cpuBefore -gt 100 -or [int]$r.gpuBefore -gt 100 -or $r.idleWaitMs -ne '0')) {
                throw "Expected an immediate launch with a recorded CPU and GPU observation for $suite/$id"
            }
            if ($RequireIdle -and ($r.cpuBefore -notmatch '^\d+$' -or $r.gpuBefore -notmatch '^\d+$' -or
                $r.idleWaitMs -notmatch '^\d+$' -or [int]$r.idleWaitMs -lt 750 -or
                [int]$r.cpuBefore -gt 40 -or [int]$r.gpuBefore -gt 20)) {
                throw "Unverified CPU/GPU launch conditions for $suite/$id"
            }
            # Original comparison files predate the explicit scheduling option.
            $priority = if ($r.launchPriority) { $r.launchPriority } else { 'Default' }
            if ($priority -ne $LaunchPriority) { throw "Unexpected launch priority for $suite/$id" }
            if ($r.binary -notmatch '^[0-9A-Fa-f]{64}$' -or $r.binary -ne $binary -or $r.actors -ne '1000' -or
                $r.forcedMiss -ne [string]($suite -ne 'Warm') -or $r.textureBytes -ne '0' -or
                $id -cnotin $expected -or $matrix.ContainsKey($id)) { throw "Unexpected case or binary in $suite/$id" }
            $matrix[$id]=$r
        }
        $zip = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath "$folder/Frames.zip").Path)
        try {
            $names = [Collections.Generic.HashSet[string]]::new()
            foreach ($entry in $zip.Entries) {
                if (!$entry.Name) { continue }
                if (!$names.Add($entry.FullName) -or ($entry.FullName.Split('/')[0] -cnotin $expected)) {
                    throw "Unexpected or duplicate entry $suite/$($entry.FullName)"
                }
            }
            foreach ($id in $expected) {
                $label = "$suite/$id"
                $r = $matrix[$id]
                $dst = (New-Item -ItemType Directory -Path "$out/$id/Saved/Trial" -Force).FullName
                $packet = "$id/Frames-1000-$($r.method)-Mixed-$($r.percent).csv"
                $frames = @(Get-DeviceRows $zip $packet $dst)
                $events = @(Get-DeviceRows $zip "$id/Stress.csv" $dst)
                $retired = @(Get-DeviceRows $zip "$id/Retirement.csv" $dst)
                $summary = @(Get-DeviceRows $zip "$id/AnimationTrial.csv")
                if ($summary.Count -ne 1) { throw "Expected one timing summary in $label" }
                $passes = @(Get-DeviceRows $zip "$id/CrowdPasses.csv")
                if ($RequirePreparation -or $RequirePrimedPairs -or $r.PSObject.Properties['preparationMs']) {
                    $ready = @(Get-DeviceRows $zip "$id/Preparation.csv")
                    if ($ready.Count -ne 1 -or [int]$ready[0].preparation_ticks -lt 1 -or
                        $ready[0].preparation_ms -notmatch '^\d+\.\d+$' -or
                        !($passes | Where-Object { $_.frame -eq '-1' -and $_.shader -eq 'EAnimView' -and $_.revision -eq '1' } | Select-Object -First 1)) {
                        throw "Missing initial view or preparation timing in $label"
                    }
                    if (($RequirePrimedPairs -and $suite -eq 'Warm') -or $ready[0].primed -eq '1') {
                        $initial = @($passes | Where-Object { $_.frame -eq '-1' -and $_.shader -eq 'EAnimView' -and $_.revision -eq '1' })
                        if ($suite -ne 'Warm' -or $ready[0].primed -ne '1' -or $initial.Count -ne [int]$ready[0].initial_views -or
                            @($initial.epoch | Sort-Object -Unique).Count -lt 240) { throw "Incomplete initial view priming in $label" }
                    }
                    Test-DeviceValue $r 'preparationMs' $ready[0].preparation_ms
                }
                $plans = @()
                if ($r.method -eq 'Selector') {
                    $kind = if ($suite -eq 'Warm') { 'Normal' } else { 'Miss' }
                    $plans = @(Get-DeviceRows $zip "$id/Selector-1000-Mixed-$($r.percent)-$kind.csv" $dst)
                }
                Test-DeviceTrace $frames $events $plans $summary[0] $r
                Test-DevicePasses $passes $retired $events $r
                if ($suite -eq 'Storage') {
                    Get-DeviceRows $zip "$id/Residency.csv" $dst | Out-Null
                    Get-DeviceRows $zip "$id/ResidencySummary.csv" $dst | Out-Null
                    $storage = & "$PSScriptRoot/VerifyResidency.ps1" -CaseFolder $dst
                    if ($storage.pass -ne '1') { throw "Residency failed in $label" }
                    $peakCharge = [math]::Max($peakCharge,[long]$storage.charged)
                }
                Get-DeviceTiming $frames $summary[0] $r
            }
        } finally { $zip.Dispose() }

        # Regenerate all decision groups from the same simulation ticks using the
        # original comparison utility, including intervals separated by a cold miss.
        & "$PSScriptRoot/CompareSelector.ps1" -Results $out | Out-Null
        $decisions = @(Import-Csv -LiteralPath "$folder/Decisions.csv" | ConvertTo-Csv -NoTypeInformation)
        $rebuilt = @(Import-Csv -LiteralPath "$out/Decisions.csv" | ConvertTo-Csv -NoTypeInformation)
        if ($decisions.Count -ne $rebuilt.Count -or ($decisions -join "`n") -cne ($rebuilt -join "`n")) {
            throw "Recreated selector decisions differ from $suite/Decisions.csv"
        }
    }
} finally {
    $resolved = (Resolve-Path -LiteralPath $work).Path
    if ($resolved -ne (Join-Path $temp $name) -or (Split-Path $resolved -Parent) -ne $temp -or
        ((Get-Item -LiteralPath $resolved).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Refusing cleanup outside verifier scratch directory $work"
    }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}

foreach ($g in $timings | Group-Object suite) {
    $cases = @($g.Group | Where-Object timed)
    [pscustomobject]@{
        suite=$g.Name; replayed=$g.Count; timed=$cases.Count
        failed=@($cases | Where-Object { $_.limitFailures }).Count
        worstP95=($cases | Measure-Object p95 -Maximum).Maximum
        worstP99=($cases | Measure-Object p99 -Maximum).Maximum
        worstMax=($cases | Measure-Object maximum -Maximum).Maximum
        game95=($cases | Measure-Object game95 -Maximum).Maximum
        render95=($cases | Measure-Object render95 -Maximum).Maximum
        gpu95=($cases | Measure-Object gpu95 -Maximum).Maximum
        upload=($g.Group | Measure-Object peakUpload -Maximum).Maximum
        noise=($cases | Measure-Object changePercent -Maximum).Maximum
    }
}
Write-Host "Verified binary $binary. Maximum charged animation storage $peakCharge bytes."
Write-Host "Timing checked for $($SupportedMethods -join ', ') at $($SupportedRatios -join ', ') percent attacks. All methods passed replay and resource checks. Residency timing is diagnostic."
if ($violations.Count) { throw "Device timing limits exceeded for $($violations.Count) cases. $($violations -join ' | ')" }
if ($DiagnosticSweepThrough -lt 100) { throw 'Incomplete attack sweep cannot qualify performance.' }
