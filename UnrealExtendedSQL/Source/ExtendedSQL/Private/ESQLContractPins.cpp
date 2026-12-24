// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLContractPins.h"

#include "ESQLText.h"
#include "Json/EFJsonLibrary.h"

TMap<FString, FESQLValue> UESQLContractPins::EmptyInputs()
{
	return {};
}

TArray<FESQLNamedCommand> UESQLContractPins::SingleCommand(const FString& Name, const TMap<FString, FESQLValue>& Inputs)
{
	FESQLNamedCommand Call;
	Call.Command = Name;
	Call.Inputs = Inputs;
	return { MoveTemp(Call) };
}

int32 UESQLContractPins::RowCount(const TArray<FESQLRecord>& Rows)
{
	return Rows.Num();
}

namespace
{
	template <typename T, typename Decode>
	void ReadColumn(const TArray<FESQLRecord>& Rows, const FString& Id, T& Value, TArray<T>& Values, bool& bNull,
		TArray<bool>& Nulls, Decode Convert)
	{
		Values.Reset(Rows.Num());
		Nulls.Reset(Rows.Num());
		int32 Index = INDEX_NONE;
		for (const auto& Row : Rows)
		{
			// All rows of one result have the same columns. Search again only for a row that differs.
			if (!Row.PinIds.IsValidIndex(Index) || !Row.PinIds[Index].Equals(Id)) Index = Row.PinIds.IndexOfByKey(Id);
			const bool bMissing = !Row.Values.IsValidIndex(Index) || Row.Values[Index].Type == EESQLType::Null;
			Nulls.Add(bMissing);
			Values.Add(bMissing ? T{} : Convert(Row.Values[Index]));
		}
		bNull = Nulls.IsEmpty() || Nulls[0];
		Value = bNull ? T{} : Values[0];
	}
}

TMap<FString, FESQLValue> UESQLContractPins::BindInteger64(const TMap<FString, FESQLValue>& Inputs, const FString& Name, int64 Value, bool bNull)
{
	auto Result = Inputs;
	Result.Add(Name, bNull ? FESQLValue::Null() : FESQLValue::Integer(Value));
	return Result;
}

void UESQLContractPins::ReadInteger64(const TArray<FESQLRecord>& Rows, const FString& Id,
	int64& Value, TArray<int64>& Values, bool& bNull, TArray<bool>& Nulls)
{
	ReadColumn(Rows, Id, Value, Values, bNull, Nulls, [](const FESQLValue& Cell){ return Cell.IntegerValue; });
}

TMap<FString, FESQLValue> UESQLContractPins::BindInteger32(const TMap<FString, FESQLValue>& Inputs, const FString& Name, int32 Value, bool bNull)
{
	auto Result = Inputs;
	Result.Add(Name, bNull ? FESQLValue::Null() : FESQLValue::Integer(Value));
	return Result;
}

void UESQLContractPins::ReadInteger32(const TArray<FESQLRecord>& Rows, const FString& Id,
	int32& Value, TArray<int32>& Values, bool& bNull, TArray<bool>& Nulls)
{
	ReadColumn(Rows, Id, Value, Values, bNull, Nulls, [](const FESQLValue& Cell){ return static_cast<int32>(Cell.IntegerValue); });
}

TMap<FString, FESQLValue> UESQLContractPins::BindNumber(const TMap<FString, FESQLValue>& Inputs, const FString& Name, double Value, bool bNull)
{
	auto Result = Inputs;
	Result.Add(Name, bNull ? FESQLValue::Null() : FESQLValue::Real(Value));
	return Result;
}

void UESQLContractPins::ReadNumber(const TArray<FESQLRecord>& Rows, const FString& Id,
	double& Value, TArray<double>& Values, bool& bNull, TArray<bool>& Nulls)
{
	ReadColumn(Rows, Id, Value, Values, bNull, Nulls, [](const FESQLValue& Cell){ return Cell.RealValue; });
}

TMap<FString, FESQLValue> UESQLContractPins::BindFlag(const TMap<FString, FESQLValue>& Inputs, const FString& Name, bool Value, bool bNull)
{
	auto Result = Inputs;
	Result.Add(Name, bNull ? FESQLValue::Null() : FESQLValue::Integer(Value ? 1 : 0));
	return Result;
}

void UESQLContractPins::ReadFlag(const TArray<FESQLRecord>& Rows, const FString& Id,
	bool& Value, TArray<bool>& Values, bool& bNull, TArray<bool>& Nulls)
{
	ReadColumn(Rows, Id, Value, Values, bNull, Nulls, [](const FESQLValue& Cell){ return Cell.IntegerValue != 0; });
}

TMap<FString, FESQLValue> UESQLContractPins::BindString(const TMap<FString, FESQLValue>& Inputs, const FString& Name, FString Value, bool bNull)
{
	auto Result = Inputs;
	Result.Add(Name, bNull ? FESQLValue::Null() : FESQLValue::Text(Value));
	return Result;
}

void UESQLContractPins::ReadString(const TArray<FESQLRecord>& Rows, const FString& Id,
	FString& Value, TArray<FString>& Values, bool& bNull, TArray<bool>& Nulls)
{
	ReadColumn(Rows, Id, Value, Values, bNull, Nulls, [](const FESQLValue& Cell){ return Cell.TextValue; });
}

TMap<FString, FESQLValue> UESQLContractPins::BindBytes(const TMap<FString, FESQLValue>& Inputs, const FString& Name, FESQLBytes Value, bool bNull)
{
	auto Result = Inputs;
	Result.Add(Name, bNull ? FESQLValue::Null() : FESQLValue::Blob(Value.Data));
	return Result;
}

void UESQLContractPins::ReadBytes(const TArray<FESQLRecord>& Rows, const FString& Id,
	FESQLBytes& Value, TArray<FESQLBytes>& Values, bool& bNull, TArray<bool>& Nulls)
{
	ReadColumn(Rows, Id, Value, Values, bNull, Nulls, [](const FESQLValue& Cell){ return FESQLBytes(Cell.BlobValue); });
}

void UESQLContractPins::ReadLocalized(const TArray<FESQLRecord>& Rows, const FString& Id,
	FText& Value, TArray<FText>& Values, bool& bNull, TArray<bool>& Nulls)
{
	ReadColumn(Rows, Id, Value, Values, bNull, Nulls, [](const FESQLValue& Cell)
	{
		FText Text;
		UESQLText::ReadSQLText(Cell, Text);
		return Text;
	});
}

void UESQLContractPins::ReadJson(const TArray<FESQLRecord>& Rows, const FString& Id,
	FEFJsonValue& Value, TArray<FEFJsonValue>& Values, bool& bNull, TArray<bool>& Nulls)
{
	ReadColumn(Rows, Id, Value, Values, bNull, Nulls, [](const FESQLValue& Cell)
	{
		// The parser takes only an object or an array at the root.
		FEFJsonValue List;
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		return UEFJsonLibrary::ParseJsonValue(TEXT("[") + Cell.TextValue + TEXT("]"), List) && List.IsValid() &&
			List.Value->TryGetArray(Items) && Items->Num() == 1 ? FEFJsonValue((*Items)[0]) : FEFJsonValue();
	});
}
