// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"
#include "ESGTraits.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTraitsMigration, TEXT("UnrealExtendedSQLGameplay.Traits.Migration"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGTraitsMigration::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"rule_trait_register\",\"trait\":\"equipment\",\"version\":1,\"owners\":[\"item\"],\"fields\":{\"durability\":{\"type\":\"int\",\"min\":0,\"max\":100,\"default\":50},\"stats\":{\"type\":\"struct\",\"fields\":{\"bonus\":{\"type\":\"real\",\"default\":1},\"active\":{\"type\":\"bool\",\"default\":false}}}}}"));
	T.Execute(TEXT("{\"do\":\"rule_trait_template\",\"trait\":\"equipment\",\"template\":\"base\",\"values\":{\"stats\":{\"bonus\":1.5}}}"));
	T.Execute(TEXT("{\"do\":\"rule_trait_template\",\"trait\":\"equipment\",\"template\":\"rare\",\"values\":{\"stats\":{\"active\":true}},\"parent\":\"base\"}"));
	T.Execute(TEXT("{\"do\":\"rule_trait_set\",\"trait\":\"equipment\",\"owner_type\":\"item\",\"owner\":\"sword\",\"template\":\"rare\",\"values\":{\"durability\":90}}"));
	T.Restart();
	T.Execute(TEXT("{\"do\":\"rule_trait_register\",\"trait\":\"equipment\",\"version\":2,\"owners\":[\"item\"],\"fields\":{\"wear\":{\"type\":\"int\",\"min\":0,\"max\":100,\"default\":50},\"stats\":{\"type\":\"struct\",\"fields\":{\"bonus\":{\"type\":\"real\",\"default\":1},\"active\":{\"type\":\"bool\",\"default\":false}}}},\"renames\":{\"durability\":\"wear\"}}"));
	T.Execute(TEXT("{\"do\":\"rule_trait_read\",\"trait\":\"equipment\",\"owner_type\":\"item\",\"owner\":\"sword\"}"));
	const auto* Values = Obj(*T.Result,TEXT("values"));
	const auto* Stats = Values ? Obj(*Values,TEXT("stats")) : nullptr;
	TestTrue(TEXT("Nested layers preserved"), Stats && Bool(*Stats,TEXT("active")) && Num(*Stats,TEXT("bonus"))==1.5 && Int(*Values,TEXT("wear"))==90);
	FESQLRecord Record;
	TestTrue(TEXT("Typed row"), UESGTraits::ResolvedTraitRecord(Json(*T.Result),TEXT("equipment"),2,Record) && Record.PinIds.Num()==2 && Record.Values.Last().IntegerValue==90);
	TestFalse(TEXT("Version handshake"), UESGTraits::ResolvedTraitRecord(Json(*T.Result),TEXT("equipment"),1,Record));
	T.Execute(TEXT("{\"do\":\"rule_trait_set\",\"trait\":\"equipment\",\"owner_type\":\"item\",\"owner\":\"shield\",\"template\":\"rare\",\"values\":{\"durability\":90},\"version\":1}"));
	T.Execute(TEXT("{\"do\":\"rule_trait_set\",\"trait\":\"equipment\",\"owner_type\":\"vehicle\",\"owner\":\"sword\",\"template\":\"rare\",\"values\":{\"durability\":90},\"version\":1}"), 0, TEXT("alice"), TEXT("trait_owner"));
	T.Execute(TEXT("{\"do\":\"rule_trait_set\",\"trait\":\"equipment\",\"owner_type\":\"item\",\"owner\":\"sword\",\"template\":\"rare\",\"values\":{\"wear\":true}}"), 0, TEXT("alice"), TEXT("invalid_trait_value"));
	T.Execute(TEXT("{\"do\":\"rule_trait_set\",\"trait\":\"equipment\",\"owner_type\":\"item\",\"owner\":\"sword\",\"template\":\"rare\",\"values\":{\"wear\":101}}"), 0, TEXT("alice"), TEXT("invalid_trait_value"));
	T.Execute(TEXT("{\"do\":\"rule_trait_set\",\"trait\":\"equipment\",\"owner_type\":\"item\",\"owner\":\"sword\",\"template\":\"rare\",\"values\":{\"x\":7}}"), 0, TEXT("alice"), TEXT("unknown_trait_field"));
	T.Execute(TEXT("{\"do\":\"rule_trait_template\",\"trait\":\"equipment\",\"template\":\"base\",\"values\":{\"stats\":{\"bonus\":1.5}},\"parent\":\"rare\"}"), 0, TEXT("alice"), TEXT("trait_inheritance"));
	T.Execute(TEXT("{\"do\":\"rule_trait_set\",\"trait\":\"equipment\",\"owner_type\":\"item\",\"owner\":\"sword\",\"template\":\"rare\",\"values\":{\"durability\":10,\"wear\":20},\"version\":1}"), 0, TEXT("alice"), TEXT("trait_conflict"));
	T.Execute(TEXT("{\"do\":\"rule_trait_register\",\"trait\":\"equipment\",\"version\":3,\"owners\":[\"item\"],\"fields\":{\"wear\":{\"type\":\"int\",\"min\":0,\"max\":75,\"default\":50},\"stats\":{\"type\":\"struct\",\"fields\":{\"bonus\":{\"type\":\"real\",\"default\":1},\"active\":{\"type\":\"bool\",\"default\":false}}}},\"renames\":{}}"), 0, TEXT("alice"), TEXT("invalid_trait_value"));
	T.Execute(TEXT("{\"do\":\"rule_trait_read\",\"trait\":\"equipment\",\"owner_type\":\"item\",\"owner\":\"sword\"}"));
	return true;
}
#endif
