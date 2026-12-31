// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GenericPlatform/GenericApplication.h"

namespace EFMonitorModes
{
	inline FIntPoint Desktop(const FMonitorInfo& Monitor)
	{
		const auto& Rect = Monitor.DisplayRect;
		const int64 Width = static_cast<int64>(Rect.Right) - Rect.Left;
		const int64 Height = static_cast<int64>(Rect.Bottom) - Rect.Top;
		if (Width <= 0 || Height <= 0 || Width > MAX_int32 || Height > MAX_int32) return FIntPoint::ZeroValue;
		return FIntPoint(static_cast<int32>(Width), static_cast<int32>(Height));
	}

	inline FIntPoint PanelLimit(const FMonitorInfo& Monitor)
	{
		const FIntPoint Size = Desktop(Monitor);
		FIntPoint Limit(Monitor.NativeWidth, Monitor.NativeHeight);
		if (Size == FIntPoint::ZeroValue || Limit.X <= 0 || Limit.Y <= 0) return FIntPoint::ZeroValue;
		// EDID may describe the unrotated panel. The desktop and reported modes use the active orientation.
		if (Size.X != Size.Y && (Size.X < Size.Y) != (Limit.X < Limit.Y)) Swap(Limit.X, Limit.Y);
		return Limit;
	}

	inline void AddMode(TArray<FIntPoint>& Modes, FIntPoint Size, FIntPoint Limit)
	{
		if (Size.X <= 0 || Size.Y <= 0) return;
		if (Limit.X > 0 && Limit.Y > 0 && (Size.X > Limit.X || Size.Y > Limit.Y)) return;
		Modes.AddUnique(Size);
	}

	inline void Sort(TArray<FIntPoint>& Modes)
	{
		Modes.Sort([](const FIntPoint& A, const FIntPoint& B)
		{
			const int64 Left = static_cast<int64>(A.X) * A.Y;
			const int64 Right = static_cast<int64>(B.X) * B.Y;
			return Left == Right ? A.X < B.X : Left < Right;
		});
	}

	// RHIGetAvailableResolutions is not indexed by output. Never attribute the primary GPU's list to a second panel.
	inline TArray<FIntPoint> PortableModes(const FDisplayMetrics& Metrics, int32 Index, const TArray<FIntPoint>& RHIModes)
	{
		TArray<FIntPoint> Modes;
		if (!Metrics.MonitorInfo.IsValidIndex(Index)) return Modes;
		const FMonitorInfo& Monitor = Metrics.MonitorInfo[Index];
		const FIntPoint Current = Desktop(Monitor);
		if (Current == FIntPoint::ZeroValue) return Modes;
		const FIntPoint Limit = PanelLimit(Monitor);
		AddMode(Modes, Current, Limit);
		if (Metrics.MonitorInfo.Num() == 1)
			for (const FIntPoint& Size : RHIModes) AddMode(Modes, Size, Limit);
		Sort(Modes);
		return Modes;
	}

	inline FString PortableIdentity(const FDisplayMetrics& Metrics, int32 Index)
	{
		if (!Metrics.MonitorInfo.IsValidIndex(Index)) return {};
		const FMonitorInfo& Monitor = Metrics.MonitorInfo[Index];
		if (Desktop(Monitor) == FIntPoint::ZeroValue) return {};
		const bool bHasID = !Monitor.ID.IsEmpty();
		const FString& Key = bHasID ? Monitor.ID : Monitor.Name;
		if (Key.IsEmpty()) return {};
		for (const FMonitorInfo& Other : Metrics.MonitorInfo)
		{
			if (&Other != &Monitor && (bHasID ? Other.ID : Other.Name) == Key) return {};
		}
		return FString(bHasID ? TEXT("ID:") : TEXT("Name:")) + Key;
	}
}
