// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPlayInspector.h"

#include "DesktopPlatformModule.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ESQLPIE.h"
#include "ESQLSubsystem.h"
#include "IDesktopPlatform.h"
#include "Misc/Paths.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

namespace ESQL::Inspector
{
static TSharedRef<SWidget> Text(const FString& Value)
{
	return SNew(STextBlock).Text(FText::FromString(Value)).AutoWrapText(true);
}

static TSharedRef<SWidget> Action(const TCHAR* Caption, TFunction<void()> Run)
{
	return SNew(SButton).Text(FText::FromString(Caption)).OnClicked_Lambda([Run = MoveTemp(Run)]
	{
		Run();
		return FReply::Handled();
	});
}

static FString Label(const FESQLPlayInfo& Info)
{
	const FString Revision = Info.Revision < 0 ? TEXT("unversioned") : FString::Printf(TEXT("revision %lld"), Info.Revision);
	const FString Image = Info.Catalog.IsEmpty() ? FString() :
		FString::Printf(TEXT(" · catalog %lld · %s"), Info.CatalogGeneration, *Info.Catalog);
	return Info.Source + TEXT(" · ") + Revision + Image;
}

static FString Cells(TConstArrayView<FESQLValue> Row)
{
	TArray<FString> Values;
	for (const auto& Cell : Row)
	{
		switch (Cell.Type)
		{
		case EESQLType::Null: Values.Add(TEXT("NULL")); break;
		case EESQLType::Integer: Values.Add(LexToString(Cell.IntegerValue)); break;
		case EESQLType::Real: Values.Add(FString::Printf(TEXT("REAL %.17g"), Cell.RealValue)); break;
		case EESQLType::Text:
			Values.Add(TEXT("'") + Cell.TextValue.Left(128).ReplaceCharWithEscapedChar() +
				(Cell.TextValue.Len() > 128 ? TEXT("…'") : TEXT("'")));
			break;
		case EESQLType::Blob:
			Values.Add(FString::Printf(TEXT("BLOB %d bytes"), Cell.BlobValue.Num()));
			break;
		}
	}
	return FString::Join(Values, TEXT("  |  "));
}

class SPlayInspector final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPlayInspector) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&)
	{
		TSharedRef<SWrapBox> Files = SNew(SWrapBox).UseAllottedSize(true);
		TSharedRef<SWrapBox> Tools = SNew(SWrapBox).UseAllottedSize(true);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			Tools->AddSlot().Padding(2)[Action(Side ? TEXT("Capture B") : TEXT("Capture A"), [this, Side]{ Capture(Side); })];
			Files->AddSlot().Padding(2)[Action(Side ? TEXT("Load save B") : TEXT("Load save A"), [this, Side]{ Load(Side); })];
			Files->AddSlot().Padding(2)[Action(Side ? TEXT("Open report B") : TEXT("Open report A"), [this, Side]{ OpenReport(Side); })];
		}
		Files->AddSlot().Padding(2)[Action(TEXT("Apply catalog to selected PIE"), [this]{ Swap(); })];
		TSharedRef<SWrapBox> HistoryTools = SNew(SWrapBox).UseAllottedSize(true);
		HistoryTools->AddSlot().Padding(2)[Action(TEXT("Start history"), [this]{ ControlHistory(256); })];
		HistoryTools->AddSlot().Padding(2)[Action(TEXT("Clear history"), [this]{ ControlHistory(-1); })];
		HistoryTools->AddSlot().Padding(2)[Action(TEXT("Stop and clear"), [this]{ ControlHistory(0); })];
		ChildSlot
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Text(TEXT("PIE inspector · choose a local play session"))]
			+ SVerticalBox::Slot().AutoHeight()[Action(TEXT("Refresh sessions and costs"), [this]{ Refresh(); })]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Sessions, SVerticalBox)]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Stats, SVerticalBox)]
			+ SVerticalBox::Slot().AutoHeight()[Tools]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)[Text(TEXT("Standalone save or catalog image · absolute .db path"))]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Path, SEditableTextBox)]
			+ SVerticalBox::Slot().AutoHeight()[Action(TEXT("Browse files…"), [this]{ Browse(); })]
			+ SVerticalBox::Slot().AutoHeight()[Text(TEXT("Support report folder · choose the archived catalog above if the session used one"))]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(ReportPath, SEditableTextBox)]
			+ SVerticalBox::Slot().AutoHeight()[Files]
			+ SVerticalBox::Slot().AutoHeight()[Text(TEXT("Applying a catalog changes only the selected play session. A schema or key change requires a reopen."))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)[SAssignNew(Message, STextBlock).AutoWrapText(true)]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Sources, SVerticalBox)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)[Text(TEXT("Read-only SQL · use ORDER BY on a unique key to compare ordered results"))]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Sql, SEditableTextBox)
				.Text(FText::FromString(TEXT("SELECT name FROM sqlite_schema WHERE type='table' ORDER BY name")))
				.OnTextChanged_Lambda([this](const FText&){ if (Results) Results->ClearChildren(); })]
			+ SVerticalBox::Slot().AutoHeight()[Action(TEXT("Read and compare"), [this]{ Read(); })]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Results, SVerticalBox)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)[Text(TEXT("Live change history · private values stay in this session"))]
			+ SVerticalBox::Slot().AutoHeight()[HistoryTools]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(HistoryStatus, STextBlock)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)
			[
				SAssignNew(HistoryFilter, SEditableTextBox).HintText(FText::FromString(TEXT("Filter live history by table name")))
				.OnTextChanged_Lambda([this](const FText&){ LastHistory = -1; })
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).MaxDesiredHeight(280)
				[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(HistoryRows, SVerticalBox)]]
			]
		];
		Refresh();
		ShowSources();
		RegisterActiveTimer(0.25f, FWidgetActiveTimerDelegate::CreateSP(this, &SPlayInspector::RefreshHistory));
	}

private:
	TSharedPtr<SVerticalBox> Sessions, Stats, Sources, Results;
	TSharedPtr<STextBlock> Message;
	TSharedPtr<SEditableTextBox> Path, Sql, ReportPath;
	TWeakPtr<FESQLSession> Selected;
	TSharedPtr<SVerticalBox> HistoryRows;
	TSharedPtr<STextBlock> HistoryStatus;
	TSharedPtr<SEditableTextBox> HistoryFilter;
	int64 LastHistory = -1;
	TSharedPtr<FESQLInspection> Views[2];
	uint64 Serial[2] = {};

	void Show(const FString& Value) { Message->SetText(FText::FromString(Value)); }

	void ControlHistory(int32 Capacity)
	{
		auto Session = Selected.Pin();
		if (!Session || !Session->IsOpen()) return Show(TEXT("Choose a running PIE world first."));
		if (Capacity < 0) Session->ClearHistory();
		else if (!Capacity || !Session->GetHistoryCapacity()) Session->SetHistoryCapacity(Capacity);
		RefreshHistory(0, 0);
	}

	EActiveTimerReturnType RefreshHistory(double, float)
	{
		auto Session = Selected.Pin();
		const int64 Current = Session && Session->IsOpen() ? Session->GetHistoryVersion() : -2;
		if (LastHistory == Current) return EActiveTimerReturnType::Continue;
		LastHistory = Current;
		HistoryRows->ClearChildren();
		if (Current < 0 || !Session->GetHistoryCapacity())
		{
			HistoryStatus->SetText(FText::FromString(TEXT("History off")));
			return EActiveTimerReturnType::Continue;
		}
		const auto Recent = Session->GetHistory(50, HistoryFilter->GetText().ToString().TrimStartAndEnd());
		HistoryStatus->SetText(FText::FromString(FString::Printf(
			TEXT("Recording · %d entries maximum · showing %d newest matches"), Session->GetHistoryCapacity(), Recent.Num())));
		for (const auto& Event : Recent)
		{
			const auto& Row = Event.Change;
			const auto* Columns = Session->ChangeColumns(Row.Table);
			if (!Columns) continue;
			const TCHAR* ActionName = Row.Before.IsEmpty() ? TEXT("Insert") : Row.After.IsEmpty() ? TEXT("Delete") : TEXT("Update");
			FString Description = FString::Printf(TEXT("r%lld · %s #%lld · %s %s [%s]"),
				Event.Revision, *Event.Command, Event.Ticket, ActionName, *Row.Table, *Cells(Row.Key.Parts));
			for (int32 I = 0; I < Columns->Num(); ++I)
			{
				const bool Had = Row.Before.IsValidIndex(I), Has = Row.After.IsValidIndex(I);
				if (Had && Has && Row.Before[I] == Row.After[I]) continue;
				Description += TEXT("\n    ") + (*Columns)[I] + TEXT("   ");
				if (Had) Description += Cells(MakeArrayView(&Row.Before[I], 1));
				if (Had && Has) Description += TEXT(" → ");
				if (Has) Description += Cells(MakeArrayView(&Row.After[I], 1));
			}
			HistoryRows->AddSlot().AutoHeight().Padding(2, 4)[Text(Description)];
		}
		return EActiveTimerReturnType::Continue;
	}

	void Refresh()
	{
		Sessions->ClearChildren();
		int32 Count = 0;
		for (const auto& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType != EWorldType::PIE || !Context.World()) continue;
			UGameInstance* Instance = Context.World()->GetGameInstance();
			auto* Subsystem = Instance ? Instance->GetSubsystem<UESQLSubsystem>() : nullptr;
			if (!Subsystem) continue;
			TArray<TSharedPtr<FESQLSession>> Local;
			Subsystem->GetPlaySessions(Local);
			for (const auto& Owner : Local)
			{
				FESQLPlayInfo Info;
				if (!FESQLPIE::Describe(*Owner, Info)) continue;
				TWeakPtr<FESQLSession> Weak = Owner;
				Sessions->AddSlot().AutoHeight()[Action(*Info.Source, [this, Weak]
				{
					Selected = Weak;
					ShowStats();
					LastHistory = -1;
					RefreshHistory(0, 0);
				})];
				++Count;
			}
		}
		if (!Count) Sessions->AddSlot().AutoHeight()[Text(TEXT("No active sessions. You can still compare two saved copies."))];
		ShowStats();
	}

	void ShowStats()
	{
		Stats->ClearChildren();
		FESQLPlayInfo Info;
		auto Session = Selected.Pin();
		if (!Session || !FESQLPIE::Describe(*Session, Info)) return;
		Stats->AddSlot().AutoHeight()[Text(TEXT("Selected · ") + Label(Info))];
		Stats->AddSlot().AutoHeight()[Text(FString::Printf(TEXT("Queue %d / %d · slow reads by total time · last minute, up to 1,024 samples"),
			Info.Pending, Info.Capacity))];
		for (int32 I = 0; I < FMath::Min(10, Info.Queries.Num()); ++I)
		{
			const auto& Q = Info.Queries[I];
			Stats->AddSlot().AutoHeight()[Text(FString::Printf(TEXT("%s · %d calls · %.3f ms total · %.3f ms peak · %lld steps peak · %d failed"),
				*Q.Name, Q.Calls, Q.TotalMs, Q.SlowestMs, Q.MaxSteps, Q.Failures))];
		}
	}

	void ShowSources()
	{
		Results->ClearChildren();
		Sources->ClearChildren();
		for (int32 Index = 0; Index < 2; ++Index)
		{
			const FString Source = Views[Index] ? Label(Views[Index]->GetInfo()) : TEXT("empty");
			Sources->AddSlot().AutoHeight()[Text(FString(Index ? TEXT("B · ") : TEXT("A · ")) + Source)];
		}
	}

	void Capture(int32 Side)
	{
		auto Session = Selected.Pin();
		if (!Session) return Show(TEXT("Choose a running PIE world first."));
		const uint64 Current = ++Serial[Side];
		Show(TEXT("Waiting for the writer to copy committed rows…"));
		TWeakPtr<SPlayInspector> Weak = SharedThis(this);
		FESQLPIE::Capture(*Session, [Weak, Side, Current](FESQLResult Result, TSharedPtr<FESQLInspection> View)
		{
			auto Self = Weak.Pin();
			if (!Self || Self->Serial[Side] != Current) return;
			Self->ShowStats();
			if (!Result.IsSuccess()) return Self->Show(Result.Message);
			Self->Views[Side] = MoveTemp(View);
			Self->ShowSources();
			Self->Show(TEXT("Captured read-only snapshot."));
		});
	}

	void Browse()
	{
		IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
		TArray<FString> Files;
		if (Desktop && Desktop->OpenFileDialog(nullptr, TEXT("Select a standalone SQLite image"), FPaths::ProjectSavedDir(),
			TEXT(""), TEXT("SQLite (*.db)|*.db|All files|*.*"), EFileDialogFlags::None, Files) && Files.Num())
			Path->SetText(FText::FromString(FPaths::ConvertRelativePathToFull(Files[0])));
	}

	void Load(int32 Side)
	{
		++Serial[Side];
		auto Result = FESQLInspection::OpenSave(Path->GetText().ToString(), Views[Side]);
		if (!Result.IsSuccess()) return Show(Result.Message);
		ShowSources();
		Show(TEXT("Loaded read-only save snapshot."));
	}

	void OpenReport(int32 Side)
	{
		++Serial[Side];
		auto Result = FESQLInspection::OpenReport(ReportPath->GetText().ToString(), Path->GetText().ToString(), Views[Side]);
		if (!Result.IsSuccess()) return Show(Result.Message);
		ShowSources();
		Show(TEXT("Opened checked report read-only. Query main for the world and catalog for archived data."));
	}

	void Swap()
	{
		auto Session = Selected.Pin();
		FESQLPlayInfo Info;
		if (!Session || !FESQLPIE::Describe(*Session, Info)) return Show(TEXT("Choose a running PIE world first."));
		Show(TEXT("Preparing catalog for ") + Info.Source);
		TWeakPtr<SPlayInspector> Weak = SharedThis(this);
		FESQLPIE::SwapCatalog(*Session, Path->GetText().ToString(), [Weak, Source = Info.Source](FESQLResult Result)
		{
			if (auto Self = Weak.Pin())
			{
				Self->ShowStats();
				Self->Show(Source + TEXT(" · ") + (Result.IsSuccess() ? FString(TEXT("Catalog applied.")) : Result.Message));
			}
		});
	}

	void Read()
	{
		Results->ClearChildren();
		if (!Views[0] && !Views[1]) return Show(TEXT("Capture a play session or load a save."));
		FESQLStatement Query;
		Query.Sql = Sql->GetText().ToString();
		FESQLResult Data[2];
		for (int32 I = 0; I < 2; ++I)
		{
			if (!Views[I]) continue;
			Data[I] = Views[I]->Read(Query);
			if (!Data[I].IsSuccess()) return Show(FString(I ? TEXT("B · ") : TEXT("A · ")) + Data[I].Message);
		}
		const bool bCompare = Views[0] && Views[1];
		if (bCompare && Data[0].Columns != Data[1].Columns) return Show(TEXT("Result columns differ between A and B."));
		const int32 Rows = FMath::Max(Data[0].Rows.Num(), Data[1].Rows.Num());
		const auto& Columns = Data[Views[0] ? 0 : 1].Columns;
		Results->AddSlot().AutoHeight()[Text(FString::Join(Columns, TEXT("  |  ")))];
		int32 Different = 0;
		for (int32 Index = 0; Index < Rows; ++Index)
		{
			if (bCompare && Data[0].Rows.IsValidIndex(Index) && Data[1].Rows.IsValidIndex(Index) &&
				Data[0].Rows[Index] == Data[1].Rows[Index]) continue;
			++Different;
			if (Different > 50) continue;
			for (int32 I = 0; I < 2; ++I)
			{
				if (!Views[I]) continue;
				const FString Value = Data[I].Rows.IsValidIndex(Index) ? Cells(Data[I].Rows[Index]) : TEXT("(absent)");
				Results->AddSlot().AutoHeight()[Text(FString::Printf(TEXT("%s %d · %s"), I ? TEXT("B") : TEXT("A"), Index + 1, *Value))];
			}
		}
		Show(FString::Printf(TEXT("%s · %d · shown %d"), bCompare ? TEXT("Different row positions") : TEXT("Rows"),
			Different, FMath::Min(50, Different)));
	}
};
}

TSharedRef<SWidget> ESQL::MakePlayInspector()
{
	return SNew(Inspector::SPlayInspector);
}
