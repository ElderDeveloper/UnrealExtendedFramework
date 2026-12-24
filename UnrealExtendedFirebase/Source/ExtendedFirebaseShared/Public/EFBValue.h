// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBTypes.h"
#include "EFBValue.generated.h"

UENUM(BlueprintType)
enum class EEFBValueType : uint8
{
	Null,
	Bool,
	Integer,
	Double,
	Timestamp,
	String,
	Bytes,
	Reference,
	GeoPoint,
	Array,
	Map
};

struct FEFBValueData;

/**
 * Immutable BlueprintType handle to any Firebase data value (§6.1).
 *
 * Uses a thread-safe shared pointer to immutable data so copies are O(1), SDK threads can build
 * values and post them to the game thread safely, and Blueprint builders never mutate shared state.
 * Runtime data only (not serialized in assets or replicated).
 */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBValue
{
	GENERATED_BODY()

	FEFBValue() = default;
	explicit FEFBValue(TSharedPtr<const FEFBValueData, ESPMode::ThreadSafe> InData)
		: Data(MoveTemp(InData))
	{
	}

	// Factories
	static FEFBValue MakeNull();
	static FEFBValue MakeBool(bool bInValue);
	static FEFBValue MakeInt64(int64 InValue);
	static FEFBValue MakeDouble(double InValue);
	static FEFBValue MakeTimestamp(const FEFBTimestamp& InValue);
	static FEFBValue MakeDateTime(const FDateTime& InUtcDateTime);
	static FEFBValue MakeString(FString InValue);
	static FEFBValue MakeBytes(TArray<uint8> InValue);
	static FEFBValue MakeReference(FString InDocumentPath);
	static FEFBValue MakeGeoPoint(const FEFBGeoPoint& InValue);
	static FEFBValue MakeArray(TArray<FEFBValue> InValues);
	static FEFBValue MakeMap(TMap<FString, FEFBValue> InFields);

	// Inspection
	EEFBValueType GetType() const;
	bool IsNull() const { return GetType() == EEFBValueType::Null; }
	bool IsBool() const { return GetType() == EEFBValueType::Bool; }
	bool IsInteger() const { return GetType() == EEFBValueType::Integer; }
	bool IsDouble() const { return GetType() == EEFBValueType::Double; }
	bool IsNumber() const { return IsInteger() || IsDouble(); }
	bool IsTimestamp() const { return GetType() == EEFBValueType::Timestamp; }
	bool IsString() const { return GetType() == EEFBValueType::String; }
	bool IsBytes() const { return GetType() == EEFBValueType::Bytes; }
	bool IsReference() const { return GetType() == EEFBValueType::Reference; }
	bool IsGeoPoint() const { return GetType() == EEFBValueType::GeoPoint; }
	bool IsArray() const { return GetType() == EEFBValueType::Array; }
	bool IsMap() const { return GetType() == EEFBValueType::Map; }

	// Accessors (safe defaults when kind does not match)
	bool AsBool(bool bDefault = false) const;
	int64 AsInt64(int64 Default = 0) const;
	double AsDouble(double Default = 0.0) const;
	FEFBTimestamp AsTimestamp() const;
	FString AsString(const FString& Default = FString()) const;
	const TArray<uint8>& AsBytes() const;
	FString AsReference() const;
	FEFBGeoPoint AsGeoPoint() const;
	const TArray<FEFBValue>& AsArray() const;
	const TMap<FString, FEFBValue>& AsMap() const;

	bool TryGetField(const FString& Key, FEFBValue& OutValue) const;

	// Immutable builders (return a new value without mutating this one)
	FEFBValue WithMapField(const FString& Key, const FEFBValue& Value) const;
	FEFBValue WithoutMapField(const FString& Key) const;
	FEFBValue WithArrayItem(const FEFBValue& Item) const;

	bool operator==(const FEFBValue& Other) const;
	bool operator!=(const FEFBValue& Other) const { return !(*this == Other); }

private:
	TSharedPtr<const FEFBValueData, ESPMode::ThreadSafe> Data;
};

UENUM(BlueprintType)
enum class EEFBFieldTransformType : uint8
{
	None,
	ServerTimestamp,
	Delete,
	IncrementInt,
	IncrementDouble,
	ArrayUnion,
	ArrayRemove,
	/** REST and Admin only; native client SDK answers NotAvailable (§6.1). */
	Maximum,
	/** REST and Admin only; native client SDK answers NotAvailable (§6.1). */
	Minimum
};

/** Sentinel field transform for Firestore writes and commits (§6.1). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBFieldTransform
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	FString FieldPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	EEFBFieldTransformType Type = EEFBFieldTransformType::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	int64 IntDelta = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	double DoubleDelta = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	FEFBValue Operand;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	TArray<FEFBValue> Elements;

	static FEFBFieldTransform ServerTimestamp(const FString& InFieldPath);
	static FEFBFieldTransform Delete(const FString& InFieldPath);
	static FEFBFieldTransform Increment(const FString& InFieldPath, int64 Delta);
	static FEFBFieldTransform IncrementDouble(const FString& InFieldPath, double Delta);
	static FEFBFieldTransform ArrayUnion(const FString& InFieldPath, TArray<FEFBValue> InElements);
	static FEFBFieldTransform ArrayRemove(const FString& InFieldPath, TArray<FEFBValue> InElements);
	static FEFBFieldTransform Maximum(const FString& InFieldPath, const FEFBValue& InValue);
	static FEFBFieldTransform Minimum(const FString& InFieldPath, const FEFBValue& InValue);

	/** True when repeating the transform produces the same document state (§11.3). */
	bool IsIdempotent() const;
};
