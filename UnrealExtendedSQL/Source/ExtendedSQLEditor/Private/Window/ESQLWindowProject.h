// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/** The reply of the overview action as plain structs, and helpers for requests and cells. */
namespace ESQL::Window
{
	using FCells = TArray<TSharedPtr<FJsonValue>>;

	/** One member of a request: {TEXT("limit"), 50}. */
	struct FEntry
	{
		FString Key;
		TSharedPtr<FJsonValue> Value;
		FEntry(const TCHAR* In, const TCHAR* Text) : Key(In), Value(MakeShared<FJsonValueString>(Text)) {}
		FEntry(const TCHAR* In, const FString& Text) : Key(In), Value(MakeShared<FJsonValueString>(Text)) {}
		FEntry(const TCHAR* In, bool bValue) : Key(In), Value(MakeShared<FJsonValueBoolean>(bValue)) {}
		FEntry(const TCHAR* In, int32 Number) : Key(In), Value(MakeShared<FJsonValueNumber>(Number)) {}
		FEntry(const TCHAR* In, const TSharedRef<FJsonObject>& Object) : Key(In), Value(MakeShared<FJsonValueObject>(Object)) {}
		FEntry(const TCHAR* In, const FCells& List) : Key(In), Value(MakeShared<FJsonValueArray>(List)) {}
		FEntry(const TCHAR* In, const TArray<FString>& List);
	};
	TSharedRef<FJsonObject> Json(std::initializer_list<FEntry> Entries);

	/** Missing members read as an empty text, zero, false or nothing. */
	FString Str(const FJsonObject& Object, const TCHAR* Key);
	int32 Int(const FJsonObject& Object, const TCHAR* Key);
	bool Flag(const FJsonObject& Object, const TCHAR* Key);
	const FCells& Items(const FJsonObject& Object, const TCHAR* Key);
	TArray<FString> Strings(const FJsonObject& Object, const TCHAR* Key);
	TSharedPtr<FJsonObject> Member(const FJsonObject& Object, const TCHAR* Key);

	/** A typed cell, {"type": "integer", "value": "5"}. */
	TSharedRef<FJsonObject> Cell(const TCHAR* Type, const FString& Value);
	bool IsNull(const FJsonObject& Cell);
	bool SameCells(const FCells& A, const FCells& B);
	/** The key of a row as text, "ada / beacon". */
	FString KeyName(const FCells& Key);

	struct FColumnInfo
	{
		FString Name, Type, Declared, Default, Min, Max, RefTable, RefColumn, Label;
		TArray<FString> Choices;
		bool bKey = false, bRequired = false, bUnique = false, bIndexed = false, bDefault = false;
		/** How a value is drawn: "as", "icon", "colors", "with". Null for plain text. */
		TSharedPtr<FJsonObject> Display;
		/** Everything the tool said about the column. */
		TSharedPtr<FJsonObject> Json;

		const FString& Title() const { return Label.IsEmpty() ? Name : Label; }
	};

	struct FTableInfo
	{
		FString Name, Reason;
		bool bWorld = false, bManaged = false, bEditable = false;
		int32 Rows = 0;
		TArray<FString> Keys;
		TArray<FColumnInfo> Columns;
		TSharedPtr<FJsonObject> Json;

		const FColumnInfo* Column(const FString& Id) const;
		/** Why its design cannot be edited here. Empty when it can. */
		FString DesignLock() const;
	};

	struct FViewInfo
	{
		FString Name, Sql;
		TArray<FString> Columns;
	};

	struct FQueryInfo
	{
		FString Id;
		bool bCommand = false, bVisual = false, bDraft = false;
	};

	struct FProject
	{
		FString Profile, Title, SQLite, Revision, SourceRevision, Build;
		/** Why the draft does not compile. Usually empty. */
		FString Problem;
		bool bDraft = false, bCanUndo = false, bCanRedo = false, bPending = false, bBuilt = false;
		int32 Changes = 0, Conflicts = 0;
		TArray<FTableInfo> Tables;
		TArray<FViewInfo> Views;
		TArray<FQueryInfo> Queries;
		TArray<FString> Migrations, Policies;
		TSharedPtr<FJsonObject> Json;

		static FProject Read(const TSharedRef<FJsonObject>& Overview);
		const FTableInfo* Table(const FString& Name) const;
		const FViewInfo* View(const FString& Name) const;
		const FQueryInfo* Query(const FString& Id) const;
		int32 Rows() const;
	};
}
