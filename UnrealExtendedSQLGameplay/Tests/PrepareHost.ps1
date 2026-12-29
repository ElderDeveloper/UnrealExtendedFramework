# Copyright Kemal Erdem YILMAZ. All Rights Reserved.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Destination,
    [string[]]$Features = @('items', 'attributes', 'effects', 'dialogue', 'quests', 'loot', 'progression', 'dynamic_actions', 'director', 'interactions', 'scenarios', 'simulation'),
    [switch]$InteractionProvider
)
$ErrorActionPreference = 'Stop'
$Destination = [IO.Path]::GetFullPath($Destination)
$root = Split-Path $PSScriptRoot -Parent
if ($InteractionProvider -and 'interactions' -notin $Features) {
    throw 'The interaction provider probe requires the interactions feature.'
}
foreach ($feature in $Features) {
    if ($feature -cnotmatch '^[a-z][a-z0-9_]*$' -or
        !(Test-Path -LiteralPath "$root/Features/$feature.json" -PathType Leaf) -or
        !(Get-Content -LiteralPath "$root/Features/$feature.json" -Raw | ConvertFrom-Json).runtime) {
        throw "Invalid runtime feature $feature"
    }
}
# Reuse the probe's marker guard and incremental copy. Removing a provider in the
# plugin must also remove it from the disposable host on the next preparation.
. "$root/../UnrealExtendedSQL/Tests/PrepareHost.ps1" -Destination $Destination
$project = Join-Path $Destination 'ESQLProbe.uproject'
$descriptor = Get-Content -LiteralPath $project -Raw | ConvertFrom-Json
$descriptor.Plugins += @{Name='UnrealExtendedSQLGameplay'; Enabled=$true}
# Compile the real provider, its native tests and montage dependencies unmodified.
# The base preparation resets Source on every run. The independent host needs
# neither the framework's optional VoiceChat SDK nor any unrelated game systems.
if ($InteractionProvider) {
    $module = 'UnrealExtendedGameplay'
    $source = Join-Path (Split-Path $root -Parent) "$module/Source/$module"
    $dest = Join-Path $Destination "Source/$module"
    New-Item -ItemType Directory -Path "$dest/Animation" -Force | Out-Null
    Copy-Part "$source/InteractionSystem" $dest
    foreach ($part in @('EGAnimationTags.cpp','EGAnimationTags.h','Montage')) {
        Copy-Part "$source/Animation/$part" "$dest/Animation"
    }
    $moduleRules = @'
using UnrealBuildTool;
public class UnrealExtendedGameplay : ModuleRules
{
    public UnrealExtendedGameplay(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "EnhancedInput", "InputCore",
            "GameplayTags", "GameplayTasks", "ExtendedFoundation", "NetCore", "PhysicsCore" });
    }
}
'@
    $moduleRules | Set-Content -LiteralPath "$dest/$module.Build.cs" -Encoding utf8
    @('#include "Modules/ModuleManager.h"', 'IMPLEMENT_MODULE(FDefaultModuleImpl, UnrealExtendedGameplay)') |
        Set-Content -LiteralPath "$dest/ESGProviderModule.cpp" -Encoding utf8
    $descriptor.Modules += @{Name=$module; Type='Runtime'; LoadingPhase='Default'}
    $descriptor.Plugins += @{Name='EnhancedInput'; Enabled=$true}
}
$descriptor | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath $project -Encoding utf8
$target = Join-Path $Destination 'Plugins/UnrealExtendedSQLGameplay'
New-Item -ItemType Directory -Path $target -Force | Out-Null
Copy-Part "$root/UnrealExtendedSQLGameplay.uplugin" $target
Copy-Part "$root/Source" $target
# The cases that UnrealExtendedSQLGameplay.Played runs, and rows of former releases for the tests that open them.
foreach ($data in @('Scenarios','Records')) {
    if (-not (Test-Path -LiteralPath "$root/Tests/$data")) { continue }
    New-Item -ItemType Directory -Path "$target/Tests" -Force | Out-Null
    Copy-Part "$root/Tests/$data" "$target/Tests"
}
# The editor window reads its styles, fonts and the example from the plugin.
Copy-Part "$root/Resources" $target
Copy-Part "$root/Samples" $target
python -B "$root/Tools/gameplay.py" stage (Join-Path $Destination 'Content') @Features --id survey
if ($LASTEXITCODE -ne 0) { throw 'Could not stage the gameplay survey profile.' }
# With every feature the example of the Gameplay editor can be played as well. It goes along in the catalog of its own bundle.
$whole = $Features.Count -eq 12
if ($whole) {
    python -B "$root/Tools/gameplay.py" stage (Join-Path $Destination 'Content') @Features --id harbour --content "$root/Samples/Saltmere/Saltmere.db"
    if ($LASTEXITCODE -ne 0) { throw 'Could not stage the example of the Gameplay editor.' }
}
$config = Join-Path $Destination 'Config/DefaultGame.ini'
Add-Content -LiteralPath $config -Value "`n[ExtendedSQLGameplay]"
foreach ($feature in $Features) {
    Add-Content -LiteralPath $config -Value "+Features=$feature"
}

# The base preparation restores pristine ESQLProbe sources on every run. Patch only that
# acceptance copy and stop if its build or startup shape changed.
$probe = Join-Path $Destination 'Source/ESQLProbe'
$build = Join-Path $probe 'ESQLProbe.Build.cs'
$main = Join-Path $probe 'ESQLProbe.cpp'
$rules = Get-Content -LiteralPath $build -Raw
$source = Get-Content -LiteralPath $main -Raw
$anchor = 'int32 TransferStop = -1;'
if (!$rules.Contains('"ExtendedSQLNet"') -or !$source.Contains($anchor)) { throw 'Update the ESGCheck integration for this SQL probe.' }
$hook = @'
if (FParse::Param(FCommandLine::Get(), TEXT("ESGCheck")))
		{
			FModuleManager::LoadModuleChecked<IModuleInterface>(TEXT("ExtendedSQLRules"));
			FCoreDelegates::OnFEngineLoopInitComplete.AddStatic(&ESQLProbe::RunGameplayCheck);
			return;
		}
		int32 TransferStop = -1;
'@
$source = "namespace ESQLProbe { void RunGameplayCheck(); }`n" + $source.Replace($anchor, $hook)
$baseBundle = 'RuntimeDependencies.Add("$(ProjectDir)/Content/Expedition/...", StagedFileType.UFS);'
$surveyBundle = 'RuntimeDependencies.Add("$(ProjectDir)/Content/ExtendedSQLGenerated/survey/...", StagedFileType.UFS);'
if (!$rules.Contains($baseBundle)) { throw 'Update the gameplay staging rules for this SQL probe.' }
$rules = $rules.Replace($baseBundle, $baseBundle + "`n`t`t" + $surveyBundle)
if ($whole) { $rules = $rules.Replace($surveyBundle, $surveyBundle + "`n`t`t" + $surveyBundle.Replace('survey', 'harbour')) }
$attributes = ('attributes' -in $Features -or 'effects' -in $Features)
$effects = 'effects' -in $Features
$scenarios = 'scenarios' -in $Features
$actions = 'dynamic_actions' -in $Features
$narrative = 'dialogue' -in $Features -and 'quests' -in $Features
$runtime = '"ExtendedSQLNet", "ExtendedSQLRules"'
if ($attributes) { $runtime += ', "ExtendedSQLAttributes", "ExtendedFoundation"' }
if ($effects) { $runtime += ', "ExtendedSQLEffects"' }
if ($scenarios) { $runtime += ', "ExtendedSQLScenarios"' }
if ($narrative) { $runtime += ', "ExtendedSQLDialogue"' }
if ($actions) { $runtime += ', "ExtendedSQLDynamicActions"' }
if ($InteractionProvider) {
    $runtime += ', "ExtendedSQLInteractions", "UnrealExtendedGameplay", "GameplayTags", "GameplayTasks", "EnhancedInput"'
    Copy-Changed (Join-Path $PSScriptRoot 'ESGGameplayProviderTests.cpp') (Join-Path $probe 'Private/ESGGameplayProviderTests.cpp')
}
$rules = $rules.Replace('"ExtendedSQLNet"', $runtime)
$rules = $rules.Replace($surveyBundle, $surveyBundle + "`n`t`tif (Target.Type == TargetType.Editor) PrivateDependencyModuleNames.Add(`"SQLiteCore`");")
Copy-Changed (Join-Path $PSScriptRoot 'ESGItemArchiveTests.cpp') (Join-Path $probe 'Private/ESGItemArchiveTests.cpp')
$rules = $rules.Replace($surveyBundle, $surveyBundle + "`n`t`tPrivateDefinitions.Add(`"ESG_PROBE_NARRATIVE=$([int]$narrative)`");")
$rules = $rules.Replace($surveyBundle, $surveyBundle + "`n`t`tPrivateDefinitions.Add(`"ESG_PROBE_SCENARIOS=$([int]$scenarios)`");")
$rules = $rules.Replace($surveyBundle, $surveyBundle + "`n`t`tPrivateDefinitions.Add(`"ESG_PROBE_ACTIONS=$([int]$actions)`");")
$rules = $rules.Replace($surveyBundle, $surveyBundle + "`n`t`tPrivateDefinitions.Add(`"ESG_PROBE_ATTRIBUTES=$([int]$attributes)`");")
$rules = $rules.Replace($surveyBundle, $surveyBundle + "`n`t`tPrivateDefinitions.Add(`"ESG_PROBE_EFFECTS=$([int]$effects)`");")
$rules | Set-Content -LiteralPath $build -Encoding utf8
$source | Set-Content -LiteralPath $main -Encoding utf8
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'ESGCheck.cpp') -Destination (Join-Path $probe 'Private/ESGCheck.cpp') -Force
Copy-Item -LiteralPath (Join-Path $root 'Source/ExtendedSQLRules/Private/ESGExpeditionSurvey.h') -Destination (Join-Path $probe 'Private') -Force
foreach ($file in @('ESGNetProbe.h', 'ESGNetProbe.cpp', 'ESGChestProbe.inl', 'ESGInventoryProbe.inl', 'ESGNarrativeProbe.inl', 'ESGWorldProbe.inl', 'ESGWorldTransfer.inl', 'ESGLaneProbe.inl', 'ESGViewProbe.inl', 'ESGExpeditionProbe.inl', 'ESGBudgetProbe.inl', 'ESGAttributeProbe.inl', 'ESGEffectProbe.inl', 'ESGActionProbe.inl', 'ESGScenarioProbe.inl')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination (Join-Path $probe 'Private') -Force
}
$expected = ($Features | Where-Object { $_ -ne 'rules' } | ForEach-Object { 'TEXT("' + $_ + '"),' }) -join "`n"
Set-Content -LiteralPath (Join-Path $probe 'Private/ESGExpected.inl') -Value $expected -Encoding utf8
