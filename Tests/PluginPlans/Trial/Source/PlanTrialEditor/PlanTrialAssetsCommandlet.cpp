// Copyright Moon Punch Games. All Rights Reserved.

#include "PlanTrialAssetsCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Systems/Loading/Data/EFLoadingTransition.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogPlanTrialAssets, Log, All);

namespace PlanTrialAssets
{
	bool EnsurePackage(const FString& Path, int32& Created, int32& Preserved)
	{
		const bool bMap = Path.StartsWith(TEXT("/Game/Maps/"));
		const FString File = FPackageName::LongPackageNameToFilename(Path,
			bMap ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension());
		const FString Name = FPackageName::GetShortName(Path);
		if (FPaths::FileExists(File))
		{
			UClass* Expected = bMap ? UWorld::StaticClass() : UEFLoadingTransitionProfile::StaticClass();
			if (!StaticLoadObject(Expected, nullptr, *(Path + TEXT(".") + Name)))
			{
				UE_LOG(LogPlanTrialAssets, Error, TEXT("Existing fixture is invalid. Preserved %s"), *File);
				return false;
			}
			++Preserved;
			return true;
		}
		if (FPackageName::DoesPackageExist(Path) || FindPackage(nullptr, *Path)
			|| !IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true))
		{
			UE_LOG(LogPlanTrialAssets, Error, TEXT("Package name unavailable or directory unwritable: %s"), *Path);
			return false;
		}

		UPackage* Package = CreatePackage(*Path);
		if (!Package)
		{
			return false;
		}
		UWorld* World = nullptr;
		ON_SCOPE_EXIT
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		};

		UObject* Asset = nullptr;
		if (bMap)
		{
			World = UWorld::CreateWorld(EWorldType::Inactive, false, FName(*Name), Package);
			if (!World)
			{
				return false;
			}
			World->SetFlags(RF_Public | RF_Standalone);
			Package->SetPackageFlags(PKG_ContainsMap);
			// Spaced starts also let a second local player join the empty level.
			for (const double Y : {-240.0, 240.0})
			{
				if (!World->SpawnActor<APlayerStart>(FVector(0.0, Y, 120.0), FRotator::ZeroRotator))
				{
					return false;
				}
			}
			Asset = World;
		}
		else
		{
			Asset = NewObject<UEFLoadingTransitionProfile>(Package, FName(*Name), RF_Public | RF_Standalone);
		}

		if (!Asset || FPaths::FileExists(File))
		{
			return false;
		}
		FAssetRegistryModule::AssetCreated(Asset);
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		if (!UPackage::SavePackage(Package, Asset, *File, Args))
		{
			return false;
		}
		++Created;
		return true;
	}
}

UPlanTrialAssetsCommandlet::UPlanTrialAssetsCommandlet(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
	IsEditor = true;
	IsClient = false;
	IsServer = false;
	LogToConsole = true;
}

int32 UPlanTrialAssetsCommandlet::Main(const FString& Params)
{
	if (FString(FApp::GetProjectName()) != TEXT("PlanTrial"))
	{
		UE_LOG(LogPlanTrialAssets, Error, TEXT("Run this commandlet only in the PlanTrial project."));
		return 2;
	}

	int32 Created = 0;
	int32 Preserved = 0;
	for (const TCHAR* Path : { TEXT("/Game/Maps/L_Menu"), TEXT("/Game/Maps/L_Harbor"),
		TEXT("/Game/Maps/L_DepotTest"), TEXT("/Game/Tests/DA_Loading") })
	{
		if (!PlanTrialAssets::EnsurePackage(Path, Created, Preserved))
		{
			UE_LOG(LogPlanTrialAssets, Error, TEXT("Could not prepare %s"), Path);
			return 1;
		}
	}
	UE_LOG(LogPlanTrialAssets, Display, TEXT("PlanTrialAssets complete. Created %d, preserved %d."), Created, Preserved);
	return 0;
}
