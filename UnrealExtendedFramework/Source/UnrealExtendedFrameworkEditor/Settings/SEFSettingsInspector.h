// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class UGameInstance;
class ULocalPlayer;
class STextBlock;

namespace EFSettingsInspector
{
	struct FRecord;
	using FItem = TSharedPtr<FRecord>;
}

/** PIE reader. A snapshot owns text only, so the tab can stay open during travel and PIE teardown. */
class SEFSettingsInspector final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEFSettingsInspector) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	virtual void Tick(const FGeometry& Geometry, double CurrentTime, float DeltaTime) override;

private:
	using FItem = EFSettingsInspector::FItem;
	TSharedRef<SWidget> TargetMenu();
	void SelectTarget(TWeakObjectPtr<UGameInstance> Game, TWeakObjectPtr<ULocalPlayer> Player);
	TSharedRef<ITableRow> MakeRow(FItem Record, const TSharedRef<STableViewBase>& Owner);
	void Refresh();
	void Filter();
	void SelectRow(FItem Row, ESelectInfo::Type How);

	TWeakObjectPtr<UGameInstance> SelectedGame;
	TWeakObjectPtr<ULocalPlayer> SelectedPlayer;
	double NextUpdate = 0;
	bool bPendingOnly = false;
	FString Search;
	TArray<FItem> Snapshot;
	TArray<FItem> VisibleRows;
	TSharedPtr<SListView<FItem>> List;
	TSharedPtr<STextBlock> GameLabel, Profile, Preview, Count, Details, Empty;
};
