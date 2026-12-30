// Copyright Moon Punch Games. All Rights Reserved.
#include "EAStudioLoader.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Analytics/EFAnalyticsTypes.h"
#include "Analytics/EFAnalyticsSettings.h"
#include "EAStudioSettings.h"
#include "Dom/JsonObject.h"
#include "ISettingsCategory.h"
#include "ISettingsContainer.h"
#include "ISettingsEditorModule.h"
#include "ISettingsModule.h"
#include "ISettingsSection.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "Model/EASessionImport.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioSettingsTest, "UnrealExtendedAnalytics.Editor.Settings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioSettingsTest::RunTest(const FString&)
{
    const auto* Studio = GetDefault<UEAStudioSettings>();
    const auto* Foundation = GetDefault<UEFAnalyticsSettings>();
    // Project Settings lazily discovers developer settings the first time a viewer opens.
    FModuleManager::LoadModuleChecked<ISettingsEditorModule>(TEXT("SettingsEditor")).UpdateSettings(true);
    auto& Registry = FModuleManager::LoadModuleChecked<ISettingsModule>(TEXT("Settings"));
    const auto Container = Registry.GetContainer(TEXT("Project"));
    if (!TestTrue(TEXT("Project settings registered"), Container.IsValid())) return false;
    const auto Category = Container->GetCategory(TEXT("Extended Framework"));
    if (!TestTrue(TEXT("Suite category registered"), Category.IsValid())) return false;
    const auto LocalPage = Category->GetSection(Studio->GetSectionName());
    const auto FoundationPage = Category->GetSection(Foundation->GetSectionName());
    if (!TestTrue(TEXT("Both pages visible"), LocalPage.IsValid() && FoundationPage.IsValid())) return false;
    TestTrue(TEXT("Different pages and titles"), LocalPage != FoundationPage &&
        !LocalPage->GetDisplayName().EqualTo(FoundationPage->GetDisplayName()));
    TestTrue(TEXT("Studio page edits local policy"), LocalPage->GetSettingsObject().Get() == Studio);
    TestTrue(TEXT("Foundation page edits analytics routing"), FoundationPage->GetSettingsObject().Get() == Foundation);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioBridgeTest, "UnrealExtendedAnalytics.Editor.FoundationFormat",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioBridgeTest::RunTest(const FString&)
{
    TestTrue(TEXT("Separate project settings pages"), GetDefault<UEAStudioSettings>()->GetSectionName() !=
        GetDefault<UEFAnalyticsSettings>()->GetSectionName());
    // Use the exact serializer and writer policy of FEFAnalyticsFileSink.
    FEFAnalyticsEvent Event;
    Event.Name = TEXT("level_started");
    Event.SessionId = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
    Event.TimestampUtc = FDateTime(2026, 12, 30, 10, 20, 34, 123);
    Event.UserId = TEXT("discard-me");
    Event.Sequence = 17;
    Event.Attributes = {{TEXT("project"), TEXT("playtest")}, {TEXT("level"), TEXT("dock")},
        {TEXT("attempt_id"), TEXT("a")}, {TEXT("note"), TEXT("also-discard")}};
    FString Line;
    auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Line);
    if (!TestTrue(TEXT("Serialize Foundation event"), FJsonSerializer::Serialize(Event.ToJson(), Writer))) return false;
    ExtendedAnalytics::FSessionImport Import({});
    TestTrue(TEXT("Read sealed line"), Import.Feed(TCHAR_TO_UTF8(*Line)));
    const auto Data = Import.Finish(true);
    if (!TestTrue(TEXT("One legacy window"), Data.Windows.size() == 1 && Data.Accepted == 1)) return false;
    const auto& Window = Data.Windows.front();
    const auto& Parsed = Window.Events.front();
    TestTrue(TEXT("User and custom field omitted"), Data.IgnoredFields == 2 && Parsed.Attributes.size() == 2);
    TestTrue(TEXT("Legacy identity"), Window.bLegacy && Window.ProjectId == "playtest" &&
        Window.SessionId == TCHAR_TO_UTF8(*Event.SessionId) && Parsed.Sequence == 17);
    TestTrue(TEXT("Interrupted recording"), Window.Unfinished == 1 && Window.Failed == 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioLoaderTest, "UnrealExtendedAnalytics.Editor.Playback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioLoaderTest::RunTest(const FString&)
{
    auto Reader = MakeShared<ExtendedAnalytics::FStudioLoader>();
    const auto File = Reader->SamplePath();
    FText Error;
    TestFalse(TEXT("Extension gate"), Reader->Start({TEXT("invalid.csv")}, FString(), true, Error));
    if (!TestTrue(TEXT("Schedule sample"), Reader->Start({File}, FString(), true, Error))) return false;
    TestFalse(TEXT("Single job"), Reader->Start({File}, FString(), true, Error));
    ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Analytics Studio playback"), [Reader, this]
    {
        ExtendedAnalytics::FLoadResult Result;
        if (!Reader->Poll(Result)) return false;
        if (!TestTrue(TEXT("Report ready"), Result.View != nullptr)) return true;
        const auto& Data = Result.View->Input->Snapshot;
        TestTrue(TEXT("Complete sample"), Result.Error.IsEmpty() && !Result.bCancelled &&
            Data.Accepted == 11 && Data.Rejected == 0 && Data.Duplicates == 0 && Data.IgnoredFields == 8);
        if (TestTrue(TEXT("Two timelines"), Data.Windows.size() == 2))
        {
            const auto& First = Data.Windows[0];
            const auto& Second = Data.Windows[1];
            TestTrue(TEXT("Retry succeeds"), First.bLegacy && First.Events.size() == 8 &&
                First.Completed == 1 && First.Failed == 1 && First.Started == 2 && First.bHasEnd);
            TestTrue(TEXT("Second session interrupted"), !Second.bLegacy && Second.Events.size() == 3 &&
                Second.Unfinished == 1 && Second.Gaps == 1 && !Second.bHasEnd && !Second.Failed);
        }
        FText Failure;
        if (TestTrue(TEXT("Reload"), Reader->Start({Reader->SamplePath()}, FString(), true, Failure)))
            Reader->Discard();
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Closed tab releases job"),
        [Reader] { return !Reader->IsBusy(); }));
    ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([Reader, this]
    {
        FText Failure;
        TestTrue(TEXT("Reopen after discard"), Reader->Start({Reader->SamplePath()}, FString(), true, Failure));
        Reader->Shutdown();
        TestFalse(TEXT("Shutdown joins worker"), Reader->IsBusy());
        TestFalse(TEXT("No restart after shutdown"), Reader->Start({Reader->SamplePath()}, FString(), true, Failure));
    }));
    return true;
}
#endif
