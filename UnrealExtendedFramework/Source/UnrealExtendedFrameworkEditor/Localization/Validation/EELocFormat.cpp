// Copyright Moon Punch Games. All Rights Reserved.

#include "EELocFormat.h"

#if WITH_EDITOR

#include "Internationalization/Text.h"

namespace EELocFormat
{
	static bool IsOneOf(TCHAR Ch, const TCHAR* Options)
	{
		return Ch != 0 && FCString::Strchr(Options, Ch) != nullptr;
	}

	class FParser
	{
	public:
		FParser(const FString& InText, FPattern& OutPattern)
			: Text(InText), Pattern(OutPattern)
		{
		}

		void Parse()
		{
			ParseExpression(0);
			// Check modifier syntax against the actual UE formatter as well as our branch structure.
			if (bHasModifier && Pattern.Error.Message.IsEmpty() && !FTextFormat::FromString(Text).IsValid())
			{
				Fail(0, NSLOCTEXT("EELocFeedback", "Invalid", "Invalid Unreal text format.").ToString());
			}
		}

	private:
		const FString& Text;
		FPattern& Pattern;
		int32 Cursor = 0;
		bool bHasModifier = false;

		TCHAR At(int32 Position) const { return Position < Text.Len() ? Text[Position] : 0; }
		TCHAR Peek() const { return At(Cursor); }

		void SkipSpace()
		{
			while (FChar::IsWhitespace(Peek()))
			{
				++Cursor;
			}
		}

		void Fail(int32 Start, const FString& Message, bool bRichText = false)
		{
			Pattern.Error = {Message, Start, FMath::Min(Text.Len() - Start, FMath::Max(1, Cursor - Start)), bRichText};
		}

		void Protect(int32 Start, bool bExpose = true)
		{
			if (Cursor > Start)
			{
				Pattern.Spans.Add({Start, Cursor - Start, bExpose});
			}
		}

		// Positional parameters (e.g. %2$04d) can move. Ordinary printf consumes arguments in order.
		// A percent in prose such as "100% of" must not consume the next word as a conversion.
		int32 PrintfEnd(bool& bPositional) const
		{
			int32 End = Cursor + 1;
			const auto Position = [&]()
			{
				const int32 First = End;
				while (FChar::IsDigit(At(End))) { ++End; }
				if (First < End && At(End) == TEXT('$') && At(First) != TEXT('0'))
				{
					++End;
					return true;
				}
				End = First;
				return false;
			};
			bPositional = Position();
			bool bSpaceFlag = false;
			while (IsOneOf(At(End), TEXT("-+#0' ")))
			{
				bSpaceFlag |= At(End) == TEXT(' ');
				++End;
			}
			const auto Width = [&]()
			{
				if (At(End) == TEXT('*'))
				{
					++End;
					return Position() == bPositional;
				}
				while (FChar::IsDigit(At(End))) { ++End; }
				return true;
			};
			if (!Width()) { return INDEX_NONE; }
			if (At(End) == TEXT('.'))
			{
				++End;
				if (!Width()) { return INDEX_NONE; }
			}
			if (IsOneOf(At(End), TEXT("hl")))
			{
				const TCHAR First = At(End++);
				if (At(End) == First) { ++End; }
			}
			else if (IsOneOf(At(End), TEXT("jztLw")))
			{
				++End;
			}
			else if (At(End) == TEXT('I'))
			{
				++End;
				if (Text.Mid(End, 2) == TEXT("32") || Text.Mid(End, 2) == TEXT("64")) { End += 2; }
			}
			if (bSpaceFlag && (!IsOneOf(At(End), TEXT("difFeEgGaA")) || FChar::IsAlpha(At(End + 1))))
			{
				return INDEX_NONE;
			}
			return IsOneOf(At(End), TEXT("diuoxXfFeEgGaAcCsSpn")) ? End + 1 : INDEX_NONE;
		}

		static bool IsTagName(TCHAR Ch)
		{
			return FChar::IsAlnum(Ch) || IsOneOf(Ch, TEXT("_.:-"));
		}

		void ParseTag(FExpression& Expression, TArray<int32>& OpenTags)
		{
			const int32 Start = Cursor++;
			const bool bClose = Peek() == TEXT('/');
			if (bClose) { ++Cursor; }
			const int32 NameStart = Cursor;
			while (IsTagName(Peek())) { ++Cursor; }
			const FString Name = Text.Mid(NameStart, Cursor - NameStart);
			TCHAR Quote = 0;
			while (Peek())
			{
				const TCHAR Ch = Text[Cursor++];
				if (Quote)
				{
					if (Ch == Quote) { Quote = 0; }
					else if (Ch == TEXT('\\') && Peek()) { ++Cursor; }
					continue;
				}
				if (Ch == TEXT('"') || Ch == TEXT('\'')) { Quote = Ch; }
				else if (Ch == TEXT('<')) { break; }
				else if (Ch == TEXT('>'))
				{
					const FString Value = Text.Mid(Start, Cursor - Start);
					if (bClose)
					{
						if (OpenTags.IsEmpty() || Cursor != NameStart + Name.Len() + 1)
						{
							Fail(Start, NSLOCTEXT("EELocFeedback", "ClosingTag", "Unexpected rich-text closing tag.").ToString(), true);
							return;
						}
						const FToken& Open = Expression.Tags[OpenTags.Pop()];
						if (!Name.IsEmpty() && (!Open.Value.Mid(1, Name.Len()).Equals(Name, ESearchCase::CaseSensitive)
							|| IsTagName(Open.Value[1 + Name.Len()])))
						{
							Fail(Start, NSLOCTEXT("EELocFeedback", "Order", "Nested rich-text tags close in the wrong order.").ToString(), true);
							return;
						}
					}
					else if (Text[Cursor - 2] != TEXT('/'))
					{
						OpenTags.Add(Expression.Tags.Num());
					}
					Expression.Tags.Add({Value, Start, {}});
					Protect(Start);
					return;
				}
			}
			Fail(Start, NSLOCTEXT("EELocFeedback", "Unclosed", "Unterminated rich-text tag or quoted attribute.").ToString(), true);
		}

		void ParseModifier(FToken& Token, int32 Depth)
		{
			const int32 Start = Cursor++;
			while (FChar::IsAlnum(Peek()) || Peek() == TEXT('_')) { ++Cursor; }
			const FString Modifier = Text.Mid(Start + 1, Cursor - Start - 1);
			const bool bPlural = Modifier == TEXT("plural") || Modifier == TEXT("ordinal");
			if (Peek() != TEXT('('))
			{
				if (bPlural || Modifier == TEXT("gender")) { Fail(Start, NSLOCTEXT("EELocFeedback", "Arguments", "Missing format modifier arguments.").ToString()); }
				Cursor = Start;
				return;
			}

			bHasModifier = true;
			++Cursor;
			Token.Value += Text.Mid(Start, Cursor - Start);
			Protect(Start, false);
			if (Depth >= 32)
			{
				Fail(Start, NSLOCTEXT("EELocFeedback", "TooDeep", "Too many nested format modifiers.").ToString());
				return;
			}
			while (Peek())
			{
				const int32 Syntax = Cursor;
				SkipSpace();
				FString Key;
				if (bPlural)
				{
					const int32 KeyStart = Cursor;
					while (FChar::IsAlpha(Peek())) { ++Cursor; }
					Key = Text.Mid(KeyStart, Cursor - KeyStart);
					SkipSpace();
					if (Peek() != TEXT('=') || Token.Branches.Contains(Key)
						|| !(Key == TEXT("zero") || Key == TEXT("one") || Key == TEXT("two")
							|| Key == TEXT("few") || Key == TEXT("many") || Key == TEXT("other")))
					{
						Fail(KeyStart, NSLOCTEXT("EELocFeedback", "Category", "Invalid or repeated plural category.").ToString());
						return;
					}
					++Cursor;
					SkipSpace();
				}
				else
				{
					Key = FString::FromInt(Token.Branches.Num());
				}
				Protect(Syntax, false);
				Token.Branches.Add(Key, Pattern.Expressions.Num());
				ParseExpression(Depth + 1);
				if (!Pattern.Error.Message.IsEmpty()) { return; }
				if (!Peek()) { break; }
				const int32 Separator = Cursor++;
				Protect(Separator, false);
				if (Text[Separator] == TEXT(')'))
				{
					Token.ModifierEnd = Cursor;
					if (bPlural && !Token.Branches.Contains(TEXT("other")))
					{
						Fail(Start, NSLOCTEXT("EELocFeedback", "Other", "Plural and ordinal expressions need an 'other' branch.").ToString());
					}
					return;
				}
			}
			Fail(Start, NSLOCTEXT("EELocFeedback", "Modifier", "Unterminated format modifier.").ToString());
		}

		void ParseExpression(int32 Depth)
		{
			const int32 Index = Pattern.Expressions.AddDefaulted();
			Pattern.Expressions[Index].Start = Cursor;
			TArray<int32> OpenTags;
			bool bQuoted = false;
			while (Peek() && Pattern.Error.Message.IsEmpty())
			{
				const int32 Start = Cursor;
				const TCHAR Ch = Peek();
				const TCHAR Next = At(Cursor + 1);
				if (Depth > 0 && !bQuoted && (Ch == TEXT(',') || Ch == TEXT(')'))) { break; }
				if (Depth > 0 && Ch == TEXT('"'))
				{
					bQuoted = !bQuoted;
					++Cursor;
					Protect(Start, false);
				}
				else if ((Ch == TEXT('`') && IsOneOf(Next, TEXT("{}`|,()\"")))
					|| (Depth > 0 && Ch == TEXT('\\') && IsOneOf(Next, TEXT("\\\"")))
					|| (Ch == Next && IsOneOf(Ch, TEXT("{}%"))))
				{
					Cursor += 2;
					Protect(Start);
					Pattern.Expressions[Index].Arguments.Add({Text.Mid(Start, 2), Start, {}});
				}
				else if (Ch == TEXT('{'))
				{
					++Cursor;
					while (Peek() && Peek() != TEXT('}') && Peek() != TEXT('{')) { ++Cursor; }
					if (Peek() != TEXT('}') || Text.Mid(Start + 1, Cursor - Start - 1).TrimStartAndEnd().IsEmpty())
					{
						Fail(Start, NSLOCTEXT("EELocFeedback", "Argument", "Empty or unterminated format argument.").ToString());
						return;
					}
					++Cursor;
					Protect(Start);
					FToken Token{Text.Mid(Start, Cursor - Start), Start, {}};
					// Parsing a nested branch can move the expressions array. Keep indices, never references.
					if (Peek() == TEXT('|')) { ParseModifier(Token, Depth); }
					Pattern.Expressions[Index].Arguments.Add(MoveTemp(Token));
				}
				else if (Ch == TEXT('}'))
				{
					Fail(Start, NSLOCTEXT("EELocFeedback", "Brace", "Unexpected closing brace.").ToString());
					return;
				}
				else if (Ch == TEXT('%'))
				{
					bool bPositional = false;
					const int32 End = PrintfEnd(bPositional);
					if (End == INDEX_NONE)
					{
						++Cursor;
						continue;
					}
					Cursor = End;
					Protect(Start);
					FExpression& Expression = Pattern.Expressions[Index];
					(bPositional ? Expression.Arguments : Expression.Sequential).Add({Text.Mid(Start, Cursor - Start), Start, {}});
				}
				else if (Ch == TEXT('<') && (FChar::IsAlpha(Next) || Next == TEXT('/') || Next == TEXT('_')))
				{
					ParseTag(Pattern.Expressions[Index], OpenTags);
				}
				else
				{
					++Cursor;
				}
			}

			if (!Pattern.Error.Message.IsEmpty()) { return; }
			FExpression& Expression = Pattern.Expressions[Index];
			Expression.End = Cursor;
			if (!OpenTags.IsEmpty())
			{
				const FToken& Token = Expression.Tags[OpenTags.Last()];
				Pattern.Error = {NSLOCTEXT("EELocFeedback", "OpenTag", "Unclosed rich-text tag.").ToString(), Token.Start, Token.Value.Len(), true};
			}
			Expression.Arguments.Sort([](const FToken& A, const FToken& B)
			{
				const int32 Order = A.Value.Compare(B.Value, ESearchCase::CaseSensitive);
				return Order == 0 ? A.Start < B.Start : Order < 0;
			});
		}
	};

	FPattern::FPattern(const FString& Text)
	{
		FParser(Text, *this).Parse();
	}

	static FProblem CompareLists(const TArray<FToken>& Source, const TArray<FToken>& Target, bool bTags = false)
	{
		for (int32 Index = 0; Index < FMath::Max(Source.Num(), Target.Num()); ++Index)
		{
			if (!Source.IsValidIndex(Index))
			{
				const FToken& Extra = Target[Index];
				return {FText::Format(NSLOCTEXT("EELocFeedback", "Unexpected", "Unexpected token '{0}'."), FText::FromString(Extra.Value)).ToString(), Extra.Start, Extra.Value.Len(), bTags};
			}
			const FToken& Expected = Source[Index];
			if (!Target.IsValidIndex(Index) || (Source.Num() > Target.Num()
				&& !Expected.Value.Equals(Target[Index].Value, ESearchCase::CaseSensitive)))
			{
				return {FText::Format(NSLOCTEXT("EELocFeedback", "NeedToken", "Missing token '{0}'."), FText::FromString(Expected.Value)).ToString(), Expected.Start, Expected.Value.Len(), bTags, true};
			}
			const FToken& Actual = Target[Index];
			if (!Expected.Value.Equals(Actual.Value, ESearchCase::CaseSensitive))
			{
				return {FText::Format(NSLOCTEXT("EELocFeedback", "Mismatch", "Expected '{0}', found '{1}'."), FText::FromString(Expected.Value), FText::FromString(Actual.Value)).ToString(),
					Actual.Start, Actual.Value.Len(), bTags};
			}
		}
		return {};
	}

	static FProblem CompareExpression(const FPattern& Source, int32 SourceIndex, const FPattern& Target, int32 TargetIndex)
	{
		const FExpression& A = Source.Expressions[SourceIndex];
		const FExpression& B = Target.Expressions[TargetIndex];
		FProblem Problem = CompareLists(A.Arguments, B.Arguments);
		if (Problem.Message.IsEmpty()) { Problem = CompareLists(A.Sequential, B.Sequential); }
		if (Problem.Message.IsEmpty()) { Problem = CompareLists(A.Tags, B.Tags, true); }
		if (!Problem.Message.IsEmpty()) { return Problem; }

		for (int32 Index = 0; Index < A.Arguments.Num(); ++Index)
		{
			const FToken& Expected = A.Arguments[Index];
			const FToken& Actual = B.Arguments[Index];
			const int32* Fallback = Expected.Branches.Find(TEXT("other"));
			if (!Fallback && Expected.Branches.Num() != Actual.Branches.Num())
			{
				return {NSLOCTEXT("EELocFeedback", "Branches", "Wrong number of format branches.").ToString(), Actual.Start, Actual.Value.Len()};
			}
			// A target may use additional CLDR categories. Compare them with the source fallback.
			for (const auto& Branch : Actual.Branches)
			{
				const int32* Match = Expected.Branches.Find(Branch.Key);
				if (!Match) { Match = Fallback; }
				if (!Match) { return {NSLOCTEXT("EELocFeedback", "UnexpectedBranch", "Unexpected format branch.").ToString(), Actual.Start, Actual.Value.Len()}; }
				Problem = CompareExpression(Source, *Match, Target, Branch.Value);
				if (!Problem.Message.IsEmpty()) { return Problem; }
			}
		}
		return {};
	}

	FProblem FPattern::Compare(const FPattern& Translation) const
	{
		if (!Error.Message.IsEmpty())
		{
			FProblem SourceError = Error;
			SourceError.bSource = true;
			return SourceError;
		}
		if (!Translation.Error.Message.IsEmpty()) { return Translation.Error; }
		return CompareExpression(*this, 0, Translation, 0);
	}
}

#endif // WITH_EDITOR
