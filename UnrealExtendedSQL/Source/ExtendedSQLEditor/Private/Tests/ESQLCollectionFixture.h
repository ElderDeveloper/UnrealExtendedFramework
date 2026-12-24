// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLMapping.h"
#include "ESQLCollectionFixture.generated.h"

USTRUCT()
struct FESQLCollectionEntry
{
	GENERATED_BODY()

	UPROPERTY(meta=(ESQLField="amount"))
	int64 Quantity = 0;

	UPROPERTY()
	TArray<FESQLValue> Details;
};

USTRUCT()
struct FESQLCollectionFixture
{
	GENERATED_BODY()

	UPROPERTY()
	TMap<FString, FESQLCollectionEntry> Entries;

	UPROPERTY()
	TSet<FName> Labels;

	UPROPERTY()
	TArray<FESQLCollectionEntry> List;
};
