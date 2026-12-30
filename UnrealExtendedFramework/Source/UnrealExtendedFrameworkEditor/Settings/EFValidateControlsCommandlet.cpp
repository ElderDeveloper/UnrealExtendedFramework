// Copyright Moon Punch Games. All Rights Reserved.

#include "Settings/EFValidateControlsCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Curves/CurveFloat.h"
#include "EnhancedInputDeveloperSettings.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/Settings/Examples/EFInputSettings.h"
#include "ModularSettings/Settings/InputBinding/EFInputTriggerBindingChord.h"
#include "Sound/SoundSubmix.h"
#include "Systems/Audio/EFAccessibilitySubmix.h"
#include "Systems/Audio/EFAudioMixProfile.h"
#include "Systems/Input/Modifiers/EFInputModifiers.h"

DEFINE_LOG_CATEGORY_STATIC(LogEFValidateControls, Log, All);

UEFValidateControlsCommandlet::UEFValidateControlsCommandlet(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
	IsClient = IsServer = false;
	IsEditor = LogToConsole = true;
}

int32 UEFValidateControlsCommandlet::Main(const FString& Params)
{
	int32 Errors = 0;
	auto Error = [&Errors](const UObject* Object, const FString& Problem)
	{
		++Errors;
		UE_LOG(LogEFValidateControls, Error, TEXT("%s  %s"), *GetPathNameSafe(Object), *Problem);
	};

	const auto* Project = GetDefault<UEFModularProjectSettings>();
	const auto* Profile = Project->AudioMixProfile.LoadSynchronous();
	if (!Profile && (!Project->AudioMixProfile.IsNull() || FParse::Param(*Params, TEXT("RequireAudio"))))
		Error(Project, TEXT("Missing or unreadable AudioMixProfile."));
	bool bNeedsUserSettings = false;
	int32 Rows = 0, Modifiers = 0;
	TSet<const UInputMappingContext*> Contexts;
	TSet<const UEFAudioMixProfile*> Profiles;
	if (Profile) Profiles.Add(Profile);
	auto InspectContainers = [&](const TArray<TSoftObjectPtr<UEFModularSettingsContainer>>& Containers, bool bLocal)
	{
		TSet<FGameplayTag> Tags;
		for (const auto& Ref : Containers)
		{
			const auto* Container = Ref.LoadSynchronous();
			if (!Container)
			{
				Error(Project, TEXT("Unreadable settings container ") + Ref.ToString());
				continue;
			}
			for (const auto& Row : Container->Settings)
			{
				if (!Row) { Error(Container, TEXT("Null setting")); continue; }
				const auto Tag = Row->SettingTag;
				if (Row->ConfigCategory != TEXT("Audio") && Row->ConfigCategory != TEXT("Controls") &&
					!Row->IsA<UEFModularSettingsInput>()) continue;
				++Rows;
				if (!Tag.IsValid() || Tags.Contains(Tag)) Error(Row.Get(), TEXT("Invalid or repeated tag ") + Tag.ToString());
				Tags.Add(Tag);
				if (bLocal && Profile)
				{
					for (const auto& Channel : Profile->Channels)
						if (Tag == Channel.SettingTag && !UEFAudioMixProfile::IsVolumeRow(Row.Get()))
							Error(Row.Get(), TEXT("Tag collides with an audio channel."));
				}
				if (const auto* Float = Cast<UEFModularSettingsFloat>(Row.Get()))
				{
					if (!FMath::IsWithinInclusive(Float->DefaultValue, Float->Min, Float->Max))
						Error(Float, TEXT("Default is outside its slider range."));
				}
				if (const auto* Curve = Cast<UEFControllerCurveSetting>(Row.Get()))
				{
					if (Curve->DefaultValue == TEXT("Custom") && !Curve->CustomCurve)
						Error(Curve, TEXT("A Custom default requires an assigned float curve."));
				}
				if (const auto* Key = Cast<UEFModularSettingsInput>(Row.Get()))
				{
					bNeedsUserSettings = true;
					if (!Key->InputAction || !Key->DefaultKey.IsValid() || Key->BindingTarget.Slot == EPlayerMappableKeySlot::Unspecified)
						Error(Key, TEXT("A key row needs an action, valid default key and slot."));
					if (Key->MappingContext)
					{
						Contexts.Add(Key->MappingContext.Get());
						TSet<FName> Names;
						for (const auto& Mapping : Key->MappingContext->GetMappings())
							if (Mapping.Action == Key->InputAction && Mapping.IsPlayerMappable() &&
								(Key->BindingTarget.MappingName.IsNone() || Key->BindingTarget.MappingName == Mapping.GetMappingName()))
								Names.Add(Mapping.GetMappingName());
						if (Names.Num() != 1) Error(Key, TEXT("Cannot identify one player-mappable row for this action."));
					}
				}
			}
		}
	};
	InspectContainers(Project->LocalSettingsContainers, true);
	InspectContainers(Project->PlayerSettingsContainers, false);
	InspectContainers(Project->WorldSettingsContainers, false);

	FString Root = TEXT("/Game");
	FParse::Value(*Params, TEXT("Root="), Root);
	if (!Root.StartsWith(TEXT("/"))) { Error(Project, TEXT("Root must be a mounted content path.")); return 2; }
	auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.SearchAllAssets(true);
	FARFilter Filter;
	Filter.bRecursiveClasses = Filter.bRecursivePaths = true;
	Filter.ClassPaths.Add(UInputMappingContext::StaticClass()->GetClassPathName());
	Filter.ClassPaths.Add(UEFAudioMixProfile::StaticClass()->GetClassPathName());
	if (Profile && Profile->Accessibility) Filter.ClassPaths.Add(USoundSubmix::StaticClass()->GetClassPathName());
	Filter.PackagePaths.Add(FName(*Root));
	TArray<FAssetData> Assets;
	Registry.GetAssets(Filter, Assets);
	bool bPresetFound = false;
	for (const auto& Asset : Assets)
	{
		const auto* Object = Asset.GetAsset();
		if (const auto* Context = Cast<UInputMappingContext>(Object)) Contexts.Add(Context);
		else if (const auto* Candidate = Cast<UEFAudioMixProfile>(Object)) Profiles.Add(Candidate);
		else if (const auto* Bus = Cast<USoundSubmix>(Object))
		{
			if (Profile && Profile->Accessibility && Bus->SubmixEffectChain.Contains(Profile->Accessibility.Get()))
				bPresetFound = true;
		}
		else Error(Project, TEXT("Cannot load ") + Asset.PackageName.ToString());
	}
	if (Profile && Profile->Accessibility && !bPresetFound)
		Error(Profile, TEXT("No submix under the scan root contains the configured accessibility preset."));
	for (const auto* Candidate : Profiles)
	{
		TArray<FString> Issues;
		Candidate->FindIssues(Issues);
		for (const auto& Issue : Issues) Error(Candidate, Issue);
	}

	for (const auto* Context : Contexts)
	{
		for (const auto& Mapping : Context->GetMappings())
		{
			if (!Mapping.Action) { Error(Context, TEXT("Mapping has no action.")); continue; }
			TSet<const UClass*> Stages;
			auto InspectStages = [&](const auto& List)
			{
				for (const auto& Stage : List)
				{
					if (!Stage || !Stage->template IsA<UEFInputModifierBase>()) continue;
					++Modifiers;
					if (Stages.Contains(Stage->GetClass())) Error(Context, TEXT("Repeated modifier on ") + Mapping.Action->GetName());
					Stages.Add(Stage->GetClass());
					if (Mapping.Action->ValueType == EInputActionValueType::Boolean)
						Error(Context, TEXT("An axis modifier has no effect on ") + Mapping.Action->GetName());
				}
			};
			InspectStages(Mapping.Modifiers);
			InspectStages(Mapping.Action->Modifiers);
			for (const auto& Trigger : Mapping.Triggers)
			{
				const auto* Gate = Cast<UEFInputTriggerBindingChord>(Trigger.Get());
				if (!Gate) continue;
				bNeedsUserSettings = true;
				if (!Mapping.IsPlayerMappable() || Gate->Target.MappingName.IsNone() ||
					Gate->Target.MappingName != Mapping.GetMappingName() || !Gate->Target.ProfileId.IsEmpty() ||
					Gate->Target.Slot == EPlayerMappableKeySlot::Unspecified)
					Error(Context, TEXT("Invalid chord target on ") + Mapping.Action->GetName());
			}
		}
	}
	if (FParse::Param(*Params, TEXT("RequireInput")) && Modifiers == 0)
		Error(Project, TEXT("No Extended input modifiers were found."));
	if (bNeedsUserSettings && !GetDefault<UEnhancedInputDeveloperSettings>()->bEnableUserSettings)
		Error(Project, TEXT("Enable Enhanced Input user settings for player-mappable controls."));
	UE_LOG(LogEFValidateControls, Display, TEXT("Checked %d rows, %d contexts, %d modifier uses, %d audio profiles, %d errors."),
		Rows, Contexts.Num(), Modifiers, Profiles.Num(), Errors);
	return Errors == 0 ? 0 : 1;
}
