// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBCodecs.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EFBChecks.h"
#include "EFBJwtDecode.h"
#include "EFBLog.h"
#include "GameplayTagContainer.h"
#include "Misc/Base64.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"
#include <limits>

namespace EFBCodecsPrivate
{
	constexpr int64 MaxSafeJsInteger = 9007199254740991LL;  // 2^53 - 1
	constexpr int64 MinSafeJsInteger = -9007199254740991LL;

	FString ApplyFieldNaming(const FString& AuthoredName, EEFBFieldNaming Naming)
	{
		if (Naming == EEFBFieldNaming::CamelCase && !AuthoredName.IsEmpty() && FChar::IsUpper(AuthoredName[0]))
		{
			FString Copy = AuthoredName;
			Copy[0] = FChar::ToLower(Copy[0]);
			return Copy;
		}
		return AuthoredName;
	}

	bool DecodeBase64Flexible(const FString& Input, TArray<uint8>& OutBytes)
	{
		FString Standard = Input.TrimStartAndEnd();
		Standard.ReplaceInline(TEXT("-"), TEXT("+"));
		Standard.ReplaceInline(TEXT("_"), TEXT("/"));
		const int32 Rem = Standard.Len() % 4;
		if (Rem == 1)
		{
			return false;
		}
		if (Rem == 2) Standard += TEXT("==");
		else if (Rem == 3) Standard += TEXT("=");
		return FBase64::Decode(Standard, OutBytes);
	}

	const TCHAR* FilterOpToFirestore(EEFBFilterOp Op)
	{
		switch (Op)
		{
		case EEFBFilterOp::Equal:              return TEXT("EQUAL");
		case EEFBFilterOp::NotEqual:           return TEXT("NOT_EQUAL");
		case EEFBFilterOp::LessThan:           return TEXT("LESS_THAN");
		case EEFBFilterOp::LessThanOrEqual:    return TEXT("LESS_THAN_OR_EQUAL");
		case EEFBFilterOp::GreaterThan:        return TEXT("GREATER_THAN");
		case EEFBFilterOp::GreaterThanOrEqual: return TEXT("GREATER_THAN_OR_EQUAL");
		case EEFBFilterOp::ArrayContains:      return TEXT("ARRAY_CONTAINS");
		case EEFBFilterOp::ArrayContainsAny:   return TEXT("ARRAY_CONTAINS_ANY");
		case EEFBFilterOp::In:                 return TEXT("IN");
		case EEFBFilterOp::NotIn:              return TEXT("NOT_IN");
		default:                               return TEXT("EQUAL");
		}
	}

	TSharedRef<FJsonObject> MakeFieldReferenceJson(const FString& RawFieldPath)
	{
		const TSharedRef<FJsonObject> Ref = MakeShared<FJsonObject>();
		if (RawFieldPath == TEXT("__name__"))
		{
			Ref->SetStringField(TEXT("fieldPath"), TEXT("__name__"));
			return Ref;
		}
		FString Formatted, Err;
		Ref->SetStringField(TEXT("fieldPath"), EFBChecks::ParseAndFormatFieldPath(RawFieldPath, Formatted, Err) ? Formatted : RawFieldPath);
		return Ref;
	}

	TSharedRef<FJsonObject> FilterToFirestoreJson(const FEFBFilter& Filter)
	{
		const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		if (Filter.IsComposite())
		{
			const TSharedRef<FJsonObject> Comp = MakeShared<FJsonObject>();
			Comp->SetStringField(TEXT("op"), Filter.GetCompositeOp() == EEFBCompositeOp::Or ? TEXT("OR") : TEXT("AND"));
			TArray<TSharedPtr<FJsonValue>> ChildArr;
			for (const FEFBFilter& Child : Filter.GetChildren())
			{
				if (Child.IsValid())
				{
					ChildArr.Add(MakeShared<FJsonValueObject>(FilterToFirestoreJson(Child)));
				}
			}
			Comp->SetArrayField(TEXT("filters"), ChildArr);
			Obj->SetObjectField(TEXT("compositeFilter"), Comp);
		}
		else
		{
			const FEFBValue& Val = Filter.GetFieldValue();
			const EEFBFilterOp Op = Filter.GetFieldOp();
			const bool bIsNullVal = Val.IsNull();
			const bool bIsNaNVal = Val.IsDouble() && FMath::IsNaN(Val.AsDouble());

			if ((Op == EEFBFilterOp::Equal || Op == EEFBFilterOp::NotEqual) && (bIsNullVal || bIsNaNVal))
			{
				const TSharedRef<FJsonObject> Unary = MakeShared<FJsonObject>();
				Unary->SetObjectField(TEXT("field"), MakeFieldReferenceJson(Filter.GetFieldPath()));
				if (bIsNullVal)
				{
					Unary->SetStringField(TEXT("op"), Op == EEFBFilterOp::Equal ? TEXT("IS_NULL") : TEXT("IS_NOT_NULL"));
				}
				else
				{
					Unary->SetStringField(TEXT("op"), Op == EEFBFilterOp::Equal ? TEXT("IS_NAN") : TEXT("IS_NOT_NAN"));
				}
				Obj->SetObjectField(TEXT("unaryFilter"), Unary);
			}
			else
			{
				const TSharedRef<FJsonObject> FieldFilter = MakeShared<FJsonObject>();
				FieldFilter->SetObjectField(TEXT("field"), MakeFieldReferenceJson(Filter.GetFieldPath()));
				FieldFilter->SetStringField(TEXT("op"), FilterOpToFirestore(Op));
				FieldFilter->SetObjectField(TEXT("value"), EFBCodecs::ValueToFirestoreJson(Val));
				Obj->SetObjectField(TEXT("fieldFilter"), FieldFilter);
			}
		}
		return Obj;
	}

	FEFBError PropertyToValue(const FProperty* Property, const void* ValuePtr, FEFBValue& OutValue, EEFBFieldNaming Naming)
	{
		if (const FBoolProperty* BoolProp = CastField<FBoolProperty>(Property))
		{
			OutValue = FEFBValue::MakeBool(BoolProp->GetPropertyValue(ValuePtr));
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Property))
		{
			const UEnum* Enum = EnumProp->GetEnum();
			const int64 IntVal = EnumProp->GetUnderlyingProperty()->GetSignedIntPropertyValue(ValuePtr);
			OutValue = FEFBValue::MakeString(Enum ? Enum->GetAuthoredNameStringByValue(IntVal) : LexToString(IntVal));
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FByteProperty* ByteProp = CastField<FByteProperty>(Property))
		{
			const uint8 Val = ByteProp->GetPropertyValue(ValuePtr);
			if (const UEnum* Enum = ByteProp->Enum)
			{
				OutValue = FEFBValue::MakeString(Enum->GetAuthoredNameStringByValue(Val));
			}
			else
			{
				OutValue = FEFBValue::MakeInt64(static_cast<int64>(Val));
			}
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FNumericProperty* NumProp = CastField<FNumericProperty>(Property))
		{
			if (NumProp->IsFloatingPoint())
			{
				OutValue = FEFBValue::MakeDouble(NumProp->GetFloatingPointPropertyValue(ValuePtr));
			}
			else if (NumProp->IsInteger())
			{
				if (CastField<FUInt64Property>(Property))
				{
					OutValue = FEFBValue::MakeInt64(static_cast<int64>(NumProp->GetUnsignedIntPropertyValue(ValuePtr)));
				}
				else
				{
					OutValue = FEFBValue::MakeInt64(NumProp->GetSignedIntPropertyValue(ValuePtr));
				}
			}
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FStrProperty* StrProp = CastField<FStrProperty>(Property))
		{
			OutValue = FEFBValue::MakeString(StrProp->GetPropertyValue(ValuePtr));
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FNameProperty* NameProp = CastField<FNameProperty>(Property))
		{
			const FName Val = NameProp->GetPropertyValue(ValuePtr);
			OutValue = FEFBValue::MakeString(Val.IsNone() ? FString() : Val.ToString());
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FTextProperty* TextProp = CastField<FTextProperty>(Property))
		{
			OutValue = FEFBValue::MakeString(TextProp->GetPropertyValue(ValuePtr).ToString());
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (CastField<FObjectPropertyBase>(Property) || CastField<FInterfaceProperty>(Property))
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore,
				FString::Printf(TEXT("USTRUCT field '%s' is an object pointer, which cannot be stored in Firestore (§6.1)."), *Property->GetAuthoredName()));
		}
		if (const FStructProperty* StructProp = CastField<FStructProperty>(Property))
		{
			if (StructProp->Struct == TBaseStructure<FDateTime>::Get())
			{
				const FDateTime* Dt = static_cast<const FDateTime*>(ValuePtr);
				OutValue = FEFBValue::MakeDateTime(*Dt);
				return FEFBError::Ok(EEFBService::Firestore);
			}
			if (StructProp->Struct == FGameplayTag::StaticStruct())
			{
				const FGameplayTag* Tag = static_cast<const FGameplayTag*>(ValuePtr);
				OutValue = FEFBValue::MakeString(Tag->IsValid() ? Tag->ToString() : FString());
				return FEFBError::Ok(EEFBService::Firestore);
			}
			if (StructProp->Struct == FEFBTimestamp::StaticStruct())
			{
				OutValue = FEFBValue::MakeTimestamp(*static_cast<const FEFBTimestamp*>(ValuePtr));
				return FEFBError::Ok(EEFBService::Firestore);
			}
			if (StructProp->Struct == FEFBGeoPoint::StaticStruct())
			{
				OutValue = FEFBValue::MakeGeoPoint(*static_cast<const FEFBGeoPoint*>(ValuePtr));
				return FEFBError::Ok(EEFBService::Firestore);
			}
			if (StructProp->Struct == FEFBValue::StaticStruct())
			{
				OutValue = *static_cast<const FEFBValue*>(ValuePtr);
				return FEFBError::Ok(EEFBService::Firestore);
			}
			TMap<FString, FEFBValue> Nested;
			const FEFBError NestedErr = EFBCodecs::StructToFieldMap(StructProp->Struct, ValuePtr, Nested, Naming);
			if (!NestedErr.IsOk())
			{
				return NestedErr;
			}
			OutValue = FEFBValue::MakeMap(MoveTemp(Nested));
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Property))
		{
			FScriptArrayHelper Helper(ArrayProp, ValuePtr);
			if (CastField<FByteProperty>(ArrayProp->Inner) && !CastField<FByteProperty>(ArrayProp->Inner)->Enum)
			{
				TArray<uint8> Bytes;
				if (Helper.Num() > 0)
				{
					Bytes.Append(Helper.GetRawPtr(0), Helper.Num());
				}
				OutValue = FEFBValue::MakeBytes(MoveTemp(Bytes));
				return FEFBError::Ok(EEFBService::Firestore);
			}
			TArray<FEFBValue> Items;
			Items.Reserve(Helper.Num());
			for (int32 Index = 0; Index < Helper.Num(); ++Index)
			{
				FEFBValue Elem;
				const FEFBError ElemErr = PropertyToValue(ArrayProp->Inner, Helper.GetRawPtr(Index), Elem, Naming);
				if (!ElemErr.IsOk())
				{
					return ElemErr;
				}
				Items.Add(MoveTemp(Elem));
			}
			OutValue = FEFBValue::MakeArray(MoveTemp(Items));
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FSetProperty* SetProp = CastField<FSetProperty>(Property))
		{
			FScriptSetHelper Helper(SetProp, ValuePtr);
			TArray<FEFBValue> Items;
			for (int32 Index = 0; Index < Helper.GetMaxIndex(); ++Index)
			{
				if (!Helper.IsValidIndex(Index)) continue;
				FEFBValue Elem;
				const FEFBError ElemErr = PropertyToValue(SetProp->ElementProp, Helper.GetElementPtr(Index), Elem, Naming);
				if (!ElemErr.IsOk())
				{
					return ElemErr;
				}
				Items.Add(MoveTemp(Elem));
			}
			OutValue = FEFBValue::MakeArray(MoveTemp(Items));
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FMapProperty* MapProp = CastField<FMapProperty>(Property))
		{
			// TMap keys limited to strings, names, integers and enums (§6.1).
			const FProperty* KeyProp = MapProp->KeyProp;
			const bool bKeySupported = CastField<FStrProperty>(KeyProp)
				|| CastField<FNameProperty>(KeyProp)
				|| CastField<FEnumProperty>(KeyProp)
				|| (CastField<FNumericProperty>(KeyProp) && CastField<FNumericProperty>(KeyProp)->IsInteger());
			if (!bKeySupported)
			{
				return FEFBError::InvalidArgument(EEFBService::Firestore,
					FString::Printf(TEXT("USTRUCT TMap '%s' has unsupported key type (only string, name, integer and enum keys are supported)."), *Property->GetAuthoredName()));
			}

			FScriptMapHelper Helper(MapProp, ValuePtr);
			TMap<FString, FEFBValue> MapFields;
			for (int32 Index = 0; Index < Helper.GetMaxIndex(); ++Index)
			{
				if (!Helper.IsValidIndex(Index)) continue;
				FEFBValue KeyVal;
				const FEFBError KeyErr = PropertyToValue(KeyProp, Helper.GetKeyPtr(Index), KeyVal, Naming);
				if (!KeyErr.IsOk())
				{
					return KeyErr;
				}
				FString KeyStr = KeyVal.IsInteger() ? LexToString(KeyVal.AsInt64()) : KeyVal.AsString();
				FEFBValue EntryVal;
				const FEFBError ValErr = PropertyToValue(MapProp->ValueProp, Helper.GetValuePtr(Index), EntryVal, Naming);
				if (!ValErr.IsOk())
				{
					return ValErr;
				}
				MapFields.Add(MoveTemp(KeyStr), MoveTemp(EntryVal));
			}
			OutValue = FEFBValue::MakeMap(MoveTemp(MapFields));
			return FEFBError::Ok(EEFBService::Firestore);
		}

		return FEFBError::InvalidArgument(EEFBService::Firestore,
			FString::Printf(TEXT("Unsupported property type for field '%s'."), *Property->GetAuthoredName()));
	}

	bool ParseEnumAuthoredName(const UEnum* Enum, const FString& Name, int64& OutValue)
	{
		if (!Enum)
		{
			return false;
		}
		const int32 NumValues = Enum->ContainsExistingMax() ? (Enum->NumEnums() - 1) : Enum->NumEnums();
		for (int32 Index = 0; Index < NumValues; ++Index)
		{
			if (Enum->GetAuthoredNameStringByIndex(Index).Equals(Name, ESearchCase::IgnoreCase)
				|| Enum->GetNameStringByIndex(Index).Equals(Name, ESearchCase::IgnoreCase))
			{
				OutValue = Enum->GetValueByIndex(Index);
				return true;
			}
		}
		return false;
	}

	FEFBError ValueToProperty(const FEFBValue& Value, const FProperty* Property, void* ValuePtr)
	{
		if (Value.IsNull())
		{
			return FEFBError::Ok(EEFBService::Firestore);
		}

		if (const FBoolProperty* BoolProp = CastField<FBoolProperty>(Property))
		{
			if (Value.IsBool())
			{
				BoolProp->SetPropertyValue(ValuePtr, Value.AsBool());
			}
			else if (Value.IsInteger())
			{
				BoolProp->SetPropertyValue(ValuePtr, Value.AsInt64() != 0);
			}
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Property))
		{
			const UEnum* Enum = EnumProp->GetEnum();
			int64 EnumVal = 0;
			if (Value.IsString())
			{
				if (!ParseEnumAuthoredName(Enum, Value.AsString(), EnumVal))
				{
					return FEFBError::InvalidArgument(EEFBService::Firestore,
						FString::Printf(TEXT("Unknown enum value '%s' for field '%s'."), *Value.AsString(), *Property->GetAuthoredName()));
				}
			}
			else if (Value.IsInteger())
			{
				EnumVal = Value.AsInt64();
			}
			else
			{
				return FEFBError::InvalidArgument(EEFBService::Firestore,
					FString::Printf(TEXT("Invalid enum value type for field '%s'."), *Property->GetAuthoredName()));
			}
			EnumProp->GetUnderlyingProperty()->SetIntPropertyValue(ValuePtr, EnumVal);
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FByteProperty* ByteProp = CastField<FByteProperty>(Property))
		{
			if (const UEnum* Enum = ByteProp->Enum)
			{
				int64 EnumVal = 0;
				if (Value.IsString())
				{
					if (!ParseEnumAuthoredName(Enum, Value.AsString(), EnumVal))
					{
						return FEFBError::InvalidArgument(EEFBService::Firestore,
							FString::Printf(TEXT("Unknown enum value '%s' for field '%s'."), *Value.AsString(), *Property->GetAuthoredName()));
					}
					ByteProp->SetPropertyValue(ValuePtr, static_cast<uint8>(EnumVal));
					return FEFBError::Ok(EEFBService::Firestore);
				}
				if (Value.IsInteger())
				{
					ByteProp->SetPropertyValue(ValuePtr, static_cast<uint8>(Value.AsInt64()));
					return FEFBError::Ok(EEFBService::Firestore);
				}
				return FEFBError::InvalidArgument(EEFBService::Firestore,
					FString::Printf(TEXT("Invalid enum value type for field '%s'."), *Property->GetAuthoredName()));
			}
			if (Value.IsNumber())
			{
				ByteProp->SetPropertyValue(ValuePtr, static_cast<uint8>(Value.AsInt64()));
			}
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FNumericProperty* NumProp = CastField<FNumericProperty>(Property))
		{
			if (!Value.IsNumber())
			{
				return FEFBError::Ok(EEFBService::Firestore);
			}
			if (NumProp->IsFloatingPoint())
			{
				NumProp->SetFloatingPointPropertyValue(ValuePtr, Value.AsDouble());
			}
			else if (NumProp->IsInteger())
			{
				if (CastField<FUInt64Property>(Property))
				{
					NumProp->SetIntPropertyValue(ValuePtr, static_cast<uint64>(Value.AsInt64()));
				}
				else
				{
					NumProp->SetIntPropertyValue(ValuePtr, Value.AsInt64());
				}
			}
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FStrProperty* StrProp = CastField<FStrProperty>(Property))
		{
			StrProp->SetPropertyValue(ValuePtr, Value.AsString());
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FNameProperty* NameProp = CastField<FNameProperty>(Property))
		{
			const FString Str = Value.AsString();
			NameProp->SetPropertyValue(ValuePtr, Str.IsEmpty() ? NAME_None : FName(*Str));
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FTextProperty* TextProp = CastField<FTextProperty>(Property))
		{
			TextProp->SetPropertyValue(ValuePtr, FText::FromString(Value.AsString()));
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (CastField<FObjectPropertyBase>(Property) || CastField<FInterfaceProperty>(Property))
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore,
				FString::Printf(TEXT("Cannot populate object pointer field '%s' from Firestore."), *Property->GetAuthoredName()));
		}
		if (const FStructProperty* StructProp = CastField<FStructProperty>(Property))
		{
			if (StructProp->Struct == TBaseStructure<FDateTime>::Get())
			{
				FDateTime* OutDt = static_cast<FDateTime*>(ValuePtr);
				if (Value.IsTimestamp())
				{
					*OutDt = Value.AsTimestamp().ToDateTime();
				}
				else if (Value.IsString())
				{
					FEFBTimestamp Ts;
					if (FEFBTimestamp::FromRfc3339(Value.AsString(), Ts))
					{
						*OutDt = Ts.ToDateTime();
					}
				}
				return FEFBError::Ok(EEFBService::Firestore);
			}
			if (StructProp->Struct == FGameplayTag::StaticStruct())
			{
				FGameplayTag* Tag = static_cast<FGameplayTag*>(ValuePtr);
				const FString TagStr = Value.AsString();
				*Tag = TagStr.IsEmpty() ? FGameplayTag() : FGameplayTag::RequestGameplayTag(FName(*TagStr), false);
				return FEFBError::Ok(EEFBService::Firestore);
			}
			if (StructProp->Struct == FEFBTimestamp::StaticStruct())
			{
				*static_cast<FEFBTimestamp*>(ValuePtr) = Value.AsTimestamp();
				return FEFBError::Ok(EEFBService::Firestore);
			}
			if (StructProp->Struct == FEFBGeoPoint::StaticStruct())
			{
				*static_cast<FEFBGeoPoint*>(ValuePtr) = Value.AsGeoPoint();
				return FEFBError::Ok(EEFBService::Firestore);
			}
			if (StructProp->Struct == FEFBValue::StaticStruct())
			{
				*static_cast<FEFBValue*>(ValuePtr) = Value;
				return FEFBError::Ok(EEFBService::Firestore);
			}
			if (Value.IsMap())
			{
				return EFBCodecs::FieldMapToStruct(Value.AsMap(), StructProp->Struct, ValuePtr);
			}
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Property))
		{
			FScriptArrayHelper Helper(ArrayProp, ValuePtr);
			if (Value.IsBytes() && CastField<FByteProperty>(ArrayProp->Inner) && !CastField<FByteProperty>(ArrayProp->Inner)->Enum)
			{
				const TArray<uint8>& Bytes = Value.AsBytes();
				Helper.Resize(Bytes.Num());
				if (Bytes.Num() > 0)
				{
					FMemory::Memcpy(Helper.GetRawPtr(0), Bytes.GetData(), Bytes.Num());
				}
				return FEFBError::Ok(EEFBService::Firestore);
			}
			if (Value.IsArray())
			{
				const TArray<FEFBValue>& Arr = Value.AsArray();
				Helper.Resize(Arr.Num());
				FEFBError FirstErr = FEFBError::Ok(EEFBService::Firestore);
				for (int32 Index = 0; Index < Arr.Num(); ++Index)
				{
					const FEFBError ElemErr = ValueToProperty(Arr[Index], ArrayProp->Inner, Helper.GetRawPtr(Index));
					if (!ElemErr.IsOk() && FirstErr.IsOk())
					{
						FirstErr = ElemErr;
					}
				}
				return FirstErr;
			}
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FSetProperty* SetProp = CastField<FSetProperty>(Property))
		{
			if (Value.IsArray())
			{
				FScriptSetHelper Helper(SetProp, ValuePtr);
				Helper.EmptyElements();
				FEFBError FirstErr = FEFBError::Ok(EEFBService::Firestore);
				for (const FEFBValue& Elem : Value.AsArray())
				{
					const int32 NewIdx = Helper.AddDefaultValue_Invalid_NeedsRehash();
					const FEFBError ElemErr = ValueToProperty(Elem, SetProp->ElementProp, Helper.GetElementPtr(NewIdx));
					if (!ElemErr.IsOk())
					{
						Helper.RemoveAt(NewIdx);
						if (FirstErr.IsOk()) FirstErr = ElemErr;
					}
				}
				Helper.Rehash();
				return FirstErr;
			}
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (const FMapProperty* MapProp = CastField<FMapProperty>(Property))
		{
			if (Value.IsMap())
			{
				FScriptMapHelper Helper(MapProp, ValuePtr);
				Helper.EmptyValues();
				FEFBError FirstErr = FEFBError::Ok(EEFBService::Firestore);
				for (const TPair<FString, FEFBValue>& Pair : Value.AsMap())
				{
					FEFBValue KeyVal = FEFBValue::MakeString(Pair.Key);
					if (const FNumericProperty* KeyNum = CastField<FNumericProperty>(MapProp->KeyProp))
					{
						const FByteProperty* ByteKey = CastField<FByteProperty>(MapProp->KeyProp);
						if (KeyNum->IsInteger() && (!ByteKey || !ByteKey->Enum))
						{
							int64 ParsedKey = 0;
							if (!LexTryParseString(ParsedKey, *Pair.Key))
							{
								if (FirstErr.IsOk())
								{
									FirstErr = FEFBError::InvalidArgument(EEFBService::Firestore,
										FString::Printf(TEXT("Invalid integer map key '%s' for field '%s'."), *Pair.Key, *Property->GetAuthoredName()));
								}
								continue;
							}
							KeyVal = FEFBValue::MakeInt64(ParsedKey);
						}
					}
					const int32 NewIdx = Helper.AddDefaultValue_Invalid_NeedsRehash();
					const FEFBError KeyErr = ValueToProperty(KeyVal, MapProp->KeyProp, Helper.GetKeyPtr(NewIdx));
					if (!KeyErr.IsOk())
					{
						Helper.RemoveAt(NewIdx);
						if (FirstErr.IsOk()) FirstErr = KeyErr;
						continue;
					}
					const FEFBError ValErr = ValueToProperty(Pair.Value, MapProp->ValueProp, Helper.GetValuePtr(NewIdx));
					if (!ValErr.IsOk())
					{
						if (FirstErr.IsOk()) FirstErr = ValErr;
					}
				}
				Helper.Rehash();
				return FirstErr;
			}
			return FEFBError::Ok(EEFBService::Firestore);
		}

		return FEFBError::Ok(EEFBService::Firestore);
	}
}

TSharedRef<FJsonObject> EFBCodecs::ValueToFirestoreJson(const FEFBValue& Value)
{
	const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	switch (Value.GetType())
	{
	case EEFBValueType::Null:
		Obj->SetField(TEXT("nullValue"), MakeShared<FJsonValueNull>());
		break;
	case EEFBValueType::Bool:
		Obj->SetBoolField(TEXT("booleanValue"), Value.AsBool());
		break;
	case EEFBValueType::Integer:
		// Firestore REST encodes int64 as a JSON string (§6.1).
		Obj->SetStringField(TEXT("integerValue"), LexToString(Value.AsInt64()));
		break;
	case EEFBValueType::Double:
	{
		const double D = Value.AsDouble();
		if (FMath::IsNaN(D))
		{
			Obj->SetStringField(TEXT("doubleValue"), TEXT("NaN"));
		}
		else if (!FMath::IsFinite(D))
		{
			Obj->SetStringField(TEXT("doubleValue"), D > 0.0 ? TEXT("Infinity") : TEXT("-Infinity"));
		}
		else
		{
			Obj->SetNumberField(TEXT("doubleValue"), D);
		}
		break;
	}
	case EEFBValueType::Timestamp:
		Obj->SetStringField(TEXT("timestampValue"), Value.AsTimestamp().TruncatedToMicroseconds().ToRfc3339());
		break;
	case EEFBValueType::String:
		Obj->SetStringField(TEXT("stringValue"), Value.AsString());
		break;
	case EEFBValueType::Bytes:
		Obj->SetStringField(TEXT("bytesValue"), FBase64::Encode(Value.AsBytes()));
		break;
	case EEFBValueType::Reference:
		Obj->SetStringField(TEXT("referenceValue"), Value.AsReference());
		break;
	case EEFBValueType::GeoPoint:
	{
		const FEFBGeoPoint Gp = Value.AsGeoPoint();
		const TSharedRef<FJsonObject> GpObj = MakeShared<FJsonObject>();
		GpObj->SetNumberField(TEXT("latitude"), Gp.Latitude);
		GpObj->SetNumberField(TEXT("longitude"), Gp.Longitude);
		Obj->SetObjectField(TEXT("geoPointValue"), GpObj);
		break;
	}
	case EEFBValueType::Array:
	{
		const TSharedRef<FJsonObject> ArrObj = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> ArrVals;
		const TArray<FEFBValue>& Elements = Value.AsArray();
		ArrVals.Reserve(Elements.Num());
		for (const FEFBValue& Elem : Elements)
		{
			ArrVals.Add(MakeShared<FJsonValueObject>(ValueToFirestoreJson(Elem)));
		}
		if (ArrVals.Num() > 0)
		{
			ArrObj->SetArrayField(TEXT("values"), ArrVals);
		}
		Obj->SetObjectField(TEXT("arrayValue"), ArrObj);
		break;
	}
	case EEFBValueType::Map:
	{
		const TSharedRef<FJsonObject> MapObj = MakeShared<FJsonObject>();
		const TMap<FString, FEFBValue>& MapFields = Value.AsMap();
		if (MapFields.Num() > 0)
		{
			MapObj->SetObjectField(TEXT("fields"), FieldMapToFirestoreFieldsJson(MapFields));
		}
		Obj->SetObjectField(TEXT("mapValue"), MapObj);
		break;
	}
	default:
		Obj->SetField(TEXT("nullValue"), MakeShared<FJsonValueNull>());
		break;
	}
	return Obj;
}

bool EFBCodecs::FirestoreJsonToValue(const TSharedPtr<FJsonObject>& Json, FEFBValue& OutValue)
{
	if (!Json.IsValid())
	{
		return false;
	}
	if (Json->HasField(TEXT("nullValue")))
	{
		OutValue = FEFBValue::MakeNull();
		return true;
	}
	bool bBool = false;
	if (Json->TryGetBoolField(TEXT("booleanValue"), bBool))
	{
		OutValue = FEFBValue::MakeBool(bBool);
		return true;
	}
	if (const TSharedPtr<FJsonValue> IntVal = Json->TryGetField(TEXT("integerValue")))
	{
		if (IntVal->Type == EJson::Number)
		{
			double IntNum = 0.0;
			if (IntVal->TryGetNumber(IntNum))
			{
				OutValue = FEFBValue::MakeInt64(static_cast<int64>(IntNum));
				return true;
			}
			return false;
		}
		if (IntVal->Type == EJson::String)
		{
			FString IntStr;
			int64 Parsed = 0;
			if (IntVal->TryGetString(IntStr) && LexTryParseString(Parsed, *IntStr.TrimStartAndEnd()))
			{
				OutValue = FEFBValue::MakeInt64(Parsed);
				return true;
			}
			return false;
		}
		return false;
	}
	if (const TSharedPtr<FJsonValue> DblVal = Json->TryGetField(TEXT("doubleValue")))
	{
		if (DblVal->Type == EJson::Number)
		{
			double Num = 0.0;
			if (DblVal->TryGetNumber(Num))
			{
				OutValue = FEFBValue::MakeDouble(Num);
				return true;
			}
			return false;
		}
		if (DblVal->Type == EJson::String)
		{
			FString Str;
			if (!DblVal->TryGetString(Str))
			{
				return false;
			}
			Str.TrimStartAndEndInline();
			if (Str == TEXT("NaN"))
			{
				OutValue = FEFBValue::MakeDouble(std::numeric_limits<double>::quiet_NaN());
				return true;
			}
			if (Str == TEXT("Infinity"))
			{
				OutValue = FEFBValue::MakeDouble(std::numeric_limits<double>::infinity());
				return true;
			}
			if (Str == TEXT("-Infinity"))
			{
				OutValue = FEFBValue::MakeDouble(-std::numeric_limits<double>::infinity());
				return true;
			}
			double Parsed = 0.0;
			if (LexTryParseString(Parsed, *Str))
			{
				OutValue = FEFBValue::MakeDouble(Parsed);
				return true;
			}
			return false;
		}
		return false;
	}
	FString StrVal;
	if (Json->TryGetStringField(TEXT("timestampValue"), StrVal))
	{
		FEFBTimestamp Ts;
		if (!FEFBTimestamp::FromRfc3339(StrVal, Ts))
		{
			return false;
		}
		OutValue = FEFBValue::MakeTimestamp(Ts);
		return true;
	}
	if (Json->TryGetStringField(TEXT("stringValue"), StrVal))
	{
		OutValue = FEFBValue::MakeString(MoveTemp(StrVal));
		return true;
	}
	if (Json->TryGetStringField(TEXT("bytesValue"), StrVal))
	{
		TArray<uint8> Bytes;
		if (!EFBCodecsPrivate::DecodeBase64Flexible(StrVal, Bytes))
		{
			return false;
		}
		OutValue = FEFBValue::MakeBytes(MoveTemp(Bytes));
		return true;
	}
	if (Json->TryGetStringField(TEXT("referenceValue"), StrVal))
	{
		OutValue = FEFBValue::MakeReference(MoveTemp(StrVal));
		return true;
	}
	const TSharedPtr<FJsonObject>* SubObj = nullptr;
	if (Json->TryGetObjectField(TEXT("geoPointValue"), SubObj) && SubObj && SubObj->IsValid())
	{
		FEFBGeoPoint Gp;
		(*SubObj)->TryGetNumberField(TEXT("latitude"), Gp.Latitude);
		(*SubObj)->TryGetNumberField(TEXT("longitude"), Gp.Longitude);
		OutValue = FEFBValue::MakeGeoPoint(Gp);
		return true;
	}
	if (Json->TryGetObjectField(TEXT("arrayValue"), SubObj) && SubObj && SubObj->IsValid())
	{
		TArray<FEFBValue> Elements;
		const TArray<TSharedPtr<FJsonValue>>* ValuesArr = nullptr;
		if ((*SubObj)->TryGetArrayField(TEXT("values"), ValuesArr) && ValuesArr)
		{
			Elements.Reserve(ValuesArr->Num());
			for (const TSharedPtr<FJsonValue>& ElemJson : *ValuesArr)
			{
				FEFBValue Elem;
				if (!ElemJson.IsValid() || ElemJson->Type != EJson::Object || !FirestoreJsonToValue(ElemJson->AsObject(), Elem))
				{
					return false;
				}
				Elements.Add(MoveTemp(Elem));
			}
		}
		OutValue = FEFBValue::MakeArray(MoveTemp(Elements));
		return true;
	}
	if (Json->TryGetObjectField(TEXT("mapValue"), SubObj) && SubObj && SubObj->IsValid())
	{
		TMap<FString, FEFBValue> MapFields;
		const TSharedPtr<FJsonObject>* FieldsObj = nullptr;
		if ((*SubObj)->TryGetObjectField(TEXT("fields"), FieldsObj) && FieldsObj && FieldsObj->IsValid())
		{
			if (!FirestoreFieldsJsonToFieldMap(*FieldsObj, MapFields))
			{
				return false;
			}
		}
		OutValue = FEFBValue::MakeMap(MoveTemp(MapFields));
		return true;
	}

	return false;
}

TSharedRef<FJsonObject> EFBCodecs::FieldMapToFirestoreFieldsJson(const TMap<FString, FEFBValue>& Fields)
{
	const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	for (const TPair<FString, FEFBValue>& Pair : Fields)
	{
		Obj->SetObjectField(Pair.Key, ValueToFirestoreJson(Pair.Value));
	}
	return Obj;
}

bool EFBCodecs::FirestoreFieldsJsonToFieldMap(const TSharedPtr<FJsonObject>& FieldsJson, TMap<FString, FEFBValue>& OutFields)
{
	OutFields.Reset();
	if (!FieldsJson.IsValid())
	{
		return true;
	}
	for (const auto& Pair : FieldsJson->Values)
	{
		if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::Object)
		{
			return false;
		}
		FEFBValue Val;
		if (!FirestoreJsonToValue(Pair.Value->AsObject(), Val))
		{
			return false;
		}
		OutFields.Add(FString(Pair.Key), MoveTemp(Val));
	}
	return true;
}

TSharedRef<FJsonObject> EFBCodecs::FieldsToFirestoreDocumentJson(const TMap<FString, FEFBValue>& Fields, const FString& FullResourceName)
{
	const TSharedRef<FJsonObject> Doc = MakeShared<FJsonObject>();
	if (!FullResourceName.IsEmpty())
	{
		Doc->SetStringField(TEXT("name"), FullResourceName);
	}
	Doc->SetObjectField(TEXT("fields"), FieldMapToFirestoreFieldsJson(Fields));
	return Doc;
}

FString EFBCodecs::ExtractRelativeDocumentPath(const FString& FullResourceName)
{
	static const FString Marker = TEXT("/documents/");
	const int32 MarkerIdx = FullResourceName.Find(Marker);
	if (MarkerIdx != INDEX_NONE)
	{
		return FullResourceName.Mid(MarkerIdx + Marker.Len());
	}
	return FullResourceName;
}

bool EFBCodecs::FirestoreDocumentJsonToDocument(const TSharedPtr<FJsonObject>& DocJson, FEFBDocument& OutDocument)
{
	OutDocument = FEFBDocument();
	if (!DocJson.IsValid())
	{
		return false;
	}

	FString FullName;
	if (DocJson->TryGetStringField(TEXT("name"), FullName))
	{
		OutDocument.Path = ExtractRelativeDocumentPath(FullName);
		OutDocument.Id = FEFBDocument::ExtractIdFromPath(OutDocument.Path);
	}

	OutDocument.bExists = true;

	const TSharedPtr<FJsonObject>* FieldsObj = nullptr;
	if (DocJson->TryGetObjectField(TEXT("fields"), FieldsObj) && FieldsObj && FieldsObj->IsValid())
	{
		if (!FirestoreFieldsJsonToFieldMap(*FieldsObj, OutDocument.Fields))
		{
			return false;
		}
	}

	FString TimeStr;
	if (DocJson->TryGetStringField(TEXT("createTime"), TimeStr))
	{
		FEFBTimestamp::FromRfc3339(TimeStr, OutDocument.CreateTime);
	}
	if (DocJson->TryGetStringField(TEXT("updateTime"), TimeStr))
	{
		FEFBTimestamp::FromRfc3339(TimeStr, OutDocument.UpdateTime);
	}

	return true;
}

TSharedPtr<FJsonObject> EFBCodecs::FieldTransformToFirestoreJson(const FEFBFieldTransform& Transform)
{
	if (Transform.Type == EEFBFieldTransformType::None || Transform.Type == EEFBFieldTransformType::Delete)
	{
		return nullptr;
	}
	const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	FString Formatted, Err;
	Obj->SetStringField(TEXT("fieldPath"), EFBChecks::ParseAndFormatFieldPath(Transform.FieldPath, Formatted, Err) ? Formatted : Transform.FieldPath);

	switch (Transform.Type)
	{
	case EEFBFieldTransformType::ServerTimestamp:
		Obj->SetStringField(TEXT("setToServerValue"), TEXT("REQUEST_TIME"));
		break;
	case EEFBFieldTransformType::IncrementInt:
		Obj->SetObjectField(TEXT("increment"), ValueToFirestoreJson(FEFBValue::MakeInt64(Transform.IntDelta)));
		break;
	case EEFBFieldTransformType::IncrementDouble:
		Obj->SetObjectField(TEXT("increment"), ValueToFirestoreJson(FEFBValue::MakeDouble(Transform.DoubleDelta)));
		break;
	case EEFBFieldTransformType::ArrayUnion:
	{
		const TSharedRef<FJsonObject> ArrObj = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> ArrVals;
		for (const FEFBValue& Elem : Transform.Elements)
		{
			ArrVals.Add(MakeShared<FJsonValueObject>(ValueToFirestoreJson(Elem)));
		}
		ArrObj->SetArrayField(TEXT("values"), ArrVals);
		Obj->SetObjectField(TEXT("appendMissingElements"), ArrObj);
		break;
	}
	case EEFBFieldTransformType::ArrayRemove:
	{
		const TSharedRef<FJsonObject> ArrObj = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> ArrVals;
		for (const FEFBValue& Elem : Transform.Elements)
		{
			ArrVals.Add(MakeShared<FJsonValueObject>(ValueToFirestoreJson(Elem)));
		}
		ArrObj->SetArrayField(TEXT("values"), ArrVals);
		Obj->SetObjectField(TEXT("removeAllFromArray"), ArrObj);
		break;
	}
	case EEFBFieldTransformType::Maximum:
		Obj->SetObjectField(TEXT("maximum"), ValueToFirestoreJson(Transform.Operand));
		break;
	case EEFBFieldTransformType::Minimum:
		Obj->SetObjectField(TEXT("minimum"), ValueToFirestoreJson(Transform.Operand));
		break;
	default:
		return nullptr;
	}
	return Obj;
}

TSharedRef<FJsonObject> EFBCodecs::QueryToStructuredQueryJson(const FEFBFirestoreQuery& Query)
{
	const TSharedRef<FJsonObject> Sq = MakeShared<FJsonObject>();

	// from
	const TSharedRef<FJsonObject> FromEntry = MakeShared<FJsonObject>();
	FString CollectionId = Query.CollectionPath;
	int32 SlashIdx = INDEX_NONE;
	if (!Query.bCollectionGroup && CollectionId.FindLastChar(TEXT('/'), SlashIdx))
	{
		CollectionId = CollectionId.Mid(SlashIdx + 1);
	}
	FromEntry->SetStringField(TEXT("collectionId"), CollectionId);
	if (Query.bCollectionGroup)
	{
		FromEntry->SetBoolField(TEXT("allDescendants"), true);
	}
	TArray<TSharedPtr<FJsonValue>> FromArr;
	FromArr.Add(MakeShared<FJsonValueObject>(FromEntry));
	Sq->SetArrayField(TEXT("from"), FromArr);

	if (Query.SelectFields.Num() > 0)
	{
		const TSharedRef<FJsonObject> SelectObj = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> FieldRefs;
		for (const FString& Path : Query.SelectFields)
		{
			FieldRefs.Add(MakeShared<FJsonValueObject>(EFBCodecsPrivate::MakeFieldReferenceJson(Path)));
		}
		SelectObj->SetArrayField(TEXT("fields"), FieldRefs);
		Sq->SetObjectField(TEXT("select"), SelectObj);
	}

	if (Query.Filter.IsValid())
	{
		Sq->SetObjectField(TEXT("where"), EFBCodecsPrivate::FilterToFirestoreJson(Query.Filter));
	}

	if (Query.OrderByFields.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> OrderArr;
		for (const FEFBOrderBy& Order : Query.OrderByFields)
		{
			const TSharedRef<FJsonObject> OrderObj = MakeShared<FJsonObject>();
			OrderObj->SetObjectField(TEXT("field"), EFBCodecsPrivate::MakeFieldReferenceJson(Order.FieldPath));
			EEFBOrderDirection EffectiveDir = Order.Direction;
			if (Query.bLimitToLast)
			{
				EffectiveDir = (EffectiveDir == EEFBOrderDirection::Ascending) ? EEFBOrderDirection::Descending : EEFBOrderDirection::Ascending;
			}
			OrderObj->SetStringField(TEXT("direction"), EffectiveDir == EEFBOrderDirection::Descending ? TEXT("DESCENDING") : TEXT("ASCENDING"));
			OrderArr.Add(MakeShared<FJsonValueObject>(OrderObj));
		}
		Sq->SetArrayField(TEXT("orderBy"), OrderArr);
	}

	auto BuildCursor = [](const TArray<FEFBValue>& Values, bool bBefore)
	{
		const TSharedRef<FJsonObject> CursorObj = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> CursorVals;
		for (const FEFBValue& V : Values)
		{
			CursorVals.Add(MakeShared<FJsonValueObject>(ValueToFirestoreJson(V)));
		}
		CursorObj->SetArrayField(TEXT("values"), CursorVals);
		CursorObj->SetBoolField(TEXT("before"), bBefore);
		return CursorObj;
	};

	if (Query.bHasStartCursor)
	{
		if (Query.bLimitToLast)
		{
			Sq->SetObjectField(TEXT("endAt"), BuildCursor(Query.StartCursorValues, !Query.bStartAtInclusive));
		}
		else
		{
			Sq->SetObjectField(TEXT("startAt"), BuildCursor(Query.StartCursorValues, Query.bStartAtInclusive));
		}
	}
	if (Query.bHasEndCursor)
	{
		if (Query.bLimitToLast)
		{
			Sq->SetObjectField(TEXT("startAt"), BuildCursor(Query.EndCursorValues, Query.bEndAtInclusive));
		}
		else
		{
			Sq->SetObjectField(TEXT("endAt"), BuildCursor(Query.EndCursorValues, !Query.bEndAtInclusive));
		}
	}

	if (Query.LimitCount > 0)
	{
		Sq->SetNumberField(TEXT("limit"), Query.LimitCount);
	}

	return Sq;
}

TSharedRef<FJsonObject> EFBCodecs::QueryToAggregationQueryJson(const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations)
{
	const TSharedRef<FJsonObject> AggQuery = MakeShared<FJsonObject>();
	AggQuery->SetObjectField(TEXT("structuredQuery"), QueryToStructuredQueryJson(Query));

	TArray<TSharedPtr<FJsonValue>> AggsArr;
	for (const FEFBAggregationSpec& Spec : Aggregations)
	{
		const TSharedRef<FJsonObject> AggObj = MakeShared<FJsonObject>();
		AggObj->SetStringField(TEXT("alias"), Spec.Alias);
		if (Spec.Type == EEFBAggregationType::Count)
		{
			const TSharedRef<FJsonObject> CountObj = MakeShared<FJsonObject>();
			if (Spec.UpTo > 0)
			{
				CountObj->SetStringField(TEXT("upTo"), LexToString(Spec.UpTo));
			}
			AggObj->SetObjectField(TEXT("count"), CountObj);
		}
		else if (Spec.Type == EEFBAggregationType::Sum)
		{
			const TSharedRef<FJsonObject> SumObj = MakeShared<FJsonObject>();
			SumObj->SetObjectField(TEXT("field"), EFBCodecsPrivate::MakeFieldReferenceJson(Spec.FieldPath));
			AggObj->SetObjectField(TEXT("sum"), SumObj);
		}
		else if (Spec.Type == EEFBAggregationType::Avg)
		{
			const TSharedRef<FJsonObject> AvgObj = MakeShared<FJsonObject>();
			AvgObj->SetObjectField(TEXT("field"), EFBCodecsPrivate::MakeFieldReferenceJson(Spec.FieldPath));
			AggObj->SetObjectField(TEXT("avg"), AvgObj);
		}
		AggsArr.Add(MakeShared<FJsonValueObject>(AggObj));
	}
	AggQuery->SetArrayField(TEXT("aggregations"), AggsArr);
	return AggQuery;
}

bool EFBCodecs::ParseRunQueryResponse(const FString& ResponseBody, FEFBQueryResult& OutResult)
{
	OutResult = FEFBQueryResult();
	const FString Trimmed = ResponseBody.TrimStartAndEnd();
	if (!Trimmed.StartsWith(TEXT("[")) || !Trimmed.EndsWith(TEXT("]")))
	{
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> RootArr;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Trimmed);
	if (!FJsonSerializer::Deserialize(Reader, RootArr))
	{
		return false;
	}

	for (const TSharedPtr<FJsonValue>& EntryVal : RootArr)
	{
		if (!EntryVal.IsValid() || EntryVal->Type != EJson::Object)
		{
			return false;
		}
		const TSharedPtr<FJsonObject> EntryObj = EntryVal->AsObject();
		if (!EntryObj.IsValid())
		{
			return false;
		}
		// Mid-stream error inside a runQuery JSON array invalidates the whole response (§11.11).
		if (EntryObj->HasField(TEXT("error")))
		{
			OutResult = FEFBQueryResult();
			return false;
		}

		FString ReadTimeStr;
		if (EntryObj->TryGetStringField(TEXT("readTime"), ReadTimeStr))
		{
			FEFBTimestamp::FromRfc3339(ReadTimeStr, OutResult.ReadTime);
		}

		double Skipped = 0.0;
		if (EntryObj->TryGetNumberField(TEXT("skippedResults"), Skipped))
		{
			OutResult.SkippedResults += static_cast<int32>(Skipped);
		}

		bool bDoneField = false;
		if (EntryObj->TryGetBoolField(TEXT("done"), bDoneField))
		{
			OutResult.bDone = bDoneField;
		}

		const TSharedPtr<FJsonObject>* DocObj = nullptr;
		if (EntryObj->TryGetObjectField(TEXT("document"), DocObj) && DocObj && DocObj->IsValid())
		{
			FEFBDocument Doc;
			if (!FirestoreDocumentJsonToDocument(*DocObj, Doc))
			{
				return false;
			}
			OutResult.Documents.Add(MoveTemp(Doc));
		}
	}

	return true;
}

bool EFBCodecs::ParseAggregationResponse(const FString& ResponseBody, FEFBAggregationResult& OutResult)
{
	OutResult = FEFBAggregationResult();
	const FString Trimmed = ResponseBody.TrimStartAndEnd();
	if (!Trimmed.StartsWith(TEXT("[")) || !Trimmed.EndsWith(TEXT("]")))
	{
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> RootArr;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Trimmed);
	if (!FJsonSerializer::Deserialize(Reader, RootArr))
	{
		return false;
	}

	for (const TSharedPtr<FJsonValue>& EntryVal : RootArr)
	{
		if (!EntryVal.IsValid() || EntryVal->Type != EJson::Object)
		{
			return false;
		}
		const TSharedPtr<FJsonObject> EntryObj = EntryVal->AsObject();
		if (!EntryObj.IsValid())
		{
			return false;
		}
		// Mid-stream error inside a runQuery JSON array invalidates the whole response (§11.11).
		if (EntryObj->HasField(TEXT("error")))
		{
			OutResult = FEFBAggregationResult();
			return false;
		}
		FString ReadTimeStr;
		if (EntryObj->TryGetStringField(TEXT("readTime"), ReadTimeStr))
		{
			FEFBTimestamp::FromRfc3339(ReadTimeStr, OutResult.ReadTime);
		}
		const TSharedPtr<FJsonObject>* ResultObj = nullptr;
		if (EntryObj->TryGetObjectField(TEXT("result"), ResultObj) && ResultObj && ResultObj->IsValid())
		{
			const TSharedPtr<FJsonObject>* FieldsObj = nullptr;
			if ((*ResultObj)->TryGetObjectField(TEXT("aggregateFields"), FieldsObj) && FieldsObj && FieldsObj->IsValid())
			{
				TMap<FString, FEFBValue> Parsed;
				if (!FirestoreFieldsJsonToFieldMap(*FieldsObj, Parsed))
				{
					return false;
				}
				for (TPair<FString, FEFBValue>& Pair : Parsed)
				{
					OutResult.Values.Add(MoveTemp(Pair.Key), MoveTemp(Pair.Value));
				}
			}
		}
	}
	return true;
}

TSharedRef<FJsonValue> EFBCodecs::ValueToDatabaseJson(const FEFBValue& Value)
{
	switch (Value.GetType())
	{
	case EEFBValueType::Null:      return MakeShared<FJsonValueNull>();
	case EEFBValueType::Bool:      return MakeShared<FJsonValueBoolean>(Value.AsBool());
	case EEFBValueType::Integer:
	{
		const int64 IntVal = Value.AsInt64();
		if (IntVal > EFBCodecsPrivate::MaxSafeJsInteger || IntVal < EFBCodecsPrivate::MinSafeJsInteger)
		{
			UE_LOG(LogExtendedFirebase, Warning, TEXT("Realtime Database integer exceeds 2^53 and may lose precision in JavaScript clients (§6.1)."));
		}
		return MakeShared<FJsonValueNumber>(static_cast<double>(IntVal));
	}
	case EEFBValueType::Double:
	{
		const double D = Value.AsDouble();
		if (!FMath::IsFinite(D))
		{
			return MakeShared<FJsonValueNull>();
		}
		return MakeShared<FJsonValueNumber>(D);
	}
	case EEFBValueType::Timestamp:
		return MakeShared<FJsonValueNumber>(static_cast<double>(Value.AsTimestamp().Seconds * 1000LL + (Value.AsTimestamp().Nanoseconds / 1000000)));
	case EEFBValueType::String:
	case EEFBValueType::Reference:
		return MakeShared<FJsonValueString>(Value.AsString());
	case EEFBValueType::Bytes:
		return MakeShared<FJsonValueString>(FBase64::Encode(Value.AsBytes()));
	case EEFBValueType::GeoPoint:
	{
		const FEFBGeoPoint Gp = Value.AsGeoPoint();
		const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("latitude"), Gp.Latitude);
		Obj->SetNumberField(TEXT("longitude"), Gp.Longitude);
		return MakeShared<FJsonValueObject>(Obj);
	}
	case EEFBValueType::Array:
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const FEFBValue& Elem : Value.AsArray())
		{
			Arr.Add(ValueToDatabaseJson(Elem));
		}
		return MakeShared<FJsonValueArray>(Arr);
	}
	case EEFBValueType::Map:
	{
		const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		for (const TPair<FString, FEFBValue>& Pair : Value.AsMap())
		{
			Obj->SetField(Pair.Key, ValueToDatabaseJson(Pair.Value));
		}
		return MakeShared<FJsonValueObject>(Obj);
	}
	default:
		return MakeShared<FJsonValueNull>();
	}
}

FString EFBCodecs::ValueToDatabaseJsonString(const FEFBValue& Value)
{
	return SerializeJsonValue(ValueToDatabaseJson(Value));
}

bool EFBCodecs::DatabaseJsonToValue(const TSharedPtr<FJsonValue>& Json, FEFBValue& OutValue)
{
	if (!Json.IsValid() || Json->IsNull())
	{
		OutValue = FEFBValue::MakeNull();
		return true;
	}
	switch (Json->Type)
	{
	case EJson::Boolean:
		OutValue = FEFBValue::MakeBool(Json->AsBool());
		return true;
	case EJson::String:
		OutValue = FEFBValue::MakeString(Json->AsString());
		return true;
	case EJson::Number:
	{
		const double Num = Json->AsNumber();
		const double Trunc = FMath::TruncToDouble(Num);
		if (Num == Trunc && Num >= static_cast<double>(EFBCodecsPrivate::MinSafeJsInteger) && Num <= static_cast<double>(EFBCodecsPrivate::MaxSafeJsInteger))
		{
			OutValue = FEFBValue::MakeInt64(static_cast<int64>(Trunc));
		}
		else
		{
			OutValue = FEFBValue::MakeDouble(Num);
		}
		return true;
	}
	case EJson::Array:
	{
		TArray<FEFBValue> Arr;
		for (const TSharedPtr<FJsonValue>& Elem : Json->AsArray())
		{
			FEFBValue Converted;
			if (!DatabaseJsonToValue(Elem, Converted))
			{
				return false;
			}
			Arr.Add(MoveTemp(Converted));
		}
		OutValue = FEFBValue::MakeArray(MoveTemp(Arr));
		return true;
	}
	case EJson::Object:
	{
		const TSharedPtr<FJsonObject> Obj = Json->AsObject();
		if (!Obj.IsValid())
		{
			return false;
		}
		TMap<FString, FEFBValue> Map;
		for (const auto& Pair : Obj->Values)
		{
			FEFBValue Converted;
			if (!DatabaseJsonToValue(Pair.Value, Converted))
			{
				return false;
			}
			Map.Add(FString(Pair.Key), MoveTemp(Converted));
		}
		OutValue = FEFBValue::MakeMap(MoveTemp(Map));
		return true;
	}
	default:
		OutValue = FEFBValue::MakeNull();
		return true;
	}
}

bool EFBCodecs::DatabaseJsonStringToValue(const FString& JsonText, FEFBValue& OutValue)
{
	const FString Trimmed = JsonText.TrimStartAndEnd();
	if (Trimmed.IsEmpty() || Trimmed == TEXT("null"))
	{
		OutValue = FEFBValue::MakeNull();
		return true;
	}
	// Wrap primitive values in an array so UE's FJsonSerializer handles all JSON roots cleanly.
	const FString Wrapped = FString::Printf(TEXT("[%s]"), *Trimmed);
	TArray<TSharedPtr<FJsonValue>> Parsed;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Wrapped);
	if (!FJsonSerializer::Deserialize(Reader, Parsed) || Parsed.Num() != 1)
	{
		return false;
	}
	return DatabaseJsonToValue(Parsed[0], OutValue);
}

TSharedRef<FJsonValue> EFBCodecs::ValueToCallableJson(const FEFBValue& Value)
{
	if (Value.GetType() == EEFBValueType::Integer)
	{
		const int64 IntVal = Value.AsInt64();
		if (IntVal > EFBCodecsPrivate::MaxSafeJsInteger || IntVal < EFBCodecsPrivate::MinSafeJsInteger)
		{
			const TSharedRef<FJsonObject> Wrapped = MakeShared<FJsonObject>();
			Wrapped->SetStringField(TEXT("@type"), TEXT("type.googleapis.com/google.protobuf.Int64Value"));
			Wrapped->SetStringField(TEXT("value"), LexToString(IntVal));
			return MakeShared<FJsonValueObject>(Wrapped);
		}
		return MakeShared<FJsonValueNumber>(static_cast<double>(IntVal));
	}
	if (Value.GetType() == EEFBValueType::Array)
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const FEFBValue& Elem : Value.AsArray())
		{
			Arr.Add(ValueToCallableJson(Elem));
		}
		return MakeShared<FJsonValueArray>(Arr);
	}
	if (Value.GetType() == EEFBValueType::Map)
	{
		const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		for (const TPair<FString, FEFBValue>& Pair : Value.AsMap())
		{
			Obj->SetField(Pair.Key, ValueToCallableJson(Pair.Value));
		}
		return MakeShared<FJsonValueObject>(Obj);
	}
	return ValueToDatabaseJson(Value);
}

bool EFBCodecs::CallableJsonToValue(const TSharedPtr<FJsonValue>& Json, FEFBValue& OutValue)
{
	if (!Json.IsValid() || Json->IsNull())
	{
		OutValue = FEFBValue::MakeNull();
		return true;
	}
	if (Json->Type == EJson::Object)
	{
		const TSharedPtr<FJsonObject> Obj = Json->AsObject();
		if (!Obj.IsValid())
		{
			return false;
		}
		FString TypeUrl;
		if (Obj->Values.Num() == 2 && Obj->TryGetStringField(TEXT("@type"), TypeUrl))
		{
			FString StrVal;
			if (TypeUrl == TEXT("type.googleapis.com/google.protobuf.Int64Value")
				&& Obj->TryGetStringField(TEXT("value"), StrVal))
			{
				int64 Parsed = 0;
				if (!LexTryParseString(Parsed, *StrVal.TrimStartAndEnd()))
				{
					return false;
				}
				OutValue = FEFBValue::MakeInt64(Parsed);
				return true;
			}
			if (TypeUrl == TEXT("type.googleapis.com/google.protobuf.UInt64Value")
				&& Obj->TryGetStringField(TEXT("value"), StrVal))
			{
				uint64 Parsed = 0;
				if (!LexTryParseString(Parsed, *StrVal.TrimStartAndEnd()))
				{
					return false;
				}
				OutValue = FEFBValue::MakeInt64(static_cast<int64>(Parsed));
				return true;
			}
		}
		TMap<FString, FEFBValue> Map;
		for (const auto& Pair : Obj->Values)
		{
			FEFBValue Converted;
			if (!CallableJsonToValue(Pair.Value, Converted))
			{
				return false;
			}
			Map.Add(FString(Pair.Key), MoveTemp(Converted));
		}
		OutValue = FEFBValue::MakeMap(MoveTemp(Map));
		return true;
	}
	if (Json->Type == EJson::Array)
	{
		TArray<FEFBValue> Arr;
		for (const TSharedPtr<FJsonValue>& Elem : Json->AsArray())
		{
			FEFBValue Converted;
			if (!CallableJsonToValue(Elem, Converted))
			{
				return false;
			}
			Arr.Add(MoveTemp(Converted));
		}
		OutValue = FEFBValue::MakeArray(MoveTemp(Arr));
		return true;
	}
	return DatabaseJsonToValue(Json, OutValue);
}

FString EFBCodecs::BuildCallableRequestBody(const FEFBValue& Payload)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetField(TEXT("data"), ValueToCallableJson(Payload));
	return SerializeJsonObject(Root);
}

bool EFBCodecs::ParseCallableResultBody(const FString& ResponseBody, FEFBValue& OutData)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseBody);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return false;
	}
	// Accept "result" (v1/v2 standard) or "data" (legacy fallback)
	TSharedPtr<FJsonValue> Payload = Root->TryGetField(TEXT("result"));
	if (!Payload.IsValid())
	{
		Payload = Root->TryGetField(TEXT("data"));
	}
	if (!Payload.IsValid())
	{
		return false;
	}
	return CallableJsonToValue(Payload, OutData);
}

FEFBError EFBCodecs::StructToFieldMap(const UScriptStruct* StructType, const void* StructData, TMap<FString, FEFBValue>& OutFields, EEFBFieldNaming Naming)
{
	OutFields.Reset();
	if (!StructType || !StructData)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("StructType or StructData is null."));
	}

	for (TFieldIterator<FProperty> It(StructType); It; ++It)
	{
		const FProperty* Prop = *It;
		if (!Prop || Prop->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated))
		{
			continue;
		}
		const void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(StructData);
		FEFBValue Converted;
		const FEFBError Err = EFBCodecsPrivate::PropertyToValue(Prop, ValuePtr, Converted, Naming);
		if (!Err.IsOk())
		{
			return Err;
		}
		const FString FieldName = EFBCodecsPrivate::ApplyFieldNaming(Prop->GetAuthoredName(), Naming);
		OutFields.Add(FieldName, MoveTemp(Converted));
	}
	return FEFBError::Ok(EEFBService::Firestore);
}

FEFBError EFBCodecs::FieldMapToStruct(const TMap<FString, FEFBValue>& Fields, const UScriptStruct* StructType, void* StructData)
{
	if (!StructType || !StructData)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("StructType or StructData is null."));
	}

	// Build case-insensitive index so CamelCase or AsAuthored documents both match (§6.1).
	TMap<FString, const FEFBValue*> LowerIndex;
	LowerIndex.Reserve(Fields.Num());
	for (const TPair<FString, FEFBValue>& Pair : Fields)
	{
		LowerIndex.Add(Pair.Key.ToLower(), &Pair.Value);
	}

	FEFBError FirstError = FEFBError::Ok(EEFBService::Firestore);
	for (TFieldIterator<FProperty> It(StructType); It; ++It)
	{
		const FProperty* Prop = *It;
		if (!Prop || Prop->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated))
		{
			continue;
		}
		const FString AuthoredLower = Prop->GetAuthoredName().ToLower();
		const FEFBValue* const* Found = LowerIndex.Find(AuthoredLower);
		if (!Found || !*Found)
		{
			const FString NameLower = Prop->GetName().ToLower();
			Found = LowerIndex.Find(NameLower);
		}
		if (!Found || !*Found)
		{
			// Missing fields leave the struct's current values untouched (§6.1).
			continue;
		}

		void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(StructData);
		const FEFBError Err = EFBCodecsPrivate::ValueToProperty(**Found, Prop, ValuePtr);
		if (!Err.IsOk() && FirstError.IsOk())
		{
			// Unknown enum fails this field while still filling the rest of the struct (§6.1).
			FirstError = Err;
		}
	}

	return FirstError;
}

FString EFBCodecs::SerializeJsonObject(const TSharedRef<FJsonObject>& Object)
{
	FString Text;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
	FJsonSerializer::Serialize(Object, Writer);
	return Text;
}

FString EFBCodecs::SerializeJsonValue(const TSharedRef<FJsonValue>& Value)
{
	switch (Value->Type)
	{
	case EJson::Object:
	{
		const TSharedPtr<FJsonObject> Obj = Value->AsObject();
		return Obj.IsValid() ? SerializeJsonObject(Obj.ToSharedRef()) : TEXT("{}");
	}
	case EJson::Array:
	{
		FString Text;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		FJsonSerializer::Serialize(Value->AsArray(), Writer);
		return Text;
	}
	default:
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		Arr.Add(Value);
		FString Text;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		FJsonSerializer::Serialize(Arr, Writer);
		if (Text.Len() >= 2 && Text[0] == TEXT('[') && Text[Text.Len() - 1] == TEXT(']'))
		{
			return Text.Mid(1, Text.Len() - 2);
		}
		return Text;
	}
	}
}
