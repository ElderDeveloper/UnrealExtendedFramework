// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBSettings.h"

#include "EFBLog.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

UEFBSettings::UEFBSettings()
{
	Environments.Add(TEXT("Dev"), FEFBAppOptions());
	Environments.Add(TEXT("Prod"), FEFBAppOptions());
}

FString UEFBSettings::ResolveEnvironmentName() const
{
	if (EFBLog::IsDevFeaturesAllowed())
	{
		FString CmdEnv;
		if (FParse::Value(FCommandLine::Get(), TEXT("-FirebaseEnvironment="), CmdEnv) && !CmdEnv.IsEmpty())
		{
			return CmdEnv;
		}
		return DevelopmentEnvironment.IsEmpty() ? TEXT("Dev") : DevelopmentEnvironment;
	}
	return ShippingEnvironment.IsEmpty() ? TEXT("Prod") : ShippingEnvironment;
}

FEFBAppOptions UEFBSettings::ResolveAppOptions(FString* OutEnvironmentName) const
{
	const FString EnvName = ResolveEnvironmentName();
	if (OutEnvironmentName)
	{
		*OutEnvironmentName = EnvName;
	}

	if (const FEFBAppOptions* Found = Environments.Find(EnvName))
	{
		return *Found;
	}
	return FEFBAppOptions();
}

bool UEFBSettings::IsEmulatorModeActive() const
{
	if (!EFBLog::IsDevFeaturesAllowed())
	{
		return false;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("FirebaseUseEmulators")))
	{
		return true;
	}
	return bUseEmulators;
}
