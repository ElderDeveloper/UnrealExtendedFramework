// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESQLWatch.h"
#include "ESGWatch.generated.h"

class FJsonObject;
namespace ESG::Storage { struct FScope; }

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FESGRulePin, bool, Known, bool, Pass, int64, Revision, const FEFResult&, Result);

/** One read in flight per scope watch. A commit overtaking the read forces another
 * snapshot before any consumer sees the old response. */
UCLASS(Abstract)
class EXTENDEDSQLRULES_API UESGScopeWatch : public UESQLWatchAction
{
	GENERATED_BODY()

protected:
	void StartScopeWatch();
	/** Return true to supply a shared subscription after the host session and close handler are bound. */
	virtual bool StartSharedWatch() { return false; }
	virtual void ScopeChanged() {}
	/** False when an answer for a revision that has passed would be wrong to show, as for an offer. */
	virtual bool AcceptsLate() const { return true; }
	void InvalidateSnapshot();
	void Refresh();
	void CancelWork() override;
	virtual FESQLStatement Snapshot() const PURE_VIRTUAL(UESGScopeWatch::Snapshot, return {};);
	virtual void Publish(const FESQLResult& Data) PURE_VIRTUAL(UESGScopeWatch::Publish, );
	/** Optional work on the detached rows of each read, on the SQL worker and before Publish. */
	virtual TFunction<void(const FESQLResult&)> Projector() { return {}; }
	FString ProfileId, ScopeId;
	TWeakPtr<FESQLSession> OwnerSession;
	bool bOnce = false;

private:
	void Receive(FESQLResult Data);
	void Closed();
	FDelegateHandle ClosedHandle, RetryHandle;
	bool bInvalidated = false;
	int32 Overtaken = 0;
	int64 WatchId = 0, Ticket = 0, RequiredRevision = 0;
};

/** A host-side question over the last committed scope. Cancel using the Async Task pin. */
UCLASS()
class EXTENDEDSQLRULES_API UESGWatch final : public UESGScopeWatch
{
	GENERATED_BODY()

public:
	/** Read once, then re-evaluate after commits to this scope. Track rule_scope in the profile. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay",
		meta=(WorldContext="WorldContextObject", BlueprintInternalUseOnly="true", DisplayName="Watch Gameplay Rule"))
	static UESGWatch* WatchRule(UObject* WorldContextObject, const FString& Profile, const FString& Scope,
		const FString& Issuer, const FString& Condition);

	/** Host-only offer. Withdraw a passing answer when a newer scope commit publishes,
	 * before waiting for its replacement. OnAnswer receives Known=false for withdrawal. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay",
		meta=(WorldContext="WorldContextObject", BlueprintInternalUseOnly="true", DisplayName="Watch Gameplay Offer"))
	static UESGWatch* WatchOffer(UObject* WorldContextObject, const FString& Profile, const FString& Scope,
		const FString& Issuer, const FString& Condition);

	/** Host observation for one viewer. Only exact approved question objects can contribute.
	 * The output revision counts changes to this answer alone. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay",
		meta=(WorldContext="WorldContextObject", BlueprintInternalUseOnly="true", DisplayName="Watch Gameplay Rule For Viewer"))
	static UESGWatch* WatchForViewer(UObject* WorldContextObject, const FString& Profile, const FString& Scope,
		const FString& Issuer, const FString& Condition, const TArray<FString>& ApprovedQuestions);

	/** Replace the entire observation policy. Malformed lists revoke all questions. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay")
	bool SetGameplayVisibility(const TArray<FString>& ApprovedQuestions);

	/** Evaluate a question once. No receipt, payment, notification or world clock advancement. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay",
		meta=(WorldContext="WorldContextObject", BlueprintInternalUseOnly="true", DisplayName="Ask Gameplay Rule"))
	static UESGWatch* AskRule(UObject* WorldContextObject, const FString& Profile, const FString& Scope,
		const FString& Issuer, const FString& Condition);

	/** Coalesces multiple changes. Call after movement or provider changes while the simulation clock is paused. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay")
	void RefreshGameplayRule();

	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGRulePin OnAnswer;
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGRulePin OnFailure;

	DECLARE_MULTICAST_DELEGATE_ThreeParams(FNativeAnswer, bool, bool, int64);
	FNativeAnswer OnNativeAnswer;

protected:
	void ExecuteAction() override;
	void CancelWork() override;
	void BroadcastFailure(const FEFResult& Result) override;

private:
	void PollClock();
	void ScopeChanged() override;
	bool AcceptsLate() const override { return !bOffer; }
	bool bOffer = false;
	FESQLStatement Snapshot() const override;
	TFunction<void(const FESQLResult&)> Projector() override;
	void Publish(const FESQLResult& Data) override;
	FString IssuerId, Input;
	/** The rows of the last read. A condition over any module takes the ones that plans have left in memory. */
	struct FRead;
	TSharedPtr<FRead> Loaded;
	bool bReadRows = false;
	TSharedPtr<FJsonObject> Predicate;
	FDelegateHandle ClockHandle;
	int64 DeliveredRevision = -1;
	int64 LastClock = 0;
	TArray<FString> Grants;
	int64 PolicyRevision = 0, PublicRevision = 0;
	bool bProjected = false;
	bool bRefreshLive = false;
	FString LastAnswer;
};
