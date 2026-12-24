// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Async/EFAsyncActionBase.h"
#include "ESQLSession.h"
#include "ESQLRead.generated.h"

/** Values are in contract order. SQL NULL is represented by EESQLType::Null. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLRecord
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FESQLValue> Values;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> PinIds;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> Columns;
};

// Async nodes derive all their output data pins from the first delegate signature.
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FESQLReadPin, const TArray<FESQLRecord>&, Rows, const FEFResult&, Result);

UCLASS()
class EXTENDEDSQL_API UESQLRead final : public UEFAsyncActionBase
{
	GENERATED_BODY()

public:
	/** Move the result's rows into Blueprint records, preserving stable query pin IDs. */
	static TArray<FESQLRecord> TakeRecords(FESQLResult& Answer);

	/** Load a memory world, a named query and an optional named command from Content/SQL/<ProfileId>. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(WorldContext="WorldContextObject", DisplayName="Open SQL Memory Profile"))
	static bool OpenMemory(UObject* WorldContextObject, const FString& ProfileId, FString& Error);

	/** Execute a registered read on this game instance. An empty result is a successful list. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Read Named Query", AutoCreateRefTerm="Inputs"))
	static UESQLRead* ReadNamed(UObject* WorldContextObject, const FString& ProfileId, const FString& Query,
		const TMap<FString, FESQLValue>& Inputs);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Caching", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Read Cached SQL Query", AutoCreateRefTerm="Inputs,Options"))
	static UESQLRead* ReadCached(UObject* WorldContextObject, const FString& ProfileId, const FString& Query,
		const TMap<FString, FESQLValue>& Inputs, const FESQLQueryCacheOptions& Options);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(DisplayName="Bind SQL Integer"))
	static TMap<FString, FESQLValue> BindInteger(const FString& Name, int64 Value);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(WorldContext="WorldContextObject", DisplayName="Find Resident SQL Row"))
	static bool FindResident(UObject* WorldContextObject, const FString& ProfileId, const FString& Table,
		const FESQLKey& Key, FESQLRecord& Row, int64& Revision);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(DisplayName="Read SQL Field by ID"))
	static bool ReadField(const FESQLRecord& Row, const FString& PinId, FESQLValue& Value);

	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLReadPin OnSuccess;

	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLReadPin OnFailure;

protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;
	virtual FName GetResultSource() const override { return TEXT("ExtendedSQL"); }

private:
	FString Profile;
	FString QueryId;
	FESQLQueryCacheOptions CacheOptions;
	TMap<FString, FESQLValue> Parameters;
	TWeakPtr<FESQLSession> Session;
	int64 Ticket = 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FESQLCommandPin, int64, Revision, int64, Changes, const FEFResult&, Result);

UCLASS()
class EXTENDEDSQL_API UESQLExecute final : public UEFAsyncActionBase
{
	GENERATED_BODY()

public:
	/** Authority only. Cancel stops a queued command. A started command always delivers its final outcome. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Execute Named SQL Command", AutoCreateRefTerm="Inputs"))
	static UESQLExecute* ExecuteNamed(UObject* WorldContextObject, const FString& ProfileId, const FString& Command,
		const TMap<FString, FESQLValue>& Inputs);

	/** All commands succeed together. Any missing contract, failed condition or invalid input cancels the whole batch. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Execute Atomic SQL Batch"))
	static UESQLExecute* ExecuteBatch(UObject* WorldContextObject, const FString& ProfileId, const TArray<FESQLNamedCommand>& Commands);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Config", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Apply SQL Config Defaults"))
	static UESQLExecute* ApplyDefaults(UObject* WorldContextObject, const FString& ProfileId, const TMap<FString, FESQLValue>& Defaults);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Config", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Set SQL Config Value"))
	static UESQLExecute* SetConfig(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, const FESQLValue& Value);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Config", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Reset SQL Config to Default"))
	static UESQLExecute* ResetConfig(UObject* WorldContextObject, const FString& ProfileId, const FString& Key);

	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLCommandPin OnSuccess;

	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLCommandPin OnFailure;

	virtual void Cancel() override;

protected:
	virtual void ExecuteAction() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;
	virtual FName GetResultSource() const override { return TEXT("ExtendedSQL"); }

private:
	enum class EOperation : uint8 { Named, Batch, Defaults, Set, Reset };
	EOperation Operation = EOperation::Named;
	TArray<FESQLNamedCommand> Calls;
	FESQLValue Setting;
	FString Profile, CommandId;
	TMap<FString, FESQLValue> Parameters;
	TWeakPtr<FESQLSession> Session;
	int64 Ticket = 0;
};
