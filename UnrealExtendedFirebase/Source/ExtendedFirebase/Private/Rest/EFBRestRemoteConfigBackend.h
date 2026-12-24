// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBBackendInterfaces.h"
#include "EFBRestClient.h"

/**
 * REST Firebase Remote Config fetch back end (§7.3, §8.7).
 */
class FEFBRestRemoteConfigBackend final : public IEFBRemoteConfigBackend, public TSharedFromThis<FEFBRestRemoteConfigBackend>
{
public:
	FEFBRestRemoteConfigBackend(FString InProjectId, FString InAppId, FString InApiKey, TSharedRef<FEFBRestClient> InRestClient);

	virtual FEFBBackendCapabilities GetCapabilities() const override;
	virtual void Fetch(
		const FString& InstallationId,
		const FString& InstallationToken,
		const FString& PreviousETag,
		const FString& LanguageCode,
		const TMap<FString, FString>& CustomSignals,
		float FetchTimeoutSeconds,
		TFunction<void(const FEFBError&, const FEFBRemoteConfigFetchOutcome&)> OnDone) override;

private:
	FString ProjectId;
	FString AppId;
	FString ApiKey;
	TSharedRef<FEFBRestClient> RestClient;
};
