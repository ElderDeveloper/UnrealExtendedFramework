// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveSubsystem.h"

#include "Containers/Ticker.h"
#include "ESaveInternal.h"
#include "ESaveSettings.h"
#include "ExtendedSaveModule.h"
#include "HAL/PlatformProcess.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "PlatformFeatures.h"
#include "SaveGameSystem.h"
#include "Serialization/MemoryWriter.h"
#include <algorithm>

/**
 * The save subsystem's files: the two copies of each slot, and the list of slots.
 */

#if WITH_DEV_AUTOMATION_TESTS
namespace ESavePrivate
{
	bool bTestSavesUsed = false;
	FString WatchedSlot;
	int32 SlotReads = 0;

	void CountSlotReads(const FString& SlotName)
	{
		WatchedSlot = SlotName;
		SlotReads = 0;
	}

	int32 GetSlotReadCount() { return SlotReads; }

	void NoteSlotRead(const FString& SlotName)
	{
		if (WatchedSlot == SlotName) ++SlotReads;
	}
}

void ESavePrivate::UseTestSaves()
{
	bTestSavesUsed = true;
}

void ESavePrivate::DeleteTestSaves(const bool bAlways)
{
	ISaveGameSystem* SaveSystem = bAlways || bTestSavesUsed ? IPlatformFeaturesModule::Get().GetSaveGameSystem() : nullptr;
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	TArray<FString> FileNames;
	bTestSavesUsed = false;
	ESaveFile::WaitForWrites();
	if (SaveSystem && SaveSystem->GetSaveGameNames(FileNames, UserIndex))
	{
		for (const FString& FileName : FileNames)
		{
			if (FileName.StartsWith(TestPrefix))
			{
				UGameplayStatics::DeleteGameInSlot(FileName, UserIndex);
			}
		}
	}
}
#endif

/** Neither the worker nor the ticker owns the subsystem. Only the game thread runs Start. */
struct FESavePendingPack
{
	TFuture<void> Task;
	TFunction<void()> Start;
};

namespace ESaveFilesPrivate
{
	/** A file may be held for a moment: by a read that is still under way, a virus scanner or a backup program. */
	constexpr int32 MaxAttempts = 10;
	constexpr float AttemptSeconds = 0.02f;

	/** Does Work until it says that it worked, or that moment is over. */
	bool Insist(const TFunctionRef<bool()> Work)
	{
		for (int32 Attempt = 0; Attempt < MaxAttempts; ++Attempt)
		{
			if (Attempt > 0)
			{
				FPlatformProcess::Sleep(AttemptSeconds);
			}
			if (Work())
			{
				return true;
			}
		}
		return false;
	}

	/** Other Unreal systems keep native USaveGame files in the same directory. Even a stale
	 * listing of our slot does not confer ownership of a native file or a different profile. */
	bool CanReplaceBytes(const TArray<uint8>& Bytes, const FString& SlotName, const FESaveSlotInfo* Listed, bool bInspectOnly = false)
	{
		// Some projects also use the platform's save directory for Extended SQL envelopes.
		if (Bytes.Num() >= 4 && (FMemory::Memcmp(Bytes.GetData(), "GVAS", 4) == 0 || FMemory::Memcmp(Bytes.GetData(), "ESQP", 4) == 0))
		{
			return false;
		}
		FESaveSlotInfo Info;
		FESaveSeal Seal;
		if (ESaveFile::UnpackInfo(Bytes, Info, Seal))
		{
			const bool bReadable = ESaveFile::CanRead(Info.FileFormat);
			if (!Info.Revision.IsValid() || (bReadable && Info.SlotName != SlotName))
			{
				return false;
			}
			if (bInspectOnly) return true;  // deliberate deletion can free a slot from a newer build
			if (UESaveSubsystem::IsFromNewerVersion(Info)) return false;
			// Even a resealed copy of the same revision can carry a more recent local sequence.
			if (!bReadable) return Listed && Info.SaveSequence <= Listed->SaveSequence;
			// The file can reappear after a failed read, or change in a capture callback.
			// A valid revision we did not see must not be mistaken for the older backup.
			if (!Listed || Info.SaveSequence > Listed->SaveSequence
				|| (Info.SaveSequence == Listed->SaveSequence && Info.Revision != Listed->Revision))
			{
				return !ESaveFile::ValidateBodyVerified(Bytes, Seal);  // a corrupt body may be replaced after recovery
			}
			return true;
		}
		// What a crash, a full disk or a power cut leaves of a save: its beginning, its end, or a file with nothing in it.
		// Of a listed copy there may be even less.
		return ESaveFile::IsBlank(Bytes) || ESaveFile::IsOurs(Bytes) || ESaveFile::ReadSeal(Bytes, Seal) || Listed != nullptr;
	}

	bool CheckLocalFile(const FString& FileName, int32 User, const FString& SlotName, const FESaveSlotInfo* Listed, bool bInspectOnly = false)
	{
		if (!UGameplayStatics::DoesSaveGameExist(FileName, User))
		{
			return true;
		}
#if WITH_DEV_AUTOMATION_TESTS
		ESavePrivate::NoteSlotRead(SlotName);
#endif
		TArray<uint8> Bytes;
		return UGameplayStatics::LoadDataFromSlot(Bytes, FileName, User) && CanReplaceBytes(Bytes, SlotName, Listed, bInspectOnly);
	}

	// A torn index may have lost its seal. Compare the entire native header up through the
	// class path against one written by this engine, without deserializing the damaged file.
	bool HasIndexHeader(const TArray<uint8>& Bytes)
	{
		TArray<uint8> Sample;
		if (!UGameplayStatics::SaveGameToMemory(NewObject<UESaveIndex>(), Sample) || Sample.IsEmpty())
		{
			return false;
		}
		TArray<uint8> ClassField;
		FMemoryWriter Writer(ClassField, true);
		FString ClassName = UESaveIndex::StaticClass()->GetPathName();
		Writer << ClassName;
		const uint8* End = Sample.GetData() + Sample.Num();
		const uint8* Found = std::search(static_cast<const uint8*>(Sample.GetData()), End, ClassField.GetData(), ClassField.GetData() + ClassField.Num());
		if (Found == End)
		{
			return false;
		}
		// One that was cut off inside the header names no class, so nothing can read it any more.
		const int32 HeaderSize = static_cast<int32>(Found - Sample.GetData()) + ClassField.Num();
		const int32 Compared = FMath::Min(Bytes.Num(), HeaderSize);
		return Compared > 0 && FMemory::Memcmp(Bytes.GetData(), Sample.GetData(), Compared) == 0;
	}

	/** An earlier list, whole or damaged, or a file with nothing in it. */
	bool CanReplaceIndex(const TArray<uint8>& Bytes)
	{
		FESaveSeal Seal;
		return ESaveFile::IsBlank(Bytes) || (ESaveFile::ReadSeal(Bytes, Seal)
			? Seal.Format == ESaveFormat::List && !Seal.bDeleted && !Seal.Revision.IsValid()
			: HasIndexHeader(Bytes));
	}

	bool CanReplaceIndexNow(const FString& FileName, int32 User)
	{
		TArray<uint8> Bytes;
		return !UGameplayStatics::DoesSaveGameExist(FileName, User)
			|| (UGameplayStatics::LoadDataFromSlot(Bytes, FileName, User) && CanReplaceIndex(Bytes));
	}

	void CheckIndexFile(const FString& FileName, TFunction<void(bool bReplace)> Done)
	{
		if (!UGameplayStatics::DoesSaveGameExist(FileName, UESaveSettings::Get()->UserIndex))
		{
			Done(true);
			return;
		}
		ESaveFile::Read(FileName, [Done = MoveTemp(Done)](bool bRead, const TArray<uint8>& Bytes) { Done(bRead && CanReplaceIndex(Bytes)); });
	}

	/**
	 * After a write that failed: whether it never began, because the file is protected or another program holds it. Then the
	 * file is as it was. One that broke off says that the disk is full.
	 */
	bool WasRefused(bool bRead, const TArray<uint8>& Bytes)
	{
		FESaveSeal Seal;
		return !bRead || ESaveFile::Check(Bytes, Seal);
	}

	bool WasRefusedNow(const FString& FileName, int32 User)
	{
		TArray<uint8> Bytes;
		return !UGameplayStatics::DoesSaveGameExist(FileName, User)
			|| WasRefused(UGameplayStatics::LoadDataFromSlot(Bytes, FileName, User), Bytes);
	}

	/** A failed read used to retry both copies synchronously, even for a damaged file.
	 * Retry just the failed platform operation once. Corrupt bytes are handled by the caller. */
	void ReadWithRetry(const FString& FileName, TFunction<void(bool, const TArray<uint8>&)> Done)
	{
		ESaveFile::Read(FileName, [FileName, User = UESaveSettings::Get()->UserIndex, Done = MoveTemp(Done)]
			(bool bRead, const TArray<uint8>& Bytes)
		{
			if (!bRead && User == UESaveSettings::Get()->UserIndex)
			{
				ESaveFile::Read(FileName, Done);
				return;
			}
			Done(bRead, Bytes);
		});
	}

	/** Inspect one borrowed platform buffer at a time. Never retain either payload across capture. */
	struct FSlotRotation
	{
		explicit FSlotRotation(const UESaveIndex& Index, const FString& SlotName)
		{
			if (const int32* Newest = Index.NewestCopy.Find(SlotName))
			{
				First = *Newest == 1 ? 1 : 0;
				bListedCopy = *Newest == First;
			}
		}

		int32 First = 0;
		bool bListedCopy = false;
		bool bMatchedFirst = false;

		bool CanDeferBackup(const UESaveIndex& Index, const FString& SlotName) const
		{
			// A cold list might predate either file. Only a completed rotation in this
			// instance and a fresh full check of its surviving file allow a single scan.
			return bMatchedFirst && UESaveSettings::Get()->bKeepBackup && Index.RecentRotations.Contains(SlotName);
		}
		int32 Best = INDEX_NONE;
		int64 Sequence = 0;
		TOptional<FESaveSlotInfo> Replacement;

		void Inspect(const FString& SlotName, int32 Copy, const TArray<uint8>& Bytes, const FESaveSlotInfo* Listed)
		{
			FESaveSeal Seal;
			// The older copy cannot win once a valid newer one has been checked. The footer
			// alone never authorizes a write. The actual destination is checked again after capture.
			if (Best != INDEX_NONE && (!ESaveFile::ReadSeal(Bytes, Seal) || Seal.Sequence <= Sequence))
			{
				return;
			}
			if (!ESaveFile::Check(Bytes, Seal) || Seal.bDeleted
				|| (Seal.Format == ESaveFormat::List && !Seal.Revision.IsValid())) return;
			if (Listed && bListedCopy && Copy == First && Listed->Revision == Seal.Revision && Listed->SaveSequence == Seal.Sequence
				&& Listed->FileFormat == Seal.Format)
			{
				bMatchedFirst = true;
				Best = Copy;
				Sequence = Seal.Sequence;
				return;
			}
			FESaveSlotInfo Info;
			if (!ESaveFile::UnpackInfoVerified(Bytes, Seal, Info)) return;
			if (ESaveFile::CanRead(Info.FileFormat) && (Info.SlotName != SlotName
				|| (!UESaveSubsystem::IsFromNewerVersion(Info) && !ESaveFile::ValidateBodyVerified(Bytes, Seal))))
			{
				return;
			}
			Info.SlotName = SlotName;
			Best = Copy;
			Sequence = Seal.Sequence;
			Replacement = MoveTemp(Info);
		}
	};

	/** Adds the copy when it is whole, keeping the newest first. */
	template <typename Buffer>
	bool AddCopy(const int32 Copy, Buffer&& Bytes, TArray<FESaveCopy>& InOutCopies)
	{
		FESaveCopy Whole;
		if (!ESaveFile::Check(Bytes, Whole.Seal) || Whole.Seal.bDeleted
			|| (Whole.Seal.Format == ESaveFormat::List && !Whole.Seal.Revision.IsValid()))
		{
			return false;
		}
		Whole.Copy = Copy;
		Whole.Bytes = Forward<Buffer>(Bytes);
		const bool bNewer = InOutCopies.Num() > 0 && Whole.Seal.Sequence > InOutCopies[0].Seal.Sequence;
		InOutCopies.Insert(MoveTemp(Whole), bNewer ? 0 : InOutCopies.Num());
		return true;
	}
}

// Files

bool UESaveSubsystem::IsIndexUserCurrent() const
{
	return SlotIndex && IndexUser == UESaveSettings::Get()->UserIndex;
}

bool UESaveSubsystem::DoFilesExist(const FString& SlotName) const
{
	if (!IsIndexUserCurrent()) return false;
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	return UGameplayStatics::DoesSaveGameExist(GetFileName(SlotName, 0), UserIndex)
		|| UGameplayStatics::DoesSaveGameExist(GetFileName(SlotName, 1), UserIndex);
}

bool UESaveSubsystem::HasRotationSource(const FESaveSlotWrite& Write) const
{
	if (!IsIndexUserCurrent()) return false;
	const bool bRotating = UESaveSettings::Get()->bKeepBackup && Write.Previous.IsSet() && Write.Copy != Write.PreviousCopy;
	if (!bRotating) return !Write.bDeferredBackup;
	// Losing the source while packing would make the target the only surviving file.
	return UGameplayStatics::DoesSaveGameExist(GetFileName(Write.SlotName, Write.PreviousCopy), IndexUser);
}

void UESaveSubsystem::CheckWriteDestination(const FString& SlotName, int32 Copy, TFunction<void(bool)> Then,
	const TSharedPtr<FESaveSlotWrite>& Pending, bool bFinishOnShutdown)
{
	if (!IsIndexUserCurrent())
	{
		Then(false);
		return;
	}
	const int32 User = UESaveSettings::Get()->UserIndex;
	const FString File = GetFileName(SlotName, Copy);
	if (!UGameplayStatics::DoesSaveGameExist(File, User))
	{
		Then(true);
		return;
	}

	const TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	const FGuid CheckId = FGuid::NewGuid();
	const auto Complete = [WeakThis, Owner, User, Pending, File, SlotName, Then = MoveTemp(Then)](const TArray<uint8>* Bytes, bool bRead)
	{
		const UESaveSubsystem* Save = WeakThis.Get();
		if (!bRead || !Save || !Owner.IsValid() || Save->SlotIndex.Get() != Owner.Get() || UESaveSettings::Get()->UserIndex != User)
		{
			Then(false);
			return;
		}
		// A local write already has a provisional entry. Only its predecessor proves ownership.
		const FESaveSlotInfo* Listed = Pending.IsValid() ? (Pending->Previous.IsSet() ? &Pending->Previous.GetValue() : nullptr)
			: Owner->FindSlot(SlotName);
		Then(Bytes ? ESaveFilesPrivate::CanReplaceBytes(*Bytes, SlotName, Listed)
			: ESaveFilesPrivate::CheckLocalFile(File, User, SlotName, Listed));
	};
	if (bFinishOnShutdown)
	{
		PendingFileChecks.Add(CheckId, [Complete]() { Complete(nullptr, true); });
	}
#if WITH_DEV_AUTOMATION_TESTS
	ESavePrivate::NoteSlotRead(SlotName);
#endif
	ESaveFilesPrivate::ReadWithRetry(File, [WeakThis, CheckId, Complete, bFinishOnShutdown](bool bRead, const TArray<uint8>& Bytes)
	{
		UESaveSubsystem* Save = WeakThis.Get();
		if (bFinishOnShutdown && (!Save || !Save->PendingFileChecks.Remove(CheckId))) return;
		// Only FinishWrites can take over synchronously. A failed platform read never grants ownership.
		Complete(&Bytes, bRead);
	});
}

bool UESaveSubsystem::OwnsLocalFiles(const FString& SlotName) const
{
	if (!IsIndexUserCurrent()) return false;
	const FESaveSlotInfo* Listed = SlotIndex->FindSlot(SlotName);
	const int32 User = UESaveSettings::Get()->UserIndex;
	return ESaveFilesPrivate::CheckLocalFile(GetFileName(SlotName, 0), User, SlotName, Listed, /*bInspectOnly*/ true)
		&& ESaveFilesPrivate::CheckLocalFile(GetFileName(SlotName, 1), User, SlotName, Listed, /*bInspectOnly*/ true);
}

bool UESaveSubsystem::AreFilesBlank(const FString& SlotName) const
{
	const int32 User = UESaveSettings::Get()->UserIndex;
	for (int32 Copy = 0; Copy < 2; ++Copy)
	{
		TArray<uint8> Bytes;
		const FString FileName = GetFileName(SlotName, Copy);
		if (UGameplayStatics::DoesSaveGameExist(FileName, User)
			&& !(UGameplayStatics::LoadDataFromSlot(Bytes, FileName, User) && ESaveFile::IsBlank(Bytes)))
		{
			return false;
		}
	}
	return true;
}

int32 UESaveSubsystem::GetCopyToWrite(const FString& SlotName) const
{
	// Over the older copy; the newer one stays intact until the write has succeeded.
	const UESaveSettings* Settings = UESaveSettings::Get();
	const int32* Newest = SlotIndex->NewestCopy.Find(SlotName);
	if (!Settings->bKeepBackup || !Newest)
	{
		return 0;
	}
	// If the listed copy disappeared outside the game, the other file is the sole remaining backup.
	return UGameplayStatics::DoesSaveGameExist(GetFileName(SlotName, *Newest), Settings->UserIndex) ? 1 - *Newest : *Newest;
}

bool UESaveSubsystem::IsFromNewerVersion(const FESaveSlotInfo& Info)
{
	return Info.FileFormat > ESaveFormat::Slot || Info.SchemaVersion > UESaveSettings::Get()->CurrentSchemaVersion;
}

void UESaveSubsystem::ReadCopies(const FString& SlotName, TFunction<void(TArray<FESaveCopy>& Copies, bool bLostCopy)> OnDone, const bool bReportDamage)
{
	if (!IsIndexUserCurrent())
	{
		TArray<FESaveCopy> Empty;
		OnDone(Empty, true);
		return;
	}
	struct FReads
	{
		TArray<FESaveCopy> Copies;
		TArray<int32> LostCopies;
		int32 Remaining = 0;
	};
	const TSharedRef<FReads> Reads = MakeShared<FReads>();

	TArray<int32> Existing;
	for (int32 Copy = 0; Copy < 2; ++Copy)
	{
		if (UGameplayStatics::DoesSaveGameExist(GetFileName(SlotName, Copy), UESaveSettings::Get()->UserIndex))
		{
			Existing.Add(Copy);
		}
	}
	if (Existing.Num() == 0)
	{
		OnDone(Reads->Copies, false);
		return;
	}

	Reads->Remaining = Existing.Num();
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	for (const int32 Copy : Existing)
	{
		ESaveFilesPrivate::ReadWithRetry(GetFileName(SlotName, Copy),
			[WeakThis, Owner, Reads, SlotName, Listed = GetListedRevision(SlotName), Copy, OnDone, bReportDamage](bool bRead, const TArray<uint8>& Bytes)
		{
			if (!bRead || !ESaveFilesPrivate::AddCopy(Copy, Bytes, Reads->Copies))
			{
				Reads->LostCopies.Add(Copy);
			}
			if (--Reads->Remaining > 0)
			{
				return;
			}
			UESaveSubsystem* This = WeakThis.Get();
			if (!This || !This->IsIndexUserCurrent() || This->SlotIndex.Get() != Owner.Get())
			{
				Reads->Copies.Reset();
				OnDone(Reads->Copies, true);
				return;
			}
			if (This->GetListedRevision(SlotName) != Listed)
			{
				// Save Now has written the slot meanwhile, so these are older, or a part of each.
				Reads->Copies.Reset();
				This->ReadCopies(SlotName, OnDone, bReportDamage);
				return;
			}
			for (const int32 Lost : Reads->LostCopies)
			{
				UE_CLOG(bReportDamage, LogExtendedSave, Warning, TEXT("Copy %d of %s could not be read: it is damaged, cut short or not a save."), Lost, *SlotName);
			}
			OnDone(Reads->Copies, Reads->LostCopies.Num() > 0);
		});
	}
}

TArray<FESaveCopy> UESaveSubsystem::ReadCopiesNow(const FString& SlotName) const
{
	if (!IsIndexUserCurrent()) return {};
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	TArray<FESaveCopy> Copies;
	for (int32 Copy = 0; Copy < 2; ++Copy)
	{
		const FString FileName = GetFileName(SlotName, Copy);
		TArray<uint8> Bytes;
		if (UGameplayStatics::DoesSaveGameExist(FileName, UserIndex) && UGameplayStatics::LoadDataFromSlot(Bytes, FileName, UserIndex))
		{
			ESaveFilesPrivate::AddCopy(Copy, MoveTemp(Bytes), Copies);
		}
	}
	return Copies;
}

bool UESaveSubsystem::LearnSlot(const FString& SlotName, const TArray<FESaveCopy>& Copies)
{
	for (const FESaveCopy& Copy : Copies)
	{
		FESaveSlotInfo Info;
		if (ESaveFile::UnpackInfoVerified(Copy.Bytes, Copy.Seal, Info))
		{
			if (ESaveFile::CanRead(Info.FileFormat) && (Info.SlotName != SlotName
				|| (!IsFromNewerVersion(Info) && !ESaveFile::ValidateBodyVerified(Copy.Bytes, Copy.Seal))))
			{
				continue;
			}
			Info.SlotName = SlotName;  // only the seal is readable for older and future formats
			SlotIndex->RecordSlot(Info, Copy.Copy);
			return true;
		}
	}
	return false;
}

void UESaveSubsystem::RefreshSlotForWrite(const FString& SlotName, TFunction<void(bool)> Then)
{
	if (!IsIndexUserCurrent())
	{
		if (Then) Then(false);
		return;
	}
	const FESaveSlotInfo* Listed = SlotIndex->FindSlot(SlotName);
	if (Listed && IsFromNewerVersion(*Listed))
	{
		SlotIndex->RecentRotations.Remove(SlotName);
		if (Then) Then(true);
		return;  // a failed read cannot unlock a newer version
	}
	using ESaveFilesPrivate::FSlotRotation;
	const int32 User = UESaveSettings::Get()->UserIndex;
	if (!Then)
	{
		FSlotRotation Scan(*SlotIndex, SlotName);
		for (const int32 Copy : { Scan.First, 1 - Scan.First })
		{
			const FString File = GetFileName(SlotName, Copy);
			TArray<uint8> Bytes;
			if (!UGameplayStatics::DoesSaveGameExist(File, User)) continue;
#if WITH_DEV_AUTOMATION_TESTS
			ESavePrivate::NoteSlotRead(SlotName);
#endif
			if (UGameplayStatics::LoadDataFromSlot(Bytes, File, User))
			{
				Scan.Inspect(SlotName, Copy, Bytes, Listed);
				if (Scan.CanDeferBackup(*SlotIndex, SlotName)) return;
			}
		}
		SlotIndex->RecentRotations.Remove(SlotName);
		if (Scan.Replacement.IsSet())
		{
			SlotIndex->RecordSlot(*Scan.Replacement, Scan.Best);
			bIndexWriteNeeded = true;
		}
		return;
	}

	const TSharedRef<FSlotRotation> Scan = MakeShared<FSlotRotation>(*SlotIndex, SlotName);
	const TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	const auto Current = [WeakThis, Owner, User, SlotName, Revision = GetListedRevision(SlotName)]()
	{
		const UESaveSubsystem* Save = WeakThis.Get();
		return Save && !Save->bDeinitialized && Save->SavingSnapshot && Owner.IsValid() && Save->SlotIndex.Get() == Owner.Get()
			&& UESaveSettings::Get()->UserIndex == User && Save->GetListedRevision(SlotName) == Revision;
	};
	const auto Finish = [WeakThis, Current, Scan, Then = MoveTemp(Then)]()
	{
		const bool bCurrent = Current();
		if (bCurrent && Scan->Replacement.IsSet())
		{
			WeakThis->SlotIndex->RecordSlot(*Scan->Replacement, Scan->Best);
			WeakThis->bIndexWriteNeeded = true;
		}
		Then(bCurrent);  // a superseding SaveNow or shutdown still has a result to deliver
	};
	const auto Second = [WeakThis, Current, Finish, Scan, SlotName, User](bool bInReadCallback)
	{
		const bool bCurrent = Current();
		if (bCurrent)
		{
			if (Scan->CanDeferBackup(*WeakThis->SlotIndex, SlotName))
			{
				ESavePrivate::NextTick(Finish);
				return;
			}
			WeakThis->SlotIndex->RecentRotations.Remove(SlotName);
		}
		const int32 Copy = 1 - Scan->First;
		const FString File = bCurrent ? WeakThis->GetFileName(SlotName, Copy) : FString();
		if (File.IsEmpty() || !UGameplayStatics::DoesSaveGameExist(File, User))
		{
			// Let the platform release the borrowed buffer before packing a large new save.
			if (bInReadCallback) ESavePrivate::NextTick(Finish);
			else Finish();
			return;
		}
#if WITH_DEV_AUTOMATION_TESTS
		ESavePrivate::NoteSlotRead(SlotName);
#endif
		ESaveFilesPrivate::ReadWithRetry(File, [WeakThis, Current, Finish, Scan, SlotName, Copy](bool bRead, const TArray<uint8>& Bytes)
		{
			if (bRead && Current()) Scan->Inspect(SlotName, Copy, Bytes, WeakThis->SlotIndex->FindSlot(SlotName));
			ESavePrivate::NextTick(Finish);
		});
	};
	const FString FileName = GetFileName(SlotName, Scan->First);
	if (!UGameplayStatics::DoesSaveGameExist(FileName, User))
	{
		Second(false);
		return;
	}
#if WITH_DEV_AUTOMATION_TESTS
	ESavePrivate::NoteSlotRead(SlotName);
#endif
	ESaveFilesPrivate::ReadWithRetry(FileName, [WeakThis, Current, Second, Scan, SlotName](bool bRead, const TArray<uint8>& Bytes)
	{
		if (bRead && Current()) Scan->Inspect(SlotName, Scan->First, Bytes, WeakThis->SlotIndex->FindSlot(SlotName));
		Second(true);
	});
}

void UESaveSubsystem::WithKnownSlot(const FString& SlotName, TFunction<void()> Then)
{
	if (GetListedRevision(SlotName).IsValid() || !DoFilesExist(SlotName))
	{
		Then();
		return;
	}
	const TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	ReadCopies(SlotName, [WeakThis, Owner, SlotName, Then = MoveTemp(Then)](TArray<FESaveCopy>& Copies, bool)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (This && This->SlotIndex.Get() == Owner.Get() && !This->bDeinitialized && !This->GetListedRevision(SlotName).IsValid())
		{
			This->LearnSlot(SlotName, Copies);
		}
		Copies.Reset();
		Then();
	});
}

// Thumbnails

const TArray<uint8>* UESaveSubsystem::FindThumbnail(const FString& SlotName) const
{
	const FESaveSlotInfo& Info = ActiveData->Info;
	return Info.Revision.IsValid() && Info.SlotName == SlotName && Info.Revision == GetListedRevision(SlotName) ? &Info.Thumbnail : nullptr;
}

void UESaveSubsystem::LoadSlotThumbnail(const FString& SlotName, FOnThumbnailLoaded OnDone)
{
	if (!OnDone)
	{
		return;
	}
	const FESaveSlotInfo* Listed = IsIndexUserCurrent() && !IsAboutToBeDeleted(SlotName) ? SlotIndex->FindSlot(SlotName) : nullptr;
	const FEFResult Problem = !IsValidSlotName(SlotName)
		? FEFResult::InvalidArgument(ESavePrivate::Source, FString::Printf(TEXT("'%s' is not a valid slot name"), *SlotName))
		: !Listed ? FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::NotFound, FString::Printf(TEXT("there is no save in slot %s"), *SlotName))
		: FEFResult::Success(ESavePrivate::Source);
	const TArray<uint8>* Known = Problem.IsSuccess() ? FindThumbnail(SlotName) : nullptr;
	if (!Problem.IsSuccess() || !Listed->bHasThumbnail || Known)
	{
		ESavePrivate::NextTick([OnDone = MoveTemp(OnDone), Problem, Image = Known ? *Known : TArray<uint8>()]() { OnDone(Problem, Image); });
		return;
	}

	// One file is enough as long as it holds the save that the list names.
	const TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	ESaveFilesPrivate::ReadWithRetry(GetFileName(SlotName, SlotIndex->NewestCopy.FindRef(SlotName)),
		[WeakThis, Owner, SlotName, Revision = Listed->Revision, OnDone = MoveTemp(OnDone)](bool bRead, const TArray<uint8>& Bytes)
	{
		FESaveSlotInfo Info;
		if (bRead && ESaveFile::UnpackInfo(Bytes, Info) && Info.Revision == Revision)
		{
			OnDone(FEFResult::Success(ESavePrivate::Source), Info.Thumbnail);
			return;
		}
		UESaveSubsystem* This = WeakThis.Get();
		if (!This || !This->IsIndexUserCurrent() || This->SlotIndex.Get() != Owner.Get())
		{
			OnDone(FEFResult::Cancelled(ESavePrivate::Source), TArray<uint8>());
			return;
		}
		// It is damaged, or another save is taking its place. A load would use the newest copy that is whole.
		This->ReadCopies(SlotName, [SlotName, OnDone](TArray<FESaveCopy>& Copies, bool)
		{
			FESaveSlotInfo Found;
			const bool bFound = Copies.ContainsByPredicate([&SlotName, &Found](const FESaveCopy& Copy)
			{
				return ESaveFile::UnpackInfoVerified(Copy.Bytes, Copy.Seal, Found) && (!ESaveFile::CanRead(Found.FileFormat) || Found.SlotName == SlotName);
			});
			Copies.Reset();
			OnDone(bFound ? FEFResult::Success(ESavePrivate::Source) : FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt,
				FString::Printf(TEXT("no copy of %s could be read"), *SlotName)), bFound ? Found.Thumbnail : TArray<uint8>());
		}, /*bReportDamage*/ false);
	});
}

TSharedRef<FESaveSnapshot> UESaveSubsystem::TakeSnapshot(UESaveGameData& Data)
{
	Data.RemoveUnusedBuilds();
	return MakeShared<FESaveSnapshot>(Data);
}

TSharedRef<FESaveSlotWrite> UESaveSubsystem::PrepareWrite(const FString& SlotName, UESaveGameData& Data, FESaveSnapshot& Snapshot, FESavePendingPack& Pack)
{
	const TSharedRef<FESaveSlotWrite> Write = MakeShared<FESaveSlotWrite>();
	const FESaveSlotInfo* Listed = SlotIndex->FindSlot(SlotName);
	Write->SlotName = SlotName;
	Write->Previous = Listed ? TOptional<FESaveSlotInfo>(*Listed) : TOptional<FESaveSlotInfo>();
	Write->PreviousCopy = SlotIndex->NewestCopy.FindRef(SlotName);
	if (const FString* Due = SlotIndex->UploadsDue.Find(SlotName))
	{
		Write->PreviousUpload = *Due;
	}
	Write->Copy = GetCopyToWrite(SlotName);
	Write->bDeferredBackup = !IsProfile(SlotName) && SlotIndex->RecentRotations.Contains(SlotName);

	FESaveSlotInfo& Info = Snapshot.Info;
	Info.SlotName = SlotName;
	if (Info.DisplayName.IsEmpty() && !IsProfile(SlotName))
	{
		Info.DisplayName = Listed && !Listed->DisplayName.IsEmpty() ? Listed->DisplayName : SlotName;
	}
	Info.SaveTimeUtc = FDateTime::UtcNow();
	Info.SchemaVersion = UESaveSettings::Get()->CurrentSchemaVersion;
	Info.FileFormat = ESaveFormat::Slot;
	Info.BuildVersion = FApp::GetBuildVersion();
	Info.SaveSequence = ++SlotIndex->LastSaveSequence;
	Info.Revision = FGuid::NewGuid();
	Info.EarlierRevisions = SlotIndex->GetRevisions(SlotName);
	Info.EarlierRevisions.SetNum(FMath::Min(Info.EarlierRevisions.Num(), ESavePrivate::MaxEarlierRevisions));
	Write->Revision = Info.Revision;

	SlotIndex->RecordSlot(Info, Write->Copy);
	SlotIndex->BeingWritten.Add(SlotName);
	NoteUploadDue(SlotName);

	// Data goes on as this save. What the game has given it since the snapshot is for the next one.
	TMap<FString, FString> Extra = MoveTemp(Data.Info.Extra);
	Data.Info = Info;
	Data.Info.Extra = MoveTemp(Extra);

	FESaveSeal Seal;
	Seal.Format = Info.FileFormat;
	Seal.Sequence = Info.SaveSequence;
	Seal.Revision = Info.Revision;
	Seal.TimeUtc = Info.SaveTimeUtc;
	Pack.Task = ESaveFile::PackForWrite(MoveTemp(Snapshot), Seal, Write->Bytes);
	return Write;
}

void UESaveSubsystem::TakeBackWrite(const FESaveSlotWrite& Write)
{
	const FESaveSlotInfo* Listed = SlotIndex->FindSlot(Write.SlotName);
	if (!Listed || Listed->Revision != Write.Revision)
	{
		return;  // it was saved again meanwhile, or deleted
	}
	if (Write.PreviousUpload.IsSet())
	{
		SlotIndex->UploadsDue.Add(Write.SlotName, *Write.PreviousUpload);
	}
	else
	{
		SlotIndex->UploadsDue.Remove(Write.SlotName);
	}
	if (Write.Previous.IsSet())
	{
		SlotIndex->RecordSlot(*Write.Previous, Write.PreviousCopy);
	}
	else
	{
		SlotIndex->RemoveSlot(Write.SlotName);
	}
}

void UESaveSubsystem::WriteSlot(const FString& SlotName, UESaveGameData& Data, const TSharedRef<FESaveSnapshot>& Snapshot, TFunction<void(const FESaveSlotWrite& Write)> OnDone)
{
	// Capture callbacks can change the platform user before a provisional revision is created.
	if (!IsIndexUserCurrent())
	{
		ESavePrivate::NextTick([OnDone = MoveTemp(OnDone), SlotName, Revision = Data.Info.Revision]()
		{
			FESaveSlotWrite Failed;
			Failed.SlotName = SlotName;
			Failed.Revision = Revision;
			Failed.bProtected = true;
			OnDone(Failed);
		});
		return;
	}
	const TSharedRef<FESavePendingPack> Pack = MakeShared<FESavePendingPack>();
	const TSharedRef<FESaveSlotWrite> Write = PrepareWrite(SlotName, Data, *Snapshot, *Pack);
	SlotIndex->PendingLocalWrites.Add(SlotName);
	if (!Pack->Task.IsValid() || Pack->Task.IsReady())
	{
		StartPreparedWrite(Write, MoveTemp(OnDone));
		return;
	}

	const TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	Pack->Start = [WeakThis, Owner, Write, OnDone = MoveTemp(OnDone)]()
	{
		UESaveSubsystem* Save = WeakThis.Get();
		if (!Save || !Owner.IsValid() || Save->SlotIndex.Get() != Owner.Get()
			|| Save->GetListedRevision(Write->SlotName) != Write->Revision)
		{
			Write->bProtected = true;
			ESavePrivate::NextTick([Write, OnDone]() { OnDone(*Write); });
			return;
		}
		Save->StartPreparedWrite(Write, OnDone);
	};
	PendingPacks.Add(Write->Revision, Pack);
	// Poll only readiness. Blocking paths can remove the same entry and join the worker
	// without pumping game-thread callbacks or giving the ticker a second chance to write.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakThis, Id = Write->Revision](float)
	{
		UESaveSubsystem* Save = WeakThis.Get();
		if (!Save) return false;
		const TSharedPtr<FESavePendingPack> Pending = Save->PendingPacks.FindRef(Id);
		if (!Pending.IsValid()) return false;
		if (!Pending->Task.IsReady()) return true;
		Save->PendingPacks.Remove(Id);
		Pending->Start();
		return false;
	}));
}

void UESaveSubsystem::StartPreparedWrite(const TSharedRef<FESaveSlotWrite>& Write, TFunction<void(const FESaveSlotWrite&)> OnDone)
{
	const FString& SlotName = Write->SlotName;
	const TSharedRef<int32> Remaining = MakeShared<int32>(2);
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	const TFunction<void()> HandleWritten = [WeakThis, Owner, Write, Remaining, OnDone = MoveTemp(OnDone)]()
	{
		if (--*Remaining > 0)
		{
			return;
		}
		UESaveSubsystem* This = WeakThis.Get();
		if (This && !This->bDeinitialized && This->SlotIndex.Get() == Owner.Get() && This->GetListedRevision(Write->SlotName) == Write->Revision)
		{
			This->SlotIndex->PendingLocalWrites.Remove(Write->SlotName);
			This->SlotIndex->BeingWritten.Remove(Write->SlotName);
			This->bIndexWriteNeeded = true;  // the next write of the list is soon enough
			if (!Write->bWritten)
			{
				This->TakeBackWrite(*Write);
				if (This->IsIndexUserCurrent()) This->WriteIndex();
			}
			else if (!IsProfile(Write->SlotName) && Write->Previous.IsSet() && Write->PreviousCopy != Write->Copy)
			{
				This->SlotIndex->RecentRotations.Add(Write->SlotName);
			}
			if (Write->bWritten && !Write->bListed)
			{
				UE_LOG(LogExtendedSave, Warning, TEXT("%s was saved, but the slot list could not be written; menus may show older details of it after a restart."), *Write->SlotName);
			}
		}
		OnDone(*Write);
	};

	// Neither waits for the other to be done, so a game that quits meanwhile still gets both.
	const FString FileName = GetFileName(SlotName, Write->Copy);
	const int32 User = UESaveSettings::Get()->UserIndex;
	SlotWritesDue.Add([WeakThis, Owner, Write, HandleWritten, FileName, User]()
	{
		const auto Send = [WeakThis, Owner, Write, HandleWritten, FileName, User](bool bAllowed)
		{
			UESaveSubsystem* This = WeakThis.Get();
			const bool bCurrent = This && Owner.IsValid() && This->SlotIndex.Get() == Owner.Get()
				&& This->GetListedRevision(Write->SlotName) == Write->Revision;
			if (!bAllowed || !bCurrent || UESaveSettings::Get()->UserIndex != User || !This->HasRotationSource(*Write))
			{
				Write->bProtected = true;
				// A synchronous profile save may follow this takeover before the callbacks arrive.
				if (bCurrent)
				{
					This->SlotIndex->BeingWritten.Remove(Write->SlotName);
					This->TakeBackWrite(*Write);
					This->bIndexWriteNeeded = true;
				}
				ESavePrivate::NextTick(HandleWritten);
				return;
			}
			ESaveFile::Write(FileName, Write->Bytes, [Write, HandleWritten](bool bWritten)
			{
				Write->bWritten = bWritten;
				HandleWritten();
			});
		};

		UESaveSubsystem* This = WeakThis.Get();
		if (!This || This->SlotIndex.Get() != Owner.Get() || UESaveSettings::Get()->UserIndex != User)
		{
			Send(false);
			return;
		}
		This->CheckWriteDestination(Write->SlotName, Write->Copy, Send, Write);
	});
	WriteIndex([Write, HandleWritten](bool bWritten)
	{
		Write->bListed = bWritten;
		HandleWritten();
	});
}

FESaveSlotWrite UESaveSubsystem::WriteSlotNow(const FString& SlotName, UESaveGameData& Data, const TSharedRef<FESaveSnapshot>& Snapshot)
{
	if (!FinishWrites() || !IsIndexUserCurrent())
	{
		FESaveSlotWrite Failed;
		Failed.SlotName = SlotName;
		Failed.bProtected = !IsIndexUserCurrent();
		return Failed;
	}
	if (IsProfile(SlotName) && SlotIndex->BeingWritten.Contains(SlotName))
	{
		RefreshSlotForWrite(SlotName);  // the last write is over, but may have failed: its answer has yet to come
	}
	FESavePendingPack Pack;
	const TSharedRef<FESaveSlotWrite> Write = PrepareWrite(SlotName, Data, *Snapshot, Pack);
	if (Pack.Task.IsValid()) Pack.Task.Wait();
	// Recheck the destination after compression, using the revision from before PrepareWrite.
	if (!ESaveFilesPrivate::CheckLocalFile(GetFileName(SlotName, Write->Copy), IndexUser,
		SlotName, Write->Previous.IsSet() ? &Write->Previous.GetValue() : nullptr) || !HasRotationSource(*Write))
	{
		Write->bProtected = true;
		SlotIndex->BeingWritten.Remove(SlotName);
		TakeBackWrite(*Write);
		return *Write;
	}
	Write->bListed = WriteIndexNow(SlotIndex, UserPrefix);  // first, see SlotWritesDue
	Write->bWritten = ESaveFilesPrivate::Insist([&Write, FileName = GetFileName(SlotName, Write->Copy)]()
	{
		return UGameplayStatics::SaveDataToSlot(*Write->Bytes, FileName, UESaveSettings::Get()->UserIndex);
	});
	SlotIndex->BeingWritten.Remove(SlotName);
	if (!Write->bWritten)
	{
		TakeBackWrite(*Write);
	}
	else
	{
		if (!IsProfile(SlotName) && Write->Previous.IsSet() && Write->PreviousCopy != Write->Copy)
		{
			SlotIndex->RecentRotations.Add(SlotName);
		}
		if (CanSendToSteamNow(SlotName))
		{
			SendToSteamNow(SlotName, *Write->Bytes);
		}
	}
	WriteIndex();
	return *Write;
}

bool UESaveSubsystem::DeleteFiles(const FString& SlotName) const
{
	// Check both before removing either, including deletes replayed after a crash or requested by Steam.
	if (!OwnsLocalFiles(SlotName))
	{
		return false;
	}
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	const int32 Newest = SlotIndex->NewestCopy.FindRef(SlotName);
	for (const int32 Copy : { 1 - Newest, Newest })
	{
		const FString FileName = GetFileName(SlotName, Copy);
		if (UGameplayStatics::DoesSaveGameExist(FileName, UserIndex)
			&& !ESaveFilesPrivate::Insist([&FileName, UserIndex]() { return UGameplayStatics::DeleteGameInSlot(FileName, UserIndex); }))
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("%s could not be deleted: its file %s is still in use."), *SlotName, *FileName);
			return false;  // keep the newest copy when even the backup could not be deleted
		}
	}
	return true;
}

bool UESaveSubsystem::RemoveSlot(const FString& SlotName)
{
	if (!DeleteFiles(SlotName))
	{
		return false;
	}
	SlotIndex->PendingAdoptions.Remove(SlotName);  // the user chose to delete this slot
	SlotIndex->RemoveSlot(SlotName);
	if (ActiveSlotName == SlotName)
	{
		ActiveSlotName.Reset();
	}
	return true;
}

// The list of slots

void UESaveSubsystem::SelectUser(const FString& SteamUserId)
{
	if (SlotIndex && !IsIndexUserCurrent()) return;
	if (SlotIndex)
	{
		if (CanSaveProfile() && !SaveProfileNow().IsSuccess())
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("Cannot change the save user until the current profile has been written."));
			return;
		}
		if (!FinishWrites())
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("Cannot change the save user while a previous save is still pending."));
			return;
		}
		if (bIndexWriteNeeded && !WriteIndexNow(SlotIndex, UserPrefix))
		{
			return;  // the next write would be about another list
		}
	}

	CloudSaves.Reset();
	UserPrefix = InstancePrefix;
	LoadIndex();
	UESaveIndex* Shared = SlotIndex;

	// Without Steam, go on with the saves of whoever played last.
	const FString User = SteamUserId.IsEmpty() ? Shared->LastSteamUser : SteamUserId;
	UserPrefix = MakeUserPrefix(User);
	if (UserPrefix == InstancePrefix)
	{
		LoadProfile();
		return;
	}

	LoadIndex();
	bool bUpdateShared = Shared->LastSteamUser != User;
	Shared->LastSteamUser = User;
	if (Shared->AdoptedBy.IsEmpty() && Shared->Slots.Num() > 0)
	{
		// Persist the work in this user's index before claiming the shared saves. A crash after
		// the claim must not strand untouched slots or offer them to another Steam account.
		SlotIndex->PendingAdoptions.Reset();
		for (const FESaveSlotInfo& Info : Shared->Slots)
		{
			if (!SlotIndex->FindSlot(Info.SlotName) && !SlotIndex->DeletesDue.Contains(Info.SlotName)
				&& !Shared->DeletesDue.Contains(Info.SlotName) && Info.Revision.IsValid())
			{
				SlotIndex->PendingAdoptions.Add(Info.SlotName, Info.Revision);
			}
		}
		if (SlotIndex->PendingAdoptions.Num() > 0 && !WriteIndexNow(SlotIndex, UserPrefix))
		{
			LoadProfile();
			return;
		}
		Shared->AdoptedBy = User;
		bUpdateShared = true;
	}
	const bool bOwnerRecorded = !bUpdateShared || WriteIndexNow(Shared, InstancePrefix);
	if (bOwnerRecorded && Shared->AdoptedBy.Equals(User, ESearchCase::CaseSensitive) && SlotIndex->PendingAdoptions.Num() > 0)
	{
		AdoptSlots(*Shared);
	}
	LoadProfile();
}

void UESaveSubsystem::LoadIndex()
{
	IndexUser = UESaveSettings::Get()->UserIndex;
	SlotIndex = ReadIndex(UserPrefix);
	if (!SlotIndex)
	{
		SlotIndex = NewObject<UESaveIndex>(this);
		RebuildIndex();
	}

	// The game crashed while it deleted these, or another program held a file.
	for (const TPair<FString, FESaveDeletedSlot>& Deleted : SlotIndex->DeletesDue)
	{
		if (!IsValidSlotName(Deleted.Key) || !DoFilesExist(Deleted.Key))
		{
			continue;
		}
		// The list may still name the deleted save after the slot has been reused. Never remove a new
		// revision, or a copy whose revision we could not verify, on the authority of a stale list.
		const TArray<FESaveCopy> Copies = ReadCopiesNow(Deleted.Key);
		const int32 UserIndex = UESaveSettings::Get()->UserIndex;
		const int32 Existing = static_cast<int32>(UGameplayStatics::DoesSaveGameExist(GetFileName(Deleted.Key, 0), UserIndex))
			+ static_cast<int32>(UGameplayStatics::DoesSaveGameExist(GetFileName(Deleted.Key, 1), UserIndex));
		if (LearnSlot(Deleted.Key, Copies) && Copies.Num() == Existing
			&& !Copies.ContainsByPredicate([&Deleted](const FESaveCopy& Copy) { return !Deleted.Value.Revisions.Contains(Copy.Seal.Revision); }))
		{
			DeleteFiles(Deleted.Key);
		}
		bIndexWriteNeeded = true;
	}

	// Slots deleted outside the game (or never finished) leave the list.
	SlotIndex->Slots.RemoveAll([this](const FESaveSlotInfo& Info) { return !DoFilesExist(Info.SlotName); });

	// The game crashed during these saves. When the first one of a slot was cut short, there is no such slot.
	for (const FString& SlotName : SlotIndex->BeingWritten)
	{
		if (IsOwnSlotName(SlotName) && !LearnSlot(SlotName, ReadCopiesNow(SlotName)))
		{
			SlotIndex->RemoveSlot(SlotName);
		}
		bIndexWriteNeeded = true;  // so that this is looked up only once
	}
	SlotIndex->BeingWritten.Reset();
}

void UESaveSubsystem::AdoptSlots(const UESaveIndex& Shared)
{
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	int32 NumAdopted = 0;
	for (auto Pending = SlotIndex->PendingAdoptions.CreateIterator(); Pending; ++Pending)
	{
		const FString& Slot = Pending.Key();
		const FESaveSlotInfo* Source = Shared.FindSlot(Slot);
		if (!Source || !IsOwnSlotName(Slot) || Source->Revision != Pending.Value() || Shared.DeletesDue.Contains(Slot)
			|| SlotIndex->DeletesDue.Contains(Slot))
		{
			Pending.RemoveCurrent();
			continue;
		}
		if (DoFilesExist(Slot) && LearnSlot(Slot, ReadCopiesNow(Slot)))
		{
			// The player already saved here, or the copy finished before the index was written.
			Pending.RemoveCurrent();
			continue;
		}

		// A stale entry alone is not evidence that the transfer completed.
		SlotIndex->RemoveSlot(Slot);
		const int32 Newest = Shared.NewestCopy.FindRef(Slot);
		for (const int32 Copy : { Newest, 1 - Newest })
		{
			const FString FileName = GetCopyFileName(Slot, Copy);
			const FString Destination = UserPrefix + FileName;
			const bool bRequired = Copy == Newest;
			TArray<uint8> Bytes;
			if (!bRequired && !UGameplayStatics::DoesSaveGameExist(InstancePrefix + FileName, UserIndex))
			{
				continue;
			}
			FESaveSlotInfo Copied;
			FESaveSeal Verified;
			bool bReady = UGameplayStatics::LoadDataFromSlot(Bytes, InstancePrefix + FileName, UserIndex)
				&& ESaveFile::UnpackInfo(Bytes, Copied, Verified) && (!bRequired || Copied.Revision == Pending.Value())
				&& (!ESaveFile::CanRead(Copied.FileFormat) || (Copied.SlotName == Slot && ESaveFile::ValidateBodyVerified(Bytes, Verified)));
			if (bReady && UGameplayStatics::DoesSaveGameExist(Destination, UserIndex))
			{
				// Only finish a partial write of this exact source. Never replace unrelated user bytes.
				TArray<uint8> Partial;
				bReady = UGameplayStatics::LoadDataFromSlot(Partial, Destination, UserIndex) && (ESaveFile::IsBlank(Partial)
					|| (Partial.Num() <= Bytes.Num() && FMemory::Memcmp(Partial.GetData(), Bytes.GetData(), Partial.Num()) == 0));
			}
			if (!bReady || !ESaveFilesPrivate::Insist([&]()
			{
				TArray<uint8> Check;
				return UGameplayStatics::SaveDataToSlot(Bytes, Destination, UserIndex)
					&& UGameplayStatics::LoadDataFromSlot(Check, Destination, UserIndex) && Check == Bytes;
			}))
			{
				UE_LOG(LogExtendedSave, Warning, TEXT("Could not copy %s to the Steam user. The original file was kept."), *FileName);
				break;  // never present an older backup as a successful transfer of the latest progress
			}
			if (bRequired)
			{
				Copied.SlotName = Slot;
				SlotIndex->RecordSlot(Copied, Copy);
				++NumAdopted;
			}
		}
		if (SlotIndex->FindSlot(Slot))
		{
			Pending.RemoveCurrent();
		}
	}
	SlotIndex->LastSaveSequence = FMath::Max(SlotIndex->LastSaveSequence, Shared.LastSaveSequence);
	WriteIndexNow(SlotIndex, UserPrefix);
	UE_LOG(LogExtendedSave, Log, TEXT("Copied %d shared slot(s) to this Steam user. %d still pending."), NumAdopted, SlotIndex->PendingAdoptions.Num());
}

UESaveIndex* UESaveSubsystem::ReadIndex(const FString& Prefix)
{
	const UESaveSettings* Settings = UESaveSettings::Get();
	UESaveIndex* Newest = nullptr;
	for (int32 Copy = 0; Copy < 2; ++Copy)
	{
		const FString FileName = Prefix + GetCopyFileName(Settings->IndexSlotName, Copy);
		if (!UGameplayStatics::DoesSaveGameExist(FileName, Settings->UserIndex))
		{
			continue;
		}

		// Unreal's reader must not see anything else: it takes the first bytes for the length of a name.
		TArray<uint8> Bytes;
		FESaveSeal Seal;
		const bool bWhole = UGameplayStatics::LoadDataFromSlot(Bytes, FileName, Settings->UserIndex)
			&& ESaveFile::Check(Bytes, Seal) && Seal.Format == ESaveFormat::List && !Seal.bDeleted
			&& !Seal.Revision.IsValid() && FMemory::Memcmp(Bytes.GetData(), "GVAS", 4) == 0;
		UESaveIndex* Index = bWhole ? Cast<UESaveIndex>(UGameplayStatics::LoadGameFromMemory(Bytes)) : nullptr;
		if (!Index || Index->WriteCount != Seal.Sequence || Index->LastSaveSequence < 0 || Index->LastSaveSequence == MAX_int64
			|| Index->Slots.ContainsByPredicate([Index](const FESaveSlotInfo& Info)
			{
				const int32 CopyNumber = Index->NewestCopy.FindRef(Info.SlotName);
				return !IsOwnSlotName(Info.SlotName) || (CopyNumber != 0 && CopyNumber != 1);
			}))
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("The slot list %s could not be read; its other copy or the slots themselves are used."), *FileName);
		}
		else if (!Newest || Index->WriteCount > Newest->WriteCount)
		{
			Newest = Index;
			NewestIndexCopies.Add(Prefix, Copy);
		}
	}
	if (Newest)
	{
		// Before 0.4 the list held the images too. Its next write is without them.
		for (FESaveSlotInfo& Info : Newest->Slots)
		{
			Info.LeaveOutThumbnail();
		}
	}
	return Newest;
}

void UESaveSubsystem::RebuildIndex()
{
	const UESaveSettings* Settings = UESaveSettings::Get();
	ISaveGameSystem* SaveSystem = IPlatformFeaturesModule::Get().GetSaveGameSystem();
	TArray<FString> FileNames;
	if (!SaveSystem || !SaveSystem->GetSaveGameNames(FileNames, Settings->UserIndex))
	{
		return;  // the platform cannot name its files: slots are listed again as they are saved
	}

	TSet<FString> SlotNames;
	for (const FString& FileName : FileNames)
	{
		if (!UserPrefix.IsEmpty() && !FileName.StartsWith(UserPrefix))
		{
			continue;
		}
		FString SlotName = FileName.RightChop(UserPrefix.Len());
		SlotName.RemoveFromEnd(ESavePrivate::BackupSuffix);
		if (IsOwnSlotName(SlotName))
		{
			SlotNames.Add(SlotName);
		}
	}
	// A first save has no backup yet. Without either list there need not be a profile
	// or a filename prefix either. Only a sealed slot with a matching name is learned.
	for (const FString& SlotName : SlotNames)
	{
		LearnSlot(SlotName, ReadCopiesNow(SlotName));
	}
	if (SlotIndex->Slots.Num() > 0)
	{
		UE_LOG(LogExtendedSave, Log, TEXT("The slot list was put together again from the files of %d slot(s)."), SlotIndex->Slots.Num());
		WriteIndexNow(SlotIndex, UserPrefix);
	}
}

bool UESaveSubsystem::SealIndex(UESaveIndex* Index, TArray<uint8>& OutBytes)
{
	++Index->WriteCount;
	if (!UGameplayStatics::SaveGameToMemory(Index, OutBytes))
	{
		return false;
	}
	FESaveSeal Seal;
	Seal.Format = ESaveFormat::List;
	Seal.Sequence = Index->WriteCount;
	Seal.TimeUtc = FDateTime::UtcNow();
	ESaveFile::Seal(OutBytes, Seal);
	return true;
}

void UESaveSubsystem::WriteIndex(TFunction<void(bool bWritten)> OnDone)
{
	if (OnDone)
	{
		NextIndexWriteCallbacks.Add(MoveTemp(OnDone));
	}
	bIndexWriteNeeded = true;
	if (!bIndexWriteRunning)
	{
		StartIndexWrite();
	}
}

void UESaveSubsystem::StartIndexWrite()
{
	// Leave bIndexWriteNeeded set until a destination has been checked. A blocking save,
	// account switch or shutdown can take over while the platform is reading the file.
	bIndexWriteRunning = true;
	if (!IsIndexUserCurrent())
	{
		WriteCheckedIndex(INDEX_NONE);
		return;
	}
	const UESaveSettings* Settings = UESaveSettings::Get();
	const int32 First = 1 - NewestIndexCopies.FindRef(UserPrefix);
	const FString Name = Settings->IndexSlotName;
	const FString Other = GetFileName(Name, 1 - First);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	const TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const auto Ready = [WeakThis, Owner, Name, User = Settings->UserIndex, Sequence = SlotIndex->WriteCount, bAfterShutdown = bDeinitialized](int32 Copy)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This || This->bDeinitialized != bAfterShutdown)
		{
			return;
		}
		if (UESaveSettings::Get()->UserIndex != User || UESaveSettings::Get()->IndexSlotName != Name)
		{
			This->WriteCheckedIndex(INDEX_NONE);  // never retarget a pending write to new settings
			return;
		}
		if (!Owner.IsValid() || This->SlotIndex.Get() != Owner.Get() || This->SlotIndex->WriteCount != Sequence)
		{
			This->FinishIndexWrite(false);  // a newer list or a different destination needs its own check
			return;
		}
		This->WriteCheckedIndex(Copy);
	};
	ESaveFilesPrivate::CheckIndexFile(GetFileName(Name, First), [First, Other, Ready](bool bReplace)
	{
		if (bReplace)
		{
			Ready(First);
			return;
		}
		// Something else has that name, or another program holds the file. The list goes on in the other one alone.
		ESaveFilesPrivate::CheckIndexFile(Other, [First, Ready](bool bReplaceOther)
		{
			Ready(bReplaceOther ? 1 - First : INDEX_NONE);
		});
	});
}

void UESaveSubsystem::WriteCheckedIndex(int32 First)
{
	bIndexWriteNeeded = false;
	IndexWriteCallbacks.Append(MoveTemp(NextIndexWriteCallbacks));
	NextIndexWriteCallbacks.Reset();

	const TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const auto Finish = [WeakThis, bAfterShutdown = bDeinitialized](bool bWritten)
	{
		// Deinitialize drains the earlier requests. A late answer must not complete a new shutdown save.
		UESaveSubsystem* This = WeakThis.Get();
		if (This && This->bDeinitialized == bAfterShutdown)
		{
			This->FinishIndexWrite(bWritten);
		}
	};
	const TSharedRef<TArray<uint8>> Bytes = MakeShared<TArray<uint8>>();
	if (First == INDEX_NONE || !SealIndex(SlotIndex, *Bytes))
	{
		ESavePrivate::NextTick([Finish]() { Finish(false); });
		StartSlotWrites();
		return;
	}

	const UESaveSettings* Settings = UESaveSettings::Get();
	const FString Name = Settings->IndexSlotName;
	const FString Mirror = GetFileName(Name, 1 - First);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	const auto Current = [WeakThis, Owner, Name, Sequence = SlotIndex->WriteCount, UserIndex = Settings->UserIndex]()
	{
		const UESaveSubsystem* Save = WeakThis.Get();
		return Save && !Save->bDeinitialized && !Save->bEnding && Owner.IsValid() && Save->SlotIndex.Get() == Owner.Get()
			&& Save->SlotIndex->WriteCount == Sequence && UESaveSettings::Get()->UserIndex == UserIndex && UESaveSettings::Get()->IndexSlotName == Name;
	};
	// bListed: one complete copy is already on disk.
	const auto WriteMirror = [WeakThis, Finish, Current, First, Mirror, Bytes](bool bListed)
	{
		ESaveFilesPrivate::CheckIndexFile(Mirror, [WeakThis, Finish, Current, First, Mirror, Bytes, bListed](bool bReplace)
		{
			// A blocking save can supersede the list during either platform callback.
			if (!bReplace || !Current())
			{
				Finish(bListed);
				return;
			}
			ESaveFile::Write(Mirror, Bytes, [WeakThis, Finish, Current, First, bListed](bool bWritten)
			{
				if (bWritten && !bListed && Current())
				{
					WeakThis->NewestIndexCopies.Add(WeakThis->UserPrefix, 1 - First);
				}
				Finish(bListed || bWritten);
			});
		});
	};
	const FString FirstFile = GetFileName(Name, First);
	ESaveFile::Write(FirstFile, Bytes, [WeakThis, Finish, Current, WriteMirror, First, FirstFile](bool bWritten)
	{
		if (!Current())
		{
			Finish(bWritten);
			return;
		}
		if (bWritten)
		{
			WeakThis->NewestIndexCopies.Add(WeakThis->UserPrefix, First);
			WriteMirror(true);
			return;
		}
		if (!UGameplayStatics::DoesSaveGameExist(FirstFile, UESaveSettings::Get()->UserIndex))
		{
			WriteMirror(false);
			return;
		}
		// See WriteIndexNow.
		ESaveFile::Read(FirstFile, [Finish, Current, WriteMirror](bool bRead, const TArray<uint8>& Left)
		{
			if (Current() && ESaveFilesPrivate::WasRefused(bRead, Left))
			{
				WriteMirror(false);
				return;
			}
			Finish(false);
		});
	});
	StartSlotWrites();
}

void UESaveSubsystem::StartSlotWrites()
{
	const TArray<TFunction<void()>> Due = MoveTemp(SlotWritesDue);
	SlotWritesDue.Reset();
	for (const TFunction<void()>& Start : Due)
	{
		Start();
	}
}

bool UESaveSubsystem::FinishWrites()
{
	// A worker only packs its owned snapshot. It never waits for a game-thread continuation.
	const auto Packs = MoveTemp(PendingPacks);
	PendingPacks.Reset();
	for (const auto& Pair : Packs)
	{
		Pair.Value->Task.Wait();
		Pair.Value->Start();
	}
	if (SlotWritesDue.Num() > 0 && !IsIndexUserCurrent())
	{
		// Let the pending operations report their own cancellation without writing this list for another user.
		StartSlotWrites();
	}
	else if (SlotWritesDue.Num() > 0)
	{
		WriteIndexNow(SlotIndex, UserPrefix);  // which they are waiting for
	}
	// The game thread cannot wait for its own read callbacks. Claim each once before waiting on I/O.
	const auto Checks = MoveTemp(PendingFileChecks);
	PendingFileChecks.Reset();
	for (const auto& Pair : Checks)
	{
		Pair.Value();
	}
	return PendingPacks.Num() == 0 && SlotWritesDue.Num() == 0 && PendingFileChecks.Num() == 0 && ESaveFile::WaitForWrites();
}

void UESaveSubsystem::FinishIndexWrite(bool bWritten)
{
	bIndexWriteRunning = false;
	const TArray<TFunction<void(bool)>> Callbacks = MoveTemp(IndexWriteCallbacks);
	IndexWriteCallbacks.Reset();
	if (bIndexWriteNeeded)
	{
		StartIndexWrite();
	}
	for (const TFunction<void(bool)>& Callback : Callbacks)
	{
		Callback(bWritten);
	}
}

bool UESaveSubsystem::WriteIndexNow(UESaveIndex* Index, const FString& Prefix)
{
	if (!IsIndexUserCurrent()) return false;
	if (!ESaveFile::WaitForWrites())  // an older write must not land on top of this one
	{
		return false;
	}
	TArray<uint8> Bytes;
	bool bWritten = false;
	if (SealIndex(Index, Bytes))
	{
		// The older file first, so that the newer one is whole until then. When something else has that name, or another
		// program holds the file, the list goes on in the newer one alone. Otherwise it would get old, and a new slot would
		// be missing after a restart.
		const int32 Older = 1 - NewestIndexCopies.FindRef(Prefix);
		ESaveFilesPrivate::Insist([this, &Prefix, &Bytes, &bWritten, Older, User = UESaveSettings::Get()->UserIndex]()
		{
			for (const int32 Copy : { Older, 1 - Older })
			{
				const FString FileName = Prefix + GetCopyFileName(UESaveSettings::Get()->IndexSlotName, Copy);
				if (!ESaveFilesPrivate::CanReplaceIndexNow(FileName, User))
				{
					continue;
				}
				if (UGameplayStatics::SaveDataToSlot(Bytes, FileName, User))
				{
					if (!bWritten)
					{
						NewestIndexCopies.Add(Prefix, Copy);
					}
					bWritten = true;
				}
				else if (!ESaveFilesPrivate::WasRefusedNow(FileName, User))
				{
					return true;  // the disk is full, and the other file is the last good list
				}
			}
			return bWritten;
		});
	}
	if (!bWritten)
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("The slot list could not be saved. Its previous copy was left intact."));
	}
	if (Index == SlotIndex)
	{
		bIndexWriteNeeded = !bWritten || NextIndexWriteCallbacks.Num() > 0;
		StartSlotWrites();
	}
	return bWritten;
}

void UESaveSubsystem::UpdateSharedIndex(TFunctionRef<void(UESaveIndex&)> Change)
{
	if (UserPrefix == InstancePrefix)
	{
		Change(*SlotIndex);
		WriteIndex();
		return;
	}
	UESaveIndex* Shared = ReadIndex(InstancePrefix);
	if (!Shared)
	{
		Shared = NewObject<UESaveIndex>(this);
	}
	Change(*Shared);
	WriteIndexNow(Shared, InstancePrefix);
}

void UESaveSubsystem::NotifySlotsChanged(const FString& SlotName)
{
	OnSlotsChanged.Broadcast();
	Broadcast(ESaveMessages::SlotsChanged, SlotName, true, false);
}
