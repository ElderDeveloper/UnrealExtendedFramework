// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "EDiscordTypes.h"
#include "Misc/Optional.h"
#include "Result/EFResult.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "EDiscordSubsystem.generated.h"

class FEDiscordWorker;
struct FEDiscordNews;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FEDiscordEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEDiscordUserEvent, const FEDiscordUser&, User);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEDiscordJoinEvent, const FString&, JoinSecret);

/**
 * The player's Discord app: shows what they are doing in the game on their profile (Rich Presence), and
 * lets friends join them.
 *
 *     UEDiscordSubsystem::Get(this)->SetActivityText(TEXT("Exploring the docks"), TEXT("Chapter 3"));
 *
 * A game that sets its presence through Extended Platform needs none of this: UEDiscordPlatformProvider
 * shows that presence on Discord as well.
 *
 * - The plugin talks to the Discord app on the player's own computer. The player logs in to nothing, and
 *   without the app nothing happens.
 * - It looks for the app when the game starts and goes on until it is there. The activity shows again
 *   whenever the app comes back, and goes when the game ends.
 * - Discord takes five activities in 20 seconds. Set as many as you like: the latest always gets there.
 * - Works on Windows, macOS and Linux. Elsewhere, on dedicated servers and without an Application ID every
 *   call is safe and does nothing. Extended.Status says what is in the way.
 */
UCLASS()
class EXTENDEDDISCORD_API UEDiscordSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	using FOnResult = TFunction<void(const FEFResult& Result)>;

	/** Seconds a call waits for Discord before it fails with TimedOut. An activity may have to wait 20 for its turn. */
	static constexpr float CallTimeoutSeconds = 30.f;

	static UEDiscordSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// Connection

	/** Whether Discord can be used here at all. False on consoles and phones, so that a menu can hide its option there. */
	UFUNCTION(BlueprintPure, Category = "Extended Discord")
	bool CanConnect() const { return FindObstacle().IsEmpty(); }

	/** Looks for the player's Discord app until it is there. Runs by itself at the start unless Connect On Start is off. */
	UFUNCTION(BlueprintCallable, Category = "Extended Discord")
	void Connect();

	/** Takes the activity off the player's profile and stops looking for Discord, e.g. when they turn it off in the options. */
	UFUNCTION(BlueprintCallable, Category = "Extended Discord")
	void Disconnect();

	UFUNCTION(BlueprintPure, Category = "Extended Discord")
	EEDiscordState GetState() const { return State; }

	UFUNCTION(BlueprintPure, Category = "Extended Discord")
	bool IsConnected() const { return State == EEDiscordState::Connected; }

	/** The player's Discord account. Empty while not connected. */
	UFUNCTION(BlueprintPure, Category = "Extended Discord")
	FEDiscordUser GetUser() const { return User; }

	/** The player's Discord app was found. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Discord")
	FEDiscordUserEvent OnConnected;

	/** The Discord app is gone. The plugin goes on looking for it, unless Disconnect was called. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Discord")
	FEDiscordEvent OnDisconnected;

	// Activity

	/** Replaces everything the profile shows about the game. */
	UFUNCTION(BlueprintCallable, Category = "Extended Discord")
	void SetActivity(const FEDiscordActivity& NewActivity);

	/**
	 * OnDone hears once whether Discord shows it, or a newer one that has replaced it. While Discord is not
	 * running that is NotAvailable, and the activity shows as soon as it is.
	 */
	void SetActivity(const FEDiscordActivity& NewActivity, FOnResult OnDone);

	/** Changes the two lines of text and nothing else. */
	UFUNCTION(BlueprintCallable, Category = "Extended Discord")
	void SetActivityText(const FString& Details, const FString& ActivityState);

	/** Changes the images and nothing else. */
	UFUNCTION(BlueprintCallable, Category = "Extended Discord")
	void SetActivityImages(const FEDiscordImage& LargeImage, const FEDiscordImage& SmallImage);

	/** Changes the group and nothing else. Call it again whenever someone joins or leaves. */
	UFUNCTION(BlueprintCallable, Category = "Extended Discord")
	void SetActivityParty(const FEDiscordParty& Party);

	/** Counts the time on the profile from now, e.g. at the start of a match. */
	UFUNCTION(BlueprintCallable, Category = "Extended Discord")
	void RestartActivityTime();

	/** Shows nothing until the activity is set again. */
	UFUNCTION(BlueprintCallable, Category = "Extended Discord")
	void ClearActivity();

	/** The activity as the game has set it, without the defaults of the project settings. */
	UFUNCTION(BlueprintPure, Category = "Extended Discord")
	FEDiscordActivity GetActivity() const { return Activity; }

	// Invites

	/**
	 * The player accepted an invite, or was let in: join the game that JoinSecret stands for. Check it like
	 * anything that comes from another computer.
	 */
	UPROPERTY(BlueprintAssignable, Category = "Extended Discord|Invites")
	FEDiscordJoinEvent OnJoin;

	/** Someone asks to join the player. Show who, and answer with Answer Join Request. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Discord|Invites")
	FEDiscordUserEvent OnJoinRequest;

	/** Lets someone in who asked through On Join Request, or turns them down. */
	UFUNCTION(BlueprintCallable, Category = "Extended Discord|Invites")
	void AnswerJoinRequest(const FEDiscordUser& Requester, bool bAccept);

	/**
	 * The join secret of an invite that was accepted before anything was bound to On Join, such as the one
	 * that started the game. Ask when the main menu is ready to join a game. Returns false when there is
	 * none, and each one only once.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Discord|Invites")
	bool TakePendingJoin(FString& OutJoinSecret);

	/**
	 * Tells the player's computer how to start the game, so that Discord can when they accept an invite
	 * while it is not running. Runs by itself with Register Launch Command in the project settings.
	 * SteamAppId 0 starts the game's executable directly. Returns false when it could not be done.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Discord|Invites")
	bool RegisterLaunchCommand(int32 SteamAppId = 0);

private:
	struct FPendingCall
	{
		/** Answered once Discord has answered this version of the activity or a later one. */
		int64 Version = 0;
		double DeadlineSeconds = 0.0;
		FOnResult OnDone;
	};

	/** What keeps the plugin from running here. Empty when nothing does. */
	FString FindObstacle() const;

	/** "off: Connect In Editor is off in the project settings" */
	FString DescribeOff() const;

	bool Tick(float DeltaSeconds);
	void HandleNews(const FEDiscordNews& Item);
	void SetState(EEDiscordState NewState);

	/** Ends the connection and its thread. */
	void StopWorker();

	/** Notes the problem for Extended.Status, and logs it once. */
	void Report(const FString& Problem);

	/** Shows Activity, with the defaults of the project settings where it leaves something out. */
	void SendActivity(FOnResult OnDone = nullptr);

	/** Answers the calls that wait for UpToVersion or an earlier version. */
	void AnswerCalls(int64 UpToVersion, const FEFResult& Result);

	/** Calls OnDone on the next tick, never inside the call that asked. */
	static void AnswerLater(FOnResult OnDone, const FEFResult& Result);

	uint64 StateRevision = 0;
	bool bStopping = false;
	EEDiscordState State = EEDiscordState::Off;
	FEDiscordUser User;

	FEDiscordActivity Activity;
	/** ClearActivity was called last: not even the defaults show. */
	bool bCleared = false;

	/** The connection. Null while the plugin does not look for Discord. */
	TSharedPtr<FEDiscordWorker> Worker;
	FTSTicker::FDelegateHandle TickHandle;

	/** What the connection got last, and which version that was. */
	TOptional<FString> SentActivity;
	int64 SentVersion = 0;

	/** The latest version Discord has answered, and what it said. */
	int64 AnsweredVersion = 0;
	FEFResult LastAnswer;
	TArray<FPendingCall> PendingCalls;

	/** A join secret nobody was there to hear. */
	FString PendingJoin;

	TSet<FString> ReportedProblems;
	bool bReportedProblem = false;

	FDateTime StartedUtc;
	int32 StatusHandle = 0;
};
