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
		if (!ESaveFile::Check(Bytes, Whole.Seal))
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
	const int32* Newest = SlotIndex->NewestCopy.Find(SlotName);
	return UESaveSettings::Get()->bKeepBackup && Newest ? 1 - *Newest : 0;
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
	for (const int32 Copy : Existing)
	{
		ESaveFile::Read(GetFileName(SlotName, Copy), [WeakThis, Reads, SlotName, Listed = GetListedRevision(SlotName), Copy, OnDone](const TArray<uint8>& Bytes)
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
			if (This && This->GetListedRevision(SlotName) != Listed)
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
	ReadCopies(SlotName, [WeakThis, SlotName, Then = MoveTemp(Then)](TArray<FESaveCopy>& Copies, bool)
	{
		if (UESaveSubsystem* This = WeakThis.Get())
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
	const TFunction<void()> HandleWritten = [WeakThis, Write, Remaining, OnDone = MoveTemp(OnDone)]()
	{
		if (--*Remaining > 0)
		{
			return;
		}
		if (UESaveSubsystem* This = WeakThis.Get())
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
	FinishWrites();
	const TSharedRef<FESaveSlotWrite> Write = PrepareWrite(SlotName, Data);
	WriteIndexNow(SlotIndex, UserPrefix);  // first, see SlotWritesDue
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

void UESaveSubsystem::DeleteFiles(const FString& SlotName) const
{
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	const int32 Newest = SlotIndex->NewestCopy.FindRef(SlotName);
	for (const int32 Copy : { 1 - Newest, Newest })
	{
		const FString FileName = GetFileName(SlotName, Copy);
		if (UGameplayStatics::DoesSaveGameExist(FileName, UserIndex)
			&& !ESaveFilesPrivate::Insist([&FileName, UserIndex]() { return UGameplayStatics::DeleteGameInSlot(FileName, UserIndex); }))
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("%s was deleted, but not its file %s: another program holds it."), *SlotName, *FileName);
		}
	}
}

void UESaveSubsystem::RemoveSlot(const FString& SlotName)
{
	DeleteFiles(SlotName);
	SlotIndex->RemoveSlot(SlotName);
	if (ActiveSlotName == SlotName)
	{
		ActiveSlotName.Reset();
	}
}

// The list of slots

void UESaveSubsystem::SelectUser(const FString& SteamUserId)
{
	if (SlotIndex)
	{
		SaveProfileNow();
		FinishWrites();  // the files are read again below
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
		if (DoFilesExist(Deleted.Key) && (SlotIndex->FindSlot(Deleted.Key) || LearnSlot(Deleted.Key, ReadCopiesNow(Deleted.Key)))
			&& Deleted.Value.Revisions.Contains(GetListedRevision(Deleted.Key)))
		{
			DeleteFiles(Deleted.Key);
		}
	}

	// Slots deleted outside the game (or never finished) leave the list.
	SlotIndex->Slots.RemoveAll([this](const FESaveSlotInfo& Info) { return !DoFilesExist(Info.SlotName); });

	// The game crashed during these saves. When the first one of a slot was cut short, there is no such slot.
	for (const FString& SlotName : SlotIndex->BeingWritten)
	{
		if (SlotIndex->FindSlot(SlotName) && !LearnSlot(SlotName, ReadCopiesNow(SlotName)))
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
		if (SlotIndex->FindSlot(Info.SlotName))
		{
			continue;  // also when the game crashed the last time it did this
		}
		const int32 Newest = Shared.NewestCopy.FindRef(Info.SlotName);
		for (const int32 Copy : { Newest, 1 - Newest })
		{
			const FString FileName = GetCopyFileName(Info.SlotName, Copy);
			TArray<uint8> Bytes;
			if (UGameplayStatics::DoesSaveGameExist(InstancePrefix + FileName, UserIndex) && UGameplayStatics::LoadDataFromSlot(Bytes, InstancePrefix + FileName, UserIndex))
			{
				UGameplayStatics::SaveDataToSlot(Bytes, UserPrefix + FileName, UserIndex);
			}
		}
		SlotIndex->RecordSlot(Info, Newest);
		++NumAdopted;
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
		const bool bWhole = UGameplayStatics::LoadDataFromSlot(Bytes, FileName, Settings->UserIndex) && ESaveFile::Check(Bytes, Seal) && Seal.Format == ESaveFormat::List;
		UESaveIndex* Index = bWhole ? Cast<UESaveIndex>(UGameplayStatics::LoadGameFromMemory(Bytes)) : nullptr;
		if (!Index)
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("The slot list %s could not be read; its other copy or the slots themselves are used."), *FileName);
		}
		else if (!Newest || Index->WriteCount > Newest->WriteCount)
		{
			Newest = Index;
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
	const TSharedRef<TArray<uint8>> Bytes = MakeShared<TArray<uint8>>();
	if (!SealIndex(SlotIndex, *Bytes))
	{
		ESavePrivate::NextTick([WeakThis]()
		{
			if (UESaveSubsystem* This = WeakThis.Get())
			{
				This->FinishIndexWrite(false);
			}
		});
		StartSlotWrites();
		return;
	}

	// Both files get the same list, one after the other: whenever the game is cut off, one is whole.
	struct FWrites
	{
		int32 Remaining = 2;
		bool bWritten = false;
	};
	const TSharedRef<FWrites> Writes = MakeShared<FWrites>();
	for (int32 Copy = 0; Copy < 2; ++Copy)
	{
		ESaveFile::Write(UserPrefix + GetCopyFileName(UESaveSettings::Get()->IndexSlotName, Copy), Bytes, [WeakThis, Writes](bool bWritten)
		{
			Writes->bWritten |= bWritten;
			UESaveSubsystem* This = WeakThis.Get();
			if (--Writes->Remaining == 0 && This)
			{
				This->FinishIndexWrite(Writes->bWritten);
			}
		});
	}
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

void UESaveSubsystem::FinishWrites()
{
	if (SlotWritesDue.Num() > 0)
	{
		WriteIndexNow(SlotIndex, UserPrefix);  // which they are waiting for
	}
	ESaveFile::WaitForWrites();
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

void UESaveSubsystem::WriteIndexNow(UESaveIndex* Index, const FString& Prefix)
{
	ESaveFile::WaitForWrites();  // one of the same list may be under way
	TArray<uint8> Bytes;
	if (SealIndex(Index, Bytes))
	{
		const UESaveSettings* Settings = UESaveSettings::Get();
		UGameplayStatics::SaveDataToSlot(Bytes, Prefix + GetCopyFileName(Settings->IndexSlotName, 1), Settings->UserIndex);
		UGameplayStatics::SaveDataToSlot(Bytes, Prefix + GetCopyFileName(Settings->IndexSlotName, 0), Settings->UserIndex);
	}
	if (Index == SlotIndex)
	{
		bIndexWriteNeeded = NextIndexWriteCallbacks.Num() > 0;  // whoever waits for the next write still gets one, and an answer
		StartSlotWrites();
	}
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
