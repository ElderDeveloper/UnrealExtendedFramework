// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetAuditPage.h"

#if !UE_BUILD_SHIPPING
#include "EFAssetPackageModel.h"
#include "Async/Async.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "Misc/PackageName.h"
#include "Widgets/Layout/SSplitter.h"
#include "DesktopPlatformModule.h"
#include "Framework/Application/SlateApplication.h"
#include "IDesktopPlatform.h"
#include "Misc/Paths.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "EFAssetAuditPage"

namespace EFAssetAudit
{
	class SAuditPage final : public SCompoundWidget
	{
		using FEntry = TSharedPtr<const FRow>;

	public:
		virtual ~SAuditPage() override { if (Job) Job->Cancel(); }

		SLATE_BEGIN_ARGS(SAuditPage) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FString& Root, const FEFAssetInspectorSelection* Capture)
		{
			Options.Roots = Root;
			InitialPackage = FPackageName::ObjectPathToPackageName(Root);
			ChildSlot.Padding(10, 4)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
				[ Field(LOCTEXT("Roots", "Roots"), &FOptions::Roots, LOCTEXT("RootHint", "Comma-separated package or object paths, e.g. /Game/Maps/Harbor, /Game/UI/W_HUD.W_HUD")) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
				[ Field(LOCTEXT("Candidates", "Candidates"), &FOptions::Candidates, LOCTEXT("CandidateHint", "Packages to check, separated by commas. Leave blank to show all reachable packages.")) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
				[ Field(LOCTEXT("Gaps", "Coverage gaps"), &FOptions::Gaps, LOCTEXT("GapHint", "Record missing sources, e.g. unmounted DLC, another platform or a runtime catalog.")) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ SNew(STextBlock).Text(LOCTEXT("Depth", "Depth")) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0, 12, 0)[ Limit(&FOptions::MaxDepth, 0, 32) ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ SNew(STextBlock).Text(LOCTEXT("Budget", "Package limit")) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0, 12, 0)[ Limit(&FOptions::MaxPackages, 1, 50000) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)
					[ Check(LOCTEXT("Rules", "AlwaysCook rules"), &FOptions::bManager) ]
					+ SHorizontalBox::Slot().AutoWidth()
					[ Check(LOCTEXT("Providers", "Dynamic roots (may run SQL tools)"), &FOptions::bProviders) ]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(.7f)
					[
						SNew(SEditableTextBox).HintText(LOCTEXT("BuildId", "Graph build ID"))
						.OnTextChanged_Lambda([this](const FText& Value){ Options.BuildId = Value.ToString(); ResetReport(); })
					]
					+ SHorizontalBox::Slot().FillWidth(1)[ FileField(LOCTEXT("Profile", "Target profile"), &FReportInputs::Profile) ]
					+ SHorizontalBox::Slot().FillWidth(1)[ FileField(LOCTEXT("Graph", "Saved graph"), &FReportInputs::Graph) ]
					+ SHorizontalBox::Slot().FillWidth(1)[ FileField(LOCTEXT("Inventory", "Build inventory"), &FReportInputs::Inventory) ]
					+ SHorizontalBox::Slot().FillWidth(1)[ FileField(LOCTEXT("Baseline", "Baseline"), &FReportInputs::Baseline) ]
					+ SHorizontalBox::Slot().FillWidth(1)[ FileField(LOCTEXT("Trace", "Usage / trace"), &FReportInputs::Trace) ]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 6)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[ SNew(SButton).Text_Lambda([this]{ return bBusy ? LOCTEXT("Cancel", "Cancel") : LOCTEXT("Analyze", "Analyze"); })
						.OnClicked_Lambda([this]{ if (bBusy) ResetReport(); else Analyze(nullptr); return FReply::Handled(); }) ]
					+ SHorizontalBox::Slot().AutoWidth()[ SNew(SButton).Text(LOCTEXT("OpenReport", "Open report…"))
						.OnClicked_Lambda([this]{ return Browse(nullptr); }) ]
					+ SHorizontalBox::Slot().AutoWidth()[ SNew(SButton).Text(LOCTEXT("Scan", "Quick scan")).OnClicked(this, &SAuditPage::Run) ]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text_Lambda([this]
						{
							static const TCHAR* Labels[] = { TEXT("Name"), TEXT("Bytes"), TEXT("Change"), TEXT("Chunk"), TEXT("Class"), TEXT("Source") };
							return FText::FromString(Labels[SortIndex]);
						}).OnClicked_Lambda([this]{ SortIndex = (SortIndex + 1) % 6; Filter(); return FReply::Handled(); })
						.ToolTipText(LOCTEXT("Sort", "Cycle package sorting by name, bytes, growth, chunk, class and source"))
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SCheckBox).IsChecked_Lambda([this]{ return bFindingsOnly ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State){ bFindingsOnly = State == ECheckBoxState::Checked; Filter(); })
						[ SNew(STextBlock).Text(LOCTEXT("Findings", "Findings")) ]
					]
					+ SHorizontalBox::Slot().FillWidth(1).Padding(7, 0)
					[
						SAssignNew(Search, SSearchBox).HintText(LOCTEXT("Find", "Filter by package, status, source or dependency chain…"))
						.OnTextChanged_Lambda([this](const FText& Text){ Query = Text.ToString(); Filter(); })
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text_Lambda([this]{ return Job ? LOCTEXT("Save", "Export report…") : LOCTEXT("Snapshot", "Export graph…"); }).OnClicked(this, &SAuditPage::Save)
						.IsEnabled_Lambda([this]{ return Report.IsValid(); })
						.ToolTipText(LOCTEXT("SaveTip", "Export the complete scan, including hidden results and coverage gaps."))
					]
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox).MaxDesiredHeight(105)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()[ SNew(STextBlock).Text_Lambda([this]{ return Summary; }).AutoWrapText(true) ]
						+ SScrollBox::Slot()[ SNew(STextBlock).Text_Lambda([this]{ return Gaps; }).AutoWrapText(true).ColorAndOpacity(FLinearColor(1.f, .68f, .25f)) ]
					]
				]
				+ SVerticalBox::Slot().FillHeight(1).Padding(0, 5)
				[
					SNew(SSplitter)
					+ SSplitter::Slot().Value(.55f)
					[
						SAssignNew(List, SListView<FEntry>).ListItemsSource(&Visible).SelectionMode(ESelectionMode::Single)
						.OnSelectionChanged(this, &SAuditPage::Select)
						.OnGenerateRow(this, &SAuditPage::RowWidget)
					]
					+ SSplitter::Slot().Value(.45f)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()[ SNew(SButton).Text(LOCTEXT("Locate", "Show in Content Browser")).IsEnabled_Lambda([this]{ return !Selected.IsEmpty(); }).OnClicked(this, &SAuditPage::Locate) ]
						+ SScrollBox::Slot().Padding(6)[ SNew(STextBlock).Text_Lambda([this]{ return Details; }).AutoWrapText(true) ]
						+ SScrollBox::Slot().Padding(6)[ SNew(STextBlock).Text_Lambda([this]{ return Impact; }).AutoWrapText(true).ColorAndOpacity(FLinearColor(.37f, .84f, .98f)) ]
						+ SScrollBox::Slot().Padding(6)[ SAssignNew(Links, SVerticalBox) ]
					]
				]
			];
			ResetReport();
			if (Capture)
			{
				if (!Capture->ReportPath.IsEmpty()) OpenReport(Capture->ReportPath, Capture);
				else if (!Capture->TracePath.IsEmpty()) Analyze(Capture);
				else Summary = LOCTEXT("Missing", "No local trace or asset report for this capture.");
			}
		}

		bool FocusPackage(const FString& ObjectPath)
		{
			if (!Report || !Model) return false;
			const FString Package = FPackageName::ObjectPathToPackageName(ObjectPath);
			if (!Model->Packages.Contains(Package.ToLower())) return false;
			// A live request can only navigate within the active report, never re-run a provider.
			bFindingsOnly = false;
			Search->SetText(FText::GetEmpty());
			Filter();
			for (const auto& Entry : Visible)
			{
				if (Entry->Package.Equals(Package, ESearchCase::IgnoreCase))
				{
					List->SetSelection(Entry);
					List->RequestScrollIntoView(Entry);
					return true;
				}
			}
			return false;
		}

	private:
		FOptions Options;
		TSharedPtr<FReport> Report;
		TArray<FEntry> Visible;
		TSharedPtr<SListView<FEntry>> List;
		FText Summary, Gaps;
		FString Query;
		FReportInputs Inputs;
		TSharedPtr<FReportJob> Job;
		TSharedPtr<FPackageModel> Model;
		TSharedPtr<SVerticalBox> Links;
		TSharedPtr<SSearchBox> Search;
		FText Details, Impact;
		FString Selected, InitialPackage;
		int32 SortIndex = 0;
		bool bFindingsOnly = false;
		bool bBusy = false;
		uint64 Generation = 0;

		TSharedRef<SWidget> FileField(const FText& Hint, FString FReportInputs::* Member)
		{
			return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)
				[
					SNew(SEditableTextBox).HintText(Hint).ToolTipText(Hint)
					.Text_Lambda([this, Member]{ return FText::FromString(Inputs.*Member); })
					.OnTextChanged_Lambda([this, Member](const FText& Value){ Inputs.*Member = Value.ToString(); ResetReport(); })
				]
				+ SHorizontalBox::Slot().AutoWidth()[ SNew(SButton).Text(LOCTEXT("Browse", "…")).OnClicked(this, &SAuditPage::Browse, Member) ];
		}

		FReply Browse(FString FReportInputs::* Member)
		{
			auto* Desktop = FDesktopPlatformModule::Get();
			TArray<FString> Files;
			const auto Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared());
			if (!Desktop || !Desktop->OpenFileDialog(Parent, TEXT("Select asset data"), FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()),
				TEXT(""), Member == &FReportInputs::Trace ? TEXT("Usage (*.json;*.utrace;*.sqlite)|*.json;*.utrace;*.sqlite") :
				TEXT("JSON (*.json)|*.json"), 0, Files) || Files.IsEmpty()) return FReply::Handled();
			ResetReport();
			if (Member) Inputs.*Member = Files[0];
			else OpenReport(Files[0], nullptr);
			return FReply::Handled();
		}

		void OpenReport(const FString& File, const FEFAssetInspectorSelection* Capture)
		{
			FString Error;
			Job = MakeShared<FReportJob>();
			if (ReadReport(File, Job->Document, Job->Result, Error)) Display(Capture);
			else Summary = FText::FromString(Error);
		}

		void Analyze(const FEFAssetInspectorSelection* Capture)
		{
			ResetReport();
			Inputs.ScanOptions = Options;
			Inputs.Selection = Capture ? *Capture : FEFAssetInspectorSelection();
			FString Error;
			Job = MakeShared<FReportJob>();
			if (!Job->Prepare(Inputs, FString(), Error))
			{
				Summary = FText::FromString(Error);
				return;
			}
			bBusy = true;
			Summary = LOCTEXT("Working", "Analyzing copied metadata and load records…");
			TWeakPtr<SAuditPage> Weak = SharedThis(this);
			const auto Token = Generation;
			const auto Work = Job;
			const auto Context = Inputs.Selection;
			Async(EAsyncExecution::ThreadPool, [Weak, Token, Work, Context, bFocus = Capture != nullptr]
			{
				FString Failure;
				const bool bOk = Work->Execute(Failure) == 0;
				AsyncTask(ENamedThreads::GameThread, [Weak, Token, bOk, Failure, Context, bFocus]
				{
					if (auto Page = Weak.Pin(); Page && Page->Generation == Token)
					{
						Page->bBusy = false;
						if (bOk) Page->Display(bFocus ? &Context : nullptr);
						else Page->Summary = FText::FromString(Failure);
					}
				});
			});
		}

		void Display(const FEFAssetInspectorSelection* Capture)
		{
			Model = MakeShared<FPackageModel>(Job->Result);
			FString Message;
			if (Capture && !Model->Focus(*Capture, Message))
			{
				Summary = FText::FromString(Message);
				Details = Summary;
				Model.Reset();
				return;
			}
			Report = MakeShared<FReport>();
			Report->Visited = Model->Packages.Num();
			const auto& Coverage = Model->Data->GetObjectField(TEXT("coverage"));
			Coverage->TryGetStringArrayField(TEXT("gaps"), Report->Gaps);
			const auto& Comparison = Model->Data->GetObjectField(TEXT("comparison"));
			const FObject* Totals = nullptr;
			if (Comparison->TryGetObjectField(TEXT("summary"), Totals))
			{
				Report->Notes.Add(FString::Printf(TEXT("Build %s · %s bytes · Δ %s · %s unknown sizes · %d findings"),
					*EFAssetAudit::Field(Model->Data->GetObjectField(TEXT("context")), TEXT("buildId")),
					*Format(*Totals, TEXT("total_bytes")), *Format(*Totals, TEXT("delta_bytes")),
					*Format(*Totals, TEXT("unknown_sizes")), Model->Findings.Num()));
			}
			if (!Message.IsEmpty()) Report->Notes.Add(Message);
			const FString Global;
			for (auto It = Model->Findings.CreateConstKeyIterator(Global); It; ++It)
				if (EFAssetAudit::Field(It.Value(), TEXT("code")) != TEXT("incomplete"))
					Report->Notes.Add(EFAssetAudit::Field(It.Value(), TEXT("reason")));
			for (const auto& Pair : Model->Packages)
			{
				if (!Model->Selection.IsEmpty() && !Model->Selection.Contains(Pair.Key)) continue;
				auto& Entry = Report->Rows.AddDefaulted_GetRef();
				Entry.Package = EFAssetAudit::Field(Pair.Value, TEXT("package"));
				Entry.Status = EFAssetAudit::Field(Pair.Value, TEXT("change"));
				if (Entry.Status.IsEmpty()) Entry.Status = EFAssetAudit::Field(Pair.Value, TEXT("status"));
				Entry.Source = FString::Printf(TEXT("%s bytes   Δ %s   chunks %s   %s   %s"),
					*Format(Pair.Value, TEXT("bytes")), *Format(Pair.Value, TEXT("delta_bytes")), *Format(Pair.Value, TEXT("chunks")),
					*Format(Pair.Value, TEXT("classes")), *EFAssetAudit::Field(Pair.Value, TEXT("source")));
				for (auto It = Model->Findings.CreateConstKeyIterator(Pair.Key); It; ++It)
					Entry.Source += TEXT(" · ") + EFAssetAudit::Field(It.Value(), TEXT("code"));
				Entry.Chain = EFAssetAudit::Field(Pair.Value, TEXT("chain"));
			}
			Gaps = FText::FromString(FString::Join(Report->Gaps, TEXT("\n")));
			Filter();
			if (Model->Selection.Num() == 1 && Visible.Num() == 1) List->SetSelection(Visible[0]);
			else if (!Capture && !InitialPackage.IsEmpty())
				for (auto& Row : Visible) if (Row->Package.Equals(InitialPackage, ESearchCase::IgnoreCase)) { List->SetSelection(Row); break; }
		}

		void Select(FEntry Item, ESelectInfo::Type)
		{
			Links->ClearChildren();
			Impact = Details = FText::GetEmpty();
			Selected = Item ? Item->Package.ToLower() : FString();
			if (!Model || Selected.IsEmpty()) return;
			Details = FText::FromString(Model->Details(Selected));
			const auto& Edges = Rows(Model->Data, TEXT("edges"));
			TArray<int32> Connected;
			Model->Incoming.MultiFind(Selected, Connected);
			Model->Outgoing.MultiFind(Selected, Connected);
			Connected.Sort();
			for (const int32 Index : Connected)
			{
				if (Links->NumSlots() >= 128)
				{
					Links->AddSlot().AutoHeight()[ SNew(STextBlock).Text(LOCTEXT("LinkLimit", "More connections in exported report.")) ];
					break;
				}
				const auto& Edge = Edges[Index]->AsObject();
				const FString Label = EFAssetAudit::Field(Edge, TEXT("from")) + TEXT(" → ") + EFAssetAudit::Field(Edge, TEXT("to")) +
					TEXT(" · ") + EFAssetAudit::Field(Edge, TEXT("kind")) + TEXT(" · ") + EFAssetAudit::Field(Edge, TEXT("scope"));
				Links->AddSlot().AutoHeight().Padding(0, 2)
				[
					SNew(SButton).ToolTipText(LOCTEXT("Simulate", "Preview removing this edge without changing project assets."))
					.OnClicked_Lambda([this, Index]
					{
						if (Model)
						{
							TArray<FString> Lines;
							const auto& EdgeRow = Rows(Model->Data, TEXT("edges"))[Index]->AsObject();
							const auto Ancestors = Model->Reach({ EFAssetAudit::Field(EdgeRow, TEXT("from")).ToLower() }, INDEX_NONE, true);
							for (const auto& Root : Model->Roots)
							{
								if (Ancestors.Contains(Root)) Lines.Add(Model->Preview(Root, Index));
								if (Lines.Num() == 8) { Lines.Add(TEXT("Showing first eight roots.")); break; }
							}
							Impact = FText::FromString(FString::Join(Lines, TEXT("\n")));
						}
						return FReply::Handled();
					})
					[ SNew(STextBlock).Text(FText::FromString(Label)).AutoWrapText(true) ]
				];
			}
		}

		FReply Locate()
		{
			if (!Selected.IsEmpty() && Selected.Len() < NAME_SIZE && FPackageName::IsValidLongPackageName(Selected, true))
			{
				TArray<FAssetData> Assets;
				FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().GetAssetsByPackageName(FName(*Selected), Assets, true);
				if (!Assets.IsEmpty()) FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get().SyncBrowserToAssets(Assets);
				else Impact = LOCTEXT("UnavailablePackage", "Package is absent from this editor registry.");
			}
			return FReply::Handled();
		}


		TSharedRef<SWidget> Field(FText Caption, FString FOptions::* Member, FText Hint)
		{
			return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ SNew(SBox).WidthOverride(110)[ SNew(STextBlock).Text(Caption) ] ]
				+ SHorizontalBox::Slot().FillWidth(1)
				[
					SNew(SEditableTextBox).Text(FText::FromString(Options.*Member)).HintText(Hint).ToolTipText(Hint)
					.OnTextChanged_Lambda([this, Member](const FText& Value){ Options.*Member = Value.ToString(); ResetReport(); })
				];
		}

		TSharedRef<SWidget> Limit(int32 FOptions::* Member, int32 Low, int32 High)
		{
			return SNew(SBox).WidthOverride(82)
			[
				SNew(SSpinBox<int32>).MinValue(Low).MaxValue(High).Delta(1).Value_Lambda([this, Member]{ return Options.*Member; })
				.OnValueChanged_Lambda([this, Member, Low, High](int32 Value){ Options.*Member = FMath::Clamp(Value, Low, High); ResetReport(); })
			];
		}

		TSharedRef<SWidget> Check(FText Label, bool FOptions::* Member)
		{
			return SNew(SCheckBox)
				.IsChecked_Lambda([this, Member]{ return Options.*Member ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this, Member](ECheckBoxState State){ Options.*Member = State == ECheckBoxState::Checked; ResetReport(); })
				[ SNew(STextBlock).Text(Label) ];
		}

		void ResetReport()
		{
			if (Job) Job->Cancel();
			++Generation;
			bBusy = false;
			Job.Reset();
			Model.Reset();
			Selected.Reset();
			Impact = Details = FText::GetEmpty();
			if (Links) Links->ClearChildren();
			if (List) List->ClearSelection();
			Report.Reset();
			Visible.Reset();
			if (List) List->RequestListRefresh();
			Summary = LOCTEXT("Help", "Choose roots and scan to trace dependencies. An unreachable package can still be needed outside the scanned sources.");
			Gaps = FText::GetEmpty();
		}

		FReply Run()
		{
			ResetReport();
			Report = MakeShared<FReport>(Scan(Options));
			Gaps = FText::FromString(FString::Join(Report->Gaps, TEXT("\n")));
			Filter();
			return FReply::Handled();
		}

		void Filter()
		{
			if (!Report || !List) return;
			Visible.Reset();
			for (const auto& Row : Report->Rows)
			{
				if (Model && bFindingsOnly && !Model->Findings.Contains(Row.Package.ToLower())) continue;
				if (Query.IsEmpty() || Row.Package.Contains(Query) || Row.Status.Contains(Query) || Row.Source.Contains(Query) || Row.Chain.Contains(Query))
					Visible.Emplace(Report, &Row); // Alias the immutable result instead of copying long chains.
			}
			if (Model && SortIndex)
			{
				struct FOrder { double Number = -TNumericLimits<double>::Max(); FString Text; };
				TMap<const FRow*, FOrder> Order;
				for (const auto& Entry : Visible)
				{
					auto& Value = Order.Add(Entry.Get());
					const auto Data = Model->Packages.FindChecked(Entry->Package.ToLower());
					if (SortIndex < 3) Data->TryGetNumberField(SortIndex == 1 ? TEXT("bytes") : TEXT("delta_bytes"), Value.Number);
					else Value.Text = Format(Data, SortIndex == 3 ? TEXT("chunks") : SortIndex == 4 ? TEXT("classes") : TEXT("source"));
				}
				Visible.StableSort([&Order](const FEntry& A, const FEntry& B)
				{
					const auto& Left = Order.FindChecked(A.Get());
					const auto& Right = Order.FindChecked(B.Get());
					return Left.Number == Right.Number ? Left.Text < Right.Text : Left.Number > Right.Number;
				});
			}
			if (!Selected.IsEmpty() && !Visible.ContainsByPredicate([this](const FEntry& Row){ return Row->Package.Equals(Selected, ESearchCase::IgnoreCase); }))
				List->ClearSelection();
			List->RequestListRefresh();
			List->ScrollToTop();
			FString Line = FString::Printf(TEXT("%d packages visited    ·    %d of %d results    ·    %d coverage gaps"),
				Report->Visited, Visible.Num(), Report->Rows.Num(), Report->Gaps.Num());
			if (!Report->Notes.IsEmpty()) Line += TEXT("\n") + FString::Join(Report->Notes, TEXT("\n"));
			Summary = FText::FromString(Line);
		}

		TSharedRef<ITableRow> RowWidget(FEntry Row, const TSharedRef<STableViewBase>& Table)
		{
			const FLinearColor Color = Row->Status == TEXT("Referenced") ? FLinearColor(.24f, .82f, .51f) : FLinearColor(1.f, .68f, .25f);
			return SNew(STableRow<FEntry>, Table).Padding(FMargin(8, 6))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1)
					[ SNew(STextBlock).Text(FText::FromString(Row->Package)).Font(FAppStyle::GetFontStyle("NormalFontBold")).AutoWrapText(true) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(8, 0)[ SNew(STextBlock).Text(FText::FromString(Row->Status)).ColorAndOpacity(Color) ]
				]
				+ SVerticalBox::Slot().AutoHeight()
				[ SNew(STextBlock).Text(FText::FromString(Row->Source)).ColorAndOpacity(FSlateColor::UseSubduedForeground()).AutoWrapText(true) ]
				+ SVerticalBox::Slot().AutoHeight()
				[ SNew(STextBlock).Text(FText::FromString(Row->Chain)).AutoWrapText(true) ]
			];
		}

		FReply Save()
		{
			auto* Desktop = FDesktopPlatformModule::Get();
			if (!Report || !Desktop)
			{
				Summary = LOCTEXT("Unavailable", "Export requires a scan and a desktop file dialog.");
				return FReply::Handled();
			}
			TArray<FString> Files;
			const auto Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared());
			if (!Desktop->SaveFileDialog(Parent, TEXT("Export asset report"), FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()),
				Job ? TEXT("asset-report.json") : TEXT("asset-graph.json"), TEXT("Asset report (*.json)|*.json"), 0, Files) || Files.IsEmpty()) return FReply::Handled();
			FString Path = FPaths::ConvertRelativePathToFull(Files[0]);
			if (FPaths::GetExtension(Path).IsEmpty()) Path += TEXT(".json");
			const bool bSaved = FPaths::GetExtension(Path).Equals(TEXT("json"), ESearchCase::IgnoreCase) && Report && (Job ? Job->Save(Path) : Report->Save(Path, true));
			Summary = bSaved ? LOCTEXT("Saved", "Exported the complete report.") :
				LOCTEXT("SaveFailed", "Cannot write the report. Check the JSON extension, 64 MiB limit and project file access policy.");
			return FReply::Handled();
		}
	};

	TSharedRef<SWidget> MakePage(const FString& Root, const FEFAssetInspectorSelection* Capture, TFunction<bool(const FString&)>& Focus)
	{
		const TSharedRef<SAuditPage> Page = SNew(SAuditPage, Root, Capture);
		Focus = [Weak = TWeakPtr<SAuditPage>(Page)](const FString& Path)
		{
			const auto Current = Weak.Pin();
			return Current && Current->FocusPackage(Path);
		};
		return Page;
	}
}
#undef LOCTEXT_NAMESPACE
#endif
