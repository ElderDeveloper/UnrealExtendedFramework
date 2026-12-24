// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimProviders.h"

#if WITH_EDITOR
FEAnimScene::FObserved& FEAnimScene::OnObserved()
{
	static FObserved Event;
	return Event;
}
#endif

FEFResult FEAnimScene::Begin(const UEAnimMotionProgram& Program, const TMap<FName,FGuid>& Members,
	FGuid Entity, int64 Life, int64 Serial, FName From, FName To, double Transfer)
{
	const auto Valid = Program.Validate();
	if (!Valid.IsSuccess()) return Valid;
	if (!Entity.IsValid() || Life <= 0 || Serial <= 0 || !Members.Contains(From) || !Members.Contains(To) ||
		From == To || !(Transfer > 0) || !FMath::IsFinite(Transfer))
		return FEFResult::InvalidArgument(TEXT("Animation"), TEXT("Invalid scene lifetime, transfer or participants"));
	TSet<FGuid> Occupied;
	TSet<FName> Reserved;
	FName CommonMarker;
	for (const auto& Role : Program.Roles)
	{
		const auto* Actor = Members.Find(Role.Id);
		if (!Actor && !Role.bRequired) continue;
		if (!Actor || !Actor->IsValid() || Occupied.Contains(*Actor) || (!Role.Claim.IsNone() && Reserved.Contains(Role.Claim)))
			return FEFResult::InvalidArgument(TEXT("Animation"), TEXT("Role or claim unavailable: ") + Role.Id.ToString());
		Occupied.Add(*Actor);
		if (!Role.Marker.IsNone())
		{
			const auto* State = Program.States.FindByPredicate([&](const auto& S){return S.Id == Role.State;});
			const auto* Take = State ? Program.Bank->FindTake(State->Clip) : nullptr;
			if (!Take || (!CommonMarker.IsNone() && CommonMarker != Role.Marker) ||
				!Take->Markers.ContainsByPredicate([&](const auto& M){return M.Id == Role.Marker && FMath::IsNearlyEqual(M.Time,Role.Beat,1.e-5);}))
				return FEFResult::InvalidArgument(TEXT("Animation"), TEXT("Marker mismatch for role ") + Role.Id.ToString());
			CommonMarker = Role.Marker;
		}
		if (!Role.Claim.IsNone()) Reserved.Add(Role.Claim);
	}
	if (Members.Num() != Occupied.Num())
		return FEFResult::InvalidArgument(TEXT("Animation"), TEXT("Unknown participant"));
	Snapshot = {};
	Snapshot.Entity = Entity;
	Snapshot.Life = Life;
	Snapshot.Serial = Serial;
	Snapshot.Revision = 1;
	Snapshot.Owner = From;
	Snapshot.Members = Members;
	for (const auto& Role : Program.Roles)
		if (Members.Contains(Role.Id)) Snapshot.Targets.Add(Role.Id,Role.Anchor);
	Snapshot.Beat = Transfer;
	Snapshot.Giver = From;
	Snapshot.Recipient = To;
	bAuthority = true;
#if WITH_EDITOR
	if (IsInGameThread()) OnObserved().Broadcast(Snapshot, nullptr, true, EEAnimDelivery::Accepted);
#endif
	return FEFResult::Success(TEXT("Animation"));
}

bool FEAnimScene::AdvanceTo(double Seconds, bool bCancel)
{
	if (!bAuthority || Snapshot.bTerminal || !Snapshot.Entity.IsValid() || Snapshot.Recipient.IsNone() ||
		Seconds < Snapshot.Time || !FMath::IsFinite(Seconds)) return false;
	const bool bCrossed = !Snapshot.bCommitted && (Seconds > Snapshot.Beat || (!bCancel && Seconds == Snapshot.Beat));
	if (bCrossed)
	{
		Snapshot.bCommitted = true;
		Snapshot.Owner = Snapshot.Recipient;
	}
	Snapshot.bTerminal = bCancel;
	Snapshot.Time = Seconds;
	if (bCancel) Snapshot.Windows.Reset();
	++Snapshot.Revision;
#if WITH_EDITOR
	if (IsInGameThread()) OnObserved().Broadcast(Snapshot, nullptr, false, EEAnimDelivery::Accepted);
#endif
	return bCrossed;
}

double FEAnimScene::SourceSeconds(const FEAnimSceneRole& Role, double Duration, double SceneEnd) const
{
	const double Beat = Snapshot.Beat;
	if (Snapshot.Time <= Beat) return Role.Beat * Snapshot.Time / Beat;
	return FMath::Lerp(Role.Beat, Duration, FMath::Clamp((Snapshot.Time - Beat) / FMath::Max(UE_SMALL_NUMBER, SceneEnd - Beat), 0., 1.));
}

EEAnimDelivery FEAnimScene::Apply(const FEAnimSnapshot& Update, bool bBaseline)
{
	if (Update.Version != FEAnimSnapshot::Schema || !Update.Entity.IsValid() || Update.Life <= 0 || Update.Serial <= 0 ||
		Update.Revision <= 0 || !(Update.Time >= 0) || !FMath::IsFinite(Update.Time) || !(Update.Rate >= 0) ||
		!FMath::IsFinite(Update.Rate) || !(Update.Beat > 0) || !FMath::IsFinite(Update.Beat) ||
		Update.Giver == Update.Recipient || !Update.Members.Contains(Update.Giver) || !Update.Members.Contains(Update.Recipient) ||
		Update.Owner != (Update.bCommitted ? Update.Recipient : Update.Giver) ||
		(Update.bCommitted && Update.Time < Update.Beat) || (!Update.bCommitted && Update.Time > Update.Beat) ||
		Update.AcknowledgedInput < 0 || (Update.Travel && !Update.Travel->IsValid())) return EEAnimDelivery::Invalid;
	if (Update.Members.Num() > 64 || Update.Targets.Num() > 64 || Update.Windows.Num() > 64 ||
		Update.Windows.Contains(NAME_None) || (Update.bTerminal && !Update.Windows.IsEmpty())) return EEAnimDelivery::Invalid;
	TSet<FGuid> Unique;
	for (const auto& Pair : Update.Members)
	{
		if (Pair.Key.IsNone() || !Pair.Value.IsValid() || Unique.Contains(Pair.Value)) return EEAnimDelivery::Invalid;
		Unique.Add(Pair.Value);
	}
	for (const auto& Pair : Update.Targets)
		if (Pair.Key.IsNone() || !Pair.Value.IsValid()) return EEAnimDelivery::Invalid;
	if (Snapshot.Entity.IsValid() && Update.Entity != Snapshot.Entity) return EEAnimDelivery::Invalid;
	if (Update.Life < Snapshot.Life || (Update.Life == Snapshot.Life && Update.Serial < Snapshot.Serial)) return EEAnimDelivery::Stale;
	const bool bSamePlay = Update.Life == Snapshot.Life && Update.Serial == Snapshot.Serial;
	if (bSamePlay && (Snapshot.bTerminal || Update.Revision <= Snapshot.Revision)) return EEAnimDelivery::Stale;
	if (!bBaseline && (!bSamePlay || Update.Revision != Snapshot.Revision + 1)) return EEAnimDelivery::NeedBaseline;
	if (bSamePlay && (Update.Giver != Snapshot.Giver || Update.Recipient != Snapshot.Recipient ||
		Update.Beat != Snapshot.Beat || Update.AcknowledgedInput < Snapshot.AcknowledgedInput ||
		!Update.Members.OrderIndependentCompareEqual(Snapshot.Members) ||
		(Snapshot.bCommitted && !Update.bCommitted))) return EEAnimDelivery::Invalid;
	Snapshot = Update;
	bAuthority = false;
	return EEAnimDelivery::Accepted;
}

bool FEAnimScene::ResolveActor(const FEAnimSceneRole& Role, FName Variant, const UEAnimRigBinding& Rig,
	TConstArrayView<FTransform> Components, const FTransform& SceneWorld, FTransform& Out) const
{
	if (!SceneWorld.IsValid() || (!Role.Variant.IsNone() && Variant != Role.Variant)) return false;
	const FTransform* Override = Snapshot.Targets.Find(Role.Id);
	FTransform Socket = FTransform::Identity;
	if (Role.bAlignSocket && !Role.Socket.IsNone() && !Rig.SocketTransform(Role.Socket,Components,Socket)) return false;
	Out = Socket.Inverse() * (Override ? *Override : Role.Anchor) * SceneWorld;
	return Out.IsValid();
}

FEFResult FEAnimStage::Admit(const UEAnimMotionProgram& Program, const TMap<FName,FGuid>& Members,
	const TMap<FName,FName>& Variants, FGuid Entity, int64 Life, int64 Serial, FName From, FName To, double Beat)
{
	FEAnimScene Candidate;
	const auto Result = Candidate.Begin(Program,Members,Entity,Life,Serial,From,To,Beat);
	if (!Result.bSuccess) return Result;
	if (Playing.Contains(Entity)) return FEFResult::InvalidArgument(TEXT("Animation"),TEXT("Scene is already active"));
	for (const auto& Role : Program.Roles)
		if (const FGuid* Actor = Members.Find(Role.Id))
			if (Occupants.Contains(*Actor) || Claims.Contains(Role.Claim) ||
				(!Role.Variant.IsNone() && Role.Variant != Variants.FindRef(Role.Id)))
				return FEFResult::InvalidArgument(TEXT("Animation"), TEXT("Unavailable role or incompatible variant ") + Role.Id.ToString());
	for (const auto& Role : Program.Roles)
		if (const FGuid* Actor = Members.Find(Role.Id))
		{
			Occupants.Add(*Actor,Entity);
			if (!Role.Claim.IsNone()) Claims.Add(Role.Claim,Entity);
		}
	Playing.Add(Entity,MoveTemp(Candidate));
	return Result;
}

bool FEAnimStage::AdvanceTo(FGuid Entity, double Time, bool bTerminate, FEAnimSnapshot& Out)
{
	FEAnimScene* Scene = Playing.Find(Entity);
	if (!Scene || !FMath::IsFinite(Time) || Time < Scene->Snapshot.Time) return false;
	Scene->AdvanceTo(Time,bTerminate);
	Out = Scene->Snapshot;
	if (bTerminate)
	{
		for (const auto& Pair : Out.Members) Occupants.Remove(Pair.Value);
		for (auto It = Claims.CreateIterator(); It; ++It) if (It.Value() == Entity) It.RemoveCurrent();
		Playing.Remove(Entity);
	}
	return true;
}

bool FEAnimStage::RemoveMember(FGuid Member, FEAnimSnapshot& Out, double Time)
{
	const FGuid Entity = Occupants.FindRef(Member);
	const FEAnimScene* Scene = Playing.Find(Entity);
	return Scene && AdvanceTo(Entity,FMath::Max(Time,Scene->Snapshot.Time),true,Out);
}

bool FEAnimReplica::Predict(int64 Input, const FTransform& AlreadyAccepted)
{
	const auto& S = Get();
	if (!S.Entity.IsValid() || S.bTerminal || !S.Travel || !AlreadyAccepted.IsValid() ||
		Input <= FMath::Max(S.AcknowledgedInput,PredictedInput)) return false;
	PredictedInput = Input;
	Predicted = AlreadyAccepted;
	return true;
}

EEAnimDelivery FEAnimReplica::Receive(const FEAnimSnapshot& Update, bool bBaseline, const FTransform& Current,
	TFunctionRef<void(const FTransform&)> Correct)
{
	const bool bNew = Update.Life != Get().Life || Update.Serial != Get().Serial;
	const auto Result = !bNew && PredictedInput && !Update.Travel ? EEAnimDelivery::Invalid : Scene.Apply(Update,bBaseline);
#if WITH_EDITOR
	if (IsInGameThread()) FEAnimScene::OnObserved().Broadcast(Update, this, bBaseline, Result);
#endif
	if (Result != EEAnimDelivery::Accepted) return Result;
	if (!bNew && !Update.bTerminal && PredictedInput > Update.AcknowledgedInput) return Result;

	const bool bConfirmed = !bNew && PredictedInput && PredictedInput == Update.AcknowledgedInput &&
		Update.Travel && Predicted.Equals(*Update.Travel);
	PredictedInput = 0;
	if (Update.Travel && !bConfirmed && !Current.Equals(*Update.Travel)) Correct(*Update.Travel);
	return Result;
}
