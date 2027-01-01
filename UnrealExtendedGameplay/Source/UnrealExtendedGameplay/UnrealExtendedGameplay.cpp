// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "UnrealExtendedGameplay.h"

#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageCatalog.h"
#include "EGGameplayMessages.h"
#include "UnrealExtendedGameplay/Systems/Minigames/Chess/Table/EGChessMatchTypes.h"
#include "UnrealExtendedGameplay/Systems/Placement/Session/EGPlacementSessionTypes.h"
#endif
#include "Status/EFServiceStatus.h"
#include "UnrealExtendedGameplay/Systems/Placement/Core/EGPlacementEvaluator.h"
#include "UnrealExtendedGameplay/Systems/Placement/Core/EGPlacementSettings.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 9, "UnrealExtendedGameplay");

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
namespace EGGameplayMessages
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimNotify, "Extended.Gameplay.Animation.Notify", "A mesh dispatched an animation trigger or window boundary.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(MeleeHit, "Extended.Gameplay.Melee.Hit", "An authoritative melee window registered a hit.");
}

namespace EGChessMessages
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameEnded, "Extended.Chess.GameEnded", "An authoritative chess match ended.");
}
#endif

#define LOCTEXT_NAMESPACE "FUnrealExtendedGameplayModule"

void FUnrealExtendedGameplayModule::StartupModule()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFMessages::Register<FEGAnimNotifyMessage>(TEXT("Extended.Gameplay.Animation.Notify"), TEXT("UnrealExtendedGameplay"));
	EFMessages::Register<FEGMeleeHitMessage>(TEXT("Extended.Gameplay.Melee.Hit"), TEXT("UnrealExtendedGameplay"), true);
	EFMessages::Register<FEGChessGameEndedMessage>(TEXT("Extended.Chess.GameEnded"), TEXT("UnrealExtendedGameplay"), true);
	EFMessages::Register<FEGPlacementSessionMessage>(TEXT("Extended.Gameplay.Placement.Event.SessionStarted"), TEXT("UnrealExtendedGameplay"));
	EFMessages::Register<FEGPlacementSessionMessage>(TEXT("Extended.Gameplay.Placement.Event.CommitDispatched"), TEXT("UnrealExtendedGameplay"));
	EFMessages::Register<FEGPlacementSessionMessage>(TEXT("Extended.Gameplay.Placement.Event.Outcome"), TEXT("UnrealExtendedGameplay"));
	EFMessages::Register<FEGPlacementSessionMessage>(TEXT("Extended.Gameplay.Placement.Event.Cancelled"), TEXT("UnrealExtendedGameplay"));
	EFMessages::Register<FEGPlacementSessionMessage>(TEXT("Extended.Gameplay.Placement.Event.SessionEnded"), TEXT("UnrealExtendedGameplay"));
#endif
	if (GetDefault<UEGPlacementSettings>()->bReportStatus)
	{
		PlacementStatusHandle = FEFServiceStatusRegistry::Register(TEXT("Placement"), []
		{
			FEFServiceStatus Status;
			Status.Service = TEXT("Placement");
			Status.State = EEFServiceState::Ready;
			const double AverageMs = FEGPlacementStats::Evaluations > 0 ? FEGPlacementStats::EvaluationSeconds * 1000.0 / double(FEGPlacementStats::Evaluations) : 0.0;
			const int64 Lookups = FEGPlacementStats::CacheHits + FEGPlacementStats::CacheMisses;
			Status.Summary = FString::Printf(TEXT("%d active sessions, %lld evaluations (%.3f ms average)"), FEGPlacementStats::ActiveSessions, FEGPlacementStats::Evaluations, AverageMs);
			Status.Details.Add(TEXT("Cache hit rate"), Lookups > 0 ? FString::Printf(TEXT("%.1f %%"), 100.0 * double(FEGPlacementStats::CacheHits) / double(Lookups)) : FString(TEXT("-")));
			Status.Details.Add(TEXT("Commits dispatched"), FString::Printf(TEXT("%lld"), FEGPlacementStats::Commits));
			return Status;
		});
	}
}

void FUnrealExtendedGameplayModule::ShutdownModule()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFMessages::UnregisterOwner(TEXT("UnrealExtendedGameplay"));
#endif
	if (PlacementStatusHandle != INDEX_NONE)
	{
		FEFServiceStatusRegistry::Unregister(PlacementStatusHandle);
		PlacementStatusHandle = INDEX_NONE;
	}
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FUnrealExtendedGameplayModule, UnrealExtendedGameplay)
