// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGNamedRules.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGNamedProject,"UnrealExtendedSQLGameplay.Rules.NamedProjectSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGNamedProject::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	T.Profile.InitialSchema += TEXT("CREATE TABLE reputation(player_id TEXT NOT NULL,guild_id TEXT NOT NULL,points INTEGER NOT NULL CHECK(points BETWEEN 0 AND 100),PRIMARY KEY(player_id,guild_id)) STRICT, WITHOUT ROWID;");
	if (!T.Open()) return false;
	const FString Pins = TEXT(R"("gameplay_source":"test_source","parameters":[{"id":"in_player","name":"player","type":"text"},{"id":"in_guild","name":"guild","type":"text"}])");
	const auto Query = T.Db->LoadContract(TEXT("SELECT COALESCE((SELECT points FROM reputation WHERE player_id=:player AND guild_id=:guild),0) AS answer;"),
		FString(TEXT(R"({"id":"reputation_with","version":1,"mode":"read","runs_on":"server","cardinality":"scalar","columns":[{"id":"out_answer","alias":"answer","type":"int64"}],"budget":{"class":"interaction","max_steps":1000,"max_rows":1},)")) + Pins + TEXT("}"));
	const auto Command = T.Db->LoadContract(TEXT("INSERT INTO reputation VALUES(:player,:guild,1) ON CONFLICT(player_id,guild_id) DO UPDATE SET points=points+1 WHERE points<100;"),
		FString(TEXT(R"({"id":"earn_reputation","version":1,"mode":"write","runs_on":"server","expect_rows":[1],"refused_as":["award_unavailable"],"budget":{"class":"command","max_steps":1000,"max_rows":1},)")) + Pins + TEXT("}"));
	if (!TestTrue(TEXT("loaded project contracts ") + Query.Message + Command.Message,Query.IsSuccess() && Command.IsSuccess())) return false;
	const FString Fields = TEXT(R"("gameplay_source":"test_source","owner":"project","version":1,"label":"Reputation with {guild}","bind":{"player":"issuer"},"pick":{"guild":"guild.guild_id"},"choices":{"guild":["couriers"]},"parameters":{"player":"text","guild":"text"},"callers":["rules"],"scope":"*","budget":1000)");
	const FString Doc = TEXT(R"({"version":1,"rules":[{"query":"reputation_with","type":"int64",)") + Fields +
		TEXT(R"(},{"command":"earn_reputation",)") + Fields + TEXT("}]}");
	FString Problem;
	TestFalse(TEXT("wrong source"),InstallSQLRules(T.Db.ToSharedRef(),Doc.Replace(TEXT("test_source"),TEXT("test_source_2")),Problem));
	TestFalse(TEXT("wrong version"),InstallSQLRules(T.Db.ToSharedRef(),Doc.Replace(TEXT("\"owner\":\"project\",\"version\":1"),TEXT("\"owner\":\"project\",\"version\":2")),Problem));
	TestFalse(TEXT("mismatched budget"),InstallSQLRules(T.Db.ToSharedRef(),Doc.Replace(TEXT("1000"),TEXT("10")),Problem));
	const FString Unbound = Doc.Replace(TEXT(R"("pick":{"guild":"guild.guild_id"},"choices":{"guild":["couriers"]})"),
		TEXT(R"("pick":{},"choices":{})"));
	TestFalse(TEXT("Unrestricted text parameter"), InstallSQLRules(T.Db.ToSharedRef(),Unbound,Problem));
	TestTrue(TEXT("Name the rule and the parameter"), Problem.Contains(TEXT("reputation_with")) &&
		Problem.Contains(TEXT("'guild'")) && Problem.Contains(TEXT("choices")));
	// A large set of indexed session rules still executes ordinary plans.
	TArray<FString> ExtraQueries;
	for (int32 I=0; I<255; ++I)
	{
		const FString Id=FString::Printf(TEXT("rating_%d"),I);
		const FString Spec=TEXT(R"({"id":")")+Id+TEXT(R"(","version":1,"mode":"read","runs_on":"server","cardinality":"scalar","columns":[{"id":"out_answer","alias":"answer","type":"int64"}],"budget":{"class":"interaction","max_steps":1000,"max_rows":1},)")+Pins+TEXT("}");
		const auto Loaded=T.Db->LoadContract(TEXT("SELECT points AS answer FROM reputation WHERE player_id=:player AND guild_id=:guild"),Spec);
		if (!TestTrue(TEXT("Load ")+Id+TEXT(" ")+Loaded.Message,Loaded.IsSuccess())) return false;
		ExtraQueries.Add(TEXT(R"({"query":")")+Id+TEXT(R"(","type":"int64",)")+Fields+TEXT("}"));
	}
	const FString Large=Doc.LeftChop(2)+TEXT(",")+FString::Join(ExtraQueries,TEXT(","))+TEXT("]}");
	TArray<FString> TooMany;
	TooMany.Init(TEXT("{}"),1025);
	const FString Oversize=TEXT(R"({"version":1,"rules":[)")+FString::Join(TooMany,TEXT(","))+TEXT("]}");
	TestFalse(TEXT("oversized registry"),InstallSQLRules(T.Db.ToSharedRef(),Oversize,Problem));
	TestTrue(TEXT("reports the entry limit"),Problem.Contains(TEXT("1024")));
	{
		FString Boundary = Large.Replace(TEXT("Reputation with"),TEXT("R\u00E9putation with"),ESearchCase::CaseSensitive);
		Boundary += FString::ChrN(4 * 1024 * 1024 - FTCHARToUTF8(*Boundary).Length(), TEXT(' '));
		TestFalse(TEXT("one UTF-8 byte over the limit"),InstallSQLRules(T.Db.ToSharedRef(),Boundary+TEXT(" "),Problem));
		TestTrue(TEXT("size diagnostic"),Problem.Contains(TEXT("4 MiB")));
		if (!TestTrue(TEXT("install at exactly 4 MiB"),InstallSQLRules(T.Db.ToSharedRef(),Boundary,Problem))) { AddError(Problem); return false; }
	}
	TestFalse(TEXT("immutable during session"),InstallSQLRules(T.Db.ToSharedRef(),Doc,Problem));
	FESGContext Switched;
	Switched.Authority=T.Db;
	Switched.Scope=TEXT("test_world");
	Switched.Issuer=TEXT("bob");
	FESQLCommand Extra;
	Switched.ExtraWrites=&Extra;
	const auto Samples=Parse(TEXT(R"({"@issuer":"alice","standing":{"caller":"rules","issuer":"alice","value":74}})"));
	Switched.SqlAnswers=&*Samples;
	TestFalse(TEXT("cannot reuse another actor's read"),Switched.Run(TEXT("rule_scalar"),*Parse(TEXT(R"({"key":"standing"})"))));
	Switched.Error.Reset();
	TestFalse(TEXT("cannot impersonate an alternate actor for a project write"),
		Switched.Run(TEXT("rule_command"),*Parse(TEXT(R"({"command":"earn_reputation","version":1,"params":{"guild":"couriers"}})"))));
	TestTrue(TEXT("no bypass write queued"),Extra.Statements.IsEmpty());
	const TCHAR* Plan = TEXT(R"({"sql_reads":{"standing":{"query":"reputation_with","version":1,"params":{"guild":"couriers"}}},"when":{"ask":"rule_scalar","key":"standing","at_most":99},"do":[{"do":"rule_change","key":"deliveries","amount":1},{"do":"rule_command","command":"earn_reputation","version":1,"params":{"guild":"couriers"}}]})");
	const TCHAR* Read = TEXT(R"({"sql_reads":{"standing":{"query":"reputation_with","version":1,"params":{"guild":"couriers"}}},"do":"rule_scalar","key":"standing"})");
	const TCHAR* Award = TEXT(R"({"do":[{"do":"rule_change","key":"deliveries","amount":1},{"do":"rule_command","command":"earn_reputation","version":1,"params":{"guild":"couriers"}}]})");
	T.Send(TEXT("missing"),*FString(Read).Replace(TEXT("couriers"),TEXT("unknown")),0,TEXT("sql_reference"));
	T.Send(TEXT("case_mismatch"),*FString(Read).Replace(TEXT("couriers"),TEXT("COURIERS")),0,TEXT("sql_reference"));
	T.Send(TEXT("impersonation"),*FString(Plan).Replace(TEXT("\"guild\":\"couriers\""),TEXT("\"guild\":\"couriers\",\"player\":\"bob\"")),0,TEXT("sql_parameters"));
	T.Send(TEXT("denied"),*FString(Read).Replace(TEXT("\"query\":"),TEXT("\"caller\":\"loot\",\"query\":")),0,TEXT("sql_permission"));
	T.Send(TEXT("start"),Plan);
	TestTrue(TEXT("same grant ID"),T.Send(TEXT("start"),Plan).bReplay);
	TestEqual(TEXT("one point"),Int(*Parse(T.Send(TEXT("alice"),Read).Output),TEXT("value"),-1),int64(1));
	TestEqual(TEXT("issuer bound"),Int(*Parse(T.Send(TEXT("bob"),Read,0,TEXT(""),TEXT("bob")).Output),TEXT("value"),-1),int64(0));
	FESGRequest R;
	R.Issuer=TEXT("alice"); R.Scope=TEXT("test_world"); R.Request=TEXT("trial"); R.Input=Plan; R.bPreview=true;
	TestTrue(TEXT("preview"),T.Run(R).bAccepted);
	TestEqual(TEXT("preview no named effect"),Int(*Parse(T.Send(TEXT("after_preview"),Read).Output),TEXT("value"),-1),int64(1));
	// Two scope revisions cannot protect a shared project row. Even if both calls
	// read zero, the writer must guard that exact observation before each grant.
	FESGRequest Race;
	Race.Issuer=TEXT("cora");
	Race.Input=FString(Plan).Replace(TEXT("99"),TEXT("0"));
	Race.Request=TEXT("single");
	int32 Granted=0, Stopped=0;
	for (const TCHAR* Scope : {TEXT("east"),TEXT("west")})
	{
		Race.Scope=Scope;
		Submit(T.Db.ToSharedRef(),Race,[&](FESGResult Reply)
		{
			Granted += Reply.bTerminal && Reply.bAccepted;
			Stopped += Reply.bTerminal && !Reply.bAccepted && Reply.Reason==TEXT("condition");
		});
	}
	T.Drain();
	TestTrue(TEXT("guard across scopes"),Granted==1 && Stopped==1);
	TestEqual(TEXT("one shared point"),Int(*Parse(T.Send(TEXT("cora"),Read,0,TEXT(""),TEXT("cora")).Output),TEXT("value"),-1),int64(1));
	FESQLCommand Change;
	Change.Statements.AddDefaulted_GetRef().Sql=TEXT("UPDATE reputation SET points=100 WHERE player_id='alice'");
	auto Done=MakeShared<bool>(false);
	T.Db->Write(MoveTemp(Change),[Done](FESQLResult R){ *Done=R.IsSuccess(); });
	T.Drain();
	if (!TestTrue(TEXT("at cap"),*Done)) return false;
	T.Send(TEXT("capped"),Plan,0,TEXT("condition"));
	auto Refused = T.Send(TEXT("refused"),Award,0,TEXT("award_unavailable"));
	TestTrue(TEXT("full rollback"),Refused.Events.IsEmpty() && Refused.Step==2);
	TestEqual(TEXT("one delivery"),Int(*Parse(T.Send(TEXT("deliveries"),TEXT(R"({"do":"rule_read","key":"deliveries"})")).Output),TEXT("value")),int64(1));
	if (!T.Reopen()) return false;
	TestTrue(TEXT("terminal refusal without loaded contract"),T.Send(TEXT("refused"),Award,0,TEXT("award_unavailable")).bReplay);
	TestTrue(TEXT("success without registry"),T.Send(TEXT("start"),Plan).bReplay);
	T.Send(TEXT("closed_registry"),Read,0,TEXT("sql_contract"));
	return true;
}
#endif
