// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Analytics/EFAnalyticsTypes.h"
#include "EFBErrors.h"

class FEFBServiceCore;

/** Effective permissions after the Foundation, project and per-app gates have been applied. */
struct FEFBMobileConsent
{
	bool bAnalytics = false;
	bool bAdStorage = false;
	bool bAdUserData = false;
	bool bAdPersonalization = false;

	bool operator==(const FEFBMobileConsent&) const = default;
};

/** Game thread only. SDK types, global initialization and termination stay in the native implementation. */
class IEFBMobileAnalytics
{
public:
	using FOnId = TFunction<void(const FEFBError&, const FString&)>;
	virtual ~IEFBMobileAnalytics() = default;
	virtual void Apply(const FEFBMobileConsent& Consent) = 0;
	virtual void SetUserId(const FString& Id) = 0;
	virtual void SetProperty(const FString& Key, const FString& Value) = 0;
	virtual void Log(const FString& Name, const TMap<FString, FString>& Params) = 0;
	virtual void Reset() = 0;
	virtual void GetId(const TSharedRef<FEFBServiceCore>& Core, FOnId Callback) = 0;
};

/** A disabled destination consumes and drops deliveries. Returning unready would let Foundation queue them. */
class FEFBMobileAnalyticsSink final : public IEFAnalyticsSink, public TSharedFromThis<FEFBMobileAnalyticsSink>
{
public:
	using FReadConsent = TFunction<FEFBMobileConsent()>;
	static TSharedPtr<FEFBMobileAnalyticsSink> Create(FReadConsent InReadConsent);
	FEFBMobileAnalyticsSink(TUniquePtr<IEFBMobileAnalytics> InApi, FReadConsent InReadConsent);
	FName GetSinkName() const override { return TEXT("Firebase"); }
	void SendEvents(const TArray<FEFAnalyticsEvent>& Events) override;
	void DiscardPending() override;
	FString DescribeStatus() const override;

	bool Sync();
	void Shutdown();
	void Reset();
	void ClearUser();
	void SetUserId(const FString& Id);
	bool SetProperty(const FString& Key, const FString& Value);
	void LogEvent(const FString& Name, const TMap<FString, FString>& Params, bool bFromFoundation = false);
	void GetId(const TSharedRef<FEFBServiceCore>& Core, IEFBMobileAnalytics::FOnId Callback);

private:
	TUniquePtr<IEFBMobileAnalytics> Api;
	FReadConsent ReadConsent;
	TOptional<FEFBMobileConsent> Applied;
	FString ExplicitUserId;
	TSet<FString> PropertyNames;
	uint64 Generation = 0;
};
