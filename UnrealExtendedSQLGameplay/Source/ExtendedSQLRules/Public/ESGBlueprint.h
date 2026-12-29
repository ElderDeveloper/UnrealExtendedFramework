// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESGBlueprint.generated.h"

/** Classify only the disclosed reason. A redacted denial never reveals its private category. */
UENUM(BlueprintType)
enum class EESGDenial : uint8
{
	None, Permission, Expired, Stale, Conflict, Capacity, Unavailable, Uncertain, Rejected
};

USTRUCT(BlueprintType)
struct EXTENDEDSQLRULES_API FESGReceipt
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool Accepted = false;
	/** Sampled managed-world microseconds when the authority answers, including on replay. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") int64 WorldTimeUs = 0;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool Replay = false;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool Terminal = false;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") int64 Revision = 0;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") int32 FailedStep = 0;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool HasFailedStep = false;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Reason;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Output;
	/** On the host, the place of a misspelled name or the damaged record. Always empty for a guest. */
	UPROPERTY(BlueprintReadOnly, NotReplicated, Category="Gameplay") FString Where;
};

UCLASS()
class EXTENDEDSQLRULES_API UESGBlueprint : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay")
	static EESGDenial ClassifyGameplayReceipt(const FESGReceipt& Receipt);

	/** Check optional availability without starting a module. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay")
	static bool IsGameplayFeatureLoaded(const FString& Feature);

	/** Check a generated project rule registry against this session's named contracts once during startup. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay", meta=(WorldContext="WorldContextObject"))
	static bool InstallGameplaySQLRules(UObject* WorldContextObject, const FString& Profile, const FString& Registry, FString& Error);

	/** Open an authored, managed world only when its staged providers match this build. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay", meta=(WorldContext="WorldContextObject"))
	static bool OpenGameplayWorld(UObject* WorldContextObject, const FString& Profile, const FString& Slot, FString& Error,
		bool CreateIfMissing = true);

	/** Copy a closed save to a fresh slot and apply the managed gameplay release history. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay", meta=(WorldContext="WorldContextObject"))
	static bool UpgradeGameplayWorld(UObject* WorldContextObject, const FString& Profile, const FString& SourceSlot,
		const FString& CandidateSlot, FString& Error);

	/** Start a private, disposable authority. Production profiles use the same schema in their world bundle.
	 * Content is a database of the Gameplay editor, absolute or in the folder of the project. Its definitions are there as
	 * soon as Watch Gameplay Scope has opened a scope. So a designer can save and play without staging anything. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay", meta=(WorldContext="WorldContextObject"))
	static bool OpenGameplaySandbox(UObject* WorldContextObject, const FString& Profile, const FString& Content = TEXT(""));
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESGReplyPin, const FESGReceipt&, Receipt);

UCLASS()
class EXTENDEDSQLRULES_API UESGTransaction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()
public:
	/** Trusted host plans only. Never pass raw client JSON here. A preview uses the same transaction and discards it. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay",
		meta=(WorldContext="WorldContextObject", BlueprintInternalUseOnly="true"))
	static UESGTransaction* RunGameplayPlan(UObject* WorldContextObject, const FString& Profile, const FString& Scope,
		const FString& Issuer, const FString& RequestId, const FString& Plan, int64 WorldMilliseconds, int64 ExpectedRevision = -1, bool Preview = false);
	/** Try a plan and change nothing. Output is a JSON object with every step that ran, the answers of its conditions, the
	 * records that would change, the events and the cost, also after a refusal. For tools and tests on the host. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay",
		meta=(WorldContext="WorldContextObject", BlueprintInternalUseOnly="true"))
	static UESGTransaction* ExplainGameplayPlan(UObject* WorldContextObject, const FString& Profile, const FString& Scope,
		const FString& Issuer, const FString& Plan, int64 WorldMilliseconds);
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGReplyPin Completed;
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGReplyPin Refused;
	void Activate() override;
private:
	TWeakObjectPtr<UObject> Context;
	FString ProfileId, StateScope, ActorId, Key, Input;
	int64 Time = 0, Revision = -1;
	bool bPreview = false, bExplain = false;
	void Deliver(const FESGReceipt& Receipt);
};
