# Use a clean output folder per process. Run benchmark pairs serially on the same RHI.
param([Parameter(Mandatory)][string]$Package,
    [ValidateSet('Baseline','Stress','Probe','Timings','Storage','WarmPairs')][string]$Mode = 'Probe',
    [switch]$Shipping, [switch]$AboveNormal, [switch]$WaitForIdle, [switch]$RecordLoad, [switch]$PrimeViews,
    [switch]$Resume, [ValidateRange(1,900)][int]$IdleTimeoutSeconds=120,
    [ValidateRange(2,60)][int]$IdleSamples=2,
    [ValidateRange(1,5)][int]$Runs=1,
    [ValidateRange(100,10000)][int]$Population=5000)
$ErrorActionPreference='Stop'
if ($Mode -eq 'Timings' -and $Shipping) { throw 'GPU scope timestamps need a Development build.' }
if ($Mode -in 'Storage','WarmPairs' -and $Population -ne 1000) { throw 'This profile is limited to 1,000 actors.' }
if ($Mode -eq 'WarmPairs' -and $Runs -ne 2) { throw 'Use two independent runs for the warm comparison.' }
if ($PrimeViews -and $Mode -ne 'WarmPairs') { throw 'Initial view priming is reserved for warm pairs.' }
$root = (Resolve-Path (Join-Path $Package 'Windows/AnimationTrial')).Path
$binary = if ($Shipping) { 'AnimationTrial-Win64-Shipping.exe' } else { 'AnimationTrial.exe' }
$game = Join-Path $root "Binaries/Win64/$binary"
$prefix = if ($AboveNormal) { 'AboveNormal-' } else { '' }
if ($RecordLoad -and $WaitForIdle) { throw 'Choose a single load observation or an idle window.' }
if ($PrimeViews) { $prefix = "Primed-$prefix" }
if ($RecordLoad) { $prefix = "Observed-$prefix" }
if ($WaitForIdle) {
    $prefix = if ($IdleSamples -eq 2) { "Idle-$prefix" } else { "Idle$IdleSamples-$prefix" }
} elseif ($IdleSamples -ne 2) { throw 'IdleSamples requires WaitForIdle.' }
$dest = (New-Item -ItemType Directory -Force -Path "$root/Saved/Trial/$prefix$Mode-$Population").FullName
$build = (Get-FileHash -LiteralPath $game).Hash
$commands=@{}
$events=@{}
$first=@{}
$inv = [Globalization.CultureInfo]::InvariantCulture
$rows = [Collections.Generic.List[object]]::new()

$completed = @()
if ($Resume) {
    if (!($WaitForIdle -or $RecordLoad) -or $Mode -notin 'Storage','WarmPairs','Stress') { throw 'Resume requires a device suite with recorded load.' }
    if (Test-Path -LiteralPath "$dest/Comparison.csv") {
        $completed = @(Import-Csv -LiteralPath "$dest/Comparison.csv")
        $count = if ($Mode -eq 'Stress') { 33*$Runs } else { 3*$Runs }
        if ($completed.Count -gt $count) { throw 'Unexpected launches in existing suite.' }
    }
}
function Invoke-AnimationWorkload([string]$Method,[int]$Percent,[bool]$Miss,[int]$Run) {
    $tag = "$Method-$Percent-$Run"
    $case = (New-Item -ItemType Directory -Force -Path "$dest/$tag").FullName
    $out = "$case/Saved/Trial"
    $options = @('-RenderOffscreen','-d3d12','-Windowed','-ForceRes','-ResX=1920','-ResY=1080','-unattended',
        '-nosound','-nopause','-nosplash','-nop4','-TrialSmoke','-Measure','-TrialStress',
        "-Population=$Population","-Attacks=$Percent","-UserDir=$case","-abslog=$case/Trial.log")
    if ($PrimeViews) { $options += '-TrialPrimeViews' }
    if ($Method -eq 'Direct') { $options += '-Direct' }
    if ($Method -eq 'Selector') { $options += '-TrialSelector' }
    if ($Method -eq 'Texture') { $options += '-TexturePlayback' }
    if ($Mode -eq 'Timings') {
        if (Test-Path -LiteralPath "$case/Timing.utrace" -PathType Leaf) {
            Rename-Item -LiteralPath "$case/Timing.utrace" -NewName "Timing-$([guid]::NewGuid()).utrace"
        }
        $options += @('-TrialGPUTimings','-statnamedevents','-trace=default,gpu,file,loadtime',"-tracefile=$case/Timing.utrace")
    }
    if ($Mode -eq 'Storage') { $options += '-TrialResidency' }
    if ($Miss) { $options += '-ForceMiss' }
    # Resume only the completed prefix. Recompute the same metrics and event
    # comparisons from every retained capture, including those over budget.
    $prior = $completed[$rows.Count]
    if ($prior) {
        if ($prior.binary -ne $build -or "$($prior.method)-$($prior.percent)-$($prior.run)" -ne $tag) {
            throw "Different binary or workload order at $tag"
        }
        $load = [pscustomobject]@{cpu=$prior.cpuBefore;gpu=$prior.gpuBefore;waitMs=$prior.idleWaitMs}
        $start = [datetime]::MinValue
    } else {
        if ($Resume -and (Test-Path -LiteralPath "$case/Saved/AnimationTrial.csv")) {
            throw "Unreported previous launch at $tag. Preserve this batch and inspect the failed process."
        }
        $load = if ($RecordLoad) { & "$PSScriptRoot/WaitTrialIdle.ps1" -Tag $tag -ObserveOnly }
            elseif ($WaitForIdle) { & "$PSScriptRoot/WaitTrialIdle.ps1" -Tag $tag -TimeoutSeconds $IdleTimeoutSeconds -Consecutive $IdleSamples }
        $start=[datetime]::UtcNow
        if ($AboveNormal) {
            $exitCode = & "$PSScriptRoot/StartScheduledTrial.ps1" -Game $game -Options $options
        } else {
            & $game @options | Out-Null
            $exitCode = $LASTEXITCODE
        }
        if ($exitCode -ne 0) { throw "Exit $exitCode at $case" }
    }
    $frameFile = "Frames-$Population-$Method-Mixed-$Percent.csv"
    foreach ($file in 'Stress.csv','CrowdPasses.csv','Retirement.csv','../AnimationTrial.csv',$frameFile) {
        $item = Get-Item -LiteralPath "$out/$file"
        if (!$item.Length -or $item.LastWriteTimeUtc -lt $start) { throw "Empty or stale $tag/$file" }
    }
    if ($Method -ne 'Texture') {
        $prep = Get-Item -LiteralPath "$out/Preparation.csv"
        $ready = @(Import-Csv -LiteralPath $prep.FullName)
        if ($prep.LastWriteTimeUtc -lt $start -or $ready.Count -ne 1 -or [int]$ready[0].preparation_ticks -lt 1 -or
            [double]$ready[0].preparation_ms -lt 0) { throw "Invalid view preparation record in $tag" }
    }
    if ($PrimeViews -and ($ready[0].primed -ne '1' -or [int]$ready[0].initial_views -lt 240)) {
        throw "Incomplete initial view priming in $tag"
    }
    $f = @(Import-Csv -LiteralPath "$out/$frameFile")
    $s = @(Import-Csv -LiteralPath "$out/Stress.csv")
    $p = @(Import-Csv -LiteralPath "$out/CrowdPasses.csv")
    $lifetime = Import-Csv -LiteralPath "$out/Retirement.csv"
    if ($lifetime.retired -ne '1' -or [int]$lifetime.bad_stamps -or [long]$lifetime.reserved_bytes -or
        [long]$lifetime.conflicts -or [long]$lifetime.early_reads -or $lifetime.reads -ne $lifetime.released -or
        [long]$lifetime.uploads -ne ([long]$lifetime.uploaded+[long]$lifetime.discarded) -or
        ($Miss -and ([int]$lifetime.reads -lt 1 -or [int]$lifetime.uploaded -lt 1)) -or
        ($Method -ne 'Texture' -and ([int]$lifetime.verified -lt 1 -or $lifetime.final_revision -ne $lifetime.verified_revision))) {
        throw "Incomplete GPU or I/O retirement in $tag"
    }
    $summary = Import-Csv -LiteralPath "$case/Saved/AnimationTrial.csv"
    # Retirement repeats the final view. Count bindings observed only during the 240 sample ticks.
    $draws = @($p|Where-Object { [int]$_.frame -lt 240 -and [int]$_.drawn -gt 0 -and [int]$_.vertices -gt 0 })
    if ($f.Count -ne 240 -or $s.Count -ne 240 -or $s[-1].frame -ne '239' -or !$draws.Count -or
        $summary.commandHash -ne $f[-1].commandHash -or [int]$summary.instances -ne $Population -or
        ($Method -eq 'Texture' -and [int64]$s[-1].texture_bytes -le 0)) { throw "Incomplete capture at $case" }
    if ($Method -ne 'Texture' -and $Population -eq 1000 -and $Mode -in 'Stress','WarmPairs','Storage') {
        if (!($p | Where-Object { $_.frame -eq '-1' -and $_.shader -eq 'EAnimView' -and $_.revision -eq '1' } | Select-Object -First 1)) {
            throw "Missing initial view before tick zero in $tag"
        }
        # Retirement verifies the views that drew. Require coverage of the initial
        # revision and every subsequent packet as well, even under launch load.
        $published = [Collections.Generic.HashSet[string]]::new()
        [void]$published.Add('1')
        foreach ($sample in $s) { [void]$published.Add($sample.revision) }
        foreach ($shader in 'EAnimView','EAnimGPU') {
            $observed = @($p | Where-Object shader -eq $shader)
            if (!$observed.Count -or !$published.SetEquals([string[]]$observed.revision)) {
                throw "Incomplete $shader revision coverage in $tag"
            }
        }
    }
    $admitted = [int]$f[93].layered
    $survivors = [int]$f[120].layered
    if ([int]$s[119].contacts -ne 0 -or [int]$s[120].contacts -ne $survivors -or
        [int]$s[-1].contacts -ne $survivors -or [int]$s[-1].admitted -ne $admitted -or
        [int]$s[-1].interruptions -ne ($admitted-$survivors) -or [int]$s[-1].steps -le 0) { throw "Cue mismatch at $case" }
    if (@($s|Where-Object { [int]$_.failed -or [int]$_.premature_reads -or [int]$_.ticket_conflicts }).Count) {throw "Unsafe page lifetime at $case"}
    if ($Miss -and ($s[120].fallback -ne '1' -or $s[-1].paged -ne '1')) {throw "Cold transfer was not exercised at $case"}
    $cmd = $f.commandHash -join ','
    $evt = ($s|ForEach-Object { "$($_.steps)/$($_.contacts)/$($_.event_hash)" }) -join ','
    if ($commands.ContainsKey($Percent)) {
        if ($commands[$Percent] -ne $cmd -or $events[$Percent] -ne $evt) { throw "Discrete replay disagreement at $case" }
    } else { $commands[$Percent]=$cmd; $events[$Percent]=$evt }
    if ($Method -eq 'Selector') {
        $plans = @(Import-Csv -LiteralPath (Get-Item "$out/Selector-*.csv").FullName)
        if ($plans.Count -ne 240) { throw "Missing selector steps in $tag" }
        & "$PSScriptRoot/ReportSelector.ps1" -CaseFolder $out | Out-Null
    }
    if ($Mode -eq 'Timings') {
        $stamps = Get-Item -LiteralPath "$out/GPUScopes.csv"
        $capture = Get-Item -LiteralPath "$case/Timing.utrace"
        $gpu = @(Import-Csv -LiteralPath $stamps.FullName)
        if (!$capture.Length -or $capture.LastWriteTimeUtc -lt $start -or $stamps.LastWriteTimeUtc -lt $start -or !$gpu.Count -or
            ($Method -ne 'Texture' -and !($gpu | Where-Object scope -like '*EAnim.Solve*' | Select-Object -First 1))) {
            throw "Missing GPU timestamps for $tag"
        }
    }
    if ($Mode -eq 'Storage') {
        foreach ($record in 'Residency.csv','ResidencySummary.csv') {
            if ((Get-Item -LiteralPath "$out/$record").LastWriteTimeUtc -lt $start) { throw "Stale $record" }
        }
        & "$PSScriptRoot/VerifyResidency.ps1" -CaseFolder $out | Out-Null
    }
    $id = "$Method-$Percent"
    if (!$first.ContainsKey($id)) { $first[$id]=[double]$summary.p95 }
    $change = 100 * [math]::Abs([double]$summary.p95-$first[$id])/$first[$id]
    $valid = [double]$summary.p95 -le 16.67 -and [double]$summary.p99 -le 20 -and [double]$summary.max -le 33.34 -and
        [int]$summary.overruns -le 2 -and [double]$summary.recoveryMs -le 50
    $cold = ($f[0..29] | Measure-Object frameMs -Maximum).Maximum
    $row = [pscustomobject]@{
        method=$Method;actors=$Population;percent=$Percent;run=$Run;forcedMiss=$Miss
        launchPriority=if ($AboveNormal) { 'AboveNormal' } else { 'Default' }
        preparationMs=if ($Method -ne 'Texture') { $ready[0].preparation_ms } else { '' }
        cpuBefore=$load.cpu;gpuBefore=$load.gpu;idleWaitMs=$load.waitMs
        gpuVerified=$lifetime.verified;readGroups=$lifetime.reads;uploads=$lifetime.uploaded
        peakUpload=($f | Measure-Object uploadBytes -Maximum).Maximum
        peakPalettes=($f | Measure-Object paletteBytes -Maximum).Maximum
        textureBytes=$s[-1].texture_bytes;peakBindingVertices=($draws|Measure-Object vertices -Maximum).Maximum
        peakDrawn=($draws|Measure-Object drawn -Maximum).Maximum;bindings=$draws.Count;shaders=($draws.shader|Sort-Object -Unique) -join '/'
        steps=$s[-1].steps;admitted=$admitted;interrupted=$s[-1].interruptions;contact=$survivors
        fallbackFrames=@($s|Where-Object fallback -eq '1').Count;cutSubmitMs=$f[120].submitMs;intoCutMs=$f[120].frameMs;afterCutMs=$f[121].frameMs;secondAfterMs=$f[122].frameMs
        cold30Max=$cold.ToString('F4',$inv);p50=$summary.p50;p95=$summary.p95;p99=$summary.p99;max=$summary.max;overruns=$summary.overruns
        recoveryMs=$summary.recoveryMs;peakMiB=$summary.peakMiB;game95=$summary.game95;render95=$summary.render95;gpu95=$summary.gpu95
        withinLimits=$valid;changePercent=$change.ToString('F4',$inv);repeatable=if ($Run -gt 1){$change -le 5}else{''}
        commandHash=$summary.commandHash;eventHash=$s[-1].event_hash;binary=$build
    }
    if ($prior) {
        foreach ($prop in $row.PSObject.Properties) {
            if ([string]$prior.($prop.Name) -cne [string]$prop.Value) { throw "Retained $tag disagrees on $($prop.Name)" }
        }
        $rows.Add($row)
        Write-Output "Rechecked $tag"
        return
    }
    $rows.Add($row)
    $rows|Export-Csv -LiteralPath "$dest/Comparison.csv" -NoTypeInformation
    Write-Output "$tag  p95=$($summary.p95)  max=$($summary.max)  events=$($s[-1].event_hash)"
}

# Pair consecutive process launches at the same workload to reduce unrelated load drift.
# No failed pairs are replaced. The trace comparison below includes every warm-up tick.
if ($Mode -eq 'WarmPairs') {
    foreach ($kind in 'Direct','Shared','Selector') {
        foreach ($pass in 1,2) { Invoke-AnimationWorkload $kind 0 $false $pass }
    }
    return
}
for($pass=1; $pass -le $Runs; ++$pass) {
    if ($Mode -eq 'Storage') {
        foreach ($kind in 'Direct','Shared','Selector') { Invoke-AnimationWorkload $kind 100 $true $pass }
    }
    if ($Mode -in 'Baseline','Timings','Probe') {
        foreach ($kind in 'Texture','Direct','Shared','Selector') {Invoke-AnimationWorkload $kind 0 $false $pass}
    }
    if ($Mode -in 'Stress','Probe') {
        $levels = if ($Mode -eq 'Probe'){ @(100) }else{ @(0,10,20,30,40,50,60,70,80,90,100) }
        foreach($level in $levels) {
            if ($Mode -eq 'Probe') { $paths = @('Selector') } else { $paths=@('Shared','Direct','Selector') }
            foreach ($kind in $paths) { Invoke-AnimationWorkload $kind $level $true $pass }
        }
    }
}
