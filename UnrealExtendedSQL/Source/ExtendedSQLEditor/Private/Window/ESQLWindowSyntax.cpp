// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindowSyntax.h"

#include "ESQLWindowStyle.h"
#include "Framework/Text/BaseTextLayoutMarshaller.h"
#include "Framework/Text/SlateTextLayout.h"
#include "Framework/Text/SlateTextRun.h"

namespace ESQL::Window
{
namespace
{
	bool IsDigit(TCHAR Sign) { return Sign >= '0' && Sign <= '9'; }
	bool IsLetter(TCHAR Sign) { return (Sign >= 'a' && Sign <= 'z') || (Sign >= 'A' && Sign <= 'Z') || Sign == '_' || Sign >= 0x80; }
	bool IsName(TCHAR Sign) { return IsLetter(Sign) || IsDigit(Sign) || Sign == '$'; }

	const TSet<FString>& SqlWords()
	{
		static const TSet<FString> Words = []
		{
			TArray<FString> List;
			FString(TEXT("ABORT ACTION ADD AFTER ALL ALTER ANALYZE AND ANY AS ASC ATTACH AUTOINCREMENT BEFORE BEGIN BETWEEN BLOB BY CASCADE CASE CAST CHECK COLLATE COLUMN COMMIT ")
				TEXT("CONFLICT CONSTRAINT CREATE CROSS DEFAULT DEFERRED DELETE DESC DISTINCT DO DROP EACH ELSE END ESCAPE EXCEPT EXCLUDED EXISTS FILTER FOR FOREIGN FROM FULL GLOB GROUP ")
				TEXT("HAVING IF IGNORE IN INDEX INNER INSERT INTEGER INTERSECT INTO IS JOIN KEY LEFT LIKE LIMIT MATCH NATURAL NOT NOTHING OF OFFSET ON OR ORDER OUTER OVER PARTITION ")
				TEXT("PRAGMA PRIMARY RAISE REAL RECURSIVE REFERENCES REINDEX RENAME REPLACE RESTRICT RETURNING RIGHT ROLLBACK ROW ROWS SELECT SET STRICT TABLE TEMP TEMPORARY TEXT THEN TO ")
				TEXT("TRANSACTION TRIGGER UNION UNIQUE UPDATE USING VACUUM VALUES VIEW VIRTUAL WHEN WHERE WINDOW WITH WITHOUT")).ParseIntoArrayWS(List);
			return TSet<FString>(List); // FString compares without case, as SQL does.
		}();
		return Words;
	}

	/** Behind the closing sign. A doubled one belongs to the text. */
	int32 SkipQuoted(const FString& Text, int32 At, TCHAR Close)
	{
		for (++At; At < Text.Len(); ++At)
		{
			if (Text[At] != Close) continue;
			if (Close == ']' || At + 1 == Text.Len() || Text[At + 1] != Close) return At + 1;
			++At;
		}
		return Text.Len();
	}

	int32 SkipNumber(const FString& Text, int32 At)
	{
		const bool bHex = Text[At] == '0' && At + 1 < Text.Len() && (Text[At + 1] == 'x' || Text[At + 1] == 'X');
		for (++At; At < Text.Len(); ++At)
		{
			const TCHAR Sign = Text[At];
			const bool bPower = !bHex && (Text[At - 1] == 'e' || Text[At - 1] == 'E') && (Sign == '+' || Sign == '-');
			if (!IsDigit(Sign) && Sign != '.' && !bPower && !(Sign < 0x80 && IsLetter(Sign))) break;
		}
		return At;
	}

	FLinearColor Color(EInk Ink)
	{
		static const FLinearColor Colors[] = {Style::Color(TEXT("#77bbff")), Style::Color(TEXT("#dae9fa")), Style::Color(TEXT("#f0bb8b")), Style::Color(TEXT("#a5dfb5")),
			Style::Color(TEXT("#74d2ef")), Style::Color(TEXT("#d5a3b6")), Style::Color(TEXT("#7d8b9a")), Style::Color(TEXT("#ffc365"))};
		return Colors[static_cast<int32>(Ink)];
	}

	class FInkMarshaller final : public FBaseTextLayoutMarshaller
	{
	public:
		explicit FInkMarshaller(const FString& In) : Language(In) {}

		virtual void SetText(const FString& Source, FTextLayout& Target) override
		{
			const FTextBlockStyle& Plain = static_cast<FSlateTextLayout&>(Target).GetDefaultTextStyle();
			bInked = !Language.IsEmpty() && Source.Len() <= MaxInk;
			const TArray<FInkRun> Parts = !bInked ? TArray<FInkRun>() : Language == TEXT("json") ? InkJson(Source) : InkSql(Source);
			TArray<FTextLayout::FNewLineData> Lines;
			int32 Part = 0;
			for (int32 At = 0; At <= Source.Len();)
			{
				int32 End = At;
				while (End < Source.Len() && Source[End] != '\r' && Source[End] != '\n') ++End;
				const auto Line = MakeShared<FString>(Source.Mid(At, End - At));
				TArray<TSharedRef<IRun>> Runs;
				const auto Add = [&](int32 From, int32 To, const FTextBlockStyle& Look)
				{
					if (To > From || Runs.IsEmpty()) Runs.Add(FSlateTextRun::Create(FRunInfo(), Line, Look, FTextRange(From - At, To - At)));
				};
				int32 Done = At;
				for (; Part < Parts.Num() && Parts[Part].Start < End; ++Part)
				{
					const int32 From = FMath::Max(Parts[Part].Start, At), To = FMath::Min(Parts[Part].End, End);
					if (From > Done) Add(Done, From, Plain);
					if (To > From) Add(From, To, FTextBlockStyle(Plain).SetColorAndOpacity(Color(Parts[Part].Ink)));
					Done = FMath::Max(Done, To);
					if (Parts[Part].End > End) break; // It goes on in the next line.
				}
				if (Done < End || Runs.IsEmpty()) Add(Done, End, Plain);
				Lines.Emplace(Line, MoveTemp(Runs));
				if (End == Source.Len()) break;
				At = End + (Source[End] == '\r' && End + 1 < Source.Len() && Source[End + 1] == '\n' ? 2 : 1);
			}
			Target.AddLines(Lines);
		}

		virtual void GetText(FString& Target, const FTextLayout& Source) override
		{
			Target.Reset();
			bool bFirst = true;
			for (const FTextLayout::FLineModel& Line : Source.GetLineModels())
			{
				if (!bFirst) Target.AppendChar('\n');
				Target += *Line.Text;
				bFirst = false;
			}
		}

		virtual bool RequiresLiveUpdate() const override { return bInked; }

	private:
		FString Language;
		bool bInked = false;
	};
}

const TCHAR* InkName(EInk Ink)
{
	static const TCHAR* Names[] = {TEXT("word"), TEXT("key"), TEXT("string"), TEXT("number"), TEXT("constant"), TEXT("null"), TEXT("note"), TEXT("value")};
	return Names[static_cast<int32>(Ink)];
}

FString LanguageOf(const FString& Text)
{
	int32 At = 0;
	while (At < Text.Len() && Text[At] <= 0x20) ++At;
	const TCHAR First = At < Text.Len() ? Text[At] : TCHAR(0), Second = At + 1 < Text.Len() ? Text[At + 1] : TCHAR(0);
	if (First == '{' || First == '[') return TEXT("json");
	if ((First == '-' && Second == '-') || (First == '/' && Second == '*')) return TEXT("sql");
	int32 End = At;
	while (End < Text.Len() && IsName(Text[End])) ++End;
	if (End == Text.Len() || Text[End] > 0x20) return {};
	static const TSet<FString> Starts = {TEXT("SELECT"), TEXT("WITH"), TEXT("INSERT"), TEXT("UPDATE"), TEXT("DELETE"), TEXT("REPLACE"), TEXT("CREATE"), TEXT("ALTER"),
		TEXT("DROP"), TEXT("PRAGMA"), TEXT("BEGIN"), TEXT("EXPLAIN")};
	return Starts.Contains(Text.Mid(At, End - At)) ? TEXT("sql") : FString();
}

TArray<FInkRun> InkSql(const FString& Text)
{
	TArray<FInkRun> Result;
	const int32 Length = Text.Len();
	const auto Next = [&](int32 At) { return At + 1 < Length ? Text[At + 1] : TCHAR(0); };
	for (int32 At = 0; At < Length;)
	{
		const int32 From = At;
		const TCHAR Sign = Text[At];
		if (Sign == '-' && Next(At) == '-')
		{
			while (At < Length && Text[At] != '\n' && Text[At] != '\r') ++At;
			Result.Add({From, At, EInk::Note});
		}
		else if (Sign == '/' && Next(At) == '*')
		{
			const int32 End = Text.Find(TEXT("*/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 2);
			At = End == INDEX_NONE ? Length : End + 2;
			Result.Add({From, At, EInk::Note});
		}
		else if (Sign == '\'' || ((Sign == 'x' || Sign == 'X') && Next(At) == '\''))
		{
			At = SkipQuoted(Text, Sign == '\'' ? At : At + 1, '\'');
			Result.Add({From, At, EInk::String});
		}
		else if (Sign == '"' || Sign == '`' || Sign == '[') At = SkipQuoted(Text, At, Sign == '[' ? ']' : Sign);
		else if (IsDigit(Sign) || (Sign == '.' && IsDigit(Next(At))))
		{
			At = SkipNumber(Text, At);
			Result.Add({From, At, EInk::Number});
		}
		else if (Sign == '?' || ((Sign == ':' || Sign == '@' || Sign == '$') && IsName(Next(At))))
		{
			for (++At; At < Length && IsName(Text[At]);) ++At;
			Result.Add({From, At, EInk::Value});
		}
		else if (IsLetter(Sign))
		{
			while (At < Length && IsName(Text[At])) ++At;
			if (From && Text[From - 1] == '.') continue; // The name of a column.
			const FString Word = Text.Mid(From, At - From);
			if (Word == TEXT("NULL")) Result.Add({From, At, EInk::Null});
			else if (Word == TEXT("TRUE") || Word == TEXT("FALSE")) Result.Add({From, At, EInk::Constant});
			else if (SqlWords().Contains(Word)) Result.Add({From, At, EInk::Word});
		}
		else ++At;
	}
	return Result;
}

TArray<FInkRun> InkJson(const FString& Text)
{
	TArray<FInkRun> Result;
	const int32 Length = Text.Len();
	for (int32 At = 0; At < Length;)
	{
		const int32 From = At;
		const TCHAR Sign = Text[At];
		if (Sign == '"')
		{
			for (++At; At < Length && Text[At] != '"' && Text[At] != '\n' && Text[At] != '\r'; ++At) if (Text[At] == '\\' && At + 1 < Length && Text[At + 1] >= ' ') ++At;
			At = FMath::Min(Length, At < Length && Text[At] == '"' ? At + 1 : At);
			int32 Colon = At;
			while (Colon < Length && (Text[Colon] == ' ' || Text[Colon] == '\t' || Text[Colon] == '\n' || Text[Colon] == '\r')) ++Colon;
			Result.Add({From, At, Colon < Length && Text[Colon] == ':' ? EInk::Key : EInk::String});
		}
		else if (IsDigit(Sign) || Sign == '-')
		{
			while (At < Length && (IsDigit(Text[At]) || FCString::Strchr(TEXT("+-.eE"), Text[At]))) ++At;
			Result.Add({From, At, EInk::Number});
		}
		else if (IsLetter(Sign))
		{
			while (At < Length && IsName(Text[At])) ++At;
			const FString Word = Text.Mid(From, At - From);
			if (Word.Equals(TEXT("null"), ESearchCase::CaseSensitive)) Result.Add({From, At, EInk::Null});
			else if (Word.Equals(TEXT("true"), ESearchCase::CaseSensitive) || Word.Equals(TEXT("false"), ESearchCase::CaseSensitive)) Result.Add({From, At, EInk::Constant});
		}
		else ++At;
	}
	return Result;
}

TSharedRef<ITextLayoutMarshaller> MakeMarshaller(const FString& Language) { return MakeShared<FInkMarshaller>(Language); }
}
