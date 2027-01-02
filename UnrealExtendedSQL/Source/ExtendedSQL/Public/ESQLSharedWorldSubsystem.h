// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSharedWorld.h"
#include "ESQLSubsystem.h"
#include "ESQLSharedWorldSubsystem.generated.h"

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLSharedWorldSetup
{
	GENERATED_BODY()

	/** Staged durable profile, as in Open SQL Durable Profile. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World")
	FString ProfileId;
	/** Names the shared world in the online service. The same for every member. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World")
	FString SharedId;
	/** Stable account ID of the local player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World")
	FString PlayerId;
	/** What the others see while this player hosts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World")
	FString PlayerName;
	/** What the others need to join this PC, such as a lobby ID. Set SQL Shared World Join changes it later. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World")
	FString Join;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World")
	EESQLSharedTakeOver TakeOver = EESQLSharedTakeOver::Never;
	/** Start a new world if nothing has been stored yet. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World")
	bool bCreateIfMissing = true;
	/** Optional. The ID of an older copy to go back to. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World")
	FGuid Copy;
	/** Optional. A leftover, or the closed file of a local world to share. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World")
	FString SourcePath;
	/** All releases of the world once there is more than one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World")
	TArray<FESQLRelease> Releases;
	/** Newcomers to seed when the world opens. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World")
	TArray<FString> Players;
	/** Optional. Its current state is stored with every copy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World")
	TObjectPtr<USaveGame> PairedSaveGame = nullptr;
	/** Seconds between automatic copies. Zero stores only on request and when leaving. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World", meta=(ClampMin="0"))
	double SaveSeconds = 300;
	/** Others can replace this host once it has been silent for longer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World", meta=(ClampMin="30", ClampMax="3600"))
	int32 LeaseSeconds = 180;
	/** Limit on one uncompressed copy in megabytes, including the paired object. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Shared World", meta=(ClampMin="1", ClampMax="256"))
	int32 MaxMB = 64;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLSharedWorldInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	FString ProfileId;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	FString SharedId;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	EESQLSharedPhase Phase = EESQLSharedPhase::Idle;
	/** Another PC has the world. State tells who and how to join. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	bool bHostedByOther = false;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	FESQLSharedState State;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	bool bCreated = false;
	/** This PC went on with its own file after a crash. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	bool bResumed = false;
	/** A game update or a newcomer has changed the world while it opened. The paired object is from before that. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	bool bUpdated = false;
	/** Worlds on this PC with progress that never reached the shared world. Each can be a Source Path. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	TArray<FString> Leftovers;
	/** Once this exceeds the lease, another PC may host without this one knowing. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	double SecondsSinceContact = 0;
	/** Why the last step failed, for logs and developer UI. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	FString Message;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FESQLSharedWorldChanged, EESQLSharedEvent, Event, const FESQLSharedWorldInfo&, Info);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FESQLSharedWorldSeen, const FString&, SharedId, const FESQLSharedState&, State, const FString&, Error);

/**
 * Shared worlds for staged profiles and Blueprint. A game module first says where they are stored with SetStorage or SetHosting.
 * One world at a time per profile. Its session is the one that the SQL subsystem finds under the profile ID.
 */
UCLASS(BlueprintType)
class EXTENDEDSQL_API UESQLSharedWorldSubsystem final : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	using FStorageFactory = TFunction<TSharedPtr<IESQLSharedStorage>(const FString& SharedId)>;
	using FHostingFactory = TFunction<TSharedPtr<IESQLSharedHosting>(const FString& SharedId)>;
	/** Where the data of a shared world is kept. Call again after another player has signed in. */
	void SetStorage(FStorageFactory Factory, int32 KeepCopies = 3);
	/** Another way to decide who hosts, such as a project server. */
	void SetHosting(FHostingFactory Factory);
	/** Keep all shared worlds in a folder, for trying them in PIE or on two PCs without an online service. Not for a shipped game. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Shared World", meta=(DisplayName="Use SQL Shared World Folder"))
	void UseSharedWorldFolder(const FString& Folder);

	/** Same checks as UESQLSubsystem::OpenCheckedBundle. The answer comes with Opened or Open Failed. */
	FESQLResult Open(const FESQLSharedWorldSetup& Setup, UESQLSubsystem::FBundleCheck CheckBundle = nullptr);
	/** Become the host. False if it could not even start. Otherwise On Shared World Changed tells Opened or Open Failed. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Shared World", meta=(DisplayName="Open SQL Shared World"))
	bool OpenSharedWorld(const FESQLSharedWorldSetup& Setup, FString& Error);
	/** Store a copy now. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Shared World", meta=(DisplayName="Save SQL Shared World"))
	bool SaveSharedWorld(const FString& ProfileId);
	/** Close the session, store the rest and let others host. Wait for Left before the game quits. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Shared World", meta=(DisplayName="Leave SQL Shared World"))
	bool LeaveSharedWorld(const FString& ProfileId);
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Shared World", meta=(DisplayName="Set SQL Shared World Join"))
	bool SetSharedWorldJoin(const FString& ProfileId, const FString& Join);
	UFUNCTION(BlueprintPure, Category="Extended SQL|Shared World", meta=(DisplayName="Get SQL Shared World"))
	bool GetSharedWorld(const FString& ProfileId, FESQLSharedWorldInfo& Info) const;
	/** The object that came with the opened world, or null. It can be from another player, so check what it contains. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Shared World", meta=(DisplayName="Load SQL Shared World Object", DeterminesOutputType="ExpectedClass"))
	USaveGame* LoadSharedWorldObject(const FString& ProfileId, TSubclassOf<USaveGame> ExpectedClass);
	/** Delete a leftover for good. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Shared World", meta=(DisplayName="Remove SQL Shared World Leftover"))
	bool RemoveSharedWorldLeftover(const FString& ProfileId, const FString& Path);
	/** Who hosts and which copies exist, for a menu. The answer comes with On Shared World Seen. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Shared World", meta=(DisplayName="Look At SQL Shared World"))
	bool LookAtSharedWorld(const FString& SharedId);

	/** The world behind a profile for native code. */
	TSharedPtr<FESQLSharedWorld> FindSharedWorld(const FString& ProfileId) const;
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnChanged, EESQLSharedEvent, const FESQLSharedWorldInfo&);
	FOnChanged OnSharedWorldChangedNative;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Shared World")
	FESQLSharedWorldChanged OnSharedWorldChanged;
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnSeen, const FString&, const FESQLSharedReply&);
	FOnSeen OnSharedWorldSeenNative;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Shared World")
	FESQLSharedWorldSeen OnSharedWorldSeen;

private:
	struct FEntry;
	TSharedPtr<IESQLSharedHosting> FindHosting(const FString& SharedId);
	TMap<FString, TSharedPtr<FEntry>> Entries;
	FHostingFactory MakeHosting;
	/** One per shared world for as long as possible, because it also remembers for how long a host has been silent. */
	TMap<FString, TSharedPtr<IESQLSharedHosting>> Methods;
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<USaveGame>> PairedGames;
};
