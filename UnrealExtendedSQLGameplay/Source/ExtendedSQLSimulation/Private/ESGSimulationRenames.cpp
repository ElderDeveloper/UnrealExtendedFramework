// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationAgents.h"
#include "ESGSimulationDefinitions.h"
#include "ESGSimulationScenes.h"
#include "ESGSimulationUpkeep.h"

// A person, a place or a description gets another ID after somebody has saved. The rows of this feature follow
// first. Then Rules follows the old ID through the plans, filters and lists of all other features.
namespace ESG::Simulation
{
/** Where one kind of name appears in the rows of this feature. */
struct FNaming
{
	const TCHAR* Kind;
	/** Families with a row for each name. */
	TArray<const TCHAR*> Families;
	/** The kind of definition that carries the name, or nothing. */
	const TCHAR* Definition;
	/** Fields with a name or a list of names, maps from something to a name, and maps from a name to something. */
	TSet<FString> Fields, Values, Keys;
	/** The kind by which other features know it, or nothing. */
	const TCHAR* Elsewhere;
};

static const TArray<FNaming>& Namings()
{
	static const TArray<FNaming> All = {
		{TEXT("agent"), {TEXT("agents"), TEXT("wakes"), TEXT("audience"), TEXT("credits")}, nullptr,
			{TEXT("agent"), TEXT("holder"), TEXT("route_agent"), TEXT("member"), TEXT("members"), TEXT("person"), TEXT("people"), TEXT("recipient"), TEXT("replacement")},
			{TEXT("cast"), TEXT("accepted"), TEXT("interrupted")}, {}, TEXT("agent")},
		{TEXT("resource"), {TEXT("buckets"), TEXT("production")}, nullptr, {TEXT("resource"), TEXT("redirect")}, {}, {TEXT("costs"), TEXT("generations")}, TEXT("resource")},
		{TEXT("duty"), {}, TEXT("activity"), {TEXT("duty"), TEXT("at_duty"), TEXT("last_duty")}, {TEXT("rename"), TEXT("renames")}, {}, TEXT("duty")},
		{TEXT("post"), {TEXT("posts")}, nullptr, {TEXT("post")}, {}, {}, TEXT("post")},
		{TEXT("job"), {TEXT("jobs")}, TEXT("job"), {TEXT("job"), TEXT("parent"), TEXT("paused"), TEXT("requires")}, {}, {}, TEXT("job")},
		{TEXT("profile"), {}, TEXT("profile"), {TEXT("profile")}, {}, {}, TEXT("profile")},
		{TEXT("routine"), {}, TEXT("routine"), {TEXT("routine")}, {}, {}, TEXT("routine")},
		{TEXT("shift"), {}, TEXT("shift"), {TEXT("shifts")}, {}, {}, TEXT("shift")},
		{TEXT("slot"), {}, TEXT("slot"), {}, {}, {}, nullptr},
		{TEXT("scene"), {}, TEXT("scene"), {TEXT("chain")}, {}, {}, nullptr},
		{TEXT("happening"), {TEXT("happenings")}, TEXT("happening"), {TEXT("happening")}, {}, {}, TEXT("happening")},
		{TEXT("line"), {}, TEXT("line"), {}, {}, {}, nullptr}};
	return All;
}

/** Which kind of definition the field "use" of an operation means. */
static const TCHAR* UseOf(const FString& Operation)
{
	if (Operation == TEXT("simulation_offer")) return TEXT("job");
	if (Operation == TEXT("simulation_resource")) return TEXT("slot");
	if (Operation == TEXT("simulation_scene")) return TEXT("scene");
	if (Operation == TEXT("simulation_production")) return TEXT("line");
	return Operation == TEXT("simulation_happening") ? TEXT("happening") : nullptr;
}

struct FRenaming
{
	const FNaming& Naming;
	const FString From, To;
	/** Two things would have had the same name. */
	bool bTaken = false;

	bool IsKind(const TCHAR* Kind) const { return FCString::Strcmp(Naming.Kind, Kind) == 0; }
	bool Is(const FValue& V) const { return V && V->Type == EJson::String && V->AsString().Equals(From, ESearchCase::CaseSensitive); }

	/** A name, or a list of names. */
	bool Names(FValue& V) const
	{
		if (Is(V)) { V = MakeShared<FJsonValueString>(To); return true; }
		if (!V || V->Type != EJson::Array) return false;
		TArray<FValue> Items = V->AsArray();
		bool bFound = false;
		for (FValue& Item : Items)
			if (Is(Item)) { Item = MakeShared<FJsonValueString>(To); bFound = true; }
		if (bFound) V = MakeShared<FJsonValueArray>(MoveTemp(Items));
		return bFound;
	}

	bool ValuesOf(FValue& V) const
	{
		const FRow* Row = AsRow(V);
		TSharedPtr<FRow> Next;
		if (Row)
			for (const auto& Pair : Row->Values)
				if (Is(Pair.Value))
				{
					if (!Next) Next = MakeShared<FRow>(*Row);
					Next->SetStringField(Pair.Key, To);
				}
		if (Next) V = MakeShared<FJsonValueObject>(Next);
		return Next.IsValid();
	}

	bool KeyOf(FValue& V)
	{
		const FRow* Row = AsRow(V);
		if (!Row || !Row->HasField(From)) return false;
		if (Row->HasField(To)) { bTaken = true; return false; }
		auto Next = MakeShared<FRow>(*Row);
		Next->SetField(To, Row->TryGetField(From));
		Next->RemoveField(From);
		V = MakeShared<FJsonValueObject>(Next);
		return true;
	}

	/** Maps that lie one level deeper than usual. */
	bool Inner(const FString& Field, FValue& V)
	{
		if (IsKind(TEXT("duty")) && (Field == TEXT("routine") || Field == TEXT("steps")) && V && V->Type == EJson::Array)
		{
			// The alternatives of a routine are named by their duty. The steps of a plan are none, whatever a duty is called.
			TArray<FValue> Groups = V->AsArray();
			bool bFound = false;
			for (FValue& Group : Groups) if (const FRow* One = AsRow(Group); One && !One->HasField(TEXT("do")) && !One->HasField(TEXT("step"))) bFound |= KeyOf(Group);
			if (bFound) V = MakeShared<FJsonValueArray>(MoveTemp(Groups));
			return bFound;
		}
		const FRow* Row = AsRow(V);
		if (Row && IsKind(TEXT("duty")) && Field == TEXT("decision"))
		{
			// Why somebody is where they are is told in the words of today.
			TSharedPtr<FRow> Next;
			for (const TCHAR* Name : {TEXT("choice"), TEXT("alternative")})
				if (Is(Row->TryGetField(Name))) { if (!Next) Next = MakeShared<FRow>(*Row); Next->SetStringField(Name, To); }
			if (Next) V = MakeShared<FJsonValueObject>(Next);
			return Next.IsValid();
		}
		if (Row && IsKind(TEXT("agent")) && Field == TEXT("roles"))
		{
			auto Next = MakeShared<FRow>(*Row);
			bool bFound = false;
			for (const auto& Pair : Row->Values)
				if (FValue People = Pair.Value; KeyOf(People)) { Next->SetField(Pair.Key, People); bFound = true; }
			if (bFound) V = MakeShared<FJsonValueObject>(Next);
			return bFound;
		}
		// An entry without "use" is named by its scene.
		if (Row && IsKind(TEXT("scene")) && Field == TEXT("scenes") && Obj(*Row, From) && !Obj(*Row, From)->HasField(TEXT("use"))) return KeyOf(V);
		return false;
	}

	/** Follow the name through everything below this value. Rows are shared, so a change makes a copy. */
	bool Walk(FValue& V, const TCHAR* Use)
	{
		if (V && V->Type == EJson::Array)
		{
			TArray<FValue> Items = V->AsArray();
			bool bFound = false;
			for (FValue& Item : Items) bFound |= Walk(Item, Use);
			if (bFound) V = MakeShared<FJsonValueArray>(MoveTemp(Items));
			return bFound;
		}
		const FRow* Row = AsRow(V);
		if (!Row) return false;
		if (const FString Operation = Str(*Row, TEXT("do")); !Operation.IsEmpty()) Use = UseOf(Operation);
		const bool bUse = Use && Naming.Definition && FCString::Strcmp(Use, Naming.Definition) == 0;
		TSharedPtr<FRow> Next;
		for (const auto& Pair : Row->Values)
		{
			FValue Child = Pair.Value;
			bool bFound = (Naming.Fields.Contains(FString(*Pair.Key)) || (bUse && FString(*Pair.Key) == TEXT("use"))) && Names(Child);
			// Steps that are still owed to a scene keep the names of its people.
			if (Naming.Values.Contains(FString(*Pair.Key)) || (IsKind(TEXT("agent")) && Pair.Key == TEXT("names") && Str(*Row, TEXT("kind")) == TEXT("scene"))) bFound |= ValuesOf(Child);
			if (Naming.Keys.Contains(FString(*Pair.Key))) bFound |= KeyOf(Child);
			bFound |= Inner(FString(*Pair.Key), Child);
			bFound |= Walk(Child, Pair.Key == TEXT("shifts") ? TEXT("shift") : Pair.Key == TEXT("scenes") ? TEXT("scene") : nullptr);
			if (!bFound) continue;
			if (!Next) Next = MakeShared<FRow>(*Row);
			Next->SetField(Pair.Key, Child);
		}
		if (Next) V = MakeShared<FJsonValueObject>(Next);
		return Next.IsValid();
	}

	/** The key of a row under the new name: the name itself, or the name and what follows it. */
	FString KeyAfter(const FString& Key, const FString& Prefix) const
	{
		const FString Old = Prefix + From;
		if (Key.Equals(Old, ESearchCase::CaseSensitive)) return Prefix + To;
		return Key.StartsWith(Old + TEXT("|"), ESearchCase::CaseSensitive) ? Prefix + To + Key.Mid(Old.Len()) : FString();
	}

	bool MoveRows(FContext& C, const TCHAR* Family, const FString& Prefix, int64& Count)
	{
		const FRow* All = Rows(*C.Root, Family);
		if (!All) return true;
		const FRow* Past = Rows(*C.Root, TEXT("ended"));
		for (const FString& Key : SortedKeys(*All))
		{
			const FString Next = KeyAfter(Key, Prefix);
			if (Next.IsEmpty()) continue;
			All = Rows(*C.Root, Family);
			// Somebody who has gone still answers to old handles under that name.
			if (All->HasField(Next) || (Past && Past->HasField(FString(Family) + TEXT("|") + Next))) return false;
			const FValue Held = All->TryGetField(Key);
			DropRow(C, Family, Key);
			if (const FRow* Row = AsRow(Held))
			{
				const auto Copy = Clone(*Row);
				for (const TCHAR* Own : {TEXT("id"), TEXT("line")}) if (Str(*Copy, Own) == From) Copy->SetStringField(Own, To);
				// Under the new name it is somebody new, too.
				if (Prefix.IsEmpty() && Copy->HasField(TEXT("generation"))) BeBorn(C, *Copy);
				PutRow(C, Family, Next, Copy);
			}
			else Table(C, Family).SetField(Next, Held);
			++Count;
		}
		return true;
	}
};

static bool RenameContent(FContext& C, const FRow& A);
/** The posts of an activity with room for several have its name, unless it says another one. */
static bool RenamePosts(FContext& C, const FString& From, const FString& To)
{
	int64 Newest = 0;
	const FRow* Activity = Defined(*C.Root, TEXT("activity"), To, Newest);
	const int64 Room = Activity && !Activity->HasField(TEXT("post")) ? Int(*Activity, TEXT("room")) : 0;
	for (int64 I = 1; I <= Room; ++I)
	{
		const FString Tail = I == 1 ? FString() : TEXT("_") + LexToString(I);
		const FRow* Posts = Rows(*C.Root, TEXT("posts"));
		if (!Posts || !Posts->HasField(From + Tail)) continue;
		FRow Post;
		Post.SetStringField(TEXT("kind"), TEXT("post"));
		Post.SetStringField(TEXT("from"), From + Tail);
		Post.SetStringField(TEXT("to"), To + Tail);
		if (!RenameContent(C, Post)) return false;
	}
	return true;
}

static bool RenameContent(FContext& C, const FRow& A)
{
	const FString Kind = Str(A, TEXT("kind")), From = Str(A, TEXT("from")), To = Str(A, TEXT("to"));
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	const FNaming* Naming = Namings().FindByPredicate([&](const FNaming& One) { return Kind == One.Kind; });
	if (!Naming || !Id(From) || !Id(To) || From == To) return C.Fail(TEXT("invalid_rename"));
	// A host sends its renames before anything else. The rows of an earlier release have to be in their places first.
	Header(C);
	FRenaming Renaming{*Naming, From, To};
	// The triggers of a schedule and of a happening have names that are made from the ID.
	const bool bAgent = Renaming.IsKind(TEXT("agent")), bHappening = Renaming.IsKind(TEXT("happening"));
	if (bAgent) StopListening(C, From);
	if (bHappening && !StopTrigger(C, From)) return false;
	if (!C.Error.IsEmpty()) return false;
	int64 Count = 0;
	bool bFree = true;
	FreeNames(C);
	for (const TCHAR* Family : Naming->Families)
	{
		bFree = bFree && Renaming.MoveRows(C, Family, FString(), Count);
		bFree = bFree && Renaming.MoveRows(C, TEXT("ended"), FString(Family) + TEXT("|"), Count);
	}
	if (bAgent) bFree = bFree && Renaming.MoveRows(C, TEXT("committed"), FString(), Count);
	if (Renaming.IsKind(TEXT("resource"))) bFree = bFree && Renaming.MoveRows(C, TEXT("receipts"), FString(), Count);
	if (Naming->Definition) bFree = bFree && Renaming.MoveRows(C, TEXT("definitions"), FString(Naming->Definition) + TEXT("|"), Count);
	if (!bFree) return C.Fail(TEXT("name_taken"));
	static const TMap<FString,const TCHAR*> Uses = {{TEXT("jobs"), TEXT("job")}, {TEXT("scenes"), TEXT("scene")}, {TEXT("happenings"), TEXT("happening")}, {TEXT("production"), TEXT("line")}};
	const FRow* State = Obj(*C.Root, TEXT("simulation"));
	const TArray<FString> Families = State ? SortedKeys(*State) : TArray<FString>();
	for (const FString& Family : Families)
	{
		// What has happened keeps the name that it had then.
		if (Family == TEXT("ended") || Family == TEXT("receipts") || Family == TEXT("opening") || !Rows(*C.Root, *Family)) continue;
		const TCHAR* const* Use = Uses.Find(Family);
		for (const FString& Key : SortedKeys(*Rows(*C.Root, *Family)))
		{
			FValue Row = Rows(*C.Root, *Family)->TryGetField(Key);
			// A post of the first release names its holder and nothing else.
			if (bAgent && Family == TEXT("posts") && Renaming.Is(Row))
			{
				Table(C, TEXT("posts")).SetStringField(Key, To);
				++Count;
				continue;
			}
			if (!Renaming.Walk(Row, Use ? *Use : nullptr)) continue;
			PutRow(C, *Family, Key, Clone(*Row->AsObject()));
			++Count;
		}
	}
	if (Renaming.bTaken) return C.Fail(TEXT("name_taken"));
	if (bAgent && !ListenAgain(C, To)) return false;
	if (bHappening && !RestartTrigger(C, To)) return false;
	if (Renaming.IsKind(TEXT("duty")) && !RenamePosts(C, From, To)) return false;
	// Steps that other features keep name five kinds of descriptions in "use". They follow while only one of them has the name.
	bool bUse = false, bOnly = true;
	for (const TCHAR* Described : {TEXT("job"), TEXT("slot"), TEXT("scene"), TEXT("happening"), TEXT("line")})
	{
		int64 Version = 0;
		if (Renaming.IsKind(Described)) bUse = true;
		else bOnly = bOnly && !Defined(*C.Root, Described, From, Version);
	}
	for (const TCHAR* Known_ : {Naming->Elsewhere, bUse && bOnly ? TEXT("simulation_use") : nullptr})
	{
		if (!Known_) continue;
		FRow Others;
		Others.SetStringField(TEXT("kind"), Known_);
		Others.SetStringField(TEXT("from"), From);
		Others.SetStringField(TEXT("to"), To);
		if (!C.Run(TEXT("rule_rename"), Others)) return false;
		Count += Int(*C.Output, TEXT("count"));
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("count"), Count);
	return true;
}

void RegisterRenames()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_rename"), &ESG::Simulation::RenameContent, TEXT("host kind:agent|resource|duty|post|job|profile|routine|shift|slot|scene|happening|line from:id to:id > count:int"));
}
}
