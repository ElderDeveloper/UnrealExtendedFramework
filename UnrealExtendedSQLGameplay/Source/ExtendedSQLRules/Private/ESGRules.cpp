// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGPlan.h"
#include "ESGLive.h"
#include "ESGValidation.h"
#include "ESGExtensions.h"
#include "ESGRenames.h"
#include "ESGWorkerDispatch.h"

namespace ESG
{
	const FProvider* FindProvider(const FString& Action);
	using FValue = TSharedPtr<FJsonValue>;
	static constexpr int64 Exact = 9007199254740991LL;

	// A declaration is optional. It gives every holder of one fact the same default, range, writer and audience.
	static const FJsonObject* FactType(const FESGContext& C, const FString& Key)
	{
		const auto* Rules = Obj(*C.Root,TEXT("rules"));
		const auto* Types = Rules ? Obj(*Rules,TEXT("fact_types")) : nullptr;
		return Types ? Obj(*Types,Key) : nullptr;
	}
	static const FJsonObject* Held(const FESGContext& C, const TCHAR* Family, const FString& Owner)
	{
		const auto* Rules = Obj(*C.Root,TEXT("rules"));
		const auto* Holders = Rules ? Obj(*Rules,Family) : nullptr;
		return Holders ? Obj(*Holders,Owner) : nullptr;
	}
	static bool Restricted(const FESGContext& C) { return C.bResolvedIntent || C.VisibleQuestions; }
	static bool MayRead(const FESGContext& C, const FJsonObject* Type, const FString& Owner, bool bDefault)
	{
		if (!Restricted(C)) return true;
		const FString Audience = Type ? Str(*Type,TEXT("visible")) : FString();
		return Audience.IsEmpty() ? bDefault || Owner == C.Issuer : Audience == TEXT("all") || (Audience == TEXT("holder") && Owner == C.Issuer);
	}

	static bool DefineFact(FESGContext& C, const FJsonObject& A)
	{
		const FString Key = Str(A,TEXT("key")), Kind = Str(A,TEXT("type"),TEXT("int")), Audience = Str(A,TEXT("visible"));
		const int64 Revision = Int(A,TEXT("revision"),-1);
		const auto* Old = FactType(C,Key);
		if (Restricted(C)) return C.Fail(TEXT("host_only"));
		if (Bool(A,TEXT("remove")))
		{
			// What somebody holds under this name stays, as a fact without a declaration.
			if (!Old) return C.Fail(TEXT("missing_fact"));
			Ensure(C.State(TEXT("rules")),TEXT("fact_types")).RemoveField(Key);
			C.Output->SetNumberField(TEXT("revision"),0);
			return true;
		}
		const FString Whose = Str(A,TEXT("holder"),TEXT("player"));
		if (!Id(Key) || (Kind != TEXT("int") && Kind != TEXT("text")) || !OptionalIds(A,{TEXT("type"),TEXT("writer"),TEXT("visible"),TEXT("holder")}) ||
			(Whose != TEXT("player") && Whose != TEXT("group") && Whose != TEXT("world")) ||
			!OptionalFields(A,EJson::Boolean,{TEXT("versioned")}) || !OptionalIntegers(A,{TEXT("min"),TEXT("max")}) ||
			(Kind == TEXT("text") && A.HasField(TEXT("travels")) && Str(A,TEXT("travels")) != TEXT("replace")) ||
			(Kind == TEXT("text") && (A.HasField(TEXT("min")) || A.HasField(TEXT("max")))) ||
			(!Audience.IsEmpty() && Audience != TEXT("host") && Audience != TEXT("holder") && Audience != TEXT("all")) ||
			(A.HasField(TEXT("default")) && !(Kind == TEXT("int") ? OptionalIntegers(A,{TEXT("default")}) : A.HasTypedField<EJson::String>(TEXT("default")))))
			return C.Fail(TEXT("invalid_fact_type"));
		if (Revision != (Old ? Int(*Old,TEXT("revision")) : 0)) return C.Fail(TEXT("stale_fact_type"));
		if (Old && Str(*Old,TEXT("type")) != Kind) return C.Fail(TEXT("fact_type_conflict"));
		const int64 Low = Int(A,TEXT("min"),-Exact), High = Int(A,TEXT("max"),Exact), Default = Int(A,TEXT("default"));
		if (Kind == TEXT("int") && (Low > High || Default < Low || Default > High)) return C.Fail(TEXT("invalid_bounds"));
		auto Type = MakeShared<FJsonObject>();
		for (const TCHAR* Field : {TEXT("default"),TEXT("min"),TEXT("max"),TEXT("writer"),TEXT("visible"),TEXT("versioned"),TEXT("travels")})
			if (auto V = A.TryGetField(Field)) Type->SetField(Field,V);
		if (Whose != TEXT("player")) Type->SetStringField(TEXT("holder"),Whose);
		Type->SetStringField(TEXT("type"),Kind);
		Type->SetNumberField(TEXT("revision"),Revision+1);
		Ensure(C.State(TEXT("rules")),TEXT("fact_types")).SetObjectField(Key,Type);
		Renames::Forget(C,TEXT("fact"),Key);
		C.Output->SetNumberField(TEXT("revision"),Revision+1);
		return true;
	}

	/** Count one effective change of a versioned fact. A version survives a clear. */
	static bool NextVersion(FESGContext& C, const FJsonObject* Type, const FJsonObject& A, const FString& Owner, const FString& Key, bool bChanges)
	{
		if (!Type || !Bool(*Type,TEXT("versioned"))) return !A.HasField(TEXT("version")) || C.Fail(TEXT("unversioned_fact"));
		const auto* Known = Held(C,TEXT("fact_versions"),Owner);
		const int64 Version = Known ? Int(*Known,Key) : 0;
		if (A.HasField(TEXT("version")) && Int(A,TEXT("version"),-1) != Version) return C.Fail(TEXT("stale_fact"));
		if (bChanges) Ensure(Ensure(C.State(TEXT("rules")),TEXT("fact_versions")),Owner).SetNumberField(Key,Version+1);
		C.Output->SetNumberField(TEXT("version"),Version+int64(bChanges));
		return true;
	}

	/** The declaration says who has a value of its own under this name: every player, every group or the world. Whoever is
	 * named stands for the group with this member. Of several the first one by name counts. */
	static FString HolderOf(const FESGContext& C, const FJsonObject* Type, const FString& Owner)
	{
		const FString Holder = Type ? Str(*Type,TEXT("holder")) : FString();
		if (Holder.IsEmpty() || Holder == TEXT("world")) return Holder.IsEmpty() ? Owner : Holder;
		const auto* Rules = Obj(*C.Root,TEXT("rules"));
		const auto* Groups = Rules ? Obj(*Rules,TEXT("groups")) : nullptr;
		if (!Groups || Groups->HasField(Owner)) return Groups ? Owner : FString();
		FString First;
		for (const auto& Pair : Groups->Values)
			if (Obj(*Groups,FString(*Pair.Key))->HasField(Owner) && (First.IsEmpty() || FString(*Pair.Key).Compare(First,ESearchCase::CaseSensitive) < 0)) First = FString(*Pair.Key);
		return First;
	}

	static bool Fact(FESGContext& C, const FJsonObject& A)
	{
		const FString Op = C.Operation, Named = Str(A,TEXT("owner"),C.Issuer);
		const FString Key = Str(A,TEXT("key"),Str(A,TEXT("fact")));
		const FString Owner = HolderOf(C,FactType(C,Key),Named);
		if (Owner.IsEmpty()) return C.Fail(TEXT("no_group"));
		if (!Id(Owner) || !Id(Key) || !OptionalIds(A,{TEXT("owner"),TEXT("key"),TEXT("fact")}) || !OptionalFields(A,EJson::Boolean,{TEXT("clear"),TEXT("clamp")}) ||
			!OptionalIntegers(A,{TEXT("min"),TEXT("max"),TEXT("at_least"),TEXT("at_most")}))
			return C.Fail(TEXT("invalid_fact"));
		// The counter of a live family is stored like one of its values. What the family declares is not meant for it.
		const bool bCounter = Owner.Equals(FESGLive::Counters,ESearchCase::CaseSensitive);
		const auto* Type = bCounter ? nullptr : FactType(C,Key);
		if (Type && Str(*Type,TEXT("type")) != TEXT("int")) return C.Fail(TEXT("fact_type_conflict"));
		const auto* Known = Held(C,TEXT("facts"),Owner);
		const int64 Default = Type ? Int(*Type,TEXT("default")) : 0;
		const int64 Before = Known ? Int(*Known, Key, Default) : Default;
		const bool bClear = Op == TEXT("rule_fact") && Bool(A,TEXT("clear"));
		const bool bSet = Op == TEXT("rule_fact") && A.HasField(TEXT("value"));
		const bool bAdd = Op == TEXT("rule_change") || (Op == TEXT("rule_fact") && A.HasField(TEXT("add")));
		const bool bWrite = bSet || bAdd || bClear;
		// The host wrote the plan of a guest and may pay the shop with it. Only what the guest asks has to be visible.
		// Whoever belongs to a group holds what is the group's.
		if (!bWrite && (bCounter ? Restricted(C) : !MayRead(C,Type,Type && Str(*Type,TEXT("holder")) == TEXT("group") && Named == C.Issuer ? Named : Owner,true))) return C.Fail(TEXT("private"));
		const auto Value = bSet || bAdd ? Int(A,bSet ? TEXT("value") : Op == TEXT("rule_change") ? TEXT("amount") : TEXT("add"), MIN_int64) : 0;
		if (Value == MIN_int64 || bSet + bClear + (Op == TEXT("rule_fact") && A.HasField(TEXT("add"))) > 1) return C.Fail(TEXT("invalid_amount"));
		if (bWrite && Type && Type->HasField(TEXT("writer")) && Str(*Type,TEXT("writer")) != C.CallingFeature) return C.Fail(TEXT("not_writer"));
		int64 After = bClear ? Default : bSet ? Value : Before + Value;
		int64 Low = Int(A,TEXT("min"), Int(A,TEXT("at_least"), Op == TEXT("rule_change") ? 0 : -Exact));
		int64 High = Int(A,TEXT("max"),Int(A,TEXT("at_most"),Exact));
		if (bWrite && Type)
		{
			// A declared range may allow a debt that the default of rule_change refuses.
			Low = A.HasField(TEXT("min")) || A.HasField(TEXT("at_least")) ? FMath::Max(Low,Int(*Type,TEXT("min"),-Exact)) :
				Type->HasField(TEXT("min")) ? Int(*Type,TEXT("min")) : Low;
			High = FMath::Min(High,Int(*Type,TEXT("max"),Exact));
		}
		// An author may prefer the end of the range to a refusal.
		if (bWrite && Bool(A,TEXT("clamp")) && Low <= High) After = FMath::Clamp(After,Low,High);
		if (After < Low || After > High) return C.Fail(After < Low ? TEXT("insufficient") : TEXT("limit"));
		C.Output->SetNumberField(TEXT("value"),After);
		const bool bStored = Known && Known->HasField(Key);
		const bool bChanges = bWrite && (After != Before || (bClear && bStored) || (bSet && !bStored && Type));
		if (!NextVersion(C,Type,A,Owner,Key,bChanges)) return false;
		if (bChanges)
		{
			auto& Holders = Ensure(C.State(TEXT("rules")),TEXT("facts"));
			auto& Values = Ensure(Holders, Owner);
			if (bClear) Values.RemoveField(Key);
			else Values.SetNumberField(Key, After);
			if (Values.Values.IsEmpty()) Holders.RemoveField(Owner);
			C.Output->SetStringField(TEXT("owner"),Owner);
			C.Output->SetStringField(TEXT("key"),Key);
			C.Output->SetNumberField(TEXT("before"), Before);
			C.Emit(TEXT("fact_changed"),*C.Output);
		}
		return true;
	}

	static bool Word(FESGContext& C, const FJsonObject& A)
	{
		const FString Owner = Str(A,TEXT("owner"),C.Issuer), Key = Str(A,TEXT("key"),Str(A,TEXT("fact")));
		const bool bSet = A.HasField(TEXT("value")), bClear = Bool(A,TEXT("clear"));
		if (!Id(Owner) || !Id(Key) || !OptionalIds(A,{TEXT("owner"),TEXT("key"),TEXT("fact")}) || !OptionalFields(A,EJson::Boolean,{TEXT("clear")}) ||
			(bSet && (bClear || !A.HasTypedField<EJson::String>(TEXT("value")) || Str(A,TEXT("value")).Len() > 1024))) return C.Fail(TEXT("invalid_word"));
		const auto* Type = FactType(C,Key);
		if (Type && Str(*Type,TEXT("type")) != TEXT("text")) return C.Fail(TEXT("fact_type_conflict"));
		// A word may name somebody. Without a declaration only its holder can read it.
		if (!bSet && !bClear && !MayRead(C,Type,Owner,false)) return C.Fail(TEXT("private"));
		if ((bSet || bClear) && Type && Type->HasField(TEXT("writer")) && Str(*Type,TEXT("writer")) != C.CallingFeature) return C.Fail(TEXT("not_writer"));
		const auto* Known = Held(C,TEXT("words"),Owner);
		const FString Default = Type ? Str(*Type,TEXT("default")) : FString();
		const FString Before = Known ? Str(*Known,Key,Default) : Default, After = bSet ? Str(A,TEXT("value")) : bClear ? Default : Before;
		const bool bStored = Known && Known->HasField(Key);
		const bool bChanges = (bSet && (!bStored || !After.Equals(Before,ESearchCase::CaseSensitive))) || (bClear && bStored);
		C.Output->SetStringField(TEXT("value"),After);
		if (!NextVersion(C,Type,A,Owner,Key,bChanges)) return false;
		if (bChanges)
		{
			auto& Holders = Ensure(C.State(TEXT("rules")),TEXT("words"));
			auto& Words = Ensure(Holders,Owner);
			if (bClear) Words.RemoveField(Key);
			else Words.SetStringField(Key,After);
			if (Words.Values.IsEmpty()) Holders.RemoveField(Owner);
			C.Output->SetStringField(TEXT("owner"),Owner);
			C.Output->SetStringField(TEXT("key"),Key);
			C.Emit(TEXT("word_changed"),*C.Output);
		}
		return true;
	}

	/** Put down what a character brought to this world, or clear what it took away. Only declared facts that travel, in
	 * the name of their writer. A number is cut to its range, because the character must not stay outside for it. One event
	 * stands for all of them and names what was cut. */
	static bool CarryFacts(FESGContext& C, const FJsonObject& A)
	{
		const FString Owner = Str(A,TEXT("owner"));
		if (Restricted(C)) return C.Fail(TEXT("host_only"));
		if (!Id(Owner) || !IdList(A,TEXT("clear"))) return C.Fail(TEXT("invalid_fact"));
		int64 Count = 0;
		auto Cut = MakeShared<FJsonObject>();
		auto Put = [&](const FString& Key, FValue V)
		{
			const auto* Type = FactType(C,Key);
			const bool bText = Type && Str(*Type,TEXT("type")) == TEXT("text");
			if (!Type || !Type->HasField(TEXT("travels"))) return C.Fail(TEXT("fact_stays"));
			const TCHAR* Family = bText ? TEXT("words") : TEXT("facts");
			if (V && bText && (V->Type != EJson::String || V->AsString().Len() > 1024)) return C.Fail(TEXT("fact_type_conflict"));
			if (V && !bText)
			{
				if (V->Type != EJson::Number || FMath::Abs(V->AsNumber()) > double(Exact) || FMath::Frac(V->AsNumber()) != 0) return C.Fail(TEXT("fact_type_conflict"));
				const int64 N = int64(V->AsNumber()), Fits = FMath::Clamp(N,Int(*Type,TEXT("min"),-Exact),Int(*Type,TEXT("max"),Exact));
				if (Fits != N) { Cut->SetNumberField(Key,double(N - Fits)); V = MakeShared<FJsonValueNumber>(double(Fits)); }
			}
			const auto* Known = Held(C,Family,Owner);
			const auto Before = Known ? Known->TryGetField(Key) : nullptr;
			if (V ? Before && Same(*V,*Before) : !Before) return true;
			auto& Holders = Ensure(C.State(TEXT("rules")),Family);
			auto& Values = Ensure(Holders,Owner);
			if (V) Values.SetField(Key,V);
			else Values.RemoveField(Key);
			if (Values.Values.IsEmpty()) Holders.RemoveField(Owner);
			if (Bool(*Type,TEXT("versioned")))
			{
				auto& Versions = Ensure(Ensure(C.State(TEXT("rules")),TEXT("fact_versions")),Owner);
				Versions.SetNumberField(Key,Int(Versions,Key)+1);
			}
			++Count;
			return true;
		};
		for (const TCHAR* Part : {TEXT("facts"),TEXT("words")})
			if (const auto* Values = Obj(A,Part))
				for (const auto& Pair : Values->Values) if (!Put(FString(*Pair.Key),Pair.Value)) return false;
		for (const auto& Key : Arr(A,TEXT("clear"))) if (!Put(Key->AsString(),{})) return false;
		C.Output->SetNumberField(TEXT("count"),Count);
		const bool bCut = Cut->Values.Num() > 0;
		if (bCut) C.Output->SetObjectField(TEXT("cut"),Cut);
		if (!Count && !bCut) return true;
		auto Event = MakeShared<FJsonObject>();
		Event->SetStringField(TEXT("owner"),Owner);
		Event->SetNumberField(TEXT("count"),Count);
		if (bCut) Event->SetObjectField(TEXT("cut"),Clone(*Cut));
		C.EmitOwned(TEXT("facts_carried"),Event);
		return true;
	}

	static const FJsonObject* GroupRow(const FESGContext& C, const TCHAR* Family, const FString& Key) { return Held(C,Family,Key); }

	static bool DefineGroup(FESGContext& C, const FJsonObject& A)
	{
		const FString Key = Str(A,TEXT("group"));
		if (Restricted(C)) return C.Fail(TEXT("host_only"));
		if (!Id(Key)) return C.Fail(TEXT("invalid_group"));
		const auto* Members = GroupRow(C,TEXT("groups"),Key);
		const auto* Roster = GroupRow(C,TEXT("rosters"),Key);
		const auto* Old = GroupRow(C,TEXT("group_types"),Key);
		const int64 Generation = Roster ? Int(*Roster,TEXT("generation"),1) : 1;
		auto& Rules = C.State(TEXT("rules"));
		if (C.Operation == TEXT("rule_group_close"))
		{
			// The name can serve again. Nothing of the old roster carries over to it.
			if (!Members && !Old) return C.Fail(TEXT("missing_group"));
			if (A.HasField(TEXT("generation")) && Int(A,TEXT("generation"),-1) != Generation) return C.Fail(TEXT("stale_group"));
			C.Output->SetStringField(TEXT("group"),Key);
			C.Output->SetNumberField(TEXT("count"),Members ? Members->Values.Num() : 0);
			C.Output->SetNumberField(TEXT("generation"),Generation+1);
			auto Next = MakeShared<FJsonObject>();
			Next->SetNumberField(TEXT("generation"),Generation+1);
			Next->SetNumberField(TEXT("version"),(Roster ? Int(*Roster,TEXT("version")) : 0)+1);
			Next->SetNumberField(TEXT("closed_at"),C.Now);
			Ensure(Rules,TEXT("groups")).RemoveField(Key);
			Ensure(Rules,TEXT("group_types")).RemoveField(Key);
			Ensure(Rules,TEXT("rosters")).SetObjectField(Key,Next);
			C.Emit(TEXT("group_closed"),*C.Output);
			return true;
		}
		const int64 Capacity = Int(A,TEXT("capacity"),A.HasField(TEXT("capacity")) ? 0 : 1024);
		if (Int(A,TEXT("revision"),-1) != (Old ? Int(*Old,TEXT("revision")) : 0)) return C.Fail(TEXT("stale_group"));
		if (Capacity < 1 || Capacity > 1024 || !OptionalIds(A,{TEXT("kind"),TEXT("visible")}) || !OptionalFields(A,EJson::Boolean,{TEXT("exclusive")}) || !IdList(A,TEXT("roles")) ||
			(Bool(A,TEXT("exclusive")) && !A.HasField(TEXT("kind"))) || (Members && Members->Values.Num() > Capacity)) return C.Fail(TEXT("invalid_group"));
		auto Type = MakeShared<FJsonObject>();
		for (const TCHAR* Field : {TEXT("kind"),TEXT("exclusive"),TEXT("roles"),TEXT("visible")}) if (auto V = A.TryGetField(Field)) Type->SetField(Field,V);
		Type->SetNumberField(TEXT("capacity"),Capacity);
		Type->SetNumberField(TEXT("revision"),Int(A,TEXT("revision"))+1);
		Ensure(Rules,TEXT("group_types")).SetObjectField(Key,Type);
		Ensure(Ensure(Rules,TEXT("groups")),Key);
		if (Roster && Roster->HasField(TEXT("closed_at"))) Ensure(Ensure(Rules,TEXT("rosters")),Key).RemoveField(TEXT("closed_at"));
		C.Output->SetNumberField(TEXT("revision"),Int(*Type,TEXT("revision")));
		return true;
	}

	static bool Group(FESGContext& C, const FJsonObject& A)
	{
		const auto Key = Str(A,TEXT("group")), Member = Str(A,TEXT("member"), C.Issuer), Role = Str(A,TEXT("role"));
		if (!Id(Key) || !Id(Member) || !OptionalIds(A,{TEXT("member"),TEXT("role")}) || !OptionalFields(A,EJson::Boolean,{TEXT("joined")}))
			return C.Fail(TEXT("invalid_group"));
		const auto* Members = GroupRow(C,TEXT("groups"),Key);
		const auto* Type = GroupRow(C,TEXT("group_types"),Key);
		const auto* Roster = GroupRow(C,TEXT("rosters"),Key);
		const auto* Roles = Roster ? Obj(*Roster,TEXT("roles")) : nullptr;
		const bool Was = Members && Members->HasField(Member);
		const FString Before = Roles ? Str(*Roles,Member) : FString();
		int64 Version = Roster ? Int(*Roster,TEXT("version")) : 0;
		// A guest sees the own membership. The others are for the members, or for everybody if the group says so.
		const FString Audience = Type ? Str(*Type,TEXT("visible"),TEXT("members")) : FString(TEXT("members"));
		const bool bInside = Members && Members->HasField(C.Issuer);
		const bool bRoster = !Restricted(C) || Audience == TEXT("all") || (Audience == TEXT("members") && bInside);
		// The host may let a guest's decision bring somebody else into a group. Only asking is limited.
		if (!bRoster && Member != C.Issuer && !A.HasTypedField<EJson::Boolean>(TEXT("joined"))) return C.Fail(TEXT("private"));
		if (A.HasField(TEXT("roster")) && Int(A,TEXT("roster"),-1) != Version) return C.Fail(TEXT("stale_roster"));
		if (A.HasTypedField<EJson::Boolean>(TEXT("joined")))
		{
			const bool bJoin = Bool(A,TEXT("joined"));
			if (!bJoin && !Role.IsEmpty()) return C.Fail(TEXT("invalid_group"));
			if (bJoin && Type)
			{
				if (!Role.IsEmpty() && !Arr(*Type,TEXT("roles")).ContainsByPredicate([&](const FValue& V){ return V->AsString() == Role; })) return C.Fail(TEXT("unknown_role"));
				if (!Was && Members && Members->Values.Num() >= Int(*Type,TEXT("capacity"))) return C.Fail(TEXT("group_full"));
				if (!Was && Bool(*Type,TEXT("exclusive")))
				{
					// One active membership per member and kind, whatever the other group is called.
					const auto* Rules = Obj(*C.Root,TEXT("rules"));
					for (const auto& Other : Obj(*Rules,TEXT("group_types"))->Values)
					{
						const auto* Rows = GroupRow(C,TEXT("groups"),FString(*Other.Key));
						if (FString(*Other.Key) != Key && Rows && Rows->HasField(Member) && Str(*Other.Value->AsObject(),TEXT("kind")) == Str(*Type,TEXT("kind"))) return C.Fail(TEXT("already_member"));
					}
				}
			}
			const FString After = bJoin && !Role.IsEmpty() ? Role : bJoin ? Before : FString();
			if (Was != bJoin || After != Before)
			{
				auto& Rules = C.State(TEXT("rules"));
				auto& Rows = Ensure(Ensure(Rules,TEXT("groups")),Key);
				if (bJoin) Rows.SetBoolField(Member,true);
				else Rows.RemoveField(Member);
				auto& Next = Ensure(Ensure(Rules,TEXT("rosters")),Key);
				Next.SetNumberField(TEXT("version"),++Version);
				Next.RemoveField(TEXT("closed_at"));
				if (After.IsEmpty()) { if (Obj(Next,TEXT("roles"))) Ensure(Next,TEXT("roles")).RemoveField(Member); }
				else Ensure(Next,TEXT("roles")).SetStringField(Member,After);
				auto Event = Clone(A);
				Event->SetStringField(TEXT("member"),Member);
				Event->SetNumberField(TEXT("roster"),Version);
				C.Emit(TEXT("membership_changed"),*Event);
			}
		}
		Members = GroupRow(C,TEXT("groups"),Key);
		Roster = GroupRow(C,TEXT("rosters"),Key);
		Roles = Roster ? Obj(*Roster,TEXT("roles")) : nullptr;
		const bool Is = Members && Members->HasField(Member);
		if (C.Operation == TEXT("rule_members")) C.Output->SetNumberField(TEXT("value"),int32(Is));
		else C.Output->SetBoolField(TEXT("value"),Is);
		if (bRoster || !Restricted(C))
		{
			C.Output->SetNumberField(TEXT("count"),Members ? Members->Values.Num() : 0);
			C.Output->SetNumberField(TEXT("roster"),Version);
		}
		if (Roles && Roles->HasField(Member)) C.Output->SetStringField(TEXT("role"),Str(*Roles,Member));
		return true;
	}

	static bool Count(FESGContext& C, const FJsonObject& A)
	{
		const FString Event = Str(A,TEXT("event"));
		const auto& Rules = C.State(TEXT("rules"));
		const int64 Cursor = Int(A,TEXT("after"));
		if (!OptionalFields(A,EJson::Object,{TEXT("filter")}) || !OptionalIntegers(A,{TEXT("after")},0))
			return C.Fail(TEXT("bad_filter"));
		// The event log belongs to the host. A guest may count the own part of it.
		const auto* Own = Obj(A,TEXT("filter"));
		if (Restricted(C) && (!Own || Str(*Own,TEXT("actor")) != C.Issuer)) return C.Fail(TEXT("private"));
		if (!Id(Event) || Cursor < 0 || Cursor < Int(Rules,TEXT("trimmed"),Int(Rules,TEXT("seq")) - 512)) return C.Fail(TEXT("history_unavailable"));
		int64 Total = 0;
		auto Accept = [&](const FJsonObject& Row)
		{
			if (Str(Row,TEXT("event")) != Event) return;
			if (const auto* Filter = Obj(A,TEXT("filter")))
				for (const auto& Field : Filter->Values)
				{
					auto Test = Row.TryGetField(Field.Key);
					if (!Test || !Same(*Field.Value,*Test)) return;
				}
			++Total;
		};
		if (const auto* H = Obj(Rules,TEXT("history")))
			for (const auto& E : H->Values)
				if (Int(*E.Value->AsObject(),TEXT("seq")) > Cursor) Accept(*E.Value->AsObject());
		// The plan assigns final sequence numbers at commit. Observe the same
		// ordinal for an earlier pending event without changing the shared row.
		int64 Sequence=Int(Rules,TEXT("seq"));
		const auto* Filter=Obj(A,TEXT("filter"));
		for (const auto& E : C.Events)
		{
			if (++Sequence<=Cursor) continue;
			if (Filter && Filter->HasField(TEXT("seq")))
			{
				auto Projected=Clone(*E->AsObject());
				Projected->SetNumberField(TEXT("seq"),Sequence);
				Accept(*Projected);
			}
			else Accept(*E->AsObject());
		}
		C.Output->SetNumberField(TEXT("count"), Total);
		return true;
	}

	// A question runs on an isolated view. It cannot grant anything or publish cues.
	static FValue Ask(FESGContext& C, const FJsonObject& A)
	{
		// Every leaf, including a computed bound or expanded custom question,
		// needs its own grant. A hidden observation cannot invoke its provider.
		if (C.VisibleQuestions)
		{
			const FString Canonical = Json(A);
			if (!C.VisibleQuestions->ContainsByPredicate([&](const FString& Grant)
				{ return Grant.Equals(Canonical, ESearchCase::CaseSensitive); })) return {};
		}
		FString Query = Str(A,TEXT("ask"));
		if (Query == TEXT("rule_fact")) Query = TEXT("rule_read");
		if (Query.StartsWith(TEXT("custom_"), ESearchCase::CaseSensitive)) return Extensions::Question(C, A);
		if (!Extensions::NativeQuestion(Query)) { C.Fail(TEXT("unknown_question")); return {}; }
		FESGContext View;
		if (FindProvider(Query)->bLive) C.bLiveQuestion = true;
		View.VisibleQuestions = C.VisibleQuestions;
		// An allowlisted predicate still needs the provider's viewer projection.
		// Custom predicates and computed bounds reach this same leaf evaluator.
		View.bResolvedIntent = C.bResolvedIntent || C.VisibleQuestions != nullptr;
		View.CallingFeature = C.CallingFeature;
		View.SqlAnswers = C.SqlAnswers;
		View.Authority = C.Authority;
		View.Root = Share(*C.Root);
		View.Now = C.Now;
		View.Issuer = C.Issuer;
		View.Scope = C.Scope;
		View.Events = C.Events;
		auto Args = Clone(A);
		for (auto Key : {TEXT("at_least"), TEXT("at_most"), TEXT("is"), TEXT("do")}) Args->RemoveField(Key);
		Args->SetStringField(TEXT("do"), Query);
		// A question never writes. Without these fields it cannot try either.
		Args->RemoveField(TEXT("joined"));
		if (Query == TEXT("rule_word")) for (const TCHAR* Field : {TEXT("value"),TEXT("clear"),TEXT("version")}) Args->RemoveField(Field);
		const bool bRead = View.Run(Query,*Args);
		C.bLiveQuestion |= View.bLiveQuestion;
		if (!bRead) return {};
		const auto Field = Str(A,TEXT("field"));
		if (!Field.IsEmpty()) return View.Output->TryGetField(Field);
		for (auto Key : {TEXT("value"),TEXT("count"),TEXT("amount"),TEXT("rank"),TEXT("status"),TEXT("phase")})
			if (auto V = View.Output->TryGetField(Key)) return V;
		return {};
	}

	enum class ETruth { No, Yes, Unknown };
	static const TCHAR* Text(ETruth Truth) { return Truth == ETruth::Yes ? TEXT("true") : Truth == ETruth::No ? TEXT("false") : TEXT("unknown"); }

	static uint32 Slot(uint32 Path, uint32 Index)
	{
		return (Path ^ (Index + 0x9e3779b9u + (Path << 6) + (Path >> 2))) * 16777619u;
	}

	/** Content that the operation of a feature keeps and fills in by itself, such as the nodes of a dialogue. */
	static bool HasOwnNames(const FJsonObject& Step, const FString& Field)
	{
		const auto* P = FindProvider(Str(Step,TEXT("do")));
		const auto* A = P && P->Owner != TEXT("rules") ? P->Arguments.FindByPredicate([&](const FArgument& Known) { return Known.Name == Field; }) : nullptr;
		return A && (A->Kind == EArgument::Steps || A->Kind == EArgument::Condition || A->Kind == EArgument::Object || A->Kind == EArgument::Array || A->Kind == EArgument::Any);
	}
	static const TCHAR* Runner = TEXT("@issuer");
	/** A name that nothing in this scope has had before, for a step that an author has written: the run of a quest, a talk, an
	 * opened chest. Every step gets one of its own when it runs. */
	static const TCHAR* Fresh = TEXT("@new");
	/** Steps, conditions and the short form of a fact, {"key","owner"}, inside the arguments of an operation. Somebody runs
	 * or asks them, perhaps much later. */
	static bool IsWork(const FJsonObject& O)
	{
		return O.HasField(TEXT("do")) || O.HasField(TEXT("ask")) || O.HasTypedField<EJson::Object>(TEXT("each")) || O.HasTypedField<EJson::Array>(TEXT("each")) ||
			(O.HasField(TEXT("owner")) && (O.HasField(TEXT("key")) || O.HasField(TEXT("fact"))));
	}
	static bool MentionsIssuer(const FValue& V, bool bInWork, FString& Text)
	{
		if (!V) return false;
		if (V->Type == EJson::String) return V->TryGetString(Text) && (Text.Equals(Runner,ESearchCase::CaseSensitive) || Text.Equals(Fresh,ESearchCase::CaseSensitive));
		if (V->Type == EJson::Array) return V->AsArray().ContainsByPredicate([&](const FValue& Item) { return MentionsIssuer(Item,bInWork,Text); });
		if (V->Type != EJson::Object || (!bInWork && IsWork(*V->AsObject()))) return false;
		for (const auto& Pair : V->AsObject()->Values) if (MentionsIssuer(Pair.Value,bInWork,Text)) return true;
		return false;
	}
	static void SetIssuer(FValue& V, bool bInWork, const FString& Issuer, FESGContext* C = nullptr)
	{
		if (!V) return;
		if (V->Type == EJson::String)
		{
			if (V->AsString().Equals(Runner,ESearchCase::CaseSensitive)) V = MakeShared<FJsonValueString>(Issuer);
			else if (C && V->AsString().Equals(Fresh,ESearchCase::CaseSensitive))
			{
				auto& Rules = C->State(TEXT("rules"));
				const int64 Named = Int(Rules,TEXT("named")) + 1;
				Rules.SetNumberField(TEXT("named"),Named);
				V = MakeShared<FJsonValueString>(TEXT("new_") + LexToString(Named));
			}
		}
		else if (V->Type == EJson::Array)
		{
			auto Items = V->AsArray();
			for (auto& Item : Items) SetIssuer(Item,bInWork,Issuer,C);
			V = MakeShared<FJsonValueArray>(MoveTemp(Items));
		}
		else if (V->Type == EJson::Object && (bInWork || !IsWork(*V->AsObject())))
		{
			auto Row = MakeShared<FJsonObject>(*V->AsObject());
			for (auto& Pair : Row->Values) SetIssuer(Pair.Value,bInWork,Issuer,C);
			V = MakeShared<FJsonValueObject>(Row);
		}
	}
	TSharedPtr<FJsonObject> NameIssuer(FESGContext& C, const FJsonObject& Args, const FString& Issuer)
	{
		FString Text;
		bool bFound = false;
		for (const auto& Pair : Args.Values) if (MentionsIssuer(Pair.Value,false,Text)) { bFound = true; break; }
		if (!bFound) return nullptr;
		auto Named = MakeShared<FJsonObject>(Args);
		for (auto& Pair : Named->Values) SetIssuer(Pair.Value,false,Issuer,&C);
		return Named;
	}
	void NameIssuerIn(FValue& Condition, const FString& Issuer)
	{
		FString Text;
		if (MentionsIssuer(Condition,true,Text)) SetIssuer(Condition,true,Issuer);
	}
	TSharedRef<FJsonObject> NameIssuerIn(const TSharedRef<FJsonObject>& Condition, const FString& Issuer)
	{
		FValue Whole = MakeShared<FJsonValueObject>(Condition);
		NameIssuerIn(Whole,Issuer);
		return Whole->AsObject().ToSharedRef();
	}

	/** Where a name is written. An inner loop has a member of its own and an inner trigger its own event. */
	struct FPlace { bool bForeign = false, bLoop = false, bTrigger = false; };
	static bool Fill(FESGContext& C, FValue& V, TFunctionRef<bool(const FString&,FValue&)> Find, FPlace Place, int32& Budget)
	{
		if (!V || --Budget < 0) return C.Fail(TEXT("steps_too_large"));
		if (V->Type == EJson::String)
		{
			const FString Text = V->AsString();
			if (Text.Len() < 2 || Text[0] != TEXT('@') || Text.Equals(Runner,ESearchCase::CaseSensitive) || Text.Equals(Fresh,ESearchCase::CaseSensitive) ||
				(Place.bLoop && Text.Equals(TEXT("@member"),ESearchCase::CaseSensitive)) ||
				(Place.bTrigger && Text.StartsWith(TEXT("@event."),ESearchCase::CaseSensitive)) || Find(Text.Mid(1),V)) return true;
			if (!Place.bForeign) return false;
			// Unknown here, but perhaps not to the feature that runs this part later.
			C.Error.Reset();
			return true;
		}
		if (V->Type == EJson::Array)
		{
			auto Items = V->AsArray();
			for (auto& Item : Items) if (!Fill(C,Item,Find,Place,Budget)) return false;
			V = MakeShared<FJsonValueArray>(MoveTemp(Items));
		}
		else if (V->Type == EJson::Object)
		{
			auto Row = MakeShared<FJsonObject>(*V->AsObject());
			const FString Op = Str(*Row,TEXT("do"));
			for (auto& Pair : Row->Values)
			{
				FPlace Inner = Place;
				Inner.bForeign |= HasOwnNames(*Row,FString(*Pair.Key));
				Inner.bLoop |= Pair.Key == TEXT("each") || (Op == TEXT("rule_each") && (Pair.Key == TEXT("steps") || Pair.Key == TEXT("only")));
				Inner.bTrigger |= Op == TEXT("rule_trigger") && (Pair.Key == TEXT("actions") || Pair.Key == TEXT("count_when"));
				if (!Fill(C,Pair.Value,Find,Inner,Budget)) return false;
			}
			V = MakeShared<FJsonValueObject>(Row);
		}
		return true;
	}
	bool FillNames(FESGContext& C, FValue& Value, TFunctionRef<bool(const FString&,FValue&)> Find)
	{
		int32 Budget = 8192;
		return Fill(C,Value,Find,{},Budget);
	}
	static bool BindMember(FESGContext& C, FValue& V, const FString& Member)
	{
		return FillNames(C,V,[&Member](const FString& Name, FValue& Out)
		{
			if (Name == TEXT("member")) Out = MakeShared<FJsonValueString>(Member);
			return true;
		});
	}

	/** One evaluation of a condition. Trace, when set, receives an entry for every leaf. */
	struct FDecision
	{
		FESGContext& C;
		TArray<FValue>* Trace = nullptr;
		/** Parts of one condition, and of the same one for each member of a group. Together they stay bounded too. */
		int32 Budget = 128, All = 16384;

		ETruth Leaf(const FString& Path, const FJsonObject& O, ETruth Truth, const FValue& Have, bool bHidden = false)
		{
			if (!Trace) return Truth;
			auto Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("path"),Path);
			Row->SetStringField(TEXT("answer"),Text(Truth));
			// A viewer learns that something is hidden, but not what the condition asks about.
			if (bHidden) Row->SetBoolField(TEXT("hidden"),true);
			else
			{
				for (const auto& Pair : O.Values)
					if (Pair.Value->Type != EJson::Object || (Pair.Key != TEXT("each") && Pair.Key != TEXT("at_least") && Pair.Key != TEXT("at_most"))) Row->SetField(Pair.Key,Pair.Value);
				if (Have) Row->SetField(TEXT("have"),Have);
			}
			Trace->Add(MakeShared<FJsonValueObject>(Row));
			return Truth;
		}

		/** Compare a sampled value with is, at_least and at_most. Every supplied comparison must hold. */
		ETruth Compare(const FJsonObject& O, const FValue& Left, const FString& Path, FJsonObject* Need = nullptr)
		{
			bool Pass = true, Compared = false;
			if (auto Right = O.TryGetField(TEXT("is")))
			{
				Compared = true;
				Pass = false;
				auto Match = [&](const FValue& Item)
				{
					if (Item->Type != Left->Type) C.Fail(TEXT("comparison_type"));
					else Pass |= Same(*Left,*Item);
				};
				if (Right->Type == EJson::Array) { for (const auto& Item : Right->AsArray()) Match(Item); }
				else Match(Right);
			}
			double Low = -MAX_dbl, High = MAX_dbl;
			for (const auto Key : {TEXT("at_least"),TEXT("at_most")})
			{
				auto Bound = O.TryGetField(Key);
				if (!Bound) continue;
				Compared = true;
				const auto* Formula = Obj(O, Key);
				if (Formula && (Formula->HasField(TEXT("at_least")) || Formula->HasField(TEXT("at_most")) ||
					Formula->HasField(TEXT("is")) || !OptionalFields(*Formula,EJson::Number,{TEXT("times"),TEXT("plus")})))
				{ C.Fail(TEXT("invalid_formula")); return ETruth::Unknown; }
				if (Formula) Bound = Ask(C,*Formula);
				if (!Bound) return ETruth::Unknown;
				if (Bound->Type != EJson::Number || Left->Type != EJson::Number)
				{ C.Fail(TEXT("comparison_type")); return ETruth::Unknown; }
				double N = Bound->AsNumber();
				if (Formula) N = N * Num(*Formula,TEXT("times"),1) + Num(*Formula,TEXT("plus"));
				if (!FMath::IsFinite(N)) C.Fail(TEXT("overflow"));
				if (FCString::Strcmp(Key,TEXT("at_least")) == 0) Low = N;
				else High = N;
				if (Need) Need->SetNumberField(Key,N);
				Pass &= Left->AsNumber() >= Low && Left->AsNumber() <= High;
			}
			if (Low > High) C.Fail(TEXT("invalid_bounds"));
			if (!Compared)
			{
				if (Left->Type != EJson::Boolean) C.Fail(TEXT("missing_comparison"));
				else Pass = Left->AsBool();
			}
			return Pass ? ETruth::Yes : ETruth::No;
		}

		// Ask the same condition about every distinct member. Unknown answers widen the possible count,
		// so two matches and one unknown leave "at least three" open and three matches prove it.
		ETruth Each(const FJsonObject& O, const FString& Path, int32 Depth, uint32 Seed)
		{
			const FString Name = Str(O,TEXT("group"));
			const bool bEvery = Bool(O,TEXT("every"));
			if (O.HasField(TEXT("group")) == O.HasField(TEXT("members")) || (O.HasField(TEXT("group")) && !Id(Name)) || !IdList(O,TEXT("members")) ||
				!OptionalFields(O,EJson::Boolean,{TEXT("every"),TEXT("empty")}) || (bEvery && !O.HasField(TEXT("empty"))) ||
				bEvery == (O.HasField(TEXT("at_least")) || O.HasField(TEXT("at_most")) || O.HasField(TEXT("is"))))
			{ C.Fail(TEXT("invalid_members")); return ETruth::Unknown; }
			TArray<FString> Members;
			for (const auto& V : Arr(O,TEXT("members"))) Members.AddUnique(V->AsString());
			if (!Name.IsEmpty())
			{
				if (C.VisibleQuestions)
				{
					// The roster is an observation of its own.
					FJsonObject Roster;
					Roster.SetStringField(TEXT("ask"),TEXT("rule_members"));
					Roster.SetStringField(TEXT("group"),Name);
					Roster.SetStringField(TEXT("field"),TEXT("count"));
					if (!Ask(C,Roster)) return Leaf(Path,O,ETruth::Unknown,{},true);
				}
				const auto* Rules = Obj(*C.Root,TEXT("rules"));
				const auto* Groups = Rules ? Obj(*Rules,TEXT("groups")) : nullptr;
				if (const auto* Rows = Groups ? Obj(*Groups,Name) : nullptr) ESG::JsonKeys(Rows->Values, Members);
			}
			Members.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
			int32 Sure = 0, Open = 0;
			for (const FString& Member : Members)
			{
				TGuardValue<int32> Own(Budget,128);
				auto Question = O.TryGetField(TEXT("each"));
				if (!BindMember(C,Question,Member)) return ETruth::Unknown;
				const auto Answer = Decide(Question,Path + TEXT(".each[") + Member + TEXT("]"),Depth+1,Slot(Seed,GetTypeHash(Member)));
				Sure += Answer == ETruth::Yes;
				Open += Answer == ETruth::Unknown;
				if (!C.Error.IsEmpty()) return ETruth::Unknown;
			}
			ETruth Truth;
			if (bEvery) Truth = Members.IsEmpty() ? (Bool(O,TEXT("empty")) ? ETruth::Yes : ETruth::No) : Sure + Open < Members.Num() ? ETruth::No : Open ? ETruth::Unknown : ETruth::Yes;
			else
			{
				const auto Low = Compare(O,MakeShared<FJsonValueNumber>(Sure),Path);
				Truth = Low;
				for (int32 More=1; More<=Open && Truth != ETruth::Unknown; ++More)
					if (Compare(O,MakeShared<FJsonValueNumber>(Sure+More),Path) != Low) Truth = ETruth::Unknown;
			}
			return Leaf(Path,O,Truth,Open ? FValue() : FValue(MakeShared<FJsonValueNumber>(Sure)));
		}

		ETruth Chance(const FJsonObject& O, const FString& Path, uint32 Seed)
		{
			const double Odds = Num(O,TEXT("chance"),-1);
			bool bPlain = Odds >= 0 && Odds <= 1 && OptionalIds(O,{TEXT("slot")});
			// A name that starts with an underline is a note of the author.
			for (const auto& Pair : O.Values) bPlain &= FString(*Pair.Key) == TEXT("chance") || FString(*Pair.Key) == TEXT("slot") || FString(*Pair.Key).StartsWith(TEXT("_"));
			if (!bPlain) { C.Fail(TEXT("invalid_chance")); return ETruth::Unknown; }
			// Watching or asking never draws. The odds are known, the outcome is open.
			if (C.Request.IsEmpty() || C.VisibleQuestions) return Leaf(Path,O,Odds <= 0 ? ETruth::No : Odds >= 1 ? ETruth::Yes : ETruth::Unknown,{});
			const FString Key = O.HasField(TEXT("slot")) ? Str(O,TEXT("slot")) : LexToString(Seed);
			const bool bWon = C.Random(TEXT("chance|") + Key) < Odds;
			auto Event = MakeShared<FJsonObject>();
			Event->SetNumberField(TEXT("chance"),Odds);
			Event->SetStringField(TEXT("slot"),Key);
			Event->SetBoolField(TEXT("won"),bWon);
			C.EmitOwned(TEXT("chance_drawn"),Event);
			return Leaf(Path,O,bWon ? ETruth::Yes : ETruth::No,{});
		}

		ETruth Decide(const FValue& V, const FString& Path, int32 Depth, uint32 Seed)
		{
			if (!V || Depth > 16 || --Budget < 0 || --All < 0)
			{
				C.Fail(TEXT("condition_budget"));
				return ETruth::Unknown;
			}
			auto Combine = [&](const TArray<FValue>& Parts, bool All, const FString& Where)
			{
				const auto Decides = All ? ETruth::No : ETruth::Yes;
				auto Result = All ? ETruth::Yes : ETruth::No;
				for (int32 I=0; I<Parts.Num(); ++I)
				{
					const auto Child = Decide(Parts[I],Trace ? Where + FString::Printf(TEXT("[%d]"),I) : Where,Depth + 1,Slot(Seed,I + 1));
					if (Child == Decides || (Child == ETruth::Unknown && Result != Decides)) Result = Child;
				}
				return Result;
			};
			if (V->Type == EJson::Array) return Combine(V->AsArray(),true,Path);
			if (V->Type != EJson::Object) { C.Fail(TEXT("invalid_condition")); return ETruth::Unknown; }
			const auto& O = *V->AsObject();
			if (O.HasField(TEXT("all")) + O.HasField(TEXT("any")) + O.HasField(TEXT("not")) + O.HasField(TEXT("ask")) +
				O.HasField(TEXT("chance")) + O.HasField(TEXT("each")) != 1)
				C.Fail(TEXT("mixed_operator"));
			for (const auto Key : {TEXT("all"),TEXT("any")})
				if (O.HasField(Key))
				{
					if (!O.HasTypedField<EJson::Array>(Key)) C.Fail(TEXT("invalid_list"));
					return Combine(Arr(O,Key),O.HasField(TEXT("all")),Trace ? Path + TEXT(".") + Key : Path);
				}
			if (auto N = O.TryGetField(TEXT("not")))
			{
				const auto Child = Decide(N,Trace ? Path + TEXT(".not") : Path,Depth+1,Slot(Seed,97));
				return Child == ETruth::Yes ? ETruth::No : Child == ETruth::No ? ETruth::Yes : Child;
			}
			if (O.HasField(TEXT("chance"))) return Chance(O,Path,Seed);
			if (O.HasField(TEXT("each"))) return Each(O,Path,Depth,Seed);
			auto Left = Ask(C,O);
			if (!Left || Left->Type == EJson::Null) return Leaf(Path,O,ETruth::Unknown,{},C.VisibleQuestions != nullptr);
			FJsonObject Need;
			const auto Truth = Compare(O,Left,Path,Trace ? &Need : nullptr);
			Leaf(Path,O,Truth,Left);
			if (Trace && Need.Values.Num())
			{
				// A computed bound shows its value. The viewer had to be allowed to see that question too.
				auto& Row = *Trace->Last()->AsObject();
				for (const auto& Pair : Need.Values) Row.SetField(Pair.Key,Pair.Value);
			}
			return Truth;
		}
	};
	static ETruth Test(FESGContext& C, const FJsonObject& A, TArray<FValue>* Trace = nullptr)
	{
		TArray<FValue> Parts;
		FDecision Decision{C,Trace ? Trace : C.Trace ? &Parts : nullptr};
		auto When = A.TryGetField(TEXT("when"));
		NameIssuerIn(When,C.Issuer);
		const auto Truth = Decision.Decide(When,TEXT("when"),0,Slot(C.Slot,7));
		if (C.Trace && !Trace)
		{
			C.Remark(TEXT("when"),MakeShared<FJsonValueString>(Text(Truth)));
			C.Remark(TEXT("asked"),MakeShared<FJsonValueArray>(MoveTemp(Parts)));
		}
		return Truth;
	}
	static bool EvaluateQuestion(FESGContext& C, const FJsonObject& A)
	{
		TArray<FValue> Parts;
		const bool bExplain = C.Operation == TEXT("rule_explain");
		const auto Answer = Test(C,A,bExplain ? &Parts : nullptr);
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetStringField(TEXT("answer"),Text(Answer));
		if (bExplain) C.Output->SetArrayField(TEXT("parts"),Parts);
		return C.Error.IsEmpty();
	}
	bool Actions(FESGContext& C, const TArray<FValue>& Steps)
	{
		// The author of a plan wrote these steps, not the feature that happens to run them. So they carry no
		// rights of that feature, and what they add can be removed by any other authored step.
		TGuardValue<FString> Author(C.Module,TEXT("rules"));
		for (int32 I = 0; I < Steps.Num(); ++I)
		{
			if (!Steps[I] || Steps[I]->Type != EJson::Object) return C.Fail(TEXT("invalid_step"));
			const auto& Step = *Steps[I]->AsObject();
			TGuardValue<int32> At(C.ActiveStep,I+1);
			TGuardValue<uint32> Draws(C.Slot,Slot(C.Slot,I+1));
			const bool Branch = Step.HasField(TEXT("when")) && Str(Step,TEXT("do")) != TEXT("rule_evaluate") && Str(Step,TEXT("do")) != TEXT("rule_explain");
			if (!C.Run(Branch ? TEXT("rule_branch") : Str(Step,TEXT("do")),Step))
			{
				if (!C.FailedStep) C.FailedStep = I + 1;
				return false;
			}
		}
		return true;
	}
	static bool Branch(FESGContext& C, const FJsonObject& Step)
	{
		if (!Step.HasTypedField<EJson::Array>(TEXT("then")) || Step.HasField(TEXT("do")) ||
			(Step.HasField(TEXT("else")) && !Step.HasTypedField<EJson::Array>(TEXT("else")))) return C.Fail(TEXT("invalid_branch"));
		auto Decision = Test(C, Step);
		if (Decision == ETruth::Unknown) return C.Fail(TEXT("unknown"));
		TGuardValue<uint32> Draws(C.Slot,Slot(C.Slot,Decision == ETruth::Yes ? 1000 : 1001));
		return Actions(C, Arr(Step, Decision == ETruth::Yes ? TEXT("then") : TEXT("else")));
	}

	// Do the same steps for every member of a group or list, in the order of their IDs. All of them are one change
	// of the world, unless the author lets a refusal skip the member that it concerns.
	static bool EachMember(FESGContext& C, const FJsonObject& A)
	{
		const FString Name = Str(A,TEXT("group"));
		const auto Steps = A.TryGetField(TEXT("steps"));
		const auto Only = A.TryGetField(TEXT("only"));
		const bool bSkip = Bool(A,TEXT("skip_refused"));
		if (A.HasField(TEXT("group")) == A.HasField(TEXT("members")) || (A.HasField(TEXT("group")) && !Id(Name)) || !IdList(A,TEXT("members")) ||
			!Steps || Steps->Type != EJson::Array || Steps->AsArray().IsEmpty() || !OptionalFields(A,EJson::Boolean,{TEXT("skip_refused")}) ||
			!OptionalIntegers(A,{TEXT("roster")},0) || (A.HasField(TEXT("roster")) && Name.IsEmpty())) return C.Fail(TEXT("invalid_members"));
		TArray<FString> Members;
		for (const auto& V : Arr(A,TEXT("members"))) Members.Add(V->AsString());
		if (!Name.IsEmpty())
		{
			const auto* Rows = GroupRow(C,TEXT("groups"),Name);
			const auto* Roster = GroupRow(C,TEXT("rosters"),Name);
			if (!Rows) return C.Fail(TEXT("missing_group"));
			if (A.HasField(TEXT("roster")) && Int(A,TEXT("roster"),-1) != (Roster ? Int(*Roster,TEXT("version")) : 0)) return C.Fail(TEXT("stale_roster"));
			ESG::JsonKeys(Rows->Values, Members);
		}
		Members.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		TArray<FValue> Served;
		auto Refused = MakeShared<FJsonObject>();
		for (const FString& Member : Members)
		{
			TGuardValue<uint32> Draws(C.Slot,Slot(C.Slot,GetTypeHash(Member)));
			if (Only)
			{
				FJsonObject Question;
				auto When = Only;
				if (!BindMember(C,When,Member)) return false;
				Question.SetField(TEXT("when"),When);
				const auto Answer = Test(C,Question);
				if (!C.Error.IsEmpty()) return false;
				if (Answer == ETruth::Unknown && !bSkip) return C.Fail(TEXT("unknown"));
				if (Answer == ETruth::Unknown) Refused->SetStringField(Member,TEXT("unknown"));
				if (Answer != ETruth::Yes) continue;
			}
			auto Own = Steps;
			if (!BindMember(C,Own,Member)) return false;
			FString Refusal;
			if (!bSkip) { if (!Actions(C,Own->AsArray())) return false; }
			else if (!C.Attempt([&] { return Actions(C,Own->AsArray()); },Refusal))
			{
				// Nobody is skipped because the plan has no room left for the member.
				if (Refusal == TEXT("action_budget") || Refusal == TEXT("event_budget")) return C.Fail(Refusal);
				Refused->SetStringField(Member,Refusal);
				continue;
			}
			Served.Add(MakeShared<FJsonValueString>(Member));
		}
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetNumberField(TEXT("count"),Served.Num());
		C.Output->SetArrayField(TEXT("members"),Served);
		C.Output->SetObjectField(TEXT("refused"),Refused);
		return true;
	}

	// Replace every @role of a plan by the ID that the host bound to it. A role without a binding refuses the
	// plan before anything runs, also in an arm that would not be taken. @member belongs to a loop, and a name with
	// a dot such as @event.shop to the feature that runs the steps later.
	static bool BindRoles(FESGContext& C, FValue& V, const FJsonObject& Roles)
	{
		return FillNames(C,V,[&](const FString& Name, FValue& Out)
		{
			if (Name == TEXT("member") || Name.Contains(TEXT("."))) return true;
			const FString Value = Str(Roles,Name);
			if (Value.IsEmpty()) return C.Fail(TEXT("unbound_role_") + (Id(Name) ? Name : FString(TEXT("name"))));
			Out = MakeShared<FJsonValueString>(Value);
			return true;
		});
	}
	static bool Plan(FESGContext& C, const FJsonObject& P)
	{
		if (P.HasField(TEXT("bind")))
		{
			const auto* Roles = Obj(P,TEXT("bind"));
			if (!Roles || Roles->Values.Num() > 32) return C.Fail(TEXT("invalid_role"));
			for (const auto& Pair : Roles->Values)
				if (!Id(FString(*Pair.Key)) || FString(*Pair.Key) == TEXT("member") || FString(*Pair.Key) == TEXT("issuer") || !Id(Str(*Roles,FString(*Pair.Key)))) return C.Fail(TEXT("invalid_role"));
			auto Bound = MakeShared<FJsonObject>(P);
			Bound->RemoveField(TEXT("bind"));
			for (auto& Pair : Bound->Values) if (!BindRoles(C,Pair.Value,*Roles)) return false;
			// The bound copy takes the place of the page that the host sent.
			if (C.Page == &P) C.Page = &*Bound;
			return Plan(C,*Bound);
		}
		if (P.HasField(TEXT("when")) && Str(P,TEXT("do")) != TEXT("rule_evaluate") && Str(P,TEXT("do")) != TEXT("rule_explain"))
		{
			auto Decision = Test(C,P);
			if (Decision != ETruth::Yes) return C.Fail(Decision == ETruth::No ? TEXT("condition") : TEXT("unknown"));
		}
		if (P.HasTypedField<EJson::Array>(TEXT("do"))) return Actions(C, Arr(P,TEXT("do")));
		const FString Name = Str(P,TEXT("do"));
		if (Name.IsEmpty() || Name == TEXT("rule_plan")) return C.Fail(TEXT("invalid_plan"));
		return C.Run(Name,P);
	}

	static bool Page(FESGContext& C, const FJsonObject& A)
	{
		const auto& Units = Arr(A,TEXT("units"));
		const FString Stream = Str(A,TEXT("stream")), Source = Str(A,TEXT("source"));
		const int64 After = Int(A,TEXT("after"),-1), Total = Int(A,TEXT("total"),-1);
		if (&A != C.Page || !Id(Stream) || !Id(Source) || After < 0 || Units.IsEmpty() ||
			Units.Num() > 256 || Total < After + Units.Num()) return C.Fail(TEXT("invalid_page"));
		auto& Pages = Ensure(C.State(TEXT("rules")),TEXT("pages"));
		const auto* Prev = Obj(Pages,Stream);
		if (Prev && (Str(*Prev,TEXT("owner")) != C.Issuer || Str(*Prev,TEXT("source")) != Source ||
			Int(*Prev,TEXT("total")) != Total)) return C.Fail(TEXT("stream_conflict"));
		if (After != (Prev ? Int(*Prev,TEXT("through"),-1) : 0)) return C.Fail(TEXT("stale_cursor"));
		for (const auto& Unit : Units)
		{
			if (!Unit || Unit->Type != EJson::Object) return C.Fail(TEXT("invalid_page"));
			if (!C.Run(TEXT("rule_plan"),*Unit->AsObject())) return false;
		}
		const int64 Through = After + Units.Num();
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetStringField(TEXT("owner"),C.Issuer);
		C.Output->SetStringField(TEXT("source"),Source);
		C.Output->SetNumberField(TEXT("total"),Total);
		C.Output->SetNumberField(TEXT("through"),Through);
		C.Output->SetNumberField(TEXT("committed"),Units.Num());
		C.Output->SetBoolField(TEXT("more"),Through < Total);
		auto Cursor = Clone(*C.Output);
		if (Through == Total) Cursor->SetNumberField(TEXT("closed_at"),C.Now);
		Ensure(C.State(TEXT("rules")),TEXT("pages")).SetObjectField(Stream,Cursor);
		return true;
	}

	// Projects issue leases through trusted host plans. A revoked row is a tombstone so
	// an old offer cannot become valid when the same permission is granted again.
	static bool Permission(FESGContext& C, const FJsonObject& A)
	{
		const FString Key=Str(A,TEXT("permit")), Verb=Str(A,TEXT("verb")), Target=Str(A,TEXT("target"));
		const int64 Version=Int(A,TEXT("version")), Revision=Int(A,TEXT("revision"),-1);
		if (!Id(Key) || !Id(Verb) || !Id(Target) || Version<1 || Revision<0) return C.Fail(TEXT("invalid_permission"));
		auto& Grants=Ensure(C.State(TEXT("rules")),TEXT("permissions"));
		const auto* Old=Obj(Grants,Key);
		if (C.Operation == TEXT("rule_permission"))
		{
			if (C.bResolvedIntent) return C.Fail(TEXT("permission_denied"));
			const FString Member=Str(A,TEXT("member"));
			const int64 Until=Int(A,TEXT("until"),-1);
			if (!Id(Member) || !A.HasTypedField<EJson::Boolean>(TEXT("allow")) || Revision>=Exact ||
				!OptionalIntegers(A,{TEXT("until")},0) || (Bool(A,TEXT("allow")) && Until<=C.Now))
				return C.Fail(TEXT("invalid_permission"));
			if (Revision != (Old ? Int(*Old,TEXT("revision"),-1) : 0)) return C.Fail(TEXT("stale_permission"));
			if (Old && (Member != Str(*Old,TEXT("member")) || Target != Str(*Old,TEXT("target")) ||
				Verb != Str(*Old,TEXT("verb")) || Version < Int(*Old,TEXT("version"))))
				return C.Fail(TEXT("permission_conflict"));
			auto Grant=Clone(A);
			Grant->SetNumberField(TEXT("revision"),Revision+1);
			if (!Bool(A,TEXT("allow"))) Grant->SetNumberField(TEXT("closed_at"),C.Now);
			Grants.SetObjectField(Key,Grant);
			C.Output->SetNumberField(TEXT("revision"),Revision+1);
			return true;
		}
		if (!Old || C.Issuer != Str(*Old,TEXT("member")) || Target != Str(*Old,TEXT("target")) ||
			Verb != Str(*Old,TEXT("verb")) || !Bool(*Old,TEXT("allow"))) return C.Fail(TEXT("permission_denied"));
		if (Revision != Int(*Old,TEXT("revision")) || Version != Int(*Old,TEXT("version"))) return C.Fail(TEXT("stale_permission"));
		if (C.Now >= Int(*Old,TEXT("until"))) return C.Fail(TEXT("permission_expired"));
		C.Output->SetBoolField(TEXT("value"),true);
		return true;
	}

	static bool Delivery(FESGContext& C, const FJsonObject& A)
	{
		auto& Box = Ensure(C.State(TEXT("rules")),TEXT("outbox"));
		const FString Key = Str(A,TEXT("delivery")), Op = C.Operation;
		if (!Id(Key)) return C.Fail(TEXT("invalid_delivery"));
		if (Op == TEXT("rule_enqueue"))
		{
			if (Box.HasField(Key) || !Obj(A,TEXT("payload")) || !OptionalFields(A,EJson::Boolean,{TEXT("idempotent")}) ||
				!OptionalIds(A,{TEXT("provider")}) || !OptionalIntegers(A,{TEXT("version")},1) ||
				A.HasField(TEXT("provider")) != A.HasField(TEXT("version")) || A.HasField(TEXT("evidence")))
				return C.Fail(TEXT("invalid_delivery"));
			auto Entry = Clone(A);
			Entry->SetStringField(TEXT("status"),TEXT("pending"));
			Entry->SetNumberField(TEXT("attempt"),0);
			Box.SetObjectField(Key,Entry);
		}
		if (!Box.HasField(Key)) return C.Fail(TEXT("missing_delivery"));
		auto& Entry = Ensure(Box,Key);
		const FString Status = Str(Entry,TEXT("status"));
		const int64 Attempt = Int(Entry,TEXT("attempt"));
		if (Op != TEXT("rule_delivery") && Entry.HasField(TEXT("provider")) &&
			(Str(Entry,TEXT("provider")) != Str(A,TEXT("provider")) || Int(Entry,TEXT("version")) != Int(A,TEXT("version"))))
			return C.Fail(TEXT("provider_mismatch"));
		if (Op == TEXT("rule_dispatch"))
		{
			if (Status != TEXT("pending") && !(Status == TEXT("sending") && Bool(Entry,TEXT("idempotent"))))
				return C.Fail(TEXT("reconcile_first"));
			if (Attempt >= Exact) return C.Fail(TEXT("delivery_limit"));
			Entry.RemoveField(TEXT("evidence"));
			Entry.SetStringField(TEXT("status"),TEXT("sending"));
			Entry.SetNumberField(TEXT("attempt"),Attempt+1);
		}
		if (Op == TEXT("rule_ambiguous"))
		{
			if (Status != TEXT("sending") || Int(A,TEXT("attempt")) != Attempt) return C.Fail(TEXT("stale_delivery"));
			Entry.SetStringField(TEXT("status"),TEXT("unresolved"));
		}
		if (Op == TEXT("rule_reconcile"))
		{
			if ((Status != TEXT("sending") && Status != TEXT("unresolved")) || Int(A,TEXT("attempt")) != Attempt ||
				!A.HasTypedField<EJson::Boolean>(TEXT("delivered"))) return C.Fail(TEXT("stale_delivery"));
			if (Status == TEXT("unresolved") || A.HasField(TEXT("evidence")))
			{
				const FString Evidence=Str(A,TEXT("evidence"));
				if (!Id(Evidence)) return C.Fail(TEXT("missing_evidence"));
				Entry.SetStringField(TEXT("evidence"),Evidence);
			}
			Entry.SetStringField(TEXT("status"),Bool(A,TEXT("delivered")) ? TEXT("sent") : TEXT("pending"));
			if (Bool(A,TEXT("delivered"))) Entry.SetNumberField(TEXT("closed_at"),C.Now);
		}
		C.Output = Clone(Entry);
		return true;
	}
	/** Refuse with a reason of the author, for example in the else arm of a check. */
	static bool Refuse(FESGContext& C, const FJsonObject& A) { return C.Fail(Str(A,TEXT("reason"))); }
	static bool Emit(FESGContext& C, const FJsonObject& A)
	{
		auto Payload = Clone(A);
		for (const TCHAR* Field : {TEXT("do"),TEXT("when")}) Payload->RemoveField(Field);
		// Names with a tilde are marks of the system, such as the depth of a chain of triggers. An underline begins a note.
		for (const auto& Pair : A.Values)
		{
			if (FString(*Pair.Key).StartsWith(TEXT("~"))) return C.Fail(TEXT("invalid_event"));
			if (FString(*Pair.Key).StartsWith(TEXT("_"))) Payload->RemoveField(FString(*Pair.Key));
		}
		C.EmitOwned(Str(A,TEXT("event")),Payload);
		return C.Error.IsEmpty();
	}
	static bool Times(FESGContext& C, const FJsonObject& A)
	{
		const FString Event = Str(A,TEXT("event"));
		if (Restricted(C)) return C.Fail(TEXT("private"));
		if (!Held(C,TEXT("event_types"),Event)) return C.Fail(TEXT("unknown_event"));
		const auto* Total = Held(C,TEXT("totals"),Event + TEXT("/~/all"));
		C.Output->SetNumberField(TEXT("value"),Total ? Int(*Total,TEXT("quantity")) : 0);
		C.Output->SetNumberField(TEXT("times"),Total ? Int(*Total,TEXT("events")) : 0);
		return true;
	}
}

void RegisterESGDay();
void RegisterESGEvidence();
void RegisterESGScheduler();
void RegisterESGWorldFacts();
void RegisterESGRules()
{
	RegisterESGEvidence();
	RegisterESGScheduler();
	RegisterESGDay();
	RegisterESGWorldFacts();
	FESGContext::Register(TEXT("rules"), TEXT("rule_fact"), &ESG::Fact, TEXT("owner:id? key:id? fact:id? value:int? add:int? clear:bool? clamp:bool? min:int? max:int? at_least:int? at_most:int? version:int? > value:int version:int? owner:id? key:id? before:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_read"), &ESG::Fact, TEXT("ask owner:id? key:id? fact:id? > value:int version:int? owner:id? key:id? before:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_change"), &ESG::Fact, TEXT("amount:int owner:id? key:id? fact:id? min:int? max:int? at_least:int? at_most:int? version:int? > value:int version:int? owner:id? key:id? before:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_check"), &ESG::Fact, TEXT("owner:id? key:id? fact:id? min:int? max:int? at_least:int? at_most:int? > value:int version:int? owner:id? key:id? before:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_fact_define"), &ESG::DefineFact, TEXT("host key:id revision:int? remove:bool? type:int|text? default:any? min:int? max:int? writer:id? visible:host|holder|all? versioned:bool? travels:replace|max|min? holder:player|group|world? > revision:int"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_carry_facts"), &ESG::CarryFacts, TEXT("host owner:id facts:object? words:object? clear:ids? > count:int cut:object?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_word"), &ESG::Word, TEXT("ask owner:id? key:id? fact:id? value:text? clear:bool? version:int? > value:text version:int? owner:id? key:id?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_group"), &ESG::Group, TEXT("ask group:id member:id? joined:bool? role:id? roster:int? > value:bool count:int? roster:int? role:id?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_members"), &ESG::Group, TEXT("ask group:id member:id? > value:int count:int? roster:int? role:id?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_group_define"), &ESG::DefineGroup, TEXT("host group:id revision:int capacity:count? kind:id? exclusive:bool? roles:ids? visible:members|all|host? > revision:int"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_group_close"), &ESG::DefineGroup, TEXT("host group:id generation:int? > group:id count:int generation:int"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_count"), &ESG::Count, TEXT("ask event:id after:int? filter:object? > count:int"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_plan"), &ESG::Plan);
	FESGContext::Register(TEXT("rules"), TEXT("rule_branch"), &ESG::Branch);
	FESGContext::Register(TEXT("rules"), TEXT("rule_each"), &ESG::EachMember, TEXT("steps:steps group:id? members:ids? only:condition? roster:int? skip_refused:bool? > count:int members:ids refused:object"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_evaluate"), &ESG::EvaluateQuestion, TEXT("when:condition > answer:id"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_explain"), &ESG::EvaluateQuestion, TEXT("when:condition > answer:id parts:array"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_page"), &ESG::Page, TEXT("stream:id source:id after:int total:count units:steps > owner:id source:id total:int through:int committed:int more:bool"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_permission"), &ESG::Permission, TEXT("host permit:id member:id verb:id target:id version:count revision:int allow:bool until:int? > revision:int"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_require"), &ESG::Permission, TEXT("permit:id verb:id target:id version:count revision:int > value:bool"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_ambiguous"), &ESG::Delivery, TEXT("delivery:id attempt:int provider:id? version:count? > delivery:id status:id attempt:int payload:object idempotent:bool? provider:id? version:int? evidence:id? closed_at:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_enqueue"), &ESG::Delivery, TEXT("delivery:id payload:object idempotent:bool? provider:id? version:count? > delivery:id status:id attempt:int payload:object idempotent:bool? provider:id? version:int? evidence:id? closed_at:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_dispatch"), &ESG::Delivery, TEXT("delivery:id provider:id? version:count? > delivery:id status:id attempt:int payload:object idempotent:bool? provider:id? version:int? evidence:id? closed_at:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_reconcile"), &ESG::Delivery, TEXT("delivery:id attempt:int delivered:bool evidence:id? provider:id? version:count? > delivery:id status:id attempt:int payload:object idempotent:bool? provider:id? version:int? evidence:id? closed_at:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_delivery"), &ESG::Delivery, TEXT("delivery:id > delivery:id status:id attempt:int payload:object idempotent:bool? provider:id? version:int? evidence:id? closed_at:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_refuse"), &ESG::Refuse, TEXT("reason:id"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_emit"), &ESG::Emit, TEXT("event:id ..."));
	FESGContext::Register(TEXT("rules"), TEXT("rule_times"), &ESG::Times, TEXT("ask event:id > value:int times:int"));
}
