// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "EFBAdminSettings.h"
#include "EFBConfigImporter.h"
#include "EFBCookSecurityCheck.h"
#include "EFBEditorDoctor.h"
#include "EFBSettings.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBEditorConfigImporterTest,
	"UnrealExtendedFirebase.Editor.ConfigImporter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBEditorConfigImporterTest::RunTest(const FString&)
{
	const FString TempRoot = FPaths::ProjectSavedDir() / TEXT("Temp") / (TEXT("EFBImportTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
	IFileManager::Get().MakeDirectory(*TempRoot, true);

	const TMap<FString, FEFBAppOptions> OrigEnvs = UEFBSettings::Get()->Environments;
	const FString OrigGa4Id = UEFBSettings::Get()->Ga4MeasurementId;

	// 1. Parse & import Android google-services.json into Dev and Prod (UPL build-config naming)
	const FString AndroidJson = TEXT(R"({
		"project_info": {
			"project_number": "1234567890",
			"firebase_url": "https://efb-demo-dev-default-rtdb.firebaseio.com",
			"project_id": "efb-demo-dev",
			"storage_bucket": "efb-demo-dev.firebasestorage.app"
		},
		"client": [{
			"client_info": {
				"mobilesdk_app_id": "1:1234567890:android:abcdef123456",
				"android_client_info": { "package_name": "com.example.efbdemo" }
			},
			"api_key": [{ "current_key": "AIzaSyAndroidPublicKey" }]
		}]
	})");

	const FString AndroidFile = TempRoot / TEXT("google-services.json");
	FFileHelper::SaveStringToFile(AndroidJson, *AndroidFile);

	FString Summary, Error;
	TestTrue(TEXT("Import Android Dev config"), FEFBConfigImporter::ImportFileToEnvironment(AndroidFile, TEXT("Dev"), Summary, Error, TempRoot, /*bSaveConfig=*/false));
	TestTrue(TEXT("Wrote Build/Android/google-services.json for Dev"), IFileManager::Get().FileExists(*(TempRoot / TEXT("Build/Android/google-services.json"))));

	TestTrue(TEXT("Import Android Prod config"), FEFBConfigImporter::ImportFileToEnvironment(AndroidFile, TEXT("Prod"), Summary, Error, TempRoot, /*bSaveConfig=*/false));
	TestTrue(TEXT("Wrote Build/Android/google-services-Shipping.json for Prod"), IFileManager::Get().FileExists(*(TempRoot / TEXT("Build/Android/google-services-Shipping.json"))));
	TestTrue(TEXT("Wrote Build/Android/google-services-Test.json for Prod"), IFileManager::Get().FileExists(*(TempRoot / TEXT("Build/Android/google-services-Test.json"))));

	// 2. Parse & import iOS GoogleService-Info.plist
	const FString IosPlist = TEXT(R"(<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0">
<dict>
	<key>API_KEY</key>
	<string>AIzaSyIosPublicKey</string>
	<key>GCM_SENDER_ID</key>
	<string>1234567890</string>
	<key>BUNDLE_ID</key>
	<string>com.example.efbdemo</string>
	<key>PROJECT_ID</key>
	<string>efb-demo-dev</string>
	<key>STORAGE_BUCKET</key>
	<string>efb-demo-dev.firebasestorage.app</string>
	<key>GOOGLE_APP_ID</key>
	<string>1:1234567890:ios:fedcba654321</string>
</dict>
</plist>)");

	const FString PlistFile = TempRoot / TEXT("GoogleService-Info.plist");
	FFileHelper::SaveStringToFile(IosPlist, *PlistFile);

	TestTrue(TEXT("Import iOS Dev plist"), FEFBConfigImporter::ImportFileToEnvironment(PlistFile, TEXT("Dev"), Summary, Error, TempRoot, /*bSaveConfig=*/false));
	TestTrue(TEXT("Wrote Build/IOS/GoogleService-Info.plist for Dev"), IFileManager::Get().FileExists(*(TempRoot / TEXT("Build/IOS/GoogleService-Info.plist"))));

	TestTrue(TEXT("Import iOS Prod plist"), FEFBConfigImporter::ImportFileToEnvironment(PlistFile, TEXT("Prod"), Summary, Error, TempRoot, /*bSaveConfig=*/false));
	TestTrue(TEXT("Wrote Build/IOS/GoogleService-Info-Shipping.plist for Prod"), IFileManager::Get().FileExists(*(TempRoot / TEXT("Build/IOS/GoogleService-Info-Shipping.plist"))));
	TestTrue(TEXT("Wrote Build/IOS/GoogleService-Info-Test.plist for Prod"), IFileManager::Get().FileExists(*(TempRoot / TEXT("Build/IOS/GoogleService-Info-Test.plist"))));

	// 3. Parse & import Desktop Web config JSON, then re-import Android to confirm :web: AppId is preserved
	const FString WebJson = TEXT(R"({
		"apiKey": "AIzaSyWebPublicKey",
		"projectId": "efb-demo-dev",
		"storageBucket": "efb-demo-dev.firebasestorage.app",
		"messagingSenderId": "1234567890",
		"appId": "1:1234567890:web:999999999999",
		"measurementId": "G-EFBWEB1234"
	})");
	const FString WebFile = TempRoot / TEXT("firebase-web.json");
	FFileHelper::SaveStringToFile(WebJson, *WebFile);
	TestTrue(TEXT("Import Desktop Web JSON"), FEFBConfigImporter::ImportFileToEnvironment(WebFile, TEXT("Dev"), Summary, Error, TempRoot, /*bSaveConfig=*/false));
	TestTrue(TEXT("Re-import Android preserves desktop :web: AppId"), FEFBConfigImporter::ImportFileToEnvironment(AndroidFile, TEXT("Dev"), Summary, Error, TempRoot, /*bSaveConfig=*/false));

	const FEFBAppOptions* DevOpts = UEFBSettings::Get()->Environments.Find(TEXT("Dev"));
	TestNotNull(TEXT("Dev environment populated"), DevOpts);
	if (DevOpts)
	{
		TestEqual(TEXT("Dev ProjectId"), DevOpts->ProjectId, TEXT("efb-demo-dev"));
		TestEqual(TEXT("Dev MeasurementId"), DevOpts->MeasurementId, TEXT("G-EFBWEB1234"));
		TestEqual(TEXT("Dev :web: AppId preserved"), DevOpts->AppId, TEXT("1:1234567890:web:999999999999"));
		TestEqual(TEXT("Dev web API key preserved"), DevOpts->ApiKey, TEXT("AIzaSyWebPublicKey"));
	}

	// 3b. Extract Remote Config defaults from template JSON
	const FString RcTemplate = TEXT(R"({
		"parameters": {
			"welcome_msg": { "defaultValue": { "value": "Hello!" } },
			"max_players": { "defaultValue": { "value": "16" } },
			"in_app": { "defaultValue": { "useInAppDefault": true } }
		},
		"parameterGroups": {
			"combat": {
				"parameters": {
					"crit_chance": { "defaultValue": { "value": "0.25" } }
				}
			}
		}
	})");
	TMap<FString, FString> ExtractedDefaults;
	TestTrue(TEXT("ExtractRemoteConfigDefaultsFromTemplateJson succeeded"), FEFBConfigImporter::ExtractRemoteConfigDefaultsFromTemplateJson(RcTemplate, ExtractedDefaults, Error));
	TestEqual(TEXT("Extracted welcome_msg"), ExtractedDefaults.FindRef(TEXT("welcome_msg")), TEXT("Hello!"));
	TestEqual(TEXT("Extracted max_players"), ExtractedDefaults.FindRef(TEXT("max_players")), TEXT("16"));
	TestEqual(TEXT("Extracted grouped crit_chance"), ExtractedDefaults.FindRef(TEXT("crit_chance")), TEXT("0.25"));
	TestFalse(TEXT("Skipped useInAppDefault parameter"), ExtractedDefaults.Contains(TEXT("in_app")));

	// 4. Copy FirebaseProject template
	const FString TemplateDest = TempRoot / TEXT("CopiedTemplate");
	TestTrue(TEXT("CopyEmulatorProjectTemplate succeeded"), FEFBConfigImporter::CopyEmulatorProjectTemplate(TemplateDest, Error));
	TestTrue(TEXT("Copied firebase.json"), IFileManager::Get().FileExists(*(TemplateDest / TEXT("firebase.json"))));
	TestTrue(TEXT("Copied firestore.rules"), IFileManager::Get().FileExists(*(TemplateDest / TEXT("firestore.rules"))));
	TestTrue(TEXT("Copied storage.rules"), IFileManager::Get().FileExists(*(TemplateDest / TEXT("storage.rules"))));
	TestTrue(TEXT("Copied functions/src/index.ts"), IFileManager::Get().FileExists(*(TemplateDest / TEXT("functions/src/index.ts"))));

	// Restore settings & clean up temp dir
	if (UEFBSettings* S = GetMutableDefault<UEFBSettings>())
	{
		S->Environments = OrigEnvs;
		S->Ga4MeasurementId = OrigGa4Id;
	}
	IFileManager::Get().DeleteDirectory(*TempRoot, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBEditorDoctorAndCookCheckTest,
	"UnrealExtendedFirebase.Editor.DoctorAndCookSecurityCheck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBEditorDoctorAndCookCheckTest::RunTest(const FString&)
{
	const FString TempProj = FPaths::ProjectSavedDir() / TEXT("Temp") / (TEXT("EFBCookTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
	IFileManager::Get().MakeDirectory(*(TempProj / TEXT("Config") / TEXT("Android")), true);
	IFileManager::Get().MakeDirectory(*(TempProj / TEXT("Platforms") / TEXT("IOS") / TEXT("Config")), true);
	IFileManager::Get().MakeDirectory(*(TempProj / TEXT("Content") / TEXT("Secrets")), true);
	IFileManager::Get().MakeDirectory(*(TempProj / TEXT("ExtraStaged")), true);

	// 1. Clean project -> 0 findings, ShouldFailCook false in Dev
	FFileHelper::SaveStringToFile(
		TEXT("[/Script/UnrealEd.ProjectPackagingSettings]\nBuildConfiguration=PPBC_Development\n+DirectoriesToAlwaysStageAsNonUFS=(Path=\"ExtraStaged\")\n"),
		*(TempProj / TEXT("Config/DefaultGame.ini")));

	TArray<FEFBCookSecurityFinding> CleanFindings = FEFBCookSecurityCheck::ScanProject(TempProj, { TEXT("Android"), TEXT("IOS"), TEXT("Windows") }, /*bCheckLoadedEFSecrets=*/false);
	TestEqual(TEXT("Clean project has 0 cook security findings"), CleanFindings.Num(), 0);
	TestFalse(TEXT("Development packaging only warns by default"), FEFBCookSecurityCheck::ShouldFailCook(TempProj, TEXT("")));
	TestTrue(TEXT("-FirebaseCookCheck=Fail forces cook failure"), FEFBCookSecurityCheck::ShouldFailCook(TempProj, TEXT("-FirebaseCookCheck=Fail")));

	// ForDistribution=True also fails cook automatically (§13)
	FFileHelper::SaveStringToFile(
		TEXT("[/Script/UnrealEd.ProjectPackagingSettings]\nBuildConfiguration=PPBC_Development\nForDistribution=True\n+DirectoriesToAlwaysStageAsNonUFS=(Path=\"ExtraStaged\")\n"),
		*(TempProj / TEXT("Config/DefaultGame.ini")));
	TestTrue(TEXT("ForDistribution=True fails cook automatically"), FEFBCookSecurityCheck::ShouldFailCook(TempProj, TEXT("")));

	// Shipping packaging fails cook automatically (§13)
	FFileHelper::SaveStringToFile(
		TEXT("[/Script/UnrealEd.ProjectPackagingSettings]\nBuildConfiguration=PPBC_Shipping\n+DirectoriesToAlwaysStageAsNonUFS=(Path=\"ExtraStaged\")\n"),
		*(TempProj / TEXT("Config/DefaultGame.ini")));
	TestTrue(TEXT("Shipping packaging fails cook automatically"), FEFBCookSecurityCheck::ShouldFailCook(TempProj, TEXT("")));

	// 2. Plant synthetic service account JSON in Content/, PEM key in ExtraStaged/, and secrets in Config/Android & Platforms/IOS/Config
	FFileHelper::SaveStringToFile(
		TEXT("{\"type\":\"service_account\",\"project_id\":\"fake\",\"private_key\":\"-----BEGIN PRIVATE KEY-----\\nFAKE\\n-----END PRIVATE KEY-----\\n\"}"),
		*(TempProj / TEXT("Content/Secrets/firebase-adminsdk.json")));
	FFileHelper::SaveStringToFile(
		TEXT("-----BEGIN ENCRYPTED PRIVATE KEY-----\nMIIFAKE\n-----END ENCRYPTED PRIVATE KEY-----\n"),
		*(TempProj / TEXT("ExtraStaged/server.key")));
	FFileHelper::SaveStringToFile(
		TEXT("[/Script/Test]\n; Commented Ga4ApiSecret=IGNORED\nGa4ApiSecret=FAKE_SECRET_123456\nAppCheckDebugToken=12345678-1234-1234-1234-1234567890ab\n"),
		*(TempProj / TEXT("Config/Android/AndroidGame.ini")));
	FFileHelper::SaveStringToFile(
		TEXT("[/Script/Test]\nGa4ApiSecret=FAKE_IOS_PLATFORM_SECRET\n"),
		*(TempProj / TEXT("Platforms/IOS/Config/IOSGame.ini")));

	const TArray<FEFBCookSecurityFinding> DirtyFindings = FEFBCookSecurityCheck::ScanProject(TempProj, { TEXT("Android"), TEXT("IOS"), TEXT("Windows") }, /*bCheckLoadedEFSecrets=*/false);
	bool bCaughtServiceAccount = false;
	bool bCaughtStagedPem = false;
	bool bCaughtGa4Ini = false;
	bool bCaughtPlatformsIosIni = false;
	bool bCaughtDebugIni = false;
	for (const FEFBCookSecurityFinding& F : DirtyFindings)
	{
		if (F.Category == TEXT("ServiceAccountKey")) bCaughtServiceAccount = true;
		if (F.Category == TEXT("PrivateKeyFile")) bCaughtStagedPem = true;
		if (F.Category == TEXT("IniGa4Secret") && F.SourcePath.Contains(TEXT("AndroidGame.ini"))) bCaughtGa4Ini = true;
		if (F.Category == TEXT("IniGa4Secret") && F.SourcePath.Contains(TEXT("IOSGame.ini"))) bCaughtPlatformsIosIni = true;
		if (F.Category == TEXT("IniDebugToken")) bCaughtDebugIni = true;
	}
	TestTrue(TEXT("Cook check caught service-account JSON in Content/"), bCaughtServiceAccount);
	TestTrue(TEXT("Cook check caught encrypted private key in DirectoriesToAlwaysStageAsNonUFS"), bCaughtStagedPem);
	TestTrue(TEXT("Cook check caught GA4 secret in platform AndroidGame.ini"), bCaughtGa4Ini);
	TestTrue(TEXT("Cook check caught GA4 secret in Platforms/IOS/Config/IOSGame.ini"), bCaughtPlatformsIosIni);
	TestTrue(TEXT("Cook check caught App Check debug token GUID in platform AndroidGame.ini"), bCaughtDebugIni);

	// 3. Editor Doctor checks settings and produces zero-secret formatted report
	const float OrigFetchInterval = UEFBSettings::Get()->MinimumFetchIntervalSeconds;
	const bool OrigAllowPie = UEFBAdminSettings::Get()->bAllowAdminInPIEClients;
	GetMutableDefault<UEFBSettings>()->MinimumFetchIntervalSeconds = 60.f;
	GetMutableDefault<UEFBAdminSettings>()->bAllowAdminInPIEClients = true;

	const TArray<FEFBDoctorCheck> DoctorChecks = FEFBEditorDoctor::RunAllChecks(TempProj);
	const FString Report = FEFBEditorDoctor::FormatReport(DoctorChecks);
	TestTrue(TEXT("Doctor report warns about <12h Remote Config interval"), Report.Contains(TEXT("RemoteConfig")));
	TestTrue(TEXT("Doctor report warns about bAllowAdminInPIEClients"), Report.Contains(TEXT("bAllowAdminInPIEClients")));
	TestTrue(TEXT("Doctor report surfaces CookSecurity findings"), FEFBEditorDoctor::CountBySeverity(DoctorChecks, EEFBDoctorSeverity::Error) >= 4);
	TestFalse(TEXT("Doctor report never echoes secret value"), Report.Contains(TEXT("FAKE_SECRET_123456")));
	TestFalse(TEXT("Doctor report never echoes debug GUID"), Report.Contains(TEXT("12345678-1234-1234-1234-1234567890ab")));

	GetMutableDefault<UEFBSettings>()->MinimumFetchIntervalSeconds = OrigFetchInterval;
	GetMutableDefault<UEFBAdminSettings>()->bAllowAdminInPIEClients = OrigAllowPie;
	IFileManager::Get().DeleteDirectory(*TempProj, false, true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
