// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimRecords.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimAssets.h"
#include "EAnimCapture.h"
#include "EAnimGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EAnimPreview.h"
#include "EAnimToolkit.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimEditorRecordsTest, "UnrealExtendedAnimation.Editor.RecordTransactions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimEditorRecordsTest::RunTest(const FString& Parameters)
{
	using namespace EAnimEditor;
	auto* Program = NewObject<UEAnimMotionProgram>(GetTransientPackage(),NAME_None,RF_Transactional);
	auto* Bank = NewObject<UEAnimMotionBank>();
	auto* Rig = NewObject<UEAnimRigBinding>();
	Program->Bank = Bank;
	FString Error;
	if (!TestTrue(TEXT("Build fixture"), FEAnimMotion::MakeFixture(*Rig,*Bank,true,Error))) return false;
	if (!TestTrue(TEXT("Bank to starter"), FillStarter(*Program))) return false;
	TestFalse(TEXT("Do not overwrite populated draft"), FillStarter(*Program));
	const auto RuleId = Program->Rules[0].Id;
	const FName Parallel = Connect(*Program, TEXT("move"), TEXT("reach"));
	TestFalse(TEXT("Parallel transition has a distinct ID"), Parallel == RuleId);
	const FName Cue = TriggerAt(*Program,RuleId,.25);
	TestFalse(TEXT("Cue created from rule"), Cue.IsNone());
	const auto Dependencies = Links(Program,TEXT("States"),TEXT("move"));
	TestTrue(TEXT("State dependencies include entry, rules and cue"), Dependencies.Descriptions.Num() >= 5);
	Change(Program,TEXT("States"),TEXT("move"),EChange::Remove,NAME_None,&Dependencies);
	TestTrue(TEXT("Incident transitions deleted"), Program->Rules.IsEmpty());
	TestTrue(TEXT("Orphan cues deleted"), Program->Cues.IsEmpty());
	const auto* Transactor = GEditor->Trans.Get();
	const int32 Last = Transactor ? Transactor->GetQueueLength()-1 : INDEX_NONE;
	if (Last >= 0 && Transactor->GetUndoCount() == 0 && Transactor->GetTransaction(Last)->ContainsObject(Program))
	{
		GEditor->UndoTransaction();
		TestEqual(TEXT("One Undo restores all transitions"), Program->Rules.Num(), 3);
		TestEqual(TEXT("One Undo restores cue"), Program->Cues.Num(), 1);
		TestEqual(TEXT("Entry restored"), Program->Entry, FName("move"));
		GEditor->RedoTransaction();
		TestTrue(TEXT("Redo deletes incident transitions"), Program->Rules.IsEmpty());
		GEditor->UndoTransaction();
	}
	else AddInfo(TEXT("No transactor available for undo in this context."));
	const FName A = Change(Program,"Masks",NAME_None,EChange::Add);
	TestTrue(TEXT("Feather chain"), EAnimEditor::Paint(*Program,A,2,1,true,false));
	TestTrue(TEXT("Mirror through the rig map"), EAnimEditor::Paint(*Program,A,2,1,false,true));
	TestEqual(TEXT("Mirrored descendant"), Program->Masks[0].Weights.FindRef("hand_r"),.5f);
	const FName B = Change(Program,"Masks",A,EChange::Duplicate);
	EAnimEditor::Paint(*Program,B,2,0,false,false);
	TestEqual(TEXT("Independent mask"), Program->Masks[0].Weights.FindRef("upper_arm_l"),1.f);
	Program->Layers.AddDefaulted_GetRef().Mask = A;
	auto Refs = Links(Program,"Masks",A);
	Change(Program,"Masks",A,EChange::Remove,NAME_None,&Refs);
	TestEqual(TEXT("Reject orphaning a mask"), Program->Masks.Num(), 2);
	Change(Program,"Masks",A,EChange::Remove,B,&Refs);
	TestEqual(TEXT("Rewire all users"), Program->Layers[0].Mask,B);
	for (const FName List : Lists(Program))
	{
		const FName Id = Change(Program,List,NAME_None,EChange::Add);
		const FName Copy = Change(Program,List,Id,EChange::Duplicate);
		TestTrue(TEXT("Independent IDs for each array"), Id != Copy && !Copy.IsNone());
		Change(Program,List,Copy,EChange::Earlier);
		TestTrue(TEXT("IDs survive reorder"), Ids(Program,List).Contains(Copy));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimEditorPreviewTest, "UnrealExtendedAnimation.Editor.PreviewReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimEditorPreviewTest::RunTest(const FString& Parameters)
{
	auto* Factory = NewObject<UEAnimMotionProgramFactory>();
	auto* Program = CastChecked<UEAnimMotionProgram>(Factory->FactoryCreateNew(UEAnimMotionProgram::StaticClass(),
		GetTransientPackage(),NAME_None,RF_Transient,nullptr,nullptr));
	Program->Bank = NewObject<UEAnimMotionBank>();
	auto* Rig = NewObject<UEAnimRigBinding>();
	FString Error;
	if (!TestTrue(TEXT("Build fixture"),FEAnimMotion::MakeFixture(*Rig,*Program->Bank,true,Error))) return false;
	if (!TestTrue(TEXT("Create draft"),EAnimEditor::FillStarter(*Program))) return false;
	EAnimEditor::TriggerAt(*Program,Program->Rules[0].Id,.25);
	FEAnimPreview Preview;
	if (!TestTrue(TEXT("Compile"),Preview.Compile(Program,NAME_None))) return false;
	Preview.Scrub(.50);
	TestEqual(TEXT("Trigger changes state"), Preview.Player.CurrentState(),FName("reach"));
	TestEqual(TEXT("Pose covers all joints"), Preview.Pose.Num(),Rig->Joints.Num());
	Preview.Compare(false);
	TestTrue(TEXT("Compare direct and warm samples"),Preview.Report.Contains(TEXT("match")));
	TestTrue(TEXT("Scheduler inspection includes choice counts and rejection diagnostics"),
		Preview.Report.Contains(TEXT("predicted")) && Preview.Report.Contains(TEXT("selected")) &&
		Preview.Report.Contains(TEXT("First rejection")));
	auto* Previous = Preview.Program.Get();
	Rig->Roles[0].Joint = TEXT("missing_joint");
	TestFalse(TEXT("Reject broken binding"),Preview.Compile(Program,NAME_None));
	TestTrue(TEXT("Keep last valid output"),Previous == Preview.Program.Get());
	Preview.Scrub(.10);
	TestEqual(TEXT("Earlier timeline position"),Preview.Player.CurrentState(),FName("move"));
	Rig->Roles[0].Joint = TEXT("root");
	TestTrue(TEXT("Repair"),Preview.Compile(Program,NAME_None));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimWorkspaceConstruction, "UnrealExtendedAnimation.Editor.Workspace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimWorkspaceConstruction::RunTest(const FString& Parameters)
{
	auto* Program = NewObject<UEAnimMotionProgram>();
	Program->Bank = NewObject<UEAnimMotionBank>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*NewObject<UEAnimRigBinding>(),*Program->Bank,true,Error)) return false;
	if (!EAnimEditor::FillStarter(*Program)) return false;
	for (UObject* Asset : TArray<UObject*>{ Program, Program->Bank.Get(), Program->Bank->Rig.Get(), NewObject<UEAnimQualityProfile>(), NewObject<UEAnimPart>() })
	{
		const auto Screen = EAnimEditor::Workspace(Asset,{});
		Screen->SlatePrepass(1.f);
		TestTrue(TEXT("Native workspace measures"), Screen->GetDesiredSize().X > 0);
	}
	Program->Rules[0].BlendSeconds = .07;
	Program->Rules[0].Curve = EEAnimBlend::Linear;
	FEAnimGraphView View;
	View.Create(*Program,[Program](FName From,FName To){ EAnimEditor::Connect(*Program,From,To); },
		[](FName,FName){});
	auto& Nodes = View.Graph->Nodes;
	if (!TestEqual(TEXT("Two states and two transition nodes"),Nodes.Num(),4)) return false;
	const auto* Schema = View.Graph->GetSchema();
	if (!TestNotNull(TEXT("Native graph schema"),Schema)) return false;
	TestFalse(TEXT("Disallow two output pins"),Schema->TryCreateConnection(Nodes[0]->Pins[1],Nodes[1]->Pins[1]));
	TestTrue(TEXT("Drag from input to output"),Schema->TryCreateConnection(Nodes[1]->Pins[0],Nodes[0]->Pins[1]));
	if (!TestEqual(TEXT("One accepted link creates one rule"),Program->Rules.Num(),3)) return false;
	const auto& Added = Program->Rules.Last();
	TestEqual(TEXT("Preserve source"),Added.From,Program->States[0].Id);
	TestEqual(TEXT("Preserve destination"),Added.To,Program->States[1].Id);
	TestTrue(TEXT("A new rule blends like its neighbour into the same state"),Added.BlendSeconds == .07 && Added.Curve == EEAnimBlend::Linear);
	TestTrue(TEXT("Parallel trigger remains independent"),Added.Trigger != Program->Rules[0].Trigger);
	View.Rebuild(*Program);
	if (!TestEqual(TEXT("Table projects back to graph"),Nodes.Num(),5)) return false;
	TestTrue(TEXT("Projection retains both edges"),Nodes[0]->Pins[1]->LinkedTo.Num() == 2 &&
		Nodes[1]->Pins[0]->LinkedTo.Num() == 2);
	View.Graph->Connect = nullptr;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimCaptureTest, "UnrealExtendedAnimation.Editor.PinnedReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimCaptureTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Scene;
	auto* Subsystem = Scene.GetWorld()->GetSubsystem<UEAnimSubsystem>();
	if (!Subsystem) return false;
	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	auto* Part = NewObject<UEAnimPart>();
	FString Error;
	if (!EAnimEditor::FillExample(*Program,*NewObject<UEAnimRigBinding>(),*NewObject<UEAnimMotionBank>(),*Part,true,Error))
		{ AddError(Error); return false; }
	auto& Entry = Program->Cues.AddDefaulted_GetRef();
	Entry.Id = TEXT("start_reach");
	Entry.State = TEXT("reach");
	Entry.Time = 0;
	auto& Contact = Program->Constraints.AddDefaulted_GetRef();
	Contact.Id = TEXT("grasp");
	Contact.Joint = TEXT("hand_r");
	Contact.Target = FVector(30,25,120);
	FEFResult Result;
	const auto H = Subsystem->Acquire(Program.Get(),EEAnimDriver::Program,Result);
	if (!H.IsSet()) { AddError(Result.ToString()); return false; }
	// Exercise the real packet packer without registering a scene proxy.
	TStrongObjectPtr<UEAnimPlaybackComponent> Host(NewObject<UEAnimPlaybackComponent>());
	Host->Active.Handle = H;
	Host->Surface = NewObject<UEAnimSurfaceComponent>();
	if (!Host->Surface->Configure(Program->Bank,{Part},Error)) { AddError(Error); return false; }
	auto Present = [&]()
	{
		FEAnimSurfaceFrame Frame;
		const auto* Runtime = Subsystem->Inspect(H);
		return Runtime && Runtime->BuildSurfaceFrame(Frame) && Host->Surface->SubmitFrame(Frame,Error);
	};
	auto Capture = MakeShared<FEAnimCapture>();
	if (!TestTrue(TEXT("Arm a specific lifetime"),Capture->Begin(Subsystem,H,Host.Get()))) return false;
	const auto Token = Subsystem->Play(H,NAME_None);
	Host->Active = Token;
	TestTrue(TEXT("Initial packet"),Present());
	Subsystem->Advance(H,.6);
	TestTrue(TEXT("Step packet"),Present());
	Subsystem->Seek(Token,.3);
	TestTrue(TEXT("Seek packet"),Present());
	FEAnimStep Input;
	Input.Handle = H;
	Input.Seconds = .45;
	Input.Trigger = TEXT("Hit");
	Subsystem->Submit(Input);
	TestTrue(TEXT("Triggered packet"),Present());
	Subsystem->Release(H);
	const auto Reused = Subsystem->Acquire(Program.Get(),EEAnimDriver::Program,Result);
	Subsystem->Play(Reused,NAME_None);
	Subsystem->Advance(Reused,.8);
	Subsystem->Release(Reused);
	if (!TestEqual(TEXT("Ignore recycled slot"),Capture->Samples.Num(),4)) return false;
	// A later asset edit must leave the captured revision intact.
	Program->Rules.Reset();
	FString Fixture;
	Capture->Replay(true,&Fixture);
	TestTrue(TEXT("Captured inputs, seek and events reproduce"),Capture->Snapshot->Report.Contains(TEXT("match")));
	const auto& Last = Capture->Samples.Last();
	TestTrue(TEXT("Triggered entry precedes stepped events"),Last.Events.Num() >= 3 && Last.Events[0].Id == "start_reach");
	TestTrue(TEXT("Parallel tracks, contact, window and owner"),Last.Tracks.Num() == 2 && Last.Contacts.Contains("grasp") &&
		Last.Windows.Contains("grip") && Last.Claims.Contains("tool"));
	TestTrue(TEXT("Real packet age and no fabricated GPU observations"),Last.bSurface && Last.Surface.Revision > 1 &&
		Last.PoseAgeMs >= 0 && Last.Passes.IsEmpty());
	TSharedPtr<FJsonObject> Data;
	if (!TestTrue(TEXT("Read exported fixture"),FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Fixture),Data) &&
		Data.IsValid() && Data->GetArrayField(TEXT("commands")).Num() == 4)) return false;
	const auto Row = Data->GetArrayField(TEXT("commands")).Last()->AsObject();
	TestTrue(TEXT("Export clocks, input events, telemetry, scheduler decisions"),
		Row->GetArrayField(TEXT("expectedEvents")).Num() == Last.Events.Num() &&
		Row->GetArrayField(TEXT("expectedTracks")).Num() == 2 &&
		Row->GetObjectField(TEXT("contactErrorCm"))->HasField(TEXT("grasp")) &&
		Row->GetObjectField(TEXT("surface"))->HasField(TEXT("observedPoseAgeMs")) &&
		Row->HasField(TEXT("selectedShared")) && Row->HasField(TEXT("rejected")));
	Capture->Samples[2].State = TEXT("fault");
	Capture->Samples[3].Windows.Reset();
	Capture->Replay(true,&Fixture);
	TestTrue(TEXT("Stop at first mismatched state"),Capture->Snapshot->Report.Contains(TEXT("sample 2")));
	Data.Reset();
	TestTrue(TEXT("Export earliest failing sample"),FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Fixture),Data) &&
		Data.IsValid() && Data->GetNumberField(TEXT("firstDivergence")) == 2 &&
		Data->GetStringField(TEXT("firstDifference")).Contains(TEXT("fault"),ESearchCase::IgnoreCase));
	Capture->Samples[1].Pose[0].AddToTranslation(FVector(1,0,0));
	Capture->Replay(false);
	TestTrue(TEXT("Earlier pose error names the joint"),Capture->Snapshot->Report.Contains(TEXT("sample 1")) &&
		Capture->Snapshot->Report.Contains(TEXT("Joint")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimRolePreviewTest, "UnrealExtendedAnimation.Editor.RolePreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimRolePreviewTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
	FString Error;
	if (!EAnimEditor::FillExample(*Program,*NewObject<UEAnimRigBinding>(),*NewObject<UEAnimMotionBank>(),*Part,true,Error))
		{ AddError(Error); return false; }
	auto AddRole = [&](FName Id,FName State,double Beat)
	{
		auto& Role = Program->Roles.AddDefaulted_GetRef();
		Role.Id = Role.Claim = Id;
		Role.State = State;
		Role.Socket = TEXT("tool");
		Role.Beat = Beat;
		Role.Anchor.SetLocation(FVector(25,10,125));
		Role.Variant = TEXT("right");
	};
	AddRole("giver","move",.5);
	AddRole("receiver","reach",.45);
	AddRole("observer","move",.4);
	Program->Roles.Last().bRequired = false;
	Program->Roles.Last().Claim = TEXT("giver");
	FEAnimPreview Preview;
	Preview.bShowRoles = true;
	if (!TestTrue(TEXT("Compile handoff"),Preview.Compile(Program.Get(),NAME_None))) return false;
	TestTrue(TEXT("Competing optional writer rejected"),Preview.Participants.IsEmpty() && Preview.Report.Contains(TEXT("observer")));
	Preview.Omitted.Add("observer");
	Preview.OfferedVariants.Add("receiver","left");
	Preview.Scrub(.3);
	TestTrue(TEXT("Reject wrong variant"),Preview.Participants.IsEmpty() && Preview.Report.Contains(TEXT("receiver")));
	Preview.OfferedVariants.Reset();
	Preview.Scrub(.3);
	TArray<FEAnimSurfaceFrame> Frames;
	if (!TestTrue(TEXT("First owner before transfer"),Preview.BuildRoleFrames(Frames) &&
		Frames.Num() == 2 && Frames[0].InstanceId == 1 && Preview.SceneOwner == "giver")) { AddError(Preview.Report); return false; }
	const auto Approach = Preview.AttachmentSockets.FindRef("giver");
	Preview.Scrub(.5);
	if (!TestTrue(TEXT("Recipient owns shared prop at transfer"),Preview.BuildRoleFrames(Frames) &&
		Frames.Num() == 2 && Frames[0].InstanceId == 2 && Preview.SceneOwner == "receiver" && Preview.AttachmentSection == "tool")) return false;
	const auto Handoff = Preview.AttachmentSockets.FindRef("giver");
	TestTrue(TEXT("Approach moves and sockets meet at authored beats"),!Approach.Equals(Handoff,.01) &&
		Handoff.Equals(Preview.AttachmentSockets.FindRef("receiver"),1.e-4) &&
		Handoff.GetLocation().Equals(Program->Roles[0].Anchor.GetLocation(),1.e-4));
	auto* Body = FEAnimPreview::WithoutAttachment(*Part,Preview.AttachmentSection);
	if (!TestTrue(TEXT("Hide prop only on transient peers"),Body && Body->Sections.Num() == 1 &&
		Body->Validate(*Preview.Rig,Error) && Part->Sections.Num() == 2)) return false;
	auto* Surface = NewObject<UEAnimSurfaceComponent>();
	TestTrue(TEXT("Peer packet packs"),Surface->Configure(Preview.Bank.Get(),{Body},Error) &&
		Surface->SubmitFrame(Frames[1],Error));
	TestTrue(TEXT("Owner packet packs"),Surface->Configure(Preview.Bank.Get(),{Part.Get()},Error) &&
		Surface->SubmitFrame(Frames[0],Error));
	Preview.bCancelScene = true;
	Preview.Scrub(.8);
	TestTrue(TEXT("A cancellation on the beat keeps the first owner"),Preview.SceneOwner == "giver" && Preview.Participants.Num() == 2 &&
		Preview.Report.Contains(TEXT("Cancelled")));
	Preview.CancelAt = .6;
	Preview.Scrub(.55);
	TestTrue(TEXT("Nothing is cancelled before its time"),Preview.SceneOwner == "receiver" && !Preview.Report.Contains(TEXT("Cancelled")));
	Preview.Scrub(.6);
	const auto Stopped = Preview.AttachmentSockets.FindRef("receiver");
	Preview.Scrub(.9);
	TestTrue(TEXT("A later cancellation keeps the transfer and holds the pose"),Preview.SceneOwner == "receiver" &&
		Stopped.Equals(Preview.AttachmentSockets.FindRef("receiver"),1.e-6));
	Preview.bCancelScene = false;
	Preview.Scrub(.9);
	TestFalse(TEXT("A continued scene moves on"),Stopped.Equals(Preview.AttachmentSockets.FindRef("receiver"),1.e-3));
	Program->Roles[1].Anchor.AddToTranslation(FVector(8,0,0));
	TestTrue(TEXT("Reject impossible transfer without partial publication"),Preview.Compile(Program.Get(),NAME_None) &&
		Preview.Participants.IsEmpty() && Preview.SceneOwner.IsNone() && Preview.Report.Contains(TEXT("Impossible contact")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimTemplateTest, "UnrealExtendedAnimation.Editor.TemplatesAndProviders",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimTemplateTest::RunTest(const FString& Parameters)
{
	for (const bool bCharacter : {true,false})
	{
		TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
		TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
		FString Error;
		if (!EAnimEditor::FillExample(*Program,*NewObject<UEAnimRigBinding>(),*NewObject<UEAnimMotionBank>(),*Part,bCharacter,Error))
		{
			AddError(Error);
			return false;
		}
		FEAnimPreview Preview;
		if (!TestTrue(TEXT("Template compiles"),Preview.Compile(Program.Get(),NAME_None))) return false;
		Preview.Scrub(.45);
		TestEqual(TEXT("Live track count"),Preview.Player.GetTracks().Num(),bCharacter ? 2 : 1);
		if (!bCharacter) continue;
		TestTrue(TEXT("Layer owns prop window"), Preview.Player.Claims.Contains("tool"));
		Preview.Issue(TEXT("Hit"));
		Preview.Scrub(.8);
		Preview.Compare(false);
		TestTrue(TEXT("Injected commands replay"), Preview.Report.Contains(TEXT("match")));
		auto& Owner = Program->Roles.AddDefaulted_GetRef();
		Owner.Id = TEXT("owner");
		Owner.State = TEXT("move");
		Owner.Socket = TEXT("tool");
		auto& Receiver = Program->Roles.AddDefaulted_GetRef();
		Receiver.Id = TEXT("receiver");
		Receiver.State = TEXT("reach");
		Receiver.Anchor.SetTranslation(FVector(90,0,0));
		Preview.bShowRoles = true;
		if (!TestTrue(TEXT("Paired scene compiles"),Preview.Compile(Program.Get(),NAME_None))) return false;
		Preview.Scrub(.45);
		TestEqual(TEXT("Aligned roles"), Preview.Participants.Num(),2);
		Preview.NetworkTrial();
		TestTrue(TEXT("Recovered network gap"), Preview.Report.Contains(TEXT("Gap repaired")));
		TestFalse(TEXT("No replay mismatch"), Preview.Report.Contains(TEXT("Mismatch")));
	}
	return true;
}
#endif
