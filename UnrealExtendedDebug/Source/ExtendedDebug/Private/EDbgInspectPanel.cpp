// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDbgInspectPanel.h"

#if EXTENDED_DEBUG_ENABLED
#include "EDbgInspect.h"
#include "EDbgSubsystem.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "ExtendedDebugInspect"

TSharedRef<SWidget> MakeEDbgInspectPanel(UEDbgSubsystem* Debug)
{
	const TWeakObjectPtr<UEDbgSubsystem> Weak(Debug);
	const TWeakPtr<FEDbgInspect> Tools = Debug ? Debug->GetInspector() : TSharedPtr<FEDbgInspect>();
	const auto Feedback = SNew(STextBlock).AutoWrapText(true);
	auto Button = [Tools, Weak, Feedback](const FText& Label, TFunction<bool(FEDbgInspect&, UEDbgSubsystem*)> Action)
	{
		return SNew(SButton).Text(Label)
			.OnClicked_Lambda([Tools, Weak, Feedback, Action]()
			{
				const auto Inspector = Tools.Pin();
				if (Inspector && Weak.IsValid())
				{
					Feedback->SetText(Action(*Inspector, Weak.Get()) ? FText::GetEmpty()
						: LOCTEXT("NotReady", "Action unavailable. Check the selection, capture settings and file access."));
				}
				return FReply::Handled();
			});
	};
	return SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(0, 4)
		[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[Button(LOCTEXT("Next", "Next actor"),
				[](FEDbgInspect& I, UEDbgSubsystem* D) { return I.NextActor(D); })]
			+ SHorizontalBox::Slot().AutoWidth()[Button(LOCTEXT("Clear", "Clear actor"),
				[](FEDbgInspect& I, UEDbgSubsystem*) { I.ClearActor(); return true; })]]
		+ SScrollBox::Slot().Padding(0, 8)
		[SNew(STextBlock).AutoWrapText(true).Text_Lambda([Tools]()
			{
				const auto Inspector = Tools.Pin();
				return Inspector ? FText::FromString(Inspector->GetVisualStatus()) : FText::GetEmpty();
			})]
		+ SScrollBox::Slot()
		[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[Button(LOCTEXT("Capture", "Capture"),
				[](FEDbgInspect& I, UEDbgSubsystem* D) { return I.RequestVisual(D); })]
			+ SHorizontalBox::Slot().AutoWidth()[Button(LOCTEXT("Review", "Save & review locally"),
				[](FEDbgInspect& I, UEDbgSubsystem*) { return I.OpenReview(); })]
			+ SHorizontalBox::Slot().AutoWidth()[Button(LOCTEXT("Accept", "Accept for session"),
				[](FEDbgInspect& I, UEDbgSubsystem*) { return I.AcceptReviewedImage(); })]]
		+ SScrollBox::Slot()[Feedback]
		+ SScrollBox::Slot().Padding(0, 12)
		[SNew(STextBlock).AutoWrapText(true).Text_Lambda([Tools]()
			{
				const auto Inspector = Tools.Pin();
				return Inspector ? FText::FromString(Inspector->Describe()) : FText::GetEmpty();
			})];
}

#undef LOCTEXT_NAMESPACE
#endif
