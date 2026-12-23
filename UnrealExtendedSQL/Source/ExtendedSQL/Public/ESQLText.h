// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLRowRef.h"
#include "ESQLStatement.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESQLText.generated.h"

UCLASS()
class EXTENDEDSQL_API UESQLText final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Plain authored text and every form Serialize SQL Text writes, including string table entries. NULL returns false. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Text", meta=(DisplayName="Read SQL Text"))
	static bool ReadSQLText(const FESQLValue& Value, FText& Text);

	/** Bind this value to a text parameter. Preserves the original source and identity. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Text", meta=(DisplayName="Serialize SQL Text"))
	static FESQLValue SerializeSQLText(const FText& Text);

	/** Use the same stable key as the catalog editor for a localized plain source column. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Text", meta=(DisplayName="Make Localized SQL Text"))
	static bool Localize(const FESQLValue& Source, const FString& TextNamespace, const FESQLRowRef& Row, const FString& Column, FText& Text);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Text", meta=(DisplayName="SQL Text Key"))
	static FString TextKey(const FESQLRowRef& Row, const FString& Column);
};
