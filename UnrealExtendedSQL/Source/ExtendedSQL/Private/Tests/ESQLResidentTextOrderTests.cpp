// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSession.h"

#if WITH_DEV_AUTOMATION_TESTS && (ESQL_WITH_WIN32_VFS || ESQL_WITH_MEMORY_VFS)

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLResidentTextOrderTest, "UnrealExtendedSQL.Session.ResidentTextOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLResidentTextOrderTest::RunTest(const FString&)
{
	// Generate the characters in SQLite so both TCHAR widths read the same UTF-8 fixture.
	FESQLProfile Profile;
	Profile.Id = TEXT("text_order");
	Profile.InitialSchema = TEXT("CREATE TABLE item(id TEXT, part INTEGER, bag INTEGER, PRIMARY KEY(id,part)) STRICT;")
		TEXT("INSERT INTO item VALUES (char(0x10000),5,1),(char(0xE000),3,1),('a',1,1),")
		TEXT("(char(0x10001),7,1),(char(0x10000)||'a',6,1),(char(0xD7FF),2,1),(char(0x10000),4,1);");
	Profile.Resident = {{TEXT("item"), {TEXT("bag")}, false}};
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open memory world"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;

	TArray<FESQLKey> Keys;
	if (!TestTrue(TEXT("List all composite keys"), Session->ListKeys(TEXT("item"), TEXT("bag"),
		FESQLValue::Integer(1), Keys) && Keys.Num() == 7)) return false;

	FESQLStatement Query;
	Query.Sql = TEXT("SELECT id,part FROM item WHERE bag=1 ORDER BY id COLLATE BINARY,part");
	FESQLResult Sorted;
	Session->Read(Query, [&Sorted](FESQLResult Result) { Sorted = MoveTemp(Result); });
	if (!TestTrue(TEXT("Drain SQLite read"), Session->Close().IsSuccess() && Sorted.IsSuccess() &&
		Sorted.Rows.Num() == Keys.Num())) return false;
	for (int32 I = 0; I < Keys.Num(); ++I)
	{
		TestTrue(FString::Printf(TEXT("Resident key %d matches SQLite BINARY order"), I),
			Keys[I].Parts == Sorted.Rows[I] && Keys[I].Parts.Num() == 2 && Keys[I].Parts[1] == FESQLValue::Integer(I + 1));
	}
	return !HasAnyErrors();
}

#endif
