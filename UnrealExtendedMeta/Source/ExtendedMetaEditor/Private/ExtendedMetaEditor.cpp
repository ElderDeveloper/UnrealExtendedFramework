// Copyright Moon Punch Games. All Rights Reserved.
#include "CoreMinimal.h"
#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 9, "UnrealExtendedMeta");
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
#include "Assets/EFAssetAuditSources.h"
#include "EFEditorMenu.h"
#include "EMetaSettings.h"
#include "Framework/Commands/UIAction.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Interfaces/IPluginManager.h"
#include "Interfaces/IProjectManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Platform/EFPlatformSettings.h"
#include "PluginReferenceDescriptor.h"
#include "ProjectDescriptor.h"
#include "ToolMenu.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogExtendedMetaDoctor, Log, All);

namespace EMetaDoctor
{
    // Foundation expands saved registry metadata. Keep the catalog itself unloaded.
    static void AddCatalog(EFAssetAudit::FSources& Sources, const FSoftObjectPath& Path)
    {
        if (Path.IsNull()) return; // The platform catalog is optional.
        const FString Package = Path.GetLongPackageName();
        if (!Path.IsValid() || Path.IsSubobject() || Path.GetAssetPath().GetAssetName().IsNone() ||
            !FPackageName::IsValidObjectPath(Path.ToString()) || FPackageName::IsScriptPackage(Package) ||
            !FPackageName::IsValidLongPackageName(Package, true))
        {
            Sources.Gaps.AddUnique(TEXT("Check the catalog asset path in Extended Platform settings and mount its content before scanning."));
            return;
        }
        Sources.Add(FName(*Package), TEXT("Meta / Extended Platform catalog"));
    }

    static void GatherSources(EFAssetAudit::FSources& Sources)
    {
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 14)
        Sources.Active.Add(TEXT("Meta"));
#endif
        AddCatalog(Sources, UEFPlatformSettings::Get()->Catalog.ToSoftObjectPath());
        Sources.Notes.AddUnique(TEXT("Meta uses the active Extended Platform catalog. Include any additional Quest target catalogs with -Roots=."));
    }

    // Report locations only. Avoid echoing a secret in the console, cook log or dialog.
    static TArray<FString> CheckSecrets()
    {
        TArray<FString> Findings;
        TArray<FString> Files;
        IFileManager::Get().FindFilesRecursive(Files, *FPaths::ProjectConfigDir(), TEXT("*.ini"), true, false);
        for (const FString& File : Files)
        {
            TArray<FString> Lines;
            if (!FFileHelper::LoadFileToStringArray(Lines, *File)) continue;
            bool InMeta = false;
            for (const FString& Raw : Lines)
            {
                const FString Line = Raw.TrimStartAndEnd();
                if (Line.StartsWith(TEXT("[")))
                {
                    InMeta = Line.Contains(TEXT("ExtendedMeta")) || Line.Contains(TEXT("OnlineSubsystemOculus"));
                    continue;
                }
                if (Line.StartsWith(TEXT(";")) || Line.StartsWith(TEXT("#"))) continue;
                FString Key, Value;
                if (!Line.Split(TEXT("="), &Key, &Value) || Value.TrimStartAndEnd().IsEmpty()) continue;
                Key.TrimStartAndEndInline();
                const bool Global = Key.Equals(TEXT("FacebookAppSecret"), ESearchCase::IgnoreCase)
                    || Key.Equals(TEXT("MetaAppSecret"), ESearchCase::IgnoreCase)
                    || Key.Equals(TEXT("EMETA_COMMERCE_KEY"), ESearchCase::IgnoreCase)
                    || Key.Equals(TEXT("EMETA_DECISION_KEY"), ESearchCase::IgnoreCase)
                    || Key.Equals(TEXT("EMETA_EVENTS_KEY"), ESearchCase::IgnoreCase)
                    || Key.Equals(TEXT("EMETA_QUEST_SECRET"), ESearchCase::IgnoreCase)
                    || Key.Equals(TEXT("EMETA_GRAPH_TOKEN"), ESearchCase::IgnoreCase)
                    || Key.Equals(TEXT("OculusPassword"), ESearchCase::IgnoreCase);
                if (Global || (InMeta && (Key.Contains(TEXT("Secret")) || Key.Contains(TEXT("Password")) ||
                    Key.Contains(TEXT("AccessToken")) || Key.Contains(TEXT("PrivateKey")) || Key.Contains(TEXT("Bearer")))))
                {
                    Findings.AddUnique(FString::Printf(TEXT("%s contains a Meta server credential. Remove it, rotate the value and configure the trusted host."), *FPaths::GetCleanFilename(File)));
                }
            }
        }
        return Findings;
    }

    static bool ValidAppId(const FString& Id, bool Quest)
    {
        if (Id.IsEmpty() || Id.Len() > (Quest ? 20 : 24) || Id[0] == '0') return false;
        for (TCHAR Ch : Id) if (Ch < '0' || Ch > '9') return false;
        return !Quest || Id.Len() < 20 || Id.Compare(TEXT("18446744073709551615")) <= 0;
    }

    static bool ValidPackage(FString Name, bool Android)
    {
        Name.ReplaceInline(TEXT("[PROJECT]"), FApp::GetProjectName());
        if (Name.Len() > 255 || !Name.Contains(TEXT("."))) return false;
        bool First = true;
        for (TCHAR Ch : Name)
        {
            if (Ch == '.')
            {
                if (First) return false;
                First = true;
                continue;
            }
            const bool Letter = (Ch >= 'a' && Ch <= 'z') || (Ch >= 'A' && Ch <= 'Z');
            if (Android && First && !Letter) return false;
            if (!Letter && !(Ch >= '0' && Ch <= '9') && Ch != (Android ? '_' : '-')) return false;
            First = false;
        }
        return !First;
    }

    static void CheckPlugins(bool Quest, TArray<FString>& Messages)
    {
        const FProjectDescriptor* Project = IProjectManager::Get().GetCurrentProject();
        if (!Project) return;
        for (const FPluginReferenceDescriptor& Ref : Project->Plugins)
        {
            if (!Ref.bEnabled || (!Ref.IsEnabledForTarget(EBuildTargetType::Game) &&
                !Ref.IsEnabledForTarget(EBuildTargetType::Client))) continue;
            if (!Ref.IsEnabledForPlatform(TEXT("Android")) &&
                (Quest || !Ref.IsEnabledForPlatform(TEXT("IOS")))) continue;
            if (Ref.Name == TEXT("OnlineSubsystemFacebook") || Ref.Name == TEXT("FacebookSDK"))
                Messages.Add(TEXT("Review ") + Ref.Name + TEXT(" in .uproject. Exclude competing Facebook SDK owners from this target."));
            if (Quest && Ref.Name == TEXT("OnlineSubsystemOculus"))
                Messages.Add(TEXT("Check OnlineSubsystemOculus for a competing message pump. Leave OculusPlatform in charge of platform callbacks."));
            if (!Quest && Ref.Name == TEXT("OculusPlatform"))
                Messages.Add(TEXT("OculusPlatform is enabled in .uproject. Confirm the phone target disables it and excludes the Quest loader."));
        }
    }

    static void CheckAppleInputs(bool Login, bool Sharing, TArray<FString>& Messages)
    {
        const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedMeta"));
        FString Xml;
        if (!Plugin || !FFileHelper::LoadFileToString(Xml, *FPaths::Combine(Plugin->GetBaseDir(),
            TEXT("Source/ExtendedMetaMobile/Private/IOS/Mobile_UPL.xml"))) ||
            !Xml.Contains(TEXT("<iosPListUpdates>")) || !Xml.Contains(TEXT("__APP_ID__")) ||
            !Xml.Contains(TEXT("__CLIENT_TOKEN__")) || ((Login || Sharing) &&
            (!Xml.Contains(TEXT("__DIALOGS__")) || !Xml.Contains(TEXT("fb__APP_ID__")))))
            Messages.Add(TEXT("Restore the iOS Mobile_UPL.xml template from the matching plugin version before packaging."));

        const FString Root = FPlatformMisc::GetEnvironmentVariable(TEXT("EXTENDED_META_IOS_SDK"));
        if (Root.IsEmpty() || FPaths::IsRelative(Root))
        {
            Messages.Add(TEXT("For iOS, run Resources/Mobile/install_ios.py on the build Mac and set EXTENDED_META_IOS_SDK to its absolute output directory."));
            return;
        }
        TArray<FString> Names{TEXT("FBSDKCoreKit_Basics"), TEXT("FBAEMKit"), TEXT("FBSDKCoreKit")};
        if (Login) Names.Add(TEXT("FBSDKLoginKit"));
        if (Sharing) Names.Add(TEXT("FBSDKShareKit"));
        for (const FString& Name : Names)
        {
            const FString Package = FPaths::Combine(Root, Name + TEXT(".xcframework"));
            if (!FPaths::FileExists(FPaths::Combine(Package, TEXT("Info.plist"))) ||
                !FPaths::FileExists(FPaths::Combine(Package, TEXT("ios-arm64"), Name + TEXT(".framework"), Name)))
                Messages.Add(TEXT("Reinstall the iOS device framework ") + Name + TEXT(" in EXTENDED_META_IOS_SDK."));
        }
    }

    static void Inspect(const FString& Variant)
    {
        TArray<FString> Messages = CheckSecrets();
        const bool Quest = Variant == TEXT("MetaQuest");
        const FString Path = FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("Custom"), Variant, TEXT("DefaultEngine.ini"));
        FConfigFile Config;
        const FString Base = FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DefaultEngine.ini"));
        if (FPaths::FileExists(Base)) Config.Combine(Base, true);
        if (!FPaths::FileExists(Path) || !Config.Combine(Path, true))
            Messages.Add(FString::Printf(TEXT("Create or repair %s using Resources/Targets. Showing available project defaults."), *Path));
        CheckPlugins(Quest, Messages);
        auto Read = [&Config](const TCHAR* Section, const TCHAR* Key)
        {
            FString Out;
            Config.GetString(Section, Key, Out);
            return Out;
        };
        auto Flag = [&Config](const TCHAR* Section, const TCHAR* Key)
        {
            bool Value = false;
            Config.GetBool(Section, Key, Value);
            return Value;
        };
        const TCHAR* Meta = TEXT("/Script/ExtendedMeta.EMetaSettings");
        const TCHAR* Oculus = TEXT("OnlineSubsystemOculus");
        const TCHAR* Android = TEXT("/Script/AndroidRuntimeSettings.AndroidRuntimeSettings");
        const TCHAR* IOS = TEXT("/Script/IOSRuntimeSettings.IOSRuntimeSettings");
        const bool Login = Flag(Meta,TEXT("bLogin")), Sharing = Flag(Meta,TEXT("bSharing"));
        const bool Facebook = Flag(Meta,TEXT("bEvents")) || Login || Sharing;
        const int32 Api = FCString::Atoi(*Read(Android, TEXT("TargetSDKVersion")));
        if (Quest)
        {
            const FString Id = Read(Oculus, TEXT("MobileAppId"));
            if (!ValidAppId(Id, true) || !Flag(Oculus, TEXT("DoAsyncInit")))
                Messages.Add(TEXT("Set a nonzero 64-bit MobileAppId and DoAsyncInit=True under [OnlineSubsystemOculus]."));
            if (!IPluginManager::Get().FindPlugin(TEXT("OculusPlatform")).IsValid())
                Messages.Add(TEXT("Install a single compatible Meta XR Platform SDK for this engine."));
            if (Facebook || Flag(Meta,TEXT("bAds"))) Messages.Add(TEXT("Disable phone features for Quest."));
            if (UEFPlatformSettings::Get()->bQueueWritesWhileUnavailable)
                Messages.Add(TEXT("Extended Platform currently queues writes. An achievement or score queued before sign-in may reach another account or store. ")
                    TEXT("For strict routing, wait for Quest.Ready and send a direct Quest request with ExpectedUser. ")
                    TEXT("To drop unavailable writes across all stores, disable Queue Writes While Unavailable in Extended Platform settings."));
            const int32 Min = FCString::Atoi(*Read(Android, TEXT("MinSDKVersion")));
            if (Min < 29 || Min > 34) Messages.Add(TEXT("Review Quest MinSDKVersion. The sample uses 32."));
            if (Api != 34) Messages.Add(TEXT("Check the Horizon target API rule. The immersive profile expects 34."));
        }
        else
        {
            if (Api < 36) Messages.Add(TEXT("Set TargetSDKVersion to 36 or newer for a Play phone submission."));
            const FString Id = Read(Meta,TEXT("FacebookAppId"));
            if (!Facebook && !Flag(Meta,TEXT("bAds"))) Messages.Add(TEXT("Enable at least one service in MetaPhone or select the Off profile."));
            if (Facebook && (!ValidAppId(Id, false) || Read(Meta,TEXT("FacebookClientToken")).TrimStartAndEnd().IsEmpty()))
                Messages.Add(TEXT("Configure FacebookAppId and the public FacebookClientToken in MetaPhone."));
            if (Flag(Meta,TEXT("bXR"))) Messages.Add(TEXT("Move bXR to MetaQuest."));
            if (!ValidPackage(Read(IOS, TEXT("BundleIdentifier")), false))
                Messages.Add(TEXT("For iOS, confirm BundleIdentifier in iOS Runtime Settings and the signed app's bundle ID in the Facebook dashboard."));
            if (Facebook) CheckAppleInputs(Login, Sharing, Messages);
            if ((Login || Sharing) && ValidAppId(Id, false))
            {
                const FString Scheme = TEXT("fb") + Id;
                const FString Extra = Read(IOS, TEXT("AdditionalPlistData"));
                if (Flag(IOS, TEXT("bEnableFacebookSupport")) || Extra.Contains(TEXT("<string>") + Scheme + TEXT("</string>")))
                    Messages.Add(TEXT("Possible duplicate iOS callback. Remove redundant Facebook support or the manual plist entry for ") + Scheme + TEXT(" if MetaPhone owns it."));
                Messages.Add(TEXT("Check the signed iOS callback scheme ") + Scheme + TEXT(" and Android signing key hash against the Facebook dashboard."));
            }
        }
        const FString Package = Read(Android,TEXT("PackageName"));
        if (!ValidPackage(Package, true))
            Messages.Add(TEXT("Verify the final Android package name against the dashboard. Set PackageName in the target overlay for the local check."));
        Messages.Add(TEXT("These checks cover project defaults and the custom overlay. Confirm platform overrides and audit the packaged app with Scripts/audit.py."));
        FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Variant + TEXT("\n\n") + FString::Join(Messages, TEXT("\n\n"))));
    }
}

class FExtendedMetaEditorModule final : public IModuleInterface
{
public:
    virtual void StartupModule() override
    {
        // Register for editor scans and the EFAssetAudit commandlet. Only -Providers
        // (or the matching editor option) invokes this delegate.
        if (!IsRunningCookCommandlet())
            AuditHandle = EFAssetAudit::OnGatherSources().AddStatic(&EMetaDoctor::GatherSources);
        if (IsRunningCommandlet())
        {
            if (IsRunningCookCommandlet())
                for (const FString& Issue : EMetaDoctor::CheckSecrets())
                    UE_LOG(LogExtendedMetaDoctor, Error, TEXT("%s"), *Issue);
            return;
        }
        FEFEditorMenu::Register(this, TEXT("Meta"), NSLOCTEXT("EMeta","Menu","Meta"),
            NSLOCTEXT("EMeta","Tip","Inspect target configuration and open Meta settings."),
            FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
            {
                auto& Section = Menu->AddSection(TEXT("MetaDoctor"));
                for (const FString& Variant : { FString(TEXT("MetaPhone")), FString(TEXT("MetaQuest")) })
                {
                    Section.AddMenuEntry(FName(*Variant), FText::FromString(TEXT("Meta Doctor · ") + Variant),
                        FText::FromString(TEXT("Inspect target overlay and project config.")), FSlateIcon(),
                        FUIAction(FExecuteAction::CreateLambda([Variant]() { EMetaDoctor::Inspect(Variant); })));
                }
                Section.AddMenuEntry(TEXT("MetaSettings"), NSLOCTEXT("EMeta","Settings","Meta settings"),
                    FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]()
                    {
                        GetDefault<UEMetaSettings>()->OpenInEditor();
                    })));
            }));
        bRegistered = true;
    }

    virtual void ShutdownModule() override
    {
        if (AuditHandle.IsValid() && FModuleManager::Get().IsModuleLoaded(TEXT("ExtendedFoundationEditor")))
            EFAssetAudit::OnGatherSources().Remove(AuditHandle);
        AuditHandle.Reset();
        if (bRegistered) FEFEditorMenu::Unregister(this);
    }
private:
    FDelegateHandle AuditHandle;
    bool bRegistered = false;
};
IMPLEMENT_MODULE(FExtendedMetaEditorModule, ExtendedMetaEditor)

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMetaCatalogAuditTest, "UnrealExtendedMeta.Editor.CatalogAudit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEMetaCatalogAuditTest::RunTest(const FString&)
{
    TestTrue(TEXT("External audit providers registered"), EFAssetAudit::OnGatherSources().IsBound());
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 14)
    EFAssetAudit::FSources Scan;
    EMetaDoctor::GatherSources(Scan);
    TestTrue(TEXT("The Meta provider reports coverage independently of the catalog path"), Scan.Active.Contains(TEXT("Meta")));
#endif
    EFAssetAudit::FSources Sources;
    EMetaDoctor::AddCatalog(Sources, FSoftObjectPath());
    TestTrue(TEXT("Optional catalog may be unset"), Sources.Roots.IsEmpty() && Sources.Gaps.IsEmpty());

    const FSoftObjectPath Catalog(TEXT("/Game/EMetaTests/MissingCatalog.MissingCatalog"));
    const FName Package(TEXT("/Game/EMetaTests/MissingCatalog"));
    Sources.Add(Package, TEXT("Explicit"));
    EMetaDoctor::AddCatalog(Sources, Catalog);
    EMetaDoctor::AddCatalog(Sources, Catalog);
    TestEqual(TEXT("One package across repeated scans"), Sources.Roots.Num(), 1);
    TestEqual(TEXT("Preserved and deduplicated sources"), Sources.Roots.FindRef(Package),
        FString(TEXT("Explicit, Meta / Extended Platform catalog")));
    TestTrue(TEXT("No object required to gather a package"), Sources.Gaps.IsEmpty());

    EMetaDoctor::AddCatalog(Sources, FSoftObjectPath(TEXT("/Script/CoreUObject.Object")));
    TestTrue(TEXT("Script package signals incomplete coverage"),
        Sources.Roots.Num() == 1 && Sources.Gaps.Num() == 1);
    Sources.Gaps.Reset();
    EMetaDoctor::AddCatalog(Sources, FSoftObjectPath(TEXT("/Game/EMetaTests/Other.Other:PrivateSample")));
    TestTrue(TEXT("Subobject signals incomplete coverage"),
        Sources.Roots.Num() == 1 && Sources.Gaps.Num() == 1);
    for (const FString& Gap : Sources.Gaps)
        TestFalse(TEXT("Omit rejected input from reports"), Gap.Contains(TEXT("PrivateSample")));
    return true;
}
#endif
#endif // EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
