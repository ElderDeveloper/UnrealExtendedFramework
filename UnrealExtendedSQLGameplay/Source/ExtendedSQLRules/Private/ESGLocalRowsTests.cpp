// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGStorage.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLocalRows, "UnrealExtendedSQLGameplay.Rules.LocalOwnerBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGLocalRows::RunTest(const FString&)
{
	using namespace ESG;
	using V=FESQLValue;
	const auto Plan=Parse(TEXT(R"({"do":"attribute_settle","steps":[{"do":"attribute_change","owner":"one","attribute":"hp","amount":-1}]})"));
	FESQLResult Source;
	auto Add=[&](int32 Kind,const TCHAR* Module,const TCHAR* Family,const TCHAR* Entity,const TCHAR* Body,int64 Rev)
	{
		Source.Rows.Add({V::Integer(Kind),V::Text(Module),V::Text(Family),V::Text(Entity),V::Text(Body),V::Integer(Rev),V::Integer(0),V::Null(),V::Null(),V::Null()});
	};
	Add(1,TEXT(""),TEXT(""),TEXT(""),TEXT(""),1);
	Add(2,TEXT("attributes"),TEXT(""),TEXT(""),TEXT(R"({"owners":{}})"),2);
	for (auto* Name : {TEXT("one"),TEXT("two"),TEXT("three")})
	{
		// Children may precede their parent in a compound query.
		Add(8,TEXT("attributes"),Name,TEXT("hp"),TEXT("{}"),1);
		auto& Row=Source.Rows.Last();
		Row[6]=V::Null();
		Row[7]=V::Real(7);
		Row[8]=V::Real(7);
		Add(7,TEXT("attributes"),Name,TEXT(""),TEXT(R"({"attributes":{}})"),1);
		Source.Rows.Last()[6]=V::Integer(1);
	}
	for (int32 Limit=7; Limit<=8; ++Limit)
	{
		FESQLLimits Limits;
		Limits.MaxRows=Limit;
		int64 Bytes=0;
		for (bool Reduced : {false,true})
		{
			Storage::FImage Image;
			if (!TestTrue(TEXT("read"),Image.DecodeRows(Source,Reduced?&*Plan:nullptr))) return false;
			TestEqual(TEXT("omitted two untouched owners"),Image.RetainedOwners,Reduced?2:0);
			FESQLCommand Batch;
			const auto Result=Image.AppendChanges(TEXT("room"),*Image.Root,Limits,Batch);
			TestTrue(TEXT("same row limit"),(Limit==7 ? Result==TEXT("scope_too_large") : Result.IsEmpty()) && Batch.Statements.IsEmpty());
			Bytes+=Image.RetainedBytes;
		}
		TestTrue(TEXT("omitted bytes accounted for"),Bytes>0);
	}
	Plan->SetObjectField(TEXT("when"),MakeShared<FJsonObject>());
	Storage::FImage Guarded;
	TestTrue(TEXT("conditional plans load all owners"),Guarded.DecodeRows(Source,&*Plan) && !Guarded.RetainedOwners);
	return true;
}
#endif
