# Copy just the redistributable sources into an isolated UE project.
param([ValidatePattern('^[a-zA-Z0-9_-]+$')][string]$Trial = 'EA-24017')
$ErrorActionPreference = 'Stop'
$dest = Join-Path $env:TEMP $Trial
$family = Split-Path (Split-Path $PSScriptRoot)
if ((Test-Path -LiteralPath $dest) -and !(Test-Path -LiteralPath "$dest/AnimationTrial.uproject")) {
    throw "Unrelated directory at $dest"
}
New-Item -ItemType Directory -Force -Path "$dest/Content" | Out-Null
# A copied file can have an earlier timestamp than the last successful build.
# Touch only changed sources, including the sample itself, to invalidate stale UBT objects.
function Copy-TrialSourceTree([string]$Source, [string]$Destination) {
    foreach ($item in Get-ChildItem -LiteralPath $Source -Recurse -File) {
        $relative = $item.FullName.Substring($Source.Length + 1)
        $target = Join-Path $Destination $relative
        if ((Test-Path -LiteralPath $target) -and
            (Get-FileHash -LiteralPath $target).Hash -eq (Get-FileHash -LiteralPath $item.FullName).Hash) { continue }
        New-Item -ItemType Directory -Force -Path (Split-Path $target) | Out-Null
        Copy-Item -LiteralPath $item.FullName -Destination $target -Force
        (Get-Item -LiteralPath $target).LastWriteTimeUtc = [DateTime]::UtcNow
    }
}
Copy-TrialSourceTree "$PSScriptRoot/AnimationTrial" $dest
foreach ($plugin in 'UnrealExtendedFoundation','UnrealExtendedAnimation') {
    $out = "$dest/Plugins/$plugin"
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    Copy-Item -LiteralPath "$family/$plugin/$plugin.uplugin" -Destination $out -Force
    foreach ($folder in 'Source','Shaders','Config','Content','Resources') {
        $source = "$family/$plugin/$folder"
        if (Test-Path -LiteralPath $source -PathType Container) {
            Copy-TrialSourceTree $source "$out/$folder"
        }
    }
}
Write-Output "$dest/AnimationTrial.uproject"
