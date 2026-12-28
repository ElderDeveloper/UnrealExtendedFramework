// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace ESG::Tests
{
	static FString Independent(int32 Start, int32 Count, int32 Total = 120)
	{
		TArray<FString> Units;
		for (int32 I=Start; I<Start+Count; ++I)
			Units.Add(FString::Printf(TEXT(R"({"do":"rule_change","key":"part_%d","amount":1})"),I));
		return FString::Printf(TEXT(R"({"do":"rule_page","stream":"daily","source":"batch_a","after":%d,"total":%d,"units":[%s]})"),
			Start,Total,*FString::Join(Units,TEXT(",")));
	}

	static bool ConsistentPage(FSQLFixture& F, int64 N, int64 Commits)
	{
		FESQLStatement Query;
		Query.Sql=TEXT("SELECT count(*),coalesce(sum(amount),0),(SELECT count(*) FROM rule_event),")
			TEXT("(SELECT count(*) FROM rule_receipt),(SELECT coalesce(sum(revision),0) FROM rule_scope),")
			TEXT("(SELECT coalesce(sum(json_extract(body,'$.v.through')),0) FROM rule_record WHERE family='pages') FROM rule_fact");
		auto Read=MakeShared<FESQLResult>();
		F.Db->Read(MoveTemp(Query),[Read](FESQLResult R){ *Read=MoveTemp(R); });
		F.Drain();
		return Read->IsSuccess() && Read->Rows.Num()==1 && Read->Rows[0][0].IntegerValue==N && Read->Rows[0][1].IntegerValue==N &&
			Read->Rows[0][2].IntegerValue==N && Read->Rows[0][3].IntegerValue==Commits && Read->Rows[0][4].IntegerValue==Commits &&
			Read->Rows[0][5].IntegerValue==N;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGPageCommit,"UnrealExtendedSQLGameplay.Rules.IndependentPages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGPageCommit::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture F(*this);
	F.Profile.Limits.MaxStatements=6;
	F.Profile.Limits.MaxCommandSteps=150000;
	if (!F.Open()) return false;
	FESGRequest R;
	R.Scope=TEXT("town"); R.Issuer=TEXT("ada"); R.Request=TEXT("start");
	R.Input=Tests::Independent(0,120);
	R.bPreview=true;
	auto Preview=F.Run(R);
	TestTrue(TEXT("preview sees reduced work with no cursor ") + Preview.Reason,Preview.bAccepted && !Preview.bTerminal &&
		Preview.Events.IsEmpty() && Int(*Parse(Preview.Output),TEXT("through"))==60 && Tests::ConsistentPage(F,0,0));
	R.bPreview=false;
	const auto First=F.Run(R);
	if (!TestTrue(TEXT("one complete prefix ") + First.Reason,First.bAccepted && First.Events.Num()==60 &&
		First.Output==Preview.Output && Bool(*Parse(First.Output),TEXT("more")) && Tests::ConsistentPage(F,60,1))) return false;
	if (!F.Reopen()) return false;
	const auto Duplicate=F.Run(R);
	TestTrue(TEXT("same input finds the reduced receipt"),Duplicate.bReplay && Duplicate.Output==First.Output && Duplicate.Events.IsEmpty());
	R.Input=Tests::Independent(0,60);
	TestEqual(TEXT("prefix alone is a different intent"),F.Run(R).Reason,FString(TEXT("request_conflict")));
	R.Request=TEXT("continue");
	R.Input=Tests::Independent(60,60);
	const auto Next=F.Run(R);
	TestTrue(TEXT("finish original stream ") + Next.Reason,Next.bAccepted && Next.Events.Num()==60 &&
		!Bool(*Parse(Next.Output),TEXT("more"),true) && Tests::ConsistentPage(F,120,2));
	R.Request=TEXT("stale");
	TestEqual(TEXT("no duplicate under a new ID"),F.Run(R).Reason,FString(TEXT("stale_cursor")));
	R.Request=TEXT("moved");
	R.Input.ReplaceInline(TEXT("batch_a"),TEXT("batch_b"));
	TestEqual(TEXT("source pinned"),F.Run(R).Reason,FString(TEXT("stream_conflict")));
	R.Input=Tests::Independent(60,60);
	R.Request=TEXT("other");
	R.Issuer=TEXT("bea");
	TestEqual(TEXT("owner pinned"),F.Run(R).Reason,FString(TEXT("stream_conflict")));
	R.Request=TEXT("nested");
	R.Input=TEXT("{\"do\":[")+Tests::Independent(0,1)+TEXT("]}");
	TestEqual(TEXT("cannot embed a page in a purchase"),F.Run(R).Reason,FString(TEXT("invalid_page")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGPageRollback,"UnrealExtendedSQLGameplay.Rules.PageRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGPageRollback::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture F(*this);
	F.Profile.Limits.MaxCommandSteps=1300;
	if (!F.Open()) return false;
	FESGRequest R;
	R.bTrace=true; R.Issuer=TEXT("ada"); R.Scope=TEXT("mill"); R.Request=TEXT("debit");
	// A single business unit must roll back as a whole even after staging the debit and outbox.
	auto Unit=Parse(Tests::Independent(0,80,80));
	FJsonObject Atomic;
	auto ActionsList=Arr(*Unit,TEXT("units"));
	ActionsList.Insert(MakeShared<FJsonValueObject>(Parse(TEXT(R"({"do":"rule_enqueue","delivery":"ore","payload":{"count":4}})"))),0);
	Atomic.SetArrayField(TEXT("do"),MoveTemp(ActionsList));
	Unit->SetArrayField(TEXT("units"),{MakeShared<FJsonValueObject>(Clone(Atomic))});
	Unit->SetNumberField(TEXT("total"),1);
	R.Input=Json(*Unit);
	AddExpectedMessagePlain(TEXT("does not fit into one commit"),ELogVerbosity::Warning,EAutomationExpectedMessageFlags::Contains,1);
	const auto Refused=F.Run(R);
	TestTrue(TEXT("oversize indivisible unit ") + Refused.Reason, !Refused.bTerminal && Refused.Reason==TEXT("plan_too_large") &&
		F.Notifications==0 && Tests::ConsistentPage(F,0,0));
	R.Input=Tests::Independent(0,80,80);
	R.Request=TEXT("parts");
	const auto Slice=F.Run(R);
	if (!TestTrue(TEXT("recover from step interruption ") + Slice.Reason,Slice.bTerminal && Slice.bAccepted &&
		Slice.Events.Num()>0 && Slice.Events.Num()<80 && Slice.Cost.Reductions>0 && Slice.Cost.Reads==Slice.Cost.Reductions+1 && F.Notifications==1)) return false;
	if (!F.Reopen()) return false;
	TestTrue(TEXT("one receipt, no partial facts or events"),Tests::ConsistentPage(F,Slice.Events.Num(),1));
	TestTrue(TEXT("replay the same result"),F.Run(R).Output==Slice.Output);
	R.Request=TEXT("inspect");
	R.Input=TEXT(R"({"do":"rule_delivery","delivery":"ore"})");
	TestEqual(TEXT("no delivery survived"),F.Run(R).Reason,FString(TEXT("missing_delivery")));
	R.Request=TEXT("rejected");
	R.Input=TEXT(R"({"do":"rule_page","stream":"sales","source":"trial","after":0,"total":2,"units":[{"do":"rule_change","key":"cup","amount":1},{"do":"rule_change","key":"coin","amount":-1}]})");
	const auto Denied=F.Run(R);
	TestTrue(TEXT("never split on a business denial"),Denied.bTerminal && !Denied.bAccepted && Denied.Reason==TEXT("insufficient") &&
		F.Run(R).bReplay && Denied.Revision==1);
	return true;
}
#endif
