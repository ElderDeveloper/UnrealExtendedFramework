// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGWorld.h"
#include "ESGRetention.h"
#include "ESGValidation.h"

/** Rows of this feature in one scope:
 * instances    one row per object with its state, its places and its links. A removed object leaves a small mark.
 * definitions  verbs, parts, states and timers that many objects share, one row per definition.
 * resources    places that several objects share.
 * attempts     what players do right now: holds, sessions, handoffs, pressed keys and places in a line. The key
 *              is holder/attempt. A claim occupies the places in its costs, nothing else counts them.
 * outcomes     one row per player with the last answers. A finished use leaves the attempts at once.
 * owed         refunds that could not be handed back yet.
 * timers       objects whose state ends by itself, and definitions whose objects wait for new timers.
 * usage        counters of limits and cooldowns, subject/scope/name. What counts for the life of an object is one row
 *              forever/object with an entry for every subject. A world with a thousand chests then needs a thousand
 *              rows, not one for each chest and player.
 * groups       cycles and contributions of objects that act together.
 * providers    which object a live endpoint belongs to. */
namespace ESG::Interactions
{
	using namespace ESG::World;
	/** A row that stays in memory while a plan replaces it. */
	using FHeld = TSharedPtr<const FRow>;
	inline constexpr int64 LastTick = 9007199254740991LL;
	/** Failed refunds and timers are tried this often, then the host decides. */
	inline constexpr int32 MaxTries = 10;
	inline constexpr int32 MaxLevels = 16;

	const FRow* Family(const FRow& Root, const TCHAR* Name);
	FHeld Hold(const FRow* Rows, const FString& Key);
	FRow& Table(FContext& C, const TCHAR* Name);
	inline int64 Later(int64 Now, int64 Tries) { return FMath::Min(LastTick, Now + 1000 * (int64(1) << FMath::Clamp<int64>(Tries, 0, 12))); }
	/** The plan has no calls or events left, so nothing else fits either. The other reason of IsNotNow, effects that have to
	 * be settled first, stops only the work that touches them. */
	inline bool PageFull(const FString& Reason) { return IsNotNow(Reason, false) && !IsNotNow(Reason, true); }
	/** The host wrote this plan itself. It is neither made for a guest nor a question of a viewer. */
	inline bool Trusted(const FContext& C) { return !C.bResolvedIntent && !C.VisibleQuestions; }

	/** One object together with the row that holds its verbs: a shared definition or the object itself. */
	struct FObject
	{
		FString Key;
		FHeld Row, Shape;
		explicit operator bool() const { return Row.IsValid() && Shape.IsValid(); }
		const FRow& operator*() const { return *Row; }
		const FRow* operator->() const { return Row.Get(); }
	};
	/** The object as its current definition describes it. An older row is translated on the way. */
	FObject Find(const FRow& Root, const FString& Key, bool bRemoved = false);
	/** The row of an object for changes, translated to its current definition. */
	FRow& Edit(FContext& C, const FString& Key);
	FHeld VerbOf(const FObject& O, const FString& Name);
	FValue ValueOf(const FObject& O, const FString& Name);
	/** False for an object whose saved state means nothing to its current definition. It keeps all that it holds. */
	bool Known(const FObject& O);
	/** Changes with everything that a use depends on. Prompts, icons and arguments are only labels. */
	FString StampOf(const FRow& Verb);
	/** What an open session depends on. */
	FString SessionStamp(const FRow& Verb);

	bool Listed(const FRow& A, const TCHAR* List, const FString& Value);
	bool Current(const FObject& O, const FRow& A);
	const FRow* Binding(const FRow& O, const FString& Part);
	const FRow* Assignment(const FRow& O, const FString& Principal);
	bool Evidence(const FObject& O, const FRow& A, const FString& Principal);
	bool Supported(const FRow& Root, const FRow& O);
	FString SupportStamp(const FRow& Root, const FRow& O);
	bool Visible(const FRow& O, const FString& Issuer);
	FString RoleOf(const FRow& O, const FRow& A, const FString& Issuer);
	int64 Grant(const FRow& O, const FString& Issuer);
	/** The live endpoints of an object are gone. Each part waits for a new one. */
	void DetachParts(FContext& C, const FString& Key);
	/** Start or stop the timer that belongs to the state of an object. */
	void Arm(FContext& C, const FString& Key);
	/** Move an object to a state and count the change. */
	void Enter(FContext& C, const FString& Key, const FString& State, bool bRestock);

	/** The places of an object or of a shared resource. */
	struct FPlace
	{
		int64 Capacity = 0, HolderCap = -1, Generation = 0;
		/** False when nobody registered it or when it is gone. */
		explicit operator bool() const { return Generation > 0; }
	};
	FPlace PlaceOf(const FRow& Root, const FString& Name);
	/** Units that running claims hold, counted from the claims themselves. */
	struct FOccupancy
	{
		TMap<FString, int64> Used, Own, Line;
		/** object/verb of the claims of one holder, with the key of the claim. */
		TMap<FString, FString> Mine;
		FOccupancy(const FContext& C, const FString& Holder);
		bool Fits(const FRow& Root, const FRow& Costs) const;
	};
	/** The places that a use of this verb needs. Empty, or bad_resource, holder_limit or resource_busy when there are none. */
	FString PriceOf(const FRow& Root, const FObject& O, const FRow& V, const FOccupancy& Now, FRow& Costs);

	/** Values that an authored step may name. "@use.cycle" stands for the value itself, "lot_{cycle}" writes it into a text. */
	struct FTerms
	{
		TMap<FString, FValue> Values;
		void Add(const FString& Name, const FString& Value) { if (!Value.IsEmpty()) Values.Add(Name, MakeShared<FJsonValueString>(Value)); }
		void Add(const FString& Name, int64 Value) { Values.Add(Name, MakeShared<FJsonValueNumber>(double(Value))); }
		/** The answer of an earlier step. */
		void Keep(const FString& Name, const FRow& Answer);
	};
	FTerms TermsOf(const FObject& O, const FRow& Use);
	/** Fill in the terms: "@use.cycle", the negative "@-use.value.price" and texts such as "@use.lot_{cycle}". An
	 * unknown one refuses. bLater keeps the answers of earlier steps for the moment when the steps run. */
	bool Bind(FContext& C, FValue& V, const FTerms& Terms, bool bLater = false);
	/** Run the steps of a definition with the rights of its author. After receives the terms with the answers of the steps. */
	bool Act(FContext& C, const TArray<FValue>& Steps, FTerms Terms, FTerms* After = nullptr);
	/** The names in a term such as "value.price" or "lot_{cycle}". */
	TArray<FString> NamesIn(const FString& Term);
	/** The public values that the steps of a verb name, as they are now. Whoever agreed to a price pays that one. */
	TSharedRef<FRow> DealOf(const FObject& O, const FRow& V);
	/** Check the steps that a command brings along before anything of it happens. */
	bool CheckWork(FContext& C, const FRow& A, const TCHAR* Field);

	enum class ETruth : uint8 { No, Yes, Unknown };
	/** The condition of an author, asked about the player C.Issuer. */
	ETruth Ask(FContext& C, const FObject& O, const FRow& V, const FRow& Use);
	/** The same during a use. Its stake may be what the condition asks for, so it counts as if it was still there. */
	ETruth Still(FContext& C, const FObject& O, const FRow& V, const FRow& T);
	/** The steps that give back what an unfinished use has reserved. */
	TArray<FValue> StakeOf(const FContext& C, const FRow& T);

	/** One counter of a limit. */
	struct FLimit
	{
		FString Key, Name, Calendar;
		/** Until is the end of the window that runs now, on the clock of the limit. */
		int64 Count = MAX_int64, Period = 0, Cooldown = 0, Used = 0, Next = 0, Until = LastTick;
		bool bKnownClock = true;
		/** The shared row and the entry of a count that never ends, otherwise empty. */
		FString Page, Entry;
	};
	TArray<FLimit> LimitsOf(const FContext& C, const FObject& O, const FString& Verb, const FRow& V, const FRow& Use);
	/** Empty, or cooldown, quota_exhausted or unknown. ReadyAt is the world time at which it ends, or -1. */
	FString Exhausted(const FContext& C, const TArray<FLimit>& Limits, int64& ReadyAt);
	void CountUse(FContext& C, const TArray<FLimit>& Limits);

	/** What one key press on an object could start for a viewer. */
	struct FChoice
	{
		FString Verb;
		FHeld Row;
		/** A public code for why it cannot start now, empty when it can. */
		FString Refusal;
		int64 ReadyAt = -1, Ahead = 0;
		/** The author switched it off, also through a condition. It cannot be pressed at all. */
		bool bClosed = false;
	};
	struct FChoices
	{
		FChoice Tap, Hold;
		/** A condition was open, or a verb needs a role that only the host can confirm. */
		bool bPartial = false;
	};
	/** State, role, part, slot and visibility of a verb. */
	bool Allowed(const FContext& C, const FObject& O, const FRow& V, const FRow& A);
	/** True while the object holds enough of what a use of this verb takes from it. */
	bool Stocked(const FObject& O, const FRow& V);
	/** bLook leaves out the evidence of the host. The answer can be shown, but not pressed. */
	bool Choose(FContext& C, const FObject& O, const FRow& A, FChoices& Out, bool bLook = false);
	void Present(FContext& C, const FObject& O, const FRow& A, const FChoices& Choices, FRow& Out, bool bLook = false);
	bool TokenFits(const FContext& C, const FObject& O, const FRow& A, const FChoice& Choice, const FString& Token);

	/** An attempt that may occupy places. The others are a pressed key without a hold and a place in line. */
	bool Claims(const FRow& T);
	/** False for a finished use that an older save still keeps among the attempts. */
	bool Live(const FRow& T);
	int64 Deadline(const FRow& T);
	/** The claim in this row, also one that the first release stored. */
	FHeld ClaimAt(const FRow& Root, const FString& Key);
	/** An attempt of the holder. The row of an older save has the plain attempt as its key. */
	FHeld AttemptOf(const FRow& Root, const FString& Holder, const FString& Attempt, FString* Key = nullptr);
	/** A finished use, as long as its player can ask about it. */
	FHeld OutcomeOf(const FRow& Root, const FString& Holder, const FString& Attempt);
	bool Disclosed(const FRow& Root, const FRow& T, const FString& Holder);
	void Copy(const FRow& T, FRow& Out);
	/** How many in the line come before this one and want one of the same places. */
	int64 AheadOf(const FRow& Root, const FRow& T);
	/** A session can go on. */
	bool Occupied(const FContext& C, const FRow& T);
	/** End the claims that no longer fit these objects after a change of them, or all of them, and hand back what they
	 * reserved. A crowd is closed by the next sweeps, but none of its claims counts any more. */
	void Release(FContext& C, const TSet<FString>& Objects, bool bAll = false);
	/** An object and everything that stands on it. */
	TSet<FString> WithDependents(const FRow& Root, const FString& Key);
	/** Forget the endpoints of parts that an object no longer has. */
	void DropParts(FContext& C, const FString& Key);
	/** Contributions still wait in this group. */
	bool Counts(const FContext& C, const FRow& Group);
	/** A seat in a group goes along with the use that holds it. */
	void MoveSeats(FContext& C, const FString& From, const FString& To);
	/** Let the next players in line start where a place became free. */
	void CallNext(FContext& C);
	/** One page of rows from before the current layout. False when nothing is left. */
	bool Modernize(FContext& C, int64& Budget);
	bool Outdated(const FRow& Root);
	void MoveUsage(FContext& C, const FString& Object, const FRow& Row);

	int64 NextDue(const FRow& Root, int64 Now);
	void Open(FContext& C, int64& Budget, bool& bMore);
	void Prune(FContext& C, int64 Before, Retention::FBudget& Budget);
	/** Run the work of a timer entry that is due. */
	bool Ring(FContext& C, const FString& Key);

	void RegisterObjects();
	void RegisterSupports();
	void RegisterUses();
	void RegisterGroups();
	void RegisterViews();
	void RegisterTravel();
}
