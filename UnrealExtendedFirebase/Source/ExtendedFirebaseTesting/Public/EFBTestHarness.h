// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "EFBAppSubsystem.h"
#include "EFBTestClock.h"
#include "EFBTypes.h"
#include "Engine/GameInstance.h"
#include "UObject/Package.h"

/**
 * Reusable RAII UGameInstance test harness for Firebase subsystem automation tests.
 * Safely initializes and shuts down a transient UGameInstance without modifying GWorld.
 */
struct FEFBTestGameInstance
{
	UGameInstance* GameInstance = nullptr;
	TSharedRef<FEFBTestClock> Clock = MakeShared<FEFBTestClock>();

	explicit FEFBTestGameInstance(const FEFBAppOptions* CustomOptions = nullptr, EEFBActiveBackend Backend = EEFBActiveBackend::Rest)
	{
		GameInstance = NewObject<UGameInstance>(GetTransientPackage());
		GameInstance->AddToRoot();
		GameInstance->Init();

		FEFBAppOptions Opts;
		if (CustomOptions)
		{
			Opts = *CustomOptions;
		}
		else
		{
			Opts.ProjectId = TEXT("demo-efb-test");
			Opts.AppId = TEXT("1:123456789:web:abcdef123456");
			Opts.ApiKey = TEXT("AIzaSyTestPublicKeyOnly");
			Opts.DatabaseUrl = TEXT("https://demo-efb-test-default-rtdb.firebaseio.com");
			Opts.StorageBucket = TEXT("demo-efb-test.firebasestorage.app");
			Opts.MessagingSenderId = TEXT("123456789");
			Opts.MeasurementId = TEXT("G-TEST123456");
			Opts.ProjectNumber = TEXT("123456789");
		}

		if (UEFBAppSubsystem* App = GameInstance->GetSubsystem<UEFBAppSubsystem>())
		{
			App->ConfigureForTesting(Opts, Clock, Backend);
		}
	}

	~FEFBTestGameInstance()
	{
		Shutdown();
	}

	void Shutdown()
	{
		if (GameInstance)
		{
			GameInstance->Shutdown();
			GameInstance->RemoveFromRoot();
			GameInstance = nullptr;
		}
	}

	template <typename TSubsystem>
	TSubsystem* Get() const
	{
		return GameInstance ? GameInstance->GetSubsystem<TSubsystem>() : nullptr;
	}

	static void PumpTicks(int32 Count = 10, float DeltaSeconds = 0.05f)
	{
		for (int32 i = 0; i < Count; ++i)
		{
			FTSTicker::GetCoreTicker().Tick(DeltaSeconds);
		}
	}
};
