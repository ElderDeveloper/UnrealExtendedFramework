// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeUpgradeProjectSets, TEXT("UnrealExtendedSQLGameplay.Attributes.UpgradeProjectSets"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGAttributeUpgradeProjectSets::RunTest(const FString& Parameters)
{
	using namespace ESG;
	FString Path, Text;
	if (!FParse::Value(FCommandLine::Get(),TEXT("ESGAttributeDefs="),Path))
	{
		AddInfo(TEXT("Private project fixture unavailable. Supply -ESGAttributeDefs=<file> to exercise the extracted catalog."));
		return true;
	}
	if (!TestTrue(TEXT("Read private fixture"),FFileHelper::LoadFileToString(Text,*Path))) return false;
	const auto File = Parse(Text);
	const auto* Mapping = Obj(*File,TEXT("mapping"));
	const auto* Sets = Obj(*File,TEXT("sets"));
	if (!TestTrue(TEXT("Explicit map and all authored sets"),Mapping && Mapping->Values.Num()==80 && Sets && Sets->Values.Num()==841))
		return false;
	TSet<FString> Destinations;
	for (const auto& Pair : Mapping->Values)
	{
		const auto Name = Str(*Mapping,Pair.Key);
		if (!TestTrue(TEXT("Collision-free key ")+Pair.Key,Id(Name) && !Destinations.Contains(Name))) return false;
		Destinations.Add(Name);
	}
	auto Writer = [](FESGContext& C, const FJsonObject& A){ return C.Run(TEXT("attribute_change"),A); };
	if (!FESGContext::Register(TEXT("fixture_packaging"),TEXT("upgrade_packaging"),Writer)) return false;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_packaging")); };
	if (!FESGContext::Register(TEXT("fixture_haggle"),TEXT("upgrade_haggle"),Writer)) return false;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_haggle")); };
	int32 Held = 0, Empty = 0;
	for (const auto& Pair : Sets->Values)
	{
		const auto* Values = Obj(*Sets,Pair.Key);
		if (!TestTrue(TEXT("Valid set ")+Pair.Key,Values && Id(Pair.Key))) return false;
		FESGContext C;
		C.Issuer = TEXT("host");
		FJsonObject Start;
		Start.SetStringField(TEXT("owner"),TEXT("test"));
		Ensure(Ensure(Start,TEXT("attributes")),TEXT("legacy")).SetNumberField(TEXT("amount"),1);
		if (!C.Run(TEXT("attribute_add"),Start)) return false;
		FJsonObject A;
		A.SetStringField(TEXT("do"),TEXT("attribute_sync"));
		A.SetStringField(TEXT("owner"),TEXT("test"));
		A.SetStringField(TEXT("set"),Pair.Key);
		A.SetNumberField(TEXT("generation"),1);
		A.SetNumberField(TEXT("owner_revision"),1);
		A.SetNumberField(TEXT("from"),0);
		A.SetNumberField(TEXT("version"),1);
		A.SetNumberField(TEXT("schema"),1);
		A.SetNumberField(TEXT("fold"),2);
		A.SetArrayField(TEXT("retire"),{MakeShared<FJsonValueString>(TEXT("legacy"))});
		auto& Target = Ensure(A,TEXT("attributes"));
		for (const auto& Field : Values->Values)
		{
			const auto Name = Str(*Mapping,Field.Key);
			if (Name.IsEmpty() || Field.Value->Type != EJson::Number) return false;
			auto& D = Ensure(Target,Name);
			D.SetNumberField(TEXT("amount"),Field.Value->AsNumber());
			if (Name == TEXT("health") || Name == TEXT("patience"))
			{
				D.SetStringField(TEXT("kind"),TEXT("pool"));
				D.SetStringField(TEXT("cap_id"),TEXT("max_")+Name);
				D.SetStringField(TEXT("when_cap_changes"),TEXT("keep_share"));
			}
			if (Name == TEXT("fame")) D.SetNumberField(TEXT("minimum"),0);
			if (Name == TEXT("packaging_mastery") || Name == TEXT("haggle_insist_charges"))
			{
				const bool Packaging = Name == TEXT("packaging_mastery");
				const auto* Module = Packaging ? TEXT("fixture_packaging") : TEXT("fixture_haggle");
				D.SetStringField(TEXT("writer"),TEXT("domain_owned"));
				D.SetStringField(TEXT("provider"),Module);
				D.SetBoolField(TEXT("whole"),true);
				D.SetNumberField(TEXT("minimum"),Packaging ? 1 : 0);
				if (Packaging) D.SetNumberField(TEXT("maximum"),5);
				auto& Contract = Ensure(Ensure(A,TEXT("providers")),Module);
				Contract.SetStringField(TEXT("action"),Packaging ? TEXT("upgrade_packaging") : TEXT("upgrade_haggle"));
				Contract.SetNumberField(TEXT("version"),1);
			}
		}
		if (!C.Run(TEXT("rule_plan"),A))
		{
			AddError(Pair.Key+TEXT(" ")+C.Error);
			return false;
		}
		auto& Owner = Ensure(Ensure(C.State(TEXT("attributes")),TEXT("owners")),TEXT("test"));
		const auto& Fields = Ensure(Owner,TEXT("attributes"));
		if (Fields.Values.Num()!=Values->Values.Num()) return false;
		if (Fields.Values.IsEmpty()) ++Empty;
		for (const auto& Field : Values->Values)
		{
			const auto* D = Obj(Fields,Str(*Mapping,Field.Key));
			if (!D || Num(*D,TEXT("amount"),1.e101)!=Field.Value->AsNumber()) return false;
			++Held;
		}
		if (Pair.Key==TEXT("player"))
			TestTrue(TEXT("Missing, zero and sentinel"),!Fields.HasField(TEXT("battle_power")) && Obj(Fields,TEXT("attack")) && Num(*Obj(Fields,TEXT("attack")),TEXT("amount"),1)==0 &&
				Obj(Fields,TEXT("craft_charges_day")) && Num(*Obj(Fields,TEXT("craft_charges_day")),TEXT("amount"))==-1);
		const auto Before = Json(Owner);
		if (!C.Run(TEXT("rule_plan"),A) || Bool(*C.Output,TEXT("changed")) || Before!=Json(Owner)) return false;
	}
	TestEqual(TEXT("Explicit empty set"),Empty,1);
	TestEqual(TEXT("Present values"),Held,7575);
	AddInfo(FString::Printf(TEXT("Restored %d held attributes from %d sets and checked each repeat open"),Held,Sets->Values.Num()));
	return true;
}
#endif
