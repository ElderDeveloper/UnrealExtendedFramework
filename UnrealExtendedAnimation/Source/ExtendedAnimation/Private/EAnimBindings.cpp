// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPlayback.h"

FEFResult FEAnimPlayback::Select(const FEAnimSelection& Choice)
{
	auto Invalid = [&](const FString& Detail){return FEFResult::InvalidArgument(TEXT("Animation"),Choice.State.ToString()+TEXT(" ")+Detail);};
	const auto* Selected = Program.IsValid() ? State(Choice.State) : nullptr;
	if (!Selected || !Program->Bank || !Program->Bank->Rig) return Invalid(TEXT("unknown selector state or binding"));
	const auto* Take = Program->Bank->FindTake(Selected->Clip);
	if (!Take || Choice.DerivedKey != Take->DerivedKey || Choice.RigSignature != Take->RigSignature)
		return Invalid(TEXT("selector revision mismatch"));
	if (!FMath::IsFinite(Choice.Seconds) || Choice.Seconds < 0 || (!Selected->bLoop && Choice.Seconds > Take->Duration))
		return Invalid(TEXT("selector time outside clip"));
	// A motion-search result joins an existing sample. Reconstruct durable state
	// without firing any earlier impulses or routing zero-time entry triggers.
	auto* Track = Tracks.FindByPredicate([&](const auto& T){const auto* S=State(T.State); return S && S->Group == Selected->Group;});
	if (!Track) return Invalid(TEXT("inactive selector group"));
	const auto Changed = Affected(State(Track->State),Selected);
	Track->State = Selected->Id;
	Track->Seconds = Choice.Seconds;
	Track->Age = Selected->Rate > 0 ? Choice.Seconds / Selected->Rate : Choice.Seconds;
	Track->bFinished = !Selected->bLoop && Choice.Seconds == Take->Duration;
	Queued.Remove(Selected->Group);
	Suspended.Remove(Selected->Group);
	Outgoing.RemoveAll([&](const auto& R){ return !Changed.IsValidIndex(R.Joint) || Changed[R.Joint]; });
	Previous.Reset();
	Latest.Reset();
	Events.Reset();
	RootDelta = FTransform::Identity;
	RebuildWindows();
	Remember();
	Record(TEXT("Selected ") + Selected->Id.ToString());
	return FEFResult::Success(TEXT("Animation"));
}

FEFResult FEAnimPlayback::Query(const FEAnimQuery& Request, FTransform& Out) const
{
	if (Request.Schema != UEAnimMotionProgram::DeadlineVersion ||
		(Request.Deadline != EEAnimDeadline::SameStep && Request.Deadline != EEAnimDeadline::Visual))
		return FEFResult::InvalidArgument(TEXT("Animation"), TEXT("Incompatible socket deadline"));
	if (!Socket(Request.Socket,Out))
		return FEFResult::InvalidArgument(TEXT("Animation"),TEXT("Unavailable socket ") + Request.Socket.ToString());
	return FEFResult::Success(TEXT("Animation"));
}

double FEAnimPlayback::NextWake() const
{
	double Next = TNumericLimits<double>::Max();
	for (const auto& Pair : Queued) Next = FMath::Min(Next,FMath::Max(0.,Pair.Value.Expiry - Now));
	for (const auto& T : Tracks)
	{
		// A finished source may still be held, with a request waiting for it.
		if (const auto* Held = T.bOverlay ? nullptr : State(T.State); Held && Queued.Contains(Held->Group) && Held->HoldSeconds > T.Age + 1.e-9)
			Next = FMath::Min(Next,Held->HoldSeconds - T.Age);
		if (T.bFinished) continue;
		const auto* S = State(T.State);
		if (!S || S->Clock != EEAnimClock::Source) return 0;
		if (S->Rate == 0) continue;
		const auto* Take = Program->Bank->FindTake(S->Clip);
		const auto* Data = Compiled.Find(T.State);
		if (!Take || !Data) return 0;
		const double Phase = S->bLoop ? FMath::Fmod(T.Seconds,Take->Duration) : T.Seconds;
		if (const auto* Request = T.bOverlay ? nullptr : Queued.Find(S->Group))
			if (const auto* Waiting = Rule(Request->Rule); Waiting && Waiting->Open > Phase + 1.e-9)
				Next = FMath::Min(Next,(Waiting->Open-Phase)/S->Rate);
		for (int32 Index : Data->Cues)
		{
			if (!Program->Cues.IsValidIndex(Index)) continue;
			const auto& Cue = Program->Cues[Index];
			if (!Cue.bEnabled || Cue.State != T.State) continue;
			if (Cue.Time > Phase + 1.e-9) Next = FMath::Min(Next,(Cue.Time-Phase)/S->Rate);
			else if (Cue.bWindow && Cue.End > Phase + 1.e-9) Next = FMath::Min(Next,(Cue.End-Phase)/S->Rate);
		}
		for (double Time : Data->Boundaries)
			if (Time > Phase + 1.e-9)
			{
				Next = FMath::Min(Next,(Time-Phase)/S->Rate);
				break;
			}
	}
	return Next;
}

float FEAnimPlayback::Influence(const FEAnimLayer* L) const
{
	if (!L) return 1.f;
	if (L->bMuted) return 0;
	return L->Weight * (L->ConfidenceInput.IsNone() ? 1.f : FMath::Clamp(Inputs.FindRef(L->ConfidenceInput),0.f,1.f));
}
