// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootClaimRace, "UnrealExtendedSQLGameplay.Loot.ClaimRerollRace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGLootClaimRace::RunTest(const FString&)
{
	using namespace ESG;
	for (const int32 Mode : {0,1,2})
	{
		Tests::FSQLFixture F(*this);
		if (!F.Open()) return false;
		if (!F.Send(TEXT("install"), TEXT(R"({"do":[{"do":"rule_fact","key":"coins","value":10},
			{"do":"loot_roll","roll":"box","choose":1,"seed":7,"ends_at":100,
			 "reroll":{"currency":"coins","fee":5,"limit":1},
			 "entries":[{"id":"pearl","chance":1,"most_times":1,"actions":[{"do":"rule_change","key":"pearl","amount":1}]}]}]})")).bAccepted)
			return false;
		FESGRequest Claim;
		Claim.Scope=TEXT("test_world"); Claim.Issuer=TEXT("alice"); Claim.Request=TEXT("take");
		Claim.Input=TEXT(R"({"do":"loot_choose","roll":"box","revision":1,"picked":["option_1"]})");
		Claim.Now=Mode==2 ? 100 : 99;
		FESGRequest Paid=Claim;
		Paid.Request=TEXT("pay");
		Paid.Input=TEXT(R"({"do":"loot_reroll","roll":"box","revision":1})");
		auto Take=MakeShared<FESGResult>(), Pay=MakeShared<FESGResult>();
		for (int32 I=0; I<2; ++I)
		{
			const bool bPay=(Mode==1)==(I==0);
			Submit(F.Db.ToSharedRef(),bPay ? Paid : Claim,[Target=bPay ? Pay : Take](FESGResult R){ *Target=MoveTemp(R); });
		}
		F.Drain();
		if (!TestTrue(TEXT("two terminal answers"),Take->bTerminal && Pay->bTerminal)) return false;
		if (Mode==2)
		{
			TestTrue(TEXT("neither crosses the exclusive deadline"),!Pay->bAccepted && !Take->bAccepted &&
				Pay->Reason==TEXT("expired") && Take->Reason==TEXT("expired"));
			F.Send(TEXT("expire"),TEXT(R"({"do":"loot_expire","roll":"box","revision":1})"),100);
		}
		else
		{
			TestTrue(TEXT("one disposition, one stale contender"),
				Pay->bAccepted!=Take->bAccepted && (Pay->bAccepted ? Take : Pay)->Reason==TEXT("stale_offer"));
			if (Pay->bAccepted)
				F.Send(TEXT("fresh"),TEXT(R"({"do":"loot_choose","roll":"box","revision":2,"picked":["option_1"]})"),99);
		}
		if (!F.Reopen()) return false;
		const auto PaidAgain=F.Run(Paid), ClaimedAgain=F.Run(Claim);
		TestTrue(TEXT("both answers are stable"),PaidAgain.bReplay && ClaimedAgain.bReplay &&
			PaidAgain.bAccepted==Pay->bAccepted && ClaimedAgain.bAccepted==Take->bAccepted &&
			PaidAgain.Reason==Pay->Reason && ClaimedAgain.Reason==Take->Reason && PaidAgain.Events.IsEmpty() && ClaimedAgain.Events.IsEmpty());
		const auto Balance=F.Send(TEXT("balance"),TEXT(R"({"do":"rule_read","key":"coins"})"),101);
		const auto Count=F.Send(TEXT("count"),TEXT(R"({"do":"rule_read","key":"pearl"})"),101);
		const auto Stock=Parse(F.Send(TEXT("stock"),TEXT(R"({"do":"loot_times","group":"pearl"})"),101).Output);
		TestEqual(TEXT("charge only the winner"),Int(*Parse(Balance.Output),TEXT("value")),Pay->bAccepted ? int64(5) : int64(10));
		TestEqual(TEXT("exactly one or no award"),Int(*Parse(Count.Output),TEXT("value")),Mode==2 ? int64(0) : int64(1));
		TestEqual(TEXT("release every hold"),Int(*Stock,TEXT("reserved"),-1),int64(0));
	}
	return true;
}
#endif
