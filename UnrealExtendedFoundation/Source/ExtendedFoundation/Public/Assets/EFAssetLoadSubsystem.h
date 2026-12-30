// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Assets/EFAssetLoadTypes.h"
#include "Assets/EFAssetDiagnostics.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "EFAssetLoadSubsystem.generated.h"

struct FEFAssetWork;
struct FEFAssetRetention;

/** Game-thread service for owned work. The legacy EFAssets helpers remain usable without a game instance. */
UCLASS()
class EXTENDEDFOUNDATION_API UEFAssetLoadSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	using FCompletion = TFunction<void(const FEFAssetBatchResult&)>;

	/**
	 * Accepted requests complete on a later game-thread turn, even for empty groups or cache hits.
	 * Invalid owner, instance or options return an invalid ID without callbacks. Do not capture the
	 * owner strongly. OnAbandoned is for silent native cleanup when delivery is no longer safe.
	 */
	FEFAssetRequestId RequestAssets(UObject* Owner, const TArray<FEFAssetItem>& Items,
		const FEFAssetRequestOptions& Options, FCompletion OnComplete, TFunction<void()> OnAbandoned = nullptr);

	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Assets")
	bool CancelRequest(FEFAssetRequestId Request);

	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Assets", meta = (DisplayName = "Release Asset Lease"))
	bool ReleaseLease(FEFAssetLease Lease);

	UFUNCTION(BlueprintPure, Category = "Extended Framework|Assets")
	FEFAssetSnapshot GetAssetSnapshot() const;

	/** Change limits only while there are no pending requests. Existing leases remain valid. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Assets")
	bool ConfigureLoadLimits(const FEFAssetLoadLimits& NewLimits);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

#if WITH_DEV_AUTOMATION_TESTS
	void PumpForTests() { TickAssets(0.f); }
#endif

private:
	void OnWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);
	double Now() const;
	void StartTicker();
	void StartIO(int64 Id, TSharedPtr<FEFAssetWork> Work);
	void DrainQueue();
	void CheckBudget();
	FEFAssetLoadLimits Limits;
	bool bDraining = false;
	bool bOverBudget = false;
	bool TickAssets(float DeltaSeconds);
	void Signal(int64 Id, bool bCancelled);
	void Finish(int64 Id, bool bAbandon);
	void DropLease(int64 Id, const TCHAR* Reason);
	FGuid Session;
	int64 NextId = 0;
	int32 TimeoutCount = 0;
#if !UE_BUILD_SHIPPING
	friend TArray<FEFAssetLoadEvent> EFAssets::GetLiveAssets();
	int32 StatusHandle = 0;
#endif
	bool bClosing = true;
	bool bPumping = false;
	FTSTicker::FDelegateHandle Ticker;
	FDelegateHandle WorldCleanup;
	TMap<int64, TSharedPtr<FEFAssetWork>> Pending;
	TMap<int64, TSharedPtr<FEFAssetRetention>> Leases;
#if WITH_DEV_AUTOMATION_TESTS
	friend struct FEFAssetLoadTestAccess;
	TFunction<double()> TestClock;
	TFunction<bool(const TArray<FSoftObjectPath>&, TFunction<void(bool)>)> TestStart;
#endif
};
