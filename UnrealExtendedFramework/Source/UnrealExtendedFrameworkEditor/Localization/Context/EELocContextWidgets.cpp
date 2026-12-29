// Copyright Moon Punch Games. All Rights Reserved.

#include "EELocContextWidgets.h"

#if WITH_EDITOR

#include "Assets/EFAssetLoading.h"
#include "Components/AudioComponent.h"
#include "Editor.h"
#include "EELocalizationContextProvider.h"
#include "Framework/Application/SlateApplication.h"
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/UI/EELocSlate.h"
#include "Sound/SoundBase.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "EELocContextWidgets"

namespace EELocContextWidgets
{
	bool ChooseUsage(const FEELocEntry& Entry, const TSharedRef<SWidget>& Parent)
	{
		auto& Registry = FEELocContextProviderRegistry::Get();
		if (Entry.SourceLocations.Num() < 2) return Registry.OpenUsage(Entry);

		const TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(LOCTEXT("UsageTitle", "Open usage")).ClientSize(FVector2D(660, 360))
			.SupportsMinimize(false).SupportsMaximize(false);
		const TWeakPtr<SWindow> Weak = Window;
		const TSharedRef<SScrollBox> Choices = SNew(SScrollBox);
		const auto Choice = MakeShared<FString>();
		for (const FString& Location : Entry.SourceLocations)
		{
			Choices->AddSlot().Padding(8, 4)
			[
				SNew(SButton)
				.OnClicked_Lambda([Location, Choice, Weak]()
				{
					*Choice = Location;
					if (const auto Pinned = Weak.Pin()) Pinned->RequestDestroyWindow();
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Text(FText::FromString(Location)).AutoWrapText(true)
				]
			];
		}
		Window->SetContent(Choices);
		FSlateApplication::Get().AddModalWindow(Window, Parent);
		if (Choice->IsEmpty()) return true;
		FEELocEntry Selected = Entry;
		Selected.SourceLocation.Reset();
		Selected.AddSourceLocation(*Choice);
		return Registry.OpenUsage(Selected);
	}

	/** Asynchronous editor-only playback. Releasing the current inspector cancels its transport. */
	class SVoiceTransport final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SVoiceTransport) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FEELocContext& Context)
		{
			using namespace EELocSlate;
			Cues = Context.SubtitleCues;
			const auto Stack = SNew(SVerticalBox);
			Stack->AddSlot().AutoHeight().Padding(0, 10, 0, 4)
			[
				Caption(Context.bConfiguredOrder ? LOCTEXT("Configured", "VOICE · PROJECT ORDER") :
					LOCTEXT("RowOrder", "VOICE · ROW KEY ORDER"))
			];
			bool bAnyVoice = false;
			for (int32 Index = 0; Index < Cues.Num(); ++Index)
			{
				const FEELocSubtitleCue& Cue = Cues[Index];
				const bool bPlayable = Cue.Voice.IsValid();
				bAnyVoice |= bPlayable;
				const FText Role = Cue.Offset < 0 ? LOCTEXT("Previous", "Previous") :
					Cue.Offset > 0 ? LOCTEXT("Next", "Next") : LOCTEXT("Current", "Current");
				Stack->AddSlot().AutoHeight().Padding(0, 3)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
					[
						SNew(STextBlock).AutoWrapText(true)
						.ColorAndOpacity(Cue.Offset == 0 ? Accent : Muted)
						.Text(FText::Format(LOCTEXT("Line", "{0} · {1} · {2}\n{3}"), Role,
							FText::FromString(Cue.Row), FText::FromString(Cue.Speaker), FText::FromString(Cue.Text)))
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SButton).IsEnabled(bPlayable)
						.Text(bPlayable ? LOCTEXT("Play", "Play") : LOCTEXT("Silent", "No voice"))
						.OnClicked_Lambda([this, Index]() { return Start(Index, false); })
					]
				];
			}
			Stack->AddSlot().AutoHeight().Padding(0, 4)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton).IsEnabled(bAnyVoice).Text(LOCTEXT("AllCues", "Play in order"))
					.OnClicked_Lambda([this]() { return Start(0, true); })
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)
				[
					Action(LOCTEXT("Stop", "Stop"), [this]() { Stop(); })
				]
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[
					SNew(STextBlock).AutoWrapText(true).Text_Lambda([this]() { return Status; })
				]
			];
			ChildSlot[Stack];
		}

		virtual ~SVoiceTransport() override { Stop(); }

	private:
		TArray<FEELocSubtitleCue> Cues;
		TSharedPtr<FStreamableHandle> Handle;
		TWeakObjectPtr<UAudioComponent> Playing;
		TWeakObjectPtr<USoundBase> Sound;
		FText Status;
		int32 Current = INDEX_NONE;
		bool bContinue = false;
		bool bStarted = false;
		bool bTimer = false;

		void Stop()
		{
			if (UAudioComponent* Audio = Playing.Get())
			{
				// A different preview may already own the editor's shared audio component.
				if (Sound.IsValid() && Audio->GetSound() == Sound.Get()) Audio->Stop();
			}
			Playing.Reset();
			Sound.Reset();
			bStarted = false;
			if (Handle) Handle->CancelHandle();
			Handle.Reset();
			Current = INDEX_NONE;
			Status = FText::GetEmpty();
		}

		FReply Start(int32 Index, bool bInSequence)
		{
			Stop();
			bContinue = bInSequence;
			while (bContinue && Cues.IsValidIndex(Index) && !Cues[Index].Voice.IsValid()) ++Index;
			if (!Cues.IsValidIndex(Index)) return FReply::Handled();
			Current = Index;
			Handle = EFAssets::Preload({Cues[Current].Voice});
			Status = FText::FromString(Cues[Current].Row);
			if (!bTimer)
			{
				RegisterActiveTimer(0.05f, FWidgetActiveTimerDelegate::CreateSP(this, &SVoiceTransport::Poll));
				bTimer = true;
			}
			return FReply::Handled();
		}

		EActiveTimerReturnType Poll(double, float)
		{
			if (Cues.IsValidIndex(Current))
			{
				if (Handle && !Handle->HasLoadCompleted()) return EActiveTimerReturnType::Continue;
				if (bStarted)
				{
					UAudioComponent* Audio = Playing.Get();
					// The editor can clear or release the preview component on completion.
					// Hand control back immediately if a different preview took over.
					if (Audio && Audio->IsPlaying())
					{
						if (Audio->GetSound() == Sound.Get()) return EActiveTimerReturnType::Continue;
					}
					else if (bContinue)
					{
						Start(Current + 1, true);
						return EActiveTimerReturnType::Continue;
					}
					Stop();
				}
				else
				{
					USoundBase* Voice = Cast<USoundBase>(Cues[Current].Voice.ResolveObject());
					if (Voice && GEditor)
					{
						Sound = Voice;
						Playing = GEditor->PlayPreviewSound(Voice, nullptr);
						bStarted = Playing.IsValid();
						if (bStarted) return EActiveTimerReturnType::Continue;
					}
					Stop();
					Status = LOCTEXT("CannotPlay", "Voice unavailable");
				}
			}
			bTimer = false;
			return EActiveTimerReturnType::Stop;
		}
	};

	TSharedRef<SWidget> VoiceTransport(const FEELocContext& Context)
	{
		return SNew(SVoiceTransport, Context);
	}
}

#undef LOCTEXT_NAMESPACE

#endif
