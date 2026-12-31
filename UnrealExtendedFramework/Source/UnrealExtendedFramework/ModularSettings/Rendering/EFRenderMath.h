// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

namespace EFRenderMath
{
	inline bool IsValidSize(FIntPoint Size)
	{
		return Size.X > 0 && Size.Y > 0;
	}

	/** Estimate the scene dimensions before any renderer alignment or per-view overrides. */
	inline FIntPoint ScaledSize(FIntPoint Output, float Percent)
	{
		if (!IsValidSize(Output) || !FMath::IsFinite(Percent) || Percent <= 0.f) return FIntPoint::ZeroValue;
		const double Width = Output.X * static_cast<double>(Percent) / 100.0;
		const double Height = Output.Y * static_cast<double>(Percent) / 100.0;
		if (Width >= MAX_int32 + 0.5 || Height >= MAX_int32 + 0.5) return FIntPoint::ZeroValue;

		return FIntPoint(FMath::Max(1, static_cast<int32>(Width + 0.5)),
			FMath::Max(1, static_cast<int32>(Height + 0.5)));
	}

	inline int64 PixelCount(FIntPoint Size)
	{
		return IsValidSize(Size) ? static_cast<int64>(Size.X) * Size.Y : 0;
	}

	inline float PixelRatio(FIntPoint Render, FIntPoint Output)
	{
		const int64 Pixels = PixelCount(Output);
		return Pixels > 0 ? static_cast<float>(static_cast<double>(PixelCount(Render)) / Pixels) : 0.f;
	}

	/** Recover a single uniform scale. Zero means the target would need cropping or stretching. */
	inline float PercentageForTarget(FIntPoint Output, FIntPoint Target)
	{
		if (!IsValidSize(Output) || !IsValidSize(Target)) return 0.f;

		// Height preserves familiar choices such as 1440p and 2160p on ultrawide displays.
		const float ByHeight = static_cast<float>(100.0 * Target.Y / Output.Y);
		if (ByHeight >= 25.f && ByHeight <= 200.f && ScaledSize(Output, ByHeight) == Target) return ByHeight;

		// Rounded integer dimensions may require a slightly different scale on both axes.
		// Intersect their half-pixel intervals, including a one-pixel minimum on tiny views.
		const double MinX = Target.X == 1 ? 0.0 : (Target.X - 0.5) * 100.0 / Output.X;
		const double MinY = Target.Y == 1 ? 0.0 : (Target.Y - 0.5) * 100.0 / Output.Y;
		const double MaxX = (Target.X + 0.5) * 100.0 / Output.X;
		const double MaxY = (Target.Y + 0.5) * 100.0 / Output.Y;
		const double Lower = FMath::Max(25.0, FMath::Max(MinX, MinY));
		const double Upper = FMath::Min(200.0, FMath::Min(MaxX, MaxY));
		if (Lower > Upper) return 0.f;
		const float Scale = static_cast<float>((Lower + Upper) * 0.5);
		return ScaledSize(Output, Scale) == Target ? Scale : 0.f;
	}

	struct FSupersamplingPreset
	{
		const TCHAR* Name;
		float Percentage;
	};

	// Descending order lets the recommendation use exactly the same choices as the menu.
	inline constexpr FSupersamplingPreset Presets[] = {
		{TEXT("SS200"), 200.f}, {TEXT("SS175"), 175.f}, {TEXT("SS150"), 150.f},
		{TEXT("SS133"), 400.f / 3.f}, {TEXT("SS125"), 125.f}
	};

	inline float SupersamplingPercentage(FName Preset)
	{
		for (const auto& Entry : Presets)
		{
			if (Preset == Entry.Name) return Entry.Percentage;
		}
		return 100.f;
	}

	/** Advisory pixel budget only. VRAM alone cannot predict scene cost or frame rate. */
	inline float RecommendPercentage(FIntPoint Output, int32 DedicatedVRAMMiB)
	{
		if (!IsValidSize(Output) || DedicatedVRAMMiB < 8192) return 100.f;
		const int64 Budget = DedicatedVRAMMiB >= 16384 ? 3840 * 2160 :
			(DedicatedVRAMMiB >= 12288 ? 3200 * 1800 : 2560 * 1440);
		for (const auto& Entry : Presets)
		{
			const int64 Cost = PixelCount(ScaledSize(Output, Entry.Percentage));
			if (Cost > 0 && Cost <= Budget) return Entry.Percentage;
		}
		return 100.f;
	}
}
