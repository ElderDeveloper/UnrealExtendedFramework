// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPIE.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLCompareTest, "UnrealExtendedSQL.PIE.Compare", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Random small tables against a plain comparison in memory. */
bool FESQLCompareTest::RunTest(const FString&)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Compare-") + FGuid::NewGuid().ToString());
	IFileManager::Get().MakeDirectory(*Root, true);
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	const auto Open = [&](const FString& Name, const FString& Schema)
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("compare");
		Profile.InitialSchema = Schema;
		TSharedPtr<FESQLSession> Session;
		TSharedPtr<FESQLInspection> Result;
		if (const auto Opened = FESQLSession::Open(Profile, Session); !Opened.IsSuccess()) { AddError(Opened.Message); return Result; }
		Session->CopyTo(Root / Name, [](FESQLResult) {});
		Session->Close();
		FESQLInspection::OpenSave(Root / Name, Result);
		return Result;
	};
	FRandomStream Random(20261224);
	const TCHAR* Names[] = {TEXT("a"), TEXT("B"), TEXT("ab"), TEXT("é"), TEXT("z"), TEXT(""), TEXT("Z"), TEXT("\U0001F600"), TEXT("\uFFE0")};
	for (int32 Round = 0; Round < 25; ++Round)
	{
		using FKey = TPair<int32, int32>; // The place in Names, because a map ignores the case of a text.
		TMap<FKey, int32> Sides[2];
		TSharedPtr<FESQLInspection> Copies[2];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			FString Schema = TEXT("CREATE TABLE item(name TEXT NOT NULL,part INTEGER NOT NULL,pay INTEGER,PRIMARY KEY(name,part)) STRICT;");
			for (int32 I = Random.RandHelper(14); I > 0; --I) Sides[Side].Add({Random.RandHelper(UE_ARRAY_COUNT(Names)), Random.RandRange(-2, 2)}, Random.RandHelper(3));
			for (const auto& Row : Sides[Side]) Schema += FString::Printf(TEXT("INSERT INTO item VALUES('%s',%d,%d);"), Names[Row.Key.Key], Row.Key.Value, Row.Value);
			Copies[Side] = Open(FString::Printf(TEXT("%d-%d.db"), Round, Side), Schema);
			if (!TestTrue(TEXT("Open a copy"), Copies[Side].IsValid())) return false;
		}
		int32 Added = 0, Removed = 0, Changed = 0;
		for (const auto& Row : Sides[1]) if (!Sides[0].Contains(Row.Key)) ++Added;
		for (const auto& Row : Sides[0])
			if (const int32* Other = Sides[1].Find(Row.Key)) Changed += *Other != Row.Value;
			else ++Removed;
		FESQLTableDifference Whole, Part;
		if (!TestTrue(TEXT("Compare"), FESQLInspection::Compare(*Copies[0], *Copies[1], TEXT("item"), 0, 1000, Whole).IsSuccess())) return false;
		TestTrue(FString::Printf(TEXT("Round %d: %d %d %d, expected %d %d %d"), Round, int32(Whole.Added), int32(Whole.Removed), int32(Whole.Changed), Added, Removed, Changed),
			Whole.Added == Added && Whole.Removed == Removed && Whole.Changed == Changed && Whole.Rows.Num() == Whole.Total() && Whole.RowsA == Sides[0].Num() && Whole.RowsB == Sides[1].Num());
		FESQLInspection::Compare(*Copies[0], *Copies[1], TEXT("item"), 1, 2, Part);
		TestTrue(TEXT("A part is the same part of the whole"), Part.Total() == Whole.Total() && Part.Rows.Num() == FMath::Clamp(Whole.Rows.Num() - 1, 0, 2) &&
			(Part.Rows.IsEmpty() || (Part.Rows[0].Before == Whole.Rows[1].Before && Part.Rows[0].After == Whole.Rows[1].After)));
		// The other direction finds the same rows.
		FESQLTableDifference Back;
		FESQLInspection::Compare(*Copies[1], *Copies[0], TEXT("item"), 0, 1000, Back);
		TestTrue(TEXT("Backwards"), Back.Added == Whole.Removed && Back.Removed == Whole.Added && Back.Changed == Whole.Changed);
	}

	// Kinds of values that look alike, and tables without a common key.
	const auto Old = Open(TEXT("old.db"), TEXT("CREATE TABLE odd(id INTEGER PRIMARY KEY,v ANY) STRICT;INSERT INTO odd VALUES(1,1),(2,'1'),(3,NULL),(4,x'31'),(5,2);CREATE TABLE bare(a,b);INSERT INTO bare VALUES(1,2),(1,2),(NULL,3);"));
	const auto New = Open(TEXT("new.db"), TEXT("CREATE TABLE odd(id INTEGER PRIMARY KEY,v ANY) STRICT;INSERT INTO odd VALUES(1,1.0),(2,x'31'),(3,''),(4,x'31'),(5,2);CREATE TABLE bare(a,b);INSERT INTO bare VALUES(1,2),(NULL,3),(NULL,4);"));
	FESQLTableDifference Odd, Bare;
	if (!Old || !New) return false;
	FESQLInspection::Compare(*Old, *New, TEXT("odd"), 0, 10, Odd);
	FESQLInspection::Compare(*Old, *New, TEXT("bare"), 0, 10, Bare);
	TestTrue(TEXT("The type of a value counts"), Odd.Changed == 3 && !Odd.Added && !Odd.Removed);
	TestTrue(TEXT("Equal rows are matched one by one"), Bare.Keys.IsEmpty() && Bare.Added == 1 && Bare.Removed == 1 && !Bare.Changed);
	return !HasAnyErrors();
}
#endif
