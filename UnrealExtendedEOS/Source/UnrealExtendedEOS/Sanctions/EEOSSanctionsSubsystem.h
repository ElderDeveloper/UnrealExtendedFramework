// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Shared/EEOSSubsystem.h"
#include "EEOSSanctionsSubsystem.generated.h"

// Target-scoped delegates carry the id they were invoked for so concurrent
// operations against different targets can be correlated by listeners.
// TargetUserId is always the BARE Product User ID (composite "<EAS>|<PUID>"
// inputs are normalized), or an empty string when the input had no parseable PUID.
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnEOSSanctionsQueried, bool, bSuccess, const FString&, TargetUserId, const TArray<FEEOSSanction>&, Sanctions);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSSanctionCheckCompleted, const FEEOSSanctionCheck&, Check);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEOSPlayerReportSent, bool, bSuccess, const FString&, TargetUserId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEOSSanctionAppealSent, bool, bSuccess, const FString&, SanctionId);

/**
 * Manages EOS player reports, sanctions queries, and the sanctions appeal system.
 *
 * Results are kept per player, so several players can be checked at the same time. Every check, report and
 * appeal is answered once, also when the local login changes before EOS replies. Only a shutdown ends them silently.
 */
UCLASS()
class UNREALEXTENDEDEOS_API UEEOSSanctionsSubsystem : public UEEOSSubsystem
{
	GENERATED_BODY()

public:

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ── Actions ──────────────────────────────────────────────────────────────

	/**
	 * Checks one player for active sanctions. The answer comes through OnSanctionCheckCompleted and
	 * OnSanctionsQueried, both with the player's bare PUID.
	 *
	 * A check that fails for a reason that may pass (a timeout, a lost connection, a rate limit, a sanction that
	 * could not be read) is repeated before it is answered: see Sanction Check Retries in the project settings.
	 * When it fails for good, the player's status is Unknown, or still Sanctioned when an earlier check found a
	 * sanction that holds. The game decides what Unknown means: refuse the player, or let them in and remove them
	 * when a later check finds a ban.
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Sanctions")
	void QueryActiveSanctions(const FString& TargetUserId);

	/** Send a player behavior report */
	UFUNCTION(BlueprintCallable, Category = "EOS|Sanctions")
	void SendPlayerReport(const FString& TargetUserId, const FString& Reason, const FString& Message);

	/** Send a player report with a specific category */
	UFUNCTION(BlueprintCallable, Category = "EOS|Sanctions")
	void SendPlayerReportWithCategory(const FString& TargetUserId, const FString& Category, const FString& Reason, const FString& Message);

	/**
	 * Submit an appeal for a sanction. Result arrives via OnSanctionAppealSent
	 * with the SanctionId for correlation.
	 * NOTE: AppealMessage is NOT transmitted — the EOS SDK appeal API
	 * (EOS_Sanctions_CreatePlayerSanctionAppeal) has no message field. The
	 * parameter is kept for future SDK support and is logged locally only.
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Sanctions")
	void AppealSanction(const FString& SanctionId, EEOSSanctionAppealType AppealType, const FString& AppealMessage);

	// ── Queries ──────────────────────────────────────────────────────────────

	// These answer from the checks made so far and start none. TargetUserId is a bare Product User ID or a
	// composite "<EpicAccountId>|<ProductUserId>" net-id string, as in QueryActiveSanctions.

	/** Everything known about one player. Unknown when they were never checked. */
	UFUNCTION(BlueprintPure, Category = "EOS|Sanctions")
	FEEOSSanctionCheck GetSanctionCheck(const FString& TargetUserId) const;

	/** Whether the player has an active sanction, as far as is known. False for a player whose status is Unknown. */
	UFUNCTION(BlueprintPure, Category = "EOS|Sanctions")
	bool IsPlayerSanctioned(const FString& TargetUserId) const;

	/** The player's active sanctions from the last check that worked. */
	UFUNCTION(BlueprintPure, Category = "EOS|Sanctions")
	TArray<FEEOSSanction> GetPlayerSanctions(const FString& TargetUserId) const;

	/** One of the player's active sanctions, by its id. */
	UFUNCTION(BlueprintPure, Category = "EOS|Sanctions")
	bool GetPlayerSanctionById(const FString& TargetUserId, const FString& SanctionId, FEEOSSanction& OutSanction) const;

	/** How many active sanctions the player has. */
	UFUNCTION(BlueprintPure, Category = "EOS|Sanctions")
	int32 GetPlayerSanctionCount(const FString& TargetUserId) const;

	/** The sanctions of whoever was last checked successfully, which may be another player than you expect. */
	UFUNCTION(BlueprintPure, Category = "EOS|Sanctions", meta = (DeprecatedFunction, DeprecationMessage = "Use GetPlayerSanctions, which takes the player."))
	TArray<FEEOSSanction> GetCachedSanctions() const;

	/** As GetCachedSanctions: about whoever was last checked successfully. */
	UFUNCTION(BlueprintPure, Category = "EOS|Sanctions", meta = (DeprecatedFunction, DeprecationMessage = "Use IsPlayerSanctioned, which takes the player."))
	bool HasActiveSanctions() const;

	/** As GetCachedSanctions: about whoever was last checked successfully. */
	UFUNCTION(BlueprintPure, Category = "EOS|Sanctions", meta = (DeprecatedFunction, DeprecationMessage = "Use GetPlayerSanctionById, which takes the player."))
	bool GetSanctionById(const FString& SanctionId, FEEOSSanction& OutSanction) const;

	/** As GetCachedSanctions: about whoever was last checked successfully. */
	UFUNCTION(BlueprintPure, Category = "EOS|Sanctions", meta = (DeprecatedFunction, DeprecationMessage = "Use GetPlayerSanctionCount, which takes the player."))
	int32 GetSanctionCount() const;

	// ── Delegates ────────────────────────────────────────────────────────────

	/** The answer to one QueryActiveSanctions call, with the player's status: Clean, Sanctioned or Unknown. */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Sanctions")
	FOnEOSSanctionCheckCompleted OnSanctionCheckCompleted;

	/**
	 * The same answer without the status. TargetUserId = bare PUID of the queried user (empty when the
	 * input had no parseable PUID). On failure (bSuccess=false) Sanctions holds what is still active of this
	 * player's own last good check, and is empty when there was none.
	 */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Sanctions")
	FOnEOSSanctionsQueried OnSanctionsQueried;

	/** Report result. TargetUserId = bare PUID of the reported user (empty when the input had no parseable PUID). */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Sanctions")
	FOnEOSPlayerReportSent OnPlayerReportSent;

	/** Appeal result. SanctionId = the sanction ReferenceId the appeal was submitted for. */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Sanctions")
	FOnEOSSanctionAppealSent OnSanctionAppealSent;

private:

	/** One QueryActiveSanctions call, across its attempts. */
	struct FCheckRequest
	{
		/** Bare PUID; empty when the input had none. */
		FString ProductUserId;
		/** EFCallContext of the caller; active again while the result is broadcast. */
		int64 CallContext = 0;
		/** How often the check was repeated so far. */
		int32 Retries = 0;
	};
	void StartCheck(const FCheckRequest& Request);
	/** Repeats the check or answers the call. bMayPass: the failure can be gone in a moment. */
	void HandleCheckAnswer(const FCheckRequest& Request, bool bWorked, const TArray<FEEOSSanction>& Sanctions, const FString& Error, bool bMayPass);

	/** By bare PUID. A failed check keeps the player's last good sanctions. */
	TMap<FString, FEEOSSanctionCheck> Checks;
	/** Whom the deprecated queries without a player answer about. */
	FString LastCheckedPlayer;

	friend struct FEEOSSanctionsTestAccess;
};
