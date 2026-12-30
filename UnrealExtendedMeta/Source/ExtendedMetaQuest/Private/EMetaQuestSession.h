// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "EMetaQuestLibrary.h"
#include "EMetaBridge.h"

namespace EMetaQuest
{
    constexpr const TCHAR* Source = TEXT("MetaQuest");
    constexpr const TCHAR* Section = TEXT("ExtendedMeta.Quest");

    // A known store object may be read, but writing it requires a separate explicit grant.
    struct FPolicy
    {
        bool bMixedAges = true;
        bool bFollowers = false;
        bool bImmersive = false;
        bool bInvites = false;
        TArray<FString> Achievements;
        TArray<FString> ClientAchievements;
        TArray<FString> Leaderboards;
        TArray<FString> ClientLeaderboards;
        TArray<FString> Destinations;
        TArray<FString> Products;

        void Read();
        bool Social() const { return bImmersive && !Destinations.IsEmpty(); }
    };

    struct FSession
    {
        FPolicy Policy;
        TWeakObjectPtr<UGameInstance> Game;
        FEMetaQuestStatus Status;
        FString User;
        TArray<FEMetaQuestJoin> Joins;
        // Queried at the point of use, including between SDK callbacks and our next tick.
        TFunction<bool()> StillOwner;
        bool CanUse() const { return Status.bAccountReady && StillOwner && StillOwner(); }
        bool Take(FEMetaQuestJoin& Join);
    };

    extern TWeakPtr<FSession> Current;
    TSharedPtr<FSession> SessionFor(const UGameInstance* Game);
    bool IsIdentifier(const FString& Value);
    inline bool ContainsId(const TArray<FString>& Values, const FString& Value)
    {
        return Values.ContainsByPredicate([&Value](const FString& Other)
        {
            return Other.Equals(Value, ESearchCase::CaseSensitive);
        });
    }

    bool ParseInteger(const FString& Value, int64& Number);

#if WITH_EMETA_QUEST
    TSharedPtr<IEMetaBridge> MakeBridge();
#endif
}
