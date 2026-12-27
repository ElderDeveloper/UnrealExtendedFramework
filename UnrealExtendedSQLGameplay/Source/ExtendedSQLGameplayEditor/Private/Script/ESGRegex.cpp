// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGScript.h"

/** A small backtracking matcher with the rules of JavaScript, which differ from ICU at $ and at line ends. */
namespace ESG::Page
{
	struct FPattern
	{
		enum class EOp : uint8 { Char, Any, Set, Begin, End, Word, NotWord, Group, Ahead, NotAhead, Repeat, Choice, Back };
		struct FRange { TCHAR From, To; };
		struct FNode
		{
			EOp Op = EOp::Char;
			TCHAR Char = 0;
			bool bNot = false, bLazy = false;
			int32 Group = -1, Least = 0, Most = 0;
			TArray<FRange> Ranges;
			/** One list for each way of a choice. A group and a repeat have one. */
			TArray<TArray<int32>> Ways;
		};
		TArray<FNode> Nodes;
		TArray<int32> Root;
		int32 Groups = 1;
		bool bIgnoreCase = false, bLines = false;
	};

	namespace
	{
		using EOp = FPattern::EOp;

		bool IsLineEnd(TCHAR C) { return C == '\n' || C == '\r' || C == 0x2028 || C == 0x2029; }
		bool IsWord(TCHAR C) { return C >= 'a' && C <= 'z' || C >= 'A' && C <= 'Z' || C >= '0' && C <= '9' || C == '_'; }

		struct FReader
		{
			FStringView In;
			FPattern& Out;
			int32 At = 0;

			bool More() const { return At < In.Len(); }
			[[noreturn]] void Fail() const { ThrowError(TEXT("Unknown regular expression /") + FString(In) + TEXT("/"), TEXT("SyntaxError")); }

			TArray<TArray<int32>> Choice()
			{
				TArray<TArray<int32>> Ways;
				Ways.AddDefaulted();
				while (More() && In[At] != ')')
				{
					if (In[At] == '|') { ++At; Ways.AddDefaulted(); continue; }
					Ways.Last().Add(Quantified());
				}
				return Ways;
			}

			int32 Quantified()
			{
				const int32 Item = Atom();
				if (!More()) return Item;
				int32 Least, Most;
				const TCHAR C = In[At];
				if (C == '*') { Least = 0; Most = MAX_int32; ++At; }
				else if (C == '+') { Least = 1; Most = MAX_int32; ++At; }
				else if (C == '?') { Least = 0; Most = 1; ++At; }
				else if (C == '{' && At + 1 < In.Len() && FChar::IsDigit(In[At + 1]))
				{
					++At;
					Least = Most = Whole();
					if (In[At] == ',') { ++At; Most = FChar::IsDigit(In[At]) ? Whole() : MAX_int32; }
					if (In[At++] != '}') Fail();
				}
				else return Item;
				FPattern::FNode N;
				N.Op = EOp::Repeat;
				N.Least = Least;
				N.Most = Most;
				N.Ways = {{Item}};
				if (More() && In[At] == '?') { N.bLazy = true; ++At; }
				return Out.Nodes.Add(MoveTemp(N));
			}

			int32 Whole()
			{
				int32 N = 0;
				while (More() && FChar::IsDigit(In[At])) N = N * 10 + (In[At++] - '0');
				return N;
			}

			/** \d, \w, \s and their opposites. */
			static bool Class(TCHAR C, TArray<FPattern::FRange>& Ranges, bool& bNot)
			{
				bNot = C == 'D' || C == 'W' || C == 'S';
				switch (C)
				{
				case 'd': case 'D': Ranges.Add({'0', '9'}); return true;
				case 'w': case 'W': Ranges.Append({{'0', '9'}, {'A', 'Z'}, {'_', '_'}, {'a', 'z'}}); return true;
				case 's': case 'S': Ranges.Append({{9, 13}, {32, 32}, {0xa0, 0xa0}, {0x1680, 0x1680}, {0x2000, 0x200a}, {0x2028, 0x2029}, {0x202f, 0x202f}, {0x205f, 0x205f}, {0x3000, 0x3000}, {0xfeff, 0xfeff}}); return true;
				default: return false;
				}
			}

			TCHAR Escaped()
			{
				const TCHAR C = In[At++];
				switch (C)
				{
				case 'n': return '\n';
				case 'r': return '\r';
				case 't': return '\t';
				case 'f': return '\f';
				case 'v': return '\v';
				case '0': return 0;
				case 'x': At += 2; return (TCHAR)FParse::HexNumber(*FString(In.Mid(At - 2, 2)));
				case 'u': At += 4; return (TCHAR)FParse::HexNumber(*FString(In.Mid(At - 4, 4)));
				default: return C;
				}
			}

			static void Invert(TArray<FPattern::FRange>& Ranges)
			{
				Ranges.Sort([](const FPattern::FRange& A, const FPattern::FRange& B) { return A.From < B.From; });
				TArray<FPattern::FRange> Outside;
				uint32 From = 0;
				for (const FPattern::FRange& R : Ranges) { if (R.From > From) Outside.Add({(TCHAR)From, (TCHAR)(R.From - 1)}); From = FMath::Max(From, (uint32)R.To + 1); }
				if (From <= 0xffff) Outside.Add({(TCHAR)From, (TCHAR)0xffff});
				Ranges = MoveTemp(Outside);
			}

			int32 Atom()
			{
				FPattern::FNode N;
				const TCHAR C = In[At++];
				if (C == '.') N.Op = EOp::Any;
				else if (C == '^') N.Op = EOp::Begin;
				else if (C == '$') N.Op = EOp::End;
				else if (C == '(')
				{
					N.Op = EOp::Group;
					if (In.Mid(At).StartsWith(TEXT("?:"))) At += 2;
					else if (In.Mid(At).StartsWith(TEXT("?="))) { At += 2; N.Op = EOp::Ahead; }
					else if (In.Mid(At).StartsWith(TEXT("?!"))) { At += 2; N.Op = EOp::NotAhead; }
					else if (More() && In[At] == '?') Fail();
					else N.Group = Out.Groups++;
					N.Ways = Choice();
					if (!More() || In[At++] != ')') Fail();
				}
				else if (C == '[')
				{
					N.Op = EOp::Set;
					if (In[At] == '^') { N.bNot = true; ++At; }
					while (More() && In[At] != ']')
					{
						TCHAR From = In[At++];
						if (From == '\\')
						{
							TArray<FPattern::FRange> Ranges;
							bool bNot = false;
							if (Class(In[At], Ranges, bNot)) { ++At; if (bNot) Invert(Ranges); N.Ranges.Append(Ranges); continue; }
							if (In[At] == 'b') { ++At; From = '\b'; } else From = Escaped();
						}
						TCHAR To = From;
						if (At + 1 < In.Len() && In[At] == '-' && In[At + 1] != ']')
						{
							++At;
							To = In[At++];
							if (To == '\\') To = Escaped();
						}
						N.Ranges.Add({From, To});
					}
					++At;
				}
				else if (C == '\\')
				{
					if (In[At] == 'b' || In[At] == 'B') N.Op = In[At++] == 'b' ? EOp::Word : EOp::NotWord;
					else if (In[At] >= '1' && In[At] <= '9') { N.Op = EOp::Back; N.Group = Whole(); }
					else if (Class(In[At], N.Ranges, N.bNot)) { N.Op = EOp::Set; ++At; }
					else N.Char = Escaped();
				}
				else if (C == '*' || C == '+' || C == '?') Fail();
				else N.Char = C;
				return Out.Nodes.Add(MoveTemp(N));
			}
		};

		/** What has to match after the current item. */
		struct FNext
		{
			const TArray<int32>* List;
			int32 At;
			const FNext* Then;
			/** For the end of a turn of a repeat. */
			const FPattern::FNode* Loop = nullptr;
			int32 Turns = 0, From = -1;
			/** For the end of a group. */
			int32 Group = -1;
		};

		struct FMatcher
		{
			const FPattern& P;
			FStringView In;
			TArray<int32>& Groups;
			int32 End = -1;
			int32 Depth = 0;

			TCHAR Fold(TCHAR C) const { return P.bIgnoreCase ? FChar::ToLower(C) : C; }

			bool One(const FPattern::FNode& N, TCHAR C) const
			{
				if (N.Op == EOp::Char) return Fold(C) == Fold(N.Char);
				if (N.Op == EOp::Any) return !IsLineEnd(C);
				bool bIn = false;
				for (const FPattern::FRange& R : N.Ranges)
					if (C >= R.From && C <= R.To || P.bIgnoreCase && (FChar::ToLower(C) >= R.From && FChar::ToLower(C) <= R.To || FChar::ToUpper(C) >= R.From && FChar::ToUpper(C) <= R.To)) { bIn = true; break; }
				return bIn != N.bNot;
			}

			bool Go(const FNext* Next, int32 At)
			{
				while (Next && !Next->Loop && Next->Group < 0 && Next->At >= Next->List->Num()) Next = Next->Then;
				if (!Next) { End = At; return true; }
				if (++Depth > 6000) { --Depth; ThrowError(TEXT("A regular expression went too deep")); }
				const bool bDone = Step(Next, At);
				--Depth;
				return bDone;
			}

			bool Step(const FNext* Next, int32 At)
			{
				if (Next->Group >= 0)
				{
					const int32 WasFrom = Groups[Next->Group * 2], WasTo = Groups[Next->Group * 2 + 1];
					Groups[Next->Group * 2] = Next->From;
					Groups[Next->Group * 2 + 1] = At;
					if (Go(Next->Then, At)) return true;
					Groups[Next->Group * 2] = WasFrom;
					Groups[Next->Group * 2 + 1] = WasTo;
					return false;
				}
				if (Next->Loop) return At == Next->From && Next->Turns > Next->Loop->Least ? false : Loop(*Next->Loop, Next->Turns, At, Next->Then);
				const FPattern::FNode& N = P.Nodes[(*Next->List)[Next->At]];
				const FNext After{Next->List, Next->At + 1, Next->Then};
				switch (N.Op)
				{
				case EOp::Char: case EOp::Any: case EOp::Set: return At < In.Len() && One(N, In[At]) && Go(&After, At + 1);
				case EOp::Begin: return (At == 0 || P.bLines && IsLineEnd(In[At - 1])) && Go(&After, At);
				case EOp::End: return (At == In.Len() || P.bLines && IsLineEnd(In[At])) && Go(&After, At);
				case EOp::Word: case EOp::NotWord:
				{
					const bool bEdge = (At > 0 && IsWord(In[At - 1])) != (At < In.Len() && IsWord(In[At]));
					return bEdge == (N.Op == EOp::Word) && Go(&After, At);
				}
				case EOp::Back:
				{
					const int32 From = Groups[N.Group * 2], Len = From < 0 ? 0 : Groups[N.Group * 2 + 1] - From;
					return At + Len <= In.Len() && In.Mid(From < 0 ? 0 : From, Len) == In.Mid(At, Len) && Go(&After, At + Len);
				}
				case EOp::Ahead: case EOp::NotAhead:
				{
					bool bFound = false;
					const int32 WasEnd = End;
					for (const TArray<int32>& Way : N.Ways) { const FNext Inner{&Way, 0, nullptr}; if (Go(&Inner, At)) { bFound = true; break; } }
					End = WasEnd;
					return bFound == (N.Op == EOp::Ahead) && Go(&After, At);
				}
				case EOp::Group:
				{
					const FNext Close{nullptr, 0, &After, nullptr, 0, At, N.Group};
					for (const TArray<int32>& Way : N.Ways) { const FNext Inner{&Way, 0, N.Group >= 0 ? &Close : &After}; if (Go(&Inner, At)) return true; }
					return false;
				}
				case EOp::Repeat: return Loop(N, 0, At, &After);
				default: return false;
				}
			}

			bool Loop(const FPattern::FNode& N, int32 Turns, int32 At, const FNext* After)
			{
				const FPattern::FNode& Item = P.Nodes[N.Ways[0][0]];
				if (Item.Op == EOp::Char || Item.Op == EOp::Any || Item.Op == EOp::Set)
				{
					// one letter at a time needs no stack
					int32 Num = 0;
					if (!N.bLazy)
					{
						while (Num < N.Most && At + Num < In.Len() && One(Item, In[At + Num])) ++Num;
						for (; Num >= N.Least; --Num) if (Go(After, At + Num)) return true;
						return false;
					}
					for (;; ++Num)
					{
						if (Num >= N.Least && Go(After, At + Num)) return true;
						if (Num >= N.Most || At + Num >= In.Len() || !One(Item, In[At + Num])) return false;
					}
				}
				const FNext Again{nullptr, 0, After, &N, Turns + 1, At};
				const FNext Turn{&N.Ways[0], 0, &Again};
				if (Turns < N.Least) return Go(&Turn, At);
				if (N.bLazy) return Go(After, At) || Turns < N.Most && Go(&Turn, At);
				return Turns < N.Most && Go(&Turn, At) || Go(After, At);
			}
		};
	}

	bool FRegex::Match(FStringView In, int32 From, TArray<int32>& Out) const
	{
		for (int32 At = From; At <= In.Len(); ++At)
		{
			Out.Init(INDEX_NONE, Pattern->Groups * 2);
			FMatcher M{*Pattern, In, Out};
			const FNext Start{&Pattern->Root, 0, nullptr};
			if (M.Go(&Start, At)) { Out[0] = At; Out[1] = M.End; return true; }
		}
		return false;
	}

	FVal MakeRegex(FStringView Source, FStringView Flags)
	{
		static TTextMap<TSharedPtr<FPattern>> Known;
		FRegex* R = new FRegex();
		const FVal Out(R);
		const FString Key = FString(Flags) + TEXT("/") + FString(Source);
		if (const TSharedPtr<FPattern>* Found = Known.Find(Key)) R->Pattern = *Found;
		else
		{
			R->Pattern = MakeShared<FPattern>();
			R->Pattern->bIgnoreCase = Flags.Contains(TEXT("i"));
			R->Pattern->bLines = Flags.Contains(TEXT("m"));
			FReader Reader{Source, *R->Pattern};
			TArray<TArray<int32>> Ways = Reader.Choice();
			if (Reader.More()) Reader.Fail();
			if (Ways.Num() == 1) R->Pattern->Root = MoveTemp(Ways[0]);
			else
			{
				FPattern::FNode N;
				N.Op = EOp::Group;
				N.Ways = MoveTemp(Ways);
				R->Pattern->Root = {R->Pattern->Nodes.Add(MoveTemp(N))};
			}
			Known.Add(Key, R->Pattern);
		}
		R->bGlobal = Flags.Contains(TEXT("g"));
		return Out;
	}

	FVal RegexSend(FRegex& Regex, FStr* Method, const FCall& C)
	{
		const FVal In = ToText(C[0]);
		const FStr& S = *In.Str();
		TArray<int32> M;
		const bool bFound = Regex.LastIndex <= S.Len && Regex.Match(S.View(), Regex.bGlobal ? Regex.LastIndex : 0, M);
		if (Regex.bGlobal) Regex.LastIndex = bFound ? M[1] : 0;
		if (SameText(Method->View(), TEXT("test"))) return FVal(bFound);
		if (!SameText(Method->View(), TEXT("exec"))) ThrowError(FString::Printf(TEXT("%s is not a function of a regular expression"), *FString(Method->View())), TEXT("TypeError"));
		if (!bFound) return Null;
		TArray<FVal> Groups;
		for (int32 G = 0; G < M.Num(); G += 2) Groups.Add(M[G] < 0 ? FVal() : Text(FStringView(S.Text + M[G], M[G + 1] - M[G])));
		const FVal Out = ArrOf(MoveTemp(Groups));
		Out.Arr()->Index = M[0];
		return Out;
	}
}
