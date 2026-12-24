// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWindowKit.h"
#include "ESQLWindowProject.h"

/** The open queries. Queries and Blueprint work on the same copy, as vq, vqBuffers and paramValues are shared in the HTML.
 * Tools/esql_preview.py knows the rules: what the SQL is, which inputs it has, what it costs and what its contract is. */
namespace ESQL::Window
{
	class FWindow;

	/** The most rows of a query with the budget class frame. */
	constexpr int32 FrameRows = 100;

	/** A plain value as the text of an input. A Boolean is 0 or 1. */
	FString Plain(const FJsonValue& Value);
	/** JSON on one line with sorted members, to compare two documents. */
	FString Compact(const TSharedPtr<FJsonValue>& Value);
	FString Compact(const TSharedPtr<FJsonObject>& Object);
	TSharedRef<FJsonObject> Copy(const FJsonObject& Object);
	/** "mission_id" is "MissionId", the member that an output gets by itself. */
	FString Pascal(const FString& Name);
	/** Lower-case letters, digits and _, starting with a letter. */
	bool IsSqlName(const FString& Name);
	/** The first of name, name_2, name_3 ... that is not taken. */
	FString FreeName(const FString& Name, const TArray<FString>& Taken);

	/** What the query page reads: the draft of the project, or a SQLite file that somebody opened. Every source has its own open queries. */
	class IQuerySource
	{
	public:
		using FDone = TFunction<void(const TSharedPtr<FJsonObject>& Reply, const FString& Error)>;

		virtual ~IQuerySource() = default;
		/** Tables, saved queries and the revision, which changes with every edit. A file has no saved queries. A table's Json holds
		 * its references of several columns as "links", as in the overview. */
		virtual const FProject& Project() const = 0;
		/** file_read, file_save, query_save, schema_* only for a project. page, query_cost and query_preview for both. */
		virtual TSharedPtr<FJsonObject> Call(const FString& Action, const TSharedPtr<FJsonObject>& Request = nullptr, FString* OutError = nullptr) = 0;
		/** Two sources may have queries of the same name, so each one needs slots of its own in the window. */
		virtual void Later(const FString& Slot, const FString& Action, const TSharedRef<FJsonObject>& Request, FDone Done, double Delay = 0) = 0;
		virtual void Drop(const FString& Slot) = 0;
		/** Why nothing can be saved here. Empty for the project. */
		virtual FString Locked() const { return {}; }
		virtual bool IsShown() const = 0;
		/** Another query is open: bring the page to the screen and draw it again. */
		virtual void Show() = 0;
		/** The open query, and the table that a new one starts with. */
		virtual FString& Query() = 0;
		virtual FString& Table() = 0;
	};

	class FOpenQueries;
	class IScreen;
	/** The Queries page on another source. It keeps its own open queries and results, and those of the project wait untouched. */
	TSharedRef<IScreen> MakeQueryScreen(FWindow& W, const TSharedRef<IQuerySource>& Source);

	/** A column that a design reads. Kind is text, int64, double or bytes. */
	struct FQuerySource
	{
		FString Table, Kind;
		const FColumnInfo* Column = nullptr;
		bool bNullable = false;
	};

	/** One join of a design. The first one has the side "right", every further one names its own side, "c", "d" ... */
	struct FQueryJoin
	{
		FString Side, From, Table;
		bool bLeft = false;
		/** The column pairs, "left" of the earlier table and "right" of the joined one. */
		TArray<TPair<FString, FString>> Pairs;
	};

	/** One query or command with its unsaved changes. */
	class FOpenQuery : public TSharedFromThis<FOpenQuery>
	{
	public:
		FString Id;
		bool bCommand = false;
		/** The graph as Tools/esql_visual.py compiles it, with filters and order always there. Null for handwritten SQL. */
		TSharedPtr<FJsonObject> Design;
		/** The contract. For a graph the last one that the tool could make, also of a graph that cannot be saved yet. Null for scratch SQL. */
		TSharedPtr<FJsonObject> Contract;
		FString Sql;
		/** Why Save would refuse. Sql and Contract can be there all the same. */
		FString Problem;
		/** Set when a schema change has taken parts of the graph away. The user accepts it before saving. */
		FString Notice;
		/** The parameters as the controls show them: {name, type, optional, choices: [[value, label]] or null, value}. */
		TArray<TSharedPtr<FJsonObject>> Inputs;
		/** The last answer of query_cost: problems, writes, fix {sql, add}, budget, error. */
		TSharedPtr<FJsonObject> Cost;

		bool IsVisual() const { return Design.IsValid(); }
		/** SQL without a file. */
		bool IsScratch() const { return Id == TEXT("scratch") || Id == TEXT("json_path"); }
		/** The draft has it. */
		bool IsSaved() const { return !OldContract.IsEmpty(); }
		/** Differs from what was opened. */
		bool IsPending() const;
		bool IsChecking() const { return bChecking; }
		FString Path(const TCHAR* End) const { return (bCommand ? TEXT("commands/") : TEXT("queries/")) + Id + End; }

		/** The document that holds node, row, version and budget: the design, or the contract of handwritten SQL. */
		FJsonObject& Edited() const { return IsVisual() ? *Design : *Contract; }
		/** The filter or the contract's parameter that has this name. */
		TSharedPtr<FJsonObject> Param(const FString& Name) const;
		/** The input or output with this pin ID. */
		TSharedPtr<FJsonObject> Pin(const FString& PinId) const;

		// Tables of a graph. "" and "left" are the base table.
		TArray<FString> Sides() const;
		TArray<FQueryJoin> Joins() const;
		FString TableOf(const FString& Side) const;
		static FString AliasOf(const FString& Side);
		static FString SideOf(const FString& Alias);
		FQuerySource Source(const FJsonObject& Spec) const;
		FQuerySource Source(const FString& Side, const FString& Column) const;
		/** Another table for a join, a new join after the last one, or none for an empty name. */
		void SetJoin(int32 Index, const FString& Table);
		/** Changes the kind, the start or the pairs of a join. */
		void WriteJoin(int32 Index, const FQueryJoin& Join);
		/** A table that has a relationship with the ones in use, else any other. */
		FString NextJoin() const;

		// Pins of a graph. A saved pin never loses its ID, and no other pin gets it.
		FString NewPin(const FString& Prefix, const FCells& Others = {}) const;
		/** A new output. A Boolean and a JSON column get the pin that fits them. */
		TSharedRef<FJsonObject> NewOutput(const FString& PinId, const FString& Side, const FColumnInfo& Column, const FString& Alias, bool bLength = false) const;
		TSharedPtr<FJsonObject> Output(const FString& PinId) const;
		/** Switches an output on or off. False when it is the last one. */
		bool ShowOutput(const FString& PinId, bool bShow);
		/** Takes every output, filter and sort away that Gone names. */
		void Remove(TFunctionRef<bool(const FJsonObject& Spec)> Gone);
		/** A frame query is measured with these values in every build. Changes the budget of Edited(). False with a reason. */
		bool UseFixture(FString& Error);

		/** What a request about this query holds: the graph, or SQL and contract, and the values of the inputs. */
		TSharedRef<FJsonObject> Request() const;
		/** The SQL, the values and the draft that a result belongs to. Another text means that it is out of date. */
		FString Signature() const;
		/** Call after every edit. The tool compiles and checks the query beside the editor, then OnChanged follows. */
		void Changed(double Delay = 0);
		/** Takes what an answer of the tool says about this query. */
		void Adopt(const FJsonObject& Reply);
		/** Writes the query and its contract into the draft. False after it has shown the reason. */
		bool Save();
		/** The same as a new query, which becomes the open one. This one goes back to what the draft holds. */
		bool SaveAs(const FString& NewId, bool bAsCommand);
		/** Takes both files out of the draft. */
		bool Delete();
		/** Back to what the draft holds. */
		void Drop();

	private:
		friend class FOpenQueries;
		explicit FOpenQuery(FOpenQueries& In);
		FOpenQueries& Owner;
		FWindow& W;
		IQuerySource& Origin;
		/** What this copy was opened from. */
		FString OldSql, OldContract;
		TSharedPtr<FJsonObject> OldDesign;
		bool bChecking = false;

		bool Load();
		/** Takes parts away whose table or column is gone. */
		void Repair();
		bool WasSaved(const FString& PinId) const;
		void DropJoin(const FString& Side, bool bKeep);
		TArray<TPair<FString, FString>> Link(const FString& Left, const FString& Right) const;
	};

	class FOpenQueries
	{
	public:
		/** The queries of the project. */
		explicit FOpenQueries(FWindow& In);
		FOpenQueries(FWindow& In, const TSharedRef<IQuerySource>& Source) : W(In), Origin(Source) {}

		IQuerySource& Source() const { return Origin.Get(); }

		/** The query that the source names. Null when there is none. A copy without own changes follows the draft, one with changes keeps them. */
		TSharedPtr<FOpenQuery> Open();
		TSharedPtr<FOpenQuery> Open(const FString& Id);
		/** A query that the draft does not have yet, or the scratch SQL. It becomes the open one. */
		TSharedPtr<FOpenQuery> Add(const FString& Id, const TSharedPtr<FJsonObject>& Design, const FString& Sql = {});
		/** The graph "select_<table>", or a new one with every column of the table. It becomes the open one. */
		TSharedPtr<FOpenQuery> Select(const FString& Table);
		void Forget(const FString& Id);
		bool Has(const FString& Id) const { return Buffers.Contains(Id); }
		/** Queries with changes that are not in the draft. Scratch SQL and a graph that nobody has named do not count. */
		TArray<FString> Pending() const;
		void Reset();

		/** A query was compiled or saved. */
		TMulticastDelegate<void(FOpenQuery&)> OnChanged;

		/** Test values by parameter name. Unset is NULL. Without an entry nobody has touched it, and the default counts. */
		TMap<FString, TOptional<FString>> Values;
		TOptional<FString> Value(const FJsonObject& Input) const;
		/** The value as a typed cell. Null with a reason when the text is no value of this type. */
		TSharedPtr<FJsonObject> Bound(const FJsonObject& Input, FString& Error) const;
		/** The exact cell for a text. Kind is a type of a pin. Name stands in the reason. */
		static TSharedPtr<FJsonObject> CellOf(const FString& Kind, const FString& Text, const FString& Name, FString& Error);
		/** The control "param:<name>". It writes nothing itself: pass its input event to Take. */
		FWidget Control(const FJsonObject& Input) const;
		/** True when the control was a parameter. */
		bool Take(const FString& ControlId, const FString& Text);

	private:
		friend class FOpenQuery;
		FWindow& W;
		TSharedRef<IQuerySource> Origin;
		TMap<FString, TSharedPtr<FOpenQuery>> Buffers;
		FString Revision;

		void Follow();
	};
}
