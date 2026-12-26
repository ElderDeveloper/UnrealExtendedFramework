// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSubsystem.h"
#include "ESQLWrites.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "ESQLEvents.h"
#include "ESQLSettings.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLBundlesTest, "UnrealExtendedSQL.Session.Bundles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLBundlesTest::RunTest(const FString&)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Bundles-") + FGuid::NewGuid().ToString());
	const FString Content = Root / TEXT("SQL");
	const FString Saved = Root / TEXT("Saved");
	const FString Id = TEXT("counter");
	if (IFileManager::Get().DirectoryExists(*Root) || !IFileManager::Get().MakeDirectory(*(Content / Id), true)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	if (!TestNotNull(TEXT("SQL subsystem"), Owner)) return false;
	const auto Put = [&](const TCHAR* File, const FString& Value)
	{
		return FFileHelper::SaveStringToFile(Value, *(Content / Id / File));
	};
	if (!Put(TEXT("world.sql"), TEXT("CREATE TABLE counts(id INTEGER PRIMARY KEY, value INTEGER NOT NULL) STRICT;")) ||
		!Put(TEXT("seed.sql"), TEXT("INSERT INTO counts VALUES (1,5);")) ||
		!Put(TEXT("inc.sql"), TEXT("UPDATE counts SET value=value+1 WHERE id=1")) ||
		!Put(TEXT("inc.contract.json"), TEXT(R"({"id":"increment","version":1,"mode":"write","parameters":[],"expect_rows":[1]})")) ||
		!Put(TEXT("twice.sql"), TEXT("UPDATE counts SET value=value*2 WHERE id=1")) ||
		!Put(TEXT("twice.contract.json"), TEXT(R"({"id":"double_count","version":1,"mode":"write","parameters":[],"expect_rows":[1]})")) ||
		!Put(TEXT("query.sql"), TEXT("SELECT value FROM counts WHERE id=1")) ||
		!Put(TEXT("query.contract.json"), TEXT(R"({"id":"lookup","version":1,"mode":"read","cardinality":"one","parameters":[],
			"columns":[{"id":"amount","alias":"value","type":"int64"}]})"))) return false;

	const auto Open = [&](const FString& Slot, bool bCreate = true)
	{
		return Owner->OpenBundle(Id, Slot, bCreate, Content, Saved);
	};
	FString Error;
	TestTrue(TEXT("Blueprint open and close nodes"), Owner->FindFunction(TEXT("OpenDurableProfile")) &&
		Owner->FindFunction(TEXT("CloseProfile")) && Owner->FindFunction(TEXT("GetDurableProfilePath")) &&
		Owner->FindFunction(TEXT("LoadBundleRelease")));
	FESQLRelease Missing;
	TestFalse(TEXT("Reject unsafe bundle name"), Owner->LoadBundleRelease(TEXT("../unsafe"), Missing, Error));
	TestTrue(TEXT("Reject unsafe slot path"), Owner->GetDurableProfilePath(Id, TEXT("../unsafe")).IsEmpty());
	const FString Path = Owner->GetDurableProfilePath(Id, TEXT("main"));
	TestTrue(TEXT("Profile and slot scopes"), !FPaths::IsRelative(Path) &&
		Path.Contains(TEXT("/ExtendedSQL/Bundles/profile_counter/slot_main.db")));
	TestFalse(TEXT("Reject blank slot"), Owner->OpenDurableProfile(Id, {}, Error));
	TestFalse(TEXT("Reject traversal"), Open(TEXT("../bad")).IsSuccess());
	if (!TestTrue(TEXT("Legacy query-only memory bundle"), Open({}).IsSuccess() && Owner->CloseProfile(Id, Error))) return false;
	if (!Put(TEXT("contracts.txt"), TEXT("inc\n../twice"))) return false;
	TestFalse(TEXT("Reject contract path"), Open({}).IsSuccess());
	if (!Put(TEXT("contracts.txt"), TEXT("inc\ninc"))) return false;
	TestFalse(TEXT("Reject duplicates"), Open({}).IsSuccess());
	if (!Put(TEXT("contracts.txt"), TEXT("inc\nmissing"))) return false;
	TestFalse(TEXT("Reject incomplete pairs"), Open({}).IsSuccess());
	if (!Put(TEXT("contracts.txt"), TEXT("# Both commands and a read\ninc\ntwice\nquery"))) return false;
	TestTrue(TEXT("Existing only refuses new slot"), Open(TEXT("a"), false).Status == EESQLStatus::NotFound);

	const auto Check = [&](const FString& Slot, bool bWrite, int64 Expected)
	{
		const auto Opened = Open(Slot);
		if (!TestTrue(TEXT("Bundle open. ") + Opened.Message, Opened.IsSuccess())) return false;
		const auto Session = Owner->FindSession(Id);
		if (!Session || Session->IsDurableAuthority() != !Slot.IsEmpty()) return false;
		ON_SCOPE_EXIT { Owner->CloseProfile(Id, Error); };
		const auto Write = MakeShared<FESQLResult>();
		const auto Read = MakeShared<FESQLResult>();
		if (bWrite)
		{
			TArray<FESQLNamedCommand> Batch;
			Batch.AddDefaulted_GetRef().Command = TEXT("increment");
			Batch.AddDefaulted_GetRef().Command = TEXT("double_count");
			Session->WriteBatch(MoveTemp(Batch), [Write](FESQLResult Value){ *Write = MoveTemp(Value); });
		}
		Session->ReadNamed(TEXT("lookup"), {}, [Read](FESQLResult Value){ *Read = MoveTemp(Value); });
		const double End = FPlatformTime::Seconds() + 5;
		while (Session->NumPending() && FPlatformTime::Seconds() < End)
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(0.001f);
		}
		return Session->NumPending() == 0 && Write->IsSuccess() && Read->IsSuccess() && Read->Rows.Num() == 1 &&
			Read->Rows[0].Num() == 1 && Read->Rows[0][0].IntegerValue == Expected;
	};
	TestTrue(TEXT("Multiple commands in memory"), Check({}, true, 12));
	if (!Put(TEXT("profile.json"), TEXT(R"({"format":1,"id":"counter","databases":{"world":{"storage":"durable"}}})"))) return false;
	TestFalse(TEXT("Storage mismatch"), Open({}).IsSuccess());
	TestTrue(TEXT("Create managed slot"), Check(TEXT("a"), true, 12));
	const auto Denied = Owner->OpenBundle(Id,TEXT("a"),false,Content,Saved,false,[](FESQLSession& Candidate)
	{
		return FESQLResult::Error(EESQLStatus::InvalidProfile, Candidate.IsManagedAuthority() ?
			TEXT("incompatible_catalog") : TEXT("invalid_session"));
	});
	TestTrue(TEXT("Reject before publishing the session"), Denied.Status == EESQLStatus::InvalidProfile &&
		Denied.Message == TEXT("incompatible_catalog") && !Owner->FindSession(Id));
	TestTrue(TEXT("Reopen preserves cursor and data tables, seed never reapplied"), Check(TEXT("a"), false, 12));
	TestTrue(TEXT("Independent slots"), Check(TEXT("b"), false, 5));
	{
		if (!Open(TEXT("a"), false).IsSuccess()) return false;
		int32 Collections = 0;
		ON_SCOPE_EXIT { Owner->CloseProfile(Id, Error); };
		const auto Original = Owner->FindSession(Id);
		Original->OnCollect().AddLambda([&Collections](FESQLCommand&) { ++Collections; });
		const auto Switch = [&](const FString& Slot) { return Owner->OpenBundle(Id, Slot, false, Content, Saved, true); };
		TestNotNull(TEXT("Switch node"), Owner->FindFunction(TEXT("SwitchSQLSave")));
		TestFalse(TEXT("Reject active slot"), Switch(TEXT("a")).IsSuccess());
		TestFalse(TEXT("Reject missing slot"), Switch(TEXT("missing")).IsSuccess());
		TestTrue(TEXT("Keep original session"), Owner->FindSession(Id) == Original && Original->IsOpen() && !Collections);
		const auto Refusal = Original->OnCollect().AddLambda([](FESQLCommand& Command)
		{
			auto& Statement = Command.Statements.AddDefaulted_GetRef();
			Statement.Sql = TEXT("UPDATE counts SET value=0 WHERE id=999");
			Statement.ExpectedChanges = 1;
		});
		TestTrue(TEXT("An unsuccessful flush leaves the original active"), !Switch(TEXT("b")).IsSuccess() &&
			Owner->FindSession(Id) == Original && Original->IsOpen() && Collections == 1);
		Original->OnCollect().Remove(Refusal);
		auto* Writer = Game.GetSubsystem<UESQLFrameWriter>();
		if (!Writer) return false;
		FESQLNamedCommand Increment;
		Increment.Command = TEXT("increment");
		int32 CommittedGroups = 0;
		Writer->Enqueue(Original.ToSharedRef(), TEXT("in_flight"), {Increment},
			[&](FESQLResult Result){ if (Result.IsSuccess()) ++CommittedGroups; });
		TestTrue(TEXT("Dispatch previous frame"), Writer->FlushSQLFrameGroup(Id, TEXT("in_flight")));
		Writer->Enqueue(Original.ToSharedRef(), TEXT("last_frame"), {Increment},
			[&](FESQLResult Result){ if (Result.IsSuccess()) ++CommittedGroups; });
		const auto Switched = Switch(TEXT("b"));
		TestTrue(TEXT("Switch to validated slot. ") + Switched.Message, Switched.IsSuccess());
		const auto Replacement = Owner->FindSession(Id);
		TestTrue(TEXT("One flush per switch attempt and expose replacement"), Collections == 2 && CommittedGroups == 2 && !Original->IsOpen() &&
			Replacement && Replacement != Original && Replacement->IsOpen());
	}
	TestTrue(TEXT("Both frame groups persisted to prior slot"), Check(TEXT("a"), false, 14));
#if ESQL_PROBE
	// Exercise the actual content-only sample in the isolated acceptance host.
	const FString Campaign = TEXT("campaign");
	const auto RunCampaign = [&](bool bPurchase)
	{
		const auto Status = Owner->OpenBundle(Campaign, TEXT("demo"), bPurchase, FPaths::ProjectContentDir() / TEXT("SQL"), Saved);
		if (!TestTrue(TEXT("Campaign bundle. ") + Status.Message, Status.IsSuccess())) return false;
		const auto Session = Owner->FindSession(Campaign);
		ON_SCOPE_EXIT { Owner->CloseProfile(Campaign, Error); };
		int32 Delivered = 0;
		FESQLEventOptions Options;
		Options.Table = TEXT("events");
		Options.Reader = TEXT("statistics");
		Options.Types = {TEXT("purchase")};
		auto Consumer = FESQLEventConsumer::Subscribe(Session.ToSharedRef(), Options,
			[&](int64 Through, const TArray<FESQLRecord>& Records)
			{
				TestEqual(TEXT("Purchase ID"), Through, int64(1));
				Delivered += Records.Num();
			}, [this](FESQLResult Result){ AddError(Result.Message); });
		if (!Consumer) return false;
		if (bPurchase)
		{
			const int64 Price = UESQLSettings::GetSQLConfigInteger(Owner, Campaign, TEXT("prices.ticket"));
			TArray<FESQLNamedCommand> Purchase;
			for (const TCHAR* Name : {TEXT("charge"), TEXT("record_purchase")})
			{
				auto& Call = Purchase.AddDefaulted_GetRef();
				Call.Command = Name;
				Call.Inputs = UESQLRead::BindInteger(TEXT("amount"), Price);
			}
			Session->WriteBatch(MoveTemp(Purchase), [this](FESQLResult Result){ TestTrue(TEXT("Purchase"), Result.IsSuccess()); });
		}
		const double End = FPlatformTime::Seconds() + 5;
		while (Session->NumPending() && FPlatformTime::Seconds() < End)
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(0.001f);
		}
		Consumer->Stop();
		const auto* Wallet = Session->FindRow(TEXT("wallet"), FESQLKey({ FESQLValue::Text(TEXT("main")) }));
		return !Session->NumPending() && Delivered == (bPurchase ? 1 : 0) && Wallet && (*Wallet)[1].IntegerValue == 15;
	};
	if (TestTrue(TEXT("Campaign records a purchase"), RunCampaign(true)))
		TestTrue(TEXT("Durable consumer resumes without replay"), RunCampaign(false));
#endif
	return true;
}

#endif
