// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLMapping.h"

#include "ESQLAssetPath.h"
#include "ESQLContractPins.h"
#include "ESQLNesting.h"
#include "ESQLText.h"
#include "GameplayTagContainer.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/Base64.h"
#include "UObject/EnumProperty.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace ESQL::Mapping
{
	static FString Snake(const FProperty* Field)
	{
		const FString Name = Field->GetAuthoredName();
		const int32 Start = Field->IsA<FBoolProperty>() && Name.Len() > 1 && Name[0] == 'b' && FChar::IsUpper(Name[1]) ? 1 : 0;
		FString Result;
		for (int32 I = Start; I < Name.Len(); ++I)
		{
			if (FChar::IsWhitespace(Name[I]) || Name[I] == '_')
			{
				if (!Result.IsEmpty() && !Result.EndsWith(TEXT("_"))) Result.AppendChar('_');
				continue;
			}
			if (FChar::IsUpper(Name[I]) && I > Start && !Result.EndsWith(TEXT("_")) &&
				(FChar::IsLower(Name[I - 1]) || FChar::IsDigit(Name[I - 1]) ||
					(I + 1 < Name.Len() && FChar::IsLower(Name[I + 1]))))
			{
				Result.AppendChar('_');
			}
			Result.AppendChar(FChar::ToLower(Name[I]));
		}
		return Result;
	}

	// Keep the cooked mapping independent of editor-only reflection metadata.
	template<typename Visitor>
	static bool Visit(const UScriptStruct* Type, const FESQLMappingOptions& Options, FString& Error, Visitor Apply)
	{
		TSet<FString> Used;
		int32 OverridesApplied = 0;
		for (TFieldIterator<FProperty> It(Type); It; ++It)
		{
			FProperty* Field = *It;
			if (Field->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated | CPF_EditorOnly)) continue;
			const FString Authored = Field->GetAuthoredName();
			const FString* Explicit = Options.Fields.IsEmpty() ? Options.Overrides.Find(Authored) : Options.Fields.Find(Authored);
			if (!Explicit && !Options.Fields.IsEmpty()) continue;
			if (Explicit) ++OverridesApplied;
			const FString Key = Explicit ? *Explicit : Snake(Field);
			if (Key.IsEmpty() || Used.Contains(Key) || Field->ArrayDim != 1 || !Apply(Field, Key, Explicit != nullptr))
			{
				Error = FString::Printf(TEXT("%s.%s (%s): %s"), *Type->GetName(), *Authored, *Key,
					Error.IsEmpty() ? TEXT("Invalid, ambiguous or incompatible SQL value.") : *Error);
				return false;
			}
			Used.Add(Key);
		}
		if (Used.IsEmpty() || OverridesApplied != (Options.Fields.IsEmpty() ? Options.Overrides.Num() : Options.Fields.Num()))
		{
			Error = TEXT("No matching fields or an unknown property name in the mapping.");
			return false;
		}
		return true;
	}

	static bool Decode(FProperty* Field, void* Dest, const FESQLValue& Value, const FESQLMappingOptions& Options, FString& Error);
	static bool Encode(FProperty* Field, const void* Source, FESQLValue& Value, const FESQLMappingOptions& Options, FString& Error);

	static bool IsPath(const UScriptStruct* Type)
	{
		return Type == TBaseStructure<FSoftObjectPath>::Get() || Type == TBaseStructure<FSoftClassPath>::Get();
	}

	static bool IsJsonObject(const FStructProperty* Struct)
	{
		// Scalar wrappers must pass their usual validation, even inside nested JSON.
		return Struct && !IsPath(Struct->Struct) && Struct->Struct != FGameplayTag::StaticStruct() && Struct->Struct != FESQLValue::StaticStruct();
	}

	static FESQLMappingOptions Children(const FESQLMappingOptions& Options, const FString& Name)
	{
		FESQLMappingOptions Nested;
		Nested.bAllowMissing = Options.bAllowMissing;
		Nested.bNullUsesDefault = Options.bNullUsesDefault;
		for (const auto& Pair : Options.NestedOverrides)
		{
			FString Parent, Tail;
			if (Pair.Key.Split(TEXT("."), &Parent, &Tail) && Parent.Equals(Name))
			{
				auto& Aliases = Tail.Contains(TEXT(".")) ? Nested.NestedOverrides : Nested.Overrides;
				Aliases.Add(Tail, Pair.Value);
			}
		}
		return Nested;
	}

	static const FStructProperty* NestedStruct(const FProperty* Field)
	{
		if (const auto* Array = CastField<FArrayProperty>(Field)) Field = Array->Inner;
		else if (const auto* Set = CastField<FSetProperty>(Field)) Field = Set->ElementProp;
		else if (const auto* Map = CastField<FMapProperty>(Field)) Field = Map->ValueProp;
		const auto* Struct = CastField<FStructProperty>(Field);
		return IsJsonObject(Struct) ? Struct : nullptr;
	}

	// Check aliases against reflection even when the first row has an empty container.
	static bool ValidateNested(const UScriptStruct* Type, const FESQLMappingOptions& Options, FString& Error)
	{
		if (Options.NestedOverrides.IsEmpty()) return true;
		int32 Consumed = 0;
		for (TFieldIterator<FProperty> It(Type); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated | CPF_EditorOnly)) continue;
			const auto* Struct = NestedStruct(*It);
			if (!Struct) continue;
			auto Nested = Children(Options, It->GetAuthoredName());
			const int32 Count = Nested.Overrides.Num() + Nested.NestedOverrides.Num();
			if (!Count) continue;
			if (!Visit(Struct->Struct, Nested, Error, [](FProperty*, const FString&, bool){ return true; }) ||
				!ValidateNested(Struct->Struct, Nested, Error)) return false;
			Consumed += Count;
		}
		if (Consumed != Options.NestedOverrides.Num()) Error = TEXT("Invalid nested mapping path.");
		return Consumed == Options.NestedOverrides.Num();
	}

	static bool ReadInteger(const FString& Text, int64& Number)
	{
		return LexTryParseString(Number, *Text) && LexToString(Number).Equals(Text);
	}

	static bool DecodeJson(FProperty* Field, void* Dest, const TSharedPtr<FJsonValue>& Json, const FESQLMappingOptions& Options, FString& Error)
	{
		if (!Json) return false;
		if (Json->Type == EJson::Array)
		{
			if (auto* Map = CastField<FMapProperty>(Field))
			{
				if (!Map->KeyProp->HasAnyPropertyFlags(CPF_HasGetValueTypeHash)) return false;
				FScriptMapHelper Helper(Map, Dest);
				Helper.EmptyValues(Json->AsArray().Num());
				for (const auto& Entry : Json->AsArray())
				{
					if (!Entry || Entry->Type != EJson::Array || Entry->AsArray().Num() != 2)
					{
						Error = TEXT("Expected a JSON array of [key,value] pairs.");
						return false;
					}
					FDefaultConstructedPropertyElement Key(Map->KeyProp), Item(Map->ValueProp);
					if (!DecodeJson(Map->KeyProp, Key.GetObjAddress(), Entry->AsArray()[0], {}, Error) ||
						!DecodeJson(Map->ValueProp, Item.GetObjAddress(), Entry->AsArray()[1], Options, Error)) return false;
					if (Helper.FindMapPairPtrFromHash(Key.GetObjAddress()))
					{
						Error = TEXT("Duplicate map key.");
						return false;
					}
					Helper.AddPair(Key.GetObjAddress(), Item.GetObjAddress());
				}
				return true;
			}
			if (auto* Set = CastField<FSetProperty>(Field))
			{
				if (!Set->ElementProp->HasAnyPropertyFlags(CPF_HasGetValueTypeHash)) return false;
				FScriptSetHelper Helper(Set, Dest);
				Helper.EmptyElements(Json->AsArray().Num());
				for (const auto& Entry : Json->AsArray())
				{
					FDefaultConstructedPropertyElement Item(Set->ElementProp);
					if (!DecodeJson(Set->ElementProp, Item.GetObjAddress(), Entry, Options, Error)) return false;
					if (Helper.FindElementPtrFromHash(Item.GetObjAddress()))
					{
						Error = TEXT("Duplicate set element.");
						return false;
					}
					Helper.AddElement(Item.GetObjAddress());
				}
				return true;
			}
			FArrayProperty* Array = CastField<FArrayProperty>(Field);
			if (!Array) return false;
			FScriptArrayHelper Helper(Array, Dest);
			Helper.EmptyAndAddValues(Json->AsArray().Num());
			for (int32 I = 0; I < Helper.Num(); ++I)
			{
				if (!DecodeJson(Array->Inner, Helper.GetRawPtr(I), Json->AsArray()[I], Options, Error)) return false;
			}
			return true;
		}
		if (Json->Type == EJson::Object)
		{
			const FStructProperty* Struct = CastField<FStructProperty>(Field);
			if (Struct && Struct->Struct == FESQLValue::StaticStruct())
			{
				const auto& Object = Json->AsObject();
				FString Kind, Text;
				if (Object->Values.Num() != 2 || !Object->TryGetStringField(TEXT("$sql"), Kind) ||
					!Object->TryGetStringField(TEXT("value"), Text)) return false;
				FESQLValue Cell;
				if (Kind.Equals(TEXT("blob")))
				{
					Cell.Type = EESQLType::Blob;
					if (!Text.IsEmpty() && !FBase64::Decode(Text, Cell.BlobValue)) return false;
				}
				else if (Kind.Equals(TEXT("integer")))
				{
					Cell.Type = EESQLType::Integer;
					if (!ReadInteger(Text, Cell.IntegerValue)) return false;
				}
				else if (Kind.Equals(TEXT("real")))
				{
					Cell.Type = EESQLType::Real;
					if (!LexTryParseString(Cell.RealValue, *Text) || !FMath::IsFinite(Cell.RealValue) ||
						!FString::Printf(TEXT("%.17g"), Cell.RealValue).Equals(Text)) return false;
				}
				else return false;
				return Decode(Field, Dest, Cell, Options, Error);
			}
			if (!IsJsonObject(Struct)) return false;
			const auto& Members = Json->AsObject()->Values;
			TSet<FString> Seen;
			if (!Visit(Struct->Struct, Options, Error, [&](FProperty* Member, const FString& Key, bool bExplicit)
			{
				const FString Authored = Member->GetAuthoredName();
				// FString map keys compare case insensitively, so Parts and parts point to the same entry.
				const bool bAlias = !bExplicit && Authored != Key && Members.Contains(Authored);
				if (bAlias && Members.Contains(Key)) return false;
				const FString& Selected = bAlias ? Authored : Key;
				const auto* Found = Members.Find(Selected);
				if (!Found) return Options.bAllowMissing && !bExplicit;
				if (bExplicit)
				{
					const auto* Stored = Members.FindKey(*Found);
					if (!Stored || !Stored->Equals(Key)) return false;
				}
				if (Seen.Contains(Selected)) return false;
				Seen.Add(Selected);
				return DecodeJson(Member, Member->ContainerPtrToValuePtr<void>(Dest), *Found, Children(Options, Authored), Error);
			})) return false;
			// Some structs derive transient state from their members. A tag container without it fails parent matches.
			if (auto* Ops = Struct->Struct->GetCppStructOps(); Ops && Ops->HasPostScriptConstruct()) Ops->PostScriptConstruct(Dest);
			return true;
		}
		FESQLValue Cell;
		switch (Json->Type)
		{
			case EJson::Null: break;
			case EJson::String:
				if (Field->IsA<FInt64Property>() || Field->IsA<FUInt64Property>())
				{
					Cell.Type = EESQLType::Integer;
					if (!ReadInteger(Json->AsString(), Cell.IntegerValue)) return false;
				}
				else Cell = FESQLValue::Text(Json->AsString());
				break;
			case EJson::Boolean: Cell = FESQLValue::Integer(Json->AsBool()); break;
			case EJson::Number:
			{
				const double Number = Json->AsNumber();
				const bool bIntegral = FMath::Abs(Number) <= 9007199254740991.0 && static_cast<int64>(Number) == Number;
				const auto* Any = CastField<FStructProperty>(Field);
				if (Any && Any->Struct == FESQLValue::StaticStruct() && FMath::Abs(Number) > 9007199254740991.0 &&
					FMath::Abs(Number) <= 9223372036854775808.0)
				{
					Error = TEXT("Write an integer this large as {\"$sql\":\"integer\",\"value\":\"...\"}. A JSON number was already rounded.");
					return false;
				}
				Cell = bIntegral ? FESQLValue::Integer(static_cast<int64>(Number)) : FESQLValue::Real(Number);
				break;
			}
			default: return false;
		}
		// A string in a nested field must never recursively parse another JSON document.
		if (Cell.Type == EESQLType::Text && (IsJsonObject(CastField<FStructProperty>(Field)) ||
			Field->IsA<FArrayProperty>() || Field->IsA<FSetProperty>() || Field->IsA<FMapProperty>())) return false;
		return Decode(Field, Dest, Cell, Options, Error);
	}

	static bool Decode(FProperty* Field, void* Dest, const FESQLValue& Value, const FESQLMappingOptions& Options, FString& Error)
	{
		const auto* Struct = CastField<FStructProperty>(Field);
		if (Struct && Struct->Struct == FESQLValue::StaticStruct())
		{
			*static_cast<FESQLValue*>(Dest) = Value;
			return true;
		}
		const auto* Soft = CastField<FSoftObjectProperty>(Field);
		if (Soft || (Struct && IsPath(Struct->Struct)))
		{
			FSoftObjectPath Path;
			if (!ESQL::Assets::Parse(&Value, Path).IsSuccess()) return false;
			if (Soft) Soft->SetPropertyValue(Dest, FSoftObjectPtr(Path));
			else *static_cast<FSoftObjectPath*>(Dest) = Path;
			return true;
		}
		if (Value.Type == EESQLType::Null)
		{
			if (!Options.bNullUsesDefault) Error = TEXT("Unexpected NULL.");
			return Options.bNullUsesDefault;
		}
		const bool bText = Value.Type == EESQLType::Text;
		const bool bInteger = Value.Type == EESQLType::Integer;
		if (auto* Bool = CastField<FBoolProperty>(Field))
		{
			if (!bInteger || (Value.IntegerValue != 0 && Value.IntegerValue != 1)) return false;
			Bool->SetPropertyValue(Dest, Value.IntegerValue != 0);
			return true;
		}
		const auto* Enum = CastField<FEnumProperty>(Field);
		auto* Number = Enum ? Enum->GetUnderlyingProperty() : CastField<FNumericProperty>(Field);
		if (Number)
		{
			if (Number->IsFloatingPoint())
			{
				if (!bInteger && Value.Type != EESQLType::Real) return false;
				double Real = Value.RealValue;
				if (bInteger)
				{
					Real = Field->IsA<FFloatProperty>() ? static_cast<float>(Value.IntegerValue) : static_cast<double>(Value.IntegerValue);
					if (Real >= 9223372036854775808.0 || static_cast<int64>(Real) != Value.IntegerValue)
					{
						Error = TEXT("This floating-point property would round the integer.");
						return false;
					}
				}
				if (!FMath::IsFinite(Real) || (Field->IsA<FFloatProperty>() && FMath::Abs(Real) > MAX_flt)) return false;
				Number->SetFloatingPointPropertyValue(Dest, Real);
				return true;
			}
			const UEnum* Names = Enum ? Enum->GetEnum() : Number->GetIntPropertyEnum();
			int64 Integer = Value.IntegerValue;
			if (Names && bText)
			{
				int32 Index = INDEX_NONE;
				// A native enum has one name per value and can find it by hash. Blueprint enums also match authored names.
				if (Names->GetClass() == UEnum::StaticClass() && !Value.TextValue.Contains(TEXT("::")))
				{
					Index = Names->GetIndexByNameString(Value.TextValue);
					if (Index != INDEX_NONE && Names->GetNameStringByIndex(Index) != Value.TextValue) Index = INDEX_NONE;
				}
				for (int32 I = 0; Index == INDEX_NONE && I < Names->NumEnums(); ++I)
				{
					if (Names->GetAuthoredNameStringByIndex(I) == Value.TextValue || Names->GetNameStringByIndex(I) == Value.TextValue)
					{
						Index = I;
					}
				}
				if (Index == INDEX_NONE) return false;
				Integer = Names->GetValueByIndex(Index);
			}
			else if (!bInteger) return false;
			// Unreal's own range check accepts a negative number for uint64 and wraps it.
			if ((Names ? !Names->IsValidEnumValue(Integer) : Integer < 0 && Number->IsA<FUInt64Property>()) ||
				!Number->CanHoldValue(Integer)) return false;
			Number->SetIntPropertyValue(Dest, Integer);
			return true;
		}
		if (const auto* Array = CastField<FArrayProperty>(Field); Array && Value.Type == EESQLType::Blob)
		{
			if (!Array->Inner->IsA<FByteProperty>() || CastFieldChecked<FByteProperty>(Array->Inner)->Enum) return false;
			*static_cast<TArray<uint8>*>(Dest) = Value.BlobValue;
			return true;
		}
		if (!bText) return false;
		if (Field->IsA<FStrProperty>()) *static_cast<FString*>(Dest) = Value.TextValue;
		else if (Field->IsA<FTextProperty>()) return UESQLText::ReadSQLText(Value, *static_cast<FText*>(Dest));
		else if (Field->IsA<FNameProperty>() || (Struct && Struct->Struct == FGameplayTag::StaticStruct()))
		{
			if (Value.TextValue.Len() >= NAME_SIZE || Value.TextValue.Len() != FCString::Strlen(*Value.TextValue)) return false;
			const FName Name(*Value.TextValue);
			if (!Struct) *static_cast<FName*>(Dest) = Name;
			else
			{
				const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Name, false);
				if (!Tag.IsValid()) return false;
				*static_cast<FGameplayTag*>(Dest) = Tag;
			}
		}
		else
		{
			FEFJsonValue Json;
			if ((!Struct && !Field->IsA<FArrayProperty>() && !Field->IsA<FMapProperty>() && !Field->IsA<FSetProperty>()) ||
				!ESQL::IsShallow(Value.TextValue) || !UEFJsonLibrary::ParseJsonValue(Value.TextValue, Json)) return false;
			return DecodeJson(Field, Dest, Json.Value, Options, Error);
		}
		return true;
	}

	static TSharedPtr<FJsonValue> Tagged(const TCHAR* Kind, FString Value)
	{
		auto Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("$sql"), Kind);
		Object->SetStringField(TEXT("value"), MoveTemp(Value));
		return MakeShared<FJsonValueObject>(Object);
	}

	static TSharedPtr<FJsonValue> EncodeJson(FProperty* Field, const void* Source, const FESQLMappingOptions& Options, FString& Error)
	{
		// Hash iteration order depends on insertion history. Sort by the serialized key, case sensitively.
		auto* Map = CastField<FMapProperty>(Field);
		auto* Set = CastField<FSetProperty>(Field);
		if (Map || Set)
		{
			TArray<TPair<FString, TSharedPtr<FJsonValue>>> Sorted;
			if (Map)
			{
				FScriptMapHelper Helper(Map, Source);
				for (int32 I = 0; I < Helper.GetMaxIndex(); ++I)
				{
					if (!Helper.IsValidIndex(I)) continue;
					auto Key = EncodeJson(Map->KeyProp, Helper.GetKeyPtr(I), {}, Error);
					auto Item = EncodeJson(Map->ValueProp, Helper.GetValuePtr(I), Options, Error);
					if (!Key || !Item) return {};
					TArray<TSharedPtr<FJsonValue>> Pair{Key, Item};
					Sorted.Emplace(UEFJsonLibrary::JsonValueToString(FEFJsonValue(Key)), MakeShared<FJsonValueArray>(MoveTemp(Pair)));
				}
			}
			else
			{
				FScriptSetHelper Helper(Set, Source);
				for (int32 I = 0; I < Helper.GetMaxIndex(); ++I)
				{
					if (!Helper.IsValidIndex(I)) continue;
					auto Item = EncodeJson(Set->ElementProp, Helper.GetElementPtr(I), Options, Error);
					if (!Item) return {};
					Sorted.Emplace(UEFJsonLibrary::JsonValueToString(FEFJsonValue(Item)), Item);
				}
			}
			Sorted.Sort([](const auto& A, const auto& B){ return A.Key.Compare(B.Key, ESearchCase::CaseSensitive) < 0; });
			TArray<TSharedPtr<FJsonValue>> Items;
			for (int32 I = 0; I < Sorted.Num(); ++I)
			{
				if (Sorted[I].Key.IsEmpty() || (I > 0 && Sorted[I].Key.Equals(Sorted[I - 1].Key)))
				{
					Error = TEXT("Ambiguous serialized collection key.");
					return {};
				}
				Items.Add(MoveTemp(Sorted[I].Value));
			}
			return MakeShared<FJsonValueArray>(MoveTemp(Items));
		}
		if (const auto* Array = CastField<FArrayProperty>(Field))
		{
			FScriptArrayHelper Helper(Array, Source);
			TArray<TSharedPtr<FJsonValue>> Values;
			for (int32 I = 0; I < Helper.Num(); ++I)
			{
				auto Item = EncodeJson(Array->Inner, Helper.GetRawPtr(I), Options, Error);
				if (!Item) return {};
				Values.Add(MoveTemp(Item));
			}
			return MakeShared<FJsonValueArray>(MoveTemp(Values));
		}
		const auto* Struct = CastField<FStructProperty>(Field);
		if (IsJsonObject(Struct))
		{
			auto Object = MakeShared<FJsonObject>();
			if (!Visit(Struct->Struct, Options, Error, [&](FProperty* Member, const FString& Key, bool)
			{
				auto Item = EncodeJson(Member, Member->ContainerPtrToValuePtr<void>(Source), Children(Options, Member->GetAuthoredName()), Error);
				if (!Item) return false;
				Object->SetField(Key, MoveTemp(Item));
				return true;
			})) return {};
			return MakeShared<FJsonValueObject>(Object);
		}
		FESQLValue Cell;
		if (!Encode(Field, Source, Cell, Options, Error)) return {};
		switch (Cell.Type)
		{
			case EESQLType::Null: return MakeShared<FJsonValueNull>();
			case EESQLType::Text: return MakeShared<FJsonValueString>(Cell.TextValue);
			case EESQLType::Integer:
				if (Field->IsA<FBoolProperty>()) return MakeShared<FJsonValueBoolean>(Cell.IntegerValue != 0);
				if (Cell.IntegerValue < -9007199254740991LL || Cell.IntegerValue > 9007199254740991LL)
				{
					if (Struct) return Tagged(TEXT("integer"), LexToString(Cell.IntegerValue));
					return MakeShared<FJsonValueString>(LexToString(Cell.IntegerValue));
				}
				return MakeShared<FJsonValueNumber>(static_cast<double>(Cell.IntegerValue));
			case EESQLType::Real:
				if (!FMath::IsFinite(Cell.RealValue)) return {};
				if (Struct) return Tagged(TEXT("real"), FString::Printf(TEXT("%.17g"), Cell.RealValue));
				return MakeShared<FJsonValueNumber>(Cell.RealValue);
			case EESQLType::Blob:
				return Tagged(TEXT("blob"), Cell.BlobValue.IsEmpty() ? FString() : FBase64::Encode(Cell.BlobValue));
			default: return {};
		}
	}

	static bool Encode(FProperty* Field, const void* Source, FESQLValue& Value, const FESQLMappingOptions& Options, FString& Error)
	{
		const auto* Struct = CastField<FStructProperty>(Field);
		const auto* Soft = CastField<FSoftObjectProperty>(Field);
		const auto* Enum = CastField<FEnumProperty>(Field);
		auto* Number = Enum ? Enum->GetUnderlyingProperty() : CastField<FNumericProperty>(Field);
		const auto* Array = CastField<FArrayProperty>(Field);
		if (Struct && Struct->Struct == FESQLValue::StaticStruct()) Value = *static_cast<const FESQLValue*>(Source);
		else if (Soft || (Struct && IsPath(Struct->Struct)))
		{
			const auto Path = Soft ? Soft->GetPropertyValue(Source).ToSoftObjectPath() : *static_cast<const FSoftObjectPath*>(Source);
			Value = Path.IsNull() ? FESQLValue::Null() : FESQLValue::Text(Path.ToString());
			FSoftObjectPath Checked;
			return ESQL::Assets::Parse(&Value, Checked).IsSuccess();
		}
		else if (const auto* Bool = CastField<FBoolProperty>(Field)) Value = FESQLValue::Integer(Bool->GetPropertyValue(Source));
		else if (Number)
		{
			if (Number->IsFloatingPoint())
			{
				const double Real = Number->GetFloatingPointPropertyValue(Source);
				if (!FMath::IsFinite(Real)) return false;
				Value = FESQLValue::Real(Real);
			}
			else
			{
				if (Number->IsA<FUInt64Property>() && Number->GetUnsignedIntPropertyValue(Source) > MAX_int64) return false;
				const int64 Integer = Number->GetSignedIntPropertyValue(Source);
				const UEnum* Names = Enum ? Enum->GetEnum() : Number->GetIntPropertyEnum();
				if (Names && !Names->IsValidEnumValue(Integer)) return false;
				Value = Names ? FESQLValue::Text(Names->GetAuthoredNameStringByValue(Integer)) : FESQLValue::Integer(Integer);
			}
		}
		else if (Field->IsA<FStrProperty>()) Value = FESQLValue::Text(*static_cast<const FString*>(Source));
		else if (Field->IsA<FNameProperty>()) Value = FESQLValue::Text(static_cast<const FName*>(Source)->ToString());
		else if (Field->IsA<FTextProperty>()) Value = UESQLText::SerializeSQLText(*static_cast<const FText*>(Source));
		else if (Struct && Struct->Struct == FGameplayTag::StaticStruct())
		{
			const auto& Tag = *static_cast<const FGameplayTag*>(Source);
			if (!Tag.IsValid()) return false;
			Value = FESQLValue::Text(Tag.ToString());
		}
		else if (Array && Array->Inner->IsA<FByteProperty>() && !CastFieldChecked<FByteProperty>(Array->Inner)->Enum)
		{
			Value = FESQLValue::Blob(*static_cast<const TArray<uint8>*>(Source));
		}
		else if (Array || Struct || Field->IsA<FMapProperty>() || Field->IsA<FSetProperty>())
		{
			auto Json = EncodeJson(Field, Source, Options, Error);
			if (!Json) return false;
			Value = FESQLValue::Text(UEFJsonLibrary::JsonValueToString(FEFJsonValue(Json)));
			return !Value.TextValue.IsEmpty();
		}
		else return false;
		return true;
	}

	template<typename Visitor>
	static bool VisitRow(const FESQLRecord& Row, const UScriptStruct* Type, FString& Error, const FESQLMappingOptions& Options, Visitor Apply)
	{
		if (!ValidateNested(Type, Options, Error)) return false;
		if ((!Row.PinIds.IsEmpty() && Row.PinIds.Num() != Row.Values.Num()) ||
			(!Row.Columns.IsEmpty() && Row.Columns.Num() != Row.Values.Num()))
		{
			Error = TEXT("SQL record names and values differ in length.");
			return false;
		}
		TSet<int32> Used;
		return Visit(Type, Options, Error, [&](FProperty* Field, const FString& Key, bool bExplicit)
		{
			int32 Index = INDEX_NONE;
			const FString Authored = Field->GetAuthoredName();
			for (const auto* Names : { &Row.PinIds, &Row.Columns })
			{
				for (int32 I = 0; I < Names->Num(); ++I)
				{
					const FString& Name = (*Names)[I];
					if (bExplicit ? !Name.Equals(Key) : (Name != Key && Name != Authored)) continue;
					if (Index != INDEX_NONE || Used.Contains(I))
					{
						Error = TEXT("Ambiguous SQL field.");
						return false;
					}
					Index = I;
				}
				if (Index != INDEX_NONE || (bExplicit && !Row.PinIds.IsEmpty())) break;
			}
			if (Index == INDEX_NONE)
			{
				if (Options.bAllowMissing && !bExplicit) return true;
				Error = TEXT("Missing SQL field.");
				return false;
			}
			Used.Add(Index);
			return Apply(Field, Index);
		});
	}

	static bool Populate(const FESQLRecord& Row, const UScriptStruct* Type, void* Dest, FString& Error, const FESQLMappingOptions& Options)
	{
		return VisitRow(Row, Type, Error, Options, [&](FProperty* Field, int32 Index)
		{
			return Decode(Field, Field->ContainerPtrToValuePtr<void>(Dest), Row.Values[Index], Children(Options, Field->GetAuthoredName()), Error);
		});
	}

	static bool SameNames(const TArray<FString>& A, const TArray<FString>& B)
	{
		if (A.Num() != B.Num()) return false;
		for (int32 I = 0; I < A.Num(); ++I)
			if (!A[I].Equals(B[I], ESearchCase::CaseSensitive)) return false;
		return true;
	}

	// Every record of one result carries the same names. Resolve them for the first row and only convert values after that.
	static bool ReadRows(TConstArrayView<FESQLRecord> Rows, const UScriptStruct* Type, TFunctionRef<void*(int32)> Slot,
		FString& Error, const FESQLMappingOptions& Options)
	{
		struct FBinding { FProperty* Field; int32 Index; FESQLMappingOptions Options; };
		TArray<FBinding> Plan;
		const FESQLRecord* Model = nullptr;
		for (int32 I = 0; I < Rows.Num(); ++I)
		{
			const FESQLRecord& Row = Rows[I];
			void* Dest = Slot(I);
			bool bRead = true;
			if (!Model || Model->Values.Num() != Row.Values.Num() || !SameNames(Model->PinIds, Row.PinIds) || !SameNames(Model->Columns, Row.Columns))
			{
				Plan.Reset();
				Model = &Row;
				bRead = VisitRow(Row, Type, Error, Options, [&](FProperty* Field, int32 Index)
				{
					Plan.Add({Field, Index, Children(Options, Field->GetAuthoredName())});
					return true;
				});
			}
			for (int32 F = 0; bRead && F < Plan.Num(); ++F)
				bRead = Decode(Plan[F].Field, Plan[F].Field->ContainerPtrToValuePtr<void>(Dest), Row.Values[Plan[F].Index], Plan[F].Options, Error);
			if (bRead) continue;
			// Read this row by name again to report the first field that failed.
			Error.Reset();
			Populate(Row, Type, Dest, Error, Options);
			Error = FString::Printf(TEXT("Row %d: %s"), I, *Error);
			return false;
		}
		return true;
	}

	static bool Compatible(const FProperty* Field, const FDeclaredField& Decl, const FESQLMappingOptions& Options)
	{
		const auto* Struct = CastField<FStructProperty>(Field);
		if (Struct && Struct->Struct == FESQLValue::StaticStruct()) return true;
		if (Field->IsA<FSoftObjectProperty>() || (Struct && IsPath(Struct->Struct))) return Decl.Type == TEXT("text");
		if (!Decl.bInput && Decl.bNullable && !Options.bNullUsesDefault) return false;
		const auto* Number = CastField<FNumericProperty>(Field);
		const bool bEnum = Field->IsA<FEnumProperty>() || (Number && Number->GetIntPropertyEnum());
		const auto* Array = CastField<FArrayProperty>(Field);
		const bool bBytes = Array && Array->Inner->IsA<FByteProperty>() && !CastFieldChecked<FByteProperty>(Array->Inner)->Enum;
		if (Decl.Type == TEXT("bytes")) return bBytes;
		if (Decl.Type == TEXT("text"))
			return Field->IsA<FStrProperty>() || Field->IsA<FNameProperty>() || Field->IsA<FTextProperty>() || bEnum ||
				Struct || (Array && (!bBytes || !Decl.bInput)) || Field->IsA<FSetProperty>() || Field->IsA<FMapProperty>();
		if (Decl.Type == TEXT("double")) return Number && Number->IsFloatingPoint();
		return bEnum ? !Decl.bInput : Field->IsA<FBoolProperty>() || (Number && (!Decl.bInput || !Number->IsFloatingPoint()));
	}
}

bool UESQLMapping::CheckContract(const ESQL::FDeclaredContract& Shape, const UScriptStruct* Type, bool bInputs,
	const FESQLMappingOptions& Options, FString& Error)
{
	Error.Reset();
	if (!Type)
	{
		Error = TEXT("Expected a mapped SQL struct.");
		return false;
	}
	if (bInputs)
	{
		TSet<FString> Bound;
		if (!ESQL::Mapping::ValidateNested(Type, Options, Error) ||
			!ESQL::Mapping::Visit(Type, Options, Error, [&](FProperty* Field, const FString& Key, bool)
			{
				Bound.Add(Key);
				const auto* Decl = Shape.Fields.FindByPredicate([&](const auto& Item){ return Item.bInput && Item.Name.Equals(Key); });
				return Decl && ESQL::Mapping::Compatible(Field, *Decl, Options);
			})) return false;
		for (const auto& Decl : Shape.Fields)
			if (Decl.bInput && !Decl.Default && !Bound.Contains(Decl.Name))
			{
				Error = TEXT("Missing SQL parameter ") + Decl.Name;
				return false;
			}
		return true;
	}
	FESQLRecord Row;
	TArray<const ESQL::FDeclaredField*> Fields;
	for (const auto& Decl : Shape.Fields)
	{
		if (Decl.bInput) continue;
		Row.PinIds.Add(Decl.Id);
		Row.Columns.Add(Decl.Name);
		Row.Values.AddDefaulted();
		Fields.Add(&Decl);
	}
	return ESQL::Mapping::VisitRow(Row, Type, Error, Options, [&](FProperty* Field, int32 Index)
	{
		return ESQL::Mapping::Compatible(Field, *Fields[Index], Options);
	});
}

bool UESQLMapping::FromMetadata(const UScriptStruct* Type, FESQLMappingOptions& Options, FString& Error)
{
#if WITH_EDITOR
	Error.Reset();
	if (!Type)
	{
		Error = TEXT("Connect a struct input.");
		return false;
	}
	FESQLMappingOptions Captured;
	TSet<const UScriptStruct*> Visiting;
	TFunction<void(const UScriptStruct*, const FString&)> Capture;
	Capture = [&](const UScriptStruct* Current, const FString& Prefix)
	{
		if (Visiting.Contains(Current)) return;
		Visiting.Add(Current);
		for (TFieldIterator<FProperty> It(Current); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated | CPF_EditorOnly)) continue;
			const FString Path = Prefix + It->GetAuthoredName();
			if (It->HasMetaData(TEXT("ESQLField")))
				(Prefix.IsEmpty() ? Captured.Overrides : Captured.NestedOverrides).Add(Path, It->GetMetaData(TEXT("ESQLField")));
			if (const auto* Struct = ESQL::Mapping::NestedStruct(*It)) Capture(Struct->Struct, Path + TEXT("."));
		}
		Visiting.Remove(Current);
	};
	Capture(Type, {});
	if (!ESQL::Mapping::ValidateNested(Type, Captured, Error)) return false;
	if (!ESQL::Mapping::Visit(Type, Captured, Error, [](FProperty*, const FString&, bool) { return true; })) return false;
	Options = MoveTemp(Captured);
	return true;
#else
	Error = TEXT("Capture ESQLField metadata in the editor and save the options for runtime.");
	return false;
#endif
}

DEFINE_FUNCTION(UESQLMapping::execCaptureSQLMappingMetadata)
{
	Stack.MostRecentProperty = nullptr;
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FStructProperty>(nullptr);
	const auto* Field = CastField<FStructProperty>(Stack.MostRecentProperty);
	P_GET_STRUCT_REF(FESQLMappingOptions, Options);
	P_GET_PROPERTY_REF(FStrProperty, Error);
	P_FINISH;
	P_NATIVE_BEGIN;
	*static_cast<bool*>(RESULT_PARAM) = FromMetadata(Field ? Field->Struct.Get() : nullptr, Options, Error);
	P_NATIVE_END;
}

bool UESQLMapping::ReadRecord(const FESQLRecord& Row, const UScriptStruct* Type, void* Destination, FString& Error, const FESQLMappingOptions& Options)
{
	Error.Reset();
	if (!Type || !Destination)
	{
		Error = TEXT("Connect a struct output.");
		return false;
	}
	FStructOnScope Staged(Type);
	if (!ESQL::Mapping::Populate(Row, Type, Staged.GetStructMemory(), Error, Options)) return false;
	Type->CopyScriptStruct(Destination, Staged.GetStructMemory());
	return true;
}

bool UESQLMapping::ReadRecords(TConstArrayView<FESQLRecord> Rows, const UScriptStruct* Type, TFunctionRef<void*(int32)> Slot,
	FString& Error, const FESQLMappingOptions& Options)
{
	Error.Reset();
	return ESQL::Mapping::ReadRows(Rows, Type, Slot, Error, Options);
}

bool UESQLMapping::BindRecord(const UScriptStruct* Type, const void* Source, TMap<FString, FESQLValue>& Inputs, FString& Error, const FESQLMappingOptions& Options)
{
	Error.Reset();
	if (!Type || !Source)
	{
		Error = TEXT("Connect a struct input.");
		return false;
	}
	if (!ESQL::Mapping::ValidateNested(Type, Options, Error)) return false;
	TMap<FString, FESQLValue> Staged;
	if (!ESQL::Mapping::Visit(Type, Options, Error, [&](FProperty* Field, const FString& Key, bool)
	{
		return ESQL::Mapping::Encode(Field, Field->ContainerPtrToValuePtr<void>(Source), Staged.Add(Key),
			ESQL::Mapping::Children(Options, Field->GetAuthoredName()), Error);
	})) return false;
	Inputs = MoveTemp(Staged);
	return true;
}

DEFINE_FUNCTION(UESQLMapping::execMapSQLRow)
{
	P_GET_STRUCT_REF(FESQLRecord, Row);
	P_GET_STRUCT_REF(FESQLMappingOptions, Options);
	Stack.MostRecentProperty = nullptr;
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FStructProperty>(nullptr);
	const auto* Field = CastField<FStructProperty>(Stack.MostRecentProperty);
	void* Data = Stack.MostRecentPropertyAddress;
	P_GET_PROPERTY_REF(FStrProperty, Error);
	P_FINISH;
	P_NATIVE_BEGIN;
	*static_cast<bool*>(RESULT_PARAM) = ReadRecord(Row, Field ? Field->Struct.Get() : nullptr, Data, Error, Options);
	P_NATIVE_END;
}

DEFINE_FUNCTION(UESQLMapping::execMapSQLRows)
{
	P_GET_TARRAY_REF(FESQLRecord, Rows);
	P_GET_STRUCT_REF(FESQLMappingOptions, Options);
	Stack.MostRecentProperty = nullptr;
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FArrayProperty>(nullptr);
	const auto* Array = CastField<FArrayProperty>(Stack.MostRecentProperty);
	const auto* Inner = Array ? CastField<FStructProperty>(Array->Inner) : nullptr;
	void* Data = Stack.MostRecentPropertyAddress;
	P_GET_PROPERTY_REF(FStrProperty, Error);
	P_FINISH;
	P_NATIVE_BEGIN;
	bool& Success = *static_cast<bool*>(RESULT_PARAM);
	Success = false;
	Error.Reset();
	if (!Inner || !Data) Error = TEXT("Connect an array of structs.");
	else
	{
		FScriptArray Memory;
		FScriptArrayHelper Staged(Array, &Memory);
		Staged.AddValues(Rows.Num());
		Success = ReadRecords(Rows, Inner->Struct, [&](int32 I){ return Staged.GetRawPtr(I); }, Error, Options);
		if (Success) FScriptArrayHelper(Array, Data).MoveAssign(&Memory);
		else Staged.EmptyValues();
	}
	P_NATIVE_END;
}

DEFINE_FUNCTION(UESQLMapping::execBindSQLStruct)
{
	Stack.MostRecentProperty = nullptr;
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FStructProperty>(nullptr);
	const auto* Field = CastField<FStructProperty>(Stack.MostRecentProperty);
	const void* Data = Stack.MostRecentPropertyAddress;
	P_GET_STRUCT_REF(FESQLMappingOptions, Options);
	P_GET_TMAP_REF(FString, FESQLValue, Inputs);
	P_GET_PROPERTY_REF(FStrProperty, Error);
	P_FINISH;
	P_NATIVE_BEGIN;
	*static_cast<bool*>(RESULT_PARAM) = BindRecord(Field ? Field->Struct.Get() : nullptr, Data, Inputs, Error, Options);
	P_NATIVE_END;
}
