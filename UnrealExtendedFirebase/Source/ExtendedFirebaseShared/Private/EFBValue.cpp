// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBValue.h"

struct FEFBValueData
{
	EEFBValueType Type = EEFBValueType::Null;
	bool bBoolValue = false;
	int64 IntValue = 0;
	double DoubleValue = 0.0;
	FEFBTimestamp TimestampValue;
	FString StringValue;
	TArray<uint8> BytesValue;
	FEFBGeoPoint GeoPointValue;
	TArray<FEFBValue> ArrayValue;
	TMap<FString, FEFBValue> MapValue;
};

namespace EFBValuePrivate
{
	const TArray<uint8>& EmptyBytes()
	{
		static const TArray<uint8> Empty;
		return Empty;
	}

	const TArray<FEFBValue>& EmptyArray()
	{
		static const TArray<FEFBValue> Empty;
		return Empty;
	}

	const TMap<FString, FEFBValue>& EmptyMap()
	{
		static const TMap<FString, FEFBValue> Empty;
		return Empty;
	}

	bool DoublesEqual(double A, double B)
	{
		if (FMath::IsNaN(A) && FMath::IsNaN(B))
		{
			return true;
		}
		return A == B;
	}
}

FEFBValue FEFBValue::MakeNull()
{
	return FEFBValue();
}

FEFBValue FEFBValue::MakeBool(bool bInValue)
{
	TSharedRef<FEFBValueData, ESPMode::ThreadSafe> NewData = MakeShared<FEFBValueData, ESPMode::ThreadSafe>();
	NewData->Type = EEFBValueType::Bool;
	NewData->bBoolValue = bInValue;
	return FEFBValue(NewData);
}

FEFBValue FEFBValue::MakeInt64(int64 InValue)
{
	TSharedRef<FEFBValueData, ESPMode::ThreadSafe> NewData = MakeShared<FEFBValueData, ESPMode::ThreadSafe>();
	NewData->Type = EEFBValueType::Integer;
	NewData->IntValue = InValue;
	return FEFBValue(NewData);
}

FEFBValue FEFBValue::MakeDouble(double InValue)
{
	TSharedRef<FEFBValueData, ESPMode::ThreadSafe> NewData = MakeShared<FEFBValueData, ESPMode::ThreadSafe>();
	NewData->Type = EEFBValueType::Double;
	NewData->DoubleValue = InValue;
	return FEFBValue(NewData);
}

FEFBValue FEFBValue::MakeTimestamp(const FEFBTimestamp& InValue)
{
	TSharedRef<FEFBValueData, ESPMode::ThreadSafe> NewData = MakeShared<FEFBValueData, ESPMode::ThreadSafe>();
	NewData->Type = EEFBValueType::Timestamp;
	NewData->TimestampValue = InValue;
	return FEFBValue(NewData);
}

FEFBValue FEFBValue::MakeDateTime(const FDateTime& InUtcDateTime)
{
	return MakeTimestamp(FEFBTimestamp::FromDateTime(InUtcDateTime));
}

FEFBValue FEFBValue::MakeString(FString InValue)
{
	TSharedRef<FEFBValueData, ESPMode::ThreadSafe> NewData = MakeShared<FEFBValueData, ESPMode::ThreadSafe>();
	NewData->Type = EEFBValueType::String;
	NewData->StringValue = MoveTemp(InValue);
	return FEFBValue(NewData);
}

FEFBValue FEFBValue::MakeBytes(TArray<uint8> InValue)
{
	TSharedRef<FEFBValueData, ESPMode::ThreadSafe> NewData = MakeShared<FEFBValueData, ESPMode::ThreadSafe>();
	NewData->Type = EEFBValueType::Bytes;
	NewData->BytesValue = MoveTemp(InValue);
	return FEFBValue(NewData);
}

FEFBValue FEFBValue::MakeReference(FString InDocumentPath)
{
	TSharedRef<FEFBValueData, ESPMode::ThreadSafe> NewData = MakeShared<FEFBValueData, ESPMode::ThreadSafe>();
	NewData->Type = EEFBValueType::Reference;
	NewData->StringValue = MoveTemp(InDocumentPath);
	return FEFBValue(NewData);
}

FEFBValue FEFBValue::MakeGeoPoint(const FEFBGeoPoint& InValue)
{
	TSharedRef<FEFBValueData, ESPMode::ThreadSafe> NewData = MakeShared<FEFBValueData, ESPMode::ThreadSafe>();
	NewData->Type = EEFBValueType::GeoPoint;
	NewData->GeoPointValue = InValue;
	return FEFBValue(NewData);
}

FEFBValue FEFBValue::MakeArray(TArray<FEFBValue> InValues)
{
	TSharedRef<FEFBValueData, ESPMode::ThreadSafe> NewData = MakeShared<FEFBValueData, ESPMode::ThreadSafe>();
	NewData->Type = EEFBValueType::Array;
	NewData->ArrayValue = MoveTemp(InValues);
	return FEFBValue(NewData);
}

FEFBValue FEFBValue::MakeMap(TMap<FString, FEFBValue> InFields)
{
	TSharedRef<FEFBValueData, ESPMode::ThreadSafe> NewData = MakeShared<FEFBValueData, ESPMode::ThreadSafe>();
	NewData->Type = EEFBValueType::Map;
	NewData->MapValue = MoveTemp(InFields);
	return FEFBValue(NewData);
}

EEFBValueType FEFBValue::GetType() const
{
	return Data.IsValid() ? Data->Type : EEFBValueType::Null;
}

bool FEFBValue::AsBool(bool bDefault) const
{
	return (Data.IsValid() && Data->Type == EEFBValueType::Bool) ? Data->bBoolValue : bDefault;
}

int64 FEFBValue::AsInt64(int64 Default) const
{
	if (!Data.IsValid())
	{
		return Default;
	}
	if (Data->Type == EEFBValueType::Integer)
	{
		return Data->IntValue;
	}
	if (Data->Type == EEFBValueType::Double && FMath::IsFinite(Data->DoubleValue))
	{
		return static_cast<int64>(Data->DoubleValue);
	}
	return Default;
}

double FEFBValue::AsDouble(double Default) const
{
	if (!Data.IsValid())
	{
		return Default;
	}
	if (Data->Type == EEFBValueType::Double)
	{
		return Data->DoubleValue;
	}
	if (Data->Type == EEFBValueType::Integer)
	{
		return static_cast<double>(Data->IntValue);
	}
	return Default;
}

FEFBTimestamp FEFBValue::AsTimestamp() const
{
	return (Data.IsValid() && Data->Type == EEFBValueType::Timestamp) ? Data->TimestampValue : FEFBTimestamp();
}

FString FEFBValue::AsString(const FString& Default) const
{
	if (Data.IsValid() && (Data->Type == EEFBValueType::String || Data->Type == EEFBValueType::Reference))
	{
		return Data->StringValue;
	}
	return Default;
}

const TArray<uint8>& FEFBValue::AsBytes() const
{
	return (Data.IsValid() && Data->Type == EEFBValueType::Bytes) ? Data->BytesValue : EFBValuePrivate::EmptyBytes();
}

FString FEFBValue::AsReference() const
{
	return (Data.IsValid() && Data->Type == EEFBValueType::Reference) ? Data->StringValue : FString();
}

FEFBGeoPoint FEFBValue::AsGeoPoint() const
{
	return (Data.IsValid() && Data->Type == EEFBValueType::GeoPoint) ? Data->GeoPointValue : FEFBGeoPoint();
}

const TArray<FEFBValue>& FEFBValue::AsArray() const
{
	return (Data.IsValid() && Data->Type == EEFBValueType::Array) ? Data->ArrayValue : EFBValuePrivate::EmptyArray();
}

const TMap<FString, FEFBValue>& FEFBValue::AsMap() const
{
	return (Data.IsValid() && Data->Type == EEFBValueType::Map) ? Data->MapValue : EFBValuePrivate::EmptyMap();
}

bool FEFBValue::TryGetField(const FString& Key, FEFBValue& OutValue) const
{
	if (Data.IsValid() && Data->Type == EEFBValueType::Map)
	{
		if (const FEFBValue* Found = Data->MapValue.Find(Key))
		{
			OutValue = *Found;
			return true;
		}
	}
	return false;
}

FEFBValue FEFBValue::WithMapField(const FString& Key, const FEFBValue& Value) const
{
	TMap<FString, FEFBValue> Copy = IsMap() ? Data->MapValue : TMap<FString, FEFBValue>();
	Copy.Add(Key, Value);
	return MakeMap(MoveTemp(Copy));
}

FEFBValue FEFBValue::WithoutMapField(const FString& Key) const
{
	if (!IsMap() || !Data->MapValue.Contains(Key))
	{
		return *this;
	}
	TMap<FString, FEFBValue> Copy = Data->MapValue;
	Copy.Remove(Key);
	return MakeMap(MoveTemp(Copy));
}

FEFBValue FEFBValue::WithArrayItem(const FEFBValue& Item) const
{
	TArray<FEFBValue> Copy = IsArray() ? Data->ArrayValue : TArray<FEFBValue>();
	Copy.Add(Item);
	return MakeArray(MoveTemp(Copy));
}

bool FEFBValue::operator==(const FEFBValue& Other) const
{
	if (Data.Get() == Other.Data.Get())
	{
		return true;
	}
	const EEFBValueType LeftType = GetType();
	if (LeftType != Other.GetType())
	{
		return false;
	}
	switch (LeftType)
	{
	case EEFBValueType::Null:      return true;
	case EEFBValueType::Bool:      return Data->bBoolValue == Other.Data->bBoolValue;
	case EEFBValueType::Integer:   return Data->IntValue == Other.Data->IntValue;
	case EEFBValueType::Double:    return EFBValuePrivate::DoublesEqual(Data->DoubleValue, Other.Data->DoubleValue);
	case EEFBValueType::Timestamp: return Data->TimestampValue == Other.Data->TimestampValue;
	case EEFBValueType::String:
	case EEFBValueType::Reference: return Data->StringValue.Equals(Other.Data->StringValue, ESearchCase::CaseSensitive);
	case EEFBValueType::Bytes:     return Data->BytesValue == Other.Data->BytesValue;
	case EEFBValueType::GeoPoint:  return Data->GeoPointValue == Other.Data->GeoPointValue;
	case EEFBValueType::Array:     return Data->ArrayValue == Other.Data->ArrayValue;
	case EEFBValueType::Map:
	{
		if (Data->MapValue.Num() != Other.Data->MapValue.Num())
		{
			return false;
		}
		for (const TPair<FString, FEFBValue>& Pair : Data->MapValue)
		{
			const FEFBValue* OtherVal = Other.Data->MapValue.Find(Pair.Key);
			if (!OtherVal || !(Pair.Value == *OtherVal))
			{
				return false;
			}
		}
		return true;
	}
	default:
		return false;
	}
}

FEFBFieldTransform FEFBFieldTransform::ServerTimestamp(const FString& InFieldPath)
{
	FEFBFieldTransform T;
	T.FieldPath = InFieldPath;
	T.Type = EEFBFieldTransformType::ServerTimestamp;
	return T;
}

FEFBFieldTransform FEFBFieldTransform::Delete(const FString& InFieldPath)
{
	FEFBFieldTransform T;
	T.FieldPath = InFieldPath;
	T.Type = EEFBFieldTransformType::Delete;
	return T;
}

FEFBFieldTransform FEFBFieldTransform::Increment(const FString& InFieldPath, int64 Delta)
{
	FEFBFieldTransform T;
	T.FieldPath = InFieldPath;
	T.Type = EEFBFieldTransformType::IncrementInt;
	T.IntDelta = Delta;
	return T;
}

FEFBFieldTransform FEFBFieldTransform::IncrementDouble(const FString& InFieldPath, double Delta)
{
	FEFBFieldTransform T;
	T.FieldPath = InFieldPath;
	T.Type = EEFBFieldTransformType::IncrementDouble;
	T.DoubleDelta = Delta;
	return T;
}

FEFBFieldTransform FEFBFieldTransform::ArrayUnion(const FString& InFieldPath, TArray<FEFBValue> InElements)
{
	FEFBFieldTransform T;
	T.FieldPath = InFieldPath;
	T.Type = EEFBFieldTransformType::ArrayUnion;
	T.Elements = MoveTemp(InElements);
	return T;
}

FEFBFieldTransform FEFBFieldTransform::ArrayRemove(const FString& InFieldPath, TArray<FEFBValue> InElements)
{
	FEFBFieldTransform T;
	T.FieldPath = InFieldPath;
	T.Type = EEFBFieldTransformType::ArrayRemove;
	T.Elements = MoveTemp(InElements);
	return T;
}

FEFBFieldTransform FEFBFieldTransform::Maximum(const FString& InFieldPath, const FEFBValue& InValue)
{
	FEFBFieldTransform T;
	T.FieldPath = InFieldPath;
	T.Type = EEFBFieldTransformType::Maximum;
	T.Operand = InValue;
	return T;
}

FEFBFieldTransform FEFBFieldTransform::Minimum(const FString& InFieldPath, const FEFBValue& InValue)
{
	FEFBFieldTransform T;
	T.FieldPath = InFieldPath;
	T.Type = EEFBFieldTransformType::Minimum;
	T.Operand = InValue;
	return T;
}

bool FEFBFieldTransform::IsIdempotent() const
{
	return Type != EEFBFieldTransformType::IncrementInt && Type != EEFBFieldTransformType::IncrementDouble;
}
