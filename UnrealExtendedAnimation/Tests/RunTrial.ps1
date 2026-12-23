# Run only a staged Development package. Each row comes from a fresh process.
param([Parameter(Mandatory)][string]$Package, [switch]$Sweep, [switch]$Capture, [switch]$Elbow,
    [ValidateRange(1,10)][int]$Runs = 1, [ValidateRange(-1,100)][int]$AttackCheck = -1)
if ($AttackCheck -ge 0 -and ($Sweep -or $Capture -or $Elbow)) { throw 'Select a single test mode.' }
if ($Capture -and $Sweep) { throw 'Record screenshots separately from timing runs.' }
$ErrorActionPreference = 'Stop'
$project = Join-Path $Package 'Windows/AnimationTrial'
$game = Join-Path $project 'Binaries/Win64/AnimationTrial.exe'
$results = Join-Path $project 'Saved/Trial'
if (!(Test-Path -LiteralPath $game)) { throw "Missing $game" }
New-Item -ItemType Directory -Force -Path $results | Out-Null
function Invoke-AnimationTrial([int]$Count, [string]$Mode, [string]$Phase, [int]$Attack = -1) {
    $id = "$Count-$Mode-$Phase-$Attack"
    $options = @('-RenderOffscreen','-d3d12','-Windowed','-ForceRes','-ResX=1920','-ResY=1080',
        '-unattended','-nosound','-nopause','-nosplash','-nop4','-TrialSmoke',"-Population=$Count",
        "-abslog=$results/$id.log",'-ExecCmds=r.SetRes 1920x1080w,r.ScreenPercentage 100')
    if (!$Capture) { $options += '-Measure' }
    if ($Mode -eq 'Direct') { $options += '-Direct' }
    if ($Phase -eq 'Unique') { $options += '-Unique' }
    if ($Attack -ge 0) { $options += "-Attacks=$Attack" }
    # Waiting on a GUI application is required even in an interactive PowerShell console.
    $started = [datetime]::UtcNow
    & $game @options | Out-Null
    $log = Get-Content -LiteralPath "$results/$id.log" -Raw
    if ($LASTEXITCODE -ne 0 -or !$log.Contains("AnimationTrial complete N=$Count ") -or
        !$log.Contains('systemresolution.resx="1920"') -or !$log.Contains('systemresolution.resy="1080"')) {
        throw "Incomplete trial $id. Inspect $results/$id.log"
    }
    $report = Get-Item -LiteralPath "$project/Saved/AnimationTrial.csv"
    $row = Import-Csv -LiteralPath $report.FullName
    if ($report.LastWriteTimeUtc -lt $started -or $row.instances -ne $Count -or !$row.commandHash) {
        throw "Missing or stale results for $id"
    }
    $row | Select-Object @{Name='mode';Expression={$Mode}},@{Name='phases';Expression={$Phase}},
        @{Name='attacks';Expression={$Attack}},*
}
if ($Elbow) {
    & $game -RenderOffscreen -d3d12 -Windowed -ForceRes -ResX=1920 -ResY=1080 -unattended -nosound -nopause -nosplash -nop4 -Elbow "-abslog=$results/Elbow.log" | Out-Null
    if ($LASTEXITCODE -ne 0 -or !(Select-String -LiteralPath "$results/Elbow.log" -Pattern 'AnimationTrial elbow PASS' -Quiet)) {
        throw "Elbow trial failed. Inspect $results/Elbow.log"
    }
    Get-Content "$project/Saved/Elbow.csv" -Tail 1
    return
}
for ($run = 1; $run -le $Runs; ++$run) {
    $rows = @(
        if ($AttackCheck -ge 0) {
            foreach ($mode in 'Direct','Shared') { Invoke-AnimationTrial 5000 $mode Repeated $AttackCheck }
        } else { Invoke-AnimationTrial 1 Direct Repeated }
        if ($Sweep) {
            foreach ($count in 1000,5000,10000) {
                foreach ($phase in 'Repeated','Unique') {
                    foreach ($mode in 'Direct','Shared') { Invoke-AnimationTrial $count $mode $phase }
                }
            }
            foreach ($percent in 0,25,50,75,100) {
                foreach ($mode in 'Direct','Shared') { Invoke-AnimationTrial 5000 $mode Repeated $percent }
            }
        }
    )
    $name = if ($AttackCheck -ge 0) { "Check-$AttackCheck-$run" } elseif ($Capture) { 'Capture' } elseif ($run -eq 1) { 'Results' } else { "Results-$run" }
    $rows | Export-Csv -LiteralPath "$results/$name.csv"
    if ($Sweep -or $AttackCheck -ge 0) {
        foreach ($pair in $rows | Where-Object instances -ne 1 | Group-Object instances,phases,attacks) {
            if ($pair.Count -ne 2 -or $pair.Group[0].commandHash -ne $pair.Group[1].commandHash) {
                throw "Command mismatch at $($pair.Name)"
            }
        }
    }
    if ($AttackCheck -ge 0) {
        $dest = New-Item -ItemType Directory -Force -Path "$results/$name"
        Copy-Item -Path "$results/Frames-5000-*-Mixed-$AttackCheck.csv" -Destination $dest.FullName
    } elseif ($Runs -gt 1) {
        $dest = New-Item -ItemType Directory -Force -Path "$results/Run-$run"
        Copy-Item -Path "$results/Frames-*.csv" -Destination $dest.FullName
    }
    if ($run -eq 1) { $firstRun = $rows }
    else {
        for ($i = 0; $i -lt $rows.Count; $i++) {
            if ($rows[$i].commandHash -ne $firstRun[$i].commandHash) {
                throw "Command stream changed between runs at row $i"
            }
        }
    }
    $rows | Format-Table -AutoSize
}
