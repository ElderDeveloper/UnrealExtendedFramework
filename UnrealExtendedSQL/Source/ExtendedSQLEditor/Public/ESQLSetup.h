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
	/** With Preview enabled this validates the example without creating source files or changing project settings. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Project", meta=(DisplayName="Set Up SQL Project"))
	static bool SetupSQLProject(const FString& ProfileId, FESQLSetupResult& Result, FString& Error,
		bool bDurable = true, bool bConfigurePackaging = true, bool bPreview = true);
};
