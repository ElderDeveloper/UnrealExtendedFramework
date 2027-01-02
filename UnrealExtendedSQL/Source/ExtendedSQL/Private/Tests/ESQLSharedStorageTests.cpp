// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSharedStorage.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLSharedPackage.h"
#include "ESQLSharedRecord.h"
#include "Misc/AutomationTest.h"

namespace ESQL::SharedStorageTest
{
	/** An online service in memory. Every call answers at once. */
	class FMemoryStorage final : public IESQLSharedStorage
	{
	public:
		FString Text;
		int64 Version = 0;
		double Age = -1;
		TMap<FString, TArray<uint8>> Files;
		bool bOffline = false;
		/** Every write of the record arrives, but no answer comes back. */
		bool bLoseAnswers = false;
		/** Runs once before the next write of the record, like a faster PC. */
		TFunction<void()> Before;

		virtual void ReadRecord(FRead Done) override
		{
			if (bOffline) return Done(EESQLStatus::TimedOut, {});
			if (!Version) return Done(EESQLStatus::NotFound, {});
			Done(EESQLStatus::Completed, {Text, LexToString(Version), Age});
		}
		virtual void WriteRecord(const FString& Expected, const FString& NewText, FWritten Done) override
		{
			if (const auto First = MoveTemp(Before)) { Before = {}; First(); }
			if (bOffline) return Done(EESQLStatus::TimedOut, {});
			if (!Expected.Equals(Version ? LexToString(Version) : FString())) return Done(EESQLStatus::InUse, {});
			Text = NewText;
			++Version;
			if (bLoseAnswers) return Done(EESQLStatus::OutcomeUnknown, {});
			Done(EESQLStatus::Completed, LexToString(Version));
		}
		virtual void ReadFile(const FString& Name, int32 MaxBytes, FBytes Done) override
		{
			const auto* Found = Files.Find(Name);
			if (bOffline || !Found) return Done(bOffline ? EESQLStatus::TimedOut : EESQLStatus::NotFound, {});
			if (Found->Num() > MaxBytes) return Done(EESQLStatus::TooLarge, {});
			Done(EESQLStatus::Completed, *Found);
		}
		virtual void WriteFile(const FString& Name, TSharedRef<const TArray<uint8>> Bytes, FDone Done) override
		{
			if (bOffline) return Done(EESQLStatus::TimedOut);
			Files.Add(Name, *Bytes);
			Done(EESQLStatus::Completed);
		}
		virtual void DeleteFile(const FString& Name, FDone Done) override
		{
			if (bOffline) return Done(EESQLStatus::TimedOut);
			Files.Remove(Name);
			Done(EESQLStatus::Completed);
		}
	};

	/** One PC that uses the included hosting method. */
	struct FHost
	{
		TSharedRef<FMemoryStorage> Storage;
		FESQLStorageHosting Method;
		FString Name;
		FGuid Reservation = FGuid::NewGuid();
		FESQLSharedReply Last;
		const FString World = TEXT("0123456789ABCDEF0123456789ABCDEF");

		FHost(const TSharedRef<FMemoryStorage>& InStorage, const TCHAR* InName, const TSharedRef<double>& Clock)
			: Storage(InStorage), Method(InStorage, 2, [Clock]{ return *Clock; }), Name(InName) {}

		IESQLSharedHosting::FDone Keep() { return [this](FESQLSharedReply Reply) { Last = MoveTemp(Reply); }; }
		FESQLSharedClaim Claim(EESQLSharedTakeOver TakeOver = EESQLSharedTakeOver::Never) const
		{
			FESQLSharedClaim Out;
			Out.Reservation = Reservation;
			Out.HostId = TEXT("id_") + Name;
			Out.HostName = Name;
			Out.Join = TEXT("lobby_") + Name;
			Out.LeaseSeconds = 60;
			Out.TakeOver = TakeOver;
			return Out;
		}
		bool Reserve(const FESQLSharedClaim& With) { Method.Reserve(With, Keep()); return Last.Result.IsSuccess(); }
		bool Reserve(EESQLSharedTakeOver TakeOver = EESQLSharedTakeOver::Never) { return Reserve(Claim(TakeOver)); }
		bool Renew() { Method.Renew(Reservation, TEXT("lobby_") + Name, Keep()); return Last.Result.IsSuccess(); }
		bool Release(bool bComplete) { Method.Release(Reservation, bComplete, Keep()); return Last.Result.IsSuccess(); }
		const FESQLSharedState& Look() { Method.Look(Keep()); return Last.State; }
		bool Publish(int64 Sequence, int64 Revision)
		{
			const auto Bytes = MakeShared<TArray<uint8>>(TArray<uint8>{1, 2, uint8(Revision)});
			FESQLSharedCopy Copy;
			Copy.Id = FGuid::NewGuid();
			Copy.Sequence = Sequence;
			Copy.Epoch = Look().Epoch;
			Copy.Revision = Revision;
			Copy.Version = 1;
			Copy.Bytes = Bytes->Num();
			Copy.SavedUtc = FDateTime(2027, 1, 2);
			Method.Publish(Reservation, World, Copy, Bytes, Keep());
			return Last.Result.IsSuccess();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLSharedStorageTest, "UnrealExtendedSQL.Portable.SharedStorage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLSharedStorageTest::RunTest(const FString&)
{
	using namespace ESQL::SharedStorageTest;
	const auto Clock = MakeShared<double>(1000);
	const auto Storage = MakeShared<FMemoryStorage>();
	FHost Ada(Storage, TEXT("ada"), Clock), Bo(Storage, TEXT("bo"), Clock);

	// Hand the world over.
	TestTrue(TEXT("Nothing stored is an empty state"), !Ada.Look().IsHosted() && Ada.Last.Result.IsSuccess() && !Ada.Last.State.Newest());
	if (!TestTrue(TEXT("The first host starts the first epoch"), Ada.Reserve() && Ada.Last.State.Epoch == 1)) return false;
	TestTrue(TEXT("Only one host"), !Bo.Reserve() && Bo.Last.Result.Status == EESQLStatus::InUse && !Bo.Last.bLost);
	TestTrue(TEXT("The others can join it"), Bo.Last.State.HostName.Equals(TEXT("ada")) && Bo.Last.State.Join.Equals(TEXT("lobby_ada")));
	TestTrue(TEXT("Copies follow each other"), Ada.Publish(1, 10) && !Ada.Publish(1, 11) && Ada.Last.Result.Status == EESQLStatus::Refused && Ada.Publish(2, 12));
	TestTrue(TEXT("The oldest file goes"), Ada.Publish(3, 13) && Ada.Look().Copies.Num() == 2 && Storage->Files.Num() == 2);
	TestTrue(TEXT("The newest copy comes first"), Bo.Look().Newest() && Bo.Look().Newest()->Revision == 13 && Bo.Look().WorldId.Equals(Ada.World));
	TestTrue(TEXT("A stranger cannot store, renew or release"), !Bo.Publish(4, 14) && Bo.Last.bLost && !Bo.Renew() && Bo.Last.bLost && !Bo.Release(true) &&
		Storage->Files.Num() == 2);
	TestTrue(TEXT("A finished host passes its epoch on"), Ada.Release(true) && Bo.Reserve() && Bo.Last.State.Epoch == 1);
	Ada.Reservation = FGuid::NewGuid();
	TestTrue(TEXT("An unfinished one ends it"), Bo.Publish(4, 14) && Bo.Release(false) && Ada.Reserve() && Ada.Last.State.Epoch == 2);

	// Silence. This service does not tell how old its record is, so only the time counts that a PC has watched.
	Bo.Reservation = FGuid::NewGuid();
	TestTrue(TEXT("Wait for the whole lease"), !Bo.Reserve(EESQLSharedTakeOver::WhenSilent) && Bo.Last.WaitSeconds == 60);
	*Clock += 50;
	TestTrue(TEXT("A sign of life starts it again"), Ada.Renew() && !Bo.Reserve(EESQLSharedTakeOver::WhenSilent) && Bo.Last.WaitSeconds == 60);
	*Clock += 61;
	auto Back = Ada.Claim();
	Back.Reservation = FGuid::NewGuid();
	Back.Mine.Add(Ada.Reservation);
	Back.Continues = Ada.Reservation;
	TestTrue(TEXT("Replace a silent host"), Bo.Reserve(EESQLSharedTakeOver::WhenSilent) && Bo.Last.State.Epoch == 3);
	TestTrue(TEXT("The replaced host leaves nothing behind"), !Ada.Publish(5, 15) && Ada.Last.bLost && Storage->Files.Num() == 2);
	Back.TakeOver = EESQLSharedTakeOver::Now;
	TestTrue(TEXT("It cannot go on either"), !Ada.Reserve(Back) && Ada.Last.bLost);
	Storage->Age = 61;
	Ada.Reservation = FGuid::NewGuid();
	TestTrue(TEXT("The age from the service counts at once"), Ada.Reserve(EESQLSharedTakeOver::WhenSilent) && Ada.Last.State.Epoch == 4);
	Storage->Age = -1;
	Back.Mine = {Ada.Reservation};
	Back.Continues = Ada.Reservation;
	Back.TakeOver = EESQLSharedTakeOver::Never;
	TestTrue(TEXT("A host that comes back keeps its epoch"), Ada.Reserve(Back) && Ada.Last.State.Epoch == 4);
	Ada.Reservation = Back.Reservation;

	// The network between them.
	Storage->bLoseAnswers = true;
	TestTrue(TEXT("Lost answers store the copy once"), Ada.Publish(5, 15) && Ada.Look().Newest()->Sequence == 5 && Ada.Last.State.Copies.Num() == 2);
	Storage->bLoseAnswers = false;
	Storage->Before = [&]{ ++Storage->Version; };
	TestTrue(TEXT("Try again after somebody else was faster"), Ada.Renew());
	Storage->bOffline = true;
	TestTrue(TEXT("Offline is not a lost world"), !Ada.Renew() && !Ada.Last.bLost && Ada.Last.Result.Status == EESQLStatus::TimedOut);
	Storage->bOffline = false;
	TestTrue(TEXT("Go on afterwards"), Ada.Publish(6, 16) && Ada.Release(true) && !Ada.Look().IsHosted() && Ada.Last.State.bComplete);

	// The record itself.
	FESQLSharedState State = Ada.Last.State, Read;
	State.Reservation = FGuid::NewGuid();
	State.HostId = FString::ChrN(ESQL::Shared::MaxHostId, 'i');
	State.HostName = FString::ChrN(ESQL::Shared::MaxHostName, 'n');
	State.Join = FString::ChrN(ESQL::Shared::MaxJoin, 'j');
	State.LeaseSeconds = 60;
	State.Pending = FGuid::NewGuid();
	State.Epoch = 9007199254740991;
	while (State.Copies.Num() < ESQL::Shared::MaxCopies)
	{
		FESQLSharedCopy Older = State.Copies.Last();
		--Older.Sequence;
		State.Copies.Add(Older);
	}
	while (State.Discard.Num() < ESQL::Shared::MaxDiscard) State.Discard.Add(FGuid::NewGuid());
	const FString Text = ESQL::Shared::WriteState(State);
	TestTrue(TEXT("The longest record stays small"), Text.Len() < 1500);
	TestTrue(TEXT("Read it back"), ESQL::Shared::ReadState(Text, Read).IsSuccess() && ESQL::Shared::WriteState(Read).Equals(Text) &&
		Read.Epoch == State.Epoch && Read.Copies.Num() == State.Copies.Num() && Read.Copies[0].SavedUtc == State.Copies[0].SavedUtc);
	for (int32 Length = 0; Length < Text.Len(); ++Length)
		if (!TestTrue(TEXT("Refuse half a record"), ESQL::Shared::ReadState(Text.Left(Length), Read).Status == EESQLStatus::Damaged)) return false;
	TestTrue(TEXT("Leave the record of a newer game alone"),
		ESQL::Shared::ReadState(Text.Replace(TEXT("\"esql\":1"), TEXT("\"esql\":2")), Read).Status == EESQLStatus::TooNew);

	// The files.
	ESQL::PlatformSave::FEnvelope Save, Loaded;
	Save.Generation = FGuid::NewGuid();
	Save.Sequence = 1;
	Save.WorldId = Ada.World;
	Save.Epoch = 1;
	Save.Version = 1;
	Save.Database.SetNumZeroed(8192);
	Save.Database[5000] = 7;
	TArray<uint8> Packed;
	if (!TestTrue(TEXT("Pack"), ESQL::Shared::Pack(TEXT("farm"), Save, 16384, Packed).IsSuccess())) return false;
	TestTrue(TEXT("Smaller than the world"), Packed.Num() < 1024);
	TestTrue(TEXT("Unpack"), ESQL::Shared::Unpack(TEXT("farm"), Packed, 16384, Loaded).IsSuccess() && Loaded.Database == Save.Database &&
		Loaded.Generation == Save.Generation);
	TestTrue(TEXT("Limits count what comes out"), ESQL::Shared::Pack(TEXT("farm"), Save, 8192, Packed).Status == EESQLStatus::TooLarge &&
		ESQL::Shared::Unpack(TEXT("farm"), Packed, 8192, Loaded).Status == EESQLStatus::TooLarge);
	TArray<uint8> Huge = Packed;
	for (int32 Index = 8; Index < 12; ++Index) Huge[Index] = 255;
	TestTrue(TEXT("An absurd size is refused before it is allocated"), ESQL::Shared::Unpack(TEXT("farm"), Huge, 16384, Loaded).Status == EESQLStatus::TooLarge);
	TestFalse(TEXT("Keep the worlds of other profiles out"), ESQL::Shared::Unpack(TEXT("mine"), Packed, 16384, Loaded).IsSuccess());
	for (int32 Index = 0; Index < Packed.Num(); ++Index)
	{
		TArray<uint8> Bad = Packed;
		Bad[Index] ^= 1;
		// Compressed data can say the same thing in different ways. Nothing but the same world may come out.
		if (!TestTrue(TEXT("Refuse a changed world"), !ESQL::Shared::Unpack(TEXT("farm"), Bad, 16384, Loaded).IsSuccess() ||
			(Loaded.Database == Save.Database && Loaded.Generation == Save.Generation && Loaded.WorldId.Equals(Save.WorldId)))) return false;
		Bad.SetNum(Index);
		if (!TestFalse(TEXT("Refuse half a file"), ESQL::Shared::Unpack(TEXT("farm"), Bad, 16384, Loaded).IsSuccess())) return false;
	}
	return !HasAnyErrors();
}

#endif
