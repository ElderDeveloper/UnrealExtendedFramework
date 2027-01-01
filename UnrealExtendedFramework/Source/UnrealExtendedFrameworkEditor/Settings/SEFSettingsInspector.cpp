// Copyright Moon Punch Games. All Rights Reserved.

#include "Settings/SEFSettingsInspector.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "ModularSettings/Components/EFPlayerSettingsComponent.h"
#include "ModularSettings/Components/EFWorldSettingsComponent.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/Rendering/EFRenderSettings.h"
#include "ModularSettings/Settings/InputBinding/EFLocalInputBindings.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "EFSettingsInspector"

namespace EFSettingsInspector
{
	struct FTarget
	{
		TWeakObjectPtr<UGameInstance> Game;
		TWeakObjectPtr<ULocalPlayer> Player;
		FText Title;
	};

	static TArray<FTarget> Targets()
	{
		TArray<FTarget> Result;
		if (!GEngine) return Result;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (Context.WorldType != EWorldType::PIE || !IsValid(World) || World->bIsTearingDown) continue;
			UGameInstance* Game = World->GetGameInstance();
			if (!IsValid(Game) || Game->GetWorld() != World) continue;
			const TCHAR* Role = World->GetNetMode() == NM_Client ? TEXT("Client") :
				World->GetNetMode() == NM_ListenServer ? TEXT("Host") :
				World->GetNetMode() == NM_DedicatedServer ? TEXT("Server") : TEXT("Standalone");
			const FString Prefix = FString::Printf(TEXT("PIE %d   ·   %s"), Context.PIEInstance, Role);
			const auto& Players = Game->GetLocalPlayers();
			if (Players.IsEmpty()) Result.Add({ Game, nullptr, FText::FromString(Prefix) });
			for (int32 I = 0; I < Players.Num(); ++I)
			{
				ULocalPlayer* Player = Players[I];
				if (IsValid(Player)) Result.Add({ Game, Player, FText::FromString(Prefix + FString::Printf(TEXT("   ·   P%d"), I + 1)) });
			}
		}
		return Result;
	}

	static const TCHAR* WriteState(EEFSettingsSaveStatus Status)
	{
		switch (Status)
		{
		case EEFSettingsSaveStatus::Queued: return TEXT("Queued");
		case EEFSettingsSaveStatus::Saving: return TEXT("Saving");
		case EEFSettingsSaveStatus::Saved: return TEXT("Saved");
		case EEFSettingsSaveStatus::Failed: return TEXT("Failed");
		default: return TEXT("Idle");
		}
	}

	struct FRecord
	{
		FString Tag, Scope, Default, Applied, Pending, Saved, Access, Detail;
		bool bPending = false;

		bool Matches(const TArray<FString>& Terms, bool bOnlyPending) const
		{
			if (bOnlyPending && !bPending) return false;
			for (const FString& Term : Terms)
			{
				if (!Tag.Contains(Term) && !Scope.Contains(Term) && !Detail.Contains(Term) &&
					!Access.Contains(Term) && !Applied.Contains(Term) && !Pending.Contains(Term) &&
					!Default.Contains(Term) && !Saved.Contains(Term)) return false;
			}
			return true;
		}
		bool SameRow(const FRecord& Other) const { return Scope == Other.Scope && Tag == Other.Tag; }
		bool SameValues(const FRecord& Other) const
		{
			return SameRow(Other) && Default == Other.Default && Applied == Other.Applied && Pending == Other.Pending &&
				Saved == Other.Saved && Access == Other.Access && Detail == Other.Detail && bPending == Other.bPending;
		}
	};

	static FItem Describe(const UEFModularSettingsBase& Row, const TCHAR* Scope, const FString& Asset, bool bCanEdit,
		const UEFModularSettingsSubsystem* Local, const UEFPlayerSettingsComponent* Player)
	{
		FItem Item = MakeShared<FRecord>();
		const auto Tag = Row.SettingTag;
		Item->Scope = Scope;
		Item->Tag = Tag.ToString();
		Item->Default = Row.GetDefaultValueAsString();
		// Only a local draft is kept in the row itself. Player and world drafts live on their components.
		Item->Applied = Local && Row.HasUnappliedChange() ? Row.GetSavedValueAsString() : Row.GetValueAsString();
		const FString Shown = Row.GetShownValue();
		Item->bPending = !Row.AreValuesEqual(Item->Applied, Shown);
		if (Item->bPending) Item->Pending = Shown;
		Item->Access = !Row.IsVisibleOnThisDevice() ? TEXT("Hidden") :
			!Row.IsEditableOnThisDevice() ? TEXT("Locked") : bCanEdit ? TEXT("Editable") : TEXT("Read only");

		Item->Detail = FString::Printf(TEXT("%s     ·     %s     ·     %s\nSource    %s\n"),
			*Row.DisplayName.ToString(), *Row.ConfigCategory.ToString(), *Row.GetClass()->GetName(),
			Asset.IsEmpty() ? TEXT("Runtime") : *Asset);
		if (Local)
		{
			if (!Row.IsPersisted()) Item->Saved = TEXT("Transient");
			else if (!Local->GetPersistedValue(Tag, Item->Saved)) Item->Saved = TEXT("Default");
			const auto& Rules = Local->GetDeviceRules();
			const FString* Source = Rules.RuleSources.Find(Tag.GetTagName());
			Item->Detail += FString::Printf(TEXT("Device rule    %s    ·    Authored default    %s    ·    Storage    %s"),
				Source ? **Source : TEXT("None"), *Row.GetAuthoredDefaultValue(),
				!Row.IsPersisted() ? TEXT("Transient") : Local->IsDeviceScoped(&Row) ? *Local->GetDeviceFamily() : TEXT("User"));
			const auto* Rule = Rules.FindRule(Tag);
			if (!Row.IsEditableOnThisDevice())
				Item->Detail += Rule && Rule->Availability != EEFSettingAvailability::Visible ?
					TEXT("    ·    Restricted by profile") : TEXT("    ·    Unsupported on this device");
			const int64 Serial = Local->GetLastChangeSerial(Tag);
			if (Serial) Item->Detail += FString::Printf(TEXT("    ·    Last change #%lld"), static_cast<long long>(Serial));
			FString Held;
			if (Local->GetHeldValue(Tag, Held)) Item->Detail += TEXT("\nHeld preference    ") + Held;
		}
		else if (Player)
		{
			if (!Player->GetPersistedValue(Tag, Item->Saved)) Item->Saved = TEXT("—");
			Item->Detail += bCanEdit ? TEXT("Player settings") : TEXT("Only the owner or server can edit.");
		}
		else
		{
			Item->Saved = TEXT("Transient");
			Item->Detail += bCanEdit ? TEXT("World settings") : TEXT("Only the server can edit world settings.");
		}
		if (const auto* Number = Cast<UEFModularSettingsFloat>(&Row))
			Item->Detail += FString::Printf(TEXT("    ·    Range    %g – %g"), Number->Min, Number->Max);
		if (const auto* Choices = Cast<UEFModularSettingsMultiSelect>(&Row))
		{
			Item->Detail += FString::Printf(TEXT("    ·    Offered    %d / %d"), Choices->GetOfferedIndices().Num(), Choices->Values.Num());
			if (!Choices->GetLockedOptions().IsEmpty())
				Item->Detail += TEXT("\nLocked options    ") + FString::Join(Choices->GetLockedOptions(), TEXT(", "));
		}
		return Item;
	}

	class SSettingsRow final : public SMultiColumnTableRow<FItem>
	{
	public:
		SLATE_BEGIN_ARGS(SSettingsRow) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const TSharedRef<STableViewBase>& Owner, FItem Item)
		{
			Record = MoveTemp(Item);
			SMultiColumnTableRow<FItem>::Construct(FSuperRowType::FArguments().Padding(3.f), Owner);
		}

		virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& Column) override
		{
			const FString& Value = Column == TEXT("Tag") ? Record->Tag : Column == TEXT("Scope") ? Record->Scope :
				Column == TEXT("Default") ? Record->Default : Column == TEXT("Applied") ? Record->Applied :
				Column == TEXT("Pending") ? Record->Pending : Column == TEXT("Saved") ? Record->Saved : Record->Access;
			const bool bHighlight = Record->bPending && (Column == TEXT("Pending") || Column == TEXT("Tag"));
			const FText Text = FText::FromString(Value.IsEmpty() ? FString(TEXT("—")) : Value);
			return SNew(STextBlock).Text(Text).ToolTipText(Text)
				.ColorAndOpacity(bHighlight ? FSlateColor(FLinearColor(1.f, .69f, .25f)) : FSlateColor::UseForeground())
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis);
		}
	private:
		FItem Record;
	};

	static TSharedRef<SWidget> OpenInspector(const FText& Label, FName Tab)
	{
		return SNew(SButton).Text(Label).OnClicked_Lambda([Tab]()
		{
			FGlobalTabmanager::Get()->TryInvokeTab(FTabId(Tab));
			return FReply::Handled();
		});
	}
}

void SEFSettingsInspector::Construct(const FArguments&)
{
	using namespace EFSettingsInspector;
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 8, 8, 4)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SComboButton).OnGetMenuContent(this, &SEFSettingsInspector::TargetMenu)
				.ButtonContent()[ SAssignNew(GameLabel, STextBlock) ]
			]
			+ SHorizontalBox::Slot().FillWidth(1).Padding(8, 0).VAlign(VAlign_Center)
			[
				SNew(SSearchBox).HintText(LOCTEXT("Search", "Filter by tag, scope, asset, rule or value"))
				.OnTextChanged_Lambda([this](const FText& Text){ Search = Text.ToString(); Filter(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SCheckBox).OnCheckStateChanged_Lambda([this](ECheckBoxState State)
				{
					bPendingOnly = State == ECheckBoxState::Checked;
					Filter();
				})
				[ SNew(STextBlock).Text(LOCTEXT("PendingOnly", "Pending only")) ]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(10, 4)
		[ SAssignNew(Profile, STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground()) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(10, 2)
		[ SAssignNew(Preview, STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(1.f, .69f, .25f)) ]
		+ SVerticalBox::Slot().FillHeight(1).Padding(6)
		[
			SNew(SSplitter).Orientation(Orient_Vertical)
			+ SSplitter::Slot().Value(.75f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SAssignNew(List, SListView<FItem>).ListItemsSource(&VisibleRows).SelectionMode(ESelectionMode::Single)
					.OnGenerateRow(this, &SEFSettingsInspector::MakeRow).OnSelectionChanged(this, &SEFSettingsInspector::SelectRow)
					.HeaderRow
					(
						SNew(SHeaderRow)
						+ SHeaderRow::Column("Tag").DefaultLabel(LOCTEXT("Tag", "Setting")).FillWidth(3.f)
						+ SHeaderRow::Column("Scope").DefaultLabel(LOCTEXT("Scope", "Scope")).FillWidth(.8f)
						+ SHeaderRow::Column("Default").DefaultLabel(LOCTEXT("Default", "Default")).FillWidth(1.f)
						+ SHeaderRow::Column("Applied").DefaultLabel(LOCTEXT("Applied", "Applied")).FillWidth(1.f)
						+ SHeaderRow::Column("Pending").DefaultLabel(LOCTEXT("Pending", "Pending")).FillWidth(1.f)
						+ SHeaderRow::Column("Saved").DefaultLabel(LOCTEXT("Saved", "Saved")).FillWidth(1.f)
						+ SHeaderRow::Column("Access").DefaultLabel(LOCTEXT("Access", "Access")).FillWidth(1.f)
					)
				]
				+ SOverlay::Slot().VAlign(VAlign_Center).HAlign(HAlign_Center)
				[ SAssignNew(Empty, STextBlock).AutoWrapText(true) ]
			]
			+ SSplitter::Slot().Value(.25f)
			[
				SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder")).Padding(10.f)
				[ SNew(SScrollBox) + SScrollBox::Slot()[ SAssignNew(Details, STextBlock).AutoWrapText(true) ] ]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 2, 8, 8)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[ SAssignNew(Count, STextBlock) ]
			+ SHorizontalBox::Slot().AutoWidth()[ OpenInspector(LOCTEXT("Input", "Input"), TEXT("EF.InputInspector")) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)[ OpenInspector(LOCTEXT("Audio", "Audio"), TEXT("EF.AudioInspector")) ]
			+ SHorizontalBox::Slot().AutoWidth()[ OpenInspector(LOCTEXT("Render", "Render"), TEXT("EF.RenderInspector")) ]
		]
	];
	Refresh();
}

TSharedRef<SWidget> SEFSettingsInspector::TargetMenu()
{
	FMenuBuilder Menu(true, nullptr);
	for (const auto& Target : EFSettingsInspector::Targets())
		Menu.AddMenuEntry(Target.Title, FText(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateSP(this, &SEFSettingsInspector::SelectTarget, Target.Game, Target.Player)));
	return Menu.MakeWidget();
}

void SEFSettingsInspector::SelectTarget(TWeakObjectPtr<UGameInstance> Game, TWeakObjectPtr<ULocalPlayer> Player)
{
	SelectedGame = Game;
	SelectedPlayer = Player;
	List->ClearSelection();
	Refresh();
}

void SEFSettingsInspector::Tick(const FGeometry& Geometry, double CurrentTime, float DeltaTime)
{
	SCompoundWidget::Tick(Geometry, CurrentTime, DeltaTime);
	if (CurrentTime < NextUpdate) return;
	NextUpdate = CurrentTime + 0.5;
	Refresh();
}

void SEFSettingsInspector::Refresh()
{
	using namespace EFSettingsInspector;
	const auto Games = Targets();
	auto* Target = Games.FindByPredicate([this](const FTarget& Candidate)
	{
		return Candidate.Game == SelectedGame && Candidate.Player == SelectedPlayer;
	});
	if (!Target && (!SelectedGame.IsValid() || !SelectedPlayer.IsValid()))
	{
		Target = Games.FindByPredicate([this](const FTarget& Candidate)
		{
			return !SelectedGame.IsValid() || Candidate.Game == SelectedGame;
		});
	}
	UGameInstance* Game = Target ? Target->Game.Get() : nullptr;
	UWorld* World = Game ? Game->GetWorld() : nullptr;
	const auto* Local = Game ? Game->GetSubsystem<UEFModularSettingsSubsystem>() : nullptr;
	Preview->SetVisibility(EVisibility::Collapsed);
	if (!World || !Local)
	{
		Snapshot.Reset();
		GameLabel->SetText(LOCTEXT("Select", "Select PIE instance"));
		Profile->SetText(LOCTEXT("Start", "Start Play in Editor or select an active instance to inspect settings."));
		Filter();
		return;
	}
	SelectedGame = Game;
	SelectedPlayer = Target->Player;
	GameLabel->SetText(Target->Title);
	ULocalPlayer* User = SelectedPlayer.Get();
	const auto* Controller = User ? User->GetPlayerController(World) : nullptr;
	const auto* State = Controller ? Controller->GetPlayerState<APlayerState>() : nullptr;
	const auto* Player = State ? State->FindComponentByClass<UEFPlayerSettingsComponent>() : nullptr;
	const auto* Shared = World->GetGameState() ? World->GetGameState()->FindComponentByClass<UEFWorldSettingsComponent>() : nullptr;
	const auto* Bindings = User ? User->GetSubsystem<UEFLocalInputBindings>() : nullptr;
	const FEFResolvedDeviceRules& Rules = Local->GetDeviceRules();

	FString Header = FString::Printf(TEXT("Profile    %s    /    %s       Local save    %s       Player save    %s"),
		*Rules.ActiveProfile, *Rules.DeviceFamily, WriteState(Local->GetSaveStatus()),
		Player ? WriteState(Player->GetPlayerSaveStatus()) : TEXT("—"));
	if (!Rules.HardwareSections.IsEmpty()) Header += TEXT("       Hardware    ") + FString::Join(Rules.HardwareSections, TEXT(", "));
	if (Bindings && Bindings->HasBindingSaveFailure()) Header += TEXT("       Shortcut save failed");
	if (!Rules.Warnings.IsEmpty()) Header += TEXT("\n") + FString::Join(Rules.Warnings, TEXT("    ·    "));
	Profile->SetText(FText::FromString(Header));
	if (Game->GetGameViewportClient())
	{
		const auto Status = UEFRenderSettingsLibrary::GetRenderStatus(World);
		if (Status.bPreviewActive)
		{
			Preview->SetText(FText::Format(LOCTEXT("Preview", "Display preview    ·    {0} s left    ·    Confirm or cancel in the game."),
				FText::AsNumber(FMath::Max(0, FMath::CeilToInt(Status.PreviewSecondsRemaining)))));
			Preview->SetVisibility(EVisibility::Visible);
		}
	}

	TArray<FItem> Next;
	for (const auto* Row : Local->GetSettingsInApplyOrder())
		if (IsValid(Row)) Next.Add(Describe(*Row, TEXT("Local"), Local->GetSourceAsset(Row->SettingTag), true, Local, nullptr));
	if (Player)
		for (const auto* Row : Player->GetAllSettings())
			if (IsValid(Row)) Next.Add(Describe(*Row, TEXT("Player"), Player->GetSourceAsset(Row->SettingTag), Player->CanEditSettings(), nullptr, Player));
	if (Shared)
		for (const auto* Row : Shared->GetAllSettings())
			if (IsValid(Row)) Next.Add(Describe(*Row, TEXT("World"), Shared->GetSourceAsset(Row->SettingTag), Shared->CanEditSettings(), nullptr, nullptr));
	if (Bindings)
	{
		for (const auto& Change : Bindings->GetBindingChanges())
		{
			auto Item = MakeShared<FRecord>();
			Item->Scope = TEXT("Binding");
			Item->Tag = FString::Printf(TEXT("%s  ·  %d  ·  %s"), *Change.Target.MappingName.ToString(),
				static_cast<int32>(Change.Target.Slot), *Change.Target.HardwareDeviceId.ToString());
			Item->Applied = Change.Original.Key.IsValid() ? Change.Original.GetInputText().ToString() : TEXT("Unbound");
			Item->Pending = Change.Draft.Key.IsValid() ? Change.Draft.GetInputText().ToString() : TEXT("Unbound");
			Item->bPending = true;
			Item->Access = TEXT("Draft");
			Item->Detail = TEXT("Enhanced Input    ·    Original mapping at start of edit    ·    Profile    ") + Change.Target.ProfileId;
			Next.Add(Item);
		}
	}
	Next.Sort([](const FItem& A, const FItem& B)
	{
		return A->Tag == B->Tag ? A->Scope < B->Scope : A->Tag < B->Tag;
	});
	// Preserve row identity for Slate selection, keyboard focus and scroll position.
	bool bChanged = Next.Num() != Snapshot.Num();
	for (int32 I = 0; I < Next.Num(); ++I)
	{
		if (Snapshot.IsValidIndex(I) && Snapshot[I]->SameValues(*Next[I])) Next[I] = Snapshot[I];
		else bChanged = true;
	}
	if (bChanged || Next.IsEmpty())
	{
		Snapshot = MoveTemp(Next);
		Filter();
	}
}

void SEFSettingsInspector::Filter()
{
	if (!List || !Details || !Count || !Empty) return;
	const TArray<FItem> Selection = List->GetSelectedItems();
	FItem Keep;
	VisibleRows.Reset();
	TArray<FString> Terms;
	Search.ParseIntoArrayWS(Terms);
	int32 Pending = 0;
	for (const FItem& Item : Snapshot)
	{
		if (Item->bPending) ++Pending;
		if (!Item->Matches(Terms, bPendingOnly)) continue;
		VisibleRows.Add(Item);
		if (!Selection.IsEmpty() && Item->SameRow(*Selection[0])) Keep = Item;
	}
	List->RequestListRefresh();
	if (Keep) List->SetSelection(Keep, ESelectInfo::Direct);
	else List->ClearSelection();
	SelectRow(Keep, ESelectInfo::Direct);
	Count->SetText(FText::Format(LOCTEXT("Count", "{0} of {1} settings    ·    {2} pending"),
		FText::AsNumber(VisibleRows.Num()), FText::AsNumber(Snapshot.Num()), FText::AsNumber(Pending)));
	Empty->SetVisibility(VisibleRows.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
	Empty->SetText(Snapshot.IsEmpty() ? LOCTEXT("Empty", "Waiting for registered settings") : LOCTEXT("NoMatch", "No matching settings"));
}

void SEFSettingsInspector::SelectRow(FItem Row, ESelectInfo::Type)
{
	Details->SetText(Row ? FText::FromString(Row->Tag + TEXT("    ·    ") + Row->Scope + TEXT("\n") + Row->Detail) :
		LOCTEXT("Hint", "Select a setting to see its source, device rule, storage and available options.\nApplied shows the committed value. Saved shows the last known write or the default for an omitted local value."));
}

TSharedRef<ITableRow> SEFSettingsInspector::MakeRow(FItem Row, const TSharedRef<STableViewBase>& Owner)
{
	return SNew(EFSettingsInspector::SSettingsRow, Owner, Row);
}

#undef LOCTEXT_NAMESPACE

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsInspectorTest, "UnrealExtendedFramework.ModularSettings.Inspector",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFSettingsInspectorTest::RunTest(const FString&)
{
	using namespace EFSettingsInspector;
	FRecord Record;
	Record.Tag = TEXT("Settings.Audio.Dialogue");
	Record.Scope = TEXT("Player");
	Record.Detail = TEXT("/Game/Audio/DialogueSettings");
	TestTrue(TEXT("Search combines terms across columns"), Record.Matches({ TEXT("player"), TEXT("DialogueSettings") }, false));
	TestFalse(TEXT("No match in another scope"), Record.Matches({ TEXT("world") }, false));
	TestFalse(TEXT("Unchanged setting hidden by pending filter"), Record.Matches({}, true));
	const FRecord Original = Record;
	Record.Pending = TEXT("0.5");
	Record.bPending = true;
	TestTrue(TEXT("A draft can be found by its value"), Record.Matches({ TEXT("0.5") }, true));
	TestTrue(TEXT("Changes keep selection but refresh the cells"), Record.SameRow(Original) && !Record.SameValues(Original));
	Record.Scope = TEXT("World");
	TestFalse(TEXT("Same tag in a different scope has separate identity"), Record.SameRow(Original));
	const auto* Local = GetDefault<UEFModularSettingsSubsystem>();
	auto* Slider = NewObject<UEFModularSettingsFloat>();
	Slider->Value = 0.25f;
	Slider->SaveCurrentValue();
	Slider->SetValue(0.5f);
	const auto Item = Describe(*Slider, TEXT("Local"), TEXT("/Game/Settings"), true, Local, nullptr);
	TestTrue(TEXT("Pending column is distinct from the applied value"), Item->bPending &&
		Item->Applied == Slider->GetSavedValueAsString() && Item->Pending == Slider->GetValueAsString());
	TestTrue(TEXT("Inspecting a draft leaves it pending"), Slider->HasUnappliedChange());
	TestTrue(TEXT("Failure is distinct from idle"), FCString::Strcmp(WriteState(EEFSettingsSaveStatus::Failed), WriteState(EEFSettingsSaveStatus::Idle)) != 0);
	return true;
}
#endif
