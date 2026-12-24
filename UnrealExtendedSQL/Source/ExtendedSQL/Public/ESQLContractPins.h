// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLRead.h"
#include "Json/EFJsonTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESQLContractPins.generated.h"

/** Byte arrays need a wrapper so a multi-row Blueprint query can return several BLOBs. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLBytes
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	TArray<uint8> Data;

	FESQLBytes() = default;
	explicit FESQLBytes(TArray<uint8> In) : Data(MoveTemp(In)) {}
};

namespace ESQL
{
	struct FDeclaredField
	{
		FString Id, Name, Type;
		bool bInput = false, bNullable = false;
		TOptional<FESQLValue> Default;
		/** The name that a Blueprint shows for an output. Empty shows Name. */
		FString Member;
		/** A text output can say what it holds: localized or json. */
		FString Pin;

		const FString& Label() const { return Member.IsEmpty() ? Name : Member; }
	};

	struct FDeclaredContract
	{
		FString Id, Cardinality;
		bool bWrite = false;
		TArray<FDeclaredField> Fields;
		/** The title of the Blueprint node. Empty makes one from the ID. */
		FString Node;
	};

	/** Describe pins with the same field parser used by the SQLite contract loader. Does not execute SQL. */
	EXTENDEDSQL_API bool DescribeContract(const FString& Json, FDeclaredContract& Out);
}

/** Runtime implementation of generated K2 pins. All SQL still runs through the regular named operations. */
UCLASS()
class EXTENDEDSQL_API UESQLContractPins final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static TMap<FString, FESQLValue> EmptyInputs();

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static TArray<FESQLNamedCommand> SingleCommand(const FString& Name, const TMap<FString, FESQLValue>& Inputs);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static int32 RowCount(const TArray<FESQLRecord>& Rows);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static TMap<FString, FESQLValue> BindInteger64(const TMap<FString, FESQLValue>& Inputs, const FString& Name, int64 Value, bool bNull);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static void ReadInteger64(const TArray<FESQLRecord>& Rows, const FString& Id, int64& Value, TArray<int64>& Values, bool& bNull, TArray<bool>& Nulls);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static TMap<FString, FESQLValue> BindInteger32(const TMap<FString, FESQLValue>& Inputs, const FString& Name, int32 Value, bool bNull);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static void ReadInteger32(const TArray<FESQLRecord>& Rows, const FString& Id, int32& Value, TArray<int32>& Values, bool& bNull, TArray<bool>& Nulls);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static TMap<FString, FESQLValue> BindNumber(const TMap<FString, FESQLValue>& Inputs, const FString& Name, double Value, bool bNull);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static void ReadNumber(const TArray<FESQLRecord>& Rows, const FString& Id, double& Value, TArray<double>& Values, bool& bNull, TArray<bool>& Nulls);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static TMap<FString, FESQLValue> BindFlag(const TMap<FString, FESQLValue>& Inputs, const FString& Name, bool Value, bool bNull);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static void ReadFlag(const TArray<FESQLRecord>& Rows, const FString& Id, bool& Value, TArray<bool>& Values, bool& bNull, TArray<bool>& Nulls);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static TMap<FString, FESQLValue> BindString(const TMap<FString, FESQLValue>& Inputs, const FString& Name, FString Value, bool bNull);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static void ReadString(const TArray<FESQLRecord>& Rows, const FString& Id, FString& Value, TArray<FString>& Values, bool& bNull, TArray<bool>& Nulls);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static TMap<FString, FESQLValue> BindBytes(const TMap<FString, FESQLValue>& Inputs, const FString& Name, FESQLBytes Value, bool bNull);

	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static void ReadBytes(const TArray<FESQLRecord>& Rows, const FString& Id, FESQLBytes& Value, TArray<FESQLBytes>& Values, bool& bNull, TArray<bool>& Nulls);

	/** Damaged localized text arrives as an empty text. */
	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static void ReadLocalized(const TArray<FESQLRecord>& Rows, const FString& Id, FText& Value, TArray<FText>& Values, bool& bNull, TArray<bool>& Nulls);

	/** Objects, arrays and single values. Text that is no JSON arrives as an empty value. */
	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(BlueprintInternalUseOnly="true"))
	static void ReadJson(const TArray<FESQLRecord>& Rows, const FString& Id, FEFJsonValue& Value, TArray<FEFJsonValue>& Values, bool& bNull, TArray<bool>& Nulls);
};
