// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EDiscordTypes.h"
#include "EDiscordTestListener.generated.h"

/** Hears the subsystem's events for the plugin's automation tests. Not for use in games. */
UCLASS(Transient, NotBlueprintable, HideDropdown)
class UEDiscordTestListener : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void HandleConnected(const FEDiscordUser& User) { Events.Add(TEXT("connected ") + User.DisplayName); }

	UFUNCTION()
	void HandleDisconnected() { Events.Add(TEXT("disconnected")); }

	UFUNCTION()
	void HandleJoin(const FString& JoinSecret) { Events.Add(TEXT("join ") + JoinSecret); }

	UFUNCTION()
	void HandleJoinRequest(const FEDiscordUser& User) { Events.Add(FString::Printf(TEXT("%s (%s) asks to join"), *User.DisplayName, *User.Id)); }

	/** What was heard since this was asked last. */
	FString TakeEvents()
	{
		const FString Taken = FString::Join(Events, TEXT(", "));
		Events.Reset();
		return Taken;
	}

	TArray<FString> Events;
};
