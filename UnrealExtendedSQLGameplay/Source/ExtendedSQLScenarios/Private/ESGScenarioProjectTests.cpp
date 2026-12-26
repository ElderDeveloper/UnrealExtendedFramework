// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"

namespace ESG::Scenarios::Matrix
{
static bool Matches(const FJsonObject& Value, const FJsonObject& Checks)
{
	for (const auto& Pair : Checks.Values)
	{
		TArray<FString> Path;
		Pair.Key.ParseIntoArray(Path,TEXT("."),false);
		const auto* Row=&Value;
		for (int32 I=0; Row && I<Path.Num()-1; ++I) Row=Obj(*Row,Path[I]);
		if (!Row || Path.IsEmpty()) return false;
		const auto Actual=Row->TryGetField(Path.Last());
		if (!Actual || Actual->Type!=Pair.Value->Type) return false;
		switch (Actual->Type)
		{
		case EJson::String: if (!Actual->AsString().Equals(Pair.Value->AsString())) return false; break;
		case EJson::Boolean: if (Actual->AsBool()!=Pair.Value->AsBool()) return false; break;
		case EJson::Number: if (Actual->AsNumber()!=Pair.Value->AsNumber()) return false; break;
		default: return false;
		}
	}
	return true;
}

static bool Assignment(const FJsonObject& Spec,const FJsonObject& Result)
{
	const auto* Bindings=Obj(Spec,TEXT("bindings"));
	const auto* Branches=Obj(Result,TEXT("branches"));
	if (!Bindings || !Branches || Bindings->Values.Num()!=13 || Branches->Values.Num()!=13) return false;
	TSet<FString> Quests, Places;
	for (const auto& Pair : Bindings->Values)
	{
		const auto* Binding=Obj(*Bindings,Pair.Key);
		const auto* Branch=Obj(*Branches,Pair.Key);
		if (!Binding || !Branch || !Id(Str(*Binding,TEXT("quest"))) ||
			!Id(Str(*Binding,TEXT("start"))) || !Id(Str(*Binding,TEXT("done")))) return false;
		const auto Site=Str(*Branch,TEXT("site"));
		Quests.Add(Str(*Binding,TEXT("quest")));
		if (!Id(Site) || Places.Contains(Site)) return false;
		Places.Add(Site);
		if (Pair.Key==Str(Spec,TEXT("lost")))
		{
			if (Site!=TEXT("fallback") || !Bool(*Branch,TEXT("alternate"))) return false;
			continue;
		}
		const auto* Match=Obj(*Bindings,Site.Mid(2));
		if (!Match || Bool(*Branch,TEXT("alternate"))) return false;
		for (const auto& Need : Arr(*Binding,TEXT("tags")))
			if (!Arr(*Match,TEXT("tags")).ContainsByPredicate([&](const auto& Tag){ return Tag->AsString()==Need->AsString(); })) return false;
	}
	return Quests.Num()==12;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioProjectWorld,TEXT("UnrealExtendedSQLGameplay.Scenarios.ProjectWorld"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioProjectWorld::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Scenarios::Matrix;
	FString Path, Text;
	if (!FParse::Value(FCommandLine::Get(),TEXT("ESGWorldFixture="),Path))
	{
		AddInfo(TEXT("Skipped private scenarios. Supply -ESGWorldFixture=<file>."));
		return true;
	}
	TSharedPtr<FJsonObject> Root;
	if (!TestTrue(TEXT("Private scenario catalog"),FFileHelper::LoadFileToString(Text,*Path) && Decode(Text,Root) &&
		Int(*Root,TEXT("version"))==1 && Arr(*Root,TEXT("cases")).Num()==17)) return false;
	FJsonObject Archive;
	Archive.SetStringField(TEXT("source"),Str(*Root,TEXT("source")));
	int32 Draws=0, House=0, Surveys=0, Cuts=0, Decisions=0;
	TSet<FString> Seen;
	for (const auto& Entry : Arr(*Root,TEXT("cases")))
	{
		if (Entry->Type!=EJson::Object) return false;
		const auto& Spec=*Entry->AsObject();
		const auto Name=Str(Spec,TEXT("name")), Kind=Str(Spec,TEXT("kind"));
		if (!Id(Name) || Seen.Contains(Name) || Arr(Spec,TEXT("steps")).IsEmpty()) return false;
		Seen.Add(Name);
		if (Kind==TEXT("survey")) ++Surveys;
		else if (Kind==TEXT("house") || Kind==TEXT("pool")) { ++Draws; House+=Kind==TEXT("house"); }
		else if (Kind!=TEXT("none")) return false;
		TArray<TSharedPtr<FJsonValue>> Baseline;
		for (int32 Pass=0; Pass<2; ++Pass)
		{
			ESG::Tests::FSQLFixture SQL(*this);
			if (!SQL.Open()) return false;
			int32 Index=0;
			for (const auto& Value : Arr(Spec,TEXT("steps")))
			{
				if (Value->Type!=EJson::Object) return false;
				const auto& Step=*Value->AsObject();
				FESGRequest R;
				R.Scope=TEXT("competition");
				R.Request=Str(Step,TEXT("key"));
				R.Issuer=Str(Step,TEXT("actor"));
				R.Input=Str(Step,Pass && Step.HasField(TEXT("shuffled")) ? TEXT("shuffled") : TEXT("plan"));
				R.Now=Int(Step,TEXT("now"));
				const auto Result=SQL.Run(R);
				const auto Reason=Str(Step,TEXT("reason"));
				const auto Label=Name+TEXT(" ")+R.Request+TEXT(" ")+Result.Reason;
				const auto* Expect=Obj(Step,TEXT("expect"));
				auto Output=Parse(Result.Output);
				if (!TestTrue(Label,Result.bTerminal && !Result.bReplay && Result.bAccepted==Reason.IsEmpty() &&
					Result.Reason==Reason && Expect && Matches(*Output,*Expect))) return false;
				if (R.Request==TEXT("assign") && !TestTrue(TEXT("Unique suitable assignments and one fallback"),Assignment(Spec,*Output))) return false;
				auto Receipt=MakeShared<FJsonObject>();
				Receipt->SetStringField(TEXT("request"),R.Request);
				Receipt->SetStringField(TEXT("reason"),Result.Reason);
				Receipt->SetNumberField(TEXT("revision"),Result.Revision);
				Receipt->SetNumberField(TEXT("step"),Result.Step);
				Receipt->SetObjectField(TEXT("output"),Output);
				Receipt->SetArrayField(TEXT("events"),Result.Events);
				if (!Pass)
				{
					++Decisions;
					Baseline.Add(MakeShared<FJsonValueObject>(Receipt));
				}
				else
				{
					if (!TestTrue(Label+TEXT(" event and receipt equality"),
						Json(*Receipt).Equals(Json(*Baseline[Index]->AsObject()),ESearchCase::CaseSensitive))) return false;
					if (Bool(Step,TEXT("restart")))
					{
						if (!SQL.Reopen()) return false;
						const auto Replayed=SQL.Run(R);
						if (!TestTrue(Label+TEXT(" recovered original outcome"),Replayed.bReplay &&
							Replayed.bAccepted==Result.bAccepted && Replayed.Reason==Result.Reason &&
							Replayed.Revision==Result.Revision && Replayed.Output==Result.Output && Replayed.Events.IsEmpty())) return false;
						++Cuts;
					}
				}
				++Index;
			}
		}
		Ensure(Archive,TEXT("histories")).SetArrayField(Name,MoveTemp(Baseline));
	}
	if (!TestTrue(TEXT("Full scenario matrix"),House==4 && Draws==10 && Surveys==1 && Cuts>0)) return false;
	FString OutputPath;
	if (FParse::Value(FCommandLine::Get(),TEXT("ESGWorldTrace="),OutputPath) &&
		!TestTrue(TEXT("Private scenario trace"),FFileHelper::SaveStringToFile(Json(Archive),*OutputPath,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))) return false;
	AddInfo(FString::Printf(TEXT("ProjectWorld quests=12 cards=13 games=16 house=%d draws=%d decisions=%d reopened=%d source=%s"),
		House,Draws,Decisions,Cuts,*Str(*Root,TEXT("source"))));
	return true;
}
#endif
