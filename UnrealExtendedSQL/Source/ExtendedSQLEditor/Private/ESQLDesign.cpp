// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLDesign.h"

#include "Algo/BinarySearch.h"
#include "ESQLPropertyData.h"
#include "Misc/ScopedSlowTask.h"
#include "UObject/Script.h"
#include "UObject/StrongObjectPtr.h"

int32 UESQLDesignSnapshot::GetRowCount(const FString& Table) const
{
	const auto* Data = Catalog ? Catalog->Tables.Find(Table) : nullptr;
	return Data ? Data->Page->GetArrayField(TEXT("rows")).Num() : 0;
}

bool UESQLDesignSnapshot::GetCell(const FString& Table, int32 RowIndex, const FString& Column,
	FString& Type, FString& Value) const
{
	Type.Reset();
	Value.Reset();
	const auto* Data = Catalog ? Catalog->Tables.Find(Table) : nullptr;
	if (!Data) return false;
	const auto& Rows = Data->Page->GetArrayField(TEXT("rows"));
	const int32 Index = Data->Columns.IndexOfByKey(Column);
	if (!Rows.IsValidIndex(RowIndex) || !Rows[RowIndex]->AsArray().IsValidIndex(Index)) return false;
	const auto Cell = Rows[RowIndex]->AsArray()[Index]->AsObject();
	Type = ESQL::Properties::Read(*Cell, TEXT("type"));
	Value = ESQL::Properties::Read(*Cell, TEXT("value"));
	return true;
}

TArray<FESQLRowRef> UESQLDesignSnapshot::GetFilteredRows(const FString& Table, const FESQLRowFilter& Filter) const
{
	TArray<FESQLRowRef> Rows;
	const auto* Data = Catalog ? Catalog->Tables.Find(Table) : nullptr;
	if (Data)
	{
		for (const auto& Choice : Data->Choices({}, {}, &Filter))
		{
			auto& Row = Rows.AddDefaulted_GetRef();
			Row.Profile = Catalog->Profile;
			Row.Table = Table;
			Row.Key = Choice.Value;
			Row.bHasKey = true;
		}
	}
	return Rows;
}

bool UESQLSimulation::Prepare_Implementation(UESQLDesignSnapshot* Snapshot, const FString& Table,
	const FString& WeightColumn, FString& Error)
{
	Keys.Reset();
	Cumulative.Reset();
	const auto* Data = Snapshot && Snapshot->Catalog ? Snapshot->Catalog->Tables.Find(Table) : nullptr;
	if (!Data || Data->Keys.IsEmpty() || !Snapshot->GetRowCount(Table))
	{
		Error = TEXT("The default simulator needs a nonempty table with a primary key.");
		return false;
	}
	double Total = 0;
	const auto& Rows = Data->Page->GetArrayField(TEXT("rows"));
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		Keys.Add(ESQL::Properties::RowKey(Data->Project(Rows[Index]->AsArray(), Data->Keys)));
		double Weight = 1;
		FString Type, Value;
		if (!WeightColumn.IsEmpty() &&
			(!Snapshot->GetCell(Table, Index, WeightColumn, Type, Value) ||
			 (Type != TEXT("integer") && Type != TEXT("real")) ||
			 !LexTryParseString(Weight, *Value) || Weight < 0 || !FMath::IsFinite(Total + Weight)))
		{
			Error = Table + TEXT("[") + Keys.Last() + TEXT("].") + WeightColumn +
				TEXT(" must have a finite nonnegative numeric weight.");
			return false;
		}
		Total += Weight;
		Cumulative.Add(Total);
	}
	if (Total > 0) return true;
	Error = TEXT("At least one row needs a positive weight.");
	return false;
}

bool UESQLSimulation::Trial_Implementation(int32 TrialIndex, int32 TrialSeed, FString& Outcome, FString& Error)
{
	if (Cumulative.IsEmpty()) return false;
	const double Draw = FRandomStream(TrialSeed).GetFraction() * Cumulative.Last();
	Outcome = Keys[FMath::Min(Algo::UpperBound(Cumulative, Draw), Keys.Num() - 1)];
	return true;
}

UESQLDesignSnapshot* UESQLDesignLibrary::LoadSQLDraft(const FString& SourceDirectory, const FString& WorkDirectory,
	FString& Error)
{
	const auto Catalog = MakeShared<ESQL::Properties::FCatalog>();
	if (!Catalog->Load(FESQLWorkbench(SourceDirectory, WorkDirectory), Error)) return nullptr;
	auto* Snapshot = NewObject<UESQLDesignSnapshot>();
	Snapshot->Catalog = Catalog;
	return Snapshot;
}

bool UESQLDesignLibrary::ValidateSQLRelationships(const FString& SourceDirectory, const FString& WorkDirectory,
	const TArray<FESQLRelationshipRule>& AdditionalRules, FString& Report)
{
	const auto Request = MakeShared<FJsonObject>();
	ESQL::Properties::FValues Rules;
	for (const auto& Rule : AdditionalRules)
	{
		const auto Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("table"), Rule.Table);
		Item->SetStringField(TEXT("column"), Rule.Column);
		Item->SetStringField(TEXT("target"), Rule.TargetTable);
		Item->SetStringField(TEXT("path"), Rule.JsonPath);
		Item->SetBoolField(TEXT("optional"), Rule.bOptional);
		Item->SetStringField(TEXT("graph"), Rule.Graph);
		if (Rule.MaxDepth) Item->SetNumberField(TEXT("max_depth"), Rule.MaxDepth);
		if (Rule.MaxChildren) Item->SetNumberField(TEXT("max_children"), Rule.MaxChildren);
		if (!Rule.Roots.IsEmpty())
		{
			ESQL::Properties::FValues Roots;
			for (const auto& Root : Rule.Roots) Roots.Add(MakeShared<FJsonValueString>(Root));
			Item->SetArrayField(TEXT("roots"), Roots);
		}
		Rules.Add(MakeShared<FJsonValueObject>(Item));
	}
	Request->SetArrayField(TEXT("rules"), Rules);
	TSharedPtr<FJsonObject> Reply;
	if (!FESQLWorkbench(SourceDirectory, WorkDirectory).Run(TEXT("relationships"), Request, Reply, Report)) return false;
	Report = FString::Printf(TEXT("Rules checked %d   ·   Graphs %d   ·   References %d"),
		Reply->GetIntegerField(TEXT("rules")), Reply->GetIntegerField(TEXT("graphs")), Reply->GetIntegerField(TEXT("references")));
	return true;
}

bool UESQLDesignLibrary::RunSQLSimulation(const FString& SourceDirectory, const FString& WorkDirectory,
	const FString& Table, TSubclassOf<UESQLSimulation> Simulation, const FString& WeightColumn,
	int32 Iterations, int32 Seed, bool bCompareBaseline, TArray<FESQLSimulationOutcome>& Outcomes, FString& Error)
{
	using namespace ESQL::Properties;
	Outcomes.Reset();
	Error.Reset();
	if (!Simulation) Simulation = UESQLSimulation::StaticClass();
	if (Iterations < 1 || Iterations > 100000 || Simulation->HasAnyClassFlags(CLASS_Abstract | CLASS_NewerVersionExists))
	{
		Error = TEXT("Choose a concrete simulation class and 1 to 100,000 trials.");
		return false;
	}
	const auto Request = MakeShared<FJsonObject>();
	Request->SetBoolField(TEXT("compare_base"), bCompareBaseline);
	FDocument Reply;
	if (!FESQLWorkbench(SourceDirectory, WorkDirectory).Run(TEXT("properties"), Request, Reply, Error)) return false;
	const auto Draft = MakeShared<FCatalog>();
	const auto Pages = bCompareBaseline ? Reply->GetObjectField(TEXT("draft")) : Reply;
	if (!Draft->ReadPages(*Pages, Error)) return false;

	TMap<FString, FESQLSimulationOutcome> Results;
	FScopedSlowTask Progress(Iterations * (bCompareBaseline ? 2.f : 1.f), FText::FromString(TEXT("Running SQL simulation")));
	if (!IsRunningCommandlet() && !FApp::IsUnattended()) Progress.MakeDialogDelayed(0.5f, true);
	const auto Run = [&](TSharedRef<FCatalog> Catalog, bool bBaseline)
	{
		TStrongObjectPtr<UESQLDesignSnapshot> Snapshot(NewObject<UESQLDesignSnapshot>());
		Snapshot->Catalog = Catalog;
		TStrongObjectPtr<UESQLSimulation> Runner(NewObject<UESQLSimulation>(GetTransientPackage(), Simulation.Get()));
		FEditorScriptExecutionGuard Guard;
		if (!Runner->Prepare(Snapshot.Get(), Table, WeightColumn, Error))
		{
			Error = (bBaseline ? TEXT("Baseline preparation failed. ") : TEXT("Draft preparation failed. ")) + Error;
			return false;
		}
		FRandomStream Random(Seed);
		for (int32 Index = 0; Index < Iterations; ++Index)
		{
			if ((Index % 256) == 0)
			{
				Progress.EnterProgressFrame(FMath::Min(256, Iterations - Index));
				if (Progress.ShouldCancel()) { Error = TEXT("Simulation cancelled."); return false; }
			}
			FString Outcome;
			if (!Runner->Trial(Index, static_cast<int32>(Random.GetUnsignedInt()), Outcome, Error))
			{
				Error = FString::Printf(TEXT("%s trial %d failed. %s"), bBaseline ? TEXT("Baseline") : TEXT("Draft"), Index, *Error);
				return false;
			}
			// FString matching in UE normally folds case. Preserve case-distinct SQL identities.
			auto& Result = Results.FindOrAdd(ESQL::Properties::Hex(Outcome));
			Result.Outcome = MoveTemp(Outcome);
			if (bBaseline) ++Result.BaselineCount;
			else ++Result.DraftCount;
		}
		return true;
	};
	if (!Run(Draft, false)) return false;
	if (bCompareBaseline)
	{
		const auto Base = MakeShared<FCatalog>();
		Base->Profile = Draft->Profile;
		const auto Tables = Reply->GetObjectField(TEXT("baseline"))->GetObjectField(TEXT("tables"));
		for (const auto& Pair : Tables->Values) Base->Tables.Add(FString(Pair.Key), FTable(Pair.Value->AsObject()));
		if (!Run(Base, true)) return false;
	}
	Results.GenerateValueArray(Outcomes);
	for (auto& Value : Outcomes)
	{
		Value.DraftPercent = 100.0 * Value.DraftCount / Iterations;
		Value.BaselinePercent = 100.0 * Value.BaselineCount / Iterations;
	}
	Outcomes.Sort([](const FESQLSimulationOutcome& A, const FESQLSimulationOutcome& B)
		{ return A.Outcome.Compare(B.Outcome, ESearchCase::CaseSensitive) < 0; });
	return true;
}

