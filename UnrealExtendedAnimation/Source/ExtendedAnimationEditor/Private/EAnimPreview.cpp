// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPreview.h"

#include "EAnimRecords.h"
#include "EAnimScheduler.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/UObjectIterator.h"

bool FEAnimPreview::Compile(UObject* Asset, FName SelectedTake)
{
	ImpactSequence.Reset();
	EndFall();
	FString Error;
	if (!EAnimEditor::Validate(Asset, Error))
	{
		Status = Error;
		bPlaying = false;
		return false;
	}
	auto* Draft = Cast<UEAnimMotionProgram>(Asset);
	auto* SourceBank = Draft ? Draft->Bank.Get() : Cast<UEAnimMotionBank>(Asset);
	auto* SourceRig = SourceBank ? SourceBank->Rig.Get() : Cast<UEAnimRigBinding>(Asset);
	auto* SourcePart = Cast<UEAnimPart>(Asset);
	if (SourcePart) SourceRig = SourcePart->Rig;
	TStrongObjectPtr<UEAnimRigBinding> R(SourceRig ? DuplicateObject(SourceRig, GetTransientPackage()) : nullptr);
	TStrongObjectPtr<UEAnimMotionBank> B(SourceBank ? DuplicateObject(SourceBank, GetTransientPackage()) : nullptr);
	TStrongObjectPtr<UEAnimMotionProgram> P(Draft ? DuplicateObject(Draft, GetTransientPackage()) : nullptr);
	FEAnimPlayback Candidate;
	if (B) B->Rig = R.Get();
	if (P)
	{
		P->Bank = B.Get();
		if (P->Quality) P->Quality = DuplicateObject(P->Quality.Get(),GetTransientPackage());
		const auto Bound = Candidate.Bind(P.Get());
		if (!Bound.bSuccess || !Candidate.Start(P->Entry))
		{
			Status = Bound.bSuccess ? TEXT("Cannot start entry state") : Bound.ToString();
			bPlaying = false;
			return false;
		}
	}
	Unpin();
	Source = Asset->GetPathName();
	Garments.Reset();
	Requested.Reset();
	Accepted.Reset();
	FirstResidual = -1;
	Cursor = 0;
	LastVisual = 0;
	StandalonePart.Reset(SourcePart ? DuplicateObject(SourcePart,GetTransientPackage()) : nullptr);
	Rig = MoveTemp(R);
	Bank = MoveTemp(B);
	Program = MoveTemp(P);
	Player = MoveTemp(Candidate);
	Take = SelectedTake;
	Seconds = 0;
	Span = 1;
	if (Bank && Bank->Takes.Num())
	{
		if (!Bank->FindTake(Take)) Take = Bank->Takes[0].Id;
		for (const auto& T : Bank->Takes) Span = FMath::Max(Span, T.Duration);
	}
	Report.Reset();
	Status = TEXT("Compiled");
	if (Program) ReplayStep(Player,Cursor,0,0);
	Evaluate();
	return true;
}

void FEAnimPreview::Unpin()
{
	StopTrace();
	PinnedComponent.Reset();
	Pinned = {};
	PinnedWorld.Reset();
	bPlaying = false;
}

void FEAnimPreview::PinNext()
{
	EndFall();
	TArray<TPair<UEAnimSubsystem*, FEAnimHandle>> Handles;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		UWorld* World = Context.World();
		if (World && World->WorldType == EWorldType::PIE)
		{
			if (auto* Subsystem = World->GetSubsystem<UEAnimSubsystem>())
			{
				TArray<FEAnimHandle> Items;
				Subsystem->ListHandles(Items);
				for (const auto& Item : Items)
				{
					const auto* Playback = Subsystem->Inspect(Item);
					if (Playback && Playback->GetProgram() && Rig && Playback->GetProgram()->Bank &&
						Playback->GetProgram()->Bank->Rig && Playback->GetProgram()->Bank->Rig->Signature() == Rig->Signature())
						Handles.Emplace(Subsystem, Item);
				}
			}
		}
	}
	const int32 Index = Handles.IndexOfByPredicate([this](const auto& E){ return E.Value == Pinned; }) + 1;
	Unpin();
	if (!Handles.IsValidIndex(Index))
	{
		Status = Handles.IsEmpty() ? TEXT("No compatible PIE instance") : TEXT("Local preview");
		Evaluate();
		return;
	}
	PinnedWorld = Handles[Index].Key;
	Pinned = Handles[Index].Value;
	for (TObjectIterator<UEAnimPlaybackComponent> It; It; ++It)
	{
		if (It->GetWorld() == PinnedWorld->GetWorld() && It->Active.Handle == Pinned)
		{
			PinnedComponent = *It;
			break;
		}
	}
	Status = FString::Printf(TEXT("PIE  %lld / %d / %lld   read only"), Pinned.World, Pinned.Slot, Pinned.Generation);
	Evaluate();
}

void FEAnimPreview::Step(double Delta)
{
	if (Pinned.IsSet()) { Evaluate(); return; }
	if (Fall) { StepFall(Delta); return; }
	if (!bPlaying) return;
	Seconds += Delta;
	if (Program)
	{
		ReplayStep(Player,Cursor,Seconds-Delta,Seconds);
		if (Player.Finished() && !HasImpactSequence()) bPlaying = false;
	}
	else if (Bank)
	{
		if (const auto* T = Bank->FindTake(Take); T && Seconds >= T->Duration)
		{
			if (T->bLoop && T->Duration > 0) Seconds = FMath::Fmod(Seconds, T->Duration);
			else { bPlaying = false; Seconds = T->Duration; }
		}
	}
	Evaluate();
}

void FEAnimPreview::Scrub(double Time)
{
	if (Pinned.IsSet()) return;
	EndFall();
	bBindPose = false;
	bPlaying = false;
	Seconds = FMath::Clamp(Time, 0., Span);
	if (Program)
	{
		Player.Inputs.Reset();
		for (const auto& Input : Program->Inputs) Player.Inputs.Add(Input.Id,Input.DefaultValue);
		Player.Start(Program->Entry);
		Cursor = 0;
		ReplayStep(Player,Cursor,0,Seconds);
		Garments.Reset();
		// Reconstruct the selected cloth sample when seeking, including wind.
		LastVisual = bFrameCloth ? 0. : Seconds;
	}
	Evaluate();
}

double FEAnimPreview::SourceTime(FName Clip) const
{
	const auto* Playback = Pinned.IsSet() ? (PinnedWorld.IsValid() ? PinnedWorld->Inspect(Pinned) : nullptr)
		: Program ? &Player : nullptr;
	if (Playback)
	{
		for (const auto& Track : Playback->GetTracks())
		{
			const auto* State=Playback->State(Track.State);
			if (State && State->Clip==Clip) return Track.Seconds;
		}
	}
	return Seconds;
}

void FEAnimPreview::Evaluate()
{
	if (!bPageMiss || Pinned.IsSet()) ++Serial;
	if (Pinned.IsSet())
	{
		const auto* Runtime = PinnedWorld.IsValid() ? PinnedWorld->Inspect(Pinned) : nullptr;
		if (Runtime)
		{
			Seconds = Runtime->Time();
			Runtime->Evaluate(Pose);
			return;
		}
		Unpin();
		Status = TEXT("PIE lifetime ended");
	}
	if (bPageMiss) return; // Preview-only fault. The logical clock still advances.
	Pose.Reset();
	if (!Rig) return;
	if (HasImpactSequence())
	{
		const auto& Track = *ImpactSequence;
		Pose = Track.Frames[Track.Sample(Seconds)].Bones;
		return;
	}
	if (bBindPose || IsolatingFace() || IsolatingCloth())
	{
		TArray<FTransform> Rest;
		Rest.Reserve(Rig->Joints.Num());
		for (const auto& Joint : Rig->Joints) Rest.Add(Joint.Rest);
		// Keep sampled provider rotations but remove unrelated body animation during facial authoring.
		if (!bBindPose && IsolatingFace()) Player.GetFace()->Pose(Rest);
		FEAnimMotion::BuildComponentPose(*Rig, Rest, Pose);
		if (IsolatingCloth()) SimulateProviders();
		return;
	}
	if (Program)
	{
		if (Player.Evaluate(Pose)) SimulateProviders();
	}
	else
	{
		TArray<FTransform> Locals;
		const FEAnimTake* T = Bank ? Bank->FindTake(Take) : nullptr;
		if (T) T->Sample(*Rig, Seconds, Locals);
		else for (const auto& Joint : Rig->Joints) Locals.Add(Joint.Rest);
		FEAnimMotion::BuildComponentPose(*Rig, Locals, Pose);
	}
}

FString FEAnimPreview::Describe() const
{
	FString Text = FString::Printf(TEXT("Preview %.3f s"), Seconds);
	if (bPageMiss) Text += TEXT("   Simulated page miss");
	const FEAnimPlayback* Runtime = PinnedWorld.IsValid() ? PinnedWorld->Inspect(Pinned) : nullptr;
	if (!Runtime && Program) Runtime = &Player;
	if (Runtime)
	{
		Text += FString::Printf(TEXT("   %s   source %.3f s\n%s"), *Runtime->CurrentState().ToString(), Runtime->Time(), *Runtime->Explanation);
		for (const auto& Track : Runtime->GetTracks())
			Text += FString::Printf(TEXT("\n%s    %.3f s"), *Track.State.ToString(), Track.Seconds);
		for (const auto& Claim : Runtime->Claims) Text += TEXT("\nClaim  ") + Claim.ToString();
		if (const auto* Face = Runtime->GetFace())
		{
			Text += FString::Printf(TEXT("\nHead %s   serial %lld   %.3f s"),*Face->Head.ToString(),Face->Serial,Face->Clock);
			for (const auto& Shape : Face->Shapes)
				Text += FString::Printf(TEXT("\n%s  %.3f"),*Shape.Key.ToString(),Shape.Value);
		}
		for (int32 i = FMath::Max(0, Runtime->Trace.Num()-8); i < Runtime->Trace.Num(); ++i)
			Text += TEXT("\n") + Runtime->Trace[i];
	}
	else if (Bank)
	{
		if (const auto* T = Bank->FindTake(Take))
		{
			FEAnimKeyAddress A, B;
			float Alpha;
			if (T->Addresses(Seconds, A, B, Alpha))
				Text += FString::Printf(TEXT("\n%s   page %d row %d  /  page %d row %d    %.3f\n%d keys   %d bytes"),
					*Take.ToString(), A.Page, A.Row, B.Page, B.Row, Alpha, T->KeyCount,
					(T->Rotations.Num()+T->Translations.Num()+T->Scales.Num())*8);
		}
	}
	Text += Ownership(Runtime);
	if (Pinned.IsSet()) Text += Passes();
	const auto* ActiveProgram = Runtime ? Runtime->GetProgram() : nullptr;
	if (ActiveProgram && Rig && !Pose.IsEmpty())
	{
		for (const auto& Constraint : ActiveProgram->Constraints)
		{
			const int32 Index = Rig->FindJoint(Constraint.Joint);
			if (Pose.IsValidIndex(Index))
				Text += FString::Printf(TEXT("\n%s   reach error %.3f cm"), *Constraint.Id.ToString(),
					FVector::Distance(Pose[Index].GetTranslation(), Goal(Constraint)));
		}
	}
	return Text;
}

void FEAnimPreview::Compare(bool bExport)
{
	if (!Program || !Bank || !Rig) { Report = TEXT("Compile a program before replay."); return; }
	FEAnimPlayback A, B;
	if (!A.Bind(Program.Get()).bSuccess || !B.Bind(Program.Get()).bSuccess || !A.Start(Program->Entry) || !B.Start(Program->Entry))
	{
		Report = TEXT("Cannot bind replay.");
		return;
	}
	const double End = Commands.IsEmpty() ? Span : FMath::Max(Span,Commands.Last().At+.1);
	const int32 Count = FMath::Clamp(FMath::CeilToInt(FMath::Min(End,30.) * 60.), 1, 1800);
	int32 NextA = 0, NextB = 0;
	TArray<TSharedPtr<FJsonValue>> Events;
	TArray<TSharedPtr<FJsonValue>> Plans;
	// Sandbox the selector. These are two synchronized preview copies with measured CPU times.
	// This trial never installs partial measurements on a live surface.
	FEAnimScheduler Scheduler;
	FEAnimMeasurements Trial;
	Trial.Revision = FString::Printf(TEXT("EditorCPU_%u"),Rig->Signature());
	Trial.Population = 2;
	Trial.Direct.Name = TEXT("Direct");
	Trial.Shared.Name = TEXT("ExactShared");
	const UEAnimQualityProfile& Limits = Program->Quality ? *Program->Quality : *GetDefault<UEAnimQualityProfile>();
	int32 Predicted = 0, Selected = 0, Deficits = 0, Switches = 0;
	FString FirstRejection;
	FName LastDecision;
	double Direct = 0, Shared = 0;
	int32 Bad = INDEX_NONE;
	for (int32 Frame = 0; Frame < Count; ++Frame)
	{
		ReplayStep(A,NextA,Frame/60.,(Frame+1)/60.);
		ReplayStep(B,NextB,Frame/60.,(Frame+1)/60.);
		TArray<FTransform> Reference, Second, Cached, Warm;
		FEAnimPoseCache Cache;
		const double Begin = FPlatformTime::Seconds();
		const bool bDirect = A.Evaluate(Reference) && A.Evaluate(Second);
		const double DirectSeconds = FPlatformTime::Seconds() - Begin;
		Direct += DirectSeconds;
		const double SharedBegin = FPlatformTime::Seconds();
		const bool bCold = B.Evaluate(Cached, &Cache);
		const bool bWarm = B.Evaluate(Warm, &Cache);
		const double SharedSeconds = FPlatformTime::Seconds() - SharedBegin;
		Shared += SharedSeconds;
		bool bMatch = bDirect && bCold && bWarm && Reference.Num() == Second.Num() &&
			Reference.Num() == Cached.Num() && Cached.Num() == Warm.Num() &&
			A.CurrentState() == B.CurrentState() && A.Trace == B.Trace && A.Events.Num() == B.Events.Num();
		for (int32 i = 0; bMatch && i < Reference.Num(); ++i)
			bMatch = Reference[i].Equals(Cached[i], 1.e-5) && Second[i].Equals(Warm[i], 1.e-5);
		for (int32 i = 0; i < A.Events.Num(); ++i)
		{
			const auto& E = A.Events[i];
			bMatch = bMatch && E.Id == B.Events[i].Id && E.Kind == B.Events[i].Kind && E.State == B.Events[i].State &&
				E.Cycle == B.Events[i].Cycle && E.Seconds == B.Events[i].Seconds;
			if (bExport) Events.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%d %s %s %d %lld %.9f"),
				Frame, *E.State.ToString(), *E.Id.ToString(), int32(E.Kind), E.Cycle, E.Seconds)));
		}
		if (!bMatch && Bad == INDEX_NONE) Bad = Frame;
		Trial.Direct.Cost.Game = DirectSeconds * 1000.;
		Trial.Shared.Cost.Game = SharedSeconds * 1000.;
		Trial.Direct.bAvailable = bDirect;
		Trial.Shared.bAvailable = bCold && bWarm;
		Trial.Shared.bAccurate = Bad == INDEX_NONE;
		const FEAnimPlan Plan = Scheduler.Select(Trial,Trial.Revision,Trial.Population,Limits);
		Predicted += int32(Plan.bPredictedShared);
		Selected += int32(Plan.bShared);
		Deficits += int32(!Plan.bFeasible);
		Switches += int32(Plan.Reason == "Switched");
		LastDecision = Plan.Reason;
		if (FirstRejection.IsEmpty() && !Plan.Decision.Rejected.IsEmpty())
		{
			TArray<FName> Reasons;
			Plan.Decision.Rejected.GetKeys(Reasons);
			Reasons.Sort(FNameLexicalLess());
			FirstRejection = FString::Printf(TEXT("Frame %d    %s"),Frame,*Reasons[0].ToString());
		}
		if (bExport)
		{
			auto Row = MakeShared<FJsonObject>();
			Row->SetNumberField(TEXT("frame"),Frame);
			Row->SetNumberField(TEXT("directCpuMs"),Trial.Direct.Cost.Game);
			Row->SetNumberField(TEXT("sharedCpuMs"),Trial.Shared.Cost.Game);
			Row->SetBoolField(TEXT("predictedShared"),Plan.bPredictedShared);
			Row->SetBoolField(TEXT("selectedShared"),Plan.bShared);
			Row->SetBoolField(TEXT("feasible"),Plan.bFeasible);
			Row->SetStringField(TEXT("decision"),Plan.Reason.ToString());
			auto Rejected = MakeShared<FJsonObject>();
			for (const auto& Pair : Plan.Decision.Rejected) Rejected->SetNumberField(Pair.Key.ToString(),Pair.Value);
			Row->SetObjectField(TEXT("rejected"),Rejected);
			Plans.Add(MakeShared<FJsonValueObject>(Row));
		}
	}
	Report = Bad == INDEX_NONE ? FString::Printf(TEXT("Direct / shared CPU match over %d frames. Mean %.2f / %.2f us per pair"),
		Count, Direct*1.e6/Count, Shared*1.e6/Count) : FString::Printf(TEXT("First divergence at frame %d"), Bad);
	Report += FString::Printf(TEXT("\nScheduler trial    2 synchronized copies    CPU only\nExact shared    predicted %d    selected %d\nSwitches %d    deficits %d    last %s\nFirst rejection    %s"),
		Predicted,Selected,Switches,Deficits,*LastDecision.ToString(),FirstRejection.IsEmpty() ? TEXT("None") : *FirstRejection);
	if (bExport)
	{
		auto Fixture = MakeShared<FJsonObject>();
		Fixture->SetStringField(TEXT("source"), TEXT("Synthetic editor CPU replay of authored cues"));
		Fixture->SetBoolField(TEXT("synthetic"),true);
		Fixture->SetStringField(TEXT("asset"),Source);
		Fixture->SetStringField(TEXT("schedulerScope"), TEXT("Two synchronized copies, editor CPU timings only"));
		Fixture->SetNumberField(TEXT("gameBudgetMs"),Limits.GameThreadMs);
		Fixture->SetArrayField(TEXT("plans"),MoveTemp(Plans));
		TArray<TSharedPtr<FJsonValue>> Inputs;
		for (const auto& Command : Commands)
		{
			auto Item = MakeShared<FJsonObject>();
			Item->SetNumberField(TEXT("time"), Command.At);
			Item->SetStringField(TEXT("name"), Command.Name.ToString());
			if (!Command.Head.IsNone()) Item->SetStringField(TEXT("head"),Command.Head.ToString());
			if (Command.Value.IsSet()) Item->SetNumberField(TEXT("value"),Command.Value.GetValue());
			Inputs.Add(MakeShared<FJsonValueObject>(Item));
		}
		Fixture->SetArrayField(TEXT("commands"), Inputs);
		Fixture->SetNumberField(TEXT("version"), Program->Version);
		Fixture->SetStringField(TEXT("entry"), Program->Entry.ToString());
		Fixture->SetNumberField(TEXT("rig"), Rig->Signature());
		Fixture->SetNumberField(TEXT("hz"), 60);
		Fixture->SetNumberField(TEXT("steps"), Count);
		Fixture->SetNumberField(TEXT("divergence"), Bad);
		Fixture->SetArrayField(TEXT("expectedEvents"), Events);
		TArray<TSharedPtr<FJsonValue>> Keys;
		for (const auto& T : Bank->Takes)
			Keys.Add(MakeShared<FJsonValueString>(T.Id.ToString() + TEXT(" ") + T.DerivedKey));
		Fixture->SetArrayField(TEXT("takes"), Keys);
		FString Json;
		FJsonSerializer::Serialize(Fixture, TJsonWriterFactory<>::Create(&Json));
		const FString File = FPaths::ProjectSavedDir() / TEXT("ExtendedAnimation") /
			FGuid::NewGuid().ToString() + TEXT(".json");
		Report += FFileHelper::SaveStringToFile(Json, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
			? TEXT("\n") + File : TEXT("\nWrite failed");
	}
}
