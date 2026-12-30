// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBConfigImporter.h"

#include "Dom/JsonObject.h"
#include "EFBSettings.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "XmlFile.h"
#include "XmlNode.h"

namespace EFBConfigImporterPrivate
{
	static void MergeNonEmpty(FEFBAppOptions& Dest, const FEFBAppOptions& Src, bool bIsMobileConfig)
	{
		// Keep the desktop ID and its restricted API key together. Mobile uses the packaged file.
		const bool bKeepDesktop = bIsMobileConfig && Dest.ProjectId == Src.ProjectId &&
			Dest.AppId.Contains(TEXT(":web:"), ESearchCase::IgnoreCase);
		if (!Src.ProjectId.IsEmpty()) Dest.ProjectId = Src.ProjectId;
		if (!bKeepDesktop)
		{
			if (!Src.AppId.IsEmpty()) Dest.AppId = Src.AppId;
			if (!Src.ApiKey.IsEmpty()) Dest.ApiKey = Src.ApiKey;
		}
		if (!Src.DatabaseUrl.IsEmpty()) Dest.DatabaseUrl = Src.DatabaseUrl;
		if (!Src.StorageBucket.IsEmpty()) Dest.StorageBucket = Src.StorageBucket;
		if (!Src.MessagingSenderId.IsEmpty()) Dest.MessagingSenderId = Src.MessagingSenderId;
		if (!Src.MeasurementId.IsEmpty()) Dest.MeasurementId = Src.MeasurementId;
		if (!Src.ProjectNumber.IsEmpty()) Dest.ProjectNumber = Src.ProjectNumber;
	}

	/** Reads a key from a section of DefaultEngine.ini (without requiring mobile platform modules to be loaded). */
	static FString ReadIniSetting(const FString& IniFilePath, const FString& SectionHeader, const FString& KeyName)
	{
		FString Content;
		if (!FFileHelper::LoadFileToString(Content, *IniFilePath))
		{
			return FString();
		}
		TArray<FString> Lines;
		Content.ParseIntoArrayLines(Lines);
		bool bInSection = false;
		const FString Prefix = KeyName + TEXT("=");
		for (const FString& RawLine : Lines)
		{
			const FString Line = RawLine.TrimStartAndEnd();
			if (Line.StartsWith(TEXT("[")))
			{
				bInSection = Line.Equals(SectionHeader, ESearchCase::IgnoreCase);
				continue;
			}
			if (bInSection && Line.StartsWith(Prefix, ESearchCase::IgnoreCase))
			{
				return Line.Mid(Prefix.Len()).TrimStartAndEnd().TrimQuotes();
			}
		}
		return FString();
	}

	static bool CopyDirectoryFiltered(const FString& SourceDir, const FString& DestDir, FString& OutError)
	{
		IFileManager& FM = IFileManager::Get();
		if (!FM.DirectoryExists(*SourceDir))
		{
			OutError = FString::Printf(TEXT("Source directory not found: %s"), *SourceDir);
			return false;
		}
		FM.MakeDirectory(*DestDir, true);

		TArray<FString> Entries;
		FM.FindFiles(Entries, *(SourceDir / TEXT("*")), true, true);
		for (const FString& Entry : Entries)
		{
			if (Entry == TEXT("node_modules") || Entry == TEXT("lib") || Entry == TEXT(".firebase"))
			{
				continue;
			}
			const FString SrcPath = SourceDir / Entry;
			const FString DstPath = DestDir / Entry;
			if (FM.DirectoryExists(*SrcPath))
			{
				if (!CopyDirectoryFiltered(SrcPath, DstPath, OutError))
				{
					return false;
				}
			}
			else
			{
				if (FM.Copy(*DstPath, *SrcPath, /*Replace=*/true) != COPY_OK)
				{
					OutError = FString::Printf(TEXT("Failed to copy %s -> %s"), *SrcPath, *DstPath);
					return false;
				}
			}
		}
		return true;
	}
}

bool FEFBConfigImporter::ParseGoogleServicesJson(const FString& JsonText, FEFBAppOptions& OutOptions, FString& OutPackageName, FString& OutError, const FString& PreferredPackageName)
{
	OutOptions = FEFBAppOptions();
	OutPackageName.Reset();

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("Invalid JSON in google-services.json.");
		return false;
	}

	const TSharedPtr<FJsonObject>* ProjectInfo = nullptr;
	if (!Root->TryGetObjectField(TEXT("project_info"), ProjectInfo) || !ProjectInfo || !ProjectInfo->IsValid())
	{
		OutError = TEXT("google-services.json is missing 'project_info'.");
		return false;
	}

	(*ProjectInfo)->TryGetStringField(TEXT("project_id"), OutOptions.ProjectId);
	(*ProjectInfo)->TryGetStringField(TEXT("project_number"), OutOptions.ProjectNumber);
	(*ProjectInfo)->TryGetStringField(TEXT("firebase_url"), OutOptions.DatabaseUrl);
	(*ProjectInfo)->TryGetStringField(TEXT("storage_bucket"), OutOptions.StorageBucket);
	OutOptions.MessagingSenderId = OutOptions.ProjectNumber;

	const TArray<TSharedPtr<FJsonValue>>* Clients = nullptr;
	if (Root->TryGetArrayField(TEXT("client"), Clients) && Clients && Clients->Num() > 0)
	{
		TSharedPtr<FJsonObject> SelectedClient;
		if (!PreferredPackageName.IsEmpty())
		{
			for (const TSharedPtr<FJsonValue>& EntryVal : *Clients)
			{
				const TSharedPtr<FJsonObject> Candidate = EntryVal.IsValid() ? EntryVal->AsObject() : nullptr;
				const TSharedPtr<FJsonObject>* CInfo = nullptr;
				const TSharedPtr<FJsonObject>* AInfo = nullptr;
				FString Pkg;
				if (Candidate.IsValid()
					&& Candidate->TryGetObjectField(TEXT("client_info"), CInfo) && CInfo && CInfo->IsValid()
					&& (*CInfo)->TryGetObjectField(TEXT("android_client_info"), AInfo) && AInfo && AInfo->IsValid()
					&& (*AInfo)->TryGetStringField(TEXT("package_name"), Pkg)
					&& Pkg.Equals(PreferredPackageName, ESearchCase::CaseSensitive))
				{
					SelectedClient = Candidate;
					break;
				}
			}
		}
		if (!SelectedClient.IsValid())
		{
			SelectedClient = (*Clients)[0].IsValid() ? (*Clients)[0]->AsObject() : nullptr;
		}
		if (SelectedClient.IsValid())
		{
			const TSharedPtr<FJsonObject>* ClientInfo = nullptr;
			if (SelectedClient->TryGetObjectField(TEXT("client_info"), ClientInfo) && ClientInfo && ClientInfo->IsValid())
			{
				(*ClientInfo)->TryGetStringField(TEXT("mobilesdk_app_id"), OutOptions.AppId);
				const TSharedPtr<FJsonObject>* AndroidInfo = nullptr;
				if ((*ClientInfo)->TryGetObjectField(TEXT("android_client_info"), AndroidInfo) && AndroidInfo && AndroidInfo->IsValid())
				{
					(*AndroidInfo)->TryGetStringField(TEXT("package_name"), OutPackageName);
				}
			}

			const TArray<TSharedPtr<FJsonValue>>* ApiKeys = nullptr;
			if (SelectedClient->TryGetArrayField(TEXT("api_key"), ApiKeys) && ApiKeys && ApiKeys->Num() > 0)
			{
				const TSharedPtr<FJsonObject> KeyObj = (*ApiKeys)[0].IsValid() ? (*ApiKeys)[0]->AsObject() : nullptr;
				if (KeyObj.IsValid())
				{
					KeyObj->TryGetStringField(TEXT("current_key"), OutOptions.ApiKey);
				}
			}
		}
	}

	if (OutOptions.ProjectId.IsEmpty() || OutOptions.AppId.IsEmpty() || OutOptions.ApiKey.IsEmpty())
	{
		OutError = TEXT("google-services.json must contain project_id, mobilesdk_app_id and api_key.current_key.");
		return false;
	}
	return true;
}

bool FEFBConfigImporter::ParseGoogleServiceInfoPlist(const FString& PlistXmlText, FEFBAppOptions& OutOptions, FString& OutBundleId, FString& OutError)
{
	OutOptions = FEFBAppOptions();
	OutBundleId.Reset();

	FXmlFile Xml(PlistXmlText, EConstructMethod::ConstructFromBuffer);
	if (!Xml.IsValid())
	{
		OutError = FString::Printf(TEXT("Invalid XML in GoogleService-Info.plist: %s"), *Xml.GetLastError());
		return false;
	}

	const FXmlNode* Root = Xml.GetRootNode();
	const FXmlNode* Dict = Root ? Root->FindChildNode(TEXT("dict")) : nullptr;
	if (!Dict)
	{
		OutError = TEXT("GoogleService-Info.plist is missing root <dict> element.");
		return false;
	}

	TMap<FString, FString> Values;
	const TArray<FXmlNode*>& Children = Dict->GetChildrenNodes();
	for (int32 i = 0; i + 1 < Children.Num(); ++i)
	{
		if (Children[i]->GetTag() == TEXT("key"))
		{
			const FString Key = Children[i]->GetContent().TrimStartAndEnd();
			const FXmlNode* ValNode = Children[i + 1];
			if (ValNode->GetTag() == TEXT("string"))
			{
				Values.Add(Key, ValNode->GetContent().TrimStartAndEnd());
			}
			++i;
		}
	}

	OutOptions.ProjectId = Values.FindRef(TEXT("PROJECT_ID"));
	OutOptions.AppId = Values.FindRef(TEXT("GOOGLE_APP_ID"));
	OutOptions.ApiKey = Values.FindRef(TEXT("API_KEY"));
	OutOptions.DatabaseUrl = Values.FindRef(TEXT("DATABASE_URL"));
	OutOptions.StorageBucket = Values.FindRef(TEXT("STORAGE_BUCKET"));
	OutOptions.MessagingSenderId = Values.FindRef(TEXT("GCM_SENDER_ID"));
	OutOptions.ProjectNumber = OutOptions.MessagingSenderId;
	OutBundleId = Values.FindRef(TEXT("BUNDLE_ID"));

	if (OutOptions.ProjectId.IsEmpty() || OutOptions.AppId.IsEmpty() || OutOptions.ApiKey.IsEmpty())
	{
		OutError = TEXT("GoogleService-Info.plist must contain PROJECT_ID, GOOGLE_APP_ID and API_KEY.");
		return false;
	}
	return true;
}

bool FEFBConfigImporter::ParseDesktopWebConfigJson(const FString& JsonText, FEFBAppOptions& OutOptions, FString& OutError)
{
	OutOptions = FEFBAppOptions();

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("Invalid JSON in desktop Firebase Web config.");
		return false;
	}

	Root->TryGetStringField(TEXT("projectId"), OutOptions.ProjectId);
	Root->TryGetStringField(TEXT("appId"), OutOptions.AppId);
	Root->TryGetStringField(TEXT("apiKey"), OutOptions.ApiKey);
	Root->TryGetStringField(TEXT("databaseURL"), OutOptions.DatabaseUrl);
	if (OutOptions.DatabaseUrl.IsEmpty())
	{
		Root->TryGetStringField(TEXT("databaseUrl"), OutOptions.DatabaseUrl);
	}
	Root->TryGetStringField(TEXT("storageBucket"), OutOptions.StorageBucket);
	Root->TryGetStringField(TEXT("messagingSenderId"), OutOptions.MessagingSenderId);
	Root->TryGetStringField(TEXT("measurementId"), OutOptions.MeasurementId);
	OutOptions.ProjectNumber = OutOptions.MessagingSenderId;

	if (OutOptions.ProjectId.IsEmpty() || OutOptions.AppId.IsEmpty() || OutOptions.ApiKey.IsEmpty())
	{
		OutError = TEXT("Desktop Web config JSON must contain projectId, appId and apiKey.");
		return false;
	}
	return true;
}

bool FEFBConfigImporter::ImportFileToEnvironment(
	const FString& SourceFilePath,
	const FString& EnvironmentName,
	FString& OutSummary,
	FString& OutError,
	const FString& ProjectDirOverride,
	bool bSaveConfig)
{
	const FString EnvName = EnvironmentName.TrimStartAndEnd();
	if (EnvName.IsEmpty())
	{
		OutError = TEXT("Environment name cannot be empty.");
		return false;
	}

	FString FileText;
	if (!FFileHelper::LoadFileToString(FileText, *SourceFilePath))
	{
		OutError = FString::Printf(TEXT("Could not read file: %s"), *SourceFilePath);
		return false;
	}

	const FString ProjectDir = ProjectDirOverride.IsEmpty() ? FPaths::ProjectDir() : ProjectDirOverride;
	const FString DefaultEngineIni = ProjectDir / TEXT("Config") / TEXT("DefaultEngine.ini");
	const UEFBSettings* ConstSettings = UEFBSettings::Get();
	const FString DevEnvName = (ConstSettings && !ConstSettings->DevelopmentEnvironment.IsEmpty())
		? ConstSettings->DevelopmentEnvironment
		: TEXT("Dev");
	const FString ShipEnvName = (ConstSettings && !ConstSettings->ShippingEnvironment.IsEmpty())
		? ConstSettings->ShippingEnvironment
		: TEXT("Prod");
	const bool bIsDefaultDevEnv = EnvName.Equals(DevEnvName, ESearchCase::IgnoreCase);
	const bool bIsShippingEnv = EnvName.Equals(ShipEnvName, ESearchCase::IgnoreCase);

	FEFBAppOptions Parsed;
	TArray<FString> TargetMobileFiles;
	FString ExtraInfo;
	FString MismatchWarning;
	bool bIsMobileConfig = false;

	const FString Ext = FPaths::GetExtension(SourceFilePath).ToLower();
	if (Ext == TEXT("plist") || FileText.Contains(TEXT("<plist")))
	{
		bIsMobileConfig = true;
		FString BundleId;
		if (!ParseGoogleServiceInfoPlist(FileText, Parsed, BundleId, OutError))
		{
			return false;
		}
		const FString ConfiguredBundle = EFBConfigImporterPrivate::ReadIniSetting(
			DefaultEngineIni, TEXT("[/Script/IOSRuntimeSettings.IOSRuntimeSettings]"), TEXT("BundleIdentifier"));
		if (!ConfiguredBundle.IsEmpty() && !BundleId.IsEmpty() && !ConfiguredBundle.Contains(TEXT("[PROJECT_NAME]"))
			&& !ConfiguredBundle.Equals(BundleId, ESearchCase::CaseSensitive))
		{
			MismatchWarning = FString::Printf(TEXT(" WARNING: plist BUNDLE_ID '%s' does not match IOSRuntimeSettings BundleIdentifier '%s'."), *BundleId, *ConfiguredBundle);
		}
		const FString IosDir = ProjectDir / TEXT("Build") / TEXT("IOS");
		if (bIsDefaultDevEnv)
		{
			TargetMobileFiles.Add(IosDir / TEXT("GoogleService-Info.plist"));
		}
		else if (bIsShippingEnv)
		{
			// D14 & §5.8: UBT / Build.cs looks up config by UE BuildConfiguration (-Shipping and -Test).
			TargetMobileFiles.Add(IosDir / TEXT("GoogleService-Info-Shipping.plist"));
			TargetMobileFiles.Add(IosDir / TEXT("GoogleService-Info-Test.plist"));
		}
		else
		{
			TargetMobileFiles.Add(IosDir / FString::Printf(TEXT("GoogleService-Info-%s.plist"), *EnvName));
		}
		ExtraInfo = FString::Printf(TEXT("iOS plist (bundle=%s)"), *BundleId);
	}
	else if (FileText.Contains(TEXT("\"project_info\"")))
	{
		bIsMobileConfig = true;
		const FString ConfiguredPkg = EFBConfigImporterPrivate::ReadIniSetting(
			DefaultEngineIni, TEXT("[/Script/AndroidRuntimeSettings.AndroidRuntimeSettings]"), TEXT("PackageName"));
		FString PackageName;
		if (!ParseGoogleServicesJson(FileText, Parsed, PackageName, OutError, ConfiguredPkg))
		{
			return false;
		}
		if (!ConfiguredPkg.IsEmpty() && !PackageName.IsEmpty() && !ConfiguredPkg.Contains(TEXT("[PROJECT]"))
			&& !ConfiguredPkg.Equals(PackageName, ESearchCase::CaseSensitive))
		{
			MismatchWarning = FString::Printf(TEXT(" WARNING: google-services.json package_name '%s' does not match AndroidRuntimeSettings PackageName '%s'."), *PackageName, *ConfiguredPkg);
		}
		const FString AndroidDir = ProjectDir / TEXT("Build") / TEXT("Android");
		if (bIsDefaultDevEnv)
		{
			TargetMobileFiles.Add(AndroidDir / TEXT("google-services.json"));
		}
		else if (bIsShippingEnv)
		{
			// D14 & §5.7: ExtendedFirebase_UPL.xml looks up config by UE BuildConfiguration (-Shipping and -Test).
			TargetMobileFiles.Add(AndroidDir / TEXT("google-services-Shipping.json"));
			TargetMobileFiles.Add(AndroidDir / TEXT("google-services-Test.json"));
		}
		else
		{
			TargetMobileFiles.Add(AndroidDir / FString::Printf(TEXT("google-services-%s.json"), *EnvName));
		}
		ExtraInfo = FString::Printf(TEXT("Android google-services.json (package=%s)"), *PackageName);
	}
	else
	{
		if (!ParseDesktopWebConfigJson(FileText, Parsed, OutError))
		{
			return false;
		}
		ExtraInfo = TEXT("Desktop Web config JSON");
	}

	if (UEFBSettings* Settings = GetMutableDefault<UEFBSettings>())
	{
		FEFBAppOptions& TargetEnv = Settings->Environments.FindOrAdd(EnvName);
		EFBConfigImporterPrivate::MergeNonEmpty(TargetEnv, Parsed, bIsMobileConfig);
		if (!Parsed.MeasurementId.IsEmpty() && Settings->Ga4MeasurementId.IsEmpty())
		{
			Settings->Ga4MeasurementId = Parsed.MeasurementId;
		}
		if (bSaveConfig)
		{
			Settings->TryUpdateDefaultConfigFile();
		}
	}

	if (TargetMobileFiles.Num() > 0)
	{
		for (const FString& DestFile : TargetMobileFiles)
		{
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(DestFile), true);
			if (!FFileHelper::SaveStringToFile(FileText, *DestFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				OutError = FString::Printf(TEXT("Failed to write mobile build file: %s"), *DestFile);
				return false;
			}
		}
		OutSummary = FString::Printf(TEXT("Imported %s into environment '%s' (project=%s) and wrote %s.%s"),
			*ExtraInfo, *EnvName, *Parsed.ProjectId, *FString::Join(TargetMobileFiles, TEXT(", ")), *MismatchWarning);
	}
	else
	{
		OutSummary = FString::Printf(TEXT("Imported %s into environment '%s' (project=%s)."),
			*ExtraInfo, *EnvName, *Parsed.ProjectId);
	}

	return true;
}

bool FEFBConfigImporter::CopyEmulatorProjectTemplate(const FString& DestFolder, FString& OutError)
{
	TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedFirebase"));
	if (!Plugin.IsValid())
	{
		OutError = TEXT("UnrealExtendedFirebase plugin not found in IPluginManager.");
		return false;
	}
	const FString SourceTemplate = Plugin->GetBaseDir() / TEXT("Resources") / TEXT("FirebaseProject");
	return EFBConfigImporterPrivate::CopyDirectoryFiltered(SourceTemplate, DestFolder, OutError);
}

bool FEFBConfigImporter::ExtractRemoteConfigDefaultsFromTemplateJson(const FString& TemplateJson, TMap<FString, FString>& OutDefaults, FString& OutError)
{
	OutDefaults.Reset();
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(TemplateJson);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("Invalid Remote Config template JSON.");
		return false;
	}

	auto CollectParams = [&OutDefaults](const TSharedPtr<FJsonObject>& ParamsObj)
	{
		if (!ParamsObj.IsValid()) return;
		for (const auto& Pair : ParamsObj->Values)
		{
			const TSharedPtr<FJsonObject> Def = Pair.Value.IsValid() ? Pair.Value->AsObject() : nullptr;
			const TSharedPtr<FJsonObject>* DefaultObj = nullptr;
			FString Val;
			if (Def.IsValid() && Def->TryGetObjectField(TEXT("defaultValue"), DefaultObj) && DefaultObj && DefaultObj->IsValid()
				&& (*DefaultObj)->TryGetStringField(TEXT("value"), Val))
			{
				OutDefaults.Add(FString(Pair.Key), Val);
			}
		}
	};

	const TSharedPtr<FJsonObject>* ParamsObj = nullptr;
	if (Root->TryGetObjectField(TEXT("parameters"), ParamsObj) && ParamsObj)
	{
		CollectParams(*ParamsObj);
	}
	const TSharedPtr<FJsonObject>* GroupsObj = nullptr;
	if (Root->TryGetObjectField(TEXT("parameterGroups"), GroupsObj) && GroupsObj && GroupsObj->IsValid())
	{
		for (const auto& GroupPair : (*GroupsObj)->Values)
		{
			const TSharedPtr<FJsonObject> GroupDef = GroupPair.Value.IsValid() ? GroupPair.Value->AsObject() : nullptr;
			const TSharedPtr<FJsonObject>* GroupParams = nullptr;
			if (GroupDef.IsValid() && GroupDef->TryGetObjectField(TEXT("parameters"), GroupParams) && GroupParams)
			{
				CollectParams(*GroupParams);
			}
		}
	}

	return true;
}
