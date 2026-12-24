// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBBackendInterfaces.h"
#include "EFBRestClient.h"

/**
 * REST Firebase Installations (FIS_v2) back end (§7.3, §8.12).
 */
class FEFBRestInstallationsBackend final : public IEFBInstallationsBackend, public TSharedFromThis<FEFBRestInstallationsBackend>
{
public:
	FEFBRestInstallationsBackend(FString InProjectId, FString InAppId, FString InApiKey, TSharedRef<FEFBRestClient> InRestClient);

	virtual void RegisterInstallation(const FString& ProposedFid, TFunction<void(const FEFBError&, const FEFBInstallationRecord&)> OnDone) override;
	virtual void GenerateAuthToken(const FString& Fid, const FString& RefreshToken, TFunction<void(const FEFBError&, const FString& Token, int64 ExpiresInSeconds)> OnDone) override;
	virtual void DeleteInstallation(const FString& Fid, const FString& RefreshToken, TFunction<void(const FEFBError&)> OnDone) override;

private:
	static int64 ParseDurationSeconds(const FString& DurationText, int64 FallbackSeconds);

	FString ProjectId;
	FString AppId;
	FString ApiKey;
	TSharedRef<FEFBRestClient> RestClient;
};
