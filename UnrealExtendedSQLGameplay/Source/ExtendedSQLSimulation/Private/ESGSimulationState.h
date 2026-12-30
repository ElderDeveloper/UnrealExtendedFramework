// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGPlan.h"
#include "ESGValidation.h"
#include "ESGWorld.h"

// The rows of this module and the few rules that all of its files share. Reading never copies a family and
// never changes one. A row that is no object counts as missing, so a damaged save cannot reach a handler.
namespace ESG::Simulation
{
	using namespace ESG::World;
	inline constexpr int64 LastTick = 9007199254740991LL;
	/** Ended records that stay readable. Older ones make room by themselves. */
	inline constexpr int32 KeepEnded = 512;
	/** How the rows of a world lie: as now, or partly as in the first release. */
	inline constexpr int64 OldLayout = 2, RowLayout = 3;

	const FRow* Rows(const FRow& Root, const TCHAR* Family);
	const FRow* Find(const FRow& Root, const TCHAR* Family, const FString& Key);
	/** The row has lost its name or a number that everything else relies on. No operation follows it, and the host
	 * can drop it. */
	bool IsDamaged(const TCHAR* Family, const FString& Key, const FRow& Row);
	/** The row itself, for a loop or a plan that may replace the family around it. */
	TSharedPtr<FRow> Hold(const FRow& Root, const TCHAR* Family, const FString& Key);
	/** The values of the module itself, for changes. */
	FRow& Header(FContext& C);

	/** A world that still has rows of the first release. */
	bool IsOldWorld(const FRow& Root);
	/** The first change of a world. A small old one is brought up to date at once. */
	void BeginLayout(FContext& C);
	/** Bring up to Budget rows up to date. False when nothing is left that could be done now. */
	bool Modernize(FContext& C, int64& Budget, bool bOpening);
	/** The schedule of an agent, or nothing. An old one may lie there although it is over. */
	const FRow* ScheduleOf(const FRow& Root, const FString& Agent);
	void RenewSchedule(FRow& State, const FString& Agent);

	/** One family, or one of its rows, for changes. */
	FRow& Table(FContext& C, const TCHAR* Family);
	FRow& Edit(FContext& C, const TCHAR* Family, const FString& Key);
	/** Set or remove a whole row. */
	void PutRow(FContext& C, const TCHAR* Family, const FString& Key, const TSharedPtr<FRow>& Row);
	void DropRow(FContext& C, const TCHAR* Family, const FString& Key);

	/** The rows that somebody changes while this object lives, by family. A page of due work looks at these again
	 * instead of at the whole world. A change of a schedule or a commitment counts for the agent. */
	struct FChanged
	{
		TMap<FString,TSet<FString>> Rows;
		FChanged();
		~FChanged();
		const TSet<FString>* In(const TCHAR* Family) const { return Rows.Find(Family); }
	private:
		FChanged* Outer;
	};

	template<typename FVisit> void Each(const FRow* Family, FVisit&& Visit)
	{
		if (!Family) return;
		for (const auto& Pair : Family->Values)
			if (const FRow* Row = AsRow(Pair.Value)) Visit(FString(*Pair.Key), *Row);
	}

	/** Whole numbers and texts for loops over thousands of rows: one lookup for each, under a name that stays in memory. */
	inline int64 Quick(const FValue* V, int64 Default)
	{
		const double Number = V && *V && (*V)->Type == EJson::Number ? (*V)->AsNumber() : 1.e20;
		return FMath::Abs(Number) <= 9007199254740991. && static_cast<double>(static_cast<int64>(Number)) == Number ? static_cast<int64>(Number) : Default;
	}
	inline int64 Quick(const FRow& Row, const FString& Name, int64 Default = 0) { return Quick(Row.Values.Find(*Name), Default); }
	inline bool QuickIs(const FRow& Row, const FString& Name, const TCHAR* Text)
	{
		static thread_local FString Buffer;
		const FValue* V = Row.Values.Find(*Name);
		return V && *V && (*V)->Type == EJson::String && (*V)->TryGetString(Buffer) && Buffer.Equals(Text, ESearchCase::CaseSensitive);
	}

	/** The text of a list entry. Nothing for any other value, as a damaged row may hold. */
	inline FString TextOf(const FValue& V) { return V && V->Type == EJson::String ? V->AsString() : FString(); }

	/** The state of a ticket, a job or a scene that nothing can change any more. */
	bool IsOver(const FString& State);
	/** The number of the ticket that came last. */
	int64 LastTicket(const FRow& Root);
	/** Move an ended record out of the live rows and drop what only an open one needs. */
	void Close(FContext& C, const TCHAR* Family, const FString& Key, std::initializer_list<const TCHAR*> Drop = {});
	/** Drop one ended record with everything that only it needed. The name is "family|key". */
	void Forget(FContext& C, const FString& Name);
	/** Some names are free again, because their records are forgotten or have other names now. */
	void FreeNames(FContext& C, int64 Count = 1);
	/** Mark a new thing. If its name has been used before, neither the events nor the luck of that one come back with it. */
	void BeBorn(FContext& C, FRow& Row);
	/** Which one this is of all that ever had the name. */
	inline FString RunOf(const FRow& Row, const TCHAR* Field = TEXT("generation"))
	{
		const int64 Number = Int(Row, TEXT("born"));
		return LexToString(Int(Row, Field)) + (Number ? TEXT(".") + LexToString(Number) : FString());
	}
	/** A live record, or an ended one that is still known. */
	const FRow* Known(const FRow& Root, const TCHAR* Family, const FString& Key);
	/** Base_7 or, if something else has that name, the next free one after it. */
	FString NextName(const FRow& Root, const TCHAR* Family, const FString& Base, int64 Number);
	/** A copy for an answer. Steps of an author may have removed the record that they belong to. */
	TSharedRef<FRow> CopyOf(const FRow& Root, const TCHAR* Family, const FString& Key);
	/** The first page with answers of a stream. A stream never has more pages than this looks back. */
	inline int64 FirstPage(const FRow& Stream) { return FMath::Max(Int(Stream, TEXT("first_page")), Int(Stream, TEXT("last_page"), -1) - 129); }
	/** Names a job, ticket or other record whose ended row somebody still needs. */
	void Needed(const FRow& Root, TSet<FString>& Out);

	/** Capacity, leases and the last fence, in the form that Allocation reads and writes. */
	const FRow& BankOf(const FRow& Root);
	FRow& Bank(FContext& C);
	FRow& EditPlace(FContext& C, const FString& Resource);

	/** Another agent holds this post at this tick, and until when. */
	bool PostTaken(const FRow& Root, const FString& Post, const FString& Agent, int64 Tick, int64* Until = nullptr);
	void LeavePost(FContext& C, const FString& Agent);
	void TakePost(FContext& C, const FString& Agent, const FString& Post, int64 Until);

	/** One person does one thing at a time in each lane. Everything that moves the person uses the lane "body". */
	inline const TCHAR* BodyLane = TEXT("body");
	FString CommittedTo(const FRow& Root, const FString& Member, const FString& Lane = BodyLane);
	void Commit(FContext& C, const FString& Member, const FString& Lane, const FString& To);
	void Uncommit(FContext& C, const FString& Member, const FString& Lane, const FString& From);
	/** Why this person cannot begin something else at this tick. Nothing when free. */
	FString Occupied(const FRow& Root, const FString& Member, int64 Tick);
	/** When an agent can go: not while it owes or holds something, at the end of what its schedule has it do, or now. */
	enum class ERelease : uint8 { Never, Later, Now };
	ERelease ReleaseOf(const FRow& Root, const FRow& Worker, const TSet<FString>& Holders, int64 Now);
	/** Everybody who holds a place or waits for one. */
	TSet<FString> TicketHolders(const FRow& Root);

	/** A row that could not settle its due work steps aside, tries again later and in the end waits for the host. */
	void Stall(FContext& C, const TCHAR* Kind, const FString& Id, FRow& Row, const FString& Reason);
	/** The clock of the host while a page works at an earlier logical tick. */
	int64 Present(const FContext& C);
	/** Another feature has to settle its due work before this row can go on. That is no refusal of the row, so nothing is
	 * counted and it keeps its turn. Answers true when the way is still blocked at the next turn. Then the others may pass,
	 * each time a little longer. */
	bool StepAside(FContext& C, FRow& Row, const TCHAR* Field, const FString& Reason);
	void Recover(FRow& Row);
	inline bool IsHeld(const FRow& Row) { return Bool(Row, TEXT("held")); }
	/** The due tick of a row, moved back while it steps aside. */
	inline int64 NotBefore(const FRow& Row, int64 At) { return FMath::Max(At, Int(Row, TEXT("retry_at"), At)); }
	/** One plan reports 256 events at most. Begin another piece of work only while its own ones surely fit. */
	inline bool HasRoom(const FContext& C) { return C.Events.Num() <= 192; }

	/** One occasion of chance, named by the thing and its ordinal. It draws the same numbers in every call, page and
	 * retry, and others than any second occasion. So nobody gains from being refused, and a crowd has many fates. */
	struct FOccasion
	{
		FOccasion(FContext& C, const FString& Name) : Request(C.Request, Name), Slot(C.Slot, 1u) {}
	private:
		TGuardValue<FString> Request;
		TGuardValue<uint32> Slot;
	};
	/** Work that was described earlier belongs to whoever has brought it. It runs under that name and with the rights that
	 * this person had then, no matter whose answer or which alarm sets it off. */
	struct FAuthor
	{
		FAuthor(FContext& C, const FString& Issuer, bool bGuest = false) : Origin(C.Issuer, Issuer.IsEmpty() ? C.Issuer : Issuer), Restriction(C.bResolvedIntent, bGuest) {}
	private:
		TGuardValue<FString> Origin;
		TGuardValue<bool> Restriction;
	};
	/** One of several questions or lists of steps within the present occasion. */
	inline FString PartOf(const FContext& C, const FString& Part) { return C.Request + TEXT("|") + Part; }

	enum class EPass : uint8 { No, Yes, Unknown };
	/** Ask one condition of a row. A text such as "@agent" stands for whoever it is about. Part tells it from the other
	 * questions of the same occasion. A question that cannot be answered says nothing about the other rows. */
	EPass Test(FContext& C, const FRow& Spec, const TCHAR* Field, const FRow& Names, const FString& Part);
	/** Run authored steps as their author. A text such as "@ticket" stands for the value of that name. Without a Part they
	 * belong to the plan of the caller, who has just written them. */
	bool Authored(FContext& C, const TArray<FValue>& Steps, const FString& Author, const FRow& Names = FRow(), const FString& Part = {});
	/** Steps without those that name somebody who never was there. */
	TArray<FValue> Without(const TArray<FValue>& Steps, const FString& Name);

	/** Report something that has happened: its own ID, so nobody counts it twice, and the layout of its fields. */
	void Report(FContext& C, const TCHAR* Name, const TSharedRef<FRow>& Event, const FString& Occurrence);

	/** Nothing that an agent would have to leave for something new. */
	inline bool IsIdle(const FString& Duty) { return Duty == TEXT("idle") || Duty == TEXT("waiting") || Duty == TEXT("arrived"); }
	/** An agent begins something else. What only belonged to the last activity goes. */
	inline void LeaveActivity(FRow& Worker) { for (const TCHAR* Field : {TEXT("selected_priority"), TEXT("ends_at"), TEXT("arrives"), TEXT("by_day")}) Worker.RemoveField(Field); }
	/** Report the activity of one agent: who, what, where, since when and until when. */
	void Announce(FContext& C, const FRow& Worker, const FString& Source = {});
	/** The row of an agent without its random seed. */
	TSharedRef<FRow> WorkerView(const FRow& Worker, bool bWhole = true);
	/** A short name for a long text, to recognize the same request later. */
	FString Digest(const FString& Text);
}
