// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSubsystem.h"
#include "ESQLPIE.h"
#include "ESQLFormat.h"
#include "ESQLFileLayer.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "HAL/FileManager.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Messages/EFMessageSubsystem.h"
#include "Subsystems/EFSubsystems.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ESQLReady, "Extended.SQL.Ready");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ESQLClosed, "Extended.SQL.Closed");

namespace ESQL::Bundles
{
	static void Announce(UESQLSubsystem* Source, FGameplayTag Channel, const FString& ProfileId)
	{
		if (auto* Bus = Source->GetGameInstance()->GetSubsystem<UEFMessageSubsystem>())
		{
			FESQLSessionEvent Event;
			Event.ProfileId = ProfileId;
			Bus->PublishFrom(Source, Channel, Event);
		}
	}

	static FString SlotPath(const FString& Root, const FString& ProfileId, const FString& SlotId)
	{
		return FPaths::ConvertRelativePathToFull(Root / (TEXT("profile_") + ProfileId) / (TEXT("slot_") + SlotId + TEXT(".db")));
	}

	static FString SaveRoot()
	{
		return FPaths::ProjectSavedDir() / TEXT("ExtendedSQL/Bundles");
	}

	static FString ContentRoot(const FString& ProfileId)
	{
		const FString Authored = FPaths::ProjectContentDir() / TEXT("SQL");
		const FString Generated = FPaths::ProjectContentDir() / TEXT("ExtendedSQLGenerated");
		if (!ESQL::Format::ValidName(ProfileId) || FPaths::FileExists(Authored / ProfileId / TEXT("world.sql"))
			|| !FPaths::FileExists(Generated / ProfileId / TEXT("Manifest.json"))) return Authored;
		return Generated;
	}

	static bool IsGenerated(const FString& ContentRoot)
	{
		return FPaths::GetCleanFilename(ContentRoot).Equals(TEXT("ExtendedSQLGenerated"));
	}

	// Resolve once per open. A concurrent deployment can never mix SQL, schema and catalog revisions.
	static bool ResolveFolder(const FString& ContentRoot, const FString& Id, FString& Out)
	{
		Out = ContentRoot / Id;
		if (!IsGenerated(ContentRoot)) return true;
		FString Text, Profile, Generation;
		FEFJsonObject Manifest;
		if (!FFileHelper::LoadFileToString(Text, *(Out / TEXT("Manifest.json"))) ||
			!UEFJsonLibrary::ParseJsonObject(Text, Manifest) || !Manifest.IsValid() ||
			!Manifest.Object->TryGetStringField(TEXT("id"), Profile) || !Profile.Equals(Id)) return false;
		// Accept flat bundles from earlier releases. Never fall back to them for an invalid generation.
		if (!Manifest.Object->HasField(TEXT("generation"))) return true;
		if (!Manifest.Object->TryGetStringField(TEXT("generation"), Generation) ||
			!Generation.StartsWith(TEXT("g_"), ESearchCase::CaseSensitive) || Generation.Len() != 18) return false;
		for (int32 Index = 2; Index < Generation.Len(); ++Index)
		{
			const TCHAR Ch = Generation[Index];
			if (!(Ch >= '0' && Ch <= '9') && !(Ch >= 'a' && Ch <= 'f')) return false;
		}
		Out /= Generation;
		return true;
	}

	static bool UseInstancePath(const UGameInstance& Game, FString& Path)
	{
		// During startup or travel the game instance may already be PIE while its map is absent.
		const UWorld* World = Game.GetWorld();
		const FWorldContext* Context = Game.GetWorldContext();
		if ((World && World->WorldType == EWorldType::PIE) || (Context && Context->WorldType == EWorldType::PIE))
		{
			if (!Context || Context->PIEInstance == INDEX_NONE) return false;
			Path += FString::Printf(TEXT(".pie_%d"), Context->PIEInstance);
		}
		return true;
	}

	static bool ReadRelease(const FString& Root, FESQLRelease& Release)
	{
		const FString Seed = Root / TEXT("seed.sql");
		Release.Version = 1;
		const FString Schema = Root / (FPaths::FileExists(Root / TEXT("world.sql")) ? TEXT("world.sql") : TEXT("World.sql"));
		return FFileHelper::LoadFileToString(Release.Schema, *Schema) &&
			(!IFileManager::Get().FileExists(*Seed) || FFileHelper::LoadFileToString(Release.WorldSeed, *Seed));
	}

	static bool IsLatest(const FESQLRelease& Staged, TConstArrayView<FESQLRelease> History)
	{
		const auto& Latest = History.Last();
		return Latest.Version == History.Num() && Latest.WorldSeed.Equals(Staged.WorldSeed) &&
			Latest.Schema.Replace(TEXT("\r\n"),TEXT("\n")).Equals(Staged.Schema.Replace(TEXT("\r\n"),TEXT("\n")));
	}
}

void UESQLSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFMessageSubsystem>();
	FWorldDelegates::OnWorldTickStart.AddUObject(this, &UESQLSubsystem::OnWorldTick);
}

void UESQLSubsystem::Detach()
{
	if (UWorld* World = BoundWorld.Get()) World->OnPostTickDispatch().Remove(UpdateHandle);
	BoundWorld.Reset();
	UpdateHandle.Reset();
}

void UESQLSubsystem::Deinitialize()
{
	bClosing = true;
	FWorldDelegates::OnWorldTickStart.RemoveAll(this);
	Detach();
	TArray<FString> Ids;
	Sessions.GetKeys(Ids);
	for (const FString& Id : Ids) CloseSession(Id);
	Super::Deinitialize();
}

void UESQLSubsystem::OnWorldTick(UWorld* World, ELevelTick, float)
{
	if (World == BoundWorld.Get() || !World || World->GetGameInstance() != GetGameInstance()
		|| World != GetGameInstance()->GetWorld()) return;
	Detach();
	BoundWorld = World;
	UpdateHandle = World->OnPostTickDispatch().AddUObject(this, &UESQLSubsystem::UpdateSessions);
}

void UESQLSubsystem::UpdateSessions()
{
	// A completion may close another session or change the map.
	TArray<TSharedPtr<FESQLSession>, TInlineAllocator<4>> Active;
	for (const auto& Pair : Sessions) Active.Add(Pair.Value);
	for (const auto& Session : Active) Session->Update();
	AnnounceClosed();
}

bool UESQLSubsystem::SupportsSQLMemorySessions()
{
	return ESQL::FileLayer::IsRuntimeReady();
}

bool UESQLSubsystem::SupportsSQLNativeFiles()
{
	return ESQL::FileLayer::IsNativeReady();
}

FESQLResult UESQLSubsystem::OpenSession(const FESQLProfile& Profile, TSharedPtr<FESQLSession>& Out)
{
	return OpenConfigured(Profile, Out, {});
}

FESQLResult UESQLSubsystem::OpenMemoryProfile(const FString& ProfileId)
{
	return OpenBundle(ProfileId, {}, false, ESQL::Bundles::ContentRoot(ProfileId), {});
}

bool UESQLSubsystem::OpenDurableProfile(const FString& ProfileId, const FString& SlotId, FString& Error, bool bCreateIfMissing)
{
	const auto Result = OpenCheckedBundle(ProfileId, SlotId, bCreateIfMissing, nullptr);
	Error = Result.Message;
	return Result.IsSuccess();
}

FESQLResult UESQLSubsystem::OpenCheckedBundle(const FString& ProfileId, const FString& SlotId,
	bool bCreateIfMissing, FBundleCheck CheckBundle, TConstArrayView<FESQLRelease> History)
{
	if (SlotId.IsEmpty())
		return FESQLResult::Error(EESQLStatus::InvalidProfile, TEXT("A durable profile requires a slot ID."));
	return OpenBundle(ProfileId, SlotId, bCreateIfMissing, ESQL::Bundles::ContentRoot(ProfileId),
		ESQL::Bundles::SaveRoot(), false, CheckBundle, History);
}

FESQLResult UESQLSubsystem::ReadBundlePlan(const FString& ProfileId, FESQLWorldPlan& Out, TConstArrayView<FESQLRelease> History)
{
	FESQLProfile Profile;
	Profile.Id = ProfileId;
	Profile.Path = ESQL::Bundles::SlotPath(ESQL::Bundles::SaveRoot(), ProfileId, TEXT("plan"));
	Profile.Storage = EESQLStorage::Durable;
	Profile.bManagedWorld = true;
	Profile.OpenMode = EESQLOpenMode::OpenExisting;
	FESQLRelease Release;
	TArray<FContractSource> Sources;
	auto Result = ReadBundle(ESQL::Bundles::ContentRoot(ProfileId), Profile, Release, Sources);
	if (!Result.IsSuccess()) return Result;
	if (!History.IsEmpty() && !ESQL::Bundles::IsLatest(Release, History))
		return FESQLResult::Error(EESQLStatus::InvalidProfile, TEXT("Staged world schema or seed differs from the declared release."));
	FESQLWorldPlan Plan;
	Plan.ProfileId = ProfileId;
	Plan.MaxImageMB = Profile.MaxImageMB;
	Plan.CatalogPath = Profile.CatalogPath;
	if (History.IsEmpty()) Plan.Releases.Add(MoveTemp(Release));
	else Plan.Releases.Append(History.GetData(), History.Num());
	Out = MoveTemp(Plan);
	return {};
}

FString UESQLSubsystem::GetDurableProfilePath(const FString& ProfileId, const FString& SlotId) const
{
	if (!ESQL::Format::ValidName(ProfileId) || !ESQL::Format::ValidName(SlotId)) return {};
	FString Path = ESQL::Bundles::SlotPath(ESQL::Bundles::SaveRoot(), ProfileId, SlotId);
	if (!ESQL::Bundles::UseInstancePath(*GetGameInstance(), Path)) return {};
	return Path;
}

bool UESQLSubsystem::LoadBundleRelease(const FString& ProfileId, FESQLRelease& Release, FString& Error) const
{
	Release = {};
	Error.Reset();
	FString Folder;
	if (ESQL::Format::ValidName(ProfileId) && ESQL::Bundles::ResolveFolder(ESQL::Bundles::ContentRoot(ProfileId), ProfileId, Folder) &&
		ESQL::Bundles::ReadRelease(Folder, Release))
		return true;
	Release = {};
	Error = TEXT("Cannot read the bundled world schema or seed.");
	return false;
}

bool UESQLSubsystem::CloseProfile(const FString& ProfileId, FString& Error)
{
	const auto Result = CloseSession(ProfileId);
	Error = Result.Message;
	return Result.IsSuccess();
}

bool UESQLSubsystem::SwitchSQLSave(const FString& ProfileId, const FString& SlotId, FString& Error)
{
	const auto Result = OpenBundle(ProfileId, SlotId, false, ESQL::Bundles::ContentRoot(ProfileId),
		ESQL::Bundles::SaveRoot(), true);
	Error = Result.Message;
	return Result.IsSuccess();
}

FESQLResult UESQLSubsystem::ReadMemoryBundle(const FString& ProfileId, FESQLProfile& Out, TArray<FContractSource>& Contracts)
{
	FESQLProfile Profile;
	Profile.Id = ProfileId;
	FESQLRelease Release;
	TArray<FContractSource> Sources;
	auto Result = ReadBundle(ESQL::Bundles::ContentRoot(ProfileId), Profile, Release, Sources);
	if (Result.IsSuccess())
	{
		Out = MoveTemp(Profile);
		Contracts = MoveTemp(Sources);
	}
	return Result;
}

FESQLResult UESQLSubsystem::OpenBundle(const FString& ProfileId, const FString& SlotId, bool bCreateIfMissing,
	const FString& ContentRoot, const FString& SaveRoot, bool bSwitch, FBundleCheck CheckBundle, TConstArrayView<FESQLRelease> History)
{
	const bool bDurable = !SlotId.IsEmpty();
	const auto Invalid = [](FString Why) { return FESQLResult::Error(EESQLStatus::InvalidProfile, MoveTemp(Why)); };
	if ((bSwitch && (!bDurable || bCreateIfMissing)) || !ESQL::Format::ValidName(ProfileId) || (bDurable && !ESQL::Format::ValidName(SlotId)))
		return Invalid(TEXT("Invalid SQL profile or slot ID."));
	// A first open can create the slot directory and prepare a world before the session opens.
	if (bDurable && !ESQL::FileLayer::Register())
		return FESQLResult::Error(EESQLStatus::Unsupported, TEXT("Durable SQL bundles require native file storage."));
	FESQLProfile Profile;
	Profile.Id = ProfileId;
	if (bDurable)
	{
		Profile.Path = ESQL::Bundles::SlotPath(SaveRoot, ProfileId, SlotId);
		Profile.Storage = EESQLStorage::Durable;
		Profile.bManagedWorld = true;
		Profile.OpenMode = EESQLOpenMode::OpenExisting;
	}

	FESQLRelease Release;
	TArray<FContractSource> Sources;
	auto Loaded = ReadBundle(ContentRoot, Profile, Release, Sources);
	if (!Loaded.IsSuccess()) return Loaded;
	TSharedPtr<FESQLSession> Session;
	if (!History.IsEmpty())
	{
		if (!bDurable || !ESQL::Bundles::IsLatest(Release, History))
			return Invalid(TEXT("Staged world schema or seed differs from the declared release."));
		Profile.RequiredWorldVersion = History.Last().Version;
	}
	else History = MakeArrayView(&Release,1);
	if (!bDurable || !bCreateIfMissing) History = {};
	return OpenConfigured(Profile, Session, Sources, History, bSwitch, CheckBundle);
}

FESQLResult UESQLSubsystem::ReadBundle(const FString& ContentRoot, FESQLProfile& Profile,
	FESQLRelease& Release, TArray<FContractSource>& Sources)
{
	const FString ProfileId = Profile.Id;
	const auto Invalid = [](FString Why) { return FESQLResult::Error(EESQLStatus::InvalidProfile, MoveTemp(Why)); };
	if (!ESQL::Format::ValidName(ProfileId)) return Invalid(TEXT("Invalid SQL profile ID."));
	FString Root;
	if (!ESQL::Bundles::ResolveFolder(ContentRoot, ProfileId, Root))
		return Invalid(TEXT("Invalid generated catalog manifest."));
	const FString ProfilePath = Root / TEXT("profile.json");
	auto& Files = IFileManager::Get();
	if (ESQL::Bundles::IsGenerated(ContentRoot))
	{
		if (!Files.FileExists(*ProfilePath) || !Files.FileExists(*(Root / TEXT("contracts.txt"))))
			return Invalid(TEXT("Incomplete generated bundle. Rebuild the SQL catalog."));
		Profile.CatalogPath = FPaths::ConvertRelativePathToFull(Root / TEXT("Catalog.db"));
	}
	if (Files.FileExists(*ProfilePath))
	{
		FString Json;
		const auto Storage = Profile.Storage;
		if (!FFileHelper::LoadFileToString(Json, *ProfilePath) ||
			!FESQLProfile::FromJson(Json, TEXT("world"), Profile).IsSuccess() ||
			!Profile.Id.Equals(ProfileId) || Profile.Storage != Storage)
			return Invalid(TEXT("Invalid or mismatched world configuration in profile.json."));
	}

	if (!ESQL::Bundles::ReadRelease(Root, Release))
		return Invalid(TEXT("Cannot read the bundled world schema or seed."));
	if (Profile.Storage == EESQLStorage::Memory)
	{
		Profile.InitialSchema = MoveTemp(Release.Schema);
		// Like a durable world, a memory world checks references when its seed is complete. Rows can refer to later ones.
		if (!Release.WorldSeed.IsEmpty()) Profile.InitialSchema += TEXT("\n;\nPRAGMA defer_foreign_keys=ON;\n") + Release.WorldSeed;
	}

	// Use an explicit allowlist so the same contracts load from loose files and packaged UFS.
	TArray<FString> Names;
	const FString ListPath = Root / TEXT("contracts.txt");
	if (Files.FileExists(*ListPath))
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *ListPath)) return Invalid(TEXT("Cannot read contracts.txt."));
		for (FString& Line : Lines)
		{
			Line.TrimStartAndEndInline();
			if (Line.IsEmpty() || Line.StartsWith(TEXT("#"))) continue;
			if (!ESQL::Format::ValidName(Line) || Names.Contains(Line) || Names.Num() >= 1024)
				return Invalid(TEXT("Expected up to 1024 unique contract basenames in contracts.txt."));
			Names.Add(MoveTemp(Line));
		}
	}
	else
	{
		// Preserve the original one-query bundles and their optional command.
		Names.Add(TEXT("query"));
		if (Files.FileExists(*(Root / TEXT("command.sql"))) || Files.FileExists(*(Root / TEXT("command.contract.json"))))
			Names.Add(TEXT("command"));
	}
	for (const FString& Name : Names)
	{
		auto& Source = Sources.AddDefaulted_GetRef();
		if (!FFileHelper::LoadFileToString(Source.Sql, *(Root / (Name + TEXT(".sql")))) ||
			!FFileHelper::LoadFileToString(Source.Json, *(Root / (Name + TEXT(".contract.json")))))
			return Invalid(TEXT("Incomplete SQL and contract pair for ") + Name);
	}
	return {};
}

FESQLResult UESQLSubsystem::OpenConfigured(const FESQLProfile& Profile, TSharedPtr<FESQLSession>& Out,
	TConstArrayView<FContractSource> Sources, TConstArrayView<FESQLRelease> Initial, bool bSwitch, FBundleCheck CheckBundle)
{
	check(IsInGameThread());
	// Listeners open worlds too, even this one. Decide only after they have run.
	AnnounceClosed();
	if (bClosing) return FESQLResult::Error(EESQLStatus::Closed, TEXT("Game instance is closing."));
	const auto Previous = Sessions.FindRef(Profile.Id);
	if (Switching.Contains(Profile.Id) || (Previous && !bSwitch))
		return FESQLResult::Error(EESQLStatus::InUse, TEXT("This profile is open, closing or switching slots."));
	if (Closing.Contains(Profile.Id))
		return FESQLResult::Error(EESQLStatus::Busy, TEXT("The closed world still answers its callers. Open the next one after this update or on Extended.SQL.Closed."));
	if (bSwitch && (!Previous || !Previous->GetId().Equals(Profile.Id) || !Previous->IsDurableAuthority() ||
		!Previous->CanSwitchSave()))
		return FESQLResult::Error(EESQLStatus::Busy, TEXT("Switching requires an idle, open durable world."));
	if (bSwitch) Switching.Add(Profile.Id);
	ON_SCOPE_EXIT
	{
		if (bSwitch)
		{
			Switching.Remove(Profile.Id);
			// A collector or lifecycle observer may have triggered shutdown while close was guarded.
			if (bClosing && Sessions.Contains(Profile.Id)) CloseSession(Profile.Id);
		}
	};
	FESQLProfile Local = Profile;
	const UWorld* World = GetGameInstance()->GetWorld();
	if (World && World->GetNetMode() == NM_Client && Profile.Role == EESQLRole::Authority)
		return FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("A guest cannot own a world writer."));
	if (Profile.Storage == EESQLStorage::Durable && !ESQL::Bundles::UseInstancePath(*GetGameInstance(), Local.Path))
		return FESQLResult::Error(EESQLStatus::InvalidProfile, TEXT("PIE instance unavailable."));
	// Resolve the authority and PIE path before deciding whether this is a new slot.
	if (!Initial.IsEmpty() && !IFileManager::Get().FileExists(*Local.Path))
	{
		if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(Local.Path), true))
			return FESQLResult::Error(EESQLStatus::StorageFailed, TEXT("Cannot create the bundled profile directory."));
		FESQLWorldPlan Plan;
		Plan.ProfileId = Local.Id;
		Plan.MaxImageMB = Local.MaxImageMB;
		Plan.CatalogPath = Local.CatalogPath;
		Plan.Releases.Append(Initial.GetData(),Initial.Num());
		FESQLUpgradeReport Meta;
		auto Created = FESQLWorld::Prepare(Plan, {}, Local.Path, Meta);
		if (!Created.IsSuccess()) return Created;
	}
	FESQLResult Result = FESQLSession::Open(Local, Out);
	if (!Result.IsSuccess()) return Result;
	for (const auto& Source : Sources)
	{
		Result = Out->LoadContract(Source.Sql, Source.Json);
		if (!Result.IsSuccess())
		{
			Out->Close();
			Out.Reset();
			return Result;
		}
	}
	if (CheckBundle)
	{
		Result = CheckBundle(*Out);
		if (!Result.IsSuccess())
		{
			Out->Close();
			Out.Reset();
			return Result;
		}
	}
	if (bSwitch)
	{
		// Open already verified identity, integrity and resident data. Check relationships on the same
		// locked candidate before invoking any collectors on the active world. A query budget would refuse
		// every save past a few thousand linked rows.
		if (!Out->CheckForeignKeys())
			Result = FESQLResult::Error(EESQLStatus::Constraint, TEXT("The selected save has broken foreign keys."));
		if (Result.IsSuccess()) Result = Out->Suspend();
		if (Result.IsSuccess()) Result = Previous->Suspend();
		if (bClosing) Result = FESQLResult::Error(EESQLStatus::Closed, TEXT("Game instance closed during save collection."));
		if (!Result.IsSuccess())
		{
			Out->Close();
			Out.Reset();
			return Result;
		}
		// The last flush succeeded. Close cannot retry collection, and observers see Closed before Ready.
		Previous->OnCollect().Clear();
		Sessions.Remove(Profile.Id);
		const auto Closed = Previous->Close();
		if (!Closed.IsSuccess()) Result.Message = TEXT("Switched save. Prior session cleanup failed. ") + Closed.Message;
		ESQL::Bundles::Announce(this, TAG_ESQLClosed, Profile.Id);
		if (bClosing)
		{
			Out->Close();
			Out.Reset();
			return FESQLResult::Error(EESQLStatus::Closed, TEXT("Game instance closed during slot switch."));
		}
	}
	Out->MessageContext = this;
	Sessions.Add(Profile.Id, Out);
#if WITH_EDITOR
	const FWorldContext* Context = GetGameInstance()->GetWorldContext();
	if (Context && Context->WorldType == EWorldType::PIE && Context->PIEInstance != INDEX_NONE)
		FESQLPIE::Register(*Out, Local, Context->PIEInstance);
#endif
	ESQL::Bundles::Announce(this, TAG_ESQLReady, Profile.Id);
	return Result;
}

bool UESQLSubsystem::GetSQLReceiptScope(UObject* WorldContextObject, const FString& ProfileId, FString& WorldId, int64& Epoch)
{
	const auto Active = FindOpenSession(WorldContextObject, ProfileId);
	const bool bManaged = Active && Active->IsManagedAuthority();
	WorldId = bManaged ? Active->GetWorldId() : FString();
	Epoch = bManaged ? Active->GetWorldEpoch() : 0;
	return bManaged;
}

TSharedPtr<FESQLSession> UESQLSubsystem::FindSession(const FString& ProfileId) const
{
	check(IsInGameThread());
	return Sessions.FindRef(ProfileId);
}

TSharedPtr<FESQLSession> UESQLSubsystem::FindOpenSession(UObject* Context, const FString& ProfileId)
{
	auto* Owner = EF::GetGameInstanceSubsystem<UESQLSubsystem>(Context);
	const auto Active = Owner ? Owner->FindSession(ProfileId) : nullptr;
	return Active && Active->IsOpen() && Active->GetId().Equals(ProfileId) ? Active : nullptr;
}

#if WITH_EDITOR
void UESQLSubsystem::GetPlaySessions(TArray<TSharedPtr<FESQLSession>>& Out) const
{
	check(IsInGameThread());
	Out.Reset();
	const FWorldContext* Context = GetGameInstance()->GetWorldContext();
	if (!Context || Context->WorldType != EWorldType::PIE) return;
	Sessions.GenerateValueArray(Out);
	for (const auto& Weak : Shown)
		if (const auto Session = Weak.Pin(); Session && Session->IsOpen()) Out.Add(Session);
}

void UESQLSubsystem::ShowPlaySession(const TSharedRef<FESQLSession>& Session, EESQLRole Role)
{
	const FWorldContext* Context = GetGameInstance()->GetWorldContext();
	if (!Context || Context->WorldType != EWorldType::PIE || Context->PIEInstance == INDEX_NONE) return;
	FESQLProfile Profile;
	Profile.Id = Session->GetId();
	Profile.Role = Role;
	FESQLPIE::Register(*Session, Profile, Context->PIEInstance);
	Shown.RemoveAll([](const TWeakPtr<FESQLSession>& Weak){ return !Weak.IsValid(); });
	Shown.AddUnique(Session);
}
#endif

FESQLResult UESQLSubsystem::CloseSession(const FString& ProfileId)
{
	check(IsInGameThread());
	if (Switching.Contains(ProfileId)) return FESQLResult::Error(EESQLStatus::Busy, TEXT("This profile is already closing or switching slots."));
	TSharedPtr<FESQLSession> Session;
	if (!Sessions.RemoveAndCopyValue(ProfileId, Session))
		return FESQLResult::Error(EESQLStatus::Closed, TEXT("No session for this profile."));
	// Closing delivers what is left. A caller that opens the next world in its reply would put the others into it.
	Switching.Add(ProfileId);
	FESQLResult Result = Session->Close();
	Switching.Remove(ProfileId);
	// Refused inside a collection. An open session that nobody can find would keep its file until the game ends.
	if (Session->IsOpen() && !Result.IsSuccess()) Sessions.Add(ProfileId, Session);
	// Closed by one of its own callbacks. The others still run, and they find their session by profile ID. Hold back the
	// next world and the message until the last of them has returned.
	else Closing.Add(Session->GetId(), Session);
	AnnounceClosed();
	return Result;
}

void UESQLSubsystem::AnnounceClosed()
{
	// One by one. A listener can open the next world of another profile, whose own message has to come first.
	TArray<FString> Ids;
	Closing.GetKeys(Ids);
	for (const FString& Id : Ids)
	{
		const auto* Found = Closing.Find(Id);
		const auto Last = Found ? Found->Pin() : nullptr;
		if (!Found || (Last && !Last->HasEnded())) continue;
		Closing.Remove(Id);
		ESQL::Bundles::Announce(this, TAG_ESQLClosed, Id);
	}
}
