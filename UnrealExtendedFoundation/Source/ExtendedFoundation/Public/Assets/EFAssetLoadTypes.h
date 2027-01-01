// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Result/EFResult.h"
#include "NativeGameplayTags.h"
#include "UObject/SoftObjectPath.h"
#include "EFAssetLoadTypes.generated.h"

namespace EFAssetMessages
{
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Completed);
}

/** Detached outcome for observers. Never transfers a lease, path list, object or error text. */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFAssetCompletedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Assets") FGuid Session;
	UPROPERTY(BlueprintReadOnly, Category="Assets") int64 RequestId = 0;
	UPROPERTY(BlueprintReadOnly, Category="Assets") FName Group;
	UPROPERTY(BlueprintReadOnly, Category="Assets") bool bSuccess = false;
	UPROPERTY(BlueprintReadOnly, Category="Assets") FString Code;
	UPROPERTY(BlueprintReadOnly, Category="Assets") int32 OptionalFailures = 0;
};

UENUM(BlueprintType)
enum class EEFAssetLoadScope : uint8
{
	World,
	/** Survives travel only while the original owner is alive. */
	GameInstance
};

/** Local capability. A copied ID still denotes the same request. Never persist or replicate it. */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFAssetRequestId
{
	GENERATED_BODY()

	UPROPERTY(Transient, NotReplicated) FGuid Session;
	UPROPERTY(Transient, NotReplicated) int64 Id = 0;

	bool IsValid() const { return Id > 0 && Session.IsValid(); }
	bool operator==(const FEFAssetRequestId& Other) const { return Session == Other.Session && Id == Other.Id; }
	bool operator!=(const FEFAssetRequestId& Other) const { return !(*this == Other); }
};

/** One successful group owns one lease. Copies are aliases, not independent references. */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFAssetLease
{
	GENERATED_BODY()

	UPROPERTY(Transient, NotReplicated) FGuid Session;
	UPROPERTY(Transient, NotReplicated) int64 Id = 0;

	bool IsValid() const { return Id > 0 && Session.IsValid(); }
};

USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFAssetItem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets")
	FSoftObjectPath Path;

	/** Optional object type, or base class for a generated class path ending in _C. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets")
	TSubclassOf<UObject> ExpectedClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets")
	bool bClassReference = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets")
	bool bRequired = true;

	/** Caller estimate for this path. Negative means unknown. No disk size or GPU inference. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets", meta = (ClampMin = "-1"))
	int64 EstimatedBytes = -1;
};

UENUM(BlueprintType)
enum class EEFAssetLoadLane : uint8
{
	Background,
	Normal,
	Critical
};

/** Per-game experiment. Zero capacity and zero budget use native scheduling only. */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFAssetLoadLimits
{
	GENERATED_BODY()

	/** Submitted groups with outstanding I/O. Zero disables the concurrency cap. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") int32 MaxConcurrent = 0;
	/** Maximum waiting groups when scheduling is enabled. Overflow resolves without starting I/O. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") int32 MaxQueued = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") int32 ReservedCritical = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") int32 ReservedNormal = 0;
	/** Positive promotion interval required when enabling either limit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") float AgeSeconds = 0.f;
	/** Soft limit for known bytes currently retained. Does not evict active leases. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") int64 BudgetBytes = 0;

	bool Enabled() const { return MaxConcurrent > 0 || BudgetBytes > 0; }
};

USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFAssetRequestOptions
{
	GENERATED_BODY()

	/** A descriptive label. Never used to identify, cancel or release work. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets")
	FName Group = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets")
	int32 Priority = 0;

	/** Used only with ConfigureLoadLimits. Priority is still forwarded to the streamable manager. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets")
	EEFAssetLoadLane Lane = EEFAssetLoadLane::Normal;

	/** Real time from acceptance to delivery. Zero disables the deadline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets", meta = (ClampMin = "0"))
	float TimeoutSeconds = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets")
	EEFAssetLoadScope Scope = EEFAssetLoadScope::World;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets")
	int64 TransitionId = 0;
};

USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFAssetItemResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Assets")
	FSoftObjectPath Path;

	UPROPERTY(BlueprintReadOnly, Category = "Assets")
	FEFResult Result;

	/** An absent optional path is allowed and is not an optional failure. */
	UPROPERTY(BlueprintReadOnly, Category = "Assets")
	bool bUnset = false;

	/** Weak by design. Only the lease or another explicit reference keeps the asset alive. */
	UPROPERTY(Transient)
	TWeakObjectPtr<UObject> Object;
};

USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFAssetBatchResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Assets")
	FEFResult Result;

	UPROPERTY(BlueprintReadOnly, Category = "Assets")
	FEFAssetRequestId RequestId;

	UPROPERTY(BlueprintReadOnly, Category = "Assets")
	FEFAssetLease Lease;

	UPROPERTY(BlueprintReadOnly, Category = "Assets")
	int32 OptionalFailures = 0;

	/** Same order and cardinality as the request. Repeated paths may have different type checks. */
	UPROPERTY(BlueprintReadOnly, Category = "Assets")
	TArray<FEFAssetItemResult> Items;
};

USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFAssetSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Assets") int32 PendingRequests = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Assets") int32 ActiveLeases = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Assets") int32 HeldPaths = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Assets") int32 Timeouts = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Assets") double OldestWaitSeconds = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Assets") int32 QueuedRequests = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Assets") double OldestLeaseSeconds = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Assets") int64 KnownBytes = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Assets") int32 UnknownSizePaths = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Assets") bool bOverBudget = false;
};
