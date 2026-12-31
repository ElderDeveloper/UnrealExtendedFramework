// Copyright Moon Punch Games. All Rights Reserved.

#include "Rendering/EAnimSurfaceComponent.h"
#include "Misc/EngineVersionComparison.h"
#include "Motion/EAnimMotion.h"
#include "Materials/Material.h"
#include "Engine/World.h"

struct FEAnimTraceChannel
{
	static constexpr int32 Capacity = 1024;
	FCriticalSection Lock;
	TArray<FEAnimPassTrace> Samples;
	uint64 LastSerial = 0;
	FEAnimStorageStats Storage;

	FEAnimTraceChannel() { Samples.Reserve(Capacity); }

	// The writer holds Lock through the entire fill. Never shift old samples under it.
	FEAnimPassTrace& AppendLocked()
	{
		const int32 Slot = int32(LastSerial % Capacity);
		if (Slot == Samples.Num()) Samples.AddDefaulted();
		auto& Sample = Samples[Slot];
		Sample.Serial = ++LastSerial;
		return Sample;
	}

	void Read(TArray<FEAnimPassTrace>& Out, uint64 AfterSerial)
	{
		Out.Reset();
		FScopeLock Guard(&Lock);
		const uint64 Last = LastSerial;
		if (AfterSerial >= Last) return;
		const int32 Count = int32(FMath::Min<uint64>(Samples.Num(), Last - AfterSerial));
		// Serial one occupies slot zero. A retained suffix can cross the end of the ring.
		const int32 Start = int32((Last - Count) % Capacity);
		const int32 First = FMath::Min(Count, Samples.Num() - Start);
		Out.Reserve(Count);
		Out.Append(Samples.GetData() + Start, First);
		if (First < Count) Out.Append(Samples.GetData(), Count - First);
	}
};

void UEAnimSurfaceComponent::ReadPasses(TArray<FEAnimPassTrace>& Out, uint64 AfterSerial) const
{
	if (TraceChannel) TraceChannel->Read(Out, AfterSerial);
	else Out.Reset();
}

#if WITH_DEV_AUTOMATION_TESTS && !UE_SERVER
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimPassTraceRingTest, "UnrealExtendedAnimation.Render.PassTraceRing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimPassTraceRingTest::RunTest(const FString&)
{
	FEAnimTraceChannel Channel;
	TArray<FEAnimPassTrace> Rows;
	constexpr int32 N = FEAnimTraceChannel::Capacity;
	auto CheckSuffix = [&](uint64 Cursor, uint64 First, int32 Count)
	{
		Channel.Read(Rows, Cursor);
		if (!TestEqual(FString::Printf(TEXT("Rows after %llu"), Cursor), Rows.Num(), Count)) return;
		for (int32 I = 0; I < Count; ++I)
		{
			if (Rows[I].Serial != First + I || Rows[I].Epoch != 2 * (First + I))
			{
				AddError(FString::Printf(TEXT("Unexpected pass at row %d after cursor %llu"), I, Cursor));
				break;
			}
		}
	};
	CheckSuffix(0, 0, 0);
	for (int32 I = 1; I <= N + 3; ++I)
	{
		FScopeLock Guard(&Channel.Lock);
		Channel.AppendLocked().Epoch = 2 * I;
	}
	CheckSuffix(0, 4, N);            // oldest three overwritten
	CheckSuffix(1, 4, N);            // cursor older than retained history
	CheckSuffix(N - 2, N - 1, 5);    // tail and head
	CheckSuffix(N, N + 1, 3);        // head only
	CheckSuffix(N + 2, N + 3, 1);
	CheckSuffix(N + 3, 0, 0);
	CheckSuffix(MAX_uint64, 0, 0);
	return !HasAnyErrors();
}
#endif

#if !UE_SERVER
#include "EAnimRender.h"
#include "Misc/App.h"
#include "Misc/Crc.h"
#include "RHI.h"
#include "PSOPrecache.h"
#include "RenderUtils.h"
#include "Rendering/Tests/EAnimSurfaceTest.h"
#include "Rendering/EAnimSurfaceStream.h"

namespace
{
	constexpr int32 MaxAddress = 1 << 24; // integer-valued float addresses in the pose upload
	constexpr int32 MaxJoints = 512;
	constexpr int32 MaxInstances = 16384;

	bool IsUnit(float W) { return W >= 0 && W <= 1; }

	FVector4f QuaternionRow(const FTransform& Transform)
	{
		const FQuat Q = Transform.GetRotation();
		return FVector4f(Q.X, Q.Y, Q.Z, Q.W);
	}

	void AppendTransform(TArray<FVector4f>& Rows, const FTransform& Transform, float W)
	{
		Rows.Add(QuaternionRow(Transform));
		Rows.Emplace(FVector3f(Transform.GetTranslation()), W);
		Rows.Emplace(FVector3f(Transform.GetScale3D()), 0);
	}

	bool IsSupportedMaterial(const UMaterialInterface* Material)
	{
		if (!Material || Material == UMaterial::GetDefaultMaterial(MD_Surface)) return true;
		const UMaterial* Base = Material->GetMaterial();
		const EBlendMode Blend = Material->GetBlendMode();
		return Base && Base->MaterialDomain == MD_Surface && (Blend == BLEND_Opaque || Blend == BLEND_Masked)
			&& Base->GetUsageByFlag(MATUSAGE_SkeletalMesh);
	}

	struct FTakeAddress
	{
		FEAnimTake Clock;
		int32 FirstTexel = 0;
		int32 Basis = 0;
	};
}

struct FEAnimSurfaceCache
{
	EAnimRender::FMesh Mesh;
	TUniquePtr<FEAnimSurfaceStream> Stream;
	EAnimRender::FFrame Frame;
	TMap<FName, FTakeAddress> Tracks;
	TArray<int32> InstanceIds;
	TArray<FEAnimSurfaceFrame> LastInputs;
	bool bShared = false;
	bool bReused = false;
	double PackMilliseconds = 0;
	FName MorphId;
	FName TextureTake;
	int32 Joints = 0;
	double Radius = 1;
	TArray<double> JointExtents;
	TMap<int32, FIntPoint> PartRanges;

	// An unchanged section may keep its previous actor and pose even when another
	// section receives new topology. Compare the complete packed representation.
	void PreserveSections(const FEAnimSurfaceCache& Previous, uint64 NewRevision)
	{
		Mesh.ViewStore = Previous.Mesh.ViewStore;
		const auto& Old = Previous.Mesh;
		const bool bSameBinding = Mesh.InverseBinds == Old.InverseBinds && Mesh.Rest == Old.Rest;
		for (int32 I = 0; I < Mesh.Sections.Num(); ++I)
		{
			auto& S = Mesh.Sections[I];
			S.HistorySince = NewRevision;
			if (!bSameBinding || !Old.Sections.IsValidIndex(I)) continue;
			const auto& Before = Old.Sections[I];
			if (S.NumTriangles != Before.NumTriangles || S.bMirrored != Before.bMirrored) continue;
			bool bSame = true;
			for (uint32 K = 0; K < S.NumTriangles * 3u && bSame; ++K)
			{
				const uint32 Index = Mesh.Indices[S.FirstIndex + K];
				const uint32 Prior = Old.Indices[Before.FirstIndex + K];
				bSame = Index == Prior && FMemory::Memcmp(&Mesh.Vertices[Index], &Old.Vertices[Prior],
					sizeof(EAnimRender::FVertex)) == 0;
			}
			if (bSame) S.HistorySince = Before.HistorySince;
		}
	}

	bool Build(const UEAnimMotionBank& Bank, const TArray<UEAnimPart*>& Parts, FString& Error)
	{
		const UEAnimRigBinding& Rig = *Bank.Rig;
		Joints = Rig.Joints.Num();
		if (Joints > MaxJoints || Parts.Num() > MaxAddress / (Joints * 3))
		{
			Error = TEXT("The direct surface supports up to 512 joints and 24-bit row offsets.");
			return false;
		}
		TArray<double> Reach, Scale, MinBasisScale;
		for (const FEAnimJoint& Joint : Rig.Joints)
		{
			AppendTransform(Mesh.Rest, Joint.Rest, Joint.Parent);
			Reach.Add(Joint.Rest.GetTranslation().Size());
			Scale.Add(Joint.Rest.GetScale3D().GetAbsMax());
			MinBasisScale.Add(Joint.Rest.GetScale3D().GetMin());
		}
		for (const FEAnimTake& Take : Bank.Takes)
		{
			if (!Stream && Mesh.Keys.Num() + 3LL * Take.KeyCount * Joints > MaxAddress)
			{
				Error = TEXT("Resident key bank exceeds the 24-bit direct surface address space.");
				return false;
			}
			FTakeAddress& Track = Tracks.Add(Take.Id);
			Track.Clock.Duration = Take.Duration;
			Track.Clock.Intervals = Take.Intervals;
			Track.Clock.KeyCount = Take.KeyCount;
			Track.Clock.bLoop = Take.bLoop;
			Track.Clock.bDuplicateEnd = Take.bDuplicateEnd;
			Track.Clock.RowsPerPage = Take.RowsPerPage;
			Track.FirstTexel = Stream ? Tracks.Num() : Mesh.Keys.Num();
			if (!Take.AdditiveBase.IsEmpty())
			{
				Track.Basis = Mesh.Rest.Num();
				for (int32 J = 0; J < Joints; ++J)
				{
					const FTransform& Basis = Take.AdditiveBase[J];
					AppendTransform(Mesh.Rest, Basis, 0);
					Reach[J] = FMath::Max(Reach[J], Basis.GetTranslation().Size());
					Scale[J] = FMath::Max(Scale[J], Basis.GetScale3D().GetAbsMax());
					MinBasisScale[J] = FMath::Min(MinBasisScale[J], Basis.GetScale3D().GetMin());
				}
			}
			for (int32 I = 0; I < Take.KeyCount * Joints; ++I)
			{
				const int32 J = I % Joints;
				FFloat16Color Offset = Take.Translations[I];
				Offset.A = FFloat16(float(Take.Presence[J] | (Take.Scales.IsEmpty() ? 8 : 0)));
				const FVector RestScale = Rig.Joints[J].Rest.GetScale3D();
				const FFloat16Color S = Take.Scales.IsEmpty()
					? FFloat16Color(FLinearColor(RestScale.X, RestScale.Y, RestScale.Z)) : Take.Scales[I];
				if (!Stream)
				{
					Mesh.Keys.Add(Take.Rotations[I]);
					Mesh.Keys.Add(Offset);
					Mesh.Keys.Add(S);
				}
				const FVector T = Rig.Joints[J].Rest.GetTranslation() + FVector(float(Offset.R), float(Offset.G), float(Offset.B));
				Reach[J] = FMath::Max(Reach[J], T.Size());
				Scale[J] = FMath::Max(Scale[J], FVector(float(S.R), float(S.G), float(S.B)).GetAbsMax());
			}
		}

		// Sum the maximum length of each link through parent scales. Additive translation can
		// cover the difference of two poses in addition to the current local translation.
		// A rig-space turn preserves every link length, so the same bound covers rotated descendants.
		for (int32 J = 0; J < Joints; ++J)
		{
			const int32 P = Rig.Joints[J].Parent;
			Reach[J] *= 3;
			Scale[J] *= FMath::Max(1.0, Scale[J] / MinBasisScale[J]);
			if (P >= 0)
			{
				Reach[J] = Reach[P] + Scale[P] * Reach[J];
				Scale[J] *= Scale[P];
			}
		}

		JointExtents.Init(0, Joints);
		for (const UEAnimPart* Part : Parts)
		{
			if (!Part->Shape.IsNone())
			{
				if (!MorphId.IsNone() && MorphId != Part->Shape)
				{
					Error = TEXT("The direct surface supports one semantic shape across compatible parts.");
					return false;
				}
				MorphId = Part->Shape;
			}
			const int32 BindOffset = Mesh.InverseBinds.Num();
			if (BindOffset + 3 * Joints > MaxAddress)
			{
				Error = TEXT("Part bind matrices exceed the surface row limit.");
				return false;
			}
			const int32 VertexOffset = Mesh.Vertices.Num();
			PartRanges.Add(VertexOffset, FIntPoint(Part->Vertices.Num(), Part->LOD));
			const int32 IndexOffset = Mesh.Indices.Num();
			for (const FMatrix44f& M : Part->InverseBinds)
			{
				for (int32 Col = 0; Col < 3; ++Col)
					Mesh.InverseBinds.Emplace(M.M[0][Col], M.M[1][Col], M.M[2][Col], M.M[3][Col]);
			}
			for (const FEAnimVertex& V : Part->Vertices)
			{
				EAnimRender::FVertex& Out = Mesh.Vertices.AddDefaulted_GetRef();
				Out.PositionAndBindOffset = FVector4f(V.Position, float(BindOffset));
				Out.TangentAndSign = FVector4f(V.Tangent, V.TangentSign);
				Out.NormalAndU = FVector4f(V.Normal, V.UV.X);
				Out.DeltaAndV = FVector4f(V.Delta, V.UV.Y);
				Out.NormalDelta = FVector4f(V.NormalDelta, 0);
				Out.TangentDelta = FVector4f(V.TangentDelta, 0);
				Out.Weights = V.Weights;
				Out.Joints = FVector4f(0, 0, 0, 0);
				// Additional quartets share the immutable bind SRV. Four-influence vertices
				// retain the same stream layout and need no extra buffer reads.
				for (int32 K = 0; K < FEAnimVertex::MaxInfluences; ++K)
				{
					if (V.GetWeight(K) <= 0) continue;
					const int32 J = V.GetJoint(K);
					if (K < 4)
					{
						Out.Joints[K] = float(J);
					}
					else
					{
						if (Out.TangentDelta.W == 0) Out.NormalDelta.W = float(Mesh.InverseBinds.Num());
						while (Out.TangentDelta.W < K / 4)
						{
							if (Mesh.InverseBinds.Num() + 2 > MaxAddress)
							{
								Error = TEXT("Skin influences exceed the surface row limit.");
								return false;
							}
							Mesh.InverseBinds.Emplace(0, 0, 0, 0);
							Mesh.InverseBinds.Add(Out.TangentDelta.W == 0 ? V.Weights2 : V.Weights3);
							Out.TangentDelta.W += 1;
						}
						Mesh.InverseBinds.Last(1)[K % 4] = float(J);
					}
					const FMatrix44f& Bind = Part->InverseBinds[J];
					const double Distance = FMath::Max(FVector3f(Bind.TransformPosition(V.Position)).Size(),
						FVector3f(Bind.TransformPosition(V.Position + V.Delta)).Size());
					Radius = FMath::Max(Radius, Reach[J] + Distance * Scale[J]);
					JointExtents[J] = FMath::Max(JointExtents[J], Distance);
				}
				// A rigid vertex with a translation-only bind needs no matrix
				// fetches. The unused indices carry the exact offset. Negative
				// marks this layout where a multi-weight vertex has a row index.
				if (Out.TangentDelta.W == 0 && V.Weights == FVector4f(1, 0, 0, 0))
				{
					const auto& M = Part->InverseBinds[V.Joints.X].M;
					if (M[0][0] == 1 && M[0][1] == 0 && M[0][2] == 0 &&
						M[1][0] == 0 && M[1][1] == 1 && M[1][2] == 0 &&
						M[2][0] == 0 && M[2][1] == 0 && M[2][2] == 1)
					{
						Out.Joints = FVector4f(V.Joints.X, M[3][0], M[3][1], M[3][2]);
						Out.NormalDelta.W = -1;
					}
				}
			}
			for (int32 I : Part->Indices) Mesh.Indices.Add(uint32(VertexOffset + I));
			for (const FEAnimSection& S : Part->Sections)
			{
				TSet<int32> Unique;
				for (int32 I = 0; I < S.NumTriangles * 3; ++I) Unique.Add(Part->Indices[S.FirstIndex + I]);
				Mesh.Sections.Add({uint32(IndexOffset + S.FirstIndex), uint32(S.NumTriangles), S.bMirrored, 0, uint32(Unique.Num())});
			}
		}
		if (!FMath::IsFinite(Radius) || Radius > WORLD_MAX)
		{
			Error = TEXT("The surface exceeds the supported world extent.");
			return false;
		}
		return true;
	}

	bool Bracket(FName Name, double Time, float W, FVector4f& Row, int32& Basis) const
	{
		int32 A, B;
		float Alpha;
		const FTakeAddress* Address = Tracks.Find(Name);
		if (!Address || !Address->Clock.Keys(Time, A, B, Alpha)) return false;
		const int32 Start = Address->FirstTexel;
		// A paged key's take and local key number identify it until both pages are resident.
		Row = Stream ? FVector4f(Start, A, Alpha, W) : FVector4f(Start + A * 3 * Joints, Start + B * 3 * Joints, Alpha, W);
		Basis = Address->Basis;
		return true;
	}

	bool BakePlaybackTexture(const UEAnimMotionBank& Bank, const TArray<UEAnimPart*>& Parts, FName Id, FString& Error)
	{
		const auto* Take = Bank.FindTake(Id);
		const int32 Width = Mesh.Vertices.Num() * 3;
		if (!Take || Stream || Width > 16384 || Take->KeyCount > 16384 || int64(Width) * Take->KeyCount > MaxAddress)
		{
			Error = TEXT("Texture playback needs one resident take and a texture within 16384 per axis and 16M texels.");
			return false;
		}
		TextureTake = Id;
		Mesh.TextureHeight = Take->KeyCount;
		Mesh.Texture.Reserve(Width * Take->KeyCount);
		TArray<FTransform> Locals, Components;
		for (int32 Key = 0; Key < Take->KeyCount; ++Key)
		{
			const double Time = Take->Duration * Key / FMath::Max(1, Take->Intervals);
			if (!Take->Sample(*Bank.Rig, Time, Locals) || !FEAnimMotion::BuildComponentPose(*Bank.Rig, Locals, Components))
			{
				Error = TEXT("Cannot sample this texture key.");
				return false;
			}
			for (const UEAnimPart* Part : Parts)
			{
				TArray<FMatrix> Skin;
				for (int32 J = 0; J < Joints; ++J)
					Skin.Add(FMatrix(Part->InverseBinds[J]) * Components[J].ToMatrixWithScale());
				for (const auto& V : Part->Vertices)
				{
					FMatrix W(ForceInit);
					for (int32 K = 0; K < FEAnimVertex::MaxInfluences; ++K)
					{
						const double Weight = V.GetWeight(K);
						if (Weight <= 0) continue;
						const FMatrix& M = Skin[V.GetJoint(K)];
						for (int32 R = 0; R < 4; ++R)
							for (int32 C = 0; C < 4; ++C) W.M[R][C] += M.M[R][C] * Weight;
					}
					const FVector P(W.TransformPosition(FVector(V.Position)));
					const FVector N = FVector(W.Inverse().GetTransposed().TransformVector(FVector(V.Normal))).GetSafeNormal();
					FVector T(W.TransformVector(FVector(V.Tangent)));
					T = (T - N * (T | N)).GetSafeNormal();
					if (!N.IsNormalized() || !T.IsNormalized() || P.ContainsNaN())
					{
						Error = TEXT("A singular vertex basis prevents texture playback.");
						return false;
					}
					Mesh.Texture.Emplace(FVector3f(P), W.Determinant() < 0 ? -V.TangentSign : V.TangentSign);
					Mesh.Texture.Emplace(FVector3f(T), 0);
					Mesh.Texture.Emplace(FVector3f(N), 0);
				}
			}
		}
		Mesh.Keys.Empty();
		return true;
	}

	bool Pack(TConstArrayView<FEAnimSurfaceFrame> Inputs, bool bShare, FBox& OutBounds, bool& bReset, FString& Error,
		bool bCollectBounds = false, bool* bInstanceBoundsChanged = nullptr)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(EAnim_Pack);
		if (Inputs.IsEmpty() || Inputs.Num() > MaxInstances || int64(Inputs.Num()) * Joints * 3 > MaxAddress)
		{
			Error = TEXT("Expected a non-empty cell within 16,384 instances and 24-bit joint palette offsets.");
			return false;
		}
		EAnimRender::FFrame Next;
		Next.JointCount = Joints;
		// An exact match to the last validated sequence proves uniqueness.
		bool bStableIds = Inputs.Num() == InstanceIds.Num();
		for (int32 I = 0; bStableIds && I < Inputs.Num(); ++I)
			bStableIds = Inputs[I].InstanceId == InstanceIds[I];
		TSet<int32> Seen;
		if (!bStableIds) Seen.Reserve(Inputs.Num());
		TMultiMap<uint32, int32> PoseBuckets;
		FBox Bounds(ForceInit);
		const int32 Stride = 4 + FMath::DivideAndRoundUp(Joints, 4);
		Next.InstanceCount = Inputs.Num();
		Next.Instances.Reserve(Inputs.Num() * 4);
		if (!bShare && TextureTake.IsNone()) Next.Poses.Reserve(Inputs.Num() * Stride);
		if (bCollectBounds) Next.InstanceBounds.Reserve(Inputs.Num());
		TArray<FVector4f> Garments;
		TArray<FVector4f> Pose;
		Pose.SetNumZeroed(Stride);
		bool bDefaultMask = false;
		bool bTeleport = false;
		for (int32 Slot = 0; Slot < Inputs.Num(); ++Slot)
		{
			const FEAnimSurfaceFrame& Input = Inputs[Slot];
			if (!Input.MorphId.IsNone() && Input.MorphId != MorphId)
			{
				Error = FString::Printf(TEXT("The active surface has no '%s' shape."), *Input.MorphId.ToString());
				return false;
			}
			const FVector S = Input.Placement.GetScale3D();
			const bool bRotate = Input.RotationJoint != INDEX_NONE;
			if (bRotate && (Input.RotationJoint < 0 || Input.RotationJoint >= Joints ||
				Input.RotationDelta.ContainsNaN() || !Input.RotationDelta.IsNormalized() ||
				Input.ContactWeight > 0 || !Input.ComponentPose.IsEmpty()))
			{
				Error = FString::Printf(TEXT("Instance %d needs a valid joint and unit rotation without contact or a private pose."), Input.InstanceId);
				return false;
			}
			bool bDuplicate = false;
			if (!bStableIds) Seen.Add(Input.InstanceId, &bDuplicate);
			if (bDuplicate || !Input.Placement.IsValid() || S.GetMin() <= 0 ||
				!IsUnit(Input.Weight) || !IsUnit(Input.Morph) || !IsUnit(Input.ContactWeight) ||
				Input.ContactTarget.ContainsNaN() || Input.ContactJoint < -1 || Input.ContactJoint >= Joints ||
				(Input.ContactWeight > 0 && Input.ContactJoint == INDEX_NONE) ||
				(!Input.Mask.IsEmpty() && Input.Mask.Num() != Joints))
			{
				Error = FString::Printf(TEXT("Invalid or duplicate instance %d, transform, weights, mask or contact."), Input.InstanceId);
				return false;
			}
			const int32 First = Inputs.Num() * 4 + Garments.Num();
			const int32 Count = Input.Garment.Num();
			FVector4f Range(0,0,0,0);
			if (Count > 0)
			{
				const FIntPoint* Part = PartRanges.Find(Input.GarmentFirst);
				if (Input.GarmentId.IsNone() || !Part || Part->X != Count || Part->Y != Input.GarmentLOD ||
					Count != Input.GarmentNormals.Num() || First + 2LL * Count > MaxAddress)
				{
					Error = TEXT("Garment requires a complete matching part, LOD and vertex range.");
					return false;
				}
				Range = FVector4f(First, Input.GarmentFirst, Count, 0);
				for (int32 G = 0; G < Count; ++G)
				{
					const FVector4f& P = Input.Garment[G];
					const FVector3f& N = Input.GarmentNormals[G];
					if (P.ContainsNaN() || !IsUnit(P.W) || N.ContainsNaN() || N.IsNearlyZero())
					{
						Error = TEXT("Invalid garment position, blend or normal.");
						return false;
					}
					Garments.Add(P);
					Garments.Emplace(N, 0);
					Bounds += Input.Placement.TransformPosition(FVector(P.X,P.Y,P.Z));
				}
			}
			if (LastInputs.IsValidIndex(Slot))
			{
				const auto& Prior = LastInputs[Slot];
				const bool bCompatible = Prior.InstanceId == Input.InstanceId && Prior.GarmentId == Input.GarmentId &&
					Prior.GarmentSignature == Input.GarmentSignature && Prior.GarmentFirst == Input.GarmentFirst &&
					Prior.GarmentLOD == Input.GarmentLOD && Prior.Garment.Num() == Count;
				bTeleport |= !bCompatible;
				// Include the prior rendered endpoint, including its own placement.
				// Render histories hold already mapped rows independently per view.
				if (bCompatible && !Input.bResetHistory)
					for (const auto& P : Prior.Garment)
						Bounds += Prior.Placement.TransformPosition(FVector(P.X, P.Y, P.Z));
			}
			bTeleport |= Input.bResetHistory;
			if (!TextureTake.IsNone())
			{
				int32 A, B;
				float Alpha;
				if (Input.Base != TextureTake || !Input.Overlay.IsNone() || Input.Morph > 0 || Input.ContactWeight > 0 || bRotate ||
					Count || !Input.ComponentPose.IsEmpty() || !Tracks.FindChecked(TextureTake).Clock.Keys(Input.BaseSeconds, A, B, Alpha))
				{
					Error = TEXT("Texture playback accepts only its baked take, source time and instance placement.");
					return false;
				}
				AppendTransform(Next.Instances, Input.Placement, 0);
				Next.Instances.Emplace(A, B, Alpha, -1);
				const FBox ActorBounds = FBox::BuildAABB(Input.Placement.GetTranslation(), FVector(Radius * S.GetMax()));
				Bounds += ActorBounds;
				if (bCollectBounds) Next.InstanceBounds.Add(ActorBounds);
				continue;
			}
			if (!Input.ComponentPose.IsEmpty())
			{
				if (Input.ComponentPose.Num() != Joints)
				{
					Error = TEXT("A component-space override must include every joint in binding order.");
					return false;
				}
				const int32 PrivateStart = Next.Poses.AddZeroed(Stride);
				Next.Poses[PrivateStart] = FVector4f(Next.Overrides.Num(), 0, -1, 0);
				double Extent = 0;
				for (int32 J = 0; J < Joints; ++J)
				{
					const FTransform& Transform = Input.ComponentPose[J];
					if (!Transform.IsValid() || Transform.GetScale3D().GetMin() <= 0)
					{
						Error = FString::Printf(TEXT("Invalid private transform on joint %d."), J);
						return false;
					}
					AppendTransform(Next.Overrides, Transform, 0);
					Extent = FMath::Max(Extent, Transform.GetTranslation().Size() + JointExtents[J] * Transform.GetScale3D().GetMax());
				}
				AppendTransform(Next.Instances, Input.Placement, float(Next.PoseCount++ * 3 * Joints));
				Next.Instances.Last().W = Input.Morph;
				Next.Instances.Add(Range);
				const FBox PrivateBounds = FBox::BuildAABB(Input.Placement.GetTranslation(), FVector(Extent * S.GetMax()));
				Bounds += PrivateBounds;
				if (bCollectBounds) Next.InstanceBounds.Add(PrivateBounds);
				continue;
			}
			int32 Basis;
			if (!Bracket(Input.Base, Input.BaseSeconds, 1, Pose[0], Basis) ||
				(!Input.Overlay.IsNone() && !Bracket(Input.Overlay, Input.OverlaySeconds, Input.Weight, Pose[1], Basis)))
			{
				Error = FString::Printf(TEXT("Missing take or invalid source clock (%s, %s)."), *Input.Base.ToString(), *Input.Overlay.ToString());
				return false;
			}
			if (Input.Overlay.IsNone()) Pose[1] = FVector4f(0,0,0,0);
			// Share the goal row. -1 disables it, nonnegative indices translate, -2 - joint rotates.
			if (bRotate)
			{
				const FQuat& Q = Input.RotationDelta;
				Pose[2] = FVector4f(Q.X, Q.Y, Q.Z, Q.W);
			}
			else Pose[2] = FVector4f(FVector3f(Input.ContactTarget), Input.ContactWeight);
			Pose[3] = FVector4f(bRotate ? -2 - Input.RotationJoint : Input.ContactJoint, Input.bAdditive ? Basis : -1, 0, 0);
			// Consecutive unmasked instances use identical mask rows.
			const bool bWriteMask = !Input.Mask.IsEmpty() || !bDefaultMask;
			bDefaultMask = Input.Mask.IsEmpty();
			for (int32 J = 0; bWriteMask && J < Joints; ++J)
			{
				const float Value = bDefaultMask ? 1 : Input.Mask[J];
				if (!IsUnit(Value))
				{
					Error = TEXT("Mask samples must be finite and within [0, 1].");
					return false;
				}
				Pose[4 + J / 4][J % 4] = Value;
			}

			// Hashing is only an index. Placement, face weight and history remain instance-owned.
			int32 Index = INDEX_NONE;
			if (bShare)
			{
				const int32 Bytes = Stride * sizeof(FVector4f);
				const uint32 Hash = FCrc::MemCrc32(Pose.GetData(), Bytes);
				for (auto It = PoseBuckets.CreateConstKeyIterator(Hash); It; ++It)
				{
					if (FMemory::Memcmp(Pose.GetData(), &Next.Poses[It.Value() * Stride], Bytes) == 0)
					{
						Index = It.Value();
						break;
					}
				}
				if (Index == INDEX_NONE) PoseBuckets.Add(Hash, Next.PoseCount);
			}
			if (Index == INDEX_NONE)
			{
				Index = Next.PoseCount++;
				Next.Poses.Append(Pose);
			}
			AppendTransform(Next.Instances, Input.Placement, float(Index * 3 * Joints));
			Next.Instances.Last().W = Input.Morph;
			Next.Instances.Add(Range);
			const double Offset = Input.ContactWeight > 0 ? Input.ContactTarget.Size() * Input.ContactWeight : 0.;
			const double R = (Radius + Offset) * S.GetMax();
			const FBox ActorBounds = FBox::BuildAABB(Input.Placement.GetTranslation(), FVector(R));
			Bounds += ActorBounds;
			if (bCollectBounds) Next.InstanceBounds.Add(ActorBounds);
		}
		Next.Instances.Append(Garments);
		if (!Garments.IsEmpty()) Next.InstanceBounds.Reset();
		if (Stream && !Stream->Prepare(Inputs, Next, Error)) return false;
		// Identical immutable packets need neither a fresh upload nor a solve. Keep
		// clocks up to date for subsequent rebinds and never skip a streaming pump.
		bReused = !Stream && !bTeleport && bStableIds && Frame.InstanceBounds.Num() == Next.InstanceBounds.Num() &&
			Frame.Poses == Next.Poses &&
			Frame.Instances == Next.Instances && Frame.Overrides == Next.Overrides;
		bReset |= bTeleport || !bStableIds;
		if (!bStableIds)
		{
			InstanceIds.SetNumUninitialized(Inputs.Num());
			for (int32 I = 0; I < Inputs.Num(); ++I) InstanceIds[I] = Inputs[I].InstanceId;
		}
		if (bStableIds && LastInputs.Num() == Inputs.Num())
		{
			// Assign into existing slots so persistent masks and private poses
			// keep their storage. Drop allocations when payloads get smaller.
			for (int32 I = 0; I < Inputs.Num(); ++I)
			{
				auto& Old = LastInputs[I];
				const auto& New = Inputs[I];
				if (Old.Mask.Num() > New.Mask.Num()) Old.Mask.Empty();
				if (Old.ComponentPose.Num() > New.ComponentPose.Num()) Old.ComponentPose.Empty();
				if (Old.Garment.Num() > New.Garment.Num()) Old.Garment.Empty();
				if (Old.GarmentNormals.Num() > New.GarmentNormals.Num()) Old.GarmentNormals.Empty();
				Old = New;
			}
		}
		else
		{
			LastInputs.Reset();
			LastInputs.Append(Inputs.GetData(), Inputs.Num());
		}
		bShared = bShare;
		// Both sets of bounds are still available before publishing the new packet.
		if (bInstanceBoundsChanged) *bInstanceBoundsChanged = !bReused && Frame.InstanceBounds != Next.InstanceBounds;
		if (!bReused) Frame = MoveTemp(Next);
		OutBounds = Bounds;
		return true;
	}
};

#if WITH_DEV_AUTOMATION_TESTS
bool EAnimSurfaceTest::Pack(const UEAnimMotionBank& Bank, UEAnimPart* Part, const TArray<FEAnimSurfaceFrame>& Frames,
	bool bShare, EAnimRender::FMesh& OutMesh, EAnimRender::FFrame& OutFrame, FString& Error)
{
	FEAnimSurfaceCache Fixture;
	FBox Bounds(ForceInit);
	bool bReset = false;
	if (!Fixture.Build(Bank, {Part}, Error) || !Fixture.Pack(Frames, bShare, Bounds, bReset, Error)) return false;
	OutMesh = MoveTemp(Fixture.Mesh);
	OutFrame = MoveTemp(Fixture.Frame);
	return true;
}
#endif
#endif

UEAnimSurfaceComponent::UEAnimSurfaceComponent()
{
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);
	PrimaryComponentTick.bCanEverTick = false;
	bWantsOnUpdateTransform = true;
	CastShadow = true;
}

FEAnimStorageStats UEAnimSurfaceComponent::ReadStorageStats() const
{
	check(IsInGameThread());
	FEAnimStorageStats S;
#if !UE_SERVER
	if (TraceChannel)
	{
		FScopeLock Guard(&TraceChannel->Lock);
		S = TraceChannel->Storage;
		S.TraceBytes = sizeof(FEAnimTraceChannel) + TraceChannel->Samples.GetAllocatedSize();
	}
	if (Cache)
	{
		const auto& Mesh = Cache->Mesh;
		const auto& Packet = Cache->Frame;
		S.CacheBytes = sizeof(*this) + ActiveParts.GetAllocatedSize() + SectionMaterials.GetAllocatedSize() +
			sizeof(FEAnimSurfaceCache) + Cache->Tracks.GetAllocatedSize() + Cache->InstanceIds.GetAllocatedSize() +
			Cache->LastInputs.GetAllocatedSize() + Cache->JointExtents.GetAllocatedSize() + Cache->PartRanges.GetAllocatedSize() +
			Mesh.Vertices.GetAllocatedSize() + Mesh.Indices.GetAllocatedSize() + Mesh.Sections.GetAllocatedSize() +
			Mesh.InverseBinds.GetAllocatedSize() + Mesh.Rest.GetAllocatedSize() + Mesh.Keys.GetAllocatedSize() +
			Mesh.Texture.GetAllocatedSize() + Packet.Instances.GetAllocatedSize() + Packet.InstanceBounds.GetAllocatedSize() +
			Packet.Poses.GetAllocatedSize() + Packet.Overrides.GetAllocatedSize();
		for (const auto& Input : Cache->LastInputs)
			S.CacheBytes += Input.Mask.GetAllocatedSize() + Input.ComponentPose.GetAllocatedSize() +
				Input.Garment.GetAllocatedSize() + Input.GarmentNormals.GetAllocatedSize();
		if (Cache->Stream) S.StreamBytes = Cache->Stream->MetadataBytes();
	}
#endif
	return S;
}

FEAnimSurfaceStats UEAnimSurfaceComponent::ReadSurfaceStats() const
{
	FEAnimSurfaceStats Result;
#if !UE_SERVER
	if (Cache)
	{
		const EAnimRender::FFrame& Frame = Cache->Frame;
		Result.Revision = Frame.Revision;
		Result.Instances = Frame.InstanceCount;
		Result.Poses = Frame.PoseCount;
		Result.PrivatePoses = Frame.Overrides.Num() / (3 * Frame.JointCount);
		Result.bReused = Cache->bReused;
		Result.UploadBytes = Cache->bReused ? 0 : Frame.UploadBytes();
		Result.PaletteBytes = Frame.PoseCount * Frame.JointCount * 3 * sizeof(FVector4f);
		Result.TextureBytes = int64(Cache->Mesh.Texture.Num()) * sizeof(FVector4f);
		Result.Vertices = Cache->Mesh.Vertices.Num();
		Result.Triangles = Cache->Mesh.Indices.Num() / 3;
		Result.Bins = Cache->Mesh.Sections.Num();
		Result.bPaged = Frame.Pages.IsValid();
		Result.bFallback = Cache->Stream && !Frame.Pages &&
			Cache->LastInputs.ContainsByPredicate([](const auto& Input) { return Input.ComponentPose.IsEmpty(); });
		Result.PackMilliseconds = Cache->PackMilliseconds;
	}
#endif
	return Result;
}

bool UEAnimSurfaceComponent::DrainPageReads(FString& Error)
{
	Error.Reset();
#if !UE_SERVER
	if (Cache && Cache->Stream) return Cache->Stream->Drain(Cache->LastInputs, Cache->Frame, Error);
#endif
	return true;
}

bool UEAnimSurfaceComponent::Configure(UEAnimMotionBank* Bank, const TArray<UEAnimPart*>& Parts, FString& Error)
{
	return ConfigureInternal(Bank, Parts, nullptr, 0, Error);
}

bool UEAnimSurfaceComponent::ConfigurePaged(UEAnimPageSet* Pages, const TArray<UEAnimPart*>& Parts, int64 PageBudgetBytes, FString& Error)
{
#if !UE_SERVER
	if (IsValid(Pages) && FApp::CanEverRender() && !GUsingNullRHI)
		return ConfigureInternal(Pages->Bank, Parts, Pages, PageBudgetBytes, Error);
#endif
	Error = TEXT("A page set and active renderer are required for paged drawing.");
	return false;
}

int32 UEAnimSurfaceComponent::ResidentPageCount() const
{
#if !UE_SERVER
	if (Cache && Cache->Stream) return Cache->Stream->Resident();
#endif
	return 0;
}

FEAnimPageStats UEAnimSurfaceComponent::ReadPageStats() const
{
#if !UE_SERVER
	if (Cache && Cache->Stream) return Cache->Stream->Stats();
#endif
	return {};
}

bool UEAnimSurfaceComponent::ConfigureInternal(UEAnimMotionBank* Bank, const TArray<UEAnimPart*>& Parts, UEAnimPageSet* Pages, int64 Budget, FString& Error)
{
#if UE_SERVER
	Error = TEXT("The surface renderer is unavailable on dedicated servers.");
	return false;
#else
	Error.Reset();
	if (!IsValid(Bank) || !IsValid(Bank->Rig) || Parts.IsEmpty())
	{
		Error = TEXT("A rig, baked bank and at least one drawable part are required.");
		return false;
	}
	if (!Bank->Validate(*Bank->Rig, Error)) return false;
#if UE_VERSION_OLDER_THAN(5, 8, 0)
	const bool bSupportsGPUScene = UseGPUScene(GMaxRHIShaderPlatform, GMaxRHIFeatureLevel);
#elif UE_VERSION_OLDER_THAN(5, 9, 0)
	const bool bSupportsGPUScene = UseGPUScene(GMaxRHIShaderPlatform);
#else
	const bool bSupportsGPUScene = GMaxRHIFeatureLevel >= ERHIFeatureLevel::SM5;
#endif
	if (bGPUScene && (bIndirect || CastShadow || !bSupportsGPUScene))
	{
		Error = TEXT("GPU Scene requires a supporting RHI and a non-shadow cell without explicit indirect arguments.");
		return false;
	}
	TArray<TObjectPtr<UMaterialInterface>> Materials;
	int64 Vertices = 0, Indices = 0;
	for (const UEAnimPart* Part : Parts)
	{
		if (!IsValid(Part))
		{
			Error = TEXT("A requested part is unavailable.");
			return false;
		}
		if (!Part->Validate(*Bank->Rig, Error)) return false;
		Vertices += Part->Vertices.Num();
		Indices += Part->Indices.Num();
		for (const FEAnimSection& S : Part->Sections)
		{
			if (!IsSupportedMaterial(S.Material))
			{
				Error = FString::Printf(TEXT("%s requires an opaque or masked surface material with Skeletal Mesh usage."), *S.Id.ToString());
				return false;
			}
			Materials.Add(S.Material);
		}
	}
	if (Materials.IsEmpty() || Vertices * sizeof(EAnimRender::FVertex) >= MAX_int32 || Indices * 4 >= MAX_int32)
	{
		Error = TEXT("Invalid surface or geometry larger than the supported buffer size.");
		return false;
	}
	auto Staged = MakeShared<FEAnimSurfaceCache>();
	if (Pages)
	{
		Staged->Stream = MakeUnique<FEAnimSurfaceStream>();
		if (!Staged->Stream->Open(GetWorld(), Pages, Budget, Error)) return false;
	}
	if (!Staged->Build(*Bank, Parts, Error)) return false;
	if (!TexturePlaybackTake.IsNone() && !Staged->BakePlaybackTexture(*Bank, Parts, TexturePlaybackTake, Error)) return false;
	// The cell owns pending diagnostics across bank replacement. An incompatible
	// binding still resets history with the initial packet below.
	if (Cache) Staged->Mesh.ViewStore = Cache->Mesh.ViewStore;
	FEAnimSurfaceFrame Initial;
	Initial.Base = TexturePlaybackTake.IsNone() ? Bank->Takes[0].Id : TexturePlaybackTake;
	if (Bank == ActiveBank && Cache.IsValid() && Cache->Joints == Staged->Joints &&
		Cache->TextureTake == TexturePlaybackTake && Staged->Mesh.Texture == Cache->Mesh.Texture)
	{
		// Swapping a part must not restart a source clock.
		Staged->PreserveSections(*Cache, Revision + 1);
		Staged->InstanceIds = Cache->InstanceIds;
		if (!Staged->Pack(Cache->LastInputs, Cache->bShared, CellBounds, bPendingReset, Error, bGPUScene || (bCullPerView && !CastShadow))) return false;
	}
	else if (!Staged->Pack(MakeArrayView(&Initial, 1), false, CellBounds, bPendingReset, Error, bGPUScene)) return false;
	ActiveBank = Bank;
	ActiveParts.Reset();
	for (UEAnimPart* Part : Parts) ActiveParts.Add(Part);
	SectionMaterials = MoveTemp(Materials);
	Cache = MoveTemp(Staged);
	Cache->Frame.Revision = ++Revision;
	if (IsRegistered() && FApp::CanEverRender() && !GUsingNullRHI)
	{
		if (TexturePlaybackTake.IsNone()) EAnimRender::RequestComputePipelines(SurfaceCacheBudgetBytes>0);
		PrecachePSOs();
	}
	MarkRenderStateDirty();
	UpdateBounds();
	return true;
#endif
}

bool UEAnimSurfaceComponent::SubmitFrame(const FEAnimSurfaceFrame& Frame, FString& Error)
{
	return SubmitBatch({Frame}, false, Error);
}

bool UEAnimSurfaceComponent::SubmitBatch(const TArray<FEAnimSurfaceFrame>& Frames, bool bShareExactPoses, FString& Error)
{
#if UE_SERVER
	Error = TEXT("The surface renderer is unavailable on dedicated servers.");
	return false;
#else
	Error.Reset();
	if (!Cache.IsValid())
	{
		Error = TEXT("Configure a bank and parts before submitting surface frames.");
		return false;
	}
	const FBox Previous = CellBounds;
	const double Started = FPlatformTime::Seconds();
	if (bGPUScene && (CastShadow || bIndirect ||
		Frames.ContainsByPredicate([](const auto& Input) { return !Input.Garment.IsEmpty(); })))
	{
		Error = TEXT("GPU Scene cells require fixed geometry without shadows, garment overrides or explicit indirect arguments.");
		return false;
	}
	bool bInstanceBoundsChanged = false;
	if (!Cache->Pack(Frames, bShareExactPoses, CellBounds, bPendingReset, Error, bGPUScene || (bCullPerView && !CastShadow),
		bGPUScene ? &bInstanceBoundsChanged : nullptr)) return false;
	Cache->PackMilliseconds = (FPlatformTime::Seconds() - Started) * 1000.0;
	if (!Previous.Equals(CellBounds, 0.0))
	{
		UpdateBounds();
		MarkRenderTransformDirty();
	}
	if (!Cache->bReused)
	{
		Cache->Frame.Revision = ++Revision;
		// The engine owns its instance table for this proxy's lifetime. Replace
		// the proxy only when the conservative per-slot coverage changes.
		if (bInstanceBoundsChanged) MarkRenderStateDirty();
		else MarkRenderDynamicDataDirty();
	}
	return true;
#endif
}

FPrimitiveSceneProxy* UEAnimSurfaceComponent::CreateSceneProxy()
{
#if !UE_SERVER
	if (Cache.IsValid() && FApp::CanEverRender() && !GUsingNullRHI && GetWorld()->GetFeatureLevel() >= ERHIFeatureLevel::SM5)
	{
		// UPrimitiveComponent requests a render state refresh when compilation finishes.
		// Keep the latest packet and its reset flag intact until the proxy can draw it.
		if (CheckPSOPrecachingAndBoostPriority() &&
			GetPSOPrecacheProxyCreationStrategy() == EPSOPrecacheProxyCreationStrategy::DelayUntilPSOPrecached)
			return nullptr;

		EAnimRender::FFrame Initial = Cache->Frame;
		Initial.bResetHistory = bPendingReset;
		if (!Cache->Mesh.ViewStore) Cache->Mesh.ViewStore = EAnimRender::MakeViewStore();
		bPendingReset = false;
		EAnimRender::FMesh Geometry(Cache->Mesh);
		Geometry.bIndirect = bIndirect;
		Geometry.bGPUScene = bGPUScene;
		Geometry.SurfaceCacheBudgetBytes = FMath::Clamp<int64>(SurfaceCacheBudgetBytes, 0, 512LL * 1024 * 1024);
		if (bTracePasses)
		{
			if (!TraceChannel) TraceChannel = MakeShared<FEAnimTraceChannel, ESPMode::ThreadSafe>();
			if (bTraceResidency)
			{
				Geometry.ObserveStorage = MakeShared<TFunction<void(const EAnimRender::FStorageSample&)>, ESPMode::ThreadSafe>(
					[Channel = TraceChannel](const EAnimRender::FStorageSample& Event)
				{
					FScopeLock Guard(&Channel->Lock);
					auto& S = Channel->Storage;
					++S.Published;
					S.bUnsupported |= !Event.bSupported;
					S.Revision = Event.Revision;
					S.PeakProxyBytes = FMath::Max(S.PeakProxyBytes, Event.ProxyBytes);
					S.PeakImmutableBytes = FMath::Max(S.PeakImmutableBytes, Event.ImmutableBytes);
					S.PeakRetainedBytes = FMath::Max(S.PeakRetainedBytes, Event.RetainedBytes);
					S.PeakTransientBytes = FMath::Max(S.PeakTransientBytes, Event.TransientBytes);
					S.IssuedGPUBytes += Event.IssuedBytes + Event.TransientBytes;
					S.IssuedUploadBytes += Event.UploadBytes;
					S.IssuedPacketBytes += Event.PacketBytes;
				});
			}
			Geometry.Observe = MakeShared<TFunction<void(const EAnimRender::FPassEvent&)>, ESPMode::ThreadSafe>(
				[Channel = TraceChannel](const EAnimRender::FPassEvent& Event)
			{
				FScopeLock Guard(&Channel->Lock);
				auto& S = Channel->AppendLocked();
				S.Epoch = Event.Epoch;
				S.PreviousEpoch = Event.PreviousEpoch;
				S.Revision = Event.Revision;
				S.PreviousRevision = Event.PreviousRevision;
				S.ViewKey = Event.ViewKey;
				S.Shader = Event.Shader;
				S.bCapture = Event.bCapture;
				S.bCameraCut = Event.bCameraCut;
				S.bReadsPrevious = Event.bReadsPrevious;
				S.bVerified = Event.bVerified;
				S.Instances = Event.Instances;
				S.Poses = Event.Poses;
				S.UploadBytes = Event.UploadBytes;
				S.Triangles = Event.Triangles;
				S.Vertices = Event.Vertices;
				S.bIndirect = Event.bIndirect;
				S.bGPUScene = Event.bGPUScene;
				S.SurfaceBytes = Event.SurfaceBytes;
				S.WorkingBytes = Event.WorkingBytes;
			});
		}
		return EAnimRender::CreateProxy(this, MoveTemp(Geometry), MoveTemp(Initial));
	}
#endif
	return nullptr;
}

void UEAnimSurfaceComponent::OnUpdateTransform(EUpdateTransformFlags Flags, ETeleportType Teleport)
{
	Super::OnUpdateTransform(Flags, Teleport);
	if (bGPUScene && SceneProxy) MarkRenderStateDirty();
	if (Teleport != ETeleportType::None)
	{
		++TeleportSerial;
		bPendingReset = true;
		if (SceneProxy)
		{
			// A queued transform update can restore the old world matrix
			// after a velocity reset. Start the new proxy at the destination
			// and publish the reset pose with it. Ordinary motion keeps its proxy.
			ResetSceneVelocity();
			MarkRenderStateDirty();
		}
	}
}

void UEAnimSurfaceComponent::SendRenderDynamicData_Concurrent()
{
	Super::SendRenderDynamicData_Concurrent();
#if !UE_SERVER
	if (SceneProxy && Cache.IsValid())
	{
		EAnimRender::FFrame Frame = Cache->Frame;
		Frame.bResetHistory = bPendingReset;
		bPendingReset = false;
		EAnimRender::QueueFrame(SceneProxy, MoveTemp(Frame));
	}
#endif
}

FBoxSphereBounds UEAnimSurfaceComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	return FBoxSphereBounds(CellBounds).TransformBy(LocalToWorld);
}

int32 UEAnimSurfaceComponent::GetNumMaterials() const { return SectionMaterials.Num(); }

void UEAnimSurfaceComponent::CollectPSOPrecacheData(const FPSOPrecacheParams& Params, FMaterialInterfacePSOPrecacheParamsList& OutParams)
{
#if !UE_SERVER
	if (!Cache.IsValid()) return;
	for (int32 Index = 0; Index < GetNumMaterials(); ++Index)
	{
		FMaterialInterfacePSOPrecacheParams Request;
		Request.MaterialInterface = GetMaterial(Index);
		Request.PSOPrecacheParams = Params;
		Request.PSOPrecacheParams.bSkinnedMesh = true;
		Request.PSOPrecacheParams.bReverseCulling ^= Cache->Mesh.Sections[Index].bMirrored;
		Request.VertexFactoryDataList.Emplace(EAnimRender::GetSurfaceFactoryType(bGPUScene));
		AddMaterialInterfacePSOPrecacheParamsToList(Request, OutParams);
	}
#endif
}

UMaterialInterface* UEAnimSurfaceComponent::GetMaterial(int32 ElementIndex) const
{
#if !UE_SERVER
	if (UMaterialInterface* Override = Super::GetMaterial(ElementIndex))
	{
		if (IsSupportedMaterial(Override)) return Override;
	}
	if (SectionMaterials.IsValidIndex(ElementIndex) && SectionMaterials[ElementIndex]) return SectionMaterials[ElementIndex];
#endif
	return UMaterial::GetDefaultMaterial(MD_Surface);
}

bool UEAnimSurfaceComponent::ConfigureExample(FString& Error)
{
#if UE_SERVER
	Error = TEXT("The surface renderer is unavailable on dedicated servers.");
	return false;
#else
	UEAnimRigBinding* Rig = NewObject<UEAnimRigBinding>(this);
	UEAnimMotionBank* Bank = NewObject<UEAnimMotionBank>(this);
	UEAnimPart* Part = NewObject<UEAnimPart>(this);
	return FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) &&
		FEAnimMotion::MakeFixturePart(*Rig, *Part, Error) && Configure(Bank, {Part}, Error);
#endif
}

void UEAnimSurfaceComponent::PlayExample(double TimeSeconds)
{
	if (!ActiveBank || !ActiveBank->Rig || !FMath::IsFinite(TimeSeconds)) return;
	FEAnimSurfaceFrame Sample;
	Sample.Base = TEXT("move");
	Sample.BaseSeconds = TimeSeconds;
	Sample.Overlay = TEXT("reach");
	Sample.OverlaySeconds = 0.5 - 0.5 * FMath::Cos(TimeSeconds * UE_DOUBLE_PI);
	Sample.Weight = 1;
	Sample.Morph = float(Sample.OverlaySeconds);
	Sample.ContactJoint = ActiveBank->Rig->FindJoint(TEXT("hand_r"));
	Sample.ContactTarget = FVector(47, 23, 115);
	Sample.ContactWeight = float(FMath::SmoothStep(0.35, 0.45, Sample.OverlaySeconds) *
		(1 - FMath::SmoothStep(0.65, 0.75, Sample.OverlaySeconds)));
	for (const FEAnimJoint& Joint : ActiveBank->Rig->Joints)
		Sample.Mask.Add(Joint.Id == TEXT("upper_arm_r") || Joint.Id == TEXT("hand_r") ? 1.0f : 0.0f);
	FString Error;
	SubmitFrame(Sample, Error);
}
