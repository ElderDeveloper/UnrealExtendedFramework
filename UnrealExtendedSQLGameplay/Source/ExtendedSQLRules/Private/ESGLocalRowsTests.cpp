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
	// A deadline selects its owners after all generations are known and before
	// fields are attached. A rejected projection must have no observable writes.
	const FAdvanceOwners Pick = [](const FJsonObject& State,int64 Through,TSet<FString>& Owners)
	{
		const auto* Module = Obj(State,TEXT("attributes"));
		const auto* All = Module ? Obj(*Module,TEXT("owners")) : nullptr;
		if (!All || All->Values.Num()!=3 || Through!=42) return false;
		for (const auto& Pair : All->Values)
		{
			const auto* Header = Obj(*All,Pair.Key);
			const auto* Fields = Header ? Obj(*Header,TEXT("attributes")) : nullptr;
			if (!Fields || !Fields->Values.IsEmpty() || Int(*Header,TEXT("generation"))!=1) return false;
		}
		Owners.Add(TEXT("two"));
		return true;
	};
	Storage::FImage Rejected;
	TestFalse(TEXT("Selector can request the full path"),Rejected.DecodeRows(Source,nullptr,Pick,41));
	int32 Minimum = 0;
	for (FAdvanceOwners Choose : TArray<FAdvanceOwners>{nullptr,Pick})
	{
		int32 Low=0, High=1024;
		while (High-Low>1)
		{
			Storage::FImage Image;
			if (!TestTrue(TEXT("Owner header selection"),Image.DecodeRows(Source,nullptr,Choose,42))) return false;
			TestEqual(TEXT("All owner headers are present"),Image.RetainedOwners,0);
			TestEqual(TEXT("Only idle fields skipped"),Image.RetainedRows,Choose?2:0);
			const auto& All = Ensure(Ensure(*Image.Root,TEXT("attributes")),TEXT("owners"));
			for (const auto& Pair : All.Values)
			{
				const auto* Fields = Obj(*Pair.Value->AsObject(),TEXT("attributes"));
				TestTrue(TEXT("Exactly selected fields loaded"), Fields && Fields->HasField(TEXT("hp"))==(!Choose || Pair.Key==TEXT("two")));
			}
			FESQLLimits Limits;
			Limits.MaxResultBytes = (High+Low)/2;
			FESQLCommand Batch;
			const auto Result=Image.AppendChanges(TEXT("room"),*Image.Root,Limits,Batch);
			if (Result.IsEmpty()) High=Limits.MaxResultBytes;
			else
			{
				TestEqual(TEXT("Byte budget refusal"),Result,FString(TEXT("scope_too_large")));
				Low=Limits.MaxResultBytes;
			}
			TestTrue(TEXT("Idle fields issue no rewrite or removal"),Batch.Statements.IsEmpty());
		}
		if (!Choose) Minimum=High;
		else TestTrue(TEXT("Same exact capacity at both boundaries"),High==Minimum && High<1024);
	}
	for (int64 Value : TArray<int64>{MIN_int32,MAX_int32,-9007199254740991LL,9007199254740991LL})
	{
		FString Encoded=TEXT("key:");
		AppendInteger(Encoded,Value);
		TestEqual(TEXT("Projection keeps full decimal range"),Encoded,TEXT("key:")+LexToString(Value));
	}
	Plan->SetObjectField(TEXT("when"),MakeShared<FJsonObject>());
	Storage::FImage Guarded;
	TestTrue(TEXT("conditional plans load all owners"),Guarded.DecodeRows(Source,&*Plan) && !Guarded.RetainedOwners);
	return true;
}
#endif
