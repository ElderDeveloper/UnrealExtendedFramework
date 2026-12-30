// Copyright Moon Punch Games. All Rights Reserved.
#include "EAStudioLibrary.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Analytics/EFAnalyticsSettings.h"
#include "Analytics/EFAnalyticsSubsystem.h"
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

    static UEFAnalyticsSubsystem* Isolate(const EFTest::FScopedGameInstance& Game)
    {
        auto* Stream = Game.GetSubsystem<UEFAnalyticsSubsystem>();
        if (Stream)
            for (const auto& Sink : Stream->GetSinks()) Stream->RemoveSink(Sink->GetSinkName());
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
#endif
