// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGScript.h"

#include <charconv>

namespace ESG::Page
{
	namespace
	{
		struct FJsonReader
		{
			const FStr& In;
			int32 At = 0;

			[[noreturn]] void Fail(const TCHAR* What) const
			{
				int32 Line = 1, Start = 0;
				for (int32 C = 0; C < At && C < In.Len; ++C) if (In.Text[C] == '\n') { ++Line; Start = C + 1; }
				ThrowError(At >= In.Len ? FString(TEXT("Unexpected end of JSON input")) : FString::Printf(TEXT("%s in JSON at line %d column %d"), What, Line, At - Start + 1), TEXT("SyntaxError"));
			}
			void Space() { while (At < In.Len && (In.Text[At] == ' ' || In.Text[At] == '\n' || In.Text[At] == '\r' || In.Text[At] == '\t')) ++At; }
			TCHAR Now() const { return At < In.Len ? In.Text[At] : 0; }
			bool Word(const TCHAR* Text)
			{
				const int32 Len = FCString::Strlen(Text);
				if (At + Len > In.Len || FMemory::Memcmp(In.Text + At, Text, Len * sizeof(TCHAR)) != 0) return false;
				At += Len;
				return true;
			}

			FStr* String()
			{
				const int32 From = ++At;
				while (At < In.Len && In.Text[At] != '"' && In.Text[At] != '\\' && In.Text[At] >= ' ') ++At;
				if (Now() == '"') { FStr* S = FStr::Make(In.Text + From, At - From); ++At; return S; }
				FString Out(FStringView(In.Text + From, At - From));
				while (true)
				{
					if (At >= In.Len || In.Text[At] < ' ') Fail(TEXT("Bad control character in string literal"));
					const TCHAR C = In.Text[At++];
					if (C == '"') return FStr::Make(Out);
					if (C != '\\') { Out.AppendChar(C); continue; }
					const TCHAR E = Now();
					++At;
					switch (E)
					{
					case 'n': Out.AppendChar('\n'); break;
					case 't': Out.AppendChar('\t'); break;
					case 'r': Out.AppendChar('\r'); break;
					case 'b': Out.AppendChar('\b'); break;
					case 'f': Out.AppendChar('\f'); break;
					case '"': case '\\': case '/': Out.AppendChar(E); break;
					case 'u':
					{
						uint32 Code = 0;
						for (int32 Digit = 0; Digit < 4; ++Digit, ++At)
						{
							if (!FChar::IsHexDigit(Now())) Fail(TEXT("Bad Unicode escape"));
							Code = Code * 16 + FParse::HexDigit(Now());
						}
						Out.AppendChar((TCHAR)Code);
						break;
					}
					default: --At; Fail(TEXT("Bad escaped character"));
					}
				}
			}

			FVal Value(int32 Depth)
			{
				if (Depth > 2000) Fail(TEXT("Too deep"));
				Space();
				const TCHAR C = Now();
				if (C == '{')
				{
					FObj* O = new FObj();
					const FVal Out(O);
					++At;
					Space();
					if (Now() == '}') { ++At; return Out; }
					while (true)
					{
						Space();
						if (Now() != '"') Fail(TEXT("Expected double-quoted property name"));
						const TRef<FStr> Name(String());
						const TRef<FStr> Key(Name->ToAtom());
						Space();
						if (Now() != ':') Fail(TEXT("Expected ':' after property name"));
						++At;
						O->Set(Key, Value(Depth + 1));
						Space();
						if (Now() == ',') { ++At; continue; }
						if (Now() != '}') Fail(TEXT("Expected ',' or '}' after property value"));
						++At;
						return Out;
					}
				}
				if (C == '[')
				{
					FArr* A = new FArr();
					const FVal Out(A);
					++At;
					Space();
					if (Now() == ']') { ++At; return Out; }
					while (true)
					{
						FVal Item = Value(Depth + 1);
						A->Items.Add(MoveTemp(Item));
						Space();
						if (Now() == ',') { ++At; continue; }
						if (Now() != ']') Fail(TEXT("Expected ',' or ']' after array element"));
						++At;
						return Out;
					}
				}
				if (C == '"') return FVal(String());
				if (Word(TEXT("true"))) return FVal(true);
				if (Word(TEXT("false"))) return FVal(false);
				if (Word(TEXT("null"))) return Null;
				ANSICHAR Buffer[400];
				int32 Num = 0;
				const int32 From = At;
				while (At < In.Len && Num < 399 && (FChar::IsDigit(In.Text[At]) || In.Text[At] == '-' || In.Text[At] == '+' || In.Text[At] == '.' || In.Text[At] == 'e' || In.Text[At] == 'E')) Buffer[Num++] = (ANSICHAR)In.Text[At++];
				Buffer[Num] = 0;
				const int32 Digit = Buffer[0] == '-' ? 1 : 0;
				double Number = 0;
				const std::from_chars_result Done = std::from_chars(Buffer, Buffer + Num, Number);
				if (!Num || !FChar::IsDigit(Buffer[Digit]) || Buffer[Digit] == '0' && FChar::IsDigit(Buffer[Digit + 1]) || Done.ptr != Buffer + Num || Buffer[Num - 1] == '.') { At = From; Fail(TEXT("Unexpected token")); }
				return FVal(Done.ec == std::errc::result_out_of_range ? FCStringAnsi::Atod(Buffer) : Number);
			}
		};

		void Quote(FStringView S, FString& Out)
		{
			Out.AppendChar('"');
			for (const TCHAR C : S)
			{
				switch (C)
				{
				case '"': Out += TEXT("\\\""); break;
				case '\\': Out += TEXT("\\\\"); break;
				case '\n': Out += TEXT("\\n"); break;
				case '\r': Out += TEXT("\\r"); break;
				case '\t': Out += TEXT("\\t"); break;
				case '\b': Out += TEXT("\\b"); break;
				case '\f': Out += TEXT("\\f"); break;
				default: if (C < ' ') Out += FString::Printf(TEXT("\\u%04x"), (uint32)C); else Out.AppendChar(C);
				}
			}
			Out.AppendChar('"');
		}

		bool Write(const FVal& Value, const FString& Step, const FString& Line, FString& Out)
		{
			switch (Value.Type)
			{
			case EType::Undefined: return false;
			case EType::Null: Out += TEXT("null"); return true;
			case EType::Bool: Out += Value.Bool ? TEXT("true") : TEXT("false"); return true;
			case EType::Number: Out += FMath::IsFinite(Value.Number) ? NumberText(Value.Number) : TEXT("null"); return true;
			case EType::String: Quote(Value.Str()->View(), Out); return true;
			default: break;
			}
			const FString Next = Step.IsEmpty() ? FString() : Line + Step;
			bool bFirst = true;
			const auto Item = [&]()
			{
				if (!bFirst) Out.AppendChar(',');
				bFirst = false;
				Out += Next;
			};
			if (const FArr* A = Value.Arr())
			{
				Out.AppendChar('[');
				for (const FVal& V : A->Items) { Item(); if (!Write(V, Step, Next, Out)) Out += TEXT("null"); }
				if (!bFirst && !Step.IsEmpty()) Out += Line;
				Out.AppendChar(']');
				return true;
			}
			if (Value.Func()) return false;
			Out.AppendChar('{');
			if (const FObj* O = Value.Obj())
			{
				TArray<int32> Order;
				O->Order(Order);
				for (const int32 At : Order)
				{
					const FVal& V = O->Slots[At].Value;
					if (IsUndef(V) || V.Func()) continue;
					Item();
					Quote(O->Slots[At].Key->View(), Out);
					Out += Step.IsEmpty() ? TEXT(":") : TEXT(": ");
					Write(V, Step, Next, Out);
				}
			}
			if (!bFirst && !Step.IsEmpty()) Out += Line;
			Out.AppendChar('}');
			return true;
		}
	}

	FVal JsonParse(const FVal& Source)
	{
		const FVal In = ToText(Source);
		FJsonReader Reader{*In.Str()};
		const FVal Out = Reader.Value(0);
		Reader.Space();
		if (Reader.At < In.Str()->Len) Reader.Fail(TEXT("Unexpected non-whitespace character after JSON data"));
		return Out;
	}

	FVal JsonText(const FVal& Value, const FVal& Replacer, const FVal& Space)
	{
		const FString Step = Space.IsNumber() ? FString::ChrN(FMath::Clamp(I32(Space.Number), 0, 10), ' ') : Space.IsText() ? ToFString(Space) : FString();
		FString Out;
		return Write(Value, Step, TEXT("\n"), Out) ? Text(Out) : FVal();
	}
}
