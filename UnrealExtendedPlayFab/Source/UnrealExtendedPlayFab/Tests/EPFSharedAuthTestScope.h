// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Auth/EPFAuthSubsystem.h"
#include "Testing/EFTestHelpers.h"
#include "Shared/EPFSettings.h"
#include "Shared/EPFSubsystem.h"
#include "Shared/EPFTypes.h"

/** Configures a test title and installs synthetic sessions only on the supplied game instances. */
struct FEPFSharedAuthTestScope
{
	FEPFSharedAuthTestScope()
	{
		const UEPFSettings* Settings = GetDefault<UEPFSettings>();
		SavedTitleId = Settings->TitleId;
		SavedApiBaseUrlOverride = Settings->ApiBaseUrlOverride;
		bSavedAutoLoginOnStart = Settings->bAutoLoginOnStart;
		bSavedAutoAnalyticsEnabled = Settings->bAutoAnalyticsEnabled;
		bSavedSendAnalyticsEvents = Settings->bSendAnalyticsEvents;
		bSavedEnablePlatformProvider = Settings->bEnablePlatformProvider;
		SavedPlatformCallTimeoutSeconds = Settings->PlatformCallTimeoutSeconds;
		bSavedReauth = Settings->bReauthenticateOnSessionRejected;
	}

	~FEPFSharedAuthTestScope()
	{
		Restore();
	}

	FEPFSharedAuthTestScope(const FEPFSharedAuthTestScope&) = delete;
	FEPFSharedAuthTestScope& operator=(const FEPFSharedAuthTestScope&) = delete;

	/** Call before creating the game instance, so its subsystems start with these settings. */
	void ConfigureTitle(const FString& InTitleId, const FString& InApiBaseUrl)
	{
		UEPFSettings* Settings = GetMutableDefault<UEPFSettings>();
		Settings->TitleId = InTitleId;
		Settings->ApiBaseUrlOverride = InApiBaseUrl;
		// Keep the test game instance quiet: no sign-in attempt and no telemetry of its own. A test of
		// the analytics sink turns bSendAnalyticsEvents back on itself.
		Settings->bAutoLoginOnStart = false;
		Settings->bAutoAnalyticsEnabled = false;
		Settings->bSendAnalyticsEvents = false;
		Settings->bEnablePlatformProvider = true;
	}

	/**
	 * What a successful login would leave behind. Session-ticket calls need only the ticket; entity
	 * calls (statistics, leaderboards, telemetry) also need InEntityToken.
	 */
	void SignIn(const EFTest::FScopedGameInstance& Game, const FString& InSessionTicket, const FString& InPlayFabId, const FString& InEntityToken = FString(),
		const FString& InEntityId = FString(), const FString& InEntityType = TEXT("title_player_account"))
	{
		FEPFAuthContext Context;
		Context.SessionTicket = InSessionTicket;
		Context.PlayFabId = InPlayFabId;
		Context.EntityToken = InEntityToken;
		Context.EntityId = InEntityId;
		Context.EntityType = InEntityToken.IsEmpty() ? FString() : InEntityType;
		Game.GetSubsystem<UEPFAuthSubsystem>()->SetSharedAuthContext(Context);
	}

	void SignOut(const EFTest::FScopedGameInstance& Game)
	{
		Game.GetSubsystem<UEPFAuthSubsystem>()->Logout();
	}

	void Restore()
	{
		if (bRestored)
		{
			return;
		}
		bRestored = true;

		UEPFSettings* Settings = GetMutableDefault<UEPFSettings>();
		Settings->TitleId = SavedTitleId;
		Settings->ApiBaseUrlOverride = SavedApiBaseUrlOverride;
		Settings->bAutoLoginOnStart = bSavedAutoLoginOnStart;
		Settings->bAutoAnalyticsEnabled = bSavedAutoAnalyticsEnabled;
		Settings->bSendAnalyticsEvents = bSavedSendAnalyticsEvents;
		Settings->bEnablePlatformProvider = bSavedEnablePlatformProvider;
		Settings->PlatformCallTimeoutSeconds = SavedPlatformCallTimeoutSeconds;
		Settings->bReauthenticateOnSessionRejected = bSavedReauth;
	}

private:
	FString SavedTitleId;
	FString SavedApiBaseUrlOverride;
	bool bSavedAutoLoginOnStart = false;
	bool bSavedAutoAnalyticsEnabled = false;
	bool bSavedSendAnalyticsEvents = true;
	bool bSavedEnablePlatformProvider = true;
	float SavedPlatformCallTimeoutSeconds = 30.0f;
	bool bSavedReauth = true;
	bool bRestored = false;
};

#endif // WITH_DEV_AUTOMATION_TESTS
