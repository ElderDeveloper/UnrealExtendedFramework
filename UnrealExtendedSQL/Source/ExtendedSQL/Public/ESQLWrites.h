// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLRead.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ESQLWrites.generated.h"

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLTraceSample
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int32 Pending = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 Completed = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 Refused = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	double LastQueueUs = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	double LastWorkerUs = 0;
	/** Portion of LastWorkerUs spent reading and preparing a projected write. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	double LastProjectionReadUs = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	double LastPublishUs = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	double LastCallbackUs = 0;
};

/** Groups are private to one game instance and open session. All participants see one commit outcome. */
UCLASS(BlueprintType)
class EXTENDEDSQL_API UESQLFrameWriter final : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	void Enqueue(TSharedRef<FESQLSession> Session, FName Group, TArray<FESQLNamedCommand> Commands, FESQLSession::FCallback Reply);
	bool FlushForSave(FESQLSession& Session);

	/** Enqueue this group's collected commands immediately on the SQL worker. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Writes")
	bool FlushSQLFrameGroup(const FString& ProfileId, FName Group);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Diagnostics", meta=(WorldContext="WorldContextObject"))
	static bool SetSQLProfiling(UObject* WorldContextObject, const FString& ProfileId, bool bEnabled);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Diagnostics", meta=(WorldContext="WorldContextObject"))
	static bool GetSQLTraceSample(UObject* WorldContextObject, const FString& ProfileId, FESQLTraceSample& Sample);

private:
	struct FGroup
	{
		TWeakPtr<FESQLSession> Session;
		FString Profile;
		FName Name;
		TArray<FESQLNamedCommand> Commands;
		TArray<FESQLSession::FCallback> Replies;
	};
	void EndTick(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	static bool Dispatch(FGroup Group);
	TArray<FGroup> Pending;
	FDelegateHandle Tick, PausedTick;
	bool bClosing = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FESQLWritePin, const TArray<FESQLRecord>&, Rows,
	int64, Revision, int64, Changes, const FEFResult&, Result);

UCLASS()
class EXTENDEDSQL_API UESQLMutation final : public UEFAsyncActionBase
{
	GENERATED_BODY()

public:
	/** A checked batch. The last command can supply typed RETURNING outputs. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Writes", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Execute SQL Transaction"))
	static UESQLMutation* Transaction(UObject* WorldContextObject, const FString& ProfileId,
		const TArray<FESQLNamedCommand>& Commands);

	/** RFC 7396 object patch on a tracked or resident world table. Key parts use primary key order. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Writes", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Patch SQL JSON"))
	static UESQLMutation* PatchJSON(UObject* WorldContextObject, const FString& ProfileId, const FString& Table,
		const FESQLKey& Key, const FString& Column, const FString& Patch);

	/** The group commits after actor ticks. Receives the combined change count and no private row outputs. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Writes", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Join SQL Frame Transaction"))
	static UESQLMutation* JoinFrame(UObject* WorldContextObject, const FString& ProfileId,
		FName Group, const TArray<FESQLNamedCommand>& Commands);

	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Writes")
	FESQLWritePin OnSuccess;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Writes")
	FESQLWritePin OnFailure;

	virtual void Cancel() override;

protected:
	virtual void ExecuteAction() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;
	virtual FName GetResultSource() const override { return TEXT("ExtendedSQL"); }

private:
	enum class EKind : uint8 { Transaction, Patch, Frame };
	EKind Kind = EKind::Transaction;
	TArray<FESQLNamedCommand> Calls;
	FString Profile, Target, Field, Json;
	FESQLKey RowKey;
	FName GroupId;
	TWeakPtr<FESQLSession> Session;
	int64 Ticket = 0;
	bool bJoined = false;
};
