// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "EFBTestTypes.generated.h"

UENUM()
enum class EEFBTestRarity : uint8
{
	Common,
	Rare,
	Legendary
};

USTRUCT()
struct FEFBTestNestedItem
{
	GENERATED_BODY()

	UPROPERTY()
	FString ItemId;

	UPROPERTY()
	int32 Quantity = 1;
};

USTRUCT()
struct FEFBTestPlayerProfile
{
	GENERATED_BODY()

	UPROPERTY()
	FString DisplayName;

	UPROPERTY()
	int64 HighScore = 0;

	UPROPERTY()
	double Rating = 0.0;

	UPROPERTY()
	bool bPremium = false;

	UPROPERTY()
	EEFBTestRarity Rarity = EEFBTestRarity::Common;

	UPROPERTY()
	FDateTime LastLoginUtc;

	UPROPERTY()
	FGameplayTag RoleTag;

	UPROPERTY()
	FEFBTestNestedItem FeaturedItem;

	UPROPERTY()
	TArray<FString> Badges;

	UPROPERTY()
	TMap<FString, int32> Counters;

	UPROPERTY()
	int32 PreservedDefault = 42;

	UPROPERTY(Transient)
	FString TransientSecret = TEXT("should_not_serialize");
};

USTRUCT()
struct FEFBTestObjectPointerStruct
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UObject> ForbiddenRef = nullptr;
};
