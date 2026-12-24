// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Async/EFPendingCalls.h"
#include "Containers/Ticker.h"
#include "ESQLRead.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "ESQLAssets.generated.h"

struct FStreamableHandle;

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLAssetOptions
{
	GENERATED_BODY()

	/** A named scope retains successful loads across requests until ReleaseScope. None retains nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FName Scope;

	/** Resolve a class path and check inheritance instead of checking an object's type. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	bool bClassReference = false;

	/** Optional required object type or base class. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL", meta=(AllowAbstract="true"))
	TSubclassOf<UObject> ExpectedClass;

	/** Forwarded to Unreal's streamable manager for uncached paths. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	int32 Priority = 0;

	/** Protect successful results from idle and capacity eviction until explicitly unpinned. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	bool bPin = false;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLAssetCacheStats
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int32 Entries = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int32 Pinned = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 Hits = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 Misses = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 Evictions = 0;
};

/** One entry per input row. SQL NULL succeeds with an empty path and no asset. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLLoadedAsset
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FSoftObjectPath Path;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TObjectPtr<UObject> Object = nullptr;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TSubclassOf<UObject> AssetClass;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FEFResult Result;
};

/** Explicit, game-thread requests. No open database is required after a query has returned. */
UCLASS(BlueprintType)
class EXTENDEDSQL_API UESQLAssetSubsystem final : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	using FCallback = TFunction<void(const TArray<FESQLLoadedAsset>&, const FEFResult&)>;

	/** Returns a cancellable ticket, or zero if already answered. Retain unscoped results yourself. */
	int64 Request(const FESQLValue& Value, const FESQLAssetOptions& Options, FCallback Callback);
	int64 Preload(TConstArrayView<FESQLValue> Values, const FESQLAssetOptions& Options, FCallback Callback);
	/** Use the stable pin ID on named queries, or the column name on direct reads and resident records. */
	int64 PreloadColumn(const FESQLResult& Query, const FString& FieldId, const FESQLAssetOptions& Options, FCallback Callback);
	int64 PreloadColumn(TConstArrayView<FESQLRecord> Rows, const FString& FieldId, const FESQLAssetOptions& Options, FCallback Callback);
	bool Cancel(int64 Ticket);

	/** Drop this scope's references and cancel its outstanding requests. Other scopes retain their assets. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Assets", meta=(DisplayName="Release SQL Asset Scope"))
	void ReleaseScope(FName Scope);

	/** Look up a retained object or class without starting a load. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Assets", meta=(DisplayName="Find Cached SQL Asset"))
	UObject* FindCached(FName Scope, const FSoftObjectPath& Path) const;

	/** Zero disables a limit. Protected entries can exceed capacity. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Assets", meta=(DisplayName="Configure SQL Asset Scope"))
	bool ConfigureScope(FName Scope, int32 Capacity, double IdleSeconds);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Assets", meta=(DisplayName="Set SQL Asset Pinned"))
	bool SetPinned(FName Scope, const FSoftObjectPath& Path, bool bPinned);

	/** Drop even a pinned reference. A pending request can populate it again. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Assets", meta=(DisplayName="Evict SQL Asset"))
	bool Evict(FName Scope, const FSoftObjectPath& Path);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Assets", meta=(DisplayName="Get SQL Asset Cache Stats"))
	FESQLAssetCacheStats GetCacheStats(FName Scope) const;

	virtual void Deinitialize() override;

private:
	struct FRequest
	{
		FName Scope;
		bool bClassReference = false;
		TStrongObjectPtr<UClass> Required;
		bool bPin = false;
		TMap<FSoftObjectPath, TStrongObjectPtr<UObject>> Retained;
		TArray<FESQLLoadedAsset> Fields;
		TSharedPtr<FStreamableHandle> Handle;
	};

	int64 Start(int32 Count, TFunctionRef<const FESQLValue*(int32)> ValueAt,
		const FESQLAssetOptions& Options, FCallback Callback);
	void Complete(int64 Ticket, bool bCancelled);

	TEFPendingCalls<const TArray<FESQLLoadedAsset>&, const FEFResult&> Callbacks;
	TMap<int64, FRequest> Pending;
	struct FEntry
	{
		TStrongObjectPtr<UObject> Asset;
		double Touched = 0;
		uint64 Order = 0;
		bool bPinned = false;
	};
	struct FScope
	{
		int32 Capacity = 0;
		double IdleSeconds = 0;
		uint64 Counter = 0;
		FESQLAssetCacheStats Stats;
		TMap<FSoftObjectPath, FEntry> Entries;
		void Touch(FEntry& Entry);
		void Trim();
	};
	mutable TMap<FName, FScope> Scopes;
	FTSTicker::FDelegateHandle IdleTicker;
	bool Expire(float);
	bool bClosing = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FESQLAssetsPin, const TArray<FESQLLoadedAsset>&, Assets, const FEFResult&, Result);

UCLASS()
class EXTENDEDSQL_API UESQLLoadAssets final : public UEFAsyncActionBase
{
	GENERATED_BODY()

public:
	/** Resolve one SQL text value. Assets[0] contains the field result. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Assets", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Load SQL Asset", AutoCreateRefTerm="Options"))
	static UESQLLoadAssets* LoadAsset(UObject* WorldContextObject, const FESQLValue& Value, const FESQLAssetOptions& Options);

	/** One output per row, in query order. Inspect individual results on partial failure. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Assets", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Preload SQL Asset Column", AutoCreateRefTerm="Options"))
	static UESQLLoadAssets* LoadColumn(UObject* WorldContextObject, const TArray<FESQLRecord>& Rows,
		const FString& FieldId, const FESQLAssetOptions& Options);

	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Assets")
	FESQLAssetsPin OnSuccess;

	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Assets")
	FESQLAssetsPin OnFailure;

protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;
	virtual FName GetResultSource() const override { return TEXT("ExtendedSQL"); }

private:
	UPROPERTY()
	FESQLAssetOptions LoadOptions;
	TOptional<FESQLValue> Single;
	TArray<FESQLRecord> Records;
	FString Id;
	TWeakObjectPtr<UESQLAssetSubsystem> Resolver;
	int64 Ticket = 0;
};
