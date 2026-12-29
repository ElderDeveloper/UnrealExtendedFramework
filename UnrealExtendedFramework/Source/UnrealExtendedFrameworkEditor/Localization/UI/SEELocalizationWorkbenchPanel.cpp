// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"

#if WITH_EDITOR
#include "EELocSlate.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Localization/Pipeline/EELocPipeline.h"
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
}

void SEELocalizationWorkbenchPanel::Construct(const FArguments& InArgs)
{
	using namespace EELocSlate;
	Session = MakeShared<FEELocalizationSession>();
	ReviewStore = MakeShared<FEELocReviewStore>();
	TArray<FString> Names;
	FEELocalizationSession::GetAvailableTargets(Names);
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
			SNew(STextBlock).Text(LOCTEXT("Brand","Localization Workbench")).Font(FAppStyle::GetFontStyle("BoldFont"))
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
			.ButtonContent()[SNew(STextBlock).Text_Lambda([this](){return SelectedTarget.IsEmpty()? LOCTEXT("Target","Target") : FText::FromString(SelectedTarget);})]
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(12,0,4,0).VAlign(VAlign_Center)
		[
			SNew(STextBlock).ColorAndOpacity(Muted).Text_Lambda([this](){return FText::FromString(Session->IsOpen()? Session->GetNativeCulture()+TEXT("  →") : FString());})
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SComboButton).IsEnabled_Lambda([this](){return Session->IsOpen();})
			.OnGetMenuContent_Lambda([this](){return MakeCultureMenu(false);})
			.ButtonContent()[SNew(STextBlock).Text_Lambda([this](){return FText::FromString(SelectedCulture);})]
		]
		+ SHorizontalBox::Slot().FillWidth(1)[SNullWidget::NullWidget]
		+ SHorizontalBox::Slot().AutoWidth().Padding(4,0)
		[
			SNew(SButton).ButtonStyle(FAppStyle::Get(),"SimpleButton")
			.Text(LOCTEXT("Check","Validate  ·  F7")).IsEnabled_Lambda([this](){return Session->IsOpen();})
			.OnClicked_Lambda([this](){RunValidation();return FReply::Handled();})
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(4,0)
		[
			SNew(SComboButton).OnGetMenuContent(this,&SEELocalizationWorkbenchPanel::MakePipelineMenu)
			.ButtonContent()[SNew(STextBlock).Text(LOCTEXT("Actions","Actions"))]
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

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeWorkspace()
{
	using namespace EELocSlate;
	return SNew(SSplitter).PhysicalSplitterHandleSize(2).HitDetectionSplitterHandleSize(7)
		+ SSplitter::Slot().Value(0.15f).MinSize(135)
		[
			Surface(PanelColor, FMargin(8,10), SNew(SScrollBox)
				+ SScrollBox::Slot()[SAssignNew(NavBox,SVerticalBox)])
		]
		+ SSplitter::Slot().Value(0.54f).MinSize(290)[Surface(CanvasColor,FMargin(0),MakeGrid())]
		+ SSplitter::Slot().Value(0.31f).MinSize(300)[Surface(PanelColor,FMargin(0),MakeInspector())];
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
					if (!bLoading && FlushEditor()) {FilterText = Value.ToString(); RefreshFilteredEntries();}
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(6,0,0,0)
			[
				SNew(SComboButton).OnGetMenuContent(this,&SEELocalizationWorkbenchPanel::MakeFilters)
				.ButtonContent()[SNew(STextBlock).Text_Lambda([this]()
				{
					if(StateFilter.IsSet())return StateName(StateFilter.GetValue());
					if(ReviewFilter.IsSet())return FText::FromString(FEELocReviewStore::ReviewStateToString(ReviewFilter.GetValue()));
					return SourceFilter.IsEmpty()? LOCTEXT("Filters","Filters") : FText::FromString(SourceFilter);
				})]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[Action(LOCTEXT("Clear","Reset"),[this](){if(FlushEditor()){SortColumn=INDEX_NONE;ResetFilters();RefreshFilteredEntries();}})]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			Surface(BarColor,FMargin(12,7), SNew(SHorizontalBox)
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
				if (SelectedEntry == Entry) { FSlateApplication::Get().SetKeyboardFocus(Editor,EFocusCause::SetDirectly); }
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
	const FEELocReviewRecord ReviewRecord = ReviewStore->GetRecord(*Entry,SelectedCulture);
	const bool bReviewed = ReviewRecord.IsApproved(*Entry,SelectedCulture);
	const bool bPending = Changed(Entry,SelectedCulture);
	const bool bFlag = Bookmarks.Contains(Entry->GetIdentity());
	const bool bAttention = Value.State == EEELocEntryState::Missing || Value.State == EEELocEntryState::Stale;
	const FLinearColor Tint = bAttention ? (Value.State==EEELocEntryState::Missing?Negative:Warning) :
		(bReviewed ? Positive : (ReviewRecord.State==EEELocReviewState::MachineDraft ? FLinearColor(0.68f,0.5f,1.f) : Accent));
	const FString Label = ReviewRecord.State==EEELocReviewState::HumanReviewed && !bReviewed ? FString(TEXT("Recheck")) : bAttention || ReviewRecord.State == EEELocReviewState::None ? StateName(Value.State).ToString() :
		FEELocReviewStore::ReviewStateToString(ReviewRecord.State);
	const FString Identity = FString(bFlag ? TEXT("★  ") : TEXT("")) + (bPending ? TEXT("•  ") : TEXT("")) + Entry->Namespace + TEXT(".") + Entry->Key;
	return SNew(STableRow<FEntry>,Owner).Padding(FMargin(12,bCompact ? 4.f : 10.f))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).Padding(0,0,6,0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(FText::FromString(SingleLine(Entry->SourceText))).Font(FAppStyle::GetFontStyle("NormalFontBold"))
				.ToolTipText(FText::FromString(Entry->SourceText)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,3,0,0)
			[
				SNew(STextBlock).Text(FText::FromString(Identity)).Font(FAppStyle::GetFontStyle("SmallFont"))
				.ColorAndOpacity(bFlag ? Warning : Muted).ToolTipText(FText::FromString(Entry->SourceLocation)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			]
		]
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,6,0)
		[
			SNew(STextBlock).Text(FText::FromString(Value.Text.IsEmpty()? FString(TEXT("—")) : SingleLine(Value.Text)))
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis).ToolTipText(FText::FromString(Value.Text))
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(110)
			[
				Surface(Tint*0.12f + FLinearColor(0,0,0,0.88f),FMargin(6,3),
				SNew(STextBlock).Text(FText::FromString(Label)).ColorAndOpacity(Tint).Font(FAppStyle::GetFontStyle("SmallFontBold"))
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.ToolTipText(FText::FromString(StateName(Value.State).ToString()+TEXT(" · ")+FEELocReviewStore::ReviewStateToString(ReviewRecord.State))))
			]
		]
	];
}

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeStatus()
{
	using namespace EELocSlate;
	return Surface(BarColor,FMargin(10,3),SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SButton).ButtonStyle(FAppStyle::Get(),"SimpleButton")
			.Text_Lambda([this](){return bValidated?FText::Format(LOCTEXT("Counts","{0} errors    {1} warnings"),ErrorCount,Issues.Num()-ErrorCount) : LOCTEXT("CheckNeeded","Validate all cultures");})
			.OnClicked_Lambda([this](){if(!bValidated)RunValidation();else bShowIssues=!bShowIssues;return FReply::Handled();})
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
	TMap<FString,int32> Counts;
	int32 Marked = 0;
	ChangedCount = 0;
	for (const auto& Entry: Session->GetEntries())
	{
		++Counts.FindOrAdd(Entry->Namespace);
		Marked += Bookmarks.Contains(Entry->GetIdentity());
		ChangedCount += Changed(Entry,SelectedCulture);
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
					ResetFilters(); View=Mode; NamespaceFilter=Space;
					if (Mode==EView::Issues && !bValidated) RunValidation();
					else RefreshFilteredEntries();
				}
				return FReply::Handled();
			})
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).Text(Name).ToolTipText(Name).ColorAndOpacity(bActive?Accent:FLinearColor::White).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
				+ SHorizontalBox::Slot().AutoWidth()[SNew(STextBlock).Text(Count<0?FText::GetEmpty():FText::AsNumber(Count)).ColorAndOpacity(Muted)]
			])
		];
	};
	Group(LOCTEXT("Workspace","WORKSPACE"));
	Item(EView::All,LOCTEXT("Everything","All strings"),Session->GetEntries().Num());
	Item(EView::Bookmarks,LOCTEXT("Marked","Bookmarks"),Marked);
	Item(EView::Issues,LOCTEXT("Problems","Issues"),bValidated ? ProblemEntries.Num() : -1);
	Item(EView::Changed,LOCTEXT("Changed","Changes"),ChangedCount);
	Group(LOCTEXT("Coverage","LANGUAGE COVERAGE"));
	for (const FString& Culture : Session->GetForeignCultures())
	{
		const int32 Total=Session->GetEntries().Num();
		const int32 Current=Total-Session->CountState(Culture,EEELocEntryState::Missing)-Session->CountState(Culture,EEELocEntryState::Stale);
		const float Ratio=Total>0?float(Current)/Total:0.f;
		NavBox->AddSlot().AutoHeight()
		[
			SNew(SButton).ButtonStyle(FAppStyle::Get(),"SimpleButton").ContentPadding(FMargin(8,5))
			.OnClicked_Lambda([this,Culture](){SelectCulture(Culture);return FReply::Handled();})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("%s   ·   %.0f%%"),*Culture,Ratio*100)))
					.ColorAndOpacity(Culture==SelectedCulture ? Accent : Muted)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0,4,0,0)
				[SNew(SBox).HeightOverride(4)[SNew(SProgressBar).Percent(Ratio).FillColorAndOpacity(Culture==SelectedCulture?Accent:Muted)]]
			]
		];
	}
	Group(LOCTEXT("Groups","NAMESPACES"));
	Counts.KeySort([](const FString& A,const FString& B){return A<B;});
	for(const auto& Pair:Counts)
	{
		Item(EView::Namespace,Pair.Key.IsEmpty()?LOCTEXT("Default","(default)"):FText::FromString(Pair.Key),Pair.Value,Pair.Key);
	}
}

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeFilters()
{
	FMenuBuilder Menu(true, nullptr);
	Menu.BeginSection("Content", LOCTEXT("ByStatus", "Translation status"));
	for (EEELocEntryState State :
	     {EEELocEntryState::Missing, EEELocEntryState::Stale, EEELocEntryState::Identical, EEELocEntryState::Translated})
	{
		Menu.AddMenuEntry(EELocSlate::StateName(State), FText::GetEmpty(), FSlateIcon(),
		                  FUIAction(FExecuteAction::CreateSPLambda(this,
		                                                           [this, State]()
		                                                           {
			                                                           if (FlushEditor())
			                                                           {
				                                                           StateFilter = State;
				                                                           ReviewFilter.Reset();
				                                                           SourceFilter.Reset();
				                                                           RefreshFilteredEntries();
			                                                           }
		                                                           })));
	}
	Menu.EndSection();
	Menu.BeginSection("Reviews", LOCTEXT("ByReview", "Review status"));
	for (auto State : {EEELocReviewState::None, EEELocReviewState::Draft, EEELocReviewState::MachineDraft, EEELocReviewState::HumanReviewed,
	                   EEELocReviewState::Locked, EEELocReviewState::NeedsContext, EEELocReviewState::NeedsNativeRewrite})
	{
		Menu.AddMenuEntry(FText::FromString(FEELocReviewStore::ReviewStateToString(State)), FText::GetEmpty(), FSlateIcon(),
		                  FUIAction(FExecuteAction::CreateSPLambda(this,
		                                                           [this, State]()
		                                                           {
			                                                           if (FlushEditor())
			                                                           {
				                                                           ReviewFilter = State;
				                                                           StateFilter.Reset();
				                                                           SourceFilter.Reset();
				                                                           RefreshFilteredEntries();
			                                                           }
		                                                           })));
	}
	Menu.EndSection();
	Menu.BeginSection("Origin", LOCTEXT("ByOrigin", "Origin"));
	for (const FString& Type : {FString(TEXT("C++")), FString(TEXT("Asset")), FString(TEXT("Other"))})
	{
		Menu.AddMenuEntry(FText::FromString(Type), FText::GetEmpty(), FSlateIcon(),
		                  FUIAction(FExecuteAction::CreateSPLambda(this,
		                                                           [this, Type]()
		                                                           {
			                                                           if (FlushEditor())
			                                                           {
				                                                           SourceFilter = Type;
				                                                           StateFilter.Reset();
				                                                           ReviewFilter.Reset();
				                                                           RefreshFilteredEntries();
			                                                           }
		                                                           })));
	}
	Menu.EndSection();
	Menu.AddMenuEntry(LOCTEXT("Density", "Toggle compact rows"), FText::GetEmpty(), FSlateIcon(),
	                  FUIAction(FExecuteAction::CreateSPLambda(this,
	                                                           [this]()
	                                                           {
		                                                           bCompact = !bCompact;
		                                                           EntryList->RebuildList();
	                                                           })));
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
	if (ReviewFilter.IsSet() && ReviewStore->GetRecord(*Entry, SelectedCulture).State != ReviewFilter.GetValue())
		return false;
	return FilterText.IsEmpty() || Entry->Namespace.Contains(FilterText) || Entry->Key.Contains(FilterText) ||
	       Entry->SourceText.Contains(FilterText) || Entry->SourceLocation.Contains(FilterText) || (Value && Value->Text.Contains(FilterText)) ||
	       (Entry->Namespace + TEXT(".") + Entry->Key).Contains(FilterText);
}

void SEELocalizationWorkbenchPanel::RefreshFilteredEntries(bool bPreserve)
{
	TGuardValue<bool> Guard(bLoading, true);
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
	SelectedTarget = SetupTargetName = Target;
	Session = Candidate;
	ReviewStore = Reviews;
	History.Reset();
	SelectedEntry.Reset();
	ContextAsset.Reset();
	CompareCulture.Reset();
	PseudoType = EEELocPseudoType::None;
	InvalidateIssues();
	ResetFilters();
	GConfig->GetString(TEXT("ExtendedLocalizationWorkbench"), TEXT("LastCulture"), SelectedCulture, GEditorPerProjectIni);
	const auto& Cultures = Session->GetForeignCultures();
	if (!Cultures.Contains(SelectedCulture))
		SelectedCulture = Cultures.IsEmpty() ? FString() : Cultures[0];
	TArray<FString> Saved;
	GConfig->GetArray(TEXT("ExtendedLocalizationWorkbench"), *(TEXT("Bookmarks.") + Target), Saved, GEditorPerProjectIni);
	Bookmarks.Reset();
	for (const FString& Id : Saved)
		Bookmarks.Add(Id);
	SaveUIState();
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

						if (EELocPipeline::Gather(SetupTargetName, Window.ToSharedRef()))
						{
							if (!EELocPipeline::Compile(SetupTargetName, Window.ToSharedRef()))
							{
								LastError = TEXT("Gather succeeded, but compile failed. Retry after checking the Output Log.");
								return FReply::Handled();
							}
							StatusNote = TEXT("First gather complete. Welcome to the workbench!");
							RefreshSetupState();
						}
						else
						{
							LastError = TEXT("Gather failed or was cancelled — see the Output Log for the commandlet report.");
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
