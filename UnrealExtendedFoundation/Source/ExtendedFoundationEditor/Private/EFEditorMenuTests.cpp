// Copyright Moon Punch Games. All Rights Reserved.

#include "EFEditorMenu.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Framework/Docking/TabManager.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "ToolMenu.h"
#include "ToolMenuEntry.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFEditorMenuTest, "UnrealExtendedFoundation.Editor.Menu",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFEditorMenuTest::RunTest(const FString& Parameters)
{
	if (IsRunningCommandlet()) return true;

	// Build menus in memory without executing actions or opening tabs in the user's workspace.
	const auto BuildSubMenu = [](const FToolMenuEntry* Entry) -> UToolMenu*
	{
		if (!Entry) return nullptr;
		UToolMenu* Menu = NewObject<UToolMenu>();
		return Entry->SubMenuData.ConstructMenu.NewToolMenu.ExecuteIfBound(Menu) ? Menu : nullptr;
	};

	UToolMenu* Main = UToolMenus::Get()->FindMenu(TEXT("LevelEditor.MainMenu"));
	if (!TestNotNull(TEXT("Level Editor menu"), Main)) return false;
	FToolMenuSection* Window = Main->FindSection(TEXT("Window"));
	UToolMenu* Root = BuildSubMenu(Window ? Window->FindEntry(TEXT("ExtendedFramework")) : nullptr);
	FToolMenuSection* Plugins = Root ? Root->FindSection(TEXT("Plugins")) : nullptr;
	TestFalse(TEXT("No separate Atlassian menu"), Main->ContainsEntry(TEXT("Atlassian")));
	TestFalse(TEXT("No separate PerfSentinel menu"), Main->ContainsEntry(TEXT("PerfSentinel")));

	struct FExpectedPlugin
	{
		FName Module;
		FName SubMenu;
		TArray<FName> Tabs;
	};
	const FExpectedPlugin Expected[] = {
		{ "ExtendedFoundationEditor", "Foundation", { "ExtendedGameplayEventInspector"
#if !UE_BUILD_SHIPPING
			, "ExtendedAssetInspector"
#endif
		} },
		{ "ExtendedAnimationEditor", "Animation", { "ExtendedAnimation.Studio", "ExtendedAnimation.Validation" } },
		{ "UnrealExtendedAtlassianEditor", "Atlassian", { "ExtendedAtlassianBacklot", "ExtendedAtlassianIssueBrowser", "ExtendedAtlassianConfluenceBrowser" } },
		{ "ExtendedEOSEditor", "EOS", {} },
		{ "ExtendedFirebaseEditor", "Firebase", { "ExtendedFirebaseDoctor" } },
		{ "UnrealExtendedFrameworkEditor", "Framework", { "ExtendedLocalizationWorkbench", "ExtendedLog" } },
		{ "UnrealExtendedPerfSentinelEditor", "PerfSentinel", {} },
		{ "UnrealExtendedQuestEditor", "Quest", { "QuestBrowser", "QuestDataDisplayWindow" } },
		{ "ExtendedSQLEditor", "SQL", { "ExtendedSQLWorkbench" } },
		{ "ExtendedSQLGameplayEditor", "SQLGameplay", { "ExtendedSQLGameplay" } }
	};

	int32 LoadedPlugins = 0;
	for (const FExpectedPlugin& Plugin : Expected)
	{
		const FToolMenuEntry* Entry = Plugins ? Plugins->FindEntry(Plugin.SubMenu) : nullptr;
		const bool bLoaded = FModuleManager::Get().IsModuleLoaded(Plugin.Module);
		if (bLoaded) ++LoadedPlugins;
		TestEqual(Plugin.SubMenu.ToString() + TEXT(" matches loaded modules"), Entry != nullptr, bLoaded);
		if (!Entry) continue;

		UToolMenu* SubMenu = BuildSubMenu(Entry);
		if (!TestNotNull(Plugin.SubMenu.ToString(), SubMenu)) continue;
		TestTrue(TEXT("Plugin has tools"), SubMenu->Sections.ContainsByPredicate(
			[](const FToolMenuSection& Section) { return !Section.Blocks.IsEmpty(); }));
		for (const FName TabId : Plugin.Tabs)
		{
			const auto Spawner = FGlobalTabmanager::Get()->FindTabSpawnerFor(TabId);
			TestTrue(TabId.ToString() + TEXT(" has no automatic entry"), Spawner.IsValid() && Spawner->IsHidden());
			TestTrue(TabId.ToString() + TEXT(" is reachable"), SubMenu->ContainsEntry(TabId));
		}
	}

	int32 RootCount = 0;
	for (const FToolMenuSection& Section : Main->Sections)
	{
		for (const FToolMenuEntry& Entry : Section.Blocks)
		{
			if (Entry.Name == TEXT("ExtendedFramework")) ++RootCount;
		}
	}
	TestEqual(TEXT("One root only when tools are available"), RootCount, LoadedPlugins > 0 ? 1 : 0);
	if (Plugins)
	{
		for (int32 Index = 1; Index < Plugins->Blocks.Num(); ++Index)
		{
			TestTrue(TEXT("Unique submenus in stable order"),
				Plugins->Blocks[Index - 1].Name.LexicalLess(Plugins->Blocks[Index].Name));
		}
	}
	return true;
}

#endif
