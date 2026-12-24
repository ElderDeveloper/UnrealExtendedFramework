// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Rest/EFBRestFirestoreBackend.h"

#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "EFBChecks.h"
#include "EFBCodecs.h"
#include "EFBRestEndpoints.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace EFBRestFirestorePrivate
{
	FString ResolveDb(const FString& DatabaseId)
	{
		return DatabaseId.IsEmpty() ? TEXT("(default)") : DatabaseId;
	}

	FString ParentDocumentPathFromQuery(const FEFBFirestoreQuery& Query)
	{
		if (Query.bCollectionGroup || Query.CollectionPath.IsEmpty())
		{
			return FString();
		}
		FString Clean = Query.CollectionPath;
		while (Clean.StartsWith(TEXT("/"))) Clean.RightChopInline(1);
		while (Clean.EndsWith(TEXT("/"))) Clean.LeftChopInline(1);
		int32 LastSlash = INDEX_NONE;
		return (Clean.FindLastChar(TEXT('/'), LastSlash) && LastSlash > 0) ? Clean.Left(LastSlash) : FString();
	}

	void ApplyPreconditions(const FEFBWriteOptions& Options, TMap<FString, FString>& Params)
	{
		if (Options.bHasPreconditionExists)
		{
			Params.Add(TEXT("currentDocument.exists"), Options.bPreconditionExists ? TEXT("true") : TEXT("false"));
		}
		else if (Options.bHasPreconditionUpdateTime)
		{
			Params.Add(TEXT("currentDocument.updateTime"), Options.PreconditionUpdateTime.TruncatedToMicroseconds().ToRfc3339());
		}
	}

	void DeferCallback(TFunction<void()> Fn)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Fn = MoveTemp(Fn)](float) mutable
		{
			if (Fn) Fn();
			return false;
		}), 0.f);
	}
}

FEFBRestFirestoreBackend::FEFBRestFirestoreBackend(FString InProjectId, TSharedRef<FEFBRestClient> InRestClient)
	: ProjectId(MoveTemp(InProjectId))
	, RestClient(MoveTemp(InRestClient))
{
}

FEFBBackendCapabilities FEFBRestFirestoreBackend::GetCapabilities() const
{
	// Firestore offers no listeners or offline persistence over REST (§8.3).
	return FEFBBackendCapabilities();
}

void FEFBRestFirestoreBackend::GetDocument(const FString& DocumentPath, const FEFBGetOptions& Options, TFunction<void(const FEFBError&, const FEFBDocument&)> OnDone, const FString& DatabaseId)
{
	if (Options.Source == EEFBGetSource::Cache)
	{
		EFBRestFirestorePrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
		{
			if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Cache reads require the Native back end.")), FEFBDocument());
		});
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::FirestoreDocumentUrl(ProjectId, EFBRestFirestorePrivate::ResolveDb(DatabaseId), DocumentPath);
	if (Options.TimeoutSeconds > 0.f) Req.Http.TimeoutSeconds = Options.TimeoutSeconds;

	RestClient->Send(Req, [WeakThis = AsWeak(), OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBDocument());
			return;
		}
		if (Resp.Body.Len() > 65536)
		{
			FString BodyCopy = Resp.Body;
			Async(EAsyncExecution::ThreadPool, [WeakThis, BodyCopy = MoveTemp(BodyCopy), OnDone = MoveTemp(OnDone)]() mutable
			{
				TSharedPtr<FJsonObject> Root;
				const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(BodyCopy);
				FEFBDocument Doc;
				const bool bParsed = FJsonSerializer::Deserialize(Reader, Root) && EFBCodecs::FirestoreDocumentJsonToDocument(Root, Doc);
				AsyncTask(ENamedThreads::GameThread, [WeakThis, bParsed, Doc = MoveTemp(Doc), OnDone = MoveTemp(OnDone)]() mutable
				{
					if (!WeakThis.IsValid())
					{
						if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Firestore), FEFBDocument());
						return;
					}
					if (!bParsed)
					{
						if (OnDone) OnDone(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("Failed to parse Firestore document JSON.")), FEFBDocument());
						return;
					}
					if (OnDone) OnDone(FEFBError::Ok(EEFBService::Firestore), Doc);
				});
			});
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		FEFBDocument Doc;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !EFBCodecs::FirestoreDocumentJsonToDocument(Root, Doc))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("Failed to parse Firestore document JSON.")), FEFBDocument());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Firestore), Doc);
	});
}

void FEFBRestFirestoreBackend::SetDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId)
{
	const FString Db = EFBRestFirestorePrivate::ResolveDb(DatabaseId);
	FString Url = EFBRestEndpoints::FirestoreDocumentUrl(ProjectId, Db, DocumentPath);

	if (Options.bMerge || Options.MergeFields.Num() > 0)
	{
		TArray<FString> Mask = Options.MergeFields;
		if (Mask.Num() == 0)
		{
			Fields.GetKeys(Mask);
		}
		if (Mask.Num() == 0)
		{
			// Empty merge must never send a mask-less PATCH (which would wipe the entire document).
			// CommitBatch writes updateMask: { fieldPaths: [] } to preserve existing fields.
			FEFBWriteBatch EmptyMergeBatch;
			FEFBWriteOp Op;
			Op.Kind = EEFBWriteOpKind::Set;
			Op.DocumentPath = DocumentPath;
			Op.Fields = Fields;
			Op.Options = Options;
			EmptyMergeBatch.Operations.Add(MoveTemp(Op));
			CommitBatch(EmptyMergeBatch, MoveTemp(OnDone), DatabaseId);
			return;
		}
		for (FString& Path : Mask)
		{
			FString Formatted, Err;
			if (EFBChecks::ParseAndFormatFieldPath(Path, Formatted, Err))
			{
				Path = Formatted;
			}
		}
		Url = EFBRestEndpoints::AppendRepeatedQueryParam(Url, TEXT("updateMask.fieldPaths"), Mask);
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsWrite = true;
	Req.WriteOrderKey = TEXT("fs:") + Db + TEXT(":") + DocumentPath;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Patch;
	Req.Http.Url = Url;
	if (Options.TimeoutSeconds > 0.f) Req.Http.TimeoutSeconds = Options.TimeoutSeconds;
	EFBRestFirestorePrivate::ApplyPreconditions(Options, Req.Http.QueryParameters);
	Req.Http.Body = EFBCodecs::SerializeJsonObject(EFBCodecs::FieldsToFirestoreDocumentJson(Fields));

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (OnDone) OnDone(Resp.Error);
	});
}

void FEFBRestFirestoreBackend::UpdateDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId)
{
	FEFBWriteBatch Batch;
	FEFBWriteOp Op;
	Op.Kind = EEFBWriteOpKind::Update;
	Op.DocumentPath = DocumentPath;
	Op.Fields = Fields;
	Op.Transforms = Transforms;
	Op.Options = Options;
	if (!Op.Options.bHasPreconditionExists && !Op.Options.bHasPreconditionUpdateTime)
	{
		Op.Options.bHasPreconditionExists = true;
		Op.Options.bPreconditionExists = true;
	}
	Batch.Operations.Add(MoveTemp(Op));
	CommitBatch(Batch, MoveTemp(OnDone), DatabaseId);
}

void FEFBRestFirestoreBackend::AddDocument(const FString& CollectionPath, const TMap<FString, FEFBValue>& Fields, TFunction<void(const FEFBError&, const FString& NewDocumentPath)> OnDone, const FString& DatabaseId)
{
	// Generate AutoId on the client and write with exists=false so retries are safe (§11.3).
	FString CleanCol = CollectionPath;
	while (CleanCol.StartsWith(TEXT("/"))) CleanCol.RightChopInline(1);
	while (CleanCol.EndsWith(TEXT("/"))) CleanCol.LeftChopInline(1);

	const FString AutoId = EFBRestEndpoints::GenerateFirestoreAutoId();
	const FString DocPath = CleanCol + TEXT("/") + AutoId;
	const FString Db = EFBRestFirestorePrivate::ResolveDb(DatabaseId);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsWrite = true;
	Req.WriteOrderKey = TEXT("fs:") + Db + TEXT(":") + DocPath;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Patch;
	Req.Http.Url = EFBRestEndpoints::FirestoreDocumentUrl(ProjectId, Db, DocPath);
	Req.Http.QueryParameters.Add(TEXT("currentDocument.exists"), TEXT("false"));
	Req.Http.Body = EFBCodecs::SerializeJsonObject(EFBCodecs::FieldsToFirestoreDocumentJson(Fields));

	RestClient->Send(Req, [DocPath, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		// ALREADY_EXISTS on a retry (>1 attempt) counts as Applied (§11.3).
		if (!Resp.IsOk() && Resp.Attempts > 1 && Resp.Error.HasCode(EFBResultCodes::AlreadyExists))
		{
			if (OnDone) OnDone(FEFBError::Ok(EEFBService::Firestore), DocPath);
			return;
		}
		if (OnDone) OnDone(Resp.Error, Resp.IsOk() ? DocPath : FString());
	});
}

void FEFBRestFirestoreBackend::DeleteDocument(const FString& DocumentPath, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId)
{
	const FString Db = EFBRestFirestorePrivate::ResolveDb(DatabaseId);
	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsWrite = true;
	Req.WriteOrderKey = TEXT("fs:") + Db + TEXT(":") + DocumentPath;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Delete;
	Req.Http.Url = EFBRestEndpoints::FirestoreDocumentUrl(ProjectId, Db, DocumentPath);
	if (Options.TimeoutSeconds > 0.f) Req.Http.TimeoutSeconds = Options.TimeoutSeconds;
	EFBRestFirestorePrivate::ApplyPreconditions(Options, Req.Http.QueryParameters);

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (OnDone) OnDone(Resp.Error);
	});
}

void FEFBRestFirestoreBackend::CommitBatch(const FEFBWriteBatch& Batch, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId)
{
	bool bHasNonIdempotent = false;
	float MaxTimeout = 0.f;
	FString CommonDocPath;
	bool bSingleDoc = (Batch.Operations.Num() > 0);
	for (const FEFBWriteOp& Op : Batch.Operations)
	{
		MaxTimeout = FMath::Max(MaxTimeout, Op.Options.TimeoutSeconds);
		if (CommonDocPath.IsEmpty())
		{
			CommonDocPath = Op.DocumentPath;
		}
		else if (CommonDocPath != Op.DocumentPath)
		{
			bSingleDoc = false;
		}
		for (const FEFBFieldTransform& Tf : Op.Transforms)
		{
			if (!Tf.IsIdempotent()) bHasNonIdempotent = true;
		}
	}

	const FString Db = EFBRestFirestorePrivate::ResolveDb(DatabaseId);
	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsWrite = true;
	Req.RetryKind = bHasNonIdempotent ? EEFBRetryKind::NonIdempotentWrite : EEFBRetryKind::IdempotentWrite;
	if (bSingleDoc && !CommonDocPath.IsEmpty())
	{
		Req.WriteOrderKey = TEXT("fs:") + Db + TEXT(":") + CommonDocPath;
	}
	else if (Batch.Operations.Num() > 0)
	{
		Req.WriteOrderKey = TEXT("fs:") + Db + TEXT(":__batch__");
	}
	if (MaxTimeout > 0.f) Req.Http.TimeoutSeconds = MaxTimeout;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreCommitUrl(ProjectId, Db);
	Req.Http.Body = EFBRestEndpoints::BuildFirestoreCommitBody(ProjectId, Db, Batch);

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (OnDone) OnDone(Resp.Error);
	});
}

void FEFBRestFirestoreBackend::RunQuery(const FEFBFirestoreQuery& Query, const FEFBQueryOptions& Options, TFunction<void(const FEFBError&, const FEFBQueryResult&)> OnDone, const FString& DatabaseId)
{
	if (Options.Source == EEFBGetSource::Cache)
	{
		EFBRestFirestorePrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
		{
			if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Cache queries require the Native back end.")), FEFBQueryResult());
		});
		return;
	}

	const FString Db = EFBRestFirestorePrivate::ResolveDb(DatabaseId);
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetObjectField(TEXT("structuredQuery"), EFBCodecs::QueryToStructuredQueryJson(Query));

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreRunQueryUrl(ProjectId, Db, EFBRestFirestorePrivate::ParentDocumentPathFromQuery(Query));
	if (Options.TimeoutSeconds > 0.f) Req.Http.TimeoutSeconds = Options.TimeoutSeconds;
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [WeakThis = AsWeak(), bReverse = Query.bLimitToLast, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBQueryResult());
			return;
		}
		if (Resp.Body.Len() > 65536)
		{
			FString BodyCopy = Resp.Body;
			Async(EAsyncExecution::ThreadPool, [WeakThis, bReverse, BodyCopy = MoveTemp(BodyCopy), OnDone = MoveTemp(OnDone)]() mutable
			{
				FEFBQueryResult Result;
				const bool bParsed = EFBCodecs::ParseRunQueryResponse(BodyCopy, Result);
				if (bParsed && bReverse && Result.Documents.Num() > 1)
				{
					Algo::Reverse(Result.Documents);
				}
				AsyncTask(ENamedThreads::GameThread, [WeakThis, bParsed, Result = MoveTemp(Result), OnDone = MoveTemp(OnDone)]() mutable
				{
					if (!WeakThis.IsValid())
					{
						if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Firestore), FEFBQueryResult());
						return;
					}
					if (!bParsed)
					{
						if (OnDone) OnDone(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("Invalid or truncated runQuery JSON array.")), FEFBQueryResult());
						return;
					}
					if (OnDone) OnDone(FEFBError::Ok(EEFBService::Firestore), Result);
				});
			});
			return;
		}
		FEFBQueryResult Result;
		if (!EFBCodecs::ParseRunQueryResponse(Resp.Body, Result))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("Invalid or truncated runQuery JSON array.")), FEFBQueryResult());
			return;
		}
		if (bReverse && Result.Documents.Num() > 1)
		{
			Algo::Reverse(Result.Documents);
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Firestore), Result);
	});
}

void FEFBRestFirestoreBackend::RunAggregationQuery(const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations, TFunction<void(const FEFBError&, const FEFBAggregationResult&)> OnDone, const FString& DatabaseId)
{
	const FString Db = EFBRestFirestorePrivate::ResolveDb(DatabaseId);
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetObjectField(TEXT("structuredAggregationQuery"), EFBCodecs::QueryToAggregationQueryJson(Query, Aggregations));

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreRunAggregationQueryUrl(ProjectId, Db, EFBRestFirestorePrivate::ParentDocumentPathFromQuery(Query));
	Req.Http.TimeoutSeconds = 60.f; // Firestore aggregation ceiling (§8.3)
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBAggregationResult());
			return;
		}
		FEFBAggregationResult Result;
		if (!EFBCodecs::ParseAggregationResponse(Resp.Body, Result))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("Invalid aggregation response.")), FEFBAggregationResult());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Firestore), Result);
	});
}

void FEFBRestFirestoreBackend::BeginTransaction(const FString& DatabaseId, const FString& RetryTransactionId, float TimeoutSeconds, TFunction<void(const FEFBError&, const FString& TxId)> OnDone)
{
	const TSharedRef<FJsonObject> ReadWrite = MakeShared<FJsonObject>();
	if (!RetryTransactionId.IsEmpty())
	{
		ReadWrite->SetStringField(TEXT("retryTransaction"), RetryTransactionId);
	}
	const TSharedRef<FJsonObject> Options = MakeShared<FJsonObject>();
	Options->SetObjectField(TEXT("readWrite"), ReadWrite);
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetObjectField(TEXT("options"), Options);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreBeginTransactionUrl(ProjectId, DatabaseId);
	if (TimeoutSeconds > 0.f) Req.Http.TimeoutSeconds = TimeoutSeconds;
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FString());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		FString TxId;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid() || !Root->TryGetStringField(TEXT("transaction"), TxId))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("beginTransaction missing transaction id.")), FString());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Firestore), TxId);
	});
}

void FEFBRestFirestoreBackend::BatchGetInTransaction(const FString& DatabaseId, const FString& TxId, const TArray<FString>& ReadPaths, float TimeoutSeconds, TFunction<void(const FEFBError&, const TMap<FString, FEFBDocument>& Docs)> OnDone)
{
	if (ReadPaths.Num() == 0)
	{
		EFBRestFirestorePrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
		{
			if (OnDone) OnDone(FEFBError::Ok(EEFBService::Firestore), {});
		});
		return;
	}

	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Arr;
	for (const FString& Path : ReadPaths)
	{
		Arr.Add(MakeShared<FJsonValueString>(EFBRestEndpoints::FirestoreDocumentResourceName(ProjectId, DatabaseId, Path)));
	}
	Body->SetArrayField(TEXT("documents"), Arr);
	Body->SetStringField(TEXT("transaction"), TxId);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreBatchGetUrl(ProjectId, DatabaseId);
	if (TimeoutSeconds > 0.f) Req.Http.TimeoutSeconds = TimeoutSeconds;
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, {});
			return;
		}
		TArray<TSharedPtr<FJsonValue>> Items;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Items))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("Truncated batchGet array.")), {});
			return;
		}
		TMap<FString, FEFBDocument> OutMap;
		for (const TSharedPtr<FJsonValue>& Val : Items)
		{
			if (!Val.IsValid() || !Val->AsObject().IsValid()) continue;
			const TSharedPtr<FJsonObject>* Found = nullptr;
			FString Missing;
			if (Val->AsObject()->TryGetObjectField(TEXT("found"), Found) && Found && Found->IsValid())
			{
				FEFBDocument Doc;
				if (EFBCodecs::FirestoreDocumentJsonToDocument(*Found, Doc))
				{
					OutMap.Add(Doc.Path, MoveTemp(Doc));
				}
			}
			else if (Val->AsObject()->TryGetStringField(TEXT("missing"), Missing))
			{
				FEFBDocument MissingDoc;
				MissingDoc.Path = EFBCodecs::ExtractRelativeDocumentPath(Missing);
				MissingDoc.bExists = false;
				OutMap.Add(MissingDoc.Path, MoveTemp(MissingDoc));
			}
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Firestore), OutMap);
	});
}

void FEFBRestFirestoreBackend::CommitInTransaction(const FString& DatabaseId, const FString& TxId, const FEFBWriteBatch& Batch, float TimeoutSeconds, TFunction<void(const FEFBError&)> OnDone)
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::NonIdempotentWrite; // Transaction loop retries on ABORTED (§11.7)
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreCommitUrl(ProjectId, DatabaseId);
	if (TimeoutSeconds > 0.f) Req.Http.TimeoutSeconds = TimeoutSeconds;
	Req.Http.Body = EFBRestEndpoints::BuildFirestoreCommitBody(ProjectId, DatabaseId, Batch, TxId);

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (OnDone) OnDone(Resp.Error);
	});
}

void FEFBRestFirestoreBackend::RollbackTransaction(const FString& DatabaseId, const FString& TxId)
{
	if (TxId.IsEmpty()) return;
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("transaction"), TxId);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreRollbackUrl(ProjectId, DatabaseId);
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);
	RestClient->Send(Req, nullptr);
}

void FEFBRestFirestoreBackend::RunTransaction(
	const TArray<FString>& ReadPaths,
	TFunction<FEFBError(const TMap<FString, FEFBDocument>& Reads, FEFBWriteBatch& OutWrites)> Mutator,
	TFunction<void(const FEFBError&)> OnDone,
	const FString& DatabaseId,
	const FEFBWriteOptions& Options)
{
	struct FTxRunner : public TSharedFromThis<FTxRunner>
	{
		TWeakPtr<FEFBRestFirestoreBackend> WeakBackend;
		FString Db;
		TArray<FString> ReadPaths;
		float TimeoutSeconds = 0.f;
		TFunction<FEFBError(const TMap<FString, FEFBDocument>&, FEFBWriteBatch&)> Mutator;
		TFunction<void(const FEFBError&)> OnDone;
		int32 AttemptIndex = 0;
		int32 AttemptsLeft = 5;

		void ScheduleRetry(const FString& RetryTxId)
		{
			const float BaseBackoffSeconds = FMath::Min(0.4f, 0.05f * static_cast<float>(1 << FMath::Clamp(AttemptIndex, 0, 3)));
			const float BackoffSeconds = BaseBackoffSeconds * FMath::FRandRange(0.5f, 1.5f);
			++AttemptIndex;
			TSharedRef<FTxRunner> Runner = AsShared();
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Runner, RetryTxId](float)
			{
				Runner->StartAttempt(RetryTxId);
				return false;
			}), BackoffSeconds);
		}

		void StartAttempt(const FString& PreviousTxId)
		{
			TSharedPtr<FEFBRestFirestoreBackend> BE = WeakBackend.Pin();
			if (!BE.IsValid())
			{
				if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Firestore));
				return;
			}
			TSharedRef<FTxRunner> Runner = AsShared();
			BE->BeginTransaction(Db, PreviousTxId, TimeoutSeconds, [Runner](const FEFBError& BeginErr, const FString& TxId)
			{
				TSharedPtr<FEFBRestFirestoreBackend> Inner = Runner->WeakBackend.Pin();
				if (!Inner.IsValid())
				{
					if (Runner->OnDone) Runner->OnDone(FEFBError::Cancelled(EEFBService::Firestore));
					return;
				}
				if (!BeginErr.IsOk())
				{
					if (Runner->OnDone) Runner->OnDone(BeginErr);
					return;
				}
				Inner->BatchGetInTransaction(Runner->Db, TxId, Runner->ReadPaths, Runner->TimeoutSeconds, [Runner, TxId](const FEFBError& GetErr, const TMap<FString, FEFBDocument>& Docs)
				{
					TSharedPtr<FEFBRestFirestoreBackend> Inner2 = Runner->WeakBackend.Pin();
					if (!Inner2.IsValid())
					{
						if (Runner->OnDone) Runner->OnDone(FEFBError::Cancelled(EEFBService::Firestore));
						return;
					}
					if (!GetErr.IsOk())
					{
						if (GetErr.HasCode(EFBResultCodes::Aborted) && --Runner->AttemptsLeft > 0)
						{
							Runner->ScheduleRetry(TxId);
							return;
						}
						Inner2->RollbackTransaction(Runner->Db, TxId);
						if (Runner->OnDone) Runner->OnDone(GetErr);
						return;
					}

					FEFBWriteBatch Writes;
					const FEFBError MutErr = Runner->Mutator(Docs, Writes);
					if (!MutErr.IsOk())
					{
						Inner2->RollbackTransaction(Runner->Db, TxId);
						if (Runner->OnDone) Runner->OnDone(MutErr);
						return;
					}

					const FEFBError BatchCheck = EFBChecks::ValidateFirestoreBatch(Writes);
					if (!BatchCheck.IsOk())
					{
						Inner2->RollbackTransaction(Runner->Db, TxId);
						if (Runner->OnDone) Runner->OnDone(BatchCheck);
						return;
					}

					Inner2->CommitInTransaction(Runner->Db, TxId, Writes, Runner->TimeoutSeconds, [Runner, TxId](const FEFBError& CommitErr)
					{
						TSharedPtr<FEFBRestFirestoreBackend> Inner3 = Runner->WeakBackend.Pin();
						if (CommitErr.IsOk())
						{
							if (Runner->OnDone) Runner->OnDone(CommitErr);
							return;
						}
						if (CommitErr.HasCode(EFBResultCodes::Aborted) && --Runner->AttemptsLeft > 0 && Inner3.IsValid())
						{
							// Retry with retryTransaction id and bounded backoff (§11.7)
							Runner->ScheduleRetry(TxId);
							return;
						}
						if (Inner3.IsValid())
						{
							Inner3->RollbackTransaction(Runner->Db, TxId);
						}
						if (Runner->OnDone) Runner->OnDone(CommitErr);
					});
				});
			});
		}
	};

	TSharedRef<FTxRunner> Runner = MakeShared<FTxRunner>();
	Runner->WeakBackend = AsWeak();
	Runner->Db = EFBRestFirestorePrivate::ResolveDb(DatabaseId);
	Runner->ReadPaths = ReadPaths;
	Runner->TimeoutSeconds = Options.TimeoutSeconds;
	Runner->Mutator = MoveTemp(Mutator);
	Runner->OnDone = MoveTemp(OnDone);
	Runner->StartAttempt(FString());
}

FEFBListenerHandle FEFBRestFirestoreBackend::ListenToDocument(const FString&, const FEFBListenOptions&, TFunction<void(const FEFBError&, const FEFBSnapshot&)> OnSnapshot, const FString&)
{
	EFBRestFirestorePrivate::DeferCallback([OnSnapshot = MoveTemp(OnSnapshot)]() mutable
	{
		if (OnSnapshot) OnSnapshot(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Firestore listeners require the Native back end.")), FEFBSnapshot());
	});
	return FEFBListenerHandle();
}

FEFBListenerHandle FEFBRestFirestoreBackend::ListenToQuery(const FEFBFirestoreQuery&, const FEFBListenOptions&, TFunction<void(const FEFBError&, const FEFBSnapshot&)> OnSnapshot, const FString&)
{
	EFBRestFirestorePrivate::DeferCallback([OnSnapshot = MoveTemp(OnSnapshot)]() mutable
	{
		if (OnSnapshot) OnSnapshot(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Firestore listeners require the Native back end.")), FEFBSnapshot());
	});
	return FEFBListenerHandle();
}

void FEFBRestFirestoreBackend::SetNetworkEnabled(bool, TFunction<void(const FEFBError&)> OnDone, const FString&)
{
	EFBRestFirestorePrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
	{
		if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Offline cache control requires the Native back end.")));
	});
}

void FEFBRestFirestoreBackend::WaitForPendingWrites(TFunction<void(const FEFBError&)> OnDone, const FString&)
{
	EFBRestFirestorePrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
	{
		if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("WaitForPendingWrites requires the Native back end.")));
	});
}

void FEFBRestFirestoreBackend::ClearPersistence(TFunction<void(const FEFBError&)> OnDone, const FString&)
{
	EFBRestFirestorePrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
	{
		if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("ClearPersistence requires the Native back end.")));
	});
}
