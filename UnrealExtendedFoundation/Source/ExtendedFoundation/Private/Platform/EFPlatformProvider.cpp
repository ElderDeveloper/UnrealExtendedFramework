// Copyright Moon Punch Games. All Rights Reserved.

#include "Platform/EFPlatformProvider.h"

#include "Engine/GameInstance.h"
#include "Platform/EFLobbySubsystem.h"
#include "Platform/EFPlatformCatalog.h"
#include "Platform/EFPlatformMessages.h"
#include "Platform/EFPlatformSettings.h"
#include "Platform/EFPlatformSubsystem.h"
#include "Subsystems/SubsystemCollection.h"

namespace EFPlatformMessages
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ProvidersChanged, "Extended.Platform.ProvidersChanged", "A provider joined or left the registry.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(MatchFound, "Extended.Platform.MatchFound", "A provider found a match. Read connection details from that provider.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(OverlayChanged, "Extended.Platform.OverlayChanged", "A store overlay opened or closed on this game instance.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StatsSubmitted, "Extended.Platform.StatsSubmitted", "The primary provider accepted a batch of stat updates.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AchievementProgressSubmitted, "Extended.Platform.AchievementProgressSubmitted", "The primary provider accepted progress below the unlock threshold.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LobbyOwnerChanged, "Extended.Platform.Lobby.OwnerChanged", "The current lobby transferred ownership.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LobbyMemberUpdated, "Extended.Platform.Lobby.MemberUpdated", "A current member changed their name or attributes.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LobbyUpdated, "Extended.Platform.Lobby.Updated", "The current lobby settings changed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LobbyInviteReceived, "Extended.Platform.Lobby.InviteReceived", "A valid invitation arrived for another lobby.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AchievementUnlocked, "Extended.Platform.AchievementUnlocked", "An achievement was unlocked through the Extended platform layer.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ScoreSubmitted, "Extended.Platform.ScoreSubmitted", "A leaderboard score was submitted through the Extended platform layer.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LobbyEntered, "Extended.Platform.Lobby.Entered", "The local user created or joined a lobby.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LobbyLeft, "Extended.Platform.Lobby.Left", "The local user is no longer in their lobby.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LobbyMemberJoined, "Extended.Platform.Lobby.MemberJoined", "Another player joined the local user's lobby.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LobbyMemberLeft, "Extended.Platform.Lobby.MemberLeft", "Another player is no longer in the local user's lobby.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LobbyServerAnnounced, "Extended.Platform.Lobby.ServerAnnounced", "The lobby's owner announced a game server for the members to join.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LobbyInviteAccepted, "Extended.Platform.Lobby.InviteAccepted", "The local user accepted a lobby invite in the store's own UI.");
}

const TCHAR* EFPlatform::FeatureToString(EEFPlatformFeature Feature)
{
	switch (Feature)
	{
	case EEFPlatformFeature::Achievements: return TEXT("Achievements");
	case EEFPlatformFeature::Stats:        return TEXT("Stats");
	case EEFPlatformFeature::Leaderboards: return TEXT("Leaderboards");
	case EEFPlatformFeature::CloudStorage: return TEXT("CloudStorage");
	case EEFPlatformFeature::Presence:     return TEXT("Presence");
	case EEFPlatformFeature::Lobbies:      return TEXT("Lobbies");
	default:                               return TEXT("Unknown");
	}
}

TConstArrayView<EEFPlatformFeature> EFPlatform::AllFeatures()
{
	static const EEFPlatformFeature Features[] =
	{
		EEFPlatformFeature::Achievements,
		EEFPlatformFeature::Stats,
		EEFPlatformFeature::Leaderboards,
		EEFPlatformFeature::CloudStorage,
		EEFPlatformFeature::Presence,
		EEFPlatformFeature::Lobbies
	};
	return MakeArrayView(Features);
}

// UEFPlatformProviderSubsystem

namespace EFPlatformProviderPrivate
{
	UEFLobbySubsystem* GetLobbies(const UEFPlatformProviderSubsystem& Provider)
	{
		return Provider.GetGameInstance() ? Provider.GetGameInstance()->GetSubsystem<UEFLobbySubsystem>() : nullptr;
	}
}

void UEFPlatformProviderSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (UEFPlatformSubsystem* Platform = Collection.InitializeDependency<UEFPlatformSubsystem>())
	{
		Platform->RegisterProvider(this);
	}
	// A game started from an invite has the invite before anything else happens; the lobby subsystem must be there to keep it.
	Collection.InitializeDependency<UEFLobbySubsystem>();
}

void UEFPlatformProviderSubsystem::Deinitialize()
{
	if (UEFLobbySubsystem* Lobbies = EFPlatformProviderPrivate::GetLobbies(*this))
	{
		Lobbies->HandleProviderShutdown(*this);
	}
	if (UEFPlatformSubsystem* Platform = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFPlatformSubsystem>() : nullptr)
	{
		Platform->UnregisterProvider(this);
	}
	Super::Deinitialize();
}

FEFPlatformUser UEFPlatformProviderSubsystem::GetLocalUser() const
{
	FEFPlatformUser User;
	User.Provider = GetProviderName();
	return User;
}

bool UEFPlatformProviderSubsystem::IsAnyFeatureAvailable() const
{
	for (const EEFPlatformFeature Feature : EFPlatform::AllFeatures())
	{
		if (IsFeatureAvailable(Feature))
		{
			return true;
		}
	}
	return false;
}

FEFResult UEFPlatformProviderSubsystem::NotSupported(const TCHAR* Operation) const
{
	return FEFResult::Failure(GetProviderName(), EFResultCodes::NotAvailable, FString::Printf(TEXT("%s is not supported by the %s provider."), Operation, *GetProviderName().ToString()));
}

void UEFPlatformProviderSubsystem::UnlockAchievement(const FString& AchievementId, FOnResult OnDone)
{
	OnDone(NotSupported(TEXT("UnlockAchievement")));
}

void UEFPlatformProviderSubsystem::SetAchievementProgress(const FString& AchievementId, float Progress, FOnResult OnDone)
{
	if (Progress >= 1.f)
	{
		UnlockAchievement(AchievementId, MoveTemp(OnDone));
		return;
	}
	OnDone(NotSupported(TEXT("Partial achievement progress")));
}

void UEFPlatformProviderSubsystem::QueryAchievements(FOnAchievements OnDone)
{
	OnDone(NotSupported(TEXT("QueryAchievements")), TArray<FEFAchievementState>());
}

void UEFPlatformProviderSubsystem::UpdateStats(const TArray<FEFStatUpdate>& Updates, FOnResult OnDone)
{
	OnDone(NotSupported(TEXT("UpdateStats")));
}

void UEFPlatformProviderSubsystem::QueryStats(const TArray<FString>& StatIds, FOnStats OnDone)
{
	OnDone(NotSupported(TEXT("QueryStats")), TArray<FEFStatValue>());
}

void UEFPlatformProviderSubsystem::SubmitScore(const FString& LeaderboardId, int64 Score, FOnResult OnDone)
{
	OnDone(NotSupported(TEXT("SubmitScore")));
}

void UEFPlatformProviderSubsystem::QueryLeaderboard(const FString& LeaderboardId, EEFLeaderboardRange Range, int32 Count, FOnLeaderboard OnDone)
{
	OnDone(NotSupported(TEXT("QueryLeaderboard")), TArray<FEFLeaderboardEntry>());
}

void UEFPlatformProviderSubsystem::WriteCloudFile(const FString& FileName, const TArray<uint8>& Data, FOnResult OnDone)
{
	OnDone(NotSupported(TEXT("WriteCloudFile")));
}

FEFResult UEFPlatformProviderSubsystem::WriteCloudFileNow(const FString& FileName, const TArray<uint8>& Data)
{
	return NotSupported(TEXT("WriteCloudFileNow"));
}

void UEFPlatformProviderSubsystem::ReadCloudFile(const FString& FileName, FOnCloudFile OnDone)
{
	OnDone(NotSupported(TEXT("ReadCloudFile")), TArray<uint8>());
}

void UEFPlatformProviderSubsystem::DeleteCloudFile(const FString& FileName, FOnResult OnDone)
{
	OnDone(NotSupported(TEXT("DeleteCloudFile")));
}

void UEFPlatformProviderSubsystem::ListCloudFiles(FOnCloudFiles OnDone)
{
	OnDone(NotSupported(TEXT("ListCloudFiles")), TArray<FEFCloudFileInfo>());
}

void UEFPlatformProviderSubsystem::SetPresence(const FString& Status, const TMap<FString, FString>& Properties, FOnResult OnDone)
{
	OnDone(NotSupported(TEXT("SetPresence")));
}

// Lobbies

void UEFPlatformProviderSubsystem::CreateLobby(const FEFLobbySettings& Settings, FOnLobby OnDone)
{
	OnDone(NotSupported(TEXT("CreateLobby")), FEFLobbyInfo());
}

void UEFPlatformProviderSubsystem::FindLobbies(const FEFLobbySearch& Search, FOnLobbies OnDone)
{
	OnDone(NotSupported(TEXT("FindLobbies")), TArray<FEFLobbyInfo>());
}

void UEFPlatformProviderSubsystem::QueryLobby(const FString& LobbyId, FOnLobby OnDone)
{
	OnDone(NotSupported(TEXT("QueryLobby")), FEFLobbyInfo());
}

void UEFPlatformProviderSubsystem::JoinLobby(const FString& LobbyId, FOnLobby OnDone)
{
	OnDone(NotSupported(TEXT("JoinLobby")), FEFLobbyInfo());
}

void UEFPlatformProviderSubsystem::LeaveLobby(const FString& LobbyId, FOnResult OnDone)
{
	OnDone(NotSupported(TEXT("LeaveLobby")));
}

void UEFPlatformProviderSubsystem::UpdateLobby(const FString& LobbyId, const FEFLobbyUpdate& Update, FOnResult OnDone)
{
	OnDone(NotSupported(TEXT("UpdateLobby")));
}

void UEFPlatformProviderSubsystem::SetLobbyMemberAttributes(const FString& LobbyId, const TMap<FString, FString>& Attributes, FOnResult OnDone)
{
	OnDone(NotSupported(TEXT("SetLobbyMemberAttributes")));
}

void UEFPlatformProviderSubsystem::KickLobbyMember(const FString& LobbyId, const FString& UserId, FOnResult OnDone)
{
	OnDone(NotSupported(TEXT("KickLobbyMember")));
}

void UEFPlatformProviderSubsystem::PromoteLobbyMember(const FString& LobbyId, const FString& UserId, FOnResult OnDone)
{
	OnDone(NotSupported(TEXT("PromoteLobbyMember")));
}

void UEFPlatformProviderSubsystem::InviteToLobby(const FString& LobbyId, const FString& UserId, FOnResult OnDone)
{
	OnDone(NotSupported(TEXT("InviteToLobby")));
}

void UEFPlatformProviderSubsystem::ShowLobbyInviteUI(const FString& LobbyId, FOnResult OnDone)
{
	OnDone(NotSupported(TEXT("ShowLobbyInviteUI")));
}

void UEFPlatformProviderSubsystem::NotifyLobbyChanged(const FString& LobbyId)
{
	if (UEFLobbySubsystem* Lobbies = EFPlatformProviderPrivate::GetLobbies(*this))
	{
		Lobbies->HandleLobbyChanged(FEFLobbyId(GetProviderName(), LobbyId));
	}
}

void UEFPlatformProviderSubsystem::NotifyLobbyMemberLeft(const FString& LobbyId, const FString& UserId, EEFLobbyLeaveReason Reason)
{
	if (UEFLobbySubsystem* Lobbies = EFPlatformProviderPrivate::GetLobbies(*this))
	{
		Lobbies->HandleLobbyMemberLeft(FEFLobbyId(GetProviderName(), LobbyId), UserId, Reason);
	}
}

void UEFPlatformProviderSubsystem::NotifyLobbyEnded(const FString& LobbyId, EEFLobbyLeaveReason Reason)
{
	if (UEFLobbySubsystem* Lobbies = EFPlatformProviderPrivate::GetLobbies(*this))
	{
		Lobbies->HandleLobbyEnded(FEFLobbyId(GetProviderName(), LobbyId), Reason);
	}
}

void UEFPlatformProviderSubsystem::NotifyLobbyInviteReceived(const FString& LobbyId, const FString& FromUserId, const FString& FromName)
{
	if (UEFLobbySubsystem* Lobbies = EFPlatformProviderPrivate::GetLobbies(*this))
	{
		FEFLobbyInvite Invite;
		Invite.LobbyId = FEFLobbyId(GetProviderName(), LobbyId);
		Invite.FromUserId = FromUserId;
		Invite.FromName = FromName;
		Lobbies->HandleInviteReceived(Invite);
	}
}

void UEFPlatformProviderSubsystem::NotifyLobbyInviteAccepted(const FString& LobbyId, const FString& FromUserId, const FString& FromName)
{
	if (UEFLobbySubsystem* Lobbies = EFPlatformProviderPrivate::GetLobbies(*this))
	{
		FEFLobbyInvite Invite;
		Invite.LobbyId = FEFLobbyId(GetProviderName(), LobbyId);
		Invite.FromUserId = FromUserId;
		Invite.FromName = FromName;
		Lobbies->HandleInviteAccepted(Invite);
	}
}

// UEFPlatformCatalog

const TArray<FEFPlatformCatalogEntry>& UEFPlatformCatalog::GetEntries(EEFPlatformCatalogKind Kind) const
{
	switch (Kind)
	{
	case EEFPlatformCatalogKind::Stat:        return Stats;
	case EEFPlatformCatalogKind::Leaderboard: return Leaderboards;
	case EEFPlatformCatalogKind::Achievement:
	default:                                  return Achievements;
	}
}

const FEFPlatformCatalogEntry* UEFPlatformCatalog::FindEntry(EEFPlatformCatalogKind Kind, FName Id) const
{
	return GetEntries(Kind).FindByPredicate([Id](const FEFPlatformCatalogEntry& Entry) { return Entry.Id == Id; });
}

FString UEFPlatformCatalog::ToProviderId(EEFPlatformCatalogKind Kind, FName Id, FName Provider) const
{
	if (const FEFPlatformCatalogEntry* Entry = FindEntry(Kind, Id))
	{
		if (const FString* Override = Entry->ProviderIds.Find(Provider))
		{
			if (!Override->IsEmpty())
			{
				return *Override;
			}
		}
	}
	return Id.ToString();
}

FName UEFPlatformCatalog::FromProviderId(EEFPlatformCatalogKind Kind, const FString& ProviderId, FName Provider) const
{
	for (const FEFPlatformCatalogEntry& Entry : GetEntries(Kind))
	{
		const FString* Override = Entry.ProviderIds.Find(Provider);
		const FString& EntryProviderId = (Override && !Override->IsEmpty()) ? *Override : Entry.Id.ToString();
		if (EntryProviderId.Equals(ProviderId, ESearchCase::IgnoreCase))
		{
			return Entry.Id;
		}
	}
	return FName(*ProviderId);
}

TArray<FString> UEFPlatformCatalog::FindProblems() const
{
	TArray<FString> Problems;
	const EEFPlatformCatalogKind Kinds[] = { EEFPlatformCatalogKind::Achievement, EEFPlatformCatalogKind::Stat, EEFPlatformCatalogKind::Leaderboard };
	for (const EEFPlatformCatalogKind Kind : Kinds)
	{
		const TCHAR* KindName = Kind == EEFPlatformCatalogKind::Achievement ? TEXT("achievement") : Kind == EEFPlatformCatalogKind::Stat ? TEXT("stat") : TEXT("leaderboard");
		TSet<FName> SeenIds;
		TMap<FString, FName> SeenProviderIds;  // "Provider|id" -> game id
		for (const FEFPlatformCatalogEntry& Entry : GetEntries(Kind))
		{
			if (Entry.Id.IsNone())
			{
				Problems.Add(FString::Printf(TEXT("A %s has no Id."), KindName));
				continue;
			}
			if (SeenIds.Contains(Entry.Id))
			{
				Problems.Add(FString::Printf(TEXT("The %s id %s is listed twice."), KindName, *Entry.Id.ToString()));
			}
			SeenIds.Add(Entry.Id);

			for (const TPair<FName, FString>& Pair : Entry.ProviderIds)
			{
				// An empty override means the provider uses Id as it is (ToProviderId).
				const FString ProviderId = Pair.Value.IsEmpty() ? Entry.Id.ToString() : Pair.Value;
				const FString Key = Pair.Key.ToString() + TEXT("|") + ProviderId.ToLower();
				if (const FName* Other = SeenProviderIds.Find(Key))
				{
					Problems.Add(FString::Printf(TEXT("The %s ids %s and %s both map to '%s' on %s."), KindName, *Other->ToString(), *Entry.Id.ToString(), *ProviderId, *Pair.Key.ToString()));
				}
				SeenProviderIds.Add(Key, Entry.Id);
			}
		}
	}
	return Problems;
}

// UEFPlatformSettings

UEFPlatformSettings::UEFPlatformSettings()
{
	ProviderOrder = { FName(TEXT("Steam")), FName(TEXT("EOS")), FName(TEXT("PlayFab")), FName(TEXT("Firebase")), FName(TEXT("Local")) };
}
