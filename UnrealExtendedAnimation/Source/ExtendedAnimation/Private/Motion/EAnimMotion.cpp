// Copyright Moon Punch Games. All Rights Reserved.

#include "Motion/EAnimMotion.h"

#include "Misc/Crc.h"
#include "Serialization/Archive.h"

namespace EAnimMotionPrivate
{
	constexpr int32 MaxTexels = 1 << 25;
	constexpr double HalfMax = 65504.0;
	constexpr uint32 ExporterVersion = 1;

	static bool Supported(const FTransform& T)
	{
		return !T.ContainsNaN() && T.IsRotationNormalized() && T.GetScale3D().GetMin() > UE_SMALL_NUMBER;
	}

	// FTransform's alignment padding and FName's in-process index are not stable across cooks.
	static uint32 HashTransform(const FTransform& T, uint32 CRC)
	{
		CRC = FCrc::TypeCrc32(T.GetRotation(), CRC);
		CRC = FCrc::TypeCrc32(T.GetTranslation(), CRC);
		return FCrc::TypeCrc32(T.GetScale3D(), CRC);
	}

	static uint32 HashPayload(const FEAnimTake& Take)
	{
		uint32 Hash = FCrc::TypeCrc32(Take.Version);
		Hash = FCrc::TypeCrc32(Take.RigSignature, Hash);
		Hash = FCrc::TypeCrc32(Take.bLoop, Hash);
		Hash = FCrc::TypeCrc32(Take.RootPolicy, Hash);
		Hash = FCrc::TypeCrc32(Take.CropStart, Hash);
		Hash = FCrc::TypeCrc32(Take.CropEnd, Hash);
		Hash = FCrc::TypeCrc32(Take.Duration, Hash);
		Hash = FCrc::TypeCrc32(Take.RowsPerPage, Hash);
		Hash = FCrc::TypeCrc32(Take.KeyCount, Hash);
		Hash = FCrc::TypeCrc32(Take.Intervals, Hash);
		Hash = FCrc::TypeCrc32(Take.bDuplicateEnd, Hash);
		Hash = FCrc::MemCrc32(Take.Presence.GetData(), Take.Presence.Num(), Hash);
		for (const FEAnimPlane* Plane : { &Take.Rotations, &Take.Translations, &Take.Scales })
		{
			if (Plane->Num()) Hash = FCrc::MemCrc32(Plane->GetData(), Plane->Num() * sizeof(FFloat16Color), Hash);
		}
		for (const FTransform& Travel : Take.RootTravel) Hash = HashTransform(Travel, Hash);
		return Hash;
	}

	static FVector XYZ(const FFloat16Color& Packed)
	{
		const FLinearColor C = Packed.GetFloats();
		return FVector(C.R, C.G, C.B);
	}

	static FQuat Rotation(const FFloat16Color& Packed)
	{
		const FLinearColor C = Packed.GetFloats();
		// Match the GPU sampler, including at interpolation midpoints.
		return FQuat(C.R, C.G, C.B, C.A).GetNormalized();
	}

	// All consumers normalize a quaternion before blending, so scaled versions
	// represent exactly the same rotation. At bake time choose the half-float
	// encoding with the least angular error. Keep the ordinary value on ties.
	static FFloat16Color EncodePreciseRotation(const FQuat& Q)
	{
		const FQuat Unit = Q.GetNormalized();
		FFloat16Color Best(FLinearColor(float(Unit.X), float(Unit.Y), float(Unit.Z), float(Unit.W)));
		double Error = (Rotation(Best) - Unit).SizeSquared();
		if (Error < 1.e-16) return Best;
		for (int32 I = -64; I <= 64; ++I)
		{
			const FQuat Candidate = Unit * (1. + I / 1024.);
			const FFloat16Color Texel(FLinearColor(float(Candidate.X),float(Candidate.Y),float(Candidate.Z),float(Candidate.W)));
			const double Loss = (Rotation(Texel) - Unit).SizeSquared();
			if (Loss < Error)
			{
				Error = Loss;
				Best = Texel;
				if (Error < 1.e-16) break;
			}
		}
		return Best;
	}

	static FQuat Blend(FQuat A, FQuat B, double Weight)
	{
		// Explicit hemisphere alignment before interpolation also handles opposite signed identical keys.
		if ((A | B) < 0.0) B = B * -1.0;
		return (A * (1.0 - Weight) + B * Weight).GetNormalized();
	}

	static FFloat16Color Encode(const FVector& V)
	{
		return FFloat16Color(FLinearColor(float(V.X), float(V.Y), float(V.Z), 0));
	}

	static bool ValidLayout(const FEAnimTake& Take, int32 Joints)
	{
		if (Take.Version != FEAnimTake::LayoutVersion || Joints <= 0 || Take.Presence.Num() != Joints ||
			Take.KeyCount < 1 || Take.KeyCount > MaxTexels / Joints) return false;
		const int32 Count = Take.KeyCount * Joints;
		return Take.Rotations.Num() == Count && Take.Translations.Num() == Count &&
			(Take.Scales.IsEmpty() || Take.Scales.Num() == Count);
	}

	static FTransform IncludeChannels(const FTransform& Local, const FTransform& Rest, uint8 Channels)
	{
		return FTransform(
			(Channels & FEAnimTake::Rotation) ? Local.GetRotation() : Rest.GetRotation(),
			(Channels & FEAnimTake::Translation) ? Local.GetTranslation() : Rest.GetTranslation(),
			(Channels & FEAnimTake::Scale) ? Local.GetScale3D() : Rest.GetScale3D());
	}
}

bool FEAnimVertex::SetSkinWeights(TConstArrayView<int32> MappedJoints, TConstArrayView<uint16> RawWeights)
{
	if (MappedJoints.Num() != RawWeights.Num()) return false;
	int32 Used = 0;
	uint32 Total = 0;
	for (int32 I = 0; I < RawWeights.Num(); ++I)
	{
		if (!RawWeights[I]) continue;
		if (MappedJoints[I] < 0 || ++Used > MaxInfluences) return false;
		Total += RawWeights[I];
	}
	if (Total == 0) return false;
	Joints = Joints2 = Joints3 = FIntVector4(0, 0, 0, 0);
	Weights = Weights2 = Weights3 = FVector4f(0, 0, 0, 0);
	int32 Slot = 0;
	for (int32 I = 0; I < RawWeights.Num(); ++I)
	{
		if (!RawWeights[I]) continue;
		FIntVector4& Bones = Slot < 4 ? Joints : Slot < 8 ? Joints2 : Joints3;
		FVector4f& Values = Slot < 4 ? Weights : Slot < 8 ? Weights2 : Weights3;
		Bones[Slot % 4] = MappedJoints[I];
		Values[Slot % 4] = float(RawWeights[I]) / float(Total);
		++Slot;
	}
	return true;
}

bool FEAnimPlane::Serialize(FArchive& Ar)
{
	static_assert(sizeof(FFloat16Color) == 8);
	int32 Count = Texels.Num();
	Ar << Count;
	const int64 Bytes = int64(Count) * sizeof(FFloat16Color);
	if (Count < 0 || Count > EAnimMotionPrivate::MaxTexels || (Ar.GetMaxSerializeSize() > 0 && Bytes > Ar.GetMaxSerializeSize()))
	{
		Ar.SetError();
		return true;
	}
	if (Ar.IsLoading()) Texels.SetNumUninitialized(Count);
	Ar.CountBytes(Bytes, Bytes);
	if (Ar.IsByteSwapping())
	{
		for (FFloat16Color& Texel : Texels)
			for (int32 C = 0; C < 4; ++C) Ar << Texel.GetFourHalves()[C];
	}
	else if (Bytes)
	{
		Ar.Serialize(Texels.GetData(), Bytes);
	}
	return true;
}

int32 UEAnimRigBinding::FindJoint(FName Id) const
{
	return Joints.IndexOfByPredicate([Id](const FEAnimJoint& J){ return J.Id == Id; });
}

FName UEAnimRigBinding::ResolveRole(FName Id) const
{
	const FEAnimRole* Role = Roles.FindByPredicate([Id](const FEAnimRole& R){ return R.Id == Id; });
	return Role && FindJoint(Role->Joint) != INDEX_NONE ? Role->Joint : NAME_None;
}

uint32 UEAnimRigBinding::Signature() const
{
	uint32 CRC = FCrc::TypeCrc32(SchemaVersion);
	for (const FEAnimJoint& Joint : Joints)
	{
		CRC = FCrc::StrCrc32(*Joint.Id.ToString().ToLower(), CRC);
		CRC = FCrc::TypeCrc32(Joint.Parent, CRC);
		CRC = EAnimMotionPrivate::HashTransform(Joint.Rest, CRC);
	}
	return CRC;
}

bool UEAnimRigBinding::Validate(FString& Error) const
{
	Error.Reset();
	if (SchemaVersion != 1 || Joints.IsEmpty() || Joints.Num() > 16384)
	{
		Error = TEXT("Rig requires schema 1 and 1–16384 parent-first joints.");
		return false;
	}
	TSet<FName> Seen;
	for (int32 I = 0; I < Joints.Num(); ++I)
	{
		const FEAnimJoint& J = Joints[I];
		if (J.Id.IsNone() || Seen.Contains(J.Id) || (I == 0 ? J.Parent != INDEX_NONE : J.Parent < 0 || J.Parent >= I))
		{
			Error = FString::Printf(TEXT("Joint '%s' [%d] needs a unique ID and an earlier parent (one root)."), *J.Id.ToString(), I);
			return false;
		}
		if (!EAnimMotionPrivate::Supported(J.Rest))
		{
			Error = FString::Printf(TEXT("Joint '%s' needs a finite normalized rest transform with positive scale."), *J.Id.ToString());
			return false;
		}
		if (J.Mirror != INDEX_NONE && (!Joints.IsValidIndex(J.Mirror) || Joints[J.Mirror].Mirror != I))
		{
			Error = FString::Printf(TEXT("Joint '%s' needs a reciprocal mirror."), *J.Id.ToString());
			return false;
		}
		Seen.Add(J.Id);
	}
	Seen.Reset();
	for (const FEAnimRole& Role : Roles)
	{
		if (Role.Id.IsNone() || Seen.Contains(Role.Id) || (Role.bRequired && FindJoint(Role.Joint) == INDEX_NONE))
		{
			Error = FString::Printf(TEXT("Role '%s' needs a unique ID and required joint '%s'."), *Role.Id.ToString(), *Role.Joint.ToString());
			return false;
		}
		Seen.Add(Role.Id);
	}
	Seen.Reset();
	for (const FEAnimSocket& Socket : Sockets)
	{
		if (Socket.Id.IsNone() || Seen.Contains(Socket.Id) || FindJoint(Socket.Joint) == INDEX_NONE || !EAnimMotionPrivate::Supported(Socket.Offset))
		{
			Error = FString::Printf(TEXT("Socket '%s' needs a unique ID, joint '%s' and a valid offset."), *Socket.Id.ToString(), *Socket.Joint.ToString());
			return false;
		}
		Seen.Add(Socket.Id);
	}
	return true;
}

bool UEAnimRigBinding::SocketTransform(FName Id, TConstArrayView<FTransform> Components, FTransform& Out) const
{
	const FEAnimSocket* Socket = Sockets.FindByPredicate([Id](const FEAnimSocket& S){ return S.Id == Id; });
	if (!Socket || Components.Num() != Joints.Num()) return false;
	const int32 Joint = FindJoint(Socket->Joint);
	if (!Components.IsValidIndex(Joint)) return false;
	Out = Socket->Offset * Components[Joint];
	return EAnimMotionPrivate::Supported(Out);
}

bool FEAnimTake::Keys(double Seconds, int32& A, int32& B, float& Alpha) const
{
	if (!FMath::IsFinite(Seconds) || !FMath::IsFinite(Duration) || Duration <= 0.0 || KeyCount < 1 ||
		Intervals != (bLoop && bDuplicateEnd ? KeyCount : KeyCount - 1)) return false;
	const double Time = bLoop ? FMath::Fmod(Seconds, Duration) : FMath::Clamp(Seconds, 0.0, Duration);
	const double Key = FMath::Clamp((Time < 0 ? Time + Duration : Time) / Duration, 0.0, 1.0) * Intervals;
	A = FMath::Min(FMath::FloorToInt(Key), KeyCount - 1);
	B = (A + 1 < KeyCount) ? A + 1 : (bLoop ? 0 : A);
	Alpha = float(Key - A);
	return true;
}

bool FEAnimTake::Addresses(double Seconds, FEAnimKeyAddress& A, FEAnimKeyAddress& B, float& Alpha) const
{
	int32 First, Second;
	if (RowsPerPage <= 0 || !Keys(Seconds, First, Second, Alpha)) return false;
	A = {First / RowsPerPage, First % RowsPerPage};
	B = {Second / RowsPerPage, Second % RowsPerPage};
	return true;
}

bool FEAnimTake::Sample(const UEAnimRigBinding& Rig, double Seconds, TArray<FTransform>& Locals) const
{
	using namespace EAnimMotionPrivate;
	const int32 N = Rig.Joints.Num();
	int32 A, B;
	float Alpha;
	if (!ValidLayout(*this, N) || !Keys(Seconds, A, B, Alpha)) return false;
	Locals.SetNumUninitialized(N);
	for (int32 J = 0; J < N; ++J)
	{
		const int32 I = A * N + J;
		const int32 K = B * N + J;
		const FTransform& Rest = Rig.Joints[J].Rest;
		const FQuat Q = Blend(EAnimMotionPrivate::Rotation(Rotations[I]), EAnimMotionPrivate::Rotation(Rotations[K]), Alpha);
		const FVector T = Rest.GetTranslation() + FMath::Lerp(XYZ(Translations[I]), XYZ(Translations[K]), Alpha);
		const FVector S = Scales.IsEmpty() ? Rest.GetScale3D() : FMath::Lerp(XYZ(Scales[I]), XYZ(Scales[K]), Alpha);
		Locals[J] = IncludeChannels(FTransform(Q, T, S), Rest, Presence[J]);
		if (!Supported(Locals[J])) return false;
	}
	return true;
}

bool FEAnimTake::SampleRoot(const UEAnimRigBinding& Rig, double Seconds, FTransform& Travel) const
{
	Travel = FTransform::Identity;
	int32 A, B;
	float Alpha;
	if (!Keys(Seconds, A, B, Alpha) || Presence.Num() != Rig.Joints.Num()) return false;
	if (RootPolicy != EEAnimRootPolicy::Extract) return true;
	if (RootTravel.Num() != Intervals + 1 || !RootTravel.IsValidIndex(A)) return false;
	// The last visual key wraps, but its travel endpoint belongs to the end of this cycle.
	const int32 Next = FMath::Min(A + 1, Intervals);
	Travel.Blend(RootTravel[A], RootTravel[Next], Alpha);
	if (bLoop)
	{
		const double Cycle = FMath::FloorToDouble(Seconds / Duration);
		if (!FMath::IsFinite(Cycle) || FMath::Abs(Cycle) > MAX_int32) return false;
		FTransform Step = Cycle < 0 ? RootTravel.Last().Inverse() : RootTravel.Last();
		for (int32 Count = int32(FMath::Abs(Cycle)); Count > 0; Count >>= 1)
		{
			if (Count & 1) Travel = Travel * Step;
			Step = Step * Step;
			Step.NormalizeRotation();
		}
	}
	return EAnimMotionPrivate::Supported(Travel);
}

bool FEAnimTake::Validate(const UEAnimRigBinding& Rig, FString& Error) const
{
	using namespace EAnimMotionPrivate;
	auto Fail = [&](const TCHAR* Reason)
	{
		Error = FString::Printf(TEXT("Take '%s': %s"), *Id.ToString(), Reason);
		return false;
	};
	if (Id.IsNone() || !ValidLayout(*this, Rig.Joints.Num()) || RigSignature != Rig.Signature() || DerivedKey.IsEmpty())
		return Fail(TEXT("unbaked data, invalid layout or stale rig. Reimport this take."));
	if (!FMath::IsFinite(Duration) || Duration <= 0 || RowsPerPage < 1 || RowsPerPage > 16384 ||
		Intervals != (bDuplicateEnd ? KeyCount : KeyCount - 1) || (bDuplicateEnd && !bLoop) ||
		(bLoop && KeyCount > 1 && !bDuplicateEnd) || (RootPolicy == EEAnimRootPolicy::Extract ? RootTravel.Num() != Intervals + 1 : RootTravel.Num() != 0))
		return Fail(TEXT("invalid timing or root travel manifest."));
	if (!AdditiveBase.IsEmpty() && AdditiveBase.Num() != Presence.Num()) return Fail(TEXT("additive basis has the wrong joint count."));
	for (const FTransform& T : AdditiveBase) if (!Supported(T)) return Fail(TEXT("unsupported additive basis transform."));
	for (const FTransform& T : RootTravel) if (!Supported(T)) return Fail(TEXT("unsupported root transform."));
	for (const FName Role : RequiredRoles)
	{
		const int32 J = Rig.FindJoint(Rig.ResolveRole(Role));
		if (J == INDEX_NONE || !Presence[J]) return Fail(*FString::Printf(TEXT("required role '%s' has no keyed channel."), *Role.ToString()));
	}
	TSet<FName> IDs;
	for (const FEAnimMarker& Marker : Markers)
	{
		if (Marker.Id.IsNone() || IDs.Contains(Marker.Id) || !FMath::IsFinite(Marker.Time) || !FMath::IsFinite(Marker.End) ||
			Marker.Time < 0 || Marker.Time > Duration || (Marker.End >= 0 && (Marker.End <= Marker.Time || Marker.End > Duration)))
			return Fail(*FString::Printf(TEXT("marker '%s' has a duplicate ID or invalid time range."), *Marker.Id.ToString()));
		IDs.Add(Marker.Id);
	}
	if (PayloadHash != HashPayload(*this)) return Fail(TEXT("bake settings or payload changed. Reimport this take."));
	return true;
}

const FEAnimTake* UEAnimMotionBank::FindTake(FName Id) const
{
	return Takes.FindByPredicate([Id](const FEAnimTake& Take){ return Take.Id == Id; });
}

bool UEAnimMotionBank::Validate(const UEAnimRigBinding& Binding, FString& Error) const
{
	if (!Binding.Validate(Error)) return false;
	if (Takes.IsEmpty())
	{
		Error = TEXT("Bank needs a baked take.");
		return false;
	}
	TSet<FName> Seen;
	for (const FEAnimTake& Take : Takes)
	{
		if (Seen.Contains(Take.Id))
		{
			Error = FString::Printf(TEXT("Take '%s' is duplicated."), *Take.Id.ToString());
			return false;
		}
		if (!Take.Validate(Binding, Error)) return false;
		Seen.Add(Take.Id);
	}
	Seen.Reset();
	for (const FEAnimPartSlot& Part : Parts)
	{
		if (Part.Id.IsNone() || Seen.Contains(Part.Id) || Part.Part.IsNull())
		{
			Error = FString::Printf(TEXT("Part slot '%s' needs a unique ID and a part asset."), *Part.Id.ToString());
			return false;
		}
		Seen.Add(Part.Id);
	}
	return true;
}

bool FEAnimMotion::Bake(const UEAnimRigBinding& Rig, TConstArrayView<FTransform> Samples, TConstArrayView<uint8> Presence,
	double Duration, FEAnimTake& Take, FString& Error, const FString& Target, EEAnimRotationPacking Packing)
{
	using namespace EAnimMotionPrivate;
	if (!Rig.Validate(Error)) return false;
	auto Fail = [&](const TCHAR* Reason)
	{
		Error = FString::Printf(TEXT("Take '%s': %s"), *Take.Id.ToString(), Reason);
		return false;
	};
	const int32 N = Rig.Joints.Num();
	if (Samples.IsEmpty() || Samples.Num() > MaxTexels || Samples.Num() % N != 0 || Presence.Num() != N ||
		!FMath::IsFinite(Duration) || Duration <= 0 || Target.IsEmpty() || !FMath::IsFinite(Take.CropStart) ||
		!FMath::IsFinite(Take.CropEnd) || Take.CropStart < 0 || (Take.CropEnd >= 0 && Take.CropEnd <= Take.CropStart))
		return Fail(TEXT("supply complete keys, a compatible presence table and a positive time span."));
	if (Take.RootPolicy != EEAnimRootPolicy::Extract && Take.RootPolicy != EEAnimRootPolicy::Visual && Take.RootPolicy != EEAnimRootPolicy::InPlace)
		return Fail(TEXT("unsupported root policy."));
	const int32 SourceKeys = Samples.Num() / N;
	const bool bPreciseRotation = Packing == EEAnimRotationPacking::MinimizeAngularError;
	if (!bPreciseRotation && Packing != EEAnimRotationPacking::Nearest)
		return Fail(TEXT("unsupported rotation packing."));
	bool bScaled = false;
	uint32 SourceHash = FCrc::TypeCrc32(ExporterVersion);
	// Preserve derived keys for existing assets in the default mode.
	if (bPreciseRotation) SourceHash = FCrc::TypeCrc32(Packing, SourceHash);
	for (int32 I = 0; I < Samples.Num(); ++I)
	{
		const int32 J = I % N;
		if (!Supported(Samples[I]) || Presence[J] > FEAnimTake::AllChannels)
			return Fail(*FString::Printf(TEXT("unsupported channels, scale or rotation at joint '%s', key %d."), *Rig.Joints[J].Id.ToString(), I / N));
		if (Presence[J] & FEAnimTake::Scale && !Samples[I].GetScale3D().Equals(Rig.Joints[J].Rest.GetScale3D(), 1e-7))
			bScaled = true;
		SourceHash = HashTransform(Samples[I], SourceHash);
	}

	// Stage one take. A bad loop or absent role leaves the previous bank usable.
	FEAnimTake Result = Take;
	Result.Version = FEAnimTake::LayoutVersion;
	Result.Duration = Duration;
	Result.RigSignature = Rig.Signature();
	Result.Presence = Presence;
	Result.bDuplicateEnd = Take.bLoop && SourceKeys > 1;
	Result.Intervals = SourceKeys - 1;
	Result.KeyCount = SourceKeys - int32(Result.bDuplicateEnd);
	const int32 Count = Result.KeyCount * N;
	Result.Rotations.Texels.Reset(Count);
	Result.Translations.Texels.Reset(Count);
	Result.Scales.Texels.Empty(bScaled ? Count : 0);
	Result.RootTravel.Reset();
	const FTransform RootStart = IncludeChannels(Samples[0], Rig.Joints[0].Rest, Presence[0]);

	for (int32 I = 0; I < Samples.Num(); ++I)
	{
		const int32 J = I % N;
		const FTransform& Rest = Rig.Joints[J].Rest;
		FTransform Local = IncludeChannels(Samples[I], Rest, Presence[J]);
		if (J == 0 && Take.RootPolicy != EEAnimRootPolicy::Visual)
		{
			if (Take.RootPolicy == EEAnimRootPolicy::Extract)
			{
				if (!Local.GetScale3D().Equals(FVector::OneVector, 1e-6))
					return Fail(TEXT("travel extraction requires a unit-scale root."));
				Result.RootTravel.Add(Local.GetRelativeTransform(RootStart));
			}
			Local = Rest;
		}
		if (I >= Count)
		{
			if ((J != 0 || Take.RootPolicy == EEAnimRootPolicy::Visual) && !Local.Equals(IncludeChannels(Samples[J], Rest, Presence[J]), 1e-4))
				return Fail(*FString::Printf(TEXT("loop endpoint differs at joint '%s'. Supply a matching endpoint."), *Rig.Joints[J].Id.ToString()));
			continue;
		}
		const FVector Offset = Local.GetTranslation() - Rest.GetTranslation();
		if (Offset.GetAbsMax() > HalfMax || (bScaled && Local.GetScale3D().GetMax() > HalfMax))
			return Fail(TEXT("local translation or scale exceeds the RGBA16F range."));
		const FQuat Q = Local.GetRotation();
		if (bPreciseRotation)
			Result.Rotations.Texels.Add(EncodePreciseRotation(Q));
		else
			Result.Rotations.Texels.Emplace(FLinearColor(float(Q.X), float(Q.Y), float(Q.Z), float(Q.W)));
		Result.Translations.Texels.Add(Encode(Offset));
		if (bScaled)
		{
			Result.Scales.Texels.Add(Encode(Local.GetScale3D()));
			if (XYZ(Result.Scales.Texels.Last()).GetMin() <= 0) return Fail(TEXT("scale underflow in RGBA16F."));
		}
	}
	Result.PayloadHash = HashPayload(Result);
	Result.DerivedKey = FString::Printf(TEXT("EAnim_%u_%d_%08x_%08x_%08x_%s"), ExporterVersion, Result.Version,
		Result.RigSignature, SourceHash, Result.PayloadHash, *Target);
	if (!Result.Validate(Rig, Error)) return false;
	Take = MoveTemp(Result);
	return true;
}

bool FEAnimMotion::BuildComponentPose(const UEAnimRigBinding& Rig, TConstArrayView<FTransform> Locals, TArray<FTransform>& Components)
{
	if (Locals.IsEmpty() || Locals.Num() != Rig.Joints.Num()) return false;
	Components.SetNumUninitialized(Locals.Num());
	for (int32 J = 0; J < Locals.Num(); ++J)
	{
		const int32 Parent = Rig.Joints[J].Parent;
		if ((J == 0 ? Parent != INDEX_NONE : Parent < 0 || Parent >= J) || !EAnimMotionPrivate::Supported(Locals[J])) return false;
		// Compose as Unreal does. Multiplying matrices here can introduce shear under a nonuniform parent.
		Components[J] = J == 0 ? Locals[J] : Locals[J] * Components[Parent];
		if (!EAnimMotionPrivate::Supported(Components[J])) return false;
	}
	return true;
}

bool FEAnimMotion::Compose(const UEAnimRigBinding& Rig, const FEAnimTake& Take, TConstArrayView<FTransform> Locals,
	TConstArrayView<float> Weights, float Weight, bool bAdditive, TArray<FTransform>& InOut)
{
	using namespace EAnimMotionPrivate;
	const int32 N = Rig.Joints.Num();
	if (!FMath::IsFinite(Weight) || InOut.Num() != N || Locals.Num() != N || Take.Presence.Num() != N ||
		(!Weights.IsEmpty() && Weights.Num() != N) || (!Take.AdditiveBase.IsEmpty() && Take.AdditiveBase.Num() != N)) return false;
	for (int32 J = 0; J < N; ++J)
	{
		if (!Supported(Locals[J]) || !Supported(InOut[J]) || (!Weights.IsEmpty() && !FMath::IsFinite(Weights[J])) ||
			(!Take.AdditiveBase.IsEmpty() && !Supported(Take.AdditiveBase[J]))) return false;
	}
	for (int32 J = 0; J < N; ++J)
	{
		const double Alpha = FMath::Clamp(double(Weight) * (Weights.IsEmpty() ? 1.0 : double(Weights[J])), 0.0, 1.0);
		if (Alpha <= 0 || !Take.Presence[J]) continue;
		const FTransform& Ref = Take.AdditiveBase.IsEmpty() ? Rig.Joints[J].Rest : Take.AdditiveBase[J];
		const FTransform& Source = Locals[J];
		FTransform& Dest = InOut[J];
		if (Take.Presence[J] & FEAnimTake::Rotation)
		{
			const FQuat Q = bAdditive ?
				(Dest.GetRotation() * FQuat::Slerp(FQuat::Identity, Ref.GetRotation().Inverse() * Source.GetRotation(), Alpha)).GetNormalized() :
				Blend(Dest.GetRotation(), Source.GetRotation(), Alpha);
			Dest.SetRotation(Q);
		}
		if (Take.Presence[J] & FEAnimTake::Translation)
		{
			Dest.SetTranslation(bAdditive ? Dest.GetTranslation() + Alpha * (Source.GetTranslation() - Ref.GetTranslation()) :
				FMath::Lerp(Dest.GetTranslation(), Source.GetTranslation(), Alpha));
		}
		if (Take.Presence[J] & FEAnimTake::Scale)
		{
			Dest.SetScale3D(bAdditive ? Dest.GetScale3D() * FMath::Lerp(FVector::OneVector, Source.GetScale3D() / Ref.GetScale3D(), Alpha) :
				FMath::Lerp(Dest.GetScale3D(), Source.GetScale3D(), Alpha));
		}
	}
	return true;
}
