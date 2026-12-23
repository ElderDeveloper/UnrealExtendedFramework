# Compare two runs with the real providers. Keep the four CPU/GPU clocks separate.
param([Parameter(Mandatory)][string]$Results)
$ErrorActionPreference = 'Stop'
$invariant = [Globalization.CultureInfo]::InvariantCulture
$comparisons = foreach ($case in Get-ChildItem "$Results/Combined-1" -Directory | Sort-Object Name) {
    $id = $case.Name
    $summary = @()
    $rows = foreach ($run in 1,2) {
        $dir = "$Results/Combined-$run/$id"
        $s = Import-Csv -LiteralPath "$dir/AnimationTrial.csv"
        $f = @(Import-Csv -LiteralPath "$dir/Frames-$id--1.csv")
        $p = @(Import-Csv -LiteralPath "$dir/ProviderCrowd.csv")
        if ($p.Count -ne 240 -or $f.Count -ne 240 -or $f[-1].commandHash -ne $s.commandHash) {throw "Missing rows for $id"}
        $commands = $f.commandHash -join ','
        $ownership = ($p | ForEach-Object { "$($_.frame)/$($_.transfers)/$($_.interrupted_owner)/$($_.falls)/$($_.physical_joins)/$($_.recoveries)" }) -join ','
        if ($run -eq 1) { $expected = $commands; $expectedOwnership = $ownership }
        elseif ($commands -ne $expected -or $ownership -ne $expectedOwnership) { throw "Mismatch at $id" }
        for ($i=0; $i -lt 240; ++$i) {
            if ([int]$f[$i].frame -ne $i -or [int]$p[$i].frame -ne $i -or [int]$p[$i].actors -ne [int]$s.instances -or
                [int]$p[$i].transfers -ne $(if ($i -lt 117) {0} else {[int]$s.instances / 500 - 1}) -or
                $p[$i].interrupted_owner -ne 'giver') { throw "Invalid provider stream at $id/$run/$i" }
        }
        $summary += $s
        [pscustomobject]@{
            caseId=$id;run=$run;p50=$s.p50;p95=$s.p95;p99=$s.p99;max=$s.max;game95=$s.game95;render95=$s.render95;gpu95=$s.gpu95
            submit95=$s.submit95;peakMiB=$s.peakMiB;overruns=$s.overruns;recoveryMs=$s.recoveryMs
            peakUpload=($f | Measure-Object uploadBytes -Maximum).Maximum;peakPalettes=($f | Measure-Object poses -Maximum).Maximum
            faces=$p[-1].face_only;paired=$p[-1].paired_roles;transfers=$p[-1].transfers
            maxContactCm=($p | Measure-Object peak_goal_cm -Maximum).Maximum.ToString('R',$invariant)
            maxStretchCm=($p | Measure-Object stretch_cm -Maximum).Maximum.ToString('R',$invariant)
            maxPenetrationCm=($p | Measure-Object penetration_cm -Maximum).Maximum.ToString('R',$invariant)
            hash=$s.commandHash
            withinFrameLimits=([double]$s.p95 -le 16.67 -and [double]$s.p99 -le 20 -and [double]$s.max -le 33.34 -and
                [int]$s.overruns -le 2 -and [double]$s.recoveryMs -le 50)
        }
    }
    $change = 100 * [math]::Abs([double]$summary[0].p95 - [double]$summary[1].p95) / [double]$summary[0].p95
    foreach ($row in $rows) {
        $row | Add-Member -NotePropertyName changePercent -NotePropertyValue $change.ToString('F3',$invariant)
        $row | Add-Member -NotePropertyName withinNoise -NotePropertyValue ($change -le 5)
        $row
    }
}
if ($comparisons.Count -ne 24) {throw 'Expected 12 cases twice'}
$comparisons | Export-Csv -LiteralPath "$Results/Combined.csv"
$comparisons | Select-Object caseId,run,p95,max,withinFrameLimits,withinNoise,changePercent
