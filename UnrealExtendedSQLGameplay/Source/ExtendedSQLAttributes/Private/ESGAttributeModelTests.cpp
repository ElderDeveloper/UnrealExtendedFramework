// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeModel100k, TEXT("UnrealExtendedSQLGameplay.Attributes.Model100k"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGAttributeModel100k::RunTest(const FString& Parameters)
{
	using namespace ESG;
	FESGContext C;
	C.Issuer = TEXT("tester");
	auto Definition = Parse(TEXT("{\"owner\":\"wolf\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"whole\":true,\"amount\":85,\"maximum\":100,\"absorbed_by\":\"ward\"},\"ward\":{\"kind\":\"pool\",\"whole\":true,\"amount\":15,\"maximum\":100}}}"));
	if (!C.Run(TEXT("attribute_add"), *Definition)) { AddError(C.Error); return false; }
	auto& Fields = Ensure(Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), TEXT("wolf")), TEXT("attributes"));
	struct FExpected
	{
		const TCHAR* Event;
		const TCHAR* Attribute;
		int32 Before, After;
	};
	TArray<FExpected,TInlineAllocator<6>> Expected;
	FRandomStream Stream(412998);
	int32 Health = 85, Ward = 15, Denied = 0, Events = 0;
	auto Apply = [&](const TCHAR* Attribute, int32& Balance, int32 NewBalance)
	{
		if (NewBalance == Balance) return;
		Expected.Add(FExpected{TEXT("attribute_changed"), Attribute, Balance, NewBalance});
		if (NewBalance == 0) Expected.Add(FExpected{TEXT("attribute_empty"), Attribute, Balance, NewBalance});
		if (NewBalance == 100) Expected.Add(FExpected{TEXT("attribute_full"), Attribute, Balance, NewBalance});
		Balance = NewBalance;
	};

	// Independent, integer-only model. No call to the evaluator for expected
	// damage, price acceptance, threshold crossings or event order.
	for (int32 I = 0; I < 100000; ++I)
	{
		Expected.Reset();
		C.Error.Reset();
		C.Events.Reset();
		C.Now = I;
		const int32 Kind = Stream.RandRange(0, 9);
		const int32 Units = Stream.RandRange(1, 60);
		FJsonObject A;
		A.SetStringField(TEXT("owner"), TEXT("wolf"));
		A.SetStringField(TEXT("attribute"), Kind == 2 ? TEXT("ward") : TEXT("health"));
		const FString Cause = TEXT("cause_") + LexToString(Kind);
		A.SetStringField(TEXT("source"), Cause);
		A.SetNumberField(TEXT("amount"), Units);
		FString Reason;
		const bool Pay = Kind == 3 || Kind == 4;
		if (Kind == 4)
		{
			A.SetNumberField(TEXT("amount"), .4);
			Reason = TEXT("invalid_cost");
		}
		else if (Kind == 5)
		{
			A.SetNumberField(TEXT("generation"), 2);
			Reason = TEXT("stale_owner");
		}
		else if (Kind == 3)
		{
			if (Units > Health) Reason = TEXT("too_expensive");
			else Apply(TEXT("health"), Health, Health - Units);
		}
		else if (Kind == 2) Apply(TEXT("ward"), Ward, FMath::Min(100, Ward + Units));
		else
		{
			int32 Difference = Units;
			int32 Floor = 0;
			if (Kind == 6)
			{
				A.SetStringField(TEXT("op"), TEXT("divide"));
				A.SetNumberField(TEXT("amount"), 2);
				Difference = -((Health + 1) / 2);
			}
			else if (Kind == 7)
			{
				A.SetStringField(TEXT("op"), TEXT("set"));
				Difference = Units - Health;
			}
			else if (Kind == 0 || Kind == 8 || Kind == 9)
			{
				A.SetNumberField(TEXT("amount"), -Units);
				Difference = -Units;
				if (Kind == 8)
				{
					A.SetNumberField(TEXT("not_below"), 1);
					Floor = FMath::Min(Health, 1);
				}
			}
			const int32 Absorbed = FMath::Clamp(-Difference, 0, Ward);
			Apply(TEXT("ward"), Ward, Ward - Absorbed);
			Apply(TEXT("health"), Health, FMath::Clamp(Health + Difference + Absorbed, Floor, 100));
		}
		const bool Accepted = C.Run(Pay ? TEXT("attribute_spend") : TEXT("attribute_change"), A);
		Denied += !Accepted;
		Events += C.Events.Num();
		bool Match = Accepted == Reason.IsEmpty() && Reason == C.Error && Expected.Num() == C.Events.Num() &&
			Int(Ensure(Fields, TEXT("health")), TEXT("amount"), -1) == Health && Int(Ensure(Fields, TEXT("ward")), TEXT("amount"), -1) == Ward;
		if (Accepted && !Pay)
			Match = Match && Int(*C.Output,TEXT("amount"),-1)==(Kind==2 ? Ward : Health) &&
				Int(*C.Output,TEXT("owner_revision"))==I+2-Denied;
		for (int32 J = 0; Match && J < Expected.Num(); ++J)
		{
			const auto& E = *C.Events[J]->AsObject();
			const auto& Model = Expected[J];
			Match = Str(E, TEXT("event")) == Model.Event && Str(E, TEXT("attribute")) == Model.Attribute &&
				Int(E, TEXT("before"), -1) == Model.Before && Int(E, TEXT("after"), -1) == Model.After && Int(E, TEXT("at"), -1) == I &&
				Str(E, TEXT("owner")) == TEXT("wolf") && Str(E, TEXT("actor")) == TEXT("tester") &&
				Str(E,TEXT("source")) == Cause;
		}
		if (!Match)
		{
			AddError(FString::Printf(TEXT("Mismatch at %d, expected %s (%d events), got %s (%d events)"), I, *Reason,
				Expected.Num(), *C.Error, C.Events.Num()));
			return false;
		}
	}
	AddInfo(FString::Printf(TEXT("100000 changes, %d refusals, %d matching event rows"), Denied, Events));
	return Denied > 0 && Events > 0;
}
#endif
