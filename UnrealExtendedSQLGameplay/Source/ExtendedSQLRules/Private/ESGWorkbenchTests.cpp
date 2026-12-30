// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorkbench.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGAlarm.h"
#include "ESGContent.h"
#include "ESQLSession.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGWorkbenchContentTest, "UnrealExtendedSQLGameplay.Content.Workbench",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGWorkbenchContentTest::RunTest(const FString&)
{
	using namespace ESG;
	FESQLProfile Profile;
	Profile.Id = TEXT("workbench");
	Profile.Tracked = {TEXT("rule_scope")};
	SetSessionLimits(Profile.Limits);
	Profile.InitialSchema = Schema() + TEXT(R"(
		CREATE TABLE rule_fact_def(fact TEXT PRIMARY KEY, starts INTEGER);
		INSERT INTO rule_fact_def VALUES ('energy',99);
		CREATE TABLE resources(id TEXT PRIMARY KEY, initial INTEGER);
		INSERT INTO resources VALUES ('energy',7);
		CREATE VIEW game_rule_fact_def AS SELECT id AS fact, initial AS starts FROM resources;
		CREATE TABLE game_rule_setting_def(rule_setting_id TEXT PRIMARY KEY, value INTEGER);
		INSERT INTO game_rule_setting_def VALUES ('pace',3);
		CREATE VIEW other_Rule_fact_def AS SELECT * FROM rule_fact_def;
		CREATE VIEW Other_rule_setting_def AS SELECT * FROM game_rule_setting_def;
		CREATE TABLE other_unknown(id TEXT PRIMARY KEY);
	)");
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESG-Workbench-") + FGuid::NewGuid().ToString());
	if (FPaths::DirectoryExists(Root) || !IFileManager::Get().MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	TSharedPtr<FESQLSession> Db;
	ON_SCOPE_EXIT { if (Db) Db->Close(); };
	auto Open = [&]
	{
		Db.Reset();
		const auto R = FESQLSession::Open(Profile,Db);
		if (!TestTrue(TEXT("Open the in-memory profile ") + R.Message,R.IsSuccess())) return false;
		return Db->ConfigureCaches(128);
	};
	auto Until = [&](const TCHAR* Label, TFunctionRef<bool()> Done)
	{
		const double Deadline = FPlatformTime::Seconds() + 15;
		while (!Done() && FPlatformTime::Seconds() < Deadline)
		{
			Db->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		return TestTrue(Label,Done());
	};
	if (!Open()) return false;
	for (const TCHAR* Bad : {TEXT(""),TEXT("Game_"),TEXT("1bad"),TEXT("main."),TEXT("game*"),TEXT("a\"")})
		TestFalse(TEXT("Reject invalid prefix ") + FString(Bad),Content::UseWorkbench(Db.ToSharedRef(),Bad));
	if (!TestTrue(TEXT("Select main tables"),Content::UseWorkbench(Db.ToSharedRef(),TEXT("game_")))) return false;
	TestFalse(TEXT("Cannot replace a selected prefix"),Content::UseWorkbench(Db.ToSharedRef(),TEXT("other_")));
	TestFalse(TEXT("Opening must first load main definitions"),Content::IsRead(*Db));
	const auto Alarm = FESGAlarm::Start(Db.ToSharedRef(),TEXT("camp"));
	if (!TestTrue(TEXT("Alarm started"),Alarm.IsValid()) ||
		!Until(TEXT("Open scope from main"),[&]{ return Alarm->IsOpen(); })) return false;
	Alarm->Stop();
	const auto Definitions = Content::Of(*Db);
	if (!TestTrue(TEXT("Only the prefixed view and table"),Definitions && Definitions->Records.Num() == 2)) return false;
	TestEqual(TEXT("Logical view name"),Definitions->Records[0].Place.Table,FString(TEXT("rule_fact_def")));
	TestEqual(TEXT("Physical table also read"),Definitions->Records[1].Id,FString(TEXT("pace")));
	FESGRequest Read;
	Read.Scope = TEXT("camp");
	Read.Issuer = TEXT("alice");
	Read.Request = TEXT("probe");
	Read.Input = TEXT(R"({"do":"rule_read","key":"energy"})");
	auto Answer = MakeShared<TOptional<int64>>();
	Submit(Db.ToSharedRef(),Read,[Answer](FESGResult R)
	{
		*Answer = R.bAccepted ? Int(*Parse(R.Output),TEXT("value"),-1) : -1;
	});
	if (!Until(TEXT("Read installed fact"),[&]{ return Answer->IsSet(); })) return false;
	TestEqual(TEXT("The view wins over the unprefixed collision"),Answer->GetValue(),int64(7));
	Db->Close();
	TestFalse(TEXT("Closing releases the source"),Content::Of(*Db).IsValid());
	TestFalse(TEXT("A closed session cannot opt in"),Content::UseWorkbench(Db.ToSharedRef(),TEXT("game_")));

	if (!Open()) return false;
	if (!TestTrue(TEXT("Use a prefix with only wrong-case or unrelated names"),Content::UseWorkbench(Db.ToSharedRef(),TEXT("other_")))) return false;
	auto Problem = MakeShared<TOptional<FString>>();
	Content::Load(Db.ToSharedRef(),[Problem](const FString& Reason){ *Problem = Reason; });
	if (!Until(TEXT("Report missing sources"),[&]{ return Problem->IsSet(); })) return false;
	TestEqual(TEXT("No fallback to ordinary tables"),Problem->GetValue(),FString(TEXT("workbench_sources_missing")));
	Db->Close();

	if (!Open()) return false;
	Problem->Reset();
	Content::Load(Db.ToSharedRef(),[Problem](const FString& Reason){ *Problem = Reason; });
	TestTrue(TEXT("No catalog still replies immediately without content"),
		Problem->IsSet() && Problem->GetValue().IsEmpty() && !Content::Of(*Db));
	TestFalse(TEXT("Cannot change the source after loading"),Content::UseWorkbench(Db.ToSharedRef(),TEXT("game_")));
	// Ordinary Workbench profiles attach their publication as a read-only catalog.
	Profile.CatalogPath = Root / TEXT("Catalog.db");
	bool bCopied = false;
	Db->CopyTo(Profile.CatalogPath,[&](FESQLResult Result){ bCopied = Result.IsSuccess(); });
	if (!TestTrue(TEXT("Create independent publication"),Db->Close().IsSuccess() && bCopied)) return false;
	Profile.InitialSchema = Schema() + TEXT("CREATE TABLE game_rule_fact_def(fact TEXT PRIMARY KEY);");
	if (!Open() || !TestTrue(TEXT("Select attached Workbench data"),Content::UseWorkbench(Db.ToSharedRef(),TEXT("game_")))) return false;
	Problem->Reset();
	Content::Load(Db.ToSharedRef(),[Problem](const FString& Reason){ *Problem = Reason; });
	if (!Until(TEXT("Read the attached view"),[&]{ return Problem->IsSet(); })) return false;
	const auto Attached = Content::Of(*Db);
	TestTrue(TEXT("Equivalent definitions from the attached catalog"),Problem->GetValue().IsEmpty() &&
		Attached && Attached->Name == Definitions->Name && Attached->Records.Num() == 2);
	return true;
}
#endif
