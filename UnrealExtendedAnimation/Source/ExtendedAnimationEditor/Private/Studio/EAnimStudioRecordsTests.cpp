// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/EAnimStudioRecords.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Studio/EAnimStudioContext.h"
#include "Layout/Children.h"
#include "Curves/CurveFloat.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"

namespace EAnimStudio::RecordsPrivate
{
	TBitArray<> FocusMaskBranches(const UEAnimRigBinding&,int32);
	bool SetRoleJoint(TSharedRef<FStudioContext>,UEAnimRigBinding*,FName,FName,FName);
	bool SetLayerComposition(TSharedRef<FStudioContext>,UEAnimMotionProgram*,FName,EEAnimLayerMode,bool);
	bool SetGarmentSphere(TSharedRef<FStudioContext>,UEAnimMotionProgram*,FName,int32,FVector4,FVector4);
	TOptional<double> RecoveryTime(const FEAnimPreview&,int32);
	double SceneMarkerTime(double,double,double,double,double);
	TArray<int32> MaskJointOrder(const UEAnimRigBinding&,TArray<int32>&,TBitArray<>&);
	int32 ClothGridWidth(const FEAnimGarment&,int32,int32);
	bool PaintClothPins(TSharedRef<FStudioContext>,UEAnimMotionProgram*,FName,const TSet<int32>&,bool);
	bool SampleWarp(const FEAnimPreview&,FName,bool,TArray<TArray<FVector2D>>&);
	bool EditFaceKey(TSharedRef<FStudioContext>,UEAnimMotionProgram*,FName,int32,int32,FVector2D,FVector2D,bool);
	bool MakeClothGrid(FEAnimGarment&,const UEAnimRigBinding&,int32,int32,float);
	FString CueRoute(const UEAnimMotionProgram&,const FEAnimCue&,const TMap<FName,float>&);
	bool AtlasSample(const FEAnimTake&,double,int32&,FEAnimKeyAddress&,double&);
	bool SetJointWeight(TSharedRef<FStudioContext>,UEAnimMotionProgram*,FName,FName,float,float);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioRecordPanels, "UnrealExtendedAnimation.Editor.Studio.RecordPanels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimStudioRecordPanels::RunTest(const FString&)
{
	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
	FString Error;
	if (!EAnimEditor::FillExample(*Program, *NewObject<UEAnimRigBinding>(), *NewObject<UEAnimMotionBank>(), *Part, true, Error))
	{
		AddError(Error);
		return false;
	}
	auto Context = MakeShared<EAnimStudio::FStudioContext>();
	Context->Root = Context->Program = Program.Get();
	Context->Bank = Program->Bank.Get();
	Context->Part = Part.Get();
	Context->Rig = Context->Bank->Rig.Get();
	Context->bValid = Context->Preview->Compile(Program.Get(), NAME_None);
	if (!TestTrue(TEXT("A compiled preview is available"), Context->bValid)) return false;
	Context->Preview->Scrub(.45);
	// Check the controls themselves, independent of borders and other layout wrappers.
	const auto ContainsType = [](const auto& Self, const TSharedRef<SWidget>& Widget, FName Type) -> bool
	{
		if (Widget->GetType() == Type) return true;
		FChildren* Children = Widget->GetChildren();
		for (int32 Child = 0; Children && Child < Children->Num(); ++Child)
			if (Self(Self,Children->GetChildAt(Child),Type)) return true;
		return false;
	};
	auto Measure = [&](FName Screen, FName List, UObject* Owner)
	{
		Context->Screen = Screen;
		Context->Asset = Owner;
		Context->List = List;
		auto Ids = EAnimEditor::Ids(Owner, List);
		Context->Id = Ids.IsEmpty() ? NAME_None : Ids[0];
		auto Widget = EAnimStudio::Records(Context);
		Widget->SlatePrepass(1.f);
		TestTrue(Screen.ToString() + TEXT(" has a measurable layout"), Widget->GetDesiredSize().X > 0);
		TestTrue(Screen.ToString() + TEXT(" has a record filter"), ContainsType(ContainsType,Widget,"SSearchBox"));
		TestTrue(Screen.ToString() + TEXT(" has a scrollable body"), ContainsType(ContainsType,Widget,"SScrollBox"));
		TestTrue(Screen.ToString() + TEXT(" has action buttons"), ContainsType(ContainsType,Widget,"SButton"));
		if (Screen == "face") TestTrue(TEXT("Face value controls and curve chart are exposed"),
			ContainsType(ContainsType,Widget,"SLayerWeight") && ContainsType(ContainsType,Widget,"SRecordPlot"));
		if (Screen == "cloth") TestTrue(TEXT("Garment topology is available to inspect"),ContainsType(ContainsType,Widget,"SRecordPlot"));
		if (Screen == "bank") TestTrue(TEXT("Bank exposes packed plane controls"), ContainsType(ContainsType,Widget,"SMotionAtlasStrip"));
		if (Screen == "mask") TestTrue(TEXT("Joint weights are directly editable"), ContainsType(ContainsType,Widget,"SLayerWeight"));
		TestTrue(Screen.ToString() + TEXT(" preserves authored rows on open"), Ids == EAnimEditor::Ids(Owner, List));
	};
	Measure("rig", "Roles", Context->Rig);
	Measure("rig", "Joints", Context->Rig);
	Measure("rig", "Sockets", Context->Rig);
	Measure("bank", "Takes", Context->Bank);
	Measure("parts", "Parts", Context->Bank);
	Measure("parts", "Sections", Context->Part);
	Measure("rules", "Rules", Context->Program);
	Measure("layers", "Layers", Context->Program);
	Measure("time", "Cues", Context->Program);
	Measure("mask", "Masks", Context->Program);
	TestTrue(TEXT("Opening panels preserves playback windows"), Context->Preview->Player.Claims.Contains("tool"));

	// Invalid drafts are still editable while the last good playback snapshot remains active.
	Context->bValid = false;
	Program->Constraints.AddDefaulted_GetRef().Id = "NewContact";
	Program->Roles.AddDefaulted_GetRef().Id = "NewRole";
	Program->Bodies.AddDefaulted_GetRef().Id = "NewBody";
	Program->Channels.AddDefaulted_GetRef().Id = "NewChannel";
	auto& Garment = Program->Garments.AddDefaulted_GetRef();
	Garment.Id = "NewGarment";
	Garment.Rest = {FVector::ZeroVector, FVector::RightVector, FVector::UpVector};
	Garment.Seams.Emplace(0, 1);
	Measure("ik", "Constraints", Context->Program);
	Measure("scene", "Roles", Context->Program);
	Measure("physics", "Bodies", Context->Program);
	Measure("face", "Channels", Context->Program);
	Measure("cloth", "Garments", Context->Program);
	TestTrue(TEXT("Pin map does not alter an unpinned garment"), Garment.Pins.IsEmpty());
	TestTrue(TEXT("Last good playback is independent of drafts"), Context->Preview->Program->Garments.IsEmpty());
	// Preview visibility must be isolated per slot, including the standalone part.
	auto& Preview = *Context->Preview;
	TStrongObjectPtr<UEAnimPart> Geometry(NewObject<UEAnimPart>());
	Geometry->Indices = {0,1,2,3,4,5};
	Geometry->Sections.SetNum(2);
	Geometry->Sections[0].Id = "Coat";
	Geometry->Sections[0].NumTriangles = 1;
	Geometry->Sections[1].Id = "Belt";
	Geometry->Sections[1].FirstIndex = 3;
	Geometry->Sections[1].NumTriangles = 1;
	TestTrue(TEXT("No visibility override reuses source"),EAnimEditor::VisibleGeometry(Preview,"Body",*Geometry) == Geometry.Get());
	Preview.SetSectionVisible("Body","Coat",false);
	const uint64 Revision = Preview.AppearanceRevision;
	Preview.SetSectionVisible("Body","Coat",false);
	TestEqual(TEXT("No-op does not rebuild the surface"),Preview.AppearanceRevision,Revision);
	TestFalse(TEXT("Hidden section in selected slot"),Preview.SectionVisible("Body","Coat"));
	TestTrue(TEXT("Independent equipment slot"),Preview.SectionVisible("Armor","Coat"));
	TestTrue(TEXT("Standalone view is independent"),Preview.SectionVisible(NAME_None,"Coat"));
	auto* Filtered = EAnimEditor::VisibleGeometry(Preview,"Body",*Geometry);
	if (TestNotNull(TEXT("Remaining equipment remains drawable"),Filtered))
	{
		TestTrue(TEXT("Filtering occurs on a copy"),Filtered != Geometry.Get());
		TestTrue(TEXT("Visible section index range is compacted"),Filtered->Sections.Num() == 1 && Filtered->Sections[0].Id == "Belt" &&
			Filtered->Sections[0].FirstIndex == 0 && Filtered->Indices.Num() == 3 && Filtered->Indices[0] == 3 && Filtered->Indices[2] == 5);
	}
	Preview.SetSectionVisible("Body","Belt",false);
	TestNull(TEXT("Unequipping the slot produces no geometry"),EAnimEditor::VisibleGeometry(Preview,"Body",*Geometry));
	TestTrue(TEXT("Source ranges remain intact"),Geometry->Sections.Num() == 2 && Geometry->Sections[1].FirstIndex == 3 && Geometry->Indices.Num() == 6);
	Preview.SetSectionVisible("Body","Coat",true);
	Preview.SetSectionVisible("Body","Belt",true);
	TestTrue(TEXT("Re-equipping restores the source"),EAnimEditor::VisibleGeometry(Preview,"Body",*Geometry) == Geometry.Get());

	// Exercise section edits routed through a program-owned bank slot.
	auto& Slot = Context->Bank->Parts.AddDefaulted_GetRef();
	Slot.Id = "LinkedSlot";
	Slot.Part = Part.Get();
	Context->Asset = Context->Bank;
	Context->Id = Slot.Id;
	Context->List = "Parts";
	Context->Screen = "parts";
	Part->Sections.Reset();
	Part->Sections.AddDefaulted_GetRef().Id = "First";
	Part->Sections.AddDefaulted_GetRef().Id = "Second";
	Context->PartSections.Add(Slot.Id,"DeletedSection");
	TestEqual(TEXT("Missing selection falls back to first"),EAnimStudio::SelectedSection(*Context,Slot.Id,*Part),FName("First"));
	Context->PartSections.Add(Slot.Id,"Second");
	auto* Material = UMaterial::GetDefaultMaterial(MD_Surface);
	TestFalse(TEXT("Stale picker cannot modify another section"),EAnimStudio::SetSectionMaterial(*Context,Slot.Id,Part.Get(),"First",Material));
	TestTrue(TEXT("Linked material edit succeeds"),EAnimStudio::SetSectionMaterial(*Context,Slot.Id,Part.Get(),"Second",Material));
	TestTrue(TEXT("Only selected part section changed"),Part->Sections[0].Material == nullptr && Part->Sections[1].Material == Material);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioMarkerEditing,"UnrealExtendedAnimation.Editor.Studio.MarkerEditing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimStudioMarkerEditing::RunTest(const FString&)
{
	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
	FString Error;
	if (!EAnimEditor::FillExample(*Program,*NewObject<UEAnimRigBinding>(),*NewObject<UEAnimMotionBank>(),*Part,true,Error))
	{
		AddError(Error);
		return false;
	}
	auto C = MakeShared<EAnimStudio::FStudioContext>();
	C->Root = C->Program = Program.Get();
	C->Asset = C->Bank = Program->Bank.Get();
	C->Screen = "bank";
	C->List = "Takes";
	auto& First = C->Bank->Takes[0];
	auto& Second = C->Bank->Takes[1];
	C->Id = First.Id;
	int32 Refreshes = 0;
	C->Refresh = [&Refreshes]{ ++Refreshes; };

	First.Markers.Reset();
	Second.Markers.Reset();
	TestEqual(TEXT("Empty take"),EAnimStudio::SelectedMarkerIndex(*C,First),INDEX_NONE);
	auto Add = [](FEAnimTake& Row,FName Id,EEAnimMarkerKind Kind,double Time,double End = -1.)
	{
		auto& M = Row.Markers.AddDefaulted_GetRef();
		M.Id = Id;
		M.Kind = Kind;
		M.Time = Time;
		M.End = End;
	};
	Add(First,"Contact",EEAnimMarkerKind::Contact,.1,.5);
	Add(First,"Event",EEAnimMarkerKind::Event,.15);
	TestEqual(TEXT("Event fallback"),EAnimStudio::SelectedMarkerIndex(*C,First),1);
	Add(First,"Transfer",EEAnimMarkerKind::Sync,.2);
	Add(Second,"Transfer",EEAnimMarkerKind::Sync,.4);
	C->TakeMarkers.Add(First.Id,"Removed");
	TestEqual(TEXT("Stale selection uses sync"),EAnimStudio::SelectedMarkerIndex(*C,First),2);
	C->TakeMarkers.Add(First.Id,"Contact");
	TestEqual(TEXT("Explicit selection wins"),EAnimStudio::SelectedMarkerIndex(*C,First),0);
	auto Window = First.Markers[0];
	auto Changed = Window;
	Changed.Time = Window.End;
	TestFalse(TEXT("Equal start and end rejected"),EAnimStudio::EditTakeMarker(*C,C->Bank,First.Id,Window,Changed));
	Changed.Time = .55;
	TestFalse(TEXT("Reversed range rejected"),EAnimStudio::EditTakeMarker(*C,C->Bank,First.Id,Window,Changed));
	Changed = Window;
	Changed.End = First.Duration + .1;
	TestFalse(TEXT("End outside take rejected"),EAnimStudio::EditTakeMarker(*C,C->Bank,First.Id,Window,Changed));
	TestTrue(TEXT("Invalid ranges do not mutate or refresh"),First.Markers[0].Time == .1 && First.Markers[0].End == .5 && !Refreshes);

	TMap<FName,FGuid> Members;
	for (int32 I = 0; I<2; ++I)
	{
		auto& Role = Program->Roles.AddDefaulted_GetRef();
		Role.Id = I ? "Receiver" : "Giver";
		Role.State = Program->States[I].Id;
		Role.Marker = "Transfer";
		Role.Beat = I ? .4 : .2;
		Members.Add(Role.Id,FGuid(1,2,3,4+I));
	}
	const auto Before = First.Markers[2];
	auto After = Before;
	After.Time = .35;
	After.Id = "Handoff";
	Add(Second,"Handoff",EEAnimMarkerKind::Event,.25);
	TestFalse(TEXT("Remote name collision rejects entire edit"),EAnimStudio::EditTakeMarker(*C,C->Bank,First.Id,Before,After));
	TestTrue(TEXT("No partial handoff edits"),First.Markers[2].Id == "Transfer" && Program->Roles[0].Beat == .2 && !Refreshes);
	Second.Markers.Pop();
	C->TakeMarkers.Add(Second.Id,"Transfer");
	if (!TestTrue(TEXT("Apply shared rename and local retime"),EAnimStudio::EditTakeMarker(*C,C->Bank,First.Id,Before,After))) return false;
	TestTrue(TEXT("Both marker names follow the handoff"),First.Markers[2].Id == "Handoff" && Second.Markers[0].Id == "Handoff");
	TestTrue(TEXT("Only the matching local clock moves"),Program->Roles[0].Beat == .35 && Program->Roles[1].Beat == .4);
	TestTrue(TEXT("Both marker selections follow the rename"),C->TakeMarkers.FindRef(First.Id) == "Handoff" && C->TakeMarkers.FindRef(Second.Id) == "Handoff");
	TestFalse(TEXT("A stale commit cannot overwrite the edit"),EAnimStudio::EditTakeMarker(*C,C->Bank,First.Id,Before,After));
	TestEqual(TEXT("One refresh for the whole change"),Refreshes,1);
	TestTrue(TEXT("Marker changes preserve baked validation"),C->Bank->Validate(*C->Bank->Rig,Error));
	FEAnimScene Scene;
	TestTrue(TEXT("Edited marker still starts the handoff"),Scene.Begin(*Program,Members,FGuid(4,3,2,1),1,1,"Giver","Receiver",.45).IsSuccess());

	TestFalse(TEXT("A handoff keeps its marker"),EAnimStudio::RemoveTakeMarker(*C,C->Bank,First.Id,First.Markers[2]));
	TestTrue(TEXT("The refusal names the role"),C->Status.Contains(TEXT("Giver")) && First.Markers.Num() == 3 && Refreshes == 1);
	const auto Unused = First.Markers[1];
	C->TakeMarkers.Add(First.Id,Unused.Id);
	TestTrue(TEXT("A free marker is removed"),EAnimStudio::RemoveTakeMarker(*C,C->Bank,First.Id,Unused));
	TestTrue(TEXT("Its selection goes with it"),First.Markers.Num() == 2 && Refreshes == 2 && !C->TakeMarkers.Contains(First.Id));
	TestFalse(TEXT("A stale removal does nothing"),EAnimStudio::RemoveTakeMarker(*C,C->Bank,First.Id,Unused));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioBankAtlas, "UnrealExtendedAnimation.Editor.Studio.BankAtlas",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimStudioBankAtlas::RunTest(const FString&)
{
	using namespace EAnimStudio::RecordsPrivate;
	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
	FString Error;
	if (!EAnimEditor::FillExample(*Program,*NewObject<UEAnimRigBinding>(),*NewObject<UEAnimMotionBank>(),*Part,true,Error))
	{
		AddError(Error);
		return false;
	}
	auto C = MakeShared<EAnimStudio::FStudioContext>();
	C->Asset = C->Root = C->Program = Program.Get();
	C->Bank = Program->Bank.Get();
	C->Rig = C->Bank->Rig.Get();
	if (!TestTrue(TEXT("The example has baked planes"),C->Bank->Takes.Num() >= 2)) return false;
	int32 Key;
	double Time;
	FEAnimKeyAddress Address;
	for (const auto& Take : C->Bank->Takes)
	{
		for (int32 I=0; I<Take.KeyCount; ++I)
		{
			if (!TestTrue(TEXT("Each cell resolves using the playback sampler"),
				AtlasSample(Take,(I+.5)/Take.KeyCount,Key,Address,Time))) return false;
			TestTrue(TEXT("The hovered cell maps to its own page and row"),
				Key == I && Address.Page == I/Take.RowsPerPage && Address.Row == I%Take.RowsPerPage);
		}
		if (!TestTrue(TEXT("Right boundary resolves to the last stored key"),
			AtlasSample(Take,1.,Key,Address,Time) && Key == Take.KeyCount-1)) return false;
		if (Take.bDuplicateEnd) TestTrue(TEXT("A loop stops before the duplicated endpoint"),Time < Take.Duration);
		else if (Take.Intervals) TestTrue(TEXT("A one-shot includes its final pose"),FMath::IsNearlyEqual(Time,Take.Duration));
		TestFalse(TEXT("Clicks outside the atlas are ignored"),AtlasSample(Take,-.1,Key,Address,Time));
	}
	FEAnimTake Invalid;
	Invalid.KeyCount = 1;
	Invalid.RowsPerPage = 0;
	TestFalse(TEXT("Missing page layout is safe"),AtlasSample(Invalid,.5,Key,Address,Time));

	C->Screen = "mask";
	C->List = "Masks";
	C->Id = "right";
	int32 Refreshes = 0;
	C->Refresh = [&Refreshes]{ ++Refreshes; };
	if (!TestTrue(TEXT("The example has a mask"),Program->Masks.IsValidIndex(0))) return false;
	const auto& Weights = Program->Masks[0].Weights;
	const float Before = Weights.FindRef("hand_r");
	TestTrue(TEXT("Drag writes the selected mask"),SetJointWeight(C,Program.Get(),C->Id,"hand_r",Before,.25f));
	TestTrue(TEXT("Preview and selected joint follow a committed weight"),
		C->Joint == C->Rig->FindJoint("hand_r") && C->Preview->InspectJoint == C->Joint && C->Preview->Mask == C->Id);
	TestFalse(TEXT("Old drags cannot overwrite newer edits"),SetJointWeight(C,Program.Get(),C->Id,"hand_r",Before,.8f));
	TestFalse(TEXT("Reject out of range weights"),SetJointWeight(C,Program.Get(),C->Id,"hand_r",.25f,1.2f));
	TestTrue(TEXT("Clicking without dragging selects the joint"),SetJointWeight(C,Program.Get(),C->Id,"hand_r",.25f,.25f));
	TestTrue(TEXT("Only the real edit refreshes the program"),Refreshes == 1 && Weights.FindRef("hand_r") == .25f);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioEditorControls, "UnrealExtendedAnimation.Editor.Studio.RecordControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimStudioEditorControls::RunTest(const FString&)
{
	using namespace EAnimStudio::RecordsPrivate;

	FEAnimScene Scene;
	Scene.Snapshot.Beat = .45;
	FEAnimSceneRole Role;
	Role.Beat = .45;
	for (double At : {0.,.11,.33,.45,.52,.67,.8})
	{
		Scene.Snapshot.Time = SceneMarkerTime(At,Role.Beat,.8,Scene.Snapshot.Beat,.8);
		TestTrue(TEXT("Matching scene and role clocks preserve source marker times"),FMath::IsNearlyEqual(At,Scene.Snapshot.Time));
	}
	Role.Beat = .3;
	for (double At : {0.,.11,.3,.47,.65})
	{
		Scene.Snapshot.Time = SceneMarkerTime(At,Role.Beat,.65,Scene.Snapshot.Beat,.8);
		TestTrue(TEXT("A shorter clip seeks to the runtime's source clock"),
			FMath::IsNearlyEqual(At,Scene.SourceSeconds(Role,.65,.8)));
	}
	TestTrue(TEXT("Invalid scene timing is not selectable"),SceneMarkerTime(1.,.3,.65,.45,.8) < 0.);
	TestTrue(TEXT("A role's beat maps to the common handoff"),FMath::IsNearlyEqual(SceneMarkerTime(.3,.3,.65,.45,.8),.45));

	TStrongObjectPtr<UEAnimRigBinding> Rig(NewObject<UEAnimRigBinding>());
	Rig->Joints.AddDefaulted_GetRef().Id = "root";
	FEAnimGarment Cloth;
	Cloth.Id = "Panel";
	TestFalse(TEXT("Reject malformed grid dimensions"),MakeClothGrid(Cloth,*Rig,1,3,5.f));
	TestTrue(TEXT("Invalid creation leaves a binding empty"),Cloth.Rest.IsEmpty() && Cloth.Driver.IsNone());
	if (!TestTrue(TEXT("Create a pinned simulation grid"),MakeClothGrid(Cloth,*Rig,5,3,6.f))) return false;
	TestTrue(TEXT("Topology and edge follow the entered dimensions"),Cloth.Rest.Num() == 15 && Cloth.Triangles.Num() == 16 &&
		Cloth.Seams.Num() == 22 && Cloth.Pins.Num() == 5 && Cloth.Driver == "root" && Cloth.ValidateRenderMap());
	TestFalse(TEXT("Never overwrite existing topology"),MakeClothGrid(Cloth,*Rig,2,2,5.f));
	FEAnimFabric Simulation;
	TArray<FTransform> Pose{FTransform::Identity};
	if (!TestTrue(TEXT("Native cloth solver accepts the new topology"),Simulation.Simulate(Cloth,*Rig,Pose,1./60.,{}))) return false;
	for (const auto& Pin : Cloth.Pins)
		TestTrue(TEXT("Generated top edge remains fixed"),Simulation.Current.IsValidIndex(Pin.Vertex) &&
			Simulation.Current[Pin.Vertex].Equals(Pin.Offset,1.e-4));

	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	FEAnimCue Cue;
	Cue.State = "Idle";
	Cue.Trigger = "Use";
	TMap<FName,float> Inputs;
	TestEqual(TEXT("Unbound trigger"),CueRoute(*Program,Cue,Inputs),FString(TEXT("No match")));
	FEAnimRule Entry;
	Entry.Id = "Start";
	Entry.From = Cue.State;
	Entry.Trigger = Cue.Trigger;
	Entry.To = "Windup";
	Entry.Guard = "Energy";
	Entry.Threshold = .5f;
	Program->Rules.Add(Entry);
	TestEqual(TEXT("Blocked by current input"),CueRoute(*Program,Cue,Inputs),FString(TEXT("Guard failed")));
	Inputs.Add("Energy",1.f);
	TestEqual(TEXT("Route updates with live inputs"),CueRoute(*Program,Cue,Inputs),FString(TEXT("→ Windup")));
	Entry.Priority = 3;
	Entry.Id = "Quick";
	Entry.To = "Strike";
	Program->Rules.Add(Entry);
	TestEqual(TEXT("Priority selects the destination"),CueRoute(*Program,Cue,Inputs),FString(TEXT("→ Strike")));
	Entry.Id = "Fast";
	Entry.To = "Slash";
	Program->Rules.Add(Entry);
	TestEqual(TEXT("Equal priority uses the runtime's lexical tie break"),CueRoute(*Program,Cue,Inputs),FString(TEXT("→ Slash")));
	{
		// The runtime would refuse these rules at the cue's own time, so the timeline must not promise them.
		TArray<FEAnimRule> Saved;
		Swap(Saved,Program->Rules);
		auto& Only = Program->Rules.Add_GetRef(Entry);
		const double At = Cue.Time;
		Cue.Time = .2;
		Only.Open = .3;
		TestEqual(TEXT("A closed window is not a route"),CueRoute(*Program,Cue,Inputs),FString(TEXT("Outside window")));
		Only.Policy = EEAnimInterrupt::Queue;
		TestEqual(TEXT("A queued rule waits for it"),CueRoute(*Program,Cue,Inputs),FString(TEXT("→ Slash")));
		Only.Policy = EEAnimInterrupt::Replace;
		Only.Open = 0;
		auto& Owner = Program->States.AddDefaulted_GetRef();
		Owner.Id = Cue.State;
		Owner.HoldSeconds = .25;
		TestEqual(TEXT("A rule cannot leave a held state"),CueRoute(*Program,Cue,Inputs),FString(TEXT("Min hold")));
		Only.Policy = EEAnimInterrupt::ForceStop;
		TestEqual(TEXT("A force stop can"),CueRoute(*Program,Cue,Inputs),FString(TEXT("→ Slash")));
		Program->States.Pop();
		Cue.Time = At;
		Swap(Saved,Program->Rules);
	}
	Cue.bEnabled = false;
	TestEqual(TEXT("Disabled cues expose no transition"),CueRoute(*Program,Cue,Inputs),FString(TEXT("Disabled")));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioPlotEditing, "UnrealExtendedAnimation.Editor.Studio.PlotEditing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimStudioPlotEditing::RunTest(const FString&)
{
	using namespace EAnimStudio::RecordsPrivate;
	TStrongObjectPtr<UEAnimRigBinding> Tree(NewObject<UEAnimRigBinding>());
	Tree->Joints.SetNum(5);
	Tree->Joints[1].Parent = 0;
	Tree->Joints[2].Parent = 0;
	Tree->Joints[3].Parent = 1;
	Tree->Joints[4].Parent = 2;
	TArray<int32> Depth;
	TBitArray<> Branch;
	const auto Order = MaskJointOrder(*Tree,Depth,Branch);
	TestTrue(TEXT("Hierarchy keeps each branch contiguous"),Order == TArray<int32>{0,1,3,2,4});
	TestTrue(TEXT("Hierarchy maps back to original joint indices"),Depth == TArray<int32>{0,1,1,2,2} && Branch[1] && !Branch[4]);
	Tree->Joints[0].Parent = 3;
	auto Cyclic = MaskJointOrder(*Tree,Depth,Branch);
	Cyclic.Sort();
	TestTrue(TEXT("Draft cycles remain editable without duplicate rows"),Cyclic == TArray<int32>{0,1,2,3,4});

	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
	FString Error;
	if (!EAnimEditor::FillExample(*Program,*NewObject<UEAnimRigBinding>(),*NewObject<UEAnimMotionBank>(),*Part,true,Error))
	{
		AddError(Error);
		return false;
	}
	auto C = MakeShared<EAnimStudio::FStudioContext>();
	C->Root = C->Asset = C->Program = Program.Get();
	C->Bank = Program->Bank.Get();
	C->Rig = C->Bank->Rig.Get();
	int32 Refreshes = 0;
	C->Refresh = [&Refreshes]{ ++Refreshes; };

	FEAnimCue Parallel;
	Parallel.Id = "Parallel";
	Parallel.State = Program->Entry;
	Parallel.Trigger = "Hit";
	TestEqual(TEXT("Parallel groups can consume a cue"),CueRoute(*Program,Parallel,{}),FString(TEXT("→ reach")));

	auto& K = Program->Constraints.AddDefaulted_GetRef();
	K.Id = "Reach";
	K.Joint = "hand_r";
	K.Target = FVector(20.,30.,90.);
	K.WarpStart = .1;
	K.WarpEnd = .55;
	if (!TestTrue(TEXT("Warp preview compiles"),C->Preview->Compile(Program.Get(),NAME_None))) return false;
	C->Preview->Scrub(.25);
	C->Preview->Issue("Hit");
	TArray<TArray<FVector2D>> Paths;
	if (!TestTrue(TEXT("Replay the graph across the authored warp"),SampleWarp(*C->Preview,K.Id,false,Paths))) return false;
	TestTrue(TEXT("Trace does not move the editing clock or change constraints"),C->Preview->Seconds == .25 &&
		C->Preview->Commands.Num() == 1 && C->Preview->Program->Constraints.Num() == 1 && Program->Constraints.Num() == 1);
	C->Preview->Scrub(K.WarpEnd);
	const int32 End = C->Rig->FindJoint(K.Joint);
	if (!TestTrue(TEXT("Native solved sample is available"),C->Preview->Pose.IsValidIndex(End) && Paths.Num() == 3 && !Paths[0].IsEmpty())) return false;
	const auto Hand = C->Preview->Pose[End].GetLocation();
	TestTrue(TEXT("Accepted endpoint follows live playback"),Paths[0].Last().Equals(FVector2D(-Hand.Y,-Hand.X),.01));

	auto& Cloth = Program->Garments.AddDefaulted_GetRef();
	Cloth.Id = "Drape";
	if (!TestTrue(TEXT("A structured binding is generated"),MakeClothGrid(Cloth,*C->Rig,4,3,5.f))) return false;
	TestEqual(TEXT("Detect real row and column edges"),ClothGridWidth(Cloth,1,2),4);
	Cloth.Seams.RemoveAt(0);
	TestEqual(TEXT("Incomplete topology keeps its rest projection"),ClothGridWidth(Cloth,1,2),0);
	C->Screen = "cloth";
	C->List = "Garments";
	C->Id = Cloth.Id;
	TestTrue(TEXT("Paint multiple anchors in one stroke"),PaintClothPins(C,Program.Get(),Cloth.Id,{4,5,6},true));
	TestTrue(TEXT("One refresh for the entire stroke"),Cloth.Pins.Num() == 7 && Refreshes == 1);
	TestFalse(TEXT("Invalid strokes are rejected"),PaintClothPins(C,Program.Get(),Cloth.Id,{7,999},true));
	TestTrue(TEXT("Invalid strokes do not leave partial edits"),Cloth.Pins.Num() == 7 && Refreshes == 1);
	TestTrue(TEXT("Erase multiple anchors in one stroke"),PaintClothPins(C,Program.Get(),Cloth.Id,{4,5,6},false));
	TestTrue(TEXT("Erasing preserves untouched anchors"),Cloth.Pins.Num() == 4 && Refreshes == 2);

	auto& Channel = Program->Channels.AddDefaulted_GetRef();
	Channel.Id = "Smile";
	C->Screen = "face";
	C->List = "Channels";
	C->Id = Channel.Id;
	Refreshes = 0;
	Channel.Curve.GetRichCurve()->AddKey(0.f,0.f);
	Channel.Curve.GetRichCurve()->AddKey(.5f,0.f);
	TestTrue(TEXT("Insert an authored key"),EditFaceKey(C,Program.Get(),Channel.Id,2,INDEX_NONE,{},FVector2D(.25,.5),false));
	TestTrue(TEXT("Move the inserted key"),EditFaceKey(C,Program.Get(),Channel.Id,3,1,FVector2D(.25,.5),FVector2D(.375,.75),false));
	TestTrue(TEXT("Value survives retiming"),FMath::IsNearlyEqual(Channel.Curve.GetRichCurveConst()->Eval(.375f),.75f));
	TestFalse(TEXT("A stale drag does not overwrite the key"),EditFaceKey(C,Program.Get(),Channel.Id,3,1,FVector2D(.25,.5),FVector2D(.4,.4),false));
	TestFalse(TEXT("Keys cannot cross their neighbours"),EditFaceKey(C,Program.Get(),Channel.Id,3,1,FVector2D(.375,.75),FVector2D(.5,.4),false));
	TestTrue(TEXT("Remove a selected key"),EditFaceKey(C,Program.Get(),Channel.Id,3,1,FVector2D(.375,.75),FVector2D(.375,.75),true));
	Channel.Curve.ExternalCurve = NewObject<UCurveFloat>();
	TestFalse(TEXT("Linked source curves remain read-only"),EditFaceKey(C,Program.Get(),Channel.Id,0,INDEX_NONE,{},FVector2D(.3,.4),false));
	TestTrue(TEXT("Only successful key changes refresh the preview"),Refreshes == 3 && Channel.Curve.ExternalCurve->FloatCurve.GetNumKeys() == 0);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioRecordActions, "UnrealExtendedAnimation.Editor.Studio.RecordActions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimStudioRecordActions::RunTest(const FString&)
{
	using namespace EAnimStudio::RecordsPrivate;
	auto C = MakeShared<EAnimStudio::FStudioContext>();
	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	C->Program = Program.Get();
	C->Root = Program.Get();
	C->Bank = NewObject<UEAnimMotionBank>();
	Program->Bank = C->Bank;
	C->Rig = NewObject<UEAnimRigBinding>();
	C->Bank->Rig = C->Rig;
	int32 Refreshes = 0;
	C->Refresh = [&Refreshes]{ ++Refreshes; };

	const FName Bones[] = {"root","spine","head","jaw","arm","hand","finger"};
	const int32 Parents[] = {INDEX_NONE,0,1,2,1,4,5};
	for (int32 I=0; I<7; ++I)
	{
		auto& Joint = C->Rig->Joints.AddDefaulted_GetRef();
		Joint.Id = Bones[I];
		Joint.Parent = Parents[I];
	}
	auto& Mask = Program->Masks.AddDefaulted_GetRef();
	Mask.Id = C->Id = "Upper body";
	Mask.Weights.Add("head",1.f);
	Mask.Weights.Add("jaw",1.f);
	Mask.Weights.Add("arm",.9f);
	Mask.Weights.Add("hand",.95f);
	Mask.Weights.Add("finger",1.f);
	TestEqual(TEXT("Prefer an editable ramp over a fully weighted branch"),EAnimStudio::InitialMaskJoint(*C),4);
	Mask.Weights.Remove("finger");
	TestEqual(TEXT("A solid branch remains the fallback"),EAnimStudio::InitialMaskJoint(*C),2);
	const auto Focus = FocusMaskBranches(*C->Rig,4);
	TestTrue(TEXT("Only the side branch folds while focusing the arm"),Focus.CountSetBits()==1 && Focus[2] && !Focus[5]);
	TestTrue(TEXT("Clearing focus opens every branch"),FocusMaskBranches(*C->Rig,INDEX_NONE).CountSetBits()==0);
	C->Asset = C->Rig;
	C->Screen = "rig";
	C->List = "Roles";
	auto& Role = C->Rig->Roles.AddDefaulted_GetRef();
	Role.Id = C->Id = "Grip";
	Role.Joint = "arm";
	Role.bRequired = false;
	C->Bank->Takes.AddDefaulted_GetRef().RequiredRoles.Add(Role.Id);
	const uint32 Before = C->Rig->Signature();
	TestFalse(TEXT("A source take prevents unbinding a required role"),SetRoleJoint(C,C->Rig,Role.Id,"arm",NAME_None));
	TestTrue(TEXT("A different real joint can be bound"),SetRoleJoint(C,C->Rig,Role.Id,"arm","hand"));
	TestFalse(TEXT("Stale choices cannot overwrite the role"),SetRoleJoint(C,C->Rig,Role.Id,"arm","finger"));
	TestFalse(TEXT("An unknown joint is rejected"),SetRoleJoint(C,C->Rig,Role.Id,"hand","absent"));
	TestTrue(TEXT("Rebinding did not change the rig's baked hierarchy"),C->Rig->Signature()==Before && Role.Joint=="hand" && Refreshes==1);

	C->Asset = Program.Get();
	C->Screen = "layers";
	C->List = "Layers";
	auto& Layer = Program->Layers.AddDefaulted_GetRef();
	Layer.Id = C->Id = "Upper";
	Layer.PeerSet = "Arms";
	TestFalse(TEXT("Normalized overrides reject additive mixing"),SetLayerComposition(C,Program.Get(),Layer.Id,EEAnimLayerMode::Additive,false));
	Layer.PeerSet = NAME_None;
	TestTrue(TEXT("Set additive composition"),SetLayerComposition(C,Program.Get(),Layer.Id,EEAnimLayerMode::Additive,false));
	TestTrue(TEXT("Mute without changing the blend mode"),SetLayerComposition(C,Program.Get(),Layer.Id,EEAnimLayerMode::Additive,true));
	TestTrue(TEXT("Only valid edits refresh the program"),Layer.Mode == EEAnimLayerMode::Additive && Layer.bMuted && Refreshes==3);
	{
		// A second lock on the same joints stays muted until it gets joints of its own.
		TStrongObjectPtr<UEAnimMotionProgram> Locks(DuplicateObject(Program.Get(),GetTransientPackage()));
		Locks->Layers.SetNum(2);
		for (int32 I = 0; I < 2; ++I)
		{
			Locks->Layers[I] = FEAnimLayer();
			Locks->Layers[I].Id = I ? "Copy" : "Lock";
			Locks->Layers[I].Mode = EEAnimLayerMode::Protect;
		}
		Locks->Layers[1].bMuted = true;
		C->Program = Locks.Get();
		C->Asset = Locks.Get();
		TestFalse(TEXT("Enabling a conflicting lock is refused"),SetLayerComposition(C,Locks.Get(),"Copy",EEAnimLayerMode::Protect,false));
		TestTrue(TEXT("The refusal names the owner"),Locks->Layers[1].bMuted && C->Status.Contains(TEXT("Lock")) && Refreshes==3);
		C->Program = Program.Get();
		C->Asset = Program.Get();
	}

	C->Screen = "cloth";
	C->List = "Garments";
	auto& Garment = Program->Garments.AddDefaulted_GetRef();
	Garment.Id = C->Id = "Panel";
	const FVector4 Original(0,0,-10,12), Edited(1,2,-9,13);
	Garment.Colliders.Add(Original);
	TestFalse(TEXT("A sphere needs a positive radius"),SetGarmentSphere(C,Program.Get(),Garment.Id,0,Original,FVector4(0,0,0,0)));
	TestTrue(TEXT("Commit center and radius together"),SetGarmentSphere(C,Program.Get(),Garment.Id,0,Original,Edited));
	TestFalse(TEXT("Stale popup cannot change the sphere"),SetGarmentSphere(C,Program.Get(),Garment.Id,0,Original,FVector4(0,1,2,3)));
	TestTrue(TEXT("Only one sphere transaction refreshes the asset"),Garment.Colliders[0]==Edited && Refreshes==4);

	auto& Preview = *C->Preview;
	TestFalse(TEXT("No route before a sequence is available"),RecoveryTime(Preview,0).IsSet());
	Preview.bInspectBodies = true;
	Preview.ImpactSequence = MakeShared<FEAnimPreview::FImpactSequence>();
	Preview.ImpactSequence->Frames.AddDefaulted();
	Preview.ImpactSequence->Hit = .25;
	Preview.ImpactSequence->Sweep = .75;
	Preview.ImpactSequence->End = 1.;
	TestEqual(TEXT("Seek recorded hit"),RecoveryTime(Preview,0).Get(-1.),.25);
	TestEqual(TEXT("Seek simulation midpoint"),RecoveryTime(Preview,1).Get(-1.),.5);
	Preview.ImpactSequence->bBlocked = true;
	TestEqual(TEXT("A blocked recovery still seeks to the sweep"),RecoveryTime(Preview,2).Get(-1.),.75);
	return true;
}
#endif
