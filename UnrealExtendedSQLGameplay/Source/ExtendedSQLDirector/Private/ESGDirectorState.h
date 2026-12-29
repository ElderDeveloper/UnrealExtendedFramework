// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGPlan.h"
#include "ESGWorld.h"
#include "ESGValidation.h"

// Rows of the module "director":
//   definitions   name            shared settings that a source can start from
//   sources       source          its definition, session, counts, clock, waiting warnings and spent places
//   decisions     source/occurrence   answer of a direct trigger, for a retry
//   entries       entry           one assignment, from the reservation to its outcome
//   groups        group           members with their places
//   rosters       group           players and counts of a composed group
//   population    buckets, leases, sequence   charges of entries. The sequence also numbers runs and lives
//   permits       buckets, leases, sequence, rotation   short holds of an action
//   destinations  place or cell   the entry that has claimed it
//   bindings      binding         last generation of a reused actor
//   outcomes      outcome ID      answer of a retirement, for a retry
namespace ESG::Director
{
	using namespace ESG::World;
	constexpr int64 MaxTick = 9007199254740991LL;
	constexpr int32 MaxChain = 8;
	constexpr int32 MaxTries = 12;
	/** Steps that one plan can take besides the tick around them. */
	constexpr int32 MaxSteps = 254;

	/** Read a family or a row without copying anything. */
	inline const FRow* Rows(const FRow& Root, const TCHAR* Family)
	{
		const auto* Module = Obj(Root,TEXT("director"));
		return Module ? Obj(*Module,Family) : nullptr;
	}
	inline const FRow* Find(const FRow& Root, const TCHAR* Family, const FString& Key)
	{
		const auto* All = Rows(Root,Family);
		return All ? Obj(*All,Key) : nullptr;
	}
	/** A family that may be missing. */
	inline const FRow& Bank(const FRow& Root, const TCHAR* Family)
	{
		static const FRow Nothing;
		const auto* All = Rows(Root,Family);
		return All ? *All : Nothing;
	}
	/** The same for a change. Only call it for what really changes, and look rows up again after any other action. */
	inline FRow& Edit(FContext& C, const TCHAR* Family) { return Ensure(C.State(TEXT("director")),Family); }
	inline FRow& Edit(FContext& C, const TCHAR* Family, const FString& Key) { return Ensure(Edit(C,Family),Key); }

	/** Compare one text of a row without copying it. Many operations look through all entries. */
	inline bool Says(const FRow& Row, FStringView Field, FStringView Text)
	{
		static thread_local FString Word;
		const auto V = Row.TryGetField(Field);
		return V && V->Type == EJson::String && V->TryGetString(Word) && Text.Equals(Word,ESearchCase::CaseSensitive);
	}
	inline bool Is(const FRow& Row, FStringView State) { return Says(Row,TEXTVIEW("state"),State); }
	inline const FRow& DefinitionOf(const FRow& S)
	{
		static const FRow Nothing;
		const auto* D = Obj(S,TEXT("definition"));
		return D ? *D : Nothing;
	}
	inline bool OpenAt(const FRow& S, int64 Tick) { return Is(S,TEXT("open")) && Tick < Int(S,TEXT("stop_at"),MAX_int64); }
	/** Nobody may start something new: the provider is missing, or the host has not returned after a restart. */
	inline bool Resting(const FRow& S) { return Bool(S,TEXT("suspended")) || Bool(S,TEXT("resting")); }
	/** The delay before the next attempt of something that was refused. */
	inline int64 Later(int64 Now, int64 Tries) { return Now + FMath::Min<int64>(3600000,1000LL << FMath::Min<int64>(Tries,12)); }
	inline bool HostOnly(FContext& C) { return (!C.bResolvedIntent && !C.VisibleQuestions) || C.Fail(TEXT("denied")); }
	inline bool IsGuest(const FContext& C) { return C.bResolvedIntent || C.VisibleQuestions; }
	inline bool SameSession(FContext& C, const FRow& S, const FRow& A)
	{
		return !S.HasField(TEXT("session")) || Str(S,TEXT("session")) == Str(A,TEXT("session")) || C.Fail(TEXT("stale_session"));
	}
	inline bool Current(FContext& C, const FRow& S, const FRow& A)
	{
		// After a restart the session of the last host proves nothing until the new one has restored the source.
		// What a source that is over has left in the world can be ended without its provider.
		return SameSession(C,S,A) && (!Bool(S,TEXT("resting")) || C.Fail(TEXT("stale_session"))) && (!Bool(S,TEXT("suspended")) || !Is(S,TEXT("open")) || C.Fail(TEXT("provider_missing")));
	}
	/** The seed of the definition, or the secret that was drawn at the start. */
	inline int64 SeedOf(const FRow& S) { return Int(S,TEXT("stream"),Int(DefinitionOf(S),TEXT("seed"))); }
	inline FString StreamOf(const FContext& C, const FRow& S, const FString& Source) { return C.Scope + TEXT("|") + Source + TEXT("|") + LexToString(SeedOf(S)); }
	/** Repeatable for a source with a seed, as every release has drawn it. A secret needs more than 32 bits of state, or
	 * somebody who writes down enough results finds it by trying. */
	uint32 DrawOf(const FRow& S, const FString& Stream, uint32 Limit = 1000000);
	FString PickOf(const FRow& S, const TMap<FString,int32>& Weights, const FString& Stream);
	/** A number that never comes back in this scope, for the run of a source or the life of an entry. */
	int64 NextNumber(FContext& C);
	/** Places of two maps can have the same names. */
	inline FString Place(const FRow& Row, const FString& Site) { const FString Space = Str(Row,TEXT("space")); return Space.IsEmpty() ? Site : Space + TEXT("/") + Site; }

	/** What an operation was asked, without the host session. A retry finds its answer, whoever is the host by then. */
	FString NoteIntent(const FRow& Arguments);
	bool SameIntent(const FString& Noted, const FRow& Arguments);

	// Definitions and counting
	bool ValidDefinition(FContext& C, const FRow& D);
	/** Authored steps that run later. Names of actions and arguments are checked now, with the place of a mistake. So is
	 * a list that no transaction could ever hold. */
	bool KnownSteps(FContext& C, const TArray<FValue>& Steps, const FString& Path);
	/** Run authored steps for one occurrence. The same occurrence always sees the same random numbers. */
	bool RunSteps(FContext& C, const TArray<FValue>& Steps, const FRow& Names, const FString& Occurrence, const FString& Issuer);
	/** Answer of the source commands. The definition, the decisions and the warnings stay in the row. */
	TSharedRef<FRow> Brief(const FRow& S);
	/** One occurrence. Its amount becomes attempts, and hits become warnings at the clock of the context. */
	bool Count(FContext& C, const FString& Source, const FRow& Occurrence, int64 Chain);
	bool HasCrossing(const FRow& S);
	/** When a saved crossing can become an attempt, or MAX_int64. */
	int64 CrossingAt(const FRow& S);
	/** Whether another tick of the clock can still count. */
	bool Ticks(const FRow& S);
	/** Turn saved crossings into attempts as far as the cooldown, the limits and the waiting warnings allow. */
	bool Drain(FContext& C, const FString& Source);
	struct FPage { int64 Through = 0; int32 Matched = 0, Skipped = 0, Missed = 0; bool bMore = false; };
	bool ReadLedger(FContext& C, const FString& Source, int32 Limit, FPage& Out);
	/** False when somebody has removed the reader of this source from the ledger. */
	bool IsReading(const FRow& Root, const FString& Source);
	bool Selects(const FRow& D, const FRow& Event);
	struct FTimer { int32 Done = 0; int64 Oldest = -1; bool bMore = false; };
	/** Boundaries of the timer that came before the stop. At its end a source that rests catches up too. */
	bool RunTimer(FContext& C, const FString& Source, int32 Limit, FTimer& Out, bool bEnding = false);
	/** Whether the source has actions for this fire, so no host has to do anything. */
	bool RunsItself(const FRow& S, const FRow& Warning);
	/** Run the actions of a due warning. A refusal keeps the warning and tries again later. Alone means that nothing
	 * before it has used up this transaction, so a fire that does not fit never will. False when it only has to wait. */
	bool RunFire(FContext& C, const FString& Source, const FString& Fire, bool bAlone);
	int64 Pressure(const FRow& S, int64 Now);
	/** How many may be there, who comes into question and where they arrive, all of it in the definition. */
	bool ValidFill(FContext& C, const FRow& D);
	/** Make the definition of a starting source as hard as the world is. */
	bool Harden(FContext& C, FRow& D);
	/** Let at most one arrive, if the source still lacks somebody. The answer says who, or why nobody. */
	bool FillSource(FContext& C, const FString& Source);
	/** End admission. Entries that are not in the world yet are cancelled, at most Limit of them now. Returns their
	 * number through Ended. */
	bool Shut(FContext& C, const FString& Source, bool bExpireLive, int32 Limit, bool& bMore, int32* Ended = nullptr);
	/** Everything that came before the end of a source in its order, then the end. More means that the rest needs
	 * another transaction, and the tick takes it from there. */
	bool Conclude(FContext& C, const FString& Source, int32 Limit, bool bAlone, bool& bMore);

	// Entries
	bool Candidate(FContext& C, const FRow& A, const FString& Entry, FRow& Answer);
	bool ReserveOne(FContext& C, const FRow& A, const FString& Group);
	/** End one entry, pay its reward or keep it as a claim, and give every hold back. By names the player who earned it. */
	bool Finish(FContext& C, const FString& Entry, const FString& Outcome, const TCHAR* Reason = nullptr, const FString& By = {});
	/** Pay or write off an owed reward. Alone as in RunFire. */
	bool PayEntry(FContext& C, const FString& Entry, bool bForfeit, bool bAlone);
	void SettleSource(FContext& C, const FString& Source);
	const FRow* MembersOf(const FRow& Group);
	/** Release what has waited for its ground too long, together with the rest of its group. */
	bool ExpireHold(FContext& C, const FString& Entry);
	TSharedRef<FRow> Report(const FContext& C, const FRow& E, const TCHAR* Reason = nullptr);
	bool Compose(FContext& C, const FRow& A, const FRow& S, int64 Room, bool bCommit);

	int32 ExpirePermits(FContext& C, int32 Limit);
	/** The first limit that has no room for a price, or empty. */
	FString TightLimit(const FRow& Limits, const FRow& Costs);
	/** Refuse, and name what stands in the way as the place of the refusal. */
	inline bool Refuse(FContext& C, const TCHAR* Reason, const FString& Place) { C.Where = Place; return C.Fail(Reason); }
	/** The revision of the members of a group of rules, 0 for a group that nobody has joined. */
	int64 RosterOf(const FContext& C, const FString& Party);
	/** An encounter that is made for a party plans nothing new for other people than those that it was made for. */
	bool SameRoster(FContext& C, const FRow& S);

	// Recovery
	bool Audit(FContext& C);
	TArray<FString> Repair(FContext& C);
	void Uncertain(FContext& C, const FString& Source);
	bool ReconcileState(FContext& C, const FString& Source);
	bool Recover(FContext& C, const FString& Source);
	bool View(FContext& C, const FRow& A);
	int64 NextWake(const FRow& Root, int64 Now);

	void RegisterEntries();
	void RegisterGroups();
	void RegisterPermits();
	void RegisterState();
	void RegisterUpkeep();
	void UnregisterUpkeep();
	void RegisterProvider();
	void RegisterFill();
}
