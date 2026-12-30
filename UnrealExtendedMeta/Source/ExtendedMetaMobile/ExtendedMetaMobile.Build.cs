// Copyright Moon Punch Games. All Rights Reserved.
using System.IO;
using UnrealBuildTool;

public class ExtendedMetaMobile : ModuleRules
{
    public ExtendedMetaMobile(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.Add("Core");
        PrivateDependencyModuleNames.AddRange(new[] { "CoreUObject", "Engine", "ExtendedMeta", "ExtendedFoundation" });

        bool Mobile = ExtendedMetaProfile.Resolve(Target) == "Mobile";
        bool Events = Mobile && ExtendedMetaProfile.Enabled(Target, "Events");
        bool Login = Mobile && ExtendedMetaProfile.Enabled(Target, "Login");
        bool Share = Mobile && ExtendedMetaProfile.Enabled(Target, "Sharing");
        bool Ads = Mobile && ExtendedMetaProfile.Enabled(Target, "Ads");
        bool Facebook = Events || Login || Share;
        PrivateDefinitions.Add("EMETA_MOBILE=" + (Mobile ? "1" : "0"));
        PrivateDefinitions.Add("EMETA_FACEBOOK=" + (Facebook ? "1" : "0"));
        PrivateDefinitions.Add("EMETA_EVENTS=" + (Events ? "1" : "0"));
        PrivateDefinitions.Add("EMETA_LOGIN=" + (Login ? "1" : "0"));
        PrivateDefinitions.Add("EMETA_SHARE=" + (Share ? "1" : "0"));
        PrivateDefinitions.Add("EMETA_ADS=" + (Ads ? "1" : "0"));
        if (Ads && Target.Configuration == UnrealTargetConfiguration.Shipping)
            throw new BuildException("bAds is a test inventory switch. Disable it for Shipping.");
        if (Target.Platform == UnrealTargetPlatform.Android && (Ads || Facebook))
        {
            PrivateDependencyModuleNames.AddRange(new[] { "Launch", "ApplicationCore" });
            string PathAndroid = Path.Combine(ModuleDirectory, "Private", "Android");
            AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(PathAndroid, "Permissions_UPL.xml"));
            if (Ads) AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(PathAndroid, "TestAds_UPL.xml"));
        }
        if (!Facebook) return;

        string AppId = ExtendedMetaProfile.Value(Target, "FacebookAppId");
        string ClientToken = ExtendedMetaProfile.Value(Target, "FacebookClientToken");
        if (string.IsNullOrEmpty(AppId) || !System.Text.RegularExpressions.Regex.IsMatch(AppId, @"\A[1-9][0-9]{0,23}\z") ||
            string.IsNullOrEmpty(ClientToken) || !System.Text.RegularExpressions.Regex.IsMatch(ClientToken, @"\A[a-zA-Z0-9_-]{1,128}\z"))
        {
            throw new BuildException("Mobile requires a numeric FacebookAppId and a valid FacebookClientToken (never the app secret).");
        }
        // Public mobile configuration. Neither string is a server credential.
        PrivateDefinitions.Add("EMETA_FB_APP_ID=\"" + AppId + "\"");
        PrivateDefinitions.Add("EMETA_FB_CLIENT_TOKEN=\"" + ClientToken + "\"");

        if (Target.Platform == UnrealTargetPlatform.Android)
        {
            PrivateDependencyModuleNames.Add("Json");
            string Android = Path.Combine(ModuleDirectory, "Private", "Android");
            AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(Android, "Mobile_UPL.xml"));
            if (Login) AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(Android, "Login_UPL.xml"));
            if (Share)
            {
                AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(Android, "Share_UPL.xml"));
                string Template = Path.Combine(Android, "Photo_UPL.xml");
                ExternalDependencies.Add(Template);
                string Generated = Path.Combine(Target.ProjectFile!.Directory.FullName, "Intermediate", "ExtendedMeta",
                    Target.Name, Target.Platform.ToString(), Target.Configuration.ToString(), Target.CustomConfig!);
                Directory.CreateDirectory(Generated);
                string Receipt = Path.Combine(Generated, "MetaPhoto_UPL.xml");
                string Xml = File.ReadAllText(Template).Replace("__APP_ID__", AppId);
                if (!File.Exists(Receipt) || File.ReadAllText(Receipt) != Xml) File.WriteAllText(Receipt, Xml);
                AdditionalPropertiesForReceipt.Add("AndroidPlugin", Receipt);
            }
        }
        else if (Target.Platform == UnrealTargetPlatform.IOS)
        {
            bEnableObjCAutomaticReferenceCounting = true;
            PrivateDependencyModuleNames.AddRange(new[] { "ApplicationCore", "Launch", "Swift" });
            string Root = System.Environment.GetEnvironmentVariable("EXTENDED_META_IOS_SDK") ?? "";
            if (!Path.IsPathRooted(Root))
                throw new BuildException("Run Resources/Mobile/install_ios.py and set EXTENDED_META_IOS_SDK to its absolute output directory.");
            void Link(string Name)
            {
                string DirectoryName = Path.Combine(Root, Name + ".xcframework");
                string Device = Path.Combine(DirectoryName, "ios-arm64", Name + ".framework");
                string Privacy = Path.Combine(Device, "PrivacyInfo.xcprivacy");
                if (!File.Exists(Path.Combine(Device, Name)))
                    throw new BuildException("Missing " + Name + " device framework in EXTENDED_META_IOS_SDK.");
                if (!File.Exists(Privacy))
                    throw new BuildException("Missing " + Name + " PrivacyInfo.xcprivacy in EXTENDED_META_IOS_SDK.");
                ExternalDependencies.Add(Privacy);
                PublicAdditionalFrameworks.Add(new Framework(Name, DirectoryName, Framework.FrameworkMode.LinkAndCopy));
            }
            Link("FBSDKCoreKit_Basics");
            Link("FBAEMKit");
            Link("FBSDKCoreKit");
            if (Login) Link("FBSDKLoginKit");
            if (Share)
            {
                Link("FBSDKShareKit");
                PublicFrameworks.Add("ImageIO");
            }
            PublicFrameworks.AddRange(new[] { "UIKit", "Accelerate", "Security", "AppTrackingTransparency" });
            PublicSystemLibraries.Add("z");
            // UPL copies XML element text literally. Resolve the template from the same target settings as C++.
            string Template = Path.Combine(ModuleDirectory, "Private", "IOS", "Mobile_UPL.xml");
            ExternalDependencies.Add(Template);
            string Generated = Path.Combine(Target.ProjectFile!.Directory.FullName, "Intermediate", "ExtendedMeta",
                    Target.Name, Target.Platform.ToString(), Target.Configuration.ToString(), Target.CustomConfig!);
            Directory.CreateDirectory(Generated);
            string Receipt = Path.Combine(Generated, "MetaPhone_UPL.xml");
            string Xml = File.ReadAllText(Template).Replace("__APP_ID__", AppId).Replace("__CLIENT_TOKEN__", ClientToken)
                .Replace("__DIALOGS__", (Login || Share) ? "true" : "false");
            if (!File.Exists(Receipt) || File.ReadAllText(Receipt) != Xml) File.WriteAllText(Receipt, Xml);
            AdditionalPropertiesForReceipt.Add("IOSPlugin", Receipt);
        }
        else throw new BuildException("The Mobile profile requires Android or iOS.");
    }
}
