// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLHostStream.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "ESQLPolicy.h"
#include "ESQLStream.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLNetworkAsyncHostTest, "UnrealExtendedSQL.Network.AsyncHost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLNetworkAsyncHostTest::RunTest(const FString&)
{
	const FString Schema = TEXT("CREATE TABLE parcel(id INTEGER PRIMARY KEY,holder TEXT,amount INTEGER,note TEXT) STRICT;")
		TEXT("CREATE INDEX by_holder ON parcel(holder);");
	const FString Rule = TEXT(R"({
		"table":"parcel","version":1,"key":["id"],"columns":["id","amount","note"],
		"audience":{"kind":"custom","owner_column":"holder","rule":{"id":"worker","version":1,"inputs":["id"]}},
		"column_audiences":{"amount":"everyone","note":"owner"},"json_columns":[],"fields":[],"branch_limits":[]
	})");
	// Verify the real policy callback runs off the game thread, independently of the worker timer.
	FESQLAudienceRule Audience;
	Audience.Id = TEXT("worker");
	Audience.Version = 1;
	Audience.Inputs = {TEXT("id")};
	Audience.Allows = [](const FESQLViewer& Viewer, TConstArrayView<FESQLValue> Inputs)
	{
		return !IsInGameThread() && Viewer.Player == TEXT("ada") && Inputs.Num() == 1 && Inputs[0].IntegerValue == 1;
	};
	auto Policy = MakeShared<FESQLPolicy>();
	const auto Compiled = Policy->Compile(Schema, {Rule}, {Audience});
	if (!TestTrue(TEXT("Compile worker audience. ") + Compiled.Message, Compiled.IsSuccess())) return false;

	FESQLProfile Profile;
	Profile.Id = TEXT("host_projection");
	Profile.InitialSchema = Schema + TEXT("INSERT INTO parcel VALUES(1,'ada',10,'original');")
		TEXT("CREATE TABLE other(id INTEGER PRIMARY KEY) STRICT;");
	Profile.Resident = {{TEXT("parcel"), {TEXT("holder")}}, {TEXT("other"), {}}};
	TSharedPtr<FESQLSession> Source;
	if (!TestTrue(TEXT("Open authority"), FESQLSession::Open(Profile, Source).IsSuccess())) return false;
	ON_SCOPE_EXIT { Source->Close(); };
	const auto Edit = [&](const TCHAR* Sql)
	{
		FESQLCommand Command;
		auto& Statement = Command.Statements.AddDefaulted_GetRef();
		Statement.Sql = Sql;
		Statement.ExpectedChanges = 1;
		bool bDone = false, bOK = false;
		if (!Source->Write(MoveTemp(Command), [&](FESQLResult Result)
			{ bOK = Result.IsSuccess(); bDone = true; })) return false;
		const double Deadline = FPlatformTime::Seconds() + 15;
		while (!bDone && FPlatformTime::Seconds() < Deadline)
		{
			Source->Update();
			if (!bDone) FPlatformProcess::SleepNoStats(.001f);
		}
		if (!bDone) Source->Close();
		return bDone && bOK;
	};
	const auto Pin = [&]() { return Source->PinResidents({TEXT("parcel")}); };
	const auto Original = Pin();
	if (!TestTrue(TEXT("Pin a single table and reject incomplete cuts"), Original.IsValid() &&
		!Source->PinResidents({TEXT("parcel"), TEXT("missing")}) &&
		!Source->PinResidents({TEXT("parcel"), TEXT("parcel")}) &&
		Edit(TEXT("UPDATE parcel SET amount=20,note=hex(zeroblob(4096))")))) return false;
	const auto OwnerCut = Pin();
	if (!TestTrue(TEXT("Reassign before the first worker runs"), OwnerCut.IsValid() &&
		Edit(TEXT("UPDATE parcel SET amount=30,holder='bo'")))) return false;
	const auto Revoked = Pin();
	if (!TestTrue(TEXT("Edit only the hidden field"), Revoked.IsValid() &&
		Edit(TEXT("UPDATE parcel SET note='hidden_update'")))) return false;
	const auto Hidden = Pin();
	const auto Missing = Source->PinResidents({TEXT("other")});
	if (!TestTrue(TEXT("Pinned cuts outlive the authority"), Hidden.IsValid() && Missing.IsValid() &&
		Source->Close().IsSuccess() && !Pin())) return false;

	FESQLHostStream Host;
	FESQLStreamClient Client;
	FESQLViewer Viewer;
	Viewer.Player = TEXT("ada");
	const auto WaitForHost = [](FESQLHostStream& Sender)
	{
		const double Deadline = FPlatformTime::Seconds() + 15;
		while (Sender.Pending())
		{
			if (FPlatformTime::Seconds() >= Deadline || !Sender.Pump()) return false;
			if (Sender.Pending()) FPlatformProcess::SleepNoStats(.001f);
		}
		return true;
	};
	const auto Await = [&]() { return WaitForHost(Host); };
	TArray<uint8> Packet;
	int32 Calls = 0;
	const auto Deliver = [&]()
	{
		TArray<uint8> Receipt, Confirmation;
		// Complete deliveries fit in one short fragment. A revoked 8 KiB note would exceed it.
		if (!Await() || Host.LastWorkerUs() <= 0 || !Host.Pop(Packet) || Packet.Num() >= 256 ||
			!Client.Receive(Packet, [&](const FESQLProjection&) { ++Calls; return true; }, Receipt, Confirmation) ||
			Confirmation.IsEmpty() || !Host.Acknowledge(Receipt) || !Host.Acknowledge(Confirmation) || !Await()) return false;
		return Host.Idle() && !Client.Stale() && Host.Confirmed() == Client.Applied() &&
			Client.Rows().Num() == 1 && Client.Rows()[0].Values.Num() == 3;
	};

	if (!TestTrue(TEXT("Only a completed worker can expose the original committed cut"),
		Host.Begin(TEXT("scope"), Policy, Original.ToSharedRef(), Viewer) && Host.Pending() &&
		!Host.Idle() && !Host.Pop(Packet) && Deliver() && Calls == 1 && Client.Rows()[0].Shown == 7 &&
		Client.Rows()[0].Values[1] == FESQLValue::Integer(10) &&
		Client.Rows()[0].Values[2] == FESQLValue::Text(TEXT("original")))) return false;

	if (!TestTrue(TEXT("A later revocation supersedes pending owner-only bytes"),
		Host.Publish(Policy, OwnerCut.ToSharedRef(), Viewer) && Host.Pending() &&
		Host.Publish(Policy, Original.ToSharedRef(), Viewer) && Host.Pending() &&
		Host.Publish(Policy, Revoked.ToSharedRef(), Viewer) && !Host.Pop(Packet) && Deliver() &&
		Calls == 2 && Client.Rows()[0].Shown == 3 && Client.Rows()[0].Values[1] == FESQLValue::Integer(30) &&
		Client.Rows()[0].Values[2] == FESQLValue::Null())) return false;
	const int64 Prior = Host.Confirmed();
	if (!TestTrue(TEXT("Hidden-only changes emit no bytes or confirmation"),
		Host.Publish(Policy, Hidden.ToSharedRef(), Viewer) && Await() && Host.Idle() &&
		!Host.Pop(Packet) && Host.Confirmed() == Prior)) return false;

	// A new actor can take over while the previous actor is still preparing a private update.
	if (!TestTrue(TEXT("A new stream cannot adopt the old actor's pending projection"),
		Host.Publish(Policy, OwnerCut.ToSharedRef(), Viewer) && Host.Pending() &&
		Host.Begin(TEXT("travel"), Policy, Revoked.ToSharedRef(), Viewer, Client.Stream(), Client.Applied()) &&
		Deliver() && Calls == 3 && Client.Rows()[0].Shown == 3)) return false;

	TArray<uint8> DelayedReceipt, UnexpectedConfirmation;
	if (!TestTrue(TEXT("Part of a large authorized baseline arrives before revocation"),
		Host.Begin(TEXT("new_scope"), Policy, OwnerCut.ToSharedRef(), Viewer) && Await() &&
		Host.Pop(Packet) && Packet.Num() == 2048 && Host.UnansweredCount() == 1 &&
		Client.Receive(Packet, [&](const FESQLProjection&) { ++Calls; return false; },
			DelayedReceipt, UnexpectedConfirmation) && UnexpectedConfirmation.IsEmpty() && Calls == 3)) return false;
	const int64 Interrupted = Client.Stream();
	if (!TestTrue(TEXT("A receipt during projection frees the old window without releasing revoked bytes"),
		Host.Publish(Policy, Revoked.ToSharedRef(), Viewer) && Host.Pending() &&
		Host.Acknowledge(DelayedReceipt) && !Host.Pop(Packet) && Deliver() &&
		Host.UnansweredCount() == 0 && Host.UnansweredBytes() == 0 && Client.Stream() > Interrupted &&
		Calls == 4 && Client.Rows()[0].Shown == 3 && Client.Rows()[0].Values[2] == FESQLValue::Null())) return false;

	// Recycling a slot must never carry owner-only text to the following
	// row. Compare against the public, fully materialized encoder byte for byte.
	auto Everyone = MakeShared<FESQLPolicy>();
	const FString PublicRule = Rule.Replace(
		TEXT(R"("kind":"custom","owner_column":"holder","rule":{"id":"worker","version":1,"inputs":["id"]})"),
		TEXT(R"("kind":"everyone","owner_column":"holder")"));
	auto Pair = MakeShared<FESQLResidentCut>();
	auto& Image = Pair->Images.AddDefaulted_GetRef();
	Image.Table = TEXT("parcel");
	Image.Columns = {TEXT("id"), TEXT("holder"), TEXT("amount"), TEXT("note")};
	Image.Rows = {
		{FESQLValue::Integer(1), FESQLValue::Text(TEXT("ada")), FESQLValue::Integer(-64), FESQLValue::Text(TEXT("mine"))},
		{FESQLValue::Integer(2), FESQLValue::Text(TEXT("bo")), FESQLValue::Integer(64), FESQLValue::Text(TEXT("hidden"))}
	};
	FESQLProjection Expected;
	FESQLStreamServer Reference;
	FESQLHostStream Compact;
	TArray<uint8> ExpectedPacket;
	if (!TestTrue(TEXT("The compact owner projection matches regular wire bytes"),
		Everyone->Compile(Schema, {PublicRule}).IsSuccess() && Everyone->ProjectPinned(*Pair, Viewer, Expected).IsSuccess() &&
		Expected.Num() == 2 && Expected[0].Shown == 7 && Expected[1].Shown == 3 &&
		Reference.Begin(TEXT("compact"), Expected) && Reference.Pop(ExpectedPacket) &&
		Compact.Begin(TEXT("compact"), Everyone, Pair, Viewer) && WaitForHost(Compact) &&
		Compact.Pop(Packet) && Packet == ExpectedPacket)) return false;
	auto Invalid = MakeShared<FESQLResidentCut>(*Pair);
	Invalid->Images[0].Rows[1][0] = FESQLValue::Integer(1);
	FESQLHostStream Failed;
	if (!TestTrue(TEXT("Reject a duplicate after a valid prefix without sending any bytes"),
		Failed.Begin(TEXT("duplicate"), Everyone, Invalid, Viewer) && !WaitForHost(Failed) && !Failed.Pop(Packet))) return false;

	// A fresh sender can replay the compact baseline and resume even when
	// the guest's terminal confirmation never reached the authority.
	FESQLHostStream Replay;
	FESQLStreamClient Returning;
	TArray<uint8> Receipt, Reply;
	if (!TestTrue(TEXT("Start from a guest's old serial"),
		Replay.Begin(TEXT("replay"), Policy, Original.ToSharedRef(), Viewer, 11, 4) &&
		WaitForHost(Replay) && Replay.Stream() == 12 && Replay.Pop(Packet))) return false;
	Packet.Last() ^= 1;
	const auto Accept = [](const FESQLProjection& Rows) { return Rows.Num() == 1 && Rows[0].Values.Num() == 3; };
	if (!TestTrue(TEXT("Recover with the original authorized cells and a new serial"),
		!Returning.Receive(Packet, Accept, Receipt, Reply) && Replay.Acknowledge(Receipt) &&
		Replay.Acknowledge(Reply) && WaitForHost(Replay) && Replay.Stream() == 13 && Replay.Pop(Packet) &&
		Returning.Receive(Packet, Accept, Receipt, Reply) && Replay.Acknowledge(Receipt) &&
		!Reply.IsEmpty() && Returning.Rows()[0].Values[2] == FESQLValue::Text(TEXT("original")))) return false;
	if (!TestTrue(TEXT("A lost confirmation resumes the compact baseline with a revocation delta"),
		Replay.Begin(TEXT("replay"), Policy, Revoked.ToSharedRef(), Viewer, Returning.Stream(), Returning.Applied()) &&
		WaitForHost(Replay) && !Replay.IsBaseline() && Replay.Pop(Packet) &&
		Returning.Receive(Packet, Accept, Receipt, Reply) && Replay.Acknowledge(Receipt) &&
		Replay.Acknowledge(Reply) && WaitForHost(Replay) && Replay.Idle() && Replay.Confirmed() == 2 &&
		Returning.Rows()[0].Shown == 3 && Returning.Rows()[0].Values[2] == FESQLValue::Null())) return false;

	return TestTrue(TEXT("A cut missing the source table fails without exposing queued private bytes"),
		Host.Publish(Policy, OwnerCut.ToSharedRef(), Viewer) &&
		(!Host.Publish(Policy, Missing.ToSharedRef(), Viewer) || !Await()) && !Host.Pop(Packet));
}

#endif
