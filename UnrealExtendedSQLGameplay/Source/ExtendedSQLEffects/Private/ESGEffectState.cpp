// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectState.h"

namespace ESGEffects
{
bool Listed(const TCHAR* Words, const FString& Word)
{
	const int32 Length = Word.Len();
	for (const TCHAR* At = Words; *At;)
	{
		const TCHAR* End = At;
		while (*End && *End != ' ') ++End;
		if (Length && End - At == Length && !FCString::Strncmp(At,*Word,Length)) return true;
		At = *End ? End + 1 : End;
	}
	return false;
}

bool Has(const FList& Names, const FString& Name)
{
	return Names.ContainsByPredicate([&](const auto& V) { return V->Type == EJson::String && V->AsString().Equals(Name,ESearchCase::CaseSensitive); });
}

bool Choice(const FJsonObject& D, const FString& Key, const TCHAR* Words)
{
	return !D.HasField(Key) || Listed(Words,Str(D,Key));
}

// Additional role names live under a separate object. A designer-supplied
// name must never be interpreted as an arbitrary field of a private member.
FString RoleID(const FJsonObject& M, const FString& Role)
{
	if (Role == TEXT("target")) return Str(M,TEXT("owner"));
	if (Role == TEXT("owner") || Role == TEXT("origin") || Role == TEXT("source") || Role == TEXT("striker")) return Str(M,Role);
	const auto* Other = Obj(M,TEXT("others"));
	return Other ? Str(*Other,Role) : FString();
}

bool OtherRoles(const FJsonObject& A)
{
	if (!A.HasField(TEXT("others"))) return true;
	const auto* Others = Obj(A,TEXT("others"));
	if (!Others || Others->Values.Num()>16) return false;
	for (const auto& Pair : Others->Values)
		if (!Id(FString(*Pair.Key)) || !Id(Str(*Others,FString(*Pair.Key))) || Listed(TEXT("source origin owner target striker"),FString(*Pair.Key))) return false;
	return true;
}

bool IsCapacity(const FString& Reason)
{
	return Reason == TEXT("action_budget") || Reason == TEXT("event_budget") || Reason == TEXT("plan_too_large") || Reason == TEXT("scope_too_large");
}

const FJsonObject& FEffects::Rows() const
{
	static const FJsonObject Nothing{};
	static const FString Module(TEXT("effects"));
	const auto* State = Obj(*C.Root,Module);
	return State ? *State : Nothing;
}
const FJsonObject* FEffects::Family(const FString& Name) const { return Obj(Rows(),Name); }
const FJsonObject* FEffects::Find(const FString& Name, const FString& Key) const
{
	const auto* Rows = Family(Name);
	return Rows ? Obj(*Rows,Key) : nullptr;
}
TSharedPtr<FJsonObject> FEffects::Hold(const FString& Handle) const
{
	const auto* Live = Family(TEXT("live"));
	const auto Row = Live ? Live->TryGetField(Handle) : nullptr;
	return Row && Row->Type == EJson::Object ? Row->AsObject() : nullptr;
}
FJsonObject& FEffects::Edit(const FString& Handle)
{
	auto& M = Ensure(Table(TEXT("live")),Handle);
	Moved.Add(Str(M,TEXT("owner")));
	return M;
}
void FEffects::Erase(const FString& Name, const FString& Key)
{
	const auto* Rows = Family(Name);
	if (Rows && Rows->HasField(Key)) Table(Name).RemoveField(Key);
}

const FJsonObject* FEffects::Target(const FString& Owner) const
{
	static const FString Module(TEXT("attributes")), Owners(TEXT("owners"));
	const auto* Attributes = Obj(*C.Root,Module);
	const auto* Rows = Attributes ? Obj(*Attributes,Owners) : nullptr;
	return Rows ? Obj(*Rows,Owner) : nullptr;
}
int64 FEffects::GenerationOf(const FString& Owner) const
{
	const auto* Row = Target(Owner);
	return Row ? Int(*Row,TEXT("generation")) : 0;
}

// A member names the revision of its definition. The catalog holds the present one. A former revision stays
// in a row of its own as long as somebody runs it. An application without a definition carries its program.
const FJsonObject& FEffects::ProgramOf(const FJsonObject& M) const
{
	static const FJsonObject Nothing{};
	static const FString Program(TEXT("program")), Pin(TEXT("pin")), Effect(TEXT("effect")), Revision(TEXT("revision"));
	if (const auto* Own = Obj(M,Program)) return *Own;
	const FString Name = Str(M,Effect);
	const int64 Pinned = Int(M,Pin);
	if (const auto* D = Definition(Name); D && Int(*D,Revision) == Pinned) return *D;
	const auto* Former = Find(TEXT("programs"),Name + TEXT("@") + LexToString(Pinned));
	return Former ? *Former : Nothing;
}

bool FEffects::Away(const FString& Owner) const
{
	const auto* Absent = Family(TEXT("away"));
	if (!Absent || !Absent->HasField(Owner)) return false;
	// The mark belongs to one life of the owner.
	const auto* Row = Target(Owner);
	return !Row || Int(*Row,TEXT("generation")) == Int(*Absent,Owner);
}

bool FEffects::IsOut(const FString& Owner) const
{
	const auto* Row = Target(Owner);
	return Away(Owner) || (Row && Row->HasField(TEXT("quarantine")));
}

bool FEffects::KnowsClock(const FString& Clock) const
{
	const auto* Rules = Obj(*C.Root,TEXT("rules"));
	const auto* Calendars = Rules ? Obj(*Rules,TEXT("calendars")) : nullptr;
	return Clock.IsEmpty() || (Calendars && Obj(*Calendars,Clock));
}

int64 FEffects::Time(const FString& Clock) const
{
	if (Clock.IsEmpty()) return C.Now;
	if (const int64* At = Ticks.Find(Clock)) return *At;
	const auto* Rules = Obj(*C.Root,TEXT("rules"));
	const auto* Calendars = Rules ? Obj(*Rules,TEXT("calendars")) : nullptr;
	const auto* Row = Calendars ? Obj(*Calendars,Clock) : nullptr;
	return Row ? Int(*Row,TEXT("cursor")) : 0;
}

struct FAdmitted { const decltype(FJsonObject::Values)::KeyType* Name; int64 Order; };
static TArray<FString> BySequence(TArray<FAdmitted,TInlineAllocator<16>>& Entries)
{
	Entries.Sort([](const FAdmitted& A, const FAdmitted& B) { return A.Order == B.Order ? *A.Name < *B.Name : A.Order < B.Order; });
	TArray<FString> Keys;
	Keys.Reserve(Entries.Num());
	for (const auto& Entry : Entries) Keys.Emplace(**Entry.Name);
	return Keys;
}
TArray<FString> FEffects::Named(const FString& Owner, const TCHAR* Part, bool bOwn) const
{
	static const FString Owners(TEXT("owners")), Live(TEXT("live")), Sequence(TEXT("sequence")), Who(TEXT("owner"));
	TArray<FAdmitted,TInlineAllocator<16>> Entries;
	const auto* Row = Find(Owners,Owner);
	if (const auto* Handles = Row ? Obj(*Row,Part) : nullptr)
	{
		const auto* Members = Family(Live);
		for (const auto& Pair : Handles->Values)
		{
			const auto* M = Members ? Obj(*Members,FString(*Pair.Key)) : nullptr;
			if (M && (!bOwn || Str(*M,Who) == Owner)) Entries.Add(FAdmitted{&Pair.Key,Int(*M,Sequence)});
			else bTorn = true;
		}
	}
	return BySequence(Entries);
}
TArray<FString> FEffects::Ordered(const FString& Owner) const { return Named(Owner,TEXT("members"),true); }
TArray<FString> FEffects::Sent(const FString& Actor) const { return Named(Actor,TEXT("sent"),false); }
TArray<FString> FEffects::Everybody() const
{
	TArray<FAdmitted,TInlineAllocator<16>> Entries;
	if (const auto* Live = Family(TEXT("live")))
		for (const auto& Pair : Live->Values)
			if (Pair.Value->Type == EJson::Object) Entries.Add(FAdmitted{&Pair.Key,Int(*Pair.Value->AsObject(),TEXT("sequence"))});
	return BySequence(Entries);
}
TArray<FString> FEffects::InGroup(const FString& Group) const
{
	TArray<FString> Handles;
	auto Belongs = [&](const FString& Handle) { const auto* M = Member(Handle); return M && Str(*M,TEXT("group")) == Group; };
	if (const auto* Row = Find(TEXT("groups"),Group))
	{
		for (const auto& V : Arr(*Row,TEXT("members")))
			if (V->Type == EJson::String && Belongs(V->AsString())) Handles.Add(V->AsString()); else bTorn = true;
		if (!Handles.IsEmpty()) return Handles;
	}
	// An independent member is its own group. The key ends with its handle.
	int32 Slash = INDEX_NONE;
	if (Group.FindLastChar('/',Slash))
		if (const FString Handle = Group.Mid(Slash+1); Belongs(Handle)) { Handles.Add(Handle); return Handles; }
	// Without its row the members still know where they belong. The key begins with their owner.
	if (Group.FindChar('/',Slash))
		for (const FString& Handle : Ordered(Group.Left(Slash))) if (Belongs(Handle)) { Handles.Add(Handle); bTorn = true; }
	return Handles;
}

/** What a watch remembers of an owner: which life it is, and how often the attributes have changed that somebody reads. */
struct FSight { int64 Life = -1, Changes = 0; };
static FSight SightOf(const FJsonObject* Owner, const FJsonObject* Reads)
{
	static const FString Fields(TEXT("attributes")), Changes(TEXT("changes")), Generation(TEXT("generation")), Quarantine(TEXT("quarantine")), Anything(TEXT("*"));
	FSight Sight;
	if (!Owner) return Sight;
	Sight.Life = Int(*Owner,Generation);
	if (Reads && Reads->HasField(Anything)) Sight.Changes = Int(*Owner,Changes);
	else if (const auto* Values = Reads ? Obj(*Owner,Fields) : nullptr)
		for (const auto& Pair : Reads->Values) if (const auto* D = Obj(*Values,FString(*Pair.Key))) Sight.Changes += Int(*D,Changes) + 1;
	if (Owner->HasField(Quarantine)) Sight.Changes = -1 - Sight.Changes;
	return Sight;
}
static bool Differs(const FJsonObject& Watch, const FJsonObject* Owner)
{
	const FSight Sight = SightOf(Owner,Obj(Watch,TEXT("reads")));
	return Int(Watch,TEXT("life"),-2) != Sight.Life || Int(Watch,TEXT("seen")) != Sight.Changes;
}
bool FEffects::IsUnseen(const FString& Owner, const FJsonObject& Watch) const { return Differs(Watch,Target(Owner)); }

// A world can have hundreds of owners, and a plan touches a few of them. So what was read from a row is kept together
// with the row object. A committed row never changes, a plan puts another object in its place. Only a row that the
// running plan has made for itself can still change, and is read every time. Whoever holds the rows of another world,
// or of a copy, finds nothing that fits and reads all of them.
template<typename T> struct TMemo
{
	struct FEntry
	{
		TSharedPtr<FJsonValue> Row;
		T Value;
	};
	/** By the place of the row in its table. A new version of a table keeps the places. */
	TArray<FEntry> Entries;
	uint64 Used = 0;
};
/** Rows that others hold too are marked by Rules. Ensure never writes into them. */
static bool IsSettled(const TSharedPtr<FJsonValue>& Row) { return Row && Row->Type == EJson::Object && Row->PreferStringRepresentation(); }

/** The memo that knows some row of this table. Otherwise the one that nobody has used for the longest time starts anew. */
template<typename T> static TMemo<T>& Recall(TArray<TMemo<T>>& All, const FJsonObject& Table)
{
	static constexpr int32 MaxWorlds = 4;
	static uint64 Turn = 0;
	const int32 Count = Table.Values.GetMaxIndex(), Step = FMath::Max(1,Count / 16);
	if (All.IsEmpty()) All.SetNum(MaxWorlds);
	int32 Oldest = 0;
	for (int32 Index=0; Index<All.Num(); ++Index)
	{
		auto& Memo = All[Index];
		if (Memo.Used < All[Oldest].Used) Oldest = Index;
		for (int32 I=0; I<FMath::Min(Count,Memo.Entries.Num()); I+=Step)
			if (const auto Id = FSetElementId::FromInteger(I); Memo.Entries[I].Row && Table.Values.IsValidId(Id) && Memo.Entries[I].Row == Table.Values.Get(Id).Value)
			{
				Memo.Used = ++Turn;
				return Memo;
			}
	}
	All[Oldest].Entries.Reset();
	All[Oldest].Used = ++Turn;
	return All[Oldest];
}

static TArray<TMemo<FTimes>>& KnownTimes() { static TArray<TMemo<FTimes>> All; return All; }
/** The row of the owner beside the watch, and its place. */
struct FBeside
{
	TSharedPtr<FJsonValue> Owner;
	int32 Place = INDEX_NONE;
	/** Nobody lives by this watch. */
	bool bIdle = false;
};
static TArray<TMemo<FBeside>>& KnownWatches() { static TArray<TMemo<FBeside>> All; return All; }
void ForgetRows()
{
	KnownTimes().Empty();
	KnownWatches().Empty();
}

void EachTimes(const FJsonObject& Owners, TFunctionRef<void(const FString&,const FJsonObject&,const FTimes&)> Body)
{
	if (Owners.Values.IsEmpty()) return;
	// The worker sees a copy of its own, and never the memory of the game thread.
	TMemo<FTimes> Own;
	auto& Entries = (IsInGameThread() ? Recall(KnownTimes(),Owners) : Own).Entries;
	Entries.SetNum(Owners.Values.GetMaxIndex());
	for (int32 I=0; I<Entries.Num(); ++I)
	{
		const auto Id = FSetElementId::FromInteger(I);
		if (!Owners.Values.IsValidId(Id)) { Entries[I] = {}; continue; }
		const auto& Pair = Owners.Values.Get(Id);
		const auto& Row = *Pair.Value->AsObject();
		if (!Entries[I].Row || Entries[I].Row != Pair.Value)
		{
			Entries[I].Row = IsSettled(Pair.Value) ? Pair.Value : nullptr;
			Entries[I].Value = FTimes{Int(Row,TEXT("due"),MAX_int64),Int(Row,TEXT("asks"),MAX_int64),Bool(Row,TEXT("waits")),Row.HasField(TEXT("clocks"))};
		}
		Body(FString(*Pair.Key),Row,Entries[I].Value);
	}
}

void EachUnseen(const FJsonObject* Attributes, const FJsonObject& Watches, TFunctionRef<void(const FString&)> Body)
{
	if (Watches.Values.IsEmpty()) return;
	const auto* Owners = Attributes ? Obj(*Attributes,TEXT("owners")) : nullptr;
	TMemo<FBeside> Own;
	auto& Entries = (IsInGameThread() ? Recall(KnownWatches(),Watches) : Own).Entries;
	Entries.SetNum(Watches.Values.GetMaxIndex());
	for (int32 I=0; I<Entries.Num(); ++I)
	{
		const auto Id = FSetElementId::FromInteger(I);
		auto& Known = Entries[I];
		if (!Watches.Values.IsValidId(Id)) { Known = {}; continue; }
		const auto& Pair = Watches.Values.Get(Id);
		if (Known.Row && Known.Row == Pair.Value)
		{
			if (Known.Value.bIdle) continue;
			const auto Place = FSetElementId::FromInteger(Known.Value.Place);
			if (Owners && Owners->Values.IsValidId(Place) && Owners->Values.Get(Place).Value == Known.Value.Owner) continue;
		}
		Known = {};
		if (Pair.Value->Type != EJson::Object) continue;
		const auto& Watch = *Pair.Value->AsObject();
		const bool bIdle = !Watch.HasField(TEXT("members"));
		const auto Place = Owners && !bIdle ? Owners->Values.FindId(Pair.Key) : FSetElementId();
		const TSharedPtr<FJsonValue> Row = Place.IsValidId() ? Owners->Values.Get(Place).Value : nullptr;
		if (!bIdle && Differs(Watch,Row && Row->Type == EJson::Object ? Row->AsObject().Get() : nullptr)) { Body(FString(*Pair.Key)); continue; }
		if (!IsSettled(Pair.Value) || (!bIdle && !IsSettled(Row))) continue;
		Known.Row = Pair.Value;
		Known.Value = FBeside{Row,Place.AsInteger(),bIdle};
	}
}
void FEffects::MarkSeen(const FString& Owner)
{
	const auto* Row = Find(TEXT("watches"),Owner);
	if (!Row || !Row->HasField(TEXT("members")) || !IsUnseen(Owner,*Row)) return;
	auto& Entry = Ensure(Table(TEXT("watches")),Owner);
	const FSight Sight = SightOf(Target(Owner),Obj(Entry,TEXT("reads")));
	Entry.SetNumberField(TEXT("life"),Sight.Life);
	Entry.SetNumberField(TEXT("seen"),Sight.Changes);
}

void FEffects::Reads(const FJsonObject& M, TMap<FString,TSet<FString>>& Living, TSet<FString>& Striking) const
{
	const auto& D = ProgramOf(M);
	/** Tell whom a node reads, and which attribute, * for the owner as a whole or nothing for a label or an effect. */
	TFunction<void(const FJsonObject&,TFunctionRef<void(const FString&,const FString&)>)> Scan = [&](const FJsonObject& Node, TFunctionRef<void(const FString&,const FString&)> Found)
	{
		if (Str(Node,TEXT("when")) == TEXT("start")) return;
		auto Add = [&](const FString& Role, const FString& What)
		{
			const FString Owner = RoleID(M,Role);
			if (!Owner.IsEmpty()) Found(Owner,What);
		};
		const FString Who = Str(Node,TEXT("of"),TEXT("owner"));
		if (Node.HasField(TEXT("attribute"))) Add(Who,Str(Node,TEXT("attribute")));
		if (Node.HasField(TEXT("label")) || Node.HasField(TEXT("effect"))) Add(Who,FString());
		if (Node.HasField(TEXT("set"))) Add(Who,TEXT("*"));
		for (const TCHAR* Key : {TEXT("there"),TEXT("exists")})
			if (const FString Role = Str(Node,Key); !Role.IsEmpty())
			{
				// A name that is no role of this member is the ID of somebody.
				const FString Owner = RoleID(M,Role);
				Found(Owner.IsEmpty() ? Role : Owner,TEXT("*"));
			}
		if (Node.HasField(TEXT("origin_now"))) Add(TEXT("origin"),FString());
		for (const auto& Child : Node.Values)
		{
			if (Child.Value->Type == EJson::Object) Scan(*Child.Value->AsObject(),Found);
			else if (Child.Value->Type == EJson::Array)
				for (const auto& V : Child.Value->AsArray())
					if (V->Type == EJson::Object) Scan(*V->AsObject(),Found);
		}
	};
	auto Lives = [&](const FString& Owner, const FString& What) { auto& Names = Living.FindOrAdd(Owner); if (!What.IsEmpty()) Names.Add(What); };
	auto Hits = [&](const FString& Owner, const FString&) { Striking.Add(Owner); };
	if (const auto* Needs = Obj(D,TEXT("needs")))
		for (const TCHAR* Key : {TEXT("to_work"),TEXT("to_last")})
			if (const auto* Node = Obj(*Needs,Key)) Scan(*Node,Lives);
	for (const auto& V : Arr(D,TEXT("while_active")))
		for (const TCHAR* Key : {TEXT("amount"),TEXT("if")})
			if (const auto* Node = Obj(*V->AsObject(),Key)) Scan(*Node,Lives);
	for (const TCHAR* List : {TEXT("on_tick"),TEXT("alters"),TEXT("starts")})
		for (const auto& V : Arr(D,List))
			for (const auto& Part : V->AsObject()->Values)
				if (Part.Value->Type == EJson::Object && Part.Key != TEXT("from") && Part.Key != TEXT("others")) Scan(*Part.Value->AsObject(),Hits);
	const FString Owner = Str(M,TEXT("owner"));
	Striking.Remove(Owner);
	// A value that could not be folded, an ending that was refused and an owner whose attributes cannot be read
	// are looked at again when the owner changes. A tick that waits does so for everybody whom it reads.
	const auto* Holds = Obj(M,TEXT("freezes"));
	if (M.HasField(TEXT("trouble")) || M.HasField(TEXT("stuck")) || (Holds && Holds->HasField(TEXT("@set")))) Lives(Owner,TEXT("*"));
	if (!M.HasField(TEXT("blocked"))) return;
	Lives(Owner,TEXT("*"));
	for (const FString& Other : Striking) Lives(Other,TEXT("*"));
}

void FEffects::Watch(const FString& Handle, bool bOn)
{
	const auto Row = Hold(Handle);
	TMap<FString,TSet<FString>> Living;
	TSet<FString> Striking;
	Reads(*Row,Living,Striking);
	/** Change one list of a watch. A watch without anybody leaves. */
	auto Note = [&](const FString& Read, const TCHAR* Part)
	{
		if (bOn) { Ensure(Ensure(Table(TEXT("watches")),Read),Part).SetBoolField(Handle,true); return; }
		const auto* Saved = Find(TEXT("watches"),Read);
		if (!Saved || !Saved->HasField(Part)) return;
		auto& Entry = Ensure(Table(TEXT("watches")),Read);
		auto& List = Ensure(Entry,Part);
		List.RemoveField(Handle);
		if (List.Values.IsEmpty()) Entry.RemoveField(Part);
		if (!Entry.HasField(TEXT("members")) && !Entry.HasField(TEXT("ticks"))) Erase(TEXT("watches"),Read);
	};
	for (const auto& Pair : Living)
	{
		const auto* Before = Find(TEXT("watches"),Pair.Key);
		const auto* Members = Before ? Obj(*Before,TEXT("members")) : nullptr;
		if ((Members && Members->HasField(Handle)) == bOn) continue;
		// Whoever watches already has to notice a change that nobody has looked at yet.
		if (Members && IsUnseen(Pair.Key,*Before)) Dirty.Add(Pair.Key);
		Note(Pair.Key,TEXT("members"));
		if (!Find(TEXT("watches"),Pair.Key)) continue;
		auto& Entry = Ensure(Table(TEXT("watches")),Pair.Key);
		if (Pair.Value.Num() && (bOn || Entry.HasField(TEXT("reads"))))
		{
			auto& Counts = Ensure(Entry,TEXT("reads"));
			for (const FString& Name : Pair.Value)
			{
				const int64 Count = Int(Counts,Name) + (bOn ? 1 : -1);
				if (Count > 0) Counts.SetNumberField(Name,Count); else Counts.RemoveField(Name);
			}
			if (Counts.Values.IsEmpty()) Entry.RemoveField(TEXT("reads"));
		}
		if (Entry.HasField(TEXT("members"))) MarkSeen(Pair.Key);
		else for (const TCHAR* Field : {TEXT("life"),TEXT("seen")}) Entry.RemoveField(Field);
	}
	for (const FString& Read : Striking) Note(Read,TEXT("ticks"));
}

bool IsLiving(const FJsonObject& D)
{
	if (const auto* Needs = Obj(D,TEXT("needs")); Needs && (Needs->HasField(TEXT("to_work")) || Needs->HasField(TEXT("to_last")))) return true;
	TFunction<bool(const FJsonObject&)> Reads = [&](const FJsonObject& E)
	{
		if (Str(E,TEXT("when")) == TEXT("start")) return false;
		if (E.HasField(TEXT("attribute"))) return true;
		for (const auto& Pair : E.Values)
			if (Pair.Value->Type == EJson::Object && Pair.Key != TEXT("settings") && Reads(*Pair.Value->AsObject())) return true;
		return false;
	};
	for (const auto& V : Arr(D,TEXT("while_active")))
	{
		const auto& Entry = *V->AsObject();
		if (Entry.HasField(TEXT("if"))) return true;
		if (const auto* E = Obj(Entry,TEXT("amount")); E && Reads(*E)) return true;
	}
	return false;
}

const FJsonObject* StackingOf(const FJsonObject& D)
{
	const auto* Policy = Obj(D,TEXT("stacking"));
	return Policy && Policy->Values.Num() ? Policy : nullptr;
}
bool SharesClock(const FJsonObject* Policy) { return Policy && Str(*Policy,TEXT("time")) != TEXT("each"); }
static bool IsShared(const FJsonObject* Policy) { return Policy && Str(*Policy,TEXT("by")) != TEXT("none"); }

// Shared policies keep one membership record, ordered by the durable member sequence.
void FEffects::SaveGroup(const FString& Group)
{
	const auto* Saved = Find(TEXT("groups"),Group);
	TArray<TPair<int64,FString>> Members;
	if (Saved)
		for (const auto& V : Arr(*Saved,TEXT("members")))
			if (const auto* M = Member(V->AsString())) Members.Emplace(Int(*M,TEXT("sequence")),V->AsString());
	if (Members.IsEmpty()) return Erase(TEXT("groups"),Group);
	Members.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
	const auto& First = *Member(Members[0].Value);
	auto Row = MakeShared<FJsonObject>();
	for (const TCHAR* Field : {TEXT("owner"),TEXT("generation"),TEXT("effect"),TEXT("cue_group")})
		if (First.HasField(Field)) Row->SetField(Field,First.TryGetField(Field));
	FList Handles;
	for (const auto& Entry : Members) Handles.Add(MakeShared<FJsonValueString>(Entry.Value));
	Row->SetArrayField(TEXT("members"),MoveTemp(Handles));
	if (!Same(FJsonValueObject(Row),*Family(TEXT("groups"))->TryGetField(Group))) Table(TEXT("groups")).SetObjectField(Group,Row);
}

/** The persons behind a member that can be looked up by what they sent. */
static TArray<FString> Actors(const FEffects& E, const FJsonObject& M)
{
	TArray<FString> Names;
	const FString Owner = Str(M,TEXT("owner"));
	for (const TCHAR* Role : {TEXT("origin"),TEXT("source"),TEXT("use_owner")})
		if (const FString Actor = Str(M,Role); !Actor.IsEmpty() && Actor != Owner && (FCString::Strcmp(Role,TEXT("source")) || E.Target(Actor))) Names.AddUnique(Actor);
	return Names;
}

void FEffects::Enlist(const FString& Handle)
{
	const auto Row = Hold(Handle);
	const auto& M = *Row;
	const FString Owner = Str(M,TEXT("owner")), Group = Str(M,TEXT("group"));
	const int64 Order = Int(M,TEXT("sequence"));
	auto& Owners = Table(TEXT("owners"));
	Ensure(Ensure(Owners,Owner),TEXT("members")).SetNumberField(Handle,Order);
	for (const FString& Actor : Actors(*this,M)) Ensure(Ensure(Owners,Actor),TEXT("sent")).SetNumberField(Handle,Order);
	if (IsShared(StackingOf(ProgramOf(M))))
	{
		auto& Saved = Ensure(Table(TEXT("groups")),Group);
		auto Members = Arr(Saved,TEXT("members"));
		if (!Has(Members,Handle)) Members.Add(MakeShared<FJsonValueString>(Handle));
		Saved.SetArrayField(TEXT("members"),Members);
		SaveGroup(Group);
	}
	Watch(Handle,true);
	Moved.Add(Owner);
	Dirty.Add(Owner);
}

void FEffects::Delist(const FString& Handle)
{
	const auto Row = Hold(Handle);
	const auto& M = *Row;
	const FString Owner = Str(M,TEXT("owner")), Group = Str(M,TEXT("group"));
	auto Leave = [&](const FString& Name, const TCHAR* Part)
	{
		const auto* Index = Find(TEXT("owners"),Name);
		if (!Index) return;
		auto& Entry = Ensure(Table(TEXT("owners")),Name);
		if (Entry.HasField(Part))
		{
			auto& List = Ensure(Entry,Part);
			List.RemoveField(Handle);
			if (List.Values.IsEmpty()) Entry.RemoveField(Part);
		}
		if (!Entry.HasField(TEXT("members")) && !Entry.HasField(TEXT("sent"))) Erase(TEXT("owners"),Name);
	};
	Leave(Owner,TEXT("members"));
	for (const FString& Actor : Actors(*this,M)) Leave(Actor,TEXT("sent"));
	Watch(Handle,false);
	Table(TEXT("live")).RemoveField(Handle);
	if (Find(TEXT("groups"),Group)) SaveGroup(Group);
	// A former revision leaves with its last user.
	if (M.HasField(TEXT("pin")))
	{
		const FString Key = Str(M,TEXT("effect")) + TEXT("@") + LexToString(Int(M,TEXT("pin")));
		if (const auto* Former = Find(TEXT("programs"),Key))
		{
			const int64 Users = Int(*Former,TEXT("users")) - 1;
			if (Users > 0) Ensure(Table(TEXT("programs")),Key).SetNumberField(TEXT("users"),Users);
			else Erase(TEXT("programs"),Key);
		}
	}
	Moved.Add(Owner);
	Dirty.Add(Owner);
}

/** Deadline of one member on its own clock, or MAX_int64. A member that waits only asks for its input again. */
static int64 DueOf(const FJsonObject& M, bool& bWaits, int64& Asks)
{
	if (M.HasField(TEXT("paused_at"))) return MAX_int64;
	if (M.HasField(TEXT("blocked")))
	{
		bWaits = true;
		Asks = FMath::Min(Asks,Int(M,TEXT("capture_retry_at"),MAX_int64));
		return MAX_int64;
	}
	// An ending that was refused comes back at its own time.
	return FMath::Min(Int(M,TEXT("next"),MAX_int64),Int(M,M.HasField(TEXT("retry_at")) ? TEXT("retry_at") : TEXT("end"),MAX_int64));
}

TSet<FString> FEffects::Parked() const
{
	TSet<FString> Waiting;
	if (!Int(Rows(),TEXT("waiting"))) return Waiting;
	if (const auto* Owners = Family(TEXT("owners"))) EachTimes(*Owners,[&](const FString& Owner, const FJsonObject&, const FTimes& Times) { if (Times.bWaits) Waiting.Add(Owner); });
	// Whoever reads a waiting owner has to wait as well. A captured value needs nobody.
	const auto* Watches = Family(TEXT("watches"));
	auto Front = Waiting.Array();
	for (int32 I=0; Watches && I<Front.Num(); ++I)
	{
		const auto* Watch = Obj(*Watches,Front[I]);
		if (!Watch) continue;
		for (const TCHAR* Part : {TEXT("members"),TEXT("ticks")})
			if (const auto* Readers = Obj(*Watch,Part))
				for (const auto& Reader : Readers->Values)
				{
					const auto* M = Member(FString(*Reader.Key));
					if (!M || M->HasField(TEXT("paused_at"))) continue;
					const FString Owner = Str(*M,TEXT("owner"));
					if (!Waiting.Contains(Owner)) { Waiting.Add(Owner); Front.Add(Owner); }
				}
	}
	return Waiting;
}

int64 FEffects::NextDue(const TSet<FString>& Waiting) const
{
	int64 First = MAX_int64;
	if (const auto* Open = Find(TEXT("instant"),TEXT("now"))) First = Open->HasField(TEXT("clock")) ? C.Now : Int(*Open,TEXT("at"));
	// Conditions that a full page could not ask any more.
	if (const auto* Owed = Family(TEXT("dirty")))
		for (const auto& Pair : Owed->Values) First = FMath::Min(First,Pair.Value->Type == EJson::Number ? int64(Pair.Value->AsNumber()) : C.Now);
	if (const auto* Owners = Family(TEXT("owners")))
		EachTimes(*Owners,[&](const FString& Owner, const FJsonObject&, const FTimes& Times)
		{
			if (Times.Due < First && !Waiting.Contains(Owner)) First = Times.Due;
			if (!Waiting.IsEmpty()) First = FMath::Min(First,Times.Asks);
		});
	if (const auto* Controls = Family(TEXT("controls")))
		for (const auto& Pair : Controls->Values)
		{
			const auto& Step = *Pair.Value->AsObject();
			if (!Step.HasField(TEXT("clock")) && !Waiting.Contains(Str(Step,TEXT("owner")))) First = FMath::Min(First,Int(Step,TEXT("due"),MAX_int64));
		}
	// Lists of grants, luggage and chosen members that did not fit into one plan.
	for (const TCHAR* Name : {TEXT("sets"),TEXT("arrivals")})
		if (const auto* Waits = Family(Name))
			for (const auto& Pair : Waits->Values) if (Pair.Value->Type == EJson::Object) First = FMath::Min(First,Int(*Pair.Value->AsObject(),TEXT("pending"),MAX_int64));
	if (const auto* Chores = Family(TEXT("chores")))
		for (const auto& Pair : Chores->Values) First = FMath::Min(First,Pair.Value->Type == EJson::Object ? Int(*Pair.Value->AsObject(),TEXT("at"),C.Now) : C.Now);
	if (const auto* Queue = Family(TEXT("queue")))
		for (const auto& Pair : Queue->Values)
		{
			const auto& Job = *Pair.Value->AsObject();
			const auto* Step = Obj(Job,TEXT("step"));
			if (const int64 At = Int(Job,TEXT("due"),MAX_int64); Step && At < First && (Waiting.IsEmpty() || !ParkedRole(*Step,Waiting))) First = At;
		}
	return First;
}

void FEffects::Reckon()
{
	if (Moved.IsEmpty()) return;
	const int64 Known = Int(Rows(),TEXT("wake_at"),-2);
	int64 Waits = Int(Rows(),TEXT("waiting"));
	const int64 Before = Waits;
	auto Names = Moved.Array();
	Moved.Reset();
	Names.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	for (const FString& Owner : Names)
	{
		const auto* Row = Find(TEXT("owners"),Owner);
		int64 Due = MAX_int64, Asks = MAX_int64;
		bool bWaits = false;
		TSortedMap<FString,int64> Clocks;
		if (const auto* Members = Row ? Obj(*Row,TEXT("members")) : nullptr)
			for (const auto& Pair : Members->Values)
				if (const auto* M = Member(FString(*Pair.Key)))
				{
					const int64 At = DueOf(*M,bWaits,Asks);
					const FString Clock = Str(*M,TEXT("clock"));
					if (Clock.IsEmpty()) Due = FMath::Min(Due,At);
					else if (At != MAX_int64) { const auto* First = Clocks.Find(Clock); if (!First || At < *First) Clocks.Add(Clock,At); }
				}
		if (bAgenda)
		{
			const int64 At = AgendaClock.IsEmpty() ? Due : Clocks.FindRef(AgendaClock);
			if (At <= AgendaEnd && (AgendaClock.IsEmpty() || Clocks.Contains(AgendaClock))) Agenda.Add(Owner,At); else Agenda.Remove(Owner);
		}
		// Without a row the owner may have held the earliest deadline, or have been the one that waited.
		if (!Row) { bHolder = true; continue; }
		const int64 Old = Int(*Row,TEXT("due"),MAX_int64);
		const bool bWaited = Bool(*Row,TEXT("waits"));
		// Also when this very settlement had set it, for a beat that came at once.
		bHolder |= Old != MAX_int64 && Due > Old && (Old <= Known || Old <= Earliest);
		Earliest = FMath::Min(Earliest,Due);
		auto Expected = MakeShared<FJsonObject>();
		for (const auto& Pair : Clocks) Expected->SetNumberField(Pair.Key,Pair.Value);
		const auto* Saved = Obj(*Row,TEXT("clocks"));
		const bool bSameClocks = Saved ? Same(FJsonValueObject(Expected),*Row->TryGetField(TEXT("clocks"))) : Clocks.IsEmpty();
		const bool bSameAsks = Int(*Row,TEXT("asks"),MAX_int64) == Asks;
		if (Old == Due && bWaited == bWaits && bSameAsks && bSameClocks) continue;
		if (!bSameClocks || !bSameAsks) bQueueMoved = true;
		auto& Entry = Ensure(Table(TEXT("owners")),Owner);
		if (Due == MAX_int64) Entry.RemoveField(TEXT("due")); else Entry.SetNumberField(TEXT("due"),Due);
		if (Asks == MAX_int64) Entry.RemoveField(TEXT("asks")); else Entry.SetNumberField(TEXT("asks"),Asks);
		if (bWaits) Entry.SetBoolField(TEXT("waits"),true); else Entry.RemoveField(TEXT("waits"));
		if (Clocks.IsEmpty()) Entry.RemoveField(TEXT("clocks")); else Entry.SetObjectField(TEXT("clocks"),Expected);
		Waits += int32(bWaits) - int32(bWaited);
	}
	if (Waits && bHolder)
	{
		Waits = 0;
		if (const auto* Owners = Family(TEXT("owners"))) EachTimes(*Owners,[&](const FString&, const FJsonObject&, const FTimes& Times) { Waits += Times.bWaits; });
	}
	if (Waits == Before) return;
	bQueueMoved = true;
	if (Waits) Head().SetNumberField(TEXT("waiting"),Waits); else Head().RemoveField(TEXT("waiting"));
}

int64 FEffects::Tally() const
{
	int64 Count = 0;
	for (const TCHAR* Name : {TEXT("live"),TEXT("owners"),TEXT("groups"),TEXT("watches")}) if (const auto* Table_ = Family(Name)) Count += Table_->Values.Num();
	return Count;
}

void FEffects::Index()
{
	Reckon();
	// The rows of a former release are not complete yet. Their conversion ends with this.
	if (IsFormer() && !bBegins) return;
	Appoint();
	if (bTorn)
	{
		FString Refusal;
		Mend();
		Try([&] { return Reconcile(); },Refusal);
		Reckon();
		Appoint();
	}
	if (const int64 Count = Tally(); Int(Rows(),TEXT("tally"),-1) != Count) Head().SetNumberField(TEXT("tally"),Count);
}

void FEffects::Appoint()
{
	const int64 Known = Int(Rows(),TEXT("wake_at"),-2);
	const bool bNew = Int(Rows(),TEXT("layout")) != CurrentLayout || Known == -2;
	if (!bNew && !bQueueMoved && !bHolder && Earliest == MAX_int64) return;
	// The saved minimum stays right while nobody who held it moved on. A large world is then not read again.
	int64 Wake = MAX_int64;
	if (bNew || bHolder || bQueueMoved || Int(Rows(),TEXT("waiting"))) Wake = NextDue(Parked());
	else Wake = FMath::Min(Known < 0 ? MAX_int64 : Known,Earliest);
	if (Wake == MAX_int64) Wake = -1;
	if (Wake != Known) Head().SetNumberField(TEXT("wake_at"),Wake);
	if (bNew) Head().SetNumberField(TEXT("layout"),CurrentLayout);
	const bool bClocks = bQueueMoved || bHolder || bNew;
	bQueueMoved = bHolder = false;
	Earliest = MAX_int64;
	if (!bClocks) return;
	auto Heads = MakeShared<FJsonObject>();
	auto Merge = [&](const FString& Clock, int64 At)
	{
		if (At != MAX_int64) Heads->SetNumberField(Clock,FMath::Min(At,Int(*Heads,Clock,MAX_int64)));
	};
	if (const auto* Owners = Family(TEXT("owners")))
		EachTimes(*Owners,[&](const FString&, const FJsonObject& Row, const FTimes& Times)
		{
			if (const auto* Clocks = Times.bClocks ? Obj(Row,TEXT("clocks")) : nullptr)
				for (const auto& Entry : Clocks->Values) Merge(FString(*Entry.Key),int64(Entry.Value->AsNumber()));
		});
	if (const auto* Controls = Family(TEXT("controls")))
		for (const auto& Pair : Controls->Values)
			if (const FString Clock = Str(*Pair.Value->AsObject(),TEXT("clock")); !Clock.IsEmpty()) Merge(Clock,Int(*Pair.Value->AsObject(),TEXT("due")));
	const auto Saved = Rows().TryGetField(TEXT("clocks"));
	if (Heads->Values.IsEmpty()) { if (Saved) Head().RemoveField(TEXT("clocks")); }
	else if (!Saved || !Same(FJsonValueObject(Heads),*Saved)) Head().SetObjectField(TEXT("clocks"),Heads);
}

int64 NextWake(const FJsonObject& Root, int64 Now)
{
	const auto* State = Obj(Root,TEXT("effects"));
	if (!State || State->Values.IsEmpty()) return -1;
	// Rows of a former release are converted first.
	if (Int(*State,TEXT("layout")) != CurrentLayout) return State->HasField(TEXT("live")) || State->HasField(TEXT("queue")) ? 0 : -1;
	const int64 First = Int(*State,TEXT("wake_at"),-1);
	if (First >= 0 && First <= Now) return First;
	if (const auto* Heads = Obj(*State,TEXT("clocks")))
	{
		const auto* Rules = Obj(Root,TEXT("rules"));
		const auto* Calendars = Rules ? Obj(*Rules,TEXT("calendars")) : nullptr;
		for (const auto& Pair : Heads->Values)
			if (const auto* Row = Calendars ? Obj(*Calendars,FString(*Pair.Key)) : nullptr; Row && Int(*Row,TEXT("cursor")) >= int64(Pair.Value->AsNumber())) return 0;
	}
	// Another feature changed somebody whom an effect reads.
	if (const auto* Watches = Obj(*State,TEXT("watches")))
	{
		bool bUnseen = false;
		EachUnseen(Obj(Root,TEXT("attributes")),*Watches,[&](const FString&) { bUnseen = true; });
		if (bUnseen) return 0;
	}
	return First;
}

void AddFollowers(const FJsonObject& Owners, const FPlace& Place, TArray<FPlace>& Out)
{
	const auto* Row = Obj(Owners,Place.Key);
	if (!Row) return;
	if (const auto* Index = Obj(*Row,TEXT("readers")))
	{
		if (const auto* Edges = Obj(*Index,Place.Value))
			for (const auto& Pair : Edges->Values)
			{
				FString Who, What;
				if (FString(*Pair.Key).Split(TEXT("/"),&Who,&What)) Out.AddUnique(FPlace(Who,What)); else Out.AddUnique(FPlace(FString(*Place.Key),FString(*Pair.Key)));
			}
		return;
	}
	// Attributes builds its index with the next change of this owner.
	if (const auto* Fields = Obj(*Row,TEXT("attributes")))
		for (const auto& Pair : Fields->Values)
		{
			const auto& D = *Pair.Value->AsObject();
			const auto* Formula = Obj(D,TEXT("formula"));
			if ((Formula ? Str(*Formula,TEXT("attribute")) : Str(D,TEXT("cap_id"))) == Place.Value) Out.AddUnique(FPlace(Place.Key,Pair.Key));
		}
}

bool Concerns(const FJsonObject& Root, const FString& Owner)
{
	const auto* State = Obj(Root,TEXT("effects"));
	if (!State || State->Values.IsEmpty()) return false;
	if (Int(*State,TEXT("layout")) != CurrentLayout) return State->HasField(TEXT("live"));
	const auto* Watches = Obj(*State,TEXT("watches"));
	if (!Watches || Watches->Values.IsEmpty()) return false;
	auto ReadsOf = [Watches](const FString& Who) { const auto* Watch = Obj(*Watches,Who); return Watch ? Obj(*Watch,TEXT("reads")) : nullptr; };
	const auto* Attributes = Obj(Root,TEXT("attributes"));
	const auto* Owners = Attributes ? Obj(*Attributes,TEXT("owners")) : nullptr;
	const auto* Row = Owners ? Obj(*Owners,Owner) : nullptr;
	const auto* Fields = Row ? Obj(*Row,TEXT("attributes")) : nullptr;
	if (!Fields) return ReadsOf(Owner) != nullptr;
	// The pools themselves, and every attribute that follows from one of them, also on somebody else.
	TArray<FPlace> Moving;
	for (const auto& Pair : Fields->Values) if (Str(*Pair.Value->AsObject(),TEXT("kind")) == TEXT("pool")) Moving.Emplace(Owner,Pair.Key);
	for (int32 I=0; I<Moving.Num(); ++I)
	{
		const FPlace Now = Moving[I];
		if (const auto* Read = ReadsOf(Now.Key); Read && (Read->HasField(TEXT("*")) || Read->HasField(Now.Value))) return true;
		AddFollowers(*Owners,Now,Moving);
	}
	return false;
}

bool FollowChanges(FESGContext& C)
{
	FEffects E(C);
	if (E.Rows().Values.IsEmpty() || Int(E.Rows(),TEXT("layout")) != CurrentLayout) return true;
	if (!E.Welcome() || !E.Reconcile()) return false;
	E.Index();
	return true;
}

int64 FEffects::Following(const TCHAR* Counter) const
{
	const bool bMember = !FCString::Strcmp(Counter,TEXT("sequence")), bChild = !FCString::Strcmp(Counter,TEXT("queue_sequence"));
	const FString Name = bMember ? TEXT("live") : bChild ? TEXT("queue") : TEXT("controls"), Prefix = bMember ? TEXT("effect_") : bChild ? TEXT("child_") : TEXT("");
	int64 Order = Int(Rows(),Counter) + 1;
	const auto* Given = Family(Name);
	if (!Given || !Given->HasField(Prefix + LexToString(Order))) return Order;
	for (const auto& Pair : Given->Values)
		if (const FString Number = FString(*Pair.Key).Mid(Prefix.Len()); Number.IsNumeric()) Order = FMath::Max(Order,FCString::Atoi64(*Number) + 1);
	return Order;
}

void Quote(FJsonObject& Answer, const FJsonObject& Row, std::initializer_list<const TCHAR*> Words, std::initializer_list<const TCHAR*> Numbers)
{
	for (const TCHAR* Field : Words) if (Row.HasTypedField<EJson::String>(Field)) Answer.SetStringField(Field,Str(Row,Field));
	for (const TCHAR* Field : Numbers) if (Row.HasTypedField<EJson::Number>(Field)) Answer.SetNumberField(Field,Int(Row,Field));
}

bool FEffects::IsSound(const FString& Name, const FString& Key) const
{
	const bool bChild = Name == TEXT("queue");
	const auto* Row = Find(Name,Key);
	const int64 Order = Row ? Int(*Row,TEXT("sequence")) : 0;
	if (Order < 1 || Order > Int(Rows(),bChild ? TEXT("queue_sequence") : TEXT("sequence")) || Key != (bChild ? TEXT("child_") : TEXT("effect_")) + LexToString(Order)) return false;
	if (bChild) return Obj(*Row,TEXT("step")) && OptionalIntegers(*Row,{TEXT("due")},0,LastMillisecond);
	// An effect belongs to one life of its owner, and a beat needs a rhythm.
	return Int(*Row,TEXT("generation")) == GenerationOf(Str(*Row,TEXT("owner"))) && !ProgramOf(*Row).Values.IsEmpty() && Str(*Row,TEXT("handle")) == Key && !Str(*Row,TEXT("owner")).IsEmpty() && !Str(*Row,TEXT("group")).IsEmpty() &&
		(!Row->HasField(TEXT("next")) || Int(*Row,TEXT("period")) > 0) && OptionalIntegers(*Row,{TEXT("end"),TEXT("next"),TEXT("paused_at"),TEXT("blocked"),TEXT("period"),TEXT("ordinal")},0,LastMillisecond);
}

bool FEffects::Verify(bool bRepair, bool& bChanged, TArray<FString>* Wrong)
{
	// Build the indexes on a view of the members alone and compare. Never infer a lost member or job from an index.
	if (!Wrong) for (const TCHAR* Name : {TEXT("live"),TEXT("queue")})
		if (const auto* Records = Family(Name))
			for (const auto& Pair : Records->Values)
				if (!IsSound(Name,FString(*Pair.Key))) return C.Fail(FString(Name) == TEXT("live") ? TEXT("invalid_member") : TEXT("invalid_retry"));
	FESGContext View;
	View.Root = Share(*C.Root);
	View.Now = C.Now;
	View.Issuer = C.Issuer;
	View.Scope = C.Scope;
	FEffects Fresh(View);
	for (const TCHAR* Name : {TEXT("owners"),TEXT("groups"),TEXT("watches"),TEXT("clocks"),TEXT("wake_at"),TEXT("waiting")}) Fresh.Head().RemoveField(Name);
	for (const FString& Handle : Fresh.Everybody())
		if (const auto* M = Fresh.Member(Handle); Str(*M,TEXT("handle")) == Handle && !Str(*M,TEXT("owner")).IsEmpty() && !Str(*M,TEXT("group")).IsEmpty()) Fresh.Enlist(Handle);
	// What a watch has seen belongs to it. A new one would hide a change that nobody has looked at yet.
	if (const auto* Watches = Fresh.Family(TEXT("watches")))
		for (const FString& Owner : World::SortedKeys(*Watches))
		{
			auto& Entry = Ensure(Fresh.Table(TEXT("watches")),Owner);
			const auto* Saved = Find(TEXT("watches"),Owner);
			const auto Then = Saved ? Saved->TryGetField(TEXT("reads")) : nullptr, Now = Entry.TryGetField(TEXT("reads"));
			const bool bSame = Saved && (Then ? Now && Same(*Then,*Now) : !Now);
			if (!Entry.HasField(TEXT("members"))) { Entry.RemoveField(TEXT("life")); Entry.RemoveField(TEXT("seen")); }
			else
			{
				Entry.SetNumberField(TEXT("life"),bSame ? Int(*Saved,TEXT("life"),-2) : -2);
				Entry.SetNumberField(TEXT("seen"),bSame ? Int(*Saved,TEXT("seen")) : 0);
			}
		}
	Fresh.bQueueMoved = true;
	Fresh.Reckon();
	Fresh.Appoint();
	const auto& Expected = Fresh.Rows();
	for (const TCHAR* Name : {TEXT("owners"),TEXT("groups"),TEXT("watches"),TEXT("clocks"),TEXT("wake_at"),TEXT("waiting")})
	{
		const auto Saved = Rows().TryGetField(Name), Right = Expected.TryGetField(Name);
		// No family is an empty one, and nobody has to write down that nothing is due.
		auto Empty = [](const TSharedPtr<FJsonValue>& V) { return !V || (V->Type == EJson::Object ? V->AsObject()->Values.IsEmpty() : V->Type == EJson::Number && V->AsNumber() < 0); };
		if ((Empty(Saved) && Empty(Right)) || (Saved && Right && Same(*Saved,*Right))) continue;
		bChanged = true;
		if (Wrong)
		{
			const auto* Was = Family(Name);
			const auto* Is = Obj(Expected,Name);
			TSet<FString> Keys;
			for (const auto* Part : {Was,Is}) if (Part) for (const auto& Pair : Part->Values) Keys.Add(FString(*Pair.Key));
			TArray<FString> Sorted = Keys.Array();
			Sorted.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
			for (const FString& Key : Sorted)
			{
				const auto A = Was ? Was->TryGetField(Key) : nullptr, B = Is ? Is->TryGetField(Key) : nullptr;
				if (!A || !B || !Same(*A,*B)) Wrong->Add(FString(Name) + TEXT("/") + Key);
			}
			if (Keys.IsEmpty()) Wrong->Add(Name);
		}
		if (!bRepair) continue;
		if (!Right) Head().RemoveField(Name);
		else if (Right->Type == EJson::Object) Head().SetObjectField(Name,Clone(*Right->AsObject()));
		else Head().SetField(Name,Right);
	}
	return true;
}

void FEffects::Mend()
{
	bTorn = false;
	bool bAny = false;
	TArray<FString> Wrong;
	FString Refusal;
	const TGuardValue<TSharedRef<FJsonObject>> Answer(C.Output,C.Output);
	if (!Try([&] { return Verify(true,bAny,&Wrong); },Refusal)) return;
	// The conditions of these owners are asked again. A lost effect has left its values behind.
	for (const FString& Place : Wrong) if (FString Owner = Place; Owner.RemoveFromStart(TEXT("owners/"),ESearchCase::CaseSensitive)) Dirty.Add(Owner);
	const auto Lost = Orphans(*this);
	for (int32 I=0; I<FMath::Min(Lost.Num(),32); ++I)
		if (Try([&] { return Retract(*this,Lost[I]); },Refusal)) { Dirty.Add(Lost[I].Key); Wrong.Add(TEXT("live/") + Lost[I].Value); }
	if (Wrong.IsEmpty()) return;
	UE_LOG(LogExtendedSQLGameplay,Log,TEXT("Rows of effects are missing in scope %s. Repaired: %s"),*C.Scope,*FString::Join(Wrong,TEXT(", ")).Left(512));
	Mended.Append(Wrong);
}

// A former release kept finished jobs, one row for each cooldown, plain counters for chains, and no index by owner.
// It also left out the kind of a source in the key of a group.
// An empty policy used to mean one refreshing effect for each target, and nobody read the field clock. Saved definitions keep
// that until the project publishes them again.
static void KeepRules(FJsonObject& D)
{
	if (const auto* Policy = Obj(D,TEXT("stacking")); Policy && Policy->Values.IsEmpty()) Ensure(D,TEXT("stacking")).SetStringField(TEXT("by"),TEXT("target"));
	D.RemoveField(TEXT("clock"));
}

/** A former release found a captured number by the text of the node that reads it. New definitions name the place of the
 * node instead, and so do these rows from now on. An attribute may have got another name before, which has changed the
 * node but not the text. */
static void KeepCaptures(FJsonObject& Row)
{
	const auto* Old = Obj(Row,TEXT("program"));
	const auto* Saved = Obj(Row,TEXT("snapshots"));
	if (!Old || !Saved || Saved->Values.IsEmpty()) return;
	auto Next = Clone(*Old), Taken = Clone(*Saved), Known = MakeShared<FJsonObject>();
	TArray<TPair<FString,FJsonObject*>> Nodes;
	TFunction<void(FJsonObject&,const FString&)> Visit = [&](FJsonObject& Node, const FString& Path)
	{
		if (Str(Node,TEXT("when")) == TEXT("start") && !Node.HasField(TEXT("slot"))) Nodes.Emplace(Path,&Node);
		for (const auto& Pair : Node.Values)
		{
			if (Pair.Value->Type == EJson::Object) Visit(*Pair.Value->AsObject(),Path + TEXT("/") + Pair.Key);
			if (Pair.Value->Type != EJson::Array) continue;
			int32 Index = 0;
			for (const auto& V : Pair.Value->AsArray())
			{
				if (V->Type == EJson::Object) Visit(*V->AsObject(),Path + TEXT("/") + Pair.Key + TEXT("/") + LexToString(Index));
				++Index;
			}
		}
	};
	Visit(*Next,TEXT("program"));
	TSet<FString> Found;
	for (const auto& Node : Nodes)
		if (const FString Text = Json(*Node.Value); Taken->HasField(Text))
		{
			Known->SetField(Node.Key,Taken->TryGetField(Text));
			Found.Add(Text);
		}
	for (const FString& Text : Found) Taken->RemoveField(Text);
	auto Nameless = [](const FJsonObject& Node)
	{
		auto Copy = MakeShared<FJsonObject>(Node);
		Copy->RemoveField(TEXT("attribute"));
		return Json(*Copy);
	};
	for (const auto& Node : Nodes)
	{
		if (Known->HasField(Node.Key)) continue;
		TArray<TSharedPtr<FJsonValue>> Values;
		TSharedPtr<FJsonObject> Then;
		for (const auto& Pair : Taken->Values) if (Decode(FString(*Pair.Key),Then) && Nameless(*Then) == Nameless(*Node.Value)) Values.Add(Pair.Value);
		if (Values.Num() == 1) Known->SetField(Node.Key,Values[0]);
	}
	for (const auto& Node : Nodes) Node.Value->SetStringField(TEXT("slot"),Node.Key);
	Row.SetObjectField(TEXT("program"),Next);
	Row.SetObjectField(TEXT("snapshots"),Known);
}

/** The tables of a former release in the order of their conversion. Its indexes go first, because the members write new ones. */
static const TCHAR* const FormerTables[] = {TEXT("retry_queue"),TEXT("groups"),TEXT("watches"),TEXT("catalog"),TEXT("actions"),TEXT("live"),TEXT("queue"),TEXT("descendants"),
	TEXT("cooldowns"),TEXT("prepared"),TEXT("unresolved")};
/** A command converts so many rows by itself. A larger world goes page by page. */
static constexpr int32 FormerAtOnce = 200, FormerPage = 96;

bool FEffects::IsFormer() const { return !Rows().Values.IsEmpty() && Int(Rows(),TEXT("layout")) != CurrentLayout; }

/** How many members and waiting children belong to each chain. */
static TMap<FString,int32> ChainsOf(const FEffects& E)
{
	TMap<FString,int32> Open;
	for (const TCHAR* Name : {TEXT("live"),TEXT("queue")})
		if (const auto* Rows = E.Family(Name))
			for (const auto& Pair : Rows->Values)
				if (const FString Chain = Pair.Value->Type == EJson::Object ? Str(*Pair.Value->AsObject(),TEXT("chain")) : FString(); !Chain.IsEmpty()) ++Open.FindOrAdd(Chain);
	return Open;
}

bool FEffects::ConvertRow(const FString& Name, const FString& Key)
{
	const auto* Row = Find(Name,Key);
	if (Listed(TEXT("retry_queue groups watches"),Name)) { Erase(Name,Key); return true; }
	if (Name == TEXT("cooldowns"))
	{
		const auto Value = Family(Name)->TryGetField(Key);
		if (Value->Type != EJson::Number) return false;
		Erase(Name,Key);
		FString Owner, Rest, Generation, Label;
		if (Key.Split(TEXT("/"),&Owner,&Rest) && Rest.Split(TEXT("/"),&Generation,&Label) && Value->AsNumber() > C.Now && FCString::Atoi64(*Generation) == GenerationOf(Owner))
		{
			auto& Rests = Ensure(Table(Name),Owner);
			Rests.SetNumberField(TEXT("generation"),GenerationOf(Owner));
			Ensure(Rests,TEXT("rests")).SetField(Label,Value);
		}
		return true;
	}
	if (!Row) { Erase(Name,Key); return true; }
	if (Name == TEXT("catalog"))
	{
		// A project publishes its definitions before the world is opened. Those are new already.
		if (!Row->HasField(TEXT("do")) && Int(*Row,TEXT("revision")) > 0) return false;
		auto Saved = Clone(*Row);
		KeepRules(*Saved);
		auto D = Program(*Saved);
		D->SetStringField(TEXT("effect"),Key);
		if (Int(*D,TEXT("revision")) < 1) D->SetNumberField(TEXT("revision"),1);
		Table(Name).SetObjectField(Key,D);
		return true;
	}
	if (Name == TEXT("actions"))
	{
		if (!Row->HasField(TEXT("do"))) return false;
		Ensure(Table(Name),Key).RemoveField(TEXT("do"));
		return true;
	}
	if (Name == TEXT("live"))
	{
		auto& M = Edit(Key);
		if (Obj(M,TEXT("program"))) KeepRules(Ensure(M,TEXT("program")));
		KeepCaptures(M);
		const auto& D = ProgramOf(M);
		const auto* Policy = StackingOf(D);
		if (Policy && Str(*Policy,TEXT("by")) == TEXT("source"))
		{
			TArray<FString> Parts;
			Str(M,TEXT("group")).ParseIntoArray(Parts,TEXT("/"),false);
			if (Parts.Num() == 6)
			{
				// Owner, generation, effect, provider, source, grant. What came through a settlement had another provider.
				if (M.HasField(TEXT("chain"))) Parts[3] = TEXT("effects");
				else if (Parts[3] == TEXT("effects")) Parts[3] = TEXT("rules");
				if (M.HasField(TEXT("source_kind"))) Parts.Add(Str(M,TEXT("source_kind")));
				M.SetStringField(TEXT("group"),FString::Join(Parts,TEXT("/")));
			}
		}
		M.SetBoolField(TEXT("follows"),IsLiving(D));
		Enlist(Key);
		// The former release may have left a change that nobody has asked about yet. So everybody is asked once.
		TMap<FString,TSet<FString>> Living;
		TSet<FString> Striking;
		Reads(*Member(Key),Living,Striking);
		for (const auto& Pair : Living)
			if (const auto* Watch = Find(TEXT("watches"),Pair.Key); Watch && Watch->HasField(TEXT("members"))) Ensure(Table(TEXT("watches")),Pair.Key).SetNumberField(TEXT("life"),-2);
		return true;
	}
	if (Name == TEXT("queue"))
	{
		if (!Obj(*Row,TEXT("step"))) { Erase(Name,Key); return true; }
		const FString Status = Str(*Row,TEXT("status"));
		auto& Job = Ensure(Table(Name),Key);
		if (Obj(Job,TEXT("program"))) KeepRules(Ensure(Job,TEXT("program")));
		if (Status == TEXT("waiting")) Job.SetNumberField(TEXT("due"),Int(Job,TEXT("created")));
		else if (Status == TEXT("retrying")) Job.SetNumberField(TEXT("due"),Int(Job,TEXT("retry_at"),Int(Job,TEXT("due"))));
		else Job.SetNumberField(TEXT("closed_at"),C.Now);
		Job.RemoveField(TEXT("retry_at"));
		return true;
	}
	if (Name == TEXT("prepared"))
	{
		if (Row->HasField(TEXT("consumed")) || Int(*Row,TEXT("until")) <= C.Now) { Erase(Name,Key); return true; }
		if (!Obj(*Row,TEXT("program"))) return false;
		auto& Launch = Ensure(Table(Name),Key);
		KeepRules(Ensure(Launch,TEXT("program")));
		KeepCaptures(Launch);
		return true;
	}
	if (Name != TEXT("unresolved")) return false;
	if (!Listed(TEXT("recovered discarded"),Str(*Row,TEXT("status"))))
	{
		const auto* Kept = Obj(*Row,TEXT("member"));
		if (!Kept || !Obj(*Kept,TEXT("program"))) return false;
		auto& M = Ensure(Ensure(Table(Name),Key),TEXT("member"));
		KeepRules(Ensure(M,TEXT("program")));
		KeepCaptures(M);
		return true;
	}
	auto& Closed = Ensure(Table(Name),Key);
	for (const TCHAR* Field : {TEXT("member"),TEXT("payload")}) Closed.RemoveField(Field);
	Closed.SetNumberField(TEXT("closed_at"),C.Now);
	return true;
}

// The place is a cursor in the rows, so an interrupted conversion goes on where it was. Everybody else waits meanwhile, or
// reads a copy that is converted as a whole.
bool FEffects::ConvertPage(int64& Budget)
{
	if (!IsFormer()) return true;
	for (const TCHAR* Name : {TEXT("retry_head"),TEXT("wake_at")}) if (Rows().HasField(Name)) Head().RemoveField(Name);
	int64 Stage = FMath::Max<int64>(0,Int(Rows(),TEXT("convert_stage")));
	FString After = Str(Rows(),TEXT("convert_after"));
	for (; Stage < UE_ARRAY_COUNT(FormerTables); ++Stage, After.Reset())
	{
		const FString Name = FormerTables[Stage];
		const bool bChains = Name == TEXT("descendants");
		const auto* Saved = Family(Name);
		const TMap<FString,int32> Open = bChains ? ChainsOf(*this) : TMap<FString,int32>();
		TSet<FString> Known;
		if (Saved) for (const auto& Pair : Saved->Values) Known.Add(FString(*Pair.Key));
		for (const auto& Pair : Open) Known.Add(Pair.Key);
		TArray<FString> Keys = Known.Array();
		Keys.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		for (const FString& Key : Keys)
		{
			if (!After.IsEmpty() && Key.Compare(After,ESearchCase::CaseSensitive) <= 0) continue;
			if (Budget <= 0)
			{
				Reckon();
				Head().SetNumberField(TEXT("convert_stage"),Stage);
				Head().SetStringField(TEXT("convert_after"),After);
				return false;
			}
			After = Key;
			if (!bChains) { if (ConvertRow(Name,Key)) --Budget; continue; }
			// A chain used to be a plain number, and stayed after its last effect.
			--Budget;
			const int32 Members = Open.FindRef(Key);
			if (!Members) { Erase(Name,Key); continue; }
			const auto* Rows_ = Family(Name);
			const auto* Chain = Find(Name,Key);
			const int64 Count = FMath::Max<int64>(Members,Chain ? Int(*Chain,TEXT("count")) : Rows_ ? Int(*Rows_,Key) : 0);
			auto Next = MakeShared<FJsonObject>();
			Next->SetNumberField(TEXT("count"),Count);
			Next->SetNumberField(TEXT("open"),Members);
			Table(Name).SetObjectField(Key,Next);
		}
	}
	for (const TCHAR* Field : {TEXT("convert_stage"),TEXT("convert_after")}) if (Rows().HasField(Field)) Head().RemoveField(Field);
	Head().SetNumberField(TEXT("layout"),CurrentLayout);
	bQueueMoved = true;
	Index();
	return true;
}

bool FEffects::IsSmall() const
{
	int64 Count = 0;
	for (const TCHAR* Name : FormerTables) if (const auto* Table_ = Family(Name)) Count += int64(Table_->Values.Num()) * (FCString::Strcmp(Name,TEXT("live")) ? 1 : 3);
	// A page has begun with a large one.
	return Count <= FormerAtOnce && !Rows().HasField(TEXT("convert_stage"));
}

/** Is the world being opened? Nobody plays then, and one feature may have to wait for the rows of another. */
static bool IsOpening(const FJsonObject& Root)
{
	const auto* Rules = Obj(Root,TEXT("rules"));
	const auto* Sessions = Rules ? Obj(*Rules,TEXT("sessions")) : nullptr;
	const auto* Current = Sessions ? Obj(*Sessions,TEXT("current")) : nullptr;
	return Current && Str(*Current,TEXT("status")) == TEXT("opening");
}

bool FEffects::Convert()
{
	if (!IsFormer())
	{
		// Somebody has edited the file, or a damaged one was repaired with what was left of it.
		if (Rows().HasField(TEXT("tally")) && Int(Rows(),TEXT("tally")) != Tally()) { Mend(); Index(); }
		return true;
	}
	int64 Budget = MAX_int64;
	return (IsSmall() || IsOpening(*C.Root)) && ConvertPage(Budget);
}

int64 FEffects::FormerRows(int64 Limit) { return FormerPage * FMath::Clamp<int64>(Limit * 4,4,32) / 32; }

FReading::FReading(FESGContext& Context) : C(Context), Saved(Context.Root)
{
	FEffects E(C);
	bCopy = E.IsFormer();
	if (!bCopy) { E.Convert(); return; }
	C.Root = Share(*Saved);
	int64 Budget = MAX_int64;
	FEffects(C).ConvertPage(Budget);
}
FReading::~FReading() { if (bCopy) C.Root = Saved; }
}
