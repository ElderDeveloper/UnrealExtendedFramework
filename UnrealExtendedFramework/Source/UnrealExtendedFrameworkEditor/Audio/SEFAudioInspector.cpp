// Copyright Moon Punch Games. All Rights Reserved.

#include "Audio/SEFAudioInspector.h"

#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
#include "EFFrameworkMessages.h"
#endif
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Styling/AppStyle.h"
#include "Systems/Audio/EFAccessibilitySubmix.h"
#include "Systems/Audio/EFAudioMixProfile.h"
#include "Systems/UI/EFPlayerPresentationSubsystem.h"
#include "UObject/Package.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "EFAudioInspector"

namespace EFAudioInspector
{
	static FString Label(const FString& Name, const FString& Id)
	{
		return Name.IsEmpty() || Name == Id ? TEXT("Unnamed endpoint") : Name;
	}

	// Use cached lists only. Looking up an unknown endpoint through the platform can open a device.
	static FString Selection(const TArray<FEFAudioDeviceInfo>& Devices, const FString& Choice)
	{
		if (Choice.IsEmpty() || Choice == TEXT("Default")) return TEXT("System default");
		const auto* Selected = Devices.FindByPredicate([&](const FEFAudioDeviceInfo& D)
		{
			return D.DeviceID.Equals(Choice, ESearchCase::CaseSensitive);
		});
		if (!Selected) return TEXT("Disconnected");
		FString Text = Label(Selected->DeviceName, Selected->DeviceID);
		int32 Similar = 0, Index = 1;
		for (const auto& Other : Devices)
		{
			if (Other.DeviceID == TEXT("Default") || Other.DeviceName != Selected->DeviceName) continue;
			++Similar;
			if (Other.DeviceID.Compare(Choice, ESearchCase::CaseSensitive) < 0) ++Index;
		}
		if (Similar > 1) Text += FString::Printf(TEXT(" (%d)"), Index);
		if (!Selected->bIsConnected) Text += TEXT(" (disconnected)");
		return Text;
	}

	static FString Describe(const FEFAudioOutputStatus& Status)
	{
		FString Text = StaticEnum<EEFAudioOutputState>()->GetNameStringByValue(int64(Status.State));
		if (!Status.DeviceName.IsEmpty())
		{
			Text += TEXT("  /  ") + Label(Status.DeviceName, Status.DeviceID);
		}
		if (Status.bChosenDeviceRefused) Text += TEXT("  /  selected device refused");
		if (Status.bMutedBySystem) Text += TEXT("  /  muted in system mixer");
		return Text;
	}

	static FString VoiceSummary(const FEFVoiceRouteStatus& Status)
	{
		auto State = [](EEFVoiceRequestState Value)
		{
			return StaticEnum<EEFVoiceRequestState>()->GetNameStringByValue(int64(Value));
		};
		return FString::Printf(TEXT("%s  /  %s     Input %s     Output %s     Gain %s"),
			*Status.Provider.ToString(), Status.bReady ? TEXT("ready") : TEXT("not ready"),
			*State(Status.InputState), *State(Status.OutputState), *State(Status.GainState));
	}

	static FString VoiceEndpoint(const TArray<FEFVoiceRouteOption>& Options, const FString& Requested)
	{
		if (Requested.IsEmpty()) return TEXT("unset");
		if (Requested == TEXT("Default")) return TEXT("provider default");
		for (const auto& Option : Options)
		{
			if (Requested.Equals(Option.Id, ESearchCase::CaseSensitive)) return Label(Option.Label, Option.Id);
		}
		return TEXT("unavailable");
	}

	static FText WorldTitle(const UWorld* InWorld)
	{
		if (!InWorld) return LOCTEXT("StartPIE", "Start Play in Editor to inspect audio");
		const auto Mode = InWorld->GetNetMode();
		const TCHAR* Role = Mode == NM_DedicatedServer ? TEXT("Dedicated server") :
			Mode == NM_ListenServer ? TEXT("Listen server") : Mode == NM_Client ? TEXT("Client") : TEXT("Standalone");
		return FText::FromString(FString::Printf(TEXT("PIE %d    /    %s    /    %s"),
			InWorld->GetPackage()->GetPIEInstanceID(), Role, *InWorld->GetName()));
	}

	static TSharedRef<SWidget> Panel(const FText& Title, const TSharedRef<SWidget>& Content)
	{
		return SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder")).Padding(10.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
			[
				SNew(STextBlock).Text(Title).Font(FAppStyle::GetFontStyle("BoldFont"))
				.ColorAndOpacity(FLinearColor(0.37f, 0.78f, 1.f))
			]
			+ SVerticalBox::Slot().AutoHeight()[Content]
		];
	}

	static FString Decibels(float Linear)
	{
		return Linear > 0.f ? FString::Printf(TEXT("%+.1f"), 20.f * FMath::LogX(10.f, Linear)) : TEXT("-inf");
	}
}

void UEFAudioInspectorHistory::Observe(UEFAudioDeviceSubsystem* InDevices)
{
	VoiceListener.Unregister();
	ActiveListener.Unregister();
	if (UEFAudioDeviceSubsystem* Old = Devices.Get())
	{
		Old->OnDeviceDisconnected.RemoveDynamic(this, &UEFAudioInspectorHistory::Disconnected);
		Old->OnOutputStatusChanged.RemoveDynamic(this, &UEFAudioInspectorHistory::RouteChanged);
		Old->OnVoiceRouteChanged.RemoveDynamic(this, &UEFAudioInspectorHistory::VoiceChanged);
		Old->OnActiveAudioDeviceChanged.RemoveDynamic(this, &UEFAudioInspectorHistory::ActiveChanged);
	}
	Devices = InDevices;
	Probe.Reset();
	if (InDevices)
	{
		InDevices->OnDeviceDisconnected.AddDynamic(this, &UEFAudioInspectorHistory::Disconnected);
		InDevices->OnOutputStatusChanged.AddDynamic(this, &UEFAudioInspectorHistory::RouteChanged);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
		if (auto* Bus = UEFMessageSubsystem::Get(InDevices))
		{
			VoiceListener = Bus->RegisterListenerFrom<FEFVoiceRouteChangedMessage>(InDevices, EFFrameworkMessages::VoiceRouteChanged,
				[this](FGameplayTag, const FEFVoiceRouteChangedMessage& Message)
				{
					if (Devices.IsValid()) VoiceChanged(Devices->GetVoiceRouteStatus(Message.Provider));
				}, this);
			ActiveListener = Bus->RegisterListenerFrom<FEFActiveAudioDeviceChangedMessage>(InDevices, EFFrameworkMessages::ActiveAudioDeviceChanged,
				[this](FGameplayTag, const FEFActiveAudioDeviceChangedMessage& Message)
				{
					if (!Devices.IsValid()) return;
					if (Message.bInput) ActiveChanged(EEFAudioDeviceType::Input, Devices->GetActiveInputDevice());
					else ActiveChanged(EEFAudioDeviceType::Output, Devices->GetActiveOutputDevice());
				}, this);
		}
#endif
		if (!VoiceListener.IsValid()) InDevices->OnVoiceRouteChanged.AddDynamic(this, &UEFAudioInspectorHistory::VoiceChanged);
		if (!ActiveListener.IsValid()) InDevices->OnActiveAudioDeviceChanged.AddDynamic(this, &UEFAudioInspectorHistory::ActiveChanged);
	}
}

void UEFAudioInspectorHistory::Record(const FString& Entry)
{
	constexpr int32 Capacity = 64;
	if (Entries.Num() >= Capacity) Entries.Pop(EAllowShrinking::No);
	Entries.Insert(FDateTime::Now().ToString(TEXT("%H:%M:%S")) + TEXT("    ") + Entry, 0);
	Log = FString::Join(Entries, TEXT("\n"));
}

void UEFAudioInspectorHistory::Clear()
{
	Entries.Reset();
	Log.Reset();
}

void UEFAudioInspectorHistory::Disconnected(const FEFAudioDeviceInfo& Device)
{
	if (!Device.bIsInputDevice) Probe.Reset();
	Record(FString(Device.bIsInputDevice ? TEXT("Input disconnected    ") : TEXT("Output disconnected    "))
		+ EFAudioInspector::Label(Device.DeviceName, Device.DeviceID));
}

void UEFAudioInspectorHistory::RouteChanged(const FEFAudioOutputStatus& Status)
{
	Probe.Reset();
	Record(TEXT("Game output    ") + EFAudioInspector::Describe(Status));
}

void UEFAudioInspectorHistory::VoiceChanged(const FEFVoiceRouteStatus& Status)
{
	Record(EFAudioInspector::VoiceSummary(Status));
}

void UEFAudioInspectorHistory::ActiveChanged(EEFAudioDeviceType Type, const FEFAudioDeviceInfo& Device)
{
	if (Type == EEFAudioDeviceType::Output) Probe.Reset();
	Record(FString(Type == EEFAudioDeviceType::Output ? TEXT("Output selected    ") : TEXT("Meter input selected    "))
		+ EFAudioInspector::Label(Device.DeviceName, Device.DeviceID));
}

void SEFAudioInspector::Construct(const FArguments& InArgs)
{
	History.Reset(NewObject<UEFAudioInspectorHistory>());
	const auto Available = [this] { return GetLiveDevices() != nullptr; };
	const auto Meters = SNew(SVerticalBox);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		Meters->AddSlot().AutoHeight().Padding(0, 4)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
			[SNew(STextBlock).Text(FText::FromString(Side == 0 ? TEXT("L") : TEXT("R")))]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[SAssignNew(Bars[Side], SProgressBar).Percent(0.f).FillColorAndOpacity(FLinearColor(0.14f, 0.79f, 0.49f))]
			+ SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)
			[SAssignNew(Levels[Side], STextBlock).MinDesiredWidth(205.f)]
		];
	}
	using EFAudioInspector::Panel;
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(8)
		[
			SNew(SComboButton).OnGetMenuContent(this, &SEFAudioInspector::WorldMenu)
			.ButtonContent()[SAssignNew(WorldLabel, STextBlock)]
		]
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot().Padding(8, 3)
			[
				Panel(LOCTEXT("Output", "Game output"), SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SAssignNew(GameOutput, STextBlock).AutoWrapText(true)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text(LOCTEXT("Probe", "Check format and spatial audio"))
						.IsEnabled_Lambda(Available).OnClicked(this, &SEFAudioInspector::ProbeHardware)
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0)
					[
						SNew(SButton).Text(LOCTEXT("Test", "Test output"))
						.ToolTipText(LOCTEXT("TestHelp", "Play the profile's output test clip for up to three seconds."))
						.IsEnabled_Lambda([this, Available] { auto* Profile = GetProfile(); return Available() && Profile && Profile->OutputTestClip != nullptr; })
						.OnClicked(this, &SEFAudioInspector::PlayTest)
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text(LOCTEXT("Stop", "Stop test"))
						.IsEnabled_Lambda(Available).OnClicked(this, &SEFAudioInspector::StopTest)
					]
				])
			]
			+ SScrollBox::Slot().Padding(8, 3)
			[
				Panel(LOCTEXT("Meters", "Stereo submix"), SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SAssignNew(MeterSource, STextBlock).AutoWrapText(true)]
				+ SVerticalBox::Slot().AutoHeight()[Meters])
			]
			+ SScrollBox::Slot().Padding(8, 3)
			[
				Panel(LOCTEXT("Mixes", "Framework mixes and channel gains"), SAssignNew(Mixes, STextBlock).AutoWrapText(true))
			]
			+ SScrollBox::Slot().Padding(8, 3)
			[
				Panel(LOCTEXT("Voice", "Voice chat and local monitoring"), SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Voice, STextBlock).AutoWrapText(true)]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 8, 0, 0)
				[
					SNew(SButton).Text(LOCTEXT("RefreshVoice", "Refresh voice providers"))
					.ToolTipText(LOCTEXT("RefreshVoiceHelp", "Query registered voice providers and retry pending voice choices."))
					.IsEnabled_Lambda(Available).OnClicked(this, &SEFAudioInspector::RefreshVoice)
				])
			]
			+ SScrollBox::Slot().Padding(8, 3)
			[
				Panel(LOCTEXT("History", "Recent changes  /  newest first, up to 64 events"), SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 0, 0, 6)
				[SNew(SButton).Text(LOCTEXT("Clear", "Clear history")).OnClicked(this, &SEFAudioInspector::ClearHistory)]
				+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Events, STextBlock).AutoWrapText(true)])
			]
		]
	];
	Update(0.0, 0.f);
	RegisterActiveTimer(0.1f, FWidgetActiveTimerDelegate::CreateSP(this, &SEFAudioInspector::Update));
}

SEFAudioInspector::~SEFAudioInspector()
{
	if (History.IsValid()) History->Observe(nullptr);
}

TSharedRef<SWidget> SEFAudioInspector::WorldMenu()
{
	FMenuBuilder Menu(true, nullptr);
	if (GEngine)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType != EWorldType::PIE || !IsValid(Context.World()) || Context.World()->bIsTearingDown) continue;
			Menu.AddMenuEntry(EFAudioInspector::WorldTitle(Context.World()), FText(), FSlateIcon(),
				FUIAction(FExecuteAction::CreateSP(this, &SEFAudioInspector::SelectWorld, TWeakObjectPtr<UWorld>(Context.World()))));
		}
	}
	return Menu.MakeWidget();
}

void SEFAudioInspector::SelectWorld(TWeakObjectPtr<UWorld> Next)
{
	if (World.IsValid() && World == Next) return;
	World = Next;
	UGameInstance* Game = World.IsValid() ? World->GetGameInstance() : nullptr;
	const bool bSameGame = Game && History->Devices.IsValid() && History->Devices->GetGameInstance() == Game;
	History->Observe(Game ? Game->GetSubsystem<UEFAudioDeviceSubsystem>() : nullptr);
	if (World.IsValid())
	{
		if (!bSameGame) History->Clear();
		History->Record(TEXT("Inspecting    ") + EFAudioInspector::WorldTitle(World.Get()).ToString());
	}
	NextDetails = 0.0;
	RefreshDetails();
	RefreshMeters();
}

UEFAudioDeviceSubsystem* SEFAudioInspector::GetLiveDevices() const
{
	// A map can be replaced between Slate refreshes. A stale button must never target another PIE client.
	UWorld* Selected = World.Get();
	auto* Devices = History->Devices.Get();
	if (!GEngine || !Selected || !Devices || Selected->bIsTearingDown || Selected->GetNetMode() == NM_DedicatedServer)
		return nullptr;
	const auto* Context = GEngine->GetWorldContextFromWorld(Selected);
	const UGameInstance* Game = Selected->GetGameInstance();
	return Context && Context->WorldType == EWorldType::PIE && Game && Game == Devices->GetGameInstance() &&
		Game->GetWorld() == Selected ? Devices : nullptr;
}

UEFAudioMixProfile* SEFAudioInspector::GetProfile() const
{
	const auto* Mix = World.IsValid() ? World->GetSubsystem<UEFAudioMixSubsystem>() : nullptr;
	return Mix ? Mix->GetMixProfile() : nullptr;
}

EActiveTimerReturnType SEFAudioInspector::Update(double Time, float DeltaTime)
{
	if (Time >= NextDetails)
	{
		UWorld* First = nullptr;
		UWorld* TravelTarget = nullptr;
		const auto* PreviousGame = History->Devices.IsValid() ? History->Devices->GetGameInstance() : nullptr;
		bool bInPIE = false;
		if (GEngine)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* Candidate = Context.World();
				if (Context.WorldType != EWorldType::PIE || !IsValid(Candidate) || Candidate->bIsTearingDown) continue;
				if (!First || First->GetNetMode() == NM_DedicatedServer) First = Candidate;
				if (PreviousGame && Candidate->GetGameInstance() == PreviousGame) TravelTarget = Candidate;
				bInPIE |= Candidate == World.Get();
			}
		}
		if (!bInPIE && (First || World.IsValid() || World.IsStale() || History->Devices.IsValid()))
		{
			SelectWorld(TravelTarget ? TravelTarget : First);
		}
		else if (bInPIE && !History->Devices.IsValid() && World->GetGameInstance())
		{
			History->Observe(World->GetGameInstance()->GetSubsystem<UEFAudioDeviceSubsystem>());
		}
		RefreshDetails();
		NextDetails = Time + 0.5;
	}
	RefreshMeters();
	return EActiveTimerReturnType::Continue;
}

void SEFAudioInspector::RefreshDetails()
{
	using namespace EFAudioInspector;
	WorldLabel->SetText(WorldTitle(World.Get()));
	auto* Devices = History->Devices.Get();
	FString Routing;
	FString Chat;
	if (Devices)
	{
		const auto Output = Devices->GetOutputStatus();
		const FString Selected = Selection(Devices->GetOutputDevices(), Devices->GetChosenDeviceID(EEFAudioDeviceType::Output));
		const FString Mic = Selection(Devices->GetInputDevices(), Devices->GetChosenDeviceID(EEFAudioDeviceType::Input));
		Routing = FString::Printf(TEXT("Selected    %s\nActual       %s\n%s"), *Selected, *Describe(Output),
			History->Probe.IsEmpty() ? TEXT("Format and spatial support have not been queried.") : *History->Probe);
		Chat = FString::Printf(TEXT("Meter input    %s\nLocal input meter    %s      Microphone monitor    %s"), *Mic,
			Devices->IsInputMeterEnabled() ? TEXT("enabled") : TEXT("off"),
			Devices->IsMicrophoneMonitorActive() ? TEXT("active") : TEXT("off"));
		const TArray<FName> Providers = Devices->GetVoiceProviders();
		if (Providers.IsEmpty()) Chat += TEXT("\nNo voice provider registered.");
		for (FName Provider : Providers)
		{
			const auto Status = Devices->GetVoiceRouteStatus(Provider);
			Chat += TEXT("\n\n") + VoiceSummary(Status);
			const FString Gain = Status.RequestedGain >= 0.f ? FString::Printf(TEXT("%.2fx"), Status.RequestedGain) : TEXT("unset");
			Chat += FString::Printf(TEXT("\nRequested input    %s  (%d listed)\nRequested output    %s  (%d listed)\nRequested gain    %s"),
				*VoiceEndpoint(Status.Inputs, Status.RequestedInput), Status.Inputs.Num(),
				*VoiceEndpoint(Status.Outputs, Status.RequestedOutput), Status.Outputs.Num(), *Gain);
		}
	}
	else
	{
		Routing = Chat = TEXT("No active audio device subsystem.");
	}
	GameOutput->SetText(FText::FromString(Routing));
	Voice->SetText(FText::FromString(Chat));

	const auto* Mix = World.IsValid() ? World->GetSubsystem<UEFAudioMixSubsystem>() : nullptr;
	const auto* Profile = Mix ? Mix->GetMixProfile() : nullptr;
	FString Summary = TEXT("No active mix profile.");
	if (Profile)
	{
		Summary = FString::Printf(TEXT("%s    /    %s    /    %s%s\n%s    Balance %+.2f    %s"),
			*Profile->GetName(), *GetNameSafe(Profile->Mix.Get()), Mix->HasPushedMix() ? TEXT("pushed") : TEXT("inactive"),
			Mix->IsFocusMuted() ? TEXT("    muted on focus loss") : TEXT(""),
			Mix->IsMono() ? TEXT("Mono") : TEXT("Stereo"), Mix->GetBalance(), *Mix->GetDynamicRange().ToString());
		for (const auto& Channel : Profile->Channels)
		{
			const float Gain = Mix->GetGains().FindRef(Channel.SettingTag);
			Summary += FString::Printf(TEXT("\n%.2f    %s    /    %s"), Mix->IsFocusMuted() ? 0.f : Gain,
				*Channel.SettingTag.ToString(), *GetNameSafe(Channel.SoundClass.Get()));
		}
		if (!Profile->OutputTestClip) Summary += TEXT("\nNo output test clip assigned.");
	}
	if (Mix)
	{
		for (const auto& Duck : Mix->GetDucks())
		{
			Summary += FString::Printf(TEXT("\nDuck #%d    %s    /    %s"), Duck.Key,
				*Duck.Value.Source.ToString(), *GetNameSafe(Duck.Value.Mix.Get()));
		}
	}
	if (const UGameInstance* Game = World.IsValid() ? World->GetGameInstance() : nullptr)
	{
		for (ULocalPlayer* Player : Game->GetLocalPlayers())
		{
			const auto* Presentation = Player ? Player->GetSubsystem<UEFPlayerPresentationSubsystem>() : nullptr;
			if (Presentation && Presentation->GetActiveDuckMix())
			{
				Summary += FString::Printf(TEXT("\n%s    /    %s%s%s"), *Player->GetName(), *Presentation->GetActiveDuckMix()->GetName(),
					Presentation->IsCinematicDuck() ? TEXT("    cinematic") : TEXT(""),
					Presentation->IsLoadingDuck() ? TEXT("    loading") : TEXT(""));
			}
		}
	}
	Mixes->SetText(FText::FromString(Summary));
	Events->SetText(FText::FromString(History->Log));
}

void SEFAudioInspector::RefreshMeters()
{
	const auto* Profile = GetProfile();
	const auto* Preset = Profile ? Profile->Accessibility.Get() : nullptr;
	float Peak[2] = {}, RMS[2] = {};
	const bool bHasLevels = Preset && Preset->GetStereoMeter(Peak[0], Peak[1], RMS[0], RMS[1]);
	const FString Source = Preset ? Preset->GetName() + (bHasLevels
		? TEXT("    /    last stereo block for this preset across all streams") : TEXT("    /    awaiting a stereo block"))
		: TEXT("Assign an accessibility preset to the profile and stereo submix.");
	MeterSource->SetText(FText::FromString(Source));
	for (int32 Side = 0; Side < 2; ++Side)
	{
		Bars[Side]->SetPercent(FMath::Clamp(Peak[Side], 0.f, 1.f));
		Bars[Side]->SetFillColorAndOpacity(Peak[Side] >= 1.f ? FLinearColor(1.f, 0.35f, 0.1f) : FLinearColor(0.14f, 0.79f, 0.49f));
		Levels[Side]->SetText(bHasLevels ? FText::FromString(FString::Printf(TEXT("Peak %s    RMS %s dBFS"),
			*EFAudioInspector::Decibels(Peak[Side]), *EFAudioInspector::Decibels(RMS[Side]))) : LOCTEXT("NoSignal", "No meter data"));
	}
}

FReply SEFAudioInspector::ProbeHardware()
{
	if (auto* Devices = GetLiveDevices())
	{
		const auto Hardware = Devices->GetOutputCapabilities();
		History->Probe = Hardware.bFormatKnown
			? FString::Printf(TEXT("%d Hz    %d channels"), Hardware.SampleRate, Hardware.Channels) : TEXT("Unknown endpoint format");
		History->Probe += TEXT("    Spatial objects    ") + StaticEnum<EEFSpatialAudioSupport>()->GetNameStringByValue(int64(Hardware.SpatialObjects));
		if (Hardware.MaxDynamicObjects > 0)
		{
			History->Probe += FString::Printf(TEXT("    (%d max)"), Hardware.MaxDynamicObjects);
		}
		History->Record(History->Probe);
		RefreshDetails();
	}
	return FReply::Handled();
}

FReply SEFAudioInspector::RefreshVoice()
{
	if (auto* Devices = GetLiveDevices())
	{
		for (FName Name : Devices->GetVoiceProviders()) Devices->RefreshVoiceRoute(Name);
		RefreshDetails();
	}
	return FReply::Handled();
}

FReply SEFAudioInspector::PlayTest()
{
	const auto* Profile = GetProfile();
	if (auto* Devices = GetLiveDevices(); Devices && Profile && Profile->OutputTestClip)
	{
		History->Record(Devices->TestOutput(Profile->OutputTestClip.Get()) ? TEXT("Output test started") : TEXT("Output test unavailable"));
	}
	return FReply::Handled();
}

FReply SEFAudioInspector::StopTest()
{
	if (auto* Devices = GetLiveDevices()) Devices->StopOutputTest();
	return FReply::Handled();
}

FReply SEFAudioInspector::ClearHistory()
{
	History->Clear();
	Events->SetText(FText::GetEmpty());
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAudioInspectorDevicesTest, "UnrealExtendedFramework.AudioMix.InspectorDevices",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAudioInspectorDevicesTest::RunTest(const FString&)
{
	TArray<FEFAudioDeviceInfo> Cache;
	for (const TCHAR* Id : { TEXT("mic-b"), TEXT("mic-a") })
	{
		auto& Mic = Cache.AddDefaulted_GetRef();
		Mic.DeviceID = Id;
		Mic.DeviceName = TEXT("Headset");
		Mic.bIsConnected = true;
	}
	TestEqual(TEXT("Order follows stable IDs"), EFAudioInspector::Selection(Cache, TEXT("mic-b")), FString(TEXT("Headset (2)")));
	Cache.Swap(0, 1);
	TestEqual(TEXT("Reordering preserves labels"), EFAudioInspector::Selection(Cache, TEXT("mic-b")), FString(TEXT("Headset (2)")));
	TestEqual(TEXT("Missing selection stays distinct from default"), EFAudioInspector::Selection(Cache, TEXT("mic-c")), FString(TEXT("Disconnected")));
	TestEqual(TEXT("Redact unnamed endpoints"), EFAudioInspector::Label(TEXT("private"), TEXT("private")), FString(TEXT("Unnamed endpoint")));
	return true;
}
#endif
