// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESQLAuthority.h"
#include "ESQLCompatibility.h"
#include "ESQLHostStream.h"
#include "ESQLReplica.h"
#include "ESQLStream.h"
#include "GameFramework/Actor.h"
#include "ESQLChannel.generated.h"

/** Project fingerprints must include catalog row numbering and every active gameplay pack. */
struct EXTENDEDSQLNET_API FESQLJoin
{
	FString Projection, Commands, Catalog, Packs;
	/** Optional public diagnostics. These never influence join eligibility or the lobby tag. */
	FESQLCatalogManifest Diagnostics{};
	FString Mismatch(const FESQLJoin& Guest) const;
	FString LobbyTag() const;
};

/** Keep one of these with the game instance per authenticated player, never on the map actor. */
struct EXTENDEDSQLNET_API FESQLPeer
{
	FESQLHostStream Sender;
	FString Player;
	double DetachedAt = 0;
#if ESQL_PROBE
	int32 FlushPolls = 0, FlushSends = 0;
#endif
};

/** A guest binds this state to the replacement channel after travel. */
struct EXTENDEDSQLNET_API FESQLGuest
{
	FESQLStreamClient Receiver;
	FESQLReplica Replica;
	FString LayoutTag;
	FString World;
	int64 Epoch = 0;
	FString Error;
	FESQLCatalogReport CatalogReport;
	TFunction<void(int64, EESQLStatus, const FString&)> OnReply;
	TFunction<void(const TArray<uint8>&)> InspectReceived;
#if ESQL_PROBE
	int32 FlushPolls = 0, FlushApplies = 0;
#endif
	/** Map travel keeps an idle view but discards the replica during a pending apply. */
	void Disconnect();
	/** Drop the view and every unanswered request, as at a logout. */
	void Forget();

private:
	friend class AESQLChannel;
	uint64 Binding = 0;
	void DropView();
	void Answer(int64 Number, EESQLStatus Status, const FString& Reason = {});
	// Requests without a final answer, all of one world and epoch.
	TArray<int64> Unanswered;
	FString AskedWorld;
	int64 AskedEpoch = 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESQLCatalogMismatch, const FESQLCatalogReport&, Report);

/** Per-connection actor. The game creates it with the authenticated player controller as owner. */
UCLASS(BlueprintType, NotBlueprintable, Transient)
class EXTENDEDSQLNET_API AESQLChannel : public AActor
{
	GENERATED_BODY()

public:
	AESQLChannel();
	/** Set before binding. A manifest supplied in the native join takes precedence. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Network")
	bool SetCatalogDiagnostics(const FESQLCatalogManifest& Manifest);
	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Network")
	FESQLCatalogMismatch OnCatalogMismatch;
	/** Authenticate the server-side handle first. A new actor always needs a fresh handle. */
	bool BindHost(TSharedRef<FESQLAuthority> Authority, uint64 Handle, TSharedRef<FESQLPeer> Peer,
		const FESQLJoin& Identity, const FString& World, int64 Epoch, uint64& Evicted);
	bool BindGuest(TSharedRef<FESQLGuest> Guest, const FESQLJoin& Identity,
		TSharedRef<const FESQLPolicy> Policy, const FString& CatalogPath = {});
	/** Supply a committed cut and server-resolved groups before pumping. The channel binds the player. */
	bool Publish(TSharedRef<const FESQLPolicy> Policy, TSharedRef<const FESQLResidentCut> Cut, FESQLViewer Viewer);
	/** Compatibility for callers holding copied images. Prefer one PinResidents call shared by all viewers. */
	bool Publish(const FESQLPolicy& Policy, const TArray<FESQLTableImage>& Images, FESQLViewer Viewer);
	/** An unfinished pump may retry once before the current world's network flush. */
	void Pump();
	bool Ready() const { return bAccepted && (!Local || OwnsGuest()); }
	bool Started() const { return bBound; }
	bool Idle() const;
	/** Each call on a live channel gets one OnReply. Busy on the next tick means that the view was not current and nothing was sent. */
	void Request(int64 Number, const FString& Name, int32 Version, const TArray<FESQLValue>& Arguments);
	TFunction<void(const TArray<uint8>&)> InspectSent;
	int64 BytesSent = 0;
	int32 PeakBytes = 0, PeakMessages = 0;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UFUNCTION(Server, Reliable) void ServerHello(int32 Protocol, const FString& Projection, const FString& Commands,
		const FString& Catalog, const FString& Packs, int64 OldStream, int64 OldBatch);
	UFUNCTION(Client, Reliable) void ClientWelcome(const FString& Problem, const FString& World, int64 Epoch);
	UFUNCTION(Client, Reliable) void ClientCatalogDetails(const FString& Manifest);
	FString CatalogDetails;
	UFUNCTION(Client, Reliable) void ClientFragment(const TArray<uint8>& Bytes);
	UFUNCTION(Server, Reliable) void ServerReceipt(const TArray<uint8>& Bytes);
	UFUNCTION(Server, Reliable) void ServerRequest(const FString& World, int64 Epoch, int64 Number, const FString& Name,
		int32 Version, const TArray<FESQLValue>& Arguments);
	UFUNCTION(Client, Reliable) void ClientResult(int64 Number, uint8 Status, const FString& Reason);

	void Reject(const FString& Problem);
	void RequestFlushPoll();
	void CancelFlushPoll();
	void PollBeforeFlush(float DeltaSeconds, uint64 Frame);
	void PumpHost(bool bLate);
	bool PumpGuest();
	TWeakObjectPtr<UWorld> FlushWorld;
	FDelegateHandle FlushHandle;
	uint64 DispatchedFrame = MAX_uint64;
	bool OwnsGuest() const { return Local && Local->Binding == GuestBinding; }
	bool CheckGuestSession(const TSharedPtr<FESQLSession>& Bound);
	bool CanDeliver() const;
	void Deliver(const TArray<uint8>& Bytes);
	TArray<TArray<uint8>> Deferred;
	TArray<int64> Unsent;
	bool Connected() const;
	TSharedPtr<FESQLAuthority> Gate;
	TSharedPtr<FESQLPeer> Remote;
	TSharedPtr<FESQLGuest> Local;
	uint64 GuestBinding = 0;
	TSharedPtr<const FESQLPolicy> GuestPolicy;
	FString GuestCatalog;
	FESQLJoin Join;
	FString WorldId;
	int64 WorldEpoch = 0;
	uint64 ConnectionId = 0;
	int64 ResumeStream = 0, ResumeBatch = 0;
	int64 BudgetedStream = 0;
	double BudgetedRecovery = -1;
	bool bBound = false, bAccepted = false, bFirst = true, bJoining = false;
	// After is the last cut submitted before the reply. Any newer one contains the command's effect. The project
	// may still submit that cut later in the frame in which the command completed.
	struct FReply { int64 Number; EESQLStatus Status; FString Reason; int64 After; uint64 Frame; };
	TArray<FReply> Pending;
	void SendReplies();
};
