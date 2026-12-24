// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Window/ESQLWindowKit.h"
#include "Window/ESQLWindowProject.h"

/** How a value looks, from the "display" hint of its column in columns/<table>.json. The HTML's medal, art, rank and check. */
namespace ESQL::Window::Looks
{
	/** The word after "as": title icon badge amount image, or nothing. */
	FString As(const FColumnInfo& Column);
	/** The column named by "with". */
	FString With(const FColumnInfo& Column);
	/** The first column with this look. */
	const FColumnInfo* Find(const FTableInfo& Table, const TCHAR* Look);
	/** The colour of a value, "#rrggbb". A value without one gets the plain accent. */
	FString Accent(const FColumnInfo* Column, const FString& Value);

	/** A small framed icon in a colour. */
	FWidget Medal(const FString& Icon, const FString& Color, float Size = 29);
	/** A coloured word with a dot. */
	FWidget Badge(const FString& Words, const FString& Color);
	/** The tick box of a cell, which only shows its value. */
	FWidget Tick(bool bOn);
	/** A landscape in the colour with a title over it. */
	FWidget Poster(const FString& Color, const FItems& Legend);
	/** The preview of an asset with a title over it. */
	FWidget Preview(const FString& Asset, const FItems& Legend);
	/** The words of a structured value: "3 items", "2 keys". */
	FString Summary(const FJsonObject& Cell);
}
