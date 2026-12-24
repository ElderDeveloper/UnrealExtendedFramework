// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "CoreMinimal.h"

#include "ESQLLedger.h"
#include "ESQLWorld.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"

namespace ESQLProbe
{
bool RunTransferCase(const FString& Directory, int32 Stop)
{
	if (Stop < -1 || Stop > 3 || !IFileManager::Get().MakeDirectory(*Directory, true)) return false;
	const auto Fail = [&](const FString& Why)
	{
		FFileHelper::SaveStringToFile(Why, *(Directory / TEXT("TransferFailure.txt")));
		return false;
	};
	const auto Open = [&](const FString& Name, TSharedPtr<FESQLSession>& Session)
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("transfer_probe");
		Profile.Path = Directory / (Name + TEXT(".db"));
		Profile.OpenMode = EESQLOpenMode::OpenExisting;
		Profile.Storage = EESQLStorage::Durable;
		Profile.bManagedWorld = true;
		if (Stop >= 0)
		{
			FESQLWorldPlan Plan;
			Plan.ProfileId = Profile.Id;
			auto& Initial = Plan.Releases.AddDefaulted_GetRef();
			Initial.Version = 1;
			Initial.Schema = TEXT("CREATE TABLE wallet(id TEXT PRIMARY KEY,credits INTEGER NOT NULL CHECK(credits>=0)) STRICT;");
			Initial.WorldSeed = TEXT("INSERT INTO wallet VALUES('ada',100) ON CONFLICT(id) DO NOTHING;");
			FESQLUpgradeReport Report;
			auto Made = FESQLWorld::Prepare(Plan, {}, Profile.Path, Report);
			if (!Made.IsSuccess()) return Fail(TEXT("Create. ") + Made.Message);
		}
		auto Started = FESQLSession::Open(Profile, Session);
		return Started.IsSuccess() || Fail(TEXT("Open. ") + Started.Message);
	};
	TSharedPtr<FESQLSession> A, B;
	if (!Open(TEXT("Source"), A) || !Open(TEXT("Destination"), B)) return false;
	ON_SCOPE_EXIT { A->Close(); B->Close(); };
	auto Interrupt = [Stop](int32 Phase)
	{
		if (Stop == Phase) FPlatformMisc::RequestExitWithStatus(true, 85, TEXT("LedgerProbe"));
	};
	Interrupt(0);
	FESQLLedger Ledger(A.ToSharedRef());
	FESQLTransfer Move{A->GetWorldId(), B->GetWorldId(), TEXT("move_001"), TEXT("ada"), 35};
	const auto Adjust = [](const FString& Id, int64 Delta)
	{
		FESQLCommand Body;
		auto& Step = Body.Statements.AddDefaulted_GetRef();
		Step.Sql = TEXT("UPDATE wallet SET credits=credits+:delta WHERE id=:id AND credits+:delta>=0");
		Step.ExpectedChanges = 1;
		Step.Parameters.Add(TEXT("id"), FESQLValue::Text(Id));
		Step.Parameters.Add(TEXT("delta"), FESQLValue::Integer(Delta));
		return Body;
	};
	const double Deadline = FPlatformTime::Seconds() + 15;
	const auto Wait = [&]
	{
		while ((A->NumPending() || B->NumPending()) && FPlatformTime::Seconds() < Deadline)
		{
			A->Update();
			B->Update();
			FPlatformProcess::SleepNoStats(0);
		}
		return !A->NumPending() && !B->NumPending();
	};
	FString Failure;
	int32 Completed = 0;
	auto Reply = [&](FESQLResult Result)
	{
		++Completed;
		if (!Result.IsSuccess()) Failure = TEXT("Ledger failed. ") + Result.Message;
	};
	if (Stop >= 0)
	{
		Ledger.Transfer(B.ToSharedRef(), Move, Adjust, Reply, [&](EESQLTransferPhase Phase)
		{
			Interrupt(static_cast<int32>(Phase) + 1);
		});
		Wait();
		return Fail(TEXT("Did not reach requested crash point. ") + Failure);
	}
	const auto Inspect = [&](int64 ExpectedA, int64 ExpectedB, int64 Count)
	{
		int32 Matches = 0;
		for (auto World : {A, B})
		{
			FESQLStatement Query;
			Query.Sql = TEXT("SELECT credits,(SELECT count(*) FROM esql_transfer),")
				TEXT("(SELECT count(*) FROM esql_transfer WHERE phase=0) FROM wallet WHERE id='ada'");
			World->Read(MoveTemp(Query), [&, Expected = World == A ? ExpectedA : ExpectedB](FESQLResult R)
			{
				if (R.IsSuccess() && R.Rows.Num() == 1 && R.Rows[0][0].IntegerValue == Expected &&
					R.Rows[0][1].IntegerValue == Count && R.Rows[0][2].IntegerValue == 0) ++Matches;
			});
		}
		if (!Wait()) { A->Close(); B->Close(); return false; }
		return Matches == 2;
	};
	Ledger.RecoverTransfers(B.ToSharedRef(), Move.Destination, Adjust, Reply);
	if (!Wait() || Completed != 1 || !Failure.IsEmpty()) return Fail(TEXT("Recovery. ") + Failure);
	// A crash before debit has no durable intent. Retry that original ID after verifying recovery alone.
	const bool bBeforeDebit = Inspect(100, 100, 0);
	if (!bBeforeDebit && !Inspect(65, 135, 1)) return Fail(TEXT("Recovery lost or duplicated a value."));
	for (int32 Retry = 0; Retry < 2; ++Retry)
	{
		Ledger.Transfer(B.ToSharedRef(), Move, Adjust, Reply);
		if (!Wait() || Completed != Retry + 2 || !Failure.IsEmpty() || !Inspect(65, 135, 1))
			return Fail(TEXT("Retry. ") + Failure);
	}
	if (!A->Close().IsSuccess() || !B->Close().IsSuccess()) return Fail(TEXT("Close failed."));
	const FString Report = FString::Printf(TEXT("{\"passed\":true,\"before_debit\":%s,\"source\":65,\"destination\":135,\"retries\":2}"),
		bBeforeDebit ? TEXT("true") : TEXT("false"));
	return FFileHelper::SaveStringToFile(Report, *(Directory / TEXT("Transfer.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
}
