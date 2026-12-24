# Copyright Moon Punch Games. All Rights Reserved.

# Optional Win64 / NVIDIA workstation check. Never change another process,
# stop a running measurement or discard any launched sample based on timing.
param([Parameter(Mandatory)][string]$Tag, [ValidateRange(1,900)][int]$TimeoutSeconds = 120,
    [ValidateRange(2,60)][int]$Consecutive = 2, [switch]$ObserveOnly)
$ErrorActionPreference = 'Stop'
$timer = [Diagnostics.Stopwatch]::StartNew()
$idle = 0
do {
    $cpu = (Get-CimInstance Win32_PerfFormattedData_PerfOS_Processor -Filter "Name='_Total'").PercentProcessorTime
    $gpu = & nvidia-smi.exe --id=0 --query-gpu=utilization.gpu --format=csv,noheader,nounits
    if ($LASTEXITCODE -or $null -eq $cpu -or "$gpu" -notmatch '^\s*\d+\s*$') {
        throw "Cannot measure CPU and GPU utilization before $Tag"
    }
    if ($ObserveOnly) {
        # A single observation is never evidence of an idle window.
        return [pscustomobject]@{cpu=[int]$cpu;gpu=[int]$gpu;waitMs=0}
    }
    $idle = if ([int]$cpu -le 40 -and [int]$gpu -le 20) { $idle + 1 } else { 0 }
    if ($idle -ge $Consecutive) {
        return [pscustomobject]@{cpu=[int]$cpu;gpu=[int]$gpu;waitMs=$timer.ElapsedMilliseconds}
    }
    Start-Sleep -Milliseconds 750
} while ($timer.Elapsed.TotalSeconds -lt $TimeoutSeconds)
throw "No idle window before $Tag. The case was not launched."
