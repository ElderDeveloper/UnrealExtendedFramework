// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaQuestNative.h"

#if WITH_EMETA_QUEST
namespace EMetaQuest
{
void FQuestBridge::RequestDefinitions(FCall Call)
{
    if (Call->Operation == TEXT("Quest.Achievements"))
        return Send(Call, EStep::Definitions, ovr_Achievements_GetAllDefinitions());

    const FString Id = Call->Get(TEXT("Id"));
    const auto& Policy = Session->Policy;
    if (!ContainsId(Policy.Achievements, Id) || !ContainsId(Policy.ClientAchievements, Id))
        return Reject(Call, TEXT("NotClientWritable"));
    if (Call->Operation == TEXT("Quest.AddCount"))
    {
        if (UncertainCounts.Contains(Id)) return Reject(Call, TEXT("ReadProgressBeforeRetry"));
        for (const auto& Pair : InFlight)
            if (Pair.Value->Operation == Call->Operation && Pair.Value->Get(TEXT("Id")) == Id)
                return Reject(Call, TEXT("CountInProgress"));
    }
    FTCHARToUTF8 Name(*Id);
    const char* Names[] = {Name.Get()};
    Send(Call, EStep::Definitions, ovr_Achievements_GetDefinitionsByName(Names, 1));
}

void FQuestBridge::Definitions(FCall Call, ovrMessageHandle Message)
{
    const auto Rows = ovr_Message_GetAchievementDefinitionArray(Message);
    if (!Rows || ++Call->Pages > 64) return Reject(Call, TEXT("InvalidDefinitions"));
    const bool bQuery = Call->Operation == TEXT("Quest.Achievements");
    for (size_t Index = 0; Index < ovr_AchievementDefinitionArray_GetSize(Rows); ++Index)
    {
        const auto Def = ovr_AchievementDefinitionArray_GetElement(Rows, Index);
        if (!Def) return Reject(Call, TEXT("InvalidDefinition"));
        const FString Id = String(ovr_AchievementDefinition_GetName(Def));
        if (!ContainsId(Session->Policy.Achievements, Id)) continue;
        const auto Type = ovr_AchievementDefinition_GetType(Def);
        if (!bQuery)
        {
            if (!Id.Equals(Call->Get(TEXT("Id")), ESearchCase::CaseSensitive)) return Reject(Call, TEXT("UnexpectedDefinition"));
            if (Type == ovrAchievement_TypeSimple && Call->Operation == TEXT("Quest.Unlock"))
                return Send(Call, EStep::Write, ovr_Achievements_Unlock(TCHAR_TO_UTF8(*Id)));
            if (Type == ovrAchievement_TypeCount && Call->Operation == TEXT("Quest.AddCount"))
            {
                int64 Delta = 0;
                if (!ParseInteger(Call->Get(TEXT("Count")), Delta) || Delta <= 0)
                    return Reject(Call, EFResultCodes::InvalidArgument);
                return Send(Call, EStep::Write, ovr_Achievements_AddCount(TCHAR_TO_UTF8(*Id), static_cast<uint64>(Delta)));
            }
            if (Type == ovrAchievement_TypeBitfield && Call->Operation == TEXT("Quest.AddFields"))
            {
                const FString Bits = Call->Get(TEXT("Bits"));
                if (Bits.IsEmpty() || static_cast<uint32>(Bits.Len()) != ovr_AchievementDefinition_GetBitfieldLength(Def))
                    return Reject(Call, EFResultCodes::InvalidArgument);
                for (TCHAR Bit : Bits) if (Bit != '0' && Bit != '1') return Reject(Call, EFResultCodes::InvalidArgument);
                return Send(Call, EStep::Write, ovr_Achievements_AddFields(TCHAR_TO_UTF8(*Id), TCHAR_TO_UTF8(*Bits)));
            }
            return Reject(Call, TEXT("AchievementTypeMismatch"));
        }
        auto& Fields = Call->DefinitionsById.FindOrAdd(Id).Fields;
        Fields.Add(TEXT("Id"), Id);
        Fields.Add(TEXT("Type"), Type == ovrAchievement_TypeCount ? TEXT("Count")
            : Type == ovrAchievement_TypeBitfield ? TEXT("Bitfield") : Type == ovrAchievement_TypeSimple ? TEXT("Simple") : TEXT("Unknown"));
        Fields.Add(TEXT("Target"), LexToString(static_cast<uint64>(ovr_AchievementDefinition_GetTarget(Def))));
        Fields.Add(TEXT("Progress"), TEXT("0"));
        Fields.Add(TEXT("Unlocked"), TEXT("0"));
    }
    if (!bQuery) return Reject(Call, TEXT("UnknownAchievement"));
    if (ovr_AchievementDefinitionArray_HasNextPage(Rows))
        return Send(Call, EStep::Definitions, ovr_Achievements_GetNextAchievementDefinitionArrayPage(Rows));
    Call->Pages = 0;
    Send(Call, EStep::Progress, ovr_Achievements_GetAllProgress());
}

void FQuestBridge::Progress(FCall Call, ovrMessageHandle Message)
{
    const auto Rows = ovr_Message_GetAchievementProgressArray(Message);
    if (!Rows || ++Call->Pages > 64) return Reject(Call, TEXT("InvalidProgress"));
    for (size_t Index = 0; Index < ovr_AchievementProgressArray_GetSize(Rows); ++Index)
    {
        const auto Item = ovr_AchievementProgressArray_GetElement(Rows, Index);
        if (!Item) return Reject(Call, TEXT("InvalidProgress"));
        const FString Id = String(ovr_AchievementProgress_GetName(Item));
        auto* Row = Call->DefinitionsById.Find(Id);
        if (!Row || !Row->Fields.FindRef(TEXT("Id")).Equals(Id, ESearchCase::CaseSensitive)) continue;
        auto& Fields = Row->Fields;
        const bool bUnlocked = ovr_AchievementProgress_GetIsUnlocked(Item);
        uint64 Target = 0;
        LexTryParseString(Target, *Fields.FindRef(TEXT("Target")));
        uint64 Completed = 0;
        if (Fields.FindRef(TEXT("Type")) == TEXT("Bitfield"))
        {
            const FString Bits = String(ovr_AchievementProgress_GetBitfield(Item));
            Fields.Add(TEXT("Bits"), Bits);
            for (TCHAR Bit : Bits) if (Bit == '1') ++Completed;
        }
        else if (Fields.FindRef(TEXT("Type")) == TEXT("Count"))
        {
            Completed = ovr_AchievementProgress_GetCount(Item);
            Fields.Add(TEXT("Count"), LexToString(Completed));
        }
        const double Ratio = Target ? FMath::Clamp(static_cast<double>(Completed) / Target, 0., 1.) : 0.;
        Fields.Add(TEXT("Unlocked"), bUnlocked ? TEXT("1") : TEXT("0"));
        Fields.Add(TEXT("Progress"), FString::SanitizeFloat(bUnlocked ? 1. : Ratio));
        Fields.Add(TEXT("UnlockTime"), LexToString(static_cast<uint64>(ovr_AchievementProgress_GetUnlockTime(Item))));
    }
    if (ovr_AchievementProgressArray_HasNextPage(Rows))
        return Send(Call, EStep::Progress, ovr_Achievements_GetNextAchievementProgressArrayPage(Rows));
    for (auto& Pair : Call->DefinitionsById)
    {
        if (Call->Revision == LastCountChange && Pair.Value.Fields.Contains(TEXT("Count"))) UncertainCounts.Remove(Pair.Key);
        Call->Reply.Rows.Add(MoveTemp(Pair.Value));
    }
    Call->Done(MoveTemp(Call->Reply));
}

void FQuestBridge::QueryBoard(FCall Call)
{
    const FString Id = Call->Get(TEXT("Id"));
    const auto& Policy = Session->Policy;
    if (!ContainsId(Policy.Leaderboards, Id)) return Reject(Call, TEXT("UnknownBoard"));
    if (Call->Operation == TEXT("Quest.SubmitScore"))
    {
        if (!ContainsId(Policy.ClientLeaderboards, Id)) return Reject(Call, TEXT("NotClientWritable"));
        int64 Score = 0;
        if (!ParseInteger(Call->Get(TEXT("Score")), Score)) return Reject(Call, EFResultCodes::InvalidArgument);
        return Send(Call, EStep::Write, ovr_Leaderboard_WriteEntry(TCHAR_TO_UTF8(*Id), Score, nullptr, 0, false));
    }
    const FString Cursor = Call->Get(TEXT("Cursor"));
    if (!Cursor.IsEmpty())
    {
        FPage Page;
        if (!Cursors.RemoveAndCopyValue(Cursor, Page) || !Page.Board.Equals(Id, ESearchCase::CaseSensitive)) return Reject(Call, TEXT("InvalidCursor"));
        return Send(Call, EStep::Board, ovr_Leaderboard_GetNextEntries(ovr_Message_GetLeaderboardEntryArray(*Page.Message)));
    }
    const FString Range = Call->Get(TEXT("Range"));
    int64 Count = 0;
    if (!ParseInteger(Call->Get(TEXT("Count")), Count) || Count < 1 || Count > 100 ||
        (Range != TEXT("Top") && Range != TEXT("AroundUser") && Range != TEXT("Friends")))
        return Reject(Call, EFResultCodes::InvalidArgument);
    if (Range == TEXT("Friends") && !Policy.bFollowers) return Reject(Call, TEXT("FollowersDisabled"));
    const auto Filter = Range == TEXT("Friends") ? ovrLeaderboard_FilterFriends : ovrLeaderboard_FilterNone;
    const auto StartAt = Range == TEXT("AroundUser") ? ovrLeaderboard_StartAtCenteredOnViewer : ovrLeaderboard_StartAtTop;
    Send(Call, EStep::Board, ovr_Leaderboard_GetEntries(TCHAR_TO_UTF8(*Id), static_cast<int>(Count), Filter, StartAt));
}

void FQuestBridge::Board(FCall Call, const TOvrMessageHandlePtr& Message)
{
    const auto Rows = ovr_Message_GetLeaderboardEntryArray(*Message);
    if (!Rows || ovr_LeaderboardEntryArray_GetSize(Rows) > 100) return Reject(Call, TEXT("InvalidLeaderboard"));
    for (size_t Index = 0; Index < ovr_LeaderboardEntryArray_GetSize(Rows); ++Index)
    {
        const auto Item = ovr_LeaderboardEntryArray_GetElement(Rows, Index);
        if (!Item) return Reject(Call, TEXT("InvalidLeaderboard"));
        auto& Fields = Call->Reply.Rows.AddDefaulted_GetRef().Fields;
        Fields.Add(TEXT("Rank"), LexToString(ovr_LeaderboardEntry_GetRank(Item)));
        Fields.Add(TEXT("Score"), LexToString(static_cast<int64>(ovr_LeaderboardEntry_GetScore(Item))));
        const auto User = ovr_LeaderboardEntry_GetUser(Item);
        if (User && ovr_User_GetID(User))
        {
            Fields.Add(TEXT("UserId"), LexToString(static_cast<uint64>(ovr_User_GetID(User))));
            Fields.Add(TEXT("DisplayName"), String(ovr_User_GetDisplayName(User)));
            Fields.Add(TEXT("Local"), ovr_User_GetID(User) == Account ? TEXT("1") : TEXT("0"));
        }
    }
    if (ovr_LeaderboardEntryArray_HasNextPage(Rows))
    {
        // Do not expose pagination URLs, or hold an unbounded number of SDK messages.
        if (Cursors.Num() >= 8)
        {
            const FString Old = Cursors.CreateConstIterator().Key();
            Cursors.Remove(Old);
        }
        const FString Cursor = FGuid::NewGuid().ToString(EGuidFormats::Digits);
        Cursors.Add(Cursor, FPage{Call->Get(TEXT("Id")), Message});
        Call->Reply.Data.Add(TEXT("Cursor"), Cursor);
    }
    Call->Done(MoveTemp(Call->Reply));
}
}
#endif
