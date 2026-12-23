# Copyright Moon Punch Games. All Rights Reserved.

# Each case launches the staged Development executable in a new process.
param([Parameter(Mandatory)][string]$Package, [switch]$Trace, [switch]$RepeatedViews)
$ErrorActionPreference = 'Stop'
$project = (Resolve-Path -LiteralPath (Join-Path $Package 'Windows/AnimationTrial')).Path
$game = Join-Path $project 'Binaries/Win64/AnimationTrial.exe'
$results = Join-Path $project 'Saved/Trial'
$report = Join-Path $PSScriptRoot 'ReportViews.ps1'
if (!(Test-Path -LiteralPath $game -PathType Leaf)) { throw "Missing $game" }
$hash = (Get-FileHash -LiteralPath $game -Algorithm SHA256).Hash
$cases = @(
    @{ Id='ViewsStaged'; Flags=@() }
    @{ Id='ViewsStagedWarm'; Flags=@('-WarmTrial'); Compare='ViewsStaged' }
    @{ Id='ViewsCacheStaged'; Flags=@('-SurfaceCache'); Compare='ViewsStaged' }
    @{ Id='ViewsCullStaged'; Flags=@('-TrialCull') }
    @{ Id='ViewsCacheCullStaged'; Flags=@('-TrialCull','-SurfaceCache'); Compare='ViewsCullStaged' }
    @{ Id='ViewsCullIndirectStaged'; Flags=@('-TrialIndirect'); Compare='ViewsCullStaged' }
    @{ Id='ViewsCullGPUSceneStaged'; Flags=@('-TrialGPUScene'); Compare='ViewsCullStaged' }
)
if ($RepeatedViews) {
    $cases += @(
        @{ Id='ViewsCullGPUSceneRepeatedStaged'; Flags=@('-TrialGPUScene','-TrialRepeatedViews') }
        @{ Id='ViewsCacheCullGPUSceneRepeatedStaged'; Flags=@('-TrialGPUScene','-TrialRepeatedViews','-SurfaceCache'); Compare='ViewsCullGPUSceneRepeatedStaged' }
    )
}
$images = @{}
$rows = foreach ($case in $cases) {
    $id = $case.Id
    $folder = Join-Path $results $id
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    $log = Join-Path $folder 'Trial.log'
    $options = @('-RenderOffscreen','-d3d12','-Windowed','-ForceRes','-ResX=1920','-ResY=1080',
        '-unattended','-nosound','-nopause','-nosplash','-nop4','-TrialSmoke','-Population=1',
        '-TrialViews','-StagePages','-statnamedevents','-ini:Engine:[SystemSettings]:r.PSOPrecache.Validation=2',
        '-ini:Engine:[SystemSettings]:r.PSOPrecache.LightMapPolicyMode=0',
        '-ini:Engine:[SystemSettings]:r.PSOPrecache.ProxyCreationWhenPSOReady=1',
        '-ini:Engine:[SystemSettings]:r.PSOPrecache.ProxyCreationDelayStrategy=0',
        '-ini:Engine:[SystemSettings]:r.PSOPrecaching=1',"-abslog=$log") + $case.Flags
    if ($Trace) {
        # UE refuses to open an existing trace. Keep earlier captures available.
        if (Test-Path -LiteralPath "$folder/Trial.utrace" -PathType Leaf) {
            Rename-Item -LiteralPath "$folder/Trial.utrace" -NewName "Trial-$([guid]::NewGuid()).utrace"
        }
        $options += @('-trace=default,loadtime,file,gpu',"-tracefile=$folder/Trial.utrace")
    }
    $status = 'Failed'
    $issue = ''
    $code = $null
    $summary = $null
    $matches = $null
    $started = [datetime]::UtcNow
    try {
        & $game @options | Out-Null
        $code = $LASTEXITCODE
        if ($code -ne 0) { throw "Process returned $code" }
        foreach ($file in 'Trial.log','Views.csv','Passes.csv','Packets.csv','Images.csv','Assets.csv','PageLifetime.csv','Audit.csv','Preparation.csv','GPUScopes.csv',
            'Capture-027.png','Capture-073.png','Capture-121.png','Capture-181.png') {
            $item = Get-Item -LiteralPath (Join-Path $folder $file)
            if (!$item.Length -or $item.LastWriteTimeUtc -lt $started) { throw "Stale or empty $file" }
        }
        if (!(Select-String -LiteralPath $log -Pattern 'AnimationTrial complete N=1 ' -Quiet)) { throw 'Incomplete process log' }
        if ($Trace) {
            $traceFile = Get-Item -LiteralPath "$folder/Trial.utrace"
            if (!$traceFile.Length -or $traceFile.LastWriteTimeUtc -lt $started) { throw 'Incomplete trace' }
        }
        if ($RepeatedViews) {
            $preparation = @(Import-Csv -LiteralPath "$folder/Preparation.csv")
            if ($preparation.Count -ne 1 -or $preparation[0].initial_pages_ready -ne '1') {
                throw 'The first staged pages must be resident before the view comparison clock starts.'
            }
        }
        $stamps = Import-Csv -LiteralPath "$folder/GPUScopes.csv"
        if ($stamps.scope -notcontains 'EAnim.Solve' -or
            ($case.Flags.Contains('-SurfaceCache') -and $stamps.scope -notcontains 'EAnim.FinishSurface')) {
            throw 'Missing animation GPU timestamps'
        }
        if ($case.Flags.Contains('-TrialRepeatedViews')) {
            # Use the per-draw cell records. Body and shadow cache hits are independent.
            $cell = @(Import-Csv -LiteralPath "$folder/Passes.csv" | Where-Object {
                $_.surface -eq 'cell' -and $_.shader -eq 'EAnimBasePass' -and $_.gpuScene -eq '1' -and $_.instances -eq '4'
            })
            if (!$cell.Count -or @($cell | Where-Object poses -ne '4').Count) { throw 'Missing per-instance solve coverage.' }
            $hits = @($cell | Where-Object { [long]$_.surfaceBytes -gt 0 })
            if ($case.Flags.Contains('-SurfaceCache')) {
                if (!$hits.Count -or !($cell | Where-Object {
                    [long]$_.surfaceBytes -eq 0 -and [long]$_.epoch -gt [long]$hits[0].epoch -and [long]$_.epoch -lt [long]$hits[-1].epoch
                } | Select-Object -First 1)) { throw 'Missing cache hit, bypass and recovery sequence.' }
            } elseif ($hits.Count) { throw 'Unexpected cache in direct reference.' }
        }
        $summary = @(Import-Csv -LiteralPath "$folder/Views.csv")[0]
        $argsReport = @{Folder=$folder; LogPath=$log; Executable=$game}
        $images[$id] = @{}
        foreach ($image in Import-Csv -LiteralPath "$folder/Images.csv") { $images[$id][$image.frame] = $image.crc32 }
        if ($case.Compare -and $images.ContainsKey($case.Compare)) {
            $argsReport.CompareFolder = Join-Path $results $case.Compare
            $matches = @($images[$id].Keys | Where-Object { $images[$id][$_] -eq $images[$case.Compare][$_] }).Count
        }
        & $report @argsReport | Out-Null
        $audit = @(Import-Csv -LiteralPath "$folder/Audit.csv")
        $last = $audit[-1]
        if ($last.retired -ne '1' -or $last.contacts -ne '1' -or $last.bodyPending -ne '0' -or
            $last.casterPending -ne '0' -or $last.cellPending -ne '0' -or $last.ticketConflicts -ne '0' -or
            $last.prematureReads -ne '0' -or $audit[26].contacts -ne '0' -or $audit[27].contacts -ne '1') {
            throw 'Missing or delayed contact, incomplete readback or page lifetime failure.'
        }
        $assets = @(Import-Csv -LiteralPath "$folder/Assets.csv")
        if ($assets.Count -ne 8 -or @($assets | Where-Object validated -ne '1').Count) { throw 'Invalid staged payloads' }
        if ($summary.passed -ne '1' -or $images[$id].Count -ne 4) { throw 'View assertions failed' }
        if ($case.Compare -and $matches -ne 4) { throw 'Check the four captures against the reference run' }
        $status = 'Passed'
    } catch { $issue = $_.Exception.Message }
    [pscustomobject]@{
        Run=$id; Status=$status; ExitCode=$code; Harness=$summary.passed; Errors=$summary.errors
        Reference=$case.Compare; ImageMatches=$matches; GPUStamps=$summary.bodyGpuVerified
        SceneCulling=$case.Flags.Contains('-TrialGPUScene'); Indirect=$case.Flags.Contains('-TrialIndirect')
        SubmittedMin=$summary.cullMinVisible; SubmittedMax=$summary.cullMaxVisible
        PageFrames=$summary.pagedFrames; ColdFrames=$summary.fallbackFrames
        Seconds=([datetime]::UtcNow-$started).TotalSeconds.ToString('F3',[Globalization.CultureInfo]::InvariantCulture)
        ExecutableSHA256=$hash; Issue=$issue
    }
}
$rows | Export-Csv -LiteralPath "$results/ViewMatrix.csv" -NoTypeInformation
& "$PSScriptRoot/ReportViewCosts.ps1" -Results $results
# Hash cooked files only after the last process exits, so the evidence collection
# itself does not warm the package data ahead of the first timing sample.
$containers = @(Get-ChildItem -LiteralPath "$project/Content/Paks" -File |
    Where-Object { $_.Extension -in '.utoc','.ucas','.pak' })
$containers | ForEach-Object {
    [pscustomobject]@{File=$_.Name; Bytes=$_.Length; SHA256=(Get-FileHash $_.FullName -Algorithm SHA256).Hash}
} | Export-Csv -LiteralPath "$results/ViewContainers.csv" -NoTypeInformation
$payloads = @($containers | Where-Object { $_.Extension -eq '.ucas' -and $_.Length -gt 0 })
if (!$payloads.Count -or !@($payloads | Where-Object { "$($_.BaseName).utoc" -in $containers.Name }).Count) {
    throw 'No paired IoStore table and payload in the staged package.'
}
$rows | Format-Table Run,Status,ExitCode,Harness,ImageMatches,GPUStamps,PageFrames,Issue -AutoSize
if (@($rows | Where-Object Status -ne 'Passed').Count) { throw "Inspect $results/ViewMatrix.csv and individual run folders." }
$checks = @(Import-Csv "$results/ViewPipelines.csv")
if ($checks.Count -ne $cases.Count -or @($checks | Where-Object {
    [int]$_.AnimationMisses -or [int]$_.AnimationLate -or [int]$_.MissingShaders -or
    [int]$_.ComputePending -or [int]$_.ComputeMissed -or ![int]$_.ComputeChecks -or [int]$_.SyncTrialLoads
}).Count) { throw "Inspect first-use readiness in $results/ViewPipelines.csv" }
