// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBDocument.h"
#include "EFBErrors.h"
#include "EFBQuery.h"
#include "EFBTypes.h"
#include "EFBValue.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "EFBBlueprintLibrary.generated.h"

/**
 * Blueprint function library for Firebase values, immutable document/query/batch builders,
 * credentials, error helpers, and CustomThunk USTRUCT <-> Firestore document conversions (§6.1, §12).
 */
UCLASS(meta = (ScriptName = "EFBBlueprintLibrary"))
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// ─── FEFBValue Makers ──────────────────────────────────────────────────────

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue MakeNullValue();

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue MakeBoolValue(bool Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue MakeInt64Value(int64 Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue MakeIntValue(int32 Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue MakeDoubleValue(double Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue MakeStringValue(const FString& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue MakeBytesValue(const TArray<uint8>& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue MakeTimestampValue(const FEFBTimestamp& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue MakeDateTimeValue(const FDateTime& UtcDateTime);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue MakeReferenceValue(const FString& DocumentPath);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue MakeGeoPointValue(double Latitude, double Longitude);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue MakeArrayValue(const TArray<FEFBValue>& Values);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue MakeMapValue(const TMap<FString, FEFBValue>& Fields);

	UFUNCTION(BlueprintPure, Category = "Firebase|Database")
	static FEFBValue MakeDatabaseServerTimestamp();

	UFUNCTION(BlueprintPure, Category = "Firebase|Database")
	static FEFBValue MakeDatabaseIncrementInt(int64 Delta);

	UFUNCTION(BlueprintPure, Category = "Firebase|Database")
	static FEFBValue MakeDatabaseIncrementDouble(double Delta);

	// ─── FEFBValue Inspection & Breakers ───────────────────────────────────────

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static EEFBValueType GetValueType(const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static bool AsBool(const FEFBValue& Value, bool DefaultValue = false);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static int64 AsInt64(const FEFBValue& Value, int64 DefaultValue = 0);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static double AsDouble(const FEFBValue& Value, double DefaultValue = 0.0);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FString AsString(const FEFBValue& Value, const FString& DefaultValue = TEXT(""));

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static TArray<uint8> AsBytes(const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBTimestamp AsTimestamp(const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FDateTime AsDateTime(const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FString AsReference(const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBGeoPoint AsGeoPoint(const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static TArray<FEFBValue> AsArray(const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static TMap<FString, FEFBValue> AsMap(const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static bool TryGetMapField(const FEFBValue& MapValue, const FString& Key, FEFBValue& OutValue);

	/** Immutable builder: returns a new map value with Key set to FieldValue. */
	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue WithMapField(const FEFBValue& MapValue, const FString& Key, const FEFBValue& FieldValue);

	/** Immutable builder: returns a new map value with Key removed. */
	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue WithoutMapField(const FEFBValue& MapValue, const FString& Key);

	/** Immutable builder: returns a new array value with Item appended. */
	UFUNCTION(BlueprintPure, Category = "Firebase|Value")
	static FEFBValue WithArrayItem(const FEFBValue& ArrayValue, const FEFBValue& Item);

	// ─── Document, Batch & Field Transform Builders (Immutable, §12) ───────────

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore")
	static FEFBDocument MakeFirestoreDocument(const FString& Path, const TMap<FString, FEFBValue>& Fields);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore")
	static FEFBDocument WithDocumentField(const FEFBDocument& Document, const FString& Key, const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore")
	static bool TryGetDocumentField(const FEFBDocument& Document, const FString& Key, FEFBValue& OutValue);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Transforms")
	static FEFBFieldTransform MakeServerTimestampTransform(const FString& FieldPath);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Transforms")
	static FEFBFieldTransform MakeDeleteFieldTransform(const FString& FieldPath);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Transforms")
	static FEFBFieldTransform MakeIncrementIntTransform(const FString& FieldPath, int64 Delta);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Transforms")
	static FEFBFieldTransform MakeIncrementDoubleTransform(const FString& FieldPath, double Delta);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Transforms")
	static FEFBFieldTransform MakeArrayUnionTransform(const FString& FieldPath, const TArray<FEFBValue>& Elements);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Transforms")
	static FEFBFieldTransform MakeArrayRemoveTransform(const FString& FieldPath, const TArray<FEFBValue>& Elements);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Transforms")
	static FEFBFieldTransform MakeMaximumTransform(const FString& FieldPath, const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Transforms")
	static FEFBFieldTransform MakeMinimumTransform(const FString& FieldPath, const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Batch", meta = (AutoCreateRefTerm = "Options, Transforms"))
	static FEFBWriteBatch AddBatchSet(const FEFBWriteBatch& Batch, const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, const TArray<FEFBFieldTransform>& Transforms);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Batch", meta = (AutoCreateRefTerm = "Options, Transforms"))
	static FEFBWriteBatch AddBatchUpdate(const FEFBWriteBatch& Batch, const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, const TArray<FEFBFieldTransform>& Transforms);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Batch", meta = (AutoCreateRefTerm = "Options"))
	static FEFBWriteBatch AddBatchDelete(const FEFBWriteBatch& Batch, const FString& DocumentPath, const FEFBWriteOptions& Options);

	// ─── Realtime Database Query Builders (Immutable, §12) ─────────────────────

	UFUNCTION(BlueprintPure, Category = "Firebase|Database|Query")
	static FEFBDatabaseQuery MakeDatabaseQuery();

	UFUNCTION(BlueprintPure, Category = "Firebase|Database|Query")
	static FEFBDatabaseQuery DatabaseOrderByKey(const FEFBDatabaseQuery& Query);

	UFUNCTION(BlueprintPure, Category = "Firebase|Database|Query")
	static FEFBDatabaseQuery DatabaseOrderByValue(const FEFBDatabaseQuery& Query);

	UFUNCTION(BlueprintPure, Category = "Firebase|Database|Query")
	static FEFBDatabaseQuery DatabaseOrderByPriority(const FEFBDatabaseQuery& Query);

	UFUNCTION(BlueprintPure, Category = "Firebase|Database|Query")
	static FEFBDatabaseQuery DatabaseOrderByChild(const FEFBDatabaseQuery& Query, const FString& ChildPath);

	UFUNCTION(BlueprintPure, Category = "Firebase|Database|Query")
	static FEFBDatabaseQuery DatabaseStartAt(const FEFBDatabaseQuery& Query, const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Database|Query")
	static FEFBDatabaseQuery DatabaseEndAt(const FEFBDatabaseQuery& Query, const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Database|Query")
	static FEFBDatabaseQuery DatabaseEqualTo(const FEFBDatabaseQuery& Query, const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Database|Query")
	static FEFBDatabaseQuery DatabaseLimitToFirst(const FEFBDatabaseQuery& Query, int32 LimitCount);

	UFUNCTION(BlueprintPure, Category = "Firebase|Database|Query")
	static FEFBDatabaseQuery DatabaseLimitToLast(const FEFBDatabaseQuery& Query, int32 LimitCount);

	UFUNCTION(BlueprintPure, Category = "Firebase|Database|Query")
	static FEFBDatabaseQuery DatabaseShallow(const FEFBDatabaseQuery& Query, bool bShallow = true);

	// ─── Remote Config Blueprint Helpers (§8.7, §12) ───────────────────────────

	UFUNCTION(BlueprintCallable, Category = "Firebase|Remote Config", meta = (WorldContext = "WorldContextObject"))
	static FEFBError SetRemoteConfigCustomSignals(UObject* WorldContextObject, const TMap<FString, FString>& Signals);

	/** Parses a Remote Config JSON parameter into an FEFBValue map (returns false if missing or invalid JSON). */
	UFUNCTION(BlueprintPure, Category = "Firebase|Remote Config", meta = (WorldContext = "WorldContextObject"))
	static bool GetRemoteConfigJsonValue(UObject* WorldContextObject, const FString& Key, FEFBValue& OutValue);

	// ─── Firestore Query & Filter Builders (Immutable, §12) ────────────────────

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFilter FilterField(const FString& FieldPath, EEFBFilterOp Op, const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFilter FilterAnd(const TArray<FEFBFilter>& Filters);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFilter FilterOr(const TArray<FEFBFilter>& Filters);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFirestoreQuery QueryCollection(const FString& CollectionPath);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFirestoreQuery QueryCollectionGroup(const FString& CollectionId);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFirestoreQuery WhereFilter(const FEFBFirestoreQuery& Query, const FEFBFilter& Filter);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFirestoreQuery WhereField(const FEFBFirestoreQuery& Query, const FString& FieldPath, EEFBFilterOp Op, const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFirestoreQuery WhereEqual(const FEFBFirestoreQuery& Query, const FString& FieldPath, const FEFBValue& Value);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFirestoreQuery OrderBy(const FEFBFirestoreQuery& Query, const FString& FieldPath, EEFBOrderDirection Direction = EEFBOrderDirection::Ascending);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFirestoreQuery Limit(const FEFBFirestoreQuery& Query, int32 LimitCount);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFirestoreQuery LimitToLast(const FEFBFirestoreQuery& Query, int32 LimitCount);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFirestoreQuery StartAt(const FEFBFirestoreQuery& Query, const TArray<FEFBValue>& Values);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFirestoreQuery StartAfter(const FEFBFirestoreQuery& Query, const TArray<FEFBValue>& Values);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFirestoreQuery EndAt(const FEFBFirestoreQuery& Query, const TArray<FEFBValue>& Values);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFirestoreQuery EndBefore(const FEFBFirestoreQuery& Query, const TArray<FEFBValue>& Values);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBFirestoreQuery SelectFields(const FEFBFirestoreQuery& Query, const TArray<FString>& FieldPaths);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBAggregationSpec MakeCountAggregation(const FString& Alias = TEXT("count"), int64 UpTo = 0);

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBAggregationSpec MakeSumAggregation(const FString& FieldPath, const FString& Alias = TEXT("sum"));

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore|Query")
	static FEFBAggregationSpec MakeAvgAggregation(const FString& FieldPath, const FString& Alias = TEXT("avg"));

	// ─── Auth Credentials & Errors ─────────────────────────────────────────────

	UFUNCTION(BlueprintPure, Category = "Firebase|Auth")
	static FEFBCredential MakeCustomTokenCredential(const FString& CustomToken, const FString& AccountFingerprint = TEXT(""));

	UFUNCTION(BlueprintPure, Category = "Firebase|Auth")
	static FEFBCredential MakeEmailPasswordCredential(const FString& Email, const FString& Password, const FString& AccountFingerprint = TEXT(""));

	UFUNCTION(BlueprintPure, Category = "Firebase|Auth")
	static FEFBCredential MakeIdpTokenCredential(const FString& ProviderId, const FString& IdToken, const FString& AccessToken = TEXT(""), const FString& RawNonce = TEXT(""), const FString& AccountFingerprint = TEXT(""));

	UFUNCTION(BlueprintPure, Category = "Firebase|Error")
	static bool IsFirebaseErrorOk(const FEFBError& Error);

	UFUNCTION(BlueprintPure, Category = "Firebase|Error")
	static FString FirebaseErrorToString(const FEFBError& Error);

	// ─── USTRUCT <-> Firestore Document CustomThunks (§6.1, §12) ───────────────

	/** Converts any native or Blueprint USTRUCT into a Firestore FEFBDocument field map (§6.1, §12). */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Firebase|Firestore", meta = (CustomStructureParam = "Struct"))
	static bool StructToFirestoreDocument(const int32& Struct, FEFBDocument& OutDocument, FEFBError& OutError, EEFBFieldNaming Naming = EEFBFieldNaming::AsAuthored);
	DECLARE_FUNCTION(execStructToFirestoreDocument);

	/** Fills any native or Blueprint USTRUCT from a Firestore FEFBDocument (case-insensitive matching, §6.1, §12). */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Firebase|Firestore", meta = (CustomStructureParam = "OutStruct"))
	static bool FirestoreDocumentToStruct(const FEFBDocument& Document, int32& OutStruct, FEFBError& OutError);
	DECLARE_FUNCTION(execFirestoreDocumentToStruct);

	static bool StructToFirestoreDocumentGeneric(const UScriptStruct* StructType, const void* StructData, FEFBDocument& OutDocument, FEFBError& OutError, EEFBFieldNaming Naming = EEFBFieldNaming::AsAuthored);
	static bool FirestoreDocumentToStructGeneric(const FEFBDocument& Document, const UScriptStruct* StructType, void* StructData, FEFBError& OutError);
};
