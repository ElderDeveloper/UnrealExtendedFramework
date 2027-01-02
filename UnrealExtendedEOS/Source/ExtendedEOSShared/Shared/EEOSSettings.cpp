// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EEOSSettings.h"
#include "EEOSLog.h"
#include "Misc/ConfigCacheIni.h"

UEEOSSettings::UEEOSSettings()
{
}

void UEEOSSettings::PostInitProperties()
{
	// Super loads the config for the CDO of a config class — read bEnableVerboseLogging only
	// after it has run, or the ini value is not in yet.
	Super::PostInitProperties();
	ApplyLogVerbosity();

#if WITH_EDITOR
	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		const TArray<FString> Leftovers = FindLeftoverCredentials();
		if (!Leftovers.IsEmpty())
		{
			UE_LOG(LogExtendedEOS, Warning, TEXT("DefaultGame.ini still has %s in the section [%s]. Nothing reads them there, and the file ships with the game, so delete these lines. EOS takes its credentials from Project Settings > Plugins > Online Subsystem EOS."),
				*FString::Join(Leftovers, TEXT(", ")), *GetClass()->GetPathName());
		}
	}
#endif
}

#if WITH_EDITOR
TArray<FString> UEEOSSettings::FindLeftoverCredentials()
{
	TArray<FString> Leftovers;
	for (const TCHAR* Key : { TEXT("ProductId"), TEXT("SandboxId"), TEXT("DeploymentId"), TEXT("ClientId"), TEXT("ClientSecret"), TEXT("EncryptionKey") })
	{
		FString Value;
		if (GConfig && GConfig->GetString(*StaticClass()->GetPathName(), Key, Value, GGameIni) && !Value.IsEmpty())
		{
			Leftovers.Add(Key);
		}
	}
	return Leftovers;
}

void UEEOSSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	ApplyLogVerbosity();
}
#endif

void UEEOSSettings::ApplyLogVerbosity() const
{
	// With logging compiled out (Shipping's default) the category has no verbosity to set.
#if !NO_LOGGING
	// LogExtendedEOS is declared DefaultVerbosity=Log / CompileTimeVerbosity=All, so Verbose
	// output is compiled in on every configuration but suppressed until raised here. This
	// setting is the single owner of the category's runtime verbosity (see the property
	// comment) — it is pushed both ways so turning the toggle back off restores the default.
	ELogVerbosity::Type Target = bEnableVerboseLogging || bEnableDetailedOperationLogging ? ELogVerbosity::Verbose : ELogVerbosity::Log;
	#if UE_BUILD_SHIPPING
	if (!bEnableShippingDiagnostics) Target = ELogVerbosity::NoLogging;
#endif
	if (LogExtendedEOS.GetVerbosity() != Target)
	{
		LogExtendedEOS.SetVerbosity(Target);
		UE_LOG(LogExtendedEOS, Log, TEXT("Extended EOS: LogExtendedEOS verbosity set to %s (Verbose=%d DetailedOperations=%d)"),
			ToString(Target), bEnableVerboseLogging, bEnableDetailedOperationLogging);
	}
#endif
}
