// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectState.h"

namespace ESGEffects
{
/** effect_label_add and effect_label_remove. A label that the game asserts itself, for example a safe zone. Each
 * supplier holds it on its own, so nobody takes away what somebody else gave. */
bool Label(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	const bool bAdd = C.Operation == TEXT("effect_label_add");
	const FString Owner = Str(A,TEXT("owner")), Name = Str(A,TEXT("label")), Source = Str(A,TEXT("source"),C.Issuer);
	if (!Id(Owner) || !Id(Name) || !Id(Source) || !OptionalFields(A,EJson::Boolean,{TEXT("keep")}) || !OptionalIntegers(A,{TEXT("generation")},0)) return C.Fail(TEXT("invalid_label"));
	FEffects E(C);
	if (!E.Barrier()) return false;
	const int64 Generation = E.GenerationOf(Owner);
	if (A.HasField(TEXT("generation")) && Int(A,TEXT("generation")) != Generation) return C.Fail(TEXT("stale_owner"));
	const FString Supplier = C.Caller + TEXT("/") + Source;
	if (const auto* Known = E.Find(TEXT("labels"),Owner); Known && Int(*Known,TEXT("generation")) != Generation) E.Erase(TEXT("labels"),Owner);
	const auto* Known = E.Find(TEXT("labels"),Owner);
	const auto* Given = Known ? Obj(*Known,TEXT("given")) : nullptr;
	const auto* Suppliers = Given ? Obj(*Given,Name) : nullptr;
	const bool bHas = Suppliers && Suppliers->HasField(Supplier);
	if (!bAdd && !bHas) return C.Fail(TEXT("not_supplier"));
	if (bAdd && ((!Suppliers && Given && Given->Values.Num() >= 64) || (Suppliers && !bHas && Suppliers->Values.Num() >= 64))) return C.Fail(TEXT("label_limit"));
	const bool bBefore = E.Labelled(Owner,Name);
	auto& Row = Ensure(E.Table(TEXT("labels")),Owner);
	Row.SetNumberField(TEXT("generation"),Generation);
	auto& Names = Ensure(Row,TEXT("given"));
	if (bAdd) Ensure(Names,Name).SetBoolField(Supplier,Bool(A,TEXT("keep")));
	else
	{
		auto& List = Ensure(Names,Name);
		List.RemoveField(Supplier);
		if (List.Values.IsEmpty()) Names.RemoveField(Name);
		if (Names.Values.IsEmpty()) E.Erase(TEXT("labels"),Owner);
	}
	E.Dirty.Add(Owner);
	if (!E.Reconcile()) return false;
	E.Index();
	const bool bAfter = E.Labelled(Owner,Name);
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetStringField(TEXT("owner"),Owner);
	C.Output->SetStringField(TEXT("label"),Name);
	C.Output->SetStringField(TEXT("source"),Source);
	C.Output->SetBoolField(TEXT("present"),bAfter);
	if (bBefore != bAfter) C.Emit(bAdd ? TEXT("effect_label_added") : TEXT("effect_label_removed"),*C.Output);
	return true;
}

/** The handle in "effect_7/2". The number behind it is the life of the recipient who received it. */
static FString HandleOf(const FString& Member, int64* Life = nullptr)
{
	FString Handle, Number;
	if (!Member.Split(TEXT("/"),&Handle,&Number)) return Member;
	if (Life) *Life = FCString::Atoi64(*Number);
	return Handle;
}

/** The lists that keep a member: the one that has given it, and others whose same effect has joined it. */
static TArray<FString> KeepersOf(const FJsonObject& M)
{
	TArray<FString> Keys;
	if (M.HasField(TEXT("set"))) Keys.Add(Str(M,TEXT("set")));
	if (const auto* Others = Obj(M,TEXT("sets"))) for (const FString& Key : World::SortedKeys(*Others)) Keys.AddUnique(Key);
	return Keys;
}

/** A member of a list rests while none of its sources is there. Key is the list in work, whose row may be older. */
static bool Attend(FEffects& E, const FString& Handle, const FString& Key, bool bPresent)
{
	const auto M = E.Hold(Handle);
	const auto Keepers = M ? KeepersOf(*M) : TArray<FString>();
	bool bAny = Keepers.IsEmpty();
	for (const FString& Other : Keepers)
	{
		const auto* Set = E.Find(TEXT("sets"),Other);
		bAny |= Other == Key ? bPresent : !Set || Bool(*Set,TEXT("present"),true);
	}
	const auto* Holds = M ? Obj(*M,TEXT("freezes")) : nullptr;
	if (!M || (Holds && Holds->HasField(TEXT("@source"))) != bAny) return true;
	return E.Pause(Handle,TEXT("@source"),!bAny,false,TEXT("keep"),false) && E.Sync(Str(*M,TEXT("group")));
}

/** What a new list changes about a member that stays, or nothing. */
static TSharedPtr<FJsonObject> NewsFor(const FEffects& E, const FJsonObject& M, const FJsonObject& Wanted)
{
	auto News = MakeShared<FJsonObject>();
	for (const TCHAR* K : {TEXT("level"),TEXT("copies")}) if (Num(M,K,1) != Num(Wanted,K,1)) News->SetNumberField(K,Num(Wanted,K,1));
	// A formula of the definition decides the strength by itself.
	const auto* Policy = StackingOf(E.ProgramOf(M));
	if (Wanted.HasField(TEXT("strength")) && !(Policy && Policy->HasField(TEXT("strength"))) && Num(M,TEXT("strength")) != Num(Wanted,TEXT("strength"))) News->SetNumberField(TEXT("strength"),Num(Wanted,TEXT("strength")));
	static const FJsonObject Nothing{};
	const auto* Before = Obj(M,TEXT("inputs"));
	const auto* After = Obj(Wanted,TEXT("inputs"));
	if (!Same(FJsonValueObject(MakeShared<FJsonObject>(Before ? *Before : Nothing)),FJsonValueObject(MakeShared<FJsonObject>(After ? *After : Nothing)))) News->SetObjectField(TEXT("inputs"),After ? Clone(*After) : MakeShared<FJsonObject>());
	for (const TCHAR* K : {TEXT("tags"),TEXT("labels")}) if (!Same(FJsonValueArray(Arr(M,K)),FJsonValueArray(Arr(Wanted,K)))) News->SetArrayField(K,Arr(Wanted,K));
	return News->Values.IsEmpty() ? nullptr : TSharedPtr<FJsonObject>(News);
}

/** Whoever stays keeps the timers and gets the numbers and words of the new list. */
static bool Renew(FEffects& E, const FString& Handle, FJsonObject& News)
{
	bool bNumbers = false;
	for (const TCHAR* K : {TEXT("level"),TEXT("copies"),TEXT("strength"),TEXT("inputs")}) bNumbers |= News.HasField(K);
	for (const TCHAR* K : {TEXT("tags"),TEXT("labels")})
	{
		if (!News.HasField(K)) continue;
		auto& M = E.Edit(Handle);
		if (Arr(News,K).IsEmpty()) M.RemoveField(K); else M.SetArrayField(K,Arr(News,K));
		News.RemoveField(K);
	}
	if (bNumbers) { if (!AmendMember(E,Handle,News)) return false; }
	else
	{
		auto& M = E.Edit(Handle);
		M.SetNumberField(TEXT("revision"),Int(M,TEXT("revision"))+1);
		E.Event(TEXT("effect_amended"),M,E.C.Now);
	}
	E.Dirty.Add(Str(*E.Member(Handle),TEXT("owner")));
	return E.Sync(Str(*E.Member(Handle),TEXT("group")));
}

/** Take back what a list has given. What another list gives as well goes on for that one. */
static bool Withdraw(FEffects& E, const FString& Handle, const FString& Key)
{
	auto Keepers = KeepersOf(*E.Member(Handle));
	// It has only renewed what somebody else gave.
	if (!Keepers.Contains(Key)) return true;
	Keepers.Remove(Key);
	if (Keepers.IsEmpty()) return E.End(Handle,E.C.Now,EEnd::Removed,TEXT("left_set"));
	auto& M = E.Edit(Handle);
	M.SetStringField(TEXT("set"),Keepers[0]);
	M.RemoveField(TEXT("sets"));
	for (int32 I=1; I<Keepers.Num(); ++I) Ensure(M,TEXT("sets")).SetBoolField(Keepers[I],true);
	return Attend(E,Handle,FString(),false);
}

/** One page of a set: take back what is not wanted any more, bring values up to date, then give to who entered.
 * Returns false when something is left for another page. */
bool ServeSet(FEffects& E, const FString& Key, int32& Budget)
{
	auto& C = E.C;
	const auto Set = Clone(*E.Find(TEXT("sets"),Key));
	const FString Source = Str(*Set,TEXT("source"));
	const auto* Recipients = Obj(*Set,TEXT("recipients"));
	auto& Members = Ensure(*Set,TEXT("members"));
	const bool bPresent = Bool(*Set,TEXT("present"),true);
	TGuardValue<FString> By(E.Supplier,Str(*Set,TEXT("provider")));
	bool bFull = false, bMoved = false;
	/** One change of its own. A refusal is told to Refused and stops nobody else. */
	auto Attempt = [&](TFunctionRef<bool()> Body, TFunctionRef<void(const FString&)> Refused)
	{
		if (bFull || Budget <= 0 || E.Yields()) { bFull = true; return false; }
		const bool bRoom = C.Events.Num() < 32;
		bool bDone = true;
		auto Note = [&](const FString& Why) { bDone = false; Refused(Why); };
		E.Piece(true,bFull,Body,Note);
		if (bFull)
		{
			// What did not fit three times into a page that was nearly empty never will. The lists behind it do not wait for it.
			if (bMoved || !bRoom) return false;
			const int64 Tries = Int(*Set,TEXT("stalled")) + 1;
			Set->SetNumberField(TEXT("stalled"),Tries);
			if (Tries < 3) return false;
			bFull = false;
			Note(TEXT("too_large"));
		}
		Set->RemoveField(TEXT("stalled"));
		--Budget;
		bMoved = true;
		return bDone && C.Error.IsEmpty();
	};
	const FList Offered = Arr(*Set,TEXT("grants"));
	TSortedMap<FString,const FJsonObject*> Grants;
	for (const auto& V : Offered) if (V->Type == EJson::Object) Grants.Add(Str(*V->AsObject(),TEXT("grant"),Str(*V->AsObject(),TEXT("effect"))),V->AsObject().Get());
	auto SameField = [](const FJsonObject& L, const FJsonObject& R, const TCHAR* K) { const auto A = L.TryGetField(K), B = R.TryGetField(K); return A && B ? Same(*A,*B) : !A == !B; };
	for (const FString& Place : World::SortedKeys(Members))
	{
		FString Owner, Grant;
		if (!Place.Split(TEXT("/"),&Owner,&Grant)) { Members.RemoveField(Place); continue; }
		int64 Life = 0;
		const FString Handle = HandleOf(Str(Members,Place),&Life);
		const auto M = E.Hold(Handle);
		const auto* Wanted = Grants.FindRef(Grant);
		const bool bIn = Wanted && Recipients && Recipients->HasField(Owner) && Int(*Recipients,Owner) == E.GenerationOf(Owner) && Life == E.GenerationOf(Owner);
		const bool bGave = M && Str(*M,TEXT("set")) == Key;
		// Another effect under the same key ends the old binding, and so does another origin. The new one follows below.
		if (!bIn || (M && Str(*M,TEXT("effect")) != Str(*Wanted,TEXT("effect"))) || (bGave && (!SameField(*M,*Wanted,TEXT("origin")) || !SameField(*M,*Wanted,TEXT("others")))))
		{
			// Whatever cannot end now is over all the same and gives its value back as soon as that works.
			if (M) Attempt([&] { return Withdraw(E,Handle,Key); },[&](const FString& Why) { E.Stick(Handle,Why,EEnd::Removed,TEXT("left_set")); });
			if (!C.Error.IsEmpty()) return false;
			if (bFull) break;
			Members.RemoveField(Place);
			continue;
		}
		// Whoever stayed keeps the timers. An effect that ended by itself does not begin again.
		auto Refuse = [&](const FString& Why) { Ensure(*Set,TEXT("refused")).SetStringField(Place,Why); };
		if (bGave)
			if (const auto News = NewsFor(E,*M,*Wanted)) Attempt([&] { return Renew(E,Handle,*News); },Refuse);
		if (bFull) break;
		if (!M || !KeepersOf(*M).Contains(Key)) continue;
		const auto* Holds = Obj(*M,TEXT("freezes"));
		// The source streams out or comes back. What it gives rests meanwhile and keeps its time.
		if ((Holds && Holds->HasField(TEXT("@source"))) == bPresent) Attempt([&] { return Attend(E,Handle,Key,bPresent); },Refuse);
		if (!C.Error.IsEmpty()) return false;
		if (bFull) break;
	}
	if (Recipients)
		for (const FString& Owner : World::SortedKeys(*Recipients))
			for (const auto& Pair : Grants)
			{
				const FString Place = Owner + TEXT("/") + Pair.Key;
				const auto* Refused = Obj(*Set,TEXT("refused"));
				if (bFull || Members.HasField(Place) || (Refused && Refused->HasField(Place))) continue;
				FString Handle;
				if (Attempt([&]
				{
					if (Int(*Recipients,Owner) != E.GenerationOf(Owner)) return C.Fail(TEXT("stale_owner"));
					const FString Next = TEXT("effect_") + LexToString(E.Following(TEXT("sequence")));
					auto Step = Clone(*Pair.Value);
					Step->SetStringField(TEXT("owner"),Owner);
					Step->SetStringField(TEXT("source"),Source);
					Step->SetStringField(TEXT("grant"),Pair.Key);
					if (Set->HasField(TEXT("source_kind"))) Step->SetField(TEXT("source_kind"),Set->TryGetField(TEXT("source_kind")));
					if (!E.Apply(*Step,FAdmission())) return false;
					Handle = Str(*C.Output,TEXT("handle"));
					const auto M = E.Hold(Handle);
					if (!M) return true;
					if (Handle == Next) E.Edit(Handle).SetStringField(TEXT("set"),Key);
					// A full group has only been renewed. If another list gives it, both keep it from now on.
					else if (!M->HasField(TEXT("set"))) return true;
					else if (Str(*M,TEXT("set")) != Key) Ensure(E.Edit(Handle),TEXT("sets")).SetBoolField(Key,true);
					return Attend(E,Handle,Key,bPresent);
				},[&](const FString& Why) { Ensure(*Set,TEXT("refused")).SetStringField(Place,Why); })) Members.SetStringField(Place,Handle + TEXT("/") + LexToString(E.GenerationOf(Owner)));
				if (!C.Error.IsEmpty()) return false;
			}
	if (!bFull) Set->RemoveField(TEXT("pending"));
	else if (!Set->HasField(TEXT("pending"))) Set->SetNumberField(TEXT("pending"),C.Now);
	E.Table(TEXT("sets")).SetObjectField(Key,Set);
	E.bQueueMoved = true;
	return !bFull;
}

void ServeAgain(FEffects& E, const FString& Owner)
{
	if (!E.Family(TEXT("sets"))) return;
	for (const FString& Key : World::SortedKeys(*E.Family(TEXT("sets"))))
	{
		const auto* Set = E.Find(TEXT("sets"),Key);
		const auto* Refused = Set ? Obj(*Set,TEXT("refused")) : nullptr;
		TArray<FString> Places;
		if (Refused) for (const auto& Pair : Refused->Values) if (FString(*Pair.Key).StartsWith(Owner + TEXT("/"),ESearchCase::CaseSensitive)) Places.Add(FString(*Pair.Key));
		if (Places.IsEmpty()) continue;
		auto& Row = Ensure(E.Table(TEXT("sets")),Key);
		auto& List = Ensure(Row,TEXT("refused"));
		for (const FString& Place : Places) List.RemoveField(Place);
		if (List.Values.IsEmpty()) Row.RemoveField(TEXT("refused"));
		Row.SetNumberField(TEXT("pending"),E.C.Now);
		E.bQueueMoved = true;
	}
}

/** The whole list of what one source supplies, and to whom. Only the difference to the last list happens, so an aura can
 * send it as often as it likes. A large list continues by itself, page by page. */
bool Grants(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	const FString Source = Str(A,TEXT("source")), Key = C.Caller + TEXT("/") + Source;
	const bool bRevoke = Bool(A,TEXT("revoke")), bList = A.HasField(TEXT("recipients")) || A.HasField(TEXT("grants"));
	const int64 Limit = Int(A,TEXT("limit"),24);
	if (!Id(Source) || Limit < 1 || Limit > 64 || !OptionalIds(A,{TEXT("source_kind")}) || !OptionalFields(A,EJson::Boolean,{TEXT("revoke"),TEXT("present")}) || (bRevoke && bList) ||
		!OptionalFields(A,EJson::Array,{TEXT("recipients"),TEXT("grants")}) || (!bRevoke && !bList && !A.HasField(TEXT("present"))) ||
		Arr(A,TEXT("recipients")).Num() > 1024 || Arr(A,TEXT("grants")).Num() > 16) return C.Fail(TEXT("invalid_set"));
	FEffects E(C);
	if (!E.Barrier()) return false;
	const auto* Known = E.Find(TEXT("sets"),Key);
	const int64 Revision = Int(A,TEXT("revision")), Last = Known ? Int(*Known,TEXT("revision")) : 0;
	if (!Known && !bList) return C.Fail(TEXT("unknown_set"));
	if (bList || bRevoke)
	{
		auto Recipients = MakeShared<FJsonObject>();
		for (const auto& V : Arr(A,TEXT("recipients")))
		{
			const auto* Row = World::AsRow(V);
			if (!Row || !Id(Str(*Row,TEXT("owner"))) || Int(*Row,TEXT("generation"),-1) < 0 || Recipients->HasField(Str(*Row,TEXT("owner")))) return C.Fail(TEXT("invalid_set"));
			Recipients->SetNumberField(Str(*Row,TEXT("owner")),Int(*Row,TEXT("generation")));
		}
		FList Offers;
		TSet<FString> Names;
		for (const auto& V : Arr(A,TEXT("grants")))
		{
			const auto* Row = World::AsRow(V);
			const FString Name = Row ? Str(*Row,TEXT("grant"),Str(*Row,TEXT("effect"))) : FString();
			if (!Id(Name) || Names.Contains(Name) || !OptionalFields(*Row,EJson::Object,{TEXT("inputs")}) || !IdList(*Row,TEXT("tags")) || !IdList(*Row,TEXT("labels"))) return C.Fail(TEXT("invalid_set"));
			for (const auto& Pair : Row->Values) if (!Listed(TEXT("grant effect level copies strength inputs origin tags labels others"),FString(*Pair.Key))) return C.Fail(TEXT("unknown_field"));
			if (!E.Definition(Str(*Row,TEXT("effect")))) return C.Fail(TEXT("unknown_effect"));
			Names.Add(Name);
			Offers.Add(MakeShared<FJsonValueObject>(Clone(*Row)));
		}
		if (Revision < 1 || Revision < Last) return C.Fail(TEXT("stale_set"));
		if (Revision == Last)
		{
			// The same list again changes nothing. Another one needs a number of its own.
			auto Equals = [&](const TCHAR* Field, const FJsonValue& Now) { const auto Then = Known->TryGetField(Field); return Then && Same(*Then,Now); };
			if (bRevoke ? !Known->HasField(TEXT("closed_at")) : (!Equals(TEXT("recipients"),FJsonValueObject(Recipients)) || !Equals(TEXT("grants"),FJsonValueArray(Offers)))) return C.Fail(TEXT("stale_set"));
			// Whoever could not have it before may be able to now.
			if (Known->HasField(TEXT("refused")))
			{
				auto& Set = Ensure(E.Table(TEXT("sets")),Key);
				Set.RemoveField(TEXT("refused"));
				Set.SetNumberField(TEXT("pending"),C.Now);
			}
		}
		else
		{
			auto Set = Known ? Clone(*Known) : MakeShared<FJsonObject>();
			for (const TCHAR* K : {TEXT("refused"),TEXT("closed_at"),TEXT("stalled")}) Set->RemoveField(K);
			// A source that is built again is there.
			if (bRevoke) Set->RemoveField(TEXT("present"));
			Set->SetStringField(TEXT("provider"),C.Caller);
			Set->SetStringField(TEXT("source"),Source);
			if (A.HasField(TEXT("source_kind"))) Set->SetField(TEXT("source_kind"),A.TryGetField(TEXT("source_kind")));
			Set->SetNumberField(TEXT("revision"),Revision);
			Set->SetObjectField(TEXT("recipients"),Recipients);
			Set->SetArrayField(TEXT("grants"),Offers);
			// Only the number of a source that is gone stays, so that a late list of it is still refused.
			if (bRevoke) Set->SetNumberField(TEXT("closed_at"),C.Now);
			Set->SetNumberField(TEXT("pending"),C.Now);
			E.Table(TEXT("sets")).SetObjectField(Key,Set);
		}
	}
	if (A.HasField(TEXT("present")) && Bool(A,TEXT("present")) != Bool(*E.Find(TEXT("sets"),Key),TEXT("present"),true))
	{
		auto& Set = Ensure(E.Table(TEXT("sets")),Key);
		if (Bool(A,TEXT("present"))) Set.RemoveField(TEXT("present")); else Set.SetBoolField(TEXT("present"),false);
		Set.SetNumberField(TEXT("pending"),C.Now);
	}
	int32 Budget = int32(Limit);
	if (E.Find(TEXT("sets"),Key)->HasField(TEXT("pending"))) ServeSet(E,Key,Budget);
	if (!C.Error.IsEmpty() || !E.Reconcile()) return false;
	E.Index();
	const auto& Set = *E.Find(TEXT("sets"),Key);
	const auto* Members = Obj(Set,TEXT("members"));
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetStringField(TEXT("source"),Source);
	C.Output->SetNumberField(TEXT("revision"),Int(Set,TEXT("revision")));
	C.Output->SetNumberField(TEXT("count"),Members ? Members->Values.Num() : 0);
	C.Output->SetBoolField(TEXT("more"),Set.HasField(TEXT("pending")));
	if (const auto* Refused = Obj(Set,TEXT("refused"))) C.Output->SetObjectField(TEXT("refused"),Clone(*Refused));
	return true;
}
}
