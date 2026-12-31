// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Toolkits/AssetEditorToolkit.h"
#include "UObject/StrongObjectPtr.h"

class FEAnimToolkit : public FAssetEditorToolkit
{
public:
	void Open(const FAssetOpenArgs& Args, UObject* Asset);
	virtual FName GetToolkitFName() const override { return TEXT("ExtendedAnimationEditor"); }
	virtual FText GetBaseToolkitName() const override { return NSLOCTEXT("EAnim", "Editor", "Extended Animation"); }
	virtual FString GetWorldCentricTabPrefix() const override { return TEXT("Extended Animation"); }
	virtual FLinearColor GetWorldCentricTabColorScale() const override { return FLinearColor(.04f,.5f,.43f); }
	virtual void RegisterTabSpawners(const TSharedRef<FTabManager>& Manager) override;
	virtual void UnregisterTabSpawners(const TSharedRef<FTabManager>& Manager) override;
	virtual void SaveAsset_Execute() override;
	virtual void SaveAssetAs_Execute() override;
	virtual void OnAssetsSaved(const TArray<UObject*>& Objects) override;
	void Restore();
	void Diff();
private:
	TSharedRef<SDockTab> Spawn(const FSpawnTabArgs& Args);
	void Snapshot(UObject* Asset);
	FDateTime LastWrite;
	TStrongObjectPtr<UObject> Baseline;
};

namespace EAnimEditor
{
	void CommitFocusedField();
	TSharedRef<SWidget> SelectionDetails(UObject* Asset, FName List, FName Id);
	bool RestoreSnapshot(UObject* Asset, const UObject* Snapshot);
	FDateTime AssetRevision(UObject* Asset);
	TSharedRef<SWidget> Workspace(UObject* Asset, TWeakPtr<FEAnimToolkit> Toolkit);
	TSharedRef<SWidget> ValidationView();
	TSharedRef<SDockTab> ValidationTab(const FSpawnTabArgs& Args);
	inline const FName ValidationId(TEXT("ExtendedAnimation.Validation"));
}
