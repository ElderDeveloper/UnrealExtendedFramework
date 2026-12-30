// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDbgPlaytest.h"

#if EXTENDED_DEBUG_ENABLED

#include "EDbgRun.h"
#include "EDbgSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "Json/EFJsonTypes.h"
#include "Misc/App.h"
#include "Widgets/SViewport.h"

namespace EDbgRecording
{
	constexpr int32 MaxSamples = 2048;
	constexpr int32 MaxDurationMs = 300000;

	bool Integer(const TSharedPtr<FJsonValue>& Value, int32 Limit, int32& Out)
	{
		if (!Value || Value->Type != EJson::Number) return false;
		const double N = Value->AsNumber();
		if (!FMath::IsFinite(N) || N < 0 || N > Limit || int32(N) != N) return false;
		Out = int32(N);
		return true;
	}

	bool Matches(const FJsonObject& Object, const TCHAR* Key, const FString& Expected)
	{
		FString Value;
		return Object.HasTypedField<EJson::String>(Key) && Object.TryGetStringField(Key, Value)
			&& Value.Equals(Expected, ESearchCase::CaseSensitive);
	}

	bool HasRecordingKeys(const FString& Json, const FJsonObject& Root)
	{
		// This format is a flat object with only numeric and identifier values in its arrays.
		// No accepted string can contain a colon. Count the original keys before trusting a
		// parsed object in which duplicate keys have already been collapsed.
		int32 Keys = 0;
		for (const TCHAR Ch : Json)
		{
			if (!Ch) return false;
			if (Ch == TEXT(':')) ++Keys;
		}
		if (Keys != 6 || Root.Values.Num() != 6) return false;
		for (const auto& Pair : Root.Values)
		{
			const FString Key(Pair.Key.Len(), *Pair.Key);
			if (!Key.Equals(TEXT("version"), ESearchCase::CaseSensitive) && !Key.Equals(TEXT("map"), ESearchCase::CaseSensitive)
				&& !Key.Equals(TEXT("profile"), ESearchCase::CaseSensitive) && !Key.Equals(TEXT("mapping"), ESearchCase::CaseSensitive)
				&& !Key.Equals(TEXT("player"), ESearchCase::CaseSensitive) && !Key.Equals(TEXT("events"), ESearchCase::CaseSensitive)) return false;
		}
		return true;
	}

	bool ReadEvent(const TSharedPtr<FJsonValue>& Item, const FEDbgTestBindings& Bindings, FEDbgInputSample& Sample)
	{
		if (!Item || Item->Type != EJson::Array || Item->AsArray().Num() != 4) return false;
		const auto& Row = Item->AsArray();
		int32 Phase = 0;
		if (!Integer(Row[0], MaxDurationMs, Sample.Milliseconds) || !Row[1] || Row[1]->Type != EJson::String
			|| !Row[1]->TryGetString(Sample.Action) || !EDbgScenario::IsIdentifier(Sample.Action)
			|| !Integer(Row[2], 2, Phase) || !Row[3] || Row[3]->Type != EJson::Number) return false;
		const double Axis = Row[3]->AsNumber();
		if (!FMath::IsFinite(Axis) || Axis < -1 || Axis > 1 || (Phase == 0 && Axis != 1) || (Phase == 1 && Axis != 0)) return false;
		Sample.Phase = static_cast<EEDbgInputPhase>(Phase);
		Sample.Value = float(Axis);
		for (const auto& Pair : Bindings.Inputs)
		{
			if (Pair.Key.Equals(Sample.Action, ESearchCase::CaseSensitive)) return true;
		}
		return false;
	}
}

bool FEDbgPlaytest::HasInputFocus() const
{
#if WITH_DEV_AUTOMATION_TESTS
	if (TestFocus.IsSet()) return TestFocus.GetValue();
#endif
	if (!Debug.IsValid() || Debug->IsMenuOpen() || !FSlateApplication::IsInitialized() || !FApp::HasFocus()) return false;
	UGameViewportClient* Client = Debug->GetGameInstance()->GetGameViewportClient();
	if (!Client) return false;
	const TSharedPtr<SViewport> Viewport = Client->GetGameViewportWidget();
	const int32 User = Debug->GetSlateUserIndex(InputPlayer);
	if (User == INDEX_NONE && Debug->GetGameInstance()->GetLocalPlayers().Num() > 1) return false;
	auto& Slate = FSlateApplication::Get();
	auto Focus = User != INDEX_NONE ? Slate.GetUserFocusedWidget(User) : Slate.GetKeyboardFocusedWidget();
	for (auto At = Focus; At; At = At->GetParentWidget())
	{
		if (At->GetTypeAsString().Contains(TEXT("EditableText"))) return false;
		if (At.Get() == Viewport.Get()) return true;
	}
	return false;
}

bool FEDbgPlaytest::BeginRecording(int32 Player)
{
	if (!IsConfigured() || !ValidPlayer(Player) || Run || bReplay || bRecording || bDelivering || Bindings.Inputs.IsEmpty()
		|| !CurrentMap().Equals(Policy.Map, ESearchCase::CaseSensitive)) return false;
	Samples.Reset();
	Held.Reset();
	InputStart = FPlatformTime::Seconds();
	PauseTime = InputStart;
	InputPlayer = Player;
	ActivePlayer = LocalPlayerAt(Player);
	bRecording = true;
	InputStatus = TEXT("Recording armed. Focus the game viewport.");
	Debug->CloseMenu();
	Debug->SelectLocalPlayer(Player);
	return true;
}

bool FEDbgPlaytest::Replay(int32 Player)
{
	if (!IsConfigured() || !ValidPlayer(Player) || Run || bReplay || bRecording || bDelivering || Samples.IsEmpty()
		|| Player != Samples[0].Player || !CurrentMap().Equals(Policy.Map, ESearchCase::CaseSensitive)) return false;
	InputStart = FPlatformTime::Seconds();
	PauseTime = InputStart;
	InputPlayer = Player;
	ActivePlayer = LocalPlayerAt(Player);
	Playhead = 0;
	bReplay = true;
	InputStatus = TEXT("Playback armed. Focus the game viewport.");
	Debug->CloseMenu();
	Debug->SelectLocalPlayer(Player);
	return true;
}

void FEDbgPlaytest::Deliver(const FEDbgInputSample& Sample)
{
	if (!Owner.IsValid() || bDelivering) return;
	if (const auto* Handler = Bindings.Inputs.Find(Sample.Action))
	{
		TGuardValue<bool> Guard(bDelivering, true);
		(*Handler)(Sample);
	}
	if (bStopPending) StopInput();
}

void FEDbgPlaytest::Record(const FEDbgInputSample& Sample)
{
	if (Sample.Phase == EEDbgInputPhase::Released || (Sample.Phase == EEDbgInputPhase::Axis && Sample.Value == 0.f))
	{
		Held.Remove(Sample.Action);
	}
	else
	{
		Held.Add(Sample.Action, Sample);
	}
	if (bRecording) Samples.Add(Sample);
}

bool FEDbgPlaytest::RouteInput(const FString& Action, int32 Player, EEDbgInputPhase Phase, float Axis)
{
	if (!IsConfigured() || !ValidPlayer(Player) || !Bindings.Inputs.Contains(Action)
		|| !FMath::IsFinite(Axis) || Axis < -1.f || Axis > 1.f || uint8(Phase) > 2) return false;
	if (bDelivering || (bReplay && InputPlayer == Player) || (Run && Run->Context.Player == Player)) return true;
	FEDbgInputSample Sample;
	Sample.Action = Action;
	Sample.Player = Player;
	Sample.Phase = Phase;
	Sample.Value = Phase == EEDbgInputPhase::Axis ? Axis : (Phase == EEDbgInputPhase::Pressed ? 1.f : 0.f);
	if (bRecording && InputPlayer == Player)
	{
		const double Now = FPlatformTime::Seconds();
		TickInput(Now, HasInputFocus());
		if (!bRecording || PauseTime >= 0.0) return true;
		Sample.Milliseconds = int32((Now - InputStart) * 1000.0);
		Record(Sample);
	}
	Deliver(Sample);
	if (bRecording && Samples.Num() >= EDbgRecording::MaxSamples)
	{
		StopInput();
		InputStatus = TEXT("Recording reached 2048 events.");
	}
	return true;
}

void FEDbgPlaytest::ReleaseHeld()
{
	TMap<FString, FEDbgInputSample> Previous = MoveTemp(Held);
	for (auto& Pair : Previous)
	{
		// A replacement local player must never receive its predecessor's releases.
		if (!SamePlayer(InputPlayer)) break;
		FEDbgInputSample& Sample = Pair.Value;
		if (Sample.Phase == EEDbgInputPhase::Pressed) Sample.Phase = EEDbgInputPhase::Released;
		Sample.Value = 0.f;
		if (bRecording && Samples.Num() < EDbgRecording::MaxSamples)
		{
			Sample.Milliseconds = FMath::Clamp(int32((FPlatformTime::Seconds() - InputStart) * 1000.0), 0, EDbgRecording::MaxDurationMs);
			Samples.Add(Sample);
		}
		Deliver(Sample);
	}
}

void FEDbgPlaytest::StopInput()
{
	if (!IsInGameThread() || bStopping || (!bRecording && !bReplay)) return;
	if (bDelivering)
	{
		bStopPending = true;
		return;
	}
	TGuardValue<bool> Guard(bStopping, true);
	bStopPending = false;
	InputStatus = bRecording ? TEXT("Recording stopped.") : TEXT("Playback stopped.");
	ReleaseHeld();
	bRecording = false;
	bReplay = false;
	PauseTime = -1.0;
}

void FEDbgPlaytest::TickInput(double Now, bool bFocused)
{
	if (!IsConfigured() || !SamePlayer(InputPlayer) || !CurrentMap().Equals(Policy.Map, ESearchCase::CaseSensitive))
	{
		StopInput();
		InputStatus = TEXT("Player, owner or map changed.");
		return;
	}
	if (!bFocused)
	{
		if (bReplay && (PauseTime < 0.0 || Now - InputStart > 2.0))
		{
			StopInput();
			InputStatus = TEXT("Playback cancelled on focus loss.");
		}
		else if (bRecording && PauseTime < 0.0)
		{
			PauseTime = Now;
			InputStatus = TEXT("Recording paused outside game focus.");
			ReleaseHeld();
		}
		return;
	}
	if (PauseTime >= 0.0)
	{
		InputStart += Now - PauseTime;
		PauseTime = -1.0;
		InputStatus = bReplay ? TEXT("Playing recording.") : TEXT("Recording game actions.");
	}
	const double ElapsedMs = (Now - InputStart) * 1000.0;
	if (bRecording && (ElapsedMs >= EDbgRecording::MaxDurationMs || Samples.Num() >= EDbgRecording::MaxSamples))
	{
		StopInput();
		InputStatus = TEXT("Recording limit reached.");
		return;
	}
	while (bReplay && Samples.IsValidIndex(Playhead) && Samples[Playhead].Milliseconds <= ElapsedMs)
	{
		const FEDbgInputSample& Sample = Samples[Playhead++];
		Record(Sample);
		Deliver(Sample);
		// A single game input may open a text field, transfer focus, or change worlds.
		// Remaining events due in this frame must not be delivered to that new target.
		if (bReplay && (!IsConfigured() || !SamePlayer(InputPlayer) || !HasInputFocus()
			|| !CurrentMap().Equals(Policy.Map, ESearchCase::CaseSensitive)))
		{
			StopInput();
			InputStatus = TEXT("Playback cancelled after a player, owner, map or focus change.");
			return;
		}
	}
	if (bReplay && Playhead >= Samples.Num())
	{
		StopInput();
		InputStatus = TEXT("Playback complete.");
	}
}

bool FEDbgPlaytest::Trim(int32 First, int32 Last)
{
	if (!IsConfigured() || bRecording || bReplay || bDelivering || First > Last || !Samples.IsValidIndex(First) || !Samples.IsValidIndex(Last)) return false;
	const int32 Origin = Samples[First].Milliseconds;
	Samples.SetNum(Last + 1);
	Samples.RemoveAt(0, First);
	for (auto& Sample : Samples) Sample.Milliseconds -= Origin;
	return true;
}

bool FEDbgPlaytest::SaveRecording(const FString& Id, FString& Error) const
{
	if (!IsConfigured() || Samples.IsEmpty() || bRecording || bReplay)
	{
		Error = TEXT("Stop a non-empty recording first.");
		return false;
	}
	TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("version"), 1);
	Root->SetStringField(TEXT("map"), Policy.Map);
	Root->SetStringField(TEXT("profile"), Policy.Profile);
	Root->SetStringField(TEXT("mapping"), Bindings.MappingId);
	Root->SetNumberField(TEXT("player"), Samples[0].Player);
	TArray<TSharedPtr<FJsonValue>> Rows;
	for (const FEDbgInputSample& Sample : Samples)
	{
		TArray<TSharedPtr<FJsonValue>> Row;
		Row.Add(MakeShared<FJsonValueNumber>(Sample.Milliseconds));
		Row.Add(MakeShared<FJsonValueString>(Sample.Action));
		Row.Add(MakeShared<FJsonValueNumber>(uint8(Sample.Phase)));
		Row.Add(MakeShared<FJsonValueNumber>(Sample.Value));
		Rows.Add(MakeShared<FJsonValueArray>(Row));
	}
	Root->SetArrayField(TEXT("events"), Rows);
	return EDbgRun::Publish(EDbgRun::EFile::Recording, Id, EFJson::ObjectToString(Root), Error);
}

bool FEDbgPlaytest::LoadRecording(const FString& Id, FString& Error)
{
	if (!IsConfigured() || bRecording || bReplay || bDelivering || Bindings.Inputs.IsEmpty())
	{
		Error = TEXT("Configure inputs and stop recording or playback first.");
		return false;
	}
	FString Json;
	if (!EDbgRun::Read(EDbgRun::EFile::Recording, Id, Json, Error)) return false;
	Error = TEXT("Invalid recording, player, map, profile or input mapping.");
	TSharedPtr<FJsonObject> Root;
	int32 Version = 0;
	int32 Player = 0;
	const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
	if (!EFJson::ParseObject(Json, Root) || !EDbgRecording::HasRecordingKeys(Json, *Root)
		|| !EDbgRecording::Integer(Root->Values.FindRef(TEXT("version")), 1, Version) || Version != 1
		|| !EDbgRecording::Matches(*Root, TEXT("map"), Policy.Map) || !EDbgRecording::Matches(*Root, TEXT("profile"), Policy.Profile)
		|| !EDbgRecording::Matches(*Root, TEXT("mapping"), Bindings.MappingId)
		|| !EDbgRecording::Integer(Root->Values.FindRef(TEXT("player")), MAX_int32, Player) || !ValidPlayer(Player)
		|| !Root->TryGetArrayField(TEXT("events"), Rows) || !Rows || Rows->IsEmpty() || Rows->Num() > EDbgRecording::MaxSamples)
	{
		return false;
	}
	TArray<FEDbgInputSample> Parsed;
	int32 Previous = 0;
	for (const auto& Item : *Rows)
	{
		FEDbgInputSample& Sample = Parsed.AddDefaulted_GetRef();
		Sample.Player = Player;
		if (!EDbgRecording::ReadEvent(Item, Bindings, Sample) || Sample.Milliseconds < Previous) return false;
		Previous = Sample.Milliseconds;
	}
	Samples = MoveTemp(Parsed);
	InputStatus = TEXT("Loaded recording.");
	Error.Reset();
	return true;
}

#endif
