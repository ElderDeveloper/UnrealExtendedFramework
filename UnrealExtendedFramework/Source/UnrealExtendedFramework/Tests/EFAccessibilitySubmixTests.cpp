// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Audio/EFAccessibilitySubmix.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAccessibilitySubmixTest, "UnrealExtendedFramework.Audio.AccessibilitySubmix",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFAccessibilitySubmixTest::RunTest(const FString&)
{
	UEFAccessibilitySubmixPreset* Preset = NewObject<UEFAccessibilitySubmixPreset>();
	FEFAccessibilityDSP DSP;
	DSP.Init(1000.f); // 10-frame parameter ramps.
	DSP.SetControls(Preset->Settings);
	float L, R, RMSL, RMSR;
	TestFalse(TEXT("No samples before first block"), Preset->GetStereoMeter(L, R, RMSL, RMSR));
	const float Input[4] = { 1.f, -0.5f, 0.f, 0.5f };
	float Output[6] = { -1.f, -1.f, -1.f, -1.f, -1.f, -1.f };
	DSP.Process(Input, 4, 2, Output, 6, 2);
	TestTrue(TEXT("Normal passes both channels"), Output[0] == 1.f && Output[1] == -0.5f && Output[2] == 0.f && Output[3] == 0.5f);
	TestTrue(TEXT("Short input clears remaining output"), Output[4] == 0.f && Output[5] == 0.f);
#if !UE_BUILD_SHIPPING
	TestTrue(TEXT("Meter receives post-effect samples"), Preset->GetStereoMeter(L, R, RMSL, RMSR));
	TestTrue(TEXT("Per-channel peaks and RMS"), L == 1.f && R == 0.5f && FMath::Abs(RMSL - 0.707107f) < 0.0001f && RMSR == 0.5f);
#else
	TestFalse(TEXT("Meter disabled in shipping"), Preset->GetStereoMeter(L, R, RMSL, RMSR));
#endif

	auto Apply = [&](bool bMono, float Balance, FName Range)
	{
		Preset->SetControls(bMono, Balance, Range);
		TestTrue(TEXT("Playback preserves authored preset defaults"), !Preset->Settings.bMono &&
			Preset->Settings.Balance == 0.f && Preset->Settings.DynamicRange == TEXT("Normal"));
		DSP.SetControls(Preset->Settings.ForPlayback(bMono, Balance, Range));
	};
	Apply(true, 0.f, TEXT("Normal"));
	float Stereo[20] = { 1.f, 0.f };
	Stereo[18] = 1.f;
	DSP.Process(Stereo, 20, 2, Stereo, 20, 2);
	TestTrue(TEXT("First frame is interpolated"), Stereo[0] > 0.5f && Stereo[0] < 1.f);
	TestTrue(TEXT("In-place fold has equal channels after ramp"), Stereo[18] == 0.5f && Stereo[19] == 0.5f);

	Apply(true, -4.f, TEXT("Invalid"));
	DSP.Init(48000.f);
	DSP.Process(Input, 2, 2, Output, 2, 2);
	TestTrue(TEXT("Balance clamps after folding, unknown range defaults to normal"), Output[0] == 0.25f && Output[1] == 0.f);
#if !UE_BUILD_SHIPPING
	TestTrue(TEXT("Meter reflects balance"), Preset->GetStereoMeter(L, R, RMSL, RMSR) && L == 0.25f && R == 0.f);
#endif
	Apply(false, 0.f, TEXT("Night"));
	DSP.Init(48000.f);
	DSP.Process(Input, 2, 2, Output, 2, 2);
	TestTrue(TEXT("Night reduces loud peaks with linked gain"), Output[0] < 1.f && Output[0] > 0.f && Output[1] == -0.5f * Output[0]);
	Apply(false, 0.f, TEXT("Wide"));
	DSP.Init(48000.f);
	DSP.Process(Input + 2, 2, 2, Output, 2, 2);
	TestTrue(TEXT("Wide reduces quiet signals"), Output[1] > 0.f && Output[1] < 0.5f);
	DSP.Process(Input, 2, 2, Output, 2, 2);
	TestEqual(TEXT("Wide retains full peaks"), Output[0], 1.f);

	Apply(true, 1.f, TEXT("Night"));
	DSP.Init(48000.f);
	const float Surround[6] = { 1.f, 0.f, 0.2f, 0.4f, 0.3f, 0.7f };
	DSP.Process(Surround, 6, 6, Output, 6, 6);
	TestTrue(TEXT("No surround processing"), FMemory::Memcmp(Surround, Output, sizeof(Output)) == 0);
	TestFalse(TEXT("Surround bypass invalidates stereo meter"), Preset->GetStereoMeter(L, R, RMSL, RMSR));
	DSP.Process(Surround, 6, 6, Output, 2, 2);
	TestTrue(TEXT("Unknown conversion cannot remix LFE into stereo"), Output[0] == 0.f && Output[1] == 0.f);
	DSP.Process(Input, 4, 2, Output, 2, 1);
	TestTrue(TEXT("Explicit stereo to mono conversion"), Output[0] == 0.25f && Output[1] == 0.25f);
	Output[1] = 0.6f;
	DSP.Process(Output, 2, 1, Output, 4, 2);
	TestTrue(TEXT("In-place dual mono"), Output[0] == 0.25f && Output[1] == 0.25f && Output[2] == 0.6f && Output[3] == 0.6f);
	DSP.Process(nullptr, 1, 0, Output, 3, 2);
	TestTrue(TEXT("No stale output for missing input"), Output[0] == 0.f && Output[1] == 0.f && Output[2] == 0.f && Output[3] == 0.6f);
	return true;
}
#endif
