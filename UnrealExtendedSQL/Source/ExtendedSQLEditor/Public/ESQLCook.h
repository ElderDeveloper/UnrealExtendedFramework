// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Settings/EFDeveloperSettings.h"
#include "ESQLCook.generated.h"

/** Empty by default. Cooking only reads profiles explicitly selected by the project. */
UCLASS(config=Editor, defaultconfig, meta=(DisplayName="Extended SQL Cooking"))
class EXTENDEDSQLEDITOR_API UESQLCookSettings final : public UEFDeveloperSettings
{
	GENERATED_BODY()
public:
	/** Trusted folders containing profile.json, relative to the project (e.g. Database/Expedition). */
	UPROPERTY(config, EditAnywhere, Category="Catalogs")
	TArray<FString> SourceDirectories;

	/** Also include existing packages named in ordinary text or JSON. Declared asset and class columns are always checked. */
	UPROPERTY(config, EditAnywhere, Category="Catalogs")
	bool bScanText = true;

	/** Build validated profiles at editor startup and cook. Use Configure SQL Catalog Staging to set up packaging. */
	UPROPERTY(config, EditAnywhere, Category="Catalogs")
	bool bBuildCatalogs = false;
};

/** Synchronous checks for editor utilities, build tools and the cooker. */
UCLASS()
class EXTENDEDSQLEDITOR_API UESQLCookLibrary final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Rebuild a trusted source profile in isolation. Returns sorted long package names and undeclared references. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Cooking", meta=(DisplayName="Discover SQL Cook Packages"))
	static bool DiscoverCookPackages(const FString& SourceDirectory, TArray<FName>& Packages,
		TArray<FString>& Notes, FString& Error, bool bScanText = true);

	/** Preview all profiles configured in Extended SQL Cooking. A failed profile leaves both output arrays empty. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Cooking", meta=(DisplayName="Validate SQL Cook Profiles"))
	static bool ValidateCookProfiles(TArray<FName>& Packages, TArray<FString>& Notes, FString& Error);

	/** Refresh only generated files for configured profiles. Optionally require matching packaging rules. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Cooking")
	static bool BuildSQLCatalogs(TArray<FName>& Packages, TArray<FString>& Notes, FString& Error, bool bRequireStaging = false);

	/** Build, opt in to automatic refresh and save per-profile UFS staging rules in project settings. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Cooking")
	static bool ConfigureSQLCatalogStaging(TArray<FString>& Notes, FString& Error);

	/** Refresh the generated files of one configured profile. Other profiles, and faults in them, play no part. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Cooking")
	static bool BuildSQLCatalog(const FString& SourceDirectory, TArray<FString>& Notes, FString& Error);

	/** True when cooking builds this profile and packaging takes its catalog along. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Cooking")
	static bool IsSQLProjectConfigured(const FString& SourceDirectory);

	/** Add a profile to the cooking settings and configure its staging. The settings stay as they were when that fails. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Cooking")
	static bool AddSQLProject(const FString& SourceDirectory, TArray<FString>& Notes, FString& Error);
};
