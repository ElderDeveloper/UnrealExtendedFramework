# Copyright Moon Punch Games. All Rights Reserved.

# Apply the preference only to a newly launched benchmark. Never change
# an existing game, editor or machine-wide scheduler setting.
param([Parameter(Mandatory)][string]$Game, [Parameter(Mandatory)][string[]]$Options,
    [ValidateSet('Normal','AboveNormal')][string]$Priority = 'AboveNormal',
    [hashtable]$Placement, [string]$TrialPidPath)
$ErrorActionPreference = 'Stop'
$arguments = foreach ($option in $options) {
    if ($option.Contains('"')) { throw 'Invalid quotation mark in trial argument' }
    '"' + $option + '"'
}
$child = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
try {
    # A normal trial must inherit ordinary scheduling without a priority boost.
    if ($Priority -eq 'AboveNormal') { $child.PriorityClass = [Diagnostics.ProcessPriorityClass]::AboveNormal }
    $child.Refresh()
    if ($child.PriorityClass.ToString() -ne $Priority) { throw "Expected $Priority scheduling for the trial" }
    if ($TrialPidPath) {
        # Give the independent observer this launch's identity before gameplay.
        # It compares both fields against the same open handle before use.
        $creation = $child.StartTime.ToUniversalTime().ToFileTimeUtc()
        Set-Content -LiteralPath $TrialPidPath -Value "$($child.Id) $creation" -Encoding ascii -NoNewline
    }
    if ($Placement) {
        # Unreal can restore the CPU mask while initializing. Apply it once
        # when this trial signals readiness, then only observe the child.
        while (!(Test-Path -LiteralPath $Placement.Ready) -and !$child.WaitForExit(20)) {}
        $child.Refresh()
        $mask = [long]$Placement.Mask
        if (!$child.HasExited -and ($child.ProcessorAffinity.ToInt64() -band $mask) -eq $mask) {
            $child.ProcessorAffinity = [IntPtr]$mask
            $Placement.Start = [Diagnostics.Stopwatch]::GetTimestamp()
            do {
                $child.Refresh()
                if ($child.HasExited) { break }
                if ($child.ProcessorAffinity.ToInt64() -ne $mask) {
                    $Placement.Changed = $true
                    break
                }
                $Placement.Last = [Diagnostics.Stopwatch]::GetTimestamp()
            } while (!$child.WaitForExit(500))
        }
    }
} finally {
    $child.WaitForExit()
    $exitCode = $child.ExitCode
    $child.Dispose()
}
return $exitCode
