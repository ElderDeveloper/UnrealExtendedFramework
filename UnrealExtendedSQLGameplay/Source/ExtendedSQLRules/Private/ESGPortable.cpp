// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGTransfer.h"
#include "ESGOpening.h"
#include "ESGRenames.h"
#include "ESGTravel.h"
#include "ESGValidation.h"
#include "ESGWorld.h"
#include "Hash/CityHash.h"

// A character takes along what the definitions of a project declare as portable. Every feature packs and installs its
// own records, so a project does not program the same walk over its tables again.
namespace ESG::Travel
{
using namespace ESG::World;
using EStage = EESGTransferStage;

static TMap<FString, FESGPortable>& Portables()
{
	static TMap<FString, FESGPortable> All;
	return All;
}

EHands HandsOf(const FString& Kind)
{
	for (const auto& Entry : Portables())
		if (Entry.Value.Kinds.Contains(Kind)) return Entry.Value.Things.Contains(Kind) ? EHands::Changing : EHands::Own;
	return EHands::Unknown;
}

static const FRow* RulesFamily(const FRow& State, const TCHAR* Name)
{
	const FRow* Rules = Obj(State, TEXT("rules"));
	return Rules ? Obj(*Rules, Name) : nullptr;
}
static const FRow* HeldBy(const FRow& State, const TCHAR* Family, const FString& Holder)
{
	const FRow* Rows = RulesFamily(State, Family);
	return Rows ? Obj(*Rows, Holder) : nullptr;
}

// All facts and words of a character are one record. Its ID names the character, because records of two visitors
// may not share one.
static FString FactsId(const FString& Holder)
{
	return FString::Printf(TEXT("facts_%016llx"), CityHash64(reinterpret_cast<const char*>(*Holder), Holder.Len() * sizeof(TCHAR)));
}

/** The name under which the luggage speaks of a fact of this world: its own, or one that it had here before. Either world
 * may get new names during the journey. What came with an old one is found, and it goes home as home has called it. */
static FString NameIn(const FRow* Values, const FRow& State, const FString& Fact)
{
	const FRow* Names = !Values || Values->HasField(Fact) ? nullptr : Renames::Earlier(State, TEXT("fact"));
	if (Names)
		for (const FString& Old : SortedKeys(*Names))
			if (Str(*Names, Old) == Fact && Values->HasField(Old)) return Old;
	return Fact;
}

/** What the luggage of this step says about the facts of its owner. */
static const FRow* FactsIn(const FRow* Records, const FString& Holder)
{
	const FRow* Record = Records ? Obj(*Records, FactsId(Holder)) : nullptr;
	return Record ? Obj(*Record, TEXT("data")) : nullptr;
}
static bool IsText(const FRow& Type) { return Str(Type, TEXT("type")) == TEXT("text"); }
static int64 Fit(const FRow& Type, int64 N) { return FMath::Clamp(N, Int(Type, TEXT("min"), -9007199254740991LL), Int(Type, TEXT("max"), 9007199254740991LL)); }
static FValue Number(int64 N) { return MakeShared<FJsonValueNumber>(double(FMath::Clamp(N, -9007199254740991LL, 9007199254740991LL))); }

/** A world with a smaller range takes what fits. The rest stays in the luggage and is added again on the way home. */
static void LeaveRest(const FString& Holder, const FRow& State, FRow& Records)
{
	const FRow* Types = RulesFamily(State, TEXT("fact_types"));
	const FRow* Data = FactsIn(&Records, Holder);
	const FRow* Values = Types && Data ? Obj(*Data, TEXT("facts")) : nullptr;
	if (!Values) return;
	auto Rest = MakeShared<FRow>();
	for (const auto& Pair : Types->Values)
	{
		const FRow& Type = *AsRow(Pair.Value);
		if (!Type.HasField(TEXT("travels")) || IsText(Type)) continue;
		const FString Name = NameIn(Values, State, FString(*Pair.Key));
		if (!Values->HasTypedField<EJson::Number>(Name)) continue;
		if (const int64 N = Int(*Values, Name); Fit(Type, N) != N) Rest->SetNumberField(Name, double(N - Fit(Type, N)));
	}
	FRow& Luggage = Ensure(Ensure(Records, FactsId(Holder)), TEXT("data"));
	if (Rest->Values.Num()) Luggage.SetObjectField(TEXT("rest"), Rest);
	else Luggage.RemoveField(TEXT("rest"));
}

static bool PackFacts(const FESGTransfer& T, const FString& Holder, const FRow& State, FRow& Records, FString&)
{
	const FString Key = FactsId(Holder);
	const FRow* Brought = T.Stage == EStage::Export ? FactsIn(&Records, Holder) : nullptr;
	// The visited world may not know every fact. What it does not know goes home as it came.
	auto Data = Brought ? Clone(*Brought) : MakeShared<FRow>();
	const FRow* Rest = Brought ? Obj(*Brought, TEXT("rest")) : nullptr;
	Data->RemoveField(TEXT("rest"));
	if (const FRow* Types = RulesFamily(State, TEXT("fact_types")))
		for (const FString& Fact : SortedKeys(*Types))
		{
			const FRow& Type = *Obj(*Types, Fact);
			if (!Type.HasField(TEXT("travels"))) continue;
			const TCHAR* Family = IsText(Type) ? TEXT("words") : TEXT("facts");
			const FRow* Held = HeldBy(State, Family, Holder);
			FValue Value = Held ? Held->TryGetField(Fact) : FValue();
			const FString Name = NameIn(Obj(*Data, Family), State, Fact);
			if (const int64 More = Rest && !IsText(Type) ? Int(*Rest, Name) : 0) Value = Number((Value ? Int(*Held, Fact) : 0) + More);
			// Home may have learned of facts that the luggage cannot know. So what was cleared here is said, not left out.
			if (Value) Ensure(*Data, Family).SetField(Name, Value);
			else if (const FRow* Values = Obj(*Data, Family); Values && Values->HasField(Name)) Ensure(*Data, Family).SetField(Name, MakeShared<FJsonValueNull>());
		}
	if (Data->Values.IsEmpty()) { Records.RemoveField(Key); return true; }
	auto Record = MakeShared<FRow>();
	Record->SetStringField(TEXT("owner"), T.Character);
	Record->SetStringField(TEXT("kind"), TEXT("facts"));
	Record->SetNumberField(TEXT("version"), 1);
	Record->SetObjectField(TEXT("data"), Data);
	Records.SetObjectField(Key, Record);
	return true;
}

static bool InstallFacts(const FESGTransfer& T, const FString& Holder, const FRow& State, const FRow& Records, TArray<FValue>& Steps, FString&)
{
	// At home the rows stay where they are. The character is away, and nobody else uses them.
	if (T.Stage == EStage::Depart || T.Stage == EStage::Cancel) return true;
	const bool bReturn = T.Stage == EStage::Return;
	const FRow* Data = T.Stage == EStage::Export ? nullptr : FactsIn(&Records, Holder);
	const FRow* Visits = bReturn ? RulesFamily(State, TEXT("transfers")) : nullptr;
	const FRow* Visit = Visits ? Obj(*Visits, T.Character) : nullptr;
	const FRow* Left = Visit ? FactsIn(Obj(*Visit, TEXT("records")), Holder) : nullptr;
	auto Step = MakeShared<FRow>();
	TArray<FValue> Gone;
	if (const FRow* Types = RulesFamily(State, TEXT("fact_types")))
		for (const FString& Fact : SortedKeys(*Types))
		{
			const FRow& Type = *Obj(*Types, Fact);
			const FString Rule = Str(Type, TEXT("travels"));
			if (Rule.IsEmpty()) continue;
			const TCHAR* Family = IsText(Type) ? TEXT("words") : TEXT("facts");
			const FRow* Held = HeldBy(State, Family, Holder);
			const FValue Here = Held ? Held->TryGetField(Fact) : FValue();
			const FRow* Values = Data ? Obj(*Data, Family) : nullptr;
			FValue Value = Values ? Values->TryGetField(NameIn(Values, State, Fact)) : FValue();
			const bool bNamed = Value.IsValid();
			if (Value && Value->IsNull()) Value.Reset();
			// Nobody abroad has touched what the luggage does not name. An update of this world may have declared it since.
			if (bReturn && !bNamed) continue;
			if (!IsText(Type) && Value && Value->Type != EJson::Number) return false;
			if (!IsText(Type) && (Value || bReturn))
			{
				const int64 Default = Int(Type, TEXT("default")), Now = Here ? Int(*Held, Fact) : Default, N = Value ? int64(Value->AsNumber()) : Default;
				if (!bReturn) Value = Number(Fit(Type, N));
				else if (Rule != TEXT("replace"))
				{
					// The best of both worlds. Without a row the declared default counts.
					if (!Value || ((Here || Type.HasField(TEXT("default"))) && (Rule == TEXT("max") ? Now >= N : Now <= N))) continue;
				}
				else
				{
					// The world at home has gone on. What has come in or was spent there since the departure counts as well.
					const FRow* Before = Left ? Obj(*Left, Family) : nullptr;
					const int64 Change = Now - (Before ? Int(*Before, NameIn(Before, State, Fact), Default) : Default);
					if (Change) Value = Number(N + Change);
				}
			}
			if (Value) Ensure(*Step, Family).SetField(Fact, Value);
			else if (Here) Gone.Add(MakeShared<FJsonValueString>(Fact));
		}
	if (Step->Values.IsEmpty() && Gone.IsEmpty()) return true;
	Step->SetStringField(TEXT("do"), TEXT("rule_carry_facts"));
	Step->SetStringField(TEXT("owner"), Holder);
	if (Gone.Num()) Step->SetArrayField(TEXT("clear"), Gone);
	Steps.Add(MakeShared<FJsonValueObject>(Step));
	return true;
}

/** Bring the records of one feature up to date. The release may have changed while the character was away. */
static bool Update(const FESGPortable& Portable, FRow& Records)
{
	for (const FString& Key : SortedKeys(Records))
	{
		const FRow& Record = *Obj(Records, Key);
		const FString Kind = Str(Record, TEXT("kind"));
		const int32* Version = Portable.Kinds.Find(Kind);
		if (!Version || Int(Record, TEXT("version")) >= *Version) continue;
		FRow& Mine = Ensure(Records, Key);
		if (!Portable.Update || !Portable.Update(Kind, int32(Int(Mine, TEXT("version"))), Ensure(Mine, TEXT("data")))) return false;
		Mine.SetNumberField(TEXT("version"), *Version);
	}
	return true;
}

/** Add the plan of the project to the steps of the features. */
static bool Append(const FRow& Plan, TArray<FValue>& Steps)
{
	if (Plan.Values.IsEmpty()) return true;
	if (Plan.HasField(TEXT("bind")) || Plan.HasField(TEXT("sql_reads"))) return false;
	TArray<FValue> Own;
	if (Plan.HasTypedField<EJson::Array>(TEXT("do"))) Own = Arr(Plan, TEXT("do"));
	else
	{
		auto Step = MakeShared<FRow>(Plan);
		Step->RemoveField(TEXT("when"));
		Own.Add(MakeShared<FJsonValueObject>(Step));
	}
	if (const auto When = Plan.TryGetField(TEXT("when")))
	{
		auto Refuse = MakeShared<FRow>();
		Refuse->SetStringField(TEXT("do"), TEXT("rule_refuse"));
		Refuse->SetStringField(TEXT("reason"), TEXT("condition"));
		auto Branch = MakeShared<FRow>();
		Branch->SetField(TEXT("when"), When);
		Branch->SetArrayField(TEXT("then"), Own);
		Branch->SetArrayField(TEXT("else"), {MakeShared<FJsonValueObject>(Refuse)});
		Own = {MakeShared<FJsonValueObject>(Branch)};
	}
	Steps.Append(Own);
	return true;
}
}

bool ESG::RegisterPortable(const FString& Feature, const FESGPortable& Portable)
{
	check(IsInGameThread());
	if (!Id(Feature) || !Portable.Pack || !Portable.Install || Portable.Kinds.IsEmpty() || Travel::Portables().Contains(Feature)) return false;
	for (const FString& Kind : Portable.Things) if (!Portable.Kinds.Contains(Kind)) return false;
	for (const auto& Other : Travel::Portables())
		for (const auto& Kind : Portable.Kinds) if (Other.Value.Kinds.Contains(Kind.Key)) return false;
	Travel::Portables().Add(Feature, Portable);
	return true;
}
void ESG::UnregisterPortable(const FString& Feature) { Travel::Portables().Remove(Feature); }
FString ESG::Travel::FeatureOf(const FString& Kind)
{
	for (const auto& Entry : Portables()) if (Entry.Value.Kinds.Contains(Kind)) return Entry.Key;
	return {};
}

void ESG::UseDeclaredTravel(FESGTransferPolicy& Policy, bool bPlayerHolds)
{
	using namespace Travel;
	const auto Project = Policy.Prepare;
	// A project with records of its own lists their kinds too, or leaves all of them open.
	if (!Project || !Policy.Versions.IsEmpty())
		for (const auto& Entry : Portables()) Policy.Versions.Append(Entry.Value.Kinds);
	Policy.Prepare = [Project, bPlayerHolds](const FESGTransfer& T, const FJsonObject& State, FJsonObject& Records, FJsonObject& Plan)
	{
		const FString& Holder = bPlayerHolds ? T.Player : T.Character;
		TArray<FString> Names;
		Portables().GenerateKeyArray(Names);
		TArray<FValue> Steps;
		FString Problem;
		// A new journey begins with what the character has now, not with the luggage of the last one.
		if (T.Stage == EStage::Depart) Records.Values.Reset();
		const bool bPack = T.Stage == EStage::Depart || T.Stage == EStage::Export;
		const bool bInstall = T.Stage != EStage::Visit;
		if (T.Stage == EStage::Admit) LeaveRest(Holder, State, Records);
		for (const FString& Feature : Opening::InOrder(MoveTemp(Names)))
		{
			const FESGPortable& Portable = Portables()[Feature];
			if (bInstall && !bPack && !Update(Portable, Records))
			{
				Plan.SetStringField(TEXT("refused"), TEXT("incompatible_projection"));
				return false;
			}
			if ((bPack && !Portable.Pack(T, Holder, State, Records, Problem)) || (bInstall && !Portable.Install(T, Holder, State, Records, Steps, Problem)))
			{
				Plan.SetStringField(TEXT("refused"), Problem);
				return false;
			}
		}
		FRow Own;
		if (Project && !Project(T, State, Records, Own))
		{
			Plan = Own;
			return false;
		}
		if (!Append(Own, Steps)) { Plan.SetStringField(TEXT("refused"), TEXT("invalid_plan")); return false; }
		if (Steps.Num()) Plan.SetArrayField(TEXT("do"), Steps);
		return true;
	};
}

void RegisterESGPortable()
{
	FESGPortable Facts;
	Facts.Kinds.Add(TEXT("facts"), 1);
	Facts.Pack = &ESG::Travel::PackFacts;
	Facts.Install = &ESG::Travel::InstallFacts;
	ESG::RegisterPortable(TEXT("rules"), Facts);
}
