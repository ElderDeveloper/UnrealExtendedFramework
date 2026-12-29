// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#if WITH_EDITOR
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Localization/Review/EELocReviewStore.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"

namespace EELocSlate
{
	inline FLinearColor Color(uint8 R, uint8 G, uint8 B) { return FLinearColor::FromSRGBColor(FColor(R,G,B)); }
	inline const FLinearColor CanvasColor = Color(21,24,28);
	inline const FLinearColor PanelColor = Color(28,31,37);
	inline const FLinearColor BarColor = Color(33,37,44);
	inline const FLinearColor Muted = Color(164,178,198);
	inline const FLinearColor Accent = Color(139,193,255);
	inline const FLinearColor Positive = Color(96,222,185);
	inline const FLinearColor Warning = Color(242,187,105);
	inline const FLinearColor Negative = Color(255,134,140);

	inline FText CultureLabel(const FString& Code)
	{
		if (!Code.IsEmpty())
			if (const auto Culture = FInternationalization::Get().GetCulture(Code))
				return FText::FromString(Culture->GetDisplayName() + TEXT("  ·  ") + Code);
		return FText::FromString(Code);
	}

	inline FText ReviewName(EEELocReviewState State)
	{
		switch (State)
		{
		case EEELocReviewState::Draft: return NSLOCTEXT("EELocReview", "Draft", "Draft");
		case EEELocReviewState::MachineDraft: return NSLOCTEXT("EELocReview", "Machine", "Machine draft");
		case EEELocReviewState::HumanReviewed: return NSLOCTEXT("EELocReview", "Approved", "Approved");
		case EEELocReviewState::Locked: return NSLOCTEXT("EELocReview", "Locked", "Locked");
		case EEELocReviewState::NeedsContext: return NSLOCTEXT("EELocReview", "Context", "Needs context");
		case EEELocReviewState::NeedsNativeRewrite: return NSLOCTEXT("EELocReview", "Rewrite", "Rewrite source");
		default: return NSLOCTEXT("EELocReview", "Unreviewed", "Unreviewed");
		}
	}

	inline TSharedRef<SWidget> Surface(const FLinearColor& Tint, FMargin Padding, TSharedRef<SWidget> Contents)
	{
		return SNew(SBorder).BorderImage(FAppStyle::GetBrush("WhiteBrush")).BorderBackgroundColor(Tint)
			.Padding(Padding)[Contents];
	}

	inline TSharedRef<STextBlock> Caption(const FText& Text, FLinearColor Tint = Muted)
	{
		return SNew(STextBlock).Text(Text).ColorAndOpacity(Tint).Font(FAppStyle::GetFontStyle("SmallFontBold"));
	}

	inline TSharedRef<SButton> Action(const FText& Label, TFunction<void()> Callback, bool bPrimary = false)
	{
		return SNew(SButton).Text(Label)
			.ButtonStyle(FAppStyle::Get(), bPrimary ? "PrimaryButton" : "SimpleButton")
			.ContentPadding(FMargin(8,5)).HAlign(HAlign_Center)
			.OnClicked_Lambda([Callback = MoveTemp(Callback)](){ Callback(); return FReply::Handled(); });
	}
}
#endif
