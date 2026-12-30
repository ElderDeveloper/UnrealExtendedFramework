// Copyright Moon Punch Games. All Rights Reserved.
#include "SEAStudio.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Widgets/Input/SButton.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioReportDefinitionTest, "UnrealExtendedAnalytics.Editor.ReportDefinitions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioReportDefinitionTest::RunTest(const FString&)
{
    using namespace ExtendedAnalytics;
    FConfigFile Local;
    FStudioReportDefinition Original;
    Original.Panel = EPanel::Progression;
    Original.bByName = Original.bTable = true;
    Original.Filters[0] = "sample-game";
    Original.Filters[1] = "A";
    Original.Filters[2] = "B";
    Original.Filters[11] = "level_started>level_failed[reason=fall]";
    Original.Filters[12] = "3000";
    Original.Save(Local, TEXT("playtest-1"));

    FStudioReportDefinition Read;
    TestTrue(TEXT("Load the named report"), Read.Load(Local, TEXT("playtest-1")));
    TestTrue(TEXT("All applied filters, ordered steps and time limit round-trip"), Read.Filters == Original.Filters);
    TestTrue(TEXT("Restore the panel, presentation and sort"), Read.Panel == Original.Panel && Read.bByName && Read.bTable);
    TestFalse(TEXT("Do not reuse another report for a missing name"), Read.Load(Local, TEXT("missing")));

    const TCHAR* Legacy = TEXT("ExtendedAnalytics.Studio.Preset1.old");
    Local.SetString(Legacy, TEXT("0"), TEXT("second-project"));
    TestTrue(TEXT("Read older filters without view keys"), Read.Load(Local, TEXT("old")));
    TestTrue(TEXT("Keep presentation but clear unrelated filters"), Read.Filters[0] == "second-project" &&
        Read.Filters[11].empty() && Read.Panel == EPanel::Progression && Read.bTable);
    Local.SetString(Legacy, TEXT("Panel"), TEXT("invalid"));
    TestFalse(TEXT("Reject an unknown report before indexing a table"), Read.Load(Local, TEXT("old")));
    return true;
}

namespace ExtendedAnalytics
{
    struct FStudioReportTest
    {
        static void Check(FAutomationTestBase& Test)
        {
            const auto Loader = MakeShared<FStudioLoader>();
            const auto Widget = SNew(SAnalyticsStudio, Loader);
            auto Input = std::make_shared<FDataset>();
            Input->Snapshot.Windows.emplace_back().Events.emplace_back().Name = "level_started";
            auto View = std::make_shared<FDashboard>();
            View->Input = Input;
            View->Report.Events = 1;
            auto& Rows = View->Tables[static_cast<std::size_t>(EPanel::Progression)];
            Rows.push_back({std::string(220, 'z'), "1 of 2 resolved", .5, {0}, {}});
            for (int32 I = 0; I < SAnalyticsStudio::ReportPageSize; ++I)
                Rows.push_back({"same label", std::to_string(I), {}, {0}, {}});
            auto& Funnel = View->Tables[static_cast<std::size_t>(EPanel::Funnels)];
            Funnel = {Rows.front(), Rows.back()};
            Widget->Install(View);
            Widget->bByName = true;
            const auto Geometry = FGeometry::MakeRoot(FVector2f(320.f, 450.f), FSlateLayoutTransform(2.f));
            const FModifierKeysState Alt(false, false, false, false, true, false, false, false, false);
            const auto Shortcut = [&](FKey Key)
            {
                return Widget->OnKeyDown(Geometry, FKeyEvent(Key, Alt, uint32(0), false, 0, 0));
            };
            Test.TestTrue(TEXT("Alt+3 selects Progression and requests row focus"),
                Shortcut(EKeys::Three).ShouldSetUserFocus() && Widget->Panel == EPanel::Progression);
            if (Test.TestEqual(TEXT("One page of accessible rows"), Widget->ReportIndices.Num(), 24))
            {
                Test.TestTrue(TEXT("Tied names preserve model order"),
                    Widget->ReportIndices[0] == 1 && Widget->ReportIndices.Last() == 24);
            }
            Widget->ChangePage(1);
            if (Test.TestEqual(TEXT("Last page contains the long label"), Widget->ReportIndices.Num(), 1))
            {
                Test.TestEqual(TEXT("Sorted row retains the source index"), Widget->ReportIndices[0], 0);
                Test.TestTrue(TEXT("Report rows support keyboard activation"), Widget->ReportButtons[0]->SupportsKeyboardFocus());
#if WITH_ACCESSIBILITY
                const auto Readable = Widget->ReportButtons[0]->GetAccessibleText().ToString();
                Test.TestTrue(TEXT("Spoken row includes the full label, values and window count"),
                    Readable.Contains(FString::ChrN(220, 'z')) && Readable.Contains(TEXT("1 of 2 resolved")) &&
                    Readable.Contains(TEXT("1 window")));
#endif
                Widget->SetDrill(EPanel::Progression, Widget->ReportIndices[0]);
                Test.TestTrue(TEXT("Drill opens the contributing window"), Widget->Panel == EPanel::Sessions &&
                    Widget->WindowRows.Num() == 1);
                Test.TestTrue(TEXT("Alt+Left returns to the same page and focuses its row"),
                    Shortcut(EKeys::Left).ShouldSetUserFocus() && Widget->Panel == EPanel::Progression && Widget->TablePage == 1);
            }
            Shortcut(EKeys::Four);
            Test.TestTrue(TEXT("Name sorting cannot reorder funnel steps"),
                Widget->ReportIndices.Num() == 2 && Widget->ReportIndices[0] == 0);

            for (const float Scale : {1.f, 2.f})
            {
                const FStudioReportLayout Narrow(FGeometry::MakeRoot(FVector2f(320, 450), FSlateLayoutTransform(Scale)));
                const FStudioReportLayout Wide(FGeometry::MakeRoot(FVector2f(1200, 800), FSlateLayoutTransform(Scale)));
                Test.TestTrue(TEXT("Narrow docks reserve the report area and stack labels"),
                    Narrow.bStacked && Narrow.bSinglePane && Narrow.ControlsHeight < 225.f);
                Test.TestTrue(TEXT("Wide docks retain the three-pane view"), !Wide.bSinglePane && !Wide.bStacked);
                Widget->SlatePrepass(Scale);
                Test.TestTrue(TEXT("Finite Slate layout"), !Widget->GetDesiredSize().ContainsNaN());
            }
            Widget->Close();
            Loader->Shutdown();
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioReportLayoutTest, "UnrealExtendedAnalytics.Editor.ReportLayout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioReportLayoutTest::RunTest(const FString&)
{
    if (!TestTrue(TEXT("Run in the Slate editor"), FSlateApplication::IsInitialized())) return false;
    ExtendedAnalytics::FStudioReportTest::Check(*this);
    return true;
}
#endif
