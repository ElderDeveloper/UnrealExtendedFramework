// Copyright Moon Punch Games. All Rights Reserved.

#include "Settings/EFValidateControlsCommandlet.h"
#include "Settings/EFSettingsValidation.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Curves/CurveFloat.h"
#include "EnhancedActionKeyMapping.h"
#include "EnhancedInputDeveloperSettings.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Misc/PackageName.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/Settings/Examples/EFInputSettings.h"
#include "ModularSettings/Settings/InputBinding/EFInputTriggerBindingChord.h"
#include "Sound/SoundSubmix.h"
#include "Systems/Audio/EFAccessibilitySubmix.h"
#include "Systems/Audio/EFAudioMixProfile.h"
#include "Systems/Input/Modifiers/EFInputModifiers.h"

DEFINE_LOG_CATEGORY_STATIC(LogEFValidateControls, Log, All);

namespace EFValidateControls
{
	static bool IsControlRow(const UEFModularSettingsBase& Row)
	{
		if (Row.ConfigCategory == TEXT("Controls") || Row.ConfigCategory == TEXT("Audio") ||
			Row.IsA<UEFModularSettingsInput>() || Row.IsA<UEFControllerCurveSetting>() ||
			UEFAudioMixProfile::IsVolumeRow(&Row)) return true;
		// Projects can rename presentation categories without changing a setting's identity.
		return Row.SettingTag.MatchesTag(FGameplayTag::RequestGameplayTag(TEXT("Settings.Controls"), false)) ||
			Row.SettingTag.MatchesTag(FGameplayTag::RequestGameplayTag(TEXT("Settings.Audio"), false));
	}

	// One registry per scope. A Player row may intentionally shadow a Local row.
	static FString RegisterRow(EFSettingsValidation::FRows& Registered, UEFModularSettingsBase& Row, const TCHAR* Scope, bool bAll)
	{
		const FGameplayTag Tag = Row.SettingTag;
		if (!Tag.IsValid())
			return bAll || IsControlRow(Row) ? FString::Printf(TEXT("Missing %s setting tag."), Scope) : FString();

		const auto Previous = Registered.FindRef(Tag);
		// Runtime uses the last registered row, including for the mix profile check.
		Registered.Add(Tag, &Row);
		if (!Previous || !(bAll || IsControlRow(Row) || IsControlRow(*Previous))) return {};
		return FString::Printf(TEXT("%s tag %s already registered by %s"), Scope, *Tag.ToString(), *Previous->GetPathName());
	}

	static bool IsScanRoot(const FString& Root)
	{
		// Long package names include a leaf. Append a dummy leaf so "/Game" itself is valid.
		return Root.Len() > 1 && Root.StartsWith(TEXT("/")) && !Root.Contains(TEXT("//")) && !Root.Contains(TEXT(".")) &&
			FPackageName::IsValidLongPackageName(Root / TEXT("EFScan"), true);
	}
}

UEFValidateControlsCommandlet::UEFValidateControlsCommandlet(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
	IsClient = IsServer = false;
	IsEditor = LogToConsole = true;
}

UEFValidateSettingsCommandlet::UEFValidateSettingsCommandlet(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
}

int32 UEFValidateSettingsCommandlet::Main(const FString& Params)
{
	return Super::Main(Params + TEXT(" -AllSettings"));
}

int32 UEFValidateControlsCommandlet::Main(const FString& Params)
{
	FString Root = TEXT("/Game");
	FParse::Value(*Params, TEXT("Root="), Root);
	Root.RemoveFromEnd(TEXT("/"));
	if (!EFValidateControls::IsScanRoot(Root))
	{
		UE_LOG(LogEFValidateControls, Error, TEXT("Expected a mounted content path for Root. Received '%s'."), *Root);
		return 2;
	}
	int32 Errors = 0;
	auto Error = [&Errors](const UObject* Object, const FString& Problem)
	{
		++Errors;
		UE_LOG(LogEFValidateControls, Error, TEXT("%s  %s"), *GetPathNameSafe(Object), *Problem);
	};

	const bool bAll = FParse::Param(*Params, TEXT("AllSettings"));
	const bool bRequireLocalization = FParse::Param(*Params, TEXT("RequireLocalization"));
	auto MissingText = [&](const UObject* Object, const FString& Problem)
	{
		if (bRequireLocalization) Error(Object, Problem);
		else UE_LOG(LogEFValidateControls, Warning, TEXT("%s  %s"), *GetPathNameSafe(Object), *Problem);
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
	TMap<FGameplayTag, TObjectPtr<UEFModularSettingsBase>> LocalRows;
	auto InspectContainers = [&](const TArray<TSoftObjectPtr<UEFModularSettingsContainer>>& Containers, const TCHAR* Scope, bool bLocal)
	{
		TMap<FGameplayTag, TObjectPtr<UEFModularSettingsBase>> Registered;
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
				const FString Issue = EFValidateControls::RegisterRow(Registered, *Row, Scope, bAll);
				if (!Issue.IsEmpty()) Error(Row.Get(), Issue);
				if (!bAll && !EFValidateControls::IsControlRow(*Row)) continue;
				++Rows;
				if (bAll) EFSettingsValidation::CheckRow(*Row, Error, MissingText);
				else if (const auto* Float = Cast<UEFModularSettingsFloat>(Row.Get()))
				{
					if (!FMath::IsWithinInclusive(Float->DefaultValue, Float->Min, Float->Max))
						Error(Float, TEXT("Default is outside its slider range."));
				}
				if (const auto* Curve = Cast<UEFControllerCurveSetting>(Row.Get()))
				{
					if (!Curve->Values.Contains(Curve->DefaultValue) ||
						(Curve->DefaultValue != TEXT("Linear") && Curve->DefaultValue != TEXT("Exponential") && Curve->DefaultValue != TEXT("Custom")))
						Error(Curve, TEXT("The default response curve must be an offered curve type."));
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
						if (Names.Num() != 1 || Names.Contains(NAME_None)) Error(Key, TEXT("Cannot identify one player-mappable row for this action."));
					}
				}
			}
		}
		if (bLocal) LocalRows = MoveTemp(Registered);
	};
	InspectContainers(Project->LocalSettingsContainers, TEXT("Local"), true);
	InspectContainers(Project->PlayerSettingsContainers, TEXT("Player"), false);
	InspectContainers(Project->WorldSettingsContainers, TEXT("World"), false);
	if (bAll && Project->bApplyDeviceRules) EFSettingsValidation::CheckProfiles(LocalRows, Error);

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
		if (Candidate == Profile) Candidate->FindInstallIssues(LocalRows, Issues);
		else Candidate->FindIssues(Issues);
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
					// Stages can intentionally compose, e.g. before and after a swizzle.
					if (Stages.Contains(Stage->GetClass()))
						UE_LOG(LogEFValidateControls, Warning, TEXT("%s repeats %s on %s. Check the modifier order."),
							*Context->GetPathName(), *Stage->GetClass()->GetName(), *Mapping.Action->GetName());
					Stages.Add(Stage->GetClass());
					if (Mapping.Action->ValueType == EInputActionValueType::Boolean)
						Error(Context, TEXT("An axis modifier has no effect on ") + Mapping.Action->GetName());
				}
			};
			InspectStages(Mapping.Modifiers);
			InspectStages(Mapping.Action->Modifiers);
			for (const auto& Trigger : Mapping.Action->Triggers)
				if (Trigger && Trigger->IsA<UEFInputTriggerBindingChord>())
					Error(Context, TEXT("Place Extended Binding Chord on the mapping for ") + Mapping.Action->GetName());
			int32 ChordCount = 0;
			for (const auto& Trigger : Mapping.Triggers)
			{
				const auto* Gate = Cast<UEFInputTriggerBindingChord>(Trigger.Get());
				if (!Gate) continue;
				if (++ChordCount > 1) Error(Context, TEXT("Multiple binding chord gates on ") + Mapping.Action->GetName());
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

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFControlsEditorValidationTest, "UnrealExtendedFramework.Input.EditorValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFControlsEditorValidationTest::RunTest(const FString&)
{
	using namespace EFValidateControls;
	TestTrue(TEXT("Project content root"), IsScanRoot(TEXT("/Game")));
	TestTrue(TEXT("Nested scan path"), IsScanRoot(TEXT("/Game/Settings")));
	TestFalse(TEXT("Relative root"), IsScanRoot(TEXT("Game/Settings")));
	TestFalse(TEXT("Parent traversal"), IsScanRoot(TEXT("/Game/../Elsewhere")));
	TestFalse(TEXT("Unmounted root"), IsScanRoot(TEXT("/EFMissingMountForTest")));
	auto* Row = NewObject<UEFModularSettingsFloat>();
	Row->ConfigCategory = TEXT("CustomTab");
	Row->SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Audio.MuteWhenUnfocused"));
	TestTrue(TEXT("Tag checked even after category rename"), IsControlRow(*Row));
	Row->SettingTag = FGameplayTag();
	TestFalse(TEXT("Unrelated settings ignored"), IsControlRow(*Row));
	EFSettingsValidation::FRows Local, Player;
	TestFalse(TEXT("Full validation catches an untagged custom row"), RegisterRow(Local, *Row, TEXT("Local"), true).IsEmpty());
	Row->SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Audio.MuteWhenUnfocused"));
	auto* Other = NewObject<UEFModularSettingsFloat>();
	Other->SettingTag = Row->SettingTag;
	TestTrue(TEXT("First local definition"), RegisterRow(Local, *Row, TEXT("Local"), true).IsEmpty());
	TestTrue(TEXT("Tag can exist in a separate player scope"), RegisterRow(Player, *Other, TEXT("Player"), true).IsEmpty());
	TestTrue(TEXT("Collision identifies previous definition"), RegisterRow(Local, *Other, TEXT("Local"), true).Contains(Row->GetPathName()));
	TestTrue(TEXT("Resolution matches runtime order"), Local.FindRef(Row->SettingTag).Get() == Other);
	return true;
}
#endif
