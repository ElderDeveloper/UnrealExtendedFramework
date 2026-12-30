// Copyright Moon Punch Games. All Rights Reserved.

#include "EFEditorMenu.h"
#include "Assets/EFAssetAuditPage.h"
#include "Assets/EFAssetInspector.h"
#include "EFGameplayInspector.h"

#include "Framework/Commands/UIAction.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Docking/WorkspaceItem.h"
#include "Modules/ModuleManager.h"
#include "ToolMenu.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"

#define LOCTEXT_NAMESPACE "EFEditorMenu"

class FExtendedFoundationEditorModule final : public IModuleInterface
{
public:
	struct FSubMenu
	{
		const void* Owner;
		FText Label;
		FText Tooltip;
		FNewToolMenuDelegate Build;
	};

	TMap<FName, FSubMenu> Plugins;

	virtual void StartupModule() override
	{
		if (!GIsEditor || IsRunningCommandlet()) return;
		EFGameplayInspector::RegisterTab();
#if !UE_BUILD_SHIPPING
		EFAssetInspector::RegisterTab(&EFAssetAudit::MakePage);
#endif
		Plugins.Add(TEXT("Foundation"), FSubMenu{this, LOCTEXT("Foundation", "Foundation"),
			LOCTEXT("FoundationHint", "Inspect gameplay messages and asset loads."),
			FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
			{
				auto& Section = Menu->AddSection(TEXT("Diagnostics"));
				FEFEditorMenu::AddTab(Section, EFGameplayInspector::TabId);
#if !UE_BUILD_SHIPPING
				FEFEditorMenu::AddTab(Section, EFAssetInspector::TabId);
#endif
			})});
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(
			this, &FExtendedFoundationEditorModule::RegisterRoot));
	}

	void RegisterRoot()
	{
		FToolMenuOwnerScoped Owner(this);
		UToolMenu* MainMenu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu"));
		MainMenu->FindOrAddSection(TEXT("Window")).AddSubMenu(
			TEXT("ExtendedFramework"),
			LOCTEXT("Label", "Extended Framework"),
			LOCTEXT("Tooltip", "Open tools from enabled Extended Framework plugins."),
			FNewToolMenuDelegate::CreateRaw(this, &FExtendedFoundationEditorModule::Populate));
	}

	// Plugins load in different phases. Read the current list each time the menu opens.
	void Populate(UToolMenu* Menu)
	{
		FToolMenuSection& Section = Menu->AddSection(TEXT("Plugins"));
		for (const auto& Pair : Plugins)
		{
			const FSubMenu& Plugin = Pair.Value;
			Section.AddSubMenu(Pair.Key, Plugin.Label, Plugin.Tooltip, Plugin.Build);
		}
	}

	void UnregisterRoot()
	{
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
	}

	virtual void ShutdownModule() override
	{
		if (Plugins.Contains(TEXT("Foundation")))
		{
#if !UE_BUILD_SHIPPING
			EFAssetInspector::UnregisterTab();
#endif
			EFGameplayInspector::UnregisterTab();
		}
		if (!Plugins.IsEmpty())
		{
			UnregisterRoot();
			Plugins.Empty();
		}
	}
};

IMPLEMENT_MODULE(FExtendedFoundationEditorModule, ExtendedFoundationEditor)

void FEFEditorMenu::Register(const void* Owner, FName Name, const FText& Label, const FText& Tooltip, FNewToolMenuDelegate Build)
{
	if (!GIsEditor || IsRunningCommandlet()) return;

	auto& Module = FModuleManager::LoadModuleChecked<FExtendedFoundationEditorModule>(TEXT("ExtendedFoundationEditor"));
	const bool bFirst = Module.Plugins.IsEmpty();
	Module.Plugins.Add(Name, FExtendedFoundationEditorModule::FSubMenu{Owner, Label, Tooltip, MoveTemp(Build)});
	Module.Plugins.KeySort([](FName A, FName B) { return A.LexicalLess(B); });

	if (bFirst)
	{
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(
			&Module, &FExtendedFoundationEditorModule::RegisterRoot));
	}
}

void FEFEditorMenu::Unregister(const void* Owner)
{
	auto* Module = FModuleManager::GetModulePtr<FExtendedFoundationEditorModule>(TEXT("ExtendedFoundationEditor"));
	if (!Module || Module->Plugins.IsEmpty()) return;

	for (auto It = Module->Plugins.CreateIterator(); It; ++It)
	{
		if (It.Value().Owner == Owner) It.RemoveCurrent();
	}
	if (Module->Plugins.IsEmpty()) Module->UnregisterRoot();
}

void FEFEditorMenu::AddTab(FToolMenuSection& Section, FName TabId, const FText& Label)
{
	const auto Spawner = FGlobalTabmanager::Get()->FindTabSpawnerFor(TabId);
	if (!Spawner) return;

	Section.AddMenuEntry(TabId, Label.IsEmpty() ? Spawner->GetDisplayName() : Label,
		Spawner->GetTooltipText(), Spawner->GetIcon(), FUIAction(FExecuteAction::CreateLambda([TabId]()
		{
			FGlobalTabmanager::Get()->TryInvokeTab(FTabId(TabId));
		})));
}

#undef LOCTEXT_NAMESPACE
