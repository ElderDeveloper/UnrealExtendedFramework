// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPlayback.h"

bool FEAnimPoseCache::Resolve(const UEAnimRigBinding& Rig,TConstArrayView<FTransform> Local,TArray<FTransform>& Out)
{
	if (Local.Num() != Rig.Joints.Num() || Local.IsEmpty()) return false;
	auto* Seed = Seeds.Find(&Rig);
	if (!Seed)
	{
		if (!FEAnimMotion::BuildComponentPose(Rig,Local,Out)) return false;
		FSeed& New = Seeds.Add(&Rig);
		New.Local.Append(Local.GetData(),Local.Num());
		New.Component = Out;
		Rebuilt += Out.Num();
		return true;
	}
	if (Seed->Local.Num() != Local.Num()) return false;
	Out = Seed->Component;
	TBitArray<> Dirty(false,Local.Num());
	for (int32 J = 0; J < Local.Num(); ++J)
	{
		const auto& Joint = Rig.Joints[J];
		if (J && (Joint.Parent < 0 || Joint.Parent >= J)) return false;
		const bool Changed = Joint.bPrivate || (J && Dirty[Joint.Parent]) || !Seed->Local[J].Equals(Local[J],0.);
		if (!Changed) { ++Reused; continue; }
		Dirty[J] = true;
		++Rebuilt;
		if (!Local[J].IsValid() || Local[J].GetScale3D().GetMin() <= 0) return false;
		Out[J] = J ? Local[J]*Out[Joint.Parent] : Local[J];
		if (!Out[J].IsValid() || Out[J].GetScale3D().GetMin() <= 0) return false;
	}
	return true;
}

void FEAnimPlayback::CompileDependencies()
{
	const UEAnimRigBinding& Rig = *Program->Bank->Rig;
	const int32 N = Rig.Joints.Num();
	auto Add = [&](EEAnimOperator Op, FName Id, EEAnimSpace Space, bool Pure, bool History, EEAnimDeadline Deadline) -> FEAnimDependency&
	{
		FEAnimDependency& D = Operators.AddDefaulted_GetRef();
		D.Op = Op; D.Id = Id; D.Space = Space; D.bPure = Pure; D.bHistory = History; D.Deadline = Deadline;
		D.ToleranceCm = Deadline == EEAnimDeadline::SameStep ? 0. : (Program->Quality ? Program->Quality->ContactCm : 0.);
		D.Reads.Init(false,N);
		D.Writes.Init(false,N);
		return D;
	};
	using O = EEAnimOperator;
	using S = EEAnimSpace;
	constexpr auto Visual = EEAnimDeadline::Visual;
	constexpr auto NowStep = EEAnimDeadline::SameStep;
	for (const auto& StateData : Program->States)
	{
		const auto& Take = *Program->Bank->FindTake(StateData.Clip);
		auto& D = Add(O::Sample,StateData.Id,S::Local,true,false,Take.RootPolicy == EEAnimRootPolicy::Extract ? NowStep : Visual);
		for (int32 J = 0; J < N; ++J) D.Writes[J] = Take.Presence[J] != 0;
	}
	for (const auto& L : Program->Layers)
	{
		auto& D = Add(O::Layer,L.Id,S::Local,true,false,Visual);
		const auto* Mask = Masks.Find(L.Mask);
		for (int32 J = 0; J < N; ++J)
			if (!Mask || (*Mask)[J] > 0) { D.Reads[J] = true; D.Writes[J] = true; }
	}
	auto Full = [&](O Op,FName Id,S Space,bool Pure,bool History,EEAnimDeadline Deadline)
	{
		auto& D = Add(Op,Id,Space,Pure,History,Deadline);
		D.Reads.Init(true,N);
		D.Writes.Init(true,N);
	};
	if (bKeepHistory) Full(O::Residual,NAME_None,S::Local,false,true,NowStep);
	for (const auto& C : Program->Channels)
	{
		auto& D = Add(O::Face,C.Id,S::Local,false,true,Visual);
		const int32 J = Rig.FindJoint(C.Joint);
		if (J >= 0) { D.Reads[J] = true; D.Writes[J] = true; }
	}
	Full(O::Hierarchy,NAME_None,S::Component,true,false,NowStep);
	// A coupled solve or a body override may affect every descendant.
	for (const auto& C : Program->Constraints) Full(O::Contact,C.Id,S::Component,false,C.bPlant,C.Deadline);
	for (const auto& B : Program->Bodies) Full(O::Body,B.Id,S::World,false,true,NowStep);
	for (const auto& Socket : Rig.Sockets)
	{
		auto& D = Add(O::Socket,Socket.Id,S::Component,true,false,NowStep);
		for (int32 J = Rig.FindJoint(Socket.Joint); J >= 0; J = Rig.Joints[J].Parent) D.Reads[J] = true;
	}
	for (const auto& G : Program->Garments)
	{
		auto& D = Add(O::Cloth,G.Id,S::Component,false,true,Visual);
		D.Reads.Init(true,N);
	}
}
