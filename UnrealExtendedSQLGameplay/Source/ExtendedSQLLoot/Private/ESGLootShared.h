// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGValidation.h"
#include "ESGWorld.h"
#include "Math/RandomStream.h"

// Rows of the module "loot":
//   catalog     table ID            the published definition, with the tables that it uses
//   sources     chest or drop       roster, generation and the result of each audience in this generation
//   rolls       roll ID             frozen options, holds and later the receipt
//   counters    scope/group         misses, awards and holds. scope/table/entry when an entry names no group.
//               timeline            the order of guarantees that are due
//   names       uses                how often names have become free, kept for many of them together
//   dispatches  ticket              work for an outside service
//   confirmations provider/proof    proofs that were used once
namespace ESGLoot
{
using namespace ESG;
using FRow = TSharedRef<FJsonObject>;
using FList = TArray<TSharedPtr<FJsonValue>>;
constexpr int32 MaxActions = 128;
constexpr int32 MaxDraws = 4096;
constexpr int32 MaxTrace = 96;
constexpr int32 MaxTableDepth = 8;
constexpr int64 Exact = 9007199254740991LL;

/** Read a row without copying its family. */
inline const FJsonObject* Rows(const FJsonObject& Root, const TCHAR* Family)
{
	const auto* Module = Obj(Root,TEXT("loot"));
	return Module ? Obj(*Module,Family) : nullptr;
}
inline const FJsonObject* Find(const FJsonObject& Root, const TCHAR* Family, const FString& Key)
{
	const auto* All = Rows(Root,Family);
	return All ? Obj(*All,Key) : nullptr;
}
/** The family or one of its rows for a change. Look rows up again after any other action has run. */
inline FJsonObject& Edit(FESGContext& C, const TCHAR* Family) { return Ensure(C.State(TEXT("loot")),Family); }
inline FJsonObject& Edit(FESGContext& C, const TCHAR* Family, const FString& Key) { return Ensure(Edit(C,Family),Key); }

/** Keeps a row alive while other actions replace it in the scope. */
inline TSharedPtr<FJsonObject> Hold(const FJsonObject& Root, const TCHAR* Family, const FString& Key)
{
	const TSharedPtr<FJsonObject>* Row = nullptr;
	const auto* All = Rows(Root,Family);
	return All && All->TryGetObjectField(Key,Row) ? *Row : nullptr;
}

inline bool Is(const FJsonObject& Row, const TCHAR* Status) { return Str(Row,TEXT("status")) == Status; }
/** Nothing of this roll can be paid any more. */
inline bool Final(const FJsonObject& R) { return Is(R,TEXT("paid")) || Is(R,TEXT("expired")) || Is(R,TEXT("cancelled")); }
/** An offer or drop that waits for its player, or for the host to repair it. */
inline bool Waiting(const FJsonObject& R) { return Is(R,TEXT("open")) || Is(R,TEXT("quarantined")); }
/** The deadline has passed, whether or not somebody has cleaned up. */
inline bool Overdue(const FJsonObject& R, int64 Now) { return Waiting(R) && Now >= Int(R,TEXT("ends_at"),MAX_int64); }
/** A rehearsal is running. A reward in it must not start another one. */
inline bool Rehearsing(const FJsonObject& Root)
{
	const auto* Module = Obj(Root,TEXT("loot"));
	return Module && Bool(*Module,TEXT("checking"));
}
inline bool HostOnly(FESGContext& C) { return (!C.bResolvedIntent && !C.VisibleQuestions) || C.Fail(TEXT("denied")); }
inline bool HasText(const FJsonObject& Row, const TCHAR* Key, const FString& Expected)
{
	return Arr(Row,Key).ContainsByPredicate([&](const auto& V){ return V->Type == EJson::String && V->AsString().Equals(Expected,ESearchCase::CaseSensitive); });
}
inline TSharedPtr<FJsonValue> Text(const FString& Value) { return MakeShared<FJsonValueString>(Value); }

/** Misses, awards and holds of one group in one scope. */
struct FCounter
{
	int64 Misses = 0, Issued = 0, Reserved = 0, Pending = 0, Open = 0, Due = 0, Maximum = -1;
	int64 Generation = 1, Revision = 0;
	/** The revision before this plan. A caller may fence it. */
	int64 Seen = 0;
	FString Unit, Visible;
	/** Only a statistic. No help, no limit, no name of its own, so it may be forgotten with time. */
	bool bPlain = false;
	/** Written by an earlier release, which counted the entries of all tables under their bare names. */
	bool bEarlier = false;
	bool bStored = false, bChanged = false;
	void Change() { ++Revision; bChanged = true; }
};

/** A working copy of the counters. A forecast throws it away, a roll saves what it changed. */
class FLedger
{
public:
	explicit FLedger(const FJsonObject& Root);
	/** The same counts for a trial that may be taken back. */
	FLedger(const FLedger& Other);
	/** Old names the counter of an earlier release that this one continues. */
	FCounter& At(const FString& Key, const FString& Old = {});
	/** A loss in a row. The first one that makes a reward due takes the next place in the queue. */
	void Miss(FCounter& Counter, int64 After);
	void Save(FESGContext& C) const;
	/** Two ledgers never share a number, so an entry can keep the address of its counter. */
	const uint32 Serial;
private:
	const FJsonObject* Stored;
	TMap<FString,TSharedPtr<FCounter>> Known;
	int64 Order = 0;
	bool bOrdered = false;
};
FCounter ReadCounter(const FJsonObject* Row);

/** One entry at one level, ready to draw. */
struct FEntry
{
	FString Id, Group, OldGroup, Scope, PityScope, Child, Visible;
	const FJsonObject* Row = nullptr;
	double Chance = -1, Weight = -1, HelpStep = 0, PartyStep = 0;
	int64 HelpAfter = MAX_int64, MostTimes = -1, Value = 0, Sort = 0;
	/** The limit that holds, of the entry itself or of its group. */
	int64 Most = -1;
	/** The price of one unit in the cheapest grade that can come. */
	int64 Cheapest = 0;
	int32 Low = 1, High = 1, Samples = 1, GradeLow = -1, GradeHigh = -1;
	/** Running sums of the grade weights, empty for a pinned grade. */
	TArray<double> Grades;
	bool bAgain = false, bDivisible = false, bMandatory = false, bHelp = false, bUnits = false, bNamed = false, bEmpty = false;
	/** The only reward is an item and its own count is the quantity. */
	bool bItem = false;
	/** The group was named by the author. It inherits the limit of the group. */
	bool bGroup = false;
	/** The unit of the limit was named too. */
	bool bUnitNamed = false;
	/** Each grade has a price of its own. */
	bool bGradePrices = false;
	/** From a roll that brings its own entries. No published table tells its limit. */
	bool bInline = false;
	/** No grade of the window can come. Only a problem if the entry is drawn. */
	bool bNoGrade = false;
	/** Not asked yet, allowed or excluded. Holds until the scope changes. */
	int8 Allowed = -1;
	const TCHAR* Why = nullptr;
	/** Counters of the ledger with this number. */
	uint32 Ledger = 0;
	FCounter* Counter = nullptr;
	FCounter* Pity = nullptr;
};
struct FTable
{
	FString Name, Fallback;
	double Gate = 1, Multiplier = 1;
	int32 Picks = 1, MaxPicks = 1;
	int64 Cap = -1;
	bool bPicks = false;
	TArray<FEntry> Entries;
	/** Resolving order. Required rewards first, then sort and ID. */
	TArray<int32> Order;
	TArray<TSharedPtr<FJsonObject>> Held;
};

/** Check the shape of a table. Strict also refuses names that no table or entry has. */
bool ValidTable(const FJsonObject& Table, bool bStrict, FString& Reason, FString* Path = nullptr);
/** Read one level of a table into numbers. Rows stay owned by the caller or by the result. */
bool Compile(const FJsonObject& Table, const FString& Name, int32 Level, bool bExact, FTable& Out, FString& Reason);
/** Tables that this one opens, draws affixes from or falls back to. */
bool References(const FJsonObject& Table, TArray<FString>& Keys);
bool TypedRange(const FJsonObject& Row, int32& Low, int32& High);
int64 PriceAt(const FEntry& E, int32 Grade);
/** Whether this grade of the window can be drawn. */
bool CanGrade(const FEntry& E, int32 Grade);
/** How many groups may have to come at the same time. */
int32 Promises(const FTable& Table);
/** The name under which an entry counts misses and awards. */
FString GroupOf(const FString& Table, const FJsonObject& Entry);
bool AffixSpec(const FJsonObject& Row);
/** The names that affixes of a reward draw from, with the number of each draw. */
void AffixDraws(const FJsonObject& Entry, TArray<TPair<FString,int64>>& Out);
/** The sum of the smallest values. */
int64 LeastSum(TArray<int64>& Values, int64 Count);
/** Limits of a published table by scope and group, as "3 awards". Fresh is used for a table of an earlier release. */
const FJsonObject& LimitsOf(const FJsonObject& Table, FJsonObject& Fresh);
/** The number in a reward that a quantity multiplies, or none. */
FString QuantityField(const FJsonObject& Action);
/** Apply one function to every single step of a reward, also inside the answers of a condition and in the steps for
 * each member of a group. Without members only to those that belong to the recipient alone. */
bool EachStep(const FJsonObject& Step, TFunctionRef<bool(FJsonObject&)> Visit, bool bMembers = true);
/** Installed, and no roll of its own that would escape the budget of the table. */
bool KnownAction(FESGContext& C, const FJsonObject& Step);
/** Check actions, arguments and questions of a table. Place receives the first mistake. */
bool CheckRewards(FESGContext& C, const FJsonObject& Table, FString& Place);
bool Define(FESGContext& C, const FJsonObject& A);
bool Publish(FESGContext& C, const FJsonObject& A);
/** Publish tables that a rename has changed. The counters are its own business. */
bool Republish(FESGContext& C, const FJsonObject& Tables);
bool CheckTables(FESGContext& C, const FJsonObject& A);
bool RetireTable(FESGContext& C, const FJsonObject& A);

/** Conditions, rewards and prices were written by the host. They have its rights, whoever decides in the end. */
struct FAuthor
{
	explicit FAuthor(FESGContext& C) : Rights(C.bResolvedIntent,false), Questions(C.VisibleQuestions,nullptr) {}
	TGuardValue<bool> Rights;
	TGuardValue<const TArray<FString>*> Questions;
};
/** A published table can say which attribute of its owner is the luck and which group plays together. Null if the caller
 * has said it already or nothing is known, else the same arguments with both numbers. */
TSharedPtr<FJsonObject> WithLuck(FESGContext& C, const FJsonObject& A);
/** Whether a condition holds, in the scope or in the view of a rehearsal. An open question refuses the roll. A player who
 * asks for the odds sees an entry as possible when the condition reads something that is hidden from that player. */
bool Condition(FESGContext& C, const FJsonObject& Row, bool& bPass, const FJsonObject* World = nullptr, bool bForPlayer = false);
/** Rehearse rewards on a private view of the scope. After receives that view. */
bool Trial(const FESGContext& Context, const FJsonObject& Root, const FList& Steps, FString& Reason, TSharedPtr<FJsonObject>* After = nullptr);

class FResolver
{
public:
	FResolver(FESGContext& Context, const FJsonObject& Input, FLedger& Tally, const FJsonObject* Catalog);
	/** Start a roll. The compiled tables stay for the next one. */
	void Begin(int32 Seed);
	bool Run(const FJsonObject& Root);
	/** Compiled entries forget which conditions held. Call it after the scope has changed. */
	void Forget();

	FList Options, Trace;
	FRandomStream Stream;
	int32 Draws = 0;
	/** The root gate of the last roll let it through. */
	bool bPassed = false;
	bool bTrace = true;
	/** A replacement keeps the counters that its first roll had fenced. */
	bool bFenced = true;
	/** The table was published by this version, so its guarantees were counted as far as they were known. */
	bool bChecked = false;
	/** A player asks for the odds. */
	bool bForPlayer = false;
	/** Rehearsals read this view instead of the scope. A forecast of a whole run fills it. */
	const FJsonObject* World = nullptr;
	FLedger* Ledger;
	const bool bChoice;
	/** How many options the player takes. An offer that is smaller than that can lower it. */
	int32 Choose;
private:
	enum class EAward : uint8 { Refused, Blocked, Empty, Paid };
	struct FBudget
	{
		int64 Cap = 0, Spent = 0, Kept = 0;
		TArray<int64> Offered;
	};
	struct FHelp
	{
		FString Key;
		bool bGuaranteed = false;
	};
	FESGContext& C;
	const FJsonObject& Args;
	const FJsonObject* Tables;
	FString Holder, Owner, Path;
	TMap<FString,TSharedPtr<FTable>> Compiled;
	/** Limits of published groups by counter, true for units. Read when the first member asks. */
	TMap<FString,TPair<int64,bool>> Shared;
	/** Whether a table or one below it can have nothing to give: a limit, a group, or a level where nothing comes. */
	TMap<FString,bool> Lacking;
	TArray<FBudget> Budgets;
	TArray<FHelp> Above;
	TSet<FString> Selected;
	FList Guards;
	/** The table that is being resolved. */
	const FTable* Here = nullptr;
	/** What the affixes of a required reward may cost, and what the ones that follow need at least. */
	int64 Purse = MAX_int64, Later = 0;
	int32 Visits = 0, Actions = 0, Fields = 0;
	/** The offer is full with so many options. */
	int32 Places = 128;
	const bool bForgets, bWaits;
	bool bShared = false;

	FTable* Open(const FString& Name, const FJsonObject* Inline = nullptr, bool bQuiet = false);
	void Skip(const FString& Entry, const TCHAR* Why);
	double Draw(const FString& Entry, const TCHAR* Kind, double High = 1, double Low = 0);
	int32 Range(int32 Low, int32 High, const FString& Entry);
	FString ScopeOf(const FString& Name) const;
	void Bind(FEntry& E);
	void Inherit(FEntry& E);
	FCounter& CounterOf(FEntry& E) { Bind(E); return *E.Counter; }
	FCounter& PityOf(FEntry& E) { Bind(E); return *E.Pity; }
	FString KeyOf(const FEntry& E) const { return ScopeOf(E.Scope) + TEXT("/") + E.Group; }
	FString PityKeyOf(const FEntry& E) const { return ScopeOf(E.PityScope) + TEXT("/") + E.Group; }
	bool Fences(FEntry& E);
	int64 Room(FEntry& E);
	int64 Left(const FBudget& Budget) const;
	bool Full() const { return bChoice && Options.Num() >= Places; }
	bool MayLack(const FString& Name, int32 Depth);
	bool Dry(const FEntry& Parent, double Scale, int32 Depth);
	const TCHAR* Unavailable(FEntry& E, double Scale, int32 Depth);
	bool Eligible(FEntry& E, double Scale);
	bool Rehearse(FEntry& E, double Scale, bool& bPass);
	bool Names(const FString& Pool, TArray<FEntry*>& Out);
	int64 LeastAffixes(const FEntry& E);
	bool Affixes(const FJsonObject& Spec, FList& Out, int64& Extra, FList& Checks);
	bool Expand(TSharedPtr<FJsonValue>& V, const FString& Entry, int64& Extra, FList& Checks, int32 Depth = 0);
	int64 Need(FEntry& E, double Scale, int32 Depth);
	EAward Award(FEntry& E, double Scale, int32 Depth);
	EAward OpenChild(FEntry& E, int32 Units, double Scale, int32 Depth);
	/** Missing makes a fallback give exactly so many options. */
	bool Resolve(FTable& Table, double Scale, int32 Depth, int32 Missing = 0);
	bool Complete();
	/** Keep the patience that an award has used up, until the award is really paid. */
	void KeepPatience(int32 Option, const FString& Key, const FCounter& Pity);
};

/** Turn a hold into an award or give it back. Only an award insists on a hold that is still valid. */
bool SettleHold(FESGContext& C, FLedger& Ledger, const FJsonObject& Option, bool bIssue, bool bChoice);
bool Authorized(const FESGContext& C, const FJsonObject& Roll, const FJsonObject& Args);
/** Who may read a roll by its name: everybody who can decide it now, and the recipient of a settled one for good. */
bool Readable(const FESGContext& C, const FJsonObject& Roll, const FJsonObject& Args);
/** The caller has seen this revision, and this generation of the chest. */
bool Matches(const FJsonObject& R, const FJsonObject& A);
bool CheckGuards(FESGContext& C, const FJsonObject& Option);
bool DeliveryShape(FESGContext& C, const FJsonObject& Roll);
/** The largest delivery that this roll can become still fits into the outbox. */
bool Deliverable(FESGContext& C, const FJsonObject& Roll);
/** Every saved reward still has its action. */
bool Available(const FESGContext& C, const FJsonObject& Roll);
/** End a roll. An expired or cancelled one gives every hold back, the others pay the picked options. */
enum class EEnd : uint8 { Take, Deliver, Expire, Cancel };
bool Finish(FESGContext& C, const FString& Roll, const FJsonObject& Args, EEnd End);
/** Settled rows keep the receipt and lose what only a new decision would need. */
void Slim(FJsonObject& R);
/** Public fields of a roll that everybody with access may know. */
void Summary(const FJsonObject& R, FJsonObject& Out);
/** The same as a flat event, with the player and the cause. */
void Announce(FESGContext& C, const TCHAR* Event, const FJsonObject& R);
/** The complete result for the host. */
void Show(FESGContext& C, const FJsonObject& R);
/** Rows of a public option list. */
FList PublicOptions(const FJsonObject& R);
bool RollSettings(const FJsonObject& A);
/** A name is free again. What is drawn under it next is something else. Rolls that leave no row are counted apart. */
void NextUse(FESGContext& C, const FString& Name, bool bNoRow = false);

/** A counter that gets another name, because its entry, its group or its limit has changed. Names are without the scope. */
struct FMove
{
	FString From, To;
	/** Whose counter it is. Empty for a whole group. */
	FString Table, Entry;
	/** Somebody else still counts under the old name, so this one takes a copy along. */
	bool bCopy = false;
	/** The definition of the entry after an update, for offers that carry the old one with them. */
	const FJsonObject* Now = nullptr;
};
/** Move counters with everything that open offers hold of them. Two counts in one place are added when they may merge,
 * otherwise the change is refused as name_taken. */
bool MoveCounters(FESGContext& C, const TArray<FMove>& Moves, bool bMerge, int64& Count);
/** Give settled rows of an earlier release a date, so that cleaning finds them. False when Spend has nothing left. */
bool Adopt(FESGContext& C, TFunctionRef<bool()> Spend);
/** What the open offers really hold, counted again from the offers. */
void CountHolds(const FJsonObject& Root, TMap<FString,FCounter>& Holds);

bool Source(FESGContext& C, const FJsonObject& A);
bool CloseSource(FESGContext& C, const FJsonObject& A);
/** A new generation. Open offers of the old one end with it, or refuse it. More means that some are left for another call. */
bool Restock(FESGContext& C, const FString& Name, bool bCancel, bool& bMore);

bool Receipt(FESGContext& C, const FJsonObject& A);
bool Pending(FESGContext& C, const FJsonObject& A);
bool Offers(FESGContext& C, const FJsonObject& A);
bool Compact(FESGContext& C, const FJsonObject& A);
bool Upgrade(FESGContext& C, const FJsonObject& A);
bool Dispatch(FESGContext& C, const FJsonObject& A);
bool Outbox(FESGContext& C, const FJsonObject& A);
bool Reconcile(FESGContext& C, const FJsonObject& A);
bool Cancel(FESGContext& C, const FJsonObject& A);
bool Forecast(FESGContext& C, const FJsonObject& A);
bool Times(FESGContext& C, const FJsonObject& A);
bool Reset(FESGContext& C, const FJsonObject& A);
bool Forget(FESGContext& C, const FJsonObject& A);
bool Wake(FESGContext& C, const FJsonObject& A);
bool Rename(FESGContext& C, const FJsonObject& A);
}
