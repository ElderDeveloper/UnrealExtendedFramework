// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/EAnimStudioEdit.h"

#include "Studio/EAnimStudioContext.h"
#include "Studio/EAnimStudioPhysics.h"
#include "ScopedTransaction.h"

namespace EAnimStudio
{
	template<class T>
	static T* RowById(TArray<T>& Rows, FName Id)
	{
		return Rows.FindByPredicate([Id](const T& Row){ return Row.Id == Id; });
	}

	// The mirrored side first, then the inspected joint, the named roles and the rest.
	static TArray<int32> JointChoices(const FStudioContext& C, FName Near)
	{
		TArray<int32> Out;
		const auto Offer = [&](int32 Joint){ if (C.Rig->Joints.IsValidIndex(Joint)) Out.AddUnique(Joint); };
		if (const int32 Source = C.Rig->FindJoint(Near); Source != INDEX_NONE) Offer(C.Rig->Joints[Source].Mirror);
		Offer(C.Joint);
		for (const auto& Role : C.Rig->Roles) Offer(C.Rig->FindJoint(Role.Joint));
		for (int32 Joint = 0; Joint < C.Rig->Joints.Num(); ++Joint) Offer(Joint);
		return Out;
	}

	static void SeedCue(const FStudioContext& C, FEAnimCue& Cue)
	{
		const auto& P = *C.Preview;
		const FName Current = P.Player.CurrentState();
		const auto* State = RowById(C.Program->States,Current);
		if (!State) State = RowById(C.Program->States,C.Program->Entry);
		if (!State) return;
		Cue.State = State->Id;
		const auto* Take = C.Bank ? C.Bank->FindTake(State->Clip) : nullptr;
		if (!Take) return;
		double At = 0.;
		if (const auto* Track = P.Player.GetTracks().FindByPredicate([State](const auto& Row){ return Row.State == State->Id; }))
			At = State->bLoop && Take->Duration > 0. ? FMath::Fmod(Track->Seconds,Take->Duration) : Track->Seconds;
		Cue.Time = FMath::Clamp(At,0.,Take->Duration);
		Cue.End = FMath::Min(Take->Duration,Cue.Time+.1);
	}

	static void SeedConstraint(const FStudioContext& C, FEAnimConstraint& Row, bool bCopy)
	{
		if (!C.Rig) return;
		const FName Near = Row.Joint;
		if (!bCopy) Row.WarpEnd = FMath::Max(.1,C.Preview->Span);
		for (const int32 Joint : JointChoices(C,Near))
		{
			Row.Joint = C.Rig->Joints[Joint].Id;
			if (Row.Driver == Row.Joint) Row.Driver = NAME_None;
			if (!FEAnimContacts::Validate(*C.Rig,C.Program->Constraints).bSuccess) continue;
			// Start at the sampled joint, so the new target moves nothing until it is dragged.
			const auto& Pose = C.Preview->Pose;
			const int32 Driver = C.Rig->FindJoint(Row.Driver);
			if (Pose.IsValidIndex(Joint))
				Row.Target = Pose.IsValidIndex(Driver) ? Pose[Driver].InverseTransformPosition(Pose[Joint].GetLocation()) : Pose[Joint].GetLocation();
			return;
		}
		Row.Joint = Near;
	}

	static bool SeedBody(const FStudioContext& C, FEAnimBody& Row, bool bCopy)
	{
		if (!C.Rig) return false;
		auto& Bodies = C.Program->Bodies;
		const auto Bound = [&](FName Joint) -> const FEAnimBody*
		{
			return Bodies.FindByPredicate([&](const auto& B){ return &B != &Row && B.Joint == Joint; });
		};
		const auto Fit = FitBodies(*C.Rig);
		auto Choices = JointChoices(C,Row.Joint);
		// Joints with a fitted segment make better bodies than short helpers.
		Choices.StableSort([&](int32 A, int32 B)
		{
			const auto Fits = [&](int32 J){ return Fit.ContainsByPredicate([&](const auto& F){ return F.Joint == C.Rig->Joints[J].Id; }); };
			return Fits(A) && !Fits(B);
		});
		const int32* Free = Choices.FindByPredicate([&](int32 J){ return !Bound(C.Rig->Joints[J].Id); });
		if (!Free) return false;
		Row.Joint = C.Rig->Joints[*Free].Id;
		Row.bRoot = Bodies.Num() == 1;
		Row.Parent = NAME_None;
		for (int32 J = C.Rig->Joints[*Free].Parent; !Row.bRoot && Row.Parent.IsNone() && C.Rig->Joints.IsValidIndex(J); J = C.Rig->Joints[J].Parent)
			if (const auto* Parent = Bound(C.Rig->Joints[J].Id)) Row.Parent = Parent->Id;
		if (!Row.bRoot && Row.Parent.IsNone())
			if (const auto* Root = Bodies.FindByPredicate([&](const auto& B){ return &B != &Row && B.bRoot; })) Row.Parent = Root->Id;
		if (const auto* Shape = Fit.FindByPredicate([&](const auto& F){ return F.Joint == Row.Joint; }))
		{
			Row.Extent = Shape->Extent;
			SetShape(Row,Row.Shape);
			Row.Offset = Shape->Offset;
			Row.Pivot = Shape->Pivot;
			if (!bCopy) Row.Mass = Shape->Mass;
		}
		return true;
	}

	static void SeedChannel(const FStudioContext& C, FEAnimChannel& Row, FName Selected)
	{
		if (const auto* Peer = RowById(C.Program->Channels,Selected)) Row.Head = Peer->Head;
		if (Row.Head.IsNone()) Row.Head = C.Rig ? FName(*C.Rig->GetName()) : FName("Head");
		// One shape and one writer per parameter are allowed on a head.
		Row.Shape = Row.Parameter = NAME_None;
		if (!Row.Joint.IsNone() || !C.Rig) return;
		FName Joint = C.Rig->ResolveRole("head");
		if (C.Rig->FindJoint(Joint) == INDEX_NONE && C.Rig->Joints.IsValidIndex(C.Joint)) Joint = C.Rig->Joints[C.Joint].Id;
		Row.Joint = Joint;
		Row.Degrees = 0.f;
	}

	bool IsImported(const UObject* Asset, FName List)
	{
		return (List == "Joints" && Asset && Asset->IsA<UEAnimRigBinding>()) || (List == "Sections" && Asset && Asset->IsA<UEAnimPart>());
	}

	bool ShowsRecords(FName Screen)
	{
		static const TSet<FName> Hidden{"net","replay","render","profile","crowd","valid","settings"};
		return !Hidden.Contains(Screen);
	}

	bool CanPlay(FName Screen)
	{
		return Screen != "settings" && Screen != "valid" && Screen != "profile" && Screen != "crowd";
	}

	bool HasPreview(FName Screen)
	{
		return Screen == "net" || (ShowsRecords(Screen) && Screen != "rules");
	}

	FString SeedRecord(FStudioContext& C, FName List, FName Id, FName Copied, FName Selected)
	{
		const bool bCopy = !Copied.IsNone();
		FString Next;
		if (auto* Rig = Cast<UEAnimRigBinding>(C.Asset))
		{
			const FName Joint = Rig->Joints.IsValidIndex(C.Joint) ? Rig->Joints[C.Joint].Id : NAME_None;
			if (auto* Role = List == "Roles" ? RowById(Rig->Roles,Id) : nullptr)
			{
				Role->bRequired = false;
				if (!bCopy) Role->Joint = Joint;
			}
			if (auto* Socket = List == "Sockets" && !bCopy ? RowById(Rig->Sockets,Id) : nullptr) Socket->Joint = Joint;
		}
		else if (auto* Bank = Cast<UEAnimMotionBank>(C.Asset))
		{
			if (List == "Takes" && !bCopy) Next = TEXT("Choose a source sequence for the new take, then Reimport.");
			if (auto* Slot = List == "Parts" && !bCopy ? RowById(Bank->Parts,Id) : nullptr)
			{
				if (const auto* Current = RowById(Bank->Parts,Selected)) Slot->Part = Current->Part;
				if (Slot->Part.IsNull()) Next = TEXT("Assign an animation part to the new slot.");
			}
		}
		else if (auto* Program = Cast<UEAnimMotionProgram>(C.Asset))
		{
			if (auto* Cue = List == "Cues" ? RowById(Program->Cues,Id) : nullptr)
			{
				Cue->bMandatory = false;
				if (!bCopy) SeedCue(C,*Cue);
			}
			if (auto* Layer = List == "Layers" ? RowById(Program->Layers,Id) : nullptr; Layer && !bCopy)
			{
				if (!Program->Masks.IsEmpty()) Layer->Mask = Program->Masks[0].Id;
				for (const auto& Other : Program->Layers)
					if (Other.Id != Id && Other.Mode == Layer->Mode) Layer->Priority = FMath::Max(Layer->Priority,Other.Priority+1);
			}
			if (auto* Layer = List == "Layers" && bCopy ? RowById(Program->Layers,Id) : nullptr; Layer && Layer->Mode == EEAnimLayerMode::Protect && !Layer->bMuted)
			{
				Layer->bMuted = true;
				Next = TEXT("The copy starts muted, because two layers cannot protect one joint. Give it a mask of its own, then enable it.");
			}
			if (auto* Row = List == "Constraints" ? RowById(Program->Constraints,Id) : nullptr) SeedConstraint(C,*Row,bCopy);
			if (auto* Role = List == "Roles" ? RowById(Program->Roles,Id) : nullptr)
			{
				Role->bRequired = false;
				Role->Claim = NAME_None;
				if (!bCopy)
				{
					const auto* Peer = RowById(Program->Roles,Selected);
					Role->State = Peer ? Peer->State : Program->Entry;
					const auto* State = RowById(Program->States,Role->State);
					const auto* Take = State && C.Bank ? C.Bank->FindTake(State->Clip) : nullptr;
					Role->Beat = Take ? FMath::Min(Role->Beat,Take->Duration) : 0.;
				}
			}
			if (auto* Body = List == "Bodies" ? RowById(Program->Bodies,Id) : nullptr; Body && !SeedBody(C,*Body,bCopy))
				Next = TEXT("Every joint already has a body. Remove this one or change its joint.");
			if (auto* Channel = List == "Channels" ? RowById(Program->Channels,Id) : nullptr) SeedChannel(C,*Channel,Selected);
			if (List == "Garments" && !bCopy) Next = TEXT("Set the grid size, then choose Create grid to finish the new binding.");
		}
		C.Asset->PostEditChange();
		return Next;
	}

	TArray<FName> LayerOrder(const UEAnimMotionProgram& Program)
	{
		TArray<const FEAnimLayer*> Rows;
		for (const auto& Layer : Program.Layers) Rows.Add(&Layer);
		Rows.StableSort([](const FEAnimLayer& A, const FEAnimLayer& B)
		{
			return A.Rank() < B.Rank();
		});
		TArray<FName> Out;
		for (const auto* Layer : Rows) Out.Add(Layer->Id);
		return Out;
	}

	TArray<FName> RowOrder(UObject* Asset, FName List)
	{
		const auto* Program = Cast<UEAnimMotionProgram>(Asset);
		return Program && List == "Layers" ? LayerOrder(*Program) : EAnimEditor::Ids(Asset,List);
	}

	bool MoveLayer(UEAnimMotionProgram& Program, FName Id, int32 Direction, FString& Reason)
	{
		auto Order = LayerOrder(Program);
		const int32 From = Order.IndexOfByKey(Id), To = From+Direction;
		if (!Order.IsValidIndex(From) || !Order.IsValidIndex(To)) return false;
		const auto* A = RowById(Program.Layers,Id);
		const auto* B = RowById(Program.Layers,Order[To]);
		if (A->Mode != B->Mode)
		{
			Reason = FString::Printf(TEXT("%s layers always run %s %s layers. Change the composition to move this one further."),
				*ModeName(A->Mode),A->Mode < B->Mode ? TEXT("before") : TEXT("after"),*ModeName(B->Mode).ToLower());
			return false;
		}
		Order.Swap(From,To);
		TMap<FName,int32> Priorities;
		if (A->Priority != B->Priority)
		{
			Priorities.Add(A->Id,B->Priority);
			Priorities.Add(B->Id,A->Priority);
		}
		else
		{
			// Tied layers follow playback order. Separate them, then keep the rest above.
			int32 Previous = A->Priority;
			for (int32 I = FMath::Max(From,To); Order.IsValidIndex(I); ++I)
			{
				const auto* Layer = RowById(Program.Layers,Order[I]);
				if (Layer->Mode != A->Mode || Layer->Priority > Previous) break;
				Priorities.Add(Layer->Id,++Previous);
			}
		}
		for (const auto& Pair : Priorities)
			if (!RowById(Program.Layers,Pair.Key)->PeerSet.IsNone())
			{
				Reason = TEXT("Peer layers share one priority. Change Priority on the whole set instead.");
				return false;
			}
		const FScopedTransaction Tx(NSLOCTEXT("EAnimStudio","LayerOrder","Reorder animation layers"));
		Program.Modify();
		for (const auto& Pair : Priorities) RowById(Program.Layers,Pair.Key)->Priority = Pair.Value;
		Program.PostEditChange();
		return true;
	}

	FString ModeName(EEAnimLayerMode Mode) { return StaticEnum<EEAnimLayerMode>()->GetNameStringByValue(int64(Mode)); }

	bool CanCompose(const UEAnimMotionProgram& Program, const FEAnimLayer& Layer, EEAnimLayerMode Mode, FString& Reason)
	{
		if (Mode != Layer.Mode && !Layer.PeerSet.IsNone())
		{
			Reason = TEXT("Peer layers share one composition. Clear the peer set before changing this layer.");
			return false;
		}
		if (Mode != EEAnimLayerMode::Protect || Layer.bMuted || !Program.Bank || !Program.Bank->Rig) return true;
		const auto MaskOf = [&Program](const FEAnimLayer& Row)
			{ return Program.Masks.FindByPredicate([&Row](const auto& M){ return M.Id == Row.Mask; }); };
		const auto* Mask = MaskOf(Layer);
		for (const auto& Other : Program.Layers)
		{
			if (Other.Id == Layer.Id || Other.Mode != Mode || Other.bMuted) continue;
			const auto* Peer = MaskOf(Other);
			for (const auto& Joint : Program.Bank->Rig->Joints)
			{
				if ((Mask && Mask->Weights.FindRef(Joint.Id) <= 0) || (Peer && Peer->Weights.FindRef(Joint.Id) <= 0)) continue;
				Reason = FString::Printf(TEXT("%s already protects %s. Give each protect layer its own joints."),
					*Other.Id.ToString(),*Joint.Id.ToString());
				return false;
			}
		}
		return true;
	}

	FString ShapeName(EEAnimShape Shape) { return StaticEnum<EEAnimShape>()->GetNameStringByValue(int64(Shape)); }

	FString ShapeSize(const FEAnimBody& Body)
	{
		if (Body.Shape == EEAnimShape::Sphere) return FString::Printf(TEXT("Radius %.1f cm"),Body.Radius());
		if (Body.Shape == EEAnimShape::Capsule) return FString::Printf(TEXT("Radius %.1f · half length %.1f cm"),Body.Radius(),Body.Extent[Body.LongAxis()]);
		return FString::Printf(TEXT("%.1f × %.1f × %.1f cm"),Body.Extent.X,Body.Extent.Y,Body.Extent.Z);
	}

	void SetShape(FEAnimBody& Body, EEAnimShape Shape)
	{
		const int32 Axis = Body.LongAxis();
		const double Long = Body.Extent[Axis];
		const double Round = FMath::Sqrt(Body.Extent[(Axis+1)%3] * Body.Extent[(Axis+2)%3]);
		if (Shape == EEAnimShape::Sphere) Body.Extent = FVector(FMath::Pow(Long*Round*Round,1./3.));
		else if (Shape == EEAnimShape::Capsule)
		{
			Body.Extent = FVector(FMath::Min(Round,Long));
			Body.Extent[Axis] = Long;
		}
		Body.Shape = Shape;
	}

	void CancelScene(FStudioContext& C, TOptional<double> At, bool bSeek)
	{
		auto& P = *C.Preview;
		if (P.Pinned.IsSet()) return;
		P.bCancelScene = At.IsSet();
		if (At) P.CancelAt = FMath::Clamp(*At,0.,P.Span);
		P.Scrub(bSeek && At ? *P.CancelAt : P.Seconds);
		if (C.Rebuild) C.Rebuild();
	}

	int32 ExpectedTransfers(const FStudioContext& C, double Beat)
	{
		const auto End = C.Preview->SceneEnd(Beat);
		return !End || *End > Beat ? 1 : 0;
	}

	FString WindowText(const FEAnimRule& Rule)
	{
		if (Rule.Open <= 0 && Rule.Close <= 0) return TEXT("Always");
		const auto Ms = [](double Seconds){ return FString::SanitizeFloat(FMath::RoundToDouble(Seconds*10000.)/10.,0); };
		return Ms(Rule.Open) + TEXT(" – ") + (Rule.Close > 0 ? Ms(Rule.Close) : FString(TEXT("end")));
	}
}
