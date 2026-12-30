// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectState.h"
#include "ESGEffectCueAccess.h"

namespace ESGEffects
{
FCause FEffects::ChainOf(const FJsonObject& M) const { return FCause{Str(M,TEXT("chain"),Str(M,TEXT("handle"))),Int(M,TEXT("depth"))}; }

// Every command is an occurrence of its own. The first queued child allocates this sequence in the same
// transaction. A blow without a child consumes neither a sequence nor a budget row.
FCause FEffects::Occasion() const { return FCause{TEXT("act_") + LexToString(Int(Rows(),TEXT("queue_sequence"))+1),0}; }

bool FEffects::Descend(const FString& Root, int64 Depth, bool bOpen)
{
	const auto* Row = Find(TEXT("descendants"),Root);
	int32& Batch = Together.FindOrAdd(Root);
	const int64 Count = (Row ? Int(*Row,TEXT("count")) : 0) + Batch;
	if (Depth > DepthLimit() || Count >= ChainLimit()) return false;
	// A child that settles in this plan is only counted here. One that stays carries the count along.
	if (!bOpen) { ++Batch; return true; }
	auto& Chain = Ensure(Table(TEXT("descendants")),Root);
	Chain.SetNumberField(TEXT("count"),Count+1);
	Chain.SetNumberField(TEXT("open"),Int(Chain,TEXT("open"))+1);
	Batch = 0;
	return true;
}
void FEffects::Close(const FString& Root)
{
	const auto* Row = Root.IsEmpty() ? nullptr : Find(TEXT("descendants"),Root);
	if (!Row) return;
	const int64 Open = Int(*Row,TEXT("open")) - 1;
	if (Open > 0) Ensure(Table(TEXT("descendants")),Root).SetNumberField(TEXT("open"),Open);
	else Erase(TEXT("descendants"),Root);
}

bool FEffects::GroupEdge(const FJsonObject& M, const FString& Moment) const
{
	if (Moment == TEXT("applied") || Moment == TEXT("first")) return Str(M,TEXT("handle")) == Str(M,TEXT("cue_group"));
	const bool bEnding = Listed(TEXT("lost over removed ended"),Moment);
	for (const FString& Handle : InGroup(Str(M,TEXT("group"))))
	{
		if (Handle == Str(M,TEXT("handle"))) continue;
		const auto& Other = *Member(Handle);
		if (bEnding || (IsOn(Other) && Bool(Other,TEXT("selected")) && Int(Other,TEXT("sequence")) < Int(M,TEXT("sequence")))) return false;
	}
	return true;
}

/** Why a hit of a program did not reach its owner. The execution counts all the same. */
static void RefusedHit(FEffects& E, const FJsonObject& M, const FJsonObject& Entry, const FString& Reason)
{
	auto Notice = MakeShared<FJsonObject>();
	for (const TCHAR* Field : {TEXT("handle"),TEXT("effect"),TEXT("owner"),TEXT("origin"),TEXT("generation"),TEXT("ordinal")})
		if (const auto Value = M.TryGetField(Field)) Notice->SetField(Field,Value);
	for (const TCHAR* Field : {TEXT("attribute"),TEXT("op"),TEXT("amount"),TEXT("hit_index"),TEXT("missing")})
		if (const auto Value = Entry.TryGetField(Field)) Notice->SetField(Field,Value);
	Notice->SetStringField(TEXT("source"),Str(M,TEXT("handle")));
	Notice->SetStringField(TEXT("reason"),Reason);
	E.C.EmitOwned(TEXT("effect_hit_refused"),Notice);
}

// Guards see each hit in the order of their admission. Each one receives what its predecessor left.
bool FEffects::Strike(const FJsonObject& A, const FBlow& Blow)
{
	const auto Owner = Str(A,TEXT("owner")), Attribute = Str(A,TEXT("attribute"));
	auto Call = MakeShared<FJsonObject>();
	for (const TCHAR* Field : {TEXT("owner"),TEXT("attribute"),TEXT("op"),TEXT("amount"),TEXT("not_below"),TEXT("generation"),TEXT("owner_revision"),TEXT("source")})
		if (const auto Value = A.TryGetField(Field)) Call->SetField(Field,Value);
	Dirty.Add(Owner);
	++Calls;
	const auto* Life = Target(Owner);
	const auto* Fields = Life ? Obj(*Life,TEXT("attributes")) : nullptr;
	const auto* D = Fields ? Obj(*Fields,Attribute) : nullptr;
	if (!D || !A.HasTypedField<EJson::Number>(TEXT("amount")) || !OptionalIds(A,{TEXT("op")})) return C.Run(TEXT("attribute_change"),*Call);
	const auto Op = Str(A,TEXT("op"),TEXT("add")), Shield = Str(*D,TEXT("absorbed_by"));
	const TCHAR* Measure = Str(*D,TEXT("kind")) == TEXT("pool") ? TEXT("amount") : TEXT("base");
	const double Before = Num(*D,Measure), Amount = Num(A,TEXT("amount"));
	if (FMath::Abs(Amount) > 1.e100 || (Op == TEXT("divide") && FMath::Abs(Amount) <= 1.e-9) || !Listed(TEXT("add set multiply divide"),Op)) return C.Run(TEXT("attribute_change"),*Call);
	const double Requested = Op == TEXT("set") ? Amount - Before : Op == TEXT("multiply") ? Before * Amount - Before : Op == TEXT("divide") ? Before / Amount - Before : Amount;
	if (!FMath::IsFinite(Requested) || FMath::Abs(Requested) > 1.e100) return C.Fail(TEXT("invalid_amount"));
	double Magnitude = FMath::Abs(Requested);
	const FString Direction = Requested < 0 ? TEXT("loss") : TEXT("gain");
	bool bAltered = false;
	// Keep the first unavailable guard in a trusted direct hit receipt.
	// Do not emit a reaction, make an event or expose its source to a viewer.
	FString Unknown, Key = Blow.Key;
	int32 Skipped = 0;
	TSharedPtr<FJsonObject> Subject;
	for (const FString& Handle : Requested ? Ordered(Owner) : TArray<FString>())
	{
		const auto Row = Hold(Handle);
		if (!Row || !Works(*Row,TEXT("guards")) || !Bool(*Row,TEXT("guard_selected"),Bool(*Row,TEXT("selected")))) continue;
		for (const auto& V : Arr(ProgramOf(*Row),TEXT("alters")))
		{
			const auto& G = *V->AsObject();
			const auto On = Str(G,TEXT("on"),TEXT("loss"));
			if (Str(G,TEXT("attribute")) != Attribute || (On != Direction && On != TEXT("any"))) continue;
			if (!Subject)
			{
				// The blow as filters see it: whoever strikes, by what, and the one attribute that it means.
				Subject = MakeShared<FJsonObject>(Blow.Subject ? *Blow.Subject : A);
				Subject->SetStringField(TEXT("attribute"),Attribute);
				if (A.HasField(TEXT("tags")) && Blow.bProgram)
				{
					// Words of a single entry replace those of its effect.
					auto Words = MakeShared<FJsonObject>(ProgramOf(*Subject));
					Words->RemoveField(TEXT("tags"));
					Subject->SetObjectField(TEXT("program"),Words);
					Subject->SetArrayField(TEXT("tags"),Arr(A,TEXT("tags")));
				}
			}
			if (const auto* From = Obj(G,TEXT("from")); From && Match(*From,*Subject) != 1) continue;
			const auto Current = Hold(Handle);
			auto Context = MakeShared<FJsonObject>(*Current);
			Context->SetStringField(TEXT("striker"),Str(*Subject,TEXT("striker")));
			Context->SetNumberField(TEXT("hit"),Magnitude);
			Context->SetStringField(TEXT("chain"),Blow.Cause.Root);
			Context->SetNumberField(TEXT("depth"),Blow.Cause.Depth);
			Context->SetNumberField(TEXT("hit_index"),Blow.Index);
			if (Current->HasField(TEXT("seed")))
			{
				// A direct hit has no pinned decision. Take one that no guest can foresee.
				if (Key.IsEmpty()) Key = LexToString(int64(C.Random(FString::Printf(TEXT("blow|%u|%d|%d"),C.Slot,C.Events.Num(),++Blows)) * 9007199254740991.));
				Context->SetStringField(TEXT("blow"),Key);
			}
			if (const auto* Gate = Obj(G,TEXT("if")); Gate && Match(*Gate,*Context) != 1) continue;
			double Times = 1, Plus = 0, Least = 0, Most = 1.e100;
			const auto Operand = [&](const TCHAR* Name, double& Value)
			{
				if (!G.HasField(Name) || Number(G,Name,*Context,Value)) return true;
				if (Skipped++ == 0) Unknown = Name;
				return false;
			};
			if (!Operand(TEXT("times"),Times) || !Operand(TEXT("plus"),Plus) || !Operand(TEXT("least"),Least) || !Operand(TEXT("most"),Most)) continue;
			const double Next = Magnitude * Times + Plus;
			if (Most < FMath::Max(0.,Least) || !FMath::IsFinite(Next) || FMath::Abs(Next) > 1.e100)
			{
				if (Skipped++ == 0) Unknown = Most < FMath::Max(0.,Least) ? TEXT("bounds") : TEXT("overflow");
				continue;
			}
			if (Bool(G,TEXT("refuse")))
			{
				if (!Blow.bScheduled) return C.Fail(Str(G,TEXT("why"),TEXT("hit_refused")));
				C.Output = MakeShared<FJsonObject>();
				RefusedHit(*this,Blow.Subject ? *Blow.Subject : A,A,Str(G,TEXT("why"),TEXT("hit_refused")));
				return true;
			}
			if (Current->HasField(TEXT("components")) || ProgramOf(*Current).HasField(TEXT("components")))
			{
				FJsonObject Occasion;
				Occasion.SetNumberField(TEXT("hit"),Magnitude);
				Components(TEXT("altered"),Handle,&Occasion);
				if (const auto* M = Member(Handle); M && M->HasField(TEXT("components"))) Context->SetField(TEXT("components"),M->TryGetField(TEXT("components")));
			}
			if (!Trigger(TEXT("altered"),*Context)) return false;
			Magnitude = FMath::Clamp(Next,FMath::Max(0.,Least),Most);
			bAltered = true;
		}
	}
	if (bAltered)
	{
		Call->SetStringField(TEXT("op"),TEXT("add"));
		Call->SetNumberField(TEXT("amount"),Requested < 0 ? -Magnitude : Magnitude);
	}
	auto ShieldTotal = [&]()
	{
		double Total = 0;
		// The change replaces the owner's row. Look it up again for the second total.
		const auto* Now = Target(Owner);
		const auto* Rows = Now ? Obj(*Now,TEXT("attributes")) : nullptr;
		auto Name = Shield;
		for (int32 Index=0; Rows && Index<8 && !Name.IsEmpty(); ++Index)
		{
			const auto* Pool = Obj(*Rows,Name);
			if (!Pool) break;
			Total += Num(*Pool,TEXT("amount"));
			Name = Str(*Pool,TEXT("absorbed_by"));
		}
		return Total;
	};
	const double Shields = ShieldTotal();
	if (!C.Run(TEXT("attribute_change"),*Call)) return false;
	if (Skipped && !Blow.bProgram && !IsRestricted(C))
	{
		C.Output->SetNumberField(TEXT("skipped_guards"),Skipped);
		C.Output->SetStringField(TEXT("guard_problem"),Unknown);
	}
	C.Output->SetNumberField(TEXT("absorbed"),Shields-ShieldTotal());
	C.Output->SetNumberField(TEXT("requested"),Requested);
	C.Output->SetNumberField(TEXT("guarded"),Requested < 0 ? -Magnitude : Magnitude);
	C.Output->SetNumberField(TEXT("applied"),Num(*C.Output,Measure) - Before);
	return true;
}

bool FEffects::Execute(const FJsonObject& M, const FList& Entries, bool bScheduled)
{
	FJsonObject Changes;
	bool bWorked = false;
	const FString Handle = Str(M,TEXT("handle"));
	// A new clock ordinal owns one fresh allowance, shared by its starts and all reactions to its hits.
	FBlow Blow;
	Blow.Cause = bScheduled ? FCause{Handle + TEXT("_tick_") + LexToString(Int(M,TEXT("ordinal"))+1),0} : ChainOf(M);
	Blow.Key = bScheduled ? Blow.Cause.Root : Handle + TEXT("_start");
	Blow.bScheduled = bScheduled;
	Blow.bProgram = true;
	auto Subject = MakeShared<FJsonObject>(M);
	Subject->SetStringField(TEXT("striker"),Str(M,TEXT("origin")));
	Blow.Subject = &*Subject;
	TGuardValue<FCause> Occurrence(Cause,Blow.Cause);
	for (const auto& V : Entries)
	{
		auto Entry = MakeShared<FJsonObject>(*V->AsObject());
		Entry->SetStringField(TEXT("owner"),Str(M,TEXT("owner")));
		Entry->SetStringField(TEXT("source"),Handle);
		if (M.HasField(TEXT("generation"))) Entry->SetNumberField(TEXT("generation"),Int(M,TEXT("generation")));
		Blow.Index = int32(Int(*Entry,TEXT("hit_index")));
		if (Entry->HasField(TEXT("missing"))) { RefusedHit(*this,M,*Entry,TEXT("missing_number")); continue; }
		if (bScheduled)
		{
			// What the owner does not have cannot be hit. Say so at the first beat only.
			const auto* Life = Target(Str(M,TEXT("owner")));
			const auto* Fields = Life ? Obj(*Life,TEXT("attributes")) : nullptr;
			if (!Fields || !Fields->HasField(Str(*Entry,TEXT("attribute")))) { if (!Int(M,TEXT("ordinal"))) RefusedHit(*this,M,*Entry,TEXT("unheld")); continue; }
		}
		if (!bIsolate) { if (!Strike(*Entry,Blow)) return false; }
		else
		{
			FString Refusal;
			if (!Try([&] { return Strike(*Entry,Blow); },Refusal))
			{
				if (IsCapacity(Refusal)) return C.Fail(Refusal);
				RefusedHit(*this,M,*Entry,Refusal);
				continue;
			}
		}
		if (!C.Output->HasField(TEXT("applied"))) continue;
		const auto Name = Str(*Entry,TEXT("attribute"));
		Changes.SetNumberField(Name,Num(Changes,Name)+Num(*C.Output,TEXT("applied")));
		bWorked = true;
	}
	if (Member(Handle)) Components(TEXT("ticked"),Handle,&Changes);
	Cue(TEXT("ticked"),M,&Changes,bWorked);
	return true;
}

// Store the presentation decision at settlement. A later read uses the
// event's signed change and recipient binding even if another hit intervenes.
bool FEffects::ShowNumber(const FJsonObject& Values, const FString& Key, const FJsonObject& M, const FJsonObject* Changes, double& Value)
{
	const auto* Expr = Obj(Values,Key);
	if (!Expr || (!Expr->HasField(TEXT("change")) && !Expr->HasField(TEXT("group")))) return Number(Values,Key,M,Value);
	double Base = Num(M,TEXT("stacks"),1);
	if (Expr->HasField(TEXT("change")))
	{
		const auto Name = Str(*Expr,TEXT("change"));
		const auto* Owner = Target(Str(M,TEXT("owner")));
		const auto* Fields = Owner ? Obj(*Owner,TEXT("attributes")) : nullptr;
		const auto* D = Fields ? Obj(*Fields,Name) : nullptr;
		if (!D || !Bool(*D,TEXT("tells")) || !Changes || !Changes->HasField(Name)) return false;
		Base = Num(*Changes,Name);
	}
	Value = (Base + Num(*Expr,TEXT("before"))) * Num(*Expr,TEXT("times"),1) + Num(*Expr,TEXT("plus"));
	return FMath::IsFinite(Value) && FMath::Abs(Value) <= 1.e100;
}

bool FEffects::ShowValue(const FJsonObject& Show, const FJsonObject& M, const FJsonObject* Changes, double& Strength, FJsonObject& Extras)
{
	if (const auto* Gate = Obj(Show,TEXT("if")); Gate && Match(*Gate,M) != 1) return false;
	Strength = 1;
	if (Show.HasField(TEXT("amount")) && !ShowNumber(Show,TEXT("amount"),M,Changes,Strength)) return false;
	if (const auto* With = Obj(Show,TEXT("with")))
		for (const auto& Pair : With->Values)
		{
			double Value;
			if (!ShowNumber(*With,FString(*Pair.Key),M,Changes,Value)) return false;
			Extras.SetNumberField(Pair.Key,Value);
		}
	if (Bool(Show,TEXT("absolute"))) Strength = FMath::Abs(Strength);
	const auto& Range = Arr(Show,TEXT("range"));
	if (Range.Num() == 2)
	{
		Strength = (Strength-Range[0]->AsNumber())/(Range[1]->AsNumber()-Range[0]->AsNumber());
		const auto End = Str(Show,TEXT("outside"),TEXT("stay"));
		if (End == TEXT("skip") && (Strength < 0 || Strength > 1)) return false;
		if (End == TEXT("stay")) Strength = FMath::Clamp(Strength,0.,1.);
	}
	return FMath::IsFinite(Strength) && FMath::Abs(Strength) <= 1.e100;
}

void FEffects::Cue(const FString& Moment, const FJsonObject& M, const FJsonObject* Changes, bool bWorked)
{
	if (IsPreview()) return;
	const auto& D = ProgramOf(M);
	const auto SeenBy = Str(D,TEXT("seen_by"),TEXT("everyone"));
	if (Arr(D,TEXT("shows")).IsEmpty() || SeenBy == TEXT("server")) return;
	bool bChanged = false;
	if (Changes) for (const auto& V : Changes->Values) bChanged |= Num(*Changes,FString(*V.Key)) != 0;
	for (const auto& V : Arr(D,TEXT("shows")))
	{
		const auto& Show = *V->AsObject();
		if (Str(Show,TEXT("on")) != Moment || (Str(Show,TEXT("only")) == TEXT("worked") && !bWorked) || (Str(Show,TEXT("only")) == TEXT("changed") && !bChanged)) continue;
		if (Bool(Show,TEXT("first")) && !GroupEdge(M,Moment)) continue;
		const auto Role = Str(Show,TEXT("for"),TEXT("target"));
		const auto Recipient = Str(M,Role == TEXT("target") ? FString(TEXT("owner")) : Role);
		if (!Id(Recipient) || (SeenBy == TEXT("owner") && Recipient != Str(M,TEXT("owner")))) continue;
		double Strength;
		auto Extras = MakeShared<FJsonObject>();
		if (!ShowValue(Show,M,Changes,Strength,*Extras)) continue;
		auto Required = MakeShared<FJsonObject>();
		if (!FCueAccess{*this,M,*Required}.Gather(Show)) continue;
		auto Notice = MakeShared<FJsonObject>();
		if (const auto* Expr = Obj(Show,TEXT("amount")); Expr && Expr->HasField(TEXT("change"))) Notice->SetStringField(TEXT("field"),Str(*Expr,TEXT("change")));
		Notice->SetObjectField(TEXT("cue_access"),Required);
		if (!Extras->Values.IsEmpty()) Notice->SetObjectField(TEXT("with"),Extras);
		if (const auto* Data = Obj(Show,TEXT("data"))) Notice->SetObjectField(TEXT("data"),Clone(*Data));
		Notice->SetStringField(TEXT("recipient"),Recipient);
		Notice->SetStringField(TEXT("cue"),Str(Show,TEXT("cue")));
		Notice->SetStringField(TEXT("effect"),Str(M,TEXT("effect")));
		Notice->SetStringField(TEXT("handle"),Str(M,TEXT("handle")));
		Notice->SetStringField(TEXT("owner"),Str(M,TEXT("owner")));
		Notice->SetNumberField(TEXT("generation"),Int(M,TEXT("generation")));
		Notice->SetStringField(TEXT("attach"),Str(Show,TEXT("at"),TEXT("target")));
		Notice->SetStringField(TEXT("socket"),Str(Show,TEXT("socket")));
		Notice->SetStringField(TEXT("fallback"),Str(Show,TEXT("fallback"),TEXT("skip")));
		Notice->SetNumberField(TEXT("strength"),Strength);
		Notice->SetBoolField(TEXT("reliable"),Bool(Show,TEXT("reliable")));
		Notice->SetNumberField(TEXT("recipient_generation"),Bound(M,Role));
		C.EmitOwned(TEXT("effect_cue"),Notice);
	}
}

// A required admission child shares its parent's transaction. Later moments
// retain the captured target, generation, program and inputs in the outbox.
bool FEffects::Trigger(const FString& Moment, const FJsonObject& Given)
{
	const bool bReported = Moment == TEXT("ticked") || Moment == TEXT("altered");
	if (!bReported) Components(Moment,Str(Given,TEXT("handle")));
	// A component may just have changed what the reactions read.
	const auto Fresh = bReported ? TSharedPtr<FJsonObject>() : Hold(Str(Given,TEXT("handle")));
	const auto& M = Fresh ? *Fresh : Given;
	if (Moment != TEXT("ticked")) Cue(Moment,M);
	const auto& D = ProgramOf(M);
	// The program can leave with its last member. Keep its rules until all of them were read.
	const FList Rules = Arr(D,TEXT("starts"));
	if (Rules.IsEmpty()) return true;
	// Immediate starts inherit the allowance of their effect. What a condition or a full group causes belongs to
	// the occurrence that changed it, so an effect that lives for hours never runs out of reactions.
	const FCause From = Moment == TEXT("ticked") && !bImmediate ? FCause{Str(M,TEXT("handle")) + TEXT("_tick_") + LexToString(Int(M,TEXT("ordinal"))+1),0} :
		Listed(TEXT("held resumed full"),Moment) ? (Cause.Root.IsEmpty() ? Occasion() : Cause) : ChainOf(M);
	for (int32 Index=0; Index<Rules.Num(); ++Index)
	{
		const auto& Rule = *Rules[Index]->AsObject();
		if (Str(Rule,TEXT("on")) != Moment || (Bool(Rule,TEXT("first")) && !GroupEdge(M,Moment))) continue;
		if (const auto* Gate = Obj(Rule,TEXT("if")); Gate && Match(*Gate,M) != 1) continue;
		if (const auto* When = Obj(Rule,TEXT("when")); When && Match(*When,M) != 1) continue;
		const bool bRequired = Bool(Rule,TEXT("required"));
		const auto Name = Str(Rule,TEXT("effect"));
		const FString Whom = Str(Rule,TEXT("whom"),TEXT("owner")), Receiver = RoleID(M,Whom);
		// Whoever leaves for good receives nothing any more.
		if (!Retiring.IsEmpty() && Receiver == Retiring) continue;
		auto Note = [&](const TCHAR* Type, const FString& Reason)
		{
			auto Notice = MakeShared<FJsonObject>();
			Notice->SetStringField(TEXT("parent"),Str(M,TEXT("handle")));
			Notice->SetStringField(TEXT("effect"),Name);
			Notice->SetStringField(TEXT("owner"),Receiver);
			Notice->SetStringField(TEXT("moment"),Moment);
			Notice->SetStringField(TEXT("root"),From.Root);
			Notice->SetNumberField(TEXT("depth"),From.Depth+1);
			Notice->SetStringField(TEXT("reason"),Reason);
			C.EmitOwned(Type,Notice);
		};
		if (!Id(Receiver))
		{
			if (bRequired) return C.Fail(TEXT("missing_target"));
			// A fall has no striker. A role of the author that nobody filled is a mistake.
			if (!Listed(TEXT("owner target origin source striker"),Whom)) Note(TEXT("effect_child_failed"),TEXT("missing_target"));
			continue;
		}
		const auto* Child = Definition(Name);
		if (!Child)
		{
			if (bRequired) return C.Fail(TEXT("missing_child"));
			Note(TEXT("effect_child_failed"),TEXT("missing_child"));
			continue;
		}
		auto Generation = [&](const FString& Role) -> int64
		{
			const FString Somebody = RoleID(M,Role);
			// The name of a retired owner stays as a reference. Nobody is bound to it.
			if (!Retiring.IsEmpty() && Somebody == Retiring) return 0;
			return Role == TEXT("striker") ? GenerationOf(Somebody) : Bound(M,Role);
		};
		auto Step = MakeShared<FJsonObject>();
		auto Roles = MakeShared<FJsonObject>();
		FList Absent;
		bool bComplete = true;
		Step->SetStringField(TEXT("owner"),Receiver);
		Step->SetStringField(TEXT("effect"),Name);
		// Under a seed of the host every reaction has one that follows from it.
		const bool bDecided = Int(M,TEXT("random_version")) == 2;
		if (bDecided) Step->SetNumberField(TEXT("seed"),int32(World::Draw(TEXT("effect_child|") + Luck(M) + TEXT("|") + Moment + TEXT("|") + LexToString(Index) + TEXT("|") + LexToString(Int(M,TEXT("ordinal"))),MAX_uint32)));
		else if (M.HasField(TEXT("seed"))) Step->SetNumberField(TEXT("seed"),Int(M,TEXT("seed")));
		const auto Sender = Str(Rule,TEXT("from"),M.HasField(TEXT("origin")) ? TEXT("origin") : TEXT("owner"));
		Step->SetStringField(TEXT("origin"),RoleID(M,Sender));
		Roles->SetNumberField(TEXT("origin"),Generation(Sender));
		Step->SetStringField(TEXT("source"),Str(M,TEXT("handle")));
		Step->SetNumberField(TEXT("generation"),Generation(Whom));
		if (const auto* Others = Obj(Rule,TEXT("others")))
			for (const auto& Pair : Others->Values)
			{
				const auto Role = Pair.Value->AsString();
				Ensure(*Step,TEXT("others")).SetStringField(Pair.Key,RoleID(M,Role));
				Roles->SetNumberField(Pair.Key,Generation(Role));
			}
		double Level = Num(M,TEXT("level"),1), Copies = 1;
		if (Rule.HasField(TEXT("level")) && !Number(Rule,TEXT("level"),M,Level))
		{
			if (bRequired) return C.Fail(TEXT("missing_child_input"));
			bComplete = false;
		}
		else Step->SetNumberField(TEXT("level"),Level);
		if (Rule.HasField(TEXT("copies")))
		{
			if (!Number(Rule,TEXT("copies"),M,Copies)) { if (bRequired) return C.Fail(TEXT("missing_child_input")); bComplete = false; }
			else Step->SetNumberField(TEXT("copies"),FMath::Max(1.,FMath::RoundHalfFromZero(Copies)));
		}
		if (const auto* Inputs = Obj(Rule,TEXT("inputs")))
		{
			auto& Values = Ensure(*Step,TEXT("inputs"));
			for (const FString& Input : World::SortedKeys(*Inputs))
			{
				double Value;
				if (Number(*Inputs,Input,M,Value)) { Values.SetNumberField(Input,Value); continue; }
				if (bRequired) return C.Fail(TEXT("missing_child_input"));
				bComplete = false;
				Absent.Add(MakeShared<FJsonValueString>(Input));
			}
		}
		const int64 Depth = From.Depth + 1;
		if (!Descend(From.Root,Depth,!bRequired))
		{
			if (bRequired) return C.Fail(TEXT("child_limit"));
			EF_LOG(SQLEffects,Warning,TEXT("Stopped reaction to %s at depth %lld"),*From.Root,Depth);
			Note(TEXT("effect_child_limit"),TEXT("child_limit"));
			continue;
		}
		auto Job = MakeShared<FJsonObject>();
		Job->SetStringField(TEXT("chain"),From.Root);
		Job->SetObjectField(TEXT("role_generations"),Roles);
		Job->SetNumberField(TEXT("depth"),Depth);
		Job->SetStringField(TEXT("effect"),Name);
		Job->SetNumberField(TEXT("pin"),Int(*Child,TEXT("revision")));
		if (bDecided) Job->SetNumberField(TEXT("random_version"),2);
		if (bRequired)
		{
			FAdmission How;
			How.Origin = &*Job;
			How.bChild = true;
			TGuardValue<FString> By(Supplier,TEXT("effects"));
			TGuardValue<FCause> Occurrence(Cause,FCause{From.Root,Depth});
			if (!Apply(*Step,How)) return false;
			continue;
		}
		const int64 Sequence = Following(TEXT("queue_sequence"));
		Head().SetNumberField(TEXT("queue_sequence"),Sequence);
		const FString Key = TEXT("child_") + LexToString(Sequence);
		Job->SetStringField(TEXT("parent"),Str(M,TEXT("handle")));
		Job->SetStringField(TEXT("moment"),Moment);
		Job->SetNumberField(TEXT("ordinal"),Int(M,TEXT("ordinal")));
		Job->SetNumberField(TEXT("slot"),Index);
		Job->SetNumberField(TEXT("created"),C.Now);
		Job->SetNumberField(TEXT("sequence"),Sequence);
		Job->SetNumberField(TEXT("generation"),Int(*Step,TEXT("generation")));
		// What a command starts is delivered after its commit. What the clock starts belongs to the same moment.
		if (!bClock && !C.Request.IsEmpty()) Job->SetStringField(TEXT("request"),C.Request);
		if (Rule.HasField(TEXT("retry")) && !Bool(Rule,TEXT("retry"))) Job->SetBoolField(TEXT("once"),true);
		if (!bComplete) Job->SetBoolField(TEXT("missing_inputs"),true);
		if (!Absent.IsEmpty()) Job->SetArrayField(TEXT("missing"),MoveTemp(Absent));
		// An input that is not known yet is asked for again. The host can supply it as well.
		Job->SetStringField(TEXT("status"),bComplete ? TEXT("waiting") : TEXT("blocked"));
		if (bComplete) Job->SetNumberField(TEXT("due"),C.Now);
		else Job->SetNumberField(TEXT("closed_at"),C.Now);
		Job->SetObjectField(TEXT("step"),Step);
		Table(TEXT("queue")).SetObjectField(Key,Job);
		bQueueMoved = true;
		auto Notice = MakeShared<FJsonObject>();
		Notice->SetStringField(TEXT("child"),Key);
		Notice->SetStringField(TEXT("effect"),Name);
		Notice->SetStringField(TEXT("owner"),Receiver);
		Notice->SetStringField(TEXT("origin"),RoleID(M,Sender));
		Notice->SetStringField(TEXT("moment"),Moment);
		Notice->SetStringField(TEXT("parent"),Str(M,TEXT("handle")));
		Notice->SetNumberField(TEXT("ordinal"),Int(M,TEXT("ordinal")));
		Notice->SetNumberField(TEXT("slot"),Index);
		if (Rule.HasField(TEXT("about"))) Notice->SetStringField(TEXT("about"),Str(Rule,TEXT("about")));
		C.EmitOwned(bComplete ? TEXT("effect_child_queued") : TEXT("effect_child_blocked"),Notice);
	}
	return true;
}
}
