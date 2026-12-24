// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLDesign.h"
#include "ESQLReferenceLibrary.generated.h"

/** One reviewed, undoable draft edit per profile. Source files stay untouched until sync. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLEDITOR_API FESQLAssetRepair
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="ExtendedSQL")
	FString Profile;
	UPROPERTY(BlueprintReadOnly, Category="ExtendedSQL")
	FString SourceDirectory;
	UPROPERTY(BlueprintReadOnly, Category="ExtendedSQL")
	FString WorkDirectory;
	UPROPERTY(BlueprintReadOnly, Category="ExtendedSQL")
	FString OldPath;
	UPROPERTY(BlueprintReadOnly, Category="ExtendedSQL")
	FString NewPath;
	UPROPERTY(BlueprintReadOnly, Category="ExtendedSQL")
	FString Revision;
	UPROPERTY(BlueprintReadOnly, Category="ExtendedSQL")
	FString Review;
	UPROPERTY(BlueprintReadOnly, Category="ExtendedSQL")
	TArray<FString> Hits;
};

UCLASS()
class EXTENDEDSQLEDITOR_API UESQLReferenceLibrary final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Open draft if available, otherwise compile a registered source profile read-only. */
	UFUNCTION(BlueprintCallable, Category="ExtendedSQL|References", meta=(AutoCreateRefTerm="Filter"))
	static bool GetSQLRowChoices(const FString& Profile, const FString& Table, const FESQLRowFilter& Filter,
		TArray<FESQLRowRef>& Rows, TArray<FString>& Labels, FString& Error);

	/** Includes declared relationships, JSON array positions, foreign keys and indexed assets. */
	UFUNCTION(BlueprintCallable, Category="ExtendedSQL|References")
	static bool FindSQLDeepReferences(const FESQLRowRef& Row, TArray<FString>& Locations, FString& Error);

	/** Review changes across registered and open profiles. Initializes missing local workspaces. */
	UFUNCTION(BlueprintCallable, Category="ExtendedSQL|References")
	static bool PreviewSQLAssetRepair(const FString& OldPath, const FString& NewPath,
		TArray<FESQLAssetRepair>& Repairs, FString& Error);

	/** Rejects stale reviews. Keep UndoRevision to undo this operation before another edit. */
	UFUNCTION(BlueprintCallable, Category="ExtendedSQL|References")
	static bool ApplySQLAssetRepair(const FESQLAssetRepair& Repair, FString& UndoRevision, FString& Error);

	/** Undo only if the reviewed workspace is still on the revision returned by Apply. */
	UFUNCTION(BlueprintCallable, Category="ExtendedSQL|References")
	static bool UndoSQLAssetRepair(const FESQLAssetRepair& Repair, const FString& UndoRevision, FString& Error);
};
