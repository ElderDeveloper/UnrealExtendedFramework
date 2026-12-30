// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "ESGIntentComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGBoundsTest,"UnrealExtendedSQLGameplay.Rules.ReadbackLimits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGBoundsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Fixture(*this);
	Fixture.Profile.Limits.MaxResultBytes = 2048;
	if (!Fixture.Open()) return false;
	FESGRequest R;
	R.Issuer=TEXT("ada");
	R.Scope=TEXT("test");
	R.Input=TEXT(R"({"do":"rule_change","key":"stars","amount":1})");
	bool Stopped=false;
	for (int32 I=1; I<100; ++I)
	{
		R.Request = LexToString(I);
		auto Outcome = Fixture.Run(R);
		if (Outcome.bAccepted) continue;
		TestEqual(TEXT("no oversized commit"),Outcome.Reason,FString(TEXT("scope_too_large")));
		R.Request = TEXT("verify");
		R.Input = TEXT(R"({"do":"rule_read","key":"stars"})");
		R.bPreview = true;
		auto Read = Fixture.Run(R);
		TestTrue(TEXT("last legal scope remains readable"),I>1 && Read.bAccepted && Int(*Parse(Read.Output),TEXT("value"))==I-1);
		Stopped=true;
		break;
	}
	TestTrue(TEXT("exercised byte limit"),Stopped);

	// Hold the plan and its one-digit revision size constant. Only the client's
	// note changes the number of bytes in the receipt and the traced bindings.
	FESGRequest Note;
	Note.Scope=TEXT("notes");
	Note.Issuer=TEXT("ada");
	Note.bTrace=true;
	Note.Resolve=[](const FJsonObject&, const FJsonObject&) { return Parse(TEXT(R"({"do":"rule_read","key":"stars"})")); };
	auto SendNote=[&](const TCHAR* Key,const FString& Text)
	{
		FJsonObject Input;
		Input.SetStringField(TEXT("note"),Text);
		Note.Request=Key;
		Note.Input=Json(Input);
		return Fixture.Run(Note);
	};
	const auto Empty=SendNote(TEXT("a"),FString());
	if (!TestTrue(TEXT("baseline receipt ") + Empty.Reason,Empty.bAccepted)) return false;
	// The snapshot reserves 29 bytes beyond the canonical input and outcome.
	FESQLStatement Size;
	Size.Sql=TEXT("SELECT 29+length(CAST(input AS BLOB))+length(CAST(outcome AS BLOB)) FROM rule_receipt WHERE scope='notes'");
	auto Measured=MakeShared<FESQLResult>();
	Fixture.Db->Read(MoveTemp(Size),[Measured](FESQLResult Reply){ *Measured=MoveTemp(Reply); });
	Fixture.Drain();
	if (!TestTrue(TEXT("measured receipt"),Measured->Rows.Num()==1)) return false;
	const int32 Room=int32(Fixture.Profile.Limits.MaxResultBytes-Measured->Rows[0][0].IntegerValue);
	const FString Unicode=TEXT("\u00E9\u20AC\U0001F680");
	const int32 Encoded=FTCHARToUTF8(*Unicode).Length();
	if (!TestTrue(TEXT("two, three and four byte UTF-8 characters"),Encoded==9 && Room>Encoded)) return false;
	const FString Filled=FString::ChrN(Room-Encoded,TEXT('x'))+Unicode;
	const auto Full=SendNote(TEXT("b"),Filled);
	TestTrue(TEXT("UTF-8 receipt exactly at the readback limit ") + Full.Reason,Full.bAccepted);
	TestEqual(TEXT("trace counts encoded bytes"),Full.Cost.BoundBytes-Empty.Cost.BoundBytes,int64(Room));
	const auto Beyond=SendNote(TEXT("c"),Filled+TEXT("x"));
	TestTrue(TEXT("one extra byte cannot commit"),!Beyond.bTerminal && Beyond.Reason==TEXT("receipt_too_large"));
	TestTrue(TEXT("exact-limit receipt can replay"),SendNote(TEXT("b"),Filled).bReplay);

	TestTrue(TEXT("strings don't count as nesting"), SafeDepth(TEXT(R"({"text":"[[{{}}]"})")));
	TestFalse(TEXT("bound parser depth"),SafeDepth(FString::ChrN(65,'[')+FString::ChrN(65,']')));
	auto State=MakeShared<FJsonObject>();
	TestFalse(TEXT("bad bounds"),Evaluate(R,*Parse(TEXT(R"({"do":"rule_change","key":"stars","amount":1,"max":false})")),State).bAccepted);
	FESGIntent Intent;
	Intent.Verb=TEXT("buy");
	Intent.Target=TEXT("wand");
	TestFalse(TEXT("missing request"),Intent.IsValid());
	Intent.RequestId=FGuid::NewGuid();
	TestTrue(TEXT("typed intent"),Intent.IsValid());
	Intent.Target=TEXT("table.field");
	TestFalse(TEXT("host selector refused"),Intent.IsValid());
	return true;
}
#endif
