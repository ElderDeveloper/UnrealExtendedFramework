// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLPersistence.h"
#include "Settings/EFDeveloperSettings.h"
#include "ESQLReleaseReview.generated.h"

USTRUCT(BlueprintType)
struct EXTENDEDSQLEDITOR_API FESQLReleaseProposal
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	bool bChanged = false;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString PreviousFingerprint;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString Fingerprint;
	/** A private copy. Review the new release's copy rules, migration and checks before adopting it. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FESQLWorldPlan ProposedPlan;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQLEDITOR_API FESQLReleaseSuite
{
	GENERATED_BODY()

	/** Trusted ESQLCheckArchive JSON plan. Paths in these settings may be project relative. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString PlanFile;
	/** Optional complete world schema to compare with the frozen plan's last release. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString SchemaFile;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString ArchiveDirectory;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString Extension = TEXT("db");
	/** Set for profile checks. A paired export lives beside each world at <filename>.player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString PlayerId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	TArray<FESQLPlayerTable> PlayerTables;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	bool bRequirePairs = false;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQLEDITOR_API FESQLReleaseReview
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FESQLReleaseProposal Proposal;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FESQLSaveCheck> Worlds;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FESQLSaveCheck> Players;
	/** Coverage hints only. Future archives may need these rules. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> Uncovered;
};

UCLASS(config=Editor, defaultconfig, meta=(DisplayName="Extended SQL Release Checks"))
class EXTENDEDSQLEDITOR_API UESQLReleaseSettings final : public UEFDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Opt in by adding trusted project paths. An empty list disables automatic checks. */
	UPROPERTY(config, EditAnywhere, Category="Checks")
	TArray<FESQLReleaseSuite> Suites;

	/** Zero checks only at startup. File changes are coalesced between checks. */
	UPROPERTY(config, EditAnywhere, Category="Checks", meta=(ClampMin="0"))
	int32 PollSeconds = 15;
};

UCLASS()
class EXTENDEDSQLEDITOR_API UESQLReleaseLibrary final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Compare SQL tokens, ignoring comments and spacing outside quoted literals and identifiers. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Releases")
	static bool ProposeSQLRelease(const FESQLWorldPlan& Plan, const FString& Schema,
		FESQLReleaseProposal& Proposal, FString& Error);

	/** Run the archived worlds and paired exports through private upgrades. Never writes the plan or saves. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Releases")
	static bool CheckSQLReleaseSuite(const FESQLReleaseSuite& Suite, FESQLReleaseReview& Review, FString& Error);

	static void BeginMonitoring();
	static void EndMonitoring();
};
