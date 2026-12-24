// Copyright Moon Punch Games. All Rights Reserved.

using UnrealBuildTool;
public class AnimationTrialTarget : TargetRules
{
	public AnimationTrialTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_6;
		ExtraModuleNames.Add("AnimationTrial");
	}
}
