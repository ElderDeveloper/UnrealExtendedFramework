// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Audio/EFAccessibilitySubmix.h"

#if !UE_BUILD_SHIPPING
#include <atomic>

/** One lock-free publication per block, also coherent when several streams share a preset. */
struct FEFStereoMeter
{
	static_assert(std::atomic<uint64>::is_always_lock_free);
	static constexpr uint64 Invalid = ~uint64(0);
	std::atomic<uint64> Levels { Invalid };

	// Four unsigned fixed-point amplitudes, ~-84 dB resolution and +12 dB headroom.
	static uint64 Encode(float Value)
	{
		return FMath::IsFinite(Value) ? uint64(FMath::Clamp(Value * 16384.f, 0.f, 65534.f) + 0.5f) : 0;
	}

	void Publish(float Left, float Right, float RMSLeft, float RMSRight)
	{
		const uint64 Packed = Encode(Left) | (Encode(Right) << 16) | (Encode(RMSLeft) << 32) | (Encode(RMSRight) << 48);
		Levels.store(Packed, std::memory_order_relaxed);
	}

	bool Read(float& Left, float& Right, float& RMSLeft, float& RMSRight) const
	{
		const uint64 Packed = Levels.load(std::memory_order_relaxed);
		if (Packed == Invalid)
		{
			return false;
		}
		Left = float(Packed & 0xffff) / 16384.f;
		Right = float((Packed >> 16) & 0xffff) / 16384.f;
		RMSLeft = float((Packed >> 32) & 0xffff) / 16384.f;
		RMSRight = float(Packed >> 48) / 16384.f;
		return true;
	}
};
#endif

namespace EFAccessibility
{
	const FName Night(TEXT("Night"));
	const FName Wide(TEXT("Wide"));

	static float SafeBalance(float Value)
	{
		return FMath::IsFinite(Value) ? FMath::Clamp(Value, -1.f, 1.f) : 0.f;
	}

	// A count alone cannot identify centre, surround, LFE or ambisonic channels.
	// Preserve matching layouts and only convert the unambiguous mono/stereo cases.
	static void Bypass(const float* Input, int32 Inputs, float* Output, int32 Outputs, int32 Frames)
	{
		if (Frames == 0)
		{
			return;
		}
		if (Inputs == Outputs)
		{
			FMemory::Memmove(Output, Input, Frames * Inputs * sizeof(float));
		}
		else if (Inputs == 2 && Outputs == 1)
		{
			for (int32 Frame = 0; Frame < Frames; ++Frame)
			{
				Output[Frame] = 0.5f * (Input[Frame * 2] + Input[Frame * 2 + 1]);
			}
		}
		else if (Inputs == 1 && Outputs == 2)
		{
			// Backwards so a shared input/output buffer can expand in place.
			for (int32 Frame = Frames - 1; Frame >= 0; --Frame)
			{
				Output[Frame * 2] = Output[Frame * 2 + 1] = Input[Frame];
			}
		}
		else
		{
			FMemory::Memzero(Output, Frames * Outputs * sizeof(float));
		}
	}
}

void FEFAccessibilityDSP::Init(float SampleRate)
{
	const float Rate = FMath::IsFinite(SampleRate) && SampleRate > 0.f ? SampleRate : 48000.f;
	RampFrames = FMath::Max(1, FMath::RoundToInt(0.01f * Rate));
	Release = FMath::Exp(-1.f / (0.15f * Rate));
	Envelope = 0.f;
	Current = Target;
	RemainingFrames = 0;
}

void FEFAccessibilityDSP::SetControls(const FEFAccessibilitySubmixSettings& Controls)
{
	Target.Mono = Controls.bMono ? 1.f : 0.f;
	Target.Balance = EFAccessibility::SafeBalance(Controls.Balance);
	Target.Night = Controls.DynamicRange == EFAccessibility::Night ? 1.f : 0.f;
	Target.Wide = Controls.DynamicRange == EFAccessibility::Wide ? 1.f : 0.f;
	RemainingFrames = RampFrames;
#if !UE_BUILD_SHIPPING
	Meter = Controls.Meter;
#endif
}

void FEFAccessibilityDSP::Process(const float* Input, int32 InputSamples, int32 Inputs, float* Output, int32 OutputSamples, int32 Outputs)
{
	if (!Output || OutputSamples <= 0)
	{
		return;
	}
	const int32 Frames = Input && InputSamples > 0 && Inputs > 0 && Outputs > 0
		? FMath::Min(InputSamples / Inputs, OutputSamples / Outputs) : 0;
	if (Inputs != 2 || Outputs != 2 || Frames == 0)
	{
		EFAccessibility::Bypass(Input, Inputs, Output, Outputs, Frames);
#if !UE_BUILD_SHIPPING
		if (Meter)
		{
			Meter->Levels.store(FEFStereoMeter::Invalid, std::memory_order_relaxed);
		}
#endif
	}
	else
	{
#if !UE_BUILD_SHIPPING
		float PeakLeft = 0.f, PeakRight = 0.f;
		double SumLeft = 0.0, SumRight = 0.0;
#endif
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			if (RemainingFrames > 0)
			{
				const float Alpha = 1.f / float(RemainingFrames--);
				Current.Mono = FMath::Lerp(Current.Mono, Target.Mono, Alpha);
				Current.Balance = FMath::Lerp(Current.Balance, Target.Balance, Alpha);
				Current.Night = FMath::Lerp(Current.Night, Target.Night, Alpha);
				Current.Wide = FMath::Lerp(Current.Wide, Target.Wide, Alpha);
			}

			const int32 Index = Frame * 2;
			const float L = Input[Index];
			const float R = Input[Index + 1];
			const float Mid = (L + R) * 0.5f;
			float Left = FMath::Lerp(L, Mid, Current.Mono);
			float Right = FMath::Lerp(R, Mid, Current.Mono);

			// Linked instantaneous attack and 150 ms release preserve the stereo image.
			const float Peak = FMath::Max(FMath::Abs(Left), FMath::Abs(Right));
			Envelope = FMath::Max(Peak, Envelope * Release);
			if (!FMath::IsFinite(Envelope) || Envelope < 1.e-12f)
			{
				Envelope = 0.f;
			}
			// Night compresses above -12 dBFS. Wide lowers quiet material by up to 6 dB.
			const float Reduction = Envelope > 0.25f ? 0.75f * (1.f - 0.25f / Envelope) : 0.f;
			const float Gain = 1.f - Current.Night * Reduction - Current.Wide * 0.5f * FMath::Max(0.f, 1.f - Envelope);
			Left *= Gain * (1.f - FMath::Max(0.f, Current.Balance));
			Right *= Gain * (1.f + FMath::Min(0.f, Current.Balance));
			Output[Index] = Left;
			Output[Index + 1] = Right;
#if !UE_BUILD_SHIPPING
			PeakLeft = FMath::Max(PeakLeft, FMath::Abs(Left));
			PeakRight = FMath::Max(PeakRight, FMath::Abs(Right));
			SumLeft += double(Left) * Left;
			SumRight += double(Right) * Right;
#endif
		}
#if !UE_BUILD_SHIPPING
		if (Meter)
		{
			Meter->Publish(PeakLeft, PeakRight, float(FMath::Sqrt(SumLeft / Frames)), float(FMath::Sqrt(SumRight / Frames)));
		}
#endif
	}

	const int32 Written = Frames * Outputs;
	if (Written < OutputSamples)
	{
		FMemory::Memzero(Output + Written, (OutputSamples - Written) * sizeof(float));
	}
}

void FEFAccessibilitySubmix::Init(const FSoundEffectSubmixInitData& InitData)
{
	Processor.Init(InitData.SampleRate);
}

void FEFAccessibilitySubmix::OnPresetChanged()
{
	GET_EFFECT_SETTINGS(EFAccessibilitySubmix);
	Processor.SetControls(Settings);
}

void FEFAccessibilitySubmix::OnProcessAudio(const FSoundEffectSubmixInputData& InData, FSoundEffectSubmixOutputData& OutData)
{
	if (OutData.AudioBuffer)
	{
		Processor.Process(InData.AudioBuffer ? InData.AudioBuffer->GetData() : nullptr,
			InData.AudioBuffer ? InData.AudioBuffer->Num() : 0, InData.NumChannels,
			OutData.AudioBuffer->GetData(), OutData.AudioBuffer->Num(), OutData.NumChannels);
	}
}

void UEFAccessibilitySubmixPreset::PostInitProperties()
{
	Super::PostInitProperties();
#if !UE_BUILD_SHIPPING
	Settings.Meter = MakeShared<FEFStereoMeter, ESPMode::ThreadSafe>();
#endif
}

FEFAccessibilitySubmixSettings FEFAccessibilitySubmixSettings::ForPlayback(bool bFold, float Pan, FName Range) const
{
	FEFAccessibilitySubmixSettings Result = *this;
	Result.bMono = bFold;
	Result.Balance = EFAccessibility::SafeBalance(Pan);
	Result.DynamicRange = Range == EFAccessibility::Night || Range == EFAccessibility::Wide
		? Range : FName(TEXT("Normal"));
	return Result;
}

void UEFAccessibilitySubmixPreset::SetControls(bool bMono, float Balance, FName DynamicRange)
{
	auto Playback = Settings.ForPlayback(bMono, Balance, DynamicRange);
	UpdateSettings(Playback);
}

bool UEFAccessibilitySubmixPreset::GetStereoMeter(float& PeakLeft, float& PeakRight, float& RMSLeft, float& RMSRight) const
{
	PeakLeft = PeakRight = RMSLeft = RMSRight = 0.f;
#if UE_BUILD_SHIPPING
	return false;
#else
	return Settings.Meter && Settings.Meter->Read(PeakLeft, PeakRight, RMSLeft, RMSRight);
#endif
}
