// Copyright Moon Punch Games. All Rights Reserved.

#include "Libraries/Monitor/EFMonitorModes.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFMonitorModesTest, "UnrealExtendedFramework.ModularSettings.MonitorModes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFMonitorModesTest::RunTest(const FString&)
{
	using namespace EFMonitorModes;
	const TArray<FIntPoint> GPU = {
		FIntPoint(3840, 2160), FIntPoint(1600, 900), FIntPoint(1280, 720), FIntPoint(0, 720), FIntPoint(-1, 600), FIntPoint(1280, 720), FIntPoint(1921, 800), FIntPoint(1920, 1081)
	};
	FDisplayMetrics Metrics;
	TestTrue(TEXT("No monitor means no output modes"), PortableModes(Metrics, 0, GPU).IsEmpty());
	auto& First = Metrics.MonitorInfo.AddDefaulted_GetRef();
	First.ID = TEXT("A");
	First.DisplayRect.Left = First.DisplayRect.Top = 0;
	First.DisplayRect.Right = First.NativeWidth = 1920;
	First.DisplayRect.Bottom = First.NativeHeight = 1080;

	const auto Single = PortableModes(Metrics, 0, GPU);
	const TArray<FIntPoint> Expected = { FIntPoint(1280, 720), FIntPoint(1600, 900), FIntPoint(1920, 1080) };
	TestTrue(TEXT("One monitor allows RHI modes within native bounds, unique and ordered"), Single == Expected);
	TestTrue(TEXT("An invalid index cannot inherit primary modes"), PortableModes(Metrics, 1, GPU).IsEmpty());
	const FString OriginalID = PortableIdentity(Metrics, 0);
	First.DisplayRect.Right = 1280;
	First.DisplayRect.Bottom = 720;
	TestTrue(TEXT("The output identity survives a mode switch"), !OriginalID.IsEmpty() && OriginalID == PortableIdentity(Metrics, 0));

	auto& Second = Metrics.MonitorInfo.AddDefaulted_GetRef();
	Second.ID = TEXT("B");
	Second.NativeWidth = 3840;
	Second.NativeHeight = 2160;
	Second.DisplayRect.Left = -1440;
	Second.DisplayRect.Top = 0;
	Second.DisplayRect.Right = 0;
	Second.DisplayRect.Bottom = 2560;
	const auto Secondary = PortableModes(Metrics, 1, GPU);
	TestTrue(TEXT("Do not borrow GPU modes from a different output or invent the native size"),
		Secondary.Num() == 1 && Secondary[0] == FIntPoint(1440, 2560));
	TestTrue(TEXT("Panel limits follow portrait rotation"), PanelLimit(Second) == FIntPoint(2160, 3840));
	TestTrue(TEXT("Moving windows changes output identity"), OriginalID != PortableIdentity(Metrics, 1));
	Second.ID = TEXT("A");
	TestTrue(TEXT("Ambiguous identities cannot confirm a display change"), PortableIdentity(Metrics, 0).IsEmpty());
	Second.NativeWidth = 0;
	TestTrue(TEXT("Unknown native size still allows verified desktop"), PortableModes(Metrics, 1, GPU) == Secondary);
	Second.DisplayRect.Bottom = 0;
	TestTrue(TEXT("Reject invalid geometry"), PortableModes(Metrics, 1, GPU).IsEmpty());
	return true;
}
#endif
