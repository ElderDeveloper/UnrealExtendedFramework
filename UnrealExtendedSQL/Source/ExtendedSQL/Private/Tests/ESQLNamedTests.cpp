// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLRead.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLNamedReadTest, "UnrealExtendedSQL.Contracts.TypedRead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLNamedReadTest::RunTest(const FString& Parameters)
{
	FESQLProfile Profile;
	Profile.Id = TEXT("reader");
	TSharedPtr<FESQLSession> World;
	if (!TestTrue(TEXT("Memory session"), FESQLSession::Open(Profile, World).IsSuccess())) return false;
	const FString Json = TEXT(R"({
		"id":"lookup","version":1,"mode":"read","cardinality":"many",
		"parameters":[{"id":"in_01","name":"minimum","type":"int64"}],
		"columns":[{"id":"out_01","alias":"reward","type":"int64"}]
	})");
	const FString Sql = TEXT("SELECT 9223372036854775807 AS reward WHERE :minimum <= 1;");
	TestFalse(TEXT("Wrong alias even without rows"), World->LoadContract(
		TEXT("SELECT :minimum AS price WHERE 0"), Json).IsSuccess());
	TestFalse(TEXT("Reject extra statements"), World->LoadContract(Sql + TEXT(" SELECT 1"), Json).IsSuccess());
	TestFalse(TEXT("Reject undeclared parameter"), World->LoadContract(Sql.Replace(TEXT(":minimum"), TEXT(":cost")), Json).IsSuccess());
	TestFalse(TEXT("Require unique pin ids"), World->LoadContract(Sql, Json.Replace(TEXT("out_01"), TEXT("in_01"))).IsSuccess());
	TestFalse(TEXT("Write cannot masquerade as read"), World->LoadContract(TEXT("CREATE TABLE t(v)"), Json).IsSuccess());
	if (!TestTrue(TEXT("Register typed read"), World->LoadContract(Sql, Json).IsSuccess())) return false;
	TestFalse(TEXT("No silent replacement"), World->LoadContract(Sql, Json).IsSuccess());
	TestTrue(TEXT("Computed type checked at execution"), World->LoadContract(
		TEXT("SELECT :minimum AS reward UNION ALL SELECT 'wrong'"), Json.Replace(TEXT("lookup"), TEXT("mixed"))).IsSuccess());
	TestTrue(TEXT("Nullable result"), World->LoadContract(TEXT("SELECT NULL AS reward WHERE :minimum=0"),
		Json.Replace(TEXT("lookup"), TEXT("nullable")).Replace(TEXT("int64"), TEXT("int64?"))).IsSuccess());
	TestTrue(TEXT("Row budget"), World->LoadContract(TEXT("SELECT :minimum AS reward UNION ALL SELECT 9"),
		Json.Replace(TEXT("lookup"), TEXT("capped")).Replace(TEXT("\"cardinality\""),
			TEXT("\"budget\":{\"class\":\"interaction\",\"max_rows\":1},\"cardinality\""))).IsSuccess());

	int32 Immediate = 0;
	auto Refused = [&](FESQLResult Result)
	{
		TestFalse(TEXT("Refused bad input before execution"), Result.IsSuccess());
		++Immediate;
	};
	World->ReadNamed(TEXT("Lookup"), UESQLRead::BindInteger(TEXT("minimum"), 0), Refused);
	World->ReadNamed(TEXT("lookup"), {}, Refused);
	World->ReadNamed(TEXT("lookup"), {{TEXT("minimum"), FESQLValue::Text(TEXT("1"))}}, Refused);
	World->ReadNamed(TEXT("lookup"), UESQLRead::BindInteger(TEXT("Minimum"), 0), Refused);
	World->WriteNamed(TEXT("lookup"), {}, Refused);
	TestEqual(TEXT("Exactly one refusal each"), Immediate, 5);

	TArray<FESQLResult> Answers;
	const auto Append = [&](FESQLResult Result) { Answers.Add(MoveTemp(Result)); };
	for (const TCHAR* Name : {TEXT("lookup"), TEXT("mixed"), TEXT("nullable"), TEXT("capped")})
	{
		World->ReadNamed(Name, UESQLRead::BindInteger(TEXT("minimum"), 0), Append);
	}
	World->ReadNamed(TEXT("lookup"), UESQLRead::BindInteger(TEXT("minimum"), 2), Append);
	TestTrue(TEXT("Loading barrier"), World->LoadContract(Sql, Json).Status == EESQLStatus::Busy);
	World->Close();
	if (!TestEqual(TEXT("Every read delivered"), Answers.Num(), 5)) return false;
	TestTrue(TEXT("Exact signed int64"), Answers[0].IsSuccess() && Answers[0].Rows.Num() == 1 &&
		Answers[0].Rows[0][0].IntegerValue == MAX_int64);
	TestTrue(TEXT("Late type mismatch discards earlier rows"), Answers[1].Status == EESQLStatus::SchemaMismatch &&
		Answers[1].Rows.IsEmpty() && Answers[1].Message.Contains(TEXT("reward")));
	TestTrue(TEXT("NULL preserved"), Answers[2].IsSuccess() && Answers[2].Rows.Num() == 1 &&
		Answers[2].Rows[0][0].Type == EESQLType::Null);
	TestTrue(TEXT("No truncated answers"), Answers[3].Status == EESQLStatus::TooManyRows && Answers[3].Rows.IsEmpty());
	TestTrue(TEXT("Empty list retains columns"), Answers[4].IsSuccess() && Answers[4].Rows.IsEmpty() &&
		Answers[4].Columns.Num() == 1 && Answers[4].Columns[0] == TEXT("reward"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLNamedWriteTest, "UnrealExtendedSQL.Contracts.CheckedSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLNamedWriteTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Purchase-") + FGuid::NewGuid().ToString());
	if (FPaths::DirectoryExists(Root) || !IFileManager::Get().MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	FESQLProfile Profile;
	Profile.Id = TEXT("shop");
	Profile.InitialSchema = TEXT("CREATE TABLE wallet(credits INTEGER NOT NULL) STRICT; INSERT INTO wallet VALUES(20);")
		TEXT("CREATE TABLE purchased(id TEXT PRIMARY KEY) STRICT;");
	const FString Sql = TEXT("UPDATE wallet SET credits=credits-10 WHERE credits>=10; -- ; ignored\n")
		TEXT("INSERT INTO purchased SELECT :id WHERE NOT EXISTS (SELECT 1 FROM purchased WHERE id=:id);");
	const FString Json = TEXT(R"({
		"id":"buy","version":1,"mode":"write","expect_rows":[1,1],"refused_as":["no_money","already_owned"],
		"parameters":[{"id":"in_01","name":"id","type":"text","max_bytes":24}]
	})");
	TSharedPtr<FESQLSession> World;
	if (!TestTrue(TEXT("New world"), FESQLSession::Open(Profile, World).IsSuccess())) return false;
	TestFalse(TEXT("One check per statement"), World->LoadContract(Sql, Json.Replace(TEXT("[1,1]"), TEXT("[1]"))).IsSuccess());
	if (!TestTrue(TEXT("Register command"), World->LoadContract(Sql, Json).IsSuccess())) return false;
	TArray<FESQLResult> Answers;
	const auto Append = [&](FESQLResult Result) { Answers.Add(MoveTemp(Result)); };
	for (int32 Attempt = 0; Attempt < 2; ++Attempt)
	{
		World->WriteNamed(TEXT("buy"), {{TEXT("id"), FESQLValue::Text(TEXT("a;b"))}}, Append);
	}
	const FString Save = Root / TEXT("slot.db");
	World->CopyTo(Save, Append);
	World->Close();
	World.Reset();
	if (!TestEqual(TEXT("Both attempts and one snapshot"), Answers.Num(), 3)) return false;
	TestTrue(TEXT("First purchase"), Answers[0].IsSuccess());
	TestTrue(TEXT("Second command refused after debit"), Answers[1].Status == EESQLStatus::Refused &&
		Answers[1].Message == TEXT("already_owned"));
	if (!TestTrue(TEXT("Snapshot complete"), Answers[2].IsSuccess())) return false;

	Profile.SnapshotPath = Save;
	TestFalse(TEXT("Restore refuses a second seed"), Profile.Validate().IsSuccess());
	Profile.InitialSchema.Reset();
	Profile.Role = EESQLRole::Replica;
	TestFalse(TEXT("Replica cannot adopt a world"), Profile.Validate().IsSuccess());
	Profile.Role = EESQLRole::Authority;
	TArray<uint8> Original, After;
	if (!TestTrue(TEXT("Original snapshot readable"), FFileHelper::LoadFileToArray(Original, *Save))) return false;
	if (!TestTrue(TEXT("Restore into memory"), FESQLSession::Open(Profile, World).IsSuccess())) return false;
	Answers.Reset();
	FESQLStatement Balance;
	Balance.Sql = TEXT("SELECT credits, (SELECT count(*) FROM purchased) AS count_owned FROM wallet");
	World->Read(Balance, Append);
	TestTrue(TEXT("Copy while busy is a separate request"), World->CopyTo(Save, Append) > 0);
	World->Close();
	if (!TestEqual(TEXT("Restored read and collision"), Answers.Num(), 2)) return false;
	TestTrue(TEXT("Second debit rolled back"), Answers[0].IsSuccess() && Answers[0].Rows.Num() == 1 &&
		Answers[0].Rows[0][0].IntegerValue == 10 && Answers[0].Rows[0][1].IntegerValue == 1);
	TestTrue(TEXT("No silent overwrite"), Answers[1].Status == EESQLStatus::InUse);
	TestTrue(TEXT("Snapshot byte stable"), FFileHelper::LoadFileToArray(After, *Save) && Original == After);
	return true;
}

#endif
