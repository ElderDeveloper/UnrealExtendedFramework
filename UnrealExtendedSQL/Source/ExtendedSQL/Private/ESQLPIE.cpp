// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPIE.h"
#include "ESQLPIEInternal.h"

#if WITH_EDITOR

#include "ESQLConnection.h"
#include "ESQLExecution.h"
#include "ESQLFileLayer.h"
#include "Misc/Paths.h"

FESQLInspection::FESQLInspection() : Copy(MakeUnique<ESQL::FConnection>()) {}
FESQLInspection::~FESQLInspection() { Copy->Close(); }

FESQLResult FESQLInspection::Read(const FESQLStatement& Statement) const
{
	check(IsInGameThread());
	if (!Copy->Get()) return FESQLResult::Error(EESQLStatus::Closed, TEXT("Snapshot unavailable."));
	const TAtomic<bool> Cancelled{false};
	auto Result = ESQL::Execution::Read(Copy->Get(), Statement, Limits, Cancelled);
	Result.Revision = Info.Revision;
	return Result;
}

FESQLResult FESQLInspection::OpenSave(const FString& Path, TSharedPtr<FESQLInspection>& Out)
{
	check(IsInGameThread());
	FESQLProfile Profile;
	Profile.Id = TEXT("inspector");
	Profile.Role = EESQLRole::Inspector;
	Profile.OpenMode = EESQLOpenMode::ReadOnly;
	Profile.Storage = EESQLStorage::Image;
	Profile.Path = Path;
	FESQLResult Result = Profile.Validate();
	if (!Result.IsSuccess()) return Result;
	if (!ESQL::FileLayer::Register()) return FESQLResult::Error(EESQLStatus::Unsupported, TEXT("File layer unavailable."));
	auto View = MakeShared<FESQLInspection>();
	Result = View->Copy->Open(Profile);
	if (!Result.IsSuccess()) return Result;
	View->Info.Source = TEXT("Save · ") + Path;
	View->Info.Revision = INDEX_NONE;
	FESQLStatement Query;
	Query.Sql = TEXT("SELECT name FROM sqlite_schema WHERE type='table' AND name='esql_meta'");
	Result = View->Read(Query);
	if (!Result.IsSuccess()) return Result;
	if (!Result.Rows.IsEmpty())
	{
		Query.Sql = TEXT("SELECT profile,world_id,revision FROM esql_meta WHERE id=1");
		Result = View->Read(Query);
		if (!Result.IsSuccess() || Result.Rows.Num() != 1 || Result.Rows[0][0].Type != EESQLType::Text ||
			Result.Rows[0][1].Type != EESQLType::Text || Result.Rows[0][2].Type != EESQLType::Integer || Result.Rows[0][2].IntegerValue < 0)
			return FESQLResult::Error(EESQLStatus::Damaged, TEXT("Unreadable save identity or revision."));
		View->Info.Source += TEXT(" · ") + Result.Rows[0][0].TextValue + TEXT(" · ") + Result.Rows[0][1].TextValue;
		View->Info.Revision = Result.Rows[0][2].IntegerValue;
	}
	Out = MoveTemp(View);
	return {};
}

void ESQL::FPlay::Record(const FString& Name, double DurationMs, const FESQLResult& Result)
{
	if (Samples.Num() == 1024) Samples.RemoveAt(0, 128, EAllowShrinking::No);
	Samples.Add(FSample{Name, FPlatformTime::Seconds(), DurationMs, Result.Steps, !Result.IsSuccess()});
}

void ESQL::FPlay::Describe(FESQLPlayInfo& Out) const
{
	Out.Source = Source;
	Out.Profile = Profile;
	Out.Instance = Instance;
	Out.bReplica = bReplica;
	Out.Catalog = Catalog;
	Out.CatalogGeneration = Generation;
	TMap<FString, FESQLQueryCost> Top;
	const double Since = FPlatformTime::Seconds() - 60.;
	for (const FSample& Item : Samples)
	{
		if (Item.At < Since) continue;
		auto& Stats = Top.FindOrAdd(Item.Name);
		Stats.Name = Item.Name;
		Stats.TotalMs += Item.DurationMs;
		Stats.SlowestMs = FMath::Max(Stats.SlowestMs, Item.DurationMs);
		Stats.MaxSteps = FMath::Max(Stats.MaxSteps, Item.Steps);
		++Stats.Calls;
		if (Item.bFailed) ++Stats.Failures;
	}
	Top.GenerateValueArray(Out.Queries);
	Out.Queries.Sort([](const auto& A, const auto& B){return A.TotalMs > B.TotalMs;});
}
#endif
