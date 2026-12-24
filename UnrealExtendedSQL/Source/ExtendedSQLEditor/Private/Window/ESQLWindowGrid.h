// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWindowKit.h"

namespace ESQL::Window
{
	/** A long list of lines. Only the visible ones exist, so 100,000 are no problem. Make must return the same line for the same index. */
	FWidget List(const FString& Id, int32 Count, TFunction<FWidget(int32)> Make, const FMargin& Margin = FMargin(0));

	struct FGridColumn
	{
		/** The name in "sort:<Id>" and in "row:<index>:<Id>". */
		FString Id;
		FItems Head;
		FString Tip;
		/** Numbers and ticks stand on the right. */
		bool bRight = false;
		bool bSort = false;
	};

	/** A table of any length with a fixed head. Columns take the width of their content and share the rest, as in the browser. */
	struct FGrid
	{
		/** Also the name of the control that has the keyboard, "#grid". */
		FString Id;
		TArray<FGridColumn> Columns;
		int32 Rows = 0;
		/** The content of one cell, made when its row becomes visible. Call Window.Redraw() when the data changes. */
		TFunction<FWidget(int32 Row, int32 Column)> Cell;
		TFunction<bool(int32 Row)> Selected;
		/** The content of the numbered column at the left edge, which does not scroll sideways. Leave it empty for no such column. */
		TFunction<FWidget(int32 Row)> Number;
		bool bCompact = false;
		/** A click sends "row:<index>:<column>", a double click "openRow:<index>:<column>". */
		bool bClick = false;
	};
	FWidget Grid(const FGrid& Data);

	/** Makes the visible rows of a list or table again, for example when their data has arrived. A held scroll bar stays held. */
	void RemakeRows(const FWidget& Root);

	/** Brings a row into view. */
	void ShowRow(const FWidget& Root, const FString& Id, int32 Row);
}
