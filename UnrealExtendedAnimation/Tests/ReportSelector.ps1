# Summarise one packaged run. GPU events are inclusive and overlap, so never add scopes.
param([Parameter(Mandatory)][string]$CaseFolder)
$ErrorActionPreference = 'Stop'
$invariant = [Globalization.CultureInfo]::InvariantCulture
function Get-SelectorPercentile([object[]]$Samples, [string]$Column, [double]$Quantile) {
    if ($Samples.Count -eq 0) { return $null }
    $values = @($Samples | ForEach-Object {
        $number = ([string]$_.$Column).Replace(',','.')
        [double]::Parse($number,[Globalization.NumberStyles]::Float,$invariant)
    } | Sort-Object)
    return $values[([math]::Ceiling($values.Count * $Quantile) - 1)].ToString('R',$invariant)
}
$inputFiles = @(Get-ChildItem -LiteralPath $CaseFolder -Filter 'Selector-*.csv' -File)
if ($inputFiles.Count -ne 1) { throw 'Expected one Selector-*.csv per case folder.' }
$all = @(Import-Csv -LiteralPath $inputFiles[0].FullName)
if ($all.Count -ne 240) { throw 'Incomplete selector trial.' }
$caseId = $all[0].case
for ($index=0; $index -lt $all.Count; ++$index) {
    $row = $all[$index]
    if ($row.frame -ne [string]$index -or $row.case -ne $caseId) { throw "Unordered trial at $index" }
    if ($row.stage -in 'observe','forced_direct','unavailable','warm','deficit_probe' -and [int]$row.shared) {
        throw "Unexpected shared submission at $index"
    }
    if ($row.stage -eq 'automatic' -and [int]$row.shared -and ![int]$row.measured) {
        throw "Missing calibration at $index"
    }
}
$rows = @($all | Where-Object { [int]$_.frame -ge 30 })
$passes = @(Import-Csv -LiteralPath (Join-Path $CaseFolder "SelectorPass-$caseId.csv") |
    Where-Object { [uint64]$_.revision -ge [uint64]$rows[0].revision })
$output = foreach ($stage in $rows | Group-Object epoch,stage,shared) {
    $items = @($stage.Group)
    $head = $items[0]
    $tail = $items[-1]
    # Drop lagged clocks for at least three frames following each change in submission path.
    $stable = @($items | Where-Object {
        $i = [int]$_.frame
        $previous = $all[($i-3)..($i-1)]
        @($previous | Where-Object { $_.shared -ne $head.shared -or $_.epoch -ne $head.epoch }).Count -eq 0
    })
    $calibrated = @($rows | Where-Object { $_.epoch -eq $head.epoch -and [int]$_.measured } | Select-Object -First 1)
    $profile = if ($calibrated.Count) { $calibrated[0] } else { $null }
    # A plan can leave and later rejoin the same stage. Match actual revision membership.
    $revisions = [Collections.Generic.HashSet[uint64]]::new()
    foreach ($item in $items) { [void]$revisions.Add([uint64]$item.revision) }
    $records = @($passes | Where-Object { $revisions.Contains([uint64]$_.revision) })
    $name = if ([int]$head.shared) { 'shared' } else { 'direct' }
    [pscustomobject]@{
        caseId=$caseId; profile='WholeFrame60Hz'; limitMs='16.67'; epoch=$head.epoch; stage=$head.stage
        start=$head.frame; end=$tail.frame; frames=$items.Count; stableClocks=$stable.Count; actual=$name
        measured=$tail.measured; predictedShared=$tail.predicted_shared; feasible=$tail.feasible; limit=$tail.limit
        margin=$profile.margin; confirmations=$profile.confirmations; directSamples=$profile.n_direct; sharedSamples=$profile.n_shared
        directGT90=$profile.direct_gt_ms; directRT90=$profile.direct_rt_ms; directGPU90=$profile.direct_gpu_ms
        sharedGT90=$profile.shared_gt_ms; sharedRT90=$profile.shared_rt_ms; sharedGPU90=$profile.shared_gpu_ms
        gt90=Get-SelectorPercentile $stable gt_ms .90; rt90=Get-SelectorPercentile $stable rt_ms .90
        gpu90=Get-SelectorPercentile $stable gpu_ms .90; select95=Get-SelectorPercentile $items select_ms .95
        submit95=Get-SelectorPercentile $items submit_ms .95; pack95=Get-SelectorPercentile $items pack_ms .95
        maxUpload=Get-SelectorPercentile $items upload_B 1; maxPalette=Get-SelectorPercentile $items palette_B 1
        maxReserved=Get-SelectorPercentile $items reservation_B 1; passRecords=$records.Count
        checkedBindings=@($records | Where-Object { [int]$_.verified }).Count
        knownMissFrames=@($items | Where-Object { [int]$_.miss }).Count
        maxSurface=Get-SelectorPercentile $records surface_B 1; maxWorking=Get-SelectorPercentile $records working_B 1
        fallbackFrames=@($items | Where-Object { [int]$_.fallback }).Count
    }
}
$output | Export-Csv -NoTypeInformation -LiteralPath (Join-Path $CaseFolder 'SelectorSummary.csv')
$gpuFile = Join-Path $CaseFolder 'GPUScopes.csv'
if (Test-Path -LiteralPath $gpuFile) {
    # RHI frame numbers are a separate domain. Report queue and scope percentiles across the case.
    # Exclude the first 30 distinct recorded RHI frames, without guessing an offset to the game thread.
    $gpu = @(Import-Csv -LiteralPath $gpuFile)
    $frames = @($gpu | ForEach-Object { [uint64]$_.rhiFrame } | Sort-Object -Unique)
    if ($frames.Count -gt 30) {
        $scopes = foreach ($group in $gpu | Where-Object { [uint64]$_.rhiFrame -ge $frames[30] } | Group-Object queue,scope) {
            [pscustomobject]@{
                caseId=$caseId; queue=$group.Group[0].queue; scope=$group.Group[0].scope; records=$group.Count
                inclusiveUs50=Get-SelectorPercentile $group.Group inclusiveUs .50
                inclusiveUs95=Get-SelectorPercentile $group.Group inclusiveUs .95
                inclusiveUsPeak=Get-SelectorPercentile $group.Group inclusiveUs 1
            }
        }
        $scopes | Export-Csv -NoTypeInformation -LiteralPath (Join-Path $CaseFolder 'SelectorScopes.csv')
    }
}
$output
