// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBBuildSettings.h"

#include "EFBLog.h"

namespace EFBBuildSettingsPrivate
{
	TSet<FString> ParseCsv(const FString& Csv)
	{
		static const TSet<FString> KnownServices = {
			TEXT("auth"), TEXT("firestore"), TEXT("database"), TEXT("storage"),
			TEXT("functions"), TEXT("remoteconfig"), TEXT("appcheck"),
			TEXT("analytics"), TEXT("messaging"), TEXT("installations")
		};
		static const TCHAR* Delims[] = { TEXT(","), TEXT(";"), TEXT(" ") };
		TArray<FString> Parts;
		Csv.ParseIntoArray(Parts, Delims, UE_ARRAY_COUNT(Delims), true);
		TSet<FString> Out;
		for (FString& Part : Parts)
		{
			Part.TrimStartAndEndInline();
			const FString Lower = Part.ToLower();
			if (KnownServices.Contains(Lower))
			{
				Out.Add(Lower);
			}
		}
		return Out;
	}
}

TArray<FString> UEFBBuildSettings::GetCompiledServiceNames()
{
	TArray<FString> Out;
#if defined(WITH_EFB_AUTH) && WITH_EFB_AUTH
	Out.Add(TEXT("Auth"));
#endif
#if defined(WITH_EFB_FIRESTORE) && WITH_EFB_FIRESTORE
	Out.Add(TEXT("Firestore"));
#endif
#if defined(WITH_EFB_DATABASE) && WITH_EFB_DATABASE
	Out.Add(TEXT("Database"));
#endif
#if defined(WITH_EFB_STORAGE) && WITH_EFB_STORAGE
	Out.Add(TEXT("Storage"));
#endif
#if defined(WITH_EFB_FUNCTIONS) && WITH_EFB_FUNCTIONS
	Out.Add(TEXT("Functions"));
#endif
#if defined(WITH_EFB_REMOTE_CONFIG) && WITH_EFB_REMOTE_CONFIG
	Out.Add(TEXT("RemoteConfig"));
#endif
#if defined(WITH_EFB_APP_CHECK) && WITH_EFB_APP_CHECK
	Out.Add(TEXT("AppCheck"));
#endif
#if defined(WITH_EFB_ANALYTICS) && WITH_EFB_ANALYTICS
	Out.Add(TEXT("Analytics"));
#endif
#if defined(WITH_EFB_MESSAGING) && WITH_EFB_MESSAGING
	Out.Add(TEXT("Messaging"));
#endif
#if defined(WITH_EFB_INSTALLATIONS) && WITH_EFB_INSTALLATIONS
	Out.Add(TEXT("Installations"));
#endif
#if defined(WITH_EFB_CRASHLYTICS) && WITH_EFB_CRASHLYTICS
	Out.Add(TEXT("Crashlytics"));
#endif
	return Out;
}

TArray<FString> UEFBBuildSettings::FindRebuildMismatches() const
{
	TArray<FString> Mismatches;

	FString ConfiguredBackend = TEXT("Auto");
	FString ConfiguredServices = TEXT("Auth,Firestore,Database,Storage,Functions,RemoteConfig,AppCheck,Analytics,Messaging,Installations");
	bool bConfiguredCrashlytics = false;

#if UE_SERVER
	ConfiguredBackend = TEXT("Rest");
	bConfiguredCrashlytics = false;
#elif WITH_EDITOR
	ConfiguredBackend = EditorBackend;
	ConfiguredServices = EditorServices;
	bConfiguredCrashlytics = EditorCrashlytics;
#elif PLATFORM_WINDOWS
	ConfiguredBackend = Win64Backend;
	ConfiguredServices = Win64Services;
	bConfiguredCrashlytics = Win64Crashlytics;
#elif PLATFORM_MAC
	ConfiguredBackend = MacBackend;
	ConfiguredServices = MacServices;
	bConfiguredCrashlytics = MacCrashlytics;
#elif PLATFORM_LINUX
	ConfiguredBackend = TEXT("Rest");
	bConfiguredCrashlytics = false;
#elif PLATFORM_ANDROID
	ConfiguredBackend = AndroidBackend;
	ConfiguredServices = AndroidServices;
	bConfiguredCrashlytics = AndroidCrashlytics;
#elif PLATFORM_IOS
	ConfiguredBackend = IOSBackend;
	ConfiguredServices = IOSServices;
	bConfiguredCrashlytics = IOSCrashlytics;
#endif

	bool bExpectedNative = false;
#if !UE_SERVER && !PLATFORM_LINUX
	if (ConfiguredBackend.Equals(TEXT("Native"), ESearchCase::IgnoreCase))
	{
		bExpectedNative = true;
	}
	else if (ConfiguredBackend.Equals(TEXT("Rest"), ESearchCase::IgnoreCase))
	{
		bExpectedNative = false;
	}
	else
	{
#if !WITH_EDITOR && (PLATFORM_ANDROID || PLATFORM_IOS)
		bExpectedNative = true;
#else
		bExpectedNative = false;
#endif
	}
#endif

	if (bExpectedNative != EFBLog::IsDefaultBackendNative())
	{
		Mismatches.Add(FString::Printf(
			TEXT("Back end setting (%s) differs from compiled EFB_DEFAULT_BACKEND_NATIVE=%d; rebuild required."),
			*ConfiguredBackend, EFBLog::IsDefaultBackendNative() ? 1 : 0));
	}

#if WITH_EDITOR
	if (!bLinkSdkInEditor && !bExpectedNative && EFBLog::IsNativeSdkCompiledIn())
	{
		Mismatches.Add(TEXT("bLinkSdkInEditor is disabled in UEFBBuildSettings, but the editor binary has the native SDK linked; rebuild required."));
	}
#endif

	const TSet<FString> ExpectedSet = EFBBuildSettingsPrivate::ParseCsv(ConfiguredServices);
	TSet<FString> CompiledSet;
	bool bCompiledCrashlytics = false;
	for (const FString& Name : GetCompiledServiceNames())
	{
		if (Name.Equals(TEXT("Crashlytics"), ESearchCase::IgnoreCase))
		{
			bCompiledCrashlytics = true;
		}
		else
		{
			CompiledSet.Add(Name.ToLower());
		}
	}

	if (ExpectedSet.Num() != CompiledSet.Num() || ExpectedSet.Difference(CompiledSet).Num() > 0)
	{
		Mismatches.Add(TEXT("Enabled services in UEFBBuildSettings differ from compiled WITH_EFB_* switches; rebuild required."));
	}

	if (bConfiguredCrashlytics != bCompiledCrashlytics)
	{
		Mismatches.Add(FString::Printf(
			TEXT("Crashlytics build switch (%d) differs from compiled WITH_EFB_CRASHLYTICS=%d; rebuild required."),
			bConfiguredCrashlytics ? 1 : 0, bCompiledCrashlytics ? 1 : 0));
	}

	return Mismatches;
}
