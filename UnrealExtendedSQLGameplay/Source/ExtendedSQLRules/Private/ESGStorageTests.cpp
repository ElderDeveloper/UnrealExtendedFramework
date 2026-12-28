// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGStorage.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"

namespace ESG::Tests
{
	static FESQLResult Inspect(FSQLFixture& Fixture, const FString& Sql)
	{
		FESQLStatement Read;
		Read.Sql = Sql;
		auto Data = MakeShared<FESQLResult>();
		Fixture.Db->Read(MoveTemp(Read),[Data](FESQLResult Result){ *Data=MoveTemp(Result); });
		Fixture.Drain();
		return *Data;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLayoutTest,"UnrealExtendedSQLGameplay.Rules.LayoutNumber",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGLayoutTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	const auto Numbers = [&] { return Tests::Inspect(Sql,TEXT("SELECT group_concat(module||' '||version,', ') FROM (SELECT module,version FROM rule_state ORDER BY module)")).Rows[0][0].TextValue; };
	const auto Change = [&](const TCHAR* Text)
	{
		FESQLCommand Work;
		Work.Statements.AddDefaulted_GetRef().Sql = Text;
		bool bDone = false;
		Sql.Db->Write(MoveTemp(Work),[&](FESQLResult Result) { bDone = Result.IsSuccess(); });
		Sql.Drain();
		return TestTrue(Text,bDone) && Sql.Reopen();
	};
	const auto Plan = [&](const TCHAR* Key, const TCHAR* Text, bool bPreview = false)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = Key;
		R.Input = Text;
		R.bPreview = bPreview;
		return Sql.Run(R);
	};
	TestTrue(TEXT("first"),Plan(TEXT("a"),TEXT(R"({"do":"rule_change","key":"gold","amount":5})")).bAccepted);
	TestEqual(TEXT("A new save"),Numbers(),FString(TEXT("rules 3")));
	// The save of an earlier build, with a second feature that the next plan does not touch.
	if (!Change(TEXT("INSERT INTO rule_state(scope,module,version,body) VALUES('test_world','bakery',2,'{\"ovens\":4}')")) || !Change(TEXT("UPDATE rule_state SET version=2"))) return false;
	TestTrue(TEXT("Looking changes nothing"),Plan(TEXT("b"),TEXT(R"({"do":"rule_change","key":"gold","amount":1})"),true).bAccepted && Numbers() == TEXT("bakery 2, rules 2"));
	TestTrue(TEXT("Goes on"),Int(*Parse(Plan(TEXT("c"),TEXT(R"({"do":"rule_change","key":"gold","amount":2})")).Output),TEXT("value")) == 7);
	TestEqual(TEXT("One plan marks the whole scope"),Numbers(),FString(TEXT("bakery 3, rules 3")));
	TestTrue(TEXT("Its content stays"),Tests::Inspect(Sql,TEXT("SELECT body FROM rule_state WHERE module='bakery'")).Rows[0][0].TextValue == TEXT("{\"ovens\":4}"));
	// A later build has written here. This one must not touch it, and says why.
	if (!Change(TEXT("UPDATE rule_state SET version=4 WHERE module='bakery'"))) return false;
	AddExpectedMessagePlain(TEXT("The first bad record is bakery, saved by a later version"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,1);
	const auto Refused = Plan(TEXT("d"),TEXT(R"({"do":"rule_change","key":"gold","amount":1})"));
	TestTrue(TEXT("Refused as a whole"),!Refused.bAccepted && !Refused.bTerminal && Refused.Reason == TEXT("incompatible_state") && Refused.Where == TEXT("bakery, saved by a later version"));
	TestTrue(TEXT("Nothing is written"),Tests::Inspect(Sql,TEXT("SELECT amount FROM rule_fact")).Rows[0][0].IntegerValue == 7 && Numbers() == TEXT("bakery 4, rules 3"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGUpgradeTest,"UnrealExtendedSQLGameplay.Rules.UpgradeDocuments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGUpgradeTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Old(*this), Destination(*this), Failure(*this), Split(*this), Next(*this);
	FESQLWorldPlan Plan;
	Plan.ProfileId = Old.Profile.Id;
	const auto History = Releases();
	Plan.Releases = {History[0]};
	FESQLUpgradeReport Report;
	const auto Created = FESQLWorld::Prepare(Plan,{},Old.Profile.Path,Report);
	if (!TestTrue(TEXT("create a v1 world ") + Created.Message,Created.IsSuccess())) return false;
	for (auto* Config : {&Old.Profile,&Destination.Profile})
	{
		Config->InitialSchema.Reset();
		Config->bManagedWorld = true;
		Config->OpenMode = EESQLOpenMode::OpenExisting;
	}
	if (!Old.Open()) return false;
	FESQLCommand Seed;
	auto Add = [&](const FString& Sql)
	{
		auto& Write = Seed.Statements.AddDefaulted_GetRef();
		Write.Sql = Sql;
		Write.ExpectedChanges=1;
	};
	Add(TEXT("INSERT INTO rule_scope VALUES('port',5,100)"));
	Add(TEXT(R"SQL(INSERT INTO rule_state VALUES('port','rules',1,'{"facts":{"ada":{"coins":7}},"history":{"1":{"seq":1,"event":"old","at":100}},"seq":1,"trimmed":0,"groups":{"crew":{"ada":true}},"legacy":{"off":false,"zero":0,"nothing":null,"label":"null","choices":[1,"two"]}}'))SQL"));
	Add(TEXT(R"SQL(INSERT INTO rule_receipt VALUES('port','ada','won','-1/{"amount":7,"do":"rule_change","key":"coins"}','{"accepted":true,"revision":5,"step":0,"reason":"","output":"{}"}'))SQL"));
	auto Seeded = MakeShared<FESQLResult>();
	Old.Db->Write(MoveTemp(Seed), [Seeded](FESQLResult R){ *Seeded=MoveTemp(R); });
	Old.Drain();
	if (!TestTrue(TEXT("seed legacy ") + Seeded->Message,Seeded->IsSuccess())) return false;
	const auto Identity = Old.Db->GetWorldId();
	Old.Db->Close();
	Old.Db.Reset();
	TArray<uint8> Original;
	if (!TestTrue(TEXT("source"),FFileHelper::LoadFileToArray(Original,*Old.Profile.Path))) return false;
	Plan.Releases = History;
	Plan.Releases.Last().CheckSql = TEXT("SELECT 1");
	auto Unexpected = FESQLWorld::Prepare(Plan,Old.Profile.Path,Failure.Profile.Path,Report);
	TestTrue(TEXT("failed final validation never publishes"),!Unexpected.IsSuccess() && !FPaths::FileExists(Failure.Profile.Path));
	Plan.Releases.Last() = History.Last();
	const auto Migrated = FESQLWorld::Prepare(Plan,Old.Profile.Path,Destination.Profile.Path,Report);
	if (!TestTrue(TEXT("migrate ") + Migrated.Message,Migrated.IsSuccess() && Report.Version==4 && Report.SourceVersion==1)) return false;
	TArray<uint8> After;
	TestTrue(TEXT("source preserved byte-for-byte"), FFileHelper::LoadFileToArray(After,*Old.Profile.Path) && Original==After);
	Plan.Releases.SetNum(2);
	const auto V2 = FESQLWorld::Prepare(Plan,Old.Profile.Path,Split.Profile.Path,Report);
	if (!TestTrue(TEXT("produce populated intermediate release ") + V2.Message,V2.IsSuccess() && Report.Version==2)) return false;
	TArray<uint8> Intermediate;
	if (!TestTrue(TEXT("intermediate image"),FFileHelper::LoadFileToArray(Intermediate,*Split.Profile.Path))) return false;
	Plan.Releases = History;
	const auto Upgrade = FESQLWorld::Prepare(Plan,Split.Profile.Path,Next.Profile.Path,Report);
	if (!TestTrue(TEXT("upgrade intermediate ") + Upgrade.Message,Upgrade.IsSuccess() && Report.Version==4 && Report.SourceVersion==2)) return false;
	TestTrue(TEXT("v2 preserved byte-for-byte"),FFileHelper::LoadFileToArray(After,*Split.Profile.Path) && Intermediate==After);
	Plan.Releases.Pop();
	TestTrue(TEXT("no downgrade"),FESQLWorld::Prepare(Plan,Destination.Profile.Path,Failure.Profile.Path,Report).Status==EESQLStatus::TooNew);
	Old.Profile.RequiredWorldVersion=4;
	TestTrue(TEXT("requires explicit upgrade"),FESQLSession::Open(Old.Profile,Old.Db).Status==EESQLStatus::TooOld && !Old.Db);
	Destination.Profile.RequiredWorldVersion=4;
	Next.Profile.InitialSchema.Reset();
	Next.Profile.bManagedWorld = true;
	Next.Profile.OpenMode = EESQLOpenMode::OpenExisting;
	Next.Profile.RequiredWorldVersion=4;
	if (!Destination.Open() || !Next.Open()) return false;
	const auto Check = Tests::Inspect(Next,TEXT("SELECT amount,(SELECT count(*) FROM sql_attachment_index),(SELECT count(*) FROM sql_attachment_data) FROM rule_fact WHERE scope='port' AND owner='ada' AND fact='coins'"));
	TestTrue(TEXT("v2 balance retained and attachment tables empty"),Check.IsSuccess() && Check.Rows.Num()==1 &&
		Check.Rows[0][0].IntegerValue==7 && !Check.Rows[0][1].IntegerValue && !Check.Rows[0][2].IntegerValue);
	TestEqual(TEXT("same world identity"),Destination.Db->GetWorldId(),Identity);
	const auto Rows = Tests::Inspect(Destination,TEXT("SELECT amount,(SELECT count(*) FROM rule_event),(SELECT count(*) FROM rule_record) FROM rule_fact WHERE scope='port' AND owner='ada' AND fact='coins'"));
	if (!TestTrue(TEXT("typed and keyed records "), Rows.IsSuccess() && Rows.Rows.Num()==1 && Rows.Rows[0][0].IntegerValue==7 &&
		Rows.Rows[0][1].IntegerValue==1 && Rows.Rows[0][2].IntegerValue==6)) return false;
	FESGRequest Pay;
	Pay.Issuer=TEXT("ada");
	Pay.Scope=TEXT("port");
	Pay.Now=100;
	Pay.Input=TEXT(R"({"do":"rule_change","key":"coins","amount":7})");
	Pay.Request=TEXT("won");
	bool bResolved=false;
	Pay.Resolve=[&bResolved](const FJsonObject&, const FJsonObject&)->TSharedPtr<FJsonObject>{ bResolved=true; return nullptr; };
	const auto Replay = Destination.Run(Pay);
	TestTrue(TEXT("receipt survives v2 upgrade"),Next.Run(Pay).bReplay && !bResolved);
	TestTrue(TEXT("same receipt, no second payout ") + Replay.Reason,Replay.bAccepted && Replay.bReplay && !bResolved && Replay.Revision==5);
	Pay.Input=TEXT(R"({"do":"rule_change","key":"coins","amount":8})");
	TestEqual(TEXT("reusing a migrated ID with different inputs"),Destination.Run(Pay).Reason,FString(TEXT("request_conflict")));
	TestFalse(TEXT("mismatch rejected before rebuilding"),bResolved);
	Pay.Request=TEXT("spend");
	Pay.Input=TEXT(R"({"do":"rule_change","key":"coins","amount":-2})");
	Pay.Resolve=[this](const FJsonObject& Input,const FJsonObject& Root)->TSharedPtr<FJsonObject>
	{
		const auto* Rules=ESG::Obj(Root,TEXT("rules"));
		const auto* Data=Rules ? ESG::Obj(*Rules,TEXT("legacy")) : nullptr;
		TestTrue(TEXT("typed migration"),Data && Data->HasTypedField<EJson::Boolean>(TEXT("off")) &&
			!ESG::Bool(*Data,TEXT("off"),true) && ESG::Int(*Data,TEXT("zero"),-1)==0 &&
			Data->HasTypedField<EJson::Null>(TEXT("nothing")) && ESG::Str(*Data,TEXT("label"))==TEXT("null") &&
			ESG::Arr(*Data,TEXT("choices")).Num()==2);
		return ESG::Clone(Input);
	};
	const auto Spent = Destination.Run(Pay);
	TestTrue(TEXT("can use prior award ") + Spent.Reason,Spent.bAccepted && Spent.Revision==6);
	if (!Destination.Reopen()) return false;
	const auto Balance = Tests::Inspect(Destination,TEXT("SELECT amount FROM rule_fact WHERE scope='port' AND fact='coins'"));
	TestTrue(TEXT("persisted delta"),Balance.Rows.Num()==1 && Balance.Rows[0][0].IntegerValue==5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeRowUpgrade,"UnrealExtendedSQLGameplay.Rules.AttributeRowUpgrade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGAttributeRowUpgrade::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Old(*this), Next(*this), Failure(*this);
	FESQLWorldPlan Plan;
	Plan.ProfileId = Old.Profile.Id;
	Plan.Releases = Releases();
	if (!TestEqual(TEXT("Four releases"), Plan.Releases.Num(), 4)) return false;
	Plan.Releases.Pop();
	FESQLUpgradeReport Report;
	const auto Created = FESQLWorld::Prepare(Plan, {}, Old.Profile.Path, Report);
	if (!TestTrue(TEXT("Create v3 ") + Created.Message, Created.IsSuccess() && Report.Version == 3)) return false;
	for (auto* Profile : {&Old.Profile, &Next.Profile})
	{
		Profile->InitialSchema.Reset();
		Profile->bManagedWorld = true;
		Profile->OpenMode = EESQLOpenMode::OpenExisting;
	}
	Old.Profile.RequiredWorldVersion = 3;
	Next.Profile.RequiredWorldVersion = 4;
	if (!Old.Open()) return false;
	auto Seed = [&](std::initializer_list<const TCHAR*> Statements)
	{
		FESQLCommand Writes;
		for (const TCHAR* Sql : Statements)
		{
			auto& Step = Writes.Statements.AddDefaulted_GetRef();
			Step.Sql = Sql;
			Step.ExpectedChanges = 1;
		}
		auto Seeded = MakeShared<FESQLResult>();
		Old.Db->Write(MoveTemp(Writes), [Seeded](FESQLResult Result){ *Seeded = MoveTemp(Result); });
		Old.Drain();
		Old.Db->Close();
		Old.Db.Reset();
		return TestTrue(TEXT("Write v3 ") + Seeded->Message, Seeded->IsSuccess());
	};
	const auto Identity = Old.Db->GetWorldId();
	if (!Seed({
		TEXT("INSERT INTO rule_scope VALUES('test_world',7,50)"),
		TEXT(R"SQL(INSERT INTO rule_state VALUES('test_world','rules',2,'{"history":{},"seq":1,"trimmed":0}'))SQL"),
		TEXT(R"SQL(INSERT INTO rule_event VALUES('test_world',1,'visited',50,'{"event":"visited","at":50,"seq":1}'))SQL"),
		TEXT(R"SQL(INSERT INTO rule_receipt VALUES('test_world','alice','paid','-1/{"do":"rule_read","key":"coins"}','{"accepted":true,"revision":7,"step":0,"reason":"","output":"{}"}'))SQL"),
		TEXT(R"SQL(INSERT INTO rule_state VALUES('test_world','attributes',2,'{"serial":2,"owners":{},"relations":{}}'))SQL"),
		TEXT(R"SQL(INSERT INTO rule_record VALUES('test_world','attributes','relations','other','{"v":{"keep":true}}'))SQL"),
		TEXT(R"SQL(INSERT INTO rule_record VALUES('test_world','attributes','owners','alice','{"v":{
			"generation":1,"changes":6,"sequence":3,"attributes":{
			"hp":{"changes":5,"amount":12.25,"rounded":12.25,"units":1225,"share":0.6125,"kind":"pool","scale":100,"maximum":20,"limit":20,"writer":"resource","available":true},
			"power":{"changes":4,"amount":5,"rounded":5,"base":3,"writer":"open","available":true}},
			"sources":{"rules/ring":{"sequence":3,"parts":[{"attribute":"power","op":"add","amount":2,"key":"silver"}]}}
		}}'))SQL"),
		TEXT(R"SQL(INSERT INTO rule_record VALUES('test_world','attributes','owners','guest','{"v":{
			"generation":2,"changes":9,"set_id":"cargo","pending_version":4,"attributes":{},
			"quarantine":{"hp":{"changes":7,"amount":14,"rounded":14,"metadata":[false,null,0]}}
		}}'))SQL"),
		TEXT("INSERT INTO sql_attachment_index VALUES('seal',2,'stamp',3)"),
		TEXT("INSERT INTO sql_attachment_data VALUES('seal',X'ABCDEF')")
	})) return false;
	TArray<uint8> Before, After;
	if (!FFileHelper::LoadFileToArray(Before, *Old.Profile.Path)) return false;
	Plan.Releases = Releases();
	const auto Moved = FESQLWorld::Prepare(Plan, Old.Profile.Path, Next.Profile.Path, Report);
	if (!TestTrue(TEXT("Upgrade v3 ") + Moved.Message,
		Moved.IsSuccess() && Report.SourceVersion == 3 && Report.Version == 4)) return false;
	TestTrue(TEXT("Old bytes unchanged"), FFileHelper::LoadFileToArray(After, *Old.Profile.Path) && Before == After);
	if (!Next.Open()) return false;
	TestEqual(TEXT("World identity"), Next.Db->GetWorldId(), Identity);
	const auto Rows = Tests::Inspect(Next, TEXT("SELECT (SELECT count(*) FROM attribute_owner),")
		TEXT("(SELECT count(*) FROM attribute_value),(SELECT count(*) FROM attribute_source),")
		TEXT("(SELECT count(*) FROM rule_record),(SELECT count(*) FROM esql_migration),")
		TEXT("(SELECT count(*) FROM rule_event),(SELECT hex(payload) FROM sql_attachment_data WHERE attachment_key='seal')"));
	if (!TestTrue(TEXT("Split only owners and retain history and attachments ") + Rows.Message,
		Rows.IsSuccess() && Rows.Rows.Num()==1 && Rows.Rows[0].Num()==7 && Rows.Rows[0][0].IntegerValue==2 &&
		Rows.Rows[0][1].IntegerValue==2 && Rows.Rows[0][2].IntegerValue==1 && Rows.Rows[0][3].IntegerValue==1 &&
		Rows.Rows[0][4].IntegerValue==4 && Rows.Rows[0][5].IntegerValue==1 && Rows.Rows[0][6].TextValue==TEXT("ABCDEF"))) return false;
	TestTrue(TEXT("Receipt still usable"),Next.Send(TEXT("paid"), TEXT(R"({"do":"rule_read","key":"coins"})"), 50).bReplay);
	FESGRequest Probe;
	Probe.Scope=TEXT("test_world");
	Probe.Issuer=TEXT("alice");
	Probe.Now=50;
	Probe.Request=TEXT("inspect");
	Probe.Input=TEXT(R"({"do":"rule_read","key":"coins"})");
	Probe.Resolve = [this](const FJsonObject& Input, const FJsonObject& Root)->TSharedPtr<FJsonObject>
	{
		const auto* Module = Obj(Root, TEXT("attributes"));
		const auto* Owners = Module ? Obj(*Module, TEXT("owners")) : nullptr;
		const auto* Active = Owners ? Obj(*Owners, TEXT("alice")) : nullptr;
		const auto* Held = Owners ? Obj(*Owners, TEXT("guest")) : nullptr;
		const auto* Fields = Active ? Obj(*Active, TEXT("attributes")) : nullptr;
		const auto* Sources = Active ? Obj(*Active, TEXT("sources")) : nullptr;
		const auto* Ring = Sources ? Obj(*Sources, TEXT("rules/ring")) : nullptr;
		const auto* Pool = Fields ? Obj(*Fields, TEXT("hp")) : nullptr;
		const auto* Power = Fields ? Obj(*Fields, TEXT("power")) : nullptr;
		TestTrue(TEXT("Owner, values and modifier sequence reassembled"), Pool && Ring && Power &&
			Int(*Active,TEXT("generation"))==1 && Int(*Active,TEXT("changes"))==6 && Int(*Pool,TEXT("changes"))==5 &&
			Num(*Pool,TEXT("amount"))==12.25 && Int(*Pool,TEXT("units"))==1225 && FMath::IsNearlyEqual(Num(*Pool,TEXT("share")),0.6125) &&
			!Power->HasField(TEXT("share")) && !Power->HasField(TEXT("units")) &&
			Int(*Ring,TEXT("sequence"))==3 && Arr(*Ring,TEXT("parts")).Num()==1);
		TestTrue(TEXT("Quarantine remains private and missing sources stay absent"), Held && Obj(*Held,TEXT("attributes")) &&
			Obj(*Held,TEXT("attributes"))->Values.IsEmpty() && !Held->HasField(TEXT("sources")) &&
			Obj(*Held,TEXT("quarantine")) && Obj(*Obj(*Held,TEXT("quarantine")),TEXT("hp")));
		return Clone(Input);
	};
	const auto Verified = Next.Run(Probe);
	if (!TestTrue(TEXT("Read migrated records ") + Verified.Reason, Verified.bAccepted && Verified.Revision==8)) return false;
	if (!Next.Reopen()) return false;
	if (IsFeatureLoaded(TEXT("attributes")))
	{
		const auto Stat = Next.Send(TEXT("power"), TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"power"})"), 50);
		TestEqual(TEXT("Migrated attribute readable"), Num(*Parse(Stat.Output),TEXT("amount")), 5.);
		Next.Send(TEXT("held"), TEXT(R"({"do":"attribute_amount","owner":"guest","attribute":"hp"})"), 50, TEXT("missing_set"));
	}
	if (!Old.Open() || !Seed({TEXT("UPDATE rule_record SET body=json_set(body,'$.v.attributes.hp.units',NULL) ")
		TEXT("WHERE module='attributes' AND family='owners' AND entity='alice'")})) return false;
	const auto Broken = FESQLWorld::Prepare(Plan, Old.Profile.Path, Failure.Profile.Path, Report);
	TestTrue(TEXT("Explicit null cannot become a missing unit"), !Broken.IsSuccess() && !FPaths::FileExists(Failure.Profile.Path));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGStorageBudget,"UnrealExtendedSQLGameplay.Rules.RecordCapacity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGStorageBudget::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture F(*this);
	F.Profile.Limits.MaxStatements=5;
	F.Profile.Limits.MaxCommandSteps=150000;
	if (!F.Open()) return false;
	FESGRequest R;
	R.Scope=TEXT("test"); R.Issuer=TEXT("ada");
	auto Run = [&](int32 Count)
	{
		TArray<FString> Items;
		for (int32 Index=0; Index<Count; ++Index)
			Items.Add(FString::Printf(TEXT(R"({"do":"rule_change","key":"s%d","amount":1})"),Index));
		R.Input=TEXT("{\"do\":[") + FString::Join(Items,TEXT(",")) + TEXT("]}");
		R.Request=TEXT("batch_") + LexToString(Count);
		return F.Run(R);
	};
	const auto First=Run(96);
	if (!TestTrue(TEXT("one scope, header, 96 facts, 96 events, receipt ") + First.Reason,First.bAccepted)) return false;
	AddExpectedMessagePlain(TEXT("does not fit into one commit"),ELogVerbosity::Warning,EAutomationExpectedMessageFlags::Contains,1);
	const auto Beyond=Run(97);
	TestTrue(TEXT("next write needs two additional statements"), !Beyond.bAccepted && !Beyond.bTerminal && Beyond.Reason==TEXT("plan_too_large"));
	if (!F.Reopen()) return false;
	const auto Totals=Tests::Inspect(F,TEXT("SELECT count(*),sum(amount),(SELECT count(*) FROM rule_event),(SELECT count(*) FROM rule_receipt) FROM rule_fact"));
	TestTrue(TEXT("no debit, extra event or receipt"),Totals.Rows.Num()==1 && Totals.Rows[0][0].IntegerValue==96 &&
		Totals.Rows[0][1].IntegerValue==96 && Totals.Rows[0][2].IntegerValue==96 && Totals.Rows[0][3].IntegerValue==1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGUpgradeRecoveryTest,"UnrealExtendedSQLGameplay.Rules.UpgradeRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGUpgradeRecoveryTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Old(*this), Split(*this), Third(*this), Current(*this);
	FString Cut;
	FParse::Value(FCommandLine::Get(),TEXT("ESGUpgradeCut="),Cut);
	const bool bReader=Cut==TEXT("read");
	const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ESGUpgradeCut"));
	if (!Cut.IsEmpty())
	{
		FString Arm;
		if (!TestTrue(TEXT("Disposable staged upgrade only"),
			(bReader || Cut==TEXT("write")) && FParse::Param(FCommandLine::Get(),TEXT("unattended")) &&
			FPaths::FileExists(FPaths::ProjectDir()/TEXT(".esql-acceptance-host")) &&
			FFileHelper::LoadFileToString(Arm,*(Root/TEXT("arm"))) && Arm==Cut &&
			FPaths::FileExists(Root/TEXT("world.db"))==bReader && FPaths::FileExists(Root/TEXT("mid.db"))==bReader)) return false;
		Old.bKeepFiles=Split.bKeepFiles=true;
		Old.Profile.Path=Root/TEXT("world.db");
		Split.Profile.Path=Root/TEXT("mid.db");
	}
	FESQLWorldPlan Plan;
	Plan.ProfileId=Old.Profile.Id;
	const auto History=Releases();
	if (!TestEqual(TEXT("exercise every supported version"),History.Num(),4)) return false;
	auto Stage=[&](const FString& Source, const FString& Target, int32 Version)
	{
		Plan.Releases=History;
		Plan.Releases.SetNum(Version);
		FESQLUpgradeReport Report;
		const auto Result=FESQLWorld::Prepare(Plan,Source,Target,Report);
		return TestTrue(TEXT("stage ") + LexToString(Version) + TEXT(" ") + Result.Message,
			Result.IsSuccess() && Report.Version==Version && (Version==1 || Report.SourceVersion==Version-1));
	};
	if (!bReader)
	{
		if (!Stage({},Old.Profile.Path,1)) return false;
		Old.Profile.InitialSchema.Reset();
		Old.Profile.bManagedWorld=true;
		Old.Profile.OpenMode=EESQLOpenMode::OpenExisting;
		Old.Profile.RequiredWorldVersion=1;
		if (!Old.Open()) return false;
		// Use the real scheduler to produce a partially elapsed job. Serialize its module in the v1 layout.
		auto State=MakeShared<FJsonObject>();
		FESGRequest R;
		R.Scope=TEXT("test_world");
		R.Issuer=TEXT("alice");
		R.Request=TEXT("schedule");
		const auto Scheduled=Evaluate(R,*Parse(TEXT(R"({"do":"rule_schedule","job":"heat","line":"forge","duration":10,
			"actions":[{"do":"rule_change","key":"gold","amount":7}]})")),State);
		R.Request=TEXT("pause");
		R.Now=4;
		const auto Paused=Evaluate(R,*Parse(TEXT(R"({"do":"rule_pause","line":"forge"})")),State);
		const auto* Rules=Obj(*State,TEXT("rules"));
		if (!TestTrue(TEXT("real paused job"),Scheduled.bAccepted && Paused.bAccepted && Rules)) return false;
		FESQLCommand Seed;
		auto& Scope=Seed.Statements.AddDefaulted_GetRef();
		Scope.Sql=TEXT("INSERT INTO rule_scope VALUES('test_world',2,4)");
		Scope.ExpectedChanges=1;
		auto& Body=Seed.Statements.AddDefaulted_GetRef();
		Body.Sql=TEXT("INSERT INTO rule_state VALUES('test_world','rules',1,:body)");
		Body.Parameters.Add(TEXT("body"),FESQLValue::Text(Json(*Rules)));
		Body.ExpectedChanges=1;
		auto Seeded=MakeShared<FESQLResult>();
		Old.Db->Write(MoveTemp(Seed),[Seeded](FESQLResult Result){ *Seeded=MoveTemp(Result); });
		Old.Drain();
		if (!TestTrue(TEXT("seed paused work ") + Seeded->Message,Seeded->IsSuccess())) return false;
		Old.Db->Close();
		Old.Db.Reset();
		if (!Stage(Old.Profile.Path,Split.Profile.Path,2)) return false;
		if (Cut==TEXT("write"))
		{
			// Neither file is published. The driver terminates this writer between releases.
			if (HasAnyErrors() || !FFileHelper::SaveStringToFile(TEXT("ready"),*(Root/TEXT("ready")),
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return false;
			for (int32 I=0; I<200; ++I) FPlatformProcess::SleepNoStats(.05f);
			AddError(TEXT("Missed upgrade interruption"));
			return false;
		}
	}
	if (!Stage(Split.Profile.Path,Third.Profile.Path,3) || !Stage(Third.Profile.Path,Current.Profile.Path,4)) return false;
	int32 Version=0;
	FString World;
	for (const auto* Source : {&Old,&Split,&Third,&Current})
	{
		++Version;
		Tests::FSQLFixture Next(*this), Failure(*this);
		const FString Path=Source->Profile.Path;
		TArray<uint8> Before,After;
		if (!TestTrue(TEXT("snapshot source"),FFileHelper::LoadFileToArray(Before,*Path))) return false;
		FESQLUpgradeReport Report;
		if (Version>1)
		{
			Plan.Releases=History;
			Plan.Releases.SetNum(Version-1);
			const auto Refused=FESQLWorld::Prepare(Plan,Path,Failure.Profile.Path,Report);
			if (!TestTrue(TEXT("reject downgrade"),Refused.Status==EESQLStatus::TooNew && !FPaths::FileExists(Failure.Profile.Path))) return false;
		}
		Plan.Releases=History;
		Plan.Releases.Last().CheckSql=TEXT("SELECT 1");
		const auto Rejected=FESQLWorld::Prepare(Plan,Path,Failure.Profile.Path,Report);
		if (!TestTrue(TEXT("reject changed history or failed final check"),!Rejected.IsSuccess() && !FPaths::FileExists(Failure.Profile.Path))) return false;
		Plan.Releases=History;
		const auto Prepared=FESQLWorld::Prepare(Plan,Path,Next.Profile.Path,Report);
		if (Version==1) World=Report.WorldId;
		if (!TestTrue(TEXT("recover v") + LexToString(Version) + TEXT(" ") + Prepared.Message,
			Prepared.IsSuccess() && Report.SourceVersion==Version && Report.Version==4 && !World.IsEmpty() && Report.WorldId==World &&
			FFileHelper::LoadFileToArray(After,*Path) && Before==After)) return false;
		Next.Profile.InitialSchema.Reset();
		Next.Profile.bManagedWorld=true;
		Next.Profile.OpenMode=EESQLOpenMode::OpenExisting;
		Next.Profile.RequiredWorldVersion=4;
		if (!Next.Open()) return false;
		const TCHAR* Wake=TEXT(R"({"do":"rule_wake","limit":2})");
		TestTrue(TEXT("clock leap while paused"),Next.Send(TEXT("idle"),Wake,100).Events.IsEmpty());
		const auto Inspect=Next.Send(TEXT("inspect"),TEXT(R"({"do":"rule_line","job":"heat"})"),100);
		if (!Inspect.bAccepted || !TestEqual(TEXT("paused across releases"),Str(*Parse(Inspect.Output),TEXT("status")),FString(TEXT("paused")))) return false;
		Next.Send(TEXT("resume"),TEXT(R"({"do":"rule_resume","line":"forge"})"),100);
		if (!Next.Reopen()) return false;
		TestTrue(TEXT("remaining six ticks"),Next.Send(TEXT("early"),Wake,105).Events.IsEmpty());
		const auto Due=Next.Send(TEXT("due"),Wake,106);
		if (!Due.bAccepted || !TestEqual(TEXT("one completion"),Int(*Parse(Due.Output),TEXT("count")),int64(1)) || !Next.Reopen()) return false;
		const auto Replay=Next.Send(TEXT("due"),Wake,107);
		TestTrue(TEXT("wake receipt preserved"),Replay.bReplay && Replay.Events.IsEmpty() && Replay.Output==Due.Output);
		TestTrue(TEXT("no repeat delivery"),Next.Send(TEXT("again"),Wake,108).Events.IsEmpty());
		const auto Rows=Tests::Inspect(Next,TEXT("SELECT amount,(SELECT count(*) FROM rule_event WHERE event='job_finished') FROM rule_fact WHERE scope='test_world' AND owner='alice' AND fact='gold'"));
		if (!TestTrue(TEXT("one reward and completion"),Rows.IsSuccess() && Rows.Rows.Num()==1 &&
			Rows.Rows[0][0].IntegerValue==7 && Rows.Rows[0][1].IntegerValue==1)) return false;
	}
	if (bReader) AddInfo(TEXT("ESGUpgradeCut recovered=4 paused=1 paid=1"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGOldRowsTest,"UnrealExtendedSQLGameplay.Rules.OldRowsLeaveTheGameThread",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGOldRowsTest::RunTest(const FString&)
{
	using namespace ESG;
	// A value that remembers who has freed it.
	struct FWitness final : FJsonValueString
	{
		std::atomic<int32>& Freed;
		explicit FWitness(std::atomic<int32>& In) : FJsonValueString(TEXT("row")), Freed(In) {}
		virtual ~FWitness() override { Freed = IsInGameThread() ? 1 : 2; }
	};
	auto Drop = [](int32 Rows)
	{
		std::atomic<int32> Freed{0};
		{
			auto Scope = Storage::NewScope();
			auto Root = MakeShared<FJsonObject>();
			Root->SetField(TEXT("witness"),MakeShared<FWitness>(Freed));
			Scope->Root = Root;
			Scope->Rows = Rows;
		}
		Storage::StopCleaner();
		Storage::StartCleaner();
		return Freed.load();
	};
	TestEqual(TEXT("A worker frees a large scope"),Drop(5000),2);
	TestEqual(TEXT("A small one goes at once"),Drop(4),1);
	// Without the worker, at the end of the module, nothing stays behind.
	std::atomic<int32> Last{0};
	Storage::StopCleaner();
	{
		auto Scope = Storage::NewScope();
		auto Root = MakeShared<FJsonObject>();
		Root->SetField(TEXT("witness"),MakeShared<FWitness>(Last));
		Scope->Root = Root;
		Scope->Rows = 5000;
	}
	Storage::StartCleaner();
	TestEqual(TEXT("After the end it goes at once"),Last.load(),1);
	return true;
}
#endif
