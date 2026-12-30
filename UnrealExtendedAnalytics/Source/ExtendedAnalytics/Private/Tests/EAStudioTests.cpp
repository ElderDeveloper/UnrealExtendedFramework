// Copyright Moon Punch Games. All Rights Reserved.
#include "EAStudioLibrary.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Analytics/EFAnalyticsSettings.h"
#include "Analytics/EFAnalyticsSubsystem.h"
#include "EAStudioSettings.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"

namespace EAStudioTests
{
    // Apply before creating either instance. Avoid persisted consent, local files and real providers.
    struct FIsolatedSettings
    {
        UEFAnalyticsSettings* Settings = GetMutableDefault<UEFAnalyticsSettings>();
        TGuardValue<bool> Enabled{Settings->bEnabled, false};
        TGuardValue<bool> Consent{Settings->bRequireConsent, true};
        TGuardValue<bool> Remember{Settings->bRememberConsent, false};
        TGuardValue<bool> Sessions{Settings->bRecordSessionEvents, false};
        TGuardValue<bool> Build{Settings->bIncludeBuildAttributes, false};
        TGuardValue<bool> File{Settings->bFileSink, false};
        TGuardValue<bool> Log{Settings->bLogSink, false};
        TGuardValue<FString> Endpoint{Settings->HttpEndpoint, FString()};
        TGuardValue<TArray<FGameplayTag>> Channels{Settings->ForwardedMessageChannels, TArray<FGameplayTag>()};
    };

    static UEFAnalyticsSubsystem* Isolate(const EFTest::FScopedGameInstance& Game, bool bKeepLocal = false)
    {
        auto* Stream = Game.GetSubsystem<UEFAnalyticsSubsystem>();
        if (Stream)
            for (const auto& Sink : Stream->GetSinks())
                if (!bKeepLocal || Sink->GetSinkName() != TEXT("LocalAnalytics")) Stream->RemoveSink(Sink->GetSinkName());
        return Stream;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioInstrumentationTest, "UnrealExtendedAnalytics.Runtime.Instrumentation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioInstrumentationTest::RunTest(const FString&)
{
    EAStudioTests::FIsolatedSettings Policy;
    EFTest::FScopedGameInstance Game;
    auto* Stream = EAStudioTests::Isolate(Game);
    auto* Studio = Game.GetSubsystem<UEAStudioSubsystem>();
    if (!TestNotNull(TEXT("Foundation"), Stream) || !TestNotNull(TEXT("Studio"), Studio)) return false;
    Policy.Settings->bEnabled = true;
    Stream->SetConsent(EEFAnalyticsConsent::Granted);
    if (!TestTrue(TEXT("Host approves instrumentation"), UEAStudioLibrary::BeginInstrumentation(Game.Get()))) return false;

    const auto& Events = Stream->GetRecentEvents();
    const int32 Start = Events.Num();
    TestFalse(TEXT("No world"), UEAStudioLibrary::BeginInstrumentation(nullptr));
    for (const FString& Invalid : {FString(), FString(TEXT("player@example.com")), FString(TEXT("a..b")),
        FString(TEXT("end.")), FString::ChrN(65, 'x')})
    {
        TestFalse(TEXT("Reject unsafe label"), Studio->IsAttemptActive(Studio->StartAttempt(Invalid)));
    }
    TestFalse(TEXT("No zero grant"), Studio->RecordResourceSource(TEXT("gold"), 0, TEXT("win")));
    TestFalse(TEXT("No negative spend"), Studio->RecordResourceSink(TEXT("gold"), -1, TEXT("buy")));
    TestFalse(TEXT("No oversize value"), Studio->RecordDesignEvent(TEXT("ui"), TEXT("zoom"), MAX_int64, TEXT("steps")));
    TestEqual(TEXT("Bad inputs never reach debug history"), Events.Num(), Start);

    const auto First = UEAStudioLibrary::StartAttempt(Game.Get(), TEXT("zone.1"));
    const auto Second = Studio->StartAttempt(TEXT("zone.1"));
    TestTrue(TEXT("Attempts can overlap"), Studio->IsAttemptActive(First) && UEAStudioLibrary::IsAttemptActive(Game.Get(), Second));
    TestFalse(TEXT("Rejected failure reason preserves handle"), Studio->FailAttempt(First, TEXT("free text"), 1));
    TestTrue(TEXT("Fail once"), UEAStudioLibrary::FailAttempt(Game.Get(), First, TEXT("fall"), -2));
    TestFalse(TEXT("Repeated terminal rejected"), Studio->CompleteAttempt(First, 99));
    TestTrue(TEXT("Complete once"), UEAStudioLibrary::CompleteAttempt(Game.Get(), Second, 42));
    TestTrue(TEXT("Grant"), UEAStudioLibrary::RecordResourceSource(Game.Get(), TEXT("gold"), 100, TEXT("win")));
    TestTrue(TEXT("Spend"), UEAStudioLibrary::RecordResourceSink(Game.Get(), TEXT("gold"), 30, TEXT("upgrade")));
    TestTrue(TEXT("Signed design measurement"), UEAStudioLibrary::RecordDesignEvent(Game.Get(), TEXT("ui"), TEXT("zoom"), -1, TEXT("steps")));
    if (!TestEqual(TEXT("Exactly one event per accepted call"), Events.Num() - Start, 7)) return false;
    const TCHAR* Names[] = {TEXT("level_started"), TEXT("level_started"), TEXT("level_failed"), TEXT("level_completed"),
        TEXT("resource_source"), TEXT("resource_sink"), TEXT("design_event")};
    for (int32 I = 0; I < 7; ++I)
        TestTrue(TEXT("Canonical event name"), Events[Start + I].Name.Equals(Names[I], ESearchCase::CaseSensitive));
    auto Field = [&](int32 I, const TCHAR* Key) { return Events[Start + I].Attributes.FindRef(Key); };
    const FString A = Field(0, TEXT("attempt_id")), B = Field(1, TEXT("attempt_id"));
    TestTrue(TEXT("Distinct keys survive terminal matching"), A.Len() == 32 && B.Len() == 32 && A != B &&
        A == Field(2, TEXT("attempt_id")) && B == Field(3, TEXT("attempt_id")));
    TestTrue(TEXT("Explicit failure"), Field(2, TEXT("reason")) == TEXT("fall") && Field(2, TEXT("score")) == TEXT("-2"));
    TestTrue(TEXT("Completion duration and score"), Field(3, TEXT("duration_ms")).IsNumeric() &&
        Field(3, TEXT("score")) == TEXT("42") && !Events[Start + 3].Attributes.Contains(TEXT("reason")));
    TestTrue(TEXT("Positive amounts for both directions"), Field(4, TEXT("amount")) == TEXT("100") &&
        Field(5, TEXT("amount")) == TEXT("30") && Field(5, TEXT("scale")) == TEXT("0"));
    TestTrue(TEXT("Integer and unit"), Field(6, TEXT("value")) == TEXT("-1") && Field(6, TEXT("unit")) == TEXT("steps"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioPermissionTest, "UnrealExtendedAnalytics.Runtime.Permissions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioPermissionTest::RunTest(const FString&)
{
    EAStudioTests::FIsolatedSettings Policy;
    EFTest::FScopedGameInstance One, Two;
    auto* A = EAStudioTests::Isolate(One);
    auto* B = EAStudioTests::Isolate(Two);
    auto* Studio = One.GetSubsystem<UEAStudioSubsystem>();
    if (!TestNotNull(TEXT("First instance"), A) || !TestNotNull(TEXT("Second instance"), B) ||
        !TestNotNull(TEXT("First Studio"), Studio)) return false;
    const int32 Start = A->GetRecentEvents().Num();
    Policy.Settings->bEnabled = true;
    Policy.Settings->bRequireConsent = false;
    TestFalse(TEXT("Unknown remains closed with optional consent"), Studio->BeginInstrumentation());
    A->SetConsent(EEFAnalyticsConsent::Granted);
    B->SetConsent(EEFAnalyticsConsent::Granted);
    TestFalse(TEXT("No implied host permission"), Studio->RecordResourceSource(TEXT("gold"), 1, TEXT("test")));
    TestEqual(TEXT("Closed helper adds nothing"), A->GetRecentEvents().Num(), Start);
    if (!TestTrue(TEXT("Explicit permissions"), Studio->BeginInstrumentation() &&
        UEAStudioLibrary::BeginInstrumentation(Two.Get()))) return false;
    const auto First = Studio->StartAttempt(TEXT("intro"));
    TestFalse(TEXT("Foreign handle rejected"), UEAStudioLibrary::CompleteAttempt(Two.Get(), First, 1));
    TestTrue(TEXT("Original owner can abandon"), UEAStudioLibrary::AbandonAttempt(One.Get(), First));
    TestFalse(TEXT("No terminal after abandonment"), Studio->CompleteAttempt(First, 1));

    const auto BeforeSwitch = Studio->StartAttempt(TEXT("intro"));
    UEAStudioLibrary::EndInstrumentation(One.Get());
    A->SetUserId(TEXT("synthetic-account"));
    TestTrue(TEXT("Fresh host decision"), Studio->BeginInstrumentation());
    TestFalse(TEXT("Previous account invalidated"), Studio->CompleteAttempt(BeforeSwitch, 1));
    for (const auto Lost : {EEFAnalyticsConsent::Unknown, EEFAnalyticsConsent::Denied})
    {
        const auto BeforeLoss = Studio->StartAttempt(TEXT("intro"));
        A->SetConsent(Lost);
        A->SetConsent(EEFAnalyticsConsent::Granted);
        TestFalse(TEXT("No implicit regrant"), Studio->RecordResourceSink(TEXT("gold"), 1, TEXT("shop")));
        TestTrue(TEXT("Renew"), Studio->BeginInstrumentation());
        TestFalse(TEXT("Old handles stay invalid"), Studio->CompleteAttempt(BeforeLoss, 1));
    }
    Policy.Settings->bEnabled = false;
    TestFalse(TEXT("Disabled"), Studio->RecordResourceSink(TEXT("gold"), 1, TEXT("shop")));
    Policy.Settings->bEnabled = true;
    TestFalse(TEXT("Enabling Foundation cannot restore a closed scope"), Studio->RecordResourceSink(TEXT("gold"), 1, TEXT("shop")));
    Studio->BeginInstrumentation();
    const auto Revoke = A->OnEventRecorded.AddLambda([Studio](const FEFAnalyticsEvent&) { Studio->EndInstrumentation(); });
    const auto Interrupted = Studio->StartAttempt(TEXT("intro"));
    A->OnEventRecorded.Remove(Revoke);
    TestFalse(TEXT("Synchronous revocation invalidates the returned handle"), Studio->IsAttemptActive(Interrupted));
    TestEqual(TEXT("Only accepted starts reached Foundation"), A->GetRecentEvents().Num() - Start, 5);
    return true;
}


#if PLATFORM_WINDOWS || PLATFORM_LINUX || PLATFORM_MAC
namespace EAStudioTests
{
    class FCollision final : public IEFAnalyticsSink
    {
    public:
        FName GetSinkName() const override { return TEXT("LocalAnalytics"); }
        void SendEvents(const TArray<FEFAnalyticsEvent>&) override {}
    };

    class FReentrant final : public IEFAnalyticsSink
    {
    public:
        FName GetSinkName() const override { return TEXT("SyntheticStudioSink"); }
        void SendEvents(const TArray<FEFAnalyticsEvent>&) override {}
        void Flush(bool) override
        {
            if (Host.IsValid()) Grant = Host->StartLocalRecording(TEXT("synthetic-upper"));
        }
        void DiscardPending() override
        {
            bDiscarded = true;
            if (Host.IsValid()) Denied = Host->StartLocalRecording(TEXT("synthetic-upper"));
        }
        TWeakObjectPtr<UEAStudioSubsystem> Host;
        FGuid Grant, Denied;
        bool bDiscarded = false;
    };

    struct FRecordingFixture
    {
        FIsolatedSettings Foundation;
        UEAStudioSettings* Config = GetMutableDefault<UEAStudioSettings>();
        const FString Project = TEXT("automation-") + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
        TGuardValue<bool> Enable{Config->bEnableLocalRecording, true};
        TGuardValue<FString> ProjectId{Config->ProjectId, Project};
        TGuardValue<FString> Build{Config->BuildLabel, TEXT("test")};
        TGuardValue<FString> Environment{Config->EnvironmentLabel, TEXT("test")};
        TGuardValue<TArray<FString>> Names{Config->ExtraRecordedEventNames, TArray<FString>()};
        TGuardValue<int32> History{Config->MaxHistoryMiB, 8};
        TGuardValue<int32> Days{Config->RetentionDays, 1};
        TGuardValue<int32> EventBytes{Config->MaxEventBytes, 4096};
        TGuardValue<int32> Queue{Config->MaxQueuedEvents, 32};
        TGuardValue<int32> QueueSize{Config->MaxQueueKiB, 128};
        TGuardValue<int32> Segment{Config->SegmentKiB, 1024};
        TGuardValue<int32> Batch{Foundation.Settings->MaxBatchSize, 50};
        TGuardValue<int32> Waiting{Foundation.Settings->MaxEventsAwaitingConsent, 8};
        TGuardValue<TArray<FName>> Disabled{Foundation.Settings->DisabledSinks, TArray<FName>()};
        EFTest::FScopedGameInstance Game;
        UEFAnalyticsSubsystem* Stream = Isolate(Game, true);
        UEAStudioSubsystem* Studio = Game.GetSubsystem<UEAStudioSubsystem>();
        FGuid Id, Revoked;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioRecordingTest, "UnrealExtendedAnalytics.Runtime.Recording",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioRecordingTest::RunTest(const FString&)
{
    using namespace EAStudioTests;
    auto State = MakeShared<FRecordingFixture>();
    auto* A = State->Stream;
    auto* Studio = State->Studio;
    if (!TestNotNull(TEXT("Analytics"), A) || !TestNotNull(TEXT("Studio"), Studio)) return false;
    auto* Settings = State->Foundation.Settings;
    const auto Sinks = A->GetSinks();
    if (!TestTrue(TEXT("Exactly one ready local sink while closed"), Sinks.Num() == 1 && Sinks[0]->IsReady()))
        return false;
    const auto Local = Sinks[0];
    Settings->bEnabled = true;
    const FString Account = TEXT("synthetic-upper");
    A->SetUserId(Account);
    A->RecordEvent(TEXT("level_started"), {{TEXT("level"), TEXT("early")}});
    TestEqual(TEXT("Foundation holds the unconsented row"), A->GetPendingEventCount(), 1);
    TestFalse(TEXT("Unknown consent"), Studio->StartLocalRecording(Account).IsValid());
    Settings->bRequireConsent = false;
    TestFalse(TEXT("Optional Foundation consent cannot open the local gate"),
        Studio->StartLocalRecording(Account).IsValid());
    Settings->bRequireConsent = true;
    A->SetConsent(EEFAnalyticsConsent::Granted);
    TestEqual(TEXT("Grant delivered the held batch"), A->GetPendingEventCount(), 0);
    TestFalse(TEXT("Grant notification cannot replay held events"), Studio->GetRecordingStatus().CaptureId.IsValid());
    Settings->bEnabled = false;
    TestFalse(TEXT("Disabled collection"), Studio->StartLocalRecording(Account).IsValid());
    Settings->bEnabled = true;
    State->Config->bEnableLocalRecording = false;
    TestFalse(TEXT("Project closed"), Studio->StartLocalRecording(Account).IsValid());
    State->Config->bEnableLocalRecording = true;
    Settings->DisabledSinks.Add(TEXT("LocalAnalytics"));
    TestFalse(TEXT("Disabled sink"), Studio->StartLocalRecording(Account).IsValid());
    {
        TGuardValue<bool> DisableForInit(Settings->bEnabled, false);
        EFTest::FScopedGameInstance DisabledGame;
        auto* DisabledStream = Isolate(DisabledGame, true);
        TestTrue(TEXT("Disabled at initial registration"), DisabledStream && DisabledStream->GetSinks().IsEmpty());
    }
    Settings->DisabledSinks.Reset();
    const auto Probe = MakeShared<FReentrant>();
    Probe->Host = Studio;
    A->AddSink(Probe);
    A->Flush();
    TestTrue(TEXT("Reentrant grant without list mutation"), Probe->Grant.IsValid() && A->GetSinks().Num() == 2);
    A->SetConsent(EEFAnalyticsConsent::Denied);
    TestTrue(TEXT("Cannot open inside DiscardPending"), Probe->bDiscarded && !Probe->Denied.IsValid());
    A->RemoveSink(Probe->GetSinkName());
    A->SetConsent(EEFAnalyticsConsent::Granted);
    {
        // Foundation initializes first. Its optional start marker always predates the host grant.
        Settings->bEnabled = false;
        Settings->bRecordSessionEvents = true;
        EFTest::FScopedGameInstance Second;
        auto* B = Isolate(Second, true);
        auto* OtherStudio = Second.GetSubsystem<UEAStudioSubsystem>();
        if (!B || !OtherStudio) return false;
        bool bHasStart = false;
        for (const auto& Event : B->GetRecentEvents()) bHasStart |= Event.Name == TEXT("session_start");
        TestTrue(TEXT("Optional start marker in debug history"), bHasStart);
        Settings->bEnabled = true;
        B->SetConsent(EEFAnalyticsConsent::Granted);
        TestTrue(TEXT("Separate second world"), OtherStudio->StartLocalRecording(FString()).IsValid());
        TestFalse(TEXT("No implicit first grant"), Studio->GetRecordingStatus().Phase == TEXT("Recording"));
        // Exercise the Foundation-first callback path. Teardown remains owned by the fixture.
        for (const auto& Sink : B->GetSinks()) Sink->Flush(true);
        TestFalse(TEXT("Shutdown flush closes admission"), OtherStudio->GetRecordingStatus().Phase == TEXT("Recording"));
        TestEqual(TEXT("No pre-grant marker replay"), OtherStudio->GetRecordingStatus().Recorded, int64(0));
        OtherStudio->StopLocalRecording();
    }
    Settings->bRecordSessionEvents = false;
    TestTrue(TEXT("Separate worlds leave the first sink intact"), A->GetSinks().Num() == 1 &&
        &A->GetSinks()[0].Get() == &Local.Get());

    // Normal batching. Stopping must never force a shared Foundation flush.
    TestTrue(TEXT("Open without an automatic flush"), Studio->StartLocalRecording(Account).IsValid());
    A->RecordEvent(TEXT("design_event"), {{TEXT("category"), TEXT("waiting")}});
    TestEqual(TEXT("One shared row pending"), A->GetPendingEventCount(), 1);
    Studio->StopLocalRecording();
    TestEqual(TEXT("Stop preserved the shared queue"), A->GetPendingEventCount(), 1);
    Local->Flush(true); // Opposite callback order must be idempotent.
    A->Flush();
    TestEqual(TEXT("Late batch inert after stop"), Studio->GetRecordingStatus().Recorded, int64(0));

    for (bool bDisableStream : {true, false})
    {
        TestTrue(TEXT("Start before settings change"), Studio->StartLocalRecording(Account).IsValid());
        A->RecordEvent(TEXT("design_event"), {{TEXT("category"), TEXT("disabled")}});
        if (bDisableStream) Settings->bEnabled = false;
        else Settings->DisabledSinks.Add(TEXT("LocalAnalytics"));
        A->Flush();
        Settings->bEnabled = true;
        Settings->DisabledSinks.Reset();
        TestFalse(TEXT("Lost permission closes an attached sink"), Studio->GetRecordingStatus().Phase == TEXT("Recording"));
        TestEqual(TEXT("Ineligible delivery was not written"), Studio->GetRecordingStatus().Recorded, int64(0));
    }

    TestTrue(TEXT("First grant"), Studio->StartLocalRecording(Account).IsValid());
    A->RecordEvent(TEXT("level_started"), {{TEXT("level"), TEXT("first")}});
    A->SetUserId(TEXT("synthetic-UPPER"));
    A->RecordEvent(TEXT("level_started"), {{TEXT("level"), TEXT("foreign")}});
    A->Flush();
    TestFalse(TEXT("Mixed-account batch closes without accepting either row"),
        Studio->GetRecordingStatus().Phase == TEXT("Recording"));
    TestEqual(TEXT("No row persisted"), Studio->GetRecordingStatus().Recorded, int64(0));
    A->SetUserId(Account);
    TestTrue(TEXT("Fresh grant"), Studio->StartLocalRecording(Account).IsValid());
    A->SetConsent(EEFAnalyticsConsent::Unknown);
    A->SetConsent(EEFAnalyticsConsent::Granted);
    TestFalse(TEXT("No implicit regrant"), Studio->GetRecordingStatus().Phase == TEXT("Recording"));

    // Revoke from the notification while a previously delivered batch may still be on the writer.
    State->Revoked = Studio->StartLocalRecording(Account);
    if (!TestTrue(TEXT("Grant before reentrant cancellation"), State->Revoked.IsValid())) return false;
    A->RecordEvent(TEXT("design_event"), {{TEXT("category"), TEXT("pending_revoke")}});
    A->Flush();
    const auto Cancel = A->OnEventRecorded.AddLambda([Studio](const FEFAnalyticsEvent&)
    {
        Studio->RevokeLocalRecording();
    });
    A->RecordEvent(TEXT("design_event"), {{TEXT("category"), TEXT("revoked")}});
    A->OnEventRecorded.Remove(Cancel);
    TestEqual(TEXT("Revoke left Foundation's shared queue untouched"), A->GetPendingEventCount(), 1);
    TestFalse(TEXT("Closed before the callback returned"), Studio->GetRecordingStatus().Phase == TEXT("Recording"));

    // Grant while N is in debug history but before it joins the batch. N+1 is eligible immediately.
    const auto Grant = A->OnEventRecorded.AddLambda([A, State, Account](const FEFAnalyticsEvent& Event)
    {
        if (Event.Name != TEXT("level_started")) return;
        State->Id = State->Studio->StartLocalRecording(Account);
        A->RecordEvent(TEXT("design_event"), {{TEXT("category"), TEXT("after_grant")}});
    });
    A->RecordEvent(TEXT("level_started"), {{TEXT("level"), TEXT("before_grant")}});
    A->OnEventRecorded.Remove(Grant);
    if (!TestTrue(TEXT("Grant inside notification"), State->Id.IsValid())) return false;
    TestEqual(TEXT("Three rows in one normal Foundation batch"), A->GetPendingEventCount(), 3);
    A->Flush();
    A->SetGlobalAttribute(TEXT("token"), TEXT("SENSITIVE"));
    Settings->MaxBatchSize = 1;
    const auto Nested = A->OnEventRecorded.AddLambda([A](const FEFAnalyticsEvent& Event)
    {
        if (Event.Name == TEXT("level_started"))
            A->RecordEvent(TEXT("level_completed"), {{TEXT("level"), TEXT("test")}, {TEXT("attempt_id"), TEXT("a")}});
    });
    A->RecordEvent(TEXT("level_started"), {{TEXT("level"), TEXT("test")}, {TEXT("attempt_id"), TEXT("a")}});
    A->OnEventRecorded.Remove(Nested);
    Studio->StopLocalRecording();
    ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("journal seal"), [State]()
    {
        const auto Status = State->Studio->GetRecordingStatus();
        return Status.Phase != TEXT("Stopping") && !Status.PendingErasures;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
    {
        const auto Result = State->Studio->GetRecordingStatus();
        TestEqual(TEXT("Clean seal"), Result.Phase, FString(TEXT("Sealed")));
        TestEqual(TEXT("Normal delivery plus both out-of-order sequences"), Result.Recorded, int64(3));
        TestEqual(TEXT("Late writer cleanup succeeded"), Result.FailedErasures.Num(), 0);
        const auto RevokedFolder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealExtendedAnalytics"),
            State->Project, TEXT("Sessions"), State->Revoked.ToString(EGuidFormats::DigitsWithHyphensLower));
        TestFalse(TEXT("No late completion can resurrect a revoked capture"),
            IFileManager::Get().DirectoryExists(*RevokedFolder));
        const FString SegmentPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealExtendedAnalytics"),
            State->Project, TEXT("Sessions"), State->Id.ToString(EGuidFormats::DigitsWithHyphensLower), TEXT("000001.jsonl"));
        FString Data;
        TestTrue(TEXT("Readable journal"), FFileHelper::LoadFileToString(Data, *SegmentPath));
        TestTrue(TEXT("No account, secret or pre-grant fields"), !Data.Contains(TEXT("synthetic")) &&
            !Data.Contains(TEXT("SENSITIVE")) && !Data.Contains(TEXT("before_grant")) &&
            !Data.Contains(TEXT("revoked")) && !Data.Contains(TEXT("pending_revoke")) &&
            !Data.Contains(TEXT("session_start")) && !Data.Contains(TEXT("session_end")) &&
            Data.Contains(TEXT("after_grant")) && Data.Contains(TEXT("level_started")) &&
            Data.Contains(TEXT("level_completed")));
        TestTrue(TEXT("Queue erasure"), State->Studio->EraseLocalCapture(State->Id));
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("erase fence"), [State]()
    {
        return !State->Studio->GetRecordingStatus().PendingErasures;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
    {
        TestEqual(TEXT("Deletion complete"), State->Studio->GetRecordingStatus().Phase, FString(TEXT("Erased")));
        TestTrue(TEXT("Explicit regrant"), State->Studio->StartLocalRecording(TEXT("synthetic-upper")).IsValid());
        const auto Other = MakeShared<FCollision>();
        State->Stream->AddSink(Other);
        State->Studio->StopLocalRecording();
        TestFalse(TEXT("No takeover"), State->Studio->StartLocalRecording(TEXT("synthetic-upper")).IsValid());
        TestTrue(TEXT("Replacement kept"), State->Stream->GetSinks().Num() == 1 &&
            &State->Stream->GetSinks()[0].Get() == &Other.Get());
        const auto Folder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealExtendedAnalytics"), State->Project);
        const auto Capture = State->Id.ToString(EGuidFormats::DigitsWithHyphensLower);
        auto& Files = IFileManager::Get();
        TestFalse(TEXT("No journal"), Files.DirectoryExists(*FPaths::Combine(Folder, TEXT("Sessions"), Capture)));
        const auto Marker = FPaths::Combine(Folder, TEXT("Erased"), Capture + TEXT(".erased"));
        TestTrue(TEXT("Suppression marker"), Files.FileExists(*Marker));
        // Delete only synthetic test markers and the newly generated directories if empty.
        Files.Delete(*Marker);
        const auto RevokedMarker = FPaths::Combine(Folder, TEXT("Erased"),
            State->Revoked.ToString(EGuidFormats::DigitsWithHyphensLower) + TEXT(".erased"));
        if (Files.FileExists(*RevokedMarker)) Files.Delete(*RevokedMarker);
        Files.DeleteDirectory(*FPaths::Combine(Folder, TEXT("Sessions")), false, false);
        Files.DeleteDirectory(*FPaths::Combine(Folder, TEXT("Erased")), false, false);
        Files.DeleteDirectory(*Folder, false, false);
    }));
    return true;
}
#endif
#endif
