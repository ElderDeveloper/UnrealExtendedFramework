// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStudio.h"

#include "ESQLFormat.h"
#include "ESQLPropertyData.h"
#include "Json/EFJsonLibrary.h"
#include "SESQLStudio.h"

namespace ESQL::Studio
{
	static TArray<FESQLPanelBinding> Overrides;

	TSoftClassPtr<UESQLTablePanel> FindPanel(const FString& Profile, const FString& Table, bool bRow)
	{
		const auto Match = [&](const FESQLPanelBinding& Binding)
		{
			return Binding.Profile == Profile && Binding.Table == Table;
		};
		const auto* Found = Overrides.FindByPredicate(Match);
		if (!Found) Found = GetDefault<UESQLStudioSettings>()->Panels.FindByPredicate(Match);
		if (!Found) return {};
		return bRow ? Found->RowPanel : Found->TablePanel;
	}

	static TSharedRef<FJsonObject> Rules(const FString& Table)
	{
		const auto* Settings = GetDefault<UESQLStudioSettings>();
		auto Request = MakeShared<FJsonObject>();
		Request->SetStringField(TEXT("table"), Table);
		Request->SetBoolField(TEXT("defaults"), Settings->bUseDefaultRules);
		Properties::FValues Items;
		for (const auto& Rule : Settings->Rules)
		{
			auto Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("pattern"), Rule.Pattern);
			Entry->SetStringField(TEXT("type"), Rule.Kind);
			Entry->SetStringField(TEXT("bound"), Rule.Bound);
			Items.Add(MakeShared<FJsonValueObject>(Entry));
		}
		Request->SetArrayField(TEXT("rules"), Items);
		return Request;
	}
}

bool UESQLStudioLibrary::RegisterSQLPanels(const FESQLPanelBinding& Binding, FString& Error)
{
	Error.Reset();
	if (!ESQL::Format::ValidName(Binding.Profile) || !ESQL::Format::ValidName(Binding.Table)
		|| (Binding.TablePanel.IsNull() && Binding.RowPanel.IsNull()))
	{
		Error = TEXT("Specify a valid profile, table and at least one editor panel.");
		return false;
	}
	UnregisterSQLPanels(Binding.Profile, Binding.Table);
	ESQL::Studio::Overrides.Add(Binding);
	return true;
}

bool UESQLStudioLibrary::UnregisterSQLPanels(const FString& Profile, const FString& Table)
{
	return ESQL::Studio::Overrides.RemoveAll([&](const FESQLPanelBinding& Item)
	{
		return Item.Profile == Profile && Item.Table == Table;
	}) > 0;
}

bool UESQLTablePanel::OpenSQLPanel(const FESQLWorkbench& Bench, const FString& Table, const FString& Column,
	const FString& Key, TFunction<void()> Refresh, FString& Error)
{
	TSharedPtr<FJsonObject> Reply;
	if (!Bench.Run(TEXT("properties"), MakeShared<FJsonObject>(), Reply, Error)) return false;
	auto Catalog = MakeShared<ESQL::Properties::FCatalog>();
	if (!Catalog->ReadPages(*Reply, Error)) return false;
	const auto* Data = Catalog->Tables.Find(Table);
	if (!Data)
	{
		Error = TEXT("The selected table is no longer available.");
		return false;
	}
	SelectedRow = INDEX_NONE;
	if (!Column.IsEmpty())
	{
		SelectedRow = Data->Page->GetArrayField(TEXT("rows")).IndexOfByPredicate([&](const auto& Item)
		{
			return ESQL::Properties::Exact(ESQL::Properties::RowKey(Data->Project(Item->AsArray(), Data->Keys)), Key);
		});
		if (SelectedRow == INDEX_NONE)
		{
			Error = TEXT("Row no longer exists. Refresh the table.");
			return false;
		}
	}
	Snapshot = NewObject<UESQLDesignSnapshot>(this);
	Snapshot->Catalog = Catalog;
	Revision = Reply->GetStringField(TEXT("revision"));
	SQLTable = Table;
	SQLColumns = Data->Columns;
	SelectedColumn = Column;
	SourceDirectory = Bench.GetSourceDirectory();
	WorkDirectory = Bench.GetWorkDirectory();
	OnSaved = MoveTemp(Refresh);
	return true;
}

bool UESQLTablePanel::SaveSQLCell(int32 RowIndex, const FString& Column, const FString& CellType, const FString& CellValue, FString& Error)
{
	const auto* Data = Snapshot && Snapshot->Catalog ? Snapshot->Catalog->Tables.Find(SQLTable) : nullptr;
	if (!Data || Revision.IsEmpty() || Data->Keys.IsEmpty() || !Data->Page->GetArrayField(TEXT("rows")).IsValidIndex(RowIndex)
		|| (SelectedRow != INDEX_NONE && SelectedRow != RowIndex) || !Data->Columns.Contains(Column) || Data->Keys.Contains(Column))
	{
		Error = TEXT("Choose an editable cell in this panel.");
		return false;
	}
	const auto& Row = Data->Page->GetArrayField(TEXT("rows"))[RowIndex]->AsArray();
	auto Request = MakeShared<FJsonObject>();
	Request->SetStringField(TEXT("expected_revision"), Revision);
	Request->SetStringField(TEXT("table"), SQLTable);
	Request->SetArrayField(TEXT("key"), Data->Project(Row, Data->Keys));
	Request->SetStringField(TEXT("column"), Column);
	auto Cell = MakeShared<FJsonObject>();
	Cell->SetStringField(TEXT("type"), CellType);
	Cell->SetStringField(TEXT("value"), CellValue);
	Request->SetObjectField(TEXT("value"), Cell);
	TSharedPtr<FJsonObject> Reply;
	const FESQLWorkbench Bench(SourceDirectory, WorkDirectory);
	if (!Bench.Run(TEXT("edit"), Request, Reply, Error)) return false;
	Revision.Reset();
	ESQL::TrackWorkbench(Bench, *Reply);
	if (OnSaved) OnSaved();
	return true;
}

bool UESQLStudioLibrary::ProfileSQLTable(const FString& SourceDirectory, const FString& WorkDirectory, const FString& Table,
	const FString& GroupBy, int32 Bins, TArray<FESQLColumnStats>& Columns, FString& ReportJson, FString& Error)
{
	Columns.Reset();
	ReportJson.Reset();
	auto Request = MakeShared<FJsonObject>();
	Request->SetStringField(TEXT("table"), Table);
	Request->SetStringField(TEXT("group"), GroupBy);
	Request->SetNumberField(TEXT("bins"), Bins);
	TSharedPtr<FJsonObject> Reply;
	if (!FESQLWorkbench(SourceDirectory, WorkDirectory).Run(TEXT("profile_table"), Request, Reply, Error)) return false;
	ReportJson = UEFJsonLibrary::JsonObjectToString(FEFJsonObject(Reply));
	for (const auto& Value : Reply->GetArrayField(TEXT("columns")))
	{
		const auto& Item = Value->AsObject();
		auto& Stats = Columns.AddDefaulted_GetRef();
		Stats.Column = Item->GetStringField(TEXT("column"));
		Stats.Count = Item->GetIntegerField(TEXT("count"));
		Stats.Nulls = Item->GetIntegerField(TEXT("nulls"));
		Stats.Distinct = Item->GetIntegerField(TEXT("distinct"));
		Stats.bNumeric = Item->TryGetNumberField(TEXT("mean"), Stats.Mean);
		if (!Stats.bNumeric) continue;
		Stats.Minimum = Item->GetNumberField(TEXT("minimum"));
		Stats.Maximum = Item->GetNumberField(TEXT("maximum"));
		Stats.Median = Item->GetNumberField(TEXT("median"));
		Stats.OutlierCount = Item->GetIntegerField(TEXT("outlier_count"));
		for (const auto& Count : Item->GetArrayField(TEXT("histogram"))) Stats.Histogram.Add(int32(Count->AsNumber()));
		for (const auto& Outlier : Item->GetArrayField(TEXT("outliers")))
			Stats.OutlierKeys.Add(ESQL::Properties::RowKey(Outlier->AsObject()->GetArrayField(TEXT("key"))));
	}
	return true;
}

bool UESQLStudioLibrary::SuggestSQLColumns(const FString& SourceDirectory, const FString& WorkDirectory, const FString& Table,
	TArray<FESQLColumnSuggestion>& Suggestions, FString& Review, FString& Error)
{
	Suggestions.Reset();
	Review.Reset();
	TSharedPtr<FJsonObject> Reply;
	if (!FESQLWorkbench(SourceDirectory, WorkDirectory).Run(TEXT("suggest_columns"), ESQL::Studio::Rules(Table), Reply, Error))
		return false;
	Review = Reply->GetStringField(TEXT("review"));
	for (const auto& Value : Reply->GetArrayField(TEXT("suggestions")))
	{
		const auto& Item = Value->AsObject();
		auto& Entry = Suggestions.AddDefaulted_GetRef();
		Entry.Column = Item->GetStringField(TEXT("column"));
		Entry.Pattern = Item->GetStringField(TEXT("pattern"));
		Entry.DescriptorJson = UEFJsonLibrary::JsonObjectToString(FEFJsonObject(Item->GetObjectField(TEXT("descriptor"))));
	}
	return true;
}

bool UESQLStudioLibrary::ApplySQLSuggestions(const FString& SourceDirectory, const FString& WorkDirectory, const FString& Table,
	const FString& Review, const TArray<FString>& Selected, FString& Error)
{
	auto Request = ESQL::Studio::Rules(Table);
	Request->SetStringField(TEXT("review"), Review);
	ESQL::Properties::FValues Names;
	for (const FString& Column : Selected) Names.Add(MakeShared<FJsonValueString>(Column));
	Request->SetArrayField(TEXT("selected"), Names);
	TSharedPtr<FJsonObject> Reply;
	const FESQLWorkbench Bench(SourceDirectory, WorkDirectory);
	if (!Bench.Run(TEXT("apply_suggestions"), Request, Reply, Error)) return false;
	ESQL::TrackWorkbench(Bench, *Reply);
	return true;
}
