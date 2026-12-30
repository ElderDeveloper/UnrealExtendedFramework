// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaQuestNative.h"

#if WITH_EMETA_QUEST
namespace EMetaQuest
{
void FQuestBridge::Presence(FCall Call)
{
    if (bClearPresence) return Reject(Call, TEXT("PresenceBusy"));
    for (const auto& Pair : InFlight)
    {
        const auto Step = Pair.Value->Step;
        if (Step == EStep::Presence || Step == EStep::Clear || Step == EStep::Invite)
            return Reject(Call, TEXT("PresenceBusy"));
    }
    if (Call->Operation == TEXT("Quest.Invite"))
    {
        if (!Group.bJoinable || bClearPresence) return Reject(Call, TEXT("JoinableLobbyRequired"));
        const auto Options = ovr_InviteOptions_Create();
        if (!Options) return Reject(Call, TEXT("MissingInviteOptions"));
        const auto Native = ovr_GroupPresence_LaunchInvitePanel(Options);
        ovr_InviteOptions_Destroy(Options);
        return Send(Call, EStep::Invite, Native);
    }

    if (Call->Operation == TEXT("Quest.ClearPresence"))
    {
        Group.bJoinable = false;
        return Send(Call, EStep::Clear, ovr_GroupPresence_Clear());
    }

    const FString Destination = Call->Get(TEXT("Destination"));
    const FString Lobby = Call->Get(TEXT("Lobby"));
    const FString Match = Call->Get(TEXT("Match"));
    const FString Joinable = Call->Get(TEXT("Joinable"));
    if (!ContainsId(Session->Policy.Destinations, Destination) || !IsIdentifier(Lobby)
        || (!Match.IsEmpty() && !IsIdentifier(Match)) || (Joinable != TEXT("0") && Joinable != TEXT("1")))
        return Reject(Call, EFResultCodes::InvalidArgument);
    const auto Options = ovr_GroupPresenceOptions_Create();
    if (!Options) return Reject(Call, TEXT("MissingPresenceOptions"));
    ovr_GroupPresenceOptions_SetDestinationApiName(Options, TCHAR_TO_UTF8(*Destination));
    ovr_GroupPresenceOptions_SetLobbySessionId(Options, TCHAR_TO_UTF8(*Lobby));
    if (!Match.IsEmpty()) ovr_GroupPresenceOptions_SetMatchSessionId(Options, TCHAR_TO_UTF8(*Match));
    ovr_GroupPresenceOptions_SetIsJoinable(Options, Joinable == TEXT("1"));
    const auto Native = ovr_GroupPresence_Set(Options);
    ovr_GroupPresenceOptions_Destroy(Options);
    if (!Native) return Reject(Call, TEXT("QuestDispatchFailed"));
    Call->Revision = Group.Begin({Destination, Lobby, Match});
    Send(Call, EStep::Presence, Native);
}

void FQuestBridge::OnLaunch(TOvrMessageHandlePtr, bool bError)
{
    if (!bError && !bStopping) bReadLaunch = true;
}

void FQuestBridge::OnLeave(TOvrMessageHandlePtr Message, bool bError)
{
    if (bError || !Message || bStopping || bSuspended || !IsReady()) return;
    const auto Details = ovr_Message_GetGroupPresenceLeaveIntent(*Message);
    if (Details && Group.Leave({String(ovr_GroupPresenceLeaveIntent_GetDestinationApiName(Details)),
        String(ovr_GroupPresenceLeaveIntent_GetLobbySessionId(Details)),
        String(ovr_GroupPresenceLeaveIntent_GetMatchSessionId(Details))}))
    {
        bLeaveRequested = true;
        bClearPresence = true;
    }
}

void FQuestBridge::OnIntent(TOvrMessageHandlePtr Message, bool bError)
{
    if (bError || !Message || bStopping || bSuspended || !Session->Policy.bInvites) return;
    if (!IsReady())
    {
        // Let the SDK retain cold-launch details until the account passes its checks.
        if (Session->Status.Failure.IsEmpty()) bReadLaunch = true;
        return;
    }
    if (const auto Details = ovr_Message_GetGroupPresenceJoinIntent(*Message))
    {
        Join(String(ovr_GroupPresenceJoinIntent_GetDestinationApiName(Details)),
            String(ovr_GroupPresenceJoinIntent_GetLobbySessionId(Details)),
            String(ovr_GroupPresenceJoinIntent_GetMatchSessionId(Details)));
    }
}

void FQuestBridge::ReadLaunch()
{
    if (!Session->Policy.Social()) return;
    const auto Details = ovr_ApplicationLifecycle_GetLaunchDetails();
    if (!Details) return;
    const auto Type = ovr_LaunchDetails_GetLaunchType(Details);
    if (Type != ovrLaunchType_Deeplink && !(Type == ovrLaunchType_Invite && Session->Policy.bInvites)) return;
    Join(String(ovr_LaunchDetails_GetDestinationApiName(Details)),
        String(ovr_LaunchDetails_GetLobbySessionID(Details)), String(ovr_LaunchDetails_GetMatchSessionID(Details)));
}

void FQuestBridge::Join(const FString& Destination, const FString& Lobby, const FString& Match)
{
    if (!ContainsId(Session->Policy.Destinations, Destination) || !IsIdentifier(Lobby)
        || (!Match.IsEmpty() && !IsIdentifier(Match)) || Session->Joins.Num() >= 8) return;

    // GroupPresence and ApplicationLifecycle may deliver the same invitation on launch.
    const FString Key = Destination + TEXT("|") + Lobby + TEXT("|") + Match;
    const double Now = FPlatformTime::Seconds();
    for (auto It = RecentJoins.CreateIterator(); It; ++It)
        if (It.Value() <= Now) It.RemoveCurrent();
    if (RecentJoins.Contains(Key) || RecentJoins.Num() >= 32) return;
    RecentJoins.Add(Key, Now + 15.0);
    auto& Item = Session->Joins.AddDefaulted_GetRef();
    Item.Destination = Destination;
    Item.Lobby = Lobby;
    Item.Match = Match;
    bNotifyJoin = true;
}
}
#endif
