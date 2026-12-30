// Copyright Moon Punch Games. All Rights Reserved.

#include "PlanTrialAssetsCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/World.h"
#include "EnhancedActionKeyMapping.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/FileManager.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/Settings/Examples/EFInputSettings.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Systems/Audio/EFAudioMixProfile.h"
#include "Systems/Input/Modifiers/EFInputModifiers.h"
#include "Systems/Loading/Data/EFLoadingTransition.h"
#include "Templates/Function.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogPlanTrialAssets, Log, All);

namespace PlanTrialAssets
{
	// Configure may initialize new assets. Preserved assets are only inspected.
	template<typename T = UEFLoadingTransitionProfile>
	bool EnsurePackage(const FString& Path, int32& Created, int32& Preserved,
		TFunction<bool(T&, bool)> Configure = nullptr)
	{
		const bool bMap = Path.StartsWith(TEXT("/Game/Maps/"));
		const FString File = FPackageName::LongPackageNameToFilename(Path,
			bMap ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension());
		const FString Name = FPackageName::GetShortName(Path);
		if (FPaths::FileExists(File))
		{
			UClass* Expected = bMap ? UWorld::StaticClass() : T::StaticClass();
			UObject* Existing = StaticLoadObject(Expected, nullptr, *(Path + TEXT(".") + Name));
			if (!Existing || (!bMap && Configure && !Configure(*CastChecked<T>(Existing), false)))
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
			T* NewAsset = NewObject<T>(Package, FName(*Name), RF_Public | RF_Standalone);
			if (!NewAsset || (Configure && !Configure(*NewAsset, true))) return false;
			Asset = NewAsset;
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

	bool EnsureControls(int32& Created, int32& Preserved)
	{
		// Save referenced objects first. All cross-package references point to public assets.
		UInputAction* Action = nullptr;
		if (!EnsurePackage<UInputAction>(TEXT("/Game/Controls/IA_Trial"), Created, Preserved,
			[&](UInputAction& Input, bool bNew)
			{
				if (bNew) Input.ValueType = EInputActionValueType::Axis2D;
				Action = &Input;
				return Input.ValueType == EInputActionValueType::Axis2D;
			})) return false;

		if (!EnsurePackage<UInputMappingContext>(TEXT("/Game/Controls/IMC_Trial"), Created, Preserved,
			[&](UInputMappingContext& Context, bool bNew)
			{
				auto HasMapping = [&](const FKey& Key, EEFInputSensitivitySource Source)
				{
					if (bNew)
					{
						auto* Modifier = NewObject<UEFInputModifierSensitivity>(&Context);
						Modifier->Source = Source;
						Context.MapKey(Action, Key).Modifiers.Add(Modifier);
					}
					for (const auto& Mapping : Context.GetMappings())
					{
						if (Mapping.Action.Get() != Action || Mapping.Key != Key) continue;
						for (const auto& Modifier : Mapping.Modifiers)
						{
							const auto* Gain = Cast<UEFInputModifierSensitivity>(Modifier.Get());
							if (Gain && Gain->Source == Source) return true;
						}
					}
					return false;
				};
				return HasMapping(EKeys::Mouse2D, EEFInputSensitivitySource::Mouse) &&
					HasMapping(EKeys::Gamepad_Right2D, EEFInputSensitivitySource::Controller);
			})) return false;

		USoundClass* ChannelClass = nullptr;
		if (!EnsurePackage<USoundClass>(TEXT("/Game/Controls/SC_Trial"), Created, Preserved,
			[&](USoundClass& SoundClass, bool)
			{
				ChannelClass = &SoundClass;
				return true;
			})) return false;

		USoundMix* Mix = nullptr;
		if (!EnsurePackage<USoundMix>(TEXT("/Game/Controls/Mix_Trial"), Created, Preserved,
			[&](USoundMix& SoundMix, bool bNew)
			{
				if (bNew) SoundMix.Duration = -1.f;
				Mix = &SoundMix;
				return SoundMix.Duration < 0.f;
			})) return false;

		if (!EnsurePackage<UEFAudioMixProfile>(TEXT("/Game/Controls/DA_TrialAudio"), Created, Preserved,
			[&](UEFAudioMixProfile& Profile, bool bNew)
			{
				const auto Master = FGameplayTag::RequestGameplayTag(TEXT("Settings.Audio.MasterVolume"), false);
				if (bNew)
				{
					Profile.Mix = Mix;
					Profile.Channels.Reset();
					auto& Channel = Profile.Channels.AddDefaulted_GetRef();
					Channel.SettingTag = Master;
					Channel.Label = FText::AsCultureInvariant(TEXT("Master"));
					Channel.SoundClass = ChannelClass;
				}
				return Master.IsValid() && Profile.Mix.Get() == Mix && Profile.Channels.Num() == 1 &&
					Profile.Channels[0].SettingTag == Master && Profile.Channels[0].SoundClass.Get() == ChannelClass;
			})) return false;

		return EnsurePackage<UEFModularSettingsContainer>(TEXT("/Game/Controls/DA_TrialSettings"), Created, Preserved,
			[](UEFModularSettingsContainer& Container, bool bNew)
			{
				if (bNew) Container.Settings.Add(NewObject<UEFControllerSensitivityXSetting>(&Container));
				return Container.Settings.Num() == 1 && Container.Settings[0] &&
					Container.Settings[0]->IsA<UEFControllerSensitivityXSetting>() && Container.Settings[0]->SettingTag.IsValid();
			});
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
	if (FParse::Param(*Params, TEXT("Controls")) && !PlanTrialAssets::EnsureControls(Created, Preserved))
	{
		UE_LOG(LogPlanTrialAssets, Error, TEXT("Could not prepare the input and audio fixtures under /Game/Controls."));
		return 1;
	}
	UE_LOG(LogPlanTrialAssets, Display, TEXT("PlanTrialAssets complete. Created %d, preserved %d."), Created, Preserved);
	return 0;
}
