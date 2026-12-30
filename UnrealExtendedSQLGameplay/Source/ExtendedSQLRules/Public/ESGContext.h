// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

namespace ESG { struct FWorkerDispatch; struct FNoteIndex; }

// UE 5.9 stores shared JSON keys. Keep the gameplay IDs owned by the caller.
namespace ESG
{
	inline void JsonKeys(const decltype(FJsonObject::Values)& Fields, TArray<FString>& Names)
	{
		Names.Reset(Fields.Num());
		for (const auto& Field : Fields) Names.Emplace(*Field.Key);
	}
}

/** Every message of the gameplay plugin. */
EXTENDEDSQLRULES_API DECLARE_LOG_CATEGORY_EXTERN(LogExtendedSQLGameplay, Log, All);

/** One isolated host plan. Handlers are synchronous, deterministic, and cannot retain this context. */
struct EXTENDEDSQLRULES_API FESGContext
{
	using FHandler = bool (*)(FESGContext&, const FJsonObject&);
	FString Issuer, Scope, Request, Error, Caller, Module, Operation;
	/** A handler that refuses a definition may name the place in it, such as nodes.gate.options[2].when. The host
	 * receives it as FESGResult::Where. */
	FString Where;
	int32 FailedStep = 0, ActiveStep = 0;
	/** Only a trusted top-level page may commit a prefix of its independently atomic units. */
	const FJsonObject* Page = nullptr;
	/** Resolved intents can exercise an existing permission but cannot issue or change one. */
	bool bResolvedIntent = false;
	TWeakPtr<class FESQLSession> Authority;
	ESG::FWorkerDispatch* Worker = nullptr;
	ESG::FNoteIndex* NoteIndex = nullptr;
	bool bLiveQuestion = false;
	/** Bound only for database plans. Discarded with a rejected plan, rolled back for previews. */
	struct FESQLCommand* ExtraWrites = nullptr;
	/** Host diagnostics. When set, every operation adds an entry with its arguments, answer and refusal. */
	TArray<TSharedPtr<FJsonValue>>* Trace = nullptr;
	/** Exact answers requested by the host, fenced by the writer before settlement. */
	const FJsonObject* SqlAnswers = nullptr;
	FString CallingFeature = TEXT("rules");
	/** Host-authored observation policy. Null is a private authority evaluation. */
	const TArray<FString>* VisibleQuestions = nullptr;
	/** World milliseconds, also while a job of a calendar runs. */
	int64 Now = 0;
	/** The calendar that runs this work and its tick, empty for work on the world clock. Events carry both. */
	FString Clock;
	int64 Tick = 0;
	/** Place of the running action in its plan. A chance draws by it, so an untaken arm moves no other draw. */
	uint32 Slot = 2166136261u;
	/** How often triggers have caused each other before the running work, 0 for work that no trigger has caused. Its
	 * events carry the number, so a circle comes to an end. */
	int64 Chain = 0;
	/** The lowest such number of all work that this plan has settled, -1 before the first. What follows from the whole
	 * plan at its end gets it, so nobody is blamed for the circle of somebody else. */
	int64 LeastChain = -1;
	void Settled(int64 OwnChain) { LeastChain = LeastChain < 0 ? OwnChain : FMath::Min(LeastChain, OwnChain); }
	/** Fresh randomness of this request, for the secret of a scope. */
	uint64 Entropy = 0;
	bool bPreview = false;
	/** An operation of this plan has answered "duplicate": it was done under this key before and gave nothing now. Whoever
	 * runs the steps of an author can clear the mark before them and read it afterwards, however deep the step lies. */
	bool bRepeated = false;
	/** Rows and bytes that one scope may hold under the open profile. Without a database these are the shipped limits. */
	int32 RowLimit = 8192;
	int64 ByteLimit = 4 * 1024 * 1024;
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	/** The rows as this plan has found them, null outside of a plan. Read only. With them, work that follows from a change
	 * can settle what was due before the change, whatever Root holds by now. */
	const FJsonObject* Found = nullptr;
	TSharedRef<FJsonObject> Output = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Events;
	FJsonObject& State(const FString& Name);
	bool Fail(const FString& Reason);
	bool Run(const FString& Action, const FJsonObject& Args);
	/** Run one part of a plan on its own. A refusal undoes its rows, events, notes and writes, returns
	 * the reason and leaves the surrounding plan usable. Call State and Ensure again afterwards: rows
	 * obtained before the attempt belong to the earlier state. The step budget stays shared. */
	bool Attempt(TFunctionRef<bool()> Body, FString& Refusal);
	/** True while this plan has used hardly any of its calls and events. Work that finds no room then is too large for every
	 * plan and has to be put aside. Later it only means that this one is full, and the work waits for the next. */
	bool IsFresh() const { return Steps <= 16 && Events.Num() <= 16; }
	/** The reasons of a full plan. */
	static bool IsFull(const FString& Refusal) { return Refusal == TEXT("action_budget") || Refusal == TEXT("event_budget"); }
	/** Uniform in [0, 1). The same request and key give the same number after a retry or a reopen. So the key names the
	 * thing and its ordinal, such as "drop|chest_7|3", or two draws of one plan are equal. The scope adds a secret, so
	 * nobody who chooses request, activation or session IDs can search for a result.
	 * Previews use a stream of their own. Use it for every roll, or to seed a stream of a provider. */
	double Random(const FString& Key);
	/** The same, for a draw that belongs to a thing and not to a request: the content of a chest, the next hit of a wolf.
	 * Whoever asks and however often, a try that was refused draws the same again. So the key has to change with the
	 * thing: its run or generation and the ordinal of the draw, as in "chest_7|2|pick|0". */
	double RandomOf(const FString& Key);
	/** What every draw of this scope depends on. Rules makes it with the first plan that changes the scope, so it is there
	 * before the first draw, and a draw that was refused cannot make another one. Never show it to anybody. */
	int64 Secret();
	/** Add a field to the entry of the running operation. Does nothing without a trace. */
	void Remark(const FString& Field, const TSharedRef<FJsonValue>& Value);
	/** True if this provider is already executing higher in the synchronous call chain. */
	bool IsProviderReentry() const;
	void Emit(const FString& Event, const FJsonObject& Payload);
	/** Transfer a freshly built, unshared payload without a deep copy. */
	void EmitOwned(const FString& Event, TSharedRef<FJsonObject> Payload);
	/** Declare the arguments beside the handler, separated by spaces: "item:id to:id count:count=1 slot:int? op:add|set".
	 * A question mark or a default makes one optional. "..." admits further fields, as an event payload needs.
	 * Types: id ids text int count number bool object array steps condition any, or a choice of IDs.
	 * After ">" follow the fields of the answer in the same way: "item:id count:count > count:int left:int?".
	 * count is positive. A plan with an unknown name is refused before it starts, in untaken arms too, and a
	 * value of the wrong type is never replaced by a default. The tools read the same text for the build
	 * check, the operation index and the typed nodes.
	 * Begin with "ask" when a condition may use the operation as a question. It must then only read, and answer
	 * a guest (bResolvedIntent or VisibleQuestions) about nothing private. Write "live" instead when the
	 * answer can also change without a commit, for example with the clock.
	 * Add "view" to a question whose output may be shown to the player who asks. It returns all that this one
	 * viewer may see and nothing else, IDs and absolute world times instead of sentences and countdowns. A
	 * client may open it directly.
	 * "host" says that the plan of a guest can never use the operation. It is refused as host_only before the handler
	 * runs, and it cannot be left for later either, in a job for example, where the refusal would come too late. */
	static bool Register(const FString& Owner, const FString& Action, FHandler Handler, const TCHAR* Arguments = nullptr);
	static void Unregister(const FString& Owner);
	/** Every event that the operations of one feature emit, separated by spaces. An authored event cannot use
	 * such a name, so nothing passes for the report of a feature. The tools index the same text. If "subject" of an
	 * event is the ID of some content, name its kind behind a colon, as in "quest_done:quest". A renamed quest is
	 * then followed into the filters that wait for it. */
	static bool DeclareEvents(const FString& Owner, const TCHAR* Names);
	/** What an event is about, or how much of it there was: its field "subject" or "amount", or the one that its feature has
	 * declared for it, as in "item_gained=item*count". Null when it has none. */
	static TSharedPtr<FJsonValue> EventValue(const FJsonObject& Event, const FString& Field);
	/** Whose event it is. A feature names the owner: who has gained the item, on whom the effect has ended, also when somebody else has
	 * caused it. When that is a group it is an event of every member. An event of a project belongs to whoever did it. Empty when
	 * nobody did. */
	static TArray<FString> EventPeople(const FJsonObject& Root, const FJsonObject& Event);
	/** Fields of one feature that hold the ID of content under another name, as in "asset:item definition:mission". They
	 * count in its operations, its rows and its events. A field that is called like its content needs no entry. A renamed
	 * item is followed into both. "currency:fact|item" is for a field that can hold either: it means the item when no fact of
	 * this name is declared. */
	static bool DeclareNames(const FString& Owner, const TCHAR* Names);
	/** The kind of content that a field of this feature names by such an entry, or nothing. */
	static FString FieldKind(const FString& Owner, const FString& Field);
	/** The feature that declares an event, or nothing for an authored one. */
	static FString EventOwner(const FString& Event);
	/** The kind of content that the subject of a declared event names, or nothing. */
	static FString EventSubject(const FString& Event);
private:
	bool Execute(const FString& Action, const FJsonObject& Args);
	double Draw(std::initializer_list<FString> Names);
	static constexpr int32 MaxDepth = 16;
	FName CallPath[MaxDepth];
	int32 Depth = 0, Steps = 0, Traced = INDEX_NONE;
};

/** Strict reads leave the source untouched. */
namespace ESG
{
	EXTENDEDSQLRULES_API FString Str(const FJsonObject& O, const FString& Key, const FString& Default = {});
	EXTENDEDSQLRULES_API int64 Int(const FJsonObject& O, const FString& Key, int64 Default = 0);
	EXTENDEDSQLRULES_API double Num(const FJsonObject& O, const FString& Key, double Default = 0);
	EXTENDEDSQLRULES_API bool Bool(const FJsonObject& O, const FString& Key, bool Default = false);
	EXTENDEDSQLRULES_API const FJsonObject* Obj(const FJsonObject& O, const FString& Key);
	/** The row under a key for changes, created when it is missing. A row that a committed revision still
	 * uses is copied first. So never write through Pair.Value->AsObject() or a pointer from Obj. Inside
	 * a loop over a family call Ensure(Family, Pair.Key), which keeps the loop valid. */
	EXTENDEDSQLRULES_API FJsonObject& Ensure(FJsonObject& O, const FString& Key);
	/** A cheap private view of a scope for a trial. Changes to it through Ensure never reach the original. */
	EXTENDEDSQLRULES_API TSharedRef<FJsonObject> Share(const FJsonObject& Root);
	EXTENDEDSQLRULES_API const TArray<TSharedPtr<FJsonValue>>& Arr(const FJsonObject& O, const FString& Key);
	EXTENDEDSQLRULES_API TSharedRef<FJsonObject> Parse(const FString& Json);
	EXTENDEDSQLRULES_API FString Json(const FJsonObject& O);
	EXTENDEDSQLRULES_API TSharedRef<FJsonObject> Clone(const FJsonObject& O);
	/** An empty value stays one. FJsonValue::Duplicate of the engine makes a null pointer of it, also inside of lists. */
	EXTENDEDSQLRULES_API TSharedPtr<FJsonValue> Clone(const TSharedPtr<FJsonValue>& V);
	EXTENDEDSQLRULES_API bool Id(const FString& Key);
	/** Exact comparison of two values, texts by letter case too. The engine's own comparison ignores case. */
	EXTENDEDSQLRULES_API bool Same(const FJsonValue& Left, const FJsonValue& Right);

	/** Append a signed decimal to a reserved plan or event buffer without narrowing world clocks and revisions. */
	inline void AppendInteger(FString& Out, int64 Value)
	{
		if (Value >= MIN_int32 && Value <= MAX_int32) Out.AppendInt(static_cast<int32>(Value));
		else Out += LexToString(Value);
	}
}

namespace ESG
{
	/** Load only selected modules at startup. All registrations and plans run on the game thread. */
	EXTENDEDSQLRULES_API bool Enable(const FString& Name);
	/** Read the module manager without loading an optional feature. */
	EXTENDEDSQLRULES_API bool IsFeatureLoaded(const FString& Name);
	EXTENDEDSQLRULES_API FString OwnerOf(const FString& Action);
	/** True for an installed, versioned data action in this scope. Does not execute it or bind arguments. */
	EXTENDEDSQLRULES_API bool HasDefinedAction(const FESGContext& Context, const FJsonObject& Call);
	EXTENDEDSQLRULES_API bool SafeDepth(const FString& Text);
	EXTENDEDSQLRULES_API bool Decode(const FString& Text, TSharedPtr<FJsonObject>& Out);
}
