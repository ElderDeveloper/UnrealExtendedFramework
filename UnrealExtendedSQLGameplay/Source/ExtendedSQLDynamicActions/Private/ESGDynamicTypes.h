// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGPlan.h"
#include "ESGWorld.h"
#include <initializer_list>

namespace ESG::Dynamic
{
	using namespace ESG::World;
	using FList = TArray<FValue>;
	using FNode = TSharedRef<FRow>;

	static constexpr int64 Largest = 9007199254740991LL;

	/** What is wrong with a definition and where. The first entry gives the reason of a refusal,
	 * dynamic_check returns all of them. */
	struct FProblems
	{
		FList List;
		FString Reason;
		/** Refuse names that nobody reads. A stored definition of an older release opens without this check. */
		bool bStrict = false;
		/** Nothing is added to these steps any more, so an argument that is not there is missing. */
		bool bComplete = true;
		/** Publication tries one modifier by itself. What does not fit then is a mistake. Together with others an edit may
		 * find its step gone or twice. */
		bool bAlone = false;
		/** The modifier whose exact edit found no step, or several. The build goes on without it. */
		FString Missed;
		/** The modifier and operation that is being applied, for the report. */
		FString Modifier, Operation;

		/** Always false, so a check can end with it. */
		bool Add(const FString& Code, const FString& Where, const FString& Detail = {});
		/** Names of commands, questions and arguments that a definition keeps for later. */
		bool Names(const FESGContext& C, const FList& Steps, const FString& Where);
		/** False for a command of the project that begins with an operation which can never run inside an action. */
		bool Command(const FESGContext& C, const FRow& Call, const FString& Where);
		/** A question whose answer is wanted, such as a sample. */
		bool Question(const FESGContext& C, const FValue& Asked, const FString& Where);
		/** What decides whether something happens. Only an answer of yes or no needs no comparison. */
		bool Condition(const FESGContext& C, const FValue& When, const FString& Where);
		/** False and a problem for a field outside the list. A name that starts with an underline is a note of the author. */
		bool Known(const FRow& Row, const FString& Where, std::initializer_list<const TCHAR*> Names);
	};

	/** A port: type, unit, range. A repeated output adds reduce, a possibly missing one empty. */
	bool ValidPort(const FRow& Port);
	/** Type and unit of what a port offers, as "integer|ore". */
	FString PortText(const FRow& Port);
	bool FitsPort(const FRow& Port, const FValue& Value);
	/** True when the command exists and belongs to the provider that the step names. */
	bool ValidHandler(const FESGContext& C, const FRow& Node);
	/** The commands of a build stay with the owners that they had at admission. */
	FString HandlerKey(const FRow& Call);
	FString HandlerOwner(const FESGContext& C, const FString& Key);

	/** A value that is only known later: {"read":"income","times":2,"round":"floor"} or the text "$input:power". */
	enum class ERef : uint8 { None, Stat, Read, Input, Sample, Answer, Context };
	ERef RefOf(const FRow& Value, FString& Name);
	ERef TokenOf(const FString& Text, FString& Name);
	/** The object form of a token, {"input":"n"} for "$input:n". Null if the text cannot stand for a number. */
	TSharedPtr<FRow> ReferenceOf(const FString& Token);
	bool HasMath(const FRow& Ref);
	/** Apply times, plus, min, max and round, then the edits of upgrades in their order. Without them any type passes through. */
	bool ApplyRef(const FRow& Ref, const FValue& Raw, FValue& Out);
	/** The largest number that a reference can give, infinite without a limit. */
	double MostOf(const FRow& Ref);
	double Rounded(double Value, const FString& Mode);
	bool ValidRound(const FRow& Row);
	/** The factor that turns From into To by the units table of a definition, or zero. */
	double UnitFactor(const FRow& Definition, const FString& From, const FString& To);

	using FLookup = TFunctionRef<FValue(ERef Kind, const FString& Name)>;
	/** Replace every token and reference of a private copy. Missing receives the first direct one without a value. */
	bool BindNames(FValue& Value, FLookup Look, FString& Missing, int32 Depth = 0);
	bool BindRow(FRow& Row, FLookup Look, FString& Missing);

	bool ExpandTemplates(FESGContext& C, FRow& Definition, FProblems& P, FRow& Uses);

	/** Names that a graph may read, with type and unit. */
	using FPorts = TMap<FString, FString>;
	/** What exists at certain moments, such as "start pulse". A sample of another moment is known by name only. */
	FPorts DefinitionPorts(const FRow& Definition, const FString& Moments);
	bool CheckFlow(FProblems& P, const FRow& Root, const FRow& Definition, const FString& Where, const FString& Moments, const FPorts* Carried = nullptr);
	/** Every value that a condition or a list of steps names must exist at that place. */
	bool CheckNames(FProblems& P, const FValue& Value, const FPorts& Known, const FString& Where);
	/** Values that every emitter of a signal carries. */
	FPorts CarriedBy(const FRow& Node, const FPorts& Known);

	bool CallbackValue(const FRow& Binding, const FValue& Value);
	bool CheckInputs(const FRow& Node, const FRow& Call);
	/** Bring the numbers whose port has "fit" to a whole one between its limits. */
	void FitInputs(const FRow& Node, FRow& Call);
	/** True if a number whose port has "zero":"skip" is nothing. */
	bool SkipsZero(const FRow& Node, const FRow& Call);
	/** True for a loop that rests before each of its turns. */
	bool HasBeat(const FRow& Node);
	bool CaptureOutputs(const FRow& Node, const FRow& Reply, FRow& Values);
	bool CaptureAnswer(const FRow& Wait, const FValue& Answer, FRow& Values);
	/** Give every output with an empty case that value before the graph runs. */
	void FillEmpty(const FRow& Node, FRow& Values);

	struct FQuestion
	{
		const FRow* Ask = nullptr;
		FString Type;
		/** Null when the question has no answer now. */
		FValue Value;
	};
	/** Ask questions of any feature for their values, all in one step of the plan. */
	bool AskValues(FESGContext& C, TArray<FQuestion>& Questions);
}
