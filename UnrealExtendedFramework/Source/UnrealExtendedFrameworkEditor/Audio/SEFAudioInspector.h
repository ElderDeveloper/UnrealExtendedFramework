// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ModularSettings/Settings/AudioDevice/EFAudioDeviceSubsystem.h"
#include "Messages/EFMessageSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SCompoundWidget.h"
#include "SEFAudioInspector.generated.h"

class SProgressBar;
class STextBlock;
class UEFAudioMixProfile;

/** Receive transient device events between Slate updates. Never owns the PIE session. */
UCLASS(Transient)
class UEFAudioInspectorHistory : public UObject
{
	GENERATED_BODY()

public:
	void Observe(UEFAudioDeviceSubsystem* InDevices);
	void Record(const FString& Entry);
	void Clear();
	TWeakObjectPtr<UEFAudioDeviceSubsystem> Devices;
	FString Probe;
	FString Log;

private:
	UFUNCTION() void Disconnected(const FEFAudioDeviceInfo& Device);
	UFUNCTION() void RouteChanged(const FEFAudioOutputStatus& Status);
	UFUNCTION() void VoiceChanged(const FEFVoiceRouteStatus& Status);
	UFUNCTION() void ActiveChanged(EEFAudioDeviceType Type, const FEFAudioDeviceInfo& Device);

	FEFMessageListenerHandle VoiceListener;
	FEFMessageListenerHandle ActiveListener;
	TArray<FString> Entries;
};

/** Live inspection of cached audio state. Only explicit button actions touch devices. */
class SEFAudioInspector : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEFAudioInspector) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SEFAudioInspector() override;

private:
	TSharedRef<SWidget> WorldMenu();
	void SelectWorld(TWeakObjectPtr<UWorld> Next);
	UEFAudioMixProfile* GetProfile() const;
	UEFAudioDeviceSubsystem* GetLiveDevices() const;
	EActiveTimerReturnType Update(double Time, float DeltaTime);
	void RefreshDetails();
	void RefreshMeters();
	FReply ProbeHardware();
	FReply RefreshVoice();
	FReply PlayTest();
	FReply StopTest();
	FReply ClearHistory();

	TStrongObjectPtr<UEFAudioInspectorHistory> History;
	TWeakObjectPtr<UWorld> World;
	double NextDetails = 0.0;
	TSharedPtr<STextBlock> WorldLabel;
	TSharedPtr<STextBlock> GameOutput;
	TSharedPtr<STextBlock> Voice;
	TSharedPtr<STextBlock> Mixes;
	TSharedPtr<STextBlock> MeterSource;
	TSharedPtr<STextBlock> Levels[2];
	TSharedPtr<SProgressBar> Bars[2];
	TSharedPtr<STextBlock> Events;
};
