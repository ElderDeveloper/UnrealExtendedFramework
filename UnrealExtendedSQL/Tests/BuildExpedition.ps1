# Copyright Kemal Erdem YILMAZ. All Rights Reserved.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Project)
$ErrorActionPreference = 'Stop'
$Project = [IO.Path]::GetFullPath($Project)
if (!(Test-Path -LiteralPath "$Project/.esql-acceptance-host" -PathType Leaf)) { throw 'Prepare a disposable host first.' }
$source = "$Project/Database/Expedition"
$stage = "$Project/Content/Expedition"
New-Item -ItemType Directory -Force -Path $stage | Out-Null
python -B "$Project/Plugins/UnrealExtendedSQL/Tools/esql.py" build --source $source --out "$stage/Catalog.db" --world-out "$stage/World.sql" --manifest-out "$stage/Manifest.json"
if ($LASTEXITCODE -ne 0) { throw 'Expedition source validation failed.' }
foreach ($path in @('profile.json','queries/list_missions.sql','queries/list_missions.contract.json',
        'queries/mission_progress.sql','queries/mission_progress.contract.json',
        'commands/set_progress.sql','commands/set_progress.contract.json',
        'commands/buy_perk.sql','commands/buy_perk.contract.json')) {
    Copy-Item -LiteralPath "$source/$path" -Destination $stage -Force
}
