// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGValidation.h"
#include "ESGWorld.h"
#include "EFLog.h"

/** What the source files of this module share. Docs/EffectsHost.md describes the saved rows. */
namespace ESGEffects
{
using namespace ESG;
using FRow = TSharedRef<FJsonObject>;
using FList = TArray<TSharedPtr<FJsonValue>>;
static constexpr int64 LastMillisecond = 9007199254740991LL;
/** Layout of the saved rows. An older one is converted before its first use. */
static constexpr int64 CurrentLayout = 3;

// One wake reads thousands of fields, and nearly every name is a literal. These find it without making a text of it.
using ESG::Obj;
using ESG::Arr;
using ESG::Str;
using ESG::Num;
using ESG::Int;
using ESG::Bool;
inline const FJsonValue* Typed(const FJsonObject& O, const TCHAR* Key, EJson Type)
{
	const FStringView Name(Key);
	const auto* Slot = O.Values.FindByHash(GetTypeHash(Name),Name);
	return Slot && Slot->IsValid() && (*Slot)->Type == Type ? Slot->Get() : nullptr;
}
inline const FJsonObject* Obj(const FJsonObject& O, const TCHAR* Key)
{
	const auto* V = Typed(O,Key,EJson::Object);
	return V ? V->AsObject().Get() : nullptr;
}
inline const FList& Arr(const FJsonObject& O, const TCHAR* Key)
{
	static const FList Empty;
	const auto* V = Typed(O,Key,EJson::Array);
	return V ? V->AsArray() : Empty;
}
inline FString Str(const FJsonObject& O, const TCHAR* Key, const FString& Default = FString())
{
	const auto* V = Typed(O,Key,EJson::String);
	return V ? V->AsString() : Default;
}
inline double Num(const FJsonObject& O, const TCHAR* Key, double Default = 0)
{
	const auto* V = Typed(O,Key,EJson::Number);
	const double X = V ? V->AsNumber() : Default;
	return FMath::IsFinite(X) ? X : Default;
}
inline int64 Int(const FJsonObject& O, const TCHAR* Key, int64 Default = 0)
{
	const double X = Num(O,Key,1.e20);
	return FMath::Abs(X) <= double(LastMillisecond) && double(int64(X)) == X ? int64(X) : Default;
}
inline bool Bool(const FJsonObject& O, const TCHAR* Key, bool Default = false)
{
	const auto* V = Typed(O,Key,EJson::Boolean);
	return V ? V->AsBool() : Default;
}

bool Listed(const TCHAR* Words, const FString& Word);
bool Has(const FList& Names, const FString& Name);
/** True when the field is absent or one of the words. */
bool Choice(const FJsonObject& D, const FString& Key, const TCHAR* Words);
/** A literal time in milliseconds. Zero when it is absent, -1 when it is no valid literal. */
int64 Millis(const FJsonObject& D, const TCHAR* Seconds, const TCHAR* Ms);
FString Lifetime(const FJsonObject& D);
/** A program as members use it: only authored fields, one spelling for each, a place for every draw and capture. */
FRow Program(const FJsonObject& D);
/** Check a definition. Field receives the place of the first problem. A stored program may hold fields that a
 * former release accepted, so only what could break its settlement is refused there. */
bool CheckProgram(FESGContext& C, const FJsonObject& D, bool bStored = false);
bool CheckCondition(const FJsonObject& Q, FString& Field);
/** The price of an action and the effects that it applies. */
bool CheckActivity(FESGContext& C, const FJsonObject& A);
bool CheckAmount(const FJsonObject& Holder, const FString& Key, FString& Field);
bool CheckRange(const FJsonObject& E);
bool CurveValue(const FJsonObject& E, double At, double& Out);
/** The policy of a stack group, or null for independent applications. */
const FJsonObject* StackingOf(const FJsonObject& D);
bool SharesClock(const FJsonObject* Policy);
bool NeedsSeed(const FJsonObject& Node);
bool OtherRoles(const FJsonObject& A);
FString RoleID(const FJsonObject& M, const FString& Role);
/** Is an amount or a condition read again while the effect runs? */
bool IsLiving(const FJsonObject& D);
/** Capacity of a plan, not a fault of the work. */
bool IsCapacity(const FString& Reason);
/** Native code of the project. ESGEffectFunctions.cpp */
bool HasFunction(const FString& Name, int32 Version);
bool GivesOutput(const FString& Name, int32 Version, const FString& Out);
bool CallFunction(const FString& Name, int32 Version, const FJsonObject& With, const FJsonObject& Settings, const FString& Out, double& Value);
/** Empty, or the place of the first mistake in the components of a definition. */
FString CheckComponents(const FJsonObject& D);
/** 0 when the saved state of every component has the present version, 1 when it can be brought there, -1 when not. */
int32 ComponentAge(const FJsonObject& M);
/** A guest's plan or a question about somebody else's secrets. */
inline bool IsRestricted(const FESGContext& C) { return C.bResolvedIntent || C.VisibleQuestions; }

/** Copy fields of a row into an answer. A damaged row may hold anything, and an answer keeps the types that it declares. */
void Quote(FJsonObject& Answer, const FJsonObject& Row, std::initializer_list<const TCHAR*> Words, std::initializer_list<const TCHAR*> Numbers);

/** Why a number is missing. A tick waits for an input that can still come and skips one that never will. */
enum class ELack : uint8 { None, Waits, Never };
/** Expired and Removed are what they say. Retired ends with its owner. Moved goes on in another world or was replaced by
 * the state that came back from there, so nothing reacts to it. */
enum class EEnd : uint8 { Expired, Removed, Retired, Moved };

/** The occurrence that is being settled. Its reactions share one allowance. */
struct FCause
{
	FString Root;
	int64 Depth = 0;
};

/** One change that reaches an owner, with the identity that filters and reactions see. */
struct FBlow
{
	/** Fields of the attacking member or of a direct hit. */
	const FJsonObject* Subject = nullptr;
	/** Unique for this blow, so a random guard rolls again for the next one. */
	FString Key;
	FCause Cause;
	int32 Index = 0;
	/** Due work: a refusing guard cancels the hit and not the plan. */
	bool bScheduled = false;
	bool bProgram = false;
};

/** What work takes of a page: events, and about how many steps the database needs for its rows. */
struct FSize
{
	int32 Events = 0, Steps = 0;
	bool Fits(const FSize& Room) const { return Events <= Room.Events && Steps <= Room.Steps; }
};

struct FAdmission
{
	/** Queue row, launch or saved member that supplies chain, depth, program, captures and bound generations. */
	const FJsonObject* Origin = nullptr;
	const FJsonObject* Activation = nullptr;
	/** Restores a running effect: no admission rules, no hits, saved times. */
	bool bRestoring = false;
	bool bChild = false;
	/** The child waited in the queue, so its chain counts it already. */
	bool bQueued = false;
};

/** What the row of an owner says about time: its next work on the world clock, when it asks again for a missing input,
 * whether it waits for one, and whether a calendar has work for it. */
struct FTimes
{
	int64 Due = MAX_int64, Asks = MAX_int64;
	bool bWaits = false, bClocks = false;
};
/** Go through the owners of a world. Rows that no plan has touched since the last time are not read again. */
void EachTimes(const FJsonObject& Owners, TFunctionRef<void(const FString&,const FJsonObject&,const FTimes&)> Body);
/** The same for everybody whom a running effect reads and who has changed since it was asked. */
void EachUnseen(const FJsonObject* Attributes, const FJsonObject& Watches, TFunctionRef<void(const FString&)> Body);
/** Let go of the rows that these two remember. */
void ForgetRows();

/** One settlement on the rows of a scope. Reading copies nothing, the first change of a row in a plan does.
 * Do not keep a reference to a row over C.Attempt or a function that may use it. */
struct FEffects
{
	FESGContext& C;
	explicit FEffects(FESGContext& Context) : C(Context), bBegins(Rows().Values.IsEmpty()) {}
	/** Nothing was written down before. */
	const bool bBegins;

	// Rows. ESGEffectState.cpp
	const FJsonObject& Rows() const;
	const FJsonObject* Family(const FString& Name) const;
	const FJsonObject* Family(const TCHAR* Name) const { return Obj(Rows(),Name); }
	const FJsonObject* Find(const FString& Name, const FString& Key) const;
	const FJsonObject* Find(const TCHAR* Name, const FString& Key) const { const auto* Table_ = Family(Name); return Table_ ? Obj(*Table_,Key) : nullptr; }
	const FJsonObject* Member(const FString& Handle) const { return Find(TEXT("live"),Handle); }
	/** Keeps the row alive while the scope changes. */
	TSharedPtr<FJsonObject> Hold(const FString& Handle) const;
	FJsonObject& Head() { return C.State(TEXT("effects")); }
	FJsonObject& Table(const FString& Name) { ++Edits; return Ensure(Head(),Name); }
	FJsonObject& Edit(const FString& Handle);
	void Erase(const FString& Name, const FString& Key);
	const FJsonObject* Target(const FString& Owner) const;
	int64 GenerationOf(const FString& Owner) const;
	const FJsonObject& ProgramOf(const FJsonObject& M) const;
	const FJsonObject* Definition(const FString& Name) const { return Find(TEXT("catalog"),Name); }
	bool Away(const FString& Owner) const;
	/** Away, or with attributes that nobody can read. Nothing reaches such an owner. */
	bool IsOut(const FString& Owner) const;
	/** Does the world have this calendar? Without a name it is the clock of the world. */
	bool KnowsClock(const FString& Clock) const;
	/** A question about an application. It draws nothing, and an unknown number only leaves its own entry out. */
	bool IsPreview() const { return Bool(Rows(),TEXT("previewing")); }
	/** World time, or the present tick of the calendar that the effect uses. */
	int64 Time(const FString& Clock) const;
	int64 Time(const FJsonObject& M) const { return Time(Str(M,TEXT("clock"))); }

	/** Do the rows have the layout of a former release? */
	bool IsFormer() const;
	/** So few of them that one command can convert all? */
	bool IsSmall() const;
	/** Every command calls it first. A small world of a former release gets the present layout at once. False when it is a
	 * large one, which goes page by page with the opening or the alarm. */
	bool Convert();
	/** Convert as many rows. False while some are left. Commands wait until all of them are done. */
	bool ConvertPage(int64& Budget);
	/** One of them. Doing it twice changes nothing more. False when the row was in order. */
	bool ConvertRow(const FString& Name, const FString& Key);
	/** How many of them a wake with this limit takes. */
	static int64 FormerRows(int64 Limit);
	/** Members on one owner, or in one group, in the order of their admission. Each of them exists, whatever the index
	 * says. */
	TArray<FString> Ordered(const FString& Owner) const;
	/** Members that an actor supplied to somebody else. */
	TArray<FString> Sent(const FString& Actor) const;
	TArray<FString> InGroup(const FString& Group) const;
	TArray<FString> Everybody() const;
	/** Put a new member into the indexes, or take it out before its row leaves. */
	void Enlist(const FString& Handle);
	void Delist(const FString& Handle);
	/** Whose changes this member has to notice. Take it out before a hold reason changes that. */
	void Watch(const FString& Handle, bool bOn);
	void SaveGroup(const FString& Group);
	/** Owners that an effect reads while it runs, with the attributes that it reads of them, and owners that it reads when
	 * it strikes. The name * stands for whatever changes on an owner. */
	void Reads(const FJsonObject& M, TMap<FString,TSet<FString>>& Living, TSet<FString>& Striking) const;
	/** Has something changed on a watched owner since the conditions that read it were asked? */
	bool IsUnseen(const FString& Owner, const FJsonObject& Watch) const;
	/** Note that they were asked. */
	void MarkSeen(const FString& Owner);
	/** Bring the saved deadlines of the owners up to date whose members have moved. */
	void Reckon();
	/** The same, and then the earliest deadline of the world. Every change ends with it. */
	void Index();
	/** The number after the highest one that was given. A counter that has fallen behind never overwrites a row. */
	int64 Following(const TCHAR* Counter) const;
	/** Can the row of a member or of a waiting child be used? An index can be built again, these rows cannot. */
	bool IsSound(const FString& Name, const FString& Key) const;
	/** Compare the indexes with the members, and rebuild them from there. The rows that were wrong go to Wrong. Without
	 * that list a row of a member or job that nobody can read is refused, with it such a row is left alone. */
	bool Verify(bool bRepair, bool& bChanged, TArray<FString>* Wrong = nullptr);
	/** Somebody had effects, labels or rests before attributes. They belong to the new life from now on. */
	bool Adopt(const FString& Owner);
	/** Lay down what waits for an owner, as much as this page holds. ESGEffectPortable.cpp */
	bool Unload(const FString& Owner);
	/** Has something changed on the owner since the last try, so that it is worth another one? */
	bool CanUnload(const FString& Owner) const;
	/** Do both for everybody who has got attributes in this plan. */
	bool Welcome();
	/** Rows were lost behind the back of this module: repair whatever follows from them. */
	void Mend();
	/** What Mend has repaired here. */
	TArray<FString> Mended;
	/** Owners that wait for an input, with all that read them. */
	TSet<FString> Parked() const;
	/** Earliest work that can run, on the world clock. */
	int64 NextDue(const TSet<FString>& Waiting) const;

	// Values and conditions. ESGEffectValues.cpp
	bool IsOn(const FJsonObject& M) const { return !M.HasField(TEXT("paused_at")) && !M.HasField(TEXT("inhibited")); }
	/** Is one part of a member at work: values, labels, ticks or guards. */
	bool Works(const FJsonObject& M, const TCHAR* Part) const;
	bool Strikes(const FJsonObject& M) const;
	int32 LabelCount(const FString& Owner, const FString& Label) const;
	bool Labelled(const FString& Owner, const FString& Label) const { return LabelCount(Owner,Label) > 0; }
	TArray<FString> LabelsOf(const FString& Owner) const;
	/** 1 yes, 0 no, -1 unknown. */
	int32 Match(const FJsonObject& Q, const FJsonObject& M, int32 Depth = 0);
	int64 Bound(const FJsonObject& M, const FString& Role) const;
	/** Is the owner in a role still the one that this member met? */
	bool Meets(const FJsonObject& M, const FString& Role) const;
	ELack Lack = ELack::None;
	FString LackOf;
	/** Draws and hits of the admission itself, apart from those of the clock. */
	bool bImmediate = false;
	bool Number(const FJsonObject& Holder, const FString& Field, const FJsonObject& M, double& Value, int32 Depth = 0);
	bool Amount(const FJsonObject& E, const FJsonObject& M, double& Value, int32 Depth = 0);
	/** Seconds or milliseconds of a program, computed for one member. */
	bool Span(const FJsonObject& D, const TCHAR* Seconds, const TCHAR* Ms, const FJsonObject& M, int64& Out);
	/** Take every value that a program reads only once. A launch leaves those of its target for the impact. */
	bool Pin(FJsonObject& M, bool bLaunch = false);
	/** What the rolls of a member depend on. */
	FString Luck(const FJsonObject& M) const;
	/** Ask everything again that reads the same owners as this member. */
	void AskAgain(const FJsonObject& M);
	/** Fill Entries for one list of a program. False when an input is still missing. */
	bool Capture(const FJsonObject& M, const TCHAR* Field, FList& Entries, bool bAll = false);
	bool Ticket(const FJsonObject& Step, const FJsonObject& D, const FJsonObject& M, bool bTick, FJsonObject& Out);
	bool BindCalculations(const FJsonObject& Step, const FJsonObject& D, FJsonObject& M, bool bTick);
	bool Contribute(const FString& Handle, bool bEnabled);
	/** Elect the members that count in a group and write what they contribute. */
	bool Sync(const FString& Group);
	/** Ask the conditions and living amounts again that may see a changed owner. What this plan cannot hold is owed: the
	 * table dirty names the owners, and the next wake goes on. */
	bool Reconcile();

	// Hits, reactions and cues. ESGEffectHits.cpp
	bool Strike(const FJsonObject& Entry, const FBlow& Blow);
	/** The hits of one execution. Changes receives the settled change of each attribute. */
	bool Execute(const FJsonObject& M, const FList& Entries, bool bScheduled);
	bool ShowNumber(const FJsonObject& Values, const FString& Key, const FJsonObject& M, const FJsonObject* Changes, double& Value);
	bool ShowValue(const FJsonObject& Show, const FJsonObject& M, const FJsonObject* Changes, double& Strength, FJsonObject& Extras);
	void Cue(const FString& Moment, const FJsonObject& M, const FJsonObject* Changes = nullptr, bool bWorked = false);
	bool Trigger(const FString& Moment, const FJsonObject& M);
	bool GroupEdge(const FJsonObject& M, const FString& Moment) const;
	/** Tell the components about a moment. Without one they only adopt the present version. */
	void Components(const FString& Moment, const FString& Handle, const FJsonObject* Changes = nullptr);
	/** Count one more descendant. False when the chain has reached its limit. */
	bool Descend(const FString& Root, int64 Depth, bool bOpen);
	void Close(const FString& Root);
	int64 DepthLimit() const { return Int(Rows(),TEXT("depth_limit"),16); }
	int64 ChainLimit() const { return Int(Rows(),TEXT("chain_limit"),64); }
	FCause ChainOf(const FJsonObject& M) const;
	/** Root of what a command causes directly. */
	FCause Occasion() const;
	FCause Cause;
	/** The owner that is leaving for good. Nothing can reach it any more. */
	FString Retiring;

	// Time. ESGEffectClock.cpp
	bool End(const FString& Handle, int64 Due, EEnd How, const FString& Why = {});
	bool Expire(const FString& Handle, int64 Due);
	bool Pause(const FString& Handle, const FString& Reason, bool bStop, bool bTicks, const FString& Resume, bool bScheduled);
	/** Freeze everything on an owner whose attributes cannot be read. It goes on by itself when they can. */
	bool Shelve(const FString& Owner, bool& bChanged);
	/** Let a member wait for an input since At, or release it with a negative time. */
	void Block(const FString& Handle, int64 At);
	/** Its ending was refused. Set it aside and try again later. */
	void Stick(const FString& Handle, const FString& Reason, EEnd How = EEnd::Expired, const FString& Why = {});
	/** A member that cannot go on now rests for a while. After three times only the host lets it go on. */
	bool Rest(const FString& Handle);
	/** C.Attempt that also forgets what this settlement noted meanwhile. */
	bool Try(TFunctionRef<bool()> Body, FString& Refusal);
	bool Control(const FJsonObject& Step);
	/** Settle due work in the order of its time, at most Limit turns. For a wake a small limit also makes the page small. */
	bool Advance(int32 Limit, bool bAdmission = false, bool bWake = false);
	/** Go on with what earlier plans have left over: chores, and conditions that are owed. */
	bool Resume(bool bAlone = false);

	// Pages. ESGEffectPages.cpp
	/** Members that one command has chosen, as a row: do, owner, generation, handles. do is remove, death, retire, move,
	 * stop or keep. Each member is a piece of its own. */
	FRow Chore(const TCHAR* What, const FString& Owner, const TArray<FString>& Handles) const;
	/** Do as much of it as this plan holds. The wakes after it do the rest, and handles stays in the row. */
	bool Do(const FRow& Chore);
	/** Run one piece of due work. When Careful is set a refusal undoes only this piece and is told to Refused. Stop says
	 * that it needs another page. What does not even fit into a page of its own is refused as too_large. */
	bool Piece(bool bCareful, bool& bStop, TFunctionRef<bool()> Body, TFunctionRef<void(const FString&)> Refused);
	/** What this page can still take, and what an empty one can. */
	FSize Room();
	FSize PageSize() const;
	static FSize CostOf(int32 Events, int32 Records, int32 Drops, int32 People, int32 Values, int32 Sources);
	bool IsFull();
	/** The page is full, and something was done on it. So the next one has more room for whatever is left. */
	bool Yields();
	bool HasRows(const TCHAR* Name) const;
	/** Did this plan find a table empty? Its later steps do not wait for what its earlier ones have left over. */
	bool IsOwn(const TCHAR* Name) const;
	/** Refuse a command, because something else has to be settled first. */
	bool Wait();
	/** Due work comes before a command. */
	bool Barrier(const FJsonObject* Admission = nullptr, const FJsonObject* Action = nullptr);
	bool ParkedRole(const FJsonObject& Step, const TSet<FString>& Waiting) const;
	/** Apply a queued child, or note why it could not be applied. */
	bool Deliver(const FString& Child, bool bByHand);
	bool RunInstant(FJsonObject& Instant, bool bCareful, bool& bStop);
	/** Work is left for another page. */
	bool bMore = false;
	/** Children stay in the queue, because the host handles one of them now. */
	bool bNoChildren = false;
	/** The last admission put a child into the world that carries its chain on. */
	bool bJoined = false;

	// Admission. ESGEffects.cpp
	bool Admit(const FJsonObject& M);
	bool Cleanse(const FJsonObject& M);
	bool Apply(const FJsonObject& A, const FAdmission& How);
	void Report(const FJsonObject& M);
	void Event(const TCHAR* Type, const FJsonObject& M, int64 Due, const FString& Why = {}, const FList& Path = {});
	/** The provider that supplies an application. It is part of the key of a group by source. */
	FString Provider() const { return Supplier.IsEmpty() ? C.Caller : Supplier; }
	FString Supplier;

	/** Changes that this settlement has sent to Attributes. Each one is a call of the plan. */
	int32 Written() const { return Calls; }
	/** Owners whose deadlines moved, and owners whose state others may have to look at again. */
	TSet<FString> Moved, Dirty;
	/** An index has named a member that does not exist. */
	mutable bool bTorn = false;
	/** Handles that the row of an owner names, without those whose member is gone. */
	TArray<FString> Named(const FString& Owner, const TCHAR* Part, bool bOwn) const;
	/** Set the earliest deadline of the world and of each calendar. */
	void Appoint();
	/** Number of members and index rows. A row that disappears between two commands changes it. */
	int64 Tally() const;
	bool bQueueMoved = false;

private:
	bool Evaluate(const TArray<FString>& Groups);
	bool Visit(const FString& Group);
	/** Ask the conditions of one member. Leaves says that it has to end. */
	bool Ask(const FString& Handle, bool& bLeaves);
	bool Tick(const FString& Clock, int64 Through, int32& Turns, int32 Limit);
	FSize Estimate(const TSet<FString>& Owners, const FString& Clock, int64 At) const;
	TSet<FString> Component(const FString& Owner) const;
	bool Carry(FJsonObject& Chore);
	bool Leave(const FString& Owner, int64 Generation);
	int32 Weight() const;
	int32 Cost(int32 Limit);
	bool IsOver();
	/** What the rows of this plan have cost when they were compared the last time, and what has happened since. */
	struct FSpent { int32 Steps = 0, Edits = 0, Calls = 0, Events = 0; } Spent;
	/** Tables that were changed, counted each time. */
	int32 Edits = 0;
	/** The size of this page, in parts of 32. */
	int32 PageShare = 32;
	/** Settle every piece in an attempt of its own, because one of them was refused before. */
	bool bIsolate = false;
	/** Due work is settled now. No refusal may stop it. */
	bool bClock = false;
	/** Logical ticks of calendars while their work is settled. */
	TMap<FString,int64> Ticks;
	/** Children that joined this plan, by the root of their chain. */
	TMap<FString,int32> Together;
	int32 Blows = 0;
	int32 Calls = 0;
	/** Settled pieces and members that began to wait. A moment that only finds somebody without an input is no work. */
	int32 Pieces = 0, Halts = 0;
	/** Something of this page is settled. The page is its own plan. The page belongs to a command. */
	bool bProgress = false, bFresh = false, bAdmitting = false;
	/** Owners with work before the end of the present page. */
	TMap<FString,int64> Agenda;
	FString AgendaClock;
	int64 AgendaEnd = 0, Earliest = MAX_int64;
	bool bAgenda = false;
	/** The owner of the earliest saved deadline has moved. */
	bool bHolder = false;
};

/** Rows for a question, as long as this lives. A question never writes a world of a former release anew. It reads a copy
 * that has the present layout. */
struct FReading
{
	explicit FReading(FESGContext& Context);
	~FReading();
	FReading(const FReading&) = delete;
	FReading& operator=(const FReading&) = delete;
private:
	FESGContext& C;
	TSharedRef<FJsonObject> Saved;
	bool bCopy = false;
};

/** Set the next tick of a member that goes on: now, or after one whole period. */
void Beat(FJsonObject& M, int64 Now, bool bAtOnce);
/** Full length of a member. */
int64 LengthOf(const FEffects& E, const FJsonObject& M);
/** Earliest due work in committed rows, or -1. Work whose beginning nobody has noted is due since zero, so the
 * alarm sees whether a wake got it done. */
int64 NextWake(const FJsonObject& Root, int64 Now);
/** Ask effects again whose owners another feature has changed in this plan. */
bool FollowChanges(FESGContext& C);
/** An owner and the name of one of its attributes, or of an effect. */
using FPlace = TPair<FString,FString>;
/** Contributions whose effect does not exist any more. */
TArray<FPlace> Orphans(const FEffects& E);
/** Take one of them back. Only this module may do so for the entries of its own name. */
bool Retract(const FEffects& E, const FPlace& Orphan);
/** Add the attributes that follow another one: by a cap, by a formula, or by a formula of somebody who is linked to
 * its owner. */
void AddFollowers(const FJsonObject& Owners, const FPlace& Place, TArray<FPlace>& Out);
/** Does a running effect read a pool of this owner, or a number that follows from one? Safe on any thread. */
bool Concerns(const FJsonObject& Root, const FString& Owner);
/** What an owner takes along: running effects with their remaining times, and rests. With Declared only effects whose
 * definition says that they travel. Home says that this is the world of the owner, so the people whom the effects follow
 * are known again after the return. */
FRow Packet(FEffects& E, const FString& Owner, const FJsonObject* Query, bool bDeclared, bool bHome, FList* Left = nullptr);
/** Let characters carry their effects between worlds. ESGEffectPortable.cpp */
void RegisterPortableEffects();
/** Hold or release everything on one owner, because the owner went away or came back. */
bool MarkAway(FEffects& E, const FString& Owner, bool bAway);
/** The status of an action for its owner: ready, or the reason why not. */
FString AskUse(FESGContext& C, const FJsonObject& A, FJsonObject* Explanation);

/** Operations of the other source files, registered in ESGEffects.cpp. */
#define ESG_EFFECT_OPERATION(Name) bool Name(FESGContext& C, const FJsonObject& A)
ESG_EFFECT_OPERATION(Define);
ESG_EFFECT_OPERATION(DefineUse);
ESG_EFFECT_OPERATION(Limits);
ESG_EFFECT_OPERATION(AdvanceDue);
ESG_EFFECT_OPERATION(Alarm);
ESG_EFFECT_OPERATION(Calculation);
ESG_EFFECT_OPERATION(CaptureReply);
ESG_EFFECT_OPERATION(Schedule);
ESG_EFFECT_OPERATION(Child);
ESG_EFFECT_OPERATION(Recovery);
ESG_EFFECT_OPERATION(Migrate);
ESG_EFFECT_OPERATION(Rename);
ESG_EFFECT_OPERATION(Export);
ESG_EFFECT_OPERATION(Arrive);
ESG_EFFECT_OPERATION(Label);
ESG_EFFECT_OPERATION(Grants);
ESG_EFFECT_OPERATION(Cues);
ESG_EFFECT_OPERATION(Look);
ESG_EFFECT_OPERATION(View);
ESG_EFFECT_OPERATION(Info);
ESG_EFFECT_OPERATION(Levels);
#undef ESG_EFFECT_OPERATION

/** Put a member back that left the world with its clock: after a suspension, or with its owner from another world. */
bool Return(FEffects& E, const FRow& M, int64 Since);
/** Write new values of a running effect. The ones that it read at its start stay as they are. */
bool AmendMember(FEffects& E, const FString& Handle, const FJsonObject& A);
/** Serve one page of a set of grants. False when more is left. */
bool ServeSet(FEffects& E, const FString& Key, int32& Budget);
/** Somebody is back. Lists that could not reach them try again. */
void ServeAgain(FEffects& E, const FString& Owner);
/** May this viewer know about a member? Host answers and unmarked effects are not restricted. */
bool Discloses(const FEffects& E, const FJsonObject& M, const FString& Viewer);
}
