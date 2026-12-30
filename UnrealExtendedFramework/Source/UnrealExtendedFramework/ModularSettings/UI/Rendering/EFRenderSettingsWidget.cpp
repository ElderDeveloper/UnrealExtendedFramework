// Copyright Moon Punch Games. All Rights Reserved.

#include "EFRenderSettingsWidget.h"

#include "Components/Button.h"
#include "Components/ComboBoxString.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/Rendering/EFRenderMath.h"

#define LOCTEXT_NAMESPACE "EFRenderSettingsWidget"

namespace EFRenderWidget
{
	static bool CanSelect(const UEFModularSettingsMultiSelect* Row, const FString& Value)
	{
		if (!Row || !Row->IsVisibleOnThisDevice() || Row->HasUnappliedChange()) return false;
		const int32 Index = Row->Values.Find(Value);
		return Row->IsIndexOffered(Index) && !Row->IsIndexLocked(Index) &&
			(Row->IsEditableOnThisDevice() || Row->GetValueAsString() == Value);
	}

	static FText Size(FIntPoint Value)
	{
		return FText::FromString(FString::Printf(TEXT("%d × %d"), Value.X, Value.Y));
	}

	static FText Describe(const FEFRenderStatus& Status, bool bOwned, bool bRejected)
	{
		if (Status.bPreviewActive && !bOwned) return LOCTEXT("Busy", "Another menu is previewing a change.");
		if (!Status.Notice.IsEmpty()) return Status.Notice;
		if (bRejected) return LOCTEXT("Rejected", "Could not apply this choice. Check device limits and pending graphics changes.");
		if (!EFRenderMath::IsValidSize(Status.OutputSize)) return LOCTEXT("NoOutput", "Waiting for a game viewport.");
		if (!EFRenderMath::IsValidSize(Status.EstimatedRenderSize))
			return FText::Format(LOCTEXT("Output", "Output {0}"), Size(Status.OutputSize));
		return FText::Format(LOCTEXT("Estimate", "Output {0}  ·  Estimated scene {1}"),
			Size(Status.OutputSize), Size(Status.EstimatedRenderSize));
	}
}

FString UEFRenderSettingsWidget::FChoice::Label(FIntPoint Output) const
{
	using EFRenderWidget::Size;
	if (EFRenderMath::IsValidSize(NativeOutput))
	{
		return FText::Format(NativeOutput == Output ?
			LOCTEXT("CurrentOutput", "{0}  ·  Native output (current)") :
			LOCTEXT("NativeOutput", "{0}  ·  Native output"), Size(NativeOutput)).ToString();
	}
	const float Percent = EFRenderMath::SupersamplingPercentage(FName(*Preset));
	return FText::Format(LOCTEXT("RenderTarget", "{0}  ·  Render target  ·  {1}"),
		Size(EFRenderMath::ScaledSize(Output, Percent)), FText::AsPercent(Percent / 100.f)).ToString();
}

TArray<UEFRenderSettingsWidget::FChoice> UEFRenderSettingsWidget::AvailableChoices(bool bReady, bool bRefreshOutputs, bool& bVisible)
{
	using EFRenderWidget::CanSelect;
	TArray<FChoice> Result;
	auto* Game = bReady && GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	const auto* Owner = Game ? Game->GetSubsystem<UEFModularSettingsSubsystem>() : nullptr;
	const auto* Mode = Owner ? Cast<UEFRenderingModeSetting>(Owner->GetLocalSettingByTag(GetDefault<UEFRenderingModeSetting>()->SettingTag)) : nullptr;
	bVisible = Mode && Mode->IsVisibleOnThisDevice();
	if (CanSelect(Mode, TEXT("Native")))
	{
		if (bRefreshOutputs)
		{
			// Display enumeration is much more expensive than refreshing the countdown.
			NativeOutputs.Reset();
			for (const FIntPoint Output : UEFRenderSettingsLibrary::GetNativeResolutions(this))
			{
				if (EFRenderMath::IsValidSize(Output)) NativeOutputs.AddUnique(FChoice{Output, FString()});
			}
			NextNativeRefresh = FPlatformTime::Seconds() + 3.0;
		}
		Result = NativeOutputs;
	}
	else
	{
		NativeOutputs.Reset();
		NextNativeRefresh = 0.0;
	}

	// The viewport can still supersample when the display has no selectable output modes.
	if (!CanSelect(Mode, TEXT("Supersampling"))) return Result;
	const auto* Presets = Cast<UEFSupersamplingSetting>(Owner->GetLocalSettingByTag(GetDefault<UEFSupersamplingSetting>()->SettingTag));
	for (int32 Index = UE_ARRAY_COUNT(EFRenderMath::Presets) - 1; Index >= 0; --Index)
	{
		const TCHAR* Name = EFRenderMath::Presets[Index].Name;
		if (CanSelect(Presets, Name)) Result.Add(FChoice{FIntPoint::ZeroValue, Name});
	}
	return Result;
}

void UEFRenderSettingsWidget::FControlState::Show(UWidget* Control, bool bVisible, bool bEnabled)
{
	if (!Control) return;
	if (!bVisible && Control->GetVisibility() != ESlateVisibility::Collapsed)
	{
		PreviousVisibility = Control->GetVisibility();
		Control->SetVisibility(ESlateVisibility::Collapsed);
	}
	else if (bVisible && PreviousVisibility.IsSet())
	{
		if (Control->GetVisibility() == ESlateVisibility::Collapsed)
			Control->SetVisibility(PreviousVisibility.GetValue());
		PreviousVisibility.Reset();
	}
	if (!bEnabled && Control->GetIsEnabled())
	{
		bDisabledHere = true;
		Control->SetIsEnabled(false);
	}
	else if (bEnabled && bDisabledHere)
	{
		bDisabledHere = false;
		Control->SetIsEnabled(true);
	}
}

void UEFRenderSettingsWidget::NativeConstruct()
{
	bOpen = true;
	bRejected = false;
	Super::NativeConstruct();
	if (!bOpen) return;
	if (RenderSize)
	{
		RenderSize->OnOpening.AddUniqueDynamic(this, &ThisClass::RefreshNativeOptions);
		RenderSize->OnSelectionChanged.AddUniqueDynamic(this, &ThisClass::SelectionChanged);
	}
	if (PreviewButton) PreviewButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ClickPreview);
	if (ConfirmButton) ConfirmButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ClickConfirm);
	if (CancelButton) CancelButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ClickCancel);
	// The confirmation deadline uses real time even while the pause menu is open.
	if (!RefreshHandle.IsValid())
		RefreshHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickStatus), 0.2f);
	Refresh();
}

void UEFRenderSettingsWidget::NativeDestruct()
{
	bOpen = false;
	if (RefreshHandle.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(RefreshHandle);
	RefreshHandle.Reset();
	if (RenderSize)
	{
		RenderSize->OnOpening.RemoveDynamic(this, &ThisClass::RefreshNativeOptions);
		RenderSize->OnSelectionChanged.RemoveDynamic(this, &ThisClass::SelectionChanged);
	}
	if (PreviewButton) PreviewButton->OnClicked.RemoveDynamic(this, &ThisClass::ClickPreview);
	if (ConfirmButton) ConfirmButton->OnClicked.RemoveDynamic(this, &ThisClass::ClickConfirm);
	if (CancelButton) CancelButton->OnClicked.RemoveDynamic(this, &ThisClass::ClickCancel);
	if (OwnsPreview()) UEFRenderSettingsLibrary::CancelRenderPreview(this);
	OwnedPreviewId = 0;
	PreviewWorld.Reset();
	Choices.Reset();
	NativeOutputs.Reset();
	NextNativeRefresh = 0.0;
	ChoiceOutput = FIntPoint::ZeroValue;
	SizeState.Show(RenderSize.Get(), true, true);
	PreviewState.Show(PreviewButton.Get(), true, true);
	ConfirmState.Show(ConfirmButton.Get(), true, true);
	CancelState.Show(CancelButton.Get(), true, true);
	Super::NativeDestruct();
}

bool UEFRenderSettingsWidget::MatchesPreview(const FEFRenderStatus& Status) const
{
	return Status.bPreviewActive && OwnedPreviewId != 0 && Status.PreviewId == OwnedPreviewId &&
		PreviewWorld.IsValid() && PreviewWorld.Get() == GetWorld();
}

bool UEFRenderSettingsWidget::OwnsPreview() const
{
	return OwnedPreviewId != 0 && PreviewWorld.IsValid() && PreviewWorld.Get() == GetWorld() &&
		MatchesPreview(UEFRenderSettingsLibrary::GetRenderStatus(this));
}

void UEFRenderSettingsWidget::RefreshNativeOptions()
{
	NextNativeRefresh = 0.0;
	Refresh();
}

void UEFRenderSettingsWidget::SelectionChanged(FString, ESelectInfo::Type)
{
	if (!bOpen || bRefreshing || bChanging) return;
	bRejected = false;
	Refresh();
}

bool UEFRenderSettingsWidget::PreviewSelection()
{
	if (!RenderSize || !bOpen || bRefreshing || bChanging) return false;
	const int32 Index = RenderSize->GetSelectedIndex();
	if (!Choices.IsValidIndex(Index)) return false;
	const FChoice Selected = Choices[Index];
	const auto Status = UEFRenderSettingsLibrary::GetRenderStatus(this);
	if (Status.bPreviewActive) return false;
	// Re-enumerate on explicit native clicks. Do not reinterpret an index after a display or device-rule change.
	const bool bNative = EFRenderMath::IsValidSize(Selected.NativeOutput);
	bool bVisible = false;
	if (Status.OutputSize != ChoiceOutput || RenderSize->GetSelectedOption() != Selected.Label(ChoiceOutput) ||
		!AvailableChoices(Status.bManaged, bNative, bVisible).Contains(Selected))
	{
		Refresh();
		return false;
	}
	if (bNative)
	{
		return BeginPreview([this, Selected]
		{
			return UEFRenderSettingsLibrary::PreviewNativeResolution(this, Selected.NativeOutput, TimeoutSeconds);
		});
	}
	auto Request = UEFRenderSettingsLibrary::GetRenderRequest(this);
	Request.Mode = TEXT("Supersampling");
	Request.DisplayResolution = FIntPoint::ZeroValue;
	Request.Preset = Selected.Preset;
	return PreviewSettings(Request);
}

bool UEFRenderSettingsWidget::PreviewSettings(const FEFRenderRequest& Request)
{
	return BeginPreview([this, &Request]
	{
		return UEFRenderSettingsLibrary::PreviewRenderSettings(this, Request, TimeoutSeconds);
	});
}

bool UEFRenderSettingsWidget::BeginPreview(TFunctionRef<bool()> Start)
{
	if (!bOpen || bRefreshing || bChanging || !GetWorld()) return false;
	TGuardValue<bool> Guard(bChanging, true);
	if (UEFRenderSettingsLibrary::GetRenderStatus(this).bPreviewActive) return false;
	const TWeakObjectPtr<UWorld> StartingWorld(GetWorld());
	const bool bStarted = Start();
	if (bStarted)
	{
		if (!StartingWorld.IsValid() || StartingWorld.Get() != GetWorld()) return false;
		const auto Status = UEFRenderSettingsLibrary::GetRenderStatus(this);
		OwnedPreviewId = Status.PreviewId;
		PreviewWorld = StartingWorld;
		if (!bOpen && MatchesPreview(Status))
		{
			UEFRenderSettingsLibrary::CancelRenderPreview(this);
			OwnedPreviewId = 0;
			PreviewWorld.Reset();
			return false;
		}
	}
	bRejected = !bStarted;
	Refresh();
	return bStarted;
}

bool UEFRenderSettingsWidget::ConfirmPreview()
{
	if (!bOpen || bRefreshing || bChanging || !OwnsPreview()) return false;
	TGuardValue<bool> Guard(bChanging, true);
	const bool bKept = UEFRenderSettingsLibrary::ConfirmRenderPreview(this);
	bRejected = !bKept;
	Refresh();
	return bKept;
}

bool UEFRenderSettingsWidget::CancelPreview()
{
	if (!bOpen || bRefreshing || bChanging || !OwnsPreview()) return false;
	TGuardValue<bool> Guard(bChanging, true);
	const bool bCancelled = UEFRenderSettingsLibrary::CancelRenderPreview(this);
	bRejected = false;
	Refresh();
	return bCancelled;
}

bool UEFRenderSettingsWidget::TickStatus(float)
{
	if (bOpen && (OwnedPreviewId != 0 || IsVisible())) Refresh();
	return bOpen;
}

void UEFRenderSettingsWidget::RefreshChoices(const FEFRenderStatus& Status)
{
	if (!RenderSize) return;
	const bool bReady = Status.bManaged && EFRenderMath::IsValidSize(Status.OutputSize);
	bool bVisible = false;
	const bool bRefreshOutputs = !Status.bPreviewActive &&
		(ChoiceOutput != Status.OutputSize || FPlatformTime::Seconds() >= NextNativeRefresh);
	const auto ChoicesNow = AvailableChoices(bReady, bRefreshOutputs, bVisible);
	const auto Saved = UEFRenderSettingsLibrary::GetRenderRequest(this);
	FChoice Committed;
	if (Saved.Mode == TEXT("Supersampling")) Committed.Preset = Saved.Preset;
	else if (Saved.Mode == TEXT("Native")) Committed.NativeOutput = Status.OutputSize;
	bool bRebuild = ChoiceOutput != Status.OutputSize || ChoicesNow != Choices || LastCommittedChoice != Committed ||
		RenderSize->GetOptionCount() != Choices.Num();
	for (int32 Index = 0; !bRebuild && Index < Choices.Num(); ++Index)
		bRebuild = !RenderSize->GetOptionAtIndex(Index).Equals(Choices[Index].Label(ChoiceOutput), ESearchCase::CaseSensitive);
	if (bRebuild)
	{
		const int32 Selected = RenderSize->GetSelectedIndex();
		const FChoice Desired = LastCommittedChoice == Committed && Choices.IsValidIndex(Selected) ? Choices[Selected] : Committed;
		ChoiceOutput = Status.OutputSize;
		LastCommittedChoice = Committed;
		Choices = ChoicesNow;
		RenderSize->ClearOptions();
		if (!bOpen) return;
		// Clear the cached visible caption even if the next selection has the same text.
		RenderSize->AddOption(FString());
		RenderSize->SetSelectedIndex(0);
		RenderSize->RemoveOption(FString());
		if (!bOpen) return;
		for (const FChoice& Choice : Choices) RenderSize->AddOption(Choice.Label(ChoiceOutput));
		int32 Next = Choices.Find(Desired);
		if (Next == INDEX_NONE) Next = Choices.Find(Committed);
		if (Next != INDEX_NONE) RenderSize->SetSelectedIndex(Next);
	}
	const int32 Position = RenderSize->GetSelectedIndex();
	const bool bHasAlternative = !Choices.IsEmpty() && (Choices.Num() > 1 || Choices[0] != Committed);
	SizeState.Show(RenderSize.Get(), bVisible, !Status.bPreviewActive && bHasAlternative);
	PreviewState.Show(PreviewButton.Get(), bVisible, !Status.bPreviewActive && Choices.IsValidIndex(Position) && Choices[Position] != Committed);
}

void UEFRenderSettingsWidget::Refresh()
{
	if (!bOpen || bRefreshing) return;
	TGuardValue<bool> Guard(bRefreshing, true);
	const auto Status = UEFRenderSettingsLibrary::GetRenderStatus(this);
	const bool bOwned = MatchesPreview(Status);
	if (!bOwned && OwnedPreviewId != 0)
	{
		// Timeout and explicit cancellation restore the committed selection as well as the renderer.
		OwnedPreviewId = 0;
		PreviewWorld.Reset();
		Choices.Reset();
		NextNativeRefresh = 0.0;
	}
	RefreshChoices(Status);
	if (!bOpen) return;
	if (!RenderSize) PreviewState.Show(PreviewButton.Get(), true, false);
	ConfirmState.Show(ConfirmButton.Get(), true, bOwned && Status.PreviewSecondsRemaining > 0.f);
	CancelState.Show(CancelButton.Get(), true, bOwned);
	const FText Remaining = bOwned ? FText::Format(LOCTEXT("Countdown", "Reverting in {0} s"),
		FText::AsNumber(FMath::Max(0, FMath::CeilToInt(Status.PreviewSecondsRemaining)))) : FText::GetEmpty();
	if (CountdownText) CountdownText->SetText(Remaining);
	if (StatusText)
	{
		const FText Message = EFRenderWidget::Describe(Status, bOwned, bRejected);
		StatusText->SetText(bOwned && !CountdownText ?
			FText::Format(LOCTEXT("Status", "{0}  ·  {1}"), Message, Remaining) : Message);
	}
}

#undef LOCTEXT_NAMESPACE
