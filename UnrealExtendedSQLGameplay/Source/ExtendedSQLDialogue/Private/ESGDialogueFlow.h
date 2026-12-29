// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

namespace ESG::Dialogue
{
	using FValue = TSharedPtr<FJsonValue>;
	using FValues = TArray<FValue>;
	inline constexpr int32 MaxHops = 64, MaxFrames = 8, MaxMembers = 64;

	/** An open talk while a move runs. Authored steps may replace any row of the scope, so ask for Row() again
	 * after them instead of keeping a reference. */
	struct FTalk
	{
		FESGContext& C;
		FString Key;
		/** The graph itself cannot go on from here, whoever answers. The talk then stops at its last safe place. */
		bool bBroken = false;
		/** False while the plan has done other work before. That it is full then says nothing about this talk. */
		bool bAlone = true;
		TArray<FString> Path;

		FTalk(FESGContext& InC, const FString& InKey) : C(InC), Key(InKey) {}
		FJsonObject& Row() const;
		const FJsonObject& Nodes() const;
		const FJsonObject* Node() const;
		bool Break(const FString& Reason);
	};

	enum class EAnswer : uint8 { No, Yes, Unknown };

	// Reading a talk
	const FJsonObject* FindTalk(const FJsonObject& Root, const FString& Key);
	const FJsonObject* Definition(const FJsonObject& Root, const FString& Dialogue, int64 Version = 0);
	/** Nodes or texts of the graph that a talk or one of its saved frames stands in. */
	const FJsonObject* GraphPart(const FJsonObject& Root, const FJsonObject& S, const FJsonObject& Place, const TCHAR* Part);
	/** Node IDs of the graph that was started stay plain. Those of other dialogues carry their name. */
	FString NodeKey(const FJsonObject& S, const FString& Node);
	bool IsRevoked(const FJsonObject& S, const FString& Player);
	bool HasRole(const FJsonObject& Member, const FString& Role);
	/** The one with whom the players talk, if a node names nobody: the speaker that a called dialogue brought along, the
	 * one that the author marked, or the only one. */
	FString MainSpeaker(const FJsonObject& S);
	/** The bound identity of the speaker of a line, or of the main one. Empty while nobody can be meant. */
	FString PartnerOf(const FJsonObject& S, const FJsonObject& N);

	// Bound names, locals, conditions and values
	/** A player or thing that an author names: a plain ID, or @leader, @chooser, @role and @speaker. Empty if nobody has the name. */
	FString Resolve(const FJsonObject& S, const FString& Reference);
	/** The speaker of the outer scene that stands behind a name in a called one. */
	FString Cast(const FJsonObject& S, const FString& Speaker);
	bool Bind(FESGContext& C, const FJsonObject& S, FValue& V);
	EAnswer Decide(FESGContext& C, const FJsonObject& S, const FValue& Condition, const FString& Subject, FString& Reason, const FJsonObject* Row = nullptr);
	/** The guard and the condition of a row together. A row without either passes. */
	EAnswer Passes(FESGContext& C, const FJsonObject& S, const FJsonObject& Row, const FString& Subject, FString& Reason);
	/** A literal, a local, a fact or the answer of a question. Null while it is unknown. */
	FValue Read(FESGContext& C, const FJsonObject& S, const FValue& Spec, const FString& Subject, FString& Reason);
	bool ReadNumber(FESGContext& C, const FJsonObject& S, const FValue& Spec, const FString& Subject, int64& Out, FString& Reason);
	/** The fact that a guard, a price or a value names. An author writes "key" or "fact". */
	FString FactOf(const FJsonObject& Spec);
	bool ReadFact(const FJsonObject& Root, const FString& Owner, const FString& Key, int64& Value);
	/** Cues with the names of the talk filled in. One that names somebody who is not here is left out. */
	TSharedRef<FJsonObject> Cues(FESGContext& C, const FJsonObject& S, const FJsonObject& Shows);

	// Scenes
	bool Typed(const FString& Type, const FValue& Value);
	bool Signature(const FJsonObject& N, const FString& Field);
	bool Matches(const FJsonObject* SignatureRow, const FJsonObject* Data, bool bAllowReference);
	bool CompatibleFrames(const FJsonObject& Root, const FJsonObject& S, const FJsonObject* Inline);
	/** The entries of a graph. A start node that a call or a page of the same graph names is the first node of a scene. */
	TArray<FString> StartsOf(const FJsonObject& Nodes);
	/** Who names an entry. Host: a start, taken as it is. Player: a start whose role and conditions hold too.
	 * Scene: the author of another dialogue, who may name any node but an option. */
	enum class EEntry : uint8 { Host, Player, Scene };
	bool PickEntry(FTalk& T, const FJsonObject& Nodes, const FString& Wanted, EEntry Who, FString& Entry);
	bool BindArguments(FTalk& T, const FJsonObject& Entry, const FJsonObject* Args);
	/** Open a called scene or, at the authored limit of its nesting, take the refused way. */
	bool Enter(FTalk& T, const FJsonObject& Call, FString& To);
	bool Return(FTalk& T, const FJsonObject& End, FString& To);
	bool TurnPage(FTalk& T, const FJsonObject& End, FString& To);
	bool Route(FTalk& T, const FJsonObject& N, const FString& Field, FString& To);

	// Graphs
	struct FProblem
	{
		FString Node, Field, Reason;
		/** The shape of the graph is wrong, not the content of one field. */
		bool bShape = true;
		/** The graph is right, but it does not fit another dialogue as that one is installed now. */
		bool bBetween = false;
	};
	/** Put the routes of an accepted graph into their order once, and call its facts "fact". That is the name by which a
	 * renamed one is followed. "key" also means a memory in a dialogue. */
	void PrepareGraph(FJsonObject& Nodes);
	/** Everything that is wrong with a graph. Saved asks only for what an open talk needs to go on, so a
	 * stricter check never locks the talks of an older save. */
	TArray<FProblem> Inspect(const FESGContext& C, const FJsonObject& Definition, const FString& Entry, bool bSaved, TArray<FProblem>* Warnings = nullptr);
	/** Why a call or a page cannot open the installed dialogue that it names: it is missing, has no such entry or takes
	 * and returns other values. Null if it can, and for every other node. */
	const TCHAR* CallProblem(const FESGContext& C, const FJsonObject& N, FString& Field);
	/** Refuse with the first problem and name its place. */
	bool Accept(FESGContext& C, const FJsonObject& Definition, const FString& Entry);

	// Generated graphs
	bool Generate(FESGContext& C, const FJsonObject& A, TSharedPtr<FJsonObject>& Definition, FString& Contract);
	bool BindProviders(FJsonObject& S, const FJsonObject& Nodes);
	bool ProviderAvailable(const FJsonObject& S);

	// Texts
	/** A number below Bound for the present node of a talk. The talk draws the same again when a refused move is
	 * repeated, whoever repeats it. Nobody can work it out from earlier ones, unless the start gave a seed. */
	int32 Draw(FESGContext& C, FJsonObject& S, const TCHAR* Purpose, int32 Bound);
	/** From 0 up to 1 for a condition with a chance, always the same for this place of the talk and this name. */
	double Luck(FESGContext& C, const FJsonObject& S, const FString& Name);
	/** The next number of a saved stream. */
	int32 DrawFrom(FJsonObject& Stream, int32 Bound);
	/** This place of a talk as the request of its draws. The name of a talk can come back, its secret mark cannot. */
	FString PlaceOf(const FJsonObject& S);
	/** The beginning of a stream: from the seed in A, or a secret one for this purpose. */
	int32 FreshSeed(FESGContext& C, const FJsonObject& A, const FString& Purpose);
	/** The same for a new talk of the issuer. */
	int32 FreshMark(FESGContext& C, const FJsonObject& A);
	/** The values of the words now. One without a usable answer is left out. */
	void FreezeWords(FESGContext& C, const FJsonObject& S, const FString& Player, const FJsonObject& Source, FJsonObject& Out);
	/** The saved position of a line with variants: what is left of the round, what was said last, and the luck. */
	struct FDeck
	{
		FJsonObject& Left;
		FString LeftKey;
		FJsonObject& Last;
		FString LastKey;
		TFunctionRef<int32(int32 Bound)> Draw;
	};
	/** Choose the text of a line. It is empty when nothing fits and the author named no fallback. */
	bool PickText(FESGContext& C, const FJsonObject& S, const FJsonObject& N, const FString& Subject, const FDeck& Deck, FString& Text, FString& Reason);
	/** What one listener gets of a line: text, speaker, words and cues of the own role. */
	void SelectText(FESGContext& C, const FJsonObject& S, const FJsonObject& N, const FString& Shared, const FString& Player, FJsonObject& Out);
	bool PatternNames(const FString& Pattern, TSet<FString>& Names, TSet<FString>& Numbers);
	FString Localize(const FJsonObject* Languages, const FString& Culture, const FJsonObject* Words);
	/** Put frozen speech into an answer. Languages are the words of its text, unless the speech carries its own. */
	void Caption(const FJsonObject& Frozen, const FJsonObject* Languages, const FString& Culture, FJsonObject& Out);
	/** The words of a text of a published dialogue as this version had them. They stay as long as somebody has heard them. */
	const FJsonObject* WordsOf(const FJsonObject& Root, const FString& Dialogue, int64 Version, const FString& Text);

	// Memory
	/** The name under which the counts of a memory stand, if it had another one in an earlier version. */
	FString MemoryKey(const FJsonObject& State, const FString& Key);
	/** What stands under From goes on under To. Where both remember something, the larger number counts. */
	void JoinEntry(FJsonObject& Map, const FString& From, const FString& To);
	/** A node without a memory name got another ID. Everybody's counts go on under it, and the old ID leads there. */
	void MoveMemory(FESGContext& C, const FString& Dialogue, const FString& Old, const FString& New);
	/** Key of a node in the memory beyond its talk. Empty without an authored key or a defined dialogue. */
	FString MemoryOf(const FJsonObject& S, const FJsonObject& N, const FString& Node);
	/** Whose memory counts: a row of the heard family. Empty for the talk itself and when the holder is not known. */
	FString HolderRow(const FJsonObject& S, const FString& Per, const FString& Player, const FString& Speaker);
	/** False if a limit names a speaker or a group that this talk does not have. Such a limit cannot be counted, and
	 * whatever it guards stays closed. */
	bool KnowsHolder(const FJsonObject& S, const FString& Per, const FString& Speaker);
	int64 Remembered(const FJsonObject& Root, const FString& Row, const FString& Key, const FString& Event);
	void Remember(FESGContext& C, const FString& Row, const FString& Key, const FString& Event);
	/** The four things that memory counts. */
	inline constexpr const TCHAR* MemoryEvents[] = {TEXT("delivered"), TEXT("answered"), TEXT("completed"), TEXT("visit")};
	/** All counts of one key, or null. */
	TSharedPtr<FJsonObject> Knowledge(const FJsonObject& Root, const FString& Row, const FString& Key);
	/** The bound identity of a speaker, or its name while nobody is bound to it. */
	FString SpeakerId(const FJsonObject& S, const FString& Slot);
	/** How often an event of a node happened for its holder. Without a key the talk itself counts. */
	int64 Counted(const FESGContext& C, const FJsonObject& S, const FJsonObject& N, const FString& Node, const FString& Per, const FString& Player, const FString& Speaker, const FString& Event);
	void CountUp(FTalk& T, const FJsonObject& N, const FString& Node, const FString& Per, const FString& Player, const FString& Speaker, const FString& Event);
	/** Bring the lines of a player from the row of the first saves into the present ones. Those that nobody has heard yet
	 * are only of use while the world in which they were said is still open. */
	void ConvertLines(FESGContext& C, const FString& Player, bool bUnheard = true);
	/** World time at which a loose line has to leave its queue without having been heard, or -1. */
	int64 NextLine(const FJsonObject& Root);
	/** Drop up to Limit lines that are too late or were heard often enough. */
	int32 SweepLines(FESGContext& C, int64 Limit, bool& bMore);
	/** Every kept or waiting line of a published dialogue: which one, in which version and with which text. */
	void ForLines(const FJsonObject& Root, TFunctionRef<void(const FString& Dialogue, int64 Version, const FString& Text)> Visit);

	// Sessions
	/** Members in the order in which they came. */
	TArray<FString> Roster(const FJsonObject& S);
	bool CanDecide(const FJsonObject& S, const FJsonObject& N, const FString& Player, const FJsonObject& M);
	/** The same for somebody whose seat is only kept free for a while. */
	bool MayDecide(const FJsonObject& S, const FJsonObject& N, const FString& Player, const FJsonObject& M);
	/** World time at which the present wait is over, or 0. */
	int64 EndsAt(const FJsonObject& S);
	bool IsExpired(const FESGContext& C, const FJsonObject& S);
	/** The speaker for whose next body the talk waits, or nothing. */
	FString PausedBy(const FJsonObject& S);
	/** What one member may answer now: open edges, locked ones with their public reason and the words of the buttons. */
	struct FOffer
	{
		FValues Edges;
		TSharedRef<FJsonObject> Locked = MakeShared<FJsonObject>();
		TSharedRef<FJsonObject> Buttons = MakeShared<FJsonObject>();
	};
	/** Prices of a line and the options that the whole group cannot take. The same for every member. */
	struct FTerms
	{
		TSharedRef<FJsonObject> Prices = MakeShared<FJsonObject>();
		TMap<FString, FString> Closed;
	};
	FTerms ReadTerms(FESGContext& C, const FJsonObject& S, const FJsonObject& Nodes, const FJsonObject& N);
	FOffer ReadOffer(FESGContext& C, const FJsonObject& S, const FJsonObject& Nodes, const FJsonObject& N, const FTerms& Terms, const FString& Player, const FJsonObject& M, TMap<FString, FString>* Why = nullptr);
	/** What of the frozen offer of a member is no longer true. */
	struct FChange
	{
		bool bAny = false, bWords = false;
		TSet<FString> Edges;
	};
	FChange Compared(FESGContext& C, const FJsonObject& S, const FJsonObject& N, const FTerms& Terms, const FOffer& Now, const FString& Player, const FJsonObject& M);
	bool SameRow(const FJsonObject* L, const FJsonObject* R);
	bool Interrupted(FESGContext& C, const FJsonObject& S, const FJsonObject& N, FString& To);
	/** False when the payer is gone, the price is another one or nobody who decides could take the option any more. */
	bool ProposalStands(FESGContext& C, const FJsonObject& S, const FJsonObject& Nodes, const FJsonObject& N, const FTerms& Terms);
	/** What the ballots of a line say now. Nobody: there is no answer left, not even for somebody who comes back. */
	enum class EBallot : uint8 { Open, Nobody, Won };
	EBallot CountBallots(FESGContext& C, const FJsonObject& S, const FJsonObject& Nodes, const FJsonObject& N, bool bExpired, FString& Winner);
	/** True if somebody has an answer here, also somebody whose seat is only kept free for a while. */
	bool AnyAnswer(FESGContext& C, const FJsonObject& S, const FJsonObject& Nodes, const FJsonObject& N);
	/** Write what each member may answer now. All gives everybody a new offer. Otherwise only the offers that are
	 * no longer true change, and a ballot stays as long as its own terms still hold. */
	bool Publish(FTalk& T, bool bAll);
	/** True while the offer that a member was given is still the one that the member would get now. */
	bool OfferStands(const FTalk& T, const FString& Player);
	/** True while a vote waits for a member who has a button to press. */
	bool SomebodyThinks(const FTalk& T);
	/** Back to the menu with new offers and with the deadline that it had. The old approvals do not count any more. */
	bool Reopen(FTalk& T);
	/** The same after somebody said no. If the time of the menu is over meanwhile, that decides. */
	bool BackToMenu(FTalk& T);
	/** Decide as soon as the ballots allow it. Answerer just answered, or nobody did. */
	bool Settle(FTalk& T, const FString& Answerer);
	bool TakeInterrupt(FTalk& T, bool& bTaken);
	/** Follow an answer. The chooser is the player to whom the steps on the way belong. */
	bool Take(FTalk& T, const FString& Edge, const FString& Chooser);
	bool Turn(FTalk& T, const FString& To, const FString& Chooser);
	/** The deadline that waited while a payer or a provider had the word counts again. */
	void RestoreClock(FJsonObject& S);
	/** Go on with a saved talk after its world was opened again. */
	bool OpenTalk(FTalk& T);
	/** The open talk in which a player has a voice. A suspended one holds nobody. */
	FString SpeaksIn(const FESGContext& C, const FString& Player, const FString& Except);
	/** Who leads after the present leader. Empty if nobody else has a voice. */
	FString Heir(const FJsonObject& S);
	/** Take a member out. The talk goes on for the others, under the one who has been here longest. */
	bool Remove(FTalk& T, const FString& Player, const FString& Cause);
	/** The player who made the deal with a service. The receipt and what follows belong to this player, whoever leads by now. */
	FString BuyerOf(const FJsonObject& S);
	/** Take the way behind the result of a service. */
	bool ReadResult(FTalk& T);
	/** A talk that waits for somebody ends or rests when one of its speakers is lost, as the author wants it. */
	bool MindSpeakers(FTalk& T);
	/** Let a held talk go on. Those who speak elsewhere by now only listen here. With bRest it waits for its leader if
	 * nobody else is free, instead of refusing. */
	bool Awake(FTalk& T, bool bRest);
	/** Look at a waiting talk again: interrupts first, then the deadline, the offers and the ballots. */
	bool Look(FTalk& T);
	/** Run one move. A refusal changes nothing. A graph that cannot go on stops at its last safe place instead. */
	bool Play(FTalk& T, TFunctionRef<bool()> Move);
	bool Close(FTalk& T, const FString& Outcome, const FJsonObject* End = nullptr, const FString& Node = {});
	void Suspend(FTalk& T, const FString& Reason, bool bFault = false);
	/** New offers for everybody and no ballots. */
	bool Renew(FTalk& T);
	/** The words of the present line after the talk moved to another version of its dialogue. */
	void RefreshText(FTalk& T);
	/** The settings that a definition and a start share: policies, cast, who may start and join. */
	bool ValidSettings(const FJsonObject& A);
	bool Depart(FTalk& T, const FString& Player, const FString& Cause);
	void SetLeader(FTalk& T, const FString& Player);
	void Announce(const FTalk& T, const FString& Name, const FString& Player, const FString& Subject, const TPair<FString, FString>& More = {});
	/** Move a closed talk to the small records that remain, and forget a definition that nobody uses any more. */
	void Finish(FTalk& T);
	TSharedRef<FJsonObject> Remains(const FJsonObject& S, int64 Now);
	void ForgetVersions(FESGContext& C);
	/** Forget the words of earlier versions that nobody has among the heard lines any more. */
	void ForgetWords(FESGContext& C);
	/** A family without rows is no record. */
	void DropFamily(FESGContext& C, const TCHAR* Name);
	bool View(FESGContext& C, const FString& Key, const FString& Culture);
	/** World time at which a talk wants to be looked at, or -1. */
	int64 NextLook(const FJsonObject& Root, int64 Now);
	int64 DueOf(FESGContext& C, const FJsonObject& S);
	/** Bring the row of a talk from the first release up to date before its first move. */
	void Adopt(FTalk& T);
	bool RenamePinned(FTalk& T, const FJsonObject& Args);
	void KeepLine(FESGContext& C, const FString& Player, const FString& Session, const FString& Line, TSharedRef<FJsonObject> Record);
	const FJsonObject* FindLine(const FJsonObject& Root, const FString& Player, const FString& Session, const FString& Line);
}
