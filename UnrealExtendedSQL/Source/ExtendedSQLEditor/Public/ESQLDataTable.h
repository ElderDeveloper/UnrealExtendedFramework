// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "ESQLStatement.h"
#include "ESQLDataTable.generated.h"

class FJsonObject;

/** Keep SQL identifiers and values out of FName. It folds case and cannot represent a composite key. */
USTRUCT()
struct EXTENDEDSQLEDITOR_API FESQLExchangeColumn
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category="Extended SQL")
	FString Column;

	UPROPERTY(EditAnywhere, Category="Extended SQL")
	FESQLValue Value;
};

USTRUCT()
struct EXTENDEDSQLEDITOR_API FESQLExchangeRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Extended SQL")
	TArray<FESQLExchangeColumn> Cells;
};

namespace ESQL
{
	/** Write a complete typed export to a new Data Table. Validate before changing it. */
	EXTENDEDSQLEDITOR_API bool FillDataTable(const FJsonObject& Export, UDataTable& Table, FString& OutError);

	/** Produce the typed import payload for the currently selected catalog table. */
	EXTENDEDSQLEDITOR_API bool ReadDataTable(const UDataTable& Table, const TArray<FString>& Columns,
		FJsonObject& Import, FString& OutError);
}
