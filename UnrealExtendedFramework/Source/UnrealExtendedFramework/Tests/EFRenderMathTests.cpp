// Copyright Moon Punch Games. All Rights Reserved.

#include "ModularSettings/Rendering/EFRenderMath.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFRenderResolutionMathTest, "UnrealExtendedFramework.Rendering.ResolutionMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFRenderResolutionMathTest::RunTest(const FString&)
{
	using namespace EFRenderMath;
	const FIntPoint HD(1920, 1080);
	const FIntPoint QHD(2560, 1440);
	const FIntPoint UHD(3840, 2160);
	TestTrue(TEXT("1080p output at 200 percent renders UHD"), ScaledSize(HD, 200.f) == UHD);
	TestEqual(TEXT("Double each axis quadruples the pixel count"), PixelRatio(UHD, HD), 4.f);
	TestEqual(TEXT("Half resolution uses one quarter of the pixels"), PixelRatio(ScaledSize(HD, 50.f), HD), 0.25f);
	TestEqual(TEXT("UHD on 1080p"), PercentageForTarget(HD, UHD), 200.f);
	TestEqual(TEXT("UHD on 1440p"), PercentageForTarget(QHD, UHD), 150.f);
	TestEqual(TEXT("25 percent is allowed"), PercentageForTarget(HD, FIntPoint(480, 270)), 25.f);
	TestEqual(TEXT("Reject less than 25 percent"), PercentageForTarget(HD, FIntPoint(320, 180)), 0.f);
	TestEqual(TEXT("Reject more than 200 percent"), PercentageForTarget(HD, FIntPoint(5120, 2880)), 0.f);
	TestEqual(TEXT("Do not stretch a different aspect ratio"), PercentageForTarget(HD, FIntPoint(2560, 1080)), 0.f);
	TestTrue(TEXT("4/3 avoids a 133 percent approximation"), ScaledSize(HD, SupersamplingPercentage(TEXT("SS133"))) == QHD);
	TestEqual(TEXT("Unknown preset selects native"), SupersamplingPercentage(NAME_None), 100.f);

	const FIntPoint Wide(3440, 1440);
	TestTrue(TEXT("Ultrawide preserves aspect"), ScaledSize(Wide, 150.f) == FIntPoint(5160, 2160));
	TestEqual(TEXT("Ultrawide cannot fit 16:9 UHD"), PercentageForTarget(Wide, UHD), 0.f);
	const FIntPoint Rounded(3840, 1608);
	TestTrue(TEXT("A valid joint scale may differ from both exact axis ratios"),
		ScaledSize(Wide, PercentageForTarget(Wide, Rounded)) == Rounded);
	for (const auto& Preset : Presets)
	{
		for (FIntPoint Output : {HD, QHD, Wide, FIntPoint(1366, 768), FIntPoint(1080, 1920), FIntPoint(5120, 1440)})
		{
			const FIntPoint Expected = ScaledSize(Output, Preset.Percentage);
			TestTrue(TEXT("Round-trip preset across aspect ratios"),
				ScaledSize(Output, PercentageForTarget(Output, Expected)) == Expected);
		}
	}

	const FIntPoint Huge(MAX_int32, MAX_int32);
	TestTrue(TEXT("Invalid viewport"), ScaledSize(FIntPoint(-1, 100), 100.f) == FIntPoint::ZeroValue);
	TestTrue(TEXT("Clamp a tiny view to one pixel"), ScaledSize(FIntPoint(1, 1), 25.f) == FIntPoint(1, 1));
	TestEqual(TEXT("Unavailable output has no ratio"), PixelRatio(UHD, FIntPoint::ZeroValue), 0.f);
	TestEqual(TEXT("Missing target rejected"), PercentageForTarget(HD, FIntPoint::ZeroValue), 0.f);
	TestTrue(TEXT("Largest valid dimensions"), ScaledSize(Huge, 100.f) == Huge);
	TestEqual(TEXT("Pixel area uses wide arithmetic"), PixelRatio(Huge, Huge), 1.f);
	TestTrue(TEXT("No overflow from excessive dimensions"), ScaledSize(Huge, 200.f) == FIntPoint::ZeroValue);
	TestTrue(TEXT("No overflow from extreme scale"), ScaledSize(HD, std::numeric_limits<float>::max()) == FIntPoint::ZeroValue);
	TestTrue(TEXT("Non-finite scale rejected"), ScaledSize(HD, std::numeric_limits<float>::quiet_NaN()) == FIntPoint::ZeroValue);
	TestTrue(TEXT("Negative scale rejected"), ScaledSize(HD, -1.f) == FIntPoint::ZeroValue);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFRenderRecommendationTest, "UnrealExtendedFramework.Rendering.Recommendations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFRenderRecommendationTest::RunTest(const FString&)
{
	using namespace EFRenderMath;
	const FIntPoint HD(1920, 1080);
	TestEqual(TEXT("Unknown memory keeps native"), RecommendPercentage(HD, 0), 100.f);
	TestEqual(TEXT("Conservative lower budget"), RecommendPercentage(HD, 8191), 100.f);
	TestEqual(TEXT("No output yet"), RecommendPercentage(FIntPoint::ZeroValue, 16384), 100.f);
	TestEqual(TEXT("8 GiB budget reaches QHD"), RecommendPercentage(HD, 8192), 400.f / 3.f);
	TestEqual(TEXT("12 GiB budget uses highest fitting preset"), RecommendPercentage(HD, 12288), 150.f);
	TestEqual(TEXT("16 GiB budget reaches UHD"), RecommendPercentage(HD, 16384), 200.f);
	TestEqual(TEXT("1440p reaches UHD at 150 percent"), RecommendPercentage(FIntPoint(2560, 1440), 16384), 150.f);
	TestEqual(TEXT("Native UHD exhausts budget"), RecommendPercentage(FIntPoint(3840, 2160), 24576), 100.f);
	TestEqual(TEXT("No recommendation based on overflow"), RecommendPercentage(FIntPoint(MAX_int32, 1), 16384), 100.f);
	return true;
}
#endif
