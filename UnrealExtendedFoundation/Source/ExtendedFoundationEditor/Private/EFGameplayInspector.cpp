// Copyright Moon Punch Games. All Rights Reserved.

#include "EFGameplayInspector.h"
#include "EFGameplayReportLink.h"

#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#include "Editor.h"
#include "Engine/World.h"
#include "UObject/SoftObjectPath.h"
#include "Textures/SlateIcon.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Json/EFJsonTypes.h"
#include "Serialization/Archive.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "SourceCodeNavigation.h"
#include "Styling/AppStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "EFGameplayInspector"

namespace EFGameplayInspector
{
	const FName TabId(TEXT("ExtendedGameplayEventInspector"));

	static FSlateColor Tint(EEFTraceOutcome Outcome)
	{
		switch (Outcome)
		{
		case EEFTraceOutcome::Rejected: return FLinearColor(1.f, .29f, .20f);
		case EEFTraceOutcome::Duplicate: return FLinearColor(.92f, .49f, .11f);
		case EEFTraceOutcome::Skipped: return FLinearColor(.91f, .74f, .32f);
		case EEFTraceOutcome::Changed: return FLinearColor(.23f, .87f, .53f);
		case EEFTraceOutcome::Accepted: return FLinearColor(.31f, .68f, 1.f);
		default: return FSlateColor::UseSubduedForeground();
		}
	}

	static FString Location(const FEFGameplayTraceEntry& E)
	{
		const auto& Origin = E.Origin;
		FString Text = Origin.Scope;
		if (!Origin.Instance.IsEmpty()) Text += TEXT(" #") + Origin.Instance;
		if (!E.NetMode.IsEmpty()) Text += TEXT("  ·  ") + E.NetMode;
		if (!E.World.IsEmpty()) Text += TEXT("  ·  ") + E.World;
		if (!Origin.Player.IsEmpty()) Text += TEXT("  ·  ") + Origin.Player;
		if (!E.Playtest.IsEmpty())
			Text += FString::Printf(TEXT("  ·  %s  /  %d.%d"), *E.Playtest, E.Attempt, E.Step);
		if (E.Operation)
			Text += FString::Printf(TEXT("  ·  op:%s  +%.2f ms"), *LexToString(E.Operation), E.ElapsedMs);
		return Text;
	}

	static FString Publication(const FEFGameplayTraceEntry& E)
	{
		const auto& Origin = E.Origin;
		FString Text = TEXT("Chain #") + LexToString(ChainKey(E));
		if (Origin.PublicationId) Text += TEXT("  ·  Publication #") + LexToString(Origin.PublicationId);
		if (Origin.ParentPublicationId) Text += TEXT("  ·  Parent #") + LexToString(Origin.ParentPublicationId);
		for (const FString* Part : { &Origin.Channel, &Origin.OwnerModule, &Origin.PublisherClass, &Origin.PayloadType })
			if (!Part->IsEmpty()) Text += TEXT("  ·  ") + *Part;
		return Text;
	}

	class SInspector final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SInspector) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&)
		{
			ChildSlot
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(8, 6)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SButton).OnClicked(this, &SInspector::Toggle)
						.Text_Lambda([this]()
						{
							if (bFile) return LOCTEXT("Live", "Return to live");
							return Handle.IsValid() ? LOCTEXT("Pause", "Pause") : LOCTEXT("Resume", "Resume");
						})
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(5, 0)
					[
						SNew(SButton).Text(LOCTEXT("Clear", "Clear")).IsEnabled_Lambda([this](){ return !bFile; })
						.OnClicked_Lambda([this]()
						{
							Live.Reset();
							Refresh();
							return FReply::Handled();
						})
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SCheckBox).IsChecked_Lambda([this](){ return bFollow ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State){ bFollow = State == ECheckBoxState::Checked; Refresh(); })
						[ SNew(STextBlock).Text(LOCTEXT("Follow", "Follow new events")) ]
					]
					+ SHorizontalBox::Slot().FillWidth(1).Padding(10, 0).VAlign(VAlign_Center)
					[
						SNew(STextBlock).Text(this, &SInspector::Summary).ToolTipText(this, &SInspector::Summary)
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text(LOCTEXT("Open", "Open trace…")).OnClicked(this, &SInspector::FileDialog, false)
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(5, 0)
					[
						SNew(SButton).Text(LOCTEXT("Export", "Export…")).OnClicked(this, &SInspector::FileDialog, true)
						.ToolTipText(LOCTEXT("ExportTip", "Save all retained steps, including hidden matches, to a local JSON file."))
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(8, 0, 8, 7)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1)
					[
						SAssignNew(Search, SSearchBox)
						.HintText(LOCTEXT("Search", "Channel, owner, chain or outcome…"))
						.ToolTipText(LOCTEXT("Terms", "Combine filters such as channel:Extended.Platform owner:ExtendedFoundation publisher:MyClass type:MyPayload world:Map instance:4 player:Local.0 scope:Game chain:18 publication:5 playtest:Depot step:1.3 op:42. Scope also accepts Editor and Process."))
						.OnTextChanged_Lambda([this](const FText& Text){ Query = Text.ToString(); Refresh(); })
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(5, 0)[ ChannelButton() ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(5, 0)[ StageButton() ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(5, 0)[ FilterButton(true) ]
					+ SHorizontalBox::Slot().AutoWidth()[ FilterButton(false) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(5, 0)
					[
						SNew(SButton).Text(LOCTEXT("Reset", "Reset filters"))
						.OnClicked_Lambda([this](){ ResetFilters(); return FReply::Handled(); })
					]
				]
				+ SVerticalBox::Slot().FillHeight(1)
				[
					SNew(SSplitter)
					+ SSplitter::Slot().Value(.42f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(9, 5)
						[ SNew(STextBlock).Text(LOCTEXT("Feed", "EVENTS    /    UTC")).Font(FAppStyle::GetFontStyle("SmallFontBold")) ]
						+ SVerticalBox::Slot().FillHeight(1)
						[
							SAssignNew(Feed, SListView<FItem>).ListItemsSource(&Chains).SelectionMode(ESelectionMode::Single)
							.OnGenerateRow(this, &SInspector::EventRow).OnSelectionChanged(this, &SInspector::Select)
						]
					]
					+ SSplitter::Slot().Value(.58f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(9, 3)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
							[ SNew(STextBlock).Text(LOCTEXT("Timeline", "DECISIONS    /    DELIVERY ORDER")).Font(FAppStyle::GetFontStyle("SmallFontBold")) ]
							+ SHorizontalBox::Slot().AutoWidth()
							[
								SNew(SButton).Text(LOCTEXT("Copy", "Copy chain")).IsEnabled_Lambda([this](){ return !Steps.IsEmpty(); })
								.OnClicked(this, &SInspector::Copy)
							]
						]
						+ SVerticalBox::Slot().FillHeight(1)
						[
							SAssignNew(Timeline, SListView<FRow>).ListItemsSource(&Steps)
							.SelectionMode(ESelectionMode::None).OnGenerateRow(this, &SInspector::StepRow)
						]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(10, 6)
				[ SNew(STextBlock).Text(this, &SInspector::Status).AutoWrapText(true) ]
			];
			Listen();
		}

		~SInspector() override { Stop(); }

	private:
		FHistory Live, File;
		FDelegateHandle Handle;
		FString Query, Mode, Outcome, Stage, FileName;
		FText Notice;
		bool bFollow = true;
		bool bFile = false;
		bool bPending = false;
		uint64 Selected = 0;
		TArray<FItem> Chains;
		TArray<FRow> Steps;
		TSharedPtr<SListView<FItem>> Feed;
		TSharedPtr<SListView<FRow>> Timeline;
		TSharedPtr<SSearchBox> Search;

		const FHistory& History() const { return bFile ? File : Live; }
		void Listen()
		{
			if (!Handle.IsValid()) Handle = EFGameplayTrace::OnRecord().AddSP(this, &SInspector::Receive);
		}
		void Stop()
		{
			if (Handle.IsValid()) EFGameplayTrace::OnRecord().Remove(Handle);
			Handle.Reset();
		}
		void Receive(const UGameInstance*, const FEFGameplayTraceEntry& Entry)
		{
			Live.Append(Entry);
			if (bPending || bFile) return;
			bPending = true;
			RegisterActiveTimer(.12f, FWidgetActiveTimerDelegate::CreateSP(this, &SInspector::Update));
		}
		EActiveTimerReturnType Update(double, float)
		{
			bPending = false;
			if (!bFile) Refresh();
			return EActiveTimerReturnType::Stop;
		}

		void Refresh()
		{
			if (!Feed || !Timeline) return;
			const uint64 Previous = Selected;
			Chains = History().Filter(Query, Mode, Outcome, Stage);
			Feed->RequestListRefresh();
			FItem Active;
			if (!bFollow)
			{
				for (const FItem& Item : Chains)
				{
					if (ChainKey(*Item->Steps[0]) == Previous) { Active = Item; break; }
				}
			}
			if (!Active && !Chains.IsEmpty()) Active = Chains.Last();
			if (Active)
			{
				Feed->SetSelection(Active, ESelectInfo::Direct);
				if (bFollow || Previous != ChainKey(*Active->Steps[0])) Feed->RequestScrollIntoView(Active);
			}
			else
			{
				Feed->ClearSelection();
				Select(nullptr, ESelectInfo::Direct);
			}
		}

		void Select(FItem Item, ESelectInfo::Type How)
		{
			if (How != ESelectInfo::Direct && Item) bFollow = false;
			const uint64 Previous = Selected;
			Selected = Item ? ChainKey(*Item->Steps[0]) : 0;
			if (Item) Steps = Item->Steps;
			else Steps.Reset();
			Timeline->RequestListRefresh();
			if (Selected != Previous) Timeline->ScrollToTop();
		}

		void ResetFilters()
		{
			Mode.Empty();
			Outcome.Empty();
			Stage.Empty();
			Query.Empty();
			Search->SetText(FText::GetEmpty());
			Refresh();
		}

		FReply Toggle()
		{
			Notice = FText::GetEmpty();
			if (bFile)
			{
				bFile = false;
				File.Reset();
				Selected = 0;
				Listen();
				ResetFilters();
			}
			else if (Handle.IsValid()) Stop();
			else Listen();
			return FReply::Handled();
		}

		FText Summary() const
		{
			const FString Source = bFile ? FileName : Handle.IsValid() ? TEXT("LIVE") : TEXT("PAUSED");
			return FText::FromString(FString::Printf(TEXT("%s    %d chains  /  %d steps  /  %d dropped"),
				*Source, Chains.Num(), History().Num(), History().Dropped()));
		}

		FText Status() const
		{
			if (!Notice.IsEmpty()) return Notice;
			if (!History().Num()) return bFile ? LOCTEXT("NoSteps", "The recording contains no steps.") :
				LOCTEXT("Help", "Start PIE and trigger a gameplay action. For another process, open its gameplay-trace.json from a Debug playtest.");
			if (!Chains.Num()) return LOCTEXT("NoMatches", "No chains match. Reset the filters to see all captured steps.");
			if (History().Dropped()) return LOCTEXT("Dropped", "The recording is partial. Some actions may be missing steps.");
			return LOCTEXT("Footer", "Filters match any step. The event badge highlights one observation. Check each host in the timeline. Client receipts are separate events.");
		}

		TSharedRef<SWidget> ChannelButton()
		{
			return SNew(SComboButton)
				.OnGetMenuContent_Lambda([this]()
				{
					FMenuBuilder Menu(true, nullptr);
					auto Add = [this, &Menu](const FString& Path)
					{
						int32 Depth = 0;
						for (const TCHAR Ch : Path) if (Ch == TEXT('.')) ++Depth;
						const FText Label = Path.IsEmpty() ? LOCTEXT("AllChannels", "All channels") :
							FText::FromString(FString::ChrN(Depth * 2, TEXT(' ')) + Path);
						Menu.AddMenuEntry(Label, LOCTEXT("Subtree", "Include descendant channels"), FSlateIcon(),
							FUIAction(FExecuteAction::CreateSPLambda(this, [this, Path]
							{
								TArray<FString> Terms;
								Query.ParseIntoArrayWS(Terms);
								Terms.RemoveAll([](const FString& Word){ return Word.StartsWith(TEXT("channel:")); });
								if (!Path.IsEmpty()) Terms.Add(TEXT("channel:") + Path);
								Search->SetText(FText::FromString(FString::Join(Terms, TEXT(" "))));
							})));
					};
					Add(FString());
					for (const auto& Channel : History().Channels()) Add(Channel);
					return Menu.MakeWidget();
				})
				.ButtonContent()[ SNew(STextBlock).Text(LOCTEXT("Channels", "Channels")) ];
		}

		TSharedRef<SWidget> StageButton()
		{
			return SNew(SComboButton)
				.OnGetMenuContent_Lambda([this]()
				{
					FMenuBuilder Menu(true, nullptr);
					for (const TCHAR* Prefix : {TEXT(""), TEXT("Bus"), TEXT("Action"), TEXT("Atlassian."), TEXT("PerfSentinel."), TEXT("Quest."), TEXT("SQL."), TEXT("SQL.Reward"),
						TEXT("SQL.Inventory"), TEXT("Save."), TEXT("Cloud."), TEXT("Playtest.")})
					{
						const FString Value(Prefix);
						Menu.AddMenuEntry(Value.IsEmpty() ? LOCTEXT("AllStages", "All stages") :
							FText::FromString(Value.EndsWith(TEXT(".")) ? Value.LeftChop(1) : Value), FText::GetEmpty(), FSlateIcon(),
							FUIAction(FExecuteAction::CreateSPLambda(this, [this, Value]()
							{
								Stage = Value;
								Refresh();
							})));
					}
					return Menu.MakeWidget();
				})
				.ButtonContent()
				[
					SNew(STextBlock).Text_Lambda([this]()
					{
						return Stage.IsEmpty() ? LOCTEXT("AllStages", "All stages") :
							FText::FromString(Stage.EndsWith(TEXT(".")) ? Stage.LeftChop(1) : Stage);
					})
				];
		}

		TSharedRef<SWidget> FilterButton(bool bMode)
		{
			return SNew(SComboButton)
				.OnGetMenuContent_Lambda([this, bMode]()
				{
					FMenuBuilder Menu(true, nullptr);
					auto Add = [&](const FString& Value, FText Text)
					{
						Menu.AddMenuEntry(Text, FText::GetEmpty(), FSlateIcon(),
							FUIAction(FExecuteAction::CreateSPLambda(this, [this, Value, bMode]()
							{
								(bMode ? Mode : Outcome) = Value;
								Refresh();
							})));
					};
					Add(FString(), bMode ? LOCTEXT("AllModes", "All peers") : LOCTEXT("AllResults", "All outcomes"));
					if (bMode)
					{
						for (const TCHAR* Name : {TEXT("Standalone"), TEXT("Client"), TEXT("ListenServer"), TEXT("DedicatedServer"), TEXT("Unknown")})
							Add(Name, FText::FromString(Name));
					}
					else
					{
						for (EEFTraceOutcome Value : {EEFTraceOutcome::Info, EEFTraceOutcome::Accepted, EEFTraceOutcome::Changed,
							EEFTraceOutcome::Skipped, EEFTraceOutcome::Duplicate, EEFTraceOutcome::Rejected})
							Add(EFGameplayTrace::Label(Value), FText::FromString(EFGameplayTrace::Label(Value)));
					}
					return Menu.MakeWidget();
				})
				.ButtonContent()
				[
					SNew(STextBlock).Text_Lambda([this, bMode]()
					{
						const FString& Value = bMode ? Mode : Outcome;
						return Value.IsEmpty() ? (bMode ? LOCTEXT("AllModes", "All peers") : LOCTEXT("AllResults", "All outcomes"))
							: FText::FromString(Value);
					})
				];
		}

		TSharedRef<ITableRow> EventRow(FItem Chain, const TSharedRef<STableViewBase>& Table)
		{
			// A child bus delivery can finish before its parent. Prefer the root for the headline.
			const auto* Root = Chain->Steps.FindByPredicate([](const auto& Step) { return Step->Id == ChainKey(*Step); });
			const FEFGameplayTraceEntry& E = Root ? **Root : *Chain->Steps[0];
			const EEFTraceOutcome Badge = Chain->bDownstreamFailure ? EEFTraceOutcome::Rejected :
				Chain->bAwaitingResult ? EEFTraceOutcome::Skipped : Chain->Highlight->Outcome;
			const FText BadgeText = Chain->bDownstreamFailure ? LOCTEXT("DeliveryFailed", "Downstream rejection") :
				Chain->bAwaitingResult ? LOCTEXT("NoResult", "Awaiting result") : FText::FromString(EFGameplayTrace::Label(Badge));
			FString Headline = E.Stage + TEXT("    ") + (E.Origin.Channel.IsEmpty() ? E.Detail : E.Origin.Channel);
			if (E.Stage == TEXT("Action"))
			{
				const int32 End = E.Detail.Find(TEXT("  "));
				Headline = End == INDEX_NONE ? E.Detail : E.Detail.Left(End);
			}
			return SNew(STableRow<FItem>, Table).Padding(FMargin(10, 7))
				.ToolTipText(FText::FromString(E.Detail))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1)
						[ SNew(STextBlock).Text(FText::FromString(E.Time + TEXT("    #") + LexToString(ChainKey(E)))).ColorAndOpacity(FSlateColor::UseSubduedForeground()) ]
						+ SHorizontalBox::Slot().AutoWidth()
						[ SNew(STextBlock).Text(BadgeText).ColorAndOpacity(Tint(Badge)) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
					[ SNew(STextBlock).Text(FText::FromString(Headline)).OverflowPolicy(ETextOverflowPolicy::Ellipsis).Font(FAppStyle::GetFontStyle("NormalFontBold")) ]
					+ SVerticalBox::Slot().AutoHeight()
					[ SNew(STextBlock).Text(FText::FromString(Location(E) + TEXT("  ·  ") + Chain->Steps.Last()->Stage)).OverflowPolicy(ETextOverflowPolicy::Ellipsis).ColorAndOpacity(FSlateColor::UseSubduedForeground()) ]
				];
		}

		TSharedRef<ITableRow> StepRow(FRow Row, const TSharedRef<STableViewBase>& Table)
		{
			FString Run;
			if (Row->Stage.StartsWith(TEXT("Quest.")))
			{
				FString Token;
				FGuid Guid;
				if (FParse::Value(*Row->Detail, TEXT("Run="), Token) && FGuid::Parse(Token, Guid) && Guid.IsValid())
					Run = TEXT("Run=") + Token;
			}
			auto Link = [this](FText Label, const FString& Path, bool bNative = false)
			{
				return SNew(SButton).Text(Label).ToolTipText(FText::FromString(Path))
					.Visibility(Path.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
					.OnClicked(this, &SInspector::Navigate, Path, bNative);
			};
			return SNew(STableRow<FRow>, Table).Padding(FMargin(10, 8))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)
						[ SNew(STextBlock).Text(FText::FromString(Row->Time)).ColorAndOpacity(FSlateColor::UseSubduedForeground()) ]
						+ SHorizontalBox::Slot().FillWidth(1)
						[ SNew(STextBlock).Text(FText::FromString(Row->Stage)).Font(FAppStyle::GetFontStyle("NormalFontBold")) ]
						+ SHorizontalBox::Slot().AutoWidth()
						[ SNew(STextBlock).Text(FText::FromString(EFGameplayTrace::Label(Row->Outcome))).ColorAndOpacity(Tint(Row->Outcome)) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
					[ SNew(STextBlock).Text(FText::FromString(Publication(*Row))).AutoWrapText(true) ]
					+ SVerticalBox::Slot().AutoHeight()
					[ SNew(STextBlock).Text(FText::FromString(Row->Detail)).AutoWrapText(true) ]
					+ SVerticalBox::Slot().AutoHeight()
					[ SNew(STextBlock).Text(FText::FromString(Location(*Row) + TEXT("    ") + Row->Context)).ColorAndOpacity(FSlateColor::UseSubduedForeground()).AutoWrapText(true) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()[ Link(LOCTEXT("Asset", "Open asset"), Row->Asset) ]
						+ SHorizontalBox::Slot().AutoWidth()[ Link(LOCTEXT("BP", "Blueprint"), Row->Blueprint) ]
						+ SHorizontalBox::Slot().AutoWidth()[ Link(LOCTEXT("CPP", "C++ class"), Row->NativeClass, true) ]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SButton).Text(LOCTEXT("FindStep", "Find step"))
							.Visibility(Row->Playtest.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
							.ToolTipText(LOCTEXT("FindStepHint", "Show all captured events for this playtest, attempt and step."))
							.OnClicked(this, &SInspector::FindEvents, FString::Printf(TEXT("playtest:%s step:%d.%d"), *Row->Playtest, Row->Attempt, Row->Step))
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SButton).Text(LOCTEXT("OpenPerformance", "PerfSentinel"))
							.Visibility(Row->Playtest.IsEmpty() || !EFGameplayReportLink::OnOpen().IsBound()
								? EVisibility::Collapsed : EVisibility::Visible)
							.ToolTipText(LOCTEXT("PerfHint", "Open the analyzed report that matches this playtest run."))
							.OnClicked(this, &SInspector::OpenReport, Row->Playtest)
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SButton).Text(LOCTEXT("FindRun", "Find quest run"))
							.Visibility(Run.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
							.ToolTipText(LOCTEXT("FindRunHint", "Show this run across all captured peers and revisions."))
							.OnClicked(this, &SInspector::FindEvents, Run)
						]
					]
				];
		}

		FReply FindEvents(FString Terms)
		{
			Mode.Empty();
			Outcome.Empty();
			Stage.Empty();
			Query = MoveTemp(Terms);
			Search->SetText(FText::FromString(Query));
			Refresh();
			return FReply::Handled();
		}

		FReply OpenReport(FString RunId)
		{
			auto& Open = EFGameplayReportLink::OnOpen();
			Notice = Open.IsBound() && Open.Execute(RunId)
				? FText::GetEmpty() : LOCTEXT("NoReport", "No unique analyzed PerfSentinel report for this run. Check the enabled plugins and local reports.");
			return FReply::Handled();
		}

		FReply Navigate(FString Path, bool bNative)
		{
			bool bOpened = false;
			// Imported files are data. Only resolve UE objects on an explicit click, never run a filename or command.
			if (Path.Len() < NAME_SIZE && FPackageName::IsValidObjectPath(Path) && !Path.Contains(TEXT(":")))
			{
				if (bNative && Path.StartsWith(TEXT("/Script/")))
				{
					UClass* NativeType = FindObject<UClass>(nullptr, *Path);
					if (NativeType && NativeType->HasAnyClassFlags(CLASS_Native) && FSourceCodeNavigation::CanNavigateToClass(NativeType))
					{
						FSourceCodeNavigation::NavigateToClass(NativeType);
						bOpened = true;
					}
				}
				else if (!bNative && GEditor && !Path.StartsWith(TEXT("/Script/")))
				{
					UAssetEditorSubsystem* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
					if (UObject* Asset = FSoftObjectPath(Path).TryLoad())
					{
						if (Editors && Asset->IsAsset() && !Asset->IsA<UWorld>()) bOpened = Editors->OpenEditorForAsset(Asset);
					}
				}
			}
			Notice = bOpened ? FText::GetEmpty() : LOCTEXT("Missing", "Source unavailable. Check the project assets, loaded modules and selected source editor.");
			return FReply::Handled();
		}

		FReply Copy()
		{
			FString Lines;
			for (const FRow& E : Steps)
			{
				Lines += FString::Printf(TEXT("%s #%s %s %s %s [%s] %s\n"), *E->Time, *LexToString(E->Id),
					*Location(*E), *E->Context, *E->Stage, EFGameplayTrace::Label(E->Outcome), *E->Detail);
			}
			FPlatformApplicationMisc::ClipboardCopy(*Lines);
			return FReply::Handled();
		}

		FReply FileDialog(bool bSave)
		{
			IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
			if (!Desktop)
			{
				Notice = LOCTEXT("NoDialog", "This editor has no desktop file dialog.");
				return FReply::Handled();
			}
			const void* ParentWindow = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared());
			const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ExtendedDebug/Runs"));
			const FString Folder = IFileManager::Get().DirectoryExists(*Root) ? Root : FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
			const FString Pattern(TEXT("Gameplay trace (*.json)|*.json"));
			TArray<FString> Paths;
			const bool bPicked = bSave
				? Desktop->SaveFileDialog(ParentWindow, TEXT("Export gameplay trace"), Folder, TEXT("gameplay-trace.json"), Pattern, 0, Paths)
				: Desktop->OpenFileDialog(ParentWindow, TEXT("Open gameplay trace"), Folder, TEXT(""), Pattern, 0, Paths);
			if (!bPicked || Paths.IsEmpty()) return FReply::Handled();
			FString Path = Paths[0];
			if (bSave && FPaths::GetExtension(Path).IsEmpty()) Path += TEXT(".json");
			if (!FPaths::GetExtension(Path).Equals(TEXT("json"), ESearchCase::IgnoreCase))
			{
				Notice = LOCTEXT("FileType", "Choose a JSON file.");
				return FReply::Handled();
			}
			Path = FPaths::ConvertRelativePathToFull(Path);
			if (!EFJson::IsFileAccessAllowed(Path, bSave, TEXT("GameplayEventInspector")))
			{
				Notice = LOCTEXT("Denied", "The project's file access policy denied this path.");
				return FReply::Handled();
			}
			if (bSave)
			{
				int32 Drops = History().Dropped();
				const FString Json = EFGameplayTrace::ToBoundedJson(History().Snapshot(), Drops);
				const bool bSaved = FTCHARToUTF8(*Json).Length() <= EFGameplayTrace::MaxFileBytes &&
					FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
				Notice = bSaved ? FText::Format(LOCTEXT("Saved", "Exported local trace. {0} dropped steps."), FText::AsNumber(Drops)) : LOCTEXT("WriteError", "Cannot write this trace. Check permissions and the 16 MiB limit.");
			}
			else
			{
				TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path, FILEREAD_Silent));
				FString Json;
				TArray<FEFGameplayTraceEntry> Parsed;
				int32 Dropped = 0;
				if (!Reader || Reader->TotalSize() <= 0 || Reader->TotalSize() > EFGameplayTrace::MaxFileBytes ||
					!FFileHelper::LoadFileToString(Json, *Reader) || Reader->IsError() ||
					!EFGameplayTrace::FromJson(Json, Parsed, Dropped))
				{
					Notice = LOCTEXT("ReadError", "Cannot open this trace. Choose a valid version 1 trace of at most 16 MiB and 4096 steps.");
					return FReply::Handled();
				}
				Stop();
				bFile = true;
				FileName = FPaths::GetCleanFilename(Path);
				File.Reset(Dropped);
				for (const auto& Step : Parsed) File.Append(Step);
				Notice = FText::GetEmpty();
				Selected = 0;
				ResetFilters();
			}
			return FReply::Handled();
		}
	};

	void RegisterTab()
	{
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabId, FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
		{
			return SNew(SDockTab).TabRole(ETabRole::NomadTab)[ SNew(SInspector) ];
		}))
		.SetDisplayName(LOCTEXT("Title", "Gameplay Event Inspector"))
		.SetTooltipText(LOCTEXT("Tip", "Follow a gameplay action from its source to its listeners and inspect local playtest traces."))
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Search"))
		.SetMenuType(ETabSpawnerMenuType::Hidden);
	}

	void UnregisterTab()
	{
		if (TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(TabId))) Tab->RequestCloseTab();
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabId);
	}
}

#undef LOCTEXT_NAMESPACE
