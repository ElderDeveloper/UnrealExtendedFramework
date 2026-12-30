// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaQuestSession.h"

#include "EMetaSubsystem.h"
#include "Engine/GameInstance.h"
#include "Subsystems/EFSubsystems.h"
#include "Misc/ConfigCacheIni.h"
#include "Modules/ModuleManager.h"

namespace EMetaQuest
{
    TWeakPtr<FSession> Current;

    bool IsIdentifier(const FString& Value)
    {
        if (Value.IsEmpty() || Value.Len() > 128) return false;
        for (TCHAR C : Value)
        {
            if (!((C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') || (C >= '0' && C <= '9')
                || C == '-' || C == '_' || C == '.' || C == ':')) return false;
        }
        return true;
    }

    bool ParseInteger(const FString& Value, int64& Number)
    {
        return !Value.IsEmpty() && Value.Len() <= 20 && LexTryParseString(Number, *Value) && LexToString(Number) == Value;
    }

    void FPolicy::Read()
    {
        // Only an explicit False opts an adult-only app out of the age check.
        bMixedAges = !GConfig->GetStr(Section, TEXT("bMixedAges"), GEngineIni)
            .Equals(TEXT("False"), ESearchCase::IgnoreCase);
        GConfig->GetBool(Section, TEXT("bFollowers"), bFollowers, GEngineIni);
        GConfig->GetBool(Section, TEXT("bImmersive"), bImmersive, GEngineIni);
        GConfig->GetBool(Section, TEXT("bInvites"), bInvites, GEngineIni);
        auto ReadList = [](const TCHAR* Name, TArray<FString>& Values)
        {
            GConfig->GetArray(Section, Name, Values, GEngineIni);
            Values.RemoveAll([](const FString& S) { return !IsIdentifier(S); });
        };
        ReadList(TEXT("Achievements"), Achievements);
        ReadList(TEXT("ClientAchievements"), ClientAchievements);
        ReadList(TEXT("Leaderboards"), Leaderboards);
        ReadList(TEXT("ClientLeaderboards"), ClientLeaderboards);
        ReadList(TEXT("Destinations"), Destinations);
        ReadList(TEXT("Products"), Products);
    }

    TSharedPtr<FSession> SessionFor(const UGameInstance* Game)
    {
        TSharedPtr<FSession> Value = Current.Pin();
        if (Value && Game && Value->Game.Get() == Game) return Value;
        return nullptr;
    }

    bool FSession::Take(FEMetaQuestJoin& Join)
    {
        if (!CanUse() || Joins.IsEmpty()) return false;
        Join = MoveTemp(Joins[0]);
        Joins.RemoveAt(0);
        return true;
    }
}

void UEMetaQuestLibrary::PlatformStarted(const UObject* WorldContextObject, bool bSuccess)
{
    if (UEMetaSubsystem* Meta = UEMetaSubsystem::Get(WorldContextObject))
    {
        Meta->Execute(TEXT("Quest.Started"), {{TEXT("Success"), bSuccess ? TEXT("1") : TEXT("0")}}, [](FEMetaReply) {});
    }
}

FEMetaQuestStatus UEMetaQuestLibrary::GetQuestStatus(const UObject* WorldContextObject)
{
    const auto Session = EMetaQuest::SessionFor(EF::GetGameInstance(WorldContextObject));
    if (!Session || (Session->StillOwner && !Session->StillOwner())) return {};
    return Session->Status;
}

bool UEMetaQuestLibrary::TakeQuestJoin(const UObject* WorldContextObject, FEMetaQuestJoin& Join)
{
    Join = {};
    const auto Session = EMetaQuest::SessionFor(EF::GetGameInstance(WorldContextObject));
    return Session && Session->Take(Join);
}

namespace EMetaQuest
{
    static FGuid Direct(const UObject* Context, FName Operation, FEMetaArgs Args, FEMetaDone Done)
    {
        UEMetaSubsystem* Meta = UEMetaSubsystem::Get(Context);
        const auto Session = Meta ? SessionFor(Meta->GetGameInstance()) : nullptr;
        if (!Session || !Session->CanUse())
        {
            FEMetaReply Reply;
            Reply.Result = FEFResult::NotAvailable(Source, TEXT("Quest account unavailable"));
            if (Done) Done(MoveTemp(Reply));
            return {};
        }
        Args.Add(TEXT("ExpectedUser"), Session->User);
        return Meta->Execute(Operation, Args, MoveTemp(Done));
    }
}

FGuid UEMetaQuestLibrary::AddCount(const UObject* Context, const FString& Id, int64 Delta, FEMetaDone Done)
{
    return EMetaQuest::Direct(Context, TEXT("Quest.AddCount"),
        {{TEXT("Id"), Id}, {TEXT("Count"), LexToString(Delta)}}, MoveTemp(Done));
}

FGuid UEMetaQuestLibrary::AddFields(const UObject* Context, const FString& Id, const FString& Bits, FEMetaDone Done)
{
    return EMetaQuest::Direct(Context, TEXT("Quest.AddFields"), {{TEXT("Id"), Id}, {TEXT("Bits"), Bits}}, MoveTemp(Done));
}

FGuid UEMetaQuestLibrary::SubmitScore(const UObject* Context, const FString& Id, int64 Score, FEMetaDone Done)
{
    return EMetaQuest::Direct(Context, TEXT("Quest.SubmitScore"),
        {{TEXT("Id"), Id}, {TEXT("Score"), LexToString(Score)}}, MoveTemp(Done));
}

FGuid UEMetaQuestLibrary::SetGroupPresence(const UObject* Context, const FEMetaQuestJoin& Session, bool bJoinable, FEMetaDone Done)
{
    return EMetaQuest::Direct(Context, TEXT("Quest.SetPresence"), {{TEXT("Destination"), Session.Destination},
        {TEXT("Lobby"), Session.Lobby}, {TEXT("Match"), Session.Match}, {TEXT("Joinable"), bJoinable ? TEXT("1") : TEXT("0")}},
        MoveTemp(Done));
}

class FExtendedMetaQuestModule : public IModuleInterface
{
public:
    virtual void StartupModule() override
    {
#if WITH_EMETA_QUEST
        bRegistered = EMeta::Register(TEXT("Quest"), &EMetaQuest::MakeBridge);
#endif
    }

    virtual void ShutdownModule() override
    {
        if (bRegistered) EMeta::Unregister(TEXT("Quest"));
    }
private:
    bool bRegistered = false;
};

IMPLEMENT_MODULE(FExtendedMetaQuestModule, ExtendedMetaQuest)
