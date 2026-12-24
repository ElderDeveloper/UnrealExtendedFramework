// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBBackendInterfaces.h"
#include "EFBRestClient.h"

/**
 * REST Firebase App Check token exchange back end (§7.3, §8.8).
 */
class FEFBRestAppCheckBackend final : public IEFBAppCheckBackend, public TSharedFromThis<FEFBRestAppCheckBackend>
{
public:
	FEFBRestAppCheckBackend(FString InProjectId, FString InAppId, FString InApiKey, TSharedRef<FEFBRestClient> InRestClient);

	virtual void ExchangeDebugToken(const FString& DebugToken, bool bLimitedUse, TFunction<void(const FEFBError&, const FString& Token, int64 TtlSeconds)> OnDone) override;
	virtual void ExchangeCustomToken(const FString& CustomToken, bool bLimitedUse, TFunction<void(const FEFBError&, const FString& Token, int64 TtlSeconds)> OnDone) override;

private:
	void SendExchange(const FString& Url, const FString& FieldName, const FString& TokenValue, bool bLimitedUse, const FString& TraceTemplate,
		TFunction<void(const FEFBError&, const FString& Token, int64 TtlSeconds)> OnDone);
	static int64 ParseTtlSeconds(const FString& TtlText);

	FString ProjectId;
	FString AppId;
	FString ApiKey;
	TSharedRef<FEFBRestClient> RestClient;
};
