// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "CoreMinimal.h"
#include "ESQLSession.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace ESQLProbe
{
static bool RunGeneration(const FString& Dir, int32 Point)
{
#if ESQL_PROBE
	int32 Seed = 0;
	FString UserDir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir) || FPaths::IsRelative(UserDir)
		|| !FPaths::FileExists(Dir / TEXT("Generation.marker"))
		|| !FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Seed) || Seed < 1) return false;
	const auto Text = [&](const TCHAR* File, const FString& Contents)
	{
		return FFileHelper::SaveStringToFile(Contents, *(Dir / File), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	const auto Fail = [&](const FString& Reason)
	{
		Text(TEXT("GenerationFailure.txt"), Reason);
		return false;
	};
	const FESQLSlot Slot{Dir / TEXT("slot")}, Deleted{Dir / TEXT("discard")};
	FESQLGeneration Saved;
	const bool bVerify = FParse::Param(FCommandLine::Get(), TEXT("ESQLVerifySlot"));
	const bool bKill = FParse::Param(FCommandLine::Get(), TEXT("ESQLKill"));
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("voyage");
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = TEXT("CREATE TABLE pilot(id INTEGER PRIMARY KEY,credits INTEGER NOT NULL,x INTEGER NOT NULL) STRICT;");
	Release.WorldSeed = TEXT("INSERT INTO pilot VALUES(1,100,0) ON CONFLICT(id) DO NOTHING;");
	FESQLProfile Profile;
	Profile.Id = Plan.ProfileId;
	Profile.Storage = EESQLStorage::Durable;
	Profile.OpenMode = EESQLOpenMode::OpenExisting;
	Profile.Path = Dir / TEXT("Active.db");
	Profile.bManagedWorld = true;
	// The default read limit is 50 ms. On a busy PC that would fail a healthy case.
	Profile.Limits.ReadTimeoutMs = 60000;
	TSharedPtr<FESQLSession> Session;
	auto Pump = [&](const bool& bDone)
	{
		const double End = FPlatformTime::Seconds() + 30;
		while (!bDone && FPlatformTime::Seconds() < End)
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(0.001f);
		}
		if (!bDone) Session->Close();
		return bDone;
	};
	FString Unread;
	const auto Read = [&](int64& Credits, int64& X)
	{
		bool bDone = false, bOk = false;
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT credits,x,revision FROM pilot,esql_meta");
		Session->Read(Query, [&](FESQLResult R)
		{
			bDone = true;
			Unread = R.Message;
			if (R.IsSuccess() && R.Rows.Num() == 1 && R.Rows[0].Num() == 3 && R.Revision == R.Rows[0][2].IntegerValue)
			{
				Credits = R.Rows[0][0].IntegerValue;
				X = R.Rows[0][1].IntegerValue;
				bOk = true;
			}
		});
		return Pump(bDone) && bOk;
	};
	if (bVerify)
	{
		const bool bMarked = FPaths::FileExists(Deleted.Directory / TEXT("esql.delete"));
		FESQLGeneration Other;
		const auto Deletion = Deleted.Latest(Other);
		if ((bMarked && Deletion.Status != EESQLStatus::NotFound) ||
			(!Deletion.IsSuccess() && Deletion.Status != EESQLStatus::NotFound)) return Fail(TEXT("Deleted slot visible"));
		auto Result = Slot.Latest(Saved);
		if (!Result.IsSuccess() || Saved.Number < 2 || Saved.Number > 3)
			return Fail(TEXT("No verified fallback. ") + Result.Message);
		Result = FESQLSession::Open(Profile, Session);
		if (!Result.IsSuccess()) return Fail(TEXT("Active WAL recovery failed. ") + Result.Message);
		int64 Credits = 0, X = -1;
		if (!Read(Credits, X) || (Credits != 65 && Credits != 100) || (X != 0 && X != Seed))
			return Fail(FString::Printf(TEXT("Partial active state. Credits %lld, position %lld. %s"), Credits, X, *Unread));
		const int64 ActiveRevision = Session->GetRevision();
		Session->Close();
		Session.Reset();
		Profile.Path.Reset();
		Profile.Storage = EESQLStorage::Memory;
		Profile.OpenMode = EESQLOpenMode::Create;
		Profile.SnapshotPath = Saved.Path;
		Result = FESQLSession::Open(Profile, Session);
		int64 Balance = 0, Position = -1;
		if (!Result.IsSuccess() || !Read(Balance, Position) || Session->GetRevision() != Saved.Meta.Revision)
			return Fail(TEXT("Reopen failed. ") + Result.Message);
		Session->Close();
		if (Saved.Number == 3)
		{
			if (Balance != 65 || Position != Seed || !Saved.Actors || Saved.Actors->Bytes != TArray<uint8>{1, 3, 7} ||
				Saved.Actors->Revision != Saved.Meta.Revision) return Fail(TEXT("Incomplete pair."));
		}
		else if (Balance != 100 || Position != 0 || Saved.Actors) return Fail(TEXT("Fallback changed."));
		return Text(TEXT("Verified.json"), FString::Printf(
			TEXT("{\"generation\":%lld,\"revision\":%lld,\"active_revision\":%lld,\"credits\":%lld,\"x\":%lld,\"seed\":%d}"),
			Saved.Number, Saved.Meta.Revision, ActiveRevision, Credits, X, Seed));
	}

	if (Point < 0 || FPaths::FileExists(Profile.Path))
		return Fail(TEXT("Fresh directory and boundary required."));
	auto Status = Deleted.Prepare(Plan, Saved);
	if (!Status.IsSuccess()) return Fail(TEXT("Prepare discard slot. ") + Status.Message);
	Status = Slot.Prepare(Plan, Saved);
	if (!Status.IsSuccess()) return Fail(TEXT("Create. ") + Status.Message);
	FESQLUpgradeReport Report;
	Status = FESQLWorld::Prepare(Plan, Saved.Path, Profile.Path, Report);
	if (!Status.IsSuccess()) return Fail(TEXT("Start. ") + Status.Message);
	Status = FESQLSession::Open(Profile, Session);
	if (!Status.IsSuccess()) return Fail(TEXT("Open. ") + Status.Message);
	const auto Copy = [&](TOptional<FESQLActorSnapshot> Actors)
	{
		bool bDone = false;
		FESQLResult Result;
		Session->SaveSlot(Slot, MoveTemp(Actors), [&](FESQLResult R, FESQLGeneration Published)
		{
			Result = MoveTemp(R);
			Saved = MoveTemp(Published);
			bDone = true;
		});
		if (!Pump(bDone)) return FESQLResult::Error(EESQLStatus::Failed, TEXT("No copy reply."));
		return Result;
	};
	Status = Copy({});
	if (!Status.IsSuccess() || Saved.Number != 2) return Fail(TEXT("Baseline. ") + Status.Message);
	if (!Text(TEXT("Previous.txt"), Saved.Path)) return false;

	FESQLCommand Purchase;
	Purchase.bFullSync = true;
	auto& Debit = Purchase.Statements.AddDefaulted_GetRef();
	Debit.Sql = TEXT("UPDATE pilot SET credits=credits-35 WHERE id=1 AND credits>=35");
	Debit.ExpectedChanges = 1;
	Session->OnCollect().AddLambda([Seed](FESQLCommand& Collection)
	{
		auto& Update = Collection.Statements.AddDefaulted_GetRef();
		Update.Sql = TEXT("UPDATE pilot SET x=:position WHERE id=1");
		Update.Parameters.Add(TEXT("position"), FESQLValue::Integer(Seed));
		Update.ExpectedChanges = 1;
	});
	FESQLResult PurchaseReply;
	bool bAnswered = false;
	FESQLStorageProbe::Arm(Point, bKill);
	Session->Write(MoveTemp(Purchase), [&](FESQLResult R) { PurchaseReply = MoveTemp(R); bAnswered = true; });
	// Keep the fault ordinal independent of whether the writer ran before the game thread.
	if (!Pump(bAnswered))
	{
		FESQLStorageProbe::Disarm();
		return Fail(TEXT("No purchase completion."));
	}
	Status = Session->Suspend();
	if (Status.IsSuccess() && PurchaseReply.IsSuccess())
	{
		Status = Copy(FESQLActorSnapshot{Session->GetWorldId(), Session->GetRevision() + 1, {1, 3, 7}});
		if (Status.IsSuccess()) Status = Slot.Prune(2);
		if (Status.IsSuccess()) Status = Deleted.Delete();
	}
	Session->OnCollect().Clear();
	const auto Closed = Session->Close();
	auto Trace = FESQLStorageProbe::Disarm();
	if (!bAnswered || Trace.Num() < Point || bKill) return Fail(TEXT("Missing reply or unreachable boundary."));
	if (!Point && (!Status.IsSuccess() || !Closed.IsSuccess() || !PurchaseReply.IsSuccess()))
		return Fail(Status.Message + TEXT(" ") + Closed.Message + TEXT(" ") + PurchaseReply.Message);
	const auto Outcome = [](const FESQLResult& R)
	{
		return R.IsSuccess() ? TEXT("ok") : R.Status == EESQLStatus::OutcomeUnknown ? TEXT("unknown") : TEXT("refused");
	};
	return Text(TEXT("Trace.txt"), FString::Join(Trace, TEXT("\n"))) && Text(TEXT("Reason.txt"), Status.Message) && Text(TEXT("Outcome.txt"),
		FString::Printf(TEXT("%s %s %s"), Outcome(PurchaseReply), Outcome(Status), Outcome(Closed)));
#else
	return false;
#endif
}

bool RunGenerationCase(const FString& Dir)
{
	int32 Count = 0, Point = -1;
	if (!FParse::Value(FCommandLine::Get(), TEXT("ESQLBatch="), Count))
	{
		FParse::Value(FCommandLine::Get(), TEXT("ESQLBoundary="), Point);
		return RunGeneration(Dir, Point);
	}
	if (Count <= 0 || Count > 4096 || FParse::Param(FCommandLine::Get(), TEXT("ESQLKill")) ||
		!FPaths::FileExists(Dir / TEXT("Generation.marker"))) return false;
	// Error returns use independent worlds. A subsequent process opens all the
	// results, including those of the separate children stopped at each boundary.
	const bool bVerify = FParse::Param(FCommandLine::Get(), TEXT("ESQLVerifySlot"));
	for (int32 I = 1; I <= Count; ++I)
	{
		const auto Case = [&](const TCHAR* Kind)
		{
			return Dir / FString::Printf(TEXT("%s_%d"), Kind, I) / TEXT("Saved/ESQLProbe");
		};
		if (!RunGeneration(Case(TEXT("error")), I)) return false;
		if (bVerify && !RunGeneration(Case(TEXT("stop")), I)) return false;
	}
	return true;
}
}
