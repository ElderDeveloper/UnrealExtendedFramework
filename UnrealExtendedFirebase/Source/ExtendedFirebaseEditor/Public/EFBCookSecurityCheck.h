// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

namespace UE::Cook { class ICookInfo; }

struct EXTENDEDFIREBASEEDITOR_API FEFBCookSecurityFinding
{
	FString Category;
	FString SourcePath;
	FString Description;
};

/**
 * Cook-time & on-demand security scanner that blocks Shipping/Test packages from carrying
 * Firebase service-account keys, PEM private keys, GA4 API secrets, App Check debug tokens,
 * or populated EFSecret fields across all target platform ini hierarchies (§13, §14).
 */
class EXTENDEDFIREBASEEDITOR_API FEFBCookSecurityCheck
{
public:
	static void RegisterCookHook();
	static void UnregisterCookHook();

	/** Scans Content/, Config/, staged directories, platform ini files, and optionally loaded EFSecret fields. */
	static TArray<FEFBCookSecurityFinding> ScanProject(
		const FString& ProjectDir,
		const TArray<FString>& TargetPlatformNames,
		bool bCheckLoadedEFSecrets = true);

	/** Determines whether findings should fail the cook (Shipping/Test packaging, ForDistribution=True, or -FirebaseCookCheck=Fail, §13). */
	static bool ShouldFailCook(const FString& ProjectDir, const FString& CommandLine, const TArray<FString>& TargetPlatformNames = {});

private:
	static void HandleCookStarted(UE::Cook::ICookInfo& CookInfo);
	static void ScanDirectoryForSecretFiles(const FString& DirPath, TArray<FEFBCookSecurityFinding>& OutFindings);
	static void ScanIniFileForSecrets(const FString& IniFilePath, const TSet<FString>& EFSecretPropertyNamesLower, TArray<FEFBCookSecurityFinding>& OutFindings);
	static void CollectStagedDirectoriesFromIni(const FString& IniFilePath, const FString& ProjectDir, TArray<FString>& OutDirs);
	static TSet<FString> CollectEFSecretPropertyNamesLower();

	static FDelegateHandle CookStartedHandle;
};
