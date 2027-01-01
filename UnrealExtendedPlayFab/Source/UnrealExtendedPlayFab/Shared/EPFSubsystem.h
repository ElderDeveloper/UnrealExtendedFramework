// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Engine/TimerHandle.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Http/EFHttpTypes.h"
#include "Shared/EPFTypes.h"
#include "EPFSubsystem.generated.h"

class UEPFSettings;
class UEPFPlatformProvider;

UENUM(BlueprintType)
enum class EEPFAuthMode : uint8
{
	None,
	SessionTicket,
	EntityToken,
	SecretKey
};

/**
 * Base class for all Extended PlayFab subsystems.
 * Provides common HTTP request dispatch, token management, retry logic, and rate limiting.
 */
UCLASS(Abstract)
class UNREALEXTENDEDPLAYFAB_API UEPFSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "PlayFab")
	bool IsAuthenticated() const;

	UFUNCTION(BlueprintPure, Category = "PlayFab")
	FString GetPlayFabId() const;

	FString GetSessionTicket() const;
	FString GetEntityToken() const;
	FString GetEntityId() const;
	FString GetEntityType() const;
	uint64 GetSessionGeneration() const { return PlayFabSession->Generation; }

	UFUNCTION(BlueprintPure, Category = "PlayFab")
	FEPFError GetLastError() const;

	UPROPERTY(BlueprintAssignable, Category = "PlayFab")
	FOnEPFOperationComplete OnRequestComplete;

	UPROPERTY(BlueprintAssignable, Category = "PlayFab")
	FOnEPFErrorReceived OnRequestError;

protected:

	DECLARE_DELEGATE_TwoParams(FOnPlayFabResponse, bool /*bSuccess*/, TSharedPtr<FJsonObject> /*JsonResponse*/);
	DECLARE_DELEGATE_TwoParams(FOnPlayFabResponseDetailed, const FEPFResult& /*Result*/, TSharedPtr<FJsonObject> /*JsonResponse*/);

	void SendPlayFabRequest(
		const FString& ApiPath,
		const TSharedRef<FJsonObject>& RequestBody,
		EEPFAuthMode AuthMode,
		const FOnPlayFabResponse& OnComplete
	);

	void SendPlayFabRequestDetailed(
		const FString& ApiPath,
		const TSharedRef<FJsonObject>& RequestBody,
		EEPFAuthMode AuthMode,
		const FOnPlayFabResponseDetailed& OnComplete,
		uint64 LoginAttempt = 0
	);

	const UEPFSettings* GetSettings() const;
	void LogNotConfigured(const FString& FunctionName) const;
	bool IsConfigured() const;
	void SetSharedAuthContext(const FEPFAuthContext& InAuthContext);
	void ClearSharedAuthContext();

	/** Clear only account-owned state. Called synchronously when the session generation changes. */
	virtual void ResetAccountCache() {}

	// A cancelled request can belong to A while the current cache already belongs to B.
	template <typename T>
	static const TArray<T>& AccountPayload(const FEPFResult& Result, const TArray<T>& Cache)
	{
		static const TArray<T> Empty;
		return Result.ErrorCode == TEXT("Cancelled") ? Empty : Cache;
	}

	// Only the subsystems of one game instance share this state. Changing identity
	// invalidates requests, while refreshing the same account's token allows replay.
	struct FPlayFabSession
	{
		FEPFAuthContext Context;
		FSimpleMulticastDelegate AccountChanged;
		uint64 Generation = 1;
		uint64 LoginAttempt = 0;
	};
	TSharedRef<FPlayFabSession> PlayFabSession = MakeShared<FPlayFabSession>();

	friend struct FEPFSharedAuthTestScope;

private:

#if WITH_DEV_AUTOMATION_TESTS
	friend class FEPFSessionOwnershipTest;
	friend class FEPFMessageRoutingTest;
	friend class FEPFAccountCacheTest;
#endif

	// UObject validity alone does not cover the interval between Deinitialize and GC.
	bool bDeinitialized = false;

	static constexpr int32 MaxRetries = 3;
	static constexpr float BaseRetryDelaySec = 1.0f;

	static constexpr int32 MaxRequestsPerSecond = 10;

	struct FPendingRequest
	{
		FString ApiPath;
		FString RequestBodyString;
		EEPFAuthMode AuthMode = EEPFAuthMode::None;
		FOnPlayFabResponseDetailed OnComplete;
		uint64 Generation = 0;
		uint64 LoginAttempt = 0;
		bool bCanRetryTransport = false;
		TWeakObjectPtr<UEPFPlatformProvider> Platform;
		int64 PlatformCall = 0;
	};

	TArray<FPendingRequest> PendingRequestQueue;
	int32 RequestsThisSecond = 0;
	FTSTicker::FDelegateHandle RateLimitResetHandle;

	void ProcessRequestQueue();
	void ResetRateLimitCounter();
	bool CancelIfStale(const FPendingRequest& Request);
	void ExecuteRequest(const FPendingRequest& Request, int32 RetryAttempt = 0);
	void HandleHttpResponse(const FEFHttpResponse& Response, const FPendingRequest& Request, int32 RetryAttempt);
	void ScheduleRetry(const FPendingRequest& Request, int32 RetryAttempt, float Delay);

	/**
	 * True when PlayFab rejected the call because the session is no longer good.
	 *
	 * Reads the *PlayFab* code, not the transport one: requests set X-ReportErrorAsSuccess, so
	 * a rejected call still arrives as HTTP 200 with the real status in the body's "code".
	 */
	static bool IsSessionRejection(int32 PlayFabCode, const FString& ErrorCode);

	/**
	 * On a rejected session, re-authenticate once and replay this request. Returns true when it
	 * has taken ownership of the completion — the caller must not also deliver the failure.
	 */
	bool TryReauthenticateAndReplay(
		const FPendingRequest& Request,
		int32 RetryAttempt,
		int32 PlayFabCode,
		const FString& ErrorCode,
		const FEPFError& Error,
		TSharedPtr<FJsonObject> JsonResponse
	);

	/** The one place a failed request is handed back, so the replay path cannot drift from it. */
	void DeliverFailure(const FEPFError& Error, TSharedPtr<FJsonObject> JsonResponse, const FOnPlayFabResponseDetailed& OnComplete);

	FEPFError LastError;
};
