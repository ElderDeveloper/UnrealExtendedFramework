// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "EFBAppSubsystem.h"
#include "EFBTestClock.h"
#include "EFBTypes.h"
#include "Engine/GameInstance.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS
/**
 * Reusable RAII UGameInstance test harness for Firebase subsystem automation tests.
 * The standalone world gives Blueprint actions a real world context.
 */
struct FEFBTestGameInstance
{
	TUniquePtr<EFTest::FScopedGameInstance> Game = MakeUnique<EFTest::FScopedGameInstance>();
	UGameInstance* GameInstance = Game->Get();
	TSharedRef<FEFBTestClock> Clock = MakeShared<FEFBTestClock>();

	explicit FEFBTestGameInstance(const FEFBAppOptions* CustomOptions = nullptr, EEFBActiveBackend Backend = EEFBActiveBackend::Rest)
	{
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

	void Shutdown()
	{
		Game.Reset();
		GameInstance = nullptr;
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
#endif
