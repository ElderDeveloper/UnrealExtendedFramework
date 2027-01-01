// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPlatformSave.h"

#if ESQL_WITH_PLATFORM_SAVES

#include "Containers/StringConv.h"
#include "Containers/Ticker.h"
#include "ESQLFormat.h"
#include "ESQLSaveEnvelope.h"
#include "ESQLWorldInternal.h"
#include "GameFramework/SaveGame.h"
#include "Hash/Blake3.h"

namespace ESQL::PlatformSave
{
	// All access, including provider completions, is on the game thread.
	static TSet<FString> ActiveKeys;

	static FString SlotKey(const FESQLPlatformSlot& Slot)
	{
		if (!Format::ValidName(Slot.Plan.ProfileId) || !Format::ValidName(Slot.SlotId) ||
			Slot.UserKey.IsEmpty() || Slot.UserKey.Len() > 256 || Slot.UserKey.Len() != FCString::Strlen(*Slot.UserKey))
			return {};
		// Profile and slot IDs cannot contain the separator. Never use a player name as a path.
		const FString Text = Slot.Plan.ProfileId + TEXT("|") + Slot.SlotId + TEXT("|") + Slot.UserKey;
		const FTCHARToUTF8 Bytes(*Text);
		return TEXT("esql_") + World::Fingerprint(Bytes.Get(), Bytes.Length());
	}

	static bool Follows(const FEnvelope& Newer, const FEnvelope& Older)
	{
		if (Newer.Sequence - 1 != Older.Sequence || Newer.Parent != Older.Generation) return false;
		if (Newer.bDeleted || Older.bDeleted) return true;
		return Newer.WorldId.Equals(Older.WorldId) && Newer.Epoch == Older.Epoch &&
			Newer.Revision >= Older.Revision && Newer.Version >= Older.Version &&
			Newer.HasPair() == Older.HasPair();
	}
}

struct FESQLPlatformOperation;

struct FESQLPlatformState
{
	FESQLPlatformState(TSharedRef<IESQLSaveProvider> InProvider, FESQLPlatformSlot InSlot)
		: Provider(MoveTemp(InProvider)), Slot(MoveTemp(InSlot)), Key(ESQL::PlatformSave::SlotKey(Slot)) {}

	TSharedRef<IESQLSaveProvider> Provider;
	const FESQLPlatformSlot Slot;
	const FString Key;
	TWeakPtr<FESQLPlatformOperation> Active;
	TWeakPtr<FESQLSession> Bound;
	FGuid Expected;
	FGuid Unconfirmed;
	FGuid FirstAttempt;
	TArray<uint8> FirstPrefix;
	FString CatalogHash;

	void BindGeneration(const FGuid& Id)
	{
		Expected = Id;
		Unconfirmed.Invalidate();
		FirstAttempt.Invalidate();
		FirstPrefix.Empty();
	}
};

struct FESQLPlatformOperation final : TSharedFromThis<FESQLPlatformOperation>
{
	using FEnvelope = ESQL::PlatformSave::FEnvelope;
	enum class EAction { Open, CreateOrOpen, Save, Inspect, Delete };

	FESQLPlatformOperation(TSharedRef<FESQLPlatformState> InState, EAction InAction, FESQLPlatformSave::FCompletion InDone)
		: State(MoveTemp(InState)), Action(InAction), Done(MoveTemp(InDone)) {}

	TSharedRef<FESQLPlatformState> State;
	const EAction Action;
	FESQLPlatformSave::FCompletion Done;
	FESQLPlatformResult Reply;
	FEnvelope Head, Candidate;
	FGuid DeleteGeneration;
	FTSTicker::FDelegateHandle Timer;
	bool bLocked = false;
	bool bFinished = false;
	bool bSubmitted = false;
	bool bWriting = false;
	bool bMirroring = false;
	bool bTornFirst = false;

	void Unlock()
	{
		if (bLocked)
		{
			ESQL::PlatformSave::ActiveKeys.Remove(State->Key);
			State->Active.Reset();
			bLocked = false;
		}
	}

	void Finish(FESQLResult Result = {})
	{
		if (bFinished) return;
		bFinished = true;
		if (Timer.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(Timer);
		// A cancelled or timed-out provider write can still land. Do not let a new writer overtake it.
		if (!bWriting) Unlock();
		Head = {};
		Candidate = {};
		if (!Result.IsSuccess())
		{
			Reply.Result = MoveTemp(Result);
			Reply.Session.Reset();
			Reply.PairedData.Empty();
		}
		auto Callback = MoveTemp(Done);
		if (Callback) Callback(MoveTemp(Reply));
	}

	void Fail(EESQLStatus Status, const TCHAR* Message)
	{
		if (bSubmitted)
		{
			// Cancel and timeout can run before the next login check. Disclose only
			// the attempted ID needed to reconcile an uncertain write.
			const FGuid Attempt = Reply.Generation;
			Reply = {};
			Reply.Generation = Attempt;
			Finish(FESQLResult::Error(EESQLStatus::OutcomeUnknown, TEXT("Platform write unconfirmed. Inspect the generation before retrying.")));
		}
		else
			Finish(FESQLResult::Error(Status, Message));
	}

	bool Current()
	{
		check(IsInGameThread());
		if (!bFinished && !State->Provider->IsCurrent())
		{
			if (!bSubmitted) Reply = {};
			Fail(EESQLStatus::AccessDenied, TEXT("The platform user changed."));
		}
		return !bFinished;
	}

	void Start(USaveGame* Game = nullptr)
	{
		check(IsInGameThread());
		const auto& Slot = State->Slot;
		if (State->Key.IsEmpty() || Slot.MaxBytes < 4096 || Slot.MaxBytes > 256 * 1024 * 1024 ||
			Slot.Plan.MaxImageMB < 1 || Slot.Plan.MaxImageMB > 1024 || Slot.Plan.Releases.IsEmpty() ||
			(Action == EAction::Delete && !DeleteGeneration.IsValid()))
			return Fail(EESQLStatus::InvalidArgument, TEXT("Invalid platform SQL slot, plan, generation or budget."));
		if (ESQL::PlatformSave::ActiveKeys.Contains(State->Key))
			return Fail(EESQLStatus::Busy, TEXT("This platform slot already has an operation in flight."));
		ESQL::PlatformSave::ActiveKeys.Add(State->Key);
		bLocked = true;
		State->Active = AsShared();
		if (!Current()) return;
		Timer = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self = AsShared()](float)
		{
			Self->Timer.Reset();
			Self->Fail(EESQLStatus::TimedOut, TEXT("Platform SQL save operation timed out."));
			return false;
		}), 30.f);

		const auto Session = State->Bound.Pin();
		if (Action == EAction::Open || Action == EAction::CreateOrOpen)
		{
			if (Session && Session->IsOpen()) return Fail(EESQLStatus::InUse, TEXT("Close this handle's session before reopening."));
		}
		if (Action != EAction::Save) return ReadCopy(0);
		if (!Session || !Session->IsOpen()) return Fail(EESQLStatus::Closed, TEXT("Open the platform world before saving."));
		if (Slot.bPaired != (Game != nullptr) || (Game && !IsValid(Game)))
			return Fail(EESQLStatus::InvalidArgument, TEXT("Supply a SaveGame exactly when the slot is paired."));

		Candidate.WorldId = Session->GetWorldId();
		Candidate.Epoch = Session->GetWorldEpoch();
		Candidate.Version = Slot.Plan.Releases.Num();
		Candidate.CatalogHash = State->CatalogHash;
		Session->CapturePlatform(Slot.MaxBytes, Slot.Plan, Game,
			[Self = AsShared()](FESQLResult Result, TArray<uint8> Image, TArray<uint8> Paired)
		{
			if (!Self->Current()) return;
			if (!Result.IsSuccess()) return Self->Finish(MoveTemp(Result));
			Self->Candidate.Revision = Result.Revision;
			Self->Candidate.Database = MoveTemp(Image);
			Self->Candidate.Paired = MoveTemp(Paired);
			Self->ReadCopy(0);
		});
	}

	FString PhysicalKey(int32 Index) const
	{
		return State->Key + (Index ? TEXT("_b") : TEXT("_a"));
	}

	void ReadCopy(int32 Index)
	{
		if (!Current()) return;
		State->Provider->Read(PhysicalKey(Index), State->Slot.MaxBytes,
			[Self = AsShared(), Index](EESQLStatus Status, TArray<uint8> Bytes)
		{
			if (!Self->Current()) return;
			FEnvelope Save;
			if (Status == EESQLStatus::Completed)
			{
				const bool bMetadataOnly = Self->Action != EAction::Open && Self->Action != EAction::CreateOrOpen;
				Status = ESQL::PlatformSave::Decode(Self->State->Key, Bytes, Self->State->Slot.MaxBytes, Save, bMetadataOnly).Status;
				const auto& Prefix = Self->State->FirstPrefix;
				if (Status == EESQLStatus::Damaged && Index == 0 && !Prefix.IsEmpty() && Bytes.Num() >= Prefix.Num())
					Self->bTornFirst = !FMemory::Memcmp(Prefix.GetData(), Bytes.GetData(), Prefix.Num());
			}
			Bytes.Empty();
			if (Status == EESQLStatus::Damaged) Self->Reply.bDamagedCopy = true;
			else if (Status == EESQLStatus::Completed)
			{
				if (((Save.Sequence - 1) & 1) != Index)
					return Self->Fail(EESQLStatus::InUse, TEXT("Unexpected SQL save copy. Resolve storage conflicts first."));
				if (Self->Head.Sequence)
				{
					const bool bNewer = Save.Sequence > Self->Head.Sequence;
					if (!ESQL::PlatformSave::Follows(bNewer ? Save : Self->Head, bNewer ? Self->Head : Save))
						return Self->Fail(EESQLStatus::InUse, TEXT("SQL save histories diverged. Resolve storage conflicts first."));
				}
				if (Save.Sequence > Self->Head.Sequence) Self->Head = MoveTemp(Save);
			}
			else if (Status != EESQLStatus::NotFound)
				return Self->Fail(Status, TEXT("Cannot safely read both platform save copies."));
			if (!Index) Self->ReadCopy(1);
			else Self->Select(Status == EESQLStatus::NotFound);
		});
	}

	void Describe(const FEnvelope& Save)
	{
		Reply.Generation = Save.Generation;
		Reply.Sequence = Save.Sequence;
		Reply.WorldId = Save.WorldId;
		Reply.Version = Save.Version;
		Reply.bDeleted = Save.bDeleted;
		Reply.bHasPairedData = Save.HasPair();
		Reply.Result.Revision = Save.Revision;
	}

	void Select(bool bSecondAbsent)
	{
		if (!Head.Sequence && Reply.bDamagedCopy)
		{
			// Only the still-bound writer can recognize its own interrupted first
			// generation. Preserve A and retry into a confirmed empty B. Neither
			// guessed absence nor an unreadable or unrelated header permits repair.
			if (Action == EAction::Save && bTornFirst && bSecondAbsent &&
				!State->Expected.IsValid() && State->FirstAttempt.IsValid())
			{
				Head.Sequence = 1;
				Head.Generation = State->FirstAttempt;
				return Publish();
			}
			return Fail(EESQLStatus::Damaged, TEXT("No intact SQL save generation."));
		}
		Describe(Head);
		if (Action != EAction::Inspect && Head.Version > State->Slot.Plan.Releases.Num())
			return Fail(EESQLStatus::TooNew, TEXT("This save belongs to a newer world release."));
		const bool bMissing = !Head.Sequence || Head.bDeleted;
		// A first write that initially looked damaged can become readable after
		// a failed retry into B. Accept only the exact IDs this writer submitted.
		const bool bFirstReturned = !State->Expected.IsValid() && bSecondAbsent && Head.Sequence == 1 &&
			Head.Generation == State->FirstAttempt;
		const bool bRepair = !State->Expected.IsValid() && Head.Sequence == 2 && Head.Parent == State->FirstAttempt;
		if (!bMissing && (bFirstReturned || (Head.Generation == State->Unconfirmed && (Head.Parent == State->Expected || bRepair))))
			State->BindGeneration(Head.Generation);
		if (Action == EAction::Delete)
		{
			if (DeleteGeneration != Head.Generation)
				return Fail(EESQLStatus::InUse, TEXT("The generation selected for deletion changed."));
			Candidate.bDeleted = true;
			return Publish();
		}
		if (Action == EAction::Save)
		{
			if (Head.Generation != State->Expected || (!bMissing &&
				(!Candidate.WorldId.Equals(Head.WorldId) || Candidate.Epoch != Head.Epoch ||
				Candidate.Revision < Head.Revision || Candidate.Version < Head.Version ||
				Candidate.HasPair() != Head.HasPair())))
				return Fail(EESQLStatus::InUse, TEXT("The platform save changed since this world was opened."));
			return Publish();
		}
		if (bMissing && Action != EAction::CreateOrOpen)
			return Fail(EESQLStatus::NotFound, TEXT("No live platform SQL save."));
		if (Action == EAction::Inspect) return Finish();
		OpenWorld(bMissing);
	}

	void OpenWorld(bool bNew)
	{
		const auto& Slot = State->Slot;
		if (!bNew && Slot.bPaired != Head.HasPair())
			return Fail(EESQLStatus::InvalidProfile, TEXT("SQL-only and paired slots cannot replace each other."));
		FESQLProfile Profile;
		Profile.Id = Slot.Plan.ProfileId;
		Profile.CatalogPath = Slot.Plan.CatalogPath;
		Profile.Limits = Slot.Limits;
		Profile.Resident = Slot.Resident;
		Profile.Tracked = Slot.Tracked;
		Profile.MaxResidentBytes = Slot.MaxResidentBytes;
		Profile.MaxImageMB = Slot.Plan.MaxImageMB;
		Profile.bManagedWorld = true;
		Profile.RequiredWorldVersion = Slot.Plan.Releases.Num();
		auto Result = Profile.Validate();
		if (!Result.IsSuccess()) return Finish(MoveTemp(Result));

		// Rebuild privately from the project's own schema, never play directly on provider pages.
		TUniquePtr<ESQL::World::FPrivateWorld> Prepared;
		FESQLUpgradeReport Source;
		FString SourceCatalog;
		Result = ESQL::World::BuildMemory(Slot.Plan, Head.Database, Reply.Upgrade, Prepared, &Source, &SourceCatalog,
			Slot.Limits.MaxValueBytes);
		if (!Result.IsSuccess()) return Finish(MoveTemp(Result));
		if (!bNew && (!Source.ProfileId.Equals(Profile.Id) || !Source.WorldId.Equals(Head.WorldId) ||
			Source.Version != Head.Version || Source.Epoch != Head.Epoch || Source.Revision != Head.Revision ||
			!SourceCatalog.Equals(Head.CatalogHash)))
			return Fail(EESQLStatus::Damaged, TEXT("SQL save metadata disagrees with the stored world."));
		const FString Catalog = Prepared->Connection.CatalogFingerprint();
		if (!bNew && Source.Version == Reply.Upgrade.Version && !Catalog.Equals(SourceCatalog))
			return Fail(EESQLStatus::SchemaMismatch, TEXT("The catalog changed without a world release."));
		if (!bNew && Slot.bPaired && (Source.Revision != Reply.Upgrade.Revision || Source.Version != Reply.Upgrade.Version))
			return Fail(EESQLStatus::UpgradeFailed, TEXT("Reconcile paired actor data before upgrading this save."));
		if (!Current()) return;
		Result = FESQLSession::OpenInternal(Profile, Reply.Session, &Prepared->Connection);
		if (!Result.IsSuccess()) return Finish(MoveTemp(Result));
		State->Bound = Reply.Session;
		State->BindGeneration(Head.Generation);
		State->CatalogHash = Catalog;
		Reply.PairedData = MoveTemp(Head.Paired);
		Reply.bDeleted = false;
		Reply.WorldId = Reply.Upgrade.WorldId;
		Reply.Version = Reply.Upgrade.Version;
		Reply.Result.Revision = Reply.Upgrade.Revision;
		Finish();
	}

	void Publish()
	{
		if (!Current()) return;
		if (Head.Sequence == MAX_int64 || (Action == EAction::Delete && !bMirroring && Head.Sequence == MAX_int64 - 1))
			return Fail(EESQLStatus::TooLarge, TEXT("Platform generation counter exhausted."));
		Candidate.Sequence = Head.Sequence + 1;
		Candidate.Parent = Head.Generation;
		Candidate.Generation = FGuid::NewGuid();
		Head = {};
		auto Bytes = MakeShared<TArray<uint8>>();
		auto Result = ESQL::PlatformSave::Encode(State->Key, Candidate, State->Slot.MaxBytes, *Bytes);
		if (!Result.IsSuccess()) return Fail(Result.Status, TEXT("Cannot encode this platform save within its limits."));
		Describe(Candidate);
		Candidate.Database.Empty();
		Candidate.Paired.Empty();
		const FString Name = PhysicalKey(int32((Candidate.Sequence - 1) & 1));
		// The engine accepts a mutable shared buffer. Verify against its contents before submission.
		const int32 Size = Bytes->Num();
		const auto Digest = FBlake3::HashBuffer(Bytes->GetData(), Size);
		if (Action == EAction::Save)
		{
			State->Unconfirmed = Candidate.Generation;
			if (Candidate.Sequence == 1)
			{
				State->FirstAttempt = Candidate.Generation;
				State->FirstPrefix.Reset();
				State->FirstPrefix.Append(Bytes->GetData(), ESQL::PlatformSave::GenerationPrefixBytes);
			}
		}
		bSubmitted = bWriting = true;
		State->Provider->Write(Name, Bytes, [Self = AsShared(), Size, Digest, Name](EESQLStatus Status)
		{
			Self->bWriting = false;
			if (Self->bFinished) return Self->Unlock();
			if (!Self->Current()) return;
			if (Status != EESQLStatus::Completed) return Self->Fail(Status, TEXT("Platform SQL save failed."));
			Self->State->Provider->Read(Name, Self->State->Slot.MaxBytes,
				[Self, Size, Digest](EESQLStatus Read, TArray<uint8> Actual)
			{
				if (!Self->Current()) return;
				if (Read != EESQLStatus::Completed || Actual.Num() != Size ||
					FMemory::Memcmp(FBlake3::HashBuffer(Actual.GetData(), Size).GetBytes(),
						Digest.GetBytes(), sizeof(FBlake3Hash::ByteArray)))
					return Self->Fail(Read, TEXT("Cannot verify the published SQL save."));
				Self->Confirmed();
			});
		});
	}

	void Confirmed()
	{
		if (Action == EAction::Delete)
		{
			// A verified tombstone must also survive damage to either copy after deletion.
			State->Bound.Reset();
			if (!bMirroring)
			{
				bMirroring = true;
				Head = MoveTemp(Candidate);
				Candidate = {};
				Candidate.bDeleted = true;
				return Publish();
			}
		}
		State->BindGeneration(Reply.Generation);
		Finish();
	}
};

FESQLPlatformSave::FESQLPlatformSave(TSharedRef<IESQLSaveProvider> Provider, FESQLPlatformSlot Slot)
	: State(MakeShared<FESQLPlatformState>(MoveTemp(Provider), MoveTemp(Slot))) {}

void FESQLPlatformSave::Open(bool bCreateIfMissing, FCompletion Done)
{
	MakeShared<FESQLPlatformOperation>(State, bCreateIfMissing ? FESQLPlatformOperation::EAction::CreateOrOpen :
		FESQLPlatformOperation::EAction::Open, MoveTemp(Done))->Start();
}

void FESQLPlatformSave::Save(FCompletion Done, USaveGame* Game)
{
	MakeShared<FESQLPlatformOperation>(State, FESQLPlatformOperation::EAction::Save, MoveTemp(Done))->Start(Game);
}

void FESQLPlatformSave::Inspect(FCompletion Done)
{
	MakeShared<FESQLPlatformOperation>(State, FESQLPlatformOperation::EAction::Inspect, MoveTemp(Done))->Start();
}

void FESQLPlatformSave::Delete(FGuid ExpectedGeneration, FCompletion Done)
{
	auto Op = MakeShared<FESQLPlatformOperation>(State, FESQLPlatformOperation::EAction::Delete, MoveTemp(Done));
	Op->DeleteGeneration = ExpectedGeneration;
	Op->Start();
}

void FESQLPlatformSave::Cancel()
{
	check(IsInGameThread());
	if (auto Op = State->Active.Pin()) Op->Fail(EESQLStatus::Cancelled, TEXT("Platform SQL operation cancelled."));
}

#endif
