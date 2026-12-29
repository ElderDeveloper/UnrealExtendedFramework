// Copyright Moon Punch Games. All Rights Reserved.

using UnrealBuildTool;

public class PlanTrialEditorTarget : TargetRules
{
	public PlanTrialEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("PlanTrial");
		ExtraModuleNames.Add("PlanTrialEditor");
	}
}
