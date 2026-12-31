// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class UGameInstance;
class SComboButton;
class SScrollBox;
class STextBlock;
struct FEFRenderStatus;

/** Samples a PIE game's status without touching its settings or holding a world across travel. */
class SEFRenderInspector final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEFRenderInspector) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	virtual void Tick(const FGeometry& Geometry, double CurrentTime, float DeltaTime) override;

private:
	TSharedRef<SWidget> GameMenu();
	void SelectGame(TWeakObjectPtr<UGameInstance> Game);
	void Refresh();
	void Present(const FEFRenderStatus& Status);

	TWeakObjectPtr<UGameInstance> SelectedGame;
	double NextUpdate = 0.0;
	TSharedPtr<SComboButton> GamePicker;
	TSharedPtr<SScrollBox> Details;
	TSharedPtr<STextBlock> GameLabel;
	TSharedPtr<STextBlock> Preview;
	TSharedPtr<STextBlock> Notice;
	TSharedPtr<STextBlock> Measurement;
	TSharedPtr<STextBlock> MeasuredCost;
	TSharedPtr<STextBlock> OverrideHint;
	TSharedPtr<STextBlock> Estimate;
	TSharedPtr<STextBlock> EstimatedCost;
	TSharedPtr<STextBlock> ActiveOutput;
	TSharedPtr<STextBlock> Requested;
	TSharedPtr<STextBlock> Effective;
	TSharedPtr<STextBlock> AntiAliasing;
	TSharedPtr<STextBlock> Scale;
	TSharedPtr<STextBlock> Dynamic;
	TSharedPtr<STextBlock> Recommendation;
};
