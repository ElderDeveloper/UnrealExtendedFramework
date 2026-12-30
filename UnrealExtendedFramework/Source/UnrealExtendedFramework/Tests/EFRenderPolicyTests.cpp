// Copyright Moon Punch Games. All Rights Reserved.

#include "ModularSettings/Rendering/EFRenderPolicy.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFRenderModePolicyTest, "UnrealExtendedFramework.Rendering.ModePolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFRenderModePolicyTest::RunTest(const FString&)
{
	using EFRenderPolicy::EReason;
	using EFRenderPolicy::Resolve;
	const auto Reject = [this](const FEFRenderRequest& Invalid)
	{
		const auto Safe = EFRenderPolicy::Resolve(Invalid, true, true, true);
		TestTrue(TEXT("Invalid input resets all effective overrides"),
			Safe.Reason == EReason::InvalidOptions && Safe.Mode == TEXT("Native") &&
			Safe.Upscaler == TEXT("None") && Safe.Percentage == 100.f &&
			Safe.BudgetMs == 0.f && Safe.AAMethod == INDEX_NONE);
	};

	FEFRenderRequest Request;
	Request.DisplayResolution = FIntPoint(1920, 1080);
	Request.CustomPercentage = 200.f;
	Request.Upscaler = TEXT("DLSS");
	auto Plan = Resolve(Request, true, true, true);
	TestTrue(TEXT("Native ignores dormant scale, vendor and quality settings"),
		Plan.Mode == TEXT("Native") && Plan.Percentage == 100.f && Plan.Upscaler == TEXT("None") &&
		Plan.AAMethod == INDEX_NONE && Plan.Reason == EReason::None);

	Request.Mode = TEXT("Custom");
	Request.AntiAliasing = TEXT("FXAA");
	Plan = Resolve(Request, true, true, true);
	TestTrue(TEXT("Manual 200 percent owns the scene while output stays at 1080p"),
		Plan.Mode == TEXT("Custom") && Plan.Upscaler == TEXT("None") && Plan.AAMethod == 1 &&
		EFRenderMath::ScaledSize(Request.DisplayResolution, Plan.Percentage) == FIntPoint(3840, 2160) &&
		Request.DisplayResolution == FIntPoint(1920, 1080));
	Request.CustomPercentage = 25.f;
	TestEqual(TEXT("Minimum manual scale"), Resolve(Request, false, false, false).Percentage, 25.f);

	Request.Mode = TEXT("Supersampling");
	Request.Preset = TEXT("SS133");
	Request.AntiAliasing = TEXT("TSR");
	Plan = Resolve(Request, true, true, true);
	TestTrue(TEXT("TSR anti-aliasing keeps the supersampling preset in charge of resolution"),
		Plan.Mode == Request.Mode && Plan.Upscaler == TEXT("None") && Plan.AAMethod == 4 &&
		EFRenderMath::ScaledSize(Request.DisplayResolution, Plan.Percentage) == FIntPoint(2560, 1440));
	Request.Preset = TEXT("SS200");
	Plan = Resolve(Request, false, false, false);
	TestTrue(TEXT("Unavailable AA retains the requested preset with the project AA method"),
		Plan.Reason == EReason::UnsupportedAA && Plan.AAMethod == INDEX_NONE && Plan.Percentage == 200.f);
	Request.Preset = TEXT("Unknown");
	Reject(Request);

	// The legacy selection can remain saved after a GPU change. Fallback must apply the
	// manual row even though the requested vendor name is still present.
	Request.Mode = TEXT("Upscaling");
	Request.Preset = TEXT("SS125");
	Request.CustomPercentage = 200.f;
	Request.AntiAliasing = TEXT("TAA");
	for (const TCHAR* Vendor : {TEXT("DLSS"), TEXT("FSR"), TEXT("XeSS")})
	{
		Request.Upscaler = Vendor;
		Plan = Resolve(Request, false, true, true);
		TestTrue(TEXT("Unavailable vendor falls back to the saved custom scale"),
			Plan.Reason == EReason::UnsupportedUpscaler && Plan.Mode == TEXT("Custom") &&
			Plan.Upscaler == TEXT("None") && Plan.Percentage == 200.f && Plan.AAMethod == 2);
		TestTrue(TEXT("Fallback preserves the request for the next device"),
			Request.Upscaler == Vendor && Request.Mode == TEXT("Upscaling") && Request.CustomPercentage == 200.f);
		Plan = Resolve(Request, true, true, true);
		TestTrue(TEXT("Supported vendor quality owns resolution and anti-aliasing"),
			Plan.Reason == EReason::None && Plan.Upscaler == Vendor && Plan.Percentage == 0.f &&
			Plan.BudgetMs == 0.f && Plan.AAMethod == INDEX_NONE);
	}
	Request.Upscaler = TEXT("None");
	TestEqual(TEXT("Missing upscaler also restores manual scale"), Resolve(Request, true, true, true).Percentage, 200.f);
	Request.Upscaler = TEXT("Unknown");
	Reject(Request);

	Request.Upscaler = TEXT("TSR");
	for (const float Percent : {25.f, 200.f / 3.f, 100.f})
	{
		Request.TSRPercentage = Percent;
		Plan = Resolve(Request, true, true, true);
		TestTrue(TEXT("TSR owns its input fraction and forces temporal AA"),
			Plan.AAMethod == 4 && Plan.Upscaler == TEXT("TSR") && Plan.Percentage == Percent);
	}
	Plan = Resolve(Request, true, true, false);
	TestTrue(TEXT("Unsupported TSR restores manual scale and AA"),
		Plan.Reason == EReason::UnsupportedUpscaler && Plan.Mode == TEXT("Custom") &&
		Plan.Percentage == 200.f && Plan.AAMethod == 2);

	Request.Mode = TEXT("Dynamic");
	Request.AntiAliasing = TEXT("None");
	for (const float FPS : {30.f, 60.f, 240.f})
	{
		Request.TargetFrameRate = FPS;
		Plan = Resolve(Request, true, true, true);
		TestTrue(TEXT("Dynamic mode uses a millisecond budget independently of the saved vendor"),
			Plan.Mode == Request.Mode && Plan.Upscaler == TEXT("None") && Plan.Percentage == 0.f &&
			Plan.AAMethod == 0 && FMath::IsNearlyEqual(Plan.BudgetMs, 1000.f / FPS));
	}
	Plan = Resolve(Request, true, false, true);
	TestTrue(TEXT("No dynamic resolution support falls back to native"),
		Plan.Reason == EReason::UnsupportedDynamic && Plan.Mode == TEXT("Native") &&
		Plan.Percentage == 100.f && Plan.BudgetMs == 0.f);

	for (const float Invalid : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
		-std::numeric_limits<float>::infinity(), 0.f, 24.99f, 241.f})
	{
		Request.Mode = TEXT("Custom");
		Request.CustomPercentage = Invalid;
		Reject(Request);
		Request.Mode = TEXT("Upscaling");
		Request.TSRPercentage = Invalid;
		Reject(Request);
		Request.Mode = TEXT("Dynamic");
		Request.TargetFrameRate = Invalid;
		Reject(Request);
	}
	Request.Mode = TEXT("Custom");
	Request.CustomPercentage = 200.01f;
	Reject(Request);
	Request.Mode = TEXT("Upscaling");
	Request.TSRPercentage = 100.01f;
	Reject(Request);
	Request.Mode = TEXT("Dynamic");
	Request.TargetFrameRate = 29.99f;
	Reject(Request);
	Request.Mode = TEXT("Unknown");
	Reject(Request);
	Request.Mode = TEXT("Native");
	Request.AntiAliasing = TEXT("Unknown");
	Reject(Request);
	return true;
}
#endif
