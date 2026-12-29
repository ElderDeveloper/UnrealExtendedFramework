// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGValidation.h"
#include "ESGWorld.h"

/** What all item operations share: the rows, where every stack lies, the lots inside a stack, placing,
 * payment and the settlement at the end of an operation. Private to this module. */
namespace ESGItems
{
using namespace ESG;
using FRow = TSharedRef<FJsonObject>;
using FList = TArray<TSharedPtr<FJsonValue>>;

/** The largest whole number that a JSON number holds exactly. */
static constexpr int64 Whole = 9007199254740991LL;
static constexpr int64 Never = MAX_int64;
/** Weights count in ten-thousandths, so three times 0.1 is exactly 0.3. */
static constexpr int64 Grain = 10000;
static constexpr double MaxWeight = 100000.;
/** A container without a number of slots has no fixed count. This only bounds a slot number in a request. */
static constexpr int32 Unbounded = 65536;
static constexpr int32 MaxUnits = 1000000;
/** A grant costs at most a billion. A lot that was put together from many can hold a million of them. */
static constexpr int64 MaxCost = 1000000000LL, MaxLotCost = MaxCost * MaxUnits;
/** Cost slices that one stack may carry before they are folded, and the most after folding. */
static constexpr int32 MaxLots = 32, MaxFolded = 24, MaxSeparateLots = 128;
/** Stacks that one reservation or one job can hold. */
static constexpr int32 MaxReserved = 1024;

bool Includes(const FList& List, const FString& Key);
/** The words of a text as a set, for lists of known fields. */
TSet<FString> Words(const TCHAR* Text);
/** Refuse a misspelled field of a nested row. The plan check sees only the fields of the operation itself. */
bool Known(FESGContext& C, const FJsonObject& Row, const TSet<FString>& Fields);
TArray<FString> Ordered(const FJsonObject& Rows);
inline TSharedPtr<FJsonValue> Value(const FRow& Row) { return MakeShared<FJsonValueObject>(Row); }
inline TSharedPtr<FJsonValue> Value(const FString& Text) { return MakeShared<FJsonValueString>(Text); }

/** A missing count is one. */
bool CountValid(const FJsonObject& A);
inline int64 Scaled(double Weight) { return FMath::Min<int64>(FMath::RoundToInt64(Weight * Grain), int64(MaxWeight) * Grain); }
/** True for a weight with at most four decimals. */
bool Weighable(double Weight, double Most = MaxWeight);

// ---- Lots. A lot remembers how many units it had, what all of them cost and which of them lie here. So every
// split and merge gives each unit the same exact share, however often it moves.
/** The share of the first Count of Units in a whole amount. Exact, without a product that could overflow. */
inline int64 Share(int64 Amount, int64 Count, int64 Units) { return Amount / Units * Count + Amount % Units * Count / Units; }
inline int64 LotUnits(const FJsonObject& Lot) { return Int(Lot,TEXT("end")) - Int(Lot,TEXT("start")); }
/** The cost of the units of a lot that lie here, or -1 for an unknown cost. Parts are the costs by input. */
int64 LotCost(const FJsonObject& Lot, TMap<FString,int64>* Parts = nullptr);
int64 LotDue(const FJsonObject& Stack, const FJsonObject& Lot);
/** Take units out of the lots, first in first out, but leave the first Skip units alone. */
FList Cut(FJsonObject& Stack, int64 Count, int64 Skip = 0);
/** Units whose deadline has passed. They stay until item_expire settles them, but nobody can use them. */
int64 Overdue(const FJsonObject& Stack, int64 Now);
/** When something of this kind spoils that begins now. */
int64 Deadline(const FJsonObject& Definition, int64 Start);
/** Bring the deadline, the cost and the traits that follow their lots up to date after the lots changed. */
void Refresh(const FJsonObject& Definition, FJsonObject& Stack);
void Touch(FJsonObject& Stack);
/** A change that a running attempt or a quote must notice. Moving inside one bag is none. */
void Changed(FJsonObject& Stack);
bool Linked(const FJsonObject& Stack);

// ---- Typed state
/** The declared fields of an item, or null when its state is free. */
const FJsonObject* FieldsOf(const FJsonObject& Definition);
/** What happens to a field when two stacks join: equal, keep, sum, mean, min, max, origin, reject or custom_x. */
FString Mixing(const FJsonObject& Definition, const FString& Field);
/** Check one value against its declared field and bring it into its stored form. */
bool Typed(FESGContext& C, const FJsonObject& Field, TSharedPtr<FJsonValue>& V);
/** True if a player asks or presses, and not the host. */
inline bool ForPlayer(const FESGContext& C) { return C.bResolvedIntent || C.VisibleQuestions; }
/** What an author wrote into a definition runs with the rights of the author, also when the decision of a player causes
 * it: steps, numbers from facts and traits, fees and worn effects. The player only decided about the press, and that was
 * checked before. Nothing that is read under these rights may reach the player. */
struct FAuthorRights
{
	TGuardValue<bool> Press;
	TGuardValue<const TArray<FString>*> Questions;
	explicit FAuthorRights(FESGContext& C) : Press(C.bResolvedIntent,false), Questions(C.VisibleQuestions,nullptr) {}
};
/** The number in a declared field of a stack. A copy that was never given one has the default. */
double FieldValue(const FJsonObject& Stack, const FJsonObject* Field, const FString& Name);
/** The nearest value that a field accepts, or nothing. */
TSharedPtr<FJsonValue> Nearest(FESGContext& C, const FJsonObject& Field, TSharedPtr<FJsonValue> V);
bool ValidFields(FESGContext& C, const FJsonObject& Fields);
/** Check the state of a new stack and fill in the defaults. */
bool ValidState(FESGContext& C, const FJsonObject& Definition, FJsonObject& Stack);
/** Give a stack its quality and the default of every field that it does not have yet. Call Refresh afterwards. */
void FillState(const FJsonObject& Definition, FJsonObject& Stack);
/** Bring a product that was promised under an earlier definition into the fields and bounds of the present one. */
void FitState(FESGContext& C, const FJsonObject& Definition, FJsonObject& Stack);
/** Give a part of a stack its share of the fields that count for the whole stack. */
void SplitState(const FJsonObject& Definition, FJsonObject& Rest, FJsonObject& Part, int64 Units, int64 Total);
/** False when two compatible stacks still have to stay apart, because a total would pass its limit. */
bool Mixes(const FJsonObject& Definition, const FJsonObject& Receiver, const FJsonObject& Incoming, int64 Units, int64 Of);
/** Join the state and the deadline of a part into a stack. The rows were compared before. */
bool MixState(FESGContext& C, const FJsonObject& Definition, FJsonObject& Receiver, int64 Held, FJsonObject& Part, int64 Units);
/** The first field in which two stacks differ under a policy, or nothing. */
FString Difference(const FJsonObject& Definition, const FJsonObject& Left, const FJsonObject& Right, const FString& Policy, bool& Eligible);
/** Equal texts mean that Difference finds nothing under the stack policy. */
FString MatchKey(const FJsonObject& Definition, const FJsonObject& Stack);
bool SameField(const FJsonObject& L, const FJsonObject& R, const FString& Field);
bool ValidShape(const FJsonObject& A);
/** A number of the item itself: a plain number, or a field of the stack, a trait, the quality or the count, with times and plus. */
bool Resolve(FESGContext& C, const FJsonObject& Definition, const FJsonObject& Stack, const TSharedPtr<FJsonValue>& Source, double& Out);
/** The values of a trait that Rules holds for this item. */
bool TraitValue(FESGContext& C, const FString& Item, const FString& Trait, const FString& Field, TSharedPtr<FJsonValue>& Out);

/** The part of a stack that placing and counting need, without its JSON. */
struct FEntry
{
	FString Item, Inner;
	int64 Count = 0, Weight = 0, Expires = Never;
	int32 Slot = INDEX_NONE, Width = 1, Height = 1;
	bool bHeld = false, bLocked = false, bSlotless = false, bSpawn = false;
};
/** Everything that lies directly in one container. */
struct FBucket
{
	TMap<FString,FEntry> Stacks;
	TSet<FString> Inners;
	int64 Weight = 0;
};
/** Where every stack lies. It belongs to one version of the stack rows and follows their changes, so an
 * operation never looks at the stacks of containers that it does not touch. */
struct FIndex
{
	TWeakPtr<FJsonObject> Stacks, Catalog;
	TMap<FString,TSharedPtr<FBucket>> Bags;
	/** Stacks that changed since the last look, with the container in which the index still has them. */
	TMap<FString,FString> Stale;
	FBucket& Own(const FString& Bag);
};

/** The limits of a container, its own ones before those of its kind. */
struct FRules
{
	int32 Places = Unbounded, Columns = 0;
	int64 StackLimit = MaxUnits, Weight = Never;
	bool bWorld = false, bShared = false, bJoins = true, bBinds = false;
	FString Role, Deposits;
	const FList* Names = nullptr;
	const FList* Accepts = nullptr;
	bool HasNames() const { return Names && !Names->IsEmpty(); }
};

/** How a stack was before the operation touched it. */
struct FBefore
{
	bool bExisted = false;
	/** Holder is the owner of its root, also of the ground. Owner leaves out the ground, Who also open chests. */
	FString Item, Container, Root, Holder, Owner, Who;
	int64 Count = 0;
	TArray<FString> Links;
	TSharedPtr<FJsonObject> Row;
};

/** Units on their way into a container. */
struct FPiece
{
	explicit FPiece(FRow InRow) : Row(InRow) {}
	FRow Row;
	/** The ID that this piece may keep, and the stack it was cut from. */
	FString Key, Source;
	const FJsonObject* Line = nullptr;
	int32 Number = 0;
	int64 Cap = 1;
	/** It may fill other stacks, also locked ones. It goes to a slot that the request names. */
	bool bJoins = false, bLocked = false, bExplicit = false;
	/** The stacks that this piece became, and the last one that it filled. */
	TArray<FString> Made;
	FString Into;
};

/** A part of one stack that pays, by line of the price. */
struct FPayment
{
	FString Stack;
	int64 Count = 0;
	TMap<int32,int64> Lines;
};

struct FStore
{
	FESGContext& C;
	explicit FStore(FESGContext& Context) : C(Context) {}

	// ---- Rows. A pointer shows the row as it is now. Look it up again after a change or a nested operation.
	const FJsonObject& Rows(const TCHAR* Family) const;
	const FJsonObject* Stack(const FString& Key) const { return Obj(Rows(TEXT("stacks")),Key); }
	const FJsonObject* Bag(const FString& Key) const { return Obj(Rows(TEXT("containers")),Key); }
	const FJsonObject* Definition(const FString& Item) const { return Obj(Rows(TEXT("catalog")),Item); }
	const FJsonObject& DefinitionOf(const FJsonObject& Stack) const;
	/** A number in the header of the module. */
	int64 Header(const TCHAR* Name) const;
	int64 Advance(const TCHAR* Counter);

	FJsonObject& Family(const TCHAR* Name) { return Ensure(C.State(TEXT("items")),Name); }
	FJsonObject& Edit(const FString& Key);
	FJsonObject& EditBag(const FString& Key) { return Ensure(Family(TEXT("containers")),Key); }
	void Add(const FString& Key, FRow Row);
	void Remove(const FString& Key);
	/** Remove stacks in the order in which Each found them. Contents go before the bag around them, because the
	 * report has to know who had them. */
	void RemoveAll(const TArray<FString>& Found) { for (int32 I=Found.Num()-1; I>=0; --I) Remove(Found[I]); }
	/** Give a stack that this operation created another ID. */
	void Rename(const FString& From, const FString& To);
	FString Next();

	// ---- Where things lie
	const FBucket& In(const FString& Bag);
	/** Every stack in a container and in the containers inside it. */
	void Each(const FString& Bag, TFunctionRef<void(const FString& Key, const FEntry& Entry, const FString& Container)> Visit);
	/** The container, the ones around it and the root at the end. False for a damaged tree. */
	bool Path(const FString& Bag, TArray<FString>& Result) const;
	FString Root(const FString& Bag) const;
	FString Owner(const FString& Bag) const;
	/** The player who has what lies in this root. Nobody has what lies on the ground or in a shared container. */
	FString Player(const FString& Root) const;
	bool Within(const FString& Bag, const FString& Ancestor) const;
	bool Weigh(const FString& Bag, TMap<FString,int64>& Cache, int64& Out);
	FRules Rules(const FJsonObject& Bag) const;
	TSharedPtr<FJsonValue> Rule(const FJsonObject& Bag, const TCHAR* Name) const;

	// ---- Rights
	/** Reach, lease and the revision that the player saw. */
	bool Access(const FString& Bag, const FJsonObject& A, bool Reading = false);
	int64 View(const FString& Root) const;
	bool Held(const FString& Bag) const;
	/** Not reserved, and nothing in it is. Late says that its deadline does not matter. */
	bool Free(const FJsonObject& Stack, bool Late = false);
	/** Units that may be used now. */
	/** The present time of an item: world milliseconds, or the tick of the calendar that its definition names. */
	int64 Time(const FJsonObject& Definition) const;
	int64 TimeOf(const FString& Item) const { const auto* D = Definition(Item); return D ? Time(*D) : C.Now; }
	/** Units that have spoiled and only wait to be settled. */
	int64 Late(const FJsonObject& Stack) const { return Stack.HasField(TEXT("expires")) ? Overdue(Stack,TimeOf(Str(Stack,TEXT("item")))) : 0; }
	bool Spoiled(const FEntry& E) const { return E.Expires != Never && E.Expires <= TimeOf(E.Item); }
	int64 Usable(const FJsonObject& Stack) const { return Int(Stack,TEXT("count")) - Late(Stack); }
	/** A bound or confined copy may be limited to some actions. */
	bool Allows(const FJsonObject& Stack, const FString& Action) const;
	bool InRole(const FString& Key, const FJsonObject& Grant) const;

	// ---- Placing
	static int32 NamedSlot(const FRules& B, const FString& Name);
	static bool Accepts(const FList* Tags, const FJsonObject& Definition);
	static bool Cells(const FRules& B, const FJsonObject& D, int32 Slot, bool Turn, TArray<int32>& Out);
	bool Enter(FPiece& P, const FString& To, bool bLocked = false);
	/** Fill compatible stacks. */
	bool Join(FPiece& P);
	/** Add units to a stack that was compared before. */
	bool Blend(const FString& Receiver, FJsonObject& Part, int64 Units);
	/** Make new stacks of the rest. */
	bool Put(FPiece& P);
	bool Place(FPiece& P, const FString& To, bool bLocked = false) { return Enter(P,To,bLocked) && Join(P) && Put(P); }
	/** Pins of a stack that was used up in a merge go to the stack that took its units. */
	void FollowMerge(const FString& Key, const FString& Receiver, const FString& Destination);
	/** Take usable units out of a stack. The rest keeps the ID. Null when a link forbids it. Late units count
	 * too when their deadline does not matter. A part that is going to be used up needs no copy of an attachment. */
	TSharedPtr<FJsonObject> Lift(const FString& Key, int64 Count, bool bLate = false, bool bKeep = true);
	void Leaving(const FString& Key);
	/** The container that always comes with an item, such as the sockets of a sword or the inside of a chest. */
	bool Furnish(const FString& Key);
	/** True while the container that belongs to a stack keeps it from being spent. An empty one that came with it does not. */
	bool Carries(const FEntry& Entry);
	bool Give(const FJsonObject& A, int64 Start, bool Internal = false, bool Earned = false);
	bool Move(const FJsonObject& A);
	void Record(const FPiece& P, const FString& Stack, const FJsonObject& Part, int64 Count);
	/** Join the slices of a stack. Above a number of them, the usual one or Most, they are folded. */
	void Tighten(FJsonObject& Stack, int32 Most = 0);
	/** Units of an item that a player, or anybody, gets back from an open attempt or receives from an open job. */
	int64 Promised(const FString& Who, const FString& Item) const;

	// ---- Payment
	bool RootsFor(const FJsonObject& A, TArray<FString>& Roots);
	/** The containers of a player that can take what somebody gives: those with these roles, in the order of the roles, or
	 * all but what the player wears. */
	TArray<FString> PlacesOf(const FString& Who, const FJsonObject& A) const;
	bool Matches(const FJsonObject& P, const FString& Key, const FJsonObject& S);
	bool Allocate(const FJsonObject& A, TArray<FPayment>& Payments, FList* Shortage = nullptr);
	FList Selection(const TArray<FPayment>& Payments) const;
	bool Take(const FJsonObject& A, FList* Escrow = nullptr);
	bool Spend(const FString& Key, int64 Count, bool bLate = false);

	// ---- End of an operation
	/** Look at a stack and everything in it again although its row stays: a pin or the role around it changed. */
	void Review(const FString& Key);
	/** The limits, role or owner of a container change. */
	void Reopen(const FString& Bag, bool bContents);
	bool Settle();
	bool Layout(const FString& Name, bool bAll);
	/** Find a place for each stack of a list, in its order, without writing anything. */
	bool Arrange(const FRules& B, const TArray<FString>& Loose, TBitArray<>& Taken, TArray<int32>& Slots, TBitArray<>& Turns);
	/** Settle and report. Without a cause nobody gained or lost anything, for example when an item is renamed. */
	bool Finish(const TCHAR* Event, FRow Note, const FString& Cause);
	/** Compare the index with a fresh one. Only for development runs that ask for it. */
	void Verify();

	/** Where the units of this operation went, for the answer. */
	FList Transfers;
	int32 TransferCount = 0;
	/** The line of the request that is being worked on. A preview reports it with a refusal. */
	int32 Line = 0;
	TMap<FString,FBefore> Touched;
	TSet<FString> Reviewed;
	/** Containers whose own limits changed. */
	TSet<FString> Ruled;
	/** Why an owner gained or lost an item, by owner and item. The row of the owner alone counts for the contents of a bag. */
	TMap<FString,FString> Causes;
	/** Leave the worn effects to the pages of item_reconcile_grants. */
	bool bGrantsLater = false;
	/** Nobody loses what is theirs because of a limit, for example on the way home. */
	bool bUnlimited = false;
	/** A request names at most 128 lines. What the host clears out itself has no such limit and takes spoiled units along. */
	bool bEverything = false;
	/** Stacks that never pay, such as the blade that the payment improves. */
	TSet<FString> Spared;
	/** Units that this operation promises to somebody, by owner and item. They count for a limit like units in a bag. */
	TMap<FString,int64> Promises;
	/** Automatic places are given in the order in which stacks arrive. */
	int32 Arrivals = 0;

	bool BindOnArrival(FJsonObject& Piece, const FJsonObject& Definition, const FString& Destination);
	/** True if an unbound copy gets bound to the player who has this container. A vault binds whatever it holds. */
	bool BindsIn(const FJsonObject& Definition, const FString& Container, bool bVault) const;

private:
	FIndex& Index();
	void Sync(FIndex& I);
	FJsonObject& Stacks();
	void Remember(const FString& Key);
	bool CheckPins();
	bool CheckLimits(const TMap<FString,int64>& More);
	bool CountLinks();
	void Publish();
	void Report(const FString& Cause);
	TSharedPtr<FIndex> Seen;
};

/** The handles of running effects by the stack that gives them. */
using FRunning = TMap<FString,TArray<FString>>;
/** Reconcile the worn effects of these stacks with their definitions. With Running it is a repair, which trusts these
 * handles instead of the index and renews what is already there. */
bool Regrant(FStore& S, const TSet<FString>& Stacks, const FRunning* Running = nullptr);
bool CheckProviders(FESGContext& C, const FList& Requests);

// ---- Attached payloads
FString NewPayload(FESGContext& C);
/** A part of a stack with an attachment shares it, gets a copy or cannot be split. */
bool SplitLinks(FESGContext& C, FJsonObject& Part);

// ---- Definitions
/** Stored definitions of an earlier release keep some liberties that a new one no longer has. */
bool ValidDefinition(FStore& S, const FJsonObject& A, bool bStored = false);
const TSet<FString>& DefinitionFields();
bool ValidIdentity(const FJsonObject& A);
/** A price line, or a selector of an operation. */
bool Selector(FESGContext& C, const FJsonObject& P, bool bRequired, bool bNested = true);
/** A product of a recipe, or of a job that also says where to put it. */
bool ValidProduct(FStore& S, const FJsonObject& Line, bool bPlaced = false);

// ---- Work that has ended
/** Close a record: it keeps who, what and when. Above 256 closed records of a family the oldest leave. */
void Close(FStore& S, const TCHAR* Family, const FString& Key, std::initializer_list<const TCHAR*> Keep);
/** Put a record aside after a refusal, with the reason and a growing delay. */
/** Keep the highest number of a reservation whose record leaves. */
void Forget(FESGContext& C, int64 Generation);
void Defer(FJsonObject& Row, const FString& Reason, int64 Now);

/** Fields of an event: IDs and numbers only. Empty texts are left out. */
struct FNote
{
	FRow Row = MakeShared<FJsonObject>();
	FNote& Id(const TCHAR* Name, const FString& Text) { if (!Text.IsEmpty()) Row->SetStringField(Name,Text); return *this; }
	FNote& Number(const TCHAR* Name, double N) { Row->SetNumberField(Name,N); return *this; }
	FNote& Flag(const TCHAR* Name, bool b) { Row->SetBoolField(Name,b); return *this; }
	/** Copy fields of a row when it has them. */
	FNote& From(const FJsonObject& Source, std::initializer_list<const TCHAR*> Names)
	{
		for (const TCHAR* Name : Names)
			if (const auto V = Source.TryGetField(Name); V && V->Type != EJson::Object && V->Type != EJson::Array) Row->SetField(Name,V);
		return *this;
	}
};
}
