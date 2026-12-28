// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "UObject/Object.h"
#include "ESGActionCheckpoint.generated.h"

struct FESGResult;
class FESGDynamicCheckpoint;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FESGCheckpointSaved, bool, Saved, int64, Units, const FString&, Reason);

/** A resource that changes too often for one transaction per change, such as the rounds in a magazine. The host
 * keeps the exact number in memory and saves it now and then. After a crash at most the last window is lost.
 * A price that earns something durable belongs into the plan that pays it, never here. */
UCLASS(BlueprintType)
class EXTENDEDSQLDYNAMICACTIONS_API UESGActionCheckpoint final : public UObject
{
	GENERATED_BODY()
public:
	/** Take over the saved number, or begin with StartUnits. On Checkpoint Ready follows once. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay", meta=(WorldContext="WorldContextObject"))
	static UESGActionCheckpoint* OpenActionCheckpoint(UObject* WorldContextObject, const FString& Profile, const FString& Scope, const FString& Issuer,
		const FString& Resource, const FString& Source, int64 StartUnits, int64 WindowMs = 2000);

	/** False when the resource is not ready, is too small or has to be saved first. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay") bool SpendCheckpointUnits(int64 Amount);
	/** Set the number itself, for example after a reload. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay") bool SetCheckpointUnits(int64 Units);
	/** Save now. With NextSource the resource changes hands in the same write, for example from the gun to the holster. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay") bool SaveCheckpoint(const FString& NextSource = TEXT(""));
	/** Call it often, such as once per second. It saves when the window is over and repeats a save without an answer. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay") bool SaveCheckpointIfDue();

	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay") int64 GetCheckpointUnits() const;
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay") bool IsCheckpointReady() const { return Writer.IsValid(); }
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay") bool IsCheckpointDirty() const;

	/** The number is loaded, or Reason says why not. */
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGCheckpointSaved OnCheckpointReady;
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGCheckpointSaved OnCheckpointSaved;

private:
	TWeakObjectPtr<UObject> Context;
	FString Profile, Scope, Issuer, Resource, Source;
	int64 StartUnits = 0, WindowMs = 0;
	TSharedPtr<FESGDynamicCheckpoint> Writer;
	void Open(bool bRead);
	void Saved(const FESGResult& Result);
	int64 Now() const;
};
