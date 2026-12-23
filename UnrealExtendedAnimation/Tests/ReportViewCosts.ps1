# Copyright Moon Punch Games. All Rights Reserved.

# Rebuild comparisons using the recorded process list, independent of the staged binary.
param([Parameter(Mandatory)][string]$Results)
$ErrorActionPreference = 'Stop'
$gpu = [Collections.Generic.List[object]]::new()
$passes = [Collections.Generic.List[object]]::new()
$pipelines = foreach ($run in Import-Csv -LiteralPath "$Results/ViewMatrix.csv") {
    $path = Join-Path $Results $run.Run
    if (!(Test-Path -LiteralPath "$path/Audit.csv")) { continue }
    $checks = @(Import-Csv -LiteralPath "$path/Audit.csv")
    $pages = @(Import-Csv -LiteralPath "$path/PageLifetime.csv")
    $last = $checks[-1]
    $scopes = 0
    if (Test-Path -LiteralPath "$path/GPUScopes.csv") {
        $samples = @(Import-Csv -LiteralPath "$path/GPUScopes.csv")
        $scopes = $samples.Count
        foreach ($group in ($samples | Group-Object scope,queue)) {
            $a = @($group.Group | ForEach-Object { [double]$_.inclusiveUs } | Sort-Object)
            $entry = $group.Group[0]
            $gpu.Add([pscustomobject]@{
                Run=$run.Run; Queue=$entry.queue; Scope=$entry.scope; Samples=$a.Count
                P50Us=$a[[math]::Ceiling(.5*$a.Count)-1].ToString('F4',[Globalization.CultureInfo]::InvariantCulture)
                P95Us=$a[[math]::Ceiling(.95*$a.Count)-1].ToString('F4',[Globalization.CultureInfo]::InvariantCulture)
                MaxUs=$a[-1].ToString('F4',[Globalization.CultureInfo]::InvariantCulture)
            })
        }
    }
    $rows = Import-Csv -LiteralPath "$path/Passes.csv" | Where-Object { $_.shader -notin 'EAnimView','EAnimGPU' }
    foreach ($group in ($rows | Group-Object surface,shader,capture)) {
        $entry = $group.Group[0]
        $passes.Add([pscustomobject]@{
            Run=$run.Run; Surface=$entry.surface; Shader=$entry.shader; Capture=$entry.capture
            Bindings=$group.Count; Indirect=($group.Group | Measure-Object -Property indirect -Sum).Sum
            GPUScene=($group.Group | Measure-Object -Property gpuScene -Sum).Sum
            Vertices=($group.Group | Measure-Object -Property vertices -Sum).Sum
            Triangles=($group.Group | Measure-Object -Property triangles -Sum).Sum
            Revisions=@($group.Group.revision | Sort-Object -Unique).Count
            PeakFinishBytes=($group.Group | Measure-Object -Property surfaceBytes -Maximum).Maximum
            PeakCacheBytes=($group.Group | Measure-Object -Property workingBytes -Maximum).Maximum
        })
    }
    $log = Get-Content -LiteralPath "$path/Trial.log"
    $compute = @($log | Select-String -Pattern 'EAnim first use solve=')
    # Record which vertex factory first requested each pipeline. The engine's
    # default scene can request unrelated static-mesh pipelines during startup.
    $requests = @(foreach ($block in $log | Select-String -Pattern 'PSOPrecachingState:\s*(Missed|Too Late)' -Context 0,4) {
        $detail = $block.Context.PostContext
        if ($detail.Count -lt 4) { throw "Truncated pipeline log in $path" }
        [pscustomobject]@{
            Status=$block.Matches[0].Groups[1].Value
            Material=($detail[0] -split ':',2)[-1].Trim()
            Factory=($detail[1] -split ':',2)[-1].Trim()
            Component=($detail[2] -split ':',2)[-1].Trim()
            Pass=($detail[3] -split ':',2)[-1].Trim()
        }
    })
    $own = @($requests | Where-Object Factory -like '*EAnim*')
    if ($requests.Count) { $requests | Export-Csv -LiteralPath "$path/PipelineRequests.csv" }
    elseif (Test-Path "$path/PipelineRequests.csv") { Set-Content -LiteralPath "$path/PipelineRequests.csv" -Value 'Status,Material,Factory,Component,Pass' }
    $miss = @($log | Select-String -Pattern 'PSO.*(precache miss|missed|too ?late|creation hitch)|missing cached shadermap|missing shader resource')
    [IO.File]::WriteAllLines("$path/PipelineWarnings.txt",[string[]]@($miss | ForEach-Object Line))
    $mounts = @($log | Select-String -Pattern '(LogIoDispatcher|LogIoStore|LogPakFile).*\.utoc')
    [IO.File]::WriteAllLines("$path/ContainerMounts.txt",[string[]]@($mounts | ForEach-Object Line))
    $deltas = @($pages | Where-Object { [int]$_.frame -lt 230 } | ForEach-Object { [double]$_.deltaMs } | Sort-Object)
    [pscustomobject]@{
        Run=$run.Run; Status=$run.Status; Scopes=$scopes; PipelineLogWarnings=$miss.Count
        MissingShaders=@($miss | Select-String -Pattern 'missing cached shadermap|missing shader resource').Count
        LatePSOLines=@($miss | Select-String -Pattern 'too ?late').Count
        AnimationMisses=@($own | Where-Object Status -eq 'Missed').Count
        AnimationLate=@($own | Where-Object Status -eq 'Too Late').Count
        MountLogLines=$mounts.Count
        TickP95Ms=$deltas[[math]::Ceiling(.95*$deltas.Count)-1].ToString('F4',[Globalization.CultureInfo]::InvariantCulture)
        TickMaxMs=$deltas[-1].ToString('F4',[Globalization.CultureInfo]::InvariantCulture)
        PreparationMs=if (Test-Path "$path/Preparation.csv") { (Import-Csv "$path/Preparation.csv").preparation_ms }
        ComputeChecks=$compute.Count; ComputePending=@($compute | Select-String -Pattern 'Active|TooLate|Too Late|Precaching').Count
        ComputeMissed=@($compute | Select-String -Pattern 'Missed').Count
        SyncTrialLoads=$last.syncTrialPackages; PrecacheEnabled=$pages[0].psoEnabled
        MainPendingTicks=@($checks | Where-Object mainPSOPending -eq '1').Count
        CasterPendingTicks=@($checks | Where-Object casterPSOPending -eq '1').Count
        PeakRequests=($checks | Measure-Object -Property globalPSORequests -Maximum).Maximum
        PeakProcessBytes=($pages | Measure-Object -Property peakProcessBytes -Maximum).Maximum
        PeakReservation=($pages | Measure-Object -Property reservedBytes -Maximum).Maximum
        FirstPageReadMs=($pages | Where-Object { [int]$_.readGroups -gt 0 } | Select-Object -First 1).elapsedMs
        DrainedAt=($checks | Where-Object retired -eq '1' | Select-Object -First 1).frame
        Uploads=$pages[-1].uploadsIssued; Uploaded=$pages[-1].uploadFencesPassed; Discarded=$pages[-1].discarded
        ReadGroups=$pages[-1].readGroups; Retired=$pages[-1].readGroupsRetired; Remaining=$pages[-1].reservedBytes
        Contacts=$last.contacts
    }
}
$pipelines | Export-Csv -LiteralPath "$Results/ViewPipelines.csv" -NoTypeInformation
$gpu | Export-Csv -LiteralPath "$Results/ViewGPU.csv" -NoTypeInformation
$passes | Export-Csv -LiteralPath "$Results/ViewGeometry.csv" -NoTypeInformation
