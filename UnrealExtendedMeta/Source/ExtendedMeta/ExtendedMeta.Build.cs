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
        return ConfigCache.ReadHierarchy(ConfigHierarchyType.Engine, Target.ProjectFile!.Directory, Target.Platform, Target.CustomConfig);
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
        string Variant = Target.CustomConfig ?? "";
        if (Target.Type == TargetType.Server)
        {
            if (Variant == "MetaPhone" || Variant == "MetaQuest")
                throw new BuildException("Do not apply a Meta client overlay to a dedicated server.");
            return "Server";
        }
        if (Target.Type != TargetType.Game && Target.Type != TargetType.Client) return "Off";
        bool Android = Target.Platform == UnrealTargetPlatform.Android;
        bool IOS = Target.Platform == UnrealTargetPlatform.IOS;
        if (Variant == "MetaQuest" && !Android)
            throw new BuildException("The immersive MetaQuest profile requires standalone Android.");
        if (Variant == "MetaPhone" && !Android && !IOS)
            throw new BuildException("MetaPhone requires an Android or iOS target.");
        if (!Android && !IOS) return "Off";
        bool Explicit(string Name) => Target.EnablePlugins?.Contains(Name, StringComparer.OrdinalIgnoreCase) ?? false;
        bool Blocked(string Name) => Target.DisablePlugins?.Contains(Name, StringComparer.OrdinalIgnoreCase) ?? false;
        if (Android && Variant != "MetaQuest" && (!Blocked("OculusPlatform") || Explicit("OculusPlatform")))
            throw new BuildException("Extended Meta: add DisablePlugins.Add(\"OculusPlatform\") to non-Quest Android target rules so vendor UPL cannot leak into the phone package.");
        if ((Variant == "MetaQuest" || Variant == "MetaPhone") &&
            (Explicit("OnlineSubsystemFacebook") || Explicit("FacebookSDK")))
            throw new BuildException("Remove competing Facebook SDK owners from this target.");
        if (Variant == "MetaQuest")
        {
            if (!Explicit("OculusPlatform") || Blocked("OculusPlatform") || Explicit("OnlineSubsystemOculus"))
                throw new BuildException("MetaQuest needs an Android target with OculusPlatform explicitly enabled.");
            if (Target.ProjectFile == null) throw new BuildException("MetaQuest needs a project.");
            string App;
            bool Async;
            var Hierarchy = Config(Target);
            if (!Hierarchy.GetString("OnlineSubsystemOculus", "MobileAppId", out App)
                || !ulong.TryParse(App, out ulong Id) || Id == 0 || App != Id.ToString(System.Globalization.CultureInfo.InvariantCulture) ||
                !Hierarchy.GetBool("OnlineSubsystemOculus", "DoAsyncInit", out Async) || !Async)
                throw new BuildException("Set a valid MobileAppId and DoAsyncInit=True under [OnlineSubsystemOculus] for MetaQuest.");
            if (Enabled(Target,"Events") || Enabled(Target,"Login") || Enabled(Target,"Sharing") || Enabled(Target,"Ads")
                || Value(Target,"FacebookAppId").Length != 0 || Value(Target,"FacebookClientToken").Length != 0)
                throw new BuildException("Move Facebook identifiers and phone features to the MetaPhone custom config.");
            return "Quest";
        }
        if (Variant == "MetaPhone")
        {
            if (Target.ProjectFile == null) throw new BuildException("MetaPhone needs a project.");
            if (Config(Target).GetString("OnlineSubsystemOculus", "MobileAppId", out string QuestId)
                && !string.IsNullOrWhiteSpace(QuestId))
                throw new BuildException("Move the Horizon MobileAppId into the MetaQuest overlay.");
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
        foreach (var Key in new[] {"Events","Login","Sharing","Ads","XR"})
        {
            bool EnabledHere = (Key == "XR" ? Profile == "Quest" : Profile == "Mobile") && ExtendedMetaProfile.Enabled(Target, Key);
            PrivateDefinitions.Add("EMETA_FEATURE_" + Key.ToUpperInvariant() + "=" + (EnabledHere ? "1" : "0"));
        }
        if (Target.ProjectFile != null)
        {
            string Root = Path.Combine(Target.ProjectFile.Directory.FullName,"Config");
            if (Directory.Exists(Root))
                foreach (string PathName in Directory.EnumerateFiles(Root, "*Engine.ini", SearchOption.AllDirectories))
                    ExternalDependencies.Add(PathName);
        }
    }
}
