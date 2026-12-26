// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectTimer.h"
#include "ESGContext.h"

namespace ESGEffectTime
{
	static constexpr int64 Maximum = 9007199254740991LL;
	static bool Valid(const FESGEffectTimerAnchor& A)
	{
		return A.Grant.IsValid() && A.Generation > 0 && A.Generation <= Maximum && A.Revision > 0 &&
			A.Revision <= Maximum && A.HostMs >= 0 && A.HostMs <= Maximum && A.NextMs >= -1 &&
			A.NextMs <= Maximum && A.RemainingMs >= 0 && A.RemainingMs <= Maximum - A.HostMs;
	}
}

bool FESGEffectTimerAnchor::Project(bool bAuthorized, FGuid ViewGrant, const FString& Owner, int64 OwnerGeneration,
	const FString& Handle, int64 SampleMs, const FJsonObject& Answer, FESGEffectTimerAnchor& Out)
{
	using namespace ESG;
	Out = {};
	if (!bAuthorized || !Id(Owner) || !Id(Handle) || Int(Answer,TEXT("count"))!=1 ||
		!Str(Answer,TEXT("owner")).Equals(Owner, ESearchCase::CaseSensitive) ||
		!Str(Answer,TEXT("handle")).Equals(Handle, ESearchCase::CaseSensitive) ||
		Int(Answer,TEXT("generation"))!=OwnerGeneration || !Answer.HasTypedField<EJson::Boolean>(TEXT("paused"))) return false;
	FESGEffectTimerAnchor Copy;
	Copy.Grant=ViewGrant;
	Copy.Generation=OwnerGeneration;
	Copy.Revision=Int(Answer,TEXT("revision"));
	Copy.HostMs=SampleMs;
	Copy.RemainingMs=Int(Answer,TEXT("remaining"),-1);
	Copy.NextMs=Int(Answer,TEXT("next"),-2);
	Copy.bPaused=Bool(Answer,TEXT("paused"));
	if (!ESGEffectTime::Valid(Copy)) return false;
	Out=Copy;
	return true;
}

bool FESGEffectTimer::Bind(FGuid NewGrant, int64 Generation)
{
	if (NewGrant==Active && Generation==Lifetime && Active.IsValid()) return true;
	if (Active.IsValid()) Revoke(Active);
	if (!NewGrant.IsValid() || NewGrant==Retired || Generation<1 || Generation>ESGEffectTime::Maximum) return false;
	Active=NewGrant;
	Lifetime=Generation;
	return true;
}

void FESGEffectTimer::Revoke(FGuid RetiredGrant)
{
	if (!Active.IsValid() || Active!=RetiredGrant) return;
	*this = {};
	Retired=RetiredGrant;
}

bool FESGEffectTimer::Observe(FGuid Grant, int64 SentMs, int64 ReceivedMs, int64 HostMs)
{
	if (!Active.IsValid() || Active!=Grant || SentMs<0 || SentMs<=LastSent || ReceivedMs<SentMs ||
		ReceivedMs<LastLocal || ReceivedMs>ESGEffectTime::Maximum || HostMs<0 || HostMs<LastHost ||
		HostMs>ESGEffectTime::Maximum) return false;
	LastLocal=ReceivedMs;
	LastSent=SentMs;
	LastHost=HostMs;
	// Shorter exchanges are less likely to include a retransmission or long
	// scheduling stall. A new binding starts a fresh clock estimate.
	const int64 RoundTrip=ReceivedMs-SentMs;
	if (RoundTrip<BestRoundTrip)
	{
		BestRoundTrip=RoundTrip;
		Offset=HostMs-(SentMs+RoundTrip/2);
	}
	return true;
}

bool FESGEffectTimer::Accept(const FESGEffectTimerAnchor& Anchor)
{
	if (!ESGEffectTime::Valid(Anchor) || Anchor.Grant!=Active || Anchor.Generation!=Lifetime ||
		Anchor.Revision<=Current.Revision || Anchor.HostMs<LastHost) return false;
	Current=Anchor;
	LastHost=Anchor.HostMs;
	Presented=MAX_int64;
	return true;
}

bool FESGEffectTimer::Remaining(int64 LocalMs, int64& RemainingMs)
{
	RemainingMs=0;
	if (!Current.Grant.IsValid() || LocalMs<0 || LocalMs<LastLocal || LocalMs>ESGEffectTime::Maximum ||
		(!Current.bPaused && BestRoundTrip==MAX_int64)) return false;
	LastLocal=LocalMs;
	const int64 Elapsed=Current.bPaused ? 0 : FMath::Max<int64>(0,LocalMs+Offset-Current.HostMs);
	Presented=FMath::Min(Presented,FMath::Max<int64>(0,Current.RemainingMs-Elapsed));
	RemainingMs=Presented;
	return true;
}
