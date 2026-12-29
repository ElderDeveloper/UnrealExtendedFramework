// Copyright Moon Punch Games. All Rights Reserved.

#include "EFValidateTransitionsCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Systems/Loading/Data/EFLoadingTransition.h"
#include "Systems/Loading/Data/EFTransitionValidation.h"

DEFINE_LOG_CATEGORY_STATIC(LogEFValidateTransitions, Log, All);

UEFValidateTransitionsCommandlet::UEFValidateTransitionsCommandlet(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UEFValidateTransitionsCommandlet::Main(const FString& Params)
{
#if WITH_EDITOR
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.SearchAllAssets(true);
	FARFilter Filter;
	Filter.ClassPaths.Add(UEFLoadingTransitionProfile::StaticClass()->GetClassPathName());
	Filter.bRecursiveClasses = true;
	TArray<FAssetData> Assets;
	Registry.GetAssets(Filter, Assets);
	if (Assets.IsEmpty() && FParse::Param(*Params, TEXT("RequireProfiles")))
	{
		UE_LOG(LogEFValidateTransitions, Error, TEXT("The project contains no loading transition profiles."));
		return 2;
	}
	int32 Errors = 0;
	for (const FAssetData& Data : Assets)
	{
		const auto* Profile = Cast<UEFLoadingTransitionProfile>(Data.GetAsset());
		if (!Profile)
		{
			++Errors;
			UE_LOG(LogEFValidateTransitions, Error, TEXT("Cannot load %s"), *Data.PackageName.ToString());
			continue;
		}
		for (const FText& Issue : EFTransitionValidation::Check(*Profile))
		{
			++Errors;
			UE_LOG(LogEFValidateTransitions, Error, TEXT("%s  %s"), *Data.PackageName.ToString(), *Issue.ToString());
		}
	}
	UE_LOG(LogEFValidateTransitions, Display, TEXT("Checked %d loading profiles, %d errors."), Assets.Num(), Errors);
	return Errors > 0 ? 1 : 0;
#else
	return 2;
#endif
}
