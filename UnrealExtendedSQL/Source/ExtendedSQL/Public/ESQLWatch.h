// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLHistory.h"
#include "ESQLRead.h"
#include "ESQLWatch.generated.h"

class FESQLReactiveQuery;

/** End a persistent Blueprint watch when its world context goes away, even on an idle table. */
UCLASS(Abstract)
class EXTENDEDSQL_API UESQLWatchAction : public UEFAsyncActionBase
{
	GENERATED_BODY()

public:
	virtual void BeginDestroy() override;
	virtual void SetReadyToDestroy() override;

protected:
	TSharedPtr<FESQLSession> OpenWatch(const FString& ProfileId);
	virtual FName GetResultSource() const override { return TEXT("ExtendedSQL"); }

private:
	void CheckContext();
	void DetachContext();
	FDelegateHandle ContextHandle;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FESQLChangePin, const TArray<FESQLChange>&, Changes,
	int64, Revision, const FEFResult&, Result);

/** Receives one batch per publication. Cancel via the Async Action pin when the listener is done. */
UCLASS()
class EXTENDEDSQL_API UESQLWatch final : public UESQLWatchAction
{
	GENERATED_BODY()

public:
	/** Listen to all tables configured for tracking in this session. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Watch All SQL Changes"))
	static UESQLWatch* WatchAll(UObject* WorldContextObject, const FString& ProfileId, bool bTriggerOnce = false);

	/** An empty key listens to all settings, including updates to defaults. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Config", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Watch SQL Config Changes"))
	static UESQLWatch* WatchConfig(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, bool bTriggerOnce = false);

	/** Listen for changes to any row in a tracked table. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Watch SQL Table"))
	static UESQLWatch* WatchTable(UObject* WorldContextObject, const FString& ProfileId, const FString& Table,
		bool bTriggerOnce = false);

	/** Supply the key parts in primary key order. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Watch SQL Row"))
	static UESQLWatch* WatchRow(UObject* WorldContextObject, const FString& ProfileId, const FString& Table,
		const FESQLKey& Key, bool bTriggerOnce = false);

	/** Listen for rows entering, leaving or changing in a configured list. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Watch SQL List"))
	static UESQLWatch* WatchList(UObject* WorldContextObject, const FString& ProfileId, const FString& Table,
		const FString& Column, const FESQLValue& Value, bool bTriggerOnce = false);

	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLChangePin OnChanged;

	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLChangePin OnFailure;

protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;

private:
	enum class EFilter : uint8 { All, Table, Row, List };
	void Closed();
	void Changed(int64 Revision, TConstArrayView<FESQLDelta> Batch);
	EFilter Filter = EFilter::All;
	bool bOnce = false;
	FString Profile, TableName, ListColumn;
	FESQLKey RowKey;
	FESQLValue ListValue;
	TWeakPtr<FESQLSession> Session;
	FDelegateHandle ClosedHandle;
	int64 Watch = 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FESQLQueryPin, const TArray<FESQLRecord>&, Rows,
	int64, Revision, const FEFResult&, Result);

UCLASS()
class EXTENDEDSQL_API UESQLWatchQuery final : public UESQLWatchAction
{
	GENERATED_BODY()

public:
	/** Read now and refresh after commits to Dependencies. Leave Dependencies empty for all tracked tables. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Watch Named SQL Query", AutoCreateRefTerm="Inputs,Dependencies"))
	static UESQLWatchQuery* WatchNamed(UObject* WorldContextObject, const FString& ProfileId, const FString& Query,
		const TMap<FString, FESQLValue>& Inputs, const TArray<FString>& Dependencies, bool bAutomaticDependencies = false);

	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLQueryPin OnResults;

	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLQueryPin OnFailure;

protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;

private:
	void Receive(FESQLResult Answer);
	FString Profile, QueryId;
	TMap<FString, FESQLValue> Parameters;
	TArray<FString> Tables;
	bool bDiscover = false;
	TSharedPtr<FESQLReactiveQuery> Subscription;
};
