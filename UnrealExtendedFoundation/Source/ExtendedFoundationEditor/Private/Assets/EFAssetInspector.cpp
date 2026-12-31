// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetInspector.h"

#if !UE_BUILD_SHIPPING
#include "DesktopPlatformModule.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IDesktopPlatform.h"
#include "Json/EFJsonTypes.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Styling/AppStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Textures/SlateIcon.h"
#include "UObject/SoftObjectPath.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "EFAssetInspector"

namespace EFAssetInspector
{
	const FName TabId(TEXT("ExtendedAssetInspector"));
	static TWeakPtr<class SInspector> ActiveInspector;
	static bool bRegistered = false;
	using FItem = TSharedPtr<const FEFAssetRowInfo>;

	static FSlateColor Tint(const FString& Code)
	{
		if (Code == TEXT("Success") || Code == TEXT("Ready")) return FLinearColor(.24f, .82f, .51f);
		if (Code == TEXT("Cancelled") || Code == TEXT("TimedOut")) return FLinearColor(1.f, .67f, .23f);
		if (Code == TEXT("TypeMismatch") || Code == TEXT("NotFound") || Code == TEXT("InvalidArgument") ||
			Code == TEXT("NotAvailable") || Code == TEXT("Failed")) return FLinearColor(1.f, .36f, .28f);
		return FSlateColor::UseForeground();
	}

	static bool IsContentPath(const FString& Path)
	{
		return Path.Len() < NAME_SIZE && Path.Contains(TEXT(".")) && !Path.Contains(TEXT(":")) &&
			!Path.StartsWith(TEXT("/Script/")) && FPackageName::IsValidObjectPath(Path);
	}

	class SEventRow final : public SMultiColumnTableRow<FRow>
	{
	public:
		SLATE_BEGIN_ARGS(SEventRow) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const TSharedRef<STableViewBase>& Table, FRow InEvent)
		{
			Event = MoveTemp(InEvent);
			SMultiColumnTableRow<FRow>::Construct(FSuperRowType::FArguments().Padding(FMargin(4, 5)), Table);
		}

		virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& Column) override
		{
			const auto& E = *Event;
			FString Value;
			if (Column == TEXT("Time")) Value = E.Time.Mid(11, 12);
			else if (Column == TEXT("Id")) Value = E.RequestId ? LexToString(E.RequestId) : TEXT("—");
			else if (Column == TEXT("Owner")) Value = E.Owner.IsEmpty() ? TEXT("Unknown") : E.Owner;
			else if (Column == TEXT("Group")) Value = E.Group.IsEmpty() && !E.Items.IsEmpty() ? E.Items[0].Path : E.Group;
			else if (Column == TEXT("State")) Value = E.Stage == TEXT("Completed") || E.Stage == TEXT("Sync") || E.Stage == TEXT("Pending") ? E.Code : E.Stage;
			else if (Column == TEXT("Paths")) Value = LexToString(E.TotalItems);
			else if (Column == TEXT("Duration")) Value = FString::Printf(TEXT("%.2f ms"), E.DurationMs);
			else if (Column == TEXT("World")) Value = E.Session.IsValid() ? E.World : TEXT("Process");
			const auto Text = FText::FromString(Value);
			return SNew(STextBlock).Text(Text).ToolTipText(Text).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.ColorAndOpacity(Column == TEXT("State") ? Tint(E.Code) : FSlateColor::UseForeground());
		}

	private:
		FRow Event;
	};

	class SInspector final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SInspector) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, FAuditPage MakePage)
		{
			Audit = MakePage;
			ChildSlot
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(8, 6)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[ Tab(EPage::Requests, LOCTEXT("Requests", "Requests")) ]
					+ SHorizontalBox::Slot().AutoWidth()[ Tab(EPage::Leases, LOCTEXT("Leases", "Live leases")) ]
					+ SHorizontalBox::Slot().AutoWidth()[ Tab(EPage::Sync, LOCTEXT("Sync", "Sync loads")) ]
					+ SHorizontalBox::Slot().AutoWidth()[ Tab(EPage::Dependencies, LOCTEXT("Dependencies", "Packages & dependencies")) ]
					+ SHorizontalBox::Slot().FillWidth(1).Padding(10, 0).VAlign(VAlign_Center)
					[ SNew(STextBlock).Text(this, &SInspector::Summary).ToolTipText(this, &SInspector::Summary) ]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).OnClicked(this, &SInspector::Toggle)
						.Text_Lambda([this]{ return Handle.IsValid() ? LOCTEXT("Pause", "Pause") : LOCTEXT("Resume", "Resume"); })
						.ToolTipText(LOCTEXT("PauseTip", "Stop collecting events and freeze the live snapshot. Events during the pause are skipped."))
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)
					[
						SNew(SButton).Text(LOCTEXT("Clear", "Clear")).OnClicked_Lambda([this]
						{
							History.Clear();
							bGap = false;
							Selected.Reset();
							Session.Reset();
							Refresh();
							return FReply::Handled();
						}).ToolTipText(LOCTEXT("ClearTip", "Clear captured history. Active requests and leases stay in the live snapshot."))
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text(LOCTEXT("Export", "Export trace…")).OnClicked(this, &SInspector::Export)
						.ToolTipText(LOCTEXT("ExportTip", "Write all captured events and the latest live snapshot to a local JSON file, including filtered rows."))
					]
				]
				+ SVerticalBox::Slot().FillHeight(1)
				[
					SNew(SVerticalBox).Visibility_Lambda([this]{ return Page == EPage::Dependencies ? EVisibility::Collapsed : EVisibility::Visible; })
					+ SVerticalBox::Slot().AutoHeight().Padding(8, 0, 8, 6)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1)
						[
							SAssignNew(Search, SSearchBox).HintText(LOCTEXT("Search", "Filter by path, class, group, owner, world, status, request or playtest…"))
							.OnTextChanged_Lambda([this](const FText& Text){ Query = Text.ToString(); Refresh(); })
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(5, 0, 0, 0)
						[
							SNew(SComboButton).OnGetMenuContent(this, &SInspector::SessionMenu)
							.Visibility_Lambda([this]{ return Page == EPage::Sync ? EVisibility::Collapsed : EVisibility::Visible; })
							.ButtonContent()[ SNew(STextBlock).Text_Lambda([this]
							{
								return Session.IsSet() ? SessionLabel : LOCTEXT("All", "All sessions");
							}) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
						[
							SNew(SButton).Text(LOCTEXT("Reset", "Reset filters")).OnClicked_Lambda([this]
							{
								Session.Reset();
								Search->SetText(FText::GetEmpty());
								Query.Reset();
								Refresh();
								return FReply::Handled();
							})
						]
					]
					+ SVerticalBox::Slot().FillHeight(1)
					[
						SNew(SSplitter).Orientation(Orient_Vertical)
						+ SSplitter::Slot().Value(.55f)
						[
							SAssignNew(Feed, SListView<FRow>).ListItemsSource(&Rows).SelectionMode(ESelectionMode::Single)
							.OnGenerateRow_Lambda([](FRow Row, const TSharedRef<STableViewBase>& Table) -> TSharedRef<ITableRow>
							{
								return SNew(SEventRow, Table, Row);
							})
							.OnSelectionChanged(this, &SInspector::Select)
							.HeaderRow
							(
								SNew(SHeaderRow)
								+ SHeaderRow::Column("Time").DefaultLabel(LOCTEXT("Utc", "UTC")).ManualWidth(100)
								+ SHeaderRow::Column("Id").DefaultLabel(LOCTEXT("ID", "ID")).ManualWidth(50)
								+ SHeaderRow::Column("Owner").DefaultLabel(LOCTEXT("Owner", "Owner")).FillWidth(.3f)
								+ SHeaderRow::Column("Group").DefaultLabel(LOCTEXT("Group", "Group / path")).FillWidth(.45f)
								+ SHeaderRow::Column("World").DefaultLabel(LOCTEXT("World", "World")).FillWidth(.25f)
								+ SHeaderRow::Column("State").DefaultLabel(LOCTEXT("State", "State")).ManualWidth(116)
								+ SHeaderRow::Column("Paths").DefaultLabel(LOCTEXT("Paths", "Items")).ManualWidth(54)
								+ SHeaderRow::Column("Duration").DefaultLabel(LOCTEXT("Duration", "Duration")).ManualWidth(90)
							)
						]
						+ SSplitter::Slot().Value(.45f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight().Padding(10, 6)
							[ SNew(STextBlock).Text(this, &SInspector::Details).AutoWrapText(true) ]
							+ SVerticalBox::Slot().FillHeight(1)
							[
								SAssignNew(Items, SListView<FItem>).ListItemsSource(&DetailsRows)
								.SelectionMode(ESelectionMode::None).OnGenerateRow(this, &SInspector::Item)
							]
						]
					]
				]
				+ SVerticalBox::Slot().FillHeight(1)
				[
					SAssignNew(Dependencies, SBox).Visibility_Lambda([this]{ return Page == EPage::Dependencies ? EVisibility::Visible : EVisibility::Collapsed; })
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(10, 5)
				[ SNew(STextBlock).Text(this, &SInspector::Status).AutoWrapText(true) ]
			];
			Listen();
		}

		~SInspector() override { Stop(); }
		void Inspect(const FEFAssetInspectorSelection& Selection)
		{
			Page = EPage::Dependencies;
			Notice = FText::GetEmpty();
			Dependencies->SetContent(Audit(FString(), &Selection, FocusAudit));
			bPageBuilt = true;
		}

		void OnClosed(TSharedRef<SDockTab>) { Stop(); }

	private:
		FAuditPage Audit = nullptr;
		TFunction<bool(const FString&)> FocusAudit;
		bool bPageBuilt = false, bQueued = false, bDirty = false, bGap = false;
		double NextSnapshot = 0;
		EPage Page = EPage::Requests;
		FHistory History;
		FDelegateHandle Handle;
		FText Notice, SessionLabel;
		TOptional<FGuid> Session;
		FString Query;
		TArray<FRow> Rows;
		TArray<FItem> DetailsRows;
		FRow Selected;
		TSharedPtr<SBox> Dependencies;
		TSharedPtr<SSearchBox> Search;
		TSharedPtr<SListView<FRow>> Feed;
		TSharedPtr<SListView<FItem>> Items;

		void Listen()
		{
			Handle = EFAssets::OnAssetEvent().AddSP(this, &SInspector::Receive);
			History.UpdateLive(EFAssets::GetLiveAssets());
			Refresh();
			if (History.HasLive()) Schedule();
		}

		void Stop()
		{
			if (Handle.IsValid()) EFAssets::OnAssetEvent().Remove(Handle);
			Handle.Reset();
		}

		FReply Toggle()
		{
			Notice = FText::GetEmpty();
			if (Handle.IsValid()) Stop();
			else
			{
				bGap = History.Num() > 0;
				Listen();
			}
			return FReply::Handled();
		}

		void Receive(const UGameInstance*, const FEFAssetLoadEvent& Event)
		{
			// Observers only copy values. Query the service after its mutation has finished.
			History.Append(Event);
			bDirty = true;
			Schedule();
		}

		void Schedule()
		{
			if (bQueued) return;
			bQueued = true;
			RegisterActiveTimer(.2f, FWidgetActiveTimerDelegate::CreateSP(this, &SInspector::Sample));
		}

		EActiveTimerReturnType Sample(double Now, float)
		{
			if (Handle.IsValid() && (bDirty || Now >= NextSnapshot))
			{
				bDirty = false;
				History.UpdateLive(EFAssets::GetLiveAssets());
				if (Page != EPage::Dependencies) Refresh();
				NextSnapshot = Now + 1.0;
			}
			bQueued = Handle.IsValid() && (bDirty || History.HasLive());
			return bQueued ? EActiveTimerReturnType::Continue : EActiveTimerReturnType::Stop;
		}

		void Refresh()
		{
			if (!Feed || !Items) return;
			Rows = History.Filter(Page, Query, Session);
			Feed->RequestListRefresh();
			FRow Active;
			for (const auto& Row : Rows)
			{
				if (Row == Selected || (Selected && Selected->RequestId && Selected->Session == Row->Session &&
					Selected->RequestId == Row->RequestId && (Selected->Stage == TEXT("Pending") ||
					(Selected->Stage == TEXT("LiveLease") && Row->Stage == Selected->Stage))))
				{
					Active = Row;
					break;
				}
			}
			if (!Active && !Rows.IsEmpty()) Active = Rows[0];
			if (Active) Feed->SetSelection(Active, ESelectInfo::Direct);
			else Feed->ClearSelection();
			Select(Active, ESelectInfo::Direct);
		}

		void Select(FRow Row, ESelectInfo::Type)
		{
			if (Selected == Row && (Row || DetailsRows.IsEmpty())) return;
			const bool bSameLiveRow = Row && Selected && Row->Session == Selected->Session && Row->RequestId == Selected->RequestId &&
				Row->Stage == Selected->Stage && (Row->Stage == TEXT("LiveLease") || Row->Stage == TEXT("Pending"));
			Selected = Row;
			if (bSameLiveRow) return;
			DetailsRows.Reset();
			if (Selected) for (const auto& Info : Selected->Items) DetailsRows.Add(MakeShared<FEFAssetRowInfo>(Info));
			Items->RequestListRefresh();
			Items->ScrollToTop();
		}

		TSharedRef<SWidget> SessionMenu()
		{
			FMenuBuilder Menu(true, nullptr);
			auto Add = [&](TOptional<FGuid> Key, FText Label)
			{
				Menu.AddMenuEntry(Label, FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateSPLambda(this, [this, Key, Label]
				{
					Session = Key;
					SessionLabel = Label;
					Refresh();
				})));
			};
			Add({}, LOCTEXT("All", "All sessions"));
			Add(FGuid(), LOCTEXT("Process", "Process only"));
			for (const auto& Entry : History.Sessions()) Add(Entry.Key, FText::FromString(Entry.Value));
			return Menu.MakeWidget();
		}

		TSharedRef<SWidget> Tab(EPage Target, FText Caption)
		{
			return SNew(SButton).Text(Caption)
				.Visibility(Target == EPage::Dependencies && !Audit ? EVisibility::Collapsed : EVisibility::Visible)
				.ButtonColorAndOpacity_Lambda([this, Target]() -> FSlateColor
				{
					return Page == Target ? FLinearColor(.06f, .35f, .78f) : FLinearColor::White;
				})
				.OnClicked(this, &SInspector::Choose, Target, FString());
		}

		FReply Choose(EPage Target, FString Root)
		{
			Notice = FText::GetEmpty();
			Page = Target;
			if (Page == EPage::Dependencies && Audit)
			{
				if (!bPageBuilt || (!Root.IsEmpty() && (!FocusAudit || !FocusAudit(Root))))
					Dependencies->SetContent(Audit(Root, nullptr, FocusAudit));
				bPageBuilt = true;
			}
			else
			{
				Refresh();
				Feed->ScrollToTop();
			}
			return FReply::Handled();
		}

		FText Summary() const
		{
			return FText::FromString(FString::Printf(TEXT("%s    %d events   ·   %d dropped"),
				Handle.IsValid() ? TEXT("LIVE") : TEXT("PAUSED"), History.Num(), History.Dropped()));
		}

		FText Status() const
		{
			if (!Notice.IsEmpty()) return Notice;
			if (Page == EPage::Dependencies) return LOCTEXT("Audit", "Scan results cover the selected sources. A missing reference is not proof that a package is unused.");
			if (!Handle.IsValid()) return LOCTEXT("Frozen", "Capture paused. The live snapshot is frozen.");
			if (History.Dropped() || bGap) return LOCTEXT("Partial", "Partial history. Events were evicted or capture was paused.");
			if (Page == EPage::Sync) return LOCTEXT("Scope", "Synchronous loads are process-wide. Each fallback is recorded, including repeats.");
			if (Page == EPage::Leases) return LOCTEXT("Held", "Only Foundation leases are shown. Other systems may retain the same objects.");
			return LOCTEXT("Info", "History is local to this tab. Active requests appear first. Legacy preloads have no known owner.");
		}

		FText Details() const
		{
			if (!Selected)
			{
				if (!Rows.IsEmpty()) return LOCTEXT("Pick", "Select a row to inspect its paths.");
				if (!Query.IsEmpty() || (Page != EPage::Sync && Session.IsSet())) return LOCTEXT("Filter", "No matching records. Reset the filters to see all rows.");
				return Page == EPage::Leases ? LOCTEXT("NoLeases", "No active Foundation leases in this snapshot.") :
					LOCTEXT("Empty", "Start PIE and request an asset to capture activity in this editor process.");
			}
			const auto& E = *Selected;
			FString Text = E.Stage + TEXT("   ") + E.Code;
			if (E.RequestId) Text += TEXT("    ·    Request #") + LexToString(E.RequestId);
			if (E.LeaseId) Text += TEXT("    ·    Lease #") + LexToString(E.LeaseId);
			Text += TEXT("    ·    Owner ") + (E.Owner.IsEmpty() ? FString(TEXT("unknown")) : E.Owner);
			if (!E.Group.IsEmpty()) Text += TEXT("    ·    ") + E.Group;
			Text += TEXT("\n") + (E.Session.IsValid() ? E.World + TEXT("  ·  ") + E.NetMode + TEXT("  ·  ") +
				E.Session.ToString().Left(8) : FString(TEXT("Process")));
			if (!E.Scope.IsEmpty()) Text += TEXT("    ·    ") + E.Scope;
			Text += FString::Printf(TEXT("    ·    Priority %d    ·    %.2f ms"), E.Priority, E.DurationMs);
			if (E.QueueMs >= 0) Text += FString::Printf(TEXT("    ·    Queue %.2f ms"), E.QueueMs);
			if (E.TransitionId) Text += TEXT("    ·    Transition #") + LexToString(E.TransitionId);
			if (!E.Playtest.IsEmpty()) Text += FString::Printf(TEXT("    ·    Run %s   Attempt %d   Step %d"), *E.Playtest, E.Attempt, E.Step);
			if (E.TotalItems > E.Items.Num()) Text += FString::Printf(TEXT("    ·    Showing %d of %d items"), E.Items.Num(), E.TotalItems);
			return FText::FromString(Text);
		}

		TSharedRef<ITableRow> Item(FItem Row, const TSharedRef<STableViewBase>& Table)
		{
			const bool bOpen = IsContentPath(Row->Path);
			const FString Label = FString::Printf(TEXT("%s %s    ·    Expected %s    ·    Actual %s"),
				Row->bRequired ? TEXT("Required") : TEXT("Optional"), Row->bClassReference ? TEXT("class") : TEXT("object"),
				Row->Expected.IsEmpty() ? TEXT("any") : *Row->Expected, Row->Actual.IsEmpty() ? TEXT("—") : *Row->Actual);
			return SNew(STableRow<FItem>, Table).Padding(FMargin(10, 6))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[ SNew(STextBlock).Text(FText::FromString(Row->Path.IsEmpty() ? FString(TEXT("Unset")) : Row->Path)).AutoWrapText(true) ]
					+ SVerticalBox::Slot().AutoHeight()
					[ SNew(STextBlock).Text(FText::FromString(Label)).ColorAndOpacity(FSlateColor::UseSubduedForeground()).AutoWrapText(true) ]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0)
				[ SNew(STextBlock).Text(FText::FromString(Row->Code)).ColorAndOpacity(Tint(Row->Code)) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SButton).Text(LOCTEXT("Open", "Open asset")).IsEnabled(bOpen)
					.OnClicked(this, &SInspector::Open, Row->Path)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(3, 0, 0, 0)
				[
					SNew(SButton).Text(LOCTEXT("References", "References")).IsEnabled(bOpen)
					.Visibility(Audit ? EVisibility::Visible : EVisibility::Collapsed)
					.OnClicked(this, &SInspector::Choose, EPage::Dependencies, Row->Path)
				]
			];
		}

		FReply Open(FString Path)
		{
			bool bOpened = false;
			if (GEditor && IsContentPath(Path))
			{
				auto* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
				// This explicit click is the only place where the inspector resolves or loads content.
				UObject* Asset = FSoftObjectPath(Path).TryLoad();
				if (auto* Class = Cast<UClass>(Asset)) Asset = Class->ClassGeneratedBy;
				if (Editors && IsValid(Asset) && Asset->IsAsset() && !Asset->IsA<UWorld>()) bOpened = Editors->OpenEditorForAsset(Asset);
			}
			Notice = bOpened ? FText::GetEmpty() : LOCTEXT("Missing", "The asset editor could not open this path.");
			return FReply::Handled();
		}

		FReply Export()
		{
			IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
			if (!Desktop)
			{
				Notice = LOCTEXT("NoDialog", "The desktop file dialog is unavailable.");
				return FReply::Handled();
			}
			TArray<FString> Paths;
			const auto Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared());
			if (!Desktop->SaveFileDialog(Parent, TEXT("Export asset trace"), FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()),
				TEXT("asset-trace.json"), TEXT("Asset trace (*.json)|*.json"), 0, Paths) || Paths.IsEmpty()) return FReply::Handled();

			FString Path = FPaths::ConvertRelativePathToFull(Paths[0]);
			if (FPaths::GetExtension(Path).IsEmpty()) Path += TEXT(".json");
			if (!FPaths::GetExtension(Path).Equals(TEXT("json"), ESearchCase::IgnoreCase) ||
				!EFJson::IsFileAccessAllowed(Path, true, TEXT("AssetInspector")))
			{
				Notice = LOCTEXT("Denied", "Choose a JSON file permitted by the project's file access policy.");
				return FReply::Handled();
			}
			if (Handle.IsValid()) History.UpdateLive(EFAssets::GetLiveAssets());
			const FString Json = EFAssets::ToJson(History.Snapshot(), History.Dropped());
			const bool bSaved = FTCHARToUTF8(*Json).Length() <= 16 * 1024 * 1024 &&
				FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			Notice = bSaved ? LOCTEXT("Saved", "Exported local asset trace.") :
				LOCTEXT("Failed", "Cannot save this trace. Check write permissions and the 16 MiB export limit.");
			return FReply::Handled();
		}
	};

	void RegisterTab(FAuditPage MakePage)
	{
		bRegistered = MakePage != nullptr;
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabId, FOnSpawnTab::CreateLambda([MakePage](const FSpawnTabArgs&)
		{
			const TSharedRef<SInspector> Panel = SNew(SInspector, MakePage);
			ActiveInspector = Panel;
			const TSharedRef<SDockTab> Tab = SNew(SDockTab).TabRole(ETabRole::NomadTab)[ Panel ];
			Tab->SetOnTabClosed(SDockTab::FOnTabClosedCallback::CreateSP(Panel, &SInspector::OnClosed));
			return Tab;
		}))
		.SetDisplayName(LOCTEXT("Title", "Asset Inspector"))
		.SetTooltipText(LOCTEXT("Hint", "Inspect requests, live Foundation leases and synchronous fallbacks across PIE sessions."))
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Search"))
		.SetMenuType(ETabSpawnerMenuType::Hidden);
	}

	void UnregisterTab()
	{
		bRegistered = false;
		ActiveInspector.Reset();
		if (const auto Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(TabId))) Tab->RequestCloseTab();
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabId);
	}
}

#undef LOCTEXT_NAMESPACE
#endif

bool FEFAssetInspectorBridge::IsAvailable()
{
#if !UE_BUILD_SHIPPING
	return IsInGameThread() && EFAssetInspector::bRegistered;
#else
	return false;
#endif
}

bool FEFAssetInspectorBridge::Open(const FEFAssetInspectorSelection& Selection)
{
#if !UE_BUILD_SHIPPING
	if (IsAvailable() && FGlobalTabmanager::Get()->TryInvokeTab(FTabId(EFAssetInspector::TabId)))
	{
		if (const auto Panel = EFAssetInspector::ActiveInspector.Pin())
		{
			Panel->Inspect(Selection);
			return true;
		}
	}
#endif
	return false;
}
