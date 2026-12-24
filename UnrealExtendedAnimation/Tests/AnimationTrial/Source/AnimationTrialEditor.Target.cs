// Copyright Moon Punch Games. All Rights Reserved.

using UnrealBuildTool;
public class AnimationTrialEditorTarget : TargetRules
{
	public AnimationTrialEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_6;
		ExtraModuleNames.Add("AnimationTrial");
		ExtraModuleNames.Add("TrialAuthor");
	}
}
