// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

// Wire policy is independent of UE reflection so the same limits run in the offline checks.
namespace EFNoticePolicy
{
	inline constexpr int Version = 1;
	inline constexpr int MaxChannels = 32;
	inline constexpr int PerSecond = 16;

	inline bool Accept(bool bEnabled, bool bKnown, unsigned int Schema, long long Sequence, long long Previous)
	{
		return bEnabled && bKnown && Schema == Version && Sequence > 0 && Sequence > Previous;
	}

	inline bool Reserve(double Now, double& Start, int& Count)
	{
		if (Now < Start || Now - Start >= 1.0)
		{
			Start = Now;
			Count = 0;
		}
		if (Count >= PerSecond) return false;
		++Count;
		return true;
	}
}
