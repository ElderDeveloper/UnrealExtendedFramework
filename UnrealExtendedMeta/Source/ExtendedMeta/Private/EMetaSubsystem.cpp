// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaSubsystem.h"
#include "EMetaSettings.h"
#include "EMetaSink.h"
#include "EFFoundationVersion.h"
#include "Analytics/EFAnalyticsSettings.h"
#include "Async/Async.h"
#include "Engine/GameInstance.h"
#include "Messages/EFMessageSubsystem.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageCatalog.h"
#endif
#if !UE_BUILD_SHIPPING
#include "Messages/EFGameplayTrace.h"
#endif
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "NativeGameplayTags.h"
#include "Status/EFServiceStatus.h"
#include "Subsystems/EFSubsystems.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 9, "UnrealExtendedMeta");
class FExtendedMetaModule final : public FDefaultModuleImpl
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
public:
    void StartupModule() override
    {
        EFMessages::Register<FEMetaStateChange>(TEXT("Extended.Meta.State"), TEXT("ExtendedMeta"),
            false, {TEXT("Kind"), TEXT("bReady")});
    }

    void ShutdownModule() override
    {
        EFMessages::UnregisterOwner(TEXT("ExtendedMeta"));
    }
#endif
};
IMPLEMENT_MODULE(FExtendedMetaModule, ExtendedMeta)
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EMeta_State, "Extended.Meta.State");

namespace EMeta
{
    static TMap<FName, FFactory> Factories;
    static TWeakObjectPtr<UEMetaSubsystem> NativeOwner;

    bool Register(FName Profile, FFactory Factory)
    {
        check(IsInGameThread());
        if ((Profile != TEXT("Mobile") && Profile != TEXT("Quest")) || !Factory ||
            Profile != BuildProfile() || Factories.Contains(Profile)) return false;
        Factories.Add(Profile, MoveTemp(Factory));
        return true;
    }

    void Unregister(FName Profile) { Factories.Remove(Profile); }

    FName BuildProfile()
    {
#if defined(EMETA_PROFILE_MOBILE)
        return TEXT("Mobile");
#elif defined(EMETA_PROFILE_QUEST)
        return TEXT("Quest");
#elif defined(EMETA_PROFILE_SERVER)
        return TEXT("Server");
#else
        return TEXT("Off");
#endif
    }

    static bool MatchesBuild(const UEMetaSettings& S)
    {
        if (BuildProfile() == TEXT("Mobile"))
        {
            return S.bEvents == bool(EMETA_FEATURE_EVENTS) && S.bLogin == bool(EMETA_FEATURE_LOGIN)
                && S.bSharing == bool(EMETA_FEATURE_SHARING) && S.bAds == bool(EMETA_FEATURE_ADS)
                && !S.bXR;
        }
        if (BuildProfile() == TEXT("Quest"))
        {
            return S.bXR == bool(EMETA_FEATURE_XR) && !S.bEvents && !S.bLogin && !S.bSharing && !S.bAds;
        }
        return true;
    }

    static bool MeasurementOperation(FName Op)
    {
        return Op == TEXT("Mobile.Event") || Op == TEXT("Mobile.Purchase")
            || Op == TEXT("Mobile.Start") || Op == TEXT("Mobile.Flush");
    }

    static FEMetaReply Failure(const FEFResult& Result)
    {
        FEMetaReply Reply;
        Reply.Result = Result;
        return Reply;
    }
}

UEMetaSubsystem* UEMetaSubsystem::Get(const UObject* WorldContextObject)
{
    return EF::GetGameInstanceSubsystem<UEMetaSubsystem>(WorldContextObject);
}

FName UEMetaSubsystem::GetBuildProfile() const { return EMeta::BuildProfile(); }

void UEMetaSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    bStopping = false;
    Collection.InitializeDependency<UEFAnalyticsSubsystem>();
    Analytics = GetGameInstance()->GetSubsystem<UEFAnalyticsSubsystem>();
    if (Analytics.IsValid())
    {
        Analytics->OnConsentChanged.AddDynamic(this, &UEMetaSubsystem::ConsentChanged);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
        // A local account switch is a permission boundary even if Foundation consent stays granted.
        Analytics->OnCaptureInvalidated.AddWeakLambda(this, [this]()
        {
            bPermission = false;
            StopMeasurement();
        });
#endif
    }
    TWeakObjectPtr<UEMetaSubsystem> Weak(this);
    StatusHandle = FEFServiceStatusRegistry::Register(TEXT("Meta"), [Weak]()
    {
        FEFServiceStatus Out;
        if (const UEMetaSubsystem* Self = Weak.Get())
        {
            Out.State = !Self->bConfigured ? EEFServiceState::NotConfigured :
                !Self->Bridge ? EEFServiceState::Unavailable :
                Self->Bridge->IsReady() ? EEFServiceState::Ready : EEFServiceState::Starting;
            Out.Summary = FString::Printf(TEXT("%s, %d pending, measurement %s"), *Self->GetBuildProfile().ToString(),
                Self->Requests.Num(), Self->IsMeasurementActive() ? TEXT("on") : TEXT("off"));
        }
        return Out;
    });

    bConfigured = EMeta::MatchesBuild(*GetDefault<UEMetaSettings>());
    if (!bConfigured || IsRunningCommandlet() || IsRunningDedicatedServer()) return;
    if (const auto* Factory = EMeta::Factories.Find(GetBuildProfile()))
    {
        if (EMeta::NativeOwner.IsValid()) { bConfigured = false; return; }
        TSharedPtr<IEMetaBridge> Instance = (*Factory)();
        if (!Instance) { bConfigured = false; return; }
        EMeta::NativeOwner = this;
        bOwnsNative = true;
        Attach(MoveTemp(Instance));
    }
}

void UEMetaSubsystem::Attach(TSharedPtr<IEMetaBridge> InBridge)
{
    Bridge = MoveTemp(InBridge);
    TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UEMetaSubsystem::Tick), 0.25f);
    TWeakObjectPtr<UEMetaSubsystem> Weak(this);
    BackgroundHandle = FCoreDelegates::ApplicationWillEnterBackgroundDelegate.AddWeakLambda(this, [Weak]()
    {
        if (Weak.IsValid() && Weak->IsMeasurementActive()) Weak->Sink->Flush(false);
    });
    ForegroundHandle = FCoreDelegates::ApplicationHasEnteredForegroundDelegate.AddWeakLambda(this, [Weak]()
    {
        if (Weak.IsValid()) Weak->RefreshMeasurement();
    });
    // Startup and measurement changes can synchronously trigger teardown via a notification.
    const TSharedPtr<IEMetaBridge> Owner = Bridge;
    Owner->Start(GetGameInstance(), [Weak](FName Kind, FEMetaReply)
    {
        check(IsInGameThread());
        if (Weak.IsValid()) Weak->Receive(Kind);
    });
}

#if WITH_DEV_AUTOMATION_TESTS
bool UEMetaSubsystem::AttachTestBridge(TSharedPtr<IEMetaBridge> TestBridge)
{
    if (bStopping || Bridge || !TestBridge || GetBuildProfile() != TEXT("Off")) return false;
    Attach(MoveTemp(TestBridge));
    return true;
}
#endif

void UEMetaSubsystem::Receive(FName Kind)
{
    if (bStopping || bChangingAccount || !Bridge) return;
    if (Kind == TEXT("Mobile.Error"))
    {
        // A failed SDK start must not leave the per-account measurement gate open.
        SetMeasurementAllowed(false);
    }
    else if (Kind == TEXT("AccountChanged")) InvalidateAccount();
    else if (Kind != TEXT("Quest.Ready") && Kind != TEXT("Quest.Error") && Kind != TEXT("Quest.Join") && Kind != TEXT("Quest.Leave")
          && Kind != TEXT("Mobile.Ready") && Kind != TEXT("Mobile.Error")) return;
    if (bStopping || !Bridge) return;
    FEMetaStateChange Change;
    Change.Kind = Kind;
    Change.bReady = Kind != TEXT("Mobile.Error") && Kind != TEXT("Quest.Error") && Bridge->IsReady();
    // Ready/error are state edges. Join/leave are individual requests, even if their payloads match.
    const bool bReadiness = Kind == TEXT("Mobile.Ready") || Kind == TEXT("Mobile.Error") ||
        Kind == TEXT("Quest.Ready") || Kind == TEXT("Quest.Error");
    const bool bDuplicate = bReadiness && LastReadiness == Kind && bLastReady == Change.bReady;
    if (bReadiness)
    {
        LastReadiness = Kind;
        bLastReady = Change.bReady;
    }
    if (auto* Messages = UEFMessageSubsystem::Get(this); Messages && !bDuplicate)
    {
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
        Messages->PublishFrom(this, TAG_EMeta_State, Change);
#else
        Messages->BroadcastMessage(TAG_EMeta_State, Change);
#endif
    }
    OnStateChanged.Broadcast(Change);
}

EEMetaCapability UEMetaSubsystem::GetCapability(FName Operation) const
{
    if (!bConfigured) return EEMetaCapability::Misconfigured;
    if (!Bridge || !Bridge->Supports(Operation)) return EEMetaCapability::Excluded;
    if (bStopping || bChangingAccount || (IdentityRequest.IsValid() && Operation != TEXT("Mobile.Logout"))
        || (EMeta::MeasurementOperation(Operation) && !IsMeasurementActive()))
        return EEMetaCapability::Unavailable;
    return Bridge->IsReady() ? EEMetaCapability::Ready : EEMetaCapability::Initializing;
}

FGuid UEMetaSubsystem::Execute(FName Operation, const FEMetaArgs& Args, FEMetaDone Done)
{
    check(IsInGameThread());
#if !UE_BUILD_SHIPPING
    // Operation, arguments, replies and SDK diagnostics can all contain caller data.
    const auto Origin = EFGameplayTrace::Capture(this);
    if (Origin.Id)
    {
        Origin.Emit(TEXT("Meta.Request"), EEFTraceOutcome::Info, TEXT("Started"));
        Done = [Origin, Callback = MoveTemp(Done)](FEMetaReply Reply) mutable
        {
            EFGameplayTrace::FScope Scope(Origin);
            const FEFResult& R = Reply.Result;
            Origin.Emit(TEXT("Meta.Result"),
                R.IsSuccess() ? EEFTraceOutcome::Accepted : R.IsCancelled() ? EEFTraceOutcome::Skipped : EEFTraceOutcome::Rejected,
                R.IsSuccess() ? TEXT("Completed") : R.IsCancelled() ? TEXT("Cancelled") : R.IsTimedOut() ? TEXT("Timed out") : TEXT("Failed"));
            if (Callback) Callback(MoveTemp(Reply));
        };
    }
#endif
    if (bStopping || bChangingAccount || !Bridge || EMeta::MeasurementOperation(Operation)
        || (IdentityRequest.IsValid() && Operation != TEXT("Mobile.Logout"))
        || !Bridge->Supports(Operation))
    {
        if (Done) Done(EMeta::Failure(FEFResult::NotAvailable(TEXT("Meta"), TEXT("Operation unavailable in this profile"))));
        return FGuid();
    }
    const bool bCatalog = Args.Contains(TEXT("CatalogId"));
    if (bCatalog && (Args.Contains(TEXT("Id")) || (Operation != TEXT("Quest.Unlock") && Operation != TEXT("Quest.SubmitScore"))))
    {
        if (Done) Done(EMeta::Failure(FEFResult::InvalidArgument(TEXT("Meta"), TEXT("CatalogId requires a Quest unlock or score without Id"))));
        return {};
    }
    const bool bIdentity = Operation == TEXT("Mobile.Logout") || Operation == TEXT("Mobile.Login") || Operation == TEXT("Mobile.Restore");
    if (bIdentity) InvalidateAccount();
    if (bStopping || !Bridge)
    {
        if (Done) Done(EMeta::Failure(FEFResult::Cancelled(TEXT("Meta"))));
        return FGuid();
    }
    const FGuid RequestId = FGuid::NewGuid();
    if (bIdentity) IdentityRequest = RequestId;
    const float Configured = GetDefault<UEMetaSettings>()->RequestTimeoutSeconds;
    const float Limit = FMath::IsFinite(Configured) ? FMath::Clamp(Configured, 1.f, 600.f) : 90.f;
    Requests.Add(RequestId, FRequest{Pending.Add(MoveTemp(Done)), FPlatformTime::Seconds() + Limit, Generation, Limit, {}});
    if (bCatalog) StartCatalogWrite(RequestId, Operation, Args, Limit);
    else Dispatch(RequestId, Operation, Args);
    return RequestId;
}

void UEMetaSubsystem::Dispatch(FGuid RequestId, FName Operation, const FEMetaArgs& Args)
{
    const TSharedPtr<IEMetaBridge> Owner = Bridge;
    Owner->Execute(RequestId, Operation, Args, [Weak = TWeakObjectPtr<UEMetaSubsystem>(this), RequestId](FEMetaReply Reply)
    {
        check(IsInGameThread());
        if (Weak.IsValid()) Weak->Complete(RequestId, MoveTemp(Reply));
    });
}

void UEMetaSubsystem::Complete(FGuid RequestId, FEMetaReply Reply)
{
    FRequest Request;
    if (!Requests.RemoveAndCopyValue(RequestId, Request)) return;
    if (IdentityRequest == RequestId) IdentityRequest.Invalidate();
    const auto Outcome = EMetaPolicy::Completion(bStopping, Request.Generation == Generation, Request.Deadline, FPlatformTime::Seconds());
    if (Outcome == EMetaPolicy::ECompletion::Stale)
        Reply = EMeta::Failure(FEFResult::Cancelled(TEXT("Meta")));
    else if (Outcome == EMetaPolicy::ECompletion::TimedOut)
        Reply = EMeta::Failure(FEFResult::TimedOut(TEXT("Meta"), Request.TimeoutSeconds));
    Pending.Complete(Request.Id, MoveTemp(Reply));
}

void UEMetaSubsystem::Abort(FGuid RequestId, const FEFResult& Failure)
{
    FRequest Request;
    if (!Requests.RemoveAndCopyValue(RequestId, Request)) return;
    if (IdentityRequest == RequestId) IdentityRequest.Invalidate();
    const TSharedPtr<IEMetaBridge> Owner = Bridge;
    if (Request.CancelLoad) Request.CancelLoad();
    else if (Owner) Owner->Cancel(RequestId);
    Pending.Complete(Request.Id, EMeta::Failure(Failure));
}

bool UEMetaSubsystem::CancelRequest(FGuid RequestId)
{
    check(IsInGameThread());
    if (!Requests.Contains(RequestId)) return false;
    Abort(RequestId, FEFResult::Cancelled(TEXT("Meta")));
    return true;
}

void UEMetaSubsystem::InvalidateAccount()
{
    TGuardValue<bool> Guard(bChangingAccount, true);
    ++Generation;
    LastReadiness = NAME_None;
    bPermission = false;
    StopMeasurement();
    TArray<FGuid> Ids;
    Requests.GetKeys(Ids);
    for (const FGuid& Id : Ids) CancelRequest(Id);
}

bool UEMetaSubsystem::Tick(float)
{
    const double Now = FPlatformTime::Seconds();
    TArray<FGuid> Expired;
    for (const auto& Pair : Requests)
        if (Pair.Value.Deadline <= Now) Expired.Add(Pair.Key);
    for (const FGuid& Id : Expired)
        if (const FRequest* Request = Requests.Find(Id))
            Abort(Id, FEFResult::TimedOut(TEXT("Meta"), Request->TimeoutSeconds));
    if (Sink && !IsMeasurementActive()) SetMeasurementAllowed(false);
    return !bStopping;
}

bool UEMetaSubsystem::IsMeasurementActive() const
{
    if (!Sink || !Sink->Active()) return false;
    for (const auto& Existing : Analytics->GetSinks())
        if (&Existing.Get() == Sink.Get()) return true;
    return false;
}

void UEMetaSubsystem::SetMeasurementAllowed(bool bAllowed, bool bAgePermits, bool bRegionPermits, bool bRequiresTracking)
{
    check(IsInGameThread());
    if (bTrackingRequired != bRequiresTracking) StopMeasurement();
    bTrackingRequired = bRequiresTracking;
    bPermission = !bStopping && !bChangingAccount && !IdentityRequest.IsValid() && Bridge &&
        Analytics.IsValid() && Analytics->GetConsent() != EEFAnalyticsConsent::Denied &&
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
        !Analytics->IsInvalidatingCapture() &&
#endif
        EMetaPolicy::MayMeasure(bAllowed, bAgePermits, bRegionPermits, bRequiresTracking,
            bAllowed && bRequiresTracking && Bridge->TrackingPermitted());
    RefreshMeasurement();
}

void UEMetaSubsystem::ConsentChanged(EEFAnalyticsConsent NewConsent)
{
    if (NewConsent != EEFAnalyticsConsent::Granted) bPermission = false;
    RefreshMeasurement();
}

void UEMetaSubsystem::StopMeasurement()
{
    if (!Sink) return;
    TSharedPtr<FEMetaSink> Previous = MoveTemp(Sink);
    if (Analytics.IsValid())
    {
        for (const auto& Existing : Analytics->GetSinks())
        {
            if (&Existing.Get() == Previous.Get()) Analytics->RemoveSink(Previous->GetSinkName());
        }
    }
    Previous->DiscardPending();
}

void UEMetaSubsystem::RefreshMeasurement()
{
    if (bPermission && bTrackingRequired && (!Bridge || !Bridge->TrackingPermitted())) bPermission = false;
    if (bStopping || !bPermission || !Bridge || !Bridge->Supports(TEXT("Mobile.Event")) ||
        !Analytics.IsValid() || Analytics->GetConsent() != EEFAnalyticsConsent::Granted || !Analytics->IsCollecting()
        || UEFAnalyticsSettings::Get()->DisabledSinks.Contains(TEXT("MetaAppEvents")))
    {
        StopMeasurement();
        return;
    }
    if (IsMeasurementActive()) return;
    StopMeasurement();
    // Foundation replaces an existing sink of the same name. Never evict another owner.
    for (const auto& Existing : Analytics->GetSinks())
    {
        if (Existing->GetSinkName() == TEXT("MetaAppEvents"))
        {
            bPermission = false;
            return;
        }
    }
    Sink = MakeShared<FEMetaSink>(*Analytics.Get(), Bridge.ToSharedRef(), bTrackingRequired);
    Analytics->AddSink(Sink.ToSharedRef());
    const TSharedPtr<IEMetaBridge> Owner = Bridge;
    Owner->SetMeasurementAllowed(true, bTrackingRequired);
}

void UEMetaSubsystem::Deinitialize()
{
    bStopping = true;
    if (TickHandle.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
    FCoreDelegates::ApplicationWillEnterBackgroundDelegate.Remove(BackgroundHandle);
    FCoreDelegates::ApplicationHasEnteredForegroundDelegate.Remove(ForegroundHandle);
    if (Analytics.IsValid())
    {
        Analytics->OnConsentChanged.RemoveDynamic(this, &UEMetaSubsystem::ConsentChanged);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
        Analytics->OnCaptureInvalidated.RemoveAll(this);
#endif
    }
    InvalidateAccount();
    if (Bridge) Bridge->Stop();
    Bridge.Reset();
    if (bOwnsNative) EMeta::NativeOwner.Reset();
    bOwnsNative = false;
    FEFServiceStatusRegistry::Unregister(StatusHandle);
    Super::Deinitialize();
}
