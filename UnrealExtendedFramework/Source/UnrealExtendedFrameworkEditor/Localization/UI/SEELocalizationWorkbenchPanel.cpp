// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"

#if WITH_EDITOR
#include "EELocSlate.h"
#include "Localization/Validation/EELocFormat.h"
#include "Widgets/SWindow.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Localization/Pipeline/EELocPipeline.h"
#include "Localization/Pipeline/EELocOperations.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "LocalizationTargetTypes.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "SEELocalizationWorkbenchPanel"

namespace EELocSlate
{
	static FText StateName(EEELocEntryState State)
	{
		switch (State)
		{
		case EEELocEntryState::Missing: return LOCTEXT("Missing","Missing");
		case EEELocEntryState::Stale: return LOCTEXT("Stale","Outdated");
		case EEELocEntryState::Identical: return LOCTEXT("Identical","Identical");
		default: return LOCTEXT("Translated","Translated");
		}
	}

	static FString SingleLine(FString Text)
	{
		Text.ReplaceInline(TEXT("\r"), TEXT(""));
		Text.ReplaceInline(TEXT("\n"), TEXT(" ↵ "));
		return Text;
	}

	// Tokenize plain text, never feed untrusted translator markup to a rich-text parser.
	static TSharedRef<SWidget> TokenLine(const FString& Text, bool bSource)
	{
		auto Row = SNew(SHorizontalBox).Clipping(EWidgetClipping::ClipToBounds).ToolTipText(FText::FromString(Text));
		const auto Append = [&](const FString& Segment, bool bToken)
		{
			if (!Segment.IsEmpty())
				Row->AddSlot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(FText::FromString(SingleLine(Segment)))
					.Font(FAppStyle::GetFontStyle(bSource || bToken ? "NormalFontBold" : "NormalFont"))
					.ColorAndOpacity(bToken ? Accent : FLinearColor::White)
				];
		};
		int32 Offset = 0;
		const EELocFormat::FPattern Pattern(Text);
		for (const auto& Span : Pattern.Spans)
		{
			// Bound the number of widgets per virtualized row, including malformed huge inputs.
			if (Span.Start > 256) break;
			if (!Span.bExpose || Span.Start < Offset) continue;
			Append(Text.Mid(Offset, Span.Start - Offset), false);
			Append(Text.Mid(Span.Start, Span.Length), true);
			Offset = Span.Start + Span.Length;
		}
		Append(Text.IsEmpty() ? FString(TEXT("—")) : Text.Mid(Offset), false);
		return Row;
	}
}

void SEELocalizationWorkbenchPanel::Construct(const FArguments& InArgs)
{
	using namespace EELocSlate;
	TArray<FString> Names;
	if (!InArgs._Isolated) FEELocalizationSession::GetAvailableTargets(Names);
	for (const FString& Name : Names)
	{
		TargetOptions.Add(MakeShared<FString>(Name));
	}

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[MakeToolbar()]
		+ SVerticalBox::Slot().FillHeight(1)
		[
			SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)
			.Visibility_Lambda([this](){return SetupState != EELocSetup::EEESetupState::Ready ? EVisibility::Visible : EVisibility::Collapsed;})
			[MakeSetupPanel()]
		]
		+ SVerticalBox::Slot().FillHeight(1)
		[
			SNew(SBox)
			.Visibility_Lambda([this](){return Session->IsOpen() ? EVisibility::Visible : EVisibility::Collapsed;})
			[MakeWorkspace()]
		]
		+ SVerticalBox::Slot().AutoHeight()[MakeIssues()]
		+ SVerticalBox::Slot().AutoHeight()[MakeStatus()]
	];

	if (InArgs._Isolated) return;
	InitCommands();
	StartRecovery();
	FString LastTarget;
	GConfig->GetString(TEXT("ExtendedLocalizationWorkbench"), TEXT("LastTarget"), LastTarget, GEditorPerProjectIni);
	if (Names.IsEmpty())
	{
		SetupState = EELocSetup::EEESetupState::NoTargets;
	}
	else
	{
		OpenTarget(Names.Contains(LastTarget) ? LastTarget : Names[0]);
	}
}

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeToolbar()
{
	using namespace EELocSlate;
	return Surface(BarColor, FMargin(10,8),
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(3,0,16,0)
		[
			SNew(STextBlock).Visibility_Lambda([this](){return IsNarrow() ? EVisibility::Collapsed : EVisibility::Visible;})
			.Text(LOCTEXT("Brand","Localization Workbench")).Font(FAppStyle::GetFontStyle("BoldFont"))
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SComboButton)
			.OnGetMenuContent_Lambda([this]()
			{
				FMenuBuilder Menu(true, nullptr);
				for (const auto& Item : TargetOptions)
				{
					Menu.AddMenuEntry(FText::FromString(*Item), FText::GetEmpty(), FSlateIcon(),
						FUIAction(FExecuteAction::CreateSPLambda(this,[this,Item](){OpenTarget(*Item);})));
				}
				return Menu.MakeWidget();
			})
			.ButtonContent()[SNew(SBox).MaxDesiredWidth_Lambda([this](){return FOptionalSize(IsSinglePane()?85.f:215.f);})
				[SNew(STextBlock).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.Text_Lambda([this](){return SelectedTarget.IsEmpty()? LOCTEXT("Target","Target") : FText::FromString(SelectedTarget);})]]
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(12,0,4,0).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Visibility_Lambda([this](){return IsSinglePane()?EVisibility::Collapsed:EVisibility::Visible;})
			.ColorAndOpacity(Muted).Text_Lambda([this](){return FText::FromString(Session->IsOpen()? Session->GetNativeCulture()+TEXT("  →") : FString());})
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SComboButton).IsEnabled_Lambda([this](){return Session->IsOpen();})
			.OnGetMenuContent_Lambda([this](){return MakeCultureMenu(false);})
			.ButtonContent()[SNew(STextBlock).Text_Lambda([this](){return IsNarrow()?FText::FromString(SelectedCulture):CultureLabel(SelectedCulture);})]
		]
		+ SHorizontalBox::Slot().FillWidth(1)[SNullWidget::NullWidget]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SButton).ButtonStyle(FAppStyle::Get(),"SimpleButton").Text(LOCTEXT("Shortcuts","?"))
			.ToolTipText(LOCTEXT("Help","Keyboard shortcuts  ·  F1"))
			.OnClicked_Lambda([this](){ShowShortcuts();return FReply::Handled();})
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(4,0)
		[
			SNew(SButton).ButtonStyle(FAppStyle::Get(),"SimpleButton")
			.Text_Lambda([this](){return IsSinglePane()?FText::AsCultureInvariant(TEXT("F7")):LOCTEXT("Check","Validate  ·  F7");})
			.ToolTipText(LOCTEXT("Check","Validate  ·  F7")).IsEnabled_Lambda([this](){return Session->IsOpen();})
			.OnClicked_Lambda([this](){RunValidation();return FReply::Handled();})
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(4,0)
		[
			SNew(SComboButton).OnGetMenuContent(this,&SEELocalizationWorkbenchPanel::MakePipelineMenu)
			.ToolTipText(LOCTEXT("Actions","Actions"))
			.ButtonContent()[SNew(STextBlock).Text_Lambda([this](){return IsSinglePane()?FText::AsCultureInvariant(TEXT("⋯")):LOCTEXT("Actions","Actions");})]
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(5,0)
		[
			SNew(SButton).ButtonStyle(FAppStyle::Get(),"PrimaryButton")
			.Text_Lambda([this](){return IsDirty()? LOCTEXT("SaveStar","Save *") : LOCTEXT("Save","Save");})
			.ToolTipText(LOCTEXT("SaveHint","Review all pending changes before saving (Ctrl+S)"))
			.IsEnabled_Lambda([this](){return IsDirty() && !bBusy;})
			.OnClicked_Lambda([this](){ SaveChanges(); return FReply::Handled(); })
		]);
}

void SEELocalizationWorkbenchPanel::ShowShortcuts()
{
	auto Window = SNew(SWindow).Title(LOCTEXT("ShortcutTitle", "Keyboard shortcuts"))
		.ClientSize(FVector2D(490, 335)).SupportsMaximize(false).SupportsMinimize(false);
	Window->SetContent(EELocSlate::Surface(EELocSlate::PanelColor, FMargin(22),
		SNew(STextBlock).AutoWrapText(true).LineHeightPercentage(1.45f)
		.Text(LOCTEXT("ShortcutText", "Ctrl+K     Search entries\nEnter       Focus translation from list\nAlt+↑ / ↓   Previous / next entry\nCtrl+Enter     Approve and advance, or add a note\nF7              Validate all languages\nAlt+←         Return to the previous search\nCtrl+S       Review pending changes\nCtrl+click     Toggle row selection\nShift+click    Select a range\nF1              Show shortcuts"))));
	FSlateApplication::Get().AddModalWindow(Window, AsShared());
}

bool SEELocalizationWorkbenchPanel::IsNarrow() const
{
	return GetCachedGeometry().GetLocalSize().X < 1010.f;
}

bool SEELocalizationWorkbenchPanel::IsSinglePane() const
{
	return GetCachedGeometry().GetLocalSize().X < 740.f;
}

void SEELocalizationWorkbenchPanel::ShowGrid() { Pane = EPane::Grid; }
void SEELocalizationWorkbenchPanel::ShowInspector() { Pane = EPane::Editor; }

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeWorkspace()
{
	using namespace EELocSlate;
	// Each pane stays mounted, retaining the current caret, draft, list and scroll position.
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox).Visibility_Lambda([this](){return IsNarrow() ? EVisibility::Visible : EVisibility::Collapsed;})
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Views","☰  Views"),[this](){Pane = Pane==EPane::Filters ? EPane::Grid : EPane::Filters;})]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("BackList","←  List"),[this](){ShowGrid();})]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("EditPane","Editor  →"),[this](){if(SelectedEntry)ShowInspector();})]
		]
		+ SVerticalBox::Slot().FillHeight(1)
		[
			SNew(SSplitter).PhysicalSplitterHandleSize(2).HitDetectionSplitterHandleSize(7)
			+ SSplitter::Slot().Value_Lambda([this](){return Widths[0];}).OnSlotResized_Lambda([this](float Value){Widths[0]=Value;}).MinSize(135)
			[
				SNew(SBox).Visibility_Lambda([this](){return !IsNarrow() || Pane == EPane::Filters ? EVisibility::Visible : EVisibility::Collapsed;})
				[Surface(PanelColor, FMargin(8,10), SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(NavBox,SVerticalBox)])]
			]
			+ SSplitter::Slot().Value_Lambda([this](){return Widths[1];}).OnSlotResized_Lambda([this](float Value){Widths[1]=Value;}).MinSize(290)
			[
				SNew(SBox).Visibility_Lambda([this](){return (!IsSinglePane() || Pane == EPane::Grid) ? EVisibility::Visible : EVisibility::Collapsed;})
				[Surface(CanvasColor,FMargin(0),MakeGrid())]
			]
			+ SSplitter::Slot().Value_Lambda([this](){return Widths[2];}).OnSlotResized_Lambda([this](float Value){Widths[2]=Value;}).MinSize(300)
			[
				SNew(SBox).Visibility_Lambda([this](){return !IsNarrow() || Pane == EPane::Editor || (!IsSinglePane() && Pane != EPane::Filters) ? EVisibility::Visible : EVisibility::Collapsed;})
				[Surface(PanelColor,FMargin(0),MakeInspector())]
			]
		];
}

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeGrid()
{
	using namespace EELocSlate;
	auto Heading = [this](int32 Column, const FText& Name)
	{
		return SNew(SButton).ButtonStyle(FAppStyle::Get(),"SimpleButton").ContentPadding(FMargin(0,2))
			.OnClicked_Lambda([this,Column]()
			{
				if (FlushEditor())
				{
					bAscending = Column!=SortColumn || !bAscending;
					SortColumn = Column;
					RefreshFilteredEntries();
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(FAppStyle::GetFontStyle("SmallFontBold")).ColorAndOpacity(Muted)
				.Text_Lambda([this,Column,Name]()
				{
					return Column==SortColumn ? FText::FromString(Name.ToString()+(bAscending?TEXT("   ↑"):TEXT("   ↓"))) : Name;
				})
			];
	};
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(10)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1)
			[
				SAssignNew(SearchBox,SSearchBox)
				.HintText(LOCTEXT("Search","Find key, source or translation…   Ctrl+K"))
				.DelayChangeNotificationsWhileTyping(true)
				.OnTextChanged_Lambda([this](const FText& Value)
				{
					if (!bLoading && !FilterText.Equals(Value.ToString(),ESearchCase::CaseSensitive) && FlushEditor()) {FilterText = Value.ToString(); RefreshFilteredEntries();}
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(6,0,0,0)
			[
				SNew(SComboButton).OnGetMenuContent(this,&SEELocalizationWorkbenchPanel::MakeFilters)
				.ButtonContent()[SNew(STextBlock).Text_Lambda([this]()
				{
					const int32 Active = int32(StateFilter.IsSet()) + int32(ReviewFilter.IsSet()) + int32(!SourceFilter.IsEmpty());
					if(Active>1)return FText::Format(LOCTEXT("ActiveFilters","Filters  ·  {0}"),Active);
					if(StateFilter.IsSet())return StateName(StateFilter.GetValue());
					if(ReviewFilter.IsSet())return ReviewName(ReviewFilter.GetValue());
					return SourceFilter.IsEmpty()? LOCTEXT("Filters","Filters") : FText::FromString(SourceFilter);
				})]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[Action(LOCTEXT("Clear","Reset"),[this](){if(FlushEditor()){SortColumn=INDEX_NONE;ResetFilters();RefreshFilteredEntries();}})]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			.Visibility_Lambda([this](){return EntryList && EntryList->GetNumItemsSelected()>1?EVisibility::Visible:EVisibility::Collapsed;})
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
			[SNew(STextBlock).ColorAndOpacity(Accent).Text_Lambda([this](){return FText::Format(LOCTEXT("BatchCount","  {0} selected"),EntryList ? EntryList->GetNumItemsSelected() : 0);})]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("BatchMark","★"),[this](){BookmarkSelection();})]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("BatchSrc","Copy source"),[this](){Batch(false);})]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("BatchRestore","Restore"),[this](){RevertSelection();})]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("BatchClear","Clear"),[this](){Batch(true);})]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			Surface(BarColor,FMargin(12,7), SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)
				[
					SNew(SCheckBox).ToolTipText(LOCTEXT("SelectVisible","Select all visible entries"))
					.IsChecked_Lambda([this]()
					{
						const int32 Count = EntryList ? EntryList->GetNumItemsSelected() : 0;
						return Count == 0 ? ECheckBoxState::Unchecked :
							Count == FilteredEntries.Num() ? ECheckBoxState::Checked : ECheckBoxState::Undetermined;
					})
					.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
					{
						if (!FlushEditor()) return;
						TGuardValue<bool> Guard(bLoading, true);
						EntryList->ClearSelection();
						if (State == ECheckBoxState::Checked && !FilteredEntries.IsEmpty())
						{
							EntryList->SetItemSelection(FilteredEntries, true, ESelectInfo::Direct);
							if (!SelectedEntry) SelectedEntry = FilteredEntries[0];
						}
						else SelectedEntry.Reset();
						ApplyPendingIssues();
						LoadEditor();
						EntryList->RebuildList();
						RebuildNavigation();
					})
				]
				+ SHorizontalBox::Slot().FillWidth(1)[Heading(0,LOCTEXT("Source","SOURCE   /   KEY"))]
				+ SHorizontalBox::Slot().FillWidth(1)[Heading(1,LOCTEXT("Translation","TRANSLATION"))]
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(110)[Heading(2,LOCTEXT("Status","STATUS"))]])
		]
		+ SVerticalBox::Slot().FillHeight(1)
		[
			SAssignNew(EntryList,SListView<FEntry>).ListItemsSource(&FilteredEntries)
			.OnGenerateRow(this,&SEELocalizationWorkbenchPanel::MakeEntryRow)
			.SelectionMode(ESelectionMode::Multi)
			.OnSelectionChanged(this,&SEELocalizationWorkbenchPanel::HandleSelectionChanged)
			.OnContextMenuOpening(this,&SEELocalizationWorkbenchPanel::MakeGridContextMenu)
			.OnMouseButtonDoubleClick_Lambda([this](FEntry Entry)
			{
				if (SelectedEntry == Entry) { ShowInspector(); FSlateApplication::Get().SetKeyboardFocus(Editor,EFocusCause::SetDirectly); }
			})
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(12,7)
		[
			SNew(STextBlock).ColorAndOpacity(Muted).Text_Lambda([this]()
			{
				if(FilteredEntries.IsEmpty())return LOCTEXT("Empty","No matching entries. Reset filters to see all.");
				return FText::Format(LOCTEXT("Count","{0} / {1} entries    ·    {2} selected    ·    Right-click for batch actions"),
					FilteredEntries.Num(),Session->GetEntries().Num(),EntryList->GetNumItemsSelected());
			})
		];
}

TSharedRef<ITableRow> SEELocalizationWorkbenchPanel::MakeEntryRow(FEntry Entry,const TSharedRef<STableViewBase>& Owner)
{
	using namespace EELocSlate;
	const FEELocTranslation Value = Entry->Translations.FindRef(SelectedCulture);
	const FEELocReviewRecord ReviewRecord = ReviewStore->Peek(*Entry,SelectedCulture);
	const bool bReviewed = ReviewRecord.IsApproved(*Entry,SelectedCulture);
	const bool bPending = Changed(Entry,SelectedCulture);
	const bool bError = ErrorEntries.Contains(Entry.Get());
	const bool bFlag = Bookmarks.Contains(Entry->GetIdentity());
	const bool bAttention = Value.State == EEELocEntryState::Missing || Value.State == EEELocEntryState::Stale;
	const FLinearColor Tint = bError ? Negative : bAttention ? (Value.State==EEELocEntryState::Missing?Negative:Warning) :
		(bReviewed ? Positive : (ReviewRecord.State==EEELocReviewState::MachineDraft ? FLinearColor(0.68f,0.5f,1.f) : Accent));
	const FString Label = bError ? LOCTEXT("Invalid","Error").ToString() :
		ReviewRecord.State == EEELocReviewState::HumanReviewed && !bReviewed ? LOCTEXT("Recheck","Recheck").ToString() :
		bAttention || ReviewRecord.State == EEELocReviewState::None ? StateName(Value.State).ToString() : ReviewName(ReviewRecord.State).ToString();
	const FString Symbol = bError || bAttention ? TEXT("!  ") : bReviewed ? TEXT("✓  ") :
		ReviewRecord.State == EEELocReviewState::MachineDraft ? TEXT("✦  ") : TEXT("○  ");
	const FString Identity = FString(bFlag ? TEXT("★  ") : TEXT("")) + (bPending ? TEXT("•  ") : TEXT("")) + Entry->Namespace + TEXT(".") + Entry->Key;
	return SNew(STableRow<FEntry>,Owner).Padding(FMargin(12,bCompact ? 4.f : 10.f))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)
		[
			SNew(SCheckBox).ToolTipText(FText::FromString(Entry->Namespace + TEXT(".") + Entry->Key))
			.IsChecked_Lambda([this,Entry](){return EntryList->IsItemSelected(Entry)?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
			.OnCheckStateChanged_Lambda([this,Entry](ECheckBoxState State)
			{
				EntryList->SetItemSelection(Entry, State==ECheckBoxState::Checked, ESelectInfo::Direct);
			})
		]
		+ SHorizontalBox::Slot().FillWidth(1).Padding(0,0,6,0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				TokenLine(Entry->SourceText, true)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,3,0,0)
			[
				SNew(STextBlock).Visibility(bShowKeys ? EVisibility::Visible : EVisibility::Collapsed)
				.Text_Lambda([this,Entry,Identity,bPending](){return FText::FromString(!bPending && HasBufferedChange(Entry) ? TEXT("•  ") + Identity : Identity);}).Font(FAppStyle::GetFontStyle("SmallFont"))
				.ColorAndOpacity(bFlag ? Warning : Muted).ToolTipText(FText::FromString(Entry->SourceLocation)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			]
		]
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,6,0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).Visibility_Lambda([this,Entry](){return HasBufferedChange(Entry)?EVisibility::Collapsed:EVisibility::Visible;})
				[TokenLine(Value.Text, false)]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Visibility_Lambda([this,Entry](){return HasBufferedChange(Entry)?EVisibility::Visible:EVisibility::Collapsed;})
				.Text_Lambda([this](){return FText::FromString(SingleLine(EditorText));})
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis).ColorAndOpacity(Accent)
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(110)
			[
				Surface(Tint*0.12f + FLinearColor(0,0,0,0.88f),FMargin(6,3),
				SNew(STextBlock).Text_Lambda([this,Entry,Label,Symbol]()
				{
					if (Entry == SelectedEntry && Entry->Translations.Contains(SelectedCulture) && !EditorText.Equals(Entry->Translations.FindChecked(SelectedCulture).Text, ESearchCase::CaseSensitive))
						return !bEditorValid ? LOCTEXT("LiveInvalid","!  Error") : LOCTEXT("LiveDraft","○  Draft");
					return FText::FromString(Symbol + Label);
				}).ColorAndOpacity(Tint).Font(FAppStyle::GetFontStyle("SmallFontBold"))
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.ToolTipText(FText::FromString(StateName(Value.State).ToString()+TEXT(" · ")+ReviewName(ReviewRecord.State).ToString())))
			]
		]
	];
}

bool SEELocalizationWorkbenchPanel::HasBufferedChange(const FEntry& Entry) const
{
	if (!Entry || Entry != SelectedEntry) return false;
	const auto* Cell = Entry->Translations.Find(SelectedCulture);
	return Cell && (!EditorText.Equals(Cell->Text, ESearchCase::CaseSensitive) || !NoteDraft.TrimStartAndEnd().IsEmpty());
}

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeStatus()
{
	using namespace EELocSlate;
	return Surface(BarColor,FMargin(10,3),SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SButton).ButtonStyle(FAppStyle::Get(),"SimpleButton")
			.Text_Lambda([this]()
			{
				if (bValidated)
					return FText::Format(LOCTEXT("Counts","{0} errors    {1} warnings"),VisibleErrorCount,VisibleIssues.Num()-VisibleErrorCount);
				if (LiveErrors || LiveWarnings)
					return FText::Format(LOCTEXT("ActiveCounts","Row   ·   {0} errors   {1} warnings   ·   F7"), LiveErrors, LiveWarnings);
				return LOCTEXT("CheckNeeded","Validate all cultures");
			})
			.OnClicked_Lambda([this]()
			{
				if(!bValidated) RunValidation();
				else {ApplyPendingIssues(); bShowIssues=!bShowIssues;}
				return FReply::Handled();
			})
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox).Visibility_Lambda([this](){return PreviousView.IsSet()?EVisibility::Visible:EVisibility::Collapsed;})
			[Action(LOCTEXT("Return","←  Back to results"),[this](){RestoreView();})]
		]
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(10,0)
		[
			SNew(STextBlock).AutoWrapText(true)
			.ColorAndOpacity_Lambda([this](){return FSlateColor(LastError.IsEmpty()?Muted:Negative);})
			.Text_Lambda([this](){return FText::FromString(LastError.IsEmpty()?StatusNote:LastError);})
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(STextBlock).ColorAndOpacity(Muted)
			.Text_Lambda([this](){return IsDirty()?LOCTEXT("Dirty","Unsaved changes  ·  Ctrl+S"):LOCTEXT("Clean","Alt+↑ / ↓   Navigate");})
		]);
}

void SEELocalizationWorkbenchPanel::SaveUIState() const
{
	GConfig->SetString(TEXT("ExtendedLocalizationWorkbench"), TEXT("LastTarget"), *SelectedTarget, GEditorPerProjectIni);
	GConfig->SetString(TEXT("ExtendedLocalizationWorkbench"), TEXT("LastCulture"), *SelectedCulture, GEditorPerProjectIni);
}

void SEELocalizationWorkbenchPanel::RebuildNavigation()
{
	using namespace EELocSlate;
	NavBox->ClearChildren();
	if (NavigationRevision != EditRevision || NavigationCulture != SelectedCulture)
	{
		NavigationRevision = EditRevision;
		NavigationCulture = SelectedCulture;
		NamespaceTotals.Reset();
		CurrentTotals.Reset();
		ChangedCount = MarkedTotal = PendingTotal = 0;
		for (const auto& Entry : Session->GetEntries())
		{
			++NamespaceTotals.FindOrAdd(Entry->Namespace);
			MarkedTotal += !Bookmarks.IsEmpty() && Bookmarks.Contains(Entry->GetIdentity());
			ChangedCount += Changed(Entry, SelectedCulture);
			PendingTotal += EELocView::NeedsReview(*Entry, SelectedCulture, ReviewStore->Peek(*Entry, SelectedCulture));
			for (const auto& Pair : Entry->Translations)
				if (Pair.Value.State != EEELocEntryState::Missing && Pair.Value.State != EEELocEntryState::Stale)
					++CurrentTotals.FindOrAdd(Pair.Key);
		}
		NamespaceTotals.KeySort([](const FString& A, const FString& B){ return A < B; });
	}
	auto Group = [this](const FText& Name)
	{
		NavBox->AddSlot().AutoHeight().Padding(8,14,0,6)[EELocSlate::Caption(Name)];
	};
	auto Item = [this](EView Mode, const FText& Name, int32 Count, FString Space=FString())
	{
		const bool bActive = View==Mode && (Mode!=EView::Namespace || NamespaceFilter==Space);
		NavBox->AddSlot().AutoHeight().Padding(0,1)
		[
			Surface(bActive?Color(34,54,81):PanelColor,FMargin(0),
			SNew(SButton).ButtonStyle(FAppStyle::Get(),"SimpleButton").ContentPadding(FMargin(8,6))
			.OnClicked_Lambda([this,Mode,Space]()
			{
				if (FlushEditor())
				{
					ShowGrid(); ResetFilters(); View=Mode; NamespaceFilter=Space;
					if (Mode==EView::Issues)
					{
						bCurrentCultureOnly = true;
						RebuildIssueList();
						if (!bValidated) { RunValidation(); return FReply::Handled(); }
						bShowIssues = true;
					}
					RefreshFilteredEntries();
				}
				return FReply::Handled();
			})
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).Text(Name).ToolTipText(Name).ColorAndOpacity(bActive?Accent:FLinearColor::White).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
				+ SHorizontalBox::Slot().AutoWidth()[SNew(STextBlock).Text_Lambda([this,Mode,Count]()
				{
					if (Mode==EView::Changed)
						return FText::AsNumber(ChangedCount + int32(HasBufferedChange(SelectedEntry) && !Changed(SelectedEntry,SelectedCulture)));
					if (Mode==EView::Issues && bValidated)
						return FText::AsNumber(ProblemEntries.Num());
					return Count<0?FText::GetEmpty():FText::AsNumber(Count);
				}).ColorAndOpacity(Muted)]
			])
		];
	};
	Group(LOCTEXT("Workspace","WORKSPACE"));
	Item(EView::All,LOCTEXT("Everything","All strings"),Session->GetEntries().Num());
	Item(EView::Bookmarks,LOCTEXT("Marked","Bookmarks"),MarkedTotal);
	Item(EView::Issues,LOCTEXT("Problems","Issues"),bValidated ? ProblemEntries.Num() : -1);
	Item(EView::Changed,LOCTEXT("Changed","Changes"),ChangedCount);
	Item(EView::InReview,LOCTEXT("InReview","In review"),PendingTotal);
	Group(LOCTEXT("Coverage","LANGUAGE COVERAGE"));
	for (const FString& Culture : Session->GetForeignCultures())
	{
		const int32 Total=Session->GetEntries().Num();
		const int32 Current=CurrentTotals.FindRef(Culture);
		const float Ratio=Total>0?float(Current)/Total:0.f;
		NavBox->AddSlot().AutoHeight()
		[
			SNew(SButton).ButtonStyle(FAppStyle::Get(),"SimpleButton").ContentPadding(FMargin(8,5))
			.OnClicked_Lambda([this,Culture](){ShowGrid();SelectCulture(Culture);return FReply::Handled();})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).ToolTipText(CultureLabel(Culture)).Text(FText::FromString(FString::Printf(TEXT("%s   ·   %.0f%%"),*Culture,Ratio*100)))
					.ColorAndOpacity(Culture==SelectedCulture ? Accent : Muted)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0,4,0,0)
				[SNew(SBox).HeightOverride(4)[SNew(SProgressBar).Percent(Ratio).FillColorAndOpacity(Culture==SelectedCulture?Accent:Muted)]]
			]
		];
	}
	Group(LOCTEXT("Groups","NAMESPACES"));
	for(const auto& Pair:NamespaceTotals)
	{
		Item(EView::Namespace,Pair.Key.IsEmpty()?LOCTEXT("Default","(default)"):FText::FromString(Pair.Key),Pair.Value,Pair.Key);
	}
}

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeFilters()
{
	FMenuBuilder Menu(true, nullptr);
	TMap<EEELocEntryState,int32> StateTotals;
	TMap<EEELocReviewState,int32> ReviewTotals;
	TMap<FString,int32> OriginTotals;
	for (const auto& Entry : Session->GetEntries())
	{
		if (const auto* Cell=Entry->Translations.Find(SelectedCulture))
			++StateTotals.FindOrAdd(Cell->State);
		++ReviewTotals.FindOrAdd(ReviewStore->Peek(*Entry,SelectedCulture).State);
		++OriginTotals.FindOrAdd(Entry->SourceType);
	}
	auto Add = [this,&Menu](const FText& Label, int32 Count, bool bEnabled, TFunction<void()> Toggle)
	{
		Menu.AddMenuEntry(FText::Format(LOCTEXT("FilterTotals","{0}   ·   {1}"),Label,Count), FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateSPLambda(this,[this,Toggle]()
			{
				if (FlushEditor()) { Toggle(); RefreshFilteredEntries(); }
			}), FCanExecuteAction(), FIsActionChecked::CreateLambda([bEnabled](){return bEnabled;})),
			NAME_None, EUserInterfaceActionType::ToggleButton);
	};
	Menu.BeginSection("Content", LOCTEXT("ByStatus", "Translation status"));
	for (auto State : {EEELocEntryState::Missing, EEELocEntryState::Stale, EEELocEntryState::Identical, EEELocEntryState::Translated})
	{
		const bool bActive = StateFilter.IsSet() && StateFilter.GetValue()==State;
		Add(EELocSlate::StateName(State), StateTotals.FindRef(State), bActive,
			[this,bActive,State](){if (bActive) StateFilter.Reset(); else StateFilter = State;});
	}
	Menu.EndSection();
	Menu.BeginSection("Reviews", LOCTEXT("ByReview", "Review status"));
	for (auto State : {EEELocReviewState::None, EEELocReviewState::Draft, EEELocReviewState::MachineDraft, EEELocReviewState::HumanReviewed,
	                   EEELocReviewState::Locked, EEELocReviewState::NeedsContext, EEELocReviewState::NeedsNativeRewrite})
	{
		const bool bActive = ReviewFilter.IsSet() && ReviewFilter.GetValue()==State;
		Add(EELocSlate::ReviewName(State), ReviewTotals.FindRef(State), bActive,
			[this,bActive,State](){if (bActive) ReviewFilter.Reset(); else ReviewFilter = State;});
	}
	Menu.EndSection();
	Menu.BeginSection("Origin", LOCTEXT("ByOrigin", "Origin"));
	for (const FString& Type : {FString(TEXT("C++")), FString(TEXT("Asset")), FString(TEXT("Other"))})
	{
		Add(FText::FromString(Type), OriginTotals.FindRef(Type), SourceFilter==Type,
			[this,Type](){if (SourceFilter==Type) SourceFilter.Reset(); else SourceFilter = Type;});
	}
	Menu.EndSection();
	Menu.AddMenuEntry(LOCTEXT("Density", "Toggle compact rows"), FText::GetEmpty(), FSlateIcon(),
		FUIAction(FExecuteAction::CreateSPLambda(this,[this](){bCompact = !bCompact; EntryList->RebuildList();})));
	Menu.AddMenuEntry(LOCTEXT("Keys", "Show or hide keys"), FText::GetEmpty(), FSlateIcon(),
		FUIAction(FExecuteAction::CreateSPLambda(this,[this](){bShowKeys = !bShowKeys; EntryList->RebuildList();})));
	Menu.AddMenuEntry(LOCTEXT("Widths", "Reset pane widths"), FText::GetEmpty(), FSlateIcon(),
		FUIAction(FExecuteAction::CreateSPLambda(this,[this](){Widths[0]=0.15f; Widths[1]=0.54f; Widths[2]=0.31f;})));
	return Menu.MakeWidget();
}

void SEELocalizationWorkbenchPanel::ResetFilters()
{
	TGuardValue<bool> Guard(bLoading, true);
	View = EView::All;
	NamespaceFilter.Reset();
	StateFilter.Reset();
	ReviewFilter.Reset();
	SourceFilter.Reset();
	FilterText.Reset();
	SearchBox->SetText(FText::GetEmpty());
}

bool SEELocalizationWorkbenchPanel::Matches(const FEntry& Entry) const
{
	if ((View == EView::Namespace && Entry->Namespace != NamespaceFilter) ||
	    (View == EView::Bookmarks && !Bookmarks.Contains(Entry->GetIdentity())) ||
	    (View == EView::Changed && !Changed(Entry, SelectedCulture)) || (View == EView::Issues && !ProblemEntries.Contains(Entry.Get())) ||
	    (!SourceFilter.IsEmpty() && SourceFilter != Entry->SourceType))
		return false;
	const FEELocTranslation* Value = Entry->Translations.Find(SelectedCulture);
	if (StateFilter.IsSet() && (!Value || Value->State != StateFilter.GetValue()))
		return false;
	if (View == EView::InReview && !EELocView::NeedsReview(*Entry,SelectedCulture,ReviewStore->Peek(*Entry,SelectedCulture)))
		return false;
	if (ReviewFilter.IsSet() && ReviewStore->Peek(*Entry, SelectedCulture).State != ReviewFilter.GetValue())
		return false;
	return FilterText.IsEmpty() || Entry->Namespace.Contains(FilterText) || Entry->Key.Contains(FilterText) ||
	       Entry->SourceText.Contains(FilterText) || Entry->SourceLocation.Contains(FilterText) || (Value && Value->Text.Contains(FilterText)) ||
	       (FilterText.Contains(TEXT(".")) && (Entry->Namespace + TEXT(".") + Entry->Key).Contains(FilterText)) ||
	       Entry->SourceLocations.ContainsByPredicate([this](const FString& Path){ return Path.Contains(FilterText); }) ||
	       ReviewStore->Peek(*Entry,SelectedCulture).Comments.ContainsByPredicate(
			[this](const FString& Note){return Note.Contains(FilterText);});
}

void SEELocalizationWorkbenchPanel::RefreshFilteredEntries(bool bPreserve)
{
	TGuardValue<bool> Guard(bLoading, true);
	ApplyPendingIssues();
	FilteredEntries.Reset();
	for (const FEntry& Entry : Session->GetEntries())
	{
		if (Matches(Entry))
			FilteredEntries.Add(Entry);
	}
	if (SortColumn != INDEX_NONE && !SelectedCulture.IsEmpty())
	{
		FilteredEntries.StableSort(
		    [this](const FEntry& A, const FEntry& B)
		    {
			    const auto& Left = A->Translations.FindChecked(SelectedCulture);
			    const auto& Right = B->Translations.FindChecked(SelectedCulture);
			    const int32 Order = SortColumn == 0   ? A->SourceText.Compare(B->SourceText)
				                    : SortColumn == 1 ? Left.Text.Compare(Right.Text)
				                                      : int32(Left.State) - int32(Right.State);
			    return bAscending ? Order < 0 : Order > 0;
		    });
	}
	const bool bKeep = bPreserve && SelectedEntry.IsValid() && FilteredEntries.Contains(SelectedEntry);
	EntryList->ClearSelection();
	SelectedEntry = bKeep ? SelectedEntry : FilteredEntries.IsEmpty() ? FEntry() : FilteredEntries[0];
	EntryList->RebuildList();
	if (SelectedEntry)
	{
		EntryList->SetSelection(SelectedEntry);
		EntryList->RequestScrollIntoView(SelectedEntry);
	}
	LoadEditor();
	RebuildNavigation();
}

void SEELocalizationWorkbenchPanel::SelectCulture(const FString& Culture)
{
	if (!Session->GetForeignCultures().Contains(Culture) || !FlushEditor())
		return;
	CancelDrafts();
	SelectedCulture = Culture;
	RebuildIssueList();
	if (CompareCulture == Culture)
		CompareCulture.Reset();
	ResetFilters();
	SaveUIState();
	RefreshFilteredEntries();
}

void SEELocalizationWorkbenchPanel::OpenTarget(const FString& Target)
{
	if (bBusy || !ResolvePendingChanges())
		return;
	auto Candidate = MakeShared<FEELocalizationSession>();
	auto Reviews = MakeShared<FEELocReviewStore>();
	const auto NextState = EELocSetup::DetectState(Target);
	FString Error;
	if (NextState == EELocSetup::EEESetupState::Ready && (!Candidate->Open(Target, Error) || !Reviews->Load(*Candidate, Error)))
	{
		Report(Error, true);
		return;
	}
	TGuardValue<bool> Guard(bLoading, true);
	CancelDrafts();
	ClearAutosave();
	PreviousView.Reset();
	SetupState = NextState;
	if (NextState == EELocSetup::EEESetupState::NoCultures)
	{
		if (const auto* Existing = EELocPipeline::FindGameTarget(Target))
		{
			const auto& Settings = Existing->Settings;
			if (Settings.SupportedCulturesStatistics.IsValidIndex(Settings.NativeCultureIndex))
				SetupNativeCulture = Settings.SupportedCulturesStatistics[Settings.NativeCultureIndex].CultureName;
		}
	}
	SetupTargetName = Target;
	FString LastCulture;
	GConfig->GetString(TEXT("ExtendedLocalizationWorkbench"), TEXT("LastCulture"), LastCulture, GEditorPerProjectIni);
	InstallSession(Candidate, Reviews, Target, LastCulture);
	ContextAsset.Reset();
	PseudoType = EEELocPseudoType::None;
	InvalidateIssues();
	ResetFilters();
	TArray<FString> Saved;
	GConfig->GetArray(TEXT("ExtendedLocalizationWorkbench"), *(TEXT("Bookmarks.") + Target), Saved, GEditorPerProjectIni);
	Bookmarks.Reset();
	for (const FString& Id : Saved)
		Bookmarks.Add(Id);
	SaveUIState();
	bOfferRecovery = Session->IsOpen();
	Report(Reviews->GetMigrationNotice());
	RefreshFilteredEntries(false);
}

void SEELocalizationWorkbenchPanel::BookmarkSelection()
{
	if (!FlushEditor())
		return;
	for (const auto& Entry : EntryList->GetSelectedItems())
	{
		const auto Id = Entry->GetIdentity();
		if (Bookmarks.Contains(Id))
			Bookmarks.Remove(Id);
		else
			Bookmarks.Add(Id);
	}
	NavigationRevision = MAX_uint64;
	GConfig->SetArray(TEXT("ExtendedLocalizationWorkbench"), *(TEXT("Bookmarks.") + SelectedTarget), Bookmarks.Array(), GEditorPerProjectIni);
	RefreshFilteredEntries();
}

void SEELocalizationWorkbenchPanel::RefreshSetupState()
{
	const FString TargetName = SelectedTarget.IsEmpty() ? SetupTargetName : SelectedTarget;
	SetupState = EELocSetup::DetectState(TargetName);

	if (SetupState == EELocSetup::EEESetupState::Ready)
	{
		OpenTarget(TargetName);
	}
}

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeSetupPanel()
{
	auto MakeStepVisibility = [this](const EELocSetup::EEESetupState State)
	{
		return TAttribute<EVisibility>::CreateLambda([this, State]()
		{
			return SetupState == State ? EVisibility::Visible : EVisibility::Collapsed;
		});
	};

	return SNew(SBox)
		.WidthOverride(640.0f)
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("SetupTitle", "Localization Setup"))
				.Font(FAppStyle::GetFontStyle("HeadingExtraSmall"))
			]

			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 12.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { return EELocSetup::DescribeState(SetupState); })
				.AutoWrapText(true)
			]

			// Step 1: create target
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				.Visibility(MakeStepVisibility(EELocSetup::EEESetupState::NoTargets))

				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(STextBlock).Text(LOCTEXT("TargetNameLabel", "Target name"))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(160.0f)
					[
						SNew(SEditableTextBox)
						.Text_Lambda([this]() { return FText::FromString(SetupTargetName); })
						.OnTextChanged_Lambda([this](const FText& NewText) { SetupTargetName = NewText.ToString(); })
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f)
				[
					SNew(SButton)
					.Text(LOCTEXT("CreateTarget", "Create Target"))
					.OnClicked_Lambda([this]()
					{
						FString Error;
						if (EELocSetup::CreateGameTarget(SetupTargetName, Error))
						{
							TargetOptions.Add(MakeShared<FString>(SetupTargetName));
							SelectedTarget = SetupTargetName;
							if (SetupTargetName != TEXT("Game"))
							{
								StatusNote = TEXT("Note: targets not named 'Game' need a LocalizationPaths entry in DefaultGame.ini ([Internationalization] +LocalizationPaths=%GAMEDIR%Content/Localization/") + SetupTargetName + TEXT(") to load at runtime.");
							}
							RefreshSetupState();
						}
						else
						{
							LastError = Error;
						}
						return FReply::Handled();
					})
				]
			]

			// Step 2: cultures
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SVerticalBox)
				.Visibility(MakeStepVisibility(EELocSetup::EEESetupState::NoCultures))

				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(STextBlock).Text(LOCTEXT("NativeCultureLabel", "Native culture (source language)"))
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SBox).WidthOverride(80.0f)
						[
							SNew(SEditableTextBox)
							.Text_Lambda([this]() { return FText::FromString(SetupNativeCulture); })
							.OnTextChanged_Lambda([this](const FText& NewText) { SetupNativeCulture = NewText.ToString(); })
						]
					]
				]

				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(STextBlock).Text(LOCTEXT("ForeignCulturesLabel", "Translate into (comma-separated, e.g. tr, de, fr)"))
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SBox).WidthOverride(200.0f)
						[
							SNew(SEditableTextBox)
							.Text_Lambda([this]() { return FText::FromString(SetupForeignCultures); })
							.OnTextChanged_Lambda([this](const FText& NewText) { SetupForeignCultures = NewText.ToString(); })
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f)
					[
						SNew(SButton)
						.Text(LOCTEXT("ConfigureCultures", "Configure Cultures"))
						.OnClicked_Lambda([this]()
						{
							TArray<FString> Foreign;
							SetupForeignCultures.ParseIntoArray(Foreign, TEXT(","));

							FString Error;
							if (EELocSetup::ConfigureCultures(SetupTargetName, SetupNativeCulture, Foreign, Error))
							{
								RefreshSetupState();
							}
							else
							{
								LastError = Error;
							}
							return FReply::Handled();
						})
					]
				]
			]

			// Step 3: gather paths
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SVerticalBox)
				.Visibility(MakeStepVisibility(EELocSetup::EEESetupState::NoGatherPaths))

				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
				[
					SNew(SCheckBox)
					.IsChecked_Lambda([this]() { return bSetupGatherSource ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState) { bSetupGatherSource = NewState == ECheckBoxState::Checked; })
					[
						SNew(STextBlock).Text(LOCTEXT("GatherSource", "Gather C++ source (Source/ — LOCTEXT, NSLOCTEXT)"))
					]
				]

				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
				[
					SNew(SCheckBox)
					.IsChecked_Lambda([this]() { return bSetupGatherContent ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState) { bSetupGatherContent = NewState == ECheckBoxState::Checked; })
					[
						SNew(STextBlock).Text(LOCTEXT("GatherContent", "Gather assets (Content/* — widgets, DataTables, StringTables)"))
					]
				]

				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f)
				[
					SNew(SBox).HAlign(HAlign_Left)
					[
						SNew(SButton)
						.Text(LOCTEXT("AddGatherPaths", "Add Gather Paths"))
						.OnClicked_Lambda([this]()
						{
							FString Error;
							if (EELocSetup::AddDefaultGatherPaths(SetupTargetName, bSetupGatherSource, bSetupGatherContent, Error))
							{
								RefreshSetupState();
							}
							else
							{
								LastError = Error;
							}
							return FReply::Handled();
						})
					]
				]
			]

			// Step 4: first gather
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox)
				.Visibility(MakeStepVisibility(EELocSetup::EEESetupState::NeverGathered))
				.HAlign(HAlign_Left)
				[
					SNew(SButton)
					.Text(LOCTEXT("RunFirstGather", "Run First Gather + Compile"))
					.OnClicked_Lambda([this]()
					{
						const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(AsShared());
						if (!Window.IsValid())
						{
							return FReply::Handled();
						}

						EELocPipeline::FOperationScope Scope(SetupTargetName);
						if (!Scope) return FReply::Handled();
						const bool bGathered = EELocPipeline::Gather(SetupTargetName, Window.ToSharedRef());
						const bool bCompiled = bGathered && EELocPipeline::Compile(SetupTargetName, Window.ToSharedRef());
						TArray<FString> Cultures, Outputs;
						FEELocalizationSession First;
						FString Error;
						bool bVerified = bCompiled && First.Open(SetupTargetName, Error, false);
						if (bVerified)
						{
							Cultures = First.GetForeignCultures();
							for (const auto& Language : Cultures)
							{
								const FString File = First.GetTargetDirectory() / Language / (SetupTargetName + TEXT(".locres"));
								if (IFileManager::Get().FileSize(*File) <= 0) bVerified = false;
								else Outputs.Add(File);
							}
						}
						const FString Log = EELocPipeline::RecordOperation(SetupTargetName, TEXT("FirstGatherAndCompile"), Cultures, Outputs,
							bVerified, bGathered ? TEXT("Gather complete") : TEXT("Gather cancelled or failed"));
						if (bVerified)
						{
							StatusNote = TEXT("First gather and compile complete. ") + Log;
							RefreshSetupState();
						}
						else
						{
							LastError = (bGathered ? FString(TEXT("Gather succeeded, but compilation could not be verified. ")) :
								FString(TEXT("Gather failed or was cancelled. "))) + Error + TEXT(" ") + Log;
						}
						return FReply::Handled();
					})
				]
			]

			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { return FText::FromString(LastError.IsEmpty() ? StatusNote : TEXT("Error: ") + LastError); })
				.AutoWrapText(true)
				.ColorAndOpacity_Lambda([this]() { return FSlateColor(LastError.IsEmpty() ? FLinearColor(0.7f, 0.9f, 0.7f) : FLinearColor(1.0f, 0.4f, 0.4f)); })
			]
		];
}

#undef LOCTEXT_NAMESPACE
#endif
