// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectProjectPrograms,TEXT("UnrealExtendedSQLGameplay.Effects.ProjectPrograms"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectProjectPrograms::RunTest(const FString& Parameters)
{
	using namespace ESG;
	FString Path, Text;
	if (!FParse::Value(FCommandLine::Get(),TEXT("ESGEffectDefs="),Path))
	{
		AddInfo(TEXT("Supply -ESGEffectDefs=<file> to run the private effect catalog comparison."));
		return true;
	}
	if (!TestTrue(TEXT("Load catalog"),FFileHelper::LoadFileToString(Text,*Path))) return false;
	const auto File=Parse(Text);
	const auto& Programs=Arr(*File,TEXT("programs"));
	if (!TestTrue(TEXT("Complete catalog"),Programs.Num()==65 && Obj(*File,TEXT("attributes")))) return false;
	FESGContext Build;
	FJsonObject Batch;
	TArray<TSharedPtr<FJsonValue>> Definitions;
	for (const auto& V : Programs)
	{
		if (V->Type!=EJson::Object || !Obj(*V->AsObject(),TEXT("definition"))) return false;
		Definitions.Add(V->AsObject()->TryGetField(TEXT("definition")));
	}
	Batch.SetArrayField(TEXT("effects"),Definitions);
	if (!TestTrue(TEXT("Compile all private definitions"),Build.Run(TEXT("effect_compile"),Batch))) return false;
	int32 Entries=0, Numeric=0, Links=0, Cooldowns=0, World=0, Inputs=0;
	for (const auto& V : Programs)
	{
		const auto& Row = *V->AsObject();
		const auto& D = *Obj(Row,TEXT("definition"));
		const auto Name = Str(D,TEXT("effect"));
		FESGContext C;
		C.Root = Clone(*Build.Root);
		C.Issuer=TEXT("player");
		FJsonObject Owner, Step, Query;
		Owner.SetStringField(TEXT("owner"),C.Issuer);
		Owner.SetField(TEXT("attributes"),File->TryGetField(TEXT("attributes")));
		if (!C.Run(TEXT("attribute_add"),Owner)) return false;
		Step.SetStringField(TEXT("effect"),Name);
		Step.SetStringField(TEXT("owner"),C.Issuer);
		Step.SetNumberField(TEXT("level"),Num(Row,TEXT("level")));
		Step.SetNumberField(TEXT("copies"),3);
		Step.SetField(TEXT("inputs"),Row.TryGetField(TEXT("inputs")));
		if (!C.Run(TEXT("effect_apply"),Step))
		{
			AddError(Name+TEXT(" ")+C.Error);
			return false;
		}
		if (Int(D,TEXT("period_ms")))
		{
			C.Now=Int(D,TEXT("duration_ms"));
			if (!C.Run(TEXT("effect_advance"),FJsonObject())) return false;
			if (!C.Run(TEXT("effect_find"),Step) || Int(*C.Output,TEXT("count"))!=0) return false;
		}
		const auto* Expected=Obj(Row,TEXT("expected"));
		if (!Expected || !Obj(Row,TEXT("inputs"))) return false;
		Inputs+=Obj(Row,TEXT("inputs"))->Values.Num();
		if (!Expected->Values.IsEmpty())
		{
			++Numeric;
			for (const auto& Amount : Expected->Values)
			{
				++Entries;
				Query.SetStringField(TEXT("owner"),C.Issuer);
				Query.SetStringField(TEXT("attribute"),Amount.Key);
				if (!C.Run(TEXT("attribute_amount"),Query)) return false;
				TestTrue(Name+TEXT("/")+Amount.Key,FMath::IsNearlyEqual(Num(*C.Output,TEXT("amount")),Amount.Value->AsNumber(),1.e-7));
			}
		}
		else if (!Str(Row,TEXT("weapon")).IsEmpty())
		{
			++Links;
			if (Str(D,TEXT("lifetime"))!=TEXT("endless")) continue;
			Step.SetNumberField(TEXT("level"),1);
			if (!C.Run(TEXT("effect_apply"),Step)) return false;
			auto End = C.Output;
			if (!C.Run(TEXT("effect_levels"),Step)) return false;
			TestEqual(TEXT("Combined levels ")+Name,Int(*C.Output,TEXT("value")),int64(4));
			if (!C.Run(TEXT("effect_remove"),*End) || !C.Run(TEXT("effect_levels"),Step)) return false;
			TestEqual(TEXT("Persistent level ")+Name,Int(*C.Output,TEXT("value")),int64(3));
		}
		else if (Name.StartsWith(TEXT("cooldown_item_")))
		{
			++Cooldowns;
			const bool Again = C.Run(TEXT("effect_apply"),Step);
			TestTrue(TEXT("Second cooldown refused ")+Name,!Again && C.Error==TEXT("stack_full"));
		}
		else if (Name==TEXT("effect_potion_area_use")) ++World;
		else return false;
	}
	TestTrue(TEXT("All modifier outcomes and item inputs"),Numeric==33 && Entries==39 && Inputs==8);
	TestTrue(TEXT("All remaining paths"),Links==22 && Cooldowns==9 && World==1);
	AddInfo(TEXT("Executed 65 effects, compared 39 modifiers and checked 22 weapon links."));
	return true;
}
#endif
