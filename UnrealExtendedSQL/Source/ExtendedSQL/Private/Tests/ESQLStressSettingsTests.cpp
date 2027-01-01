// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSettings.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLSubsystem.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Testing/EFTestHelpers.h"

// Random defaults, overrides and resets of settings against a model, with refused commands and reopened saves between them.
// Pass -ESQLSeed= and -ESQLScale= for other or longer histories.
namespace ESQL::StressSettings
{
	static int32 Argument(const TCHAR* Name, int32 Default)
	{
		FParse::Value(FCommandLine::Get(), Name, Default);
		return Default;
	}

	struct FSetting { FESQLValue Value, Default; };

	static FESQLValue RandomValue(FRandomStream& Random, EESQLType Type)
	{
		static const int64 Integers[] = {0, 1, -1, 7, MAX_int64, MIN_int64, 9007199254740993};
		static const double Reals[] = {0.5, 1.0, -2.25, 1e308, 5e-324, 0.1, 9007199254740993.0};
		static const TCHAR* Texts[] = {TEXT(""), TEXT("0"), TEXT("1.0"), TEXT("NULL"), TEXT("it's \"quoted\""), TEXT("\u015Fifre"), TEXT("TRUE")};
		const int32 Index = Random.RandRange(0, 6);
		return Type == EESQLType::Integer ? FESQLValue::Integer(Integers[Index]) : Type == EESQLType::Real ? FESQLValue::Real(Reals[Index]) :
			FESQLValue::Text(Texts[Index]);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressSettingsTest, "UnrealExtendedSQL.Stress.Settings.RandomHistories",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressSettingsTest::RunTest(const FString&)
{
	using namespace ESQL::StressSettings;
	const int32 Seed = Argument(TEXT("ESQLSeed="), 20261223), Scale = Argument(TEXT("ESQLScale="), 1);
	FRandomStream Random(Seed);
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	FESQLProfile Profile;
	Profile.Id = TEXT("settings");
	Profile.InitialSchema = UESQLSettings::Schema();
	Profile.Resident.Add({TEXT("sql_config"), {}, false});
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), Owner && Owner->OpenSession(Profile, Session).IsSuccess())) return false;
	const auto Drain = [&]()
	{
		const double Deadline = FPlatformTime::Seconds() + 30;
		do
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(0);
		}
		while (Session->NumPending() && FPlatformTime::Seconds() < Deadline);
		return !Session->NumPending();
	};
	const EESQLType Types[] = {EESQLType::Integer, EESQLType::Real, EESQLType::Text};
	TMap<FString, FSetting> Model;
	int32 Refused = 0, Accepted = 0;
	for (int32 Step = 0; Step < 600 * Scale; ++Step)
	{
		const int32 Kind = Random.RandRange(0, 99);
		FString Last;
		FESQLCommand Command;
		TMap<FString, FSetting> Next = Model;
		bool bValid = true;
		if (Kind < 40)
		{
			Last = TEXT("defaults");
			TMap<FString, FESQLValue> Values;
			for (int32 I = Random.RandRange(0, 3) ? Random.RandRange(1, 5) : 80; I > 0; --I)
			{
				const int32 Which = Random.RandRange(0, 59);
				const FString Key = FString::Printf(TEXT("group%d.key%d"), Which % 4, Which);
				if (Values.Contains(Key)) continue;
				// A changed type is refused with everything beside it.
				const auto Type = Types[Random.RandRange(0, 200) ? Which % 3 : Random.RandRange(0, 2)];
				const auto Value = Values.Add(Key, RandomValue(Random, Type));
				auto* Old = Next.Find(Key);
				if (!Old) Next.Add(Key, {Value, Value});
				else
				{
					bValid &= Old->Default.Type == Type;
					if (Old->Value == Old->Default) Old->Value = Value;
					Old->Default = Value;
				}
			}
			if (!TestTrue(TEXT("Defaults"), UESQLSettings::Defaults(Values, Command).IsSuccess())) return false;
		}
		else if (Kind < 85)
		{
			const int32 Which = Random.RandRange(0, 62);
			const FString Key = FString::Printf(TEXT("group%d.key%d"), Which % 4, Which);
			const bool bReset = Kind >= 75;
			Last = bReset ? TEXT("reset") : TEXT("set");
			const auto Type = Types[Random.RandRange(0, 9) ? Which % 3 : Random.RandRange(0, 2)];
			const auto Value = RandomValue(Random, Type);
			if (!TestTrue(TEXT("Change"), UESQLSettings::Change(Key, bReset ? nullptr : &Value, Command).IsSuccess())) return false;
			auto* Old = Next.Find(Key);
			bValid = Old && (bReset || Old->Default.Type == Type);
			if (bValid) Old->Value = bReset ? Old->Default : Value;
		}
		else if (Kind < 90)
		{
			Last = TEXT("save and load");
			const FString Path = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-StressSettings-") + FGuid::NewGuid().ToString() + TEXT(".db"));
			Session->CopyTo(Path, [](FESQLResult){});
			if (!TestTrue(TEXT("Save"), Drain() && IFileManager::Get().FileExists(*Path))) return false;
			Owner->CloseSession(Profile.Id);
			Session.Reset();
			Profile.InitialSchema.Reset();
			Profile.SnapshotPath = Path;
			const bool bLoaded = Owner->OpenSession(Profile, Session).IsSuccess();
			IFileManager::Get().Delete(*Path);
			if (!TestTrue(TEXT("Load"), bLoaded)) return false;
		}
		else continue;
		if (Command.Statements.Num())
		{
			// Settings can join a larger transaction, which then decides for all of them.
			if (!Random.RandRange(0, 9))
			{
				auto& Guard = Command.Statements.AddDefaulted_GetRef();
				Guard.Sql = TEXT("UPDATE sql_config SET value=value WHERE key='nobody'");
				Guard.ExpectedChanges = 1;
				bValid = false;
			}
			bool bStored = false;
			Session->Write(MoveTemp(Command), [&](FESQLResult R){ bStored = R.IsSuccess(); });
			if (!Drain()) return false;
			if (!TestEqual(FString::Printf(TEXT("Seed %d, step %d: %s is accepted"), Seed, Step, *Last), bStored, bValid)) return false;
			if (bValid) Model = MoveTemp(Next);
			++(bValid ? Accepted : Refused);
		}
		TMap<FString, FESQLValue> All;
		bool bSame = true;
		for (int32 Group = 0; Group < 4; ++Group)
		{
			const FString Prefix = FString::Printf(TEXT("group%d."), Group);
			const auto Found = UESQLSettings::ByPrefix(*Session, Prefix);
			for (const auto& Pair : Found) bSame &= Pair.Key.StartsWith(Prefix);
			All.Append(Found);
		}
		bSame &= All.Num() == Model.Num();
		for (const auto& Pair : Model)
		{
			FESQLValue Default;
			bSame &= All.FindRef(Pair.Key) == Pair.Value.Value && UESQLSettings::Lookup(*Session, Pair.Key, Default, true) && Default == Pair.Value.Default;
		}
		if (!TestTrue(FString::Printf(TEXT("Seed %d, step %d: settings after %s"), Seed, Step, *Last), bSame)) return false;
	}
	// The pin of a new node is empty, as is the key of Watch SQL Config Changes for all settings.
	TestEqual(TEXT("An empty prefix returns every setting"), UESQLSettings::ByPrefix(*Session, FString()).Num(), Model.Num());
	AddInfo(FString::Printf(TEXT("%d commands stored and %d refused over %d settings."), Accepted, Refused, Model.Num()));
	Owner->CloseSession(Profile.Id);
	return true;
}

#endif
