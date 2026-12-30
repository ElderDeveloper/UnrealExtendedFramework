// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectState.h"
#include "ESGTransfer.h"
#include "Hash/CityHash.h"

// What a character takes along to another world, and effects of somebody who has no attributes yet.
namespace ESGEffects
{
/** More of them do not travel. The others stay where they are. */
static constexpr int32 MaxLuggage = 512;

/** Effects that travel with their owner. Grants of items follow from the inventory there, and what a place of this
 * world supplies stays with the place. */
static bool Travels(FEffects& E, const FJsonObject& M, const FJsonObject* Query, bool bDeclared)
{
	if (Bool(M,TEXT("equipment_grant")) || M.HasField(TEXT("set")) || (bDeclared && !Bool(E.ProgramOf(M),TEXT("travels")))) return false;
	return !Query || Query->Values.IsEmpty() || E.Match(*Query,M) == 1;
}

/** Does an effect give or take numbers? Those need somebody with attributes. */
static bool NeedsBody(const FJsonObject& D) { return !Arr(D,TEXT("while_active")).IsEmpty() || !Arr(D,TEXT("on_tick")).IsEmpty(); }

/** Beats that somebody without a body has missed. They are over, and the rhythm stays. */
static void SkipBeats(FJsonObject& M, int64 Now)
{
	const int64 Period = Int(M,TEXT("period")), Next = Int(M,TEXT("next"),MAX_int64);
	if (Period < 1 || Next >= Now) return;
	const int64 Missed = (Now - Next + Period - 1) / Period;
	M.SetNumberField(TEXT("next"),Next + Missed * Period);
	M.SetNumberField(TEXT("ordinal"),Int(M,TEXT("ordinal")) + Missed);
}

/** Members of an owner as rows: what runs, and what waits for a body. In the order of their admission. */
static TArray<FRow> Belongings(const FEffects& E, const FString& Owner)
{
	TArray<FRow> Rows;
	for (const FString& Handle : E.Ordered(Owner)) Rows.Add(MakeShared<FJsonObject>(*E.Member(Handle)));
	if (const auto* Waits = E.Find(TEXT("arrivals"),Owner))
		for (const auto& V : Arr(*Waits,TEXT("effects")))
			if (V->Type == EJson::Object && Obj(*V->AsObject(),TEXT("program")))
			{
				auto M = MakeShared<FJsonObject>(*V->AsObject());
				SkipBeats(*M,E.Time(*M));
				Rows.Add(M);
			}
	Rows.StableSort([](const FRow& L, const FRow& R) { return Int(*L,TEXT("sequence")) < Int(*R,TEXT("sequence")); });
	return Rows;
}

FRow Packet(FEffects& E, const FString& Owner, const FJsonObject* Query, bool bDeclared, bool bHome, FList* Left)
{
	FList Effects;
	for (const FRow& M : Belongings(E,Owner))
	{
		const FString Handle = Str(*M,TEXT("handle"));
		const int64 Base = Int(*M,TEXT("paused_at"),E.Time(*M));
		const bool bOver = M->HasField(TEXT("end")) && Int(*M,TEXT("end")) <= Base;
		if (bOver || !Travels(E,*M,Query,bDeclared) || Effects.Num() >= MaxLuggage)
		{
			if (Left && !Bool(*M,TEXT("equipment_grant")) && E.Member(Handle)) Left->Add(MakeShared<FJsonValueString>(Handle));
			continue;
		}
		auto Row = MakeShared<FJsonObject>();
		for (const TCHAR* K : {TEXT("effect"),TEXT("level"),TEXT("copies"),TEXT("strength"),TEXT("inputs"),TEXT("seed"),TEXT("random_version"),TEXT("snapshots"),TEXT("origin_labels"),TEXT("tags"),TEXT("labels"),TEXT("origin"),TEXT("source"),
			TEXT("source_kind"),TEXT("grant"),TEXT("others"),TEXT("components"),TEXT("calculated"),TEXT("period"),TEXT("duration"),TEXT("ordinal"),TEXT("use")})
			if (M->HasField(K)) Row->SetField(K,ESG::Clone(M->TryGetField(K)));
		Row->SetStringField(TEXT("was"),Handle);
		Row->SetObjectField(TEXT("program"),Clone(E.ProgramOf(*M)));
		if (M->HasField(TEXT("end"))) Row->SetNumberField(TEXT("remaining"),Int(*M,TEXT("end")) - Base);
		if (M->HasField(TEXT("next"))) Row->SetNumberField(TEXT("next_in_ms"),FMath::Max<int64>(0,Int(*M,TEXT("next")) - Base));
		// The people of the home world, as this effect has met them. Another world only carries that along.
		if (const auto* Roles = Obj(*M,bHome ? TEXT("bindings") : TEXT("home_roles")))
			for (const auto& Pair : Roles->Values) if (FString(*Pair.Key) != TEXT("owner") && Int(*Roles,FString(*Pair.Key)) > 0) Ensure(*Row,TEXT("home_roles")).SetField(FString(*Pair.Key),Pair.Value);
		Effects.Add(MakeShared<FJsonValueObject>(Row));
	}
	auto Out = MakeShared<FJsonObject>();
	Out->SetNumberField(TEXT("version"),1);
	Out->SetArrayField(TEXT("effects"),Effects);
	if (const auto* Row = E.Find(TEXT("cooldowns"),Owner); Row && Int(*Row,TEXT("generation")) == E.GenerationOf(Owner))
		if (const auto* Rests = Obj(*Row,TEXT("rests")))
			for (const auto& Pair : Rests->Values)
				if (const int64 Rest = Pair.Value->Type == EJson::Number ? int64(Pair.Value->AsNumber()) - E.C.Now : 0; Rest > 0) Ensure(*Out,TEXT("rests")).SetNumberField(Pair.Key,Rest);
	return Out;
}

bool Export(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	const FReading Reading(C);
	FEffects E(C);
	const FString Owner = Str(A,TEXT("owner"));
	const auto* Query = Obj(A,TEXT("query"));
	FString Field;
	if (!Id(Owner) || (A.HasField(TEXT("generation")) && E.GenerationOf(Owner) != Int(A,TEXT("generation"),-1))) return C.Fail(TEXT("stale_owner"));
	if ((A.HasField(TEXT("query")) && !Query) || (Query && !Query->Values.IsEmpty() && !CheckCondition(*Query,Field))) return C.Fail(TEXT("invalid_filter"));
	// A packet shows one settled moment.
	if (E.NextDue(E.Parked()) <= C.Now) return E.Wait();
	FList Left;
	const auto Found = Packet(E,Owner,Query,Bool(A,TEXT("declared")),Bool(A,TEXT("home")),&Left);
	C.Output->SetNumberField(TEXT("count"),Arr(*Found,TEXT("effects")).Num());
	C.Output->SetObjectField(TEXT("packet"),Found);
	C.Output->SetArrayField(TEXT("left"),Left);
	return true;
}

/** How somebody can receive effects now. Another try is only worth it when this has changed. */
static FString BodyOf(const FEffects& E, const FString& Owner)
{
	const auto* Row = E.Target(Owner);
	const auto* Fields = Row ? Obj(*Row,TEXT("attributes")) : nullptr;
	return LexToString(E.GenerationOf(Owner)) + TEXT("/") + LexToString(Fields ? Fields->Values.Num() : 0);
}

bool FEffects::CanUnload(const FString& Owner) const
{
	const auto* Row = Find(TEXT("arrivals"),Owner);
	return Row && !Arr(*Row,TEXT("effects")).IsEmpty() && (Row->HasField(TEXT("pending")) || Str(*Row,TEXT("tried")) != BodyOf(*this,Owner));
}

// Each effect on its own. One that cannot be laid down keeps its place in the list with the reason. Its time goes on, and it
// leaves with its owner as it came. What does not fit into this plan is laid down by the next wakes.
bool FEffects::Unload(const FString& Owner)
{
	const auto* Saved = Find(TEXT("arrivals"),Owner);
	if (!Saved || Arr(*Saved,TEXT("effects")).IsEmpty()) return true;
	const auto Row = Clone(*Saved);
	const int64 Generation = GenerationOf(Owner);
	FList Rest;
	bool bStop = false;
	for (const auto& V : Arr(*Row,TEXT("effects")))
	{
		// A row that nobody can read any more is nothing that could be laid down.
		if (V->Type != EJson::Object || !Obj(*V->AsObject(),TEXT("program"))) continue;
		const auto M = Clone(*V->AsObject());
		const FString Handle = Str(*M,TEXT("handle")), Effect = Str(*M,TEXT("effect"));
		if (Handle.IsEmpty() || Member(Handle)) continue;
		if (bStop) { Rest.Add(V); continue; }
		const auto& D = *Obj(*M,TEXT("program"));
		FString Refusal;
		if (!KnowsClock(Str(*M,TEXT("clock")))) Refusal = TEXT("unknown_calendar");
		else
		{
			const int64 Now = Time(*M);
			if (M->HasField(TEXT("standing")))
			{
				// Its calendar did not exist here until now, so none of its time has passed.
				for (const TCHAR* K : {TEXT("end"),TEXT("next")}) if (M->HasField(K)) M->SetNumberField(K,Int(*M,K) + Now);
				M->RemoveField(TEXT("standing"));
			}
			// It ran out while it waited.
			if (M->HasField(TEXT("end")) && Int(*M,TEXT("end")) <= Now && !M->HasField(TEXT("paused_at"))) continue;
			SkipBeats(*M,Now);
			if (!Generation && NeedsBody(D)) Refusal = TEXT("owner_missing");
			else if (Yields()) { bStop = true; Rest.Add(V); continue; }
			else
			{
				Piece(true,bStop,[&]
				{
					const auto Next = Clone(*M);
					for (const TCHAR* K : {TEXT("reason"),TEXT("was")}) Next->RemoveField(K);
					// The same definition is shared again. Another version runs to its end as it began.
					const auto* Known = Definition(Effect);
					auto Plain = [](const FJsonObject& P) { auto Copy = MakeShared<FJsonObject>(P); for (const TCHAR* K : {TEXT("revision"),TEXT("users")}) Copy->RemoveField(K); return Copy; };
					if (Known && Same(FJsonValueObject(Plain(*Known)),FJsonValueObject(Plain(D))))
					{
						Next->SetNumberField(TEXT("pin"),Int(*Known,TEXT("revision")));
						Next->RemoveField(TEXT("program"));
					}
					const auto* Policy = StackingOf(ProgramOf(*Next));
					const FString By = Policy ? Str(*Policy,TEXT("by"),TEXT("target")) : FString(TEXT("none"));
					FString Group = Owner + TEXT("/") + LexToString(Generation) + TEXT("/") + Effect;
					if (By == TEXT("none")) Group += TEXT("/") + Handle;
					if (By == TEXT("origin")) Group += TEXT("/") + Str(*Next,TEXT("origin"));
					if (By == TEXT("source")) Group += TEXT("/") + Provider() + TEXT("/") + Str(*Next,TEXT("source")) + TEXT("/") + Str(*Next,TEXT("grant")) + (Next->HasField(TEXT("source_kind")) ? TEXT("/") + Str(*Next,TEXT("source_kind")) : FString());
					Next->SetStringField(TEXT("group"),Group);
					Next->SetStringField(TEXT("cue_group"),Handle);
					if (Generation) Next->SetNumberField(TEXT("generation"),Generation); else Next->RemoveField(TEXT("generation"));
					auto& Bindings = Ensure(*Next,TEXT("bindings"));
					Bindings.SetNumberField(TEXT("owner"),Generation);
					for (const TCHAR* Role : {TEXT("origin"),TEXT("source")}) if (Str(*Next,Role) == Owner) Bindings.SetNumberField(Role,Generation);
					if (const auto* Others = Obj(*Next,TEXT("others"))) for (const auto& Pair : Others->Values) if (Str(*Others,FString(*Pair.Key)) == Owner) Bindings.SetNumberField(FString(*Pair.Key),Generation);
					Next->SetBoolField(TEXT("follows"),IsLiving(ProgramOf(*Next)));
					if (!Return(*this,Next,Now)) return false;
					Event(TEXT("effect_restored"),*Member(Handle),C.Now);
					return true;
				},[&](const FString& Why) { Refusal = Why; });
				if (!C.Error.IsEmpty()) return false;
				if (bStop) { Rest.Add(V); continue; }
				if (Refusal.IsEmpty()) continue;
			}
		}
		auto Kept = MakeShared<FJsonObject>(*V->AsObject());
		Kept->SetStringField(TEXT("reason"),Refusal);
		Rest.Add(MakeShared<FJsonValueObject>(Kept));
	}
	if (Rest.IsEmpty()) Row->RemoveField(TEXT("effects")); else Row->SetArrayField(TEXT("effects"),Rest);
	if (Rest.IsEmpty()) Row->RemoveField(TEXT("tried")); else Row->SetStringField(TEXT("tried"),BodyOf(*this,Owner));
	if (bStop) Row->SetNumberField(TEXT("pending"),C.Now); else Row->RemoveField(TEXT("pending"));
	if (Generation && !Int(*Row,TEXT("generation"))) Row->SetNumberField(TEXT("generation"),Generation);
	Table(TEXT("arrivals")).SetObjectField(Owner,Row);
	bQueueMoved = true;
	return true;
}

/** Makes the travelling effects of an owner equal to a packet, at the beginning of a visit and on the way home. */
bool Arrive(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	if (!E.Barrier()) return false;
	const FString Owner = Str(A,TEXT("owner"));
	const auto* Given = Obj(A,TEXT("packet"));
	const auto* Names = Obj(A,TEXT("ids"));
	const auto* Query = Obj(A,TEXT("query"));
	const bool bDeclared = Bool(A,TEXT("declared")), bHome = Bool(A,TEXT("home"));
	FString Field;
	if (!Id(Owner) || (A.HasField(TEXT("generation")) && E.GenerationOf(Owner) != Int(A,TEXT("generation"),-1))) return C.Fail(TEXT("stale_owner"));
	if (!Given || Int(*Given,TEXT("version")) != 1 || !Given->HasTypedField<EJson::Array>(TEXT("effects")) || Arr(*Given,TEXT("effects")).Num() > MaxLuggage || (A.HasField(TEXT("ids")) && !Names) ||
		(Query && !Query->Values.IsEmpty() && !CheckCondition(*Query,Field))) return C.Fail(TEXT("invalid_packet"));
	for (const auto& V : Arr(*Given,TEXT("effects")))
	{
		const auto* Row = V->Type == EJson::Object ? V->AsObject().Get() : nullptr;
		const auto* Brought = Row ? Obj(*Row,TEXT("program")) : nullptr;
		if (!Brought || !Id(Str(*Row,TEXT("effect"))) || !OptionalIntegers(*Row,{TEXT("remaining"),TEXT("period"),TEXT("duration")},1) || !OptionalIntegers(*Row,{TEXT("next_in_ms"),TEXT("ordinal")},0) ||
			!CheckProgram(C,*Brought,true) || Lifetime(*Brought) == TEXT("instant")) { C.Error.Reset(); return C.Fail(TEXT("invalid_packet")); }
	}
	const int64 Generation = E.GenerationOf(Owner);
	const FString Text = Json(*Given);
	const FString Stamp = FString::Printf(TEXT("%016llx"),CityHash64(reinterpret_cast<const char*>(*Text),Text.Len() * sizeof(TCHAR)));
	auto Answer = [&](int32 Count)
	{
		int32 Waiting = 0;
		auto Refused = MakeShared<FJsonObject>();
		if (const auto* Row = E.Find(TEXT("arrivals"),Owner))
			for (const auto& V : Arr(*Row,TEXT("effects")))
			{
				if (V->Type != EJson::Object) continue;
				const auto& M = *V->AsObject();
				++Waiting;
				if (M.HasField(TEXT("reason"))) Refused->SetStringField(Str(M,TEXT("was"),Str(M,TEXT("handle"))),Str(M,TEXT("reason")));
			}
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetNumberField(TEXT("count"),Count);
		C.Output->SetNumberField(TEXT("waiting"),Waiting);
		C.Output->SetObjectField(TEXT("refused"),Refused);
		return true;
	};
	const auto* Before = E.Find(TEXT("arrivals"),Owner);
	const int32 Count = Arr(*Given,TEXT("effects")).Num();
	// The same luggage again, for the same life. It is unpacked already, and its time has gone on since.
	if (Before && Str(*Before,TEXT("packet")) == Stamp && Int(*Before,TEXT("generation")) == Generation) return Answer(Count);
	TArray<FString> Leaving;
	for (const FString& Handle : E.Ordered(Owner)) if (Travels(E,*E.Hold(Handle),Query,bDeclared)) Leaving.Add(Handle);
	FList Kept;
	if (Before) for (const auto& V : Arr(*Before,TEXT("effects"))) if (V->Type == EJson::Object && !Travels(E,*V->AsObject(),Query,bDeclared)) Kept.Add(V);
	const auto Work = E.Chore(TEXT("move"),Owner,Leaving);
	Work->SetStringField(TEXT("why"),TEXT("moved"));
	if (!E.Do(Work)) return false;
	auto Row = MakeShared<FJsonObject>();
	auto Local = [&](const FString& Name) { return Names && Names->HasField(Name) ? Str(*Names,Name) : Name; };
	for (const auto& V : Arr(*Given,TEXT("effects")))
	{
		const auto& Brought = *V->AsObject();
		const int64 Order = E.Following(TEXT("sequence"));
		const FString Handle = TEXT("effect_") + LexToString(Order);
		E.Head().SetNumberField(TEXT("sequence"),Order);
		auto M = MakeShared<FJsonObject>();
		for (const TCHAR* K : {TEXT("effect"),TEXT("level"),TEXT("copies"),TEXT("strength"),TEXT("inputs"),TEXT("seed"),TEXT("random_version"),TEXT("snapshots"),TEXT("origin_labels"),TEXT("tags"),TEXT("labels"),TEXT("source_kind"),TEXT("grant"),TEXT("components"),
			TEXT("calculated"),TEXT("period"),TEXT("duration"),TEXT("ordinal"),TEXT("use"),TEXT("was"),TEXT("program")})
			if (Brought.HasField(K)) M->SetField(K,ESG::Clone(Brought.TryGetField(K)));
		for (const TCHAR* K : {TEXT("origin"),TEXT("source")}) if (Brought.HasField(K)) M->SetStringField(K,Local(Str(Brought,K)));
		if (const auto* Others = Obj(Brought,TEXT("others"))) for (const auto& Pair : Others->Values) Ensure(*M,TEXT("others")).SetStringField(Pair.Key,Local(Pair.Value->AsString()));
		M->SetStringField(TEXT("handle"),Handle);
		M->SetStringField(TEXT("owner"),Owner);
		M->SetNumberField(TEXT("sequence"),Order);
		const auto& D = *Obj(*M,TEXT("program"));
		if (D.HasField(TEXT("clock"))) M->SetField(TEXT("clock"),D.TryGetField(TEXT("clock")));
		// Whoever stayed behind is nobody here, even if somebody else has that name. At home they are known again.
		const auto* Known = Obj(Brought,TEXT("home_roles"));
		auto Bind = [&](const FString& Role, const FString& Then)
		{
			int64 Life = Names && Names->HasField(Then) ? E.GenerationOf(Local(Then)) : 0;
			if (bHome && Known && Int(*Known,Role) > 0 && Int(*Known,Role) == E.GenerationOf(Then)) Life = Int(*Known,Role);
			Ensure(*M,TEXT("bindings")).SetNumberField(Role,Life);
		};
		for (const TCHAR* K : {TEXT("origin"),TEXT("source")}) if (Brought.HasField(K)) Bind(K,Str(Brought,K));
		if (const auto* Others = Obj(Brought,TEXT("others"))) for (const auto& Pair : Others->Values) Bind(FString(*Pair.Key),Pair.Value->AsString());
		if (Known && !bHome) M->SetObjectField(TEXT("home_roles"),Clone(*Known));
		// A calendar that this world does not have stands still.
		const bool bStands = !E.KnowsClock(Str(*M,TEXT("clock")));
		const int64 Now = bStands ? 0 : E.Time(*M);
		if (bStands) M->SetBoolField(TEXT("standing"),true);
		if (Brought.HasField(TEXT("remaining"))) M->SetNumberField(TEXT("end"),Now + Int(Brought,TEXT("remaining")));
		if (Brought.HasField(TEXT("next_in_ms")) && M->HasField(TEXT("period"))) M->SetNumberField(TEXT("next"),Now + Int(Brought,TEXT("next_in_ms")));
		Kept.Add(MakeShared<FJsonValueObject>(M));
	}
	if (!Kept.IsEmpty()) Row->SetArrayField(TEXT("effects"),Kept);
	// The packet says everything about rests, unless somebody has asked for a part of the effects only.
	const auto* Rests = Obj(*Given,TEXT("rests"));
	if (Rests || !Query) E.Erase(TEXT("cooldowns"),Owner);
	if (Rests)
	{
		auto Resting = MakeShared<FJsonObject>();
		Resting->SetNumberField(TEXT("generation"),Generation);
		for (const auto& Pair : Rests->Values)
			if (Id(FString(*Pair.Key)) && Pair.Value->Type == EJson::Number && Pair.Value->AsNumber() > 0 && Pair.Value->AsNumber() <= MAX_int32) Ensure(*Resting,TEXT("rests")).SetNumberField(FString(*Pair.Key),C.Now + FMath::FloorToInt64(Pair.Value->AsNumber()));
		if (Resting->HasField(TEXT("rests"))) E.Table(TEXT("cooldowns")).SetObjectField(Owner,Resting);
	}
	if (Row->HasField(TEXT("effects")) || Count || Rests)
	{
		Row->SetNumberField(TEXT("at"),C.Now);
		Row->SetNumberField(TEXT("generation"),Generation);
		Row->SetStringField(TEXT("packet"),Stamp);
		// Whoever still leaves would stand in the way.
		if (Work->HasField(TEXT("handles"))) Row->SetNumberField(TEXT("pending"),C.Now);
		E.Table(TEXT("arrivals")).SetObjectField(Owner,Row);
		E.bQueueMoved = true;
		if (!Work->HasField(TEXT("handles")) && !E.Unload(Owner)) return false;
	}
	else E.Erase(TEXT("arrivals"),Owner);
	if (!E.Reconcile()) return false;
	E.Index();
	return Answer(Count);
}

bool FEffects::Adopt(const FString& Owner)
{
	const int64 Generation = GenerationOf(Owner);
	if (!Generation) return true;
	auto IsNew = [&](const FJsonObject* Row) { return Row && !Int(*Row,TEXT("generation")); };
	TMap<FString,FString> Groups;
	for (const FString& Handle : Ordered(Owner))
	{
		if (!IsNew(Member(Handle))) continue;
		auto& M = Edit(Handle);
		const FString Group = Str(M,TEXT("group"));
		TArray<FString> Parts;
		Group.ParseIntoArray(Parts,TEXT("/"),false);
		if (Parts.Num() > 2) Parts[1] = LexToString(Generation);
		Groups.Add(Group,FString::Join(Parts,TEXT("/")));
		M.SetStringField(TEXT("group"),Groups[Group]);
		M.SetNumberField(TEXT("generation"),Generation);
		if (const auto* Bindings = Obj(M,TEXT("bindings")); Bindings && Bindings->HasField(TEXT("owner"))) Ensure(M,TEXT("bindings")).SetNumberField(TEXT("owner"),Generation);
	}
	TArray<FString> Touched;
	for (const auto& Pair : Groups)
	{
		Touched.Add(Pair.Value);
		const auto* Row = Find(TEXT("groups"),Pair.Key);
		if (!Row || Pair.Key == Pair.Value) continue;
		// Somebody can have begun the same group in this plan already.
		auto Next = Clone(*Row);
		auto Names = Arr(*Next,TEXT("members"));
		if (const auto* Present = Find(TEXT("groups"),Pair.Value)) for (const auto& V : Arr(*Present,TEXT("members"))) if (V->Type == EJson::String && !Has(Names,V->AsString())) Names.Add(V);
		Next->SetArrayField(TEXT("members"),Names);
		Next->SetNumberField(TEXT("generation"),Generation);
		Erase(TEXT("groups"),Pair.Key);
		Table(TEXT("groups")).SetObjectField(Pair.Value,Next);
		SaveGroup(Pair.Value);
	}
	for (const TCHAR* Name : {TEXT("labels"),TEXT("cooldowns"),TEXT("sessions")})
		if (IsNew(Find(Name,Owner))) Ensure(Table(Name),Owner).SetNumberField(TEXT("generation"),Generation);
	if (const auto* Marks = Family(TEXT("away")); Marks && Marks->HasField(Owner) && !Int(*Marks,Owner)) Table(TEXT("away")).SetNumberField(Owner,Generation);
	// What waits for this owner, or comes from it, has been bound to nobody.
	for (const TCHAR* Name : {TEXT("queue"),TEXT("controls")})
		if (Family(Name))
			for (const FString& Key : World::SortedKeys(*Family(Name)))
			{
				const auto* Row = Find(Name,Key);
				const auto* Step = Row ? Obj(*Row,TEXT("step")) : nullptr;
				if (!Row || Str(Step ? *Step : *Row,TEXT("owner")) != Owner || Int(Step ? *Step : *Row,TEXT("generation"))) continue;
				auto& Next = Ensure(Table(Name),Key);
				Next.SetNumberField(TEXT("generation"),Generation);
				if (Step) Ensure(Next,TEXT("step")).SetNumberField(TEXT("generation"),Generation);
			}
	if (Family(TEXT("sets")))
		for (const FString& Key : World::SortedKeys(*Family(TEXT("sets"))))
		{
			const auto* Set = Find(TEXT("sets"),Key);
			const auto* Recipients = Set ? Obj(*Set,TEXT("recipients")) : nullptr;
			if (!Recipients || !Recipients->HasField(Owner) || Int(*Recipients,Owner)) continue;
			auto& Next = Ensure(Table(TEXT("sets")),Key);
			Ensure(Next,TEXT("recipients")).SetNumberField(Owner,Generation);
			if (!Obj(Next,TEXT("members"))) continue;
			auto& Members = Ensure(Next,TEXT("members"));
			for (const FString& Place : World::SortedKeys(Members))
				if (FString Value = Str(Members,Place); Place.StartsWith(Owner + TEXT("/"),ESearchCase::CaseSensitive) && Value.RemoveFromEnd(TEXT("/0"))) Members.SetStringField(Place,Value + TEXT("/") + LexToString(Generation));
		}
	Dirty.Add(Owner);
	Moved.Add(Owner);
	for (const FString& Group : Touched) if (!Sync(Group)) return false;
	return true;
}

bool FEffects::Welcome()
{
	auto People = [](const FJsonObject* Root) { const auto* Module = Root ? Obj(*Root,TEXT("attributes")) : nullptr; return Module ? Obj(*Module,TEXT("owners")) : nullptr; };
	const auto* Now = People(&*C.Root);
	const auto* Then = People(C.Found);
	// Nearly every change of attributes is one of somebody who has had them for long.
	if (Now && (!Then || Now->Values.Num() != Then->Values.Num()))
	{
		TArray<FString> New;
		for (const auto& Pair : Now->Values)
		{
			if (Then && Then->Values.Contains(Pair.Key)) continue;
			bool bKnown = false;
			for (const TCHAR* Name : {TEXT("owners"),TEXT("labels"),TEXT("cooldowns"),TEXT("sessions"),TEXT("sets"),TEXT("queue")}) if (const auto* Rows_ = Family(Name)) bKnown |= Rows_->HasField(Pair.Key) || Listed(TEXT("sets queue"),Name);
			if (bKnown) New.Add(FString(*Pair.Key));
		}
		New.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		for (const FString& Owner : New)
		{
			FString Refusal;
			if (Try([&] { return Adopt(Owner); },Refusal)) continue;
			if (IsCapacity(Refusal)) return C.Fail(Refusal);
		}
	}
	if (Family(TEXT("arrivals")))
		for (const FString& Owner : World::SortedKeys(*Family(TEXT("arrivals")))) if (CanUnload(Owner) && !Unload(Owner)) return false;
	return true;
}

/** All effects of a character are one record. Its ID names the character, because records of two visitors may not
 * share one. */
static FString LuggageOf(const FString& Holder)
{
	return FString::Printf(TEXT("effects_%016llx"),CityHash64(reinterpret_cast<const char*>(*Holder),Holder.Len() * sizeof(TCHAR)));
}

static bool Pack(const FESGTransfer& Transfer, const FString& Holder, const FJsonObject& State, FJsonObject& Records, FString&)
{
	FESGContext Look;
	Look.Root = Share(State);
	Look.Now = Transfer.Now;
	const FReading Reading(Look);
	FEffects E(Look);
	const auto Luggage = Packet(E,Holder,nullptr,true,Transfer.Stage == EESGTransferStage::Depart);
	const FString Key = LuggageOf(Holder);
	if (Arr(*Luggage,TEXT("effects")).IsEmpty() && !Luggage->HasField(TEXT("rests"))) { Records.RemoveField(Key); return true; }
	auto Record = MakeShared<FJsonObject>();
	Record->SetStringField(TEXT("owner"),Transfer.Character);
	Record->SetStringField(TEXT("kind"),TEXT("effects"));
	Record->SetNumberField(TEXT("version"),1);
	Record->SetObjectField(TEXT("data"),Luggage);
	Records.SetObjectField(Key,Record);
	return true;
}

// What leaves is cleared away where it was, or it would go on without the character and end a second time. Arriving
// makes the effects of the character equal to the record, so a repeated step changes nothing.
static bool Unpack(const FESGTransfer& Transfer, const FString& Holder, const FJsonObject& State, const FJsonObject& Records, TArray<TSharedPtr<FJsonValue>>& Steps, FString&)
{
	const auto* Record = Obj(Records,LuggageOf(Holder));
	const auto* Data = Record ? Obj(*Record,TEXT("data")) : nullptr;
	const bool bLeaves = Transfer.Stage == EESGTransferStage::Depart || Transfer.Stage == EESGTransferStage::Export;
	if (!Data && bLeaves) return true;
	auto Nothing = MakeShared<FJsonObject>();
	Nothing->SetNumberField(TEXT("version"),1);
	Nothing->SetArrayField(TEXT("effects"),FList{});
	if (!Data)
	{
		// Nothing arrives. Clear only what somebody still has here.
		FESGContext Look;
		Look.Root = Share(State);
		Look.Now = Transfer.Now;
		const FReading Reading(Look);
		FEffects E(Look);
		const auto Present = Packet(E,Holder,nullptr,true,false);
		if (Arr(*Present,TEXT("effects")).IsEmpty() && !Present->HasField(TEXT("rests"))) return true;
	}
	auto Step = MakeShared<FJsonObject>();
	Step->SetStringField(TEXT("do"),TEXT("effect_arrive"));
	Step->SetStringField(TEXT("owner"),Holder);
	Step->SetBoolField(TEXT("declared"),true);
	if (Transfer.Stage == EESGTransferStage::Return || Transfer.Stage == EESGTransferStage::Cancel) Step->SetBoolField(TEXT("home"),true);
	Step->SetObjectField(TEXT("packet"),bLeaves || !Data ? Nothing : Clone(*Data));
	Steps.Add(MakeShared<FJsonValueObject>(Step));
	return true;
}

void RegisterPortableEffects()
{
	FESGPortable Luggage;
	Luggage.Kinds.Add(TEXT("effects"),1);
	Luggage.Pack = &Pack;
	Luggage.Install = &Unpack;
	RegisterPortable(TEXT("effects"),Luggage);
}
}
