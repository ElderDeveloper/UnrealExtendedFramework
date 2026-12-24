// Copyright Moon Punch Games. All Rights Reserved.

#include "Motion/EAnimImporter.h"

#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/AttributesRuntime.h"
#include "Animation/MorphTarget.h"
#include "Animation/Skeleton.h"
#include "AnimationRuntime.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Assets/EFAssetLoading.h"
#include "BonePose.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Materials/MaterialInterface.h"
#include "Misc/MemStack.h"
#include "Misc/PackageName.h"
#include "Motion/EAnimMotion.h"
#include "Motion/EAnimPages.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Package.h"

namespace EAnimImport
{
	static bool ReadClip(USkeletalMesh& Mesh, const UEAnimRigBinding& Rig, FEAnimTake& Take, FString& Error,
		TArray<FName>* TerminalTracks = nullptr)
	{
		auto Fail = [&](const TCHAR* Reason)
		{
			Error = FString::Printf(TEXT("Take '%s': %s"), *Take.Id.ToString(), Reason);
			return false;
		};
		TStrongObjectPtr<UAnimSequence> Clip(EFAssets::Resolve(Take.Source, TEXT("Extended Animation take import")));
		if (!Clip.IsValid() || !Mesh.GetSkeleton() || Clip->GetSkeleton() != Mesh.GetSkeleton())
			return Fail(TEXT("choose a sequence retargeted to the rig mesh skeleton."));
		if (Clip->GetAdditiveAnimType() != AAT_None)
			return Fail(TEXT("native additive clips require conversion to absolute local keys and an explicit reference."));
		// A loaded sequence can still be compiling. Finish this clip before
		// GetAnimationPose chooses its source for the first key of the bake.
		Clip->WaitOnExistingCompression();
		const TScriptInterface<IAnimationDataModel> Model = Clip->GetDataModelInterface();
		if (!Model) return Fail(TEXT("no animation source model."));

		const FReferenceSkeleton& Ref = Mesh.GetRefSkeleton();
		if (Rig.Joints.Num() != Ref.GetNum()) return Fail(TEXT("mesh layout changed. Reimport the rig."));
		TArray<FName> Names;
		Model->GetBoneTrackNames(Names);
		const TSet<FName> Tracked(Names);
		TArray<FBoneIndexType> Required;
		TArray<uint8> Presence;
		for (int32 J = 0; J < Ref.GetNum(); ++J)
		{
			const FEAnimJoint& Joint = Rig.Joints[J];
			if (Joint.Id != Ref.GetBoneName(J) || Joint.Parent != Ref.GetParentIndex(J) ||
				!Joint.Rest.Equals(Ref.GetRefBonePose()[J], 1.e-6))
				return Fail(*FString::Printf(TEXT("joint '%s' differs from the target mesh. Reimport the rig."), *Joint.Id.ToString()));
			Required.Add(FBoneIndexType(J));
			Presence.Add(Tracked.Contains(Joint.Id) ? FEAnimTake::AllChannels : 0);
		}
		// Reject animated parent mismatches before constructing a target-mesh bone container.
		const FReferenceSkeleton& Skeleton = Mesh.GetSkeleton()->GetReferenceSkeleton();
		for (int32 J = 0; J < Ref.GetNum(); ++J)
		{
			// The engine's mesh linkup may otherwise add an untracked mesh bone to the shared skeleton.
			const FName Joint = Ref.GetBoneName(J);
			if (Skeleton.FindBoneIndex(Joint) == INDEX_NONE)
				return Fail(*FString::Printf(TEXT("mesh joint '%s' is absent from the source skeleton. Bind a compatible mesh."), *Joint.ToString()));
		}
		for (const FName Name : Names)
		{
			const int32 J = Ref.FindBoneIndex(Name);
			const int32 S = Skeleton.FindBoneIndex(Name);
#if WITH_DEV_AUTOMATION_TESTS
			if (TerminalTracks && J == INDEX_NONE && S > 0)
			{
				// A merged mesh can omit a whole terminal branch of its own skeleton.
				// Never permit an omission between two retained joints.
				for (int32 K = 0; K < Ref.GetNum(); ++K)
				{
					int32 Ancestor = Skeleton.FindBoneIndex(Ref.GetBoneName(K));
					while (Ancestor > S) Ancestor = Skeleton.GetParentIndex(Ancestor);
					if (Ancestor == S)
						return Fail(*FString::Printf(TEXT("track '%s' drives a retained descendant."),*Name.ToString()));
				}
				TerminalTracks->Add(Name);
				continue;
			}
#endif
			if (S == INDEX_NONE || J == INDEX_NONE) return Fail(*FString::Printf(TEXT("track '%s' needs an explicit joint mapping."), *Name.ToString()));
			const FName Parent = J == 0 ? NAME_None : Ref.GetBoneName(Ref.GetParentIndex(J));
			const FName Expected = S == 0 ? NAME_None : Skeleton.GetBoneName(Skeleton.GetParentIndex(S));
			if (Parent != Expected) return Fail(*FString::Printf(TEXT("track '%s' has an incompatible parent."), *Name.ToString()));
		}

		const double End = Take.CropEnd < 0 ? Clip->GetPlayLength() : Take.CropEnd;
		const double Duration = End - Take.CropStart;
		if (!FMath::IsFinite(Duration) || Take.CropStart < 0 || Duration <= 0 || End > Clip->GetPlayLength())
			return Fail(TEXT("crop must be inside the source."));
		const double Intervals = Duration * Model->GetFrameRate().AsDecimal();
		if (!FMath::IsFinite(Intervals) || Intervals <= 0 || (Intervals + 2) * Ref.GetNum() > (1 << 25))
			return Fail(TEXT("invalid sample rate or clip too large for the target."));
		const int32 Keys = Model->GetNumberOfKeys() == 1 ? 1 : 1 + FMath::Max(1, FMath::RoundToInt(Intervals));
		TArray<FTransform> Samples;
		Samples.Reserve(Keys * Ref.GetNum());
		FBoneContainer Bones(Required, UE::Anim::FCurveFilterSettings(UE::Anim::ECurveFilterMode::DisallowAll), Mesh);
		FMemMark Mark(FMemStack::Get());
		FCompactPose Pose;
		FBlendedCurve Curve;
		UE::Anim::FStackAttributeContainer Attributes;
		Pose.SetBoneContainer(&Bones);
		Curve.InitFrom(Bones);
		for (int32 K = 0; K < Keys; ++K)
		{
			const double Time = Take.CropStart + Duration * K / FMath::Max(1, Keys - 1);
			FAnimationPoseData Data(Pose, Curve, Attributes);
			Clip->GetAnimationPose(Data, FAnimExtractContext(Time, false));
			const int32 First = Samples.Num();
			Samples.Append(Ref.GetRefBonePose());
			for (const FCompactPoseBoneIndex Index : Pose.ForEachBoneIndex())
			{
				const int32 J = Bones.MakeMeshPoseIndex(Index).GetInt();
				if (Presence.IsValidIndex(J) && Presence[J]) Samples[First + J] = Pose[Index];
			}
		}
		return FEAnimMotion::Bake(Rig, Samples, Presence, Duration, Take, Error);
	}

	// Some merged meshes contain split vertices with a collapsed tangent frame.
	// Only repair the transient copy, using the incident triangle and UV gradient.
	static void RestoreFrames(UEAnimPart& Out)
	{
		for (int32 K = 0; K + 2 < Out.Indices.Num(); K += 3)
		{
			auto& A = Out.Vertices[Out.Indices[K]];
			auto& B = Out.Vertices[Out.Indices[K+1]];
			auto& C = Out.Vertices[Out.Indices[K+2]];
			for (FEAnimVertex* V : {&A,&B,&C})
			{
				if (V->Normal.ContainsNaN() || V->Tangent.ContainsNaN() || !(V->Normal ^ V->Tangent).IsNearlyZero()) continue;
				const FVector3f AB = B.Position - A.Position;
				const FVector3f AC = C.Position - A.Position;
				if (V->Normal.IsNearlyZero())
				{
					FVector3f N = (AC ^ AB).GetSafeNormal();
					if (N.IsNearlyZero()) continue;
					if ((N | (A.Normal + B.Normal + C.Normal)) < 0) N = -N;
					V->Normal = N;
				}
				const auto U = B.UV - A.UV;
				const auto W = C.UV - A.UV;
				const float Det = U.X * W.Y - U.Y * W.X;
				const auto N = V->Normal.GetSafeNormal();
				const FVector3f D = (AB * W.Y - AC * U.Y) * FMath::Sign(Det);
				const FVector3f T = (D - N * (N | D)).GetSafeNormal();
				if (!T.IsNearlyZero()) V->Tangent = T;
			}
		}
		for (auto& V : Out.Vertices)
		{
			if (V.Normal.IsNearlyZero() || V.Normal.ContainsNaN() || V.Tangent.ContainsNaN() ||
				!(V.Normal ^ V.Tangent).IsNearlyZero()) continue;
			FVector3f Other;
			V.Normal.GetSafeNormal().FindBestAxisVectors(V.Tangent,Other);
		}
	}

	static bool ReadGeometry(USkeletalMesh& Mesh, const UEAnimRigBinding& Rig, UEAnimPart& Out, FString& Error)
	{
		auto Fail = [&](const TCHAR* Reason)
		{
			Error = FString::Printf(TEXT("Mesh '%s', LOD %d: %s"), *Mesh.GetName(), Out.LOD, Reason);
			return false;
		};
		const FSkeletalMeshRenderData* Data = Mesh.GetResourceForRendering();
		const FSkeletalMeshLODInfo* Info = Mesh.GetLODInfo(Out.LOD);
		if (!Data || !Info || !Data->LODRenderData.IsValidIndex(Out.LOD)) return Fail(TEXT("missing LOD data."));
		const FSkeletalMeshLODRenderData& LOD = Data->LODRenderData[Out.LOD];
		const FSkinWeightVertexBuffer* Skin = LOD.GetSkinWeightVertexBuffer();
		const FRawStaticIndexBuffer16or32Interface* Indices = LOD.MultiSizeIndexContainer.GetIndexBuffer();
		const FStaticMeshVertexBuffer& Vertices = LOD.StaticVertexBuffers.StaticMeshVertexBuffer;
		if (!Skin || !Indices || Skin->GetNumVertices() != LOD.GetNumVertices() ||
			Vertices.GetNumVertices() != LOD.GetNumVertices() || !Vertices.GetNumTexCoords()) return Fail(TEXT("missing UVs, skin data or index buffer."));
		const FReferenceSkeleton& Ref = Mesh.GetRefSkeleton();
		TArray<int32> JointMap;
		Out.InverseBinds.Init(FMatrix44f::Identity, Rig.Joints.Num());
		for (int32 J = 0; J < Ref.GetNum(); ++J)
		{
			const int32 Target = Rig.FindJoint(Ref.GetBoneName(J));
			JointMap.Add(Target);
			if (Target == INDEX_NONE) continue;
			const int32 TargetParent = Rig.Joints[Target].Parent;
			if ((J == 0 && TargetParent != INDEX_NONE) || (J != 0 && (TargetParent == INDEX_NONE || JointMap[Ref.GetParentIndex(J)] != TargetParent)))
				return Fail(*FString::Printf(TEXT("joint '%s' has an incompatible parent."), *Ref.GetBoneName(J).ToString()));
			if (!Mesh.GetRefBasesInvMatrix().IsValidIndex(J)) return Fail(TEXT("missing inverse bind."));
			Out.InverseBinds[Target] = Mesh.GetRefBasesInvMatrix()[J];
		}

		TMap<uint32, FMorphTargetDelta> Shape;
		if (!Out.Shape.IsNone())
		{
			const UMorphTarget* Morph = Mesh.FindMorphTarget(Out.Shape);
			if (!Morph) return Fail(TEXT("missing selected shape."));
			int32 NumDeltas = 0;
			const FMorphTargetDelta* Deltas = Morph->GetMorphTargetDelta(Out.LOD, NumDeltas);
			if (!Deltas || !NumDeltas) return Fail(TEXT("shape has no deltas on this LOD."));
			for (int32 I = 0; I < NumDeltas; ++I)
			{
				const uint32 Source = Deltas[I].SourceIdx;
				if (Source >= LOD.GetNumVertices() || Shape.Contains(Source)) return Fail(TEXT("invalid split-vertex delta map."));
				Shape.Add(Source, Deltas[I]);
			}
		}
		for (int32 I = 0; I < LOD.RenderSections.Num(); ++I)
		{
			const FSkelMeshRenderSection& Section = LOD.RenderSections[I];
			if (Section.bDisabled || Section.NumTriangles == 0) continue;
			if (uint64(Section.BaseVertexIndex) + Section.NumVertices > LOD.GetNumVertices() ||
				int64(Section.BaseIndex) + 3LL * Section.NumTriangles > Indices->Num()) return Fail(TEXT("section outside vertex or index buffer."));
			FEAnimSection& Result = Out.Sections.AddDefaulted_GetRef();
			Result.Id = *FString::Printf(TEXT("section_%d"), I);
			Result.FirstIndex = Out.Indices.Num();
			Result.NumTriangles = Section.NumTriangles;
			int32 Slot = Section.MaterialIndex;
			if (Info->LODMaterialMap.IsValidIndex(I) && Info->LODMaterialMap[I] != INDEX_NONE) Slot = Info->LODMaterialMap[I];
			if (!Mesh.GetMaterials().IsValidIndex(Slot)) return Fail(TEXT("invalid material slot."));
			Result.Material = Mesh.GetMaterials()[Slot].MaterialInterface;
			for (const FBoneIndexType Local : Section.BoneMap)
			{
				if (!JointMap.IsValidIndex(Local) || JointMap[Local] == INDEX_NONE) return Fail(TEXT("section requires a joint absent from the rig."));
				Result.JointMap.Add(JointMap[Local]);
			}
			const int32 Start = Out.Vertices.Num();
			for (uint32 K = 0; K < Section.NumVertices; ++K)
			{
				const uint32 Source = Section.BaseVertexIndex + K;
				FEAnimVertex& V = Out.Vertices.AddDefaulted_GetRef();
				V.SourceVertex = Source;
				V.Position = LOD.StaticVertexBuffers.PositionVertexBuffer.VertexPosition(Source);
				V.Normal = FVector3f(Vertices.VertexTangentZ(Source));
				V.Tangent = FVector3f(Vertices.VertexTangentX(Source));
				V.TangentSign = Vertices.VertexTangentZ(Source).W >= 0 ? 1.f : -1.f;
				V.UV = Vertices.GetVertexUV(Source, 0);
				if (const FMorphTargetDelta* D = Shape.Find(Source))
				{
					V.Delta = D->PositionDelta;
					V.NormalDelta = D->TangentZDelta;
				}
				uint32 Offset, Count;
				Skin->GetVertexInfluenceOffsetCount(Source, Offset, Count);
				int32 Mapped[FEAnimVertex::MaxInfluences];
				uint16 Weights[FEAnimVertex::MaxInfluences];
				int32 Used = 0;
				for (uint32 N = 0; N < Count; ++N)
				{
					const uint16 Weight = Skin->GetBoneWeight(Source, N);
					if (!Weight) continue;
					const int32 Local = Skin->GetBoneIndex(Source, N);
					if (!Result.JointMap.IsValidIndex(Local)) return Fail(TEXT("vertex references an invalid section joint."));
					if (Used >= FEAnimVertex::MaxInfluences)
						return Fail(*FString::Printf(TEXT("vertex %u exceeds the limit of %d nonzero influences."), Source, FEAnimVertex::MaxInfluences));
					Mapped[Used] = Result.JointMap[Local];
					Weights[Used++] = Weight;
				}
				if (!V.SetSkinWeights(MakeArrayView(Mapped, Used), MakeArrayView(Weights, Used))) return Fail(TEXT("invalid or unweighted vertex."));
			}
			for (uint32 K = 0; K < 3 * Section.NumTriangles; ++K)
			{
				const uint32 Local = Indices->Get(Section.BaseIndex + K) - Section.BaseVertexIndex;
				if (Local >= Section.NumVertices) return Fail(TEXT("triangle crosses a section skin map."));
				Out.Indices.Add(Start + Local);
			}
		}
		if (Out.Vertices.ContainsByPredicate([](const auto& V){ return (V.Normal ^ V.Tangent).IsNearlyZero(); }))
			RestoreFrames(Out);
		Out.RigSignature = Rig.Signature();
		return Out.Validate(Rig, Error);
	}
}

bool FEAnimImporter::Reimport(UEAnimRigBinding& Rig, FString& Error)
{
	TStrongObjectPtr<USkeletalMesh> Mesh(EFAssets::Resolve(Rig.SourceMesh, TEXT("Extended Animation rig import")));
	if (!Mesh.IsValid() || Mesh->IsCompiling())
	{
		Error = TEXT("Choose a compiled source skeletal mesh.");
		return false;
	}
	TStrongObjectPtr<UEAnimRigBinding> Candidate(NewObject<UEAnimRigBinding>());
	Candidate->Roles = Rig.Roles;
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	for (int32 J = 0; J < Ref.GetNum(); ++J)
	{
		FEAnimJoint& Joint = Candidate->Joints.AddDefaulted_GetRef();
		Joint.Id = Ref.GetBoneName(J);
		Joint.Parent = Ref.GetParentIndex(J);
		Joint.Rest = Ref.GetRefBonePose()[J];
		const int32 Prior = Rig.FindJoint(Joint.Id);
		if (Prior == INDEX_NONE) continue;
		const FEAnimJoint& Previous = Rig.Joints[Prior];
		Joint.bPrivate = Previous.bPrivate;
		if (Rig.Joints.IsValidIndex(Previous.Mirror)) Joint.Mirror = Ref.FindBoneIndex(Rig.Joints[Previous.Mirror].Id);
	}
	for (const USkeletalMeshSocket* Source : Mesh->GetActiveSocketList())
	{
		if (!Source) continue;
		FEAnimSocket& Socket = Candidate->Sockets.AddDefaulted_GetRef();
		Socket.Id = Source->SocketName;
		Socket.Joint = Source->BoneName;
		Socket.Offset = FTransform(Source->RelativeRotation, Source->RelativeLocation, Source->RelativeScale);
	}
	// Sockets authored on the binding are not in the mesh. Keep the ones whose joint survived.
	for (const auto& Socket : Rig.Sockets)
		if (Candidate->FindJoint(Socket.Joint) != INDEX_NONE &&
			!Candidate->Sockets.ContainsByPredicate([&Socket](const auto& Row){ return Row.Id == Socket.Id; })) Candidate->Sockets.Add(Socket);
	if (!Candidate->Validate(Error)) return false;
	Rig.Modify();
	Rig.Joints = MoveTemp(Candidate->Joints);
	Rig.Sockets = MoveTemp(Candidate->Sockets);
	return true;
}

bool FEAnimImporter::Reimport(UEAnimMotionBank& Bank, FString& Error)
{
	if (!Bank.Rig)
	{
		Error = TEXT("Choose a rig before baking.");
		return false;
	}
	if (!Bank.Rig->Validate(Error)) return false;
	TStrongObjectPtr<USkeletalMesh> Mesh(EFAssets::Resolve(Bank.Rig->SourceMesh, TEXT("Extended Animation bank import")));
	if (!Mesh.IsValid() || Mesh->IsCompiling())
	{
		Error = TEXT("A compiled source mesh is required on the rig.");
		return false;
	}
	TStrongObjectPtr<UEAnimMotionBank> Candidate(NewObject<UEAnimMotionBank>());
	Candidate->Rig = Bank.Rig;
	Candidate->Parts = Bank.Parts;
	Candidate->Takes = Bank.Takes;
	for (FEAnimTake& Take : Candidate->Takes)
	{
		if (!EAnimImport::ReadClip(*Mesh, *Bank.Rig, Take, Error)) return false;
		Take.BakedSource = Take.Source.ToString();
	}
	if (!Candidate->Validate(*Bank.Rig, Error)) return false;
	Bank.Modify();
	Bank.Takes = MoveTemp(Candidate->Takes);
	return true;
}

#if WITH_DEV_AUTOMATION_TESTS
bool FEAnimImporter::ProjectTrialTake(UEAnimMotionBank& Bank, TArray<FName>& Omitted, FString& Error)
{
	Omitted.Reset();
	if (Bank.GetOutermost() != GetTransientPackage() || Bank.Takes.Num()!=1 || !Bank.Rig ||
		!Bank.Rig->Validate(Error)) return false;
	auto* Mesh = Bank.Rig->SourceMesh.Get();
	if (!Mesh || Mesh->IsCompiling()) return false;
	FEAnimTake Candidate = Bank.Takes[0];
	if (!EAnimImport::ReadClip(*Mesh,*Bank.Rig,Candidate,Error,&Omitted) ||
		!Candidate.Validate(*Bank.Rig,Error)) return false;
	Bank.Takes[0] = MoveTemp(Candidate);
	return true;
}
#endif

bool FEAnimImporter::Reimport(UEAnimPart& Part, FString& Error)
{
	TStrongObjectPtr<USkeletalMesh> Mesh(EFAssets::Resolve(Part.SourceMesh, TEXT("Extended Animation part import")));
	if (!Part.Rig || !Mesh.IsValid() || Mesh->IsCompiling() || Part.LOD < 0)
	{
		Error = TEXT("Choose a rig, compiled mesh and LOD.");
		return false;
	}
	if (!Part.Rig->Validate(Error)) return false;
	TStrongObjectPtr<UEAnimPart> Candidate(NewObject<UEAnimPart>());
	Candidate->LOD = Part.LOD;
	Candidate->Shape = Part.Shape;
	if (!EAnimImport::ReadGeometry(*Mesh, *Part.Rig, *Candidate, Error)) return false;
	Part.Modify();
	Part.RigSignature = Candidate->RigSignature;
	Part.Sections = MoveTemp(Candidate->Sections);
	Part.Vertices = MoveTemp(Candidate->Vertices);
	Part.Indices = MoveTemp(Candidate->Indices);
	Part.InverseBinds = MoveTemp(Candidate->InverseBinds);
	return true;
}

void FEAnimImporter::Publish(UObject* Asset)
{
	// Templates and generated pages become visible only after every member of the set validates.
	Asset->SetFlags(RF_Public | RF_Standalone);
	FAssetRegistryModule::AssetCreated(Asset);
	Asset->MarkPackageDirty();
}

bool FEAnimImporter::ExportPages(UEAnimMotionBank& Bank, FString& Message)
{
	const FString Package = Bank.GetOutermost()->GetName();
	if (!Bank.IsAsset() || !FPackageName::IsValidLongPackageName(Package, false))
	{
		Message = TEXT("Save the bank in a writable content folder before exporting pages.");
		return false;
	}
	if (!Bank.Rig || !Bank.Validate(*Bank.Rig, Message))
	{
		if (!Bank.Rig) Message = TEXT("Assign a rig before exporting pages.");
		return false;
	}
	IAssetTools& Tools = FAssetToolsModule::GetModule().Get();
	const FString Folder = Package + TEXT("_Visual/");
	FString SetPath, SetName;
	Tools.CreateUniqueAssetName(Folder + Bank.GetName(), TEXT("_PageSet"), SetPath, SetName);
	TStrongObjectPtr<UEAnimPageSet> Set(NewObject<UEAnimPageSet>(CreatePackage(*SetPath), *SetName, RF_Transactional));
	TArray<TStrongObjectPtr<UEAnimMotionPage>> Assets;
	auto Factory = [&](FName Take, int32 Page) -> UEAnimMotionPage*
	{
		const int32 Index = Bank.Takes.IndexOfByPredicate([Take](const FEAnimTake& T){ return T.Id == Take; });
		const FString Suffix = FString::Printf(TEXT("_T%d_P%d"), Index, Page);
		FString PagePath, PageName;
		Tools.CreateUniqueAssetName(SetPath, Suffix, PagePath, PageName);
		UEAnimMotionPage* Asset = NewObject<UEAnimMotionPage>(CreatePackage(*PagePath), *PageName, RF_Transactional);
		Assets.Emplace(Asset);
		return Asset;
	};
	if (!Set->Build(&Bank, Factory, Message)) return false;
	// Publish the immutable package set only after every payload and reference has been built.
	for (const auto& Asset : Assets) Publish(Asset.Get());
	Publish(Set.Get());
	Message = FString::Printf(TEXT("Created %d pages and %s. Choose Save All."), Assets.Num(), *SetPath);
	return true;
}
