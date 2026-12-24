// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/EFBBackendInterfaces.h"
#include "EFBRestClient.h"
#include <atomic>

/**
 * Realtime Database REST implementation of IEFBDatabaseBackend (§7.3, §8.4, §11.6, §11.7).
 *
 * Includes:
 *  - Client-generated push keys written via PUT (idempotent retry safe, §11.3)
 *  - Client-side query result ordering (§8.4)
 *  - 5-attempt ETag compare-and-set transactions (X-Firebase-ETag / if-match / 412 reuse, §8.4)
 *  - Server-Sent Events (SSE) listeners on Foundation 1.4 streaming with MaxRestListenersPerHost cap,
 *    keep-alive watchdog, auth_revoked refresh+reconnect, cancel -> PermissionDenied, and 1..60s backoff (§11.6)
 */
class FEFBRestDatabaseBackend final : public IEFBDatabaseBackend, public TSharedFromThis<FEFBRestDatabaseBackend>
{
public:
	FEFBRestDatabaseBackend(
		FString InDatabaseUrl,
		TSharedRef<FEFBRestClient> InRestClient,
		TSharedRef<IEFBClock> InClock,
		int32 InMaxRestListenersPerHost = 8,
		float InKeepAliveTimeoutSeconds = 90.f);
	~FEFBRestDatabaseBackend();

	virtual FEFBBackendCapabilities GetCapabilities() const override;
	virtual void GetValue(const FString& Path, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnDone, bool bShallow = false) override;
	virtual void Query(const FString& Path, const FEFBDatabaseQuery& QuerySpec, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnDone) override;
	virtual void SetValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&)> OnDone) override;
	virtual void UpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, TFunction<void(const FEFBError&)> OnDone) override;
	virtual void PushValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&, const FString& GeneratedKey)> OnDone) override;
	virtual void RemoveValue(const FString& Path, TFunction<void(const FEFBError&)> OnDone) override;
	virtual void SetPriority(const FString& Path, const FEFBValue& Priority, TFunction<void(const FEFBError&)> OnDone) override;
	virtual void RunTransaction(const FString& Path, TFunction<bool(const FEFBValue& Current, FEFBValue& OutNext)> Mutator, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnDone) override;
	virtual FEFBListenerHandle ListenToPath(const FString& Path, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnSnapshot) override;
	virtual void OnDisconnectSetValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&)> OnDone) override;
	virtual void OnDisconnectUpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, TFunction<void(const FEFBError&)> OnDone) override;
	virtual void OnDisconnectRemoveValue(const FString& Path, TFunction<void(const FEFBError&)> OnDone) override;
	virtual void OnDisconnectCancel(const FString& Path, TFunction<void(const FEFBError&)> OnDone) override;
	virtual int32 GetActiveListenerCount() const override { return ActiveStreams.Num(); }
	virtual void RemoveAllListeners(bool bNotifyCancelled) override;
	virtual void NotifyResumeFromBackground() override;

private:
	struct FSseListener : public TSharedFromThis<FSseListener>
	{
		int64 Id = 0;
		int64 ConnectionAttemptId = 0;
		FString Path;
		TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnSnapshot;
		TSharedRef<std::atomic<bool>> ActiveFlag = MakeShared<std::atomic<bool>>(true);
		FEFBRestRequestHandle ActiveRequestHandle;
		FTSTicker::FDelegateHandle ReconnectTickerHandle;
		FTSTicker::FDelegateHandle WatchdogTickerHandle;
		TArray<uint8> RawLineBuffer;
		FString CurrentEventName;
		FString CurrentDataLines;
		FEFBValue CachedRootValue;
		double LastActivityMonotonic = 0.0;
		int32 ConsecutiveFailures = 0;
		bool bRemoved = false;
		bool bEndedWithError = false;
	};

	void ConnectStream(const TSharedRef<FSseListener>& Stream, bool bForceAuthRefresh);
	void ScheduleStreamReconnect(const TSharedRef<FSseListener>& Stream, bool bForceAuthRefresh);
	void FeedSseChunk(const TSharedRef<FSseListener>& Stream, const uint8* Data, int32 NumBytes);
	void DispatchSseEvent(const TSharedRef<FSseListener>& Stream, const FString& EventName, const FString& DataJson);
	void TerminateStream(const TSharedRef<FSseListener>& Stream, bool bNotifyError, const FEFBError& Error);
	static FEFBValue ApplySubpathUpdate(const FEFBValue& Root, const FString& SubPath, const FEFBValue& NewValue, bool bMergePatch);

	FString DatabaseUrl;
	TSharedRef<FEFBRestClient> RestClient;
	TSharedRef<IEFBClock> Clock;
	int32 MaxRestListenersPerHost = 8;
	float KeepAliveTimeoutSeconds = 90.f;

	int64 NextStreamId = 0;
	TMap<int64, TSharedRef<FSseListener>> ActiveStreams;
};
