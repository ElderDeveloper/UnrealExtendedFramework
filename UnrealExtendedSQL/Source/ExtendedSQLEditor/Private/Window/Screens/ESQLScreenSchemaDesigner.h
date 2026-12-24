// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Window/ESQLWindow.h"

namespace ESQL::Window
{
	/** A reference between two tables. Most have one pair of columns, some name a whole key. */
	struct FTableLink
	{
		FString Table, Parent;
		TArray<FString> Columns, Target;
		/** "pilot_id, mission_id" */
		static FString Names(const TArray<FString>& List) { return FString::Join(List, TEXT(", ")); }
	};
	TArray<FTableLink> TableLinks(const FTableInfo& Table);

	/** The dialog that creates, edits and duplicates tables. It works on a copy of the design and sends the whole design to
	 * schema_preview and schema_apply, which check it, name the risks and make one undo step.
	 * A column remembers where it comes from, so it can be renamed and moved and keeps its values. */
	class FTableDesigner
	{
	public:
		enum class EMode : uint8 { New, Edit, Copy, AddColumn };

		explicit FTableDesigner(FWindow& In) : W(In) {}

		void Open(const FString& Table, EMode Mode, const FString& Focus = {});
		void Forget() { Fields.Reset(); }
		/** The commands spec... of the dialog. */
		bool Act(const FString& Name, const FString& Id, const FString& Sub);
		void OnInput(const FString& Id, const FString& Value);
		void OnFocus(const FString& Id);
		bool CanDismiss();
		bool IsOpen() const { return !Fields.IsEmpty() && W.HasModal(); }
		/** Shows the busy state when the project is so large that the work takes a moment. */
		static void Work(FWindow& W, const TCHAR* Label, TFunction<void()> Do);

		/** The draft has the new design. Old is empty for a new table. */
		TFunction<void(const FString& Old, const FString& New, const FString& Column, const FString& Message)> Applied;

	private:
		struct FField
		{
			int32 Id = 0;
			/** The column of the source table that this one comes from. Empty for a new column. */
			FString Origin;
			FString Name, Type = TEXT("TEXT");
			bool bKey = false, bRequired = false, bUnique = false, bIndexed = false;
			/** The place in the key, from 1. Zero follows the order of the columns. */
			int32 Part = 0;
			TOptional<FString> Default;
			/** Choices are lines. */
			FString Min, Max, Choices;
			/** "mission.id" */
			FString Ref;
			int32 RefAt = MAX_int32;
			/** The column as the file has it, and the type that is shown for it. An untouched part keeps its spelling. */
			TSharedPtr<FJsonObject> Raw;
			FString RawType;
		};
		/** A reference with more than one column. */
		struct FKeyLink
		{
			int32 At = MAX_int32;
			TArray<int32> Columns;
			FString Table;
			TArray<FString> Target;
		};
		enum class EShown : uint8 { Nothing, Sql, Checks, Leaving };

		FWindow& W;
		FString Source, Copy, Name;
		bool bCatalog = false, bRows = false, bDirty = false;
		TArray<FField> Fields;
		TArray<FKeyLink> Links;
		/** Unique keys of more than one column that a reference can name. */
		TArray<FKeyLink> Keys;
		/** The rest of the design, for example its checks. */
		TSharedPtr<FJsonObject> Design;
		TMap<FString, TArray<FString>> Uses;
		int32 Current = 0, NextId = 1;

		EShown Shown = EShown::Nothing;
		FString Sql, Reviewed;
		TWeakPtr<SWidget> DetailPart, ResultPart;
		TArray<FString> Report, Risks;

		void Load(const FString& Table, EMode Mode, const FString& Focus);
		FString Title() const;
		void Show(const FString& Focus = {});
		void Changed();
		FWidget Rows();
		FWidget Line(int32 Index);
		FWidget Detail();
		FWidget Result();
		float TableHeight() const;
		void AddLink(int32 KeyIndex);

		FField& Add(const FString& NewName = {});
		FField* Field(int32 Id) { return Fields.FindByPredicate([Id](const FField& Item) { return Item.Id == Id; }); }
		TArray<int32> KeyOrder() const;
		TArray<FString> UsersOf(const FField& Item) const;
		TArray<FOption> Targets(const FField& Item) const;
		TSharedRef<FJsonObject> Column(const FField& Item) const;
		TSharedRef<FJsonObject> Request() const;
		bool Review();
		void Apply(bool bSure);
	};
}
