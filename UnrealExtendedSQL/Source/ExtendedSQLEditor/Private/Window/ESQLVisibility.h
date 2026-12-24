// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLPolicy.h"
#include "ESQLPolicyRule.h"

/** What a guest receives. The game's own FESQLPolicy compiles the draft's rules and projects the draft's rows, so a preview is what the game sends. */
namespace ESQL::Window
{
	class FDraftFile;
	class FWindow;

	/** More rows than this are counted but not printed. */
	constexpr int32 PreviewRows = 200;
	/** Large tables are worked through in parts of this size, on all cores. */
	constexpr int32 PartRows = 2000;

	/** A player to look as. */
	struct FPerson
	{
		FString Id, Name;
		/** By the names that the rules use: "crew" and "orion". */
		TArray<TPair<FString, FString>> Groups;
		/** "Ada · orion" */
		FString Title() const;
	};

	/** The table and columns that hold the players and their groups. The user picks them, the project's rules give the first guess. */
	struct FPeopleSource
	{
		FString Table, Id, Name;
		/** The name of a group and its column. */
		TArray<TPair<FString, FString>> Groups;

		FString Write() const;
		static bool Read(const FString& Text, FPeopleSource& Out);
	};

	/** What one viewer gets of one table. */
	struct FSeen
	{
		/** Why nothing can be told. Empty for a table without a rule: it simply stays on the server. */
		FString Problem;
		/** The columns in the order of the guest's table, and which of them hold filtered JSON. */
		TArray<FString> Columns;
		TArray<bool> Json;
		FESQLProjection Rows;
		/** All rows of the table on the server. */
		int32 Total = 0;
		/** A catalog table. Its rows have no mask. */
		bool bPublic = false;

		bool Arrives(int32 Row, int32 Column) const { return bPublic || Rows[Row].IsShown(Column); }
		/** One row as a line of JSON with only what arrives. */
		FString Line(int32 Row) const;
	};

	class FVisibility
	{
	public:
		/** Reads the rules and rows again after a change of the draft. False when the project cannot be compiled. */
		bool Load(FWindow& W, FString& OutError);
		void Reset();

		/** A table without a rule stays on the server. A catalog table ships with the game, so everybody has all of it. */
		bool HasRule(const FString& Table) const { return Rules.Contains(Table); }
		bool IsPublic(const FString& Table) const { return Public.Contains(Table); }
		FString Text(const FString& Table) const { return Rules.FindRef(Table); }
		/** Who receives the rows, as the chips say it: "Owner", "Crew", "Server only", "Catalog". "Text" for a rule that has no controls. */
		FString Audience(const FString& Table) const;
		FString Published(const FString& Table) const { return Before.FindRef(Table); }
		const TMap<FString, FString>& All() const { return Rules; }
		/** After a saved rule. The rows stay as they are. */
		void SetText(const FString& Table, const FString& NewText, const FString& Revision);

		/** What the game's compiler says about this text for one table, beside all other rules that compile. Empty when it is fine. */
		FESQLPolicyIssue Check(const FString& Table, const FString& NewText) const;
		/** The tables whose saved rule does not compile. The game refuses all rules while there is one. */
		const TMap<FString, FESQLPolicyIssue>& Problems() const { return Broken; }

		const TArray<FPerson>& People() const { return Persons; }
		/** The one with this ID, else the first. An empty ID is a spectator, who is no player and in no group. */
		FPerson Person(const FString& Id) const;
		const FPeopleSource& Source() const { return Players; }
		/** False when a table or column does not exist. */
		bool SetSource(const FPeopleSource& New);
		/** The likely columns of a table with players. Without a name the likely table too. */
		FPeopleSource Suggest(const FWindow& W, const FString& Table = {}) const;
		/** Every group that a rule or the players' table names. */
		TArray<FString> GroupNames() const;

		FSeen See(const FString& Table, const FPerson& Viewer) const;
		/** All rows of a table on the server, as lines of JSON. Limit 0 is every row. */
		TArray<FString> ServerLines(const FString& Table, int32 Limit = 0) const;
		/** The rows with their exact types, in key order. Null for an unknown table. */
		const FESQLTableImage* Rows(const FString& Table) const;

	private:
		TMap<FString, FString> Rules, Before;
		TSet<FString> Public;
		/** The JSON columns of every table, by the project's column files. */
		TMap<FString, TSet<FString>> JsonColumns;
		TMap<FString, TArray<FString>> Keys;
		FString Schema, Revision, State;
		TSharedPtr<FDraftFile> File;
		mutable TMap<FString, FESQLTableImage> Images;
		FPeopleSource Players;
		TArray<FPerson> Persons;
		TMap<FESQLKey, TMap<FString, FString>> Members;
		TMap<FString, FESQLPolicyIssue> Broken;

		void ReadPeople();
		void FindBroken();
	};

	/** The one of this window. The Replication tab and the PIE inspector share it, with its rows and test players. Call Load before use. */
	TSharedRef<FVisibility> VisibilityOf(FWindow& W);

	/** "crew_mate" as "Crew mate". */
	FString TitleCase(const FString& Name);
	/** An audience of a rule for people. */
	FString AudienceName(const FString& Audience);
	/** 1,234,567 in every language, as the HTML editor writes it. */
	FString CountText(int64 Number);
	/** Lines of JSON as one text for Pre(..., "json bare"), at most PreviewRows of them. */
	FString JsonList(const TArray<FString>& Lines);
	/** One value as the previews print it. */
	FString Plain(const FESQLValue& Value);
}
