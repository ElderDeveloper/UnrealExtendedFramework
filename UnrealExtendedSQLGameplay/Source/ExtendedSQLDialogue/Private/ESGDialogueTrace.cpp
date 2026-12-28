// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueTrace.h"
#include "ESGPlan.h"

bool FESGDialogueTrace::Replay(const FJsonObject& Initial, const FString& Scope,
	TConstArrayView<FESGDialogueTraceInput> Inputs, bool bConnected)
{
	Frames.Reset();
	Stopped.Reset();
	auto Stop=[this](const TCHAR* Reason){ Stopped=Reason; return false; };
	if (!IsInGameThread() || !ESG::Id(Scope) || Inputs.IsEmpty() || Inputs.Num()>256) return Stop(TEXT("invalid_trace"));
	auto Draft=ESG::Clone(Initial);
	int64 Last=0;
	for (const auto& Input : Inputs)
	{
		if (Input.ClockMs<Last || Input.ClockMs>9007199254740991LL || !ESG::Id(Input.Issuer) || Input.Plan.Len()>131072)
			return Stop(TEXT("invalid_trace"));
		if (Input.bNeedsEngine && !bConnected) return Stop(TEXT("engine_unavailable"));
		TSharedPtr<FJsonObject> Plan;
		if (!ESG::Decode(Input.Plan,Plan)) return Stop(TEXT("invalid_plan"));
		// An in-memory replay cannot supply real named SQL answers, even when the engine is running.
		if (Plan->HasField(TEXT("sql_reads"))) return Stop(TEXT("sql_unavailable"));
		FESGRequest Request;
		Request.Scope=Scope;
		Request.Issuer=Input.Issuer;
		Request.Now=Last=Input.ClockMs;
		Request.Request=TEXT("trace_")+LexToString(Frames.Num());
		Request.Input=Input.Plan;
		if (Input.bGuest) Request.Resolve=[Plan](const FJsonObject&,const FJsonObject&){ return Plan; };
		// Evaluate promotes successful steps to our private draft. No session is opened,
		// no service is dispatched and the caller's snapshot remains unchanged.
		const auto Answer=ESG::Evaluate(Request,*Plan,Draft);
		auto& Frame=Frames.AddDefaulted_GetRef();
		Frame.bAccepted=Answer.bAccepted;
		Frame.FailedStep=Answer.Step;
		Frame.Reason=Answer.Reason;
		Frame.Output=Answer.Output;
		for (const auto& Event : Answer.Events) Frame.Events.Add(ESG::Json(*Event->AsObject()));
	}
	return true;
}

int32 FESGDialogueTrace::FirstDifference(const FESGDialogueTrace& Other) const
{
	const int32 Count=FMath::Min(Frames.Num(),Other.Frames.Num());
	for (int32 I=0;I<Count;++I)
	{
		const auto& A=Frames[I];
		const auto& B=Other.Frames[I];
		if (A.bAccepted!=B.bAccepted || A.FailedStep!=B.FailedStep ||
			!A.Reason.Equals(B.Reason,ESearchCase::CaseSensitive) || !A.Output.Equals(B.Output,ESearchCase::CaseSensitive) ||
			A.Events.Num()!=B.Events.Num()) return I;
		for (int32 E=0;E<A.Events.Num();++E)
			if (!A.Events[E].Equals(B.Events[E],ESearchCase::CaseSensitive)) return I;
	}
	return Frames.Num()==Other.Frames.Num() && Stopped==Other.Stopped ? INDEX_NONE : Count;
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueTraceTest,"UnrealExtendedSQLGameplay.Dialogue.TraceReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueTraceTest::RunTest(const FString&)
{
	using namespace ESG;
	const auto Source=Parse(TEXT("{}"));
	TArray<FESGDialogueTraceInput> Inputs={
		{TEXT("alice"),10,TEXT(R"({"do":"dialogue_start","session":"gate","membership":"host","seed":71,
			"members":[{"player":"bo","membership":"seat","role":"rider"}],"role":"driver",
			"nodes":{"start":{"type":"start","next":"wait"},"wait":{"type":"line","speaker":"keeper","decides":"anyone",
			"text":"private","by_role":{"rider":{"text":"guest"}},"options":["pass","secret"]},
			"pass":{"type":"option","button":"accept","next":"give"},"secret":{"type":"option","button":"hidden","only":"alice","next":"done"},
			"give":{"type":"step","actions":[{"do":"rule_change","owner":"bo","key":"tickets","amount":1}],"next":"done"},
			"done":{"type":"end","complete":true}}})")},
		{TEXT("bo"),11,TEXT(R"({"do":"dialogue_join","session":"gate","membership":"seat"})")},
		{TEXT("bo"),12,TEXT(R"({"do":[{"do":"rule_change","key":"tickets","amount":5},{"do":"rule_change","key":"empty","amount":-1}]})")},
		{TEXT("bo"),13,TEXT(R"({"do":"dialogue_choose","session":"gate","membership":"seat","step":2,"offer":1,"edge":"pass"})"),true},
		{TEXT("bo"),14,TEXT(R"({"do":"rule_read","key":"tickets"})")}
	};
	FESGDialogueTrace A,B;
	if (!TestTrue(TEXT("Replay all steps"),A.Replay(*Source,TEXT("trip"),Inputs,true))) return false;
	TestTrue(TEXT("Host sees original"),A.Frames[0].Output.Contains(TEXT("private")));
	TestTrue(TEXT("Rider has only its own offer"),A.Frames[1].Output.Contains(TEXT("guest")) &&
		!A.Frames[1].Output.Contains(TEXT("hidden")) && !A.Frames[1].Output.Contains(TEXT("private")));
	TestTrue(TEXT("Rollback before route"),!A.Frames[2].bAccepted && A.Frames[2].FailedStep==2 && A.Frames[2].Events.IsEmpty());
	TestTrue(TEXT("One ticket in draft"),A.Frames[3].bAccepted && Int(*Parse(A.Frames[4].Output),TEXT("value"))==1);
	TestTrue(TEXT("Identical history"),B.Replay(*Source,TEXT("trip"),Inputs,true) && A.FirstDifference(B)==INDEX_NONE);
	TestTrue(TEXT("Disconnected stops at provider"),!B.Replay(*Source,TEXT("trip"),Inputs,false) &&
		B.Stopped==TEXT("engine_unavailable") && A.FirstDifference(B)==3 && B.Frames.Num()==3);
	// The same answer from a client, and one that a client may never give.
	auto Guests=Inputs;
	Guests[3].bGuest=true;
	Guests[3].Plan.ReplaceInline(TEXT("\"edge\""),TEXT("\"service_revision\":0,\"edge\""));
	Guests[1].bGuest=true;
	Guests.Add({TEXT("bo"),15,TEXT(R"({"do":"dialogue_end","session":"gate"})"),false,true});
	TestTrue(TEXT("Guest answers inside its limits"),B.Replay(*Source,TEXT("trip"),Guests,true) && B.Frames[3].bAccepted &&
		B.Frames[5].Reason==TEXT("host_only"));
	Inputs[3].Plan.ReplaceInline(TEXT("\"pass\""),TEXT("\"unknown\""));
	TestTrue(TEXT("First route drift"),B.Replay(*Source,TEXT("trip"),Inputs,true) && !B.Frames[3].bAccepted && A.FirstDifference(B)==3);
	TestTrue(TEXT("Caller snapshot stays untouched"),Source->Values.IsEmpty());
	return true;
}
#endif
