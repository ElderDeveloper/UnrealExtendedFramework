// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Window/ESQLWindow.h"

/** The Queries tab: a visual builder or SQL, its results, and on the right its inputs, cost, contract and source.
 * ESQLScreenQuery.cpp holds the page, runs and commands, ESQLScreenQueryBuilder.cpp the builder, ESQLScreenQueryDetails.cpp the right side. */
namespace ESQL::Window
{
	class FQueryScreen final : public IScreen
	{
	public:
		/** Without queries of its own it shows those of the project. */
		explicit FQueryScreen(FWindow& In, const TSharedPtr<FOpenQueries>& InOwn = nullptr);
		virtual ~FQueryScreen() override;

		virtual FItems Tools() override;
		virtual FWidget Body() override;
		virtual FPanel Details() override;
		virtual bool Act(const FString& Name, const FString& Key, const FString& Sub) override;
		virtual void OnInput(const FString& Id, const FString& Value) override;
		virtual void OnChange(const FString& Id, const FString& Value) override;
		virtual bool OnKey(const FKeyEvent& Event, const FString& Id) override;
		virtual bool CanLeave(const FString& Command) override;
		virtual void Opened() override { bTyped = false; }
		virtual void Reset() override;

	private:
		struct FRun
		{
			/** The signature that the result belongs to, and the query that shows it. */
			FString For, Query, Error;
			TSharedPtr<FJsonObject> Reply;
			bool bPlan = false, bRunning = false;
		};
		/** One tick of the SELECT line. */
		struct FChoice
		{
			FString Key, Side;
			const FColumnInfo* Column = nullptr;
			bool bLength = false, bOn = false;
			TSharedPtr<FJsonObject> Spec;
		};

		TSharedPtr<FOpenQueries> Mine;
		FOpenQueries& Queries;
		IQuerySource& Source;

		FRun Run;
		/** The last run that counted rows and steps. The cost check keeps its numbers beside a plan. */
		FRun Counted;
		/** The graph that Visual returns to from SQL. */
		FString LastVisual;
		/** The command that waits for an answer about unsaved queries. */
		FString Next;
		/** The outputs in the dialog for order and names. */
		FCells Outputs;
		/** Keys with their labels by table, for fixed values, and the draft they belong to. */
		TMap<FString, TArray<FOption>> Keys;
		FString KeysOf;
		bool bBenchmark = false, bRunNext = false, bPlanNext = false;
		/** Handwritten SQL has changed. It waits for Run, so a half typed statement does nothing. */
		bool bTyped = false;

		// Page and runs
		/** The open query. A project without queries starts with its first table. */
		TSharedPtr<FOpenQuery> Query();
		FString Signature(const FOpenQuery& Open) const { return Open.Signature() + (bBenchmark ? TEXT("|many") : TEXT("")); }
		/** Commands and scratch SQL wait for Run. */
		bool RunsAlone(const FOpenQuery& Open) const { return !Open.bCommand && !Open.IsScratch(); }
		bool IsCurrent(const FOpenQuery& Open) const { return !Run.bRunning && !Run.For.IsEmpty() && Run.For == Signature(Open); }
		void Execute(bool bPlan);
		/** Runs a query whose result is missing or old, if it runs by itself. */
		void Ensure();
		/** After a change of the query: check it, then run it. */
		void Changed();
		void Checked(FOpenQuery& Open);
		FWidget Results();
		FWidget ResultRows(const FJsonObject& Reply) const;
		FWidget Rehearsal(const FOpenQuery& Open, const FJsonObject& Reply) const;
		void OpenScratch(const FString& Name, const FString& Sql);
		void ShowNames();
		void ShowDelete();
		void AddIndexes();
		void ExportSql();

		// Builder
		FWidget Builder(const FOpenQuery& Open);
		TArray<FChoice> Choices(const FOpenQuery& Open) const;
		void Tick(const FString& Key, bool bOn);
		FItems Filter(const FOpenQuery& Open, const FJsonObject* Spec, int32 Index, const TArray<FOption>& Columns, bool bLast);
		/** The values that a fixed filter can take, or none for free text. */
		TArray<FOption> FixedChoices(const FOpenQuery& Open, const FJsonObject& Spec);
		void SetFilter(int32 Index, const FString& Side, const FString& Column);
		void Compare(FJsonObject& Spec, bool bValue);
		/** "vq:<key>:<rest>" of the builder. False with a reason for a wrong value. */
		bool Build(const FString& Key, const FString& Rest, const FString& Value, FString& Error);
		bool BuildCommand(const FString& Name, const FString& Key);
		void ShowOutputs();
		void OutputChanged(const FString& Key, int32 Index, const FString& Value);
		bool ApplyOutputs(FString& Error);

		// Details
		FItems Parameters(const FOpenQuery& Open) const;
		FItems CostCheck(const FOpenQuery& Open) const;
		FItems ContractPart(const FOpenQuery& Open) const;
		FItems SourcePart(const FOpenQuery& Open) const;
		/** A member of the contract of handwritten SQL. False with a reason for a wrong value. */
		bool ChangeContract(FOpenQuery& Open, const FString& Key, const FString& Rest, const FString& Value, FString& Error);
	};

	/** JSON with two spaces per level. Numbers keep their spelling. */
	FString PrettyJson(const FString& Text);
	/** "Array [3]", "Object {2}" or the value. Empty when the text is no JSON. */
	FString JsonLabel(const FString& Text);
	/** Splits "2.1" into 2 and 1. */
	TPair<int32, int32> PairIndex(const FString& Text);
}
