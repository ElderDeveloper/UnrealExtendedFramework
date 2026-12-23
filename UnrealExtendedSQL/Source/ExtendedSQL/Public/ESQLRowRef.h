// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESQLRowRef.generated.h"

/** A reference to an authored SQL row. Add meta=(ESQLTable="mission", ESQLProfile="expedition",
 * ESQLAllowNone="true") to an FESQLRowRef property or UPARAM to scope its editor picker. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLRowRef
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	FString Profile;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	FString Table;

	/** A single text ID is preserved exactly. Non-text or composite keys use typed tuples. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	FString Key;

	/** Distinguishes an explicitly selected empty text key from no selection. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	bool bHasKey = false;

	bool IsSet() const { return bHasKey || !Key.IsEmpty(); }
	/** Case-preserving stable token shared by editor reference indexing and localized text. */
	FString Token() const;
};
