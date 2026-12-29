// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGPlan.h"

/** One assignment of the director, read from the committed rows of the host. */
struct EXTENDEDSQLDIRECTOR_API FESGEncounterEntry
{
	FString Entry, Source, Session, Provider, Subject, Participant, Group, Fire;
	/** The reserved place, the map or area that its name belongs to, and ground, air or logical. */
	FString Destination, Space, Kind;
	int64 Generation = 0, Delivery = 0, Quantity = 1;
	/** World milliseconds from which on it may appear. Before that its place is only announced. */
	int64 Ready = 0;
	/** The name under which "fill" of its source has chosen it. */
	FString Member;
	/** Fields of the event that caused this entry, or null. */
	TSharedPtr<const FJsonObject> Payload;

	/** One name for one attempt to deliver this entry. Store it on the body, so a lookup can find it again. */
	FString DeliveryKey() const { return Entry + TEXT("_") + LexToString(Generation) + TEXT("_") + LexToString(Delivery); }
};

/** What the host sees at the reserved place now. */
struct FESGPlaceFacts
{
	bool bSafe = false, bLoaded = true, bTerrain = true, bReachable = true, bClear = true;
	bool bOccupied = false, bForbidden = false, bProtected = false;
};

/** A body in the world. The generation grows whenever a pooled actor begins another life. */
struct FESGEncounterBody
{
	FString Binding;
	int64 Generation = 1;
	bool IsSet() const { return !Binding.IsEmpty(); }
	bool operator==(const FESGEncounterBody& Other) const { return Binding == Other.Binding && Generation == Other.Generation; }
};

enum class EESGLookup : uint8 { Found, Missing, Unknown };

/**
 * How a project brings the subjects of its encounters into the world. A source names its provider and the version
 * that it was made for. All functions run on the game thread of the host. A reply may come at once or later,
 * exactly once.
 */
struct EXTENDEDSQLDIRECTOR_API FESGEncounterProvider
{
	/** Raise it when bodies or places of an earlier version can no longer be served. */
	int32 Version = 1;
	/** Subjects that this provider knows. Empty accepts every subject. */
	TSet<FString> Subjects;
	/** Kinds of places that it can judge. */
	TSet<FString> Kinds = {TEXT("logical")};

	/** Look at the place again, before a body is made and once more when it stands. False while the place cannot be
	 * judged, for example while its ground is not loaded. */
	TFunction<bool(const FESGEncounterEntry& Entry, FESGPlaceFacts& Facts)> Capture;
	/** Create the body or take one from a pool. An empty body means that it could not be created. */
	TFunction<void(const FESGEncounterEntry& Entry, TFunction<void(FESGEncounterBody Body)> Reply)> Realize;
	/** Whether a body of this delivery exists, after a restart or a lost answer. Never create one here. */
	TFunction<void(const FESGEncounterEntry& Entry, TFunction<void(EESGLookup Result, FESGEncounterBody Body)> Reply)> Lookup;
	/** The entry is over or was refused. Remove exactly this life of the body. */
	TFunction<void(const FESGEncounterEntry& Entry, const FESGEncounterBody& Body)> Release;
	/** Optional. Candidate places in the form of the sites of director_reserve, used when a place has become unsafe. */
	TFunction<TSharedPtr<FJsonObject>(const FESGEncounterEntry& Entry)> Sites;

	/** An invalid handle means that the name is taken or a function is missing. */
	static FGuid Register(const FString& Name, FESGEncounterProvider Provider);
	/** A stale handle cannot remove a newer registration of the same name. */
	static bool Unregister(const FString& Name, const FGuid& Handle);
	/** Zero when nobody has registered the name. */
	static int32 VersionOf(const FString& Name);
	static TSharedPtr<const FESGEncounterProvider> Find(const FString& Name);
};

/**
 * Keeps the bodies of one scope in step with its entries: delivers what is planned, looks for deliveries that a
 * restart has interrupted, gives live entries of a saved world a body again and removes the bodies of entries that
 * are over. Start one on the host after the scope is open. It needs no timer and no calls while nothing changes.
 * It serves sources that name a provider. Other sources and their entries belong to the code that started them.
 */
class EXTENDEDSQLDIRECTOR_API FESGEncounterHost final : public TSharedFromThis<FESGEncounterHost>
{
public:
	/** HostSession is a new ID for every start of the host. Sources of an earlier session are restored under it, also
	 * later when their provider is registered only then. Catalog is the version of the installed definitions, for sources that pin one. */
	static TSharedPtr<FESGEncounterHost> Start(TSharedRef<FESQLSession> Session, const FString& Scope, const FString& HostSession, int64 Catalog = 0, const FString& Issuer = TEXT("director"));
	~FESGEncounterHost();
	/** Bodies stay in the world. Release them with the level, or stop their sources first. */
	void Stop();
	bool IsStopped() const { return !Watch; }
	/** True when everything that can be done now has been done. */
	bool IsIdle() const { return !bDirty && !Busy && Working.IsEmpty() && Orders.IsEmpty(); }

	/** The body of a live entry, or null. */
	const FESGEncounterBody* BodyOf(const FString& Entry) const;
	int32 NumBodies() const { return Bodies.Num(); }
	/** The subject was defeated, left or was harvested. The rewards of the source follow the outcome and go to By. */
	void Retire(const FString& Entry, const FString& Outcome, const FString& By = {}, TFunction<void(const FESGResult&)> Reply = {});

	/** Something that needs the project: no provider, an unsafe place without another candidate, a refused plan. */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnProblem, const FESGEncounterEntry&, const FString&);
	FOnProblem OnProblem;

private:
	struct FLife
	{
		FESGEncounterEntry Entry;
		FESGEncounterBody Body;
	};
	enum class EStage : uint8 { Pending, Flight, Live, Over };
	/** An entry as its row says it. Rows never change after a commit, so the same row needs no second look. */
	struct FItem
	{
		TSharedPtr<FJsonObject> Row;
		EStage Stage = EStage::Over;
		FESGEncounterEntry Entry;
		FESGEncounterBody Body;
	};
	struct FOrigin
	{
		FString Session, Provider;
		int64 Revision = 0;
		bool bResting = false, bSuspended = false, bClosed = false;
	};
	struct FOrder
	{
		TSharedRef<FJsonObject> Plan;
		TFunction<void(const FESGResult&)> Reply;
	};
	struct FWait
	{
		double Until = 0;
		int32 Tries = 0;
		FString Told;
	};
	/** What waits together has one wait: an entry, the members of a group that starts, or a source that comes back. */
	static FString GroupKey(const FString& Group) { return TEXT("group/") + Group; }
	static FString SourceKey(const FString& Source) { return TEXT("source/") + Source; }
	void Update();
	void BringBack();
	void Look();
	void Observe(const FJsonObject& Root);
	void Apply();
	FESGEncounterEntry Complete(const FItem& Item) const;
	int64 Now() const;
	void Deliver(const FItem& Item);
	void Move(const FESGEncounterEntry& Entry, const FESGEncounterProvider& Provider, const FString& Key);
	void Join(const TArray<FItem>& Members);
	void Check(const FItem& Item);
	void Renew(const FItem& Item);
	void Confirm(const FESGEncounterEntry& Entry, const FESGEncounterBody& Body);
	void GiveBack(const FESGEncounterEntry& Entry, const FString& Key);
	void Send(const TSharedRef<FJsonObject>& Plan, TFunction<void(const FESGResult&)> Reply);
	/** The reply learns whether the order was accepted, not its answer. */
	void Queue(const TSharedRef<FJsonObject>& Plan, TFunction<void(const FESGResult&)> Reply) { Orders.Add({Plan,MoveTemp(Reply)}); }
	void Flush();
	void Drop(const FESGEncounterEntry& Entry, const FESGEncounterBody& Body);
	void Keep(const FESGEncounterEntry& Entry, const FESGEncounterBody& Body);
	void Later(const FString& Key);
	void AskAgain();
	void Problem(const FESGEncounterEntry& Entry, const FString& Reason, const FString& Key);
	void Problem(const FESGEncounterEntry& Entry, const FString& Reason) { Problem(Entry,Reason,Entry.Entry); }
	void Done(const FString& Entry);
	TSharedPtr<const FESGEncounterProvider> ProviderOf(const FESGEncounterEntry& Entry) const;

	TWeakPtr<FESQLSession> Database;
	FString Scope, Issuer, HostSession, Name;
	int64 Catalog = 0, Watch = 0, Serial = 0;
	FDelegateHandle Pulse;
	TMap<FString,FLife> Bodies;
	TMap<FString,FItem> Seen;
	TMap<FString,FOrigin> Origins;
	TSharedPtr<FJsonObject> SeenEntries, SeenSources;
	/** Entries and sources whose answer is under way, and the time before which a failed one is left alone. */
	TSet<FString> Working;
	TMap<FString,FWait> Waits;
	/** When the next announced arrival may appear, or zero. */
	int64 NextReady = 0;
	/** Sources of an earlier host that are not back yet, with the version of the provider that was tried last. */
	TMap<FString,int32> Returning;
	TArray<FOrder> Orders;
	int32 Busy = 0, Refusals = 0;
	double RestUntil = 0;
	bool bDirty = true, bChanged = true, bStarted = false;
	friend struct FESGEncounterLook;
};
