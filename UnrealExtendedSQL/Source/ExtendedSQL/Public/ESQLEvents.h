// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWatch.h"
#include "ESQLEvents.generated.h"

/** One durable cursor per stream and reader. Events are append-only, with id INTEGER PRIMARY KEY AUTOINCREMENT. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLEventOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString Table;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString Reader;

	/** Empty accepts every event. Skipped types also advance the cursor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	TArray<FString> Types;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString TypeColumn = TEXT("type");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL", meta=(ClampMin=1, ClampMax=128))
	int32 PageSize = 32;

	/** Only affects a new reader. Existing readers always resume. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	bool bStartNow = false;

	/** An automatic reader acknowledges on return from the event handler. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	bool bManualConfirmation = false;

	/** Optional resident table keyed by (type, channel). Missing routes are skipped. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString RoutesTable;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString Channel;
	/** Empty matches every category on this channel. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString Category;
};

/** Hold a shared pointer for the lifetime of the subscription. Game thread only. */
class EXTENDEDSQL_API FESQLEventConsumer final : public TSharedFromThis<FESQLEventConsumer>
{
public:
	using FPage = TFunction<void(int64 ThroughId, const TArray<FESQLRecord>& Records)>;
	using FError = TFunction<void(FESQLResult)>;
	static TSharedPtr<FESQLEventConsumer> Subscribe(TSharedRef<FESQLSession> Session, FESQLEventOptions Options,
		FPage OnEvents, FError OnError, TFunction<void(int64)> OnConfirmed = {});
	~FESQLEventConsumer();
	/** Submit optional checked effects in the same savepoint. Reject a stale page ID. */
	bool Confirm(int64 ThroughId, TArray<FESQLNamedCommand> Effects = {});
	bool ConfirmWithCommand(int64 ThroughId, FESQLCommand Work);
	void Stop();
	bool IsActive() const { return State != EState::Stopped; }

private:
	enum class EState : uint8 { Registering, Idle, Reading, Waiting, Writing, Stopped };
	void Pump();
	void Register();
	void Submit();
	void Received(FESQLResult Result);
	void Failed(FESQLResult Result);
	bool Postpone(const FESQLResult& Result);
	TWeakPtr<FESQLSession> Session;
	FESQLEventOptions Options;
	FPage Deliver;
	FError Error;
	TFunction<void(int64)> Confirmed;
	FDelegateHandle UpdatedHandle, ClosedHandle;
	EState State = EState::Registering;
	/** Kept until its confirmation commits, so a refused submission can be repeated. */
	FESQLCommand Effect;
	int64 IdleRevision = -1, LastId = 0, Watch = 0;
	/** Limit is the current page size. It shrinks while reads exceed their budget. */
	int32 Count = 0, Limit = 0, Strikes = 0;
	bool bPostponed = false, bNews = true;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FESQLEventPin, const TArray<FESQLRecord>&, Records, int64, ThroughId, const FEFResult&, Result);

UCLASS(BlueprintType, meta=(ExposedAsyncProxy="Consumer"))
class EXTENDEDSQL_API UESQLConsumeEvents final : public UESQLWatchAction
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Events", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Consume SQL Events"))
	static UESQLConsumeEvents* ConsumeEvents(UObject* WorldContextObject, const FString& ProfileId, const FESQLEventOptions& Options);

	/** Call in manual mode. Wait for On Confirmed before assuming a durable save. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Events", meta=(AutoCreateRefTerm="Effects"))
	bool ConfirmSQLPage(int64 ThroughId, const TArray<FESQLNamedCommand>& Effects);

	/** Add to an unmanaged world's initial schema once. Managed worlds already include this. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Events")
	static FString SQLLedgerSchema();

	UFUNCTION(BlueprintPure, Category="Extended SQL|Events")
	static FString SQLRoutesSchema();

	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLEventPin OnEvents;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLEventPin OnConfirmed;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLEventPin OnFailure;

protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;

private:
	FString Profile;
	FESQLEventOptions ReaderOptions;
	TSharedPtr<FESQLEventConsumer> Subscription;
};
