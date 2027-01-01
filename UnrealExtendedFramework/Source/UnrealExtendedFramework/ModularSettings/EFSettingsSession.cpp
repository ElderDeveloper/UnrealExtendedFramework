// Copyright Moon Punch Games. All Rights Reserved.

#include "EFSettingsSession.h"

#include "Components/EFPlayerSettingsComponent.h"
#include "Components/EFWorldSettingsComponent.h"
#include "EFModularSettingsSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Rendering/EFRenderSettings.h"

namespace EFSettingsMenu
{
	static int32 PlatformUser(const ULocalPlayer& Player)
	{
		const auto Id = Player.GetPlatformUserId();
		return Id.IsValid() ? Id.GetInternalId() : INDEX_NONE;
	}

	static UEFPlayerSettingsComponent* PlayerComponent(const ULocalPlayer& Player, UWorld* World)
	{
		const auto* Controller = Player.GetPlayerController(World);
		const auto* State = Controller ? Controller->GetPlayerState<APlayerState>() : nullptr;
		return State ? State->FindComponentByClass<UEFPlayerSettingsComponent>() : nullptr;
	}

	static UEFWorldSettingsComponent* WorldComponent(UWorld* World)
	{
		const auto* State = World->GetGameState();
		return State ? State->FindComponentByClass<UEFWorldSettingsComponent>() : nullptr;
	}

	static void AppendDifferences(const TArray<UEFModularSettingsBase*>& Rows, EEFSettingsSource Source,
		TArray<FEFSettingsDifference>& Out)
	{
		for (const auto* Row : Rows)
		{
			if (!Row) continue;
			const bool bLocal = Source == EEFSettingsSource::Local;
			const FString Applied = bLocal ? Row->GetSavedValueAsString() : Row->GetValueAsString();
			const FString Draft = Row->GetShownValue();
			if (bLocal ? !Row->HasUnappliedChange() : Row->AreValuesEqual(Applied, Draft)) continue;
			auto& Difference = Out.AddDefaulted_GetRef();
			Difference.Source = Source;
			Difference.Tag = Row->SettingTag;
			Difference.Applied = Applied;
			Difference.Draft = Draft;
		}
	}
}

bool UEFSettingsSession::BeginSettingsSession(FEFSettingsSessionOptions Options)
{
	return Begin(GetLocalPlayer()->GetWorld(), Options);
}

bool UEFSettingsSession::Begin(UWorld* World, const FEFSettingsSessionOptions& Options)
{
	if (bActive || bBusy || !World || World->bIsTearingDown ||
		!(Options.bLocal || Options.bPlayer || Options.bWorld || Options.bBindings)) return false;
	TGuardValue<bool> Guard(bBusy, true);
	auto* Game = World->GetGameInstance();
	if (!Game) return false;
	for (ULocalPlayer* Other : Game->GetLocalPlayers())
	{
		const auto* Session = Other ? Other->GetSubsystem<UEFSettingsSession>() : nullptr;
		if (Session && (Session->bActive || Session->bBusy) && Session != this && Session->Scopes.SharesScope(Options)) return false;
	}

	auto* Player = GetLocalPlayer();
	auto* LocalOwner = Options.bLocal ? Game->GetSubsystem<UEFModularSettingsSubsystem>() : nullptr;
	auto* Personal = Options.bPlayer ? EFSettingsMenu::PlayerComponent(*Player, World) : nullptr;
	auto* Shared = Options.bWorld ? EFSettingsMenu::WorldComponent(World) : nullptr;
	auto* Keys = Options.bBindings ? Player->GetSubsystem<UEFLocalInputBindings>() : nullptr;
	if (Options.bLocal && (!LocalOwner || LocalOwner->HasPendingLocalChanges() ||
		UEFRenderSettingsLibrary::HasActivePreview(LocalOwner))) return false;
	if (Options.bPlayer && (!Personal || !Personal->CanEditSettings() || Personal->HasPendingChanges())) return false;
	if (Options.bWorld && (!Shared || !Shared->CanEditSettings() || Shared->HasPendingChanges())) return false;
	// Open last so a refused session does not take over an existing binding editor.
	if (Options.bBindings && (!Keys || Keys->GetPendingConflict().Id.IsValid() || !Keys->BeginBindingEdit())) return false;

	SessionWorld = World;
	Local = LocalOwner;
	PlayerSettings = Personal;
	WorldSettings = Shared;
	Input = Keys;
	EditId = Keys ? Keys->GetBindingEditId() : 0;
	UserId = EFSettingsMenu::PlatformUser(*Player);
	Scopes = Options;
	bActive = true;
	CleanupHandle = FWorldDelegates::OnWorldCleanup.AddUObject(this, &ThisClass::OnWorldCleanup);
	return true;
}

bool UEFSettingsSession::OwnsBindings() const
{
	return EditId != 0 && Input.IsValid() && Input->GetBindingEditId() == EditId;
}

bool UEFSettingsSession::SourcesCurrent() const
{
	auto* World = SessionWorld.Get();
	const auto* Player = GetLocalPlayer();
	if (!bActive || !World || World->bIsTearingDown || UserId != EFSettingsMenu::PlatformUser(*Player)) return false;
	if (Scopes.bLocal && (!Local.IsValid() || Local->GetGameInstance() != World->GetGameInstance())) return false;
	if (Scopes.bPlayer && (!PlayerSettings.IsValid() || !PlayerSettings->CanEditSettings() ||
		PlayerSettings.Get() != EFSettingsMenu::PlayerComponent(*Player, World))) return false;
	if (Scopes.bWorld && (!WorldSettings.IsValid() || !WorldSettings->CanEditSettings() ||
		WorldSettings.Get() != EFSettingsMenu::WorldComponent(World))) return false;
	return true;
}

bool UEFSettingsSession::HasPendingChanges() const
{
	if (!SourcesCurrent()) return false;
	return (Local.IsValid() && (UEFRenderSettingsLibrary::HasActivePreview(Local.Get()) || Local->HasPendingLocalChanges())) ||
		(PlayerSettings.IsValid() && PlayerSettings->HasPendingChanges()) ||
		(WorldSettings.IsValid() && WorldSettings->HasPendingChanges()) ||
		(OwnsBindings() && (Input->HasBindingChanges() || Input->GetPendingConflict().Id.IsValid()));
}

TArray<FEFSettingsDifference> UEFSettingsSession::GetSettingsDiff() const
{
	TArray<FEFSettingsDifference> Changes;
	if (!SourcesCurrent()) return Changes;
	if (Local.IsValid()) EFSettingsMenu::AppendDifferences(Local->GetSettingsInApplyOrder(), EEFSettingsSource::Local, Changes);
	if (PlayerSettings.IsValid()) EFSettingsMenu::AppendDifferences(PlayerSettings->GetAllSettings(), EEFSettingsSource::Player, Changes);
	if (WorldSettings.IsValid()) EFSettingsMenu::AppendDifferences(WorldSettings->GetAllSettings(), EEFSettingsSource::World, Changes);
	return Changes;
}

FEFSettingsPendingChanges UEFSettingsSession::GetPendingChanges() const
{
	FEFSettingsPendingChanges Result;
	if (!SourcesCurrent()) return Result;
	Result.Settings = GetSettingsDiff();
	Result.bRenderPreview = UEFRenderSettingsLibrary::HasActivePreview(Local.Get());
	if (OwnsBindings())
	{
		Result.Bindings = Input->GetBindingChanges();
		Result.bInputConflict = Input->GetPendingConflict().Id.IsValid();
	}
	return Result;
}

EEFSettingsSessionResult UEFSettingsSession::CheckChanges() const
{
	using EResult = EEFSettingsSessionResult;
	if (!bActive) return EResult::Inactive;
	if (!SourcesCurrent()) return EResult::SourceChanged;
	if (UEFRenderSettingsLibrary::HasActivePreview(Local.Get())) return EResult::PreviewRequiresDecision;
	if (Local.IsValid())
	{
		for (auto* Row : Local->GetSettingsInApplyOrder())
		{
			if (Row->HasUnappliedChange() && !Row->CanChangeTo(Row->GetValueAsString())) return EResult::InvalidValue;
		}
	}
	if ((PlayerSettings.IsValid() && !PlayerSettings->ValidatePendingChanges()) ||
		(WorldSettings.IsValid() && !WorldSettings->ValidatePendingChanges())) return EResult::InvalidValue;
	// Refreshing dynamic rows during validation can run project code. Recheck ownership
	// and the preview before crossing the first commit boundary.
	if (!SourcesCurrent()) return EResult::SourceChanged;
	if (UEFRenderSettingsLibrary::HasActivePreview(Local.Get())) return EResult::PreviewRequiresDecision;
	if (Scopes.bBindings)
	{
		if (!OwnsBindings()) return EResult::BindingProfileChanged;
		switch (Input->ValidateBindingEdit())
		{
		case EEFBindingEditResult::Ready: break;
		case EEFBindingEditResult::ConflictPending: return EResult::BindingConflict;
		case EEFBindingEditResult::ProfileChanged: return EResult::BindingProfileChanged;
		default: return EResult::InvalidValue;
		}
	}
	return EResult::Ready;
}

EEFSettingsSessionResult UEFSettingsSession::ValidateChanges()
{
	if (bBusy) return EEFSettingsSessionResult::Busy;
	TGuardValue<bool> Guard(bBusy, true);
	return CheckChanges();
}

EEFSettingsSessionResult UEFSettingsSession::ApplyChanges()
{
	using EResult = EEFSettingsSessionResult;
	if (bBusy) return EResult::Busy;
	TGuardValue<bool> Guard(bBusy, true);
	const auto Check = CheckChanges();
	if (Check != EResult::Ready) return Check;

	// Bindings can still be rejected by Enhanced Input. Do them before confirming any rows.
	if (OwnsBindings())
	{
		if (!Input->HasBindingChanges()) Input->DiscardBindingEdit();
		else
		{
			const auto Result = Input->ApplyBindingEditDetailed(true);
			if (Result != EEFBindingEditResult::SaveRequested && Result != EEFBindingEditResult::AppliedSaveFailed)
				return EResult::InvalidValue;
		}
		// Binding edits are consumed. A retry of an interrupted batch must leave them alone.
		Scopes.bBindings = false;
	}
	// Applying a row can run arbitrary Blueprint callbacks, even destroy a player or start a display preview.
	auto Interrupted = [this]()
	{
		if (SourcesCurrent() && !UEFRenderSettingsLibrary::HasActivePreview(Local.Get())) return false;
		Finish(false);
		return true;
	};
	if (Interrupted()) return EResult::Interrupted;
	if (Local.IsValid() && Local->HasPendingLocalChanges()) Local->ApplyLocalChanges();
	if (Interrupted()) return EResult::Interrupted;
	if (PlayerSettings.IsValid() && PlayerSettings->HasPendingChanges())
	{
		if (!PlayerSettings->ValidatePendingChanges() || Interrupted()) return EResult::Interrupted;
		PlayerSettings->ApplyPendingChanges();
		if (Interrupted() || PlayerSettings->HasPendingChanges()) return EResult::Interrupted;
	}
	if (WorldSettings.IsValid() && WorldSettings->HasPendingChanges())
	{
		if (!WorldSettings->ValidatePendingChanges() || Interrupted()) return EResult::Interrupted;
		WorldSettings->ApplyPendingChanges();
		if (Interrupted() || WorldSettings->HasPendingChanges()) return EResult::Interrupted;
	}
	if (HasPendingChanges()) return EResult::Interrupted;
	Finish(false);
	const auto Status = GetSaveStatus();
	return Status.bBindingSaveFailed || Status.Local == EEFSettingsSaveStatus::Failed || Status.Player == EEFSettingsSaveStatus::Failed
		? EResult::AppliedSaveFailed : EResult::Applied;
}

bool UEFSettingsSession::DiscardChanges()
{
	if (bBusy || !bActive || UEFRenderSettingsLibrary::HasActivePreview(Local.Get())) return false;
	TGuardValue<bool> Guard(bBusy, true);
	Finish(true);
	return true;
}

void UEFSettingsSession::Finish(bool bDiscard)
{
	if (!bActive) return;
	TGuardValue<bool> Guard(bBusy, true);
	bActive = false;
	FWorldDelegates::OnWorldCleanup.Remove(CleanupHandle);
	CleanupHandle.Reset();
	if (!bDiscard) return;

	// Only the exact sources captured at Begin can own this session's edits.
	if (OwnsBindings()) Input->DiscardBindingEdit();
	if (Local.IsValid()) Local->RevertLocalChanges();
	if (PlayerSettings.IsValid()) PlayerSettings->RevertPendingChanges();
	if (WorldSettings.IsValid()) WorldSettings->RevertPendingChanges();
}

FEFSettingsSessionSaveStatus UEFSettingsSession::GetSaveStatus() const
{
	FEFSettingsSessionSaveStatus Status;
	if (!SessionWorld.IsValid() || UserId != EFSettingsMenu::PlatformUser(*GetLocalPlayer())) return Status;
	if (Local.IsValid()) Status.Local = Local->GetSaveStatus();
	if (PlayerSettings.IsValid()) Status.Player = PlayerSettings->GetPlayerSaveStatus();
	Status.bBindingSaveFailed = Input.IsValid() && Input->HasBindingSaveFailure();
	return Status;
}

bool UEFSettingsSession::RetrySave()
{
	if (bBusy || bActive) return false;
	TGuardValue<bool> Guard(bBusy, true);
	const auto Status = GetSaveStatus();
	bool bAttempted = false;
	bool bOK = true;
	if (Status.Local == EEFSettingsSaveStatus::Failed && Local.IsValid())
	{
		bAttempted = true;
		bOK &= Local->RetrySave();
	}
	if (Status.Player == EEFSettingsSaveStatus::Failed && PlayerSettings.IsValid() && PlayerSettings->IsLocalPlayerComponent() &&
		SessionWorld.IsValid() && UserId == EFSettingsMenu::PlatformUser(*GetLocalPlayer()) &&
		PlayerSettings.Get() == EFSettingsMenu::PlayerComponent(*GetLocalPlayer(), SessionWorld.Get()))
	{
		bAttempted = true;
		bOK &= PlayerSettings->RetryPlayerSettingsSave();
	}
	if (Status.bBindingSaveFailed && Input.IsValid() && Input->HasBindingSaveFailure())
	{
		bAttempted = true;
		bOK &= Input->SaveBindings();
	}
	return bAttempted && bOK;
}

void UEFSettingsSession::OnWorldCleanup(UWorld* World, bool, bool)
{
	if (SessionWorld.Get() == World) Finish(true);
}

void UEFSettingsSession::PlayerControllerChanged(APlayerController* NewPlayerController)
{
	Super::PlayerControllerChanged(NewPlayerController);
	if (bActive && (!NewPlayerController || NewPlayerController->GetWorld() != SessionWorld.Get() || !SourcesCurrent()))
		Finish(true);
}

void UEFSettingsSession::Deinitialize()
{
	Finish(true);
	Super::Deinitialize();
}
