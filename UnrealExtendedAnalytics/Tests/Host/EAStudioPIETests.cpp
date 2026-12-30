// Copyright Moon Punch Games. All Rights Reserved.
// Copied only into the isolated Win64 editor host by Scripts/verify_host.py.
#include "SEAStudio.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Analytics/EFAnalyticsSettings.h"
#include "Analytics/EFAnalyticsSubsystem.h"
#include "EAStudioLibrary.h"
#include "EAStudioSettings.h"
#include "EAStudioSubsystem.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/PlatformProcess.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Testing/EFTestHelpers.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Layout/SSplitter.h"

namespace ExtendedAnalytics
{
    struct FStudioHostTrial
    {
        static bool IsTrial()
        {
            const auto* Policy = GetDefault<UEFAnalyticsSettings>();
            return GEditor && !IsRunningCommandlet() && !GEditor->PlayWorld &&
                FParse::Param(FCommandLine::Get(), TEXT("StudioTrial")) &&
                FString(FApp::GetProjectName()) == TEXT("AnalyticsTrial") &&
                GetDefault<UEAStudioSettings>()->ProjectId == TEXT("analytics-trial") &&
                Policy->bRequireConsent && !Policy->bRememberConsent && !Policy->bFileSink &&
                !Policy->bLogSink && Policy->HttpEndpoint.IsEmpty() && Policy->ForwardedMessageChannels.IsEmpty();
        }

        const FString Marker = FPaths::ProjectSavedDir() / TEXT("StudioTrialSessions.txt");
        TArray<TWeakObjectPtr<UEAStudioSubsystem>> Recorders;
        TArray<FString> Sessions;
        TSharedPtr<SDockTab> Tab;
        TSharedPtr<SAnalyticsStudio> Widget;
        bool bStarted = false;
        bool bReady = false;

        static void StartPIE(int32 Clients)
        {
            FRequestPlaySessionParams Play;
            auto* Settings = NewObject<ULevelEditorPlaySettings>();
            Settings->SetRunUnderOneProcess(true);
            Settings->SetPlayNetMode(PIE_Standalone);
            Settings->SetPlayNumberOfClients(Clients);
            Settings->bLaunchSeparateServer = false;
            Settings->NewWindowWidth = 480;
            Settings->NewWindowHeight = 320;
            Play.EditorPlaySettings = Settings;
            Play.bAllowOnlineSubsystem = false;
            Play.StartLocation = FVector(0, 0, 100);
            GEditor->RequestPlaySession(Play);
        }

        bool Capture(FAutomationTestBase& Test)
        {
            if (!bStarted)
            {
                TArray<UGameInstance*> Instances;
                for (const auto& World : GEngine->GetWorldContexts())
                    if (World.WorldType == EWorldType::PIE && World.World() && World.World()->HasBegunPlay())
                        Instances.AddUnique(World.World()->GetGameInstance());
                if (Instances.Num() < 2) return false;
                if (!Test.TestEqual(TEXT("Two PIE instances"), Instances.Num(), 2)) return true;
                TArray<UEFAnalyticsSubsystem*> Streams;
                for (auto* Game : Instances)
                {
                    if (!Test.TestNotNull(TEXT("Game instance"), Game)) return true;
                    auto* Stream = Game->GetSubsystem<UEFAnalyticsSubsystem>();
                    auto* Studio = Game->GetSubsystem<UEAStudioSubsystem>();
                    if (!Test.TestTrue(TEXT("Only the local sink is active"), Studio && Stream &&
                        Stream->GetSinks().Num() == 1 && Stream->GetSinks()[0]->GetSinkName() == TEXT("LocalAnalytics")))
                        return true;
                    Streams.Add(Stream);
                    Recorders.Add(Studio);
                    Sessions.Add(Stream->GetSessionId().ToLower());
                    Stream->SetConsent(EEFAnalyticsConsent::Granted);
                    if (!Test.TestTrue(TEXT("Anonymous grant"), Studio->BeginInstrumentation() &&
                        Studio->StartLocalRecording(FString()).IsValid())) return true;
                }
                Test.TestTrue(TEXT("Two different active captures"), Sessions[0] != Sessions[1] &&
                    Recorders[0]->GetRecordingStatus().CaptureId != Recorders[1]->GetRecordingStatus().CaptureId);
                for (int32 Index = 0; Index < 2; ++Index)
                {
                    auto* Studio = Recorders[Index].Get();
                    const FString Level = Index == 0 ? TEXT("harbor") : TEXT("orchard");
                    const auto First = Studio->StartAttempt(Level);
                    Test.TestFalse(TEXT("Cannot mix PIE attempts"), Recorders[1 - Index]->CompleteAttempt(First, 1));
                    Test.TestTrue(TEXT("Fail once"), Studio->FailAttempt(First, TEXT("fall"), 2));
                    Test.TestTrue(TEXT("Retry succeeds"), Studio->CompleteAttempt(Studio->StartAttempt(Level), 85));
                    Streams[Index]->Flush();
                    // Reverse the order of the two shutdown notifications in the second world.
                    if (Index == 0) Streams[Index]->GetSinks()[0]->Flush(true);
                    Studio->StopLocalRecording();
                    if (Index == 1) Streams[Index]->GetSinks()[0]->Flush(true);
                }
                bStarted = true;
            }
            for (const auto& Weak : Recorders)
            {
                if (!Test.TestTrue(TEXT("Recorder still alive"), Weak.IsValid())) return true;
                const auto Status = Weak->GetRecordingStatus();
                if (Status.Phase == TEXT("Stopping")) return false;
                if (!Test.TestTrue(TEXT("Four delivered rows per seal"), Status.Phase == TEXT("Sealed") &&
                    Status.Recorded == 4 && !Status.Dropped)) return true;
            }
            Sessions.Add(FString::FromInt(int32(FPlatformProcess::GetCurrentProcessId())));
            bReady = Test.TestTrue(TEXT("Save synthetic session identities"),
                FFileHelper::SaveStringArrayToFile(Sessions, *Marker));
            return true;
        }

        bool Open(FAutomationTestBase& Test)
        {
            Tab = FGlobalTabmanager::Get()->TryInvokeTab(FTabId(TEXT("ExtendedAnalytics.Studio")));
            if (!Test.TestTrue(TEXT("Nomad tab opened"), Tab.IsValid() &&
                Tab->GetContent()->GetType().ToString().EndsWith(TEXT("SAnalyticsStudio")))) return false;
            Widget = StaticCastSharedRef<SAnalyticsStudio>(Tab->GetContent());
            return true;
        }

        bool Inspect(FAutomationTestBase& Test)
        {
            if (!bReady) return true;
            if (!Widget)
            {
                const TCHAR* Prefs = TEXT("ExtendedAnalytics.Studio");
                GConfig->SetBool(Prefs, TEXT("RememberSelection"), false, GEditorPerProjectIni);
                GConfig->SetString(Prefs, TEXT("LastFolder"), TEXT("synthetic-folder"), GEditorPerProjectIni);
                if (!Open(Test)) return true;
                FString Folder;
                Test.TestFalse(TEXT("No stale folder after opt-out"),
                    GConfig->GetString(Prefs, TEXT("LastFolder"), Folder, GEditorPerProjectIni));
                Widget->SessionColumns->SlotAt(0).SetSizeValue(.32f);
                Widget->SessionColumns->SlotAt(1).SetSizeValue(.44f);
                Widget->SessionColumns->SlotAt(2).SetSizeValue(.24f);
                Widget->SaveColumnWidths();
                Widget->Library(EStudioAction::Library);
                if (!Test.TestTrue(TEXT("Query outstanding at tab close"), Widget->Loader->IsBusy())) return true;
                Tab->RequestCloseTab();
                if (!Test.TestTrue(TEXT("Tab close cancels delivery"), Widget->bClosed)) return true;
                return false;
            }
            if (Widget->bClosed)
            {
                if (Widget->Loader->IsBusy()) return false;
                Test.TestFalse(TEXT("No late install on closed tab"), bool(Widget->View));
                Widget.Reset();
                Tab.Reset();
                if (!Open(Test)) return true;
                Test.TestTrue(TEXT("Session column layout restored after tab close"),
                    FMath::IsNearlyEqual(Widget->SessionColumns->SlotAt(0).GetSizeValue(), .32f) &&
                    FMath::IsNearlyEqual(Widget->SessionColumns->SlotAt(1).GetSizeValue(), .44f) &&
                    FMath::IsNearlyEqual(Widget->SessionColumns->SlotAt(2).GetSizeValue(), .24f));
                Widget->Library(EStudioAction::Library);
                if (!Test.TestTrue(TEXT("Library query submitted"), Widget->Loader->IsBusy())) return true;
                return false;
            }
            if (Widget->Loader->IsBusy())
            {
                Widget->Poll(0, 0);
                return false;
            }
            if (!Test.TestTrue(TEXT("Both windows indexed"), Widget->View && Widget->Data().Windows.size() == 2))
                return true;
            Widget->Navigate(EPanel::Sessions);
            if (!Test.TestEqual(TEXT("Both sessions selectable"), Widget->WindowRows.Num(), 2)) return true;
            for (const auto& Row : Widget->WindowRows)
            {
                Widget->WindowList->SetSelection(Row);
                const auto* Window = Widget->Current();
                if (!Test.TestTrue(TEXT("Single retry timeline"), Window && Window->Started == 2 &&
                    Window->Failed == 1 && Window->Completed == 1 && Widget->PageRows.Num() == 4)) return true;
                const int32 Owner = Sessions.IndexOfByKey(FString(UTF8_TO_TCHAR(Window->SessionId.c_str())));
                if (!Test.TestTrue(TEXT("Session belongs to one of our instances"), Owner == 0 || Owner == 1)) return true;
                for (const auto& Event : Window->Events)
                    Test.TestTrue(TEXT("No other instance in the selected timeline"),
                        Event.SessionId == Window->SessionId && Event.Attributes.contains("level") &&
                        Event.Attributes.at("level") == (Owner == 0 ? "harbor" : "orchard"));
                Widget->EventList->SetSelection(Widget->PageRows[1]);
                const auto Failed = Widget->SelectedAttempt;
                Widget->EventList->SetSelection(Widget->PageRows[3]);
                Test.TestTrue(TEXT("Retry has its own key and score"), !Failed.empty() &&
                    !Widget->SelectedAttempt.empty() && Failed != Widget->SelectedAttempt &&
                    Widget->Details.ToString().Contains(TEXT("level_completed")) &&
                    Widget->Details.ToString().Contains(TEXT("85")));
            }
            Tab->RequestCloseTab();
            return true;
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioPIECaptureTest, "AnalyticsTrial.PIE.Capture",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioPIECaptureTest::RunTest(const FString&)
{
    using namespace ExtendedAnalytics;
    auto Trial = MakeShared<FStudioHostTrial>();
    if (!TestTrue(TEXT("Fresh isolated host"), Trial->IsTrial() && !FPaths::FileExists(Trial->Marker))) return false;
    Trial->StartPIE(2);
    ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("two local PIE worlds"),
        [this, Trial] { return Trial->Capture(*this); }, 45.f));
    ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([] { GEditor->RequestEndPlayMap(); }));
    ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("PIE teardown"), [] { return !GEditor->PlayWorld; }));
    ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("PIE playback"),
        [this, Trial] { return Trial->Inspect(*this); }, 30.f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioPIERestartTest, "AnalyticsTrial.PIE.Reopen",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioPIERestartTest::RunTest(const FString&)
{
    auto Trial = MakeShared<ExtendedAnalytics::FStudioHostTrial>();
    if (!TestTrue(TEXT("Reopened in a different process"), Trial->IsTrial() &&
        FFileHelper::LoadFileToStringArray(Trial->Sessions, *Trial->Marker) && Trial->Sessions.Num() == 3 &&
        Trial->Sessions[2] != FString::FromInt(int32(FPlatformProcess::GetCurrentProcessId())))) return false;
    Trial->bReady = true;
    ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Reopen recorded timelines"),
        [this, Trial] { return Trial->Inspect(*this); }, 30.f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioPIETravelTest, "AnalyticsTrial.PIE.Travel",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioPIETravelTest::RunTest(const FString&)
{
    using ExtendedAnalytics::FStudioHostTrial;
    if (!TestTrue(TEXT("Isolated host"), FStudioHostTrial::IsTrial())) return false;
    struct FTravel
    {
        bool bTravelling = false;
        TWeakObjectPtr<UWorld> Before;
        TWeakObjectPtr<UGameInstance> Game;
        TWeakObjectPtr<UEAStudioSubsystem> Owner;
        FEAStudioAttempt Handle;
    };
    auto Trip = MakeShared<FTravel>();
    FStudioHostTrial::StartPIE(1);
    ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("single-player map travel"),
        [this, Trip]
        {
            UWorld* World = GEditor->PlayWorld;
            if (!World || !World->HasBegunPlay() || World == Trip->Before.Get()) return false;
            auto* Game = World->GetGameInstance();
            if (!TestNotNull(TEXT("PIE game instance"), Game)) return true;
            auto* Stream = Game->GetSubsystem<UEFAnalyticsSubsystem>();
            auto* Studio = Game->GetSubsystem<UEAStudioSubsystem>();
            if (!TestTrue(TEXT("Trial subsystems"), Studio && Stream && Stream->GetSinks().Num() == 1 &&
                Stream->GetSinks()[0]->GetSinkName() == TEXT("LocalAnalytics"))) return true;
            if (!Trip->bTravelling)
            {
                Stream->SetConsent(EEFAnalyticsConsent::Granted);
                if (!TestTrue(TEXT("Start scope"), UEAStudioLibrary::BeginInstrumentation(World))) return true;
                Trip->Handle = Studio->StartAttempt(TEXT("crossing"));
                if (!TestTrue(TEXT("Handle valid before travel"), Studio->IsAttemptActive(Trip->Handle))) return true;
                Trip->Before = World;
                Trip->Game = Game;
                Trip->Owner = Studio;
                Trip->bTravelling = true;
                UGameplayStatics::OpenLevel(World, TEXT("/Engine/Maps/Entry"));
                return false;
            }
            TestTrue(TEXT("New world, same ownership"), Trip->Game.Get() == Game && Trip->Owner.Get() == Studio);
            TestTrue(TEXT("Resolve the new world and finish once"),
                UEAStudioLibrary::CompleteAttempt(World, Trip->Handle, 17));
            TestFalse(TEXT("Old handle is spent"), Studio->CompleteAttempt(Trip->Handle, 42));
            Studio->EndInstrumentation();
            return true;
        }, 45.f));
    ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([] { GEditor->RequestEndPlayMap(); }));
    ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("PIE teardown"), [] { return !GEditor->PlayWorld; }));
    return true;
}
#endif
