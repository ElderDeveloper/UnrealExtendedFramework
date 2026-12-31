// Copyright Moon Punch Games. All Rights Reserved.

#include "Rendering/SEFRenderInspector.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "ModularSettings/Rendering/EFRenderMath.h"
#include "ModularSettings/Rendering/EFRenderSettings.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "EFRenderInspector"

namespace EFRenderInspector
{
	struct FTarget
	{
		UGameInstance* Game;
		UWorld* World;
		int32 Instance;

		FText Title() const
		{
			const ENetMode Mode = World->GetNetMode();
			const FText Role = Mode == NM_Client ? LOCTEXT("Client", "Client") :
				Mode == NM_ListenServer ? LOCTEXT("Listen", "Listen server") : LOCTEXT("Local", "Standalone");
			return FText::Format(LOCTEXT("Target", "PIE {0}    /    {1}    /    {2}"),
				FText::AsNumber(Instance), Role, FText::FromString(World->GetName()));
		}
	};

	// Only used within the current Slate call. Menu actions retain a weak game, never a world.
	static TArray<FTarget, TInlineAllocator<4>> Games()
	{
		TArray<FTarget, TInlineAllocator<4>> Result;
		if (!GEngine) return Result;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (Context.WorldType != EWorldType::PIE || !IsValid(World) || World->bIsTearingDown ||
				World->GetNetMode() == NM_DedicatedServer) continue;
			UGameInstance* Game = World->GetGameInstance();
			if (IsValid(Game) && Game->GetWorld() == World && Game->GetGameViewportClient())
				Result.Add(FTarget{Game, World, Context.PIEInstance});
		}
		return Result;
	}

	static TSharedRef<SWidget> Panel(const FText& Title, const TSharedRef<SWidget>& Content)
	{
		return SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder")).Padding(12.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
			[
				SNew(STextBlock).Text(Title).Font(FAppStyle::GetFontStyle("BoldFont"))
				.ColorAndOpacity(FLinearColor(0.37f, 0.78f, 1.f)).AutoWrapText(true)
			]
			+ SVerticalBox::Slot().AutoHeight()[Content]
		];
	}

	static TSharedRef<SWidget> Row(const FText& Label, TSharedPtr<STextBlock>& Value)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.34f).Padding(0, 3, 6, 3)
			[SNew(STextBlock).Text(Label).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground())]
			+ SHorizontalBox::Slot().FillWidth(0.66f).Padding(0, 3)
			[SAssignNew(Value, STextBlock).AutoWrapText(true)];
	}

	static FText Dimensions(FIntPoint Size)
	{
		return EFRenderMath::IsValidSize(Size) ?
			FText::FromString(FString::Printf(TEXT("%d × %d"), Size.X, Size.Y)) : LOCTEXT("Unavailable", "Unavailable");
	}

	static FText OutputStatus(const FEFRenderStatus& Status)
	{
		if (!EFRenderMath::IsValidSize(Status.OutputSize)) return LOCTEXT("AwaitOutput", "Waiting for the active viewport size.");
		return FText::Format(Status.bNativeOutputSupported ?
			LOCTEXT("VerifiedOutput", "Active output {0}  ·  Supported display mode") :
			LOCTEXT("UnverifiedOutput", "Active output {0}  ·  No matching display mode verified"), Dimensions(Status.OutputSize));
	}

	static FText ScaleText(float Percent)
	{
		if (!FMath::IsFinite(Percent) || Percent <= 0.f) return LOCTEXT("Auto", "Automatic");
		FNumberFormattingOptions Options;
		Options.SetMaximumFractionalDigits(2);
		return FText::AsPercent(Percent / 100.0, &Options);
	}

	static FText Cost(FIntPoint Size, float Ratio)
	{
		if (!EFRenderMath::IsValidSize(Size) || !FMath::IsFinite(Ratio) || Ratio <= 0.f) return FText::GetEmpty();
		FNumberFormattingOptions Options;
		Options.SetMinimumFractionalDigits(2);
		Options.SetMaximumFractionalDigits(2);
		return FText::Format(LOCTEXT("Pixels", "{0} MP    ·    {1}× output pixels"),
			FText::AsNumber(EFRenderMath::PixelCount(Size) / 1000000.0, &Options), FText::AsNumber(Ratio, &Options));
	}

	static FText Pipeline(const FString& Mode, const FString& Upscaler)
	{
		if (Mode.IsEmpty()) return LOCTEXT("UnknownMode", "Unavailable");
		if (Upscaler.IsEmpty() || Upscaler == TEXT("None")) return FText::FromString(Mode);
		return FText::Format(LOCTEXT("Pipeline", "{0}    /    {1}"), FText::FromString(Mode), FText::FromString(Upscaler));
	}

	static float MeasuredPixelRatio(const FEFRenderStatus& Status)
	{
		// The first split-screen view only covers part of the game viewport.
		return Status.bHasMeasurement ?
			EFRenderMath::PixelRatio(Status.MeasuredRenderSize, Status.MeasuredOutputSize) : 0.f;
	}

	static bool DiffersFromEstimate(const FEFRenderStatus& Status, float Ratio)
	{
		// Small render-target alignment differences and changing dynamic scales are expected.
		return !Status.bDynamicResolution && Ratio > 0.f && Status.PixelRatio > 0.f &&
			FMath::Abs(Ratio - Status.PixelRatio) > 0.02f * Status.PixelRatio;
	}

	static FText Scene(FIntPoint Render, FIntPoint Output)
	{
		return FText::Format(LOCTEXT("Scene", "{0}    →    {1}"), Dimensions(Render), Dimensions(Output));
	}
}

void SEFRenderInspector::Construct(const FArguments&)
{
	using EFRenderInspector::Panel;
	using EFRenderInspector::Row;
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(8)
		[
			SAssignNew(GamePicker, SComboButton).OnGetMenuContent(this, &SEFRenderInspector::GameMenu)
			.ButtonContent()[SAssignNew(GameLabel, STextBlock).AutoWrapText(true)]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 0)
		[
			SAssignNew(Preview, STextBlock).Font(FAppStyle::GetFontStyle("BoldFont"))
			.ColorAndOpacity(FLinearColor(1.f, .66f, .18f)).AutoWrapText(true)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 3)
		[SAssignNew(Notice, STextBlock).AutoWrapText(true)]
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			SAssignNew(Details, SScrollBox)
			+ SScrollBox::Slot().Padding(8, 3)
			[
				Panel(LOCTEXT("View", "Measured scene  →  first view output"), SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[SAssignNew(Measurement, STextBlock).Font(FAppStyle::GetFontStyle("BoldFont")).AutoWrapText(true)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
				[SAssignNew(MeasuredCost, STextBlock).AutoWrapText(true)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
				[
					SAssignNew(OverrideHint, STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(1.f, .66f, .18f))
					.Text(LOCTEXT("CheckPIE", "Measured pixel ratio differs from the estimate. Check PIE screen percentage and per-view scaling."))
				])
			]
			+ SScrollBox::Slot().Padding(8, 3)
			[
				Panel(LOCTEXT("Estimate", "Estimated scene  →  full viewport"), SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[SAssignNew(Estimate, STextBlock).Font(FAppStyle::GetFontStyle("BoldFont")).AutoWrapText(true)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
				[SAssignNew(EstimatedCost, STextBlock).AutoWrapText(true)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
				[SAssignNew(ActiveOutput, STextBlock).AutoWrapText(true)])
			]
			+ SScrollBox::Slot().Padding(8, 3)
			[
				Panel(LOCTEXT("PipelineTitle", "Mode and upscaler"), SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Requested", "Requested"), Requested)]
				+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Effective", "Effective"), Effective)]
				+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("AA", "Anti-aliasing"), AntiAliasing)]
				+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Scale", "r.ScreenPercentage"), Scale)]
				+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Dynamic", "Dynamic resolution"), Dynamic)])
			]
			+ SScrollBox::Slot().Padding(8, 3, 8, 8)
			[
				Panel(LOCTEXT("Recommendation", "Suggested preset"), SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Recommendation, STextBlock).AutoWrapText(true)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
				[
					SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Text(LOCTEXT("Budget", "A pixel budget based on GPU memory. Check frame time on the target device before selecting a preset."))
				])
			]
		]
	];
	Refresh();
}

TSharedRef<SWidget> SEFRenderInspector::GameMenu()
{
	FMenuBuilder Menu(true, nullptr);
	for (const auto& Entry : EFRenderInspector::Games())
	{
		Menu.AddMenuEntry(Entry.Title(), FText(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateSP(this, &SEFRenderInspector::SelectGame, TWeakObjectPtr<UGameInstance>(Entry.Game))));
	}
	return Menu.MakeWidget();
}

void SEFRenderInspector::SelectGame(TWeakObjectPtr<UGameInstance> Game)
{
	SelectedGame = Game;
	Refresh();
}

void SEFRenderInspector::Tick(const FGeometry& Geometry, double CurrentTime, float DeltaTime)
{
	SCompoundWidget::Tick(Geometry, CurrentTime, DeltaTime);
	if (CurrentTime < NextUpdate) return;
	NextUpdate = CurrentTime + 0.25;
	Refresh();
}

void SEFRenderInspector::Refresh()
{
	const auto Games = EFRenderInspector::Games();
	GamePicker->SetEnabled(!Games.IsEmpty());
	const auto* Target = Games.FindByPredicate([this](const EFRenderInspector::FTarget& Entry)
	{
		return Entry.Game == SelectedGame.Get();
	});
	if (!Target && !Games.IsEmpty() && !SelectedGame.IsValid()) Target = &Games[0];
	if (!Target)
	{
		// Preserve the chosen instance through travel. Never leave its old view on screen.
		Details->SetVisibility(EVisibility::Collapsed);
		Preview->SetVisibility(EVisibility::Collapsed);
		GameLabel->SetText(LOCTEXT("ChooseGame", "Choose a PIE viewport"));
		Notice->SetText(SelectedGame.IsValid() ?
			LOCTEXT("Travel", "Waiting for the selected game's viewport.") :
			LOCTEXT("StartPIE", "Start Play in Editor with a game viewport to inspect render resolution."));
		return;
	}
	SelectedGame = Target->Game;
	GameLabel->SetText(Target->Title());
	Present(UEFRenderSettingsLibrary::GetRenderStatus(Target->World));
	Details->SetVisibility(EVisibility::Visible);
}

void SEFRenderInspector::Present(const FEFRenderStatus& Status)
{
	using namespace EFRenderInspector;
	Preview->SetVisibility(Status.bPreviewActive ? EVisibility::Visible : EVisibility::Collapsed);
	if (Status.bPreviewActive)
	{
		Preview->SetText(FText::Format(LOCTEXT("Preview", "Preview reverts in {0} s unless confirmed in game."),
			FText::AsNumber(FMath::Max(0, FMath::CeilToInt(Status.PreviewSecondsRemaining)))));
	}
	Notice->SetText(Status.Notice.IsEmpty() && !Status.bManaged ?
		LOCTEXT("Unmanaged", "This game is using its existing rendering settings.") : Status.Notice);

	const float MeasuredRatio = MeasuredPixelRatio(Status);
	OverrideHint->SetVisibility(DiffersFromEstimate(Status, MeasuredRatio) ? EVisibility::Visible : EVisibility::Collapsed);
	Measurement->SetText(MeasuredRatio > 0.f ? Scene(Status.MeasuredRenderSize, Status.MeasuredOutputSize) :
		LOCTEXT("NoSample", "No recent scene measurement"));
	MeasuredCost->SetText(MeasuredRatio > 0.f ? Cost(Status.MeasuredRenderSize, MeasuredRatio) :
		LOCTEXT("NoSampleHelp", "A fresh frame from the renderer is required."));

	Estimate->SetText(Scene(Status.EstimatedRenderSize, Status.OutputSize));
	EstimatedCost->SetText(Cost(Status.EstimatedRenderSize, Status.PixelRatio));
	ActiveOutput->SetText(OutputStatus(Status));
	// A preset can retain a vendor or frame budget for the next mode change.
	const bool bWantsUpscaler = Status.RequestedMode == TEXT("Upscaling") || Status.RequestedMode == TEXT("Legacy");
	Requested->SetText(FText::Format(LOCTEXT("Request", "{0}    ·    {1}"),
		Pipeline(Status.RequestedMode, bWantsUpscaler ? Status.RequestedUpscaler : FString()), ScaleText(Status.RequestedPercentage)));
	Effective->SetText(Pipeline(Status.EffectiveMode, Status.EffectiveUpscaler));
	AntiAliasing->SetText(Status.AntiAliasing.IsEmpty() ? LOCTEXT("UnknownAA", "Unavailable") : FText::FromString(Status.AntiAliasing));
	Scale->SetText(ScaleText(Status.ScreenPercentage));
	const FText DynamicOn = Status.EffectiveMode == TEXT("Dynamic") && Status.TargetFrameRate > 0.f ?
		FText::Format(LOCTEXT("TargetRate", "On    ·    {0} FPS target"), FText::AsNumber(Status.TargetFrameRate)) :
		LOCTEXT("DynamicOn", "On");
	Dynamic->SetText(Status.bDynamicResolution ? DynamicOn : LOCTEXT("Off", "Off"));
	Recommendation->SetText(EFRenderMath::IsValidSize(Status.RecommendedRenderSize) ?
		FText::Format(LOCTEXT("Preset", "{0}    ·    {1}    ·    {2}"), FText::FromString(Status.Recommendation),
			ScaleText(Status.RecommendedPercentage), Dimensions(Status.RecommendedRenderSize)) :
		LOCTEXT("NoPreset", "Waiting for a viewport size."));
}

#undef LOCTEXT_NAMESPACE

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFRenderInspectorTest, "UnrealExtendedFramework.Rendering.Inspector",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFRenderInspectorTest::RunTest(const FString&)
{
	using EFRenderInspector::MeasuredPixelRatio;
	FEFRenderStatus Status;
	Status.OutputSize = FIntPoint(1920, 1080);
	Status.EstimatedRenderSize = FIntPoint(3840, 2160);
	Status.MeasuredRenderSize = FIntPoint(2880, 810);
	Status.MeasuredOutputSize = FIntPoint(1920, 540);
	Status.bHasMeasurement = false;
	TestEqual(TEXT("An expired measurement never falls back to an estimate"), MeasuredPixelRatio(Status), 0.f);
	Status.bHasMeasurement = true;
	TestEqual(TEXT("Pixel ratio is relative to the measured view in split screen"), MeasuredPixelRatio(Status), 2.25f);
	Status.PixelRatio = 4.f;
	TestTrue(TEXT("A fixed scale mismatch is visible"), EFRenderInspector::DiffersFromEstimate(Status, MeasuredPixelRatio(Status)));
	Status.bDynamicResolution = true;
	TestFalse(TEXT("Dynamic resolution can legitimately change pixel ratio"), EFRenderInspector::DiffersFromEstimate(Status, MeasuredPixelRatio(Status)));
	Status.bDynamicResolution = false;
	TestFalse(TEXT("Ignore normal alignment differences"), EFRenderInspector::DiffersFromEstimate(Status, 3.99f));
	Status.MeasuredOutputSize = FIntPoint::ZeroValue;
	TestEqual(TEXT("Wait for the output size after a resize"), MeasuredPixelRatio(Status), 0.f);
	return true;
}
#endif
