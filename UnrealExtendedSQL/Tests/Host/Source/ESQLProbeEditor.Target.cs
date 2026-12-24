// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ESQLProbeEditorTarget : TargetRules
{
	public ESQLProbeEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_6;
		ExtraModuleNames.Add("ESQLProbe");
		ExtraModuleNames.Add("ESQLProbeEditor");
		ExtraModuleNames.Add("ESQLExampleExtensions");
	}
}
