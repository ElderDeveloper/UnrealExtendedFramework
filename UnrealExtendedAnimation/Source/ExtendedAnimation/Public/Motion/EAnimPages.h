// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Motion/EAnimMotion.h"
#include "EAnimPages.generated.h"

class UWorld;

/** Client payload in its own package, one interleaved rotation/translation[/scale] tuple per joint. */
UCLASS()
class EXTENDEDANIMATION_API UEAnimMotionPage : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere, Category="Page") FString DerivedKey;
	UPROPERTY(VisibleAnywhere, Category="Page") int32 PageIndex = INDEX_NONE;
	UPROPERTY() uint32 PayloadCRC = 0;
	UPROPERTY() FEAnimPlane Pixels;
	bool Validate(FString& Error) const;
	virtual bool NeedsLoadForServer() const override { return false; }
};

USTRUCT()
struct EXTENDEDANIMATION_API FEAnimPageRef
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category="Page") TSoftObjectPtr<UEAnimMotionPage> Asset;
	UPROPERTY(VisibleAnywhere, Category="Page") int32 Bytes = 0;
	UPROPERTY() uint32 CRC = 0;
};

USTRUCT()
struct EXTENDEDANIMATION_API FEAnimPageTable
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category="Page") FString DerivedKey;
	UPROPERTY(VisibleAnywhere, Category="Page") TArray<FEAnimPageRef> Pages;
};

/** The normal cook traverses these soft references. The simulation bank never links back to visual packages. */
UCLASS()
class EXTENDEDANIMATION_API UEAnimPageSet : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere, Category="Pages") TObjectPtr<UEAnimMotionBank> Bank;
	UPROPERTY(VisibleAnywhere, Category="Pages") TMap<FName, FEAnimPageTable> Tables;
	virtual bool NeedsLoadForServer() const override { return false; }

	/** Factory creates a fresh asset per page. The cook owner controls package names and saving. */
	bool Build(UEAnimMotionBank* Source, TFunctionRef<UEAnimMotionPage*(FName, int32)> Factory, FString& Error);
	bool Validate(FString& Error) const;
};

enum class EEAnimPageState : uint8 { Requested, Loaded, Uploading, Resident, Retiring, Failed };

struct FEAnimPageRead
{
	FName Take;
	double Seconds = 0;
};

struct FEAnimPageUpload
{
	uint64 Ticket = 0;
	FName Take;
	int32 Page = INDEX_NONE;
	TSharedPtr<const FEAnimPlane, ESPMode::ThreadSafe> Data;
};

/** Game-thread admission and lifetime tracking. Upload/read completion must be called only after GPU completion. */
class EXTENDEDANIMATION_API FEAnimPagePool : public TSharedFromThis<FEAnimPagePool>
{
public:
	FEAnimPagePool(UEAnimPageSet* Source, uint64 WorldGeneration, int64 BudgetBytes, UWorld* OwnerWorld = nullptr);

	/** Include every active blend, mandatory equivalent and transition in one atomic reservation. 0 rejects the batch. */
	uint64 Reserve(TConstArrayView<FEAnimPageRead> Reads, FString& Error);
	void CollectUploads(TArray<FEAnimPageUpload>& Out);
	bool FinishUpload(uint64 Ticket, bool bSuccess);
	/** Maps an entire lease together. No page is published while another required key is unavailable. */
	bool Resolve(uint64 Lease, TArray<uint64>& Tickets) const;
	uint64 ResolveKey(uint64 Lease, FName Take, int32 Page) const;
	bool IsLive(uint64 Ticket) const { return Pages.Contains(Ticket); }
	void Release(uint64 Lease);
	/** Reject new work and pending completions. Existing readers retain their slots until Release. */
	void Invalidate();
	int64 BytesInUse() const { return Used; }
	/** Page records and outstanding tickets, separate from the reserved payload copies. */
	SIZE_T MetadataBytes() const;
	int32 Count(EEAnimPageState State) const;

private:
	struct FPage
	{
		uint64 Ticket = 0;
		FName Take;
		FString DerivedKey;
		int32 Index = INDEX_NONE;
		int32 Readers = 0;
		int64 Bytes = 0;
		FEAnimPageRef Ref;
		EEAnimPageState State = EEAnimPageState::Requested;
		TFunction<void()> CancelLoad;
		TSharedPtr<FEAnimPlane, ESPMode::ThreadSafe> Staging;
		bool bInFlight = false;
	};

	TStrongObjectPtr<UEAnimPageSet> Source;
	TWeakObjectPtr<UWorld> LoadWorld;
	uint64 World = 0;
	int64 Budget = 0;
	int64 Used = 0;
	uint64 Serial = 0;
	TMap<uint64, FPage> Pages;
	TMap<uint64, TArray<uint64>> Leases;

	bool Current(const FPage& P) const;
	void Loaded(uint64 Ticket, uint64 RequestedWorld);
	void Retire(uint64 Ticket);
};
