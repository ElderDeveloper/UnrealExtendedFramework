// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGPlan.h"

/** One host wake per scope. Keep this object alive from world-ready to close.
 * The SQL session owns world time. No frame tick is registered separately. */
class EXTENDEDSQLEFFECTS_API FESGEffectAlarm : public TSharedFromThis<FESGEffectAlarm>
{
public:
	static TSharedPtr<FESGEffectAlarm> Start(TSharedRef<FESQLSession> Session, const FString& Scope,
		const FString& Issuer, TFunction<void(const FESGResult&)> Notify = {});
	/** Try the original request first (including receipt replay), drain only
	 * on a nonterminal alarm_first, then retry that exact request. A preview
	 * never writes. Other failures are returned to the normal caller policy. */
	static void SubmitAfterDue(TSharedRef<FESQLSession> Session, FESGRequest Request,
		TFunction<void(FESGResult)> Reply);
	~FESGEffectAlarm();
	void Stop();
	int64 NextDue() const { return Deadline; }
	bool IsStopped() const { return !Watch; }
private:
	void Update();
	void Receive(FESGResult Result);
	TWeakPtr<FESQLSession> Database;
	FESGRequest Request;
	TFunction<void(const FESGResult&)> Callback;
	FDelegateHandle Pulse;
	int64 Watch = 0, Deadline = -1;
	int32 Attempts = 0, PageSize = 8;
	double RetryAt = 0.;
	bool bDirty = true, bBusy = false, bClockReady = false, bRestoring = true;
};
