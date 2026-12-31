// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESQLWrites.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGFrameStatisticsSQL, "UnrealExtendedSQLGameplay.Attributes.FrameStatisticsSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGFrameStatisticsSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	T.Profile.InitialSchema += TEXT("CREATE TABLE fixture_notes(id INTEGER PRIMARY KEY) STRICT;");
	if (!T.Open()) return false;

	// The frame touches three pools. Most of the scope is only needed to check storage limits.
	FString Seed = TEXT(R"({"do":[)");
	for (int32 I = 0; I < 80; ++I)
	{
		if (I) Seed.AppendChar(TEXT(','));
		Seed += FString::Printf(TEXT(R"({"do":"attribute_add","owner":"unit_%d","attributes":{
			"hp":{"kind":"pool","whole":true,"amount":100,"maximum":100},"private":{"amount":777}}})"), I);
	}
	Seed += TEXT("]}");
	const auto Start = T.Send(TEXT("seed"), *Seed);
	if (!Start.bAccepted) return false;
	int64 Revision = Start.Revision, Amount = 100;
	FESGRequest Hit;
	Hit.Scope = TEXT("test_world");
	Hit.Issuer = TEXT("alice");
	Hit.bTrace = true;
	Hit.Input = TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"unit_0","attribute":"hp","amount":-1},
		{"do":"attribute_change","owner":"unit_41","attribute":"hp","amount":-1},
		{"do":"attribute_change","owner":"unit_79","attribute":"hp","amount":-1}]})");
	auto Pair = [&](const FString& Label)
	{
		int64 Cold = 0;
		for (int32 I = 0; I < 2; ++I)
		{
			Hit.Request = Label + (I ? TEXT("_warm") : TEXT("_cold"));
			const auto Result = T.Run(Hit);
			if (!TestTrue(Hit.Request + TEXT(" ") + Result.Reason, Result.bAccepted && !Result.bReplay &&
				Result.Cost.bProjected && Result.Cost.ReadSteps > 0 && Result.Events.Num() == 3 &&
				Result.Revision == Revision + 1 && Int(*Parse(Result.Output), TEXT("amount")) == Amount - 1)) return false;
			++Revision;
			--Amount;
			if (!I) Cold = Result.Cost.ReadSteps;
			else
			{
				AddInfo(FString::Printf(TEXT("%s SQL read steps cold=%lld warm=%lld"), *Label, Cold, Result.Cost.ReadSteps));
				if (!TestTrue(Label + TEXT(" skips the scope scan"), 2 * Result.Cost.ReadSteps < Cold)) return false;
			}
		}
		return true;
	};
	if (!Pair(TEXT("boot"))) return false;

	// No gameplay tables or tracked rows change. The SQL session still saw another writer.
	FESQLCommand Note;
	Note.Statements.AddDefaulted_GetRef().Sql = TEXT("INSERT INTO fixture_notes VALUES(1)");
	auto Saved = MakeShared<bool>(false);
	T.Db->Write(MoveTemp(Note), [Saved](FESQLResult R) { *Saved = R.IsSuccess() && R.Changes == 1; });
	T.Drain();
	if (!TestTrue(TEXT("External SQL write"), *Saved) || !Pair(TEXT("external")) || !T.Reopen()) return false;

	const auto Replay = T.Run(Hit);
	if (!TestTrue(TEXT("Reopen remembers receipts"), Replay.bAccepted && Replay.bReplay && Replay.Events.IsEmpty() &&
		Replay.Revision == Revision && Int(*Parse(Replay.Output), TEXT("amount")) == Amount)) return false;
	// Load the ordinary scope for follow-ups without seeding the projection cache.
	auto Look = Hit;
	Look.Request = TEXT("look");
	Look.bPreview = true;
	Look.Input = TEXT(R"({"do":"attribute_amount","owner":"unit_41","attribute":"hp"})");
	const auto Value = T.Run(Look);
	if (!TestTrue(TEXT("Stored middle pool"), Value.bAccepted && Int(*Parse(Value.Output), TEXT("amount")) == Amount)
		|| !Pair(TEXT("reopened"))) return false;
	Hit.Request = TEXT("stale");
	Hit.ExpectedRevision = Revision - 1;
	const auto Stale = T.Run(Hit);
	return TestTrue(TEXT("A warm scope still checks the expected revision"), Stale.bTerminal && !Stale.bAccepted &&
		Stale.Reason == TEXT("stale_revision") && Stale.Events.IsEmpty() && Stale.Revision == Revision);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGFrameMixedOrderingSQL, "UnrealExtendedSQLGameplay.Attributes.FrameMixedOrderingSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGFrameMixedOrderingSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open() || !T.Send(TEXT("seed"), TEXT(R"({"do":"attribute_add","owner":"wolf",
		"attributes":{"hp":{"kind":"pool","whole":true,"amount":100,"maximum":100}}})")).bAccepted) return false;
	FESGRequest Frame;
	Frame.Scope = TEXT("test_world");
	Frame.Issuer = TEXT("alice");
	Frame.bTrace = true;
	Frame.Input = TEXT(R"({"do":"attribute_settle","steps":[{"do":"attribute_change","owner":"wolf","attribute":"hp","amount":-1}]})");
	auto Ordinary = Frame;
	Ordinary.Issuer = TEXT("bob");
	Ordinary.Input = TEXT(R"({"do":"attribute_change","owner":"wolf","attribute":"hp","amount":-4})");
	int64 Amount = 100;
	for (const bool bFrameFirst : {true, false})
	{
		const FString Order = bFrameFirst ? TEXT("frame_first") : TEXT("ordinary_first");
		Frame.Request = Order + TEXT("_warm");
		const auto Warm = T.Run(Frame);
		if (!TestTrue(Order + TEXT(" warm frame"), Warm.bAccepted && Warm.Cost.bProjected)) return false;
		--Amount;
		Frame.Request = Order + TEXT("_hit");
		Ordinary.Request = Order + TEXT("_other");
		auto A = MakeShared<FESGResult>(), B = MakeShared<FESGResult>();
		Submit(T.Db.ToSharedRef(), bFrameFirst ? Frame : Ordinary, [A](FESGResult R) { *A = MoveTemp(R); });
		Submit(T.Db.ToSharedRef(), bFrameFirst ? Ordinary : Frame, [B](FESGResult R) { *B = MoveTemp(R); });
		T.Drain();
		// Use commit revisions, as either operation may need a fresh snapshot.
		const bool bAliceFirst = (A->Revision < B->Revision) == bFrameFirst;
		if (A->Revision > B->Revision) Swap(A, B);
		if (!TestTrue(Order + TEXT(" two commits"), A->bAccepted && B->bAccepted && A->Events.Num() == 1 &&
			B->Events.Num() == 1 && A->Revision == Warm.Revision + 1 && B->Revision == Warm.Revision + 2)) return false;
		const auto& First = *A->Events[0]->AsObject();
		const auto& Last = *B->Events[0]->AsObject();
		const int64 Middle = Amount - (bAliceFirst ? 1 : 4);
		if (!TestTrue(Order + TEXT(" consecutive changes"), Str(First, TEXT("actor")) == (bAliceFirst ? Frame.Issuer : Ordinary.Issuer) &&
			Str(Last, TEXT("actor")) == (bAliceFirst ? Ordinary.Issuer : Frame.Issuer) && Int(Last, TEXT("seq")) == Int(First, TEXT("seq")) + 1 &&
			Int(First, TEXT("before")) == Amount && Int(First, TEXT("after")) == Middle &&
			Int(Last, TEXT("before")) == Middle && Int(Last, TEXT("after")) == Amount - 5)) return false;
		Amount -= 5;
	}
	if (!T.Reopen()) return false;
	const auto Stored = T.Send(TEXT("final"), TEXT(R"({"do":"attribute_amount","owner":"wolf","attribute":"hp"})"));
	return Stored.bAccepted && TestEqual(TEXT("Both orders persisted without a lost update"), Int(*Parse(Stored.Output), TEXT("amount")), Amount);
}
#endif
