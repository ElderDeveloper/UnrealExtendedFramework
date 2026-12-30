// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaQuestProvider.h"

#include "EMetaQuestSession.h"
#include "EMetaSubsystem.h"
#include "Engine/GameInstance.h"
#include "Platform/EFPlatformSubsystem.h"
#include "Subsystems/SubsystemCollection.h"

bool UEMetaQuestProvider::ShouldCreateSubsystem(UObject* Outer) const
{
#if WITH_EMETA_QUEST
    return EMeta::BuildProfile() == TEXT("Quest") && !IsRunningCommandlet() && Super::ShouldCreateSubsystem(Outer);
#else
    return false;
#endif
}

void UEMetaQuestProvider::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    WriteQueue = GetGameInstance()->GetSubsystem<UEFPlatformSubsystem>();
    Requests = Collection.InitializeDependency<UEMetaSubsystem>();
}

void UEMetaQuestProvider::Deinitialize()
{
    bStopping = true;
    WriteQueue.Reset();
    if (UEMetaSubsystem* Runtime = Requests.Get())
    {
        const TSet<FGuid> Calls = MoveTemp(Outstanding);
        for (const FGuid& Id : Calls) Runtime->CancelRequest(Id);
    }
    Requests.Reset();
    Super::Deinitialize();
}

void UEMetaQuestProvider::ObserveQueueUser(uint64 Current, EMetaQuest::EQueueObservation Observation)
{
    check(IsInGameThread());
    UEFPlatformSubsystem* Queue = WriteQueue.Get();
    if (bStopping || !Queue || Queue->FindProvider(GetProviderName()) != this) return;

    // Foundation 1.9 matches both fields. Never pass NAME_None or an empty user.
    const uint64 Departed = QueuedOwner.Observe(Current, Observation);
    if (Departed)
        Queue->DiscardQueuedWritesForProvider(GetProviderName(), LexToString(Departed));
}

bool UEMetaQuestProvider::SupportsFeature(EEFPlatformFeature Feature) const
{
    const auto Session = EMetaQuest::SessionFor(GetGameInstance());
    EMetaQuest::FPolicy InitialPolicy;
    if (!Session) InitialPolicy.Read(); // Foundation may ask before the adapter starts.
    const auto& Policy = Session ? Session->Policy : InitialPolicy;
    switch (Feature)
    {
    case EEFPlatformFeature::Achievements: return !Policy.Achievements.IsEmpty();
    case EEFPlatformFeature::Leaderboards: return !Policy.Leaderboards.IsEmpty();
    case EEFPlatformFeature::Presence: return Policy.Social();
    default: return false;
    }
}

bool UEMetaQuestProvider::IsFeatureAvailable(EEFPlatformFeature Feature) const
{
    const auto Session = EMetaQuest::SessionFor(GetGameInstance());
    return !bStopping && Session && Session->CanUse() && SupportsFeature(Feature);
}

FEFPlatformUser UEMetaQuestProvider::GetLocalUser() const
{
    FEFPlatformUser User;
    User.Provider = GetProviderName();
    const auto Session = EMetaQuest::SessionFor(GetGameInstance());
    if (!bStopping && Session && Session->CanUse())
    {
        User.bSignedIn = true;
        User.UserId = Session->User;
    }
    return User;
}

void UEMetaQuestProvider::Run(FName Operation, FEMetaArgs Args, FEMetaDone Done)
{
    UEMetaSubsystem* Runtime = Requests.Get();
    const auto Session = EMetaQuest::SessionFor(GetGameInstance());
    if (bStopping || !Runtime || !Session || !Session->CanUse())
    {
        FEMetaReply Reply;
        Reply.Result = FEFResult::NotAvailable(GetProviderName(), TEXT("Quest account unavailable"));
        Done(MoveTemp(Reply));
        return;
    }

    Args.Add(TEXT("ExpectedUser"), Session->User);
    // Account for a synchronous completion before Execute returns its request ID.
    struct FCall { FGuid Id; bool bFinished = false; };
    const auto Call = MakeShared<FCall>();
    Call->Id = Runtime->Execute(Operation, Args,
        [Weak = TWeakObjectPtr<UEMetaQuestProvider>(this), Call, Done = MoveTemp(Done)](FEMetaReply Reply)
        {
            Call->bFinished = true;
            if (Weak.IsValid()) Weak->Outstanding.Remove(Call->Id);
            Reply.Result.Source = EMetaQuest::Source;
            Done(MoveTemp(Reply));
        });
    if (!Call->bFinished && Call->Id.IsValid()) Outstanding.Add(Call->Id);
}

void UEMetaQuestProvider::UnlockAchievement(const FString& Id, FOnResult OnDone)
{
    Run(TEXT("Quest.Unlock"), {{TEXT("Id"), Id}}, [Done = MoveTemp(OnDone)](FEMetaReply Reply) { Done(Reply.Result); });
}

void UEMetaQuestProvider::SetAchievementProgress(const FString& Id, float Progress, FOnResult OnDone)
{
    if (Progress == 1.f) UnlockAchievement(Id, MoveTemp(OnDone));
    else OnDone(NotSupported(TEXT("Absolute progress. Use Quest.AddCount or Quest.AddFields")));
}

void UEMetaQuestProvider::QueryAchievements(FOnAchievements OnDone)
{
    Run(TEXT("Quest.Achievements"), {}, [Done = MoveTemp(OnDone)](FEMetaReply Reply)
    {
        TArray<FEFAchievementState> Out;
        for (const FEMetaRow& Row : Reply.Rows)
        {
            auto& State = Out.AddDefaulted_GetRef();
            State.ProviderId = Row.Fields.FindRef(TEXT("Id"));
            State.bUnlocked = Row.Fields.FindRef(TEXT("Unlocked")) == TEXT("1");
            State.Progress = FCString::Atof(*Row.Fields.FindRef(TEXT("Progress")));
            int64 Seconds = 0;
            if (EMetaQuest::ParseInteger(Row.Fields.FindRef(TEXT("UnlockTime")), Seconds) && Seconds > 0 && Seconds <= 253402300799LL)
                State.UnlockTimeUtc = FDateTime::FromUnixTimestamp(Seconds);
        }
        Done(Reply.Result, Out);
    });
}

void UEMetaQuestProvider::SubmitScore(const FString& Id, int64 Score, FOnResult OnDone)
{
    Run(TEXT("Quest.SubmitScore"), {{TEXT("Id"), Id}, {TEXT("Score"), LexToString(Score)}},
        [Done = MoveTemp(OnDone)](FEMetaReply Reply) { Done(Reply.Result); });
}

void UEMetaQuestProvider::QueryLeaderboard(const FString& Id, EEFLeaderboardRange Range, int32 Count, FOnLeaderboard OnDone)
{
    const TCHAR* Which = Range == EEFLeaderboardRange::Friends ? TEXT("Friends")
        : Range == EEFLeaderboardRange::AroundUser ? TEXT("AroundUser") : TEXT("Top");
    Run(TEXT("Quest.Leaderboard"), {{TEXT("Id"), Id}, {TEXT("Range"), Which}, {TEXT("Count"), LexToString(Count)}},
        [Done = MoveTemp(OnDone)](FEMetaReply Reply)
        {
            TArray<FEFLeaderboardEntry> Out;
            for (const FEMetaRow& Row : Reply.Rows)
            {
                auto& Entry = Out.AddDefaulted_GetRef();
                Entry.UserId = Row.Fields.FindRef(TEXT("UserId"));
                Entry.DisplayName = Row.Fields.FindRef(TEXT("DisplayName"));
                Entry.Rank = FCString::Atoi(*Row.Fields.FindRef(TEXT("Rank")));
                Entry.Score = FCString::Atoi64(*Row.Fields.FindRef(TEXT("Score")));
                Entry.bIsLocalUser = Row.Fields.FindRef(TEXT("Local")) == TEXT("1");
            }
            Done(Reply.Result, Out);
        });
}

void UEMetaQuestProvider::SetPresence(const FString& Status, const TMap<FString,FString>& Properties, FOnResult OnDone)
{
    if (!Status.IsEmpty())
    {
        OnDone(NotSupported(TEXT("Free-text presence")));
        return;
    }
    Run(Properties.IsEmpty() ? TEXT("Quest.ClearPresence") : TEXT("Quest.SetPresence"), Properties,
        [Done = MoveTemp(OnDone)](FEMetaReply Reply) { Done(Reply.Result); });
}
