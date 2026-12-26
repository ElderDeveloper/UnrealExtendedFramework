// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectCueCursor.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectCueCursorSQL,TEXT("UnrealExtendedSQLGameplay.Effects.CueCursorSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectCueCursorSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	if (!T.Send(TEXT("seed"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"effect_define","effect":"fire","duration_ms":3600,"stacking":{"max":2},
		 "shows":[{"cue":"light","lasts":true,"first":true,"amount":{"group":1},"socket":"palm","fallback":"world"}]},
		{"do":"effect_define","effect":"pulse","shows":[
			{"cue":"impact","on":"applied","socket":"palm","fallback":"world","reliable":true},
			{"cue":"flash","on":"applied","socket":"forehead","fallback":"skip"}]},
		{"do":"effect_apply","owner":"alice","effect":"fire"},
		{"do":"effect_apply","owner":"alice","effect":"fire"},
		{"do":"effect_apply","owner":"alice","effect":"pulse"}
	]})")).bAccepted) return false;

	FESGEffectCueCursor Cursor;
	FESGEffectCueDelta Delta;
	auto Query=Parse(TEXT(R"({"owner":"alice","generation":1,"after":0})"));
	auto Begin=[&](){return Cursor.Begin(TEXT("test_world"),TEXT("alice"),1,*Query,Delta);};
	auto Fetch=[&](const TCHAR* Key){ return Parse(T.Send(Key,*Json(*Query)).Output); };
	auto Poll=[&](const TCHAR* Key)
	{
		TestTrue(FString(Key)+TEXT(" prepared"),Begin());
		return Fetch(Key);
	};
	const auto Loop=TEXT("effect_1/light");
	const auto Join=Poll(TEXT("first"));
	TestTrue(TEXT("Join ignores supplied history"),!Query->HasField(TEXT("after")));
	if (!TestTrue(TEXT("Single restored group loop"),Cursor.Accept(*Join,Delta) && Delta.Started.Num()==1 &&
		Delta.Started.Contains(Loop) && Delta.Impacts.IsEmpty())) return false;
	TestEqual(TEXT("Two members"),Int(*Parse(Delta.Started.FindChecked(Loop)),TEXT("strength")),int64(2));

	T.Send(TEXT("leave"),TEXT(R"({"do":"effect_remove","owner":"alice","handle":"effect_2","revision":1})"));
	T.Send(TEXT("trigger"),TEXT(R"({"do":"effect_apply","owner":"alice","effect":"pulse"})"));
	const auto Older=Poll(TEXT("old"));
	const auto Newer=Poll(TEXT("new"));
	TestFalse(TEXT("A late delivery cannot take over"),Cursor.Accept(*Older,Delta));
	if (!TestTrue(TEXT("Group handover without another start"),Cursor.Accept(*Newer,Delta,
		[](const FString&,const FString&){return false;}) && Delta.Impacts.Num()==1 && Delta.Updated.Contains(Loop) &&
		Delta.Started.IsEmpty() && Delta.Stopped.IsEmpty())) return false;
	const auto Body=Parse(Delta.Updated.FindChecked(Loop));
	const auto Once=Parse(Delta.Impacts[0]);
	TestTrue(TEXT("Missing local attachments skip one cue and place the other two in the world"),
		Str(*Body,TEXT("attach"))==TEXT("world") && Int(*Body,TEXT("strength"))==1 &&
		Str(*Once,TEXT("cue"))==TEXT("impact") && Bool(*Once,TEXT("reliable")) && Str(*Once,TEXT("attach"))==TEXT("world") &&
		!Once->HasField(TEXT("socket")));
	TestTrue(TEXT("Reliable duplication drops both impact and loop update"),!Cursor.Accept(*Newer,Delta) &&
		Delta.Impacts.IsEmpty() && Delta.Updated.IsEmpty());
	TestTrue(TEXT("Restored socket updates the running loop"),Cursor.Accept(*Poll(TEXT("socket")),Delta) &&
		Delta.Updated.Contains(Loop) && Delta.Impacts.IsEmpty());

	// Both impacts for each pulse now fit. Read beyond the first 64-event page.
	TArray<FString> Steps;
	for (int32 I=0; I<35; ++I) Steps.Add(TEXT(R"({"do":"effect_apply","owner":"alice","effect":"pulse"})"));
	const auto Batch=FString::Printf(TEXT(R"({"do":[%s]})"),*FString::Join(Steps,TEXT(",")));
	if (!T.Send(TEXT("burst"),*Batch).bAccepted) return false;
	TSet<int64> Played;
	for (const auto* Page : {TEXT("first_page"),TEXT("last_page")})
	{
		if (!TestTrue(TEXT("Accept impact page"),Cursor.Accept(*Poll(Page),Delta))) return false;
		TestEqual(TEXT("Bounded page"),Delta.Impacts.Num(),Played.IsEmpty() ? 64 : 6);
		for (const auto& Cue : Delta.Impacts) Played.Add(Int(*Parse(Cue),TEXT("seq")));
	}
	TestEqual(TEXT("Each impact exactly once"),Played.Num(),70);
	const auto BeforeRevoke=Poll(TEXT("already_sent"));
	Query->SetBoolField(TEXT("visible"),false);
	TestTrue(TEXT("Revocation stops immediately"),!Begin() && Delta.Stopped.Contains(Loop));
	TestFalse(TEXT("Revocation invalidates in-flight results"),Cursor.Accept(*BeforeRevoke,Delta));
	if (!T.Reopen()) return false;
	Query->RemoveField(TEXT("visible"));
	T.Send(TEXT("offline"),TEXT(R"({"do":"effect_apply","owner":"alice","effect":"pulse"})"));
	TestTrue(TEXT("Rejoin restores a single loop with no past impacts"),Cursor.Accept(*Poll(TEXT("rejoin")),Delta) &&
		Delta.Started.Num()==1 && Delta.Impacts.IsEmpty());
	const auto BeforeViewerChange=Poll(TEXT("viewer_old"));
	TestTrue(TEXT("Changing viewer generation clears presentation"),Cursor.Begin(TEXT("test_world"),TEXT("alice"),2,*Query,Delta) &&
		Delta.Stopped.Contains(Loop) && !Query->HasField(TEXT("after")));
	TestFalse(TEXT("Previous generation ignored"),Cursor.Accept(*BeforeViewerChange,Delta));
	T.Send(TEXT("wrong_viewer"),*Json(*Query),0,TEXT("stale_viewer"));
	return true;
}
#endif
