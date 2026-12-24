// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLVerifyCommandlet.h"

#include "ESQLSession.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, ESQLProbeEditor)
DEFINE_LOG_CATEGORY_STATIC(LogESQLVerify, Log, All);

namespace
{
	bool VerifySession(const FString& Directory)
	{
		FESQLProfile Profile;
		Profile.Path = Directory / TEXT("world.db");
		Profile.InitialSchema = TEXT("CREATE TABLE progress(id INTEGER PRIMARY KEY); INSERT INTO progress VALUES(17)");
		const FString Input = TEXT(R"({"format":1,"id":"commandlet","databases":{"world":{"storage":"durable"}},"budgets":{"queue_depth":2,"max_rows":1}})");
		const FESQLResult Parsed = FESQLProfile::FromJson(Input, TEXT("world"), Profile);
		if (!Parsed.IsSuccess() || Profile.Format != 1 || Profile.Storage != EESQLStorage::Durable ||
			Profile.Limits.MaxQueueDepth != 2 || Profile.Limits.MaxRows != 1)
		{
			UE_LOG(LogESQLVerify, Error, TEXT("Unexpected profile or limits. %s"), *Parsed.Message);
			return false;
		}
		FESQLProfile Invalid = Profile;
		Invalid.Role = EESQLRole::Replica;
		if (Invalid.Validate().IsSuccess()) return false;
		Invalid = Profile;
		Invalid.Limits.MaxRows = 0;
		if (Invalid.Validate().IsSuccess()) return false;
		Invalid = Profile;
		Invalid.Format = 2;
		if (Invalid.Validate().IsSuccess()) return false;

		TSharedPtr<FESQLSession> Session, Competing;
		const FESQLResult Opened = FESQLSession::Open(Profile, Session);
		if (!Opened.IsSuccess())
		{
			UE_LOG(LogESQLVerify, Error, TEXT("Could not open the commandlet world. %s"), *Opened.Message);
			return false;
		}
		Profile.InitialSchema.Reset();
		Profile.OpenMode = EESQLOpenMode::OpenExisting;
		Profile.Id = TEXT("second_owner");
		if (FESQLSession::Open(Profile, Competing).Status != EESQLStatus::InUse || Competing) return false;

		FESQLStatement Query;
		Query.Sql = TEXT("SELECT id FROM progress");
		int32 Responses = 0;
		bool bCorrect = false;
		Session->Read(MoveTemp(Query), [&](FESQLResult Result)
		{
			++Responses;
			bCorrect = IsInGameThread() && Result.IsSuccess() && Result.Rows.Num() == 1 &&
				Result.Rows[0].Num() == 1 && Result.Rows[0][0].IntegerValue == 17;
		});
		return Session->Close().IsSuccess() && bCorrect && Responses == 1 && Session->NumPending() == 0;
	}
}

int32 UESQLVerifyCommandlet::Main(const FString& Params)
{
	if (!IsRunningCommandlet()) return 1;
	const FString Directory = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Verify-") + FGuid::NewGuid().ToString());
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Directory) || !Files.MakeDirectory(*Directory)) return 1;
	const bool bVerified = VerifySession(Directory);
	if (!Files.DeleteDirectory(*Directory, true, true) || !bVerified)
	{
		UE_LOG(LogESQLVerify, Error, TEXT("ESQLVerify failed session verification or cleanup."));
		return 1;
	}
	UE_LOG(LogESQLVerify, Display, TEXT("ESQLVerify PASS. Profile, role, quotas, exclusive ownership and read drain verified."));
	return 0;
}
