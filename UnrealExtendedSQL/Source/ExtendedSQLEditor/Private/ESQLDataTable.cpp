// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLDataTable.h"

#include "Dom/JsonObject.h"
#include "String/HexToBytes.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include <charconv>

namespace ESQL
{
namespace
{
	template<typename T>
	bool ParseNumber(const FString& Text, T& Value)
	{
		if (Text.IsEmpty() || Text.Len() != FCString::Strlen(*Text)) return false;
		const FTCHARToUTF8 Bytes(*Text);
		const char* End = Bytes.Get() + Bytes.Length();
		const auto Parsed = std::from_chars(Bytes.Get(), End, Value);
		return Parsed.ec == std::errc() && Parsed.ptr == End;
	}

	bool Decode(const FJsonObject& Cell, FESQLValue& Value)
	{
		FString Type, Text;
		if (!Cell.TryGetStringField(TEXT("type"), Type) || !Cell.HasTypedField<EJson::String>(TEXT("value"))
			|| !Cell.TryGetStringField(TEXT("value"), Text)) return false;
		if (Type == TEXT("null"))
		{
			Value = FESQLValue::Null();
			return Text.IsEmpty();
		}
		if (Type == TEXT("integer"))
		{
			Value.Type = EESQLType::Integer;
			return ParseNumber(Text, Value.IntegerValue);
		}
		if (Type == TEXT("real"))
		{
			Value.Type = EESQLType::Real;
			return ParseNumber(Text, Value.RealValue) && FMath::IsFinite(Value.RealValue);
		}
		if (Type == TEXT("text"))
		{
			Value = FESQLValue::Text(MoveTemp(Text));
			return true;
		}
		if (Type != TEXT("blob") || Text.Len() % 2) return false;
		for (TCHAR C : Text) if (!FChar::IsHexDigit(C)) return false;
		Value.Type = EESQLType::Blob;
		Value.BlobValue.SetNumUninitialized(Text.Len() / 2);
		return Text.IsEmpty() || UE::String::HexToBytes(Text, Value.BlobValue.GetData()) == Value.BlobValue.Num();
	}

	TSharedPtr<FJsonValue> Encode(const FESQLValue& Value)
	{
		FString Type, Text;
		switch (Value.Type)
		{
		case EESQLType::Null: Type = TEXT("null"); break;
		case EESQLType::Integer: Type = TEXT("integer"); Text = LexToString(Value.IntegerValue); break;
		case EESQLType::Text: Type = TEXT("text"); Text = Value.TextValue; break;
		case EESQLType::Blob:
			Type = TEXT("blob");
			Text = BytesToHex(Value.BlobValue.GetData(), Value.BlobValue.Num()).ToLower();
			break;
		case EESQLType::Real:
		{
			if (!FMath::IsFinite(Value.RealValue)) return nullptr;
			Type = TEXT("real");
			char Buffer[64] = {};
			const auto Written = std::to_chars(Buffer, Buffer + sizeof(Buffer) - 1, Value.RealValue);
			if (Written.ec != std::errc()) return nullptr;
			Text = UTF8_TO_TCHAR(Buffer);
			break;
		}
		default: return nullptr;
		}
		TSharedRef<FJsonObject> Cell = MakeShared<FJsonObject>();
		Cell->SetStringField(TEXT("type"), Type);
		Cell->SetStringField(TEXT("value"), Text);
		return MakeShared<FJsonValueObject>(Cell);
	}

	// Names the exported rows. The authoring tool retains them, so a later import cannot undo newer edits in the draft.
	const TCHAR* ExportKey = TEXT("ESQLExport");

	// Plain Data Tables can also supply matching primitive columns. Reject lossy conversions.
	bool ReadProperty(const FProperty* Prop, const uint8* Data, FESQLValue& Value)
	{
		if (!Prop) return false;
		const void* Ptr = Prop->ContainerPtrToValuePtr<void>(Data);
		if (const auto* String = CastField<FStrProperty>(Prop)) Value = FESQLValue::Text(String->GetPropertyValue(Ptr));
		else if (const auto* Number = CastField<FNumericProperty>(Prop))
		{
			if (Number->IsFloatingPoint()) Value = FESQLValue::Real(Number->GetFloatingPointPropertyValue(Ptr));
			else if (Number->IsInteger() && (!Prop->IsA<FUInt64Property>() || Number->GetUnsignedIntPropertyValue(Ptr) <= MAX_int64))
				Value = FESQLValue::Integer(Number->GetSignedIntPropertyValue(Ptr));
			else return false;
		}
		else if (const auto* Array = CastField<FArrayProperty>(Prop); Array && Array->Inner->IsA<FByteProperty>())
			Value = FESQLValue::Blob(*static_cast<const TArray<uint8>*>(Ptr));
		else if (const auto* Typed = CastField<FStructProperty>(Prop); Typed && Typed->Struct == FESQLValue::StaticStruct())
			Value = *static_cast<const FESQLValue*>(Ptr);
		else return false;
		return true;
	}
}

bool FillDataTable(const FJsonObject& Export, UDataTable& Table, FString& OutError)
{
	OutError = TEXT("Expected a new Data Table and a complete typed export.");
	TArray<FString> Columns;
	const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
	if (!Table.GetRowMap().IsEmpty() || (Table.GetRowStruct() && Table.GetRowStruct() != FESQLExchangeRow::StaticStruct())
		|| !Export.TryGetStringArrayField(TEXT("columns"), Columns) || Columns.IsEmpty()
		|| !Export.TryGetArrayField(TEXT("rows"), Rows)) return false;
	TArray<FESQLExchangeRow> Parsed;
	for (const auto& Row : *Rows)
	{
		const TArray<TSharedPtr<FJsonValue>>* Cells = nullptr;
		if (!Row || !Row->TryGetArray(Cells) || Cells->Num() != Columns.Num()) return false;
		FESQLExchangeRow& Target = Parsed.AddDefaulted_GetRef();
		for (int32 Index = 0; Index < Cells->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject>* Cell = nullptr;
			FESQLExchangeColumn& Field = Target.Cells.AddDefaulted_GetRef();
			Field.Column = Columns[Index];
			if (!(*Cells)[Index] || !(*Cells)[Index]->TryGetObject(Cell) || !Cell->IsValid() || !Decode(**Cell, Field.Value))
			{
				OutError = FString::Printf(TEXT("Invalid typed cell in row %d, column %s."), Parsed.Num(), *Field.Column);
				return false;
			}
		}
	}
	Table.RowStruct = FESQLExchangeRow::StaticStruct();
	for (int32 Index = 0; Index < Parsed.Num(); ++Index)
		Table.AddRow(FName(*FString::Printf(TEXT("Row_%010d"), Index)), Parsed[Index]);
	if (FString Id; Export.TryGetStringField(TEXT("export_id"), Id)) Table.GetPackage()->GetMetaData().SetValue(&Table, ExportKey, *Id);
	OutError.Reset();
	return true;
}

bool ReadDataTable(const UDataTable& Table, const TArray<FString>& Columns, FJsonObject& Import, FString& OutError)
{
	const UScriptStruct* Struct = Table.GetRowStruct();
	if (!Struct || Columns.IsEmpty())
	{
		OutError = TEXT("Choose a typed Data Table and a target with writable columns.");
		return false;
	}
	TArray<TSharedPtr<FJsonValue>> Rows, Names;
	for (const FString& Name : Columns) Names.Add(MakeShared<FJsonValueString>(Name));
	// An authored name is built on every request, so look the columns up once instead of for every cell.
	TArray<const FProperty*> Fields;
	Fields.SetNumZeroed(Columns.Num());
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		const int32 Index = It->ArrayDim == 1 ? Columns.IndexOfByKey(It->GetAuthoredName()) : INDEX_NONE;
		if (Index != INDEX_NONE && !Fields[Index]) Fields[Index] = *It;
	}
	TArray<FName> RowNames = Table.GetRowNames();
	RowNames.Sort(FNameLexicalLess());
	for (FName Name : RowNames)
	{
		const uint8* Data = Table.GetRowMap().FindChecked(Name);
		const FESQLExchangeRow* Row = Struct == FESQLExchangeRow::StaticStruct() ? reinterpret_cast<const FESQLExchangeRow*>(Data) : nullptr;
		if (Row && Row->Cells.Num() != Columns.Num())
		{
			OutError = TEXT("Column count changed since export.");
			return false;
		}
		TArray<TSharedPtr<FJsonValue>> Cells;
		for (int32 Index = 0; Index < Columns.Num(); ++Index)
		{
			FESQLValue Value;
			bool bValid = false;
			if (Row)
			{
				bValid = Row->Cells[Index].Column.Equals(Columns[Index], ESearchCase::CaseSensitive);
				Value = Row->Cells[Index].Value;
			}
			else bValid = ReadProperty(Fields[Index], Data, Value);
			TSharedPtr<FJsonValue> Cell = bValid ? Encode(Value) : nullptr;
			if (!Cell)
			{
				OutError = FString::Printf(TEXT("Missing or incompatible value in row %s, column %s."), *Name.ToString(), *Columns[Index]);
				return false;
			}
			Cells.Add(MoveTemp(Cell));
		}
		Rows.Add(MakeShared<FJsonValueArray>(MoveTemp(Cells)));
	}
	Import.SetArrayField(TEXT("columns"), MoveTemp(Names));
	Import.SetArrayField(TEXT("rows"), MoveTemp(Rows));
	if (const FString* Id = Table.GetPackage()->GetMetaData().FindValue(&Table, ExportKey)) Import.SetStringField(TEXT("export_id"), *Id);
	OutError.Reset();
	return true;
}
}
