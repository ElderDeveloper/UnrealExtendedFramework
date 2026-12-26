// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLStatement.h"
#include "ESQLWorld.generated.h"

struct sqlite3;

UENUM(BlueprintType)
enum class EESQLRemoved : uint8 { Fail, Clear, Drop, Keep };

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLRename
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString CatalogTable;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString OldId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString NewId; // Empty means explicitly removed.
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLReference
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString Table;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString Column;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString CatalogTable;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString CatalogColumn = TEXT("id");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	EESQLRemoved WhenRemoved = EESQLRemoved::Fail;
	/** Rows that agree in every other field merge without a rule. Every differing payload field must have an explicit one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	TArray<FString> MaxOnCollision;
	/** Optionally restrict this reference to rows with a matching discriminator. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString WhenColumn;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	TArray<FString> WhenValues;
	/** Literal prefix before the ID. The prefix survives a rename. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString Prefix;
	/** When set, the first occurrence after Prefix ends the ID. Preserve it and the rest of the field. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString SuffixSeparator;
};

/** Copy from the preceding version. Names in expressions refer to old_row. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLCopyRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString Table;
	/** Leave empty for an unchanged table name. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString SourceTable;
	/** Target column to source column. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	TMap<FString, FString> Aliases;
	/** New target column to trusted SQL expression. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	TMap<FString, FString> Fills;
	/** Optional SQL predicate. Rows yielding false or NULL are excluded. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString KeepWhere;
};

/** One immutable release, including the complete target schema. Version numbers start at one. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLRelease
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	int32 Version = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString Schema;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString WorldSeed;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString PlayerSeed;
	/** Optional SQL against main and old. A first line "-- copies: table" takes ownership of that copy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString Migration;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString MigrationName;
	/** Checked on every build, even when the input is a new world. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString ExpectedChecksum;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	TArray<FESQLReference> References;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	TArray<FESQLRename> Renames;
	/** A query returning one row per violation, or empty when there are no project checks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString CheckSql;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	TArray<FESQLCopyRule> CopyRules;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLWorldPlan
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString ProfileId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString CatalogPath;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	int32 OldestSupportedVersion = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	TArray<FESQLRelease> Releases;
	/** Seed only authenticated newcomers, once per player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	TArray<FString> Players;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	int32 MaxImageMB = 64;
	/** Opt in per missing pack after showing the player the PackMissing report. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	TSet<FString> AllowMissingPacks;
	/** Accept a matching earlier release history and upgrade the portable rows in isolation before import. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	bool bUpgradePlayerProfiles = false;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLCopyReport
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	int32 Version = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	FString SourceTable;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	FString Table;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	int64 Copied = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	int64 Excluded = 0;
	/** First eight excluded primary keys as SQL literals, where available. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	TArray<FString> ExcludedKeys;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLUpgradeReport
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	FString ProfileId;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	FString WorldId;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	int32 Version = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	int64 Revision = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	int64 Epoch = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	int64 ClockUs = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	int64 Renamed = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	int64 Merged = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	int64 Dropped = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	int64 Cleared = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	TArray<FString> RemovedColumns;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	TArray<FString> Unresolved;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	TArray<FString> MissingPacks;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	TArray<FString> WaitingReferences;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	int32 SourceVersion = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	TArray<FESQLCopyReport> Copies;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	int32 PlayerSourceVersion = 0;
	/** Matching catalog rules, including removals. NewId is the resolved end of the chain at that stage. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	TArray<FESQLRename> AppliedRenames;
};

class EXTENDEDSQL_API FESQLWorld
{
public:
	static FString Checksum(const FESQLRelease& Release);
	static FESQLResult ReadMeta(sqlite3* Db, FESQLUpgradeReport& Out);
	/**
	 * Loading barrier. Read a closed, clean source privately or create from an empty path.
	 * Write only a new standalone candidate. The caller owns verification and publication.
	 */
	static FESQLResult Prepare(const FESQLWorldPlan& Plan, const FString& SourcePath,
		const FString& CandidatePath, FESQLUpgradeReport& Out, bool bRestore = false);
};
