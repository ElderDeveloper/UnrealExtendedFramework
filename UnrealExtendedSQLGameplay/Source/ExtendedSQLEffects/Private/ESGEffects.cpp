// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectState.h"
#include "ESGEffectGrants.h"
#include "ESGAlarm.h"
#include "ESGOpening.h"
#include "ESGRetention.h"
#include "ESGTransfer.h"
#include "Algo/Reverse.h"

namespace ESGEffects
{
void FEffects::Report(const FJsonObject& M)
{
	C.Output = MakeShared<FJsonObject>();
	auto& Out = *C.Output;
	Out.SetStringField(TEXT("handle"),Str(M,TEXT("handle")));
	Out.SetStringField(TEXT("owner"),Str(M,TEXT("owner")));
	Out.SetNumberField(TEXT("revision"),Int(M,TEXT("revision")));
	Out.SetNumberField(TEXT("stacks"),Int(M,TEXT("stacks")));
	Out.SetBoolField(TEXT("selected"),Bool(M,TEXT("selected")));
	Out.SetBoolField(TEXT("blocked"),M.HasField(TEXT("blocked")));
	Out.SetBoolField(TEXT("paused"),M.HasField(TEXT("paused_at")));
	Out.SetBoolField(TEXT("suppressed"),M.HasField(TEXT("suppressed")));
	Out.SetNumberField(TEXT("generation"),Int(M,TEXT("generation")));
	if (!IsRestricted(C) && M.HasField(TEXT("use_occurrence")))
		for (const TCHAR* K : {TEXT("use"),TEXT("use_owner"),TEXT("use_generation"),TEXT("use_version"),TEXT("use_occurrence"),TEXT("use_cancellable")})
			if (M.HasField(K)) Out.SetField(K,M.TryGetField(K));
	Out.SetNumberField(TEXT("next"),Int(M,TEXT("next"),-1));
	if (M.HasField(TEXT("blocked")))
	{
		Out.SetNumberField(TEXT("due"),Int(M,TEXT("blocked")));
		if (M.HasField(TEXT("capture_failures"))) Out.SetNumberField(TEXT("capture_failures"),Int(M,TEXT("capture_failures")));
		if (M.HasField(TEXT("capture_retry_at"))) Out.SetNumberField(TEXT("retry_at"),Int(M,TEXT("capture_retry_at")));
	}
	Out.SetNumberField(TEXT("ordinal"),Int(M,TEXT("ordinal")));
	Out.SetNumberField(TEXT("remaining"),M.HasField(TEXT("end")) ? FMath::Max<int64>(0,Int(M,TEXT("end")) - Int(M,TEXT("paused_at"),Time(M))) : -1);
}

// Small and flat: who, what, from whom, how many and why. Quests and triggers filter on these fields.
void FEffects::Event(const TCHAR* Type, const FJsonObject& M, int64 Due, const FString& Why, const FList& Path)
{
	auto Payload = MakeShared<FJsonObject>();
	for (const TCHAR* K : {TEXT("handle"),TEXT("effect"),TEXT("owner")}) Payload->SetStringField(K,Str(M,K));
	for (const TCHAR* K : {TEXT("ordinal"),TEXT("revision"),TEXT("generation")}) Payload->SetNumberField(K,Int(M,K));
	Payload->SetNumberField(TEXT("due"),Due);
	for (const TCHAR* K : {TEXT("origin"),TEXT("source"),TEXT("source_kind"),TEXT("level"),TEXT("copies"),TEXT("use"),TEXT("use_owner"),TEXT("use_generation"),TEXT("use_version"),TEXT("use_occurrence")})
		if (M.HasField(K)) Payload->SetField(K,M.TryGetField(K));
	Payload->SetNumberField(TEXT("stacks"),Int(M,TEXT("stacks"),1));
	if (!Why.IsEmpty()) Payload->SetStringField(TEXT("reason"),Why);
	if (!Path.IsEmpty()) Payload->SetArrayField(TEXT("path"),Path);
	C.EmitOwned(Type,Payload);
}

bool FEffects::Admit(const FJsonObject& M)
{
	if (const auto* Needs = Obj(ProgramOf(M),TEXT("needs")); Needs && Needs->HasField(TEXT("to_start")))
	{
		const auto* Condition = Obj(*Needs,TEXT("to_start"));
		if (!Condition || Match(*Condition,M) != 1) return C.Fail(TEXT("not_now"));
	}
	if (const auto* Needs = Obj(ProgramOf(M),TEXT("needs")); Needs && Needs->HasField(TEXT("asks")))
	{
		// What only another feature knows is asked once, when the effect begins.
		auto Asks = Needs->TryGetField(TEXT("asks"));
		const FString Owner = Str(M,TEXT("owner")), From = Str(M,TEXT("origin"),Owner);
		if (!ESG::FillNames(C,Asks,[&](const FString& Called, TSharedPtr<FJsonValue>& Out)
		{
			if (Called == TEXT("effect.owner")) Out = MakeShared<FJsonValueString>(Owner);
			else if (Called == TEXT("effect.origin")) Out = MakeShared<FJsonValueString>(From);
			return true;
		})) return false;
		FJsonObject Question;
		Question.SetField(TEXT("when"),Asks);
		const auto Answer = C.Output;
		TGuardValue<bool> Author(C.bResolvedIntent,false);
		if (!C.Run(TEXT("rule_evaluate"),Question)) return false;
		const FString Holds = Str(*C.Output,TEXT("answer"));
		C.Output = Answer;
		if (Holds != TEXT("true")) return C.Fail(TEXT("not_now"));
	}
	for (const FString& Handle : Ordered(Str(M,TEXT("owner"))))
	{
		const auto Active = Hold(Handle);
		if (!Works(*Active,TEXT("guards"))) continue;
		const auto* Reactions = Obj(ProgramOf(*Active),TEXT("reacts"));
		if (!Reactions) continue;
		for (const auto& Filter : Arr(*Reactions,TEXT("immune_to")))
		{
			if (Filter->Type != EJson::Object) return C.Fail(TEXT("invalid_filter"));
			const int32 Result = Match(*Filter->AsObject(),M);
			if (Result != 0) return C.Fail(Result == 1 ? Str(*Filter->AsObject(),TEXT("why"),TEXT("immune")) : FString(TEXT("unknown_immunity")));
		}
	}
	return true;
}

/** Does a list of actions name this one, by its name or by one of its tags? */
static bool NamesAction(const FList& List, const FString& Name, const FList& Tags)
{
	if (List.IsEmpty() || Name.IsEmpty()) return false;
	if (Has(List,Name)) return true;
	for (const auto& Tag : Tags) if (Has(List,Tag->AsString())) return true;
	return false;
}

static bool Removable(const FEffects& E, const FJsonObject& M) { return !Bool(M,TEXT("equipment_grant")) && !Bool(E.ProgramOf(M),TEXT("protected")); }

/** Members on one owner that a removal takes. What it may not touch does not use up its count. */
static TArray<FString> Choose(FEffects& E, const FString& Owner, const FJsonObject& Filter, const FString& OwnGroup, const FString& OwnSource)
{
	auto Question = MakeShared<FJsonObject>(Filter);
	for (const TCHAR* Field : {TEXT("count"),TEXT("stacks"),TEXT("own"),TEXT("whole"),TEXT("why"),TEXT("protected")}) Question->RemoveField(Field);
	const bool bAny = Question->Values.IsEmpty();
	const int64 Groups = Int(Filter,TEXT("count"),MAX_int32), Stacks = Int(Filter,TEXT("stacks"),MAX_int32);
	// What is protected keeps out of the way of cures. A host can mean it all the same.
	const bool bAll = Bool(Filter,TEXT("protected"));
	auto Allowed = [&](const FJsonObject& M) { return (Removable(E,M) || (bAll && !Bool(M,TEXT("equipment_grant")))) && (!Bool(Filter,TEXT("own")) || Str(M,TEXT("source")) == OwnSource); };
	TSet<FString> Seen;
	TArray<FString> Chosen;
	for (const FString& Handle : E.Ordered(Owner))
	{
		const auto M = E.Hold(Handle);
		const FString Group = Str(*M,TEXT("group"));
		if (Group == OwnGroup || Seen.Contains(Group) || !Allowed(*M) || (!bAny && E.Match(*Question,*M) != 1)) continue;
		if (Seen.Num() >= Groups) break;
		Seen.Add(Group);
		TArray<FString> Matches;
		for (const FString& Other : E.InGroup(Group))
			if (const auto Row = E.Hold(Other); Allowed(*Row) && (bAny || Bool(Filter,TEXT("whole")) || E.Match(*Question,*Row) == 1)) Matches.Add(Other);
		const auto* Policy = StackingOf(E.ProgramOf(*M));
		if (Policy && Str(*Policy,TEXT("leaves_first")) == TEXT("newest")) Algo::Reverse(Matches);
		for (int32 I=0; I<Matches.Num() && Chosen.Num()<Stacks; ++I) Chosen.Add(Matches[I]);
	}
	return Chosen;
}

bool FEffects::Cleanse(const FJsonObject& M)
{
	const auto* Reactions = Obj(ProgramOf(M),TEXT("reacts"));
	if (!Reactions) return true;
	const FString Owner = Str(M,TEXT("owner"));
	if (const FList& Names = Arr(*Reactions,TEXT("cancels")); !Names.IsEmpty())
	{
		// Cancellations belong to the ability's actor even when a member
		// affects another target. Legacy rows predate activation metadata.
		auto Handles = Ordered(Owner);
		for (const FString& Handle : Sent(Owner)) Handles.AddUnique(Handle);
		for (const FString& Handle : Handles)
		{
			const auto Row = Hold(Handle);
			if (!Row || Str(*Row,TEXT("use_owner"),Str(*Row,TEXT("owner"))) != Owner || Int(*Row,TEXT("use_generation"),Int(*Row,TEXT("generation"))) != Int(M,TEXT("generation")) ||
				!NamesAction(Names,Str(*Row,TEXT("use")),Arr(*Row,TEXT("use_tags"))) || !Removable(*this,*Row)) continue;
			if (!End(Handle,C.Now,EEnd::Removed,TEXT("cancelled"))) return false;
		}
	}
	const FList Filters = Arr(*Reactions,TEXT("removes"));
	for (const auto& V : Filters)
	{
		const auto& Filter = *V->AsObject();
		for (const FString& Handle : Choose(*this,Owner,Filter,Str(M,TEXT("group")),Str(M,TEXT("source"))))
			if (!End(Handle,C.Now,EEnd::Removed,Str(Filter,TEXT("why")))) return false;
	}
	return true;
}

/** Fields of one application. A wrong type is refused and never replaced by a default. */
static bool ValidApplication(const FJsonObject& A)
{
	if (!Id(Str(A,TEXT("owner"))) || !Id(Str(A,TEXT("effect"))) || !OtherRoles(A) || !OptionalIds(A,{TEXT("origin"),TEXT("source"),TEXT("source_kind"),TEXT("grant"),TEXT("use")}) ||
		!OptionalFields(A,EJson::Object,{TEXT("inputs"),TEXT("calculated")}) || !OptionalIntegers(A,{TEXT("seed")},MIN_int32,MAX_int32) || !OptionalIntegers(A,{TEXT("generation"),TEXT("revision")},0) ||
		!OptionalIntegers(A,{TEXT("copies")},1,1000000000) || !OptionalFields(A,EJson::Number,{TEXT("level"),TEXT("strength")})) return false;
	for (const TCHAR* K : {TEXT("level"),TEXT("strength")}) if (FMath::Abs(Num(A,K)) > 1.e100) return false;
	if (const auto* Inputs = Obj(A,TEXT("inputs")))
	{
		if (Inputs->Values.Num() > 64) return false;
		for (const auto& Pair : Inputs->Values) if (!Id(FString(*Pair.Key)) || Pair.Value->Type != EJson::Number || !(FMath::Abs(Pair.Value->AsNumber()) <= 1.e100)) return false;
	}
	return true;
}

/** Will this effect, or one that it starts, ever ask for a random number? */
static bool Rolls(const FEffects& E, const FJsonObject& D, int32 Depth = 0)
{
	const auto* Needs = Obj(D,TEXT("needs"));
	if (NeedsSeed(D) || (Needs && Needs->HasField(TEXT("chance")) && (Obj(*Needs,TEXT("chance")) || Num(*Needs,TEXT("chance")) < 1))) return true;
	if (Depth < 8)
		for (const auto& V : Arr(D,TEXT("starts")))
			if (const auto* Child = E.Definition(Str(*V->AsObject(),TEXT("effect"))); Child && Rolls(E,*Child,Depth+1)) return true;
	return false;
}

static bool SameProgram(const FEffects& E, const FJsonObject& L, const FJsonObject& R)
{
	if (Int(L,TEXT("pin")) && Int(L,TEXT("pin")) == Int(R,TEXT("pin")) && Str(L,TEXT("effect")) == Str(R,TEXT("effect"))) return true;
	auto A = Program(E.ProgramOf(L)), B = Program(E.ProgramOf(R));
	for (const auto& D : {A,B}) for (const TCHAR* K : {TEXT("revision"),TEXT("users"),TEXT("effect")}) D->RemoveField(K);
	return Same(FJsonValueObject(A),FJsonValueObject(B));
}
/** Equal members share one result, so everything that enters it has to agree. */
static bool Equal(const FJsonObject& L, const FJsonObject& R)
{
	for (const TCHAR* K : {TEXT("level"),TEXT("copies")}) if (Num(L,K,1) != Num(R,K,1)) return false;
	for (const TCHAR* K : {TEXT("origin"),TEXT("source"),TEXT("source_kind"),TEXT("grant")}) if (Str(L,K) != Str(R,K)) return false;
	for (const TCHAR* K : {TEXT("inputs"),TEXT("snapshots"),TEXT("tags"),TEXT("labels")})
	{
		const auto A = L.TryGetField(K), B = R.TryGetField(K);
		if ((A != nullptr) != (B != nullptr) || (A && !Same(*A,*B))) return false;
	}
	return true;
}
/** The place of a rule that an application brings along although the definition of its effect says something else. */
static FString OwnRule(const FJsonObject& A, const FJsonObject& D)
{
	TSharedPtr<FJsonObject> Own;
	for (const TCHAR* K : {TEXT("lifetime"),TEXT("seconds"),TEXT("duration_ms"),TEXT("period"),TEXT("period_ms"),TEXT("at_once"),TEXT("final_tick"),TEXT("clock"),TEXT("while_active"),TEXT("on_tick"),TEXT("stacking"),
		TEXT("needs"),TEXT("reacts"),TEXT("alters"),TEXT("starts"),TEXT("calculates"),TEXT("shows"),TEXT("components"),TEXT("protected"),TEXT("ends_on_death"),TEXT("travels"),TEXT("seen_by")})
	{
		if (!A.HasField(K)) continue;
		if (!Own) Own = Program(A);
		const auto Mine = Own->TryGetField(K), Known = D.TryGetField(K);
		if (Mine && (!Known || !Same(*Mine,*Known))) return K;
	}
	return {};
}

/** The member that makes room in a full group. */
static FString FirstToLeave(const FEffects& E, const FJsonObject& Policy, const TArray<FString>& Members)
{
	if (Str(Policy,TEXT("leaves_first")) == TEXT("newest")) return Members.Last();
	if (SharesClock(&Policy)) return Members[0];
	// Each one has a clock of its own, so it is the one that ends first.
	FString First = Members[0];
	int64 Least = MAX_int64;
	for (const FString& ID : Members)
	{
		const auto& M = *E.Member(ID);
		const int64 Left = M.HasField(TEXT("end")) ? Int(M,TEXT("end")) - Int(M,TEXT("paused_at"),E.Time(M)) : MAX_int64;
		if (Left < Least) { Least = Left; First = ID; }
	}
	return First;
}

/** Another seed for the next thing that the same decision of the host brings. */
static int32 NextSeed(int64 Seed, const FString& Place) { return int32(World::Draw(TEXT("effect_seed|") + LexToString(Seed) + TEXT("|") + Place,MAX_uint32)); }

static bool WantsEqual(const FJsonObject* Policy) { return Policy && (Str(*Policy,TEXT("numbers")) == TEXT("equal") || Bool(*Policy,TEXT("only_equal"))); }

bool FEffects::Apply(const FJsonObject& A, const FAdmission& How)
{
	bJoined = false;
	const FString Name = Str(A,TEXT("effect")), Owner = Str(A,TEXT("owner"));
	const auto* Life = Target(Owner);
	const bool bGrant = Provider() == TEXT("items") && A.HasField(TEXT("grant")), bAbsent = Id(Owner) && Away(Owner), bUnread = Life && Life->HasField(TEXT("quarantine"));
	// A thing can come to somebody who is not there, by mail for example. What it gives begins with the return.
	if ((bAbsent || bUnread) && !How.bRestoring && !bGrant) return C.Fail(TEXT("owner_away"));
	if (!ValidApplication(A)) return C.Fail(TEXT("invalid_effect"));
	if (const auto* Roles = How.Origin ? Obj(*How.Origin,TEXT("role_generations")) : nullptr)
		for (const auto& Pair : Roles->Values)
			if (GenerationOf(RoleID(A,FString(*Pair.Key))) != Int(*Roles,FString(*Pair.Key))) return C.Fail(TEXT("stale_owner"));

	auto M = MakeShared<FJsonObject>();
	M->SetStringField(TEXT("effect"),Name);
	const bool bStored = How.Origin && (How.Origin->HasField(TEXT("program")) || How.Origin->HasField(TEXT("pin")));
	const auto* Catalog = bStored || How.bRestoring ? nullptr : Definition(Name);
	bool bInline = false;
	if (bStored) { for (const TCHAR* K : {TEXT("program"),TEXT("pin")}) if (How.Origin->HasField(K)) M->SetField(K,How.Origin->TryGetField(K)); }
	else if (Catalog)
	{
		// The definition holds the rules of a known effect. Other ones would be passed over without a word.
		if (const FString Field = OwnRule(A,*Catalog); !Field.IsEmpty())
		{
			C.Output->SetStringField(TEXT("field"),Field);
			C.Where = Field;
			return C.Fail(TEXT("known_effect"));
		}
		M->SetNumberField(TEXT("pin"),Int(*Catalog,TEXT("revision")));
	}
	else
	{
		for (const TCHAR* K : {TEXT("on_tick"),TEXT("while_active"),TEXT("labels"),TEXT("gives"),TEXT("alters"),TEXT("lifetime"),TEXT("duration_ms"),TEXT("seconds"),TEXT("reacts")}) bInline |= A.HasField(K);
		if (!bInline || bGrant) return C.Fail(TEXT("unknown_effect"));
		if (!CheckProgram(C,A)) return false;
		M->SetObjectField(TEXT("program"),Program(A));
	}
	if (Catalog && A.HasField(TEXT("revision")) && Int(A,TEXT("revision")) != Int(*Catalog,TEXT("revision"))) return C.Fail(TEXT("stale_definition"));
	// Keep the program while the catalog and other rows change.
	const auto Pinned = MakeShared<FJsonObject>(ProgramOf(*M));
	const auto& D = *Pinned;
	if (D.Values.IsEmpty()) return C.Fail(TEXT("unknown_effect"));
	if (How.Origin && How.Origin->HasField(TEXT("program")) && !CheckProgram(C,D,true)) return false;
	if (!KnowsClock(Str(D,TEXT("clock")))) return C.Fail(TEXT("unknown_calendar"));
	const bool bInstant = Lifetime(D) == TEXT("instant");
	// Validate launch evidence before any refresh or replacement. An
	// expired stack can otherwise bypass the check or change its own inputs.
	if (A.HasField(TEXT("calculated")) || D.HasField(TEXT("calculates")))
	{
		for (const auto& V : Arr(D,TEXT("calculates")))
			if (bInline && Str(*V->AsObject(),TEXT("when")) != TEXT("tick")) return C.Fail(TEXT("catalog_required"));
		auto Launch = Clone(A);
		Launch->RemoveField(TEXT("calculated"));
		if (!How.bRestoring && !BindCalculations(A,D,*Launch,false)) return false;
		if (Launch->HasField(TEXT("calculated"))) M->SetField(TEXT("calculated"),Launch->TryGetField(TEXT("calculated")));
	}
	for (const auto& V : Arr(D,TEXT("starts")))
		if (!Definition(Str(*V->AsObject(),TEXT("effect")))) return C.Fail(TEXT("missing_child"));
	if (bGrant && !SupportsItemGrant(D)) return C.Fail(TEXT("incompatible_grant"));
	const int64 Generation = GenerationOf(Owner);
	if (A.HasField(TEXT("generation")) && Int(A,TEXT("generation"),-1) != Generation) return C.Fail(TEXT("stale_owner"));
	// A wound on something that has no health could never do anything. Worn gear may be of no use to somebody.
	bool bOther = bGrant || (!bInstant && (D.HasField(TEXT("starts")) || D.HasField(TEXT("components"))));
	for (const TCHAR* K : {TEXT("while_active"),TEXT("labels"),TEXT("alters")}) bOther |= D.HasField(K);
	if (const FList& Hits = Arr(D,TEXT("on_tick")); !Hits.IsEmpty() && !bOther)
	{
		const auto* Body = Target(Owner);
		const auto* Fields = Body ? Obj(*Body,TEXT("attributes")) : nullptr;
		if (!Fields || !Hits.ContainsByPredicate([&](const auto& V) { return Fields->HasField(Str(*V->AsObject(),TEXT("attribute"))); })) return C.Fail(TEXT("unheld"));
	}
	const auto* Policy = StackingOf(D);
	const FString By = Policy ? Str(*Policy,TEXT("by"),TEXT("target")) : FString(TEXT("none"));
	const int64 Number_ = Following(TEXT("sequence"));
	const FString Handle = TEXT("effect_") + LexToString(Number_);
	FString Group = Owner + TEXT("/") + LexToString(Generation) + TEXT("/") + Name;
	if (By == TEXT("none")) Group += TEXT("/") + Handle;
	if (By == TEXT("origin"))
	{
		if (!Id(Str(A,TEXT("origin")))) return C.Fail(TEXT("missing_origin"));
		Group += TEXT("/") + Str(A,TEXT("origin"));
	}
	if (By == TEXT("source"))
	{
		if (!Id(Str(A,TEXT("source")))) return C.Fail(TEXT("missing_source"));
		Group += TEXT("/") + Provider() + TEXT("/") + Str(A,TEXT("source")) + TEXT("/") + Str(A,TEXT("grant"));
		// An item and a spell can share an ID.
		if (A.HasField(TEXT("source_kind"))) Group += TEXT("/") + Str(A,TEXT("source_kind"));
	}
	const bool bStrongest = Policy && Str(*Policy,TEXT("numbers")) == TEXT("strongest");
	if (bStrongest && !Policy->HasField(TEXT("strength")) && !A.HasTypedField<EJson::Number>(TEXT("strength"))) return C.Fail(TEXT("missing_strength"));

	M->SetStringField(TEXT("handle"),Handle);
	M->SetStringField(TEXT("owner"),Owner);
	M->SetStringField(TEXT("group"),Group);
	M->SetNumberField(TEXT("sequence"),Number_);
	M->SetNumberField(TEXT("revision"),1);
	if (Generation) M->SetNumberField(TEXT("generation"),Generation);
	for (const TCHAR* K : {TEXT("inputs"),TEXT("origin"),TEXT("source"),TEXT("grant"),TEXT("level"),TEXT("strength"),TEXT("copies"),TEXT("seed"),TEXT("use"),TEXT("source_kind"),TEXT("others")})
		if (A.HasField(K)) M->SetField(K,A.TryGetField(K));
	if (!bInline)
	{
		// Words that the host adds to this one application.
		auto Labels = Arr(A,TEXT("labels"));
		for (const auto& V : Arr(A,TEXT("gives"))) if (V->Type != EJson::String || !Has(Labels,V->AsString())) Labels.Add(V);
		if (!IdList(A,TEXT("tags")) || !IdList(A,TEXT("labels")) || !IdList(A,TEXT("gives")) || Arr(A,TEXT("tags")).Num() > 64 || Labels.Num() > 64 || (bInstant && !Labels.IsEmpty())) return C.Fail(TEXT("invalid_effect"));
		if (!Arr(A,TEXT("tags")).IsEmpty()) M->SetArrayField(TEXT("tags"),Arr(A,TEXT("tags")));
		if (!Labels.IsEmpty()) M->SetArrayField(TEXT("labels"),Labels);
	}
	if (D.HasField(TEXT("clock"))) M->SetField(TEXT("clock"),D.TryGetField(TEXT("clock")));
	if (How.Origin)
	{
		for (const TCHAR* K : {TEXT("chain"),TEXT("depth")}) if (How.Origin->HasField(K)) M->SetField(K,How.Origin->TryGetField(K));
		if (const auto* Taken = Obj(*How.Origin,TEXT("snapshots"))) M->SetObjectField(TEXT("snapshots"),Clone(*Taken));
	}
	if (How.Origin && How.Origin->HasField(TEXT("origin_labels"))) M->SetField(TEXT("origin_labels"),How.Origin->TryGetField(TEXT("origin_labels")));
	else
	{
		FList Words;
		if (A.HasField(TEXT("origin"))) for (const FString& Label : LabelsOf(Str(A,TEXT("origin")))) Words.Add(MakeShared<FJsonValueString>(Label));
		M->SetArrayField(TEXT("origin_labels"),Words);
	}
	// A seed of the host is its decision: the same one gives the same numbers, whatever else has happened. A launch and a
	// reaction go on with the luck that they have taken along.
	int64 Luck_ = M->HasField(TEXT("seed")) ? 2 : 1;
	if (How.Origin) Luck_ = Int(*How.Origin,TEXT("random_version"),1);
	if (!M->HasField(TEXT("seed")) && !How.bRestoring && Rolls(*this,D))
	{
		// The decision of the host is drawn once and stays with the effect. A preview does not decide anything.
		if (!IsPreview()) M->SetNumberField(TEXT("seed"),int64(C.Random(FString::Printf(TEXT("effect|%s|%s|%s|%u"),*Name,*Owner,*Handle,C.Slot)) * 4294967296.) + MIN_int32);
	}
	if (M->HasField(TEXT("seed"))) M->SetNumberField(TEXT("random_version"),Luck_);

	if (!How.bRestoring && !Admit(*M)) return false;
	if (const auto* Needs = How.bRestoring ? nullptr : Obj(D,TEXT("needs")); Needs && Needs->HasField(TEXT("chance")))
	{
		double Odds = 1;
		if (!Number(*Needs,TEXT("chance"),*M,Odds)) return C.Fail(TEXT("missing_number"));
		if (Odds < 1 && !IsPreview())
		{
			// A launch has its number since it was made. An arrow that misses would else be tried again until it hits.
			FString Stream = TEXT("effect_chance_v1|") + LexToString(Int(*M,TEXT("seed"))) + TEXT("|") + Name + TEXT("|") + Owner;
			if (Luck_ != 2) Stream += TEXT("|") + (How.Origin && !How.bChild ? Str(*How.Origin,TEXT("handle"),Handle) : Handle) + (Rows().HasField(TEXT("trial")) ? TEXT("|trial") : TEXT(""));
			if (double(World::Draw(Stream,MAX_uint32))/double(MAX_uint32) >= Odds) return C.Fail(TEXT("chance"));
		}
	}
	int64 Duration = 0, Period = 0;
	if (!Span(D,TEXT("seconds"),TEXT("duration_ms"),*M,Duration) || !Span(D,TEXT("period"),TEXT("period_ms"),*M,Period))
		return C.Fail(Lack == ELack::Never && LackOf != TEXT("overflow") && !Listed(TEXT("seconds duration_ms period period_ms"),LackOf) ? TEXT("missing_number") : Lack == ELack::Waits ? TEXT("missing_number") : TEXT("invalid_duration"));
	if (Time(*M) > LastMillisecond - FMath::Max(Duration,Period)) return C.Fail(TEXT("clock_overflow"));
	if (How.bRestoring && (bInstant || !OptionalIntegers(A,{TEXT("ordinal"),TEXT("remaining"),TEXT("next_in_ms")},0) || (Duration && (!A.HasField(TEXT("remaining")) || Int(A,TEXT("remaining")) > Duration)) ||
		(Period && (!A.HasField(TEXT("next_in_ms")) || Int(A,TEXT("next_in_ms")) > Period)))) return C.Fail(TEXT("invalid_migration"));
	bool bPinned = false;
	auto Take = [&]()
	{
		if (bPinned) return true;
		bPinned = true;
		if (!Pin(*M)) return false;
		if (!Policy || !Policy->HasField(TEXT("strength"))) return true;
		double Strength;
		if (!Number(*Policy,TEXT("strength"),*M,Strength)) return C.Fail(TEXT("missing_strength"));
		M->SetNumberField(TEXT("strength"),Strength);
		return true;
	};

	auto Existing = By == TEXT("none") ? TArray<FString>() : InGroup(Group);
	bool bRefresh = false, bOverflow = false;
	if (How.bRestoring && !Existing.IsEmpty()) return C.Fail(TEXT("invalid_migration"));
	if (Policy && !Existing.IsEmpty())
	{
		const auto Old = Hold(Existing[0]);
		if (!SameProgram(*this,*Old,*M)) return C.Fail(TEXT("program_conflict"));
		if (WantsEqual(Policy) && (!Take() || !Equal(*Old,*M))) return C.Fail(TEXT("different"));
		// A shared deadline has one length. Only the strongest may differ, and it never shortens the rest.
		if (SharesClock(Policy) && Duration && !bStrongest && LengthOf(*this,*Old) != Duration) return C.Fail(TEXT("different_duration"));
		if (Period && Str(*Policy,TEXT("rhythm")) != TEXT("own") && Int(*Old,TEXT("period")) != Period) return C.Fail(TEXT("different_period"));
		if (Existing.Num() >= Int(*Policy,TEXT("max"),1))
		{
			// A full group must never refresh another grant's handle or
			// evict an equipped contributor behind the inventory's back.
			if (bGrant || Existing.ContainsByPredicate([&](const FString& ID) { return Bool(*Member(ID),TEXT("equipment_grant")); })) return C.Fail(TEXT("stack_full"));
			bOverflow = true;
			const auto Full = Str(*Policy,TEXT("full"),SharesClock(Policy) ? TEXT("refresh") : TEXT("replace"));
			if (Full != TEXT("refresh") && Full != TEXT("refuse") && Bool(D,TEXT("protected"))) return C.Fail(TEXT("protected"));
			if (Full == TEXT("clear"))
			{
				const auto Last = Clone(*Old);
				for (const FString& ID : Existing) if (!End(ID,C.Now,EEnd::Removed,TEXT("cleared"))) return false;
				if (!Trigger(TEXT("full"),*Last) || !Reconcile()) return false;
				C.Output = MakeShared<FJsonObject>();
				C.Output->SetStringField(TEXT("status"),TEXT("cleared"));
				return true;
			}
			if (Full == TEXT("replace"))
			{
				if (!End(FirstToLeave(*this,*Policy,Existing),C.Now,EEnd::Removed,TEXT("replaced"))) return false;
				Existing = InGroup(Group);
			}
			else if (Full == TEXT("refresh") && SharesClock(Policy)) bRefresh = true;
			else return C.Fail(TEXT("stack_full"));
		}
		const auto Again = Str(*Policy,TEXT("again"),TEXT("restart"));
		int64 Cap = 0;
		if (Duration && Again == TEXT("extend") && (!Span(*Policy,TEXT("extend_to"),TEXT("extend_to_ms"),*M,Cap) || Cap < Duration)) return C.Fail(TEXT("invalid_extension"));
		const bool bRhythm = Period && Str(*Policy,TEXT("rhythm")) == TEXT("restart");
		if (SharesClock(Policy) || bRhythm)
			for (const FString& ID : Existing)
			{
				auto& Other = Edit(ID);
				const int64 Base = Int(Other,TEXT("paused_at"),Time(Other));
				if (Duration && SharesClock(Policy))
				{
					if (Again == TEXT("extend")) Other.SetNumberField(TEXT("end"),FMath::Min(Base + Cap,Int(Other,TEXT("end")) + Duration));
					else if (Again != TEXT("keep")) Other.SetNumberField(TEXT("end"),bStrongest ? FMath::Max(Int(Other,TEXT("end")),Base + Duration) : Base + Duration);
				}
				if (bRhythm) Other.SetNumberField(TEXT("next"),Base + Period);
				Other.SetNumberField(TEXT("revision"),Int(Other,TEXT("revision"))+1);
			}
	}
	if (bRefresh)
	{
		const FString Kept = Existing.Last();
		if (!Trigger(TEXT("full"),*Hold(Kept))) return false;
		const auto Prior = Hold(Kept);
		if (!Prior) { C.Output->SetStringField(TEXT("status"),TEXT("ended")); return Reconcile(); }
		Report(*Prior);
		Event(TEXT("effect_refreshed"),*Prior,C.Now);
		return Reconcile();
	}

	Head().SetNumberField(TEXT("sequence"),Number_);
	if (bGrant) M->SetBoolField(TEXT("equipment_grant"),true);
	M->SetStringField(TEXT("cue_group"),Existing.IsEmpty() ? Handle : Str(*Member(Existing[0]),TEXT("cue_group"),Existing[0]));
	if (How.Activation && !bGrant)
	{
		const auto& Use = *How.Activation;
		M->SetStringField(TEXT("use_owner"),Str(Use,TEXT("owner")));
		M->SetNumberField(TEXT("use_generation"),Int(Use,TEXT("generation")));
		M->SetNumberField(TEXT("use_version"),Int(Use,TEXT("version")));
		M->SetNumberField(TEXT("use_occurrence"),Int(Use,TEXT("occurrence")));
		if (Bool(Use,TEXT("cancellable"))) M->SetBoolField(TEXT("use_cancellable"),true);
		if (!Arr(Use,TEXT("tags")).IsEmpty()) M->SetArrayField(TEXT("use_tags"),Arr(Use,TEXT("tags")));
	}
	M->SetBoolField(TEXT("follows"),IsLiving(D));
	if (!Take() || (!How.bRestoring && !Cleanse(*M))) return false;
	if (const auto* Needs = Obj(D,TEXT("needs")))
	{
		if (const auto* Work = Obj(*Needs,TEXT("to_work")))
		{
			const int32 Working = Match(*Work,*M);
			if (Working != 1) M->SetBoolField(TEXT("inhibited"),true);
			FList Check;
			if (Working == 0 && Needs->HasField(TEXT("pauses")) && Capture(*M,TEXT("while_active"),Check)) M->SetBoolField(TEXT("partial_hold"),true);
		}
		if (const auto* Last = Obj(*Needs,TEXT("to_last")); Last && Match(*Last,*M) != 1) return C.Fail(TEXT("not_now"));
	}
	const int64 Now = Time(*M);
	if (Duration)
	{
		M->SetNumberField(TEXT("end"),Now + (How.bRestoring ? Int(A,TEXT("remaining")) : Duration));
		if (Obj(D,TEXT("seconds")) || Obj(D,TEXT("duration_ms"))) M->SetNumberField(TEXT("duration"),Duration);
	}
	if (Period)
	{
		M->SetNumberField(TEXT("period"),Period);
		M->SetNumberField(TEXT("next"),Now + (How.bRestoring ? Int(A,TEXT("next_in_ms")) : Period));
	}
	if (How.bRestoring) M->SetNumberField(TEXT("ordinal"),Int(A,TEXT("ordinal")));
	if (bAbsent || bUnread)
	{
		if (bAbsent) Ensure(*M,TEXT("freezes")).SetBoolField(TEXT("@owner"),true);
		if (bUnread) Ensure(*M,TEXT("freezes")).SetBoolField(TEXT("@set"),true);
		M->SetNumberField(TEXT("paused_at"),Now);
	}
	if (Existing = InGroup(Group); Policy && !Existing.IsEmpty() && By != TEXT("none"))
	{
		// Join the clock of the group. A frozen member shows how much is left, not when it ends.
		const FJsonObject* First = nullptr;
		for (const FString& ID : Existing) if (const auto* Other = Member(ID); !First || (First->HasField(TEXT("paused_at")) && !Other->HasField(TEXT("paused_at")))) First = Other;
		const int64 Base = Int(*First,TEXT("paused_at"),Now);
		if (Duration && SharesClock(Policy)) M->SetNumberField(TEXT("end"),Now + FMath::Max<int64>(0,Int(*First,TEXT("end")) - Base));
		if (Period && Str(*Policy,TEXT("rhythm")) != TEXT("own"))
		{
			int64 Wait = Int(*First,TEXT("next")) - Base;
			// The first one may still wait for an input of an earlier beat.
			if (Wait <= 0 && First->HasField(TEXT("blocked"))) Wait = Period - (-Wait) % Period;
			M->SetNumberField(TEXT("next"),Now + FMath::Max<int64>(0,Wait));
		}
	}
	if (!bInstant)
	{
		Table(TEXT("live")).SetObjectField(Handle,M);
		Enlist(Handle);
		if (M->HasField(TEXT("inhibited"))) AskAgain(*M);
		if (How.bChild)
		{
			// The new effect carries the chain on until it ends.
			const FString Root = Str(*M,TEXT("chain"));
			if (!How.bQueued)
			{
				auto& Chain = Ensure(Table(TEXT("descendants")),Root);
				Chain.SetNumberField(TEXT("count"),Int(Chain,TEXT("count")) + Together.FindRef(Root));
				Chain.SetNumberField(TEXT("open"),Int(Chain,TEXT("open")) + 1);
				Together.Remove(Root);
			}
			bJoined = true;
		}
		if (!Sync(Group)) return false;
	}
	auto Row = [&]() { return bInstant ? TSharedPtr<FJsonObject>(M) : Hold(Handle); };
	Event(How.bRestoring ? TEXT("effect_restored") : TEXT("effect_applied"),*Row(),C.Now);
	const bool bChildJoined = bJoined;
	if (!How.bRestoring)
	{
		// A required child can end what has just begun. Then nothing of it happens any more.
		for (const TCHAR* Moment : {TEXT("applied"),Existing.IsEmpty() ? TEXT("first") : TEXT("stacked"),bOverflow ? TEXT("full") : TEXT("")})
			if (*Moment && Row() && !Trigger(Moment,*Row())) return false;
		if (const auto Self = Row(); Self && (bInstant || Bool(D,TEXT("at_once"))) && Works(*Self,TEXT("ticks")))
		{
			TGuardValue<bool> Initial(bImmediate,true);
			FList Entries;
			if (!Capture(*Self,TEXT("on_tick"),Entries)) return C.Fail(TEXT("missing_number"));
			if (!Execute(*Self,Entries,false)) return false;
			if (Row() && !Trigger(TEXT("ticked"),*Row())) return false;
		}
	}
	bJoined = bChildJoined;
	if (!Reconcile()) return false;
	if (const auto Self = Row()) Report(*Self);
	else
	{
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetStringField(TEXT("handle"),Handle);
		C.Output->SetStringField(TEXT("owner"),Owner);
		C.Output->SetStringField(TEXT("status"),TEXT("ended"));
	}
	return true;
}

/** A command may change a member of its own player. For somebody else's it needs the host. */
static bool MayChange(const FESGContext& C, const FString& Owner) { return !IsRestricted(C) || (!C.VisibleQuestions && C.Issuer == Owner); }

static bool ApplyEffect(FESGContext& C, const FJsonObject& A)
{
	if (C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	if (!E.Barrier(&A) || !E.Apply(A,FAdmission())) return false;
	E.Index();
	return true;
}

static bool HitOwner(FESGContext& C, const FJsonObject& A)
{
	if (C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	if (!OptionalIds(A,{TEXT("owner"),TEXT("attribute"),TEXT("op"),TEXT("striker"),TEXT("origin"),TEXT("source"),TEXT("source_kind"),TEXT("effect")}) || !IdList(A,TEXT("tags")) || !IdList(A,TEXT("labels")) ||
		!IdList(A,TEXT("origin_labels")) || !OptionalFields(A,EJson::Number,{TEXT("not_below"),TEXT("level")}) || !OptionalIntegers(A,{TEXT("generation"),TEXT("owner_revision")},0)) return C.Fail(TEXT("invalid_hit"));
	FEffects E(C);
	if (!E.Barrier(&A)) return false;
	const FString Owner = Str(A,TEXT("owner"));
	if (E.IsOut(Owner)) return C.Fail(TEXT("owner_away"));
	auto Subject = MakeShared<FJsonObject>(A);
	if (!Subject->HasField(TEXT("origin")) && A.HasField(TEXT("striker"))) Subject->SetField(TEXT("origin"),A.TryGetField(TEXT("striker")));
	if (!Subject->HasField(TEXT("origin_labels")))
	{
		// Armor can ask who strikes, also when nothing but a sword does.
		FList Words;
		for (const FString& Label : E.LabelsOf(Str(*Subject,TEXT("origin")))) Words.Add(MakeShared<FJsonValueString>(Label));
		Subject->SetArrayField(TEXT("origin_labels"),Words);
	}
	FBlow Blow;
	Blow.Subject = &*Subject;
	Blow.Cause = E.Cause;
	if (!E.Strike(A,Blow) || !E.Reconcile()) return false;
	E.Index();
	return true;
}

// A single Submit receipt owns the decision. The ordered entries are part
// of that receipt even for an instant effect or a refresh with no new member.
static bool Settle(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	const auto& Steps = Arr(A,TEXT("steps"));
	if (Steps.IsEmpty() || Steps.Num() > 64 || !OptionalFields(A,EJson::Boolean,{TEXT("together")})) return C.Fail(TEXT("invalid_batch"));
	for (const auto& Value : Steps)
	{
		if (Value->Type != EJson::Object) return C.Fail(TEXT("invalid_entry"));
		const auto& Step = *Value->AsObject();
		const auto Op = Str(Step,TEXT("do"));
		if ((Op != TEXT("effect_apply") && Op != TEXT("effect_hit")) || !Id(Str(Step,TEXT("owner"))) || Step.HasField(TEXT("when")) || Step.HasField(TEXT("ask")) || Step.HasField(TEXT("then")) || Step.HasField(TEXT("else")) ||
			!OptionalIntegers(Step,{TEXT("generation")},0) || (Op == TEXT("effect_apply") ? !Id(Str(Step,TEXT("effect"))) : (!Id(Str(Step,TEXT("attribute"))) || !Step.HasTypedField<EJson::Number>(TEXT("amount")))))
			return C.Fail(TEXT("invalid_entry"));
	}
	// Targets of an area can succeed on their own. Otherwise one refusal refuses all.
	const bool bTogether = Bool(A,TEXT("together"),true);
	// Each step belongs to whoever asked for the settlement. The same source has one stack, with or without it.
	const TGuardValue<FString> Behalf(C.Module,C.Caller);
	FList Entries;
	int32 Refused = 0;
	for (int32 Index=0; Index<Steps.Num(); ++Index)
	{
		const auto& Step = *Steps[Index]->AsObject();
		const auto Op = Str(Step,TEXT("do"));
		TGuardValue<uint32> Draws(C.Slot,(C.Slot ^ uint32(Index+1)) * 16777619u);
		auto Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("ordinal"),Index);
		Row->SetStringField(TEXT("operation"),Op);
		for (const TCHAR* Field : {TEXT("owner"),TEXT("effect"),TEXT("attribute"),TEXT("seed")}) if (Step.HasField(Field)) Row->SetField(Field,Step.TryGetField(Field));
		if (Op == TEXT("effect_apply"))
		{
			const auto* D = FEffects(C).Definition(Str(Step,TEXT("effect")));
			Row->SetNumberField(TEXT("version"),Int(D ? *D : Step,TEXT("version"),1));
			if (D) Row->SetNumberField(TEXT("revision"),Int(*D,TEXT("revision")));
		}
		if (bTogether) { if (!C.Run(Op,Step)) return false; }
		else if (FString Refusal; !C.Attempt([&] { return C.Run(Op,Step); },Refusal))
		{
			if (IsCapacity(Refusal) || IsNotNow(Refusal,false)) return C.Fail(Refusal);
			Row->SetStringField(TEXT("refused"),Refusal);
			++Refused;
			Entries.Add(MakeShared<FJsonValueObject>(Row));
			continue;
		}
		Row->SetObjectField(TEXT("result"),C.Output);
		Entries.Add(MakeShared<FJsonValueObject>(Row));
	}
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetArrayField(TEXT("entries"),MoveTemp(Entries));
	if (!bTogether) C.Output->SetNumberField(TEXT("refused"),Refused);
	return true;
}

bool AmendMember(FEffects& E, const FString& Handle, const FJsonObject& A)
{
	auto& C = E.C;
	if (!OptionalFields(A,EJson::Number,{TEXT("level"),TEXT("strength")}) || !OptionalIntegers(A,{TEXT("copies")},1,1000000000) || !OptionalFields(A,EJson::Object,{TEXT("inputs")}) ||
		!OptionalIntegers(A,{TEXT("remaining"),TEXT("next_in_ms")},1,2147483647000LL) || !OptionalIntegers(A,{TEXT("add_ms")},-2147483647000LL,2147483647000LL)) return C.Fail(TEXT("invalid_amendment"));
	bool bAnything = C.Caller == TEXT("items");
	for (const TCHAR* K : {TEXT("level"),TEXT("copies"),TEXT("strength"),TEXT("inputs"),TEXT("remaining"),TEXT("add_ms"),TEXT("next_in_ms")}) bAnything |= A.HasField(K);
	if (!bAnything) return C.Fail(TEXT("invalid_amendment"));
	auto Probe = MakeShared<FJsonObject>(A);
	Probe->SetStringField(TEXT("effect"),TEXT("x"));
	if (!Probe->HasField(TEXT("owner"))) Probe->SetStringField(TEXT("owner"),TEXT("x"));
	Probe->RemoveField(TEXT("revision"));
	if (A.HasField(TEXT("inputs")) && !ValidApplication(*Probe)) return C.Fail(TEXT("invalid_amendment"));
	E.Block(Handle,-1);
	auto& M = E.Edit(Handle);
	for (const TCHAR* K : {TEXT("copies"),TEXT("strength"),TEXT("level")}) if (A.HasField(K)) M.SetNumberField(K,Num(A,K));
	if (const auto* Inputs = Obj(A,TEXT("inputs"))) M.SetObjectField(TEXT("inputs"),Clone(*Inputs));
	const auto* Policy = StackingOf(E.ProgramOf(M));
	const FString Group = Str(M,TEXT("group"));
	if (Policy && Policy->HasField(TEXT("strength")))
	{
		double Strength;
		if (!E.Number(*Policy,TEXT("strength"),M,Strength)) return C.Fail(TEXT("missing_strength"));
		M.SetNumberField(TEXT("strength"),Strength);
	}
	const auto Members = E.InGroup(Group);
	if (WantsEqual(Policy))
		for (const FString& Other : Members) if (Other != Handle && !Equal(*E.Member(Other),*E.Member(Handle))) return C.Fail(TEXT("different"));
	if (A.HasField(TEXT("remaining")) || A.HasField(TEXT("add_ms")) || A.HasField(TEXT("next_in_ms")))
	{
		if ((A.HasField(TEXT("remaining")) || A.HasField(TEXT("add_ms"))) && !M.HasField(TEXT("end"))) return C.Fail(TEXT("invalid_amendment"));
		if (A.HasField(TEXT("next_in_ms")) && !M.HasField(TEXT("period"))) return C.Fail(TEXT("invalid_amendment"));
		// A group with one clock changes together.
		for (const FString& ID : SharesClock(Policy) ? Members : TArray<FString>{Handle})
		{
			auto& Other = E.Edit(ID);
			const int64 Base = Int(Other,TEXT("paused_at"),E.Time(Other));
			if (Other.HasField(TEXT("end")))
			{
				int64 Left = Int(A,TEXT("remaining"),Int(Other,TEXT("end"))-Base) + Int(A,TEXT("add_ms"));
				if (Left > LastMillisecond - Base) return C.Fail(TEXT("clock_overflow"));
				Other.SetNumberField(TEXT("end"),Base + FMath::Max<int64>(1,Left));
			}
			if (A.HasField(TEXT("next_in_ms"))) Other.SetNumberField(TEXT("next"),Base + Int(A,TEXT("next_in_ms")));
			if (ID != Handle) Other.SetNumberField(TEXT("revision"),Int(Other,TEXT("revision"))+1);
		}
	}
	auto& Done = E.Edit(Handle);
	Done.SetNumberField(TEXT("revision"),Int(Done,TEXT("revision"))+1);
	E.Dirty.Add(Str(Done,TEXT("owner")));
	E.Event(TEXT("effect_amended"),Done,C.Now);
	return true;
}

/** effect_stop, effect_keep, effect_amend, effect_remove and effect_repair_grant. One member by handle and revision,
 * or all members of an owner that answer a question. */
static bool Change(FESGContext& C, const FJsonObject& A)
{
	const FString Action = C.Operation, Asked = Str(A,TEXT("owner"));
	const bool bItems = C.Caller == TEXT("items"), bRemove = Action == TEXT("effect_remove"), bAmend = Action == TEXT("effect_amend"), bRepair = Action == TEXT("effect_repair_grant");
	const bool bMany = !A.HasField(TEXT("handle")) && A.HasField(TEXT("query"));
	if (C.VisibleQuestions || (!bRemove && !MayChange(C,Asked))) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	if (!E.Barrier()) return false;
	TArray<FString> Chosen;
	if (bMany)
	{
		FString Field;
		const auto* Query = Obj(A,TEXT("query"));
		if (!MayChange(C,Asked)) return C.Fail(TEXT("access_denied"));
		if (bRepair || bAmend || !Id(Asked) || !Query || (!Query->Values.IsEmpty() && !CheckCondition(*Query,Field)) || !OptionalIntegers(A,{TEXT("count"),TEXT("stacks")},1,128) ||
			(A.HasField(TEXT("count")) && A.HasField(TEXT("stacks")))) return C.Fail(TEXT("invalid_filter"));
		if (A.HasField(TEXT("generation")) && Int(A,TEXT("generation"),-1) != E.GenerationOf(Asked)) return C.Fail(TEXT("stale_owner"));
		if (bRemove)
		{
			auto Filter = MakeShared<FJsonObject>(*Query);
			if (Bool(A,TEXT("protected")) && IsRestricted(C)) return C.Fail(TEXT("access_denied"));
			for (const TCHAR* K : {TEXT("count"),TEXT("stacks"),TEXT("whole"),TEXT("protected")}) if (A.HasField(K)) Filter->SetField(K,A.TryGetField(K));
			Chosen = Choose(E,Asked,*Filter,FString(),FString());
		}
		else for (const FString& Handle : E.Ordered(Asked)) if (Query->Values.IsEmpty() || E.Match(*Query,*E.Hold(Handle)) == 1) Chosen.Add(Handle);
	}
	else
	{
		const auto* M = E.Member(Str(A,TEXT("handle")));
		if (!M) return C.Fail(TEXT("ended"));
		if (Str(*M,TEXT("owner")) != Asked || (!bItems && Int(*M,TEXT("revision")) != Int(A,TEXT("revision")))) return C.Fail(TEXT("changed_already"));
		if (A.HasField(TEXT("generation")) && Int(A,TEXT("generation"),-1) != Int(*M,TEXT("generation"))) return C.Fail(TEXT("stale_owner"));
		if (Bool(*M,TEXT("equipment_grant")) ? !bItems && (bRemove || bAmend || bRepair) : bRepair) return C.Fail(TEXT("active_item_grants"));
		// Whoever has cast an effect may also end it, wherever it is.
		if (!MayChange(C,Asked) && Str(*M,TEXT("origin")) != C.Issuer && Str(*M,TEXT("use_owner")) != C.Issuer) return C.Fail(TEXT("access_denied"));
		Chosen.Add(Str(A,TEXT("handle")));
	}
	const FString Raw = Str(A,TEXT("reason"),TEXT("absent"));
	const bool bStop = Action == TEXT("effect_stop");
	if (!OptionalIds(A,{TEXT("why")}) || (!bRemove && !bAmend && !bRepair && (!OptionalFields(A,EJson::Boolean,{TEXT("ticks_only")}) || !Choice(A,TEXT("resume"),TEXT("keep restart tick")) ||
		(A.HasField(TEXT("reason")) && !Id(Raw) && !Raw.StartsWith(TEXT("@")))))) return C.Fail(TEXT("invalid_reason"));
	if (bMany)
	{
		if (!bRemove && bStop && Raw.StartsWith(TEXT("@"))) return C.Fail(TEXT("invalid_reason"));
		// Members of one group stay together, so the group decides once.
		if (!bRemove) Chosen.StableSort([&](const FString& L, const FString& R) { return Str(*E.Member(L),TEXT("group")).Compare(Str(*E.Member(R),TEXT("group")),ESearchCase::CaseSensitive) < 0; });
		const auto Work = E.Chore(bRemove ? TEXT("remove") : bStop ? TEXT("stop") : TEXT("keep"),Asked,Chosen);
		if (A.HasField(TEXT("why"))) Work->SetField(TEXT("why"),A.TryGetField(TEXT("why")));
		if (!bRemove)
		{
			// A name belongs to whoever gave it. The host can also let go what the module itself holds, by its full name.
			if (!Raw.StartsWith(TEXT("@"))) Work->SetStringField(TEXT("reason"),C.Issuer + TEXT("/") + Raw);
			if (!bStop && !IsRestricted(C)) Work->SetStringField(TEXT("or_reason"),Raw);
			for (const TCHAR* K : {TEXT("ticks_only"),TEXT("resume")}) if (A.HasField(K)) Work->SetField(K,A.TryGetField(K));
		}
		if (!E.Do(Work) || !E.Reconcile()) return false;
		// A tick at once belongs to the same command.
		if (!bRemove && !bStop && Str(A,TEXT("resume")) == TEXT("tick") && !E.Barrier()) return false;
		E.Index();
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetStringField(TEXT("owner"),Asked);
		C.Output->SetNumberField(TEXT("count"),Int(*Work,TEXT("count")));
		if (Work->HasField(TEXT("handles"))) C.Output->SetBoolField(TEXT("more"),true);
		return true;
	}
	const FString& Handle = Chosen[0];
	{
		const auto Row = E.Hold(Handle);
		const FString Group = Str(*Row,TEXT("group"));
		if (bRemove) { if (!E.End(Handle,C.Now,EEnd::Removed,Str(A,TEXT("why")))) return false; }
		else if (bAmend) { if (!AmendMember(E,Handle,A) || !E.Sync(Group)) return false; }
		else if (bRepair) { if (!E.Sync(Group)) return false; }
		else
		{
			const auto* Freezes = Obj(*Row,TEXT("freezes"));
			const auto* Silences = Obj(*Row,TEXT("silences"));
			const bool bHeld = (Freezes && Freezes->HasField(Raw)) || (Silences && Silences->HasField(Raw));
			if (Raw.StartsWith(TEXT("@")) && (bStop || !bHeld)) return C.Fail(TEXT("invalid_reason"));
			const FString Reason = !bStop && !IsRestricted(C) && bHeld ? Raw : C.Issuer + TEXT("/") + Raw;
			if (!E.Pause(Handle,Reason,bStop,Bool(A,TEXT("ticks_only")),Str(A,TEXT("resume"),TEXT("keep")),false) || !E.Sync(Group)) return false;
		}
	}
	if (!E.Reconcile()) return false;
	// A tick at once belongs to the same command.
	if (Action == TEXT("effect_keep") && Str(A,TEXT("resume")) == TEXT("tick") && !E.Barrier()) return false;
	const auto Answer = C.Output;
	E.Index();
	C.Output = Answer;
	if (const auto* M = bRemove ? nullptr : E.Member(Handle)) E.Report(*M);
	return true;
}

TArray<FPlace> Orphans(const FEffects& E)
{
	TArray<FPlace> Found;
	const auto* Attributes = Obj(*E.C.Root,TEXT("attributes"));
	const auto* Owners = Attributes ? Obj(*Attributes,TEXT("owners")) : nullptr;
	if (Owners)
		for (const auto& Pair : Owners->Values)
			if (const auto* Sources = Obj(*Pair.Value->AsObject(),TEXT("sources")))
				for (const auto& Entry : Sources->Values)
					if (FString Handle = FString(*Entry.Key); Handle.RemoveFromStart(TEXT("effects/"),ESearchCase::CaseSensitive) && !E.Member(Handle)) Found.Emplace(FString(*Pair.Key),Handle);
	Found.Sort([](const auto& L, const auto& R) { return L.Key == R.Key ? L.Value < R.Value : L.Key < R.Key; });
	return Found;
}
bool Retract(const FEffects& E, const FPlace& Orphan)
{
	FJsonObject A;
	A.SetStringField(TEXT("owner"),Orphan.Key);
	A.SetNumberField(TEXT("generation"),E.GenerationOf(Orphan.Key));
	A.SetStringField(TEXT("source"),Orphan.Value);
	A.SetArrayField(TEXT("parts"),FList{});
	return E.C.Run(TEXT("attribute_modify"),A);
}

/** Restore the contribution of one worn grant, or without a handle those of all grants, page by page. With
 * prune_missing it takes back what a lost row has left behind. */
static bool RepairGrant(FESGContext& C, const FJsonObject& A)
{
	if (A.HasField(TEXT("handle"))) return Change(C,A);
	if (C.Caller != TEXT("items") || C.bResolvedIntent) return C.Fail(TEXT("permission_denied"));
	const int64 Limit = Int(A,TEXT("limit"),64), After = Int(A,TEXT("after"));
	if (Limit < 1 || Limit > 128 || After < 0) return C.Fail(TEXT("invalid_limit"));
	FEffects E(C);
	if (!Bool(A,TEXT("prune_missing")))
	{
		if (!E.Convert()) return E.Wait();
		// Only a contribution that differs costs a call, so one page covers many grants that are in order.
		int64 Through = After;
		bool bMore = false;
		for (const FString& Handle : E.Everybody())
		{
			const auto M = E.Hold(Handle);
			const int64 Order = Int(*M,TEXT("sequence"));
			if (Order <= After || !Bool(*M,TEXT("equipment_grant"))) continue;
			if (E.Written() >= Limit) { bMore = true; break; }
			if (!E.Sync(Str(*M,TEXT("group")))) return false;
			Through = Order;
		}
		const int32 Repaired = E.Written();
		if (!E.Reconcile()) return false;
		E.Index();
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetNumberField(TEXT("count"),Repaired);
		C.Output->SetNumberField(TEXT("after"),Through);
		C.Output->SetBoolField(TEXT("more"),bMore);
		return true;
	}
	const auto Lost = Orphans(E);
	const int32 Count = FMath::Min(Lost.Num(),int32(Limit));
	for (int32 I=0; I<Count; ++I) if (!Retract(E,Lost[I])) return false;
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("count"),Count);
	C.Output->SetBoolField(TEXT("more"),Lost.Num() > Count);
	return true;
}

// Whoever launches decides here and now. Reads of the target wait for the impact, unless the program says otherwise.
static void FreezeLaunch(FJsonObject& Node, const FString& Path)
{
	if (Node.HasField(TEXT("attribute")) && !Node.HasField(TEXT("when")) && Node.HasField(TEXT("of")) && !Listed(TEXT("owner target striker"),Str(Node,TEXT("of"))) && !Node.HasField(TEXT("at_least")) && !Node.HasField(TEXT("at_most")))
	{
		Node.SetStringField(TEXT("when"),TEXT("start"));
		Node.SetStringField(TEXT("slot"),Path);
	}
	for (const auto& Pair : Node.Values)
	{
		if (Pair.Value->Type == EJson::Object) FreezeLaunch(*Pair.Value->AsObject(),Path + TEXT("/") + Pair.Key);
		if (Pair.Value->Type != EJson::Array) continue;
		int32 Index = 0;
		for (const auto& V : Pair.Value->AsArray())
			if (const FString Place = Path + TEXT("/") + Pair.Key + TEXT("/") + LexToString(Index++); V->Type == EJson::Object) FreezeLaunch(*V->AsObject(),Place);
	}
}

static bool Prepared(FESGContext& C, const FJsonObject& A)
{
	const auto Key = Str(A,TEXT("preparation"));
	if (!Id(Key) || C.VisibleQuestions || (C.bResolvedIntent && !Bool(A,TEXT("authorized")))) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	if (!E.Barrier(&A)) return false;
	// A launch that never arrived is worth nothing after its time.
	if (const auto* Launches = E.Family(TEXT("prepared")))
		for (const FString& Other : World::SortedKeys(*Launches))
			if (const auto* Row = E.Find(TEXT("prepared"),Other); Other != Key && Int(*Row,TEXT("until")) <= C.Now) E.Erase(TEXT("prepared"),Other);
	const auto* Saved = E.Find(TEXT("prepared"),Key);
	if (C.Operation == TEXT("effect_prepare"))
	{
		if ((Saved && Int(*Saved,TEXT("until")) > C.Now) || Int(A,TEXT("ttl")) < 1 || Int(A,TEXT("ttl")) > MAX_int32 || Int(A,TEXT("ttl")) > LastMillisecond-C.Now) return C.Fail(TEXT("invalid_preparation"));
		if (!ValidApplication(A)) return C.Fail(TEXT("invalid_effect"));
		const auto* D = E.Definition(Str(A,TEXT("effect")));
		const auto* Source = E.Target(Str(A,TEXT("source")));
		const auto* Target = E.Target(Str(A,TEXT("owner")));
		if (!D || !Source || !Target || Source->HasField(TEXT("quarantine")) || Target->HasField(TEXT("quarantine")) ||
			Int(A,TEXT("generation"),-1) != Int(*Target,TEXT("generation")) || Int(A,TEXT("source_generation"),-1) != Int(*Source,TEXT("generation"))) return C.Fail(TEXT("stale_owner"));
		auto Record = MakeShared<FJsonObject>();
		for (const TCHAR* K : {TEXT("owner"),TEXT("source"),TEXT("origin"),TEXT("effect"),TEXT("generation"),TEXT("inputs"),TEXT("level"),TEXT("seed"),TEXT("copies"),TEXT("strength"),TEXT("others"),TEXT("source_kind"),TEXT("grant"),TEXT("tags"),TEXT("labels")})
			if (A.HasField(K)) Record->SetField(K,A.TryGetField(K));
		Record->SetStringField(TEXT("issuer"),C.Issuer);
		Record->SetNumberField(TEXT("until"),C.Now+Int(A,TEXT("ttl")));
		auto Frozen = Clone(*D);
		FreezeLaunch(*Frozen,TEXT("program"));
		Record->SetNumberField(TEXT("pin"),Int(*D,TEXT("revision")));
		Record->SetObjectField(TEXT("program"),Frozen);
		Record->SetStringField(TEXT("chain"),TEXT("prepared_")+Key);
		Record->SetStringField(TEXT("handle"),TEXT("prepared_")+Key);
		FList Words;
		if (A.HasField(TEXT("origin"))) for (const FString& Label : E.LabelsOf(Str(A,TEXT("origin")))) Words.Add(MakeShared<FJsonValueString>(Label));
		Record->SetArrayField(TEXT("origin_labels"),Words);
		Record->SetNumberField(TEXT("random_version"),Record->HasField(TEXT("seed")) ? 2 : 1);
		if (!Record->HasField(TEXT("seed")) && Rolls(E,*D))
			Record->SetNumberField(TEXT("seed"),int64(C.Random(TEXT("launch|") + Key) * 4294967296.) + MIN_int32);
		// Only values of the launch are taken along. The target is read when it is hit.
		if (!E.Pin(*Record,true)) return false;
		E.Table(TEXT("prepared")).SetObjectField(Key,Record);
		E.Index();
		C.Output->SetStringField(TEXT("preparation"),Key);
		C.Output->SetNumberField(TEXT("until"),Int(*Record,TEXT("until")));
		return true;
	}
	if (!Saved || Str(*Saved,TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("missing_preparation"));
	if (C.Now >= Int(*Saved,TEXT("until"))) return C.Fail(TEXT("expired_preparation"));
	const auto* Bindings = Obj(*Saved,TEXT("bindings"));
	if (!Bindings) return C.Fail(TEXT("stale_owner"));
	for (const auto& Pair : Bindings->Values)
	{
		const auto* Owner = E.Target(RoleID(*Saved,FString(*Pair.Key)));
		if (!Owner || Owner->HasField(TEXT("quarantine")) || Int(*Owner,TEXT("generation")) != Int(*Bindings,FString(*Pair.Key))) return C.Fail(TEXT("stale_owner"));
	}
	const auto Shot = Clone(*Saved);
	FAdmission How;
	How.Origin = &*Shot;
	auto Step = Clone(*Shot);
	for (const TCHAR* K : {TEXT("program"),TEXT("pin"),TEXT("chain"),TEXT("handle"),TEXT("issuer"),TEXT("until"),TEXT("bindings"),TEXT("snapshots"),TEXT("origin_labels"),TEXT("random_version")}) Step->RemoveField(K);
	if (!E.Apply(*Step,How)) return false;
	E.Erase(TEXT("prepared"),Key);
	E.Index();
	return true;
}

/** What one application would do, entry by entry. A part that nobody can know yet is named and left out. */
static void Describe(FEffects& E, const FJsonObject& A, FJsonObject& Out)
{
	const auto* D = E.Definition(Str(A,TEXT("effect")));
	const auto P = D ? MakeShared<FJsonObject>(*D) : Program(A);
	auto M = MakeShared<FJsonObject>(A);
	M->SetStringField(TEXT("handle"),TEXT("preview"));
	M->SetObjectField(TEXT("program"),P);
	FList Unknown;
	auto Name = [&](const FString& What) { if (!Has(Unknown,What)) Unknown.Add(MakeShared<FJsonValueString>(What)); };
	auto& Entries = Ensure(Out,TEXT("entries"));
	const bool bBeats = P->HasField(TEXT("period")) || P->HasField(TEXT("period_ms"));
	for (const TCHAR* List : {TEXT("on_tick"),TEXT("while_active")})
	{
		FList Found, Shown;
		TGuardValue<bool> Initial(E.bImmediate,!bBeats);
		E.Capture(*M,List,Found,true);
		for (const auto& V : Found)
		{
			const auto& Entry = *V->AsObject();
			auto Row = MakeShared<FJsonObject>();
			for (const TCHAR* K : {TEXT("attribute"),TEXT("op"),TEXT("amount"),TEXT("not_below")}) if (Entry.HasField(K)) Row->SetField(K,Entry.TryGetField(K));
			if (Entry.HasField(TEXT("missing"))) { Row->SetField(TEXT("unknown"),Entry.TryGetField(TEXT("missing"))); Name(Str(Entry,TEXT("missing"))); }
			Shown.Add(MakeShared<FJsonValueObject>(Row));
		}
		if (!Shown.IsEmpty()) Entries.SetArrayField(List,Shown);
	}
	const struct { const TCHAR* Seconds; const TCHAR* Ms; const TCHAR* Shown; } Spans[] = {{TEXT("seconds"),TEXT("duration_ms"),TEXT("duration_ms")}, {TEXT("period"),TEXT("period_ms"),TEXT("period_ms")}};
	for (const auto& Entry : Spans)
	{
		if (!P->HasField(Entry.Seconds) && !P->HasField(Entry.Ms)) continue;
		int64 Length = 0;
		if (E.Span(*P,Entry.Seconds,Entry.Ms,*M,Length)) Out.SetNumberField(Entry.Shown,Length);
		else Name(E.LackOf);
	}
	if (const auto* Needs = Obj(*P,TEXT("needs")); Needs && Needs->HasField(TEXT("chance")))
	{
		double Odds;
		if (E.Number(*Needs,TEXT("chance"),*M,Odds)) Out.SetNumberField(TEXT("chance"),FMath::Clamp(Odds,0.,1.)); else Name(E.LackOf);
	}
	TMap<FString,TSet<FString>> Living;
	TSet<FString> Reads;
	E.Reads(*M,Living,Reads);
	for (const auto& Pair : Living) Reads.Add(Pair.Key);
	auto Names = Reads.Array();
	Names.Sort();
	FList Owners;
	for (const FString& Owner : Names) Owners.Add(MakeShared<FJsonValueString>(Owner));
	Out.SetArrayField(TEXT("reads"),Owners);
	Out.SetArrayField(TEXT("unknown"),Unknown);
}

static int32 CountOf(FESGContext& C, const FString& Owner, const FString& Effect)
{
	FEffects E(C);
	int32 Count = 0;
	for (const FString& Handle : E.Ordered(Owner)) Count += Str(*E.Member(Handle),TEXT("effect")) == Effect;
	return Count;
}
static const FJsonObject* FieldOf(FESGContext& C, const FString& Owner, const FString& Name)
{
	const auto* Row = FEffects(C).Target(Owner);
	const auto* Fields = Row ? Obj(*Row,TEXT("attributes")) : nullptr;
	const auto* D = Fields ? Obj(*Fields,Name) : nullptr;
	return D && Bool(*D,TEXT("available"),true) ? D : nullptr;
}

// A hypothesis owns both the state tree and the event sink. It cannot inherit
// SQL side writes, native authority callbacks, counters or a paid receipt.
static bool Simulate(FESGContext& C, const FJsonObject& A)
{
	const auto* Plan = Obj(A,TEXT("plan"));
	const bool bPreview = C.Operation == TEXT("effect_preview");
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	if (!Plan || !Plan->HasField(TEXT("do")) || !Choice(*Plan,TEXT("do"),TEXT("effect_hit effect_use effect_apply effect_amend effect_remove effect_settle")) ||
		!OptionalIntegers(A,{TEXT("horizon_ms")},0,60000) || !IdList(A,TEXT("attributes")) || Arr(A,TEXT("attributes")).Num() > 64 || Int(A,TEXT("horizon_ms")) > LastMillisecond-C.Now) return C.Fail(TEXT("invalid_simulation"));
	FESGContext Trial;
	Trial.Issuer = C.Issuer;
	Trial.Scope = C.Scope;
	Trial.Request = C.Request;
	Trial.Now = C.Now;
	Trial.Entropy = C.Entropy;
	Trial.Root = ESG::Share(*C.Root);
	// Numbers of a trial come from a stream of their own, so it never foretells the real one.
	Trial.bPreview = true;
	{
		FEffects E(Trial);
		int64 All = MAX_int64;
		E.ConvertPage(All);
		E.Convert();
		if (bPreview) E.Head().SetBoolField(TEXT("previewing"),true); else if (!E.bBegins) E.Head().SetBoolField(TEXT("trial"),true);
	}
	// Each page of the trial is as large as it would be in play.
	auto Before = Trial.Root;
	auto Turn = [&] { Before = Trial.Root; Trial.Root = ESG::Share(*Before); Trial.Found = &*Before; };
	Turn();
	const FString Subject = Str(*Plan,TEXT("owner")), Effect = Str(*Plan,TEXT("effect"));
	const bool bApply = Str(*Plan,TEXT("do")) == TEXT("effect_apply");
	const auto Out = C.Output;
	for (const auto& V : Arr(A,TEXT("attributes")))
		if (const auto* D = FieldOf(Trial,Subject,V->AsString()))
		{
			auto& Row = Ensure(Ensure(*Out,TEXT("limits")),V->AsString());
			Row.SetNumberField(TEXT("before"),Num(*D,TEXT("amount")));
			if (D->HasField(TEXT("maximum")) || D->HasField(TEXT("cap_id"))) Row.SetNumberField(TEXT("limit"),Num(*D,TEXT("limit")));
			if (D->HasField(TEXT("minimum"))) Row.SetNumberField(TEXT("minimum"),Num(*D,TEXT("minimum")));
		}
	const int32 Stacks = bApply ? CountOf(Trial,Subject,Effect) : 0;
	if (bApply && Id(Effect))
	{
		FESGContext Look;
		Look.Issuer = C.Issuer;
		Look.Scope = C.Scope;
		Look.Now = C.Now;
		Look.Root = ESG::Share(*Trial.Root);
		FEffects E(Look);
		E.Head().SetBoolField(TEXT("previewing"),true);
		Describe(E,*Plan,*Out);
	}
	const bool bRan = Trial.Run(TEXT("rule_plan"),*Plan);
	const auto Result = Trial.Output;
	FList Events = Trial.Events;
	bool bWaits = false;
	if (bRan && !bPreview && Int(A,TEXT("horizon_ms")))
	{
		Trial.Now += Int(A,TEXT("horizon_ms"));
		FJsonObject Onward;
		Onward.SetNumberField(TEXT("limit"),32);
		for (int32 Page=0;; ++Page)
		{
			if (Page == 16) { Trial.Fail(TEXT("horizon_limit")); break; }
			Trial.Events.Reset();
			Turn();
			if (!Trial.Run(TEXT("effect_advance"),Onward)) break;
			Events.Append(Trial.Events);
			bWaits = Int(*Trial.Output,TEXT("parked")) > 0;
			if (!Bool(*Trial.Output,TEXT("more"))) break;
		}
	}
	// Without the reply of a host function nobody knows how it goes on.
	const bool bMissing = bWaits || Trial.Error == TEXT("missing_calculation");
	const bool bSuccess = bRan && Trial.Error.IsEmpty() && !bMissing;
	Out->SetBoolField(TEXT("value"),bSuccess);
	Out->SetStringField(TEXT("status"),bSuccess ? FString(TEXT("ready")) : bMissing ? FString(TEXT("unavailable")) : Trial.Error);
	if (Trial.Error == TEXT("effect_dependency_cycle") && Trial.Output->HasField(TEXT("path"))) Out->SetField(TEXT("path"),Trial.Output->TryGetField(TEXT("path")));
	C.Output = Out;
	if (!bRan || !Trial.Error.IsEmpty()) return true;
	Out->SetObjectField(TEXT("result"),Result);
	if (!bPreview) Out->SetArrayField(TEXT("events"),Events);
	if (bApply)
	{
		const int32 After = CountOf(Trial,Subject,Effect);
		const bool bLasts = FEffects(Trial).Member(Str(*Result,TEXT("handle"))) != nullptr;
		Out->SetStringField(TEXT("stack"),Str(*Result,TEXT("status")) == TEXT("cleared") ? TEXT("cleared") : !bLasts ? TEXT("none") :
			After > Stacks ? (After == 1 ? TEXT("first") : TEXT("added")) : Int(*Result,TEXT("revision")) > 1 ? TEXT("refreshed") : TEXT("replaced"));
	}
	// A value that depends on an unknown part is unknown itself.
	TSet<FString> Open;
	if (const auto* Entries = Obj(*Out,TEXT("entries")))
		for (const auto& Pair : Entries->Values)
			for (const auto& V : Pair.Value->AsArray()) if (V->AsObject()->HasField(TEXT("unknown"))) Open.Add(Str(*V->AsObject(),TEXT("attribute")));
	auto& Values = Ensure(*Out,TEXT("values"));
	for (const auto& V : Arr(A,TEXT("attributes")))
		if (const auto* D = FieldOf(Trial,Subject,V->AsString()); D && (!bPreview || !Open.Contains(V->AsString()))) Values.SetNumberField(V->AsString(),Num(*D,TEXT("amount")));
	return true;
}

// The Attributes provider remains the single owner of pool scales, floors and
// overflow checks. Group all lines for a payer into one atomic spend.
static bool PayAction(FESGContext& C, const FJsonObject& A, FJsonObject* Explanation)
{
	const auto Actor = Str(A,TEXT("owner"));
	const auto& Costs = Arr(A,TEXT("costs"));
	if (Costs.IsEmpty() || Costs.Num() > 64) return C.Fail(TEXT("invalid_cost"));
	TMap<FString,FList> Groups;
	TMap<FString,int64> Generations;
	TArray<FString> Order;
	for (const auto& V : Costs)
	{
		if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_cost"));
		const auto& Line = *V->AsObject();
		const FString Payer = Str(Line,TEXT("payer"),Actor);
		if (!Id(Payer) || Line.HasField(TEXT("owner")) || !OptionalIds(Line,{TEXT("payer")}) || (Line.HasField(TEXT("payer")) && !Line.HasField(TEXT("generation")))) return C.Fail(TEXT("invalid_cost"));
		if (Payer != Actor && C.bResolvedIntent) return C.Fail(TEXT("access_denied"));
		const int64 Generation = Int(Line,TEXT("generation"),Int(A,TEXT("generation")));
		if (!OptionalIntegers(Line,{TEXT("generation")},1) || (Payer == Actor && Generation != Int(A,TEXT("generation"))) || (Generations.Contains(Payer) && Generations[Payer] != Generation)) return C.Fail(TEXT("stale_owner"));
		if (!Groups.Contains(Payer)) Order.Add(Payer);
		Generations.Add(Payer,Generation);
		Groups.FindOrAdd(Payer).Add(V);
	}
	for (const FString& Payer : Order)
	{
		FJsonObject Debit;
		Debit.SetStringField(TEXT("owner"),Payer);
		Debit.SetNumberField(TEXT("generation"),Generations[Payer]);
		Debit.SetArrayField(TEXT("costs"),Groups[Payer]);
		if (C.Run(TEXT("attribute_spend"),Debit)) continue;
		// Only explain a provider-confirmed refusal. Preserve unknown for a balance that is no whole number of units.
		if (!Explanation || C.Error != TEXT("too_expensive")) return false;
		const auto* Row = FEffects(C).Target(Payer);
		const auto* Fields = Row ? Obj(*Row,TEXT("attributes")) : nullptr;
		TMap<FString,int64> Totals;
		for (const auto& Price : Groups[Payer])
		{
			int64& Total = Totals.FindOrAdd(Str(*Price->AsObject(),TEXT("attribute")));
			const int64 Amount = Int(*Price->AsObject(),TEXT("amount"));
			if (Amount <= 0 || Amount > LastMillisecond-Total) return false;
			Total += Amount;
		}
		for (const auto& Price : Groups[Payer])
		{
			const auto Pool = Str(*Price->AsObject(),TEXT("attribute"));
			const auto* Field = Fields ? Obj(*Fields,Pool) : nullptr;
			if (!Field) continue;
			const double Scale = Int(*Field,TEXT("scale"),1), Floor = Num(*Field,TEXT("minimum")) * Scale, Units = Field->HasField(TEXT("units")) ? Int(*Field,TEXT("units")) : Num(*Field,TEXT("amount")) * Scale;
			if (!(FMath::Abs(Floor) <= LastMillisecond) || !(FMath::Abs(Units) <= LastMillisecond) || Units != FMath::RoundToDouble(Units)) continue;
			// What is reserved for something else cannot be spent.
			const int64 Missing = Totals[Pool] - int64(Units) + FMath::RoundToInt64(Floor) + Int(*Field,TEXT("held"));
			if (Missing <= 0 || Missing > LastMillisecond) continue;
			Explanation->SetStringField(TEXT("payer"),Payer);
			Explanation->SetStringField(TEXT("attribute"),Pool);
			Explanation->SetNumberField(TEXT("shortfall"),Missing);
			break;
		}
		return false;
	}
	return true;
}

/** End of the rest that an action with a price shares, or 0. */
static int64 RestUntil(const FEffects& E, const FString& Owner, const FString& Label)
{
	const auto* Row = E.Find(TEXT("cooldowns"),Owner);
	const auto* Rests = Row && Int(*Row,TEXT("generation")) == E.GenerationOf(Owner) ? Obj(*Row,TEXT("rests")) : nullptr;
	return Rests ? Int(*Rests,Label) : 0;
}

bool TryUse(FESGContext& C, const FJsonObject& Input, FJsonObject* Explanation)
{
	FEffects E(C);
	if (!E.Convert()) return E.Wait();
	const auto Owner = Str(Input,TEXT("owner")), Name = Str(Input,TEXT("use"));
	const auto* Stored = E.Find(TEXT("actions"),Name);
	if (C.bResolvedIntent && (!Stored || C.Issuer != Owner || !Input.HasField(TEXT("generation")))) return C.Fail(TEXT("access_denied"));
	if (Input.HasField(TEXT("version")) && (!Stored || Int(Input,TEXT("version")) != Int(*Stored,TEXT("version")))) return C.Fail(TEXT("stale_action"));
	// A player agrees to the price of the version that was shown. The host means the present one.
	if (Stored && !Input.HasField(TEXT("version")) && C.bResolvedIntent) return C.Fail(TEXT("stale_action"));
	auto Work = Stored ? Clone(*Stored) : Clone(Input);
	if (Stored)
	{
		for (const TCHAR* K : {TEXT("costs"),TEXT("effects"),TEXT("cooldown_ms"),TEXT("inputs"),TEXT("block_label"),TEXT("must_be_given"),TEXT("rest_label"),TEXT("rest_effect"),TEXT("cancellable"),TEXT("only_when"),TEXT("asks"),TEXT("occurrence"),TEXT("tags")})
			if (Input.HasField(K)) return C.Fail(TEXT("invalid_action"));
		for (const TCHAR* K : {TEXT("owner"),TEXT("generation"),TEXT("owner_revision"),TEXT("seed")}) if (Input.HasField(K)) Work->SetField(K,Input.TryGetField(K));
	}
	const auto& A = *Work;
	if (!E.Barrier(&Input,&A)) return false;
	if (E.IsOut(Owner)) return C.Fail(TEXT("owner_away"));
	if (!Id(Name) || !Id(Owner) || !OptionalIntegers(A,{TEXT("cooldown_ms")},0,MAX_int32) || !OptionalFields(A,EJson::Array,{TEXT("effects")}) || !OptionalFields(A,EJson::Boolean,{TEXT("must_be_given")}) || !IdList(A,TEXT("tags")) ||
		!OptionalIds(A,{TEXT("block_label"),TEXT("rest_label"),TEXT("rest_effect")})) return C.Fail(TEXT("invalid_action"));
	if (!Stored && !CheckActivity(C,A)) return false;
	const auto RestEffect = Str(A,TEXT("rest_effect")), RestLabel = Str(A,TEXT("rest_label"));
	const FList Tags = Arr(A,TEXT("tags"));
	int64 Hold = 0;
	bool bGiven = E.Labelled(Owner,Name);
	if (E.Labelled(Owner,Str(A,TEXT("block_label"),Name+TEXT("_blocked")))) return C.Fail(TEXT("blocked"));
	for (const FString& Handle : E.Ordered(Owner))
	{
		const auto& M = *E.Member(Handle);
		const auto& D = E.ProgramOf(M);
		if ((!RestEffect.IsEmpty() && Str(M,TEXT("effect")) == RestEffect) ||
			(!RestLabel.IsEmpty() && E.Works(M,TEXT("labels")) && (Has(Arr(D,TEXT("labels")),RestLabel) || Has(Arr(M,TEXT("labels")),RestLabel))))
		{
			// A paused or indefinite source has no predictable wake-up.
			if (M.HasField(TEXT("paused_at")) || !M.HasField(TEXT("end")) || M.HasField(TEXT("clock"))) Hold = -1;
			else if (Hold >= 0) Hold = FMath::Max(Hold,Int(M,TEXT("end"))-C.Now);
		}
		if (!E.Works(M,TEXT("guards"))) continue;
		const auto* R = Obj(D,TEXT("reacts"));
		if (!R) continue;
		if (NamesAction(Arr(*R,TEXT("blocks")),Name,Tags)) return C.Fail(TEXT("blocked"));
		bGiven |= NamesAction(Arr(*R,TEXT("allows")),Name,Tags);
	}
	if (Bool(A,TEXT("must_be_given")) && !bGiven) return C.Fail(TEXT("not_given"));
	const auto* Current = E.Target(Owner);
	const int64 Generation = E.GenerationOf(Owner);
	if (Stored && (!Current || Current->HasField(TEXT("quarantine")))) return C.Fail(TEXT("owner_missing"));
	if (A.HasField(TEXT("generation")) && Int(A,TEXT("generation"),-1) != Generation) return C.Fail(TEXT("stale_owner"));
	if (Input.HasField(TEXT("owner_revision")) && (!Current || Int(Input,TEXT("owner_revision"),-1) != Int(*Current,TEXT("changes")))) return C.Fail(TEXT("stale_attribute"));
	const FString Rest = Str(A,TEXT("rest_label"),Name);
	if (Hold >= 0) Hold = FMath::Max(Hold,RestUntil(E,Owner,Rest)-C.Now);
	if (Hold)
	{
		if (Explanation) Explanation->SetNumberField(TEXT("remaining"),Hold);
		return C.Fail(TEXT("resting"));
	}
	Work->SetNumberField(TEXT("generation"),Generation);
	if (const auto* When = Obj(A,TEXT("only_when")))
	{
		const int32 Test = E.Match(*When,A);
		if (Test != 1) return C.Fail(Test < 0 ? TEXT("unknown") : TEXT("not_now"));
	}
	const FString Aim = Str(Input,TEXT("target"));
	if (Input.HasField(TEXT("target")) && !Id(Aim)) return C.Fail(TEXT("invalid_action"));
	if (auto Asks = A.TryGetField(TEXT("asks")))
	{
		// Whatever the other features know. The author asks here and not the player.
		if (!ESG::FillNames(C,Asks,[&](const FString& Called, TSharedPtr<FJsonValue>& Out)
		{
			if (Called == TEXT("use.owner")) Out = MakeShared<FJsonValueString>(Owner);
			else if (Called == TEXT("use.target") && !Aim.IsEmpty()) Out = MakeShared<FJsonValueString>(Aim);
			else if (Called == TEXT("use.target")) return C.Fail(TEXT("missing_target"));
			return true;
		})) return false;
		FJsonObject Question;
		Question.SetField(TEXT("when"),Asks);
		TGuardValue<bool> Author(C.bResolvedIntent,false);
		if (!C.Run(TEXT("rule_evaluate"),Question)) return false;
		const FString Holds = Str(*C.Output,TEXT("answer"));
		C.Output = MakeShared<FJsonObject>();
		if (Holds != TEXT("true")) return C.Fail(Holds == TEXT("unknown") ? TEXT("unknown") : TEXT("not_now"));
	}
	if (A.HasField(TEXT("costs")) && !PayAction(C,A,Explanation)) return false;
	const int64 Delay = Int(A,TEXT("cooldown_ms"));
	if (Delay > LastMillisecond-C.Now) return C.Fail(TEXT("clock_overflow"));
	if (Delay)
	{
		// One row for each owner. Rests that are over leave with the next one.
		const auto* Known = E.Find(TEXT("cooldowns"),Owner);
		if (Known && Int(*Known,TEXT("generation")) != Generation) E.Erase(TEXT("cooldowns"),Owner);
		auto& Row = Ensure(E.Table(TEXT("cooldowns")),Owner);
		Row.SetNumberField(TEXT("generation"),Generation);
		auto& Rests = Ensure(Row,TEXT("rests"));
		for (auto It = Rests.Values.CreateIterator(); It; ++It) if (It.Value()->AsNumber() <= C.Now) It.RemoveCurrent();
		Rests.SetNumberField(Rest,C.Now + Delay);
	}
	const int64 Occurrence = Int(E.Rows(),TEXT("use_sequence"))+1;
	if (Occurrence > LastMillisecond) return C.Fail(TEXT("action_limit"));
	E.Head().SetNumberField(TEXT("use_sequence"),Occurrence);
	Work->SetNumberField(TEXT("occurrence"),Occurrence);
	FAdmission How;
	How.Activation = &A;
	auto Refused = MakeShared<FJsonObject>();
	TSharedPtr<FJsonObject> Last;
	int32 Entry = 0;
	for (const auto& V : Arr(A,TEXT("effects")))
	{
		if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_effect"));
		auto Step = Clone(*V->AsObject());
		const bool bChosen = Step->HasField(TEXT("required")), bRequired = Bool(*Step,TEXT("required"));
		Step->RemoveField(TEXT("required"));
		if (Step->HasField(TEXT("of")))
		{
			if (Aim.IsEmpty()) return C.Fail(TEXT("missing_target"));
			Step->RemoveField(TEXT("of"));
			Step->SetStringField(TEXT("owner"),Aim);
		}
		if (!Step->HasField(TEXT("owner"))) Step->SetStringField(TEXT("owner"),Owner);
		if (!Step->HasField(TEXT("origin"))) Step->SetStringField(TEXT("origin"),Owner);
		Step->SetStringField(TEXT("use"),Name);
		// One decision of the host for the action, and other luck for each of its effects.
		if (A.HasField(TEXT("seed"))) Step->SetNumberField(TEXT("seed"),Entry ? NextSeed(Int(A,TEXT("seed")),LexToString(Entry)) : Int(A,TEXT("seed")));
		++Entry;
		const FString Effect = Str(*Step,TEXT("effect"));
		const auto* D = E.Definition(Effect);
		const FString Target = Str(*Step,TEXT("owner")), SeenBy = Str(D ? *D : *Step,TEXT("seen_by"),TEXT("everyone"));
		// The answer tells how the last effect began, to a player only what the player may see.
		const bool bTold = !IsRestricted(C) || (Target == C.Issuer && SeenBy != TEXT("server"));
		if (bRequired || (!bChosen && !Rolls(E,D ? *D : *Step)))
		{
			if (!E.Apply(*Step,How)) return false;
			if (bTold) Last = C.Output;
			continue;
		}
		FString Refusal;
		if (E.Try([&] { return E.Apply(*Step,How); },Refusal)) { if (bTold) Last = C.Output; continue; }
		// Luck decides about the effect and not about the action. If a miss cost nothing, everybody would try until it hits.
		if (IsCapacity(Refusal) || (!bChosen && Refusal != TEXT("chance"))) return C.Fail(Refusal);
		if (!IsRestricted(C) || SeenBy == TEXT("everyone") || (SeenBy == TEXT("owner") && Target == C.Issuer)) Refused->SetStringField(Target + TEXT("/") + Effect,Refusal);
		// Its number is used up. Another effect of this action would draw the same luck with it.
		const int64 Number = E.Following(TEXT("sequence"));
		E.Head().SetNumberField(TEXT("sequence"),Number);
		auto Notice = MakeShared<FJsonObject>();
		for (const TCHAR* K : {TEXT("effect"),TEXT("owner"),TEXT("origin"),TEXT("use")}) Notice->SetField(K,Step->TryGetField(K));
		Notice->SetStringField(TEXT("reason"),Refusal);
		C.EmitOwned(TEXT("effect_refused"),Notice);
	}
	if (!RestEffect.IsEmpty())
	{
		FJsonObject Step;
		Step.SetStringField(TEXT("effect"),RestEffect);
		Step.SetStringField(TEXT("owner"),Owner);
		if (!E.Apply(Step,FAdmission())) return false;
	}
	if (!E.Reconcile()) return false;
	E.Index();
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetStringField(TEXT("use"),Name);
	C.Output->SetNumberField(TEXT("use_generation"),Generation);
	C.Output->SetNumberField(TEXT("occurrence"),Occurrence);
	C.Output->SetNumberField(TEXT("use_version"),Int(A,TEXT("version")));
	if (Last) for (const auto& Pair : Last->Values) if (!C.Output->HasField(Pair.Key)) C.Output->SetField(Pair.Key,Pair.Value);
	if (!Refused->Values.IsEmpty()) C.Output->SetObjectField(TEXT("refused"),Refused);
	auto Notice = MakeShared<FJsonObject>();
	Notice->SetStringField(TEXT("owner"),Owner);
	Notice->SetStringField(TEXT("use"),Name);
	Notice->SetNumberField(TEXT("generation"),Generation);
	Notice->SetNumberField(TEXT("version"),Int(A,TEXT("version")));
	Notice->SetNumberField(TEXT("occurrence"),Occurrence);
	if (!Tags.IsEmpty()) Notice->SetArrayField(TEXT("tags"),Tags);
	C.EmitOwned(TEXT("effect_used"),Notice);
	return true;
}
static bool Use(FESGContext& C, const FJsonObject& A)
{
	if (C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	return TryUse(C,A,nullptr);
}

static bool CancelUse(FESGContext& C, const FJsonObject& A)
{
	const FString Actor = Str(A,TEXT("owner")), Action = Str(A,TEXT("use"));
	const int64 Generation = Int(A,TEXT("generation")), Version = Int(A,TEXT("version")), Occurrence = Int(A,TEXT("occurrence"));
	if (C.VisibleQuestions || (C.bResolvedIntent && Actor != C.Issuer)) return C.Fail(TEXT("access_denied"));
	if (!Id(Actor) || !Id(Action) || Generation < 1 || Version < 1 || Occurrence < 1) return C.Fail(TEXT("invalid_action"));
	FEffects E(C);
	if (!E.Barrier(&A)) return false;
	const auto* Owner = E.Target(Actor);
	if (!Owner || Owner->HasField(TEXT("quarantine")) || Int(*Owner,TEXT("generation")) != Generation) return C.Fail(TEXT("stale_owner"));
	// Act on the originally admitted occurrence. Republishing an action must
	// neither revoke a cancellable permission nor grant it retroactively.
	auto Handles = E.Ordered(Actor);
	for (const FString& Handle : E.Sent(Actor)) Handles.AddUnique(Handle);
	TArray<FString> Members;
	for (const FString& Handle : Handles)
	{
		const auto& M = *E.Member(Handle);
		if (Int(M,TEXT("use_occurrence")) != Occurrence || Int(M,TEXT("use_generation")) != Generation || Str(M,TEXT("use_owner")) != Actor || Str(M,TEXT("use")) != Action || Int(M,TEXT("use_version")) != Version) continue;
		if (!Bool(M,TEXT("use_cancellable"))) return C.Fail(TEXT("cancel_denied"));
		if (Removable(E,M)) Members.Add(Handle);
	}
	if (Members.IsEmpty()) return C.Fail(TEXT("inactive_action"));
	for (const FString& Handle : Members) if (!E.End(Handle,C.Now,EEnd::Removed,TEXT("cancelled"))) return false;
	if (!E.Reconcile()) return false;
	E.Index();
	C.Output = MakeShared<FJsonObject>();
	for (const TCHAR* K : {TEXT("owner"),TEXT("use"),TEXT("generation"),TEXT("version"),TEXT("occurrence")}) C.Output->SetField(K,A.TryGetField(K));
	C.Output->SetNumberField(TEXT("count"),Members.Num());
	C.Emit(TEXT("effect_use_cancelled"),*C.Output);
	return true;
}

/** The same checks as the use itself, on a view that is thrown away. */
FString AskUse(FESGContext& C, const FJsonObject& A, FJsonObject* Explanation)
{
	FESGContext Trial;
	Trial.Root = ESG::Share(*C.Root);
	Trial.Now = C.Now;
	Trial.Issuer = C.Issuer;
	Trial.Module = TEXT("effects");
	Trial.bResolvedIntent = IsRestricted(C);
	Trial.Scope = C.Scope;
	Trial.Request = C.Request;
	Trial.Entropy = C.Entropy;
	Trial.bPreview = true;
	Trial.Found = &*C.Root;
	int64 All = MAX_int64;
	FEffects(Trial).ConvertPage(All);
	return TryUse(Trial,A,Explanation) ? FString(TEXT("ready")) : Trial.Error;
}
static bool Ready(FESGContext& C, const FJsonObject& A)
{
	const bool bRestricted = IsRestricted(C);
	if (bRestricted && C.Issuer != Str(A,TEXT("owner"))) return C.Fail(TEXT("access_denied"));
	const FString Status = AskUse(C,A,bRestricted ? nullptr : &C.Output.Get());
	const bool bReady = Status == TEXT("ready");
	C.Output->SetStringField(TEXT("status"),bReady || !bRestricted ? Status : FString(TEXT("refused")));
	C.Output->SetBoolField(TEXT("value"),C.Operation == TEXT("effect_hinders") ? !bReady : bReady);
	return true;
}

// Death is a selective member transition. Permanent retirement is handled
// separately and can remove the owning Attributes generation in the same plan.
static bool Death(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	if (!E.Barrier()) return false;
	const auto Owner = Str(A,TEXT("owner"));
	const auto* Target = E.Target(Owner);
	if (!Target || Int(*Target,TEXT("generation")) != Int(A,TEXT("generation"),-1)) return C.Fail(TEXT("stale_owner"));
	if (A.HasField(TEXT("owner_revision")) && Int(A,TEXT("owner_revision"),-1) != Int(*Target,TEXT("changes"))) return C.Fail(TEXT("stale_owner"));
	const int64 Generation = Int(*Target,TEXT("generation"));
	int32 Kept = 0;
	TArray<FString> Dying;
	for (const FString& Handle : E.Ordered(Owner))
	{
		const auto* M = E.Member(Handle);
		if (!M || Int(*M,TEXT("generation")) != Generation || !Bool(E.ProgramOf(*M),TEXT("ends_on_death"))) continue;
		// What is worn belongs to its item. The inventory takes it back when the item leaves.
		if (Bool(*M,TEXT("equipment_grant"))) ++Kept; else Dying.Add(Handle);
	}
	const auto Work = E.Chore(TEXT("death"),Owner,Dying);
	if (Kept) Work->SetNumberField(TEXT("kept"),Kept);
	if (!E.Do(Work) || !E.Reconcile()) return false;
	E.Index();
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetStringField(TEXT("owner"),Owner);
	C.Output->SetNumberField(TEXT("generation"),Generation);
	C.Output->SetNumberField(TEXT("count"),Int(*Work,TEXT("count")));
	if (Kept) C.Output->SetNumberField(TEXT("kept"),Kept);
	if (Work->HasField(TEXT("handles"))) C.Output->SetBoolField(TEXT("more"),true);
	return true;
}

static bool Retire(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	// What was due before the end still counts, for example a bounty.
	if (!E.Barrier()) return false;
	const auto Owner = Str(A,TEXT("owner"));
	if (!E.Target(Owner) || E.GenerationOf(Owner) != Int(A,TEXT("generation"))) return C.Fail(TEXT("stale_owner"));
	// Only the inventory owner can withdraw equipment grants. A failed retirement leaves them intact.
	if (const auto* Items = Obj(*C.Root,TEXT("items")))
		if (const auto* Grants = Obj(*Items,TEXT("grants")))
			for (const auto& Pair : Grants->Values)
				if (Str(*Pair.Value->AsObject(),TEXT("owner")) == Owner) return C.Fail(TEXT("active_item_grants"));
	const auto Work = E.Chore(TEXT("retire"),Owner,E.Ordered(Owner));
	FString Refusal;
	if (Arr(*Work,TEXT("handles")).Num() > 16)
	{
		// The owner may only leave with a later plan. Whatever speaks against it has to be known now, apart from the effects.
		FJsonObject Gone;
		for (const TCHAR* K : {TEXT("owner"),TEXT("generation")}) Gone.SetField(K,A.TryGetField(K));
		C.Attempt([&] { C.Root->RemoveField(TEXT("effects")); return C.Run(TEXT("attribute_remove"),Gone) && C.Fail(TEXT("ready")); },Refusal);
		if (Refusal != TEXT("ready")) return C.Fail(Refusal);
	}
	if (!E.Do(Work)) return false;
	const auto Answer = C.Output;
	if (!E.Reconcile()) return false;
	E.Index();
	C.Output = Answer;
	if (!Work->HasField(TEXT("handles"))) return true;
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetStringField(TEXT("owner"),Owner);
	C.Output->SetNumberField(TEXT("count"),Int(*Work,TEXT("count")));
	C.Output->SetBoolField(TEXT("more"),true);
	return true;
}

/** Owner absence freezes by default. A member that is held for it already stays as it is. The mark counts at once, also
 * when there are more members than one plan can hold. */
bool MarkAway(FEffects& E, const FString& Owner, bool bAway)
{
	if (bAway) E.Table(TEXT("away")).SetNumberField(Owner,E.GenerationOf(Owner)); else E.Erase(TEXT("away"),Owner);
	auto Handles = E.Ordered(Owner);
	Handles.StableSort([&](const FString& L, const FString& R) { return Str(*E.Member(L),TEXT("group")).Compare(Str(*E.Member(R),TEXT("group")),ESearchCase::CaseSensitive) < 0; });
	const auto Work = E.Chore(bAway ? TEXT("stop") : TEXT("keep"),Owner,Handles);
	Work->SetStringField(TEXT("reason"),TEXT("@owner"));
	E.Dirty.Add(Owner);
	return E.Do(Work);
}

static bool Presence(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	if (!E.Convert()) return E.Wait();
	const FString Owner = Str(A,TEXT("owner"));
	if (IsRestricted(C) || !E.Target(Owner) || E.GenerationOf(Owner) != Int(A,TEXT("generation"))) return C.Fail(TEXT("stale_owner"));
	if (!A.HasTypedField<EJson::Boolean>(TEXT("present")) || !OptionalFields(A,EJson::Boolean,{TEXT("session")})) return C.Fail(TEXT("invalid_presence"));
	const bool bPresent = Bool(A,TEXT("present"));
	FJsonObject Nothing;
	if (C.Caller == TEXT("attributes"))
	{
		// The numbers of this owner cannot be read, or can be read again. That says nothing about where the player is, so it is
		// a hold of its own. It ends by itself when the numbers are back.
		if (!E.Barrier()) return false;
		const auto Handles = E.Ordered(Owner);
		bool bShelved = Handles.IsEmpty();
		for (const FString& Handle : Handles) { const auto* Holds = Obj(*E.Member(Handle),TEXT("freezes")); bShelved |= Holds && Holds->HasField(TEXT("@set")); }
		if (!bPresent)
		{
			// The numbers are still there, so every value can be taken back. They go with the next step of Attributes, and
			// whoever reads them is asked at the end of the plan.
			const auto Work = E.Chore(TEXT("stop"),Owner,Handles);
			Work->SetStringField(TEXT("reason"),TEXT("@set"));
			if (!E.Do(Work)) return false;
			E.Dirty.Reset();
		}
		else
		{
			// A former release used the mark of absence for both.
			if (!bShelved && E.Away(Owner) && !MarkAway(E,Owner,false)) return false;
			E.Dirty.Add(Owner);
			if (!E.Reconcile()) return false;
		}
		E.Index();
		return C.Run(TEXT("effect_alarm"),Nothing);
	}
	if (bPresent != E.Away(Owner) && !(bPresent && A.HasField(TEXT("session")))) return C.Fail(TEXT("unchanged_presence"));
	if (!E.Barrier()) return false;
	if (!MarkAway(E,Owner,!bPresent)) return false;
	// Somebody who only visits is away again when the world opens the next time.
	if (bPresent && Bool(A,TEXT("session")))
	{
		auto& Row = Ensure(E.Table(TEXT("sessions")),Owner);
		Row.SetNumberField(TEXT("generation"),E.GenerationOf(Owner));
		Row.SetStringField(TEXT("host"),ESG::Opening::Host(C));
	}
	else E.Erase(TEXT("sessions"),Owner);
	if (bPresent) ServeAgain(E,Owner);
	if (!E.Reconcile()) return false;
	E.Index();
	auto Notice = MakeShared<FJsonObject>();
	for (const TCHAR* K : {TEXT("owner"),TEXT("generation"),TEXT("present")}) Notice->SetField(K,A.TryGetField(K));
	C.EmitOwned(TEXT("effect_presence_changed"),Notice);
	return C.Run(TEXT("effect_alarm"),Nothing);
}

/** What a world needs after it was opened and before anyone plays. Every piece finds its place in the rows, so an
 * interrupted opening simply starts again. */
static void Open(FESGContext& C, int64& Budget, bool& bMore)
{
	// A world without effects has nothing to repair, and gets no rows of this module.
	if (FEffects(C).Rows().Values.IsEmpty()) return;
	// Name what had to be written again. A long list is told by its family.
	auto Tell = [&C](const TArray<FString>& Places)
	{
		TMap<FString,int32> Counts;
		auto FamilyOf = [](const FString& Place) { FString Name; return Place.Split(TEXT("/"),&Name,nullptr) ? Name : Place; };
		for (const FString& Place : Places) ++Counts.FindOrAdd(FamilyOf(Place));
		for (const FString& Place : Places)
		{
			const FString Name = FamilyOf(Place), Reason = Name == TEXT("live") ? TEXT("effect_lost") : TEXT("index_repaired");
			int32& Count = Counts[Name];
			if (Count > 8) { ESG::Opening::Report(C,Name,Reason); Count = 0; }
			else if (Count > 0) ESG::Opening::Report(C,Place,Reason);
		}
	};
	{
		FEffects E(C);
		if (!E.ConvertPage(Budget)) { bMore = true; return; }
		E.Convert();
		Tell(E.Mended);
	}
	bool bAlone = C.IsFresh();
	auto Piece = [&](const FString& Record, TFunctionRef<bool(FEffects&)> Body)
	{
		if (Budget <= 0) { bMore = true; return false; }
		--Budget;
		FString Refusal;
		if (C.Attempt([&] { FEffects E(C); return Body(E) && E.Reconcile() && (E.Index(), C.Error.IsEmpty()); },Refusal)) { bAlone = false; return true; }
		// The plan is full. A piece that had it for itself can never fit, and the world opens without it.
		if (IsCapacity(Refusal) && !bAlone) { Budget = 0; bMore = true; return false; }
		ESG::Opening::Report(C,Record,IsCapacity(Refusal) ? FString(TEXT("too_large")) : Refusal);
		return true;
	};
	/** Finish what a plan has left over, page by page. */
	auto Finish = [&]
	{
		for (;;)
		{
			FEffects E(C);
			if (!E.HasRows(TEXT("chores")) && !E.HasRows(TEXT("dirty"))) return true;
			if (Budget <= 0) { bMore = true; return false; }
			--Budget;
			FString Refusal;
			if (!C.Attempt([&] { return E.Resume(bAlone) && (E.Index(), C.Error.IsEmpty()); },Refusal))
			{
				if (IsCapacity(Refusal) && !bAlone) { Budget = 0; bMore = true; return false; }
				ESG::Opening::Report(C,TEXT("chores"),Refusal);
				return true;
			}
			bAlone = false;
			if (E.bMore) { Budget = 0; bMore = true; return false; }
		}
	};
	if (!Finish()) return;
	auto Keys = [&](const TCHAR* Name) { const auto* Rows = FEffects(C).Family(Name); return Rows ? World::SortedKeys(*Rows) : TArray<FString>(); };
	// The host can bring back what these hold. A row that is none only stands in the way.
	for (const TCHAR* Name : {TEXT("catalog"),TEXT("programs"),TEXT("actions"),TEXT("controls"),TEXT("descendants"),TEXT("prepared"),TEXT("unresolved"),TEXT("cooldowns"),TEXT("labels"),TEXT("sets"),TEXT("sessions"),TEXT("chores"),TEXT("arrivals")})
		for (const FString& Key : Keys(Name))
			if (const FString Place = FString(Name) + TEXT("/") + Key; !FEffects(C).Find(Name,Key) &&
				!Piece(Place,[&](FEffects& E) { E.Erase(Name,Key); ESG::Opening::Report(C,Place,TEXT("invalid_row")); return true; })) return;
	// A counter that was lost would give the name of a running effect again.
	for (const TCHAR* Counter : {TEXT("sequence"),TEXT("queue_sequence"),TEXT("control_sequence")})
	{
		const bool bMember = !FCString::Strcmp(Counter,TEXT("sequence"));
		int64 Most = 0;
		for (const FString& Key : Keys(bMember ? TEXT("live") : !FCString::Strcmp(Counter,TEXT("queue_sequence")) ? TEXT("queue") : TEXT("controls")))
			if (const FString Number = Key.Mid(Key.Find(TEXT("_"))+1); Number.IsNumeric()) Most = FMath::Max(Most,FCString::Atoi64(*Number));
		if (Most <= Int(FEffects(C).Rows(),Counter)) continue;
		FEffects(C).Head().SetNumberField(Counter,Most);
		ESG::Opening::Report(C,Counter,TEXT("index_repaired"));
	}
	// Somebody can have effects before attributes. They belong to the life that has begun since.
	TSet<FString> Early;
	for (const FString& Handle : Keys(TEXT("live")))
		if (const auto* M = FEffects(C).Member(Handle); M && !Int(*M,TEXT("generation")) && FEffects(C).GenerationOf(Str(*M,TEXT("owner")))) Early.Add(Str(*M,TEXT("owner")));
	for (const FString& Owner : Early) if (!Piece(TEXT("owners/") + Owner,[&](FEffects& E) { return E.Adopt(Owner); })) return;
	for (const FString& Owner : Keys(TEXT("arrivals")))
		if (FEffects(C).CanUnload(Owner) && !Piece(TEXT("arrivals/") + Owner,[&](FEffects& E) { return E.Unload(Owner); })) return;
	// A row that nobody can read any more keeps its bytes for the host, and the world opens without it.
	for (const TCHAR* Name : {TEXT("live"),TEXT("queue")})
		for (const FString& Key : Keys(Name))
		{
			const FString Place = FString(Name) + TEXT("/") + Key;
			if (!FEffects(C).IsSound(Name,Key) && !Piece(Place,[&](FEffects& E)
			{
				const auto* Row = E.Find(Name,Key);
				const auto* Step = Row ? Obj(*Row,TEXT("step")) : nullptr;
				const FString Owner = Row ? Str(Step ? *Step : *Row,TEXT("owner")) : FString();
				auto Record = MakeShared<FJsonObject>();
				Record->SetStringField(TEXT("recovery"),TEXT("damaged_") + Key);
				Record->SetStringField(TEXT("owner"),Id(Owner) ? Owner : FString(TEXT("unknown")));
				Record->SetStringField(TEXT("issuer"),C.Issuer);
				Record->SetStringField(TEXT("status"),TEXT("suspended"));
				Record->SetNumberField(TEXT("revision"),1);
				Record->SetNumberField(TEXT("version"),1);
				Record->SetNumberField(TEXT("generation"),Row ? FMath::Max<int64>(0,Int(*Row,TEXT("generation"))) : 0);
				Record->SetNumberField(TEXT("frozen"),C.Now);
				Record->SetStringField(TEXT("payload"),Row ? Json(*Row) : FString(TEXT("{}")));
				E.Table(TEXT("unresolved")).SetObjectField(TEXT("damaged_") + Key,Record);
				E.Erase(Name,Key);
				E.bTorn = E.bQueueMoved = true;
				ESG::Opening::Report(C,Place,FString(Name) == TEXT("live") ? TEXT("invalid_member") : TEXT("invalid_child"));
				return true;
			})) return;
		}
	for (const auto& Orphan : Orphans(FEffects(C)))
		if (!Piece(TEXT("live/") + Orphan.Value,[&](FEffects& E)
		{
			// The report has named an effect that was put aside.
			if (!E.Find(TEXT("unresolved"),TEXT("damaged_") + Orphan.Value)) Tell({TEXT("live/") + Orphan.Value});
			E.Dirty.Add(Orphan.Key);
			return Retract(E,Orphan);
		})) return;
	for (const FString& Handle : Keys(TEXT("live")))
	{
		const auto* M = FEffects(C).Member(Handle);
		const int32 Age = M ? ComponentAge(*M) : 0;
		if (Age < 0) ESG::Opening::Report(C,TEXT("live/") + Handle,TEXT("component_version"));
		if (Age > 0 && !Piece(TEXT("live/") + Handle,[&](FEffects& E) { E.Components(FString(),Handle); return true; })) return;
	}
	{
		bool bChanged = false;
		TArray<FString> Wrong;
		FEffects(C).Verify(false,bChanged,&Wrong);
		if (bChanged && !Piece(TEXT("owners"),[&](FEffects& E)
		{
			TArray<FString> Again;
			for (const FString& Place : Wrong) if (FString Owner = Place; Owner.RemoveFromStart(TEXT("owners/"),ESearchCase::CaseSensitive)) E.Dirty.Add(Owner);
			Tell(Wrong);
			return E.Verify(true,bChanged,&Again);
		})) return;
	}
	// Labels end with the session of the players, unless their supplier asked to keep them. New definitions during play
	// open the world again, but everybody is still there.
	const bool bNewHost = ESG::Opening::IsNewHost(C);
	for (const FString& Owner : bNewHost ? Keys(TEXT("labels")) : TArray<FString>())
	{
		const auto* Given = Obj(*FEffects(C).Find(TEXT("labels"),Owner),TEXT("given"));
		bool bLoose = false;
		if (Given) for (const auto& Label : Given->Values) if (const auto* Suppliers = Obj(*Given,FString(*Label.Key))) for (const auto& Supplier : Suppliers->Values) bLoose |= !Bool(*Suppliers,FString(*Supplier.Key));
		if (bLoose && !Piece(TEXT("labels/") + Owner,[&](FEffects& E)
		{
			auto& Names = Ensure(Ensure(E.Table(TEXT("labels")),Owner),TEXT("given"));
			for (const FString& Label : World::SortedKeys(Names))
			{
				auto& Suppliers = Ensure(Names,Label);
				for (const FString& Supplier : World::SortedKeys(Suppliers)) if (!Bool(Suppliers,Supplier)) Suppliers.RemoveField(Supplier);
				if (Suppliers.Values.IsEmpty()) Names.RemoveField(Label);
			}
			if (Names.Values.IsEmpty()) E.Erase(TEXT("labels"),Owner);
			E.Dirty.Add(Owner);
			return true;
		})) return;
	}
	// Whoever only visited is away until the player joins again.
	const FString Host = ESG::Opening::Host(C);
	for (const FString& Owner : bNewHost ? Keys(TEXT("sessions")) : TArray<FString>())
		if (const auto* Row = FEffects(C).Find(TEXT("sessions"),Owner); Str(*Row,TEXT("host")) != Host &&
			!Piece(TEXT("sessions/") + Owner,[&](FEffects& E)
			{
				const bool bSame = E.Target(Owner) && E.GenerationOf(Owner) == Int(*E.Find(TEXT("sessions"),Owner),TEXT("generation"));
				E.Erase(TEXT("sessions"),Owner);
				return !bSame || E.Away(Owner) || MarkAway(E,Owner,true);
			})) return;
	// Effects rest while the attributes of their owner cannot be read.
	for (const FString& Owner : Keys(TEXT("owners")))
	{
		const auto* Life = FEffects(C).Target(Owner);
		if (!Life || !Life->HasField(TEXT("quarantine"))) continue;
		bool bRuns = false;
		for (const FString& Handle : FEffects(C).Ordered(Owner)) { const auto* Holds = Obj(*FEffects(C).Member(Handle),TEXT("freezes")); bRuns |= !Holds || !Holds->HasField(TEXT("@set")); }
		if (bRuns && !Piece(TEXT("owners/") + Owner,[&](FEffects& E)
		{
			const auto Work = E.Chore(TEXT("stop"),Owner,E.Ordered(Owner));
			Work->SetStringField(TEXT("reason"),TEXT("@set"));
			return E.Do(Work);
		})) return;
	}
	if (!Finish()) return;
	// The host sees what still waits for its decision.
	for (const FString& Name : Keys(TEXT("unresolved")))
		if (const auto* Row = FEffects(C).Find(TEXT("unresolved"),Name); !Row->HasField(TEXT("closed_at"))) ESG::Opening::Report(C,TEXT("unresolved/") + Name,Str(*Row,TEXT("status")));
}

/** Drop finished records that are older than the host wants to keep. */
static void Prune(FESGContext& C, int64 Before, ESG::Retention::FBudget& Budget)
{
	// A large world of a former release is converted first, by its opening or by the alarm.
	if (FEffects Old(C); Old.IsFormer() && !Old.IsSmall()) return;
	FEffects(C).Convert();
	static const FString Module(TEXT("effects"));
	for (const TCHAR* Name : {TEXT("unresolved"),TEXT("queue"),TEXT("sets")})
		ESG::Retention::Drop(C,Module,Name,Budget,[&](const FString&, const FJsonObject& Row) { return ESG::Retention::Ended(Row,Before) && !Row.HasField(TEXT("pending")); });
	ESG::Retention::Drop(C,Module,TEXT("prepared"),Budget,[&](const FString&, const FJsonObject& Row) { return ESG::Retention::Ended(Row,Before,TEXT("until")); });
	FEffects E(C);
	ESG::Retention::Drop(C,Module,TEXT("cooldowns"),Budget,[&](const FString& Owner, const FJsonObject& Row)
	{
		if (Int(Row,TEXT("generation")) != E.GenerationOf(Owner)) return true;
		if (const auto* Rests = Obj(Row,TEXT("rests"))) for (const auto& Pair : Rests->Values) if (Pair.Value->AsNumber() >= Before) return false;
		return true;
	});
	for (const TCHAR* Name : {TEXT("labels"),TEXT("sessions")})
		ESG::Retention::Drop(C,Module,Name,Budget,[&](const FString& Owner, const FJsonObject& Row) { return Int(Row,TEXT("generation")) != E.GenerationOf(Owner); });
	if (E.Family(TEXT("away")))
		for (const FString& Owner : World::SortedKeys(*E.Family(TEXT("away"))))
		{
			if (Int(*E.Family(TEXT("away")),Owner) == E.GenerationOf(Owner)) continue;
			if (Budget.Left <= 0) { Budget.bMore = true; break; }
			E.Erase(TEXT("away"),Owner);
			--Budget.Left;
			++Budget.Removed.FindOrAdd(TEXT("effects/away"));
		}
	// Only that something has arrived. What still waits stays, however old it is.
	ESG::Retention::Drop(C,Module,TEXT("arrivals"),Budget,[&](const FString&, const FJsonObject& Row) { return Int(Row,TEXT("at")) < Before && Arr(Row,TEXT("effects")).IsEmpty(); });
	// A chain ends with its last member and its last waiting child.
	TSet<FString> Used;
	if (const auto* Live = E.Family(TEXT("live"))) for (const auto& Pair : Live->Values) Used.Add(Str(*Pair.Value->AsObject(),TEXT("chain")));
	if (const auto* Queue = E.Family(TEXT("queue"))) for (const auto& Pair : Queue->Values) Used.Add(Str(*Pair.Value->AsObject(),TEXT("chain")));
	if (const auto* Records = E.Family(TEXT("unresolved"))) for (const auto& Pair : Records->Values) if (const auto* M = Obj(*Pair.Value->AsObject(),TEXT("member"))) Used.Add(Str(*M,TEXT("chain")));
	ESG::Retention::Drop(C,Module,TEXT("descendants"),Budget,[&](const FString& Root, const FJsonObject&) { return !Used.Contains(Root); });
	E.bQueueMoved = true;
	E.Index();
}

static FString AdvancePlan(int32 Limit) { return FString::Printf(TEXT(R"({"do":"effect_advance","limit":%d})"),Limit); }
}

void RegisterESGEffectPrograms();
void RegisterESGEffects()
{
	RegisterESGEffectPrograms();
	FESGContext::Register(TEXT("effects"), TEXT("effect_define"), &ESGEffects::Define, TEXT("host effect:id? effect_id:id? remove:bool? title:text? description:text? icon:text? tags:ids? lifetime:instant|timed|endless? seconds:any? duration_ms:any? period:any? period_ms:any? at_once:bool? final_tick:expiry_first|tick_first? clock:id? while_active:array? on_tick:array? gives:ids? labels:ids? stacking:object? needs:object? reacts:object? alters:array? starts:array? calculates:array? shows:array? components:array? display:object? protected:bool? ends_on_death:bool? travels:bool? seen_by:everyone|owner|server? revision:count? version:count? > effect:id revision:count"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_use_def"), &ESGEffects::DefineUse, TEXT("host use:id version:count? was:id? remove:bool? asks:condition? title:text? description:text? icon:text? tags:ids? costs:array? rest_effect:id? rest_label:id? cooldown_ms:int? block_label:id? effects:array? must_be_given:bool? cancellable:bool? only_when:object? display:object? seen_by:owner|server?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_limits"), &ESGEffects::Limits, TEXT("host depth:count? total:count? > depth:count total:count"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_info"), &ESGEffects::Info, TEXT("view effects:ids? uses:ids? > effects:object uses:object partial:bool?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_apply"), &ESGEffects::ApplyEffect, TEXT("owner:id effect:id origin:id? source:id? source_kind:id? grant:id? generation:int? level:number? copies:count? strength:number? inputs:object? seed:int? use:id? others:object? calculated:object? tags:ids? labels:ids? gives:ids? revision:count? version:count? title:text? description:text? icon:text? lifetime:instant|timed|endless? seconds:any? duration_ms:any? period:any? period_ms:any? at_once:bool? final_tick:expiry_first|tick_first? clock:id? while_active:array? on_tick:array? stacking:object? needs:object? reacts:object? alters:array? starts:array? calculates:array? shows:array? components:array? display:object? protected:bool? ends_on_death:bool? travels:bool? seen_by:everyone|owner|server? > handle:id? owner:id? status:id? revision:int? generation:int? stacks:int? selected:bool? blocked:bool? paused:bool? suppressed:bool? next:int? ordinal:int? remaining:int?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_hit"), &ESGEffects::HitOwner, TEXT("owner:id attribute:id amount:number op:add|multiply|divide|set? not_below:number? generation:int? owner_revision:int? striker:id? origin:id? source:id? source_kind:id? effect:id? level:number? tags:ids? labels:ids? origin_labels:ids? > requested:number? guarded:number? absorbed:number? applied:number? skipped_guards:int? guard_problem:id? amount:number? base:number? reason:id?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_settle"), &ESGEffects::Settle, TEXT("host steps:steps together:bool? > entries:array refused:int?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_prepare"), &ESGEffects::Prepared, TEXT("preparation:id ttl:count effect:id owner:id generation:int source:id source_generation:int origin:id? source_kind:id? grant:id? level:number? copies:count? strength:number? inputs:object? seed:int? others:object? tags:ids? labels:ids? authorized:bool? > preparation:id until:int"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_impact"), &ESGEffects::Prepared, TEXT("preparation:id authorized:bool? > handle:id? owner:id? status:id? revision:int? stacks:int? remaining:int?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_preview"), &ESGEffects::Simulate, TEXT("host live plan:object attributes:ids? horizon_ms:int? > value:bool status:id result:object? values:object? limits:object? entries:object? unknown:array? reads:array? duration_ms:int? period_ms:int? chance:number? stack:id? path:array?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_try"), &ESGEffects::Simulate, TEXT("host live plan:object attributes:ids? horizon_ms:int? > value:bool status:id result:object? values:object? limits:object? events:array? entries:object? unknown:array? reads:array? duration_ms:int? period_ms:int? chance:number? stack:id? path:array?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_amend"), &ESGEffects::Change, TEXT("owner:id handle:id revision:int? generation:int? level:number? copies:count? strength:number? inputs:object? remaining:count? add_ms:int? next_in_ms:count? > handle:id owner:id revision:int stacks:int remaining:int next:int"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_remove"), &ESGEffects::Change, TEXT("owner:id handle:id? revision:int? generation:int? query:object? count:count? stacks:count? whole:bool? protected:bool? why:id? > owner:id? count:int? more:bool?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_stop"), &ESGEffects::Change, TEXT("owner:id handle:id? revision:int? generation:int? query:object? reason:id? ticks_only:bool? > handle:id? owner:id? revision:int? count:int? paused:bool? suppressed:bool? remaining:int? next:int? more:bool?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_keep"), &ESGEffects::Change, TEXT("owner:id handle:id? revision:int? generation:int? query:object? reason:text? resume:keep|restart|tick? > handle:id? owner:id? revision:int? count:int? paused:bool? suppressed:bool? remaining:int? next:int? more:bool?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_schedule"), &ESGEffects::Schedule, TEXT("owner:id handle:id revision:int action:refresh|freeze|suppress|resume due:int reason:id? resume:keep|restart|tick? > order:int handle:id owner:id due:int action:id"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_repair_grant"), &ESGEffects::RepairGrant, TEXT("host owner:id? handle:id? revision:int? generation:int? prune_missing:bool? limit:count? after:int? > handle:id? count:int? more:bool? after:int?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_migrate"), &ESGEffects::Migrate, TEXT("host effect:id? to:id? handle:id? owner:id? retire:bool? why:id? limit:count? after:int? > count:int more:bool after:int refused:object"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_rename"), &ESGEffects::Rename, TEXT("host effect:id to:id > count:int"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_label_add"), &ESGEffects::Label, TEXT("host owner:id label:id source:id? generation:int? keep:bool? > owner:id label:id source:id present:bool"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_label_remove"), &ESGEffects::Label, TEXT("host owner:id label:id source:id? generation:int? > owner:id label:id source:id present:bool"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_grants"), &ESGEffects::Grants, TEXT("host source:id source_kind:id? revision:count? recipients:array? grants:array? present:bool? revoke:bool? limit:count? > source:id revision:int count:int more:bool refused:object?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_presence"), &ESGEffects::Presence, TEXT("host owner:id generation:int present:bool session:bool? > next:int parked:int oldest_wait:int lag_ms:int more:bool"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_death"), &ESGEffects::Death, TEXT("host owner:id generation:int owner_revision:int? > owner:id generation:int count:int kept:int? more:bool?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_retire"), &ESGEffects::Retire, TEXT("host owner:id generation:int > owner:id? count:int? more:bool?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_export"), &ESGEffects::Export, TEXT("host owner:id generation:int? query:object? declared:bool? home:bool? > packet:object count:int left:array"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_arrive"), &ESGEffects::Arrive, TEXT("host owner:id generation:int? packet:object ids:object? query:object? declared:bool? home:bool? > count:int waiting:int refused:object"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_use"), &ESGEffects::Use, TEXT("owner:id use:id version:count? target:id? generation:int? owner_revision:int? seed:int? costs:array? effects:array? cooldown_ms:int? block_label:id? must_be_given:bool? rest_label:id? rest_effect:id? cancellable:bool? only_when:object? asks:condition? tags:ids? > use:id use_generation:int occurrence:int use_version:int refused:object? handle:id? owner:id? stacks:int? selected:bool? blocked:bool? paused:bool? suppressed:bool? next:int? remaining:int? revision:int? generation:int? ordinal:int? status:id? use_owner:id? use_occurrence:int? use_cancellable:bool? due:int? retry_at:int? capture_failures:int?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_cancel_use"), &ESGEffects::CancelUse, TEXT("owner:id use:id generation:count version:count occurrence:count > owner:id use:id generation:int version:int occurrence:int count:int"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_ready"), &ESGEffects::Ready, TEXT("live owner:id use:id version:count? target:id? generation:int? owner_revision:int? seed:int? costs:array? effects:array? cooldown_ms:int? block_label:id? must_be_given:bool? rest_label:id? rest_effect:id? cancellable:bool? only_when:object? tags:ids? > value:bool status:id remaining:int? payer:id? attribute:id? shortfall:int?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_hinders"), &ESGEffects::Ready, TEXT("live owner:id use:id version:count? target:id? generation:int? owner_revision:int? seed:int? costs:array? effects:array? cooldown_ms:int? block_label:id? must_be_given:bool? rest_label:id? rest_effect:id? cancellable:bool? only_when:object? tags:ids? > value:bool status:id remaining:int? payer:id? attribute:id? shortfall:int?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_actions"), &ESGEffects::View, TEXT("live view uses:ids? > generation:int actions:object running:object"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_find"), &ESGEffects::Look, TEXT("live owner:id? effect:id? handle:id? source:id? label:id? query:object? eligible:bool? after:int? limit:count? > count:int more:bool? effects:object? handle:id? owner:id? revision:int? stacks:int? remaining:int? next:int? present:bool? value:any?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_left"), &ESGEffects::Look, TEXT("live owner:id? effect:id? handle:id? source:id? label:id? query:object? eligible:bool? > count:int value:any? remaining:int? handle:id? owner:id?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_stacks"), &ESGEffects::Look, TEXT("ask owner:id? effect:id? handle:id? source:id? label:id? query:object? eligible:bool? > count:int stacks:int? value:any?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_labels"), &ESGEffects::Look, TEXT("ask owner:id label:id effect:id? handle:id? source:id? query:object? eligible:bool? > present:bool value:bool count:int"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_levels"), &ESGEffects::Levels, TEXT("ask owner:id effect:id > value:number count:int"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_view"), &ESGEffects::View, TEXT("view owner:id? > owner:id effects:object generation:int? partial:bool?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_cues"), &ESGEffects::Cues, TEXT("ask owner:id generation:int visible:bool? socket_ready:bool? fields:ids? related_fields:object? input_fields:object? after:int? viewer_generation:int? cue_ticket:id? > owner:id generation:int impacts:array loops:object watermark:int count:int reset:bool? cue_ticket:id?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_advance"), &ESGEffects::AdvanceDue, TEXT("limit:count? restore:bool? > next:int parked:int oldest_wait:int lag_ms:int more:bool"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_alarm"), &ESGEffects::Alarm, TEXT("host live probe:bool? restore:bool? > next:int parked:int oldest_wait:int lag_ms:int more:bool repair:bool?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_calculation"), &ESGEffects::Calculation, TEXT("host ask step:object > step:object subjects:object calls:array program:text issuer:id scope:id"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_capture"), &ESGEffects::CaptureReply, TEXT("host owner:id? handle:id? generation:int? revision:int? due:int? ordinal:int? inputs:object? calculated:object? failure:id? captures:array? > next:int? parked:int? more:bool? retry_at:int? capture_failures:int? status:id? recovery:id?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_child"), &ESGEffects::Child, TEXT("host live child:id > child:id status:id attempts:int? moment:id? reason:id? retry_at:int? age_ms:int? owner:id? effect:id?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_dispatch"), &ESGEffects::Child, TEXT("host child:id attempts:int? inputs:object? level:number? discard:bool? reason:id? > child:id status:id attempts:int reason:id? handle:id? owner:id? stacks:int? selected:bool? blocked:bool? paused:bool? suppressed:bool? next:int? remaining:int? revision:int? generation:int? ordinal:int?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_retry"), &ESGEffects::Child, TEXT("host child:id attempts:int inputs:object? level:number? reason:id? > child:id status:id attempts:int reason:id? retry_at:int? handle:id? owner:id? stacks:int? selected:bool? blocked:bool? paused:bool? suppressed:bool? next:int? remaining:int? revision:int? generation:int? ordinal:int?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_suspend"), &ESGEffects::Recovery, TEXT("host owner:id recovery:id handle:id revision:int generation:int? delivery:id? provider:id? payload:text? version:count? > recovery:id status:id revision:int handle:id generation:int ordinal:int"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_import"), &ESGEffects::Recovery, TEXT("host owner:id recovery:id generation:count version:count payload:text delivery:id? provider:id? > recovery:id status:id revision:int"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_unresolved"), &ESGEffects::Recovery, TEXT("host ask owner:id? recovery:id? > recovery:id? status:id? revision:int? records:object? count:int?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_reconcile"), &ESGEffects::Recovery, TEXT("host owner:id recovery:id revision:int delivery:id applied:bool > recovery:id status:id revision:int"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_recover"), &ESGEffects::Recovery, TEXT("host owner:id recovery:id revision:int version:count? migrated:object? > recovery:id status:id revision:int handle:id? ordinal:int?"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_discard"), &ESGEffects::Recovery, TEXT("host owner:id recovery:id revision:int reason:id > recovery:id status:id revision:int reason:id"));
	FESGContext::DeclareEvents(TEXT("effects"),
		TEXT("effect_applied=effect effect_restored=effect effect_refreshed=effect effect_renewed=effect effect_amended=effect effect_migrated=effect effect_held=effect effect_resumed=effect effect_expired=effect effect_removed=effect effect_retired=effect effect_ended=effect ")
		TEXT("effect_tick=effect effect_tick_skipped=effect effect_waiting=effect effect_capture_due=effect effect_capture_retry effect_capture_exhausted=effect effect_control_skipped=effect effect_hit_refused=effect effect_unstable=effect effect_refused=effect ")
		TEXT("effect_child_queued=effect effect_child_blocked=effect effect_child_delivered=effect effect_child_discarded effect_child_retrying effect_child_failed effect_child_exhausted effect_child_limit=effect ")
		TEXT("effect_cue=effect effect_presence_changed effect_suspended=effect effect_recovery_changed=effect effect_used=use effect_use_cancelled=use effects_ended_on_death effect_label_added=label effect_label_removed=label"));
	// Fields of our rows and steps that name content of another kind than they are called. The words of effect_schedule
	// in "action" need no entry, and "field" in a question names a part of the answer.
	FESGContext::DeclareNames(TEXT("effects"),TEXT("rest_effect:effect to:effect changes:attribute change:attribute reads:attribute fields:attribute deltas:attribute rests:use"));
	FESGAlarmSource Source;
	Source.Next = &ESGEffects::NextWake;
	Source.Plan = &ESGEffects::AdvancePlan;
	Source.Limit = 32;
	Source.bReadsOthers = true;
	ESG::RegisterAlarm(TEXT("effects"),Source);
	FESGFollowUp Follow;
	Follow.Settle = &ESGEffects::FollowChanges;
	Follow.Watches = {TEXT("attributes")};
	Follow.Concerns = &ESGEffects::Concerns;
	ESG::RegisterFollowUp(TEXT("effects"),Follow);
	ESGEffects::RegisterPortableEffects();
	ESG::Opening::Register(TEXT("effects"),&ESGEffects::Open);
	ESG::Retention::Register(TEXT("effects"),&ESGEffects::Prune);
}
void UnregisterESGEffects()
{
	ESG::Retention::Unregister(TEXT("effects"));
	ESG::Opening::Unregister(TEXT("effects"));
	ESG::UnregisterPortable(TEXT("effects"));
	ESG::UnregisterFollowUp(TEXT("effects"));
	ESG::UnregisterAlarm(TEXT("effects"));
	FESGContext::Unregister(TEXT("effects"));
	ESGEffects::ForgetRows();
}
