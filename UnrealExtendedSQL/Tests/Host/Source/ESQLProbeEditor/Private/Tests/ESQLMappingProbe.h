// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLExpedition.h"
#include "ESQLMappingProbe.generated.h"

/** Transient Blueprint fixture. Only the generated graph connects these methods. */
UCLASS(Blueprintable)
class UESQLMappingProbe : public UObject
{
	GENERATED_BODY()
public:
	virtual UWorld* GetWorld() const override
	{
		return HasAnyFlags(RF_ClassDefaultObject) ? nullptr : GetOuter()->GetWorld();
	}

	UFUNCTION(BlueprintImplementableEvent, Category="SQL Probe")
	void Award(const TArray<FESQLNamedCommand>& Commands);

	UFUNCTION(BlueprintCallable, Category="SQL Probe")
	void ReceiveAward(const TArray<FESQLRecord>& Rows, int64 Changes)
	{
		bAwarded = Changes == 1 && Rows.Num() == 1 && Rows[0].PinIds == TArray<FString>{TEXT("new_id")} &&
			Rows[0].Values == TArray<FESQLValue>{FESQLValue::Integer(27)};
	}

	bool bAwarded = false;

	UFUNCTION(BlueprintImplementableEvent, Category="SQL Probe")
	void MapRecords(const FESQLRecord& One, const TArray<FESQLRecord>& Many);

	UFUNCTION(BlueprintCallable, Category="SQL Probe")
	void ReceiveRecords(const FESQLProbeMission& Mission, const TArray<FESQLProbeMission>& Missions,
		const TMap<FString, FESQLValue>& Inputs)
	{
		const auto* Amount = Inputs.Find(TEXT("credits"));
		bCorrect = Mission.Title == TEXT("Probe") && Missions.Num() == 2 && Missions[1].Credits == 17 &&
			Amount && Amount->Type == EESQLType::Integer && Amount->IntegerValue == 17;
	}

	bool bCorrect = false;
};
