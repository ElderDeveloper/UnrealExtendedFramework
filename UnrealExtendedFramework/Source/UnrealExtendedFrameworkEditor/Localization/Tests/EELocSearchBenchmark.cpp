// Copyright Moon Punch Games. All Rights Reserved.
#include "Misc/AutomationTest.h"
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Localization/UI/SEELocalizationWorkbenchPanel.h"
#include "Misc/EngineVersion.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocSearchBenchmark, "ExtendedFramework.Localization.Performance.SearchAndSelect50k",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

bool FEELocSearchBenchmark::RunTest(const FString& Parameters)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Requires an editor with Slate initialized."));
		return true;
	}
	// No dashboard writes, provider calls or saved user preferences. Feed real panel methods synthetic rows.
	const auto Panel = SNew(SEELocalizationWorkbenchPanel).Isolated(true);
	auto& Session = *Panel->Session;
	Session.NativeCulture = TEXT("en");
	Session.ForeignCultures = {TEXT("tr"),TEXT("de"),TEXT("fr"),TEXT("ja"),TEXT("zh"),TEXT("ar"),TEXT("it"),TEXT("es")};
	Session.Generation = FGuid::NewGuid();
	Panel->SelectedCulture = TEXT("tr");
	Session.Entries.Reserve(50000);
	for (int32 Index = 0; Index < 50000; ++Index)
	{
		const auto Entry = MakeShared<FEELocEntry>();
		Entry->Generation = Session.Generation;
		Entry->TargetName = TEXT("Benchmark");
		Entry->Namespace = FString::Printf(TEXT("Quest%d"), Index % 32);
		Entry->Key = FString::Printf(TEXT("FindShard%05d"), Index);
		Entry->CachedIdentity = Entry->GetIdentity();
		Entry->SourceText = TEXT("Gather {Count} moon shards");
		for (const auto& Culture : Session.ForeignCultures)
		{
			auto& Cell = Entry->Translations.Add(Culture);
			Cell.Text = Culture + TEXT(" · ") + Entry->Key + TEXT(" · {Count}");
			Cell.State = EEELocEntryState::Translated;
		}
		Session.Members.Add(&*Entry);
		Session.Entries.Add(Entry);
	}
	TArray<double> Searches, Selections;
	for (int32 Step = -5; Step < 40; ++Step)
	{
		const double Begin = FPlatformTime::Seconds();
		Panel->FilterText = FString::Printf(TEXT("Shard%d"), (Step + 5) % 5);
		Panel->RefreshFilteredEntries(false);
		const double Filtered = FPlatformTime::Seconds();
		if (!TestEqual(TEXT("Search result count"), Panel->FilteredEntries.Num(), 10000)) return false;
		const auto Pick = Panel->FilteredEntries.Last();
		const double BeforeSelect = FPlatformTime::Seconds();
		Panel->EntryList->SetSelection(Pick);
		const auto Text = Panel->Editor->GetText().ToString();
		const double AfterSelect = FPlatformTime::Seconds();
		if (!TestEqual(TEXT("Visible translation buffer"), Text, Pick->Translations.FindChecked(Panel->SelectedCulture).Text)) return false;
		if (Step >= 0)
		{
			Searches.Add((Filtered - Begin) * 1000.);
			Selections.Add((AfterSelect - BeforeSelect) * 1000.);
		}
	}
	Searches.Sort();
	Selections.Sort();
	const int32 P95 = FMath::CeilToInt(0.95 * Searches.Num()) - 1;
	AddInfo(FString::Printf(TEXT("UE %s · %s · 50,000 x 8 · 5 warmups + 40 samples. Search p95 %.2f ms, selection-to-buffer p95 %.2f ms"),
		*FEngineVersion::Current().ToString(), *FPlatformMisc::GetCPUBrand(), Searches[P95], Selections[P95]));
	TestTrue(TEXT("Search p95 <= 150 ms"), Searches[P95] <= 150.);
	TestTrue(TEXT("Selection to editor text p95 <= 100 ms"), Selections[P95] <= 100.);
	return true;
}
#endif
