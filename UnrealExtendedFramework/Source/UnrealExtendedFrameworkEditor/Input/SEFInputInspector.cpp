// Copyright Moon Punch Games. All Rights Reserved.

#include "Input/SEFInputInspector.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedActionKeyMapping.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "Misc/EngineVersionComparison.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "ModularSettings/Settings/InputBinding/EFInputTriggerBindingChord.h"
#include "Styling/AppStyle.h"
#include "Systems/Input/EFInputDeviceSubsystem.h"
#include "Systems/Input/Modifiers/EFInputModifiers.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "UObject/Package.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "EFInputInspector"

namespace EFInputInspector
{
	struct FTarget
	{
		TWeakObjectPtr<ULocalPlayer> Player;
		FText Label;
	};

	static TArray<FTarget> Players()
	{
		TArray<FTarget> Targets;
		if (!GEngine) return Targets;
		for (const auto& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (Context.WorldType != EWorldType::PIE || !IsValid(World) || World->bIsTearingDown) continue;
			UGameInstance* Game = World->GetGameInstance();
			if (!Game) continue;
			const auto& Locals = Game->GetLocalPlayers();
			for (int32 Index = 0; Index < Locals.Num(); ++Index)
			{
				ULocalPlayer* Player = Locals[Index];
				if (!IsValid(Player)) continue;
				const TCHAR* Mode = World->GetNetMode() == NM_Client ? TEXT("Client") :
					World->GetNetMode() == NM_ListenServer ? TEXT("Listen server") : TEXT("Local");
				Targets.Add(FTarget{Player, FText::FromString(FString::Printf(TEXT("PIE %d  ·  %s  ·  %s  ·  P%d"),
					Context.PIEInstance, Mode, *World->GetName(), Index + 1))});
			}
		}
		return Targets;
	}

	struct FContext
	{
		const UInputMappingContext* Context;
		int32 Priority;
	};

	// Enhanced Player Input's collection accessors are protected. Inspect just this player's
	// reflected runtime containers, validate their types and never modify or retain their contents.
	static const FMapProperty* ContextMap()
	{
		// Prefer the tracking-aware layout. On older engines only the legacy map is available.
		for (const TCHAR* Name : { TEXT("AppliedInputContextData"), TEXT("AppliedInputContexts") })
		{
			const auto* Property = FindFProperty<FMapProperty>(UEnhancedPlayerInput::StaticClass(), Name);
			const auto* Key = Property ? CastField<FObjectProperty>(Property->KeyProp) : nullptr;
			if (Key && Key->PropertyClass && Key->PropertyClass->IsChildOf(UInputMappingContext::StaticClass()))
				return Property;
		}
		return nullptr;
	}

	static bool Contexts(const UEnhancedPlayerInput* Input, const UEnhancedInputLocalPlayerSubsystem* Subsystem,
		TArray<FContext>& Out)
	{
		const auto* Property = ContextMap();
		if (!Property) return false;
		const auto* Key = CastFieldChecked<FObjectProperty>(Property->KeyProp);
		FScriptMapHelper Map(Property, Property->ContainerPtrToValuePtr<void>(Input));
		for (int32 Index = 0; Index < Map.GetMaxIndex(); ++Index)
		{
			if (!Map.IsValidIndex(Index)) continue;
			auto* Context = Cast<UInputMappingContext>(Key->GetObjectPropertyValue(Map.GetKeyPtr(Index)));
			int32 Priority = 0;
			if (IsValid(Context) && Subsystem->HasMappingContext(Context, Priority)) Out.Add(FContext{Context, Priority});
		}
		Out.Sort([](const FContext& A, const FContext& B)
		{
			return A.Priority == B.Priority ? A.Context->GetName() < B.Context->GetName() : A.Priority > B.Priority;
		});
		return true;
	}

	static const TArray<FEnhancedActionKeyMapping>* Mappings(const UEnhancedPlayerInput* Input)
	{
		const auto* Property = FindFProperty<FArrayProperty>(UEnhancedPlayerInput::StaticClass(), TEXT("EnhancedActionMappings"));
		const auto* Element = Property ? CastField<FStructProperty>(Property->Inner) : nullptr;
		if (!Element || Element->Struct != FEnhancedActionKeyMapping::StaticStruct()) return nullptr;
		return Property->ContainerPtrToValuePtr<TArray<FEnhancedActionKeyMapping>>(Input);
	}

	static FString KeyName(const FEnhancedActionKeyMapping& Mapping, const UEFLocalInputBindings* Bindings, const UEnhancedPlayerInput& Input)
	{
		FString Name;
		if (Bindings)
		{
			for (const auto& Trigger : Mapping.Triggers)
			{
				const auto* Gate = Cast<UEFInputTriggerBindingChord>(Trigger.Get());
				if (!Gate) continue;
				const uint8 Mask = Bindings->GetAppliedModifiers(Gate->Target);
				if (Mask & 2) Name += TEXT("Ctrl+");
				if (Mask & 4) Name += TEXT("Alt+");
				if (Mask & 1) Name += TEXT("Shift+");
				if (Mask & 8) Name += TEXT("Cmd+");
				break;
			}
		}
		Name += Mapping.Key.GetDisplayName().ToString();
#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 9, 0)
		const bool bIgnored = Input.IsKeyIgnored(Mapping.Key, Mapping.Action.Get());
#else
		const bool bIgnored = Mapping.bShouldBeIgnored;
#endif
		if (bIgnored) Name += TEXT(" (ignored)");
		return Name;
	}
}

struct SEFInputInspector::FRow
{
	FString Columns[4];
	FString Hint;
	bool bHeader = false;
	bool bActive = false;
};

void SEFInputInspector::Construct(const FArguments&)
{
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 7)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SComboButton).OnGetMenuContent(this, &SEFInputInspector::PlayerMenu)
				.ButtonContent()[ SNew(STextBlock).Text_Lambda([this]() { return PlayerLabel; }) ]
			]
			+ SHorizontalBox::Slot().FillWidth(1).Padding(7, 0)
			[
				SNew(SSearchBox).HintText(LOCTEXT("Search", "Context, action, key or trace label…"))
				.OnTextChanged_Lambda([this](const FText& Query) { Search = Query.ToString(); FilterRows(); })
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton).Text_Lambda([this]() { return bPaused ? LOCTEXT("Resume", "Resume") : LOCTEXT("Pause", "Pause"); })
				.ToolTipText(LOCTEXT("PauseTip", "Freeze this snapshot without pausing the game."))
				.OnClicked(this, &SEFInputInspector::TogglePaused)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(10, 2, 10, 8)
		[
			SNew(STextBlock).Text_Lambda([this]() { return Summary; }).AutoWrapText(true)
		]
		+ SVerticalBox::Slot().FillHeight(1)
		[
			SAssignNew(List, SListView<FItem>).ListItemsSource(&VisibleRows).SelectionMode(ESelectionMode::None)
			.OnGenerateRow(this, &SEFInputInspector::MakeRow)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(10, 6)
		[
			SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.Text(LOCTEXT("Tip", "Values and events are per action. Modifier columns show the latest input and output of each Extended stage. Hover a row for its source."))
		]
	];
	UpdateSnapshot();
}

SEFInputInspector::~SEFInputInspector()
{
	Listen(false);
}

void SEFInputInspector::Listen(bool bEnable)
{
#if !UE_BUILD_SHIPPING
	if (bEnable && !SampleHandle.IsValid())
		SampleHandle = EFInputModifiers::OnSample().AddSP(this, &SEFInputInspector::Capture);
	else if (!bEnable && SampleHandle.IsValid())
	{
		EFInputModifiers::OnSample().Remove(SampleHandle);
		SampleHandle.Reset();
	}
#endif
}

void SEFInputInspector::Capture(const ULocalPlayer* Player, const UInputModifier* Modifier,
	const FInputActionValue& Raw, const FInputActionValue& Modified)
{
	if (Player != Selected.Get() || !Modifier) return;
	auto& Sample = Samples.FindOrAdd(Modifier);
	Sample.Raw = Raw;
	Sample.Modified = Modified;
	Sample.ReceivedAt = FPlatformTime::Seconds();
}

void SEFInputInspector::Tick(const FGeometry& Geometry, double CurrentTime, float DeltaTime)
{
	SCompoundWidget::Tick(Geometry, CurrentTime, DeltaTime);
	if (bPaused || CurrentTime < NextUpdate) return;
	NextUpdate = CurrentTime + (Selected.IsValid() ? 0.1 : 0.5);
	UpdateSnapshot();
}

TSharedRef<SWidget> SEFInputInspector::PlayerMenu()
{
	FMenuBuilder Menu(true, nullptr);
	for (const auto& Target : EFInputInspector::Players())
	{
		Menu.AddMenuEntry(Target.Label, FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateSP(this, &SEFInputInspector::ChoosePlayer, Target.Player)));
	}
	return Menu.MakeWidget();
}

void SEFInputInspector::ChoosePlayer(TWeakObjectPtr<ULocalPlayer> NewPlayer)
{
	if (!NewPlayer.IsValid()) return;
	Selected = NewPlayer;
	Samples.Reset();
	bPaused = false;
	UpdateSnapshot();
}

FReply SEFInputInspector::TogglePaused()
{
	bPaused = !bPaused;
	if (bPaused) Listen(false);
	else UpdateSnapshot();
	return FReply::Handled();
}

void SEFInputInspector::UpdateSnapshot()
{
	using namespace EFInputInspector;

	const auto Targets = Players();
	const FTarget* Target = Targets.FindByPredicate([this](const FTarget& T) { return T.Player == Selected; });
	if (!Target && !Targets.IsEmpty()) Target = &Targets[0];
	if (!Target || Target->Player != Selected)
	{
		Samples.Reset();
		Selected = Target ? Target->Player : TWeakObjectPtr<ULocalPlayer>();
	}
	PlayerLabel = Target ? Target->Label : LOCTEXT("NoTarget", "No local player");
	ULocalPlayer* Player = Selected.Get();
	auto* Enhanced = Player ? Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	const UEnhancedPlayerInput* Input = Enhanced ? Enhanced->GetPlayerInput() : nullptr;
	Listen(Input != nullptr);
	if (!Input)
	{
		Summary = Player ? LOCTEXT("NoInput", "This player has no Enhanced Player Input instance.")
			: LOCTEXT("NoPIE", "Start Play In Editor to inspect a local player. Separate processes have their own input state.");
		Snapshot.Reset();
		Samples.Reset();
		FilterRows();
		return;
	}

	auto* Device = Player->GetSubsystem<UEFInputDeviceSubsystem>();
	const auto* Bindings = Player->GetSubsystem<UEFLocalInputBindings>();
	const auto* Settings = Enhanced->GetUserSettings();
	const FString Profile = Settings ? Settings->GetActiveKeyProfileId() : FString();
	const FString DeviceName = Device ? StaticEnum<EEFInputDeviceType>()->GetDisplayNameTextByValue(
		int64(Device->GetCurrentInputDevice())).ToString() : TEXT("—");
	Summary = FText::FromString(FString::Printf(TEXT("Device   %s      ·      Device profile   %s      ·      Key profile   %s%s"),
		*DeviceName, Device ? *Device->GetDeviceProfileKey().ToString() : TEXT("—"), Profile.IsEmpty() ? TEXT("—") : *Profile,
		Bindings && Bindings->IsEditingBindings() ? TEXT("   (unapplied edits hidden)") : TEXT("")));

	// Keep the same item handles while data changes so the virtualized list preserves scroll position.
	int32 Count = 0;
	auto Add = [&](FRow Row)
	{
		if (Count == Snapshot.Num()) Snapshot.Add(MakeShared<FRow>());
		else if (Row.bHeader != Snapshot[Count]->bHeader) Snapshot[Count] = MakeShared<FRow>();
		*Snapshot[Count++] = MoveTemp(Row);
	};
	Add({{TEXT("Mapping context"), TEXT("Priority"), TEXT("Source keys"), TEXT("Package")}, {}, true});
	TArray<FContext> Active;
	if (!Contexts(Input, Enhanced, Active))
		Add({{TEXT("Context list unavailable")}, TEXT("This engine does not expose the expected context data.")});
	else if (Active.IsEmpty()) Add({{TEXT("No applied contexts")}, {}});
	for (const auto& Entry : Active)
	{
		Add({{Entry.Context->GetName(), FString::FromInt(Entry.Priority), FString::FromInt(Entry.Context->GetMappings().Num()),
			Entry.Context->GetOutermost()->GetName()}, Entry.Context->GetPathName()});
	}

	Add({{TEXT("Mapped action"), TEXT("Applied key"), TEXT("Action value"), TEXT("Trigger event")}, {}, true});
	const auto* Applied = Mappings(Input);
	if (!Applied) Add({{TEXT("Mappings unavailable")}, TEXT("This engine does not expose the expected mapping data.")});
	else if (Applied->IsEmpty()) Add({{TEXT("No applied keys")}, {}});

	TMap<const UInputModifier*, FString> Sources;
	TSet<const UInputAction*> Actions;
	if (Applied)
	{
		for (const auto& Mapping : *Applied)
		{
			const UInputAction* Action = Mapping.Action.Get();
			if (!IsValid(Action)) continue;
			const auto* Instance = Input->FindActionInstanceData(Action);
			const auto Event = Instance ? Instance->GetTriggerEvent() : ETriggerEvent::None;
			const FString ActionName = Action->GetName();
			const FString Key = KeyName(Mapping, Bindings, *Input);
			FString Hint = Action->GetPathName();
			if (Mapping.IsPlayerMappable()) Hint += TEXT("\nMapping   ") + Mapping.GetMappingName().ToString();
			if (Instance) Hint += FString::Printf(TEXT("\nElapsed   %.3f s     Triggered   %.3f s"),
				Instance->GetElapsedTime(), Instance->GetTriggeredTime());
			Add({{ActionName, Key, Instance ? Instance->GetValue().ToString() : TEXT("—"),
				StaticEnum<ETriggerEvent>()->GetNameStringByValue(int64(Event))}, MoveTemp(Hint), false, Event != ETriggerEvent::None});
			for (const auto& Modifier : Mapping.Modifiers)
				if (Modifier) Sources.Add(Modifier.Get(), ActionName + TEXT("  /  ") + Key);
			if (Instance && !Actions.Contains(Action))
			{
				Actions.Add(Action);
				for (const auto& Modifier : Instance->GetModifiers())
					if (Modifier) Sources.Add(Modifier.Get(), ActionName);
			}
		}
	}

	Add({{TEXT("Trace label / modifier"), TEXT("Action / key"), TEXT("Raw"), TEXT("Modified")}, {}, true});
	const double Now = FPlatformTime::Seconds();
	for (auto It = Samples.CreateIterator(); It; ++It)
	{
		const auto* Modifier = Cast<UEFInputModifierBase>(It.Key().Get());
		auto& Sample = It.Value();
		const double Age = Now - Sample.ReceivedAt;
		const FString* Source = Modifier ? Sources.Find(Modifier) : nullptr;
		if (!Modifier || (!Source && Age > 2.0))
		{
			It.RemoveCurrent();
			continue;
		}
		const FString Stage = Modifier->GetClass()->GetDisplayNameText().ToString();
		const FString Label = Modifier->TraceLabel.IsNone() ? Stage : Modifier->TraceLabel.ToString();
		Add({{Label, Source ? *Source : Modifier->GetName(), Sample.Raw.ToString(), Sample.Modified.ToString()},
			FString::Printf(TEXT("%s   ·   %.2f s ago\n%s"), *Stage, Age, *Modifier->GetPathName()),
			false, Age < .3 && (Sample.Raw.IsNonZero(UE_SMALL_NUMBER) || Sample.Modified.IsNonZero(UE_SMALL_NUMBER))});
	}
	if (Samples.IsEmpty()) Add({{TEXT("No samples yet")}, TEXT("Use an action with an Extended Input modifier.")});
	Snapshot.SetNum(Count, EAllowShrinking::No);
	FilterRows();
}

void SEFInputInspector::FilterRows()
{
	TArray<FItem> Filtered;
	for (const auto& Row : Snapshot)
	{
		if (!Search.IsEmpty() && !Row->bHeader && !Row->Hint.Contains(Search) &&
			!Row->Columns[0].Contains(Search) && !Row->Columns[1].Contains(Search) &&
			!Row->Columns[2].Contains(Search) && !Row->Columns[3].Contains(Search)) continue;
		Filtered.Add(Row);
	}
	if (VisibleRows != Filtered)
	{
		VisibleRows = MoveTemp(Filtered);
		if (List) List->RequestListRefresh();
	}
}

TSharedRef<ITableRow> SEFInputInspector::MakeRow(FItem Row, const TSharedRef<STableViewBase>& Owner)
{
	auto Cells = SNew(SHorizontalBox);
	for (int32 Index = 0; Index < 4; ++Index)
	{
		Cells->AddSlot().FillWidth(Index < 2 ? .28f : .22f).Padding(7, 4)
		[
			SNew(STextBlock)
			.Font(FAppStyle::GetFontStyle(Row->bHeader ? "SmallFontBold" : "NormalFont"))
			.Text_Lambda([Row, Index]() { return FText::FromString(Row->Columns[Index]); })
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			.ColorAndOpacity_Lambda([Row]()
			{
				if (Row->bHeader) return FSlateColor(FLinearColor(.35f, .68f, 1.f));
				return Row->bActive ? FSlateColor(FLinearColor(.32f, .87f, .59f)) : FSlateColor::UseForeground();
			})
		];
	}
	return SNew(STableRow<FItem>, Owner)
		.ToolTipText_Lambda([Row]() { return FText::FromString(Row->Hint); })
		[Cells];
}

#undef LOCTEXT_NAMESPACE

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFInputInspectorReflectionTest, "UnrealExtendedFramework.Input.InspectorReflection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFInputInspectorReflectionTest::RunTest(const FString&)
{
	TestNotNull(TEXT("Engine exposes a mapping-context keyed map"), EFInputInspector::ContextMap());
	TestNotNull(TEXT("Engine exposes the runtime key mappings"),
		EFInputInspector::Mappings(GetDefault<UEnhancedPlayerInput>()));
	return true;
}
#endif
