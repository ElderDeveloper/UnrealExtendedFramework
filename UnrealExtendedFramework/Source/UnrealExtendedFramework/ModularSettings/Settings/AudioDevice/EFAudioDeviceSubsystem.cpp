// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAudioDeviceSubsystem.h"

#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EFFrameworkMessages.h"
#include "Messages/EFMessageSubsystem.h"
#endif
#include "EFAudioOutputRoute.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioDeviceNotificationSubsystem.h"
#include "AudioMixerBlueprintLibrary.h"
#include "AudioMixerDevice.h"
#include "AudioThread.h"
#include "Async/Async.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "HAL/PlatformTime.h"
#include "UnrealExtendedFramework.h"
#include "Voice.h"
#include "Modules/ModuleManager.h"
#include "Status/EFServiceStatus.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWaveProcedural.h"
#include "Interfaces/VoiceCapture.h"
#if PLATFORM_WINDOWS && WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"
#endif

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <audioclient.h>
#include <audiopolicy.h>
#if __has_include(<spatialaudioclient.h>)
#include <spatialaudioclient.h>
#endif
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <functiondiscoverykeys_devpkey.h>
#include "Microsoft/COMPointer.h"
#include "Windows/HideWindowsPlatformTypes.h"
// These pull in <windows.h>, whose RemoveDirectory macro UE's PostWindowsApi.h does not undefine (it does
// CopyFile, MoveFile and the rest). Left defined, it renames UEFFileLibrary::RemoveDirectory to
// RemoveDirectoryW in later files of the same unity blob, and the link fails.
#undef RemoveDirectory
#endif

#if PLATFORM_WINDOWS
/** What the audio mixer plays on. Read on the audio thread, which is where the engine changes it. */
struct FEFMixerOutput
{
	bool bExists = false;
	/** No device opened: the mixer runs on and throws its buffers away. */
	bool bSilent = false;
	FString DeviceID;
	FString DeviceName;
};

/** The meter interfaces stay in the same game-thread apartment until invalidation/deinitialization. */
struct FEFAudioWindowsMeterCache
{
	struct FEndpoint
	{
		TComPtr<IMMDevice> Device;
		TComPtr<IAudioMeterInformation> Meter;
	};

	~FEFAudioWindowsMeterCache()
	{
		check(IsInGameThread());
		Endpoints.Empty();
		Enumerator = nullptr;
		if (bOwnsApartment) CoUninitialize();
	}

	bool EnsureEnumerator()
	{
		check(IsInGameThread());
		if (!bApartmentReady)
		{
			const HRESULT Result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
			if (FAILED(Result) && Result != RPC_E_CHANGED_MODE) return false;
			bOwnsApartment = SUCCEEDED(Result);
			bApartmentReady = true;
		}
		if (!Enumerator.IsValid())
		{
			CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&Enumerator));
		}
		return Enumerator.IsValid();
	}

	bool TryReadPeak(const FEFAudioDeviceInfo& DeviceInfo, EEFAudioDeviceType DeviceType, float& OutPeak);

	TComPtr<IMMDeviceEnumerator> Enumerator;
	TMap<FString, FEndpoint> Endpoints;
	bool bOwnsApartment = false;
	bool bApartmentReady = false;
};
#endif

namespace
{
	constexpr float DeviceMonitorIntervalSeconds = 2.0f;
	// A PIE session may share a mixer with another game instance. One reference per
	// subsystem using this device, regardless of how many of its widgets are open.
	TMap<int64, int32> OutputAnalysisUsers;
	/** Requests a connected, chosen device may leave unanswered before the system's default stands in for it. */
	constexpr int32 OutputMovesBeforeRefusal = 2;
	constexpr float InputLevelCaptureRetryIntervalSeconds = 0.35f;
	constexpr int32 InputLevelCaptureMaxRetryAttempts = 12;
	const FString DefaultDeviceId = TEXT("Default");
	constexpr float InputLevelBoost = 10.0f;
	constexpr int32 MonitorSampleRate = 16000;
	constexpr uint32 MonitorBytesPerSecond = MonitorSampleRate * sizeof(int16);
	constexpr float OutputLevelBoost = 6.0f;

	bool IsSameDeviceIdentity(const FEFAudioDeviceInfo& Left, const FEFAudioDeviceInfo& Right)
	{
		return Left.DeviceType == Right.DeviceType
			&& Left.DeviceID == Right.DeviceID
			&& Left.Backend == Right.Backend;
	}

	FString MakeDeviceAliasKey(EEFAudioDeviceType DeviceType, const FString& DeviceID)
	{
		return FString::Printf(TEXT("%d:%s"), static_cast<int32>(DeviceType), *DeviceID);
	}

#if PLATFORM_WINDOWS
	/** The mixer keeps to itself whether it fell back to its silent device; a member named through a derived class is legal. */
	struct FMixerPlatformPeek : Audio::IAudioMixerPlatformInterface
	{
		static bool IsSilent(const Audio::IAudioMixerPlatformInterface& Platform)
		{
			return Platform.*(&FMixerPlatformPeek::bIsUsingNullDevice);
		}
	};

	/** The mixer's platform side, for the audio thread only: an audio device is never torn down under a running command. */
	Audio::IAudioMixerPlatformInterface* FindMixerPlatform(const Audio::FDeviceId AudioDeviceId)
	{
		FAudioDeviceManager* Manager = FAudioDeviceManager::Get();
		FAudioDevice* Device = Manager ? Manager->GetAudioDeviceRaw(AudioDeviceId) : nullptr;
		return Device ? static_cast<Audio::FMixerDevice*>(Device)->GetAudioMixerPlatform() : nullptr;
	}

	struct FWindowsAudioDeviceSnapshot
	{
		TArray<FEFAudioDeviceInfo> Devices;
		/** The endpoint asked about, when the system's volume mixer silences this process there. */
		FString MutedOutputDeviceID;
		bool bOutputComplete = false;
		bool bInputComplete = false;

		void RetainIncompleteFlows(const TArray<FEFAudioDeviceInfo>& Previous)
		{
			const auto IsIncomplete = [this](const FEFAudioDeviceInfo& Device)
			{
				return Device.DeviceType == EEFAudioDeviceType::Input ? !bInputComplete : !bOutputComplete;
			};
			Devices.RemoveAll(IsIncomplete);
			for (const FEFAudioDeviceInfo& Device : Previous)
			{
				if (Device.Backend == EEFAudioDeviceBackend::WindowsCoreAudio && IsIncomplete(Device)) Devices.Add(Device);
			}
		}
	};

	FString GetWindowsDeviceId(IMMDevice* Device)
	{
		LPWSTR RawDeviceID = nullptr;
		if (FAILED(Device->GetId(&RawDeviceID)) || !RawDeviceID)
		{
			return FString();
		}

		FString DeviceID(RawDeviceID);
		CoTaskMemFree(RawDeviceID);
		return DeviceID;
	}

	FString GetWindowsDeviceName(IMMDevice* Device, const FString& FallbackName)
	{
		IPropertyStore* PropertyStore = nullptr;
		if (FAILED(Device->OpenPropertyStore(STGM_READ, &PropertyStore)) || !PropertyStore)
		{
			return FallbackName;
		}

		PROPVARIANT FriendlyName;
		PropVariantInit(&FriendlyName);
		FString DeviceName = FallbackName;
		if (SUCCEEDED(PropertyStore->GetValue(PKEY_Device_FriendlyName, &FriendlyName)) && FriendlyName.vt == VT_LPWSTR && FriendlyName.pwszVal)
		{
			DeviceName = FriendlyName.pwszVal;
		}

		PropVariantClear(&FriendlyName);
		PropertyStore->Release();
		return DeviceName;
	}

	FString ResolveWindowsEndpointId(IMMDeviceEnumerator* DeviceEnumerator, const FEFAudioDeviceInfo& DeviceInfo, EEFAudioDeviceType DeviceType)
	{
		const EDataFlow DataFlow = DeviceType == EEFAudioDeviceType::Input ? eCapture : eRender;
		// A concrete endpoint can also be the OS default. Only the synthetic Default row follows OS changes.
		if (DeviceInfo.Backend == EEFAudioDeviceBackend::PlatformDefault || DeviceInfo.DeviceID.Equals(DefaultDeviceId, ESearchCase::IgnoreCase))
		{
			IMMDevice* DefaultEndpoint = nullptr;
			if (SUCCEEDED(DeviceEnumerator->GetDefaultAudioEndpoint(DataFlow, eConsole, &DefaultEndpoint)) && DefaultEndpoint)
			{
				const FString DefaultEndpointID = GetWindowsDeviceId(DefaultEndpoint);
				DefaultEndpoint->Release();
				return DefaultEndpointID;
			}

			return FString();
		}

		if (DeviceInfo.Backend == EEFAudioDeviceBackend::WindowsCoreAudio)
		{
			return DeviceInfo.DeviceID;
		}

		IMMDeviceCollection* DeviceCollection = nullptr;
		if (FAILED(DeviceEnumerator->EnumAudioEndpoints(DataFlow, DEVICE_STATE_ACTIVE, &DeviceCollection)) || !DeviceCollection)
		{
			return FString();
		}

		FString ResolvedDeviceID;
		UINT DeviceCount = 0;
		DeviceCollection->GetCount(&DeviceCount);
		for (UINT DeviceIndex = 0; DeviceIndex < DeviceCount; ++DeviceIndex)
		{
			IMMDevice* Device = nullptr;
			if (FAILED(DeviceCollection->Item(DeviceIndex, &Device)) || !Device)
			{
				continue;
			}

			const FString CandidateID = GetWindowsDeviceId(Device);
			const FString CandidateName = GetWindowsDeviceName(Device, CandidateID);
			if (DeviceInfo.DeviceID == CandidateID || CandidateName.Equals(DeviceInfo.DeviceName, ESearchCase::IgnoreCase))
			{
				ResolvedDeviceID = CandidateID;
				Device->Release();
				break;
			}

			Device->Release();
		}

		DeviceCollection->Release();
		return ResolvedDeviceID;
	}

	/** This process's own volume on an endpoint, as the system's volume mixer shows it. XAudio2 plays in the default session. */
	TComPtr<ISimpleAudioVolume> OpenProcessVolume(IMMDeviceEnumerator* DeviceEnumerator, const FString& EndpointID)
	{
		TComPtr<IMMDevice> Device;
		TComPtr<IAudioSessionManager> Sessions;
		TComPtr<ISimpleAudioVolume> Volume;
		if (!EndpointID.IsEmpty() && SUCCEEDED(DeviceEnumerator->GetDevice(*EndpointID, &Device)) && Device.IsValid()
			&& SUCCEEDED(Device->Activate(__uuidof(IAudioSessionManager), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&Sessions)))
			&& Sessions.IsValid())
		{
			Sessions->GetSimpleAudioVolume(nullptr, 0, &Volume);
		}
		return Volume;
	}

	constexpr float InaudibleProcessVolume = 0.005f;

	bool IsProcessMuted(ISimpleAudioVolume* Volume)
	{
		BOOL bMuted = 0;
		float Level = 1.0f;
		return Volume && ((SUCCEEDED(Volume->GetMute(&bMuted)) && bMuted)
			|| (SUCCEEDED(Volume->GetMasterVolume(&Level)) && Level < InaudibleProcessVolume));
	}

	/** Mutes this process on an endpoint, or lifts the mute; lifting it also raises a volume of zero. */
	void SetProcessMuted(const FString& EndpointID, const bool bMuted)
	{
		const HRESULT CoInitializeResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		if (FAILED(CoInitializeResult) && CoInitializeResult != RPC_E_CHANGED_MODE)
		{
			return;
		}
		{
			TComPtr<IMMDeviceEnumerator> DeviceEnumerator;
			if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&DeviceEnumerator))) && DeviceEnumerator.IsValid())
			{
				if (const TComPtr<ISimpleAudioVolume> Volume = OpenProcessVolume(DeviceEnumerator.Get(), EndpointID); Volume.IsValid())
				{
					float Level = 1.0f;
					Volume->SetMute(bMuted, nullptr);
					if (!bMuted && SUCCEEDED(Volume->GetMasterVolume(&Level)) && Level < InaudibleProcessVolume)
					{
						Volume->SetMasterVolume(1.0f, nullptr);
					}
				}
			}
		}
		if (SUCCEEDED(CoInitializeResult))
		{
			CoUninitialize();
		}
	}

	/** The name of an endpoint the system knows, connected or not. Empty for an id it does not. */
	FString ReadWindowsEndpointName(const FString& EndpointID, const EEFAudioDeviceType DeviceType)
	{
		FString DeviceName;
		const HRESULT CoInitializeResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		if (FAILED(CoInitializeResult) && CoInitializeResult != RPC_E_CHANGED_MODE)
		{
			return DeviceName;
		}
		{
			TComPtr<IMMDeviceEnumerator> DeviceEnumerator;
			TComPtr<IMMDevice> Device;
			TComPtr<IMMEndpoint> Endpoint;
			EDataFlow DataFlow = eAll;
			if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&DeviceEnumerator))) && DeviceEnumerator.IsValid()
				&& SUCCEEDED(DeviceEnumerator->GetDevice(*EndpointID, &Device)) && Device.IsValid()
				&& SUCCEEDED(Device->QueryInterface(IID_PPV_ARGS(&Endpoint))) && SUCCEEDED(Endpoint->GetDataFlow(&DataFlow))
				&& DataFlow == (DeviceType == EEFAudioDeviceType::Input ? eCapture : eRender))
			{
				DeviceName = GetWindowsDeviceName(Device.Get(), FString());
			}
		}
		if (SUCCEEDED(CoInitializeResult))
		{
			CoUninitialize();
		}
		return DeviceName;
	}

	/**
	 * Every COM interface and its apartment stay on the calling thread. No UObject is accessed here.
	 * PlayingDeviceID is the endpoint to look up this process's mute on; empty to leave that out.
	 */
	FWindowsAudioDeviceSnapshot ReadWindowsAudioDevices(const FString& PlayingDeviceID = FString())
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(EFAudioDevices_WindowsEnumeration);
		FWindowsAudioDeviceSnapshot Snapshot;
		const HRESULT CoInitializeResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		const bool bShouldUninitializeCOM = SUCCEEDED(CoInitializeResult);
		if (FAILED(CoInitializeResult) && CoInitializeResult != RPC_E_CHANGED_MODE)
		{
			return Snapshot;
		}

		IMMDeviceEnumerator* DeviceEnumerator = nullptr;
		const HRESULT Result = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&DeviceEnumerator));
		if (SUCCEEDED(Result) && DeviceEnumerator)
		{
			auto EnumerateEndpoints = [&Snapshot, DeviceEnumerator](EDataFlow DataFlow, EEFAudioDeviceType DeviceType)
			{
				FString DefaultEndpointID;
				IMMDevice* DefaultEndpoint = nullptr;
				const HRESULT DefaultResult = DeviceEnumerator->GetDefaultAudioEndpoint(DataFlow, eConsole, &DefaultEndpoint);
				// No default is a valid state, including after the last endpoint is unplugged.
				bool bDefaultKnown = DefaultResult == HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
				if (SUCCEEDED(DefaultResult) && DefaultEndpoint)
				{
					DefaultEndpointID = GetWindowsDeviceId(DefaultEndpoint);
					bDefaultKnown = !DefaultEndpointID.IsEmpty();
					DefaultEndpoint->Release();
				}

				IMMDeviceCollection* DeviceCollection = nullptr;
				if (FAILED(DeviceEnumerator->EnumAudioEndpoints(DataFlow, DEVICE_STATE_ACTIVE, &DeviceCollection)) || !DeviceCollection)
				{
					return false;
				}

				UINT DeviceCount = 0;
				bool bComplete = SUCCEEDED(DeviceCollection->GetCount(&DeviceCount));
				for (UINT DeviceIndex = 0; DeviceIndex < DeviceCount; ++DeviceIndex)
				{
					IMMDevice* Device = nullptr;
					if (FAILED(DeviceCollection->Item(DeviceIndex, &Device)) || !Device)
					{
						bComplete = false;
						continue;
					}

					const FString DeviceID = GetWindowsDeviceId(Device);
					if (DeviceID.IsEmpty())
					{
						bComplete = false;
					}
					else
					{
						FEFAudioDeviceInfo& DeviceInfo = Snapshot.Devices.AddDefaulted_GetRef();
						DeviceInfo.DeviceName = GetWindowsDeviceName(Device, DeviceID);
						DeviceInfo.DeviceID = DeviceID;
						DeviceInfo.bIsDefaultDevice = DeviceID == DefaultEndpointID;
						DeviceInfo.bIsInputDevice = DeviceType == EEFAudioDeviceType::Input;
						DeviceInfo.bIsConnected = true;
						DeviceInfo.bCanBeSelected = true;
						DeviceInfo.DeviceType = DeviceType;
						DeviceInfo.Backend = EEFAudioDeviceBackend::WindowsCoreAudio;
						DeviceInfo.BackendName = TEXT("Windows CoreAudio");
					}
					Device->Release();
				}

				DeviceCollection->Release();
				return bComplete && bDefaultKnown;
			};

			Snapshot.bOutputComplete = EnumerateEndpoints(eRender, EEFAudioDeviceType::Output);
			Snapshot.bInputComplete = EnumerateEndpoints(eCapture, EEFAudioDeviceType::Input);
			if (IsProcessMuted(OpenProcessVolume(DeviceEnumerator, PlayingDeviceID).Get()))
			{
				Snapshot.MutedOutputDeviceID = PlayingDeviceID;
			}
			DeviceEnumerator->Release();
		}

		if (bShouldUninitializeCOM)
		{
			CoUninitialize();
		}
		return Snapshot;
	}
#endif
}

#if PLATFORM_WINDOWS
bool FEFAudioWindowsMeterCache::TryReadPeak(const FEFAudioDeviceInfo& DeviceInfo,
	EEFAudioDeviceType DeviceType, float& OutPeak)
{
	check(IsInGameThread());
	OutPeak = 0.f;
	for (int32 Attempt = 0; Attempt < 2; ++Attempt)
	{
		// Only initial backend failure uses the platform/voice fallback; a failed endpoint query stays zero.
		if (!EnsureEnumerator()) return Attempt > 0;
		// The default is resolved live, rather than keeping yesterday's endpoint until the next monitor poll.
		const FString EndpointID = ResolveWindowsEndpointId(Enumerator.Get(), DeviceInfo, DeviceType);
		FEndpoint* Endpoint = EndpointID.IsEmpty() ? nullptr : Endpoints.Find(EndpointID);
		if (!Endpoint && !EndpointID.IsEmpty())
		{
			FEndpoint Created;
			if (SUCCEEDED(Enumerator->GetDevice(*EndpointID, &Created.Device)) && Created.Device.IsValid()
				&& SUCCEEDED(Created.Device->Activate(__uuidof(IAudioMeterInformation), CLSCTX_ALL, nullptr,
					reinterpret_cast<void**>(&Created.Meter))) && Created.Meter.IsValid())
			{
				Endpoint = &Endpoints.Add(EndpointID, MoveTemp(Created));
			}
		}
		if (Endpoint)
		{
			// Do not keep a pointer into the map across COM calls that could pump a device notification.
			const FEndpoint ActiveEndpoint = *Endpoint;
			DWORD State = 0;
			float Peak = 0.f;
			if (SUCCEEDED(ActiveEndpoint.Device->GetState(&State)) && (State & DEVICE_STATE_ACTIVE)
				&& SUCCEEDED(ActiveEndpoint.Meter->GetPeakValue(&Peak)))
			{
				OutPeak = Peak;
				return true;
			}
		}
		// Device loss or a disconnected COM server invalidates interfaces, not the last measured level.
		// One fresh activation retries this query; persistent failure keeps the old zero-level result.
		Endpoints.Empty();
		Enumerator = nullptr;
	}
	return true;
}
#endif

void UEFAudioDeviceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	bIsInitialized = true;
	ConfirmedInput.Reset();
	ConfirmedOutput.Reset();
	LastError.Reset();
	ActiveOutputDeviceID = DefaultDeviceId;
	ActiveInputDeviceID = DefaultDeviceId;
	ChosenOutputDeviceID = DefaultDeviceId;
	OutputStatus = FEFAudioOutputStatus();

	RegisterDeviceStatus();
	RefreshDeviceCache(false);
	MeterCleanup = FWorldDelegates::OnWorldCleanup.AddUObject(this, &ThisClass::OnMeterWorldCleanup);
	BindDeviceEvents();
	StartDeviceMonitoring();
}

void UEFAudioDeviceSubsystem::Deinitialize()
{
	bIsInitialized = false;
#if PLATFORM_WINDOWS
	++WindowsDeviceSnapshotGeneration;
	WindowsMeterCache.Reset();
	if (PinnedAudioDeviceId != INDEX_NONE)
	{
		// The audio device can outlive this game instance (the editor's does): give it back following the system.
		FAudioThread::RunCommandOnAudioThread([AudioDeviceId = static_cast<Audio::FDeviceId>(PinnedAudioDeviceId)]()
		{
			if (Audio::IAudioMixerPlatformInterface* Platform = FindMixerPlatform(AudioDeviceId))
			{
				Platform->SetIsListeningForDeviceEvents(true);
			}
		});
		PinnedAudioDeviceId = INDEX_NONE;
	}
#endif
	UnbindDeviceEvents();
	StopDeviceMonitoring();
	FWorldDelegates::OnWorldCleanup.Remove(MeterCleanup);
	RevokeMicrophonePermission();
	StopOutputAnalysis();
	OnDeviceCacheChanged.Clear();
	StopOutputTest();
	OutputHardwareProbe.Unbind();
	VoiceRoutes.Reset();
	OnVoiceRouteChanged.Clear();
	if (DeviceStatusHandle != INDEX_NONE)
	{
		FEFServiceStatusRegistry::Unregister(DeviceStatusHandle);
		DeviceStatusHandle = INDEX_NONE;
	}
	OutputDevices.Empty();
	InputDevices.Empty();
	KnownDeviceNames.Empty();
	ActiveOutputDeviceID = DefaultDeviceId;
	ActiveInputDeviceID = DefaultDeviceId;
	ChosenOutputDeviceID = DefaultDeviceId;
	OutputStatus = FEFAudioOutputStatus();
	LastError.Reset();

	Super::Deinitialize();
}

UEFAudioDeviceSubsystem* UEFAudioDeviceSubsystem::GetAudioDeviceSubsystem(const UObject* WorldContextObject)
{
	if (!WorldContextObject)
	{
		return nullptr;
	}

	if (const UGameInstance* GameInstance = Cast<UGameInstance>(WorldContextObject))
	{
		return GameInstance->GetSubsystem<UEFAudioDeviceSubsystem>();
	}

	// Local settings can register before their game instance has a playable world.
	if (const auto* Game = WorldContextObject->GetTypedOuter<UGameInstance>())
	{
		return Game->GetSubsystem<UEFAudioDeviceSubsystem>();
	}
	if (!GEngine)
	{
		return nullptr;
	}

	if (const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull))
	{
		if (UGameInstance* GameInstance = World->GetGameInstance())
		{
			return GameInstance->GetSubsystem<UEFAudioDeviceSubsystem>();
		}
	}

	return nullptr;
}

FEFAudioOutputHardware UEFAudioDeviceSubsystem::GetOutputCapabilities()
{
	check(IsInGameThread());
	const FString Endpoint = OutputStatus.DeviceID;
	if (OutputHardwareProbe.IsBound()) return OutputHardwareProbe.Execute(Endpoint);
	FEFAudioOutputHardware Result;
#if PLATFORM_WINDOWS
	// Probe the verified destination, which may be the fallback. An unopened mixer has no known format.
	if (Endpoint.IsEmpty()) return Result;
	if (!WindowsMeterCache.IsValid()) WindowsMeterCache = MakeShared<FEFAudioWindowsMeterCache>();
	const TSharedPtr<FEFAudioWindowsMeterCache> Cache = WindowsMeterCache;
	TComPtr<IMMDevice> Device;
	if (!Cache->EnsureEnumerator() || FAILED(Cache->Enumerator->GetDevice(*Endpoint, &Device)) || !Device.IsValid()) return Result;

	TComPtr<IAudioClient> Audio;
	if (SUCCEEDED(Device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&Audio))) && Audio.IsValid())
	{
		WAVEFORMATEX* Format = nullptr;
		if (SUCCEEDED(Audio->GetMixFormat(&Format)) && Format)
		{
			Result.SampleRate = static_cast<int32>(Format->nSamplesPerSec);
			Result.Channels = Format->nChannels;
			Result.bFormatKnown = Result.SampleRate > 0 && Result.Channels > 0;
		}
		CoTaskMemFree(Format);
	}
#if defined(__ISpatialAudioClient_INTERFACE_DEFINED__)
	TComPtr<ISpatialAudioClient> Spatial;
	const HRESULT Activated = Device->Activate(__uuidof(ISpatialAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&Spatial));
	UINT32 Count = 0;
	if (SUCCEEDED(Activated) && Spatial.IsValid() && SUCCEEDED(Spatial->GetMaxDynamicObjectCount(&Count)))
	{
		Result.MaxDynamicObjects = static_cast<int32>(Count);
		Result.SpatialObjects = Count ? EEFSpatialAudioSupport::Available : EEFSpatialAudioSupport::Unavailable;
	}
	else if (Activated == E_NOINTERFACE) Result.SpatialObjects = EEFSpatialAudioSupport::Unavailable;
#endif
#endif
	return Result;
}

bool UEFAudioDeviceSubsystem::TestOutput(USoundBase* Clip, float Gain)
{
	UWorld* World = ResolveWorld();
	if (!bIsInitialized || !World || World->bIsTearingDown || World->GetNetMode() == NM_DedicatedServer ||
		!IsValid(Clip) || !FMath::IsFinite(Gain) || Gain <= 0.f) return false;
	StopMicrophoneMonitor();
	StopOutputTest();
	OutputTest = UGameplayStatics::SpawnSound2D(World, Clip, FMath::Min(Gain, 1.f));
	if (!OutputTest.IsValid()) return false;
	// Real time even if the settings menu pauses the game. Do not trust an arbitrary clip's duration.
	OutputTestTimer = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		OutputTestTimer.Reset();
		StopOutputTest();
		return false;
	}), 3.f);
	return true;
}

void UEFAudioDeviceSubsystem::StopOutputTest()
{
	if (OutputTestTimer.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(OutputTestTimer);
	OutputTestTimer.Reset();
	UAudioComponent* Test = OutputTest.Get();
	OutputTest.Reset();
	if (Test) Test->Stop();
}

void UEFAudioDeviceSubsystem::RestartDeviceMonitoring()
{
	StopDeviceMonitoring();
	StartDeviceMonitoring();
}

void UEFAudioDeviceSubsystem::RefreshDeviceList()
{
	RefreshDeviceCache(true);
	StartDeviceMonitoring();
	VerifyOutput();
}

TArray<FEFAudioDeviceInfo> UEFAudioDeviceSubsystem::GetAllDevices() const
{
	return BuildAllDevices();
}

TArray<FEFAudioDeviceInfo> UEFAudioDeviceSubsystem::GetOutputDevices() const
{
	return OutputDevices;
}

TArray<FEFAudioDeviceInfo> UEFAudioDeviceSubsystem::GetInputDevices() const
{
	return InputDevices;
}

FEFAudioDeviceInfo UEFAudioDeviceSubsystem::GetDefaultOutputDevice() const
{
	return FindDefaultDevice(EEFAudioDeviceType::Output);
}

FEFAudioDeviceInfo UEFAudioDeviceSubsystem::GetDefaultInputDevice() const
{
	return FindDefaultDevice(EEFAudioDeviceType::Input);
}

FEFAudioDeviceInfo UEFAudioDeviceSubsystem::GetActiveOutputDevice() const
{
	return FindActiveDevice(EEFAudioDeviceType::Output);
}

FEFAudioDeviceInfo UEFAudioDeviceSubsystem::GetActiveInputDevice() const
{
	return FindActiveDevice(EEFAudioDeviceType::Input);
}

bool UEFAudioDeviceSubsystem::SetOutputDevice(const FString& DeviceID)
{
	return SelectOutputDevice(DeviceID) == EEFAudioDeviceSelectionResult::Success;
}

bool UEFAudioDeviceSubsystem::SetInputDevice(const FString& DeviceID)
{
	return SelectInputDevice(DeviceID) == EEFAudioDeviceSelectionResult::Success;
}

EEFAudioDeviceSelectionResult UEFAudioDeviceSubsystem::SelectOutputDevice(const FString& DeviceID)
{
	return SelectDevice(DeviceID, EEFAudioDeviceType::Output);
}

EEFAudioDeviceSelectionResult UEFAudioDeviceSubsystem::SelectInputDevice(const FString& DeviceID)
{
	return SelectDevice(DeviceID, EEFAudioDeviceType::Input);
}

FString UEFAudioDeviceSubsystem::GetChosenDeviceID(const EEFAudioDeviceType DeviceType) const
{
	return DeviceType == EEFAudioDeviceType::Input ? ActiveInputDeviceID : ChosenOutputDeviceID;
}

bool UEFAudioDeviceSubsystem::FindKnownDevice(const EEFAudioDeviceType DeviceType, const FString& DeviceID, FEFAudioDeviceInfo& OutDevice) const
{
	const FString NormalizedDeviceID = NormalizeDeviceId(DeviceID);
	if (const FEFAudioDeviceInfo* Connected = FindDevice(NormalizedDeviceID, DeviceType))
	{
		OutDevice = *Connected;
		return true;
	}

	FString DeviceName = KnownDeviceNames.FindRef(MakeDeviceAliasKey(DeviceType, NormalizedDeviceID));
#if PLATFORM_WINDOWS
	if (DeviceName.IsEmpty())
	{
		DeviceName = ReadWindowsEndpointName(NormalizedDeviceID, DeviceType);
	}
#endif
	if (DeviceName.IsEmpty())
	{
		return false;
	}

	OutDevice = FEFAudioDeviceInfo();
	OutDevice.DeviceID = NormalizedDeviceID;
	OutDevice.DeviceName = DeviceName;
	OutDevice.DeviceType = DeviceType;
	OutDevice.bIsInputDevice = DeviceType == EEFAudioDeviceType::Input;
	OutDevice.bCanBeSelected = true;
#if PLATFORM_WINDOWS
	OutDevice.Backend = EEFAudioDeviceBackend::WindowsCoreAudio;
#else
	OutDevice.Backend = EEFAudioDeviceBackend::Unknown;
	OutDevice.bCanBeSelected = false;
#endif
	OutDevice.BackendName = GetBackendName(OutDevice.Backend);
	return true;
}

FEFAudioDeviceCapabilities UEFAudioDeviceSubsystem::GetCapabilities() const
{
	return BuildCapabilities();
}

FString UEFAudioDeviceSubsystem::GetLastError() const
{
	return LastError;
}

bool UEFAudioDeviceSubsystem::IsInputDeviceSelectionSupported() const
{
	return HasSelectableDevice(EEFAudioDeviceType::Input);
}

bool UEFAudioDeviceSubsystem::IsOutputDeviceSelectionSupported() const
{
	return HasSelectableDevice(EEFAudioDeviceType::Output);
}

bool UEFAudioDeviceSubsystem::BeginInputMeter(UObject* Consumer, bool bMicrophonePermissionGranted)
{
	check(IsInGameThread());
	UWorld* World = ResolveWorld();
	if (!bIsInitialized || !bMicrophonePermissionGranted || !IsValid(Consumer) || !World || World->bIsTearingDown
		|| World->GetNetMode() == NM_DedicatedServer || GetAudioDeviceSubsystem(Consumer) != this)
	{
		if (!bMicrophonePermissionGranted) RevokeMicrophonePermission();
		else EndInputMeter(Consumer);
		return false;
	}

	PruneInputMeters();
	InputMeters.Add(Consumer, World);
	return true;
}

bool UEFAudioDeviceSubsystem::HasInputMeter(UObject* Consumer) const
{
	if (!IsValid(Consumer)) return false;
	const auto* World = InputMeters.Find(Consumer);
	return World && World->IsValid() && World->Get() == ResolveWorld() && !World->Get()->bIsTearingDown &&
		GetAudioDeviceSubsystem(Consumer) == this;
}

void UEFAudioDeviceSubsystem::EndInputMeter(UObject* Consumer)
{
	check(IsInGameThread());
	if (Consumer) InputMeters.Remove(Consumer);
	if (InputMeters.IsEmpty() && !IsMicrophoneMonitorActive()) ResetInputMeter();
}

void UEFAudioDeviceSubsystem::OnMeterWorldCleanup(UWorld* World, bool, bool)
{
	if (OutputAnalysisWorld.Get() == World) StopOutputAnalysis();
	if (MonitorWorld.Get() == World) StopMicrophoneMonitor();
	if (const UAudioComponent* Test = OutputTest.Get(); Test && Test->GetWorld() == World) StopOutputTest();
	PruneInputMeters(World);
}

void UEFAudioDeviceSubsystem::PruneInputMeters(UWorld* Closing)
{
	if (InputMeters.IsEmpty()) return;
	UWorld* Current = ResolveWorld();
	for (auto It = InputMeters.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !Current || It.Value().Get() != Current || Current == Closing ||
			Current->bIsTearingDown || GetAudioDeviceSubsystem(It.Key().Get()) != this) It.RemoveCurrent();
	}
	if (InputMeters.IsEmpty() && !IsMicrophoneMonitorActive()) ResetInputMeter();
}

float UEFAudioDeviceSubsystem::GetCurrentInputLevel()
{
	return FMath::Clamp(GetCurrentInputLevelRaw(), 0.0f, 1.0f);
}

float UEFAudioDeviceSubsystem::GetCurrentOutputLevel()
{
	return FMath::Clamp(GetCurrentOutputLevelRaw(), 0.0f, 1.0f);
}

float UEFAudioDeviceSubsystem::GetCurrentInputLevelRaw()
{
	return GetDeviceLevelRaw(EEFAudioDeviceType::Input, ActiveInputDeviceID);
}

float UEFAudioDeviceSubsystem::GetCurrentOutputLevelRaw()
{
	return GetDeviceLevelRaw(EEFAudioDeviceType::Output, ActiveOutputDeviceID);
}

float UEFAudioDeviceSubsystem::GetDeviceLevel(EEFAudioDeviceType DeviceType, const FString& DeviceID)
{
	return FMath::Clamp(GetDeviceLevelRaw(DeviceType, DeviceID), 0.0f, 1.0f);
}

float UEFAudioDeviceSubsystem::GetDeviceLevelRaw(EEFAudioDeviceType DeviceType, const FString& DeviceID)
{
	return ReadDeviceLevel(DeviceType, DeviceID, nullptr);
}

float UEFAudioDeviceSubsystem::ReadDeviceLevel(EEFAudioDeviceType DeviceType, const FString& DeviceID, UObject* OutputConsumer)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(EFAudioDevices_QueryLevel);
	check(IsInGameThread());
	if (!bIsInitialized) return 0.f;
	if (DeviceType == EEFAudioDeviceType::Input)
	{
		PruneInputMeters();
		if (InputMeters.IsEmpty()) return 0.f;
	}
	const FString PreferredDeviceID = ResolvePreferredDeviceID(DeviceType, DeviceID);
	const FEFAudioDeviceInfo* DeviceInfo = FindDevice(PreferredDeviceID, DeviceType);
	if (!DeviceInfo)
	{
		if (OutputConsumer) EndOutputMeter(OutputConsumer);
		return 0.0f;
	}

	if (DeviceType == EEFAudioDeviceType::Input && PreferredDeviceID == ActiveInputDeviceID && IsMicrophoneMonitorActive())
	{
		return MonitorLevel;
	}

#if PLATFORM_WINDOWS
	if (!WindowsMeterCache.IsValid()) WindowsMeterCache = MakeShared<FEFAudioWindowsMeterCache>();
	// Hold the interfaces through this call even if a future reentrant device event resets the owner cache.
	const TSharedPtr<FEFAudioWindowsMeterCache> MeterCache = WindowsMeterCache;
	const FEFAudioDeviceInfo MeterDevice = *DeviceInfo;
	float PeakLevel = 0.f;
	if (MeterCache->TryReadPeak(MeterDevice, DeviceType, PeakLevel))
	{
		if (OutputConsumer) EndOutputMeter(OutputConsumer);
		if (DeviceType == EEFAudioDeviceType::Input && PreferredDeviceID == ActiveInputDeviceID) ResetInputMeter();
		return PeakLevel >= 0.0f ? PeakLevel : 0.0f;
	}
#endif

	if (DeviceType == EEFAudioDeviceType::Output)
	{
		// The master mix cannot measure an endpoint the player is only previewing.
		UWorld* World = ResolveWorld();
		if (!IsMeteringActiveOutput(PreferredDeviceID) || !EnsureOutputAnalysisStarted(World))
		{
			if (OutputConsumer) EndOutputMeter(OutputConsumer);
			return 0.0f;
		}
		TrackOutputMeter(OutputConsumer);

		TArray<float> Magnitudes;
		UAudioMixerBlueprintLibrary::GetMagnitudeForFrequencies(World, OutputAnalysisFrequencies, Magnitudes, nullptr);
		if (Magnitudes.Num() == 0)
		{
			return 0.0f;
		}

		float SumMagnitude = 0.0f;
		float PeakMagnitude = 0.0f;
		for (const float Magnitude : Magnitudes)
		{
			SumMagnitude += Magnitude;
			PeakMagnitude = FMath::Max(PeakMagnitude, Magnitude);
		}

		const float AverageMagnitude = SumMagnitude / static_cast<float>(Magnitudes.Num());
		const float CombinedMagnitude = FMath::Max(PeakMagnitude, AverageMagnitude * 1.5f);
		return CombinedMagnitude * OutputLevelBoost;
	}

	// A Voice capture stream measures only the active device. Do not label it as a preview of another.
	if (PreferredDeviceID != ActiveInputDeviceID || !EnsureInputLevelCapture()) return 0.f;
	return ReadCaptureLevel(nullptr);
}

float UEFAudioDeviceSubsystem::ReadCaptureLevel(USoundWaveProcedural* LocalMonitor)
{
	uint32 AvailableVoiceData = 0;
	const EVoiceCaptureState::Type VoiceState = InputLevelCapture->GetCaptureState(AvailableVoiceData);
	if (VoiceState == EVoiceCaptureState::NotCapturing || VoiceState == EVoiceCaptureState::Error ||
		AvailableVoiceData > MonitorBytesPerSecond)
	{
		StopInputLevelCapture();
		return 0.f;
	}
	if (VoiceState == EVoiceCaptureState::Ok) InputLevelCaptureRetryAttempts = 0;

	if (VoiceState != EVoiceCaptureState::Ok || AvailableVoiceData == 0)
	{
		return 0.0f;
	}

	TArray<uint8> VoiceBuffer;
	VoiceBuffer.SetNumUninitialized(AvailableVoiceData);

	uint32 ReadBytes = 0;
	uint64 SampleCount = 0;
	const EVoiceCaptureState::Type ReadState = InputLevelCapture->GetVoiceData(VoiceBuffer.GetData(), AvailableVoiceData, ReadBytes, SampleCount);
	if (ReadState != EVoiceCaptureState::Ok || !ReadBytes || ReadBytes > AvailableVoiceData)
	{
		return 0.0f;
	}

	// PCM stays local. Never queue stale speech after a hitch, pause or stalled audio callback.
	if (LocalMonitor && ReadBytes <= MonitorBytesPerSecond / 5)
	{
		if (LocalMonitor->GetAvailableAudioByteCount() > static_cast<int32>(MonitorBytesPerSecond / 8))
			LocalMonitor->ResetAudio();
		LocalMonitor->QueueAudio(VoiceBuffer.GetData(), static_cast<int32>(ReadBytes & ~1u));
	}
	const int16* Samples = reinterpret_cast<const int16*>(VoiceBuffer.GetData());
	const int32 NumSamples = ReadBytes / sizeof(int16);
	if (NumSamples <= 0)
	{
		return 0.0f;
	}

	float SumSquares = 0.0f;
	for (int32 Index = 0; Index < NumSamples; ++Index)
	{
		const float Sample = static_cast<float>(Samples[Index]) / 32768.0f;
		SumSquares += Sample * Sample;
	}

	const float Rms = FMath::Sqrt(SumSquares / static_cast<float>(NumSamples));
	return Rms * InputLevelBoost;
}

FString UEFAudioDeviceSubsystem::ResolvePreferredDeviceID(EEFAudioDeviceType DeviceType, const FString& DeviceID) const
{
	const FString NormalizedDeviceID = NormalizeDeviceId(DeviceID);
	if (FindDevice(NormalizedDeviceID, DeviceType)) return NormalizedDeviceID;

	// Old configs occasionally stored a display name. Migrate only an unambiguous, exact match.
	const TArray<FEFAudioDeviceInfo>& Devices = DeviceType == EEFAudioDeviceType::Input ? InputDevices : OutputDevices;
	const FEFAudioDeviceInfo* Match = nullptr;
	for (const auto& Candidate : Devices)
	{
		if (Candidate.Backend != EEFAudioDeviceBackend::WindowsCoreAudio || Candidate.DeviceName != NormalizedDeviceID) continue;
		if (Match) return NormalizedDeviceID;
		Match = &Candidate;
	}
	return Match ? Match->DeviceID : NormalizedDeviceID;
}

UWorld* UEFAudioDeviceSubsystem::ResolveWorld() const
{
	if (UWorld* World = GetWorld())
	{
		return World;
	}

	if (const UGameInstance* GameInstance = GetGameInstance())
	{
		return GameInstance->GetWorld();
	}

	return nullptr;
}

void UEFAudioDeviceSubsystem::RefreshDeviceCache(bool bBroadcastChanges)
{
	const ECacheUpdate Update = bBroadcastChanges ? ECacheUpdate::Manual : ECacheUpdate::Initial;
#if PLATFORM_WINDOWS
	// A manual read supersedes pending polls, but an incomplete COM enumeration is not a disconnect.
	++WindowsDeviceSnapshotGeneration;
	WindowsMeterCache.Reset();
	FWindowsAudioDeviceSnapshot Snapshot = ReadWindowsAudioDevices();
	if (!Snapshot.bOutputComplete || !Snapshot.bInputComplete) Snapshot.RetainIncompleteFlows(BuildAllDevices());
	ApplyDeviceSnapshot(Snapshot.Devices, Update);
#else
	ApplyDeviceSnapshot({}, Update);
#endif
}

void UEFAudioDeviceSubsystem::StartDeviceMonitoring()
{
	if (bIsInitialized && !DeviceMonitorHandle.IsValid())
	{
		DeviceMonitorHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateUObject(this, &UEFAudioDeviceSubsystem::TickDeviceMonitor), DeviceMonitorIntervalSeconds);
	}
}

void UEFAudioDeviceSubsystem::StopDeviceMonitoring()
{
	if (DeviceMonitorHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(DeviceMonitorHandle);
		DeviceMonitorHandle.Reset();
	}
}

bool UEFAudioDeviceSubsystem::TickDeviceMonitor(float)
{
	PruneInputMeters();
	PruneOutputMeters(FPlatformTime::Seconds());
	TArray<FName> Providers;
	VoiceRoutes.GetKeys(Providers);
	for (FName Provider : Providers) RefreshVoiceRoute(Provider);
	CheckDeviceConnectivity();
	return true;
}

void UEFAudioDeviceSubsystem::BindDeviceEvents()
{
	// The engine passes Windows' announcements on to the game thread. The poll stands behind them: an announcement can
	// come during a swap or not at all, as when an application lets go of a device it held for itself.
	if (UAudioDeviceNotificationSubsystem* Events = GEngine ? GEngine->GetEngineSubsystem<UAudioDeviceNotificationSubsystem>() : nullptr)
	{
		Events->DefaultRenderDeviceChangedNative.AddWeakLambda(this, [this](EAudioDeviceChangedRole, FString) { StopMicrophoneMonitor(); CheckDeviceConnectivity(); });
		Events->DeviceStateChangedNative.AddWeakLambda(this, [this](FString, EAudioDeviceChangedState) { StopMicrophoneMonitor(); CheckDeviceConnectivity(); });
		Events->DeviceAddedNative.AddWeakLambda(this, [this](FString) { StopMicrophoneMonitor(); CheckDeviceConnectivity(); });
		Events->DeviceRemovedNative.AddWeakLambda(this, [this](FString) { StopMicrophoneMonitor(); CheckDeviceConnectivity(); });
		Events->DeviceSwitchedNative.AddWeakLambda(this, [this](FString) { StopMicrophoneMonitor(); VerifyOutput(); });
	}
}

void UEFAudioDeviceSubsystem::UnbindDeviceEvents()
{
	if (UAudioDeviceNotificationSubsystem* Events = GEngine ? GEngine->GetEngineSubsystem<UAudioDeviceNotificationSubsystem>() : nullptr)
	{
		Events->DefaultRenderDeviceChangedNative.RemoveAll(this);
		Events->DeviceStateChangedNative.RemoveAll(this);
		Events->DeviceAddedNative.RemoveAll(this);
		Events->DeviceRemovedNative.RemoveAll(this);
		Events->DeviceSwitchedNative.RemoveAll(this);
	}
}

void UEFAudioDeviceSubsystem::CheckDeviceConnectivity()
{
#if PLATFORM_WINDOWS
	if (!bIsInitialized) return;
	if (bWindowsDeviceSnapshotInFlight)
	{
		// The reading under way may have passed the device this call is about.
		bReadDevicesAgain = true;
		return;
	}
	bWindowsDeviceSnapshotInFlight = true;
	const uint64 Generation = WindowsDeviceSnapshotGeneration;
	const TWeakObjectPtr<UEFAudioDeviceSubsystem> WeakThis(this);
	Async(EAsyncExecution::ThreadPool, [WeakThis, Generation, PlayingDeviceID = OutputStatus.DeviceID]()
	{
		FWindowsAudioDeviceSnapshot Snapshot = ReadWindowsAudioDevices(PlayingDeviceID);
		AsyncTask(ENamedThreads::GameThread, [WeakThis, Generation, Snapshot = MoveTemp(Snapshot)]() mutable
		{
			if (UEFAudioDeviceSubsystem* Self = WeakThis.Get())
			{
				Self->bWindowsDeviceSnapshotInFlight = false;
				if (Self->bIsInitialized && Self->WindowsDeviceSnapshotGeneration == Generation)
				{
					if (!Snapshot.bOutputComplete || !Snapshot.bInputComplete)
					{
						Snapshot.RetainIncompleteFlows(Self->BuildAllDevices());
					}
					Self->MutedOutputDeviceID = Snapshot.MutedOutputDeviceID;
					Self->ApplyDeviceSnapshot(Snapshot.Devices, ECacheUpdate::Monitor);
				}
				if (Self->bReadDevicesAgain)
				{
					Self->bReadDevicesAgain = false;
					Self->CheckDeviceConnectivity();
				}
			}
		});
	});
#else
	ApplyDeviceSnapshot({}, ECacheUpdate::Monitor);
#endif
}

void UEFAudioDeviceSubsystem::ApplyDeviceSnapshot(const TArray<FEFAudioDeviceInfo>& PlatformDevices, ECacheUpdate Update)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(EFAudioDevices_ApplyMonitoredSnapshot);
	if (!bIsInitialized) return;
	const TArray<FEFAudioDeviceInfo> PreviousDevices = BuildAllDevices();
	const TArray<FEFAudioDeviceInfo> PreviousInputs = MoveTemp(InputDevices);
	InputDevices.Reset();
	OutputDevices.Reset();
	for (const FEFAudioDeviceInfo& DeviceInfo : PlatformDevices) AddOrUpdateDevice(DeviceInfo);
	AddPlatformDefaultFallbacks();

	const TArray<FEFAudioDeviceInfo> CurrentDevices = BuildAllDevices();
	const bool bChanged = !AreDeviceListsEquivalent(PreviousDevices, CurrentDevices);
	if (bChanged)
	{
		// The default sentinel survives a hardware switch. A fallback stream opened by name must
		// also be closed on rename or when a second input makes that name ambiguous.
		StopMicrophoneMonitor();
		if (!AreDeviceListsEquivalent(PreviousInputs, InputDevices)) ResetInputMeter();
#if PLATFORM_WINDOWS
		WindowsMeterCache.Reset();
#endif
		RememberDeviceNames();
	}
	if (Update == ECacheUpdate::Manual || (Update == ECacheUpdate::Monitor && bChanged))
	{
		BroadcastDisconnectedDevices(PreviousDevices, CurrentDevices);
		OnDeviceCacheChanged.Broadcast();
		OnAudioDevicesChanged.Broadcast(CurrentDevices);
	}
	// A remembered microphone can become available without a new selection.
	if (bChanged || Update == ECacheUpdate::Initial) ObserveActiveInput(Update == ECacheUpdate::Initial);
	if (Update == ECacheUpdate::Monitor) VerifyOutput();
}

void UEFAudioDeviceSubsystem::RememberDeviceNames()
{
	for (const TArray<FEFAudioDeviceInfo>* Devices : { &OutputDevices, &InputDevices })
	{
		for (const FEFAudioDeviceInfo& Device : *Devices)
		{
			KnownDeviceNames.Add(MakeDeviceAliasKey(Device.DeviceType, Device.DeviceID), Device.DeviceName);
		}
	}
}

void UEFAudioDeviceSubsystem::VerifyOutput()
{
#if PLATFORM_WINDOWS
	check(IsInGameThread());
	if (!bIsInitialized)
	{
		return;
	}
	if (bOutputCheckInFlight)
	{
		bVerifyOutputAgain = true;
		return;
	}

	const UWorld* World = ResolveWorld();
	const FAudioDevice* AudioDevice = World ? World->GetAudioDeviceRaw() : nullptr;
	if (!AudioDevice)
	{
		// -nosound, a commandlet or a dedicated server: there is no output to keep.
		return;
	}

	// A device that would not open gets another chance once it has been unplugged.
	if (!RefusedOutputDeviceID.IsEmpty() && !FindDevice(RefusedOutputDeviceID, EEFAudioDeviceType::Output))
	{
		RefusedOutputDeviceID.Reset();
	}

	FEFAudioOutputRoute Route = FEFAudioOutputRoute::Resolve(ChosenOutputDeviceID, RefusedOutputDeviceID, OutputDevices);
	const bool bRequestDue = FPlatformTime::Seconds() >= NextOutputMoveTime;
	if (!Route.bFollowsDefault && Route.DeviceID == OutputRouteDeviceID && bRequestDue && OutputMoves >= OutputMovesBeforeRefusal)
	{
		UE_LOG(LogExtendedFramework, Warning, TEXT("Audio output: '%s' is connected but does not open; the system's default device plays in its place."),
			*KnownDeviceNames.FindRef(MakeDeviceAliasKey(EEFAudioDeviceType::Output, Route.DeviceID)));
		RefusedOutputDeviceID = Route.DeviceID;
		OutputRouteDeviceID.Reset();
		Route = FEFAudioOutputRoute::Resolve(ChosenOutputDeviceID, RefusedOutputDeviceID, OutputDevices);
	}
	const bool bNewRoute = Route.DeviceID != OutputRouteDeviceID;
	if (bNewRoute)
	{
		OutputRouteDeviceID = Route.DeviceID;
		OutputMoves = 0;
		NextOutputMoveTime = 0.0;
	}

	const Audio::FDeviceId AudioDeviceId = AudioDevice->DeviceID;
	PinnedAudioDeviceId = Route.bFollowsDefault ? static_cast<int64>(INDEX_NONE) : static_cast<int64>(AudioDeviceId);
	bOutputCheckInFlight = true;
	const TWeakObjectPtr<UEFAudioDeviceSubsystem> WeakThis(this);
	FAudioThread::RunCommandOnAudioThread([WeakThis, AudioDeviceId, Route, bMayMove = bNewRoute || bRequestDue]()
	{
		FEFMixerOutput Mixer;
		bool bAskedToMove = false;
		if (Audio::IAudioMixerPlatformInterface* Platform = FindMixerPlatform(AudioDeviceId))
		{
			const Audio::FAudioPlatformDeviceInfo Playing = Platform->GetPlatformDeviceInfo();
			Mixer.bExists = true;
			Mixer.bSilent = FMixerPlatformPeek::IsSilent(*Platform);
			Mixer.DeviceID = Playing.DeviceId;
			Mixer.DeviceName = Playing.Name;

			// The engine follows the system's default only while that is what plays. Left on, it carries the sound off a
			// chosen device whenever the default changes.
			Platform->SetIsListeningForDeviceEvents(Route.bFollowsDefault);
			if (bMayMove && !Route.DeviceID.IsEmpty() && !Route.IsServedBy(Mixer.DeviceID, Mixer.bSilent))
			{
				bAskedToMove = Platform->RequestDeviceSwap(Route.DeviceID, /*bInForce*/ true, TEXT("UEFAudioDeviceSubsystem::VerifyOutput"));
			}
		}
		FAudioThread::RunCommandOnGameThread([WeakThis, Route, Mixer, bAskedToMove]()
		{
			if (UEFAudioDeviceSubsystem* Self = WeakThis.Get())
			{
				Self->HandleOutputChecked(Route, Mixer, bAskedToMove);
			}
		});
	});
#endif
}

#if PLATFORM_WINDOWS
void UEFAudioDeviceSubsystem::HandleOutputChecked(const FEFAudioOutputRoute& Route, const FEFMixerOutput& Mixer, const bool bAskedToMove)
{
	bOutputCheckInFlight = false;
	if (!bIsInitialized || !Mixer.bExists)
	{
		bVerifyOutputAgain = false;
		return;
	}

	const bool bServed = Route.IsServedBy(Mixer.DeviceID, Mixer.bSilent);
	FEFAudioOutputStatus Status = OutputStatus;
	// A selection made while the audio thread was asked has a route of its own, and a check waiting for it below.
	if (Route.DeviceID == OutputRouteDeviceID)
	{
		if (bServed)
		{
			OutputMoves = 0;
			NextOutputMoveTime = 0.0;
		}
		else if (bAskedToMove)
		{
			++OutputMoves;
			NextOutputMoveTime = FPlatformTime::Seconds() + FEFAudioOutputRoute::RetryDelay(OutputMoves);
			UE_LOG(LogExtendedFramework, Log, TEXT("Audio output: %s; moving to '%s' (request %d)."),
				Mixer.bSilent ? TEXT("no device is open") : *FString::Printf(TEXT("the mixer plays on '%s'"), *Mixer.DeviceName),
				*KnownDeviceNames.FindRef(MakeDeviceAliasKey(EEFAudioDeviceType::Output, Route.DeviceID)), OutputMoves);
		}

		const FString NowActive = Route.bFollowsDefault ? DefaultDeviceId : Route.DeviceID;
		if (bServed && ActiveOutputDeviceID != NowActive)
		{
			ActiveOutputDeviceID = NowActive;
			WindowsMeterCache.Reset();
			OnActiveAudioDeviceChanged.Broadcast(EEFAudioDeviceType::Output, FindActiveDevice(EEFAudioDeviceType::Output));
		}

		if (const TOptional<EEFAudioOutputState> State = Route.Describe(Mixer.DeviceID, Mixer.bSilent))
		{
			Status = FEFAudioOutputStatus();
			Status.State = *State;
			if (!Mixer.bSilent)
			{
				Status.DeviceID = Mixer.DeviceID;
				Status.DeviceName = Mixer.DeviceName;
				Status.bMutedBySystem = !MutedOutputDeviceID.IsEmpty() && MutedOutputDeviceID == Mixer.DeviceID;
			}
		}
		Status.bChosenDeviceRefused = !RefusedOutputDeviceID.IsEmpty();
	}
	if (!(Status == OutputStatus))
	{
		if (Status.State != OutputStatus.State || Status.DeviceID != OutputStatus.DeviceID)
		{
			UE_LOG(LogExtendedFramework, Log, TEXT("Audio output: %s."), Status.State == EEFAudioOutputState::Silent
				? (Route.DeviceID.IsEmpty() ? TEXT("silent, no output device is connected") : TEXT("silent, the output device did not open"))
				: *FString::Printf(TEXT("playing on '%s'%s"), *Status.DeviceName, Status.State == EEFAudioOutputState::PlayingOnDefault ? TEXT(" in place of the chosen device") : TEXT("")));
		}
		if (Status.DeviceID != OutputStatus.DeviceID) StopMicrophoneMonitor();
		OutputStatus = Status;
		OnOutputStatusChanged.Broadcast(OutputStatus);
	}

	// Ignore pending moves, stale mixer callbacks and the initial system default. A default
	// endpoint may change while the logical choice stays "Default".
	if (bServed && Route.DeviceID == OutputRouteDeviceID && OutputStatus.DeviceID == Mixer.DeviceID)
		ObserveActiveEndpoint(EEFAudioDeviceType::Output, Mixer.DeviceID, ConfirmedOutput.IsEmpty() && Route.bFollowsDefault);

	if (bVerifyOutputAgain)
	{
		bVerifyOutputAgain = false;
		VerifyOutput();
	}
}
#endif

void UEFAudioDeviceSubsystem::UnmuteInSystemMixer()
{
#if PLATFORM_WINDOWS
	if (!bIsInitialized || OutputStatus.DeviceID.IsEmpty())
	{
		return;
	}
	const TWeakObjectPtr<UEFAudioDeviceSubsystem> WeakThis(this);
	Async(EAsyncExecution::ThreadPool, [WeakThis, DeviceID = OutputStatus.DeviceID]()
	{
		SetProcessMuted(DeviceID, false);
		AsyncTask(ENamedThreads::GameThread, [WeakThis]()
		{
			if (UEFAudioDeviceSubsystem* Self = WeakThis.Get())
			{
				Self->CheckDeviceConnectivity();
			}
		});
	});
#endif
}

bool UEFAudioDeviceSubsystem::StartMicrophoneMonitor(UObject* Consumer, bool bMicrophonePermissionGranted, bool bHeadphonesConfirmed)
{
	check(IsInGameThread());
	if (!bMicrophonePermissionGranted)
	{
		RevokeMicrophonePermission();
		return false;
	}
	UWorld* World = ResolveWorld();
	if (!bHeadphonesConfirmed || !bIsInitialized || !IsValid(Consumer) || !World || World->bIsTearingDown ||
		World->GetNetMode() == NM_DedicatedServer || GetAudioDeviceSubsystem(Consumer) != this || !World->GetAudioDeviceRaw())
	{
		StopMicrophoneMonitor(Consumer);
		return false;
	}
	if (IsMicrophoneMonitorActive() && MonitorOwner.Get() != Consumer) return false;
	StopMicrophoneMonitor();
	StopOutputTest();
	// Never replay samples captured before opt-in, including a pending meter buffer.
	ResetInputMeter();
	MonitorOwner = Consumer;
	MonitorWorld = World;
	if (!EnsureInputLevelCapture())
	{
		StopMicrophoneMonitor();
		return false;
	}

	MonitorWave = NewObject<USoundWaveProcedural>(this);
	MonitorWave->SetSampleRate(MonitorSampleRate);
	MonitorWave->NumChannels = 1;
	MonitorWave->Duration = INDEFINITELY_LOOPING_DURATION;
	MonitorWave->bLooping = false;
	MonitorAudio = UGameplayStatics::SpawnSound2D(World, MonitorWave.Get(), 0.15f);
	if (!MonitorAudio.IsValid())
	{
		StopMicrophoneMonitor();
		return false;
	}
	MonitorDeadline = FPlatformTime::Seconds() + 8.0;
	MonitorTimer = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickMicrophoneMonitor));
	return true;
}

bool UEFAudioDeviceSubsystem::TickMicrophoneMonitor(float)
{
	UWorld* World = MonitorWorld.Get();
	if (bIsInitialized && MonitorOwner.IsValid() && MonitorWave && MonitorAudio.IsValid() && InputLevelCapture.IsValid() &&
		World && !World->bIsTearingDown && World == ResolveWorld() && GetAudioDeviceSubsystem(MonitorOwner.Get()) == this &&
		FPlatformTime::Seconds() < MonitorDeadline)
	{
		MonitorLevel = ReadCaptureLevel(MonitorWave.Get());
		if (InputLevelCapture.IsValid()) return true;
	}
	MonitorTimer.Reset();
	StopMicrophoneMonitor();
	return false;
}

void UEFAudioDeviceSubsystem::StopMicrophoneMonitor(UObject* Consumer)
{
	check(IsInGameThread());
	if (Consumer && MonitorOwner.Get() != Consumer) return;
	if (MonitorTimer.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(MonitorTimer);
	MonitorTimer.Reset();
	UAudioComponent* Audio = MonitorAudio.Get();
	MonitorAudio.Reset();
	MonitorWorld.Reset();
	MonitorOwner.Reset();
	MonitorLevel = 0.f;
	if (MonitorWave)
	{
		MonitorWave->ResetAudio();
		MonitorWave = nullptr;
	}
	if (InputMeters.IsEmpty()) ResetInputMeter();
	if (Audio) Audio->Stop();
}

void UEFAudioDeviceSubsystem::RevokeMicrophonePermission()
{
	check(IsInGameThread());
	StopMicrophoneMonitor();
	InputMeters.Reset();
	ResetInputMeter();
}

void UEFAudioDeviceSubsystem::ResetInputMeter()
{
	StopInputLevelCapture();
	NextCaptureAttempt = 0.;
	InputLevelCaptureRetryAttempts = 0;
}

bool UEFAudioDeviceSubsystem::EnsureInputLevelCapture()
{
	if ((InputMeters.IsEmpty() && !MonitorOwner.IsValid()) || !bIsInitialized) return false;
	if (InputLevelCapture.IsValid()) return true;
	// Retry only while the authorized UI polls. No timer survives closing, travel or permission loss.
	const double Now = FPlatformTime::Seconds();
	if (Now < NextCaptureAttempt || InputLevelCaptureRetryAttempts >= InputLevelCaptureMaxRetryAttempts) return false;
	NextCaptureAttempt = Now + InputLevelCaptureRetryIntervalSeconds;
	++InputLevelCaptureRetryAttempts;

	const FEFAudioDeviceInfo Active = GetActiveInputDevice();
	const FString CaptureName = IsDefaultDeviceId(ActiveInputDeviceID) ? FString() : Active.DeviceName;
	// This fallback backend opens by name. Never silently monitor a disconnected or ambiguous input.
	if (!IsDefaultDeviceId(ActiveInputDeviceID) && (CaptureName.IsEmpty() || Active.DeviceID != ActiveInputDeviceID ||
		InputDevices.ContainsByPredicate([&Active](const FEFAudioDeviceInfo& Device)
		{
			return Device.DeviceID != Active.DeviceID && Device.DeviceName == Active.DeviceName;
		}))) return false;
	// Minimal hosts may not load Voice until a user explicitly opts in.
	auto* Voice = FModuleManager::LoadModulePtr<FVoiceModule>(TEXT("Voice"));
	if (!Voice) return false;
	InputLevelCapture = Voice->CreateVoiceCapture(CaptureName, MonitorSampleRate, 1);
	if (InputLevelCapture.IsValid() && !InputLevelCapture->Start()) InputLevelCapture.Reset();
	return InputLevelCapture.IsValid();
}

void UEFAudioDeviceSubsystem::StopInputLevelCapture()
{
	if (InputLevelCapture.IsValid())
	{
		InputLevelCapture->Stop();
		InputLevelCapture.Reset();
	}
}

bool UEFAudioDeviceSubsystem::IsMeteringActiveOutput(const FString& DeviceID) const
{
	if (OutputStatus.State == EEFAudioOutputState::Silent) return false;
	if (OutputStatus.DeviceID.IsEmpty()) return DeviceID == ActiveOutputDeviceID;
	if (!IsDefaultDeviceId(DeviceID)) return DeviceID == OutputStatus.DeviceID;
	if (IsDefaultDeviceId(ActiveOutputDeviceID)) return true;
	const FEFAudioDeviceInfo* Endpoint = FindDevice(OutputStatus.DeviceID, EEFAudioDeviceType::Output);
	return Endpoint && Endpoint->bIsDefaultDevice;
}

void UEFAudioDeviceSubsystem::TrackOutputMeter(UObject* Consumer)
{
	if (Consumer) OutputMeters.Add(Consumer);
	// Existing Blueprint reads have no consumer to unregister. A quiet period
	// expires them on the regular real-time poll, including while paused.
	else DirectOutputMeterDeadline = FPlatformTime::Seconds() + 1.;
}

void UEFAudioDeviceSubsystem::EndOutputMeter(UObject* Consumer)
{
	if (OutputMeters.Remove(Consumer)) PruneOutputMeters(FPlatformTime::Seconds());
}

bool UEFAudioDeviceSubsystem::HasOutputMeterDemand(double Now)
{
	for (auto It = OutputMeters.CreateIterator(); It; ++It)
	{
		if (!It->IsValid() || GetAudioDeviceSubsystem(It->Get()) != this) It.RemoveCurrent();
	}
	return !OutputMeters.IsEmpty() || Now < DirectOutputMeterDeadline;
}

void UEFAudioDeviceSubsystem::PruneOutputMeters(double Now)
{
	if (OutputAnalysisDeviceId == INDEX_NONE) return;
	UWorld* World = OutputAnalysisWorld.Get();
	const FAudioDevice* Device = World ? World->GetAudioDeviceRaw() : nullptr;
	if (!HasOutputMeterDemand(Now) || !World || World->bIsTearingDown ||
		World != ResolveWorld() || !Device || static_cast<int64>(Device->DeviceID) != OutputAnalysisDeviceId)
		StopOutputAnalysis();
}

bool UEFAudioDeviceSubsystem::EnsureOutputAnalysisStarted(UWorld* World)
{
	const FAudioDevice* Device = World && !World->bIsTearingDown && World->GetNetMode() != NM_DedicatedServer
		? World->GetAudioDeviceRaw() : nullptr;
	if (!bIsInitialized || !Device)
	{
		StopOutputAnalysis();
		return false;
	}
	const int64 DeviceId = static_cast<int64>(Device->DeviceID);
	if (OutputAnalysisDeviceId == DeviceId && OutputAnalysisWorld.Get() == World) return true;
	StopOutputAnalysis();
	if (OutputAnalysisFrequencies.Num() == 0)
	{
		OutputAnalysisFrequencies = { 125.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f };
	}

	OutputAnalysisWorld = World;
	OutputAnalysisDeviceId = DeviceId;
	if (++OutputAnalysisUsers.FindOrAdd(DeviceId) == 1)
	{
		UAudioMixerBlueprintLibrary::StartAnalyzingOutput(World, nullptr, EFFTSize::Medium, EFFTPeakInterpolationMethod::Linear, EFFTWindowType::Hann, 0.0f, EAudioSpectrumType::MagnitudeSpectrum);
	}
	return true;
}

void UEFAudioDeviceSubsystem::StopOutputAnalysis()
{
	OutputMeters.Reset();
	DirectOutputMeterDeadline = 0.;
	const int64 DeviceId = OutputAnalysisDeviceId;
	UWorld* World = OutputAnalysisWorld.Get();
	OutputAnalysisDeviceId = INDEX_NONE;
	OutputAnalysisWorld.Reset();
	if (int32* Users = OutputAnalysisUsers.Find(DeviceId); Users && --*Users == 0)
	{
		OutputAnalysisUsers.Remove(DeviceId);
		// During travel ResolveWorld() can already point to the new mixer.
		const FAudioDevice* Device = World ? World->GetAudioDeviceRaw() : nullptr;
		if (Device && static_cast<int64>(Device->DeviceID) == DeviceId)
			UAudioMixerBlueprintLibrary::StopAnalyzingOutput(World, nullptr);
	}
}

void UEFAudioDeviceSubsystem::AddPlatformDefaultFallbacks()
{
	if (!FindDevice(DefaultDeviceId, EEFAudioDeviceType::Output))
	{
		FEFAudioDeviceInfo OutputDefault;
		OutputDefault.DeviceName = TEXT("System Default Output");
		OutputDefault.DeviceID = DefaultDeviceId;
		OutputDefault.bIsDefaultDevice = true;
		OutputDefault.bIsInputDevice = false;
		OutputDefault.bIsConnected = true;
		OutputDefault.bCanBeSelected = true;
		OutputDefault.DeviceType = EEFAudioDeviceType::Output;
		OutputDefault.Backend = EEFAudioDeviceBackend::PlatformDefault;
		OutputDefault.BackendName = GetBackendName(OutputDefault.Backend);
		AddOrUpdateDevice(OutputDefault);
	}

	if (!FindDevice(DefaultDeviceId, EEFAudioDeviceType::Input))
	{
		FEFAudioDeviceInfo InputDefault;
		InputDefault.DeviceName = TEXT("System Default Input");
		InputDefault.DeviceID = DefaultDeviceId;
		InputDefault.bIsDefaultDevice = true;
		InputDefault.bIsInputDevice = true;
		InputDefault.bIsConnected = true;
		InputDefault.bCanBeSelected = true;
		InputDefault.DeviceType = EEFAudioDeviceType::Input;
		InputDefault.Backend = EEFAudioDeviceBackend::PlatformDefault;
		InputDefault.BackendName = GetBackendName(InputDefault.Backend);
		AddOrUpdateDevice(InputDefault);
	}
}

void UEFAudioDeviceSubsystem::ObserveActiveEndpoint(EEFAudioDeviceType DeviceType, const FString& Endpoint, bool bInitial)
{
	if (!bIsInitialized || !IsInGameThread()) return;
	const bool bInput = DeviceType == EEFAudioDeviceType::Input;
	FString& Previous = bInput ? ConfirmedInput : ConfirmedOutput;
	if (Previous == Endpoint) return;
	Previous = Endpoint;
	if (bInitial || Endpoint.IsEmpty()) return;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	if (auto* Bus = UEFMessageSubsystem::Get(this))
		Bus->PublishFrom(this, EFFrameworkMessages::ActiveAudioDeviceChanged, FEFActiveAudioDeviceChangedMessage{ bInput });
#endif
}

void UEFAudioDeviceSubsystem::ObserveActiveInput(bool bInitial)
{
	const FEFAudioDeviceInfo* Active = FindDevice(ActiveInputDeviceID, EEFAudioDeviceType::Input);
	if (IsDefaultDeviceId(ActiveInputDeviceID))
	{
		// The always-present default option is a selector. Only a connected endpoint confirms it.
		Active = InputDevices.FindByPredicate([this](const FEFAudioDeviceInfo& Candidate)
			{ return Candidate.bIsConnected && Candidate.bIsDefaultDevice && !IsDefaultDeviceId(Candidate.DeviceID); });
	}
	ObserveActiveEndpoint(EEFAudioDeviceType::Input, Active && Active->bIsConnected ? Active->DeviceID : FString(), bInitial);
}

EEFAudioDeviceSelectionResult UEFAudioDeviceSubsystem::SelectDevice(const FString& DeviceID, EEFAudioDeviceType DeviceType)
{
	LastError.Reset();
	const FString NormalizedDeviceID = ResolvePreferredDeviceID(DeviceType, DeviceID);

	// A device that is not connected can be selected all the same: it is taken up when it comes back.
	FEFAudioDeviceInfo KnownDevice;
	if (!FindKnownDevice(DeviceType, NormalizedDeviceID, KnownDevice))
	{
		SetLastError(FString::Printf(TEXT("Audio device '%s' was not found on %s."), *NormalizedDeviceID, *GetPlatformName()));
		return EEFAudioDeviceSelectionResult::InvalidDevice;
	}
	const FEFAudioDeviceInfo* DeviceInfo = &KnownDevice;
	StopMicrophoneMonitor();

#if PLATFORM_WINDOWS
	WindowsMeterCache.Reset();
	if (DeviceType == EEFAudioDeviceType::Input
		&& (DeviceInfo->Backend == EEFAudioDeviceBackend::WindowsCoreAudio || DeviceInfo->Backend == EEFAudioDeviceBackend::PlatformDefault))
	{
		ActiveInputDeviceID = NormalizedDeviceID;
		ResetInputMeter();
		OnActiveAudioDeviceChanged.Broadcast(DeviceType, *DeviceInfo);
		ObserveActiveInput();
		StartDeviceMonitoring();
		return EEFAudioDeviceSelectionResult::Success;
	}

	if (DeviceType == EEFAudioDeviceType::Output
		&& (DeviceInfo->Backend == EEFAudioDeviceBackend::WindowsCoreAudio || DeviceInfo->Backend == EEFAudioDeviceBackend::PlatformDefault))
	{
		// Dispatch OnActiveAudioDeviceChanged only when the audio thread observes the new endpoint.
		ChosenOutputDeviceID = NormalizedDeviceID;
		RefusedOutputDeviceID.Reset();
		OutputRouteDeviceID.Reset();
		StartDeviceMonitoring();
		VerifyOutput();
		return EEFAudioDeviceSelectionResult::Success;
	}
#endif

	if (DeviceInfo->Backend == EEFAudioDeviceBackend::PlatformDefault && IsDefaultDeviceId(NormalizedDeviceID))
	{
		if (DeviceType == EEFAudioDeviceType::Input)
		{
			ActiveInputDeviceID = NormalizedDeviceID;
			ResetInputMeter();
		}
		else
		{
			ActiveOutputDeviceID = NormalizedDeviceID;
			ChosenOutputDeviceID = NormalizedDeviceID;
		}

		OnActiveAudioDeviceChanged.Broadcast(DeviceType, *DeviceInfo);
		if (DeviceType == EEFAudioDeviceType::Input) ObserveActiveInput();
		else ObserveActiveEndpoint(DeviceType, ActiveOutputDeviceID, ConfirmedOutput.IsEmpty());
		StartDeviceMonitoring();
		return EEFAudioDeviceSelectionResult::Success;
	}

	SetLastError(TEXT("This backend cannot route the game mixer or input meter. For voice chat use SelectVoiceDevice."));
	return EEFAudioDeviceSelectionResult::Unsupported;
}

void UEFAudioDeviceSubsystem::AddOrUpdateDevice(const FEFAudioDeviceInfo& DeviceInfo)
{
	TArray<FEFAudioDeviceInfo>& Devices = DeviceInfo.DeviceType == EEFAudioDeviceType::Input ? InputDevices : OutputDevices;
	if (FEFAudioDeviceInfo* Existing = Devices.FindByPredicate([&DeviceInfo](const FEFAudioDeviceInfo& Candidate)
	{
		return Candidate.DeviceID == DeviceInfo.DeviceID;
	}))
	{
		*Existing = DeviceInfo;
	}
	else Devices.Add(DeviceInfo);
}

const FEFAudioDeviceInfo* UEFAudioDeviceSubsystem::FindDevice(const FString& DeviceID, EEFAudioDeviceType DeviceType) const
{
	const TArray<FEFAudioDeviceInfo>& Devices = DeviceType == EEFAudioDeviceType::Input ? InputDevices : OutputDevices;
	const FString NormalizedDeviceID = NormalizeDeviceId(DeviceID);

	return Devices.FindByPredicate([&NormalizedDeviceID](const FEFAudioDeviceInfo& DeviceInfo)
	{
		return DeviceInfo.DeviceID == NormalizedDeviceID;
	});
}

FEFAudioDeviceInfo UEFAudioDeviceSubsystem::FindDefaultDevice(EEFAudioDeviceType DeviceType) const
{
	const TArray<FEFAudioDeviceInfo>& Devices = DeviceType == EEFAudioDeviceType::Input ? InputDevices : OutputDevices;

	if (const FEFAudioDeviceInfo* DefaultDevice = Devices.FindByPredicate([](const FEFAudioDeviceInfo& DeviceInfo)
	{
		return DeviceInfo.bIsDefaultDevice;
	}))
	{
		return *DefaultDevice;
	}

	FEFAudioDeviceInfo EmptyDevice;
	EmptyDevice.DeviceType = DeviceType;
	EmptyDevice.bIsInputDevice = DeviceType == EEFAudioDeviceType::Input;
	return EmptyDevice;
}

FEFAudioDeviceInfo UEFAudioDeviceSubsystem::FindActiveDevice(EEFAudioDeviceType DeviceType) const
{
	const FString& ActiveDeviceID = DeviceType == EEFAudioDeviceType::Input ? ActiveInputDeviceID : ActiveOutputDeviceID;
	if (const FEFAudioDeviceInfo* ActiveDevice = FindDevice(ActiveDeviceID, DeviceType))
	{
		return *ActiveDevice;
	}

	return FindDefaultDevice(DeviceType);
}

TArray<FEFAudioDeviceInfo> UEFAudioDeviceSubsystem::BuildAllDevices() const
{
	TArray<FEFAudioDeviceInfo> AllDevices;
	AllDevices.Reserve(OutputDevices.Num() + InputDevices.Num());
	AllDevices.Append(OutputDevices);
	AllDevices.Append(InputDevices);
	return AllDevices;
}

FEFAudioDeviceCapabilities UEFAudioDeviceSubsystem::BuildCapabilities() const
{
	FEFAudioDeviceCapabilities Capabilities;
	Capabilities.PlatformName = GetPlatformName();
	Capabilities.bCanEnumerateInputDevices = HasRealDevice(EEFAudioDeviceType::Input);
	Capabilities.bCanEnumerateOutputDevices = HasRealDevice(EEFAudioDeviceType::Output);
	Capabilities.bCanSelectInputDevice = HasSelectableDevice(EEFAudioDeviceType::Input);
	Capabilities.bCanSelectOutputDevice = HasSelectableDevice(EEFAudioDeviceType::Output);
	for (const auto& Route : VoiceRoutes) Capabilities.bUsesUnrealVoiceChat |= Route.Value.bReady;
	Capabilities.bUsesNativePlatformEnumeration = OutputDevices.ContainsByPredicate([](const FEFAudioDeviceInfo& DeviceInfo)
	{
		return DeviceInfo.Backend == EEFAudioDeviceBackend::WindowsCoreAudio;
	}) || InputDevices.ContainsByPredicate([](const FEFAudioDeviceInfo& DeviceInfo)
	{
		return DeviceInfo.Backend == EEFAudioDeviceBackend::WindowsCoreAudio;
	});
	Capabilities.Notes = GetPlatformSupportNotes();
	return Capabilities;
}

bool UEFAudioDeviceSubsystem::HasSelectableDevice(EEFAudioDeviceType DeviceType) const
{
	const TArray<FEFAudioDeviceInfo>& Devices = DeviceType == EEFAudioDeviceType::Input ? InputDevices : OutputDevices;
	return Devices.ContainsByPredicate([](const FEFAudioDeviceInfo& DeviceInfo)
	{
		return DeviceInfo.bIsConnected && DeviceInfo.bCanBeSelected && DeviceInfo.Backend != EEFAudioDeviceBackend::PlatformDefault
			&& !DeviceInfo.DeviceID.Equals(DefaultDeviceId, ESearchCase::IgnoreCase);
	});
}

bool UEFAudioDeviceSubsystem::HasRealDevice(EEFAudioDeviceType DeviceType) const
{
	const TArray<FEFAudioDeviceInfo>& Devices = DeviceType == EEFAudioDeviceType::Input ? InputDevices : OutputDevices;
	return Devices.ContainsByPredicate([](const FEFAudioDeviceInfo& DeviceInfo)
	{
		return DeviceInfo.Backend != EEFAudioDeviceBackend::PlatformDefault
			&& !DeviceInfo.DeviceID.Equals(DefaultDeviceId, ESearchCase::IgnoreCase);
	});
}

bool UEFAudioDeviceSubsystem::AreDeviceListsEquivalent(const TArray<FEFAudioDeviceInfo>& PreviousDevices, const TArray<FEFAudioDeviceInfo>& CurrentDevices) const
{
	if (PreviousDevices.Num() != CurrentDevices.Num())
	{
		return false;
	}

	for (const FEFAudioDeviceInfo& PreviousDevice : PreviousDevices)
	{
		if (!CurrentDevices.ContainsByPredicate([&PreviousDevice](const FEFAudioDeviceInfo& CurrentDevice)
		{
			return IsSameDeviceIdentity(PreviousDevice, CurrentDevice)
				&& PreviousDevice.DeviceName == CurrentDevice.DeviceName
				&& PreviousDevice.bIsDefaultDevice == CurrentDevice.bIsDefaultDevice
				&& PreviousDevice.bIsConnected == CurrentDevice.bIsConnected
				&& PreviousDevice.bCanBeSelected == CurrentDevice.bCanBeSelected;
		}))
		{
			return false;
		}
	}

	return true;
}

void UEFAudioDeviceSubsystem::BroadcastDisconnectedDevices(const TArray<FEFAudioDeviceInfo>& PreviousDevices, const TArray<FEFAudioDeviceInfo>& CurrentDevices)
{
	for (const FEFAudioDeviceInfo& PreviousDevice : PreviousDevices)
	{
		if (!CurrentDevices.ContainsByPredicate([&PreviousDevice](const FEFAudioDeviceInfo& CurrentDevice)
		{
			return IsSameDeviceIdentity(PreviousDevice, CurrentDevice);
		}))
		{
			OnDeviceDisconnected.Broadcast(PreviousDevice);
		}
	}
}

FString UEFAudioDeviceSubsystem::GetPlatformName() const
{
#if PLATFORM_WINDOWS
	return TEXT("Windows");
#elif PLATFORM_MAC
	return TEXT("macOS");
#elif PLATFORM_IOS
	return TEXT("iOS");
#elif PLATFORM_ANDROID
	return TEXT("Android");
#elif PLATFORM_XBOXONE || PLATFORM_XSX
	return TEXT("Xbox");
#elif PLATFORM_PS4 || PLATFORM_PS5
	return TEXT("PlayStation");
#elif PLATFORM_SWITCH
	return TEXT("Nintendo Switch");
#elif PLATFORM_LINUX
	return TEXT("Linux / Steam Deck");
#else
	return FPlatformProperties::PlatformName();
#endif
}

FString UEFAudioDeviceSubsystem::GetPlatformSupportNotes() const
{
#if PLATFORM_WINDOWS
	return TEXT("CoreAudio lists endpoints. The game mixer follows the selected output. Input selects the local meter. Voice chat routes separately.");
#else
	return TEXT("Game audio follows the platform default. Voice devices are exposed separately by the active voice provider.");
#endif
}

FString UEFAudioDeviceSubsystem::GetBackendName(EEFAudioDeviceBackend Backend) const
{
	switch (Backend)
	{
	case EEFAudioDeviceBackend::PlatformDefault:
		return TEXT("Platform Default");
	case EEFAudioDeviceBackend::UnrealVoiceChat:
		return TEXT("Unreal VoiceChat");
	case EEFAudioDeviceBackend::WindowsCoreAudio:
		return TEXT("Windows CoreAudio");
	default:
		return TEXT("Unknown");
	}
}

FString UEFAudioDeviceSubsystem::NormalizeDeviceId(const FString& DeviceID) const
{
	return DeviceID.IsEmpty() ? DefaultDeviceId : DeviceID;
}

bool UEFAudioDeviceSubsystem::IsDefaultDeviceId(const FString& DeviceID) const
{
	return DeviceID.IsEmpty() || DeviceID.Equals(DefaultDeviceId, ESearchCase::IgnoreCase);
}

void UEFAudioDeviceSubsystem::SetLastError(const FString& ErrorMessage)
{
	LastError = ErrorMessage;
	UE_LOG(LogExtendedFramework, Warning, TEXT("EFAudioDeviceSubsystem: %s"), *LastError);
}

#if PLATFORM_WINDOWS && WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAudioPartialSnapshotTest, "UnrealExtendedFramework.AudioDevices.PartialSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFAudioPartialSnapshotTest::RunTest(const FString&)
{
	FEFAudioDeviceInfo Microphone;
	Microphone.DeviceType = EEFAudioDeviceType::Input;
	Microphone.DeviceID = TEXT("microphone");
	Microphone.Backend = EEFAudioDeviceBackend::WindowsCoreAudio;
	FEFAudioDeviceInfo Speaker = Microphone;
	Speaker.DeviceType = EEFAudioDeviceType::Output;
	Speaker.DeviceID = TEXT("speaker");
	FEFAudioDeviceInfo Voice = Microphone;
	Voice.Backend = EEFAudioDeviceBackend::UnrealVoiceChat;
	const TArray<FEFAudioDeviceInfo> Previous{ Microphone, Speaker, Voice };

	FWindowsAudioDeviceSnapshot Snapshot;
	Snapshot.bOutputComplete = true; // Last speaker unplugged while one microphone query failed.
	Snapshot.Devices.Emplace_GetRef(Microphone).DeviceID = TEXT("partial input");
	Snapshot.RetainIncompleteFlows(Previous);
	if (!TestEqual(TEXT("A confirmed empty output list and a partial input leave one endpoint"), Snapshot.Devices.Num(), 1)) return false;
	TestEqual(TEXT("The previous Windows microphone is preserved"), Snapshot.Devices[0].DeviceID, Microphone.DeviceID);

	Snapshot.Devices.Reset();
	Snapshot.bOutputComplete = false;
	Snapshot.bInputComplete = true;
	FEFAudioDeviceInfo NewMicrophone = Microphone;
	NewMicrophone.DeviceID = TEXT("new microphone");
	Snapshot.Devices.Add(NewMicrophone);
	Snapshot.RetainIncompleteFlows(Previous);
	if (!TestEqual(TEXT("A failed speaker query still allows microphone changes"), Snapshot.Devices.Num(), 2)) return false;
	TestEqual(TEXT("Fresh input survives"), Snapshot.Devices[0].DeviceID, NewMicrophone.DeviceID);
	TestEqual(TEXT("Previous output survives"), Snapshot.Devices[1].DeviceID, Speaker.DeviceID);
	return !HasAnyErrors();
}

/** Mutes this process in the system's own volume mixer, which nothing in the engine sees, and has the subsystem lift it. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAudioSystemMuteTest, "UnrealExtendedFramework.AudioDevices.SystemMute",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFAudioSystemMuteTest::RunTest(const FString&)
{
	const TSharedRef<EFTest::FScopedGameInstance> Game = MakeShared<EFTest::FScopedGameInstance>();
	UEFAudioDeviceSubsystem* Devices = Game->GetSubsystem<UEFAudioDeviceSubsystem>();
	const UWorld* World = Game->GetWorld();
	const bool bHasEndpoint = Devices && Devices->GetOutputDevices().ContainsByPredicate([](const FEFAudioDeviceInfo& Device)
	{
		return Device.Backend == EEFAudioDeviceBackend::WindowsCoreAudio;
	});
	if (!World || !World->GetAudioDeviceRaw() || !bHasEndpoint)
	{
		AddInfo(TEXT("No audio here (-nosound, or a machine without an output device): there is nothing to mute."));
		return true;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the sound to be found playing"), [Game, Devices]
	{
		return Devices->GetOutputStatus().State == EEFAudioOutputState::Playing;
	}, 15.f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Game, Devices]
	{
		SetProcessMuted(Devices->GetOutputStatus().DeviceID, true);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the mute to be noticed"), [Game, Devices]
	{
		return Devices->GetOutputStatus().bMutedBySystem;
	}, 15.f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Game, Devices]
	{
		Devices->UnmuteInSystemMixer();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the mute to be gone"), [Game, Devices]
	{
		return !Devices->GetOutputStatus().bMutedBySystem;
	}, 15.f));
	return true;
}
#endif
