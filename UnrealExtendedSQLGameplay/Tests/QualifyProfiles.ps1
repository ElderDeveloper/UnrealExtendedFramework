# Copyright Kemal Erdem YILMAZ. All Rights Reserved.
# Run in an isolated probe. Preparation replaces only a marked test project.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Engine,
    [Parameter(Mandatory)][string]$Destination,
    [Parameter(Mandatory)][string]$Results
)
$ErrorActionPreference = 'Stop'
$Destination = [IO.Path]::GetFullPath($Destination)
$Results = [IO.Path]::GetFullPath($Results)
$project = Join-Path $Destination 'ESQLProbe.uproject'
$editor = Join-Path $Engine 'Binaries/Win64/UnrealEditor-Cmd.exe'
$build = Join-Path $Engine 'Build/BatchFiles/Build.bat'
if (!(Test-Path -LiteralPath $editor) -or !(Test-Path -LiteralPath $build)) { throw 'Supply the Unreal Engine directory.' }
if (Test-Path -LiteralPath $Results) { throw 'Choose a new results directory.' }
New-Item -ItemType Directory -Path $Results | Out-Null
$profiles = [ordered]@{
    rules = @('rules')
    trade = @('items','loot')
    effects = @('effects')
    narrative = @('dialogue','quests')
    production = @('items','interactions','simulation')
    action = @('attributes','effects','dynamic_actions')
    roguelike = @('items','effects','loot','progression','dynamic_actions','director','interactions','scenarios')
    full = @('items','attributes','effects','dialogue','quests','loot','progression','dynamic_actions','director','interactions','scenarios','simulation')
}
foreach ($entry in $profiles.GetEnumerator()) {
    $case = Join-Path $Results $entry.Key
    & "$PSScriptRoot/PrepareHost.ps1" -Destination $Destination -Features $entry.Value | Out-Null
    & $build ESQLProbeEditor Win64 Development "-Project=$project" -WaitMutex -DisableAdaptiveUnity
    if ($LASTEXITCODE) { throw "Could not build $($entry.Key)" }
    & $editor $project -game -ESGCheck -nullrhi -unattended -nosound -nop4 -NoSteam "-UserDir=$case" "-abslog=$case.log"
    if ($LASTEXITCODE) { throw "Smoke check failed for $($entry.Key) at $case" }
    $data = Get-Content -LiteralPath "$case/Saved/ESGCheck.json" -Raw | ConvertFrom-Json
    if (!$data.passed -or $data.world_release -ne 4 -or !$data.upgraded -or !$data.older_refused -or !$data.replayed -or
        $data.compasses -ne 1 -or $data.gold -ne 0) { throw "Unexpected transaction result for $($entry.Key)" }
    if ($entry.Key -eq 'full' -and (!$data.expedition -or $data.expedition_reopens -ne 2)) {
        throw 'Full probe did not complete both survey reopens.'
    }
    $loaded = @($data.features.PSObject.Properties | Where-Object { $_.Value } | ForEach-Object { $_.Name })
    $expected = @('rules') + $entry.Value
    if ('effects' -in $expected) { $expected += 'attributes' }
    $expected = @($expected | Sort-Object -Unique)
    if ('attributes' -in $expected -and !$data.attribute_rows_reopened) { throw "Typed attribute rows failed to reopen in $($entry.Key)" }
    if (Compare-Object -ReferenceObject $expected -DifferenceObject $loaded) { throw "Wrong modules in $($entry.Key)" }
    Write-Output "Passed $($entry.Key) with $($loaded.Count) runtime modules"
}
