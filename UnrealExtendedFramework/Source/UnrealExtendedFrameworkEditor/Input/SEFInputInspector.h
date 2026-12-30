// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "InputActionValue.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class UInputModifier;
class ULocalPlayer;

/** Read-only PIE observer. All game objects referenced across frames are weak. */
class SEFInputInspector final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEFInputInspector) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	virtual ~SEFInputInspector() override;
	virtual void Tick(const FGeometry& Geometry, double CurrentTime, float DeltaTime) override;

private:
	struct FRow;
	using FItem = TSharedPtr<FRow>;
	struct FSample
	{
		FInputActionValue Raw;
		FInputActionValue Modified;
		double ReceivedAt = 0;
	};

	TSharedRef<SWidget> PlayerMenu();
	void ChoosePlayer(TWeakObjectPtr<ULocalPlayer> NewPlayer);
	void Capture(const ULocalPlayer* Player, const UInputModifier* Modifier,
		const FInputActionValue& Raw, const FInputActionValue& Modified);
	void Listen(bool bEnable);
	FReply TogglePaused();
	void UpdateSnapshot();
	void FilterRows();
	TSharedRef<ITableRow> MakeRow(FItem Row, const TSharedRef<STableViewBase>& Owner);

	TWeakObjectPtr<ULocalPlayer> Selected;
	TMap<TWeakObjectPtr<const UInputModifier>, FSample> Samples;
	FDelegateHandle SampleHandle;
	bool bPaused = false;
	double NextUpdate = 0;
	FText PlayerLabel;
	FText Summary;
	FString Search;
	TArray<FItem> Snapshot;
	TArray<FItem> VisibleRows;
	TSharedPtr<SListView<FItem>> List;
};
