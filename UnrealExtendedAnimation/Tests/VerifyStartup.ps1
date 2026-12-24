# Copyright Moon Punch Games. All Rights Reserved.

# UE can return zero after an engine smoke failure before the requested queue.
param(
    [Parameter(Mandatory)][string]$Log,
    [Parameter(Mandatory)][ValidateSet('NullRHI','RenderOffscreen')][string]$Mode
)
$ErrorActionPreference = 'Stop'
$lines = @(Get-Content -LiteralPath $Log)
$errors = @($lines | Where-Object { $_ -match ':\s+(?:Error|Fatal):|LogAutomationTest: .+: Fail\b|Result=\{Fail' })
if ($errors.Count) { throw "Unreal reported $($errors.Count) errors or failures in $Log. $($errors[0])" }

$commands = @($lines | Where-Object { $_ -match 'LogInit: Command Line:' })
if ($commands.Count -ne 1 -or $commands[0] -notmatch " -$Mode\b" -or $commands[0] -match ' -NoSmokeTests\b') {
    throw "Expected a single $Mode editor run with engine smoke tests enabled"
}
if ($Mode -eq 'RenderOffscreen' -and !($lines -match 'LogRHI: Using Highest Feature Level of D3D12: SM6')) {
    throw 'No D3D12 SM6 rendering evidence'
}
$init = @($lines | Select-String 'LogEngine: Initializing Engine\.')
if ($init.Count -ne 1) { throw 'Missing or ambiguous engine initialization' }
$smoke = @(foreach ($line in $lines[0..($init[0].LineNumber-2)]) {
    if ($line -match 'LogAutomationTest: ([^:]+): Success \(') { $Matches[1] }
})
if ($smoke -notcontains 'FStructuredLogFormatTest' -or @($smoke | Sort-Object -Unique).Count -lt 383) {
    throw 'Incomplete startup smoke results. Enable LogAutomationTest at Log verbosity.'
}

$minimum = if ($Mode -eq 'NullRHI') { 48 } else { 55 }
$queue = @($lines | Select-String "LogAutomationCommandLine: Display: Found (\d+) automation tests based on 'UnrealExtendedAnimation'")
if ($queue.Count -ne 1) { throw "Missing or ambiguous animation queue in $Log" }
$expected = [int]$queue[0].Matches[0].Groups[1].Value
if ($expected -lt $minimum) { throw "Found $expected animation tests, expected at least $minimum for $Mode" }
$completed = @(foreach ($line in $lines) {
    if ($line -match 'LogAutomationController: Display: Test Completed\. Result=\{Success\} Name=\{[^}]+\} Path=\{UnrealExtendedAnimation\.([^}]+)\}') {
        $Matches[1]
    }
})
if ($completed.Count -ne $expected -or @($completed | Sort-Object -Unique).Count -ne $expected -or
    !($lines -match 'LogAutomationCommandLine: Display: \*+ TEST COMPLETE\. EXIT CODE: 0 \*+')) {
    throw "Expected $expected successful animation tests and queue completion in $Log"
}
[pscustomobject]@{mode=$Mode; engineSmoke=$smoke.Count; animation=$completed.Count; errors=0}
