// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGStorage.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

namespace ESG::Tests
{
	using V = FESQLValue;
	static void AddRow(FESQLResult& Source, int32 Kind, const TCHAR* Module, const TCHAR* Family, const TCHAR* Entity, const TCHAR* Body, int64 Rev)
	{
		Source.Rows.Add({V::Integer(Kind),V::Text(Module),V::Text(Family),V::Text(Entity),V::Text(Body),V::Integer(Rev),V::Integer(0),V::Null(),V::Null(),V::Null()});
	}
	static FESQLResult ThreeOwners()
	{
		FESQLResult Source;
		AddRow(Source,1,TEXT(""),TEXT(""),TEXT(""),TEXT(""),1);
		AddRow(Source,2,TEXT("attributes"),TEXT(""),TEXT(""),TEXT(R"({"owners":{}})"),Storage::NewestLayout);
		AddRow(Source,2,TEXT("rules"),TEXT(""),TEXT(""),TEXT(R"({"groups":{},"history":{},"seq":0,"trimmed":0})"),Storage::NewestLayout);
		AddRow(Source,5,TEXT("rules"),TEXT("groups"),TEXT("crew"),TEXT(R"({"v":{"ada":true}})"),0);
		for (auto* Name : {TEXT("one"),TEXT("two"),TEXT("three")})
		{
			// Children may precede their parent in a compound query.
			AddRow(Source,8,TEXT("attributes"),Name,TEXT("hp"),TEXT("{}"),1);
			auto& Row = Source.Rows.Last();
			Row[6] = V::Null();
			Row[7] = V::Real(7);
			Row[8] = V::Real(7);
			AddRow(Source,7,TEXT("attributes"),Name,TEXT(""),TEXT(R"({"attributes":{}})"),1);
			Source.Rows.Last()[6] = V::Integer(1);
		}
		return Source;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSharedRows, "UnrealExtendedSQLGameplay.Rules.SharedRows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSharedRows::RunTest(const FString&)
{
	using namespace ESG;
	const auto Source = Tests::ThreeOwners();
	const auto Before = Storage::DecodeScope(Source);
	if (!TestTrue(TEXT("Complete read"),Before && Before->Revision==1 && Before->Rows==10)) return false;
	const FString Original = Json(*Before->Root);
	const FESQLLimits Limits;

	// A reader changes nothing and writes nothing.
	auto Same = Share(*Before->Root);
	Ensure(Ensure(*Same,TEXT("attributes")),TEXT("owners"));
	FESQLCommand Quiet;
	Storage::FScopePtr Kept;
	TestTrue(TEXT("An unchanged scope writes no row"),Storage::Difference(*Before,TEXT("room"),Same,5,Limits,Quiet,Kept).IsEmpty() &&
		Quiet.Statements.IsEmpty() && Kept && Kept->Rows==Before->Rows && Kept->Bytes==Before->Bytes && Kept->Revision==2 && Kept->Clock==5);

	// The headers of an earlier layout are raised with the first plan that writes, whatever it touches.
	auto Old = Source;
	for (auto& Row : Old.Rows) if (Row[0].IntegerValue==2) Row[5] = FESQLValue::Integer(Storage::OldestLayout);
	const auto Earlier = Storage::DecodeScope(Old);
	FESQLCommand Raise;
	Storage::FScopePtr Raised;
	TestTrue(TEXT("Two headers and nothing else"),Earlier && Earlier->Layout==Storage::OldestLayout &&
		Storage::Difference(*Earlier,TEXT("room"),Share(*Earlier->Root),5,Limits,Raise,Raised).IsEmpty() && Raise.Statements.Num()==1 &&
		Raise.Statements[0].ExpectedChanges==2 && Raised && Raised->Layout==Storage::NewestLayout && Raised->Rows==Earlier->Rows && Raised->Bytes==Earlier->Bytes);

	// Only the touched owner is copied. Its siblings are the same objects afterwards.
	auto Next = Share(*Before->Root);
	auto& Owners = Ensure(Ensure(*Next,TEXT("attributes")),TEXT("owners"));
	for (const auto& Pair : Owners.Values)
		if (Pair.Key == TEXT("two"))
		{
			auto& Owner = Ensure(Owners,FString(*Pair.Key));
			Owner.SetNumberField(TEXT("changes"),2);
			auto& Field = Ensure(Ensure(Owner,TEXT("attributes")),TEXT("hp"));
			for (const auto* Column : {TEXT("amount"),TEXT("rounded")}) Field.SetNumberField(Column,5);
			Field.SetNumberField(TEXT("changes"),2);
			TestTrue(TEXT("A second request returns the same row"),&Ensure(Owners,TEXT("two"))==&Owner);
		}
	Ensure(Ensure(Ensure(*Next,TEXT("rules")),TEXT("groups")),TEXT("crew")).RemoveField(TEXT("ada"));
	Ensure(Ensure(*Next,TEXT("rules")),TEXT("groups")).RemoveField(TEXT("crew"));
	TestEqual(TEXT("The committed revision is untouched"),Json(*Before->Root),Original);
	FESQLCommand Preview;
	Preview.bPreview = true;
	Storage::FScopePtr Speculative = Before;
	if (!TestTrue(TEXT("A preview prepares writes without publishing shared rows"),
		Storage::Difference(*Before,TEXT("room"),Next,5,Limits,Preview,Speculative).IsEmpty() && !Speculative &&
		Json(*Before->Root)==Original)) return false;
	FESQLCommand Batch;
	Storage::FScopePtr After;
	if (!TestTrue(TEXT("Difference"),Storage::Difference(*Before,TEXT("room"),Next,5,Limits,Batch,After).IsEmpty() && After)) return false;
	TestEqual(TEXT("One removed group, one owner and one value"),Batch.Statements.Num(),3);
	if (!TestEqual(TEXT("Preview and commit have the same writes"),Preview.Statements.Num(),Batch.Statements.Num())) return false;
	for (int32 Index=0;Index<Batch.Statements.Num();++Index)
	{
		const auto& Planned = Preview.Statements[Index];
		const auto& Committed = Batch.Statements[Index];
		TestTrue(TEXT("Same SQL, values and row guards"),Planned.Sql==Committed.Sql &&
			Planned.Parameters.OrderIndependentCompareEqual(Committed.Parameters) &&
			Planned.ExpectedChanges==Committed.ExpectedChanges);
	}
	int64 Written = 0;
	for (const auto& Step : Batch.Statements) Written += Step.ExpectedChanges;
	TestEqual(TEXT("Exactly three rows"),Written,int64(3));
	auto OwnerOf = [](const Storage::FScope& S, const TCHAR* Key) { return Obj(*Obj(*Obj(*S.Root,TEXT("attributes")),TEXT("owners")),Key); };
	TestTrue(TEXT("Untouched owners are shared"),OwnerOf(*Before,TEXT("one"))==OwnerOf(*After,TEXT("one")) &&
		OwnerOf(*Before,TEXT("two"))!=OwnerOf(*After,TEXT("two")));

	// The counted size is exactly what the next complete read returns.
	auto Stored = Source;
	Stored.Rows.RemoveAll([](const auto& Row){ return Row[0].IntegerValue==5; });
	for (auto& Row : Stored.Rows)
		if (Row[2].TextValue==TEXT("two"))
		{
			Row[5] = FESQLValue::Integer(2);
			if (Row[0].IntegerValue==8) Row[7] = Row[8] = FESQLValue::Real(5);
		}
	const auto Read = Storage::DecodeScope(Stored);
	TestTrue(TEXT("Counts agree with storage"),Read && Read->Rows==After->Rows && Read->Bytes==After->Bytes && Json(*Read->Root)==Json(*After->Root));

	// The same limits accept or refuse, whichever rows a plan touches. The scope has ten rows, so a limit of eight finds it
	// above already. What makes it smaller passes all the same, and one more row never does.
	for (const int32 Row : {8,9,11})
	{
		FESQLLimits Tight;
		Tight.MaxRows = Row;
		for (const bool bMore : {false,true})
		{
			FESQLCommand Work;
			Storage::FScopePtr Out;
			auto Again = Share(*Before->Root);
			auto& Groups = Ensure(Ensure(*Again,TEXT("rules")),TEXT("groups"));
			if (bMore) Ensure(Groups,TEXT("guard")).SetBoolField(TEXT("bo"),true);
			else Groups.RemoveField(TEXT("crew"));
			const FString Answer = Storage::Difference(*Before,TEXT("room"),Again,5,Tight,Work,Out);
			const bool bFits = !bMore || Row==11;
			TestTrue(FString::Printf(TEXT("%s with a limit of %d: %s"),bMore ? TEXT("One row more") : TEXT("One row less"),Row,*Answer),
				bFits ? Answer.IsEmpty() && Out && Out->Rows==(bMore ? 11 : 9) : Answer==TEXT("scope_too_large") && !Out && Work.Statements.IsEmpty());
		}
	}

	// Damaged rows never become a scope.
	for (int32 Case=0; Case<5; ++Case)
	{
		auto Bad = Source;
		if (Case==0) Bad.Rows.RemoveAt(1);
		else if (Case==1) Bad.Rows.Add(TArray<FESQLValue>(Bad.Rows[3]));
		else if (Case==2) Bad.Rows[3][4] = FESQLValue::Text(TEXT(R"({"v":{"ada":true},"w":1})"));
		else if (Case==3) Bad.Rows[4][7] = FESQLValue::Null();
		else Bad.Rows[2][4] = FESQLValue::Text(TEXT(R"({"groups":{},"history":{},"seq":1,"trimmed":0})"));
		TestFalse(FString::Printf(TEXT("Damaged read %d"),Case),Storage::DecodeScope(Bad).IsValid());
	}
	for (int64 Value : TArray<int64>{MIN_int32,MAX_int32,-9007199254740991LL,9007199254740991LL})
	{
		FString Encoded=TEXT("key:");
		AppendInteger(Encoded,Value);
		TestEqual(TEXT("Projection keeps full decimal range"),Encoded,TEXT("key:")+LexToString(Value));
	}
	return true;
}

// Several plans of one frame must all commit, in order, without waiting for each other's disk write.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScopeLane, "UnrealExtendedSQLGameplay.Rules.ScopeLane",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGScopeLane::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture F(*this);
	if (!F.Open()) return false;
	F.Send(TEXT("seed"),TEXT(R"({"do":[{"do":"rule_fact","key":"gold","value":40},{"do":"rule_group","group":"crew","member":"bo","joined":true}]})"));
	auto Send = [&](const FString& Key, const FString& Plan, TArray<FESGResult>& Out)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = Key;
		R.Input = Plan;
		R.bTrace = true;
		Submit(F.Db.ToSharedRef(),R,[&Out](FESGResult Result){ Out.Add(MoveTemp(Result)); });
	};
	TArray<FESGResult> Burst;
	const int32 Notified = F.Notifications;
	for (int32 I=0; I<40; ++I) Send(TEXT("buy_")+LexToString(I),TEXT(R"({"do":"rule_change","key":"gold","amount":-1})"),Burst);
	Send(TEXT("broke"),TEXT(R"({"do":"rule_change","key":"gold","amount":-1})"),Burst);
	Send(TEXT("earn"),TEXT(R"({"do":"rule_change","key":"gold","amount":3})"),Burst);
	F.Drain();
	if (!TestEqual(TEXT("Every plan answers"),Burst.Num(),42)) return false;
	int32 Accepted = 0, Reads = 0;
	for (int32 I=0; I<42; ++I)
	{
		Accepted += Burst[I].bAccepted;
		Reads += Burst[I].Cost.Reads;
		TestTrue(TEXT("Order of submission"),Burst[I].bTerminal && (I==40 ? !Burst[I].bAccepted && Burst[I].Reason==TEXT("insufficient") :
			Burst[I].bAccepted && Burst[I].Revision==(I<40 ? I+2 : 42)));
	}
	TestEqual(TEXT("Forty purchases and the income"),Accepted,41);
	TestEqual(TEXT("One lookup each, no retry"),Reads,42);
	TestTrue(TEXT("Published"),F.Notifications>Notified);

	// The same request twice in one frame still pays once.
	TArray<FESGResult> Twice;
	for (int32 I=0; I<2; ++I) Send(TEXT("double"),TEXT(R"({"do":"rule_change","key":"gold","amount":-2})"),Twice);
	Send(TEXT("after"),TEXT(R"({"do":"rule_read","key":"gold"})"),Twice);
	F.Drain();
	int32 Fresh = 0, Replayed = 0;
	for (const auto& R : Twice) { Fresh += R.bAccepted && !R.bReplay; Replayed += R.bReplay; }
	TestTrue(TEXT("One debit, one replay, one reader"),Twice.Num()==3 && Fresh==2 && Replayed==1);
	const auto Left = F.Send(TEXT("left"),TEXT(R"({"do":"rule_read","key":"gold"})"));
	TestEqual(TEXT("Balance"),Int(*Parse(Left.Output),TEXT("value")),int64(1));

	// A write from outside the runtime moves the revision. The next plan reads the rows again.
	FESQLCommand Foreign;
	for (const TCHAR* Sql : {TEXT("UPDATE rule_fact SET amount=9 WHERE scope='test_world' AND fact='gold'"),
		TEXT("UPDATE rule_scope SET revision=revision+1 WHERE scope='test_world'")})
	{
		auto& Step = Foreign.Statements.AddDefaulted_GetRef();
		Step.Sql = Sql;
		Step.ExpectedChanges = 1;
	}
	F.Db->Write(MoveTemp(Foreign),[this](FESQLResult Result){ TestTrue(TEXT("Foreign write"),Result.IsSuccess()); });
	F.Drain();
	const auto Seen = F.Send(TEXT("seen"),TEXT(R"({"do":"rule_change","key":"gold","amount":1})"));
	TestEqual(TEXT("Fresh rows"),Int(*Parse(Seen.Output),TEXT("value")),int64(10));

	// A refused part of a plan leaves no trace and the plan goes on.
	auto State = MakeShared<FJsonObject>();
	FESGRequest R;
	R.Issuer = TEXT("alice");
	Evaluate(R,*Parse(TEXT(R"({"do":"rule_fact","key":"gold","value":2})")),State);
	FESGContext C;
	C.Issuer = TEXT("alice");
	C.Root = Share(*State);
	FString Why;
	auto Pay = Parse(TEXT(R"({"do":"rule_change","key":"gold","amount":-2})"));
	TestTrue(TEXT("First part"),C.Attempt([&]{ return C.Run(TEXT("rule_change"),*Pay); },Why));
	TestFalse(TEXT("Second part is refused"),C.Attempt([&]
	{
		return C.Run(TEXT("rule_change"),*Parse(TEXT(R"({"do":"rule_change","key":"silver","amount":5})"))) && C.Run(TEXT("rule_change"),*Pay);
	},Why));
	const auto* Facts = Obj(*Obj(*Obj(*C.Root,TEXT("rules")),TEXT("facts")),TEXT("alice"));
	TestTrue(TEXT("Only the first part remains"),Why==TEXT("insufficient") && C.Error.IsEmpty() && C.Events.Num()==1 &&
		Int(*Facts,TEXT("gold"),-1)==0 && !Facts->HasField(TEXT("silver")));
	TestTrue(TEXT("The source is unchanged"),Int(*Obj(*Obj(*Obj(*State,TEXT("rules")),TEXT("facts")),TEXT("alice")),TEXT("gold"))==2);
	return true;
}
#endif
