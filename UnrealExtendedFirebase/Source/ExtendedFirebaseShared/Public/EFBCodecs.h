// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBDocument.h"
#include "EFBErrors.h"
#include "EFBQuery.h"
#include "EFBTypes.h"
#include "EFBValue.h"

class FJsonObject;
class FJsonValue;

/**
 * Data codecs between Firebase wire formats, USTRUCTs and FEFBValue (§6.1).
 */
namespace EFBCodecs
{
	// ─── Firestore REST JSON ────────────────────────────────────────────────────

	EXTENDEDFIREBASESHARED_API TSharedRef<FJsonObject> ValueToFirestoreJson(const FEFBValue& Value);
	EXTENDEDFIREBASESHARED_API bool FirestoreJsonToValue(const TSharedPtr<FJsonObject>& Json, FEFBValue& OutValue);

	EXTENDEDFIREBASESHARED_API TSharedRef<FJsonObject> FieldMapToFirestoreFieldsJson(const TMap<FString, FEFBValue>& Fields);
	EXTENDEDFIREBASESHARED_API bool FirestoreFieldsJsonToFieldMap(const TSharedPtr<FJsonObject>& FieldsJson, TMap<FString, FEFBValue>& OutFields);

	/** Builds a Firestore REST Document JSON object (fields only; name optional). */
	EXTENDEDFIREBASESHARED_API TSharedRef<FJsonObject> FieldsToFirestoreDocumentJson(const TMap<FString, FEFBValue>& Fields, const FString& FullResourceName = FString());

	/** Parses a Firestore REST Document JSON object into FEFBDocument. */
	EXTENDEDFIREBASESHARED_API bool FirestoreDocumentJsonToDocument(const TSharedPtr<FJsonObject>& DocJson, FEFBDocument& OutDocument);

	/** Converts a single field transform into a Firestore REST fieldTransform object. */
	EXTENDEDFIREBASESHARED_API TSharedPtr<FJsonObject> FieldTransformToFirestoreJson(const FEFBFieldTransform& Transform);

	/** Builds a Firestore REST StructuredQuery JSON object for :runQuery / :runAggregationQuery. */
	EXTENDEDFIREBASESHARED_API TSharedRef<FJsonObject> QueryToStructuredQueryJson(const FEFBFirestoreQuery& Query);

	/** Builds a Firestore REST StructuredAggregationQuery JSON object. */
	EXTENDEDFIREBASESHARED_API TSharedRef<FJsonObject> QueryToAggregationQueryJson(const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations);

	/** Parses a Firestore :runQuery JSON array response; fails if the array is truncated (§8.3, §11.11). */
	EXTENDEDFIREBASESHARED_API bool ParseRunQueryResponse(const FString& ResponseBody, FEFBQueryResult& OutResult);

	/** Parses a Firestore :runAggregationQuery JSON array response. */
	EXTENDEDFIREBASESHARED_API bool ParseAggregationResponse(const FString& ResponseBody, FEFBAggregationResult& OutResult);

	/** Extracts relative document path ("players/uid") from a full Firestore resource name. */
	EXTENDEDFIREBASESHARED_API FString ExtractRelativeDocumentPath(const FString& FullResourceName);

	// ─── Realtime Database JSON ─────────────────────────────────────────────────

	EXTENDEDFIREBASESHARED_API TSharedRef<FJsonValue> ValueToDatabaseJson(const FEFBValue& Value);
	EXTENDEDFIREBASESHARED_API FString ValueToDatabaseJsonString(const FEFBValue& Value);
	EXTENDEDFIREBASESHARED_API bool DatabaseJsonToValue(const TSharedPtr<FJsonValue>& Json, FEFBValue& OutValue);
	EXTENDEDFIREBASESHARED_API bool DatabaseJsonStringToValue(const FString& JsonText, FEFBValue& OutValue);

	// ─── Cloud Functions Callable JSON ──────────────────────────────────────────

	EXTENDEDFIREBASESHARED_API TSharedRef<FJsonValue> ValueToCallableJson(const FEFBValue& Value);
	EXTENDEDFIREBASESHARED_API bool CallableJsonToValue(const TSharedPtr<FJsonValue>& Json, FEFBValue& OutValue);
	EXTENDEDFIREBASESHARED_API FString BuildCallableRequestBody(const FEFBValue& Payload);
	EXTENDEDFIREBASESHARED_API bool ParseCallableResultBody(const FString& ResponseBody, FEFBValue& OutData);

	// ─── USTRUCT ↔ Field Map (§6.1) ─────────────────────────────────────────────

	/**
	 * Converts a native or Blueprint USTRUCT into a Firestore field map.
	 * - FDateTime -> Timestamp; FGameplayTag -> String; int64/uint64 -> Integer; enums -> authored name.
	 * - Transient/deprecated properties skipped; UObject pointers rejected with InvalidArgument.
	 * - TMap keys limited to string, name, integer and enum.
	 */
	EXTENDEDFIREBASESHARED_API FEFBError StructToFieldMap(const UScriptStruct* StructType, const void* StructData,
		TMap<FString, FEFBValue>& OutFields, EEFBFieldNaming Naming = EEFBFieldNaming::AsAuthored);

	/**
	 * Fills a native or Blueprint USTRUCT from a Firestore field map (case-insensitive matching).
	 * - Missing fields keep their existing values.
	 * - Unknown enum names record an InvalidArgument error for that field while still filling the rest (§6.1).
	 */
	EXTENDEDFIREBASESHARED_API FEFBError FieldMapToStruct(const TMap<FString, FEFBValue>& Fields,
		const UScriptStruct* StructType, void* StructData);

	template <typename TStruct>
	FEFBError StructToFieldMap(const TStruct& InStruct, TMap<FString, FEFBValue>& OutFields, EEFBFieldNaming Naming = EEFBFieldNaming::AsAuthored)
	{
		return StructToFieldMap(TStruct::StaticStruct(), &InStruct, OutFields, Naming);
	}

	template <typename TStruct>
	FEFBError FieldMapToStruct(const TMap<FString, FEFBValue>& Fields, TStruct& OutStruct)
	{
		return FieldMapToStruct(Fields, TStruct::StaticStruct(), &OutStruct);
	}

	/** Serializes a JSON object to condensed UTF-8 string. */
	EXTENDEDFIREBASESHARED_API FString SerializeJsonObject(const TSharedRef<FJsonObject>& Object);

	/** Serializes a JSON value to condensed UTF-8 string. */
	EXTENDEDFIREBASESHARED_API FString SerializeJsonValue(const TSharedRef<FJsonValue>& Value);
}
