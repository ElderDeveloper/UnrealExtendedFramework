// Copyright Moon Punch Games. All Rights Reserved.
#include "EAStudioLibrary.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Analytics.h"
#include "Analytics/EFAnalyticsSettings.h"
#include "Analytics/EFAnalyticsSubsystem.h"
#include "EAStudioSettings.h"
#include "EFFoundationVersion.h"
#include "HAL/FileManager.h"
#include "Interfaces/IAnalyticsProvider.h"
#include "Messages/EFMessageSubsystem.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "Testing/EFTestHelpers.h"

namespace EAStudioTests
{
    UE_DEFINE_GAMEPLAY_TAG_STATIC(ForwardRoot, "Extended.Test.Studio");
    UE_DEFINE_GAMEPLAY_TAG_STATIC(ForwardChild, "Extended.Test.Studio.Zoom");
    UE_DEFINE_GAMEPLAY_TAG_STATIC(ForwardOverlap, "Extended.Test.Studio.Reward");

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
        UEAStudioSettings* StudioSettings = GetMutableDefault<UEAStudioSettings>();
        TGuardValue<TArray<FEAStudioActionMapping>> Owners{StudioSettings->ActionOwners, TArray<FEAStudioActionMapping>()};

        void Map(const TCHAR* Key, EEAStudioActionOwner Owner, FGameplayTag Tag = {})
        {
            auto& Rule = StudioSettings->ActionOwners.AddDefaulted_GetRef();
            Rule.ActionKey = Key;
            Rule.Owner = Owner;
            Rule.MessageChannel = Tag;
        }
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioActionOwnerTest, "UnrealExtendedAnalytics.Runtime.ActionOwners",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioActionOwnerTest::RunTest(const FString&)
{
    using namespace EAStudioTests;
    using EOwner = EEAStudioActionOwner;
    FIsolatedSettings Policy;
    Policy.Settings->ForwardedMessageChannels = {ForwardRoot.GetTag(), ForwardOverlap.GetTag()};
    Policy.Map(TEXT("design_event/ui/zoom"), EOwner::ForwardedMessage, ForwardChild.GetTag());
    Policy.Map(TEXT("resource_source/gold/win"), EOwner::ForwardedMessage, ForwardOverlap.GetTag());
    Policy.Map(TEXT("resource_sink/gold/shop"), EOwner::Helper, ForwardChild.GetTag());
    Policy.Map(TEXT("attempt/harbor"), EOwner::External);
    Policy.Map(TEXT("attempt/intro"), EOwner::Helper);
    Policy.Map(TEXT("attempt/intro"), EOwner::External);
    Policy.Map(TEXT("attempt/missing"), EOwner::ForwardedMessage);
    EFTest::FScopedGameInstance Game;
    auto* Stream = Isolate(Game);
    auto* Studio = Game.GetSubsystem<UEAStudioSubsystem>();
    auto* Messages = Game.GetSubsystem<UEFMessageSubsystem>();
    if (!TestNotNull(TEXT("Foundation"), Stream) || !TestNotNull(TEXT("Studio"), Studio) ||
        !TestNotNull(TEXT("Messages"), Messages)) return false;
    Policy.Settings->bEnabled = true;
    Stream->SetConsent(EEFAnalyticsConsent::Granted);
    if (!TestTrue(TEXT("Explicit grant"), Studio->BeginInstrumentation())) return false;
    const auto& Events = Stream->GetRecentEvents();
    const int32 Start = Events.Num();
    TestTrue(TEXT("Parent forwards the actual child tag"),
        Studio->GetActionOwner(TEXT("design_event/ui/zoom")) == EOwner::ForwardedMessage);
    TestFalse(TEXT("Helper first is suppressed before sequencing"),
        UEAStudioLibrary::RecordDesignEvent(Game.Get(), TEXT("ui"), TEXT("zoom"), 1, TEXT("steps")));
    Messages->BroadcastMessage(ForwardChild.GetTag(), FInstancedStruct());
    TestFalse(TEXT("Helper after message is suppressed too"),
        Studio->RecordDesignEvent(TEXT("ui"), TEXT("zoom"), 1, TEXT("steps")));
    if (!TestEqual(TEXT("One Foundation event for both paths"), Events.Num() - Start, 1)) return false;
    TestTrue(TEXT("The message owns its original name"), Events.Last().Name == ForwardChild.GetTag().ToString());
    const int64 Sequence = Events.Last().Sequence;
    Messages->BroadcastMessage(ForwardChild.GetTag(), FInstancedStruct());
    TestTrue(TEXT("A second genuine action survives"), Events.Num() - Start == 2 && Events.Last().Sequence == Sequence + 1);

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
    TestTrue(TEXT("One owner for overlapping roots"),
        Studio->GetActionOwner(TEXT("resource_source/gold/win")) == EOwner::ForwardedMessage);
    Messages->BroadcastMessage(ForwardOverlap.GetTag(), FInstancedStruct());
    TestEqual(TEXT("One entry for a parent and child selection"), Events.Num() - Start, 3);
    const int32 ExpectedEvents = 3;
    const FString Conflicts = TEXT("Conflict=3");
#else
    TestTrue(TEXT("Older versions detect an overlapping binding"),
        Studio->GetActionOwner(TEXT("resource_source/gold/win")) == EOwner::Conflict);
    const int32 ExpectedEvents = 2;
    const FString Conflicts = TEXT("Conflict=4");
#endif
    TestTrue(TEXT("Conflicting helper, duplicate rule and missing tag"),
        Studio->GetActionOwner(TEXT("resource_sink/gold/shop")) == EOwner::Conflict &&
        Studio->GetActionOwner(TEXT("attempt/intro")) == EOwner::Conflict &&
        Studio->GetActionOwner(TEXT("attempt/missing")) == EOwner::Conflict);
    class FTestMetaSink final : public IEFAnalyticsSink
    {
    public:
        FName GetSinkName() const override { return TEXT("MetaAppEvents"); }
        void SendEvents(const TArray<FEFAnalyticsEvent>&) override {}
    };
    TGuardValue<TArray<FName>> Disabled(Policy.Settings->DisabledSinks, TArray<FName>());
    Stream->AddSink(MakeShared<FTestMetaSink>());
    const FString Summary = Studio->GetDestinationSummary();
    TestTrue(TEXT("The Meta sink is identified"), Summary.Contains(TEXT("MetaAppEvents")));
    Stream->RemoveSink(TEXT("MetaAppEvents"));
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
    TestTrue(TEXT("Two configured channels share one active root"),
        Summary.Contains(TEXT("forwarded channels=2")) && Summary.Contains(TEXT("Active forwarding roots=1")));
#endif
    TestTrue(TEXT("Warning counts without arbitrary identifiers"), Summary.Contains(Conflicts) &&
        Summary.Contains(TEXT("Warning")) && !Summary.Contains(TEXT("zoom")) && !Summary.Contains(TEXT("harbor")));
    TestFalse(TEXT("No grant through overlap"), Studio->RecordResourceSource(TEXT("gold"), 1, TEXT("win")));
    TestFalse(TEXT("Explicit Helper cannot override live forwarding"), Studio->RecordResourceSink(TEXT("gold"), 1, TEXT("shop")));
    TestFalse(TEXT("Conflicting attempts never open"), Studio->IsAttemptActive(Studio->StartAttempt(TEXT("intro"))));
    TestFalse(TEXT("External owns both ends of an attempt"), Studio->IsAttemptActive(Studio->StartAttempt(TEXT("harbor"))));
    TestEqual(TEXT("Blocked calls never reached Foundation"), Events.Num() - Start, ExpectedEvents);
    TestTrue(TEXT("Currency direction matters"), Studio->RecordResourceSink(TEXT("gold"), 1, TEXT("win")));
    TestTrue(TEXT("Codes are case-sensitive"), Studio->RecordDesignEvent(TEXT("ui"), TEXT("Zoom"), 1, TEXT("steps")));
    TestTrue(TEXT("Unmapped attempts keep their terminals"), Studio->CompleteAttempt(Studio->StartAttempt(TEXT("lake")), 5));

    Policy.StudioSettings->ActionOwners.Reset();
    Policy.Map(TEXT("design_event//invalid"), EOwner::External);
    TestFalse(TEXT("Live bindings survive edits"), Studio->RecordDesignEvent(TEXT("ui"), TEXT("zoom"), 1, TEXT("steps")));
    Policy.Settings->bEnabled = false;
    EFTest::FScopedGameInstance Other;
    auto* OtherStream = Isolate(Other);
    auto* OtherStudio = Other.GetSubsystem<UEAStudioSubsystem>();
    if (!OtherStream || !OtherStudio) return false;
    Policy.Settings->bEnabled = true;
    OtherStream->SetConsent(EEFAnalyticsConsent::Granted);
    TestTrue(TEXT("Malformed policy blocks helpers in new instance only"),
        OtherStudio->BeginInstrumentation() && OtherStudio->GetDestinationSummary().Contains(TEXT("invalid key")) &&
        !OtherStudio->RecordResourceSink(TEXT("gold"), 1, TEXT("win")) &&
        Studio->RecordResourceSink(TEXT("gold"), 1, TEXT("win")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioProviderTest, "UnrealExtendedAnalytics.Runtime.ProviderCoexistence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioProviderTest::RunTest(const FString&)
{
    // Create a real local provider before the game starts. Never instantiate the project's configured SDK.
    const FName Original = FAnalytics::ConfigFromIni::GetDefaultProviderModuleName();
    const FString Folder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealExtendedAnalytics"),
        FGuid::NewGuid().ToString(EGuidFormats::Digits));
    const FString File = FPaths::Combine(Folder, TEXT("provider.json"));
    ON_SCOPE_EXIT
    {
        IFileManager::Get().Delete(*File, false, false);
        IFileManager::Get().DeleteDirectory(*Folder, false, false);
    };
    auto Provider = FAnalytics::Get().CreateAnalyticsProvider(TEXT("AnalyticsLog"),
        FAnalyticsProviderConfigurationDelegate::CreateLambda([Folder](const FString& Key, bool) -> FString
        {
            if (Key == TEXT("FolderPath")) return Folder;
            if (Key == TEXT("FileName")) return TEXT("provider.json");
            return {};
        }));
    if (!TestTrue(TEXT("Unreal AnalyticsLog provider active"), Provider.IsValid() && Provider->StartSession())) return false;
    Provider->RecordEvent(TEXT("provider_before"));
    EAStudioTests::FIsolatedSettings Policy;
    Policy.Map(TEXT("design_event/ui/open"), EEAStudioActionOwner::External);
    {
        EFTest::FScopedGameInstance Game;
        auto* Stream = EAStudioTests::Isolate(Game);
        auto* Studio = Game.GetSubsystem<UEAStudioSubsystem>();
        if (!Stream || !Studio) return false;
        Policy.Settings->bEnabled = true;
        Stream->SetConsent(EEFAnalyticsConsent::Granted);
        if (!TestTrue(TEXT("Host grant"), Studio->BeginInstrumentation())) return false;
        const int32 Start = Stream->GetRecentEvents().Num();
        Provider->RecordEvent(TEXT("provider_open"));
        TestFalse(TEXT("External owner excludes the helper"), Studio->RecordDesignEvent(TEXT("ui"), TEXT("open"), 1, TEXT("count")));
        TestTrue(TEXT("Other helpers remain active"), Studio->RecordDesignEvent(TEXT("ui"), TEXT("close"), 1, TEXT("count")));
        Stream->Flush();
        TestTrue(TEXT("No provider interception"), Stream->GetRecentEvents().Num() == Start + 1 &&
            Stream->GetRecentEvents().Last().Name == TEXT("design_event"));
    }
    Provider->RecordEvent(TEXT("provider_after"));
    Provider->EndSession();
    Provider.Reset();
    FString Data;
    TestTrue(TEXT("Provider outlives Studio and receives only its own calls"), FFileHelper::LoadFileToString(Data, *File) &&
        Data.Contains(TEXT("provider_before")) && Data.Contains(TEXT("provider_open")) &&
        Data.Contains(TEXT("provider_after")) && !Data.Contains(TEXT("design_event")));
    TestTrue(TEXT("Default provider selection unchanged"), FAnalytics::ConfigFromIni::GetDefaultProviderModuleName() == Original);
    return true;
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
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
    TestTrue(TEXT("New scope before account switch"), Studio->BeginInstrumentation());
    const auto BeforeRoundTrip = Studio->StartAttempt(TEXT("intro"));
    const int64 Last = A->GetLastSequence();
    A->SetUserId(TEXT("synthetic-account"));
    TestTrue(TEXT("Same ID leaves attempt active"), Studio->IsAttemptActive(BeforeRoundTrip));
    bool bReopened = false;
    const auto Handle = A->OnCaptureInvalidated.AddLambda([Studio, &bReopened]()
    {
        bReopened |= Studio->BeginInstrumentation();
    });
    A->SetUserId(TEXT("synthetic-ACCOUNT"));
    A->SetUserId(TEXT("synthetic-account"));
    A->OnCaptureInvalidated.Remove(Handle);
    TestFalse(TEXT("No regrant inside account change"), bReopened);
    TestFalse(TEXT("Round trip without events invalidates attempt"), Studio->IsAttemptActive(BeforeRoundTrip));
    TestFalse(TEXT("Scope stays closed"), Studio->RecordResourceSource(TEXT("gold"), 1, TEXT("test")));
    TestEqual(TEXT("Account changes add no rows"), A->GetLastSequence(), Last);
    TestTrue(TEXT("Other instance retains its grant"), UEAStudioLibrary::RecordResourceSource(Two.Get(), TEXT("gold"), 1, TEXT("test")));
    TestTrue(TEXT("Fresh permission after switch"), Studio->BeginInstrumentation());
    A->SetUserId(FString());
    TestFalse(TEXT("Logout closes the scope"), Studio->RecordResourceSource(TEXT("gold"), 1, TEXT("test")));
#endif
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
    FGuid AttemptId = FGuid::NewGuid();
    {
        TGuardValue<FString> Missing(State->Config->ProjectId, FString());
        const auto Invalid = Studio->TryStartLocalRecording(Account, AttemptId);
        TestTrue(TEXT("Invalid config explains rejection and clears ID"),
            Invalid.HasCode(EFResultCodes::InvalidArgument) && !AttemptId.IsValid());
    }
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
    const auto Mismatch = Studio->TryStartLocalRecording(TEXT("synthetic-UPPER"), AttemptId);
    TestTrue(TEXT("Reject case mismatch before opening a writer, without exposing either ID"),
        Mismatch.HasCode(TEXT("AccountMismatch")) && !AttemptId.IsValid() &&
        !Mismatch.ToString().Contains(TEXT("synthetic")) && !Studio->GetRecordingStatus().CaptureId.IsValid());
#endif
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

    const auto StartResult = Studio->TryStartLocalRecording(Account, AttemptId);
    TestTrue(TEXT("First grant"), StartResult.IsSuccess() && StartResult.Source == TEXT("LocalAnalytics") && AttemptId.IsValid());
    const auto Duplicate = Studio->TryStartLocalRecording(Account, AttemptId);
    TestTrue(TEXT("Repeated start explains rejection"), Duplicate.HasCode(TEXT("AlreadyRecording")) && !AttemptId.IsValid());
    A->SetUserId(Account);
    TestTrue(TEXT("Same ID leaves recording active"), Studio->GetRecordingStatus().Phase == TEXT("Recording"));
    A->RecordEvent(TEXT("level_started"), {{TEXT("level"), TEXT("first")}});
    A->SetUserId(TEXT("synthetic-UPPER"));
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
    TestFalse(TEXT("Account switch closes recording before another row or flush"),
        Studio->GetRecordingStatus().Phase == TEXT("Recording"));
#endif
    A->RecordEvent(TEXT("level_started"), {{TEXT("level"), TEXT("foreign")}});
    A->Flush();
    TestFalse(TEXT("Mixed-account batch closes without accepting either row"),
        Studio->GetRecordingStatus().Phase == TEXT("Recording"));
    TestEqual(TEXT("No row persisted"), Studio->GetRecordingStatus().Recorded, int64(0));
    A->SetUserId(Account);
    A->RecordEvent(TEXT("level_started"), {{TEXT("level"), TEXT("before_regrant")}});
    TestTrue(TEXT("Fresh grant"), Studio->StartLocalRecording(Account).IsValid());
    A->Flush();
    TestEqual(TEXT("Grant excludes the previous queue"), Studio->GetRecordingStatus().Recorded, int64(0));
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
    // Exercise just this instance. Broadcasting the process-wide delegates would affect other editor sessions.
    Settings->MaxBatchSize = 50;
    A->RecordEvent(TEXT("design_event"), {{TEXT("category"), TEXT("still_batched")}});
    Studio->HandleRecordingBackground();
    TestTrue(TEXT("Background closes the local gate"), Studio->GetRecordingStatus().Phase != TEXT("Recording"));
    TestFalse(TEXT("No grants while suspended"), Studio->StartLocalRecording(Account).IsValid());
    TestEqual(TEXT("Background leaves other sinks' batch alone"), A->GetPendingEventCount(), 1);
    Studio->HandleRecordingForeground();
    TestTrue(TEXT("Foreground cannot renew the host grant"), Studio->GetRecordingStatus().Phase != TEXT("Recording"));
    A->RecordEvent(TEXT("design_event"), {{TEXT("category"), TEXT("after_resume")}});
    A->Flush();
    ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("journal seal"), [State]()
    {
        const auto Status = State->Studio->GetRecordingStatus();
        return Status.Phase != TEXT("Stopping") && !Status.PendingErasures;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
    {
        const auto Result = State->Studio->GetRecordingStatus();
        TestEqual(TEXT("Clean seal"), Result.Phase, FString(TEXT("Sealed")));
        TestTrue(TEXT("Delivered rows reached a checkpoint"), Result.LastFlushUnix > 0);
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
            !Data.Contains(TEXT("still_batched")) && !Data.Contains(TEXT("after_resume")) &&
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
        FGuid Rejected;
        const auto Conflict = State->Studio->TryStartLocalRecording(TEXT("synthetic-upper"), Rejected);
        TestTrue(TEXT("Reports owner conflict without takeover"), Conflict.HasCode(TEXT("SinkConflict")) && !Rejected.IsValid());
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
