// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NativeGameplayTags.h"
#include "Platform/EFLobbyTypes.h"
#include "EFPlatformMessages.generated.h"

/**
 * Message bus channels the platform and lobby subsystems send on (see UEFMessageSubsystem). Listen
 * with Partial Match on Extended.Platform to hear all of them, or on Extended.Platform.Lobby for the
 * lobby ones.
 */
namespace EFPlatformMessages
{
	/** Payload FEFAchievementUnlockedMessage. */
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(AchievementUnlocked);

	/** Payload FEFScoreSubmittedMessage. */
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(ScoreSubmitted);

	/** Payload FEFLobbyEnteredMessage. */
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LobbyEntered);

	/** Payload FEFLobbyLeftMessage. */
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LobbyLeft);

	/** Payload FEFLobbyMemberMessage. */
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LobbyMemberJoined);

	/** Payload FEFLobbyMemberMessage. */
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LobbyMemberLeft);

	/** Payload FEFLobbyServerMessage. */
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LobbyServerAnnounced);

	/** Payload FEFLobbyInviteMessage. */
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LobbyInviteAccepted);
}

USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFAchievementUnlockedMessage
{
	GENERATED_BODY()

	/** The game's achievement id. */
	UPROPERTY(BlueprintReadOnly, Category = "Platform")
	FName AchievementId;

	UPROPERTY(BlueprintReadOnly, Category = "Platform")
	FName Provider;
};

USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFScoreSubmittedMessage
{
	GENERATED_BODY()

	/** The game's leaderboard id. */
	UPROPERTY(BlueprintReadOnly, Category = "Platform")
	FName LeaderboardId;

	UPROPERTY(BlueprintReadOnly, Category = "Platform")
	int64 Score = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Platform")
	FName Provider;
};

USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFLobbyEnteredMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FEFLobbyInfo Lobby;
};

USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFLobbyLeftMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FEFLobbyId LobbyId;

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	EEFLobbyLeaveReason Reason = EEFLobbyLeaveReason::Left;
};

USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFLobbyMemberMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FEFLobbyId LobbyId;

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FEFLobbyMember Member;

	/** Why the member is gone. Only for LobbyMemberLeft. */
	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	EEFLobbyLeaveReason Reason = EEFLobbyLeaveReason::Left;
};

USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFLobbyServerMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FEFLobbyId LobbyId;

	/** For ClientTravel, as UEFLobbySubsystem::GetServerAddress returns it. */
	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FString Address;
};

USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFLobbyInviteMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FEFLobbyInvite Invite;
};
