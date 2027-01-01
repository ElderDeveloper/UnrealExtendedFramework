// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "UObject/StrongObjectPtr.h"
#include "EFSettingsSaveGame.h"

/** One game-thread queue for each local settings slot, including PIE instances sharing that slot.
 * An automatic save can replace the previous waiting automatic save of the same instance.
 * Explicit writes and reloads form boundaries. Work owns its snapshot until the platform finishes. */
class FEFSettingsWrites : public TSharedFromThis<FEFSettingsWrites>
{
public:
	struct FWrite
	{
		TStrongObjectPtr<UEFSettingsSaveGame> Image;
		TWeakObjectPtr<UObject> Owner;
		bool bAsync = false;
		bool bAutomatic = false;
		TFunction<void()> Started;
		TFunction<void(UEFSettingsSaveGame*, bool)> Finished;
	};

	static TSharedRef<FEFSettingsWrites> ForSlot(const FString& Slot, int32 UserIndex);
	void Submit(FWrite Write);
	/** A platform read releases its slot by invoking the supplied continuation. */
	using FRead = TFunction<void(TFunction<void()>)>;
	void AfterWrites(FRead Read);
	void Flush();

#if WITH_DEV_AUTOMATION_TESTS
	// A test can hold or fail a platform write without touching a real slot.
	TFunction<void(UEFSettingsSaveGame*, TFunction<void(bool)>)> TestWriter;
#endif

private:
	struct FWork
	{
		FWrite Write;
		FRead Read;
	};

	void Pump();
	void Complete(uint64 Ticket, bool bSuccess);
	FString Name;
	int32 User = 0;
	TArray<FWork> Waiting;
	FWrite Active;
	uint64 Sequence = 0;
	uint64 ActiveTicket = 0;
	bool bPumping = false;
	FTSTicker::FDelegateHandle Timer;
};
