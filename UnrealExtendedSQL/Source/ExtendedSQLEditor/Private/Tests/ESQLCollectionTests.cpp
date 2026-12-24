// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCollectionFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLCollectionsTest, "UnrealExtendedSQL.Runtime.CollectionMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLCollectionsTest::RunTest(const FString&)
{
	FString Error;
	FESQLMappingOptions Options;
	if (!UESQLMapping::FromMetadata(FESQLCollectionFixture::StaticStruct(), Options, Error))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("Nested metadata visible without indices"), Options.NestedOverrides.Num() == 2 &&
		Options.NestedOverrides.FindRef(TEXT("Entries.Quantity")) == TEXT("amount") &&
		Options.NestedOverrides.FindRef(TEXT("List.Quantity")) == TEXT("amount"));
	FESQLCollectionFixture Original;
	auto& Entry = Original.Entries.Add(TEXT("z"));
	Entry.Quantity = MAX_int64;
	Entry.Details = {FESQLValue::Null(), FESQLValue::Blob({0, 12, 255}), FESQLValue::Integer(MIN_int64),
		FESQLValue::Real(1.), FESQLValue::Text(TEXT("123")), FESQLValue::Blob({})};
	Original.List.Add(Entry);
	Original.Entries.Add(TEXT("a")).Quantity = MIN_int64;
	Original.Labels.Add(TEXT("blue"));
	Original.Labels.Add(TEXT("amber"));
	TMap<FString, FESQLValue> Bound, Other;
	if (!UESQLMapping::Bind(Original, Bound, Error, Options))
	{
		AddError(Error);
		return false;
	}
	const FString Map = Bound.FindRef(TEXT("entries")).TextValue;
	TestTrue(TEXT("Map alias and key order"), Map.Contains(TEXT("\"amount\"")) &&
		Map.Find(TEXT("\"a\"")) < Map.Find(TEXT("\"z\"")));
	FESQLRecord Row;
	for (const auto& Pair : Bound)
	{
		Row.PinIds.Add(Pair.Key);
		Row.Values.Add(Pair.Value);
	}
	FESQLCollectionFixture Out;
	if (!UESQLMapping::Read(Row, Out, Error, Options))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("Lossless nested SQL values"), Out.List.Num() == 1 &&
		Out.List[0].Details == Original.List[0].Details && Out.List[0].Quantity == MAX_int64 &&
		Out.Entries.FindRef(TEXT("a")).Quantity == MIN_int64 && Out.Labels.Num() == 2);
	TestTrue(TEXT("Deterministic output"), UESQLMapping::Bind(Out, Other, Error, Options) && Bound.OrderIndependentCompareEqual(Other));
	const int32 LabelIndex = Row.PinIds.IndexOfByKey(TEXT("labels"));
	const int32 MapIndex = Row.PinIds.IndexOfByKey(TEXT("entries"));
	if (LabelIndex < 0 || MapIndex < 0) return false;
	Row.Values[LabelIndex] = FESQLValue::Text(TEXT(R"(["blue","BLUE"])"));
	TestTrue(TEXT("Duplicate reflected set member rejected atomically"), !UESQLMapping::Read(Row, Out, Error, Options) &&
		Error.Contains(TEXT("Duplicate set")) && Out.Labels.Num() == 2);
	Row.Values[LabelIndex] = Bound.FindRef(TEXT("labels"));
	Row.Values[MapIndex] = FESQLValue::Text(TEXT(R"([["x",{"amount":1,"details":[]}],["x",{"amount":2,"details":[]}]])"));
	TestTrue(TEXT("Duplicate map key rejected atomically"), !UESQLMapping::Read(Row, Out, Error, Options) &&
		Error.Contains(TEXT("Duplicate map")) && Out.Entries.Num() == 2);
	Options.NestedOverrides.Add(TEXT("Entries.Unknown"), TEXT("unknown"));
	TestFalse(TEXT("Invalid nested override rejected"), UESQLMapping::Bind(Original, Other, Error, Options));
	return !HasAnyErrors();
}

#endif
