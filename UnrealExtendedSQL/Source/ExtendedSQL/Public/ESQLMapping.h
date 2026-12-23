// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLRead.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESQLMapping.generated.h"

namespace ESQL { struct FDeclaredContract; }

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLMappingOptions
{
	GENERATED_BODY()

	/** Authored property name to stable pin ID or command parameter name. A non-empty map selects only the listed properties. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	TMap<FString, FString> Fields;

	/** In automatic mode only, replace individual property names with exact field IDs. Serialized for cooked builds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	TMap<FString, FString> Overrides;

	/** Leave absent fields at their struct default. Typos in Fields and ambiguous matches always fail. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	bool bAllowMissing = false;

	/** Leave SQL NULL at the struct default. Use an FESQLValue property to preserve NULL exactly. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	bool bNullUsesDefault = false;

	/** Authored property paths to JSON names, e.g. Lines.ItemId to item. Arrays, sets and map values are transparent. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	TMap<FString, FString> NestedOverrides;
};

/** Maps owned records without executing SQL or resolving asset references. Outputs change only on success. */
UCLASS()
class EXTENDEDSQL_API UESQLMapping final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Editor authoring only. Save the resulting options on an asset for use in cooked builds. */
	UFUNCTION(BlueprintCallable, CustomThunk, Category="Extended SQL|Mapping", meta=(CustomStructureParam="Struct", DevelopmentOnly, DisplayName="Capture SQL Mapping Metadata"))
	static bool CaptureSQLMappingMetadata(const int32& Struct, FESQLMappingOptions& Options, FString& Error);
	DECLARE_FUNCTION(execCaptureSQLMappingMetadata);

	static bool FromMetadata(const UScriptStruct* Type, FESQLMappingOptions& Options, FString& Error);

	/** Validate the property mapping without executing SQL. Value ranges and JSON contents are checked at runtime. */
	static bool CheckContract(const ESQL::FDeclaredContract& Shape, const UScriptStruct* Type, bool bInputs,
		const FESQLMappingOptions& Options, FString& Error);

	UFUNCTION(BlueprintCallable, CustomThunk, Category="Extended SQL|Mapping", meta=(CustomStructureParam="OutStruct", AutoCreateRefTerm="Options", DisplayName="Map SQL Row to Struct"))
	static bool MapSQLRow(const FESQLRecord& Row, const FESQLMappingOptions& Options, int32& OutStruct, FString& Error);
	DECLARE_FUNCTION(execMapSQLRow);

	UFUNCTION(BlueprintCallable, CustomThunk, Category="Extended SQL|Mapping", meta=(CustomStructureParam="OutStructs", AutoCreateRefTerm="Options", DisplayName="Map SQL Rows to Struct Array"))
	static bool MapSQLRows(const TArray<FESQLRecord>& Rows, const FESQLMappingOptions& Options, TArray<int32>& OutStructs, FString& Error);
	DECLARE_FUNCTION(execMapSQLRows);

	UFUNCTION(BlueprintCallable, CustomThunk, Category="Extended SQL|Mapping", meta=(CustomStructureParam="Struct", AutoCreateRefTerm="Options", DisplayName="Bind SQL Struct"))
	static bool BindSQLStruct(const int32& Struct, const FESQLMappingOptions& Options, TMap<FString, FESQLValue>& Inputs, FString& Error);
	DECLARE_FUNCTION(execBindSQLStruct);

	static bool ReadRecord(const FESQLRecord& Row, const UScriptStruct* Type, void* Destination, FString& Error, const FESQLMappingOptions& Options = {});
	static bool BindRecord(const UScriptStruct* Type, const void* Source, TMap<FString, FESQLValue>& Inputs, FString& Error, const FESQLMappingOptions& Options = {});

	template<class T>
	static bool Read(const FESQLRecord& Row, T& Out, FString& Error, const FESQLMappingOptions& Options = {})
	{
		return ReadRecord(Row, T::StaticStruct(), &Out, Error, Options);
	}

	template<class T>
	static bool ReadMany(const TArray<FESQLRecord>& Rows, TArray<T>& Out, FString& Error, const FESQLMappingOptions& Options = {})
	{
		TArray<T> Staged;
		Staged.SetNum(Rows.Num());
		if (!ReadRecords(Rows, T::StaticStruct(), [&](int32 I) -> void* { return &Staged[I]; }, Error, Options)) return false;
		Out = MoveTemp(Staged);
		return true;
	}

	template<class T>
	static bool Bind(const T& In, TMap<FString, FESQLValue>& Inputs, FString& Error, const FESQLMappingOptions& Options = {})
	{
		return BindRecord(T::StaticStruct(), &In, Inputs, Error, Options);
	}

private:
	static bool ReadRecords(TConstArrayView<FESQLRecord> Rows, const UScriptStruct* Type, TFunctionRef<void*(int32)> Slot,
		FString& Error, const FESQLMappingOptions& Options);
};
