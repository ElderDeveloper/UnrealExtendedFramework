// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCheckpoints.h"

#include "ESQLFileLayer.h"
#if ESQL_WITH_LINUX_VFS
#include "ESQLLinuxStorage.h"
#endif
#include "ESQLPersistence.h"
#include "ESQLStorageInternal.h"
#include "ESQLSubsystem.h"
#include "Async/ParallelFor.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/SaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

namespace ESQL::Checkpoints
{
	static bool ValidPath(const FString& Path)
	{
		return !Path.IsEmpty() && !FPaths::IsRelative(Path) && Path.Len() == FCString::Strlen(*Path);
	}

	static FESQLSaveInfo Describe(const FString& Directory, const FESQLGeneration& Generation)
	{
		FESQLSaveInfo Info;
		Info.Directory = Directory;
		Info.Slot = FPaths::GetCleanFilename(Directory);
		Info.Generation = Generation.Number;
		Info.Metadata = Generation.Meta;
		Info.bHasActors = Generation.Actors.IsSet();
		Info.Path = Generation.Path;
		if (!Info.Path.IsEmpty())
		{
#if ESQL_WITH_LINUX_VFS
			struct stat File{};
			if (LinuxFiles::Stat(TCHAR_TO_UTF8(*Info.Path), File))
			{
				Info.Bytes = File.st_size;
				Info.SavedUtc = FDateTime::FromUnixTimestamp(File.st_mtim.tv_sec);
			}
#else
			Info.Bytes = IFileManager::Get().FileSize(*Info.Path);
			Info.SavedUtc = IFileManager::Get().GetTimeStamp(*Info.Path);
#endif
		}
		return Info;
	}
}

FString UESQLCheckpointSubsystem::GetSQLSaveRoot(const FString& ProfileId) const
{
	const auto* Owner = GetGameInstance()->GetSubsystem<UESQLSubsystem>();
	const FString Base = Owner ? Owner->GetDurableProfilePath(ProfileId, TEXT("checkpoint")) : FString();
	return Base.IsEmpty() ? FString() : Base + TEXT(".slots");
}

bool UESQLCheckpointSubsystem::ListSQLSaveSlots(const FString& Root, const FESQLWorldPlan& Plan,
	TArray<FESQLSaveInfo>& Saves, FString& Error)
{
	Saves.Reset();
	Error.Reset();
	if (!ESQL::Checkpoints::ValidPath(Root) || Plan.Releases.IsEmpty() || Plan.ProfileId.IsEmpty())
	{
		Error = TEXT("Supply an absolute slot root and a world plan.");
		return false;
	}
	if (!ESQL::FileLayer::IsNativeReady())
	{
		Error = TEXT("Native SQL save slots are unavailable on this target.");
		return false;
	}
	TArray<FString> Directories;
#if ESQL_WITH_LINUX_VFS
	const auto Listed = ESQL::Slots::ListDirectories(Root, Directories);
	if (!Listed.IsSuccess())
	{
		Error = Listed.Message;
		return false;
	}
#else
	IFileManager::Get().FindFiles(Directories, *(Root / TEXT("*")), false, true);
#endif
	TArray<TOptional<FESQLSaveInfo>> Found;
	Found.SetNum(Directories.Num());
	const auto Describe = [&](int32 Index)
	{
		const FString Path = Root / Directories[Index];
#if ESQL_WITH_LINUX_VFS
		int64 Marker;
		if (!ESQL::Slots::Exists(Path) || (ESQL::LinuxStorage::Size(Path / TEXT("esql.delete"), Marker) && Marker >= 0)) return;
#else
		if (!ESQL::Slots::Exists(Path) || FPaths::FileExists(Path / TEXT("esql.delete"))) return;
#endif
		FESQLGeneration Generation;
		auto Result = FESQLSlot{Path}.Latest(Generation);
		if (Result.Status == EESQLStatus::NotFound) return;
		auto& Save = Found[Index].Emplace(ESQL::Checkpoints::Describe(Path, Generation));
		if (!Result.IsSuccess())
		{
			Save.Error = Result.Message;
			return;
		}
		FESQLUpgradeReport Preview;
		Save.bCompatible = UESQLPersistenceLibrary::PreviewSQLUpgrade(Plan, Save.Path, Preview, Save.Error);
		if (Save.bCompatible && Save.bHasActors &&
			(Preview.Version != Save.Metadata.Version || Preview.Revision != Save.Metadata.Revision))
		{
			Save.bCompatible = false;
			Save.Error = TEXT("Paired upgrade requires actor reconciliation.");
		}
	};
	// The game waits for every slot. Rehearse up to four upgrades at once, because each holds its world in memory.
	TAtomic<int32> Next{0};
	ParallelFor(FMath::Min(4, Found.Num()), [&](int32)
	{
		for (int32 Index = Next++; Index < Found.Num(); Index = Next++) Describe(Index);
	});
	for (auto& Save : Found) if (Save) Saves.Add(MoveTemp(*Save));
	Saves.Sort([](const FESQLSaveInfo& A, const FESQLSaveInfo& B)
	{
		return A.SavedUtc != B.SavedUtc ? A.SavedUtc > B.SavedUtc : A.Slot < B.Slot;
	});
	return true;
}

bool UESQLCheckpointSubsystem::LatestCompatibleSQLSave(const TArray<FESQLSaveInfo>& Saves, FESQLSaveInfo& Save)
{
	const FESQLSaveInfo* Best = nullptr;
	for (const auto& Candidate : Saves)
		if (Candidate.bCompatible && !Candidate.bHasActors && (!Best || Candidate.SavedUtc > Best->SavedUtc))
			Best = &Candidate;
	Save = Best ? *Best : FESQLSaveInfo{};
	return Best != nullptr;
}

USaveGame* UESQLCheckpointSubsystem::LoadPairedSQLSave(const FString& Directory, TSubclassOf<USaveGame> ExpectedClass,
	FESQLSaveInfo& Save, FString& Error)
{
	check(IsInGameThread());
	Save = {};
	Error.Reset();
	if (!ESQL::Checkpoints::ValidPath(Directory) || !ExpectedClass)
	{
		Error = TEXT("Supply a trusted absolute slot directory and expected SaveGame class.");
		return nullptr;
	}
	FESQLGeneration Generation;
	const auto Result = FESQLSlot{Directory}.Latest(Generation);
	if (!Result.IsSuccess() || !Generation.Actors)
	{
		Error = Result.IsSuccess() ? TEXT("The latest generation is SQL-only.") : Result.Message;
		return nullptr;
	}
	auto* Object = UGameplayStatics::LoadGameFromMemory(Generation.Actors->Bytes);
	if (!Object || !Object->IsA(ExpectedClass))
	{
		Error = TEXT("The paired object is unreadable or has an unexpected SaveGame class.");
		return nullptr;
	}
	Save = ESQL::Checkpoints::Describe(Directory, Generation);
	return Object;
}

struct UESQLCheckpointSubsystem::FSchedule
{
	TWeakPtr<FESQLSession> Session;
	FESQLSlot Slot;
	FDelegateHandle UpdateHandle, CloseHandle;
	TSet<FName> Blockers;
	double Interval = 0;
	double Due = 0;
	bool bPaused = false;
	bool bPending = false;
	bool bSaving = false;
	bool bSubmitting = false;

	bool IsDue() const { return !bPaused && Interval > 0 && FPlatformTime::Seconds() >= Due; }
	void ResetTimer() { Due = FPlatformTime::Seconds() + Interval; }
};

void UESQLCheckpointSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UESQLSubsystem>();
}

void UESQLCheckpointSubsystem::Deinitialize()
{
	TArray<FString> Ids;
	Schedules.GetKeys(Ids);
	for (const FString& Id : Ids) Detach(Id);
	Super::Deinitialize();
}

bool UESQLCheckpointSubsystem::ConfigureSQLCheckpoints(const FString& ProfileId, const FESQLCheckpointOptions& Options, FString& Error)
{
	Error.Reset();
	const auto* Owner = GetGameInstance()->GetSubsystem<UESQLSubsystem>();
	auto Active = Owner ? Owner->FindSession(ProfileId) : nullptr;
	const UWorld* World = GetGameInstance()->GetWorld();
	if (!Active || !Active->IsManagedAuthority() || !Active->GetId().Equals(ProfileId) ||
		(World && World->GetNetMode() == NM_Client))
	{
		Error = TEXT("An open managed authority is required.");
		return false;
	}
	if (!ESQL::Checkpoints::ValidPath(Options.Directory) || !FMath::IsFinite(Options.IntervalSeconds) ||
		Options.IntervalSeconds < 0 || (Options.Retain != 0 && Options.Retain < 2))
	{
		Error = TEXT("Use an absolute slot directory, nonnegative interval and retention of zero or at least two.");
		return false;
	}
	auto Current = Schedules.FindRef(ProfileId);
	if (Current && (Current->bSaving || Current->bPending))
	{
		Error = TEXT("A checkpoint is pending or in progress.");
		return false;
	}
	FESQLSlot Slot{Options.Directory};
	Slot.bSQLOnly = Options.PairedSaveGame == nullptr;
	if (!Slot.bSQLOnly && (!IsValid(Options.PairedSaveGame.Get()) || !Options.Transform.IsEmpty()))
	{
		Error = TEXT("Supply a valid SaveGame without a SQL-only transform.");
		return false;
	}
	Slot.Retain = Options.Retain;
	if (!Options.Transform.IsEmpty())
	{
		auto Result = Active->BindBatch(Options.Transform, Slot.Transform);
		if (!Result.IsSuccess())
		{
			Error = Result.Message;
			return false;
		}
	}
	if (!Current)
	{
		Current = MakeShared<FSchedule>();
		Current->Session = Active;
		Current->UpdateHandle = Active->OnUpdated().AddUObject(this, &UESQLCheckpointSubsystem::UpdateSchedule, ProfileId);
		Current->CloseHandle = Active->OnClosed().AddUObject(this, &UESQLCheckpointSubsystem::Detach, ProfileId);
		Schedules.Add(ProfileId, Current);
	}
	if (Options.PairedSaveGame) PairedGames.Add(ProfileId, Options.PairedSaveGame);
	else PairedGames.Remove(ProfileId);
	Current->Slot = MoveTemp(Slot);
	Current->Interval = Options.IntervalSeconds;
	Current->ResetTimer();
	return true;
}

bool UESQLCheckpointSubsystem::RequestSQLCheckpoint(const FString& ProfileId)
{
	auto Current = Schedules.FindRef(ProfileId);
	if (!Current) return false;
	Current->bPending = true;
	return true;
}

bool UESQLCheckpointSubsystem::SetSQLSaveBlocked(const FString& ProfileId, FName Blocker, bool bBlocked)
{
	auto Current = Schedules.FindRef(ProfileId);
	if (!Current || Blocker.IsNone()) return false;
	if (bBlocked) Current->Blockers.Add(Blocker);
	else Current->Blockers.Remove(Blocker);
	return true;
}

bool UESQLCheckpointSubsystem::PauseSQLAutosave(const FString& ProfileId, bool bPaused)
{
	auto Current = Schedules.FindRef(ProfileId);
	if (!Current) return false;
	if (Current->bPaused && !bPaused) Current->ResetTimer();
	Current->bPaused = bPaused;
	return true;
}

bool UESQLCheckpointSubsystem::GetSQLCheckpointState(const FString& ProfileId, FESQLCheckpointState& State) const
{
	State = {};
	auto Current = Schedules.FindRef(ProfileId);
	if (!Current) return false;
	State.bSaving = Current->bSaving;
	State.bAutoPaused = Current->bPaused;
	State.bPending = Current->bPending || (!Current->bSaving && Current->IsDue());
	State.Blockers = Current->Blockers.Array();
	return true;
}

bool UESQLCheckpointSubsystem::StopSQLCheckpoints(const FString& ProfileId)
{
	auto Current = Schedules.FindRef(ProfileId);
	if (!Current || Current->bSaving) return false;
	Detach(ProfileId);
	return true;
}

void UESQLCheckpointSubsystem::Detach(FString ProfileId)
{
	TSharedPtr<FSchedule> Removed;
	if (!Schedules.RemoveAndCopyValue(ProfileId, Removed)) return;
	PairedGames.Remove(ProfileId);
	if (auto Active = Removed->Session.Pin())
	{
		Active->OnUpdated().Remove(Removed->UpdateHandle);
		Active->OnClosed().Remove(Removed->CloseHandle);
	}
}

void UESQLCheckpointSubsystem::Notify(const FString& ProfileId, EESQLCheckpointEvent Event,
	const FESQLSaveInfo& Save, const FString& Message)
{
	OnCheckpointNative.Broadcast(ProfileId, Event, Save, Message);
	OnCheckpoint.Broadcast(ProfileId, Event, Save, Message);
}

void UESQLCheckpointSubsystem::UpdateSchedule(FString ProfileId)
{
	auto Current = Schedules.FindRef(ProfileId);
	if (!Current || Current->bSaving || !Current->Blockers.IsEmpty() || (!Current->bPending && !Current->IsDue())) return;
	auto Active = Current->Session.Pin();
	if (!Active || !Active->IsOpen()) return;

	const bool bRequested = Current->bPending;
	Current->bPending = false;
	Current->bSaving = true;
	Current->bSubmitting = true;
	const TWeakObjectPtr<UESQLCheckpointSubsystem> WeakThis(this);
	auto Completed = [WeakThis, ProfileId, Current, bRequested](FESQLResult Answer, FESQLGeneration Generation)
	{
		auto* Self = WeakThis.Get();
		if (!Self || Self->Schedules.FindRef(ProfileId) != Current) return;
		Current->bSaving = false;
		// Only a synchronous admission refusal is safe to retry. Once accepted,
		// collection can already have committed and every start needs a terminal event.
		if (Current->bSubmitting && Answer.Status == EESQLStatus::Busy)
		{
			// A timed save is still due. As a request it would run although the game paused the timer meanwhile.
			Current->bPending |= bRequested;
			return;
		}
		Current->ResetTimer();
		auto Info = ESQL::Checkpoints::Describe(Current->Slot.Directory, Generation);
		if (!Answer.IsSuccess()) Info.Error = Answer.Message;
		Self->Notify(ProfileId, Answer.IsSuccess() ? EESQLCheckpointEvent::Saved : EESQLCheckpointEvent::Failed, Info, Answer.Message);
	};
	const int64 Ticket = Current->Slot.bSQLOnly
		? Active->SaveSlot(Current->Slot, {}, MoveTemp(Completed))
		: Active->SaveGameSlot(Current->Slot, PairedGames.FindRef(ProfileId).Get(), MoveTemp(Completed));
	Current->bSubmitting = false;
	if (Ticket)
		Notify(ProfileId, EESQLCheckpointEvent::Started, ESQL::Checkpoints::Describe(Current->Slot.Directory, {}), {});
}
