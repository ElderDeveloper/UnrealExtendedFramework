// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "ESGWorkerDispatch.h"
#include "ESGPlan.h"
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
	static TMap<FString,FProvider>& Providers()
	{
		static TMap<FString,FProvider> Registry;
		return Registry;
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
				Row[1].IntegerValue != 3 || Row[2].Type != EESQLType::Text)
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

	FString OwnerOf(const FString& Action)
	{
		const auto* P = Providers().Find(Action);
		return P ? P->Owner : FString();
	}

	bool Id(const FString& Key) { return ESQL::Format::ValidName(Key); }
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
	FJsonObject& Ensure(FJsonObject& O, const FString& Key)
	{
		if (const auto* Found = Obj(O, Key)) return *const_cast<FJsonObject*>(Found);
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
	static TSharedPtr<FJsonValue> CopyValue(const TSharedPtr<FJsonValue>& V);
	TSharedRef<FJsonObject> Clone(const FJsonObject& O)
	{
		TArray<FString> Keys;
		O.Values.GetKeys(Keys);
		Keys.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		auto Copy = MakeShared<FJsonObject>();
		for (const auto& Key : Keys) Copy->SetField(Key, CopyValue(O.Values.FindChecked(Key)));
		return Copy;
	}
	static TSharedPtr<FJsonValue> CopyValue(const TSharedPtr<FJsonValue>& V)
	{
		if (!V) return MakeShared<FJsonValueNull>();
		if (V->Type == EJson::Object) return MakeShared<FJsonValueObject>(Clone(*V->AsObject()));
		if (V->Type == EJson::Array)
		{
			TArray<TSharedPtr<FJsonValue>> Values;
			for (const auto& E : V->AsArray()) Values.Add(CopyValue(E));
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
		using FMember = TPair<FString,TSharedPtr<FJsonValue>>;
		TArray<const FMember*,TInlineAllocator<16>> Fields;
		Fields.Reserve(Object.Values.Num());
		for (const auto& Field : Object.Values) Fields.Add(&Field);
		Fields.Sort([](const FMember& L, const FMember& R)
		{
			return L.Key.Compare(R.Key,ESearchCase::CaseSensitive)<0;
		});
		for (const auto* Field : Fields)
		{
			Writer.WriteIdentifierPrefix(Field->Key);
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

bool FESGContext::Register(const FString& Owner, const FString& Action, FHandler Handler)
{
	if (!Handler || !ESG::Id(Owner) || !ESG::Id(Action) || ESG::Providers().Contains(Action)) return false;
	ESG::Providers().Add(Action, ESG::FProvider{Owner, Handler});
	return true;
}
void FESGContext::Unregister(const FString& Owner)
{
	for (auto It = ESG::Providers().CreateIterator(); It; ++It)
		if (It.Value().Owner == Owner) It.RemoveCurrent();
}
FJsonObject& FESGContext::State(const FString& Name) { return ESG::Ensure(*Root, Name); }
bool FESGContext::Fail(const FString& Reason)
{
	if (Error.IsEmpty()) Error = Reason.IsEmpty() ? TEXT("refused") : Reason;
	return false;
}
bool FESGContext::IsProviderReentry() const
{
	for (int32 I = Depth - 2; I >= 0; --I)
		if (CallPath[I] == CallPath[Depth - 1]) return true;
	return false;
}
bool FESGContext::Run(const FString& Action, const FJsonObject& Args)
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
	TGuardValue<FString> Current(Operation, Action);
	TGuardValue<FString> Via(CallingFeature, Module.IsEmpty() || Module == TEXT("rules") ? CallingFeature : Module);
	TGuardValue<FString> From(Caller, Module);
	TGuardValue<FString> Into(Module, P ? P->Owner : FString(TEXT("rules")));
	CallPath[Depth] = FName(*Module);
	TGuardValue<int32> Nested(Depth, Depth + 1);
	Output = MakeShared<FJsonObject>();
	const auto Handler = P ? P->Handler : &ESG::Extensions::Action;
	if (!Handler(*this, Args)) return Fail(TEXT("refused"));
	return Error.IsEmpty();
}
void FESGContext::Emit(const FString& Event, const FJsonObject& Payload)
{
	EmitOwned(Event, ESG::Clone(Payload));
}
void FESGContext::EmitOwned(const FString& Event, TSharedRef<FJsonObject> Copy)
{
	if (Event == TEXT("rule_noted") && Operation != TEXT("rule_note")) { Fail(TEXT("event_not_owned")); return; }
	if (Events.Num() >= 256 || !ESG::Id(Event)) { Fail(TEXT("invalid_event")); return; }
	Copy->SetStringField(TEXT("event"), Event);
	Copy->SetNumberField(TEXT("at"), Now);
	if (!Copy->HasField(TEXT("actor"))) Copy->SetStringField(TEXT("actor"), Issuer);
	Events.Add(MakeShared<FJsonValueObject>(Copy));
}
