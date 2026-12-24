// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

namespace ESQL::Window
{
	/** Nothing leaves the server. The audience of everything that a rule does not mention. */
	inline const TCHAR* const ServerOnly = TEXT("server_only");

	/** One step into a JSON value: a named key, every item of an array ("[]") or every key of a map ("*"). */
	struct FPathPart
	{
		enum class EKind : uint8 { Name, Item, Any };
		EKind Kind = EKind::Name;
		FString Name;

		static FPathPart Key(const FString& Name) { return {EKind::Name, Name}; }
		static FPathPart Item() { return {EKind::Item, FString()}; }
		static FPathPart Any() { return {EKind::Any, FString()}; }
		bool operator==(const FPathPart& Other) const { return Kind == Other.Kind && Name.Equals(Other.Name, ESearchCase::CaseSensitive); }
	};
	using FJsonPlace = TArray<FPathPart>;

	/** "tools[].level", "slots.*.id", "$" for the whole value. A name that is no plain word is quoted: ["first name"]. */
	FString PathName(const FJsonPlace& Path);

	/** An audience for one kind of value at one place of a JSON column: a field, or a limit for an object or array. */
	struct FGrant
	{
		FString Column;
		FJsonPlace Path;
		FString Type, Audience;

		bool IsLimit() const { return Type == TEXT("object") || Type == TEXT("array"); }
		/** "profile.stats.rank:string", the name of its controls. */
		FString Id() const { return Column + TEXT(".") + PathName(Path) + TEXT(":") + Type; }
		bool Same(const FGrant& Other) const { return Type == Other.Type && Column == Other.Column && Path == Other.Path; }
	};

	/** A replication rule as its file says it. Everything that the runtime's format can say is here, so opening and saving loses nothing.
	 * Whether the rule is valid is decided by FESQLPolicy alone. */
	struct FRule
	{
		FString Table;
		/** As typed. Only a whole number from 1 compiles. */
		FString Version = TEXT("1");
		TArray<FString> Keys, Columns, JsonColumns;
		/** everyone owner server_only same_as custom, or the name of a group. */
		FString Audience = TEXT("server_only");
		FString Owner;
		/** The column of each group. "$owner" looks up the group of the owner. */
		TArray<TPair<FString, FString>> Groups;
		/** Only for same_as. */
		FString Parent, ParentColumn;
		/** Only for custom. */
		FString RuleId, RuleVersion = TEXT("1");
		TArray<FString> RuleInputs;
		TArray<TPair<FString, FString>> Gates;
		TArray<FGrant> Grants;
		/** "open = 1", or empty for every row. */
		FString Rows;

		/** False with a reason when the text is not a rule. Such a file can only be edited as text. */
		static bool Read(const FString& Text, FRule& Out, FString& OutError);
		/** The one spelling of a rule: JSON.stringify(rule, null, 2) and a line feed. The HTML editor writes the same bytes. */
		FString Write() const;

		FString Group(const FString& Name) const;
		void SetGroup(const FString& Name, const FString& Column);
		/** The audience of a column that is no key. A column that is not sent is server_only. */
		FString Gate(const FString& Column) const;
		/** Sends or withholds a column. Order is the one of the table. A JSON column keeps the audiences of its fields. */
		void SetGate(const FString& Column, const FString& NewAudience, const TArray<FString>& Order, bool bJson);
		const FGrant* Grant(const FGrant& Place) const;
		/** Withholding a field, or giving a limit to everyone, removes the entry. */
		void SetGrant(const FGrant& New);
	};

	/** A text as JSON.stringify writes it. */
	FString Quote(const FString& Text);
}
