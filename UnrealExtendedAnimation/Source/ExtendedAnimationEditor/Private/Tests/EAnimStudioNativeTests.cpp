// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/EAnimStudioNative.h"
#include "Widgets/Layout/SBox.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimProgram.h"
#include "Studio/SEAnimStudio.h"
#include "Framework/Docking/TabManager.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"
#include "EAnimRecords.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SWidget.h"
#include "Widgets/Docking/SDockTab.h"
#include "Misc/CommandLine.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioRoutingTest, "UnrealExtendedAnimation.Editor.StudioRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimStudioRoutingTest::RunTest(const FString& Parameters)
{
	using namespace EAnimStudio;
	auto* Program = NewObject<UEAnimMotionProgram>();
	auto* Part = NewObject<UEAnimPart>();
	TestTrue(TEXT("Validation is global"), SupportsScreen(nullptr, "valid"));
	TestTrue(TEXT("Settings are global"), SupportsScreen(nullptr, "settings"));
	TestFalse(TEXT("Graph needs a program"), SupportsScreen(nullptr, "graph"));
	TestFalse(TEXT("A missing bank is not synthesized"), SupportsScreen(Program, "bank"));
	TestFalse(TEXT("A missing profile is not synthesized"), SupportsScreen(Program, "crowd"));
	TestFalse(TEXT("An unrelated screen is not silently redirected"), SupportsScreen(Program, "unknown"));
	TestFalse(TEXT("Never edit a class default as a program"), SupportsScreen(GetMutableDefault<UEAnimMotionProgram>(), "rules"));
	TestFalse(TEXT("Part is not a program"), SupportsScreen(Part, "graph"));
	TestTrue(TEXT("A part exposes sections"), NativeAsset(Part, "parts") == Part);
	Program->Bank = NewObject<UEAnimMotionBank>();
	Program->Bank->Rig = NewObject<UEAnimRigBinding>();
	Part->Rig = Program->Bank->Rig;
	Program->Quality = NewObject<UEAnimQualityProfile>();
	TestTrue(TEXT("Rig through program"), NativeAsset(Program, "rig") == Part->Rig.Get());
	TestTrue(TEXT("Rig through part"), NativeAsset(Part, "rig") == Part->Rig.Get());
	TestTrue(TEXT("Bank through program"), NativeAsset(Program, "bank") == Program->Bank.Get());
	TestTrue(TEXT("Part slots live on bank"), NativeAsset(Program, "parts") == Program->Bank.Get());
	TestTrue(TEXT("Page builder lives on bank"), NativeAsset(Program, "render") == Program->Bank.Get());
	TestTrue(TEXT("Quality through program"), NativeAsset(Program, "profile") == Program->Quality.Get());
	TestTrue(TEXT("Profiler uses selected quality"), NativeAsset(Program, "crowd") == Program->Quality.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioNativeTest, "UnrealExtendedAnimation.Editor.StudioNative",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimStudioNativeTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
	FString Error;
	if (!EAnimEditor::FillExample(*Program, *NewObject<UEAnimRigBinding>(), *NewObject<UEAnimMotionBank>(), *Part, true, Error))
	{
		AddError(Error);
		return false;
	}
	Program->Quality = NewObject<UEAnimQualityProfile>();
	const TPair<FName, FName> Screens[] = {
		{ "rig", "Roles" }, { "bank", "Takes" }, { "parts", "Parts" },
		{ "graph", "States" }, { "rules", "Rules" }, { "layers", "Layers" }, { "mask", "Masks" }, { "time", "Cues" },
		{ "ik", "Constraints" }, { "scene", "Roles" }, { "net", "Roles" },
		{ "physics", "Bodies" }, { "face", "Channels" }, { "cloth", "Garments" },
		{ "profile", NAME_None }, { "crowd", NAME_None }, { "replay", "Cues" }, { "render", "Takes" },
		{ "valid", NAME_None }, { "settings", NAME_None }
	};
	const auto Spawner = FGlobalTabmanager::Get()->FindTabSpawnerFor(SEAnimStudio::TabId);
	if (!TestTrue(TEXT("Global editor tab registered"), Spawner.IsValid())) return false;
	TestTrue(TEXT("Direct entry in the Window menu"), Spawner->GetParent() == WorkspaceMenu::GetMenuStructure().GetLevelEditorCategory());
	TestFalse(TEXT("Menu label is set"), Spawner->GetDisplayName().IsEmpty());
	// Exercise the actual registered spawner only in the dedicated offscreen
	// run. Do not focus, replace or close an artist's already-open editor.
	if (FParse::Param(FCommandLine::Get(),TEXT("EAnimStudioCapture")) &&
		FParse::Param(FCommandLine::Get(),TEXT("RenderOffScreen")))
	{
		const auto Manager = FGlobalTabmanager::Get();
		const auto Existing = Manager->FindExistingLiveTab(SEAnimStudio::TabId);
		const auto Tab = Existing.IsValid() ? Existing : Manager->TryInvokeTab(SEAnimStudio::TabId);
		if (!TestTrue(TEXT("Window menu opens Extended Animation"),Tab.IsValid())) return false;
		TestTrue(TEXT("Dockable standalone tab"),Tab->GetTabRole() == ETabRole::NomadTab);
		TestTrue(TEXT("Native studio is the root content"),Tab->GetContent()->GetType() == FName("SEAnimStudio"));
		if (!Existing.IsValid()) TestTrue(TEXT("Close the test tab"),Tab->RequestCloseTab());
	}
	const TArray<FName> Ordered = EAnimStudio::Screens();
	if (!TestEqual(TEXT("Screen count"), Ordered.Num(), 20)) return false;
	auto Studio = SNew(SEAnimStudio).Testing(true);
	auto Doc = Studio->Document();
	for (const auto Id : Ordered)
	{
		Doc->Navigate(Id);
		Studio->FlushForTest();
		Studio->SlatePrepass(1.f);
		TestNull(TEXT("No implicit asset on ") + Id.ToString(),Doc->Asset);
	}
	Doc->Open(Program.Get());
	TestTrue(TEXT("Compiled template program"), Doc->bValid);
	Doc->Play();
	TestTrue(TEXT("Transport starts the player"), Doc->Preview->bPlaying);
	Doc->Preview->Step(.1);
	TestTrue(TEXT("Player evaluates a real pose"), Doc->Preview->Seconds > 0 && Doc->Preview->Pose.Num() > 0);
	Doc->Play();
	TestFalse(TEXT("Transport pauses the player"), Doc->Preview->bPlaying);
	int32 Index = 0;
	for (const auto& Screen : Screens)
	{
		TestEqual(TEXT("Screen order"), Ordered[Index++], Screen.Key);
		TestFalse(TEXT("Named screen ") + Screen.Key.ToString(), EAnimStudio::Title(Screen.Key).IsEmpty());
		TestTrue(Screen.Key.ToString(), EAnimStudio::SupportsScreen(Program.Get(), Screen.Key));
		Doc->Navigate(Screen.Key);
		Studio->FlushForTest();
		Studio->SlatePrepass(1.f);
		TestTrue(TEXT("Measured native view ") + Screen.Key.ToString(), Studio->GetDesiredSize().X > 0);
		TestEqual(TEXT("Focused list for ") + Screen.Key.ToString(), Doc->List,Screen.Value);
		Studio->Checklist();
		Studio->SlatePrepass(1.f);
		TestTrue(TEXT("Native checklist opens for ") + Screen.Key.ToString(),
			Studio->OverlayPanel->GetVisibility().IsVisible() && !Studio->Canvas->IsEnabled() && Studio->GuidePhase()>0);
		Studio->ClosePopup();
		TestTrue(TEXT("Checklist returns to ") + Screen.Key.ToString(),
			!Studio->OverlayPanel->GetVisibility().IsVisible() && Studio->Canvas->IsEnabled() && Doc->Screen==Screen.Key);
	}
	Doc->Navigate("graph");
	const int32 Before = Program->States.Num();
	Doc->Edit(EAnimEditor::EChange::Duplicate);
	Studio->FlushForTest();
	TestEqual(TEXT("Duplicate edits the actual program"),Program->States.Num(),Before + 1);
	TestEqual(TEXT("Selection follows duplicate"),Doc->Id,Program->States.Last().Id);
	Doc->Navigate("bank");
	TestTrue(TEXT("Bank previews the source instead of the program"),Doc->Preview->Bank && !Doc->Preview->Program);
	if (Program->Bank->Takes.Num() >= 2)
	{
		Doc->Select("Takes",Program->Bank->Takes[1].Id);
		TestEqual(TEXT("Selected source take"),Doc->Preview->Take,Program->Bank->Takes[1].Id);
		TestEqual(TEXT("Ruler uses the selected take's duration"),Doc->Preview->Span,Program->Bank->Takes[1].Duration);
	}
	TestTrue(TEXT("Bank page edits the referenced bank"),Doc->Asset == Program->Bank.Get());
	Doc->Navigate("graph");
	TestTrue(TEXT("Return to program preview"),Doc->Preview->Program.IsValid());
	TestEqual(TEXT("Selection survives navigation"),Doc->Id,Program->States.Last().Id);
	{
		auto* Settings=GetMutableDefault<UEAnimSettings>();
		TGuardValue<bool> Guard(Settings->bOpenDiagnosticsOnFailure,false);
		TGuardValue<FName> Entry(Program->Entry,FName(TEXT("MissingEntry")));
		Studio->CompileDocument();
		TestTrue(TEXT("Silent compile failure preserves the editing route"),!Doc->bValid && Doc->Screen=="graph");
		Settings->bOpenDiagnosticsOnFailure=true;
		Studio->CompileDocument();
		TestTrue(TEXT("Explicit compile failure opens document diagnostics"),!Doc->bValid && Doc->Screen=="valid");
		Studio->FlushForTest();
	}
	Studio->CompileDocument();
	TestTrue(TEXT("A repaired document compiles again"),Doc->bValid);
	{
		TStrongObjectPtr<UEAnimMotionProgram> Blank(NewObject<UEAnimMotionProgram>());
		TStrongObjectPtr<UEAnimQualityProfile> Profile(NewObject<UEAnimQualityProfile>());
		auto* Settings=GetMutableDefault<UEAnimSettings>();
		TGuardValue<TSoftObjectPtr<UEAnimQualityProfile>> Guard(Settings->DefaultQualityProfile,TSoftObjectPtr<UEAnimQualityProfile>(Profile.Get()));
		TestTrue(TEXT("A new document inherits the chosen profile"),SEAnimStudio::ApplyDefaultProfile(*Blank,*Settings)
			&& Blank->Quality==Profile.Get());
		auto* Original=Program->Quality.Get();
		TestTrue(TEXT("A template keeps its own profile"),SEAnimStudio::ApplyDefaultProfile(*Program,*Settings)
			&& Program->Quality==Original);
	}
	Doc->Open(Part.Get());
	TestTrue(TEXT("Direct part previews actual bind geometry"),Doc->Preview->StandalonePart &&
		Doc->Preview->StandalonePart->Indices == Part->Indices && !Doc->Preview->Bank);
	TestEqual(TEXT("Direct part edits sections"),Doc->List,FName("Sections"));
	return true;
}
#endif
