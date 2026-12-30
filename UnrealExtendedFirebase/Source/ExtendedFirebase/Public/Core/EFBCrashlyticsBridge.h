// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Synchronous game-thread operations on the default app's mobile Crashlytics singleton. */
class IEFBCrashlyticsBridge
{
public:
	virtual ~IEFBCrashlyticsBridge() = default;
	virtual bool IsAvailable() const = 0;
	virtual bool IsCollectionEnabled() const = 0;
	virtual void SetCollectionEnabled(bool bEnabled) = 0;
	virtual void Log(const FString& Message) = 0;
	virtual void SetCustomKey(const FString& Key, const FString& Value) = 0;
	virtual void SetUserId(const FString& UserId) = 0;
	virtual void RecordException(const FString& Name, const FString& Reason, const TArray<FString>& Frames) = 0;
	virtual bool DidCrashOnPreviousExecution() const = 0;
	virtual void SendUnsentReports() = 0;
	virtual void DeleteUnsentReports() = 0;
};
