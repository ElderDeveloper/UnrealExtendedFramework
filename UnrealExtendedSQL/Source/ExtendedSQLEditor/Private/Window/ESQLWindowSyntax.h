// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class ITextLayoutMarshaller;

/** The colours of SQL and JSON in every code area. The HTML editor has the same two functions, inkSql and inkJson. */
namespace ESQL::Window
{
	enum class EInk : uint8 { Word, Key, String, Number, Constant, Null, Note, Value };

	struct FInkRun
	{
		int32 Start = 0, End = 0;
		EInk Ink = EInk::Word;
	};

	/** The coloured parts of a text, in order. What lies between them has the colour of the area. The text may be wrong or unfinished. */
	TArray<FInkRun> InkSql(const FString& Text);
	TArray<FInkRun> InkJson(const FString& Text);
	/** A text to read that names no language shows by its first word what it is. "sql", "json" or nothing. */
	FString LanguageOf(const FString& Text);
	/** "word", "key" ... as in the class names of the page and in the shared cases. */
	const TCHAR* InkName(EInk Ink);

	/** Longer texts stay in one colour, because every keystroke colours the whole text again. */
	constexpr int32 MaxInk = 60000;

	/** For every text area of the kit. Language is sql, json or empty. It splits lines only at CR and LF, where Slate's own also splits at
	 * Unicode's line ends and would write them back as line feeds. GetText joins lines with LF. */
	TSharedRef<ITextLayoutMarshaller> MakeMarshaller(const FString& Language);
}
