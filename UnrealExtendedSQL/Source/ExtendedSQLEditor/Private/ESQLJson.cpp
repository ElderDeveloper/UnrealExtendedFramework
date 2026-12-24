// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLJson.h"

#include "ESQLPropertyData.h"

#include <charconv>

namespace ESQL::JsonText
{
namespace
{
	const TCHAR* Large = TEXT("JSON must be text up to 1 MiB");
	const TCHAR* Lone = TEXT("Lone surrogate. Write both halves of the character");

	bool IsDigit(TCHAR Sign) { return Sign >= '0' && Sign <= '9'; }
	bool IsHigh(uint32 Code) { return Code >= 0xD800 && Code < 0xDC00; }
	bool IsLow(uint32 Code) { return Code >= 0xDC00 && Code < 0xE000; }

	int32 HexDigit(TCHAR Sign)
	{
		return IsDigit(Sign) ? Sign - '0' : Sign >= 'a' && Sign <= 'f' ? Sign - 'a' + 10 : Sign >= 'A' && Sign <= 'F' ? Sign - 'A' + 10 : -1;
	}

	/** Digits and power of ten without zeros at the ends. 1.10 and 11e-1 are both ("11", -1). */
	struct FExact
	{
		FString Digits;
		int64 Power = 0;

		explicit FExact(const TCHAR* At, int32 Length)
		{
			int64 Written = 0, Fraction = 0;
			int32 I = Length && *At == '-';
			bool bPoint = false;
			for (; I < Length && At[I] != 'e' && At[I] != 'E'; ++I)
			{
				if (At[I] == '.') { bPoint = true; continue; }
				Fraction += bPoint;
				if (!Digits.IsEmpty() || At[I] != '0') Digits.AppendChar(At[I]);
			}
			if (++I < Length)
			{
				const bool bMinus = At[I] == '-';
				for (I += bMinus || At[I] == '+'; I < Length; ++I) Written = FMath::Min<int64>(Written * 10 + At[I] - '0', 999999999);
				if (bMinus) Written = -Written;
			}
			int32 End = Digits.Len();
			while (End && Digits[End - 1] == '0') --End;
			Power = Written - Fraction + Digits.Len() - End;
			Digits.LeftInline(End);
			if (Digits.IsEmpty()) Power = 0;
		}
	};

	/** Null, or why a consumer with 64-bit floating point numbers would not get this number. */
	const TCHAR* Problem(const TCHAR* At, int32 Length)
	{
		const FExact Exact(At, Length);
		if (Exact.Digits.IsEmpty()) return nullptr;
		if (Exact.Power >= 0)
		{
			int64 Value = 0;
			const bool bShort = Exact.Digits.Len() + Exact.Power <= 16;
			if (bShort)
			{
				Value = FCString::Atoi64(*Exact.Digits);
				for (int64 I = 0; I < Exact.Power; ++I) Value *= 10;
			}
			return bShort && Value <= 9007199254740991 ? nullptr : TEXT("Unsafe JSON integer. Use a string for exact identifiers");
		}
		static const TCHAR* Lossy = TEXT("Lossy JSON number. Quote exact decimals");
		TArray<ANSICHAR, TInlineAllocator<64>> Token;
		for (int32 I = 0; I < Length; ++I) Token.Add(static_cast<ANSICHAR>(At[I]));
		double Value = 0;
		const auto Parsed = std::from_chars(Token.GetData(), Token.GetData() + Token.Num(), Value);
		if (Parsed.ec != std::errc() || !FMath::IsFinite(Value)) return Lossy;
		ANSICHAR Buffer[64];
		const auto Written = std::to_chars(Buffer, Buffer + sizeof(Buffer), Value);
		const FString Shortest(static_cast<int32>(Written.ptr - Buffer), Buffer);
		const FExact Back(*Shortest, Shortest.Len());
		return Back.Power == Exact.Power && Back.Digits == Exact.Digits ? nullptr : Lossy;
	}

	FString Decoded(const TCHAR* At, const TCHAR* End)
	{
		FString Result;
		Result.Reserve(End - At);
		while (At < End)
		{
			if (*At != '\\') { Result.AppendChar(*At++); continue; }
			const TCHAR Kind = At[1];
			At += 2;
			if (Kind == 'u')
			{
				const TCHAR Code = static_cast<TCHAR>(HexDigit(At[0]) << 12 | HexDigit(At[1]) << 8 | HexDigit(At[2]) << 4 | HexDigit(At[3]));
				Result.AppendChars(&Code, 1); // AppendChar leaves out a zero character.
				At += 4;
			}
			else Result.AppendChar(Kind == 'n' ? '\n' : Kind == 'r' ? '\r' : Kind == 't' ? '\t' : Kind == 'b' ? '\b' : Kind == 'f' ? '\f' : Kind);
		}
		return Result;
	}

	class FReader
	{
	public:
		FReader(const FString& Text, TArray<FNode>& InNodes) : Begin(*Text), At(*Text), End(*Text + Text.Len()), Nodes(InNodes) {}

		bool Document()
		{
			Space();
			if (At == End) { Why = TEXT("Empty text is not JSON. Use \"\" for an empty JSON string"); return false; }
			if (!Value(INDEX_NONE, 1)) return false;
			Space();
			return At == End || Fail(At, TEXT("Unexpected text after the value"));
		}

		FString Error() const
		{
			if (!Wrong) return Why;
			int32 Line = 1, Column = 1;
			for (const TCHAR* I = Begin; I < Wrong; ++I)
			{
				if (*I == '\n' || (*I == '\r' && !(I + 1 < Wrong && I[1] == '\n'))) { ++Line; Column = 1; }
				else if (*I != '\r' && !(IsLow(*I) && I > Begin && IsHigh(I[-1]))) ++Column; // An emoji is one character.
			}
			return FString::Printf(TEXT("Line %d, column %d: %s"), Line, Column, *Why);
		}

	private:
		const TCHAR* Begin;
		const TCHAR* At;
		const TCHAR* End;
		const TCHAR* Wrong = nullptr;
		FString Why;
		TArray<FNode>& Nodes;

		bool Fail(const TCHAR* Where, const FString& Reason)
		{
			Wrong = Where;
			Why = Reason;
			return false;
		}

		TCHAR Peek() const { return At < End ? *At : TCHAR(0); }
		void Space() { while (At < End && (*At == ' ' || *At == '\t' || *At == '\r' || *At == '\n')) ++At; }

		bool Take(const TCHAR* Word)
		{
			const int32 Length = FCString::Strlen(Word);
			if (End - At < Length || FCString::Strncmp(At, Word, Length)) return false;
			At += Length;
			return true;
		}

		bool Value(int32 Parent, int32 Depth)
		{
			if (Depth > MaxDepth) return Fail(At, FString::Printf(TEXT("Excessive JSON nesting. The limit is %d levels"), MaxDepth));
			const TCHAR* From = At;
			const int32 Mine = Nodes.AddDefaulted();
			Nodes[Mine].Start = At - Begin;
			Nodes[Mine].Parent = Parent;
			const TCHAR First = Peek();
			EKind Kind = EKind::Null;
			if (First == '{' || First == '[') { if (!Container(Mine, Depth)) return false; Kind = Nodes[Mine].Kind; }
			else if (First == '"') { Kind = EKind::String; if (!String()) return false; }
			else if (IsDigit(First) || (First == '-' && !(End - At > 8 && !FCString::Strncmp(At, TEXT("-Infinity"), 9)))) { Kind = EKind::Number; if (!Number()) return false; }
			else if (Take(TEXT("true")) || Take(TEXT("false"))) Kind = EKind::Boolean;
			else if (!Take(TEXT("null")))
			{
				for (const TCHAR* Word : {TEXT("NaN"), TEXT("Infinity"), TEXT("-Infinity")})
					if (Take(Word)) return Fail(From, FString(TEXT("Invalid JSON constant ")) + Word);
				return Fail(From, First == '\'' ? TEXT("Use double quotes for a text") : TEXT("Expected a value"));
			}
			Nodes[Mine].Kind = Kind;
			Nodes[Mine].End = At - Begin;
			return true;
		}

		bool Container(int32 Mine, int32 Depth)
		{
			const bool bObject = *At == '{';
			const TCHAR Close = bObject ? '}' : ']';
			Nodes[Mine].Kind = bObject ? EKind::Object : EKind::Array;
			TSet<FString, Properties::FExactKeys> Names;
			++At;
			Space();
			int32 Before = INDEX_NONE;
			while (At == End || *At != Close || Before != INDEX_NONE)
			{
				const TCHAR* KeyStart = At;
				const TCHAR* KeyEnd = At;
				if (bObject)
				{
					if (Peek() != '"') return Fail(At, TEXT("Expected a key in double quotes"));
					if (!String()) return false;
					KeyEnd = At;
					FString Name = Decoded(KeyStart + 1, KeyEnd - 1);
					for (const TCHAR Sign : Name) if (!Sign) return Fail(KeyStart, TEXT("Embedded zero in a JSON key"));
					bool bKnown = false;
					Names.Add(MoveTemp(Name), &bKnown);
					if (bKnown) return Fail(KeyStart, TEXT("Duplicate JSON member"));
					Space();
					if (Peek() != ':') return Fail(At, TEXT("Expected a colon after the key"));
					++At;
					Space();
				}
				const int32 Entry = Nodes.Num();
				if (!Value(Mine, Depth + 1)) return false;
				if (bObject) { Nodes[Entry].KeyStart = KeyStart - Begin; Nodes[Entry].KeyEnd = KeyEnd - Begin; }
				(Before == INDEX_NONE ? Nodes[Mine].First : Nodes[Before].Next) = Entry;
				Before = Nodes[Mine].Last = Entry;
				Nodes[Entry].Index = Nodes[Mine].Count++;
				Space();
				if (At < End && *At == Close) break;
				if (Peek() != ',') return Fail(At, FString::Printf(TEXT("Expected a comma or %c"), Close));
				const TCHAR* Comma = At++;
				Space();
				if (At < End && *At == Close) return Fail(Comma, FString::Printf(TEXT("Remove the comma before %c"), Close));
			}
			++At;
			return true;
		}

		/** Four hex digits, or -1. */
		int32 Hex(const TCHAR* From) const
		{
			int32 Code = 0;
			for (int32 I = 0; I < 4; ++I)
			{
				const int32 Digit = From + I < End ? HexDigit(From[I]) : -1;
				if (Digit < 0) return -1;
				Code = Code << 4 | Digit;
			}
			return Code;
		}

		bool String()
		{
			const TCHAR* From = At++;
			while (At < End && *At != '"')
			{
				const TCHAR* Here = At++;
				if (*Here < ' ') return Fail(Here, TEXT("Write this character as an escape such as \\n"));
				if (IsHigh(*Here) && At < End && IsLow(*At)) { ++At; continue; }
				if (IsHigh(*Here) || IsLow(*Here)) return Fail(Here, Lone);
				if (*Here != '\\') continue;
				if (At == End) break;
				const TCHAR Kind = *At++;
				if (Kind == 'u')
				{
					const int32 Code = Hex(At);
					if (Code < 0) return Fail(Here, TEXT("\\u needs four hex digits"));
					At += 4;
					if (IsLow(Code)) return Fail(Here, Lone);
					if (!IsHigh(Code)) continue;
					const bool bPair = End - At > 1 && At[0] == '\\' && At[1] == 'u' && IsLow(FMath::Max(Hex(At + 2), 0));
					if (!bPair) return Fail(Here, Lone);
					At += 6;
				}
				else if (!Kind || !FCString::Strchr(TEXT("\"\\/bfnrt"), Kind)) return Fail(Here, TEXT("Unknown escape. Write \\\\ for a backslash"));
			}
			if (At == End) return Fail(From, TEXT("The closing quote is missing"));
			++At;
			return true;
		}

		bool Digits(const TCHAR* Missing)
		{
			const TCHAR* From = At;
			while (At < End && IsDigit(*At)) ++At;
			return At > From || Fail(At, Missing);
		}

		bool Number()
		{
			const TCHAR* From = At;
			if (*At == '-') ++At;
			const TCHAR* Whole = At;
			if (!Digits(TEXT("Expected a digit after the minus sign"))) return false;
			if (*Whole == '0' && At > Whole + 1) return Fail(From, TEXT("A number cannot start with 0"));
			if (Peek() == '.') { ++At; if (!Digits(TEXT("Expected a digit after the decimal point"))) return false; }
			if (Peek() == 'e' || Peek() == 'E')
			{
				++At;
				if (Peek() == '+' || Peek() == '-') ++At;
				if (!Digits(TEXT("Expected a digit in the exponent"))) return false;
			}
			const TCHAR* Reason = Problem(From, At - From);
			return !Reason || Fail(From, Reason);
		}
	};

	/** Characters that Slate or a browser changes in a text field: every control character except tab and line feed, and Unicode's line ends. */
	bool IsHidden(TCHAR Sign)
	{
		return (Sign < ' ' && Sign != '\n' && Sign != '\t') || Sign == 0x7F || Sign == 0x85 || Sign == 0x2028 || Sign == 0x2029;
	}
}

const TArray<FString>& KindNames()
{
	static const TArray<FString> Names = {TEXT("object"), TEXT("array"), TEXT("string"), TEXT("number"), TEXT("boolean"), TEXT("null")};
	return Names;
}

const TCHAR* KindName(EKind Kind) { return *KindNames()[static_cast<int32>(Kind)]; }

FString PathText(const FPath& Path)
{
	FString Result = TEXT("$");
	for (const FStep& Step : Path)
	{
		if (Step.Index != INDEX_NONE) { Result += FString::Printf(TEXT("[%d]"), Step.Index); continue; }
		bool bPlain = !Step.Name.IsEmpty() && !IsDigit(Step.Name[0]);
		for (const TCHAR Sign : Step.Name) bPlain &= IsDigit(Sign) || (Sign >= 'a' && Sign <= 'z') || (Sign >= 'A' && Sign <= 'Z') || Sign == '_';
		Result += TEXT(".") + (bPlain ? Step.Name : Quote(Step.Name));
	}
	return Result;
}

bool FDocument::Read(const FString& InText, FString& Error)
{
	TArray<FNode> Found;
	Error.Reset();
	if (Bytes(InText) > MaxBytes) { Error = Large; return false; }
	FReader Reader(InText, Found);
	if (!Reader.Document()) { Error = Reader.Error(); return false; }
	Text = InText;
	Nodes = MoveTemp(Found);
	return true;
}

FString FDocument::Key(int32 Index) const
{
	const FNode& Item = Nodes[Index];
	return Item.KeyStart == INDEX_NONE ? FString() : Decoded(*Text + Item.KeyStart + 1, *Text + Item.KeyEnd - 1);
}

FString FDocument::Words(int32 Index) const { return Decoded(*Text + Nodes[Index].Start + 1, *Text + Nodes[Index].End - 1); }

FPath FDocument::Path(int32 Index) const
{
	FPath Result;
	for (; Nodes[Index].Parent != INDEX_NONE; Index = Nodes[Index].Parent)
	{
		if (Nodes[Index].KeyStart == INDEX_NONE) Result.Insert(FStep(Nodes[Index].Index), 0);
		else Result.Insert(FStep(Key(Index)), 0);
	}
	return Result;
}

int32 FDocument::Child(int32 Container, const FStep& Step) const
{
	for (int32 I = Nodes[Container].First; I != INDEX_NONE; I = Nodes[I].Next)
		if (Nodes[I].KeyStart == INDEX_NONE ? Nodes[I].Index == Step.Index : Step.Index == INDEX_NONE && Key(I).Equals(Step.Name, ESearchCase::CaseSensitive)) return I;
	return INDEX_NONE;
}

int32 FDocument::Find(const FPath& Path) const
{
	int32 At = Nodes.IsEmpty() ? INDEX_NONE : 0;
	for (const FStep& Step : Path) if (At != INDEX_NONE) At = Child(At, Step);
	return At;
}

FString FDocument::Replaced(int32 Index, const FString& NewRaw) const { return Text.Left(Nodes[Index].Start) + NewRaw + Text.Mid(Nodes[Index].End); }
FString FDocument::Renamed(int32 Index, const FString& NewKey) const { return Text.Left(Nodes[Index].KeyStart) + Quote(NewKey) + Text.Mid(Nodes[Index].KeyEnd); }

/** A new last entry, spaced like the one before it. */
FString FDocument::Added(int32 Container, const FString& NewKey, const FString& NewRaw) const
{
	const FNode& Parent = Nodes[Container];
	FString New = NewRaw;
	if (Parent.Kind == EKind::Object)
	{
		const FString Colon = Parent.Count ? Text.Mid(Nodes[Parent.Last].KeyEnd, Nodes[Parent.Last].Start - Nodes[Parent.Last].KeyEnd) : FString(TEXT(":"));
		New = Quote(NewKey) + Colon + NewRaw;
	}
	return Parent.Count ? Inserted(Parent.Last, New) : Text.Left(Parent.Start + 1) + New + Text.Mid(Parent.End - 1);
}

FString FDocument::Inserted(int32 After, const FString& New) const
{
	const FNode& Parent = Nodes[Nodes[After].Parent];
	int32 From = Parent.Start + 1;
	if (Parent.Count > 1)
	{
		// The room between the last comma and the last entry.
		int32 Before = Parent.First;
		while (Nodes[Before].Next != Parent.Last) Before = Nodes[Before].Next;
		From = Text.Find(TEXT(","), ESearchCase::CaseSensitive, ESearchDir::FromStart, Nodes[Before].End) + 1;
	}
	const FString Room = Text.Mid(From, Nodes[Parent.Last].Begin() - From);
	return Text.Left(Nodes[After].End) + TEXT(",") + Room + New + Text.Mid(Nodes[After].End);
}

FString FDocument::Copied(int32 Index, const FString& NewKey) const
{
	const FNode& Item = Nodes[Index];
	return Item.KeyStart == INDEX_NONE ? Inserted(Index, Raw(Index)) : Added(Item.Parent, NewKey, Raw(Index));
}

FString FDocument::Removed(int32 Index) const
{
	const FNode& Item = Nodes[Index];
	const FNode& Parent = Nodes[Item.Parent];
	if (Parent.Count == 1) return Text.Left(Parent.Start + 1) + Text.Mid(Parent.End - 1);
	if (Item.Next != INDEX_NONE && !Item.Index) return Text.Left(Item.Begin()) + Text.Mid(Nodes[Item.Next].Begin());
	int32 Before = Parent.First;
	while (Nodes[Before].Next != Index) Before = Nodes[Before].Next;
	return Text.Left(Nodes[Before].End) + Text.Mid(Item.End);
}

FString FDocument::Moved(int32 Index) const
{
	const FNode& Left = Nodes[Index];
	const FNode& Right = Nodes[Left.Next];
	return Text.Left(Left.Start) + Raw(Left.Next) + Text.Mid(Left.End, Right.Start - Left.End) + Raw(Index) + Text.Mid(Right.End);
}

FString FDocument::Formatted(bool bIndent) const
{
	FString Result;
	Result.Reserve(Text.Len() * (bIndent ? 2 : 1));
	const auto Line = [&Result, bIndent](int32 Depth)
	{
		if (!bIndent) return;
		Result.AppendChar('\n');
		for (int32 I = 0; I < Depth; ++I) Result += TEXT("  ");
	};
	const TFunction<void(int32, int32)> Write = [&](int32 Index, int32 Depth)
	{
		const FNode& Item = Nodes[Index];
		if (Item.KeyStart != INDEX_NONE)
		{
			Result.AppendChars(*Text + Item.KeyStart, Item.KeyEnd - Item.KeyStart);
			Result += bIndent ? TEXT(": ") : TEXT(":");
		}
		if (!Item.IsContainer()) { Result.AppendChars(*Text + Item.Start, Item.End - Item.Start); return; }
		const bool bObject = Item.Kind == EKind::Object;
		Result.AppendChar(bObject ? '{' : '[');
		for (int32 I = Item.First; I != INDEX_NONE; I = Nodes[I].Next)
		{
			Line(Depth + 1);
			Write(I, Depth + 1);
			if (Nodes[I].Next != INDEX_NONE) Result.AppendChar(',');
		}
		if (Item.Count) Line(Depth);
		Result.AppendChar(bObject ? '}' : ']');
	};
	if (!Nodes.IsEmpty()) Write(0, 0);
	return Result;
}

FString Quote(const FString& Words, bool bVisible)
{
	FString Result = TEXT("\"");
	for (const TCHAR Sign : Words)
	{
		if (Sign == '"' || Sign == '\\') { Result.AppendChar('\\'); Result.AppendChar(Sign); }
		else if (Sign == '\n') Result += TEXT("\\n");
		else if (Sign == '\r') Result += TEXT("\\r");
		else if (Sign == '\t') Result += TEXT("\\t");
		else if (Sign == '\b') Result += TEXT("\\b");
		else if (Sign == '\f') Result += TEXT("\\f");
		else if (Sign < ' ' || (bVisible && IsHidden(Sign))) Result += FString::Printf(TEXT("\\u%04x"), static_cast<uint32>(Sign));
		else Result.AppendChar(Sign);
	}
	Result.AppendChar('"');
	return Result;
}

bool Unquote(const FString& Inside, FString& Words)
{
	FDocument Token;
	FString Error;
	if (!Token.Read(TEXT("\"") + Inside + TEXT("\""), Error)) return false;
	Words = Token.Words(0);
	return true;
}

bool NeedsEscapes(const FString& Words, bool bLine)
{
	for (const TCHAR Sign : Words) if (IsHidden(Sign) || (bLine && Sign < ' ')) return true;
	return false;
}

int32 Bytes(const FString& Text)
{
	int32 Result = 0;
	for (int32 I = 0; I < Text.Len(); ++I)
	{
		const uint32 Code = Text[I];
		if (IsHigh(Code) && I + 1 < Text.Len() && IsLow(Text[I + 1])) { Result += 4; ++I; }
		else Result += Code < 0x80 ? 1 : Code < 0x800 ? 2 : 3;
	}
	return Result;
}

bool IsNumber(const FString& Token, FString& Error)
{
	FDocument Number;
	if (!Token.IsEmpty() && (Token[0] == '-' || IsDigit(Token[0])) && Number.Read(Token, Error) && Number.Node(0).Kind == EKind::Number && Number.Node(0).End == Token.Len()) return true;
	FString Place;
	if (Error.Split(TEXT(": "), &Place, &Error)) return false; // The place says nothing in a field of one line.
	Error = TEXT("Enter a number such as 12 or 0.5");
	return false;
}
}
