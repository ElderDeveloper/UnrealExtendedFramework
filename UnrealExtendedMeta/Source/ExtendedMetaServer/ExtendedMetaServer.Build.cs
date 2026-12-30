// Copyright Moon Punch Games. All Rights Reserved.
using UnrealBuildTool;

public class ExtendedMetaServer : ModuleRules
{
    public ExtendedMetaServer(ReadOnlyTargetRules Target) : base(Target)
    {
        if (Target.Type != TargetType.Server || ExtendedMetaProfile.Resolve(Target) != "Server")
            throw new BuildException("ExtendedMetaServer requires a dedicated Server target.");
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "ExtendedFoundation" });
        PrivateDependencyModuleNames.AddRange(new[] { "Engine", "Json", "HTTP" });
        foreach (var Key in new[] { "VerifyPurchases", "Conversions" })
            PrivateDefinitions.Add("EMETA_SERVER_" + Key.ToUpperInvariant() + "=" +
                (ExtendedMetaProfile.Enabled(Target, Key) ? "1" : "0"));
    }
}
