// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/PlatformFileManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowStepsTest, "UnrealExtendedSQL.Window.Steps", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Runs a step file of Tests/EditorParity on the window and writes result.json, pictures and the project's files, as html.mjs does for the HTML editor.
 * -ESQLSteps=<file> -ESQLOut=<folder> -ESQLSize=1600x960 -ESQLProject=<folder>. Without a file it runs a short tour. */
bool FESQLWindowStepsTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	FString StepFile, Out, SizeText = TEXT("1600x960"), Folder;
	const TCHAR* Line = FCommandLine::Get();
	FParse::Value(Line, TEXT("-ESQLSteps="), StepFile);
	FParse::Value(Line, TEXT("-ESQLOut="), Out);
	FParse::Value(Line, TEXT("-ESQLSize="), SizeText);
	FParse::Value(Line, TEXT("-ESQLProject="), Folder);
	FString Text = TEXT(R"([{"list":true},{"click":"tab:schema","list":true},{"click":"menu:File","list":true},{"click":"dismiss"},{"type":"ite","into":"#treeFind","list":true}])");
	if (!StepFile.IsEmpty() && !FFileHelper::LoadFileToString(Text, *StepFile)) { AddError(TEXT("Cannot read ") + StepFile); return false; }
	TArray<TSharedPtr<FJsonValue>> Steps, Results;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Steps)) { AddError(TEXT("The step file is not a JSON list.")); return false; }
	FString Width, Height;
	SizeText.Split(TEXT("x"), &Width, &Height);
	const FIntPoint Size(FMath::Clamp(FCString::Atoi(*Width), 320, 7680), FMath::Clamp(FCString::Atoi(*Height), 240, 4320));

	// A workflow can set up a build. The project keeps neither its settings nor its catalog.
	TMap<FString, TArray<uint8>> Settings; // Empty for a file that was not there.
	for (const TCHAR* Name : {TEXT("DefaultEditor.ini"), TEXT("DefaultGame.ini")})
		FFileHelper::LoadFileToArray(Settings.Add(FPaths::ProjectConfigDir() / Name), *(FPaths::ProjectConfigDir() / Name), FILEREAD_Silent);
	const FString Catalogs = FPaths::ProjectContentDir() / TEXT("ExtendedSQLGenerated");
	const bool bHadCatalogs = IFileManager::Get().DirectoryExists(*Catalogs);
	ON_SCOPE_EXIT
	{
		for (const auto& Item : Settings)
		{
			TArray<uint8> Now;
			FFileHelper::LoadFileToArray(Now, *Item.Key, FILEREAD_Silent);
			if (Now == Item.Value) continue;
			if (Item.Value.IsEmpty()) IFileManager::Get().Delete(*Item.Key, false, true, true);
			else FFileHelper::SaveArrayToFile(Item.Value, *Item.Key);
		}
		if (!bHadCatalogs) IFileManager::Get().DeleteDirectory(*Catalogs, false, true);
	};

	const FProjectCopy Project(Folder); // Never the original.
	const double Begin = FPlatformTime::Seconds();
	FDriver Driver(Project, Size);
	const double Opened = FPlatformTime::Seconds() - Begin;
	for (const auto& Value : Steps)
	{
		// Some answers are only needed on one side, such as the packaging settings of the Unreal project.
		if (FString Only; Value->AsObject()->TryGetStringField(TEXT("only"), Only) && Only != TEXT("unreal"))
		{
			const auto Skipped = MakeShared<FJsonObject>();
			Skipped->SetObjectField(TEXT("step"), Value->AsObject());
			Results.Add(MakeShared<FJsonValueObject>(Skipped));
			continue;
		}
		const auto Result = Driver.Step(*Value->AsObject(), Out);
		FString Error;
		if (Result->TryGetStringField(TEXT("error"), Error))
		{
			// The pictures and the inventory of a failed step still help. The parity script reports the error, a plain run fails.
			if (StepFile.IsEmpty()) AddError(Error);
			else AddInfo(TEXT("PROBLEM ") + Error);
		}
		if (Results.IsEmpty()) Result->SetNumberField(TEXT("opened"), FMath::RoundToInt32(Opened * 1000));
		Results.Add(MakeShared<FJsonValueObject>(Result));
	}
	if (Out.IsEmpty()) return !HasAnyErrors();
	// The project's files as they are now, to compare what was published.
	auto& Files = FPlatformFileManager::Get().GetPlatformFile();
	const FString Copy = Out / TEXT("files");
	Files.DeleteDirectoryRecursively(*Copy);
	TestTrue(TEXT("Copy the project's files"), Files.CreateDirectoryTree(*Copy) && Files.CopyDirectoryTree(*Copy, *Project.Source, true));
	FString Written;
	FJsonSerializer::Serialize(Results, TJsonWriterFactory<>::Create(&Written));
	return TestTrue(TEXT("Write result.json"), FFileHelper::SaveStringToFile(Written, *(Out / TEXT("result.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
}

#endif
