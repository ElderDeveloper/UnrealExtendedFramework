// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContentFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/FileHelper.h"

/** Try a file of the editor: -ESGContent=C:/My.db -ESGContentReport=C:/report.json. Without the first word there is nothing to do. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGContentFile, "UnrealExtendedSQLGameplay.Content.File", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGContentFile::RunTest(const FString&)
{
	using namespace ESG;
	FString File, Target;
	if (!FParse::Value(FCommandLine::Get(),TEXT("ESGContent="),File)) return true;
	Tests::FContentWorld World(*this,File);
	if (!World.Sql.Open() || !World.Watch()) return false;
	auto Out = MakeShared<FJsonObject>();
	Out->SetNumberField(TEXT("seconds"),World.Seconds);
	Out->SetObjectField(TEXT("report"),Clone(*World.Report));
	Out->SetStringField(TEXT("stalled"),World.Stalled);
	const auto State = World.Rows();
	int32 Rows = 0;
	for (const auto& Module : State->Values)
		if (const auto* Families = Obj(*State,FString(*Module.Key))) for (const auto& Family : Families->Values) if (const auto* All = Obj(*Families,FString(*Family.Key))) Rows += All->Values.Num();
	Out->SetNumberField(TEXT("rows"),Rows);
	const auto Notices = Content::Of(*World.Sql.Db);
	Out->SetNumberField(TEXT("definitions"),Notices ? Notices->Records.Num() : 0);
	// The second opening finds everything as it left it.
	if (!World.Sql.Reopen() || !World.Watch()) return false;
	Out->SetNumberField(TEXT("seconds_again"),World.Seconds);
	Out->SetObjectField(TEXT("report_again"),World.Report);
	if (FParse::Value(FCommandLine::Get(),TEXT("ESGContentReport="),Target))
	{
		if (FParse::Param(FCommandLine::Get(),TEXT("ESGContentState"))) Out->SetObjectField(TEXT("state"),State);
		FFileHelper::SaveStringToFile(Json(*Out),*Target,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
	return true;
}
#endif
