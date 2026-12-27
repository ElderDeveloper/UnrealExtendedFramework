// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCook.h"

// It saves assets into the project, so it exists only in the test host.
#if WITH_DEV_AUTOMATION_TESTS && ESQL_PROBE

#include "AssetRegistry/IAssetRegistry.h"
#include "ESQLReferenceFixture.h"
#include "ESQLStressEditor.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

/** Rows that name saved assets in every usual spelling, compared with the list that wrote them. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCookTest, "UnrealExtendedSQL.Stress.Cook.EveryNamedAsset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressCookTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const int32 Start = Seed();
	FRandomStream Random(Start);
	const FScratch Scratch(TEXT("Cook"));
	auto& Registry = IAssetRegistry::GetChecked();
	const FString Folder = TEXT("/Game/ESQLCook") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	TArray<FString> Files, Packages;
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Folder)), false, true);
		Registry.ScanModifiedAssetFiles(Files);
	};
	for (int32 I = 0; I < 12; ++I)
	{
		// Written from a temporary package, so the asset is on disk and not in memory.
		const FString Name = FString::Printf(TEXT("Icon-%d_%c"), I, 'a' + I);
		UPackage* Package = CreatePackage(*(TEXT("/Temp/") + FPackageName::GetShortName(Folder) + TEXT("/") + Name));
		auto* Asset = NewObject<UESQLReferenceFixture>(Package, *Name, RF_Public | RF_Standalone);
		Packages.Add(Folder / FString::Printf(TEXT("Set%d"), I % 3) / Name);
		Files.Add(FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Packages.Last(), FPackageName::GetAssetPackageExtension())));
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		if (!TestTrue(TEXT("Save ") + Name, UPackage::SavePackage(Package, Asset, *Files.Last(), Args))) return false;
		Asset->ClearFlags(RF_Public | RF_Standalone);
		Package->SetDirtyFlag(false);
	}
	Registry.ScanModifiedAssetFiles(Files);
	if (!Scratch.Save(TEXT("profile.json"), TEXT(R"({"format":1,"id":"cook_stress","databases":{"catalog":{"storage":"image","tables":["item"]}}})")) ||
		!Scratch.Save(TEXT("schema/item.sql"), TEXT("CREATE TABLE item(id INTEGER PRIMARY KEY,icon TEXT,data TEXT,note TEXT) STRICT;\n")) ||
		!Scratch.Save(TEXT("columns/item.json"), TEXT(R"({"table":"item","columns":{"icon":{"type":"asset","class":"/Script/CoreUObject.Object"},"data":{"type":"json"}}})"))) return false;

	const auto Object = [&](int32 I){ return Packages[I] + TEXT(".") + FPackageName::GetShortName(Packages[I]); };
	const auto Text = [&](int32 I) -> FString
	{
		switch (Random.RandHelper(10))
		{
		case 0: return Object(I);
		case 1: return Packages[I];
		case 2: return TEXT("/Script/Engine.Texture2D'") + Object(I) + TEXT("'");
		case 3: return TEXT("(Path=\"") + Object(I) + TEXT("\",Count=3)");
		case 4: return TEXT("See ") + Packages[I] + TEXT(", then open it.");
		case 5: return TEXT("first line\n") + Object(I) + TEXT("\r\nlast line");
		case 6: return TEXT("[") + Packages[I] + TEXT("] and {") + Packages[I] + TEXT("}");
		case 7: return TEXT("icon=") + Object(I) + TEXT(";");
		case 8: return TEXT("\t") + Object(I) + TEXT("\t雪");
		default: return TEXT("1/2 of ") + Packages[I] + TEXT(" and ") + Folder + TEXT("/Missing.Missing");
		}
	};
	const auto Json = [&](int32 I) -> FString
	{
		const FString Path = Object(I);
		switch (Random.RandHelper(4))
		{
		case 0: return TEXT("{\"icon\":\"") + Path + TEXT("\"}");
		case 1: return TEXT("[1,{\"deep\":[\"") + Path.Replace(TEXT("/"), TEXT("\\/")) + TEXT("\"]}]");
		case 2: return TEXT("{\"icon\":\"\\u002f") + Path.RightChop(1) + TEXT("\"}");
		default: return TEXT("{\"text\":\"{\\\"icon\\\":\\\"") + Path + TEXT("\\\"}\"}");
		}
	};
	const auto Quote = [](const FString& Value)
	{
		return TEXT("'") + Value.Replace(TEXT("'"), TEXT("''")) + TEXT("'");
	};
	TArray<FName> Found;
	TArray<FString> Notes;
	FString Error;
	int32 Named = 0;
	for (int32 Round = 0; Round < 8 * Scale(); ++Round)
	{
		TSet<FName> Declared, All;
		FString Rows;
		for (int32 I = 0, Count = Random.RandRange(1, 7); I < Count; ++I)
		{
			FString Cells[3] = {TEXT("NULL"), TEXT("NULL"), TEXT("NULL")};
			for (int32 Column = 0; Column < 3; ++Column)
			{
				if (Random.FRand() < .4f) continue;
				const int32 Asset = Random.RandHelper(Packages.Num());
				Cells[Column] = Quote(Column == 0 ? Object(Asset) : Column == 1 ? Json(Asset) : Text(Asset));
				All.Add(FName(*Packages[Asset]));
				if (Column == 0) Declared.Add(FName(*Packages[Asset]));
			}
			Rows += FString::Printf(TEXT("INSERT INTO item VALUES(%d,%s,%s,%s);\n"), I, *Cells[0], *Cells[1], *Cells[2]);
		}
		if (!Scratch.Save(TEXT("rows/item.rows.sql"), Rows)) return false;
		for (const bool bScan : {true, false})
		{
			const auto& Expected = bScan ? All : Declared;
			if (!TestTrue(FString::Printf(TEXT("Seed %d round %d: discovery. %s"), Start, Round, *Error), UESQLCookLibrary::DiscoverCookPackages(Scratch.Source, Found, Notes, Error, bScan))) return false;
			const TSet<FName> Actual(Found);
			if (Actual.Num() != Expected.Num() || Actual.Difference(Expected).Num())
			{
				AddError(FString::Printf(TEXT("Seed %d round %d scan %d: found %d packages, %d are named, %d are missing\n%s"), Start, Round, bScan, Actual.Num(), Expected.Num(), Expected.Difference(Actual).Num(), *Rows));
				return false;
			}
		}
		Named += All.Num();
	}
	// A declared path that nothing is saved for stops the cook and says where it is.
	if (!Scratch.Save(TEXT("rows/item.rows.sql"), TEXT("INSERT INTO item VALUES(4,'") + Object(0) + TEXT("',NULL,NULL),(7,'") + Folder + TEXT("/Missing.Missing',NULL,NULL);\n"))) return false;
	TestFalse(TEXT("A missing asset is reported"), UESQLCookLibrary::DiscoverCookPackages(Scratch.Source, Found, Notes, Error, true));
	TestTrue(TEXT("With its row and path. ") + Error, Error.Contains(TEXT("item.icon")) && Error.Contains(TEXT("7")) && Error.Contains(TEXT("/Missing.Missing")) && Found.IsEmpty());
	AddInfo(FString::Printf(TEXT("Seed %d: %d named assets in all spellings"), Start, Named));
	return !HasAnyErrors();
}
#endif
