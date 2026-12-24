// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "CoreMinimal.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ESQLSession.h"
#include "ESQLPIE.h"
#include "ESQLSubsystem.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"

namespace ESQLProbe
{
class FCheckPIEPair final : public IAutomationLatentCommand
{
public:
	explicit FCheckPIEPair(FAutomationTestBase& InTest) : Test(InTest) {}

	virtual bool Update() override
	{
		if (bEnding)
		{
			if (!GEditor->IsPlaySessionInProgress())
			{
				return true;
			}
			if (GetCurrentRunTime() > 60.0)
			{
				Test.AddError(TEXT("PIE shutdown timed out."));
				return true;
			}
			return false;
		}

		TArray<UGameInstance*> Games;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (Context.WorldType == EWorldType::PIE && World && World->HasBegunPlay() && World->GetGameInstance())
			{
				Games.AddUnique(World->GetGameInstance());
			}
		}
		if (Games.Num() == 2)
		{
			Verify(Games);
		}
		else if (GetCurrentRunTime() < 45.0)
		{
			return false;
		}
		else
		{
			Test.AddError(FString::Printf(TEXT("Expected two running PIE game instances. Found %d."), Games.Num()));
		}
		if (GEditor->IsPlayingSessionInEditor())
		{
			GEditor->RequestEndPlayMap();
		}
		else if (GEditor->IsPlaySessionRequestQueued())
		{
			GEditor->CancelRequestPlaySession();
		}
		bEnding = true;
		return false;
	}

private:
	bool MakeCatalog(const FString& Path, const FString& Value, const FString& Extra = {})
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("catalog_fixture");
		Profile.InitialSchema = TEXT("CREATE TABLE mission(id TEXT PRIMARY KEY,reward INTEGER NOT NULL) STRICT;")
			TEXT("INSERT INTO mission VALUES(") + Value + TEXT(");") + Extra;
		TSharedPtr<FESQLSession> Source;
		if (!Test.TestTrue(TEXT("Create catalog fixture"), FESQLSession::Open(Profile, Source).IsSuccess())) return false;
		bool bCopied = false;
		Source->CopyTo(Path, [&](FESQLResult Result){ bCopied = Result.IsSuccess(); });
		Source->Close();
		return Test.TestTrue(TEXT("Write immutable catalog"), bCopied);
	}

	void CheckLive(FESQLSession& First, FESQLSession& Second, const FString& Root)
	{
		FESQLPlayInfo A, B;
		if (!Test.TestTrue(TEXT("PIE labels distinguish two worlds"), FESQLPIE::Describe(First, A) &&
			FESQLPIE::Describe(Second, B) && A.Source != B.Source)) return;
		const auto Drain = [&]
		{
			const double Deadline = FPlatformTime::Seconds() + 10.;
			while ((First.NumPending() || Second.NumPending()) && FPlatformTime::Seconds() < Deadline)
			{
				First.Update();
				Second.Update();
				FPlatformProcess::SleepNoStats(0);
			}
			if (First.NumPending() || Second.NumPending())
			{
				Test.AddError(TEXT("Play inspection timed out."));
				First.Close();
				Second.Close();
				return false;
			}
			return true;
		};
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT value,reward FROM marker CROSS JOIN catalog.mission");
		const auto Expect = [](const FESQLResult& Result, int64 Value, int64 Reward)
		{
			return Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0].Num() == 2 &&
				Result.Rows[0][0] == FESQLValue::Integer(Value) && Result.Rows[0][1] == FESQLValue::Integer(Reward);
		};
		const auto Write = [&]
		{
			FESQLCommand Cmd;
			Cmd.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE marker SET value=value+1");
			First.Write(MoveTemp(Cmd), [&](FESQLResult Result){ Test.TestTrue(TEXT("Marker committed"), Result.IsSuccess()); });
		};
		Write();
		TSharedPtr<FESQLInspection> Frozen;
		FESQLPIE::Capture(First, [&](FESQLResult Result, TSharedPtr<FESQLInspection> View)
		{
			if (!Result.IsSuccess()) Test.AddError(Result.Message);
			Frozen = MoveTemp(View);
		});
		bool bBusy = false;
		const int64 Ticket = FESQLPIE::Capture(First, [&](FESQLResult Result, TSharedPtr<FESQLInspection> View)
		{
			bBusy = Result.Status == EESQLStatus::Busy && !View;
		});
		Test.TestTrue(TEXT("One in-flight capture per world"), Ticket == 0 && bBusy);
		Write();
		bool bRead = false;
		First.Read(Query, [&](FESQLResult Result){ bRead = Expect(Result, 2, 10); });
		FESQLPlayInfo Info;
		Test.TestTrue(TEXT("Queued work visible before delivery"), FESQLPIE::Describe(First, Info) && Info.Pending == 4);
		if (!Drain() || !Test.TestTrue(TEXT("Frozen backup between two writes"), bRead && Frozen &&
			Frozen->GetInfo().Revision == 1 && Frozen->GetInfo().Source == A.Source &&
			Expect(Frozen->Read(Query), 1, 10))) return;
		Test.TestTrue(TEXT("Delivered cost and completed queue"), FESQLPIE::Describe(First, Info) &&
			Info.Revision == 2 && Info.Pending == 0 && Info.Queries.Num() == 1 &&
			Info.Queries[0].Calls == 1 && Info.Queries[0].MaxSteps > 0);
		FESQLStatement Unsafe;
		Unsafe.Sql = TEXT("DELETE FROM marker");
		Test.TestFalse(TEXT("Frozen world cannot be written"), Frozen->Read(Unsafe).IsSuccess());
		const FESQLKey Key({FESQLValue::Text(TEXT("beacon"))});
		const auto RewardIs = [&](const FESQLSession& Owner, int64 Reward)
		{
			const auto* Row = Owner.FindRow(TEXT("mission"), Key);
			return Row && Row->Num() == 2 && (*Row)[1] == FESQLValue::Integer(Reward);
		};
		int32 Calls = 0;
		const int64 Handle = First.WatchTable(TEXT("mission"), [&](int64, TConstArrayView<FESQLDelta> Batch)
		{
			++Calls;
			Test.TestTrue(TEXT("Catalog watcher sees new state"), Batch.Num() == 1 && Batch[0].Mask == 2 &&
				RewardIs(First, 90) && FESQLPIE::Describe(First, Info) && Info.CatalogGeneration == 1);
		});
		bool bSwapped = false;
		FESQLPIE::SwapCatalog(First, Root / TEXT("next.db"), [&](FESQLResult Result)
		{
			if (!Result.IsSuccess()) Test.AddError(Result.Message);
			bSwapped = Result.IsSuccess() && Calls == 1;
		});
		Test.TestTrue(TEXT("No early switch"), !bSwapped && RewardIs(First, 10) && RewardIs(Second, 10));
		if (!Drain()) return;
		First.Unwatch(Handle);
		Test.TestTrue(TEXT("Only selected session changes at update"), bSwapped && Calls == 1 &&
			RewardIs(First, 90) && RewardIs(Second, 10) && Expect(Frozen->Read(Query), 1, 10));
		const FString Dirty = Root / TEXT("original.db");
		if (!Test.TestTrue(TEXT("Set up external writer marker"), FFileHelper::SaveStringToFile(
			TEXT("test"), *(Dirty + TEXT("-wal"))))) return;
		bool bRefused = false;
		FESQLPIE::SwapCatalog(First, Dirty, [&](FESQLResult Result){ bRefused = Result.Status == EESQLStatus::InUse; });
		if (!Drain()) return;
		Test.TestTrue(TEXT("Unmerged sidecars cannot replace the catalog"), bRefused && RewardIs(First, 90));
		Test.TestTrue(TEXT("Remove external writer marker"), IFileManager::Get().Delete(*(Dirty + TEXT("-wal")), true));
		for (const TCHAR* File : {TEXT("schema.db"), TEXT("removed.db"), TEXT("version.db")})
		{
			bool bReopen = false;
			FESQLPIE::SwapCatalog(First, Root / File, [&](FESQLResult Result){ bReopen = Result.Status == EESQLStatus::SchemaMismatch; });
			if (!Drain()) return;
			Test.TestTrue(TEXT("Incompatible edits defer to reopen"), bReopen && RewardIs(First, 90) &&
				FESQLPIE::Describe(First, Info) && Info.CatalogGeneration == 1);
		}
		bool bOther = false;
		bRead = false;
		First.Read(Query, [&](FESQLResult Result){ bRead = Expect(Result, 2, 90); });
		Second.Read(Query, [&](FESQLResult Result){ bOther = Expect(Result, 0, 10); });
		if (Drain()) Test.TestTrue(TEXT("Joined SQL and original snapshot agree with their own catalogs"),
			bRead && bOther && Expect(Frozen->Read(Query), 1, 10));
	}

	void Verify(const TArray<UGameInstance*>& Games)
	{
		UESQLSubsystem* Owners[2] = { Games[0]->GetSubsystem<UESQLSubsystem>(), Games[1]->GetSubsystem<UESQLSubsystem>() };
		if (!Test.TestTrue(TEXT("Distinct subsystem owners"), Owners[0] && Owners[1] && Owners[0] != Owners[1]))
		{
			return;
		}
		const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-PIE-") + FGuid::NewGuid().ToString());
		if (!Test.TestTrue(TEXT("Unique scratch directory"), !FPaths::DirectoryExists(Root) && IFileManager::Get().MakeDirectory(*Root)))
		{
			return;
		}

		FESQLProfile Profile;
		Profile.Id = TEXT("shared_name");
		Profile.Storage = EESQLStorage::Durable;
		Profile.Path = Root / TEXT("world.db");
		Profile.CatalogPath = Root / TEXT("original.db");
		Profile.Resident.Add(FESQLResidentSpec{TEXT("mission"), {}, true});
		if (!MakeCatalog(Profile.CatalogPath, TEXT("'beacon',10")) ||
			!MakeCatalog(Root / TEXT("next.db"), TEXT("'beacon',90")) ||
			!MakeCatalog(Root / TEXT("schema.db"), TEXT("'beacon',20"), TEXT("ALTER TABLE mission ADD COLUMN extra TEXT;")) ||
			!MakeCatalog(Root / TEXT("removed.db"), TEXT("'another',20")) ||
			!MakeCatalog(Root / TEXT("version.db"), TEXT("'beacon',20"), TEXT("PRAGMA user_version=2;")))
		{
			IFileManager::Get().DeleteDirectory(*Root, false, true);
			return;
		}
		TSharedPtr<FESQLSession> Sessions[2];
		for (int32 Index = 0; Index < 2; ++Index)
		{
			Profile.InitialSchema = FString::Printf(TEXT("CREATE TABLE stamp(id INTEGER NOT NULL) STRICT; INSERT INTO stamp VALUES(%d);"), Index + 1);
			Profile.InitialSchema += TEXT("CREATE TABLE marker(value INTEGER NOT NULL) STRICT; INSERT INTO marker VALUES(0);");
			const FESQLResult Opened = Owners[Index]->OpenSession(Profile, Sessions[Index]);
			if (!Opened.IsSuccess())
			{
				Test.AddError(FString::Printf(TEXT("PIE instance %d open failed. %s"), Index, *Opened.Message));
				break;
			}
			Test.TestTrue(TEXT("Profile resolves in owning instance"), Owners[Index]->FindSession(Profile.Id) == Sessions[Index]);
		}
		Test.TestTrue(TEXT("Both sessions can use the same profile concurrently"), Sessions[0] && Sessions[1] && Sessions[0] != Sessions[1]);
		if (Sessions[0] && Sessions[1]) CheckLive(*Sessions[0], *Sessions[1], Root);
		for (int32 Index = 0; Index < 2; ++Index)
		{
			if (Sessions[Index])
			{
				Test.TestTrue(TEXT("Close only this instance"), Owners[Index]->CloseSession(Profile.Id).IsSuccess());
				Test.TestFalse(TEXT("Session unregistered"), Owners[Index]->FindSession(Profile.Id).IsValid());
				Sessions[Index].Reset();
			}
		}

		Profile.InitialSchema.Reset();
		Profile.OpenMode = EESQLOpenMode::OpenExisting;
		for (int32 Index = 0; Index < 2; ++Index)
		{
			const FESQLResult Opened = Owners[Index]->OpenSession(Profile, Sessions[Index]);
			if (!Test.TestTrue(TEXT("Reopen instance file"), Opened.IsSuccess() && Sessions[Index].IsValid()))
			{
				continue;
			}
			FESQLStatement Query;
			Query.Sql = TEXT("SELECT id FROM stamp");
			int32 Answers = 0;
			Sessions[Index]->Read(MoveTemp(Query), [&](FESQLResult Value)
			{
				++Answers;
				Test.TestTrue(TEXT("Only this world's value persisted"), Value.IsSuccess() && Value.Rows.Num() == 1
					&& Value.Rows[0].Num() == 1 && Value.Rows[0][0].IntegerValue == Index + 1);
			});
			Test.TestTrue(TEXT("Close drains reader"), Owners[Index]->CloseSession(Profile.Id).IsSuccess());
			Test.TestEqual(TEXT("Exactly one answer"), Answers, 1);
			Sessions[Index].Reset();
		}
		Test.TestFalse(TEXT("Unsuffixed world never created"), FPaths::FileExists(Profile.Path));
		Test.TestTrue(TEXT("Remove fixture"), IFileManager::Get().DeleteDirectory(*Root, false, true));
	}

	FAutomationTestBase& Test;
	bool bEnding = false;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLPIEIsolationTest, "UnrealExtendedSQL.PIE.Isolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLPIEIsolationTest::RunTest(const FString& Parameters)
{
	if (!TestTrue(TEXT("Idle editor"), GEditor && !GEditor->IsPlaySessionInProgress()))
	{
		return false;
	}
	// RequestPlaySession duplicates this transient copy. User settings stay untouched.
	ULevelEditorPlaySettings* Settings = NewObject<ULevelEditorPlaySettings>(GetTransientPackage());
	Settings->SetPlayNetMode(EPlayNetMode::PIE_Standalone);
	Settings->SetPlayNumberOfClients(2);
	Settings->SetRunUnderOneProcess(true);
	Settings->bLaunchSeparateServer = false;
	Settings->NewWindowWidth = 400;
	Settings->NewWindowHeight = 300;
	FRequestPlaySessionParams Params;
	Params.EditorPlaySettings = Settings;
	Params.bAllowOnlineSubsystem = false;
	Params.StartLocation = FVector::ZeroVector;
	GEditor->RequestPlaySession(Params);
	ADD_LATENT_AUTOMATION_COMMAND(ESQLProbe::FCheckPIEPair(*this));
	return true;
}
#endif
