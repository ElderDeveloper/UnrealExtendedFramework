// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGLive.h"
#include "ESGLiveValues.generated.h"

UENUM(BlueprintType)
enum class EESGLiveSaving : uint8
{
	/** Write the changes of every frame together. */
	EveryFrame,
	/** Write after a number of changes or a time, whichever comes first. A crash may lose that much. */
	Checkpoint,
	/** Keep the values for this session only. */
	NotSaved
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FESGLiveReady);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESGLiveRefused, const FString&, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FESGLiveLeftOut, const FString&, Reason, const FString&, Where);

/** Whole numbers that change many times a second, such as ammunition or stamina, for Blueprint. The host reads and
 * changes them at once and the world is written in the chosen rhythm, also when it is saved or closed. */
UCLASS(BlueprintType)
class EXTENDEDSQLRULES_API UESGLiveValues final : public UObject
{
	GENERATED_BODY()
public:
	/** One family of facts, for example "ammo". Null when another writer has it open. Keep the result. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay|Live", meta=(WorldContext="WorldContextObject"))
	static UESGLiveValues* OpenLiveValues(UObject* WorldContextObject, const FString& Profile, const FString& Scope, const FString& Family,
		EESGLiveSaving Saving = EESGLiveSaving::Checkpoint, int32 MaxDelayMs = 1000, int32 MaxChanges = 50, const FString& Issuer = TEXT("live"));

	/** False before the values are ready, for a negative value, and after a refusal until they are read again. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay|Live")
	bool SetLiveValue(const FString& Owner, int32 Value);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay|Live")
	bool AddLiveValue(const FString& Owner, int32 Amount, int32& NewValue);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay|Live")
	int32 GetLiveValue(const FString& Owner, bool& Known);
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Live")
	bool AreLiveValuesReady() const { return Writer && Writer->IsReady(); }
	/** Write what is staged now. OnSaved follows. Use it before a reward that depends on these values. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay|Live")
	bool SaveLiveValues();
	/** After OnRefused: read the saved values again and keep the changes that are not written yet. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay|Live")
	bool ReloadLiveValues();
	/** After OnRefused: give up the changes of one owner that are not saved, for example when it does not exist any more. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay|Live")
	bool DiscardLiveValue(const FString& Owner);

	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGLiveReady OnReady;
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGLiveReady OnSaved;
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGLiveRefused OnRefused;
	/** Something was not part of a save. live_refused: nobody accepts the change of the owner in Where, so it was given up.
	 * live_left_behind: the save went without these values, for the reason in Where. They follow with the next write,
	 * so save again after On Saved. */
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGLiveLeftOut OnLeftOut;

	void BeginDestroy() override;
private:
	const FESGLiveHandle* Handle(const FString& Owner);
	void Pump();
	void Settled(const FESGResult& Result);
	void Release();
	TSharedPtr<FESGLive> Writer;
	TWeakPtr<FESQLSession> Session;
	TMap<FString, FESGLiveHandle> Handles;
	FDelegateHandle Pulse;
	int64 SaveThrough = 0;
	bool bReady = false, bSaving = false, bRefused = false;
};
