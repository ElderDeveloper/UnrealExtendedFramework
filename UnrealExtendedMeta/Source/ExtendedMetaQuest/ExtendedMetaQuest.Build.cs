// Copyright Moon Punch Games. All Rights Reserved.
using UnrealBuildTool;

public class ExtendedMetaQuest : ModuleRules
{
    public ExtendedMetaQuest(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedFoundation", "ExtendedMeta" });
        bool quest = ExtendedMetaProfile.Resolve(Target) == "Quest";
        bool xr = quest && ExtendedMetaProfile.Enabled(Target, "XR");
        PrivateDefinitions.Add("WITH_EMETA_QUEST=" + (quest ? "1" : "0"));
        PrivateDefinitions.Add("WITH_EMETA_QUEST_XR=" + (xr ? "1" : "0"));
        if (quest)
        {
            if (Target.Platform != UnrealTargetPlatform.Android)
                throw new BuildException("MetaQuest requires an Android Game target.");
            PrivateDependencyModuleNames.AddRange(new[] { "OVRPlatform", "OVRPlatformSDK", "Json" });
        }
        if (xr)
            PrivateDependencyModuleNames.AddRange(new[] { "HeadMountedDisplay", "Projects" });
    }
}
