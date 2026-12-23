# Copyright Kemal Erdem YILMAZ. All Rights Reserved.
# Copy only the host and its source dependencies. Never inherit the consumer's binaries or catalog.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference = 'Stop'
$Destination = [IO.Path]::GetFullPath($Destination)
$marker = Join-Path $Destination '.esql-acceptance-host'
if (Test-Path -LiteralPath $Destination) {
    if (!(Test-Path -LiteralPath $marker -PathType Leaf)) { throw 'Use a fresh host directory.' }
} else {
    New-Item -ItemType Directory -Path $Destination | Out-Null
    New-Item -ItemType File -Path $marker | Out-Null
}
$framework = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
# A host can be prepared again after the plugin changed. A deleted or renamed source file must not stay in the build.
function Copy-Part([string]$Path, [string]$Folder) {
    $old = Join-Path $Folder (Split-Path $Path -Leaf)
    if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Recurse -Force }
    Copy-Item -LiteralPath $Path -Destination $Folder -Recurse -Force
}
foreach ($part in @('Config','Source','Database','ESQLProbe.uproject','MakeCatalog.py','CrashProbe.py')) {
    Copy-Part (Join-Path "$PSScriptRoot/Host" $part) $Destination
}
foreach ($name in @('UnrealExtendedFoundation','UnrealExtendedSQL')) {
    $source = Join-Path $framework $name
    $dest = Join-Path $Destination "Plugins/$name"
    New-Item -ItemType Directory -Path $dest -Force | Out-Null
    foreach ($part in @("$name.uplugin",'Source','Config','Resources','Tools')) {
        $path = Join-Path $source $part
        if (Test-Path -LiteralPath $path) { Copy-Part $path $dest }
    }
}
$profiles = Join-Path $Destination 'Content/SQL'
New-Item -ItemType Directory -Path $profiles -Force | Out-Null
Copy-Part "$PSScriptRoot/../Samples/BlankSQL/Content/SQL/campaign" $profiles
python (Join-Path $Destination 'MakeCatalog.py')
if ($LASTEXITCODE -ne 0) { throw 'The probe catalog could not be generated.' }
& "$PSScriptRoot/BuildExpedition.ps1" -Project $Destination
