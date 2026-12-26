// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGBlueprint.h"
#include "ESGItemPlans.generated.h"

UENUM(BlueprintType)
enum class EESGItemGesture : uint8
{
	Quick, Drag, Equip, Split, Free, Swap, Pickup, Drop
};

UENUM(BlueprintType)
enum class EESGItemSort : uint8
{
	Stack, Title, Quality, Value
};

USTRUCT(BlueprintType)
struct EXTENDEDSQLITEMS_API FESGItemSlot
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") TArray<FString> Accepts;
};

/** Zero count selects the entire stack. Use a slot name or a zero-based
 * slot number. Leave Slot at -1 for automatic or named placement. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLITEMS_API FESGItemMove
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") FString Stack;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") FString From;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") FString To;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") int64 Revision = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") int64 Birth = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") int64 Custody = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") int64 Spawn = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") int32 Count = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") int32 Slot = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") FString SlotName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") bool Turn = false;
};

/** At least one selector is required. A positive revision pins an observed stack. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLITEMS_API FESGItemNeed
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") FString Item;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") FString Stack;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") FString Tag;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") TArray<FString> Alternatives;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") int32 Count = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") int64 Revision = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") bool MatchQuality = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Items") double Quality = 0;
};

/** One contribution to a receiving stack. Count moved from Source.
 * Total and Cells describe the final placement, including merges. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLITEMS_API FESGItemTransfer
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Items") FString Source;
	UPROPERTY(BlueprintReadOnly, Category="Items") FString Stack;
	UPROPERTY(BlueprintReadOnly, Category="Items") FString Container;
	UPROPERTY(BlueprintReadOnly, Category="Items") FString Item;
	UPROPERTY(BlueprintReadOnly, Category="Items") int64 Count = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") int64 Total = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") int64 Revision = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") int32 Slot = -1;
	UPROPERTY(BlueprintReadOnly, Category="Items") bool Turn = false;
	UPROPERTY(BlueprintReadOnly, Category="Items") TArray<int32> Cells;
};

/** Fields absent from this kind of answer retain their defaults. Revision
 * on an inspection is the stack revision, distinct from the scope receipt. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLITEMS_API FESGItemAnswer
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Items") FString Stack;
	UPROPERTY(BlueprintReadOnly, Category="Items") FString Container;
	UPROPERTY(BlueprintReadOnly, Category="Items") FString Item;
	UPROPERTY(BlueprintReadOnly, Category="Items") int64 Revision = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") int64 Birth = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") int64 Custody = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") int64 Spawn = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") int64 Expires = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") int64 ViewRevision = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") int64 Generation = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") int64 Count = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") int64 Reserved = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") int64 Available = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") double Weight = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") double Quality = 0;
	UPROPERTY(BlueprintReadOnly, Category="Items") bool Value = false;
	UPROPERTY(BlueprintReadOnly, Category="Items") bool Locked = false;
	UPROPERTY(BlueprintReadOnly, Category="Items") TArray<FESGItemTransfer> Transfers;
	UPROPERTY(BlueprintReadOnly, Category="Items") TMap<FString,double> WeightChanges;
};

/** Build one authority plan for Run Gameplay Plan or a host-side offer policy.
 * Empty output indicates invalid input. These pure nodes never execute SQL,
 * authorize a guest or modify an inventory. Never submit client-authored plans. */
UCLASS()
class EXTENDEDSQLITEMS_API UESGItemPlans final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString GiveItems(const FString& Item, const FString& Destination, int32 Count, const FString& Stack, const FString& SlotName);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString MoveStacks(const TArray<FESGItemMove>& Moves);

	/** Check structure only. FailingLine is zero-based, -1 for the whole batch or success. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static bool CheckItemMoves(const TArray<FESGItemMove>& Moves, int32& FailingLine, FString& Reason);

	/** Request a preview on the host. Use Planned Transfer on its successful answer. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString PreviewTransfer(EESGItemGesture Gesture, const FESGItemMove& Move, const FString& OtherStack, int64 OtherRevision = 0);

	/** Extract the exact revision-fenced move. The writer rechecks it at submission. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString PlannedTransfer(const FESGReceipt& Preview);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString TakeItems(const TArray<FString>& Roots, const TArray<FESGItemNeed>& Price);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString QuoteItems(const TArray<FString>& Roots, const TArray<FESGItemNeed>& Price);

	/** Fence Take Items or Reserve Stacks to the exact selection returned by Quote Items. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString ApplyItemQuote(const FString& Payment, const FESGReceipt& Quote);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString ChangeStack(const FString& Stack, int64 Revision, double Quality);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString LockStack(const FString& Stack, int64 Revision, bool Locked);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString TidyContainer(const FString& Container, EESGItemSort Sort);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString PreviewTidy(const FString& Container, EESGItemSort Sort);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString ReserveStacks(const FString& Hold, const TArray<FString>& Roots, const TArray<FESGItemNeed>& Price, int64 Until = 0);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString ReleaseStacks(const FString& Hold, int64 Generation);

	/** An empty stack with revision zero clears the pin. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString PinStack(const FString& Owner, const FString& Pin, const FString& Stack, int64 Revision, bool Equipment = false);

	/** Use zero Slots for the default capacity or supply only Named Slots. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans", meta=(AutoCreateRefTerm="NamedSlots"))
	static FString AddContainer(const FString& Container, const FString& Owner, const FString& Role, int32 Slots, int32 Columns, const TArray<FESGItemSlot>& NamedSlots);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString ResizeContainer(const FString& Container, int32 Slots, int32 Columns = 0);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString RemoveContainer(const FString& Container);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString ExpireStack(const FString& Stack, int64 Birth, int64 Custody, int64 Expires, int64 Spawn = 0);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString UseStack(const FString& Container, const FString& Stack, int64 Revision, int32 Count = 1);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString InspectStack(const FString& Stack);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString CountItems(const FString& Container, const FString& Item);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString ItemRoom(const FString& Container, const FString& Item);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString ItemTagged(const FString& Container, const FString& Tag);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString ItemWeight(const FString& Container);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString ItemGives(const FString& Owner, const FString& Stack, const FString& Grant);

	/** Read common fields from a successful host answer. Guest receipts have no private output. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Items")
	static bool ReadItemReply(const FESGReceipt& Receipt, FESGItemAnswer& Answer);

	/** Recheck reach first. Supply only the server's current shared root leases.
	 * Reject, rather than replace, a generation from a stale preview. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Items|Plans", meta=(AutoCreateRefTerm="Generations"))
	static FString WithItemAccess(const FString& Body, bool Verified, const TMap<FString,int64>& Generations);

	/** Advanced fields such as a verified shared lease must come from server policy. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString ItemOperation(const FString& Operation, const FString& Arguments);

	/** Combine trusted single steps into one checked transaction. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Items|Plans")
	static FString ItemBatch(const TArray<FString>& Steps);
};
