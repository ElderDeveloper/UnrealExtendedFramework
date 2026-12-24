# Copyright Moon Punch Games. All Rights Reserved.

# Compare predicted and selected work to the same simulation intervals of both forced runs.
# Whole-frame timing is a separate signal from multi-resource budget pressure.
param([Parameter(Mandatory)][string]$Results)
$ErrorActionPreference = 'Stop'
$invariant = [Globalization.CultureInfo]::InvariantCulture
function Get-IntervalP95([object[]]$Data, [int[]]$Frames) {
    $values = @($Frames | ForEach-Object { [double]$Data[$_].frameMs } | Sort-Object)
    $values[[math]::Ceiling(.95*$values.Count)-1]
}
$matrix = @(Import-Csv "$Results/Comparison.csv")
$report = foreach ($row in $matrix | Where-Object method -eq 'Selector') {
    $key = "$($row.percent)-$($row.run)"
    $runs = @{}
    foreach ($method in 'Direct','Shared','Selector') {
        $pair = @($matrix | Where-Object { $_.method -eq $method -and $_.percent -eq $row.percent -and $_.run -eq $row.run })
        if ($pair.Count -ne 1 -or $pair[0].binary -ne $row.binary -or $pair[0].commandHash -ne $row.commandHash -or
            $pair[0].eventHash -ne $row.eventHash -or $pair[0].actors -ne $row.actors) { throw "Unmatched case $method-$key" }
        $path = "$Results/$method-$key/Saved/Trial"
        $runs[$method] = @(Import-Csv "$path/Frames-$($row.actors)-$method-Mixed-$($row.percent).csv")
        if ($runs[$method].Count -ne 240) { throw "Missing frames for $method-$key" }
    }
    $file = @(Get-ChildItem "$path/Selector-*.csv" -File)
    if ($file.Count -ne 1) { throw "Ambiguous selector trace $key" }
    $plan = @(Import-Csv $file[0].FullName)
    if ($plan.Count -ne 240) { throw "Missing plans for $key" }
    foreach ($i in 0..239) {
        if ($plan[$i].frame -ne "$i" -or $runs.Direct[$i].commandHash -ne $runs.Selector[$i].commandHash -or
            $runs.Shared[$i].commandHash -ne $runs.Selector[$i].commandHash) { throw "Trace mismatch $key at $i" }
    }
    foreach ($group in ($plan | Where-Object stage -in 'observe','automatic','unavailable','deficit_probe' |
        Group-Object epoch,stage,predicted_shared,shared,limit)) {
        $head = $group.Group[0]
        if (($head.stage -ne 'automatic' -and [int]$head.shared) -or
            ($head.stage -eq 'automatic' -and [int]$head.shared -and (![int]$head.measured -or ![int]$head.feasible))) {
            throw "Unsafe automatic decision for $key"
        }
        $indices = [int[]]$group.Group.frame
        $d = Get-IntervalP95 $runs.Direct $indices
        $s = Get-IntervalP95 $runs.Shared $indices
        $a = Get-IntervalP95 $runs.Selector $indices
        [pscustomobject]@{
            actors=$row.actors;percent=$row.percent;run=$row.run;epoch=$head.epoch;stage=$head.stage
            first=$indices[0];last=$indices[-1];samples=$indices.Count;measured=$head.measured
            predictedShared=$head.predicted_shared;appliedShared=$head.shared;limit=$head.limit
            margin=$head.margin;confirmations=$head.confirmations
            directP95=$d.ToString('F4',$invariant);sharedP95=$s.ToString('F4',$invariant);selectorP95=$a.ToString('F4',$invariant)
            fasterForced=if ($s -lt $d){'shared'}elseif ($s -gt $d){'direct'}else{'tie'}
        }
    }
}
if (!$report.Count) { throw 'No matched selector cases' }
$report | Export-Csv -LiteralPath "$Results/Decisions.csv"
$report | Group-Object stage | ForEach-Object {
    [pscustomobject]@{stage=$_.Name;frames=($_.Group | Measure-Object samples -Sum).Sum}
}
