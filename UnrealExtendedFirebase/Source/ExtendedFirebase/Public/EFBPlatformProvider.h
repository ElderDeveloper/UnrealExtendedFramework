// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/EFBListenerHandle.h"
#include "EFBDocument.h"
#include "EFBErrors.h"
#include "EFBServiceCore.h"
#include "EFBTypes.h"
#include "Platform/EFPlatformProvider.h"
#include "EFBPlatformProvider.generated.h"

class UEFBAppSubsystem;
class UEFBAuthSubsystem;
class UEFBDatabaseSubsystem;
class UEFBFirestoreSubsystem;
class UEFBFunctionsSubsystem;
class UEFBInstallationsSubsystem;
class UEFBStorageSubsystem;

/**
 * UnrealExtendedFoundation platform provider backed by Firebase (§10.1, §14).
 *
 * Provider name: "Firebase".
 * - CloudStorage -> Cloud Storage at {CloudFilesRoot}/{uid}/{FileName}
 * - Stats        -> Cloud Firestore at {StatsCollection}/{uid} (Direct or Callable)
 * - Leaderboards -> Cloud Firestore at {LeaderboardsCollection}/{board}/entries/{uid} (Direct or Callable)
 * - Achievements -> Cloud Firestore at {AchievementsCollection}/{uid}/items/{id}
 * - Presence     -> Realtime Database at {PresenceRoot}/{uid} (Native OnDisconnect or REST heartbeat)
 * - Erasure      -> DeleteUserAndData() (§14 item 11)
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBPlatformProvider : public UEFPlatformProviderSubsystem
{
	GENERATED_BODY()

public:
	using FFriendsProvider = TFunction<TArray<FString>()>;
	using FOnErasureDone = TFunction<void(const FEFBBatchResult& Result)>;

	static UEFBPlatformProvider* Get(const UObject* WorldContextObject);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	virtual FName GetProviderName() const override { return TEXT("Firebase"); }
	virtual bool SupportsFeature(EEFPlatformFeature Feature) const override;
	virtual bool IsFeatureAvailable(EEFPlatformFeature Feature) const override;
	virtual FEFPlatformUser GetLocalUser() const override;

	// Achievements (§10.1)
	virtual void UnlockAchievement(const FString& AchievementId, FOnResult OnDone) override;
	virtual void SetAchievementProgress(const FString& AchievementId, float Progress, FOnResult OnDone) override;
	virtual void QueryAchievements(FOnAchievements OnDone) override;

	// Stats (§10.1)
	virtual void UpdateStats(const TArray<FEFStatUpdate>& Updates, FOnResult OnDone) override;
	virtual void QueryStats(const TArray<FString>& StatIds, FOnStats OnDone) override;

	// Leaderboards (§10.1)
	virtual void SubmitScore(const FString& LeaderboardId, int64 Score, FOnResult OnDone) override;
	virtual void QueryLeaderboard(const FString& LeaderboardId, EEFLeaderboardRange Range, int32 Count, FOnLeaderboard OnDone) override;

	// Cloud storage (§10.1)
	virtual void WriteCloudFile(const FString& FileName, const TArray<uint8>& Data, FOnResult OnDone) override;
	virtual void ReadCloudFile(const FString& FileName, FOnCloudFile OnDone) override;
	virtual void DeleteCloudFile(const FString& FileName, FOnResult OnDone) override;
	virtual void ListCloudFiles(FOnCloudFiles OnDone) override;

	// Presence (§10.1)
	virtual void SetPresence(const FString& Status, const TMap<FString, FString>& Properties, FOnResult OnDone) override;

	/**
	 * Supplies friend UIDs for EEFLeaderboardRange::Friends queries (§4.7, §10.1).
	 * Up to 300 friends are queried in batches of 30; without a provider, Friends queries answer NotAvailable.
	 */
	void SetFriendsProvider(FFriendsProvider Provider);
	void ClearFriendsProvider();

	/**
	 * Erases the signed-in user's platform-layer data (cloud files, stats, achievements, leaderboard entries,
	 * presence), then Installations ID, then the Firebase Auth account (§14 item 11).
	 * Reports every step in FEFBBatchResult.
	 */
	void DeleteUserAndData(FOnErasureDone OnDone, const TArray<FString>& ExtraLeaderboardIds = TArray<FString>());

	/**
	 * Evaluates whether another player's Realtime Database presence snapshot should be treated as online
	 * using the server clock and 2x HeartbeatSeconds staleness window (§10.1, §11.12).
	 */
	static bool IsPresenceEntryOnline(const FEFBDatabaseSnapshot& Snapshot, const FEFBServerClock& ServerClock, float HeartbeatSeconds = 60.f);

	/**
	 * Pure window math helper for AroundUser leaderboards (§10.1):
	 * Combines entries strictly above the user (already ordered best->worst), the user's entry at UserRank,
	 * and entries strictly below the user (best->worst) into at most Count ranked entries.
	 */
	static TArray<FEFLeaderboardEntry> BuildAroundUserWindow(
		const TArray<FEFLeaderboardEntry>& EntriesAboveBestFirst,
		const FEFLeaderboardEntry& UserEntry,
		int32 UserRank,
		const TArray<FEFLeaderboardEntry>& EntriesBelowBestFirst,
		int32 Count);

private:
	struct FPendingCall
	{
		int64 Id = 0;
		double DeadlineMonotonic = 0.0;
		TFunction<void(const FEFResult&)> CancelOrTimeout;
	};

	UEFBAppSubsystem* GetApp() const;
	UEFBAuthSubsystem* GetAuth() const;
	UEFBFirestoreSubsystem* GetFirestore() const;
	UEFBDatabaseSubsystem* GetDatabase() const;
	UEFBStorageSubsystem* GetStorage() const;
	UEFBFunctionsSubsystem* GetFunctions() const;
	UEFBInstallationsSubsystem* GetInstallations() const;

	bool IsServiceCompiledIn(EEFPlatformFeature Feature) const;
	bool ValidateGameThread(TFunction<void(const FEFResult&)> OnError) const;
	void DeferCallback(TFunction<void()> Fn) const;
	bool ValidateCallReady(EEFPlatformFeature Feature, FString& OutUid, FEFResult& OutError) const;
	bool IsSessionStillCurrent(int64 ExpectedSessionGen) const;
	static FEFResult AdaptError(const FEFBError& Error);
	static FString JoinPath(const FString& Root, const FString& Tail);
	static FString NormalizeCloudFileName(const FString& FileName);
	static FEFBLeaderboardBoardConfig ResolveBoardConfig(const FString& LeaderboardId);

	int64 RegisterPendingCall(TFunction<void(const FEFResult&)> CancelOrTimeout);
	bool ConsumePendingCall(int64 CallId);
	void CancelAllPendingCalls();
	void EnsureTimeoutTicker();
	bool TickTimeouts(float DeltaTime);

	// Internal retry loops for REST direct precondition writes
	void RunKeepBestSubmitAttempt(
		int64 CallId,
		int64 ExpectedSessionGen,
		const FString& DocPath,
		const FString& Uid,
		const FString& DisplayName,
		int64 Score,
		const FEFBLeaderboardBoardConfig& Board,
		int32 Attempt,
		FOnResult OnDone);

	void RunAchievementProgressAttempt(
		int64 CallId,
		int64 ExpectedSessionGen,
		const FString& DocPath,
		float ClampedProgress,
		int32 Attempt,
		FOnResult OnDone);

	// Presence management
	void SendPresencePayload(const FString& Uid, bool bOnline, const FString& Status, const TMap<FString, FString>& Properties, TFunction<void(const FEFBError&)> OnDone);
	void EnsurePresenceHeartbeat();
	void StopPresenceTracking(bool bWriteOffline);
	bool TickPresenceHeartbeat(float DeltaTime);
	void ArmNativeOnDisconnect(const FString& Uid);

	// Auth / lifecycle hooks
	void HandleAuthStateChanged(const FEFBUser& User, bool bSignedIn, EEFBAuthStateReason Reason);
	void HandleBeforeSignOut(bool bClearCache);
	void HandleSignOutFinalize();
	void HandleWillEnterBackground();
	void HandleResume();

	TSharedPtr<FEFBServiceCore> ServiceCore;
	FFriendsProvider FriendsProvider;
	FEFBListenerHandle AuthListenerHandle;
	FEFBListenerHandle ConnectedListenerHandle;
	FDelegateHandle BeforeSignOutHandle;
	FDelegateHandle SignOutFinalizeHandle;
	FDelegateHandle BackgroundHandle;
	FDelegateHandle ResumeHandle;
	FTSTicker::FDelegateHandle TimeoutTickerHandle;
	FTSTicker::FDelegateHandle PresenceTickerHandle;

	int64 NextCallId = 0;
	TMap<int64, FPendingCall> PendingCalls;

	FString LastSignedInUid;
	bool bPresenceActive = false;
	FString LastPresenceStatus;
	TMap<FString, FString> LastPresenceProperties;
	double LastPresenceHeartbeatMonotonic = 0.0;

	bool bWriteOfflineOnSignOutFinalize = false;
	FString PendingSignOutOfflineUid;
	FString PendingSignOutOfflineStatus;
	TMap<FString, FString> PendingSignOutOfflineProperties;
};
