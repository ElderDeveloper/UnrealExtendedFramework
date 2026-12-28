// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGStorage.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGIndexedWatchTest, "UnrealExtendedSQLGameplay.Rules.IndexedWatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGIndexedWatchTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture F(*this);
	if (!F.Open()) return false;
	FString Body = TEXT(R"({"do":[{"do":"rule_change","key":"power","amount":9},{"do":"rule_change","owner":"guard","key":"power","amount":7})");
	for (int32 I=0; I<200; ++I)
		Body += FString::Printf(TEXT(R"(,{"do":"rule_change","key":"other_%d","amount":1})"),I);
	Body += TEXT("]}");
	if (!F.Send(TEXT("prepare"),*Body,5).bAccepted || !F.Reopen()) return false;
	auto Read = [&](FESQLStatement Statement)
	{
		auto Output = MakeShared<FESQLResult>();
		F.Db->Read(MoveTemp(Statement),[Output](FESQLResult Data){ *Output = MoveTemp(Data); });
		F.Drain();
		TestTrue(TEXT("query ") + Output->Message,Output->IsSuccess());
		return Output;
	};
	const FString Scope = TEXT("test_world"), Issuer = TEXT("alice");
	const auto Query = Parse(TEXT(R"({"all":[
		{"ask":"rule_fact","key":"power","at_least":{"ask":"rule_read","owner":"guard","key":"power","plus":2}},
		{"ask":"rule_read","fact":"power","is":9},{"not":{"ask":"rule_read","key":"missing","is":1}},
		{"ask":"rule_now","is":5}]})"));
	auto Small = Read(Storage::WatchQuery(Scope,Issuer,*Query));
	const auto Counting = Parse(TEXT(R"({"ask":"rule_count","event":"fact_changed","is":202})"));
	bool bPartial = true;
	auto Broad = Read(Storage::WatchQuery(Scope,Issuer,*Counting,&bPartial));
	FESQLStatement Complete;
	Complete.Sql = Storage::SnapshotSql(false);
	Complete.Parameters.Add(TEXT("scope"),FESQLValue::Text(Scope));
	auto Whole = Read(MoveTemp(Complete));
	auto Clock = Read(Storage::WatchQuery(Scope,Issuer,*Parse(TEXT(R"({"ask":"rule_now","is":5})"))));
	AddInfo(FString::Printf(TEXT("Watch rows=%d steps=%lld full_rows=%d full_steps=%lld clock_rows=%d"),
		Small->Rows.Num(),Small->Steps,Whole->Rows.Num(),Whole->Steps,Clock->Rows.Num()));
	TestEqual(TEXT("time alone"),Clock->Rows.Num(),1);
	TestTrue(TEXT("a broad condition only confirms the revision"),!bPartial && Broad->Rows.Num()==1);
	TestEqual(TEXT("two distinct facts and two header rows"),Small->Rows.Num(),4);
	TestEqual(TEXT("history and all facts"),Whole->Rows.Num(),406);
	TestTrue(TEXT("indexed reads"),Small->Steps > 0 && Small->Steps * 5 < Whole->Steps);
	for (const auto& Sample : {Small,Whole})
	{
		const auto Image = Storage::DecodeScope(*Sample);
		if (!TestTrue(TEXT("decode snapshot"),Image.IsValid())) return false;
		FESGContext C;
		C.Issuer = Issuer;
		C.Scope = Scope;
		C.Root = Share(*Image->Root);
		C.Now = Image->Clock;
		FJsonObject Q;
		Q.SetObjectField(TEXT("when"),Query);
		TestTrue(TEXT("same decision on both images"),Image->Revision == 1 && C.Run(TEXT("rule_evaluate"),Q)
			&& Str(*C.Output,TEXT("answer")) == TEXT("true"));
	}
	return true;
}
#endif
