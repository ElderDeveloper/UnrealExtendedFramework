// Copyright Moon Punch Games. All Rights Reserved.
#include "EELocProposals.h"

#if WITH_EDITOR
#include "EELocSlate.h"
#include "Misc/MessageDialog.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/STableRow.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "EELocProposals"

namespace EELocProposals
{
	using FItem = TSharedPtr<FRow>;

	// Bind list delegates to the view's lifetime. Modal destruction can be deferred by Slate.
	class SReview : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SReview) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, TSharedRef<SWindow> InWindow, const FString& Summary, const TArray<FRow>& Rows, bool bSingleChoice)
		{
			using namespace EELocSlate;
			Window = InWindow;
			bSingle = bSingleChoice;
			for (const FRow& Row : Rows)
			{
				auto Item = MakeShared<FRow>(Row);
				Item->bSelected &= !Item->bBlocked && !Item->bConflict && !bSingle;
				Item->Result = Item->Incoming;
				Item->bManual = false;
				Items.Add(Item);
			}
			Filter();
			ChildSlot
			[
				Surface(CanvasColor, FMargin(16), SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(4,0,4,12)
					[SNew(STextBlock).Text(FText::FromString(Summary)).AutoWrapText(true)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1)
						[SNew(SSearchBox).HintText(LOCTEXT("Find", "Filter by key, source or translation"))
							.OnTextChanged_Lambda([this](const FText& Text){ Query = Text.ToString(); Filter(); })]
						+ SHorizontalBox::Slot().AutoWidth().Padding(12,0,0,0)
						[
							SNew(SCheckBox).OnCheckStateChanged_Lambda([this](ECheckBoxState State)
							{
								bAttention = State == ECheckBoxState::Checked;
								Filter();
							}) [Caption(LOCTEXT("Attention", "Conflicts and skipped"))]
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(6,0)
						[
							SNew(SHorizontalBox).Visibility(bSingle ? EVisibility::Collapsed : EVisibility::Visible)
							+ SHorizontalBox::Slot().AutoWidth()
							[Action(LOCTEXT("All","Select visible safe rows"), [this](){ SelectVisible(true); })]
							+ SHorizontalBox::Slot().AutoWidth()
							[Action(LOCTEXT("None","Clear visible"), [this](){ SelectVisible(false); })]
						]
					]
					+ SVerticalBox::Slot().FillHeight(1)
					[
						SAssignNew(List,SListView<FItem>).SelectionMode(ESelectionMode::None).ListItemsSource(&Visible)
							.OnGenerateRow(this, &SReview::BuildRow)
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0,12,0,0)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
						[SNew(STextBlock).Text_Lambda([this](){ return Counts; }).ColorAndOpacity(Muted)]
						+ SHorizontalBox::Slot().AutoWidth().Padding(6,0)
						[Action(LOCTEXT("Cancel","Cancel"), [this](){ Close(false); })]
						+ SHorizontalBox::Slot().AutoWidth()
						[Action(LOCTEXT("Accept","Apply selection"), [this](){ Close(true); }, true)]
					])
			];
		}

		bool ReadBack(TArray<FRow>& Rows)
		{
			if (!bAccepted) return false;
			for (int32 I = 0; I < Items.Num(); ++I) Rows[I] = *Items[I];
			return true;
		}

	private:
		void Close(bool bOK)
		{
			if (bOK)
			{
				for (const auto& Item : Items)
				{
					if (!Item->bSelected || Item->bBlocked || !Item->bManual || !Item->ValidateManual) continue;
					const FString Error = Item->ValidateManual(Item->Result);
					if (Error.IsEmpty()) continue;
					FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Item->Key + TEXT("\n") + Error));
					if (Visible.Contains(Item)) List->RequestScrollIntoView(Item);
					return;
				}
			}
			bAccepted = bOK;
			if (auto W = Window.Pin()) W->RequestDestroyWindow();
		}

		void UpdateCounts()
		{
			int32 Selected = 0, Blocked = 0;
			for (const auto& Item : Items)
			{
				Selected += Item->bSelected;
				Blocked += Item->bBlocked;
			}
			Counts = FText::Format(LOCTEXT("Summary","{0} of {1} visible   ·   {2} selected in total   ·   {3} skipped"),
				Visible.Num(), Items.Num(), Selected, Blocked);
		}

		void Filter()
		{
			Visible.Reset();
			for (const auto& Item : Items)
			{
				if (bAttention && !Item->bBlocked && !Item->bConflict) continue;
				if (!Query.IsEmpty() && !Item->Key.Contains(Query) && !Item->Source.Contains(Query) &&
					!Item->Local.Contains(Query) && !Item->Incoming.Contains(Query) && !Item->Reason.Contains(Query)) continue;
				Visible.Add(Item);
			}
			if (List) List->RequestListRefresh();
			UpdateCounts();
		}

		void SelectVisible(bool bCheck)
		{
			for (auto& Item : Visible)
				if (!bCheck || (!Item->bBlocked && !Item->bConflict)) Item->bSelected = bCheck;
			UpdateCounts();
		}

		void Select(const FItem& Item, bool bCheck)
		{
			if (Item->bBlocked) return;
			if (bSingle && bCheck)
				for (const auto& Other : Items) Other->bSelected = false;
			Item->bSelected = bCheck;
			UpdateCounts();
		}

		TSharedRef<ITableRow> BuildRow(FItem Item, const TSharedRef<STableViewBase>& Owner)
		{
			using namespace EELocSlate;
			const auto Body = SNew(SVerticalBox);
			auto Line = [&Body](const FText& Label, const FString& Text, FLinearColor Tint)
			{
				Body->AddSlot().AutoHeight().Padding(0,2)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(0.17f) [Caption(Label, Tint)]
					+ SHorizontalBox::Slot().FillWidth(0.83f)
					[SNew(STextBlock).Text(FText::FromString(Text)).ColorAndOpacity(Tint).AutoWrapText(true)]
				];
			};
			Body->AddSlot().AutoHeight()
			[
				SNew(SCheckBox).IsEnabled(!Item->bBlocked)
				.IsChecked_Lambda([Item](){return Item->bSelected ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;})
				.OnCheckStateChanged_Lambda([this, Item](ECheckBoxState State){Select(Item, State == ECheckBoxState::Checked);})
				[
					SNew(STextBlock).Text(FText::FromString(Item->Culture + TEXT("    ") + Item->Key))
					.Font(FAppStyle::GetFontStyle("NormalFontBold")).AutoWrapText(true)
				]
			];
			if (!Item->Reason.IsEmpty()) Line(Item->bBlocked ? LOCTEXT("Skipped","Skipped") : LOCTEXT("Details","Details"),
				Item->Reason, Item->bBlocked ? Negative : Item->bConflict ? Warning : Accent);
			if (!Item->Source.IsEmpty()) Line(LOCTEXT("Source","Source"), Item->Source, Muted);
			if (Item->bConflict || !Item->Base.IsEmpty()) Line(LOCTEXT("Base","Base"), Item->Base, Muted);
			if (Item->bConflict || !Item->Local.IsEmpty()) Line(LOCTEXT("Local","Local"), Item->Local, FLinearColor::White);
			Line(LOCTEXT("Incoming","Incoming"), Item->Incoming, Item->bBlocked ? Muted : Positive);

			if (Item->bConflict && !Item->bBlocked)
			{
				const auto Choices = SNew(SHorizontalBox);
				auto Choose = [this,Item,&Choices](const FText& Label, bool bTake, bool bMerge)
				{
					Choices->AddSlot().AutoWidth().Padding(0,3,16,3)
					[
						SNew(SCheckBox)
						.IsChecked_Lambda([Item,bTake,bMerge]()
						{
							return Item->bSelected == bTake && (!bTake || Item->bManual == bMerge)
								? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
						})
						.OnCheckStateChanged_Lambda([this,Item,bTake,bMerge](ECheckBoxState)
						{
							Item->bManual = bMerge;
							Item->Result = bMerge && Item->ManualText.IsSet() ? Item->ManualText.GetValue() : Item->Incoming;
							Select(Item, bTake);
							List->RebuildList();
						}) [Caption(Label)]
					];
				};
				Choose(LOCTEXT("Keep","Keep local"), false, false);
				Choose(LOCTEXT("Take","Use incoming"), true, false);
				if (Item->bAllowManual) Choose(LOCTEXT("Merge","Merge manually"), true, true);
				Body->AddSlot().AutoHeight()[Choices];
				if (Item->bManual)
				{
					Body->AddSlot().AutoHeight()
					[
						SNew(SMultiLineEditableTextBox).AutoWrapText(true).Text(FText::FromString(Item->Result))
						.OnTextChanged_Lambda([this,Item](const FText& Text)
						{
							Item->Result = Text.ToString();
							Item->ManualText = Item->Result;
							if (!Item->bSelected) Select(Item,true);
						})
					];
				}
			}
			return SNew(STableRow<FItem>,Owner).Padding(3)
				[Surface(PanelColor,FMargin(12,8),Body)];
		}

		TWeakPtr<SWindow> Window;
		TArray<FItem> Items, Visible;
		TSharedPtr<SListView<FItem>> List;
		FText Counts;
		FString Query;
		bool bSingle = false, bAttention = false, bAccepted = false;
	};

	bool Review(const TSharedRef<SWidget>& Parent, const FText& Title, const FString& Summary, TArray<FRow>& Rows, bool bSingleChoice)
	{
		auto Window = SNew(SWindow).Title(Title).ClientSize(FVector2D(820,610)).SupportsMinimize(false);
		auto View = SNew(SReview, Window, Summary, Rows, bSingleChoice);
		Window->SetContent(View);
		FSlateApplication::Get().AddModalWindow(Window, Parent);
		return View->ReadBack(Rows);
	}
}
#undef LOCTEXT_NAMESPACE
#endif
