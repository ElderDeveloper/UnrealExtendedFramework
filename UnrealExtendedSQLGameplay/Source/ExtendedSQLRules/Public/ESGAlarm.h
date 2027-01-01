// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGPlan.h"
#include "Messages/EFMessageSubsystem.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ESGAlarm.generated.h"

struct FESQLSessionEvent;

/** Work of one feature that becomes due by itself. Both functions are native, pure and only read. */
struct EXTENDEDSQLRULES_API FESGAlarmSource
{
	/** World milliseconds of the earliest due work, or -1. Root holds the committed rows of all features. */
	int64 (*Next)(const FJsonObject& Root, int64 Now) = nullptr;
	/** The host plan that settles due work, at most Limit pieces of it. */
	FString (*Plan)(int32 Limit) = nullptr;
	int32 Limit = 16;
	/** Set it when Next reads rows of other features too. */
	bool bReadsOthers = false;
};

namespace ESG
{
	/** One entry per feature, registered in StartupModule. Equal deadlines run in order of the names. */
	EXTENDEDSQLRULES_API bool RegisterAlarm(const FString& Feature, const FESGAlarmSource& Source);
	EXTENDEDSQLRULES_API void UnregisterAlarm(const FString& Feature);
}

/** Everything in one scope that happens by itself. It opens the scope for play with rule_open, sleeps until
 * the first deadline, settles bounded pages and starts again after a reopen from the saved rows. A feature
 * that cannot settle its work is reported and tried again later. It never stops the others. */
class EXTENDEDSQLRULES_API FESGAlarm final : public TSharedFromThis<FESGAlarm>
{
public:
	/** The profile must track rule_scope. The host advances the world clock of the session. What the Gameplay editor has
	 * written into the catalog of the profile is installed by itself. Definitions of your own go in before, and Catalog
	 * names their version, so features can tell whether something changed. */
	static TSharedPtr<FESGAlarm> Start(TSharedRef<FESQLSession> Session, const FString& Scope, const FString& Issuer = TEXT("alarm"), const FString& Catalog = {});
	~FESGAlarm();
	void Stop();
	bool IsStopped() const { return !Watch; }
	/** The next deadline over all features, or -1. */
	int64 NextDue() const;
	/** Every settled page and every failure. Feature, result. */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnWake, const FString&, const FESGResult&);
	FOnWake OnWake;
	/** True when the scope is open for play. The result of the last page of rule_open names what could not be repaired. */
	bool IsOpen() const { return bOpened; }
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnOpened, const FESGResult&);
	FOnOpened OnOpened;
	/** Remove records that ended longer ago than this many world milliseconds, about once a minute while nothing
	 * is due. Zero keeps everything until the host calls rule_prune itself. */
	int64 KeepFinishedMs = 0;

private:
	friend class UESGAlarmSubsystem;
	struct FLine
	{
		FESGAlarmSource Source;
		TWeakPtr<FJsonObject> Rows;
		int64 Due = -1;
		int32 Page = 1, Failures = 0, Rounds = 0;
		int64 At = -1;
		double RetryAt = 0;
		/** Its work is refused until something else that is due has been settled. */
		bool bWaits = false;
		bool bKnown = false;
	};
	void Update();
	void Name();
	void Open();
	void Clean();
	void Look();
	void Wake(const FString& Feature);
	void Settled(const FString& Feature, int64 Due, const FESGResult& Result);
	TWeakPtr<FESQLSession> Database;
	FString Scope, Issuer, Catalog, SessionId;
	TSortedMap<FString,FLine> Lines;
	FDelegateHandle Pulse;
	int64 Watch = 0, Serial = 0;
	double LookAt = 0, CleanAt = 0;
	int32 LookFailures = 0, OpenPage = 32;
	bool bDirty = true, bFresh = false, bBusy = false, bOpened = false;
	/** The tables of the editor have been read, or the profile has none. */
	bool bRead = false;
	/** Why the next page has to go on without the feature that it stands at. */
	FString GiveUp;
	/** A single piece of work did not fit into the scope. First the finished records leave. When the world opens and that was
	 * not enough, the feature stays as it is. */
	bool bMakeRoom = false, bRoomMade = false, bGaveUp = false, bFreed = false, bAgain = false;
};

/** An alarm for a named profile and scope, also before the profile opens. */
USTRUCT()
struct EXTENDEDSQLRULES_API FESGAlarmBinding
{
	GENERATED_BODY()
	UPROPERTY() FString Profile;
	UPROPERTY() FString Scope;
	UPROPERTY() FString Issuer = TEXT("alarm");
	UPROPERTY() FString Catalog;
	UPROPERTY() int64 KeepFinishedMs = 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FESGScopeOpened, const FString&, Profile, const FString&, Scope, const FString&, Report);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FESGAlarmStalled, const FString&, Profile, const FString&, Scope, const FString&, Feature, const FString&, Reason);

/** Host alarms by configuration or Blueprint. They follow the profile when it closes and opens again. */
UCLASS(Config=Game)
class EXTENDEDSQLRULES_API UESGAlarmSubsystem final : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Open this scope for play, then settle jobs, offers and the deadlines of every enabled feature when they
	 * are due. The definitions of the Gameplay editor that lie in the catalog of the profile are installed first, and a
	 * saved world follows what has changed in them. Install definitions of your own before and name their version in
	 * Catalog. With KeepFinishedMs above zero records that ended longer ago than that leave the world by themselves.
	 * Call it again after installing other definitions while the game runs: with another Catalog the scope opens once
	 * more for them. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay")
	bool WatchGameplayScope(const FString& Profile, const FString& Scope, const FString& Issuer = TEXT("alarm"), const FString& Catalog = TEXT(""), int64 KeepFinishedMs = 0);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay")
	void UnwatchGameplayScope(const FString& Profile, const FString& Scope);

	/** True while the alarm runs. NextMs is the next deadline in world milliseconds, or -1. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay")
	bool NextGameplayWake(const FString& Profile, const FString& Scope, int64& NextMs) const;

	/** A feature could not settle due work. It is tried again later, less and less often. */
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGAlarmStalled OnGameplayWakeStalled;

	/** The saved world is ready for players. The report lists records that a feature could not repair, and in "content"
	 * what was done with the definitions of the editor. */
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGScopeOpened OnGameplayScopeOpened;

private:
	friend class FESGAlarmMessageTest;
	UPROPERTY(Config) TArray<FESGAlarmBinding> Bindings;
	TMap<FString,FESGAlarmBinding> Registered;
	TMap<FString,TSharedPtr<FESGAlarm>> Alarms;
	FEFMessageListenerHandle ReadyListener, ClosedListener;
	void Ready(FGameplayTag Channel, const FESQLSessionEvent& Event);
	void Closed(FGameplayTag Channel, const FESQLSessionEvent& Event);
	bool Attach(const FString& Key, const FESGAlarmBinding& Binding);
};
