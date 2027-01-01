// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "EFAudioRoutingTypes.h"
#include "EFAudioDeviceSubsystem.generated.h"

class USoundBase;
class USoundWaveProcedural;
class UAudioComponent;
struct FEFAudioOutputRoute;
#if PLATFORM_WINDOWS
struct FEFAudioWindowsMeterCache;
struct FEFMixerOutput;
#endif

UENUM(BlueprintType)
enum class EEFAudioDeviceType : uint8
{
	Input,
	Output
};

UENUM(BlueprintType)
enum class EEFAudioDeviceBackend : uint8
{
	Unknown,
	PlatformDefault,
	UnrealVoiceChat,
	WindowsCoreAudio
};

UENUM(BlueprintType)
enum class EEFAudioDeviceSelectionResult : uint8
{
	Success,
	InvalidDevice,
	Unsupported,
	BackendUnavailable
};

USTRUCT(BlueprintType)
struct FEFAudioDeviceInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	FString DeviceName = TEXT("Default");

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	FString DeviceID = TEXT("Default");

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	bool bIsDefaultDevice = false;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	bool bIsInputDevice = false;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	bool bIsConnected = false;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	bool bCanBeSelected = false;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	EEFAudioDeviceType DeviceType = EEFAudioDeviceType::Output;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	EEFAudioDeviceBackend Backend = EEFAudioDeviceBackend::Unknown;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	FString BackendName = TEXT("Unknown");
};

USTRUCT(BlueprintType)
struct FEFAudioDeviceCapabilities
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	FString PlatformName = TEXT("Unknown");

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	bool bCanEnumerateInputDevices = false;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	bool bCanEnumerateOutputDevices = false;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	bool bCanSelectInputDevice = false;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	bool bCanSelectOutputDevice = false;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	bool bUsesUnrealVoiceChat = false;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	bool bUsesNativePlatformEnumeration = false;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	FString Notes;
};

UENUM(BlueprintType)
enum class EEFAudioOutputState : uint8
{
	/** Not checked yet, or a platform whose output the system routes by itself. */
	Unknown,
	/** Playing on the chosen device, or on the system's default while that is the choice. */
	Playing,
	/** The chosen device is not connected or would not open, so the system's default plays in its place. */
	PlayingOnDefault,
	/** Nothing is heard: no output device is connected, or none would open. The subsystem keeps trying. */
	Silent
};

/** Where the game's sound goes, as of the last check. */
USTRUCT(BlueprintType)
struct FEFAudioOutputStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	EEFAudioOutputState State = EEFAudioOutputState::Unknown;

	/** The device that plays; empty while none does. */
	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	FString DeviceID;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	FString DeviceName;

	/** The chosen device is connected, and would not open. */
	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	bool bChosenDeviceRefused = false;

	/** The system itself silences this game on that device: muted, or at zero, in Windows' volume mixer. */
	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	bool bMutedBySystem = false;

	bool operator==(const FEFAudioOutputStatus& Other) const
	{
		return State == Other.State && DeviceID == Other.DeviceID && DeviceName == Other.DeviceName
			&& bChosenDeviceRefused == Other.bChosenDeviceRefused && bMutedBySystem == Other.bMutedBySystem;
	}
};

DECLARE_MULTICAST_DELEGATE(FEFDeviceCacheChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAudioDevicesChanged, const TArray<FEFAudioDeviceInfo>&, AudioDevices);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAudioOutputStatusChanged, const FEFAudioOutputStatus&, Status);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnDeviceDisconnected, const FEFAudioDeviceInfo&, DisconnectedDevice);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnActiveAudioDeviceChanged, EEFAudioDeviceType, DeviceType, const FEFAudioDeviceInfo&, DeviceInfo);

/**
 * The machine's audio devices, and the one the game plays through.
 *
 * On Windows the subsystem keeps the audio mixer on the chosen device rather than asking for it once. The engine drops a
 * request made during another swap, reports one it ignored as a success, moves off the chosen device whenever the system's
 * default changes, and after a device fails to open runs on silently until Windows happens to announce another change. So
 * the choice is remembered, and on every device event and every poll the mixer is compared with it and moved if it is
 * elsewhere (VerifyOutput). A chosen device that is unplugged gives way to the system's default and is taken up again when
 * it comes back.
 */
UCLASS(BlueprintType, Blueprintable)
class UNREALEXTENDEDFRAMEWORK_API UEFAudioDeviceSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "Audio", meta = (WorldContext = "WorldContextObject"))
	static UEFAudioDeviceSubsystem* GetAudioDeviceSubsystem(const UObject* WorldContextObject);

	UFUNCTION(BlueprintCallable, Category = "Audio|Devices")
	void RestartDeviceMonitoring();

	UFUNCTION(BlueprintCallable, Category = "Audio|Devices")
	void RefreshDeviceList();

	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	TArray<FEFAudioDeviceInfo> GetAllDevices() const;

	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	TArray<FEFAudioDeviceInfo> GetOutputDevices() const;

	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	TArray<FEFAudioDeviceInfo> GetInputDevices() const;

	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	FEFAudioDeviceInfo GetDefaultOutputDevice() const;

	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	FEFAudioDeviceInfo GetDefaultInputDevice() const;

	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	FEFAudioDeviceInfo GetActiveOutputDevice() const;

	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	FEFAudioDeviceInfo GetActiveInputDevice() const;

	UFUNCTION(BlueprintCallable, Category = "Audio|Devices")
	bool SetOutputDevice(const FString& DeviceID);

	UFUNCTION(BlueprintCallable, Category = "Audio|Devices")
	bool SetInputDevice(const FString& DeviceID);

	UFUNCTION(BlueprintCallable, Category = "Audio|Devices")
	EEFAudioDeviceSelectionResult SelectOutputDevice(const FString& DeviceID);

	UFUNCTION(BlueprintCallable, Category = "Audio|Devices")
	EEFAudioDeviceSelectionResult SelectInputDevice(const FString& DeviceID);

	/** The device last selected, connected or not. "Default" follows the system's default device. */
	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	FString GetChosenDeviceID(EEFAudioDeviceType DeviceType) const;

	/**
	 * A device by its id, whether or not it is connected (bIsConnected). One that is not is named from this session, else
	 * by the system, which remembers the endpoints it has had. False for an id neither knows.
	 */
	UFUNCTION(BlueprintCallable, Category = "Audio|Devices")
	bool FindKnownDevice(EEFAudioDeviceType DeviceType, const FString& DeviceID, FEFAudioDeviceInfo& OutDevice) const;

	/** Where the game's sound goes, as of the last check. */
	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	FEFAudioOutputStatus GetOutputStatus() const { return OutputStatus; }

	/** Checks now that the game plays on the chosen device, and moves it there if not. Nothing is interrupted when it does. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Devices")
	void VerifyOutput();

	/**
	 * Takes the game's own mute off in the system's volume mixer, and raises a volume of zero there. Only for something the
	 * player did to hear the game: the mute may be their doing.
	 */
	UFUNCTION(BlueprintCallable, Category = "Audio|Devices")
	void UnmuteInSystemMixer();

	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	FEFAudioDeviceCapabilities GetCapabilities() const;

	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	FString GetLastError() const;

	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	bool IsInputDeviceSelectionSupported() const;

	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	bool IsOutputDeviceSelectionSupported() const;

	/**
	 * Enable metering after explicit user action and platform permission. The caller supplies the
	 * current permission result and must end on revocation. No OS prompt or capture is started here.
	 * Weak consumers are local to this game and its current world. Repeated calls are idempotent.
	 */
	UFUNCTION(BlueprintCallable, Category = "Audio|Devices|Meter")
	bool BeginInputMeter(UObject* Consumer, bool bMicrophonePermissionGranted);

	UFUNCTION(BlueprintCallable, Category = "Audio|Devices|Meter")
	void EndInputMeter(UObject* Consumer);

	/** Input reads (including Windows endpoint peaks) return zero without an authorized meter. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Devices|Meter")
	float GetCurrentInputLevel();

	/** Fallback output analysis expires automatically when polling stops. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Devices|Meter")
	float GetCurrentOutputLevel();

	UFUNCTION(BlueprintCallable, Category = "Audio|Devices|Meter")
	float GetCurrentInputLevelRaw();

	UFUNCTION(BlueprintCallable, Category = "Audio|Devices|Meter")
	float GetCurrentOutputLevelRaw();

	UFUNCTION(BlueprintCallable, Category = "Audio|Devices|Meter")
	float GetDeviceLevel(EEFAudioDeviceType DeviceType, const FString& DeviceID);

	UFUNCTION(BlueprintCallable, Category = "Audio|Devices|Meter")
	float GetDeviceLevelRaw(EEFAudioDeviceType DeviceType, const FString& DeviceID);

	UFUNCTION(BlueprintPure, Category = "Audio|Devices")
	FString ResolvePreferredDeviceID(EEFAudioDeviceType DeviceType, const FString& DeviceID) const;

	/** Providers use their own logged-in session. Voice devices never reroute the game mixer. */
	UFUNCTION(BlueprintPure, Category = "Audio|Voice")
	TArray<FName> GetVoiceProviders() const;

	/** Starts tracking this provider. The device monitor retries deferred choices on login and reconnect. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Voice")
	FEFVoiceRouteStatus RefreshVoiceRoute(FName Provider);

	UFUNCTION(BlueprintPure, Category = "Audio|Voice")
	FEFVoiceRouteStatus GetVoiceRouteStatus(FName Provider) const;

	UFUNCTION(BlueprintCallable, Category = "Audio|Voice")
	EEFVoiceRequestState SelectVoiceDevice(FName Provider, EEFAudioDeviceType Direction, const FString& DeviceID);

	/** Affects outgoing voice only. Zero to twice unity, subject to the provider's limits. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Voice")
	EEFVoiceRequestState SetVoiceInputGain(FName Provider, float Gain);

	UPROPERTY(BlueprintAssignable, Category = "Audio|Voice")
	FOnEFVoiceRouteChanged OnVoiceRouteChanged;

	/** Explicit query, never run on the 2-second device poll. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Devices")
	FEFAudioOutputHardware GetOutputCapabilities();

	FEFOutputHardwareProbe OutputHardwareProbe;

	/** Plays a supplied clip locally through the game mixer for at most three seconds. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Devices")
	bool TestOutput(USoundBase* Clip, float Gain = 0.25f);

	UFUNCTION(BlueprintCallable, Category = "Audio|Devices")
	void StopOutputTest();

	/** Local, low-volume sidetone for eight seconds. Never starts from a meter, setting or voice login.
	 * Call only while the permission grant is current and the listener has confirmed headphones. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Devices|Meter")
	bool StartMicrophoneMonitor(UObject* Consumer, bool bMicrophonePermissionGranted, bool bHeadphonesConfirmed);

	/** Stop a consumer's sidetone. Pass null to cancel for the entire game instance. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Devices|Meter")
	void StopMicrophoneMonitor(UObject* Consumer = nullptr);

	UFUNCTION(BlueprintPure, Category = "Audio|Devices|Meter")
	bool IsMicrophoneMonitorActive() const { return MonitorTimer.IsValid(); }

	UFUNCTION(BlueprintPure, Category = "Audio|Devices|Meter")
	bool IsInputMeterEnabled() const { return !InputMeters.IsEmpty(); }

	/** A widget that lost consent must not resume its meter when a different consumer opts in. */
	bool HasInputMeter(UObject* Consumer) const;

	/** Call on OS permission revocation. Stops local capture and discards meter and sidetone consent. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Devices|Meter")
	void RevokeMicrophonePermission();

	/** Settings rebuild their cached options before widgets receive OnAudioDevicesChanged. */
	FEFDeviceCacheChanged OnDeviceCacheChanged;

	UPROPERTY(BlueprintAssignable, Category = "Audio|Devices|Events")
	FOnAudioDevicesChanged OnAudioDevicesChanged;

	UPROPERTY(BlueprintAssignable, Category = "Audio|Devices|Events")
	FOnDeviceDisconnected OnDeviceDisconnected;

	UPROPERTY(BlueprintAssignable, Category = "Audio|Devices|Events")
	FOnActiveAudioDeviceChanged OnActiveAudioDeviceChanged;

	/** GetOutputStatus changed: the sound moved to another device, was lost or came back, or the system muted it. */
	UPROPERTY(BlueprintAssignable, Category = "Audio|Devices|Events")
	FOnAudioOutputStatusChanged OnOutputStatusChanged;

private:
	FEFVoiceRouteStatus UpdateVoiceRoute(FEFVoiceRouteStatus Route);
	void RegisterDeviceStatus();
	TMap<FName, FEFVoiceRouteStatus> VoiceRoutes;
	bool bUpdatingVoiceRoute = false;
	int32 DeviceStatusHandle = INDEX_NONE;
	int32 VoiceSubmissions = 0;
	int32 VoiceFailures = 0;
	TWeakObjectPtr<UAudioComponent> OutputTest;
	FTSTicker::FDelegateHandle OutputTestTimer;

	UWorld* ResolveWorld() const;
	void RefreshDeviceCache(bool bBroadcastChanges);
	void StartDeviceMonitoring();
	void StopDeviceMonitoring();
	bool TickDeviceMonitor(float DeltaTime);
	void BindDeviceEvents();
	void UnbindDeviceEvents();
	/** Reads the devices again. A call made while a reading is under way is answered by one more after it. */
	void CheckDeviceConnectivity();
	void RememberDeviceNames();
	enum class ECacheUpdate : uint8 { Initial, Manual, Monitor };
	void ApplyDeviceSnapshot(const TArray<FEFAudioDeviceInfo>& PlatformDevices, ECacheUpdate Update);

	void PruneInputMeters(UWorld* Closing = nullptr);
	void OnMeterWorldCleanup(UWorld* World, bool, bool);
	bool EnsureInputLevelCapture();
	bool TickMicrophoneMonitor(float DeltaTime);
	float ReadCaptureLevel(USoundWaveProcedural* LocalMonitor);
	void ResetInputMeter();
	void StopInputLevelCapture();
	friend class UEFSettingsWidgetAudioDevice;
	float ReadDeviceLevel(EEFAudioDeviceType DeviceType, const FString& DeviceID, UObject* OutputConsumer);
	bool IsMeteringActiveOutput(const FString& DeviceID) const;
	void TrackOutputMeter(UObject* Consumer);
	void EndOutputMeter(UObject* Consumer);
	bool HasOutputMeterDemand(double Now);
	void PruneOutputMeters(double Now);
	bool EnsureOutputAnalysisStarted(UWorld* World);
	void StopOutputAnalysis();
	void AddPlatformDefaultFallbacks();

	/** A pending choice and a confirmed endpoint have different lifetimes. */
	void ObserveActiveInput(bool bInitial = false);
	void ObserveActiveEndpoint(EEFAudioDeviceType DeviceType, const FString& Endpoint, bool bInitial = false);
	FString ConfirmedInput;
	FString ConfirmedOutput;

	EEFAudioDeviceSelectionResult SelectDevice(const FString& DeviceID, EEFAudioDeviceType DeviceType);
	void AddOrUpdateDevice(const FEFAudioDeviceInfo& DeviceInfo);
	const FEFAudioDeviceInfo* FindDevice(const FString& DeviceID, EEFAudioDeviceType DeviceType) const;
	FEFAudioDeviceInfo FindDefaultDevice(EEFAudioDeviceType DeviceType) const;
	FEFAudioDeviceInfo FindActiveDevice(EEFAudioDeviceType DeviceType) const;
	TArray<FEFAudioDeviceInfo> BuildAllDevices() const;
	FEFAudioDeviceCapabilities BuildCapabilities() const;

	bool HasSelectableDevice(EEFAudioDeviceType DeviceType) const;
	bool HasRealDevice(EEFAudioDeviceType DeviceType) const;
	bool AreDeviceListsEquivalent(const TArray<FEFAudioDeviceInfo>& PreviousDevices, const TArray<FEFAudioDeviceInfo>& CurrentDevices) const;
	void BroadcastDisconnectedDevices(const TArray<FEFAudioDeviceInfo>& PreviousDevices, const TArray<FEFAudioDeviceInfo>& CurrentDevices);

	FString GetPlatformName() const;
	FString GetPlatformSupportNotes() const;
	FString GetBackendName(EEFAudioDeviceBackend Backend) const;
	FString NormalizeDeviceId(const FString& DeviceID) const;
	bool IsDefaultDeviceId(const FString& DeviceID) const;
	void SetLastError(const FString& ErrorMessage);

#if PLATFORM_WINDOWS
	void HandleOutputChecked(const FEFAudioOutputRoute& Route, const FEFMixerOutput& Mixer, bool bAskedToMove);
#endif

	TArray<FEFAudioDeviceInfo> OutputDevices;
	TArray<FEFAudioDeviceInfo> InputDevices;
	/** Every device seen this session by its alias key, so one that is unplugged keeps its name. */
	TMap<FString, FString> KnownDeviceNames;
	/** The output in use: "Default" while the system's default plays, chosen or standing in for a missing device. */
	FString ActiveOutputDeviceID = TEXT("Default");
	/** The input selected, whether or not it is connected. */
	FString ActiveInputDeviceID = TEXT("Default");
	/** The output selected, whether or not it is connected. */
	FString ChosenOutputDeviceID = TEXT("Default");
	FEFAudioOutputStatus OutputStatus;
	FString LastError;

	/** Real time, not the world's: a device unplugged in a paused game or behind a loading screen is noticed all the same. */
	FTSTicker::FDelegateHandle DeviceMonitorHandle;
	TMap<TWeakObjectPtr<UObject>, TWeakObjectPtr<UWorld>> InputMeters;
	FDelegateHandle MeterCleanup;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FEFAudioMeterDemandTest;
	friend class FEFAudioDeviceOptionsTest;
#endif
	bool bIsInitialized = false;
	FTSTicker::FDelegateHandle MonitorTimer;
	TWeakObjectPtr<UObject> MonitorOwner;
	TWeakObjectPtr<UWorld> MonitorWorld;
	TWeakObjectPtr<UAudioComponent> MonitorAudio;
	UPROPERTY(Transient)
	TObjectPtr<USoundWaveProcedural> MonitorWave;
	double MonitorDeadline = 0.;
	float MonitorLevel = 0.f;
	TSharedPtr<class IVoiceCapture> InputLevelCapture;
	double NextCaptureAttempt = 0.;
	int32 InputLevelCaptureRetryAttempts = 0;
	TArray<float> OutputAnalysisFrequencies;
	TSet<TWeakObjectPtr<UObject>> OutputMeters;
	double DirectOutputMeterDeadline = 0.;
	TWeakObjectPtr<UWorld> OutputAnalysisWorld;
	int64 OutputAnalysisDeviceId = INDEX_NONE;
#if PLATFORM_WINDOWS
	/** One value-only CoreAudio snapshot may be in flight. Manual refreshes invalidate its generation. */
	bool bWindowsDeviceSnapshotInFlight = false;
	bool bReadDevicesAgain = false;
	uint64 WindowsDeviceSnapshotGeneration = 0;

	/** One reading of the mixer may be in flight on the audio thread. */
	bool bOutputCheckInFlight = false;
	bool bVerifyOutputAgain = false;
	/** The endpoint the mixer was last sent to, the requests made for it so far, and when the next one is due. */
	FString OutputRouteDeviceID;
	int32 OutputMoves = 0;
	double NextOutputMoveTime = 0.0;
	/** A chosen device that is connected but would not open. It is tried again when selected or plugged in anew. */
	FString RefusedOutputDeviceID;
	/** The endpoint on which the system's volume mixer silences this game, as last read; empty for none. */
	FString MutedOutputDeviceID;
	/** The audio device whose own following of the system's default is switched off, INDEX_NONE for none. */
	int64 PinnedAudioDeviceId = INDEX_NONE;
	/** Game-thread COM interfaces only; peak values are read afresh on every query. */
	TSharedPtr<FEFAudioWindowsMeterCache> WindowsMeterCache;
#endif
};
