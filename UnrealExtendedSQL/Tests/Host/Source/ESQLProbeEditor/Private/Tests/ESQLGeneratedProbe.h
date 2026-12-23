// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESQLGeneratedProbe.generated.h"

UCLASS(Blueprintable)
class UESQLGeneratedProbe : public UObject
{
	GENERATED_BODY()

public:
	virtual UWorld* GetWorld() const override
	{
		return HasAnyFlags(RF_ClassDefaultObject) ? nullptr : GetOuter()->GetWorld();
	}

	UFUNCTION(BlueprintImplementableEvent, Category="SQL Probe")
	void Fetch(int64 Minimum);

	UFUNCTION(BlueprintImplementableEvent, Category="SQL Probe")
	void Grant(const FString& Perk);

	UFUNCTION(BlueprintCallable, Category="SQL Probe")
	void Confirm(int64 Changes)
	{
		bGranted = Changes == 2;
	}

	UFUNCTION(BlueprintCallable, Category="SQL Probe")
	void Receive(const TArray<FString>& Titles, const TArray<int64>& Credits, int32 Count)
	{
		bReceived = Count == 1 && Titles == TArray<FString>{TEXT("Example")} && Credits == TArray<int64>{27};
	}

	bool bReceived = false;
	bool bGranted = false;
};
