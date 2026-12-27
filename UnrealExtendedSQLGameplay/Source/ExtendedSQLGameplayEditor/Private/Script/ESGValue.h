// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include <initializer_list>

/**
 * The values that the page's script works with. Tools/slatepage.py turns the script into C++, and these types follow
 * JavaScript wherever a difference would show: order of properties, text of numbers, what counts as true.
 */
namespace ESG::Page
{
	struct FStr;
	struct FObj;
	struct FArr;
	struct FFunc;
	struct FEnv;
	class FVal;

	enum class EType : uint8 { Undefined, Null, Bool, Number, String, Object };
	enum class EKind : uint8 { String, Object, Array, Function, Env, Map, Set, WeakMap, Regex, Bytes, Host };

	/** Unreal compares texts without regard to case. A script does not. */
	inline bool SameText(FStringView A, FStringView B) { return A.Equals(B, ESearchCase::CaseSensitive); }
	template <typename V> struct TExactText : TDefaultMapKeyFuncs<FString, V, false>
	{
		static bool Matches(const FString& A, const FString& B) { return SameText(A, B); }
		static uint32 GetKeyHash(const FString& Key) { return FCrc::MemCrc32(*Key, Key.Len() * sizeof(TCHAR)); }
	};
	template <typename V> using TTextMap = TMap<FString, V, FDefaultSetAllocator, TExactText<V>>;

	/** Everything that lives on the heap counts its references. */
	struct FHeap
	{
		int32 Refs = 0;
		const EKind Kind;
		/** Set while a weak map holds an entry for this object. */
		bool bWeak = false;

		explicit FHeap(EKind InKind) : Kind(InKind) {}
		virtual ~FHeap();
		virtual void Free() { delete this; }
		FHeap(const FHeap&) = delete;
		FHeap& operator=(const FHeap&) = delete;

		void AddRef() { ++Refs; }
		void Release() { if (--Refs == 0) Free(); }
	};

	template <typename T>
	class TRef
	{
	public:
		TRef() = default;
		TRef(T* InItem) : Item(InItem) { if (Item) Item->AddRef(); }
		TRef(const TRef& Other) : Item(Other.Item) { if (Item) Item->AddRef(); }
		TRef(TRef&& Other) : Item(Other.Item) { Other.Item = nullptr; }
		~TRef() { if (Item) Item->Release(); }
		TRef& operator=(const TRef& Other) { if (Other.Item) Other.Item->AddRef(); T* Old = Item; Item = Other.Item; if (Old) Old->Release(); return *this; }
		TRef& operator=(TRef&& Other) { Swap(Item, Other.Item); return *this; }
		T* Get() const { return Item; }
		T* operator->() const { return Item; }
		T& operator*() const { return *Item; }
		operator T*() const { return Item; }
		void Reset() { if (T* Old = Item) { Item = nullptr; Old->Release(); } }

	private:
		T* Item = nullptr;
	};

	/** Something that can hold other things, so that a circle of them has to be found. */
	struct FBox : FHeap
	{
		FBox* Before = nullptr;
		FBox* After = nullptr;
		int32 Seen = 0;
		uint8 Mark = 0;

		explicit FBox(EKind InKind);
		virtual ~FBox() override;
		/** Calls once for each reference that this one holds. */
		virtual void Visit(void (*Each)(FBox*, void*), void* Data) const {}
		/** Lets go of all of them. */
		virtual void Drop() {}
	};

	/** An immutable text. An atom is the only text with its letters, so atoms compare by address. */
	struct FStr final : FHeap
	{
		uint32 Hash = 0;
		int32 Len = 0;
		/** The place in an array that this text names, or -1. */
		int32 Place = -1;
		/** Number of a built-in method, or 0. See ESGBuiltins.cpp. */
		uint16 Method = 0;
		/** Number of a name that elements and the window answer to, or 0. See ESGNode.h. */
		uint16 Host = 0;
		bool bAtom = false;
		mutable FStr* Atom = nullptr;
		TCHAR Text[1];

		static FStr* Make(const TCHAR* Text, int32 Len);
		static FStr* Make(FStringView View) { return Make(View.GetData(), View.Len()); }
		static FStr* Make(int32 Len);
		static FStr* Intern(FStringView View);
		FStr* ToAtom();
		void Seal();
		FStringView View() const { return FStringView(Text, Len); }
		bool Equals(const FStr& Other) const { return this == &Other || Len == Other.Len && !(bAtom && Other.bAtom) && FMemory::Memcmp(Text, Other.Text, Len * sizeof(TCHAR)) == 0; }
		virtual void Free() override;

	private:
		FStr() : FHeap(EKind::String) { Text[0] = 0; }
	};

	class FVal
	{
	public:
		EType Type = EType::Undefined;
		union
		{
			double Number;
			bool Bool;
			FHeap* Heap;
		};

		FVal() : Number(0) {}
		explicit FVal(double InNumber) : Type(EType::Number), Number(InNumber) {}
		explicit FVal(int32 InNumber) : Type(EType::Number), Number(InNumber) {}
		explicit FVal(bool InBool) : Type(EType::Bool), Bool(InBool) {}
		explicit FVal(FStr* InText) : Type(EType::String), Heap((FHeap*)InText) { Heap->AddRef(); }
		explicit FVal(FBox* InBox) : Type(InBox ? EType::Object : EType::Null), Heap(InBox) { if (Heap) Heap->AddRef(); }
		FVal(const FVal& Other) : Type(Other.Type), Number(Other.Number) { if (Type >= EType::String) Heap->AddRef(); }
		FVal(FVal&& Other) : Type(Other.Type), Number(Other.Number) { Other.Type = EType::Undefined; }
		~FVal() { if (Type >= EType::String) Heap->Release(); }
		FVal& operator=(const FVal& Other)
		{
			if (Other.Type >= EType::String) Other.Heap->AddRef();
			const EType OldType = Type;
			FHeap* const Old = Heap;
			Type = Other.Type;
			Number = Other.Number;
			if (OldType >= EType::String) Old->Release();
			return *this;
		}
		FVal& operator=(FVal&& Other) { Swap(Type, Other.Type); Swap(Number, Other.Number); return *this; }

		bool IsText() const { return Type == EType::String; }
		bool IsNumber() const { return Type == EType::Number; }
		bool IsBox() const { return Type == EType::Object; }
		bool Is(EKind Kind) const { return Type == EType::Object && Heap->Kind == Kind; }
		FStr* Str() const { return (FStr*)Heap; }
		FBox* Box() const { return (FBox*)Heap; }
		template <typename T> T* As() const { return static_cast<T*>(static_cast<FBox*>(Heap)); }
		FObj* Obj() const { return Is(EKind::Object) ? As<FObj>() : nullptr; }
		FArr* Arr() const { return Is(EKind::Array) ? As<FArr>() : nullptr; }
		FFunc* Func() const { return Is(EKind::Function) ? As<FFunc>() : nullptr; }
	};

	inline void Each(const FVal& Value, void (*Call)(FBox*, void*), void* Data) { if (Value.IsBox()) Call(Value.Box(), Data); }

	/** Properties in the order in which they came. */
	struct FObj final : FBox
	{
		struct FSlot { TRef<FStr> Key; FVal Value; };
		TArray<FSlot> Slots;
		TArray<int32> Index;
		int32 Live = 0;
		bool bPlaces = false;

		FObj() : FBox(EKind::Object) {}
		int32 Find(const FStr* Key) const;
		const FVal* Peek(const FStr* Key) const { const int32 At = Find(Key); return At < 0 ? nullptr : &Slots[At].Value; }
		void Set(FStr* Key, FVal Value);
		bool Remove(const FStr* Key);
		/** Places come first in rising order, as in JavaScript. */
		void Order(TArray<int32>& Out) const;
		virtual void Visit(void (*Call)(FBox*, void*), void* Data) const override { for (const FSlot& S : Slots) Each(S.Value, Call, Data); }
		virtual void Drop() override { Slots.Empty(); Index.Empty(); Live = 0; }

	private:
		void Reindex(int32 Size);
	};

	struct FArr final : FBox
	{
		TArray<FVal> Items;
		/** Where a match of a regular expression began. */
		int32 Index = INDEX_NONE;

		FArr() : FBox(EKind::Array) {}
		virtual void Visit(void (*Call)(FBox*, void*), void* Data) const override { for (const FVal& V : Items) Each(V, Call, Data); }
		virtual void Drop() override { Items.Empty(); }
	};

	/** The variables of a block that inner functions keep. */
	struct FEnv final : FBox
	{
		TRef<FEnv> Up;
		int32 Num = 0;
		FVal V[1];

		static FEnv* Make(FEnv* Up, int32 Num);
		virtual ~FEnv() override;
		virtual void Free() override;
		virtual void Visit(void (*Call)(FBox*, void*), void* Data) const override;
		virtual void Drop() override;

	private:
		FEnv() : FBox(EKind::Env) {}
	};
	using FEnvPtr = TRef<FEnv>;

	struct FCall
	{
		const FVal* Args;
		int32 Num;
		FEnv* Env;
		FFunc* Self;

		const FVal& operator[](int32 At) const { return At < Num ? Args[At] : Nothing; }
		static const FVal Nothing;
	};
	using FCode = FVal (*)(const FCall&);

	struct FFunc : FBox
	{
		FCode Code;
		FEnvPtr Env;
		TRef<FObj> Props;

		FFunc(FCode InCode, FEnv* InEnv) : FBox(EKind::Function), Code(InCode), Env(InEnv) {}
		virtual void Visit(void (*Call)(FBox*, void*), void* Data) const override { if (Env) Call(Env, Data); if (Props) Call(Props, Data); }
		virtual void Drop() override { Env.Reset(); Props.Reset(); }
	};

	/** A function that C++ makes for the script. */
	struct FNative final : FFunc
	{
		TFunction<FVal(const FCall&)> Body;

		explicit FNative(TFunction<FVal(const FCall&)> InBody) : FFunc(&FNative::Run, nullptr), Body(MoveTemp(InBody)) {}
		static FVal Run(const FCall& C) { return static_cast<FNative*>(C.Self)->Body(C); }
	};

	/** Map and Set. Entries keep their order, and a loop sees what is added while it runs. */
	struct FMap final : FBox
	{
		struct FEntry { FVal Key, Value; bool bLive = true; };
		TArray<FEntry> Entries;
		TArray<int32> Index;
		int32 Live = 0;

		explicit FMap(EKind Kind) : FBox(Kind) {}
		int32 Find(const FVal& Key) const;
		void Set(const FVal& Key, const FVal& Value);
		bool Remove(const FVal& Key);
		void Clear() { Entries.Empty(); Index.Empty(); Live = 0; }
		static uint32 Hash(const FVal& Key);
		virtual void Visit(void (*Call)(FBox*, void*), void* Data) const override { for (const FEntry& E : Entries) { Each(E.Key, Call, Data); Each(E.Value, Call, Data); } }
		virtual void Drop() override { Clear(); }

	private:
		void Reindex(int32 Size);
	};

	/** Does not keep its keys. An entry goes when its key goes. */
	struct FWeakMap final : FBox
	{
		TMap<const FHeap*, FVal> Entries;

		FWeakMap();
		virtual ~FWeakMap() override;
		virtual void Visit(void (*Call)(FBox*, void*), void* Data) const override { for (const TPair<const FHeap*, FVal>& E : Entries) Each(E.Value, Call, Data); }
		virtual void Drop() override { Entries.Empty(); }
		static void Forget(const FHeap* Key);
	};

	struct FBytes final : FBox
	{
		TArray<uint8> Data;

		FBytes() : FBox(EKind::Bytes) {}
		explicit FBytes(TArray<uint8> InData) : FBox(EKind::Bytes), Data(MoveTemp(InData)) {}
	};

	/** Something of the window that the script uses: elements, events, databases. */
	struct FHost : FBox
	{
		FHost() : FBox(EKind::Host) {}
		virtual FVal Get(FStr* Key) { return FVal(); }
		virtual bool Set(FStr* Key, const FVal& Value) { return false; }
		virtual FVal GetPlace(int32 Place) { return FVal(); }
		virtual void SetPlace(int32 Place, const FVal& Value) {}
		virtual bool Can(FStr* Method) const { return false; }
		virtual FVal Send(FStr* Method, const FCall& C) { return FVal(); }
		virtual bool IsA(FStr* Name) const { return false; }
	};

	struct FThrow
	{
		FVal Value;
	};

	// ---- what the generated code calls ----
	extern const FVal Null;
	inline constexpr double NotANumber = std::numeric_limits<double>::quiet_NaN();
	inline constexpr double Endless = std::numeric_limits<double>::infinity();

	inline FVal V(FStr* Text) { return FVal(Text); }
	FVal Text(FStringView View);

	[[noreturn]] void Throw(const FVal& Value);
	[[noreturn]] void ThrowError(const FString& Message, const TCHAR* Name = TEXT("Error"));
	FVal NewError(const FVal& Message);

	double NumOf(const FVal& Value);
	inline double Num(const FVal& Value) { return Value.IsNumber() ? Value.Number : NumOf(Value); }
	inline double ToNumber(const FVal& Value) { return Num(Value); }
	FVal ToText(const FVal& Value);
	FString ToFString(const FVal& Value);
	FString NumberText(double Number);
	int32 WholeOf(double Number);
	inline int32 I32(double Number) { const int32 Whole = (int32)Number; return (double)Whole == Number ? Whole : WholeOf(Number); }

	bool TruthyOf(const FVal& Value);
	inline bool Truthy(const FVal& Value) { return Value.Type == EType::Bool ? Value.Bool : Value.Type == EType::Object || Value.Type > EType::Null && TruthyOf(Value); }
	inline bool Truthy(double Number) { return Number != 0 && Number == Number; }
	inline bool Truthy(bool bValue) { return bValue; }
	inline bool IsNil(const FVal& Value) { return Value.Type <= EType::Null; }
	inline bool IsNull(const FVal& Value) { return Value.Type == EType::Null; }
	inline bool IsUndef(const FVal& Value) { return Value.Type == EType::Undefined; }
	inline bool Is(const FVal& Value, const FStr* Atom) { return Value.IsText() && Value.Str()->Equals(*Atom); }
	bool IsType(const FVal& Value, const FStr* Name);
	FVal TypeOf(const FVal& Value);
	bool IsA(const FVal& Value, FStr* Name);
	bool Same(const FVal& A, const FVal& B);
	bool SameValue(const FVal& A, const FVal& B);
	bool Loose(const FVal& A, const FVal& B);
	/** -1, 0 or 1, and 2 if a side is not a number. */
	int32 Compare(const FVal& A, const FVal& B);
	inline bool Lt(const FVal& A, const FVal& B) { return A.IsNumber() && B.IsNumber() ? A.Number < B.Number : Compare(A, B) == -1; }
	inline bool Gt(const FVal& A, const FVal& B) { return A.IsNumber() && B.IsNumber() ? A.Number > B.Number : Compare(A, B) == 1; }
	inline bool Le(const FVal& A, const FVal& B) { if (A.IsNumber() && B.IsNumber()) return A.Number <= B.Number; const int32 C = Compare(A, B); return C == -1 || C == 0; }
	inline bool Ge(const FVal& A, const FVal& B) { if (A.IsNumber() && B.IsNumber()) return A.Number >= B.Number; const int32 C = Compare(A, B); return C == 1 || C == 0; }
	inline bool Lt(const FVal& A, double B) { return Num(A) < B; }
	inline bool Gt(const FVal& A, double B) { return Num(A) > B; }
	inline bool Le(const FVal& A, double B) { return Num(A) <= B; }
	inline bool Ge(const FVal& A, double B) { return Num(A) >= B; }
	inline bool Lt(double A, const FVal& B) { return A < Num(B); }
	inline bool Gt(double A, const FVal& B) { return A > Num(B); }
	inline bool Le(double A, const FVal& B) { return A <= Num(B); }
	inline bool Ge(double A, const FVal& B) { return A >= Num(B); }

	FVal AddOf(const FVal& A, const FVal& B);
	inline FVal Add(const FVal& A, const FVal& B) { return A.IsNumber() && B.IsNumber() ? FVal(A.Number + B.Number) : AddOf(A, B); }
	FVal Cat(std::initializer_list<FVal> Parts);
	inline double Mod(double A, double B) { return FMath::Fmod(A, B); }
	double JsRound(double Number);
	double JsMax(std::initializer_list<double> Numbers);
	double JsMin(std::initializer_list<double> Numbers);
	double JsHypot(std::initializer_list<double> Numbers);
	double JsMaxOf(const TArray<FVal>& Numbers);
	double JsMinOf(const TArray<FVal>& Numbers);
	double JsHypotOf(const TArray<FVal>& Numbers);

	FVal Get(const FVal& From, FStr* Key);
	FVal Get(const FVal& From, const FVal& Key);
	inline FVal GetAt(const FVal& From, const FVal& Key) { return Get(From, Key); }
	FVal GetAt(const FVal& From, double Place);
	double LenN(const FVal& Of);
	FVal Put(const FVal& Into, FStr* Key, const FVal& Value);
	FVal Put(const FVal& Into, const FVal& Key, const FVal& Value);
	bool Del(const FVal& From, FStr* Key);
	bool Del(const FVal& From, const FVal& Key);
	bool Has(const FVal& In, const FVal& Key);
	double Step(FVal& Value, int32 By, bool bNew);
	double StepAt(const FVal& Of, FStr* Key, int32 By, bool bNew);
	double StepAt(const FVal& Of, const FVal& Key, int32 By, bool bNew);

	FVal Call(const FVal& Function, const FVal* Args, int32 Num);
	inline FVal Call(const FVal& Function, std::initializer_list<FVal> Args) { return Call(Function, Args.begin(), (int32)Args.size()); }
	inline FVal Call(const FVal& Function, const TArray<FVal>& Args) { return Call(Function, Args.GetData(), Args.Num()); }
	inline FVal Do(FCode Code, std::initializer_list<FVal> Args) { return Code(FCall{Args.begin(), (int32)Args.size(), nullptr, nullptr}); }
	inline FVal Do(FCode Code, const TArray<FVal>& Args) { return Code(FCall{Args.GetData(), Args.Num(), nullptr, nullptr}); }
	FVal Send(const FVal& To, FStr* Method, const FVal* Args, int32 Num);
	inline FVal Send(const FVal& To, FStr* Method, std::initializer_list<FVal> Args) { return Send(To, Method, Args.begin(), (int32)Args.size()); }
	inline FVal Send(const FVal& To, FStr* Method, const TArray<FVal>& Args) { return Send(To, Method, Args.GetData(), Args.Num()); }
	bool CanSend(const FVal& To, FStr* Method);

	inline FEnvPtr NewEnv(FEnv* Up, int32 Num) { return FEnvPtr(FEnv::Make(Up, Num)); }
	FEnvPtr CopyEnv(FEnv* Env);
	inline FVal Fn(FCode Code, FEnv* Env) { return FVal(new FFunc(Code, Env)); }
	FVal Native(TFunction<FVal(const FCall&)> Body);

	struct FPair { FStr* Key; FVal Value; };
	inline FVal NewObj() { return FVal(new FObj()); }
	inline FVal NewArr() { return FVal(new FArr()); }
	FVal Obj(std::initializer_list<FPair> Pairs);
	FVal Arr(std::initializer_list<FVal> Items);
	FVal ArrOf(TArray<FVal> Items);
	/** The elements of anything that a loop can go through. */
	void Unroll(const FVal& From, TArray<FVal>& Out);
	void SpreadInto(FObj& Into, const FVal& From);

	struct FArrB
	{
		TArray<FVal> Items;
		FArrB& Add(const FVal& Value) { Items.Add(Value); return *this; }
		FArrB& Spread(const FVal& From) { Unroll(From, Items); return *this; }
		FVal End() { return ArrOf(MoveTemp(Items)); }
		const TArray<FVal>& List() const { return Items; }
	};
	struct FObjB
	{
		TRef<FObj> Made = new FObj();
		FObjB& Set(FStr* Key, const FVal& Value) { Made->Set(Key, Value); return *this; }
		FObjB& SetAt(const FVal& Key, const FVal& Value) { Put(FVal(Made.Get()), Key, Value); return *this; }
		FObjB& Spread(const FVal& From) { SpreadInto(*Made, From); return *this; }
		FVal End() { return FVal(Made.Get()); }
	};

	/** The value itself if it is an array, else an array of its elements. */
	FVal AsList(const FVal& From);
	FVal ItemAt(const FVal& List, int32 Place);
	FVal Slice(const FVal& List, int32 From);
	FVal Rest(const FCall& C, int32 From);
	FVal Omit(const FVal& From, std::initializer_list<FStr*> Keys);

	FVal Keys(const FVal& Of);
	FVal Values(const FVal& Of);
	FVal Entries(const FVal& Of);
	FVal FromEntries(const FVal& Pairs);
	FVal AssignAll(const FVal* Args, int32 Num);
	inline FVal AssignAll(std::initializer_list<FVal> Args) { return AssignAll(Args.begin(), (int32)Args.size()); }
	inline FVal AssignAll(const TArray<FVal>& Args) { return AssignAll(Args.GetData(), Args.Num()); }
	inline FVal Freeze(const FVal& Value) { return Value; }
	inline bool IsArr(const FVal& Value) { return Value.Is(EKind::Array); }
	FVal ArrayFrom(const FVal& From, const FVal& Each = FVal());
	inline bool IsFinite(const FVal& Value) { return Value.IsNumber() && FMath::IsFinite(Value.Number); }
	inline bool IsNaN(const FVal& Value) { return Value.IsNumber() && Value.Number != Value.Number; }
	inline bool IsInteger(const FVal& Value) { return IsFinite(Value) && FMath::FloorToDouble(Value.Number) == Value.Number; }
	inline bool IsSafeInteger(const FVal& Value) { return IsInteger(Value) && FMath::Abs(Value.Number) <= 9007199254740991.; }
	FVal JsonParse(const FVal& Text);
	FVal JsonText(const FVal& Value, const FVal& Replacer = FVal(), const FVal& Space = FVal());
	FVal TextOfCodes(const TArray<FVal>& Codes);
	inline FVal TextOfCodes(std::initializer_list<FVal> Codes) { return TextOfCodes(TArray<FVal>(Codes)); }
	FVal DeepCopy(const FVal& Value);
	FVal FunctionOf(FStr* Space, FStr* Name);

	FVal NewMap(const FVal& From);
	FVal NewSet(const FVal& From);
	FVal NewWeakMap(const FVal& From);
	inline FVal NewWeakSet(const FVal& From) { return NewWeakMap(From); }
	/** new X(...) for everything that the window brings. */
	FVal New(FStr* Name, const FVal* Args, int32 Num);
	inline FVal New(FStr* Name, std::initializer_list<FVal> Args) { return New(Name, Args.begin(), (int32)Args.size()); }
	inline FVal New(FStr* Name, const TArray<FVal>& Args) { return New(Name, Args.GetData(), Args.Num()); }

	double DateNow();
	/** The time of day in milliseconds, where a test has one of its own. */
	TOptional<double>& OwnDate();
	/** From 0 up to 1. A test can give a seed and gets the same numbers every time. */
	double RandomNow();
	void SeedRandom(uint32 Seed);
	double PerformanceNow();
	FVal LogError(std::initializer_list<FVal> Args);
	FVal LogLine(std::initializer_list<FVal> Args);

	/** The window answers at once, so there is nothing to wait for. */
	inline FVal Await(const FVal& Value) { return Value; }
	inline FVal AwaitAll(const FVal& List) { return List; }

	/** for (const x of From) */
	struct FIter
	{
		FVal From, Value;
		int32 At = 0;
		explicit FIter(const FVal& InFrom);
		bool Next();
	};
	/** for (const key in From) */
	struct FKeyIter
	{
		FVal List, Value;
		int32 At = 0;
		explicit FKeyIter(const FVal& From) : List(Keys(From)) {}
		bool Next() { FArr* A = List.Arr(); if (At >= A->Items.Num()) return false; Value = A->Items[At++]; return true; }
	};
	template <typename T>
	struct FFinally
	{
		T Work;
		explicit FFinally(T InWork) : Work(MoveTemp(InWork)) {}
		~FFinally() { Work(); }
	};

	// ---- regular expressions, ESGRegex.cpp ----
	struct FPattern;
	struct FRegex final : FBox
	{
		TSharedPtr<FPattern> Pattern;
		bool bGlobal = false;
		int32 LastIndex = 0;

		FRegex() : FBox(EKind::Regex) {}
		/** Finds a match at or after a place. Out holds start and end of the match and of each group, -1 if a group is not in it. */
		bool Match(FStringView In, int32 From, TArray<int32>& Out) const;
	};
	FVal MakeRegex(FStringView Pattern, FStringView Flags);
	FVal RegexSend(FRegex& Regex, FStr* Method, const FCall& C);

	// ---- memory, ESGValue.cpp ----
	/** Finds circles that nobody holds any more. Call it only while no function of the script runs. */
	int32 Collect(bool bAll);
	void CollectIfNeeded();
	int32 LiveBoxes();
}
