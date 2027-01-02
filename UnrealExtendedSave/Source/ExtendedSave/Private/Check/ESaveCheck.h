// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class AESaveCheckActor;
class UESaveCheckValues;
class UESaveGameData;
class UWorld;

/**
 * Saves examples of every kind of variable, loads them, and compares what comes back.
 *
 * It runs as the automation test UnrealExtendedSave.Values, and in every build but Shipping as the console
 * command Extended.Save.Check, so that a packaged game can be checked as well.
 *
 * It writes a report and a save file to Saved/ExtendedSave/Check, or to the folder given on the command line with
 * -SaveCheckDir=. It also loads the save files that other runs left there: with one folder for every version of
 * Unreal and for packaged games, each run checks the files of the ones before it. Scripts/check_engines.py does
 * all of that with one command.
 */
class FESaveCheck
{
public:
	explicit FESaveCheck(UWorld& InWorld);

	/** Whether everything came back right. */
	bool Run();

	/** The lines of the report. */
	const TArray<FString>& GetReport() const { return Report; }

private:
	struct FRow
	{
		FString Check;
		TArray<FString> Problems;
	};

	/** One saved example of everything, as a slot's file. */
	UESaveGameData* MakeSample();
	void CheckSample(const UESaveGameData& Sample);
	void CheckValues(const UESaveGameData& Sample);
	void CheckSaveObject(const UESaveGameData& Sample);
	void CheckOldVersion(const UESaveGameData& Sample);
	void CheckMigration();
	void CheckActors(const UESaveGameData& Sample);
	/** Saves one set of values and loads it into an object that has another. 0 are the defaults. Returns what came back wrong. */
	TArray<FString> RoundTrip(int32 SavedSet, int32 CurrentSet, TArray<FString>& OutChanged) const;

	void WriteSampleFile();
	void CheckFiles();
	/** How long a level with many actors takes, as a line for the report. */
	FString Measure();

	/** Adds problems to a check's row. Without any, the check passed so far. */
	void Note(const TCHAR* Check, const TArray<FString>& Problems);
	void Expect(const TCHAR* Check, bool bPassed, const TCHAR* Problem);

	AESaveCheckActor* SpawnActor() const;

	UWorld& World;
	FString Folder;
	/** This Unreal and build, for example "5.8.1 packaged". */
	FString Build;
	/** While a file of another run is checked, its row takes every note. */
	FString FileRow;

	TArray<FRow> Rows;
	TArray<FString> Report;
};
