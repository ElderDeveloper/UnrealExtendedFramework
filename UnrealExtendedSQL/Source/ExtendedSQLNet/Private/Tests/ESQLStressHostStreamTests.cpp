// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStressHostWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"

namespace ESQL::HostStress
{
	static const TCHAR* FeedSchema = TEXT("CREATE TABLE feed(id INTEGER PRIMARY KEY,label TEXT NOT NULL,amount INTEGER NOT NULL,")
		TEXT("meta TEXT NOT NULL) STRICT;");
	static const TCHAR* FeedRule = TEXT(R"({
		"table":"feed","version":1,"key":["id"],"columns":["id","label","amount","meta"],
		"audience":{"kind":"everyone"},"column_audiences":{"label":"everyone","amount":"everyone","meta":"everyone"},
		"json_columns":["meta"],"fields":[{"column":"meta","path":["ammo"],"type":"number","audience":"everyone"}],"branch_limits":[]
	})");

	static FString FeedRows(int32 First, int32 Count)
	{
		return FString::Printf(TEXT("WITH RECURSIVE ids(i) AS (VALUES(%d) UNION ALL SELECT i+1 FROM ids WHERE i+1<%d) ")
			TEXT("INSERT INTO feed SELECT i,printf('label_%%06d',i),i,printf('{\"ammo\":%%d}',i) FROM ids;"), First, First + Count);
	}

	// What one frame of play commits. Every kind is an ordinary edit of a table that everybody may see.
	enum class EPlay : uint8 { Numbers, Text, Nested, Rows, Num };
	static const TCHAR* PlayName[] = {TEXT("numbers"), TEXT("text"), TEXT("nested"), TEXT("rows")};

	static TArray<FString> Play(EPlay Kind, int32 Frame, int32 Count, FRandomStream& Random)
	{
		const int32 Id = Random.RandHelper(Count);
		switch (Kind)
		{
		case EPlay::Numbers: return {FString::Printf(TEXT("UPDATE feed SET amount=%d WHERE id=%d"), 100000 + Frame, Id)};
		case EPlay::Text: return {FString::Printf(TEXT("UPDATE feed SET label='edit_%07d' WHERE id=%d"), Frame, Id)};
		case EPlay::Nested: return {FString::Printf(TEXT("UPDATE feed SET meta='{\"ammo\":%d}' WHERE id=%d"), 100000 + Frame, Id)};
		default: return {TEXT("DELETE FROM feed WHERE id=(SELECT min(id) FROM feed)"),
			FString::Printf(TEXT("INSERT INTO feed VALUES(%d,'label_%06d',1,'{\"ammo\":1}')"), 1000000 + Frame, Frame)};
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostPlayTest, "UnrealExtendedSQL.Stress.HostStream.Play",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** A guest that joined once must get small deltas for as long as the world keeps changing. */
bool FESQLStressHostPlayTest::RunTest(const FString&)
{
	using namespace ESQL::HostStress;
	const int32 Seed = Option(TEXT("-ESQLSeed="), 1);
	const int32 Frames = 120 * FMath::Max(1, Option(TEXT("-ESQLScale="), 1));
	bool bPassed = true;
	for (uint8 Index = 0; Index < uint8(EPlay::Num); ++Index)
	{
		const EPlay Kind = EPlay(Index);
		FRandomStream Random(Seed);
		FWorld World;
		const FString Opened = World.Open(FeedSchema + FeedRows(0, 200), {TEXT("feed")});
		auto Policy = MakeShared<FESQLPolicy>();
		if (!TestTrue(TEXT("Open the authority. ") + Opened, Opened.IsEmpty() &&
			Policy->Compile(FeedSchema, {FeedRule}).IsSuccess())) return false;
		FLink Link;
		Link.Policy = Policy;
		Link.Viewer.Player = TEXT("ada");
		if (!Link.Host.Begin(TEXT("scope"), Policy, World.Pin(), Link.Viewer)) return false;
		int64 Joined = 0;
		int32 Frame = 0;
		FString Error;
		for (; Frame < Frames + 100 && Error.IsEmpty(); ++Frame)
		{
			if (!Link.Receive(Frame)) Error = TEXT("transport");
			if (Frame >= 10 && Frame < Frames)
			{
				if (!Joined) Joined = Link.Bytes;
				Error += World.Run(Play(Kind, Frame, 200, Random));
				if (!Link.Host.Publish(Policy, World.Pin(), Link.Viewer)) Error += TEXT("publish");
			}
			if (!Link.Send(Frame)) Error += TEXT("projection");
			if (Frame > Frames && Link.Settled()) break;
		}
		const int64 PerEdit = (Link.Bytes - Joined) / (Frames - 10);
		const FString Where = FString::Printf(TEXT("%s, seed %d, frame %d. %d baselines, %d transactions, %lld bytes per edit. %s"),
			PlayName[Index], Seed, Frame, Link.Baselines.Num(), Link.Applied, PerEdit, *Error);
		AddInfo(Where);
		bPassed &= TestTrue(TEXT("The guest reaches the final cut. ") + Where, Error.IsEmpty() && Link.Settled() && Link.Matches(World.Pin()));
		bPassed &= TestEqual(TEXT("Only the join sends a baseline. ") + Where, Link.Baselines.Num(), 1);
		bPassed &= TestTrue(TEXT("An edit of one row stays small. ") + Where, PerEdit < 200);
	}
	return bPassed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostJoinTest, "UnrealExtendedSQL.Stress.HostStream.BusyJoin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** A view larger than one transport window needs several round trips while others keep playing. */
bool FESQLStressHostJoinTest::RunTest(const FString&)
{
	using namespace ESQL::HostStress;
	const int32 Seed = Option(TEXT("-ESQLSeed="), 1);
	constexpr int32 Count = 3000, Frames = 60;
	bool bPassed = true;
	for (uint8 Index = 0; Index < uint8(EPlay::Num); ++Index)
	{
		const EPlay Kind = EPlay(Index);
		FRandomStream Random(Seed);
		FWorld World;
		const FString Opened = World.Open(FeedSchema + FeedRows(0, Count), {TEXT("feed")});
		auto Policy = MakeShared<FESQLPolicy>();
		if (!TestTrue(TEXT("Open the authority. ") + Opened, Opened.IsEmpty() &&
			Policy->Compile(FeedSchema, {FeedRule}).IsSuccess())) return false;
		FLink Link;
		Link.Policy = Policy;
		Link.Viewer.Player = TEXT("ada");
		if (!Link.Host.Begin(TEXT("scope"), Policy, World.Pin(), Link.Viewer)) return false;
		int32 Frame = 0, JoinedAt = 0;
		FString Error;
		for (; Frame < Frames + 100 && Error.IsEmpty(); ++Frame)
		{
			if (!Link.Receive(Frame)) Error = TEXT("transport");
			if (!JoinedAt && Link.Applied) JoinedAt = Frame;
			if (Frame && Frame < Frames)
			{
				Error += World.Run(Play(Kind, Frame, Count, Random));
				if (!Link.Host.Publish(Policy, World.Pin(), Link.Viewer)) Error += TEXT("publish");
			}
			if (!Link.Send(Frame)) Error += TEXT("projection");
			if (Frame > Frames && Link.Settled()) break;
		}
		const FString Where = FString::Printf(TEXT("%s, seed %d, frame %d. Joined at frame %d after %d baselines and %lld bytes. %s"),
			PlayName[Index], Seed, Frame, JoinedAt, Link.Baselines.Num(), Link.Bytes, *Error);
		AddInfo(Where);
		bPassed &= TestTrue(TEXT("The guest reaches the final cut. ") + Where, Error.IsEmpty() && Link.Settled() && Link.Matches(World.Pin()));
		bPassed &= TestTrue(TEXT("The join completes while the world changes. ") + Where, JoinedAt > 0 && JoinedAt < Frames);
		bPassed &= TestTrue(TEXT("The authority admits at most two baselines in a minute. ") + Where, Link.Baselines.Num() <= 2);
	}
	return bPassed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostRevokeTest, "UnrealExtendedSQL.Stress.HostStream.Revoke",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** Withdraw one row after the first window of a large transfer left. Nothing private follows, and nothing restarts without need. */
bool FESQLStressHostRevokeTest::RunTest(const FString&)
{
	using namespace ESQL::HostStress;
	constexpr int32 Count = 3000;
	const FString Schema = TEXT("CREATE TABLE cache(id INTEGER PRIMARY KEY,owner TEXT NOT NULL,crew TEXT NOT NULL,label TEXT NOT NULL,")
		TEXT("sheet TEXT NOT NULL) STRICT;CREATE INDEX by_owner ON cache(owner);CREATE INDEX by_crew ON cache(crew);");
	const FString Rule = TEXT(R"({
		"table":"cache","version":1,"key":["id"],"columns":["id","label","sheet"],
		"audience":{"kind":"crew","owner_column":"owner","group_columns":{"crew":"crew"}},"column_audiences":{"label":"owner","sheet":"crew"},
		"json_columns":["sheet"],"fields":[{"column":"sheet","path":["open"],"type":"string","audience":"crew"},
			{"column":"sheet","path":["mine"],"type":"string","audience":"owner"}],"branch_limits":[]
	})");
	const TCHAR* Actions[] = {TEXT("UPDATE cache SET crew='ursa' WHERE id={id}"), TEXT("UPDATE cache SET owner='bo' WHERE id={id}"),
		TEXT("UPDATE cache SET id=id+100000,crew='ursa' WHERE id={id}"), TEXT("DELETE FROM cache WHERE id={id}"),
		TEXT("UPDATE cache SET label='new',sheet='{\"open\":\"new\",\"mine\":\"new\"}' WHERE id={id}")};
	const TCHAR* Names[] = {TEXT("row leaves the crew"), TEXT("owner changes"), TEXT("row moves to a hidden key"), TEXT("row is deleted"), TEXT("ordinary edit")};
	auto Policy = MakeShared<FESQLPolicy>();
	if (!TestTrue(TEXT("Compile the crew policy"), Policy->Compile(Schema, {Rule}).IsSuccess())) return false;
	const auto Find = [](const TArray<FLink::FMail>& Mails, const FString& Text)
	{
		// The rows are far shorter than a fragment, so the test picks a row that lies inside one.
		const FTCHARToUTF8 Mark(*Text);
		for (int32 I = 0; I < Mails.Num(); ++I)
			for (int32 At = 29; At + Mark.Length() <= Mails[I].Bytes.Num(); ++At)
				if (!FMemory::Memcmp(Mails[I].Bytes.GetData() + At, Mark.Get(), Mark.Length())) return I;
		return int32(INDEX_NONE);
	};
	for (int32 Action = 0; Action < int32(UE_ARRAY_COUNT(Actions)); ++Action)
		for (const bool bDelta : {false, true})
			for (const bool bSent : {true, false})
			{
				FWorld World;
				const FString Opened = World.Open(Schema + FString::Printf(TEXT("WITH RECURSIVE ids(i) AS (VALUES(0) UNION ALL SELECT i+1 FROM ids WHERE i+1<%d) ")
					TEXT("INSERT INTO cache SELECT i,'ada','orion',printf('label_%%05d',i),printf('{\"open\":\"open_%%05d\",\"mine\":\"mine_%%05d\"}',i,i) FROM ids;"),
					Count), {TEXT("cache")});
				FLink Link;
				Link.Policy = Policy;
				Link.Viewer.Player = TEXT("ada");
				Link.Viewer.Groups.Add(TEXT("crew"), TEXT("orion"));
				const FString Where = FString::Printf(TEXT("%s, %s, its bytes %s"), Names[Action], bDelta ? TEXT("delta") : TEXT("baseline"),
					bSent ? TEXT("already left") : TEXT("are still here"));
				if (!TestTrue(Where + TEXT(". Join. ") + Opened, Opened.IsEmpty() && Link.Host.Begin(TEXT("scope"), Policy, World.Pin(), Link.Viewer))) return false;
				if (bDelta)
				{
					Link.Latency = 0;
					for (int32 Turn = 0; Turn < 100 && !Link.Settled(); ++Turn)
						if (!Link.Send(0) || !Link.Receive(0) || !Await(Link.Host)) return false;
					if (!World.Run({TEXT("UPDATE cache SET label=replace(label,'label','again'),sheet=replace(sheet,'_','=')")}).IsEmpty() ||
						!Link.Host.Publish(Policy, World.Pin(), Link.Viewer)) return false;
				}
				Link.Latency = 1000;
				if (!Link.Send(0) || Link.Down.IsEmpty() || Link.Host.Idle()) return false;
				const int64 Stream = Link.Host.Stream();
				int32 Id = INDEX_NONE;
				const auto Marks = [&](int32 Row)
				{
					const TCHAR Sign = bDelta ? TEXT('=') : TEXT('_');
					return TArray<FString>{FString::Printf(TEXT("%s_%05d"), bDelta ? TEXT("again") : TEXT("label"), Row),
						FString::Printf(TEXT("mine%c%05d"), Sign, Row), FString::Printf(TEXT("open%c%05d"), Sign, Row)};
				};
				for (int32 Row = 0; Row < Count && Id == INDEX_NONE; ++Row)
				{
					int32 Found = 0;
					for (const auto& Mark : Marks(Row)) Found += Find(Link.Down, Mark) != INDEX_NONE;
					if (Found == (bSent ? 3 : 0)) Id = Row;
				}
				if (!TestTrue(Where + TEXT(". Find a row"), Id != INDEX_NONE)) return false;
				const int32 First = Link.Down.Num();
				if (!World.Run({FString(Actions[Action]).Replace(TEXT("{id}"), *LexToString(Id))}).IsEmpty() || !Link.Host.Publish(Policy, World.Pin(), Link.Viewer) ||
					!Await(Link.Host)) return false;
				const bool bEdit = Action == int32(UE_ARRAY_COUNT(Actions)) - 1;
				TestEqual(Where + TEXT(". Restart"), Link.Host.Stream() != Stream, !bSent && !bEdit);
				// Release the window and collect everything that leaves from now on.
				TArray<FLink::FMail> Later;
				for (int32 Turn = 0; Turn < 200 && !(Link.Down.IsEmpty() && Link.Host.Idle()); ++Turn)
				{
					for (auto& Mail : Link.Down) Mail.Due = 0;
					Link.Latency = 0;
					if (!Link.Receive(0) || !Link.Send(0)) return TestTrue(Where + TEXT(". Transport"), false);
					Later.Append(Link.Down);
				}
				if (!bSent && !bEdit)
				{
					const auto Private = Marks(Id);
					for (int32 I = 0; I < 3; ++I)
						if (Action != 1 || I < 2) TestEqual(Where + TEXT(". No revoked text follows: ") + Private[I], Find(Later, Private[I]), int32(INDEX_NONE));
				}
				TestTrue(Where + FString::Printf(TEXT(". The guest reaches the final cut after %d and %d packets"), First, Later.Num()),
					Link.Settled() && Link.Matches(World.Pin()));
			}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostCutsTest, "UnrealExtendedSQL.Stress.HostStream.CutEverywhere",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** Lose the connection after every single message, for every order of a join, a leave and two transfers. */
bool FESQLStressHostCutsTest::RunTest(const FString&)
{
	using namespace ESQL::HostStress;
	const FString Schema = TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,crew TEXT,credits INTEGER) STRICT;")
		TEXT("CREATE TABLE crate(id INTEGER PRIMARY KEY,holder TEXT,crew TEXT,label TEXT) STRICT;")
		TEXT("CREATE INDEX by_holder ON crate(holder);CREATE INDEX by_crew ON crate(crew);");
	const FString Pilot = TEXT(R"({"table":"pilot","version":1,"key":["id"],"columns":["id","crew","credits"],
		"audience":{"kind":"everyone","owner_column":"id"},"column_audiences":{"crew":"everyone","credits":"owner"},
		"json_columns":[],"fields":[],"branch_limits":[]})");
	const FString Crate = TEXT(R"({"table":"crate","version":1,"key":["id"],"columns":["id","holder","label"],
		"audience":{"kind":"crew","owner_column":"holder","group_columns":{"crew":"crew"}},
		"column_audiences":{"holder":"everyone","label":"owner"},"json_columns":[],"fields":[],"branch_limits":[]})");
	const TCHAR* Events[] = {TEXT("UPDATE pilot SET crew=NULL WHERE id='bo'"), TEXT("UPDATE pilot SET crew='orion' WHERE id='mina'"),
		TEXT("UPDATE crate SET holder='bo' WHERE id=1"), TEXT("UPDATE crate SET crew='zenith' WHERE id=2")};
	const TCHAR* Players[] = {TEXT("ada"), TEXT("bo"), TEXT("mina")};
	auto Policy = MakeShared<FESQLPolicy>();
	if (!TestTrue(TEXT("Compile the crew policies"), Policy->Compile(Schema, {Pilot, Crate}).IsSuccess())) return false;
	const auto SameRows = [](const FESQLProjection& A, const FESQLProjection& B)
	{
		if (A.Num() != B.Num()) return false;
		for (const auto& Row : A)
			if (!B.ContainsByPredicate([&](const auto& Each) { return Each.Table.Equals(Row.Table) && Each.Key == Row.Key &&
				Each.Shown == Row.Shown && Each.Values == Row.Values; })) return false;
		return true;
	};
	int32 Runs = 0, Resumed = 0;
	TArray<int32> Order{0, 1, 2, 3};
	for (int32 Permutation = 0; Permutation < 24; ++Permutation)
	{
		// The n-th order of the four events.
		TArray<int32> Left{0, 1, 2, 3};
		int32 Rest = Permutation;
		for (int32 I = 0; I < 4; ++I)
		{
			const int32 Base = I == 0 ? 6 : I == 1 ? 2 : 1;
			Order[I] = Left[Rest / Base];
			Left.RemoveAt(Rest / Base);
			Rest %= Base;
		}
		FWorld World;
		if (!World.Open(Schema + TEXT("INSERT INTO pilot VALUES('ada','orion',1),('bo','orion',2),('mina','zenith',3);")
			TEXT("INSERT INTO crate VALUES(1,'ada','orion','one'),(2,'bo','orion','two'),(3,'mina','zenith','three');"),
			{TEXT("pilot"), TEXT("crate")}).IsEmpty()) return false;
		TArray<TSharedRef<const FESQLResidentCut>> Cuts;
		TArray<FESQLViewer> Viewers[3];
		TArray<FESQLProjection> Views[3];
		for (int32 Stage = 0; Stage <= 4; ++Stage)
		{
			if (Stage && !World.Run({Events[Order[Stage - 1]]}).IsEmpty()) return false;
			Cuts.Add(World.Pin());
			for (int32 Who = 0; Who < 3; ++Who)
			{
				auto& Viewer = Viewers[Who].AddDefaulted_GetRef();
				Viewer.Player = Players[Who];
				const auto* Row = World.Session->FindRow(TEXT("pilot"), FESQLKey({FESQLValue::Text(Players[Who])}));
				Viewer.Groups.Add(TEXT("crew"), (*Row)[1].TextValue);
				if (!Policy->ProjectPinned(*Cuts.Last(), Viewer, Views[Who].AddDefaulted_GetRef()).IsSuccess()) return false;
			}
		}
		for (int32 Who = 0; Who < 3; ++Who)
			for (const bool bHurry : {false, true})
			{
				// The first run counts the messages of an undisturbed session.
				int32 Total = MAX_int32;
				for (int32 CutAt = MAX_int32, Next = 1; CutAt == MAX_int32 || CutAt <= Total; CutAt = Next++)
				{
					FESQLHostStream Host;
					FESQLStreamClient Guest;
					TArray<TArray<uint8>> Down, Up;
					int32 Messages = 0, Stage = 0, Reached = 0;
					FString Error;
					++Runs;
					const auto Pass = [&](int32 Limit)
					{
						// One message at a time, replies first, until the link is quiet.
						for (; Limit > 0 && Error.IsEmpty(); --Limit)
						{
							TArray<uint8> Packet;
							if (!Await(Host)) Error = TEXT("projection");
							while (Host.Pop(Packet)) Down.Add(Packet);
							if (Down.IsEmpty() && Up.IsEmpty()) return;
							if (!Up.IsEmpty())
							{
								if (!Host.Acknowledge(Up[0])) Error = TEXT("reply");
								Up.RemoveAt(0);
							}
							else
							{
								TArray<uint8> Receipt, Confirmation;
								const auto Bytes = Down[0];
								Down.RemoveAt(0);
								if (!Guest.Receive(Bytes, [&](const FESQLProjection& Rows)
									{
										int32 Found = Reached;
										while (Found <= Stage && !SameRows(Rows, Views[Who][Found])) ++Found;
										if (Found > Stage) Error = TEXT("no published view");
										Reached = Found;
										return true;
									}, Receipt, Confirmation)) Error = TEXT("packet");
								if (!Receipt.IsEmpty()) Up.Add(MoveTemp(Receipt));
								if (!Confirmation.IsEmpty()) Up.Add(MoveTemp(Confirmation));
							}
							if (++Messages != CutAt) continue;
							Down.Reset();
							Up.Reset();
							Guest.Disconnect();
							if (!Host.Begin(TEXT("scope"), Policy, Cuts[Stage], Viewers[Who][Stage], Guest.Stream(), Guest.Applied(), 1) ||
								!Await(Host)) Error = TEXT("resume");
							if (!Host.IsBaseline()) ++Resumed;
						}
					};
					if (!Host.Begin(TEXT("scope"), Policy, Cuts[0], Viewers[Who][0])) return false;
					Pass(bHurry ? 1 : MAX_int32);
					for (Stage = 1; Stage <= 4 && Error.IsEmpty(); ++Stage)
					{
						if (!Host.Publish(Policy, Cuts[Stage], Viewers[Who][Stage])) Error = TEXT("publish");
						Pass(bHurry ? 1 : MAX_int32);
					}
					Stage = 4;
					Pass(MAX_int32);
					if (CutAt == MAX_int32) Total = Messages;
					if (Error.IsEmpty() && (!Host.Idle() || Guest.Stale() || Host.UnansweredCount() || !SameRows(Guest.Rows(), Views[Who][4])))
						Error = TEXT("final view");
					if (!TestTrue(FString::Printf(TEXT("Order %d%d%d%d, viewer %s, %s, cut after message %d of %d. %s"), Order[0], Order[1], Order[2], Order[3],
						Players[Who], bHurry ? TEXT("in flight") : TEXT("settled"), CutAt, Total, *Error), Error.IsEmpty())) return false;
				}
			}
	}
	AddInfo(FString::Printf(TEXT("%d sessions, %d cuts continued with a catch-up instead of a baseline"), Runs, Resumed));
	return TestTrue(TEXT("Some cuts resume from the confirmed state"), Resumed > 0);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostHiddenTest, "UnrealExtendedSQL.Stress.HostStream.HiddenHistory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** Two worlds hold the same visible rows at every step. Only one of them also has rows and cells the guest may not see. */
bool FESQLStressHostHiddenTest::RunTest(const FString&)
{
	using namespace ESQL::HostStress;
	const int32 Seed = Option(TEXT("-ESQLSeed="), 1);
	const int32 Steps = 200 * FMath::Max(1, Option(TEXT("-ESQLScale="), 1));
	const FString Schema = TEXT("CREATE TABLE crate(id INTEGER PRIMARY KEY,owner TEXT,amount INTEGER,note TEXT) STRICT;")
		TEXT("CREATE INDEX by_owner ON crate(owner);");
	const FString Rule = TEXT(R"({
		"table":"crate","version":1,"key":["id"],"columns":["id","amount"],
		"audience":{"kind":"owner","owner_column":"owner"},"column_audiences":{"amount":"owner"},
		"json_columns":[],"fields":[],"branch_limits":[]
	})");
	auto Policy = MakeShared<FESQLPolicy>();
	if (!TestTrue(TEXT("Compile the owner policy"), Policy->Compile(Schema, {Rule}).IsSuccess())) return false;
	// A project may also copy the rows out of the store and publish the copies.
	for (const bool bCopied : {false, true})
	{
		FRandomStream Random(Seed);
		FWorld Plain, Busy;
		// Many rows of somebody else must not show either, whatever the store does with a table of that size.
		if (!TestTrue(TEXT("Open both worlds"), Plain.Open(Schema, {TEXT("crate")}).IsEmpty() &&
			Busy.Open(Schema + TEXT("WITH RECURSIVE ids(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM ids WHERE i<3000) ")
				TEXT("INSERT INTO crate SELECT 9000000+i,'bo',i,'secret' FROM ids;"), {TEXT("crate")}).IsEmpty())) return false;
		FLink Guests[2], Late[2];
		FWorld* Worlds[2] = {&Plain, &Busy};
		for (auto* Set : {&Guests, &Late})
			for (auto& Link : *Set)
			{
				Link.Policy = Policy;
				Link.Viewer.Player = TEXT("ada");
				Link.Latency = 0;
			}
		TArray<int64> Mine;
		TArray<int32> Theirs;
		int32 NextId = 1;
		const auto Cut = [bCopied](const FWorld& World)
		{
			if (!bCopied) return World.Pin();
			auto Copy = MakeShared<FESQLResidentCut>();
			verify(World.Session->CaptureResidents(World.Tables, Copy->Images));
			return TSharedRef<const FESQLResidentCut>(Copy);
		};
		for (int32 Step = 0; Step < (bCopied ? Steps / 2 : Steps); ++Step)
		{
			TArray<FString> Shared, Private;
			const int32 Edits = Random.RandRange(1, 6);
			for (int32 Edit = 0; Edit < Edits; ++Edit)
			{
				if (Mine.Num() < 40 || Random.FRand() < .4f)
				{
					// Some keys share their hash with another visible key, so the order inside a bucket cannot rest on it alone.
					const int64 Twin = Mine.IsEmpty() || Random.FRand() < .7f ? 0 : Mine[Random.RandHelper(Mine.Num())] + 4294967273LL;
					Mine.Add(!Twin || Mine.Contains(Twin) ? NextId++ : Twin);
					Shared.Add(FString::Printf(TEXT("INSERT INTO crate VALUES(%lld,'ada',%d,'plain')"), Mine.Last(), Random.RandHelper(1000)));
				}
				else if (Random.FRand() < .5f)
				{
					const int32 At = Random.RandHelper(Mine.Num());
					Shared.Add(FString::Printf(TEXT("DELETE FROM crate WHERE id=%lld"), Mine[At]));
					Mine.RemoveAt(At);
				}
				else Shared.Add(FString::Printf(TEXT("UPDATE crate SET amount=%d WHERE id=%lld"), Random.RandHelper(1000), Mine[Random.RandHelper(Mine.Num())]));
				// The keys of somebody else's rows come from another range, so no visible key shows a gap.
				if (Theirs.Num() < 40 || Random.FRand() < .4f)
				{
					Theirs.Add(1000000 + NextId++ * 7);
					Private.Add(FString::Printf(TEXT("INSERT INTO crate VALUES(%d,'bo',%d,'secret')"), Theirs.Last(), Random.RandHelper(1000)));
				}
				else
				{
					const int32 At = Random.RandHelper(Theirs.Num());
					Private.Add(FString::Printf(TEXT("DELETE FROM crate WHERE id=%d"), Theirs[At]));
					Theirs.RemoveAt(At);
				}
				Private.Add(FString::Printf(TEXT("UPDATE crate SET note='hidden_%d' WHERE owner='ada'"), Step));
			}
			// The hidden work commits first, then a visible commit that both worlds share.
			if (const FString Error = Busy.Run(Private); !TestTrue(TEXT("Hidden commit. ") + Error, Error.IsEmpty())) return false;
			if (Step)
			{
				auto& Link = Guests[1];
				const int64 Before = Link.Bytes;
				if (!TestTrue(FString::Printf(TEXT("Seed %d, step %d. A hidden commit sends nothing"), Seed, Step),
					Link.Host.Publish(Policy, Cut(Busy), Link.Viewer) && Link.Send(Step) && Link.Bytes == Before && Link.Host.Idle())) return false;
			}
			const bool bJoin = Step % 10 == 9;
			TArray<TArray<uint8>> Sent[2];
			for (int32 Side = 0; Side < 2; ++Side)
			{
				if (const FString Error = Worlds[Side]->Run(Shared); !TestTrue(TEXT("Visible commit. ") + Error, Error.IsEmpty())) return false;
				const auto Now = Cut(*Worlds[Side]);
				auto& Link = Guests[Side];
				if (Step ? !Link.Host.Publish(Policy, Now, Link.Viewer) : !Link.Host.Begin(TEXT("scope"), Policy, Now, Link.Viewer)) return false;
				if (bJoin && !Late[Side].Host.Begin(FString::Printf(TEXT("late_%d"), Step), Policy, Now, Link.Viewer)) return false;
				for (auto* Each : {&Link, &Late[Side]})
				{
					for (int32 Turn = 0; Turn < 100; ++Turn)
					{
						if (!Each->Send(Step)) return false;
						for (const auto& Mail : Each->Down) Sent[Side].Add(Mail.Bytes);
						if (!Each->Receive(Step) || !Await(Each->Host)) return false;
						if (Each->Down.IsEmpty() && Each->Up.IsEmpty()) break;
					}
				}
				if (!TestTrue(FString::Printf(TEXT("Seed %d, step %d. World %d reaches its guest"), Seed, Step, Side),
					Link.Matches(Now) && (!bJoin || Late[Side].Matches(Now)))) return false;
			}
			if (!TestTrue(FString::Printf(TEXT("Seed %d, step %d%s%s. Hidden rows change no byte. %d and %d packets"), Seed, Step,
					bCopied ? TEXT(", copied rows") : TEXT(""),
				bJoin ? TEXT(" with a late join") : TEXT(""), Sent[0].Num(), Sent[1].Num()), Sent[0] == Sent[1])) break;
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostGrowthTest, "UnrealExtendedSQL.Stress.HostStream.Growth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** Hidden rows grow a table until the store splits its buckets many times, and then most of them leave again. A guest that
 * sees a few rows must not notice. A guest that sees many must keep every one of them through all splits. */
bool FESQLStressHostGrowthTest::RunTest(const FString&)
{
	using namespace ESQL::HostStress;
	const int32 Seed = Option(TEXT("-ESQLSeed="), 1);
	FRandomStream Random(Seed);
	const FString Schema = TEXT("CREATE TABLE crate(id INTEGER PRIMARY KEY,owner TEXT,amount INTEGER) STRICT;CREATE INDEX by_owner ON crate(owner);")
		TEXT("CREATE TABLE part(id INTEGER PRIMARY KEY,crate INTEGER,label TEXT) STRICT;CREATE INDEX by_crate ON part(crate);");
	const FString Crate = TEXT(R"({"table":"crate","version":1,"key":["id"],"columns":["id","amount"],"audience":{"kind":"owner","owner_column":"owner"},
		"column_audiences":{"amount":"owner"},"json_columns":[],"fields":[],"branch_limits":[]})");
	const FString Part = TEXT(R"({"table":"part","version":1,"key":["id"],"columns":["id","label"],"audience":{"kind":"same_as","table":"crate","column":"crate"},
		"column_audiences":{"label":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]})");
	auto Policy = MakeShared<FESQLPolicy>();
	FWorld Plain, Busy;
	if (!TestTrue(TEXT("Open both worlds"), Policy->Compile(Schema, {Crate, Part}).IsSuccess() &&
		Plain.Open(Schema, {TEXT("crate"), TEXT("part")}).IsEmpty() && Busy.Open(Schema, {TEXT("crate"), TEXT("part")}).IsEmpty())) return false;
	FWorld* Worlds[] = {&Plain, &Busy};
	FLink Few[2], Many;
	for (auto* Link : {&Few[0], &Few[1], &Many})
	{
		Link->Policy = Policy;
		Link->Latency = 0;
		Link->Viewer.Player = Link == &Many ? TEXT("cy") : TEXT("ada");
	}
	const auto Settle = [](FLink& Link, TArray<TArray<uint8>>* Sent = nullptr)
	{
		for (int32 Turn = 0; Turn < 5000; ++Turn)
		{
			if (!Link.Send(0)) return false;
			if (Sent) for (const auto& Mail : Link.Down) Sent->Add(Mail.Bytes);
			if (!Link.Receive(0) || !Await(Link.Host)) return false;
			if (Link.Settled()) return true;
		}
		return false;
	};
	// Check the large view against the world itself, not against another projection.
	const auto Complete = [&](const FLink& Link, const TCHAR* Owner)
	{
		TArray<FESQLTableImage> Images;
		if (!Busy.Session->CaptureResidents(Busy.Tables, Images)) return FString(TEXT("capture"));
		TMap<int64, int64> Crates;
		TMap<int64, FString> Parts;
		for (const auto& Row : Images[0].Rows) if (Row[1].TextValue == Owner) Crates.Add(Row[0].IntegerValue, Row[2].IntegerValue);
		for (const auto& Row : Images[1].Rows) if (Crates.Contains(Row[1].IntegerValue)) Parts.Add(Row[0].IntegerValue, Row[2].TextValue);
		for (const auto& Row : Link.Guest.Rows())
		{
			const int64 Id = Row.Key.Parts[0].IntegerValue;
			const bool bCrate = Row.Table == TEXT("crate");
			const auto* Amount = bCrate ? Crates.Find(Id) : nullptr;
			const auto* Label = bCrate ? nullptr : Parts.Find(Id);
			if (bCrate ? !Amount || *Amount != Row.Values[1].IntegerValue : !Label || *Label != Row.Values[1].TextValue)
				return FString::Printf(TEXT("%s %lld is wrong"), *Row.Table, Id);
		}
		return Link.Guest.Rows().Num() == Crates.Num() + Parts.Num() ? FString() : FString::Printf(TEXT("%d rows instead of %d"),
			Link.Guest.Rows().Num(), Crates.Num() + Parts.Num());
	};
	int32 Hidden = 0, NextId = 1, Largest = 0;
	// Two of three hidden crates belong to cy, so that view stays below the limit of one projection.
	const int32 Targets[] = {60, 1000, 2030, 2060, 2100, 4090, 4200, 8180, 8220, 9000, 6000, 2000, 40, 3000, 0};
	for (int32 Step = 0; Step < int32(UE_ARRAY_COUNT(Targets)); ++Step)
	{
		const int32 Target = Targets[Step];
		TArray<FString> Private;
		if (Target > Hidden)
		{
			Private.Add(FString::Printf(TEXT("WITH RECURSIVE ids(i) AS (VALUES(%d) UNION ALL SELECT i+1 FROM ids WHERE i+1<%d) INSERT INTO crate ")
				TEXT("SELECT 5000000+i*13,CASE i%%3 WHEN 0 THEN 'bo' ELSE 'cy' END,i FROM ids"), Hidden, Target));
			Private.Add(FString::Printf(TEXT("INSERT INTO part SELECT id+1,id,'part_'||amount FROM crate WHERE owner<>'ada' AND amount>=%d AND amount%%7=0"), Hidden));
		}
		else
		{
			Private.Add(FString::Printf(TEXT("DELETE FROM part WHERE crate IN (SELECT id FROM crate WHERE owner<>'ada' AND amount>=%d)"), Target));
			Private.Add(FString::Printf(TEXT("DELETE FROM crate WHERE owner<>'ada' AND amount>=%d"), Target));
		}
		Hidden = Target;
		Largest = FMath::Max(Largest, Target);
		const FString Where = FString::Printf(TEXT("Seed %d, %d hidden crates at step %d"), Seed, Hidden, Step);
		if (const FString Error = Busy.Run(Private); !TestTrue(Where + TEXT(". ") + Error, Error.IsEmpty())) return false;
		{
			const auto Cut = Busy.Pin();
			if (Step)
			{
				const int64 Before = Few[1].Bytes;
				if (!TestTrue(Where + TEXT(". The table changes its size without a byte for the small view"),
					Few[1].Host.Publish(Policy, Cut, Few[1].Viewer) && Few[1].Send(0) && Few[1].Bytes == Before && Few[1].Host.Idle())) return false;
			}
			if (Step ? !Many.Host.Publish(Policy, Cut, Many.Viewer) : !Many.Host.Begin(TEXT("many"), Policy, Cut, Many.Viewer)) return false;
			const bool bSettled = Settle(Many);
			const FString Wrong = Complete(Many, TEXT("cy"));
			if (!TestTrue(Where + TEXT(". The large view is complete. ") + Wrong, bSettled && Wrong.IsEmpty() && Many.Matches(Cut))) return false;
		}
		// A visible commit that both worlds share, then a late join.
		TArray<FString> Shared;
		for (int32 I = 0; I < 5; ++I)
		{
			Shared.Add(FString::Printf(TEXT("INSERT INTO crate VALUES(%d,'ada',%d)"), NextId, Random.RandHelper(1000)));
			Shared.Add(FString::Printf(TEXT("INSERT INTO part VALUES(%d,%d,'mine_%d')"), NextId, NextId, Random.RandHelper(1000)));
			++NextId;
		}
		if (Step) Shared.Add(FString::Printf(TEXT("DELETE FROM crate WHERE id=%d"), Random.RandRange(1, NextId - 6)));
		Shared.Add(FString::Printf(TEXT("UPDATE crate SET amount=%d WHERE owner='ada' AND id%%3=%d"), Random.RandHelper(1000), Step % 3));
		TArray<TArray<uint8>> Sent[2];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			if (const FString Error = Worlds[Side]->Run(Shared); !TestTrue(Where + TEXT(". ") + Error, Error.IsEmpty())) return false;
			const auto Cut = Worlds[Side]->Pin();
			FLink Late;
			Late.Policy = Policy;
			Late.Latency = 0;
			Late.Viewer = Few[Side].Viewer;
			if (Step ? !Few[Side].Host.Publish(Policy, Cut, Few[Side].Viewer) : !Few[Side].Host.Begin(TEXT("few"), Policy, Cut, Few[Side].Viewer)) return false;
			if (!TestTrue(Where + TEXT(". The small views settle"), Settle(Few[Side], &Sent[Side]) && Few[Side].Matches(Cut) &&
				Late.Host.Begin(TEXT("late"), Policy, Cut, Late.Viewer) && Settle(Late, &Sent[Side]) && Late.Matches(Cut))) return false;
		}
		if (!TestTrue(Where + TEXT(". Both worlds send the same bytes"), Sent[0] == Sent[1])) return false;
	}
	return TestTrue(TEXT("The table grew past 8,192 rows"), Largest > 8192);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostPoliciesTest, "UnrealExtendedSQL.Stress.HostStream.PolicyChange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** A direct user of the host stream hands over other compiled policies while batches are in flight: the same documents
 * again, other rules for the same columns, fewer columns, other tables and fewer tables. The stream may refuse a layout
 * that it cannot compare. If it accepts one, the guest must end with exactly the view of the newest policy. */
bool FESQLStressHostPoliciesTest::RunTest(const FString&)
{
	using namespace ESQL::HostStress;
	const FString Schema = TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,crew TEXT,credits INTEGER) STRICT;")
		TEXT("CREATE TABLE crate(id INTEGER PRIMARY KEY,holder TEXT,label TEXT) STRICT;CREATE INDEX by_holder ON crate(holder);")
		TEXT("CREATE TABLE part(id INTEGER PRIMARY KEY,crate INTEGER,label TEXT) STRICT;CREATE INDEX by_crate ON part(crate);");
	const FString Pilot = TEXT(R"({"table":"pilot","version":1,"key":["id"],"columns":["id","crew","credits"],"audience":{"kind":"everyone","owner_column":"id"},
		"column_audiences":{"crew":"everyone","credits":"owner"},"json_columns":[],"fields":[],"branch_limits":[]})");
	const FString Crate = TEXT(R"({"table":"crate","version":1,"key":["id"],"columns":["id","holder","label"],"audience":{"kind":"everyone","owner_column":"holder"},
		"column_audiences":{"holder":"everyone","label":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]})");
	const FString Private = Crate.Replace(TEXT("\"label\":\"everyone\""), TEXT("\"label\":\"owner\""));
	const FString Narrow = TEXT(R"({"table":"crate","version":1,"key":["id"],"columns":["id","label"],"audience":{"kind":"everyone"},
		"column_audiences":{"label":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]})");
	const FString Part = TEXT(R"({"table":"part","version":1,"key":["id"],"columns":["id","label"],"audience":{"kind":"same_as","table":"crate","column":"crate"},
		"column_audiences":{"label":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]})");
	const TArray<FString> Documents[] = {{Pilot, Crate}, {Pilot, Crate}, {Pilot, Private}, {Pilot, Narrow}, {Crate, Part}, {Pilot}, {Pilot, Crate, Part}};
	TArray<TSharedPtr<FESQLPolicy>> Policies;
	for (const auto& Each : Documents)
		if (!TestTrue(TEXT("Compile every policy"), Policies.Add_GetRef(MakeShared<FESQLPolicy>())->Compile(Schema, Each).IsSuccess())) return false;
	const int32 FirstSeed = Option(TEXT("-ESQLSeed="), 1), Scale = Option(TEXT("-ESQLScale="), 1);
	int32 Refused = 0, Compared = 0, Changes = 0;
	for (int32 Seed = FirstSeed; Seed < FirstSeed + 4 * Scale; ++Seed)
	{
		FRandomStream Random(Seed);
		FWorld World;
		if (!World.Open(Schema + TEXT("INSERT INTO pilot VALUES('ada','orion',1),('bo','orion',2),('mina','zenith',3);")
			TEXT("WITH RECURSIVE ids(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM ids WHERE i<120) INSERT INTO crate SELECT i,CASE i%3 WHEN 0 THEN 'ada' ELSE 'bo' END,printf('%080d',i) FROM ids;")
			TEXT("INSERT INTO part SELECT id*10,id,'p'||id FROM crate WHERE id%2=0;"), {TEXT("pilot"), TEXT("crate"), TEXT("part")}).IsEmpty()) return false;
		FLink Link;
		Link.Latency = 1;
		Link.Viewer.Player = TEXT("ada");
		int32 Current = 0;
		const auto Join = [&](int64 Stream, int64 Batch)
		{
			Link.Down.Reset();
			Link.Up.Reset();
			Link.Policy = Policies[Current];
			return Link.Host.Begin(TEXT("scope"), Policies[Current].ToSharedRef(), World.Pin(), Link.Viewer, Stream, Batch, 1);
		};
		if (!Join(0, 0)) return false;
		int32 Frame = 0;
		for (int32 Step = 0; Step < 300; ++Step)
		{
			const FString Where = FString::Printf(TEXT("Seed %d, step %d, policy %d"), Seed, Step, Current);
			const int32 Id = Random.RandRange(1, 140);
			FString Sql;
			switch (Random.RandHelper(5))
			{
			case 0: Sql = FString::Printf(TEXT("UPDATE crate SET label=printf('%%080d',%d) WHERE id=%d"), Random.RandHelper(1000000), Id); break;
			case 1: Sql = FString::Printf(TEXT("UPDATE crate SET holder=CASE holder WHEN 'ada' THEN 'bo' ELSE 'ada' END WHERE id=%d"), Id); break;
			case 2: Sql = FString::Printf(TEXT("DELETE FROM crate WHERE id=%d"), Id); break;
			case 3: Sql = FString::Printf(TEXT("INSERT OR IGNORE INTO crate VALUES(%d,'ada','again')"), Id); break;
			default: Sql = FString::Printf(TEXT("UPDATE pilot SET credits=%d WHERE id='ada'"), Random.RandHelper(1000)); break;
			}
			if (const FString Error = World.Run({Sql}); !TestTrue(Where + TEXT(". ") + Error, Error.IsEmpty())) return false;
			if (!Random.RandHelper(3))
			{
				Current = Random.RandHelper(Policies.Num());
				++Changes;
			}
			const auto Policy = Policies[Current].ToSharedRef();
			Link.Policy = Policy;
			if (!Random.RandHelper(12))
			{
				Link.Guest.Disconnect();
				if (!TestTrue(Where + TEXT(". Reconnect with this policy"), Join(Link.Guest.Stream(), Link.Guest.Applied()))) return false;
			}
			else if (!Link.Host.Publish(Policy, World.Pin(), Link.Viewer) || !Await(Link.Host))
			{
				// Refused. The channel closes then, and the guest comes back.
				++Refused;
				Link.Guest.Disconnect();
				if (!TestTrue(Where + TEXT(". Reconnect after a refusal"), Join(Link.Guest.Stream(), Link.Guest.Applied()))) return false;
			}
			const bool bSettle = !Random.RandHelper(4);
			for (int32 Turn = 0; Turn < (bSettle ? 1000 : 1); ++Turn, ++Frame)
			{
				if (!TestTrue(Where + TEXT(". The link stays valid"), Link.Send(Frame) && Link.Receive(Frame))) return false;
				if (Turn > 1 && Link.Settled()) break;
			}
			if (!bSettle) continue;
			++Compared;
			if (!TestTrue(Where + TEXT(". The guest holds the view of the newest policy"), Await(Link.Host) && Link.Settled() && Link.Matches(World.Pin()))) return false;
		}
	}
	AddInfo(FString::Printf(TEXT("%d policy changes, %d refused, %d settled views compared"), Changes, Refused, Compared));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostWorkTest, "UnrealExtendedSQL.Stress.HostStream.Work",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** Count the rows that a project's audience rule sees. The work must follow the change, not the size of the world. */
bool FESQLStressHostWorkTest::RunTest(const FString&)
{
	using namespace ESQL::HostStress;
	constexpr int32 Count = 4096, Viewers = 8;
	const FString Schema = TEXT("CREATE TABLE unit(id INTEGER PRIMARY KEY,team INTEGER NOT NULL,hp INTEGER NOT NULL) STRICT;");
	const FString Rule = TEXT(R"({
		"table":"unit","version":1,"key":["id"],"columns":["id","hp"],
		"audience":{"kind":"custom","rule":{"id":"team","version":1,"inputs":["team"]}},
		"column_audiences":{"hp":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]
	})");
	auto Visits = MakeShared<TAtomic<int32>>(0);
	FESQLAudienceRule Audience;
	Audience.Id = TEXT("team");
	Audience.Version = 1;
	Audience.Inputs = {TEXT("team")};
	Audience.Allows = [Visits](const FESQLViewer& Viewer, TConstArrayView<FESQLValue> Inputs)
	{
		++*Visits;
		return Inputs[0].IntegerValue == FCString::Atoi(*Viewer.Player) % 2;
	};
	auto Policy = MakeShared<FESQLPolicy>();
	FWorld World;
	const FString Opened = World.Open(Schema + FString::Printf(TEXT("WITH RECURSIVE ids(i) AS (VALUES(0) UNION ALL SELECT i+1 FROM ids ")
		TEXT("WHERE i+1<%d) INSERT INTO unit SELECT i,i%%2,100 FROM ids;"), Count), {TEXT("unit")});
	if (!TestTrue(TEXT("Open the world. ") + Opened, Opened.IsEmpty() && Policy->Compile(Schema, {Rule}, {Audience}).IsSuccess())) return false;
	TArray<FLink> Links;
	Links.SetNum(Viewers);
	const auto Exchange = [&](int32 Frame)
	{
		for (auto& Link : Links)
			for (int32 Turn = 0; Turn < 100; ++Turn)
			{
				if (!Link.Send(Frame) || !Link.Receive(Frame) || !Await(Link.Host)) return false;
				if (Link.Settled()) break;
			}
		return true;
	};
	{
		const auto Cut = World.Pin();
		for (int32 I = 0; I < Viewers; ++I)
		{
			Links[I].Policy = Policy;
			Links[I].Latency = 0;
			Links[I].Viewer.Player = LexToString(I + 2);
			if (!Links[I].Host.Begin(TEXT("scope"), Policy, Cut, Links[I].Viewer)) return false;
		}
	}
	if (!TestTrue(TEXT("Every viewer joins"), Exchange(0) && Visits->Load() == Count * Viewers)) return false;
	const auto Publish = [&](const TCHAR* Label, int32 Limit)
	{
		// The first publication after a join also expands the compact baseline.
		for (int32 Round = 0; Round < 2; ++Round)
		{
			if (!Round && !TestTrue(TEXT("Commit"), World.Run({TEXT("UPDATE unit SET hp=hp+1 WHERE id=9")}).IsEmpty())) return false;
			Visits->Store(0);
			const auto Cut = World.Pin();
			for (auto& Link : Links)
				if (!Link.Host.Publish(Policy, Cut, Link.Viewer)) return false;
			if (!Exchange(1)) return false;
			const int32 Seen = Visits->Load();
			for (auto& Link : Links)
				if (!TestTrue(TEXT("Every guest matches its projection"), Link.Matches(Cut))) return false;
			const FString Where = FString::Printf(TEXT("%s. %d rows visited for %d viewers of %d rows"),
				Round ? TEXT("Unchanged cut") : Label, Seen, Viewers, Count);
			AddInfo(Where);
			TestTrue(Where, Seen <= (Round ? 0 : Limit));
		}
		return true;
	};
	return Publish(TEXT("First edit after the join"), Count * Viewers / 16) && Publish(TEXT("One edited row"), Count * Viewers / 16);
}

namespace ESQL::HostStress
{
	/** Deliver everything in both directions until the guest confirmed the newest cut. */
	static bool Exchange(FLink& Link)
	{
		Link.Latency = 0;
		for (int32 Turn = 0; Turn < 5000; ++Turn)
		{
			if (!Link.Send(0) || !Link.Receive(0) || !Await(Link.Host)) return false;
			if (Link.Settled()) return true;
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostLimitsTest, "UnrealExtendedSQL.Stress.HostStream.Limits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressHostLimitsTest::RunTest(const FString&)
{
	using namespace ESQL::HostStress;
	const auto Policy = MakeShared<FESQLPolicy>();
	const FString Schema = TEXT("CREATE TABLE cargo(id INTEGER PRIMARY KEY,body TEXT NOT NULL) STRICT;");
	const FString Rule = TEXT(R"({"table":"cargo","version":1,"key":["id"],"columns":["id","body"],"audience":{"kind":"everyone"},
		"column_audiences":{"body":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]})");
	if (!TestTrue(TEXT("Compile cargo"), Policy->Compile(Schema, {Rule}).IsSuccess())) return false;
	{
		// A body that ends just before, at and just after the end of a fragment.
		FWorld World;
		if (!World.Open(Schema + TEXT("INSERT INTO cargo VALUES(1,'x');"), {TEXT("cargo")}).IsEmpty()) return false;
		FLink Link;
		Link.Policy = Policy;
		if (!Link.Host.Begin(TEXT("scope"), Policy, World.Pin(), Link.Viewer) || !Exchange(Link)) return false;
		int32 Whole = 0;
		for (int32 Size = 1950; Size < 2040; ++Size)
		{
			const int32 Before = Link.Packets;
			const int64 Bytes = Link.Bytes;
			if (!World.Run({FString::Printf(TEXT("UPDATE cargo SET body=replace(hex(zeroblob(%d)),'00','%c')||'%s'"),
				Size, TCHAR('a' + Size % 26), Size % 2 ? TEXT("") : TEXT("\u00e9"))}).IsEmpty()) return false;
			const auto Cut = World.Pin();
			if (!TestTrue(FString::Printf(TEXT("A body of about %d bytes arrives"), Size),
				Link.Host.Publish(Policy, Cut, Link.Viewer) && Exchange(Link) && Link.Matches(Cut))) return false;
			if (Link.Bytes - Bytes == 2048) { ++Whole; TestEqual(TEXT("A full fragment has no empty successor"), Link.Packets - Before, 1); }
		}
		TestTrue(TEXT("One size fills a fragment exactly"), Whole > 0);
	}
	{
		// The largest view, an empty one, and a cut that replaces every key at once.
		FWorld World;
		const auto Fill = [](int32 First) { return FString::Printf(TEXT("WITH RECURSIVE ids(i) AS (VALUES(%d) UNION ALL SELECT i+1 FROM ids WHERE i+1<%d) ")
			TEXT("INSERT INTO cargo SELECT i,'b' FROM ids"), First, First + 8192); };
		if (!World.Open(Schema + Fill(0) + TEXT(";"), {TEXT("cargo")}).IsEmpty()) return false;
		FLink Link;
		Link.Policy = Policy;
		if (!TestTrue(TEXT("8,192 rows join"), Link.Host.Begin(TEXT("scope"), Policy, World.Pin(), Link.Viewer) && Exchange(Link) &&
			Link.Matches(World.Pin()))) return false;
		for (const auto& Sql : {TArray<FString>{TEXT("DELETE FROM cargo")}, TArray<FString>{Fill(0)}, TArray<FString>{TEXT("DELETE FROM cargo"), Fill(100000)}})
		{
			if (!World.Run(Sql).IsEmpty()) return false;
			const auto Cut = World.Pin();
			if (!TestTrue(TEXT("Every row leaves or arrives in one transaction. ") + Sql.Last(),
				Link.Host.Publish(Policy, Cut, Link.Viewer) && Exchange(Link) && Link.Matches(Cut))) return false;
		}
		if (!World.Run({TEXT("INSERT INTO cargo VALUES(1,'one too many')")}).IsEmpty()) return false;
		TestTrue(TEXT("One more row than the limit fails closed"), Link.Host.Publish(Policy, World.Pin(), Link.Viewer) && !Link.Send(0) && Link.Down.IsEmpty());
	}
	{
		// The highest column of the widest guest table, next to columns that stay on the server.
		TArray<FString> Fields{TEXT("id INTEGER PRIMARY KEY")}, Names{TEXT("\"id\"")}, Grants, Values{TEXT("1")};
		for (int32 I = 1; I < 70; ++I)
		{
			Fields.Add(FString::Printf(TEXT("c%02d INTEGER"), I));
			Values.Add(LexToString(I));
			if (I > 62) continue;
			Names.Add(FString::Printf(TEXT("\"c%02d\""), I));
			Grants.Add(FString::Printf(TEXT("\"c%02d\":\"everyone\""), I));
		}
		const FString WideSchema = TEXT("CREATE TABLE wide(") + FString::Join(Fields, TEXT(",")) + TEXT(") STRICT;");
		const auto WideRule = [&]() { return FString::Printf(TEXT("{\"table\":\"wide\",\"version\":1,\"key\":[\"id\"],\"columns\":[%s],")
			TEXT("\"audience\":{\"kind\":\"everyone\"},\"column_audiences\":{%s},\"json_columns\":[],\"fields\":[],\"branch_limits\":[]}"),
			*FString::Join(Names, TEXT(",")), *FString::Join(Grants, TEXT(","))); };
		auto Wide = MakeShared<FESQLPolicy>();
		FWorld World;
		if (!TestTrue(TEXT("63 guest columns compile"), Wide->Compile(WideSchema, {WideRule()}).IsSuccess()) ||
			!World.Open(WideSchema + TEXT("INSERT INTO wide VALUES(") + FString::Join(Values, TEXT(",")) + TEXT(");"), {TEXT("wide")}).IsEmpty()) return false;
		FLink Link;
		Link.Policy = Wide;
		if (!Link.Host.Begin(TEXT("scope"), Wide, World.Pin(), Link.Viewer) || !Exchange(Link)) return false;
		int64 Before = Link.Bytes;
		if (!World.Run({TEXT("UPDATE wide SET c62=-5")}).IsEmpty() || !TestTrue(TEXT("Only the last guest column travels"),
			Link.Host.Publish(Wide, World.Pin(), Link.Viewer) && Exchange(Link) && Link.Matches(World.Pin()) && Link.Bytes - Before < 100)) return false;
		Before = Link.Bytes;
		if (!World.Run({TEXT("UPDATE wide SET c63=1,c69=1")}).IsEmpty() || !TestTrue(TEXT("A server column past the mask sends nothing"),
			Link.Host.Publish(Wide, World.Pin(), Link.Viewer) && Exchange(Link) && Link.Bytes == Before)) return false;
		Names.Add(TEXT("\"c63\""));
		Grants.Add(TEXT("\"c63\":\"everyone\""));
		TestFalse(TEXT("64 guest columns are refused"), MakeShared<FESQLPolicy>()->Compile(WideSchema, {WideRule()}).IsSuccess());
	}
	{
		// Each cut fits into one body. The difference between them does not, because removals carry their long keys too.
		const FString LinkSchema = TEXT("CREATE TABLE link(id TEXT PRIMARY KEY) STRICT;");
		const FString LinkRule = TEXT(R"({"table":"link","version":1,"key":["id"],"columns":["id"],"audience":{"kind":"everyone"},
			"column_audiences":{},"json_columns":[],"fields":[],"branch_limits":[]})");
		const auto Keys = [](int32 First) { return FString::Printf(TEXT("WITH RECURSIVE ids(i) AS (VALUES(%d) UNION ALL SELECT i+1 FROM ids WHERE i+1<%d) ")
			TEXT("INSERT INTO link SELECT printf('%%0100000d',i) FROM ids"), First, First + 20); };
		auto Long = MakeShared<FESQLPolicy>();
		FWorld World;
		if (!Long->Compile(LinkSchema, {LinkRule}).IsSuccess() || !World.Open(LinkSchema + Keys(0) + TEXT(";"), {TEXT("link")}).IsEmpty()) return false;
		for (const bool bBlocked : {false, true})
		{
			FLink Link;
			Link.Policy = Long;
			Link.Latency = 0;
			if (!Link.Host.Begin(TEXT("scope"), Long, World.Pin(), Link.Viewer)) return false;
			// A blocked guest has the first window of its baseline and nothing else.
			if (bBlocked ? !Link.Send(0) : !Exchange(Link)) return false;
			if (!World.Run({TEXT("DELETE FROM link"), Keys(bBlocked ? 200 : 100)}).IsEmpty()) return false;
			const auto Cut = World.Pin();
			const TCHAR* Who = bBlocked ? TEXT("a blocked") : TEXT("an idle");
			if (!TestTrue(FString::Printf(TEXT("The host accepts a cut that replaces 2 MB of keys for %s guest"), Who),
				Link.Host.Publish(Long, Cut, Link.Viewer) && Await(Link.Host))) continue;
			TestTrue(FString::Printf(TEXT("The cut reaches %s guest"), Who), Exchange(Link) && Link.Matches(Cut));
		}
	}
	{
		// The guest names its previous stream. Extreme values cost it a baseline and never the host.
		FWorld World;
		if (!World.Open(Schema + TEXT("INSERT INTO cargo VALUES(1,'x');"), {TEXT("cargo")}).IsEmpty()) return false;
		for (const int64 Stream : {int64(0), int64(77), MAX_int64 - 3, MAX_int64 - 2, MAX_int64 - 1, MAX_int64})
		{
			FESQLHostStream Host;
			TArray<uint8> Packet;
			const bool bBegan = Host.Begin(TEXT("scope"), Policy, World.Pin(), {}, Stream, MAX_int64) && Await(Host);
			TestEqual(FString::Printf(TEXT("Resume at stream %lld"), Stream), bBegan, Stream < MAX_int64 - 1);
			TestTrue(TEXT("Only an accepted stream sends, with the next number"), Host.Pop(Packet) == bBegan && (!bBegan || Host.Stream() == Stream + 1));
			// The peer object outlives a refused connection. Exhausted numbers can refuse one more, then a new sender starts.
			bool bAgain = false;
			for (int32 Attempt = 0; Attempt < 2 && !bAgain; ++Attempt)
				bAgain = Host.Begin(TEXT("scope"), Policy, World.Pin(), {}, 5, 1) && Await(Host) && Host.Pop(Packet);
			TestTrue(TEXT("A later connection starts normally"), bAgain);
		}
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostRepliesTest, "UnrealExtendedSQL.Stress.HostStream.Replies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** Replies come from a remote peer. Forge them in every state of a stream and compare with what really left the host. */
bool FESQLStressHostRepliesTest::RunTest(const FString&)
{
	using namespace ESQL::HostStress;
	const int32 Seed = Option(TEXT("-ESQLSeed="), 1);
	const int32 Trials = 400 * FMath::Max(1, Option(TEXT("-ESQLScale="), 1));
	FRandomStream Random(Seed);
	const auto Rows = [&](int32 Count)
	{
		FESQLProjection Out;
		for (int32 I = 0; I < Count; ++I)
		{
			auto& Row = Out.AddDefaulted_GetRef();
			Row.Table = TEXT("cargo");
			Row.Key.Parts = {FESQLValue::Integer(I)};
			Row.Values = {FESQLValue::Integer(I), FESQLValue::Text(FString::ChrN(Random.RandHelper(200), TEXT('b')))};
			Row.Shown = 3;
		}
		return Out;
	};
	struct FSent { int64 Stream, Batch; int32 End, Total; };
	const auto Reply = [](uint8 Tag, int64 Stream, int64 Batch, int32 End)
	{
		TArray<uint8> Bytes{Tag};
		Bytes.Append(reinterpret_cast<const uint8*>(&Stream), 8);
		Bytes.Append(reinterpret_cast<const uint8*>(&Batch), 8);
		Bytes.Append(reinterpret_cast<const uint8*>(&End), 4);
		return Bytes;
	};
	int32 Accepted = 0, Refused = 0;
	for (int32 Trial = 0; Trial < Trials; ++Trial)
	{
		FESQLStreamServer Server;
		FESQLStreamClient Guest;
		TArray<FSent> Sent;
		TArray<TArray<uint8>> Down;
		if (!Server.Begin(TEXT("scope"), Rows(Random.RandRange(0, 900)))) return false;
		const auto Pop = [&]()
		{
			TArray<uint8> Packet;
			if (!Server.Pop(Packet)) return false;
			FSent Item;
			int32 At = 0;
			FMemory::Memcpy(&Item.Stream, Packet.GetData() + 1, 8);
			FMemory::Memcpy(&Item.Batch, Packet.GetData() + 9, 8);
			FMemory::Memcpy(&At, Packet.GetData() + 17, 4);
			FMemory::Memcpy(&Item.Total, Packet.GetData() + 21, 4);
			Item.End = At + Packet.Num() - 29;
			Sent.Add(Item);
			Down.Add(Packet);
			return true;
		};
		const auto Answer = [&]()
		{
			if (Down.IsEmpty()) return true;
			TArray<uint8> Receipt, Confirmation;
			const auto Packet = Down[0];
			Down.RemoveAt(0);
			return Guest.Receive(Packet, [](const FESQLProjection&) { return true; }, Receipt, Confirmation) &&
				Server.Acknowledge(Receipt) && (Confirmation.IsEmpty() || Server.Acknowledge(Confirmation));
		};
		for (int32 Step = Random.RandHelper(80); Step > 0; --Step)
		{
			const int32 Choice = Random.RandHelper(10);
			if (Choice == 0 ? !Server.Publish(Rows(Random.RandRange(0, 900))) : Choice < 6 ? !Pop() && Server.UnansweredCount() > 32 : !Answer())
				return TestTrue(FString::Printf(TEXT("Seed %d, trial %d. The honest exchange continues"), Seed, Trial), false);
		}
		for (int32 Forged = 0; Forged < 60; ++Forged)
		{
			const TArray<uint8> Tags{0x63, 0x64, 0x65, 0x00, 0x71};
			const FSent Base = Sent.IsEmpty() || Random.FRand() < .2f ? FSent{Server.Stream(), Server.Confirmed() + 1, 2019, 2019} : Sent[Random.RandHelper(Sent.Num())];
			const TArray<int64> Offsets{0, 0, 0, 0, 1, -1, 2, MAX_int32, MIN_int64 / 2};
			const uint8 Tag = Tags[Random.RandHelper(Tags.Num())];
			const int64 Stream = Base.Stream + Offsets[Random.RandHelper(Offsets.Num())];
			const int64 Batch = Base.Batch + Offsets[Random.RandHelper(Offsets.Num())];
			const TArray<int32> Ends{Base.End, Base.End, Base.Total, 0, -1, Base.End + 1, Base.End + 2019, MAX_int32, MIN_int32};
			const int32 End = Ends[Random.RandHelper(Ends.Num())];
			FESQLStreamServer Copy = Server;
			const int64 Confirmed = Copy.Confirmed();
			const bool bOk = Copy.Acknowledge(Reply(Tag, Stream, Batch, End));
			++(bOk ? Accepted : Refused);
			const FString Where = FString::Printf(TEXT("Seed %d, trial %d. Reply %d for stream %lld, batch %lld, end %d at stream %lld, confirmed %lld"),
				Seed, Trial, Tag, Stream, Batch, End, Server.Stream(), Confirmed);
			if (Copy.UnansweredBytes() < 0 || Copy.UnansweredBytes() > 65536 || Copy.UnansweredCount() < 0 || Copy.UnansweredCount() > 32)
				return TestTrue(Where + TEXT(" breaks the window"), false);
			// A claim about the current stream must name a fragment that left the host.
			const bool bCurrent = Stream == Server.Stream() && Batch > Confirmed;
			const bool bKnown = Sent.ContainsByPredicate([&](const FSent& Item)
				{ return Item.Stream == Stream && Item.Batch == Batch && (Tag == 0x65 || Item.End == End); });
			if (bOk && (Stream > Server.Stream() || Stream <= 0 || (bCurrent && !bKnown)))
				return TestTrue(Where + TEXT(" claims something that was never sent"), false);
			if (Copy.Confirmed() > Confirmed && (Tag != 0x64 || !bCurrent || Server.UnansweredCount()))
				return TestTrue(Where + TEXT(" confirms a batch too early"), false);
		}
		// The forgeries never touched the real stream. It still completes.
		for (int32 Turn = 0; Turn < 5000 && !(Server.Idle() && Down.IsEmpty()); ++Turn)
			if (!Pop() && !Answer()) break;
		if (!TestTrue(FString::Printf(TEXT("Seed %d, trial %d. The stream settles"), Seed, Trial), Server.Idle() && !Guest.Stale() &&
			Guest.Applied() == Server.Confirmed())) return false;
	}
	AddInfo(FString::Printf(TEXT("%d forged replies accepted as stale or valid, %d refused"), Accepted, Refused));

	// A flood ends the stream of that guest. The queue never grows past one window and its terminal reply.
	auto Policy = MakeShared<FESQLPolicy>();
	FWorld World;
	if (!Policy->Compile(FeedSchema, {FeedRule}).IsSuccess() || !World.Open(FeedSchema + FeedRows(0, 100), {TEXT("feed")}).IsEmpty()) return false;
	FLink Honest, Flood;
	for (auto* Link : {&Honest, &Flood})
	{
		Link->Policy = Policy;
		if (!Link->Host.Begin(TEXT("scope"), Policy, World.Pin(), Link->Viewer) || !Exchange(*Link)) return false;
	}
	int32 Queued = 0;
	while (Queued < 1000 && Flood.Host.Acknowledge(Reply(0x64, Flood.Host.Stream(), 1, 1))) ++Queued;
	TestTrue(FString::Printf(TEXT("A flood is refused after %d replies"), Queued), Queued <= 34 && !Flood.Host.Pump());
	return TestTrue(TEXT("Another guest still gets its data"), World.Run({TEXT("UPDATE feed SET amount=7 WHERE id=7")}).IsEmpty() &&
		Honest.Host.Publish(Policy, World.Pin(), Honest.Viewer) && Exchange(Honest) && Honest.Matches(World.Pin()));
}

#endif
