// Copyright Moon Punch Games. All Rights Reserved.

#include "EFSettingsWrites.h"
#include "Kismet/GameplayStatics.h"

TSharedRef<FEFSettingsWrites> FEFSettingsWrites::ForSlot(const FString& Slot, int32 UserIndex)
{
	check(IsInGameThread());
	static TMap<int32, TMap<FString, TWeakPtr<FEFSettingsWrites>>> Slots;
	auto& Weak = Slots.FindOrAdd(UserIndex).FindOrAdd(Slot);
	if (auto Existing = Weak.Pin()) return Existing.ToSharedRef();
	auto Queue = MakeShared<FEFSettingsWrites>();
	Queue->Name = Slot;
	Queue->User = UserIndex;
	Weak = Queue;
	return Queue;
}

void FEFSettingsWrites::Submit(FWrite Write)
{
	check(IsInGameThread());
	const bool bDelay = Write.bAutomatic && Write.bAsync;
	if (bDelay && !Waiting.IsEmpty() && Waiting.Last().Write.bAutomatic &&
		Waiting.Last().Write.bAsync && Waiting.Last().Write.Owner == Write.Owner)
	{
		Waiting.Last().Write = MoveTemp(Write);
		return;
	}
	Waiting.AddDefaulted_GetRef().Write = MoveTemp(Write);
	if (!bDelay)
	{
		if (Waiting.Last().Write.bAsync) Pump();
		else Flush();
		return;
	}
	if (!ActiveTicket && !bPumping && !Timer.IsValid())
	{
		// Bound the number of writes even on a fast drive while a slider is moving.
		Timer = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self = AsShared()](float)
		{
			Self->Timer.Reset();
			Self->Pump();
			return false;
		}), 0.15f);
	}
}

void FEFSettingsWrites::AfterWrites(FRead Read)
{
	check(IsInGameThread());
	Waiting.AddDefaulted_GetRef().Read = MoveTemp(Read);
	Flush();
}

void FEFSettingsWrites::Flush()
{
	check(IsInGameThread());
	// Never start a second write alongside a platform operation already in progress.
	for (auto& Work : Waiting) Work.Write.bAsync = false;
	Pump();
}

void FEFSettingsWrites::Pump()
{
	if (bPumping || ActiveTicket) return;
	TGuardValue<bool> Guard(bPumping, true);
	if (Timer.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(Timer);
	Timer.Reset();
	while (!ActiveTicket && !Waiting.IsEmpty())
	{
		FWork Work = MoveTemp(Waiting[0]);
		Waiting.RemoveAt(0);
		const uint64 Ticket = ActiveTicket = ++Sequence;
		if (Work.Read)
		{
			Work.Read([Self = AsShared(), Ticket]()
			{
				if (Self->ActiveTicket != Ticket) return;
				Self->ActiveTicket = 0;
				Self->Pump();
			});
			continue;
		}
		Active = MoveTemp(Work.Write);
		Active.Started();
#if WITH_DEV_AUTOMATION_TESTS
		if (TestWriter)
		{
			TestWriter(Active.Image.Get(), [Self = AsShared(), Ticket](bool bSuccess) { Self->Complete(Ticket, bSuccess); });
			continue;
		}
#endif
		if (Active.bAsync)
		{
			UGameplayStatics::AsyncSaveGameToSlot(Active.Image.Get(), Name, User,
				FAsyncSaveGameToSlotDelegate::CreateLambda([Self = AsShared(), Ticket](const FString&, int32, bool bSuccess)
				{
					Self->Complete(Ticket, bSuccess);
				}));
		}
		else
		{
			Complete(Ticket, UGameplayStatics::SaveGameToSlot(Active.Image.Get(), Name, User));
		}
	}
}

void FEFSettingsWrites::Complete(uint64 Ticket, bool bSuccess)
{
	check(IsInGameThread());
	if (ActiveTicket != Ticket) return;
	FWrite Done = MoveTemp(Active);
	ActiveTicket = 0;
	// Reentrant submissions must join the tail even when the backend completes inline.
	{
		TGuardValue<bool> Guard(bPumping, true);
		Done.Finished(Done.Image.Get(), bSuccess);
	}
	Pump();
}
