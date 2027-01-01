// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLMapping.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS
#include "ESQLAssets.h"
#include "ESQLRowRef.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLMappingTest, "UnrealExtendedSQL.Runtime.StructMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLMappingTest::RunTest(const FString&)
{
	FESQLRecord Row;
	Row.PinIds = {TEXT("id_1"), TEXT("id_2"), TEXT("id_3"), TEXT("id_4"), TEXT("id_5")};
	Row.Columns = {TEXT("integer_value"), TEXT("type"), TEXT("text_value"), TEXT("blob_value"), TEXT("real_value")};
	Row.Values = {FESQLValue::Integer(MAX_int64), FESQLValue::Text(TEXT("Integer")),
		FESQLValue::Text(TEXT("caption")), FESQLValue::Blob({0, 255}), FESQLValue::Real(4.5)};
	FString Error;
	FESQLValue Out;
	TestTrue(TEXT("Automatic aliases, int64, enum, real and binary"), UESQLMapping::Read(Row, Out, Error) &&
		Out.Type == EESQLType::Integer && Out.IntegerValue == MAX_int64 && Out.BlobValue.Num() == 2 && Out.RealValue == 4.5);
	TMap<FString, FESQLValue> Inputs;
	TestTrue(TEXT("Command bindings"), UESQLMapping::Bind(Out, Inputs, Error) && Inputs.Num() == 5 &&
		Inputs.FindRef(TEXT("type")).TextValue == TEXT("Integer") && Inputs.FindRef(TEXT("integer_value")).IntegerValue == MAX_int64);
	FESQLMappingOptions Options;
	Options.Fields.Add(TEXT("Key"), TEXT("id_3"));
	FESQLRowRef Ref;
	TestTrue(TEXT("Explicit stable ID"), UESQLMapping::Read(Row, Ref, Error, Options) && Ref.Key == TEXT("caption"));
	Row.Values[2] = FESQLValue::Null();
	TestTrue(TEXT("Unexpected NULL does not mutate the output"), !UESQLMapping::Read(Row, Ref, Error, Options) && Ref.Key == TEXT("caption"));
	Options.bNullUsesDefault = true;
	TestTrue(TEXT("NULL default"), UESQLMapping::Read(Row, Ref, Error, Options) && Ref.Key.IsEmpty());
	TArray<FESQLRowRef> Refs;
	Refs.AddDefaulted();
	FESQLRecord Bad = Row;
	Bad.PinIds[2] = TEXT("wrong");
	TestTrue(TEXT("Array is atomic"), !UESQLMapping::ReadMany({Row, Bad}, Refs, Error, Options) && Refs.Num() == 1 && Error.Contains(TEXT("Row 1")));
	Options.Fields.Reset();
	Options.Fields.Add(TEXT("Path"), TEXT("id_3"));
	Row.Values[2] = FESQLValue::Text(TEXT("/Game/Shared/Example.Example"));
	FESQLLoadedAsset Asset;
	TestTrue(TEXT("Soft paths require no asset load"), UESQLMapping::Read(Row, Asset, Error, Options) && Asset.Path.ToString() == Row.Values[2].TextValue);
	Options.Fields.Reset();
	Options.Fields.Add(TEXT("Parts"), TEXT("id_3"));
	Row.Values[2] = FESQLValue::Text(TEXT("[7,null,\"name\"]"));
	FESQLKey Key;
	TestTrue(TEXT("Nested JSON array"), UESQLMapping::Read(Row, Key, Error, Options) && Key.Parts.Num() == 3 &&
		Key.Parts[0].IntegerValue == 7 && Key.Parts[1].Type == EESQLType::Null && Key.Parts[2].TextValue == TEXT("name"));
	TestTrue(TEXT("Array binding"), UESQLMapping::Bind(Key, Inputs, Error, Options) && Inputs.FindRef(TEXT("id_3")).Type == EESQLType::Text);
	Options.Fields.Reset();
	Options.Fields.Add(TEXT("Key"), TEXT("id_3"));
	Row.Values[2] = FESQLValue::Text(TEXT("{\"parts\":[7,null,\"name\"]}"));
	FESQLChange Change;
	TestTrue(TEXT("Top-level projection permits nested fields"), UESQLMapping::Read(Row, Change, Error, Options) && Change.Key == Key);
	TestTrue(TEXT("Nested JSON binding"), UESQLMapping::Bind(Change, Inputs, Error, Options) && Inputs.FindRef(TEXT("id_3")).TextValue.Contains(TEXT("parts")));
	Options = {};
#if WITH_EDITOR
	TestTrue(TEXT("Editor captures struct mapping"), UESQLMapping::FromMetadata(FESQLValue::StaticStruct(), Options, Error));
#endif
	Options.Overrides.Add(TEXT("TextValue"), TEXT("id_3"));
	Row.Columns[2] = TEXT("renamed");
	TestTrue(TEXT("Serialized override preserves automatic aliases"), UESQLMapping::Read(Row, Out, Error, Options) &&
		Out.IntegerValue == MAX_int64 && Out.TextValue == Row.Values[2].TextValue);
	return true;
}
#endif
