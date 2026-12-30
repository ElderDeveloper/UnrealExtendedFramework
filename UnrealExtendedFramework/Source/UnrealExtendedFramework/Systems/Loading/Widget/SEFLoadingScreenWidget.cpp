// Copyright Moon Punch Games. All Rights Reserved.

// SEFLoadingScreenWidget.cpp
#include "SEFLoadingScreenWidget.h"

#include "Assets/EFAssetLoading.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"
#include "Styling/CoreStyle.h"
#include "Systems/Loading/Data/EFLoadingTransition.h"
#include "UnrealExtendedFramework/Systems/Loading/Data/EFLoadingScreenSettings.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

DEFINE_LOG_CATEGORY_STATIC(LogEFLoadingScreenWidget, Log, All);

void SEFLoadingScreenWidget::Construct(const FArguments& InArgs)
{
	SetVisibility(EVisibility::HitTestInvisible);

	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	const UEFLoadingTransitionProfile* Profile = InArgs._Profile;
	const bool bFast = Profile && Profile->UsesResidentVisuals();
	const bool bContrast = Profile && Profile->bHighContrast;
	const bool bReduceMotion = Profile && Profile->bReduceMotion;
	const FSlateColor FillColor = Settings && !bContrast ? FSlateColor(Settings->BackgroundColor) : FSlateColor(FLinearColor::Black);

	BackgroundBrush = FSlateBrush();
	BackgroundBrush.DrawAs = ESlateBrushDrawType::Image;
	BackgroundBrush.TintColor = Settings ? FSlateColor(Settings->BackgroundImageTint) : FSlateColor(FLinearColor::White);

	BackgroundTexture.Reset(bContrast ? nullptr : InArgs._BackgroundTexture);

	if (BackgroundTexture.IsValid())
	{
		if (!bFast)
		{
			BackgroundTexture->SetForceMipLevelsToBeResident(30.0f);
			BackgroundTexture->WaitForStreaming();
			BackgroundTexture->UpdateResource();
		}
		BackgroundBrush.SetResourceObject(BackgroundTexture.Get());
		const FIntPoint ImportedSize = BackgroundTexture->GetImportedSize();
		const FVector2D BrushImageSize = (ImportedSize.X > 0 && ImportedSize.Y > 0)
			? FVector2D(ImportedSize)
			: FVector2D(BackgroundTexture->GetSizeX(), BackgroundTexture->GetSizeY());
		BackgroundBrush.ImageSize = BrushImageSize;
		UE_LOG(LogEFLoadingScreenWidget, Log, TEXT("Loading screen: loaded background image '%s' resource=%dx%d imported=%dx%d."),
			*BackgroundTexture->GetPathName(),
			BackgroundTexture->GetSizeX(),
			BackgroundTexture->GetSizeY(),
			ImportedSize.X,
			ImportedSize.Y);

		if (BrushImageSize.X <= 64.0f || BrushImageSize.Y <= 64.0f)
		{
			UE_LOG(LogEFLoadingScreenWidget, Warning, TEXT("Loading screen: background image '%s' layout size is only %.0fx%.0f; check the assigned texture asset if a full-screen image was expected."),
				*BackgroundTexture->GetPathName(),
				BrushImageSize.X,
				BrushImageSize.Y);
		}
	}
	else
	{
		BackgroundBrush = *FCoreStyle::Get().GetBrush("WhiteBrush");
		BackgroundBrush.TintColor = FillColor;
		UE_LOG(LogEFLoadingScreenWidget, Verbose, TEXT("Loading screen: using background color."));
	}

	const bool bShowCircularThrobber = !bReduceMotion && (!Settings || Settings->bShowCircularThrobber);
	const FVector2D ThrobberOffset = Settings ? Settings->CircularThrobberOffset : FVector2D(0.0f, -64.0f);
	const int32 PieceCount = Settings ? Settings->CircularThrobberPieceCount : 12;
	const float Period = Settings ? Settings->CircularThrobberPeriod : 1.0f;
	const float Radius = Settings ? Settings->CircularThrobberRadius : 36.0f;

	// Solid color fill behind the image so a missing texture has a visible fallback.
	ColorFillBrush = *FCoreStyle::Get().GetBrush("WhiteBrush");
	ColorFillBrush.TintColor = FillColor;

	TSharedRef<SOverlay> RootOverlay = SNew(SOverlay)
		// Layer 0: solid background colour
		+ SOverlay::Slot()
		[
			SNew(SImage)
			.Image(&ColorFillBrush)
		]
		// Layer 1: background image
		+ SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SNew(SScaleBox)
			.Stretch(EStretch::ScaleToFit)
			.StretchDirection(EStretchDirection::Both)
			[
				SNew(SImage)
				.Image(&BackgroundBrush)
			]
		];

	// Layers 2+: material layers, under the throbber and text so those stay readable.
	if (!bContrast && !bReduceMotion)
	{
		AddMaterialLayers(RootOverlay, InArgs._LayerMaterials, Profile);
	}

	if (bShowCircularThrobber)
	{
		RootOverlay->AddSlot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Bottom)
			.Padding(FMargin(ThrobberOffset.X, 0.0f, 0.0f, FMath::Max(0.0f, -ThrobberOffset.Y)))
			[
				SNew(SCircularThrobber)
				.NumPieces(PieceCount)
				.Period(Period)
				.Radius(Radius)
			];
	}

	const bool bShowLoadingText = Settings && Settings->bShowLoadingText && !Settings->LoadingText.IsEmptyOrWhitespace();
	const bool bShowLoadingTip = (!Settings || Settings->bShowLoadingTip) && !InArgs._LoadingTip.IsEmptyOrWhitespace();

	const bool bShowProgress = !InArgs._ProgressText.IsEmptyOrWhitespace();
	if (bShowLoadingText || bShowLoadingTip || bShowProgress)
	{
		const FName Typeface = Settings ? Settings->LoadingTipFontTypeface : FName(TEXT("Regular"));
		const FVector2D ShadowOffset = Settings ? Settings->LoadingTipShadowOffset : FVector2D(1.0f, 1.0f);
		const FLinearColor ShadowColor = Settings ? Settings->LoadingTipShadowColor : FLinearColor(0.0f, 0.0f, 0.0f, 0.75f);

		const TSoftObjectPtr<UFont> Font = Profile && !Profile->LoadingTipFont.IsNull()
			? Profile->LoadingTipFont : (Settings ? Settings->LoadingTipFont : TSoftObjectPtr<UFont>());
		TextFont.Reset(bFast ? EFAssets::TryResolve(Font) : EFAssets::Resolve(Font, TEXT("SEFLoadingScreenWidget")));
		if (!bFast && !TextFont.IsValid() && !Font.IsNull())
		{
			UE_LOG(LogEFLoadingScreenWidget, Warning, TEXT("Loading screen: font '%s' failed to load; using the default Slate font."),
				*Font.ToString());
		}

		// Stacked in one box so a tip that wraps onto extra lines pushes the loading text up instead of overlapping it.
		TSharedRef<SVerticalBox> TextStack = SNew(SVerticalBox);
		const float WrapWidth = Settings && Settings->LoadingTipWrapWidth > 0.f ? Settings->LoadingTipWrapWidth : 1200.f;
		if (bShowProgress)
		{
			TextStack->AddSlot().AutoHeight().HAlign(HAlign_Center)
			[
				SAssignNew(ProgressLabel, STextBlock)
				.Text(InArgs._ProgressText)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 20))
				.ColorAndOpacity(FLinearColor::White)
				.ShadowColorAndOpacity(FLinearColor::Black)
				.ShadowOffset(FVector2D(1, 1))
				.Justification(ETextJustify::Center)
				.WrapTextAt(WrapWidth)
			];
		}

		if (bShowLoadingText)
		{
			const float TextFontSize = static_cast<float>(Settings->LoadingTextFontSize);
			const float Spacing = bShowLoadingTip ? FMath::Max(0.0f, Settings->LoadingTextSpacing) : 0.0f;

			TextStack->AddSlot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 0.0f, Spacing))
				[
					SNew(STextBlock)
					.Text(Settings->LoadingText)
					.Font(TextFont.IsValid()
						? FSlateFontInfo(TextFont.Get(), TextFontSize, Typeface)
						: FCoreStyle::GetDefaultFontStyle("Regular", TextFontSize))
					.ColorAndOpacity(FSlateColor(bContrast ? FLinearColor::White : Settings->LoadingTextColor))
					.WrapTextAt(WrapWidth)
					.ShadowOffset(ShadowOffset)
					.ShadowColorAndOpacity(ShadowColor)
					.Justification(ETextJustify::Center)
				];
		}

		if (bShowLoadingTip)
		{
			const float TipFontSize = Settings ? static_cast<float>(Settings->LoadingTipFontSize) : 20.0f;
			const FLinearColor TipColor = bContrast ? FLinearColor::White
				: (Settings ? Settings->LoadingTipColor : FLinearColor(0.85f, 0.80f, 0.68f, 1.0f));
			const float TipWrapWidth = Settings ? Settings->LoadingTipWrapWidth : 1200.0f;

			TextStack->AddSlot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				[
					SNew(STextBlock)
					.Text(InArgs._LoadingTip)
					.Font(TextFont.IsValid()
						? FSlateFontInfo(TextFont.Get(), TipFontSize, Typeface)
						: FCoreStyle::GetDefaultFontStyle("Regular", TipFontSize))
					.ColorAndOpacity(FSlateColor(TipColor))
					.ShadowOffset(ShadowOffset)
					.ShadowColorAndOpacity(ShadowColor)
					.Justification(ETextJustify::Center)
					.WrapTextAt(FMath::Max(0.0f, TipWrapWidth))
				];
		}

		const FVector2D StackOffset = Settings ? Settings->LoadingTipOffset : FVector2D(0.0f, -32.0f);

		RootOverlay->AddSlot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Bottom)
			.Padding(FMargin(StackOffset.X, 0.0f, 0.0f, FMath::Max(0.0f, -StackOffset.Y)))
			[
				SNew(SScaleBox)
				.Stretch(EStretch::ScaleToFit)
				.StretchDirection(EStretchDirection::DownOnly)
				[
					TextStack
				]
			];
	}

	ChildSlot
	[
		RootOverlay
	];
}

void SEFLoadingScreenWidget::SetProgressText(const FText& Text)
{
	if (ProgressLabel)
	{
		ProgressLabel->SetText(Text);
	}
}

void SEFLoadingScreenWidget::AddMaterialLayers(const TSharedRef<SOverlay>& Overlay, const TArray<UMaterialInterface*>& Materials,
	const UEFLoadingTransitionProfile* Profile)
{
	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	if (!Settings)
	{
		return;
	}

	// The subsystem builds one entry per settings row; a shorter list means the settings were
	// edited after this session's materials were loaded, and the rows past it wait for the next one.
	const TArray<FEFLoadingScreenMaterialLayer>& Rows = Profile && !Profile->MaterialLayers.IsEmpty()
		? Profile->MaterialLayers : Settings->MaterialLayers;
	const int32 LayerCount = FMath::Min(Rows.Num(), Materials.Num());
	for (int32 LayerIndex = 0; LayerIndex < LayerCount; ++LayerIndex)
	{
		UMaterialInterface* Material = Materials[LayerIndex];
		if (!Material)
		{
			continue;
		}

		const FEFLoadingScreenMaterialLayer& Layer = Rows[LayerIndex];
		const FVector2D LayerSize(FMath::Max(1.0, Layer.Size.X), FMath::Max(1.0, Layer.Size.Y));

		LayerMaterials.Emplace(Material);

		FSlateBrush& Brush = *LayerBrushes.Add_GetRef(MakeUnique<FSlateBrush>());
		Brush.DrawAs = ESlateBrushDrawType::Image;
		Brush.SetResourceObject(Material);
		Brush.ImageSize = LayerSize;
		Brush.TintColor = FSlateColor(Layer.Tint);

		Overlay->AddSlot()
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Fill)
			[
				SNew(SScaleBox)
				.Stretch(Layer.Stretch.GetValue())
				.StretchDirection(EStretchDirection::Both)
				.HAlign(Layer.HorizontalAlignment.GetValue())
				.VAlign(Layer.VerticalAlignment.GetValue())
				// A render transform moves the drawn layer without changing how it is laid out, so
				// Offset means the same thing whatever the alignment is.
				.RenderTransform(FSlateRenderTransform(FVector2f(Layer.Offset)))
				[
					SNew(SBox)
					.WidthOverride(LayerSize.X)
					.HeightOverride(LayerSize.Y)
					[
						SNew(SImage)
						.Image(&Brush)
					]
				]
			];
	}
}
