// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBBackendInterfaces.h"
#include "EFBRestClient.h"

/**
 * REST Cloud Functions callable back end implementing the Firebase callable protocol (§7.3, §8.6).
 */
class FEFBRestFunctionsBackend final : public IEFBFunctionsBackend, public TSharedFromThis<FEFBRestFunctionsBackend>
{
public:
	FEFBRestFunctionsBackend(FString InProjectId, FString InDefaultRegion, float InDefaultTimeoutSeconds, TSharedRef<FEFBRestClient> InRestClient);

	virtual void CallFunction(const FString& FunctionName, const FEFBValue& Payload, const FEFBCallOptions& Options, TFunction<void(const FEFBError&, const FEFBCallResult&)> OnDone) override;
	virtual void CallFunctionByUrl(const FString& Url, const FEFBValue& Payload, const FEFBCallOptions& Options, TFunction<void(const FEFBError&, const FEFBCallResult&)> OnDone) override;

private:
	void SendCallable(const FString& Url, const FString& TraceTemplate, const FEFBValue& Payload, const FEFBCallOptions& Options, TFunction<void(const FEFBError&, const FEFBCallResult&)> OnDone);

	FString ProjectId;
	FString DefaultRegion;
	float DefaultTimeoutSeconds = 70.f;
	TSharedRef<FEFBRestClient> RestClient;
};
