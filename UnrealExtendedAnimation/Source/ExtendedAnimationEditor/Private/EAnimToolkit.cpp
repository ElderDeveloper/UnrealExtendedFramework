// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimToolkit.h"

#include "AssetToolsModule.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "Widgets/Docking/SDockTab.h"

#define LOCTEXT_NAMESPACE "EAnimToolkit"

static const FName AnimationWorkspaceId(TEXT("ExtendedAnimation.Workspace"));

void EAnimEditor::CommitFocusedField()
{
	FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
}

FDateTime EAnimEditor::AssetRevision(UObject* Asset)
{
	FString File;
	return FPackageName::DoesPackageExist(Asset->GetOutermost()->GetName(), &File)
		? IFileManager::Get().GetTimeStamp(*File) : FDateTime::MinValue();
}

void FEAnimToolkit::Open(const FAssetOpenArgs& Args, UObject* Asset)
{
	Asset->SetFlags(RF_Transactional);
	Snapshot(Asset);
	auto Layout = FTabManager::NewLayout("ExtendedAnimation_v1")
		->AddArea(FTabManager::NewPrimaryArea()->SetOrientation(Orient_Vertical)
		->Split(FTabManager::NewStack()->SetHideTabWell(true)->AddTab(AnimationWorkspaceId, ETabState::OpenedTab)));
	InitAssetEditor(Args.GetToolkitMode(), Args.ToolkitHost, GetToolkitFName(), Layout, true, true, Asset);
}

void FEAnimToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& Manager)
{
	FAssetEditorToolkit::RegisterTabSpawners(Manager);
	Manager->RegisterTabSpawner(AnimationWorkspaceId, FOnSpawnTab::CreateSP(this, &FEAnimToolkit::Spawn))
		.SetDisplayName(GetBaseToolkitName());
}

void FEAnimToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& Manager)
{
	Manager->UnregisterTabSpawner(AnimationWorkspaceId);
	FAssetEditorToolkit::UnregisterTabSpawners(Manager);
}

TSharedRef<SDockTab> FEAnimToolkit::Spawn(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)[EAnimEditor::Workspace(GetEditingObject(), SharedThis(this))];
}

void FEAnimToolkit::Snapshot(UObject* Asset)
{
	LastWrite = EAnimEditor::AssetRevision(Asset);
	Baseline.Reset(DuplicateObject(Asset, GetTransientPackage()));
}

void FEAnimToolkit::OnAssetsSaved(const TArray<UObject*>& Objects)
{
	if (Objects.Contains(GetEditingObject())) Snapshot(GetEditingObject());
}

void FEAnimToolkit::SaveAsset_Execute()
{
	EAnimEditor::CommitFocusedField();
	if (EAnimEditor::AssetRevision(GetEditingObject()) != LastWrite)
	{
		if (FMessageDialog::Open(EAppMsgType::YesNo,
			LOCTEXT("External", "The file changed on disk. Save a separate copy and keep the other revision?")) == EAppReturnType::Yes)
			SaveAssetAs_Execute();
		return;
	}
	FAssetEditorToolkit::SaveAsset_Execute();
}

void FEAnimToolkit::SaveAssetAs_Execute()
{
	EAnimEditor::CommitFocusedField();
	FAssetEditorToolkit::SaveAssetAs_Execute();
}

void FEAnimToolkit::Restore()
{
	if (FMessageDialog::Open(EAppMsgType::YesNo, LOCTEXT("Restore", "Restore the last snapshot in this editor? Undo will recover the draft.")) != EAppReturnType::Yes) return;
	EAnimEditor::RestoreSnapshot(GetEditingObject(),Baseline.Get());
}

bool EAnimEditor::RestoreSnapshot(UObject* Asset, const UObject* Snapshot)
{
	if (!Asset || !Snapshot || Asset == Snapshot || Asset->GetClass() != Snapshot->GetClass()) return false;
	const FScopedTransaction Tx(LOCTEXT("Revert", "Restore animation snapshot"));
	Asset->Modify();
	for (TFieldIterator<FProperty> It(Asset->GetClass()); It; ++It)
	{
		if (!It->HasAnyPropertyFlags(CPF_Transient)) It->CopyCompleteValue_InContainer(Asset, Snapshot);
	}
	Asset->PostEditChange();
	return true;
}

void FEAnimToolkit::Diff()
{
	FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().DiffAssets(
		Baseline.Get(), GetEditingObject(), FRevisionInfo::InvalidRevision(), FRevisionInfo::InvalidRevision());
}

#undef LOCTEXT_NAMESPACE
