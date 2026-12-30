// Copyright Moon Punch Games. All Rights Reserved.
using System;
using System.IO;
using System.Linq;
using System.Xml.Linq;
using UnrealBuildTool;
using Platform = UnrealBuildTool.UnrealTargetPlatform;
using Kind = UnrealBuildTool.TargetType;

class Program
{
    static int Checks;
    static readonly string Root = Directory.GetCurrentDirectory();
    static readonly string[] Features = {"Events", "Login", "Sharing", "Ads"};
    static readonly string[] Frameworks = {"FBSDKCoreKit", "FBSDKCoreKit_Basics", "FBAEMKit", "FBSDKLoginKit", "FBSDKShareKit"};
    static void Expect(bool valid, string message)
    {
        if (!valid) throw new InvalidOperationException(message);
        ++Checks;
    }
    static void Reject(Action build)
    {
        try { build(); }
        catch (BuildException) { ++Checks; return; }
        throw new InvalidOperationException("Invalid profile accepted");
    }
    static void Set(string name,string value, string section=ExtendedMetaProfile.Section)
        => ConfigCache.Selected.Entries[(section,name)] = value;
    static ReadOnlyTargetRules Target(Platform platform, string config="", Kind type=Kind.Game)
    {
        ConfigCache.Selected = new();
        var t = new ReadOnlyTargetRules {Type=type, Platform=platform, CustomConfig=config,
            ProjectFile=new EpicGames.Core.FileReference { Directory=new DirectoryInfo(Root) }};
        if (platform==Platform.Android)
            (config=="MetaQuest" ? t.EnablePlugins : t.DisablePlugins).Add("OculusPlatform");
        if (config=="MetaQuest")
        {
            Set("MobileAppId","1234","OnlineSubsystemOculus");
            Set("DoAsyncInit","True","OnlineSubsystemOculus");
        }
        if (config=="MetaPhone")
        {
            Set("FacebookAppId","9876");
            Set("FacebookClientToken","synthetic-public");
        }
        ConfigCache.Expected = t;
        return t;
    }
    static void Empty(ModuleRules rules)
    {
        Expect(rules.AdditionalPropertiesForReceipt.Count==0 && rules.PublicAdditionalFrameworks.Count==0 &&
            !rules.PrivateDependencyModuleNames.Any(d=>d.StartsWith("OVR") || d=="Swift" || d=="Launch"),
            "An excluded adapter added native inputs");
    }
    static void CheckMobile(Platform platform, int mask)
    {
        var t = Target(platform,"MetaPhone");
        for (int i=0;i<4;i++) Set("b"+Features[i],((mask & (1<<i))!=0).ToString());
        if (mask==0) { Reject(()=>new ExtendedMetaMobile(t)); return; }
        bool facebook=(mask&7)!=0, login=(mask&2)!=0, share=(mask&4)!=0, ads=(mask&8)!=0;
        Expect(new ExtendedMeta(t).PrivateDefinitions.Contains("EMETA_PROFILE_MOBILE=1"),"Mobile profile");
        Empty(new ExtendedMetaQuest(t));
        var module = new ExtendedMetaMobile(t);
        var files=module.AdditionalPropertiesForReceipt;
        foreach (var receipt in files)
        {
            Expect(receipt.Kind==(platform==Platform.Android ? "AndroidPlugin" : "IOSPlugin"),"Wrong receipt system");
            var xml=XDocument.Load(receipt.Path).ToString();
            Expect(!xml.Contains("__APP_ID__") && !xml.Contains("__CLIENT_TOKEN__") && !xml.Contains("__DIALOGS__"), "Unresolved UPL placeholder");
            if (receipt.Path.EndsWith("MetaPhone_UPL.xml"))
                Expect(xml.Contains("9876") && xml.Contains("synthetic-public") &&
                    xml.Contains("result=\"first\" value=\""+(login||share?"true":"false")+"\""), "Wrong iOS substitutions");
            if (receipt.Path.EndsWith("MetaPhoto_UPL.xml"))
                Expect(xml.Contains("FacebookContentProvider9876"),"Photo provider authority");
        }
        Expect(module.PrivateDefinitions.Contains("EMETA_FACEBOOK=1")==facebook,"Facebook feature gating");
        if (platform==Platform.Android)
        {
            bool Has(string name)=>files.Any(r=>Path.GetFileName(r.Path)==name+"_UPL.xml");
            Expect(Has("Permissions") && Has("Mobile")==facebook && Has("TestAds")==ads &&
                Has("Login")==login && Has("Share")==share && Has("MetaPhoto")==share, "Wrong Android UPL set");
            Expect(module.PublicAdditionalFrameworks.Count==0, "Apple SDK on Android");
        }
        else
        {
            var expected=Frameworks.Where((n,i)=>facebook && (i<3 || (i==3 ? login : share)));
            Expect(module.PublicAdditionalFrameworks.Select(f=>f.Id).Order().SequenceEqual(expected.Order()), "Wrong iOS modules");
            Expect(files.Count==(facebook?1:0),"Wrong iOS receipt count");
        }
        t.Configuration=UnrealTargetConfiguration.Shipping;
        if (ads) Reject(()=>new ExtendedMetaMobile(t));
        else _ = new ExtendedMetaMobile(t);
    }
    static void Main()
    {
        string sdk=Environment.GetEnvironmentVariable("EMETA_RULES_IOS");
        if (String.IsNullOrEmpty(sdk))
        {
            sdk=Path.Combine(Root,"FixtureSDK");
            foreach (string name in Frameworks)
            {
                var dir=Directory.CreateDirectory(Path.Combine(sdk,name+".xcframework","ios-arm64",name+".framework"));
                File.WriteAllText(Path.Combine(dir.FullName,name),"fixture");
                File.WriteAllText(Path.Combine(dir.FullName,"PrivacyInfo.xcprivacy"),"fixture");
            }
        }
        Environment.SetEnvironmentVariable("EXTENDED_META_IOS_SDK",sdk);
        foreach (var platform in new[]{Platform.Android,Platform.IOS})
            for (int mask=0;mask<16;mask++) CheckMobile(platform,mask);
        var editor=Target(Platform.Win64,"MetaPhone",Kind.Editor);
        Set("bEvents","true");
        Expect(new ExtendedMeta(editor).PrivateDefinitions.Contains("EMETA_FEATURE_EVENTS=0"),"Event enabled in Editor");
        Empty(new ExtendedMetaMobile(editor)); Empty(new ExtendedMetaQuest(editor));
        Empty(new ExtendedMetaEditor(editor)); Empty(new ExtendedMetaTesting(editor)); Empty(new ExtendedMetaBlueprints(editor));
        Reject(()=>new ExtendedMetaServer(editor));
        var server=Target(Platform.Linux,"",Kind.Server);
        for(int mask=0;mask<4;mask++)
        {
            Set("bConversions",((mask&1)!=0).ToString()); Set("bVerifyPurchases",((mask&2)!=0).ToString());
            var rules=new ExtendedMetaServer(server);
            Empty(rules);
            Expect(rules.PrivateDefinitions.Contains("EMETA_SERVER_CONVERSIONS="+(mask&1)) &&
                rules.PrivateDefinitions.Contains("EMETA_SERVER_VERIFYPURCHASES="+(mask>>1)), "Wrong server flags");
        }
        Reject(()=>new ExtendedMeta(Target(Platform.Linux,"MetaPhone",Kind.Server)));
        var off=Target(Platform.Android);
        Empty(new ExtendedMetaMobile(off)); Empty(new ExtendedMetaQuest(off));
        off.DisablePlugins.Clear(); Reject(()=>new ExtendedMeta(off));
        Reject(()=>new ExtendedMeta(Target(Platform.IOS,"MetaQuest")));
        Reject(()=>new ExtendedMeta(Target(Platform.Linux,"MetaPhone")));
        Reject(()=>new ExtendedMeta(Target(Platform.Android,"MetaTypo")));
        CheckMobile(Platform.Android,7);
        foreach (bool xr in new[]{false,true})
        {
            var q=Target(Platform.Android,"MetaQuest",Kind.Client);
            Set("bXR",xr.ToString());
            Empty(new ExtendedMetaMobile(q));
            var quest=new ExtendedMetaQuest(q);
            Expect(quest.PrivateDependencyModuleNames.Contains("OVRPlatform") &&
                quest.PrivateDependencyModuleNames.Contains("OVRPlatformSDK") &&
                quest.PrivateDependencyModuleNames.Contains("HeadMountedDisplay")==xr, "Quest module selection");
            Set("FacebookClientToken","leaked"); Reject(()=>new ExtendedMeta(q));
            Set("FacebookClientToken",""); Set("bEvents","true"); Reject(()=>new ExtendedMeta(q));
            Set("bEvents","false"); Set("DoAsyncInit","false","OnlineSubsystemOculus"); Reject(()=>new ExtendedMeta(q));
            Set("DoAsyncInit","true","OnlineSubsystemOculus");
            foreach (var id in new[]{"0","0123","18446744073709551616","bad"})
            { Set("MobileAppId",id,"OnlineSubsystemOculus"); Reject(()=>new ExtendedMeta(q)); }
            Set("MobileAppId","1234","OnlineSubsystemOculus");
            q.EnablePlugins.Clear(); Reject(()=>new ExtendedMeta(q));
        }
        CheckMobile(Platform.Android,7);
        var phone=Target(Platform.Android,"MetaPhone");
        Set("bLogin","true");
        Set("MobileAppId","1234","OnlineSubsystemOculus"); Reject(()=>new ExtendedMeta(phone));
        Set("MobileAppId","","OnlineSubsystemOculus");
        phone.EnablePlugins.Add("OculusPlatform"); Reject(()=>new ExtendedMeta(phone)); phone.EnablePlugins.Clear();
        phone.EnablePlugins.Add("OnlineSubsystemFacebook"); Reject(()=>new ExtendedMeta(phone)); phone.EnablePlugins.Clear();
        foreach (var id in new[]{"0","0012","-1","12&34"}) { Set("FacebookAppId",id); Reject(()=>new ExtendedMetaMobile(phone)); }
        var ios=Target(Platform.IOS,"MetaPhone");
        Set("bEvents","true");
        Environment.SetEnvironmentVariable("EXTENDED_META_IOS_SDK",Path.Combine(Root,"Absent"));
        Reject(()=>new ExtendedMetaMobile(ios));
        Console.WriteLine($"All 7 module rule constructors compiled, {Checks} checks passed with fixture UBT inputs.");
    }
}
