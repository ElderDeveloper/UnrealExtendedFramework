// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Rest/EFBRestRemoteConfigBackend.h"

#include "Dom/JsonObject.h"
#include "EFBAuthorizers.h"
#include "EFBCodecs.h"
#include "EFBRestEndpoints.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FEFBRestRemoteConfigBackend::FEFBRestRemoteConfigBackend(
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

FEFBBackendCapabilities FEFBRestRemoteConfigBackend::GetCapabilities() const
{
	FEFBBackendCapabilities Caps;
	Caps.bSupportsRealtimeConfig = false; // Undocumented web stream not in v1 (D26)
	return Caps;
}

void FEFBRestRemoteConfigBackend::Fetch(
	const FString& InstallationId,
	const FString& InstallationToken,
	const FString& PreviousETag,
	const FString& LanguageCode,
	const TMap<FString, FString>& CustomSignals,
	float FetchTimeoutSeconds,
	TFunction<void(const FEFBError&, const FEFBRemoteConfigFetchOutcome&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("appInstanceId"), InstallationId);
	Body->SetStringField(TEXT("appInstanceIdToken"), InstallationToken);
	Body->SetStringField(TEXT("appId"), AppId);
	Body->SetStringField(TEXT("sdkVersion"), TEXT("uef:1.0.0"));
	if (!LanguageCode.IsEmpty())
	{
		Body->SetStringField(TEXT("languageCode"), LanguageCode);
	}
	if (CustomSignals.Num() > 0)
	{
		const TSharedRef<FJsonObject> SignalsObj = MakeShared<FJsonObject>();
		for (const auto& Pair : CustomSignals)
		{
			SignalsObj->SetStringField(Pair.Key, Pair.Value);
		}
		Body->SetObjectField(TEXT("customSignals"), SignalsObj);
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::RemoteConfig;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::RemoteConfigClientFetchUrl(ProjectId);
	Req.Http.ContentType = TEXT("application/json");
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);
	Req.Http.TimeoutSeconds = FetchTimeoutSeconds > 0.f ? FetchTimeoutSeconds : 60.f;
	Req.Http.Headers.Add(TEXT("X-Goog-Firebase-Installations-Auth"), InstallationToken);
	if (!PreviousETag.IsEmpty())
	{
		Req.Http.Headers.Add(TEXT("If-None-Match"), PreviousETag);
	}
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.bAccept304NotModified = true;
	Req.bSkipAppCheck = true; // Remote Config fetch takes no App Check header (§7.1)
	Req.AuthorizerOverride = MakeShared<FEFBApiKeyAuthorizer>(ApiKey, false);
	Req.TracePathTemplate = TEXT("remoteConfig/fetch");

	RestClient->Send(Req, [PreviousETag, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBRemoteConfigFetchOutcome());
			return;
		}

		FEFBRemoteConfigFetchOutcome Outcome;
		Outcome.ETag = Resp.GetHeader(TEXT("ETag"));
		if (Outcome.ETag.IsEmpty())
		{
			Outcome.ETag = PreviousETag;
		}

		if (Resp.StatusCode == 304)
		{
			Outcome.State = TEXT("NO_CHANGE");
			if (OnDone) OnDone(FEFBError::Ok(EEFBService::RemoteConfig), Outcome);
			return;
		}

		if (Resp.Body.TrimStartAndEnd().IsEmpty())
		{
			Outcome.State = TEXT("NO_CHANGE");
			if (OnDone) OnDone(FEFBError::Ok(EEFBService::RemoteConfig), Outcome);
			return;
		}

		TSharedPtr<FJsonObject> Json;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
		{
			if (OnDone)
			{
				OnDone(FEFBError::Make(EEFBService::RemoteConfig, EFBResultCodes::Internal,
					TEXT("Invalid JSON from Remote Config fetch.")), FEFBRemoteConfigFetchOutcome());
			}
			return;
		}

		Json->TryGetStringField(TEXT("state"), Outcome.State);
		if (Outcome.State.IsEmpty())
		{
			Outcome.State = TEXT("UPDATE");
		}
		Json->TryGetStringField(TEXT("templateVersion"), Outcome.TemplateVersion);

		const TSharedPtr<FJsonObject>* EntriesObj = nullptr;
		if (Json->TryGetObjectField(TEXT("entries"), EntriesObj) && EntriesObj && EntriesObj->IsValid())
		{
			for (const auto& Pair : (*EntriesObj)->Values)
			{
				FString ValStr;
				if (Pair.Value.IsValid() && Pair.Value->TryGetString(ValStr))
				{
					Outcome.Entries.Add(FString(Pair.Key), ValStr);
				}
			}
		}

		if (OnDone) OnDone(FEFBError::Ok(EEFBService::RemoteConfig), Outcome);
	});
}
