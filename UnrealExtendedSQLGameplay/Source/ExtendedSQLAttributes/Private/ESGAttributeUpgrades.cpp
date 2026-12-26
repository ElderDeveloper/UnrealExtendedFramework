// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGValidation.h"
#include "Hash/Blake3.h"

namespace ESGAttributes
{
	bool ResolveUpgrade(FESGContext& C, FJsonObject& Owner);
}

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

static bool CarryForward(FESGContext& C, const FJsonObject& A, const FString& Name, const FJsonObject& Old, FJsonObject& Next)
{
	const auto Writer = Str(Next,TEXT("writer")), Prior = Str(Old,TEXT("writer"));
	const bool SameWriter = Writer == Prior && Str(Old,TEXT("provider")) == Str(Next,TEXT("provider"));
	if (Str(Old,TEXT("unit")) != Str(Next,TEXT("unit")) || (Writer == TEXT("resource")) != (Prior == TEXT("resource")) ||
		Old.HasField(TEXT("formula")) != Next.HasField(TEXT("formula"))) return C.Fail(TEXT("incompatible_attribute"));
	if (!SameWriter)
	{
		const auto* Transfers = Obj(A,TEXT("transfer_from"));
		if (!Transfers || Str(*Transfers,Name) != Str(Old,TEXT("provider"),Prior)) return C.Fail(TEXT("writer_changed"));
	}
	Next.SetNumberField(TEXT("changes"),Int(Old,TEXT("changes")));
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
		Next.SetNumberField(TEXT("base"),Num(Next,TEXT("initial"))+Earned);
	}
	return true;
}

static bool Sources(FESGContext& C, FJsonObject& Candidate, const TMap<FString,FString>& Held)
{
	auto& Next = Ensure(Candidate,TEXT("attributes"));
	auto& Records = Ensure(Candidate,TEXT("sources"));
	for (auto It = Records.Values.CreateIterator(); It; ++It)
	{
		auto& Source = *It.Value()->AsObject();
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

static bool LiveCompatible(FESGContext& C, const FString& Owner, const TSet<FString>& Changed)
{
	if (Changed.IsEmpty()) return true;
	const auto* Effects = Obj(*C.Root,TEXT("effects"));
	const auto* Live = Effects ? Obj(*Effects,TEXT("live")) : nullptr;
	if (Live)
		for (const auto& Entry : Live->Values)
		{
			const auto& Handle = *Entry.Value->AsObject();
			if ((Str(Handle,TEXT("owner")) == Owner || Str(Handle,TEXT("origin")) == Owner) && Depends(Handle,Changed))
				return C.Fail(TEXT("active_effects"));
		}
	return true;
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
	auto& Owners = Ensure(C.State(TEXT("attributes")),TEXT("owners"));
	const auto ID = Str(A,TEXT("owner")), Set = Str(A,TEXT("set"));
	const int64 Prior = Int(A,TEXT("from"),-1), Version = Int(A,TEXT("version"),-1);
	if (!Id(ID) || !Id(Set) || Prior < 0 || Prior >= MAX_int32 || Version != Prior+1 ||
		Int(A,TEXT("schema")) != 1 || Int(A,TEXT("fold")) != 2 ||
		!OptionalFields(A,EJson::Boolean,{TEXT("missing")}) || !IdList(A,TEXT("retire")) ||
		!OptionalFields(A,EJson::Object,{TEXT("attributes"),TEXT("rename"),TEXT("originals"),TEXT("transfer_from"),TEXT("providers")}))
		return C.Fail(TEXT("invalid_upgrade"));
	const auto* Saved = Obj(Owners,ID);
	if (!Saved || Int(*Saved,TEXT("generation")) != Int(A,TEXT("generation"),-1)) return C.Fail(TEXT("stale_owner"));
	const auto* Existing = Obj(*Saved,TEXT("attributes"));
	const auto* Shelved = Obj(*Saved,TEXT("quarantine"));
	const auto* Original = Shelved ? Shelved : Existing;
	if (!Original || (Saved->HasField(TEXT("set_id")) && Str(*Saved,TEXT("set_id")) != Set)) return C.Fail(TEXT("wrong_set"));
	const int64 Current = Int(*Saved,TEXT("set_version"));
	if ((Current != Version && Current != Prior) || (Shelved && Int(*Saved,TEXT("pending_version")) != Version))
		return C.Fail(TEXT("stale_upgrade"));
	if (Bool(A,TEXT("missing")))
	{
		if (A.HasField(TEXT("attributes"))) return C.Fail(TEXT("invalid_upgrade"));
		if (Shelved) { Report(C,*Saved,false); return true; }
		if (Int(A,TEXT("owner_revision"),-1) != Int(*Saved,TEXT("changes"))) return C.Fail(TEXT("stale_attribute"));
		auto Pending = Clone(*Saved);
		Pending->SetStringField(TEXT("set_id"),Set);
		Pending->SetNumberField(TEXT("pending_version"),Version);
		Pending->SetObjectField(TEXT("quarantine"),Clone(*Existing));
		Pending->SetObjectField(TEXT("attributes"),MakeShared<FJsonObject>());
		Pending->SetNumberField(TEXT("changes"),Int(*Saved,TEXT("changes"))+1);
		Owners.SetObjectField(ID,Pending);
		Report(C,*Pending,true);
		return true;
	}

	const auto* Schema = Obj(A,TEXT("attributes"));
	if (!Schema || Schema->Values.Num()>512) return C.Fail(TEXT("invalid_upgrade"));
	for (const auto& Pair : Schema->Values)
	{
		const auto* D = Obj(*Schema,Pair.Key);
		if (!D || !Id(Pair.Key)) return C.Fail(TEXT("invalid_attribute"));
		if (!WriterReady(C,*D,A)) return false;
		if (D->HasField(TEXT("absorbed_by")) && !Obj(*Schema,Str(*D,TEXT("absorbed_by")))) return C.Fail(TEXT("bad_shield"));
		if (D->HasField(TEXT("amount")) && (Num(*D,TEXT("amount")) < Num(*D,TEXT("minimum"),-1.e100) ||
			Num(*D,TEXT("amount")) > Num(*D,TEXT("maximum"),1.e100) ||
			(Bool(*D,TEXT("whole")) && Num(*D,TEXT("amount")) != FMath::RoundHalfFromZero(Num(*D,TEXT("amount")))))) return C.Fail(TEXT("invalid_default"));
	}
	const auto Identity = Fingerprint(A);
	if (Current == Version && !Str(*Saved,TEXT("set_digest")).Equals(Identity,ESearchCase::CaseSensitive))
		return C.Fail(TEXT("upgrade_conflict"));
	if (Current == Version && !Shelved) { Report(C,*Saved,false); return true; }
	if (Int(A,TEXT("owner_revision"),-1) != Int(*Saved,TEXT("changes"))) return C.Fail(TEXT("stale_attribute"));

	// Reuse admission and all dependency validators on a disposable owner.
	// Never allocate a generation or emit restoration events in the live world.
	auto Candidate = Clone(*Saved);
	auto Next = MakeShared<FJsonObject>();
	if (!Schema->Values.IsEmpty())
	{
		FESGContext Validation;
		Validation.Issuer = C.Issuer;
		if (!Validation.Run(TEXT("attribute_add"),A)) return C.Fail(Validation.Error);
		auto& Tested = Ensure(Ensure(Validation.State(TEXT("attributes")),TEXT("owners")),ID);
		Next = Clone(Ensure(Tested,TEXT("attributes")));
	}
	const auto* Renames = Obj(A,TEXT("rename"));
	TMap<FString,FString> Held;
	TSet<FString> Retired, Destinations, ChangedKeys;
	for (const auto& V : Arr(A,TEXT("retire")))
	{
		if (!Original->HasField(V->AsString())) return C.Fail(TEXT("invalid_retirement"));
		Retired.Add(V->AsString());
	}
	if (Renames)
		for (const auto& Pair : Renames->Values)
			if (!Original->HasField(Pair.Key) || !Id(Str(*Renames,Pair.Key)) || Retired.Contains(Pair.Key))
				return C.Fail(TEXT("invalid_rename"));
	for (const auto& Pair : Original->Values)
	{
		if (Retired.Contains(Pair.Key))
		{
			if (Next->HasField(Pair.Key)) return C.Fail(TEXT("invalid_retirement"));
			ChangedKeys.Add(Pair.Key);
			continue;
		}
		const auto Name = Renames ? Str(*Renames,Pair.Key,Pair.Key) : Pair.Key;
		if (!Next->HasField(Name)) return C.Fail(TEXT("unapproved_retirement"));
		if (Destinations.Contains(Name)) return C.Fail(TEXT("rename_collision"));
		Destinations.Add(Name);
		Held.Add(Pair.Key,Name);
		if (Pair.Key != Name) ChangedKeys.Add(Pair.Key);
		if (!CarryForward(C,A,Pair.Key,*Pair.Value->AsObject(),Ensure(*Next,Name))) return false;
	}
	if (!LiveCompatible(C,ID,ChangedKeys)) return false;
	for (const auto& Pair : Next->Values)
	{
		if (Destinations.Contains(Pair.Key)) continue;
		auto& New = *Pair.Value->AsObject();
		New.RemoveField(TEXT("captured"));
		New.SetNumberField(TEXT("changes"),0);
		if (Str(New,TEXT("writer")) == TEXT("external"))
		{
			New.SetBoolField(TEXT("available"),false);
			New.SetNumberField(TEXT("revision"),0);
		}
	}
	Candidate->SetObjectField(TEXT("attributes"),Next);
	Candidate->RemoveField(TEXT("readers"));
	Candidate->RemoveField(TEXT("quarantine"));
	Candidate->RemoveField(TEXT("pending_version"));
	Candidate->SetNumberField(TEXT("set_version"),Version);
	Candidate->SetStringField(TEXT("set_id"),Set);
	Candidate->SetStringField(TEXT("set_digest"),Identity);
	if (!Sources(C,*Candidate,Held) || !ESGAttributes::ResolveUpgrade(C,*Candidate)) return false;
	Owners.SetObjectField(ID,Candidate);
	Report(C,*Candidate,true);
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
		const auto* Owner = Obj(Owners,Key);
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
	Applied.SetStringField(ID,Signature);
	return true;
}
}

void RegisterESGAttributeUpgrades()
{
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_sync"), &ESGAttributeUpgrade::Sync);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_fame_migrate"), &ESGAttributeUpgrade::Fame);
}
