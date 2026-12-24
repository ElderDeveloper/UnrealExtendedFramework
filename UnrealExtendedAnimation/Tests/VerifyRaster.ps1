# Copyright Moon Punch Games. All Rights Reserved.
# Recompute the reports from captured poses and either raw buffers or lit PNGs.
param([string]$Evidence, [switch]$Lit)
$ErrorActionPreference = 'Stop'
if ($Lit) {
    if (!$Evidence) { $Evidence = "$PSScriptRoot/Evidence/Adoption/Takes" }
    $archive = 'Reference.zip'
    $reports = 'TakeComparison.csv','TraceComparison.csv','PixelComparison.csv'
} else {
    if (!$Evidence) { $Evidence = "$PSScriptRoot/Evidence/CurrentHardware/Raster" }
    $archive = 'Raster.zip'
    $reports = 'RasterComparison.csv','RasterTrace.csv'
}
$root = (Resolve-Path -LiteralPath $env:TEMP).Path
$dest = Join-Path $root "EAnim-Raster-$([guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Path $dest | Out-Null
try {
    Expand-Archive -LiteralPath "$Evidence/$archive" -DestinationPath $dest
    $takes = Join-Path $dest 'Takes'
    $checks = @(& "$PSScriptRoot/CompareTakes.ps1" -Takes $takes -Raster:(!$Lit))
    if ($Lit) {
        if ($checks.Count -ne 1 -or $checks[0].imagePairs -ne 5) { throw 'Incomplete lit replay' }
    } elseif ($checks.Count -ne 7 -or ($checks | Where-Object { !$_.pass })) { throw 'Incomplete raster replay' }
    foreach ($report in $reports) {
        $rows = @(Import-Csv -LiteralPath "$takes/$report")
        $stored = @(Import-Csv -LiteralPath "$Evidence/$report")
        if ($stored.Count -ne $rows.Count -or (Compare-Object $rows $stored -Property $rows[0].PSObject.Properties.Name -SyncWindow 0)) {
            throw "Capture and archived measurements disagree in $report"
        }
    }
    if ($Lit) { $checks }
    else { $checks | Select-Object frame,commonPixels,maxEdgePx,maxVelocityErrorPx,pass }
} finally {
    $folder = Get-Item -LiteralPath $dest
    if ($folder.FullName -ne $dest -or $folder.Parent.FullName -ne $root -or
        ($folder.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw "Unexpected scratch path $dest" }
    Remove-Item -LiteralPath $dest -Recurse -Force
}
