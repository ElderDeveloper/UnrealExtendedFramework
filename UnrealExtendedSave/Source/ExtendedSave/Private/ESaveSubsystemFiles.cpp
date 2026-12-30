// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveSubsystem.h"

#include "ESaveInternal.h"
#include "ESaveOldFormat.h"
#include "ESaveSettings.h"
#include "ExtendedSaveModule.h"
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

UESaveGameData* UESaveSubsystem::ReadSave(const TArray<uint8>& Bytes, FESaveSeal& OutSeal) const
{
	const ESaveFile::EState State = ESaveFile::Check(Bytes, OutSeal);
	if (State == ESaveFile::EState::Damaged || OutSeal.bDeleted || OutSeal.Format > ESaveFormat::Slot)
	{
		return nullptr;
	}
	UESaveGameData* Data = OutSeal.Format == ESaveFormat::Slot ? ESaveFile::Unpack(Bytes) : ESaveOldFormat::Read(Bytes);
	if (!Data)
	{
		return nullptr;
	}

	if (State == ESaveFile::EState::Unsealed)
	{
		// From a build without seals, unless the save says it had one: then its end is missing. Every
		// build writes the save time near the start, so a save without one is not whole either.
		if (Data->Info.bSealed || Data->Info.SaveTimeUtc.GetTicks() == 0)
		{
			return nullptr;
		}
		OutSeal.Sequence = Data->Info.SaveSequence;
		OutSeal.Revision = ESaveFile::MakeRevision(Bytes);
		OutSeal.TimeUtc = Data->Info.SaveTimeUtc;
	}
	// A save from another machine gets its place in this machine's order through its seal.
	Data->Info.SaveSequence = OutSeal.Sequence;
	Data->Info.Revision = OutSeal.Revision;
	Data->Info.FileFormat = OutSeal.Format;
	return Data;
}

bool UESaveSubsystem::ReadInfo(const TArray<uint8>& Bytes, FESaveSlotInfo& OutInfo) const
{
	FESaveSeal Seal;
	const ESaveFile::EState State = ESaveFile::Check(Bytes, Seal);
	if (State == ESaveFile::EState::Intact && !Seal.bDeleted && Seal.Format >= ESaveFormat::Slot)
	{
		OutInfo = FESaveSlotInfo();
		if (Seal.Format == ESaveFormat::Slot && !ESaveFile::UnpackInfo(Bytes, OutInfo))
		{
			return false;
		}
		if (Seal.Format > ESaveFormat::Slot)
		{
			OutInfo.SaveTimeUtc = Seal.TimeUtc;
		}
		OutInfo.bSealed = true;
		OutInfo.FileFormat = Seal.Format;
		OutInfo.SaveSequence = Seal.Sequence;
		OutInfo.Revision = Seal.Revision;
		return true;
	}
	if (const UESaveGameData* Data = ReadSave(Bytes, Seal))
	{
		OutInfo = Data->Info;
		return true;
	}
	return false;
}

bool UESaveSubsystem::IsFromNewerVersion(const FESaveSlotInfo& Info)
{
	return Info.FileFormat > ESaveFormat::Slot || Info.SchemaVersion > UESaveSettings::Get()->CurrentSchemaVersion;
}

bool UESaveSubsystem::AddCopy(int32 Copy, const TArray<uint8>& Bytes, TArray<FESaveCopy>& InOutCopies) const
{
	FESaveSeal Seal;
	const ESaveFile::EState State = ESaveFile::Check(Bytes, Seal);
	if (State == ESaveFile::EState::Damaged || (State == ESaveFile::EState::Unsealed && !ReadSave(Bytes, Seal)))
	{
		return false;
	}

	FESaveCopy Read;
	Read.Copy = Copy;
	Read.Seal = Seal;
	Read.Bytes = Bytes;
	const bool bNewer = InOutCopies.Num() > 0 && Seal.Sequence > InOutCopies[0].Seal.Sequence;
	InOutCopies.Insert(MoveTemp(Read), bNewer ? 0 : InOutCopies.Num());
	return true;
}

void UESaveSubsystem::ReadCopies(const FString& SlotName, TFunction<void(TArray<FESaveCopy>& Copies, bool bLostCopy)> OnDone)
{
	struct FReads
	{
		TArray<FESaveCopy> Copies;
		int32 Remaining = 0;
		bool bLostCopy = false;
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
		ESaveFile::Read(GetFileName(SlotName, Copy), [WeakThis, Reads, SlotName, Copy, OnDone](const TArray<uint8>& Bytes)
		{
			const UESaveSubsystem* This = WeakThis.Get();
			if (This && !This->AddCopy(Copy, Bytes, Reads->Copies))
			{
				UE_LOG(LogExtendedSave, Warning, TEXT("Copy %d of %s could not be read: it is damaged, cut short or not a save."), Copy, *SlotName);
				Reads->bLostCopy = true;
			}
			if (--Reads->Remaining == 0)
			{
				OnDone(Reads->Copies, Reads->bLostCopy);
			}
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
			AddCopy(Copy, Bytes, Copies);
		}
	}
	return Copies;
}

bool UESaveSubsystem::LearnSlot(const FString& SlotName, const TArray<FESaveCopy>& Copies)
{
	for (const FESaveCopy& Copy : Copies)
	{
		FESaveSlotInfo Info;
		if (ReadInfo(Copy.Bytes, Info))
		{
			Info.SlotName = SlotName;
			SlotIndex->RecordSlot(Info, Copy.Copy);
			return true;
		}
	}
	return false;
}

void UESaveSubsystem::WithKnownSlot(const FString& SlotName, bool bNeedsRevision, TFunction<void()> Then)
{
	const FESaveSlotInfo* Listed = SlotIndex->FindSlot(SlotName);
	const bool bKnown = Listed && SlotIndex->NewestCopy.Contains(SlotName) && (Listed->Revision.IsValid() || !bNeedsRevision);
	if (bKnown || !DoFilesExist(SlotName))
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
	Info.bSealed = true;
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

	// Both writes start now, so a game that quits before they are done still gets both. The list goes
	// first: a slot it names that was never written is dropped at the next start, while one it does not
	// name would not show up in a load menu.
	WriteIndex([Write, HandleWritten](bool bWritten)
	{
		Write->bListed = bWritten;
		HandleWritten();
	});
	ESaveFile::Write(GetFileName(SlotName, Write->Copy), Write->Bytes, [Write, HandleWritten](bool bWritten)
	{
		Write->bWritten = bWritten;
		HandleWritten();
	});
}

FESaveSlotWrite UESaveSubsystem::WriteSlotNow(const FString& SlotName, UESaveGameData& Data)
{
	ESaveFile::WaitForWrites();
	const bool bWasInLine = IsInLineWithCloud(SlotName);
	const TSharedRef<FESaveSlotWrite> Write = PrepareWrite(SlotName, Data);
	Write->bWritten = UGameplayStatics::SaveDataToSlot(*Write->Bytes, GetFileName(SlotName, Write->Copy), UESaveSettings::Get()->UserIndex);
	if (!Write->bWritten)
	{
		TakeBackWrite(*Write);
	}
	WriteIndexNow(SlotIndex, UserPrefix);
	if (Write->bWritten && bWasInLine)
	{
		SendToSteamNow(*Write);
	}
	return *Write;
}

bool UESaveSubsystem::RemoveSlot(const FString& SlotName)
{
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	bool bDeleted = false;
	for (int32 Copy = 0; Copy < 2; ++Copy)
	{
		const FString FileName = GetFileName(SlotName, Copy);
		if (UGameplayStatics::DoesSaveGameExist(FileName, UserIndex))
		{
			bDeleted |= UGameplayStatics::DeleteGameInSlot(FileName, UserIndex);
		}
	}

	SlotIndex->RemoveSlot(SlotName);
	if (ActiveSlotName == SlotName)
	{
		ActiveSlotName.Reset();
	}
	return bDeleted;
}

// The list of slots

void UESaveSubsystem::SelectUser(const FString& SteamUserId)
{
	if (SlotIndex)
	{
		SaveProfileNow();
		if (bIndexWriteNeeded)
		{
			WriteIndexNow(SlotIndex, UserPrefix);  // the next write is about another list
		}
		ESaveFile::WaitForWrites();  // the files are read again below
	}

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
	const bool bNewUser = SlotIndex->WriteCount == 0 && SlotIndex->Slots.Num() == 0;
	if (bNewUser && Shared->AdoptedBy.IsEmpty() && Shared->Slots.Num() > 0)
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

	// Slots deleted outside the game (or never finished) leave the list.
	SlotIndex->Slots.RemoveAll([this](const FESaveSlotInfo& Info) { return !DoFilesExist(Info.SlotName); });
}

void UESaveSubsystem::AdoptSlots(const UESaveIndex& Shared)
{
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	for (const FESaveSlotInfo& Info : Shared.Slots)
	{
		for (int32 Copy = 0; Copy < 2; ++Copy)
		{
			const FString FileName = GetCopyFileName(Info.SlotName, Copy);
			TArray<uint8> Bytes;
			if (UGameplayStatics::DoesSaveGameExist(InstancePrefix + FileName, UserIndex) && UGameplayStatics::LoadDataFromSlot(Bytes, InstancePrefix + FileName, UserIndex))
			{
				UGameplayStatics::SaveDataToSlot(Bytes, UserPrefix + FileName, UserIndex);
			}
		}
	}
	SlotIndex->Slots = Shared.Slots;
	SlotIndex->NewestCopy = Shared.NewestCopy;
	SlotIndex->LastSaveSequence = Shared.LastSaveSequence;
	WriteIndexNow(SlotIndex, UserPrefix);
	UE_LOG(LogExtendedSave, Log, TEXT("%d slot(s) saved before Steam saves were on now belong to this Steam user."), Shared.Slots.Num());
}

UESaveIndex* UESaveSubsystem::ReadIndex(const FString& Prefix, bool& bOutLost)
{
	const UESaveSettings* Settings = UESaveSettings::Get();
	UESaveIndex* Newest = nullptr;
	UESaveIndex* Other = nullptr;
	bool bFound = false;
	for (int32 Copy = 0; Copy < 2; ++Copy)
	{
		const FString FileName = Prefix + GetCopyFileName(Settings->IndexSlotName, Copy);
		if (!UGameplayStatics::DoesSaveGameExist(FileName, Settings->UserIndex))
		{
			continue;
		}

		bFound = true;
		TArray<uint8> Bytes;
		FESaveSeal Seal;
		UESaveIndex* Index = nullptr;
		if (UGameplayStatics::LoadDataFromSlot(Bytes, FileName, Settings->UserIndex))
		{
			const ESaveFile::EState State = ESaveFile::Check(Bytes, Seal);
			const bool bReadable = State != ESaveFile::EState::Damaged && Seal.Format <= ESaveFormat::List && ESaveFile::Holds(Bytes, UESaveIndex::StaticClass());
			Index = bReadable ? Cast<UESaveIndex>(UGameplayStatics::LoadGameFromMemory(Bytes)) : nullptr;
			if (Index && Index->bSealed && State == ESaveFile::EState::Unsealed)
			{
				Index = nullptr;  // cut short
			}
		}
		if (!Index)
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("The slot list %s could not be read; its other copy or the slots themselves are used."), *FileName);
		}
		else if (!Newest || Index->WriteCount > Newest->WriteCount)
		{
			Other = Newest;
			Newest = Index;
		}
		else
		{
			Other = Index;
		}
	}

	if (Other)
	{
		// A build of the game from before the list had two files writes only the first, so either can know
		// a save that the other does not.
		for (const FESaveSlotInfo& Info : Other->Slots)
		{
			const FESaveSlotInfo* Known = Newest->FindSlot(Info.SlotName);
			const int32* Copy = Other->NewestCopy.Find(Info.SlotName);
			if (Copy && (!Known || Known->SaveSequence < Info.SaveSequence))
			{
				Newest->RecordSlot(Info, *Copy);
			}
		}
		Newest->LastSaveSequence = FMath::Max(Newest->LastSaveSequence, Other->LastSaveSequence);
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
	Index->bSealed = true;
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
		bIndexWriteNeeded = false;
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
