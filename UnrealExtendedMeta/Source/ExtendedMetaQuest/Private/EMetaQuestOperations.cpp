// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaQuestNative.h"

#if WITH_EMETA_QUEST
#include "Engine/GameInstance.h"
#if WITH_EMETA_QUEST_XR
#include "Engine/Engine.h"
#include "Interfaces/IPluginManager.h"
#include "IXRTrackingSystem.h"
#endif

namespace EMetaQuest
{
bool FQuestBridge::Supports(FName Operation) const
{
    const FPolicy& P = Session->Policy;
    if (Operation == TEXT("Quest.Started") || Operation == TEXT("Quest.State") || Operation == TEXT("Quest.Retry")
        || Operation == TEXT("Quest.UserProof")) return true;
    if (Operation == TEXT("Quest.Achievements")) return !P.Achievements.IsEmpty();
    if (Operation == TEXT("Quest.Unlock") || Operation == TEXT("Quest.AddCount") || Operation == TEXT("Quest.AddFields"))
        return !P.ClientAchievements.IsEmpty();
    if (Operation == TEXT("Quest.SubmitScore")) return !P.ClientLeaderboards.IsEmpty();
    if (Operation == TEXT("Quest.Leaderboard")) return !P.Leaderboards.IsEmpty();
    if (Operation == TEXT("Quest.SetPresence") || Operation == TEXT("Quest.ClearPresence")
        || Operation == TEXT("Quest.TakeJoin")) return P.Social();
    if (Operation == TEXT("Quest.Invite")) return P.Social() && P.bInvites;
    if (Operation == TEXT("Quest.Products") || Operation == TEXT("Quest.Purchases") || Operation == TEXT("Quest.Checkout"))
        return !P.Products.IsEmpty();
    return WITH_EMETA_QUEST_XR && Operation == TEXT("Quest.XR");
}

void FQuestBridge::Execute(FGuid RequestId, FName Op, const FEMetaArgs& Args, FEMetaDone Done)
{
    check(IsInGameThread());
    const auto& Status = Session->Status;
    if (bStopping || !Session->Game.IsValid() || !Supports(Op)) return Done(Failure(EFResultCodes::NotAvailable));
    if (Op == TEXT("Quest.State"))
    {
        auto Reply = Success();
        Reply.Data.Add(TEXT("Initialized"), Status.bInitialized ? TEXT("1") : TEXT("0"));
        Reply.Data.Add(TEXT("Entitled"), Status.bEntitled && (!Session->StillOwner || Session->StillOwner()) ? TEXT("1") : TEXT("0"));
        Reply.Data.Add(TEXT("Ready"), IsReady() ? TEXT("1") : TEXT("0"));
        Reply.Data.Add(TEXT("Failure"), Status.Failure);
        return Done(MoveTemp(Reply));
    }
    if (Op == TEXT("Quest.Started"))
    {
        if (!bAwaitingStart || !Platform.IsValid()) return Done(Failure(TEXT("UnexpectedStartupCallback")));
        bAwaitingStart = false;
        if (FPlatformTime::Seconds() >= Deadline)
        {
            Block(TEXT("QuestStartupTimeout"));
            return Done(Failure(TEXT("QuestStartupTimeout")));
        }
        Deadline = 0;
        if (Args.FindRef(TEXT("Success")) != TEXT("1") || !ovr_IsPlatformInitialized())
        {
            Block(TEXT("QuestInitializationFailed"));
            return Done(Failure(TEXT("QuestInitializationFailed")));
        }
        Session->Status.bInitialized = true;
        bCheckRequested = true;
        return Done(Success());
    }
    if (bSuspended || !Platform.IsValid() || !Status.bInitialized) return Done(Failure(EFResultCodes::NotAvailable));
    if (Op == TEXT("Quest.Retry"))
    {
        // A switch can invalidate the live identity before Tick revokes pending
        // operations. Retry must never bypass that revocation or its generation change.
        if (Deadline > 0 || Status.bAccountReady || Status.Failure.IsEmpty() || bCheckRequested)
            return Done(Failure(TEXT("InvalidRetryState")));
        Session->Status.bEntitled = false;
        Account = VerifiedAtLaunch = 0;
        bCheckRequested = true;
        return Done(Success());
    }
    if (!IsReady() || !Account || ovr_GetLoggedInUserID() != Account
        || (Args.Contains(TEXT("ExpectedUser")) && Args.FindRef(TEXT("ExpectedUser")) != Session->User))
        return Done(Failure(TEXT("AccountUnavailable")));

    FCall Call = MakeShared<FRequest>();
    Call->Id = RequestId;
    Call->Operation = Op;
    Call->Args = Args;
    Call->Submission.AccountGeneration = Generation;
    Call->Done = MoveTemp(Done);
    if (Op == TEXT("Quest.UserProof")) return Send(Call, EStep::Proof, ovr_User_GetUserProof());
    if (Op == TEXT("Quest.Achievements") || Op == TEXT("Quest.Unlock") || Op == TEXT("Quest.AddCount")
        || Op == TEXT("Quest.AddFields")) return RequestDefinitions(Call);
    if (Op == TEXT("Quest.Leaderboard") || Op == TEXT("Quest.SubmitScore")) return QueryBoard(Call);
    if (Op == TEXT("Quest.SetPresence") || Op == TEXT("Quest.ClearPresence") || Op == TEXT("Quest.Invite"))
        return Presence(Call);
    if (Op == TEXT("Quest.TakeJoin"))
    {
        FEMetaQuestJoin JoinRequest;
        if (!Session->Take(JoinRequest)) return Reject(Call, TEXT("NoJoinRequested"));
        Call->Reply.Data.Add(TEXT("Destination"), JoinRequest.Destination);
        Call->Reply.Data.Add(TEXT("Lobby"), JoinRequest.Lobby);
        Call->Reply.Data.Add(TEXT("Match"), JoinRequest.Match);
        return Call->Done(MoveTemp(Call->Reply));
    }
    if (Op == TEXT("Quest.Products") || Op == TEXT("Quest.Checkout") || Op == TEXT("Quest.Purchases"))
        return Checkout(Call);
#if WITH_EMETA_QUEST_XR
    if (Op == TEXT("Quest.XR"))
    {
        // A plugin being enabled is not a hardware, feature or permission grant.
        if (!GEngine || !GEngine->XRSystem.IsValid()) return Reject(Call, TEXT("NoXRSession"));
        auto& XR = *GEngine->XRSystem;
        auto& Data = Call->Reply.Data;
        Data.Add(TEXT("System"), XR.GetSystemName().ToString());
        Data.Add(TEXT("Tracking"), XR.IsTracking(IXRTrackingSystem::HMDDeviceId) ? TEXT("1") : TEXT("0"));
        for (const TCHAR* Name : { TEXT("OpenXR"), TEXT("OpenXRHandTracking"), TEXT("MetaXR"), TEXT("OculusXR"), TEXT("MRUtilityKit") })
        {
            const auto Plugin = IPluginManager::Get().FindPlugin(Name);
            Data.Add(Name, Plugin && Plugin->IsEnabled() ? TEXT("1") : TEXT("0"));
        }
        return Call->Done(MoveTemp(Call->Reply));
    }
#endif
    Reject(Call, EFResultCodes::NotAvailable);
}
}
#endif
