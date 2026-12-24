// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/EAnimStudioRecords.h"
#include "Studio/EAnimStudioEdit.h"

#include "Studio/EAnimStudioContext.h"
#include "Studio/EAnimStudioMotion.h"
#include "EAnimPhysics.h"
#include "Studio/EAnimStudioPhysics.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "Curves/CurveFloat.h"
#include "Motion/EAnimMotion.h"
#include "Motion/EAnimImporter.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Widgets/Layout/SBorder.h"
#include "InputCoreTypes.h"
#include "Rendering/DrawElements.h"
#include "ScopedTransaction.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"

namespace EAnimStudio
{
	int32 SelectedMarkerIndex(const FStudioContext& Context,const FEAnimTake& Take)
	{
		if (Take.Markers.IsEmpty()) return INDEX_NONE;
		const FName Saved = Context.TakeMarkers.FindRef(Take.Id);
		int32 Index = Saved.IsNone() ? INDEX_NONE : Take.Markers.IndexOfByPredicate([Saved](const auto& M){ return M.Id == Saved; });
		if (Index == INDEX_NONE) Index = Take.Markers.IndexOfByPredicate([](const auto& M){ return M.Kind == EEAnimMarkerKind::Sync; });
		if (Index == INDEX_NONE) Index = Take.Markers.IndexOfByPredicate([](const auto& M){ return M.Kind == EEAnimMarkerKind::Event; });
		return Index == INDEX_NONE ? 0 : Index;
	}

	bool EditTakeMarker(FStudioContext& Context,UEAnimMotionBank* Bank,FName TakeId,FEAnimMarker Before,FEAnimMarker After)
	{
		const auto CurrentDocument = [&]
		{
			return IsValid(Bank) && Context.Bank == Bank && Context.Asset == Bank &&
				Context.List == "Takes" && Context.Id == TakeId;
		};
		if (!CurrentDocument()) return false;
		const auto Reject = [&Context](const FString& Message)
		{
			Context.Status = Message;
			if (Context.Rebuild) Context.Rebuild();
			return false;
		};
		if (After.Id.IsNone()) return Reject(TEXT("Enter a nonempty marker name."));
		const bool bRename = Before.Id != After.Id;
		const bool bMove = Before.Time != After.Time;
		if (!bRename && !bMove && Before.End == After.End && Before.Kind == After.Kind) return false;

		// Query referencers before taking any array pointers. Loading another asset can trigger editor callbacks.
		EAnimEditor::FLinks Links;
		if ((bRename || bMove) && Bank->IsAsset())
		{
			Links = EAnimEditor::Links(Bank,"Takes",TakeId);
			if (!CurrentDocument()) return false;
			if (!Links.Blocker.IsEmpty()) return Reject(Links.Blocker);
		}
		auto FindTake = [Bank](FName Key)
		{
			return Bank->Takes.FindByPredicate([Key](const auto& T){ return T.Id == Key; });
		};
		auto* Take = FindTake(TakeId);
		auto* Original = Take ? Take->Markers.FindByPredicate([&](const auto& M){ return M.Id == Before.Id; }) : nullptr;
		if (!Original || Original->Time != Before.Time || Original->End != Before.End || Original->Kind != Before.Kind)
			return Reject(TEXT("The marker changed. Select it again before editing."));
		if (!FMath::IsFinite(Take->Duration) || !FMath::IsFinite(After.Time) || !FMath::IsFinite(After.End) ||
			After.Time < 0 || After.Time > Take->Duration || (Before.End >= 0 && After.End < 0) ||
			(After.End >= 0 && (After.End <= After.Time || After.End > Take->Duration)))
			return Reject(TEXT("Marker times must be inside the take. A window must end strictly after it starts."));

		UEAnimMotionProgram* Program = Context.Program;
		if (Program && (!IsValid(Program) || Program->Bank.Get() != Bank)) return Reject(TEXT("The program’s motion bank changed."));
		auto Clip = [](const UEAnimMotionProgram& Owner,const FEAnimSceneRole& Role)
		{
			const auto* State = Owner.States.FindByPredicate([&Role](const auto& S){ return S.Id == Role.State; });
			return State ? State->Clip : NAME_None;
		};
		TArray<FName> Affected{TakeId};
		const bool bLinked = (bRename || bMove) && !Before.Id.IsNone() && Program && Program->Roles.ContainsByPredicate([&](const auto& Role)
		{
			return Role.Marker == Before.Id && Clip(*Program,Role) == TakeId;
		});
		if (bLinked && bRename)
		{
			// Scene participants share an ID, but each clip has its own source-time beat.
			for (const auto& Role : Program->Roles)
			{
				if (Role.Marker != Before.Id) continue;
				const FName Key = Clip(*Program,Role);
				if (Key.IsNone()) return Reject(TEXT("Resolve missing scene states before renaming this marker."));
				Affected.AddUnique(Key);
			}
		}
		// Studio only saves its current document. Never silently rewrite another program's scene.
		for (const auto* Other : Links.Programs)
		{
			if (Before.Id.IsNone() || !Other || Other == Program || Other->Bank.Get() != Bank) continue;
			for (const auto& Role : Other->Roles)
				if (Role.Marker == Before.Id && Affected.Contains(Clip(*Other,Role)))
					return Reject(FString::Printf(TEXT("Marker %s is linked to %s / %s. Open that program to edit its scene binding."),
						*Before.Id.ToString(),*Other->GetName(),*Role.Id.ToString()));
		}
		TArray<FEAnimMarker*> Changes;
		for (FName Key : Affected)
		{
			auto* Row = FindTake(Key);
			if (!Row) return Reject(TEXT("A linked scene take was not found."));
			auto* Marker = Row->Markers.FindByPredicate([&](const auto& M){ return M.Id == Before.Id; });
			if (!Marker) return Reject(TEXT("The linked marker was not found on ") + Key.ToString());
			if (Row->Markers.ContainsByPredicate([&](const auto& M){ return &M != Marker && M.Id == After.Id; }))
				return Reject(Key.ToString() + TEXT(" already contains that marker name."));
			Changes.Add(Marker);
		}
		{
			const FScopedTransaction Tx(NSLOCTEXT("EAnimStudio","EditTakeMarker","Edit animation marker"));
			Bank->Modify();
			if (bLinked) Program->Modify();
			for (auto* Item : Changes) Item->Id = After.Id;
			*Original = After;
			if (bLinked)
			{
				for (auto& Role : Program->Roles)
				{
					if (Role.Marker != Before.Id) continue;
					if (Clip(*Program,Role) == TakeId) Role.Beat = After.Time;
					if (bRename) Role.Marker = After.Id;
				}
			}
			Bank->PostEditChange();
			if (bLinked) Program->PostEditChange();
		}
		for (FName Key : Affected)
			if (Key == TakeId || Context.TakeMarkers.FindRef(Key) == Before.Id) Context.TakeMarkers.Add(Key,After.Id);
		Context.Status = bLinked ? TEXT("Updated the marker and its scene bindings.") : TEXT("Updated the marker.");
		if (Context.Refresh) Context.Refresh();
		return true;
	}

	bool RemoveTakeMarker(FStudioContext& Context,UEAnimMotionBank* Bank,FName TakeId,FEAnimMarker Marker)
	{
		const auto CurrentDocument = [&]
		{
			return IsValid(Bank) && Context.Bank == Bank && Context.Asset == Bank && Context.List == "Takes" && Context.Id == TakeId;
		};
		const auto Reject = [&Context](const FString& Message)
		{
			Context.Status = Message;
			if (Context.Rebuild) Context.Rebuild();
			return false;
		};
		if (!CurrentDocument()) return false;
		// Loading another program can trigger editor callbacks, so look for its scenes first.
		EAnimEditor::FLinks Links;
		if (Bank->IsAsset())
		{
			Links = EAnimEditor::Links(Bank,"Takes",TakeId);
			if (!CurrentDocument()) return false;
			if (!Links.Blocker.IsEmpty()) return Reject(Links.Blocker);
		}
		auto* Take = Bank->Takes.FindByPredicate([TakeId](const auto& T){ return T.Id == TakeId; });
		const int32 At = Take ? Take->Markers.IndexOfByPredicate([&](const auto& M)
			{ return M.Id == Marker.Id && M.Time == Marker.Time && M.End == Marker.End && M.Kind == Marker.Kind; }) : INDEX_NONE;
		if (At == INDEX_NONE) return Reject(TEXT("The marker changed. Select it again before removing it."));
		TArray<const UEAnimMotionProgram*> Programs{Context.Program};
		for (const auto* Other : Links.Programs) Programs.AddUnique(Other);
		for (const auto* Program : Programs)
		{
			if (!Program || Program->Bank.Get() != Bank || Marker.Id.IsNone()) continue;
			for (const auto& Role : Program->Roles)
			{
				const auto* State = Program->States.FindByPredicate([&Role](const auto& S){ return S.Id == Role.State; });
				if (Role.Marker == Marker.Id && State && State->Clip == TakeId)
					return Reject(FString::Printf(TEXT("%s hands over on %s in %s. Choose another marker for that role first."),
						*Role.Id.ToString(),*Marker.Id.ToString(),*Program->GetName()));
			}
		}
		{
			const FScopedTransaction Tx(NSLOCTEXT("EAnimStudio","RemoveTakeMarker","Remove animation marker"));
			Bank->Modify();
			Take->Markers.RemoveAt(At);
			Bank->PostEditChange();
		}
		if (Context.TakeMarkers.FindRef(TakeId) == Marker.Id) Context.TakeMarkers.Remove(TakeId);
		Context.Status = TEXT("Removed ") + Marker.Id.ToString() + TEXT(".");
		if (Context.Refresh) Context.Refresh();
		return true;
	}

	int32 InitialMaskJoint(const FStudioContext& Context)
	{
		if (!Context.Program || !Context.Rig) return 0;
		const auto* Mask = Context.Program->Masks.FindByPredicate([&Context](const auto& M){ return M.Id == Context.Id; });
		if (!Mask) return 0;
		const auto& Bones = Context.Rig->Joints;
		int32 Strongest = 0;
		float Highest = 0;
		for (int32 Index=0; Index<Bones.Num(); ++Index)
		{
			const float Weight = Mask->Weights.FindRef(Bones[Index].Id);
			if (Weight > Highest) { Strongest = Index; Highest = Weight; }
		}
		// Open on the editable ramp of a feathered chain when it rises
		// to full contribution. A solid chain or an isolated peak follows.
		if (Highest > 0.f)
		{
			for (const auto& Tip : Bones)
			{
				if (!Bones.IsValidIndex(Tip.Parent) || !FMath::IsNearlyEqual(Mask->Weights.FindRef(Tip.Id),Highest)) continue;
				const auto& Middle = Bones[Tip.Parent];
				if (!Bones.IsValidIndex(Middle.Parent)) continue;
				const float End = Mask->Weights.FindRef(Middle.Id);
				const float Start = Mask->Weights.FindRef(Bones[Middle.Parent].Id);
				if (Start > 0.f && Start < End && End < Highest) return Middle.Parent;
			}
			for (const auto& Child : Bones)
			{
				if (!Bones.IsValidIndex(Child.Parent)) continue;
				if (FMath::IsNearlyEqual(Mask->Weights.FindRef(Child.Id),Highest) &&
					FMath::IsNearlyEqual(Mask->Weights.FindRef(Bones[Child.Parent].Id),Highest)) return Child.Parent;
			}
		}
		return Strongest;
	}

	FString SectionAttachment(const UEAnimPart& Part,const FEAnimSection& Section)
	{
		// A rigid section can be identified even when its imported joint palette is larger.
		if (!Part.Rig || Section.FirstIndex < 0 || Section.NumTriangles <= 0 ||
			Section.FirstIndex + 3LL * Section.NumTriangles > Part.Indices.Num()) return TEXT("Unbound");
		int32 SoleJoint = INDEX_NONE;
		for (int32 I = Section.FirstIndex; I < Section.FirstIndex + 3 * Section.NumTriangles; ++I)
		{
			const int32 Vertex = Part.Indices[I];
			if (!Part.Vertices.IsValidIndex(Vertex)) return TEXT("Unbound");
			const auto& V = Part.Vertices[Vertex];
			for (int32 J=0; J<FEAnimVertex::MaxInfluences; ++J)
			{
				if (V.GetWeight(J) <= 0.f) continue;
				const int32 Bone = V.GetJoint(J);
				if (SoleJoint != INDEX_NONE && SoleJoint != Bone) return TEXT("Skin map");
				SoleJoint = Bone;
			}
		}
		return Part.Rig->Joints.IsValidIndex(SoleJoint) ? Part.Rig->Joints[SoleJoint].Id.ToString() : TEXT("Unbound");
	}

	FName SelectedSection(const FStudioContext& Context, FName Slot, const UEAnimPart& Part)
	{
		const auto Saved = Context.PartSections.FindRef(Slot);
		if (!Saved.IsNone() && Part.Sections.ContainsByPredicate([Saved](const auto& S){ return S.Id == Saved; })) return Saved;
		return Part.Sections.IsEmpty() ? NAME_None : Part.Sections[0].Id;
	}

	bool SetSectionMaterial(FStudioContext& Context, FName Slot, UEAnimPart* Part, FName Section, UMaterialInterface* Material)
	{
		if (!IsValid(Part) || Section.IsNone() || (Material && !IsValid(Material))) return false;
		if (Slot.IsNone())
		{
			if (Context.Asset != Part || Context.Id != Section) return false;
		}
		else
		{
			if (!Context.Bank || Context.Asset != Context.Bank || Context.Id != Slot) return false;
			auto* Binding = Context.Bank->Parts.FindByPredicate([Slot](const auto& B){ return B.Id == Slot; });
			if (!Binding || Binding->Part.Get() != Part || SelectedSection(Context,Slot,*Part) != Section) return false;
		}
		auto* S = Part->Sections.FindByPredicate([Section](const auto& Row){ return Row.Id == Section; });
		if (!S || S->Material == Material) return false;
		{
			const FScopedTransaction Tx(NSLOCTEXT("EAnimStudio","ChangeSectionMaterial","Set animation section material"));
			Part->Modify();
			S->Material = Material;
			Part->PostEditChange();
		}
		if (Context.Refresh) Context.Refresh();
		return true;
	}

	UEAnimPhysics* PinnedPhysics(const FStudioContext& Context)
	{
		auto* Component = Context.Preview->PinnedComponent.Get();
		if (!Component || !Context.Preview->Pinned.IsSet() || Component->Program != Context.Program) return nullptr;
		auto* Owner = Component->GetOwner();
		return Owner ? Owner->FindComponentByClass<UEAnimPhysics>() : nullptr;
	}
}

namespace EAnimStudio::RecordsPrivate
{
	using FContext = TSharedRef<FStudioContext>;
	using FWidget = TSharedRef<SWidget>;
	using EChange = EAnimEditor::EChange;
	constexpr uint32 Mint = 0x53dec1, Gold = 0xffbe66, Rose = 0xf78c90, Sub = 0xa6afbd, White = 0xe2e5e9;
	constexpr uint32 Series[] = {Mint, 0x81adff, 0xba9aff, Gold, Rose};

	template<typename T> T* Find(TArray<T>& Rows, FName Id)
	{
		return Rows.FindByPredicate([Id](const T& Row){ return Row.Id == Id; });
	}

	static FString Ms(double Time) { return FString::Printf(TEXT("%.0f"), Time * 1000.); }
	static FString Name(FName Id) { return Id.IsNone() ? TEXT("—") : Id.ToString(); }
	static FString Percent(float Weight) { return FString::Printf(TEXT("%.0f%%"), 100.f * Weight); }

	static FWidget Tool(const FString& Title, FName Glyph, TFunction<void()> Run, int32 Variant, const FString& Tip = FString(), float MinHeight = 29.f)
	{
		auto Content = SNew(SHorizontalBox);
		const uint32 Tint = Glyph == "remove" ? Rose : Variant == 2 ? Mint : Variant == 3 ? White : 0xcad0da;
		if (!Glyph.IsNone()) Content->AddSlot().AutoWidth().VAlign(VAlign_Center)[Icon(Glyph,Tint)];
		if (!Title.IsEmpty()) Content->AddSlot().AutoWidth().Padding(Glyph.IsNone() ? 0 : 7,0,0,0).VAlign(VAlign_Center)[Label(Title,12,Tint)];
		static const FButtonStyle Active = []
		{
			auto Style = *ButtonStyle(2);
			Style.SetNormal(FSlateRoundedBoxBrush(Ink(0x28423f),4.f));
			return Style;
		}();
		return SNew(SBox).MinDesiredHeight(MinHeight)
			[SNew(SButton).ButtonStyle(Variant == 2 ? &Active : ButtonStyle(Variant)).ContentPadding(FMargin(Title.IsEmpty() ? 4 : 8, 3))
				.HAlign(HAlign_Center).VAlign(VAlign_Center).ToolTipText(FText::FromString(Tip.IsEmpty() ? Title : Tip))
				.OnClicked_Lambda([Run=MoveTemp(Run)]{ Run(); return FReply::Handled(); })[Content]];
	}

	static FWidget Live(TFunction<FString()> Get, uint32 Color = Mint)
	{
		return SNew(STextBlock).Font(Font(12)).ColorAndOpacity(Ink(Color))
			.Text_Lambda([Get = MoveTemp(Get)]{ return FText::FromString(Get()); });
	}

	static FWidget Note(const FString& Text)
	{
		return SNew(STextBlock).Font(Font(12)).ColorAndOpacity(Ink(Sub)).AutoWrapText(true).Text(FText::FromString(Text));
	}

	static FWidget Value(const FString& A, const FString& B, uint32 Color = White)
	{
		auto Stack = SNew(SVerticalBox);
		Stack->AddSlot().AutoHeight()[Label(A, 12, Color)];
		if (!B.IsEmpty()) Stack->AddSlot().AutoHeight().Padding(0, 2, 0, 0)[Label(B, 11, Sub)];
		return Stack;
	}

	static FWidget Badge(const FString& Text, uint32 Color)
	{
		static const FSlateRoundedBoxBrush Pill(FLinearColor::White, 4.f);
		return SNew(SBox).HAlign(HAlign_Left)
			[SNew(SBorder).Padding(FMargin(6, 2)).BorderImage(&Pill)
				.BorderBackgroundColor(Ink(0x272a2e))[Label(Text, 11, Color)]];
	}

	static const FEAnimPlayback* Playback(const FEAnimPreview& Preview)
	{
		if (Preview.Pinned.IsSet())
			return Preview.PinnedWorld.IsValid() ? Preview.PinnedWorld->Inspect(Preview.Pinned) : nullptr;
		return Preview.Program ? &Preview.Player : nullptr;
	}

	static FWidget Line(FWidget Left, FWidget Right)
	{
		constexpr float Height = 40.f;
		constexpr float VerticalInset = 8.f;
		constexpr float Divider = 1.f;
		return Box(0x353940, Box(0x1d2025, SNew(SBox).MinDesiredHeight(Height - 2.f*VerticalInset - Divider)
			[SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Left]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Right]], FMargin(12, VerticalInset)), FMargin(0, 0, 0, Divider));
	}

	static void Change(FContext C, const TCHAR* Title, TFunction<void(UEAnimMotionProgram&)> Apply)
	{
		if (!C->Program) return;
		{
			const FScopedTransaction Transaction(FText::FromString(Title));
			C->Program->Modify();
			Apply(*C->Program);
			C->Program->PostEditChange();
		}
		C->Refresh();
	}

	// Walk the actual hierarchy in sibling order. Imported rigs can be breadth first.
	// A bad parent or a cycle in an uncompiled draft must not hide a joint.
	TArray<int32> MaskJointOrder(const UEAnimRigBinding& Rig,TArray<int32>& Depth,TBitArray<>& Branch)
	{
		const int32 Count = Rig.Joints.Num();
		Depth.Init(0,Count);
		Branch.Init(false,Count);
		TArray<TArray<int32>> Children;
		Children.SetNum(Count);
		TArray<int32> Stack, Order;
		for (int32 I=Count-1; I>=0; --I)
		{
			const int32 Parent = Rig.Joints[I].Parent;
			if (Parent != I && Rig.Joints.IsValidIndex(Parent))
			{
				Children[Parent].Add(I);
				Branch[Parent] = true;
			}
			else Stack.Add(I);
		}
		TBitArray<> Seen(false,Count);
		int32 Missing = 0;
		while (Order.Num() < Count)
		{
			if (Stack.IsEmpty())
			{
				while (Missing < Count && Seen[Missing]) ++Missing;
				if (Missing == Count) break;
				Stack.Add(Missing);
			}
			const int32 Joint = Stack.Pop(EAllowShrinking::No);
			if (Seen[Joint]) continue;
			Seen[Joint] = true;
			Order.Add(Joint);
			for (const int32 Child : Children[Joint])
			{
				if (Seen[Child]) continue;
				Depth[Child] = Depth[Joint]+1;
				Stack.Add(Child);
			}
		}
		return Order;
	}

	// Layout indices as a regular cloth grid only when every row and column has
	// complete seam connectivity. Irregular meshes keep the projected rest shape.
	int32 ClothGridWidth(const FEAnimGarment& G,int32 U,int32 V)
	{
		const int32 Count = G.Rest.Num();
		if (Count < 4 || U < 0 || V < 0 || U > 2 || V > 2 || U == V) return 0;
		int32 Width = 1;
		while (Width < Count && FMath::IsNearlyEqual(G.Rest[Width][V],G.Rest[0][V],.01)) ++Width;
		if (Width < 2 || Width == Count || Count%Width) return 0;
		TSet<FIntPoint> Connections;
		for (const auto& Edge : G.Seams)
			Connections.Add(FIntPoint(FMath::Min(Edge.X,Edge.Y),FMath::Max(Edge.X,Edge.Y)));
		for (int32 I=1; I<Count; ++I)
		{
			if (I%Width && (!Connections.Contains(FIntPoint(I-1,I)) || G.Rest[I][U] <= G.Rest[I-1][U] ||
				!FMath::IsNearlyEqual(G.Rest[I][V],G.Rest[I-I%Width][V],.01))) return 0;
			if (I >= Width && (!Connections.Contains(FIntPoint(I-Width,I)) || G.Rest[I][V] >= G.Rest[I-Width][V])) return 0;
		}
		return Width;
	}

	// Bind a transient program without contacts so each source sample still uses
	// the graph's layers, masks, commands, transitions and per-track local clocks.
	// Reapply the real contact plan once to get the accepted point at that instant.
	bool SampleWarp(const FEAnimPreview& Preview,FName Id,bool bSide,TArray<TArray<FVector2D>>& Paths)
	{
		Paths.Reset();
		if (!Preview.Program || !Preview.Rig || Preview.Pinned.IsSet()) return false;
		const auto* Contact = Find(Preview.Program->Constraints,Id);
		if (!Contact || !FMath::IsFinite(Contact->WarpStart) || !FMath::IsFinite(Contact->WarpEnd) ||
			Contact->WarpStart < 0. || Contact->WarpEnd <= Contact->WarpStart) return false;
		const int32 Joint = Preview.Rig->FindJoint(Contact->Joint);
		const int32 Driver = Preview.Rig->FindJoint(Contact->Driver);
		const double End = FMath::Min(Preview.Span,Contact->WarpEnd);
		if (Joint < 0 || End <= Contact->WarpStart) return false;
		FEAnimContactPlan Plan;
		if (!Plan.Compile(*Preview.Rig,Preview.Program->Constraints)) return false;
		TStrongObjectPtr<UEAnimMotionProgram> Source(DuplicateObject<UEAnimMotionProgram>(Preview.Program.Get(),GetTransientPackage()));
		if (!Source) return false;
		Source->Constraints.Reset();
		FEAnimPlayback Runtime;
		if (!Runtime.Bind(Source.Get()).IsSuccess() || !Runtime.Start(Source->Entry)) return false;
		const auto Project = [bSide](const FVector& V){ return bSide ? FVector2D(V.X,-V.Z) : FVector2D(-V.Y,-V.X); };
		TArray<TArray<FVector2D>> Samples;
		Samples.SetNum(3);
		int32 Cursor = 0;
		double Last = 0.;
		for (int32 I=0; I<=48; ++I)
		{
			const double At = FMath::Lerp(Contact->WarpStart,End,I/48.);
			Preview.ReplayStep(Runtime,Cursor,Last,At);
			Last = At;
			TArray<FTransform> Pose;
			if (!Runtime.Evaluate(Pose) || !Pose.IsValidIndex(Joint)) return false;
			Samples[1].Add(Project(Pose[Joint].GetLocation()));
			FEAnimContactReport Report;
			const auto Fence = Runtime.Fenced();
			if (!Plan.Solve(*Preview.Rig,Pose,{},Report,&Fence)) return false;
			Samples[0].Add(Project(Pose[Joint].GetLocation()));
			Samples[2].Add(Project(Pose.IsValidIndex(Driver) ? Pose[Driver].TransformPosition(Contact->Target) : Contact->Target));
		}
		Paths = MoveTemp(Samples);
		return true;
	}

	// Editing a local key never modifies a linked curve asset, and stale drags do
	// not overwrite changes made in the property editor during the gesture.
	bool EditFaceKey(FContext C,UEAnimMotionProgram* Owner,FName Id,int32 ExpectedCount,int32 Index,
		FVector2D Before,FVector2D After,bool bRemove)
	{
		if (!IsValid(Owner) || C->Program != Owner || C->Screen != "face" || C->List != "Channels" ||
			C->Id != Id || C->Preview->Pinned.IsSet() || After.ContainsNaN() || After.X < 0. ||
			After.X > C->Preview->Span || After.Y < 0. || After.Y > 1.) return false;
		auto* Channel = Find(Owner->Channels,Id);
		if (!Channel || Channel->Curve.ExternalCurve) return false;
		const auto* Curve = Channel->Curve.GetRichCurveConst();
		if (!Curve || Curve->GetNumKeys() != ExpectedCount) return false;
		const auto& Keys = Curve->GetConstRefOfKeys();
		const float At = float(After.X);
		if (Index == INDEX_NONE)
		{
			if (bRemove || Keys.ContainsByPredicate([At](const auto& K){ return FMath::IsNearlyEqual(K.Time,At,UE_KINDA_SMALL_NUMBER); })) return false;
		}
		else
		{
			if (!Keys.IsValidIndex(Index) || Keys[Index].Time != float(Before.X) || Keys[Index].Value != float(Before.Y)) return false;
			if (!bRemove && ((Index && At <= Keys[Index-1].Time + UE_KINDA_SMALL_NUMBER) ||
				(Keys.IsValidIndex(Index+1) && At >= Keys[Index+1].Time - UE_KINDA_SMALL_NUMBER))) return false;
		}
		Change(C,bRemove ? TEXT("Remove face key") : Index == INDEX_NONE ? TEXT("Insert face key") : TEXT("Move face key"),
			[Id,Index,Before,At,Value=float(After.Y),bRemove](auto& Asset)
		{
			auto* Item = Find(Asset.Channels,Id);
			if (!Item || Item->Curve.ExternalCurve) return;
			auto* Local = Item->Curve.GetRichCurve();
			if (Index == INDEX_NONE) { Local->AddKey(At,Value); return; }
			const auto Key = Local->FindKey(float(Before.X),UE_SMALL_NUMBER);
			if (Key == FKeyHandle::Invalid()) return;
			if (bRemove) Local->DeleteKey(Key);
			else
			{
				Local->SetKeyValue(Key,Value);
				if (At != float(Before.X)) Local->SetKeyTime(Key,At);
			}
		});
		return true;
	}

	// Render the authored rest mesh, sampled curves or a component-space pose in one fitted plane.
	// Freeze the transform during drag and write once on release so undo treats it as one edit.
	class SRecordPlot final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SRecordPlot) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&) { SetClipping(EWidgetClipping::ClipToBounds); }
		TArray<FVector2D> Points;
		TArray<FIntPoint> Edges;
		TSet<int32> Anchors;
		TArray<TArray<FVector2D>> Curves;
		TFunction<void(int32)> Toggle;
		TFunction<void(const TSet<int32>&,bool)> PaintPins;
		TSet<int32> StrokeVertices;
		bool bAddPins = false;
		FVector2D LastPointer = FVector2D::ZeroVector;
		TArray<FVector2D> CurveKeys;
		TFunction<void(int32,FVector2D,bool)> CommitKey;
		TOptional<FVector2D> KeyDrag;
		double KeySpan = 0.;
		int32 ActiveKey = INDEX_NONE;
		TFunction<void(int32)> SelectAnchor;
		int32 SelectedAnchor = INDEX_NONE;
		TFunction<void(FVector2D)> Commit;
		int32 Handle = INDEX_NONE;
		bool bPinMap = false;
		bool bSideView = false;
		TFunction<double()> CursorPosition;
		TFunction<bool()> ShowCursor;
		TFunction<void(double)> Scrub;
		TOptional<double> DragPosition;
		int32 SelectedCurve = INDEX_NONE;
		double LastCursor = -1.;
		TOptional<FVector2D> Solved;
		TFunction<TOptional<FVector2D>()> AcceptedPoint;
		TFunction<FVector2D()> RequestedPoint;
		int32 PeerCurve = INDEX_NONE;
		bool bAllCurves = true;
		bool bGridLayout = false;
		bool bHoveredBefore = false;
		float Height = 175;
		bool bDragging = false;

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(180, Height); }
		virtual void Tick(const FGeometry&,double,float) override
		{
			if (RequestedPoint && !bDragging && Points.IsValidIndex(Handle))
			{
				const auto Goal = RequestedPoint();
				if (Goal != Points[Handle]) { Points[Handle] = Goal; Invalidate(EInvalidateWidgetReason::Paint); }
			}
			if (CursorPosition && bHoveredBefore != IsHovered())
			{
				bHoveredBefore = IsHovered();
				Invalidate(EInvalidateWidgetReason::Paint);
			}
			if (AcceptedPoint && !bDragging)
			{
				const auto Current = AcceptedPoint();
				if (Current != Solved) { Solved = Current; Invalidate(EInvalidateWidgetReason::Paint); }
			}
			if (!CursorPosition || DragPosition.IsSet()) return;
			const double At = CursorPosition();
			if (LastCursor != At) { LastCursor = At; Invalidate(EInvalidateWidgetReason::Paint); }
		}
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle&, bool) const override
		{
			const FVector2D Size(Geo.GetLocalSize());
			auto Draw = [&](FVector2D A, FVector2D B, uint32 Color, float Thickness = 1.f)
			{
				FSlateDrawElement::MakeLines(Out, Layer, Geo.ToPaintGeometry(), TArray<FVector2f>{FVector2f(A), FVector2f(B)},
					ESlateDrawEffect::None, Ink(Color), true, Thickness);
			};
			if (CursorPosition)
			{
				for (int32 Row = 1; Row <= 3; ++Row)
				{
					const double Y = Size.Y * .25 * Row;
					Draw({0.,Y},{Size.X,Y},0x3a4350,1.f);
				}
			}
			else
			{
				// A one-pixel rule avoids antialiasing across both adjacent cells.
				const auto Rule = [&](FVector2f At,FVector2f Extent)
				{
					FSlateDrawElement::MakeBox(Out,Layer,Geo.ToPaintGeometry(Extent,FSlateLayoutTransform(At)),
						FCoreStyle::Get().GetBrush("WhiteBrush"),ESlateDrawEffect::None,Ink(0x262a2f));
				};
				for (int32 X=0; X<Size.X; X+=25) Rule(FVector2f(X,0),FVector2f(1,Size.Y));
				for (int32 Y=0; Y<Size.Y; Y+=25) Rule(FVector2f(0,Y),FVector2f(Size.X,1));
			}
			++Layer;
			if (!Points.IsEmpty() && !bDragging)
			{
				FBox2D Bounds(Points);
				if (Solved.IsSet()) Bounds += Solved.GetValue();
				for (const auto& Path : Curves) for (auto Pt : Path) Bounds += Pt;
				auto Extent = Bounds.GetSize();
				const bool bTarget = Points.IsValidIndex(Handle);
				const double Width = bTarget ? FMath::Min(280., Size.X - 136.) : Size.X - 64.;
				const double HeightBudget = bTarget ? Size.Y - 116. : Size.Y - 44.;
				const double SX = FMath::Max(.0001,Width / FMath::Max(Extent.X,bTarget ? .05 : 1.));
				const double SY = FMath::Max(.0001,HeightBudget / FMath::Max(Extent.Y,bTarget ? .05 : 1.));
				const double Unit = FMath::Min(SX,SY);
				Scale = FVector2D(Unit,Unit);
				// Spread narrow pin layouts so the user can hit each vertex. This view edits indices, not positions.
				if (bPinMap && Extent.X > 0. && Extent.Y > 0.)
					Scale.X = FMath::Max(Unit,FMath::Min(SX,300. / Extent.X));
				Origin = Size * 0.5 - Bounds.GetCenter() * Scale;
				// Reserve the right margin for the drag cue and label the projection above the path.
				if (bTarget) Origin += FVector2D(-FMath::Min(58.,Size.X*.09),22.);
				if (bGridLayout && Extent.X > 0. && Extent.Y > 0.)
				{
					// Project row and column indices into the pin map's design rectangle.
					// Wide grids can use the remaining side margins to keep vertices selectable.
					const FVector2D Canvas(340.,160.);
					const double Zoom = FMath::Min(Size.X / Canvas.X,Size.Y / Canvas.Y);
					const FVector2D Inset(24.,18.);
					const FVector2D Span(273.,120.);
					const double Extra = FMath::Max(0.,FMath::Min(Width,Unit*Extent.X)-Span.X*Zoom);
					Scale = FVector2D((Span.X*Zoom+Extra)/Extent.X,Span.Y*Zoom/Extent.Y);
					Origin = (Size-Canvas*Zoom)*.5 + Inset*Zoom - FVector2D(Extra*.5,0.) - Bounds.Min*Scale;
				}
			}
			for (int32 I = 0; I < Curves.Num(); ++I)
			{
				if (!bAllCurves && I != SelectedCurve && I != PeerCurve) continue;
				TArray<FVector2f> Path;
				for (auto Pt : Curves[I])
				{
					if (Points.IsEmpty()) Path.Add(FVector2f(Pt.X * Size.X, (1. - Pt.Y) * (Size.Y - 10) + 5));
					else Path.Add(FVector2f(Origin + Pt * Scale));
				}
				if (Path.Num() < 2) continue;
				if (!Points.IsEmpty() && I > 0)
				{
					// Source and requested paths follow the legend. Carry dash spacing across
					// sample boundaries, including many samples at a stationary pose.
					double Phase = 0.;
					const double Period = I == 1 ? 10. : 12.;
					const double Stroke = I == 1 ? 4. : 7.;
					for (int32 K=1; K<Path.Num(); ++K)
					{
						const FVector2D Start(Path[K-1]), End(Path[K]);
						const double Length = FVector2D::Distance(Start,End);
						if (Length < UE_SMALL_NUMBER) continue;
						const FVector2D Unit = (End-Start)/Length;
						for (double X=-Phase; X<Length; X+=Period)
						{
							if (X + Stroke <= 0.) continue;
							Draw(Start+Unit*FMath::Max(X,0.),Start+Unit*FMath::Min(X+Stroke,Length),I == 1 ? Sub : Gold,1.6f);
						}
						Phase = FMath::Fmod(Phase+Length,Period);
					}
				}
				else FSlateDrawElement::MakeLines(Out,Layer,Geo.ToPaintGeometry(),Path,
					ESlateDrawEffect::None,Ink(Series[I % UE_ARRAY_COUNT(Series)]),true,CursorPosition ? 2.5f : 2.f);
			}
			if (CursorPosition)
			{
				const double X = FMath::Clamp(DragPosition.IsSet() ? DragPosition.GetValue() : CursorPosition(),0.,1.) * Size.X;
				if (IsHovered() || DragPosition.IsSet() || KeyDrag.IsSet() || (ShowCursor && ShowCursor()))
					Draw({X,0.},{X,Size.Y},0x777f89,1.f);
				if (CommitKey && SelectedCurve >= 0 && (IsHovered() || KeyDrag.IsSet()))
				{
					++Layer;
					static const FSlateRoundedBoxBrush Marker(FLinearColor::White,4.f);
					const auto DrawKey = [&](FVector2D Key,uint32 Color)
					{
						const FVector2f Point(CurveScreen(Key,Size));
						FSlateDrawElement::MakeBox(Out,Layer,Geo.ToPaintGeometry(FVector2f(8),FSlateLayoutTransform(Point-FVector2f(4))),
							&Marker,ESlateDrawEffect::None,Ink(Color));
					};
					for (int32 I=0; I<CurveKeys.Num(); ++I)
						if (I != ActiveKey) DrawKey(CurveKeys[I],Series[SelectedCurve%UE_ARRAY_COUNT(Series)]);
					if (KeyDrag.IsSet())
					{
						const auto Key = KeyDrag.GetValue();
						DrawKey(Key,White);
						const FString Value = Ms(Key.X) + TEXT(" ms · ") + Percent(float(Key.Y));
						FSlateDrawElement::MakeText(Out,Layer,Geo.ToPaintGeometry(),Value,Font(11),ESlateDrawEffect::None,Ink(White));
					}
				}
			}
			if (!Points.Num()) return Layer;
			for (auto E : Edges)
				if (Points.IsValidIndex(E.X) && Points.IsValidIndex(E.Y)) Draw(Screen(E.X), Screen(E.Y), 0x5d8585);
			if (Points.IsValidIndex(Handle) && Handle > 0)
			{
				const auto Start = Screen(Handle-1), Goal = Screen(Handle);
				if (Solved.IsSet())
				{
					const auto End = Origin + Solved.GetValue() * Scale;
					Draw(Start,End,Mint,3.f);
					static const FSlateRoundedBoxBrush Accepted(Ink(Mint).CopyWithNewOpacity(.36f),9.f,Ink(Mint),1.f);
					FSlateDrawElement::MakeBox(Out,Layer,Geo.ToPaintGeometry(FVector2f(18.f),FSlateLayoutTransform(FVector2f(End)-FVector2f(9.f))),
						&Accepted,ESlateDrawEffect::None,Ink(Mint).CopyWithNewOpacity(.38f));
				}
				auto TextAt = [&](const FString& Caption,FVector2D Position)
				{
					const FVector2f At(FMath::Max(3.,FMath::Min(Size.X-112.,Position.X)),FMath::Max(3.,FMath::Min(Size.Y-16.,Position.Y)));
					FSlateDrawElement::MakeText(Out,Layer,Geo.ToPaintGeometry(FVector2f(110,16),FSlateLayoutTransform(At)),
						Caption,Font(11),ESlateDrawEffect::None,Ink(Sub));
				};
				TextAt(bSideView ? TEXT("Side view · cm") : TEXT("Top view · cm"),FVector2D((Size.X-460.)*.5+25.,16.));
				TextAt(TEXT("Start"),Start+FVector2D(-9,12));
				TextAt(TEXT("Drag the target"),FVector2D(Goal.X-8.,Size.Y-32.));
				const double Length = FVector2D::Distance(Start,Goal);
				const auto Unit = (Goal-Start).GetSafeNormal();
				for (double Along=7.; Along<Length-14.; Along+=12.)
					Draw(Start+Along*Unit, Start+FMath::Min(Along+7.,Length-14.)*Unit,Gold,1.5f);
				static const FSlateRoundedBoxBrush TargetFill(FLinearColor::White,17.f);
				FSlateDrawElement::MakeBox(Out,Layer,Geo.ToPaintGeometry(FVector2f(34.f),FSlateLayoutTransform(FVector2f(Goal)-FVector2f(17.f))),
					&TargetFill,ESlateDrawEffect::None,Ink(Gold).CopyWithNewOpacity(.17f));
				TArray<FVector2f> Ring;
				for (int32 I=0; I<=32; ++I)
				{
					const float Angle = 2.f * UE_PI * float(I) / 32.f;
					Ring.Add(FVector2f(Goal)+FVector2f(FMath::Cos(Angle),FMath::Sin(Angle))*17.f);
				}
				FSlateDrawElement::MakeLines(Out,Layer,Geo.ToPaintGeometry(),Ring,ESlateDrawEffect::None,Ink(Gold),true,1.5f);
				Draw(Goal-FVector2D(24,0),Goal+FVector2D(24,0),Gold);
				Draw(Goal-FVector2D(0,24),Goal+FVector2D(0,24),Gold);
			}
			++Layer;
			static const FSlateRoundedBoxBrush Dot(FLinearColor::White, 6.f);
			for (int32 I = 0; I < Points.Num(); ++I)
			{
				const bool bPin = StrokeVertices.Contains(I) ? bAddPins : Anchors.Contains(I);
				if (Handle == I) continue;
				const float Radius = Handle != INDEX_NONE ? 5.f : bPin ? 6.5f : bPinMap ? 4.4f : 4.f;
				const FVector2f Pos(Screen(I));
				if (SelectedAnchor == I)
				{
					static const FSlateRoundedBoxBrush Halo(FLinearColor::Transparent,10.f,FLinearColor::White,1.5f);
					FSlateDrawElement::MakeBox(Out,Layer,Geo.ToPaintGeometry(FVector2f(20.f),FSlateLayoutTransform(Pos-FVector2f(10.f))),
						&Halo,ESlateDrawEffect::None,FLinearColor::Transparent);
				}
				FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(FVector2f(Radius * 2),
					FSlateLayoutTransform(Pos - FVector2f(Radius))), &Dot,
					ESlateDrawEffect::None, Ink(Handle != INDEX_NONE ? 0xaebaca : bPin ? 0xffbf69 : bPinMap ? 0x64dcc5 : Mint));
			}
			return Layer;
		}

		virtual FReply OnMouseButtonDown(const FGeometry& Geo, const FPointerEvent& Event) override
		{
			if (Event.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			const auto Pos = Geo.AbsoluteToLocal(Event.GetScreenSpacePosition());
			if (CommitKey && (Event.IsShiftDown() || Event.IsAltDown()))
			{
				const FVector2D Size(Geo.GetLocalSize());
				double Best = 9.;
				ActiveKey = INDEX_NONE;
				for (int32 I=0; I<CurveKeys.Num(); ++I)
				{
					const double D = FVector2D::Distance(CurveScreen(CurveKeys[I],Size),Pos);
					if (D <= Best) { ActiveKey = I; Best = D; }
				}
				if (Event.IsAltDown())
				{
					if (ActiveKey != INDEX_NONE) CommitKey(ActiveKey,CurveKeys[ActiveKey],true);
					ActiveKey = INDEX_NONE;
					return FReply::Handled();
				}
				KeyDrag = ActiveKey == INDEX_NONE ? CurveValue(Pos,Size) : CurveKeys[ActiveKey];
				Invalidate(EInvalidateWidgetReason::Paint);
				return FReply::Handled().CaptureMouse(SharedThis(this));
			}
			if (Scrub && Geo.GetLocalSize().X > 0.f)
			{
				DragPosition = FMath::Clamp(double(Pos.X) / Geo.GetLocalSize().X,0.,1.);
				Invalidate(EInvalidateWidgetReason::Paint);
				return FReply::Handled().CaptureMouse(SharedThis(this));
			}
			const bool bInspect = Event.IsShiftDown() && SelectAnchor;
			int32 Nearest = INDEX_NONE;
			double Dist = Handle == INDEX_NONE ? 12. : 19.;
			for (int32 I = 0; I < Points.Num(); ++I)
			{
				if ((!Toggle && !PaintPins && I != Handle) || (bInspect && !Anchors.Contains(I))) continue;
				const double D = FVector2D::Distance(Pos, Screen(I));
				if (D <= Dist) { Dist = D; Nearest = I; }
			}
			if (Nearest == INDEX_NONE) return FReply::Unhandled();
			if (bInspect) { SelectAnchor(Nearest); return FReply::Handled(); }
			if (PaintPins)
			{
				bAddPins = !Anchors.Contains(Nearest);
				LastPointer = Screen(Nearest);
				StrokeVertices.Add(Nearest);
				Invalidate(EInvalidateWidgetReason::Paint);
				return FReply::Handled().CaptureMouse(SharedThis(this));
			}
			if (Toggle) { Toggle(Nearest); return FReply::Handled(); }
			if (!Commit) return FReply::Unhandled();
			BeforeDrag = Points[Handle];
			LastPointer = Pos;
			bDragging = true;
			return FReply::Handled().CaptureMouse(SharedThis(this));
		}
		virtual FReply OnMouseMove(const FGeometry& Geo, const FPointerEvent& Event) override
		{
			if (!StrokeVertices.IsEmpty())
			{
				// Cover the segment even when mouse events arrive several vertices apart.
				const FVector2D Next(Geo.AbsoluteToLocal(Event.GetScreenSpacePosition()));
				const FVector2D Delta = Next-LastPointer;
				const double LengthSquared = Delta.SizeSquared();
				for (int32 I=0; I<Points.Num(); ++I)
				{
					const auto Point = Screen(I);
					const double Along = LengthSquared > UE_SMALL_NUMBER ?
						FMath::Clamp(FVector2D::DotProduct(Point-LastPointer,Delta)/LengthSquared,0.,1.) : 0.;
					if (FVector2D::DistSquared(Point,LastPointer+Delta*Along) <= 30.25) StrokeVertices.Add(I);
				}
				LastPointer = Next;
				Invalidate(EInvalidateWidgetReason::Paint);
				return FReply::Handled();
			}
			if (KeyDrag.IsSet())
			{
				KeyDrag = CurveValue(FVector2D(Geo.AbsoluteToLocal(Event.GetScreenSpacePosition())),FVector2D(Geo.GetLocalSize()));
				Invalidate(EInvalidateWidgetReason::Paint);
				return FReply::Handled();
			}
			if (DragPosition.IsSet())
			{
				const double X = Geo.AbsoluteToLocal(Event.GetScreenSpacePosition()).X;
				DragPosition = FMath::Clamp(X/FMath::Max(1.f,float(Geo.GetLocalSize().X)),0.,1.);
				Invalidate(EInvalidateWidgetReason::Paint);
				return FReply::Handled();
			}
			if (!bDragging) return FReply::Unhandled();
			Points[Handle] = BeforeDrag + (FVector2D(Geo.AbsoluteToLocal(Event.GetScreenSpacePosition())) - LastPointer) / Scale;
			Invalidate(EInvalidateWidgetReason::Paint);
			return FReply::Handled();
		}
		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent& Event) override
		{
			if (Event.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			if (!StrokeVertices.IsEmpty())
			{
				PaintPins(StrokeVertices,bAddPins);
				StrokeVertices.Reset();
				Invalidate(EInvalidateWidgetReason::Paint);
				return FReply::Handled().ReleaseMouseCapture();
			}
			if (KeyDrag.IsSet())
			{
				const auto To = KeyDrag.GetValue();
				KeyDrag.Reset();
				if (ActiveKey == INDEX_NONE || !To.Equals(CurveKeys[ActiveKey],UE_SMALL_NUMBER)) CommitKey(ActiveKey,To,false);
				ActiveKey = INDEX_NONE;
				Invalidate(EInvalidateWidgetReason::Paint);
				return FReply::Handled().ReleaseMouseCapture();
			}
			if (DragPosition.IsSet())
			{
				const double At = DragPosition.GetValue();
				DragPosition.Reset();
				Scrub(At);
				Invalidate(EInvalidateWidgetReason::Paint);
				return FReply::Handled().ReleaseMouseCapture();
			}
			if (!bDragging) return FReply::Unhandled();
			bDragging = false;
			if (!Points[Handle].Equals(BeforeDrag,1.e-6)) Commit(Points[Handle]);
			return FReply::Handled().ReleaseMouseCapture();
		}
		virtual void OnMouseCaptureLost(const FCaptureLostEvent& Event) override
		{
			if (bDragging) { Points[Handle] = BeforeDrag; bDragging = false; }
			ActiveKey = INDEX_NONE;
			KeyDrag.Reset();
			StrokeVertices.Reset();
			DragPosition.Reset();
			Invalidate(EInvalidateWidgetReason::Paint);
			SLeafWidget::OnMouseCaptureLost(Event);
		}
	private:
		FVector2D CurveScreen(FVector2D Key,FVector2D Size) const
		{
			return FVector2D(Key.X/KeySpan*Size.X,(1.-Key.Y)*(Size.Y-10.)+5.);
		}
		FVector2D CurveValue(FVector2D Point,FVector2D Size) const
		{
			return FVector2D(KeySpan*FMath::Clamp(Point.X/FMath::Max(Size.X,1.),0.,1.),
				FMath::Clamp(1.-(Point.Y-5.)/FMath::Max(Size.Y-10.,1.),0.,1.));
		}
		mutable FVector2D Scale = FVector2D(1.,1.);
		mutable FVector2D Origin = FVector2D::ZeroVector;
		FVector2D BeforeDrag = FVector2D::ZeroVector;
		FVector2D Screen(int32 I) const
		{
			FVector2D Position = Origin + Points[I]*Scale;
			// The pin map is a schematic of row and column indices. The slight
			// incline distinguishes column links from the orthogonal backdrop.
			if (bGridLayout) Position.X += (Position.Y - Origin.Y) / 8.;
			return Position;
		}
	};

	// An ordinary click keeps the table's selection behavior. A horizontal drag previews
	// the percentage locally and commits one transactional asset edit on release.
	class SLayerWeight final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SLayerWeight) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&,float Initial,uint32 InTint,TFunction<void(float)> OnCommit)
		{
			Value = Initial;
			Tint = InTint;
			Commit = MoveTemp(OnCommit);
			SetCursor(TOptional<EMouseCursor::Type>(EMouseCursor::ResizeLeftRight));
			SetToolTipText(FText::FromString(TEXT("Click to select. Drag horizontally to change the layer weight.")));
		}
		TFunction<void(float)> OnDragged;
		TFunction<float()> Sample;
		virtual void Tick(const FGeometry&,double,float) override
		{
			if (!Sample || HasMouseCapture()) return;
			const float Current = Sample();
			if (Value != Current) { Value = Current; Invalidate(EInvalidateWidgetReason::Paint); }
		}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(80,29); }
		virtual int32 OnPaint(const FPaintArgs&,const FGeometry& Geo,const FSlateRect&,FSlateWindowElementList& Out,
			int32 Layer,const FWidgetStyle&,bool) const override
		{
			const float Width = Geo.GetLocalSize().X;
			static const FSlateRoundedBoxBrush Track(FLinearColor::White,2.5f);
			FSlateDrawElement::MakeText(Out,Layer,Geo.ToPaintGeometry(),Percent(Value),Font(12),ESlateDrawEffect::None,Ink(White));
			auto Fill = [&](float W,uint32 RGB)
			{
				if (W > 0.f) FSlateDrawElement::MakeBox(Out,++Layer,Geo.ToPaintGeometry(FVector2f(W,5),FSlateLayoutTransform(FVector2f(0,24))),
					&Track,ESlateDrawEffect::None,Ink(RGB));
			};
			Fill(Width,0x0e1114);
			Fill(Width*FMath::Clamp(Value,0.f,1.f),Tint);
			return Layer;
		}
		virtual FReply OnMouseButtonDown(const FGeometry& Geo,const FPointerEvent& Event) override
		{
			if (Event.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			Original = Value;
			StartX = Geo.AbsoluteToLocal(Event.GetScreenSpacePosition()).X;
			bDragging = false;
			return FReply::Handled().CaptureMouse(SharedThis(this));
		}
		virtual FReply OnMouseMove(const FGeometry& Geo,const FPointerEvent& Event) override
		{
			if (!HasMouseCapture()) return FReply::Unhandled();
			const double X = Geo.AbsoluteToLocal(Event.GetScreenSpacePosition()).X;
			if (!bDragging && FMath::Abs(X-StartX) < 4.) return FReply::Handled();
			bDragging = true;
			Value = FMath::Clamp(float(X)/FMath::Max(1.f,float(Geo.GetLocalSize().X)),0.f,1.f);
			Invalidate(EInvalidateWidgetReason::Paint);
			return FReply::Handled();
		}
		virtual FReply OnMouseButtonUp(const FGeometry&,const FPointerEvent& Event) override
		{
			if (!HasMouseCapture() || Event.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			const bool bDrag = bDragging;
			bDragging = false;
			if (bDrag && OnDragged) OnDragged(Value);
			else Commit(Value);
			return FReply::Handled().ReleaseMouseCapture();
		}
		virtual void OnMouseCaptureLost(const FCaptureLostEvent& Event) override
		{
			if (bDragging) { Value = Original; bDragging = false; Invalidate(EInvalidateWidgetReason::Paint); }
			SLeafWidget::OnMouseCaptureLost(Event);
		}
	private:
		TFunction<void(float)> Commit;
		double StartX = 0.;
		uint32 Tint = Mint;
		float Original = 0.f;
		float Value = 0.f;
		bool bDragging = false;
	};

	static FWidget FixedWidth(const FString& Text,uint32 Color = White)
	{
		return SNew(STextBlock).Font(Motion::NumberFont(12,false)).ColorAndOpacity(Ink(Color))
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis).Text(FText::FromString(Text));
	}

	static FString BoundaryLabel(const FEAnimDependency& D)
	{
		FString Label;
		switch (D.Op)
		{
		case EEAnimOperator::Sample: Label = TEXT("source sampling"); break;
		case EEAnimOperator::Layer: Label = TEXT("layer blending"); break;
		case EEAnimOperator::Residual: Label = TEXT("transition history"); break;
		case EEAnimOperator::Face: Label = TEXT("face input"); break;
		case EEAnimOperator::Hierarchy: Label = TEXT("hierarchy evaluation"); break;
		case EEAnimOperator::Contact: Label = TEXT("contact solve"); break;
		case EEAnimOperator::Socket: Label = TEXT("socket evaluation"); break;
		case EEAnimOperator::Body: Label = TEXT("body simulation"); break;
		case EEAnimOperator::Cloth: Label = TEXT("cloth simulation"); break;
		default: Label = TEXT("a private operation"); break;
		}
		if (!D.Id.IsNone()) Label += TEXT(" · ") + Name(D.Id);
		return Label;
	}

	// Resolve a pixel in a take's packed rows against the same page/row mapping as the sampler.
	// Duplicate-end loops have one fewer stored key, so the rightmost cell is before the wrap.
	bool AtlasSample(const FEAnimTake& Take,double Fraction,int32& Key,FEAnimKeyAddress& Address,double& Time)
	{
		if (Take.KeyCount <= 0 || Take.RowsPerPage <= 0 || Take.RowsPerPage > 16384 ||
			!FMath::IsFinite(Fraction) || Fraction < 0. || Fraction > 1.) return false;
		Key = FMath::Min(Take.KeyCount-1,FMath::FloorToInt(Fraction*Take.KeyCount));
		Time = Take.Intervals > 0 ? Take.Duration * Key / Take.Intervals : 0.;
		FEAnimKeyAddress A,B;
		float Alpha = 0.f;
		if (!Take.Addresses(Time,A,B,Alpha)) return false;
		Address = Alpha >= .5f ? B : A;
		return Address.Page == Key / Take.RowsPerPage && Address.Row == Key % Take.RowsPerPage;
	}

	static bool SeekBank(FStudioContext& Context,UEAnimMotionBank* Expected,FName TakeId,double At)
	{
		if (!IsValid(Expected) || Context.Asset != Expected || Context.Bank != Expected ||
			Context.Screen != "bank" || Context.List != "Takes" || !FMath::IsFinite(At) || !Expected->FindTake(TakeId)) return false;
		if (Context.Id != TakeId && Context.Select) Context.Select("Takes",TakeId);
		auto& Preview = *Context.Preview;
		if (Preview.Pinned.IsSet())
		{
			Context.Status = TEXT("Unpin the PIE actor to seek the motion bank.");
			return false;
		}
		if (!Context.bValid || !Preview.Bank || Preview.Program || Preview.Take != TakeId ||
			!Preview.Bank->FindTake(TakeId))
		{
			Context.Status = TEXT("Compile this take before seeking its baked keys.");
			return false;
		}
		Preview.Scrub(At);
		return true;
	}

	// One widget per stored plane per take. Page boundaries are painted in-place, so a
	// large bank never allocates a Slate widget per page or loads visual page packages.
	class SMotionAtlasStrip final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SMotionAtlasStrip) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&,FContext C,int32 Index,uint32 Color,uint32 InactiveColor)
		{
			Context = C;
			Bank = C->Bank;
			TakeIndex = Index;
			TakeId = C->Bank->Takes[Index].Id;
			Tint = Color;
			InactiveTint = InactiveColor;
			SetClipping(EWidgetClipping::ClipToBounds);
			SetCursor(TOptional<EMouseCursor::Type>(EMouseCursor::Hand));
			SetToolTipText(FText::FromName(TakeId));
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(8,18); }
		virtual void Tick(const FGeometry&,double,float) override
		{
			if (Context->Id == TakeId && LastTime != Context->Preview->Seconds)
			{
				LastTime = Context->Preview->Seconds;
				Invalidate(EInvalidateWidgetReason::Paint);
			}
		}

		virtual int32 OnPaint(const FPaintArgs&,const FGeometry& Geo,const FSlateRect&,FSlateWindowElementList& Out,
			int32 Layer,const FWidgetStyle&,bool) const override
		{
			const auto* Take = GetTake();
			if (!Take || Take->KeyCount <= 0) return Layer;
			const float Width = Geo.GetLocalSize().X;
			if (Width <= 0.f) return Layer;
			const bool bSelected = Context->Id == TakeId;
			const auto* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
			const auto Fill = [&](float X,float W,int32 Z,FLinearColor Color)
			{
				if (W > 0.f)
					FSlateDrawElement::MakeBox(Out,Layer+Z,Geo.ToPaintGeometry(FVector2f(W,18),FSlateLayoutTransform(FVector2f(X,0))),
						WhiteBrush,ESlateDrawEffect::None,Color);
			};
			Fill(0.f,Width,0,Ink(bSelected ? Tint : InactiveTint));
			const float PerKey = Width / Take->KeyCount;
			const float PerPage = PerKey * Take->RowsPerPage;
			if (Take->RowsPerPage > 0 && PerPage >= 4.f)
			{
				const int32 Count = 1+(Take->KeyCount-1)/Take->RowsPerPage;
				for (int32 Page=1; Page<Count; ++Page)
					Fill(Page*PerPage,1.f,1,Ink(0x13171c).CopyWithNewOpacity(.45f));
			}
			if (HoverKey != INDEX_NONE) Fill(PerKey * HoverKey,FMath::Max(1.f,PerKey),2,Ink(White).CopyWithNewOpacity(.55f));
			const auto& P = *Context->Preview;
			if (bSelected && Context->bValid && !P.Pinned.IsSet() && !P.Program && P.Take == TakeId)
			{
				int32 First,Second;
				float Alpha;
				if (Take->Keys(P.Seconds,First,Second,Alpha))
					Fill((First+Alpha)*PerKey,1.5f,3,Ink(White));
			}
			return Layer+3;
		}

		virtual FReply OnMouseMove(const FGeometry& Geo,const FPointerEvent& Event) override
		{
			const auto* Take = GetTake();
			int32 Key;
			double Time;
			FEAnimKeyAddress Address;
			if (!Take || !Hit(*Take,Geo,Event,Key,Address,Time)) return FReply::Unhandled();
			if (HoverKey != Key)
			{
				HoverKey = Key;
				const int32 Count = FMath::Min(Take->RowsPerPage,Take->KeyCount-Address.Page*Take->RowsPerPage);
				const int64 Bytes = int64(Count)*Take->Presence.Num()*sizeof(FFloat16Color);
				SetToolTipText(FText::FromString(FString::Printf(
					TEXT("%s · key %d · %.2f ms\nPage %02d · row %d · %d stored rows · %lld bytes in this plane\nClick to seek this key."),
					*TakeId.ToString(),Key,Time*1000.,Address.Page,Address.Row,Count,Bytes)));
				Invalidate(EInvalidateWidgetReason::Paint);
			}
			return FReply::Handled();
		}

		virtual void OnMouseLeave(const FPointerEvent& Event) override
		{
			HoverKey = INDEX_NONE;
			Invalidate(EInvalidateWidgetReason::Paint);
			SLeafWidget::OnMouseLeave(Event);
		}

		virtual FReply OnMouseButtonDown(const FGeometry& Geo,const FPointerEvent& Event) override
		{
			if (Event.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			const auto* Take = GetTake();
			int32 Key;
			double Time;
			FEAnimKeyAddress Address;
			if (Take && Hit(*Take,Geo,Event,Key,Address,Time))
				SeekBank(*Context,Bank.Get(),TakeId,Time);
			return FReply::Handled();
		}

	private:
		TSharedPtr<FStudioContext> Context;
		TWeakObjectPtr<UEAnimMotionBank> Bank;
		FName TakeId;
		int32 TakeIndex = INDEX_NONE;
		uint32 Tint = Mint;
		uint32 InactiveTint = Sub;
		int32 HoverKey = INDEX_NONE;
		double LastTime = -1.;

		const FEAnimTake* GetTake() const
		{
			const auto* Owner = Bank.Get();
			return Owner && Context->Bank == Owner && Owner->Takes.IsValidIndex(TakeIndex) &&
				Owner->Takes[TakeIndex].Id == TakeId ? &Owner->Takes[TakeIndex] : nullptr;
		}
		static bool Hit(const FEAnimTake& Take,const FGeometry& Geo,const FPointerEvent& Event,
			int32& Key,FEAnimKeyAddress& Address,double& Time)
		{
			const double Width = Geo.GetLocalSize().X;
			return Width > 0. && AtlasSample(Take,Geo.AbsoluteToLocal(Event.GetScreenSpacePosition()).X/Width,Key,Address,Time);
		}
	};

	// Ignore gestures from a discarded view or a mask changed since the drag began.
	bool SetJointWeight(FContext C,UEAnimMotionProgram* Owner,FName Key,FName Bone,float Before,float Value)
	{
		if (!IsValid(Owner) || C->Program != Owner || C->Asset != Owner || C->Screen != "mask" || C->List != "Masks" ||
			C->Id != Key || !C->Rig || !Owner->Bank || Owner->Bank->Rig.Get() != C->Rig ||
			!FMath::IsFinite(Value) || Value < 0.f || Value > 1.f) return false;
		auto* Item = Find(Owner->Masks,Key);
		const int32 Joint = C->Rig->FindJoint(Bone);
		if (!Item || Joint == INDEX_NONE || Item->Weights.FindRef(Bone) != Before) return false;
		C->Joint = C->Preview->InspectJoint = Joint;
		C->Preview->Mask = Key;
		if (FMath::IsNearlyEqual(Before,Value))
		{
			if (C->Rebuild) C->Rebuild();
			return true;
		}
		Change(C,TEXT("Paint joint weight"),[Key,Bone,Value](auto& Asset)
		{
			if (auto* Mask = Find(Asset.Masks,Key)) Mask->Weights.Add(Bone,Value);
		});
		return true;
	}

	static FString ActiveMaskLayers(const FEAnimPreview& Preview,FName Mask,int32 Joint)
	{
		const auto* Player = Playback(Preview);
		const auto* Program = Player ? Player->GetProgram() : nullptr;
		if (!Program || !Program->Bank) return TEXT("No sample");
		TArray<FName,TInlineAllocator<4>> Active;
		for (const auto& Track : Player->GetTracks())
		{
			const auto* State = Player->State(Track.State);
			const auto* Layer = State ? Player->Layer(State->Layer) : nullptr;
			if (!Layer || Layer->Mask != Mask || Layer->bMuted || Layer->Weight <= 0.f) continue;
			if (!Layer->ConfidenceInput.IsNone() && Player->Inputs.FindRef(Layer->ConfidenceInput) <= 0.f) continue;
			const auto* Take = Program->Bank->FindTake(State->Clip);
			if (!Take || !Take->Presence.IsValidIndex(Joint) || !Take->Presence[Joint]) continue;
			Active.AddUnique(Layer->Id);
		}
		if (Active.IsEmpty()) return TEXT("Base");
		return Active.Num()==1 ? Name(Active[0]) : FString::Printf(TEXT("%s +%d"),*Active[0].ToString(),Active.Num()-1);
	}

	// Resolve the transfer in scene time. Every participating role reaches its own source
	// marker at the giver's beat, even if the source clips have different durations.
	double SceneMarkerTime(double Source,double LocalBeat,double Length,double SceneBeat,double End)
	{
		if (!FMath::IsFinite(Source) || !FMath::IsFinite(LocalBeat) || !FMath::IsFinite(Length) ||
			!FMath::IsFinite(SceneBeat) || !FMath::IsFinite(End) || Source < 0. || Source > Length ||
			LocalBeat <= 0. || LocalBeat > Length || SceneBeat <= 0. || SceneBeat > End) return -1.;
		if (Source <= LocalBeat) return SceneBeat * (Source / LocalBeat);
		return FMath::Lerp(SceneBeat,End,(Source-LocalBeat)/(Length-LocalBeat));
	}

	// A new binding has no topology. Generate it only on explicit request, leaving any
	// authored geometry, anchors, seam data and surface correspondences untouched.
	bool MakeClothGrid(FEAnimGarment& Garment,const UEAnimRigBinding& Rig,int32 Columns,int32 Rows,float Spacing)
	{
		if (!Garment.Rest.IsEmpty() || !Garment.Seams.IsEmpty() || !Garment.Triangles.IsEmpty() ||
			!Garment.Pins.IsEmpty() || !Garment.RenderMap.IsEmpty() || Rig.Joints.IsEmpty() ||
			Columns < 2 || Columns > 64 || Rows < 2 || Rows > 64 ||
			!FMath::IsFinite(Spacing) || Spacing < .1f || Spacing > 100.f) return false;
		const int32 Joint = Garment.Driver.IsNone() ? 0 : Rig.FindJoint(Garment.Driver);
		if (!Rig.Joints.IsValidIndex(Joint)) return false;
		Garment.Driver = Rig.Joints[Joint].Id;
		Garment.Rest.Reserve(Columns*Rows);
		for (int32 Y=0; Y<Rows; ++Y)
		{
			for (int32 X=0; X<Columns; ++X)
			{
				const FVector Point(0.,(X-(Columns-1)*.5)*Spacing,-Y*Spacing);
				const int32 Vertex = Garment.Rest.Add(Point);
				if (Y == 0)
				{
					auto& Pin = Garment.Pins.AddDefaulted_GetRef();
					Pin.Driver = Garment.Driver;
					Pin.Vertex = Vertex;
					Pin.Offset = Point;
					Pin.Weight = 1.f;
				}
				if (X) Garment.Seams.Emplace(Vertex-1,Vertex);
				if (Y) Garment.Seams.Emplace(Vertex-Columns,Vertex);
				if (X && Y)
				{
					Garment.Triangles.Emplace(Vertex-1-Columns,Vertex-Columns,Vertex);
					Garment.Triangles.Emplace(Vertex-1-Columns,Vertex,Vertex-1);
				}
			}
		}
		return true;
	}

	// Predict only the authored route from this cue's state. A live guard, priority or
	// queued claim may change the result, so report those separately from playback.
	FString CueRoute(const UEAnimMotionProgram& Program,const FEAnimCue& Cue,const TMap<FName,float>& Inputs)
	{
		if (!Cue.bEnabled) return TEXT("Disabled");
		if (Cue.Trigger.IsNone()) return {};
		// A cue can be emitted by a looping clock in one group and consumed by
		// another group's entry state. Arbitrate independently per source track.
		const auto State = [&Program](FName Key)
		{
			return Program.States.FindByPredicate([Key](const auto& S){ return S.Id == Key; });
		};
		TArray<FName,TInlineAllocator<8>> Sources{Cue.State};
		const auto* TriggerState = State(Cue.State);
		const auto* Main = State(Program.Entry);
		if (TriggerState && Main && Main->Group != TriggerState->Group) Sources.AddUnique(Main->Id);
		if (TriggerState)
			for (const auto& Group : Program.Groups)
				if (Group.Id != TriggerState->Group && (!Main || Group.Id != Main->Group) && !Group.Entry.IsNone())
					Sources.AddUnique(Group.Entry);
		TArray<FString> Destinations;
		bool bGuarded = false, bRejected = false, bOutside = false, bHeld = false;
		for (FName From : Sources)
		{
			const FEAnimRule* Best = nullptr;
			for (const auto& R : Program.Rules)
			{
				if (R.From != From || R.Trigger != Cue.Trigger) continue;
				if (!R.Guard.IsNone() && Inputs.FindRef(R.Guard) < R.Threshold)
				{
					bGuarded = true;
					continue;
				}
				// Other groups run on their own clocks. Only this cue's own state has a known time here.
				if (R.From == Cue.State && TriggerState && !TriggerState->bLoop && TriggerState->Rate > 0 && R.WaitsForHold() &&
					R.Policy != EEAnimInterrupt::Queue && Cue.Time / TriggerState->Rate < TriggerState->HoldSeconds)
				{
					bHeld = true;
					continue;
				}
				if (R.From == Cue.State && ((Cue.Time < R.Open && R.Policy != EEAnimInterrupt::Queue) || (R.Close > 0 && Cue.Time >= R.Close)))
				{
					bOutside = true;
					continue;
				}
				if (!Best || R.Priority > Best->Priority || (R.Priority == Best->Priority && R.Id.LexicalLess(Best->Id))) Best = &R;
			}
			if (!Best) continue;
			if (Best->Policy == EEAnimInterrupt::Reject) bRejected = true;
			else Destinations.AddUnique(Name(Best->To));
		}
		if (!Destinations.IsEmpty()) return TEXT("→ ") + FString::Join(Destinations,TEXT(", "));
		return bRejected ? TEXT("Rejected") : bGuarded ? TEXT("Guard failed") : bHeld ? TEXT("Min hold") : bOutside ? TEXT("Outside window") : TEXT("No match");
	}

	static bool HasFinish(UMaterialInterface* Material,FLinearColor& Accent,float& Roughness)
	{
		return IsValid(Material) && Material->GetVectorParameterValue(FMaterialParameterInfo(TEXT("EAnim Accent")),Accent)
			&& Material->GetScalarParameterValue(FMaterialParameterInfo(TEXT("EAnim Roughness")),Roughness);
	}

	struct FAccent
	{
		const TCHAR* Label;
		uint32 RGB;
	};
	constexpr FAccent Accents[] = {{TEXT("Copper"),0xf8793a},{TEXT("Marine"),0x1ea5bd},{TEXT("Amber"),0xecad36}};

	static FString AccentName(FLinearColor Color)
	{
		const FColor SRGB = Color.ToFColor(true);
		for (const auto& Entry : Accents)
			if ((SRGB.ToPackedARGB() & 0xffffff) == Entry.RGB) return Entry.Label;
		return TEXT("#") + SRGB.ToHex().Left(6);
	}

	static void PreviewAccent(FContext C,UEAnimPart* Selected,FName Slot,FName Key,UMaterialInterface* Material,TOptional<FLinearColor> NewColor)
	{
		if (!IsValid(Selected) || !IsValid(Material) || C->Screen != "parts" || C->Preview->Pinned.IsSet()) return;
		const auto* Section = Find(Selected->Sections,Key);
		if (!Section || Section->Material.Get() != Material) return;
		auto Apply = [C,Material,NewColor](UEAnimPart& Part,FName Binding)
		{
			for (const auto& Row : Part.Sections)
			{
				if (Row.Material.Get() != Material) continue;
				if (!NewColor.IsSet()) { C->Preview->ResetFinish(Binding,Row.Id); continue; }
				FLinearColor Accent;
				float Roughness;
				if (HasFinish(C->Preview->ResolveFinish(Binding,Row.Id,Material),Accent,Roughness))
					C->Preview->SetFinish(Binding,Row.Id,Material,NewColor.GetValue(),Roughness);
			}
		};
		if (Slot.IsNone() && C->Asset == Selected && C->Id == Key) Apply(*Selected,NAME_None);
		else if (C->Asset == C->Bank && C->Bank && C->Id == Slot && SelectedSection(*C,Slot,*Selected) == Key)
		{
			const auto* Binding = Find(C->Bank->Parts,Slot);
			if (!Binding || Binding->Part.Get() != Selected) return;
			for (const auto& Link : C->Bank->Parts)
				if (auto* Part = Link.Part.Get()) Apply(*Part,Link.Id);
		}
		else return;
		C->Rebuild();
	}

	static bool PinClothVertex(FEAnimGarment& G, const UEAnimRigBinding& Binding, int32 Vertex)
	{
		if (!G.Rest.IsValidIndex(Vertex) || Binding.Joints.IsEmpty()) return false;
		if (G.Pins.ContainsByPredicate([Vertex](const FEAnimPin& P){ return P.Vertex == Vertex; })) return true;
		int32 Driver = Binding.FindJoint(G.Driver);
		FVector Offset = G.Rest[Vertex];
		if (G.Driver.IsNone())
		{
			// Unframed cloth stores rest points in component space. Bind to the root without displacing the vertex.
			Driver = 0;
			const auto& Root = Binding.Joints[Driver].Rest;
			if (Root.GetScale3D().GetAbsMin() <= UE_SMALL_NUMBER) return false;
			Offset = Root.InverseTransformPosition(Offset);
		}
		if (!Binding.Joints.IsValidIndex(Driver)) return false;
		auto& NewPin = G.Pins.AddDefaulted_GetRef();
		NewPin.Vertex = Vertex;
		NewPin.Driver = Binding.Joints[Driver].Id;
		NewPin.Offset = Offset;
		return true;
	}

	bool PaintClothPins(FContext C,UEAnimMotionProgram* Owner,FName Key,const TSet<int32>& Vertices,bool bPin)
	{
		if (!IsValid(Owner) || C->Program != Owner || C->Screen != "cloth" || C->List != "Garments" ||
			C->Id != Key || !C->Rig || !Owner->Bank || Owner->Bank->Rig.Get() != C->Rig || Vertices.IsEmpty()) return false;
		const auto* Garment = Find(Owner->Garments,Key);
		if (!Garment) return false;
		// Validate every vertex and calculate all offsets before opening the transaction.
		FEAnimGarment Staged = *Garment;
		int32 Selected = C->ClothVertex;
		for (int32 Vertex : Vertices)
		{
			if (!Staged.Rest.IsValidIndex(Vertex)) return false;
			if (bPin)
			{
				if (!PinClothVertex(Staged,*C->Rig,Vertex)) return false;
				Selected = Vertex;
			}
			else
			{
				Staged.Pins.RemoveAll([Vertex](const auto& Binding){ return Binding.Vertex == Vertex; });
				if (Selected == Vertex) Selected = INDEX_NONE;
			}
		}
		if (Staged.Pins.Num() == Garment->Pins.Num()) return false;
		C->ClothVertex = Selected;
		Change(C,bPin ? TEXT("Paint cloth pins") : TEXT("Erase cloth pins"),[Key,Pins=MoveTemp(Staged.Pins)](auto& Asset) mutable
		{
			if (auto* Target = Find(Asset.Garments,Key)) Target->Pins = MoveTemp(Pins);
		});
		return true;
	}

	// Focus expands the selected chain, its ancestors and its descendants. Other
	// branches stay directly accessible, and search still traverses the whole rig.
	TBitArray<> FocusMaskBranches(const UEAnimRigBinding& Rig,int32 Selected)
	{
		TBitArray<> Folded(false,Rig.Joints.Num());
		if (!Rig.Joints.IsValidIndex(Selected)) return Folded;
		TArray<int32> Depth;
		TBitArray<> Branch;
		const auto Order = MaskJointOrder(Rig,Depth,Branch);
		TBitArray<> Chain(false,Rig.Joints.Num());
		for (int32 I=Selected; Rig.Joints.IsValidIndex(I) && !Chain[I]; I=Rig.Joints[I].Parent)
			Chain[I] = true;
		bool bInside = false;
		for (int32 Joint : Order)
		{
			if (Joint == Selected) bInside = true;
			else if (Depth[Joint] <= Depth[Selected]) bInside = false;
			// Collapse just the siblings of the path. Expanding one of them
			// should reveal that branch in full.
			const int32 Parent = Rig.Joints[Joint].Parent;
			Folded[Joint] = !bInside && Branch[Joint] && !Chain[Joint] && Rig.Joints.IsValidIndex(Parent) && Chain[Parent];
		}
		return Folded;
	}

	static FName FoldKeyFor(const UEAnimRigBinding& Rig,FName Joint)
	{
		return FName(*(TEXT("MaskBranch.") + Rig.GetPathName() + TEXT(".") + Joint.ToString()));
	}

	static void SetBranchFocus(FStudioContext& C,bool bFocus)
	{
		if (!C.Rig) return;
		const auto Focus = FocusMaskBranches(*C.Rig,bFocus ? C.Joint : INDEX_NONE);
		for (int32 I=0; I<C.Rig->Joints.Num(); ++I)
		{
			const FName Key = FoldKeyFor(*C.Rig,C.Rig->Joints[I].Id);
			if (Focus[I]) C.InspectorSections.Add(Key,true);
			else C.InspectorSections.Remove(Key);
		}
		C.RecordScroll.Remove("mask");
	}

	bool SetRoleJoint(FContext C,UEAnimRigBinding* Owner,FName Key,FName Before,FName After)
	{
		if (!IsValid(Owner) || C->Rig != Owner || C->Asset != Owner || C->Screen != "rig" || C->List != "Roles" ||
			Before == After || (!After.IsNone() && Owner->FindJoint(After) == INDEX_NONE)) return false;
		auto* Role = Find(Owner->Roles,Key);
		if (!Role || Role->Joint != Before) return false;
		if (After.IsNone() && (Role->bRequired || (C->Bank && C->Bank->Takes.ContainsByPredicate(
			[Key](const auto& Take){ return Take.RequiredRoles.Contains(Key); }))))
		{
			C->Status = TEXT("A required role must stay bound. Select another source joint.");
			return false;
		}
		{
			const FScopedTransaction Tx(FText::FromString(TEXT("Bind semantic role to joint")));
			Owner->Modify();
			Role->Joint = After;
			Owner->PostEditChange();
		}
		C->RoleSockets.Remove(Key);
		C->Id = Key;
		C->Refresh();
		return true;
	}

	bool SetLayerComposition(FContext C,UEAnimMotionProgram* Owner,FName Key,EEAnimLayerMode Mode,bool bMuted)
	{
		if (!IsValid(Owner) || C->Program != Owner || C->Asset != Owner || C->Screen != "layers" || C->List != "Layers") return false;
		auto* Layer = Find(Owner->Layers,Key);
		if (!Layer || (Layer->Mode == Mode && Layer->bMuted == bMuted)) return false;
		auto Next = *Layer;
		Next.bMuted = bMuted;
		if (FString Reason; !CanCompose(*Owner,Next,Mode,Reason))
		{
			C->Status = Reason;
			return false;
		}
		C->Id = Key;
		Change(C,TEXT("Change layer composition"),[Key,Mode,bMuted](auto& Asset)
		{
			if (auto* Row = Find(Asset.Layers,Key))
			{
				Row->bMuted = bMuted;
				Row->Mode = Mode;
			}
		});
		return true;
	}

	bool SetGarmentSphere(FContext C,UEAnimMotionProgram* Owner,FName Key,int32 Index,FVector4 Before,FVector4 After)
	{
		if (!IsValid(Owner) || C->Program != Owner || C->Asset != Owner || C->Screen != "cloth" ||
			C->List != "Garments" || C->Id != Key || After.ContainsNaN() || After.W <= 0. || Before == After) return false;
		const auto* G = Find(Owner->Garments,Key);
		if (!G || !G->Colliders.IsValidIndex(Index) || G->Colliders[Index] != Before) return false;
		Change(C,TEXT("Edit garment collision sphere"),[Key,Index,After](auto& Asset)
		{
			if (auto* Row = Find(Asset.Garments,Key); Row && Row->Colliders.IsValidIndex(Index)) Row->Colliders[Index] = After;
		});
		return true;
	}

	TOptional<double> RecoveryTime(const FEAnimPreview& Preview,int32 Stage)
	{
		if (!Preview.HasImpactSequence() || Stage < 0 || Stage > 2) return {};
		const auto& Track = *Preview.ImpactSequence;
		if (!FMath::IsFinite(Track.Hit) || !FMath::IsFinite(Track.Sweep) || Track.Hit < 0. || Track.Sweep < Track.Hit) return {};
		if (Stage == 0) return Track.Hit;
		if (Stage == 1) return (Track.Hit+Track.Sweep)*.5;
		return Track.Sweep;
	}

	struct FRecords
	{
		FContext C;
		FName Id;
		UEAnimMotionProgram* Program;
		UEAnimRigBinding* Rig;
		TSharedRef<FEAnimPreview> P;
		TSharedRef<SHorizontalBox> Actions = SNew(SHorizontalBox);
		TSharedRef<SVerticalBox> Body = SNew(SVerticalBox);
		TSharedRef<FString> Filter = MakeShared<FString>();
		TSharedRef<TArray<FString>> Terms = MakeShared<TArray<FString>>();
		TWeakPtr<SScrollBox> TableScroll;
		FName TableScrollKey;
		TArray<float> Widths;
		FString Title, Noun;

		explicit FRecords(FContext Context) : C(Context), Id(C->Id), Program(C->Program), Rig(C->Rig), P(C->Preview) { *Filter = C->RecordFilters.FindRef(C->Screen); }

		void Add(FWidget W, FMargin Padding = FMargin(0)) { Body->AddSlot().AutoHeight().Padding(Padding)[W]; }
		void Subhead(const FString& Text) { Add(Label(Text, 12, White, true), FMargin(12, 16, 12, 7)); }
		void Action(const FString& Text, TFunction<void()> OnClick, FName Glyph = NAME_None)
		{
			Actions->AddSlot().AutoWidth().Padding(2, 0)[Tool(Text, Glyph, MoveTemp(OnClick), Text == TEXT("Bake bank") || Text == TEXT("New rule") ? 3 : 0)];
		}

		FWidget Cells(TArray<FWidget> Contents,bool bDataRow = false)
		{
			auto Row = SNew(SHorizontalBox);
			const bool bTrim = bDataRow && (C->Screen == "rig" || C->Screen == "layers" || C->Screen == "bank" || C->Screen == "mask" ||
				C->Screen == "parts" || C->Screen == "time" || C->Screen == "scene" || C->Screen == "cloth" || C->Screen == "physics");
			for (int32 I = 0; I < Contents.Num(); ++I)
			{
				const float Y = C->Screen == "rig" ? 9.f : 10.f;
				Row->AddSlot().FillWidth(Widths.IsValidIndex(I) ? Widths[I] : 1.f).VAlign(VAlign_Center)
					.Padding(bTrim && I==0 ? 8.f : 10.f,Y,10.f,Y)
					[SNew(SBox).Clipping(EWidgetClipping::ClipToBounds)[Contents[I]]];
			}
			return Row;
		}

		void Header(TArray<FString> Columns, TArray<float> Sizes)
		{
			Widths = MoveTemp(Sizes);
			TArray<FWidget> Widgets;
			for (const auto& Text : Columns) Widgets.Add(Label(Text, 11, 0xaab4c3));
			Add(Box(0x343840, Box(0x242830, SNew(SBox).HeightOverride(35.f)[Cells(MoveTemp(Widgets))]), FMargin(0,0,0,1)));
		}

		void Row(FName Key, TArray<FWidget> Contents, const FString& Extra = FString(), int32 Joint = INDEX_NONE, FName Section = NAME_None, bool bSectionSelected = false, bool bFoldedOut = false)
		{
			const bool bSelected = Joint >= 0 ? C->Joint == Joint : Key == Id && (Section.IsNone() || bSectionSelected);
			FName RowIcon;
			if (C->Screen == "rig" && C->List != "Roles") RowIcon = "bone";
			if (!RowIcon.IsNone() && Contents.Num())
			{
				auto First = Contents[0];
				Contents[0] = SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 5, 0).VAlign(VAlign_Center)[Icon(RowIcon, bSelected ? Mint : Sub, 13)]
					+ SHorizontalBox::Slot().FillWidth(1)[First];
			}
			const FString Match = Name(Key) + TEXT(" ") + Extra;
			Terms->Add(Match);
			auto LineButton = SNew(SButton).ButtonStyle(FCoreStyle::Get(), "NoBorder").ContentPadding(0)
				.ToolTipText(FText::FromString(Match)).HAlign(HAlign_Fill)
				.OnClicked_Lambda([C = C, Key, Joint, Section, List = C->List]
				{
					if (!Section.IsNone()) C->PartSections.Add(Key,Section);
					if (Joint < 0) C->Select(List, Key);
					else
					{
						C->Joint = C->Preview->InspectJoint = Joint;
						C->Preview->Mask = C->Id;
						C->Rebuild();
					}
					return FReply::Handled();
				});
			TWeakPtr<SButton> Weak = LineButton;
			auto BG = SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).Padding(0)
				.BorderBackgroundColor_Lambda([Weak, bSelected]
				{
					auto B = Weak.Pin();
					return Ink(bSelected ? 0x263d3d : B && B->IsHovered() ? 0x30343c : 0x1d2025);
				})[SNew(SBox).MinDesiredHeight(C->Screen == "rig" ? 37.82f : C->Screen == "layers" ? 56.f : C->Screen == "mask" ? 48.82f :
					C->Screen == "ik" || C->Screen == "face" || C->Screen == "bank" || C->Screen == "scene" ||
					C->Screen == "time" || C->Screen == "rules" || C->Screen == "parts" ? 55.f : C->Screen == "cloth" ? 37.f : 0.f)[Cells(MoveTemp(Contents),true)]];
			LineButton->SetContent(Box(bSelected ? Mint : 0x1d2025, BG, FMargin(2, 0, 0, 0)));
			auto Wrap = Box(0x343840, LineButton, FMargin(0, 0, 0, 1));
			Wrap->SetVisibility(TAttribute<EVisibility>::CreateLambda([Filter = Filter, Match, bFoldedOut]
			{
				const bool bVisible = Filter->IsEmpty() ? !bFoldedOut : Match.Contains(*Filter);
				return bVisible ? EVisibility::Visible : EVisibility::Collapsed;
			}));
			// The studio scrolls this row into view after the selection changes.
			if (bSelected) Wrap->SetTag("EAnim.SelectedRow");
			Add(Wrap);
		}

		FWidget Tools()
		{
			auto ToolsRow = SNew(SHorizontalBox);
			const auto Ids = C->Asset ? RowOrder(C->Asset, C->List) : TArray<FName>();
			int32 Index = Ids.IndexOfByKey(Id);
			const bool bRules = C->Screen == "rules";
			auto Edit = [&](const FString& Text, EChange Kind, FName IconName, const FString& Tip, bool bEnabled = true)
			{
				auto B = Tool(Text, IconName, [C = C, Kind]{ C->Edit(Kind); }, Kind == EChange::Add ? 3 : 0, Tip);
				B->SetEnabled(bEnabled);
				ToolsRow->AddSlot().AutoWidth().Padding(2, 0).VAlign(VAlign_Center)[B];
			};
			const bool bImported = IsImported(C->Asset, C->List);
			if (bImported) ToolsRow->AddSlot().AutoWidth().Padding(6, 0).VAlign(VAlign_Center)[Label(TEXT("Read from the source mesh"), 12, Sub)];
			else if (!bRules) Edit(TEXT("Add ") + Noun, EChange::Add, "plus", TEXT("Add ") + Noun);
			if (Index >= 0 && !bRules && !bImported)
			{
				Edit(TEXT(""), EChange::Duplicate, "copy", TEXT("Duplicate"));
				Edit(TEXT(""), EChange::Remove, "remove", TEXT("Remove"));
				ToolsRow->AddSlot().AutoWidth().Padding(4,5)[SNew(SBox).WidthOverride(1)[Box(0x353940,SNew(SSpacer))]];
				Edit(TEXT(""), EChange::Earlier, "up", C->List=="Roles" ? TEXT("Move role earlier without reordering joints") : TEXT("Move up"), Index > 0);
				Edit(TEXT(""), EChange::Later, "down", C->List=="Roles" ? TEXT("Move role later without reordering joints") : TEXT("Move down"), Index + 1 < Ids.Num());
			}
			if (!bRules) ToolsRow->AddSlot().FillWidth(1)[SNew(SSpacer)];
			static const FSearchBoxStyle SearchStyle = []
			{
				auto Style = FCoreStyle::Get().GetWidgetStyle<FSearchBoxStyle>("SearchBox");
				const FSlateRoundedBoxBrush Idle(Ink(0x15171b),4.f,Ink(0x40464f),1.f);
				const FSlateRoundedBoxBrush Focus(Ink(0x15171b),4.f,Ink(Mint),1.f);
				Style.TextBoxStyle.SetBackgroundImageNormal(Idle).SetBackgroundImageHovered(Idle).SetBackgroundImageFocused(Focus)
					.SetPadding(FMargin(6,2)).SetForegroundColor(Ink(White));
				Style.TextBoxStyle.TextStyle.Font = Font(12);
				Style.SetActiveFont(Font(12)).SetGlassImage(FSlateNoResource()).SetImagePadding(FMargin(0));
				return Style;
			}();
			ToolsRow->AddSlot().AutoWidth().VAlign(VAlign_Center)
				[SNew(SBox).WidthOverride(bRules ? 150 : 125).HeightOverride(27)
					[SNew(SSearchBox).Style(&SearchStyle).DelayChangeNotificationsWhileTyping(false)
					.InitialText(FText::FromString(*Filter)).HintText(FText::FromString(bRules ? TEXT("Find rule or limb") : TEXT("Filter…")))
					.OnTextChanged_Lambda([C = C, Screen = C->Screen, Filter = Filter, Rows = TableScroll, ScrollKey = TableScrollKey](const FText& Text)
					{
						*Filter = Text.ToString().TrimStartAndEnd();
						C->RecordFilters.Add(Screen, *Filter);
						if (auto Scroll = Rows.Pin())
						{
							Scroll->ScrollToStart();
							C->RecordScroll.Remove(ScrollKey);
						}
					})]];
			if (bRules) ToolsRow->AddSlot().FillWidth(1)[SNew(SSpacer)];
			ToolsRow->AddSlot().AutoWidth().Padding(6, 0).VAlign(VAlign_Center)[Label(bRules ? FString::Printf(TEXT("%s · %d %s"),*Name(P->Player.CurrentState()),Ids.Num(),Ids.Num()==1 ? TEXT("rule") : TEXT("rules")) : FString::FromInt((C->Screen=="physics" || C->Screen=="parts" || C->Screen=="cloth") ? Terms->Num() : Ids.Num()), bRules ? 12 : 11, Sub)];
			return Box(0x353940, Box(bRules ? 0x1d2025 : 0x22262c, ToolsRow, bRules ? FMargin(12,8) : FMargin(7,6,2,C->Screen == "mask" ? 5 : 6)), FMargin(0,0,0,1));
		}

		void RigBinding()
		{
			Title = TEXT("Rig binding");
			Noun = C->List == "Sockets" ? TEXT("socket") : C->List == "Joints" ? TEXT("joint") : TEXT("binding");
			Action(TEXT("Reimport"), [C = C]{ C->Reimport(); }, "redo");
			Action(TEXT("Masks"), [C = C]{ C->Navigate("mask"); }, "mask");
			auto Choices = SNew(SHorizontalBox);
			for (FName L : TArray<FName>{"Roles", "Sockets", "Joints"})
				Choices->AddSlot().AutoWidth().Padding(2, 0)[Button(L.ToString(), [C = C, L]{ C->Select(L, NAME_None); }, L == C->List)];
			if (C->DetailsWidth <= 220) Add(Choices, FMargin(10, 6));
			if (C->List == "Joints")
			{
				Header({TEXT("Joint"), TEXT("Parent"), TEXT("Mirror")}, {1.3f, 1, 1});
				for (const auto& J : Rig->Joints)
				{
					auto At = [&](int32 I){ return Rig->Joints.IsValidIndex(I) ? Name(Rig->Joints[I].Id) : FString(TEXT("—")); };
					Row(J.Id,{FixedWidth(Name(J.Id),J.Id == Id ? Mint : White),FixedWidth(At(J.Parent)),FixedWidth(At(J.Mirror))},
						At(J.Parent) + TEXT(" · ") + At(J.Mirror));
				}
			}
			else if (C->List == "Sockets")
			{
				Header({TEXT("Socket"), TEXT("Source joint"), TEXT("Offset · cm")}, {1, 1, 1.25f});
				for (const auto& S : Rig->Sockets)
					Row(S.Id,{Label(Name(S.Id),12,S.Id == Id ? Mint : White),FixedWidth(Name(S.Joint)),FixedWidth(S.Offset.GetLocation().ToCompactString())},Name(S.Joint));
			}
			else
			{
				Header({TEXT("Semantic role"),TEXT("Source joint"),TEXT("Binding")},{.403f,.323f,.274f});
				for (const auto& Role : Rig->Roles)
				{
					const bool bBound = Rig->FindJoint(Role.Joint) >= 0;
					const bool bSelected = Role.Id == Id;
					const uint32 Color = bSelected ? Mint : White;
					auto TitleRow = SNew(SVerticalBox);
					// Format the semantic label only. Preserve the actual name for filtering, selection and edits.
					FString Caption = FName::NameToDisplayString(Role.Id.ToString(),false);
					Caption.ReplaceInline(TEXT("Upperarm "),TEXT("Upper arm "));
					Caption.ReplaceInline(TEXT("Upper Arm "),TEXT("Upper arm "));
					Caption.ReplaceInline(TEXT("Lowerarm "),TEXT("Lower arm "));
					TitleRow->AddSlot().AutoHeight()[SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(0,0,5,0).VAlign(VAlign_Center)[Icon("bone",Color,13)]
						+ SHorizontalBox::Slot().FillWidth(1)[Label(Caption,12,Color)]];
					TArray<FString> Sockets;
					if (bBound)
					{
						auto Links = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(9,2));
						for (const auto& S : Rig->Sockets)
						{
							if (S.Joint != Role.Joint) continue;
							Sockets.Add(Name(S.Id));
							Links->AddSlot()[SNew(SButton).ButtonStyle(FCoreStyle::Get(),"NoBorder").ContentPadding(0)
								.ToolTipText(FText::FromString(TEXT("Edit socket ") + Name(S.Id)))
								.OnClicked_Lambda([C=C,RoleKey=Role.Id,Key=S.Id]
								{
									C->RoleSockets.Add(RoleKey,Key);
									C->Select("Sockets",Key);
									return FReply::Handled();
								})[Label(Name(S.Id),11,Sub)]];
						}
						if (!Sockets.IsEmpty()) TitleRow->AddSlot().AutoHeight().Padding(0,3,0,3)[Links];
					}
					TArray<FString> RequiredBy;
					if (C->Bank)
						for (const auto& Take : C->Bank->Takes)
							if (Take.RequiredRoles.Contains(Role.Id)) RequiredBy.Add(Name(Take.Id));
					const bool bRequired = Role.bRequired || !RequiredBy.IsEmpty();
					const FString State = bBound ? bRequired ? TEXT("Required") : TEXT("Optional") :
						bRequired ? TEXT("Missing") : TEXT("Unbound");
					const FString Match = Caption + TEXT(" · ") + Name(Role.Joint) + TEXT(" · ") + State +
						(Sockets.IsEmpty() ? FString() : TEXT(" · ") + FString::Join(Sockets,TEXT(", "))) +
						(RequiredBy.IsEmpty() ? FString() : TEXT("\nRequired by ") + FString::Join(RequiredBy,TEXT(", ")));
					auto Source = SNew(SComboButton).HasDownArrow(false).ButtonStyle(FCoreStyle::Get(),"NoBorder").ContentPadding(0)
						.HAlign(HAlign_Left).ToolTipText(FText::FromString(TEXT("Choose a source joint for ") + Caption))
						.OnGetMenuContent_Lambda([C=C,Owner=TWeakObjectPtr<UEAnimRigBinding>(Rig),Key=Role.Id,Before=Role.Joint,bRequired]
						{
							FMenuBuilder Menu(true,nullptr);
							const auto Choose = [C,Owner,Key,Before](FName Bone)
							{
								SetRoleJoint(C,Owner.Get(),Key,Before,Bone);
							};
							if (!bRequired)
								Menu.AddMenuEntry(FText::FromString(TEXT("Unbound")),FText::GetEmpty(),FSlateIcon(),
									FUIAction(FExecuteAction::CreateLambda([Choose]{ Choose(NAME_None); })));
							if (Owner.IsValid())
								for (const auto& J : Owner->Joints)
								{
									const FString Text = Name(J.Id) + (J.Id == Before ? TEXT(" · Bound") : TEXT(""));
									Menu.AddMenuEntry(FText::FromString(Text),FText::GetEmpty(),FSlateIcon(),
										FUIAction(FExecuteAction::CreateLambda([Choose,Bone=J.Id]{ Choose(Bone); })));
								}
							return Menu.MakeWidget();
						})
						.ButtonContent()[FixedWidth(bBound ? Name(Role.Joint) : TEXT("—"),bBound ? White : Sub)];
					Row(Role.Id,{TitleRow,Source,Badge(State,bRequired ? (bBound ? Mint : Rose) : Sub)},Match);
				}
			}
		}

		void FinishTable(TSharedRef<SVerticalBox> TableParent,FName ScrollKey,int32 SelectedIndex,float VisibleRows)
		{
			TableScrollKey = ScrollKey;
			constexpr float RowHeight = 56.f;
			float Offset = C->RecordScroll.FindRef(ScrollKey);
			if (SelectedIndex != INDEX_NONE && Filter->IsEmpty())
				Offset = FMath::Clamp(Offset,FMath::Max(0.f,(SelectedIndex+1-VisibleRows)*RowHeight),SelectedIndex*RowHeight);
			auto Rows = ScrollPanel(Body,Offset,[C=C,ScrollKey](float Value){ C->RecordScroll.Add(ScrollKey,Value); },&TableScroll);
			Body = TableParent;
			Add(SNew(SBox).MaxDesiredHeight(VisibleRows*RowHeight)[Rows]);
		}

		void Bank()
		{
			Title = TEXT("Motion bank"); Noun = TEXT("take");
			Action(TEXT("Reimport"), [C = C, Id = Id]
			{
				auto* Source = C->Bank ? Find(C->Bank->Takes, Id) : nullptr;
				if (!Source) { C->Status = TEXT("Select a source take first."); return; }
				// Isolate the selected source. Leave every other baked payload and stable ID untouched.
				TStrongObjectPtr<UEAnimMotionBank> Single(NewObject<UEAnimMotionBank>());
				Single->Rig = C->Bank->Rig;
				Single->Takes.Add(*Source);
				FString Error;
				if (!FEAnimImporter::Reimport(*Single, Error)) { C->Status = Error; return; }
				auto* Destination = C->Bank ? Find(C->Bank->Takes, Id) : nullptr;
				if (!Destination || !Single->Takes.IsValidIndex(0)) return;
				{
					const FScopedTransaction Transaction(FText::FromString(TEXT("Reimport animation take")));
					C->Bank->Modify();
					*Destination = MoveTemp(Single->Takes[0]);
					C->Bank->PostEditChange();
				}
				C->Refresh();
			}, "redo");
			Action(TEXT("Bake bank"), [C = C]{ C->Reimport(); }, "layers");
			Header({TEXT("Source take"),TEXT("Keys"),TEXT("Marker"),TEXT("Bake")},{.431f,.129f,.21f,.23f});
			const auto TableParent = Body;
			Body = SNew(SVerticalBox);
			int64 Bytes = 0, Keys = 0, Pages = 0;
			int32 SelectedIndex = INDEX_NONE;
			for (int32 Index=0; Index<C->Bank->Takes.Num(); ++Index)
			{
				const auto& Take = C->Bank->Takes[Index];
				const bool bSelected = Take.Id == Id;
				if (bSelected) SelectedIndex = Index;
				const int32 MarkerIndex = SelectedMarkerIndex(*C,Take);
				const auto* M = Take.Markers.IsValidIndex(MarkerIndex) ? &Take.Markers[MarkerIndex] : nullptr;
				FString Error;
				const bool bOK = Rig && Take.Validate(*Rig,Error);
				const FString Source = Take.Source.IsNull() ? FString(bOK ? TEXT("Baked data") : TEXT("No source")) : Take.Source.ToSoftObjectPath().GetAssetName();
				const FString Mode = Take.bLoop ? TEXT("Loop") : TEXT("One-shot");
				// The payload stays valid when another source is chosen, but it still holds the old motion.
				const bool bOther = !Take.Source.IsNull() && Take.BakedSource != Take.Source.ToString();
				const FString State = !bOK || bOther ? TEXT("Rebuild") : Take.Source.IsNull() ? TEXT("Baked") : TEXT("Current");
				const auto Color = bSelected ? Mint : White;
				auto Caption = SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,5,0)[Icon("bank",Color,13)]
						+ SHorizontalBox::Slot().FillWidth(1)[Label(Name(Take.Id),12,Color)]]
					+ SVerticalBox::Slot().AutoHeight().Padding(0,3,0,0)[Label(Source + TEXT(" · ") + Mode,11,Sub)];
				FWidget Marker = Label(TEXT("—"),12,Sub);
				if (M)
				{
					const FString Span = Ms(M->Time)+(M->End > M->Time ? TEXT("–")+Ms(M->End) : FString())+TEXT(" ms");
					const FString Kind = StaticEnum<EEAnimMarkerKind>()->GetNameStringByValue(int64(M->Kind));
					Marker = SNew(SButton).ButtonStyle(FCoreStyle::Get(),"NoBorder").ContentPadding(0).HAlign(HAlign_Fill)
						.ToolTipText(FText::FromString(Kind+TEXT(" · ")+Name(M->Id)+TEXT(" · ")+Span+TEXT("\nClick to seek the marker.")))
						.OnClicked_Lambda([C=C,Bank=TWeakObjectPtr<UEAnimMotionBank>(C->Bank),Key=Take.Id,Event=M->Id]
						{
							const auto* Clip = Bank.IsValid() ? Bank->FindTake(Key) : nullptr;
							const auto* Item = Clip ? Clip->Markers.FindByPredicate([Event](const auto& E){ return E.Id == Event; }) : nullptr;
							if (Item) SeekBank(*C,Bank.Get(),Key,Item->Time);
							return FReply::Handled();
						})[Value(Name(M->Id),Span)];
				}
				FString Match = Source + TEXT(" · ") + Mode + TEXT(" · ") + State;
				for (const auto& Event : Take.Markers) Match += TEXT(" · ") + Name(Event.Id);
				if (!Error.IsEmpty()) Match += TEXT("\n") + Error;
				else if (bOther) Match += TEXT("\nThe source changed after this bake. Reimport the take.");
				Row(Take.Id,{Caption,Label(FString::FromInt(Take.KeyCount)),Marker,Badge(State,bOK && !bOther ? Mint : Gold)},Match);
				Keys += FMath::Max(0,Take.KeyCount);
				if (Take.RowsPerPage > 0 && Take.KeyCount > 0) Pages += 1+(Take.KeyCount-1)/Take.RowsPerPage;
			}
			FinishTable(TableParent,"bank-takes",SelectedIndex,6.f);

			auto Address = Live([C=C]() -> FString
			{
				const auto& Preview = *C->Preview;
				if (!C->bValid || !Preview.Bank || Preview.Program || Preview.Pinned.IsSet() || Preview.Take != C->Id) return {};
				const auto* Take = Preview.Bank->FindTake(C->Id);
				FEAnimKeyAddress A,B;
				float Alpha;
				if (!Take || !Take->Addresses(Preview.Seconds,A,B,Alpha)) return {};
				const auto& At = Alpha < .5f ? A : B;
				return FString::Printf(TEXT("Key %d · Page %02d · Row %d"),At.Page*Take->RowsPerPage+At.Row,At.Page,At.Row);
			},Sub);
			Address->SetToolTipText(FText::FromString(TEXT("Nearest sampled key and its zero-based address in the selected take.")));
			Add(SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)[Label(TEXT("Texture planes · RGBA16F"),12,White,true)]
				+ SHorizontalBox::Slot().AutoWidth()[Address],FMargin(12,16,12,9));
			// Use explicit muted swatches to keep plane contrast independent of Slate blending.
			auto Plane = [&](const TCHAR* Key, FEAnimPlane FEAnimTake::*Member, uint32 Color, uint32 InactiveColor)
			{
				auto Strip = SNew(SHorizontalBox);
				Strip->AddSlot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(83)[Label(Key,11,Sub)]];
				bool bUsed = false;
				for (int32 Index=0; Index<C->Bank->Takes.Num(); ++Index)
				{
					const auto& Take = C->Bank->Takes[Index];
					const int32 Texels = (Take.*Member).Num();
					if (Take.KeyCount <= 0) continue;
					// Leave an aligned gap if only some takes store a scale plane.
					FWidget Block = SNew(SSpacer);
					if (Texels > 0)
					{
						bUsed = true;
						Bytes += int64(Texels)*sizeof(FFloat16Color);
						Block = SNew(SMotionAtlasStrip,C,Index,Color,InactiveColor);
					}
					Strip->AddSlot().FillWidth(float(Take.KeyCount)).Padding(0,0,1,0)[Block];
				}
				if (bUsed) Add(SNew(SBox).HeightOverride(18)[Strip],FMargin(14,3,14,2));
			};
			Plane(TEXT("Quaternion"),&FEAnimTake::Rotations,0x57d6bd,0x356c65);
			Plane(TEXT("Translation"),&FEAnimTake::Translations,0x79a8ff,0x445981);
			Plane(TEXT("Scale"),&FEAnimTake::Scales,Series[2],0x5f5381);
			Add(Note(FString::Printf(TEXT("%lld keys · %d joints · %lld pages · %.2f MiB"),
				Keys,Rig ? Rig->Joints.Num() : 0,Pages,double(Bytes)/1048576.)),FMargin(14));
		}

		void Parts()
		{
			Title = TEXT("Parts & materials");
			auto* Direct = Cast<UEAnimPart>(C->Asset);
			Noun = Direct ? TEXT("section") : TEXT("part");
			if (Direct) Action(TEXT("Reimport"),[C=C]{ C->Reimport(); },"redo");
			if (!P->HiddenSections.IsEmpty()) Action(TEXT("Show all"),[C=C]
			{
				C->Preview->HiddenSections.Reset();
				++C->Preview->AppearanceRevision;
				C->Rebuild();
			},"redo");
			Header({TEXT("Section"),TEXT("Material"),TEXT("Attachment")}, {1.69f,1.11f,1.06f});
			int32 Total = 0, Visible = 0;
			UEAnimPart* Active = Direct;
			TArray<UMaterialInterface*> Choices;
			auto Append = [&](UEAnimPart& Part, FName Slot)
			{
				const FName Selected = Slot.IsNone() ? Id : SelectedSection(*C,Slot,Part);
				const bool bActive = Slot.IsNone() || Slot == Id;
				if (bActive) Active = &Part;
				const FString Source = Part.SourceMesh.IsNull() ? Part.GetName() : Part.SourceMesh.ToSoftObjectPath().GetAssetName();
				for (const auto& S : Part.Sections)
				{
					const bool bSelected = bActive && S.Id == Selected;
					const FString Mat = S.Material ? S.Material->GetName() : TEXT("Unassigned");
					if (S.Material) Choices.AddUnique(S.Material.Get());
					const bool bVisible = P->SectionVisible(Slot,S.Id);
					if (bVisible) ++Visible;
					auto* Resolved = P->ResolveFinish(Slot,S.Id,S.Material.Get());
					FLinearColor Color;
					float Roughness;
					const bool bPaintable = HasFinish(Resolved,Color,Roughness);
					const FString Shape = bPaintable ? (Resolved == S.Material.Get() ? FString(TEXT("Inherit")) : AccentName(Color)) : FString();
					auto Caption = SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,5,0)[SNew(SButton).ButtonStyle(FCoreStyle::Get(),"NoBorder").ContentPadding(0)
									.ToolTipText(FText::FromString((bVisible ? FString(TEXT("Hide ")) : FString(TEXT("Show "))) + Name(S.Id) + TEXT(" in this preview")))
									.IsEnabled(!P->Pinned.IsSet())
									.OnClicked_Lambda([C=C,Slot,Key=S.Id,Owner=TWeakObjectPtr<UEAnimPart>(&Part)]
									{
										if (!Owner.IsValid() || C->Screen != "parts" || C->Preview->Pinned.IsSet()) return FReply::Handled();
										const auto* Link = C->Bank ? Find(C->Bank->Parts,Slot) : nullptr;
										if (Slot.IsNone() ? C->Asset != Owner.Get() : !Link || Link->Part.Get() != Owner.Get()) return FReply::Handled();
										if (!Find(Owner->Sections,Key)) return FReply::Handled();
										C->Preview->SetSectionVisible(Slot,Key,!C->Preview->SectionVisible(Slot,Key));
										C->Rebuild();
										return FReply::Handled();
									})[Icon("parts",!bVisible ? Gold : bSelected ? Mint : Sub,13)]]
							+ SHorizontalBox::Slot().FillWidth(1)[Label(Name(S.Id),12,bSelected ? Mint : bVisible ? White : Sub)]]
						+ SVerticalBox::Slot().AutoHeight().Padding(0,3,0,0)[Label(Source,11,Sub)];
					const bool bMismatch = C->Rig && Part.Rig != C->Rig;
					Row(Slot.IsNone() ? S.Id : Slot, {Caption,
						Value(Mat,bPaintable ? Shape : FString::Printf(TEXT("%d triangles"),S.NumTriangles),bVisible ? White : Sub),Label(bMismatch ? TEXT("Check rig") : bVisible ? SectionAttachment(Part,S) : FString(TEXT("Hidden")),12,bMismatch ? Rose : bVisible ? White : Sub)},
						Name(S.Id) + TEXT(" ") + Source + TEXT(" ") + Mat + (Shape.IsEmpty() ? FString() : TEXT(" · ") + Shape) + FString::Printf(TEXT(" · %d triangles"),S.NumTriangles),INDEX_NONE,Slot.IsNone() ? NAME_None : S.Id,bSelected);
					++Total;
				}
			};
			if (Direct) Append(*Direct,NAME_None);
			else if (C->Bank)
			{
				for (const auto& Slot : C->Bank->Parts)
				{
					auto* Loaded = Slot.Part.Get();
					if (Loaded && Loaded->Sections.Num()) Append(*Loaded,Slot.Id);
					else Row(Slot.Id,{Value(Name(Slot.Id),Slot.Part.ToSoftObjectPath().GetAssetName(),Slot.Id == Id ? Mint : White),
						Label(TEXT("—")),Label(Slot.Part.IsNull() ? TEXT("Unassigned") : Loaded ? TEXT("No sections") : TEXT("Unloaded"),12,Sub)});
				}
			}
			if (Active)
			{
				const FName Slot = Direct ? NAME_None : Id;
				const FName Selected = Direct ? Id : SelectedSection(*C,Id,*Active);
				const auto* Item = Find(Active->Sections,Selected);
				FLinearColor Current;
				float Roughness;
				auto* Source = Item ? Item->Material.Get() : nullptr;
				auto* MaterialNow = P->ResolveFinish(Slot,Selected,Source);
				if (Item && HasFinish(MaterialNow,Current,Roughness))
				{
					Subhead(TEXT("Shared accent"));
					auto Swatches = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(8,6));
					const auto Paint = [C=C,Slot,Selected,Part=TWeakObjectPtr<UEAnimPart>(Active),Base=TWeakObjectPtr<UMaterialInterface>(Source)](TOptional<FLinearColor> Color)
					{
						PreviewAccent(C,Part.Get(),Slot,Selected,Base.Get(),Color);
					};
					static const FSlateRoundedBoxBrush Swatch(FLinearColor::White,6.f);
					for (const auto& Accent : Accents)
					{
						const FLinearColor Color = Ink(Accent.RGB);
						const bool bCurrent = (Current.ToFColor(true).ToPackedARGB() & 0xffffff) == Accent.RGB;
						Swatches->AddSlot()[SNew(SBox).MinDesiredHeight(29)[SNew(SButton)
							.ButtonStyle(ButtonStyle(bCurrent ? 2 : 3)).ContentPadding(FMargin(9,3)).VAlign(VAlign_Center)
							.IsEnabled(!P->Pinned.IsSet())
							.ToolTipText(FText::FromString(TEXT("Preview this accent on loaded sections using ") + Source->GetName() + TEXT(". Existing roughness values are preserved.")))
							.OnClicked_Lambda([Paint,Color]{ Paint(Color); return FReply::Handled(); })
							[SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,7,0)
									[SNew(SBox).WidthOverride(11).HeightOverride(11)[SNew(SBorder).Padding(0).BorderImage(&Swatch).BorderBackgroundColor(Color)]]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(Accent.Label,12,bCurrent ? Mint : White)]]]];
					}
					if (MaterialNow != Source && !P->Pinned.IsSet())
						Swatches->AddSlot()[Tool(TEXT("Reset shared"),"undo",[Paint]{ Paint({}); },0,TEXT("Restore the assigned finish on all loaded sections using this material."))];
					Add(Swatches,FMargin(14,14));
				}
				if (Item && (Choices.Num() > 1 || (!Source && !Choices.IsEmpty())))
				{
					Subhead(TEXT("Section materials"));
					auto Palette = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6,6));
					for (auto* Material : Choices)
					{
						Palette->AddSlot()[Tool(Material->GetName(),"parts",
							[C=C,Slot,Part=TWeakObjectPtr<UEAnimPart>(Active),Selected,Choice=TWeakObjectPtr<UMaterialInterface>(Material)]
							{
								if (auto* M = Choice.Get()) SetSectionMaterial(*C,Slot,Part.Get(),Selected,M);
							},Item->Material == Material ? 2 : 3,TEXT("Assign to ") + Name(Selected))];
					}
					Add(Palette,FMargin(14,5,14,14));
				}
				const FString Count = Visible == Total ? FString::Printf(TEXT("%d active sections"),Visible) : FString::Printf(TEXT("%d / %d active sections"),Visible,Total);
				Add(Line(SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)[Icon("parts",Sub,14)]
					+ SHorizontalBox::Slot().FillWidth(1)[Label(Count)],Label(FString::Printf(TEXT("LOD %d"),Active->LOD))));
				Add(Note(TEXT("Visibility and equipment affect this preview. Material assignments update the part wherever it is used.")),FMargin(14));
			}
			else if (C->Bank && C->Bank->Parts.Num())
				Add(Line(Label(TEXT("Sections are read from the linked part.")), Tool(TEXT("Load sections"),"parts",[C=C]
				{
					auto* Slot = C->Bank ? Find(C->Bank->Parts,C->Id) : nullptr;
					if (Slot && Slot->Part.LoadSynchronous()) C->Rebuild();
					else C->Status = TEXT("Assign a part in Details.");
				},3)));
		}

		void Rules()
		{
			Title = TEXT("Transition rules"); Noun = TEXT("rule");
			Action(TEXT("Graph"), [C = C]{ C->Navigate("graph"); }, "graph");
			Action(TEXT("New rule"), [C = C]{ Motion::OpenTransitionDialog(C); }, "plus");
			Header({TEXT("ID"), TEXT("Transition"), TEXT("Guard"), TEXT("Priority"), TEXT("Window · ms"), TEXT("Policy"), TEXT("Trace")},
				{1, 2, 1.3f, .7f, .9f, .9f, 1.3f});
			for (const auto& R : Program->Rules)
			{
				const FString Path = Name(R.From) + TEXT(" → ") + Name(R.To);
				const FString Condition = R.Guard.IsNone() ? TEXT("—") : FString::Printf(TEXT("%s ≥ %.3g"), *Name(R.Guard), R.Threshold);
				// Use the compiled snapshot for live eligibility. The Trigger button runs actual arbitration.
				auto Trace = Live([P = P, Key = R.Id]() -> FString
				{
					const auto* Active = Playback(*P);
					if (!Active) return TEXT("—");
					const auto& Runtime = *Active;
					auto* Compiled = Runtime.GetProgram();
					auto* Rule = Compiled ? Find(Compiled->Rules, Key) : nullptr;
					if (!Rule) return TEXT("—");
					const auto Waits = [&](const auto& Item){ return Runtime.Waits(Item,Runtime.Check(Item)); };
					const auto Eligible = [&](const auto& Item){ return Runtime.Check(Item) == EEAnimGate::Open || Waits(Item); };
					if (!Eligible(*Rule)) switch (Runtime.Check(*Rule))
					{
						case EEAnimGate::Inactive: return TEXT("Inactive");
						case EEAnimGate::Hold: return TEXT("Min hold");
						case EEAnimGate::Early: return TEXT("Too early");
						case EEAnimGate::Late: return TEXT("Expired");
						default: return TEXT("Guard failed");
					}
					for (const auto& Other : Compiled->Rules)
					{
						if (Other.From == Rule->From && Other.Trigger == Rule->Trigger && Eligible(Other) &&
							(Other.Priority > Rule->Priority || (Other.Priority == Rule->Priority && Other.Id.LexicalLess(Rule->Id)))) return TEXT("Outranked");
					}
					return Rule->Policy == EEAnimInterrupt::Reject ? TEXT("Reject") : Waits(*Rule) ? TEXT("Waits") : TEXT("Eligible");
				});
				Row(R.Id, {Label(Name(R.Id)), Value(Path, Name(R.Trigger)), Label(Condition), Label(FString::FromInt(R.Priority)),
					Label(WindowText(R)),
					Label(StaticEnum<EEAnimInterrupt>()->GetNameStringByValue(int64(R.Policy))), Trace}, Path + TEXT(" ") + Condition + TEXT(" ") + Name(R.Trigger) +
						(R.Policy == EEAnimInterrupt::Queue ? TEXT(" · waits up to ") + Ms(R.QueueSeconds) + TEXT(" ms") : FString()) +
						(R.BlendSeconds > 0 ? TEXT(" · ") + StaticEnum<EEAnimBlend>()->GetNameStringByValue(int64(R.Curve)) + TEXT(" blend ") + Ms(R.BlendSeconds) + TEXT(" ms") : FString()));
			}
			if (const auto* Rule = Find(Program->Rules, Id))
			{
				Add(Line(Button(TEXT("Trigger ") + Name(Rule->Trigger), [P = P, Trigger = Rule->Trigger]{ P->Issue(Trigger); }, false, FString(), "bolt"),
					Button(TEXT("Add cue at playhead"), [C = C, Id = Id]
					{
						if (!C->Program || C->Id != Id || C->Screen != "rules") return;
						const auto* Source = Find(C->Program->Rules,Id);
						if (!Source) return;
						const auto At = Motion::TriggerTime(*C,*Source);
						if (!At.IsSet()) { C->Status = TEXT("Activate the rule's source state in an unpinned preview."); return; }
						const FName Added = EAnimEditor::TriggerAt(*C->Program,Id,At.GetValue());
						if (!Added.IsNone()) { C->Navigate("time"); C->Select("Cues", Added); C->Refresh(); }
					}, false, FString(), "plus")));
				Add(Live([P = P]{ return P->Player.Explanation; }), FMargin(14));
			}
			Add(Note(TEXT("Eligibility follows the active tracks and guard values. Trigger a rule to see the playback decision at the current time.")), FMargin(14));
		}

		void Layers()
		{
			Title = TEXT("Layer stack"); Noun = TEXT("layer");
			// Keep the inspector's two most common commands available when it is collapsed.
			if (C->DetailsWidth <= 220)
			{
				if (const auto* Layer = Find(Program->Layers,Id))
				{
					Action(Layer->bMuted ? TEXT("Enable") : TEXT("Mute"),[C=C,Id=Id]
					{
						const auto* L = C->Program ? Find(C->Program->Layers,Id) : nullptr;
						if (L && !SetLayerComposition(C,C->Program,Id,L->Mode,!L->bMuted)) C->Rebuild();
					});
					if (!Layer->Mask.IsNone()) Action(TEXT("Edit mask"),[C=C,Key=Layer->Mask]{ C->Navigate("mask"); C->Select("Masks",Key); },"mask");
				}
			}
			Header({TEXT("Operation"),TEXT("Blend"),TEXT("Weight")},{.548f,.237f,.215f});
			constexpr uint32 LayerColors[] = {Mint,0x81adff,0xb39af6,Gold,Rose};
			const auto* Runtime = Playback(*P);
			int32 Index = 0;
			for (const FName LayerId : LayerOrder(*Program))
			{
				const auto& L = *Find(Program->Layers,LayerId);
				TArray<FString> Sources;
				for (const auto& S : Program->States) if (S.Layer == L.Id && !S.Clip.IsNone()) Sources.AddUnique(Name(S.Clip));
				const FString Mask = L.Mask.IsNone() ? TEXT("All joints") : Name(L.Mask);
				const FString DefaultSource = Sources.Num() ? Sources[0] : TEXT("No clip");
				const FString Extra = Sources.Num() > 1 ? FString::Printf(TEXT(" +%d"),Sources.Num()-1) : FString();
				const auto Source = SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Ink(Sub)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.Text_Lambda([P=P,Key=L.Id,DefaultSource,Extra,Mask,Input=L.ConfidenceInput]
					{
						if (!Input.IsNone()) return FText::FromString(Name(Input) + TEXT(" → ") + Mask);
						FString Clip = DefaultSource;
						if (const auto* Active = Playback(*P))
						{
							for (const auto& Track : Active->GetTracks())
							{
								const auto* State = Active->State(Track.State);
								if (!State || State->Layer != Key || Track.bFinished) continue;
								Clip = Name(State->Clip);
								break;
							}
						}
						return FText::FromString(Clip + Extra + TEXT(" → ") + Mask);
					});
				const uint32 Tint = LayerColors[Index % UE_ARRAY_COUNT(LayerColors)];
				const uint32 Color = L.Id == Id ? Mint : L.bMuted ? Sub : White;
				FWidget SourceLink = Source;
				if (!L.Mask.IsNone() && Find(Program->Masks,L.Mask))
					SourceLink = SNew(SButton).ButtonStyle(FCoreStyle::Get(),"NoBorder").ContentPadding(0).HAlign(HAlign_Fill)
						.ToolTipText(FText::FromString(TEXT("Edit mask · ") + Mask))
						.OnClicked_Lambda([C=C,Key=L.Mask]{ C->Navigate("mask"); C->Select("Masks",Key); return FReply::Handled(); })[Source];
				auto Caption = SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,10,0)
							[FixedWidth(FString::Printf(TEXT("%02d"),++Index),Color)]
						+ SHorizontalBox::Slot().FillWidth(1)[Label(Name(L.Id),12,Color)]]
					+ SVerticalBox::Slot().AutoHeight().Padding(0,3,0,0)[SourceLink];
				const FString Mode = L.PeerSet.IsNone() ? ModeName(L.Mode) : FString(TEXT("Peer blend"));
				auto Blend = Label(Mode,12,White);
				FWidget Weight = Badge(TEXT("Muted"),Gold);
				if (!L.bMuted)
				{
					auto Set = [C=C,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program),Key=L.Id,Before=L.Weight](float Value)
					{
						if (!Owner.IsValid() || C->Program != Owner.Get() || C->Screen != "layers") return;
						auto* Item = Find(C->Program->Layers,Key);
						if (!Item || Item->bMuted || Item->Weight != Before) return;
						C->Select("Layers",Key);
						if (!FMath::IsNearlyEqual(Value,Before))
							Change(C,TEXT("Set layer weight"),[Key,Value](auto& Asset)
							{
								if (auto* Current = Find(Asset.Layers,Key)) Current->Weight = Value;
							});
					};
					Weight = SNew(SLayerWeight,L.Weight,Tint,MoveTemp(Set));
				}
				FString Info = TEXT(" · ") + Mode + TEXT(" · ") + Mask + FString::Printf(TEXT(" · Priority %d"),L.Priority);
				if (!L.ConfidenceInput.IsNone()) Info += TEXT("\nConfidence input · ") + Name(L.ConfidenceInput);
				if (!Sources.IsEmpty()) Info += TEXT("\nClips · ") + FString::Join(Sources,TEXT(", "));
				if (Runtime)
				{
					const auto* D = Runtime->Dependencies().FindByPredicate([Key=L.Id](const FEAnimDependency& Item)
					{
						return Item.Op == EEAnimOperator::Layer && Item.Id == Key;
					});
					if (D) Info += FString::Printf(TEXT("\nCompiled joints · %d read · %d written"),D->Reads.CountSetBits(),D->Writes.CountSetBits());
				}
				auto ModeMenu = SNew(SComboButton).HasDownArrow(false).ButtonStyle(FCoreStyle::Get(),"NoBorder").ContentPadding(0)
					.HAlign(HAlign_Left).ToolTipText(FText::FromString(TEXT("Change blend mode or mute ") + Name(L.Id)))
					.OnGetMenuContent_Lambda([C=C,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program),Key=L.Id]
					{
						FMenuBuilder Menu(true,nullptr);
						const auto* Current = Owner.IsValid() ? Find(Owner->Layers,Key) : nullptr;
						if (Current)
						{
							const auto Entry = [&](const FString& LabelText,EEAnimLayerMode Mode,bool bMuted)
							{
								Menu.AddMenuEntry(FText::FromString(LabelText),FText::GetEmpty(),FSlateIcon(),
									FUIAction(FExecuteAction::CreateLambda([C,Owner,Key,Mode,bMuted]
									{
										if (!SetLayerComposition(C,Owner.Get(),Key,Mode,bMuted)) C->Rebuild();
									})));
							};
							for (const auto Mode : {EEAnimLayerMode::Base,EEAnimLayerMode::Override,EEAnimLayerMode::Additive,
								EEAnimLayerMode::Correction,EEAnimLayerMode::Protect})
								if (Mode != Current->Mode && Current->PeerSet.IsNone()) Entry(TEXT("Use ") + ModeName(Mode).ToLower(),Mode,Current->bMuted);
							Entry(Current->bMuted ? TEXT("Enable layer") : TEXT("Mute layer"),Current->Mode,!Current->bMuted);
						}
						return Menu.MakeWidget();
					}).ButtonContent()[Blend];
				Row(L.Id,{Caption,ModeMenu,Weight},Info);
			}
			const auto* Boundary = Runtime ? Runtime->Dependencies().FindByPredicate([](const FEAnimDependency& D){ return !D.bPure || D.bHistory; }) : nullptr;
			FString Summary;
			if (!Runtime) Summary = TEXT("Compile a playable program to inspect the sharing boundary.");
			else if (Boundary)
				Summary = TEXT("Identical samples can share a base pose. Private evaluation starts with ") + BoundaryLabel(*Boundary) +
					TEXT(". Hover over an operation to inspect its joint reads and writes.");
			else Summary = TEXT("Identical samples can share a base pose. No private operation appears in this plan. Hover over an operation to inspect its joint reads and writes.");
			if (Runtime && !C->bValid) Summary = TEXT("Last valid plan. ") + Summary;
			static const FSlateRoundedBoxBrush Well(Ink(0x22262d),5.f,Ink(0x3a404b),1.f);
			Add(SNew(SBorder).BorderImage(&Well).Padding(FMargin(13,14))[SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0,0,4,0).VAlign(VAlign_Center)[Icon("layers",Mint)]
					+ SHorizontalBox::Slot().FillWidth(1)[Label(TEXT("Sharing boundary"),13,White,true)]]
				+ SVerticalBox::Slot().AutoHeight().Padding(0,8,0,3)[SNew(STextBlock).Font(Font(12)).ColorAndOpacity(Ink(0xb2bdce))
					.AutoWrapText(true).LineHeightPercentage(1.25f).Text(FText::FromString(Summary))]],FMargin(14));
		}

		void Masks()
		{
			Title = TEXT("Joint masks"); Noun = TEXT("mask");
			if (Rig && Rig->Joints.IsValidIndex(C->Joint) && !Program->Masks.IsEmpty())
			{
				const FName InitKey(*(TEXT("MaskFocus.") + Rig->GetPathName()));
				if (!C->InspectorSections.Contains(InitKey))
				{
					SetBranchFocus(*C,true);
					C->InspectorSections.Add(InitKey,true);
				}
				const bool bCollapsed = Rig->Joints.ContainsByPredicate([C=C](const auto& Joint)
				{
					return C->InspectorSections.FindRef(FoldKeyFor(*C->Rig,Joint.Id));
				});
				Action(bCollapsed ? TEXT("Expand all") : TEXT("Focus chain"),[C=C,bCollapsed]
				{
					SetBranchFocus(*C,!bCollapsed);
					C->Rebuild();
				},bCollapsed ? "down" : "fit");
			}
			Action(TEXT("Rig"), [C = C]{ C->Navigate("rig"); }, "rig");
			auto Choices = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(8, 6));
			for (const auto& M : Program->Masks)
				Choices->AddSlot()[Tool(Name(M.Id), "mask", [C = C, Key = M.Id]{ C->Select("Masks", Key); }, Id == M.Id ? 2 : 3)];
			Add(Box(0x353940,Box(0x1d2025,Choices,FMargin(12,8)),FMargin(0,0,0,1)));
			auto* M = Find(Program->Masks, Id);
			if (!Rig || !M || Rig->Joints.IsEmpty()) { Add(Note(TEXT("Select a mask and bind a source rig to paint joint weights.")), FMargin(14)); return; }
			if (C->DetailsWidth <= 220)
			{
				const int32 Joint = FMath::Clamp(C->Joint, 0, Rig->Joints.Num() - 1);
				const FName Bone = Rig->Joints[Joint].Id;
				const float W = M->Weights.FindRef(Bone);
				auto Number = SNew(SSpinBox<float>).MinValue(0).MaxValue(100).Value(W * 100).Delta(1)
					.OnValueCommitted_Lambda([C=C,Id=Id,Bone,W,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program)](float Value,ETextCommit::Type)
					{
						SetJointWeight(C,Owner.Get(),Id,Bone,W,Value/100.f);
					});
				Add(Line(Label(TEXT("Paint · ") + Name(Bone) + TEXT("   %")), SNew(SBox).WidthOverride(90)[Number]));
				auto Paint = [C=C,Id=Id,Joint,Bone](bool bFeather,bool bMirror,bool bClear)
				{
					const auto* Current = C->Program ? Find(C->Program->Masks,Id) : nullptr;
					if (!Current || !C->Rig || C->Id != Id || C->Rig->FindJoint(Bone) != Joint) return;
					if (EAnimEditor::Paint(*C->Program,Id,Joint,bClear ? 0 : Current->Weights.FindRef(Bone),bFeather,bMirror)) C->Refresh();
				};
				Add(SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4, 4))
					+ SWrapBox::Slot()[Button(TEXT("Fill chain"), [Paint]{ Paint(false, false, false); })]
					+ SWrapBox::Slot()[Button(TEXT("Feather"), [Paint]{ Paint(true, false, false); })]
					+ SWrapBox::Slot()[Button(TEXT("Mirror"), [Paint]{ Paint(false, true, false); })]
					+ SWrapBox::Slot()[Button(TEXT("Exclude chain"), [Paint]{ Paint(false, false, true); })], FMargin(12, 6));
			}
			Header({TEXT("Pinned joint"), TEXT("Weight"), TEXT("Contribution")}, {1.66f, .93f, .85f});
			TArray<FString> LayersUsing;
			for (const auto& L : Program->Layers) if (!L.bMuted && L.Mask == Id && L.Weight > 0) LayersUsing.Add(Name(L.Id));
			const FString Owners = FString::Join(LayersUsing, TEXT(", "));
			TArray<int32> Depth;
			TBitArray<> Branch;
			const auto Order = MaskJointOrder(*Rig,Depth,Branch);
			int32 Closed = INDEX_NONE;
			for (int32 I : Order)
			{
				const auto& J = Rig->Joints[I];
				if (Closed >= 0 && Depth[I] <= Closed) Closed = INDEX_NONE;
				const bool bHidden = Closed >= 0;
				const bool bSelected = C->Joint == I;
				FWidget BoneIcon = Icon("bone",bSelected ? Mint : White,13);
				if (Branch[I])
				{
					const FName FoldKey = FoldKeyFor(*Rig,J.Id);
					const bool bCollapsed = C->InspectorSections.FindRef(FoldKey);
					if (bCollapsed && !bHidden) Closed = Depth[I];
					BoneIcon = SNew(SButton).ButtonStyle(FCoreStyle::Get(),"NoBorder").ContentPadding(0)
						.ToolTipText(FText::FromString((bCollapsed ? FString(TEXT("Expand ")) : FString(TEXT("Collapse "))) + Name(J.Id) + TEXT(" descendants. Filtering includes collapsed joints.")))
						.OnClicked_Lambda([C=C,FoldKey,bCollapsed]
						{
							C->InspectorSections.Add(FoldKey,!bCollapsed);
							C->Rebuild();
							return FReply::Handled();
						})[Icon(bCollapsed ? "right" : "bone",bSelected ? Mint : White,13)];
				}
				const float Weight = M->Weights.FindRef(J.Id);
				auto Commit = [C=C,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program),Key=Id,Bone=J.Id,Weight](float New)
				{
					SetJointWeight(C,Owner.Get(),Key,Bone,Weight,New);
				};
				auto Paint = SNew(SLayerWeight,Weight,Mint,MoveTemp(Commit));
				Paint->SetToolTipText(FText::FromString(TEXT("Click to inspect ") + Name(J.Id) + TEXT(". Drag to paint its weight.")));
				auto Contribution = Live([C=C,Key=Id,I,Weight]() -> FString
				{
					if (Weight <= 0.f) return TEXT("Base");
					return C->bValid ? ActiveMaskLayers(*C->Preview,Key,I) : FString(TEXT("Uncompiled"));
				},White);
				Contribution->SetToolTipText(FText::FromString(Owners.IsEmpty() ? TEXT("No enabled layer references this mask.") :
					TEXT("Active contributors are shown. Enabled layers using this mask · ") + Owners));
				FWidget Contributors = Contribution;
				if (!Owners.IsEmpty() && Weight > 0.f)
					Contributors = SNew(SComboButton).ButtonStyle(FCoreStyle::Get(),"NoBorder").HasDownArrow(false).HAlign(HAlign_Left).ContentPadding(0)
						.ToolTipText(FText::FromString(TEXT("Inspect a layer using this mask · ") + Owners))
						.OnGetMenuContent_Lambda([C=C,Key=Id,Weight,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program)]
						{
							FMenuBuilder Menu(true,nullptr);
							if (Owner.IsValid())
								for (const auto& Layer : Owner->Layers)
								{
									if (Layer.Mask != Key) continue;
									const FString Text = Name(Layer.Id) + TEXT(" · ") + (Layer.bMuted ? FString(TEXT("Muted")) : Percent(Layer.Weight) + TEXT(" × ") + Percent(Weight));
									Menu.AddMenuEntry(FText::FromString(Text),FText::FromString(TEXT("Open layer · authored layer weight × joint weight")),FSlateIcon(),
										FUIAction(FExecuteAction::CreateLambda([C,Target=Layer.Id]{ C->Navigate("layers"); C->Select("Layers",Target); })));
								}
							return Menu.MakeWidget();
						}).ButtonContent()[Contribution];
				const FString ParentLabel = Rig->Joints.IsValidIndex(J.Parent) ? TEXT(" · Parent ") + Name(Rig->Joints[J.Parent].Id) : FString();
				Row(J.Id,{SNew(SBox).Padding(FMargin(FMath::Min(Depth[I],12)*7,0,0,0))[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)[BoneIcon]
					+ SHorizontalBox::Slot().FillWidth(1)[Label(Name(J.Id),12,bSelected ? Mint : White)]],
					SNew(SBox).HAlign(HAlign_Left)[SNew(SBox).WidthOverride(70)[Paint]],Contributors},ParentLabel,I,NAME_None,false,bHidden);
			}
		}

		void Timeline()
		{
			Title = TEXT("Action timeline"); Noun = TEXT("cue");
			Header({TEXT("Local cue"), TEXT("Time · ms"), TEXT("Result")}, {1.03f,.97f,1.1f});
			const auto TableParent = Body;
			Body = SNew(SVerticalBox);
			const int32 SelectedIndex = Program->Cues.IndexOfByPredicate([this](const auto& Cue){ return Cue.Id == Id; });
			for (const auto& Cue : Program->Cues)
			{
				FString Range = Ms(Cue.Time);
				if (Cue.bWindow) Range += TEXT(" – ") + Ms(Cue.End);
				const FString Kind = Cue.bWindow ? TEXT("Window") : Cue.Trigger.IsNone() ? TEXT("Marker") : TEXT("Trigger");
				const auto Actual = [P=P,Key=Cue.Id,State=Cue.State]() -> FString
				{
					const auto* Runtime = Playback(*P);
					if (!Runtime) return TEXT("No sample");
					if (Runtime->Windows.Contains(Key)) return TEXT("Open");
					for (int32 I = Runtime->Events.Num() - 1; I >= 0; --I)
					{
						const auto& E = Runtime->Events[I];
						if (E.Id == Key && E.State == State) return E.Kind == EEAnimBoundary::Close ? TEXT("Closed") : TEXT("Fired");
					}
					return TEXT("Pending");
				};
				FWidget Result = Badge(TEXT("Disabled"),Gold);
				if (Cue.bEnabled)
				{
					Result = Live([C=C,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program),Key=Cue.Id,Actual]() -> FString
					{
						const auto* Active = Playback(*C->Preview);
						const auto* Item = Owner.IsValid() && C->Program == Owner.Get() ? Find(Owner->Cues,Key) : nullptr;
						if (!Active || !Item || !C->bValid || Item->bWindow || Item->Trigger.IsNone()) return Actual();
						return CueRoute(*Owner.Get(),*Item,Active->Inputs);
					},White);
					Result->SetToolTipText(TAttribute<FText>::CreateLambda([Actual]
					{
						return FText::FromString(TEXT("Playback · ") + Actual() + TEXT("\nArrows predict routes from the cue state and parallel group entries with current inputs. Active tracks and queued claims can change the result."));
					}));
				}
				Row(Cue.Id,{Value(Name(Cue.Id),Kind,Cue.Id == Id ? Mint : White),FixedWidth(Range),Result},
					Name(Cue.Trigger) + TEXT(" · ") + Name(Cue.State) + TEXT(" · ") + Name(Cue.Claim) + TEXT(" · ") + Kind);
			}
			FinishTable(TableParent,"time-cues",SelectedIndex,5.f);
			const auto LastTrigger = [P=P]()->FName
			{
				for (int32 I=P->Commands.Num()-1; I>=0; --I)
					if (!P->Commands[I].Value.IsSet() && P->Commands[I].At <= P->Seconds) return P->Commands[I].Name;
				return NAME_None;
			};
			static const FSlateRoundedBoxBrush Pill(FLinearColor::White,4.f);
			Add(Line(Label(TEXT("Inject at playhead"),12,Sub),SNew(SBorder).Padding(FMargin(6,2)).BorderImage(&Pill)
				.BorderBackgroundColor(Ink(0x272a2e))[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Ink(Sub))
					.Text_Lambda([P=P,LastTrigger]{ return FText::FromString(P->Pinned.IsSet() ? FString(TEXT("Pinned")) : LastTrigger().ToString()); })]));
			auto Choices = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(8,6));
			Choices->SetEnabled(!P->Pinned.IsSet() && C->bValid);
			Choices->AddSlot()[Tool(TEXT("None"),"close",[P=P,C=C]
			{
				if (P->Pinned.IsSet()) return;
				if (P->Commands.RemoveAll([](const auto& Command){ return !Command.Value.IsSet(); }))
				{
					P->Scrub(P->Seconds);
					C->Rebuild();
				}
			},LastTrigger().IsNone() ? 2 : 3,TEXT("Remove injected triggers from the preview. Face and numeric inputs are preserved."),28.f)];
			TSet<FName> Shown;
			for (const auto& R : Program->Rules)
			{
				if (R.Trigger.IsNone() || Shown.Contains(R.Trigger)) continue;
				Shown.Add(R.Trigger);
				Choices->AddSlot()[Tool(Name(R.Trigger), "bolt", [P=P,C=C,Trigger=R.Trigger]{ P->Issue(Trigger); C->Rebuild(); }, LastTrigger() == R.Trigger ? 2 : 3,FString(),28.f)];
			}
			Add(Choices, FMargin(14));
			if (!P->Pinned.IsSet() && !P->Commands.IsEmpty())
				Add(Line(Live([P=P]{ return P->Player.Explanation; }),Tool(TEXT("Reset inputs"),"undo",[P=P,C=C]{ P->ResetCommands(); C->Rebuild(); },0,TEXT("Clear all preview input and return to the start."))));
			if (auto* Cue = Find(Program->Cues, Id))
			{
				auto* State = Find(Program->States, Cue->State);
				const auto* Take = State && Program->Bank ? Program->Bank->FindTake(State->Clip) : nullptr;
				if (Take)
				{
					for (const auto& M : Take->Markers)
						Add(Line(SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,7,0)[Icon("lock",Sub,13)]
							+ SHorizontalBox::Slot().FillWidth(1)[Label(TEXT("Source marker · ") + Name(M.Id) + TEXT(" · ") + Ms(M.Time) + TEXT(" ms"))],
							Tool(TEXT("Open in bank"),"bank",[C=C,Clip=Take->Id,Event=M.Id,Owner=TWeakObjectPtr<UEAnimMotionBank>(C->Bank)]
							{
								if (!Owner.IsValid() || C->Bank != Owner.Get()) return;
								const auto* Anim = Owner->FindTake(Clip);
								const auto* Marker = Anim ? Anim->Markers.FindByPredicate([Event](const auto& Item){ return Item.Id == Event; }) : nullptr;
								if (!Marker) return;
								const double At = Marker->Time;
								C->TakeMarkers.Add(Clip,Event);
								C->Navigate("bank");
								C->Select("Takes",Clip);
								SeekBank(*C,Owner.Get(),Clip,At);
							},0,TEXT("Open this source marker in the motion bank"),23.f)));
				}
			}
			Add(Note(TEXT("Triggers request transitions by name. Edit cue times on the timeline or in Details. Source markers belong to the motion bank.")), FMargin(14));
		}

		void Contacts()
		{
			Title = TEXT("IK & warping"); Noun = TEXT("constraint");
			auto* Contact = Find(Program->Constraints, Id);
			if (Contact && Rig)
			{
				const int32 Joint = Rig->FindJoint(Contact->Joint);
				const int32 Driver = Rig->FindJoint(Contact->Driver);
				if (C->bValid && P->Pose.IsValidIndex(Joint) && !P->Pinned.IsSet())
				{
					const auto Frame = MakeShared<FTransform>(P->Pose.IsValidIndex(Driver) ? P->Pose[Driver] : FTransform::Identity);
					auto Plot = SNew(SRecordPlot);
					Plot->Height = 240;
					const FVector Goal = Frame->TransformPosition(Contact->Target);
					const int32 Axis = C->bVerticalConstraint ? 2 : 1;
					Plot->bSideView = Axis == 2;
					// Both projections share a horizontal +X axis. The sampler's top-view
					// coordinates are (-Y,-X), so rotate only the displayed paths into (X,-Y).
					auto Project = [Axis](const FVector& V){ return FVector2D(V.X,-V[Axis]); };
					SampleWarp(*P,Id,Plot->bSideView,Plot->Curves);
					if (!Plot->bSideView)
						for (auto& Path : Plot->Curves)
							for (auto& Point : Path) Point = FVector2D(-Point.Y,Point.X);
					const FVector2D Current = Project(P->Pose[Joint].GetLocation());
					if (Plot->Curves.IsValidIndex(1) && !Plot->Curves[1].IsEmpty())
					{
						// Display displacement from the unmodified pose at the start of the warp window.
						Plot->Points.Add(Plot->Curves[1][0]);
						Plot->Solved = Current;
						Plot->AcceptedPoint = [P=P,Joint,Project]() -> TOptional<FVector2D>
						{
							if (!P->Pose.IsValidIndex(Joint)) return {};
							return Project(P->Pose[Joint].GetLocation());
						};
					}
					else Plot->Points.Add(Current);
					Plot->Handle = Plot->Points.Add(Project(Goal));
					if (Driver != INDEX_NONE)
					{
						// Follow the animated driver until capture begins, then retain the
						// same local frame until release to avoid drift while dragging.
						Plot->RequestedPoint = [P=P,Driver,Frame,Project,Local=Contact->Target]
						{
							if (P->Pose.IsValidIndex(Driver)) *Frame = P->Pose[Driver];
							return Project(Frame->TransformPosition(Local));
						};
					}
					Plot->Commit = [C=C,Id=Id,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program),Frame,Axis,Before=Contact->Target,Space=Contact->Driver](FVector2D Target)
					{
						if (!Owner.IsValid() || C->Program != Owner.Get() || C->Id != Id || C->Screen != "ik" || C->Preview->Pinned.IsSet()) return;
						const auto* Original = Find(Owner->Constraints,Id);
						if (!Original || Original->Target != Before || Original->Driver != Space || Target.ContainsNaN()) return;
						auto Requested = Frame->TransformPosition(Before);
						Requested.X = Target.X;
						Requested[Axis] = -Target.Y;
						Change(C, TEXT("Move IK target"), [Id, Frame, Requested](auto& Asset)
						{
							if (auto* Constraint = Find(Asset.Constraints, Id))
								Constraint->Target = Frame->InverseTransformPosition(Requested);
						});
					};
					const bool bProbing = P->ProbeId == Id && !P->Requested.IsEmpty();
					Action(bProbing ? TEXT("Clear test") : TEXT("Test obstruction"), [C = C, P = P, Id = Id, bProbing]
					{
						if (bProbing)
						{
							P->Requested.Reset();
							P->Accepted.Reset();
							P->ProbeId = NAME_None;
							++P->Serial;
						}
						else P->Probe(Id,true);
						C->Rebuild();
					}, "move");
					// The component origin is rarely a useful goal. Return to the saved one, or to the joint itself.
					FVector Rest = Contact->Target;
					const auto* Saved = Cast<UEAnimMotionProgram>(C->Baseline ? C->Baseline(Program) : nullptr);
					const auto* Original = Saved ? Saved->Constraints.FindByPredicate([this](const auto& Row){ return Row.Id == Id; }) : nullptr;
					if (Original) Rest = Original->Target;
					else Rest = Frame->InverseTransformPosition(P->Pose[Joint].GetLocation());
					Action(TEXT("Reset target"), [C = C, Id = Id, Rest]
					{
						const auto* Current = C->Program ? Find(C->Program->Constraints, Id) : nullptr;
						if (!Current || Current->Target.Equals(Rest))
						{
							C->Status = TEXT("The target already matches the saved position.");
							return;
						}
						Change(C, TEXT("Reset IK target"), [Id, Rest](auto& Asset)
						{
							if (auto* Constraint = Find(Asset.Constraints, Id)) Constraint->Target = Rest;
						});
					}, "fit");
					Plot->SetToolTipText(FText::FromString(Axis == 2 ? TEXT("Drag right to increase X or up to increase Z. Y is preserved.") : TEXT("Drag right to increase X or up to increase Y. Z is preserved.")));
					Add(Box(0x191c21, Plot));
					auto Legend = SNew(SHorizontalBox);
					auto Key = [Legend](const TCHAR* Caption,uint32 Color,bool bDotted)
					{
						auto Stroke = SNew(SHorizontalBox);
						const int32 Segments = bDotted ? 2 : 1;
						for (int32 I=0; I<Segments; ++I)
							Stroke->AddSlot().AutoWidth().Padding(0,0,2,0)
								[SNew(SBox).WidthOverride(bDotted ? 5 : 12).HeightOverride(1)[Box(Color,SNew(SSpacer))]];
						Legend->AddSlot().AutoWidth().VAlign(VAlign_Center)[Stroke];
						Legend->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(2,0,8,0)[Label(Caption,12,Color)];
					};
					Key(TEXT("Requested"),Gold,true);
					Key(TEXT("Accepted"),Mint,false);
					Key(TEXT("Source"),Sub,true);
					Add(Line(Legend,SNew(SButton).ButtonStyle(FCoreStyle::Get(),"NoBorder").ContentPadding(0)
						.ToolTipText(FText::FromString(TEXT("Switch between top and side views")))
						.OnClicked_Lambda([C=C]
						{
							C->bVerticalConstraint = !C->bVerticalConstraint;
							C->Rebuild();
							return FReply::Handled();
						})[Label(Axis == 1 ? TEXT("X / Y") : TEXT("X / Z"),11,Sub)]));
					auto Within = [P=P,Id=Id,Joint]
					{
						const auto* K = P->Program ? Find(P->Program->Constraints,Id) : nullptr;
						return K && P->Pose.IsValidIndex(Joint) &&
							FVector::Distance(P->Pose[Joint].GetLocation(),P->Goal(*K)) <= K->MaxDistance;
					};
					static const FSlateRoundedBoxBrush Pill(FLinearColor::White,4.f);
					Add(Line(SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[SNew(SBorder).Padding(FMargin(6,2)).BorderImage(&Pill).BorderBackgroundColor(Ink(0x272a2e))
								[SNew(STextBlock).Font(Font(11))
									.Text_Lambda([Within]{ return FText::FromString(Within() ? TEXT("Within reach") : TEXT("Miss route")); })
									.ColorAndOpacity_Lambda([Within]{ return FSlateColor(Ink(Within() ? Mint : Rose)); })]]
						+ SHorizontalBox::Slot().AutoWidth().Padding(8,0,0,0).VAlign(VAlign_Center)[Live([P=P,Id=Id,Joint]
					{
						auto* K = P->Program ? Find(P->Program->Constraints,Id) : nullptr;
						if (!K || !P->Pose.IsValidIndex(Joint)) return FString(TEXT("—"));
						const double Error = FVector::Distance(P->Pose[Joint].GetLocation(), P->Goal(*K));
						return FString::Printf(TEXT("Residual %.1f cm"), Error);
					},Sub)], Label(FString::Printf(TEXT("Limit %.3g cm"), Contact->MaxDistance),12,Sub)));
				}
				else Add(Note(TEXT("Compile a valid local pose to drag the target.")), FMargin(14));
				if (P->ProbeId == Id && !P->Requested.IsEmpty()) Add(Note(P->Report), FMargin(14));
			}
			else if (Rig && C->bValid && !P->Pose.IsEmpty() && P->Pose.Num() == Rig->Joints.Num())
			{
				// A real projected pose makes joint selection possible before any solver is authored.
				auto Plot = SNew(SRecordPlot);
				Plot->Height = 240;
				FBox Bounds(ForceInit);
				for (const auto& Bone : P->Pose) Bounds += Bone.GetLocation();
				const int32 Horizontal = Bounds.GetSize().X >= Bounds.GetSize().Y ? 0 : 1;
				const int32 Selected = FMath::Clamp(C->Joint,0,Rig->Joints.Num()-1);
				for (int32 I=0; I<P->Pose.Num(); ++I)
				{
					auto Position = P->Pose[I].GetLocation();
					Plot->Points.Emplace(Position[Horizontal],-Position.Z);
					if (Rig->Joints.IsValidIndex(Rig->Joints[I].Parent)) Plot->Edges.Emplace(Rig->Joints[I].Parent,I);
				}
				Plot->Anchors.Add(Selected);
				Plot->Toggle = [C=C](int32 Index){ C->Joint = C->Preview->InspectJoint = Index; C->Rebuild(); };
				Add(Box(0x191c21,Plot));
				Add(Line(Label(TEXT("Source pose · select a joint"),12,Sub),Label(Name(Rig->Joints[Selected].Id),12,Gold)));
				Add(Line(Label(P->Pose[Selected].GetLocation().ToCompactString() + TEXT(" cm")),Tool(TEXT("Inspect joint"),"bone",
					[C=C,Key=Rig->Joints[Selected].Id]{ C->Navigate("rig"); C->Select("Joints",Key); },3)));
			}
			Header({TEXT("Constraint"), TEXT("Joint / driver"), TEXT("Limit")}, {1.34f, 1.25f, .71f});
			for (const auto& K : Program->Constraints)
				Row(K.Id, {Label(Name(K.Id),12,K.Id == Id ? Mint : White), Value(Name(K.Joint), K.Driver.IsNone() ? K.bPlant ? FString(TEXT("Plant anchor")) : FString(TEXT("Component space")) : Name(K.Driver)), Label(FString::Printf(TEXT("%.3g cm"), K.MaxDistance))},
					Name(K.Joint) + TEXT(" ") + Name(K.Driver));
		}

		void Scene()
		{
			Title = TEXT("Context scenes"); Noun = TEXT("role");
			const auto* Giver = Program->Roles.FindByPredicate([P=P](const auto& Role){ return Role.bRequired || !P->Omitted.Contains(Role.Id); });
			const double Handoff = Giver ? Giver->Beat : 0.;
			auto Seek = [P=P](double At){ if (!P->Pinned.IsSet()) { P->bShowRoles = true; P->Scrub(At); } };
			if (auto* Role = Find(Program->Roles,Id))
			{
				if (Giver) Action(TEXT("Go to beat"), [Seek,Handoff]{ Seek(Handoff); }, "flag");
				if (!Role->bRequired)
					Action(P->Omitted.Contains(Id) ? TEXT("Admit") : TEXT("Omit"), [C=C,P=P,Id=Id]
					{
						if (!P->Omitted.Remove(Id)) P->Omitted.Add(Id);
						// The shared clock ends with the last admitted take.
						C->Select(C->List,Id);
					});
			}
			// A shared marker occurs once on the scene clock. Project each role's other
			// baked markers through the inverse of FEAnimScene::SourceSeconds.
			struct FPhase { double Begin, End; FString Name; };
			TArray<FPhase> Phases;
			TArray<TPair<double,FString>> Stops;
			auto Mark = [&Stops](double At,FString Text)
			{
				if (!FMath::IsFinite(At) || At < 0.) return;
				if (!Stops.ContainsByPredicate([At,&Text](const auto& Step){ return FMath::IsNearlyEqual(Step.Key,At,1.e-6) && Step.Value == Text; }))
					Stops.Emplace(At,MoveTemp(Text));
			};
			Mark(0.,TEXT("Start"));
			for (const auto& Role : Program->Roles)
			{
				if (!Role.bRequired && P->Omitted.Contains(Role.Id)) continue;
				const auto* State = Find(Program->States,Role.State);
				const auto* Take = State && C->Bank ? C->Bank->FindTake(State->Clip) : nullptr;
				if (!Take) continue;
				for (const auto& Marker : Take->Markers)
				{
					if (Marker.Id == Role.Marker) continue;
					const double At = SceneMarkerTime(Marker.Time,Role.Beat,Take->Duration,Handoff,P->Span);
					Mark(At,Name(Marker.Id));
					if (&Role == Giver && Marker.Kind == EEAnimMarkerKind::Event && Marker.End > Marker.Time && At >= 0.)
					{
						const double Until = SceneMarkerTime(Marker.End,Role.Beat,Take->Duration,Handoff,P->Span);
						if (Until > At) Phases.Add(FPhase{At,Until,Name(Marker.Id)});
					}
					if (Marker.End > Marker.Time)
						Mark(SceneMarkerTime(Marker.End,Role.Beat,Take->Duration,Handoff,P->Span),Name(Marker.Id) + TEXT(" end"));
				}
			}
			if (Giver && Handoff > 0.) Mark(Handoff,Giver->Marker.IsNone() ? FString(TEXT("Handoff")) : Name(Giver->Marker));
			if (Giver && P->Span > Handoff) Mark(P->Span,TEXT("End"));
			Stops.StableSort([](const auto& A,const auto& B){ return A.Key < B.Key; });
			Phases.StableSort([](const auto& A,const auto& B){ return A.Begin < B.Begin; });
			// Keep all contacts, interval ends and per-role keys accessible without
			// pushing the role table out of view when a take has many markers.
			auto Markers = SNew(SComboButton).ButtonStyle(ButtonStyle(0)).ContentPadding(FMargin(5,1))
				.IsEnabled(!P->Pinned.IsSet()).ToolTipText(FText::FromString(TEXT("Seek to any marker on the scene clock")))
				.OnGetMenuContent_Lambda([Seek,Stops]
				{
					FMenuBuilder Menu(true,nullptr);
					for (const auto& Step : Stops)
						Menu.AddMenuEntry(FText::FromString(Step.Value + TEXT(" · ") + Ms(Step.Key) + TEXT(" ms")),
							FText::GetEmpty(),FSlateIcon(),FUIAction(FExecuteAction::CreateLambda([Seek,At=Step.Key]{ Seek(At); })));
					return Menu.MakeWidget();
				})
				.ButtonContent()[Label(Program->GetName(),12,Sub)];
			Add(Line(SNew(STextBlock).Font(Font(12,true)).ColorAndOpacity(Ink(White))
				.Text_Lambda([P=P,Stops,Phases,Handoff]
				{
					FString Current;
					const auto End = P->SceneEnd(Handoff);
					if (End && *End <= P->Seconds) return FText::FromString(TEXT("Cancelled · ") + Ms(*End) + TEXT(" ms"));
					for (const auto& Step : Stops) { if (Step.Key > P->Seconds) break; Current = Step.Value; }
					for (const auto& Phase : Phases)
						if (Phase.Begin <= P->Seconds && P->Seconds < Phase.End) Current = Phase.Name;
					return FText::FromString(Current + TEXT(" · ") + Ms(P->Seconds) + TEXT(" ms"));
				}),Markers));
			auto Beats = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6,4));
			Beats->SetEnabled(!P->Pinned.IsSet());
			const int32 Count = FMath::Min(4,Phases.IsEmpty() ? Stops.Num() : Phases.Num());
			for (int32 I=0; I<Count; ++I)
			{
				const double Time = Phases.IsEmpty() ? Stops[I].Key : Phases[I].Begin;
				const auto& Caption = Phases.IsEmpty() ? Stops[I].Value : Phases[I].Name;
				if (I) Beats->AddSlot().VAlign(VAlign_Center)[Icon("right",Sub,12)];
				Beats->AddSlot()[Tool(Caption,NAME_None,[Seek,Time]{ Seek(Time); },3,Ms(Time) + TEXT(" ms on the scene clock"))];
			}
			Add(Beats,FMargin(14,14));
			Header({TEXT("Role"),TEXT("Binding / socket"),TEXT("Claim")},{1.02f,1.22f,.91f});
			for (const auto& Role : Program->Roles)
			{
				const bool bOmitted = P->Omitted.Contains(Role.Id) && !Role.bRequired;
				const bool bSelected = Role.Id == Id;
				const FName* Offered = P->OfferedVariants.Find(Role.Id);
				const FName Variant = Offered ? *Offered : Role.Variant;
				const FString Binding = !Variant.IsNone() ? Name(Variant) : Rig ? Rig->GetName() : Name(Role.State);
				auto Caption = SNew(SHorizontalBox);
				if (Role.bRequired) Caption->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,7,0)[Icon("lock",Sub,13)];
				Caption->AddSlot().FillWidth(1).VAlign(VAlign_Center)[Label(Name(Role.Id),12,bSelected ? Mint : bOmitted ? Sub : White)];
				Row(Role.Id,{Caption,Value(Binding,Name(Role.Socket)),Label(bOmitted ? FString(TEXT("Omitted")) : Name(Role.Claim))},
					Binding + TEXT(" · ") + Name(Role.Socket) + TEXT(" · ") + Name(Role.Claim) +
					(Role.bRequired ? TEXT(" · Required") : TEXT(" · Optional")) + TEXT(" · ") + Name(Role.State) + TEXT(" · ") + Ms(Role.Beat) + TEXT(" ms local"));
			}
			Add(Line(Label(TEXT("Current owner"),12,Sub), Live([P = P]{ return Name(P->SceneOwner); })));
			Add(Line(Label(TEXT("Admitted roles"),12,Sub), Live([P = P]{ return FString::FromInt(P->Participants.Num()); })));
			if (Giver)
				Add(Line(Label(TEXT("Committed transfers"),12,Sub),Live([P=P,Key=Giver->Id]() -> FString
				{
					if (P->SceneOwner.IsNone() || P->Participants.IsEmpty()) return TEXT("—");
					return P->SceneOwner != Key ? TEXT("1") : TEXT("0");
				},White)));
			Add(SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Ink(Sub)).AutoWrapText(true)
				.Text_Lambda([P = P]{ return FText::FromString(P->bShowRoles ? P->Report : FString()); }), FMargin(14));
		}

		void Physics()
		{
			Title = TEXT("Ragdoll & recovery"); Noun = TEXT("body");
			auto Feedback = MakeShared<FString>();
			// The readout prefers the recorded sequence, and seeking rebuilds this screen. The footer keeps the message.
			const auto Tell = [C = C, Feedback](const FString& Message){ *Feedback = C->Status = Message; };

			// Marker inspection is also available before the first body is bound.
			auto SeekImpact = [C = C, P = P, Tell]
			{
				if (P->HasImpactSequence() && C->UpdateImpact) { C->bSequence = false; C->UpdateImpact(); }
				FEAnimPlayback Probe;
				if (P->Pinned.IsSet() || !C->bValid || !P->Program ||
					!Probe.Bind(P->Program.Get()).bSuccess || !Probe.Start(P->Program->Entry))
				{
					Tell(TEXT("Compile and unpin to inspect a marker."));
					return;
				}
				int32 Next = 0;
				double At = 0;
				P->ReplayStep(Probe, Next, 0, 0);
				for (int32 Step = 0; Step < 2048; ++Step)
				{
					if (const auto* Event = Probe.Events.FindByPredicate([](const auto& E){ return E.Id == "Impact" || E.Id == "Hit"; }))
					{
						P->Scrub(At);
						Tell(Name(Event->Id) + TEXT(" · ") + Ms(At) + TEXT(" ms"));
						return;
					}
					if (At >= P->Span) break;
					const double Wake = Probe.NextWake();
					double To = FMath::Min(P->Span, At + (Wake > 1.e-7 ? Wake : 1./120.));
					if (P->Commands.IsValidIndex(Next)) To = FMath::Min(To,P->Commands[Next].At);
					Probe.Events.Reset();
					P->ReplayStep(Probe, Next, At, To);
					At = To;
				}
				Tell(TEXT("No hit marker · Pin PIE for an impulse."));
			};
			auto ApplyImpact = [C = C, Id = Id, Feedback, SeekImpact]
			{
				if (!C->Preview->Pinned.IsSet())
				{
					if (!C->Program || C->Program->Bodies.IsEmpty()) { SeekImpact(); C->Status=*Feedback; return; }
					if (!C->bValid) { C->Status=TEXT("Fix the program before previewing physics"); return; }
					if (C->Preview->HasImpactSequence())
					{
						if (C->UpdateImpact) C->UpdateImpact();
						if (!C->Preview->HasImpactSequence()) return;
						C->Preview->Scrub(C->Preview->ImpactSequence->Hit);
						C->Preview->bPlaying = true;
						C->Status = TEXT("Replaying the local Chaos impact");
						return;
					}
					C->Preview->StartImpact(Id,C->ImpactStrength,C->bFullTakeover);
					C->Status=C->Preview->Status;
					return;
				}
				auto* PhysicsComponent = PinnedPhysics(*C);
				FEAnimFallState State;
				const auto* BodyPose = PhysicsComponent && PhysicsComponent->Capture(State) ? State.Bodies.Find(Id) : nullptr;
				if (!BodyPose) *Feedback = TEXT("Waiting for physical takeover.");
				else if (State.LastImpact == MAX_int64 || !PhysicsComponent->Impact(State.LastImpact + 1, Id,
					FVector(C->ImpactStrength * 100., 0, 0), BodyPose->World.GetLocation()))
					*Feedback = TEXT("Impact rejected · Select a dynamic body.");
				else *Feedback = FString::Printf(TEXT("%s · %.1f N·s"), *Name(Id), C->ImpactStrength);
				C->Status = *Feedback;
			};
			Actions->AddSlot().AutoWidth().Padding(2,0)[Tool(TEXT("Impact"),"bolt",ApplyImpact,0,
				P->Pinned.IsSet() ? TEXT("Apply a world +X impulse to the selected simulated body.") :
					Program->Bodies.IsEmpty() ? TEXT("Seek the first Impact or Hit marker. Fit bodies for local impulses.") :
					P->HasImpactSequence() ? TEXT("Replay the measured hit and capsule sweep on the timeline.") :
					TEXT("Apply a local +X impulse. A partial root hit is passed to its first child. Scrub to reset."))];

			const auto Fitted = Rig && Program->Bodies.IsEmpty() ? FitBodies(*Rig) : TArray<FEAnimBody>();
			const bool bFit = !Fitted.IsEmpty();
			const auto& Rows = bFit ? Fitted : Program->Bodies;
			if (bFit)
			{
				Actions->AddSlot().AutoWidth()[Tool(TEXT("Fit bodies"),"plus",[C=C]
				{
					if (!C->Program || !C->Program->Bodies.IsEmpty() || !C->Rig) return;
					auto NewBodies=FitBodies(*C->Rig);
					if (NewBodies.IsEmpty()) return;
					Change(C,TEXT("Fit collision boxes to the rest pose"),[&NewBodies](UEAnimMotionProgram& Asset)
					{
						Asset.Bodies=MoveTemp(NewBodies);
					});
				},3,TEXT("Create the proposed boxes from the longest rest segment at each joint. Review mass, pivot and extents before saving."))];
			}
			Header({bFit ? TEXT("Proposed body") : TEXT("Body"), TEXT("Shape"), TEXT("Limit")}, {1.45f,.99f,.70f});
			// Keep the route directly below a scrollable body table for larger
			// rigs. Reuse the stock row selection, filter and edit callbacks.
			auto BodyRows = SNew(SVerticalBox);
			int32 Selected = INDEX_NONE;
			{
				TGuardValue<TSharedRef<SVerticalBox>> Table(Body,BodyRows);
				for (int32 Index = 0; Index < Rows.Num(); ++Index)
				{
					const auto& B = Rows[Index];
					const int32 Joint = bFit ? Rig->FindJoint(B.Joint) : INDEX_NONE;
					const bool bSelected = bFit ? Joint==C->Joint : B.Id==Id;
					if (bSelected) Selected = Index;
					const FString Shape = ShapeName(B.Shape);
					const FString TitleText = FName::NameToDisplayString(Name(B.Id),false)
						.Replace(TEXT("Upperarm "),TEXT("Upper arm ")).Replace(TEXT("Lowerarm "),TEXT("Lower arm "))
						.Replace(TEXT("Upper Arm "),TEXT("Upper arm ")).Replace(TEXT("Lower Arm "),TEXT("Lower arm "));
					auto Caption = SNew(SHorizontalBox);
					if (B.bRoot) Caption->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,7,0)
						[Icon("lock",Sub,13)];
					Caption->AddSlot().FillWidth(1).VAlign(VAlign_Center)[Label(TitleText,12,bSelected ? Mint : White)];
					auto BodyCell = SNew(SBox).MinDesiredHeight(35).VAlign(VAlign_Center)
						[SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()[Caption]
							+ SVerticalBox::Slot().AutoHeight().Padding(0,2,0,0)[Label(Name(B.Joint),11,Sub)]];
					const FString Limit = B.bRoot ? TEXT("Root") : FString::Printf(TEXT("%.3g°"),B.LimitDegrees);
					Row(B.Id,{BodyCell,Label(Shape),Label(Limit)},
						TitleText + TEXT(" · ") + Name(B.Joint) + TEXT(" · ") + Shape + TEXT(" · ") + ShapeSize(B) + TEXT(" · ") +
						(B.bRoot ? FString(TEXT("Root · no parent constraint")) : Name(B.Parent) + TEXT(" · ") + Limit),Joint);
				}
			}
			if (Rows.Num() > 6)
			{
				const float Saved = C->RecordScroll.FindRef("physics.Bodies");
				const float Offset = Selected >= 0 && Filter->IsEmpty() ?
					FMath::Clamp(Saved,FMath::Max(0,Selected-5)*56.f,Selected*56.f) : Saved;
				auto Scroll = ScrollPanel(BodyRows,Offset,[Context=C](float Value){ Context->RecordScroll.Add("physics.Bodies",Value); });
				Add(SNew(SBox).MaxDesiredHeight(336)[Scroll]);
			}
			else Add(BodyRows);

			Subhead(TEXT("Recovery route"));
			const auto StageButton = [P=P](int32 Stage)
			{
				const auto Blocked = [P]{ return P->HasImpactSequence() ? P->ImpactSequence->bBlocked : P->RecoveryBlocked(); };
				const auto Caption = [Stage,Blocked]() -> FString
				{
					if (Stage == 0) return TEXT("Hit");
					if (Stage == 1) return TEXT("Simulate");
					return Blocked() ? TEXT("Blocked") : TEXT("Get up");
				};
				static const FSlateRoundedBoxBrush Pill(FLinearColor::White,4.f);
				return SNew(SButton).ButtonStyle(FCoreStyle::Get(),"NoBorder").ContentPadding(0)
					.Cursor_Lambda([P]{ return TOptional<EMouseCursor::Type>(P->HasImpactSequence() ? EMouseCursor::Hand : EMouseCursor::Default); })
					.ToolTipText_Lambda([P,Stage,Caption]
					{
						const auto At = RecoveryTime(*P,Stage);
						return FText::FromString(At.IsSet() ? Caption() + TEXT(" · Seek to ") + Ms(At.GetValue()) + TEXT(" ms") :
							TEXT("Preview a local impact to seek through the recovery route."));
					})
					.OnClicked_Lambda([P,Stage]
					{
						const auto At = RecoveryTime(*P,Stage);
						if (At.IsSet()) P->Scrub(At.GetValue());
						return FReply::Handled();
					})
					[SNew(SBorder).Padding(FMargin(6,2)).BorderImage(&Pill).BorderBackgroundColor(Ink(0x272a2e))
						[SNew(STextBlock).Font(Font(11)).Text_Lambda([Caption]{ return FText::FromString(Caption()); })
							.ColorAndOpacity_Lambda([Stage,Blocked]{ return FSlateColor(Ink(Stage == 2 && Blocked() ? Rose : Mint)); })]];
			};
			auto Route = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[StageButton(0)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(7,0)[Icon("right",Sub,13)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[StageButton(1)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(7,0)[Icon("right",Sub,13)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[StageButton(2)];
			Add(Line(Route,Live([C = C, Feedback]() -> FString
			{
				if (C->Preview->LocalPhysics()) return C->Preview->Status;
				if (C->Preview->HasImpactSequence())
				{
					const auto& Seq = *C->Preview->ImpactSequence;
					const double At = C->Preview->Seconds;
					if (At < Seq.Hit) return TEXT("Rest pose");
					if (At < Seq.Sweep) return TEXT("Simulating");
					return Seq.bBlocked ? TEXT("Blocked") : At < Seq.End ? TEXT("Blending") : TEXT("Recovered");
				}
				if (!Feedback->IsEmpty()) return *Feedback;
				auto* PhysicsComponent = PinnedPhysics(*C);
				if (!PhysicsComponent) return C->Preview->Pinned.IsSet() ? TEXT("No physics component") : TEXT("");
				if (PhysicsComponent->IsRecovering()) return TEXT("Recovering");
				return PhysicsComponent->OwnsRoot() ? TEXT("Root · body") : TEXT("Root · mover");
			})));

			auto Pin = Tool(P->Pinned.IsSet() ? TEXT("Unpin PIE") : TEXT("Pin PIE"),"lock",[C = C, P = P, Tell]
			{
				if (P->Pinned.IsSet()) { P->Unpin(); P->Scrub(P->Seconds); }
				else
				{
					P->PinNext();
					const auto First = P->Pinned;
					while (P->Pinned.IsSet() && !PinnedPhysics(*C))
					{
						P->PinNext();
						if (P->Pinned == First) { P->Unpin(); break; }
					}
					if (!PinnedPhysics(*C))
					{
						Tell(TEXT("No matching PIE physics component."));
						return;
					}
				}
				C->Rebuild();
			},3,TEXT("Inspect a PIE actor with this program and an Extended Animation physics component."));
			Add(Line(Pin,Tool(TEXT("Find hit marker"),"time",SeekImpact,0,TEXT("Seek the first Impact or Hit event in this program."))));
		}

		static float FaceValue(const FEAnimPreview& Preview, FName Key)
		{
			const auto* Runtime = Playback(Preview);
			auto* Active = Runtime ? Runtime->GetProgram() : nullptr;
			const auto* Channel = Active ? Find(Active->Channels, Key) : nullptr;
			if (!Channel) return 0;
			auto* Face = Runtime->GetFace();
			if (Face && Face->Head == Channel->Head)
			{
				if (auto* Shape = Face->Shapes.Find(Channel->Shape)) return *Shape;
				if (auto* Parameter = Face->Parameters.Find(Channel->Parameter)) return *Parameter;
			}
			const auto* Curve = Channel->Curve.GetRichCurveConst();
			const double Time = Face ? Face->Clock : Preview.Seconds;
			float Weight = Curve && Curve->GetNumKeys() ? Curve->Eval(float(Time), Channel->Fallback) : Channel->Fallback;
			// Joint-only channels have no shape output. Read their control envelope at the face clock.
			if (Face && Face->Head == Channel->Head)
			{
				if (auto* Input = Face->Controls.Find(Channel->InputName()))
				{
					const double Age = Time - Input->Time;
					const float Fade = Age <= Channel->MaxAge ? 1.f : (Channel->FadeSeconds <= 0 ? 0.f :
						FMath::Max(0.f, 1.f - float(Age - Channel->MaxAge) / Channel->FadeSeconds));
					if (Age >= 0) Weight = FMath::Lerp(Weight, Input->Value, Fade * Input->Confidence);
				}
			}
			return FMath::Clamp(Weight, 0.f, 1.f);
		}

		void Face()
		{
			Title = TEXT("Face & morphs"); Noun = TEXT("channel");
			const auto* Selected = Find(Program->Channels, Id);
			if (Selected)
			{
				const auto SourceStatus = [P=P,Head=Selected->Head,Key=Selected->InputName(),MaxAge=Selected->MaxAge,Fade=Selected->FadeSeconds]() -> FString
				{
					const auto* Runtime = Playback(*P);
					const auto* Face = Runtime ? Runtime->GetFace() : nullptr;
					const auto* Control = Face && Face->Head == Head ? Face->Controls.Find(Key) : nullptr;
					if (!Control || Face->Clock < Control->Time) return TEXT("Authored");
					const double Age = Face->Clock - Control->Time;
					if (Age > MaxAge && Age >= MaxAge + Fade) return TEXT("Baked fallback");
					return FString::Printf(TEXT("%s · %s ms · %s confidence"),Age > MaxAge ? TEXT("Fading") : TEXT("Input"),*Ms(Age),*Percent(Control->Confidence));
				};
				static const FSlateRoundedBoxBrush Pill(FLinearColor::White,4.f);
				Add(Line(Label(TEXT("Head · ") + Name(Selected->Head),12,Sub),SNew(SBorder).Padding(FMargin(6,2)).BorderImage(&Pill)
					.BorderBackgroundColor(Ink(0x272a2e))[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Ink(Mint))
						.Text_Lambda([SourceStatus]{ return FText::FromString(SourceStatus()); })]));
			}
			else Add(Line(Label(TEXT("Head · unbound"),12,Sub),Label(TEXT("No channels"),11,Sub)));
			Header({TEXT("Semantic"), TEXT("Channel"), TEXT("Value")}, {1.07f,1.25f,1.07f});
			auto Plot = SNew(SRecordPlot);
			Plot->Height = 120;
			Plot->CursorPosition = [P=P]() -> double { return P->Span > 0 ? P->Seconds / P->Span : 0.; };
			Plot->ShowCursor = [P=P]{ return P->bPlaying || P->Pinned.IsSet(); };
			if (C->bValid && !P->Pinned.IsSet() && !Program->Channels.IsEmpty())
			{
				Plot->SetCursor(TOptional<EMouseCursor::Type>(EMouseCursor::ResizeLeftRight));
				Plot->SetToolTipText(FText::FromString(TEXT("Click or drag to seek the preview across the authored curves.")));
				Plot->Scrub = [C=C,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program)](double Fraction)
				{
					if (Owner.IsValid() && C->Program == Owner.Get() && C->Screen == "face" && C->bValid && !C->Preview->Pinned.IsSet())
						C->Preview->Scrub(C->Preview->Span * Fraction);
				};
			}
			for (const auto& Channel : Program->Channels)
			{
				TArray<FString> Outputs;
				if (!Channel.Joint.IsNone()) Outputs.Add(Name(Channel.Joint));
				if (!Channel.Shape.IsNone()) Outputs.Add(Name(Channel.Shape));
				if (!Channel.Parameter.IsNone()) Outputs.Add(Name(Channel.Parameter));
				if (Channel.Id == Id) Plot->SelectedCurve = Plot->Curves.Num();
				auto& Curve = Plot->Curves.AddDefaulted_GetRef();
				const auto* Source = Channel.Curve.GetRichCurveConst();
				// Include real key times in addition to uniform curve samples. A short blink
				// or a sharp corner must not disappear between display samples.
				TArray<double> Times;
				for (int32 I=0; I<=160; ++I) Times.Add(I/160.);
				if (Source && P->Span > 0.)
				{
					const bool bEdit = Channel.Id == Id && !Channel.Curve.ExternalCurve && !P->Pinned.IsSet();
					for (const auto& Key : Source->GetConstRefOfKeys())
					{
						if (Key.Time >= 0.f && Key.Time <= P->Span) Times.Add(Key.Time/P->Span);
						if (bEdit) Plot->CurveKeys.Emplace(Key.Time,Key.Value);
					}
					if (bEdit)
					{
						Plot->KeySpan = P->Span;
						Plot->SetToolTipText(FText::FromString(TEXT("Drag to seek. Shift-click to add a key or Shift-drag one to move it. Alt-click a key to remove it.")));
						Plot->CommitKey = [C=C,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program),Key=Channel.Id,Keys=Plot->CurveKeys](int32 Index,FVector2D To,bool bRemove)
						{
							const auto Before = Keys.IsValidIndex(Index) ? Keys[Index] : FVector2D::ZeroVector;
							if (!EditFaceKey(C,Owner.Get(),Key,Keys.Num(),Index,Before,To,bRemove))
								C->Status = TEXT("The curve changed or the key would overlap another. Select a time between adjacent keys.");
						};
					}
					Times.Sort();
				}
				for (double X : Times)
				{
					if (Curve.Num() && FMath::IsNearlyEqual(Curve.Last().X,X,1.e-9)) continue;
					const float Weight = Source && Source->GetNumKeys() ? Source->Eval(float(X * P->Span),Channel.Fallback) : Channel.Fallback;
					Curve.Emplace(X,FMath::Clamp(Weight,0.f,1.f));
				}
				const auto Color = Series[(Plot->Curves.Num() - 1) % UE_ARRAY_COUNT(Series)];
				const auto Target = FString::Join(Outputs, TEXT(", "));
				TArray<FString> Routes;
				if (!Channel.Joint.IsNone()) Routes.Add(TEXT("Joint"));
				if (!Channel.Shape.IsNone()) Routes.Add(TEXT("Morph"));
				if (!Channel.Parameter.IsNone()) Routes.Add(TEXT("Material"));
				const FString Kind = Routes.IsEmpty() ? TEXT("Unbound") : FString::Join(Routes,TEXT(" + "));
				auto Click = [C=C,Key=Channel.Id](float){ C->Select("Channels",Key); };
				auto Control = SNew(SLayerWeight,FaceValue(*P,Channel.Id),Color,MoveTemp(Click));
				Control->Sample = [P=P,Key=Channel.Id]{ return FaceValue(*P,Key); };
				if (C->bValid && !P->Pinned.IsSet() && !Channel.Head.IsNone())
				{
					Control->SetToolTipText(FText::FromString(TEXT("Drag to submit a preview control at the current time. The authored curve is preserved.")));
					Control->OnDragged = [C=C,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program),Key=Channel.Id,Head=Channel.Head,Input=Channel.InputName()](float Weight)
					{
						if (!Owner.IsValid() || C->Program != Owner.Get() || C->Screen != "face" || !C->bValid || C->Preview->Pinned.IsSet()) return;
						const auto* Current = Find(C->Program->Channels,Key);
						if (!Current || Current->Head != Head || Current->InputName() != Input) return;
						C->Select("Channels",Key);
						C->Preview->Issue(Input,Weight,Head);
					};
				}
				else
				{
					Control->SetEnabled(false);
					Control->SetToolTipText(FText::FromString(TEXT("Compile a local head mapping to submit face controls.")));
				}
				Row(Channel.Id, {Label(Name(Channel.InputName()),12,Channel.Id == Id ? Mint : White),Value(Target.IsEmpty() ? TEXT("—") : Target,Kind),Control},
					Target + TEXT(" ") + Name(Channel.InputName()) + TEXT(" ") + Kind);
			}
			if (Selected && Program->Channels.Num() > 2)
			{
				// Compare two real controls on the same head by default. Curves retain
				// the color of their corresponding row in both pair and full views.
				auto Names = MakeShared<TArray<FString>>();
				for (const auto& Channel : Program->Channels)
				{
					Names->Add(Name(Channel.InputName()) + TEXT(" · ") + Name(Channel.Head));
					if (Plot->PeerCurve == INDEX_NONE && Channel.Id != Id && Channel.Head == Selected->Head)
						Plot->PeerCurve = Names->Num()-1;
				}
				if (Plot->PeerCurve == INDEX_NONE) Plot->PeerCurve = Plot->SelectedCurve == 0 ? 1 : 0;
				Plot->bAllCurves = C->InspectorSections.FindRef("face.AllCurves");
				auto Compare = SNew(SComboButton).ButtonStyle(ButtonStyle(0)).ContentPadding(FMargin(4,0))
					.ToolTipText(FText::FromString(TEXT("Choose a channel to compare with the selection or display every authored curve.")))
					.OnGetMenuContent_Lambda([C=C,Plot,Names]
					{
						FMenuBuilder Menu(true,nullptr);
						const auto Choose = [C,Plot](int32 Index)
						{
							Plot->bAllCurves = Index == INDEX_NONE;
							if (!Plot->bAllCurves) Plot->PeerCurve = Index;
							C->InspectorSections.Add("face.AllCurves",Plot->bAllCurves);
							Plot->Invalidate(EInvalidateWidgetReason::Paint);
						};
						Menu.AddMenuEntry(FText::FromString(TEXT("All channels")),FText::GetEmpty(),FSlateIcon(),
							FUIAction(FExecuteAction::CreateLambda([Choose]{ Choose(INDEX_NONE); })));
						for (int32 I=0; I<Names->Num(); ++I)
							if (I != Plot->SelectedCurve)
								Menu.AddMenuEntry(FText::FromString((*Names)[I]),FText::GetEmpty(),FSlateIcon(),
									FUIAction(FExecuteAction::CreateLambda([Choose,I]{ Choose(I); })));
						return Menu.MakeWidget();
					})
					.ButtonContent()[SNew(STextBlock).Font(Font(11)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
						.ColorAndOpacity_Lambda([Plot]{ return FSlateColor(Ink(Plot->bAllCurves ? Sub : Series[Plot->PeerCurve % UE_ARRAY_COUNT(Series)])); })
						.Text_Lambda([Plot,Names]
						{
							return FText::FromString(Plot->bAllCurves ? FString(TEXT("All channels")) : TEXT("Compare · ") + (*Names)[Plot->PeerCurve]);
						})];
				Add(SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(TEXT("Source composition"),12,White,true)]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).MaxDesiredWidth(200)[Compare]],FMargin(12,14,12,5));
			}
			else Subhead(TEXT("Source composition"));
			Add(Plot,FMargin(18,14));
			if (!Program->Channels.IsEmpty())
				Add(Note(Plot->CommitKey ? TEXT("Drag to seek. Shift-click to add a key, Shift-drag to move one, or Alt-click to remove one. Drag a value to preview an input.") :
					TEXT("The graph displays authored curves. Edit linked curves in their source assets.")),FMargin(14));
		}

		void Cloth()
		{
			Title = TEXT("Cloth"); Noun = TEXT("binding");
			const auto* G = Find(Program->Garments, Id);
			if (G && !G->Rest.IsEmpty())
			{
				auto Plot = SNew(SRecordPlot);
				FBox Bounds(ForceInit);
				for (auto Pos : G->Rest) Bounds += Pos;
				const FVector Span = Bounds.GetSize();
				const int32 U = Span.X >= Span.Y ? 0 : 1;
				const int32 V = Span.Z > UE_SMALL_NUMBER ? 2 : 1 - U;
				const int32 Columns = ClothGridWidth(*G,U,V);
				const FName ViewKey(*(TEXT("ClothRest.") + Program->GetPathName() + TEXT(".") + Id.ToString()));
				const bool bGrid = Columns > 0 && !C->InspectorSections.FindRef(ViewKey);
				Plot->bGridLayout = bGrid;
				Plot->bPinMap = true;
				Plot->Height = 175;
				if (bGrid)
				{
					// Show row and column links in index space. Physical shear braces still
					// participate in the simulation and are visible in the rest projection.
					for (int32 Vertex=0; Vertex<G->Rest.Num(); ++Vertex)
					{
						Plot->Points.Emplace(Vertex%Columns,Vertex/Columns);
						if (Vertex%Columns) Plot->Edges.Emplace(Vertex-1,Vertex);
						if (Vertex >= Columns) Plot->Edges.Emplace(Vertex-Columns,Vertex);
					}
				}
				else
				{
					for (auto Pos : G->Rest) Plot->Points.Add(FVector2D(Pos[U],-Pos[V]));
					Plot->Edges = G->Seams;
				}
				if (Plot->Edges.IsEmpty())
				{
					for (auto Triangle : G->Triangles)
					{
						Plot->Edges.Emplace(Triangle.X, Triangle.Y);
						Plot->Edges.Emplace(Triangle.Y, Triangle.Z);
						Plot->Edges.Emplace(Triangle.Z, Triangle.X);
					}
				}
				for (const auto& Binding : G->Pins) Plot->Anchors.Add(Binding.Vertex);
				if (!G->Pins.IsEmpty()) Plot->SelectedAnchor = Plot->Anchors.Contains(C->ClothVertex) ? C->ClothVertex : G->Pins[0].Vertex;
				Plot->SelectAnchor = [C=C](int32 Index)
				{
					C->ClothVertex = Index;
					C->Rebuild();
				};
				Plot->PaintPins = [C=C,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program),Key=Id](const TSet<int32>& Vertices,bool bPin)
				{
					if (!PaintClothPins(C,Owner.Get(),Key,Vertices,bPin)) C->Status = TEXT("Check the selected binding, driver and vertex range.");
				};
				// Replace the pins with some of the top edge. Build them on a copy, so a refusal changes nothing.
				const auto PinEdge = [C = C, Id = Id, U, V](const TCHAR* Caption,int32 Count)
				{
					const auto* Current = C->Program ? Find(C->Program->Garments,Id) : nullptr;
					if (!Current || Current->Rest.IsEmpty() || !C->Rig) return;
					FEAnimGarment Next = *Current;
					double Top = Next.Rest[0][V];
					for (const auto& Point : Next.Rest) Top = FMath::Max(Top,Point[V]);
					TArray<int32> Edge;
					for (int32 I=0; I<Next.Rest.Num(); ++I) if (FMath::IsNearlyEqual(Next.Rest[I][V],Top,.01)) Edge.Add(I);
					if (Edge.Num() < Count) { C->Status = FString::Printf(TEXT("The top row needs at least %d vertices."),Count); return; }
					Edge.Sort([&Next,U](int32 A,int32 B){ return Next.Rest[A][U] < Next.Rest[B][U]; });
					Next.Pins.Reset();
					const int32 Wanted = Count ? Count : Edge.Num();
					for (int32 I=0; I<Wanted; ++I)
						if (!PinClothVertex(Next,*C->Rig,Edge[Wanted < 2 ? 0 : FMath::RoundToInt((Edge.Num()-1)*I/double(Wanted-1))]))
						{
							C->Status = TEXT("Bind a valid garment driver first.");
							return;
						}
					C->ClothVertex = Edge[0];
					Change(C,Caption,[Id,Pins=MoveTemp(Next.Pins)](auto& Asset)
					{
						if (auto* Garment = Find(Asset.Garments,Id)) Garment->Pins = Pins;
					});
				};
				auto Controls = SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[Tool(TEXT("Top row"),NAME_None,[PinEdge]{ PinEdge(TEXT("Pin top row"),0); },3,
						TEXT("Replace the current pins with every vertex along the top row."))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)[Button(TEXT("Clear"), [C = C, Id = Id]
					{
						Change(C, TEXT("Clear garment pins"), [Id](auto& Asset)
						{
							if (auto* Garment = Find(Asset.Garments, Id)) Garment->Pins.Reset();
						});
					})]
					+ SHorizontalBox::Slot().AutoWidth()[Tool(TEXT(""),"replay",[PinEdge]{ PinEdge(TEXT("Set four garment anchors"),4);
					},0,TEXT("Replace the current pins with four evenly spaced anchors along the top row."))];
				Plot->SetToolTipText(FText::FromString(TEXT("Click to toggle a pin. Drag from an unpinned vertex to paint, or from a pinned vertex to erase. Shift-click a pin to inspect it.")));
				const FString Caption = FString::Printf(TEXT("Pin map · %d / %d"),G->Pins.Num(),G->Rest.Num());
				FWidget View = Label(Caption);
				if (Columns > 0)
				{
					View = SNew(SButton).ButtonStyle(FCoreStyle::Get(),"NoBorder").ContentPadding(0).HAlign(HAlign_Left)
						.ToolTipText(FText::FromString(bGrid ? TEXT("Show the projected rest mesh and all seams") : TEXT("Show the row and column pin grid")))
						.OnClicked_Lambda([C=C,bGrid,ViewKey]
						{
							C->InspectorSections.Add(ViewKey,bGrid);
							C->Rebuild();
							return FReply::Handled();
						})[SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(bGrid ? Caption : Caption + TEXT(" · Rest"),12,Sub)]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5,0,0,0)[Icon("down",Sub,11)]];
				}
				Add(Line(View,SNew(SBox).MinDesiredHeight(29)[Controls]));
				Add(Box(0x191c21, Plot));
				Add(Line(SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[Label(TEXT("● Pinned  "), 12, Gold)]
					+ SHorizontalBox::Slot().AutoWidth()[Label(TEXT("● Simulated"), 12, Mint)], Label(G->Pins.IsEmpty() ? TEXT("No fixed anchors") : TEXT("Select a point to toggle"),12,G->Pins.IsEmpty() ? Gold : Sub)));
			}
			else
			{
				Add(Line(Label(TEXT("Pin map · no rest vertices")),Tool(TEXT("Rig binding"),"rig",[C=C]{ C->Navigate("rig"); },3)));
				auto Setup = SNew(SVerticalBox);
				const bool bNew = G && G->Pins.IsEmpty() && G->Seams.IsEmpty() && G->Triangles.IsEmpty() && G->RenderMap.IsEmpty();
				if (bNew && Rig && !Rig->Joints.IsEmpty())
				{
					auto Columns = MakeShared<int32>(8);
					auto Rows = MakeShared<int32>(6);
					auto Spacing = MakeShared<float>(8.f);
					const auto Count = [](const TCHAR* TitleText,TSharedRef<int32> Data)
					{
						return SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,5,0)[Label(TitleText,12,Sub)]
							+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(52)
								[SNew(SSpinBox<int32>).MinValue(2).MaxValue(64).Delta(1).Value(*Data)
									.OnValueChanged_Lambda([Data](int32 N){ *Data=N; })]];
					};
					Setup->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0,0,0,10)
						[Label(TEXT("Create a cloth grid with a pinned top edge"),12,White,true)];
					Setup->AddSlot().AutoHeight().HAlign(HAlign_Center)[SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(4,0)[Count(TEXT("Columns"),Columns)]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4,0)[Count(TEXT("Rows"),Rows)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4,0)[Label(TEXT("Spacing · cm"),12,Sub)]
						+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(58)
							[SNew(SSpinBox<float>).MinValue(.1f).MaxValue(100.f).Delta(.5f).Value(*Spacing)
								.OnValueChanged_Lambda([Spacing](float N){ *Spacing=N; })]]];
					Setup->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0,10,0,0)
						[Tool(TEXT("Create grid"),"cloth",[C=C,Key=Id,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program),Columns,Rows,Spacing]
						{
							if (!Owner.IsValid() || C->Program != Owner.Get() || !C->Rig || C->Screen != "cloth" || C->Id != Key) return;
							const auto* Row = Find(C->Program->Garments,Key);
							if (!Row || !Row->Rest.IsEmpty()) return;
							FEAnimGarment NewGrid = *Row;
							if (!MakeClothGrid(NewGrid,*C->Rig,*Columns,*Rows,*Spacing))
							{
								C->Status = TEXT("Set a valid driver on an empty binding before creating a grid.");
								return;
							}
							C->ClothVertex = 0;
							Change(C,TEXT("Create cloth grid"),[Key,NewGrid=MoveTemp(NewGrid)](auto& Asset) mutable
							{
								if (auto* Target = Find(Asset.Garments,Key)) *Target = MoveTemp(NewGrid);
							});
						},3,TEXT("Create simulation vertices, seams, triangles and pins in driver space. An unbound grid uses the rig root."))];
				}
				else Setup->AddSlot().AutoHeight()[Label(G ? TEXT("Define rest vertices in Advanced properties to edit pins.") :
					TEXT("Add a cloth binding to begin editing its pin map."),12,Sub)];
				Add(Box(0x191c21,SNew(SOverlay)
					+ SOverlay::Slot()[SNew(SRecordPlot)]
					+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)[Setup]));
				Add(Line(Label(TEXT("● Pinned"),12,Gold),Label(TEXT("● Simulated"),12,Mint)));
			}
			Header({TEXT("Binding"),TEXT("Driver"),TEXT("Policy")},{1.03f,1.18f,.84f});
			for (const auto& Item : Program->Garments)
			{
				const bool bWeighted = Item.Pins.ContainsByPredicate([](const auto& Binding){ return Binding.Weight < 1.f; });
				const FString Policy = Item.Pins.IsEmpty() ? TEXT("Free") : bWeighted ? TEXT("Weighted") : TEXT("Pinned");
				Row(Item.Id,{Label(Name(Item.Id),12,Item.Id == Id ? Mint : White),Label(Name(Item.Driver)),Label(Policy)},
					Name(Item.Driver) + TEXT(" · ") + Policy + FString::Printf(TEXT(" · %d seams · %d colliders"),Item.Seams.Num(),Item.Colliders.Num()));
				if (Item.Id != Id) continue;
				// These are the selected binding's real sphere constraints. Their local
				// coordinates and radii belong to the garment, not to the skeleton.
				for (int32 Index=0; Index<Item.Colliders.Num(); ++Index)
				{
					const FVector4 Sphere = Item.Colliders[Index];
					const FString Caption = FString::Printf(TEXT("Sphere %d"),Index+1);
					const FString Radius = FString::Printf(TEXT("%.3g cm radius"),Sphere.W);
					const FString Driver = Item.Driver.IsNone() ? FString(TEXT("Component space")) : Name(Item.Driver);
					const FString Match = Name(Item.Id) + TEXT(" · ") + Caption + TEXT(" · Collision · ") + Radius + TEXT(" · ") + Driver;
					Terms->Add(Match);
					auto Edit = SNew(SComboButton).HasDownArrow(false).ButtonStyle(FCoreStyle::Get(),"NoBorder")
						.HAlign(HAlign_Fill).ContentPadding(0)
						.ToolTipText(FText::FromString(Match + TEXT("\nEdit the center and radius in driver space.")))
						.OnGetMenuContent_Lambda([C=C,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program),Key=Item.Id,Index,Sphere]
						{
							FMenuBuilder Menu(true,nullptr);
							const auto Draft = MakeShared<FVector4>(Sphere);
							const TCHAR* Fields[] = {TEXT("X · cm"),TEXT("Y · cm"),TEXT("Z · cm"),TEXT("Radius · cm")};
							for (int32 Axis=0; Axis<4; ++Axis)
							{
								Menu.AddWidget(SNew(SBox).WidthOverride(120)
									[SNew(SSpinBox<double>).Value(Sphere[Axis]).Delta(.1)
										.MinValue(Axis==3 ? TOptional<double>(.001) : TOptional<double>())
										.OnValueChanged_Lambda([Draft,Axis](double Value){ (*Draft)[Axis]=Value; })],
									FText::FromString(Fields[Axis]),false,false);
							}
							Menu.AddMenuEntry(FText::FromString(TEXT("Apply sphere")),FText::GetEmpty(),FSlateIcon(),
								FUIAction(FExecuteAction::CreateLambda([C,Owner,Key,Index,Sphere,Draft]
								{
									if (Sphere != *Draft && !SetGarmentSphere(C,Owner.Get(),Key,Index,Sphere,*Draft))
										C->Status = TEXT("Check the active sphere and enter a positive radius.");
								})));
							return Menu.MakeWidget();
						})
						.ButtonContent()[SNew(SBox).MinDesiredHeight(37)
							[Cells({Label(Caption),Label(Radius),Label(TEXT("Collision"))},true)]];
					auto Wrap = Box(0x343840,Box(0x1d2025,Edit,FMargin(2,0,0,0)),FMargin(0,0,0,1));
					Wrap->SetVisibility(TAttribute<EVisibility>::CreateLambda([Filter=Filter,Match]
					{
						return Filter->IsEmpty() || Match.Contains(*Filter) ? EVisibility::Visible : EVisibility::Collapsed;
					}));
					Add(Wrap);
				}
			}
		}

		FWidget Build()
		{
			const FName Screen = C->Screen;
			if (C->Asset && Screen == "rig" && Rig) RigBinding();
			else if (C->Asset && Screen == "bank" && C->Bank) Bank();
			else if (C->Asset && Screen == "parts" && (C->Part || C->Bank)) Parts();
			else if (Program && Screen == "rules") Rules();
			else if (Program && Screen == "layers") Layers();
			else if (Program && Screen == "mask") Masks();
			else if (Program && Screen == "time") Timeline();
			else if (Program && Screen == "ik") Contacts();
			else if (Program && Screen == "scene") Scene();
			else if (Program && Screen == "physics") Physics();
			else if (Program && Screen == "face") Face();
			else if (Program && Screen == "cloth") Cloth();
			else
			{
				const FString Kind = Screen == "rig" ? TEXT("rig binding") : Screen == "bank" ? TEXT("motion bank") :
					Screen == "parts" ? TEXT("part or motion bank") : TEXT("motion program");
				return SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[PanelTitle(Screen, TEXT("Select a ") + Kind)]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(24)[Button(TEXT("Open asset"), [C = C]{ C->Pick(); }, true)];
			}
			if (Terms->IsEmpty() && Screen != "cloth") Add(Note(TEXT("Use Add to create the first ") + Noun + TEXT(".")), FMargin(14));
			auto Empty = Label(TEXT("No matching rows"), 12, Sub);
			Empty->SetVisibility(TAttribute<EVisibility>::CreateLambda([Terms = Terms, Filter = Filter]
			{
				return Filter->IsEmpty() || Terms->ContainsByPredicate([&](const auto& T){ return T.Contains(*Filter); })
					? EVisibility::Collapsed : EVisibility::Visible;
			}));
			auto Scroll = ScrollPanel(Body,C->RecordScroll.FindRef(Screen),
				[C=C,Screen](float Value){ C->RecordScroll.Add(Screen,Value); });
			return SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[PanelTitle(Screen == "rules" ? FName("table") : Screen, Title, Actions)]
				+ SVerticalBox::Slot().AutoHeight()[Tools()]
				+ SVerticalBox::Slot().AutoHeight().Padding(12, 0)[Empty]
				+ SVerticalBox::Slot().FillHeight(1)[Scroll];
		}
	};
}

float EAnimStudio::FaceChannelValue(const FEAnimPreview& Preview,FName Channel)
{
	return RecordsPrivate::FRecords::FaceValue(Preview,Channel);
}

TSharedRef<SWidget> EAnimStudio::Records(TSharedRef<FStudioContext> Context)
{
	return Box(0x1d2025, RecordsPrivate::FRecords(Context).Build());
}
