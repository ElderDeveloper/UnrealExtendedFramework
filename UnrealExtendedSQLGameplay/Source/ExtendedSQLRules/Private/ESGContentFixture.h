// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContentInstall.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGAlarm.h"
#include "ESGSQLFixture.h"
#include "Interfaces/IPluginManager.h"

namespace ESG::Tests
{
	/** A copy of a file of the Gameplay editor, as the catalog of a test world. The test may change it like the editor. */
	struct FContentFile
	{
		FAutomationTestBase& Test;
		const FString Path;

		explicit FContentFile(FAutomationTestBase& InTest) :
			Test(InTest), Path(FPaths::ConvertRelativePathToFull(FPaths::Combine(FPlatformProcess::UserTempDir(),TEXT("ESG-") + FGuid::NewGuid().ToString() + TEXT(".catalog.db")))) {}
		~FContentFile() { Clear(); }
		FContentFile(const FContentFile&) = delete;

		void Clear() const
		{
			for (const TCHAR* End : {TEXT(""),TEXT(".edit"),TEXT(".edit-wal"),TEXT(".edit-shm"),TEXT(".edit.proof")}) IFileManager::Get().Delete(*(Path + End),false,false,true);
		}
		bool Take(const FString& File) const { return Test.TestEqual(File + TEXT(" is there"),IFileManager::Get().Copy(*Path,*File),uint32(COPY_OK)); }
		/** Run these statements on it. A world that has it open must be closed. */
		bool Edit(const TArray<FString>& Statements) const { return Statements.IsEmpty() || Write(Statements,{}); }
		/** A file of its own instead, with the tables and rows of this script. */
		bool Make(const FString& Script) const { return Write({},Script); }

	private:
		bool Write(const TArray<FString>& Statements, const FString& Script) const
		{
			auto& Files = IFileManager::Get();
			FESQLProfile Profile;
			Profile.Id = TEXT("content");
			Profile.Storage = EESQLStorage::Durable;
			Profile.Path = Path + TEXT(".edit");
			Profile.InitialSchema = Script;
			if (Script.IsEmpty())
			{
				Profile.OpenMode = EESQLOpenMode::OpenExisting;
				Files.Copy(*Profile.Path,*Path);
			}
			TSharedPtr<FESQLSession> Db;
			if (const auto Opened = FESQLSession::Open(Profile,Db); !Test.TestTrue(TEXT("The file opens for a change: ") + Opened.Message,Opened.IsSuccess())) return false;
			FString Problem;
			const auto Drain = [&]
			{
				const double End = FPlatformTime::Seconds() + 30;
				while (Db->NumPending() && FPlatformTime::Seconds() < End) { Db->Update(); FPlatformProcess::SleepNoStats(.001f); }
			};
			// A save of the editor can be longer than one command. Each part leaves a file without a loose end.
			const int32 Most = Profile.Limits.MaxStatements;
			for (int32 From = 0; From < Statements.Num() && Problem.IsEmpty(); From += Most)
			{
				FESQLCommand Command;
				for (int32 I = From; I < FMath::Min(From + Most,Statements.Num()); ++I) Command.Statements.AddDefaulted_GetRef().Sql = Statements[I];
				Db->Write(MoveTemp(Command),[&](FESQLResult Result) { if (!Result.IsSuccess()) Problem = Result.Message; });
				Drain();
			}
			// The editor saves a plain file without a log beside it.
			Files.Delete(*Path);
			Db->CopyTo(Path,[&](FESQLResult Result) { if (!Result.IsSuccess() && Problem.IsEmpty()) Problem = Result.Message; });
			Drain();
			Db->Close();
			return Test.TestEqual(TEXT("The file is changed"),Problem,FString());
		}
	};

	/** The example of this plugin, or a file of another folder. */
	inline FString ContentAt(const FString& Name)
	{
		const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQLGameplay"));
		return FPaths::IsRelative(Name) && Plugin ? FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("Samples") / Name) : Name;
	}

	/** Open the scope as Watch Gameplay Scope does. Stalled receives what a feature could not settle. */
	inline bool OpenScope(FSQLFixture& Sql, const FString& Scope, FJsonObject& Report, FString& Stalled)
	{
		Stalled.Reset();
		const auto Alarm = FESGAlarm::Start(Sql.Db.ToSharedRef(),Scope);
		if (!Sql.Test.TestTrue(TEXT("The alarm runs"),Alarm.IsValid())) return false;
		bool bOpened = false;
		Alarm->OnWake.AddLambda([&](const FString& Feature, const FESGResult& Result) { if (!Result.bAccepted) Stalled += Feature + TEXT(" ") + Result.Reason + TEXT(" ") + Result.Where + TEXT("\n"); });
		Alarm->OnOpened.AddLambda([&](const FESGResult& Result) { bOpened = true; Report.Values = Parse(Result.Output)->Values; });
		const bool bDone = Sql.Until(TEXT("The scope opens"),[&] { return bOpened; });
		Alarm->Stop();
		Sql.Drain();
		return bDone;
	}

	/** All rows of the scope as they are saved. */
	inline TSharedRef<FJsonObject> RowsOf(FSQLFixture& Sql, const FString& Scope)
	{
		TSharedPtr<FJsonObject> Stored;
		FESGRequest R;
		R.Scope = Scope;
		R.Issuer = TEXT("zz_probe");
		R.Request = TEXT("zz_state_") + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
		R.Now = 9007199254740991LL / 1000;
		R.Input = TEXT("{}");
		R.bPreview = true;
		R.Resolve = [&Stored](const FJsonObject&, const FJsonObject& State) { Stored = Clone(State); return TSharedPtr<FJsonObject>(); };
		Sql.Run(R);
		return Stored ? Stored.ToSharedRef() : MakeShared<FJsonObject>();
	}

	/** A world whose catalog is a file of the Gameplay editor. */
	struct FContentWorld
	{
		FContentFile File;
		FSQLFixture Sql;
		TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
		FString Stalled;
		double Seconds = 0;

		FContentWorld(FAutomationTestBase& Test, const FString& From) : File(Test), Sql(Test)
		{
			File.Take(ContentAt(From));
			Sql.Profile.CatalogPath = File.Path;
		}
		~FContentWorld() { if (Sql.Db) Sql.Db->Close(); }
		bool Watch(const TCHAR* Scope = TEXT("test_world"))
		{
			const double Began = FPlatformTime::Seconds();
			const bool bDone = OpenScope(Sql,Scope,*Report,Stalled);
			Seconds = FPlatformTime::Seconds() - Began;
			return bDone;
		}
		/** The designer saves something, and the world is opened again. */
		bool Edit(const TArray<FString>& Statements)
		{
			Sql.Db->Close();
			return File.Edit(Statements) && Sql.Reopen() && Watch();
		}
		int64 Count(const TCHAR* What) const { const auto* Row = Obj(*Report,TEXT("content")); return Row ? Int(*Row,What) : -1; }
		TSharedRef<FJsonObject> Rows(const TCHAR* Scope = TEXT("test_world")) { return RowsOf(Sql,Scope); }
	};
}
#endif
