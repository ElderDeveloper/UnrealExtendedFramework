// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESQLRead.h"
#include "GameFramework/HUD.h"
#include "ESQLExpedition.generated.h"

/** Test the reflection mapper against the same named query in packaged builds. */
USTRUCT(BlueprintType)
struct ESQLPROBE_API FESQLProbeMission
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category="Expedition")
	FString MissionId;

	UPROPERTY(BlueprintReadWrite, Category="Expedition")
	FString Title;

	UPROPERTY(BlueprintReadWrite, Category="Expedition")
	int64 Credits = 0;
};

/** The commandlet builds a Blueprint subclass for the async read. */
UCLASS()
class ESQLPROBE_API AESQLExpedition : public AHUD
{
	GENERATED_BODY()

public:
	static void StartGame();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void DrawHUD() override;

	UFUNCTION(BlueprintImplementableEvent, Category="Expedition")
	void ListMissions(int64 Minimum, const FString& QueryName);

	UFUNCTION(BlueprintCallable, Category="Expedition")
	void ReceiveMissions(const TArray<FESQLRecord>& Rows);

	UFUNCTION(BlueprintCallable, Category="Expedition")
	void ReadFailed();

private:
	void CompareRead(int64 Minimum);
	void Buy();
	void VerifyBalance();
	void Finish(const FString& Failure = FString());
	void StartLive();
	void ReadLive();
	void VerifyLive(const TArray<FESQLRecord>& Rows);
	void WriteLive();
	bool CheckLists() const;

	struct FProgress
	{
		FString Mission;
		FString Lane;
		int64 Score = 0;
	};
	TArray<FProgress> Expected;
	FRandomStream Sequence{41717};
	int32 Attempt = 0;
	int32 TableCalls = 0, RowCalls = 0, ListCalls = 0;
	int32 ExpectedTable = 0, ExpectedRow = 0, ExpectedList = 0;
	int32 Nulls = 0;
	bool bLive = false;

	TSharedPtr<FESQLSession> Session;
	TArray<TArray<FESQLValue>> NativeRows;
	TArray<FESQLRecord> Missions;
	FString Directory;
	FString SavePath;
	FString Message;
	double Deadline = 0;
	int32 PassedReads = 0;
	int32 Purchases = 0;
	int32 Refused = 0;
	int64 Credits = 100;
	bool bReady = false;
	bool bPlaying = false;
	bool bRestoring = false;
	bool bDone = false;
};
