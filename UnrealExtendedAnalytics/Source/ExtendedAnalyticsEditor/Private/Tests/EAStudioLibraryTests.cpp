// Copyright Moon Punch Games. All Rights Reserved.
#include "EAStudioLoader.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"

namespace ExtendedAnalytics
{
    struct FLibraryTrial
    {
        FStudioLoader Reader;
        FString Root = Reader.UseTemporaryLibrary();
        int32 Step = 0;
        std::string Baseline;

        ~FLibraryTrial()
        {
            Reader.Shutdown();
            if (!Root.IsEmpty()) IFileManager::Get().DeleteDirectory(*Root, false, true);
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioIndexTest, "UnrealExtendedAnalytics.Editor.Library",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioIndexTest::RunTest(const FString&)
{
    auto Trial = MakeShared<ExtendedAnalytics::FLibraryTrial>();
    FText Error;
    if (!TestTrue(TEXT("Disposable library"), !Trial->Root.IsEmpty()) ||
        !TestTrue(TEXT("Open acceptance sample"), Trial->Reader.Start({Trial->Reader.SamplePath(true)}, FString(), true, Error)))
        return false;

    ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("SQLite library lifecycle"), [this, Trial]()
    {
        using namespace ExtendedAnalytics;
        FLoadResult Result;
        if (!Trial->Reader.Poll(Result)) return false;
        if (!TestTrue(TEXT("Dashboard available"), Result.Error.IsEmpty() && !Result.bCancelled && Result.View != nullptr))
            return true;
        const auto& Stats = Result.View->Report;
        FStudioRequest Next;
        Next.View = Result.View;
        if (Trial->Step <= 3)
        {
            if (!TestTrue(TEXT("Reference counts"), Stats.Sessions == 4 && Stats.Events == 21 &&
                Stats.Counts.Started == 5 && Stats.Counts.Failed == 2 && Stats.Counts.Completed == 2)) return true;
            const auto Csv = ExportCsv(Stats);
            if (Trial->Step == 0) Trial->Baseline = Csv.Text;
            if (!TestTrue(TEXT("Rebuild preserves CSV"), Csv.Rows > 0 && Csv.Text == Trial->Baseline)) return true;
        }
        switch (Trial->Step++)
        {
        case 0: Next.Action = EStudioAction::Accept; break;
        case 1: Next.Action = EStudioAction::Library; break;
        case 2: Next.Action = EStudioAction::Rebuild; break;
        case 3:
            Next.Action = EStudioAction::Analyze;
            Next.Filters[1] = "A";
            Next.Filters[2] = "B";
            break;
        case 4:
            if (!TestTrue(TEXT("Build comparison"), Result.View->Comparison.has_value() &&
                Result.View->Comparison->B.Counts.Started == 2 && Stats.Sessions == 2)) return true;
            Next.Action = EStudioAction::Erase;
            Next.EraseProject = Stats.Options.ProjectId;
            Next.EraseSession = Result.View->Input->Snapshot.Windows.front().SessionId;
            break;
        case 5:
            TestTrue(TEXT("Erased one session"), Stats.Sessions == 3);
            Next.Action = EStudioAction::Rebuild;
            break;
        default:
            TestTrue(TEXT("Erasure survives rebuild"), Stats.Sessions == 3);
            return true;
        }
        FText Failure;
        return !TestTrue(TEXT("Queue next operation"), Trial->Reader.Submit(MoveTemp(Next), Failure));
    }, 30.f));
    return true;
}
#endif
