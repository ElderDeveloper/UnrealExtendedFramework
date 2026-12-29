// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESQLSetup.generated.h"

USTRUCT(BlueprintType)
struct EXTENDEDSQLEDITOR_API FESQLSetupResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString SourceDirectory;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> Files;
	/** What a SQLite file holds that a project cannot take over. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FString> Notes;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString Instructions;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	bool bExisting = false;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	bool bConfigured = false;
};

/** Generate a small editable project through the same compiler and deployment path as the Workbench. */
UCLASS()
class EXTENDEDSQLEDITOR_API UESQLSetupLibrary final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** With Preview enabled this validates the project without creating source files or changing project settings.
	 * New projects contain one empty catalog table named FirstTable or "entry" when omitted.
	 * A SQLite file makes a project with all its tables and rows. The file stays as it is. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Project", meta=(DisplayName="Set Up SQL Project"))
	static bool SetupSQLProject(const FString& ProfileId, FESQLSetupResult& Result, FString& Error,
		bool bDurable = true, bool bConfigurePackaging = true, bool bPreview = true,
		const FString& FirstTable = TEXT(""), const FString& DatabaseFile = TEXT(""));
};
