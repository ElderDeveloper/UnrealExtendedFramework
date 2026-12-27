// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGFurnaceTest, "UnrealExtendedSQLGameplay.Rules.Scheduler.FurnaceSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGFurnaceTest::RunTest(const FString&)
{
	using namespace ESG;
	if (OwnerOf(TEXT("item_room")).IsEmpty()) { AddInfo(TEXT("Requires Items.")); return true; }
	Tests::FSQLFixture F(*this);
	FString Cut;
	FParse::Value(FCommandLine::Get(),TEXT("ESGFurnaceCut="),Cut);
	const bool bReader=Cut==TEXT("read");
	const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ESGFurnaceCut"));
	if (!Cut.IsEmpty())
	{
		FString Marker;
		if (!TestTrue(TEXT("Isolated interrupted furnace"),
			(bReader || Cut==TEXT("write")) && FParse::Param(FCommandLine::Get(),TEXT("unattended")) &&
			FFileHelper::LoadFileToString(Marker,*(Root/TEXT("arm"))) && Marker==Cut &&
			IFileManager::Get().FileExists(*(Root/TEXT("world.db")))==bReader)) return false;
		F.bKeepFiles=true;
		F.Profile.Path=Root/TEXT("world.db");
		if (bReader)
		{
			F.Profile.InitialSchema.Reset();
			F.Profile.OpenMode=EESQLOpenMode::OpenExisting;
		}
	}
	if (!F.Open()) return false;
	const auto Load=F.Send(TEXT("load"),TEXT(R"({"do":[
		{"do":"item_define","item":"ingot"},
		{"do":"item_define","item":"slag"},
		{"do":"item_container_add","container":"bag","owner":"alice","slots":1},
		{"do":"item_give","to":"bag","item":"slag","stack":"blocker"},
		{"do":"rule_change","key":"fuel","amount":3},
		{"do":"rule_schedule","job":"smelt","line":"furnace","duration":10,"lanes":2,"capacity":3,"claim":true,
		 "ready_when":{"ask":"item_room","item":"ingot","to":"bag","at_least":1},
		 "reserve":[{"do":"rule_change","key":"fuel","amount":-1}],
		 "actions":[{"do":"item_give","item":"ingot","to":"bag","stack":"reward"}]},
		{"do":"rule_schedule","job":"heat","line":"furnace","duration":10,
		 "reserve":[{"do":"rule_change","key":"fuel","amount":-1}],
		 "actions":[{"do":"rule_change","key":"heated","amount":1}]},
		{"do":"rule_schedule","job":"spare","line":"furnace","duration":10,
		 "reserve":[{"do":"rule_change","key":"fuel","amount":-1}],
		 "if_cancelled":[{"do":"rule_change","key":"fuel","amount":1}],
		 "actions":[{"do":"rule_change","key":"spare","amount":1}]}
	]})"));
	if (!TestTrue(TEXT("load once"),Load.bAccepted && Load.bReplay==bReader)) return false;
	const TCHAR* Cancel=TEXT(R"({"do":"rule_cancel","job":"spare"})");
	F.Send(TEXT("cancel"),Cancel,3);
	F.Send(TEXT("pause"),TEXT(R"({"do":"rule_pause","line":"furnace"})"),4);
	if (!F.Reopen()) return false;
	TestTrue(TEXT("cancel receipt"),F.Send(TEXT("cancel"),Cancel,30).bReplay);
	const auto Quiet=F.Send(TEXT("idle"),TEXT(R"({"do":"rule_wake","limit":2})"),30);
	TestTrue(TEXT("pause survived the restart"),Quiet.Events.IsEmpty());
	F.Send(TEXT("resume"),TEXT(R"({"do":"rule_resume","line":"furnace"})"),30);
	const auto Due=F.Send(TEXT("wake"),TEXT(R"({"do":"rule_wake","limit":2})"),36);
	TestEqual(TEXT("second lane completed while first remained blocked"),Int(*Parse(Due.Output),TEXT("count")),int64(2));
	const auto Pending=F.Send(TEXT("inspect"),TEXT(R"({"do":"rule_line","job":"smelt"})"),36);
	TestEqual(TEXT("stored outside the lane"),Str(*Parse(Pending.Output),TEXT("status")),FString(TEXT("claim")));
	if (!F.Reopen()) return false;
	const TCHAR* Collect=TEXT(R"({"do":"rule_collect","job":"smelt"})");
	const auto Blocked=F.Send(TEXT("blocked"),Collect,37,TEXT("not_ready"));
	TestTrue(TEXT("wake, claim and refusal recovered together"),Due.bReplay==bReader && Pending.bReplay==bReader && Blocked.bReplay==bReader);
	if (Cut==TEXT("write"))
	{
		if (HasAnyErrors() || !FFileHelper::SaveStringToFile(TEXT("ready"),*(Root/TEXT("ready")),
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return false;
		// The external driver interrupts only its own disposable writer. Bound the wait if it fails.
		for (int32 Wait=0;Wait<100;++Wait) FPlatformProcess::SleepNoStats(.05f);
		AddError(TEXT("Missed furnace interruption"));
		return false;
	}
	F.Send(TEXT("clear"),TEXT(R"({"do":"item_take","from":"bag","stack":"blocker","count":1})"),38);
	F.Send(TEXT("take"),Collect,39);
	if (!F.Reopen()) return false;
	TestTrue(TEXT("original collection replayed"),F.Send(TEXT("take"),Collect,40).bReplay);
	F.Send(TEXT("double"),Collect,40,TEXT("missing_job"));
	const auto Final=F.Send(TEXT("count"),TEXT(R"({"when":{"all":[
		{"ask":"rule_read","key":"fuel","is":1},{"ask":"rule_read","key":"heated","is":1},
		{"ask":"rule_read","key":"spare","is":0}]},
		"do":"item_count","item":"ingot","from":"bag"})"),41);
	TestEqual(TEXT("one delivered item"),Int(*Parse(Final.Output),TEXT("count")),int64(1));
	if (bReader) AddInfo(TEXT("ESGFurnaceCut recovered=1 heated=1 fuel=1 ingots=1"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGCalendarRecoveryTest, "UnrealExtendedSQLGameplay.Rules.Scheduler.CalendarSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGCalendarRecoveryTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture F(*this);
	if (!F.Open()) return false;
	F.Send(TEXT("clock"),TEXT(R"({"do":"rule_calendar","clock":"tide","sample":100,"period":10,"cap":28})"));
	F.Send(TEXT("wage"),TEXT(R"({"do":"rule_schedule","job":"wage","clock":"tide","duration":10,"units":3,"interval":10,"actions":[{"do":"rule_change","key":"pay","amount":1}]})"));
	const TCHAR* Start=TEXT(R"({"do":"rule_calendar","clock":"tide","sample":210,"revision":1,"limit":1})");
	const auto Page=F.Send(TEXT("one"),Start);
	const auto Output=Parse(Page.Output);
	TestTrue(TEXT("first wage before rollover"),Bool(*Output,TEXT("more")) && Int(*Output,TEXT("cursor"))==10 && Int(*Output,TEXT("waived"))==82);
	if (!F.Reopen()) return false;
	TestTrue(TEXT("same boundary on retry"),F.Send(TEXT("one"),Start).bReplay);
	F.Send(TEXT("redirect"),TEXT(R"({"do":"rule_calendar","clock":"tide","sample":220,"revision":2})"),0,TEXT("advance_in_progress"));
	const auto Done=F.Send(TEXT("finish"),TEXT(R"({"do":"rule_calendar","clock":"tide","sample":210,"revision":2})"));
	TestTrue(TEXT("exactly two days"),Int(*Parse(Done.Output),TEXT("day"))==2 && Int(*Parse(Done.Output),TEXT("cursor"))==28);
	const auto Back=F.Send(TEXT("back"),TEXT(R"({"do":"rule_calendar","clock":"tide","sample":105,"revision":3})"));
	TestTrue(TEXT("rollback never grants time"),Int(*Parse(Back.Output),TEXT("cursor"))==28);
	F.Send(TEXT("next"),TEXT(R"({"do":"rule_calendar","clock":"tide","sample":212,"revision":4})"));
	const auto Wages=F.Send(TEXT("check"),TEXT(R"({"do":"rule_read","key":"pay"})"));
	TestEqual(TEXT("three wages across resume"),Int(*Parse(Wages.Output),TEXT("value")),int64(3));
	return true;
}
#endif
