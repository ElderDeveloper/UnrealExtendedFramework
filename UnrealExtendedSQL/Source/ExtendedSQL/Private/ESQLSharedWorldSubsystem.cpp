// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSharedWorldSubsystem.h"

#include "ESQLFormat.h"
#include "ESQLStorageInternal.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/SaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"

struct UESQLSharedWorldSubsystem::FEntry
{
	FString SharedId;
	TSharedPtr<FESQLSharedWorld> World;
	FESQLSharedOpened Opened;
	FString Message;
};

void UESQLSharedWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UESQLSubsystem>();
}

void UESQLSharedWorldSubsystem::Deinitialize()
{
	// Nothing gets stored from here on. The local file keeps everything for the next start.
	const auto Ending = MoveTemp(Entries);
	Entries.Reset();
	PairedGames.Reset();
	Methods.Reset();
	MakeHosting = {};
	Super::Deinitialize();
}

void UESQLSharedWorldSubsystem::SetHosting(FHostingFactory Factory)
{
	check(IsInGameThread());
	MakeHosting = MoveTemp(Factory);
	Methods.Reset();
}

void UESQLSharedWorldSubsystem::SetStorage(FStorageFactory Factory, int32 KeepCopies)
{
	SetHosting([Factory = MoveTemp(Factory), KeepCopies](const FString& SharedId) -> TSharedPtr<IESQLSharedHosting>
	{
		const auto Storage = Factory ? Factory(SharedId) : nullptr;
		return Storage ? MakeShared<FESQLStorageHosting>(Storage.ToSharedRef(), KeepCopies).ToSharedPtr() : nullptr;
	});
}

void UESQLSharedWorldSubsystem::UseSharedWorldFolder(const FString& Folder)
{
	SetStorage([Root = FPaths::ConvertRelativePathToFull(Folder)](const FString& SharedId) -> TSharedPtr<IESQLSharedStorage>
	{
		return MakeShared<FESQLFolderStorage>(Root / (TEXT("shared_") + FPaths::MakeValidFileName(SharedId, '_')));
	});
}

TSharedPtr<IESQLSharedHosting> UESQLSharedWorldSubsystem::FindHosting(const FString& SharedId)
{
	auto Found = Methods.FindRef(SharedId);
	if (!Found && MakeHosting && !SharedId.IsEmpty())
	{
		Found = MakeHosting(SharedId);
		if (Found) Methods.Add(SharedId, Found);
	}
	return Found;
}

FESQLResult UESQLSharedWorldSubsystem::Open(const FESQLSharedWorldSetup& Setup, UESQLSubsystem::FBundleCheck CheckBundle)
{
	check(IsInGameThread());
	const auto Refuse = [](EESQLStatus Status, const TCHAR* Why) { return FESQLResult::Error(Status, Why); };
	auto* Owner = GetGameInstance()->GetSubsystem<UESQLSubsystem>();
	const FString ProfileId = Setup.ProfileId;
	if (const auto Entry = Entries.FindRef(ProfileId); Entry && Entry->World->GetPhase() != EESQLSharedPhase::Idle &&
		Entry->World->GetPhase() != EESQLSharedPhase::Lost)
		return Refuse(EESQLStatus::Busy, TEXT("A shared world of this profile is opening, open or still being stored."));
	if (!Owner || Owner->FindSession(ProfileId)) return Refuse(EESQLStatus::Busy, TEXT("Close the open world of this profile first."));
	const UWorld* World = GetGameInstance()->GetWorld();
	if (World && World->GetNetMode() == NM_Client) return Refuse(EESQLStatus::AccessDenied, TEXT("Leave the session of the other host first."));
	if (Setup.PlayerId.IsEmpty()) return Refuse(EESQLStatus::InvalidArgument, TEXT("Sign in before opening a shared world."));
	const auto Hosting = FindHosting(Setup.SharedId);
	if (!Hosting) return Refuse(EESQLStatus::Unsupported, TEXT("No storage for shared worlds. See SetStorage."));

	FESQLSharedOptions Options;
	auto Result = UESQLSubsystem::ReadBundlePlan(ProfileId, Options.Plan, Setup.Releases);
	if (!Result.IsSuccess()) return Result;
	Options.Plan.Players = Setup.Players;
	// The world files are slots of the profile, so that the SQL subsystem can open them like any other.
	const FTCHARToUTF8 Identity(*(Setup.SharedId + TEXT("|") + Setup.PlayerId));
	const FString Stem = TEXT("shared_") + ESQL::World::Fingerprint(Identity.Get(), Identity.Length()).Left(16).ToLower() + TEXT("_");
	const FString Example = Owner->GetDurableProfilePath(ProfileId, Stem + TEXT("x"));
	const int32 End = Example.Find(TEXT("x.db"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
	if (End == INDEX_NONE) return Refuse(EESQLStatus::InvalidProfile, TEXT("Invalid SQL profile, or its PIE instance is not ready."));
	Options.Directory = FPaths::GetPath(Example);
	Options.Prefix = TEXT("slot_") + Stem;
	Options.Suffix = Example.Mid(End + 4);
	Options.HostId = Setup.PlayerId;
	Options.HostName = Setup.PlayerName;
	Options.Join = Setup.Join;
	Options.SaveSeconds = Setup.SaveSeconds;
	Options.LeaseSeconds = Setup.LeaseSeconds;
	Options.MaxBytes = FMath::Clamp(Setup.MaxMB, 1, 256) * 1024 * 1024;
	const TWeakObjectPtr<UESQLSharedWorldSubsystem> Weak(this);
	Options.Open = [Weak, ProfileId, CheckBundle, Releases = Setup.Releases](const FESQLProfile& Profile, TSharedPtr<FESQLSession>& Out)
	{
		auto* Self = Weak.Get();
		auto* SQL = Self ? Self->GetGameInstance()->GetSubsystem<UESQLSubsystem>() : nullptr;
		if (!SQL) return FESQLResult::Error(EESQLStatus::Closed, TEXT("Game instance is closing."));
		const FString Slot = FPaths::GetBaseFilename(Profile.Path).RightChop(5);
		const auto Opened = SQL->OpenCheckedBundle(ProfileId, Slot, false, CheckBundle, Releases);
		if (Opened.IsSuccess()) Out = SQL->FindSession(ProfileId);
		return Opened;
	};
	Options.Close = [Weak, ProfileId](FESQLSession& Session)
	{
		auto* Self = Weak.Get();
		auto* SQL = Self ? Self->GetGameInstance()->GetSubsystem<UESQLSubsystem>() : nullptr;
		return SQL && SQL->FindSession(ProfileId).Get() == &Session ? SQL->CloseSession(ProfileId) : Session.Close();
	};
	PairedGames.Remove(ProfileId);
	if (Setup.PairedSaveGame)
	{
		PairedGames.Add(ProfileId, Setup.PairedSaveGame);
		Options.Game = [Weak, ProfileId]() -> USaveGame*
		{
			const auto* Self = Weak.Get();
			return Self ? Self->PairedGames.FindRef(ProfileId).Get() : nullptr;
		};
	}

	const auto Entry = MakeShared<FEntry>();
	Entry->SharedId = Setup.SharedId;
	Entry->World = MakeShared<FESQLSharedWorld>(Hosting.ToSharedRef(), MoveTemp(Options));
	Entries.Add(ProfileId, Entry);
	const TWeakPtr<FEntry> WeakEntry = Entry;
	const auto Notify = [this, ProfileId, WeakEntry](EESQLSharedEvent Event, const FESQLResult& Why)
	{
		const auto Current = WeakEntry.Pin();
		if (!Current || Entries.FindRef(ProfileId) != Current) return;
		Current->Message = Why.Message;
		FESQLSharedWorldInfo Info;
		GetSharedWorld(ProfileId, Info);
		OnSharedWorldChangedNative.Broadcast(Event, Info);
		OnSharedWorldChanged.Broadcast(Event, Info);
	};
	Entry->World->OnEvent().AddWeakLambda(this, [Notify](EESQLSharedEvent Event, const FESQLResult& Why)
	{
		// Every opening gets its answer below, also one that is refused at once.
		if (Event != EESQLSharedEvent::Opened && Event != EESQLSharedEvent::OpenFailed) Notify(Event, Why);
	});
	FESQLSharedOpen Request;
	Request.TakeOver = Setup.TakeOver;
	Request.bCreateIfMissing = Setup.bCreateIfMissing;
	Request.Copy = Setup.Copy;
	Request.SourcePath = Setup.SourcePath;
	Entry->World->Open(Request, [Weak, WeakEntry, Notify](FESQLSharedOpened Opened)
	{
		const auto Current = WeakEntry.Pin();
		if (!Current || !Weak.IsValid()) return;
		const FESQLResult Why = Opened.Result;
		Current->Opened = MoveTemp(Opened);
		Notify(Why.IsSuccess() ? EESQLSharedEvent::Opened : EESQLSharedEvent::OpenFailed, Why);
	});
	return {};
}

bool UESQLSharedWorldSubsystem::OpenSharedWorld(const FESQLSharedWorldSetup& Setup, FString& Error)
{
	const auto Result = Open(Setup);
	Error = Result.Message;
	return Result.IsSuccess();
}

TSharedPtr<FESQLSharedWorld> UESQLSharedWorldSubsystem::FindSharedWorld(const FString& ProfileId) const
{
	const auto Entry = Entries.FindRef(ProfileId);
	return Entry ? Entry->World : nullptr;
}

bool UESQLSharedWorldSubsystem::SaveSharedWorld(const FString& ProfileId)
{
	const auto World = FindSharedWorld(ProfileId);
	if (!World || World->GetPhase() != EESQLSharedPhase::Hosting) return false;
	World->Save();
	return true;
}

bool UESQLSharedWorldSubsystem::LeaveSharedWorld(const FString& ProfileId)
{
	const auto World = FindSharedWorld(ProfileId);
	const auto Phase = World ? World->GetPhase() : EESQLSharedPhase::Idle;
	if (Phase == EESQLSharedPhase::Idle) return false;
	if (Phase == EESQLSharedPhase::Hosting || Phase == EESQLSharedPhase::Leaving) World->Leave();
	else
	{
		// Nothing to store. A host that was replaced still has its session.
		auto* Owner = GetGameInstance()->GetSubsystem<UESQLSubsystem>();
		if (Owner && Phase == EESQLSharedPhase::Lost) Owner->CloseSession(ProfileId);
		World->Stop();
	}
	return true;
}

bool UESQLSharedWorldSubsystem::SetSharedWorldJoin(const FString& ProfileId, const FString& Join)
{
	const auto World = FindSharedWorld(ProfileId);
	return World && World->SetJoin(Join);
}

bool UESQLSharedWorldSubsystem::GetSharedWorld(const FString& ProfileId, FESQLSharedWorldInfo& Info) const
{
	Info = {};
	const auto Entry = Entries.FindRef(ProfileId);
	if (!Entry) return false;
	const auto& Opened = Entry->Opened;
	Info.ProfileId = ProfileId;
	Info.SharedId = Entry->SharedId;
	Info.Phase = Entry->World->GetPhase();
	Info.State = Entry->World->GetState();
	Info.bHostedByOther = Entry->World->IsHostedByOther();
	Info.bCreated = Opened.bCreated;
	Info.bResumed = Opened.bResumed;
	Info.bUpdated = Opened.bUpdated;
	Info.Leftovers = Opened.Leftovers;
	Info.SecondsSinceContact = Entry->World->GetSecondsSinceContact();
	Info.Message = Entry->Message;
	return true;
}

USaveGame* UESQLSharedWorldSubsystem::LoadSharedWorldObject(const FString& ProfileId, TSubclassOf<USaveGame> ExpectedClass)
{
	const auto Entry = Entries.FindRef(ProfileId);
	if (!Entry || !ExpectedClass || Entry->Opened.PairedData.IsEmpty()) return nullptr;
	auto* Object = UGameplayStatics::LoadGameFromMemory(Entry->Opened.PairedData);
	return Object && Object->IsA(ExpectedClass) ? Object : nullptr;
}

bool UESQLSharedWorldSubsystem::RemoveSharedWorldLeftover(const FString& ProfileId, const FString& Path)
{
	const auto Entry = Entries.FindRef(ProfileId);
	if (!Entry || !Entry->World->RemoveLeftover(Path)) return false;
	Entry->Opened.Leftovers.Remove(Path);
	return true;
}

bool UESQLSharedWorldSubsystem::LookAtSharedWorld(const FString& SharedId)
{
	check(IsInGameThread());
	const auto Hosting = FindHosting(SharedId);
	if (!Hosting) return false;
	Hosting->Look([Weak = TWeakObjectPtr<UESQLSharedWorldSubsystem>(this), SharedId](FESQLSharedReply Reply)
	{
		auto* Self = Weak.Get();
		if (!Self) return;
		Self->OnSharedWorldSeenNative.Broadcast(SharedId, Reply);
		Self->OnSharedWorldSeen.Broadcast(SharedId, Reply.State, Reply.Result.Message);
	});
	return true;
}
