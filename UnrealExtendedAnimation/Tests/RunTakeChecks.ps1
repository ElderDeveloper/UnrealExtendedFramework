# Compare the standard UE and custom surfaces in independent, offscreen processes.
param([Parameter(Mandatory)][string]$Package, [switch]$Providers, [switch]$CrowdOnly, [switch]$Shipping, [switch]$RasterOnly,
    [ValidateRange(1,10)][int]$Runs=1)
$ErrorActionPreference = 'Stop'
$project = Join-Path $Package 'Windows/AnimationTrial'
$binary = if ($Shipping) { 'AnimationTrial-Win64-Shipping.exe' } else { 'AnimationTrial.exe' }
$game = Join-Path $project "Binaries/Win64/$binary"
if (!(Test-Path -LiteralPath $game)) { throw "No $binary under $Package" }
$user = (Resolve-Path -LiteralPath $project).Path
if ($RasterOnly) {
    if ($Providers -or $CrowdOnly -or $Runs -ne 1) { throw 'Use -RasterOnly by itself for one capture pair.' }
    $user = Join-Path $user 'Raster'
}
$out = Join-Path $user 'Saved/Trial'
New-Item -ItemType Directory -Path $out -Force | Out-Null
function Invoke-TrialCapture([string]$Name, [string[]]$Options, [string[]]$Files) {
    $start = [datetime]::UtcNow
    $log = Join-Path $out "$Name.log"
    & $game -RenderOffscreen -d3d12 -Windowed -ForceRes -ResX=1920 -ResY=1080 -unattended -nosound -nopause -nosplash -nop4 -TrialSmoke "-abslog=$log" "-UserDir=$user" @Options | Out-Null
    if ($LASTEXITCODE -ne 0 -or (!$Shipping -and (Select-String -LiteralPath $log -Pattern 'LogTemp: Error:|Fatal error|Assertion failed'))) {
        throw "Failed $Name. Inspect $log"
    }
    foreach ($file in $Files) {
        $item = Get-Item -LiteralPath (Join-Path $out $file)
        if ($item.LastWriteTimeUtc -lt $start -or !$item.Length) { throw "Stale capture $file" }
    }
}
if ($RasterOnly) {
    foreach ($kind in 'Native','Direct') {
        $files = @("Takes/$kind.csv")
        foreach ($frame in '027','087','121','176','177','180','181') { $files += "Takes/$kind-$frame.raster" }
        Invoke-TrialCapture $kind @("-${kind}Take",'-TrialRaster') $files
    }
    & "$PSScriptRoot/CompareTakes.ps1" -Takes "$out/Takes" -Raster
    Write-Output "Raster reports in $out/Takes"
    return
}
if (!$CrowdOnly) {
    foreach ($kind in 'Native','Direct') {
        $files = @("Takes/$kind.csv")
        foreach ($frame in '027','087','121','177','181') { $files += "Takes/$kind-$frame.png" }
        Invoke-TrialCapture $kind @("-${kind}Take",'-Deterministic','-FPS=60') $files
    }
    & "$PSScriptRoot/CompareTakes.ps1" -Takes "$out/Takes"
    Invoke-TrialCapture 'Trace' @('-TrialTrace') @('StandaloneTrace.csv')
    if ((Import-Csv -LiteralPath "$out/StandaloneTrace.csv").Count -ne 1680) { throw 'Incomplete standalone trace' }
}
if ($Providers -and !$CrowdOnly) {
    Invoke-TrialCapture 'Providers' @('-TrialProviders') @('Providers.csv','Network.txt')
    Invoke-TrialCapture 'Stairs' @('-Elbow','-Stairs') @('../Stairs.csv','../StairsSummary.csv')
    if ((Import-Csv -LiteralPath "$out/../StairsSummary.csv").pass -ne '1') { throw 'Stair recovery failed' }
}
if ($Providers -or $CrowdOnly) {
  $history = @{}
  # Keep paired repeats adjacent so that load changes during the rest of the sweep affect fewer pairs.
  foreach ($n in 1000,5000,10000) {
    foreach ($phase in 'Mixed','Unique') {
        for ($run=1; $run -le $Runs; ++$run) {
            $batch = if ($Runs -gt 1) { "Combined-$run" } else { 'Combined' }
            foreach ($mode in 'Direct','Shared') {
                $options = @("-Population=$n",'-Measure','-ProviderCrowd')
                if ($mode -eq 'Direct') { $options += '-Direct' }
                if ($phase -eq 'Unique') { $options += '-Unique' }
                $id = "$n-$mode-$phase"
                $frames = "Frames-$id--1.csv"
                Invoke-TrialCapture $id $options @('ProviderCrowd.csv','../AnimationTrial.csv',$frames)
                $dir = New-Item -ItemType Directory -Path "$out/$batch/$id" -Force
                Copy-Item -LiteralPath "$out/$frames","$out/ProviderCrowd.csv","$out/../AnimationTrial.csv" -Destination $dir.FullName -Force
                $stream = @(Import-Csv -LiteralPath "$out/$frames")
                if ($stream.Count -ne 240) { throw "Incomplete run $id" }
                $data = @(Import-Csv -LiteralPath "$out/ProviderCrowd.csv")
                $last = $data[-1]
                if ($data.Count -ne 240 -or $last.frame -ne '239' -or $last.interrupted_owner -ne 'giver' -or
                    [int]$last.face_only -ne $n * 8 / 500 -or [int]$last.paired_roles -ne $n / 250 -or
                    [int]$last.garment_panels -ne $n / 250 -or
                    [int]$last.transfers -ne $n / 500 - 1 -or $last.falls -ne '1' -or
                    $last.physical_joins -ne '1' -or $last.recoveries -ne '1') {throw "Provider outcome mismatch at $id"}
                $commands = $stream.commandHash -join ','
                if ($run -eq 1) { $history[$id] = $commands }
                elseif ($history[$id] -ne $commands) { throw "Replay mismatch at $id in run $run" }
                if ($mode -eq 'Direct') { $reference = $commands }
                elseif ($commands -ne $reference) { throw "Command mismatch at $id" }
            }
        }
    }
  }
}
Write-Output "Reports in $out"
