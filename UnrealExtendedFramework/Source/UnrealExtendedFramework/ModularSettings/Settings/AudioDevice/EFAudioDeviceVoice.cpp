// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAudioDeviceSubsystem.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EFFrameworkMessages.h"
#include "Messages/EFMessageSubsystem.h"
#endif
#include "Audio/EFVoiceRouteProvider.h"
#include "Features/IModularFeatures.h"
#include "Status/EFServiceStatus.h"

namespace EFVoiceRouting
{
	using EState = EEFVoiceRequestState;

	static TArray<IEFVoiceRouteProvider*> Providers()
	{
		check(IsInGameThread());
		return IModularFeatures::Get().GetModularFeatureImplementations<IEFVoiceRouteProvider>(IEFVoiceRouteProvider::FeatureName());
	}

	static IEFVoiceRouteProvider* FindProvider(FName Name)
	{
		for (auto* Provider : Providers())
		{
			if (Provider->ProviderName() == Name) return Provider;
		}
		return nullptr;
	}

	static bool Contains(const TArray<FEFVoiceRouteOption>& Options, const FString& Id)
	{
		return Options.ContainsByPredicate([&Id](const FEFVoiceRouteOption& Option)
		{
			return Option.Id.Equals(Id, ESearchCase::CaseSensitive);
		});
	}

	static TArray<FEFVoiceRouteOption> Options(const TArray<FEFVoiceEndpoint>& Devices)
	{
		TArray<FEFVoiceRouteOption> Result;
		for (const auto& Device : Devices)
		{
			if (Device.Id.IsEmpty() || Device.Id == TEXT("Default") || Contains(Result, Device.Id)) continue;
			FEFVoiceRouteOption& Option = Result.AddDefaulted_GetRef();
			Option.Id = Device.Id;
			// Provider IDs may include account or hardware details. Use a neutral, numbered UI label.
			Option.Label = Device.Label.IsEmpty() ? NSLOCTEXT("EFVoiceSettings", "UnnamedVoiceDevice", "Unnamed device").ToString() : Device.Label;
		}
		Result.Sort([](const FEFVoiceRouteOption& A, const FEFVoiceRouteOption& B)
		{
			const int32 Comparison = A.Label.Compare(B.Label);
			return Comparison ? Comparison < 0 : A.Id.Compare(B.Id, ESearchCase::CaseSensitive) < 0;
		});
		return Result;
	}
}

TArray<FName> UEFAudioDeviceSubsystem::GetVoiceProviders() const
{
	TArray<FName> Names;
	for (auto* Provider : EFVoiceRouting::Providers()) Names.AddUnique(Provider->ProviderName());
	Names.Sort(FNameLexicalLess());
	return Names;
}

FEFVoiceRouteStatus UEFAudioDeviceSubsystem::GetVoiceRouteStatus(FName Provider) const
{
	FEFVoiceRouteStatus Route = VoiceRoutes.FindRef(Provider);
	Route.Provider = Provider;
	return Route;
}

FEFVoiceRouteStatus UEFAudioDeviceSubsystem::RefreshVoiceRoute(FName Provider)
{
	return UpdateVoiceRoute(GetVoiceRouteStatus(Provider));
}

EEFVoiceRequestState UEFAudioDeviceSubsystem::SelectVoiceDevice(FName Provider, EEFAudioDeviceType Direction, const FString& DeviceID)
{
	if (!bIsInitialized || bUpdatingVoiceRoute || Provider.IsNone() || DeviceID.Len() > 1024 ||
		(DeviceID.Contains(TEXT("\n")) || DeviceID.Contains(TEXT("\r")))) return EEFVoiceRequestState::Failed;
	FEFVoiceRouteStatus Route = GetVoiceRouteStatus(Provider);
	const bool bInput = Direction == EEFAudioDeviceType::Input;
	FString& Request = bInput ? Route.RequestedInput : Route.RequestedOutput;
	EEFVoiceRequestState& State = bInput ? Route.InputState : Route.OutputState;
	const FString Id = DeviceID.IsEmpty() || DeviceID == TEXT("Default") ? FString(TEXT("Default")) : DeviceID;
	if (!Request.Equals(Id, ESearchCase::CaseSensitive) || State == EEFVoiceRequestState::Failed) State = EEFVoiceRequestState::Unset;
	Request = Id;
	const auto Result = UpdateVoiceRoute(MoveTemp(Route));
	return bInput ? Result.InputState : Result.OutputState;
}

EEFVoiceRequestState UEFAudioDeviceSubsystem::SetVoiceInputGain(FName Provider, float Gain)
{
	if (!bIsInitialized || bUpdatingVoiceRoute || Provider.IsNone() ||
		!FMath::IsFinite(Gain) || Gain < 0.f || Gain > 2.f) return EEFVoiceRequestState::Failed;
	FEFVoiceRouteStatus Route = GetVoiceRouteStatus(Provider);
	if (Route.RequestedGain != Gain || Route.GainState == EEFVoiceRequestState::Failed) Route.GainState = EEFVoiceRequestState::Unset;
	Route.RequestedGain = Gain;
	return UpdateVoiceRoute(MoveTemp(Route)).GainState;
}

FEFVoiceRouteStatus UEFAudioDeviceSubsystem::UpdateVoiceRoute(FEFVoiceRouteStatus Route)
{
	using namespace EFVoiceRouting;
	if (!bIsInitialized || bUpdatingVoiceRoute || Route.Provider.IsNone()) return Route;
	{
		TGuardValue<bool> Updating(bUpdatingVoiceRoute, true);
		IEFVoiceRouteProvider* Adapter = FindProvider(Route.Provider);
		UGameInstance* Game = GetGameInstance();
		const FEFVoiceRouteSnapshot Snapshot = Adapter ? Adapter->Query(Game) : FEFVoiceRouteSnapshot{};
		const bool bNewSession = !Route.bReady || Route.Session != Snapshot.Session;
		Route.Session = Snapshot.Session;
		Route.bReady = Snapshot.bReady;
		Route.Inputs = Options(Snapshot.Inputs);
		Route.Outputs = Options(Snapshot.Outputs);
		Route.bCanSelectInput = Route.bReady && Snapshot.bCanSelectInput;
		Route.bCanSelectOutput = Route.bReady && Snapshot.bCanSelectOutput;
		Route.MaximumInputGain = Route.bReady && FMath::IsFinite(Snapshot.MaximumInputGain)
			? FMath::Min(Snapshot.MaximumInputGain, 2.f) : -1.f;

		// Submit once per choice/session. Deferred choices resume on reconnect. Refusals need an explicit retry.
		const auto Submit = [this, bNewSession](EState Previous, bool bKnown, bool bConfirmed, auto Send)
		{
			if (bConfirmed) return EState::Confirmed;
			if (!bNewSession)
			{
				// Missing telemetry cannot establish drift. Keep the request without replaying it.
				if (Previous == EState::Submitted || (Previous == EState::Confirmed && !bKnown)) return EState::Submitted;
				if (Previous == EState::Failed) return EState::Failed;
			}
			++VoiceSubmissions;
			if (Send()) return EState::Submitted;
			++VoiceFailures;
			return EState::Failed;
		};

		const auto DeviceState = [&](bool bInput, EState Previous, const FString& Request, const TOptional<FString>& Effective)
		{
			if (Request.IsEmpty()) return EState::Unset;
			if (!Route.bReady) return EState::WaitingForProvider;
			if (!(bInput ? Route.bCanSelectInput : Route.bCanSelectOutput)) return EState::Unsupported;
			const FString Id = Request == TEXT("Default") ? FString() : Request;
			if (!Id.IsEmpty() && !Contains(bInput ? Route.Inputs : Route.Outputs, Id)) return EState::WaitingForDevice;
			return Submit(Previous, Effective.IsSet(), Effective.IsSet() && Effective.GetValue().Equals(Id, ESearchCase::CaseSensitive),
				[&]() { return Adapter->SubmitDevice(Game, bInput, Id); });
		};
		Route.InputState = DeviceState(true, Route.InputState, Route.RequestedInput, Snapshot.EffectiveInput);
		Route.OutputState = DeviceState(false, Route.OutputState, Route.RequestedOutput, Snapshot.EffectiveOutput);

		if (Route.RequestedGain < 0.f) Route.GainState = EState::Unset;
		else if (!Route.bReady) Route.GainState = EState::WaitingForProvider;
		else if (Route.RequestedGain > Route.MaximumInputGain) Route.GainState = EState::Unsupported;
		else
		{
			const bool bKnown = Snapshot.EffectiveInputGain.IsSet() && FMath::IsFinite(Snapshot.EffectiveInputGain.GetValue());
			Route.GainState = Submit(Route.GainState, bKnown,
				bKnown && FMath::IsNearlyEqual(Snapshot.EffectiveInputGain.GetValue(), Route.RequestedGain),
				[&]() { return Adapter->SubmitInputGain(Game, Route.RequestedGain); });
		}
	}
	const FEFVoiceRouteStatus* Previous = VoiceRoutes.Find(Route.Provider);
	if (!Previous || !(*Previous == Route))
	{
		VoiceRoutes.Add(Route.Provider, Route);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		if (auto* Bus = UEFMessageSubsystem::Get(this))
		{
			Bus->PublishFrom(this, EFFrameworkMessages::VoiceRouteChanged, FEFVoiceRouteChangedMessage{ Route.Provider });
			// A listener may switch routes or close the subsystem during delivery.
			const auto* Current = VoiceRoutes.Find(Route.Provider);
			if (!bIsInitialized || !Current || !(*Current == Route)) return Route;
		}
#endif
		// The event carries a copy. Listeners can request another provider without invalidating the map entry.
		OnVoiceRouteChanged.Broadcast(Route);
	}
	return Route;
}

void UEFAudioDeviceSubsystem::RegisterDeviceStatus()
{
#if !UE_BUILD_SHIPPING
	DeviceStatusHandle = FEFServiceStatusRegistry::Register(TEXT("Audio.Devices"), [Weak = TWeakObjectPtr<UEFAudioDeviceSubsystem>(this)]()
	{
		FEFServiceStatus Result;
		const auto* Devices = Weak.Get();
		if (!Devices) return Result;
		const auto& Output = Devices->OutputStatus;
		Result.State = Output.State == EEFAudioOutputState::Silent || Output.bMutedBySystem || Output.bChosenDeviceRefused
			? EEFServiceState::Degraded : EEFServiceState::Ready;
		Result.Summary = FString::Printf(TEXT("Output %s, %d authorized meter(s), %d voice route(s)"),
			*UEnum::GetValueAsString(Output.State), Devices->InputMeters.Num(), Devices->VoiceRoutes.Num());
		Result.Details.Add(TEXT("Voice submissions"), FString::FromInt(Devices->VoiceSubmissions));
		Result.Details.Add(TEXT("Voice failures"), FString::FromInt(Devices->VoiceFailures));
		for (const auto& Pair : Devices->VoiceRoutes)
		{
			const auto& Value = Pair.Value;
			Result.Details.Add(Pair.Key.ToString(), FString::Printf(TEXT("Input %s, output %s, gain %s"),
				*UEnum::GetValueAsString(Value.InputState), *UEnum::GetValueAsString(Value.OutputState),
				*UEnum::GetValueAsString(Value.GainState)));
		}
		return Result;
	});
#endif
}
