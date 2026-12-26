// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGPlan.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

namespace ESG::Tests
{
	/** Shared disposable database for durable tests across gameplay providers. */
	struct FSQLFixture
	{
		FAutomationTestBase& Test;
		FESQLProfile Profile;
		TSharedPtr<FESQLSession> Db;
		int32 Notifications = 0;
		bool bKeepFiles = false;

		explicit FSQLFixture(FAutomationTestBase& InTest) : Test(InTest)
		{
			Profile.Id = TEXT("gameplay");
			Profile.Storage = EESQLStorage::Durable;
			Profile.InitialSchema = Schema();
			Profile.Path = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESG-") + FGuid::NewGuid().ToString() + TEXT(".db"));
			Profile.Limits.MaxRows = 8192;
			Profile.Limits.MaxReadSteps = 600000;
			Profile.Tracked = {TEXT("rule_scope")};
		}
		~FSQLFixture()
		{
			if (Db) Db->Close();
			if (bKeepFiles) return;
			for (auto End : {TEXT(""), TEXT("-wal"), TEXT("-shm")}) IFileManager::Get().Delete(*(Profile.Path + End));
		}
		bool Open()
		{
			const auto Status = FESQLSession::Open(Profile, Db);
			if (!Test.TestTrue(TEXT("open ") + Status.Message, Status.IsSuccess())) return false;
			Db->ConfigureCaches(128);
			Db->WatchTable(TEXT("rule_scope"), [this](int64, TConstArrayView<FESQLDelta>){ ++Notifications; });
			return true;
		}
		bool Reopen()
		{
			Db->Close();
			Db.Reset();
			Profile.InitialSchema.Reset();
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
			return Open();
		}
		void Drain()
		{
			const double End = FPlatformTime::Seconds() + 8;
			while (Db->NumPending() && FPlatformTime::Seconds() < End)
			{
				Db->Update();
				FPlatformProcess::SleepNoStats(.001f);
			}
			Test.TestEqual(TEXT("all replies"), Db->NumPending(), 0);
		}
		FESGResult Run(const FESGRequest& R)
		{
			auto Reply = MakeShared<FESGResult>();
			Submit(Db.ToSharedRef(), R, [Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
			Drain();
			return *Reply;
		}
		/** Send a trusted plan and assert its durable outcome. Use Run for non-terminal failures. */
		FESGResult Send(const TCHAR* Key, const TCHAR* Body, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Actor = TEXT("alice"))
		{
			FESGRequest R;
			R.Scope = TEXT("test_world");
			R.Issuer = Actor;
			R.Request = Key;
			R.Input = Body;
			R.Now = Now;
			auto Reply = Run(R);
			Test.TestTrue(FString(Key) + TEXT(" ") + Reply.Reason, Reply.bTerminal && Reply.bAccepted == !*Failure && Reply.Reason == Failure);
			return Reply;
		}
	};
}
#endif
