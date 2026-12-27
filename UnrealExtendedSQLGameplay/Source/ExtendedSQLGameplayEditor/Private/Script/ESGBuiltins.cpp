// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGScript.h"

#include "Internationalization/Text.h"
#include <charconv>
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace ESG::Page
{
	enum class EMethod : uint16
	{
		None, Map, Filter, Push, Includes, Slice, Join, Sort, Splice, Find, Some, At, ForEach, FlatMap, IndexOf, FindIndex, Every, Reverse, Unshift, Shift, Pop, Reduce, Concat, Fill,
		Flat, Entries, Keys, Values, LastIndexOf, Split, StartsWith, EndsWith, ToLowerCase, ToUpperCase, Trim, Replace, ReplaceAll, PadStart, PadEnd, CharCodeAt, Match, MatchAll,
		Repeat, LocaleCompare, Normalize, Substring, CharAt, Has, Get, Set, Add, Delete, Clear, Test, Exec, ToFixed, ToLocaleString, ToString, Call, Apply, Subarray
	};

	static const TCHAR* const MethodNames[] = {
		TEXT(""), TEXT("map"), TEXT("filter"), TEXT("push"), TEXT("includes"), TEXT("slice"), TEXT("join"), TEXT("sort"), TEXT("splice"), TEXT("find"), TEXT("some"), TEXT("at"), TEXT("forEach"),
		TEXT("flatMap"), TEXT("indexOf"), TEXT("findIndex"), TEXT("every"), TEXT("reverse"), TEXT("unshift"), TEXT("shift"), TEXT("pop"), TEXT("reduce"), TEXT("concat"), TEXT("fill"), TEXT("flat"),
		TEXT("entries"), TEXT("keys"), TEXT("values"), TEXT("lastIndexOf"), TEXT("split"), TEXT("startsWith"), TEXT("endsWith"), TEXT("toLowerCase"), TEXT("toUpperCase"), TEXT("trim"), TEXT("replace"),
		TEXT("replaceAll"), TEXT("padStart"), TEXT("padEnd"), TEXT("charCodeAt"), TEXT("match"), TEXT("matchAll"), TEXT("repeat"), TEXT("localeCompare"), TEXT("normalize"), TEXT("substring"), TEXT("charAt"),
		TEXT("has"), TEXT("get"), TEXT("set"), TEXT("add"), TEXT("delete"), TEXT("clear"), TEXT("test"), TEXT("exec"), TEXT("toFixed"), TEXT("toLocaleString"), TEXT("toString"), TEXT("call"), TEXT("apply"),
		TEXT("subarray")};
	static_assert(UE_ARRAY_COUNT(MethodNames) == (int32)EMethod::Subarray + 1);

	void InitBuiltins()
	{
		static TArray<TRef<FStr>> Kept;
		if (Kept.Num()) return;
		for (int32 At = 1; At < UE_ARRAY_COUNT(MethodNames); ++At)
		{
			FStr* const Name = FStr::Intern(MethodNames[At]);
			Name->Method = (uint16)At;
			Kept.Add(Name);
		}
	}

	[[noreturn]] static void NoMethod(const FVal& To, const FStr* Method)
	{
		ThrowError(FString::Printf(TEXT("%s is not a function of %s"), *FString(Method->View()), *ToFString(TypeOf(To))), TEXT("TypeError"));
	}

	static int32 Clip(const FVal& Value, int32 Len, int32 Default)
	{
		if (IsUndef(Value)) return Default;
		const double N = Num(Value);
		if (N != N) return 0;
		const double Whole = FMath::TruncToDouble(N);
		return (int32)(Whole < 0 ? FMath::Max(0., Len + Whole) : FMath::Min((double)Len, Whole));
	}

	// ---- numbers ----
	/** As many digits after the point as asked. A tie goes up, as in JavaScript. */
	static FString Fixed(double Number, int32 Digits)
	{
		if (Number != Number) return TEXT("NaN");
		if (FMath::Abs(Number) >= 1e21) return NumberText(Number);
		ANSICHAR Buffer[512];
		const std::to_chars_result Done = std::to_chars(Buffer, Buffer + UE_ARRAY_COUNT(Buffer), FMath::Abs(Number), std::chars_format::fixed, Digits + 60);
		TArray<ANSICHAR> Text(Buffer, UE_PTRDIFF_TO_INT32(Done.ptr - Buffer));
		const bool bUp = Text[Text.Num() - 60] >= '5';
		Text.SetNum(Text.Num() - 60);
		if (bUp)
		{
			int32 At = Text.Num() - 1;
			for (; At >= 0; --At)
			{
				if (Text[At] == '.') continue;
				if (Text[At] != '9') { ++Text[At]; break; }
				Text[At] = '0';
			}
			if (At < 0) Text.Insert('1', 0);
		}
		if (Digits == 0 && Text.Last() == '.') Text.Pop();
		FString Out = FString::ConstructFromPtrSize(Text.GetData(), Text.Num());
		const bool bZero = !Out.FindLastCharByPredicate([](TCHAR C) { return C != '0' && C != '.'; }) && (Out[0] == '0' || Out[0] == '.');
		return Number < 0 && !bZero ? TEXT("-") + Out : Out;
	}

	static FString Grouped(double Number, int32 MostDigits)
	{
		if (!FMath::IsFinite(Number)) return Number > 0 ? TEXT("∞") : Number < 0 ? TEXT("-∞") : TEXT("NaN");
		// The shortest digits that mean this number are what counts, not the ones behind them.
		ANSICHAR Buffer[40];
		const std::to_chars_result Done = std::to_chars(Buffer, Buffer + UE_ARRAY_COUNT(Buffer) - 1, FMath::Abs(Number), std::chars_format::scientific);
		*Done.ptr = 0;
		FString Digits;
		int32 Point = 1;
		for (const ANSICHAR* C = Buffer; *C; ++C)
		{
			if (*C == 'e') { Point = FCStringAnsi::Atoi(C + 1) + 1; break; }
			if (*C != '.') Digits.AppendChar((TCHAR)*C);
		}
		if (Point <= 0) { Digits = FString::ChrN(1 - Point, '0') + Digits; Point = 1; }
		if (Digits.Len() < Point) Digits += FString::ChrN(Point - Digits.Len(), '0');
		if (Digits.Len() > Point + MostDigits)
		{
			const bool bUp = Digits[Point + MostDigits] >= '5';
			Digits.LeftInline(Point + MostDigits);
			int32 At = Digits.Len() - 1;
			for (; bUp && At >= 0; --At) { if (Digits[At] != '9') { ++Digits[At]; break; } Digits[At] = '0'; }
			if (bUp && At < 0) { Digits.InsertAt(0, '1'); ++Point; }
		}
		FString Out = Digits.Left(Point), After = Digits.Mid(Point);
		while (After.EndsWith(TEXT("0"))) After.LeftChopInline(1);
		if (!After.IsEmpty()) After.InsertAt(0, '.');
		for (int32 At = Out.Len() - 3; At > 0; At -= 3) Out.InsertAt(At, ',');
		return (FMath::IsNegativeOrNegativeZero(Number) ? TEXT("-") : TEXT("")) + Out + After;
	}

	static FVal SendNumber(double Number, const FVal& To, FStr* Method, const FCall& C)
	{
		switch ((EMethod)Method->Method)
		{
		case EMethod::ToFixed: return Text(Fixed(Number, I32(Num(C[0]))));
		case EMethod::ToLocaleString:
		{
			static FStr* const Most = FStr::Intern(TEXT("maximumFractionDigits"));
			const FVal Digits = C[1].Obj() ? Get(C[1], Most) : FVal();
			return Text(Grouped(Number, IsNil(Digits) ? 3 : I32(Num(Digits))));
		}
		case EMethod::ToString:
		{
			const int32 Base = IsNil(C[0]) ? 10 : I32(Num(C[0]));
			if (Base == 10) return Text(NumberText(Number));
			FString Out;
			for (uint64 Left = (uint64)FMath::Abs(Number); Left || Out.IsEmpty(); Left /= Base) Out.InsertAt(0, TEXT("0123456789abcdefghijklmnopqrstuvwxyz")[Left % Base]);
			return Text(Number < 0 ? TEXT("-") + Out : Out);
		}
		default: NoMethod(To, Method);
		}
	}

	// ---- text ----
	/** As indexOf has it: a text without letters is found at once. */
	static int32 Seek(FStringView In, const FString& Find, int32 From)
	{
		From = FMath::Clamp(From, 0, In.Len());
		return Find.IsEmpty() ? From : From + Find.Len() > In.Len() ? INDEX_NONE : In.Find(Find, From, ESearchCase::CaseSensitive);
	}

	static FVal Replace(const FStr& S, const FVal& Pattern, const FVal& With, bool bAll)
	{
		FString Out;
		const auto Write = [&](const TArray<int32>& M)
		{
			if (With.Func())
			{
				TArray<FVal> Args;
				for (int32 G = 0; G < M.Num(); G += 2) Args.Add(M[G] < 0 ? FVal() : Text(FStringView(S.Text + M[G], M[G + 1] - M[G])));
				Args.Add(FVal(M[0]));
				Args.Add(FVal(const_cast<FStr*>(&S)));
				Out += ToFString(Call(With, Args));
				return;
			}
			const FString Pieces = ToFString(With);
			for (int32 At = 0; At < Pieces.Len(); ++At)
			{
				const TCHAR Next = At + 1 < Pieces.Len() ? Pieces[At + 1] : 0;
				if (Pieces[At] == '$' && (Next == '$' || Next == '&' || Next >= '0' && Next <= '9' && (Next - '0') * 2 < M.Num() && Next != '0'))
				{
					const int32 G = Next == '&' ? 0 : (Next - '0') * 2;
					if (Next == '$') Out.AppendChar('$');
					else if (M[G] >= 0) Out.Append(S.Text + M[G], M[G + 1] - M[G]);
					++At;
				}
				else Out.AppendChar(Pieces[At]);
			}
		};
		int32 At = 0;
		if (Pattern.Is(EKind::Regex))
		{
			const FRegex& R = *Pattern.As<FRegex>();
			TArray<int32> M;
			for (int32 From = 0; From <= S.Len && R.Match(S.View(), From, M);)
			{
				Out.Append(S.Text + At, M[0] - At);
				Write(M);
				At = M[1];
				From = M[1] == M[0] ? M[1] + 1 : M[1];
				if (!R.bGlobal) break;
			}
		}
		else
		{
			const FString Find = ToFString(Pattern);
			for (int32 From = 0; From <= S.Len;)
			{
				const int32 Found = Seek(S.View(), Find, From);
				if (Found < 0) break;
				Out.Append(S.Text + At, Found - At);
				Write({Found, Found + Find.Len()});
				At = Found + Find.Len();
				From = Find.IsEmpty() ? Found + 1 : At;
				if (!bAll) break;
			}
		}
		Out.Append(S.Text + At, S.Len - At);
		return Text(Out);
	}

	static FVal Split(const FStr& S, const FVal& By)
	{
		TArray<FVal> Out;
		if (IsUndef(By)) return Arr({FVal(const_cast<FStr*>(&S))});
		if (By.Is(EKind::Regex))
		{
			const FRegex& R = *By.As<FRegex>();
			TArray<int32> M;
			int32 At = 0;
			for (int32 From = 0; From < S.Len && R.Match(S.View(), From, M);)
			{
				if (M[1] == M[0]) { From = M[0] + 1; if (M[0] == At || M[0] >= S.Len) continue; }
				Out.Add(Text(FStringView(S.Text + At, M[0] - At)));
				for (int32 G = 2; G < M.Num(); G += 2) Out.Add(M[G] < 0 ? FVal() : Text(FStringView(S.Text + M[G], M[G + 1] - M[G])));
				At = M[1];
				From = FMath::Max(From, M[1]);
			}
			Out.Add(Text(FStringView(S.Text + At, S.Len - At)));
			return ArrOf(MoveTemp(Out));
		}
		const FString Sep = ToFString(By);
		if (Sep.IsEmpty())
		{
			for (int32 At = 0; At < S.Len; ++At) Out.Add(Text(FStringView(S.Text + At, 1)));
			return ArrOf(MoveTemp(Out));
		}
		int32 At = 0;
		for (int32 Found; (Found = Seek(S.View(), Sep, At)) >= 0; At = Found + Sep.Len()) Out.Add(Text(FStringView(S.Text + At, Found - At)));
		Out.Add(Text(FStringView(S.Text + At, S.Len - At)));
		return ArrOf(MoveTemp(Out));
	}

	/** Small or large letters, whatever language the editor speaks. */
	static FVal Cased(const FVal& Of, bool bLarge)
	{
		const FStringView View = Of.Str()->View();
		bool bPlain = true, bSame = true;
		for (const TCHAR C : View)
		{
			bPlain &= C < 128;
			bSame &= bLarge ? C < 'a' || C > 'z' : C < 'A' || C > 'Z';
		}
		if (bPlain) return bSame ? Of : Text(bLarge ? FString(View).ToUpper() : FString(View).ToLower());
#if PLATFORM_WINDOWS
		FString Out = FString(View).Replace(bLarge ? TEXT("\u00df") : TEXT("\u0130"), bLarge ? TEXT("SS") : TEXT("i\u0307"), ESearchCase::CaseSensitive);
		if (bLarge) Out.ReplaceInline(TEXT("\u0131"), TEXT("I"), ESearchCase::CaseSensitive);
		::LCMapStringEx(LOCALE_NAME_INVARIANT, bLarge ? LCMAP_UPPERCASE : LCMAP_LOWERCASE, *Out, Out.Len(), Out.GetCharArray().GetData(), Out.Len(), nullptr, nullptr, 0);
		return Text(Out);
#else
		return Text(bLarge ? FText::FromString(FString(View)).ToUpper().ToString() : FText::FromString(FString(View)).ToLower().ToString());
#endif
	}

	static FString Decomposed(const FStr& S)
	{
#if PLATFORM_WINDOWS
		const int32 Size = ::NormalizeString(NormalizationD, S.Text, S.Len, nullptr, 0);
		if (Size > 0)
		{
			TArray<TCHAR> Buffer;
			Buffer.SetNumZeroed(Size + 1);
			const int32 Len = ::NormalizeString(NormalizationD, S.Text, S.Len, Buffer.GetData(), Size);
			if (Len > 0) return FString::ConstructFromPtrSize(Buffer.GetData(), Len);
		}
#endif
		return FString(S.View());
	}

	static FVal Pad(const FStr& S, const FCall& C, bool bStart)
	{
		const int32 Want = I32(Num(C[0]));
		const FString With = IsUndef(C[1]) ? FString(TEXT(" ")) : ToFString(C[1]);
		FString Fill;
		while (S.Len + Fill.Len() < Want && With.Len()) Fill += With;
		Fill.LeftInline(FMath::Max(0, Want - S.Len));
		return Text(bStart ? Fill + FString(S.View()) : FString(S.View()) + Fill);
	}

	static FVal SendText(const FVal& To, FStr* Method, const FCall& C)
	{
		const FStr& S = *To.Str();
		const FStringView View = S.View();
		switch ((EMethod)Method->Method)
		{
		case EMethod::Includes: return FVal(Seek(View, ToFString(C[0]), Clip(C[1], S.Len, 0)) >= 0);
		case EMethod::IndexOf: return FVal(Seek(View, ToFString(C[0]), Clip(C[1], S.Len, 0)));
		case EMethod::LastIndexOf:
		{
			const FString Find = ToFString(C[0]);
			for (int32 At = S.Len - Find.Len(); At >= 0; --At) if (FMemory::Memcmp(S.Text + At, *Find, Find.Len() * sizeof(TCHAR)) == 0) return FVal(At);
			return FVal(-1);
		}
		case EMethod::StartsWith: { const FString Find = ToFString(C[0]); const int32 At = Clip(C[1], S.Len, 0); return FVal(At + Find.Len() <= S.Len && FMemory::Memcmp(S.Text + At, *Find, Find.Len() * sizeof(TCHAR)) == 0); }
		case EMethod::EndsWith: { const FString Find = ToFString(C[0]); return FVal(Find.Len() <= S.Len && FMemory::Memcmp(S.Text + S.Len - Find.Len(), *Find, Find.Len() * sizeof(TCHAR)) == 0); }
		case EMethod::Slice: { const int32 From = Clip(C[0], S.Len, 0), End = Clip(C[1], S.Len, S.Len); return From == 0 && End == S.Len ? To : Text(From < End ? FStringView(S.Text + From, End - From) : FStringView()); }
		case EMethod::Substring:
		{
			const double A = Num(C[0]), B = IsUndef(C[1]) ? S.Len : Num(C[1]);
			const int32 From = (int32)FMath::Clamp(A == A ? A : 0, 0., (double)S.Len), End = (int32)FMath::Clamp(B == B ? B : 0, 0., (double)S.Len);
			return Text(FStringView(S.Text + FMath::Min(From, End), FMath::Abs(End - From)));
		}
		case EMethod::At:
		case EMethod::CharAt: { int32 At = I32(Num(C[0])); if (At < 0 && (EMethod)Method->Method == EMethod::At) At += S.Len; return At >= 0 && At < S.Len ? Text(FStringView(S.Text + At, 1)) : (EMethod)Method->Method == EMethod::At ? FVal() : Text(FStringView()); }
		case EMethod::CharCodeAt: { const int32 At = IsUndef(C[0]) ? 0 : I32(Num(C[0])); return FVal(At >= 0 && At < S.Len ? (double)(uint32)S.Text[At] : NotANumber); }
		case EMethod::ToLowerCase: return Cased(To, false);
		case EMethod::ToUpperCase: return Cased(To, true);
		case EMethod::Trim: return Text(View.TrimStartAndEnd());
		case EMethod::Split: return Split(S, C[0]);
		case EMethod::Replace: return Replace(S, C[0], C[1], false);
		case EMethod::ReplaceAll: return Replace(S, C[0], C[1], true);
		case EMethod::PadStart: return Pad(S, C, true);
		case EMethod::PadEnd: return Pad(S, C, false);
		case EMethod::Repeat: { FString Out; for (int32 Left = I32(Num(C[0])); Left > 0; --Left) Out += View; return Text(Out); }
		case EMethod::LocaleCompare: return FVal(FText::FromString(FString(View)).CompareTo(FText::FromString(ToFString(C[0]))));
		case EMethod::Normalize: return Text(Decomposed(S));
		case EMethod::Match:
		case EMethod::MatchAll:
		{
			if (!C[0].Is(EKind::Regex)) NoMethod(To, Method);
			FRegex& R = *C[0].As<FRegex>();
			if ((EMethod)Method->Method == EMethod::Match && !R.bGlobal) return RegexSend(R, FStr::Intern(TEXT("exec")), FCall{&To, 1, nullptr, nullptr});
			TArray<FVal> Out;
			TArray<int32> M;
			for (int32 From = 0; From <= S.Len && R.Match(View, From, M); From = M[1] == M[0] ? M[1] + 1 : M[1])
			{
				if ((EMethod)Method->Method == EMethod::Match) { Out.Add(Text(FStringView(S.Text + M[0], M[1] - M[0]))); continue; }
				TArray<FVal> Groups;
				for (int32 G = 0; G < M.Num(); G += 2) Groups.Add(M[G] < 0 ? FVal() : Text(FStringView(S.Text + M[G], M[G + 1] - M[G])));
				Out.Add(ArrOf(MoveTemp(Groups)));
				Out.Last().Arr()->Index = M[0];
			}
			return (EMethod)Method->Method == EMethod::Match && !Out.Num() ? Null : ArrOf(MoveTemp(Out));
		}
		case EMethod::Concat: { FString Out(View); for (int32 At = 0; At < C.Num; ++At) Out += ToFString(C[At]); return Text(Out); }
		case EMethod::ToString: return To;
		default: NoMethod(To, Method);
		}
	}

	// ---- lists ----
	static void Merge(TArray<FVal>& Items, TArray<FVal>& Spare, int32 From, int32 End, const FVal& By)
	{
		if (End - From < 2) return;
		const int32 Mid = (From + End) / 2;
		Merge(Items, Spare, From, Mid, By);
		Merge(Items, Spare, Mid, End, By);
		for (int32 At = From; At < End; ++At) Spare[At] = Items[At];
		for (int32 At = From, A = From, B = Mid; At < End; ++At)
		{
			bool bSecond = A >= Mid;
			if (!bSecond && B < End)
			{
				const FVal& X = Spare[A];
				const FVal& Y = Spare[B];
				bSecond = IsUndef(X) ? !IsUndef(Y) : IsUndef(Y) ? false : By.Func() ? Num(Call(By, {X, Y})) > 0 : Compare(ToText(X), ToText(Y)) > 0;
			}
			Items[At] = bSecond ? Spare[B++] : Spare[A++];
		}
	}

	static void Flatten(const FVal& From, int32 Depth, TArray<FVal>& Out)
	{
		for (const FVal& Item : From.Arr()->Items) if (Item.Arr() && Depth > 0) Flatten(Item, Depth - 1, Out); else Out.Add(Item);
	}

	static FVal SendList(const FVal& To, FStr* Method, const FCall& C)
	{
		FArr* const A = To.Arr();
		TArray<FVal>& Items = A->Items;
		const FVal& F = C[0];
		const int32 Num0 = Items.Num();
		const auto Ask = [&](int32 At) { return Call(F, {Items.IsValidIndex(At) ? Items[At] : FVal(), FVal(At), To}); };
		switch ((EMethod)Method->Method)
		{
		case EMethod::Map: { TArray<FVal> Out; Out.Reserve(Num0); for (int32 At = 0; At < Num0; ++At) Out.Add(Ask(At)); return ArrOf(MoveTemp(Out)); }
		case EMethod::Filter: { TArray<FVal> Out; for (int32 At = 0; At < Num0 && At < Items.Num(); ++At) { const FVal Item = Items[At]; if (Truthy(Call(F, {Item, FVal(At), To}))) Out.Add(Item); } return ArrOf(MoveTemp(Out)); }
		case EMethod::ForEach: for (int32 At = 0; At < Num0 && At < Items.Num(); ++At) Ask(At); return FVal();
		case EMethod::Find: for (int32 At = 0; At < Num0; ++At) { const FVal Item = Items.IsValidIndex(At) ? Items[At] : FVal(); if (Truthy(Call(F, {Item, FVal(At), To}))) return Item; } return FVal();
		case EMethod::FindIndex: for (int32 At = 0; At < Num0; ++At) if (Truthy(Ask(At))) return FVal(At); return FVal(-1);
		case EMethod::Some: for (int32 At = 0; At < Num0 && At < Items.Num(); ++At) if (Truthy(Ask(At))) return FVal(true); return FVal(false);
		case EMethod::Every: for (int32 At = 0; At < Num0 && At < Items.Num(); ++At) if (!Truthy(Ask(At))) return FVal(false); return FVal(true);
		case EMethod::FlatMap: { TArray<FVal> Out; for (int32 At = 0; At < Num0; ++At) { const FVal Made = Ask(At); if (Made.Arr()) Out.Append(Made.Arr()->Items); else Out.Add(Made); } return ArrOf(MoveTemp(Out)); }
		case EMethod::Reduce:
		{
			int32 At = 0;
			FVal Sum = C.Num > 1 ? C[1] : Num0 ? Items[At++] : FVal();
			if (C.Num < 2 && !Num0) ThrowError(TEXT("Reduce of empty array with no initial value"), TEXT("TypeError"));
			for (; At < Num0; ++At) Sum = Call(F, {Sum, Items[At], FVal(At), To});
			return Sum;
		}
		case EMethod::Push: for (int32 At = 0; At < C.Num; ++At) Items.Add(C[At]); return FVal(Items.Num());
		case EMethod::Pop: return Items.Num() ? Items.Pop(EAllowShrinking::No) : FVal();
		case EMethod::Shift: { if (!Items.Num()) return FVal(); const FVal First = Items[0]; Items.RemoveAt(0); return First; }
		case EMethod::Unshift: Items.Insert(C.Args, C.Num, 0); return FVal(Items.Num());
		case EMethod::Includes: for (const FVal& Item : Items) if (Same(Item, F) || IsNaN(Item) && IsNaN(F)) return FVal(true); return FVal(false);
		case EMethod::IndexOf: for (int32 At = Clip(C[1], Num0, 0); At < Num0; ++At) if (Same(Items[At], F)) return FVal(At); return FVal(-1);
		case EMethod::LastIndexOf: for (int32 At = Num0 - 1; At >= 0; --At) if (Same(Items[At], F)) return FVal(At); return FVal(-1);
		case EMethod::Slice: { const int32 From = Clip(C[0], Num0, 0), End = Clip(C[1], Num0, Num0); return ArrOf(From < End ? TArray<FVal>(Items.GetData() + From, End - From) : TArray<FVal>()); }
		case EMethod::Splice:
		{
			const int32 From = Clip(C[0], Num0, 0), Count = C.Num < 2 ? Num0 - From : FMath::Clamp((int32)FMath::Clamp(Num(C[1]), 0., 2e9), 0, Num0 - From);
			TArray<FVal> Out(Items.GetData() + From, Count);
			Items.RemoveAt(From, Count);
			if (C.Num > 2) Items.Insert(C.Args + 2, C.Num - 2, From);
			return ArrOf(MoveTemp(Out));
		}
		case EMethod::Join:
		{
			const FVal By = IsUndef(F) ? Text(TEXT(",")) : ToText(F);
			FString Out;
			for (int32 At = 0; At < Num0; ++At) { if (At) Out += By.Str()->View(); if (Items[At].IsText()) Out += Items[At].Str()->View(); else if (!IsNil(Items[At])) Out += ToFString(Items[At]); }
			return Text(Out);
		}
		case EMethod::Sort: { TArray<FVal> Sorted = Items, Spare = Items; Merge(Sorted, Spare, 0, Sorted.Num(), F); Items = MoveTemp(Sorted); return To; }
		case EMethod::Reverse: Algo::Reverse(Items); return To;
		case EMethod::At: { int32 At = I32(Num(F)); if (At < 0) At += Num0; return Items.IsValidIndex(At) ? Items[At] : FVal(); }
		case EMethod::Concat: { TArray<FVal> Out = Items; for (int32 At = 0; At < C.Num; ++At) if (C[At].Arr()) Out.Append(C[At].Arr()->Items); else Out.Add(C[At]); return ArrOf(MoveTemp(Out)); }
		case EMethod::Fill: for (FVal& Item : Items) Item = F; return To;
		case EMethod::Flat: { TArray<FVal> Out; Flatten(To, IsUndef(F) ? 1 : I32(FMath::Min(Num(F), 1000.)), Out); return ArrOf(MoveTemp(Out)); }
		case EMethod::Entries: { TArray<FVal> Out; for (int32 At = 0; At < Num0; ++At) Out.Add(Arr({FVal(At), Items[At]})); return ArrOf(MoveTemp(Out)); }
		case EMethod::Keys: { TArray<FVal> Out; for (int32 At = 0; At < Num0; ++At) Out.Add(FVal(At)); return ArrOf(MoveTemp(Out)); }
		case EMethod::Values: return ArrOf(Items);
		case EMethod::ToString: return ToText(To);
		default: NoMethod(To, Method);
		}
	}

	// ---- maps, sets, bytes, functions ----
	static FVal SendMap(const FVal& To, FStr* Method, const FCall& C)
	{
		FMap& M = *To.As<FMap>();
		const bool bSet = M.Kind == EKind::Set;
		switch ((EMethod)Method->Method)
		{
		case EMethod::Has: return FVal(M.Find(C[0]) >= 0);
		case EMethod::Get: { const int32 At = M.Find(C[0]); return At >= 0 ? M.Entries[At].Value : FVal(); }
		case EMethod::Set: M.Set(C[0], C[1]); return To;
		case EMethod::Add: M.Set(C[0], FVal()); return To;
		case EMethod::Delete: return FVal(M.Remove(C[0]));
		case EMethod::Clear: M.Clear(); return FVal();
		case EMethod::ForEach: for (FIter It(To); It.Next();) bSet ? Call(C[0], {It.Value, It.Value, To}) : Call(C[0], {ItemAt(It.Value, 1), ItemAt(It.Value, 0), To}); return FVal();
		case EMethod::Entries: return AsList(To);
		case EMethod::Keys:
		case EMethod::Values:
		{
			TArray<FVal> Out;
			for (const FMap::FEntry& E : M.Entries) if (E.bLive) Out.Add(bSet || (EMethod)Method->Method == EMethod::Keys ? E.Key : E.Value);
			return ArrOf(MoveTemp(Out));
		}
		default: NoMethod(To, Method);
		}
	}

	static FVal SendWeak(const FVal& To, FStr* Method, const FCall& C)
	{
		FWeakMap& M = *To.As<FWeakMap>();
		const FHeap* const Key = C[0].IsBox() ? C[0].Heap : nullptr;
		switch ((EMethod)Method->Method)
		{
		case EMethod::Has: return FVal(Key && M.Entries.Contains(Key));
		case EMethod::Get: { const FVal* Found = Key ? M.Entries.Find(Key) : nullptr; return Found ? *Found : FVal(); }
		case EMethod::Set:
		case EMethod::Add:
			if (!Key) ThrowError(TEXT("Invalid value used as weak map key"), TEXT("TypeError"));
			M.Entries.Add(Key, C[1]);
			C[0].Heap->bWeak = true;
			return To;
		case EMethod::Delete: { FVal Kept; return FVal(Key && M.Entries.RemoveAndCopyValue(Key, Kept)); }
		default: NoMethod(To, Method);
		}
	}

	static FVal SendBytes(const FVal& To, FStr* Method, const FCall& C)
	{
		const TArray<uint8>& D = To.As<FBytes>()->Data;
		switch ((EMethod)Method->Method)
		{
		case EMethod::Slice:
		case EMethod::Subarray:
		{
			const int32 From = Clip(C[0], D.Num(), 0), End = Clip(C[1], D.Num(), D.Num());
			return FVal(new FBytes(From < End ? TArray<uint8>(D.GetData() + From, End - From) : TArray<uint8>()));
		}
		default: NoMethod(To, Method);
		}
	}

	bool CanBuiltin(const FVal& To, FStr* Method)
	{
		const EMethod M = (EMethod)Method->Method;
		if (M == EMethod::None || To.Type == EType::Bool) return false;
		if (To.IsNumber()) return M >= EMethod::ToFixed && M <= EMethod::ToString;
		if (To.IsText()) return M == EMethod::Includes || M == EMethod::Slice || M == EMethod::At || M == EMethod::IndexOf || M == EMethod::LastIndexOf || M >= EMethod::Split && M <= EMethod::CharAt;
		if (To.Arr()) return M >= EMethod::Map && M <= EMethod::LastIndexOf;
		if (To.Func()) return M == EMethod::Call || M == EMethod::Apply;
		if (To.Is(EKind::Regex)) return M == EMethod::Test || M == EMethod::Exec;
		return M >= EMethod::Has && M <= EMethod::Clear || M == EMethod::ForEach;
	}

	FVal SendBuiltin(const FVal& To, FStr* Method, const FCall& C)
	{
		if (To.IsText()) return SendText(To, Method, C);
		if (To.IsNumber()) return SendNumber(To.Number, To, Method, C);
		if (To.Type != EType::Object) NoMethod(To, Method);
		const TRef<FBox> Keep(To.Box());
		switch (To.Box()->Kind)
		{
		case EKind::Array: return SendList(To, Method, C);
		case EKind::Map:
		case EKind::Set: return SendMap(To, Method, C);
		case EKind::WeakMap: return SendWeak(To, Method, C);
		case EKind::Regex: return RegexSend(*To.As<FRegex>(), Method, C);
		case EKind::Bytes: return SendBytes(To, Method, C);
		case EKind::Function:
			if ((EMethod)Method->Method == EMethod::Call) return Call(To, C.Args + 1, FMath::Max(0, C.Num - 1));
			if ((EMethod)Method->Method == EMethod::Apply) return C[1].Arr() ? Call(To, C[1].Arr()->Items) : Call(To, {});
			if (const FObj* Props = To.Func()->Props) if (const FVal* F = Props->Peek(Method); F && F->Func()) { const FVal Kept = *F; return Call(Kept, C.Args, C.Num); }
			NoMethod(To, Method);
		default: NoMethod(To, Method);
		}
	}

	FVal FunctionOf(FStr* Space, FStr* Name)
	{
		if (SameText(Space->View(), TEXT("JSON")) && SameText(Name->View(), TEXT("stringify"))) return Native([](const FCall& C) { return JsonText(C[0], C[1], C[2]); });
		ThrowError(FString::Printf(TEXT("%s.%s is not a function"), *FString(Space->View()), *FString(Name->View())));
	}
}
