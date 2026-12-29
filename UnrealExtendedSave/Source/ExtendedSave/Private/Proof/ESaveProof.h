// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESaveProofArchive.h"

class AESaveProofActor;
class UESaveProofValues;
class UWorld;

/** One saved example of everything the proof checks. */
struct FESaveProofSample
{
	TArray<uint8> Values;
	TArray<uint8> Progress;
	TArray<uint8> Old;
	TArray<uint8> FirstActor;
	TArray<uint8> SecondActor;

	/** What could not be saved. Not in the file. */
	TArray<FString> Lost;

	void Serialize(FArchive& Ar);
};

/**
 * Step 1 of Docs/DevelopmentPlan.md: finds out in a real Unreal how the new save format has to work.
 *
 * It runs as the automation test UnrealExtendedSave.Proof and, in every build but Shipping, as the console
 * command Extended.Save.Proof. A packaged game is the run that counts most: there Unreal treats renamed
 * variables differently.
 *
 * It writes a report and a save file to Saved/ExtendedSave/Proof, or to the folder given on the command line
 * with -ProofDir=. It also reads the save files other runs left there, so with one folder for every Unreal
 * version and for packaged games, each run checks the files of the ones before it.
 */
class FESaveProof
{
public:
	explicit FESaveProof(UWorld& InWorld);

	/** Whether at least one way to take variables passes every check. */
	bool Run();

	/** The lines of the report. */
	const TArray<FString>& GetReport() const { return Report; }

private:
	static constexpr int32 NumFilters = 4;

	struct FRow
	{
		FString Check;
		/** Which ways to take variables were checked, and what went wrong with each. */
		bool bChecked[NumFilters] = {};
		TArray<FString> Problems[NumFilters];
	};

	// One way to take variables, from start to end.
	void RunChecks();
	FESaveProofSample MakeSample();
	void CheckSample(const FESaveProofSample& Sample);
	void CheckProgress(const TArray<uint8>& Bytes);
	void CheckOldVersion(const TArray<uint8>& Bytes);
	void CheckActors(const FESaveProofSample& Sample);
	/** Saves one set of values and loads it into an object that has another. 0 are the defaults. Returns what came back wrong. */
	TArray<FString> RoundTrip(int32 SavedSet, int32 CurrentSet, const FESaveProofRules& WithRules, TArray<FString>* OutChanged = nullptr) const;

	void CheckFiles();
	void WriteSampleFile();
	void Observe();
	void Measure();

	/** Adds problems to a check's row. Without any, the check passed so far. */
	void Note(const TCHAR* Check, const TArray<FString>& Problems);
	void Expect(const TCHAR* Check, bool bPassed, const TCHAR* Problem);
	bool Passes(int32 Filter) const;
	/** The way the writer should use: the simplest one that passes every check so far. */
	TOptional<EESaveProofFilter> FindBest() const;

	AESaveProofActor* SpawnActor() const;

	UWorld& World;
	FString Folder;
	/** This Unreal and build, for example "5.8.1 packaged". */
	FString Build;

	FESaveProofRules Rules;
	/** While a file of another run is checked, its row takes every note. */
	FString FileRow;

	TArray<FRow> Rows;
	TArray<FString> Report;
};
