// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBBlueprintLibrary.h"

#include "Blueprint/BlueprintExceptionInfo.h"
#include "EFBCodecs.h"
#include "EFBDatabaseSubsystem.h"
#include "EFBRemoteConfigSubsystem.h"
#include "Subsystems/EFSubsystems.h"

#define LOCTEXT_NAMESPACE "EFBBlueprintLibrary"

// ─── FEFBValue Makers ──────────────────────────────────────────────────────────

FEFBValue UEFBBlueprintLibrary::MakeNullValue() { return FEFBValue::MakeNull(); }
FEFBValue UEFBBlueprintLibrary::MakeBoolValue(bool Value) { return FEFBValue::MakeBool(Value); }
FEFBValue UEFBBlueprintLibrary::MakeInt64Value(int64 Value) { return FEFBValue::MakeInt64(Value); }
FEFBValue UEFBBlueprintLibrary::MakeIntValue(int32 Value) { return FEFBValue::MakeInt64(static_cast<int64>(Value)); }
FEFBValue UEFBBlueprintLibrary::MakeDoubleValue(double Value) { return FEFBValue::MakeDouble(Value); }
FEFBValue UEFBBlueprintLibrary::MakeStringValue(const FString& Value) { return FEFBValue::MakeString(Value); }
FEFBValue UEFBBlueprintLibrary::MakeBytesValue(const TArray<uint8>& Value) { return FEFBValue::MakeBytes(Value); }
FEFBValue UEFBBlueprintLibrary::MakeTimestampValue(const FEFBTimestamp& Value) { return FEFBValue::MakeTimestamp(Value); }
FEFBValue UEFBBlueprintLibrary::MakeDateTimeValue(const FDateTime& UtcDateTime) { return FEFBValue::MakeDateTime(UtcDateTime); }
FEFBValue UEFBBlueprintLibrary::MakeReferenceValue(const FString& DocumentPath) { return FEFBValue::MakeReference(DocumentPath); }
FEFBValue UEFBBlueprintLibrary::MakeGeoPointValue(double Latitude, double Longitude) { return FEFBValue::MakeGeoPoint(FEFBGeoPoint{ Latitude, Longitude }); }
FEFBValue UEFBBlueprintLibrary::MakeArrayValue(const TArray<FEFBValue>& Values) { return FEFBValue::MakeArray(Values); }
FEFBValue UEFBBlueprintLibrary::MakeMapValue(const TMap<FString, FEFBValue>& Fields) { return FEFBValue::MakeMap(Fields); }
FEFBValue UEFBBlueprintLibrary::MakeDatabaseServerTimestamp() { return UEFBDatabaseSubsystem::MakeServerTimestampSentinel(); }

FEFBValue UEFBBlueprintLibrary::MakeDatabaseIncrementInt(int64 Delta)
{
	TMap<FString, FEFBValue> Inner;
	Inner.Add(TEXT("increment"), FEFBValue::MakeInt64(Delta));
	TMap<FString, FEFBValue> Outer;
	Outer.Add(TEXT(".sv"), FEFBValue::MakeMap(Inner));
	return FEFBValue::MakeMap(Outer);
}

FEFBValue UEFBBlueprintLibrary::MakeDatabaseIncrementDouble(double Delta)
{
	TMap<FString, FEFBValue> Inner;
	Inner.Add(TEXT("increment"), FEFBValue::MakeDouble(Delta));
	TMap<FString, FEFBValue> Outer;
	Outer.Add(TEXT(".sv"), FEFBValue::MakeMap(Inner));
	return FEFBValue::MakeMap(Outer);
}

// ─── FEFBValue Inspection & Breakers ───────────────────────────────────────────

EEFBValueType UEFBBlueprintLibrary::GetValueType(const FEFBValue& Value) { return Value.GetType(); }
bool UEFBBlueprintLibrary::AsBool(const FEFBValue& Value, bool DefaultValue) { return Value.AsBool(DefaultValue); }
int64 UEFBBlueprintLibrary::AsInt64(const FEFBValue& Value, int64 DefaultValue) { return Value.AsInt64(DefaultValue); }
double UEFBBlueprintLibrary::AsDouble(const FEFBValue& Value, double DefaultValue) { return Value.AsDouble(DefaultValue); }
FString UEFBBlueprintLibrary::AsString(const FEFBValue& Value, const FString& DefaultValue) { return Value.AsString(DefaultValue); }
TArray<uint8> UEFBBlueprintLibrary::AsBytes(const FEFBValue& Value) { return Value.AsBytes(); }
FEFBTimestamp UEFBBlueprintLibrary::AsTimestamp(const FEFBValue& Value) { return Value.AsTimestamp(); }
FDateTime UEFBBlueprintLibrary::AsDateTime(const FEFBValue& Value) { return Value.AsTimestamp().ToDateTime(); }
FString UEFBBlueprintLibrary::AsReference(const FEFBValue& Value) { return Value.AsReference(); }
FEFBGeoPoint UEFBBlueprintLibrary::AsGeoPoint(const FEFBValue& Value) { return Value.AsGeoPoint(); }
TArray<FEFBValue> UEFBBlueprintLibrary::AsArray(const FEFBValue& Value) { return Value.AsArray(); }
TMap<FString, FEFBValue> UEFBBlueprintLibrary::AsMap(const FEFBValue& Value) { return Value.AsMap(); }
bool UEFBBlueprintLibrary::TryGetMapField(const FEFBValue& MapValue, const FString& Key, FEFBValue& OutValue) { return MapValue.TryGetField(Key, OutValue); }
FEFBValue UEFBBlueprintLibrary::WithMapField(const FEFBValue& MapValue, const FString& Key, const FEFBValue& FieldValue) { return MapValue.WithMapField(Key, FieldValue); }
FEFBValue UEFBBlueprintLibrary::WithoutMapField(const FEFBValue& MapValue, const FString& Key) { return MapValue.WithoutMapField(Key); }
FEFBValue UEFBBlueprintLibrary::WithArrayItem(const FEFBValue& ArrayValue, const FEFBValue& Item) { return ArrayValue.WithArrayItem(Item); }

// ─── Document, Batch & Field Transforms ────────────────────────────────────────

FEFBDocument UEFBBlueprintLibrary::MakeFirestoreDocument(const FString& Path, const TMap<FString, FEFBValue>& Fields)
{
	FEFBDocument Doc;
	Doc.Path = Path;
	Doc.Id = FEFBDocument::ExtractIdFromPath(Path);
	Doc.Fields = Fields;
	Doc.bExists = true;
	return Doc;
}

FEFBDocument UEFBBlueprintLibrary::WithDocumentField(const FEFBDocument& Document, const FString& Key, const FEFBValue& Value)
{
	return Document.WithField(Key, Value);
}

bool UEFBBlueprintLibrary::TryGetDocumentField(const FEFBDocument& Document, const FString& Key, FEFBValue& OutValue)
{
	if (const FEFBValue* Found = Document.Fields.Find(Key))
	{
		OutValue = *Found;
		return true;
	}
	OutValue = FEFBValue::MakeNull();
	return false;
}

FEFBFieldTransform UEFBBlueprintLibrary::MakeServerTimestampTransform(const FString& FieldPath) { return FEFBFieldTransform::ServerTimestamp(FieldPath); }
FEFBFieldTransform UEFBBlueprintLibrary::MakeDeleteFieldTransform(const FString& FieldPath) { return FEFBFieldTransform::Delete(FieldPath); }
FEFBFieldTransform UEFBBlueprintLibrary::MakeIncrementIntTransform(const FString& FieldPath, int64 Delta) { return FEFBFieldTransform::Increment(FieldPath, Delta); }
FEFBFieldTransform UEFBBlueprintLibrary::MakeIncrementDoubleTransform(const FString& FieldPath, double Delta) { return FEFBFieldTransform::IncrementDouble(FieldPath, Delta); }
FEFBFieldTransform UEFBBlueprintLibrary::MakeArrayUnionTransform(const FString& FieldPath, const TArray<FEFBValue>& Elements) { return FEFBFieldTransform::ArrayUnion(FieldPath, Elements); }
FEFBFieldTransform UEFBBlueprintLibrary::MakeArrayRemoveTransform(const FString& FieldPath, const TArray<FEFBValue>& Elements) { return FEFBFieldTransform::ArrayRemove(FieldPath, Elements); }
FEFBFieldTransform UEFBBlueprintLibrary::MakeMaximumTransform(const FString& FieldPath, const FEFBValue& Value) { return FEFBFieldTransform::Maximum(FieldPath, Value); }
FEFBFieldTransform UEFBBlueprintLibrary::MakeMinimumTransform(const FString& FieldPath, const FEFBValue& Value) { return FEFBFieldTransform::Minimum(FieldPath, Value); }

FEFBWriteBatch UEFBBlueprintLibrary::AddBatchSet(const FEFBWriteBatch& Batch, const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, const TArray<FEFBFieldTransform>& Transforms)
{
	FEFBWriteBatch Copy = Batch;
	Copy.Set(DocumentPath, Fields, Options, Transforms);
	return Copy;
}

FEFBWriteBatch UEFBBlueprintLibrary::AddBatchUpdate(const FEFBWriteBatch& Batch, const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, const TArray<FEFBFieldTransform>& Transforms)
{
	FEFBWriteBatch Copy = Batch;
	Copy.Update(DocumentPath, Fields, Options, Transforms);
	return Copy;
}

FEFBWriteBatch UEFBBlueprintLibrary::AddBatchDelete(const FEFBWriteBatch& Batch, const FString& DocumentPath, const FEFBWriteOptions& Options)
{
	FEFBWriteBatch Copy = Batch;
	Copy.Delete(DocumentPath, Options);
	return Copy;
}

// ─── Realtime Database Query Builders ──────────────────────────────────────────

FEFBDatabaseQuery UEFBBlueprintLibrary::MakeDatabaseQuery() { return FEFBDatabaseQuery(); }

FEFBDatabaseQuery UEFBBlueprintLibrary::DatabaseOrderByKey(const FEFBDatabaseQuery& Query)
{
	FEFBDatabaseQuery Copy = Query;
	Copy.OrderBy = EEFBDatabaseOrderBy::Key;
	Copy.OrderByChildPath.Reset();
	return Copy;
}

FEFBDatabaseQuery UEFBBlueprintLibrary::DatabaseOrderByValue(const FEFBDatabaseQuery& Query)
{
	FEFBDatabaseQuery Copy = Query;
	Copy.OrderBy = EEFBDatabaseOrderBy::Value;
	Copy.OrderByChildPath.Reset();
	return Copy;
}

FEFBDatabaseQuery UEFBBlueprintLibrary::DatabaseOrderByPriority(const FEFBDatabaseQuery& Query)
{
	FEFBDatabaseQuery Copy = Query;
	Copy.OrderBy = EEFBDatabaseOrderBy::Priority;
	Copy.OrderByChildPath.Reset();
	return Copy;
}

FEFBDatabaseQuery UEFBBlueprintLibrary::DatabaseOrderByChild(const FEFBDatabaseQuery& Query, const FString& ChildPath)
{
	FEFBDatabaseQuery Copy = Query;
	Copy.OrderBy = EEFBDatabaseOrderBy::Child;
	Copy.OrderByChildPath = ChildPath;
	return Copy;
}

FEFBDatabaseQuery UEFBBlueprintLibrary::DatabaseStartAt(const FEFBDatabaseQuery& Query, const FEFBValue& Value)
{
	FEFBDatabaseQuery Copy = Query;
	Copy.bHasStartAt = true;
	Copy.StartAtValue = Value;
	return Copy;
}

FEFBDatabaseQuery UEFBBlueprintLibrary::DatabaseEndAt(const FEFBDatabaseQuery& Query, const FEFBValue& Value)
{
	FEFBDatabaseQuery Copy = Query;
	Copy.bHasEndAt = true;
	Copy.EndAtValue = Value;
	return Copy;
}

FEFBDatabaseQuery UEFBBlueprintLibrary::DatabaseEqualTo(const FEFBDatabaseQuery& Query, const FEFBValue& Value)
{
	FEFBDatabaseQuery Copy = Query;
	Copy.bHasEqualTo = true;
	Copy.EqualToValue = Value;
	return Copy;
}

FEFBDatabaseQuery UEFBBlueprintLibrary::DatabaseLimitToFirst(const FEFBDatabaseQuery& Query, int32 LimitCount)
{
	FEFBDatabaseQuery Copy = Query;
	Copy.LimitToFirst = FMath::Max(0, LimitCount);
	return Copy;
}

FEFBDatabaseQuery UEFBBlueprintLibrary::DatabaseLimitToLast(const FEFBDatabaseQuery& Query, int32 LimitCount)
{
	FEFBDatabaseQuery Copy = Query;
	Copy.LimitToLast = FMath::Max(0, LimitCount);
	return Copy;
}

FEFBDatabaseQuery UEFBBlueprintLibrary::DatabaseShallow(const FEFBDatabaseQuery& Query, bool bShallow)
{
	FEFBDatabaseQuery Copy = Query;
	Copy.bShallow = bShallow;
	return Copy;
}

// ─── Remote Config Blueprint Helpers ───────────────────────────────────────────

FEFBError UEFBBlueprintLibrary::SetRemoteConfigCustomSignals(UObject* WorldContextObject, const TMap<FString, FString>& Signals)
{
	UEFBRemoteConfigSubsystem* Rc = EF::GetGameInstanceSubsystem<UEFBRemoteConfigSubsystem>(WorldContextObject);
	if (!Rc)
	{
		return FEFBError::NotAvailable(EEFBService::RemoteConfig, TEXT("UEFBRemoteConfigSubsystem is not available."));
	}
	return Rc->SetCustomSignals(Signals);
}

bool UEFBBlueprintLibrary::GetRemoteConfigJsonValue(UObject* WorldContextObject, const FString& Key, FEFBValue& OutValue)
{
	OutValue = FEFBValue::MakeNull();
	UEFBRemoteConfigSubsystem* Rc = EF::GetGameInstanceSubsystem<UEFBRemoteConfigSubsystem>(WorldContextObject);
	if (!Rc)
	{
		return false;
	}
	const TSharedPtr<FJsonObject> Obj = Rc->GetJsonObject(Key);
	if (!Obj.IsValid())
	{
		return false;
	}
	return EFBCodecs::DatabaseJsonToValue(MakeShared<FJsonValueObject>(Obj), OutValue);
}

// ─── Firestore Query & Filter Builders ─────────────────────────────────────────

FEFBFilter UEFBBlueprintLibrary::FilterField(const FString& FieldPath, EEFBFilterOp Op, const FEFBValue& Value) { return FEFBFilter::Field(FieldPath, Op, Value); }
FEFBFilter UEFBBlueprintLibrary::FilterAnd(const TArray<FEFBFilter>& Filters) { return FEFBFilter::And(Filters); }
FEFBFilter UEFBBlueprintLibrary::FilterOr(const TArray<FEFBFilter>& Filters) { return FEFBFilter::Or(Filters); }
FEFBFirestoreQuery UEFBBlueprintLibrary::QueryCollection(const FString& CollectionPath) { return FEFBFirestoreQuery::Collection(CollectionPath); }
FEFBFirestoreQuery UEFBBlueprintLibrary::QueryCollectionGroup(const FString& CollectionId) { return FEFBFirestoreQuery::CollectionGroup(CollectionId); }
FEFBFirestoreQuery UEFBBlueprintLibrary::WhereFilter(const FEFBFirestoreQuery& Query, const FEFBFilter& Filter) { return Query.Where(Filter); }
FEFBFirestoreQuery UEFBBlueprintLibrary::WhereField(const FEFBFirestoreQuery& Query, const FString& FieldPath, EEFBFilterOp Op, const FEFBValue& Value) { return Query.WhereField(FieldPath, Op, Value); }
FEFBFirestoreQuery UEFBBlueprintLibrary::WhereEqual(const FEFBFirestoreQuery& Query, const FString& FieldPath, const FEFBValue& Value) { return Query.WhereField(FieldPath, EEFBFilterOp::Equal, Value); }
FEFBFirestoreQuery UEFBBlueprintLibrary::OrderBy(const FEFBFirestoreQuery& Query, const FString& FieldPath, EEFBOrderDirection Direction) { return Query.OrderBy(FieldPath, Direction); }
FEFBFirestoreQuery UEFBBlueprintLibrary::Limit(const FEFBFirestoreQuery& Query, int32 LimitCount) { return Query.Limit(LimitCount); }
FEFBFirestoreQuery UEFBBlueprintLibrary::LimitToLast(const FEFBFirestoreQuery& Query, int32 LimitCount) { return Query.LimitToLast(LimitCount); }
FEFBFirestoreQuery UEFBBlueprintLibrary::StartAt(const FEFBFirestoreQuery& Query, const TArray<FEFBValue>& Values) { return Query.StartAt(Values); }
FEFBFirestoreQuery UEFBBlueprintLibrary::StartAfter(const FEFBFirestoreQuery& Query, const TArray<FEFBValue>& Values) { return Query.StartAfter(Values); }
FEFBFirestoreQuery UEFBBlueprintLibrary::EndAt(const FEFBFirestoreQuery& Query, const TArray<FEFBValue>& Values) { return Query.EndAt(Values); }
FEFBFirestoreQuery UEFBBlueprintLibrary::EndBefore(const FEFBFirestoreQuery& Query, const TArray<FEFBValue>& Values) { return Query.EndBefore(Values); }
FEFBFirestoreQuery UEFBBlueprintLibrary::SelectFields(const FEFBFirestoreQuery& Query, const TArray<FString>& FieldPaths) { return Query.Select(FieldPaths); }
FEFBAggregationSpec UEFBBlueprintLibrary::MakeCountAggregation(const FString& Alias, int64 UpTo) { return FEFBAggregationSpec::Count(Alias, UpTo); }
FEFBAggregationSpec UEFBBlueprintLibrary::MakeSumAggregation(const FString& FieldPath, const FString& Alias) { return FEFBAggregationSpec::Sum(FieldPath, Alias); }
FEFBAggregationSpec UEFBBlueprintLibrary::MakeAvgAggregation(const FString& FieldPath, const FString& Alias) { return FEFBAggregationSpec::Avg(FieldPath, Alias); }

// ─── Auth Credentials & Errors ─────────────────────────────────────────────────

FEFBCredential UEFBBlueprintLibrary::MakeCustomTokenCredential(const FString& CustomToken, const FString& AccountFingerprint)
{
	return FEFBCredential::MakeCustomToken(CustomToken, AccountFingerprint);
}

FEFBCredential UEFBBlueprintLibrary::MakeEmailPasswordCredential(const FString& Email, const FString& Password, const FString& AccountFingerprint)
{
	return FEFBCredential::MakeEmailPassword(Email, Password, AccountFingerprint);
}

FEFBCredential UEFBBlueprintLibrary::MakeIdpTokenCredential(const FString& ProviderId, const FString& IdToken, const FString& AccessToken, const FString& RawNonce, const FString& AccountFingerprint)
{
	return FEFBCredential::MakeIdpToken(ProviderId, IdToken, AccessToken, RawNonce, AccountFingerprint);
}

bool UEFBBlueprintLibrary::IsFirebaseErrorOk(const FEFBError& Error) { return Error.IsOk(); }
FString UEFBBlueprintLibrary::FirebaseErrorToString(const FEFBError& Error) { return Error.ToString(); }

// ─── USTRUCT <-> Firestore Document CustomThunks ───────────────────────────────

bool UEFBBlueprintLibrary::StructToFirestoreDocumentGeneric(const UScriptStruct* StructType, const void* StructData, FEFBDocument& OutDocument, FEFBError& OutError, EEFBFieldNaming Naming)
{
	OutDocument = FEFBDocument();
	if (!StructType || !StructData)
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Invalid struct passed to StructToFirestoreDocument."));
		return false;
	}
	OutError = EFBCodecs::StructToFieldMap(StructType, StructData, OutDocument.Fields, Naming);
	OutDocument.bExists = OutError.IsOk();
	return OutError.IsOk();
}

bool UEFBBlueprintLibrary::FirestoreDocumentToStructGeneric(const FEFBDocument& Document, const UScriptStruct* StructType, void* StructData, FEFBError& OutError)
{
	if (!StructType || !StructData)
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Invalid target struct passed to FirestoreDocumentToStruct."));
		return false;
	}
	if (!Document.bExists)
	{
		OutError = FEFBError::Make(EEFBService::Firestore, EFBResultCodes::NotFound, TEXT("Firestore document does not exist."));
		return false;
	}
	OutError = EFBCodecs::FieldMapToStruct(Document.Fields, StructType, StructData);
	return OutError.IsOk();
}

DEFINE_FUNCTION(UEFBBlueprintLibrary::execStructToFirestoreDocument)
{
	Stack.MostRecentProperty = nullptr;
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FStructProperty>(nullptr);
	const FStructProperty* StructProp = CastField<FStructProperty>(Stack.MostRecentProperty);
	const void* StructData = Stack.MostRecentPropertyAddress;

	P_GET_STRUCT_REF(FEFBDocument, OutDocument);
	P_GET_STRUCT_REF(FEFBError, OutError);
	P_GET_ENUM(EEFBFieldNaming, Naming);
	P_FINISH;

	if (!StructProp || !StructData)
	{
		const FBlueprintExceptionInfo ExceptionInfo(EBlueprintExceptionType::AccessViolation,
			LOCTEXT("StructToDoc_NoStruct", "Struct To Firestore Document needs a struct connected to its Struct pin."));
		FBlueprintCoreDelegates::ThrowScriptException(Context, Stack, ExceptionInfo);
		OutError = FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Missing struct input."));
		*static_cast<bool*>(RESULT_PARAM) = false;
		return;
	}

	P_NATIVE_BEGIN;
	*static_cast<bool*>(RESULT_PARAM) = StructToFirestoreDocumentGeneric(StructProp->Struct, StructData, OutDocument, OutError, Naming);
	P_NATIVE_END;
}

DEFINE_FUNCTION(UEFBBlueprintLibrary::execFirestoreDocumentToStruct)
{
	P_GET_STRUCT_REF(FEFBDocument, Document);

	Stack.MostRecentProperty = nullptr;
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FStructProperty>(nullptr);
	const FStructProperty* StructProp = CastField<FStructProperty>(Stack.MostRecentProperty);
	void* StructData = Stack.MostRecentPropertyAddress;

	P_GET_STRUCT_REF(FEFBError, OutError);
	P_FINISH;

	if (!StructProp || !StructData)
	{
		const FBlueprintExceptionInfo ExceptionInfo(EBlueprintExceptionType::AccessViolation,
			LOCTEXT("DocToStruct_NoStruct", "Firestore Document To Struct needs a struct variable connected to its Out Struct pin."));
		FBlueprintCoreDelegates::ThrowScriptException(Context, Stack, ExceptionInfo);
		OutError = FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Missing struct output."));
		*static_cast<bool*>(RESULT_PARAM) = false;
		return;
	}

	P_NATIVE_BEGIN;
	*static_cast<bool*>(RESULT_PARAM) = FirestoreDocumentToStructGeneric(Document, StructProp->Struct, StructData, OutError);
	P_NATIVE_END;
}

#undef LOCTEXT_NAMESPACE
