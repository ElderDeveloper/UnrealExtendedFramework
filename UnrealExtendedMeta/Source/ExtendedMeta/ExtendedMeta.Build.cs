// Copyright Moon Punch Games. All Rights Reserved.
using System;
using System.IO;
using System.Linq;
using EpicGames.Core;
using UnrealBuildTool;

// All modules compile in the same rules assembly. Never choose a headset by OS alone.
public static class ExtendedMetaProfile
{
    public const string Section = "/Script/ExtendedMeta.EMetaSettings";

    private static ConfigHierarchy Config(ReadOnlyTargetRules Target)
    {
        return ConfigCache.ReadHierarchy(ConfigHierarchyType.Engine, Target.ProjectFile.Directory, Target.Platform, Target.CustomConfig);
    }

    public static string Value(ReadOnlyTargetRules Target, string Key)
    {
        if (Target.ProjectFile == null) return "";
        string Text;
        return Config(Target).GetString(Section, Key, out Text) ? (Text ?? "").Trim() : "";
    }

    public static bool Enabled(ReadOnlyTargetRules Target, string Key)
    {
        bool Flag;
        return Target.ProjectFile != null && Config(Target).GetBool(Section, "b" + Key, out Flag) && Flag;
    }

    public static string Resolve(ReadOnlyTargetRules Target)
    {
        if (Target.Type == TargetType.Server) return "Server";
        if (Target.Type != TargetType.Game && Target.Type != TargetType.Client) return "Off";
        string Variant = Target.CustomConfig ?? "";
        bool Android = Target.Platform == UnrealTargetPlatform.Android;
        bool IOS = Target.Platform == UnrealTargetPlatform.IOS;
        if (!Android && !IOS) return "Off";
        if (Android && Variant != "MetaQuest" && !(Target.DisablePlugins?.Contains("OculusPlatform") ?? false))
            throw new BuildException("Extended Meta: add DisablePlugins.Add(\"OculusPlatform\") to non-Quest Android target rules so vendor UPL cannot leak into the phone package.");
        if (Variant == "MetaQuest")
        {
            if (!Android || !(Target.EnablePlugins?.Contains("OculusPlatform") ?? false)
                || (Target.DisablePlugins?.Contains("OculusPlatform") ?? false))
                throw new BuildException("MetaQuest needs an Android target with OculusPlatform explicitly enabled.");
            if (Target.ProjectFile == null) throw new BuildException("MetaQuest needs a project.");
            string App;
            bool Async;
            var Hierarchy = Config(Target);
            if (!Hierarchy.GetString("OnlineSubsystemOculus", "MobileAppId", out App)
                || !ulong.TryParse(App, out ulong Id) || Id == 0 || App != Id.ToString(System.Globalization.CultureInfo.InvariantCulture) ||
                !Hierarchy.GetBool("OnlineSubsystemOculus", "DoAsyncInit", out Async) || !Async)
                throw new BuildException("Set a valid MobileAppId and DoAsyncInit=True under [OnlineSubsystemOculus] for MetaQuest.");
            if (Enabled(Target,"Events") || Enabled(Target,"Login") || Enabled(Target,"Sharing") || Enabled(Target,"Ads"))
                throw new BuildException("Move phone features to the MetaPhone custom config. They cannot be enabled on Quest.");
            return "Quest";
        }
        if (Variant == "MetaPhone")
        {
            if (Enabled(Target,"XR")) throw new BuildException("bXR belongs only in the Quest target.");
            if (!Enabled(Target,"Events") && !Enabled(Target,"Login") && !Enabled(Target,"Sharing") && !Enabled(Target,"Ads"))
                throw new BuildException("MetaPhone requires at least one mobile service in the project Engine config.");
            return "Mobile";
        }
        if (Variant.StartsWith("Meta",StringComparison.OrdinalIgnoreCase))
            throw new BuildException("Unknown Meta custom configuration. Use MetaPhone or MetaQuest.");
        return "Off";
    }
}

public class ExtendedMeta : ModuleRules
{
    public ExtendedMeta(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "GameplayTags", "DeveloperSettings", "ExtendedFoundation" });
        string Profile = ExtendedMetaProfile.Resolve(Target);
        PrivateDefinitions.Add("EMETA_PROFILE_" + Profile.ToUpperInvariant() + "=1");
        foreach (var Key in new[] {"Events","Login","Sharing","Ads","XR","Conversions","VerifyPurchases"})
            PrivateDefinitions.Add("EMETA_FEATURE_" + Key.ToUpperInvariant() + "=" + (ExtendedMetaProfile.Enabled(Target,Key) ? "1" : "0"));
        if (Target.ProjectFile != null)
        {
            string Root = Path.Combine(Target.ProjectFile.Directory.FullName,"Config");
            if (Directory.Exists(Root))
                foreach (string PathName in Directory.EnumerateFiles(Root, "*Engine.ini", SearchOption.AllDirectories))
                    ExternalDependencies.Add(PathName);
        }
    }
}
