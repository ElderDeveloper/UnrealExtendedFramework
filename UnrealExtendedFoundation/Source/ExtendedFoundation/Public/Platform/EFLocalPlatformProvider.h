// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Platform/EFPlatformProvider.h"
#include "EFLocalPlatformProvider.generated.h"

class FJsonObject;

/**
 * The "Local" provider: achievements, stats, leaderboards and (optionally) cloud storage kept on
 * this machine under Saved/ExtendedPlatform, and lobbies kept in memory while playing in the editor.
 *
 * It lets the platform layer work in the editor and in builds sold without a store, and makes
 * every platform call testable offline. Leaderboards hold the local user's best scores (higher is
 * better), so Top returns a personal best table and Friends returns the same.
 *
 * Calls answer on the next tick, like a real service; calls still waiting when the provider shuts
 * down finish then, so no write is lost. Enabled with bEnableLocalProvider; cloud storage only
 * with bLocalProviderCloudStorage.
 *
 * Lobbies (bLocalProviderLobbies, editor only) are shared by every game instance of the process, so
 * the players of a Play In Editor session meet in them. Each of those players is a different user.
 */
UCLASS()
class EXTENDEDFOUNDATION_API UEFLocalPlatformProvider : public UEFPlatformProviderSubsystem
{
	GENERATED_BODY()

public:
	static const FName ProviderName;

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	virtual FName GetProviderName() const override { return ProviderName; }
	virtual bool IsFeatureAvailable(EEFPlatformFeature Feature) const override;
	virtual bool SupportsFeature(EEFPlatformFeature Feature) const override { return true; }
	virtual bool IsFallbackProvider() const override { return true; }
	virtual FEFPlatformUser GetLocalUser() const override;

	virtual void UnlockAchievement(const FString& AchievementId, FOnResult OnDone) override;
	virtual void SetAchievementProgress(const FString& AchievementId, float Progress, FOnResult OnDone) override;
	virtual void QueryAchievements(FOnAchievements OnDone) override;
	virtual void UpdateStats(const TArray<FEFStatUpdate>& Updates, FOnResult OnDone) override;
	virtual void QueryStats(const TArray<FString>& StatIds, FOnStats OnDone) override;
	virtual void SubmitScore(const FString& LeaderboardId, int64 Score, FOnResult OnDone) override;
	virtual void QueryLeaderboard(const FString& LeaderboardId, EEFLeaderboardRange Range, int32 Count, FOnLeaderboard OnDone) override;
	virtual void WriteCloudFile(const FString& FileName, const TArray<uint8>& Data, FOnResult OnDone) override;
	virtual FEFResult WriteCloudFileNow(const FString& FileName, const TArray<uint8>& Data) override;
	virtual void ReadCloudFile(const FString& FileName, FOnCloudFile OnDone) override;
	virtual void DeleteCloudFile(const FString& FileName, FOnResult OnDone) override;
	virtual void ListCloudFiles(FOnCloudFiles OnDone) override;
	virtual void SetPresence(const FString& Status, const TMap<FString, FString>& Properties, FOnResult OnDone) override;

	// Lobbies, in EFLocalLobbies.cpp

	virtual int32 GetMaxLobbyMembers() const override { return 250; }
	virtual void CreateLobby(const FEFLobbySettings& Settings, FOnLobby OnDone) override;
	virtual void FindLobbies(const FEFLobbySearch& Search, FOnLobbies OnDone) override;
	virtual void QueryLobby(const FString& LobbyId, FOnLobby OnDone) override;
	virtual void JoinLobby(const FString& LobbyId, FOnLobby OnDone) override;
	virtual void LeaveLobby(const FString& LobbyId, FOnResult OnDone) override;
	virtual void UpdateLobby(const FString& LobbyId, const FEFLobbyUpdate& Update, FOnResult OnDone) override;
	virtual void SetLobbyMemberAttributes(const FString& LobbyId, const TMap<FString, FString>& Attributes, FOnResult OnDone) override;
	virtual void KickLobbyMember(const FString& LobbyId, const FString& MemberId, FOnResult OnDone) override;
	virtual void PromoteLobbyMember(const FString& LobbyId, const FString& MemberId, FOnResult OnDone) override;
	virtual void InviteToLobby(const FString& LobbyId, const FString& MemberId, FOnResult OnDone) override;
	/** There is no window to open, so this invites every other player of the Play In Editor session. */
	virtual void ShowLobbyInviteUI(const FString& LobbyId, FOnResult OnDone) override;
	virtual bool GetLobby(const FString& LobbyId, FEFLobbyInfo& OutLobby) const override;
	virtual FString GetListenServerAddress() const override;

	/**
	 * Which store the lobbies behave like. False, the default: like EOS, the store itself removes a kicked
	 * member and closes a lobby that ends with its owner. True: like Steam on a bad day, it does neither,
	 * and does not know the names of the other members, so that is left to the members' games.
	 */
	static void SetBareLobbyStoreForTests(bool bBare);

	/** Folder holding Profile.json and the Cloud folder, and the platform subsystem's QueuedWrites.json. */
	static FString GetStorageRoot();

	/** Points storage at another folder, e.g. a throwaway one in tests. Empty restores the default. Takes effect for providers initialized afterwards. */
	static void SetStorageRootForTests(const FString& Root);

	/** Whether SetStorageRootForTests points storage at another folder now. */
	static bool HasStorageRootForTests();

	/** Best scores kept per leaderboard. */
	static constexpr int32 MaxScoresPerLeaderboard = 100;

	const FString& GetPresenceStatus() const { return PresenceStatus; }

private:
	struct FAchievement
	{
		bool bUnlocked = false;
		float Progress = 0.f;
		FDateTime UnlockTimeUtc;
	};

	struct FScore
	{
		int64 Score = 0;
		FDateTime TimeUtc;
	};

	struct FPendingWork
	{
		int64 Id = 0;
		TFunction<void(UEFLocalPlatformProvider& This)> Work;
		TFunction<void()> Cancel;
	};

	void LoadProfile();
	bool SaveProfile() const;
	FString GetProfilePath() const;
	FString GetCloudFolder() const;
	bool IsValidCloudFileName(const FString& FileName) const;
	FEFResult SaveCloudFile(const FString& FileName, const TArray<uint8>& Data) const;

	/** Runs Work on the next tick. When the provider shuts down first, runs Cancel instead, or Work when there is no Cancel. */
	void Later(TFunction<void(UEFLocalPlatformProvider& This)> Work, TFunction<void()> Cancel = nullptr);

	FEFResult Ok() const;
	FEFResult Fail(const FString& Code, const FString& Message) const;

	/** Takes the lowest number no other game instance of the process has. */
	void TakeSeat();
	/** Leaves every lobby and gives the number back. */
	void LeaveSeat();

	FString StorageRoot;
	FString UserId;
	/** 0 for the first game instance of the process, 1 for the next. Makes the players of a Play In Editor session different users. */
	int32 Seat = 0;
	TMap<FString, FAchievement> Achievements;
	TMap<FString, int64> Stats;
	TMap<FString, TArray<FScore>> Leaderboards;
	FString PresenceStatus;
	TMap<FString, FString> PresenceProperties;

	/** Work from Later that has not run yet, oldest first. */
	TArray<FPendingWork> PendingWork;
	int64 LastWorkId = 0;

	/** Counts the cloud writes, in the order they were asked for. */
	int64 LastCloudWrite = 0;
	/** File name -> the number of the last write that was done at once. */
	TMap<FString, int64> CloudWritesAtOnce;
};
