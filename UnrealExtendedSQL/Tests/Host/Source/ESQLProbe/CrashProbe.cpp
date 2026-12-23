// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "CoreMinimal.h"
#include "ESQLSession.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace ESQLProbe
{
// The external driver owns the disposable directory and inspects a private copy after a kill.
bool RunCrashCase(const FString& Directory)
{
#if ESQL_PROBE
	FString Mode;
	FString UserDir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir) || UserDir.IsEmpty() || FPaths::IsRelative(UserDir)
		|| !FParse::Value(FCommandLine::Get(), TEXT("ESQLMode="), Mode)
		|| !FPaths::FileExists(Directory / TEXT("Probe.marker")))
	{
		return false;
	}
	const auto Save = [&Directory](const TCHAR* Name, const FString& Value, uint32 Flags = 0)
	{
		return FFileHelper::SaveStringToFile(Value, *(Directory / Name),
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), Flags);
	};
	const auto Fail = [&Save](const FString& Why)
	{
		Save(TEXT("Failure.txt"), Why);
		return false;
	};
	const bool bSeed = Mode == TEXT("seed");
	const bool bStop = Mode == TEXT("stop");
	const bool bLoop = Mode == TEXT("loop");
	if (!bSeed && !bStop && !bLoop && Mode != TEXT("verify"))
	{
		return Fail(TEXT("Unknown crash case"));
	}
	FESQLProfile Profile;
	Profile.Id = TEXT("crash_probe");
	Profile.Storage = EESQLStorage::Durable;
	Profile.Path = Directory / TEXT("Crash.db");
	if (bSeed)
	{
		Profile.InitialSchema = TEXT("CREATE TABLE counter(id INTEGER PRIMARY KEY, revision INTEGER NOT NULL, padding TEXT NOT NULL) STRICT;")
			TEXT("CREATE INDEX counter_revision ON counter(revision);")
			TEXT("WITH RECURSIVE n(id) AS (SELECT 1 UNION ALL SELECT id+1 FROM n WHERE id<128) ")
			TEXT("INSERT INTO counter SELECT id,0,printf('%0500d',id) FROM n;");
	}
	else
	{
		Profile.OpenMode = EESQLOpenMode::OpenExisting;
	}

	if (bStop)
	{
		int32 Operation = -1;
		if (!FParse::Value(FCommandLine::Get(), TEXT("ESQLOp="), Operation) || Operation < 0)
		{
			return Fail(TEXT("Expected a nonnegative file operation number"));
		}
		FESQLSession::SetStopAfter(Operation);
	}
	TSharedPtr<FESQLSession> World;
	FESQLResult Result = FESQLSession::Open(Profile, World);
	if (!Result.IsSuccess())
	{
		return Fail(TEXT("Open failed. ") + Result.Message);
	}
	FESQLStatement Query;
	Query.Sql = TEXT("SELECT min(revision),max(revision),count(*) FROM counter");
	int64 Revision = -1;
	FString Failure;
	World->Read(MoveTemp(Query), [&](FESQLResult Read)
	{
		if (Read.IsSuccess() && Read.Rows.Num() == 1 && Read.Rows[0].Num() == 3
			&& Read.Rows[0][0].IntegerValue == Read.Rows[0][1].IntegerValue && Read.Rows[0][2].IntegerValue == 128)
		{
			Revision = Read.Rows[0][0].IntegerValue;
		}
		else
		{
			Failure = TEXT("Damaged or partial state. ") + Read.Message;
		}
	});
	const double Deadline = FPlatformTime::Seconds() + 30.0;
	while (Revision < 0 && Failure.IsEmpty() && FPlatformTime::Seconds() < Deadline)
	{
		World->Update();
		FPlatformProcess::SleepNoStats(0);
	}
	if (Revision < 0 || ((bSeed || bStop) && Revision != 0))
	{
		World->Close();
		return Fail(Failure.IsEmpty() ? TEXT("Unexpected initial revision") : Failure);
	}
	if (!Save(TEXT("Opened.txt"), LexToString(Revision)))
	{
		World->Close();
		return false;
	}

	if (bLoop || bStop)
	{
		FESQLStatement Write;
		Write.Sql = TEXT("UPDATE counter SET revision=revision+1");
		Write.ExpectedChanges = 128;
		FESQLCommand Command;
		Command.Statements.Add(MoveTemp(Write));
		do
		{
			// Touch both the table and its index. Only completed commits receive a marker.
			World->Write(Command, [&](FESQLResult Commit)
			{
				if (!Commit.IsSuccess())
				{
					Failure = TEXT("Commit failed. ") + Commit.Message;
				}
				else if (!Save(TEXT("Ack.txt"), LexToString(++Revision) + TEXT("\n"), FILEWRITE_Append | FILEWRITE_AllowRead))
				{
					Failure = TEXT("Unable to record commit acknowledgment");
				}
			});
			while (World->NumPending() > 0 && FPlatformTime::Seconds() < Deadline)
			{
				World->Update();
				FPlatformProcess::SleepNoStats(0);
			}
			World->Update();
		}
		while (bLoop && Failure.IsEmpty() && FPlatformTime::Seconds() < Deadline);
	}
	Result = World->Close();
	if (bStop)
	{
		const int32 Operations = FESQLSession::GetOperationCount();
		FESQLSession::SetStopAfter(-1);
		if (Revision != 1 || Operations <= 0 || !Save(TEXT("Operations.txt"), LexToString(Operations)))
		{
			return Fail(TEXT("Expected one commit and a nonempty operation trace. ") + Failure);
		}
	}
	if (!Failure.IsEmpty() || !Result.IsSuccess() || bLoop)
	{
		return Fail(Failure.IsEmpty() ? TEXT("Unexpected close. ") + Result.Message : Failure);
	}
	return true;
#else
	return false;
#endif
}
}
