// Copyright Moon Punch Games. All Rights Reserved.
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, ExtendedMetaTesting)

#if WITH_DEV_AUTOMATION_TESTS
#include "EMetaSubsystem.h"
#include "EFFoundationVersion.h"
#include "EMetaAsyncAction.h"
#include "Engine/GameInstance.h"
#include "Testing/EFTestHelpers.h"
#include "Misc/AutomationTest.h"
#include "Analytics/EFAnalyticsSubsystem.h"
#include "Analytics/EFAnalyticsSettings.h"
#include "Messages/EFGameplayTrace.h"
#include "Messages/EFMessageSubsystem.h"

namespace EMetaTest
{
    class FFake final : public IEMetaBridge
    {
    public:
        FEMetaNotify Notify;
        TMap<FGuid,FEMetaDone> InFlight;
        TArray<FEMetaArgs> Sent;
        bool bAllowed = false;
        bool bTrackingAuthorized = false;
        TFunction<void()> OnSubmit;
        int32 Cancellations = 0;
        int32 Discards = 0;
        virtual void Start(UGameInstance*, FEMetaNotify InNotify) override { Notify = MoveTemp(InNotify); }
        virtual bool Supports(FName Op) const override { return Op != TEXT("Missing"); }
        virtual bool IsReady() const override { return true; }
        virtual bool TrackingPermitted() const override { return bTrackingAuthorized; }
        virtual void SetMeasurementAllowed(bool bIn, bool) override { bAllowed = bIn; }
        virtual void DiscardPending() override { ++Discards; }
        virtual void Execute(FGuid Id, FName Op, const FEMetaArgs& Args, FEMetaDone Done) override
        {
            if (Op == TEXT("Mobile.Event") || Op == TEXT("Mobile.Purchase"))
            {
                if (bAllowed)
                {
                    Sent.Add(Args);
                    if (OnSubmit)
                    {
                        auto Reenter = MoveTemp(OnSubmit);
                        Reenter();
                    }
                }
                Done(FEMetaReply());
            }
            else InFlight.Add(Id, MoveTemp(Done));
        }
        virtual void Cancel(FGuid) override { ++Cancellations; }
        virtual void Stop() override { Notify = nullptr; }
        void Reply(FGuid Id)
        {
            // Simulate a vendor delivering duplicate results even after cancellation.
            FEMetaReply Response;
            Response.Result = FEFResult::Success(TEXT("Test"));
            Response.Data.Add(TEXT("Token"), TEXT("synthetic-reply"));
            FEMetaDone Deliver = InFlight.FindChecked(Id);
            Deliver(Response);
            Deliver(Response);
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMetaLifecycleTest, "UnrealExtendedMeta.Runtime.Lifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEMetaLifecycleTest::RunTest(const FString&)
{
    TGuardValue<bool> NoAnalytics(GetMutableDefault<UEFAnalyticsSettings>()->bEnabled, false);
    auto First = MakeShared<EMetaTest::FFake>();
    auto Second = MakeShared<EMetaTest::FFake>();
    TArray<int32> Order;
    int32 Cancelled = 0;
    auto CatchCancel = [&Cancelled](FEMetaReply R) { Cancelled += R.Result.IsCancelled() ? 1 : 0; };
    {
        EFTest::FScopedGameInstance One, Two;
        auto* A = One.GetSubsystem<UEMetaSubsystem>();
        auto* B = Two.GetSubsystem<UEMetaSubsystem>();
        if (!TestNotNull(TEXT("First"),A) || !TestNotNull(TEXT("Second"),B)) return false;
        bool bRejected = false;
        A->Execute(TEXT("Quest.State"), {}, [&bRejected](FEMetaReply R){ bRejected = R.Result.HasCode(EFResultCodes::NotAvailable); });
        TestTrue(TEXT("Off profile unavailable"), bRejected);
        if (!A->AttachTestBridge(First) || !B->AttachTestBridge(Second)) return false;
        const FGuid Id1 = A->Execute(TEXT("Quest.State"),{},[&Order](FEMetaReply){ Order.Add(1); });
        const FGuid Id2 = A->Execute(TEXT("Quest.State"),{},[&Order](FEMetaReply){ Order.Add(2); });
        const FGuid Id3 = B->Execute(TEXT("Quest.State"),{}, CatchCancel);
        First->Reply(Id2);
        First->Reply(Id1);
        TestTrue(TEXT("Out of order once"), Order == TArray<int32>({2,1}));
        TestFalse(TEXT("Unrelated cancellation"),A->CancelRequest(Id3));
        TestTrue(TEXT("Cancel owner"),B->CancelRequest(Id3));
        Second->Reply(Id3);
        const FGuid Old = A->Execute(TEXT("Quest.State"),{},CatchCancel);
        First->Notify(TEXT("AccountChanged"), FEMetaReply());
        First->Reply(Old);
        int32 Timeouts = 0;
        auto CountTimeout = [&Timeouts](FEMetaReply Reply)
        {
            if (Reply.Result.IsTimedOut() && Reply.Data.IsEmpty()) ++Timeouts;
        };
        const FGuid Late = A->Execute(TEXT("Quest.State"), {}, CountTimeout);
        A->Requests.FindChecked(Late).Deadline = 0.0;
        First->Reply(Late);
        const FGuid Expired = A->Execute(TEXT("Quest.State"), {}, CountTimeout);
        A->Requests.FindChecked(Expired).Deadline = 0.0;
        A->Tick(0.f);
        First->Reply(Expired);
        TestEqual(TEXT("Late replies and ticker each time out once"), Timeouts, 2);
        UEMetaAsyncAction* Node = UEMetaAsyncAction::MetaRequest(One.Get(), TEXT("Quest.State"), {});
        Node->Activate();
        TestTrue(TEXT("Blueprint proxy owns an active request"), Node->IsActive());
        Node->Cancel();
        TestTrue(TEXT("Blueprint cancellation released request"), Node->IsFinished() && A->Requests.IsEmpty());
        UEMetaAsyncAction* LoginNode = UEMetaAsyncAction::MetaLogin(One.Get());
        A->Execute(TEXT("Quest.State"), {}, [LoginNode](FEMetaReply) { LoginNode->Cancel(); });
        LoginNode->Activate();
        TestTrue(TEXT("Reentrant Blueprint cancellation released login"),
            LoginNode->IsFinished() && !A->IdentityRequest.IsValid() && A->Requests.IsEmpty());
        UEMetaAsyncAction* InvalidPhoto = UEMetaAsyncAction::MetaSharePhoto(One.Get(), {});
        InvalidPhoto->Activate();
        TestTrue(TEXT("Invalid photo fails before dispatch"), InvalidPhoto->IsFinished() && A->Requests.IsEmpty());
        B->Execute(TEXT("Quest.State"),{},CatchCancel);
    }
    TestEqual(TEXT("Cancel, user transition and shutdown"),Cancelled,3);
    return true;
}

#if !UE_BUILD_SHIPPING
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMetaTraceTest, "UnrealExtendedMeta.Runtime.Trace",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEMetaTraceTest::RunTest(const FString&)
{
    TGuardValue<bool> NoAnalytics(GetMutableDefault<UEFAnalyticsSettings>()->bEnabled, false);
    TArray<FEFGameplayTraceEntry> Rows;
    uint64 DuringReply = 0;
    EFTest::FScopedGameInstance Game;
    auto* Meta = Game.GetSubsystem<UEMetaSubsystem>();
    auto Fake = MakeShared<EMetaTest::FFake>();
    if (!Meta || !Meta->AttachTestBridge(Fake)) return false;
    const auto Handle = EFGameplayTrace::OnRecord().AddLambda([&](const UGameInstance* Owner, const FEFGameplayTraceEntry& Row)
    {
        if (Owner == Game.Get() && Row.Stage.StartsWith(TEXT("Meta."))) Rows.Add(Row);
    });
    const auto Before = EFGameplayTrace::CurrentId();
    const FGuid First = Meta->Execute(TEXT("synthetic-operation"), {{TEXT("private"), TEXT("synthetic-argument")}},
        [&DuringReply](FEMetaReply) { DuringReply = EFGameplayTrace::CurrentId(); });
    const FGuid Second = Meta->Execute(TEXT("Quest.State"), {}, {});
    Meta->CancelRequest(Second);
    Fake->Reply(First);
    Fake->Reply(Second);
    const auto After = EFGameplayTrace::CurrentId();
    EFGameplayTrace::OnRecord().Remove(Handle);
    if (!TestEqual(TEXT("One start and terminal row per request"), Rows.Num(), 4)) return false;
    TestTrue(TEXT("Correlated by operation"), Rows[0].Operation && Rows[0].Operation == Rows[3].Operation &&
        Rows[1].Operation == Rows[2].Operation && Rows[1].Operation != Rows[0].Operation);
    TestTrue(TEXT("Submission scope restored for completion only"), DuringReply && DuringReply == Rows[0].Id && Before == After);
    TestTrue(TEXT("Outcomes"), Rows[2].Outcome == EEFTraceOutcome::Skipped && Rows[3].Outcome == EEFTraceOutcome::Accepted);
    const FString Json = EFGameplayTrace::ToJson(Rows, 0);
    TestFalse(TEXT("No operation, arguments or reply data"), Json.Contains(TEXT("synthetic-")) ||
        Json.Contains(TEXT("Quest.State")) || Json.Contains(TEXT("\"private\"")) || Json.Contains(TEXT("\"Token\"")));
    int32 Dropped = -1;
    TArray<FEFGameplayTraceEntry> Imported;
    if (!TestTrue(TEXT("Inspector accepts the complete trace"), EFGameplayTrace::FromJson(Json, Imported, Dropped)
        && Dropped == 0 && Imported.Num() == Rows.Num())) return false;
    for (int32 Index = 0; Index < Imported.Num(); ++Index)
    {
        const auto& Event = Imported[Index];
        TestTrue(TEXT("Trace keeps only the expected status and correlation"),
            Event.Id == Rows[Index].Id && Event.Operation == Rows[Index].Operation &&
            Event.Outcome == Rows[Index].Outcome &&
            Event.Stage == (Index < 2 ? TEXT("Meta.Request") : TEXT("Meta.Result")) &&
            Event.Detail == (Index < 2 ? TEXT("Started") : Index == 2 ? TEXT("Cancelled") : TEXT("Completed")));
    }
    return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMetaConsentTest, "UnrealExtendedMeta.Analytics.PermissionWindow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEMetaConsentTest::RunTest(const FString&)
{
    auto* Settings = GetMutableDefault<UEFAnalyticsSettings>();
    TGuardValue<bool> Enabled(Settings->bEnabled, true);
    TGuardValue<bool> MemoryOnly(Settings->bRememberConsent, false);
    TGuardValue<bool> RequireDecision(Settings->bRequireConsent, true);
    TGuardValue<int32> BatchSize(Settings->MaxBatchSize, 20);
    const FGameplayTag Parent = FGameplayTag::RequestGameplayTag(TEXT("Extended.Meta"));
    TGuardValue<TArray<FGameplayTag>> Forwarding(Settings->ForwardedMessageChannels, TArray<FGameplayTag>{Parent});
    TArray<FName> Excluded = Settings->DisabledSinks;
    Excluded.Remove(TEXT("MetaAppEvents"));
    for (const TCHAR* Name : {TEXT("Http"), TEXT("File"), TEXT("Log"), TEXT("Firebase"), TEXT("PlayFab")})
        Excluded.AddUnique(FName(Name));
    TGuardValue<TArray<FName>> Disabled(Settings->DisabledSinks, Excluded);
    EFTest::FScopedGameInstance Game;
    auto* Meta = Game.GetSubsystem<UEMetaSubsystem>();
    auto* Source = Game.GetSubsystem<UEFAnalyticsSubsystem>();
    auto Fake = MakeShared<EMetaTest::FFake>();
    if (!Meta || !Source || !Meta->AttachTestBridge(Fake)) return false;
    for (const auto& Other : Source->GetSinks()) Source->RemoveSink(Other->GetSinkName());
    TestTrue(TEXT("Unknown initially"),Source->GetConsent() == EEFAnalyticsConsent::Unknown);
    FEMetaReply PrivateData;
    PrivateData.Data.Add(TEXT("Token"), TEXT("synthetic-notice"));
    auto* Messages = Game.GetSubsystem<UEFMessageSubsystem>();
    if (!Messages) return false;
    const auto States = MakeShared<TArray<FName>>();
    Messages->RegisterListener<FEMetaStateChange>(FGameplayTag::RequestGameplayTag(TEXT("Extended.Meta.State")),
        [States](FGameplayTag, const FEMetaStateChange& State) { States->Add(State.Kind); });
    Fake->Notify(TEXT("Quest.Join"), PrivateData);
    Fake->Notify(TEXT("unknown-notification"), PrivateData);
    TestTrue(TEXT("Only the recognized state was published, once"),
        States->Num() == 1 && (*States)[0] == TEXT("Quest.Join"));
    Fake->Notify(TEXT("Quest.Ready"), PrivateData);
    Fake->Notify(TEXT("Quest.Ready"), PrivateData);
    Fake->Notify(TEXT("Quest.Join"), PrivateData);
    TestTrue(TEXT("Readiness is a state, identical join requests are individual events"),
        States->Num() == 3 && (*States)[1] == TEXT("Quest.Ready") && (*States)[2] == TEXT("Quest.Join"));
    const auto& Recent = Source->GetRecentEvents();
    if (!TestTrue(TEXT("Parent forwarding reached Analytics"), !Recent.IsEmpty() && Recent.Last().Name == TEXT("Extended.Meta.State")))
        return false;
    for (const auto& Attr : Recent.Last().Attributes)
        TestFalse(TEXT("Notifications exclude private payload"), Attr.Value.Contains(TEXT("synthetic-notice")));
    const FEMetaArgs Tutorial = {{TEXT("tutorial_id"),TEXT("start")},{TEXT("private"),TEXT("discard")}};
    Source->RecordEvent(TEXT("tutorial_completed"), Tutorial);
    Meta->SetMeasurementAllowed(true, true, true, false);
    TestFalse(TEXT("Unknown cannot collect"),Fake->bAllowed);
    Source->SetConsent(EEFAnalyticsConsent::Granted);
    TestEqual(TEXT("Old events not replayed"),Fake->Sent.Num(),0);
    Meta->SetMeasurementAllowed(false);
    Source->RecordEvent(TEXT("tutorial_completed"), Tutorial);
    Meta->SetMeasurementAllowed(true, true, true, false);
    Source->RecordEvent(TEXT("tutorial_completed"), Tutorial);
    Source->RecordEvent(TEXT("unsolicited"), Tutorial);
    const FEMetaArgs Purchase = {{TEXT("amount"),TEXT("3.50")},{TEXT("currency"),TEXT("USD")},{TEXT("event_id"),TEXT("test-1")}};
    Source->RecordEvent(TEXT("purchase_confirmed"), Purchase);
    Source->RecordEvent(TEXT("purchase_confirmed"), Purchase);
    Source->Flush();
    TestEqual(TEXT("One tutorial and one purchase"), Fake->Sent.Num(),2);
    if (!Fake->Sent.IsEmpty()) TestFalse(TEXT("Filtered fields"), Fake->Sent[0].Contains(TEXT("private")));
    Meta->SetMeasurementAllowed(false);
    TestFalse(TEXT("Disabled native"),Fake->bAllowed);
    TestEqual(TEXT("Discarded"),Fake->Discards,2);
    Source->RecordEvent(TEXT("tutorial_completed"), Tutorial);
    Meta->SetMeasurementAllowed(true, true, true, false);
    Source->Flush();
    TestEqual(TEXT("No replay"),Fake->Sent.Num(),2);
    Source->SetConsent(EEFAnalyticsConsent::Denied);
    TestFalse(TEXT("Denied closes native gate"),Fake->bAllowed);
    Meta->SetMeasurementAllowed(true, true, true, false);
    Source->SetConsent(EEFAnalyticsConsent::Granted);
    TestFalse(TEXT("No implied measurement permission"),Fake->bAllowed);
    Meta->SetMeasurementAllowed(true, true, true, false);
    Meta->SetMeasurementAllowed(true, false, true, false);
    TestFalse(TEXT("Age not approved"), Fake->bAllowed);
    Meta->SetMeasurementAllowed(true, true, false, false);
    TestFalse(TEXT("Region not approved"), Fake->bAllowed);
    Meta->SetMeasurementAllowed(true, true, true, true);
    TestFalse(TEXT("Tracking authorization absent"), Fake->bAllowed);
    Fake->bTrackingAuthorized = true;
    Meta->SetMeasurementAllowed(true, true, true, true);
    TestTrue(TEXT("Tracking authorized"), Fake->bAllowed);
    Fake->bTrackingAuthorized = false;
    Source->RecordEvent(TEXT("tutorial_completed"), Tutorial);
    Source->Flush();
    TestEqual(TEXT("Revoked before flush"), Fake->Sent.Num(), 2);
    Meta->SetMeasurementAllowed(false);
    Meta->SetMeasurementAllowed(true, true, true, false);
    Fake->OnSubmit = [Source, Meta, Tutorial]()
    {
        Meta->SetMeasurementAllowed(false);
        Source->RecordEvent(TEXT("tutorial_completed"), Tutorial);
        Meta->SetMeasurementAllowed(true, true, true, false);
        Source->Flush();
    };
    Source->RecordEvent(TEXT("tutorial_completed"), Tutorial);
    Source->RecordEvent(TEXT("tutorial_completed"), Tutorial);
    Source->Flush();
    TestEqual(TEXT("Reentrant flush stops old batch and skips gap"), Fake->Sent.Num(), 3);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
    Source->RecordEvent(TEXT("tutorial_completed"), Tutorial);
    Source->SetUserId(TEXT("new-local-account"));
    TestFalse(TEXT("Foundation account changes close measurement immediately"), Fake->bAllowed);
    Meta->SetMeasurementAllowed(true, true, true, false);
    Source->Flush();
    TestEqual(TEXT("A fresh grant never sends the prior account batch"), Fake->Sent.Num(), 3);
#endif
    const FGuid Login = Meta->Execute(TEXT("Mobile.Login"),{},[](FEMetaReply){});
    TestFalse(TEXT("Login closes prior account window"), Fake->bAllowed);
    Meta->SetMeasurementAllowed(true, true, true, false);
    TestFalse(TEXT("No grants during an account change"), Fake->bAllowed);
    TestFalse(TEXT("No overlapping login"), Meta->Execute(TEXT("Mobile.Login"), {}, [](FEMetaReply){}).IsValid());
    Fake->Reply(Login);
    TestFalse(TEXT("No queued measurement decision inherited by new account"), Fake->bAllowed);
    Meta->SetMeasurementAllowed(true, true, true, false);
    Source->RecordEvent(TEXT("TUTORIAL_COMPLETED"), Tutorial);
    Source->RecordEvent(TEXT("registration_completed"), {{TEXT("method"),TEXT("EMAIL")}});
    Source->Flush();
    TestEqual(TEXT("Allowlist is case-sensitive"), Fake->Sent.Num(), 3);
    Source->RemoveSink(TEXT("MetaAppEvents"));
    TestFalse(TEXT("Detect externally removed sink"), Meta->IsMeasurementActive());
    Meta->SetMeasurementAllowed(false);
    Settings->DisabledSinks.Add(TEXT("MetaAppEvents"));
    Meta->SetMeasurementAllowed(true, true, true, false);
    TestFalse(TEXT("Disabled sink"),Fake->bAllowed);
    for (const TCHAR* Command : {TEXT("Mobile.Event"), TEXT("Mobile.Purchase"), TEXT("Mobile.Start"), TEXT("Mobile.Flush")})
    {
        bool bFailed = false;
        Meta->Execute(Command, Tutorial, [&bFailed](FEMetaReply R){ bFailed = R.Result.HasCode(EFResultCodes::NotAvailable); });
        TestTrue(TEXT("No direct reporting or SDK startup"), bFailed);
    }
    return true;
}
#endif
