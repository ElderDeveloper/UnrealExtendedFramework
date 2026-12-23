// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLTwinCommandlet.h"

#include "ESQLSession.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogESQLTwin, Log, All);

int32 UESQLTwinCommandlet::Main(const FString& Params)
{
	FString Root, Json;
	FESQLProfile Profile;
	TArray<FString> Audits;
	if (!FParse::Value(*Params, TEXT("TwinRoot="), Root) || FPaths::IsRelative(Root) ||
		!FFileHelper::LoadFileToString(Json, *(Root / TEXT("Source/profile.json"))) ||
		!FFileHelper::LoadFileToString(Profile.InitialSchema, *(Root / TEXT("World.sql"))) ||
		!FFileHelper::LoadFileToStringArray(Audits, *(Root / TEXT("Audit.sql"))) || Audits.Num() != 34)
	{
		UE_LOG(LogESQLTwin, Error, TEXT("Supply -TwinRoot with the absolute TwinProbe output directory."));
		return 1;
	}
	Profile.CatalogPath = Root / TEXT("Catalog.db");
	if (!FESQLProfile::FromJson(Json, TEXT("world"), Profile).IsSuccess() || Profile.Id != TEXT("twin") ||
		Profile.Storage != EESQLStorage::Memory || Profile.OpenMode != EESQLOpenMode::Create) return 1;

	// A complete content census is an offline validation job.
	constexpr int32 WorldTables = 68;
	Profile.Limits.MaxStatements = WorldTables;
	Profile.Limits.MaxReadSteps = 1000000;
	Profile.Limits.ReadTimeoutMs = 15000;
	TSharedPtr<FESQLSession> Session;
	const FESQLResult Opened = FESQLSession::Open(Profile, Session);
	if (!Opened.IsSuccess())
	{
		UE_LOG(LogESQLTwin, Error, TEXT("Twin open failed. %s"), *Opened.Message);
		return 1;
	}
	bool bWrite = false, bRead = false;
	constexpr int64 Expected[] = {133, 22656, 28851, 19281, 157534};
	int64 Totals[UE_ARRAY_COUNT(Expected)] = {};
	int64 PeakSteps = 0;
	int32 Completed = 0;
	for (int32 Index = 0; Index < Audits.Num(); ++Index)
	{
		FESQLStatement Audit;
		Audit.Sql = MoveTemp(Audits[Index]);
		Session->Read(MoveTemp(Audit), [&, Index](FESQLResult Result)
		{
			if (!Result.IsSuccess() || Result.Rows.Num() != 1 || Result.Rows[0].Num() != UE_ARRAY_COUNT(Expected))
			{
				UE_LOG(LogESQLTwin, Error, TEXT("Census batch %d failed after %lld steps. %s"),
					Index, Result.Steps, *Result.Message);
				return;
			}
			for (int32 I = 0; I < Result.Rows[0].Num(); ++I)
			{
				if (Result.Rows[0][I].Type != EESQLType::Integer) return;
				Totals[I] += Result.Rows[0][I].IntegerValue;
			}
			PeakSteps = FMath::Max(PeakSteps, Result.Steps);
			++Completed;
		});
	}

	FESQLCommand Visit;
	TArray<FString> Reads;
	for (int32 I = 0; I < WorldTables; ++I)
	{
		auto& Insert = Visit.Statements.AddDefaulted_GetRef();
		Insert.Sql = FString::Printf(TEXT("INSERT INTO visit_%03d VALUES('traveler',:score)"), I);
		Insert.Parameters.Add(TEXT("score"), FESQLValue::Integer(I));
		Insert.ExpectedChanges = 1;
		Reads.Add(FString::Printf(TEXT("SELECT score FROM visit_%03d WHERE id='traveler' AND score=%d"), I, I));
	}
	Session->Write(MoveTemp(Visit), [&](FESQLResult Result)
	{
		bWrite = Result.IsSuccess() && Result.Changes == WorldTables;
		if (!bWrite) UE_LOG(LogESQLTwin, Error, TEXT("Twin transaction failed. %s"), *Result.Message);
	});
	FESQLStatement Verify;
	Verify.Sql = FString::Join(Reads, TEXT(" UNION ALL "));
	Session->Read(MoveTemp(Verify), [&](FESQLResult Result)
	{
		bRead = Result.IsSuccess() && Result.Rows.Num() == WorldTables;
		if (!bRead) UE_LOG(LogESQLTwin, Error, TEXT("Twin readback failed. %s"), *Result.Message);
	});
	if (!Session->Close().IsSuccess() || Completed != Audits.Num() || !bWrite || !bRead) return 1;
	for (int32 I = 0; I < UE_ARRAY_COUNT(Expected); ++I)
	{
		if (Totals[I] == Expected[I]) continue;
		UE_LOG(LogESQLTwin, Error, TEXT("Census metric %d returned %lld, expected %lld."), I, Totals[I], Expected[I]);
		return 1;
	}
	UE_LOG(LogESQLTwin, Display, TEXT("Verified %d census batches. Peak %lld VM steps."), Completed, PeakSteps);
	UE_LOG(LogESQLTwin, Display, TEXT("ESQLTwin PASS. 133 catalog tables, 22656 rows, 28851 JSON documents, ")
		TEXT("19281 distinct paths, 157534 occurrences and 68 writable world tables."));
	return 0;
}
