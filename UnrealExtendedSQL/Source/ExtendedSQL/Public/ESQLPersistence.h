// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWorld.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESQLPersistence.generated.h"

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLSaveCheck
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	FString File;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	bool bPassed = false;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	FString Error;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|World")
	FESQLUpgradeReport Upgrade;
};

/** Direct player ID or a link to the single primary key of an earlier projected table. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLPlayerTable
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString Table;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString OwnerColumn;
	/** Explicit list excluding the owner. Omitted fields use their destination defaults. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	TArray<FString> Columns;
	/** Leave both parent fields empty for direct TEXT ownership. Otherwise OwnerColumn is the child key. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString ParentTable;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	FString ParentColumn;
	/** Inclusive release interval for this projection. Zero LastVersion means through the latest release. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	int32 FirstVersion = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|World")
	int32 LastVersion = 0;
};

/** Synchronous loading-barrier operations. Supply absolute paths and trusted project SQL. */
UCLASS()
class EXTENDEDSQL_API UESQLPersistenceLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category="Extended SQL|World")
	static FString SQLReleaseChecksum(const FESQLRelease& Release);

	/** Prepare an independent candidate. An empty source starts a new world. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|World")
	static bool PrepareSQLWorld(const FESQLWorldPlan& Plan, const FString& SourcePath, const FString& CandidatePath,
		FESQLUpgradeReport& Report, FString& Error, bool bRestore = false);

	/** Run the same upgrade and checks entirely in memory. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|World")
	static bool PreviewSQLUpgrade(const FESQLWorldPlan& Plan, const FString& SourcePath,
		FESQLUpgradeReport& Report, FString& Error);

	/** Check every matching closed save beneath Directory. A missing or empty suite fails. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|World")
	static bool CheckSQLSaveArchive(const FESQLWorldPlan& Plan, const FString& Directory,
		TArray<FESQLSaveCheck>& Checks, FString& Error, FString Extension = TEXT("db"));

	/** Export selected rows to a new independent SQLite file. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|World")
	static bool ExportSQLPlayerProfile(const FESQLWorldPlan& Plan, const FString& SourcePath,
		const FString& ProfilePath, const FString& PlayerId, const TArray<FESQLPlayerTable>& Tables,
		int64& Rows, FString& Error);

	/** Resolve the current ordered projection and release signature used by a portable profile. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|World")
	static bool GetSQLPlayerLayout(const FESQLWorldPlan& Plan, const TArray<FESQLPlayerTable>& Tables,
		TArray<FESQLPlayerTable>& Active, FString& Signature, FString& Error);

	/** Initialize a blank portable database with the same strict schema used for local exports. */
	static bool CreateSQLPlayerLayout(sqlite3* Db, const FESQLWorldPlan& Plan, const FString& PlayerId,
		const TArray<FESQLPlayerTable>& Tables, FString& Error);

	/** Migrate a trusted portable file to a new portable file using the project's release history. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|World")
	static bool UpgradeSQLPlayerProfile(const FESQLWorldPlan& Plan, const FString& ProfilePath,
		const FString& CandidatePath, const FString& PlayerId, const TArray<FESQLPlayerTable>& Tables,
		int64& Rows, FESQLUpgradeReport& Report, FString& Error);

	/** Validate the complete import in memory. An empty source starts a new world. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|World")
	static bool PreviewSQLPlayerImport(const FESQLWorldPlan& Plan, const FString& SourcePath,
		const FString& ProfilePath, const FString& PlayerId, const TArray<FESQLPlayerTable>& Tables,
		int64& Rows, FESQLUpgradeReport& Report, FString& Error, bool bReplaceExisting = false);

	/** Supply a trusted checkpoint and an authenticated player ID. Writes only a new candidate. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|World")
	static bool ImportSQLPlayerProfile(const FESQLWorldPlan& Plan, const FString& SourcePath,
		const FString& ProfilePath, const FString& CandidatePath, const FString& PlayerId,
		const TArray<FESQLPlayerTable>& Tables, int64& Rows, FESQLUpgradeReport& Report,
		FString& Error, bool bReplaceExisting = false);
};
