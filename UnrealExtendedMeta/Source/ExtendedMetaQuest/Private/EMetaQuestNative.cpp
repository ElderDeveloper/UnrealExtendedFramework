// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaQuestNative.h"

#if WITH_EMETA_QUEST
#include "EMetaQuestIdentity.h"
#include "EMetaQuestProvider.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreDelegates.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace EMetaQuest
{
TSharedPtr<IEMetaBridge> MakeBridge()
{
    return MakeShared<FQuestBridge>();
}

void FQuestBridge::Start(UGameInstance* Game, FEMetaNotify InNotify)
{
    check(IsInGameThread());
    Notify = MoveTemp(InNotify);
    if (Current.IsValid() || !Game) return Block(TEXT("QuestOwnerConflict"));

    Current = Session;
    Session->Game = Game;
    Session->Policy.Read();
    bool bAsync = false;
    GConfig->GetBool(TEXT("OnlineSubsystemOculus"), TEXT("DoAsyncInit"), bAsync, GEngineIni);
    AppId = GConfig->GetStr(TEXT("OnlineSubsystemOculus"), TEXT("MobileAppId"), GEngineIni);
    uint64 Parsed = 0;
    if (!bAsync || !LexTryParseString(Parsed, *AppId) || !Parsed || LexToString(Parsed) != AppId)
        return Block(TEXT("QuestConfiguration"));

    Background = FCoreDelegates::ApplicationWillEnterBackgroundDelegate.AddSP(this, &FQuestBridge::Suspend);
    Foreground = FCoreDelegates::ApplicationHasEnteredForegroundDelegate.AddSP(this, &FQuestBridge::Resume);
    // The game-instance subsystem collection must finish initializing before we query the vendor subsystem.
    Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FQuestBridge::Tick));
}

void FQuestBridge::BeginPump()
{
    bPumping = true;
    UGameInstance* Game = Session->Game.Get();
    Store = Game ? Game->GetSubsystem<UEMetaQuestProvider>() : nullptr;
    Platform = Game ? Game->GetSubsystem<UOvrPlatformSubsystem>() : nullptr;
    UOvrPlatformSubsystem* SDK = Platform.Get();
    if (!SDK) return Block(TEXT("QuestSubsystemMissing"));

    if (Session->Policy.Social())
    {
        Intent = SDK->GetNotifDelegate(ovrMessage_Notification_GroupPresence_JoinIntentReceived)
            .AddSP(this, &FQuestBridge::OnIntent);
        Launch = SDK->GetNotifDelegate(ovrMessage_Notification_ApplicationLifecycle_LaunchIntentChanged)
            .AddSP(this, &FQuestBridge::OnLaunch);
        Leave = SDK->GetNotifDelegate(ovrMessage_Notification_GroupPresence_LeaveIntentReceived)
            .AddSP(this, &FQuestBridge::OnLeave);
    }
    Deadline = FPlatformTime::Seconds() + 10.0;
    bAwaitingStart = true;
    SDK->StartMessagePump();
}

bool FQuestBridge::Tick(float)
{
    if (bStopping || !Session->Game.IsValid()) return false;
    if (bSuspended) return true;
    if (!bPumping) BeginPump();
    if (bStopping) return false;
    if (!Platform.IsValid())
    {
        if (Session->Status.bInitialized)
        {
            Session->Status.bInitialized = false;
            Revoke();
            Block(TEXT("QuestSubsystemLost"));
        }
        return false;
    }
    // Ownership may still be in flight when the headset user changes. Never publish
    // the previous user's entitlement while waiting for the new identity lookup.
    const ovrID Expected = Account ? Account : VerifiedAtLaunch;
    const ovrID Observed = Expected ? ovr_GetLoggedInUserID() : 0;
    if (Expected && Observed != Expected)
    {
        ObserveQueueUser(Observed, Session->Status.bAccountReady ? EQueueObservation::Active : EQueueObservation::Checking);
        Revoke();
        bCheckRequested = true;
    }
    // A verification that expired while the engine was busy cannot reopen access.
    if (Deadline > 0 && FPlatformTime::Seconds() >= Deadline)
        Block(bAwaitingStart ? TEXT("QuestStartupTimeout") : TEXT("QuestVerificationTimeout"));
    if (bCheckRequested && !bStopping) CheckOwnership();

    // OVRPlatform removes its delegate immediately after returning from it. Dispatch on a later
    // game-thread tick so a nested request cannot invalidate that delegate or its owning map.
    TArray<FAnswer> Batch = MoveTemp(Answers);
    for (const FAnswer& Answer : Batch)
    {
        const FCall* Pending = InFlight.Find(Answer.NativeId);
        if (!Pending || bStopping || bSuspended) continue;
        FCall Call = *Pending;
        if (!Call->Submission.Accepts(Answer.Submission, Generation)) continue;
        const ovrID Viewer = Account ? ovr_GetLoggedInUserID() : 0;
        if (Account && !SameAccount(Account, Viewer))
        {
            ObserveQueueUser(Viewer, Session->Status.bAccountReady ? EQueueObservation::Active : EQueueObservation::Checking);
            Revoke();
            bCheckRequested = true;
            break;
        }
        InFlight.Remove(Answer.NativeId);
        Receive(Call, Answer);
    }
    if (IsReady() && bClearPresence)
    {
        bClearPresence = false;
        Group.Reset();
        ovr_GroupPresence_Clear();
        if (bLeaveRequested)
        {
            bLeaveRequested = false;
            Emit(TEXT("Quest.Leave"), Success());
        }
    }
    if (IsReady() && bReadLaunch)
    {
        bReadLaunch = false;
        ReadLaunch();
    }
    if (IsReady() && bNotifyJoin)
    {
        bNotifyJoin = false;
        if (!Session->Joins.IsEmpty()) Emit(TEXT("Quest.Join"), Success());
    }
    return !bStopping;
}

void FQuestBridge::Emit(FName Event, FEMetaReply Reply)
{
    FEMetaNotify Dispatch = Notify;
    if (Dispatch && !bStopping) Dispatch(Event, MoveTemp(Reply));
}

void FQuestBridge::Block(const TCHAR* Reason)
{
    Deadline = 0;
    bCheckRequested = false;
    bAwaitingStart = false;
    Session->Status.bAccountReady = false;
    Session->Status.Failure = Reason;
    Session->Joins.Reset();
    bNotifyJoin = false;
    TArray<ovrRequest> Keys;
    InFlight.GetKeys(Keys);
    for (ovrRequest Key : Keys) Forget(Key);
    Emit(TEXT("Quest.Error"), Failure(Reason));
}

void FQuestBridge::Suspend()
{
    if (bSuspended || bStopping) return;
    bSuspended = true;
    if (Session->Status.bInitialized) Revoke();
}

void FQuestBridge::Resume()
{
    if (!bSuspended || bStopping) return;
    bSuspended = false;
    bCheckRequested = Session->Status.bInitialized;
}

void FQuestBridge::Revoke()
{
    ++Generation;
    // Platform calls use the current headset user. Never clear presence under a replacement user.
    if (Platform.IsValid() && Group.bActive && Session->CanUse()) ovr_GroupPresence_Clear();
    Session->StillOwner = nullptr;
    Deadline = 0;
    Session->Status.bAccountReady = false;
    Session->Status.bEntitled = false;
    Session->User.Empty();
    Session->Joins.Reset();
    RecentJoins.Reset();
    bNotifyJoin = false;
    Account = VerifiedAtLaunch = 0;
    Group.Reset();
    bReadLaunch = bClearPresence = bLeaveRequested = false;
    Cursors.Reset();
    Answers.Reset();
    TArray<ovrRequest> Keys;
    InFlight.GetKeys(Keys);
    for (ovrRequest Key : Keys) Forget(Key);
    // Shared runtime ends the outstanding requests and advances its own generation.
    Emit(TEXT("AccountChanged"), Success());
}

void FQuestBridge::Stop()
{
    if (bStopping) return;
    bStopping = true;
    Store.Reset();
    if (Ticker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
    FCoreDelegates::ApplicationWillEnterBackgroundDelegate.Remove(Background);
    FCoreDelegates::ApplicationHasEnteredForegroundDelegate.Remove(Foreground);
    if (auto* SDK = Platform.Get())
    {
        SDK->RemoveNotifDelegate(ovrMessage_Notification_GroupPresence_JoinIntentReceived, Intent);
        SDK->RemoveNotifDelegate(ovrMessage_Notification_ApplicationLifecycle_LaunchIntentChanged, Launch);
        SDK->RemoveNotifDelegate(ovrMessage_Notification_GroupPresence_LeaveIntentReceived, Leave);
    }
    Revoke();
    if (Current.Pin().Get() == &Session.Get()) Current.Reset();
    Session->Game.Reset();
    Platform.Reset();
    Notify = nullptr;
}

void FQuestBridge::ObserveQueueUser(ovrID User, EQueueObservation Observation)
{
    // Never discard from Revoke itself: suspend, a lost SDK and shutdown all use it.
    if (bStopping || bSuspended || !Session->Game.IsValid() || !Platform.IsValid()
        || !Session->Status.bInitialized || !ovr_IsPlatformInitialized()) return;
    if (auto* Provider = Store.Get()) Provider->ObserveQueueUser(User, Observation);
}

void FQuestBridge::CheckOwnership()
{
    bCheckRequested = false;
    VerifiedAtLaunch = ovr_GetLoggedInUserID();
    ObserveQueueUser(VerifiedAtLaunch, EQueueObservation::Checking);
    Session->StillOwner = [Bound = VerifiedAtLaunch, SDK = Platform]()
    {
        return SDK.IsValid() && Bound == ovr_GetLoggedInUserID();
    };
    Session->Status.Failure.Reset();
    Deadline = FPlatformTime::Seconds() + 10.0;
    FCall Check = MakeShared<FRequest>();
    Check->Submission.AccountGeneration = Generation;
    Send(Check, EStep::Ownership, ovr_Entitlement_GetIsViewerEntitled());
}

void FQuestBridge::SetReady(bool bAdult)
{
    if (!AccountAllowed(Session->Status.bEntitled, Session->Policy.bMixedAges, bAdult, Account, ovr_GetLoggedInUserID()))
    {
        Session->Status.bEntitled = false;
        return Block(TEXT("QuestUserChanged"));
    }
    Deadline = 0;
    Session->Status.bAccountReady = true;
    Session->User = LexToString(static_cast<uint64>(Account));
    ObserveQueueUser(Account, EQueueObservation::Ready);
    Emit(TEXT("Quest.Ready"), Success());
}

void FQuestBridge::Reject(FCall Call, const TCHAR* Reason)
{
    if (Call->Done) Call->Done(Failure(Reason));
    else Block(Reason);
}

void FQuestBridge::Send(FCall Call, EStep Step, ovrRequest Id)
{
    if (!Id || !Platform.IsValid() || InFlight.Contains(Id)) return Reject(Call, TEXT("QuestDispatchFailed"));
    if (Step == EStep::Progress && !Call->Pages) Call->Revision = LastCountChange;
    if (Step == EStep::Purchases && !Call->Pages) Call->Revision = LastPurchaseChange;
    Call->Step = Step;
    Call->Submission.Serial = ++NextSerial;
    InFlight.Add(Id, Call);
    Platform->AddRequestDelegate(Id, FOvrPlatformMessageOnComplete::CreateLambda(
        [Weak = TWeakPtr<FQuestBridge>(AsShared()), Id, Stamp = Call->Submission](TOvrMessageHandlePtr Message, bool bError)
        {
            if (const auto Bridge = Weak.Pin()) Bridge->Answers.Add(FAnswer{Id, Stamp, MoveTemp(Message), bError});
        }));
}

void FQuestBridge::Forget(ovrRequest Id)
{
    const FCall* Pending = InFlight.Find(Id);
    if (!Pending) return;
    const FCall& Call = *Pending;
    if (Call->Operation == TEXT("Quest.AddCount") && Call->Step == EStep::Write)
        { ++LastCountChange; UncertainCounts.Add(Call->Get(TEXT("Id"))); }
    if (Call->Step == EStep::Checkout) { ++LastPurchaseChange; UncertainCheckouts.Add(Call->Get(TEXT("Sku"))); }
    // Cancelling a set is not a platform leave notification. Do not carry a
    // compensating clear across a user switch or into the next foreground session.
    if (Call->Step == EStep::Presence && Call->Submission.AccountGeneration == Generation
        && Call->Revision == Group.Revision)
    {
        Group.Reset();
        bClearPresence = true;
    }
    if (Platform.IsValid()) Platform->RemoveRequestDelegate(Id);
    InFlight.Remove(Id);
}

void FQuestBridge::Cancel(FGuid Id)
{
    if (!Id.IsValid()) return;
    ovrRequest Found = 0;
    for (const auto& Pair : InFlight)
    {
        if (Pair.Value->Id == Id) { Found = Pair.Key; break; }
    }
    if (Found) Forget(Found);
}

static bool UserCancelled(ovrErrorHandle Error)
{
    if (!Error) return false;
    const FString Body = String(ovr_Error_GetMessage(Error));
    TSharedPtr<FJsonObject> Object;
    FString Category;
    return Body.Len() <= 8192 && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Object)
        && Object.IsValid() && Object->TryGetStringField(TEXT("category"), Category) && Category == TEXT("user_canceled");
}

void FQuestBridge::Receive(FCall Call, const FAnswer& Answer)
{
    const auto& Handle = Answer.Message;
    const ovrMessageHandle Message = Handle ? static_cast<ovrMessageHandle>(*Handle) : nullptr;
    if (!Message) return Reject(Call, TEXT("MissingPlatformMessage"));
    if (Answer.bError)
    {
        const auto Error = ovr_Message_GetError(Message);
        if (Call->Step == EStep::Ownership)
            return Block(Error && ovr_Error_GetHttpCode(Error) == 403 ? TEXT("EntitlementDenied") : TEXT("EntitlementFailed"));
        if (Call->Step == EStep::User) return Block(TEXT("QuestUserUnavailable"));
        if (Call->Step == EStep::Age) return Block(TEXT("AgeUnavailable"));
        if (Call->Step == EStep::Presence && Call->Revision == Group.Revision)
        {
            Group.Reset();
            bClearPresence = true;
        }
        if (Call->Step == EStep::Checkout)
        {
            if (UserCancelled(Error)) return Reject(Call, EFResultCodes::Cancelled);
            { ++LastPurchaseChange; UncertainCheckouts.Add(Call->Get(TEXT("Sku"))); }
        }
        if (Call->Step == EStep::Write && Call->Operation == TEXT("Quest.AddCount"))
            { ++LastCountChange; UncertainCounts.Add(Call->Get(TEXT("Id"))); }
        if (Call->Step == EStep::Purchases && Call->Pages == 0 && Call->Get(TEXT("AllowCached")) == TEXT("1"))
            return Send(Call, EStep::CachedPurchases, ovr_IAP_GetViewerPurchasesDurableCache());
        return Reject(Call, TEXT("QuestRequestFailed"));
    }

    switch (Call->Step)
    {
    case EStep::Ownership:
        Session->Status.bEntitled = true;
        return Send(Call, EStep::User, ovr_User_GetLoggedInUser());
    case EStep::User:
    {
        switch (VerifyIdentity(Message, VerifiedAtLaunch, Account))
        {
        case EIdentity::Missing:
            // A zero during a resume can also mean startup. Require a successful
            // empty user response as well. An SDK error alone is inconclusive.
            if (!VerifiedAtLaunch && !ovr_GetLoggedInUserID())
                ObserveQueueUser(0, EQueueObservation::SignedOut);
            return Block(TEXT("QuestUserUnavailable"));
        case EIdentity::Changed:
            Session->Status.bEntitled = false;
            return Block(TEXT("QuestUserChanged"));
        case EIdentity::Recheck:
            Revoke();
            bReadLaunch = true;
            bCheckRequested = true;
            return;
        case EIdentity::Verified: break;
        }
        // Intermediate recovery state belongs to exactly one user. It can be
        // reused after a suspend/resume, but never after another user signs in.
        if (RecoveryOwner != Account)
        {
            UncertainCounts.Reset();
            UncertainCheckouts.Reset();
            RecoveryOwner = Account;
        }
        if (Session->Policy.bMixedAges) return Send(Call, EStep::Age, ovr_UserAgeCategory_Get());
        return SetReady();
    }
    case EStep::Age:
    {
        // This integration has no approved minor-specific feature policy. Unknown also stays closed.
        if (!IsAdult(Message))
            return Block(TEXT("AgeRestricted"));
        return SetReady(true);
    }
    case EStep::Definitions: return Definitions(Call, Message);
    case EStep::Progress: return Progress(Call, Message);
    case EStep::Board: return Board(Call, Handle);
    case EStep::Presence:
        if (!Group.Confirm(Call->Revision, Call->Get(TEXT("Joinable")) == TEXT("1")))
            return Reject(Call, EFResultCodes::Cancelled);
        break;
    case EStep::Clear: Group.Reset(); break;
    case EStep::Proof:
    {
        const auto Proof = ovr_Message_GetUserProof(Message);
        const FString Nonce = Proof ? String(ovr_UserProof_GetNonce(Proof)) : FString();
        if (Nonce.IsEmpty()) return Reject(Call, TEXT("NoUserProof"));
        Call->Reply.Data.Add(TEXT("Nonce"), Nonce);
        Call->Reply.Data.Add(TEXT("UserId"), Session->User);
        Call->Reply.Data.Add(TEXT("AppId"), AppId);
        break;
    }
    case EStep::Products: return Products(Call, Message);
    case EStep::Checkout:
        { ++LastPurchaseChange; UncertainCheckouts.Add(Call->Get(TEXT("Sku"))); }
        if (!AddPurchase(Call, ovr_Message_GetPurchase(Message)))
            return Reject(Call, TEXT("InvalidCheckoutResult"));
        break;
    case EStep::CachedPurchases:
    case EStep::Purchases: return Purchases(Call, Message);
    case EStep::Write: break;
    case EStep::Invite:
    {
        const auto Info = ovr_Message_GetInvitePanelResultInfo(Message);
        Call->Reply.Data.Add(TEXT("Sent"), Info && ovr_InvitePanelResultInfo_GetInvitesSent(Info) ? TEXT("1") : TEXT("0"));
        break;
    }
    }
    Call->Done(MoveTemp(Call->Reply));
}
}
#endif
