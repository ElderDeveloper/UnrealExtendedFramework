// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGOpening.h"
#include "ESGPlan.h"
#include "ESGProgressionSolver.h"
#include "ESGRetention.h"
#include "ESGValidation.h"
#include "ESGWorld.h"

/** What the source files of this module share. A track is one holder's copy of a tree. Its rows are small, and none of
 * them grows with the age of the world. */
namespace ESG::Progression
{
	using namespace ESG::World;
	using FRanks = TMap<FString,int32>;
	using FList = TArray<FValue>;

	static constexpr int64 LastExact = 9007199254740991LL;
	static constexpr int32 Buckets = 16;
	/** Occurrences that each of those rows remembers. */
	static constexpr int32 Remembered = 64;
	/** Occurrences of a collection stand beside those of the metrics. */
	static const TCHAR* const Finds = TEXT("/*");

	const FRow* Rows(const FESGContext& C, const TCHAR* Family);
	const FRow* Find(const FESGContext& C, const TCHAR* Family, const FString& Key);
	FRow& Edit(FESGContext& C, const TCHAR* Family, const FString& Key);
	void Drop(FESGContext& C, const TCHAR* Family, const FString& Key);
	void Put(FESGContext& C, const TCHAR* Family, const FString& Key, TSharedRef<FJsonObject> Row);
	FList NameList(const TArray<FString>& List);
	/** Every key of a family that begins like this, in order. */
	TArray<FString> Keys(const FESGContext& C, const TCHAR* Family, const FString& Prefix);
	inline FString Bucket(const FString& Name) { return LexToString(Draw(Name, Buckets)); }

	// Entries by name that can become many: ranks, sources, occurrences, pages of a guide. A few of them share the row
	// Base. More are spread over sixteen rows below it, so a change never copies them all and a small track stays small.
	/** The row that holds this name, if there is one. */
	const FRow* Shelf(const FESGContext& C, const TCHAR* Family, const FString& Base, const FString& Name);
	FRow& EditShelf(FESGContext& C, const TCHAR* Family, const FString& Base, const FString& Name);
	void EachShelf(const FESGContext& C, const TCHAR* Family, const FString& Base, TFunctionRef<void(const FRow&)> Visit);
	/** Take one name away, and the row with its last one. */
	void Unshelve(FESGContext& C, const TCHAR* Family, const FString& Base, const FString& Name);
	/** Replace all entries. An empty set leaves no row. */
	void PutShelf(FESGContext& C, const TCHAR* Family, const FString& Base, TSharedRef<FJsonObject> All);
	inline bool Restricted(const FESGContext& C) { return C.bResolvedIntent || C.VisibleQuestions; }
	bool HostOnly(FESGContext& C);
	/** What an author wrote into a definition runs with the author's rights and for the holder, also when the decision of a
	 * guest leads there. The guest only decides, and what it has sent was checked before. */
	struct FAuthor
	{
		TGuardValue<bool> Rights;
		TGuardValue<const TArray<FString>*> Questions;
		TGuardValue<FString> Person;
		/** Steps that came with the plan itself keep the rights of the plan. */
		FAuthor(FESGContext& C, const FString& For, bool bAuthored = true) : Rights(C.bResolvedIntent, C.bResolvedIntent && !bAuthored),
			Questions(C.VisibleQuestions, bAuthored ? nullptr : C.VisibleQuestions), Person(C.Issuer, For) {}
	};
	/** A misspelled field of a definition would silently change its meaning. Notes begin with an underline. */
	bool Known(const FRow& Row, std::initializer_list<const TCHAR*> Names);

	/** One track while an operation works on it. The rows stay in the scope, this only remembers where. */
	struct FTrack
	{
		FESGContext& C;
		FString Key, Tree;
		int64 Version = 1;
		/** The ranks come from elsewhere, and so does everything that on_gain and on_lose have done for them. */
		bool bQuiet = false;
		explicit FTrack(FESGContext& InC) : C(InC), By(InC.Issuer) {}
		bool Load(const FString& InKey);
		const FRow& Row() const { return *Find(C, TEXT("tracks"), Key); }
		FRow& Change() const { return Edit(C, TEXT("tracks"), Key); }
		/** Terms of the tree in the version that this track uses. */
		const FRow& Terms() const;
		const FRow* Node(const FString& Name) const;
		void EachNode(TFunctionRef<void(const FString&, const FRow&)> Visit) const;
		FString Name() const { return Str(Row(), TEXT("track")); }
		FString Owner() const { return Str(Row(), TEXT("owner")); }
		/** Who has paid when a payment does not name anybody. */
		FString Usual() const { return Str(Row(), TEXT("payer"), Owner()); }
		/** Who pays now. With "paid_by":"buyer" in the tree that is whoever acts. */
		FString Payer() const;
		/** The group whose members act for the track, if there is one. */
		FString Group() const;
		TArray<FString> Members() const;
		/** Do the ranks and rewards belong to every member of the group instead of the holder? */
		bool ForEach() const;
		/** Whoever buys, finds or resets, on a track that several share. A track of one holder always speaks of the holder. */
		FString Actor() const;
		/** A term of the track itself, or of its tree. */
		FValue Term(const TCHAR* Field) const;
		int64 Number(const TCHAR* Field, int64 Default) const;
		FString Currency() const;
		/** Milestones and collections of the tree. */
		const FRow* Part(const TCHAR* Family, const FString& Name) const;
		FString Under(const FString& Name) const { return Key + TEXT("/") + Name; }
		/** What a node of an earlier edition is called now, or was called in the edition Until. Left receives the word about one
		 * that has gone. */
		FString NowCalled(const FString& Name, int64 Since, FString* Left = nullptr, int64 Until = 0) const;
		/** The rows that hold the nodes. Look them up again after a change. */
		TArray<const FRow*, TInlineAllocator<16>> NodeRows() const;

	private:
		mutable TArray<FString> Parts;
		mutable FString PartsOf;
		/** Who has begun the plan. Steps of an author run in the name of somebody else. */
		FString By;
	};

	/** The key of a holder's track. No ID holds this sign, so a track can bear the name of a holder. */
	inline FString KeyOf(const FString& Name, const FString& Of) { return Name + TEXT("@") + Of; }
	/** Pages of a guide that got other names after an edition, {"old":"new"}. */
	TSharedRef<FJsonObject> PagesSince(const FTrack& T, const FString& Book, int64 Since);
	/** Milestones with an id that stand at another threshold since an edition, {"10":12}, with 0 for one that has left. */
	TSharedRef<FJsonObject> LevelsSince(const FTrack& T, const FString& Metric, int64 Since);
	/** Claims and marks of a meter follow their milestones. Whoever has had one does not get it again at its new threshold. */
	void FollowLevels(const FTrack& T, FRow& Meter, const FRow& Moves);

	enum class ERight : uint8 { See, Act, Spend, Produce };
	/** Find the track of a call. Of names another holder. Without it the own track of that name comes first. */
	bool Locate(FESGContext& C, const FRow& A, FTrack& T, ERight Right);
	/** The same for whoever plays. Without a track of a tree they get an empty one with its name. */
	bool LocateOrOpen(FESGContext& C, const FRow& A, FTrack& T, ERight Right);
	/** The same for a question. The answer is that for an empty one then, and nothing is kept of it. */
	bool Ask(FESGContext& C, const FRow& A, ERight Right, TFunctionRef<bool(FTrack& T)> Answer);
	/** Is this a holder, the player behind it, or a member of its group? */
	bool Allowed(const FESGContext& C, const FRow& Track, ERight Right);

	/** All ranks of one track. */
	struct FBuild
	{
		FRanks Purchased, Owned, Temporary, Paid;
		/** Nodes that stand on their own because somebody granted them for good. */
		TSet<FString> Anchored;
		int64 Expiry = MAX_int64;
	};
	FBuild Read(const FTrack& T);
	/** What a rank is worth in play: owned and temporary ranks up to the cap, nothing while it has lost its support. */
	int32 Effective(const FTrack& T, const FBuild& Build, const TSet<FString>& Stranded, const FString& Node);
	/** Owned nodes that nothing connects to an entry, a protected node or an anchor any more. */
	TSet<FString> Strandings(const FTrack& T, const FBuild& Build);
	bool Suspends(const FTrack& T);

	/** The row of one node with its purchases and grants. */
	const FRow* Held(const FTrack& T, const FString& Node);
	FRow& Hold(const FTrack& T, const FString& Node);
	/** Remove what became empty. */
	void Trim(const FTrack& T, const FString& Node);
	void EachHeld(const FTrack& T, TFunctionRef<void(const FString&, const FRow&)> Visit);
	/** Where a source went: the node that holds it, or the row about its end. */
	FValue SourceOf(const FTrack& T, const FString& Source);
	void Index(const FTrack& T, const FString& Source, const FValue& Value);
	/** A source that will not count any more. Its name stays taken until the host prunes the record. */
	void End(const FTrack& T, const FString& Source, const FString& Outcome);
	const FRow* GrantOf(const FTrack& T, const FString& Source, FString* Node = nullptr);

	/** Nodes, prices and gates on plain numbers for the route search. */
	struct FPlan
	{
		FPuzzle Puzzle;
		TArray<FString> Names, Currencies;
		/** The definitions behind the numbers. Only good until something changes. */
		TArray<const FRow*> Defs;
		TMap<FString,int32> Index;
	};
	/** Compile what a target or a list of nodes needs. */
	bool Compile(const FTrack& T, const FBuild& Build, const TArray<FString>& Wanted, FPlan& Out);

	/** Every change of a track names the revision it was decided on, and answers with the new one. Nothing changes while
	 * another change runs its authored steps, or while the holder is in another world. */
	bool Begin(const FTrack& T, const FRow& A, bool bRevision = true, bool bAway = false);
	bool Finish(const FTrack& T, bool bWrite = true);
	/** The money of this track is with another service. What that service holds is not known here. */
	inline bool PaidOutside(const FTrack& T) { return Str(T.Row(), TEXT("payment")) == TEXT("external"); }
	/** Money by currency and payer. A payment goes back in the currency in which it was made and to the one who made it,
	 * whatever the track uses now. */
	struct FPurse
	{
		struct FSum { FString Currency, Payer; int64 Amount = 0; };
		TArray<FSum> Sums;
		void Add(const FString& Currency, const FString& Payer, int64 Amount);
		/** Price and extra currencies of one record. Only a payment that is not the usual one names its currency or payer. */
		void AddPayment(const FTrack& T, const FRow& Record);
		int64 Of(const FString& Currency, const FString& Payer) const;
		bool Any() const { return Sums.ContainsByPredicate([](const FSum& Sum) { return Sum.Amount != 0; }); }
		/** One number for a screen: the usual money of the track, or the only sum when it is another one. */
		int64 Shown(const FTrack& T) const;
		/** By currency, such as {"gold":5,"gem@guild":2}. The payer is added when it is not the usual one. */
		TSharedRef<FJsonObject> Named(const FTrack& T) const;
	};
	bool Wallet(const FTrack& T, const FString& Currency, int64 Delta, const FString& Payer = {});
	/** Pay back although nobody asked for it now. A full wallet must not keep a holder from a new edition or from coming
	 * home, so what it cannot take waits as a refund under this name. */
	bool PayBack(const FTrack& T, const FPurse& Purse, const FString& Name);
	/** Owe money under the name of a source, in addition to what is owed there already. Foreign money cannot be paid in this
	 * world. It waits for the way home. */
	void Owe(const FTrack& T, const FString& Name, const FPurse::FSum& Sum, bool bForeign = false);
	/** What is owed under one name. Money that this world cannot pay does not count. */
	FPurse OwedTo(const FRow& Refund);
	/** The usual currency or payer of a track is about to change. Payments that relied on it name it from now on. */
	void StampPayments(const FTrack& T, bool bCurrency, bool bPayer);
	bool Balance(const FTrack& T, const FString& Currency, int64& Out, const FString& Payer = {});
	/** Report something about a subject of the track. */
	void Notify(const FTrack& T, const TCHAR* Event, const FString& Subject, int64 Amount, const FRow* More = nullptr);
	/** Replace {"per_rank":10,"plus":5} by the number of this rank, in steps or in a condition. */
	FValue CountRanks(const FValue& V, int64 Rank);
	/** Run authored steps for the holder, or for the member that collects a reward, whoever started the plan. Names such as
	 * "@track.rank" tell the case, {"per_rank":n} counts with the rank. Chance is drawn by the occasion, which is this rank in
	 * this life unless the caller names another one. So whoever tries again, or buys the rank again, draws the same. */
	bool Perform(const FTrack& T, const FRow& Def, const TCHAR* List, const FString& Node, int64 Rank, const FString& Member = {}, const FString& Occasion = {});
	/** The same for steps that came with the plan. They have its rights and its luck. */
	bool PerformAsked(const FTrack& T, const FRow& Def, const TCHAR* List, const FString& Node, int64 Rank);
	/** Ask the conditions of the nodes in a plan. They may look at what a player must not know, so only the decision leaves. */
	void AskConditions(const FTrack& T, FPlan& Plan);
	/** May the one who asks know this balance of the payer? */
	bool MaySee(const FTrack& T, const FString& Currency);
	/** Everything that follows from a changed build: queued grants, lost and won abilities, reports. Kind says why.
	 * Refresh names places whose contributions have changed although the ranks have not. */
	bool Settle(const FTrack& T, const FBuild& Before, const TCHAR* Kind, const FString& Source = {}, const FString& Funded = {}, const TSet<FString>& Refresh = {});
	/** Ranks of nodes that an edition has taken out of the tree. They are gone like any other rank that somebody loses. */
	struct FGone { FString Node; int32 Owned = 0, Effective = 0; TSharedPtr<FJsonObject> Def; };
	bool Farewell(const FTrack& T, const TArray<FGone>& Gone);
	/** Take what has ended out of a track before anything else happens to it. */
	bool SettleEnds(const FTrack& T, int32& Settled);
	/** The rows of ranks that give attributes. */
	TSet<FString> GivingPlaces(const FTrack& T, const FBuild& Build);
	bool FollowBodies(FESGContext& C);
	/** Look at this track again when somebody joins or leaves its group. */
	void FollowGroup(const FTrack& T);
	/** Thresholds that a value has passed without an award. Silent marks them as given. */
	bool Cross(const FTrack& T, const FString& Metric, const FRow& Def, const FString& Place, const FString& Season, bool bSilent = false);

	/** Remember the earliest world time at which something here is due. */
	void WakeBy(FESGContext& C, int64 Due);
	void WakeBy(const FTrack& T, int64 Due);
	/** The next deadline of one track, or -1. */
	int64 NextOf(const FTrack& T);
	/** The call with today's names for nodes and entries. Plans of earlier versions may still use a former one. */
	const FRow& WithNewNames(const FTrack& T, const FRow& A, FRow& Room);
	/** True once for each occurrence. A cursor remembers one number for each producer, an ID is remembered for a while. */
	bool Once(const FTrack& T, const FRow& A, const FString& Place, FRow& Meter);

	/** Bring rows of an earlier release into today's form: one track, or none, and what stands in the way of it. */
	bool Modernize(FESGContext& C, const FString& Name);
	TArray<FString> LegacyTracks(const FESGContext& C);
	bool DefineTerms(FESGContext& C, const FRow& A, FRow& Terms, bool bMore = false);
	/** Purchases by category that count for the prices, from before this track or from another tree. */
	bool ValidPrior(const FRow* Paid);
	void DropVersion(FESGContext& C, const FString& Tree, int64 Version);
	void DropUnused(FESGContext& C);
	bool Migrate(FTrack& T, const FRow& A);
	/** Move a track to another version of its tree, or to another tree. Policy holds renames and what happens to ranks that
	 * do not fit. */
	bool Adopt(FTrack& T, int64 Version, const FRow& Policy, const FString& Tree = {});
	bool SeedCollections(const FTrack& T);
	bool StartSeason(const FTrack& T, const FRow* Spec, int64 First);

	/** Milestones that a new edition added below what the holder has reached already. */
	bool CatchUp(const FTrack& T);
	/** Rewards of metrics and collections with "auto" need nobody to collect them. Those that nobody has tried yet are due
	 * now: they were just reached, came from another world, or the edition says so only since today. */
	void Rouse(const FTrack& T);
	/** Does this condition hold for the holder? What cannot be answered does not hold. */
	bool Agrees(const FTrack& T, FValue When, const FString& Node, int32 Rank);
	bool Discover(const FTrack& T, const FRow& A);
	bool Knowledge(const FTrack& T, const FRow& A);
	bool ClaimDiscovery(const FTrack& T, const FRow& A);
	/** The union of two field guides. Names maps former entries to today's. Claims are those that were open here, and bSilent
	 * takes the thresholds that nobody speaks of as given. */
	bool MergeKnowledge(const FTrack& T, const FString& Book, const FRow& Data, const FRow& Names, const FRow* Claims, bool bSilent);
	/** New names for entries, {"old":"new"}. Two that get the same name become one. */
	void RenameEntries(const FTrack& T, const FString& Book, const FRow& Names);
	bool ViewKnowledge(const FTrack& T, const FRow& A);
	/** Which claims are open, without what they pay. A visitor cannot bring steps into a world. */
	TSharedRef<FJsonObject> OpenClaims(const FRow& Pending);
	/** Unite the claims of another copy with this row. What they pay is read in the claims that were open here, or in the terms
	 * of this world. One that means nothing here waits for the way home. What was collected in one copy is not open in the other. */
	void UniteClaims(const FTrack& T, FRow& Row, const FRow& Other, const FRow* Def, const FRow* Before);
	/** Claims that can be collected here. */
	int32 CountClaims(const FRow* Row);
	/** Who may collect a reward for each member, as the group is now. Null for a reward of the holder, and empty as long as nobody is in
	 * the group. Then the reward waits for whoever comes. */
	TSharedPtr<FJsonObject> Roster(const FTrack& T, const FRow& Level);
	/** Take one pending reward out of a row. */
	struct FClaim
	{
		TSharedPtr<FJsonObject> Row;
		/** Who gets it: the holder, or the member that collects its own part. */
		FString Recipient;
		/** How often it is paid now, and how often it can be collected again. */
		int64 Times = 1, Left = 0;
	};
	bool TakeClaim(const FTrack& T, const TCHAR* Family, const FString& Place, const FString& Key, const FRow& A, FClaim& Claim, const FString& Member = {});
	/** Take a claim of a meter or of a guide, pay it and report it. Left says how often it can be collected again. Member is
	 * who gets a part of its own when nobody asks for it. */
	bool Collect(const FTrack& T, const TCHAR* Family, const FString& Place, const FString& Key, const FRow& A, int64& Left, const FString& Member = {});
	/** Orders that a payment service still has to answer. */
	int32 OpenOrders(const FTrack& T);
	/** Give a rank to a source. Retry names a grant that waits. */
	bool Grant(const FTrack& T, const FRow& A, bool bPreview, const FString& Retry = {});
	/** Take purchases of a node away, the newest first. Adds what they paid by currency and lists their records. */
	bool Retire(const FTrack& T, const FString& Node, int32 Ranks, FPurse& Paid, FList& Records, FPurse* Foreign = nullptr);
	/** Keep a readable note about the last operations that ended purchases. */
	void Remember(const FTrack& T, const TCHAR* Kind, const FList& Records);
}
