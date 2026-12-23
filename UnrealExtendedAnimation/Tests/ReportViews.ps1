# Copyright Moon Punch Games. All Rights Reserved.

# Build an offline report from the packaged -TrialViews run. No engine installation required.
param(
    [Parameter(Mandatory)][string]$Folder,
    [string]$LogPath,
    [string]$Executable,
    [string]$CompareFolder,
    [string]$OutputPath
)
$ErrorActionPreference = 'Stop'
$Folder = (Resolve-Path -LiteralPath $Folder).Path
if (!$OutputPath) { $OutputPath = Join-Path $Folder 'Report.html' }
if ([IO.Path]::GetExtension($OutputPath) -ne '.html') { throw 'Select an HTML output file.' }
function ConvertTo-TrialHtml([string]$Value) { [Net.WebUtility]::HtmlEncode($Value) }
function Get-TrialLogValue([string]$Pattern) {
    $match = [regex]::Match($logText, $Pattern)
    if ($match.Success) { ConvertTo-TrialHtml $match.Groups[1].Value.Trim() } else { 'unrecorded' }
}
$logText = if ($LogPath) { Get-Content -LiteralPath $LogPath -Raw } else { '' }
$engine = Get-TrialLogValue 'LogInit: Engine Version:\s*([^\r\n]+)'
$driver = Get-TrialLogValue 'LogRHI:\s+Driver Version:\s*([^\s]+)'
$device = Get-TrialLogValue 'LogRHI:\s+Name:\s*([^\r\n]+)'
$rhi = Get-TrialLogValue 'LogRHI: Using Forced RHI:\s*([^\r\n]+)'
$build = if ($Executable) { (Get-FileHash -Algorithm SHA256 -LiteralPath $Executable).Hash } else { 'unrecorded' }
$summary = @(Import-Csv -LiteralPath "$Folder/Views.csv")[0]
$packets = @{}
foreach ($row in Import-Csv -LiteralPath "$Folder/Packets.csv") { $packets[[int]$row.frame] = $row }
$captures = @{}
$epochs = @{}
$stamps = @{}
$revisions = @{}
$seen = @{}
$conflicts = 0
foreach ($row in Import-Csv -LiteralPath "$Folder/Passes.csv") {
    $key = "$($row.surface)/$($row.epoch)"
    if ($seen.ContainsKey($key) -and $seen[$key] -ne $row.revision) { ++$conflicts }
    $seen[$key] = $row.revision
    if ($row.shader -eq 'EAnimGPU') {
        if ($row.gpuVerified -eq '1') {
            $stamps[$key] = $row.revision
            $revisions["$($row.surface)/$($row.revision)"] = $true
        }
        continue
    }
    if ($row.shader -eq 'EAnimView' -and $row.surface -eq 'body' -and $row.capture -eq '1') {
        $captures[$row.revision] = $row.epoch
    }
    if (!$epochs.ContainsKey($row.epoch)) { $epochs[$row.epoch] = [Collections.Generic.List[object]]::new() }
    $epochs[$row.epoch].Add($row)
}
$comparison = @{}
if ($CompareFolder) {
    foreach ($row in Import-Csv -LiteralPath "$CompareFolder/Images.csv") { $comparison[$row.frame] = $row.crc32 }
}
$mode = if ([int]$summary.cachedBindings -gt 0) { 'Cached surface' } else { 'Direct skinning' }
$run = ConvertTo-TrialHtml (Split-Path -Leaf $Folder)
$status = if ($summary.passed -eq '1' -and !$conflicts) { 'Harness passed' } else { 'Review required' }
$missing = foreach ($surface in @('body', 'caster', 'cell')) {
    $ids = @($seen.Keys | Where-Object { $_ -like "$surface/*" -and !$revisions.ContainsKey("$surface/$($seen[$_])") } |
        ForEach-Object { [int]($_.Split('/')[1]) } | Sort-Object)
    if ($ids.Count) { "$surface ($($ids -join ', '))" }
}
$gaps = if ($missing) { "Epochs without a verified packet revision include $($missing -join ' and ')." } else { "All $($revisions.Count) distinct submitted surface revisions returned a matching stamp." }
function Get-TrialPageRow([string]$Directory) {
    $samples = @(Import-Csv -LiteralPath "$Directory/PageLifetime.csv")
    if (!$samples.Count) { return '' }
    $label = ConvertTo-TrialHtml (Split-Path -Leaf $Directory)
    $manifest = $samples | Where-Object manifestReady -eq '1' | Select-Object -First 1
    $firstRead = $samples | Where-Object { [long]$_.readGroups -gt 0 } | Select-Object -First 1
    $peakReads = ($samples | Measure-Object -Maximum -Property activeReads).Maximum
    $peakMemory = [math]::Round(($samples | Measure-Object -Maximum -Property peakProcessBytes).Maximum / 1MB)
    $wait = @($samples | Where-Object { [int]$_.requested -gt 0 }).Count
    $precompile = @($samples | Where-Object { [int]$_.activePSOPrecompiles -gt 0 }).Count
    $deltas = @($samples | ForEach-Object { [double]::Parse($_.deltaMs, [Globalization.CultureInfo]::InvariantCulture) } | Sort-Object)
    $p95 = $deltas[[math]::Ceiling($deltas.Count * .95) - 1]
    "<tr><td>$label</td><td>$(ConvertTo-TrialHtml $manifest.elapsedMs)</td><td>$(ConvertTo-TrialHtml $firstRead.elapsedMs)</td><td>$wait</td><td>$peakReads</td><td>$precompile</td><td>$peakMemory</td><td>$p95</td></tr>"
}
$staging = ''
if (Test-Path -LiteralPath "$Folder/PageLifetime.csv") {
    $pages = @(Import-Csv -LiteralPath "$Folder/PageLifetime.csv")
    $assets = @(Import-Csv -LiteralPath "$Folder/Assets.csv")
    $peak = ($pages | Measure-Object -Maximum -Property reservedBytes).Maximum
    $pso = ($pages | Measure-Object -Maximum -Property activePSOPrecompiles).Maximum
    $valid = @($assets | Where-Object { $_.validated -eq '1' }).Count
    $last = $pages[-1]
    $staging = "<p>$valid of $($assets.Count) observed payloads passed checksum validation. Peak reservation was $peak bytes. $($last.uploadFencesPassed) uploads passed their fences. $($last.readGroupsRetired) of $($last.readGroups) read groups retired by the last sample. Global PSO work peaked at $pso active precompiles.</p>"
    $pageRows = Get-TrialPageRow $Folder
    if ($CompareFolder -and (Test-Path -LiteralPath "$CompareFolder/PageLifetime.csv")) {
        $pageRows += Get-TrialPageRow $CompareFolder
    }
    $staging += "<article><table><tr><th>Run</th><th>Manifest ms</th><th>First page read ms</th><th>Ticks awaiting I/O</th><th>Peak reads</th><th>Ticks with PSO work</th><th>Peak process MiB</th><th>Tick p95 ms</th></tr>$pageRows</table></article><small>Elapsed times start at view setup. Tick time includes diagnostic capture work. Pipeline counts cover the entire process.</small>"
    if (Test-Path -LiteralPath "$Folder/Audit.csv") {
        $checks = @(Import-Csv -LiteralPath "$Folder/Audit.csv")
        $contact = ($checks | Where-Object contacts -eq '1' | Select-Object -First 1).frame
        $lastCheck = $checks[-1]
        $staging += "<p>After the final sample $([long]$last.reservedBytes) bytes were reserved, with $([int]$last.activeReads) active read groups, $([int]$lastCheck.ticketConflicts) ticket conflicts and $([int]$lastCheck.prematureReads) reads before upload. The reach clock delivered $([int]$lastCheck.contacts) contact event(s). First contact tick $([int]$contact). The trial detected $([int]$lastCheck.syncTrialPackages) synchronous fixture package loads after setup.</p>"
        if ($run -like '*GPUScene*') {
            $staging += '<p>The GPU Scene cell submitted four candidates for engine culling. The visible pair is compared with the explicit CPU culling run.</p>'
        }
    }
}
$intro = @"
<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Extended Animation | $run</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#f6f5f1;color:#12253b;font:16px/1.5 system-ui,sans-serif}
main{max-width:1200px;margin:auto;padding:4vw}header{border-top:5px solid #15776c;padding-top:20px}
h1,h2,p{margin:0 0 .65em}h1{font-size:clamp(32px,5vw,56px);letter-spacing:-.04em;line-height:1.1}
h2{font-size:24px;line-height:1.25}b{color:#11675e}small,code{color:#485d70;overflow-wrap:anywhere}
section{display:grid;grid-template-columns:minmax(0,4fr) minmax(0,6fr);gap:24px;border-top:1px solid #bfcbc8;margin-top:24px;padding-top:24px}
img{width:100%;height:auto;border-radius:4px}table{width:100%;font-size:13px;border-collapse:collapse;text-align:right;font-variant-numeric:tabular-nums}
td,th{padding:6px;border-bottom:1px solid #cbd4d0}th:first-child,td:first-child{text-align:left}
th{background:#e1ebe7}article{overflow:auto}footer{margin-top:32px;border-top:1px solid #bfcbc8;padding-top:20px}
@media(max-width:850px){section{grid-template-columns:1fr}}@media print{section{break-inside:avoid}}
</style><main><header><b>EXTENDED ANIMATION &nbsp; / &nbsp; $run</b>
<h1>$mode</h1><p><strong>$status</strong> &middot; $rhi &middot; $device &middot; driver $driver</p>
<small>Unreal $engine<br>Executable SHA-256 <code>$build</code></small>
</header><p>$($summary.mainViews) main views and $($summary.captureFirstEpochs) epochs with an earlier scene capture. The hidden caster supplied $($summary.shadowOnlyBindings) shadow bindings and $($summary.unexpectedCasterBase) base bindings. There were $conflicts conflicting revisions within a surface epoch.</p>
<p>The body returned $($summary.bodyGpuVerified) matched GPU stamps and the hidden caster returned $($summary.casterGpuVerified). $gaps Held packets can reuse an earlier dispatch.</p>
<p>$($summary.fallbackFrames) frames used the source-clock fallback and $($summary.pagedFrames) used GPU pages. Peak finished body storage was $($summary.peakBodySurfaceBytes) bytes, with $($summary.peakBodyWorkingBytes) bytes including auxiliary geometry and retained surfaces.</p>$staging
"@
$notes = @{
    27 = @('Reach on a stationary root','Inspect the right arm and the masked tool in front of the face. The shadow at the right belongs to a second actor hidden from the main pass.')
    73 = @('Head replacement','Compare the widened head with frame 27. The invalid replacement at tick 71 was followed by a compatible replacement at tick 72. Check the previous revision separately for the body and tool.')
    121 = @('Camera reversal','The first player reverses direction at tick 120. This capture keeps its viewpoint. The cut resets one camera history at a time. The other player can retain a previous pose.')
    181 = @('Component teleport','The body moves sideways at tick 180. The hidden caster stays in place. Inspect motion history for both players and the intermittent capture.')
}
$sections = foreach ($image in (Import-Csv -LiteralPath "$Folder/Images.csv" | Sort-Object { [int]$_.frame })) {
    $frame = [int]$image.frame
    $file = 'Capture-{0:d3}.png' -f $frame
    $pixels = [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $Folder $file)))
    $packet = $packets[$frame]
    $epoch = $captures[$packet.revision]
    if ($null -eq $epoch) { throw "No capture epoch observed for frame $frame, revision $($packet.revision)." }
    $rows = $epochs[$epoch]
    $title, $description = $notes[$frame]
    $crc = ConvertTo-TrialHtml $image.crc32
    $diff = if ($comparison.ContainsKey($image.frame)) {
        if ($comparison[$image.frame] -eq $image.crc32) { ' &middot; matches comparison run' } else { ' &middot; differs from comparison run' }
    } else { '' }
    $source = if ($packet.fallback -eq '1') { 'Source fallback' } elseif ($packet.usingPages -eq '1') { 'GPU pages' } else { 'Resident bank' }
    $bodyStamp = if ($stamps.ContainsKey("body/$epoch")) { 'verified' } else { 'unobserved' }
    $casterStamp = if ($stamps.ContainsKey("caster/$epoch")) { 'verified' } else { 'unobserved' }
    $transition = ''
    if ($frame -in @(73,121,181)) {
        $tick = $frame - 1
        $priorEpoch = [string]([int]$epoch - 1)
        $priorRows = @($epochs[$priorEpoch] | Where-Object { $_.surface -eq 'body' })
        $cuts = @($priorRows | Where-Object { $_.shader -eq 'EAnimView' -and $_.cut -eq '1' } | ForEach-Object { [int]$_.viewKey })
        $depthCount = @($priorRows | Where-Object shader -eq 'EAnimDepth').Count
        $resets = @($priorRows | Where-Object { $_.readsPrevious -eq '1' -and $_.revision -eq $_.previousRevision }).Count
        $reads = @($priorRows | Where-Object readsPrevious -eq '1').Count
        $transition = "<p><strong>Event at tick $tick, epoch $priorEpoch.</strong> $resets of $reads velocity bindings used the current revision for both samples. $depthCount dedicated depth bindings."
        if ($cuts.Count) { $transition += " Cut flags on views $($cuts -join ', ')." }
        $transition += '</p>'
    }
    $table = foreach ($view in ($rows | Where-Object { $_.shader -eq 'EAnimView' })) {
        $draws = @($rows | Where-Object { $_.viewKey -eq $view.viewKey -and $_.surface -eq $view.surface -and $_.shader -ne 'EAnimView' })
        $name = if ($view.capture -eq '1') { 'Capture' } else { 'Player' }
        $name += " $($view.viewKey)"
        if ($view.cut -eq '1') { $name += ' (cut)' }
        $base = @($draws | Where-Object shader -eq 'EAnimBasePass').Count
        $depth = @($draws | Where-Object shader -eq 'EAnimDepth').Count
        $velocity = @($draws | Where-Object readsPrevious -eq '1').Count
        $shadow = @($draws | Where-Object shader -like '*Shadow').Count
        $history = if ($velocity) {
            $previous = foreach ($triangles in @(168,24)) {
                $sample = $draws | Where-Object { $_.readsPrevious -eq '1' -and [int]$_.triangles -eq $triangles } | Select-Object -First 1
                if ($sample) { [int]$sample.previousRevision } else { '-' }
            }
            $previous -join ' / '
        } else { '-' }
        "<tr><td>$(ConvertTo-TrialHtml $view.surface) &middot; $(ConvertTo-TrialHtml $name)</td><td>$([int]$view.revision)</td><td>$history</td><td>$base</td><td>$depth</td><td>$velocity</td><td>$shadow</td></tr>"
    }
    @"
<section><div><img alt="$title" src="data:image/png;base64,$pixels"><small>Frame $frame &middot; BGRA checksum $crc$diff</small></div>
<article><b>FRAME $frame &nbsp; / &nbsp; EPOCH $([int]$epoch)</b><h2>$title</h2><p>$description</p>
$transition
<p>$source &middot; Body stamp $bodyStamp &middot; Caster stamp $casterStamp</p>
<table><thead><tr><th>Subject and view</th><th>Revision</th><th>Previous</th><th>Base</th><th>Depth</th><th>Velocity</th><th>Shadow</th></tr></thead><tbody>$($table -join '')</tbody></table></article></section>
"@
}
$footer = @'
<footer><h2>Reading the evidence</h2>
<p>The images are asynchronous color copies from the intermittent scene capture. The tables join their submitted revisions to render epochs in Passes.csv. Each surface numbers its revisions independently. Previous shows body and tool revisions in that order for bindings that consume history. A dash means that the recorded shader did not consume that history.</p>
<p>Counts are vertex factory bindings prepared for each view. Depth counts dedicated depth shaders. A velocity pass may also write depth. Shadow counts may include several cascades. The GPU check reads epoch and revision stamps from the producing compute buffer. Individual raster attachments and their pixel accuracy still require a graphics capture.</p>
<p>The trial uses conventional directional shadows. Per-frame page and pipeline counts are snapshots. A low count cannot establish that all shader work completed in time.</p></footer></main></html>
'@
[IO.File]::WriteAllText($OutputPath, ($intro + ($sections -join [Environment]::NewLine) + $footer), [Text.UTF8Encoding]::new($false))
Write-Output $OutputPath
