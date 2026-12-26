# Copyright Kemal Erdem YILMAZ. All Rights Reserved.
# Use only the isolated probe's plugin copies in two new projects.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Engine,
    [Parameter(Mandatory)][string]$PreparedHost,
    [Parameter(Mandatory)][string]$Results,
    [switch]$ContentOnly
)
$ErrorActionPreference = 'Stop'
$editor = Join-Path $Engine 'Binaries/Win64/UnrealEditor-Cmd.exe'
$build = Join-Path $Engine 'Build/BatchFiles/Build.bat'
$PreparedHost = [IO.Path]::GetFullPath($PreparedHost)
$Results = [IO.Path]::GetFullPath($Results)
if (!(Test-Path -LiteralPath "$PreparedHost/.esql-acceptance-host" -PathType Leaf) -or
    !(Test-Path -LiteralPath $editor) -or !(Test-Path -LiteralPath $build)) {
    throw 'Supply a prepared and built Win64 editor host plus its Unreal Engine directory.'
}
if (Test-Path -LiteralPath $Results) { throw 'Use a new results directory.' }
New-Item -ItemType Directory -Path $Results | Out-Null
foreach ($name in 'TradingBlank','EffectsNative') {
    $native = $name -eq 'EffectsNative'
    if ($native -and $ContentOnly) { continue }
    $base = "$Results/$name"
    $project = "$base/$name.uproject"
    New-Item -ItemType Directory -Path "$base/Config","$base/Content" | Out-Null
    $descriptor = [ordered]@{
        FileVersion = 3
        EngineAssociation = '5.6'
        Plugins = @(@{Name='UnrealExtendedSQLGameplay';Enabled=$true})
    }
    foreach ($plugin in 'UnrealExtendedFoundation','UnrealExtendedSQL','UnrealExtendedSQLGameplay') {
        $from = "$PreparedHost/Plugins/$plugin"
        $target = "$base/Plugins/$plugin"
        New-Item -ItemType Directory -Path $target | Out-Null
        Copy-Item -LiteralPath "$from/$plugin.uplugin" -Destination $target
        if ($native) {
            Copy-Item -LiteralPath "$from/Source" -Destination $target -Recurse
        } else {
            New-Item -ItemType Directory -Path "$target/Binaries/Win64" | Out-Null
            Get-ChildItem -LiteralPath "$from/Binaries/Win64" -File | Where-Object {
                $_.Name -eq 'UnrealEditor.modules' -or $_.Extension -eq '.dll'
            } | Copy-Item -Destination "$target/Binaries/Win64"
        }
    }
    @('[/Script/EngineSettings.GameMapsSettings]', 'GameDefaultMap=/Engine/Maps/Entry',
        'EditorStartupMap=/Engine/Maps/Entry') | Set-Content -LiteralPath "$base/Config/DefaultEngine.ini" -Encoding utf8
    if ($native) {
        $descriptor.Modules = @(@{Name=$name;Type='Runtime';LoadingPhase='Default'})
        $module = "$base/Source/$name"
        New-Item -ItemType Directory -Path $module | Out-Null
        foreach ($kind in 'Game','Editor') {
            $targetName = if ($kind -eq 'Game') { $name } else { $name + 'Editor' }
            @"
using UnrealBuildTool;
public class $($targetName)Target : TargetRules
{
    public $($targetName)Target(TargetInfo Target) : base(Target)
    {
        Type = TargetType.$kind;
        DefaultBuildSettings = BuildSettingsVersion.V5;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_6;
        ExtraModuleNames.Add("$name");
    }
}
"@ | Set-Content -LiteralPath "$base/Source/$targetName.Target.cs" -Encoding utf8
        }
        @'
using UnrealBuildTool;
public class EffectsNative : ModuleRules
{
    public EffectsNative(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedSQLRules" });
    }
}
'@ | Set-Content -LiteralPath "$module/$name.Build.cs" -Encoding utf8
        @'
#include "CoreMinimal.h"
#include "ESGBlueprint.h"
#include "Modules/ModuleManager.h"
IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, EffectsNative, "EffectsNative");
'@ | Set-Content -LiteralPath "$module/$name.cpp" -Encoding utf8
    }
    $descriptor | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $project -Encoding utf8
    if ($native) {
        & $build EffectsNativeEditor Win64 Development "-Project=$project" -WaitMutex -DisableAdaptiveUnity
        if ($LASTEXITCODE) { throw 'Could not build the independent C++ project.' }
    }
    $sets = [ordered]@{rules=@('rules')}
    if (!$native) {
        # Only the JSON guide input accompanies the precompiled DLLs.
        $recipe = 'Plugins/UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/Tests/Beacon.json'
        New-Item -ItemType Directory -Path (Split-Path "$base/$recipe" -Parent) -Force | Out-Null
        Copy-Item -LiteralPath "$PreparedHost/$recipe" -Destination "$base/$recipe"
        $sets.workflow = @('dialogue','quests','loot','items')
    }
    if ($native) { $sets.effects = @('effects') } else { $sets.trade = @('items','loot') }
    foreach ($item in $sets.GetEnumerator()) {
        $case = $item.Key
        $out = "$base/Proof/$case"
        New-Item -ItemType Directory -Path $out | Out-Null
        $lines = @('[ExtendedSQLGameplay]') + @($item.Value | ForEach-Object { '+Features=' + $_ })
        $lines | Set-Content -LiteralPath "$base/Config/DefaultGame.ini" -Encoding utf8
        $expected = 'rules'
        $tests = @('Rules.InstalledModules')
        if ($case -eq 'workflow') {
            $expected = 'rules+dialogue+quests+loot+items'
            $tests += 'Rules.ExtensionWorkflow','Rules.Watch'
        } elseif ($case -eq 'rules') {
            $tests += 'Rules.ControllerIntent','Rules.UpgradeDocuments','Rules.IntentWindow'
        } elseif ($case -eq 'effects') {
            $expected = 'rules+attributes+effects'
            $tests += 'Attributes.MixedStepsSQL','Effects.NamedRolesSQL'
        } elseif ($case -eq 'trade') {
            $expected = 'rules+items+loot'
            $tests += 'Items.DurableCapacity','Loot.SpillCommit'
        }
        $full = @($tests | ForEach-Object { 'UnrealExtendedSQLGameplay.' + $_ })
        $selection = $full -join '+'
        $flags = @('-unattended','-nop4','-nosound','-nullrhi','-NoSplash','-NoSteam','-UDPMESSAGING_TRANSPORT_ENABLE=false',
            '-NoCompile',"-UserDir=$out","-abslog=$out/Engine.log","-ESGExpectedFeatures=$expected",
            "-ExecCmds=Automation RunTests $selection;Quit",'-TestExit=Automation Test Queue Empty',"-ReportExportPath=$out/Report")
        & $editor $project @flags
        if ($LASTEXITCODE) { throw "Could not run $name $case" }
        $r = Get-Content -LiteralPath "$out/Report/index.json" -Raw | ConvertFrom-Json
        $messages = @($r.tests | ForEach-Object { $_.entries } | ForEach-Object { $_.event.message })
        if ($r.succeeded -ne $full.Count -or $r.failed -or $r.succeededWithWarnings -or $r.notRun -or $r.inProcess -or
            (Compare-Object $full @($r.tests.fullTestPath)) -or "ESGInstalled $expected" -notin $messages -or
            ($messages -match '^(Skipped |.* requires )')) {
            throw "Unexpected features or test result for $name $case"
        }
        Write-Output "Passed $name $expected"
    }
}
