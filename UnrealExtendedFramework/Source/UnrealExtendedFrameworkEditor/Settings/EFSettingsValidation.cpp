// Copyright Moon Punch Games. All Rights Reserved.

#include "Settings/EFSettingsValidation.h"

#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"
#include "Misc/ConfigCacheIni.h"
#if __has_include("Misc/StringOutputDevice.h")
#include "Misc/StringOutputDevice.h"
#endif
#include "ModularSettings/Device/EFModularSettingsDeviceRules.h"
#include "ModularSettings/Settings/EFModularSettingsBase.h"
#include "ModularSettings/Settings/Examples/EFAudioSettings.h"
#include "UObject/UnrealType.h"

namespace EFSettingsValidation
{
	static bool HasFixedOptions(const UEFModularSettingsMultiSelect& List)
	{
		// Resolutions, monitors, audio endpoints and player inventories can be empty or
		// seeded with a placeholder. The authoring machine cannot determine their IDs.
		return !List.Values.IsEmpty() && !List.bRefreshBeforeApply && List.IsPersisted()
			&& !List.IsA<UEFModularAudioDeviceSettingBase>();
	}

	static bool HasLabel(const FText& Text)
	{
		if (!Text.IsFromStringTable()) return !Text.IsEmptyOrWhitespace();
		FName Id;
		FTextKey Key;
		if (!FTextInspector::GetTableIdAndKey(Text, Id, Key)) return false;
		const auto Table = FStringTableRegistry::Get().FindStringTable(Id);
		return Table.IsValid() && Table->FindEntry(Key).IsValid() && !Text.IsEmptyOrWhitespace();
	}

	void CheckRow(const UEFModularSettingsBase& Row, FReport Error, FReport MissingText)
	{
		if (!HasLabel(Row.DisplayName))
			MissingText(&Row, TEXT("Display name is blank or its string table entry is unavailable."));
		for (TFieldIterator<FSoftObjectProperty> It(Row.GetClass()); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated | CPF_EditorOnly)) continue;
			FSoftObjectPtr Ref = *It->ContainerPtrToValuePtr<FSoftObjectPtr>(&Row);
			if (!Ref.IsNull() && !Ref.LoadSynchronous())
				Error(&Row, It->GetName() + TEXT(" cannot resolve ") + Ref.ToSoftObjectPath().ToString());
		}
		if (const auto* Number = Cast<UEFModularSettingsFloat>(&Row))
		{
			if (!FMath::IsFinite(Number->Min) || !FMath::IsFinite(Number->Max) || Number->Min > Number->Max ||
				!FMath::IsFinite(Number->DisplayMin) || !FMath::IsFinite(Number->DisplayMax) || Number->DisplayMin > Number->DisplayMax)
				Error(&Row, TEXT("Invalid slider range. Check the authored and display bounds."));
			else if (!FMath::IsFinite(Number->DefaultValue) || !FMath::IsWithinInclusive(Number->DefaultValue, Number->Min, Number->Max))
				Error(&Row, TEXT("Default is outside its slider range."));
		}
		const auto* List = Cast<UEFModularSettingsMultiSelect>(&Row);
		if (!List || !HasFixedOptions(*List)) return;
		if (!List->DefaultValue.IsEmpty() && !List->IsKnownValue(List->DefaultValue))
			Error(&Row, TEXT("Unknown default option ") + List->DefaultValue);
		if (List->DisplayNames.Num() != List->Values.Num())
			MissingText(&Row, TEXT("Some options lack labels or have extra labels."));
		TSet<FString> Seen;
		for (int32 Index = 0; Index < List->Values.Num(); ++Index)
		{
			const FString& Id = List->Values[Index];
			if (Seen.Contains(Id.ToLower())) Error(&Row, TEXT("Repeated option ID ") + Id);
			Seen.Add(Id.ToLower());
			if (List->DisplayNames.IsValidIndex(Index) && !HasLabel(List->DisplayNames[Index]))
				MissingText(&Row, TEXT("Blank label or missing string table entry for ") + Id);
		}
	}

	static FString RuleIssue(const FEFModularSettingDeviceRule& Rule, const UEFModularSettingsBase* Row)
	{
		const auto* Number = Cast<UEFModularSettingsFloat>(Row);
		if (!Rule.Min.IsEmpty() || !Rule.Max.IsEmpty() || Number)
		{
			if (Row && !Number) return TEXT("Range on a non-numeric setting.");
			if ((!Rule.Min.IsEmpty() && !Rule.Min.IsNumeric()) || (!Rule.Max.IsEmpty() && !Rule.Max.IsNumeric()))
				return TEXT("Non-numeric range.");
			const float Low = Rule.Min.IsEmpty() ? -MAX_flt : FCString::Atof(*Rule.Min);
			const float High = Rule.Max.IsEmpty() ? MAX_flt : FCString::Atof(*Rule.Max);
			if (!FMath::IsFinite(Low) || !FMath::IsFinite(High) || Low > High ||
				(Number && (High < Number->Min || Low > Number->Max)))
				return TEXT("Device range is inverted or disjoint from the authored range.");
			if (Number && !Rule.Default.IsEmpty() && (!Rule.Default.IsNumeric() ||
				!FMath::IsWithinInclusive(FCString::Atof(*Rule.Default), FMath::Max(Low, Number->Min), FMath::Min(High, Number->Max))))
				return TEXT("Default falls outside the effective range.");
		}
		const auto* List = Cast<UEFModularSettingsMultiSelect>(Row);
		if (Row && !List && (!Rule.AllowedOptions.IsEmpty() || !Rule.HiddenOptions.IsEmpty()))
			return TEXT("Option mask on a setting without choices.");
		auto Offered = [&Rule](const FString& Option)
		{
			auto Matches = [&Option](const FString& Id) { return Id.Equals(Option, ESearchCase::IgnoreCase); };
			return (Rule.AllowedOptions.IsEmpty() || Rule.AllowedOptions.ContainsByPredicate(Matches)) &&
				!Rule.HiddenOptions.ContainsByPredicate(Matches);
		};
		if (!Rule.Default.IsEmpty() && !Offered(Rule.Default))
			return TEXT("Device rule excludes its own default.");
		if (List && HasFixedOptions(*List))
		{
			if (!List->Values.ContainsByPredicate(Offered)) return TEXT("The rule hides every option.");
			for (const FString& Id : Rule.AllowedOptions)
				if (!List->IsKnownValue(Id)) return TEXT("Unknown allowed option.");
			for (const FString& Id : Rule.HiddenOptions)
				if (!List->IsKnownValue(Id)) return TEXT("Unknown hidden option.");
		}
		if (Row && !Rule.Default.IsEmpty() && (!List || HasFixedOptions(*List)) && !Row->IsKnownValue(Rule.Default))
			return TEXT("Unknown device default.");
		return {};
	}

	template<typename T>
	static bool ReadRule(const FString& Line, T& Out)
	{
		FStringOutputDevice Errors;
		UScriptStruct* Type = T::StaticStruct();
		return Type->ImportText(*Line, &Out, nullptr, PPF_None, &Errors, Type->GetName()) && Errors.IsEmpty();
	}

	static bool InvalidHardwareRule(const FEFModularSettingHardwareRule& Rule)
	{
		auto Invalid = [](auto Low, auto High) { return Low < 0 || High < 0 || (High > 0 && Low >= High); };
		return Invalid(Rule.VideoMemoryAtLeastMB, Rule.VideoMemoryBelowMB)
			|| Invalid(Rule.SystemMemoryAtLeastGB, Rule.SystemMemoryBelowGB)
			|| Invalid(Rule.DisplayMegapixelsAtLeast, Rule.DisplayMegapixelsBelow)
			|| (Rule.GPUName.IsEmpty() && !Rule.VideoMemoryAtLeastMB && !Rule.VideoMemoryBelowMB &&
				!Rule.SystemMemoryAtLeastGB && !Rule.SystemMemoryBelowGB &&
				!Rule.DisplayMegapixelsAtLeast && !Rule.DisplayMegapixelsBelow);
	}

	void CheckProfiles(const FRows& Local, FReport Error)
	{
		if (!GConfig) return;
		TArray<FString> Sections;
		GConfig->GetSectionNames(GDeviceProfilesIni, Sections);
		for (const FString& Section : Sections)
		{
			if (!Section.EndsWith(TEXT(" ModularSettingsDeviceRules"))) continue;
			// Later sections may intentionally override a parent's entire rule.
			TSet<FGameplayTag> Seen;
			TArray<FString> Lines;
			const FString Prefix = TEXT("[") + Section + TEXT("] ");
			GConfig->GetArray(*Section, TEXT("Rules"), Lines, GDeviceProfilesIni);
			for (const FString& Line : Lines)
			{
				FEFModularSettingDeviceRule Rule;
				if (!ReadRule(Line, Rule) || Rule.Setting.IsNone())
				{
					Error(nullptr, Prefix + TEXT("Malformed rule ") + Line);
					continue;
				}
				const auto Tag = FGameplayTag::RequestGameplayTag(Rule.Setting, false);
				if (!Tag.IsValid()) { Error(nullptr, Prefix + TEXT("Unknown tag ") + Rule.Setting.ToString()); continue; }
				const UEFModularSettingsBase* Row = Local.FindRef(Tag).Get();
				if (Seen.Contains(Tag)) Error(Row, Prefix + TEXT("Repeated rule for ") + Tag.ToString());
				Seen.Add(Tag);
				const FString Issue = RuleIssue(Rule, Row);
				if (!Issue.IsEmpty()) Error(Row, Prefix + Tag.ToString() + TEXT("  ") + Issue);
			}
			Lines.Reset();
			GConfig->GetArray(*Section, TEXT("HardwareRules"), Lines, GDeviceProfilesIni);
			for (const FString& Line : Lines)
			{
				FEFModularSettingHardwareRule Rule;
				if (!ReadRule(Line, Rule) || InvalidHardwareRule(Rule))
					Error(nullptr, Prefix + TEXT("Malformed or unsatisfiable hardware rule ") + Line);
				else if (Rule.Apply.IsNone() || !Sections.Contains(EFDeviceRules::MakeSectionName(Rule.Apply.ToString())))
					Error(nullptr, Prefix + TEXT("Unknown hardware rule target ") + Rule.Apply.ToString());
			}
		}
	}
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsEditorValidationTest, "UnrealExtendedFramework.ModularSettings.EditorValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFSettingsEditorValidationTest::RunTest(const FString&)
{
	using namespace EFSettingsValidation;
	int32 Errors = 0, Labels = 0;
	auto Check = [&](const UEFModularSettingsBase& Row)
	{
		Errors = Labels = 0;
		CheckRow(Row, [&](const UObject*, const FString&) { ++Errors; }, [&](const UObject*, const FString&) { ++Labels; });
	};
	auto* Slider = NewObject<UEFModularSettingsFloat>();
	Slider->Min = 5.f;
	Slider->Max = 1.f;
	Check(*Slider);
	TestEqual(TEXT("Inverted range"), Errors, 1);
	Slider->Min = 0.f;
	Slider->DefaultValue = 1.5f;
	Check(*Slider);
	TestEqual(TEXT("Default outside range"), Errors, 1);

	auto* List = NewObject<UEFModularSettingsMultiSelect>();
	List->Values = { TEXT("One"), TEXT("Two") };
	List->DefaultValue = TEXT("Absent");
	Check(*List);
	TestEqual(TEXT("Unknown authored choice"), Errors, 1);
	TestTrue(TEXT("Unlabelled choices"), Labels > 0);
	FEFModularSettingDeviceRule Mask;
	Mask.HiddenOptions = { TEXT("ONE"), TEXT("Two") };
	TestFalse(TEXT("Every static choice excluded"), RuleIssue(Mask, List).IsEmpty());
	List->bRefreshBeforeApply = true;
	Check(*List);
	TestEqual(TEXT("Runtime IDs are not validated against a placeholder list"), Errors, 0);
	TestTrue(TEXT("Runtime choices can still arrive"), RuleIssue(Mask, List).IsEmpty());
	Mask.Default = TEXT("One");
	TestFalse(TEXT("A device rule may not hide its own default"), RuleIssue(Mask, List).IsEmpty());

	FEFModularSettingHardwareRule Hardware;
	Hardware.VideoMemoryAtLeastMB = 4096;
	Hardware.VideoMemoryBelowMB = 4096;
	TestTrue(TEXT("Empty hardware interval"), InvalidHardwareRule(Hardware));
	Hardware.VideoMemoryBelowMB = 8192;
	TestFalse(TEXT("A valid interval"), InvalidHardwareRule(Hardware));
	return true;
}
#endif
