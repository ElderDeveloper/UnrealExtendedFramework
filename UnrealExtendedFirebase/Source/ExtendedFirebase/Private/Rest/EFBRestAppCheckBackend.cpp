// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Rest/EFBRestAppCheckBackend.h"

#include "Dom/JsonObject.h"
#include "EFBAuthorizers.h"
#include "EFBCodecs.h"
#include "EFBRestEndpoints.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FEFBRestAppCheckBackend::FEFBRestAppCheckBackend(
	FString InProjectId,
	FString InAppId,
	FString InApiKey,
	TSharedRef<FEFBRestClient> InRestClient)
	: ProjectId(MoveTemp(InProjectId))
	, AppId(MoveTemp(InAppId))
	, ApiKey(MoveTemp(InApiKey))
	, RestClient(MoveTemp(InRestClient))
{
}

int64 FEFBRestAppCheckBackend::ParseTtlSeconds(const FString& TtlText)
{
	FString Trimmed = TtlText.TrimStartAndEnd();
	if (Trimmed.EndsWith(TEXT("s")))
	{
		Trimmed.LeftChopInline(1);
	}
	if (Trimmed.IsEmpty())
	{
		return 3600;
	}
	double Parsed = 0.0;
	if (!LexTryParseString(Parsed, *Trimmed) || !FMath::IsFinite(Parsed))
	{
		return 3600;
	}
	return Parsed >= 60.0 ? static_cast<int64>(Parsed) : 3600;
}

void FEFBRestAppCheckBackend::ExchangeDebugToken(
	const FString& DebugToken,
	bool bLimitedUse,
	TFunction<void(const FEFBError&, const FString& Token, int64 TtlSeconds)> OnDone)
{
	SendExchange(
		EFBRestEndpoints::AppCheckExchangeDebugTokenUrl(ProjectId, AppId),
		TEXT("debugToken"),
		DebugToken,
		bLimitedUse,
		TEXT("appcheck/exchangeDebugToken"),
		MoveTemp(OnDone));
}

void FEFBRestAppCheckBackend::ExchangeCustomToken(
	const FString& CustomToken,
	bool bLimitedUse,
	TFunction<void(const FEFBError&, const FString& Token, int64 TtlSeconds)> OnDone)
{
	SendExchange(
		EFBRestEndpoints::AppCheckExchangeCustomTokenUrl(ProjectId, AppId),
		TEXT("customToken"),
		CustomToken,
		bLimitedUse,
		TEXT("appcheck/exchangeCustomToken"),
		MoveTemp(OnDone));
}

void FEFBRestAppCheckBackend::SendExchange(
	const FString& Url,
	const FString& FieldName,
	const FString& TokenValue,
	bool bLimitedUse,
	const FString& TraceTemplate,
	TFunction<void(const FEFBError&, const FString& Token, int64 TtlSeconds)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(FieldName, TokenValue);
	Body->SetBoolField(TEXT("limitedUse"), bLimitedUse);

	FEFBRestRequest Req;
	Req.Service = EEFBService::AppCheck;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = Url;
	Req.Http.ContentType = TEXT("application/json");
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.bSkipAppCheck = true;
	Req.AuthorizerOverride = MakeShared<FEFBApiKeyAuthorizer>(ApiKey, false);
	Req.TracePathTemplate = TraceTemplate;

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FString(), 0);
			return;
		}

		TSharedPtr<FJsonObject> Json;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::Internal, TEXT("Invalid JSON from App Check exchange.")), FString(), 0);
			return;
		}

		FString Token;
		FString Ttl;
		Json->TryGetStringField(TEXT("token"), Token);
		Json->TryGetStringField(TEXT("ttl"), Ttl);
		if (Token.IsEmpty())
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::Internal, TEXT("App Check response missing token.")), FString(), 0);
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::AppCheck), Token, ParseTtlSeconds(Ttl));
	});
}
