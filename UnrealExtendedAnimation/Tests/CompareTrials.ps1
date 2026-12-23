# Compare two complete runs produced by RunTrial.ps1 -Sweep -Runs 2.
param([Parameter(Mandatory)][string]$Results)
$ErrorActionPreference = 'Stop'
$first = @(Import-Csv -LiteralPath "$Results/Results.csv")
$second = @(Import-Csv -LiteralPath "$Results/Results-2.csv")
if ($first.Count -ne 23 -or $second.Count -ne 23) { throw 'Expected 23 cases per run.' }
$hashes = @{}
$summary = for ($i = 0; $i -lt $first.Count; ++$i) {
    $a = $first[$i]
    $b = $second[$i]
    $case = "$($a.instances)-$($a.workload)-$($a.attacks)"
    $file = "Frames-$($a.instances)-$($a.mode)-$($a.workload)-$($a.attacks).csv"
    foreach ($run in 1,2) {
        $data = @($a,$b)[$run-1]
        $rows = @(Import-Csv -LiteralPath "$Results/Run-$run/$file")
        if ($rows.Count -ne 240 -or $rows[-1].commandHash -ne $data.commandHash) {
            throw "Invalid frame report for $file in run $run"
        }
        for ($frame = 0; $frame -lt 240; ++$frame) {
            $row = $rows[$frame]
            if ([int]$row.frame -ne $frame -or !$row.commandHash -or $data.mode -ne $a.mode -or
                $row.instances -ne $a.instances -or $data.workload -ne $a.workload -or $data.attacks -ne $a.attacks) {
                throw "Unexpected stream for $file at frame $frame"
            }
            $key = "$case-$frame"
            if ($hashes.ContainsKey($key) -and $hashes[$key] -ne $row.commandHash) {
                throw "Divergent commands for $file at frame $frame"
            }
            $hashes[$key] = $row.commandHash
        }
    }
    $noise = 100 * [math]::Abs([double]$b.p95 - [double]$a.p95) / [double]$a.p95
    $withinFrameLimits = $true
    foreach ($row in $a,$b) {
        if ([double]$row.p95 -gt 16.67 -or [double]$row.p99 -gt 20 -or [double]$row.max -gt 33.34 -or
            [int]$row.overruns -gt 2 -or [double]$row.recoveryMs -gt 50) { $withinFrameLimits = $false }
    }
    [pscustomobject]@{
        instances = $a.instances
        mode = $a.mode
        workload = $a.workload
        attacks = $a.attacks
        p95Run1 = $a.p95
        p95Run2 = $b.p95
        changePercent = $noise.ToString('F3', [Globalization.CultureInfo]::InvariantCulture)
        withinNoise = $noise -le 5
        withinFrameLimits = $withinFrameLimits
        commandHash = $a.commandHash
    }
}
$summary | Export-Csv -LiteralPath "$Results/Comparison.csv"
$summary
