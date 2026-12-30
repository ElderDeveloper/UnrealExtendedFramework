// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAttributeCore.h"
#include "Hash/Blake3.h"

namespace ESGAttributeUpgrade
{
using namespace ESG;

static FString Fingerprint(const FJsonObject& Intent)
{
	auto Policy = Clone(Intent);
	// The owner's write precondition can legitimately advance between opens.
	Policy->RemoveField(TEXT("owner_revision"));
	const auto Canonical = Json(*Policy);
	const FTCHARToUTF8 Bytes(*Canonical);
	return LexToString(FBlake3::HashBuffer(Bytes.Get(),Bytes.Length()));
}

static bool WriterReady(FESGContext& C, const FJsonObject& D, const FJsonObject& A)
{
	const auto Policy = Str(D,TEXT("writer"),TEXT("open"));
	if (Policy != TEXT("domain_owned") && Policy != TEXT("external"))
		return (!D.HasField(TEXT("provider")) && !D.HasField(TEXT("provider_version"))) || C.Fail(TEXT("invalid_provider"));
	const auto Provider = Str(D,TEXT("provider"));
	const auto* Providers = Obj(A,TEXT("providers"));
	const auto* Contract = Providers ? Obj(*Providers,Provider) : nullptr;
	if (!Id(Provider) || !Contract || !OptionalIntegers(D,{TEXT("provider_version")},1,MAX_int32) ||
		Int(*Contract,TEXT("version"),-1) != Int(D,TEXT("provider_version"),1) || OwnerOf(Str(*Contract,TEXT("action"))) != Provider)
		return C.Fail(TEXT("missing_provider"));
	return true;
}

static bool CarryForward(FESGContext& C, const FJsonObject& A, const FString& Name, const FString& Now, const FJsonObject& Old, FJsonObject& Next)
{
	const auto Writer = Str(Next,TEXT("writer")), Prior = Str(Old,TEXT("writer"));
	const bool SameWriter = Writer == Prior && Str(Old,TEXT("provider")) == Str(Next,TEXT("provider"));
	if (Str(Old,TEXT("unit")) != Str(Next,TEXT("unit")) || (Writer == TEXT("resource")) != (Prior == TEXT("resource"))) return C.Fail(TEXT("incompatible_attribute"));
	if (!SameWriter)
	{
		// A request names the old field, a catalog the new one.
		const auto* Transfers = Obj(A,TEXT("transfer_from"));
		if (!Transfers || Str(*Transfers,Transfers->HasField(Name) ? Name : Now) != Str(Old,TEXT("provider"),Prior)) return C.Fail(TEXT("writer_changed"));
	}
	Next.SetNumberField(TEXT("changes"),Int(Old,TEXT("changes")));
	for (const TCHAR* Field : {TEXT("waiting"),TEXT("given"),TEXT("arrived"),TEXT("confirmed_at")})
		if (auto Value = Old.TryGetField(Field)) Next.SetField(Field,Value);
	if (Writer == TEXT("resource"))
	{
		// Resolve normally measures the old share from amount, minimum and limit.
		// Move both old endpoints onto the new origin before settling the new cap.
		const double OldMin = Num(Old,TEXT("minimum"));
		const double Shift = Num(Next,TEXT("minimum"))-OldMin;
		const double Adjust = Str(Next,TEXT("when_cap_changes")) == TEXT("keep_share") ? Shift : 0.;
		Next.SetNumberField(TEXT("amount"),Num(Old,TEXT("amount"))+Adjust);
		Next.SetNumberField(TEXT("limit"),Num(Old,TEXT("limit"))+Adjust);
	}
	else if (const auto* Formula = Obj(Next,TEXT("formula")))
	{
		const auto* Previous = Obj(Old,TEXT("formula"));
		Next.RemoveField(TEXT("captured"));
		if (Previous && Old.HasField(TEXT("captured")) && Json(*Previous).Equals(Json(*Formula),ESearchCase::CaseSensitive))
			Next.SetNumberField(TEXT("captured"),Num(Old,TEXT("captured")));
	}
	else if (Writer == TEXT("open") && Old.HasField(TEXT("formula")))
	{
		// It was calculated until now and is a number of its own from here on. It begins at its default.
	}
	else if (Writer == TEXT("external"))
	{
		const bool SameBinding = SameWriter && Int(Next,TEXT("provider_version"),1) == Int(Old,TEXT("provider_version"),1);
		Next.SetNumberField(TEXT("binding"),Int(Old,TEXT("binding"),0) + (SameBinding ? 0 : 1));
		Next.SetNumberField(TEXT("revision"),SameBinding ? Int(Old,TEXT("revision")) : 0);
		Next.SetBoolField(TEXT("available"),SameBinding && Bool(Old,TEXT("available")));
		Next.SetNumberField(TEXT("base"),Num(Old,TEXT("base")));
	}
	else if (Writer == TEXT("domain_owned") || !SameWriter)
	{
		// Absolute saves remain in the receiving provider's units. Never turn
		// a changed default into a purchase or an additional permission.
		const double Base = Num(Old,TEXT("base"));
		if (Base < Num(Next,TEXT("minimum"),-1.e100) || Base > Num(Next,TEXT("maximum"),1.e100) ||
			(Bool(Next,TEXT("whole")) && Base != FMath::RoundHalfFromZero(Base))) return C.Fail(TEXT("invalid_conversion"));
		Next.SetNumberField(TEXT("base"),Base);
	}
	else
	{
		const auto* Originals = Obj(A,TEXT("originals"));
		if (!Old.HasTypedField<EJson::Number>(TEXT("initial")) && (!Originals || !Originals->HasTypedField<EJson::Number>(Name)))
			return C.Fail(TEXT("unknown_default"));
		const double Initial = Num(Old,TEXT("initial"),Originals ? Num(*Originals,Name) : 0.);
		const double Earned = Num(Old,TEXT("base")) - Initial;
		// Beyond a new bound the next losses would seem to do nothing.
		Next.SetNumberField(TEXT("base"),FMath::Clamp(Num(Next,TEXT("initial"))+Earned,Num(Next,TEXT("minimum"),-1.e100),Num(Next,TEXT("maximum"),1.e100)));
	}
	return true;
}

/** Payment units in one point of a pool. One without a smallest unit pays whole points. */
static double PriceScale(const FJsonObject& D) { return FMath::Max(1.,ESGAttributes::UnitScale(D)); }

/** Reservations follow their pools: under the new name, and in the units of the new scale. What they hold is summed up again,
 * because one may have ended while the owner had no pools. */
static void Reserve(FESGContext& C, const FString& ID, FJsonObject& Candidate, const FJsonObject& Original, const TMap<FString,FString>& Held)
{
	if (!Obj(Candidate,TEXT("holds"))) return;
	auto& Holds = Ensure(Candidate,TEXT("holds"));
	auto& Next = Ensure(Candidate,TEXT("attributes"));
	TArray<FString> Names;
	ESG::JsonKeys(Holds.Values, Names);
	Names.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	for (const FString& Name : Names)
	{
		auto& Row = Ensure(Holds,Name);
		TArray<TSharedPtr<FJsonValue>> Costs;
		for (const auto& V : Arr(Row,TEXT("costs")))
		{
			const auto* Mapped = Held.Find(Str(*V->AsObject(),TEXT("attribute")));
			if (!Mapped) continue; // The pool is gone, and its part of the price with it.
			auto& D = Ensure(Next,*Mapped);
			const double Points = Num(*V->AsObject(),TEXT("amount")) / PriceScale(*Obj(Original,Str(*V->AsObject(),TEXT("attribute"))));
			const double Units = FMath::CeilToDouble(Points * PriceScale(D) - 1.e-6);
			auto Cost = MakeShared<FJsonObject>();
			Cost->SetStringField(TEXT("attribute"),*Mapped);
			Cost->SetNumberField(TEXT("amount"),Units);
			Costs.Add(MakeShared<FJsonValueObject>(Cost));
			D.SetNumberField(TEXT("held"),Num(D,TEXT("held")) + Units);
			if (Bool(Row,TEXT("protected"))) D.SetNumberField(TEXT("protected"),Num(D,TEXT("protected")) + Units);
		}
		Row.SetArrayField(TEXT("costs"),Costs);
		if (Costs.IsEmpty()) ESGAttributes::Release(C,ID,Candidate,Name,TEXT("retired"));
	}
}

static bool Sources(FESGContext& C, FJsonObject& Candidate, const TMap<FString,FString>& Held)
{
	auto& Next = Ensure(Candidate,TEXT("attributes"));
	auto& Records = Ensure(Candidate,TEXT("sources"));
	for (auto It = Records.Values.CreateIterator(); It; ++It)
	{
		auto& Source = Ensure(Records,FString(*It.Key()));
		TArray<TSharedPtr<FJsonValue>> Parts;
		for (const auto& V : Arr(Source,TEXT("parts")))
		{
			auto& Part = *V->AsObject();
			const auto* Mapped = Held.Find(Str(Part,TEXT("attribute")));
			if (!Mapped) continue;
			const auto& Field = *Obj(Next,*Mapped);
			if (Str(Field,TEXT("writer")) != TEXT("open") || !Bool(Field,TEXT("modifiers"),true)) return C.Fail(TEXT("incompatible_source"));
			Part.SetStringField(TEXT("attribute"),*Mapped);
			Parts.Add(V);
		}
		if (Parts.IsEmpty()) It.RemoveCurrent();
		else Source.SetArrayField(TEXT("parts"),Parts);
	}
	return true;
}


// A frozen live program must remain valid after the upgrade. Affected effects
// need explicit settlement before migrating their targets or named inputs.
static bool Depends(const FJsonObject& Program, const TSet<FString>& Removed)
{
	if (Removed.Contains(Str(Program,TEXT("attribute")))) return true;
	for (const auto& Entry : Program.Values)
	{
		if (Entry.Value->Type == EJson::Object && Depends(*Entry.Value->AsObject(),Removed)) return true;
		if (Entry.Value->Type == EJson::Array)
			for (const auto& Child : Entry.Value->AsArray())
				if (Child->Type == EJson::Object && Depends(*Child->AsObject(),Removed)) return true;
	}
	return false;
}

/** What a running effect does. Its row names the revision of the definition that it began with. Only an application with
 * an own program, and a row of an earlier release, still hold it themselves. */
static const FJsonObject* ProgramOf(const FJsonObject& Effects, const FJsonObject& Member)
{
	if (const auto* Own = Obj(Member,TEXT("program"))) return Own;
	const FString Name = Str(Member,TEXT("effect"));
	const int64 Pin = Int(Member,TEXT("pin"));
	const auto* Catalog = Obj(Effects,TEXT("catalog"));
	const auto* D = Catalog ? Obj(*Catalog,Name) : nullptr;
	if (D && Int(*D,TEXT("revision")) == Pin) return D;
	const auto* Former = Obj(Effects,TEXT("programs"));
	return Former ? Obj(*Former,Name + TEXT("@") + LexToString(Pin)) : nullptr;
}

static bool LiveCompatible(FESGContext& C, const FString& Owner, const TSet<FString>& Changed)
{
	if (Changed.IsEmpty()) return true;
	const auto* Effects = Obj(*C.Root,TEXT("effects"));
	const auto* Live = Effects ? Obj(*Effects,TEXT("live")) : nullptr;
	if (Live)
		for (const auto& Entry : Live->Values)
		{
			const auto& Handle = *Entry.Value->AsObject();
			if (Str(Handle,TEXT("owner")) != Owner && Str(Handle,TEXT("origin")) != Owner) continue;
			const auto* Program = ProgramOf(*Effects,Handle);
			if (Depends(Handle,Changed) || (Program && Depends(*Program,Changed))) return C.Fail(TEXT("active_effects"));
		}
	return true;
}

/** Effects cannot act on an owner without numbers. They wait as they do for somebody who is away. */
static bool Pause(FESGContext& C, const FString& OwnerId, int64 Generation, bool bPresent, bool& bAsked)
{
	const auto* Effects = Obj(*C.Root,TEXT("effects"));
	const auto* Live = Effects ? Obj(*Effects,TEXT("live")) : nullptr;
	const auto* Away = Effects ? Obj(*Effects,TEXT("away")) : nullptr;
	bAsked = false;
	// The mark belongs to one life of the owner.
	const bool bAway = Away && Away->HasField(OwnerId) && Int(*Away,OwnerId,Generation) == Generation;
	if (!Live || OwnerOf(TEXT("effect_presence")) != TEXT("effects") || bAway != bPresent) return true;
	bool bTarget = bPresent;
	for (const auto& Entry : Live->Values) bTarget |= Str(*Entry.Value->AsObject(),TEXT("owner")) == OwnerId;
	if (!bTarget) return true;
	FJsonObject A;
	A.SetStringField(TEXT("owner"),OwnerId);
	A.SetNumberField(TEXT("generation"),Generation);
	A.SetBoolField(TEXT("present"),bPresent);
	bAsked = true;
	return C.Run(TEXT("effect_presence"),A);
}

/** Carry an owner over to other definitions: renames first, then what it has earned, then its contributions. The
 * definitions are admitted. A policy of a catalog names former IDs that this owner may never have held. */
static bool Transform(FESGContext& C, const FString& ID, const FJsonObject& Saved, const FJsonObject& Original,
	TSharedRef<FJsonObject> Next, const FJsonObject& A, const FJsonObject& Stamp, bool bCatalog)
{
	// Reuse admission and all dependency validators on a disposable owner.
	// Never allocate a generation or emit restoration events in the live world.
	TSet<FString> Filling;
	for (const auto& Pair : Next->Values)
		if (const auto* D = Obj(*Next,FString(*Pair.Key)); D && ESGAttributes::Pool(*D) && !D->HasField(TEXT("amount"))) Filling.Add(FString(*Pair.Key));
	auto Tested = MakeShared<FJsonObject>();
	Tested->SetObjectField(TEXT("attributes"),Next);
	if (const auto* Links = Obj(Saved,TEXT("links"))) Tested->SetObjectField(TEXT("links"),Clone(*Links));
	if (!ESGAttributes::Admit(C,*Next) || !ESGAttributes::Resolve(C,*Tested,ESGAttributes::EPass::Check)) return false;
	const auto* Renames = Obj(A,TEXT("rename"));
	TMap<FString,FString> Held;
	TSet<FString> Retired, Destinations, ChangedKeys;
	for (const auto& V : Arr(A,TEXT("retire")))
	{
		if (Original.HasField(V->AsString())) Retired.Add(V->AsString());
		else if (!bCatalog) return C.Fail(TEXT("invalid_retirement"));
	}
	if (Renames && !bCatalog)
		for (const auto& Pair : Renames->Values)
			if (!Original.HasField(FString(*Pair.Key)) || !Id(Str(*Renames,FString(*Pair.Key))) || Retired.Contains(FString(*Pair.Key)))
				return C.Fail(TEXT("invalid_rename"));
	for (const auto& Pair : Original.Values)
	{
		if (Retired.Contains(FString(*Pair.Key)))
		{
			if (Next->HasField(Pair.Key)) return C.Fail(TEXT("invalid_retirement"));
			ChangedKeys.Add(FString(*Pair.Key));
			continue;
		}
		const auto Name = Renames ? Str(*Renames,FString(*Pair.Key),FString(*Pair.Key)) : FString(*Pair.Key);
		if (!Next->HasField(Name))
		{
			// A set can say that its owners have only what it gives them.
			if (!bCatalog || !Bool(A,TEXT("only"))) return C.Fail(TEXT("unapproved_retirement"));
			ChangedKeys.Add(FString(*Pair.Key));
			continue;
		}
		if (Destinations.Contains(Name)) return C.Fail(TEXT("rename_collision"));
		Destinations.Add(Name);
		Held.Add(FString(*Pair.Key),Name);
		if (FString(*Pair.Key) != Name) ChangedKeys.Add(FString(*Pair.Key));
		if (!CarryForward(C,A,FString(*Pair.Key),Name,*Pair.Value->AsObject(),Ensure(*Next,Name))) return false;
	}
	if (!LiveCompatible(C,ID,ChangedKeys)) return false;
	for (const auto& Pair : Next->Values)
	{
		if (Destinations.Contains(FString(*Pair.Key))) continue;
		auto& New = Ensure(*Next,FString(*Pair.Key));
		New.RemoveField(TEXT("captured"));
		New.SetNumberField(TEXT("changes"),0);
		// A new pool starts full under the cap that this owner has now, bonuses included.
		if (Filling.Contains(FString(*Pair.Key))) New.SetStringField(TEXT("waiting"),TEXT("fill"));
		if (Str(New,TEXT("writer")) == TEXT("external"))
		{
			New.SetBoolField(TEXT("available"),false);
			New.SetNumberField(TEXT("revision"),0);
		}
	}
	auto Candidate = Clone(Saved);
	Candidate->SetObjectField(TEXT("attributes"),Next);
	for (const TCHAR* Field : {TEXT("readers"),TEXT("quarantine"),TEXT("pending_version"),TEXT("paused"),TEXT("set_amounts")}) Candidate->RemoveField(Field);
	for (const auto& Pair : Stamp.Values) Candidate->SetField(Pair.Key,Pair.Value);
	Reserve(C,ID,*Candidate,Original,Held);
	ESGAttributes::WatchFresh(C,*Candidate);
	TSet<FString> Linked;
	if (!Sources(C,*Candidate,Held) || !ESGAttributes::Resolve(C,*Candidate,ESGAttributes::EPass::Play) || !ESGAttributes::Wire(C,ID,false,Linked)) return false;
	// Other owners may read values of this one. Those edges stand in its own index.
	if (const auto* Readers = Obj(Saved,TEXT("readers")))
		for (const auto& Field : Readers->Values)
			for (const auto& Edge : Field.Value->AsObject()->Values)
				if (FString(*Edge.Key).Contains(TEXT("/")) && Next->HasField(FString(*Field.Key))) Ensure(Ensure(*Candidate,TEXT("readers")),FString(*Field.Key)).SetBoolField(FString(*Edge.Key),true);
	Ensure(C.State(TEXT("attributes")),TEXT("owners")).SetObjectField(ID,Candidate);
	bool bAsked = false, bLater = false;
	if (!ESGAttributes::Wire(C,ID,true,Linked,bCatalog ? &bLater : nullptr) || (Bool(Saved,TEXT("paused")) && !Pause(C,ID,Int(Saved,TEXT("generation")),true,bAsked))) return false;
	if (bLater) Ensure(C.State(TEXT("attributes")),TEXT("unwired")).SetBoolField(ID,true);
	ESGAttributes::GiveWay(C,ID,Ensure(Ensure(C.State(TEXT("attributes")),TEXT("owners")),ID));
	return C.Error.IsEmpty() && ESGAttributes::Unpack(C,ID) && ESGAttributes::WakeReaders(C,ID);
}

static void Report(FESGContext& C, const FJsonObject& Owner, bool Changed)
{
	C.Output->SetNumberField(TEXT("generation"),Int(Owner,TEXT("generation")));
	C.Output->SetNumberField(TEXT("owner_revision"),Int(Owner,TEXT("changes")));
	C.Output->SetNumberField(TEXT("version"),Int(Owner,TEXT("set_version")));
	C.Output->SetBoolField(TEXT("quarantined"),Owner.HasField(TEXT("quarantine")));
	C.Output->SetBoolField(TEXT("changed"),Changed);
}

static bool Sync(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions || C.Caller != TEXT("rules")) return C.Fail(TEXT("access_denied"));
	const auto ID = Str(A,TEXT("owner")), Set = Str(A,TEXT("set"));
	const int64 Prior = Int(A,TEXT("from"),-1), Version = Int(A,TEXT("version"),-1);
	if (!Id(ID) || !Id(Set) || Prior < 0 || Prior >= MAX_int32 || Version != Prior+1 ||
		Int(A,TEXT("schema")) != 1 || Int(A,TEXT("fold")) != 2 ||
		!OptionalFields(A,EJson::Boolean,{TEXT("missing")}) || !IdList(A,TEXT("retire")) ||
		!OptionalFields(A,EJson::Object,{TEXT("attributes"),TEXT("rename"),TEXT("originals"),TEXT("transfer_from"),TEXT("providers")}))
		return C.Fail(TEXT("invalid_upgrade"));
	const auto* Owners = ESGAttributes::OwnerRows(C);
	const auto* Saved = Owners ? Obj(*Owners,ID) : nullptr;
	if (!Saved || Int(*Saved,TEXT("generation")) != Int(A,TEXT("generation"),-1)) return C.Fail(TEXT("stale_owner"));
	const auto* Existing = Obj(*Saved,TEXT("attributes"));
	const auto* Shelved = Obj(*Saved,TEXT("quarantine"));
	const auto* Original = Shelved ? Shelved : Existing;
	// An owner of a catalog follows the catalog when the world opens.
	if (!Original || Saved->HasField(TEXT("set_hash")) || (Saved->HasField(TEXT("set_id")) && Str(*Saved,TEXT("set_id")) != Set)) return C.Fail(TEXT("wrong_set"));
	const int64 Current = Int(*Saved,TEXT("set_version"));
	if ((Current != Version && Current != Prior) || (Shelved && Int(*Saved,TEXT("pending_version")) != Version))
		return C.Fail(TEXT("stale_upgrade"));
	if (Bool(A,TEXT("missing")))
	{
		if (A.HasField(TEXT("attributes"))) return C.Fail(TEXT("invalid_upgrade"));
		if (Shelved) { Report(C,*Saved,false); return true; }
		if (Int(A,TEXT("owner_revision"),-1) != Int(*Saved,TEXT("changes"))) return C.Fail(TEXT("stale_attribute"));
		const auto Before = Clone(*Saved);
		bool bPaused = false;
		TSet<FString> Linked;
		if (!Pause(C,ID,Int(*Before,TEXT("generation")),false,bPaused) || !ESGAttributes::Wire(C,ID,false,Linked)) return false;
		auto& Rows = Ensure(C.State(TEXT("attributes")),TEXT("owners"));
		auto Pending = Clone(*Obj(Rows,ID));
		Pending->SetStringField(TEXT("set_id"),Set);
		Pending->SetNumberField(TEXT("pending_version"),Version);
		Pending->SetObjectField(TEXT("quarantine"),Clone(*Obj(*Pending,TEXT("attributes"))));
		Pending->SetObjectField(TEXT("attributes"),MakeShared<FJsonObject>());
		Pending->SetNumberField(TEXT("changes"),Int(*Pending,TEXT("changes"))+1);
		if (bPaused) Pending->SetBoolField(TEXT("paused"),true);
		Rows.SetObjectField(ID,Pending);
		// Nobody can read a value that is not there.
		if (!ESGAttributes::WakeReaders(C,ID)) return false;
		C.Output = MakeShared<FJsonObject>();
		Report(C,*Obj(*ESGAttributes::OwnerRows(C),ID),true);
		return true;
	}

	const auto* Schema = Obj(A,TEXT("attributes"));
	if (!Schema || Schema->Values.Num()>512) return C.Fail(TEXT("invalid_upgrade"));
	for (const auto& Pair : Schema->Values)
	{
		const auto* D = Obj(*Schema,FString(*Pair.Key));
		if (!D || !Id(FString(*Pair.Key))) return C.Fail(TEXT("invalid_attribute"));
		if (!WriterReady(C,*D,A)) return false;
		if (D->HasField(TEXT("amount")) && (Num(*D,TEXT("amount")) < Num(*D,TEXT("minimum"),-1.e100) ||
			Num(*D,TEXT("amount")) > Num(*D,TEXT("maximum"),1.e100) ||
			(Bool(*D,TEXT("whole")) && Num(*D,TEXT("amount")) != FMath::RoundHalfFromZero(Num(*D,TEXT("amount")))))) return C.Fail(TEXT("invalid_default"));
	}
	const auto Identity = Fingerprint(A);
	if (Current == Version && !Str(*Saved,TEXT("set_digest")).Equals(Identity,ESearchCase::CaseSensitive))
		return C.Fail(TEXT("upgrade_conflict"));
	if (Current == Version && !Shelved) { Report(C,*Saved,false); return true; }
	if (Int(A,TEXT("owner_revision"),-1) != Int(*Saved,TEXT("changes"))) return C.Fail(TEXT("stale_attribute"));

	FJsonObject Stamp;
	Stamp.SetNumberField(TEXT("set_version"),Version);
	Stamp.SetStringField(TEXT("set_id"),Set);
	Stamp.SetStringField(TEXT("set_digest"),Identity);
	const auto Before = Clone(*Saved);
	if (!Transform(C,ID,*Before,*Obj(*Before,Shelved ? TEXT("quarantine") : TEXT("attributes")),Clone(*Schema),A,Stamp,false)) return false;
	C.Output = MakeShared<FJsonObject>();
	Report(C,*Obj(*ESGAttributes::OwnerRows(C),ID),true);
	return true;
}

// An explicit one-time ownership move. Character imports can never change the
// world balance. Take the largest player base before any reversible modifiers.
static bool Fame(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions || C.Caller != TEXT("rules")) return C.Fail(TEXT("access_denied"));
	const auto ID = Str(A,TEXT("migration")), Shop = Str(A,TEXT("shop")), Name = Str(A,TEXT("attribute"),TEXT("fame"));
	if (!Id(ID) || !Id(Shop) || !Id(Name) || Int(A,TEXT("version")) != 1 || !IdList(A,TEXT("players")) ||
		Arr(A,TEXT("players")).IsEmpty() || Arr(A,TEXT("players")).Num() > 512 ||
		!OptionalFields(A,EJson::Boolean,{TEXT("character_import")})) return C.Fail(TEXT("invalid_upgrade"));
	C.Output->SetBoolField(TEXT("changed"),false);
	if (Bool(A,TEXT("character_import"))) return true;
	auto& State = C.State(TEXT("attributes"));
	auto& Applied = Ensure(State,TEXT("world_migrations"));
	const auto Signature = Fingerprint(A);
	if (Applied.HasField(ID))
		return Str(Applied,ID).Equals(Signature,ESearchCase::CaseSensitive) || C.Fail(TEXT("upgrade_conflict"));
	const auto& Owners = Ensure(State,TEXT("owners"));
	auto Find = [&](const FString& Key) -> const FJsonObject*
	{
		const auto* Owner = Id(Key) ? Obj(Owners,Key) : nullptr;
		const auto* Fields = Owner && !Owner->HasField(TEXT("quarantine")) ? Obj(*Owner,TEXT("attributes")) : nullptr;
		const auto* D = Fields ? Obj(*Fields,Name) : nullptr;
		return D && Str(*D,TEXT("writer")) == TEXT("open") && !D->HasField(TEXT("formula")) ? D : nullptr;
	};
	const auto* Target = Find(Shop);
	if (!Target || Num(*Target,TEXT("minimum"),-1) != 0) return C.Fail(TEXT("invalid_destination"));
	const double Before = Num(*Target,TEXT("base"));
	double Highest = Before;
	for (const auto& V : Arr(A,TEXT("players")))
	{
		const auto* Source = Find(V->AsString());
		if (!Source || V->AsString() == Shop) return C.Fail(TEXT("missing_source"));
		Highest = FMath::Max(Highest,Num(*Source,TEXT("base")));
	}
	if (Highest > Before && Highest > 0)
	{
		if (Highest > Num(*Target,TEXT("limit")) || (Bool(*Target,TEXT("whole")) && Highest!=FMath::RoundHalfFromZero(Highest)))
			return C.Fail(TEXT("invalid_destination"));
		FJsonObject Write;
		Write.SetStringField(TEXT("owner"),Shop);
		Write.SetStringField(TEXT("attribute"),Name);
		Write.SetStringField(TEXT("op"),TEXT("set"));
		Write.SetNumberField(TEXT("amount"),Highest);
		if (!C.Run(TEXT("attribute_change"),Write)) return false;
		Write.SetNumberField(TEXT("before"),Before);
		C.Emit(TEXT("shop_fame_changed"),Write);
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetBoolField(TEXT("changed"),true);
	}
	Ensure(C.State(TEXT("attributes")),TEXT("world_migrations")).SetStringField(ID,Signature);
	return true;
}
}

bool ESGAttributes::Adopt(FESGContext& C, const FString& OwnerId, TSharedRef<FJsonObject> Next, const FJsonObject& Policy, const FJsonObject& Stamp)
{
	const auto Before = Clone(*Obj(*OwnerRows(C),OwnerId));
	return ESGAttributeUpgrade::Transform(C,OwnerId,*Before,*Obj(*Before,TEXT("attributes")),Next,Policy,Stamp,true);
}

void RegisterESGAttributeUpgrades()
{
	// The whole answer of one sync may come back with the next one. So "quarantined" and "changed" are accepted and not read.
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_sync"), &ESGAttributeUpgrade::Sync, TEXT("host owner:id generation:int owner_revision:int? set:id schema:int fold:int from:int version:int attributes:object? missing:bool? rename:object? retire:ids? originals:object? transfer_from:object? providers:object? quarantined:bool? changed:bool? > generation:int owner_revision:int version:int quarantined:bool changed:bool"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_fame_migrate"), &ESGAttributeUpgrade::Fame, TEXT("host migration:id shop:id attribute:id? version:int players:ids character_import:bool? > changed:bool"));
}
