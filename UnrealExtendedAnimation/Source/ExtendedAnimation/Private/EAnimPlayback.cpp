// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPlayback.h"
#include "EAnimProviders.h"

SIZE_T FEAnimPlayback::GetAllocatedSize() const
{
	SIZE_T Bytes = Trace.GetAllocatedSize() + Inputs.GetAllocatedSize() + Explanation.GetAllocatedSize() +
		Windows.GetAllocatedSize() + Claims.GetAllocatedSize() + Events.GetAllocatedSize() + Tracks.GetAllocatedSize() +
		Suspended.GetAllocatedSize() + Queued.GetAllocatedSize() + States.GetAllocatedSize() + Layers.GetAllocatedSize() +
		Masks.GetAllocatedSize() + Compiled.GetAllocatedSize() + Operators.GetAllocatedSize() + Outgoing.GetAllocatedSize() +
		Previous.GetAllocatedSize() + Latest.GetAllocatedSize();
	if (Face) Bytes += sizeof(FEAnimFace) + Face->HistoryBytes();
	for (const auto& Line : Trace) Bytes += Line.GetAllocatedSize();
	for (const auto& Pair : Masks) Bytes += Pair.Value.GetAllocatedSize();
	for (const auto& Pair : Compiled)
	{
		const auto& StateData = Pair.Value;
		Bytes += StateData.Transitions.GetAllocatedSize() + StateData.Cues.GetAllocatedSize() + StateData.Boundaries.GetAllocatedSize();
		for (const auto& Rule : StateData.Transitions) Bytes += Rule.Value.GetAllocatedSize();
	}
	for (const auto& Op : Operators) Bytes += Op.Reads.GetAllocatedSize() + Op.Writes.GetAllocatedSize();
	return Bytes;
}

FEFResult FEAnimPlayback::Bind(UEAnimMotionProgram* InProgram)
{
	if (!InProgram) return FEFResult::InvalidArgument(TEXT("Animation"), TEXT("Missing program"));
	const FEFResult Result = InProgram->Validate();
	if (!Result.IsSuccess()) return Result;
	*this = FEAnimPlayback();
	Program.Reset(InProgram);
	TraceCapacity = GetDefault<UEAnimSettings>()->TraceCapacity;
	bKeepHistory = !Program->Bodies.IsEmpty() ||
		Program->Rules.ContainsByPredicate([](const auto& R){ return R.BlendSeconds > 0; });
	for (const auto& Input : Program->Inputs) Inputs.Add(Input.Id, Input.DefaultValue);
	for (int32 I = 0; I < Program->States.Num(); ++I)
	{
		const auto& S = Program->States[I];
		States.Add(S.Id,I);
		auto& Data = Compiled.Add(S.Id);
		const auto* Take = Program->Bank->FindTake(S.Clip);
		Data.Boundaries.Add(Take->Duration);
		for (const auto& Marker : Take->Markers)
		{
			Data.Boundaries.Add(Marker.Time);
			if (Marker.End > Marker.Time) Data.Boundaries.Add(Marker.End);
		}
	}
	for (int32 I = 0; I < Program->Cues.Num(); ++I)
	{
		const auto& Cue = Program->Cues[I];
		// Keep the row bound. An authored switch may change while the program
		// is live. Advance and NextWake consult the same current flag.
		Compiled.FindChecked(Cue.State).Cues.Add(I);
	}
	for (auto& Pair : Compiled) Pair.Value.Boundaries.Sort();
	for (int32 I = 0; I < Program->Rules.Num(); ++I)
	{
		const auto& R = Program->Rules[I];
		Compiled.FindChecked(R.From).Transitions.FindOrAdd(R.Trigger).Add(I);
	}
	for (int32 I = 0; I < Program->Layers.Num(); ++I) Layers.Add(Program->Layers[I].Id, I);
	for (const auto& Mask : Program->Masks)
	{
		TArray<float>& Values = Masks.Add(Mask.Id);
		for (const auto& Joint : Program->Bank->Rig->Joints) Values.Add(Mask.Weights.FindRef(Joint.Id));
	}
	CompileDependencies();
	return Result;
}

const FEAnimState* FEAnimPlayback::State(FName Id) const
{
	const int32* I = States.Find(Id);
	return I && Program->States.IsValidIndex(*I) && Program->States[*I].Id == Id ? &Program->States[*I] : nullptr;
}

const FEAnimLayer* FEAnimPlayback::Layer(FName Id) const
{
	const int32* I = Layers.Find(Id);
	return I && Program->Layers.IsValidIndex(*I) && Program->Layers[*I].Id == Id ? &Program->Layers[*I] : nullptr;
}

TArray<float> FEAnimPlayback::Weights(FName Mask) const { return Masks.FindRef(Mask); }
FName FEAnimPlayback::CurrentState() const { return Tracks.IsEmpty() ? NAME_None : Tracks[0].State; }
double FEAnimPlayback::Time() const { return Tracks.IsEmpty() ? 0 : Tracks[0].Seconds; }
bool FEAnimPlayback::Finished() const { return !Tracks.ContainsByPredicate([](const auto& T){ return !T.bFinished; }); }

void FEAnimPlayback::Record(FString Message)
{
	if (TraceCapacity <= 0) return;
	if (Trace.Num() >= TraceCapacity) Trace.RemoveAt(0, 1, EAllowShrinking::No);
	Trace.Add(MoveTemp(Message));
}

void FEAnimPlayback::Emit(FEAnimEvent Event)
{
	Record(FString::Printf(TEXT("%.6f %s %s %s"), Event.Seconds, *Event.State.ToString(),
		Event.Kind == EEAnimBoundary::Close ? TEXT("end") : Event.Kind == EEAnimBoundary::Open ? TEXT("begin") : TEXT("event"),
		*Event.Id.ToString()));
	Events.Add(Event);
}

bool FEAnimPlayback::Submit(const TMap<FName,float>& Values)
{
	if (!Program.IsValid()) return false;
	for (const auto& Pair : Values)
	{
		const auto* Input = Program->Inputs.FindByPredicate([&](const auto& I){ return I.Id == Pair.Key; });
		if (!Input || !FMath::IsFinite(Pair.Value)) return false;
		if (Input->Type == EEAnimInputType::Boolean && Pair.Value != 0 && Pair.Value != 1) return false;
		if (Input->Type == EEAnimInputType::Integer && FMath::TruncToFloat(Pair.Value) != Pair.Value) return false;
	}
	Inputs.Append(Values);
	return true;
}

bool FEAnimPlayback::SubmitFace(FName Head, int64 Serial, double PresentationSeconds, const TMap<FName,float>& Values, float Confidence)
{
	return Face && Program.IsValid() && Program->Bank && Program->Bank->Rig &&
		Face->Submit(*Program->Bank->Rig, Program->Channels, Head, Serial, PresentationSeconds, Values, Confidence);
}

bool FEAnimPlayback::Start(FName Id)
{
	if (!Program.IsValid()) return false;
	if (Id.IsNone()) Id = Program->Entry;
	const FEAnimState* Main = State(Id);
	if (!Main) return false;
	Tracks.Reset();
	Tracks.Add(FEAnimTrack{Id});
	for (const auto& Group : Program->Groups)
		if (Group.Id != Main->Group && !Group.Entry.IsNone()) Tracks.Add(FEAnimTrack{Group.Entry});
	Queued.Reset();
	Suspended.Reset();
	Outgoing.Reset();
	Trace.Reset();
	Explanation.Reset();
	Events.Reset();
	Now = 0;
	Face.Reset();
	if (!Program->Channels.IsEmpty())
	{
		Face = MakeUnique<FEAnimFace>();
		Face->Head = Program->Channels[0].Head;
		Face->Sample(*Program->Bank->Rig, Program->Channels, 0, true);
	}
	RootDelta = FTransform::Identity;
	Record(TEXT("Start ") + Id.ToString());
	for (const auto& T : Tracks)
		if (!State(T.State) || !Program->Bank->FindTake(State(T.State)->Clip)) return false;
	RebuildWindows();
	const auto InitialTracks = Tracks;
	for (int32 I = 0; I < InitialTracks.Num(); ++I)
		if (Tracks[I].State == InitialTracks[I].State) Enter(InitialTracks[I].State);
	Previous.Reset();
	Latest.Reset();
	Remember();
	return true;
}

void FEAnimPlayback::Enter(FName Id)
{
	// A live authoring edit after Bind must never recurse indefinitely.
	if (EntryDepth >= FMath::Min(128, States.Num()))
	{
		Record(TEXT("Aborted recursive entry ") + Id.ToString());
		return;
	}
	TGuardValue<int32> Guard(EntryDepth, EntryDepth + 1);
	const auto* Take = Program->Bank->FindTake(State(Id)->Clip);
	for (const auto& M : Take->Markers)
		if (M.Time == 0) Emit({M.Id, Id, 0, 0, M.End > 0 ? EEAnimBoundary::Open : EEAnimBoundary::Impulse});
	for (const auto& C : Program->Cues)
	{
		if (!C.bEnabled || C.State != Id || C.Time != 0) continue;
		Emit({C.Id, Id, 0, 0, C.bWindow ? EEAnimBoundary::Open : EEAnimBoundary::Impulse});
		if (!C.Trigger.IsNone() && Trigger(C.Trigger)) break;
	}
}

void FEAnimPlayback::Remember()
{
	if (!bKeepHistory) return;
	if (LatestTime < Now)
	{
		Swap(Previous, Latest);
		PreviousTime = LatestTime;
	}
	LatestTime = Now;
	Locals(Latest, nullptr);
}

void FEAnimPlayback::RebuildWindows()
{
	Windows.Reset();
	Claims.Reset();
	for (const auto& T : Tracks)
	{
		const auto* S = State(T.State);
		if (!S) continue;
		const auto* Take = Program->Bank->FindTake(S->Clip);
		if (!Take) continue;
		const double At = S->bLoop ? FMath::Fmod(T.Seconds, Take->Duration) : T.Seconds;
		for (const auto& M : Take->Markers)
			if (M.Time <= At && At < M.End) Windows.Add(M.Id);
		for (const auto& Cue : Program->Cues)
			if (Cue.bEnabled && Cue.State == S->Id && Cue.bWindow && Cue.Time <= At && At < Cue.End)
			{
				Windows.Add(Cue.Id);
				if (!Cue.Claim.IsNone()) Claims.Add(Cue.Claim);
			}
	}
}

void FEAnimPlayback::Seek(double Seconds)
{
	if (!FMath::IsFinite(Seconds) || Seconds < 0) return;
	Tracks.RemoveAll([](const auto& T){ return T.bOverlay; });
	for (auto& T : Tracks)
	{
		const auto* S = State(T.State);
		if (!S) continue;
		const auto* Take = Program->Bank->FindTake(S->Clip);
		if (!Take) continue;
		T.Seconds = S->bLoop ? Seconds : FMath::Min(Seconds, Take->Duration);
		T.Age = S->Rate > 0 ? Seconds / S->Rate : Seconds;
		T.bFinished = !S->bLoop && Seconds >= Take->Duration;
	}
	Outgoing.Reset();
	Previous.Reset();
	Latest.Reset();
	Remember();
	Events.Reset();
	Queued.Reset();
	Suspended.Reset();
	RootDelta = FTransform::Identity;
	RebuildWindows();
	if (Face)
	{
		const FName Head = Face->Head;
		const int64 Line = Face->Serial;
		*Face = FEAnimFace();
		Face->Head = Head;
		Face->Serial = Line;
		Face->Sample(*Program->Bank->Rig, Program->Channels, Seconds, true);
	}
	Record(FString::Printf(TEXT("Seek %.6f"), Seconds));
}

TBitArray<> FEAnimPlayback::Affected(const FEAnimState* Source, const FEAnimState* Target) const
{
	const auto& Rig = *Program->Bank->Rig;
	TBitArray<> Changed(false, Rig.Joints.Num());
	for (const FEAnimState* S : {Source, Target})
	{
		const auto* L = Layer(S->Layer);
		const auto* Mask = L ? Masks.Find(L->Mask) : nullptr;
		const auto* Take = Program->Bank->FindTake(S->Clip);
		if (!Take || (L && (L->bMuted || L->Weight <= 0))) continue;
		for (int32 I = 0; I < Changed.Num(); ++I)
			if (Take->Presence.IsValidIndex(I) && Take->Presence[I] && (!Mask || (Mask->IsValidIndex(I) && (*Mask)[I] > 0))) Changed[I] = true;
	}
	return Changed;
}

void FEAnimPlayback::Carry(const TBitArray<>& Changed, double Seconds, EEAnimBlend Curve, TFunctionRef<void()> Swap)
{
	TArray<FTransform> Old, Incoming;
	if (Seconds > 0) Locals(Old, nullptr);
	Outgoing.RemoveAll([&](const auto& R){ return !Changed.IsValidIndex(R.Joint) || Changed[R.Joint]; });
	Swap();
	if (Old.IsEmpty() || !Locals(Incoming,nullptr) || Incoming.Num() != Old.Num()) return;
	const TArray<FTransform>& Prior = LatestTime < Now ? Latest : Previous;
	const double Span = Now - (LatestTime < Now ? LatestTime : PreviousTime);
	for (TConstSetBitIterator<> It(Changed); It; ++It)
	{
		const int32 J = It.GetIndex();
		const auto& A = Old[J];
		const auto& B = Incoming[J];
		FVector Linear = FVector::ZeroVector, Angular = FVector::ZeroVector;
		if (Curve == EEAnimBlend::Inertial && Prior.IsValidIndex(J)) FEAnimDynamics::Velocity(Prior[J],A,Span,Linear,Angular);
		FQuat Q = A.GetRotation() * B.GetRotation().Inverse();
		if (Q.W < 0) Q = Q * -1.;
		const FVector Offset = A.GetLocation() - B.GetLocation();
		const FVector Angle = Q.ToRotationVector();
		Outgoing.Add({J, Offset, Angle, A.GetScale3D() - B.GetScale3D(),
			Linear.GetClampedToMaxSize(2 * Offset.Size() / Seconds),
			Angular.GetClampedToMaxSize(2 * Angle.Size() / Seconds), Now, Seconds, Curve});
	}
}

bool FEAnimPlayback::Change(const FEAnimRule& Rule)
{
	const int32 At = Tracks.IndexOfByPredicate([&](const auto& Track){ return Track.State == Rule.From && !Track.bOverlay; });
	const auto* Target = State(Rule.To);
	if (At < 0 || !Target) return false;
	const auto* Source = State(Rule.From);
	if (!Source || !Program->Bank->FindTake(Target->Clip)) return false;
	if (Rule.Policy == EEAnimInterrupt::Overlay)
	{
		Carry(Affected(Target,Target), Rule.BlendSeconds, Rule.Curve, [&]
		{
			// A second request restarts the same overlay. Different overlays may run together.
			Tracks.RemoveAll([&](const auto& T){ return T.bOverlay && T.State == Rule.To; });
			Tracks.Add(FEAnimTrack{Rule.To, 0, false, true, 0, Rule.Id});
		});
		Record(TEXT("Overlay ") + Rule.Id.ToString());
	}
	else
	{
		auto Changed = Affected(Source,Target);
		auto Stops = [&](const FEAnimTrack& T)
		{
			const auto* S = T.bOverlay && Rule.Policy == EEAnimInterrupt::ForceStop ? State(T.State) : nullptr;
			return S && S->Group == Target->Group;
		};
		for (const auto& T : Tracks)
			if (Stops(T)) Changed.CombineWithBitwiseOR(Affected(State(T.State),State(T.State)), EBitwiseOperatorFlags::MaxSize);
		Carry(Changed, Rule.BlendSeconds, Rule.Curve, [&]
		{
			if (Rule.Policy == EEAnimInterrupt::Suspend) Suspended.Add(Target->Group, Tracks[At]);
			if (Rule.Policy == EEAnimInterrupt::ForceStop) Suspended.Remove(Target->Group);
			Queued.Remove(Target->Group);
			Tracks[At] = FEAnimTrack{Rule.To};
			// Overlays follow every group track, so this cannot move the entry above.
			Tracks.RemoveAll(Stops);
		});
		Record(TEXT("Transition ") + Rule.Id.ToString());
	}
	RebuildWindows();
	Enter(Rule.To);
	return true;
}

const FEAnimRule* FEAnimPlayback::Rule(FName Id) const
{
	return Program->Rules.FindByPredicate([Id](const auto& R){ return R.Id == Id; });
}

EEAnimGate FEAnimPlayback::Check(const FEAnimRule& R) const
{
	const auto* T = Tracks.FindByPredicate([&](const auto& Track){ return Track.State == R.From && !Track.bOverlay; });
	const auto* S = T ? State(R.From) : nullptr;
	const auto* Take = S ? Program->Bank->FindTake(S->Clip) : nullptr;
	if (!Take) return EEAnimGate::Inactive;
	if (!R.Guard.IsNone() && Inputs.FindRef(R.Guard) < R.Threshold) return EEAnimGate::Guard;
	constexpr double Epsilon = 1.e-9;
	if (R.WaitsForHold() && T->Age + Epsilon < S->HoldSeconds) return EEAnimGate::Hold;
	const double At = (S->bLoop ? FMath::Fmod(T->Seconds, Take->Duration) : T->Seconds) + Epsilon;
	return At < R.Open ? EEAnimGate::Early : R.Close > 0 && At >= R.Close ? EEAnimGate::Late : EEAnimGate::Open;
}

bool FEAnimPlayback::Trigger(FName Name)
{
	if (!Program.IsValid() || Name.IsNone()) return false;
	TArray<const FEAnimRule*> Winners;
	FString Failed;
	for (const auto& T : Tracks)
	{
		// An overlay plays to its end and takes no rules of its own.
		if (T.bOverlay) continue;
		const FEAnimRule* Best = nullptr;
		const auto* Data = Compiled.Find(T.State);
		const auto* Rules = Data ? Data->Transitions.Find(Name) : nullptr;
		if (!Rules) continue;
		for (int32 Index : *Rules)
		{
			if (!Program->Rules.IsValidIndex(Index)) continue;
			const auto& R = Program->Rules[Index];
			if (R.From != T.State || R.Trigger != Name) continue;
			const auto Gate = Check(R);
			if (Gate != EEAnimGate::Open && !Waits(R,Gate))
			{
				if (Failed.IsEmpty()) Failed = R.Id.ToString() + (Gate == EEAnimGate::Hold ? TEXT(" held by ") + T.State.ToString() : Gate == EEAnimGate::Early ? FString(TEXT(" too early")) :
					Gate == EEAnimGate::Late ? FString(TEXT(" expired")) : TEXT(" failed ") + R.Guard.ToString());
				continue;
			}
			if (!Best || R.Priority > Best->Priority || (R.Priority == Best->Priority && R.Id.LexicalLess(Best->Id))) Best = &R;
		}
		if (Best) Winners.Add(Best);
	}
	Explanation = Failed.IsEmpty() ? TEXT("No eligible rule for ") + Name.ToString() : Failed;
	bool bAccepted = false;
	for (const FEAnimRule* R : Winners)
	{
		const auto* From = State(R->From);
		if (!From || R->Policy == EEAnimInterrupt::Reject) continue;
		if (R->Policy == EEAnimInterrupt::Queue && (Claims.Num() > 0 || Waits(*R,Check(*R))))
		{
			const FRequest* Pending = Queued.Find(From->Group);
			if ((Pending && Pending->Priority > R->Priority) || (!Pending && Queued.Num() >= GetDefault<UEAnimSettings>()->MaxQueuedRequests)) continue;
			Queued.Add(From->Group, FRequest{R->Id, Now + R->QueueSeconds, R->Priority});
			Explanation = TEXT("Queued ") + R->Id.ToString();
			bAccepted = true;
		}
		else if (Change(*R))
		{
			Explanation = FString::Printf(TEXT("Winner %s priority %d %s"), *R->Id.ToString(), R->Priority, *Failed);
			bAccepted = true;
		}
	}
	Record(Explanation);
	return bAccepted;
}

void FEAnimPlayback::Advance(double DeltaSeconds)
{
	AdvanceClocks(DeltaSeconds, DeltaSeconds, 0, Time() + DeltaSeconds);
}

void FEAnimPlayback::AdvanceClocks(double Delta, double Presentation, double Distance, double ExternalTime)
{
	if (!Program.IsValid() || !FMath::IsFinite(Delta) || Delta < 0 || !FMath::IsFinite(Presentation) || Presentation < 0 ||
		!FMath::IsFinite(Distance) || Distance < 0 || !FMath::IsFinite(ExternalTime) || ExternalTime < 0) return;
	Events.Reset();
	RootDelta = FTransform::Identity;
	double Left = 1;
	constexpr double Epsilon = 1.e-9;
	while (Left > Epsilon)
	{
		struct FBoundary { FEAnimEvent Event; FName Trigger; };
		TArray<FBoundary, TInlineAllocator<8>> Crossings;
		TArray<double, TInlineAllocator<4>> Speeds;
		double Step = Left;
		auto Shorten = [&](double Fraction)
		{
			if (Fraction < Step - Epsilon) { Crossings.Reset(); Step = Fraction; }
		};
		if (Delta > 0)
			for (const auto& Pair : Queued)
				if (Pair.Value.Expiry > Now + Epsilon) Shorten((Pair.Value.Expiry - Now) / Delta);
		for (const auto& T : Tracks)
		{
			const auto* S = State(T.State);
			if (!S) return;
			const auto* Take = Program->Bank->FindTake(S->Clip);
			if (!Take) return;
			const double D = Take->Duration;
			double Speed = Delta * S->Rate;
			if (S->Clock == EEAnimClock::Presentation) Speed = Presentation * S->Rate;
			if (S->Clock == EEAnimClock::Distance) Speed = Distance / S->DistancePerCycle * D * S->Rate;
			if (S->Clock == EEAnimClock::External) Speed = FMath::Max(0., ExternalTime - T.Seconds) / Left;
			Speeds.Add(T.bFinished ? 0. : Speed);
			// Stop where the source's hold ends, so a waiting rule starts on that exact time.
			if (Delta > 0 && !T.bOverlay && Queued.Contains(S->Group) && S->HoldSeconds > T.Age + Epsilon) Shorten((S->HoldSeconds - T.Age) / Delta);
			if (T.bFinished || Speed <= 0) continue;
			if (const auto* Request = T.bOverlay ? nullptr : Queued.Find(S->Group))
			{
				// Stop where the waiting rule opens, so it starts on that exact time.
				const auto* Waiting = Rule(Request->Rule);
				const double Phase = S->bLoop ? FMath::Fmod(T.Seconds, D) : T.Seconds;
				if (Waiting && Waiting->From == T.State && Waiting->Open > Phase + Epsilon) Shorten((Waiting->Open - Phase) / Speed);
			}
			if (!S->bLoop) Shorten(FMath::Max(0., D - T.Seconds) / Speed);
			auto Consider = [&](double At, FName Id, EEAnimBoundary Kind, FName Trigger = NAME_None)
			{
				int64 Cycle = S->bLoop ? FMath::Max<int64>(0, FMath::FloorToInt64((T.Seconds - At + Epsilon) / D) + 1) : 0;
				const double Absolute = Cycle * D + At;
				if (Absolute <= T.Seconds + Epsilon || Absolute > T.Seconds + Speed * Step + Epsilon) return;
				Shorten((Absolute - T.Seconds) / Speed);
				Crossings.Add({{Id, T.State, Absolute, Cycle, Kind}, Trigger});
			};
			for (const auto& Mark : Take->Markers)
			{
				Consider(Mark.Time, Mark.Id, Mark.End > Mark.Time ? EEAnimBoundary::Open : EEAnimBoundary::Impulse);
				if (Mark.End > Mark.Time) Consider(Mark.End, Mark.Id, EEAnimBoundary::Close);
			}
			for (int32 Index : Compiled.FindChecked(T.State).Cues)
			{
				if (!Program->Cues.IsValidIndex(Index)) continue;
				const auto& C = Program->Cues[Index];
				if (!C.bEnabled) continue;
				if (C.State != T.State) continue;
				Consider(C.Time, C.Id, C.bWindow ? EEAnimBoundary::Open : EEAnimBoundary::Impulse, C.Trigger);
				if (C.bWindow) Consider(C.End, C.Id, EEAnimBoundary::Close);
			}
		}
		for (int32 I = 0; I < Tracks.Num(); ++I)
		{
			auto& T = Tracks[I];
			const auto* S = State(T.State);
			const auto* Take = Program->Bank->FindTake(S->Clip);
			const double Before = T.Seconds;
			T.Age += Step * Delta;
			T.Seconds += Speeds[I] * Step;
			if (!S->bLoop && T.Seconds >= Take->Duration - Epsilon) { T.Seconds = Take->Duration; T.bFinished = true; }
			if (I == 0 && Take->RootPolicy == EEAnimRootPolicy::Extract)
			{
				FTransform A, B;
				if (Take->SampleRoot(*Program->Bank->Rig, Before, A) && Take->SampleRoot(*Program->Bank->Rig, T.Seconds, B))
					RootDelta = B.GetRelativeTransform(A) * RootDelta;
			}
		}
		Left -= Step;
		Now += Step * Delta;
		for (auto It = Queued.CreateIterator(); It; ++It)
			if (It.Value().Expiry <= Now + Epsilon) It.RemoveCurrent();
		RebuildWindows();
		// A transition can enter a state whose cue starts an overlay. Index the
		// tracks, because that addition may move them.
		for (int32 I = 0; I < Tracks.Num(); ++I)
		{
			if (Tracks[I].bOverlay) continue;
			const FName Group = State(Tracks[I].State)->Group;
			if (const auto* Request = Queued.Find(Group); Request && (Tracks[I].bFinished || Claims.IsEmpty()))
			{
				const auto* Waiting = Rule(Request->Rule);
				const auto Gate = Waiting ? Check(*Waiting) : EEAnimGate::Late;
				if (Gate == EEAnimGate::Open) Change(*Waiting);
				else if (Gate == EEAnimGate::Late) Queued.Remove(Group);
			}
			if (Tracks[I].bFinished && Suspended.Contains(Group)) Suspended.RemoveAndCopyValue(Group, Tracks[I]);
		}
		Crossings.StableSort([](const FBoundary& A, const FBoundary& B){ return A.Event.Kind < B.Event.Kind; });
		for (const auto& B : Crossings)
			if (!B.Trigger.IsNone()) Trigger(B.Trigger);
		for (const auto& B : Crossings)
			if (Tracks.ContainsByPredicate([&](const auto& T){ return T.State == B.Event.State; })) Emit(B.Event);
		for (int32 I = Tracks.Num() - 1; I >= 0; --I)
		{
			if (!Tracks[I].bOverlay || !Tracks[I].bFinished) continue;
			const auto* Ended = State(Tracks[I].State);
			const auto* Started = Rule(Tracks[I].Rule);
			Carry(Affected(Ended,Ended), Started ? Started->BlendSeconds : 0., Started ? Started->Curve : EEAnimBlend::Inertial, [&]{ Tracks.RemoveAt(I); });
			Record(TEXT("Overlay ended ") + Ended->Id.ToString());
		}
		if (Step == 0 && Finished()) break;
	}
	RebuildWindows();
	Outgoing.RemoveAll([&](const auto& R){ return Now - R.Start >= R.Duration; });
	Remember();
	if (Face && Presentation > 0)
		Face->Sample(*Program->Bank->Rig, Program->Channels, Face->Clock + Presentation);
}

bool FEAnimPlayback::Locals(TArray<FTransform>& Out, FEAnimPoseCache* Cache) const
{
	if (!Program.IsValid() || !Program->Bank || !Program->Bank->Rig || Tracks.IsEmpty()) return false;
	const UEAnimRigBinding& Rig = *Program->Bank->Rig;
	Out.Reset(Rig.Joints.Num());
	for (const auto& J : Rig.Joints) Out.Add(J.Rest);
	auto Ordered = Tracks;
	Ordered.StableSort([&](const auto& A, const auto& B)
	{
		auto Rank = [&](const auto& T)
		{
			const auto* S = State(T.State);
			const auto* L = S ? Layer(S->Layer) : nullptr;
			return L ? L->Rank() : MIN_int64;
		};
		return Rank(A) < Rank(B);
	});
	TSet<FName> UsedSets;
	for (const auto& T : Ordered)
	{
		const auto* S = State(T.State);
		if (!S) return false;
		const auto* L = Layer(S->Layer);
		if (Influence(L) <= 0) continue;
		if (L && !L->PeerSet.IsNone())
		{
			if (UsedSets.Contains(L->PeerSet)) continue;
			UsedSets.Add(L->PeerSet);
			TArray<FVector3d> Sums;
			Sums.Init(FVector3d::ZeroVector,Out.Num());
			for (const auto& Peer : Ordered)
			{
				const auto* PS = State(Peer.State);
				const auto* PL = PS ? Layer(PS->Layer) : nullptr;
				if (!PL || PL->PeerSet != L->PeerSet || Influence(PL) <= 0) continue;
				const auto* Source = Program->Bank->FindTake(PS->Clip);
				const auto* Mask = Masks.Find(PL->Mask);
				TArray<FTransform> Samples;
				if (!Source || !Source->Sample(Rig,Peer.Seconds,Samples)) return false;
				for (int32 J = 0; J < Out.Num(); ++J)
				{
					const double W = Influence(PL) * (Mask ? (*Mask)[J] : 1);
					if (W <= 0) continue;
					const auto Present = Source->Presence[J];
					auto& V = Out[J];
					const auto& A = Samples[J];
					auto Alpha = [W](double& Sum){ Sum += W; return W / Sum; };
					if (Present & FEAnimTake::Rotation) V.SetRotation(FQuat::Slerp(V.GetRotation(),A.GetRotation(),Alpha(Sums[J].X)).GetNormalized());
					if (Present & FEAnimTake::Translation) V.SetTranslation(FMath::Lerp(V.GetTranslation(),A.GetTranslation(),Alpha(Sums[J].Y)));
					if (Present & FEAnimTake::Scale) V.SetScale3D(FMath::Lerp(V.GetScale3D(),A.GetScale3D(),Alpha(Sums[J].Z)));
				}
			}
			continue;
		}
		const auto* Take = Program->Bank->FindTake(S->Clip);
		if (!Take) return false;
		const double At = S->bLoop ? FMath::Fmod(T.Seconds, Take->Duration) : T.Seconds;
		const FEAnimSampleKey Key{Take, &Rig, At};
		TArray<FTransform> Local;
		const TArray<FTransform>* Sample = Cache ? Cache->Samples.Find(Key) : nullptr;
		if (!Sample)
		{
			if (!Take->Sample(Rig, At, Local)) return false;
			Sample = Cache ? &Cache->Samples.Add(Key, MoveTemp(Local)) : &Local;
		}
		const TArray<float>* Mask = L ? Masks.Find(L->Mask) : nullptr;
		if (!FEAnimMotion::Compose(Rig, *Take, *Sample, Mask ? TConstArrayView<float>(*Mask) : TConstArrayView<float>(),
			Influence(L), L && L->Mode == EEAnimLayerMode::Additive, Out)) return false;
	}
	for (const auto& R : Outgoing)
	{
		if (!Out.IsValidIndex(R.Joint)) return false;
		auto& Transform = Out[R.Joint];
		const double X = FMath::Clamp((Now - R.Start) / R.Duration, 0., 1.);
		const double Weight = R.Curve == EEAnimBlend::Linear ? 1 - X : 1 - X * X * (3 - 2 * X);
		const double Tangent = R.Duration * X * (1 - X) * (1 - X);
		Transform.AddToTranslation(Weight * R.Position + Tangent * R.Velocity);
		const FQuat Offset = FQuat::MakeFromRotationVector(Weight * R.Rotation + Tangent * R.Angular);
		Transform.SetRotation((Offset * Transform.GetRotation()).GetNormalized());
		Transform.SetScale3D((Transform.GetScale3D() + Weight * R.Scale).ComponentMax(FVector(UE_SMALL_NUMBER)));
	}
	return true;
}

bool FEAnimPlayback::Evaluate(TArray<FTransform>& Out, FEAnimPoseCache* Cache) const
{
	TArray<FTransform> Local;
	if (!Locals(Local, Cache)) return false;
	const auto Fence = Fenced();
	// Apply once after body interruptions, outside the common sample cache and outgoing residual.
	if (Face)
	{
		TArray<TPair<int32,FTransform>> Kept;
		for (TConstSetBitIterator<> It(Fence); It; ++It) Kept.Emplace(It.GetIndex(),Local[It.GetIndex()]);
		Face->Pose(Local);
		for (const auto& Joint : Kept) Local[Joint.Key] = Joint.Value;
	}
	const auto& Rig = *Program->Bank->Rig;
	const bool bBuilt = Cache && !Rig.Joints[0].bPrivate ? Cache->Resolve(Rig,Local,Out) :
		FEAnimMotion::BuildComponentPose(Rig, Local, Out);
	if (!bBuilt) return false;
	return FEAnimContacts::Solve(Rig, Program->Constraints, Out, nullptr, &Fence);
}

TBitArray<> FEAnimPlayback::Fenced() const
{
	TBitArray<> Joints;
	for (const auto& T : Tracks)
	{
		const auto* S = State(T.State);
		const auto* L = S ? Layer(S->Layer) : nullptr;
		if (!L || L->Mode != EEAnimLayerMode::Protect || Influence(L) <= 0) continue;
		Joints.CombineWithBitwiseOR(Affected(S,S), EBitwiseOperatorFlags::MaxSize);
	}
	return Joints;
}

bool FEAnimPlayback::Socket(FName SocketId, FTransform& Out) const
{
	TArray<FTransform> Pose;
	return Evaluate(Pose) && Program->Bank->Rig->SocketTransform(SocketId, Pose, Out);
}
