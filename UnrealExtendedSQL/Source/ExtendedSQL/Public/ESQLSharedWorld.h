// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Containers/Ticker.h"
#include "ESQLSession.h"
#include "ESQLSharedStorage.h"
#include "ESQLSharedWorld.generated.h"

class USaveGame;

/** Where this PC stands with a shared world. */
UENUM(BlueprintType)
enum class EESQLSharedPhase : uint8
{
	/** This PC does not host. */
	Idle,
	/** Asking for the right to host, or waiting until a silent host can be replaced. */
	Reserving,
	/** Loading and checking the world. */
	Loading,
	Hosting,
	/** The session is closing or closed. The last changes get stored, then the others can host. */
	Leaving,
	/** Another PC hosts now and nothing from this PC is stored any more. End the session and join the new host. */
	Lost
};

UENUM(BlueprintType)
enum class EESQLSharedEvent : uint8
{
	/** Another PC has the world. This one gets it if the host stays silent. */
	Waiting,
	Opened,
	OpenFailed,
	Saved,
	/** The world on this PC is fine. The next attempt follows by itself. */
	SaveFailed,
	/** No answer from the storage. Once the lease is over, others can replace this host. */
	Offline,
	Online,
	Left,
	/** The last changes are safe on this PC but not stored yet. The next attempt follows by itself. */
	LeaveFailed,
	Lost
};

struct EXTENDEDSQL_API FESQLSharedOptions
{
	/** Private absolute folder on this PC for the files of this shared world. Keep it out of cloud backups. */
	FString Directory;
	/** Release plan of the world. Players lists newcomers to seed when the world opens, as in FESQLWorld::Prepare. */
	FESQLWorldPlan Plan;
	/** Resident and tracked tables and limits of the session. The world fills in the rest. */
	FESQLProfile Profile;
	/** Stable account ID of the local player, and the name that the others see. */
	FString HostId, HostName;
	/** What others need to join this PC, such as a lobby ID. SetJoin changes it later. */
	FString Join;
	/** Open the prepared file as a durable authority, such as with UESQLSubsystem::OpenSession. Empty opens a session that the
	 * caller updates. */
	TFunction<FESQLResult(const FESQLProfile& Profile, TSharedPtr<FESQLSession>& Out)> Open;
	/** Close that session again. Empty calls FESQLSession::Close. */
	TFunction<FESQLResult(FESQLSession& Session)> Close;
	/** Store this object with every copy. A shared world is stored either always or never with one. */
	TFunction<USaveGame*()> Game;
	/** Limit on one uncompressed copy, including the game object. */
	int32 MaxBytes = 64 * 1024 * 1024;
	/** Time between automatic copies. Zero stores only on request and when leaving. */
	double SaveSeconds = 300;
	/** A host that is silent for longer can be replaced. It shows a sign of life three times as often. */
	int32 LeaseSeconds = 180;
	/** Files are named Prefix, the reservation, .db and Suffix. Set Suffix to what Open appends to the path, as in PIE. */
	FString Prefix = TEXT("shared_"), Suffix;
	/** Seconds that only go forward. Empty uses FPlatformTime. */
	TFunction<double()> Clock;
};

struct EXTENDEDSQL_API FESQLSharedOpen
{
	EESQLSharedTakeOver TakeOver = EESQLSharedTakeOver::Never;
	/** Start a new world if nothing has been stored yet. Otherwise the answer is NotFound. */
	bool bCreateIfMissing = false;
	/** Go on with a world of this PC instead of the newest copy: a local world to share, or a leftover. Use the closed world file,
	 * or the folder of its save slot if the shared world has a game object. */
	FString SourcePath;
	/** Older copy to go back to. */
	FGuid Copy;
};

struct EXTENDEDSQL_API FESQLSharedOpened
{
	FESQLResult Result;
	FESQLSharedState State;
	TSharedPtr<FESQLSession> Session;
	/** Game object of the opened state. It can come from another player, so check it before loading it. */
	TArray<uint8> PairedData;
	/** Nothing was stored before. This is a new world. */
	bool bCreated = false;
	/** This PC was the last host and went on with its own file, including what it had not stored yet. */
	bool bResumed = false;
	/** A game update or a newcomer has changed the world on the way in. PairedData is from before that. */
	bool bUpdated = false;
	/** Worlds on this PC with progress that never reached the shared world, each usable as SourcePath. See RemoveLeftover. */
	TArray<FString> Leftovers;
	FESQLUpgradeReport Upgrade;
};

/**
 * One shared world on one PC: get the right to host, load the newest copy, store new ones while it is played, hand it on.
 * Friends who are not hosting join the host. Two PCs can never both store their own version of the world.
 *
 * Game thread. Every call answers once. Nothing is stored when this object is destroyed, see Leave.
 */
class EXTENDEDSQL_API FESQLSharedWorld final
{
public:
	using FDone = IESQLSharedHosting::FDone;
	using FOpened = TFunction<void(FESQLSharedOpened)>;
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnEvent, EESQLSharedEvent, const FESQLResult&);

	FESQLSharedWorld(TSharedRef<IESQLSharedHosting> Hosting, FESQLSharedOptions Options);
	~FESQLSharedWorld();
	FESQLSharedWorld(const FESQLSharedWorld&) = delete;
	FESQLSharedWorld& operator=(const FESQLSharedWorld&) = delete;

	/** Who hosts and which copies exist, for a menu. */
	void Look(FDone Done);
	/** Become the host. InUse: another PC hosts, and State.Join tells how to join it. */
	void Open(const FESQLSharedOpen& Request, FOpened Done);
	/** Store a copy now. A success without an upload if nothing has changed. */
	void Save(FDone Done = {});
	/** Close the session, store the rest and let others host. */
	void Leave(FDone Done = {});
	/** Stop without storing anything and without closing the session. This PC can still go on with its own file until somebody
	 * else hosts. */
	void Stop();
	/** Tell the others how to join this PC. Up to 128 characters. */
	bool SetJoin(const FString& Join);
	/** The core ticker calls this. Only a loop that waits needs to, such as one that leaves before the game exits. */
	void Tick();

	EESQLSharedPhase GetPhase() const;
	/** As of the last answer. */
	const FESQLSharedState& GetState() const;
	TSharedPtr<FESQLSession> GetSession() const;
	/** Another PC had the world at the last answer. False for what this PC itself left behind in a crash. */
	bool IsHostedByOther() const;
	/** Once this exceeds the lease, somebody else may host without this PC knowing. */
	double GetSecondsSinceContact() const;
	/** Delete a leftover for good. */
	bool RemoveLeftover(const FString& Path);
	FOnEvent& OnEvent();

private:
	TSharedRef<struct FESQLSharedWorldImpl> Impl;
	FTSTicker::FDelegateHandle Ticker;
};
