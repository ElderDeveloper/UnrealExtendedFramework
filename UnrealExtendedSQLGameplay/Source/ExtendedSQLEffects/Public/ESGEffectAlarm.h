// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGPlan.h"

class FESGAlarm;

/** The alarm of a scope, seen from Effects. FESGAlarm drives every feature of the scope, so use either one of them, not
 * both. Keep this object alive from world-ready to close. */
class EXTENDEDSQLEFFECTS_API FESGEffectAlarm : public TSharedFromThis<FESGEffectAlarm>
{
public:
	/** Notify receives the settled pages and the failures of Effects. */
	static TSharedPtr<FESGEffectAlarm> Start(TSharedRef<FESQLSession> Session, const FString& Scope,
		const FString& Issuer, TFunction<void(const FESGResult&)> Notify = {});
	/** Try the original request first (including receipt replay), drain only
	 * on a nonterminal alarm_first, then retry that exact request. A preview
	 * never writes. Other failures are returned to the normal caller policy. */
	static void SubmitAfterDue(TSharedRef<FESQLSession> Session, FESGRequest Request,
		TFunction<void(FESGResult)> Reply);
	~FESGEffectAlarm();
	void Stop();
	/** The next deadline of the scope in world milliseconds, or -1. */
	int64 NextDue() const;
	bool IsStopped() const;
private:
	TSharedPtr<FESGAlarm> Shared;
};
