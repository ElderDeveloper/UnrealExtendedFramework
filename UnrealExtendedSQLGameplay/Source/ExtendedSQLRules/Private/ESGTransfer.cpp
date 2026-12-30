// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGTransfer.h"
#include "ESGRenames.h"
#include "ESGRetention.h"
#include "ESGTravel.h"
#include "ESGValidation.h"
#include "ESGWorld.h"
#include "ESQLSubsystem.h"
#include "Engine/World.h"
#include "Hash/CityHash.h"
#include "Serialization/JsonReader.h"

namespace ESG::Travel
{
using namespace ESG::World;
using EStage = EESGTransferStage;
// The payload travels inside the input of one request and is stored with its answer.
static constexpr int32 MaxPayload = 100000, MaxEscaped = 120000, MaxRecords = 1024;

static FString Digest(const FString& Text)
{
	return FString::Printf(TEXT("%016llx"), CityHash64(reinterpret_cast<const char*>(*Text), Text.Len() * sizeof(TCHAR)));
}

struct FAdmission
{
	FESGTransfer Ticket;
	FESGTransferPolicy Policy;
	FString Scope;
};

// Only the host adapter can mint an in-process capability to invoke this handler.
// It never enters the request fingerprint, saved rows, events or response.
static TMap<FString, TWeakPtr<FAdmission>>& Pending()
{
	static TMap<FString, TWeakPtr<FAdmission>> Calls;
	return Calls;
}

// A map parser could otherwise silently replace a duplicate item or claim.
static bool DecodeProjection(const FString& Payload, TSharedPtr<FRow>& Records)
{
	if (!SafeDepth(Payload)) return false;
	auto Reader = TJsonReaderFactory<>::Create(Payload);
	struct FLevel { bool bObject = false; TSet<FString> Keys; };
	TArray<FLevel> Stack;
	EJsonNotation Token;
	while (Reader->ReadNext(Token))
	{
		if (Token == EJsonNotation::ObjectEnd || Token == EJsonNotation::ArrayEnd)
		{
			if (Stack.IsEmpty()) return false;
			Stack.Pop(EAllowShrinking::No);
			continue;
		}
		if (!Stack.IsEmpty() && Stack.Last().bObject)
		{
			const FString& Key = Reader->GetIdentifier();
			if (Key.IsEmpty() || Key.Len() != FCString::Strlen(*Key) || Stack.Last().Keys.Contains(Key)) return false;
			Stack.Last().Keys.Add(Key);
		}
		if (Token == EJsonNotation::ObjectStart || Token == EJsonNotation::ArrayStart)
			Stack.AddDefaulted_GetRef().bObject = Token == EJsonNotation::ObjectStart;
	}
	return Stack.IsEmpty() && Reader->GetErrorMessage().IsEmpty() && Decode(Payload, Records);
}

static bool IsAway(const FRow& Visits, const FString& Character)
{
	const FRow* Visit = Obj(Visits, Character);
	const FString Status = Visit ? Str(*Visit, TEXT("status")) : FString();
	return Status == TEXT("active") || Status == TEXT("departed");
}

/** The text of the records travels as one value inside a request, where every quotation mark takes two places. */
static bool FitsRequest(const FRow& Records)
{
	const FString Text = Json(Records);
	int64 Size = Text.Len();
	for (const TCHAR Ch : Text) Size += Ch == TEXT('"') || Ch == TEXT('\\') ? 1 : Ch < 32 ? 5 : 0;
	return Text.Len() <= MaxPayload && Size <= MaxEscaped;
}

// ---- Where a thing is
//
// The key of a record names the thing, on all of its journeys. The row of a character says what its journey accounts for:
//   records     what it has taken along or brought. While it is away "portable_owners" finds the journey of a thing.
//   given_away  what has gone on with somebody else. A visitor cannot take it along any more. For somebody from here it has
//               come back already, or it is empty because it has left again since.
//   kept        what has stayed here when its journey went on without it.
//   sealed      what a visitor cannot unpack, because it is here already. It goes home as it came.
//   called_off  the departures of this character that were called off.
// Only records that can change hands are things. What describes a character, such as its facts or its effects, has the same
// key every time and is made anew on every journey, so nobody keeps account of it.
// The story of a thing is the field "from" of its record. For every other world it names the departure with which the thing
// has left it, as character/checkpoint. That world compares it with its own rows and knows an old copy at once.

/** So many things of one character are remembered after its journeys, and so many departures that were called off. */
static constexpr int32 MaxKept = 512, MaxCalledOff = 32;

static bool IsThing(const FRow& Record) { return HandsOf(Str(Record, TEXT("kind"))) != EHands::Own; }
static FString NoteOf(const FString& Character, int64 Checkpoint) { return Character + TEXT("/") + LexToString(Checkpoint); }
static bool ReadNote(const FString& Note, FString& Character, int64& Checkpoint)
{
	FString Number;
	return Note.Split(TEXT("/"), &Character, &Number) && Id(Character) && LexTryParseString(Checkpoint, *Number) && Checkpoint > 0;
}
/** The checkpoint of the last departure or arrival. Rows of earlier builds have only the present one. */
static int64 LeftAt(const FRow& Visit) { return Int(Visit, TEXT("left_at"), Int(Visit, TEXT("checkpoint"))); }

/** What the rows of this world know about things before a step changes them. It keeps copies, because the steps of a plan
 * may replace every row. */
struct FAccounts
{
	struct FTrip
	{
		FString Player, Origin, Status;
		int64 LeftAt = 0;
		TArray<int64> CalledOff;
		TMap<FString, FString> Given;
		/** What has come home with the last journey. Only a step that lets something in asks for it. */
		TSet<FString> Back;
	};
	FString World, Traveller;
	TMap<FString, FTrip> Trips;
	/** Things that belong to an open journey, with its character. */
	TMap<FString, FString> Holders;
	TMap<FString, TSharedPtr<FRow>> Stories;

	FAccounts(const FRow& Root, const FString& InWorld, const FString& InTraveller, const FString& Player, bool bArrives) : World(InWorld), Traveller(InTraveller)
	{
		const FRow* Rules = Obj(Root, TEXT("rules"));
		const FRow* Visits = Rules ? Obj(*Rules, TEXT("transfers")) : nullptr;
		if (!Visits) return;
		if (const FRow* Owners = Obj(*Rules, TEXT("portable_owners")))
			for (const auto& Pair : Owners->Values) if (IsAway(*Visits, Pair.Value->AsString())) Holders.Add(FString(*Pair.Key), Pair.Value->AsString());
		auto Read = [&](const FRow& Things, TFunctionRef<bool(const FString&, const FRow&)> Counts)
		{
			for (const auto& Pair : Things.Values)
				if (const FRow* Story = AsRow(Pair.Value) ? Obj(*AsRow(Pair.Value), TEXT("from")) : nullptr; Story && Counts(FString(*Pair.Key), *AsRow(Pair.Value))) Stories.Add(FString(*Pair.Key), Clone(*Story));
		};
		// In the order of the names, so that two notes about one thing always give the same answer.
		const TArray<FString> Names = SortedKeys(*Visits);
		for (const FString& Name : Names)
		{
			const FRow& Visit = *Obj(*Visits, Name);
			FTrip& Trip = Trips.Add(Name);
			Trip.Player = Str(Visit, TEXT("player"));
			Trip.Origin = Str(Visit, TEXT("origin"));
			Trip.Status = Str(Visit, TEXT("status"));
			Trip.LeftAt = LeftAt(Visit);
			for (const auto& V : Arr(Visit, TEXT("called_off"))) Trip.CalledOff.Add(int64(V->AsNumber()));
			if (const FRow* Given = Obj(Visit, TEXT("given_away"))) for (const auto& Thing : Given->Values) Trip.Given.Add(FString(*Thing.Key), Thing.Value->AsString());
			const FRow* Records = Obj(Visit, TEXT("records"));
			if (Records && bArrives && Trip.Status == TEXT("home")) for (const auto& Thing : Records->Values) Trip.Back.Add(FString(*Thing.Key));
			if (Records) Read(*Records, [&](const FString& Thing, const FRow&) { return Trip.Status == TEXT("home") ? !Holders.Contains(Thing) : Holders.FindRef(Thing) == Name; });
		}
		// Nobody has declared the kinds of a project. What the same player has left here under this key may be such a record of
		// the character, made anew since. So it tells nothing.
		for (const FString& Name : Names)
			if (const FRow* Kept = Obj(*Obj(*Visits, Name), TEXT("kept")))
				Read(*Kept, [&](const FString& Thing, const FRow& Row) { return !Holders.Contains(Thing) && (!Bool(Row, TEXT("undeclared")) || Trips[Name].Player != Player); });
	}
	bool HasLeft(const FString& Character) const { return Trips[Character].Status == TEXT("departed"); }

	/** With which departures this thing has left the other worlds. */
	TSharedRef<FRow> StoryOf(const FString& Thing) const
	{
		const auto Known = Stories.FindRef(Thing);
		auto Story = Known ? Clone(*Known) : MakeShared<FRow>();
		if (const FString* Holder = Holders.Find(Thing))
			if (const FTrip& Trip = Trips[*Holder]; Trip.Origin != World && !Story->HasField(Trip.Origin)) Story->SetStringField(Trip.Origin, NoteOf(*Holder, Trip.LeftAt));
		return Story;
	}
	/** The same for a thing that goes on with the traveller. The home of a visitor knows that it has left with them. */
	TSharedRef<FRow> StoryToTell(const FString& Thing) const
	{
		auto Story = StoryOf(Thing);
		if (const FTrip* Own = Trips.Find(Traveller); Own && Own->Origin != World && Str(*Story, Own->Origin) == NoteOf(Traveller, Own->LeftAt)) Story->RemoveField(Own->Origin);
		return Story;
	}
	/** True if something that wants to come in is here already, or is a copy from a journey that never happened here. */
	bool IsHere(const FString& Thing, const FRow& Record, bool bVisitor) const
	{
		const FString* Holder = Holders.Find(Thing);
		if (const FRow* From = Obj(Record, TEXT("from")); From && From->HasField(World))
		{
			FString Character;
			int64 Checkpoint = 0;
			const FTrip* Trip = ReadNote(Str(*From, World), Character, Checkpoint) ? Trips.Find(Character) : nullptr;
			if (!Trip || Trip->Origin != World || Checkpoint > Trip->LeftAt || Trip->CalledOff.Contains(Checkpoint)) return true;
			const bool bLast = Checkpoint == Trip->LeftAt;
			// It has left once more since then, or it has come back with this journey or with somebody else.
			if (Holder && HasLeft(*Holder)) return *Holder != Character || !bLast;
			if (bLast && (Trip->Given.Contains(Thing) || Trip->Back.Contains(Thing))) return true;
		}
		else if (const FTrip* Own = bVisitor ? nullptr : Trips.Find(Traveller); Own && !Own->Given.FindRef(Thing).IsEmpty() && !(Holder && *Holder == Traveller)) return true;
		// Another visitor has it. Which of the two is a copy nobody here can tell.
		return bVisitor && Holder && *Holder != Traveller && !HasLeft(*Holder);
	}
	/** True if the traveller cannot take this along, because by the rows it has left this world already. */
	bool HasGone(const FString& Thing) const
	{
		if (const FString* Holder = Holders.Find(Thing)) return *Holder != Traveller && HasLeft(*Holder);
		const FTrip* Own = Trips.Find(Traveller);
		return Own && Own->Status == TEXT("active") && !Own->Given.FindRef(Thing).IsEmpty();
	}
};

static void RemoveRecord(FRow& Records, const FString& Thing)
{
	Records.RemoveField(Thing);
	for (auto& Pair : Records.Values)
	{
		FRow& Record = *Pair.Value->AsObject();
		auto Refs = Arr(Record, TEXT("refs"));
		if (Refs.RemoveAll([&](const FValue& V) { return V->AsString() == Thing; })) Record.SetArrayField(TEXT("refs"), Refs);
	}
}

/** Things have come in, or a journey has taken them along. Free ones belonged to no open journey before. */
static void Cross(FRow& Visits, const FRow& Things, const TSet<FString>& Free, const FString& Character, EStage Stage)
{
	const bool bIn = Stage == EStage::Admit || Stage == EStage::Return || Stage == EStage::Cancel;
	const bool bOut = Stage == EStage::Depart || Stage == EStage::Export;
	for (const FString& Name : SortedKeys(Visits))
		for (const TCHAR* Field : {TEXT("given_away"), TEXT("kept"), TEXT("records")})
		{
			const FRow& Visit = *Obj(Visits, Name);
			const FString Status = Str(Visit, TEXT("status"));
			const bool bGiven = Field[0] == TEXT('g'), bRecords = Field[0] == TEXT('r');
			// A visitor can get back what has come in. Who has left can bring what has gone out again, but calling off does not.
			const bool bConcerns = bGiven ? (bIn && Status == TEXT("active")) || (bOut && Status == TEXT("departed")) : !bIn && (!bRecords || (Name != Character && Status == TEXT("home")));
			if (!bConcerns) continue;
			TArray<FString> Found;
			if (const FRow* Noted = Obj(Visit, Field))
				for (const auto& Pair : Noted->Values)
					// What a visitor has brought and takes along again was not the one that was here before.
					if (Things.HasField(FString(*Pair.Key)) && (bGiven || Free.Contains(FString(*Pair.Key)))) Found.Add(FString(*Pair.Key));
			if (Found.IsEmpty()) continue;
			FRow& Row = Ensure(Visits, Name);
			FRow& Noted = Ensure(Row, Field);
			for (const FString& Thing : Found)
				if (bRecords) RemoveRecord(Noted, Thing);
				else if (bGiven && bOut) Noted.SetStringField(Thing, FString());
				else Noted.RemoveField(Thing);
			if (Noted.Values.IsEmpty() && !bRecords) Row.RemoveField(Field);
		}
}

/** Remember what stays here when its journey goes on or ends without it, with its story. */
static void Keep(FRow& Visit, const FString& Thing, const FRow& Record, TSharedRef<FRow> Story, int64 Now)
{
	const EHands Hands = HandsOf(Str(Record, TEXT("kind")));
	if (Story->Values.IsEmpty() || Hands == EHands::Own) return;
	FRow& Kept = Ensure(Visit, TEXT("kept"));
	auto Row = MakeShared<FRow>();
	Row->SetObjectField(TEXT("from"), Story);
	Row->SetNumberField(TEXT("at"), Now);
	if (Hands == EHands::Unknown) Row->SetBoolField(TEXT("undeclared"), true);
	Kept.SetObjectField(Thing, Row);
	if (Kept.Values.Num() <= MaxKept) return;
	FString Oldest;
	for (const FString& Name : SortedKeys(Kept))
		if (Oldest.IsEmpty() || Int(*Obj(Kept, Name), TEXT("at")) < Int(*Obj(Kept, Oldest), TEXT("at"))) Oldest = Name;
	Kept.RemoveField(Oldest);
}

/** The present records of a journey replace the earlier ones. What is missing in them stays here, if this step takes
 * things along. */
static void Release(FRow& Visits, const FAccounts& Accounts, FRow& Owners, const FRow& Records, bool bPacks, int64 Now)
{
	FRow& Visit = Ensure(Visits, Accounts.Traveller);
	const FRow* Old = Obj(Visit, TEXT("records"));
	if (!Old) return;
	for (const FString& Thing : SortedKeys(*Old))
	{
		const bool bOwn = Str(Owners, Thing) == Accounts.Traveller;
		if (bOwn) Owners.RemoveField(Thing);
		if (bPacks && !Records.HasField(Thing) && (bOwn || (Str(Visit, TEXT("status")) == TEXT("home") && !Accounts.Holders.Contains(Thing)))) Keep(Visit, Thing, *Obj(*Old, Thing), Accounts.StoryOf(Thing), Now);
	}
}

static bool Validate(const FRow& Records, const FString& Character)
{
	if (Records.Values.Num() > MaxRecords || !FitsRequest(Records)) return false;
	TSet<FString> Claims;
	for (const auto& Pair : Records.Values)
	{
		const FRow* Record = AsRow(Pair.Value);
		if (!Id(FString(*Pair.Key)) || !Record || !Str(*Record, TEXT("owner")).Equals(Character) || !Id(Str(*Record, TEXT("kind")))
			|| !Positive(*Record, TEXT("version")) || !Obj(*Record, TEXT("data"))) return false;
		if (Str(*Record, TEXT("kind")) == TEXT("claim"))
		{
			const FString Claim = Str(*Record, TEXT("claim"));
			if (!Id(Str(*Record, TEXT("payment"))) || !Id(Claim) || Claims.Contains(Claim)) return false;
			Claims.Add(Claim);
		}
		if (Str(*Record, TEXT("kind")) == TEXT("attachment") && !Positive(*Record, TEXT("revision"))) return false;
		if (!IdList(*Record, TEXT("refs"))) return false;
		for (const auto& Ref : Arr(*Record, TEXT("refs")))
			if (!Records.HasField(Ref->AsString())) return false;
	}
	return true;
}

static bool Compatible(const FRow& Records, const FESGTransferPolicy& Policy, bool bBeforeMigration)
{
	if (Policy.Versions.IsEmpty()) return true;
	for (const auto& Pair : Records.Values)
	{
		const FRow& Record = *AsRow(Pair.Value);
		const int32 Supported = Policy.Versions.FindRef(Str(Record, TEXT("kind")));
		const int64 Version = Int(Record, TEXT("version"));
		if (Version > Supported || (!bBeforeMigration && Version != Supported)) return false;
	}
	return true;
}

static bool SourceMatches(const FESGTransfer& T, const FESGResult& Source, int64& Fence, bool& bPresent)
{
	TSharedPtr<FRow> Data;
	if (!Source.bAccepted || Source.Revision <= 0 || !Source.Reason.IsEmpty() || !Decode(Source.Output, Data)) return false;
	Fence = Int(*Data, TEXT("writer"));
	const bool Arriving = T.Stage == EStage::Admit;
	// Either the stored answer of the step itself, or for an admission the present state of the character at home.
	const bool bReceipt = Source.bTerminal && Str(*Data, TEXT("payload")).Equals(T.Payload);
	bPresent = Arriving && !Data->HasField(TEXT("payload")) && Str(*Data, TEXT("digest")) == Digest(T.Payload);
	if (!bReceipt && !bPresent) return false;
	return Fence > 0 && Str(*Data, TEXT("status")).Equals(Arriving ? TEXT("departed") : TEXT("fenced")) &&
		Str(*Data, TEXT("player")).Equals(T.Player) && Str(*Data, TEXT("character")).Equals(T.Character) &&
		Str(*Data, TEXT("transfer")).Equals(T.TransferId) && Str(*Data, TEXT("origin")).Equals(T.Origin) &&
		Str(*Data, TEXT("destination")).Equals(T.Destination) && Str(*Data, TEXT("catalog")).Equals(T.Catalog) &&
		Int(*Data, TEXT("profile_revision")) == T.ProfileRevision &&
		Int(*Data, TEXT("checkpoint")) == T.Checkpoint && Int(*Data, TEXT("sequence")) == T.Sequence &&
		(Arriving || Int(*Data, TEXT("source_writer")) == T.Writer);
}

static bool SettleClaims(FContext& C, const FAdmission& Work, const FRow& Records)
{
	// A payout may replace the rows around the claims.
	auto Paid = [&C]() -> FRow& { return Ensure(C.State(TEXT("rules")), TEXT("transfer_claims")); };
	for (const FString& Id : SortedKeys(Records))
	{
		const FRow& Record = *Obj(Records, Id);
		if (Str(Record, TEXT("kind")) != TEXT("claim")) continue;
		const FString Key = Work.Ticket.Character + TEXT("/") + Str(Record, TEXT("claim"));
		if (const FRow* Settled = Obj(Paid(), Key))
		{
			// A newer catalog may have changed the record around it. The payment is what must not come twice.
			if (Str(*Settled, TEXT("payment")) != Str(Record, TEXT("payment"))) return C.Fail(TEXT("claim_conflict"));
			continue;
		}
		FRow Plan;
		if (!Work.Policy.SettleClaim(Work.Ticket, Record, Plan) || Plan.Values.IsEmpty()) return C.Fail(TEXT("claim_blocked"));
		if (!C.Run(TEXT("rule_plan"), Plan)) return false;
		auto Settled = Clone(Record);
		Settled->SetNumberField(TEXT("settled_at"), C.Now);
		Paid().SetObjectField(Key, Settled);
	}
	return true;
}

static TArray<FString> ClaimKeys(const FRow& Records)
{
	TArray<FString> Keys;
	for (const auto& Pair : Records.Values)
	{
		const auto& Record = *AsRow(Pair.Value);
		if (Str(Record, TEXT("kind")) == TEXT("claim"))
			Keys.Add(Str(Record, TEXT("payment")) + TEXT("/") + Str(Record, TEXT("claim")));
	}
	Keys.Sort();
	return Keys;
}

/** The luggage as it goes from one world to the other. If home has given names since the departure and then answers once
 * more, the records have them already. The luggage says how many, on its whole way. */
static const TCHAR* const NamesKnown = TEXT("@names");
static FString PayloadOf(const FRow& Visit)
{
	const FRow& Records = *Obj(Visit, TEXT("records"));
	const int64 Names = Int(Visit, TEXT("names"));
	if (!Names) return Json(Records);
	auto Out = MakeShared<FRow>(Records);
	Out->SetNumberField(NamesKnown, Names);
	return Json(*Out);
}

static TSharedRef<FRow> PublicView(const FRow& Visit)
{
	auto Out = Clone(Visit);
	// Proves which records left, without showing them.
	const FString Status = Str(Visit, TEXT("status"));
	if (Status == TEXT("departed") && Obj(Visit, TEXT("records"))) Out->SetStringField(TEXT("digest"), Digest(PayloadOf(Visit)));
	for (const TCHAR* Field : {TEXT("records"), TEXT("stage"), TEXT("given_writer"), TEXT("given"), TEXT("given_away"), TEXT("kept"), TEXT("sealed"), TEXT("left_at"), TEXT("newest"), TEXT("renamed"), TEXT("names")}) Out->RemoveField(Field);
	return Out;
}

/** True while the records of the character still hold this claim. It then travels again and must not be paid twice. */
bool Carries(const FJsonObject& Root, const FString& CharacterAndClaim)
{
	FString Character, Claim;
	const FRow* Rules = Obj(Root, TEXT("rules"));
	const FRow* Visits = Rules ? Obj(*Rules, TEXT("transfers")) : nullptr;
	const FRow* Visit = Visits && CharacterAndClaim.Split(TEXT("/"), &Character, &Claim) ? Obj(*Visits, Character) : nullptr;
	if (const FRow* Records = Visit ? Obj(*Visit, TEXT("records")) : nullptr)
		for (const auto& Pair : Records->Values)
			if (const FRow* Record = AsRow(Pair.Value); Record && Str(*Record, TEXT("kind")) == TEXT("claim") && Str(*Record, TEXT("claim")) == Claim) return true;
	return false;
}

// Visitors of long ago have no row of their own any more. Only the numbers stay that refuse old checkpoints and writers,
// for many visitors in one row.
static FString ShelfOf(const FString& Character)
{
	return FString::Printf(TEXT("shelf_%02d"), int32(CityHash64(reinterpret_cast<const char*>(*Character), Character.Len() * sizeof(TCHAR)) % 64));
}
static void Shelve(FRow& Rules, const FString& Character)
{
	const FRow& Visit = *Obj(*Obj(Rules, TEXT("transfers")), Character);
	auto Mark = MakeShared<FRow>();
	Mark->SetStringField(TEXT("player"), Str(Visit, TEXT("player")));
	Mark->SetNumberField(TEXT("checkpoint"), FMath::Max(Int(Visit, TEXT("checkpoint")), Int(Visit, TEXT("newest"))));
	for (const TCHAR* Field : {TEXT("writer"), TEXT("profile_revision")}) Mark->SetNumberField(Field, Int(Visit, Field));
	const FString Ticket = Str(Visit, TEXT("transfer"));
	if (const FRow* Index = Obj(Rules, TEXT("transfer_ids")); Index && Index->HasField(Ticket)) Ensure(Rules, TEXT("transfer_ids")).RemoveField(Ticket);
	Ensure(Ensure(Rules, TEXT("visitors")), ShelfOf(Character)).SetObjectField(Character, Mark);
	Ensure(Rules, TEXT("transfers")).RemoveField(Character);
}
/** Somebody comes again after a long time. */
static void Unshelve(FContext& C, const FString& Character)
{
	const FString Shelf = ShelfOf(Character);
	const FRow* Rules = Obj(*C.Root, TEXT("rules"));
	const FRow* Shelves = Rules ? Obj(*Rules, TEXT("visitors")) : nullptr;
	const FRow* Marks = Shelves ? Obj(*Shelves, Shelf) : nullptr;
	const FRow* Mark = Marks ? Obj(*Marks, Character) : nullptr;
	if (!Mark) return;
	auto Visit = Clone(*Mark);
	Visit->SetStringField(TEXT("character"), Character);
	Visit->SetStringField(TEXT("status"), TEXT("fenced"));
	FRow& State = C.State(TEXT("rules"));
	Ensure(State, TEXT("transfers")).SetObjectField(Character, Visit);
	FRow& Rest = Ensure(Ensure(State, TEXT("visitors")), Shelf);
	Rest.RemoveField(Character);
	if (Rest.Values.IsEmpty()) Ensure(State, TEXT("visitors")).RemoveField(Shelf);
}

/** Called by rule_prune. What a journey has left behind here leaves first, then a visitor who does not come again. */
void Prune(FContext& C, int64 Before, Retention::FBudget& Budget)
{
	const FRow* Rules = Obj(*C.Root, TEXT("rules"));
	const FRow* Visits = Rules ? Obj(*Rules, TEXT("transfers")) : nullptr;
	if (!Visits) return;
	for (const FString& Key : SortedKeys(*Visits))
	{
		if (Budget.Left <= 0) { Budget.bMore = true; return; }
		const FRow& Visit = *Obj(*Obj(*Obj(*C.Root, TEXT("rules")), TEXT("transfers")), Key);
		if (!Retention::Ended(Visit, Before)) continue;
		const bool bFenced = Str(Visit, TEXT("status")) == TEXT("fenced");
		TArray<FString> Old;
		const FRow* Kept = Obj(Visit, TEXT("kept"));
		if (Kept) for (const auto& Pair : Kept->Values) if (Int(*AsRow(Pair.Value), TEXT("at")) < Before) Old.Add(FString(*Pair.Key));
		const bool bKeeps = Kept && Old.Num() < Kept->Values.Num();
		// After an export the other world has them. At home they are what the character owns.
		const bool bRecords = bFenced && Visit.HasField(TEXT("records"));
		if (Old.Num() || bRecords)
		{
			FRow& Row = Ensure(Ensure(C.State(TEXT("rules")), TEXT("transfers")), Key);
			if (!bKeeps) Row.RemoveField(TEXT("kept"));
			else if (Old.Num()) for (const FString& Thing : Old) Ensure(Row, TEXT("kept")).RemoveField(Thing);
			if (bRecords) for (const TCHAR* Field : {TEXT("records"), TEXT("given_away")}) Row.RemoveField(Field);
			--Budget.Left;
			++Budget.Removed.FindOrAdd(bRecords ? TEXT("rules/transfer_records") : TEXT("rules/transfer_notes"));
		}
		if (!bFenced || bKeeps) continue;
		if (Budget.Left <= 0) { Budget.bMore = true; return; }
		Shelve(C.State(TEXT("rules")), Key);
		--Budget.Left;
		++Budget.Removed.FindOrAdd(TEXT("rules/transfers"));
	}
	// A ticket cannot start again, because its checkpoint is no longer newer than the one of the character.
	const FRow* Index = Obj(*Obj(*C.Root, TEXT("rules")), TEXT("transfer_ids"));
	if (!Index) return;
	for (const FString& Ticket : SortedKeys(*Index))
	{
		Rules = Obj(*C.Root, TEXT("rules"));
		const FRow* Visit = Obj(*Obj(*Rules, TEXT("transfers")), Str(*Obj(*Rules, TEXT("transfer_ids")), Ticket));
		if (!Visit || Str(*Visit, TEXT("transfer")) == Ticket || !Retention::Ended(*Visit, Before)) continue;
		if (Budget.Left <= 0) { Budget.bMore = true; return; }
		Ensure(C.State(TEXT("rules")), TEXT("transfer_ids")).RemoveField(Ticket);
		--Budget.Left;
		++Budget.Removed.FindOrAdd(TEXT("rules/transfer_ids"));
	}
}

/** Run what the project and the features have planned. The host wrote it. The player who travels has no part in it, so no
 * limits of a guest apply. */
static bool RunPlan(FContext& C, const FRow& Plan)
{
	TGuardValue<bool> Host(C.bResolvedIntent, false);
	return Plan.Values.IsEmpty() || C.Run(TEXT("rule_plan"), Plan);
}
static bool RefusePlan(FContext& C, const FRow& Plan) { return C.Fail(Id(Str(Plan, TEXT("refused"))) ? Str(Plan, TEXT("refused")) : FString(TEXT("invalid_projection"))); }

/** Nobody has ended this visit, and the character has left home again since. It ends like an export that nobody waits
 * for: everything of it is cleared away here, and the new luggage is what counts. When home has called the journey off,
 * nobody has ever brought anything of it home. Then what the character has found here may stay. */
static bool EndVisit(FContext& C, const FAdmission& Work, const FString& Character, const TArray<int64>& CalledOff)
{
	auto Family = [&C](const TCHAR* Name) -> FRow& { return Ensure(C.State(TEXT("rules")), Name); };
	const auto Old = Clone(*Obj(Family(TEXT("transfers")), Character));
	const FAccounts Accounts(*C.Root, C.Scope, Character, Str(*Old, TEXT("player")), false);
	FESGTransfer T = Work.Ticket;
	T.Stage = EStage::Export;
	T.Player = Str(*Old, TEXT("player"));
	T.Character = Character;
	T.TransferId = Str(*Old, TEXT("transfer"));
	T.Catalog = Str(*Old, TEXT("catalog"));
	T.Payload.Reset();
	T.Checkpoint = Int(*Old, TEXT("checkpoint")) + 1;
	T.ProfileRevision = Int(*Old, TEXT("profile_revision"));
	T.Writer = Int(*Old, TEXT("writer"));
	T.Sequence = Int(*Old, TEXT("sequence"));
	T.CalledOff = CalledOff.Contains(LeftAt(*Old));
	const FRow* Brought = Obj(*Old, TEXT("records"));
	auto Records = Brought ? Clone(*Brought) : MakeShared<FRow>();
	if (const FRow* Given = Obj(*Old, TEXT("given_away"))) for (const FString& Thing : SortedKeys(*Given)) RemoveRecord(*Records, Thing);
	FRow Plan;
	if (!Work.Policy.Prepare(T, *Share(*C.Root), *Records, Plan)) return RefusePlan(C, Plan);
	if (!RunPlan(C, Plan)) return false;
	FRow& Visits = Family(TEXT("transfers"));
	Release(Visits, Accounts, Family(TEXT("portable_owners")), *Records, true, C.Now);
	FRow& Visit = Ensure(Visits, Character);
	for (const TCHAR* Field : {TEXT("records"), TEXT("given_away"), TEXT("sealed"), TEXT("left_out")}) Visit.RemoveField(Field);
	Visit.SetStringField(TEXT("status"), TEXT("fenced"));
	Visit.SetNumberField(TEXT("writer"), T.Writer + 1);
	Visit.SetNumberField(TEXT("closed_at"), C.Now);
	auto Event = PublicView(Visit);
	Event->SetStringField(TEXT("ended_by"), Work.Ticket.TransferId);
	C.Emit(TEXT("transfer_changed"), *Event);
	return true;
}

static bool Execute(FContext& C, const FRow& A)
{
	const auto Work = Pending().FindRef(Str(A, TEXT("capability"))).Pin();
	if (!Work) return C.Fail(TEXT("host_only"));
	const FESGTransfer& T = Work->Ticket;
	if (C.Request != T.Request || C.Scope != Work->Scope || C.Issuer != T.Player || !Work->Policy.Trust(T)) return C.Fail(TEXT("transfer_denied"));
	auto Family = [&C](const TCHAR* Name) -> FRow& { return Ensure(C.State(TEXT("rules")), Name); };
	if (T.Stage == EStage::Depart || T.Stage == EStage::Admit) Unshelve(C, T.Character);
	const FRow* Previous = Obj(Family(TEXT("transfers")), T.Character);
	if (Previous && Str(*Previous, TEXT("player")) != T.Player) return C.Fail(TEXT("ownership_conflict"));
	const FString Status = Previous ? Str(*Previous, TEXT("status")) : FString();
	const bool Start = T.Stage == EStage::Depart || T.Stage == EStage::Admit;
	const bool Export = T.Stage == EStage::Depart || T.Stage == EStage::Export;
	const bool Packs = Export || T.Stage == EStage::Visit;
	const bool Install = T.Stage == EStage::Admit || T.Stage == EStage::Return;
	const bool AtHome = T.Stage == EStage::Return || T.Stage == EStage::Cancel;
	int64 Writer = Previous ? Int(*Previous, TEXT("writer")) : 0;
	const int64 Checkpoint = Previous ? Int(*Previous, TEXT("checkpoint")) : 0;
	const int64 Sequence = Previous ? Int(*Previous, TEXT("sequence")) : 0;
	// The same step again, for example after a lost reply and a restart of the sender: give the same answer.
	if (Previous && T.Stage != EStage::Inspect && Str(*Previous, TEXT("transfer")) == T.TransferId && Int(*Previous, TEXT("stage"), -1) == int64(T.Stage) &&
		T.Checkpoint == Checkpoint && T.Sequence == Sequence && Int(*Previous, TEXT("given_writer"), -1) == T.Writer && Str(*Previous, TEXT("given")) == Digest(T.Payload) &&
		Obj(*Previous, TEXT("records")))
	{
		C.Output = PublicView(*Previous);
		if (Export) C.Output->SetStringField(TEXT("payload"), PayloadOf(*Previous));
		return true;
	}
	FESGResult Source;
	int64 SourceFence = 0;
	// What the home world says about this moment counts more than the numbers that an earlier visit has left here. One of
	// the two worlds may have been restored since.
	bool bPresent = false;
	const bool bConfirmed = !Install || !Work->Policy.CommittedSource || (Work->Policy.CommittedSource(T, Source) && SourceMatches(T, Source, SourceFence, bPresent));
	bPresent &= bConfirmed;
	const int64 Newest = Previous ? FMath::Max(Checkpoint, Int(*Previous, TEXT("newest"))) : 0;
	TArray<FString> Ended;
	if (Start)
	{
		const bool bNewer = bPresent || T.Checkpoint > Newest;
		if (Family(TEXT("transfer_ids")).HasField(T.TransferId) || T.Sequence || T.Writer || Status == TEXT("departed") || (Status == TEXT("active") && (T.Stage == EStage::Depart || !bNewer)))
			return C.Fail(TEXT("ownership_conflict"));
		if (!bNewer) return C.Fail(TEXT("stale_checkpoint"));
		// Nobody has ended the last visit. The character cannot have left home again without being back.
		if (Status == TEXT("active")) Ended.Add(T.Character);
		for (const auto& Pair : Family(TEXT("transfers")).Values)
		{
			const FRow& Other = *AsRow(Pair.Value);
			if (FString(*Pair.Key) == T.Character || Str(Other, TEXT("player")) != T.Player || (Str(Other, TEXT("status")) != TEXT("active") && Str(Other, TEXT("status")) != TEXT("departed"))) continue;
			// Only one character of a player leaves a home at a time.
			if (!bPresent || Str(Other, TEXT("status")) != TEXT("active") || Str(Other, TEXT("origin")) != T.Origin) return C.Fail(TEXT("duplicate_login"));
			Ended.Add(FString(*Pair.Key));
		}
	}
	else
	{
		if (!Previous || Str(*Previous, TEXT("transfer")) != T.TransferId || Str(*Previous, TEXT("origin")) != T.Origin ||
			Str(*Previous, TEXT("destination")) != T.Destination || !Str(*Previous, TEXT("catalog")).Equals(T.Catalog)) return C.Fail(TEXT("unknown_transfer"));
		if (T.Stage == EStage::Inspect)
		{
			C.Output = PublicView(*Previous);
			return true;
		}
		if (T.Writer != Writer || Status != (AtHome ? TEXT("departed") : TEXT("active"))) return C.Fail(TEXT("stale_writer"));
		if (T.Stage == EStage::Visit)
		{
			if (T.Sequence != Sequence + 1 || T.Checkpoint != Checkpoint) return C.Fail(TEXT("stale_sequence"));
		}
		else if (T.Checkpoint <= Checkpoint || (T.Stage == EStage::Export && T.Sequence != Sequence))
			return C.Fail(TEXT("stale_checkpoint"));
	}
	if (Previous && !bPresent && T.ProfileRevision < Int(*Previous, TEXT("profile_revision"))) return C.Fail(TEXT("stale_profile"));
	FString Evidence;
	if (T.Stage == EStage::Cancel && (!Work->Policy.AllowCancel || !Work->Policy.AllowCancel(T, Evidence) || !Id(Evidence))) return C.Fail(TEXT("cancel_denied"));
	if (Writer >= 9007199254740991LL && T.Stage != EStage::Visit) return C.Fail(TEXT("writer_exhausted"));
	auto Records = MakeShared<FRow>();
	int64 Names = 0;
	if (Install)
	{
		TSharedPtr<FRow> Decoded;
		if (!DecodeProjection(T.Payload, Decoded)) return C.Fail(TEXT("invalid_projection"));
		if (Decoded->HasField(NamesKnown) && !(Names = Positive(*Decoded, NamesKnown))) return C.Fail(TEXT("invalid_projection"));
		Decoded->RemoveField(NamesKnown);
		if (!Validate(*Decoded, T.Character)) return C.Fail(TEXT("invalid_projection"));
		if (!Compatible(*Decoded, Work->Policy, true)) return C.Fail(TEXT("incompatible_projection"));
		if (!bConfirmed) return C.Fail(TEXT("unconfirmed_source"));
		Records = Decoded.ToSharedRef();
		// Home tells with the departure which ones before it were called off. It speaks only of this character.
		TArray<int64> CalledOff;
		if (Ended.Num() && !Source.Output.IsEmpty())
		{
			const auto Word = Parse(Source.Output);
			for (const auto& V : Arr(*Word, TEXT("called_off"))) CalledOff.Add(int64(V->AsNumber()));
		}
		for (const FString& Character : Ended) if (!EndVisit(C, *Work, Character, Character == T.Character ? CalledOff : TArray<int64>())) return false;
		Previous = Obj(Family(TEXT("transfers")), T.Character);
		if (Previous) Writer = Int(*Previous, TEXT("writer"));
		if (T.Stage == EStage::Return)
		{
			const auto Steps = Arr(*Previous, TEXT("renamed"));
			const int64 Known = Names + Steps.Num() - Int(*Previous, TEXT("names"));
			Renames::Translate(C, MakeArrayView(Steps).RightChop(int32(FMath::Clamp<int64>(Known, 0, Steps.Num()))), false, *Records);
		}
	}
	else if (Previous && Obj(*Previous, TEXT("records")))
	{
		Records = Clone(*Obj(*Previous, TEXT("records")));
		if (const FRow* Given = Start ? nullptr : Obj(*Previous, TEXT("given_away"))) for (const FString& Thing : SortedKeys(*Given)) RemoveRecord(*Records, Thing);
	}

	// A thing comes in only when it is not here, and leaves only when it is. Everything else is a copy, from a journey that
	// was called off or from a world that was restored. It is left out, and the rest of the character goes its way.
	const FAccounts Accounts(*C.Root, C.Scope, T.Character, T.Player, Install);
	auto LeftOut = MakeShared<FRow>();
	TMap<FString, TSharedPtr<FRow>> Stories;
	auto LeaveOut = [&](const FString& Thing)
	{
		LeftOut->SetObjectField(Thing, Clone(*Obj(*Records, Thing)));
		RemoveRecord(*Records, Thing);
	};
	if (!Packs)
		for (const FString& Thing : SortedKeys(*Records))
		{
			if (!IsThing(*Obj(*Records, Thing))) continue;
			if (Install && Accounts.IsHere(Thing, *Obj(*Records, Thing), T.Stage == EStage::Admit)) { LeaveOut(Thing); continue; }
			const FRow* From = Obj(*Obj(*Records, Thing), TEXT("from"));
			auto Story = From ? Clone(*From) : MakeShared<FRow>();
			Story->RemoveField(C.Scope);
			Stories.Add(Thing, Story);
		}
	const bool Settle = AtHome && Work->Policy.SettleClaim;
	const auto IncomingClaims = Settle ? ClaimKeys(*Records) : TArray<FString>();
	const auto Snapshot = Share(*C.Root);
	FRow Plan;
	if (!Work->Policy.Prepare(T, *Snapshot, *Records, Plan)) return RefusePlan(C, Plan);
	if (!Validate(*Records, T.Character)) return C.Fail(TEXT("invalid_projection"));
	if (Packs)
		for (const FString& Thing : SortedKeys(*Records))
		{
			if (!IsThing(*Obj(*Records, Thing))) continue;
			if (Accounts.HasGone(Thing)) LeaveOut(Thing);
			else Stories.Add(Thing, Accounts.StoryToTell(Thing));
		}
	else
		for (const auto& Pair : LeftOut->Values) if (Records->HasField(Pair.Key)) return C.Fail(TEXT("ownership_conflict"));
	if (!Compatible(*Records, Work->Policy, false)) return C.Fail(TEXT("incompatible_projection"));
	if (Settle && IncomingClaims != ClaimKeys(*Records)) return C.Fail(TEXT("claim_conflict"));
	if (!RunPlan(C, Plan)) return false;
	if (Settle)
	{
		TGuardValue<bool> Host(C.bResolvedIntent, false);
		if (!SettleClaims(C, *Work, *Records)) return false;
	}
	for (const auto& Pair : Records->Values)
	{
		const auto Story = Stories.FindRef(FString(*Pair.Key));
		if (Story && Story->Values.Num()) Pair.Value->AsObject()->SetObjectField(TEXT("from"), Story);
		else Pair.Value->AsObject()->RemoveField(TEXT("from"));
	}

	// The plan of the project may have replaced the rows. Look them up again.
	FRow& Visits = Family(TEXT("transfers"));
	FRow& Owners = Family(TEXT("portable_owners"));
	FRow& Visit = Ensure(Visits, T.Character);
	TSet<FString> Free;
	for (const auto& Pair : Records->Values)
	{
		if (!IsThing(*AsRow(Pair.Value))) continue;
		const FString Holder = Accounts.Holders.FindRef(FString(*Pair.Key));
		if (Holder.IsEmpty()) Free.Add(FString(*Pair.Key));
		if (Holder.IsEmpty() || Holder == T.Character) continue;
		// It goes on with this character now. The other one can neither take it along nor bring it back.
		FRow& Other = Ensure(Visits, Holder);
		if (Packs || Accounts.HasLeft(Holder)) Ensure(Other, TEXT("given_away")).SetStringField(Pair.Key, T.Character);
		// A visitor has brought it before, and now it comes once more. The first one stays here with its story.
		else Keep(Other, FString(*Pair.Key), *AsRow(Pair.Value), Accounts.StoryOf(FString(*Pair.Key)), C.Now);
		Owners.RemoveField(Pair.Key);
	}
	Cross(Visits, *Records, Free, T.Character, T.Stage);
	Release(Visits, Accounts, Owners, *Records, Packs, C.Now);
	if (Start)
	{
		Family(TEXT("transfer_ids")).SetStringField(T.TransferId, T.Character);
		for (const TCHAR* Field : {TEXT("source_writer"), TEXT("source_revision"), TEXT("given_away"), TEXT("sealed"), TEXT("newest")}) Visit.RemoveField(Field);
		Visit.SetNumberField(TEXT("left_at"), T.Checkpoint);
		if (Newest > T.Checkpoint) Visit.SetNumberField(TEXT("newest"), Newest);
	}
	else if (FRow* Given = Obj(Visit, TEXT("given_away")) ? &Ensure(Visit, TEXT("given_away")) : nullptr; Given && Packs)
	{
		// The companion has given it back.
		for (const auto& Pair : Records->Values) Given->RemoveField(Pair.Key);
		if (Given->Values.IsEmpty()) Visit.RemoveField(TEXT("given_away"));
	}
	if (T.Stage == EStage::Cancel)
	{
		auto CalledOff = Arr(Visit, TEXT("called_off"));
		CalledOff.Add(MakeShared<FJsonValueNumber>(double(LeftAt(Visit))));
		if (CalledOff.Num() > MaxCalledOff) CalledOff.RemoveAt(0);
		Visit.SetArrayField(TEXT("called_off"), CalledOff);
	}
	TArray<FValue> Missing;
	for (const FString& Thing : SortedKeys(*LeftOut)) Missing.Add(MakeShared<FJsonValueString>(Thing));
	if (T.Stage == EStage::Admit && Missing.Num()) Visit.SetObjectField(TEXT("sealed"), LeftOut);
	else if (const FRow* Sealed = T.Stage == EStage::Export ? Obj(Visit, TEXT("sealed")) : nullptr)
	{
		// What could not be unpacked here goes home as it came.
		for (const FString& Thing : SortedKeys(*Sealed))
		{
			if (Records->HasField(Thing)) continue;
			auto Record = Clone(*Obj(*Sealed, Thing));
			auto Refs = Arr(*Record, TEXT("refs"));
			if (Refs.RemoveAll([&](const FValue& V) { return !Records->HasField(V->AsString()); })) Record->SetArrayField(TEXT("refs"), Refs);
			Records->SetObjectField(Thing, Record);
		}
		if (Records->Values.Num() > MaxRecords) return C.Fail(TEXT("invalid_projection"));
		Visit.RemoveField(TEXT("sealed"));
	}
	if (T.Stage == EStage::Export)
	{
		// This world may have its own names by now. Home knows its own.
		const auto Steps = Arr(Visit, TEXT("renamed"));
		Renames::Translate(C, Steps, true, *Records);
		if (!FitsRequest(*Records)) return C.Fail(TEXT("invalid_projection"));
	}
	if (SourceFence > 0)
	{
		Visit.SetNumberField(TEXT("source_writer"), SourceFence);
		Visit.SetNumberField(TEXT("source_revision"), Source.Revision);
	}
	Visit.SetStringField(TEXT("transfer"), T.TransferId);
	Visit.SetStringField(TEXT("origin"), T.Origin);
	Visit.SetStringField(TEXT("destination"), T.Destination);
	Visit.SetStringField(TEXT("player"), T.Player);
	Visit.SetStringField(TEXT("character"), T.Character);
	Visit.SetStringField(TEXT("catalog"), T.Catalog);
	Visit.SetStringField(TEXT("status"), T.Stage == EStage::Depart ? TEXT("departed") : T.Stage == EStage::Export ? TEXT("fenced") :
		AtHome ? TEXT("home") : TEXT("active"));
	if (T.Stage != EStage::Visit) Visit.RemoveField(TEXT("renamed"));
	if (AtHome || Start) Visit.RemoveField(TEXT("names"));
	if (T.Stage == EStage::Admit && Names) Visit.SetNumberField(TEXT("names"), Names);
	Visit.SetNumberField(TEXT("stage"), int64(T.Stage));
	Visit.SetNumberField(TEXT("given_writer"), T.Writer);
	Visit.SetStringField(TEXT("given"), Digest(T.Payload));
	Visit.RemoveField(TEXT("cancelled"));
	if (!Evidence.IsEmpty()) Visit.SetStringField(TEXT("cancelled"), Evidence);
	if (AtHome || T.Stage == EStage::Export) Visit.SetNumberField(TEXT("closed_at"), C.Now);
	else Visit.RemoveField(TEXT("closed_at"));
	Visit.SetNumberField(TEXT("writer"), Writer + int64(T.Stage != EStage::Visit));
	Visit.SetNumberField(TEXT("checkpoint"), T.Checkpoint);
	Visit.SetNumberField(TEXT("sequence"), T.Sequence);
	Visit.SetNumberField(TEXT("profile_revision"), T.ProfileRevision);
	if (Missing.Num()) Visit.SetArrayField(TEXT("left_out"), Missing);
	else Visit.RemoveField(TEXT("left_out"));
	if (IsAway(Visits, T.Character)) for (const auto& Pair : Records->Values) if (IsThing(*AsRow(Pair.Value))) Owners.SetStringField(Pair.Key, T.Character);
	Visit.SetObjectField(TEXT("records"), Records);
	C.Output = PublicView(Visit);
	C.Emit(TEXT("transfer_changed"), *C.Output);
	if (Missing.Num())
	{
		auto Event = MakeShared<FRow>();
		Event->SetStringField(TEXT("character"), T.Character);
		Event->SetStringField(TEXT("transfer"), T.TransferId);
		Event->SetStringField(TEXT("reason"), Packs ? TEXT("gone") : T.Stage == EStage::Admit ? TEXT("sealed") : TEXT("back"));
		Event->SetArrayField(TEXT("things"), Missing);
		C.EmitOwned(TEXT("transfer_left_out"), Event);
	}
	if (Export) C.Output->SetStringField(TEXT("payload"), PayloadOf(*Obj(Family(TEXT("transfers")), T.Character)));
	return true;
}
}

void RegisterESGTransfer()
{
	FESGContext::Register(TEXT("rules"), TEXT("rule_transfer"), &ESG::Travel::Execute);
}

void ESG::SubmitTransfer(TSharedRef<FESQLSession> Session, FESGTransfer Transfer, FESGTransferPolicy Policy,
	TFunction<void(FESGResult)> Reply)
{
	check(IsInGameThread());
	using namespace Travel;
	if (!Policy.Trust || !Policy.Prepare || !Policy.Disclose || !Id(Transfer.Player) || !Id(Transfer.Character) ||
		!Id(Transfer.Origin) || !Id(Transfer.Destination) || Transfer.Origin == Transfer.Destination || !Id(Transfer.TransferId)
		|| Transfer.Catalog.IsEmpty() || Transfer.Catalog.Len() > 128 || Transfer.Catalog.Len() != FCString::Strlen(*Transfer.Catalog)
		|| Transfer.Payload.Len() > MaxPayload || Transfer.Payload.Len() != FCString::Strlen(*Transfer.Payload) || Transfer.Stage > EStage::Cancel
		|| Transfer.Checkpoint < 1 || Transfer.Checkpoint > 9007199254740991LL || Transfer.ProfileRevision < 1 ||
		Transfer.ProfileRevision > 9007199254740991LL || Transfer.Writer < 0 || Transfer.Writer > 9007199254740991LL ||
		Transfer.Sequence < 0 || Transfer.Sequence > 9007199254740991LL)
	{
		FESGResult Denied;
		Denied.Reason = TEXT("invalid_transfer");
		Reply(MoveTemp(Denied));
		return;
	}
	auto Work = MakeShared<FAdmission>();
	Work->Ticket = MoveTemp(Transfer);
	Work->Ticket.CalledOff = false;
	Work->Policy = MoveTemp(Policy);
	const FESGTransfer& T = Work->Ticket;
	Work->Scope = T.Stage == EStage::Depart || T.Stage == EStage::Return || T.Stage == EStage::Cancel ||
		(T.Stage == EStage::Inspect && T.AtOrigin) ? T.Origin : T.Destination;
	FJsonObject Input;
	Input.SetNumberField(TEXT("stage"), static_cast<uint8>(T.Stage));
	Input.SetStringField(TEXT("character"), T.Character);
	Input.SetStringField(TEXT("transfer"), T.TransferId);
	Input.SetStringField(TEXT("origin"), T.Origin);
	Input.SetStringField(TEXT("destination"), T.Destination);
	Input.SetStringField(TEXT("catalog"), T.Catalog);
	Input.SetStringField(TEXT("payload"), T.Payload);
	Input.SetNumberField(TEXT("checkpoint"), T.Checkpoint);
	Input.SetNumberField(TEXT("profile_revision"), T.ProfileRevision);
	Input.SetNumberField(TEXT("writer"), T.Writer);
	Input.SetNumberField(TEXT("sequence"), T.Sequence);
	FESGRequest Request;
	Request.Scope = Work->Scope;
	Request.Issuer = T.Player;
	Request.Request = T.Request;
	Request.Now = T.Now;
	Request.Input = Json(Input);
	Request.ExpectedRevision = T.ExpectedRevision;
	Request.bPreview = T.bPreview || T.Stage == EStage::Inspect;
	const FString Token = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	Pending().Add(Token, Work);
	Request.Resolve = [Token](const FJsonObject&, const FJsonObject&)
	{
		auto Plan = MakeShared<FJsonObject>();
		Plan->SetStringField(TEXT("do"), TEXT("rule_transfer"));
		Plan->SetStringField(TEXT("capability"), Token);
		return Plan;
	};
	Request.Disclose = [Work](){ return Work->Policy.Disclose(Work->Ticket); };
	Submit(Session, MoveTemp(Request), [Token, Reply = MoveTemp(Reply)](FESGResult Result) mutable
	{
		Pending().Remove(Token);
		Reply(MoveTemp(Result));
	});
}

bool UESGTransferRules::TrustTransfer_Implementation(const FESGTransfer&) const { return false; }
bool UESGTransferRules::PrepareTransfer_Implementation(const FESGTransfer&, const FESGData&, const FString&, FString&, FString&) const { return false; }
bool UESGTransferRules::DiscloseTransfer_Implementation(const FESGTransfer&) const { return false; }
bool UESGTransferRules::ReadCommittedSource_Implementation(const FESGTransfer&, FESGReceipt&) const { return false; }
bool UESGTransferRules::SettleTransferClaim_Implementation(const FESGTransfer&, const FESGData&, FString&) const { return false; }
bool UESGTransferRules::AllowTransferCancel_Implementation(const FESGTransfer&, FString&) const { return false; }

FESGTransferPolicy UESGTransferRules::MakePolicy() const
{
	const TWeakObjectPtr<const UESGTransferRules> Weak(this);
	auto Read = [](const FString& Json, FJsonObject& Out)
	{
		TSharedPtr<FJsonObject> Parsed;
		if (Json.IsEmpty()) return true;
		if (!ESG::Decode(Json, Parsed)) return false;
		Out.Values = MoveTemp(Parsed->Values);
		return true;
	};
	FESGTransferPolicy Out;
	Out.Versions = Versions;
	Out.Trust = [Weak](const FESGTransfer& T) { return Weak.IsValid() && Weak->TrustTransfer(T); };
	Out.Disclose = [Weak](const FESGTransfer& T) { return Weak.IsValid() && Weak->DiscloseTransfer(T); };
	Out.Prepare = [Weak, Read](const FESGTransfer& T, const FJsonObject& State, FJsonObject& Records, FJsonObject& Plan)
	{
		if (!Weak.IsValid()) return false;
		FESGData Scope;
		Scope.Object = ESG::Share(State);
		const FString Before = ESG::Json(Records);
		FString After = Before, Body;
		if (!Weak->PrepareTransfer(T, Scope, Before, After, Body)) return false;
		if (After != Before) Records.Values.Reset();
		return (After == Before || Read(After, Records)) && Read(Body, Plan);
	};
	if (CarryDeclared)
	{
		Out.Prepare = {};
		ESG::UseDeclaredTravel(Out, PlayerHolds);
	}
	Out.AllowCancel = [Weak](const FESGTransfer& T, FString& Evidence) { return Weak.IsValid() && Weak->AllowTransferCancel(T, Evidence); };
	if (CheckSource) Out.CommittedSource = [Weak](const FESGTransfer& T, FESGResult& Source)
	{
		FESGReceipt Receipt;
		if (!Weak.IsValid() || !Weak->ReadCommittedSource(T, Receipt)) return false;
		Source.bAccepted = Receipt.Accepted;
		Source.bTerminal = Receipt.Terminal;
		Source.Revision = Receipt.Revision;
		Source.Reason = Receipt.Reason;
		Source.Output = Receipt.Output;
		return true;
	};
	if (SettleClaims) Out.SettleClaim = [Weak, Read](const FESGTransfer& T, const FJsonObject& Claim, FJsonObject& Plan)
	{
		FESGData Data;
		Data.Object = ESG::Clone(Claim);
		FString Body;
		return Weak.IsValid() && Weak->SettleTransferClaim(T, Data, Body) && Read(Body, Plan);
	};
	return Out;
}

UESGTransferAction* UESGTransferAction::RunGameplayTransfer(UObject* WorldContextObject, const FString& Profile, const FESGTransfer& Transfer, UESGTransferRules* Rules)
{
	auto* Node = NewObject<UESGTransferAction>();
	Node->Context = WorldContextObject;
	Node->ProfileId = Profile;
	Node->Step = Transfer;
	Node->Policy = Rules;
	if (WorldContextObject) Node->RegisterWithGameInstance(WorldContextObject);
	return Node;
}

void UESGTransferAction::Activate()
{
	const UWorld* World = Context.IsValid() ? Context->GetWorld() : nullptr;
	const auto Session = World && World->GetNetMode() != NM_Client ? UESQLSubsystem::FindOpenSession(Context.Get(), ProfileId) : nullptr;
	if (!Session || !Policy)
	{
		FESGResult Missing;
		Missing.Reason = Session ? TEXT("invalid_transfer") : TEXT("authority_unavailable");
		return Deliver(Missing);
	}
	ESG::SubmitTransfer(Session.ToSharedRef(), Step, Policy->MakePolicy(), [Weak = TWeakObjectPtr<UESGTransferAction>(this)](FESGResult Result)
	{
		if (Weak.IsValid()) Weak->Deliver(Result);
	});
}

void UESGTransferAction::Deliver(const FESGResult& Result)
{
	FESGReceipt Receipt;
	Receipt.Accepted = Result.bAccepted;
	Receipt.Terminal = Result.bTerminal;
	Receipt.Replay = Result.bReplay;
	Receipt.Revision = Result.Revision;
	Receipt.Reason = Result.Reason;
	Receipt.Output = Result.Output;
	if (Receipt.Accepted) Completed.Broadcast(Receipt);
	else Refused.Broadcast(Receipt);
	SetReadyToDestroy();
}
