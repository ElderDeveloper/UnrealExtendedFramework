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
#include "Serialization/MemoryWriter.h"
#include <algorithm>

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
		if (ESaveFile::UnpackInfo(Bytes, Info))
		{
			const bool bReadable = ESaveFile::CanRead(Info.FileFormat);
			if (!Info.Revision.IsValid() || (bReadable && Info.SlotName != SlotName))
			{
				return false;
			}
			if (bInspectOnly) return true;  // deliberate deletion can free a slot from a newer build
			if (UESaveSubsystem::IsFromNewerVersion(Info)) return false;
			if (!bReadable) return true;  // older formats have only a seal
			// The file can reappear after a failed read, or change in a capture callback.
			// A valid revision we did not see must not be mistaken for the older backup.
			if (!Listed || (Info.SaveSequence >= Listed->SaveSequence && Info.Revision != Listed->Revision))
			{
				return !ESaveFile::Unpack(Bytes);  // a corrupt body may be replaced after recovery
			}
			return true;
		}
		// A truncated save may only have the plugin mark left. A listed copy can lose even that.
		return ESaveFile::IsOurs(Bytes) || Listed != nullptr;
	}

	bool CheckLocalFile(const FString& FileName, int32 User, const FString& SlotName, const FESaveSlotInfo* Listed, bool bInspectOnly = false)
	{
		if (!UGameplayStatics::DoesSaveGameExist(FileName, User))
		{
			return true;
		}
		TArray<uint8> Bytes;
		return UGameplayStatics::LoadDataFromSlot(Bytes, FileName, User) && CanReplaceBytes(Bytes, SlotName, Listed, bInspectOnly);
	}

	enum class EIndexTarget : uint8 { Writable, Occupied, Unreadable };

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
		const int32 HeaderSize = static_cast<int32>(Found - Sample.GetData()) + ClassField.Num();
		return Bytes.Num() >= HeaderSize && FMemory::Memcmp(Bytes.GetData(), Sample.GetData(), HeaderSize) == 0;
	}

	EIndexTarget IndexTarget(const TArray<uint8>& Bytes)
	{
		// The async storage API also returns no bytes on a failed read. Do not risk the last
		// known good list when the other destination could simply be unavailable for a moment.
		if (Bytes.IsEmpty()) return EIndexTarget::Unreadable;
		if (Bytes.Num() < 4 || FMemory::Memcmp(Bytes.GetData(), "GVAS", 4) != 0) return EIndexTarget::Occupied;
		FESaveSeal Seal;
		const bool bOurs = ESaveFile::Check(Bytes, Seal)
			? Seal.Format == ESaveFormat::List && !Seal.bDeleted && !Seal.Revision.IsValid()
			: HasIndexHeader(Bytes);
		return bOurs ? EIndexTarget::Writable : EIndexTarget::Occupied;
	}

	EIndexTarget IndexTargetNow(const FString& FileName, int32 User)
	{
		if (!UGameplayStatics::DoesSaveGameExist(FileName, User)) return EIndexTarget::Writable;
		TArray<uint8> Bytes;
		return UGameplayStatics::LoadDataFromSlot(Bytes, FileName, User) ? IndexTarget(Bytes) : EIndexTarget::Unreadable;
	}

	void CheckIndexFile(const FString& FileName, TFunction<void(EIndexTarget)> Done)
	{
		if (!UGameplayStatics::DoesSaveGameExist(FileName, UESaveSettings::Get()->UserIndex))
		{
			Done(EIndexTarget::Writable);
			return;
		}
		ESaveFile::Read(FileName, [Done = MoveTemp(Done)](const TArray<uint8>& Bytes) { Done(IndexTarget(Bytes)); });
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

bool UESaveSubsystem::CanReplaceLocalFile(const FString& SlotName, const int32 Copy) const
{
	return ESaveFilesPrivate::CheckLocalFile(GetFileName(SlotName, Copy), UESaveSettings::Get()->UserIndex, SlotName, SlotIndex->FindSlot(SlotName));
}

bool UESaveSubsystem::OwnsLocalFiles(const FString& SlotName) const
{
	const FESaveSlotInfo* Listed = SlotIndex->FindSlot(SlotName);
	const int32 User = UESaveSettings::Get()->UserIndex;
	return ESaveFilesPrivate::CheckLocalFile(GetFileName(SlotName, 0), User, SlotName, Listed, /*bInspectOnly*/ true)
		&& ESaveFilesPrivate::CheckLocalFile(GetFileName(SlotName, 1), User, SlotName, Listed, /*bInspectOnly*/ true);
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
		ESaveFile::Read(GetFileName(SlotName, Copy), [WeakThis, Owner, Reads, SlotName, Listed = GetListedRevision(SlotName), Copy, OnDone, bReportDamage](const TArray<uint8>& Bytes)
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
			if (ESaveFile::CanRead(Info.FileFormat) && (Info.SlotName != SlotName
				|| (!IsFromNewerVersion(Info) && !ESaveFile::Unpack(Copy.Bytes))))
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

void UESaveSubsystem::RefreshSlotForWrite(const FString& SlotName, const TArray<FESaveCopy>& Copies)
{
	if (Copies.IsEmpty()) return;
	const FESaveSlotInfo* Listed = SlotIndex->FindSlot(SlotName);
	if (Listed)
	{
		// A failed read must not unlock a slot from a newer build. When the top seal
		// still matches the verified list, no decompression or deserialization is needed.
		const FESaveCopy& Top = Copies[0];
		const int32* Newest = SlotIndex->NewestCopy.Find(SlotName);
		if (IsFromNewerVersion(*Listed) || (Newest && *Newest == Top.Copy && Listed->Revision == Top.Seal.Revision
			&& Listed->SaveSequence == Top.Seal.Sequence && Listed->FileFormat == Top.Seal.Format))
		{
			return;
		}
	}
	if (LearnSlot(SlotName, Copies))
	{
		bIndexWriteNeeded = true;
	}
}

void UESaveSubsystem::WithKnownSlot(const FString& SlotName, TFunction<void()> Then, bool bForWrite)
{
	if ((!bForWrite && GetListedRevision(SlotName).IsValid()) || !DoFilesExist(SlotName))
	{
		Then();
		return;
	}

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	ReadCopies(SlotName, [WeakThis, Owner, SlotName, Then = MoveTemp(Then), bForWrite](TArray<FESaveCopy>& Copies, bool bLost)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (This && This->SlotIndex.Get() == Owner.Get() && !This->bDeinitialized)
		{
			if (bForWrite && !This->bStateTaken)
			{
				if (bLost)
				{
					Copies = This->ReadCopiesNow(SlotName);  // distinguish a temporary read failure from a missing or damaged copy
				}
				This->RefreshSlotForWrite(SlotName, Copies);
			}
			else if (!bForWrite && !This->GetListedRevision(SlotName).IsValid())
			{
				This->LearnSlot(SlotName, Copies);
			}
		}
		Then();
	}, /*bReportDamage*/ !bForWrite);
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
		if (This && !This->bDeinitialized && This->SlotIndex.Get() == Owner.Get() && This->GetListedRevision(Write->SlotName) == Write->Revision)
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
	const FString FileName = GetFileName(SlotName, Write->Copy);
	const int32 User = UESaveSettings::Get()->UserIndex;
	SlotWritesDue.Add([WeakThis, Owner, Write, HandleWritten, FileName, User]()
	{
		const auto Send = [WeakThis, Owner, Write, HandleWritten, FileName, User](bool bAllowed)
		{
			const UESaveSubsystem* This = WeakThis.Get();
			if (!bAllowed || !This || This->SlotIndex.Get() != Owner.Get() || UESaveSettings::Get()->UserIndex != User
				|| This->GetListedRevision(Write->SlotName) != Write->Revision)
			{
				Write->bProtected = true;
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
		if (!This || !UGameplayStatics::DoesSaveGameExist(FileName, User))
		{
			Send(This != nullptr);
			return;
		}
		// Recheck the actual destination after game callbacks and the index queue. A previous
		// write to this name does not prove that another subsystem has left it alone.
		// PrepareWrite already listed the provisional revision. Compare against its predecessor.
		const auto CheckNow = [Write, Send, FileName, User]()
		{
			Send(ESaveFilesPrivate::CheckLocalFile(FileName, User, Write->SlotName, Write->Previous.IsSet() ? &Write->Previous.GetValue() : nullptr));
		};
		This->PendingFileChecks.Add(Write->Revision, CheckNow);
		ESaveFile::Read(FileName, [WeakThis, Write, Send, CheckNow](const TArray<uint8>& Bytes)
		{
			UESaveSubsystem* Save = WeakThis.Get();
			if (Save && Save->PendingFileChecks.Remove(Write->Revision))
			{
				if (Bytes.IsEmpty())
				{
					CheckNow();  // empty copies and failed reads both return no bytes
					return;
				}
				Send(ESaveFilesPrivate::CanReplaceBytes(Bytes, Write->SlotName, Write->Previous.IsSet() ? &Write->Previous.GetValue() : nullptr));
			}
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
	const bool bFinished = FinishWrites();
	if (!bFinished || !CanReplaceLocalFile(SlotName, GetCopyToWrite(SlotName)))
	{
		FESaveSlotWrite Failed;
		Failed.SlotName = SlotName;
		Failed.bProtected = bFinished;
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
			bool bReady = UGameplayStatics::LoadDataFromSlot(Bytes, InstancePrefix + FileName, UserIndex)
				&& ESaveFile::UnpackInfo(Bytes, Copied) && (!bRequired || Copied.Revision == Pending.Value())
				&& (!ESaveFile::CanRead(Copied.FileFormat) || (Copied.SlotName == Slot && ESaveFile::Unpack(Bytes)));
			if (bReady && UGameplayStatics::DoesSaveGameExist(Destination, UserIndex))
			{
				// Only finish a partial write of this exact source. Never replace unrelated user bytes.
				TArray<uint8> Partial;
				bReady = UGameplayStatics::LoadDataFromSlot(Partial, Destination, UserIndex)
					&& Partial.Num() <= Bytes.Num() && (Partial.IsEmpty() || FMemory::Memcmp(Partial.GetData(), Bytes.GetData(), Partial.Num()) == 0);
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
	using ESaveFilesPrivate::EIndexTarget;
	ESaveFilesPrivate::CheckIndexFile(GetFileName(Name, First), [First, Other, Ready](EIndexTarget Target)
	{
		if (Target != EIndexTarget::Occupied)
		{
			Ready(Target == EIndexTarget::Writable ? First : INDEX_NONE);
			return;
		}
		ESaveFilesPrivate::CheckIndexFile(Other, [First, Ready](EIndexTarget Alternate)
		{
			Ready(Alternate == EIndexTarget::Writable ? 1 - First : INDEX_NONE);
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
	ESaveFile::Write(GetFileName(Name, First), Bytes, [WeakThis, Finish, Current, First, Mirror, Bytes](bool bWritten)
	{
		if (!bWritten || !Current())
		{
			Finish(bWritten);
			return;
		}
		WeakThis->NewestIndexCopies.Add(WeakThis->UserPrefix, First);
		ESaveFilesPrivate::CheckIndexFile(Mirror, [Current, Finish, Mirror, Bytes](ESaveFilesPrivate::EIndexTarget Target)
		{
			// A blocking save can supersede the list during either platform callback.
			if (Target != ESaveFilesPrivate::EIndexTarget::Writable || !Current())
			{
				Finish(true);  // one complete copy is already on disk
				return;
			}
			ESaveFile::Write(Mirror, Bytes, [Finish](bool) { Finish(true); });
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
	if (SlotWritesDue.Num() > 0)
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
	return SlotWritesDue.Num() == 0 && PendingFileChecks.Num() == 0 && ESaveFile::WaitForWrites();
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
		const int32 Preferred = 1 - NewestIndexCopies.FindRef(Prefix);
		const FString First = Prefix + GetCopyFileName(Settings->IndexSlotName, Preferred);
		const FString Other = Prefix + GetCopyFileName(Settings->IndexSlotName, 1 - Preferred);
		const int32 User = Settings->UserIndex;
		using ESaveFilesPrivate::EIndexTarget;
		const EIndexTarget Target = ESaveFilesPrivate::IndexTargetNow(First, User);
		if (Target == EIndexTarget::Writable)
		{
			bWritten = UGameplayStatics::SaveDataToSlot(Bytes, First, User);
			if (bWritten)
			{
				NewestIndexCopies.Add(Prefix, Preferred);
				if (ESaveFilesPrivate::IndexTargetNow(Other, User) == EIndexTarget::Writable)
				{
					UGameplayStatics::SaveDataToSlot(Bytes, Other, User);
				}
			}
		}
		else if (Target == EIndexTarget::Occupied && ESaveFilesPrivate::IndexTargetNow(Other, User) == EIndexTarget::Writable)
		{
			bWritten = UGameplayStatics::SaveDataToSlot(Bytes, Other, User);
			if (bWritten)
			{
				NewestIndexCopies.Add(Prefix, 1 - Preferred);
			}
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
