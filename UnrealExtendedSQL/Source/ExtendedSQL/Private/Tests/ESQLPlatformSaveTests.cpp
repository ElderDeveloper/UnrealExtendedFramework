// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPlatformSave.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_PLATFORM_SAVES

#include "ESQLSaveEnvelope.h"
#include "ESQLWorldInternal.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

namespace ESQL::PlatformSaveTests
{
	// No platform login, disk path or real player slot required.
	class FMemoryProvider final : public IESQLSaveProvider
	{
	public:
		TMap<FString, TArray<uint8>> Copies;
		FString LastKey;
		FWritten Held;
		int32 Writes = 0;
		bool bCurrent = true, bUnavailable = false, bDamage = false, bDelay = false;

		bool IsCurrent() const override { return bCurrent; }

		void Read(const FString& Key, int32 MaxBytes, FRead Done) override
		{
			if (bUnavailable) return Done(EESQLStatus::StorageFailed, {});
			const auto* Bytes = Copies.Find(Key);
			if (!Bytes) return Done(EESQLStatus::NotFound, {});
			if (Bytes->Num() > MaxBytes) return Done(EESQLStatus::TooLarge, {});
			Done(EESQLStatus::Completed, *Bytes);
		}

		void Write(const FString& Key, TSharedRef<TArray<uint8>> Bytes, FWritten Done) override
		{
			++Writes;
			LastKey = Key;
			if (bDamage) Bytes->Last() ^= 1; // Also change the submitter's buffer.
			Copies.Add(Key, *Bytes);
			if (bDelay) Held = MoveTemp(Done);
			else Done(EESQLStatus::Completed);
		}
	};

	static FESQLPlatformSlot MakeSlot()
	{
		FESQLPlatformSlot Slot;
		Slot.UserKey = TEXT("user_1");
		Slot.SlotId = TEXT("campaign");
		Slot.Plan.ProfileId = TEXT("portable_save");
		Slot.Resident = {{TEXT("inventory"), {}, false}};
		auto& Release = Slot.Plan.Releases.AddDefaulted_GetRef();
		Release.Version = 1;
		Release.Schema = TEXT("CREATE TABLE inventory(id INTEGER PRIMARY KEY, amount INTEGER NOT NULL) STRICT;");
		Release.WorldSeed = TEXT("INSERT INTO inventory VALUES(1,10),(2,5);");
		return Slot;
	}

	static bool Drain(const TSharedPtr<FESQLSession>& Session)
	{
		const double End = FPlatformTime::Seconds() + 10;
		while (Session->NumPending() && FPlatformTime::Seconds() < End)
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(0.001f);
		}
		return Session->NumPending() == 0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLPlatformSaveTest, "UnrealExtendedSQL.Portable.PlatformSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLPlatformSaveTest::RunTest(const FString&)
{
	using namespace ESQL::PlatformSaveTests;
	// Win64 length prefixes count this supplementary character as two UTF-16 units.
	FESQLRelease Unicode;
	Unicode.Version = 1;
	Unicode.Schema = UTF8_TO_TCHAR("\xf0\x90\x80\x80");
	constexpr char Canonical[] = "1:115:0001_schema.sql2:\xf0\x90\x80\x80" "0:0:0:0:1:0";
	TestEqual(TEXT("Match the authoring host's release checksum"), FESQLWorld::Checksum(Unicode),
		ESQL::World::Fingerprint(Canonical, sizeof(Canonical) - 1));
	const auto Provider = MakeShared<FMemoryProvider>();
	auto Slot = MakeSlot();
	FESQLPlatformSave Store(Provider, Slot), Other(Provider, Slot);
	FESQLPlatformResult Last;
	int32 Calls = 0;
	const auto Done = [&](FESQLPlatformResult R) { ++Calls; Last = MoveTemp(R); };
	Store.Open(false, Done);
	TestTrue(TEXT("Missing is explicit"), Last.Result.Status == EESQLStatus::NotFound);
	Store.Open(true, Done);
	auto World = Last.Session;
	if (!TestTrue(TEXT("Start in memory. ") + Last.Result.Message, World && !Last.Sequence && !Provider->Writes)) return false;
	const FString Id = World->GetWorldId();
	const int64 Epoch = World->GetWorldEpoch();
	Other.Open(true, Done);
	auto Stale = Last.Session;
	ON_SCOPE_EXIT { if (World) World->Close(); if (Stale) Stale->Close(); };
	if (!TestTrue(TEXT("Second independent session before first save"), Stale && Stale->GetWorldId() != Id)) return false;

	FESQLCommand Command;
	Command.Statements.AddDefaulted_GetRef().Sql = TEXT("DELETE FROM inventory WHERE id=2");
	World->Write(MoveTemp(Command), {});
	World->OnCollect().AddLambda([](FESQLCommand& Collected)
	{
		Collected.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE inventory SET amount=amount+1 WHERE id=1");
	});
	Store.Save(Done);
	FESQLCommand Later;
	Later.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE inventory SET amount=99 WHERE id=1");
	World->Write(MoveTemp(Later), {});
	if (!TestTrue(TEXT("Drain save and subsequent write"), Drain(World))) return false;
	if (!TestTrue(TEXT("Verified first generation. ") + Last.Result.Message, Last.Result.IsSuccess() &&
		Last.Sequence == 1 && Last.Generation.IsValid() && Last.Result.Revision < World->GetRevision())) return false;
	const FGuid First = Last.Generation;
	const int64 Revision = Last.Result.Revision;
	// Simulate a separate provider with opaque game bytes paired to this exact SQL revision.
	// Never deserialize synthetic object data in the test.
	{
		using namespace ESQL::PlatformSave;
		auto PairedSlot = Slot;
		PairedSlot.bPaired = true;
		const auto PairProvider = MakeShared<FMemoryProvider>();
		const FString Key = Provider->LastKey.LeftChop(2);
		FEnvelope Pair;
		if (!TestTrue(TEXT("Read SQL fixture"), Decode(Key, Provider->Copies.FindChecked(Provider->LastKey),
			Slot.MaxBytes, Pair).IsSuccess())) return false;
		Pair.Paired = {1, 3, 5};
		if (!TestTrue(TEXT("Prepare paired fixture"), Encode(Key, Pair, Slot.MaxBytes,
			PairProvider->Copies.Add(Provider->LastKey)).IsSuccess())) return false;
		FESQLPlatformSave LoadPair(PairProvider, PairedSlot);
		LoadPair.Open(false, Done);
		if (!TestTrue(TEXT("Load matching paired bytes"), Last.Session && Last.bHasPairedData &&
			Last.PairedData == Pair.Paired && Last.Session->GetRevision() == Revision)) return false;
		Last.Session->Close();
		FESQLRelease Second;
		Second.Version = 2;
		Second.Schema = PairedSlot.Plan.Releases[0].Schema;
		PairedSlot.Plan.Releases.Add(MoveTemp(Second));
		FESQLPlatformSave Newer(PairProvider, PairedSlot);
		Newer.Open(true, Done);
		TestTrue(TEXT("Refuse SQL upgrade without paired game migration"), Last.Result.Status == EESQLStatus::UpgradeFailed &&
			!Last.Session && Last.PairedData.IsEmpty() && !PairProvider->Writes);
	}
	Other.Save(Done);
	TestTrue(TEXT("A stale session cannot replace it"), Drain(Stale) && Last.Result.Status == EESQLStatus::InUse &&
		Provider->Writes == 1);
	Stale->Close();

	Provider->bDamage = true;
	Store.Save(Done);
	TestTrue(TEXT("Readback detects in-place mutation"), Drain(World) && Last.Result.Status == EESQLStatus::OutcomeUnknown);
	Provider->bDamage = false;
	World->Close();
	Provider->bUnavailable = true;
	Store.Open(true, Done);
	TestTrue(TEXT("Unavailable is never missing"), Last.Result.Status == EESQLStatus::StorageFailed && !Last.Session);
	Provider->bUnavailable = false;
	Store.Open(false, Done);
	World = Last.Session;
	if (!TestTrue(TEXT("Recover earlier copy. ") + Last.Result.Message, World && Last.Generation == First &&
		Last.bDamagedCopy && Last.WorldId == Id && World->GetWorldEpoch() == Epoch && World->GetRevision() == Revision))
		return false;
	const FESQLKey One({FESQLValue::Integer(1)}), Two({FESQLValue::Integer(2)});
	const auto* Row = World->FindRow(TEXT("inventory"), One);
	TestTrue(TEXT("Include collection, exclude later writes and never replay the seed"),
		Row && Row->Num() == 2 && (*Row)[1].IntegerValue == 11 && !World->FindRow(TEXT("inventory"), Two));

	Provider->bDelay = true;
	Store.Save(Done);
	if (!TestTrue(TEXT("Delay the acknowledgement"), Drain(World) && bool(Provider->Held))) return false;
	const int32 BeforeCancel = Calls;
	Store.Cancel();
	TestTrue(TEXT("Cancellation after submission"), Calls == BeforeCancel + 1 && Last.Result.Status == EESQLStatus::OutcomeUnknown);
	const FGuid Attempt = Last.Generation;
	Other.Inspect(Done);
	TestTrue(TEXT("No overtaking an unresolved write"), Last.Result.Status == EESQLStatus::Busy);
	Provider->bDelay = false;
	auto Ack = MoveTemp(Provider->Held);
	Ack(EESQLStatus::Completed);
	TestEqual(TEXT("Late acknowledgement cannot complete twice"), Calls, BeforeCancel + 2);
	Store.Inspect(Done);
	TestTrue(TEXT("Reconcile the submitted generation"), Last.Result.IsSuccess() && Last.Generation == Attempt);
	Store.Save(Done);
	TestTrue(TEXT("Continue from confirmed generation"), Drain(World) && Last.Result.IsSuccess() && Last.Sequence == 3);
	const FGuid Third = Last.Generation;
	World->Close();

	Slot.bPaired = true;
	FESQLPlatformSave Paired(Provider, Slot);
	Paired.Open(true, Done);
	TestTrue(TEXT("Never mix paired and SQL-only worlds"), Last.Result.Status == EESQLStatus::InvalidProfile);
	Slot.bPaired = false;
	auto& Next = Slot.Plan.Releases.AddDefaulted_GetRef();
	Next.Version = 2;
	Next.Schema = TEXT("CREATE TABLE inventory(id INTEGER PRIMARY KEY, amount INTEGER NOT NULL, bonus INTEGER NOT NULL DEFAULT 7) STRICT;");
	FESQLPlatformSave Upgrade(Provider, Slot);
	Upgrade.Open(false, Done);
	World = Last.Session;
	if (!TestTrue(TEXT("Upgrade a private copy. ") + Last.Result.Message, World && Last.Generation == Third &&
		Last.WorldId == Id && Last.Version == 2 && Provider->Writes == 4)) return false;
	Row = World->FindRow(TEXT("inventory"), One);
	TestTrue(TEXT("Migration preserves the row and fills its new field"),
		Row && Row->Num() == 3 && (*Row)[1].IntegerValue == 11 && (*Row)[2].IntegerValue == 7);
	Upgrade.Save(Done);
	if (!TestTrue(TEXT("Publish the upgrade"), Drain(World) && Last.Result.IsSuccess() && Last.Sequence == 4)) return false;
	World->Close();
	const FGuid Fourth = Last.Generation;
	Store.Open(true, Done);
	TestTrue(TEXT("Older build cannot open newer world"), Last.Result.Status == EESQLStatus::TooNew);
	Store.Delete(Fourth, Done);
	TestTrue(TEXT("Older build cannot delete newer world"), Last.Result.Status == EESQLStatus::TooNew);
	Upgrade.Delete(Third, Done);
	TestTrue(TEXT("Require exact generation"), Last.Result.Status == EESQLStatus::InUse);
	Upgrade.Delete(Fourth, Done);
	if (!TestTrue(TEXT("Write two deletion markers"), Last.Result.IsSuccess() && Last.bDeleted && Last.Sequence == 6)) return false;
	Provider->Copies.FindChecked(Provider->LastKey).Last() ^= 1;
	Upgrade.Open(false, Done);
	TestTrue(TEXT("Damaged second marker cannot revive the save"), Last.bDeleted && Last.bDamagedCopy &&
		Last.Result.Status == EESQLStatus::NotFound);
	Upgrade.Open(true, Done);
	World = Last.Session;
	TestTrue(TEXT("Explicit recreation gets a fresh identity"), World && Last.WorldId != Id && !Last.bDeleted);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLPlatformSaveRefusalTest, "UnrealExtendedSQL.Portable.PlatformSaveRefusals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLPlatformSaveRefusalTest::RunTest(const FString&)
{
	using namespace ESQL::PlatformSaveTests;
	const auto Provider = MakeShared<FMemoryProvider>();
	auto Slot = MakeSlot();
	Slot.MaxBytes = 4096;
	FESQLPlatformSave Store(Provider, Slot);
	FESQLPlatformResult Last;
	const auto Done = [&](FESQLPlatformResult R) { Last = MoveTemp(R); };
	Store.Open(true, Done);
	auto World = Last.Session;
	if (!TestTrue(TEXT("Create small-budget world. ") + Last.Result.Message, !!World)) return false;
	ON_SCOPE_EXIT { if (World) World->Close(); };
	Store.Save(Done);
	TestTrue(TEXT("Refuse oversize before storage"), Drain(World) && Last.Result.Status == EESQLStatus::TooLarge);
	Provider->bCurrent = false;
	Store.Save(Done);
	TestTrue(TEXT("Refuse signed-out player"), Last.Result.Status == EESQLStatus::AccessDenied);
	World->Close();
	Provider->bCurrent = true;
	Slot.bPaired = true;
	FESQLPlatformSave Paired(Provider, Slot);
	Paired.Open(true, Done);
	World = Last.Session;
	if (!TestTrue(TEXT("New paired world"), !!World)) return false;
	Paired.Save(Done);
	TestTrue(TEXT("Refuse unpaired capture"), Last.Result.Status == EESQLStatus::InvalidArgument);
	TestEqual(TEXT("No failed capture touched the provider"), Provider->Writes, 0);
	return true;
}

#endif
