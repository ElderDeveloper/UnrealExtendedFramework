// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCompatibility.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCatalogTest, "UnrealExtendedSQL.Stress.Guest.CatalogDifferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressCatalogTest::RunTest(const FString&)
{
	// One difference at a time between two builds. The report must name that table, under the right heading and no other.
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Differences-") + FGuid::NewGuid().ToString());
	if (!IFileManager::Get().MakeDirectory(*Root, true)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	int32 Fingerprints = 0;
	const auto Fingerprint = [&](const FString& Sql, const TArray<FString>& Tables, FESQLCatalogManifest& Out)
	{
		++Fingerprints;
		FESQLProfile Profile;
		Profile.Id = TEXT("differences");
		Profile.InitialSchema = Sql;
		const FString Path = Root / (FGuid::NewGuid().ToString() + TEXT(".db"));
		TSharedPtr<FESQLSession> Session;
		FString Error;
		bool bCopied = false;
		if (!FESQLSession::Open(Profile, Session).IsSuccess()) return false;
		Session->CopyTo(Path, [&](FESQLResult Value){ bCopied = Value.IsSuccess(); });
		Session->Close();
		if (bCopied && UESQLCompatibility::FingerprintSQLCatalog(Path, Tables, Out, Error)) return true;
		AddError(FString::Printf(TEXT("Catalog %d could not be fingerprinted. %s"), Fingerprints, *Error));
		return false;
	};
	const FString Rules = TEXT("CREATE TABLE rules(id INTEGER PRIMARY KEY,body TEXT) STRICT;INSERT INTO rules VALUES(1,'keep');");
	const FString Table = TEXT("CREATE TABLE prices(shop TEXT,item TEXT,cost ANY,note TEXT,PRIMARY KEY(shop,item)) STRICT;");
	const FString Data = TEXT("INSERT INTO prices VALUES('a','x',1,''),('a','y',2,NULL),('b','x',0.0,'Fine'),('b','y','3','tail');");
	const FString Extra = TEXT("CREATE INDEX by_item ON prices(item);CREATE TRIGGER watch AFTER UPDATE ON prices BEGIN SELECT 1; END;");
	enum { Definition = 1, Indexes = 2, Triggers = 4, Rows = 8 };
	struct FCase { const TCHAR* What; const TCHAR* From; const TCHAR* To; int32 Expected; };
	const FCase Cases[] = {
		{TEXT("nothing"), TEXT("'keep'"), TEXT("'keep'"), 0},
		{TEXT("the order of the rows"), TEXT("('a','x',1,''),('a','y',2,NULL)"), TEXT("('a','y',2,NULL),('a','x',1,'')"), 0},
		{TEXT("one number"), TEXT("'y',2"), TEXT("'y',4"), Rows},
		{TEXT("two costs swapped"), TEXT("'x',1,''),('a','y',2"), TEXT("'x',2,''),('a','y',1"), Rows},
		{TEXT("INTEGER and REAL"), TEXT("'x',1,"), TEXT("'x',1.0,"), Rows},
		{TEXT("TEXT and INTEGER"), TEXT("'y','3'"), TEXT("'y',3"), Rows},
		{TEXT("NULL and empty text"), TEXT("2,NULL"), TEXT("2,''"), Rows},
		{TEXT("letter case"), TEXT("'Fine'"), TEXT("'fine'"), Rows},
		{TEXT("a trailing space"), TEXT("'tail'"), TEXT("'tail '"), Rows},
		{TEXT("a missing row"), TEXT(",('b','y','3','tail')"), TEXT(""), Rows},
		{TEXT("collation"), TEXT("item TEXT"), TEXT("item TEXT COLLATE NOCASE"), Definition},
		{TEXT("the key order"), TEXT("KEY(shop,item)"), TEXT("KEY(item,shop)"), Definition},
		{TEXT("a check"), TEXT("note TEXT"), TEXT("note TEXT CHECK(note<>'no')"), Definition},
		{TEXT("an index column"), TEXT("prices(item);"), TEXT("prices(note);"), Indexes},
		{TEXT("an index direction"), TEXT("prices(item);"), TEXT("prices(item DESC);"), Indexes},
		{TEXT("an index condition"), TEXT("prices(item);"), TEXT("prices(item) WHERE note IS NOT NULL;"), Indexes},
		{TEXT("an index name"), TEXT("by_item"), TEXT("by_goods"), Indexes},
		{TEXT("a trigger body"), TEXT("SELECT 1;"), TEXT("SELECT 2;"), Triggers},
		{TEXT("a missing trigger"), TEXT("CREATE TRIGGER watch AFTER UPDATE ON prices BEGIN SELECT 1; END;"), TEXT(""), Triggers},
	};
	FESQLCatalogManifest Host, Guest;
	const FString Base = Rules + Table + Data + Extra;
	int32 Seed = 3, Scale = 1, Accepted = 0;
	FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Seed);
	FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
	if (!Fingerprint(Base, {TEXT("rules"), TEXT("prices")}, Host)) return false;
	for (int32 I = 0; I < UE_ARRAY_COUNT(Cases) * Scale; ++I)
	{
		const auto& Case = Cases[I % UE_ARRAY_COUNT(Cases)];
		if (!TestTrue(TEXT("The fixture contains its difference"), Base.Contains(Case.From, ESearchCase::CaseSensitive)) ||
			!Fingerprint(Base.Replace(Case.From, Case.To, ESearchCase::CaseSensitive), {TEXT("rules"), TEXT("prices")}, Guest)) return false;
		for (const bool bSwap : {false, true})
		{
			const auto Report = bSwap ? UESQLCompatibility::CompareSQLTables(Guest, Host) : UESQLCompatibility::CompareSQLTables(Host, Guest);
			const auto Names = [](bool bNamed) { return bNamed ? TArray<FString>{TEXT("prices")} : TArray<FString>{}; };
			TestTrue(FString::Printf(TEXT("Builds that differ in %s"), Case.What), Report.bCompared && Report.bComparedSchema &&
				Report.Changed == Names(Case.Expected != 0) && Report.ChangedDefinitions == Names(Case.Expected & Definition) &&
				Report.ChangedIndexes == Names(Case.Expected & Indexes) && Report.ChangedTriggers == Names(Case.Expected & Triggers) &&
				Report.ChangedRows == Names(Case.Expected & Rows) && Report.MissingOnGuest.IsEmpty() && Report.ExtraOnGuest.IsEmpty());
		}
	}
	if (!Fingerprint(Base, {TEXT("rules")}, Guest)) return false;
	TestTrue(TEXT("A table that one side lacks"), UESQLCompatibility::CompareSQLTables(Host, Guest).MissingOnGuest == TArray<FString>{TEXT("prices")} &&
		UESQLCompatibility::CompareSQLTables(Guest, Host).ExtraOnGuest == TArray<FString>{TEXT("prices")});

	// The guest reads this text from a host that it does not trust yet.
	FRandomStream Random(Seed);
	const FString Wire = Host.Encode();
	for (int32 Step = 0; Step < 5000 * Scale; ++Step)
	{
		FString Bad = Wire;
		for (int32 I = Random.RandHelper(3); I >= 0; --I)
		{
			static const TCHAR* Pieces[] = {TEXT("|"), TEXT("="), TEXT(","), TEXT("2|"), TEXT("A"), TEXT("0"), TEXT("\n"), TEXT("<b>"), TEXT("\u00e9")};
			const int32 At = Random.RandHelper(Bad.Len());
			const FString Piece = Pieces[Random.RandHelper(UE_ARRAY_COUNT(Pieces))];
			switch (Random.RandHelper(4))
			{
			case 0: Bad.InsertAt(At, Piece); break;
			case 1: Bad.RemoveAt(At, FMath::Min(1 + Random.RandHelper(70), Bad.Len() - At)); break;
			case 2: Bad[At] = Piece[0]; break;
			default: Bad += Bad.Mid(At); break;
			}
			if (Bad.IsEmpty()) Bad = TEXT("2|");
		}
		FESQLCatalogManifest Read;
		if (!FESQLCatalogManifest::Decode(Bad, Read)) continue;
		++Accepted;
		FESQLCatalogManifest Again;
		bool bSafe = Read.IsValid() && Read.Encode().Len() == Bad.Len() && FESQLCatalogManifest::Decode(Read.Encode(), Again) && Again.Encode() == Read.Encode();
		for (const auto& Pair : Read.Tables)
			for (const TCHAR C : Pair.Key) bSafe &= (C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '_';
		if (!bSafe) { AddError(FString::Printf(TEXT("Seed %d step %d. An unsafe manifest was accepted. %s"), Seed, Step, *Bad.Left(300))); return false; }
	}
	return TestTrue(TEXT("Some damaged manifests stay well formed"), Accepted > 25);
}
#endif
