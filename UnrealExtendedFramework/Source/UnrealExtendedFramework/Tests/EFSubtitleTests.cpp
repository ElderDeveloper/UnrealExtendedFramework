// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Sound/SoundWave.h"
#include "Systems/Subtitle/Data/EFSubtitleDataAsset.h"
#include "Systems/Subtitle/Data/EFSubtitleProjectSettings.h"
#include "Systems/Subtitle/Policy/EFSubtitleAudioPlayer.h"
#include "Systems/Subtitle/EFSubtitleSubsystem.h"
#include "Systems/Subtitle/Subsystem/EFSubtitleQueue.h"
#include "Testing/EFTestHelpers.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EFFrameworkMessages.h"
#include "Messages/EFMessageSubsystem.h"
#endif
#include "TimerManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSubtitleRoutingTest, "UnrealExtendedFramework.Subtitle.Routing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFSubtitleRoutingTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UEFSubtitleSubsystem* System = Game.GetSubsystem<UEFSubtitleSubsystem>();
	UWorld* World = Game.GetWorld();
	if (!TestNotNull(TEXT("subtitles"), System) || !TestNotNull(TEXT("world"), World)) return false;

	World->SetGameInstance(Game.Get());
	UEFSubtitleProjectSettings* Settings = GetMutableDefault<UEFSubtitleProjectSettings>();
	TGuardValue<bool> ForceDuration(Settings->DurationSettings.bForceSubtitleDuration, false);
	TGuardValue<TSubclassOf<UEFSubtitleAudioPlayer>> Resolver(Settings->AudioPlayerClass, UEFSubtitleAudioPlayer_Default::StaticClass());
	UEFSubtitleDataAsset* Source = NewObject<UEFSubtitleDataAsset>(System);
	FEFSubtitleRequest Request;
	Request.SubtitleKey = TEXT("EFSubtitleRoutingTest");
	Request.ExecutionType = EEFSubtitleExecutionType::PlayerOnly;
	FEFSubtitleEntry& Entry = Source->Entries.Add(Request.SubtitleKey);
	Entry.Duration = 2.f;
	Entry.Delay = 0.5f;
	System->RegisterSubtitleSource(Source);
	FEFSubtitleSequence Sequence;
	Sequence.ExecutionType = Request.ExecutionType;
	Sequence.SubtitleKeys.Add(Request.SubtitleKey);
	const int32 Before = System->NextRequestId;
	TestEqual(TEXT("No recipient cannot broadcast"), System->RequestSubtitle(Request), 0);
	TestEqual(TEXT("Private sequence needs a recipient"), System->ExecuteSubtitleSequence(Sequence), 0);
	TestEqual(TEXT("Rejected requests do not dispatch"), System->NextRequestId, Before);

	const auto TimerRate = [System, World](const FEFSubtitleSequence& Spec)
	{
		const int32 Id = System->ExecuteSubtitleSequence(Spec);
		const auto* State = System->FindSequence(Id);
		const float Rate = State ? World->GetTimerManager().GetTimerRate(State->TimerHandle) : -1.f;
		System->CancelSubtitleSequence(Id);
		return Rate;
	};
	Sequence.ExecutionType = EEFSubtitleExecutionType::Boundless;
	TestEqual(TEXT("Text fallback includes start delay"), TimerRate(Sequence), 2.5f);
	USoundWave* Voice = NewObject<USoundWave>(System);
	Voice->Duration = 5.f;
	Entry.VoiceSound = Voice;
	TestEqual(TEXT("Voice duration includes start delay"), TimerRate(Sequence), 5.5f);
	Settings->DurationSettings.bForceSubtitleDuration = true;
	TestEqual(TEXT("Project-forced duration takes precedence"), TimerRate(Sequence), 2.5f);
	Settings->DurationSettings.bForceSubtitleDuration = false;
	Sequence.bWaitForAudio = false;
	TestEqual(TEXT("Opt out uses authored duration"), TimerRate(Sequence), 2.5f);
	TestTrue(TEXT("Timers retired on cancel"), System->ActiveSequences.IsEmpty());

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus) return false;
	TArray<int32> Finished;
	int32 Replacement = 0;
	auto Listener = Bus->RegisterListener<FEFSubtitleSequenceMessage>(EFFrameworkMessages::SubtitleSequenceFinished,
		[&](FGameplayTag, const FEFSubtitleSequenceMessage& Message)
		{
			Finished.Add(Message.SequenceId);
			TestTrue(TEXT("Completion follows retirement"), !System->FindSequence(Message.SequenceId));
			if (Finished.Num() == 1) Replacement = System->ExecuteSubtitleSequence(Sequence);
		});
	const int32 Cancelled = System->ExecuteSubtitleSequence(Sequence);
	System->CancelSubtitleSequence(Cancelled);
	System->AdvanceSequence(Cancelled);
	const int32 Completed = System->ExecuteSubtitleSequence(Sequence);
	System->AdvanceSequence(Completed);
	System->AdvanceSequence(Completed);
	Listener.Unregister();
	TestTrue(TEXT("Only natural completion publishes once"), Finished.Num() == 1 && Finished[0] == Completed);
	TestTrue(TEXT("Reentrant sequence survives the old timer"), Replacement && System->FindSequence(Replacement));
	System->CancelSubtitleSequence(Replacement);
#endif

	APlayerController* Player = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("controller"), Player)) return false;
	Request.TargetPlayer = Player;
	TestTrue(TEXT("Same-world controller accepted"), System->HasValidRecipient(Request.ExecutionType, Request.TargetPlayer));
	Player->Destroy();
	TestEqual(TEXT("Lost recipient never becomes broadcast"), System->RequestSubtitle(Request), 0);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSubtitleReentryTest, "UnrealExtendedFramework.Subtitle.Reentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFSubtitleReentryTest::RunTest(const FString& Parameters)
{
	FEFSubtitleQueue Queue;
	FEFSubtitleEntry Entry;
	Entry.Delay = 0.25f;
	Entry.Duration = 1.f;
	const int32 First = Queue.Enqueue(Entry, {});
	Queue.OnActiveChanged.BindLambda([&](const FEFActiveSubtitle& Active)
	{
		if (Active.RequestId != First) return;
		Queue.Cancel(First);
		Queue.Enqueue(Entry, {});
		TestEqual(TEXT("Start delegate arguments survive replacement"), Active.RequestId, First);
	});
	Queue.Tick(1.5f);
	TestTrue(TEXT("New entry did not consume the previous entry's tick"), Queue.GetActive().IsValid()
		&& Queue.GetActive().RequestId != First && !Queue.GetActive().bHasStarted);
	Queue.Tick(0.5f);
	TestEqual(TEXT("Only post-delay time counts"), Queue.GetActive().RemainingTime, 0.75f);
	int32 Expired = 0;
	Queue.OnExpired.BindLambda([&](int32 Id) { Expired = Id; });
	const int32 Replaced = Queue.GetActive().RequestId;
	Queue.Enqueue(Entry, {});
	TestEqual(TEXT("Replacement retires the old entry even while delayed"), Expired, Replaced);
	Queue.OnExpired.BindLambda([&](int32) { Queue.Enqueue(Entry, {}); });
	Queue.ClearAll();
	TestTrue(TEXT("Clear preserves a new entry added by an expiry listener"), Queue.GetActive().IsValid());
	return !HasAnyErrors();
}

#endif
