// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Rest/EFBRestInstallationsBackend.h"

#include "Dom/JsonObject.h"
#include "EFBAuthorizers.h"
#include "EFBCodecs.h"
#include "EFBRestEndpoints.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FEFBRestInstallationsBackend::FEFBRestInstallationsBackend(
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

int64 FEFBRestInstallationsBackend::ParseDurationSeconds(const FString& DurationText, int64 FallbackSeconds)
{
	FString Trimmed = DurationText.TrimStartAndEnd();
	if (Trimmed.EndsWith(TEXT("s")))
	{
		Trimmed.LeftChopInline(1);
	}
	if (Trimmed.IsEmpty())
	{
		return FallbackSeconds;
	}
	const double Parsed = FCString::Atod(*Trimmed);
	return Parsed > 0.0 ? static_cast<int64>(Parsed) : FallbackSeconds;
}

void FEFBRestInstallationsBackend::RegisterInstallation(
	const FString& ProposedFid,
	TFunction<void(const FEFBError&, const FEFBInstallationRecord&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("fid"), ProposedFid);
	Body->SetStringField(TEXT("appId"), AppId);
	Body->SetStringField(TEXT("authVersion"), TEXT("FIS_v2"));
	Body->SetStringField(TEXT("sdkVersion"), TEXT("uef:1.0.0"));

	FEFBRestRequest Req;
	Req.Service = EEFBService::Installations;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::InstallationsCreateUrl(ProjectId);
	Req.Http.ContentType = TEXT("application/json");
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.bIsWrite = true;
	Req.bSkipAppCheck = true;
	Req.AuthorizerOverride = MakeShared<FEFBApiKeyAuthorizer>(ApiKey, false);
	Req.TracePathTemplate = TEXT("installations/register");

	const TSharedRef<IEFBClock> Clock = RestClient->GetConfig().Clock.IsValid()
		? RestClient->GetConfig().Clock.ToSharedRef()
		: FEFBServerClock::GetDefaultClock();

	RestClient->Send(Req, [Clock, ProposedFid, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBInstallationRecord());
			return;
		}

		TSharedPtr<FJsonObject> Json;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Installations, EFBResultCodes::Internal, TEXT("Invalid JSON from Installations register.")), FEFBInstallationRecord());
			return;
		}

		FEFBInstallationRecord Rec;
		if (!Json->TryGetStringField(TEXT("fid"), Rec.Fid) || Rec.Fid.IsEmpty())
		{
			Rec.Fid = ProposedFid;
		}
		Json->TryGetStringField(TEXT("refreshToken"), Rec.RefreshToken);

		const TSharedPtr<FJsonObject>* AuthTokObj = nullptr;
		if (Json->TryGetObjectField(TEXT("authToken"), AuthTokObj) && AuthTokObj && AuthTokObj->IsValid())
		{
			(*AuthTokObj)->TryGetStringField(TEXT("token"), Rec.AuthToken);
			FString ExpiresStr;
			(*AuthTokObj)->TryGetStringField(TEXT("expiresIn"), ExpiresStr);
			const int64 ExpiresSec = ParseDurationSeconds(ExpiresStr, 604800);
			Rec.AuthTokenExpiresAtMonotonic = Clock->NowMonotonicSeconds() + static_cast<double>(ExpiresSec);
		}

		if (Rec.Fid.IsEmpty() || Rec.RefreshToken.IsEmpty())
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Installations, EFBResultCodes::Internal, TEXT("Installations response missing fid or refreshToken.")), FEFBInstallationRecord());
			return;
		}

		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Installations), Rec);
	});
}

void FEFBRestInstallationsBackend::GenerateAuthToken(
	const FString& Fid,
	const FString& RefreshToken,
	TFunction<void(const FEFBError&, const FString& Token, int64 ExpiresInSeconds)> OnDone)
{
	const TSharedRef<FJsonObject> InstallationObj = MakeShared<FJsonObject>();
	InstallationObj->SetStringField(TEXT("sdkVersion"), TEXT("uef:1.0.0"));
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetObjectField(TEXT("installation"), InstallationObj);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Installations;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::InstallationsGenerateTokenUrl(ProjectId, Fid);
	Req.Http.LogUrlOverride = TEXT("https://firebaseinstallations.googleapis.com/v1/projects/{project}/installations/{fid}/authTokens:generate");
	Req.Http.ContentType = TEXT("application/json");
	Req.Http.Body = EFBCodecs::SerializeJsonObject(Body);
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.bSkipAppCheck = true;
	Req.AuthorizerOverride = MakeShared<FEFBInstallationAuthorizer>(RefreshToken, ApiKey);
	Req.TracePathTemplate = TEXT("installations/generateToken");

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
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Installations, EFBResultCodes::Internal, TEXT("Invalid JSON from Installations authTokens:generate.")), FString(), 0);
			return;
		}

		FString Token;
		FString ExpiresStr;
		Json->TryGetStringField(TEXT("token"), Token);
		Json->TryGetStringField(TEXT("expiresIn"), ExpiresStr);
		if (Token.IsEmpty())
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Installations, EFBResultCodes::Internal, TEXT("Installations authTokens:generate missing token.")), FString(), 0);
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Installations), Token, ParseDurationSeconds(ExpiresStr, 604800));
	});
}

void FEFBRestInstallationsBackend::DeleteInstallation(
	const FString& Fid,
	const FString& RefreshToken,
	TFunction<void(const FEFBError&)> OnDone)
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::Installations;
	Req.Http.Verb = EEFHttpVerb::Delete;
	Req.Http.Url = EFBRestEndpoints::InstallationsDeleteUrl(ProjectId, Fid);
	Req.Http.LogUrlOverride = TEXT("https://firebaseinstallations.googleapis.com/v1/projects/{project}/installations/{fid}");
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.bIsWrite = true;
	Req.bExpectJson = false;
	Req.bSkipAppCheck = true;
	Req.AuthorizerOverride = MakeShared<FEFBInstallationAuthorizer>(RefreshToken, ApiKey);
	Req.TracePathTemplate = TEXT("installations/delete");

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (OnDone) OnDone(Resp.Error);
	});
}
