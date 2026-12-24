// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Rest/EFBRestFunctionsBackend.h"

#include "EFBCodecs.h"
#include "EFBRestEndpoints.h"

FEFBRestFunctionsBackend::FEFBRestFunctionsBackend(
	FString InProjectId,
	FString InDefaultRegion,
	float InDefaultTimeoutSeconds,
	TSharedRef<FEFBRestClient> InRestClient)
	: ProjectId(MoveTemp(InProjectId))
	, DefaultRegion(InDefaultRegion.IsEmpty() ? TEXT("us-central1") : MoveTemp(InDefaultRegion))
	, DefaultTimeoutSeconds(InDefaultTimeoutSeconds > 0.f ? InDefaultTimeoutSeconds : 70.f)
	, RestClient(MoveTemp(InRestClient))
{
}

void FEFBRestFunctionsBackend::CallFunction(
	const FString& FunctionName,
	const FEFBValue& Payload,
	const FEFBCallOptions& Options,
	TFunction<void(const FEFBError&, const FEFBCallResult&)> OnDone)
{
	const FString Region = Options.Region.IsEmpty() ? DefaultRegion : Options.Region;
	const FString Url = EFBRestEndpoints::CallableFunctionUrl(ProjectId, Region, FunctionName);
	const FString TraceTemplate = FString::Printf(TEXT("functions/%s/%s"), *Region, *FunctionName);
	SendCallable(Url, TraceTemplate, Payload, Options, MoveTemp(OnDone));
}

void FEFBRestFunctionsBackend::CallFunctionByUrl(
	const FString& Url,
	const FEFBValue& Payload,
	const FEFBCallOptions& Options,
	TFunction<void(const FEFBError&, const FEFBCallResult&)> OnDone)
{
	SendCallable(Url, TEXT("functions/url"), Payload, Options, MoveTemp(OnDone));
}

void FEFBRestFunctionsBackend::SendCallable(
	const FString& Url,
	const FString& TraceTemplate,
	const FEFBValue& Payload,
	const FEFBCallOptions& Options,
	TFunction<void(const FEFBError&, const FEFBCallResult&)> OnDone)
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::Functions;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = Url;
	Req.Http.ContentType = TEXT("application/json");
	Req.Http.Body = EFBCodecs::BuildCallableRequestBody(Payload);
	Req.Http.TimeoutSeconds = Options.TimeoutSeconds > 0.f ? Options.TimeoutSeconds : DefaultTimeoutSeconds;
	Req.RetryKind = Options.bIdempotent ? EEFBRetryKind::IdempotentWrite : EEFBRetryKind::NonIdempotentWrite;
	Req.bIsWrite = true;
	Req.bIsCallable = true;
	Req.bLimitedUseAppCheck = Options.bLimitedUseAppCheckToken;
	Req.bExpectJson = true;
	Req.TracePathTemplate = TraceTemplate;

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBCallResult());
			return;
		}

		FEFBCallResult Result;
		if (!EFBCodecs::ParseCallableResultBody(Resp.Body, Result.Data))
		{
			if (OnDone)
			{
				OnDone(FEFBError::Make(EEFBService::Functions, EFBResultCodes::Internal,
					TEXT("Callable function response did not contain a valid result/data envelope.")), FEFBCallResult());
			}
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Functions), Result);
	});
}
