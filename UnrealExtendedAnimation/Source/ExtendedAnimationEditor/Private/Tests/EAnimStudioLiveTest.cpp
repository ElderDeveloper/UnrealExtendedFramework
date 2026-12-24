// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/SEAnimStudio.h"

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
#include "EAnimRecords.h"
#include "Studio/EAnimStudioTools.h"
#include "Editor.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Layout/Children.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"

namespace EAnimStudioLive
{
	// Resolve a label through its nearest Slate button. This exercises the
	// actual editor callbacks without moving the pointer or opening a tab.
	static TSharedPtr<SButton> FindTransport(TSharedRef<SWidget> Widget, FName Glyph, bool bInTracks=false)
	{
		if (!Widget->GetVisibility().IsVisible()) return {};
		bInTracks |= Widget->GetTag()=="EAnimStudio.Timeline";
		if (bInTracks && Widget->GetType()=="SButton" && Widget->GetTag()==Glyph)
			return StaticCastSharedRef<SButton>(Widget);
		if (auto* Children=Widget->GetChildren())
			for (int32 Index=0; Index<Children->Num(); ++Index)
				if (auto Found=FindTransport(Children->GetChildAt(Index),Glyph,bInTracks)) return Found;
		return {};
	}

	static TSharedPtr<SButton> FindButton(TSharedRef<SWidget> Widget, const FString& Label, TSharedPtr<SButton> Owner = {})
	{
		if (!Widget->GetVisibility().IsVisible()) return {};
		if (Widget->GetType() == "SButton") Owner = StaticCastSharedRef<SButton>(Widget);
		if (Owner && Widget->GetType() == "STextBlock" && StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString() == Label)
			return Owner;
		if (auto* Children = Widget->GetChildren())
		{
			for (int32 Index = 0; Index < Children->Num(); ++Index)
				if (auto Found = FindButton(Children->GetChildAt(Index),Label,Owner)) return Found;
		}
		return {};
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioLiveTest, "UnrealExtendedAnimation.Editor.StudioLive",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimStudioLiveTest::RunTest(const FString& Parameters)
{
	if (!TestNotNull(TEXT("Engine available"), GEngine)) return false;

	// The editor discovers components by their PIE world context and rig
	// signature. An isolated transient map leaves the open level and any
	// existing play sessions untouched. Only our component is advanced.
	int32 Instance = 0;
	for (const FWorldContext& Other : GEngine->GetWorldContexts())
		if (Other.WorldType == EWorldType::PIE) Instance = FMath::Max(Instance, Other.PIEInstance + 1);
	const FString MapName = FString::Printf(TEXT("UEDPIE_%d_AnimationStudio_%s"), Instance, *FGuid::NewGuid().ToString());
	UPackage* Package = CreatePackage(*(TEXT("/Temp/") + MapName));
	Package->SetFlags(RF_Transient);
	Package->SetPackageFlags(PKG_PlayInEditor);
	Package->SetPIEInstanceID(Instance);
	UWorld::InitializationValues Init;
	Init.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false)
		.ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::PIE,false,FName(*MapName),Package,true,
		ERHIFeatureLevel::Num,&Init);
	if (!TestNotNull(TEXT("Create transient PIE world"),World)) return false;
	auto& Context = GEngine->CreateNewWorldContext(EWorldType::PIE);
	Context.PIEInstance = Instance;
	Context.SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};
	auto* Runtime = World->GetSubsystem<UEAnimSubsystem>();
	if (!TestNotNull(TEXT("Animation world subsystem"), Runtime)) return false;

	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
	FString Error;
	if (!EAnimEditor::FillExample(*Program, *NewObject<UEAnimRigBinding>(), *NewObject<UEAnimMotionBank>(), *Part, true, Error))
	{
		AddError(Error);
		return false;
	}
	Program->Quality = NewObject<UEAnimQualityProfile>();
	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags = RF_Transient;
	auto* Actor = World->SpawnActor<AActor>(Spawn);
	if (!TestNotNull(TEXT("Spawn playback owner"),Actor)) return false;
	ON_SCOPE_EXIT { Actor->Destroy(); };

	auto* Playback = NewObject<UEAnimPlaybackComponent>(Actor);
	Playback->Program = Program.Get();
	Playback->bAutoPlay = false;
	Playback->RegisterComponent();
	const auto Bind = Playback->Bind();
	if (!Bind.bSuccess) { AddError(Bind.ToString()); return false; }
	const auto Handle = Playback->Active.Handle;
	ON_SCOPE_EXIT { if (Runtime->Inspect(Handle)) Runtime->Release(Handle); };

	// Configure from strong transient references, avoiding asset streaming
	// or a writable content package. Presentation still runs through Play,
	// Seek and TickComponent, including the real surface packet builder.
	auto* Surface = NewObject<UEAnimSurfaceComponent>(Actor);
	Actor->SetRootComponent(Surface);
	Surface->RegisterComponent();
	if (!Surface->Configure(Program->Bank.Get(),{Part.Get()},Error)) { AddError(Error); return false; }
	const uint64 InitialRevision = Surface->ReadSurfaceStats().Revision;
	Playback->Surface = Surface;
	if (!TestTrue(TEXT("Start initial component play"), Playback->Play(Program->Entry))) return false;
	const auto OldToken = Playback->Active;
	auto Advance = [Playback]()
	{
		Playback->TickComponent(1.f/30.f, LEVELTICK_All, &Playback->PrimaryComponentTick);
	};
	Advance();

	auto Studio = SNew(SEAnimStudio).Testing(true);
	const auto Doc = Studio->Document();
	Doc->Open(Program.Get());
	Doc->Navigate("replay");
	Studio->FlushForTest();
	if (!TestTrue(TEXT("Native Studio compiled the program"),Doc->bValid)) return false;
	// FlushForTest recompiles the preview and therefore unpins it. From here
	// on, use normal Slate tick and redraw to preserve live playback state.
	auto Redraw = [&]()
	{
		Doc->Rebuild();
		Studio->Tick(FGeometry::MakeRoot(FVector2D(1440,900),FSlateLayoutTransform(1.f)),FPlatformTime::Seconds(),0.f);
		Studio->SlatePrepass(1.f);
	};
	auto Click = [&](const FString& Label)
	{
		const auto Button = EAnimStudioLive::FindButton(Studio, Label);
		if (!TestTrue(TEXT("Enabled Studio action · ") + Label, Button && Button->IsEnabled())) return false;
		Button->SimulateClick();
		Redraw();
		return true;
	};

	// PinNext may visit another live editor world first. Never record or
	// drive one of its components.
	Doc->Preview->PinNext();
	const auto FirstHandle = Doc->Preview->Pinned;
	while (Doc->Preview->Pinned.IsSet() && Doc->Preview->Pinned != Handle)
	{
		Doc->Preview->PinNext();
		if (Doc->Preview->Pinned == FirstHandle) break;
	}
	if (!TestTrue(TEXT("Pin resolves the exact world, generation and component"),
		Doc->Preview->PinnedWorld.Get() == Runtime && Doc->Preview->Pinned == Handle &&
		Doc->Preview->PinnedComponent.Get() == Playback)) return false;
	if (!Click(TEXT("Capture"))) return false;
	const auto Capture = Doc->Capture;
	if (!TestTrue(TEXT("Studio armed a frozen capture on this handle"),
		Capture && Capture->Token.Handle == Handle && Capture->Snapshot &&
		Capture->Snapshot->Program.Get() != Program.Get())) return false;
	Advance();
	TestTrue(TEXT("Arming excludes the partial play"), Capture->Samples.IsEmpty());

	if (!TestTrue(TEXT("Start the recorded play"), Playback->Play(Program->Entry))) return false;
	const auto Token = Playback->Active;
	if (!TestTrue(TEXT("Capture follows the next serial only"), Capture->Token == Token && Token.Serial != OldToken.Serial)) return false;
	for (int32 Frame = 0; Frame < 18; ++Frame) Advance();
	if (!TestEqual(TEXT("One start and eighteen component steps"), Capture->Samples.Num(), 19)) return false;
	TestTrue(TEXT("A real authored marker reached capture"),Capture->Samples.ContainsByPredicate([](const auto& Sample)
	{
		return Sample.Events.ContainsByPredicate([](const FEAnimEvent& Event){return Event.Id == "contact" || Event.Id == "step";});
	}));
	TestTrue(TEXT("Pause component"),Playback->Pause(true));
	Advance();
	TestEqual(TEXT("A paused tick contributes no step"),Capture->Samples.Num(),19);
	TestTrue(TEXT("Resume component"),Playback->Pause(false));
	if (!TestTrue(TEXT("Seek the captured token"),Playback->Seek(.125))) return false;
	if (!TestTrue(TEXT("Seek saved as a command"), Capture->Samples.Last().bSeek &&
		FMath::IsNearlyEqual(Capture->Samples.Last().Step.Seconds,.125))) return false;
	Advance();
	Redraw();
	const auto* Current = Runtime->Inspect(Handle);
	if (!TestNotNull(TEXT("Handle remains live while inspecting"), Current)) return false;
	TestTrue(TEXT("Pinned preview follows the component clock"),
		FMath::IsNearlyEqual(Doc->Preview->Seconds,Current->Time(),1.e-7));
	const auto& Pose = Capture->Samples.Last().Pose;
	if (!TestTrue(TEXT("Captured a complete CPU pose"),Pose.Num() == Program->Bank->Rig->Joints.Num() &&
		Pose.Num() == Doc->Preview->Pose.Num())) return false;
	for (int32 Joint = 0; Joint < Pose.Num(); ++Joint)
		TestTrue(TEXT("Pinned joint ") + FString::FromInt(Joint), Pose[Joint].Equals(Doc->Preview->Pose[Joint],1.e-5));

	if (!Click(TEXT("Stop and compare"))) return false;
	if (!TestTrue(TEXT("Direct, shared and adaptive replay match the frozen play"),
		Capture->bEnded && Capture->bCompared && Capture->FirstMismatch == INDEX_NONE))
	{
		AddError(Capture->Snapshot->Report);
		return false;
	}
	const auto& Last = Capture->Samples.Last();
	const auto Stats = Surface->ReadSurfaceStats();
	if (!TestTrue(TEXT("Captured the component's real submission"), Last.bSurface && Stats.Revision > InitialRevision &&
		Last.Surface.Revision == Stats.Revision && Last.Surface.Instances == 1))
	{
		if (!Playback->SurfaceError.IsEmpty()) AddError(Playback->SurfaceError);
		return false;
	}
	const int32 FrozenCount = Capture->Samples.Num();
	const uint64 FrozenRevision = Last.Surface.Revision;
	Advance();
	TestEqual(TEXT("Stopped capture ignores later ticks"), Capture->Samples.Num(), FrozenCount);
	TestEqual(TEXT("Captured revision remains pinned"), Capture->Samples.Last().Surface.Revision, FrozenRevision);

	Redraw();
	auto NavigateSamples=[&](FName Glyph)
	{
		const auto Target=EAnimStudioLive::FindTransport(Studio,Glyph);
		if (!TestTrue(TEXT("Recording transport available · ") + Glyph.ToString(), Target && Target->IsEnabled())) return false;
		Target->SimulateClick();
		Redraw();
		return true;
	};
	if (!NavigateSamples("back") || !NavigateSamples("right")) return false;
	if (!Click(TEXT("Inspect surface"))) return false;
	TestEqual(TEXT("Inspect surface routed to renderer"), Doc->Screen, FName("render"));
	if (!NavigateSamples("back") || !NavigateSamples("step") || !NavigateSamples("right")) return false;
	TestTrue(TEXT("Reviewing recorded surfaces preserves the playing component"),Playback->Active==Token);
	TestEqual(TEXT("Review preserves captured packets"),Capture->Samples.Num(),FrozenCount);
	if (!Click(TEXT("Return to live")) || !Click(TEXT("Trace passes"))) return false;
	TestTrue(TEXT("Pass tracing attached to this cell"), Surface->bTracePasses && Doc->Preview->TracedSurface.Get() == Surface);
	if (!Click(TEXT("Detach trace"))) return false;
	TestFalse(TEXT("Detach releases the editor-owned trace"), Surface->bTracePasses);
	Doc->Navigate("crowd");
	Redraw();
	if (!Click(TEXT("Compare PIE handles"))) return false;
	TestTrue(TEXT("Crowd measurements retain the play token"), Playback->Active == Token);
	Doc->Navigate("replay");
	Redraw();
	TestTrue(TEXT("Screen changes preserve capture"), Doc->Capture == Capture);

	// Exercise the exact fixture serializer in memory. Never write a test
	// recording to the user's Saved/ExtendedAnimation directory.
	FString Fixture;
	Capture->Replay(true,&Fixture);
	TSharedPtr<FJsonObject> Json;
	if (!TestTrue(TEXT("Deserialize recorded fixture"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Fixture),Json) &&
		Json.IsValid())) return false;
	TestEqual(TEXT("Fixture handle generation"), Json->GetNumberField(TEXT("generation")), double(Handle.Generation));
	TestEqual(TEXT("Fixture token"), Json->GetNumberField(TEXT("token")), double(Token.Serial));
	TestEqual(TEXT("Fixture command count"), Json->GetArrayField(TEXT("commands")).Num(), FrozenCount);
	TestEqual(TEXT("Fixture comparison passes"), Json->GetNumberField(TEXT("firstDivergence")), double(INDEX_NONE));
	if (!Click(TEXT("Unpin"))) return false;
	TestTrue(TEXT("Unpin releases capture and world"), !Doc->Capture && !Doc->Preview->Pinned.IsSet() &&
		!Doc->Preview->PinnedComponent.IsValid() && !Doc->Preview->PinnedWorld.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioLocalCaptureTest, "UnrealExtendedAnimation.Editor.StudioLocalCapture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimStudioLocalCaptureTest::RunTest(const FString& Parameters)
{
	if (!TestNotNull(TEXT("Editor available"),GEditor)) return false;
	UWorld* World = GEditor->GetEditorWorldContext().World();
	auto* Host = World ? World->GetSubsystem<UEAnimSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Editor animation subsystem"),Host)) return false;
	TArray<FEAnimHandle> Before;
	Host->ListHandles(Before);

	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
	FString Error;
	if (!EAnimEditor::FillExample(*Program,*NewObject<UEAnimRigBinding>(),*NewObject<UEAnimMotionBank>(),*Part,true,Error))
	{
		AddError(Error);
		return false;
	}
	Program->Inputs.AddDefaulted_GetRef().Id = "Speed";
	for (FName Name : {FName("Giver"), FName("Receiver")})
	{
		auto& Role = Program->Roles.AddDefaulted_GetRef();
		Role.Id = Name;
		Role.State = Program->Entry;
		Role.Beat = .45;
	}

	auto Studio = SNew(SEAnimStudio).Testing(true);
	const auto Doc = Studio->Document();
	Doc->Open(Program.Get());
	Doc->Navigate("replay");
	Studio->FlushForTest();
	if (!TestTrue(TEXT("Compiled the local test program"),Doc->bValid)) return false;
	auto Redraw = [&]()
	{
		Doc->Rebuild();
		Studio->Tick(FGeometry::MakeRoot(FVector2D(1440,900),FSlateLayoutTransform(1.f)),FPlatformTime::Seconds(),0.f);
		Studio->SlatePrepass(1.f);
	};
	auto Click = [&](const FString& Label)
	{
		const auto Action = EAnimStudioLive::FindButton(Studio,Label);
		if (!TestTrue(TEXT("Enabled local action · ") + Label,Action && Action->IsEnabled())) return false;
		Action->SimulateClick();
		Redraw();
		return true;
	};
	// Issue two commands between regular recording samples, at the same
	// timestamp. Dispatch order and the original preview must both survive.
	Doc->Preview->Scrub(.127);
	Doc->Preview->Issue("Speed",.75f);
	Doc->Preview->Issue("Hit");
	Redraw();
	if (!Click(TEXT("Read now"))) return false;
	TestTrue(TEXT("Single-pose comparison leaves the draft and recording untouched"),
		!Doc->Capture && Doc->Preview->Commands.Num() == 2 && FMath::IsNearlyEqual(Doc->Preview->Seconds,.127,1.e-7));
	if (!Click(TEXT("Capture preview"))) return false;
	const auto Recording = Doc->Capture;
	if (!TestTrue(TEXT("Recorded the local program without pinning a PIE handle"),
		Recording && Recording->bEnded && Recording->bCompared && !Doc->Preview->Pinned.IsSet() &&
		Recording->Snapshot && Recording->Snapshot->Source == Program->GetPathName()))
	{
		AddError(Doc->Status);
		return false;
	}
	TestTrue(TEXT("Recording preserves the playhead"),FMath::IsNearlyEqual(Doc->Preview->Seconds,.127,1.e-7));
	TestEqual(TEXT("Draft keeps both commands"),Doc->Preview->Commands.Num(),2);
	TArray<FEAnimHandle> After;
	Host->ListHandles(After);
	TestTrue(TEXT("Temporary handle released without changing other editor handles"),
		Before == After && !Host->Inspect(Recording->Token.Handle));
	const int32 At = Recording->Samples.IndexOfByPredicate([](const auto& Sample)
	{
		return Sample.Step.Inputs.FindRef("Speed") == .75f;
	});
	if (!TestTrue(TEXT("Timed scalar and trigger retained in order"),At > 0 && Recording->Samples.IsValidIndex(At+1) &&
		Recording->Samples[At+1].Step.Trigger == "Hit")) return false;
	double Time = 0;
	for (int32 i = 0; i <= At+1; ++i) Time += Recording->Samples[i].Step.Seconds;
	TestTrue(TEXT("Exact input time preserved"),FMath::IsNearlyEqual(Time,.127,1.e-7));
	TestTrue(TEXT("CPU recording has real joint transforms and no surface readings"),
		Recording->Samples[At].Pose.Num() == Program->Bank->Rig->Joints.Num() &&
		!Recording->Samples.ContainsByPredicate([](const auto& Sample){ return Sample.bSurface; }));
	TestEqual(TEXT("Local command replay matches"),Recording->FirstMismatch,INDEX_NONE);
	Doc->Preview->Scrub(0.);
	if (!Click(TEXT("Inspect comparison time"))) return false;
	TestTrue(TEXT("Inspect restores comparison time"),FMath::IsNearlyEqual(Doc->Preview->Seconds,.127,1.e-7));
	Doc->Preview->Scrub(.001);
	if (!Click(TEXT("Sample at playhead"))) return false;
	TestTrue(TEXT("Selecting a recording sample does not force the timeline"),FMath::IsNearlyEqual(Doc->Preview->Seconds,.001,1.e-7));
	Doc->Preview->Scrub(.127);
	if (!Click(TEXT("Inspect comparison time"))) return false;
	TestTrue(TEXT("Inspection reads the newly selected recording sample"),FMath::IsNearlyZero(Doc->Preview->Seconds,1.e-7));
	Doc->Preview->Scrub(.127);
	if (!Click(TEXT("Clear capture"))) return false;
	TestFalse(TEXT("Cleared the preview recording"),Doc->Capture.IsValid());

	if (!GEditor->PlayWorld)
	{
		Doc->Navigate("crowd");
		Redraw();
		if (!Click(TEXT("Compare preview"))) return false;
		TestTrue(TEXT("Local CPU measurements preserve the preview command stream"),
			Doc->Preview->Commands.Num() == 2 && !Doc->Capture && !Doc->Preview->Pinned.IsSet());

		// Assign a profile to the transient program and exercise the same
		// workload object through both native profiler surfaces.
		Program->Quality = NewObject<UEAnimQualityProfile>();
		Doc->Refresh();
		Doc->Navigate("profile");
		Redraw();
		const auto Load = Doc->Workload;
		const auto Trace = EAnimStudio::Quality::WorkloadTrace(Doc);
		if (!TestTrue(TEXT("Profile starts local CPU measurement automatically"),Trace.IsValid())) return false;
		Doc->Navigate("crowd");
		Redraw();
		if (!TestTrue(TEXT("Crowd shares the current profile load"),Load && Load == Doc->Workload)) return false;
		if (!TestTrue(TEXT("Crowd retains measured batches across navigation"),Trace == EAnimStudio::Quality::WorkloadTrace(Doc))) return false;
		if (!EAnimStudioLive::FindButton(Studio,TEXT("Cancel test")) && !Click(TEXT("Compare preview"))) return false;
		if (!Click(TEXT("Cancel test"))) return false;
		Redraw();
		TestFalse(TEXT("Cancelled measurement stays stopped after redraw"),EAnimStudio::Quality::WorkloadTrace(Doc).IsValid());
		if (!Click(TEXT("Compare preview"))) return false;
		TestTrue(TEXT("Explicit rerun starts fresh batches"),EAnimStudio::Quality::WorkloadTrace(Doc).IsValid() &&
			Trace != EAnimStudio::Quality::WorkloadTrace(Doc));
		if (!Click(TEXT("Cancel test"))) return false;
		TestTrue(TEXT("Cancelling a CPU trial preserves the recording state"),!Doc->Capture && !Doc->Preview->Pinned.IsSet());
	}
	Doc->Navigate("net");
	Redraw();
	if (!Click(TEXT("449 ms"))) return false;
	TestTrue(TEXT("Inspect the frame before the authored handoff"),FMath::IsNearlyEqual(Doc->Preview->Seconds,.449,1.e-7));
	if (!Click(TEXT("451 ms"))) return false;
	TestTrue(TEXT("Inspect the frame after the authored handoff"),FMath::IsNearlyEqual(Doc->Preview->Seconds,.451,1.e-7));
	if (!Click(TEXT("Go to beat"))) return false;
	TestTrue(TEXT("Transfer runs through the local wire codec at the authored beat"),
		FMath::IsNearlyEqual(Doc->Preview->Seconds,.45,1.e-7) && Doc->Status.StartsWith(TEXT("Local transfer diagnostic")));
	TestFalse(TEXT("Local transfer leaves command recording empty"),Doc->Capture.IsValid());
	return true;
}
#endif
