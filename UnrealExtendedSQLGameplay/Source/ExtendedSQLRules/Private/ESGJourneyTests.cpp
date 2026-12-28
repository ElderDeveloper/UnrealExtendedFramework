// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGTransfer.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "ESGStorage.h"
#include "ESGWorld.h"
#include "Math/RandomStream.h"
#include "Misc/ScopeExit.h"

// Bags without any rules of their own. What lies in them is what people really have, and the rows of the journeys have to
// agree with it in every order of events. Everybody also has a mood. It describes them, so it goes with them and nobody can
// give it away.
namespace ESG::Journey
{
	using namespace ESG::World;
	using EStage = EESGTransferStage;
	static int32 ThingVersion = 1;

	static bool Bag(FESGContext& C, const FJsonObject& A)
	{
		auto& Bags = Ensure(C.State(TEXT("probe_bag")),TEXT("bags"));
		const FString Owner = Str(A,TEXT("owner"));
		if (C.Operation == TEXT("probe_feel"))
		{
			auto& Moods = Ensure(C.State(TEXT("probe_bag")),TEXT("moods"));
			if (Int(A,TEXT("mood"))) Moods.SetNumberField(Owner,double(Int(A,TEXT("mood"))));
			else Moods.RemoveField(Owner);
			return true;
		}
		if (C.Operation == TEXT("probe_empty")) { Bags.RemoveField(Owner); return true; }
		for (const auto& V : Arr(A,TEXT("things")))
		{
			const FString Thing = V->AsString();
			// Nobody can have the same thing twice.
			if (const auto* Mine = Obj(Bags,Owner); Mine && Mine->HasField(Thing)) return C.Fail(TEXT("twice"));
			if (A.HasField(TEXT("from")))
			{
				const auto* Theirs = Obj(Bags,Str(A,TEXT("from")));
				if (!Theirs || !Theirs->HasField(Thing)) return C.Fail(TEXT("not_there"));
				Ensure(Bags,Str(A,TEXT("from"))).RemoveField(Thing);
			}
			Ensure(Bags,Owner).SetBoolField(Thing,true);
		}
		return true;
	}
	static TArray<FString> BagOf(const FJsonObject& Root, const FString& Owner)
	{
		const auto* Module = Obj(Root,TEXT("probe_bag"));
		const auto* Bags = Module ? Obj(*Module,TEXT("bags")) : nullptr;
		const auto* Mine = Bags ? Obj(*Bags,Owner) : nullptr;
		return Mine ? SortedKeys(*Mine) : TArray<FString>();
	}
	static int64 MoodOf(const FJsonObject& Root, const FString& Owner)
	{
		const auto* Module = Obj(Root,TEXT("probe_bag"));
		const auto* Moods = Module ? Obj(*Module,TEXT("moods")) : nullptr;
		return Moods ? Int(*Moods,Owner) : 0;
	}
	static bool Pack(const FESGTransfer& T, const FString& Holder, const FJsonObject& State, FJsonObject& Records, FString&)
	{
		for (const FString& Key : SortedKeys(Records)) if (Str(*Obj(Records,Key),TEXT("kind")).StartsWith(TEXT("probe_"))) Records.RemoveField(Key);
		// Somebody without a mood has no record of it. The next one gets the same key.
		if (const int64 Mood = MoodOf(State,Holder)) Records.SetObjectField(TEXT("mood_") + Holder,Parse(FString::Printf(TEXT(R"({"owner":"%s","kind":"probe_mood","version":1,"data":{"mood":%lld}})"),*T.Character,Mood)));
		for (const FString& Thing : BagOf(State,Holder))
			Records.SetObjectField(Thing,Parse(FString::Printf(TEXT(R"({"owner":"%s","kind":"probe_thing","version":%d,"data":{}})"),*T.Character,ThingVersion)));
		return true;
	}
	static bool Install(const FESGTransfer& T, const FString& Holder, const FJsonObject&, const FJsonObject& Records, TArray<FValue>& Steps, FString&)
	{
		TArray<FString> Things;
		for (const FString& Key : SortedKeys(Records)) if (Str(*Obj(Records,Key),TEXT("kind")) == TEXT("probe_thing")) Things.Add(Key);
		const bool bLeaves = T.Stage == EStage::Depart || T.Stage == EStage::Export;
		const auto* Mood = bLeaves ? nullptr : Obj(Records,TEXT("mood_") + Holder);
		Steps.Add(MakeShared<FJsonValueObject>(Parse(FString::Printf(TEXT(R"({"do":"probe_feel","owner":"%s","mood":%lld})"),*Holder,Mood ? Int(*Obj(*Mood,TEXT("data")),TEXT("mood")) : int64(0)))));
		if (!bLeaves && Things.IsEmpty()) return true;
		Steps.Add(MakeShared<FJsonValueObject>(Parse(bLeaves ? FString::Printf(TEXT(R"({"do":"probe_empty","owner":"%s"})"),*Holder) :
			FString::Printf(TEXT(R"({"do":"probe_put","owner":"%s","things":["%s"]})"),*Holder,*FString::Join(Things,TEXT("\",\""))))));
		return true;
	}
	static bool Update(const FString&, int32, FJsonObject& Data) { Data.SetBoolField(TEXT("polished"),true); return true; }

	struct FBags
	{
		static void Join(int32 Version, bool bUpdates)
		{
			FESGPortable Things;
			Things.Kinds = {{TEXT("probe_thing"),ThingVersion = Version},{TEXT("probe_mood"),1}};
			Things.Things = {TEXT("probe_thing")};
			Things.Pack = &Pack;
			Things.Install = &Install;
			if (bUpdates) Things.Update = &Update;
			RegisterPortable(TEXT("probe_bag"),Things);
		}
		FBags()
		{
			for (const TCHAR* Action : {TEXT("probe_put"),TEXT("probe_empty"),TEXT("probe_feel")}) FESGContext::Register(TEXT("probe_bag"),Action,&Bag,TEXT("owner:id things:ids? from:id? mood:int?"));
			Join(1,false);
		}
		~FBags()
		{
			UnregisterPortable(TEXT("probe_bag"));
			FESGContext::Unregister(TEXT("probe_bag"));
		}
	};

	/** Two worlds in two files, and what the adapter of a project does between them. It has no memory: everything it needs it
	 * reads from the rows of the two worlds. */
	struct FPlay
	{
		enum class EPlace : uint8 { AtHome, WayOut, Abroad, WayHome, Lost };
		FAutomationTestBase& Test;
		Tests::FSQLFixture Db[2];
		TMap<FString,int32> Native;
		TMap<FString,FString> Players;
		TArray<FString> Log;
		FESGTransferPolicy Policy;
		FESGResult Source;
		int32 Serial = 0, Trips = 0;
		int64 Now = 1;
		bool bGood = true;

		explicit FPlay(FAutomationTestBase& InTest) : Test(InTest), Db{Tests::FSQLFixture(InTest),Tests::FSQLFixture(InTest)}
		{
			Policy.Trust = Policy.Disclose = [](const FESGTransfer&) { return true; };
			Policy.AllowCancel = [](const FESGTransfer&, FString& Evidence) { Evidence = TEXT("player_decision"); return true; };
			Policy.CommittedSource = [this](const FESGTransfer&, FESGResult& Out) { Out = Source; return true; };
			UseDeclaredTravel(Policy);
			for (const TCHAR* Who : {TEXT("ada"),TEXT("bo"),TEXT("cy")}) Native.Add(Who,0);
			for (const TCHAR* Who : {TEXT("dan"),TEXT("eve")}) Native.Add(Who,1);
			bGood = Db[0].Open() && Db[1].Open();
		}
		static const TCHAR* Name(int32 World) { return World ? TEXT("harbor") : TEXT("home"); }
		void Fail(const FString& What)
		{
			bGood = false;
			Test.AddError(What + TEXT("\n   ") + FString::Join(TArrayView<const FString>(Log).Right(30),TEXT("\n   ")));
		}
		TSharedRef<const FJsonObject> Rows(int32 World)
		{
			auto Found = MakeShared<Storage::FScopePtr>();
			Storage::Fetch(Db[World].Db.ToSharedRef(),Name(World),[Found](Storage::FScopePtr Scope, EESQLStatus) { *Found = Scope; });
			Db[World].Drain();
			return *Found ? (*Found)->Root : TSharedRef<const FJsonObject>(MakeShared<FJsonObject>());
		}
		static const FJsonObject* Row(const FJsonObject& Root, const TCHAR* Family, const FString& Key)
		{
			const auto* Rules = Obj(Root,TEXT("rules"));
			const auto* All = Rules ? Obj(*Rules,Family) : nullptr;
			return All ? Obj(*All,Key) : nullptr;
		}
		FESGResult Do(int32 World, const FString& Plan, bool bLook = false)
		{
			FESGRequest R;
			R.Scope = Name(World);
			R.Issuer = TEXT("host");
			R.Request = TEXT("do_") + LexToString(++Serial);
			R.Now = Now;
			R.bPreview = bLook;
			R.Input = Plan;
			const auto Reply = Db[World].Run(R);
			if (!Reply.bAccepted) Fail(FString(Name(World)) + TEXT(": ") + Plan + TEXT(" is refused: ") + Reply.Reason);
			return Reply;
		}
		void Give(int32 World, const FString& From, const FString& To, const FString& Thing)
		{
			Log.Add(FString::Printf(TEXT("%s: %s gives %s to %s"),Name(World),*From,*Thing,*To));
			Do(World,FString::Printf(TEXT(R"({"do":"probe_put","from":"%s","owner":"%s","things":["%s"]})"),*From,*To,*Thing));
		}
		FString Has(int32 World, const FString& Who) { return FString::Join(BagOf(*Rows(World),Who),TEXT(" ")); }
		EPlace Where(const FString& Who)
		{
			const int32 Home = Native[Who];
			const auto Here = Rows(Home), There = Rows(!Home);
			const auto* Left = Row(*Here,TEXT("transfers"),Who);
			if (!Left || Str(*Left,TEXT("status")) != TEXT("departed")) return EPlace::AtHome;
			const FString Trip = Str(*Left,TEXT("transfer"));
			if (const auto* Visit = Row(*There,TEXT("transfers"),Who); Visit && Str(*Visit,TEXT("transfer")) == Trip) return Str(*Visit,TEXT("status")) == TEXT("active") ? EPlace::Abroad : EPlace::WayHome;
			const auto* Rules = Obj(*There,TEXT("rules"));
			return Rules && Obj(*Rules,TEXT("transfer_ids")) && Obj(*Rules,TEXT("transfer_ids"))->HasField(Trip) ? EPlace::Lost : EPlace::WayOut;
		}
		FESGResult Send(int32 World, FESGTransfer T)
		{
			T.Request = TEXT("step_") + LexToString(++Serial);
			T.Now = Now;
			auto Reply = MakeShared<FESGResult>();
			SubmitTransfer(Db[World].Db.ToSharedRef(),MoveTemp(T),Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
			Db[World].Drain();
			return *Reply;
		}
		/** One step of a journey, with everything that belongs to it. */
		FESGResult Go(const FString& Who, EStage Stage, const TCHAR* Refusal = TEXT(""))
		{
			const int32 Home = Native[Who];
			const auto Here = Rows(Home), There = Rows(!Home);
			const auto* Left = Row(*Here,TEXT("transfers"),Who);
			const auto* Visit = Row(*There,TEXT("transfers"),Who);
			FESGTransfer T;
			T.Player = Players.Contains(Who) ? Players[Who] : TEXT("player_") + Who;
			T.Character = Who;
			T.Origin = Name(Home);
			T.Destination = Name(!Home);
			T.Catalog = TEXT("catalog_1");
			T.TransferId = Stage == EStage::Depart ? TEXT("trip_") + LexToString(++Trips) : Str(*Left,TEXT("transfer"));
			auto Ask = [&](EStage What, const FJsonObject& Of, bool bAtHome)
			{
				auto Again = T;
				Again.Stage = What;
				Again.AtOrigin = bAtHome;
				Again.Checkpoint = Int(Of,TEXT("checkpoint"));
				Again.ProfileRevision = Int(Of,TEXT("profile_revision"));
				Again.Writer = What == EStage::Inspect ? 0 : Int(Of,TEXT("given_writer"));
				Again.Sequence = Int(Of,TEXT("sequence"));
				return Send(bAtHome ? Home : !Home,Again);
			};
			T.Stage = Stage;
			if (Stage == EStage::Depart || Stage == EStage::Cancel) T.Checkpoint = T.ProfileRevision = (Left ? Int(*Left,TEXT("checkpoint")) : 0) + 1;
			if (Stage == EStage::Cancel || Stage == EStage::Return) T.Writer = Int(*Left,TEXT("writer"));
			if (Stage == EStage::Admit)
			{
				// The answer of the departure may be lost, and asking for the state of this moment is better anyway.
				T.Payload = Str(*Parse(Ask(EStage::Depart,*Left,true).Output),TEXT("payload"));
				Source = Ask(EStage::Inspect,*Left,true);
				Source.bTerminal = false;
				T.Checkpoint = Int(*Left,TEXT("checkpoint"));
				T.ProfileRevision = Int(*Left,TEXT("profile_revision"));
			}
			if (Stage == EStage::Export)
			{
				T.Checkpoint = T.ProfileRevision = Int(*Visit,TEXT("checkpoint")) + 1;
				T.Writer = Int(*Visit,TEXT("writer"));
				T.Sequence = Int(*Visit,TEXT("sequence"));
			}
			if (Stage == EStage::Return)
			{
				Source = Ask(EStage::Export,*Visit,false);
				T.Payload = Str(*Parse(Source.Output),TEXT("payload"));
				T.Checkpoint = Int(*Visit,TEXT("checkpoint"));
				T.ProfileRevision = Int(*Visit,TEXT("profile_revision"));
				T.Sequence = Int(*Visit,TEXT("sequence"));
			}
			const auto Reply = Send(Stage == EStage::Admit || Stage == EStage::Export ? !Home : Home,T);
			static const TCHAR* Names[] = {TEXT("departs"),TEXT("arrives"),TEXT("visits"),TEXT("leaves again"),TEXT("comes home"),TEXT("asks"),TEXT("calls it off")};
			const auto Out = Parse(Reply.Output);
			TArray<FString> Without;
			for (const auto& V : Arr(*Out,TEXT("left_out"))) Without.Add(V->AsString());
			Log.Add(FString::Printf(TEXT("%s %s %s%s%s"),*Who,Names[int32(Stage)],*Reply.Reason,Without.Num() ? TEXT(" without ") : TEXT(""),*FString::Join(Without,TEXT(" "))));
			if (Reply.Reason != Refusal) Fail(FString::Printf(TEXT("%s, expected %s"),*Log.Last(),*Refusal ? Refusal : TEXT("no refusal")));
			return Reply;
		}
		void Save(int32 World) { bGood &= Db[World].Save(); }
		void Load(int32 World, int32 Copy)
		{
			Log.Add(FString::Printf(TEXT("%s goes back to its save %d"),Name(World),Copy));
			bGood &= Db[World].Load(Copy);
		}
	};
	static bool Tells(const FESGResult& Reply, const TCHAR* Thing, const TCHAR* Why)
	{
		return Reply.Events.ContainsByPredicate([&](const FValue& E)
		{
			const auto& Event = *E->AsObject();
			return Str(Event,TEXT("event")) == TEXT("transfer_left_out") && Str(Event,TEXT("reason")) == Why && Arr(Event,TEXT("things")).Num() == 1 && Arr(Event,TEXT("things"))[0]->AsString() == Thing;
		});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGJourneyGiftTest, "UnrealExtendedSQLGameplay.Rules.Journeys.Gifts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGJourneyGiftTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Journey;
	FBags Bags;
	auto Start = [](FPlay& Play)
	{
		Play.Do(0,TEXT(R"({"do":[{"do":"probe_put","owner":"ada","things":["ring"]},{"do":"probe_put","owner":"bo","things":["sword"]}]})"));
		for (const TCHAR* Who : {TEXT("ada"),TEXT("bo")}) { Play.Go(Who,EStage::Depart); Play.Go(Who,EStage::Admit); }
	};
	{
		// Both gave the other something, and nobody has told the rows. Whoever holds a thing takes it along.
		FPlay Play(*this);
		if (!Play.bGood) return false;
		Start(Play);
		Play.Give(1,TEXT("bo"),TEXT("ada"),TEXT("sword"));
		Play.Give(1,TEXT("ada"),TEXT("bo"),TEXT("ring"));
		for (const TCHAR* Who : {TEXT("ada"),TEXT("bo")}) { Play.Go(Who,EStage::Export); Play.Go(Who,EStage::Return); }
		TestEqual(TEXT("They have swapped"),Play.Has(0,TEXT("ada")) + TEXT(" / ") + Play.Has(0,TEXT("bo")),FString(TEXT("sword / ring")));
	}
	{
		// The giver calls the journey off, before or after a second departure. The gift was part of a journey that never was.
		for (const bool bAgain : {false,true})
		{
			FPlay Play(*this);
			Start(Play);
			Play.Give(1,TEXT("bo"),TEXT("ada"),TEXT("sword"));
			Play.Go(TEXT("ada"),EStage::Export);
			Play.Go(TEXT("bo"),EStage::Cancel);
			TestEqual(TEXT("Bo has it again"),Play.Has(0,TEXT("bo")),FString(TEXT("sword")));
			if (bAgain) Play.Go(TEXT("bo"),EStage::Depart);
			const auto Home = Play.Go(TEXT("ada"),EStage::Return);
			TestTrue(TEXT("Ada comes home without the copy, and the world says so"),Play.Has(0,TEXT("ada")) == TEXT("ring") && Tells(Home,TEXT("sword"),TEXT("back")));
			if (!bAgain) continue;
			Play.Go(TEXT("bo"),EStage::Admit);
			Play.Go(TEXT("bo"),EStage::Export);
			Play.Go(TEXT("bo"),EStage::Return);
			TestEqual(TEXT("His second journey is not touched"),Play.Has(0,TEXT("bo")),FString(TEXT("sword")));
		}
	}
	{
		// The other order: the gift comes home first. Calling off brings the rest.
		FPlay Play(*this);
		Start(Play);
		Play.Give(1,TEXT("bo"),TEXT("ada"),TEXT("sword"));
		Play.Go(TEXT("ada"),EStage::Export);
		Play.Go(TEXT("ada"),EStage::Return);
		Play.Go(TEXT("bo"),EStage::Cancel);
		TestEqual(TEXT("It stays with Ada"),Play.Has(0,TEXT("ada")) + TEXT(" / ") + Play.Has(0,TEXT("bo")),FString(TEXT("ring sword / ")));
	}
	{
		// Ada comes back with the sword and returns it, whoever leaves first.
		for (const bool bAdaFirst : {true,false})
		{
			FPlay Play(*this);
			Start(Play);
			Play.Give(1,TEXT("bo"),TEXT("ada"),TEXT("sword"));
			for (const EStage Stage : {EStage::Export,EStage::Return,EStage::Depart,EStage::Admit}) Play.Go(TEXT("ada"),Stage);
			Play.Give(1,TEXT("ada"),TEXT("bo"),TEXT("sword"));
			for (const TCHAR* Who : {bAdaFirst ? TEXT("ada") : TEXT("bo"),bAdaFirst ? TEXT("bo") : TEXT("ada")}) { Play.Go(Who,EStage::Export); Play.Go(Who,EStage::Return); }
			TestEqual(TEXT("Bo brings his sword home"),Play.Has(0,TEXT("ada")) + TEXT(" / ") + Play.Has(0,TEXT("bo")),FString(TEXT("ring / sword")));
		}
	}
	{
		// Somebody of the harbor gets it and visits the home of the giver, who is still abroad.
		FPlay Play(*this);
		Start(Play);
		Play.Give(1,TEXT("bo"),TEXT("dan"),TEXT("sword"));
		Play.Go(TEXT("dan"),EStage::Depart);
		Play.Go(TEXT("dan"),EStage::Admit);
		TestEqual(TEXT("Dan has it in Bo's home"),Play.Has(0,TEXT("dan")),FString(TEXT("sword")));
		// Bo's journey is called off now. The sword is back already.
		Play.Go(TEXT("bo"),EStage::Cancel);
		TestEqual(TEXT("Bo comes back without it"),Play.Has(0,TEXT("bo")),FString());
		Play.Give(0,TEXT("dan"),TEXT("bo"),TEXT("sword"));
		Play.Go(TEXT("dan"),EStage::Export);
		Play.Go(TEXT("dan"),EStage::Return);
		TestEqual(TEXT("A present of Dan"),Play.Has(0,TEXT("bo")) + TEXT(" / ") + Play.Has(1,TEXT("dan")),FString(TEXT("sword / ")));
	}
	{
		// Nobody has ended Bo's visit, because the harbor did not answer. Its row does not keep him out, and nothing exists twice.
		FPlay Play(*this);
		FString Exports;
		Play.Policy.Prepare = [&Exports,Declared = Play.Policy.Prepare](const FESGTransfer& T, const FJsonObject& State, FJsonObject& Records, FJsonObject& Plan)
		{
			if (T.Stage == EStage::Export) Exports += FString::Printf(TEXT("%s%s "),*T.TransferId,T.CalledOff ? TEXT(" was called off") : TEXT(""));
			return Declared(T,State,Records,Plan);
		};
		Start(Play);
		Play.Go(TEXT("bo"),EStage::Cancel);
		Play.Give(0,TEXT("bo"),TEXT("cy"),TEXT("sword"));
		Play.Go(TEXT("cy"),EStage::Depart);
		const auto Sealed = Play.Go(TEXT("cy"),EStage::Admit);
		TestTrue(TEXT("In the harbor the sword is still with Bo. Cy keeps his in the luggage"),Play.Has(1,TEXT("cy")).IsEmpty() && Tells(Sealed,TEXT("sword"),TEXT("sealed")));
		Play.Go(TEXT("bo"),EStage::Depart);
		const auto Again = Play.Go(TEXT("bo"),EStage::Admit);
		TestTrue(TEXT("Home has said why nobody brought it home ") + Exports,Exports.StartsWith(TEXT("trip_2 was called off ")));
		TestTrue(TEXT("The old visit has ended"),Play.Has(1,TEXT("bo")).IsEmpty() && Again.Events.ContainsByPredicate([](const FValue& E) { return Str(*E->AsObject(),TEXT("ended_by")) == TEXT("trip_4"); }));
		for (const TCHAR* Who : {TEXT("bo"),TEXT("cy")}) { Play.Go(Who,EStage::Export); Play.Go(Who,EStage::Return); }
		TestEqual(TEXT("The sword comes home with Cy"),Play.Has(0,TEXT("cy")) + TEXT(" / ") + Play.Has(0,TEXT("bo")),FString(TEXT("sword / ")));
	}
	{
		// She was happy when she left for a journey that was called off. A new mood from the next one is no copy of that.
		FPlay Play(*this);
		Play.Do(0,TEXT(R"({"do":"probe_feel","owner":"ada","mood":1})"));
		Play.Go(TEXT("ada"),EStage::Depart);
		Play.Go(TEXT("ada"),EStage::Admit);
		Play.Do(1,TEXT(R"({"do":"probe_feel","owner":"ada","mood":0})"));
		Play.Go(TEXT("ada"),EStage::Cancel);
		TestEqual(TEXT("As she was at home"),MoodOf(*Play.Rows(0),TEXT("ada")),int64(1));
		Play.Do(0,TEXT(R"({"do":"probe_feel","owner":"ada","mood":0})"));
		Play.Go(TEXT("ada"),EStage::Depart);
		Play.Go(TEXT("ada"),EStage::Admit);
		Play.Do(1,TEXT(R"({"do":"probe_feel","owner":"ada","mood":2})"));
		Play.Go(TEXT("ada"),EStage::Export);
		Play.Go(TEXT("ada"),EStage::Return);
		TestEqual(TEXT("As she was abroad"),MoodOf(*Play.Rows(0),TEXT("ada")),int64(2));
	}
	{
		// The same with another character of the same player.
		FPlay Play(*this);
		Play.Players = {{TEXT("ada"),TEXT("kim")},{TEXT("cy"),TEXT("kim")}};
		Play.Do(0,TEXT(R"({"do":"probe_put","owner":"ada","things":["ring"]})"));
		Play.Go(TEXT("ada"),EStage::Depart);
		Play.Go(TEXT("ada"),EStage::Admit);
		Play.Go(TEXT("cy"),EStage::Depart,TEXT("duplicate_login"));
		Play.Go(TEXT("ada"),EStage::Cancel);
		Play.Go(TEXT("cy"),EStage::Depart);
		Play.Go(TEXT("cy"),EStage::Admit);
		TestEqual(TEXT("Ada's visit has ended"),Play.Has(1,TEXT("ada")),FString());
	}
	{
		// The home world goes back to a save from before three journeys. Its numbers are lower now than those in the harbor.
		FPlay Play(*this);
		Play.Do(0,TEXT(R"({"do":"probe_put","owner":"ada","things":["ring"]})"));
		Play.Save(0);
		for (int32 Trip = 0; Trip < 3; ++Trip) for (const EStage Stage : {EStage::Depart,EStage::Admit,EStage::Export,EStage::Return}) Play.Go(TEXT("ada"),Stage);
		Play.Go(TEXT("ada"),EStage::Depart);
		Play.Go(TEXT("ada"),EStage::Admit);
		Play.Load(0,0);
		for (const EStage Stage : {EStage::Depart,EStage::Admit}) Play.Go(TEXT("ada"),Stage);
		TestEqual(TEXT("One ring in the harbor"),Play.Has(1,TEXT("ada")),FString(TEXT("ring")));
		for (const EStage Stage : {EStage::Export,EStage::Return}) Play.Go(TEXT("ada"),Stage);
		TestEqual(TEXT("And then at home"),Play.Has(1,TEXT("ada")) + Play.Has(0,TEXT("ada")),FString(TEXT("ring")));
	}
	{
		// Visitors of long ago share a few rows. Their numbers still count.
		FPlay Play(*this);
		for (const EStage Stage : {EStage::Depart,EStage::Admit,EStage::Export,EStage::Return}) Play.Go(TEXT("ada"),Stage);
		Play.Now = 1000;
		Play.Do(1,TEXT(R"({"do":"rule_prune","before":900})"));
		auto Count = [&](const TCHAR* Family)
		{
			const auto Harbor = Play.Rows(1);
			const auto* Rows = Obj(*Obj(*Harbor,TEXT("rules")),Family);
			return Rows ? Rows->Values.Num() : 0;
		};
		TestTrue(TEXT("No row of her own is left"),Count(TEXT("transfers")) == 0 && Count(TEXT("transfer_ids")) == 0 && Count(TEXT("visitors")) == 1);
		Play.Policy.CommittedSource = {};
		FESGTransfer Old;
		Old.Stage = EStage::Admit;
		Old.Player = TEXT("player_ada");
		Old.Character = TEXT("ada");
		Old.Origin = TEXT("home");
		Old.Destination = TEXT("harbor");
		Old.TransferId = TEXT("trip_1");
		Old.Catalog = TEXT("catalog_1");
		Old.Payload = TEXT("{}");
		Old.Checkpoint = Old.ProfileRevision = 1;
		TestEqual(TEXT("An old ticket"),Play.Send(1,Old).Reason,FString(TEXT("stale_checkpoint")));
		Old.Player = TEXT("somebody");
		TestEqual(TEXT("Her name is not free"),Play.Send(1,Old).Reason,FString(TEXT("ownership_conflict")));
		Play.Go(TEXT("ada"),EStage::Depart);
		Play.Go(TEXT("ada"),EStage::Admit);
		TestTrue(TEXT("She has a row again"),Count(TEXT("transfers")) == 1 && Count(TEXT("visitors")) == 0);
	}
	{
		// The game gets an update while somebody is away, and things have a new version since.
		FPlay Play(*this);
		Start(Play);
		Play.Go(TEXT("ada"),EStage::Export);
		UnregisterPortable(TEXT("probe_bag"));
		FBags::Join(2,false);
		Play.Policy.Versions.Reset();
		Play.Policy.Prepare = {};
		UseDeclaredTravel(Play.Policy);
		Play.Go(TEXT("ada"),EStage::Return,TEXT("incompatible_projection"));
		UnregisterPortable(TEXT("probe_bag"));
		FBags::Join(2,true);
		Play.Go(TEXT("ada"),EStage::Return);
		const auto Home = Play.Rows(0);
		TestTrue(TEXT("Her ring has been brought up to date"),Play.Has(0,TEXT("ada")) == TEXT("ring") && Bool(*Obj(*Obj(*Obj(*FPlay::Row(*Home,TEXT("transfers"),TEXT("ada")),TEXT("records")),TEXT("ring")),TEXT("data")),TEXT("polished")));
		ThingVersion = 1;
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGJourneyFactTest, "UnrealExtendedSQLGameplay.Rules.Journeys.Facts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGJourneyFactTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Journey;
	FPlay Play(*this);
	if (!Play.bGood) return false;
	auto Define = [&](int32 World, const TCHAR* Gold, const TCHAR* Gems)
	{
		Play.Do(World,FString::Printf(TEXT(R"({"do":[{"do":"rule_fact_define","key":"gold","revision":0,"min":0,%s"travels":"replace"},{"do":"rule_fact_define","key":"gems","revision":0,%s"travels":"replace"},
			{"do":"rule_fact_define","key":"debt","revision":0,"min":0,"travels":"replace"},{"do":"rule_fact_define","key":"badge","revision":0,"travels":"replace"},
			{"do":"rule_fact_define","key":"best_time","revision":0,"default":99,"travels":"min"},{"do":"rule_fact_define","key":"best_catch","revision":0,"default":10,"travels":"max"},
			{"do":"rule_fact_define","key":"first_time","revision":0,"travels":"min"},{"do":"rule_fact_define","key":"title","revision":0,"type":"text","travels":"replace"}]})"),Gold,Gems));
	};
	auto Set = [&](int32 World, const TCHAR* Facts, const TCHAR* More = TEXT("")) { Play.Do(World,FString::Printf(TEXT(R"({"do":"rule_carry_facts","owner":"ada","facts":{%s}%s})"),Facts,More)); };
	auto Sheet = [&](int32 World)
	{
		const auto Root = Play.Rows(World);
		const auto* Facts = FPlay::Row(*Root,TEXT("facts"),TEXT("ada"));
		const auto* Words = FPlay::Row(*Root,TEXT("words"),TEXT("ada"));
		TArray<FString> Out;
		if (Facts) for (const FString& Key : SortedKeys(*Facts)) Out.Add(Key + TEXT(" ") + LexToString(Int(*Facts,Key)));
		if (Words) for (const FString& Key : SortedKeys(*Words)) Out.Add(Str(*Words,Key));
		return FString::Join(Out,TEXT(", "));
	};
	// The harbor allows nobody more than 100 gold. At home nobody has more than 100 gems.
	Define(0,TEXT(""),TEXT("\"max\":100,"));
	Define(1,TEXT("\"max\":100,"),TEXT(""));
	Set(0,TEXT(R"("gold":500,"gems":90,"debt":5,"badge":1)"),TEXT(R"(,"words":{"title":"baker"})"));
	Play.Go(TEXT("ada"),EStage::Depart);
	Play.Go(TEXT("ada"),EStage::Admit);
	TestEqual(TEXT("What fits"),Sheet(1),FString(TEXT("badge 1, debt 5, gems 90, gold 100, baker")));
	Set(1,TEXT(R"("gold":70,"gems":150,"best_time":120,"best_catch":7,"first_time":50)"),TEXT(R"(,"words":{"title":"sailor"},"clear":["badge"])"));
	// At home somebody pays her, and somebody pays more than her debt. A word that changes at home gives way to hers.
	Set(0,TEXT(R"("gold":550,"debt":0)"),TEXT(R"(,"words":{"title":"heir"})"));
	Play.Go(TEXT("ada"),EStage::Export);
	TestEqual(TEXT("Nothing stays"),Sheet(1),FString());
	Set(1,TEXT(R"("gold":0)"));
	const auto Home = Play.Go(TEXT("ada"),EStage::Return);
	// Gold: 500, 30 spent abroad, 50 earned at home. The default time is better than hers, and so is the default catch.
	TestEqual(TEXT("Both worlds count"),Sheet(0),FString(TEXT("debt 0, first_time 50, gems 100, gold 520, sailor")));
	TestTrue(TEXT("The event names what was cut"),Home.Events.ContainsByPredicate([](const FValue& E)
	{
		const auto* Cut = Obj(*E->AsObject(),TEXT("cut"));
		return Str(*E->AsObject(),TEXT("event")) == TEXT("facts_carried") && Cut && Cut->Values.Num() == 1 && Int(*Cut,TEXT("gems")) == 50;
	}));
	// A better one replaces the default, and a worse one does not replace the better one.
	for (const TCHAR* Records : {TEXT(R"("best_time":80,"best_catch":12)"),TEXT(R"("best_time":85,"best_catch":11)")})
	{
		Play.Go(TEXT("ada"),EStage::Depart);
		Play.Go(TEXT("ada"),EStage::Admit);
		Set(1,Records);
		Play.Go(TEXT("ada"),EStage::Export);
		Play.Go(TEXT("ada"),EStage::Return);
		TestEqual(TEXT("The best of both worlds"),Sheet(0),FString(TEXT("best_catch 12, best_time 80, debt 0, first_time 50, gems 100, gold 520, sailor")));
	}
	return !HasAnyErrors();
}

// Random orders of all steps, with three travellers from one world and two from the other. The bags tell what is true.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGJourneyOrderTest, "UnrealExtendedSQLGameplay.Rules.Journeys.AnyOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGJourneyOrderTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Journey;
	using EPlace = FPlay::EPlace;
	FBags Bags;
	// Honest: a journey is only called off before the arrival. Then everything exists exactly once.
	// Lost: the home world calls journeys off at any moment, although the harbor lives on. What was given away there exists in
	// the harbor as well, but at home there is never a second one.
	// Restored: both worlds go back to earlier saves. Nobody is ever kept out.
	enum class EMode : uint8 { Honest, Lost, Restored };
	int32 Trials = 3, First = 0;
	FParse::Value(FCommandLine::Get(),TEXT("ESGJourneyTrials="),Trials);
	FParse::Value(FCommandLine::Get(),TEXT("ESGJourneySeed="),First);
	const TArray<FString> People = {TEXT("ada"),TEXT("bo"),TEXT("cy"),TEXT("dan"),TEXT("eve")}, Things = {TEXT("ring"),TEXT("sword"),TEXT("drum")};
	for (int32 Trial = 0; Trial < 3 * Trials && !HasAnyErrors(); ++Trial)
	{
		const EMode Mode = EMode(Trial % 3);
		FRandomStream Dice(5100 + First + Trial);
		FPlay Play(*this);
		if (!Play.bGood) return false;
		Play.Log.Add(FString::Printf(TEXT("Seed %d, mode %d"),First + Trial,int32(Mode)));
		Play.Do(0,TEXT(R"({"do":[{"do":"probe_put","owner":"ada","things":["ring"]},{"do":"probe_put","owner":"bo","things":["sword"]}]})"));
		Play.Do(1,TEXT(R"({"do":"probe_put","owner":"dan","things":["drum"]})"));
		auto Count = [&](int32 World, const FString& Thing)
		{
			const auto Root = Play.Rows(World);
			int32 N = 0;
			for (const FString& Who : People) N += BagOf(*Root,Who).Contains(Thing);
			return N;
		};
		TMap<FString,int32> Moods, AtHome;
		auto Feels = [&](const FString& Who)
		{
			// Restored worlds have forgotten something, and on the way a mood is in the luggage.
			const EPlace At = Play.Where(Who);
			if (Mode == EMode::Restored || (At != EPlace::AtHome && At != EPlace::Abroad)) return;
			const int64 Mood = MoodOf(*Play.Rows(At == EPlace::AtHome ? Play.Native[Who] : !Play.Native[Who]),Who);
			if (Mood != Moods.FindRef(Who)) Play.Fail(FString::Printf(TEXT("The mood of %s is %lld and not %d"),*Who,Mood,Moods.FindRef(Who)));
		};
		auto Travel = [&](const FString& Who, bool bHomewards)
		{
			ON_SCOPE_EXIT { if (Play.bGood) Feels(Who); };
			const EPlace At = Play.Where(Who);
			if (At == EPlace::AtHome) AtHome.Add(Who,Moods.FindRef(Who));
			if (At == EPlace::AtHome) { if (!bHomewards) Play.Go(Who,EStage::Depart); return; }
			const bool bMayCancel = At == EPlace::WayOut || Mode == EMode::Restored || (Mode == EMode::Lost && Play.Native[Who] == 0);
			if (At == EPlace::Lost || (bMayCancel && Dice.FRand() < (bHomewards ? .5f : .15f)))
			{
				Moods.Add(Who,AtHome.FindRef(Who));
				Play.Go(Who,EStage::Cancel);
			}
			else Play.Go(Who,At == EPlace::WayOut ? EStage::Admit : At == EPlace::Abroad ? EStage::Export : EStage::Return);
		};
		for (int32 Step = 0; Step < 60 && Play.bGood; ++Step)
		{
			++Play.Now;
			const float Roll = Dice.FRand();
			const int32 World = Dice.RandRange(0,1);
			if (Mode == EMode::Restored && Roll < .04f) { if (const int32 Copies = Play.Db[World].Copies.Num()) Play.Load(World,Dice.RandRange(0,Copies - 1)); }
			else if (Mode == EMode::Restored && Roll < .1f) { if (Play.Db[World].Copies.Num() < 4) Play.Save(World); }
			else if (Roll < .5f)
			{
				// Two people who are really in the same place.
				TArray<FString> Here;
				for (const FString& Who : People) if (Play.Where(Who) == (Play.Native[Who] == World ? EPlace::AtHome : EPlace::Abroad)) Here.Add(Who);
				if (Here.Num() < 2) continue;
				const FString From = Here[Dice.RandRange(0,Here.Num() - 1)], To = Here[Dice.RandRange(0,Here.Num() - 1)];
				const auto Mine = BagOf(*Play.Rows(World),From);
				if (From == To || Mine.IsEmpty()) continue;
				const FString Thing = Mine[Dice.RandRange(0,Mine.Num() - 1)];
				// A thing that exists twice is not passed on. No row could tell the two apart.
				if (Count(0,Thing) + Count(1,Thing) == 1) Play.Give(World,From,To,Thing);
			}
			else if (Roll < .6f)
			{
				const FString Who = People[Dice.RandRange(0,People.Num() - 1)];
				const EPlace At = Play.Where(Who);
				if (At != EPlace::AtHome && At != EPlace::Abroad) continue;
				Moods.Add(Who,Dice.RandRange(0,2));
				Play.Log.Add(FString::Printf(TEXT("%s feels %d"),*Who,Moods[Who]));
				Play.Do(At == EPlace::AtHome ? Play.Native[Who] : !Play.Native[Who],FString::Printf(TEXT(R"({"do":"probe_feel","owner":"%s","mood":%d})"),*Who,Moods[Who]));
			}
			else Travel(People[Dice.RandRange(0,People.Num() - 1)],false);
			if (Mode == EMode::Restored) continue;
			for (const FString& Thing : Things)
				if (Count(0,Thing) > 1 || (Mode == EMode::Honest && Count(0,Thing) + Count(1,Thing) > 1)) Play.Fail(TEXT("There is a second ") + Thing);
		}
		// Everybody can always come home.
		for (int32 Round = 0; Round < 12 && Play.bGood; ++Round) for (const FString& Who : People) if (Play.bGood) Travel(Who,true);
		for (const FString& Who : People) if (Play.bGood && Play.Where(Who) != EPlace::AtHome) Play.Fail(Who + TEXT(" does not come home"));
		for (const FString& Thing : Things)
			if (Play.bGood && Mode == EMode::Honest && Count(0,Thing) + Count(1,Thing) != 1) Play.Fail(TEXT("Exactly one ") + Thing);
	}
	return !HasAnyErrors();
}
#endif
