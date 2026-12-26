// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ESQLSession.h"
#include "ESQLPersistence.h"
#include "ESQLAttachmentComponent.generated.h"

class APlayerController;
struct FESQLGuestWork;

UENUM(BlueprintType)
enum class EESQLAttachmentStatus : uint8
{
	Completed,
	Denied,
	Unavailable,
	Conflict,
	Busy,
	Invalid,
	TimedOut,
	Disconnected
};

/** Keep only sql_attachment_index in the replicated policy. The payload remains on the authority. */
struct EXTENDEDSQLNET_API FESQLAttachmentStore
{
	static constexpr int32 MaxBytes = 8 * 1024 * 1024;
	static FString Schema();
	static bool ValidKey(const FString& Key);
	/** Append an atomic create (base 0) or compare-and-swap update to a trusted project command. */
	static bool AppendPut(FESQLCommand& Command, const FString& Key, int64 BaseRevision, TArray<uint8> Bytes);
	/** Returns revision, stamp, byte_count and payload. A matching stamp suppresses the payload. */
	static FESQLStatement Fetch(const FString& Key, int64 Revision, int32 Limit, const FGuid& CachedStamp = {});
};

USTRUCT(BlueprintType)
struct EXTENDEDSQLNET_API FESQLAttachmentResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Attachments")
	int64 Request = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Attachments")
	FString Key;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Attachments")
	bool bUpload = false;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Attachments")
	EESQLAttachmentStatus Status = EESQLAttachmentStatus::Invalid;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Attachments")
	int64 Revision = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Attachments")
	bool bFromCache = false;

	/** Populated for successful downloads only. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Attachments")
	TArray<uint8> Bytes;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FESQLAttachmentProgress, int64, Request, int32, Transferred, int32, Total);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESQLAttachmentFinished, const FESQLAttachmentResult&, Result);
DECLARE_MULTICAST_DELEGATE_OneParam(FESQLAttachmentNativeFinished, const FESQLAttachmentResult&);

/** Configure independently on the authority and owning client. No plan, paths or player IDs are requested over RPC. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLNET_API FESQLGuestCheckpointOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Guest Checkpoints")
	FESQLWorldPlan Plan;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Guest Checkpoints")
	TArray<FESQLPlayerTable> Tables;
	/** Expected local identity. Never used to grant server access. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Guest Checkpoints")
	FString LocalPlayerId;
	/** Absolute directory for this client's portable profile generations. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Guest Checkpoints")
	FString Directory;
	/** Real seconds between requests on the owning client. Zero disables automatic checkpoints. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Guest Checkpoints")
	float IntervalSeconds = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Guest Checkpoints")
	int32 Retain = 2;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQLNET_API FESQLGuestCheckpointResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Guest Checkpoints")
	int64 Request = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Guest Checkpoints")
	EESQLAttachmentStatus Status = EESQLAttachmentStatus::Invalid;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Guest Checkpoints")
	FString Path;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Guest Checkpoints")
	int64 Rows = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Guest Checkpoints")
	FString Error;
	/** True for Find Latest Guest Checkpoint Async, false for a save. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Guest Checkpoints")
	bool bLookup = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESQLGuestCheckpointFinished, const FESQLGuestCheckpointResult&, Result);
DECLARE_MULTICAST_DELEGATE_OneParam(FESQLGuestCheckpointNativeFinished, const FESQLGuestCheckpointResult&);

/**
 * Add to the owning PlayerController. Both ends allow one outstanding operation per component.
 * Override AuthorizeAttachment on the server. A zero return from Download/Upload means no request was started.
 */
UCLASS(BlueprintType, Blueprintable, ClassGroup=(Network), meta=(BlueprintSpawnableComponent))
class EXTENDEDSQLNET_API UESQLAttachmentComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UESQLAttachmentComponent();

	/** The authority's session ID. The client never selects a profile or a table. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Extended SQL|Attachments")
	FString ProfileId;

	/** Use a native session instead of looking up ProfileId in the game instance. */
	void SetAttachmentSession(TSharedRef<FESQLSession> Session);

	/** Optional policy used by the default native AuthorizeAttachment implementation. */
	TFunction<bool(APlayerController*, const FString&, bool, int64, int32)> NativePolicy;
	/** Optional mandatory guard on the exact SQL session serving this request.
	 * Checked before AuthorizeAttachment at admission and before each download part.
	 * Existing controller policies, including Blueprint overrides, can still veto. */
	TFunction<bool(const FESQLSession&, APlayerController*, const FString&, bool, int64, int32)> NativeSessionPolicy;
	FESQLAttachmentNativeFinished OnAttachmentFinishedNative;

	TFunction<FString(APlayerController*)> NativeGuestPolicy;
	FESQLGuestCheckpointNativeFinished OnGuestCheckpointFinishedNative;

	/** Server only. Return the authenticated player ID, or empty to deny. Checked again before each part. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Guest Checkpoints")
	FString IdentifyCheckpointGuest(APlayerController* Requester) const;

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Guest Checkpoints")
	bool ConfigureGuestCheckpoints(const FESQLGuestCheckpointOptions& Options, FString& Error);

	/** Returns zero if disabled or busy. Bind completion before calling. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Guest Checkpoints")
	int64 RequestGuestCheckpoint();

	/** Disable future requests and cancel a pending checkpoint. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Guest Checkpoints")
	void StopGuestCheckpoints();

	/** Synchronous loading-barrier lookup. During gameplay prefer Find Latest Guest Checkpoint Async. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Guest Checkpoints")
	FString LatestGuestCheckpoint() const;

	/** Validate local generations in the background. OnGuestCheckpointFinished reports bLookup and the verified path. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Guest Checkpoints")
	int64 FindLatestGuestCheckpointAsync();

	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Guest Checkpoints")
	FESQLGuestCheckpointFinished OnGuestCheckpointFinished;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Extended SQL|Attachments", meta=(ClampMin="1", ClampMax="8388608"))
	int32 MaxAttachmentBytes = 512 * 1024;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Extended SQL|Attachments", meta=(ClampMin="1", ClampMax="120"))
	float IdleTimeoutSeconds = 20.f;

	/** Server only. Denied by default. Check authenticated identity and current permissions. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Attachments")
	bool AuthorizeAttachment(APlayerController* Requester, const FString& Key, bool bUpload, int64 Revision, int32 ByteCount) const;

	/** Optional server-side format and content checks before writing a complete, authorized upload. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Attachments")
	bool ValidateAttachmentUpload(APlayerController* Requester, const FString& Key, const TArray<uint8>& Bytes) const;

	UFUNCTION(BlueprintPure, Category="Extended SQL|Attachments")
	static FString AttachmentSchema() { return FESQLAttachmentStore::Schema(); }

	/** Revision zero asks for the latest available version. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Attachments")
	int64 DownloadAttachment(const FString& Key, int64 Revision = 0);

	/** BaseRevision zero creates a new key. An update must name the current revision. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Attachments")
	int64 UploadAttachment(const FString& Key, int64 BaseRevision, const TArray<uint8>& Bytes);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Attachments")
	void ClearAttachmentCache();

	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Attachments")
	FESQLAttachmentProgress OnAttachmentProgress;

	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Attachments")
	FESQLAttachmentFinished OnAttachmentFinished;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	friend class FESQLAttachmentTest;
	friend class FESQLGuestCheckpointTest;

	UFUNCTION(Server, Reliable)
	void ServerStartAttachment(int64 Request, const FString& Key, int64 Revision, int32 UploadSize, FGuid CacheStamp);

	UFUNCTION(Client, Reliable)
	void ClientRequestUploadPart(int64 Request, int32 Offset);

	UFUNCTION(Server, Reliable)
	void ServerUploadPart(int64 Request, int32 Offset, const TArray<uint8>& Bytes);

	UFUNCTION(Server, Reliable)
	void ServerRequestDownloadPart(int64 Request, int32 Offset);

	UFUNCTION(Client, Reliable)
	void ClientDownloadPart(int64 Request, int64 Revision, FGuid Stamp, int32 Total, int32 Offset, const TArray<uint8>& Bytes);

	UFUNCTION(Client, Reliable)
	void ClientAttachmentResult(int64 Request, EESQLAttachmentStatus Status, int64 Revision);

	struct FTransfer
	{
		int64 Id = 0;
		FString Key;
		int64 Revision = 0;
		bool bUpload = false;
		bool bCheckpoint = false;
		bool bLookup = false;
		TSharedPtr<FESQLGuestWork> Work;
		int32 Total = 0;
		int32 Offset = 0;
		FGuid Stamp;
		TArray<uint8> Bytes;
		double Deadline = 0;
	};
	FTransfer Guest, Host;
	struct FCache
	{
		FString Key;
		FGuid Stamp;
		TArray<uint8> Bytes;
	};
	FCache Cache;
	bool bEnding = false;
	bool bNextPart = false;
	bool bHostPartPending = false;
	double StartWindow = 0;
	int32 StartsInWindow = 0;
	int64 NextRequest = 0;
	int64 LastHostRequest = 0;
	TWeakPtr<FESQLSession> NativeSession;
	bool bUseNativeSession = false;
	bool bSessionApproved = false;
	TWeakPtr<FESQLSession> ActiveSession;
	bool bWaitingOnSql = false;
	// The host's own work for a transfer can outlive it. Admit nothing new until the writer and the packer let go.
	int64 SqlTicket = 0;
	TWeakPtr<FESQLGuestWork> Packing;
	bool Withdraw();
	FESQLGuestCheckpointOptions Checkpoints;
	bool bCheckpointsEnabled = false;
	double NextCheckpoint = 0;
	double NextHostCheckpoint = 0;
	void BeginCheckpoint();
	void FinishCheckpoint(EESQLAttachmentStatus Status);
	void DeliverCheckpoint(FESQLGuestCheckpointResult Result);
	void PumpCheckpoints();
	int32 Limit() const;
	void Arm(FTransfer& Transfer);
	int64 Start(const FString& Key, int64 Revision, const TArray<uint8>& Bytes, bool bCheckpoint = false);
	bool Authorized();
	void BeginRead();
	void ReadFinished(FESQLResult Result);
	void SendDownloadPart();
	void CommitUpload();
	void Reply(EESQLAttachmentStatus Status);
	void Finish(EESQLAttachmentStatus Status, int64 Revision = 0, bool bCached = false);
};
