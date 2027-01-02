// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSharedWorld.h"

#include "ESQLFileLayer.h"
#include "ESQLFormat.h"
#include "ESQLSharedPackage.h"
#include "ESQLSharedRecord.h"
#include "ESQLWorldInternal.h"
#include "GameFramework/SaveGame.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/Archive.h"
#include "Tasks/Pipe.h"
#include "Tasks/Task.h"

namespace ESQL::Shared
{
	// One at a time. Building a world keeps several copies of it in memory.
	static UE::Tasks::FPipe Workers{TEXT("ExtendedSQL shared worlds")};

	void Drain()
	{
		Workers.WaitUntilEmpty();
	}

	static FESQLResult Fail(EESQLStatus Status, const TCHAR* Message)
	{
		return FESQLResult::Error(Status, Message);
	}

	/** What one shared world keeps on this PC. Every attempt to host has a world file of its own, named by its reservation. */
	struct FFiles
	{
		FString Directory, Prefix, Suffix;

		/** Path for the opener, which adds the suffix itself. */
		FString Path(const FGuid& Key) const { return Directory / (Prefix + Digits(Key) + TEXT(".db")); }
		FString World(const FGuid& Key) const { return Path(Key) + Suffix; }
		/** Slot with the last saves. Only a world with a game object ever needs them again. */
		FString Saves(const FGuid& Key) const { return Directory / (Prefix + Digits(Key) + TEXT(".saves")); }
		FString Lock() const { return Directory / (Prefix + TEXT("host.txt")) + Suffix; }

		TArray<FGuid> Find(const TCHAR* Tail = TEXT("")) const
		{
			TArray<FString> Names;
			IFileManager::Get().FindFiles(Names, *(Directory / (Prefix + TEXT("*"))), true, false);
			TArray<FGuid> Keys;
			FGuid Key;
			for (const FString& Name : Names)
				if (FGuid::ParseExact(Name.Mid(Prefix.Len(), 32), EGuidFormats::Digits, Key) &&
					Name.Equals(FPaths::GetCleanFilename(World(Key)) + Tail, ESearchCase::IgnoreCase)) Keys.Add(Key);
			return Keys;
		}

		bool Remove(const FGuid& Key) const
		{
			// The world goes last. As long as it is there, the next start finds the rest.
			IFileManager::Get().DeleteDirectory(*Saves(Key), false, true);
			bool bGone = true;
			for (const TCHAR* Tail : {TEXT("-wal"), TEXT("-shm"), TEXT("-journal"), TEXT(".proof"), TEXT("")})
				bGone = bGone && FileLayer::Remove(World(Key) + Tail);
			return bGone;
		}
	};

	/** What this PC has of a world. */
	struct FLocal
	{
		FESQLUpgradeReport Meta;
		TArray<uint8> Database, Paired;
		/** False if the world went on after the last save with its game object. */
		bool bWhole = true;
		/** False for a file that was prepared and never opened. */
		bool bPlayed = true;
	};

	/** A game object only fits the state that it was saved with. There the last complete save counts, not the file. */
	static FESQLResult ReadLocal(const FString& World, const FString& Saves, bool bPaired, int32 MaxBytes, FLocal& Out)
	{
		bool bFinished = false;
		FESQLUpgradeReport File;
		FESQLResult Found;
		if (!World.IsEmpty()) Found = ReadWorldFile(World, MaxBytes, Out.Database, File, &bFinished);
		Out.Meta = File;
		Out.bPlayed = !bFinished;
		if (!bPaired || Found.Status == EESQLStatus::InUse) return Found;

		if (!IFileManager::Get().DirectoryExists(*Saves)) return Fail(EESQLStatus::NotFound, TEXT("This world was never saved with its game object."));
		FESQLGeneration Last;
		auto Result = FESQLSlot{Saves}.Latest(Last);
		if (Result.IsSuccess() && !Last.Actors) Result = Fail(EESQLStatus::InvalidProfile, TEXT("This save has no game object."));
		if (Result.IsSuccess()) Result = ReadWorldFile(Last.Path, MaxBytes, Out.Database, Out.Meta);
		if (!Result.IsSuccess()) return Result;
		Out.Paired = MoveTemp(Last.Actors->Bytes);
		Out.bWhole = World.IsEmpty() || (Found.IsSuccess() && File.Epoch == Out.Meta.Epoch && File.Revision == Out.Meta.Revision);
		return Result;
	}

	/** The worker owns this until Ready. */
	struct FWork
	{
		TAtomic<bool> Ready{false};
		FESQLResult Result;
		FESQLUpgradeReport Upgrade;
		/** The copy that was loaded or made. */
		FESQLSharedCopy Copy;
		FString WorldId;
		TArray<uint8> Bytes, Paired;
		FString PairedDigest;
		bool bWhole = true, bUpdated = false;
		TArray<FString> Leftovers;
		TArray<FGuid> Obsolete;
	};

	/** Everything that a worker needs to know. */
	struct FTask
	{
		FFiles Files;
		FESQLWorldPlan Plan;
		FESQLSharedState State;
		/** Reservation whose files are written. */
		FGuid Key;
		int32 MaxBytes = 0;
		bool bPaired = false;

		static FString Digest(const TArray<uint8>& Bytes)
		{
			return Bytes.IsEmpty() ? FString() : World::Fingerprint(Bytes.GetData(), Bytes.Num());
		}

		/** Go on with the file of an earlier reservation that still stands. */
		void Resume(FWork& Work, const FGuid& Old) const
		{
			FLocal Local;
			Work.Result = ReadLocal(Files.World(Old), Files.Saves(Old), bPaired, MaxBytes, Local);
			if (!Work.Result.IsSuccess()) return;
			const auto* Newest = State.Newest();
			if (Local.Meta.Epoch != State.Epoch || (!State.WorldId.IsEmpty() && !Local.Meta.WorldId.Equals(State.WorldId)) ||
				(Newest && Newest->Epoch == State.Epoch && Newest->Revision > Local.Meta.Revision))
			{
				Work.Result = Fail(EESQLStatus::Refused, TEXT("The stored world is ahead of this PC."));
				return;
			}
			Work.bWhole = Local.bWhole;
			Build(Work, Local, {FString(), State.Epoch + (Local.bWhole ? 0 : 1)});
		}

		/** Start from a world of this PC, or a new one. Nobody may mix up its requests with those of the original. */
		void Share(FWork& Work, const FString& Source) const
		{
			FLocal Local;
			if (!Source.IsEmpty()) Work.Result = ReadLocal(bPaired ? FString() : Source, Source, bPaired, MaxBytes, Local);
			if (Work.Result.IsSuccess())
				Build(Work, Local, {State.WorldId.IsEmpty() ? FGuid::NewGuid().ToString() : State.WorldId, State.Epoch}, Source);
		}

		/** Check a stored copy against what the record says about it and go on from there. */
		void Load(FWork& Work, const FESQLSharedCopy& Copy, const TArray<uint8>& Bytes) const
		{
			PlatformSave::FEnvelope Save;
			Work.Result = Unpack(Plan.ProfileId, Bytes, MaxBytes, Save);
			if (!Work.Result.IsSuccess()) return;
			if (Save.HasPair() != bPaired)
			{
				Work.Result = Fail(EESQLStatus::InvalidProfile, bPaired ? TEXT("This shared world is stored without a game object.")
					: TEXT("This shared world is stored with a game object."));
				return;
			}
			FLocal Local;
			Local.Database = MoveTemp(Save.Database);
			Local.Paired = MoveTemp(Save.Paired);
			Build(Work, Local, {FString(), State.Epoch});
			const auto& Meta = Local.Meta;
			if (Work.Result.IsSuccess() && (Save.bDeleted || Save.Generation != Copy.Id || Save.Sequence != Copy.Sequence ||
				!Meta.WorldId.Equals(State.WorldId) || Meta.Epoch != Copy.Epoch || Meta.Revision != Copy.Revision || Meta.Version != Copy.Version))
			{
				Files.Remove(Key);
				Work.Result = Fail(EESQLStatus::Damaged, TEXT("This is not the copy that the record of the shared world describes."));
			}
			Work.Copy = Copy;
		}

		/** Make the next copy of a world. Leaves no bytes if the newest one is the same. */
		void Store(FWork& Work, FLocal Local, const FString& StoredPair) const
		{
			const auto* Newest = State.Newest();
			Work.PairedDigest = Digest(Local.Paired);
			Work.bWhole = Local.bWhole;
			if (Newest && Newest->Epoch == Local.Meta.Epoch && Newest->Revision == Local.Meta.Revision &&
				Newest->Version == Local.Meta.Version && Work.PairedDigest.Equals(StoredPair)) return;
			{
				// Load it once like the next host. A world that only its current host can open would lock everybody out.
				FESQLWorldPlan Next = Plan;
				Next.Players.Reset();
				FESQLUpgradeReport Loaded;
				TUniquePtr<World::FPrivateWorld> Rehearsal;
				Work.Result = World::BuildMemory(Next, Local.Database, Loaded, Rehearsal);
			}
			if (!Work.Result.IsSuccess())
			{
				Work.Result.Message = TEXT("The next host could not open this world, so it was not stored. ") + Work.Result.Message;
				return;
			}
			PlatformSave::FEnvelope Save;
			Save.Generation = FGuid::NewGuid();
			Save.Sequence = 1;
			if (Newest)
			{
				Save.Sequence = Newest->Sequence + 1;
				Save.Parent = Newest->Id;
			}
			Save.WorldId = Local.Meta.WorldId;
			Save.Epoch = Local.Meta.Epoch;
			Save.Revision = Local.Meta.Revision;
			Save.Version = Local.Meta.Version;
			Save.Database = MoveTemp(Local.Database);
			Save.Paired = MoveTemp(Local.Paired);
			Work.Result = Pack(Plan.ProfileId, Save, MaxBytes, Work.Bytes);
			Work.WorldId = Save.WorldId;
			Work.Copy.Id = Save.Generation;
			Work.Copy.Sequence = Save.Sequence;
			Work.Copy.Epoch = Save.Epoch;
			Work.Copy.Revision = Save.Revision;
			Work.Copy.Version = Save.Version;
			Work.Copy.Bytes = Work.Bytes.Num();
			Work.Copy.SavedUtc = FDateTime::UtcNow();
		}

	private:
		void Build(FWork& Work, FLocal& Local, const World::FAdoption& Change, const FString& Source = {}) const
		{
			Work.Result = World::Adopt(Plan, Local.Database, Files.World(Key), Change, Local.Meta, Work.Upgrade);
			if (!Work.Result.IsSuccess()) return;
			Work.bUpdated = Local.Meta.Version && (Local.Meta.Version != Work.Upgrade.Version || Local.Meta.Revision != Work.Upgrade.Revision);
			Work.Paired = MoveTemp(Local.Paired);
			Sort(Work, Source);
		}

		/** Look through what earlier attempts have left here. Only progress that the shared world does not have is worth keeping. */
		void Sort(FWork& Work, const FString& Source) const
		{
			// A copy that was cut off has no other owner, because this PC works on one attempt at a time.
			for (const FGuid& Other : Files.Find(TEXT(".esql-tmp")))
				for (const TCHAR* Tail : {TEXT("-journal"), TEXT("")}) FileLayer::Remove(Files.World(Other) + TEXT(".esql-tmp") + Tail);
			for (const FGuid& Other : Files.Find())
			{
				if (Other == Key) continue;
				FLocal Local;
				const auto Result = ReadLocal(Files.World(Other), Files.Saves(Other), bPaired, MaxBytes, Local);
				if (Result.Status == EESQLStatus::InUse) continue;
				// A host that did not finish ends its request epoch, so one epoch of a world is one line of history.
				const auto Covers = [&Local](int64 Epoch, int64 Revision) { return Epoch == Local.Meta.Epoch && Revision >= Local.Meta.Revision; };
				const FString Path = bPaired ? Files.Saves(Other) : Files.World(Other);
				if (Result.Status == EESQLStatus::NotFound || !Local.bPlayed || Path.Equals(Source) ||
					(Result.IsSuccess() && Local.Meta.WorldId.Equals(Work.Upgrade.WorldId) && (Covers(Work.Upgrade.Epoch, Work.Upgrade.Revision) ||
						State.Copies.ContainsByPredicate([&Covers](const FESQLSharedCopy& Copy) { return Covers(Copy.Epoch, Copy.Revision); }))))
					Work.Obsolete.Add(Other);
				else Work.Leftovers.Add(Path);
			}
		}
	};
}

struct FESQLSharedWorldImpl : TSharedFromThis<FESQLSharedWorldImpl>
{
	using FWork = ESQL::Shared::FWork;
	using FDone = FESQLSharedWorld::FDone;

	FESQLSharedWorldImpl(TSharedRef<IESQLSharedHosting> InHosting, FESQLSharedOptions InOptions)
		: Hosting(MoveTemp(InHosting)), Options(MoveTemp(InOptions)), Files{Options.Directory, Options.Prefix, Options.Suffix} {}

	const TSharedRef<IESQLSharedHosting> Hosting;
	FESQLSharedOptions Options;
	const ESQL::Shared::FFiles Files;
	FESQLSharedWorld::FOnEvent Event;
	/** The owner is gone. Listeners may be gone with it. */
	bool bDetached = false;
	EESQLSharedPhase Phase = EESQLSharedPhase::Idle;
	FESQLSharedState Known;
	bool bTicking = false;
	// Answers and workers of an earlier attempt must not touch a later one.
	int32 Turn = 0;
	TSharedPtr<FWork> Work;
	TFunction<void(FESQLSharedWorldImpl&, FWork&)> AfterWork;

	// A second copy of the game on this PC stays out. After a crash the file tells which reservations were ours.
	TUniquePtr<FArchive> Lock;
	TArray<FGuid> Mine;
	FGuid Reservation;
	bool bRenewing = false, bOffline = false;
	double NextRenew = 0, LastContact = 0;
	/** Next claim, or next attempt to finish leaving. */
	double RetryAt = 0;

	FESQLSharedOpen Request;
	FESQLSharedWorld::FOpened OpenDone;
	/** A world that is ready before the claim, because only this PC has its newest state. */
	TSharedPtr<FWork> Prepared;
	/** Reservation of this attempt, and the earlier one that it goes on from. */
	FGuid Key, Continues;
	bool bPriorComplete = false, bResumed = false;
	double LastWait = 0;

	TSharedPtr<FESQLSession> Session;
	FDelegateHandle Updated, Closed;
	FString StoredPair;
	bool bSaving = false;
	double NextSave = 0, BusySince = 0;
	int32 FailedSaves = 0;
	TArray<FDone> SaveDone, Saving;

	/** What Leave still has to do. */
	enum class ELeave : uint8 { Close, Store, Release };
	ELeave Left = ELeave::Close;
	bool bLeaveWanted = false, bLeaveRunning = false, bWhole = true;
	TArray<FDone> LeaveDone;

	double Now() const { return Options.Clock ? Options.Clock() : FPlatformTime::Seconds(); }

	ESQL::Shared::FTask MakeTask(const FGuid& Id) const
	{
		return {Files, Options.Plan, Known, Id, Options.MaxBytes, bool(Options.Game)};
	}

	void Run(TUniqueFunction<void(FWork&)> Job, TFunction<void(FESQLSharedWorldImpl&, FWork&)> Then)
	{
		Work = MakeShared<FWork>();
		AfterWork = MoveTemp(Then);
		ESQL::Shared::Workers.Launch(UE_SOURCE_LOCATION, [Own = Work, Job = MoveTemp(Job)]() mutable
		{
			Job(*Own);
			Own->Ready.Store(true);
		}, UE::Tasks::ETaskPriority::BackgroundNormal);
	}

	void RemoveLater(TArray<FGuid> Ids) const
	{
		if (Ids.IsEmpty()) return;
		ESQL::Shared::Workers.Launch(UE_SOURCE_LOCATION, [Names = Files, Ids = MoveTemp(Ids)]
		{
			for (const FGuid& Id : Ids) Names.Remove(Id);
		}, UE::Tasks::ETaskPriority::BackgroundNormal);
	}

	/** Take an answer only while the attempt that asked is still the current one. */
	FDone Reply(TFunction<void(FESQLSharedWorldImpl&, FESQLSharedReply)> Then)
	{
		return [Weak = AsWeak(), Asked = Turn, Then = MoveTemp(Then)](FESQLSharedReply Answer)
		{
			const auto Self = Weak.Pin();
			if (!Self || Self->Turn != Asked) return;
			Self->Learn(Answer);
			// A listener may have stopped it.
			if (Self->Turn == Asked) Then(*Self, MoveTemp(Answer));
		};
	}

	void Learn(const FESQLSharedReply& Answer)
	{
		const bool bOk = Answer.Result.IsSuccess();
		if (bOk || Answer.State.Stamp.IsValid()) Known = Answer.State;
		if (!bOk) return;
		LastContact = Now();
		if (!bOffline) return;
		bOffline = false;
		Notify(EESQLSharedEvent::Online, {});
	}

	void Notify(EESQLSharedEvent What, const FESQLResult& Why)
	{
		if (!bDetached) Event.Broadcast(What, Why);
	}

	static void AnswerAll(TArray<FDone> Callbacks, const FESQLResult& Result, const FESQLSharedState& State, bool bLost = false)
	{
		for (const auto& Done : Callbacks)
			if (Done) Done({Result, State, 0, bLost});
	}

	// This PC

	bool TakeLock()
	{
		if (Lock) return true;
		FString Text;
		FFileHelper::LoadFileToString(Text, *Files.Lock(), FFileHelper::EHashOptions::None, FILEREAD_Silent);
		Lock.Reset(IFileManager::Get().CreateFileWriter(*Files.Lock(), FILEWRITE_Silent));
		if (!Lock) return false;
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines);
		TArray<FGuid> Earlier = MoveTemp(Mine);
		FGuid Id;
		for (const FString& Line : Lines) if (FGuid::ParseExact(Line, EGuidFormats::Digits, Id)) Earlier.AddUnique(Id);
		if (Earlier.Num() > 16) Earlier.RemoveAt(0, Earlier.Num() - 16);
		Mine.Reset();
		for (const FGuid& Other : Earlier) Remember(Other);
		for (const FGuid& Other : Files.Find()) Remember(Other);
		return true;
	}

	void Remember(const FGuid& Id)
	{
		if (Mine.Contains(Id)) return;
		Mine.Add(Id);
		const FTCHARToUTF8 Line(*(ESQL::Shared::Digits(Id) + LINE_TERMINATOR));
		Lock->Serialize(const_cast<void*>(static_cast<const void*>(Line.Get())), Line.Length());
		Lock->Flush();
	}

	void DropLock()
	{
		if (!Lock) return;
		Lock.Reset();
		if (Mine.IsEmpty()) IFileManager::Get().Delete(*Files.Lock(), false, true, true);
	}

	// Opening

	void Open(const FESQLSharedOpen& InRequest, FESQLSharedWorld::FOpened Done)
	{
		const auto Refuse = [&](EESQLStatus Status, const TCHAR* Why)
		{
			FESQLSharedOpened Opened;
			Opened.Result = ESQL::Shared::Fail(Status, Why);
			Opened.State = Known;
			if (Done) Done(MoveTemp(Opened));
		};
		if (Phase != EESQLSharedPhase::Idle && Phase != EESQLSharedPhase::Lost)
			return Refuse(EESQLStatus::Busy, TEXT("This shared world is already opening, open or closing."));
		if (Session && Session->IsOpen())
			return Refuse(EESQLStatus::Busy, TEXT("Close the last session of this shared world first."));
		if (Files.Directory.IsEmpty() || FPaths::IsRelative(Files.Directory) || Options.HostId.IsEmpty() || Options.Plan.Releases.IsEmpty() ||
			!ESQL::Format::ValidName(Options.Plan.ProfileId) || Options.MaxBytes < 4096 || Options.MaxBytes > 256 * 1024 * 1024 ||
			!(Options.SaveSeconds >= 0) || Options.LeaseSeconds < 30 || (InRequest.Copy.IsValid() && !InRequest.SourcePath.IsEmpty()))
			return Refuse(EESQLStatus::InvalidArgument, TEXT("A shared world needs an absolute folder, a release plan, a host ID and valid limits."));
		if (!ESQL::FileLayer::Register())
			return Refuse(EESQLStatus::Unsupported, TEXT("Hosting a shared world requires native file storage."));
		if (!IFileManager::Get().MakeDirectory(*Files.Directory, true))
			return Refuse(EESQLStatus::StorageFailed, TEXT("Cannot create the folder of the shared world."));
		if (!TakeLock())
			return Refuse(EESQLStatus::InUse, TEXT("Another copy of the game on this PC uses this shared world."));
		Forget();
		Request = InRequest;
		OpenDone = MoveTemp(Done);
		Phase = EESQLSharedPhase::Reserving;
		Hosting->Look(Reply([](FESQLSharedWorldImpl& Self, FESQLSharedReply Found)
		{
			if (!Found.Result.IsSuccess()) return Self.OpenFailed(MoveTemp(Found.Result));
			if (Self.Mine.Contains(Self.Known.Reservation) && !Self.Request.Copy.IsValid() && Self.Request.SourcePath.IsEmpty()) Self.Resume();
			else Self.Claim();
		}));
	}

	/** Start from a clean slate. What the last attempt has left on disk and in the record is found again. */
	void Forget()
	{
		++Turn;
		Work.Reset();
		AfterWork = {};
		Prepared.Reset();
		if (Session)
		{
			Session->OnUpdated().Remove(Updated);
			Session->OnClosed().Remove(Closed);
		}
		Session.Reset();
		Reservation.Invalidate();
		Key.Invalidate();
		Continues.Invalidate();
		StoredPair.Reset();
		RetryAt = LastWait = BusySince = 0;
		FailedSaves = 0;
		bRenewing = bOffline = bResumed = bSaving = bLeaveWanted = bLeaveRunning = false;
		bWhole = true;
		Left = ELeave::Close;
	}

	void OpenFailed(FESQLResult Result)
	{
		FESQLSharedOpened Opened;
		Opened.Result = MoveTemp(Result);
		Opened.State = Known;
		if (Reservation.IsValid() && !bResumed)
		{
			// Nobody has played, so the newest copy is as complete as it was. Without an answer this PC still knows its claim.
			Hosting->Release(Reservation, bPriorComplete, {});
			RemoveLater({Reservation});
		}
		const auto Done = MoveTemp(OpenDone);
		OpenDone = {};
		Forget();
		Phase = EESQLSharedPhase::Idle;
		DropLock();
		const FESQLResult Why = Opened.Result;
		if (Done) Done(MoveTemp(Opened));
		Notify(EESQLSharedEvent::OpenFailed, Why);
	}

	/** This PC hosted last and did not finish. Nobody has stored anything since, so its own file is the newest state. */
	void Resume()
	{
		Key = FGuid::NewGuid();
		Run([Task = MakeTask(Key), Old = Known.Reservation](FWork& Done) { Task.Resume(Done, Old); }, [](FESQLSharedWorldImpl& Self, FWork& Done)
		{
			if (Done.Result.Status == EESQLStatus::InUse)
				return Self.OpenFailed(ESQL::Shared::Fail(EESQLStatus::InUse, TEXT("The world file of this shared world is still open on this PC.")));
			if (Done.Result.IsSuccess())
			{
				Self.Prepared = Self.Work;
				Self.Continues = Self.Known.Reservation;
			}
			Self.Claim();
		});
	}

	/** The copy to load. None for a new world or one that comes from this PC. */
	FESQLResult Choose(const FESQLSharedCopy*& Out) const
	{
		using ESQL::Shared::Fail;
		Out = nullptr;
		if (!Request.SourcePath.IsEmpty()) return {};
		if (Request.Copy.IsValid())
		{
			Out = Known.Copies.FindByPredicate([this](const FESQLSharedCopy& Copy) { return Copy.Id == Request.Copy; });
			if (!Out) return Fail(EESQLStatus::NotFound, TEXT("This copy is no longer stored."));
		}
		else Out = Known.Newest();
		if (!Out && Request.bCreateIfMissing) return {};
		if (!Out) return Known.IsHosted() && !Mine.Contains(Known.Reservation)
			? Fail(EESQLStatus::InUse, TEXT("Another PC hosts this shared world and has not stored it yet."))
			: Fail(EESQLStatus::NotFound, TEXT("Nothing has been stored in this shared world yet."));
		if (Out->Version > Options.Plan.Releases.Num()) return Fail(EESQLStatus::TooNew, TEXT("This shared world needs a newer version of the game."));
		if (Out->Version < Options.Plan.OldestSupportedVersion) return Fail(EESQLStatus::TooOld, TEXT("This shared world is older than this game supports."));
		if (Out->Bytes > Options.MaxBytes) return Fail(EESQLStatus::TooLarge, TEXT("This shared world exceeds the size limit."));
		return {};
	}

	void Claim()
	{
		// Do not take a world away from somebody who could open it.
		const FESQLSharedCopy* Copy = nullptr;
		auto Problem = Prepared ? FESQLResult() : Choose(Copy);
		if (!Problem.IsSuccess()) return OpenFailed(MoveTemp(Problem));
		if (!Key.IsValid()) Key = FGuid::NewGuid();
		FESQLSharedClaim Ask;
		Ask.Reservation = Key;
		Ask.Mine = Mine;
		Ask.HostId = Options.HostId;
		Ask.HostName = Options.HostName;
		Ask.Join = Options.Join;
		Ask.LeaseSeconds = Options.LeaseSeconds;
		Ask.TakeOver = Request.TakeOver;
		Ask.Continues = Continues;
		Ask.bNewEpoch = Prepared ? !Prepared->bWhole : Request.Copy.IsValid() || !Request.SourcePath.IsEmpty();
		// Even without an answer this PC then knows its claim again.
		Remember(Key);
		bPriorComplete = Known.bComplete;
		Hosting->Reserve(Ask, [Weak = AsWeak(), Asked = Turn, Method = Hosting, Claimed = Key, bComplete = bPriorComplete](FESQLSharedReply Answer)
		{
			const auto Self = Weak.Pin();
			if (Self && Self->Turn == Asked) return Self->Decided(MoveTemp(Answer));
			// Stopped in the meantime. Do not let the others wait for the end of the lease.
			if (Answer.Result.IsSuccess()) Method->Release(Claimed, bComplete, {});
		});
	}

	void Decided(FESQLSharedReply Answer)
	{
		Learn(Answer);
		if (Answer.Result.IsSuccess())
		{
			Reservation = Key;
			NextRenew = Now() + Options.LeaseSeconds / 3.;
			Phase = EESQLSharedPhase::Loading;
			const auto Ready = MoveTemp(Prepared);
			Prepared.Reset();
			bResumed = Ready && Ready->Upgrade.Epoch == Known.Epoch;
			if (bResumed) return Loaded(*Ready);
			if (Ready) RemoveLater({Key});
			return Load();
		}
		if (Answer.bLost && Prepared)
		{
			// Somebody took over in the meantime. What is on this PC becomes a leftover.
			Prepared.Reset();
			Key.Invalidate();
			Continues.Invalidate();
			return Claim();
		}
		// A wait that gets longer again is a sign of life.
		const bool bAlive = LastWait > 0 && Answer.WaitSeconds > LastWait + 1;
		if (Answer.Result.Status != EESQLStatus::InUse || Request.TakeOver != EESQLSharedTakeOver::WhenSilent || Answer.WaitSeconds <= 0 || bAlive)
			return OpenFailed(MoveTemp(Answer.Result));
		const bool bFirst = LastWait == 0;
		LastWait = Answer.WaitSeconds;
		RetryAt = Now() + FMath::Clamp(Answer.WaitSeconds, 0.5, 5.);
		if (bFirst) Notify(EESQLSharedEvent::Waiting, Answer.Result);
	}

	void Load()
	{
		const auto Then = [](FESQLSharedWorldImpl& Self, FWork& Done) { Self.Loaded(Done); };
		const FESQLSharedCopy* Found = nullptr;
		auto Problem = Choose(Found);
		if (!Problem.IsSuccess()) return OpenFailed(MoveTemp(Problem));
		if (!Found) return Run([Task = MakeTask(Reservation), Source = Request.SourcePath](FWork& Done) { Task.Share(Done, Source); }, Then);
		const FESQLSharedCopy Copy = *Found;
		Hosting->Fetch(Copy, Options.MaxBytes, [Weak = AsWeak(), Asked = Turn, Copy, Then](EESQLStatus Status, TArray<uint8> Bytes)
		{
			const auto Self = Weak.Pin();
			if (!Self || Self->Turn != Asked) return;
			if (Status != EESQLStatus::Completed)
				return Self->OpenFailed(ESQL::Shared::Fail(Status, TEXT("Cannot load this copy of the shared world.")));
			Self->Run([Task = Self->MakeTask(Self->Reservation), Copy, Bytes = MoveTemp(Bytes)](FWork& Done) { Task.Load(Done, Copy, Bytes); }, Then);
		});
	}

	void Loaded(FWork& Done)
	{
		auto Result = MoveTemp(Done.Result);
		if (Result.IsSuccess())
		{
			FESQLProfile Profile = Options.Profile;
			Profile.Id = Options.Plan.ProfileId;
			Profile.Path = Files.Path(Reservation);
			Profile.CatalogPath = Options.Plan.CatalogPath;
			Profile.MaxImageMB = Options.Plan.MaxImageMB;
			Profile.Storage = EESQLStorage::Durable;
			Profile.Role = EESQLRole::Authority;
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
			Profile.bManagedWorld = true;
			Profile.RequiredWorldVersion = Options.Plan.Releases.Num();
			TSharedPtr<FESQLSession> Opened;
			const int32 Asked = Turn;
			Result = Options.Open ? Options.Open(Profile, Opened) : FESQLSession::Open(Profile, Opened);
			// Opening can announce the session, and a listener can stop all of this.
			if (Turn != Asked)
			{
				if (Opened && Opened->IsOpen()) Options.Close ? Options.Close(*Opened) : Opened->Close();
				return;
			}
			Session = MoveTemp(Opened);
			if (Result.IsSuccess() && (!Session || !Session->IsDurableAuthority() || !Session->GetWorldId().Equals(Done.Upgrade.WorldId) ||
				Session->GetWorldEpoch() != Done.Upgrade.Epoch || Session->GetWorldEpoch() != Known.Epoch))
				Result = ESQL::Shared::Fail(EESQLStatus::InvalidProfile, TEXT("Opening did not return the prepared world as a durable authority."));
		}
		if (!Result.IsSuccess())
		{
			CloseSession();
			return OpenFailed(MoveTemp(Result));
		}

		Phase = EESQLSharedPhase::Hosting;
		const auto* Newest = Known.Newest();
		const bool bNew = !Newest || Newest->Id != Done.Copy.Id;
		// The game may also have closed the world by itself. Its file has everything, so finish as if it had called Leave.
		const auto Current = [Weak = AsWeak(), Asked = Turn]() -> TSharedPtr<FESQLSharedWorldImpl>
		{
			const auto Self = Weak.Pin();
			return Self && Self->Turn == Asked ? Self : nullptr;
		};
		Updated = Session->OnUpdated().AddLambda([Current] { if (const auto Self = Current()) Self->SaveIfDue(); });
		Closed = Session->OnClosed().AddLambda([Current] { if (const auto Self = Current()) Self->bLeaveWanted = true; });
		if (!bNew) StoredPair = ESQL::Shared::FTask::Digest(Done.Paired);
		NextSave = bNew ? 0 : AfterSave();
		RemoveLater(MoveTemp(Done.Obsolete));

		FESQLSharedOpened Opened;
		Opened.State = Known;
		Opened.Session = Session;
		Opened.PairedData = MoveTemp(Done.Paired);
		Opened.bCreated = Known.Copies.IsEmpty() && !bResumed && Request.SourcePath.IsEmpty();
		Opened.bResumed = bResumed;
		Opened.bUpdated = Done.bUpdated;
		Opened.Leftovers = MoveTemp(Done.Leftovers);
		Opened.Upgrade = MoveTemp(Done.Upgrade);
		const auto Callback = MoveTemp(OpenDone);
		OpenDone = {};
		if (Callback) Callback(MoveTemp(Opened));
		Notify(EESQLSharedEvent::Opened, {});
	}

	FESQLResult CloseSession()
	{
		if (!Session || !Session->IsOpen()) return {};
		const auto Result = Options.Close ? Options.Close(*Session) : Session->Close();
		if (Session->IsOpen()) return Result.IsSuccess() ? ESQL::Shared::Fail(EESQLStatus::Busy, TEXT("The session is still closing.")) : Result;
		bLeaveWanted = false;
		return Result;
	}

	// Hosting

	void Renew()
	{
		bRenewing = true;
		Hosting->Renew(Reservation, Options.Join, Reply([Sent = Options.Join](FESQLSharedWorldImpl& Self, FESQLSharedReply Answer)
		{
			Self.bRenewing = false;
			Self.NextRenew = !Sent.Equals(Self.Options.Join) ? 0 : Self.Now() + (Answer.Result.IsSuccess() ? Self.Options.LeaseSeconds / 3. : 10.);
			if (Answer.bLost) return Self.Lose(Answer.Result);
			if (Answer.Result.IsSuccess() || Self.bOffline) return;
			Self.bOffline = true;
			Self.Notify(EESQLSharedEvent::Offline, Answer.Result);
		}));
	}

	void Lose(const FESQLResult& Why)
	{
		if (Phase == EESQLSharedPhase::Loading)
		{
			CloseSession();
			return OpenFailed(Why);
		}
		auto Callbacks = TakeCallbacks();
		const auto Kept = Session;
		Forget();
		// The game still has to end it, and nothing new may open until then.
		Session = Kept;
		Phase = EESQLSharedPhase::Lost;
		DropLock();
		const FESQLSharedState State = Known;
		AnswerAll(MoveTemp(Callbacks), Why, State, true);
		Notify(EESQLSharedEvent::Lost, Why);
	}

	TArray<FDone> TakeCallbacks()
	{
		TArray<FDone> All = MoveTemp(Saving);
		All.Append(MoveTemp(SaveDone));
		All.Append(MoveTemp(LeaveDone));
		Saving.Reset();
		SaveDone.Reset();
		LeaveDone.Reset();
		return All;
	}

	double AfterSave() const { return Options.SaveSeconds > 0 ? Now() + Options.SaveSeconds : MAX_dbl; }

	/** Right after the session has delivered its answers, its queue is most likely empty. A game object can only be saved then. */
	void SaveIfDue()
	{
		if (Phase != EESQLSharedPhase::Hosting || bSaving || bLeaveWanted) return;
		if (!SaveDone.IsEmpty() || (!bOffline && Now() >= NextSave)) StartSave();
	}

	void Postpone()
	{
		bSaving = false;
		if (BusySince == 0) BusySince = Now();
	}

	void StartSave()
	{
		if (Options.Game && Session->NumPending()) return Postpone();
		bSaving = true;
		// A save that is asked for from now on also has to hold what happens from now on.
		Saving = MoveTemp(SaveDone);
		SaveDone.Reset();
		FESQLSlot Slot{Files.Saves(Reservation)};
		Slot.Retain = 2;
		const auto bInline = MakeShared<bool>(true);
		FESQLSession::FSnapshotCallback Done = [Weak = AsWeak(), Asked = Turn, bInline](FESQLResult Result, FESQLGeneration Generation)
		{
			const auto Self = Weak.Pin();
			if (!Self || Self->Turn != Asked) return;
			if (*bInline && Result.Status == EESQLStatus::Busy)
			{
				// Refused at once, so nothing has happened yet.
				Self->SaveDone = MoveTemp(Self->Saving);
				Self->Saving.Reset();
				return Self->Postpone();
			}
			Self->BusySince = 0;
			if (Result.IsSuccess()) Self->Pack(MoveTemp(Generation));
			else Self->Saved(MoveTemp(Result));
		};
		if (Options.Game) Session->SaveGameSlot(Slot, Options.Game(), MoveTemp(Done));
		else Session->SaveSlot(Slot, {}, MoveTemp(Done));
		*bInline = false;
	}

	void Pack(FESQLGeneration Generation)
	{
		Run([Task = MakeTask(Reservation), Generation = MoveTemp(Generation), Pair = StoredPair](FWork& Done) mutable
		{
			ESQL::Shared::FLocal Local;
			Done.Result = ESQL::Shared::ReadWorldFile(Generation.Path, Task.MaxBytes, Local.Database, Local.Meta);
			if (Generation.Actors) Local.Paired = MoveTemp(Generation.Actors->Bytes);
			if (Done.Result.IsSuccess()) Task.Store(Done, MoveTemp(Local), Pair);
		}, [](FESQLSharedWorldImpl& Self, FWork& Done)
		{
			Self.Upload(Done, [](FESQLSharedWorldImpl& Impl, FESQLResult Result) { Impl.Saved(MoveTemp(Result)); });
		});
	}

	void Upload(FWork& Done, TFunction<void(FESQLSharedWorldImpl&, FESQLResult)> Then)
	{
		if (!Done.Result.IsSuccess() || Done.Bytes.IsEmpty()) return Then(*this, MoveTemp(Done.Result));
		Hosting->Publish(Reservation, Done.WorldId, Done.Copy, MakeShared<TArray<uint8>>(MoveTemp(Done.Bytes)),
			Reply([Id = Done.Copy.Id, Pair = Done.PairedDigest, Then = MoveTemp(Then)](FESQLSharedWorldImpl& Self, FESQLSharedReply Answer)
		{
			if (Answer.bLost) return Self.Lose(Answer.Result);
			// The last answer can get lost after the copy has become the newest one.
			const auto* Newest = Self.Known.Newest();
			if (Newest && Newest->Id == Id) Answer.Result = {};
			if (Answer.Result.IsSuccess())
			{
				Self.StoredPair = Pair;
				Self.NextRenew = Self.Now() + Self.Options.LeaseSeconds / 3.;
			}
			// Find out whether the storage still answers at all.
			else Self.NextRenew = 0;
			Then(Self, MoveTemp(Answer.Result));
		}));
	}

	void Saved(FESQLResult Result)
	{
		bSaving = false;
		const bool bOk = Result.IsSuccess();
		FailedSaves = bOk ? 0 : FMath::Min(FailedSaves + 1, 4);
		NextSave = bOk ? AfterSave() : Now() + 15. * (1 << FailedSaves);
		auto Callbacks = MoveTemp(Saving);
		Saving.Reset();
		const FESQLSharedState State = Known;
		AnswerAll(MoveTemp(Callbacks), Result, State);
		Notify(bOk ? EESQLSharedEvent::Saved : EESQLSharedEvent::SaveFailed, Result);
	}

	void Save(FDone Done)
	{
		if (Phase != EESQLSharedPhase::Hosting)
			return AnswerAll({MoveTemp(Done)}, NotHosting(), Known, Phase == EESQLSharedPhase::Lost);
		SaveDone.Add(MoveTemp(Done));
	}

	// Leaving

	static FESQLResult NotHosting() { return ESQL::Shared::Fail(EESQLStatus::Closed, TEXT("This PC does not host the shared world.")); }

	void Leave(FDone Done)
	{
		if (Phase != EESQLSharedPhase::Hosting && Phase != EESQLSharedPhase::Leaving)
			return AnswerAll({MoveTemp(Done)}, NotHosting(), Known, Phase == EESQLSharedPhase::Lost);
		LeaveDone.Add(MoveTemp(Done));
		bLeaveWanted = true;
	}

	void StepLeave()
	{
		bLeaveRunning = true;
		bLeaveWanted = false;
		RetryAt = 0;
		Phase = EESQLSharedPhase::Leaving;
		// The last copy includes everything that a save was asked for.
		LeaveDone.Append(MoveTemp(SaveDone));
		SaveDone.Reset();
		if (Left == ELeave::Close)
		{
			auto Result = CloseForGood();
			if (!Result.IsSuccess()) return LeaveFailed(MoveTemp(Result));
			Left = ELeave::Store;
		}
		if (Left == ELeave::Release) return Release();
		Run([Task = MakeTask(Reservation), Pair = StoredPair](FWork& Done)
		{
			ESQL::Shared::FLocal Local;
			Done.Result = ESQL::Shared::ReadLocal(Task.Files.World(Task.Key), Task.Files.Saves(Task.Key), Task.bPaired, Task.MaxBytes, Local);
			if (Done.Result.IsSuccess()) Task.Store(Done, MoveTemp(Local), Pair);
			else if (Task.bPaired && Done.Result.Status == EESQLStatus::NotFound)
			{
				// Closed before the first save with a game object. The newest copy is all there is.
				Done.Result = {};
				Done.bWhole = false;
			}
		}, [](FESQLSharedWorldImpl& Self, FWork& Done)
		{
			Self.bWhole = Done.bWhole;
			Self.Upload(Done, [](FESQLSharedWorldImpl& Impl, FESQLResult Result)
			{
				if (!Result.IsSuccess()) return Impl.LeaveFailed(MoveTemp(Result));
				Impl.Left = ELeave::Release;
				Impl.Release();
			});
		});
	}

	/** Nothing can change the world after this, so the last copy holds every answer that a guest was given. */
	FESQLResult CloseForGood()
	{
		if (!Session || !Session->IsOpen() || !Options.Game) return CloseSession();
		// Take the object and the world at the same state and let nothing in between.
		auto Result = Session->Suspend(10);
		if (!Result.IsSuccess()) return Result;
		const auto Last = MakeShared<FESQLResult>(ESQL::Shared::Fail(EESQLStatus::Failed, TEXT("The last save did not finish.")));
		FESQLSlot Slot{Files.Saves(Reservation)};
		Slot.Retain = 2;
		if (!Session->SaveGameSlot(Slot, Options.Game(), [Last](FESQLResult Done, FESQLGeneration) { *Last = MoveTemp(Done); })) return *Last;
		// This save has collected for the last time. Another collection would move the world past its game object.
		Session->OnCollect().Clear();
		Result = CloseSession();
		return Result.IsSuccess() ? *Last : Result;
	}

	void Release()
	{
		Hosting->Release(Reservation, bWhole, Reply([](FESQLSharedWorldImpl& Self, FESQLSharedReply Answer)
		{
			// Everything is stored. It does not matter if somebody else has gone on with it already.
			if (!Answer.Result.IsSuccess() && !Answer.bLost) return Self.LeaveFailed(MoveTemp(Answer.Result));
			FESQLResult Result;
			if (!Self.bWhole) Result.Message = TEXT("The world was closed without its game object. What happened after its last save is not stored.");
			Self.RemoveLater({Self.Reservation});
			auto Callbacks = Self.TakeCallbacks();
			Self.Forget();
			Self.Phase = EESQLSharedPhase::Idle;
			Self.Mine.Reset();
			Self.DropLock();
			const FESQLSharedState State = Self.Known;
			AnswerAll(MoveTemp(Callbacks), Result, State);
			Self.Notify(EESQLSharedEvent::Left, Result);
		}));
	}

	void LeaveFailed(FESQLResult Result)
	{
		bLeaveRunning = bLeaveWanted = false;
		// A session that refused to close is still being played.
		if (Session && Session->IsOpen()) Phase = EESQLSharedPhase::Hosting;
		else RetryAt = Now() + 30;
		auto Callbacks = MoveTemp(LeaveDone);
		LeaveDone.Reset();
		const FESQLSharedState State = Known;
		AnswerAll(MoveTemp(Callbacks), Result, State);
		Notify(EESQLSharedEvent::LeaveFailed, Result);
	}

	void Stop()
	{
		const auto Cancelled = ESQL::Shared::Fail(EESQLStatus::Cancelled, TEXT("The shared world was stopped."));
		if (Phase == EESQLSharedPhase::Reserving || Phase == EESQLSharedPhase::Loading) return OpenFailed(Cancelled);
		auto Callbacks = TakeCallbacks();
		Forget();
		Phase = EESQLSharedPhase::Idle;
		DropLock();
		const FESQLSharedState State = Known;
		AnswerAll(MoveTemp(Callbacks), Cancelled, State);
	}

	void Tick()
	{
		if (bTicking) return;
		TGuardValue<bool> Guard(bTicking, true);
		if (Work && Work->Ready.Load())
		{
			const auto Then = MoveTemp(AfterWork);
			AfterWork = {};
			const auto Done = Work;
			if (Then) Then(*this, *Done);
			if (Work == Done) Work.Reset();
		}
		const double Time = Now();
		// Once everything is stored, nobody has to wait for this PC any more.
		if (Reservation.IsValid() && !bRenewing && Time >= NextRenew && Left != ELeave::Release) Renew();
		if (Phase == EESQLSharedPhase::Reserving && RetryAt > 0 && Time >= RetryAt)
		{
			RetryAt = 0;
			Claim();
		}
		else if (Phase == EESQLSharedPhase::Hosting && !bSaving)
		{
			if (bLeaveWanted) StepLeave();
			else if (BusySince > 0 && Time - BusySince > 10)
			{
				// The world never comes to rest by itself. Hold it for a moment.
				BusySince = 0;
				if (Session->Suspend().IsSuccess() && Phase == EESQLSharedPhase::Hosting && !bSaving) StartSave();
			}
		}
		else if (Phase == EESQLSharedPhase::Leaving && !bLeaveRunning && (bLeaveWanted || (RetryAt > 0 && Time >= RetryAt))) StepLeave();
	}
};

FESQLSharedWorld::FESQLSharedWorld(TSharedRef<IESQLSharedHosting> Hosting, FESQLSharedOptions Options)
	: Impl(MakeShared<FESQLSharedWorldImpl>(MoveTemp(Hosting), MoveTemp(Options)))
{
	check(IsInGameThread());
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Weak = Impl.ToWeakPtr()](float)
	{
		const auto Self = Weak.Pin();
		if (Self) Self->Tick();
		return Self.IsValid();
	}), 0.1f);
}

FESQLSharedWorld::~FESQLSharedWorld()
{
	FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
	Impl->bDetached = true;
	Impl->Stop();
}

void FESQLSharedWorld::Look(FDone Done)
{
	check(IsInGameThread());
	Impl->Hosting->Look([Weak = Impl.ToWeakPtr(), Done = MoveTemp(Done)](FESQLSharedReply Reply)
	{
		const auto Self = Weak.Pin();
		if (Self && Self->Phase == EESQLSharedPhase::Idle && Reply.Result.IsSuccess()) Self->Known = Reply.State;
		if (Done) Done(MoveTemp(Reply));
	});
}

// An answer that comes at once can be what ends this object.

void FESQLSharedWorld::Open(const FESQLSharedOpen& Request, FOpened Done)
{
	check(IsInGameThread());
	const auto Self = Impl;
	Self->Open(Request, MoveTemp(Done));
}

void FESQLSharedWorld::Save(FDone Done)
{
	check(IsInGameThread());
	const auto Self = Impl;
	Self->Save(MoveTemp(Done));
}

void FESQLSharedWorld::Leave(FDone Done)
{
	check(IsInGameThread());
	const auto Self = Impl;
	Self->Leave(MoveTemp(Done));
}

void FESQLSharedWorld::Stop()
{
	check(IsInGameThread());
	const auto Self = Impl;
	Self->Stop();
}

bool FESQLSharedWorld::SetJoin(const FString& Join)
{
	check(IsInGameThread());
	if (Join.Len() > ESQL::Shared::MaxJoin) return false;
	Impl->Options.Join = Join;
	// The others need it now, not with the next sign of life.
	Impl->NextRenew = 0;
	return true;
}

void FESQLSharedWorld::Tick()
{
	check(IsInGameThread());
	const auto Self = Impl;
	Self->Tick();
}

EESQLSharedPhase FESQLSharedWorld::GetPhase() const { return Impl->Phase; }
const FESQLSharedState& FESQLSharedWorld::GetState() const { return Impl->Known; }
TSharedPtr<FESQLSession> FESQLSharedWorld::GetSession() const { return Impl->Session; }
FESQLSharedWorld::FOnEvent& FESQLSharedWorld::OnEvent() { return Impl->Event; }

bool FESQLSharedWorld::IsHostedByOther() const
{
	return Impl->Known.IsHosted() && !Impl->Mine.Contains(Impl->Known.Reservation);
}

double FESQLSharedWorld::GetSecondsSinceContact() const
{
	return Impl->Reservation.IsValid() ? Impl->Now() - Impl->LastContact : 0;
}

bool FESQLSharedWorld::RemoveLeftover(const FString& Path)
{
	check(IsInGameThread());
	for (const FGuid& Key : Impl->Files.Find())
		if (Key != Impl->Reservation && (Path.Equals(Impl->Files.World(Key)) || Path.Equals(Impl->Files.Saves(Key))))
			return Impl->Files.Remove(Key);
	return false;
}
