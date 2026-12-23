// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLChannel.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

static void WaitForReplicaQuery(const TSharedPtr<FESQLSession>& Session, const bool& Done)
{
	const double Until = FPlatformTime::Seconds() + 15;
	while (!Done && FPlatformTime::Seconds() < Until)
	{
		Session->Update();
		FPlatformProcess::SleepNoStats(0.001f);
	}
	if (!Done) Session->Close();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLNetworkReplicaTest, "UnrealExtendedSQL.Network.Replica",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLNetworkReplicaTest::RunTest(const FString&)
{
	const FString Schema = TEXT("CREATE TABLE parcel(id TEXT PRIMARY KEY,holder TEXT,squad TEXT,prize INTEGER,memo TEXT,secret TEXT) STRICT;")
		TEXT("CREATE INDEX by_holder ON parcel(holder); CREATE INDEX by_squad ON parcel(squad);");
	const FString Rule = TEXT(R"({
		"table":"parcel","version":1,"key":["id"],"columns":["id","prize","memo"],
		"audience":{"kind":"everyone","owner_column":"holder","group_columns":{"crew":"squad"}},
		"column_audiences":{"prize":"owner","memo":"crew"},"json_columns":[],"fields":[],"branch_limits":[]
	})");
	auto Policy = MakeShared<FESQLPolicy>();
	const auto Compiled = Policy->Compile(Schema, {Rule});
	if (!TestTrue(TEXT("Compile parcel rule. ") + Compiled.Message, Compiled.IsSuccess())) return false;

	const FESQLJoin Join{Policy->Fingerprint, TEXT("purchase"), TEXT("missions"), TEXT("expedition")};
	const FString Scope = Join.LobbyTag();
	TestTrue(TEXT("Reproducible lobby tag"), !Scope.IsEmpty() && Join.Mismatch(Join).IsEmpty() && Scope == Join.LobbyTag());
	for (const FString& Field : TArray<FString>{TEXT("projection"), TEXT("commands"), TEXT("catalog"), TEXT("packs")})
	{
		auto Changed = Join;
		if (Field == TEXT("projection")) Changed.Projection += TEXT("x");
		if (Field == TEXT("commands")) Changed.Commands += TEXT("x");
		if (Field == TEXT("catalog")) Changed.Catalog += TEXT("x");
		if (Field == TEXT("packs")) Changed.Packs += TEXT("x");
		TestTrue(TEXT("Name incompatible ") + Field, Join.Mismatch(Changed) == Field && Scope != Changed.LobbyTag());
	}

	FESQLProfile Profile;
	Profile.Id = TEXT("shipment");
	Profile.InitialSchema = Schema + TEXT("INSERT INTO parcel VALUES('a','ada','orion',10,'blue','private_a'),")
		TEXT("('b','bo','zenith',20,'red','private_b');");
	Profile.Resident = {{TEXT("parcel"), {}}};
	TSharedPtr<FESQLSession> Source;
	const auto Opened = FESQLSession::Open(Profile, Source);
	if (!TestTrue(TEXT("Open authority. ") + Opened.Message, Opened.IsSuccess())) return false;
	struct FRecipient
	{
		FESQLViewer Viewer;
		FESQLStreamServer Sender;
		FESQLStreamClient Receiver;
		FESQLReplica Replica;
		int32 Notifications = 0;
		int32 Bytes = 0;
	};
	FRecipient Ada, Bo;
	ON_SCOPE_EXIT { Ada.Replica.Reset(); Bo.Replica.Reset(); Source->Close(); };
	Ada.Viewer.Player = TEXT("ada");
	Ada.Viewer.Groups.Add(TEXT("crew"), TEXT("orion"));
	Bo.Viewer.Player = TEXT("bo");
	Bo.Viewer.Groups.Add(TEXT("crew"), TEXT("zenith"));
	const FESQLKey KeyA({FESQLValue::Text(TEXT("a"))});
	const FESQLKey KeyB({FESQLValue::Text(TEXT("b"))});
	int32 Stage = 0;
	const auto Matches = [&](const FRecipient& Guest)
	{
		const auto Session = Guest.Replica.Session();
		const auto* A = Session->FindRow(TEXT("parcel"), KeyA);
		const auto* B = Session->FindRow(TEXT("parcel"), KeyB);
		if (!A || !B || A->Num() != 4 || B->Num() != 4) return false;
		const bool OwnA = (&Guest == &Ada) == (Stage == 0);
		const bool CrewA = (&Guest == &Ada) == (Stage < 2);
		return (*A)[1] == (OwnA ? FESQLValue::Integer(10) : FESQLValue::Null()) &&
			(*B)[1] == (OwnA ? FESQLValue::Null() : FESQLValue::Integer(20)) &&
			(*A)[2] == (CrewA ? FESQLValue::Text(TEXT("blue")) : FESQLValue::Null()) &&
			(*B)[2] == (CrewA ? FESQLValue::Null() : FESQLValue::Text(TEXT("red"))) &&
			(*A)[3].IntegerValue == 1 + 2 * OwnA + 4 * CrewA && (*B)[3].IntegerValue == 7 - 2 * OwnA - 4 * CrewA;
	};
	for (auto* Guest : {&Ada, &Bo})
	{
		const auto Ready = Guest->Replica.Open(Policy);
		if (!TestTrue(TEXT("Open guest. ") + Ready.Message, Ready.IsSuccess())) return false;
		Guest->Replica.Session()->WatchTable(TEXT("parcel"), [&, Guest](int64 Revision, TConstArrayView<FESQLDelta> Changes)
		{
			++Guest->Notifications;
			TestTrue(TEXT("Both rows visible atomically inside a single watcher"), Changes.Num() == 2 &&
				Revision == Guest->Replica.Session()->GetRevision() && Matches(*Guest));
		});
	}
	const auto Deliver = [&]()
	{
		TArray<FESQLTableImage> Cut;
		if (!Source->CaptureResidents({TEXT("parcel")}, Cut)) return false;
		for (auto* Guest : {&Ada, &Bo})
		{
			FESQLProjection Rows;
			const auto Result = Policy->Project(Cut, Guest->Viewer, Rows);
			if (!Result.IsSuccess() || Rows.Num() != 2) return false;
			auto& Sender = Guest->Sender;
			if (!(Sender.Stream() ? Sender.Publish(Rows) : Sender.Begin(Scope, Rows))) return false;
			TArray<uint8> Packet, Receipt, Applied;
			while (Sender.Pop(Packet))
			{
				Guest->Bytes += Packet.Num();
				if (!Guest->Receiver.Receive(Packet, [&](const FESQLProjection& Candidate)
					{ return Guest->Replica.Apply(Candidate); }, Receipt, Applied) || !Sender.Acknowledge(Receipt) ||
					(!Applied.IsEmpty() && !Sender.Acknowledge(Applied))) return false;
			}
			if (!Sender.Idle() || !Matches(*Guest) || Guest->Notifications != Stage + 1) return false;
			for (const auto& Row : Rows)
			{
				auto Expected = Row.Values;
				Expected.Add(FESQLValue::Integer(int64(Row.Shown)));
				const auto* Stored = Guest->Replica.Session()->FindRow(Row.Table, Row.Key);
				if (!Stored || *Stored != Expected) return false;
			}
		}
		return true;
	};
	const auto Change = [&](const TCHAR* Sql)
	{
		FESQLCommand Command;
		Command.Statements.AddDefaulted_GetRef().Sql = Sql;
		bool Done = false, Ok = false;
		Source->Write(MoveTemp(Command), [&](FESQLResult R) { Ok = R.IsSuccess(); Done = true; });
		WaitForReplicaQuery(Source, Done);
		return Ok;
	};
	if (!TestTrue(TEXT("Baseline for both guests"), Deliver())) return false;
	const int32 Before = Ada.Bytes + Bo.Bytes;
	if (!TestTrue(TEXT("Committed hidden edit emits no packet or notification"),
		Change(TEXT("UPDATE parcel SET secret='never_send'")) && Source->GetRevision() > 0 &&
		Deliver() && Before > 0 && Ada.Bytes + Bo.Bytes == Before)) return false;
	Stage = 1;
	if (!TestTrue(TEXT("Swap ownership and revoke previous prizes"),
		Change(TEXT("UPDATE parcel SET holder=CASE holder WHEN 'ada' THEN 'bo' ELSE 'ada' END")) && Deliver())) return false;
	Stage = 2;
	Ada.Viewer.Groups.Add(TEXT("crew"), TEXT("zenith"));
	Bo.Viewer.Groups.Add(TEXT("crew"), TEXT("orion"));
	if (!TestTrue(TEXT("Change memberships without another write"), Deliver())) return false;

	for (auto* Guest : {&Ada, &Bo})
	{
		const auto Session = Guest->Replica.Session();
		const int64 BeforeRevision = Session->GetRevision();
		auto Duplicate = Guest->Receiver.Rows();
		Duplicate.Add(FESQLProjectedRow(Duplicate[0]));
		TestFalse(TEXT("Duplicate key rolls back replacement"), Guest->Replica.Apply(Duplicate));
		FESQLCommand Attack;
		Attack.Statements.AddDefaulted_GetRef().Sql = TEXT("DELETE FROM parcel");
		bool Denied = false;
		const int64 Ticket = Session->Write(MoveTemp(Attack), [&](FESQLResult R) { Denied = R.Status == EESQLStatus::AccessDenied; });
		TestTrue(TEXT("Direct write rejected before queueing"), Ticket == 0 && Denied);
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT id,prize,memo,esql_shown FROM parcel ORDER BY id");
		bool Done = false, Equal = false;
		Session->Read(MoveTemp(Query), [&](FESQLResult R)
		{
			const auto* A = Session->FindRow(TEXT("parcel"), KeyA);
			const auto* B = Session->FindRow(TEXT("parcel"), KeyB);
			Equal = R.IsSuccess() && A && B && R.Rows.Num() == 2 && R.Rows[0] == *A && R.Rows[1] == *B;
			Done = true;
		});
		WaitForReplicaQuery(Session, Done);
		TestTrue(TEXT("SQL, shown masks, resident values and notifications are unchanged after rollback"),
			Equal && Matches(*Guest) && Guest->Notifications == 3 && Session->GetRevision() == BeforeRevision);
	}
	return true;
}

static bool MakeReplicaStock(const TSharedRef<FESQLPolicy>& Policy, FESQLProjection& Rows, int32 Count, bool bTrigger = true)
{
	const FString Schema = TEXT("CREATE TABLE stock(zone ANY,slot INTEGER,amount INTEGER,PRIMARY KEY(zone,slot)) STRICT;");
	const FString Rule = TEXT(R"({
		"table":"stock","version":1,"key":["zone","slot"],"columns":["slot","amount","zone"],
		"audience":{"kind":"everyone"},"column_audiences":{"amount":"everyone"},
		"json_columns":[],"fields":[],"branch_limits":[]
	})");
	if (!Policy->Compile(Schema, {Rule}).IsSuccess()) return false;
	// A fixture-only trigger forces a late failure after input validation, even on the initial load.
	if (bTrigger)
		Policy->GuestSchema += TEXT("CREATE TRIGGER refuse_negative BEFORE INSERT ON stock WHEN NEW.amount<0 ")
			TEXT("BEGIN SELECT RAISE(ABORT,'negative amount'); END;");
	Rows.Reserve(Count);
	for (int32 I = 0; I < Count; ++I)
	{
		auto& Row = Rows.AddDefaulted_GetRef();
		Row.Table = TEXT("stock");
		Row.Key.Parts = {FESQLValue::Integer(I / 256), FESQLValue::Integer(I % 256)};
		Row.Values = {Row.Key.Parts[1], FESQLValue::Integer(I), Row.Key.Parts[0]};
		Row.Shown = 7;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLNetworkReplicaPressureTest, "UnrealExtendedSQL.Network.ReplicaPressure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLNetworkReplicaPressureTest::RunTest(const FString&)
{
	constexpr int32 Count = 8192;
	auto Policy = MakeShared<FESQLPolicy>();
	FESQLProjection Rows;
	FESQLReplica Replica;
	if (!TestTrue(TEXT("Compile composite-key replica"), MakeReplicaStock(Policy, Rows, Count))) return false;
	if (!TestTrue(TEXT("Open composite-key replica"), Replica.Open(Policy).IsSuccess())) return false;
	const auto Session = Replica.Session();
	int32 Calls = 0, Changed = 0;
	ON_SCOPE_EXIT { Replica.Reset(); };
	Session->WatchTable(TEXT("stock"), [&](int64 Revision, TConstArrayView<FESQLDelta> Changes)
	{
		++Calls;
		Changed = Changes.Num();
		TestTrue(TEXT("One committed revision per changed cut"), Revision == Session->GetRevision());
		TestFalse(TEXT("An observer cannot reenter Apply"), Replica.Apply({}));
		if (Calls == 1)
		{
			bool Complete = Changed == Count;
			for (const auto& Delta : Changes)
			{
				// The fixture amount identifies the source row regardless of SQLite scan order.
				if (Delta.After.Num() != 4 || Delta.After[1].IntegerValue < 0 || Delta.After[1].IntegerValue >= Count)
				{
					Complete = false;
					break;
				}
				const auto& Row = Rows[static_cast<int32>(Delta.After[1].IntegerValue)];
				const auto* Stored = Session->FindRow(Row.Table, Row.Key);
				Complete = Complete && Delta.Table == Row.Table && Delta.Key == Row.Key.Parts && Delta.Before.IsEmpty() &&
					Delta.Mask == 15 && Stored && Stored->Num() == 4 && Delta.After == *Stored &&
					(*Stored)[0] == Row.Values[0] && (*Stored)[1] == Row.Values[1] &&
					(*Stored)[2] == Row.Values[2] && (*Stored)[3] == FESQLValue::Integer(7);
			}
			TestTrue(TEXT("The first observer sees every committed insert, key and visibility mask"), Complete);
		}
		else if (Calls == 2)
		{
			TestTrue(TEXT("The first sparse edit retains its previous value and changes only the amount"),
				Changed == 1 && Changes[0].Key == Rows.Last().Key.Parts && Changes[0].Mask == 2 &&
				Changes[0].Before.Num() == 4 && Changes[0].Before[1] == FESQLValue::Integer(Count - 1) &&
				Changes[0].After.Num() == 4 && Changes[0].After[1] == FESQLValue::Null());
		}
	});
	const int64 EmptyRevision = Session->GetRevision();
	FESQLProjectedRow Duplicate = Rows[0];
	Duplicate.Key.Parts[0] = Duplicate.Values[2] = FESQLValue::Real(0);
	Rows.Add(MoveTemp(Duplicate));
	if (!TestFalse(TEXT("Numeric duplicate across initial insert chunks"), Replica.Apply(Rows))) return false;
	Rows.Pop();
	Rows.Last().Values[1] = FESQLValue::Integer(-1);
	if (!TestFalse(TEXT("The last initial insert still enforces the SQL trigger"), Replica.Apply(Rows))) return false;
	if (!TestTrue(TEXT("Failed initial cuts publish no rows, callbacks or revisions"), Calls == 0 &&
		Session->GetRevision() == EmptyRevision && Session->ResidentBytes() == 0 &&
		!Session->FindRow(TEXT("stock"), Rows[0].Key))) return false;
	// The retry reuses every primary key, including the ones inserted before the trigger aborted.
	Rows.Last().Values[1] = FESQLValue::Integer(Count - 1);
	if (!TestTrue(TEXT("8,192 rows publish atomically on retry"), Replica.Apply(Rows) &&
		Calls == 1 && Changed == Count && Session->GetRevision() == EmptyRevision + 1)) return false;
	const int64 Baseline = Session->GetRevision();
	Rows[0].Values[1] = FESQLValue::Text(TEXT("7"));
	TestFalse(TEXT("Refuse numeric text before SQLite coerces the amount"), Replica.Apply(Rows));
	Rows[0].Values[1] = FESQLValue::Integer(0);
	Rows[0].Key.Parts[1] = Rows[0].Values[0] = FESQLValue::Text(TEXT("0"));
	TestFalse(TEXT("Refuse numeric text before SQLite coerces the key"), Replica.Apply(Rows));
	Rows[0].Key.Parts[1] = Rows[0].Values[0] = FESQLValue::Integer(0);
	Rows.Swap(0, Count - 1);
	TestTrue(TEXT("Reordered replay produces no write"), Replica.Apply(Rows) && Calls == 1 && Session->GetRevision() == Baseline);
	Rows.Swap(0, Count - 1);
	Rows.Last().Values[1] = FESQLValue::Null();
	if (!TestTrue(TEXT("One visible NULL"), Replica.Apply(Rows) && Calls == 2 && Changed == 1)) return false;
	Rows.Last().Shown = 5;
	if (!TestTrue(TEXT("Withheld NULL changes only the mask"), Replica.Apply(Rows) && Calls == 3 && Changed == 1)) return false;
	const FESQLKey Last = Rows.Last().Key;
	const auto* Masked = Session->FindRow(TEXT("stock"), Last);
	if (!TestTrue(TEXT("Mask is resident"), Masked && Masked->Num() == 4 && Masked->Last() == FESQLValue::Integer(5))) return false;

	const int64 Before = Session->GetRevision();
	Rows.Last().Values[1] = FESQLValue::Integer(999);
	TestFalse(TEXT("Withheld data is refused"), Replica.Apply(Rows));
	Rows.Last().Values[1] = FESQLValue::Null();
	Rows.Last().Key.Parts[0] = Rows.Last().Values[2] = FESQLValue::Real(0);
	Rows.Last().Key.Parts[1] = Rows.Last().Values[0] = FESQLValue::Integer(0);
	TestFalse(TEXT("Duplicate of an unchanged key across numeric types"), Replica.Apply(Rows));
	Rows.Last().Key = Last;
	Rows.Last().Values[2] = Last.Parts[0];
	Rows.Last().Values[0] = Last.Parts[1];

	// Cross two deletion chunks (450 composite keys each) and several insert chunks.
	// A constraint failure on the last insert must also roll back the earlier deletes.
	for (int32 I = 0; I < 901; ++I) Rows[I].Values[1] = FESQLValue::Integer(I + 10000);
	Rows[900].Values[1] = FESQLValue::Integer(-1);
	TestFalse(TEXT("Late statement failure"), Replica.Apply(Rows));
	const auto* First = Session->FindRow(TEXT("stock"), Rows[0].Key);
	if (!TestTrue(TEXT("Rollback retained the prior cut"), First && (*First)[1] == FESQLValue::Integer(0) &&
		Session->GetRevision() == Before && Calls == 3)) return false;
	Rows[900].Values[1] = FESQLValue::Integer(10900);
	if (!TestTrue(TEXT("Retry publishes once"), Replica.Apply(Rows) && Calls == 4 && Changed == 901)) return false;
	const FESQLKey Removed = Rows[450].Key;
	Rows.RemoveAt(0, 451);
	if (!TestTrue(TEXT("Sparse removals revoke both chunks"), Replica.Apply(Rows) && Calls == 5 && Changed == 451 &&
		!Session->FindRow(TEXT("stock"), Removed))) return false;
	for (const auto& Row : Rows)
	{
		const auto* Stored = Session->FindRow(TEXT("stock"), Row.Key);
		if (!Stored || Stored->Num() != 4 || !((*Stored)[0] == Row.Values[0]) || !((*Stored)[1] == Row.Values[1]) ||
			!((*Stored)[2] == Row.Values[2]) || Stored->Last().IntegerValue != int64(Row.Shown)) return false;
	}
	TestTrue(TEXT("Full revocation empties the replica"), Replica.Apply({}) && Calls == 6 && Changed == Rows.Num() &&
		Session->ResidentBytes() == 0);
	Replica.Reset();
	return TestFalse(TEXT("An empty cut cannot bypass a closed replica"), Replica.Apply({}));
}

static bool StageReplicaPackets(FESQLStreamServer& Sender, FESQLGuest& Guest, TArray<uint8>& Packet,
	TArray<uint8>& Receipt, TArray<uint8>& Confirmation, int32 MinFragments = 1)
{
	int32 Fragments = 0;
	while (!Guest.Receiver.PendingReplica() && Sender.Pop(Packet))
	{
		++Fragments;
		if (!Guest.Receiver.ReceiveReplica(Packet, Guest.Replica, Receipt, Confirmation) ||
			!Confirmation.IsEmpty() || Receipt.Num() != 21 || !Sender.Acknowledge(Receipt)) return false;
	}
	return Fragments >= MinFragments && Guest.Receiver.PendingReplica() && !Guest.Replica.CanApply() &&
		!Sender.Idle() && Sender.UnansweredCount() == 0;
}

static bool FinishReplicaPackets(FESQLGuest& Guest, TArray<uint8>& Confirmation, const int32& Calls, bool bExpectedSuccess)
{
	auto& Receiver = Guest.Receiver;
	const int32 BeforeCalls = Calls;
	const int64 BeforeApplied = Receiver.Applied();
	const int32 BeforeRows = Receiver.Rows().Num();
	const double Deadline = FPlatformTime::Seconds() + 15.0;
	while (Receiver.PendingReplica() && FPlatformTime::Seconds() < Deadline)
	{
		const bool bOk = Receiver.PumpReplica(Guest.Replica, Confirmation);
		if (!Receiver.PendingReplica()) return bOk == bExpectedSuccess && Confirmation.Num() == 21;
		if (!bOk || !Confirmation.IsEmpty() || Calls != BeforeCalls || Receiver.Applied() != BeforeApplied ||
			Receiver.Rows().Num() != BeforeRows || Guest.Replica.CanApply()) return false;
		FPlatformProcess::SleepNoStats(0.001f);
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLNetworkAsyncReplicaTest, "UnrealExtendedSQL.Network.AsyncReplica",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLNetworkAsyncReplicaTest::RunTest(const FString&)
{
	constexpr int32 Count = 8192;
	auto Policy = MakeShared<FESQLPolicy>();
	FESQLProjection Rows;
	FESQLStreamServer Sender;
	FESQLGuest Guest;
	auto& Receiver = Guest.Receiver;
	auto& Replica = Guest.Replica;
	int32 Calls = 0;
	bool bBusy = false;
	TArray<uint8> Packet, Receipt, Confirmation;
	ON_SCOPE_EXIT { Guest.Forget(); };
	if (!TestTrue(TEXT("Open asynchronous fixture"), MakeReplicaStock(Policy, Rows, Count) &&
		Replica.Open(Policy).IsSuccess() && Replica.CanLoadInitial())) return false;

	const auto Stage = [&]()
	{
		// A duplicate last packet cannot start a second load or confirm an unpublished cut.
		if (!StageReplicaPackets(Sender, Guest, Packet, Receipt, Confirmation, 2) ||
			Receiver.ReceiveReplica(Packet, Replica, Receipt, Confirmation) || !Receipt.IsEmpty() || !Confirmation.IsEmpty()) return false;
		return Sender.Confirmed() == 0 &&
			Receiver.Stale() && Receiver.Applied() == 0 && Receiver.Rows().IsEmpty() &&
			!Replica.Apply({}) && Replica.Session()->GetRevision() == 0 &&
			Replica.Session()->ResidentBytes() == 0 && Calls == 0;
	};
	const auto Finish = [&](bool bExpectedSuccess)
	{
		return FinishReplicaPackets(Guest, Confirmation, Calls, bExpectedSuccess);
	};

	Replica.Session()->WatchTable(TEXT("stock"), [&](int64, TConstArrayView<FESQLDelta>) { ++Calls; });
	if (!TestTrue(TEXT("Fragment receipts release capacity without acknowledging an applied baseline"),
		Sender.Begin(TEXT("first"), Rows) && Stage())) return false;
	FESQLStatement Query;
	Query.Sql = TEXT("SELECT count(*) FROM stock");
	const int64 Ticket = Replica.Session()->Read(MoveTemp(Query), [&](FESQLResult Answer)
	{
		bBusy = Answer.Status == EESQLStatus::Busy && IsInGameThread();
	});
	TestTrue(TEXT("Reads cannot reach a private image before publication"), !Ticket && bBusy);
	Guest.Forget();
	if (!TestTrue(TEXT("Forgetting an in-flight world cannot publish or confirm it"),
		!Replica.Session() && !Receiver.PendingReplica() && Receiver.Stale() && Receiver.Applied() == 0 &&
		Receiver.PumpReplica(Replica, Confirmation) && Confirmation.IsEmpty() && Calls == 0)) return false;

	if (!TestTrue(TEXT("Open a fresh world"), Replica.Open(Policy).IsSuccess())) return false;
	Replica.Session()->WatchTable(TEXT("stock"), [&](int64 Revision, TConstArrayView<FESQLDelta> Changes)
	{
		++Calls;
		if (!TestTrue(TEXT("Only the game thread delivers replica changes"), IsInGameThread())) return;
		const auto Published = Replica.Session();
		if (!TestTrue(TEXT("Observer retains the replica during publication"), Published.IsValid())) return;
		const auto* First = Published->FindRow(TEXT("stock"), Rows[0].Key);
		const auto* Last = Published->FindRow(TEXT("stock"), Rows.Last().Key);
		TestTrue(TEXT("Watcher sees the complete revision before sender confirmation"),
			Published->GetRevision() == Revision && Revision == Calls && Sender.Confirmed() == Revision - 1 &&
			First && First->Num() == 4 && (*First)[1].IntegerValue == 0 && Last && Last->Num() == 4 &&
			(*Last)[1] == Rows.Last().Values[1] && (*Last)[3].IntegerValue == 7);
		if (Calls == 1) TestEqual(TEXT("Every initial row published together"), Changes.Num(), Count);
		else TestTrue(TEXT("Subsequent sparse edit retained its preimage"), Changes.Num() == 1 &&
			Changes[0].Mask == 2 && Changes[0].Key == Rows.Last().Key.Parts && Changes[0].Before.Num() == 4 &&
			Changes[0].Before[1] == FESQLValue::Integer(Count - 1));
	});

	const auto Session = Replica.Session();
	Rows.Last().Values[1] = FESQLValue::Integer(-1);
	if (!TestTrue(TEXT("Queue a late SQL refusal"), Sender.Begin(TEXT("second"), Rows) && Stage())) return false;
	const int64 RejectedStream = Sender.Stream();
	Rows.Last().Values[1] = FESQLValue::Integer(Count - 1);
	if (!TestTrue(TEXT("Rejected cut stays private and requests the latest baseline"),
		Sender.Publish(Rows) && Finish(false) && Receiver.Stale() && Receiver.Applied() == 0 &&
		Receiver.Rows().IsEmpty() && Calls == 0 && Session->GetRevision() == 0 && Session->ResidentBytes() == 0 &&
		Replica.CanLoadInitial() && Sender.Acknowledge(Confirmation) && Sender.Stream() > RejectedStream)) return false;
	if (!TestTrue(TEXT("Start retry"), Stage())) return false;
	int32 RowCalls = 0;
	const int64 Handle = Session->WatchRow(TEXT("stock"), Rows.Last().Key,
		[&](int64 Revision, TConstArrayView<FESQLDelta> Changes)
	{
		++RowCalls;
		TestTrue(TEXT("A subscription added during loading sees just its row"),
			IsInGameThread() && Revision == 1 && Changes.Num() == 1 && Changes[0].Key == Rows.Last().Key.Parts);
		FESQLProjection Nested;
		bool bSuccess = false;
		TestFalse(TEXT("Cannot take the projection while publishing"), Replica.FinishInitial(Nested, bSuccess));
	});
	if (!TestTrue(TEXT("Retry publishes exactly once before confirmation"),
		Finish(true) && Replica.LastInitialWorkerUs() > 0 && Calls == 1 && Session->GetRevision() == 1 &&
		RowCalls == 1 && Session->Unwatch(Handle) &&
		!Receiver.Stale() && Receiver.Rows().Num() == Count && Receiver.Applied() == 1 &&
		!Sender.Idle() && Sender.Acknowledge(Confirmation) && Sender.Idle() && Sender.Confirmed() == 1)) return false;
	Rows.Last().Values[1] = FESQLValue::Integer(Count);
	if (!TestTrue(TEXT("A sparse successor builds on the published asynchronous cut"),
		Sender.Publish(Rows) && StageReplicaPackets(Sender, Guest, Packet, Receipt, Confirmation) &&
		Calls == 1 && Receiver.Applied() == 1 && Receiver.Rows().Num() == Count &&
		Receiver.Rows().Last().Values[1] == FESQLValue::Integer(Count - 1) &&
		Finish(true) && Replica.LastApplyWorkerUs() > 0 && Calls == 2 && Receiver.Applied() == 2 &&
		Sender.Acknowledge(Confirmation) && Sender.Idle() && Sender.Confirmed() == 2)) return false;
	Guest.Forget();
	Calls = 0;
	return TestTrue(TEXT("An empty first cut is confirmed without inventing a SQL revision"),
		Replica.Open(Policy).IsSuccess() && Sender.Begin(TEXT("empty"), {}) && Sender.Pop(Packet) &&
		Receiver.ReceiveReplica(Packet, Replica, Receipt, Confirmation) && Sender.Acknowledge(Receipt) &&
		Receiver.PendingReplica() && Finish(true) && Sender.Acknowledge(Confirmation) &&
		Receiver.Applied() == 1 && Receiver.Rows().IsEmpty() && Replica.Session()->GetRevision() == 0);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLNetworkAsyncUpdatesTest, "UnrealExtendedSQL.Network.AsyncUpdates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLNetworkAsyncUpdatesTest::RunTest(const FString&)
{
	// A prime row count forces a tail statement. Swap keys across the
	// boundary and change an ANY key's storage class without changing identity.
	// Exercise both serial and parallel resident preparation.
	for (const int32 DenseCount : {457, 2053, 5003})
	{
		auto Generated = MakeShared<FESQLPolicy>();
		FESQLProjection Cut;
		FESQLStreamServer Server;
		FESQLGuest Client;
		ON_SCOPE_EXIT { Client.Forget(); };
		// With 900 bindings, both cases need multiple delete statements
		// on the sparse path. Full replacement wins with one retained row.
		if (!TestTrue(TEXT("Open generated guest with two insert shapes"),
			MakeReplicaStock(Generated, Cut, DenseCount, false) && Client.Replica.Open(Generated).IsSuccess() &&
			Client.Replica.Apply(Cut))) return false;
		const auto Store = Client.Replica.Session();
		const int64 Bytes = Store->ResidentBytes();
		const auto Key = Cut[0].Key;
		for (auto& Entry : Cut) Entry.Values[1].IntegerValue += 500;
		Cut[0].Values[2] = Cut[0].Key.Parts[0] = FESQLValue::Real(0);
		Cut.Swap(0, Cut.Num() - 1);
		TArray<uint8> Data, Ack, Done;
		if (!TestTrue(TEXT("Queue a reordered same-key rewrite"), Server.Begin(TEXT("reorder"), Cut) &&
			StageReplicaPackets(Server, Client, Data, Ack, Done))) return false;
		int32 Hits = 0;
		const int64 Handle = Store->WatchRow(TEXT("stock"), Key, [&](int64 Revision, TConstArrayView<FESQLDelta> Events)
		{
			if (Revision == 2 && Events.Num() == 1 && Events[0].Before.Num() == 4 && Events[0].After.Num() == 4 &&
				Events[0].Mask == 6 && Events[0].Before[1] == FESQLValue::Integer(0) &&
				Events[0].After[1] == FESQLValue::Integer(500) && Events[0].After[2] == FESQLValue::Real(0)) ++Hits;
		});
		if (!TestTrue(TEXT("Observer and resident cost match through the tail insert"),
			FinishReplicaPackets(Client, Done, Hits, true) && Server.Acknowledge(Done) && Hits == 1 &&
			Store->ResidentBytes() == Bytes && Client.Replica.LastApplyWorkerUs() > 0)) return false;
		bool bDone = false, bStored = false;
		FESQLStatement Read;
		Read.Sql = TEXT("SELECT amount,typeof(zone) FROM stock WHERE zone=0 AND slot=0");
		Store->Read(MoveTemp(Read), [&](FESQLResult Result)
		{
			bStored = Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0].Num() == 2 &&
				Result.Rows[0][0] == FESQLValue::Integer(500) && Result.Rows[0][1] == FESQLValue::Text(TEXT("real"));
			bDone = true;
		});
		WaitForReplicaQuery(Store, bDone);
		if (!TestTrue(TEXT("Matched resident values agree with SQLite"), bDone && bStored)) return false;

		// Leave one binding unchanged in a dense rewrite. Without a watcher
		// the new buckets must still include it and charge the full image.
		for (int32 I = 1; I < Cut.Num(); ++I) ++Cut[I].Values[1].IntegerValue;
		if (!TestTrue(TEXT("Publish unwatched replacement with a retained row"),
			Store->Unwatch(Handle) && Server.Publish(Cut) && StageReplicaPackets(Server, Client, Data, Ack, Done) &&
			FinishReplicaPackets(Client, Done, Hits, true) && Server.Acknowledge(Done) && Hits == 1 &&
			Store->GetRevision() == 3 && Store->ResidentBytes() == Bytes && Client.Replica.LastApplyWorkerUs() > 0)) return false;
		for (const auto& Entry : Cut)
		{
			const auto* Row = Store->FindRow(TEXT("stock"), Entry.Key);
			if (!TestTrue(TEXT("All bindings visible in the replacement"), Row && Row->Num() == 4 &&
				(*Row)[1] == Entry.Values[1] && (*Row)[2] == Entry.Values[2])) return false;
		}
		const int64 TableHandle = Store->WatchTable(TEXT("stock"), [&](int64 Revision, TConstArrayView<FESQLDelta> Events)
		{
			if (Revision == 4 && IsInGameThread() && Events.Num() == DenseCount - 1) ++Hits;
		});
		for (int32 I = 1; I < Cut.Num(); ++I) ++Cut[I].Values[1].IntegerValue;
		if (!TestTrue(TEXT("Existing watcher sees only the changed rows after a direct rebuild"),
			Server.Publish(Cut) && StageReplicaPackets(Server, Client, Data, Ack, Done) &&
			FinishReplicaPackets(Client, Done, Hits, true) && Server.Acknowledge(Done) && Hits == 2 &&
			Store->ResidentBytes() == Bytes)) return false;

		for (auto& Entry : Cut) ++Entry.Values[1].IntegerValue;
		if (!TestTrue(TEXT("Start history after submitting an unwatched replacement"),
			Store->Unwatch(TableHandle) && Server.Publish(Cut) && StageReplicaPackets(Server, Client, Data, Ack, Done) &&
			Store->SetHistoryCapacity(3) && FinishReplicaPackets(Client, Done, Hits, true) &&
			Server.Acknowledge(Done) && Store->GetRevision() == 5)) return false;
		auto History = Store->GetHistory();
		if (!TestTrue(TEXT("Only the latest three changed rows fit the ring"),
			History.Num() == 3 && History[0].Revision == 5 && History[2].Revision == 5 &&
			History[0].Command == TEXT("replica") && History[0].Change.Mask == 2)) return false;
		++Cut[1].Values[1].IntegerValue;
		if (!TestTrue(TEXT("An ordinary delta retains older history"),
			Server.Publish(Cut) && StageReplicaPackets(Server, Client, Data, Ack, Done) &&
			FinishReplicaPackets(Client, Done, Hits, true) && Server.Acknowledge(Done))) return false;
		History = Store->GetHistory();
		if (!TestTrue(TEXT("Worker history merges in revision order"),
			History.Num() == 3 && History[0].Revision == 6 && History[1].Revision == 5 &&
			History[0].Change.Key == Cut[1].Key && History[0].Change.After.Num() == 4 &&
			History[0].Change.After[1] == Cut[1].Values[1])) return false;
		{
			// The previous stream image is current. A subscription added
			// after dispatch still needs the real stored preimage.
			for (auto& Entry : Cut) ++Entry.Values[1].IntegerValue;
			if (!TestTrue(TEXT("Submit an ordered full rewrite after a sparse update"),
				Store->SetHistoryCapacity(0) && Server.Begin(TEXT("ordered"), Cut) &&
				StageReplicaPackets(Server, Client, Data, Ack, Done))) return false;
			const int64 Late = Store->WatchRow(TEXT("stock"), Cut[1].Key, [&](int64 Revision, TConstArrayView<FESQLDelta> Events)
			{
				if (Revision == 7 && Events.Num() == 1 && Events[0].Before.Num() == 4 && Events[0].After.Num() == 4 &&
					Events[0].Before[1].IntegerValue + 1 == Cut[1].Values[1].IntegerValue &&
					Events[0].After[1] == Cut[1].Values[1]) ++Hits;
			});
			if (!TestTrue(TEXT("Late observer receives the ordered replacement"),
				FinishReplicaPackets(Client, Done, Hits, true) && Server.Acknowledge(Done) && Hits == 3 &&
				Store->Unwatch(Late) && Store->ResidentBytes() == Bytes)) return false;

			// An independent publication invalidates the stream shortcut.
			// The identical next baseline must therefore be a SQL no-op.
			for (auto& Entry : Cut) ++Entry.Values[1].IntegerValue;
			if (!TestTrue(TEXT("An intervening publication invalidates the prior stream revision"),
				Client.Replica.Apply(Cut) && Store->GetRevision() == 8 && Server.Begin(TEXT("reset"), Cut) &&
				StageReplicaPackets(Server, Client, Data, Ack, Done) && FinishReplicaPackets(Client, Done, Hits, true) &&
				Server.Acknowledge(Done) && Store->GetRevision() == 8 && Store->ResidentBytes() == Bytes)) return false;

			// The stream is current again. An ordered baseline with unchanged
			// payloads must not force a write just because all the keys match.
			if (!TestTrue(TEXT("A repeated baseline preserves the revision"),
				Server.Begin(TEXT("same"), Cut) && StageReplicaPackets(Server, Client, Data, Ack, Done) &&
				FinishReplicaPackets(Client, Done, Hits, true) && Server.Acknowledge(Done) &&
				Store->GetRevision() == 8)) return false;

			for (int32 I = 0; I < Cut.Num() - 1; ++I) ++Cut[I].Values[1].IntegerValue;
			if (!TestTrue(TEXT("Retain the final row of an otherwise changed baseline"),
				Server.Begin(TEXT("retained"), Cut) && StageReplicaPackets(Server, Client, Data, Ack, Done))) return false;
			const int64 RetainedWatch = Store->WatchTable(TEXT("stock"), [&](int64 Revision, TConstArrayView<FESQLDelta> Events)
			{
				if (Revision == 9 && Events.Num() == DenseCount - 1) ++Hits;
			});
			if (!TestTrue(TEXT("A late observer sees only the changed prefix"),
				FinishReplicaPackets(Client, Done, Hits, true) && Server.Acknowledge(Done) && Hits == 4 &&
				Store->Unwatch(RetainedWatch) && Store->ResidentBytes() == Bytes)) return false;

			const FESQLKey OldTail = Cut.Last().Key;
			for (auto& Entry : Cut) ++Entry.Values[1].IntegerValue;
			Cut.Last().Key.Parts[1] = Cut.Last().Values[0] = FESQLValue::Integer(DenseCount);
			if (!TestTrue(TEXT("A new final key invalidates the ordered match"),
				Server.Begin(TEXT("rekey"), Cut) && StageReplicaPackets(Server, Client, Data, Ack, Done) &&
				FinishReplicaPackets(Client, Done, Hits, true) && Server.Acknowledge(Done) &&
				Store->GetRevision() == 10 && !Store->FindRow(TEXT("stock"), OldTail) &&
				Store->FindRow(TEXT("stock"), Cut.Last().Key) && Store->ResidentBytes() == Bytes)) return false;
			if (DenseCount == 5003)
			{
				// Simulate a delivery gap without changing the engine frame clock.
				// Interrupt more transfers than there are slots, then retry.
				for (int32 Attempt = 0; Attempt < 4; ++Attempt)
				{
					if (!TestTrue(TEXT("A single-frame burst skips speculative allocation"),
						Server.Begin(TEXT("partial"), Cut) && Server.Pop(Data) &&
						Client.Receiver.ReceiveReplica(Data, Client.Replica, Ack, Done) && Server.Acknowledge(Ack) &&
						Client.Receiver.FirstDeliveryFrame.IsSet() && !Client.Receiver.TakeSlots && Done.IsEmpty())) return false;
					Client.Receiver.FirstDeliveryFrame = uint64(GFrameCounter) - 1;
					if (!TestTrue(TEXT("An interrupted reservation leaves the published view intact"),
						Server.Pop(Data) && Client.Receiver.ReceiveReplica(Data, Client.Replica, Ack, Done) &&
						Server.Acknowledge(Ack) && !Client.Receiver.FirstDeliveryFrame.IsSet() &&
						Done.IsEmpty() && !Client.Receiver.PendingReplica() && Store->GetRevision() == 10)) return false;
					Client.Disconnect();
				}
				if (!TestTrue(TEXT("An unchanged retry never publishes a partial or stale row"),
					Server.Begin(TEXT("retry"), Cut) && StageReplicaPackets(Server, Client, Data, Ack, Done) &&
					FinishReplicaPackets(Client, Done, Hits, true) && Server.Acknowledge(Done) &&
					Store->GetRevision() == 10 && Store->ResidentBytes() == Bytes)) return false;
			}
		}
	}
	{
		auto Generated = MakeShared<FESQLPolicy>();
		const FString Schema = TEXT("CREATE TABLE price(id INTEGER PRIMARY KEY,amount REAL) STRICT;");
		const FString Rule = TEXT(R"({"table":"price","version":1,"key":["id"],"columns":["id","amount"],
			"audience":{"kind":"everyone"},"column_audiences":{"amount":"everyone"},
			"json_columns":[],"fields":[],"branch_limits":[]})");
		FESQLGuest Client;
		ON_SCOPE_EXIT { Client.Forget(); };
		FESQLProjection Cut;
		for (int32 I = 0; I < 256; ++I)
		{
			auto& Entry = Cut.AddDefaulted_GetRef();
			Entry.Table = TEXT("price");
			Entry.Key.Parts = {FESQLValue::Integer(I)};
			Entry.Values = {Entry.Key.Parts[0], FESQLValue::Real(1)};
			Entry.Shown = 3;
		}
		if (!TestTrue(TEXT("Open REAL column on the original policy"),
			Generated->Compile(Schema, {Rule}).IsSuccess() && Client.Replica.Open(Generated).IsSuccess() &&
			Client.Replica.Apply(Cut))) return false;
		// Reusing the caller's policy object cannot change this open database's affinity.
		if (!TestTrue(TEXT("Recompile a different schema"), Generated->Compile(
			Schema.Replace(TEXT("REAL"), TEXT("INTEGER")), {Rule}).IsSuccess())) return false;
		for (auto& Entry : Cut) Entry.Values[1] = FESQLValue::Real(-0.0);
		FESQLStreamServer Server;
		TArray<uint8> Data, Ack, Done;
		if (!TestTrue(TEXT("Rewrite the original REAL column with signed zeros"),
			Server.Begin(TEXT("zero"), Cut) && StageReplicaPackets(Server, Client, Data, Ack, Done) &&
			FinishReplicaPackets(Client, Done, 0, true) && Server.Acknowledge(Done))) return false;
		const auto Store = Client.Replica.Session();
		const auto* Stored = Store->FindRow(TEXT("price"), Cut[0].Key);
		bool bDone = false, bEqual = false;
		FESQLStatement Read;
		Read.Sql = TEXT("SELECT amount FROM price WHERE id=0");
		Store->Read(MoveTemp(Read), [&](FESQLResult Result)
		{
			bEqual = Stored && Stored->Num() == 3 && (*Stored)[1] == FESQLValue::Real(0) &&
				Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0].Num() == 1 &&
				Result.Rows[0][0] == (*Stored)[1] && FMath::IsNegativeOrNegativeZero(Result.Rows[0][0].RealValue) ==
				FMath::IsNegativeOrNegativeZero((*Stored)[1].RealValue);
			bDone = true;
		});
		WaitForReplicaQuery(Store, bDone);
		if (!TestTrue(TEXT("Resident zero has SQLite's stored sign"), bDone && bEqual)) return false;
	}

	constexpr int32 Count = 8192;
	auto Policy = MakeShared<FESQLPolicy>();
	FESQLProjection Rows;
	FESQLStreamServer Sender;
	FESQLGuest Guest;
	auto& Receiver = Guest.Receiver;
	auto& Replica = Guest.Replica;
	TArray<uint8> Packet, Receipt, Confirmation;
	int32 Calls = 0, RowCalls = 0, Changed = 0;
	FESQLDelta Tracked;
	bool bBusy = false;
	ON_SCOPE_EXIT { Guest.Forget(); };
	if (!TestTrue(TEXT("Compile stock for populated updates"), MakeReplicaStock(Policy, Rows, Count))) return false;
	// Only SQLite knows about this extra key. Its insert and update must yield a single final image.
	Policy->GuestSchema += TEXT("CREATE TRIGGER derive_stock AFTER INSERT ON stock WHEN NEW.amount=123456 BEGIN ")
		TEXT("INSERT INTO stock(slot,amount,zone,esql_shown) VALUES(0,8,'',7); ")
		TEXT("UPDATE stock SET amount=9 WHERE zone='' AND slot=0; END;");
	if (!TestTrue(TEXT("Open guest for populated updates"), Replica.Open(Policy).IsSuccess())) return false;
	const auto Session = Replica.Session();
	const FESQLKey LastKey = Rows.Last().Key;
	const FESQLKey DerivedKey({FESQLValue::Text(TEXT("")), FESQLValue::Integer(0)});
	const auto CheckStore = [&](int32 ExpectedRows, int32 FirstAmount, bool bDerived)
	{
		TArray<FESQLTableImage> Images;
		if (!Session->CaptureResidents({TEXT("stock")}, Images) || Images.Num() != 1 ||
			Images[0].Rows.Num() != ExpectedRows) return false;
		int64 Bytes = 0;
		for (const auto& Row : Images[0].Rows) Bytes += ESQLResidentCost(Row, Images[0].Keys.Num(), 0);
		const auto* Derived = Session->FindRow(TEXT("stock"), DerivedKey);
		if (Bytes != Session->ResidentBytes() || (Derived != nullptr) != bDerived ||
			(Derived && (Derived->Num() != 4 || !((*Derived)[1] == FESQLValue::Integer(9))))) return false;
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT (SELECT count(*) FROM stock), (SELECT amount FROM stock WHERE zone=0 AND slot=0), ")
			TEXT("(SELECT amount FROM stock WHERE zone='' AND slot=0)");
		bool Done = false, Matches = false;
		Session->Read(MoveTemp(Query), [&](FESQLResult Answer)
		{
			Matches = Answer.IsSuccess() && Answer.Rows.Num() == 1 && Answer.Rows[0].Num() == 3 &&
				Answer.Rows[0][0] == FESQLValue::Integer(ExpectedRows) && Answer.Rows[0][1] == FESQLValue::Integer(FirstAmount) &&
				Answer.Rows[0][2] == (bDerived ? FESQLValue::Integer(9) : FESQLValue::Null());
			Done = true;
		});
		WaitForReplicaQuery(Session, Done);
		return Done && Matches && Session->IsOpen();
	};
	const auto Stage = [&]()
	{
		const int64 Revision = Session->GetRevision();
		const int32 BeforeCalls = Calls;
		if (!StageReplicaPackets(Sender, Guest, Packet, Receipt, Confirmation)) return false;
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT count(*) FROM stock");
		bBusy = false;
		const int64 Ticket = Session->Read(MoveTemp(Query), [&](FESQLResult Answer)
		{
			bBusy = IsInGameThread() && Answer.Status == EESQLStatus::Busy;
		});
		return !Ticket && bBusy && Session->GetRevision() == Revision && Calls == BeforeCalls;
	};
	const auto Commit = [&]()
	{
		return FinishReplicaPackets(Guest, Confirmation, Calls, true) && Replica.LastApplyWorkerUs() > 0 &&
			!Receiver.Stale() && Replica.CanApply() && Receiver.Rows().Num() == Rows.Num() &&
			Sender.Acknowledge(Confirmation) && Sender.Idle() && Sender.Confirmed() == Receiver.Applied();
	};
	const auto Published = [&](int32 Offset)
	{
		const auto* First = Session->FindRow(TEXT("stock"), Rows[0].Key);
		const auto* Last = Session->FindRow(TEXT("stock"), LastKey);
		return First && First->Num() == 4 && (*First)[1] == FESQLValue::Integer(Offset) &&
			Last && Last->Num() == 4 && (*Last)[1] == FESQLValue::Integer(Offset + Count - 1) &&
			Receiver.Rows().Num() == Count && Receiver.Rows()[0].Values[1] == (*First)[1] &&
			Receiver.Rows().Last().Values[1] == (*Last)[1];
	};
	if (!TestTrue(TEXT("Populate both guest views"), Sender.Begin(TEXT("stock"), Rows) &&
		Stage() && Commit() && Published(0) && Session->GetRevision() == 1)) return false;

	Session->WatchTable(TEXT("stock"), [&](int64 Revision, TConstArrayView<FESQLDelta> Changes)
	{
		++Calls;
		Changed = Changes.Num();
		const auto* First = Session->FindRow(TEXT("stock"), Rows[0].Key);
		TestTrue(TEXT("The table observer sees the complete new cut before confirmation"), IsInGameThread() &&
			Revision == Calls + 1 && Revision == Session->GetRevision() && !Sender.Idle() &&
			First && First->Num() == 4 && (*First)[1] == Rows[0].Values[1]);
	});
	Session->WatchRow(TEXT("stock"), LastKey, [&](int64 Revision, TConstArrayView<FESQLDelta> Changes)
	{
		++RowCalls;
		if (!TestTrue(TEXT("A single row event accompanies the committed revision"), IsInGameThread() &&
			Revision == Session->GetRevision() && Changes.Num() == 1 && Changes[0].Key == LastKey.Parts)) return;
		Tracked = Changes[0];
		const auto* Stored = Session->FindRow(TEXT("stock"), LastKey);
		TestTrue(TEXT("The resident row matches the observer's new image"),
			Stored ? Tracked.After == *Stored : Tracked.After.IsEmpty());
	});
	for (int32 I = 0; I < Count; ++I) Rows[I].Values[1] = FESQLValue::Integer(10000 + I);
	if (!TestTrue(TEXT("A dense delta retains the old cut until the game thread publishes it"),
		Sender.Publish(Rows) && !Sender.IsBaseline() && Stage() && Receiver.Applied() == 1 && Published(0) &&
		Commit() && Receiver.Applied() == 2 && Published(10000) && Calls == 1 && Changed == Count && RowCalls == 1 &&
		Tracked.Mask == 2 && Tracked.Before.Num() == 4 && Tracked.Before[1] == FESQLValue::Integer(Count - 1) &&
		Tracked.After.Num() == 4 && Tracked.After[1] == Rows.Last().Values[1])) return false;

	for (int32 I = 0; I < Count; ++I) Rows[I].Values[1] = FESQLValue::Integer(20000 + I);
	Rows.Last().Values[1] = FESQLValue::Integer(-1);
	if (!TestTrue(TEXT("Queue a replacement with a late SQL failure"),
		Sender.Begin(TEXT("replacement"), Rows) && Sender.IsBaseline() && Stage() && Published(10000))) return false;
	const auto RejectedPacket = Packet;
	Rows.Last().Values[1] = FESQLValue::Integer(20000 + Count - 1);
	if (!TestTrue(TEXT("Rollback keeps the old view and requests the latest cut"),
		Sender.Publish(Rows) && FinishReplicaPackets(Guest, Confirmation, Calls, false) && Receiver.Stale() &&
		Published(10000) && Calls == 1 && RowCalls == 1 && Session->GetRevision() == 2 && CheckStore(Count, 10000, false) &&
		Sender.Acknowledge(Confirmation) && Sender.IsBaseline())) return false;
	if (!TestTrue(TEXT("A populated replacement publishes all old and new images together"),
		Stage() && Published(10000) && Commit() && Published(20000) && Calls == 2 && Changed == Count && RowCalls == 2 &&
		Tracked.Before.Num() == 4 && Tracked.Before[1] == FESQLValue::Integer(10000 + Count - 1) &&
		Tracked.After.Num() == 4 && Tracked.After[1] == Rows.Last().Values[1])) return false;
	if (!TestTrue(TEXT("A stale packet cannot replace or acknowledge the recovered cut"),
		Receiver.ReceiveReplica(RejectedPacket, Replica, Receipt, Confirmation) && Confirmation.IsEmpty() &&
		!Receiver.PendingReplica() && !Receiver.Stale() && Published(20000))) return false;
	if (!TestTrue(TEXT("Resuming unchanged data acknowledges an empty delta without a SQL revision"),
		Sender.Begin(TEXT("replacement"), Rows, Receiver.Stream(), Receiver.Applied()) && !Sender.IsBaseline() &&
		Stage() && Commit() && Session->GetRevision() == 3 && Calls == 2 && RowCalls == 2)) return false;

	Rows.Last().Values[1] = FESQLValue::Null();
	if (!TestTrue(TEXT("A sparse update preserves a visible NULL"),
		Sender.Publish(Rows) && Stage() && Published(20000) && Commit() && Changed == 1 && RowCalls == 3 &&
		Tracked.Mask == 2 && Tracked.After.Num() == 4 && Tracked.After[1] == FESQLValue::Null())) return false;
	Rows.Last().Shown = 5;
	if (!TestTrue(TEXT("Withholding NULL changes only the visibility mask"),
		Sender.Publish(Rows) && Stage() && Commit() && Changed == 1 && RowCalls == 4 && Tracked.Mask == 8 &&
		Tracked.Before.Num() == 4 && Tracked.Before[3] == FESQLValue::Integer(7) &&
		Tracked.After.Num() == 4 && Tracked.After[3] == FESQLValue::Integer(5))) return false;
	Rows.Pop();
	if (!TestTrue(TEXT("Revocation removes the masked row only at publication"),
		Sender.Publish(Rows) && Stage() && Session->FindRow(TEXT("stock"), LastKey) && Commit() &&
		!Session->FindRow(TEXT("stock"), LastKey) && Calls == 5 && Changed == 1 && RowCalls == 5 &&
		Tracked.Before.Num() == 4 && Tracked.Before[3] == FESQLValue::Integer(5) && Tracked.After.IsEmpty())) return false;

	// Empty text and numeric zero hash alike but remain distinct SQLite keys.
	const FESQLKey FirstKey({FESQLValue::Real(0), FESQLValue::Integer(0)});
	if (!TestTrue(TEXT("Distinct colliding observer keys"), GetTypeHash(FirstKey) == GetTypeHash(DerivedKey) &&
		!(FirstKey == DerivedKey))) return false;
	int32 FirstHits = 0, DerivedHits = 0;
	Session->WatchRow(TEXT("stock"), FirstKey, [&](int64, TConstArrayView<FESQLDelta> Changes)
	{
		if (Changes.Num() == 1 && FESQLKey(Changes[0].Key) == FirstKey) ++FirstHits;
	});
	Session->WatchRow(TEXT("stock"), DerivedKey, [&](int64, TConstArrayView<FESQLDelta> Changes)
	{
		if (Changes.Num() == 1 && FESQLKey(Changes[0].Key) == DerivedKey) ++DerivedHits;
	});
	Rows[0].Values[1] = FESQLValue::Integer(123456);
	if (!TestTrue(TEXT("Trigger effects coalesce once and include the extra key's resident cost"),
		Sender.Publish(Rows) && Stage() && !Session->FindRow(TEXT("stock"), DerivedKey) && Commit() &&
		Calls == 6 && Changed == 2 && RowCalls == 5 && CheckStore(Count, 123456, true))) return false;
	Rows.SetNum(1);
	Rows[0].Values[1] = FESQLValue::Integer(123457);
	if (!TestTrue(TEXT("A dense shrink deletes every old key and charges only the surviving row"),
		Sender.Begin(TEXT("shrink"), Rows) && Stage() && Session->FindRow(TEXT("stock"), DerivedKey) &&
		Commit() && Calls == 7 && Changed == Count && RowCalls == 5 && CheckStore(1, 123457, false) &&
		FirstHits == 2 && DerivedHits == 2)) return false;

	Rows[0].Values[1] = FESQLValue::Integer(123);
	if (!TestTrue(TEXT("Queue an update before travel"), Sender.Publish(Rows) && Stage())) return false;
	Guest.Disconnect();
	return TestTrue(TEXT("Disconnect during a delta discards the session and cannot confirm the old worker"),
		!Replica.Session() && !Receiver.PendingReplica() && Receiver.Stale() && Receiver.Rows().IsEmpty() &&
		Receiver.Applied() == 0 && Receiver.PumpReplica(Replica, Confirmation) && Confirmation.IsEmpty() && Calls == 7);
}
#endif
