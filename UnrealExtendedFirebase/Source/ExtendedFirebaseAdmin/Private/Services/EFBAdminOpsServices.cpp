// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Services/EFBAdminServices.h"

#include "Credentials/EFCredentialStore.h"
#include "Crypto/EFBJwt.h"
#include "Dom/JsonObject.h"
#include "EFBChecks.h"
#include "EFBCodecs.h"
#include "EFBLog.h"
#include "EFBRestEndpoints.h"
#include "HAL/PlatformMisc.h"
#include "Internationalization/Regex.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace EFBAdminOpsPrivate
{
	constexpr int32 ResumableThresholdBytes = 256 * 1024;
	constexpr int32 ResumableChunkBytes = 256 * 1024;

	FEFBStorageMetadata ParseStorageMetadata(const TSharedPtr<FJsonObject>& Obj)
	{
		FEFBStorageMetadata Meta;
		if (!Obj.IsValid()) return Meta;
		Obj->TryGetStringField(TEXT("name"), Meta.Name);
		Obj->TryGetStringField(TEXT("bucket"), Meta.Bucket);
		Obj->TryGetStringField(TEXT("contentType"), Meta.ContentType);
		Obj->TryGetStringField(TEXT("cacheControl"), Meta.CacheControl);
		Obj->TryGetStringField(TEXT("contentDisposition"), Meta.ContentDisposition);
		Obj->TryGetStringField(TEXT("contentEncoding"), Meta.ContentEncoding);
		Obj->TryGetStringField(TEXT("contentLanguage"), Meta.ContentLanguage);
		Obj->TryGetStringField(TEXT("generation"), Meta.Generation);
		Obj->TryGetStringField(TEXT("metageneration"), Meta.Metageneration);
		FString TimeCreatedStr, UpdatedStr;
		if (Obj->TryGetStringField(TEXT("timeCreated"), TimeCreatedStr))
		{
			FEFBTimestamp::FromRfc3339(TimeCreatedStr, Meta.CreatedAt);
		}
		if (Obj->TryGetStringField(TEXT("updated"), UpdatedStr))
		{
			FEFBTimestamp::FromRfc3339(UpdatedStr, Meta.UpdatedAt);
		}

		FString SizeStr;
		if (Obj->TryGetStringField(TEXT("size"), SizeStr))
		{
			Meta.SizeBytes = FCString::Atoi64(*SizeStr);
		}

		const TSharedPtr<FJsonObject>* CustomObj = nullptr;
		if (Obj->TryGetObjectField(TEXT("metadata"), CustomObj) && CustomObj && CustomObj->IsValid())
		{
			for (const auto& Pair : (*CustomObj)->Values)
			{
				FString Val;
				if (Pair.Value.IsValid() && Pair.Value->TryGetString(Val))
				{
					Meta.CustomMetadata.Add(FString(Pair.Key), Val);
				}
			}
		}
		return Meta;
	}

	TSharedRef<FJsonObject> StorageMetadataToJson(const FEFBStorageMetadata& Meta)
	{
		const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		if (!Meta.ContentType.IsEmpty()) Obj->SetStringField(TEXT("contentType"), Meta.ContentType);
		if (!Meta.CacheControl.IsEmpty()) Obj->SetStringField(TEXT("cacheControl"), Meta.CacheControl);
		if (!Meta.ContentDisposition.IsEmpty()) Obj->SetStringField(TEXT("contentDisposition"), Meta.ContentDisposition);
		if (!Meta.ContentEncoding.IsEmpty()) Obj->SetStringField(TEXT("contentEncoding"), Meta.ContentEncoding);
		if (!Meta.ContentLanguage.IsEmpty()) Obj->SetStringField(TEXT("contentLanguage"), Meta.ContentLanguage);
		if (Meta.CustomMetadata.Num() > 0)
		{
			const TSharedRef<FJsonObject> Custom = MakeShared<FJsonObject>();
			for (const TPair<FString, FString>& Pair : Meta.CustomMetadata)
			{
				Custom->SetStringField(Pair.Key, Pair.Value);
			}
			Obj->SetObjectField(TEXT("metadata"), Custom);
		}
		return Obj;
	}

	bool TryParseStrictNumber(const FString& Str, double& OutValue)
	{
		const FString Trimmed = Str.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			return false;
		}
		const TCHAR* Ptr = *Trimmed;
		if (*Ptr == TEXT('+') || *Ptr == TEXT('-')) ++Ptr;
		bool bSawDigit = false;
		while (FChar::IsDigit(*Ptr)) { bSawDigit = true; ++Ptr; }
		if (*Ptr == TEXT('.'))
		{
			++Ptr;
			while (FChar::IsDigit(*Ptr)) { bSawDigit = true; ++Ptr; }
		}
		if (!bSawDigit) return false;
		if (*Ptr == TEXT('e') || *Ptr == TEXT('E'))
		{
			++Ptr;
			if (*Ptr == TEXT('+') || *Ptr == TEXT('-')) ++Ptr;
			bool bSawExpDigit = false;
			while (FChar::IsDigit(*Ptr)) { bSawExpDigit = true; ++Ptr; }
			if (!bSawExpDigit) return false;
		}
		if (*Ptr != TEXT('\0')) return false;
		return LexTryParseString(OutValue, *Trimmed) && FMath::IsFinite(OutValue);
	}

	bool ParseTemplateMetadata(const FEFBRestResponse& Resp, FEFBRemoteConfigTemplate& OutTpl, FEFBError& OutError)
	{
		OutTpl.TemplateJson = Resp.Body;
		OutTpl.ETag = Resp.GetHeader(TEXT("ETag"));
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FEFBError::Make(EEFBService::RemoteConfig, EFBResultCodes::Internal, TEXT("Malformed Remote Config template JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true);
			return false;
		}
		const TSharedPtr<FJsonObject>* VerObj = nullptr;
		if (Root->TryGetObjectField(TEXT("version"), VerObj) && VerObj && VerObj->IsValid())
		{
			(*VerObj)->TryGetStringField(TEXT("versionNumber"), OutTpl.VersionNumber);
		}
		return true;
	}

	constexpr int32 MaxConditionRecursionDepth = 10;
	constexpr int32 MaxSemVerSegments = 5;

	bool CompareSemanticVersions(const FString& ActualStr, const FString& TargetStr, int32& OutCmp)
	{
		TArray<FString> Seg1, Seg2;
		ActualStr.ParseIntoArray(Seg1, TEXT("."), /*bCullEmpty=*/false);
		TargetStr.ParseIntoArray(Seg2, TEXT("."), /*bCullEmpty=*/false);
		if (Seg1.Num() == 0 || Seg2.Num() == 0 || Seg1.Num() > MaxSemVerSegments || Seg2.Num() > MaxSemVerSegments)
		{
			return false;
		}
		auto ParseSeg = [](const TArray<FString>& Segs, int32 Idx, double& OutNum) -> bool
		{
			if (Idx >= Segs.Num())
			{
				OutNum = 0.0;
				return true;
			}
			return TryParseStrictNumber(Segs[Idx], OutNum);
		};
		for (int32 i = 0; i < MaxSemVerSegments; ++i)
		{
			double V1 = 0.0, V2 = 0.0;
			if (!ParseSeg(Seg1, i, V1) || !ParseSeg(Seg2, i, V2))
			{
				return false;
			}
			if (V1 < V2) { OutCmp = -1; return true; }
			if (V1 > V2) { OutCmp = 1; return true; }
		}
		OutCmp = 0;
		return true;
	}

	bool EvaluateConditionNode(const TSharedPtr<FJsonObject>& CondObj, const FEFBServerConfigEvalContext& Context, int32 NestingLevel = 0)
	{
		if (!CondObj.IsValid() || NestingLevel >= MaxConditionRecursionDepth)
		{
			return false;
		}

		// Logical OR (evaluated before literals, matching firebase-admin ConditionEvaluator)
		const TSharedPtr<FJsonObject>* OrObj = nullptr;
		if (CondObj->TryGetObjectField(TEXT("orCondition"), OrObj) && OrObj && OrObj->IsValid())
		{
			const TArray<TSharedPtr<FJsonValue>>* Sub = nullptr;
			if ((*OrObj)->TryGetArrayField(TEXT("conditions"), Sub) && Sub)
			{
				for (const TSharedPtr<FJsonValue>& Child : *Sub)
				{
					if (Child.IsValid() && EvaluateConditionNode(Child->AsObject(), Context, NestingLevel + 1))
					{
						return true;
					}
				}
			}
			return false;
		}

		// Logical AND (empty conditions array evaluates true per firebase-admin ConditionEvaluator)
		const TSharedPtr<FJsonObject>* AndObj = nullptr;
		if (CondObj->TryGetObjectField(TEXT("andCondition"), AndObj) && AndObj && AndObj->IsValid())
		{
			const TArray<TSharedPtr<FJsonValue>>* Sub = nullptr;
			if ((*AndObj)->TryGetArrayField(TEXT("conditions"), Sub) && Sub)
			{
				for (const TSharedPtr<FJsonValue>& Child : *Sub)
				{
					if (!Child.IsValid() || !EvaluateConditionNode(Child->AsObject(), Context, NestingLevel + 1))
					{
						return false;
					}
				}
			}
			return true;
		}

		// Explicit boolean literals (supports both JSON boolean {"true":true} and protobuf empty-object {"true":{}})
		if (const TSharedPtr<FJsonValue>* TrueVal = CondObj->Values.Find(TEXT("true")); TrueVal && TrueVal->IsValid())
		{
			bool bVal = false;
			if (((*TrueVal)->TryGetBool(bVal) && bVal) || (*TrueVal)->Type == EJson::Object)
			{
				return true;
			}
		}
		if (const TSharedPtr<FJsonValue>* FalseVal = CondObj->Values.Find(TEXT("false")); FalseVal && FalseVal->IsValid())
		{
			bool bVal = false;
			if (((*FalseVal)->TryGetBool(bVal) && bVal) || (*FalseVal)->Type == EJson::Object)
			{
				return false;
			}
		}

		// Percent condition (§9.5: SHA-256 of "<seed>.<randomizationId>" or "<randomizationId>" mod 100,000,000)
		const TSharedPtr<FJsonObject>* PercentObj = nullptr;
		if (CondObj->TryGetObjectField(TEXT("percent"), PercentObj) && PercentObj && PercentObj->IsValid())
		{
			if (Context.RandomizationId.IsEmpty())
			{
				return false;
			}
			FString Seed, Op;
			(*PercentObj)->TryGetStringField(TEXT("seed"), Seed);
			(*PercentObj)->TryGetStringField(TEXT("percentOperator"), Op);
			double MicroPercent = 0.0;
			(*PercentObj)->TryGetNumberField(TEXT("microPercent"), MicroPercent);
			const int64 Bucket = FEFBAdminRemoteConfig::ComputePercentMicroBucket(Seed, Context.RandomizationId);

			if (Op.Equals(TEXT("LESS_OR_EQUAL"), ESearchCase::IgnoreCase))
			{
				return Bucket <= FMath::RoundToInt64(MicroPercent);
			}
			if (Op.Equals(TEXT("GREATER_THAN"), ESearchCase::IgnoreCase))
			{
				return Bucket > FMath::RoundToInt64(MicroPercent);
			}
			if (Op.Equals(TEXT("BETWEEN"), ESearchCase::IgnoreCase))
			{
				const TSharedPtr<FJsonObject>* RangeObj = nullptr;
				if ((*PercentObj)->TryGetObjectField(TEXT("microPercentRange"), RangeObj) && RangeObj && RangeObj->IsValid())
				{
					double Lower = 0.0, Upper = 0.0;
					(*RangeObj)->TryGetNumberField(TEXT("microPercentLowerBound"), Lower);
					(*RangeObj)->TryGetNumberField(TEXT("microPercentUpperBound"), Upper);
					return Bucket > FMath::RoundToInt64(Lower) && Bucket <= FMath::RoundToInt64(Upper);
				}
			}
			return false;
		}

		// Custom signal condition (§9.5, aligned with firebase-admin ConditionEvaluator)
		const TSharedPtr<FJsonObject>* SignalObj = nullptr;
		if (CondObj->TryGetObjectField(TEXT("customSignal"), SignalObj) && SignalObj && SignalObj->IsValid())
		{
			FString Key, Op;
			(*SignalObj)->TryGetStringField(TEXT("customSignalKey"), Key);
			(*SignalObj)->TryGetStringField(TEXT("customSignalOperator"), Op);
			if (Key.IsEmpty() || Op.IsEmpty())
			{
				return false;
			}
			const FString* Actual = Context.CustomSignals.Find(Key);
			if (!Actual)
			{
				return false;
			}

			TArray<FString> Targets;
			const TArray<TSharedPtr<FJsonValue>>* TargetVals = nullptr;
			if ((*SignalObj)->TryGetArrayField(TEXT("targetCustomSignalValues"), TargetVals) && TargetVals)
			{
				for (const TSharedPtr<FJsonValue>& V : *TargetVals)
				{
					FString S;
					if (V.IsValid() && V->TryGetString(S)) Targets.Add(S);
				}
			}
			if (Targets.Num() == 0)
			{
				return false;
			}

			if (Op.Equals(TEXT("STRING_EXACTLY_MATCHES"), ESearchCase::IgnoreCase))
			{
				const FString ActualTrimmed = Actual->TrimStartAndEnd();
				return Targets.ContainsByPredicate([&ActualTrimmed](const FString& T) { return ActualTrimmed.Equals(T.TrimStartAndEnd(), ESearchCase::CaseSensitive); });
			}
			if (Op.Equals(TEXT("STRING_CONTAINS"), ESearchCase::IgnoreCase))
			{
				return Targets.ContainsByPredicate([Actual](const FString& T) { return Actual->Contains(T, ESearchCase::CaseSensitive); });
			}
			if (Op.Equals(TEXT("STRING_DOES_NOT_CONTAIN"), ESearchCase::IgnoreCase))
			{
				return !Targets.ContainsByPredicate([Actual](const FString& T) { return Actual->Contains(T, ESearchCase::CaseSensitive); });
			}
			if (Op.Equals(TEXT("STRING_CONTAINS_REGEX"), ESearchCase::IgnoreCase))
			{
				return Targets.ContainsByPredicate([Actual](const FString& T)
				{
					if (T.IsEmpty()) return true;
					const FRegexPattern Pattern(T);
					FRegexMatcher Matcher(Pattern, *Actual);
					return Matcher.FindNext();
				});
			}
			if (Op.Equals(TEXT("NUMERIC_EQUAL"), ESearchCase::IgnoreCase))
			{
				double A = 0.0, B = 0.0;
				return TryParseStrictNumber(*Actual, A) && TryParseStrictNumber(Targets[0], B) && A == B;
			}
			if (Op.Equals(TEXT("NUMERIC_NOT_EQUAL"), ESearchCase::IgnoreCase))
			{
				double A = 0.0, B = 0.0;
				return TryParseStrictNumber(*Actual, A) && TryParseStrictNumber(Targets[0], B) && A != B;
			}
			if (Op.Equals(TEXT("NUMERIC_GREATER_THAN"), ESearchCase::IgnoreCase))
			{
				double A = 0.0, B = 0.0;
				return TryParseStrictNumber(*Actual, A) && TryParseStrictNumber(Targets[0], B) && A > B;
			}
			if (Op.Equals(TEXT("NUMERIC_GREATER_EQUAL"), ESearchCase::IgnoreCase))
			{
				double A = 0.0, B = 0.0;
				return TryParseStrictNumber(*Actual, A) && TryParseStrictNumber(Targets[0], B) && A >= B;
			}
			if (Op.Equals(TEXT("NUMERIC_LESS_THAN"), ESearchCase::IgnoreCase))
			{
				double A = 0.0, B = 0.0;
				return TryParseStrictNumber(*Actual, A) && TryParseStrictNumber(Targets[0], B) && A < B;
			}
			if (Op.Equals(TEXT("NUMERIC_LESS_EQUAL"), ESearchCase::IgnoreCase))
			{
				double A = 0.0, B = 0.0;
				return TryParseStrictNumber(*Actual, A) && TryParseStrictNumber(Targets[0], B) && A <= B;
			}
			if (Op.Equals(TEXT("SEMANTIC_VERSION_LESS_THAN"), ESearchCase::IgnoreCase))
			{
				int32 Cmp = 0;
				return CompareSemanticVersions(*Actual, Targets[0], Cmp) && Cmp < 0;
			}
			if (Op.Equals(TEXT("SEMANTIC_VERSION_LESS_EQUAL"), ESearchCase::IgnoreCase))
			{
				int32 Cmp = 0;
				return CompareSemanticVersions(*Actual, Targets[0], Cmp) && Cmp <= 0;
			}
			if (Op.Equals(TEXT("SEMANTIC_VERSION_EQUAL"), ESearchCase::IgnoreCase))
			{
				int32 Cmp = 0;
				return CompareSemanticVersions(*Actual, Targets[0], Cmp) && Cmp == 0;
			}
			if (Op.Equals(TEXT("SEMANTIC_VERSION_NOT_EQUAL"), ESearchCase::IgnoreCase))
			{
				int32 Cmp = 0;
				return CompareSemanticVersions(*Actual, Targets[0], Cmp) && Cmp != 0;
			}
			if (Op.Equals(TEXT("SEMANTIC_VERSION_GREATER_THAN"), ESearchCase::IgnoreCase))
			{
				int32 Cmp = 0;
				return CompareSemanticVersions(*Actual, Targets[0], Cmp) && Cmp > 0;
			}
			if (Op.Equals(TEXT("SEMANTIC_VERSION_GREATER_EQUAL"), ESearchCase::IgnoreCase))
			{
				int32 Cmp = 0;
				return CompareSemanticVersions(*Actual, Targets[0], Cmp) && Cmp >= 0;
			}
			return false;
		}

		return false;
	}
}

// ===========================================================================
// FEFBAdminStorage
// ===========================================================================

FEFBAdminStorage::FEFBAdminStorage(FString InBucket, TSharedRef<FEFBAdminTokenManager> InTokenManager, TSharedRef<FEFBRestClient> InRestClient)
	: DefaultBucket(MoveTemp(InBucket))
	, TokenManager(MoveTemp(InTokenManager))
	, RestClient(MoveTemp(InRestClient))
	, AliveToken(MakeShared<std::atomic<bool>>(true))
{
}

FEFBAdminStorage::~FEFBAdminStorage()
{
	AliveToken->store(false, std::memory_order_release);
}

void FEFBAdminStorage::UploadBytes(const FString& ObjectName, const TArray<uint8>& Bytes, const FEFBStorageMetadata& Metadata, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete, const FString& BucketOverride)
{
	const FString Bucket = ResolveBucket(BucketOverride);
	if (Bucket.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Storage, TEXT("Storage bucket is not configured."), true), FEFBStorageMetadata());
		return;
	}
	const FEFBError NameErr = EFBChecks::ValidateStorageObjectName(ObjectName);
	if (!NameErr.IsOk())
	{
		if (OnComplete) OnComplete(NameErr, FEFBStorageMetadata());
		return;
	}
	const FEFBError MetaErr = EFBChecks::ValidateStorageCustomMetadata(Metadata.CustomMetadata);
	if (!MetaErr.IsOk())
	{
		if (OnComplete) OnComplete(MetaErr, FEFBStorageMetadata());
		return;
	}

	const TSharedRef<FJsonObject> MetaJsonObj = EFBAdminOpsPrivate::StorageMetadataToJson(Metadata);
	MetaJsonObj->SetStringField(TEXT("name"), ObjectName);
	const FString MetaJson = EFBCodecs::SerializeJsonObject(MetaJsonObj);
	const FString ContentType = Metadata.ContentType.IsEmpty() ? TEXT("application/octet-stream") : Metadata.ContentType;

	// Multipart upload for <= 256 KiB; resumable upload in 256 KiB multiples for larger payloads (§9.5).
	if (Bytes.Num() <= EFBAdminOpsPrivate::ResumableThresholdBytes)
	{
		const FString Boundary = TEXT("efb_admin_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		FEFBRestRequest Req;
		Req.Service = EEFBService::Storage;
		Req.bIsAdmin = true;
		Req.bIsWrite = true;
		Req.WriteOrderKey = TEXT("admin_gcs:") + Bucket + TEXT("/") + ObjectName;
		Req.RetryKind = EEFBRetryKind::IdempotentWrite;
		Req.Http.Verb = EEFHttpVerb::Post;
		Req.Http.Url = EFBRestEndpoints::CloudStorageUploadUrl(Bucket, ObjectName, TEXT("multipart"));
		Req.Http.ContentType = FString::Printf(TEXT("multipart/related; boundary=%s"), *Boundary);
		Req.Http.BodyBytes = EFBRestEndpoints::BuildMultipartUploadBody(MetaJson, Bytes, ContentType, Boundary);

		RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
		{
			if (!Resp.IsOk())
			{
				if (OnComplete) OnComplete(Resp.Error, FEFBStorageMetadata());
				return;
			}
			TSharedPtr<FJsonObject> Root;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
			if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
			{
				if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Malformed Cloud Storage upload JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBStorageMetadata());
				return;
			}
			if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Storage, true), EFBAdminOpsPrivate::ParseStorageMetadata(Root));
		});
		return;
	}

	// Start resumable upload session
	FEFBRestRequest InitReq;
	InitReq.Service = EEFBService::Storage;
	InitReq.bIsAdmin = true;
	InitReq.bIsWrite = true;
	InitReq.WriteOrderKey = TEXT("admin_gcs:") + Bucket + TEXT("/") + ObjectName;
	InitReq.bExpectJson = false;
	InitReq.RetryKind = EEFBRetryKind::IdempotentWrite;
	InitReq.Http.Verb = EEFHttpVerb::Post;
	InitReq.Http.Url = EFBRestEndpoints::CloudStorageUploadUrl(Bucket, ObjectName, TEXT("resumable"));
	InitReq.Http.Headers.Add(TEXT("X-Upload-Content-Type"), ContentType);
	InitReq.Http.Headers.Add(TEXT("X-Upload-Content-Length"), LexToString(Bytes.Num()));
	InitReq.Http.Body = MetaJson;

	TSharedRef<TArray<uint8>> SharedBytes = MakeShared<TArray<uint8>>(Bytes);
	TSharedRef<std::atomic<bool>> LocalAlive = AliveToken;
	TSharedRef<FEFBRestClient> LocalClient = RestClient;
	RestClient->Send(InitReq, [LocalAlive, LocalClient, SharedBytes, OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!LocalAlive->load(std::memory_order_acquire))
		{
			if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Storage, true), FEFBStorageMetadata());
			return;
		}
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBStorageMetadata());
			return;
		}
		const FString SessionUrl = Resp.GetHeader(TEXT("Location"));
		if (SessionUrl.IsEmpty())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Resumable upload initiation missing Location header."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBStorageMetadata());
			return;
		}
		SendResumableChunks(LocalAlive, LocalClient, SessionUrl, SharedBytes, 0, MoveTemp(OnComplete));
	});
}

void FEFBAdminStorage::SendResumableChunks(
	TSharedRef<std::atomic<bool>> LocalAlive,
	TSharedRef<FEFBRestClient> LocalClient,
	const FString& UploadUrl,
	const TSharedRef<TArray<uint8>>& Bytes,
	int32 Offset,
	TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete)
{
	if (!LocalAlive->load(std::memory_order_acquire))
	{
		if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Storage, true), FEFBStorageMetadata());
		return;
	}
	const int32 Total = Bytes->Num();
	const int32 Remaining = Total - Offset;
	const int32 ChunkSize = FMath::Min(Remaining, EFBAdminOpsPrivate::ResumableChunkBytes);
	const int32 LastByte = Offset + ChunkSize - 1;
	const bool bIsFinal = (Offset + ChunkSize) >= Total;

	FEFBRestRequest ChunkReq;
	ChunkReq.Service = EEFBService::Storage;
	ChunkReq.bIsAdmin = true;
	ChunkReq.bIsWrite = true;
	ChunkReq.bExpectJson = bIsFinal;
	ChunkReq.bAllowResumable308 = true;
	ChunkReq.RetryKind = EEFBRetryKind::IdempotentWrite;
	ChunkReq.Http.Verb = EEFHttpVerb::Put;
	ChunkReq.Http.Url = UploadUrl;
	ChunkReq.Http.ContentType = TEXT("application/octet-stream");
	ChunkReq.Http.Headers.Add(TEXT("Content-Range"), FString::Printf(TEXT("bytes %d-%d/%d"), Offset, LastByte, Total));
	ChunkReq.Http.BodyBytes.Append(Bytes->GetData() + Offset, ChunkSize);

	LocalClient->Send(ChunkReq, [LocalAlive, LocalClient, UploadUrl, Bytes, DefaultNextOffset = Offset + ChunkSize, OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!LocalAlive->load(std::memory_order_acquire))
		{
			if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Storage, true), FEFBStorageMetadata());
			return;
		}
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBStorageMetadata());
			return;
		}
		if (Resp.StatusCode == 308)
		{
			int32 NextOffset = DefaultNextOffset;
			const FString RangeHdr = Resp.GetHeader(TEXT("Range"));
			int32 DashIdx = INDEX_NONE;
			if (!RangeHdr.IsEmpty() && RangeHdr.FindChar(TEXT('-'), DashIdx))
			{
				const int64 ReceivedEnd = FCString::Atoi64(*RangeHdr.Mid(DashIdx + 1).TrimStartAndEnd());
				if (ReceivedEnd >= 0 && ReceivedEnd + 1 <= Bytes->Num())
				{
					NextOffset = static_cast<int32>(ReceivedEnd + 1);
				}
			}
			if (NextOffset < Bytes->Num())
			{
				SendResumableChunks(LocalAlive, LocalClient, UploadUrl, Bytes, NextOffset, MoveTemp(OnComplete));
				return;
			}
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Resumable upload returned 308 after final byte."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBStorageMetadata());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Malformed Cloud Storage resumable finalize JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBStorageMetadata());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Storage, true), EFBAdminOpsPrivate::ParseStorageMetadata(Root));
	});
}

void FEFBAdminStorage::DownloadBytes(const FString& ObjectName, TFunction<void(const FEFBError&, const TArray<uint8>&)> OnComplete, const FString& BucketOverride)
{
	const FString Bucket = ResolveBucket(BucketOverride);
	const FEFBError NameErr = EFBChecks::ValidateStorageObjectName(ObjectName);
	if (Bucket.IsEmpty() || !NameErr.IsOk())
	{
		if (OnComplete) OnComplete(Bucket.IsEmpty() ? FEFBError::NotConfigured(EEFBService::Storage, TEXT("Storage bucket not set."), true) : NameErr, {});
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Storage;
	Req.bIsAdmin = true;
	Req.bExpectJson = false;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::CloudStorageObjectUrl(Bucket, ObjectName);
	Req.Http.QueryParameters.Add(TEXT("alt"), TEXT("media"));
	Req.Http.ResponseBodyMode = EEFHttpResponseBodyMode::Bytes;

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, {});
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Storage, true), Resp.BodyBytes);
	});
}

void FEFBAdminStorage::GetMetadata(const FString& ObjectName, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete, const FString& BucketOverride)
{
	const FString Bucket = ResolveBucket(BucketOverride);
	const FEFBError NameErr = EFBChecks::ValidateStorageObjectName(ObjectName);
	if (Bucket.IsEmpty() || !NameErr.IsOk())
	{
		if (OnComplete) OnComplete(Bucket.IsEmpty() ? FEFBError::NotConfigured(EEFBService::Storage, TEXT("Storage bucket not set."), true) : NameErr, FEFBStorageMetadata());
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Storage;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::CloudStorageObjectUrl(Bucket, ObjectName);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBStorageMetadata());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Malformed Cloud Storage metadata JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBStorageMetadata());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Storage, true), EFBAdminOpsPrivate::ParseStorageMetadata(Root));
	});
}

void FEFBAdminStorage::UpdateMetadata(const FString& ObjectName, const FEFBStorageMetadata& Metadata, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete, const FString& BucketOverride)
{
	const FString Bucket = ResolveBucket(BucketOverride);
	const FEFBError NameErr = EFBChecks::ValidateStorageObjectName(ObjectName);
	if (Bucket.IsEmpty() || !NameErr.IsOk())
	{
		if (OnComplete) OnComplete(Bucket.IsEmpty() ? FEFBError::NotConfigured(EEFBService::Storage, TEXT("Storage bucket not set."), true) : NameErr, FEFBStorageMetadata());
		return;
	}
	const FEFBError MetaErr = EFBChecks::ValidateStorageCustomMetadata(Metadata.CustomMetadata);
	if (!MetaErr.IsOk())
	{
		if (OnComplete) OnComplete(MetaErr, FEFBStorageMetadata());
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Storage;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Patch;
	Req.Http.Url = EFBRestEndpoints::CloudStorageObjectUrl(Bucket, ObjectName);
	Req.Http.Body = EFBCodecs::SerializeJsonObject(EFBAdminOpsPrivate::StorageMetadataToJson(Metadata));

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBStorageMetadata());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Malformed Cloud Storage UpdateMetadata JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBStorageMetadata());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Storage, true), EFBAdminOpsPrivate::ParseStorageMetadata(Root));
	});
}

void FEFBAdminStorage::ListObjects(const FString& Prefix, int32 MaxResults, const FString& PageToken, TFunction<void(const FEFBError&, const FEFBStorageListResult&)> OnComplete, const FString& BucketOverride)
{
	const FString Bucket = ResolveBucket(BucketOverride);
	if (Bucket.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Storage, TEXT("Storage bucket not set."), true), FEFBStorageListResult());
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Storage;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::CloudStorageListUrl(Bucket);
	if (!Prefix.IsEmpty()) Req.Http.QueryParameters.Add(TEXT("prefix"), Prefix);
	if (MaxResults > 0) Req.Http.QueryParameters.Add(TEXT("maxResults"), LexToString(FMath::Clamp(MaxResults, 1, 1000)));
	if (!PageToken.IsEmpty()) Req.Http.QueryParameters.Add(TEXT("pageToken"), PageToken);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBStorageListResult());
			return;
		}
		FEFBStorageListResult Result;
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Malformed Cloud Storage ListObjects JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBStorageListResult());
			return;
		}
		Root->TryGetStringField(TEXT("nextPageToken"), Result.NextPageToken);
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (Root->TryGetArrayField(TEXT("items"), Items) && Items)
		{
			for (const TSharedPtr<FJsonValue>& Val : *Items)
			{
				if (!Val.IsValid() || !Val->AsObject().IsValid()) continue;
				const FEFBStorageMetadata Meta = EFBAdminOpsPrivate::ParseStorageMetadata(Val->AsObject());
				FEFBStorageItem Item;
				Item.Name = FPaths::GetCleanFilename(Meta.Name);
				Item.FullPath = Meta.Name;
				Item.Bucket = Meta.Bucket;
				Item.SizeBytes = Meta.SizeBytes;
				Item.UpdatedAt = Meta.UpdatedAt;
				Item.bHasMetadata = true;
				Result.Items.Add(MoveTemp(Item));
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* Prefixes = nullptr;
		if (Root->TryGetArrayField(TEXT("prefixes"), Prefixes) && Prefixes)
		{
			for (const TSharedPtr<FJsonValue>& Val : *Prefixes)
			{
				FString P;
				if (Val.IsValid() && Val->TryGetString(P)) Result.Prefixes.Add(P);
			}
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Storage, true), Result);
	});
}

void FEFBAdminStorage::DeleteObject(const FString& ObjectName, TFunction<void(const FEFBError&)> OnComplete, const FString& BucketOverride)
{
	const FString Bucket = ResolveBucket(BucketOverride);
	const FEFBError NameErr = EFBChecks::ValidateStorageObjectName(ObjectName);
	if (Bucket.IsEmpty() || !NameErr.IsOk())
	{
		if (OnComplete) OnComplete(Bucket.IsEmpty() ? FEFBError::NotConfigured(EEFBService::Storage, TEXT("Storage bucket not set."), true) : NameErr);
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Storage;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.bExpectJson = false;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Delete;
	Req.Http.Url = EFBRestEndpoints::CloudStorageObjectUrl(Bucket, ObjectName);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk() && Resp.StatusCode == 404 && Resp.Attempts > 1)
		{
			if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Storage, true));
			return;
		}
		if (OnComplete) OnComplete(Resp.Error);
	});
}

void FEFBAdminStorage::GetDownloadUrl(const FString& ObjectName, TFunction<void(const FEFBError&, const FString& DownloadUrl)> OnComplete, const FString& BucketOverride)
{
	const FString Bucket = ResolveBucket(BucketOverride);
	GetMetadata(ObjectName, [Bucket, ObjectName, OnComplete = MoveTemp(OnComplete)](const FEFBError& Err, const FEFBStorageMetadata& Meta) mutable
	{
		if (!Err.IsOk())
		{
			if (OnComplete) OnComplete(Err, FString());
			return;
		}
		const FString* Tokens = Meta.CustomMetadata.Find(TEXT("firebaseStorageDownloadTokens"));
		if (!Tokens || Tokens->IsEmpty())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Storage, EFBResultCodes::NotFound, TEXT("Object has no firebaseStorageDownloadTokens metadata."), false, 404, TEXT("NOT_FOUND"), FString(), true), FString());
			return;
		}
		FString FirstToken = *Tokens;
		int32 CommaIdx = INDEX_NONE;
		if (FirstToken.FindChar(TEXT(','), CommaIdx))
		{
			FirstToken = FirstToken.Left(CommaIdx);
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Storage, true), EFBRestEndpoints::FirebaseStorageDownloadUrl(Bucket, ObjectName, FirstToken.TrimStartAndEnd()));
	}, BucketOverride);
}

void FEFBAdminStorage::GenerateSignedUrl(const FString& ObjectName, const FEFBSignedUrlOptions& Options, TFunction<void(const FEFBError&, const FString& SignedUrl)> OnComplete, const FString& BucketOverride)
{
	const FString Bucket = ResolveBucket(BucketOverride);
	TSharedRef<FEFBAdminTokenManager> TokMgr = TokenManager;
	TokenManager->ResolveServiceAccountEmail(
		[TokMgr, Bucket, ObjectName, Options, OnComplete = MoveTemp(OnComplete)](const FEFBError& EmailErr, const FString& Email) mutable
	{
		if (!EmailErr.IsOk() || Email.IsEmpty())
		{
			if (OnComplete) OnComplete(!EmailErr.IsOk() ? EmailErr : FEFBError::NotConfigured(EEFBService::Storage, TEXT("Service account email is required to generate signed URLs."), true), FString());
			return;
		}
		FEFBSignedUrlParts Parts;
		FEFBError Err;
		if (!FEFBSignedUrl::BuildParts(Bucket, ObjectName, Email, Options, Parts, Err))
		{
			if (OnComplete) OnComplete(Err, FString());
			return;
		}

		const FTCHARToUTF8 ToSignUtf8(*Parts.StringToSign);
		TArray<uint8> Bytes;
		Bytes.Append(reinterpret_cast<const uint8*>(ToSignUtf8.Get()), ToSignUtf8.Length());

		TokMgr->SignBlob(Bytes, [Parts, OnComplete = MoveTemp(OnComplete)](const FEFBError& SignErr, const TArray<uint8>& SigBytes) mutable
		{
			if (!SignErr.IsOk())
			{
				if (OnComplete) OnComplete(SignErr, FString());
				return;
			}
			if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Storage, true), FEFBSignedUrl::FinalizeFromSignature(Parts, SigBytes));
		});
	});
}

// ===========================================================================
// FEFBAdminMessaging
// ===========================================================================

FEFBAdminMessaging::FEFBAdminMessaging(FString InProjectId, TSharedRef<FEFBRestClient> InRestClient)
	: ProjectId(MoveTemp(InProjectId))
	, RestClient(MoveTemp(InRestClient))
	, AliveToken(MakeShared<std::atomic<bool>>(true))
{
}

FEFBAdminMessaging::~FEFBAdminMessaging()
{
	AliveToken->store(false, std::memory_order_release);
}

void FEFBAdminMessaging::Send(const FEFBAdminMessage& Message, TFunction<void(const FEFBError&, const FString& MessageId)> OnComplete)
{
	const int32 TargetCount =
		(!Message.TargetTokenOrInstallationId.IsEmpty() ? 1 : 0)
		+ (!Message.Topic.IsEmpty() ? 1 : 0)
		+ (!Message.Condition.IsEmpty() ? 1 : 0);
	if (TargetCount != 1)
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::Messaging, TEXT("Exactly one of TargetTokenOrInstallationId, Topic, or Condition must be set."), true), FString());
		return;
	}
	if (!Message.Topic.IsEmpty())
	{
		const FEFBError TopicErr = EFBChecks::ValidateTopicName(Message.Topic);
		if (!TopicErr.IsOk())
		{
			if (OnComplete) OnComplete(TopicErr, FString());
			return;
		}
	}

	const TSharedRef<FJsonObject> MsgObj = MakeShared<FJsonObject>();
	if (!Message.TargetTokenOrInstallationId.IsEmpty()) MsgObj->SetStringField(TEXT("token"), Message.TargetTokenOrInstallationId);
	if (!Message.Topic.IsEmpty()) MsgObj->SetStringField(TEXT("topic"), Message.Topic);
	if (!Message.Condition.IsEmpty()) MsgObj->SetStringField(TEXT("condition"), Message.Condition);

	if (!Message.NotificationTitle.IsEmpty() || !Message.NotificationBody.IsEmpty() || !Message.NotificationImageUrl.IsEmpty())
	{
		const TSharedRef<FJsonObject> Notif = MakeShared<FJsonObject>();
		if (!Message.NotificationTitle.IsEmpty()) Notif->SetStringField(TEXT("title"), Message.NotificationTitle);
		if (!Message.NotificationBody.IsEmpty()) Notif->SetStringField(TEXT("body"), Message.NotificationBody);
		if (!Message.NotificationImageUrl.IsEmpty()) Notif->SetStringField(TEXT("image"), Message.NotificationImageUrl);
		MsgObj->SetObjectField(TEXT("notification"), Notif);
	}

	if (Message.Data.Num() > 0)
	{
		const TSharedRef<FJsonObject> DataObj = MakeShared<FJsonObject>();
		for (const TPair<FString, FString>& Pair : Message.Data)
		{
			DataObj->SetStringField(Pair.Key, Pair.Value);
		}
		MsgObj->SetObjectField(TEXT("data"), DataObj);
	}

	auto MergeRawOverride = [&](const FString& FieldName, const FString& RawJson) -> bool
	{
		if (RawJson.IsEmpty()) return true;
		TSharedPtr<FJsonObject> Parsed;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RawJson);
		if (!FJsonSerializer::Deserialize(Reader, Parsed) || !Parsed.IsValid())
		{
			return false;
		}
		MsgObj->SetObjectField(FieldName, Parsed);
		return true;
	};
	if (!MergeRawOverride(TEXT("android"), Message.AndroidOverrideJson)
		|| !MergeRawOverride(TEXT("apns"), Message.ApnsOverrideJson)
		|| !MergeRawOverride(TEXT("webpush"), Message.WebpushOverrideJson))
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::Messaging, TEXT("Platform override JSON (android/apns/webpush) must be a valid JSON object."), true), FString());
		return;
	}

	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetObjectField(TEXT("message"), MsgObj);
	if (Message.bValidateOnly)
	{
		Root->SetBoolField(TEXT("validate_only"), true);
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Messaging;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::NonIdempotentWrite; // Never retry FCM sends (§9.5, §11.3)
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FcmSendUrl(ProjectId);
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Root);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FString());
			return;
		}
		FString MessageName;
		TSharedPtr<FJsonObject> Parsed;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Parsed) || !Parsed.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Messaging, EFBResultCodes::Internal, TEXT("Malformed FCM messages:send JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FString());
			return;
		}
		Parsed->TryGetStringField(TEXT("name"), MessageName);
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Messaging, true), MessageName);
	});
}

void FEFBAdminMessaging::SendEach(const TArray<FEFBAdminMessage>& Messages, TFunction<void(const FEFBError&, const FEFBBatchResult&)> OnComplete)
{
	if (Messages.Num() == 0)
	{
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Messaging, true), FEFBBatchResult());
		return;
	}

	constexpr int32 MaxConcurrency = 16;
	struct FSendEachState : public TSharedFromThis<FSendEachState>
	{
		FEFBAdminMessaging* Owner = nullptr;
		TSharedRef<std::atomic<bool>> Alive;
		TArray<FEFBAdminMessage> Messages;
		FEFBBatchResult Result;
		int32 NextIndex = 0;
		int32 Remaining = 0;
		int32 InFlight = 0;
		bool bCompleted = false;
		TFunction<void(const FEFBError&, const FEFBBatchResult&)> OnComplete;

		explicit FSendEachState(TSharedRef<std::atomic<bool>> InAlive)
			: Alive(MoveTemp(InAlive))
		{
		}

		void Pump()
		{
			if (bCompleted) return;
			if (!Alive->load(std::memory_order_acquire))
			{
				bCompleted = true;
				if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Messaging, true), Result);
				return;
			}
			while (InFlight < MaxConcurrency && NextIndex < Messages.Num())
			{
				const int32 Idx = NextIndex++;
				++InFlight;
				TSharedRef<FSendEachState> SelfRef = AsShared();
				Owner->Send(Messages[Idx], [SelfRef, Idx](const FEFBError& Err, const FString& MsgId)
				{
					--SelfRef->InFlight;
					FEFBBatchItemResult& Item = SelfRef->Result.Items[Idx];
					Item.Index = Idx;
					Item.ItemId = MsgId;
					Item.Error = Err;
					if (--SelfRef->Remaining == 0)
					{
						if (!SelfRef->bCompleted)
						{
							SelfRef->bCompleted = true;
							if (SelfRef->OnComplete)
							{
								SelfRef->OnComplete(FEFBError::Ok(EEFBService::Messaging, true), SelfRef->Result);
							}
						}
						return;
					}
					SelfRef->Pump();
				});
			}
		}
	};

	TSharedRef<FSendEachState> State = MakeShared<FSendEachState>(AliveToken);
	State->Owner = this;
	State->Messages = Messages;
	State->Result.Items.SetNum(Messages.Num());
	State->Remaining = Messages.Num();
	State->OnComplete = MoveTemp(OnComplete);
	State->Pump();
}

void FEFBAdminMessaging::SubscribeToTopic(const FString& Registration, const FString& Topic, TFunction<void(const FEFBError&)> OnComplete)
{
	const FEFBError TopicErr = EFBChecks::ValidateTopicName(Topic);
	if (Registration.IsEmpty() || !TopicErr.IsOk())
	{
		if (OnComplete) OnComplete(Registration.IsEmpty() ? FEFBError::InvalidArgument(EEFBService::Messaging, TEXT("Registration id/token is empty."), true) : TopicErr);
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Messaging;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FcmTopicSubscriptionsUrl(ProjectId, Registration);
	Req.Http.QueryParameters.Add(TEXT("topicName"), Topic);
	Req.Http.Body = TEXT("{}");

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		// ALREADY_EXISTS counts as done (§9.5)
		if (!Resp.IsOk() && (Resp.StatusCode == 409 || Resp.Error.HasCode(EFBResultCodes::AlreadyExists)))
		{
			if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Messaging, true));
			return;
		}
		if (OnComplete) OnComplete(Resp.Error);
	});
}

void FEFBAdminMessaging::UnsubscribeFromTopic(const FString& Registration, const FString& Topic, TFunction<void(const FEFBError&)> OnComplete)
{
	const FEFBError TopicErr = EFBChecks::ValidateTopicName(Topic);
	if (Registration.IsEmpty() || !TopicErr.IsOk())
	{
		if (OnComplete) OnComplete(Registration.IsEmpty() ? FEFBError::InvalidArgument(EEFBService::Messaging, TEXT("Registration id/token is empty."), true) : TopicErr);
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Messaging;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Delete;
	Req.Http.Url = EFBRestEndpoints::FcmTopicSubscriptionsUrl(ProjectId, Registration, Topic);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk() && (Resp.StatusCode == 404 || Resp.Error.HasCode(EFBResultCodes::NotFound)))
		{
			if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Messaging, true));
			return;
		}
		if (OnComplete) OnComplete(Resp.Error);
	});
}

void FEFBAdminMessaging::ListTopicSubscriptions(const FString& Registration, int32 PageSize, const FString& PageToken, TFunction<void(const FEFBError&, const FEFBTopicSubscriptionList&)> OnComplete)
{
	if (Registration.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::Messaging, TEXT("Registration id/token is empty."), true), FEFBTopicSubscriptionList());
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Messaging;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::FcmTopicSubscriptionsUrl(ProjectId, Registration);
	if (PageSize > 0) Req.Http.QueryParameters.Add(TEXT("pageSize"), LexToString(FMath::Clamp(PageSize, 1, 2000)));
	if (!PageToken.IsEmpty()) Req.Http.QueryParameters.Add(TEXT("pageToken"), PageToken);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBTopicSubscriptionList());
			return;
		}
		FEFBTopicSubscriptionList List;
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Messaging, EFBResultCodes::Internal, TEXT("Malformed FCM ListTopicSubscriptions JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBTopicSubscriptionList());
			return;
		}
		Root->TryGetStringField(TEXT("nextPageToken"), List.NextPageToken);
		const TArray<TSharedPtr<FJsonValue>>* Subs = nullptr;
		if (Root->TryGetArrayField(TEXT("topicSubscriptions"), Subs) && Subs)
		{
			for (const TSharedPtr<FJsonValue>& Val : *Subs)
			{
				FString TopicName;
				if (Val.IsValid() && Val->AsObject().IsValid() && Val->AsObject()->TryGetStringField(TEXT("topicName"), TopicName))
				{
					List.Topics.Add(TopicName);
				}
			}
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Messaging, true), List);
	});
}

// ===========================================================================
// FEFBAdminRemoteConfig
// ===========================================================================

FEFBAdminRemoteConfig::FEFBAdminRemoteConfig(FString InProjectId, TSharedRef<FEFBRestClient> InRestClient)
	: ProjectId(MoveTemp(InProjectId))
	, RestClient(MoveTemp(InRestClient))
{
}

void FEFBAdminRemoteConfig::GetTemplate(TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete)
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::RemoteConfig;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::RemoteConfigAdminTemplateUrl(ProjectId);
	Req.Http.Headers.Add(TEXT("Accept-Encoding"), TEXT("gzip"));

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBRemoteConfigTemplate());
			return;
		}
		FEFBRemoteConfigTemplate Tpl;
		FEFBError ParseErr;
		if (!EFBAdminOpsPrivate::ParseTemplateMetadata(Resp, Tpl, ParseErr))
		{
			if (OnComplete) OnComplete(ParseErr, FEFBRemoteConfigTemplate());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::RemoteConfig, true), Tpl);
	});
}

void FEFBAdminRemoteConfig::ValidateTemplate(const FEFBRemoteConfigTemplate& Template, TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete)
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::RemoteConfig;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Put;
	Req.Http.Url = EFBRestEndpoints::RemoteConfigAdminTemplateUrl(ProjectId);
	Req.Http.QueryParameters.Add(TEXT("validate_only"), TEXT("true"));
	Req.Http.Headers.Add(TEXT("If-Match"), Template.ETag.IsEmpty() ? TEXT("*") : Template.ETag);
	Req.Http.Body = Template.TemplateJson;

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBRemoteConfigTemplate());
			return;
		}
		FEFBRemoteConfigTemplate Out;
		FEFBError ParseErr;
		if (!EFBAdminOpsPrivate::ParseTemplateMetadata(Resp, Out, ParseErr))
		{
			if (OnComplete) OnComplete(ParseErr, FEFBRemoteConfigTemplate());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::RemoteConfig, true), Out);
	});
}

void FEFBAdminRemoteConfig::PublishTemplate(const FEFBRemoteConfigTemplate& Template, bool bForce, TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete)
{
	if (!bForce && Template.ETag.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::RemoteConfig, TEXT("Template ETag is required for PublishTemplate unless bForce is true."), true), FEFBRemoteConfigTemplate());
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::RemoteConfig;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Put;
	Req.Http.Url = EFBRestEndpoints::RemoteConfigAdminTemplateUrl(ProjectId);
	Req.Http.Headers.Add(TEXT("If-Match"), bForce ? TEXT("*") : Template.ETag);
	Req.Http.Body = Template.TemplateJson;

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBRemoteConfigTemplate());
			return;
		}
		FEFBRemoteConfigTemplate Out;
		FEFBError ParseErr;
		if (!EFBAdminOpsPrivate::ParseTemplateMetadata(Resp, Out, ParseErr))
		{
			if (OnComplete) OnComplete(ParseErr, FEFBRemoteConfigTemplate());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::RemoteConfig, true), Out);
	});
}

void FEFBAdminRemoteConfig::ListVersions(int32 PageSize, const FString& PageToken, TFunction<void(const FEFBError&, const TArray<FEFBRemoteConfigVersion>&, const FString& NextPageToken)> OnComplete)
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::RemoteConfig;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::RemoteConfigAdminListVersionsUrl(ProjectId);
	if (PageSize > 0) Req.Http.QueryParameters.Add(TEXT("pageSize"), LexToString(PageSize));
	if (!PageToken.IsEmpty()) Req.Http.QueryParameters.Add(TEXT("pageToken"), PageToken);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, {}, FString());
			return;
		}
		TArray<FEFBRemoteConfigVersion> Versions;
		FString NextToken;
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::RemoteConfig, EFBResultCodes::Internal, TEXT("Malformed Remote Config ListVersions JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), {}, FString());
			return;
		}
		Root->TryGetStringField(TEXT("nextPageToken"), NextToken);
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Root->TryGetArrayField(TEXT("versions"), Arr) && Arr)
		{
			for (const TSharedPtr<FJsonValue>& Val : *Arr)
			{
				if (!Val.IsValid() || !Val->AsObject().IsValid()) continue;
				FEFBRemoteConfigVersion V;
				Val->AsObject()->TryGetStringField(TEXT("versionNumber"), V.VersionNumber);
				Val->AsObject()->TryGetStringField(TEXT("updateTime"), V.UpdateTime);
				Val->AsObject()->TryGetStringField(TEXT("description"), V.Description);
				Val->AsObject()->TryGetBoolField(TEXT("isLegacy"), V.bIsLegacy);
				Versions.Add(MoveTemp(V));
			}
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::RemoteConfig, true), Versions, NextToken);
	});
}

void FEFBAdminRemoteConfig::Rollback(const FString& VersionNumber, TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete)
{
	if (VersionNumber.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::RemoteConfig, TEXT("VersionNumber is required for Remote Config Rollback."), true), FEFBRemoteConfigTemplate());
		return;
	}
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("versionNumber"), VersionNumber);

	FEFBRestRequest Req;
	Req.Service = EEFBService::RemoteConfig;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::RemoteConfigAdminRollbackUrl(ProjectId);
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBRemoteConfigTemplate());
			return;
		}
		FEFBRemoteConfigTemplate Out;
		FEFBError ParseErr;
		if (!EFBAdminOpsPrivate::ParseTemplateMetadata(Resp, Out, ParseErr))
		{
			if (OnComplete) OnComplete(ParseErr, FEFBRemoteConfigTemplate());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::RemoteConfig, true), Out);
	});
}

void FEFBAdminRemoteConfig::GetServerTemplate(TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete)
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::RemoteConfig;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::RemoteConfigAdminServerTemplateUrl(ProjectId);
	Req.Http.Headers.Add(TEXT("Accept-Encoding"), TEXT("gzip"));

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBRemoteConfigTemplate());
			return;
		}
		FEFBRemoteConfigTemplate Out;
		FEFBError ParseErr;
		if (!EFBAdminOpsPrivate::ParseTemplateMetadata(Resp, Out, ParseErr))
		{
			if (OnComplete) OnComplete(ParseErr, FEFBRemoteConfigTemplate());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::RemoteConfig, true), Out);
	});
}

int64 FEFBAdminRemoteConfig::ComputePercentMicroBucket(const FString& Seed, const FString& RandomizationId)
{
	const FString Input = Seed.IsEmpty() ? RandomizationId : FString::Printf(TEXT("%s.%s"), *Seed, *RandomizationId);
	const FTCHARToUTF8 Utf8(*Input);
	TArray<uint8> Digest;
	if (!EFBJwt::Sha256Raw(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length(), Digest) || Digest.Num() == 0)
	{
		return 0;
	}

	// Exact big-endian 256-bit integer modulo 100,000,000 (micro-percent, §9.5)
	uint64 Remainder = 0;
	for (uint8 Byte : Digest)
	{
		Remainder = ((Remainder << 8) | static_cast<uint64>(Byte)) % 100000000ULL;
	}
	return static_cast<int64>(Remainder);
}

bool FEFBAdminRemoteConfig::EvaluateServerTemplate(
	const FString& ServerTemplateJson,
	const FEFBServerConfigEvalContext& Context,
	TMap<FString, FString>& OutResolvedParameters,
	FEFBError& OutError)
{
	OutResolvedParameters.Reset();

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ServerTemplateJson);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = FEFBError::InvalidArgument(EEFBService::RemoteConfig, TEXT("Invalid server Remote Config template JSON."), true);
		return false;
	}

	// 1. Evaluate conditions in template order
	TArray<FString> ConditionOrder;
	TMap<FString, bool> MatchedConditions;
	const TArray<TSharedPtr<FJsonValue>>* Conditions = nullptr;
	if (Root->TryGetArrayField(TEXT("conditions"), Conditions) && Conditions)
	{
		for (const TSharedPtr<FJsonValue>& Val : *Conditions)
		{
			if (!Val.IsValid() || !Val->AsObject().IsValid()) continue;
			const TSharedPtr<FJsonObject> CondEntry = Val->AsObject();
			FString Name;
			CondEntry->TryGetStringField(TEXT("name"), Name);
			if (Name.IsEmpty()) continue;

			ConditionOrder.Add(Name);
			const TSharedPtr<FJsonObject>* CondLogic = nullptr;
			const bool bMatched = CondEntry->TryGetObjectField(TEXT("condition"), CondLogic) && CondLogic
				? EFBAdminOpsPrivate::EvaluateConditionNode(*CondLogic, Context)
				: false;
			MatchedConditions.Add(Name, bMatched);
		}
	}

	// 2. Resolve parameters: first matching condition in template order wins, else defaultValue
	const TSharedPtr<FJsonObject>* ParamsObj = nullptr;
	if (Root->TryGetObjectField(TEXT("parameters"), ParamsObj) && ParamsObj && ParamsObj->IsValid())
	{
		for (const auto& Pair : (*ParamsObj)->Values)
		{
			const FString ParamKey(Pair.Key);
			if (!Pair.Value.IsValid() || !Pair.Value->AsObject().IsValid()) continue;
			const TSharedPtr<FJsonObject> ParamDef = Pair.Value->AsObject();

			FString ResolvedValue;
			bool bFound = false;
			bool bUseInAppDefault = false;

			const TSharedPtr<FJsonObject>* CondValues = nullptr;
			if (ParamDef->TryGetObjectField(TEXT("conditionalValues"), CondValues) && CondValues && CondValues->IsValid())
			{
				for (const FString& CondName : ConditionOrder)
				{
					if (!MatchedConditions.FindRef(CondName)) continue;
					const TSharedPtr<FJsonObject>* ValObj = nullptr;
					if ((*CondValues)->TryGetObjectField(CondName, ValObj) && ValObj && ValObj->IsValid())
					{
						bool bCondInAppDefault = false;
						if ((*ValObj)->TryGetBoolField(TEXT("useInAppDefault"), bCondInAppDefault) && bCondInAppDefault)
						{
							bUseInAppDefault = true;
							break;
						}
						if ((*ValObj)->TryGetStringField(TEXT("value"), ResolvedValue))
						{
							bFound = true;
							break;
						}
					}
				}
			}

			if (!bFound && !bUseInAppDefault)
			{
				const TSharedPtr<FJsonObject>* DefaultObj = nullptr;
				if (ParamDef->TryGetObjectField(TEXT("defaultValue"), DefaultObj) && DefaultObj && DefaultObj->IsValid())
				{
					bool bDefInApp = false;
					if (!((*DefaultObj)->TryGetBoolField(TEXT("useInAppDefault"), bDefInApp) && bDefInApp))
					{
						bFound = (*DefaultObj)->TryGetStringField(TEXT("value"), ResolvedValue);
					}
				}
			}

			if (bFound)
			{
				OutResolvedParameters.Add(ParamKey, ResolvedValue);
			}
		}
	}

	OutError = FEFBError::Ok(EEFBService::RemoteConfig, true);
	return true;
}

// ===========================================================================
// FEFBAdminAppCheck
// ===========================================================================

FEFBAdminAppCheck::FEFBAdminAppCheck(
	FString InProjectId,
	FString InProjectNumber,
	TSharedRef<FEFBAdminTokenManager> InTokenManager,
	TSharedRef<FEFBRestClient> InRestClient,
	double InClockSkewSeconds,
	TSharedPtr<IEFBClock> InClock)
	: Verifier(MakeShared<FEFBAppCheckVerifier>(InProjectId, MoveTemp(InProjectNumber), InRestClient, InClockSkewSeconds, InClock))
	, Minter(MoveTemp(InProjectId), MoveTemp(InTokenManager), MoveTemp(InRestClient), MoveTemp(InClock))
{
}

void FEFBAdminAppCheck::VerifyToken(const FString& AppCheckToken, bool bConsume, TFunction<void(const FEFBError&, const FEFBVerifiedAppCheckToken&)> OnComplete)
{
	Verifier->VerifyToken(AppCheckToken, bConsume, MoveTemp(OnComplete));
}

void FEFBAdminAppCheck::CreateToken(const FString& AppId, int32 TtlSeconds, TFunction<void(const FEFBError&, const FEFBMintedAppCheckToken&)> OnComplete)
{
	Minter.CreateToken(AppId, TtlSeconds, MoveTemp(OnComplete));
}

// ===========================================================================
// FEFBAdminAnalytics
// ===========================================================================

FEFBAdminAnalytics::FEFBAdminAnalytics(FString InMeasurementId, bool bInEuEndpoint, TSharedRef<FEFBRestClient> InRestClient, FString InApiSecretOverride)
	: MeasurementId(MoveTemp(InMeasurementId))
	, bEuEndpoint(bInEuEndpoint)
	, RestClient(MoveTemp(InRestClient))
	, ApiSecretOverride(MoveTemp(InApiSecretOverride))
{
}

FString FEFBAdminAnalytics::ResolveApiSecret() const
{
	if (!ApiSecretOverride.IsEmpty())
	{
		return ApiSecretOverride;
	}
	const FString EnvSecret = FPlatformMisc::GetEnvironmentVariable(TEXT("FIREBASE_GA4_API_SECRET"));
	if (!EnvSecret.IsEmpty())
	{
		return EnvSecret;
	}
	FString Stored;
	if (!MeasurementId.IsEmpty() && FEFCredentialStore::Load(TEXT("UnrealExtendedFirebaseGa4"), MeasurementId, Stored) && !Stored.IsEmpty())
	{
		return Stored;
	}
	return FString();
}

void FEFBAdminAnalytics::SendEvents(
	const FString& ClientId,
	const FString& UserId,
	const TArray<FEFBAdminAnalyticsEvent>& Events,
	TFunction<void(const FEFBError&)> OnComplete,
	bool bDebugValidate)
{
	if (MeasurementId.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Analytics, TEXT("GA4 MeasurementId is not configured."), true));
		return;
	}
	const FString ApiSecret = ResolveApiSecret();
	if (ApiSecret.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Analytics, TEXT("GA4 API secret not found in FIREBASE_GA4_API_SECRET or credential store."), true));
		return;
	}
	if (ClientId.IsEmpty() || Events.Num() == 0 || Events.Num() > 25)
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::Analytics, TEXT("SendEvents requires a non-empty ClientId and 1 to 25 events."), true));
		return;
	}

	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("client_id"), ClientId);
	if (!UserId.IsEmpty())
	{
		Root->SetStringField(TEXT("user_id"), UserId);
	}

	TArray<TSharedPtr<FJsonValue>> EventArr;
	for (const FEFBAdminAnalyticsEvent& Ev : Events)
	{
		const TSharedRef<FJsonObject> EvObj = MakeShared<FJsonObject>();
		EvObj->SetStringField(TEXT("name"), Ev.Name);
		const TSharedRef<FJsonObject> ParamsObj = MakeShared<FJsonObject>();
		for (const TPair<FString, FString>& Pair : Ev.Params)
		{
			double NumVal = 0.0;
			if (EFBAdminOpsPrivate::TryParseStrictNumber(Pair.Value, NumVal))
			{
				ParamsObj->SetNumberField(Pair.Key, NumVal);
			}
			else
			{
				ParamsObj->SetStringField(Pair.Key, Pair.Value);
			}
		}
		EvObj->SetObjectField(TEXT("params"), ParamsObj);
		EventArr.Add(MakeShared<FJsonValueObject>(EvObj));
	}
	Root->SetArrayField(TEXT("events"), EventArr);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Analytics;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.bExpectJson = bDebugValidate;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.AuthorizerOverride = MakeShared<FEFBNullAuthorizer>();
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::Ga4CollectUrl(bEuEndpoint, bDebugValidate);
	Req.Http.QueryParameters.Add(TEXT("measurement_id"), MeasurementId);
	Req.Http.QueryParameters.Add(TEXT("api_secret"), ApiSecret);
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Root);
	Req.TracePathTemplate = TEXT("/mp/collect");

	RestClient->Send(Req, [bDebugValidate, OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (Resp.IsOk() && bDebugValidate && !Resp.Body.IsEmpty())
		{
			TSharedPtr<FJsonObject> DebugRoot;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
			const TArray<TSharedPtr<FJsonValue>>* Messages = nullptr;
			if (FJsonSerializer::Deserialize(Reader, DebugRoot) && DebugRoot.IsValid()
				&& DebugRoot->TryGetArrayField(TEXT("validationMessages"), Messages) && Messages)
			{
				for (const TSharedPtr<FJsonValue>& Val : *Messages)
				{
					if (!Val.IsValid() || !Val->AsObject().IsValid()) continue;
					FString FieldPath, Desc, Code;
					Val->AsObject()->TryGetStringField(TEXT("fieldPath"), FieldPath);
					Val->AsObject()->TryGetStringField(TEXT("description"), Desc);
					Val->AsObject()->TryGetStringField(TEXT("validationCode"), Code);
					UE_LOG(LogExtendedFirebaseAdmin, Warning, TEXT("GA4 Admin debug validation [%s] %s: %s"), *Code, *FieldPath, *Desc);
				}
			}
		}
		if (OnComplete) OnComplete(Resp.Error);
	});
}
