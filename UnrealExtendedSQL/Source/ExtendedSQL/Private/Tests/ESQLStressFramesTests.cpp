// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWrites.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Testing/EFTestHelpers.h"

// Writes that join one frame, with invalid and refused groups, saves and suspends between the joins.
// Pass -ESQLSeed= and -ESQLScale= for other or longer histories.
namespace ESQL::StressFrames
{
	static int32 Argument(const TCHAR* Name, int32 Default)
	{
		FParse::Value(FCommandLine::Get(), Name, Default);
		return Default;
	}

	struct FRig
	{
		EFTest::FScopedGameInstance Game;
		FESQLProfile Profile;
		TSharedPtr<FESQLSession> Session;
		UESQLFrameWriter* Frames = nullptr;
		TArray<FString> Files;

		~FRig()
		{
			if (Session) Game.GetSubsystem<UESQLSubsystem>()->CloseSession(Profile.Id);
			for (const FString& File : Files) IFileManager::Get().Delete(*File);
		}

		bool Open()
		{
			Profile.Id = TEXT("frames");
			Profile.InitialSchema = TEXT("CREATE TABLE log(id INTEGER PRIMARY KEY AUTOINCREMENT,entry INTEGER NOT NULL) STRICT;");
			Profile.Resident = {{TEXT("log"), {}, false}};
			Frames = Game.GetSubsystem<UESQLFrameWriter>();
			return Frames && Game.GetSubsystem<UESQLSubsystem>()->OpenSession(Profile, Session).IsSuccess() &&
				Session->LoadContract(TEXT("INSERT INTO log(entry) SELECT :entry WHERE :allowed=1"),
					TEXT(R"({"id":"note","mode":"write","version":1,"expect_rows":[1],"refused_as":["not_allowed"],"parameters":[
						{"id":"arg_1","name":"entry","type":"int64"},{"id":"arg_2","name":"allowed","type":"bool"}]})")).IsSuccess();
		}

		static FESQLNamedCommand Note(int64 Entry, bool bAllowed = true)
		{
			FESQLNamedCommand Call;
			Call.Command = TEXT("note");
			Call.Inputs.Add(TEXT("entry"), FESQLValue::Integer(Entry));
			Call.Inputs.Add(TEXT("allowed"), FESQLValue::Integer(bAllowed));
			return Call;
		}

		void Tick() { FWorldDelegates::OnWorldPostActorTick.Broadcast(Game.GetWorld(), LEVELTICK_All, .016f); }

		bool Drain()
		{
			const double Deadline = FPlatformTime::Seconds() + 30;
			do
			{
				Session->Update();
				FPlatformProcess::SleepNoStats(0);
			}
			while (Session->NumPending() && FPlatformTime::Seconds() < Deadline);
			return !Session->NumPending();
		}

		void Copy()
		{
			Files.Add(FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-StressFrames-") + FGuid::NewGuid().ToString() + TEXT(".db")));
			Session->CopyTo(Files.Last(), [](FESQLResult){});
		}

		TArray<int64> Log() const
		{
			TArray<FESQLTableImage> Images;
			TArray<TPair<int64, int64>> Rows;
			Session->CaptureResidents({TEXT("log")}, Images);
			for (const auto& Row : Images[0].Rows) Rows.Add({Row[0].IntegerValue, Row[1].IntegerValue});
			Rows.Sort();
			TArray<int64> Entries;
			for (const auto& Row : Rows) Entries.Add(Row.Value);
			return Entries;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressFramesInvalid, "UnrealExtendedSQL.Stress.Frames.InvalidGroup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressFramesInvalid::RunTest(const FString&)
{
	using namespace ESQL::StressFrames;
	FRig Rig;
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	int32 Good = 0;
	FString Told;
	const auto Join = [&](int64 Entry)
	{
		Told.Reset();
		FESQLNamedCommand Typo = Rig.Note(0);
		Typo.Command = TEXT("typo");
		Rig.Frames->Enqueue(Rig.Session.ToSharedRef(), TEXT("first"), {Rig.Note(Entry)}, [&](FESQLResult R){ Good += R.IsSuccess(); });
		Rig.Frames->Enqueue(Rig.Session.ToSharedRef(), TEXT("broken"), {Typo}, [&](FESQLResult R){ Told = R.Message; });
		Rig.Frames->Enqueue(Rig.Session.ToSharedRef(), TEXT("last"), {Rig.Note(Entry + 1)}, [&](FESQLResult R){ Good += R.IsSuccess(); });
	};
	// The platform suspends the game in the frame of the broken group. Nothing after this call may run again.
	Join(1);
	const auto Suspended = Rig.Session->Suspend();
	TestTrue(TEXT("A broken group does not stop the final sync. ") + Suspended.Message, Suspended.IsSuccess());
	TestTrue(TEXT("Its participant knows. ") + Told, !Told.IsEmpty());
	TestTrue(TEXT("The valid groups are stored"), Good == 2 && Rig.Log() == TArray<int64>({1, 2}));
	Rig.Drain();

	Join(3);
	Rig.Copy();
	if (!TestTrue(TEXT("Save"), Rig.Drain() && IFileManager::Get().FileExists(*Rig.Files.Last()))) return false;
	Rig.Tick();
	Rig.Drain();
	TestTrue(TEXT("Saved with both valid groups"), Good == 4 && Rig.Log() == TArray<int64>({1, 2, 3, 4}));

	Join(5);
	const auto Closed = Rig.Game.GetSubsystem<UESQLSubsystem>()->CloseSession(Rig.Profile.Id);
	Rig.Session.Reset();
	TestTrue(TEXT("Close reports its own outcome. ") + Closed.Message, Closed.IsSuccess() && Good == 6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressFramesPaused, "UnrealExtendedSQL.Stress.Frames.PausedGame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressFramesPaused::RunTest(const FString&)
{
	using namespace ESQL::StressFrames;
	FRig Rig;
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	// The engine ticks the real world here, because it decides which delegates a paused one still sends.
	auto* World = Rig.Game.GetWorld();
	World->GetWorldSettings()->SetPauserPlayerState(World->SpawnActor<APlayerState>());
	if (!TestTrue(TEXT("Paused"), World->IsPaused())) return false;
	int32 Replies = 0;
	Rig.Frames->Enqueue(Rig.Session.ToSharedRef(), TEXT("menu"), {Rig.Note(1)}, [&](FESQLResult R){ Replies += R.IsSuccess(); });
	for (int32 I = 0; I < 3; ++I)
	{
		World->Tick(LEVELTICK_All, .016f);
		Rig.Drain();
	}
	TestTrue(TEXT("A write from the pause menu is stored while the game is paused"), Replies == 1 && Rig.Log() == TArray<int64>{1});
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	Rig.Frames->Enqueue(Rig.Session.ToSharedRef(), TEXT("menu"), {Rig.Note(2)}, [&](FESQLResult R){ Replies += R.IsSuccess(); });
	World->Tick(LEVELTICK_All, .016f);
	Rig.Drain();
	TestTrue(TEXT("And after it resumes"), Replies == 2 && Rig.Log() == TArray<int64>{1, 2});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressFramesModel, "UnrealExtendedSQL.Stress.Frames.RandomFrames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressFramesModel::RunTest(const FString&)
{
	using namespace ESQL::StressFrames;
	const int32 Seed = Argument(TEXT("ESQLSeed="), 20261223), Scale = Argument(TEXT("ESQLScale="), 1);
	FRandomStream Random(Seed);
	FRig Rig;
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	struct FMember { int32 Replies = 0; bool bSuccess = false; int64 Revision = 0, Changes = 0; };
	struct FGroup { FName Name; TArray<int64> Entries; TArray<int32> Members; bool bValid = true; };
	TArray<FMember> Members;
	TArray<FGroup> Waiting, Sent;
	TArray<int64> Expected;
	int64 NextEntry = 0;
	int32 Step = 0;
	const auto Dispatch = [&](FGroup Group)
	{
		if (Group.bValid) Expected.Append(Group.Entries);
		Sent.Add(MoveTemp(Group));
	};
	const auto DispatchAll = [&]()
	{
		for (auto& Group : Waiting) Dispatch(MoveTemp(Group));
		Waiting.Reset();
	};
	for (Step = 0; Step < 400 * Scale; ++Step)
	{
		FString Last;
		for (int32 Joins = Random.RandRange(0, 14); Joins > 0; --Joins)
		{
			const int32 Kind = Random.RandRange(0, 99);
			if (Kind < 80)
			{
				const FName Name(TEXT("system"), Random.RandRange(1, 5));
				auto* Group = Waiting.FindByPredicate([&](const FGroup& G){ return G.Name == Name; });
				if (!Group)
				{
					Group = &Waiting.AddDefaulted_GetRef();
					Group->Name = Name;
				}
				// A crowd can exceed the statements one command may hold. It fails together, like any other invalid group.
				for (int32 Crowd = Random.RandRange(0, 60) ? 1 : 40; Crowd > 0; --Crowd)
				{
					TArray<FESQLNamedCommand> Calls;
					for (int32 I = Random.RandRange(1, 3); I > 0; --I)
					{
						const bool bAllowed = Random.RandRange(0, 40) != 0;
						Group->bValid &= bAllowed;
						Group->Entries.Add(++NextEntry);
						Calls.Add(Rig.Note(NextEntry, bAllowed));
						if (!Random.RandRange(0, 60)) { Calls.Last().Command = TEXT("typo"); Group->bValid = false; }
					}
					Group->bValid &= Group->Entries.Num() <= Rig.Profile.Limits.MaxStatements;
					const int32 Member = Members.AddDefaulted();
					Group->Members.Add(Member);
					Rig.Frames->Enqueue(Rig.Session.ToSharedRef(), Name, MoveTemp(Calls), [&Members, Member](FESQLResult R)
					{
						auto& Seen = Members[Member];
						++Seen.Replies;
						Seen.bSuccess = R.IsSuccess();
						Seen.Revision = R.Revision;
						Seen.Changes = R.Changes;
					});
				}
			}
			else if (Kind < 88)
			{
				Last += TEXT(" flush");
				const FName Name(TEXT("system"), Random.RandRange(1, 5));
				const int32 Index = Waiting.IndexOfByPredicate([&](const FGroup& G){ return G.Name == Name; });
				TestEqual(TEXT("Flush finds the group"), Rig.Frames->FlushSQLFrameGroup(Rig.Profile.Id, Name), Index != INDEX_NONE);
				if (Index != INDEX_NONE)
				{
					Dispatch(MoveTemp(Waiting[Index]));
					Waiting.RemoveAt(Index);
				}
			}
			else if (Kind < 92)
			{
				Last += TEXT(" save");
				DispatchAll();
				Rig.Copy();
				if (!TestTrue(FString::Printf(TEXT("Seed %d, step %d: saved"), Seed, Step), Rig.Drain() && IFileManager::Get().FileExists(*Rig.Files.Last()))) return false;
				IFileManager::Get().Delete(*Rig.Files.Pop());
			}
			else if (Kind < 96)
			{
				Last += TEXT(" suspend");
				DispatchAll();
				const auto Result = Rig.Session->Suspend();
				if (!TestTrue(FString::Printf(TEXT("Seed %d, step %d: suspended. %s"), Seed, Step, *Result.Message), Result.IsSuccess())) return false;
			}
			else Rig.Session->Update();
		}
		Rig.Tick();
		DispatchAll();
		if (!Rig.Drain()) return false;
		const auto Log = Rig.Log();
		FString Problem = Log == Expected ? FString() : FString::Printf(TEXT("%d rows stored, %d expected"), Log.Num(), Expected.Num());
		int64 Previous = 0;
		for (const auto& Group : Sent)
			for (const int32 Index : Group.Members)
			{
				const auto& Seen = Members[Index];
				const auto& First = Members[Group.Members[0]];
				if (Seen.Replies != 1 || Seen.bSuccess != Group.bValid || Seen.Revision != First.Revision ||
					(Group.bValid && (Seen.Changes != Group.Entries.Num() || Seen.Revision < Previous)))
					Problem = FString::Printf(TEXT("a member of %s got %d replies"), *Group.Name.ToString(), Seen.Replies);
				if (Group.bValid) Previous = Seen.Revision;
			}
		Sent.Reset();
		if (!TestTrue(FString::Printf(TEXT("Seed %d, step %d after%s: %s"), Seed, Step, *Last, *Problem), Problem.IsEmpty())) return false;
	}
	AddInfo(FString::Printf(TEXT("%d members in %d frames, %d rows stored."), Members.Num(), Step, Expected.Num()));
	return true;
}

#endif
