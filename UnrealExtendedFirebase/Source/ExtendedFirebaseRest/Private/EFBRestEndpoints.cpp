// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBRestEndpoints.h"

#include "Dom/JsonObject.h"
#include "EFBChecks.h"
#include "EFBCodecs.h"
#include "EFBJwtDecode.h"
#include "HAL/CriticalSection.h"
#include "Http/EFHttpClient.h"
#include "Misc/Guid.h"
#include "Misc/ScopeLock.h"

namespace EFBRestEndpointsPrivate
{
	FString TrimSlashes(const FString& Path)
	{
		FString Out = Path;
		while (Out.StartsWith(TEXT("/"))) Out.RightChopInline(1);
		while (Out.EndsWith(TEXT("/"))) Out.LeftChopInline(1);
		return Out;
	}

	FString EncodePathSegments(const FString& SlashPath)
	{
		TArray<FString> Parts;
		TrimSlashes(SlashPath).ParseIntoArray(Parts, TEXT("/"), true);
		for (FString& Part : Parts)
		{
			Part = EFBChecks::PercentEncodeSegment(Part);
		}
		return FString::Join(Parts, TEXT("/"));
	}

	void FillWritePrecondition(const FEFBWriteOptions& Options, const TSharedRef<FJsonObject>& WriteObj)
	{
		if (Options.bHasPreconditionExists || Options.bHasPreconditionUpdateTime)
		{
			const TSharedRef<FJsonObject> Precond = MakeShared<FJsonObject>();
			if (Options.bHasPreconditionExists)
			{
				Precond->SetBoolField(TEXT("exists"), Options.bPreconditionExists);
			}
			else if (Options.bHasPreconditionUpdateTime)
			{
				Precond->SetStringField(TEXT("updateTime"), Options.PreconditionUpdateTime.TruncatedToMicroseconds().ToRfc3339());
			}
			WriteObj->SetObjectField(TEXT("currentDocument"), Precond);
		}
	}
}

FString EFBRestEndpoints::IdentityToolkitUser(const FString& Method)
{
	return FString::Printf(TEXT("https://identitytoolkit.googleapis.com/v1/accounts:%s"), *Method);
}

FString EFBRestEndpoints::SecureToken()
{
	return TEXT("https://securetoken.googleapis.com/v1/token");
}

FString EFBRestEndpoints::IdentityToolkitAdmin(const FString& ProjectId, const FString& PathSuffix)
{
	return FString::Printf(TEXT("https://identitytoolkit.googleapis.com/v1/projects/%s/%s"),
		*EFBChecks::PercentEncodeSegment(ProjectId), *EFBRestEndpointsPrivate::TrimSlashes(PathSuffix));
}

FString EFBRestEndpoints::FirestoreDatabaseRoot(const FString& ProjectId, const FString& DatabaseId)
{
	const FString Db = DatabaseId.IsEmpty() ? TEXT("(default)") : DatabaseId;
	return FString::Printf(TEXT("projects/%s/databases/%s"), *ProjectId, *Db);
}

FString EFBRestEndpoints::FirestoreDocumentResourceName(const FString& ProjectId, const FString& DatabaseId, const FString& DocumentPath)
{
	const FString Trimmed = EFBRestEndpointsPrivate::TrimSlashes(DocumentPath);
	if (Trimmed.IsEmpty())
	{
		return FirestoreDatabaseRoot(ProjectId, DatabaseId) + TEXT("/documents");
	}
	return FString::Printf(TEXT("%s/documents/%s"), *FirestoreDatabaseRoot(ProjectId, DatabaseId), *Trimmed);
}

FString EFBRestEndpoints::FirestoreDocumentUrl(const FString& ProjectId, const FString& DatabaseId, const FString& DocumentPath)
{
	const FString Db = DatabaseId.IsEmpty() ? TEXT("(default)") : DatabaseId;
	const FString EncodedDb = (Db == TEXT("(default)")) ? Db : EFHttp::UrlEncode(Db);
	const FString EncodedPath = EFBRestEndpointsPrivate::EncodePathSegments(DocumentPath);
	if (EncodedPath.IsEmpty())
	{
		return FString::Printf(TEXT("https://firestore.googleapis.com/v1/projects/%s/databases/%s/documents"),
			*EFBChecks::PercentEncodeSegment(ProjectId), *EncodedDb);
	}
	return FString::Printf(TEXT("https://firestore.googleapis.com/v1/projects/%s/databases/%s/documents/%s"),
		*EFBChecks::PercentEncodeSegment(ProjectId), *EncodedDb, *EncodedPath);
}

FString EFBRestEndpoints::AppendRepeatedQueryParam(const FString& Url, const FString& Key, const TArray<FString>& Values)
{
	if (Values.Num() == 0)
	{
		return Url;
	}
	FString Out = Url;
	FString Fragment;
	int32 FragIdx = INDEX_NONE;
	if (Out.FindChar(TEXT('#'), FragIdx))
	{
		Fragment = Out.Mid(FragIdx);
		Out.LeftInline(FragIdx);
	}
	const FString EncKey = EFHttp::UrlEncode(Key);
	const TCHAR* Sep = Out.Contains(TEXT("?")) ? (Out.EndsWith(TEXT("?")) || Out.EndsWith(TEXT("&")) ? TEXT("") : TEXT("&")) : TEXT("?");
	for (const FString& Val : Values)
	{
		Out += Sep;
		Out += EncKey;
		Out += TEXT("=");
		Out += EFHttp::UrlEncode(Val);
		Sep = TEXT("&");
	}
	return Out + Fragment;
}

FString EFBRestEndpoints::FirestoreRunQueryUrl(const FString& ProjectId, const FString& DatabaseId, const FString& ParentDocumentPath)
{
	return FirestoreDocumentUrl(ProjectId, DatabaseId, ParentDocumentPath) + TEXT(":runQuery");
}

FString EFBRestEndpoints::FirestoreRunAggregationQueryUrl(const FString& ProjectId, const FString& DatabaseId, const FString& ParentDocumentPath)
{
	return FirestoreDocumentUrl(ProjectId, DatabaseId, ParentDocumentPath) + TEXT(":runAggregationQuery");
}

FString EFBRestEndpoints::FirestoreCommitUrl(const FString& ProjectId, const FString& DatabaseId)
{
	return FirestoreDocumentUrl(ProjectId, DatabaseId, FString()) + TEXT(":commit");
}

FString EFBRestEndpoints::FirestoreBatchGetUrl(const FString& ProjectId, const FString& DatabaseId)
{
	return FirestoreDocumentUrl(ProjectId, DatabaseId, FString()) + TEXT(":batchGet");
}

FString EFBRestEndpoints::FirestoreBatchWriteUrl(const FString& ProjectId, const FString& DatabaseId)
{
	return FirestoreDocumentUrl(ProjectId, DatabaseId, FString()) + TEXT(":batchWrite");
}

FString EFBRestEndpoints::FirestoreBeginTransactionUrl(const FString& ProjectId, const FString& DatabaseId)
{
	return FirestoreDocumentUrl(ProjectId, DatabaseId, FString()) + TEXT(":beginTransaction");
}

FString EFBRestEndpoints::FirestoreRollbackUrl(const FString& ProjectId, const FString& DatabaseId)
{
	return FirestoreDocumentUrl(ProjectId, DatabaseId, FString()) + TEXT(":rollback");
}

FString EFBRestEndpoints::BuildFirestoreCommitBody(const FString& ProjectId, const FString& DatabaseId, const FEFBWriteBatch& Batch, const FString& TransactionId)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> WritesArr;

	for (const FEFBWriteOp& Op : Batch.Operations)
	{
		const FString FullName = FirestoreDocumentResourceName(ProjectId, DatabaseId, Op.DocumentPath);
		const TSharedRef<FJsonObject> WriteObj = MakeShared<FJsonObject>();

		if (Op.Kind == EEFBWriteOpKind::Delete)
		{
			WriteObj->SetStringField(TEXT("delete"), FullName);
			EFBRestEndpointsPrivate::FillWritePrecondition(Op.Options, WriteObj);
			WritesArr.Add(MakeShared<FJsonValueObject>(WriteObj));
			continue;
		}

		TArray<FString> MaskPaths;
		TArray<TSharedPtr<FJsonValue>> UpdateTransforms;
		for (const FEFBFieldTransform& Transform : Op.Transforms)
		{
			if (Transform.Type == EEFBFieldTransformType::Delete)
			{
				FString Formatted, Err;
				MaskPaths.Add(EFBChecks::ParseAndFormatFieldPath(Transform.FieldPath, Formatted, Err) ? Formatted : Transform.FieldPath);
			}
			else if (TSharedPtr<FJsonObject> TfJson = EFBCodecs::FieldTransformToFirestoreJson(Transform))
			{
				UpdateTransforms.Add(MakeShared<FJsonValueObject>(TfJson));
			}
		}

		if (Op.Kind == EEFBWriteOpKind::Transform && Op.Fields.Num() == 0 && MaskPaths.Num() == 0)
		{
			if (UpdateTransforms.Num() == 0)
			{
				continue;
			}
			const TSharedRef<FJsonObject> TfContainer = MakeShared<FJsonObject>();
			TfContainer->SetStringField(TEXT("document"), FullName);
			TfContainer->SetArrayField(TEXT("fieldTransforms"), UpdateTransforms);
			WriteObj->SetObjectField(TEXT("transform"), TfContainer);
			EFBRestEndpointsPrivate::FillWritePrecondition(Op.Options, WriteObj);
			WritesArr.Add(MakeShared<FJsonValueObject>(WriteObj));
			continue;
		}

		WriteObj->SetObjectField(TEXT("update"), EFBCodecs::FieldsToFirestoreDocumentJson(Op.Fields, FullName));

		const bool bNeedsMask = (Op.Kind == EEFBWriteOpKind::Update)
			|| Op.Options.bMerge
			|| Op.Options.MergeFields.Num() > 0;
		if (bNeedsMask)
		{
			if (Op.Options.MergeFields.Num() > 0)
			{
				for (const FString& Path : Op.Options.MergeFields)
				{
					FString Formatted, Err;
					MaskPaths.AddUnique(EFBChecks::ParseAndFormatFieldPath(Path, Formatted, Err) ? Formatted : Path);
				}
			}
			else
			{
				for (const TPair<FString, FEFBValue>& Field : Op.Fields)
				{
					MaskPaths.AddUnique(EFBChecks::EscapeFieldSegment(Field.Key));
				}
			}
			const TSharedRef<FJsonObject> MaskObj = MakeShared<FJsonObject>();
			TArray<TSharedPtr<FJsonValue>> MaskVals;
			for (const FString& Path : MaskPaths)
			{
				MaskVals.Add(MakeShared<FJsonValueString>(Path));
			}
			MaskObj->SetArrayField(TEXT("fieldPaths"), MaskVals);
			WriteObj->SetObjectField(TEXT("updateMask"), MaskObj);
		}

		if (UpdateTransforms.Num() > 0)
		{
			WriteObj->SetArrayField(TEXT("updateTransforms"), UpdateTransforms);
		}

		FEFBWriteOptions EffectiveOpts = Op.Options;
		if (Op.Kind == EEFBWriteOpKind::Update && !EffectiveOpts.bHasPreconditionExists && !EffectiveOpts.bHasPreconditionUpdateTime)
		{
			EffectiveOpts.bHasPreconditionExists = true;
			EffectiveOpts.bPreconditionExists = true;
		}
		EFBRestEndpointsPrivate::FillWritePrecondition(EffectiveOpts, WriteObj);
		WritesArr.Add(MakeShared<FJsonValueObject>(WriteObj));
	}

	Root->SetArrayField(TEXT("writes"), WritesArr);
	if (!TransactionId.IsEmpty())
	{
		Root->SetStringField(TEXT("transaction"), TransactionId);
	}
	return EFBCodecs::SerializeJsonObject(Root);
}

FString EFBRestEndpoints::GenerateFirestoreAutoId()
{
	static const TCHAR Alphabet[] = TEXT("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789");
	FString Id;
	Id.Reserve(20);
	// Rejection sampling over 62*4=248 avoids modulo bias.
	while (Id.Len() < 20)
	{
		const FGuid G = FGuid::NewGuid();
		const uint32 Words[4] = { G.A, G.B, G.C, G.D };
		const uint8* Bytes = reinterpret_cast<const uint8*>(Words);
		for (int32 i = 0; i < 16 && Id.Len() < 20; ++i)
		{
			if (Bytes[i] < 248)
			{
				Id.AppendChar(Alphabet[Bytes[i] % 62]);
			}
		}
	}
	return Id;
}

FString EFBRestEndpoints::DatabaseUrl(const FString& BaseDatabaseUrl, const FString& Path)
{
	FString Base = BaseDatabaseUrl;
	FString ExistingQuery;
	const int32 QueryIdx = Base.Find(TEXT("?"));
	if (QueryIdx != INDEX_NONE)
	{
		ExistingQuery = Base.Mid(QueryIdx + 1);
		Base = Base.Left(QueryIdx);
	}
	while (Base.EndsWith(TEXT("/")))
	{
		Base.LeftChopInline(1);
	}
	const FString EncodedPath = EFBRestEndpointsPrivate::EncodePathSegments(Path);
	FString Result = EncodedPath.IsEmpty()
		? (Base + TEXT("/.json"))
		: FString::Printf(TEXT("%s/%s.json"), *Base, *EncodedPath);
	if (!ExistingQuery.IsEmpty())
	{
		Result += TEXT("?") + ExistingQuery;
	}
	return Result;
}

FString EFBRestEndpoints::BuildDatabaseQueryUrl(const FString& BaseDatabaseUrl, const FString& Path, const FEFBDatabaseQuery& Query, bool bPrintSilent)
{
	TMap<FString, FString> Params;
	if (bPrintSilent)
	{
		Params.Add(TEXT("print"), TEXT("silent"));
	}
	if (Query.bShallow)
	{
		Params.Add(TEXT("shallow"), TEXT("true"));
		return EFHttp::BuildUrl(DatabaseUrl(BaseDatabaseUrl, Path), Params);
	}

	switch (Query.OrderBy)
	{
	case EEFBDatabaseOrderBy::Child:
		Params.Add(TEXT("orderBy"), EFBCodecs::ValueToDatabaseJsonString(FEFBValue::MakeString(Query.OrderByChildPath)));
		break;
	case EEFBDatabaseOrderBy::Key:
		Params.Add(TEXT("orderBy"), TEXT("\"$key\""));
		break;
	case EEFBDatabaseOrderBy::Value:
		Params.Add(TEXT("orderBy"), TEXT("\"$value\""));
		break;
	case EEFBDatabaseOrderBy::Priority:
		Params.Add(TEXT("orderBy"), TEXT("\"$priority\""));
		break;
	default:
		break;
	}

	if (Query.bHasStartAt)
	{
		Params.Add(TEXT("startAt"), EFBCodecs::ValueToDatabaseJsonString(Query.StartAtValue));
	}
	if (Query.bHasEndAt)
	{
		Params.Add(TEXT("endAt"), EFBCodecs::ValueToDatabaseJsonString(Query.EndAtValue));
	}
	if (Query.bHasEqualTo)
	{
		Params.Add(TEXT("equalTo"), EFBCodecs::ValueToDatabaseJsonString(Query.EqualToValue));
	}
	if (Query.LimitToFirst > 0)
	{
		Params.Add(TEXT("limitToFirst"), LexToString(Query.LimitToFirst));
	}
	if (Query.LimitToLast > 0)
	{
		Params.Add(TEXT("limitToLast"), LexToString(Query.LimitToLast));
	}

	return EFHttp::BuildUrl(DatabaseUrl(BaseDatabaseUrl, Path), Params);
}

FString EFBRestEndpoints::GenerateDatabasePushId(int64 TimestampMilliseconds)
{
	static const TCHAR PushChars[] = TEXT("-0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_abcdefghijklmnopqrstuvwxyz");
	static FCriticalSection PushMutex;
	static int64 LastPushTimeMs = -1;
	static uint8 LastRandChars[12] = {};

	const int64 ClampedMs = FMath::Max<int64>(0, TimestampMilliseconds);
	TCHAR TimestampPart[9];
	TimestampPart[8] = 0;
	int64 Now = ClampedMs;
	for (int32 Index = 7; Index >= 0; --Index)
	{
		TimestampPart[Index] = PushChars[Now & 63];
		Now >>= 6;
	}

	uint8 RandChars[12];
	{
		FScopeLock Lock(&PushMutex);
		if (ClampedMs == LastPushTimeMs)
		{
			// Same millisecond: increment 72-bit random suffix monotonically per Firebase push-ID algorithm.
			for (int32 i = 11; i >= 0; --i)
			{
				if (LastRandChars[i] < 63)
				{
					++LastRandChars[i];
					break;
				}
				LastRandChars[i] = 0;
			}
		}
		else
		{
			LastPushTimeMs = ClampedMs;
			const FGuid RandGuid = FGuid::NewGuid();
			const uint32 Words[4] = { RandGuid.A, RandGuid.B, RandGuid.C, RandGuid.D };
			const uint8* Bytes = reinterpret_cast<const uint8*>(Words);
			for (int32 i = 0; i < 12; ++i)
			{
				LastRandChars[i] = Bytes[i] & 63;
			}
		}
		FMemory::Memcpy(RandChars, LastRandChars, sizeof(RandChars));
	}

	FString Id(TimestampPart);
	Id.Reserve(20);
	for (int32 Index = 0; Index < 12; ++Index)
	{
		Id.AppendChar(PushChars[RandChars[Index]]);
	}
	return Id;
}

FString EFBRestEndpoints::FirebaseStorageObjectUrl(const FString& Bucket, const FString& ObjectName)
{
	return FString::Printf(TEXT("https://firebasestorage.googleapis.com/v0/b/%s/o/%s"),
		*EFHttp::UrlEncode(Bucket), *EFBChecks::PercentEncodeSegment(ObjectName));
}

FString EFBRestEndpoints::FirebaseStorageUploadUrl(const FString& Bucket, const FString& ObjectName)
{
	return FString::Printf(TEXT("https://firebasestorage.googleapis.com/v0/b/%s/o?name=%s"),
		*EFHttp::UrlEncode(Bucket), *EFBChecks::PercentEncodeSegment(ObjectName));
}

FString EFBRestEndpoints::FirebaseStorageListUrl(const FString& Bucket)
{
	return FString::Printf(TEXT("https://firebasestorage.googleapis.com/v0/b/%s/o"), *EFHttp::UrlEncode(Bucket));
}

FString EFBRestEndpoints::FirebaseStorageDownloadUrl(const FString& Bucket, const FString& ObjectName, const FString& DownloadToken)
{
	return FString::Printf(TEXT("%s?alt=media&token=%s"),
		*FirebaseStorageObjectUrl(Bucket, ObjectName), *EFHttp::UrlEncode(DownloadToken));
}

FString EFBRestEndpoints::CloudStorageObjectUrl(const FString& Bucket, const FString& ObjectName)
{
	return FString::Printf(TEXT("https://storage.googleapis.com/storage/v1/b/%s/o/%s"),
		*EFHttp::UrlEncode(Bucket), *EFBChecks::PercentEncodeSegment(ObjectName));
}

FString EFBRestEndpoints::CloudStorageUploadUrl(const FString& Bucket, const FString& ObjectName, const FString& UploadType)
{
	return FString::Printf(TEXT("https://storage.googleapis.com/upload/storage/v1/b/%s/o?uploadType=%s&name=%s"),
		*EFHttp::UrlEncode(Bucket), *EFHttp::UrlEncode(UploadType), *EFBChecks::PercentEncodeSegment(ObjectName));
}

FString EFBRestEndpoints::CloudStorageListUrl(const FString& Bucket)
{
	return FString::Printf(TEXT("https://storage.googleapis.com/storage/v1/b/%s/o"), *EFHttp::UrlEncode(Bucket));
}

TArray<uint8> EFBRestEndpoints::BuildMultipartUploadBody(const FString& MetadataJson, const TArray<uint8>& PayloadBytes, const FString& PayloadContentType, const FString& Boundary)
{
	FString EffectiveContentType = PayloadContentType.IsEmpty() ? TEXT("application/octet-stream") : PayloadContentType;
	EffectiveContentType.ReplaceInline(TEXT("\r"), TEXT(""));
	EffectiveContentType.ReplaceInline(TEXT("\n"), TEXT(""));
	FString SafeBoundary = Boundary;
	SafeBoundary.ReplaceInline(TEXT("\r"), TEXT(""));
	SafeBoundary.ReplaceInline(TEXT("\n"), TEXT(""));
	const FString Preamble = FString::Printf(
		TEXT("--%s\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n%s\r\n--%s\r\nContent-Type: %s\r\n\r\n"),
		*SafeBoundary, *MetadataJson, *SafeBoundary, *EffectiveContentType);
	const FString Epilogue = FString::Printf(TEXT("\r\n--%s--\r\n"), *SafeBoundary);

	const FTCHARToUTF8 PreUtf8(*Preamble);
	const FTCHARToUTF8 EpiUtf8(*Epilogue);

	TArray<uint8> Out;
	Out.Reserve(PreUtf8.Length() + PayloadBytes.Num() + EpiUtf8.Length());
	Out.Append(reinterpret_cast<const uint8*>(PreUtf8.Get()), PreUtf8.Length());
	if (PayloadBytes.Num() > 0)
	{
		Out.Append(PayloadBytes);
	}
	Out.Append(reinterpret_cast<const uint8*>(EpiUtf8.Get()), EpiUtf8.Length());
	return Out;
}

FString EFBRestEndpoints::CallableFunctionUrl(const FString& ProjectId, const FString& Region, const FString& FunctionName)
{
	return FString::Printf(TEXT("https://%s-%s.cloudfunctions.net/%s"),
		*Region, *ProjectId, *EFBChecks::PercentEncodeSegment(FunctionName));
}

FString EFBRestEndpoints::InstallationsCreateUrl(const FString& ProjectId)
{
	return FString::Printf(TEXT("https://firebaseinstallations.googleapis.com/v1/projects/%s/installations"),
		*EFBChecks::PercentEncodeSegment(ProjectId));
}

FString EFBRestEndpoints::InstallationsGenerateTokenUrl(const FString& ProjectId, const FString& Fid)
{
	return FString::Printf(TEXT("https://firebaseinstallations.googleapis.com/v1/projects/%s/installations/%s/authTokens:generate"),
		*EFBChecks::PercentEncodeSegment(ProjectId), *EFBChecks::PercentEncodeSegment(Fid));
}

FString EFBRestEndpoints::InstallationsDeleteUrl(const FString& ProjectId, const FString& Fid)
{
	return FString::Printf(TEXT("https://firebaseinstallations.googleapis.com/v1/projects/%s/installations/%s"),
		*EFBChecks::PercentEncodeSegment(ProjectId), *EFBChecks::PercentEncodeSegment(Fid));
}

FString EFBRestEndpoints::GenerateInstallationFid()
{
	// 17 bytes -> 22 base64url chars (first 4 bits fixed to 0b0111 -> 'c','d','e','f' range per FIS_v2 spec, §7.3).
	const FGuid G = FGuid::NewGuid();
	uint8 Bytes[17];
	FMemory::Memcpy(Bytes, &G.A, 16);
	Bytes[16] = static_cast<uint8>(G.A ^ G.D);
	Bytes[0] = static_cast<uint8>(0x70 | (Bytes[0] & 0x0F));
	FString Encoded = EFBJwtDecode::Base64UrlEncode(Bytes, 17);
	if (Encoded.Len() > 22)
	{
		Encoded.LeftInline(22);
	}
	return Encoded;
}

FString EFBRestEndpoints::RemoteConfigClientFetchUrl(const FString& ProjectId)
{
	return FString::Printf(TEXT("https://firebaseremoteconfig.googleapis.com/v1/projects/%s/namespaces/firebase:fetch"),
		*EFBChecks::PercentEncodeSegment(ProjectId));
}

FString EFBRestEndpoints::RemoteConfigAdminTemplateUrl(const FString& ProjectId)
{
	return FString::Printf(TEXT("https://firebaseremoteconfig.googleapis.com/v1/projects/%s/remoteConfig"),
		*EFBChecks::PercentEncodeSegment(ProjectId));
}

FString EFBRestEndpoints::RemoteConfigAdminListVersionsUrl(const FString& ProjectId)
{
	return FString::Printf(TEXT("https://firebaseremoteconfig.googleapis.com/v1/projects/%s/remoteConfig:listVersions"),
		*EFBChecks::PercentEncodeSegment(ProjectId));
}

FString EFBRestEndpoints::RemoteConfigAdminRollbackUrl(const FString& ProjectId)
{
	return FString::Printf(TEXT("https://firebaseremoteconfig.googleapis.com/v1/projects/%s/remoteConfig:rollback"),
		*EFBChecks::PercentEncodeSegment(ProjectId));
}

FString EFBRestEndpoints::RemoteConfigAdminServerTemplateUrl(const FString& ProjectId)
{
	return FString::Printf(TEXT("https://firebaseremoteconfig.googleapis.com/v1/projects/%s/namespaces/firebase-server/serverRemoteConfig"),
		*EFBChecks::PercentEncodeSegment(ProjectId));
}

FString EFBRestEndpoints::AppCheckExchangeDebugTokenUrl(const FString& ProjectId, const FString& AppId)
{
	return FString::Printf(TEXT("https://firebaseappcheck.googleapis.com/v1/projects/%s/apps/%s:exchangeDebugToken"),
		*EFBChecks::PercentEncodeSegment(ProjectId), *EFHttp::UrlEncode(AppId));
}

FString EFBRestEndpoints::AppCheckExchangeCustomTokenUrl(const FString& ProjectId, const FString& AppId)
{
	return FString::Printf(TEXT("https://firebaseappcheck.googleapis.com/v1/projects/%s/apps/%s:exchangeCustomToken"),
		*EFBChecks::PercentEncodeSegment(ProjectId), *EFHttp::UrlEncode(AppId));
}

FString EFBRestEndpoints::AppCheckJwksUrl()
{
	return TEXT("https://firebaseappcheck.googleapis.com/v1/jwks");
}

FString EFBRestEndpoints::AppCheckVerifyTokenUrl(const FString& ProjectId)
{
	return FString::Printf(TEXT("https://firebaseappcheck.googleapis.com/v1beta/projects/%s:verifyAppCheckToken"),
		*EFBChecks::PercentEncodeSegment(ProjectId));
}

FString EFBRestEndpoints::FcmSendUrl(const FString& ProjectId)
{
	return FString::Printf(TEXT("https://fcm.googleapis.com/v1/projects/%s/messages:send"),
		*EFBChecks::PercentEncodeSegment(ProjectId));
}

FString EFBRestEndpoints::FcmTopicSubscriptionsUrl(const FString& ProjectId, const FString& Registration, const FString& TopicName)
{
	const FString Base = FString::Printf(TEXT("https://fcm.googleapis.com/v1/projects/%s/registrations/%s/topicSubscriptions"),
		*EFBChecks::PercentEncodeSegment(ProjectId), *EFBChecks::PercentEncodeSegment(Registration));
	if (TopicName.IsEmpty())
	{
		return Base;
	}
	return FString::Printf(TEXT("%s/%s"), *Base, *EFBChecks::PercentEncodeSegment(TopicName));
}

FString EFBRestEndpoints::Ga4CollectUrl(bool bEuEndpoint, bool bDebugEndpoint)
{
	const TCHAR* Host = bEuEndpoint ? TEXT("https://region1.google-analytics.com") : TEXT("https://www.google-analytics.com");
	const TCHAR* Path = bDebugEndpoint ? TEXT("/debug/mp/collect") : TEXT("/mp/collect");
	return FString::Printf(TEXT("%s%s"), Host, Path);
}

FString EFBRestEndpoints::OAuth2TokenUrl()
{
	return TEXT("https://oauth2.googleapis.com/token");
}

FString EFBRestEndpoints::IdTokenPublicCertsUrl()
{
	return TEXT("https://www.googleapis.com/robot/v1/metadata/x509/securetoken@system.gserviceaccount.com");
}

FString EFBRestEndpoints::IamSignJwtUrl(const FString& ServiceAccountEmail)
{
	return FString::Printf(TEXT("https://iamcredentials.googleapis.com/v1/projects/-/serviceAccounts/%s:signJwt"),
		*EFHttp::UrlEncode(ServiceAccountEmail));
}

FString EFBRestEndpoints::IamSignBlobUrl(const FString& ServiceAccountEmail)
{
	return FString::Printf(TEXT("https://iamcredentials.googleapis.com/v1/projects/-/serviceAccounts/%s:signBlob"),
		*EFHttp::UrlEncode(ServiceAccountEmail));
}

FString EFBRestEndpoints::IamGenerateIdTokenUrl(const FString& ServiceAccountEmail)
{
	return FString::Printf(TEXT("https://iamcredentials.googleapis.com/v1/projects/-/serviceAccounts/%s:generateIdToken"),
		*EFHttp::UrlEncode(ServiceAccountEmail));
}

FString EFBRestEndpoints::MetadataAccessTokenUrl(const FString& Scopes)
{
	const FString Base = TEXT("http://metadata.google.internal/computeMetadata/v1/instance/service-accounts/default/token");
	if (Scopes.IsEmpty())
	{
		return Base;
	}
	return FString::Printf(TEXT("%s?scopes=%s"), *Base, *EFHttp::UrlEncode(Scopes));
}

FString EFBRestEndpoints::MetadataIdentityTokenUrl(const FString& Audience)
{
	return FString::Printf(TEXT("http://metadata.google.internal/computeMetadata/v1/instance/service-accounts/default/identity?audience=%s&format=full"),
		*EFHttp::UrlEncode(Audience));
}

FString EFBRestEndpoints::MetadataServiceAccountEmailUrl()
{
	return TEXT("http://metadata.google.internal/computeMetadata/v1/instance/service-accounts/default/email");
}
