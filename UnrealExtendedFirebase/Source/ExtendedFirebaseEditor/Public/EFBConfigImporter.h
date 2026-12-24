// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBTypes.h"

/**
 * Imports Firebase configuration files (google-services.json, GoogleService-Info.plist,
 * or desktop Web config JSON) into UEFBSettings::Environments and writes mobile build inputs (§13).
 */
class EXTENDEDFIREBASEEDITOR_API FEFBConfigImporter
{
public:
	enum class EConfigKind : uint8
	{
		Unknown,
		AndroidGoogleServicesJson,
		IOSGoogleServiceInfoPlist,
		DesktopWebConfigJson
	};

	static bool ParseGoogleServicesJson(const FString& JsonText, FEFBAppOptions& OutOptions, FString& OutPackageName, FString& OutError, const FString& PreferredPackageName = FString());
	static bool ParseGoogleServiceInfoPlist(const FString& PlistXmlText, FEFBAppOptions& OutOptions, FString& OutBundleId, FString& OutError);
	static bool ParseDesktopWebConfigJson(const FString& JsonText, FEFBAppOptions& OutOptions, FString& OutError);

	/**
	 * Auto-detects the config file format, validates required fields (including Android package / iOS bundle checks),
	 * updates UEFBSettings::Environments[EnvironmentName] (preserving desktop :web: AppId when importing mobile files),
	 * and writes mobile files under <ProjectDir>/Build/Android/ or <ProjectDir>/Build/IOS/ named by UE Build Configuration
	 * (unsuffixed for Dev, -Shipping and -Test for ShippingEnvironment, §5.7, §5.8, §13, §15.2).
	 */
	static bool ImportFileToEnvironment(
		const FString& SourceFilePath,
		const FString& EnvironmentName,
		FString& OutSummary,
		FString& OutError,
		const FString& ProjectDirOverride = FString(),
		bool bSaveConfig = true);

	/** Copies Resources/FirebaseProject/ (rules, indexes, functions, tests) into DestFolder (§13). */
	static bool CopyEmulatorProjectTemplate(const FString& DestFolder, FString& OutError);

	/** Extracts default parameter values from a Firebase Remote Config template JSON string (§13). */
	static bool ExtractRemoteConfigDefaultsFromTemplateJson(const FString& TemplateJson, TMap<FString, FString>& OutDefaults, FString& OutError);
};
