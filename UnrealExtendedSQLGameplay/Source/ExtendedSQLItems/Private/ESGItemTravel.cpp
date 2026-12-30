// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemUpkeep.h"
#include "ESGItemWork.h"
#include "ESGTransfer.h"
#include "Hash/CityHash.h"

// What a character takes along on a journey to another world: the containers that say so, with everything in them.
// Every stack is a record of its own, because it may change hands in the visited world. Its name there and at home
// can differ, the record keeps its key.
namespace ESGItems
{
using EStage = EESGTransferStage;

static FString Keyed(const TCHAR* Prefix, const FString& Text)
{
	return FString::Printf(TEXT("%s_%016llx"),Prefix,CityHash64(reinterpret_cast<const char*>(*Text),Text.Len() * sizeof(TCHAR)));
}

/** One departure of one character. Abroad every unit is marked with it and with its record, because companions can
 * give things to each other. Whoever comes home first brings them, and home has to know whose departure they left. */
static FString TripOf(const FESGTransfer& T) { return Keyed(TEXT("trip"),FString::Join(TArray<FString>{T.Origin,T.Character,T.TransferId},TEXT("|"))); }

/** The key of a stack on its journeys. It stays the same when the stack has already travelled. */
static FString RecordOf(const FStore& S, const FString& World, const FString& Holder, const FString& Key)
{
	const auto& Row = *S.Stack(Key);
	const FString Known = Str(Row,TEXT("record"));
	return Known.IsEmpty() ? Keyed(TEXT("item"),FString::Join(TArray<FString>{World,Holder,Key,LexToString(Int(Row,TEXT("birth")))},TEXT("|"))) : Known;
}

/** The containers of a character that travel. */
static TArray<FString> TravelRoots(FStore& S, const FString& Holder)
{
	TArray<FString> Roots;
	for (const auto& Name : Ordered(S.Rows(TEXT("containers"))))
	{
		const auto& B = *S.Bag(Name);
		if (B.HasField(TEXT("parent")) || S.Player(Name) != Holder) continue;
		if (const auto Travels = S.Rule(B,TEXT("travels")); Travels && Travels->Type == EJson::Boolean && Travels->AsBool()) Roots.Add(Name);
	}
	return Roots;
}

/** A container without its contents. The limits of its kind come along, because the other world may not know the kind. */
static FRow PackBag(const FStore& S, const FJsonObject& B)
{
	auto Row = MakeShared<FJsonObject>();
	CopyLimits(B,*Row);
	if (!B.HasField(TEXT("kind"))) return Row;
	Row->SetStringField(TEXT("kind"),Str(B,TEXT("kind")));
	if (const auto* Kind = Obj(S.Rows(TEXT("kinds")),Str(B,TEXT("kind"))))
	{
		auto Limits = MakeShared<FJsonObject>();
		CopyLimits(*Kind,*Limits);
		Row->SetObjectField(TEXT("limits"),Limits);
	}
	return Row;
}
static bool UnpackBag(FStore& S, const FJsonObject& Data, FJsonObject& B)
{
	const FString Kind = Str(Data,TEXT("kind"));
	if (Obj(S.Rows(TEXT("kinds")),Kind)) B.SetStringField(TEXT("kind"),Kind);
	else if (const auto* Limits = Obj(Data,TEXT("limits"))) CopyLimits(*Limits,B);
	CopyLimits(Data,B);
	return ValidLimits(S.C,B,true);
}

/** The whole ticket has to fit into one request of the core. */
static bool FitsTicket(const FJsonObject& Records)
{
	static constexpr int32 MostText = 97000, MostEscaped = 116000;
	const FString Text = Json(Records);
	int32 Length = Text.Len();
	for (const TCHAR Letter : Text) Length += Letter == TEXT('"') || Letter == TEXT('\\');
	return Text.Len() <= MostText && Length <= MostEscaped;
}

static FRow PackStack(FStore& S, const FString& Key, const FEntry& E, const FString& Container, const FString& Trip, int32 MostLots)
{
	const FRow Folded = Clone(*S.Stack(Key));
	if (MostLots && Arr(*Folded,TEXT("lots")).Num() > MostLots) S.Tighten(*Folded,MostLots);
	const auto& Row = *Folded;
	auto Data = MakeShared<FJsonObject>();
	Data->SetStringField(TEXT("stack"),Str(Row,TEXT("home"),Key));
	for (const auto* K : {TEXT("item"),TEXT("count"),TEXT("quality"),TEXT("variant"),TEXT("provenance"),TEXT("cost_shape"),TEXT("state")})
		if (Row.HasField(K)) Data->SetField(K,Row.TryGetField(K));
	// A container confines what stays in it by itself, wherever it is laid down.
	for (const auto* K : {TEXT("locked"),TEXT("bound")}) if (Row.HasField(K)) Data->SetBoolField(K,true);
	const FRules R = S.Rules(*S.Bag(Container));
	if (R.HasNames() && R.Names->IsValidIndex(E.Slot)) Data->SetStringField(TEXT("slot_name"),Str(*(*R.Names)[E.Slot]->AsObject(),TEXT("name")));
	else if (E.Slot >= 0)
	{
		Data->SetNumberField(TEXT("slot"),E.Slot);
		if (Bool(Row,TEXT("turn"))) Data->SetBoolField(TEXT("turn"),true);
	}
	// The clocks of two worlds differ. What travels is the time that is left.
	const auto& D = S.DefinitionOf(Row);
	const int64 Now = S.Time(D);
	if (E.Expires != Never)
	{
		Data->SetNumberField(TEXT("left"),E.Expires - Now);
		if (D.HasField(TEXT("clock"))) Data->SetField(TEXT("clock"),D.TryGetField(TEXT("clock")));
	}
	FList Lots;
	for (const auto& V : Arr(Row,TEXT("lots")))
	{
		const auto& Old = *V->AsObject();
		auto Lot = MakeShared<FJsonObject>();
		for (const auto* K : {TEXT("birth"),TEXT("units"),TEXT("start"),TEXT("end"),TEXT("cost"),TEXT("parts"),TEXT("state")}) if (Old.HasField(K)) Lot->SetField(K,Old.TryGetField(K));
		if (Old.HasField(TEXT("expires"))) Lot->SetNumberField(TEXT("left"),Int(Old,TEXT("expires")) - Now);
		// What came with the journey of somebody else says so. The world where that journey began has to know.
		if (const FString Mark = Str(Old,TEXT("mark")); !Mark.IsEmpty() && !Mark.StartsWith(Trip + TEXT("/"))) Lot->SetStringField(TEXT("mark"),Mark);
		Lots.Add(Value(Lot));
	}
	Data->SetArrayField(TEXT("lots"),Lots);
	return Data;
}

/** Write one record for each stack and one for the containers and pins. */
static bool PackAll(FStore& S, const FESGTransfer& T, const FString& Holder, const TSet<FString>& Targets, int32 MostLots, FJsonObject& Records, FString& Problem)
{
	const bool bHome = T.Stage == EStage::Depart;
	const FString& World = bHome ? T.Origin : T.Destination;
	auto Add = [&](const FString& Key, const TCHAR* Kind, FRow Data)
	{
		auto Record = MakeShared<FJsonObject>();
		Record->SetStringField(TEXT("owner"),T.Character);
		Record->SetStringField(TEXT("kind"),Kind);
		Record->SetNumberField(TEXT("version"),1);
		Record->SetObjectField(TEXT("data"),Data);
		Records.SetObjectField(Key,Record);
	};
	auto Bags = MakeShared<FJsonObject>(), Pins = MakeShared<FJsonObject>();
	TMap<FString,FString> Known;
	for (const auto& Root : TravelRoots(S,Holder))
	{
		Bags->SetObjectField(Str(*S.Bag(Root),TEXT("home"),Root),PackBag(S,*S.Bag(Root)));
		S.Each(Root,[&](const FString& Key, const FEntry& E, const FString& Container)
		{
			const auto& Row = *S.Stack(Key);
			// The host learns what has to stay behind first.
			const TCHAR* Why = E.bHeld ? TEXT("reserved_cargo") : Targets.Contains(Key) ? TEXT("outstanding_claim") : Linked(Row) ? TEXT("linked_cargo") :
				!Bool(S.DefinitionOf(Row),TEXT("portable"),true) ? TEXT("excluded_cargo") : nullptr;
			if (Why) { if (Problem.IsEmpty()) Problem = Why; return; }
			auto Data = PackStack(S,Key,E,Container,TripOf(T),MostLots);
			const auto& B = *S.Bag(Container);
			// A bag is always visited before its contents.
			if (B.HasField(TEXT("parent"))) Data->SetStringField(TEXT("into"),Known.FindRef(Str(B,TEXT("parent"))));
			else Data->SetStringField(TEXT("bag"),Str(B,TEXT("home"),Container));
			if (!E.Inner.IsEmpty())
			{
				auto Inner = PackBag(S,*S.Bag(E.Inner));
				Inner->SetStringField(TEXT("name"),Str(*S.Bag(E.Inner),TEXT("home"),E.Inner));
				Data->SetObjectField(TEXT("inner"),Inner);
			}
			FString Record = RecordOf(S,World,Holder,Key);
			// Two things never share a record, whatever they brought from earlier journeys.
			while (Records.HasField(Record)) Record = Keyed(TEXT("item"),Record + TEXT("|") + Key);
			Known.Add(Key,Record);
			Add(Record,TEXT("item"),Data);
		});
	}
	if (!Problem.IsEmpty()) return false;
	for (const auto& Pair : S.Rows(TEXT("pins")).Values)
	{
		const auto& Pin = *Pair.Value->AsObject();
		const auto* Record = Known.Find(Str(Pin,TEXT("stack")));
		if (!Record || Str(Pin,TEXT("owner")) != Holder) continue;
		Pins->SetObjectField(Str(Pin,TEXT("pin")),FNote().Id(TEXT("record"),*Record).Id(TEXT("mode"),Str(Pin,TEXT("mode"),TEXT("hotbar"))).Row);
	}
	if (Bags->Values.IsEmpty()) return true;
	auto Data = MakeShared<FJsonObject>();
	Data->SetObjectField(TEXT("bags"),Bags);
	if (Pins->Values.Num()) Data->SetObjectField(TEXT("pins"),Pins);
	Add(Keyed(TEXT("bags"),Holder),TEXT("item_bags"),Data);
	return true;
}

bool PackItems(const FESGTransfer& T, const FString& Holder, const FJsonObject& State, FJsonObject& Records, FString& Problem)
{
	// Nobody receives this. The owner is coming again and goes on with what was found here, also with work that is not done.
	if (T.CalledOff) return true;
	FESGContext C;
	C.Root = MakeShared<FJsonObject>(State);
	C.Now = T.Now;
	FStore S(C);
	const bool bHome = T.Stage == EStage::Depart;
	// What the visited world could not use goes home as it came. The rest is packed anew.
	const auto* Luggage = Obj(S.Rows(TEXT("luggage")),Holder);
	for (const auto& Key : Ordered(Records))
	{
		const FString Kind = Str(*Obj(Records,Key),TEXT("kind"));
		if (Kind == TEXT("item_bags") || (Kind == TEXT("item") && !(Luggage && Includes(Arr(*Luggage,TEXT("records")),Key)))) Records.RemoveField(Key);
	}
	TSet<FString> Targets;
	for (const TCHAR* Family : {TEXT("jobs"),TEXT("attempts")})
		for (const auto& Pair : S.Rows(Family).Values)
		{
			const auto& Work = *Pair.Value->AsObject();
			const FString Status = Str(Work,TEXT("status")), Who = Str(Work,TEXT("issuer"));
			if (Status == TEXT("pending")) Targets.Add(Str(Work,TEXT("stack")));
			if (bHome || (Who != T.Player && Who != Holder)) continue;
			// At home the work goes on. In a world that the character leaves it would have nobody to finish it.
			if (Works(Work) || Status == TEXT("claim") || Status == TEXT("pending") || Status == TEXT("refund_due") || Bool(Work,TEXT("owed"))) { Problem = TEXT("outstanding_claim"); return false; }
		}
	// Whoever bought coins one by one a hundred times has many prices to carry. The ticket takes them exactly if it can.
	// Otherwise neighbouring prices of a stack are averaged further, its total stays the same.
	const auto Others = MakeShared<FJsonObject>(Records);
	if (TravelRoots(S,Holder).IsEmpty()) return true;
	for (const int32 MostLots : {0,8,2,1})
	{
		Records.Values = Others->Values;
		if (!PackAll(S,T,Holder,Targets,MostLots,Records,Problem)) return false;
		if (FitsTicket(Records)) return true;
	}
	Problem = TEXT("too_much_cargo");
	return false;
}

bool InstallItems(const FESGTransfer& T, const FString& Holder, const FJsonObject& State, const FJsonObject& Records, TArray<TSharedPtr<FJsonValue>>& Steps, FString&)
{
	auto Step = MakeShared<FJsonObject>();
	Step->SetStringField(TEXT("owner"),Holder);
	Step->SetStringField(TEXT("trip"),TripOf(T));
	// CarryIn takes away what was brought then, and leaves the rest.
	if (T.CalledOff) return true;
	if (T.Stage == EStage::Depart || T.Stage == EStage::Export)
	{
		FESGContext C;
		C.Root = MakeShared<FJsonObject>(State);
		FStore S(C);
		if (TravelRoots(S,Holder).IsEmpty() && !S.Rows(TEXT("luggage")).HasField(Holder) && !S.Rows(TEXT("visitors")).HasField(Holder)) return true;
		Step->SetStringField(TEXT("do"),TEXT("item_carry_out"));
		Step->SetBoolField(TEXT("keep"),T.Stage == EStage::Depart);
	}
	else
	{
		auto Stacks = MakeShared<FJsonObject>();
		for (const auto& Pair : Records.Values)
		{
			const auto& Record = *Pair.Value->AsObject();
			const FString Kind = Str(Record,TEXT("kind"));
			const auto* Data = Obj(Record,TEXT("data"));
			if (Kind == TEXT("item")) Stacks->SetObjectField(Pair.Key,Clone(*Data));
			else if (Kind == TEXT("item_bags"))
				for (const auto* K : {TEXT("bags"),TEXT("pins")}) if (const auto* Rows = Obj(*Data,K)) Step->SetObjectField(K,Clone(*Rows));
		}
		FESGContext C;
		C.Root = MakeShared<FJsonObject>(State);
		if (Stacks->Values.IsEmpty() && !Step->HasField(TEXT("bags")) && !(T.Stage == EStage::Admit && FStore(C).Rows(TEXT("visitors")).HasField(Holder))) return true;
		Step->SetStringField(TEXT("do"),TEXT("item_carry_in"));
		Step->SetBoolField(TEXT("home"),T.Stage != EStage::Admit);
		if (T.Stage == EStage::Cancel) Step->SetBoolField(TEXT("cancelled"),true);
		Step->SetObjectField(TEXT("stacks"),Stacks);
	}
	Steps.Add(Value(Step));
	return true;
}

// ---- The two steps of a journey

static FNote CargoNote(const FString& Holder, int32 Stacks, bool bArrived) { return FNote().Id(TEXT("owner"),Holder).Number(TEXT("stacks"),Stacks).Flag(TEXT("arrived"),bArrived); }

/** Take away what has just been packed. At home the empty containers wait for the character. */
bool CarryOut(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	FStore S(C);
	const FString Holder = Str(A,TEXT("owner"));
	int32 Count = 0;
	for (const auto& Root : TravelRoots(S,Holder))
	{
		TArray<FString> Inside, Bags;
		bool bHeld = false;
		S.Each(Root,[&](const FString& Key, const FEntry& E, const FString&)
		{
			Inside.Add(Key);
			if (!E.Inner.IsEmpty()) Bags.Add(E.Inner);
			bHeld |= E.bHeld;
		});
		if (bHeld) return C.Fail(TEXT("reserved_cargo"));
		S.RemoveAll(Inside);
		if (Bool(A,TEXT("keep"))) S.Reopen(Root,false);
		else Bags.Add(Root);
		for (const auto& Name : Bags) S.Family(TEXT("containers")).RemoveField(Name);
		Count += Inside.Num();
	}
	for (const TCHAR* Family : {TEXT("luggage"),TEXT("visitors")}) if (S.Rows(Family).HasField(Holder)) S.Family(Family).RemoveField(Holder);
	if (Bool(A,TEXT("keep")) && A.HasField(TEXT("trip")))
	{
		auto& Trip = Ensure(S.Family(TEXT("trips")),Holder);
		Trip.SetStringField(TEXT("trip"),Str(A,TEXT("trip")));
		Trip.RemoveField(TEXT("given"));
	}
	// What a visitor remembered for a container that has left with them.
	for (const auto& Index : Ordered(S.Rows(TEXT("presets"))))
	{
		const auto& Saved = *Obj(S.Rows(TEXT("presets")),Index);
		if (Str(Saved,TEXT("owner")) == Holder && !S.Bag(Str(Saved,TEXT("container")))) S.Family(TEXT("presets")).RemoveField(Index);
	}
	C.Output->SetNumberField(TEXT("count"),Count);
	// Nobody gained or lost anything. The things are with their owner in another world.
	return S.Finish(TEXT("item_carried"),CargoNote(Holder,Count,false).Row,FString());
}

/** A free name for a container, the wanted one if possible. */
static FString FreeName(FStore& S, const FString& Wish)
{
	if (Id(Wish) && !S.Bag(Wish)) return Wish;
	FString Name;
	do Name = FString::Printf(TEXT("bag_%lld"),S.Advance(TEXT("container_sequence")));
	while (S.Bag(Name));
	return Name;
}

/** Where the arrivals go: the names of the containers and the stacks that lie already. */
struct FCargo
{
	const FJsonObject& A;
	FString Holder;
	bool bHome = false;
	FString Trip;
	TMap<FString,FString> Bags, Placed;
};

/** A world notes which units of its travellers come back with somebody else, a companion or a visitor, and takes the marks
 * off. When a departure is called off its giver gets only the rest. When it was called off before, nobody brings anything
 * of it. Returns the units that exist here already. */
static int64 Reckon(FStore& S, const FCargo& Cargo, bool bCancelled, FJsonObject& Stacks)
{
	static constexpr int32 MostVoid = 32;
	int64 Void = 0;
	TMap<FString,FString> Away;
	TSet<FString> Cancelled;
	for (const auto& Pair : S.Rows(TEXT("trips")).Values)
	{
		const auto& Trip = *Pair.Value->AsObject();
		if (Trip.HasField(TEXT("trip"))) Away.Add(Str(Trip,TEXT("trip")),FString(*Pair.Key));
		for (const auto& V : Arr(Trip,TEXT("void"))) Cancelled.Add(V->AsString());
	}
	const auto* Own = Cargo.bHome ? Obj(S.Rows(TEXT("trips")),Cargo.Holder) : nullptr;
	// A visitor whose earlier visit nobody has ended brings the same units again. They were noted then.
	const bool bNoted = !Cargo.bHome && S.Rows(TEXT("visitors")).HasField(Cargo.Holder);
	const auto* Given = bCancelled && Own && Str(*Own,TEXT("trip")) == Cargo.Trip ? Obj(*Own,TEXT("given")) : nullptr;
	TMap<FString,TMap<FString,int64>> Brought;
	for (const auto& Record : Ordered(Stacks))
	{
		const auto* Data = Obj(Stacks,Record);
		if (!Data) continue;
		int64 Skip = Given ? Int(*Given,Record) : 0, Lost = 0;
		bool bMarked = false;
		FList Lots;
		for (const auto& V : Arr(*Data,TEXT("lots")))
		{
			const auto* Old = World::AsRow(V);
			if (!Old) { Lots.Add(V); continue; }
			const int64 Units = Int(*Old,TEXT("end")) - Int(*Old,TEXT("start"));
			auto Lot = Clone(*Old);
			FString Trip, Of;
			// After a journey that was called off everything is as it was before, also the marks.
			if (!bCancelled && Str(*Old,TEXT("mark")).Split(TEXT("/"),&Trip,&Of))
			{
				bMarked = true;
				Lot->RemoveField(TEXT("mark"));
				if (Cancelled.Contains(Trip)) { Lost += FMath::Max<int64>(Units,0); continue; }
				if (const auto* Giver = bNoted ? nullptr : Away.Find(Trip); Giver && Id(Of) && Units > 0) Brought.FindOrAdd(*Giver).FindOrAdd(Of) += Units;
			}
			if (const int64 Gone = FMath::Clamp<int64>(Units,0,Skip))
			{
				Skip -= Gone;
				Lost += Gone;
				if (Gone == Units) continue;
				Lot->SetNumberField(TEXT("start"),Int(*Old,TEXT("start")) + Gone);
			}
			Lots.Add(Value(Lot));
		}
		if (!bMarked && !Lost) continue;
		Void += Lost;
		if (Lots.IsEmpty()) { Stacks.RemoveField(Record); continue; }
		auto& Row = Ensure(Stacks,Record);
		if (Lost)
		{
			const int64 Count = Int(Row,TEXT("count"));
			FJsonObject Gone;
			if (const auto* D = S.Definition(KnownItem(S,Str(Row,TEXT("item"))))) SplitState(*D,Row,Gone,Lost,Count);
			Row.SetNumberField(TEXT("count"),Count - Lost);
		}
		Row.SetArrayField(TEXT("lots"),Lots);
	}
	for (const auto& Giver : Brought)
	{
		auto& Units = Ensure(Ensure(S.Family(TEXT("trips")),Giver.Key),TEXT("given"));
		for (const auto& Pair : Giver.Value) Units.SetNumberField(Pair.Key,Int(Units,Pair.Key) + Pair.Value);
	}
	if (!Own) return Void;
	// This journey is over.
	auto& Trip = Ensure(S.Family(TEXT("trips")),Cargo.Holder);
	for (const auto* K : {TEXT("trip"),TEXT("given")}) Trip.RemoveField(K);
	if (bCancelled && !Cargo.Trip.IsEmpty())
	{
		auto Over = Arr(Trip,TEXT("void"));
		Over.Add(Value(Cargo.Trip));
		if (Over.Num() > MostVoid) Over.RemoveAt(0,Over.Num() - MostVoid);
		Trip.SetArrayField(TEXT("void"),Over);
	}
	if (Trip.Values.IsEmpty()) S.Family(TEXT("trips")).RemoveField(Cargo.Holder);
	return Void;
}

static bool OpenBags(FStore& S, FCargo& Cargo)
{
	auto& C = S.C;
	const auto* Bags = Obj(Cargo.A,TEXT("bags"));
	if (!Bags) return true;
	const TSet<FString> Ready(TravelRoots(S,Cargo.Holder));
	for (const auto& Name : Ordered(*Bags))
	{
		const auto* Data = Obj(*Bags,Name);
		const auto* Here = S.Bag(Name);
		// At home the character finds the own container again, also when it does not travel any more.
		if (Here && !Here->HasField(TEXT("parent")) && S.Player(Name) == Cargo.Holder && (Cargo.bHome || Ready.Contains(Name))) { Cargo.Bags.Add(Name,Name); continue; }
		auto Limits = MakeShared<FJsonObject>();
		if (!Data || !Id(Name) || !UnpackBag(S,*Data,*Limits))
		{
			if (!Cargo.bHome) return C.Fail(TEXT("invalid_cargo"));
			// At home its contents find another place.
			C.Error.Reset();
			C.Where.Reset();
			continue;
		}
		const FString Mine = FreeName(S,Name);
		auto& B = S.EditBag(Mine);
		for (const auto& Limit : Limits->Values) B.SetField(Limit.Key,Limit.Value);
		B.SetNumberField(TEXT("birth"),S.Advance(TEXT("container_sequence")));
		B.SetStringField(TEXT("owner"),Cargo.Holder);
		if (!Cargo.bHome)
		{
			B.SetBoolField(TEXT("travels"),true);
			if (Mine != Name) B.SetStringField(TEXT("home"),Name);
		}
		Cargo.Bags.Add(Name,Mine);
		S.Reopen(Mine,false);
	}
	return true;
}

/** The stack that a record describes, as a new thing of this world. */
static TSharedPtr<FJsonObject> Unpack(FStore& S, const FCargo& Cargo, const FString& Record, const FJsonObject& Data)
{
	auto& C = S.C;
	auto Refuse = [&](const TCHAR* Why) { C.Fail(Why); return TSharedPtr<FJsonObject>(); };
	const FString Item = KnownItem(S,Str(Data,TEXT("item")));
	const auto* D = S.Definition(Item);
	if (!D) return Refuse(TEXT("not_known"));
	if (!Data.HasField(TEXT("count")) || !CountValid(Data) || !ValidShape(Data) || !OptionalIds(Data,{TEXT("variant"),TEXT("provenance")}) ||
		!OptionalFields(Data,EJson::Number,{TEXT("quality"),TEXT("left")}) || !OptionalFields(Data,EJson::Object,{TEXT("state")})) return Refuse(TEXT("invalid_cargo"));
	auto Row = MakeShared<FJsonObject>();
	Row->SetStringField(TEXT("item"),Item);
	for (const auto* K : {TEXT("count"),TEXT("quality"),TEXT("variant"),TEXT("provenance"),TEXT("cost_shape")}) if (Data.HasField(K)) Row->SetField(K,Data.TryGetField(K));
	if (const auto* State = Obj(Data,TEXT("state"))) Row->SetObjectField(TEXT("state"),Clone(*State));
	if (Bool(Data,TEXT("locked"))) Row->SetBoolField(TEXT("locked"),true);
	if (Bool(Data,TEXT("bound"))) Row->SetStringField(TEXT("bound"),Cargo.Holder);
	Row->SetNumberField(TEXT("birth"),S.Advance(TEXT("created")));
	FList Lots;
	int64 Sum = 0, First = Never;
	// The time that is left counts on while both worlds measure it alike. At home nothing spoils that does not spoil there.
	const int64 Time = S.Time(*D);
	const bool bLasts = D->HasField(TEXT("lasts")), bSameClock = Str(Data,TEXT("clock")) == Str(*D,TEXT("clock")) && (bLasts || !Cargo.bHome);
	for (const auto& V : Arr(Data,TEXT("lots")))
	{
		const auto* Old = World::AsRow(V);
		if (!Old || !OptionalFields(*Old,EJson::Object,{TEXT("parts"),TEXT("state")})) return Refuse(TEXT("invalid_cargo"));
		const int64 Units = Int(*Old,TEXT("units")), From = Int(*Old,TEXT("start")), Until = Int(*Old,TEXT("end")), Cost = Int(*Old,TEXT("cost"),Old->HasField(TEXT("cost")) ? -1 : 0);
		if (Units < 1 || Units > MaxUnits || From < 0 || From >= Until || Until > Units || Cost < 0 || Cost > MaxLotCost) return Refuse(TEXT("invalid_cargo"));
		if (const auto* Parts = Obj(*Old,TEXT("parts")))
			for (const auto& Part : Parts->Values)
				if (const int64 Amount = Int(*Parts,FString(*Part.Key),-1); !Id(FString(*Part.Key)) || Amount < 0 || Amount > MaxLotCost) return Refuse(TEXT("invalid_cargo"));
		auto Lot = MakeShared<FJsonObject>();
		for (const auto* K : {TEXT("units"),TEXT("start"),TEXT("end"),TEXT("cost")}) if (Old->HasField(K)) Lot->SetField(K,Old->TryGetField(K));
		for (const auto* K : {TEXT("parts"),TEXT("state")}) if (const auto* Rows = Obj(*Old,K)) Lot->SetObjectField(K,Clone(*Rows));
		// The numbers of lots belong to one world, and one ticket can carry numbers of two. Every slice gets a new one.
		Lot->SetNumberField(TEXT("birth"),S.Advance(TEXT("created")));
		Lot->SetStringField(TEXT("origin"),TEXT("travel"));
		if (Cargo.bHome) { if (Old->HasField(TEXT("mark"))) Lot->SetStringField(TEXT("mark"),Str(*Old,TEXT("mark"))); }
		else if (!Cargo.Trip.IsEmpty()) Lot->SetStringField(TEXT("mark"),Cargo.Trip + TEXT("/") + Record);
		const auto& Rest = Old->HasField(TEXT("left")) ? *Old : Data;
		const bool bLeft = bSameClock && Rest.HasField(TEXT("left"));
		if (bLeft || bLasts)
		{
			const int64 Due = bLeft ? Time + Int(Rest,TEXT("left")) : Deadline(*D,Time);
			Lot->SetNumberField(TEXT("expires"),Due);
			First = FMath::Min(First,Due);
		}
		Sum += Until - From;
		Lots.Add(Value(Lot));
	}
	if (Sum != Int(Data,TEXT("count"))) return Refuse(TEXT("invalid_cargo"));
	if (First != Never) Row->SetNumberField(TEXT("expires"),First);
	Row->SetArrayField(TEXT("lots"),Lots);
	// At home a newer definition must never keep the things of the player out.
	if (Cargo.bHome) FitState(C,*D,*Row);
	if (!ValidState(C,*D,*Row)) return nullptr;
	Refresh(*D,*Row);
	return Row;
}

/** Put one arrival down, in its old place or in any free one. */
static bool Lay(FStore& S, FCargo& Cargo, const FString& Record, const FJsonObject& Data, bool bOldPlace, const FString& Instead = FString())
{
	auto& C = S.C;
	FString To = Instead;
	if (To.IsEmpty())
	{
		// The bag around it may have gone to somebody else.
		const auto* Parent = Cargo.Placed.Find(Str(Data,TEXT("into")));
		const auto* Around = Parent ? S.Stack(*Parent) : nullptr;
		if (Around) To = Str(*Around,TEXT("inner"));
		if (const auto* Bag = To.IsEmpty() ? Cargo.Bags.Find(Str(Data,TEXT("bag"))) : nullptr) To = *Bag;
		if (To.IsEmpty() && Cargo.Bags.Num()) To = Cargo.Bags.CreateConstIterator()->Value;
	}
	if (To.IsEmpty() || !S.Bag(To)) return C.Fail(TEXT("no_place"));
	const auto Row = Unpack(S,Cargo,Record,Data);
	if (!Row) return false;
	const FString Wish = Str(Data,TEXT("stack")), Name = Id(Wish) && !S.Stack(Wish) ? Wish : S.Next();
	const auto* Inner = Obj(Data,TEXT("inner"));
	Row->SetStringField(TEXT("record"),Record);
	if (!Cargo.bHome && Name != Wish) Row->SetStringField(TEXT("home"),Wish);
	auto Line = MakeShared<FJsonObject>();
	if (bOldPlace || Inner) Line->SetBoolField(TEXT("separate"),true);
	if (bOldPlace) for (const auto* K : {TEXT("slot"),TEXT("slot_name"),TEXT("turn")}) if (Data.HasField(K)) Line->SetField(K,Data.TryGetField(K));
	FPiece P(Row.ToSharedRef());
	P.Key = Name;
	P.Line = &*Line;
	if (!S.Place(P,To)) return false;
	const FString Mine = P.Made.Num() ? P.Made[0] : P.Into;
	Cargo.Placed.Add(Record,Mine);
	if (!Inner) return true;
	if (!P.Made.Num() || Int(*S.Stack(Mine),TEXT("count")) != 1) return C.Fail(TEXT("invalid_cargo"));
	const FString Wanted = Str(*Inner,TEXT("name")), Bag = FreeName(S,Wanted);
	auto& B = S.EditBag(Bag);
	B.SetNumberField(TEXT("birth"),S.Advance(TEXT("container_sequence")));
	B.SetStringField(TEXT("parent"),Mine);
	if (!UnpackBag(S,*Inner,B)) return false;
	if (!Cargo.bHome && Bag != Wanted) B.SetStringField(TEXT("home"),Wanted);
	S.Edit(Mine).SetStringField(TEXT("inner"),Bag);
	S.Reopen(Bag,false);
	return true;
}

static void RestorePins(FStore& S, const FCargo& Cargo)
{
	const auto* Pins = Obj(Cargo.A,TEXT("pins"));
	if (!Pins) return;
	for (const auto& Name : Ordered(*Pins))
	{
		const auto* Data = Obj(*Pins,Name);
		const auto* Key = Data ? Cargo.Placed.Find(Str(*Data,TEXT("record"))) : nullptr;
		if (!Key || !S.Stack(*Key) || !Id(Name)) continue;
		const FString Mode = Str(*Data,TEXT("mode"));
		S.Family(TEXT("pins")).SetObjectField(Cargo.Holder + TEXT("/") + Name,FNote().Id(TEXT("stack"),*Key).Id(TEXT("owner"),Cargo.Holder).Id(TEXT("pin"),Name)
			.Id(TEXT("mode"),Mode == TEXT("equipment") ? Mode : FString(TEXT("hotbar"))).Row);
		S.Review(*Key);
	}
}

/** The container at home for what finds no place in the bags. Things only come out of it. */
static FString Overflow(FStore& S, const FString& Holder)
{
	for (const auto& Name : Ordered(S.Rows(TEXT("containers"))))
	{
		// A trunk of the player with a few places is no refuge.
		const FRules R = S.Rules(*S.Bag(Name));
		if (S.Player(Name) == Holder && !S.Bag(Name)->HasField(TEXT("parent")) && R.Role == TEXT("luggage") && R.Places == Unbounded && R.Weight == Never && R.StackLimit == MaxUnits && !R.Accepts) return Name;
	}
	const FString Name = FreeName(S,TEXT("luggage"));
	auto& B = S.EditBag(Name);
	B.SetNumberField(TEXT("birth"),S.Advance(TEXT("container_sequence")));
	B.SetStringField(TEXT("owner"),Holder);
	B.SetStringField(TEXT("role"),TEXT("luggage"));
	B.SetStringField(TEXT("deposits"),TEXT("none"));
	S.Reopen(Name,false);
	return Name;
}

/** Lay one arrival down: in its old place, in any free one, or at home in the luggage. */
static bool FindPlace(FESGContext& C, FCargo& Cargo, const FString& Record, const FJsonObject& Data, FString& Refusal)
{
	for (int32 Try=0; Try<(Cargo.bHome ? 3 : 2); ++Try)
	{
		FCargo Trial{Cargo.A,Cargo.Holder,Cargo.bHome,Cargo.Trip,Cargo.Bags,Cargo.Placed};
		if (!C.Attempt([&]
		{
			FStore S(C);
			S.bUnlimited = Cargo.bHome;
			return Lay(S,Trial,Record,Data,Try == 0,Try == 2 ? Overflow(S,Cargo.Holder) : FString()) && S.Finish(nullptr,MakeShared<FJsonObject>(),FString());
		},Refusal)) continue;
		Cargo.Placed = MoveTemp(Trial.Placed);
		return true;
	}
	return false;
}

/** The things of a player never vanish at home, and never keep the player out. What cannot be unpacked yet waits here,
 * for example until the release that knows the item is installed. */
static void Park(FESGContext& C, const FString& Holder, FString Key, const FJsonObject& Data, const FString& Reason)
{
	auto& Parcels = Ensure(C.State(TEXT("items")),TEXT("parcels"));
	while (Parcels.HasField(Key)) Key = Keyed(TEXT("item"),Key + TEXT("|") + Holder);
	auto Row = Clone(Data);
	for (const auto* K : {TEXT("tries"),TEXT("retry_at"),TEXT("stuck")}) Row->RemoveField(K);
	Row->SetStringField(TEXT("issuer"),Holder);
	Row->SetNumberField(TEXT("since"),C.Now);
	Row->SetStringField(TEXT("reason"),Id(Reason) ? Reason : FString(TEXT("refused")));
	Parcels.SetObjectField(Key,Row);
}

bool OpenParcel(FESGContext& C, const FString& Key)
{
	const FJsonObject Nothing;
	const FRow Parcel = Clone(*Obj(FStore(C).Rows(TEXT("parcels")),Key));
	FCargo Cargo{Nothing,Str(*Parcel,TEXT("issuer")),true};
	{
		FStore S(C);
		for (const auto& Root : TravelRoots(S,Cargo.Holder))
		{
			Cargo.Bags.Add(Root,Root);
			// The bag around it may lie here already.
			S.Each(Root,[&](const FString& Stack, const FEntry&, const FString&)
			{
				if (const FString Record = Str(*S.Stack(Stack),TEXT("record")); !Record.IsEmpty()) Cargo.Placed.Add(Record,Stack);
			});
		}
	}
	FString Refusal;
	if (!FindPlace(C,Cargo,Key,*Parcel,Refusal)) return C.Fail(Refusal);
	Ensure(C.State(TEXT("items")),TEXT("parcels")).RemoveField(Key);
	C.EmitOwned(TEXT("item_carried"),CargoNote(Cargo.Holder,1,true).Row);
	return C.Error.IsEmpty();
}

/** Take away what a visitor brought on an earlier journey that home has called off. It is at home again. What was found
 * here stays, also a bag around it. */
static bool Discard(FStore& S, const FString& Holder, const FString& Trip)
{
	for (const auto& Root : TravelRoots(S,Holder))
	{
		TArray<FString> Inside;
		S.Each(Root,[&](const FString& Key, const FEntry& E, const FString&) { if (!E.bHeld) Inside.Add(Key); });
		// Contents go before the bag around them.
		for (int32 I=Inside.Num()-1; I>=0; --I)
		{
			const FString& Key = Inside[I];
			const auto& Row = *S.Stack(Key);
			const FString Inner = Str(Row,TEXT("inner"));
			int64 Units = 0;
			FList Left;
			for (const auto& V : Arr(Row,TEXT("lots")))
			{
				if (Str(*V->AsObject(),TEXT("mark")).StartsWith(Trip + TEXT("/"))) Units += Int(*V->AsObject(),TEXT("end")) - Int(*V->AsObject(),TEXT("start"));
				else Left.Add(V);
			}
			if (!Units || (!Inner.IsEmpty() && S.In(Inner).Stacks.Num())) continue;
			const int64 Count = Int(Row,TEXT("count"));
			if (Left.IsEmpty())
			{
				S.Remove(Key);
				if (!Inner.IsEmpty()) S.Family(TEXT("containers")).RemoveField(Inner);
				continue;
			}
			auto& Mine = S.Edit(Key);
			FJsonObject Gone;
			SplitState(S.DefinitionOf(Mine),Mine,Gone,Units,Count);
			Mine.SetNumberField(TEXT("count"),Count - Units);
			Mine.SetArrayField(TEXT("lots"),Left);
			S.Tighten(Mine);
			Touch(Mine);
		}
	}
	return S.Finish(nullptr,MakeShared<FJsonObject>(),FString());
}

bool CarryIn(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	FCargo Cargo{A,Str(A,TEXT("owner")),Bool(A,TEXT("home")),Str(A,TEXT("trip"))};
	const auto* Packed = Obj(A,TEXT("stacks"));
	const FRow Stacks = Packed ? Clone(*Packed) : MakeShared<FJsonObject>();
	int64 Void = 0;
	if (Cargo.bHome)
	{
		FStore S(C);
		Void = Reckon(S,Cargo,Bool(A,TEXT("cancelled")),*Stacks);
	}
	else if (!Cargo.Trip.IsEmpty())
	{
		FStore S(C);
		const auto* Earlier = Obj(S.Rows(TEXT("visitors")),Cargo.Holder);
		if (const FString Trip = Earlier ? Str(*Earlier,TEXT("trip")) : FString(); !Trip.IsEmpty() && Trip != Cargo.Trip)
		{
			if (!Discard(S,Cargo.Holder,Trip)) return false;
			// What could not be unpacked then was brought as well.
			if (S.Rows(TEXT("luggage")).HasField(Cargo.Holder)) S.Family(TEXT("luggage")).RemoveField(Cargo.Holder);
		}
		Void = Reckon(S,Cargo,false,*Stacks);
		Ensure(Ensure(C.State(TEXT("items")),TEXT("visitors")),Cargo.Holder).SetStringField(TEXT("trip"),Cargo.Trip);
	}
	// A bag comes before its contents.
	TArray<FString> Arrivals;
	TSet<FString> Seen;
	TFunction<void(const FString&,int32)> Visit = [&](const FString& Record, int32 Depth)
	{
		const auto* Data = Obj(*Stacks,Record);
		if (!Data || Seen.Contains(Record)) return;
		Seen.Add(Record);
		// Bags lie eight deep at most. In a damaged record the order does not matter.
		if (Depth < 10) Visit(Str(*Data,TEXT("into")),Depth + 1);
		Arrivals.Add(Record);
	};
	for (const auto& Record : Ordered(*Stacks)) Visit(Record,0);
	if (Arrivals.Num() != Stacks->Values.Num()) return C.Fail(TEXT("invalid_cargo"));
	auto Report = [&](int32 Count, const FList& Kept)
	{
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetNumberField(TEXT("count"),Count);
		if (Kept.Num()) C.Output->SetArrayField(TEXT("kept"),Kept);
		if (Void) C.Output->SetNumberField(TEXT("void"),Void);
		return true;
	};
	auto Note = [&](int32 Count) { auto N = CargoNote(Cargo.Holder,Count,true); if (Void) N.Number(TEXT("void"),Void); return N; };
	FString Refusal;
	// Usually everything lies again as it did before.
	const FCargo Before = Cargo;
	if (C.Attempt([&]
	{
		FStore S(C);
		S.bUnlimited = Cargo.bHome;
		if (!OpenBags(S,Cargo)) return false;
		for (const auto& Record : Arrivals) if (!Lay(S,Cargo,Record,*Obj(*Stacks,Record),true)) return false;
		RestorePins(S,Cargo);
		return S.Finish(TEXT("item_carried"),Note(Arrivals.Num()).Row,FString());
	},Refusal)) return Report(Arrivals.Num(),{});
	// Otherwise one by one. Each finds the best place that is left.
	FCargo Now{A,Before.Holder,Before.bHome,Before.Trip};
	{
		FStore S(C);
		if (!OpenBags(S,Now) || !S.Finish(nullptr,MakeShared<FJsonObject>(),FString())) return false;
	}
	FList Kept;
	for (const auto& Record : Arrivals)
	{
		const auto& Data = *Obj(*Stacks,Record);
		// Abroad the contents of a bag that this world does not know stay packed with it.
		const bool bWithBag = !Now.bHome && Includes(Kept,Str(Data,TEXT("into")));
		if (!bWithBag && FindPlace(C,Now,Record,Data,Refusal)) continue;
		if (Now.bHome) Park(C,Now.Holder,Record,Data,Refusal);
		Kept.Add(Value(Record));
	}
	FStore S(C);
	if (Kept.Num() && !Now.bHome) Ensure(S.Family(TEXT("luggage")),Now.Holder).SetArrayField(TEXT("records"),Kept);
	RestorePins(S,Now);
	const int32 Count = Arrivals.Num() - Kept.Num();
	if (!S.Finish(TEXT("item_carried"),Note(Count).Number(TEXT("kept"),Kept.Num()).Row,FString())) return false;
	return Report(Count,Kept);
}
}
