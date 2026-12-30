// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Containers/Ticker.h"
#include "ModularSettings/Rendering/EFRenderSettings.h"
#include "EFRenderSettingsWidget.generated.h"

class UButton;
class UComboBoxString;
class UTextBlock;

/**
 * Optional controls for a game's graphics menu. RenderSize selects native output or a
 * supersampling preset. Selecting an entry only changes this widget's pending choice.
 * A custom menu can build a complete request from GetRenderRequest and call PreviewSettings.
 */
UCLASS(Blueprintable)
class UNREALEXTENDEDFRAMEWORK_API UEFRenderSettingsWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="Settings|Rendering")
	bool PreviewSelection();

	UFUNCTION(BlueprintCallable, Category="Settings|Rendering")
	bool PreviewSettings(const FEFRenderRequest& Request);

	UFUNCTION(BlueprintPure, Category="Settings|Rendering")
	bool OwnsPreview() const;

	UFUNCTION(BlueprintCallable, Category="Settings|Rendering")
	bool ConfirmPreview();

	UFUNCTION(BlueprintCallable, Category="Settings|Rendering")
	bool CancelPreview();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Rendering", meta=(ClampMin="5", ClampMax="60"))
	float TimeoutSeconds = 15.f;

	UPROPERTY(BlueprintReadOnly, Category="Settings|Rendering", meta=(BindWidgetOptional))
	TObjectPtr<UComboBoxString> RenderSize;

	UPROPERTY(BlueprintReadOnly, Category="Settings|Rendering", meta=(BindWidgetOptional))
	TObjectPtr<UButton> PreviewButton;

	UPROPERTY(BlueprintReadOnly, Category="Settings|Rendering", meta=(BindWidgetOptional))
	TObjectPtr<UButton> ConfirmButton;

	UPROPERTY(BlueprintReadOnly, Category="Settings|Rendering", meta=(BindWidgetOptional))
	TObjectPtr<UButton> CancelButton;

	UPROPERTY(BlueprintReadOnly, Category="Settings|Rendering", meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY(BlueprintReadOnly, Category="Settings|Rendering", meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> CountdownText;

private:
	UFUNCTION() void SelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType);
	UFUNCTION() void ClickPreview() { PreviewSelection(); }
	UFUNCTION() void ClickConfirm() { ConfirmPreview(); }
	UFUNCTION() void ClickCancel() { CancelPreview(); }

	bool TickStatus(float DeltaSeconds);
	void Refresh();
	void RefreshChoices(const FEFRenderStatus& Status);
	bool MatchesPreview(const FEFRenderStatus& Status) const;

	// As in the generic settings row, undo only visibility and enable changes made here.
	struct FControlState
	{
		void Show(UWidget* Control, bool bVisible, bool bEnabled);
		TOptional<ESlateVisibility> PreviousVisibility;
		bool bDisabledHere = false;
	};
	FControlState SizeState, PreviewState, ConfirmState, CancelState;
	FTSTicker::FDelegateHandle RefreshHandle;
	TWeakObjectPtr<UWorld> PreviewWorld;
	int32 OwnedPreviewId = 0;
	TArray<FString> Choices;
	FIntPoint ChoiceOutput = FIntPoint::ZeroValue;
	FString LastCommittedChoice;
	bool bOpen = false;
	bool bRefreshing = false;
	bool bChanging = false;
	bool bRejected = false;
};
