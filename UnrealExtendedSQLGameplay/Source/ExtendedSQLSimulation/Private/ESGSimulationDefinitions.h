// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGSimulationState.h"

// Stored, versioned descriptions of profiles, activities, routines, shifts, jobs, slot types, scenes,
// happenings and lines. Their fields carry the names of the operation that uses them, so an operation can name one
// and override single fields. A record keeps the version that it began with.
namespace ESG::Simulation
{
	/** The fields of one version, or null. Version 0 asks for the newest and returns its number. */
	const FRow* Defined(const FRow& Root, const TCHAR* Kind, const FString& Id, int64& Version);
	/** The duty names of every earlier version of a profile, with the names that they have now. */
	const FRow& RenamesOf(const FRow& Root, const FString& Profile, int64 Version);
	/** Nobody may begin anything new with this definition. */
	bool IsRetired(const FRow& Root, const TCHAR* Kind, const FString& Id);
	/** The arguments of an operation, completed from the definition that "use" names. Null after a refusal. */
	TSharedPtr<const FRow> Completed(FContext& C, const TCHAR* Kind, const FRow& A);
	bool RegisterDefinitions();

	/** Only known names, so a misspelled field cannot stay unnoticed. An underline in front marks a note of the author. */
	bool OnlyFields(const FRow& Row, std::initializer_list<const TCHAR*> Names);
	/** The static checks of authored data. Empty, or the reason. */
	FString BadShift(const FRow& Shift);
	FString BadRoutine(const TArray<FValue>& Steps, const TArray<FValue>& Ids);
	FString BadOrder(const FRow& Row);
	/** The minutes of the day for one step of a way, or none. */
	bool IsPace(const FRow& Plan);
	/** A profile describes whole needs, an activity only how fast each of them changes. */
	FString BadNeeds(const FRow& Row, bool bRates);
	FString BadOffer(const FRow& Job, int64 Now);
	FString BadProgram(const FRow& Scene);
	/** The people that a scene or a happening describes. */
	FString BadCast(const FRow& Spec);
	FString BadHappening(const FRow& Spec);
	/** Steps and conditions that authored data keeps for later have to name operations that exist, with their
	 * arguments, and duties have to be described if any is. Empty, or the reason. The place goes to the host. */
	FString BadAuthored(FContext& C, const FValue& Value, const FString& Path);
	FString BadAuthored(FContext& C, const FRow& Row, const FString& Path);
	/** Conditions in a schedule. One decision has to ask them within one plan. */
	int32 CountConditions(const FValue& Value);

	/** The steps of a routine that a schedule holds itself or names. */
	struct FRoutine
	{
		const TArray<FValue>* Steps = nullptr;
		const TArray<FValue>* Ids = nullptr;
	};
	bool RoutineOf(const FRow& Root, const FRow& Plan, FRoutine& Out);
	/** One entry of "shifts": the shift itself or the definition that it names. */
	const FRow* ShiftOf(const FRow& Root, const FValue& Entry);
}
