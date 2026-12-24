// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Services/EFBAdminServices.h"

#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "EFBChecks.h"
#include "EFBCodecs.h"
#include "EFBRestEndpoints.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace EFBAdminAuthDataPrivate
{
	FEFBAdminUserRecord ParseUserRecord(const TSharedPtr<FJsonObject>& Obj)
	{
		FEFBAdminUserRecord Rec;
		if (!Obj.IsValid())
		{
			return Rec;
		}
		Obj->TryGetStringField(TEXT("localId"), Rec.Uid);
		Obj->TryGetStringField(TEXT("email"), Rec.Email);
		Obj->TryGetBoolField(TEXT("emailVerified"), Rec.bEmailVerified);
		Obj->TryGetStringField(TEXT("displayName"), Rec.DisplayName);
		Obj->TryGetStringField(TEXT("photoUrl"), Rec.PhotoUrl);
		Obj->TryGetStringField(TEXT("phoneNumber"), Rec.PhoneNumber);
		Obj->TryGetBoolField(TEXT("disabled"), Rec.bDisabled);
		Obj->TryGetStringField(TEXT("customAttributes"), Rec.CustomClaimsJson);

		FString ValidSinceStr, CreatedStr, LastLoginStr;
		if (Obj->TryGetStringField(TEXT("validSince"), ValidSinceStr))
		{
			Rec.ValidSinceSeconds = FCString::Atoi64(*ValidSinceStr);
		}
		if (Obj->TryGetStringField(TEXT("createdAt"), CreatedStr))
		{
			Rec.CreatedAtMs = FCString::Atoi64(*CreatedStr);
		}
		if (Obj->TryGetStringField(TEXT("lastLoginAt"), LastLoginStr))
		{
			Rec.LastLoginAtMs = FCString::Atoi64(*LastLoginStr);
		}
		return Rec;
	}

	void ApplyFirestorePreconditionsQuery(const FEFBWriteOptions& Options, TMap<FString, FString>& QueryParams)
	{
		if (Options.bHasPreconditionExists)
		{
			QueryParams.Add(TEXT("currentDocument.exists"), Options.bPreconditionExists ? TEXT("true") : TEXT("false"));
		}
		else if (Options.bHasPreconditionUpdateTime)
		{
			QueryParams.Add(TEXT("currentDocument.updateTime"), Options.PreconditionUpdateTime.TruncatedToMicroseconds().ToRfc3339());
		}
	}

	FString ExtractParentDocumentPathForQuery(const FEFBFirestoreQuery& Query)
	{
		if (Query.bCollectionGroup || Query.CollectionPath.IsEmpty())
		{
			return FString();
		}
		FString Clean = Query.CollectionPath;
		while (Clean.StartsWith(TEXT("/"))) Clean.RightChopInline(1);
		while (Clean.EndsWith(TEXT("/"))) Clean.LeftChopInline(1);
		int32 LastSlash = INDEX_NONE;
		if (Clean.FindLastChar(TEXT('/'), LastSlash) && LastSlash > 0)
		{
			return Clean.Left(LastSlash);
		}
		return FString();
	}

	FEFBValue ExtractChildPathValue(const FEFBValue& Root, const FString& ChildPath)
	{
		if (ChildPath.IsEmpty())
		{
			return FEFBValue::MakeNull();
		}
		TArray<FString> Segments;
		ChildPath.ParseIntoArray(Segments, TEXT("/"), true);
		FEFBValue Current = Root;
		for (const FString& Seg : Segments)
		{
			FEFBValue Next;
			if (!Current.TryGetField(Seg, Next))
			{
				return FEFBValue::MakeNull();
			}
			Current = MoveTemp(Next);
		}
		return Current;
	}

	/** Sorts RTDB query result keys client-side in deterministic Firebase order (§8.4). */
	void SortDatabaseChildKeys(const FEFBDatabaseQuery& QuerySpec, const TMap<FString, FEFBValue>& Map, TArray<FString>& OutOrderedKeys)
	{
		Map.GetKeys(OutOrderedKeys);
		if (OutOrderedKeys.Num() <= 1)
		{
			return;
		}

		auto CompareValues = [](const FEFBValue& A, const FEFBValue& B) -> int32
		{
			auto Rank = [](const FEFBValue& V) -> int32
			{
				switch (V.GetType())
				{
				case EEFBValueType::Null: return 0;
				case EEFBValueType::Bool: return 1;
				case EEFBValueType::Integer:
				case EEFBValueType::Double: return 2;
				case EEFBValueType::String: return 3;
				default: return 4;
				}
			};
			const int32 RA = Rank(A);
			const int32 RB = Rank(B);
			if (RA != RB) return RA < RB ? -1 : 1;
			if (RA == 1) return (A.AsBool() == B.AsBool()) ? 0 : (A.AsBool() ? 1 : -1);
			if (RA == 2)
			{
				const double DA = A.AsDouble();
				const double DB = B.AsDouble();
				return (DA < DB) ? -1 : ((DA > DB) ? 1 : 0);
			}
			if (RA == 3)
			{
				return A.AsString().Compare(B.AsString(), ESearchCase::CaseSensitive);
			}
			return 0;
		};

		OutOrderedKeys.Sort([&](const FString& KeyA, const FString& KeyB)
		{
			const FEFBValue ValA = Map.FindRef(KeyA);
			const FEFBValue ValB = Map.FindRef(KeyB);
			if (QuerySpec.OrderBy == EEFBDatabaseOrderBy::Value)
			{
				const int32 Cmp = CompareValues(ValA, ValB);
				if (Cmp != 0) return Cmp < 0;
			}
			else if (QuerySpec.OrderBy == EEFBDatabaseOrderBy::Priority)
			{
				FEFBValue PA, PB;
				ValA.TryGetField(TEXT(".priority"), PA);
				ValB.TryGetField(TEXT(".priority"), PB);
				const int32 Cmp = CompareValues(PA, PB);
				if (Cmp != 0) return Cmp < 0;
			}
			else if (QuerySpec.OrderBy == EEFBDatabaseOrderBy::Child && !QuerySpec.OrderByChildPath.IsEmpty())
			{
				const FEFBValue VA = ExtractChildPathValue(ValA, QuerySpec.OrderByChildPath);
				const FEFBValue VB = ExtractChildPathValue(ValB, QuerySpec.OrderByChildPath);
				const int32 Cmp = CompareValues(VA, VB);
				if (Cmp != 0) return Cmp < 0;
			}
			return KeyA.Compare(KeyB, ESearchCase::CaseSensitive) < 0;
		});
	}
}

// ===========================================================================
// FEFBAdminAuth
// ===========================================================================

FEFBAdminAuth::FEFBAdminAuth(
	FString InProjectId,
	TSharedRef<FEFBAdminTokenManager> InTokenManager,
	TSharedRef<FEFBRestClient> InRestClient,
	bool bInAuthEmulatorActive,
	double InClockSkewSeconds,
	double InKeyCacheFallbackSeconds,
	TSharedPtr<IEFBClock> InClock)
	: ProjectId(MoveTemp(InProjectId))
	, TokenManager(MoveTemp(InTokenManager))
	, RestClient(MoveTemp(InRestClient))
	, Clock(InClock.IsValid() ? InClock.ToSharedRef() : FEFBServerClock::GetDefaultClock())
	, CustomTokenMinter(TokenManager, Clock)
	, IdTokenVerifier(MakeShared<FEFBIdTokenVerifier>(ProjectId, RestClient, bInAuthEmulatorActive, InClockSkewSeconds, InKeyCacheFallbackSeconds, Clock))
{
}

void FEFBAdminAuth::LookupAccount(const FString& FieldName, const FString& FieldValue, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete)
{
	if (FieldValue.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Lookup identifier cannot be empty."), true), FEFBAdminUserRecord());
		return;
	}

	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Arr;
	Arr.Add(MakeShared<FJsonValueString>(FieldValue));
	Body->SetArrayField(FieldName, Arr);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Auth;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::IdentityToolkitAdmin(ProjectId, TEXT("accounts:lookup"));
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBAdminUserRecord());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Malformed accounts:lookup JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBAdminUserRecord());
			return;
		}
		const TArray<TSharedPtr<FJsonValue>>* Users = nullptr;
		if (!Root->TryGetArrayField(TEXT("users"), Users) || !Users || Users->Num() == 0
			|| !(*Users)[0].IsValid() || !(*Users)[0]->AsObject().IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::UserNotFound, TEXT("User not found."), false, 404, TEXT("NOT_FOUND"), TEXT("USER_NOT_FOUND"), true), FEFBAdminUserRecord());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Auth, true), EFBAdminAuthDataPrivate::ParseUserRecord((*Users)[0]->AsObject()));
	});
}

void FEFBAdminAuth::GetUserByUid(const FString& Uid, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete)
{
	LookupAccount(TEXT("localId"), Uid, MoveTemp(OnComplete));
}

void FEFBAdminAuth::GetUserByEmail(const FString& Email, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete)
{
	LookupAccount(TEXT("email"), Email, MoveTemp(OnComplete));
}

void FEFBAdminAuth::GetUserByPhoneNumber(const FString& PhoneNumber, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete)
{
	LookupAccount(TEXT("phoneNumber"), PhoneNumber, MoveTemp(OnComplete));
}

void FEFBAdminAuth::CreateUser(const FEFBAdminCreateUserRequest& Request, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete)
{
	if (!Request.Uid.IsEmpty())
	{
		const FEFBError UidErr = EFBChecks::ValidateUid(Request.Uid);
		if (!UidErr.IsOk())
		{
			if (OnComplete) OnComplete(UidErr, FEFBAdminUserRecord());
			return;
		}
	}

	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	if (!Request.Uid.IsEmpty()) Body->SetStringField(TEXT("localId"), Request.Uid);
	if (!Request.Email.IsEmpty()) Body->SetStringField(TEXT("email"), Request.Email);
	if (Request.bEmailVerified) Body->SetBoolField(TEXT("emailVerified"), true);
	if (!Request.Password.IsEmpty()) Body->SetStringField(TEXT("password"), Request.Password);
	if (!Request.DisplayName.IsEmpty()) Body->SetStringField(TEXT("displayName"), Request.DisplayName);
	if (!Request.PhotoUrl.IsEmpty()) Body->SetStringField(TEXT("photoUrl"), Request.PhotoUrl);
	if (!Request.PhoneNumber.IsEmpty()) Body->SetStringField(TEXT("phoneNumber"), Request.PhoneNumber);
	if (Request.bDisabled) Body->SetBoolField(TEXT("disabled"), true);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Auth;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::NonIdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::IdentityToolkitAdmin(ProjectId, TEXT("accounts"));
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [Request, OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBAdminUserRecord());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Malformed CreateUser JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBAdminUserRecord());
			return;
		}
		FEFBAdminUserRecord Rec = EFBAdminAuthDataPrivate::ParseUserRecord(Root);
		if (Rec.Email.IsEmpty()) Rec.Email = Request.Email;
		if (Rec.DisplayName.IsEmpty()) Rec.DisplayName = Request.DisplayName;
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Auth, true), Rec);
	});
}

void FEFBAdminAuth::UpdateUser(const FEFBAdminUpdateUserRequest& Request, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete)
{
	const FEFBError UidErr = EFBChecks::ValidateUid(Request.Uid);
	if (!UidErr.IsOk())
	{
		if (OnComplete) OnComplete(UidErr, FEFBAdminUserRecord());
		return;
	}

	if (Request.bSetCustomClaims)
	{
		FEFBError ClaimsErr;
		if (!FEFBCustomTokenMinter::ValidateCustomClaimsJson(Request.CustomClaimsJson, ClaimsErr))
		{
			if (OnComplete) OnComplete(ClaimsErr, FEFBAdminUserRecord());
			return;
		}
	}

	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("localId"), Request.Uid);
	if (Request.bSetEmail) Body->SetStringField(TEXT("email"), Request.Email);
	if (Request.bSetEmailVerified) Body->SetBoolField(TEXT("emailVerified"), Request.bEmailVerified);
	if (Request.bSetPassword) Body->SetStringField(TEXT("password"), Request.Password);
	if (Request.bSetDisplayName) Body->SetStringField(TEXT("displayName"), Request.DisplayName);
	if (Request.bSetPhotoUrl) Body->SetStringField(TEXT("photoUrl"), Request.PhotoUrl);
	if (Request.bSetDisabled) Body->SetBoolField(TEXT("disableUser"), Request.bDisabled);
	if (Request.bSetCustomClaims) Body->SetStringField(TEXT("customAttributes"), Request.CustomClaimsJson.IsEmpty() ? TEXT("{}") : Request.CustomClaimsJson);
	if (Request.bSetValidSince) Body->SetStringField(TEXT("validSince"), LexToString(Request.ValidSinceSeconds));

	FEFBRestRequest Req;
	Req.Service = EEFBService::Auth;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::IdentityToolkitAdmin(ProjectId, TEXT("accounts:update"));
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBAdminUserRecord());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Malformed UpdateUser JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBAdminUserRecord());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Auth, true), EFBAdminAuthDataPrivate::ParseUserRecord(Root));
	});
}

void FEFBAdminAuth::SetCustomUserClaims(const FString& Uid, const FString& CustomClaimsJson, TFunction<void(const FEFBError&)> OnComplete)
{
	FEFBAdminUpdateUserRequest Req;
	Req.Uid = Uid;
	Req.bSetCustomClaims = true;
	Req.CustomClaimsJson = CustomClaimsJson;
	UpdateUser(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBError& Err, const FEFBAdminUserRecord&) mutable
	{
		if (OnComplete) OnComplete(Err);
	});
}

void FEFBAdminAuth::RevokeRefreshTokens(const FString& Uid, TFunction<void(const FEFBError&)> OnComplete)
{
	FEFBAdminUpdateUserRequest Req;
	Req.Uid = Uid;
	Req.bSetValidSince = true;
	Req.ValidSinceSeconds = Clock->NowUtc().ToUnixTimestamp();
	UpdateUser(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBError& Err, const FEFBAdminUserRecord&) mutable
	{
		if (OnComplete) OnComplete(Err);
	});
}

void FEFBAdminAuth::DeleteUser(const FString& Uid, TFunction<void(const FEFBError&)> OnComplete)
{
	const FEFBError UidErr = EFBChecks::ValidateUid(Uid);
	if (!UidErr.IsOk())
	{
		if (OnComplete) OnComplete(UidErr);
		return;
	}

	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("localId"), Uid);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Auth;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::IdentityToolkitAdmin(ProjectId, TEXT("accounts:delete"));
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (OnComplete) OnComplete(Resp.Error);
	});
}

void FEFBAdminAuth::BatchDeleteUsers(const TArray<FString>& Uids, TFunction<void(const FEFBError&, const FEFBBatchResult&)> OnComplete)
{
	if (Uids.Num() == 0 || Uids.Num() > 1000)
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::Auth, TEXT("BatchDeleteUsers accepts 1 to 1,000 uids."), true), FEFBBatchResult());
		return;
	}

	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Arr;
	Arr.Reserve(Uids.Num());
	for (const FString& Uid : Uids)
	{
		Arr.Add(MakeShared<FJsonValueString>(Uid));
	}
	Body->SetArrayField(TEXT("localIds"), Arr);
	Body->SetBoolField(TEXT("force"), true);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Auth;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::IdentityToolkitAdmin(ProjectId, TEXT("accounts:batchDelete"));
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [Uids, OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBBatchResult());
			return;
		}

		TMap<int32, FString> ErrorsByIndex;
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!Resp.Body.TrimStartAndEnd().IsEmpty() && (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()))
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Malformed accounts:batchDelete JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBBatchResult());
			return;
		}
		const TArray<TSharedPtr<FJsonValue>>* Errors = nullptr;
		if (Root.IsValid() && Root->TryGetArrayField(TEXT("errors"), Errors) && Errors)
		{
			for (const TSharedPtr<FJsonValue>& Val : *Errors)
			{
				if (!Val.IsValid() || !Val->AsObject().IsValid()) continue;
				int32 Idx = -1;
				FString Msg;
				Val->AsObject()->TryGetNumberField(TEXT("index"), Idx);
				Val->AsObject()->TryGetStringField(TEXT("message"), Msg);
				if (Idx >= 0)
				{
					ErrorsByIndex.Add(Idx, Msg);
				}
			}
		}

		FEFBBatchResult Batch;
		Batch.Items.Reserve(Uids.Num());
		for (int32 i = 0; i < Uids.Num(); ++i)
		{
			FEFBBatchItemResult Item;
			Item.Index = i;
			Item.ItemId = Uids[i];
			if (const FString* ErrMsg = ErrorsByIndex.Find(i))
			{
				FString Reason;
				bool bRetry = false;
				const FString Code = EFBErrorMapper::MapAuthReason(*ErrMsg, Reason, bRetry);
				Item.Error = FEFBError::Make(EEFBService::Auth, Code, *ErrMsg, bRetry, 400, FString(), Reason, true);
			}
			else
			{
				Item.Error = FEFBError::Ok(EEFBService::Auth, true);
			}
			Batch.Items.Add(MoveTemp(Item));
		}

		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Auth, true), Batch);
	});
}

void FEFBAdminAuth::ListUsers(int32 MaxResults, const FString& PageToken, TFunction<void(const FEFBError&, const FEFBAdminListUsersResult&)> OnComplete)
{
	const int32 Clamped = FMath::Clamp(MaxResults <= 0 ? 1000 : MaxResults, 1, 1000);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Auth;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::IdentityToolkitAdmin(ProjectId, TEXT("accounts:batchGet"));
	Req.Http.QueryParameters.Add(TEXT("maxResults"), LexToString(Clamped));
	if (!PageToken.IsEmpty())
	{
		Req.Http.QueryParameters.Add(TEXT("nextPageToken"), PageToken);
	}

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBAdminListUsersResult());
			return;
		}
		FEFBAdminListUsersResult Result;
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Malformed accounts:batchGet JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBAdminListUsersResult());
			return;
		}
		Root->TryGetStringField(TEXT("nextPageToken"), Result.NextPageToken);
		const TArray<TSharedPtr<FJsonValue>>* Users = nullptr;
		if (Root->TryGetArrayField(TEXT("users"), Users) && Users)
		{
			for (const TSharedPtr<FJsonValue>& Val : *Users)
			{
				if (Val.IsValid() && Val->AsObject().IsValid())
				{
					Result.Users.Add(EFBAdminAuthDataPrivate::ParseUserRecord(Val->AsObject()));
				}
			}
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Auth, true), Result);
	});
}

void FEFBAdminAuth::GenerateOobLink(const FString& RequestType, const FString& Email, TFunction<void(const FEFBError&, const FString& ActionLink)> OnComplete)
{
	const FEFBError EmailErr = EFBChecks::ValidateEmailSyntax(Email);
	if (!EmailErr.IsOk())
	{
		if (OnComplete) OnComplete(EmailErr, FString());
		return;
	}

	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("requestType"), RequestType);
	Body->SetStringField(TEXT("email"), Email);
	Body->SetBoolField(TEXT("returnOobLink"), true);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Auth;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::NonIdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::IdentityToolkitAdmin(ProjectId, TEXT("accounts:sendOobCode"));
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FString());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		FString Link;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid() || !Root->TryGetStringField(TEXT("oobLink"), Link))
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("sendOobCode response missing oobLink."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FString());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Auth, true), Link);
	});
}

void FEFBAdminAuth::GeneratePasswordResetLink(const FString& Email, TFunction<void(const FEFBError&, const FString& ActionLink)> OnComplete)
{
	GenerateOobLink(TEXT("PASSWORD_RESET"), Email, MoveTemp(OnComplete));
}

void FEFBAdminAuth::GenerateEmailVerificationLink(const FString& Email, TFunction<void(const FEFBError&, const FString& ActionLink)> OnComplete)
{
	GenerateOobLink(TEXT("VERIFY_EMAIL"), Email, MoveTemp(OnComplete));
}

void FEFBAdminAuth::VerifyIdToken(const FString& IdToken, bool bCheckRevoked, TFunction<void(const FEFBError&, const FEFBVerifiedIdToken&)> OnComplete)
{
	IdTokenVerifier->VerifyIdToken(IdToken, bCheckRevoked, MoveTemp(OnComplete));
}

void FEFBAdminAuth::CreateCustomToken(const FString& Uid, const FString& DeveloperClaimsJson, TFunction<void(const FEFBError&, const FString& CustomToken)> OnComplete, int32 ExpiresInSeconds)
{
	CustomTokenMinter.CreateCustomToken(Uid, DeveloperClaimsJson, MoveTemp(OnComplete), ExpiresInSeconds);
}

// ===========================================================================
// FEFBAdminFirestore
// ===========================================================================

FEFBAdminFirestore::FEFBAdminFirestore(FString InProjectId, TSharedRef<FEFBRestClient> InRestClient, FString InDefaultDatabaseId)
	: ProjectId(MoveTemp(InProjectId))
	, RestClient(MoveTemp(InRestClient))
	, DefaultDatabaseId(InDefaultDatabaseId.IsEmpty() ? TEXT("(default)") : MoveTemp(InDefaultDatabaseId))
	, AliveToken(MakeShared<std::atomic<bool>>(true))
{
}

FEFBAdminFirestore::~FEFBAdminFirestore()
{
	AliveToken->store(false, std::memory_order_release);
}

void FEFBAdminFirestore::GetDocument(const FString& DocumentPath, TFunction<void(const FEFBError&, const FEFBDocument&)> OnComplete, const FString& DatabaseId)
{
	const FEFBError PathErr = EFBChecks::ValidateDocumentPath(DocumentPath);
	if (!PathErr.IsOk())
	{
		if (OnComplete) OnComplete(PathErr, FEFBDocument());
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::FirestoreDocumentUrl(ProjectId, ResolveDb(DatabaseId), DocumentPath);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBDocument());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		FEFBDocument Doc;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !EFBCodecs::FirestoreDocumentJsonToDocument(Root, Doc))
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("Failed to parse Firestore document JSON."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBDocument());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Firestore, true), Doc);
	});
}

void FEFBAdminFirestore::SetDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId)
{
	const FEFBError CheckErr = EFBChecks::ValidateFirestoreFields(DocumentPath, Fields);
	if (!CheckErr.IsOk())
	{
		if (OnComplete) OnComplete(CheckErr);
		return;
	}

	const FString Db = ResolveDb(DatabaseId);
	FString Url = EFBRestEndpoints::FirestoreDocumentUrl(ProjectId, Db, DocumentPath);

	const bool bUseMerge = Options.bMerge || Options.MergeFields.Num() > 0;
	if (bUseMerge)
	{
		TArray<FString> MaskFields = Options.MergeFields;
		if (MaskFields.Num() == 0)
		{
			Fields.GetKeys(MaskFields);
		}
		// An empty merge (0 mask fields) on PATCH would omit updateMask and wipe the whole document; use Commit with empty mask instead.
		if (MaskFields.Num() == 0)
		{
			FEFBWriteBatch Batch;
			Batch.Set(DocumentPath, Fields, Options);
			Commit(Batch, MoveTemp(OnComplete), DatabaseId);
			return;
		}
		for (FString& Path : MaskFields)
		{
			FString Formatted, Err;
			if (EFBChecks::ParseAndFormatFieldPath(Path, Formatted, Err))
			{
				Path = Formatted;
			}
		}
		Url = EFBRestEndpoints::AppendRepeatedQueryParam(Url, TEXT("updateMask.fieldPaths"), MaskFields);
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.WriteOrderKey = TEXT("admin_fs:") + Db + TEXT(":") + DocumentPath;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Patch;
	Req.Http.Url = Url;
	EFBAdminAuthDataPrivate::ApplyFirestorePreconditionsQuery(Options, Req.Http.QueryParameters);
	Req.Http.Body = EFBCodecs::SerializeJsonObject(EFBCodecs::FieldsToFirestoreDocumentJson(Fields));

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (OnComplete) OnComplete(Resp.Error);
	});
}

void FEFBAdminFirestore::UpdateDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId)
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
	Commit(Batch, MoveTemp(OnComplete), DatabaseId);
}

void FEFBAdminFirestore::DeleteDocument(const FString& DocumentPath, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId)
{
	const FEFBError PathErr = EFBChecks::ValidateDocumentPath(DocumentPath);
	if (!PathErr.IsOk())
	{
		if (OnComplete) OnComplete(PathErr);
		return;
	}

	const FString Db = ResolveDb(DatabaseId);
	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.WriteOrderKey = TEXT("admin_fs:") + Db + TEXT(":") + DocumentPath;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Delete;
	Req.Http.Url = EFBRestEndpoints::FirestoreDocumentUrl(ProjectId, Db, DocumentPath);
	EFBAdminAuthDataPrivate::ApplyFirestorePreconditionsQuery(Options, Req.Http.QueryParameters);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (OnComplete) OnComplete(Resp.Error);
	});
}

void FEFBAdminFirestore::Commit(const FEFBWriteBatch& Batch, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId, const FString& TransactionId)
{
	const FEFBError CheckErr = EFBChecks::ValidateFirestoreBatch(Batch);
	if (!CheckErr.IsOk())
	{
		if (OnComplete) OnComplete(CheckErr);
		return;
	}

	bool bHasNonIdempotent = false;
	for (const FEFBWriteOp& Op : Batch.Operations)
	{
		for (const FEFBFieldTransform& Tf : Op.Transforms)
		{
			if (!Tf.IsIdempotent())
			{
				bHasNonIdempotent = true;
			}
		}
	}

	const FString Db = ResolveDb(DatabaseId);
	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.RetryKind = bHasNonIdempotent ? EEFBRetryKind::NonIdempotentWrite : EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreCommitUrl(ProjectId, Db);
	Req.Http.Body = EFBRestEndpoints::BuildFirestoreCommitBody(ProjectId, Db, Batch, TransactionId);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (OnComplete) OnComplete(Resp.Error);
	});
}

void FEFBAdminFirestore::BatchWrite(const FEFBWriteBatch& Batch, TFunction<void(const FEFBError&, const FEFBBatchResult&)> OnComplete, const FString& DatabaseId)
{
	const FEFBError CheckErr = EFBChecks::ValidateFirestoreBatch(Batch);
	if (!CheckErr.IsOk())
	{
		if (OnComplete) OnComplete(CheckErr, FEFBBatchResult());
		return;
	}

	const FString Db = ResolveDb(DatabaseId);
	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::NonIdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreBatchWriteUrl(ProjectId, Db);
	Req.Http.Body = EFBRestEndpoints::BuildFirestoreCommitBody(ProjectId, Db, Batch);

	RestClient->Send(Req, [Batch, OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBBatchResult());
			return;
		}

		FEFBBatchResult Result;
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("Malformed Firestore batchWrite JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBBatchResult());
			return;
		}
		const TArray<TSharedPtr<FJsonValue>>* StatusArr = nullptr;
		if (Root->TryGetArrayField(TEXT("status"), StatusArr) && StatusArr)
		{
			for (int32 i = 0; i < StatusArr->Num(); ++i)
			{
				FEFBBatchItemResult Item;
				Item.Index = i;
				Item.ItemId = Batch.Operations.IsValidIndex(i) ? Batch.Operations[i].DocumentPath : LexToString(i);
				int32 RpcCode = 0;
				FString Msg;
				if ((*StatusArr)[i].IsValid() && (*StatusArr)[i]->AsObject().IsValid())
				{
					(*StatusArr)[i]->AsObject()->TryGetNumberField(TEXT("code"), RpcCode);
					(*StatusArr)[i]->AsObject()->TryGetStringField(TEXT("message"), Msg);
				}
				if (RpcCode == 0)
				{
					Item.Error = FEFBError::Ok(EEFBService::Firestore, true);
				}
				else
				{
					Item.Error = EFBErrorMapper::FromNativeCode(EEFBService::Firestore, RpcCode, Msg, true);
					Item.Error.Result.Source = EFBResultSources::FirebaseAdmin;
				}
				Result.Items.Add(MoveTemp(Item));
			}
		}

		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Firestore, true), Result);
	});
}

void FEFBAdminFirestore::BatchGet(const TArray<FString>& DocumentPaths, TFunction<void(const FEFBError&, const TArray<FEFBDocument>&)> OnComplete, const FString& DatabaseId, const FString& TransactionId)
{
	if (DocumentPaths.Num() == 0)
	{
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Firestore, true), {});
		return;
	}

	const FString Db = ResolveDb(DatabaseId);
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> DocsArr;
	for (const FString& Path : DocumentPaths)
	{
		const FEFBError PathErr = EFBChecks::ValidateDocumentPath(Path);
		if (!PathErr.IsOk())
		{
			if (OnComplete) OnComplete(PathErr, {});
			return;
		}
		DocsArr.Add(MakeShared<FJsonValueString>(EFBRestEndpoints::FirestoreDocumentResourceName(ProjectId, Db, Path)));
	}
	Body->SetArrayField(TEXT("documents"), DocsArr);
	if (!TransactionId.IsEmpty())
	{
		Body->SetStringField(TEXT("transaction"), TransactionId);
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreBatchGetUrl(ProjectId, Db);
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, {});
			return;
		}

		TArray<TSharedPtr<FJsonValue>> Items;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Items))
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("Invalid or truncated batchGet JSON array."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), {});
			return;
		}

		TArray<FEFBDocument> OutDocs;
		for (const TSharedPtr<FJsonValue>& Val : Items)
		{
			if (!Val.IsValid() || !Val->AsObject().IsValid()) continue;
			const TSharedPtr<FJsonObject>* FoundObj = nullptr;
			FString MissingName;
			if (Val->AsObject()->TryGetObjectField(TEXT("found"), FoundObj) && FoundObj && FoundObj->IsValid())
			{
				FEFBDocument Doc;
				if (EFBCodecs::FirestoreDocumentJsonToDocument(*FoundObj, Doc))
				{
					OutDocs.Add(MoveTemp(Doc));
				}
			}
			else if (Val->AsObject()->TryGetStringField(TEXT("missing"), MissingName))
			{
				FEFBDocument MissingDoc;
				MissingDoc.Path = EFBCodecs::ExtractRelativeDocumentPath(MissingName);
				MissingDoc.bExists = false;
				OutDocs.Add(MoveTemp(MissingDoc));
			}
		}

		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Firestore, true), OutDocs);
	});
}

void FEFBAdminFirestore::RunQuery(const FEFBFirestoreQuery& Query, TFunction<void(const FEFBError&, const FEFBQueryResult&)> OnComplete, const FString& DatabaseId)
{
	const FEFBError CheckErr = EFBChecks::ValidateFirestoreQuery(Query);
	if (!CheckErr.IsOk())
	{
		if (OnComplete) OnComplete(CheckErr, FEFBQueryResult());
		return;
	}

	const FString Db = ResolveDb(DatabaseId);
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetObjectField(TEXT("structuredQuery"), EFBCodecs::QueryToStructuredQueryJson(Query));

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreRunQueryUrl(ProjectId, Db, EFBAdminAuthDataPrivate::ExtractParentDocumentPathForQuery(Query));
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBQueryResult());
			return;
		}
		FEFBQueryResult Result;
		if (!EFBCodecs::ParseRunQueryResponse(Resp.Body, Result))
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("Invalid or truncated Firestore runQuery JSON array."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBQueryResult());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Firestore, true), Result);
	});
}

void FEFBAdminFirestore::RunAggregationQuery(const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations, TFunction<void(const FEFBError&, const FEFBAggregationResult&)> OnComplete, const FString& DatabaseId)
{
	const FEFBError QErr = EFBChecks::ValidateFirestoreQuery(Query);
	if (!QErr.IsOk())
	{
		if (OnComplete) OnComplete(QErr, FEFBAggregationResult());
		return;
	}
	if (Aggregations.Num() == 0 || Aggregations.Num() > 5)
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore aggregation queries require 1 to 5 aggregations."), true), FEFBAggregationResult());
		return;
	}

	const FString Db = ResolveDb(DatabaseId);
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetObjectField(TEXT("structuredAggregationQuery"), EFBCodecs::QueryToAggregationQueryJson(Query, Aggregations));

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreRunAggregationQueryUrl(ProjectId, Db, EFBAdminAuthDataPrivate::ExtractParentDocumentPathForQuery(Query));
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBAggregationResult());
			return;
		}
		FEFBAggregationResult Result;
		if (!EFBCodecs::ParseAggregationResponse(Resp.Body, Result))
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("Invalid Firestore runAggregationQuery response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBAggregationResult());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Firestore, true), Result);
	});
}

void FEFBAdminFirestore::ListDocuments(const FString& CollectionPath, int32 PageSize, const FString& PageToken, TFunction<void(const FEFBError&, const TArray<FEFBDocument>&, const FString& NextPageToken)> OnComplete, const FString& DatabaseId)
{
	const FEFBError PathErr = EFBChecks::ValidateCollectionPath(CollectionPath);
	if (!PathErr.IsOk())
	{
		if (OnComplete) OnComplete(PathErr, {}, FString());
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::FirestoreDocumentUrl(ProjectId, ResolveDb(DatabaseId), CollectionPath);
	if (PageSize > 0) Req.Http.QueryParameters.Add(TEXT("pageSize"), LexToString(PageSize));
	if (!PageToken.IsEmpty()) Req.Http.QueryParameters.Add(TEXT("pageToken"), PageToken);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, {}, FString());
			return;
		}
		TArray<FEFBDocument> Docs;
		FString NextToken;
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("Malformed Firestore listDocuments JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), {}, FString());
			return;
		}
		Root->TryGetStringField(TEXT("nextPageToken"), NextToken);
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Root->TryGetArrayField(TEXT("documents"), Arr) && Arr)
		{
			for (const TSharedPtr<FJsonValue>& Val : *Arr)
			{
				FEFBDocument Doc;
				if (Val.IsValid() && Val->AsObject().IsValid() && EFBCodecs::FirestoreDocumentJsonToDocument(Val->AsObject(), Doc))
				{
					Docs.Add(MoveTemp(Doc));
				}
			}
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Firestore, true), Docs, NextToken);
	});
}

void FEFBAdminFirestore::BeginTransaction(bool bReadOnly, TFunction<void(const FEFBError&, const FString& TransactionId)> OnComplete, const FString& DatabaseId, const FString& RetryTransactionId)
{
	const TSharedRef<FJsonObject> Options = MakeShared<FJsonObject>();
	if (bReadOnly)
	{
		Options->SetObjectField(TEXT("readOnly"), MakeShared<FJsonObject>());
	}
	else
	{
		const TSharedRef<FJsonObject> ReadWrite = MakeShared<FJsonObject>();
		if (!RetryTransactionId.IsEmpty())
		{
			ReadWrite->SetStringField(TEXT("retryTransaction"), RetryTransactionId);
		}
		Options->SetObjectField(TEXT("readWrite"), ReadWrite);
	}
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetObjectField(TEXT("options"), Options);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreBeginTransactionUrl(ProjectId, ResolveDb(DatabaseId));
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FString());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		FString TxId;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid() || !Root->TryGetStringField(TEXT("transaction"), TxId))
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Internal, TEXT("beginTransaction response missing transaction id."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FString());
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Firestore, true), TxId);
	});
}

void FEFBAdminFirestore::RollbackTransaction(const FString& TransactionId, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("transaction"), TransactionId);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Firestore;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::FirestoreRollbackUrl(ProjectId, ResolveDb(DatabaseId));
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (OnComplete) OnComplete(Resp.Error);
	});
}

void FEFBAdminFirestore::RunTransaction(
	const TArray<FString>& ReadPaths,
	TFunction<bool(const TArray<FEFBDocument>& ReadDocs, FEFBWriteBatch& OutWrites, FEFBError& OutAbortError)> Mutator,
	TFunction<void(const FEFBError&)> OnComplete,
	const FString& DatabaseId,
	int32 MaxAttempts)
{
	if (!Mutator)
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Transaction mutator callback is null."), true));
		return;
	}

	const FString Db = ResolveDb(DatabaseId);
	struct FTxState : public TSharedFromThis<FTxState>
	{
		FEFBAdminFirestore* Owner = nullptr;
		TSharedRef<std::atomic<bool>> Alive;
		FString Db;
		TArray<FString> ReadPaths;
		TFunction<bool(const TArray<FEFBDocument>&, FEFBWriteBatch&, FEFBError&)> Mutator;
		TFunction<void(const FEFBError&)> OnComplete;
		int32 AttemptsLeft = 5;
		int32 AttemptIndex = 0;

		explicit FTxState(TSharedRef<std::atomic<bool>> InAlive)
			: Alive(MoveTemp(InAlive))
		{
		}

		void ScheduleRetry(const FString& PreviousTxId)
		{
			const float BaseDelaySec = FMath::Min(0.4f, 0.05f * static_cast<float>(1 << FMath::Min(AttemptIndex, 3)));
			const float DelaySec = BaseDelaySec * FMath::FRandRange(0.5f, 1.5f);
			++AttemptIndex;
			TSharedRef<FTxState> SelfRef = AsShared();
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([SelfRef, PreviousTxId](float)
			{
				if (!SelfRef->Alive->load(std::memory_order_acquire))
				{
					if (SelfRef->OnComplete) SelfRef->OnComplete(FEFBError::Cancelled(EEFBService::Firestore, true));
					return false;
				}
				SelfRef->RunAttempt(PreviousTxId);
				return false;
			}), DelaySec);
		}

		void RunAttempt(const FString& RetryTransactionId = FString())
		{
			if (!Alive->load(std::memory_order_acquire))
			{
				if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Firestore, true));
				return;
			}
			TSharedRef<FTxState> SelfRef = AsShared();
			Owner->BeginTransaction(false, [SelfRef](const FEFBError& BeginErr, const FString& TxId)
			{
				if (!SelfRef->Alive->load(std::memory_order_acquire))
				{
					if (SelfRef->OnComplete) SelfRef->OnComplete(FEFBError::Cancelled(EEFBService::Firestore, true));
					return;
				}
				if (!BeginErr.IsOk())
				{
					if (SelfRef->OnComplete) SelfRef->OnComplete(BeginErr);
					return;
				}
				SelfRef->Owner->BatchGet(SelfRef->ReadPaths, [SelfRef, TxId](const FEFBError& GetErr, const TArray<FEFBDocument>& Docs)
				{
					if (!SelfRef->Alive->load(std::memory_order_acquire))
					{
						if (SelfRef->OnComplete) SelfRef->OnComplete(FEFBError::Cancelled(EEFBService::Firestore, true));
						return;
					}
					if (!GetErr.IsOk())
					{
						if (GetErr.HasCode(EFBResultCodes::Aborted) && --SelfRef->AttemptsLeft > 0)
						{
							SelfRef->ScheduleRetry(TxId);
							return;
						}
						SelfRef->Owner->RollbackTransaction(TxId, nullptr, SelfRef->Db);
						if (SelfRef->OnComplete) SelfRef->OnComplete(GetErr);
						return;
					}

					FEFBWriteBatch Writes;
					FEFBError AbortErr = FEFBError::Ok(EEFBService::Firestore, true);
					const bool bProceed = SelfRef->Mutator(Docs, Writes, AbortErr);
					if (!bProceed)
					{
						SelfRef->Owner->RollbackTransaction(TxId, nullptr, SelfRef->Db);
						if (SelfRef->OnComplete) SelfRef->OnComplete(AbortErr.IsOk() ? FEFBError::Cancelled(EEFBService::Firestore, true) : AbortErr);
						return;
					}

					SelfRef->Owner->Commit(Writes, [SelfRef, TxId](const FEFBError& CommitErr)
					{
						if (!SelfRef->Alive->load(std::memory_order_acquire))
						{
							if (SelfRef->OnComplete) SelfRef->OnComplete(FEFBError::Cancelled(EEFBService::Firestore, true));
							return;
						}
						if (CommitErr.IsOk())
						{
							if (SelfRef->OnComplete) SelfRef->OnComplete(CommitErr);
							return;
						}
						if (CommitErr.HasCode(EFBResultCodes::Aborted) && --SelfRef->AttemptsLeft > 0)
						{
							// Retry with retryTransaction & backoff per Firestore v1 spec (§11.7); do not rollback before retry.
							SelfRef->ScheduleRetry(TxId);
							return;
						}
						SelfRef->Owner->RollbackTransaction(TxId, nullptr, SelfRef->Db);
						if (SelfRef->OnComplete) SelfRef->OnComplete(CommitErr);
					}, SelfRef->Db, TxId);
				}, SelfRef->Db, TxId);
			}, Db, RetryTransactionId);
		}
	};

	TSharedRef<FTxState> State = MakeShared<FTxState>(AliveToken);
	State->Owner = this;
	State->Db = Db;
	State->ReadPaths = ReadPaths;
	State->Mutator = MoveTemp(Mutator);
	State->OnComplete = MoveTemp(OnComplete);
	State->AttemptsLeft = FMath::Clamp(MaxAttempts, 1, 10);
	State->RunAttempt();
}

// ===========================================================================
// FEFBAdminDatabase
// ===========================================================================

FEFBAdminDatabase::FEFBAdminDatabase(FString InDatabaseUrl, TSharedRef<FEFBRestClient> InRestClient, TSharedPtr<IEFBClock> InClock)
	: DatabaseUrl(MoveTemp(InDatabaseUrl))
	, RestClient(MoveTemp(InRestClient))
	, Clock(InClock.IsValid() ? InClock.ToSharedRef() : FEFBServerClock::GetDefaultClock())
{
}

void FEFBAdminDatabase::AttachOverride(FEFBRestRequest& Req) const
{
	if (!AuthVariableOverrideJson.IsEmpty())
	{
		Req.Http.QueryParameters.Add(TEXT("auth_variable_override"), AuthVariableOverrideJson);
	}
}

void FEFBAdminDatabase::GetValue(const FString& Path, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnComplete, bool bShallow, bool bRequestETag)
{
	if (DatabaseUrl.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured."), true), FEFBDatabaseSnapshot());
		return;
	}
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	if (!PathErr.IsOk())
	{
		if (OnComplete) OnComplete(PathErr, FEFBDatabaseSnapshot());
		return;
	}

	FEFBDatabaseQuery Q;
	Q.bShallow = bShallow;
	FEFBRestRequest Req;
	Req.Service = EEFBService::Database;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::BuildDatabaseQueryUrl(DatabaseUrl, Path, Q);
	if (bRequestETag)
	{
		Req.Http.Headers.Add(TEXT("X-Firebase-ETag"), TEXT("true"));
	}
	AttachOverride(Req);

	RestClient->Send(Req, [Path, OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBDatabaseSnapshot());
			return;
		}
		FEFBDatabaseSnapshot Snap;
		Snap.Path = Path;
		Snap.ETag = Resp.GetHeader(TEXT("ETag"));
		if (!EFBCodecs::DatabaseJsonStringToValue(Resp.Body, Snap.Value))
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Database, EFBResultCodes::Internal, TEXT("Malformed Realtime Database JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBDatabaseSnapshot());
			return;
		}
		Snap.bExists = !Snap.Value.IsNull();
		if (Snap.Value.IsMap())
		{
			Snap.Value.AsMap().GetKeys(Snap.OrderedChildKeys);
			Snap.OrderedChildKeys.Sort([](const FString& A, const FString& B)
			{
				return A.Compare(B, ESearchCase::CaseSensitive) < 0;
			});
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Database, true), Snap);
	});
}

void FEFBAdminDatabase::Query(const FString& Path, const FEFBDatabaseQuery& QuerySpec, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnComplete)
{
	if (DatabaseUrl.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured."), true), FEFBDatabaseSnapshot());
		return;
	}
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	if (!PathErr.IsOk())
	{
		if (OnComplete) OnComplete(PathErr, FEFBDatabaseSnapshot());
		return;
	}
	const FEFBError QErr = EFBChecks::ValidateDatabaseQuery(QuerySpec);
	if (!QErr.IsOk())
	{
		if (OnComplete) OnComplete(QErr, FEFBDatabaseSnapshot());
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Database;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::BuildDatabaseQueryUrl(DatabaseUrl, Path, QuerySpec);
	AttachOverride(Req);

	RestClient->Send(Req, [Path, QuerySpec, OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBDatabaseSnapshot());
			return;
		}
		FEFBDatabaseSnapshot Snap;
		Snap.Path = Path;
		if (!EFBCodecs::DatabaseJsonStringToValue(Resp.Body, Snap.Value))
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Database, EFBResultCodes::Internal, TEXT("Malformed Realtime Database query JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBDatabaseSnapshot());
			return;
		}
		Snap.bExists = !Snap.Value.IsNull();
		if (Snap.Value.IsMap())
		{
			EFBAdminAuthDataPrivate::SortDatabaseChildKeys(QuerySpec, Snap.Value.AsMap(), Snap.OrderedChildKeys);
		}
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Database, true), Snap);
	});
}

void FEFBAdminDatabase::SetValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&)> OnComplete, const FString& IfMatchETag)
{
	if (DatabaseUrl.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured."), true));
		return;
	}
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	if (!PathErr.IsOk())
	{
		if (OnComplete) OnComplete(PathErr);
		return;
	}
	const FEFBError ValErr = EFBChecks::ValidateDatabaseValue(Value);
	if (!ValErr.IsOk())
	{
		if (OnComplete) OnComplete(ValErr);
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Database;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.WriteOrderKey = TEXT("admin_rtdb:") + Path;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Put;
	Req.Http.Url = EFBRestEndpoints::DatabaseUrl(DatabaseUrl, Path);
	Req.Http.Body = EFBCodecs::ValueToDatabaseJsonString(Value);
	if (!IfMatchETag.IsEmpty())
	{
		Req.Http.Headers.Add(TEXT("if-match"), IfMatchETag);
	}
	AttachOverride(Req);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (OnComplete) OnComplete(Resp.Error);
	});
}

void FEFBAdminDatabase::UpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, TFunction<void(const FEFBError&)> OnComplete)
{
	if (DatabaseUrl.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured."), true));
		return;
	}
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	if (!PathErr.IsOk())
	{
		if (OnComplete) OnComplete(PathErr);
		return;
	}
	for (const TPair<FString, FEFBValue>& Pair : Updates)
	{
		const FEFBError KeyErr = EFBChecks::ValidateDatabasePath(Pair.Key, false);
		if (!KeyErr.IsOk())
		{
			if (OnComplete) OnComplete(KeyErr);
			return;
		}
		const FEFBError ValErr = EFBChecks::ValidateDatabaseValue(Pair.Value);
		if (!ValErr.IsOk())
		{
			if (OnComplete) OnComplete(ValErr);
			return;
		}
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Database;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.WriteOrderKey = TEXT("admin_rtdb:") + Path;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Patch;
	Req.Http.Url = EFBRestEndpoints::DatabaseUrl(DatabaseUrl, Path);
	Req.Http.Body = EFBCodecs::ValueToDatabaseJsonString(FEFBValue::MakeMap(Updates));
	AttachOverride(Req);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (OnComplete) OnComplete(Resp.Error);
	});
}

void FEFBAdminDatabase::PushValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&, const FString& GeneratedKey)> OnComplete)
{
	if (DatabaseUrl.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured."), true), FString());
		return;
	}
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	if (!PathErr.IsOk())
	{
		if (OnComplete) OnComplete(PathErr, FString());
		return;
	}

	const FDateTime Now = Clock->NowUtc();
	const int64 NowMs = Now.ToUnixTimestamp() * 1000LL + Now.GetMillisecond();
	const FString Key = EFBRestEndpoints::GenerateDatabasePushId(NowMs);
	const FString ChildPath = Path.IsEmpty() ? Key : (Path + TEXT("/") + Key);

	SetValue(ChildPath, Value, [Key, OnComplete = MoveTemp(OnComplete)](const FEFBError& Err) mutable
	{
		if (OnComplete) OnComplete(Err, Err.IsOk() ? Key : FString());
	});
}

void FEFBAdminDatabase::DeleteValue(const FString& Path, TFunction<void(const FEFBError&)> OnComplete, const FString& IfMatchETag)
{
	if (DatabaseUrl.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured."), true));
		return;
	}
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, false);
	if (!PathErr.IsOk())
	{
		if (OnComplete) OnComplete(PathErr);
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Database;
	Req.bIsAdmin = true;
	Req.bIsWrite = true;
	Req.WriteOrderKey = TEXT("admin_rtdb:") + Path;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Delete;
	Req.Http.Url = EFBRestEndpoints::DatabaseUrl(DatabaseUrl, Path);
	if (!IfMatchETag.IsEmpty())
	{
		Req.Http.Headers.Add(TEXT("if-match"), IfMatchETag);
	}
	AttachOverride(Req);

	RestClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (OnComplete) OnComplete(Resp.Error);
	});
}
