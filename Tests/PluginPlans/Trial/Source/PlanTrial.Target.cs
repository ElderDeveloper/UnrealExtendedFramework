// Copyright Moon Punch Games. All Rights Reserved.

using UnrealBuildTool;

public class PlanTrialTarget : TargetRules
{
	public PlanTrialTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("PlanTrial");
	}
}
