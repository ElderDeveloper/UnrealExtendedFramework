// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "ESQLContractPins.h"
#include "ESQLRowRef.h"
#include "Engine/World.h"
#include "ESQLStressFixture.generated.h"

/** Parent of the transient Blueprints that the stress tests compile and run. */
UCLASS(Hidden, Blueprintable)
class UESQLStressProbe : public UObject
{
	GENERATED_BODY()

public:
	virtual UWorld* GetWorld() const override
	{
		return HasAnyFlags(RF_ClassDefaultObject) ? nullptr : GetOuter()->GetWorld();
	}

	UFUNCTION(BlueprintImplementableEvent, Category="Test")
	void Fetch();

	UFUNCTION(BlueprintCallable, Category="Test")
	void Take(const FString& Text) { Taken.Add(Text); }

	UFUNCTION(BlueprintPure, Category="Test")
	TArray<uint8> Give() const { return Given; }

	UFUNCTION(BlueprintCallable, Category="Test")
	void TakeBytes(const TArray<uint8>& Data) { TakenBytes.Add(Data); }

	UFUNCTION(BlueprintPure, Category="Test")
	int64 Choose() const { return Choice; }

	/** One value of every declared type, as text. */
	UFUNCTION(BlueprintCallable, Category="Test")
	void TakeRow(int64 Large, int32 Small, double Real, bool bFlag, const FString& Text, const FESQLBytes& Bytes, bool bLargeNull, bool bTextNull, int32 Count)
	{
		Taken.Add(FString::Printf(TEXT("%d: %lld %d %.17g %d '%s' %s %d %d"), Count, Large, Small, Real, bFlag, *Text,
			*BytesToHex(Bytes.Data.GetData(), Bytes.Data.Num()), bLargeNull, bTextNull));
	}

	UFUNCTION(BlueprintCallable, Category="Test")
	void TakeRows(const TArray<int64>& Large, const TArray<int32>& Small, const TArray<double>& Real, const TArray<bool>& Flag, const TArray<FString>& Text,
		const TArray<FESQLBytes>& Bytes, const TArray<bool>& LargeNull, const TArray<bool>& TextNull, int32 Count)
	{
		const int32 Sizes[] = { Large.Num(), Small.Num(), Real.Num(), Flag.Num(), Text.Num(), Bytes.Num(), LargeNull.Num(), TextNull.Num() };
		int32 Complete = Count;
		for (const int32 Size : Sizes)
		{
			if (Size != Count) Taken.Add(FString::Printf(TEXT("%d values for %d rows"), Size, Count));
			Complete = FMath::Min(Complete, Size);
		}
		for (int32 I = 0; I < Complete; ++I)
			TakeRow(Large[I], Small[I], Real[I], Flag[I], Text[I], Bytes[I], LargeNull[I], TextNull[I], Count);
		if (!Count) Taken.Add(TEXT("empty"));
	}

	int64 Choice = 0;
	TArray<FString> Taken;
	TArray<uint8> Given;
	TArray<TArray<uint8>> TakenBytes;
};

/** Holds a row reference the way gameplay components do. */
UCLASS(Hidden)
class UESQLStressComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Test")
	FESQLRowRef Item;
};
