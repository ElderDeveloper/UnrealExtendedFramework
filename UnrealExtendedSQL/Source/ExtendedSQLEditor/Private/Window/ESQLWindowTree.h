// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLJson.h"
#include "ESQLPropertyData.h"
#include "ESQLWindowKit.h"

/** A JSON value as lines that fold, and the controls for one place in it. The JSON screen and the documents of an opened SQLite
 * file draw with them, as with jTree, jControl and jUpdated in the HTML editor. */
namespace ESQL::Window
{
	class FWindow;

	struct FJsonTree
	{
		JsonText::FDocument Doc;
		/** The chosen line. */
		JsonText::FPath Path;
		/** Paths of the values that show no children. */
		TSet<FString, Properties::FExactKeys> Folded;
		/** The name of the first line, usually the column. */
		FString Root;
		/** The first part of the commands. "j" sends jSelect:5, "dbRowJ" sends dbRowJSelect:5. */
		FString Act = TEXT("j");
		/** Leaves the tools out of use. */
		bool bLocked = false;
		/** The node of each line, from top to bottom. JsonLines fills it. */
		TArray<int32> Lines;

		bool IsShut(int32 Node) const;
		/** Shows everything, or only the first level. */
		void Fold(bool bShut);
		/** Folds or unfolds one place. */
		void Toggle(const JsonText::FPath& At);
		/** The place that a command such as jSelect:4 means. Without such a line it is the chosen one. */
		JsonText::FPath Place(const FString& Line) const;
		/** The chosen line, or INDEX_NONE while it is folded away. */
		int32 Chosen() const { return Lines.IndexOfByKey(Doc.Find(Path)); }
	};

	/** The lines of the tree. Only the visible ones exist. Id names the control, "#jTreeView". */
	FWidget JsonLines(const TSharedRef<FJsonTree>& Tree, const FString& Id);
	/** Scrolls to the chosen line. */
	void JsonReveal(FWindow& W, const FJsonTree& Tree, const FString& Id);

	TArray<FOption> JsonKinds();
	/** The first value of a kind, "{}", "\"\"", "0". An object for an empty name. */
	FString JsonBlank(const FString& Kind);
	/** The field for a text or a key. A text that a field would change is shown with JSON escapes. */
	FWidget JsonWords(const FString& Id, const FString& Words, const FInput& Options, bool bKey);
	/** The control for a value of this kind. Count is the number of children to name. The boolean's control is always "bind:jBool". */
	FWidget JsonValue(const FString& Kind, const FString& Raw, int32 Count, const FString& Id, bool bLocked = false);

	/** The token for what the control holds. Old stays if it says the same. False after FWindow::Fail. */
	bool JsonRead(FWindow& W, const FString& Kind, const FString& Old, const FString& Id, FString& Raw);
	/** The text and the path after "Update value" at the chosen line. KeyId may name no control. False after FWindow::Fail. */
	bool JsonUpdated(FWindow& W, const FJsonTree& Tree, const FString& Kind, const FString& Id, const FString& KeyId, FString& Text, JsonText::FPath& Path);
}
