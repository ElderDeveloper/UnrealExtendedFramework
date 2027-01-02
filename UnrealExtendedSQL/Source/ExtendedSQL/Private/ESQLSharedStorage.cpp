// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSharedStorage.h"

#include "Dom/JsonObject.h"
#include "ESQLSharedRecord.h"
#include "ESQLStorageInternal.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/Archive.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace ESQL::Shared
{
	namespace
	{
		constexpr int32 RecordFormat = 1;
		// A JSON number is a double.
		constexpr double MaxNumber = 9007199254740991.0;

		bool ParseId(const TSharedPtr<FJsonValue>& Field, FGuid& Out)
		{
			FString Text;
			return Field && Field->TryGetString(Text) && Text.Len() == 32 && FGuid::ParseExact(Text, EGuidFormats::Digits, Out) && Out.IsValid();
		}

		bool ParseNumber(const TSharedPtr<FJsonValue>& Field, double Max, int64& Out)
		{
			double Value = 0;
			if (!Field || !Field->TryGetNumber(Value) || !(Value >= 0 && Value <= Max) || FMath::FloorToDouble(Value) != Value) return false;
			Out = static_cast<int64>(Value);
			return true;
		}

		bool ParseText(const FJsonObject& Object, const TCHAR* Name, int32 MaxLength, FString& Out)
		{
			return !Object.HasField(Name) || (Object.TryGetStringField(Name, Out) && Out.Len() <= MaxLength);
		}

		bool ParseIds(const FJsonObject& Object, const TCHAR* Name, int32 MaxCount, TArray<FGuid>& Out)
		{
			if (!Object.HasField(Name)) return true;
			const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
			if (!Object.TryGetArrayField(Name, Items) || Items->Num() > MaxCount) return false;
			for (const auto& Item : *Items)
				if (!ParseId(Item, Out.AddDefaulted_GetRef())) return false;
			return true;
		}

		// id, sequence, epoch, revision, world release, size of the file, time
		bool ParseCopy(const TSharedPtr<FJsonValue>& Item, FESQLSharedCopy& Out)
		{
			const TArray<TSharedPtr<FJsonValue>>* Fields = nullptr;
			int64 Version = 0, Bytes = 0, Seconds = 0;
			if (!Item || !Item->TryGetArray(Fields) || Fields->Num() != 7 || !ParseId((*Fields)[0], Out.Id) ||
				!ParseNumber((*Fields)[1], MaxNumber, Out.Sequence) || !ParseNumber((*Fields)[2], MaxNumber, Out.Epoch) ||
				!ParseNumber((*Fields)[3], MaxNumber, Out.Revision) || !ParseNumber((*Fields)[4], MAX_int32, Version) ||
				!ParseNumber((*Fields)[5], MAX_int32, Bytes) || !ParseNumber((*Fields)[6], 4102444800.0, Seconds) ||
				!Out.Sequence || !Out.Epoch || !Version || !Bytes) return false;
			Out.Version = static_cast<int32>(Version);
			Out.Bytes = static_cast<int32>(Bytes);
			Out.SavedUtc = FDateTime::FromUnixTimestamp(Seconds);
			return true;
		}

		bool Parse(const FJsonObject& Root, FESQLSharedState& Out)
		{
			if (!ParseId(Root.TryGetField(TEXT("stamp")), Out.Stamp) || !ParseNumber(Root.TryGetField(TEXT("epoch")), MaxNumber, Out.Epoch) ||
				!Root.TryGetBoolField(TEXT("complete"), Out.bComplete) || !ParseIds(Root, TEXT("discard"), 16, Out.Discard) ||
				(Root.HasField(TEXT("pending")) && !ParseId(Root.TryGetField(TEXT("pending")), Out.Pending))) return false;
			if (Root.HasField(TEXT("world")))
			{
				FGuid World;
				if (!ParseId(Root.TryGetField(TEXT("world")), World)) return false;
				Out.WorldId = World.ToString(EGuidFormats::Digits);
			}
			if (Root.HasField(TEXT("host")))
			{
				const TSharedPtr<FJsonObject>* Host = nullptr;
				int64 Lease = 0;
				if (!Root.TryGetObjectField(TEXT("host"), Host) || !ParseId((*Host)->TryGetField(TEXT("key")), Out.Reservation) ||
					!ParseNumber((*Host)->TryGetField(TEXT("lease")), 86400, Lease) || !Lease ||
					!ParseText(**Host, TEXT("id"), MaxHostId, Out.HostId) || !ParseText(**Host, TEXT("name"), MaxHostName, Out.HostName) ||
					!ParseText(**Host, TEXT("join"), MaxJoin, Out.Join)) return false;
				Out.LeaseSeconds = static_cast<int32>(Lease);
			}
			const TArray<TSharedPtr<FJsonValue>>* Copies = nullptr;
			if (!Root.TryGetArrayField(TEXT("copies"), Copies) || Copies->Num() > 16) return false;
			for (const auto& Item : *Copies)
			{
				FESQLSharedCopy Copy;
				if (!ParseCopy(Item, Copy) || Copy.Epoch > Out.Epoch ||
					(!Out.Copies.IsEmpty() && Copy.Sequence >= Out.Copies.Last().Sequence)) return false;
				Out.Copies.Add(MoveTemp(Copy));
			}
			return Out.Copies.IsEmpty() || !Out.WorldId.IsEmpty();
		}
	}

	FString Digits(const FGuid& Id)
	{
		return Id.ToString(EGuidFormats::Digits).ToLower();
	}

	FString FileName(const FGuid& Copy)
	{
		return TEXT("world_") + Digits(Copy);
	}

	FString WriteState(const FESQLSharedState& State)
	{
		const auto Root = MakeShared<FJsonObject>();
		Root->SetNumberField(TEXT("esql"), RecordFormat);
		Root->SetStringField(TEXT("stamp"), Digits(State.Stamp));
		if (!State.WorldId.IsEmpty()) Root->SetStringField(TEXT("world"), State.WorldId.ToLower());
		Root->SetNumberField(TEXT("epoch"), static_cast<double>(State.Epoch));
		Root->SetBoolField(TEXT("complete"), State.bComplete);
		if (State.IsHosted())
		{
			const auto Host = MakeShared<FJsonObject>();
			Host->SetStringField(TEXT("key"), Digits(State.Reservation));
			Host->SetStringField(TEXT("id"), State.HostId);
			if (!State.HostName.IsEmpty()) Host->SetStringField(TEXT("name"), State.HostName);
			if (!State.Join.IsEmpty()) Host->SetStringField(TEXT("join"), State.Join);
			Host->SetNumberField(TEXT("lease"), State.LeaseSeconds);
			Root->SetObjectField(TEXT("host"), Host);
		}
		if (State.Pending.IsValid()) Root->SetStringField(TEXT("pending"), Digits(State.Pending));
		TArray<TSharedPtr<FJsonValue>> Copies, Discard;
		for (const auto& Copy : State.Copies)
		{
			TArray<TSharedPtr<FJsonValue>> Fields;
			Fields.Add(MakeShared<FJsonValueString>(Digits(Copy.Id)));
			for (const int64 Number : {Copy.Sequence, Copy.Epoch, Copy.Revision, int64(Copy.Version), int64(Copy.Bytes), Copy.SavedUtc.ToUnixTimestamp()})
				Fields.Add(MakeShared<FJsonValueNumber>(static_cast<double>(Number)));
			Copies.Add(MakeShared<FJsonValueArray>(Fields));
		}
		Root->SetArrayField(TEXT("copies"), Copies);
		for (const FGuid& Id : State.Discard) Discard.Add(MakeShared<FJsonValueString>(Digits(Id)));
		if (!Discard.IsEmpty()) Root->SetArrayField(TEXT("discard"), Discard);
		FString Text;
		FJsonSerializer::Serialize(Root, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text));
		return Text;
	}

	FESQLResult ReadState(const FString& Text, FESQLSharedState& Out)
	{
		const auto Damaged = [] { return FESQLResult::Error(EESQLStatus::Damaged, TEXT("The record of the shared world is damaged.")); };
		TSharedPtr<FJsonObject> Root;
		int64 Format = 0;
		if (Text.Len() > 8192 || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root ||
			!ParseNumber(Root->TryGetField(TEXT("esql")), MAX_int32, Format) || !Format) return Damaged();
		if (Format > RecordFormat)
			return FESQLResult::Error(EESQLStatus::TooNew, TEXT("A newer version of the game manages this shared world."));
		FESQLSharedState State;
		if (!Parse(*Root, State)) return Damaged();
		Out = MoveTemp(State);
		return {};
	}
}

struct FESQLStorageHostingState : TSharedFromThis<FESQLStorageHostingState>
{
	using FDone = IESQLSharedHosting::FDone;
	/** Change the newest state. False ends the call with Problem. Runs again when somebody else was faster. */
	using FEdit = TFunction<bool(FESQLSharedState& Next, FESQLSharedReply& Problem)>;

	struct FChange
	{
		FEdit Edit; // Without one the call only reads.
		FDone Done;
		bool bReadFirst = false;
		const FGuid Stamp = FGuid::NewGuid();
		int32 Tries = 0;
	};

	FESQLStorageHostingState(TSharedRef<IESQLSharedStorage> InStorage, int32 Keep, FESQLStorageHosting::FClock InClock)
		: Storage(MoveTemp(InStorage)), KeepCopies(FMath::Clamp(Keep, 2, ESQL::Shared::MaxCopies)), Clock(MoveTemp(InClock)) {}

	TSharedRef<IESQLSharedStorage> Storage;
	const int32 KeepCopies;
	FESQLStorageHosting::FClock Clock;
	// One access to the record at a time. Files travel beside it, so a long upload does not keep the host from showing that it is alive.
	TArray<TSharedRef<FChange>> Queue;
	bool bBusy = false;
	FESQLSharedState Known;
	FString Version;
	bool bKnown = false;
	double Age = -1;
	FGuid SeenStamp;
	double SeenSince = 0;
	TArray<FGuid> Deleted;

	double Now() const { return Clock ? Clock() : FPlatformTime::Seconds(); }

	/** Time without a sign of life from the host. If the service does not tell, only the time that this PC has watched counts. */
	double Silence() const { return FMath::Max(Age, Now() - SeenSince); }

	void Observe(double InAge)
	{
		Age = InAge;
		if (SeenStamp.IsValid() && SeenStamp == Known.Stamp) return;
		SeenStamp = Known.Stamp;
		SeenSince = Now();
	}

	void Start(FEdit Edit, FDone Done, bool bReadFirst = false)
	{
		const auto Change = MakeShared<FChange>();
		Change->Edit = MoveTemp(Edit);
		Change->Done = MoveTemp(Done);
		Change->bReadFirst = bReadFirst || !Change->Edit;
		Queue.Add(Change);
		Next();
	}

	void Next()
	{
		if (bBusy || Queue.IsEmpty()) return;
		bBusy = true;
		if (bKnown && !Queue[0]->bReadFirst) Try();
		else Read();
	}

	void Read()
	{
		Storage->ReadRecord([Self = AsShared()](EESQLStatus Status, IESQLSharedStorage::FRecord Record)
		{
			FESQLSharedState State;
			FESQLResult Result;
			if (Status == EESQLStatus::Completed) Result = ESQL::Shared::ReadState(Record.Text, State);
			else if (Status != EESQLStatus::NotFound) Result = FESQLResult::Error(Status, TEXT("Cannot read the record of the shared world."));
			Self->bKnown = Result.IsSuccess();
			if (!Self->bKnown) return Self->Finish({MoveTemp(Result)});
			Self->Known = MoveTemp(State);
			Self->Version = MoveTemp(Record.Version);
			Self->Observe(Record.AgeSeconds);
			if (Self->Queue[0]->Edit) Self->Try();
			else Self->Finish({});
		});
	}

	void Try()
	{
		FChange& Change = *Queue[0];
		// The answer to an earlier try can get lost although it was written.
		if (Known.Stamp == Change.Stamp) return Finish({});
		if (++Change.Tries > 8)
			return Finish({FESQLResult::Error(EESQLStatus::Busy, TEXT("The record of the shared world keeps changing. Try again."))});
		FESQLSharedState State = Known;
		State.Discard.RemoveAll([this](const FGuid& Id){ return Deleted.Contains(Id); });
		FESQLSharedReply Problem;
		if (!Change.Edit(State, Problem)) return Finish(MoveTemp(Problem));
		State.Stamp = Change.Stamp;
		// An answer that comes at once changes Version while the service still reads what it was given.
		const FString Expected = Version, Text = ESQL::Shared::WriteState(State);
		Storage->WriteRecord(Expected, Text, [Self = AsShared(), State = MoveTemp(State)](EESQLStatus Status, FString NewVersion) mutable
		{
			if (Status == EESQLStatus::Completed)
			{
				Self->Known = MoveTemp(State);
				Self->Version = MoveTemp(NewVersion);
				Self->Observe(0);
				return Self->Finish({});
			}
			Self->bKnown = false;
			if (Status == EESQLStatus::InUse || Status == EESQLStatus::OutcomeUnknown || Status == EESQLStatus::TimedOut) return Self->Read();
			Self->Finish({FESQLResult::Error(Status, TEXT("Cannot write the record of the shared world."))});
		});
	}

	void Finish(FESQLSharedReply Reply)
	{
		const auto Change = Queue[0];
		Queue.RemoveAt(0);
		bBusy = false;
		Reply.State = Known;
		if (Change->Done) Change->Done(MoveTemp(Reply));
		Next();
	}

	static bool Holds(const FESQLSharedState& State, const FGuid& Reservation, FESQLSharedReply& Problem)
	{
		if (Reservation.IsValid() && State.Reservation == Reservation) return true;
		Problem.bLost = true;
		Problem.Result = FESQLResult::Error(EESQLStatus::InUse, State.IsHosted()
			? TEXT("Another PC hosts this shared world now.") : TEXT("This PC no longer hosts the shared world."));
		return false;
	}

	/** The record remembers a file until it is gone. Only a service that fails again and again can push one out of the list. */
	static void Drop(FESQLSharedState& State, const FGuid& Id)
	{
		State.Discard.AddUnique(Id);
		if (State.Discard.Num() > ESQL::Shared::MaxDiscard) State.Discard.RemoveAt(0);
	}

	/** Files leave the record before they are deleted, so no later state can need them. */
	void Sweep()
	{
		Deleted.RemoveAll([this](const FGuid& Id){ return !Known.Discard.Contains(Id); });
		for (const FGuid& Id : TArray<FGuid>(Known.Discard))
		{
			if (Deleted.Contains(Id)) continue;
			Storage->DeleteFile(ESQL::Shared::FileName(Id), [Weak = AsWeak(), Id](EESQLStatus Status)
			{
				const auto Self = Weak.Pin();
				if (Self && (Status == EESQLStatus::Completed || Status == EESQLStatus::NotFound)) Self->Deleted.AddUnique(Id);
			});
		}
	}
};

FESQLStorageHosting::FESQLStorageHosting(TSharedRef<IESQLSharedStorage> Storage, int32 KeepCopies, FClock Clock)
	: State(MakeShared<FESQLStorageHostingState>(MoveTemp(Storage), KeepCopies, MoveTemp(Clock))) {}

void FESQLStorageHosting::Look(FDone Done)
{
	check(IsInGameThread());
	State->Start({}, MoveTemp(Done));
}

void FESQLStorageHosting::Reserve(const FESQLSharedClaim& Claim, FDone Done)
{
	check(IsInGameThread());
	using namespace ESQL::Shared;
	if (!Claim.Reservation.IsValid() || Claim.HostId.IsEmpty() || Claim.HostId.Len() > MaxHostId || Claim.Join.Len() > MaxJoin)
	{
		if (Done) Done({FESQLResult::Error(EESQLStatus::InvalidArgument,
			TEXT("A host needs a new reservation, an ID of up to 64 and a join text of up to 128 characters."))});
		return;
	}
	State->Start([Claim, Self = &State.Get()](FESQLSharedState& Next, FESQLSharedReply& Problem)
	{
		if (Next.IsHosted() && !Claim.Mine.Contains(Next.Reservation) && Claim.TakeOver != EESQLSharedTakeOver::Now)
		{
			const double Left = Next.LeaseSeconds - Self->Silence();
			if (Claim.TakeOver == EESQLSharedTakeOver::Never || Left > 0)
			{
				Problem.Result = FESQLResult::Error(EESQLStatus::InUse, TEXT("Another PC hosts this shared world."));
				Problem.WaitSeconds = FMath::Max(Left, 0.);
				return false;
			}
		}
		if (Claim.Continues.IsValid() && Next.Reservation != Claim.Continues)
		{
			Problem.bLost = true;
			Problem.Result = FESQLResult::Error(EESQLStatus::InUse, TEXT("Another PC has hosted this shared world since."));
			return false;
		}
		// The last host may have accepted requests that no copy holds. Nobody may take those numbers for answered ones.
		const bool bOpenEnd = !Claim.Continues.IsValid() && !Next.bComplete;
		if (bOpenEnd || Claim.bNewEpoch) ++Next.Epoch;
		if (Next.Pending.IsValid()) Self->Drop(Next, Next.Pending);
		Next.Pending.Invalidate();
		Next.bComplete = false;
		Next.Reservation = Claim.Reservation;
		Next.HostId = Claim.HostId;
		Next.HostName = Claim.HostName.Left(MaxHostName);
		Next.Join = Claim.Join;
		Next.LeaseSeconds = FMath::Clamp(Claim.LeaseSeconds, 30, 3600);
		return true;
	}, [Self = State, Done = MoveTemp(Done)](FESQLSharedReply Reply)
	{
		if (Reply.Result.IsSuccess()) Self->Sweep();
		if (Done) Done(MoveTemp(Reply));
	}, true);
}

void FESQLStorageHosting::Renew(const FGuid& Reservation, const FString& Join, FDone Done)
{
	check(IsInGameThread());
	State->Start([Reservation, Join = Join.Left(ESQL::Shared::MaxJoin)](FESQLSharedState& Next, FESQLSharedReply& Problem)
	{
		Next.Join = Join;
		return FESQLStorageHostingState::Holds(Next, Reservation, Problem);
	}, MoveTemp(Done));
}

void FESQLStorageHosting::Fetch(const FESQLSharedCopy& Copy, int32 MaxBytes, FBytes Done)
{
	check(IsInGameThread());
	State->Storage->ReadFile(ESQL::Shared::FileName(Copy.Id), MaxBytes, MoveTemp(Done));
}

void FESQLStorageHosting::Publish(const FGuid& Reservation, const FString& WorldId, const FESQLSharedCopy& Copy,
	TSharedRef<const TArray<uint8>> Bytes, FDone Done)
{
	check(IsInGameThread());
	FGuid World;
	if (!Copy.IsValid() || Copy.Sequence < 1 || Copy.Epoch < 1 || Copy.Revision < 0 || Copy.Version < 1 || Copy.Bytes != Bytes->Num() ||
		Bytes->IsEmpty() || !FGuid::Parse(WorldId, World) || !World.IsValid())
	{
		if (Done) Done({FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid copy of the shared world."))});
		return;
	}
	const auto Self = State;
	const auto Follows = [Reservation, Copy](const FESQLSharedState& Next, FESQLSharedReply& Problem)
	{
		if (!FESQLStorageHostingState::Holds(Next, Reservation, Problem)) return false;
		const auto* Newest = Next.Newest();
		if (Copy.Sequence == (Newest ? Newest->Sequence : 0) + 1 && Copy.Epoch <= Next.Epoch) return true;
		Problem.Result = FESQLResult::Error(EESQLStatus::Refused, TEXT("This copy does not follow the newest one."));
		return false;
	};
	// Name the file first. Whoever hosts next can then remove it if this PC does not finish.
	Self->Start([Follows, Copy](FESQLSharedState& Next, FESQLSharedReply& Problem)
	{
		if (!Follows(Next, Problem)) return false;
		if (Next.Pending.IsValid() && Next.Pending != Copy.Id) FESQLStorageHostingState::Drop(Next, Next.Pending);
		Next.Pending = Copy.Id;
		return true;
	}, [Self, Follows, Copy, World, Bytes, Done = MoveTemp(Done)](FESQLSharedReply Named) mutable
	{
		if (!Named.Result.IsSuccess())
		{
			if (Done) Done(MoveTemp(Named));
			return;
		}
		Self->Storage->WriteFile(ESQL::Shared::FileName(Copy.Id), Bytes, [Self, Follows, Copy, World, Done = MoveTemp(Done)](EESQLStatus Status) mutable
		{
			if (Status != EESQLStatus::Completed)
			{
				FESQLSharedReply Reply{FESQLResult::Error(Status, TEXT("Cannot store the copy of the shared world."))};
				Reply.State = Self->Known;
				if (Done) Done(MoveTemp(Reply));
				return;
			}
			Self->Start([Self, Follows, Copy, World](FESQLSharedState& Next, FESQLSharedReply& Problem)
			{
				if (!Follows(Next, Problem)) return false;
				Next.Pending.Invalidate();
				Next.WorldId = World.ToString(EGuidFormats::Digits);
				Next.Copies.Insert(Copy, 0);
				while (Next.Copies.Num() > Self->KeepCopies)
				{
					FESQLStorageHostingState::Drop(Next, Next.Copies.Last().Id);
					Next.Copies.RemoveAt(Next.Copies.Num() - 1);
				}
				return true;
			}, [Self, Copy, Done = MoveTemp(Done)](FESQLSharedReply Reply)
			{
				if (Reply.Result.IsSuccess()) Self->Sweep();
				// The next host may have cleaned up before this file arrived. Without the answer to the last write the copy can also
				// be the newest one, so look.
				else if (Reply.bLost && !Reply.State.Copies.ContainsByPredicate([&Copy](const FESQLSharedCopy& Kept){ return Kept.Id == Copy.Id; }))
					Self->Storage->DeleteFile(ESQL::Shared::FileName(Copy.Id), [](EESQLStatus){});
				if (Done) Done(MoveTemp(Reply));
			});
		});
	});
}

void FESQLStorageHosting::Release(const FGuid& Reservation, bool bComplete, FDone Done)
{
	check(IsInGameThread());
	State->Start([Reservation, bComplete](FESQLSharedState& Next, FESQLSharedReply& Problem)
	{
		if (!FESQLStorageHostingState::Holds(Next, Reservation, Problem)) return false;
		if (Next.Pending.IsValid()) FESQLStorageHostingState::Drop(Next, Next.Pending);
		Next.Pending.Invalidate();
		Next.Reservation.Invalidate();
		Next.HostId.Reset();
		Next.HostName.Reset();
		Next.Join.Reset();
		Next.LeaseSeconds = 0;
		Next.bComplete = bComplete && !Next.Copies.IsEmpty() && Next.Copies[0].Epoch == Next.Epoch;
		return true;
	}, MoveTemp(Done));
}

FESQLFolderStorage::FESQLFolderStorage(FString InFolder) : Folder(MoveTemp(InFolder)) {}

namespace ESQL::Shared
{
	static FString ContentVersion(const FString& Text)
	{
		const FTCHARToUTF8 Utf8(*Text);
		return World::Fingerprint(Utf8.Get(), Utf8.Length());
	}

	static bool SafeName(const FString& Name)
	{
		if (Name.IsEmpty() || Name.Len() > 64) return false;
		for (const TCHAR C : Name)
			if ((C < 'a' || C > 'z') && (C < 'A' || C > 'Z') && (C < '0' || C > '9') && C != '_') return false;
		return true;
	}

	/** A reader never sees half a file under the final name. */
	static bool Replace(const FString& Path, TFunctionRef<bool(const FString&)> Write)
	{
		const FString Temp = Path + TEXT(".") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".tmp");
		if (Write(Temp) && IFileManager::Get().Move(*Path, *Temp, true, true, false, true)) return true;
		IFileManager::Get().Delete(*Temp, false, true, true);
		return false;
	}
}

namespace ESQL::Shared
{
	/** A writer that shares its file with nobody is a lock for every process that sees the folder. It ends with its process. */
	static TUniquePtr<FArchive> LockFolder(const FString& Folder)
	{
		TUniquePtr<FArchive> Lock;
		for (int32 Try = 0; !Lock && Try < 50; ++Try)
		{
			if (Try) FPlatformProcess::Sleep(0.01f);
			Lock.Reset(IFileManager::Get().CreateFileWriter(*(Folder / TEXT("record.lock")), FILEWRITE_Silent));
		}
		return Lock;
	}

	static EESQLStatus LoadRecord(const FString& Folder, FString& Text, FString& Version)
	{
		const FString Path = Folder / TEXT("record.json");
		if (!IFileManager::Get().FileExists(*Path)) return EESQLStatus::NotFound;
		if (!FFileHelper::LoadFileToString(Text, *Path, FFileHelper::EHashOptions::None, FILEREAD_Silent)) return EESQLStatus::StorageFailed;
		Version = ContentVersion(Text);
		return EESQLStatus::Completed;
	}
}

void FESQLFolderStorage::ReadRecord(FRead Done)
{
	FRecord Record;
	auto Status = EESQLStatus::NotFound;
	if (IFileManager::Get().DirectoryExists(*Folder))
	{
		const auto Lock = ESQL::Shared::LockFolder(Folder);
		Status = Lock ? ESQL::Shared::LoadRecord(Folder, Record.Text, Record.Version) : EESQLStatus::StorageFailed;
	}
	// The answer can lead to the next access at once, so the lock has to be gone.
	Done(Status, MoveTemp(Record));
}

void FESQLFolderStorage::WriteRecord(const FString& Expected, const FString& Text, FWritten Done)
{
	FString Current, Version;
	auto Status = EESQLStatus::StorageFailed;
	if (const auto Lock = ESQL::Shared::LockFolder(Folder))
	{
		Status = ESQL::Shared::LoadRecord(Folder, Current, Version);
		if (Status == EESQLStatus::Completed || Status == EESQLStatus::NotFound)
		{
			if (!Version.Equals(Expected)) Status = EESQLStatus::InUse;
			else Status = ESQL::Shared::Replace(Folder / TEXT("record.json"), [&Text](const FString& Temp)
			{
				return FFileHelper::SaveStringToFile(Text, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Silent);
			}) ? EESQLStatus::Completed : EESQLStatus::StorageFailed;
		}
	}
	Done(Status, Status == EESQLStatus::Completed ? ESQL::Shared::ContentVersion(Text) : FString());
}

void FESQLFolderStorage::ReadFile(const FString& Name, int32 MaxBytes, FBytes Done)
{
	const FString Path = Folder / Name;
	TArray<uint8> Bytes;
	if (!ESQL::Shared::SafeName(Name)) return Done(EESQLStatus::InvalidArgument, {});
	const int64 Size = IFileManager::Get().FileSize(*Path);
	if (Size < 0) return Done(EESQLStatus::NotFound, {});
	if (Size > MaxBytes) return Done(EESQLStatus::TooLarge, {});
	if (!FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent)) return Done(EESQLStatus::StorageFailed, {});
	Done(EESQLStatus::Completed, MoveTemp(Bytes));
}

void FESQLFolderStorage::WriteFile(const FString& Name, TSharedRef<const TArray<uint8>> Bytes, FDone Done)
{
	if (!ESQL::Shared::SafeName(Name)) return Done(EESQLStatus::InvalidArgument);
	Done(ESQL::Shared::Replace(Folder / Name, [&Bytes](const FString& Temp)
	{
		return FFileHelper::SaveArrayToFile(*Bytes, *Temp, &IFileManager::Get(), FILEWRITE_Silent);
	}) ? EESQLStatus::Completed : EESQLStatus::StorageFailed);
}

void FESQLFolderStorage::DeleteFile(const FString& Name, FDone Done)
{
	if (!ESQL::Shared::SafeName(Name)) return Done(EESQLStatus::InvalidArgument);
	const FString Path = Folder / Name;
	IFileManager::Get().Delete(*Path, false, true, true);
	Done(IFileManager::Get().FileExists(*Path) ? EESQLStatus::StorageFailed : EESQLStatus::Completed);
}
