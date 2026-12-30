// Copyright Moon Punch Games. All Rights Reserved.

#include "EFRenderSettingsWidget.h"

#include "Components/Button.h"
#include "Components/ComboBoxString.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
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

	static TArray<FString> AvailableChoices(UWorld* World, bool* bVisible = nullptr)
	{
		TArray<FString> Result;
		auto* Game = World ? World->GetGameInstance() : nullptr;
		const auto* Owner = Game ? Game->GetSubsystem<UEFModularSettingsSubsystem>() : nullptr;
		if (!Owner) return Result;
		const auto* Mode = Cast<UEFRenderingModeSetting>(Owner->GetLocalSettingByTag(GetDefault<UEFRenderingModeSetting>()->SettingTag));
		if (bVisible) *bVisible = Mode && Mode->IsVisibleOnThisDevice();
		if (CanSelect(Mode, TEXT("Native"))) Result.Add(TEXT("Native"));
		if (!CanSelect(Mode, TEXT("Supersampling"))) return Result;
		const auto* Presets = Cast<UEFSupersamplingSetting>(Owner->GetLocalSettingByTag(GetDefault<UEFSupersamplingSetting>()->SettingTag));
		for (int32 Index = UE_ARRAY_COUNT(EFRenderMath::Presets) - 1; Index >= 0; --Index)
		{
			const TCHAR* Name = EFRenderMath::Presets[Index].Name;
			if (CanSelect(Presets, Name)) Result.Add(Name);
		}
		return Result;
	}

	static FText Size(FIntPoint Value)
	{
		return FText::FromString(FString::Printf(TEXT("%d × %d"), Value.X, Value.Y));
	}

	static FString Label(const FString& Key, FIntPoint Output)
	{
		if (Key == TEXT("Native")) return FText::Format(LOCTEXT("Native", "{0}  ·  Native"), Size(Output)).ToString();
		const float Percent = EFRenderMath::SupersamplingPercentage(FName(*Key));
		return FText::Format(LOCTEXT("Preset", "{0}  ·  {1}"),
			Size(EFRenderMath::ScaledSize(Output, Percent)), FText::AsPercent(Percent / 100.f)).ToString();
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
	if (RenderSize) RenderSize->OnSelectionChanged.AddUniqueDynamic(this, &ThisClass::SelectionChanged);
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
	if (RenderSize) RenderSize->OnSelectionChanged.RemoveDynamic(this, &ThisClass::SelectionChanged);
	if (PreviewButton) PreviewButton->OnClicked.RemoveDynamic(this, &ThisClass::ClickPreview);
	if (ConfirmButton) ConfirmButton->OnClicked.RemoveDynamic(this, &ThisClass::ClickConfirm);
	if (CancelButton) CancelButton->OnClicked.RemoveDynamic(this, &ThisClass::ClickCancel);
	if (OwnsPreview()) UEFRenderSettingsLibrary::CancelRenderPreview(this);
	OwnedPreviewId = 0;
	PreviewWorld.Reset();
	Choices.Reset();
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
	// A resize or device rule can race a button click. Do not reinterpret the visible index.
	if (!Choices.IsValidIndex(Index) || UEFRenderSettingsLibrary::GetRenderStatus(this).OutputSize != ChoiceOutput ||
		RenderSize->GetSelectedOption() != EFRenderWidget::Label(Choices[Index], ChoiceOutput) ||
		!EFRenderWidget::AvailableChoices(GetWorld()).Contains(Choices[Index]))
	{
		Refresh();
		return false;
	}

	auto Request = UEFRenderSettingsLibrary::GetRenderRequest(this);
	const FString& Key = Choices[Index];
	Request.Mode = Key == TEXT("Native") ? TEXT("Native") : TEXT("Supersampling");
	if (Request.Mode == TEXT("Supersampling")) Request.Preset = Key;
	return PreviewSettings(Request);
}

bool UEFRenderSettingsWidget::PreviewSettings(const FEFRenderRequest& Request)
{
	if (!bOpen || bRefreshing || bChanging || !GetWorld()) return false;
	TGuardValue<bool> Guard(bChanging, true);
	if (UEFRenderSettingsLibrary::GetRenderStatus(this).bPreviewActive) return false;
	const TWeakObjectPtr<UWorld> StartingWorld(GetWorld());
	const bool bStarted = UEFRenderSettingsLibrary::PreviewRenderSettings(this, Request, TimeoutSeconds);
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
	const auto ChoicesNow = EFRenderWidget::AvailableChoices(bReady ? GetWorld() : nullptr, &bVisible);
	const auto Saved = UEFRenderSettingsLibrary::GetRenderRequest(this);
	const FString Committed = Saved.Mode == TEXT("Supersampling") ? Saved.Preset : Saved.Mode;
	bool bRebuild = ChoiceOutput != Status.OutputSize || ChoicesNow != Choices || LastCommittedChoice != Committed ||
		RenderSize->GetOptionCount() != Choices.Num();
	for (int32 Index = 0; !bRebuild && Index < Choices.Num(); ++Index)
		bRebuild = !RenderSize->GetOptionAtIndex(Index).Equals(EFRenderWidget::Label(Choices[Index], ChoiceOutput), ESearchCase::CaseSensitive);
	if (bRebuild)
	{
		const int32 Selected = RenderSize->GetSelectedIndex();
		const FString Desired = LastCommittedChoice == Committed && Choices.IsValidIndex(Selected) ? Choices[Selected] : Committed;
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
		for (const FString& Choice : Choices) RenderSize->AddOption(EFRenderWidget::Label(Choice, ChoiceOutput));
		const int32 Next = Choices.Find(Desired);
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
