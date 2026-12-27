// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGValue.h"

#include "ESGScript.h"
#include "HAL/PlatformTime.h"
#include "Misc/DateTime.h"
#include <charconv>
#include <cmath>

DEFINE_LOG_CATEGORY(LogESGPage);

namespace ESG::Page
{
	const FVal FCall::Nothing;
	const FVal Null = FVal((FBox*)nullptr).Type == EType::Null ? FVal((FBox*)nullptr) : FVal();

	// ---- memory ----
	namespace
	{
		struct FBoxes
		{
			FBox* First = nullptr;
			int32 Num = 0;

			void Add(FBox* Box)
			{
				Box->Before = nullptr;
				Box->After = First;
				if (First) First->Before = Box;
				First = Box;
				++Num;
			}
			void Remove(FBox* Box)
			{
				if (Box->Before) Box->Before->After = Box->After; else First = Box->After;
				if (Box->After) Box->After->Before = Box->Before;
				--Num;
			}
		};
		FBoxes Young, Old;
		int32 OldAfterLast = 0;

		// Mark: bit 1 for the old list, bit 2 while the box is looked at, bit 4 once somebody outside is known to reach it.
		constexpr uint8 IsOld = 1, IsLooked = 2, IsReached = 4;

		struct FAtomTable
		{
			TArray<FStr*> Places;
			int32 Num = 0, Used = 0;
			FStr* const Gone = (FStr*)1;

			static uint32 HashOf(FStringView View)
			{
				uint32 Hash = 2166136261u;
				for (const TCHAR C : View) Hash = (Hash ^ (uint32)C) * 16777619u;
				return Hash ? Hash : 1;
			}
			FStr** Find(FStringView View, uint32 Hash)
			{
				if (!Places.Num()) return nullptr;
				const int32 Mask = Places.Num() - 1;
				for (int32 At = Hash & Mask;; At = (At + 1) & Mask)
				{
					FStr*& S = Places[At];
					if (!S) return nullptr;
					if (S != Gone && S->Hash == Hash && SameText(S->View(), View)) return &S;
				}
			}
			void Add(FStr* S)
			{
				if (Places.Num() < (Used + 1) * 2) Grow();
				const int32 Mask = Places.Num() - 1;
				int32 At = S->Hash & Mask;
				while (Places[At] && Places[At] != Gone) At = (At + 1) & Mask;
				if (!Places[At]) ++Used;
				Places[At] = S;
				++Num;
			}
			void Grow()
			{
				TArray<FStr*> Was = MoveTemp(Places);
				Places.SetNumZeroed(FMath::Max(4096, (int32)FMath::RoundUpToPowerOfTwo(Num * 4)));
				Num = Used = 0;
				for (FStr* S : Was) if (S && S != Gone) Add(S);
			}
			void Remove(FStr* S)
			{
				if (FStr** At = Find(S->View(), S->Hash)) { *At = Gone; --Num; }
			}
		};
		FAtomTable& Atoms()
		{
			static FAtomTable* Table = new FAtomTable();
			return *Table;
		}
		TArray<FWeakMap*>& WeakMaps()
		{
			static TArray<FWeakMap*> Maps;
			return Maps;
		}
	}

	FHeap::~FHeap()
	{
		if (bWeak) FWeakMap::Forget(this);
	}

	FBox::FBox(EKind InKind) : FHeap(InKind)
	{
		Young.Add(this);
	}

	FBox::~FBox()
	{
		(Mark & IsOld ? Old : Young).Remove(this);
	}

	int32 LiveBoxes()
	{
		return Young.Num + Old.Num;
	}

	int32 Collect(bool bAll)
	{
		TArray<FBox*> Looked;
		Looked.Reserve(Young.Num + (bAll ? Old.Num : 0));
		for (FBox* B = Young.First; B; B = B->After) Looked.Add(B);
		if (bAll) for (FBox* B = Old.First; B; B = B->After) Looked.Add(B);
		for (FBox* B : Looked) { B->Seen = B->Refs; B->Mark |= IsLooked; }
		// What is left after taking off the references from inside comes from outside.
		for (const FBox* B : Looked) B->Visit([](FBox* To, void*) { if (To->Mark & IsLooked) --To->Seen; }, nullptr);
		TArray<FBox*> Open;
		for (FBox* B : Looked) if (B->Seen > 0) { B->Mark |= IsReached; Open.Add(B); }
		while (Open.Num())
		{
			const FBox* B = Open.Pop(EAllowShrinking::No);
			B->Visit([](FBox* To, void* Data)
			{
				if ((To->Mark & (IsLooked | IsReached)) == IsLooked) { To->Mark |= IsReached; ((TArray<FBox*>*)Data)->Add(To); }
			}, &Open);
		}
		TArray<TRef<FBox>> Lost;
		for (FBox* B : Looked)
		{
			if (!(B->Mark & IsReached)) Lost.Add(B);
			else if (!(B->Mark & IsOld)) { Young.Remove(B); Old.Add(B); B->Mark |= IsOld; }
			B->Mark &= ~(IsLooked | IsReached);
		}
		for (const TRef<FBox>& B : Lost) B->Drop();
		const int32 Num = Lost.Num();
		Lost.Empty();
		if (bAll) OldAfterLast = Old.Num;
		return Num;
	}

	void CollectIfNeeded()
	{
		if (Old.Num > OldAfterLast * 2 + 60000) Collect(true);
		else if (Young.Num > 30000) Collect(false);
	}

	// ---- text ----
	FStr* FStr::Make(int32 InLen)
	{
		void* Memory = FMemory::Malloc(sizeof(FStr) + InLen * sizeof(TCHAR), alignof(FStr));
		FStr* S = new (Memory) FStr();
		S->Len = InLen;
		S->Text[InLen] = 0;
		return S;
	}

	FStr* FStr::Make(const TCHAR* InText, int32 InLen)
	{
		FStr* S = Make(InLen);
		FMemory::Memcpy(S->Text, InText, InLen * sizeof(TCHAR));
		return S;
	}

	void FStr::Seal()
	{
		if (!Hash) Hash = FAtomTable::HashOf(View());
	}

	FStr* FStr::Intern(FStringView View)
	{
		const uint32 Hash = FAtomTable::HashOf(View);
		if (FStr** Found = Atoms().Find(View, Hash)) return *Found;
		FStr* S = Make(View);
		S->Hash = Hash;
		return S->ToAtom();
	}

	FStr* FStr::ToAtom()
	{
		if (bAtom) return this;
		if (Atom) return Atom;
		Seal();
		if (FStr** Found = Atoms().Find(View(), Hash))
		{
			Atom = *Found;
			Atom->AddRef();
			return Atom;
		}
		bAtom = true;
		if (Len && Len < 10 && (Text[0] != '0' || Len == 1))
		{
			int32 Number = 0, At = 0;
			for (; At < Len && Text[At] >= '0' && Text[At] <= '9'; ++At) Number = Number * 10 + (Text[At] - '0');
			if (At == Len) Place = Number;
		}
		Atoms().Add(this);
		return this;
	}

	void FStr::Free()
	{
		if (bAtom) Atoms().Remove(this);
		if (Atom) Atom->Release();
		this->~FStr();
		FMemory::Free(this);
	}

	FVal Text(FStringView View)
	{
		return FVal(FStr::Make(View));
	}

	// ---- objects ----
	int32 FObj::Find(const FStr* Key) const
	{
		if (!Index.Num())
		{
			for (int32 At = 0; At < Slots.Num(); ++At) if (Slots[At].Key.Get() == Key) return At;
			return INDEX_NONE;
		}
		const int32 Mask = Index.Num() - 1;
		for (int32 At = Key->Hash & Mask;; At = (At + 1) & Mask)
		{
			const int32 Slot = Index[At];
			if (Slot < 0) return INDEX_NONE;
			if (Slots[Slot].Key.Get() == Key) return Slot;
		}
	}

	void FObj::Reindex(int32 Size)
	{
		if (Live < Slots.Num()) Slots.RemoveAll([](const FSlot& S) { return !S.Key; });
		Index.Init(INDEX_NONE, Size);
		for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
		{
			int32 At = Slots[Slot].Key->Hash & (Size - 1);
			while (Index[At] >= 0) At = (At + 1) & (Size - 1);
			Index[At] = Slot;
		}
	}

	void FObj::Set(FStr* Key, FVal Value)
	{
		const int32 Found = Find(Key);
		if (Found >= 0) { Slots[Found].Value = MoveTemp(Value); return; }
		if (Key->Place >= 0) bPlaces = true;
		if (Slots.Num() >= 8 && (Slots.Num() + 1) * 2 > Index.Num()) Reindex((int32)FMath::RoundUpToPowerOfTwo((Live + 1) * 4));
		const int32 Slot = Slots.Add(FSlot{Key, MoveTemp(Value)});
		++Live;
		if (Index.Num())
		{
			int32 At = Key->Hash & (Index.Num() - 1);
			while (Index[At] >= 0) At = (At + 1) & (Index.Num() - 1);
			Index[At] = Slot;
		}
	}

	bool FObj::Remove(const FStr* Key)
	{
		const int32 Slot = Find(Key);
		if (Slot < 0) return false;
		--Live;
		if (!Index.Num()) { Slots.RemoveAt(Slot); return true; }
		Slots[Slot].Key.Reset();
		Slots[Slot].Value = FVal();
		if (Slots.Num() > 32 && Live * 2 < Slots.Num()) Reindex(FMath::Max(16, (int32)FMath::RoundUpToPowerOfTwo((Live + 1) * 4)));
		return true;
	}

	void FObj::Order(TArray<int32>& Out) const
	{
		Out.Reset(Live);
		if (bPlaces)
		{
			for (int32 Slot = 0; Slot < Slots.Num(); ++Slot) if (Slots[Slot].Key && Slots[Slot].Key->Place >= 0) Out.Add(Slot);
			Out.Sort([this](int32 A, int32 B) { return Slots[A].Key->Place < Slots[B].Key->Place; });
		}
		for (int32 Slot = 0; Slot < Slots.Num(); ++Slot) if (Slots[Slot].Key && !(bPlaces && Slots[Slot].Key->Place >= 0)) Out.Add(Slot);
	}

	FEnv* FEnv::Make(FEnv* InUp, int32 InNum)
	{
		void* Memory = FMemory::Malloc(sizeof(FEnv) + FMath::Max(0, InNum - 1) * sizeof(FVal), alignof(FEnv));
		FEnv* E = new (Memory) FEnv();
		for (int32 At = 1; At < InNum; ++At) new (&E->V[At]) FVal();
		E->Num = InNum;
		E->Up = InUp;
		return E;
	}

	FEnv::~FEnv()
	{
		for (int32 At = 1; At < Num; ++At) V[At].~FVal();
	}

	void FEnv::Free()
	{
		this->~FEnv();
		FMemory::Free(this);
	}

	void FEnv::Visit(void (*Call)(FBox*, void*), void* Data) const
	{
		if (Up) Call(Up, Data);
		for (int32 At = 0; At < Num; ++At) Each(V[At], Call, Data);
	}

	void FEnv::Drop()
	{
		Up.Reset();
		for (int32 At = 0; At < Num; ++At) V[At] = FVal();
	}

	FEnvPtr CopyEnv(FEnv* Env)
	{
		FEnvPtr New = NewEnv(Env->Up, Env->Num);
		for (int32 At = 0; At < Env->Num; ++At) New->V[At] = Env->V[At];
		return New;
	}

	// ---- maps ----
	uint32 FMap::Hash(const FVal& Key)
	{
		switch (Key.Type)
		{
		case EType::Number: { const double N = Key.Number == 0 ? 0 : Key.Number; return N != N ? 7 : GetTypeHash(N); }
		case EType::Bool: return Key.Bool ? 3 : 5;
		case EType::String: Key.Str()->Seal(); return Key.Str()->Hash;
		case EType::Object: return PointerHash(Key.Heap);
		default: return (uint32)Key.Type + 11;
		}
	}

	int32 FMap::Find(const FVal& Key) const
	{
		if (!Index.Num()) return INDEX_NONE;
		const int32 Mask = Index.Num() - 1;
		for (int32 At = Hash(Key) & Mask;; At = (At + 1) & Mask)
		{
			const int32 Place = Index[At];
			if (Place < 0) return INDEX_NONE;
			const FEntry& E = Entries[Place];
			if (E.bLive && (Same(E.Key, Key) || IsNaN(E.Key) && IsNaN(Key))) return Place;
		}
	}

	void FMap::Reindex(int32 Size)
	{
		Index.Init(INDEX_NONE, Size);
		for (int32 Place = 0; Place < Entries.Num(); ++Place)
		{
			if (!Entries[Place].bLive) continue;
			int32 At = Hash(Entries[Place].Key) & (Size - 1);
			while (Index[At] >= 0) At = (At + 1) & (Size - 1);
			Index[At] = Place;
		}
	}

	void FMap::Set(const FVal& Key, const FVal& Value)
	{
		const int32 Found = Find(Key);
		if (Found >= 0) { Entries[Found].Value = Value; return; }
		const int32 Place = Entries.Add(FEntry{Key, Value});
		++Live;
		if (Entries.Num() * 2 > Index.Num()) { Reindex(FMath::Max(16, (int32)FMath::RoundUpToPowerOfTwo(Entries.Num() * 4))); return; }
		int32 At = Hash(Key) & (Index.Num() - 1);
		while (Index[At] >= 0) At = (At + 1) & (Index.Num() - 1);
		Index[At] = Place;
	}

	bool FMap::Remove(const FVal& Key)
	{
		const int32 Place = Find(Key);
		if (Place < 0) return false;
		Entries[Place].bLive = false;
		Entries[Place].Key = Entries[Place].Value = FVal();
		if (--Live == 0) Clear();
		return true;
	}

	FWeakMap::FWeakMap() : FBox(EKind::WeakMap)
	{
		WeakMaps().Add(this);
	}

	FWeakMap::~FWeakMap()
	{
		WeakMaps().Remove(this);
	}

	void FWeakMap::Forget(const FHeap* Key)
	{
		for (FWeakMap* Map : WeakMaps())
		{
			FVal Kept;
			Map->Entries.RemoveAndCopyValue(Key, Kept);
		}
	}

	// ---- errors ----
	void Throw(const FVal& Value)
	{
		throw FThrow{Value};
	}

	FVal NewError(const FVal& Message)
	{
		static FStr* const MessageKey = FStr::Intern(TEXT("message"));
		static FStr* const NameKey = FStr::Intern(TEXT("name"));
		static const FVal Name = Text(TEXT("Error"));
		FObj* O = new FObj();
		O->Set(MessageKey, ToText(Message));
		O->Set(NameKey, Name);
		return FVal(O);
	}

	void ThrowError(const FString& Message, const TCHAR* Name)
	{
		const FVal Error = NewError(Text(Message));
		Error.Obj()->Set(FStr::Intern(TEXT("name")), Text(Name));
		Throw(Error);
	}

	// ---- numbers and text ----
	int32 WholeOf(double Number)
	{
		if (!FMath::IsFinite(Number)) return 0;
		const double Turn = FMath::Fmod(FMath::TruncToDouble(Number), 4294967296.);
		return (int32)(uint32)(int64)Turn;
	}

	double NumOf(const FVal& Value)
	{
		switch (Value.Type)
		{
		case EType::Null: return 0;
		case EType::Bool: return Value.Bool ? 1 : 0;
		case EType::Number: return Value.Number;
		case EType::String: break;
		default:
			if (const FArr* A = Value.Arr()) return A->Items.Num() == 0 ? 0 : A->Items.Num() == 1 ? NumOf(A->Items[0]) : NotANumber;
			return NotANumber;
		}
		FStringView View = Value.Str()->View().TrimStartAndEnd();
		if (View.IsEmpty()) return 0;
		ANSICHAR Buffer[64];
		if (View.Len() >= UE_ARRAY_COUNT(Buffer)) return NotANumber;
		int32 Num = 0;
		for (const TCHAR C : View)
		{
			if (C > 127) return NotANumber;
			Buffer[Num++] = (ANSICHAR)C;
		}
		const ANSICHAR* From = Buffer;
		const ANSICHAR* const End = Buffer + Num;
		if (Num > 2 && Buffer[0] == '0' && (Buffer[1] == 'x' || Buffer[1] == 'X'))
		{
			uint64 Whole = 0;
			const std::from_chars_result Done = std::from_chars(From + 2, End, Whole, 16);
			return Done.ec == std::errc() && Done.ptr == End ? (double)Whole : NotANumber;
		}
		if (*From == '+') ++From;
		const ANSICHAR* Digits = *From == '-' ? From + 1 : From;
		if (Digits == End || !(*Digits == '.' || *Digits >= '0' && *Digits <= '9'))
			return SameText(View, TEXT("Infinity")) || SameText(View, TEXT("+Infinity")) ? Endless : SameText(View, TEXT("-Infinity")) ? -Endless : NotANumber;
		double Number = 0;
		const std::from_chars_result Done = std::from_chars(From, End, Number);
		if (Done.ec == std::errc::invalid_argument || Done.ptr != End && !(Done.ptr + 1 == End && *Done.ptr == '.')) return NotANumber;
		if (Done.ec == std::errc::result_out_of_range) return FCStringAnsi::Atod(From);
		return Number;
	}

	FString NumberText(double Number)
	{
		if (Number != Number) return TEXT("NaN");
		if (Number == 0) return TEXT("0");
		if (!FMath::IsFinite(Number)) return Number > 0 ? TEXT("Infinity") : TEXT("-Infinity");
		if (FMath::Abs(Number) < 1e15 && (double)(int64)Number == Number) return FString::Printf(TEXT("%lld"), (int64)Number);
		ANSICHAR Buffer[40];
		const std::to_chars_result Done = std::to_chars(Buffer, Buffer + UE_ARRAY_COUNT(Buffer) - 1, FMath::Abs(Number), std::chars_format::scientific);
		*Done.ptr = 0;
		FString Digits;
		int32 Power = 0;
		for (const ANSICHAR* C = Buffer; C < Done.ptr; ++C)
		{
			if (*C == 'e') { Power = FCStringAnsi::Atoi(C + 1); break; }
			if (*C != '.') Digits.AppendChar((TCHAR)*C);
		}
		const int32 Num = Digits.Len(), Point = Power + 1;
		FString Out = Number < 0 ? TEXT("-") : TEXT("");
		if (Num <= Point && Point <= 21) return Out + Digits + FString::ChrN(Point - Num, '0');
		if (0 < Point && Point <= 21) return Out + Digits.Left(Point) + TEXT(".") + Digits.Mid(Point);
		if (-6 < Point && Point <= 0) return Out + TEXT("0.") + FString::ChrN(-Point, '0') + Digits;
		Out += Digits.Left(1);
		if (Num > 1) Out += TEXT(".") + Digits.Mid(1);
		return Out + FString::Printf(TEXT("e%s%d"), Power < 0 ? TEXT("-") : TEXT("+"), FMath::Abs(Power));
	}

	FString ToFString(const FVal& Value)
	{
		switch (Value.Type)
		{
		case EType::Undefined: return TEXT("undefined");
		case EType::Null: return TEXT("null");
		case EType::Bool: return Value.Bool ? TEXT("true") : TEXT("false");
		case EType::Number: return NumberText(Value.Number);
		case EType::String: return FString(Value.Str()->View());
		default: break;
		}
		if (const FArr* A = Value.Arr())
		{
			FString Out;
			for (int32 At = 0; At < A->Items.Num(); ++At) Out += (At ? TEXT(",") : TEXT("")) + (IsNil(A->Items[At]) ? FString() : ToFString(A->Items[At]));
			return Out;
		}
		if (const FObj* O = Value.Obj())
		{
			const FVal* Message = O->Peek(FStr::Intern(TEXT("message")));
			const FVal* Name = O->Peek(FStr::Intern(TEXT("name")));
			if (Message && Name && O->Live == 2) return ToFString(*Name) + TEXT(": ") + ToFString(*Message);
			return TEXT("[object Object]");
		}
		return Value.Func() ? TEXT("function") : TEXT("[object]");
	}

	FVal ToText(const FVal& Value)
	{
		return Value.IsText() ? Value : Text(ToFString(Value));
	}

	bool TruthyOf(const FVal& Value)
	{
		return Value.Type == EType::Number ? Value.Number != 0 && Value.Number == Value.Number : Value.Type == EType::String && Value.Str()->Len > 0;
	}

	FVal Cat(std::initializer_list<FVal> Parts)
	{
		int32 Len = 0;
		TArray<FString, TInlineAllocator<8>> Made;
		for (const FVal& P : Parts) Len += P.IsText() ? P.Str()->Len : Made.Add_GetRef(ToFString(P)).Len();
		FStr* S = FStr::Make(Len);
		TCHAR* To = S->Text;
		int32 Next = 0;
		for (const FVal& P : Parts)
		{
			const FStringView View = P.IsText() ? P.Str()->View() : FStringView(Made[Next++]);
			FMemory::Memcpy(To, View.GetData(), View.Len() * sizeof(TCHAR));
			To += View.Len();
		}
		return FVal(S);
	}

	FVal AddOf(const FVal& A, const FVal& B)
	{
		if (A.Type >= EType::String || B.Type >= EType::String) return Cat({A, B});
		return FVal(NumOf(A) + NumOf(B));
	}

	double JsRound(double Number)
	{
		const double Whole = FMath::FloorToDouble(Number);
		return Number - Whole >= .5 ? Whole + 1 : Whole;
	}

	template <typename T, typename F>
	static double Reduce(const T& Numbers, double Start, F&& Pick)
	{
		double Out = Start;
		for (const auto& Item : Numbers)
		{
			double N;
			if constexpr (std::is_same_v<std::decay_t<decltype(Item)>, double>) N = Item; else N = Num(Item);
			if (N != N) return NotANumber;
			Out = Pick(Out, N);
		}
		return Out;
	}
	double JsMax(std::initializer_list<double> Numbers) { return Reduce(Numbers, -Endless, [](double A, double B) { return B > A ? B : A; }); }
	double JsMin(std::initializer_list<double> Numbers) { return Reduce(Numbers, Endless, [](double A, double B) { return B < A ? B : A; }); }
	double JsHypot(std::initializer_list<double> Numbers) { return FMath::Sqrt(Reduce(Numbers, 0, [](double A, double B) { return A + B * B; })); }
	double JsMaxOf(const TArray<FVal>& Numbers) { return Reduce(Numbers, -Endless, [](double A, double B) { return B > A ? B : A; }); }
	double JsMinOf(const TArray<FVal>& Numbers) { return Reduce(Numbers, Endless, [](double A, double B) { return B < A ? B : A; }); }
	double JsHypotOf(const TArray<FVal>& Numbers) { return FMath::Sqrt(Reduce(Numbers, 0, [](double A, double B) { return A + B * B; })); }

	// ---- comparing ----
	bool Same(const FVal& A, const FVal& B)
	{
		if (A.Type != B.Type) return false;
		switch (A.Type)
		{
		case EType::Number: return A.Number == B.Number;
		case EType::Bool: return A.Bool == B.Bool;
		case EType::String: return A.Str()->Equals(*B.Str());
		case EType::Object: return A.Heap == B.Heap;
		default: return true;
		}
	}

	bool SameValue(const FVal& A, const FVal& B)
	{
		if (A.IsNumber() && B.IsNumber())
			return A.Number == B.Number ? A.Number != 0 || std::signbit(A.Number) == std::signbit(B.Number) : A.Number != A.Number && B.Number != B.Number;
		return Same(A, B);
	}

	bool Loose(const FVal& A, const FVal& B)
	{
		if (A.Type == B.Type) return Same(A, B);
		if (IsNil(A) || IsNil(B)) return IsNil(A) && IsNil(B);
		if (A.IsBox() || B.IsBox()) return A.IsText() || B.IsText() ? SameText(ToFString(A), ToFString(B)) : false;
		return NumOf(A) == NumOf(B);
	}

	int32 Compare(const FVal& A, const FVal& B)
	{
		if (A.IsText() && B.IsText())
		{
			const FStr& X = *A.Str();
			const FStr& Y = *B.Str();
			for (int32 At = 0; At < X.Len && At < Y.Len; ++At) if (X.Text[At] != Y.Text[At]) return X.Text[At] < Y.Text[At] ? -1 : 1;
			return X.Len == Y.Len ? 0 : X.Len < Y.Len ? -1 : 1;
		}
		const double X = NumOf(A), Y = NumOf(B);
		return X < Y ? -1 : X > Y ? 1 : X == Y ? 0 : 2;
	}

	static const TCHAR* TypeName(const FVal& Value)
	{
		switch (Value.Type)
		{
		case EType::Undefined: return TEXT("undefined");
		case EType::Bool: return TEXT("boolean");
		case EType::Number: return TEXT("number");
		case EType::String: return TEXT("string");
		default: return Value.Is(EKind::Function) ? TEXT("function") : TEXT("object");
		}
	}

	bool IsType(const FVal& Value, const FStr* Name)
	{
		return SameText(Name->View(), TypeName(Value));
	}

	FVal TypeOf(const FVal& Value)
	{
		return FVal(FStr::Intern(TypeName(Value)));
	}

	bool IsA(const FVal& Value, FStr* Name)
	{
		if (Value.Is(EKind::Bytes)) return SameText(Name->View(), TEXT("Uint8Array"));
		return Value.Is(EKind::Host) && Value.As<FHost>()->IsA(Name);
	}

	// ---- properties ----
	[[noreturn]] static void NoSuch(const FVal& From, FStringView Key, const TCHAR* What)
	{
		ThrowError(FString::Printf(TEXT("Cannot %s properties of %s (%s '%s')"), What, IsNull(From) ? TEXT("null") : TEXT("undefined"), *FString(What) == FString(TEXT("read")) ? TEXT("reading") : TEXT("setting"), *FString(Key)), TEXT("TypeError"));
	}

	static FStr* KeyOf(const FVal& Key, TRef<FStr>& Keep)
	{
		if (Key.IsText()) return Key.Str()->ToAtom();
		Keep = FStr::Intern(ToFString(Key));
		return Keep;
	}

	FVal Get(const FVal& From, FStr* Key)
	{
		if (From.Type == EType::Object)
		{
			FBox* Box = From.Box();
			switch (Box->Kind)
			{
			case EKind::Object:
				if (const FVal* Found = static_cast<FObj*>(Box)->Peek(Key)) return *Found;
				return FVal();
			case EKind::Array:
			{
				const TArray<FVal>& Items = static_cast<FArr*>(Box)->Items;
				if (Key->Place >= 0) return Items.IsValidIndex(Key->Place) ? Items[Key->Place] : FVal();
				if (SameText(Key->View(), TEXT("length"))) return FVal((double)Items.Num());
				return SameText(Key->View(), TEXT("index")) && static_cast<FArr*>(Box)->Index >= 0 ? FVal(static_cast<FArr*>(Box)->Index) : FVal();
			}
			case EKind::Function:
			{
				const FObj* Props = static_cast<FFunc*>(Box)->Props;
				const FVal* Found = Props ? Props->Peek(Key) : nullptr;
				return Found ? *Found : FVal();
			}
			case EKind::Map:
			case EKind::Set:
				return SameText(Key->View(), TEXT("size")) ? FVal((double)static_cast<FMap*>(Box)->Live) : FVal();
			case EKind::Bytes:
			{
				const TArray<uint8>& Data = static_cast<FBytes*>(Box)->Data;
				if (Key->Place >= 0) return Data.IsValidIndex(Key->Place) ? FVal((double)Data[Key->Place]) : FVal();
				if (SameText(Key->View(), TEXT("buffer"))) return From;
				return SameText(Key->View(), TEXT("length")) || SameText(Key->View(), TEXT("byteLength")) ? FVal((double)Data.Num()) : FVal();
			}
			case EKind::Regex:
				return SameText(Key->View(), TEXT("lastIndex")) ? FVal((double)static_cast<FRegex*>(Box)->LastIndex) : FVal();
			case EKind::Host:
			{
				const FVal Found = static_cast<FHost*>(Box)->Get(Key);
				if (!IsUndef(Found) || !static_cast<FHost*>(Box)->Can(Key)) return Found;
				// The script asks whether there is such a method, or keeps it for later.
				return Native([From, Key = TRef<FStr>(Key)](const FCall& C) { return From.As<FHost>()->Send(Key, C); });
			}
			default:
				return FVal();
			}
		}
		if (From.IsText())
		{
			const FStr& S = *From.Str();
			if (Key->Place >= 0) return Key->Place < S.Len ? Text(FStringView(S.Text + Key->Place, 1)) : FVal();
			return SameText(Key->View(), TEXT("length")) ? FVal((double)S.Len) : FVal();
		}
		if (IsNil(From)) NoSuch(From, Key->View(), TEXT("read"));
		return FVal();
	}

	FVal GetAt(const FVal& From, double Place)
	{
		if (const FArr* A = From.Arr())
		{
			const int32 At = (int32)Place;
			return (double)At == Place && A->Items.IsValidIndex(At) ? A->Items[At] : FVal();
		}
		return Get(From, FVal(Place));
	}

	FVal Get(const FVal& From, const FVal& Key)
	{
		if (Key.IsNumber())
		{
			const int32 At = (int32)Key.Number;
			if ((double)At == Key.Number)
			{
				if (const FArr* A = From.Arr()) return A->Items.IsValidIndex(At) ? A->Items[At] : FVal();
				if (From.IsText()) return At >= 0 && At < From.Str()->Len ? Text(FStringView(From.Str()->Text + At, 1)) : FVal();
				if (From.Is(EKind::Bytes)) { const TArray<uint8>& D = From.As<FBytes>()->Data; return D.IsValidIndex(At) ? FVal((double)D[At]) : FVal(); }
				if (From.Is(EKind::Host)) return From.As<FHost>()->GetPlace(At);
			}
		}
		TRef<FStr> Keep;
		return Get(From, KeyOf(Key, Keep));
	}

	double LenN(const FVal& Of)
	{
		if (const FArr* A = Of.Arr()) return A->Items.Num();
		if (Of.IsText()) return Of.Str()->Len;
		static FStr* const Length = FStr::Intern(TEXT("length"));
		const FVal Found = Get(Of, Length);
		return IsUndef(Found) ? NotANumber : Num(Found);
	}

	FVal Put(const FVal& Into, FStr* Key, const FVal& Value)
	{
		if (Into.Type == EType::Object)
		{
			FBox* Box = Into.Box();
			switch (Box->Kind)
			{
			case EKind::Object:
				static_cast<FObj*>(Box)->Set(Key, Value);
				return Value;
			case EKind::Array:
			{
				TArray<FVal>& Items = static_cast<FArr*>(Box)->Items;
				if (Key->Place >= 0)
				{
					if (Key->Place >= Items.Num()) Items.SetNum(Key->Place + 1);
					Items[Key->Place] = Value;
				}
				else if (SameText(Key->View(), TEXT("length"))) Items.SetNum(FMath::Max(0, I32(Num(Value))));
				return Value;
			}
			case EKind::Function:
			{
				FFunc* F = static_cast<FFunc*>(Box);
				if (!F->Props) F->Props = new FObj();
				F->Props->Set(Key, Value);
				return Value;
			}
			case EKind::Bytes:
			{
				TArray<uint8>& Data = static_cast<FBytes*>(Box)->Data;
				if (Data.IsValidIndex(Key->Place)) Data[Key->Place] = (uint8)I32(Num(Value));
				return Value;
			}
			case EKind::Regex:
				if (SameText(Key->View(), TEXT("lastIndex"))) static_cast<FRegex*>(Box)->LastIndex = I32(Num(Value));
				return Value;
			case EKind::Host:
				static_cast<FHost*>(Box)->Set(Key, Value);
				return Value;
			default:
				return Value;
			}
		}
		if (IsNil(Into)) NoSuch(Into, Key->View(), TEXT("set"));
		return Value;
	}

	FVal Put(const FVal& Into, const FVal& Key, const FVal& Value)
	{
		if (Key.IsNumber())
		{
			const int32 At = (int32)Key.Number;
			if (FArr* A = Into.Arr(); A && (double)At == Key.Number && At >= 0)
			{
				if (At >= A->Items.Num()) A->Items.SetNum(At + 1);
				A->Items[At] = Value;
				return Value;
			}
			if (Into.Is(EKind::Host) && (double)At == Key.Number) { Into.As<FHost>()->SetPlace(At, Value); return Value; }
		}
		TRef<FStr> Keep;
		return Put(Into, KeyOf(Key, Keep), Value);
	}

	bool Del(const FVal& From, FStr* Key)
	{
		if (FObj* O = From.Obj()) O->Remove(Key);
		else if (FArr* A = From.Arr()) { if (A->Items.IsValidIndex(Key->Place)) A->Items[Key->Place] = FVal(); }
		else if (FFunc* F = From.Func()) { if (F->Props) F->Props->Remove(Key); }
		else if (From.Is(EKind::Host)) From.As<FHost>()->Set(Key, FVal());
		else if (IsNil(From)) NoSuch(From, Key->View(), TEXT("read"));
		return true;
	}

	bool Del(const FVal& From, const FVal& Key)
	{
		TRef<FStr> Keep;
		return Del(From, KeyOf(Key, Keep));
	}

	bool Has(const FVal& In, const FVal& Key)
	{
		TRef<FStr> Keep;
		FStr* const Atom = KeyOf(Key, Keep);
		if (const FObj* O = In.Obj()) return O->Find(Atom) >= 0;
		if (const FArr* A = In.Arr()) return A->Items.IsValidIndex(Atom->Place) || SameText(Atom->View(), TEXT("length"));
		if (const FFunc* F = In.Func()) return F->Props && F->Props->Find(Atom) >= 0;
		if (In.Is(EKind::Host)) return !IsUndef(In.As<FHost>()->Get(Atom)) || In.As<FHost>()->Can(Atom);
		ThrowError(FString::Printf(TEXT("Cannot use 'in' operator to search for '%s' in %s"), *FString(Atom->View()), *ToFString(In)), TEXT("TypeError"));
	}

	double Step(FVal& Value, int32 By, bool bNew)
	{
		const double Was = Num(Value);
		Value = FVal(Was + By);
		return bNew ? Was + By : Was;
	}

	double StepAt(const FVal& Of, FStr* Key, int32 By, bool bNew)
	{
		const double Was = Num(Get(Of, Key));
		Put(Of, Key, FVal(Was + By));
		return bNew ? Was + By : Was;
	}

	double StepAt(const FVal& Of, const FVal& Key, int32 By, bool bNew)
	{
		TRef<FStr> Keep;
		return StepAt(Of, KeyOf(Key, Keep), By, bNew);
	}

	// ---- calls ----
	FVal Call(const FVal& Function, const FVal* Args, int32 Num)
	{
		FFunc* F = Function.Func();
		if (!F) ThrowError(FString::Printf(TEXT("%s is not a function"), *ToFString(Function).Left(60)), TEXT("TypeError"));
		const TRef<FFunc> Keep(F);
		return F->Code(FCall{Args, Num, F->Env, F});
	}

	FVal Native(TFunction<FVal(const FCall&)> Body)
	{
		return FVal(new FNative(MoveTemp(Body)));
	}

	FVal Send(const FVal& To, FStr* Method, const FVal* Args, int32 Num)
	{
		if (To.Type == EType::Object)
		{
			FBox* Box = To.Box();
			if (Box->Kind == EKind::Object)
			{
				const FVal* Found = static_cast<FObj*>(Box)->Peek(Method);
				if (Found && Found->Func()) { const FVal F = *Found; return Call(F, Args, Num); }
				ThrowError(FString::Printf(TEXT("%s is not a function"), *FString(Method->View())), TEXT("TypeError"));
			}
			if (Box->Kind == EKind::Host)
			{
				FHost* Host = static_cast<FHost*>(Box);
				const TRef<FHost> Keep(Host);
				if (Host->Can(Method)) return Host->Send(Method, FCall{Args, Num, nullptr, nullptr});
				const FVal F = Host->Get(Method);
				if (F.Func()) return Call(F, Args, Num);
				ThrowError(FString::Printf(TEXT("%s is not a function"), *FString(Method->View())), TEXT("TypeError"));
			}
		}
		if (IsNil(To)) NoSuch(To, Method->View(), TEXT("read"));
		return SendBuiltin(To, Method, FCall{Args, Num, nullptr, nullptr});
	}

	bool CanSend(const FVal& To, FStr* Method)
	{
		if (IsNil(To)) return false;
		if (const FObj* O = To.Obj()) { const FVal* F = O->Peek(Method); return F && F->Func(); }
		if (To.Is(EKind::Host)) { FHost* H = To.As<FHost>(); return H->Can(Method) || H->Get(Method).Func(); }
		return CanBuiltin(To, Method);
	}

	// ---- making objects and lists ----
	FVal Obj(std::initializer_list<FPair> Pairs)
	{
		FObj* O = new FObj();
		const FVal Out(O);
		O->Slots.Reserve((int32)Pairs.size());
		for (const FPair& P : Pairs) O->Set(P.Key, P.Value);
		return Out;
	}

	FVal Arr(std::initializer_list<FVal> Items)
	{
		FArr* A = new FArr();
		A->Items = Items;
		return FVal(A);
	}

	FVal ArrOf(TArray<FVal> Items)
	{
		FArr* A = new FArr();
		A->Items = MoveTemp(Items);
		return FVal(A);
	}

	void Unroll(const FVal& From, TArray<FVal>& Out)
	{
		if (const FArr* A = From.Arr()) { const TRef<FBox> Keep(From.Box()); Out.Append(A->Items); return; }
		if (From.IsText())
		{
			const FStr& S = *From.Str();
			for (int32 At = 0; At < S.Len;)
			{
				const int32 Num = StringConv::IsHighSurrogate(S.Text[At]) && At + 1 < S.Len && StringConv::IsLowSurrogate(S.Text[At + 1]) ? 2 : 1;
				Out.Add(Text(FStringView(S.Text + At, Num)));
				At += Num;
			}
			return;
		}
		if (From.Is(EKind::Set) || From.Is(EKind::Map))
		{
			for (const FMap::FEntry& E : From.As<FMap>()->Entries) if (E.bLive) Out.Add(From.Is(EKind::Set) ? E.Key : Arr({E.Key, E.Value}));
			return;
		}
		if (From.Is(EKind::Bytes)) { for (const uint8 B : From.As<FBytes>()->Data) Out.Add(FVal((double)B)); return; }
		ThrowError(FString::Printf(TEXT("%s is not iterable"), *ToFString(From)), TEXT("TypeError"));
	}

	void SpreadInto(FObj& Into, const FVal& From)
	{
		if (const FObj* O = From.Obj())
		{
			const TRef<FBox> Keep(From.Box());
			if (!Into.Slots.Num()) Into.Slots.Reserve(O->Live);
			if (!O->bPlaces) { for (int32 At = 0; At < O->Slots.Num(); ++At) if (O->Slots[At].Key) Into.Set(O->Slots[At].Key, O->Slots[At].Value); return; }
			TArray<int32> Order;
			O->Order(Order);
			for (const int32 At : Order) Into.Set(O->Slots[At].Key, O->Slots[At].Value);
		}
		else if (const FArr* A = From.Arr())
			for (int32 At = 0; At < A->Items.Num(); ++At) { const TRef<FStr> Key(FStr::Intern(FString::FromInt(At))); Into.Set(Key, A->Items[At]); }
	}

	FVal AsList(const FVal& From)
	{
		if (From.Arr()) return From;
		TArray<FVal> Items;
		Unroll(From, Items);
		return ArrOf(MoveTemp(Items));
	}

	FVal ItemAt(const FVal& List, int32 Place)
	{
		const FArr* A = List.Arr();
		return A && A->Items.IsValidIndex(Place) ? A->Items[Place] : FVal();
	}

	FVal Slice(const FVal& List, int32 From)
	{
		const FArr* A = List.Arr();
		return ArrOf(A && From < A->Items.Num() ? TArray<FVal>(A->Items.GetData() + From, A->Items.Num() - From) : TArray<FVal>());
	}

	FVal Rest(const FCall& C, int32 From)
	{
		return ArrOf(From < C.Num ? TArray<FVal>(C.Args + From, C.Num - From) : TArray<FVal>());
	}

	FVal Omit(const FVal& From, std::initializer_list<FStr*> Keys)
	{
		FObj* O = new FObj();
		const FVal Out(O);
		SpreadInto(*O, From);
		for (const FStr* K : Keys) O->Remove(K);
		return Out;
	}

	template <typename F>
	static FVal ListOf(const FVal& Of, F&& Make)
	{
		TArray<FVal> Items;
		if (const FObj* O = Of.Obj())
		{
			Items.Reserve(O->Live);
			if (!O->bPlaces) { for (const FObj::FSlot& S : O->Slots) if (S.Key) Items.Add(Make(FVal(S.Key.Get()), S.Value)); }
			else
			{
				TArray<int32> Order;
				O->Order(Order);
				for (const int32 At : Order) Items.Add(Make(FVal(O->Slots[At].Key.Get()), O->Slots[At].Value));
			}
		}
		else if (const FArr* A = Of.Arr())
			for (int32 At = 0; At < A->Items.Num(); ++At) Items.Add(Make(FVal(FStr::Intern(FString::FromInt(At))), A->Items[At]));
		else if (IsNil(Of)) ThrowError(TEXT("Cannot convert undefined or null to object"), TEXT("TypeError"));
		return ArrOf(MoveTemp(Items));
	}
	FVal Keys(const FVal& Of) { return IsNil(Of) ? NewArr() : ListOf(Of, [](FVal Key, const FVal&) { return Key; }); }
	FVal Values(const FVal& Of) { return ListOf(Of, [](const FVal&, const FVal& Value) { return Value; }); }
	FVal Entries(const FVal& Of) { return ListOf(Of, [](const FVal& Key, const FVal& Value) { return Arr({Key, Value}); }); }

	FVal FromEntries(const FVal& Pairs)
	{
		FObj* O = new FObj();
		const FVal Out(O);
		for (FIter It(Pairs); It.Next();) Put(Out, ItemAt(It.Value, 0), ItemAt(It.Value, 1));
		return Out;
	}

	FVal AssignAll(const FVal* Args, int32 Num)
	{
		const FVal Into = Args[0];
		for (int32 At = 1; At < Num; ++At)
		{
			if (FObj* O = Into.Obj()) { SpreadInto(*O, Args[At]); continue; }
			const FVal Pairs = IsNil(Args[At]) ? NewArr() : Entries(Args[At]);
			for (FIter It(Pairs); It.Next();) Put(Into, ItemAt(It.Value, 0), ItemAt(It.Value, 1));
		}
		return Into;
	}

	FVal ArrayFrom(const FVal& From, const FVal& Each)
	{
		TArray<FVal> Items;
		if (From.Obj()) Items.SetNum(FMath::Max(0, I32(LenN(From))));
		else Unroll(From, Items);
		if (Each.Func()) for (int32 At = 0; At < Items.Num(); ++At) Items[At] = Call(Each, {Items[At], FVal(At)});
		return ArrOf(MoveTemp(Items));
	}

	FVal TextOfCodes(const TArray<FVal>& Codes)
	{
		FString Out;
		for (const FVal& C : Codes) Out.AppendChar((TCHAR)I32(Num(C)));
		return Text(Out);
	}

	FVal DeepCopy(const FVal& Value)
	{
		if (const FObj* O = Value.Obj())
		{
			FObj* New = new FObj();
			const FVal Out(New);
			New->Slots.Reserve(O->Live);
			for (const FObj::FSlot& S : O->Slots) if (S.Key) New->Set(S.Key, DeepCopy(S.Value));
			return Out;
		}
		if (const FArr* A = Value.Arr())
		{
			TArray<FVal> Items;
			Items.Reserve(A->Items.Num());
			for (const FVal& Item : A->Items) Items.Add(DeepCopy(Item));
			return ArrOf(MoveTemp(Items));
		}
		if (Value.Is(EKind::Map) || Value.Is(EKind::Set))
		{
			FMap* New = new FMap(Value.Box()->Kind);
			const FVal Out(New);
			for (const FMap::FEntry& E : Value.As<FMap>()->Entries) if (E.bLive) New->Set(DeepCopy(E.Key), DeepCopy(E.Value));
			return Out;
		}
		return Value;
	}

	FVal NewMap(const FVal& From)
	{
		FMap* M = new FMap(EKind::Map);
		const FVal Out(M);
		if (!IsNil(From)) for (FIter It(From); It.Next();) M->Set(ItemAt(It.Value, 0), ItemAt(It.Value, 1));
		return Out;
	}

	FVal NewSet(const FVal& From)
	{
		FMap* M = new FMap(EKind::Set);
		const FVal Out(M);
		if (!IsNil(From)) for (FIter It(From); It.Next();) M->Set(It.Value, FVal());
		return Out;
	}

	FVal NewWeakMap(const FVal& From)
	{
		return FVal(new FWeakMap());
	}

	FIter::FIter(const FVal& InFrom) : From(InFrom)
	{
		if (!From.Arr() && !From.Is(EKind::Map) && !From.Is(EKind::Set)) From = AsList(From);
	}

	bool FIter::Next()
	{
		if (const FArr* A = From.Arr())
		{
			if (At >= A->Items.Num()) return false;
			Value = A->Items[At++];
			return true;
		}
		const FMap* M = From.As<FMap>();
		while (At < M->Entries.Num() && !M->Entries[At].bLive) ++At;
		if (At >= M->Entries.Num()) return false;
		const FMap::FEntry& E = M->Entries[At++];
		Value = M->Kind == EKind::Set ? E.Key : Arr({E.Key, E.Value});
		return true;
	}

	TOptional<double>& OwnDate()
	{
		static TOptional<double> Own;
		return Own;
	}

	static uint32 RandomSeed = 0;
	void SeedRandom(uint32 Seed) { RandomSeed = Seed; }

	double RandomNow()
	{
		if (!RandomSeed) RandomSeed = FMath::Max(1u, FPlatformTime::Cycles() % 2147483647);
		RandomSeed = (uint32)((uint64)RandomSeed * 48271 % 2147483647);
		return (RandomSeed - 1) / 2147483646.;
	}

	double DateNow()
	{
		if (OwnDate()) return FMath::FloorToDouble(*OwnDate());
		return FMath::FloorToDouble((FDateTime::UtcNow() - FDateTime(1970, 1, 1)).GetTotalMilliseconds());
	}

	double PerformanceNow()
	{
		if (OwnDate()) return *OwnDate() - 1.7667e12;
		static const double Start = FPlatformTime::Seconds();
		return (FPlatformTime::Seconds() - Start) * 1000;
	}

	static FString LineOf(std::initializer_list<FVal> Args)
	{
		FString Out;
		for (const FVal& A : Args) Out += (Out.IsEmpty() ? TEXT("") : TEXT(" ")) + ToFString(A);
		return Out;
	}

	TArray<FString>& PageErrors()
	{
		static TArray<FString> Errors;
		return Errors;
	}

	FVal LogError(std::initializer_list<FVal> Args)
	{
		PageErrors().Add(LineOf(Args));
		UE_LOG(LogESGPage, Warning, TEXT("%s"), *PageErrors().Last());
		return FVal();
	}

	FVal LogLine(std::initializer_list<FVal> Args)
	{
		UE_LOG(LogESGPage, Display, TEXT("%s"), *LineOf(Args));
		return FVal();
	}
}
