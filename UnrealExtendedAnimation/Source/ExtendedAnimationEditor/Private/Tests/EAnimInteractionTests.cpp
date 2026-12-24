// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimRecords.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimPreview.h"
#include "EAnimToolkit.h"
#include "Studio/EAnimStudioEdit.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SVirtualWindow.h"

namespace EAnimInteraction
{
	static bool CanUndo(UObject* Asset)
	{
		const auto* History = GEditor->Trans.Get();
		const int32 Last = History ? History->GetQueueLength()-1 : INDEX_NONE;
		return Last >= 0 && !History->GetUndoCount() && History->GetTransaction(Last)->ContainsObject(Asset);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimListRecovery, "UnrealExtendedAnimation.Editor.ProviderListsAndRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimListRecovery::RunTest(const FString& Parameters)
{
	using namespace EAnimEditor;
	auto* Program = NewObject<UEAnimMotionProgram>(GetTransientPackage(),NAME_None,RF_Transactional);
	auto* Rig = NewObject<UEAnimRigBinding>(GetTransientPackage(),NAME_None,RF_Transactional);
	auto* Bank = NewObject<UEAnimMotionBank>(GetTransientPackage(),NAME_None,RF_Transactional);
	auto Exercise = [this](UObject* Asset,FName List)
	{
		const FString Label = Asset->GetClass()->GetName() + TEXT(".") + List.ToString();
		if (!TestTrue(Label + TEXT(" starts empty"),Ids(Asset,List).IsEmpty() && Lists(Asset).Contains(List))) return false;
		const auto First = Change(Asset,List,NAME_None,EChange::Add);
		if (List == "Roles")
		{
			auto Required = Links(Asset,List,First);
			TestFalse(Label + TEXT(" protects required bindings"),Required.Blocker.IsEmpty());
			Change(Asset,List,First,EChange::Remove,NAME_None,&Required);
			if (!TestEqual(Label + TEXT(" removal refused"),Ids(Asset,List).Num(),1)) return false;
			if (auto* P = Cast<UEAnimMotionProgram>(Asset)) P->Roles[0].bRequired = false;
			else CastChecked<UEAnimRigBinding>(Asset)->Roles[0].bRequired = false;
		}
		const auto Copy = Change(Asset,List,First,EChange::Duplicate);
		Change(Asset,List,Copy,EChange::Earlier);
		const auto Before = Ids(Asset,List);
		if (!TestTrue(Label + TEXT(" reordered"),Before.Num() == 2 && Before[0] == Copy && Before[1] == First)) return false;
		const auto Refs = Links(Asset,List,Copy);
		const auto Renamed = Change(Asset,List,Copy,EChange::Rename,"second",&Refs);
		if (!TestEqual(Label + TEXT(" renamed"),Renamed,FName("second"))) return false;
		const auto Updated = Links(Asset,List,Renamed);
		Change(Asset,List,Renamed,EChange::Remove,NAME_None,&Updated);
		if (!TestEqual(Label + TEXT(" removed"),Ids(Asset,List).Num(),1)) return false;
		if (!TestTrue(Label + TEXT(" owns delete transaction"),EAnimInteraction::CanUndo(Asset))) return false;
		GEditor->UndoTransaction();
		if (!TestTrue(Label + TEXT(" undo restores ID and position"),Ids(Asset,List) == TArray<FName>{Renamed,First})) return false;
		GEditor->RedoTransaction();
		return TestTrue(Label + TEXT(" redo preserves neighbor"),Ids(Asset,List) == TArray<FName>{First});
	};
	for (FName List : TArray<FName>{"Constraints","Roles","Bodies","Channels","Garments","Layers","Masks","Cues"})
		if (!Exercise(Program,List)) return false;
	if (!Exercise(Rig,"Roles") || !Exercise(Bank,"Parts") || !Exercise(Bank,"Takes")) return false;

	auto* Baseline = DuplicateObject(Program,GetTransientPackage());
	const auto Original = Ids(Program,"Bodies");
	Change(Program,"Bodies",NAME_None,EChange::Add);
	TestFalse(TEXT("Reject a mismatched snapshot"),RestoreSnapshot(Program,Bank));
	TestTrue(TEXT("Restore a snapshot"),RestoreSnapshot(Program,Baseline));
	TestTrue(TEXT("Recovery keeps stable IDs"),Ids(Program,"Bodies") == Original);
	if (!EAnimInteraction::CanUndo(Program)) return false;
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo recovers unsaved draft"),Program->Bodies.Num(),2);

	// Take replacement must capture a dependent program even if its editor has never opened.
	auto* Dependent = NewObject<UEAnimMotionProgram>();
	auto& Row = Dependent->States.AddDefaulted_GetRef();
	Row.Clip = Bank->Takes[0].Id;
	const auto Other = Change(Bank,"Takes",Row.Clip,EChange::Duplicate);
	FLinks Dependents;
	Dependents.Programs.Add(Dependent);
	Dependents.bNeedsReplacement = true;
	const auto Old = Row.Clip;
	Change(Bank,"Takes",Old,EChange::Remove,Other,&Dependents);
	TestEqual(TEXT("Take link reassigned"),Dependent->States[0].Clip,Other);
	if (!EAnimInteraction::CanUndo(Dependent) || !EAnimInteraction::CanUndo(Bank)) return false;
	GEditor->UndoTransaction();
	TestTrue(TEXT("One undo restores both assets"),Dependent->States[0].Clip == Old && Bank->Takes.Num() == 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimLinkedEdits, "UnrealExtendedAnimation.Editor.LinkedEdits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimLinkedEdits::RunTest(const FString& Parameters)
{
	using namespace EAnimEditor;
	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>(GetTransientPackage(),NAME_None,RF_Transactional));
	auto* Bank = NewObject<UEAnimMotionBank>(GetTransientPackage(),NAME_None,RF_Transactional);
	auto* Rig = NewObject<UEAnimRigBinding>(GetTransientPackage(),NAME_None,RF_Transactional);
	FString Error;
	if (!FillExample(*Program,*Rig,*Bank,*NewObject<UEAnimPart>(),true,Error)) { AddError(Error); return false; }
	// A snapshot shares the rig but is not part of the document.
	auto* Snapshot = DuplicateObject(Bank,GetTransientPackage());
	const auto Rename = [&](UObject* Asset,FName List,FName From,FName To)
	{
		const auto Used = Links(Asset,List,From,Program.Get());
		return Change(Asset,List,From,EChange::Rename,To,&Used);
	};

	const FName Role = Rig->Roles[0].Id;
	Rig->Roles[0].bRequired = true;
	Bank->Takes[0].RequiredRoles = {Role};
	Snapshot->Takes[0].RequiredRoles = {Role};
	TestEqual(TEXT("A required role can be renamed"),Rename(Rig,"Roles",Role,"Core"),FName("Core"));
	TestEqual(TEXT("Takes follow the role"),Bank->Takes[0].RequiredRoles[0],FName("Core"));
	TestEqual(TEXT("Snapshots keep their own names"),Snapshot->Takes[0].RequiredRoles[0],Role);
	const auto Required = Links(Rig,"Roles","Core",Program.Get());
	Change(Rig,"Roles","Core",EChange::Remove,NAME_None,&Required);
	TestTrue(TEXT("A required role still cannot be removed"),Ids(Rig,"Roles").Contains("Core"));
	GEditor->UndoTransaction();
	TestTrue(TEXT("One undo restores the role and its takes"),Rig->Roles[0].Id == Role && Bank->Takes[0].RequiredRoles[0] == Role);
	TestTrue(TEXT("Spelling alone can change"),Rename(Rig,"Roles",Role,FName(*Role.ToString().ToUpper())).IsEqual(FName(*Role.ToString().ToUpper()),ENameCase::CaseSensitive));

	if (Rig->Sockets.IsEmpty()) { auto& Socket = Rig->Sockets.AddDefaulted_GetRef(); Socket.Id = "Grip"; Socket.Joint = Rig->Joints[0].Id; }
	auto& Scene = Program->Roles.AddDefaulted_GetRef();
	Scene.Id = "Linked";
	Scene.Socket = Rig->Sockets[0].Id;
	Rename(Rig,"Sockets",Rig->Sockets[0].Id,"Handle");
	TestEqual(TEXT("Scene roles follow the socket"),Program->Roles.Last().Socket,FName("Handle"));
	const auto Used = Links(Rig,"Sockets","Handle",Program.Get());
	TestFalse(TEXT("A scene role may lose its socket"),Used.bNeedsReplacement);
	Change(Rig,"Sockets","Handle",EChange::Remove,NAME_None,&Used);
	TestTrue(TEXT("Removal clears the link"),Program->Roles.Last().Socket.IsNone());

	Program->Inputs.AddDefaulted_GetRef().Id = "Pace";
	Program->Layers.Reset();
	const auto AddLayer = [&](FName Id,int32 Priority,EEAnimLayerMode Mode = EEAnimLayerMode::Override)
	{
		auto& Layer = Program->Layers.AddDefaulted_GetRef();
		Layer.Id = Id;
		Layer.Priority = Priority;
		Layer.Mode = Mode;
	};
	AddLayer("Aim",0,EEAnimLayerMode::Additive);
	AddLayer("Action",5);
	AddLayer("Base",0);
	AddLayer("Tied",5);
	Program->Layers[1].ConfidenceInput = "Pace";
	Rename(Program.Get(),"Inputs","Pace","Speed");
	TestEqual(TEXT("Layer confidence follows its input"),Program->Layers[1].ConfidenceInput,FName("Speed"));
	const auto Order = [&]{ return EAnimStudio::LayerOrder(*Program); };
	TestTrue(TEXT("Rows follow playback order"),Order() == TArray<FName>{"Base","Action","Tied","Aim"});
	FString Reason;
	TestTrue(TEXT("Tied layers can be reordered"),EAnimStudio::MoveLayer(*Program,"Action",1,Reason) && Order() == TArray<FName>{"Base","Tied","Action","Aim"});
	TestTrue(TEXT("Layers with different priorities swap"),EAnimStudio::MoveLayer(*Program,"Base",1,Reason) && Order() == TArray<FName>{"Tied","Base","Action","Aim"});
	TestFalse(TEXT("An override cannot pass an additive layer"),EAnimStudio::MoveLayer(*Program,"Action",1,Reason));
	TestFalse(TEXT("The refusal gives a reason"),Reason.IsEmpty());

	Program->Layers.Reset();
	AddLayer("Lock",-50,EEAnimLayerMode::Protect);
	AddLayer("Grip",-20,EEAnimLayerMode::Correction);
	AddLayer("Aim",0,EEAnimLayerMode::Additive);
	AddLayer("Action",10);
	AddLayer("Walk",90,EEAnimLayerMode::Base);
	TestTrue(TEXT("Modes come before priorities"),Order() == TArray<FName>{"Walk","Action","Aim","Grip","Lock"});
	Reason.Reset();
	TestFalse(TEXT("Two layers cannot protect one joint"),EAnimStudio::CanCompose(*Program,Program->Layers[1],EEAnimLayerMode::Protect,Reason));
	TestFalse(TEXT("The conflict names its owner"),!Reason.Contains(TEXT("Lock")));
	TestTrue(TEXT("Every other mode is free"),EAnimStudio::CanCompose(*Program,Program->Layers[1],EEAnimLayerMode::Base,Reason));

	FEAnimRule Timed;
	TestEqual(TEXT("A rule starts without a window"),EAnimStudio::WindowText(Timed),FString(TEXT("Always")));
	Timed.Open = .3;
	TestEqual(TEXT("A window may stay open"),EAnimStudio::WindowText(Timed),FString(TEXT("300 – end")));
	Timed.Close = .6205;
	TestEqual(TEXT("A window keeps tenths"),EAnimStudio::WindowText(Timed),FString(TEXT("300 – 620.5")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimDiagnosticNavigation, "UnrealExtendedAnimation.Editor.DiagnosticNavigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimDiagnosticNavigation::RunTest(const FString& Parameters)
{
	using namespace EAnimEditor;
	auto* P = NewObject<UEAnimMotionProgram>(GetTransientPackage(),NAME_None,RF_Transactional);
	P->Bank = NewObject<UEAnimMotionBank>();
	auto* Rig = NewObject<UEAnimRigBinding>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig,*P->Bank,true,Error) || !FillStarter(*P)) return false;
	FEAnimPreview Preview;
	if (!Preview.Compile(P,NAME_None)) return false;
	auto* Snapshot = Preview.Program.Get();
	Rig->Roles[5].Joint = NAME_None;
	if (!TestFalse(TEXT("Reject missing binding"),Preview.Compile(P,NAME_None))) return false;
	TestTrue(TEXT("Compiled output preserved"),Preview.Program.Get() == Snapshot);
	TestFalse(TEXT("Cook guard rejects same defect"),Validate(P,Error));
	TestEqual(TEXT("Cook and preview report identical source ID"),Error,Preview.Status);
	FName List, Id;
	TestTrue(TEXT("Go to issue reaches the rig"),FindIssue(P,Error,List,Id) == Rig);
	TestEqual(TEXT("Role wins over same-named joint"),List,FName("Roles"));
	TestEqual(TEXT("Exact role"),Id,FName("hand_r"));
	Rig->Roles[5].Joint = Id;
	TestTrue(TEXT("Repair compiles"),Preview.Compile(P,NAME_None));
	Preview.InspectJoint = 2;
	TestTrue(TEXT("Inspector reports owner and children"),Preview.Describe().Contains(TEXT("descendants 1")) &&
		Preview.Describe().Contains(TEXT("First private operation")));

	auto& C = P->Constraints.AddDefaulted_GetRef();
	C.Id = TEXT("catch");
	C.Joint = TEXT("hand_r");
	C.Target = FVector(150,120,115);
	C.MaxDistance = 30;
	C.Allowed.Z = 0;
	if (!TestTrue(TEXT("Compile contact"),Preview.Compile(P,NAME_None))) { AddError(Preview.Status); return false; }
	Preview.Probe(C.Id,true);
	TestTrue(TEXT("Synthetic collision blocks motion"),Preview.FirstResidual >= 0 && Preview.Requested.Num() > 1 &&
		Preview.Accepted.Last().IsNearlyZero() && !Preview.Requested.Last().IsNearlyZero());
	Preview.Probe(C.Id,false);
	TestTrue(TEXT("Free mover honours cumulative clamp and frozen Z"),Preview.Accepted.Num() > 1 &&
		Preview.Accepted.Last().Size() <= 30.0001 && FMath::IsNearlyZero(Preview.Accepted.Last().Z));

	Rig->Joints[0].Rest.SetScale3D(FVector(2));
	auto& Garment = P->Garments.AddDefaulted_GetRef();
	Garment.Id = TEXT("cape");
	Garment.Rest.Add(FVector(12,20,42));
	auto& Pin = Garment.Pins.AddDefaulted_GetRef();
	Pin.Driver = TEXT("jaw");
	Pin.Weight = .7f;
	TestFalse(TEXT("Reject invalid vertex selection"),RebindPin(*P,"cape",1,"root"));
	if (!TestTrue(TEXT("Rebind at scaled rest"),RebindPin(*P,"cape",0,"root"))) return false;
	TestTrue(TEXT("Bind offset preserves scale"),Pin.Offset.Equals(FVector(6,10,21)) && Pin.Weight == .7f);
	if (!EAnimInteraction::CanUndo(P)) return false;
	GEditor->UndoTransaction();
	const auto& Restored = P->Garments[0].Pins[0];
	TestTrue(TEXT("Undo restores one pin"),Restored.Driver == "jaw" && Restored.Offset.IsNearlyZero() && Restored.Weight == .7f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimNativeInteraction, "UnrealExtendedAnimation.Editor.NativeInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimNativeInteraction::RunTest(const FString& Parameters)
{
	auto* Program = NewObject<UEAnimMotionProgram>(GetTransientPackage(),NAME_None,RF_Transactional);
	Program->Bank = NewObject<UEAnimMotionBank>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*NewObject<UEAnimRigBinding>(),*Program->Bank,true,Error) ||
		!EAnimEditor::FillStarter(*Program)) return false;
	auto& Cue = Program->Cues.AddDefaulted_GetRef();
	Cue.Id = TEXT("window");
	Cue.State = Program->Entry;
	Cue.Time = .2;
	Cue.End = .6;
	Cue.bWindow = true;
	auto Preview = MakeShared<FEAnimPreview>();
	if (!Preview->Compile(Program,NAME_None)) return false;
	FName Committed;
	const auto Timeline = EAnimEditor::MakeTimeline(Program,Preview,[&](FName Id){ Committed = Id; });
	const FGeometry Geometry = FGeometry::MakeRoot(FVector2f(1000,94),FSlateLayoutTransform());
	const TSet<FKey> Pressed{EKeys::LeftMouseButton};
	auto Mouse = [&](double X)
	{
		return FPointerEvent(0,FVector2D(X,27),FVector2D(X,27),Pressed,EKeys::LeftMouseButton,0,FModifierKeysState());
	};
	TestTrue(TEXT("Begin window edge drag"),Timeline->OnMouseButtonDown(Geometry,Mouse(600)).IsEventHandled());
	for (int32 Step = 1; Step <= 10; ++Step) Timeline->OnMouseMove(Geometry,Mouse(600+Step*10));
	TestEqual(TEXT("Drag has no intermediate asset writes"),Cue.End,.6);
	Timeline->OnMouseButtonUp(Geometry,Mouse(700));
	TestTrue(TEXT("Release commits chosen endpoint"),Committed == Cue.Id && FMath::IsNearlyEqual(Cue.End,.7,1.e-6));
	if (!EAnimInteraction::CanUndo(Program)) return false;
	GEditor->UndoTransaction();
	TestEqual(TEXT("One undo restores entire drag"),Program->Cues[0].End,.6);

	auto& App = FSlateApplication::Get();
	auto OldFocus = App.GetKeyboardFocusedWidget();
	const auto Window = SNew(SVirtualWindow).Size(FVector2D(400,100));
	Window->SetIsFocusable(true);
	TSharedPtr<SEditableTextBox> First, Second;
	int32 Commits = 0;
	Window->SetContent(SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[SAssignNew(First,SEditableTextBox)
			.OnTextCommitted_Lambda([&](const FText& Value,ETextCommit::Type)
			{
				++Commits;
				Program->Rules[0].Priority = FCString::Atoi(*Value.ToString());
			})]
		+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Second,SEditableTextBox)
			.OnTextCommitted_Lambda([&](const FText& Value,ETextCommit::Type)
			{
				++Commits;
				Program->Rules[1].Priority = FCString::Atoi(*Value.ToString());
			})]);
	App.RegisterVirtualWindow(Window);
	ON_SCOPE_EXIT
	{
		EAnimEditor::CommitFocusedField();
		App.UnregisterVirtualWindow(Window);
		if (OldFocus) App.SetKeyboardFocus(OldFocus);
	};
	Window->SlatePrepass(1.f);
	App.SetKeyboardFocus(First);
	if (!TestTrue(TEXT("Focus first input"),First->HasKeyboardFocus() || First->HasFocusedDescendants())) return false;
	App.ProcessKeyCharEvent(FCharacterEvent('7',FModifierKeysState(),0,false));
	const auto Tab = FKeyEvent(EKeys::Tab,FModifierKeysState(),0,false,0,0);
	App.ProcessKeyDownEvent(Tab);
	App.ProcessKeyUpEvent(Tab);
	if (!TestTrue(TEXT("Tab moves focus"),Second->HasKeyboardFocus() || Second->HasFocusedDescendants())) return false;
	TestEqual(TEXT("Tab commits first field"),Program->Rules[0].Priority,7);
	App.ProcessKeyCharEvent(FCharacterEvent('9',FModifierKeysState(),0,false));
	EAnimEditor::CommitFocusedField();
	if (!TestTrue(TEXT("First action compiles"),Preview->Compile(Program,NAME_None))) return false;
	TestEqual(TEXT("First action sees new value"),Preview->Program->Rules[1].Priority,9);
	TestEqual(TEXT("One commit per focus change"),Commits,2);
	return true;
}
#endif
