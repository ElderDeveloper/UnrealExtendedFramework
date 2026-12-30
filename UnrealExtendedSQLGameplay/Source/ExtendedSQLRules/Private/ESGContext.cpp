// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "ESGContent.h"
#include "ESGWorkerDispatch.h"
#include "ESGOccurrences.h"
#include "ESGStorage.h"
#include "ESGPlan.h"
#include "ESGWorld.h"
#include "ESGExtensions.h"
#include "ESQLFormat.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonSerializer.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "ESGBlueprint.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#endif

namespace ESG
{
	const FProvider* FindProvider(const FString& Action);
	static TMap<FString,FProvider>& Providers()
	{
		static TMap<FString,FProvider> Registry;
		return Registry;
	}

	struct FEventType
	{
		FString Owner;
		/** The kind of content that its subject names, and the fields that hold subject and amount when they are called otherwise. */
		FString Subject, SubjectField, AmountField;
	};
	/** By feature and field. */
	static TMap<FString,TMap<FString,FString>>& FieldKinds()
	{
		static TMap<FString,TMap<FString,FString>> Kinds;
		return Kinds;
	}
	static TMap<FString,FEventType>& EventTypes()
	{
		static TMap<FString,FEventType> Types;
		return Types;
	}

	bool FWorkerDispatch::Capture(const TCHAR* Action, const TCHAR* Owner)
	{
		check(IsInGameThread());
		const auto* Registered = Providers().Find(Action);
		if (!Registered || Registered->Owner != Owner) return false;
		Handlers.Add(Action, *Registered);
		return true;
	}

	static const TMap<FString,FName>& OptionalModules()
	{
		static const TMap<FString,FName> Modules = {
			{TEXT("items"), TEXT("ExtendedSQLItems")},
			{TEXT("attributes"), TEXT("ExtendedSQLAttributes")},
			{TEXT("effects"), TEXT("ExtendedSQLEffects")},
			{TEXT("dialogue"), TEXT("ExtendedSQLDialogue")},
			{TEXT("quests"), TEXT("ExtendedSQLQuests")},
			{TEXT("loot"), TEXT("ExtendedSQLLoot")},
			{TEXT("progression"), TEXT("ExtendedSQLProgression")},
			{TEXT("dynamic_actions"), TEXT("ExtendedSQLDynamicActions")},
			{TEXT("director"), TEXT("ExtendedSQLDirector")},
			{TEXT("interactions"), TEXT("ExtendedSQLInteractions")},
			{TEXT("scenarios"), TEXT("ExtendedSQLScenarios")},
			{TEXT("simulation"), TEXT("ExtendedSQLSimulation")},
		};
		return Modules;
	}

	bool IsFeatureLoaded(const FString& Name)
	{
		if (Name == TEXT("rules")) return FModuleManager::Get().IsModuleLoaded(TEXT("ExtendedSQLRules"));
		const auto* Module = OptionalModules().Find(Name);
		return Module && FModuleManager::Get().IsModuleLoaded(*Module);
	}

#if WITH_DEV_AUTOMATION_TESTS
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInstalledModules, "UnrealExtendedSQLGameplay.Rules.InstalledModules",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	bool FESGInstalledModules::RunTest(const FString&)
	{
		FString Selection;
		const bool bExact = FParse::Value(FCommandLine::Get(), TEXT("ESGExpectedFeatures="), Selection);
		TArray<FString> Expected;
		Selection.ParseIntoArray(Expected, TEXT("+"), true);
		if (bExact && !TestEqual(TEXT("One Rules module"), Expected.Remove(TEXT("rules")), 1)) return false;
		TestTrue(TEXT("Rules startup"), UESGBlueprint::IsGameplayFeatureLoaded(TEXT("rules")) &&
			OwnerOf(TEXT("rule_plan")) == TEXT("rules"));
		for (const auto& Pair : OptionalModules())
		{
			const bool bLoaded = UESGBlueprint::IsGameplayFeatureLoaded(Pair.Key);
			if (bExact) TestEqual(Pair.Key, Expected.Remove(Pair.Key) == 1, bLoaded);
			bool bProvider = false;
			for (const auto& Provider : Providers())
				if (Provider.Value.Owner == Pair.Key) { bProvider = true; break; }
			TestEqual(Pair.Key + TEXT(" matches provider registration"), bLoaded, bProvider);
		}
		TestTrue(TEXT("All named modules checked"), Expected.IsEmpty());
		if (bExact) AddInfo(TEXT("ESGInstalled ") + Selection);
		return true;
	}
#endif

	bool Content::IsFeature(const FString& Name) { return Name == TEXT("rules") || OptionalModules().Contains(Name); }

	bool Enable(const FString& Name)
	{
		if (Name == TEXT("rules")) return true;
		if (Name == TEXT("effects") && !Enable(TEXT("attributes"))) return false;
		const FName* Module = OptionalModules().Find(Name);
		return Module && FModuleManager::Get().LoadModulePtr<IModuleInterface>(*Module);
	}

	FESQLResult CheckCatalog(FESQLSession& Candidate)
	{
		const auto Invalid = [](const FString& Reason) { return FESQLResult::Error(EESQLStatus::InvalidProfile,Reason); };
		TArray<FESQLTableImage> Tables;
		if (!Candidate.CaptureResidents({TEXT("rule_feature")}, Tables) || Tables.Num() != 1 ||
			Tables[0].Columns != TArray<FString>{TEXT("id"),TEXT("version"),TEXT("operations")})
			return Invalid(TEXT("Missing gameplay catalog. Stage the selected features before packaging."));
		TMap<FString,TArray<FString>> Loaded;
		for (const auto& Pair : Providers())
		{
			const FString& Owner = Pair.Value.Owner;
			if (Owner == TEXT("rules") || OptionalModules().Contains(Owner)) Loaded.FindOrAdd(Owner).Add(Pair.Key);
		}
		if (!Loaded.Contains(TEXT("rules")) || Tables[0].Rows.Num() != Loaded.Num())
			return Invalid(TEXT("Configured gameplay features differ from the staged catalog."));
		for (const auto& Row : Tables[0].Rows)
		{
			if (Row.Num() != 3 || Row[0].Type != EESQLType::Text || Row[1].Type != EESQLType::Integer ||
				Row[1].IntegerValue != 4 || Row[2].Type != EESQLType::Text)
				return Invalid(TEXT("Unsupported gameplay catalog row or version."));
			TArray<FString> Operations;
			if (!Loaded.RemoveAndCopyValue(Row[0].TextValue,Operations))
				return Invalid(TEXT("Unknown gameplay module ") + Row[0].TextValue);
			Operations.Sort();
			if (!Row[2].TextValue.Equals(FString::Join(Operations,TEXT(",")), ESearchCase::CaseSensitive))
				return Invalid(TEXT("Gameplay operation list changed for ") + Row[0].TextValue);
		}
		if (!Candidate.ConfigureCaches(128)) return Invalid(TEXT("Cannot configure gameplay statement cache."));
		return {};
	}

	TSet<FString> OwnWords(const FString& Owner, const TSet<FString>& Fields)
	{
		TSet<FString> Words;
		for (const FString& Field : Fields)
		{
			bool bWord = false, bName = false;
			for (const auto& Pair : Providers())
				if (Pair.Value.Owner == Owner)
					for (const auto& A : Pair.Value.Arguments)
						if (A.Name == Field) (A.Kind == EArgument::Choice ? bWord : bName) = true;
			if (bWord && !bName) Words.Add(Field);
		}
		return Words;
	}
	bool HasProvider(const FString& Owner)
	{
		for (const auto& Pair : Providers()) if (Pair.Value.Owner == Owner) return true;
		return false;
	}
	FString OwnerOf(const FString& Action)
	{
		const auto* P = Providers().Find(Action);
		return P ? P->Owner : FString();
	}

	bool Id(const FString& Key) { return ESQL::Format::ValidName(Key); }
	bool Same(const FJsonValue& Left, const FJsonValue& Right)
	{
		if (Left.Type != Right.Type) return false;
		if (Left.Type == EJson::String) return Left.AsString().Equals(Right.AsString(),ESearchCase::CaseSensitive);
		if (Left.Type == EJson::Array)
		{
			const auto& A = Left.AsArray();
			const auto& B = Right.AsArray();
			if (A.Num() != B.Num()) return false;
			for (int32 I=0; I<A.Num(); ++I) if (!Same(*A[I],*B[I])) return false;
			return true;
		}
		if (Left.Type != EJson::Object) return FJsonValue::CompareEqual(Left,Right);
		const auto& A = *Left.AsObject();
		const auto& B = *Right.AsObject();
		if (A.Values.Num() != B.Values.Num()) return false;
		for (const auto& Pair : A.Values)
		{
			const auto Other = B.TryGetField(Pair.Key);
			if (!Other || !Same(*Pair.Value,*Other)) return false;
		}
		return true;
	}
	FString Str(const FJsonObject& O, const FString& Key, const FString& Default)
	{
		return O.HasTypedField<EJson::String>(Key) ? O.GetStringField(Key) : Default;
	}
	double Num(const FJsonObject& O, const FString& Key, double Default)
	{
		if (!O.HasTypedField<EJson::Number>(Key)) return Default;
		double V = O.GetNumberField(Key);
		return FMath::IsFinite(V) ? V : Default;
	}
	int64 Int(const FJsonObject& O, const FString& Key, int64 Default)
	{
		const double V = Num(O, Key, 1.e20);
		return FMath::Abs(V) <= 9007199254740991. && static_cast<int64>(V) == V ? static_cast<int64>(V) : Default;
	}
	bool Bool(const FJsonObject& O, const FString& Key, bool Default)
	{
		return O.HasTypedField<EJson::Boolean>(Key) ? O.GetBoolField(Key) : Default;
	}
	const FJsonObject* Obj(const FJsonObject& O, const FString& Key)
	{
		const TSharedPtr<FJsonObject>* Ptr = nullptr;
		return O.TryGetObjectField(Key, Ptr) ? Ptr->Get() : nullptr;
	}
	// A row that a committed revision, an outer plan or a worker still reads. Ensure replaces the
	// slot with a private copy before the first change. The levels say how far below this row its
	// children stay shared too. A record is copied whole, so nested arrays may be edited after that.
	class FSharedRow final : public FJsonValueObject
	{
	public:
		FSharedRow(const TSharedPtr<FJsonObject>& Row, uint8 InLevels) : FJsonValueObject(Row), Levels(InLevels) {}
		// An ordinary object never prefers its text. This identifies the class without RTTI.
		bool PreferStringRepresentation() const override { return true; }
		const uint8 Levels;
	};
	static constexpr uint8 ModuleLevels = 8;

	static bool IsShared(const TSharedPtr<FJsonValue>& Slot)
	{
		return Slot && Slot->Type == EJson::Object && Slot->PreferStringRepresentation();
	}
	static bool IsPrivate(const TSharedPtr<FJsonValue>& Slot)
	{
		return Slot && Slot->Type == EJson::Object && !Slot->PreferStringRepresentation();
	}
	static uint8 LevelsBelow(uint8 Levels, const FString& Key)
	{
		// Attribute owners keep their fields and sources as rows of their own.
		return Levels == ModuleLevels ? (Key == TEXT("owners") ? 3 : 1) : Levels - 1;
	}

	TSharedRef<FJsonObject> Share(const FJsonObject& Root)
	{
		auto View = MakeShared<FJsonObject>(Root);
		for (auto& Pair : View->Values)
			if (IsPrivate(Pair.Value)) Pair.Value = MakeShared<FSharedRow>(Pair.Value->AsObject(),ModuleLevels);
		return View;
	}

	static void Seal(TSharedPtr<FJsonValue>& Slot, uint8 Levels)
	{
		if (!IsPrivate(Slot)) return;
		const TSharedPtr<FJsonObject> Row = Slot->AsObject();
		if (Levels)
			for (auto& Pair : Row->Values) Seal(Pair.Value,LevelsBelow(Levels,FString(*Pair.Key)));
		Slot = MakeShared<FSharedRow>(Row,Levels);
	}
	void SealRoot(FJsonObject& Root)
	{
		for (auto& Pair : Root.Values) Seal(Pair.Value,ModuleLevels);
	}

	static TSharedRef<FJsonObject> CopyRow(const FSharedRow& Row)
	{
		const auto& Source = *Row.AsObject();
		if (!Row.Levels) return Clone(Source);
		auto Copy = MakeShared<FJsonObject>(Source);
		for (auto& Pair : Copy->Values)
			if (IsPrivate(Pair.Value))
				Pair.Value = MakeShared<FSharedRow>(Pair.Value->AsObject(),LevelsBelow(Row.Levels,FString(*Pair.Key)));
		return Copy;
	}

	FJsonObject& Ensure(FJsonObject& O, const FString& Key)
	{
		// Replace the slot in place. Adding an existing key could move the map under a loop.
		if (auto* Slot = O.Values.Find(*Key))
		{
			if (IsPrivate(*Slot)) return *(*Slot)->AsObject();
			auto Row = IsShared(*Slot) ? CopyRow(static_cast<const FSharedRow&>(**Slot)) : MakeShared<FJsonObject>();
			*Slot = MakeShared<FJsonValueObject>(Row);
			return *Row;
		}
		auto New = MakeShared<FJsonObject>();
		O.SetObjectField(Key, New);
		return *New;
	}
	const TArray<TSharedPtr<FJsonValue>>& Arr(const FJsonObject& O, const FString& Key)
	{
		static const TArray<TSharedPtr<FJsonValue>> Empty;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		return O.TryGetArrayField(Key, Values) ? *Values : Empty;
	}
	// Bound both the engine reader and later recursive copies. Escaped brackets in
	// strings are ordinary content. The JSON reader still checks the full grammar.
	bool SafeDepth(const FString& Text)
	{
		int32 Depth = 0;
		bool Quoted = false, Escaped = false;
		for (TCHAR Ch : Text)
		{
			if (!Ch) return false;
			if (Escaped) { Escaped = false; continue; }
			if (Quoted && Ch == TEXT('\\')) { Escaped = true; continue; }
			if (Ch == TEXT('"')) { Quoted = !Quoted; continue; }
			if (Quoted) continue;
			if ((Ch == TEXT('{') || Ch == TEXT('[')) && ++Depth > 64) return false;
			if ((Ch == TEXT('}') || Ch == TEXT(']')) && --Depth < 0) return false;
		}
		return !Quoted && !Depth;
	}
	bool Decode(const FString& Text, TSharedPtr<FJsonObject>& Out)
	{
		Out.Reset();
		return SafeDepth(Text) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Out) && Out.IsValid();
	}
	TSharedRef<FJsonObject> Parse(const FString& Text)
	{
		TSharedPtr<FJsonObject> O;
		return Decode(Text, O) ? O.ToSharedRef() : MakeShared<FJsonObject>();
	}

	// Object order is immaterial to a retry. Array order is observable.
	TSharedRef<FJsonObject> Clone(const FJsonObject& O)
	{
		TArray<FString> Keys;
		ESG::JsonKeys(O.Values, Keys);
		Keys.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		auto Copy = MakeShared<FJsonObject>();
		for (const auto& Key : Keys) Copy->SetField(Key, Clone(O.Values.FindChecked(*Key)));
		return Copy;
	}
	TSharedPtr<FJsonValue> Clone(const TSharedPtr<FJsonValue>& V)
	{
		if (!V) return MakeShared<FJsonValueNull>();
		if (V->Type == EJson::Object) return MakeShared<FJsonValueObject>(Clone(*V->AsObject()));
		if (V->Type == EJson::Array)
		{
			TArray<TSharedPtr<FJsonValue>> Values;
			for (const auto& E : V->AsArray()) Values.Add(Clone(E));
			return MakeShared<FJsonValueArray>(MoveTemp(Values));
		}
		return V;
	}
	// The durable identity sorts object keys but preserves array order. Stream
	// borrowed values through Unreal's writer without cloning an entire scope.
	using FCanonicalWriter = TJsonWriter<TCHAR,TCondensedJsonPrintPolicy<TCHAR>>;
	static void WriteMember(FCanonicalWriter& Writer, const TSharedPtr<FJsonValue>& Value);
	static void WriteObject(FCanonicalWriter& Writer, const FJsonObject& Object)
	{
		Writer.WriteObjectStart();
		using FMember = TPair<decltype(FJsonObject::Values)::KeyType,TSharedPtr<FJsonValue>>;
		TArray<const FMember*,TInlineAllocator<16>> Fields;
		Fields.Reserve(Object.Values.Num());
		for (const auto& Field : Object.Values) Fields.Add(&Field);
		Fields.Sort([](const FMember& L, const FMember& R)
		{
			return FStringView(*L.Key).Compare(FStringView(*R.Key),ESearchCase::CaseSensitive)<0;
		});
		for (const auto* Field : Fields)
		{
			Writer.WriteIdentifierPrefix(*Field->Key);
			WriteMember(Writer,Field->Value);
		}
		Writer.WriteObjectEnd();
	}

	static void WriteMember(FCanonicalWriter& Writer, const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value) return Writer.WriteNull();
		switch (Value->Type)
		{
		case EJson::Object:
			return WriteObject(Writer,*Value->AsObject());
		case EJson::Array:
			Writer.WriteArrayStart();
			for (const auto& Entry : Value->AsArray()) WriteMember(Writer,Entry);
			return Writer.WriteArrayEnd();
		case EJson::Number:
			if (Value->PreferStringRepresentation()) return Writer.WriteRawJSONValue(Value->AsString());
			return Writer.WriteValue(Value->AsNumber());
		case EJson::String:
			return Writer.WriteValue(Value->AsString());
		case EJson::Boolean:
			return Writer.WriteValue(Value->AsBool());
		default:
			return Writer.WriteNull();
		}
	}

	FString Json(const FJsonObject& O)
	{
		FString Text;
		auto Writer = TJsonWriterFactory<TCHAR,TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		WriteObject(*Writer,O);
		Writer->Close();
		return Text;
	}
}

const ESG::FProvider* ESG::FindProvider(const FString& Action) { return Providers().Find(Action); }
bool FESGContext::Register(const FString& Owner, const FString& Action, FHandler Handler, const TCHAR* Arguments)
{
	if (!Handler || !ESG::Id(Owner) || !ESG::Id(Action) || ESG::Providers().Contains(Action)) return false;
	ESG::FProvider Provider;
	Provider.Owner = Owner;
	Provider.Handler = Handler;
	if (Arguments && !ESG::Arguments::Parse(Arguments,Provider))
	{
		UE_LOG(LogExtendedSQLGameplay,Error,TEXT("Gameplay operation %s declares invalid arguments: %s"),*Action,Arguments);
		return false;
	}
	ESG::Providers().Add(Action, MoveTemp(Provider));
	return true;
}
bool FESGContext::DeclareEvents(const FString& Owner, const TCHAR* Names)
{
	TArray<FString> List;
	FString(Names).ParseIntoArrayWS(List);
	for (const FString& Token : List)
	{
		FString Name = Token, Rest, Subject, About, Amount;
		if (Name.Split(TEXT("*"),&Rest,&Amount)) Name = Rest;
		if (Name.Split(TEXT("="),&Rest,&About)) Name = Rest;
		if (Name.Split(TEXT(":"),&Rest,&Subject)) Name = Rest;
		// A field that is called like its content needs no other word for it.
		if (Subject.IsEmpty()) Subject = About;
		const auto* Known = ESG::EventTypes().Find(Name);
		if (!ESG::Id(Name) || (!Subject.IsEmpty() && !ESG::Id(Subject)) || (!About.IsEmpty() && !ESG::Id(About)) || (!Amount.IsEmpty() && !ESG::Id(Amount)) || (Known && Known->Owner != Owner))
		{
			UE_LOG(LogExtendedSQLGameplay,Error,TEXT("Gameplay event %s of %s is invalid or belongs to another feature."),*Token,*Owner);
			return false;
		}
		ESG::EventTypes().Add(Name,{Owner,Subject,About,Amount});
	}
	return true;
}
bool FESGContext::DeclareNames(const FString& Owner, const TCHAR* Names)
{
	TArray<FString> List;
	FString(Names).ParseIntoArrayWS(List);
	for (const FString& Token : List)
	{
		FString Field, Kind;
		if (!Token.Split(TEXT(":"),&Field,&Kind) || !ESG::Id(Field) || !ESG::Id(Kind.StartsWith(TEXT("fact|")) ? Kind.Mid(5) : Kind))
		{
			UE_LOG(LogExtendedSQLGameplay,Error,TEXT("%s of %s is no field with the kind of its content."),*Token,*Owner);
			return false;
		}
		ESG::FieldKinds().FindOrAdd(Owner).Add(Field,Kind);
	}
	return true;
}
FString FESGContext::FieldKind(const FString& Owner, const FString& Field)
{
	const auto* Fields = ESG::FieldKinds().Find(Owner);
	return Fields ? Fields->FindRef(Field) : FString();
}
FString FESGContext::EventOwner(const FString& Event)
{
	const auto* Type = ESG::EventTypes().Find(Event);
	return Type ? Type->Owner : FString();
}
TSharedPtr<FJsonValue> FESGContext::EventValue(const FJsonObject& Event, const FString& Field)
{
	if (const auto Own = Event.TryGetField(Field)) return Own;
	const bool bAmount = Field.Equals(TEXT("amount"),ESearchCase::CaseSensitive);
	if (!bAmount && !Field.Equals(TEXT("subject"),ESearchCase::CaseSensitive)) return nullptr;
	const auto* Type = ESG::EventTypes().Find(ESG::Str(Event,TEXT("event")));
	const FString Named = !Type ? FString() : bAmount ? Type->AmountField : Type->SubjectField;
	return Named.IsEmpty() ? nullptr : Event.TryGetField(Named);
}
TArray<FString> FESGContext::EventPeople(const FJsonObject& Root, const FJsonObject& Event)
{
	const FString Owner = EventOwner(ESG::Str(Event,TEXT("event"))).IsEmpty() ? FString() : ESG::Str(Event,TEXT("owner"));
	if (!ESG::Id(Owner))
	{
		const FString Actor = ESG::Bool(Event,TEXT("actorless")) ? FString() : ESG::Str(Event,TEXT("actor"));
		return ESG::Id(Actor) ? TArray<FString>{Actor} : TArray<FString>();
	}
	const auto* Rules = ESG::Obj(Root,TEXT("rules"));
	const auto* Groups = Rules ? ESG::Obj(*Rules,TEXT("groups")) : nullptr;
	const auto* Members = Groups ? ESG::Obj(*Groups,Owner) : nullptr;
	return Members ? ESG::World::SortedKeys(*Members) : TArray<FString>{Owner};
}
FString FESGContext::EventSubject(const FString& Event)
{
	const auto* Type = ESG::EventTypes().Find(Event);
	return Type ? Type->Subject : FString();
}
void FESGContext::Unregister(const FString& Owner)
{
	for (auto It = ESG::EventTypes().CreateIterator(); It; ++It)
		if (It.Value().Owner == Owner) It.RemoveCurrent();
	ESG::FieldKinds().Remove(Owner);
	for (auto It = ESG::Providers().CreateIterator(); It; ++It)
		if (It.Value().Owner == Owner) It.RemoveCurrent();
}
FJsonObject& FESGContext::State(const FString& Name) { return ESG::Ensure(*Root, Name); }
bool FESGContext::Fail(const FString& Reason)
{
	if (Error.IsEmpty()) Error = Reason.IsEmpty() ? TEXT("refused") : Reason;
	return false;
}
double FESGContext::Random(const FString& Key) { return Draw({Issuer,Request,Key}); }
double FESGContext::RandomOf(const FString& Key) { return Draw({Key}); }
int64 FESGContext::Secret()
{
	const auto* Rules = ESG::Obj(*Root,TEXT("rules"));
	int64 Known = Rules ? ESG::Int(*Rules,TEXT("secret")) : 0;
	if (!Known)
	{
		Known = int64(Entropy ? Entropy : uint64(GetTypeHash(Scope))) + 1;
		State(TEXT("rules")).SetNumberField(TEXT("secret"),Known);
	}
	return Known;
}
double FESGContext::Draw(std::initializer_list<FString> Names)
{
	uint64 Hash = 14695981039346656037ull;
	const FString Number = LexToString(Secret());
	const FString Stream = bPreview ? TEXT("preview") : TEXT("play");
	TArray<const FString*, TInlineAllocator<8>> Parts = {&Number,&Scope};
	for (const FString& Name : Names) Parts.Add(&Name);
	Parts.Add(&Stream);
	for (const FString* Part : Parts)
	{
		for (TCHAR Ch : *Part) Hash = (Hash ^ uint64(Ch)) * 1099511628211ull;
		Hash = (Hash ^ 0x1full) * 1099511628211ull;
	}
	Hash ^= Hash >> 33;
	Hash *= 0xff51afd7ed558ccdull;
	Hash ^= Hash >> 33;
	Hash *= 0xc4ceb9fe1a85ec53ull;
	Hash ^= Hash >> 33;
	return double(Hash >> 11) / 9007199254740992.;
}
bool FESGContext::Attempt(TFunctionRef<bool()> Body, FString& Refusal)
{
	Refusal.Reset();
	if (!Error.IsEmpty()) return false;
	const auto Saved = Root;
	const int32 Emitted = Events.Num(), Step = FailedStep;
	const bool bWas = bRepeated;
	const int64 Least = LeastChain;
	const int32 Writes = ExtraWrites ? ExtraWrites->Statements.Num() : 0, Known = Trace ? Trace->Num() : 0;
	FJsonObject Notes;
	if (NoteIndex) Notes.Values = NoteIndex->New.Values;
	// The body changes a view. A refusal returns to the untouched rows below it.
	Root = ESG::Share(*Saved);
	if (Body() && Error.IsEmpty()) return true;
	Refusal = Error.IsEmpty() ? FString(TEXT("refused")) : Error;
	// A scope of an earlier build makes its secret with the first draw. It stays, or the next try would draw something else.
	auto SecretOf = [](const FJsonObject& State) { const auto* Rules = ESG::Obj(State,TEXT("rules")); return Rules ? ESG::Int(*Rules,TEXT("secret")) : 0; };
	const int64 Made = SecretOf(*Root);
	Root = Saved;
	if (Made && !SecretOf(*Root)) State(TEXT("rules")).SetNumberField(TEXT("secret"),Made);
	Events.SetNum(Emitted);
	bRepeated = bWas;
	LeastChain = Least;
	if (ExtraWrites) ExtraWrites->Statements.SetNum(Writes);
	if (NoteIndex) NoteIndex->New.Values = MoveTemp(Notes.Values);
	if (Trace) for (int32 I=Known; I<Trace->Num(); ++I) (*Trace)[I]->AsObject()->SetBoolField(TEXT("undone"),true);
	Error.Reset();
	Where.Reset();
	FailedStep = Step;
	return false;
}
bool FESGContext::IsProviderReentry() const
{
	for (int32 I = Depth - 2; I >= 0; --I)
		if (CallPath[I] == CallPath[Depth - 1]) return true;
	return false;
}
void FESGContext::Remark(const FString& Field, const TSharedRef<FJsonValue>& Value)
{
	if (Trace && Trace->IsValidIndex(Traced)) (*Trace)[Traced]->AsObject()->SetField(Field,Value);
}
bool FESGContext::Run(const FString& Action, const FJsonObject& Args)
{
	if (const auto Named = Worker ? nullptr : ESG::NameIssuer(*this,Args,Issuer))
	{
		// The copy takes the place of the page that the host sent.
		TGuardValue<const FJsonObject*> Sent(Page,Page == &Args ? Named.Get() : Page);
		return Run(Action,*Named);
	}
	if (!Trace) return Execute(Action,Args);
	auto Entry = MakeShared<FJsonObject>();
	auto Given = MakeShared<FJsonObject>();
	for (const auto& Pair : Args.Values)
	{
		// The steps inside a step have entries of their own.
		if (Pair.Key == TEXT("do") || Pair.Key == TEXT("when") || !Pair.Value || (Pair.Value->Type == EJson::Array && Pair.Value->AsArray().Num() &&
			Pair.Value->AsArray()[0] && Pair.Value->AsArray()[0]->Type == EJson::Object)) continue;
		Given->SetField(Pair.Key,Pair.Value);
	}
	Entry->SetStringField(TEXT("do"),Action);
	Entry->SetNumberField(TEXT("depth"),Depth);
	Entry->SetObjectField(TEXT("with"),Given);
	TGuardValue<int32> At(Traced,Trace->Add(MakeShared<FJsonValueObject>(Entry)));
	const bool bDone = Execute(Action,Args);
	if (!bDone) Entry->SetStringField(TEXT("refused"),Error);
	else if (Output->Values.Num()) Entry->SetObjectField(TEXT("answer"),ESG::Clone(*Output));
	return bDone;
}
bool FESGContext::Execute(const FString& Action, const FJsonObject& Args)
{
	if (!Error.IsEmpty()) return false;
	if (!Depth) Steps = 0;
	if (Depth >= MaxDepth || ++Steps > 256) return Fail(TEXT("action_budget"));
	const auto* P = Worker ? Worker->Handlers.Find(Action) : ESG::Providers().Find(Action);
	if (Worker && !P)
	{
		Worker->bUnsupported = true;
		return Fail(TEXT("unsupported_projection"));
	}
	if (!P && !Action.StartsWith(TEXT("custom_"), ESearchCase::CaseSensitive)) return Fail(TEXT("missing_handler_") + Action);
	// What is declared for the host alone never runs from the plan of a guest, whatever its handler checks. The native code
	// of a feature may still use it.
	if (P && P->bHost && bResolvedIntent && (Module.IsEmpty() || Module == TEXT("rules"))) return Fail(TEXT("host_only"));
	TGuardValue<FString> Current(Operation, Action);
	TGuardValue<FString> Via(CallingFeature, Module.IsEmpty() || Module == TEXT("rules") ? CallingFeature : Module);
	TGuardValue<FString> From(Caller, Module);
	TGuardValue<FString> Into(Module, P ? P->Owner : FString(TEXT("rules")));
	CallPath[Depth] = FName(*Module);
	TGuardValue<int32> Nested(Depth, Depth + 1);
	Output = MakeShared<FJsonObject>();
	const auto Handler = P ? P->Handler : &ESG::Extensions::Action;
	if (!Handler(*this, Args)) return Fail(TEXT("refused"));
	if (!Error.IsEmpty()) return false;
	// The handler gives the best reason for a bad value. This catches one that it replaced by a default.
	if (P && P->bDeclared)
		if (const FString Problem = ESG::Arguments::Mismatch(*P,Args); !Problem.IsEmpty()) return Fail(Problem);
#if !UE_BUILD_SHIPPING
	if (P && P->Outputs.Num() && !Worker)
		if (const FString Field = ESG::Arguments::BadOutput(*P,*Output); !Field.IsEmpty())
			UE_LOG(LogExtendedSQLGameplay,Error,TEXT("The answer of %s does not match its declaration at %s: %s"),*Action,*Field,*ESG::Json(*Output).Left(300));
#endif
	if (ESG::Bool(*Output,TEXT("duplicate"))) bRepeated = true;
	return true;
}
void FESGContext::Emit(const FString& Event, const FJsonObject& Payload)
{
	EmitOwned(Event, ESG::Clone(Payload));
}
void FESGContext::EmitOwned(const FString& Event, TSharedRef<FJsonObject> Copy)
{
	if (Event == TEXT("rule_noted") && Operation != TEXT("rule_note")) { Fail(TEXT("event_not_owned")); return; }
	if (!Worker)
	{
		const auto* Declared = ESG::EventTypes().Find(Event);
		if (Declared && Operation == TEXT("rule_emit")) { Fail(TEXT("event_not_owned")); return; }
#if !UE_BUILD_SHIPPING
		static TSet<FString> Told;
		if (!Declared && Operation != TEXT("rule_emit") && !Told.Contains(Event))
			for (const auto& Pair : ESG::EventTypes())
				if (Pair.Value.Owner == Module)
				{
					Told.Add(Event);
					UE_LOG(LogExtendedSQLGameplay,Error,TEXT("%s emits the event %s without declaring it."),*Operation,*Event);
					break;
				}
#endif
	}
	if (!ESG::Id(Event)) { Fail(TEXT("invalid_event")); return; }
	if (Events.Num() >= 256) { Fail(TEXT("event_budget")); return; }
	Copy->SetStringField(TEXT("event"), Event);
	Copy->SetNumberField(TEXT("at"), Now);
	if (!Clock.IsEmpty())
	{
		Copy->SetStringField(TEXT("clock"), Clock);
		Copy->SetNumberField(TEXT("tick"), Tick);
	}
	if (!Copy->HasField(TEXT("actor"))) Copy->SetStringField(TEXT("actor"), Issuer);
	// An author cannot write a name with a tilde.
	if (Chain > 0) Copy->SetNumberField(TEXT("~chain"), Chain);
	Events.Add(MakeShared<FJsonValueObject>(Copy));
	if (Event != TEXT("rule_noted")) ESG::Evidence::Count(*this, Event, *Copy);
}
