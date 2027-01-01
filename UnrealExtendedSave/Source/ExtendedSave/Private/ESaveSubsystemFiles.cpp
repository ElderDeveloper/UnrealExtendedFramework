// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveSubsystem.h"

#include "ESaveInternal.h"
#include "ESaveSettings.h"
#include "ExtendedSaveModule.h"
#include "HAL/PlatformProcess.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "PlatformFeatures.h"
#include "SaveGameSystem.h"

/**
 * The save subsystem's files: the two copies of each slot, and the list of slots.
 */

#if WITH_DEV_AUTOMATION_TESTS
namespace ESavePrivate
{
	bool bTestSavesUsed = false;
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

	/** Adds the copy when it is whole, keeping the newest first. */
	bool AddCopy(const int32 Copy, const TArray<uint8>& Bytes, TArray<FESaveCopy>& InOutCopies)
	{
		FESaveCopy Whole;
		if (!ESaveFile::Check(Bytes, Whole.Seal) || Whole.Seal.bDeleted
			|| (Whole.Seal.Format == ESaveFormat::List && !Whole.Seal.Revision.IsValid()))
		{
			return false;
		}
		Whole.Copy = Copy;
		Whole.Bytes = Bytes;
		const bool bNewer = InOutCopies.Num() > 0 && Whole.Seal.Sequence > InOutCopies[0].Seal.Sequence;
		InOutCopies.Insert(MoveTemp(Whole), bNewer ? 0 : InOutCopies.Num());
		return true;
	}
}

// Files

bool UESaveSubsystem::DoFilesExist(const FString& SlotName) const
{
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	return UGameplayStatics::DoesSaveGameExist(GetFileName(SlotName, 0), UserIndex)
		|| UGameplayStatics::DoesSaveGameExist(GetFileName(SlotName, 1), UserIndex);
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

void UESaveSubsystem::ReadCopies(const FString& SlotName, TFunction<void(TArray<FESaveCopy>& Copies, bool bLostCopy)> OnDone)
{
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
		ESaveFile::Read(GetFileName(SlotName, Copy), [WeakThis, Owner, Reads, SlotName, Listed = GetListedRevision(SlotName), Copy, OnDone](const TArray<uint8>& Bytes)
		{
			if (!ESaveFilesPrivate::AddCopy(Copy, Bytes, Reads->Copies))
			{
				Reads->LostCopies.Add(Copy);
			}
			if (--Reads->Remaining > 0)
			{
				return;
			}
			UESaveSubsystem* This = WeakThis.Get();
			if (!This || This->SlotIndex.Get() != Owner.Get())
			{
				Reads->Copies.Reset();
				OnDone(Reads->Copies, true);
				return;
			}
			if (This->GetListedRevision(SlotName) != Listed)
			{
				// Save Now has written the slot meanwhile, so these are older, or a part of each.
				This->ReadCopies(SlotName, OnDone);
				return;
			}
			for (const int32 Lost : Reads->LostCopies)
			{
				UE_LOG(LogExtendedSave, Warning, TEXT("Copy %d of %s could not be read: it is damaged, cut short or not a save."), Lost, *SlotName);
			}
			OnDone(Reads->Copies, Reads->LostCopies.Num() > 0);
		});
	}
}

TArray<FESaveCopy> UESaveSubsystem::ReadCopiesNow(const FString& SlotName) const
{
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	TArray<FESaveCopy> Copies;
	for (int32 Copy = 0; Copy < 2; ++Copy)
	{
		const FString FileName = GetFileName(SlotName, Copy);
		TArray<uint8> Bytes;
		if (UGameplayStatics::DoesSaveGameExist(FileName, UserIndex) && UGameplayStatics::LoadDataFromSlot(Bytes, FileName, UserIndex))
		{
			ESaveFilesPrivate::AddCopy(Copy, Bytes, Copies);
		}
	}
	return Copies;
}

bool UESaveSubsystem::LearnSlot(const FString& SlotName, const TArray<FESaveCopy>& Copies)
{
	for (const FESaveCopy& Copy : Copies)
	{
		FESaveSlotInfo Info;
		if (ESaveFile::UnpackInfo(Copy.Bytes, Info))
		{
			if (Info.SlotName != SlotName)  // ignores case: the save knows the name as the game wrote it
			{
				Info.SlotName = SlotName;
			}
			SlotIndex->RecordSlot(Info, Copy.Copy);
			return true;
		}
	}
	return false;
}

void UESaveSubsystem::WithKnownSlot(const FString& SlotName, TFunction<void()> Then)
{
	if (GetListedRevision(SlotName).IsValid() || !DoFilesExist(SlotName))
	{
		Then();
		return;
	}

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	ReadCopies(SlotName, [WeakThis, Owner, SlotName, Then = MoveTemp(Then)](TArray<FESaveCopy>& Copies, bool)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (This && This->SlotIndex.Get() == Owner.Get() && !This->GetListedRevision(SlotName).IsValid())
		{
			This->LearnSlot(SlotName, Copies);
		}
		Then();
	});
}

TSharedRef<FESaveSlotWrite> UESaveSubsystem::PrepareWrite(const FString& SlotName, UESaveGameData& Data)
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

	FESaveSlotInfo& Info = Data.Info;
	Info.SlotName = SlotName;
	Info.SaveTimeUtc = FDateTime::UtcNow();
	Info.SchemaVersion = UESaveSettings::Get()->CurrentSchemaVersion;
	Info.FileFormat = ESaveFormat::Slot;
	Info.BuildVersion = FApp::GetBuildVersion();
	Info.SaveSequence = ++SlotIndex->LastSaveSequence;
	Info.Revision = FGuid::NewGuid();
	Info.EarlierRevisions = SlotIndex->GetRevisions(SlotName);
	Info.EarlierRevisions.SetNum(FMath::Min(Info.EarlierRevisions.Num(), ESavePrivate::MaxEarlierRevisions));
	Write->Revision = Info.Revision;

	Data.RemoveUnusedBuilds();
	*Write->Bytes = ESaveFile::Pack(Data);
	FESaveSeal Seal;
	Seal.Format = Info.FileFormat;
	Seal.Sequence = Info.SaveSequence;
	Seal.Revision = Info.Revision;
	Seal.TimeUtc = Info.SaveTimeUtc;
	ESaveFile::Seal(*Write->Bytes, Seal);

	SlotIndex->RecordSlot(Info, Write->Copy);
	SlotIndex->BeingWritten.Add(SlotName);
	NoteUploadDue(SlotName);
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

void UESaveSubsystem::WriteSlot(const FString& SlotName, UESaveGameData& Data, TFunction<void(const FESaveSlotWrite& Write)> OnDone)
{
	const TSharedRef<FESaveSlotWrite> Write = PrepareWrite(SlotName, Data);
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
		if (This && This->SlotIndex.Get() == Owner.Get() && This->GetListedRevision(Write->SlotName) == Write->Revision)
		{
			This->SlotIndex->BeingWritten.Remove(Write->SlotName);
			This->bIndexWriteNeeded = true;  // the next write of the list is soon enough
			if (!Write->bWritten)
			{
				This->TakeBackWrite(*Write);
				This->WriteIndex();
			}
			else if (!Write->bListed)
			{
				UE_LOG(LogExtendedSave, Warning, TEXT("%s was saved, but the slot list could not be written; menus may show older details of it after a restart."), *Write->SlotName);
			}
		}
		OnDone(*Write);
	};

	// Neither waits for the other to be done, so a game that quits meanwhile still gets both.
	SlotWritesDue.Add([Write, HandleWritten, FileName = GetFileName(SlotName, Write->Copy)]()
	{
		ESaveFile::Write(FileName, Write->Bytes, [Write, HandleWritten](bool bWritten)
		{
			Write->bWritten = bWritten;
			HandleWritten();
		});
	});
	WriteIndex([Write, HandleWritten](bool bWritten)
	{
		Write->bListed = bWritten;
		HandleWritten();
	});
}

FESaveSlotWrite UESaveSubsystem::WriteSlotNow(const FString& SlotName, UESaveGameData& Data)
{
	if (!FinishWrites())
	{
		FESaveSlotWrite Failed;
		Failed.SlotName = SlotName;
		return Failed;
	}
	const TSharedRef<FESaveSlotWrite> Write = PrepareWrite(SlotName, Data);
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
	else if (CanSendToSteamNow(SlotName))
	{
		SendToSteamNow(SlotName, *Write->Bytes);
	}
	WriteIndex();
	return *Write;
}

bool UESaveSubsystem::DeleteFiles(const FString& SlotName) const
{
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
	if (SlotIndex)
	{
		SaveProfileNow();
		if (!FinishWrites())
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("Cannot change the save user while a previous save is still pending."));
			return;
		}
		if (bIndexWriteNeeded)
		{
			WriteIndexNow(SlotIndex, UserPrefix);  // the next write is about another list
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
		// Saves from before Steam saves were turned on go to the first user who plays.
		AdoptSlots(*Shared);
		Shared->AdoptedBy = User;
		bUpdateShared = true;
	}
	if (bUpdateShared)
	{
		WriteIndexNow(Shared, InstancePrefix);
	}
	LoadProfile();
}

void UESaveSubsystem::LoadIndex()
{
	bool bLost = false;
	SlotIndex = ReadIndex(UserPrefix, bLost);
	if (!SlotIndex)
	{
		SlotIndex = NewObject<UESaveIndex>(this);
		RebuildIndex(bLost);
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
	for (const FESaveSlotInfo& Info : Shared.Slots)
	{
		if (SlotIndex->FindSlot(Info.SlotName) || SlotIndex->DeletesDue.Contains(Info.SlotName))
		{
			continue;
		}
		if (DoFilesExist(Info.SlotName))
		{
			// A crash may have left the user's own files out of the list. Never replace those.
			LearnSlot(Info.SlotName, ReadCopiesNow(Info.SlotName));
			continue;
		}
		const int32 Newest = Shared.NewestCopy.FindRef(Info.SlotName);
		for (const int32 Copy : { Newest, 1 - Newest })
		{
			const FString FileName = GetCopyFileName(Info.SlotName, Copy);
			TArray<uint8> Bytes;
			if (!UGameplayStatics::DoesSaveGameExist(InstancePrefix + FileName, UserIndex))
			{
				continue;
			}
			FESaveSlotInfo Copied;
			if (!UGameplayStatics::LoadDataFromSlot(Bytes, InstancePrefix + FileName, UserIndex)
				|| !ESaveFile::UnpackInfo(Bytes, Copied)
				|| !ESaveFilesPrivate::Insist([&]() { return UGameplayStatics::SaveDataToSlot(Bytes, UserPrefix + FileName, UserIndex); }))
			{
				UE_LOG(LogExtendedSave, Warning, TEXT("Could not copy %s to the Steam user. The original file was kept."), *FileName);
			}
		}
		if (LearnSlot(Info.SlotName, ReadCopiesNow(Info.SlotName)))
		{
			++NumAdopted;
		}
	}
	SlotIndex->LastSaveSequence = FMath::Max(SlotIndex->LastSaveSequence, Shared.LastSaveSequence);
	WriteIndexNow(SlotIndex, UserPrefix);
	UE_LOG(LogExtendedSave, Log, TEXT("%d slot(s) saved before Steam saves were on now belong to this Steam user."), NumAdopted);
}

UESaveIndex* UESaveSubsystem::ReadIndex(const FString& Prefix, bool& bOutLost)
{
	const UESaveSettings* Settings = UESaveSettings::Get();
	UESaveIndex* Newest = nullptr;
	bool bFound = false;
	for (int32 Copy = 0; Copy < 2; ++Copy)
	{
		const FString FileName = Prefix + GetCopyFileName(Settings->IndexSlotName, Copy);
		if (!UGameplayStatics::DoesSaveGameExist(FileName, Settings->UserIndex))
		{
			continue;
		}

		bFound = true;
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
	bOutLost = bFound && !Newest;
	return Newest;
}

void UESaveSubsystem::RebuildIndex(bool bLost)
{
	const UESaveSettings* Settings = UESaveSettings::Get();
	ISaveGameSystem* SaveSystem = IPlatformFeaturesModule::Get().GetSaveGameSystem();
	TArray<FString> FileNames;
	if (!SaveSystem || !SaveSystem->GetSaveGameNames(FileNames, Settings->UserIndex))
	{
		return;  // the platform cannot name its files: slots are listed again as they are saved
	}

	TSet<FString> SlotNames;
	bool bOurs = bLost;
	for (const FString& FileName : FileNames)
	{
		if (!UserPrefix.IsEmpty() && !FileName.StartsWith(UserPrefix))
		{
			continue;
		}
		FString SlotName = FileName.RightChop(UserPrefix.Len());
		const bool bBackup = SlotName.RemoveFromEnd(ESavePrivate::BackupSuffix);
		if (IsOwnSlotName(SlotName))
		{
			SlotNames.Add(SlotName);
			bOurs |= bBackup || !UserPrefix.IsEmpty() || IsProfile(SlotName);
		}
	}
	// A game that saves in its own way has files here too, maybe many and large. Without a sign that
	// this plugin wrote any of them, none is read.
	if (!bOurs)
	{
		return;
	}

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
	bIndexWriteNeeded = false;
	bIndexWriteRunning = true;
	IndexWriteCallbacks.Append(MoveTemp(NextIndexWriteCallbacks));
	NextIndexWriteCallbacks.Reset();

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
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
	if (!SealIndex(SlotIndex, *Bytes))
	{
		ESavePrivate::NextTick([Finish]() { Finish(false); });
		StartSlotWrites();
		return;
	}

	// Leave the last good list alone if the first write fails (for example on a full disk).
	const UESaveSettings* Settings = UESaveSettings::Get();
	const int32 First = 1 - NewestIndexCopies.FindRef(UserPrefix);
	const FString Mirror = UserPrefix + GetCopyFileName(Settings->IndexSlotName, 1 - First);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	ESaveFile::Write(UserPrefix + GetCopyFileName(Settings->IndexSlotName, First), Bytes,
		[WeakThis, Finish, Owner, First, Mirror, Bytes, Sequence = SlotIndex->WriteCount, UserIndex = Settings->UserIndex](bool bWritten)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This)
		{
			return;
		}
		// A blocking write can finish on the game thread before this callback. Never mirror a superseded list.
		if (!bWritten || This->bDeinitialized || This->bEnding || !Owner.IsValid() || This->SlotIndex.Get() != Owner.Get()
			|| This->SlotIndex->WriteCount != Sequence || UESaveSettings::Get()->UserIndex != UserIndex)
		{
			Finish(bWritten);
			return;
		}
		This->NewestIndexCopies.Add(This->UserPrefix, First);
		ESaveFile::Write(Mirror, Bytes, [Finish](bool) { Finish(true); });  // one complete copy is already on disk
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
	if (SlotWritesDue.Num() > 0)
	{
		WriteIndexNow(SlotIndex, UserPrefix);  // which they are waiting for
	}
	return SlotWritesDue.Num() == 0 && ESaveFile::WaitForWrites();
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
	if (!ESaveFile::WaitForWrites())  // an older write must not land on top of this one
	{
		return false;
	}
	TArray<uint8> Bytes;
	bool bWritten = false;
	if (SealIndex(Index, Bytes))
	{
		const UESaveSettings* Settings = UESaveSettings::Get();
		const int32 First = 1 - NewestIndexCopies.FindRef(Prefix);
		bWritten = UGameplayStatics::SaveDataToSlot(Bytes, Prefix + GetCopyFileName(Settings->IndexSlotName, First), Settings->UserIndex);
		if (bWritten)
		{
			NewestIndexCopies.Add(Prefix, First);
			UGameplayStatics::SaveDataToSlot(Bytes, Prefix + GetCopyFileName(Settings->IndexSlotName, 1 - First), Settings->UserIndex);
		}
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
	bool bLost = false;
	UESaveIndex* Shared = ReadIndex(InstancePrefix, bLost);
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
