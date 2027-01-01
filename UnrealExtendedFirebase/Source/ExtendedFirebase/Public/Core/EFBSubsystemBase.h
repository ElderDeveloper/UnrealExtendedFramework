// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBErrors.h"
#include "EFBServiceCore.h"
#include "EFBSettings.h"
#include "EFBTypes.h"
#include "Engine/GameInstance.h"
#include "EFFoundationVersion.h"
#include "GameplayTagContainer.h"
#include "Messages/EFMessageSubsystem.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "EFBSubsystemBase.generated.h"

class UEFBAppSubsystem;

/**
 * Base class for every client Firebase game-instance subsystem (§4.4, §4.5, §11.1).
 *
 * - Not created on dedicated servers (ShouldCreateSubsystem returns false, §4.5, §11.13).
 * - Owns an FEFBServiceCore guaranteeing game-thread callbacks, never-sync delivery,
 *   session-generation checks and Cancelled flushing on Deinitialize.
 */
UCLASS(Abstract)
class EXTENDEDFIREBASE_API UEFBSubsystemBase : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	TSharedRef<FEFBServiceCore> GetServiceCore() const { return ServiceCore.ToSharedRef(); }

protected:
	virtual EEFBService GetFirebaseService() const { return EEFBService::App; }

	UEFBAppSubsystem* GetAppSubsystem() const;

	/** Verifies game thread (ensuring in dev builds); schedules InvalidArgument on next tick if wrong thread. */
	bool ValidateGameThread(TFunction<void(const FEFBError&)> OnError) const;

	/** Defers an error callback to the next game-thread tick (§11.1). */
	void DeferError(const FEFBError& Error, TFunction<void(const FEFBError&)> OnComplete) const;

	/** Broadcasts a sanitized message on UEFMessageSubsystem when UEFBSettings::bBroadcastMessages is enabled (§10.2). */
	template <typename TPayload>
	void BroadcastFirebaseMessage(const FGameplayTag& Channel, const TPayload& Payload) const
	{
		const UEFBSettings* Settings = UEFBSettings::Get();
		if (!Settings || !Settings->bBroadcastMessages)
		{
			return;
		}
		if (const UGameInstance* GI = GetGameInstance())
		{
			if (UEFMessageSubsystem* Messages = GI->GetSubsystem<UEFMessageSubsystem>())
			{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
				Messages->PublishFrom(this, Channel, Payload);
#else
				Messages->BroadcastMessage(Channel, Payload);
#endif
			}
		}
	}

	TSharedPtr<FEFBServiceCore> ServiceCore;
};
