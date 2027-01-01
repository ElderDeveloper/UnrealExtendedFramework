// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESQLCompatibility.generated.h"

/** Separate content and schema fingerprints. No definitions are sent to the guest. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLNET_API FESQLCatalogParts
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString Definition;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString Indexes;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString Triggers;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString Rows;
};

/** Opt in with public catalog tables only. Never include private or player-owned data. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLNET_API FESQLCatalogManifest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	TMap<FString, FString> Tables;

	/** Filled by Fingerprint SQL Catalog Image. Empty for resident-only snapshots. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TMap<FString, FESQLCatalogParts> Parts;

	static constexpr int32 MaxWireCharacters = 2 + 64 * (65 + 5 * 65);

	bool IsValid() const;
	FString Encode() const;
	static bool Decode(const FString& Wire, FESQLCatalogManifest& Out);
};

/** Differences relative to the host. Matching selected tables do not establish join compatibility. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLNET_API FESQLCatalogReport
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	bool bCompared = false;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> MissingOnGuest;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> ExtraOnGuest;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> Changed;

	/** False if either manifest lacks schema metadata. Changed still covers the row and layout comparison. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	bool bComparedSchema = false;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> ChangedDefinitions;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> ChangedIndexes;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> ChangedTriggers;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> ChangedRows;
};

/** Guest-side notification for the local game. The channel keeps all table names and fingerprints. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLNET_API FESQLCatalogMismatchMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Network") bool bCompared = false;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Network") int32 Missing = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Network") int32 Extra = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Network") int32 Changed = 0;
};

UCLASS()
class EXTENDEDSQLNET_API UESQLCompatibility final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Fingerprint an explicit list of up to 64 resident tables from a single published cut. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Network", meta=(WorldContext="WorldContextObject", DisplayName="Fingerprint SQL Tables"))
	static bool FingerprintSQLTables(UObject* WorldContextObject, const FString& ProfileId, const TArray<FString>& PublicTables,
		FESQLCatalogManifest& Manifest, FString& Error);

	/** Load a trusted standalone catalog image with DDL, index, trigger and row fingerprints. Use during loading. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Network", meta=(DisplayName="Fingerprint SQL Catalog Image"))
	static bool FingerprintSQLCatalog(const FString& CatalogPath, const TArray<FString>& PublicTables,
		FESQLCatalogManifest& Manifest, FString& Error);

	/** Compare two public manifests. Invalid or absent inputs return bCompared = false. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Network", meta=(DisplayName="Compare SQL Tables"))
	static FESQLCatalogReport CompareSQLTables(const FESQLCatalogManifest& Host, const FESQLCatalogManifest& Guest);

	static bool FingerprintImages(TConstArrayView<FESQLTableImage> Images, FESQLCatalogManifest& Manifest, FString& Error);
};
