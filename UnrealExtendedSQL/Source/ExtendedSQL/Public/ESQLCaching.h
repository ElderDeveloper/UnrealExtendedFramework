// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESQLCaching.generated.h"

UENUM(BlueprintType)
enum class EESQLCachePolicy : uint8
{
	None,
	Frame,
	UntilChanged,
	Timed,
	Session
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLQueryCacheOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	EESQLCachePolicy Policy = EESQLCachePolicy::None;

	/** UntilChanged only. List every tracked table the answer depends on. Empty means any commit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	TArray<FString> Tables;

	/** Timed only. Measured in real seconds from publication. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	double Seconds = 1.0;

	/** UntilChanged only. Discover source tables at registration and include explicit extras. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	bool bAutomaticDependencies = false;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLDependencies
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> WorldTables;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> CatalogTables;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> Tracked;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	bool bAnyCommit = false;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLCacheStats
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 StatementHits = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 StatementMisses = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 StatementEvictions = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 ResultHits = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 ResultMisses = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 ResultEvictions = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 Coalesced = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 ResultBytes = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int32 Statements = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int32 Results = 0;
};

UCLASS()
class EXTENDEDSQL_API UESQLCacheLibrary final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Idle session only. Clears both caches. Zero disables retention in that cache. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Caching", meta=(WorldContext="WorldContextObject"))
	static bool ConfigureSQLCaches(UObject* WorldContextObject, const FString& ProfileId, int32 StatementCapacity = 32,
		int32 ResultCapacity = 64, int64 ResultByteLimit = 4194304);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Caching", meta=(WorldContext="WorldContextObject"))
	static bool ClearSQLQueryCache(UObject* WorldContextObject, const FString& ProfileId);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Caching", meta=(WorldContext="WorldContextObject"))
	static bool GetSQLCacheStats(UObject* WorldContextObject, const FString& ProfileId, FESQLCacheStats& Stats);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Caching", meta=(WorldContext="WorldContextObject"))
	static bool GetSQLQueryDependencies(UObject* WorldContextObject, const FString& ProfileId,
		const FString& Query, FESQLDependencies& Dependencies);

	/** Zero disables each limit. One worker group, including its notifications, is indivisible. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Performance", meta=(WorldContext="WorldContextObject"))
	static bool SetSQLDeliveryBudget(UObject* WorldContextObject, const FString& ProfileId,
		int32 MaxGroupsPerUpdate, double MaxMilliseconds = 0.0);
};
