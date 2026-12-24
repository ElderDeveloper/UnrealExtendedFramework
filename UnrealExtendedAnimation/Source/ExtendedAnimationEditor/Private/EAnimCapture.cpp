// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimCapture.h"

#include "EAnimPreview.h"
#include "EAnimScheduler.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"

bool FEAnimCapture::Begin(UEAnimSubsystem* Subsystem, FEAnimHandle Handle, UEAnimPlaybackComponent* Component)
{
	const auto* Runtime = Subsystem ? Subsystem->Inspect(Handle) : nullptr;
	if (!Runtime || !Runtime->GetProgram()) return false;
	Snapshot = MakeShared<FEAnimPreview>();
	if (!Snapshot->Compile(Runtime->GetProgram(),NAME_None)) return false;
	World = Subsystem;
	Token.Handle = Handle;
	if (Component && Component->Active.Handle == Handle && Component->Surface)
	{
		Owner = Component;
		Surface = Component->Surface.Get();
	}
	Subsystem->OnStarted.AddSP(this,&FEAnimCapture::Started);
	Subsystem->OnEvent.AddSP(this,&FEAnimCapture::Event);
	Subsystem->OnStep.AddSP(this,&FEAnimCapture::Step);
	Subsystem->OnSeek.AddSP(this,&FEAnimCapture::Seek);
	return true;
}

void FEAnimCapture::Started(FEAnimToken Play,FName State)
{
	if (Play.Handle != Token.Handle || !World.IsValid() || bEnded) return;
	if (Token.Serial) { bEnded = true; return; }
	const auto* Runtime = World->Inspect(Play.Handle);
	if (!Runtime) return;
	Token = Play;
	InitialState = State;
	InitialInputs = Runtime->Inputs;
	if (Surface.IsValid())
	{
		LastPacket = Surface->ReadSurfaceStats().Revision;
		TArray<FEAnimPassTrace> Passes;
		Surface->ReadPasses(Passes);
		if (!Passes.IsEmpty()) LastPass = Passes.Last().Serial;
	}
	Append({},false);
}

void FEAnimCapture::Event(FEAnimToken Play, const FEAnimEvent& Value)
{
	if (Play != Token || bEnded) return;
	// OnStarted/OnStep run just before dispatch. A trigger also dispatches entry
	// events *before* advancing, so retain that prefix for the next step.
	if (PendingDispatch) --PendingDispatch;
	else EntryEvents.Add(Value);
}

void FEAnimCapture::ObserveSurface()
{
	if (Samples.IsEmpty() || !Owner.IsValid() || !Surface.IsValid() ||
		Owner->Surface.Get() != Surface.Get() || Owner->Active != Token) return;
	// Present follows OnStep. Observe the previous submission at the following
	// callback, after presentation, never attribute an older packet to this step.
	auto& Sample = Samples.Last();
	Sample.bSurface = true;
	Sample.Surface = Surface->ReadSurfaceStats();
	Sample.Pages = Surface->ReadPageStats();
	if (Sample.Surface.Revision != LastPacket)
	{
		LastPacket = Sample.Surface.Revision;
		PacketStamp = Sample.Stamp;
		PacketFrames.Add(LastPacket, Sample.Frame);
	}
	if (PacketStamp >= 0) Sample.PoseAgeMs = (FPlatformTime::Seconds() - PacketStamp) * 1000.;
	TArray<FEAnimPassTrace> Passes;
	Surface->ReadPasses(Passes);
	for (const auto& Pass : Passes)
	{
		if (Pass.Serial <= LastPass) continue;
		LastPass = Pass.Serial;
		if (PacketFrames.Contains(Pass.Revision) && Sample.Passes.Num() < 128) Sample.Passes.Add(Pass);
	}
}

void FEAnimCapture::Step(FEAnimToken Play,const FEAnimStep& Value)
{
	if (Play == Token && !bEnded) Append(Value,false);
}

void FEAnimCapture::Seek(FEAnimToken Play,double Seconds)
{
	if (Play != Token || bEnded) return;
	FEAnimStep Value;
	Value.Seconds = Seconds;
	Append(Value,true);
}

void FEAnimCapture::Append(const FEAnimStep& Value,bool bSeek)
{
	ObserveSurface();
	const auto* Runtime = World.IsValid() ? World->Inspect(Token.Handle) : nullptr;
	if (!Runtime || Samples.Num() >= 1800 || PoseBytes >= (64LL << 20)) { bEnded = true; return; }
	auto& Sample = Samples.AddDefaulted_GetRef();
	Sample.Frame = GFrameCounter;
	Sample.Stamp = FPlatformTime::Seconds();
	Sample.Step = Value;
	Sample.bSeek = bSeek;
	Sample.State = Runtime->CurrentState();
	Sample.SourceSeconds = Runtime->Time();
	PendingDispatch = Runtime->Events.Num();
	Sample.Events = MoveTemp(EntryEvents);
	Sample.Events.Append(Runtime->Events);
	Sample.Claims = Runtime->Claims;
	Sample.Windows = Runtime->Windows;
	Sample.Tracks.Append(Runtime->GetTracks());
	Sample.Root = Runtime->RootDelta;
	const double BeginPose = FPlatformTime::Seconds();
	Runtime->Evaluate(Sample.Pose);
	Sample.EvaluateMs = (FPlatformTime::Seconds() - BeginPose) * 1000.;
	for (const auto& C : Runtime->GetProgram()->Constraints)
	{
		const int32 Joint = Snapshot->Rig->FindJoint(C.Joint);
		const int32 Driver = Snapshot->Rig->FindJoint(C.Driver);
		if (!Sample.Pose.IsValidIndex(Joint)) continue;
		const FVector Goal = Sample.Pose.IsValidIndex(Driver) ? Sample.Pose[Driver].TransformPosition(C.Target) : C.Target;
		Sample.Contacts.Add(C.Id,FVector::Distance(Goal,Sample.Pose[Joint].GetLocation()));
	}
	PoseBytes += Sample.Pose.GetAllocatedSize();
}

FString FEAnimCapture::Status() const
{
	if (Samples.IsEmpty())
		return World.IsValid() && World->Inspect(Token.Handle) ? TEXT("Capture armed for the next play on the pinned generation.") :
			TEXT("Generation ended before capture.");
	return FString::Printf(TEXT("PIE token %lld    %d samples    %.2f MiB CPU poses    %s"),
		Token.Serial,Samples.Num(),PoseBytes/1048576.,bEnded ? TEXT("Stopped") : TEXT("Recording"));
}

void FEAnimCapture::Replay(bool bExport,FString* Fixture)
{
	if (!Snapshot || Samples.IsEmpty()) return;
	bCompared = false;
	if (!bEnded) ObserveSurface();
	bEnded = true;
	FEAnimPlayback Direct, Shared, Adaptive;
	auto Init = [&](FEAnimPlayback& Runtime)
	{
		return Runtime.Bind(Snapshot->Program.Get()).bSuccess && Runtime.Submit(InitialInputs) && Runtime.Start(InitialState);
	};
	if (!Init(Direct) || !Init(Shared) || !Init(Adaptive)) { Snapshot->Report = TEXT("PIE baseline failed to bind."); return; }
	TArray<TSharedPtr<FJsonValue>> Stream;
	FEAnimScheduler Scheduler;
	FEAnimMeasurements Trial;
	Trial.Revision = FString::Printf(TEXT("EditorPIE_%u"),Snapshot->Rig->Signature());
	Trial.Population = 2;
	Trial.Direct.Name = TEXT("Direct");
	Trial.Shared.Name = TEXT("ExactShared");
	const auto& Limits = Snapshot->Program->Quality ? *Snapshot->Program->Quality : *GetDefault<UEAnimQualityProfile>();
	int32 AdaptiveShared = 0, Deficits = 0;
	FString FirstRejection;
	FString FirstDifference;
	double MaxContact = -1, MaxAge = -1, PoseMs = 0, PackMs = 0;
	int32 PassCount = 0, PacketSamples = 0;
	double DirectMs = 0, SharedMs = 0;
	int32 Divergence = INDEX_NONE;
	auto Values = [](const TMap<FName,float>& Inputs)
	{
		auto Out = MakeShared<FJsonObject>();
		for (const auto& V : Inputs) Out->SetNumberField(V.Key.ToString(),V.Value);
		return Out;
	};
	for (int32 Frame=0; Frame<Samples.Num(); ++Frame)
	{
		auto& Sample = Samples[Frame];
		const auto& Input = Sample.Step;
		PoseMs += Sample.EvaluateMs;
		for (const auto& Pair : Sample.Contacts) MaxContact = FMath::Max(MaxContact,Pair.Value);
		if (Sample.bSurface)
		{
			++PacketSamples;
			MaxAge = FMath::Max(MaxAge,Sample.PoseAgeMs);
			PackMs += Sample.Surface.PackMilliseconds;
			PassCount += Sample.Passes.Num();
		}
		FString Difference;
		auto Fail = [&](const FString& Why)
		{
			if (Difference.IsEmpty()) Difference = Why;
			return false;
		};
		auto Check = [&](FEAnimPlayback& Runtime)
		{
			if (Frame > 0)
			{
				Runtime.Events.Reset();
				if (Sample.bSeek) Runtime.Seek(Input.Seconds);
				else
				{
					if (!Runtime.Submit(Input.Inputs)) return Fail(TEXT("Input rejected"));
					if (!Input.Trigger.IsNone()) Runtime.Trigger(Input.Trigger);
					auto Prefix = MoveTemp(Runtime.Events);
					Runtime.AdvanceClocks(Input.Seconds,Input.PresentationSeconds < 0 ? Input.Seconds : Input.PresentationSeconds,
						Input.Distance,Input.ExternalTime);
					Prefix.Append(Runtime.Events);
					Runtime.Events = MoveTemp(Prefix);
				}
			}
			if (Runtime.CurrentState() != Sample.State)
				return Fail(FString::Printf(TEXT("State expected %s, received %s"),*Sample.State.ToString(),*Runtime.CurrentState().ToString()));
			if (!FMath::IsNearlyEqual(Runtime.Time(),Sample.SourceSeconds,1.e-7)) return Fail(TEXT("Source time"));
			if (Runtime.GetTracks().Num() != Sample.Tracks.Num()) return Fail(TEXT("Track count"));
			for (int32 i=0; i<Sample.Tracks.Num(); ++i)
			{
				const auto& A = Runtime.GetTracks()[i];
				const auto& B = Sample.Tracks[i];
				if (A.State != B.State || A.bFinished != B.bFinished || !FMath::IsNearlyEqual(A.Seconds,B.Seconds,1.e-7))
					return Fail(FString::Printf(TEXT("Track %d (%s)"),i,*B.State.ToString()));
			}
			if (!Runtime.RootDelta.Equals(Sample.Root,1.e-5)) return Fail(TEXT("Root delta"));
			if (!Runtime.Claims.Includes(Sample.Claims) || Runtime.Claims.Num() != Sample.Claims.Num()) return Fail(TEXT("Claims"));
			if (!Runtime.Windows.Includes(Sample.Windows) || Runtime.Windows.Num() != Sample.Windows.Num()) return Fail(TEXT("Windows"));
			if (Runtime.Events.Num() != Sample.Events.Num()) return Fail(TEXT("Event count"));
			for (int32 i=0; i<Sample.Events.Num(); ++i)
			{
				const auto& A = Runtime.Events[i];
				const auto& B = Sample.Events[i];
				if (A.Id != B.Id || A.Kind != B.Kind || A.Cycle != B.Cycle || A.State != B.State || A.Seconds != B.Seconds)
					return Fail(FString::Printf(TEXT("Event %d expected %s, received %s"),i,*B.Id.ToString(),*A.Id.ToString()));
			}
			return true;
		};
		const bool bDirect = Check(Direct);
		const bool bShared = Check(Shared);
		const bool bAdaptive = Check(Adaptive);
		TArray<FTransform> A, B, Second, Warm;
		FEAnimPoseCache Cache;
		const double Begin = FPlatformTime::Seconds();
		Trial.Direct.bAvailable = bDirect && Direct.Evaluate(A) && Direct.Evaluate(Second);
		const double Middle = FPlatformTime::Seconds();
		Trial.Shared.bAvailable = bShared && Shared.Evaluate(B,&Cache) && Shared.Evaluate(Warm,&Cache);
		Trial.Direct.Cost.Game = 1000.*(Middle-Begin);
		Trial.Shared.Cost.Game = 1000.*(FPlatformTime::Seconds()-Middle);
		DirectMs += Trial.Direct.Cost.Game;
		SharedMs += Trial.Shared.Cost.Game;
		bool bEqual = Trial.Direct.bAvailable && Trial.Shared.bAvailable && A.Num() == Sample.Pose.Num() && A.Num() == B.Num() &&
			Second.Num() == A.Num() && Warm.Num() == A.Num();
		if (!bEqual) Fail(TEXT("Pose unavailable or joint count changed"));
		for (int32 i=0; bEqual && i<A.Num(); ++i)
			if (!A[i].Equals(Sample.Pose[i],1.e-5) || !A[i].Equals(B[i],1.e-5) || !Second[i].Equals(Warm[i],1.e-5))
				bEqual = Fail(FString::Printf(TEXT("Joint %s"),*Snapshot->Rig->Joints[i].Id.ToString()));
		Trial.Shared.bAccurate = bEqual;
		const auto Plan = Scheduler.Select(Trial,Trial.Revision,Trial.Population,Limits);
		TArray<FTransform> Selected;
		const double AdaptiveStart = FPlatformTime::Seconds();
		const bool bEvaluated = bAdaptive && Adaptive.Evaluate(Selected,Plan.bShared ? &Cache : nullptr);
		Sample.AdaptiveMs = 1000.*(FPlatformTime::Seconds()-AdaptiveStart);
		Sample.DirectMs = Trial.Direct.Cost.Game;
		Sample.SharedMs = Trial.Shared.Cost.Game;
		Sample.DirectState = Direct.CurrentState();
		Sample.AdaptiveState = Adaptive.CurrentState();
		Sample.DirectEvents = Direct.Events.Num();
		Sample.AdaptiveEvents = Adaptive.Events.Num();
		Sample.DirectJoints = A.Num();
		Sample.AdaptiveJoints = Selected.Num();
		Sample.Decision = Plan.Reason;
		Sample.bShared = Plan.bShared;
		Sample.bFeasible = Plan.bFeasible;
		if (!bEvaluated || Selected.Num() != Sample.Pose.Num())
			Fail(TEXT("Adaptive pose unavailable"));
		else for (int32 i=0; i<Selected.Num(); ++i)
		{
			if (Selected[i].Equals(Sample.Pose[i],1.e-5)) continue;
			Fail(FString::Printf(TEXT("Adaptive joint %s"),*Snapshot->Rig->Joints[i].Id.ToString()));
			break;
		}
		Sample.Difference = Difference;
		if (!Difference.IsEmpty() && Divergence == INDEX_NONE) { Divergence = Frame; FirstDifference = Difference; }
		AdaptiveShared += int32(Plan.bShared);
		Deficits += int32(!Plan.bFeasible);
		if (FirstRejection.IsEmpty() && !Plan.Decision.Rejected.IsEmpty())
		{
			TArray<FName> Reasons;
			Plan.Decision.Rejected.GetKeys(Reasons);
			Reasons.Sort(FNameLexicalLess());
			FirstRejection = FString::Printf(TEXT("Sample %d   %s"),Frame,*Reasons[0].ToString());
		}
		if (bExport)
		{
			auto Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("difference"),Difference);
			Item->SetNumberField(TEXT("engineFrame"),double(Sample.Frame));
			Item->SetNumberField(TEXT("captureEvaluateCpuMs"),Sample.EvaluateMs);
			Item->SetStringField(TEXT("expectedRootDelta"),Sample.Root.ToString());
			auto Contacts = MakeShared<FJsonObject>();
			for (const auto& Pair : Sample.Contacts) Contacts->SetNumberField(Pair.Key.ToString(),Pair.Value);
			Item->SetObjectField(TEXT("contactErrorCm"),Contacts);
			TArray<TSharedPtr<FJsonValue>> Tracks;
			for (const auto& T : Sample.Tracks)
			{
				auto Track = MakeShared<FJsonObject>();
				Track->SetStringField(TEXT("state"),T.State.ToString());
				Track->SetNumberField(TEXT("seconds"),T.Seconds);
				Track->SetBoolField(TEXT("finished"),T.bFinished);
				Tracks.Add(MakeShared<FJsonValueObject>(Track));
			}
			Item->SetArrayField(TEXT("expectedTracks"),Tracks);
			TArray<TSharedPtr<FJsonValue>> Windows;
			for (const auto& W : Sample.Windows) Windows.Add(MakeShared<FJsonValueString>(W.ToString()));
			Item->SetArrayField(TEXT("expectedWindows"),Windows);
			auto Rejected = MakeShared<FJsonObject>();
			for (const auto& Pair : Plan.Decision.Rejected) Rejected->SetNumberField(Pair.Key.ToString(),Pair.Value);
			Item->SetObjectField(TEXT("rejected"),Rejected);
			Item->SetBoolField(TEXT("predictedShared"),Plan.bPredictedShared);
			Item->SetNumberField(TEXT("rebuiltJoints"),Cache.Rebuilt);
			Item->SetNumberField(TEXT("reusedJoints"),Cache.Reused);
			if (Sample.bSurface)
			{
				const auto& Stats = Sample.Surface;
				const auto& Pages = Sample.Pages;
				auto Render = MakeShared<FJsonObject>();
				Render->SetNumberField(TEXT("revision"),double(Stats.Revision));
				Render->SetBoolField(TEXT("reused"),Stats.bReused);
				Render->SetBoolField(TEXT("fallback"),Stats.bFallback);
				Render->SetBoolField(TEXT("paged"),Stats.bPaged);
				Render->SetNumberField(TEXT("reservedBytes"),double(Pages.ReservedBytes));
				Render->SetNumberField(TEXT("resident"),Pages.Resident);
				Render->SetNumberField(TEXT("requested"),Pages.Requested);
				Render->SetNumberField(TEXT("uploading"),Pages.Uploading);
				Render->SetNumberField(TEXT("failed"),Pages.Failed);
				Render->SetNumberField(TEXT("uploadBytes"),Stats.UploadBytes);
				Render->SetNumberField(TEXT("paletteBytes"),Stats.PaletteBytes);
				Render->SetNumberField(TEXT("packCpuMs"),Stats.PackMilliseconds);
				if (Sample.PoseAgeMs >= 0) Render->SetNumberField(TEXT("observedPoseAgeMs"),Sample.PoseAgeMs);
				TArray<TSharedPtr<FJsonValue>> Passes;
				for (const auto& Pass : Sample.Passes)
				{
					auto Row = MakeShared<FJsonObject>();
					Row->SetStringField(TEXT("shader"),Pass.Shader.ToString());
					Row->SetNumberField(TEXT("view"),Pass.ViewKey);
					Row->SetBoolField(TEXT("capture"),Pass.bCapture);
					Row->SetBoolField(TEXT("cameraCut"),Pass.bCameraCut);
					Row->SetBoolField(TEXT("verified"),Pass.bVerified);
					Row->SetBoolField(TEXT("readsPrevious"),Pass.bReadsPrevious);
					Row->SetNumberField(TEXT("epoch"),double(Pass.Epoch));
					Row->SetNumberField(TEXT("previousEpoch"),double(Pass.PreviousEpoch));
					Row->SetNumberField(TEXT("revision"),double(Pass.Revision));
					Row->SetNumberField(TEXT("previousRevision"),double(Pass.PreviousRevision));
					Row->SetNumberField(TEXT("workingBytes"),Pass.WorkingBytes);
					Row->SetNumberField(TEXT("surfaceBytes"),Pass.SurfaceBytes);
					if (const uint64* Stamp = PacketFrames.Find(Pass.Revision); Stamp && Pass.Epoch >= *Stamp)
						Row->SetNumberField(TEXT("poseAgeFrames"),double(Pass.Epoch - *Stamp));
					Passes.Add(MakeShared<FJsonValueObject>(Row));
				}
				Render->SetArrayField(TEXT("passes"),Passes);
				Item->SetObjectField(TEXT("surface"),Render);
			}
			Item->SetStringField(TEXT("schedulerDecision"),Plan.Reason.ToString());
			Item->SetBoolField(TEXT("selectedShared"),Plan.bShared);
			Item->SetBoolField(TEXT("feasible"),Plan.bFeasible);
			Item->SetNumberField(TEXT("directCpuMs"),Trial.Direct.Cost.Game);
			Item->SetNumberField(TEXT("sharedCpuMs"),Trial.Shared.Cost.Game);
			Item->SetStringField(TEXT("type"),Frame == 0 ? TEXT("start") : Sample.bSeek ? TEXT("seek") : TEXT("step"));
			Item->SetNumberField(TEXT("seconds"),Input.Seconds);
			Item->SetNumberField(TEXT("presentation"),Input.PresentationSeconds);
			Item->SetNumberField(TEXT("distance"),Input.Distance);
			Item->SetNumberField(TEXT("external"),Input.ExternalTime);
			Item->SetStringField(TEXT("trigger"),Input.Trigger.ToString());
			Item->SetObjectField(TEXT("inputs"),Values(Input.Inputs));
			Item->SetStringField(TEXT("expectedState"),Sample.State.ToString());
			Item->SetNumberField(TEXT("expectedTime"),Sample.SourceSeconds);
			TArray<TSharedPtr<FJsonValue>> Events;
			for (const auto& E : Sample.Events)
				Events.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s %s %d %lld %.9f"),
					*E.State.ToString(),*E.Id.ToString(),int32(E.Kind),E.Cycle,E.Seconds)));
			Item->SetArrayField(TEXT("expectedEvents"),Events);
			TArray<TSharedPtr<FJsonValue>> Claims;
			for (const auto& Claim : Sample.Claims) Claims.Add(MakeShared<FJsonValueString>(Claim.ToString()));
			Item->SetArrayField(TEXT("expectedClaims"),Claims);
			Stream.Add(MakeShared<FJsonValueObject>(Item));
		}
	}
	bCompared = true;
	FirstMismatch = Divergence;
	Snapshot->Report = Divergence < 0 ? TEXT("Direct and shared CPU replay match the captured commands, poses and events.") :
		FString::Printf(TEXT("First PIE divergence at sample %d    %s"),Divergence,*FirstDifference);
	Snapshot->Report += FString::Printf(TEXT("\nEditor CPU scheduler    two synchronized copies\n"
		"Direct %.3f ms    shared %.3f ms    selected shared %d/%d    deficits %d\nFirst rejection    %s"),
		DirectMs/Samples.Num(),SharedMs/Samples.Num(),AdaptiveShared,Samples.Num(),Deficits,
		FirstRejection.IsEmpty() ? TEXT("None") : *FirstRejection);
	Snapshot->Report += FString::Printf(TEXT("\nCapture pose CPU %.3f ms"),PoseMs/Samples.Num());
	if (MaxContact >= 0) Snapshot->Report += FString::Printf(TEXT("    peak contact error %.3f cm"),MaxContact);
	if (PacketSamples) Snapshot->Report += FString::Printf(TEXT("\nObserved %d surface samples    %d pass records    pack CPU %.3f ms"),
		PacketSamples,PassCount,PackMs/PacketSamples);
	if (MaxAge >= 0) Snapshot->Report += FString::Printf(TEXT("\nPeak observed pose age %.3f ms"),MaxAge);
	if (bExport)
	{
		auto Out = MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("stream"),TEXT("Recorded subsystem commands"));
		Out->SetStringField(TEXT("firstDifference"),FirstDifference);
		Out->SetStringField(TEXT("firstRejection"),FirstRejection);
		Out->SetStringField(TEXT("ageBasis"),TEXT("CPU step to next packet observation. Pass age uses frame epochs. GPU execution time unavailable."));
		Out->SetStringField(TEXT("source"),Snapshot->Source);
		Out->SetNumberField(TEXT("rig"),Snapshot->Rig->Signature());
		Out->SetNumberField(TEXT("version"),Snapshot->Program->Version);
		Out->SetStringField(TEXT("schedulerScope"),TEXT("Two synchronized editor copies, CPU timings only"));
		auto Takes = MakeShared<FJsonObject>();
		for (const auto& Take : Snapshot->Bank->Takes) Takes->SetStringField(Take.Id.ToString(),Take.DerivedKey);
		Out->SetObjectField(TEXT("takeRevisions"),Takes);
		Out->SetStringField(TEXT("state"),InitialState.ToString());
		Out->SetObjectField(TEXT("initialInputs"),Values(InitialInputs));
		Out->SetNumberField(TEXT("world"),Token.Handle.World);
		Out->SetNumberField(TEXT("slot"),Token.Handle.Slot);
		Out->SetNumberField(TEXT("generation"),Token.Handle.Generation);
		Out->SetNumberField(TEXT("token"),Token.Serial);
		Out->SetNumberField(TEXT("firstDivergence"),Divergence);
		Out->SetArrayField(TEXT("commands"),Stream);
		FString Json;
		FJsonSerializer::Serialize(Out,TJsonWriterFactory<>::Create(&Json));
		if (Fixture) { *Fixture = MoveTemp(Json); return; }
		const FString File = FPaths::ProjectSavedDir() / TEXT("ExtendedAnimation") / FGuid::NewGuid().ToString() + TEXT(".json");
		Snapshot->Report += FFileHelper::SaveStringToFile(Json,*File,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) ?
			TEXT("\n") + File : TEXT("\nWrite failed");
	}
}
