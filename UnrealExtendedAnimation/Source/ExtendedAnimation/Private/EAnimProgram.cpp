// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimProgram.h"
#include "EAnimProviders.h"

namespace
{
FEFResult Invalid(FName Id, const FString& Reason)
{
	return FEFResult::InvalidArgument(TEXT("Animation"), Id.ToString() + TEXT(": ") + Reason);
}

template<typename T>
const T* ById(const TArray<T>& All, FName Id)
{
	return All.FindByPredicate([Id](const T& Item){ return Item.Id == Id; });
}

template<typename T>
bool Unique(const TArray<T>& All, FString& Error)
{
	TSet<FName> Seen;
	for (const auto& Item : All)
	{
		if (Item.Id.IsNone() || Seen.Contains(Item.Id))
		{
			Error = FString::Printf(TEXT("%s missing or duplicate ID %s"), *T::StaticStruct()->GetName(), *Item.Id.ToString());
			return false;
		}
		Seen.Add(Item.Id);
	}
	return true;
}

bool Unit(double X) { return X >= 0 && X <= 1; }
}

FEFResult UEAnimQualityProfile::Validate() const
{
	for (double Value : {GameThreadMs, RenderThreadMs, GpuMs, MaxAgeMs, ContactCm, ContactDegrees, SilhouettePx, VelocityPx})
		if (!FMath::IsFinite(Value) || Value < 0) return Invalid(GetFName(), TEXT("Negative or nonfinite tolerance or budget"));
	if (!GameThreadMs || !RenderThreadMs || !GpuMs || ResidentMiB <= 0 || UploadMiB <= 0 || UploadMiB > ResidentMiB)
		return Invalid(GetFName(), TEXT("Invalid execution or resident budget"));
	return FEFResult::Success(TEXT("Animation"));
}

bool UEAnimMotionProgram::PopulateFromBank()
{
	if (!Bank || Bank->Takes.IsEmpty() || !States.IsEmpty()) return false;
	for (const auto& Take : Bank->Takes)
	{
		auto& S = States.AddDefaulted_GetRef();
		S.Id = S.Clip = Take.Id;
		S.bLoop = Take.bLoop;
	}
	Entry = States[0].Id;
	return true;
}

FEFResult UEAnimMotionProgram::Validate() const
{
	if (Version != CurrentVersion) return Invalid(GetFName(), TEXT("Unsupported program version. Recompile the source."));
	if (Capabilities != CapabilityVersion) return Invalid(GetFName(), TEXT("Unsupported capability schema"));
	if (Deadlines != DeadlineVersion) return Invalid(GetFName(), TEXT("Unsupported query deadline schema"));
	if (LocalDelta != DeltaVersion) return Invalid(GetFName(), TEXT("Unsupported additive delta convention"));
	if (!Bank || !Bank->Rig) return Invalid(GetFName(), TEXT("Assign a motion bank and its rig"));
	if (Quality)
	{
		const FEFResult Result = Quality->Validate();
		if (!Result.IsSuccess()) return Result;
	}
	const UEAnimRigBinding& Rig = *Bank->Rig;
	FString Error;
	if (!Rig.Validate(Error) || !Bank->Validate(Rig, Error)) return Invalid(Bank->GetFName(), Error);
	if (!Unique(Inputs, Error) || !Unique(Groups, Error) || !Unique(States, Error) || !Unique(Rules, Error) ||
		!Unique(Layers, Error) || !Unique(Masks, Error) || !Unique(Cues, Error) || !Unique(Constraints, Error) ||
		!Unique(Roles, Error) || !Unique(Bodies, Error) || !Unique(Channels, Error) || !Unique(Garments, Error))
		return Invalid(GetFName(), Error);
	const FEAnimState* Initial = ById(States, Entry);
	if (!Initial) return Invalid(Entry, TEXT("Entry must name a state"));
	for (const auto& Input : Inputs)
		if (!FMath::IsFinite(Input.DefaultValue) ||
			(Input.Type == EEAnimInputType::Boolean && Input.DefaultValue != 0 && Input.DefaultValue != 1) ||
			(Input.Type == EEAnimInputType::Integer && FMath::TruncToFloat(Input.DefaultValue) != Input.DefaultValue))
			return Invalid(Input.Id, TEXT("Invalid default value for input type"));
	for (const auto& Group : Groups)
	{
		const FEAnimState* Start = ById(States, Group.Entry);
		if (!Group.Entry.IsNone() && (!Start || Start->Group != Group.Id)) return Invalid(Group.Id, TEXT("Invalid group entry"));
	}
	for (const auto& S : States)
	{
		if (!Bank->FindTake(S.Clip)) return Invalid(S.Id, TEXT("Missing take ") + S.Clip.ToString());
		if (!S.Group.IsNone() && !ById(Groups, S.Group)) return Invalid(S.Id, TEXT("Missing group ") + S.Group.ToString());
		if (!S.Layer.IsNone() && !ById(Layers, S.Layer)) return Invalid(S.Id, TEXT("Missing layer ") + S.Layer.ToString());
		if (!(S.Rate >= 0 && S.Rate <= 1000) || !(S.DistancePerCycle > 0) || !(S.HoldSeconds >= 0) ||
			!FMath::IsFinite(S.DistancePerCycle) || !FMath::IsFinite(S.HoldSeconds))
			return Invalid(S.Id, TEXT("Invalid rate, distance or hold"));
		if (S.bLoop && Bank->FindTake(S.Clip)->Duration <= 0) return Invalid(S.Id, TEXT("Cannot loop a zero-length take"));
	}
	for (const auto& L : Layers)
	{
		if (!L.Mask.IsNone() && !ById(Masks, L.Mask)) return Invalid(L.Id, TEXT("Missing mask ") + L.Mask.ToString());
		if (!Unit(L.Weight)) return Invalid(L.Id, TEXT("Layer weight outside [0,1]"));
		if (!L.ConfidenceInput.IsNone() && !ById(Inputs,L.ConfidenceInput))
			return Invalid(L.Id,TEXT("Unknown confidence input"));
		if (!L.PeerSet.IsNone())
		{
			if (L.Mode != EEAnimLayerMode::Base && L.Mode != EEAnimLayerMode::Override)
				return Invalid(L.Id,TEXT("Only base and override layers can be normalized as peers"));
			for (const auto& Peer : Layers)
				if (Peer.PeerSet == L.PeerSet && (Peer.Priority != L.Priority || Peer.Mode != L.Mode))
					return Invalid(L.Id,TEXT("Peer layers must have one mode and one priority"));
		}
	}
	TMap<FName,FName> Fences;
	for (const auto& L : Layers)
	{
		if (L.Mode != EEAnimLayerMode::Protect || L.bMuted) continue;
		const auto* Mask = ById(Masks, L.Mask);
		for (const auto& Joint : Rig.Joints)
		{
			if (Mask && Mask->Weights.FindRef(Joint.Id) <= 0) continue;
			if (const FName* Owner = Fences.Find(Joint.Id))
				return Invalid(L.Id, FString::Printf(TEXT("Protect layer %s already owns joint %s"), *Owner->ToString(), *Joint.Id.ToString()));
			Fences.Add(Joint.Id, L.Id);
		}
	}
	for (const auto& Mask : Masks)
		for (const auto& Pair : Mask.Weights)
			if (!Unit(Pair.Value) || Rig.FindJoint(Pair.Key) < 0)
				return Invalid(Mask.Id, TEXT("Unknown joint or invalid weight ") + Pair.Key.ToString());
	for (const auto& Cue : Cues)
	{
		const FEAnimState* S = ById(States, Cue.State);
		if (!S) return Invalid(Cue.Id, TEXT("Unknown cue state"));
		const double Duration = Bank->FindTake(S->Clip)->Duration;
		if (!(Cue.Time >= 0 && Cue.Time <= Duration) || (Cue.bWindow && !(Cue.End > Cue.Time && Cue.End <= Duration)))
			return Invalid(Cue.Id, TEXT("Cue outside take or empty window"));
		if (!Cue.Claim.IsNone() && !Cue.bWindow) return Invalid(Cue.Id, TEXT("Claim requires a window"));
		for (const auto& Other : Cues)
		{
			if (&Cue == &Other || !Cue.bEnabled || !Other.bEnabled || !Cue.bMandatory || !Other.bMandatory || Cue.Claim.IsNone() || Cue.Claim != Other.Claim) continue;
			const FEAnimState* Peer = ById(States, Other.State);
			if (Peer && (Peer == S || Peer->Group != S->Group) && Cue.Time < Other.End && Other.Time < Cue.End)
				return Invalid(Cue.Id, TEXT("Conflicting mandatory writer ") + Other.Id.ToString());
		}
	}
	auto Writes = [&](const FEAnimState& S, int32 Joint)
	{
		const auto* L = ById(Layers, S.Layer);
		const auto* Mask = L ? ById(Masks, L->Mask) : nullptr;
		return Bank->FindTake(S.Clip)->Presence[Joint] && (!Mask || Mask->Weights.FindRef(Rig.Joints[Joint].Id) > 0);
	};
	TSet<FName> Overlays;
	for (const auto& Rule : Rules)
		if (Rule.Policy == EEAnimInterrupt::Overlay) Overlays.Add(Rule.To);
	TMultiMap<FName, FName> Immediate;
	for (const auto& Rule : Rules)
	{
		const auto* From = ById(States, Rule.From);
		const auto* To = ById(States, Rule.To);
		if (!From || !To || From->Group != To->Group) return Invalid(Rule.Id, TEXT("Invalid state endpoint or cross-group edge"));
		if (Rule.Trigger.IsNone() || !FMath::IsFinite(Rule.Threshold) || !FMath::IsFinite(Rule.QueueSeconds) || Rule.QueueSeconds < 0)
			return Invalid(Rule.Id, TEXT("Missing trigger or invalid threshold or deadline"));
		if (!Rule.Guard.IsNone() && !ById(Inputs, Rule.Guard)) return Invalid(Rule.Id, TEXT("Missing guard input ") + Rule.Guard.ToString());
		const auto* Source = Bank->FindTake(From->Clip);
		if (!FMath::IsFinite(Rule.Open) || !FMath::IsFinite(Rule.Close) || Rule.Open < 0 || Rule.Close < 0 ||
			Rule.Open > Source->Duration || Rule.Close > Source->Duration || (From->bLoop && Rule.Open >= Source->Duration) ||
			(Rule.Close > 0 && Rule.Close <= Rule.Open))
			return Invalid(Rule.Id, TEXT("The transition window must open before it closes, inside the source take"));
		if (!FMath::IsFinite(Rule.BlendSeconds) || Rule.BlendSeconds < 0) return Invalid(Rule.Id, TEXT("Invalid blend time"));
		if (Rule.Policy == EEAnimInterrupt::Overlay)
		{
			if (To == From || To->bLoop || To->Rate <= 0) return Invalid(Rule.Id, TEXT("An overlay needs another state that plays once"));
			const auto* L = ById(Layers, To->Layer);
			for (int32 J = 0; (!L || L->Mode != EEAnimLayerMode::Additive) && J < Rig.Joints.Num(); ++J)
				if (Writes(*From,J) && Writes(*To,J))
					return Invalid(Rule.Id, FString::Printf(TEXT("Overlay and source both write %s. Use an additive layer or separate masks."),
						*Rig.Joints[J].Id.ToString()));
		}
		if (Rule.Policy == EEAnimInterrupt::Reject) continue;
		// Entry triggers are broadcast to all active groups, even on a self transition.
		// An overlay runs beside its group's own track, so its entry reaches that track too.
		for (const auto& Cue : Cues)
		{
			if (!Cue.bEnabled || Cue.Time != 0 || Cue.Trigger != Rule.Trigger) continue;
			const auto* Sender = ById(States, Cue.State);
			if (Sender == From && (Rule.Open > 0 || (Rule.WaitsForHold() && From->HoldSeconds > 0))) continue;
			if (Sender == From || Sender->Group != From->Group || Overlays.Contains(Sender->Id)) Immediate.Add(Sender->Id, To->Id);
		}
	}
	for (const auto& S : States)
	{
		TSet<FName> Visited;
		TArray<FName> Stack;
		Immediate.MultiFind(S.Id, Stack);
		while (Stack.Num())
		{
			const FName Next = Stack.Pop();
			if (Next == S.Id) return Invalid(S.Id, TEXT("Zero-time trigger cycle"));
			if (!Visited.Contains(Next)) { Visited.Add(Next); Immediate.MultiFind(Next, Stack); }
		}
	}
	if (const FEFResult Checked = FEAnimContacts::Validate(Rig, Constraints); !Checked.bSuccess) return Checked;
	TSet<FName> Protected;
	for (const auto& C : Constraints)
	{
		if (Rig.FindJoint(C.Joint) < 0 || (!C.Driver.IsNone() && Rig.FindJoint(C.Driver) < 0) ||
			!Unit(C.Weight) || C.Target.ContainsNaN() || C.Pole.ContainsNaN() || !(C.LimitDegrees >= 0 && C.LimitDegrees <= 180)
			|| !(C.WarpEnd > C.WarpStart) || Protected.Contains(C.Joint))
			return Invalid(C.Id, TEXT("Invalid contact, joint or repeated writer"));
		Protected.Add(C.Joint);
		FName Driver = C.Driver;
		while (!Driver.IsNone())
		{
			if (Driver == C.Joint) return Invalid(C.Id, TEXT("Cyclic constraint dependency"));
			const auto* Next = Constraints.FindByPredicate([Driver](const FEAnimConstraint& Item){return Item.Joint == Driver;});
			if (!Next || !Protected.Contains(Driver)) break;
			Driver = Next->Driver;
		}
	}
	TSet<FName> Reserved;
	for (const auto& R : Roles)
	{
		if (!ById(States, R.State) || (!R.Socket.IsNone() && !ById(Rig.Sockets, R.Socket)) || R.Anchor.ContainsNaN() ||
			!(R.Beat >= 0 && R.Beat <= Bank->FindTake(ById(States, R.State)->Clip)->Duration))
			return Invalid(R.Id, TEXT("Invalid scene state, socket, beat or anchor"));
		if (R.bRequired && !R.Claim.IsNone())
		{
			if (Reserved.Contains(R.Claim)) return Invalid(R.Id, TEXT("Conflicting required role claim"));
			Reserved.Add(R.Claim);
		}
	}
	int32 RootCount = 0;
	TSet<FName> Parents, DrivenJoints;
	for (const auto& B : Bodies)
	{
		if (Rig.FindJoint(B.Joint) < 0 || !(B.Mass > 0) || !FMath::IsFinite(B.Mass) ||
			B.Extent.ContainsNaN() || B.Extent.GetMin() <= 0 || B.Offset.ContainsNaN() ||
			!(B.LimitDegrees >= 0 && B.LimitDegrees <= 180) || (B.bRoot ? !B.Parent.IsNone() : !Parents.Contains(B.Parent)))
			return Invalid(B.Id, TEXT("Invalid body. Bind root first and order parents before children."));
		if (DrivenJoints.Contains(B.Joint) || B.Pivot.ContainsNaN()) return Invalid(B.Id,TEXT("Duplicate physical joint or invalid pivot"));
		DrivenJoints.Add(B.Joint);
		Parents.Add(B.Id);
		RootCount += B.bRoot;
	}
	if (Bodies.Num() && RootCount != 1) return Invalid(GetFName(), TEXT("Expected one physical root owner"));
	TMap<FName, FName> HeadShapes;
	TMap<FName, TSet<FName>> HeadParameters;
	for (const auto& C : Channels)
	{
		if (C.Head.IsNone() || !FMath::IsFinite(C.MaxAge) || C.MaxAge < 0 || !Unit(C.Fallback) ||
			!FMath::IsFinite(C.FadeSeconds) || C.FadeSeconds < 0 || !FMath::IsFinite(C.Degrees) ||
			(!C.Joint.IsNone() && (Rig.FindJoint(C.Joint) < 0 || C.Axis.ContainsNaN() || C.Axis.IsNearlyZero())) ||
			(C.Joint.IsNone() && C.Shape.IsNone() && C.Parameter.IsNone())) return Invalid(C.Id, TEXT("Invalid facial mapping"));
		if (!C.Shape.IsNone())
		{
			if (HeadShapes.Contains(C.Head)) return Invalid(C.Id, TEXT("The surface supports one shape writer per head"));
			HeadShapes.Add(C.Head, C.Shape);
		}
		if (!C.Parameter.IsNone())
		{
			auto& Writers = HeadParameters.FindOrAdd(C.Head);
			if (Writers.Contains(C.Parameter)) return Invalid(C.Id, TEXT("Parameter already has a writer on this head"));
			Writers.Add(C.Parameter);
		}
	}
	for (const auto& G : Garments)
	{
		if (!Unit(G.Stiffness) || G.Rest.IsEmpty()) return Invalid(G.Id, TEXT("Missing garment or invalid stiffness"));
		if (!G.Driver.IsNone() && Rig.FindJoint(G.Driver) < 0) return Invalid(G.Id, TEXT("Unknown garment driver"));
		for (const auto& Point : G.Rest)
			if (Point.ContainsNaN()) return Invalid(G.Id, TEXT("Nonfinite garment vertex"));
		for (const auto& Sphere : G.Colliders)
			if (Sphere.ContainsNaN() || !(Sphere.W > 0)) return Invalid(G.Id, TEXT("Invalid garment collider"));
		if (!G.ValidateRenderMap()) return Invalid(G.Id, TEXT("Invalid garment surface mapping"));
		for (const auto& P : G.Pins)
			if (!G.Rest.IsValidIndex(P.Vertex) || Rig.FindJoint(P.Driver) < 0 || !Unit(P.Weight))
				return Invalid(G.Id, TEXT("Invalid garment pin"));
		for (const auto& Edge : G.Seams)
			if (!G.Rest.IsValidIndex(Edge.X) || !G.Rest.IsValidIndex(Edge.Y) || Edge.X == Edge.Y) return Invalid(G.Id, TEXT("Invalid seam"));
		for (const auto& T : G.Triangles)
			if (!G.Rest.IsValidIndex(T.X) || !G.Rest.IsValidIndex(T.Y) || !G.Rest.IsValidIndex(T.Z)) return Invalid(G.Id, TEXT("Invalid triangle"));
	}
	return FEFResult::Success(TEXT("Animation"));
}
