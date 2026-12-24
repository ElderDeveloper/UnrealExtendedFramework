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
# An equal file keeps its time. A changed one gets the current time, because its own can be older than the last binary,
# and then the build would take it for up to date.
function Copy-Part([string]$Path, [string]$Folder) {
    $target = Join-Path $Folder (Split-Path $Path -Leaf)
    if (Test-Path -LiteralPath $Path -PathType Leaf) { Copy-Changed $Path $target; return }
    $root = (Resolve-Path -LiteralPath $Path).ProviderPath.TrimEnd('\', '/')
    New-Item -ItemType Directory -Path $target -Force | Out-Null
    $kept = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($item in Get-ChildItem -LiteralPath $root -Recurse -Force) {
        $copy = Join-Path $target $item.FullName.Substring($root.Length + 1)
        [void]$kept.Add([IO.Path]::GetFullPath($copy))
        if ($item.PSIsContainer) { New-Item -ItemType Directory -Path $copy -Force | Out-Null } else { Copy-Changed $item.FullName $copy }
    }
    Get-ChildItem -LiteralPath $target -Recurse -Force | Where-Object { !$kept.Contains($_.FullName) } |
        Sort-Object { $_.FullName.Length } -Descending | Remove-Item -Recurse -Force
}
function Copy-Changed([string]$Path, [string]$Target) {
    if (Test-Path -LiteralPath $Target -PathType Leaf) {
        if ((Get-Item -LiteralPath $Path).Length -eq (Get-Item -LiteralPath $Target).Length -and
            (Get-FileHash -LiteralPath $Path).Hash -eq (Get-FileHash -LiteralPath $Target).Hash) { return }
    }
    New-Item -ItemType Directory -Path (Split-Path $Target -Parent) -Force | Out-Null
    Copy-Item -LiteralPath $Path -Destination $Target -Force
    (Get-Item -LiteralPath $Target).LastWriteTime = Get-Date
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
# The window's tests edit a copy of the sample project.
$samples = Join-Path $Destination 'Plugins/UnrealExtendedSQL/Samples'
New-Item -ItemType Directory -Path $samples -Force | Out-Null
if (Test-Path -LiteralPath "$PSScriptRoot/../Samples/Expedition") { Copy-Part "$PSScriptRoot/../Samples/Expedition" $samples }
$profiles = Join-Path $Destination 'Content/SQL'
New-Item -ItemType Directory -Path $profiles -Force | Out-Null
Copy-Part "$PSScriptRoot/../Samples/BlankSQL/Content/SQL/campaign" $profiles
python (Join-Path $Destination 'MakeCatalog.py')
if ($LASTEXITCODE -ne 0) { throw 'The probe catalog could not be generated.' }
& "$PSScriptRoot/BuildExpedition.ps1" -Project $Destination
