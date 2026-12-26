// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class FJsonObject;

/** Only this projection crosses a timer channel. Issue a fresh grant for
 * each viewer, world, subject lifetime, effect member and access change. */
struct EXTENDEDSQLEFFECTS_API FESGEffectTimerAnchor
{
	FGuid Grant;
	int64 Generation = 0;
	int64 Revision = 0;
	int64 HostMs = 0;
	int64 RemainingMs = 0;
	int64 NextMs = -1;
	bool bPaused = false;

	/** Host only. Project the exact single-handle effect_left answer. The caller
	 * must intersect the current audience and field policy before publication. */
	static bool Project(bool bAuthorized, FGuid ViewGrant, const FString& Owner, int64 OwnerGeneration, const FString& Handle,
		int64 SampleMs, const FJsonObject& Answer, FESGEffectTimerAnchor& Out);
};

/** Presentation for one trusted binding. World milliseconds run at real-time
 * rate between anchors. Zero remaining does not remove the authoritative row. */
class EXTENDEDSQLEFFECTS_API FESGEffectTimer
{
public:
	/** Call only on trusted identity changes. An anchor cannot install its own grant. */
	bool Bind(FGuid NewGrant, int64 Generation);
	void Revoke(FGuid RetiredGrant);
	/** Pair a host response with its own local monotonic request and receive times. */
	bool Observe(FGuid Grant, int64 SentMs, int64 ReceivedMs, int64 HostMs);
	bool Accept(const FESGEffectTimerAnchor& Anchor);
	bool Remaining(int64 LocalMs, int64& RemainingMs);
private:
	FGuid Active, Retired;
	FESGEffectTimerAnchor Current;
	int64 Lifetime = 0, LastLocal = -1, LastHost = -1, LastSent = -1;
	int64 BestRoundTrip = MAX_int64, Offset = 0, Presented = MAX_int64;
};
