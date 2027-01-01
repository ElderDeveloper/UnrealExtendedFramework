// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLMapping.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLJobs.h"
#include "ESQLRowRef.h"
#include "ESQLText.h"
#include "Engine/EngineTypes.h"
#include "GameplayTagContainer.h"
#include "HAL/MemoryBase.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "Tests/ESQLTestProperty.h"
#include "UObject/EnumProperty.h"
#include "UObject/Package.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

// Every value reaches a struct exactly or as an error, for edge values and for random nested structs through real SQLite.
// Pass -ESQLSeed= and -ESQLScale= for other or longer runs.
namespace ESQL::StressMapping
{
	static int32 Argument(const TCHAR* Name, int32 Default)
	{
		FParse::Value(FCommandLine::Get(), Name, Default);
		return Default;
	}

	static UScriptStruct* MakeStruct(TFunctionRef<void(UScriptStruct*)> Fill)
	{
		auto* Type = NewObject<UScriptStruct>(GetTransientPackage(), NAME_None, RF_Transient);
		Fill(Type);
		Type->Bind();
		Type->StaticLink(true);
		return Type;
	}

	enum class EKind : uint8
	{
		Int8, Int16, Int32, Int64, UInt8, UInt16, UInt32, UInt64, Float, Double, Bool, String, Name, Text, Enum, Path, Cell,
		Simple, // Kinds above can be elements and members.
		Bytes = Simple, Array, Set, Map, Struct, Count
	};

	static FProperty* MakeProperty(EKind Kind, FFieldVariant Owner, FName Name)
	{
		const auto Struct = [&](UScriptStruct* Type)
		{
			auto* Property = ESQL::NewTestProperty<FStructProperty>(Owner, Name);
			Property->Struct = Type;
			return Property;
		};
		switch (Kind)
		{
		case EKind::Int8: return ESQL::NewTestProperty<FInt8Property>(Owner, Name);
		case EKind::Int16: return ESQL::NewTestProperty<FInt16Property>(Owner, Name);
		case EKind::Int32: return ESQL::NewTestProperty<FIntProperty>(Owner, Name);
		case EKind::Int64: return ESQL::NewTestProperty<FInt64Property>(Owner, Name);
		case EKind::UInt8: return ESQL::NewTestProperty<FByteProperty>(Owner, Name);
		case EKind::UInt16: return ESQL::NewTestProperty<FUInt16Property>(Owner, Name);
		case EKind::UInt32: return ESQL::NewTestProperty<FUInt32Property>(Owner, Name);
		case EKind::UInt64: return ESQL::NewTestProperty<FUInt64Property>(Owner, Name);
		case EKind::Float: return ESQL::NewTestProperty<FFloatProperty>(Owner, Name);
		case EKind::Double: return ESQL::NewTestProperty<FDoubleProperty>(Owner, Name);
		case EKind::Bool:
		{
			auto* Property = ESQL::NewTestProperty<FBoolProperty>(Owner, Name);
			Property->SetBoolSize(sizeof(bool), true);
			return Property;
		}
		case EKind::String: return ESQL::NewTestProperty<FStrProperty>(Owner, Name);
		case EKind::Name: return ESQL::NewTestProperty<FNameProperty>(Owner, Name);
		case EKind::Text: return ESQL::NewTestProperty<FTextProperty>(Owner, Name);
		case EKind::Enum:
		{
			auto* Property = ESQL::NewTestProperty<FEnumProperty>(Owner, Name);
			Property->AddCppProperty(ESQL::NewTestProperty<FByteProperty>(Property, TEXT("Underlying")));
			Property->SetEnum(StaticEnum<EESQLType>());
			return Property;
		}
		case EKind::Path: return Struct(TBaseStructure<FSoftObjectPath>::Get());
		case EKind::Cell: return Struct(FESQLValue::StaticStruct());
		default: return nullptr;
		}
	}

	struct FEdge { FESQLValue Value; FString Label; };

	static TArray<FEdge> Edges()
	{
		TArray<FEdge> Result;
		for (const int64 Base : {int64(0), int64(1) << 7, int64(1) << 8, int64(1) << 15, int64(1) << 16, int64(1) << 24, int64(1) << 31,
			int64(1) << 32, int64(1) << 53, int64(1) << 60})
			for (const int64 Delta : {-1, 0, 1})
				for (const int64 Sign : {1, -1})
				{
					const int64 Number = Sign * (Base + Delta);
					Result.Add({FESQLValue::Integer(Number), LexToString(Number)});
				}
		for (const int64 Number : {MIN_int64, MIN_int64 + 1, MAX_int64, MAX_int64 - 1}) Result.Add({FESQLValue::Integer(Number), LexToString(Number)});
		for (const double Number : {0., .5, -.5, 1e-300, 1e300, 1e39, -1e39, double(MAX_flt), 9007199254740993., 1. / 3, 2., 255., -1.,
			std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
			Result.Add({FESQLValue::Real(Number), FString::Printf(TEXT("real %.17g"), Number)});
		for (const TCHAR* Text : {TEXT(""), TEXT("0"), TEXT("7"), TEXT("true"), TEXT("Integer"), TEXT("Nonsense"), TEXT("None")})
			Result.Add({FESQLValue::Text(Text), FString::Printf(TEXT("text '%s'"), Text)});
		Result.Add({FESQLValue::Null(), TEXT("NULL")});
		Result.Add({FESQLValue::Blob({1, 0, 255}), TEXT("blob")});
		return Result;
	}

	// The value a property holds, compared with the cell it was read from. Only text and names keep their own spelling.
	static bool Holds(const FProperty* Property, const void* Data, const FESQLValue& Cell)
	{
		if (const auto* Bool = CastField<FBoolProperty>(Property)) return Cell.Type == EESQLType::Integer && Cell.IntegerValue == int64(Bool->GetPropertyValue(Data));
		if (const auto* Number = CastField<FNumericProperty>(Property))
		{
			if (Number->IsFloatingPoint())
			{
				const double Got = Number->GetFloatingPointPropertyValue(Data);
				if (Cell.Type == EESQLType::Integer)
					return Got >= -9223372036854775808.0 && Got < 9223372036854775808.0 && int64(Got) == Cell.IntegerValue;
				return Cell.Type == EESQLType::Real && Got == (Property->IsA<FFloatProperty>() ? double(float(Cell.RealValue)) : Cell.RealValue);
			}
			if (Cell.Type != EESQLType::Integer) return false;
			if (Property->IsA<FUInt64Property>()) return Cell.IntegerValue >= 0 && Number->GetUnsignedIntPropertyValue(Data) == uint64(Cell.IntegerValue);
			return Number->GetSignedIntPropertyValue(Data) == Cell.IntegerValue;
		}
		if (const auto* Enum = CastField<FEnumProperty>(Property))
		{
			const int64 Got = Enum->GetUnderlyingProperty()->GetSignedIntPropertyValue(Data);
			return Cell.Type == EESQLType::Integer ? Got == Cell.IntegerValue : Cell.Type == EESQLType::Text &&
				Enum->GetEnum()->GetNameStringByValue(Got) == Cell.TextValue;
		}
		return true;
	}

	// Fills one property with a random value that SQL can represent.
	struct FFill
	{
		FRandomStream& Random;
		int32 Unique = 0;

		int64 Wide() { return int64((uint64(Random.GetUnsignedInt()) << 32 | Random.GetUnsignedInt()) >> Random.RandRange(0, 63)) * (Random.RandRange(0, 1) ? 1 : -1); }

		double Real()
		{
			switch (Random.RandRange(0, 3))
			{
			case 0: return Random.RandRange(-1000, 1000);
			case 1: return Random.FRandRange(-1.f, 1.f);
			case 2: return FMath::Pow(10., Random.RandRange(-30, 30)) * Random.GetFraction();
			default: return double(Wide());
			}
		}

		FString String()
		{
			static const TCHAR* Parts[] = {TEXT("iron"), TEXT("\""), TEXT("\\"), TEXT("\n"), TEXT("\t"), TEXT(" "), TEXT("{\"a\":1}"), TEXT("[1]"), TEXT("null"),
				TEXT("\u015F"), TEXT("\u2605"), TEXT("\U0001F600"), TEXT("LOCTEXT"), TEXT("'"), TEXT("%s"), TEXT("7"), TEXT("/"), TEXT("\x7F")};
			FString Result;
			for (int32 I = Random.RandRange(0, 5); I > 0; --I) Result += Parts[Random.RandRange(0, UE_ARRAY_COUNT(Parts) - 1)];
			return Result;
		}

		FESQLValue Cell()
		{
			switch (Random.RandRange(0, 4))
			{
			case 0: return FESQLValue::Integer(Wide());
			case 1: return FESQLValue::Real(Real());
			case 2: return FESQLValue::Text(String());
			case 3:
			{
				TArray<uint8> Bytes;
				for (int32 I = Random.RandRange(0, 6); I > 0; --I) Bytes.Add(uint8(Random.RandRange(0, 255)));
				return FESQLValue::Blob(MoveTemp(Bytes));
			}
			default: return FESQLValue::Null();
			}
		}

		void Fill(FProperty* Property, void* Data, bool bKey = false)
		{
			if (const auto* Bool = CastField<FBoolProperty>(Property)) Bool->SetPropertyValue(Data, Random.RandRange(0, 1) != 0);
			else if (const auto* Enum = CastField<FEnumProperty>(Property))
				Enum->GetUnderlyingProperty()->SetIntPropertyValue(Data, int64(Random.RandRange(0, 4)));
			else if (const auto* Number = CastField<FNumericProperty>(Property))
			{
				if (Number->IsFloatingPoint())
				{
					double Value = Real();
					if (Property->IsA<FFloatProperty>()) Value = float(FMath::Clamp(Value, -double(MAX_flt), double(MAX_flt)));
					Number->SetFloatingPointPropertyValue(Data, Value);
				}
				else
				{
					const int32 Bits = Number->GetElementSize() * 8;
					const bool bUnsigned = Property->IsA<FByteProperty>() || Property->IsA<FUInt16Property>() || Property->IsA<FUInt32Property>() || Property->IsA<FUInt64Property>();
					int64 Value = Wide();
					if (bUnsigned) Value = Bits == 64 ? Value & MAX_int64 : Value & ((int64(1) << Bits) - 1);
					else if (Bits < 64) Value = Value % (int64(1) << (Bits - 1));
					Number->SetIntPropertyValue(Data, Value);
				}
			}
			else if (Property->IsA<FStrProperty>()) *static_cast<FString*>(Data) = String() + (bKey ? FString::FromInt(++Unique) : FString());
			else if (Property->IsA<FNameProperty>()) *static_cast<FName*>(Data) = FName(*FString::Printf(TEXT("Tag_%c%d"), 'a' + Random.RandRange(0, 25), bKey ? ++Unique : Random.RandRange(0, 9)));
			else if (Property->IsA<FTextProperty>())
			{
				auto& Text = *static_cast<FText*>(Data);
				switch (Random.RandRange(0, 4))
				{
				case 0: Text = FText::FromString(String()); break;
				case 1: Text = FText::AsCultureInvariant(String()); break;
				case 2: Text = FText::AsLocalizable_Advanced(TEXT("Stress"), *FString::FromInt(Random.RandRange(0, 1 << 30)), *(TEXT("x") + String())); break;
				case 3: Text = FText::FromStringTable(TEXT("ESQLStressTable"), TEXT("sword")); break;
				default: Text = FText::AsNumber(Random.RandRange(0, 99999)); break;
				}
			}
			else if (auto* Array = CastField<FArrayProperty>(Property))
			{
				FScriptArrayHelper Helper(Array, Data);
				Helper.EmptyAndAddValues(Random.RandRange(0, 4));
				for (int32 I = 0; I < Helper.Num(); ++I) Fill(Array->Inner, Helper.GetRawPtr(I));
			}
			else if (auto* Set = CastField<FSetProperty>(Property))
			{
				FScriptSetHelper Helper(Set, Data);
				Helper.EmptyElements();
				for (int32 I = Random.RandRange(0, 4); I > 0; --I)
				{
					FDefaultConstructedPropertyElement Element(Set->ElementProp);
					Fill(Set->ElementProp, Element.GetObjAddress(), true);
					Helper.AddElement(Element.GetObjAddress());
				}
			}
			else if (auto* Map = CastField<FMapProperty>(Property))
			{
				FScriptMapHelper Helper(Map, Data);
				Helper.EmptyValues();
				for (int32 I = Random.RandRange(0, 4); I > 0; --I)
				{
					FDefaultConstructedPropertyElement Key(Map->KeyProp), Value(Map->ValueProp);
					Fill(Map->KeyProp, Key.GetObjAddress(), true);
					Fill(Map->ValueProp, Value.GetObjAddress());
					Helper.AddPair(Key.GetObjAddress(), Value.GetObjAddress());
				}
			}
			else if (const auto* Struct = CastField<FStructProperty>(Property))
			{
				if (Struct->Struct == FESQLValue::StaticStruct()) *static_cast<FESQLValue*>(Data) = Cell();
				else if (Struct->Struct == TBaseStructure<FSoftObjectPath>::Get())
					*static_cast<FSoftObjectPath*>(Data) = Random.RandRange(0, 3) ? FSoftObjectPath(FString::Printf(TEXT("/Game/Items/Item_%d.Item_%d"), Unique % 7, Unique % 7)) : FSoftObjectPath();
				else for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It) Fill(*It, It->ContainerPtrToValuePtr<void>(Data));
			}
		}
	};

	// Reports go through consoles that know only their own code page.
	static FString Printable(FString Text)
	{
		for (TCHAR& Ch : Text) if (Ch < 32 || Ch > 126) Ch = '?';
		return Text.Left(400);
	}

	static UScriptStruct* RandomStruct(FRandomStream& Random, int32 Depth)
	{
		return MakeStruct([&](UScriptStruct* Type)
		{
			const auto Simple = [&]{ return EKind(Random.RandRange(0, int32(EKind::Simple) - 1)); };
			for (int32 I = Random.RandRange(1, 7); I > 0; --I)
			{
				const FName Name(*FString::Printf(TEXT("Field%c%c"), 'A' + I, 'a' + Random.RandRange(0, 25)));
				const EKind Kind = EKind(Random.RandRange(0, int32(EKind::Count) - 1));
				FProperty* Property = nullptr;
				if (Kind < EKind::Simple) Property = MakeProperty(Kind, Type, Name);
				else if (Kind == EKind::Bytes || Kind == EKind::Array)
				{
					auto* Array = ESQL::NewTestProperty<FArrayProperty>(Type, Name);
					if (Kind == EKind::Array && Depth > 0 && Random.RandRange(0, 1))
					{
						auto* Inner = ESQL::NewTestProperty<FStructProperty>(Array, TEXT("Inner"));
						Inner->Struct = RandomStruct(Random, Depth - 1);
						Array->AddCppProperty(Inner);
					}
					else Array->AddCppProperty(MakeProperty(Kind == EKind::Bytes ? EKind::UInt8 : Simple(), Array, TEXT("Inner")));
					Property = Array;
				}
				else if (Kind == EKind::Set || Kind == EKind::Map)
				{
					static const EKind Keys[] = {EKind::Int32, EKind::Int64, EKind::String, EKind::Name, EKind::UInt8};
					const EKind Key = Keys[Random.RandRange(0, UE_ARRAY_COUNT(Keys) - 1)];
					const auto Hashed = [&](FFieldVariant Owner, FName Part)
					{
						auto* Element = MakeProperty(Key, Owner, Part);
						Element->SetPropertyFlags(CPF_HasGetValueTypeHash);
						return Element;
					};
					if (Kind == EKind::Set)
					{
						auto* Set = ESQL::NewTestProperty<FSetProperty>(Type, Name);
						Set->AddCppProperty(Hashed(Set, TEXT("Element")));
						Property = Set;
					}
					else
					{
						auto* Map = ESQL::NewTestProperty<FMapProperty>(Type, Name);
						Map->AddCppProperty(Hashed(Map, TEXT("Key")));
						Map->AddCppProperty(MakeProperty(Simple(), Map, TEXT("Value")));
						Property = Map;
					}
				}
				else if (Depth > 0)
				{
					auto* Struct = ESQL::NewTestProperty<FStructProperty>(Type, Name);
					Struct->Struct = RandomStruct(Random, Depth - 1);
					Property = Struct;
				}
				else Property = MakeProperty(EKind::Int32, Type, Name);
				Type->AddCppProperty(Property);
			}
		});
	}

	// Counts allocations of the game thread. Every block still belongs to the wrapped allocator.
	class FAllocationCount final : public FMalloc
	{
	public:
		static FAllocationCount& Get()
		{
			// Another thread can still be inside a call when counting stops, so this is never destroyed.
			static FAllocationCount* Instance = new FAllocationCount;
			return *Instance;
		}
		void Start() { Calls = 0; Inner = UE::Private::GMalloc; UE::Private::GMalloc = this; }
		int64 Stop() { UE::Private::GMalloc = Inner; return Calls; }
		virtual void* Malloc(SIZE_T Size, uint32 Alignment) override { Note(); return Inner->Malloc(Size, Alignment); }
		virtual void* TryMalloc(SIZE_T Size, uint32 Alignment) override { Note(); return Inner->TryMalloc(Size, Alignment); }
		virtual void* Realloc(void* Block, SIZE_T Size, uint32 Alignment) override { Note(); return Inner->Realloc(Block, Size, Alignment); }
		virtual void* TryRealloc(void* Block, SIZE_T Size, uint32 Alignment) override { Note(); return Inner->TryRealloc(Block, Size, Alignment); }
		virtual void* MallocZeroed(SIZE_T Size, uint32 Alignment) override { Note(); return Inner->MallocZeroed(Size, Alignment); }
		virtual void* TryMallocZeroed(SIZE_T Size, uint32 Alignment) override { Note(); return Inner->TryMallocZeroed(Size, Alignment); }
		virtual void Free(void* Block) override { Inner->Free(Block); }
		virtual SIZE_T QuantizeSize(SIZE_T Count, uint32 Alignment) override { return Inner->QuantizeSize(Count, Alignment); }
		virtual bool GetAllocationSize(void* Block, SIZE_T& Size) override { return Inner->GetAllocationSize(Block, Size); }
		virtual void Trim(bool bThreads) override { Inner->Trim(bThreads); }
		virtual void SetupTLSCachesOnCurrentThread() override { Inner->SetupTLSCachesOnCurrentThread(); }
		virtual void MarkTLSCachesAsUsedOnCurrentThread() override { Inner->MarkTLSCachesAsUsedOnCurrentThread(); }
		virtual void MarkTLSCachesAsUnusedOnCurrentThread() override { Inner->MarkTLSCachesAsUnusedOnCurrentThread(); }
		virtual void ClearAndDisableTLSCachesOnCurrentThread() override { Inner->ClearAndDisableTLSCachesOnCurrentThread(); }
		virtual void UpdateStats() override { Inner->UpdateStats(); }
		virtual void GetAllocatorStats(FGenericMemoryStats& Stats) override { Inner->GetAllocatorStats(Stats); }
		virtual bool IsInternallyThreadSafe() const override { return Inner->IsInternallyThreadSafe(); }
		virtual bool ValidateHeap() override { return Inner->ValidateHeap(); }
		virtual const TCHAR* GetDescriptiveName() override { return Inner->GetDescriptiveName(); }

	private:
		void Note() { if (IsInGameThread()) ++Calls; }
		FMalloc* Inner = nullptr;
		int64 Calls = 0;
	};

	struct FTable
	{
		FTable()
		{
			FStringTableRef Entries = FStringTable::NewStringTable();
			Entries->SetNamespace(TEXT("ESQLStress"));
#if WITH_EDITORONLY_DATA && (ENGINE_MAJOR_VERSION > 5 || ENGINE_MINOR_VERSION >= 8)
			Entries->SetSourceString(TEXT("sword"), TEXT("Iron Sword"), FString());
#else
			Entries->SetSourceString(TEXT("sword"), TEXT("Iron Sword"));
#endif
			FStringTableRegistry::Get().RegisterStringTable(TEXT("ESQLStressTable"), MoveTemp(Entries));
		}
		~FTable() { FStringTableRegistry::Get().UnregisterStringTable(TEXT("ESQLStressTable")); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressMappingEdges, "UnrealExtendedSQL.Stress.Mapping.ExactOrError",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressMappingEdges::RunTest(const FString&)
{
	using namespace ESQL::StressMapping;
	int32 Exact = 0, Refused = 0;
	for (int32 K = 0; K <= int32(EKind::Enum); ++K)
	{
		auto* Type = MakeStruct([K](UScriptStruct* S){ S->AddCppProperty(MakeProperty(EKind(K), S, TEXT("Value"))); });
		const auto* Property = Type->FindPropertyByName(TEXT("Value"));
		TArray<FString> Changed;
		for (const auto& Edge : Edges())
		{
			FESQLRecord Row;
			Row.Columns = {TEXT("value")};
			Row.Values = {Edge.Value};
			FStructOnScope Memory(Type);
			FString Error;
			if (!UESQLMapping::ReadRecord(Row, Type, Memory.GetStructMemory(), Error)) { ++Refused; continue; }
			++Exact;
			if (!Holds(Property, Property->ContainerPtrToValuePtr<void>(Memory.GetStructMemory()), Edge.Value)) Changed.Add(Edge.Label);
		}
		TestTrue(FString::Printf(TEXT("%s keeps every value it accepts. It changed %d: %s"), *Property->GetClass()->GetName(), Changed.Num(),
			*FString::Join(Changed, TEXT(", ")).Left(300)), Changed.IsEmpty());
	}
	AddInfo(FString::Printf(TEXT("%d conversions exact, %d refused."), Exact, Refused));

	// An untyped cell cannot carry the warning that JSON already rounded its number.
	FESQLRecord Row;
	Row.Columns = {TEXT("parts")};
	FESQLKey Key;
	FString Error;
	for (const TCHAR* Number : {TEXT("9007199254740993"), TEXT("-9007199254740993"), TEXT("9223372036854775807")})
	{
		Row.Values = {FESQLValue::Text(FString::Printf(TEXT("[%s]"), Number))};
		TestTrue(FString(TEXT("JSON number ")) + Number, !UESQLMapping::Read(Row, Key, Error) ||
			(Key.Parts.Num() == 1 && Key.Parts[0].Type == EESQLType::Integer && LexToString(Key.Parts[0].IntegerValue) == Number));
	}
	Row.Values = {FESQLValue::Text(TEXT("[9007199254740991,1e300,0.5]"))};
	TestTrue(TEXT("Exact JSON numbers still pass"), UESQLMapping::Read(Row, Key, Error) && Key.Parts.Num() == 3 &&
		Key.Parts[0] == FESQLValue::Integer(9007199254740991) && Key.Parts[1] == FESQLValue::Real(1e300) && Key.Parts[2] == FESQLValue::Real(.5));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressMappingText, "UnrealExtendedSQL.Stress.Mapping.TextIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressMappingText::RunTest(const FString&)
{
	using namespace ESQL::StressMapping;
	const FTable Table;
	const TArray<FText> Texts = {FText::FromStringTable(TEXT("ESQLStressTable"), TEXT("sword")),
		FText::Format(NSLOCTEXT("ESQLStress", "Coins", "{0} coins"), 5), FText::AsNumber(1234567), FText::AsPercent(.25),
		NSLOCTEXT("ESQLStress", "Key", "A \"quoted\" name"), FText::AsCultureInvariant(TEXT("line\nbreak \\ (x)")),
		FText::FromString(TEXT("LOCTEXT is a macro")), FText::FromString(TEXT("NOTE(1): plain")), FText::FromString(TEXT("NSLOCTEXT(typed by a player")),
		FText::FromString(TEXT("INVTEXT(\"typed\")")), FText::FromString(TEXT("plain")), FText::GetEmpty()};
	for (const FText& Text : Texts)
	{
		FText Back;
		const auto Cell = UESQLText::SerializeSQLText(Text);
		const bool bRead = UESQLText::ReadSQLText(Cell, Back);
		TestTrue(FString::Printf(TEXT("'%s' survives as %s, got '%s'"), *Text.ToString(), *Cell.TextValue, bRead ? *Back.ToString() : TEXT("nothing")),
			bRead && Back.ToString().Equals(Text.ToString()));
	}
	FText Back;
	FName Id;
	FTextKey Key;
	UESQLText::ReadSQLText(UESQLText::SerializeSQLText(Texts[0]), Back);
	TestTrue(TEXT("String table text keeps its entry, so it can still be translated"), FTextInspector::GetTableIdAndKey(Back, Id, Key) &&
		Id == TEXT("ESQLStressTable") && Key.ToString() == TEXT("sword"));
	for (const TCHAR* Broken : {TEXT("NSLOCTEXT(\"a\", \"b\", \"c\""), TEXT("INVTEXT(\"a\") more"), TEXT("LOCTABLE(\"ESQLStressTable\", ")})
		TestFalse(FString(TEXT("An error, not text for the player: ")) + Broken, UESQLText::ReadSQLText(FESQLValue::Text(Broken), Back));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressMappingDepth, "UnrealExtendedSQL.Stress.Mapping.HostileDepth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressMappingDepth::RunTest(const FString&)
{
	using namespace ESQL::StressMapping;
	// A save or a host can hold any text. Freeing JSON of a few hundred thousand levels overflows the stack,
	// so this uses a depth that every build survives and checks that nothing was built from it.
	constexpr int32 Levels = 5000;
	FESQLRecord Row;
	Row.Columns = {TEXT("parts")};
	Row.Values = {FESQLValue::Text(FString::ChrN(Levels, '[') + FString::ChrN(Levels, ']'))};
	FESQLKey Key;
	FString Error;
	auto& Counter = FAllocationCount::Get();
	Counter.Start();
	const bool bRead = UESQLMapping::Read(Row, Key, Error);
	const int64 Calls = Counter.Stop();
	TestTrue(FString::Printf(TEXT("Refused before it is parsed, with %lld allocations"), Calls), !bRead && Calls < Levels / 10);
	FString Macro;
	for (int32 I = 0; I < Levels; ++I) Macro += TEXT("LOCGEN_TOUPPER(");
	FText Text;
	TestFalse(TEXT("A nested text macro is refused"), UESQLText::ReadSQLText(FESQLValue::Text(Macro + TEXT("\"a\"") + FString::ChrN(Levels, ')')), Text));
	Row.Values = {FESQLValue::Text(TEXT("[\"[[[[ \\\" {{{{\",7]"))};
	TestTrue(TEXT("Brackets inside strings do not count"), UESQLMapping::Read(Row, Key, Error) && Key.Parts.Num() == 2 && Key.Parts[0].TextValue == TEXT("[[[[ \" {{{{"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressMappingTags, "UnrealExtendedSQL.Stress.Mapping.TagContainers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressMappingTags::RunTest(const FString&)
{
	using namespace ESQL::StressMapping;
	// The plugin registers this tag itself.
	const auto Child = FGameplayTag::RequestGameplayTag(TEXT("Extended.SQL.Ready"), false);
	auto* Type = MakeStruct([](UScriptStruct* S)
	{
		auto* Tags = ESQL::NewTestProperty<FStructProperty>(S, TEXT("Tags"));
		Tags->Struct = FGameplayTagContainer::StaticStruct();
		S->AddCppProperty(Tags);
	});
	const auto* Property = Type->FindPropertyByName(TEXT("Tags"));
	FStructOnScope Source(Type), Target(Type);
	auto& Written = *Property->ContainerPtrToValuePtr<FGameplayTagContainer>(Source.GetStructMemory());
	Written.AddTag(Child);
	TMap<FString, FESQLValue> Cells;
	FString Error;
	FESQLRecord Row;
	if (!TestTrue(TEXT("Bind"), Child.IsValid() && UESQLMapping::BindRecord(Type, Source.GetStructMemory(), Cells, Error))) return false;
	for (const auto& Pair : Cells) { Row.Columns.Add(Pair.Key); Row.Values.Add(Pair.Value); }
	if (!TestTrue(TEXT("Read"), UESQLMapping::ReadRecord(Row, Type, Target.GetStructMemory(), Error))) return false;
	const auto& Read = *Property->ContainerPtrToValuePtr<FGameplayTagContainer>(Target.GetStructMemory());
	TestTrue(TEXT("Exact tag"), Read.HasTagExact(Child) && Read.Num() == 1);
	TestTrue(TEXT("A parent tag matches as it did before the save"), Written.HasTag(Child.RequestDirectParent()) && Read.HasTag(Child.RequestDirectParent()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressMappingRandom, "UnrealExtendedSQL.Stress.Mapping.RandomStructs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressMappingRandom::RunTest(const FString&)
{
	using namespace ESQL::StressMapping;
	const int32 Seed = Argument(TEXT("ESQLSeed="), 20261223), Scale = Argument(TEXT("ESQLScale="), 1);
	const FTable Table;
	FESQLProfile Profile;
	Profile.Id = TEXT("mapping");
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	ON_SCOPE_EXIT { Session->Close(); };
	int32 Fields = 0;
	for (int32 Step = 0; Step < 300 * Scale; ++Step)
	{
		FRandomStream Random(Seed + Step);
		auto* Type = RandomStruct(Random, 2);
		FFill Filler{Random};
		for (int32 Value = 0; Value < 3; ++Value)
		{
			FStructOnScope Source(Type), Target(Type);
			for (TFieldIterator<FProperty> It(Type); It; ++It) Filler.Fill(*It, It->ContainerPtrToValuePtr<void>(Source.GetStructMemory()));
			const FString Where = FString::Printf(TEXT("Seed %d, step %d, value %d: "), Seed, Step, Value);
			FString Error;
			FESQLStatement Echo;
			if (!TestTrue(Where + TEXT("bind. ") + Error, UESQLMapping::BindRecord(Type, Source.GetStructMemory(), Echo.Parameters, Error)))
			{
				AddError(Where + Error);
				return false;
			}
			for (const auto& Pair : Echo.Parameters)
				Echo.Sql += FString::Printf(TEXT("%s :%s AS %s"), Echo.Sql.IsEmpty() ? TEXT("SELECT") : TEXT(","), *Pair.Key, *Pair.Key);
			auto Reply = MakeShared<FESQLResult>();
			Session->Read(MoveTemp(Echo), [Reply](FESQLResult R){ *Reply = MoveTemp(R); });
			while (Session->NumPending()) { Session->Update(); FPlatformProcess::SleepNoStats(0); }
			if (!TestTrue(Where + TEXT("SQL. ") + Reply->Message, Reply->IsSuccess() && Reply->Rows.Num() == 1)) return false;
			const auto Rows = UESQLRead::TakeRecords(*Reply);
			if (!UESQLMapping::ReadRecord(Rows[0], Type, Target.GetStructMemory(), Error))
			{
				AddError(Where + TEXT("read. ") + Error);
				return false;
			}
			for (TFieldIterator<FProperty> It(Type); It; ++It)
			{
				++Fields;
				if (It->Identical_InContainer(Source.GetStructMemory(), Target.GetStructMemory())) continue;
				FString Before, After;
				It->ExportText_InContainer(0, Before, Source.GetStructMemory(), nullptr, nullptr, PPF_None);
				It->ExportText_InContainer(0, After, Target.GetStructMemory(), nullptr, nullptr, PPF_None);
				AddError(FString::Printf(TEXT("%s%s %s changed from %s to %s"), *Where, *It->GetClass()->GetName(), *It->GetName(),
					*Printable(Before), *Printable(After)));
				return false;
			}
		}
	}
	AddInfo(FString::Printf(TEXT("%d random fields survived SQLite."), Fields));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressMappingBulk, "UnrealExtendedSQL.Stress.Mapping.BulkCost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressMappingBulk::RunTest(const FString&)
{
	using namespace ESQL::StressMapping;
	FESQLResult Answer;
	Answer.Columns = {TEXT("job_id"), TEXT("payload"), TEXT("duration"), TEXT("elapsed"), TEXT("attempts"), TEXT("failure_id"), TEXT("failure_kind"), TEXT("failure_reason")};
	for (const auto& Column : Answer.Columns) Answer.PinIds.Add(TEXT("pin_") + Column);
	constexpr int32 Count = 1000, Texts = 5;
	for (int32 I = 0; I < Count; ++I)
		Answer.Rows.Add({FESQLValue::Text(FString::Printf(TEXT("job_%d"), I)), FESQLValue::Text(TEXT("payload")), FESQLValue::Real(I), FESQLValue::Real(.5),
			FESQLValue::Integer(I), FESQLValue::Text(TEXT("f")), FESQLValue::Text(TEXT("Refused")), FESQLValue::Text(TEXT("blocked"))});
	auto Rows = UESQLRead::TakeRecords(Answer);
	FESQLMappingOptions Options;
	Options.bAllowMissing = true;
	TArray<FESQLJob> Jobs;
	FString Error;
	auto& Counter = FAllocationCount::Get();
	Counter.Start();
	const bool bRead = UESQLMapping::ReadMany(Rows, Jobs, Error, Options);
	const int64 PerRow = Counter.Stop() / Count;
	if (!TestTrue(TEXT("Map the rows. ") + Error, bRead && Jobs.Num() == Count && Jobs[7].JobId == TEXT("job_7") && Jobs[7].Attempts == 7 && Jobs[7].Elapsed == .5)) return false;
	AddInfo(FString::Printf(TEXT("%lld allocations per row of %d fields, %d of them text."), PerRow, Rows[0].Values.Num(), Texts));
	TestTrue(TEXT("A row costs its own text, not another search for every name"), PerRow <= 2 * Texts);

	// The last name of an engine enum with more than thirty values.
	auto* Type = MakeStruct([](UScriptStruct* S)
	{
		auto* Channel = ESQL::NewTestProperty<FByteProperty>(S, TEXT("Channel"));
		Channel->Enum = StaticEnum<ECollisionChannel>();
		S->AddCppProperty(Channel);
	});
	FESQLRecord Named;
	Named.Columns = {TEXT("channel")};
	Named.Values = {FESQLValue::Text(TEXT("ECC_GameTraceChannel18"))};
	FStructOnScope Memory(Type);
	Counter.Start();
	const bool bNamed = UESQLMapping::ReadRecord(Named, Type, Memory.GetStructMemory(), Error);
	const int64 PerName = Counter.Stop();
	const auto* Channel = CastField<FByteProperty>(Type->FindPropertyByName(TEXT("Channel")));
	AddInfo(FString::Printf(TEXT("%lld allocations to map one enum name."), PerName));
	TestTrue(TEXT("An enum name does not spell out every other name"), bNamed && PerName < 40 &&
		Channel->GetPropertyValue_InContainer(Memory.GetStructMemory()) == ECC_GameTraceChannel18);

	// The rows of one array may still differ. Each must read as it would alone, with the same error.
	const int32 Seed = Argument(TEXT("ESQLSeed="), 20261223), Scale = Argument(TEXT("ESQLScale="), 1);
	for (int32 Step = 0; Step < 500 * Scale; ++Step)
	{
		FRandomStream Random(Seed + Step);
		TArray<FESQLRecord> Mixed;
		for (int32 I = Random.RandRange(1, 6); I > 0; --I)
		{
			auto& Row = Mixed.AddDefaulted_GetRef();
			Row.Columns = {TEXT("profile"), TEXT("table"), TEXT("key"), TEXT("has_key")};
			Row.Values = {FESQLValue::Text(FString::FromInt(I)), FESQLValue::Text(TEXT("t")), FESQLValue::Text(TEXT("k")), FESQLValue::Integer(I % 2)};
			if (!Random.RandRange(0, 5)) { Swap(Row.Columns[0], Row.Columns[2]); Swap(Row.Values[0], Row.Values[2]); }
			if (!Random.RandRange(0, 9)) Row.Columns[Random.RandRange(0, 3)] = TEXT("renamed");
			if (!Random.RandRange(0, 9)) Row.Values[Random.RandRange(0, 3)] = FFill{Random}.Cell();
			if (!Random.RandRange(0, 9)) Row.PinIds = {TEXT("a"), TEXT("key"), TEXT("c"), TEXT("d")};
			if (!Random.RandRange(0, 9)) Row.Values.Pop();
		}
		FESQLMappingOptions Mix;
		Mix.bAllowMissing = Random.RandRange(0, 1) != 0;
		Mix.bNullUsesDefault = Random.RandRange(0, 1) != 0;
		TArray<FESQLRowRef> Alone, Together;
		FString Expected, Got;
		for (int32 I = 0; I < Mixed.Num() && Expected.IsEmpty(); ++I)
			if (!UESQLMapping::Read(Mixed[I], Alone.AddDefaulted_GetRef(), Expected, Mix)) Expected = FString::Printf(TEXT("Row %d: %s"), I, *Expected);
		const bool bTogether = UESQLMapping::ReadMany(Mixed, Together, Got, Mix);
		bool bSame = bTogether == Expected.IsEmpty() && Got == Expected && Together.Num() == (bTogether ? Alone.Num() : 0);
		for (int32 I = 0; bSame && I < Together.Num(); ++I)
			bSame = Together[I].Profile == Alone[I].Profile && Together[I].Table == Alone[I].Table && Together[I].Key == Alone[I].Key && Together[I].bHasKey == Alone[I].bHasKey;
		if (!TestTrue(FString::Printf(TEXT("Seed %d, step %d: '%s' alone, '%s' together"), Seed, Step, *Expected, *Got), bSame)) return false;
	}
	return true;
}

#endif
