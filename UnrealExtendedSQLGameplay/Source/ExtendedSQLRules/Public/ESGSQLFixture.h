// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGPlan.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace ESG::Tests
{
	/** -ESGVerifyImages runs every plan twice, on shared rows and on a copy, and reads each commit back. */
	inline bool IsStrict() { return FParse::Param(FCommandLine::Get(),TEXT("ESGVerifyImages")); }
	/** How often a handler of a test runs for a number of plans. */
	inline int32 Calls(int32 Plans) { return IsStrict() ? 2 * Plans : Plans; }

	/** Shared disposable database for durable tests across gameplay providers. */
	struct FSQLFixture
	{
		FAutomationTestBase& Test;
		FESQLProfile Profile;
		TSharedPtr<FESQLSession> Db;
		int32 Notifications = 0, Looks = 0;
		bool bKeepFiles = false;
		TArray<FString> Copies;

		explicit FSQLFixture(FAutomationTestBase& InTest) : Test(InTest)
		{
			Profile.Id = TEXT("gameplay");
			Profile.Storage = EESQLStorage::Durable;
			Profile.InitialSchema = Schema();
			Profile.Path = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESG-") + FGuid::NewGuid().ToString() + TEXT(".db"));
			SetSessionLimits(Profile.Limits);
			Profile.Tracked = {TEXT("rule_scope")};
		}
		~FSQLFixture()
		{
			if (Db) Db->Close();
			if (bKeepFiles) return;
			Copies.Add(Profile.Path);
			for (const FString& File : Copies) for (auto End : {TEXT(""), TEXT("-wal"), TEXT("-shm"), TEXT(".proof")}) IFileManager::Get().Delete(*(File + End));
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
		/** Keep a copy of the world as it is now. Load takes the world back to it. */
		bool Save()
		{
			Copies.Add(Profile.Path + FString::Printf(TEXT(".copy_%d"), Copies.Num()));
			return Swap(Copies.Last(), Profile.Path);
		}
		bool Load(int32 Copy) { return Swap(Profile.Path, Copies[Copy]); }
		bool Swap(const FString& To, const FString& From)
		{
			auto& Files = IFileManager::Get();
			Db->Close();
			for (auto End : {TEXT(""), TEXT("-wal"), TEXT("-shm"), TEXT(".proof")})
			{
				Files.Delete(*(To + End));
				if (Files.FileExists(*(From + End))) Files.Copy(*(To + End), *(From + End));
			}
			return Reopen();
		}
		void Drain()
		{
			const double End = FPlatformTime::Seconds() + 60;
			while (Db->NumPending() && FPlatformTime::Seconds() < End)
			{
				Db->Update();
				FPlatformProcess::SleepNoStats(.001f);
			}
			Test.TestEqual(TEXT("all replies"), Db->NumPending(), 0);
		}
		/** Pump until something has happened. The limit only ends a failed test. */
		bool Until(const TCHAR* What, TFunctionRef<bool()> Done)
		{
			const double End = FPlatformTime::Seconds() + 60;
			while (!Done() && FPlatformTime::Seconds() < End)
			{
				Db->Update();
				FPlatformProcess::SleepNoStats(.001f);
			}
			return Test.TestTrue(What, Done());
		}
		/** A saved fact, without a trace of the question. */
		int64 Value(const TCHAR* Key, const TCHAR* Owner = TEXT("alice"), const TCHAR* Scope = TEXT("test_world"))
		{
			FESGRequest R;
			R.Scope = Scope;
			R.Issuer = Owner;
			R.Request = TEXT("look_") + LexToString(++Looks);
			// A preview never moves the clock. After a reopen only the saved one is known.
			R.Now = 1000000000;
			R.bPreview = true;
			R.Input = FString::Printf(TEXT(R"({"do":"rule_read","key":"%s"})"), Key);
			return Int(*Parse(Run(R).Output), TEXT("value"), -1);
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
