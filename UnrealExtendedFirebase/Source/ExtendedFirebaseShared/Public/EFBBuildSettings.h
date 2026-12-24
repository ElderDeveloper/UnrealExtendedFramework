// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Settings/EFDeveloperSettings.h"
#include "EFBBuildSettings.generated.h"

/**
 * Project Settings > Extended Framework > Extended Firebase Build (§5.3, §6.3, §15.2).
 *
 * Uses flat Engine config keys so ExtendedFirebaseLibrary.Build.cs can read them directly via
 * ConfigCache.ReadHierarchy without parsing UE struct syntax.
 */
UCLASS(config = Engine, defaultconfig, meta = (DisplayName = "Extended Firebase Build"))
class EXTENDEDFIREBASESHARED_API UEFBBuildSettings : public UEFDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UEFBBuildSettings* Get() { return GetDefault<UEFBBuildSettings>(); }

	/** Link the Firebase C++ SDK into the editor when present so one editor runs both REST and Native tests (§4.3). */
	UPROPERTY(config, EditAnywhere, Category = "Editor")
	bool bLinkSdkInEditor = true;

	/** Auto, Native or Rest. */
	UPROPERTY(config, EditAnywhere, Category = "Back End")
	FString EditorBackend = TEXT("Auto");

	/** Auto (REST), Native (development only) or Rest. */
	UPROPERTY(config, EditAnywhere, Category = "Back End")
	FString Win64Backend = TEXT("Auto");

	/** Auto (REST), Native (development only) or Rest. */
	UPROPERTY(config, EditAnywhere, Category = "Back End")
	FString MacBackend = TEXT("Auto");

	/** Auto (Native), Native or Rest. */
	UPROPERTY(config, EditAnywhere, Category = "Back End")
	FString AndroidBackend = TEXT("Auto");

	/** Auto (Native), Native or Rest. */
	UPROPERTY(config, EditAnywhere, Category = "Back End")
	FString IOSBackend = TEXT("Auto");

	/** Comma-separated native services compiled in per target. */
	UPROPERTY(config, EditAnywhere, Category = "Services")
	FString EditorServices = TEXT("Auth,Firestore,Database,Storage,Functions,RemoteConfig,AppCheck,Analytics,Messaging,Installations");

	UPROPERTY(config, EditAnywhere, Category = "Services")
	FString Win64Services = TEXT("Auth,Firestore,Database,Storage,Functions,RemoteConfig,AppCheck,Analytics,Messaging,Installations");

	UPROPERTY(config, EditAnywhere, Category = "Services")
	FString MacServices = TEXT("Auth,Firestore,Database,Storage,Functions,RemoteConfig,AppCheck,Analytics,Messaging,Installations");

	UPROPERTY(config, EditAnywhere, Category = "Services")
	FString AndroidServices = TEXT("Auth,Firestore,Database,Storage,Functions,RemoteConfig,AppCheck,Analytics,Messaging,Installations");

	UPROPERTY(config, EditAnywhere, Category = "Services")
	FString IOSServices = TEXT("Auth,Firestore,Database,Storage,Functions,RemoteConfig,AppCheck,Analytics,Messaging,Installations");

	/** Crashlytics opt-in per target (off by default, §5.3). */
	UPROPERTY(config, EditAnywhere, Category = "Crashlytics")
	bool EditorCrashlytics = false;

	UPROPERTY(config, EditAnywhere, Category = "Crashlytics")
	bool Win64Crashlytics = false;

	UPROPERTY(config, EditAnywhere, Category = "Crashlytics")
	bool MacCrashlytics = false;

	UPROPERTY(config, EditAnywhere, Category = "Crashlytics")
	bool AndroidCrashlytics = false;

	UPROPERTY(config, EditAnywhere, Category = "Crashlytics")
	bool IOSCrashlytics = false;

	/** Environment packaged per build configuration (§15.2). */
	UPROPERTY(config, EditAnywhere, Category = "Environments")
	FString DebugEnvironment = TEXT("Dev");

	UPROPERTY(config, EditAnywhere, Category = "Environments")
	FString DebugGameEnvironment = TEXT("Dev");

	UPROPERTY(config, EditAnywhere, Category = "Environments")
	FString DevelopmentEnvironment = TEXT("Dev");

	UPROPERTY(config, EditAnywhere, Category = "Environments")
	FString TestEnvironment = TEXT("Prod");

	UPROPERTY(config, EditAnywhere, Category = "Environments")
	FString ShippingEnvironment = TEXT("Prod");

	/** Compares compiled build switches with current settings; returns mismatch descriptions if a rebuild is required (§5.3). */
	TArray<FString> FindRebuildMismatches() const;

	/** Returns the list of service names compiled into this binary. */
	static TArray<FString> GetCompiledServiceNames();
};
