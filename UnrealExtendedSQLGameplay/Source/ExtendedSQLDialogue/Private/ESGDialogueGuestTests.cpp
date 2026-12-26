// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGDialogueHandle.h"
#include "ESGIntentComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueGuestReceiptTest, "UnrealExtendedSQLGameplay.Dialogue.GuestReceipt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueGuestReceiptTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	FESQLWorldPlan World;
	World.ProfileId = DB.Profile.Id;
	auto& Release = World.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = DB.Profile.InitialSchema;
	FESQLUpgradeReport Report;
	const auto Prepared = FESQLWorld::Prepare(World, {}, DB.Profile.Path, Report);
	if (!TestTrue(TEXT("Prepare managed authority ") + Prepared.Message, Prepared.IsSuccess())) return false;
	DB.Profile.InitialSchema.Reset();
	DB.Profile.OpenMode = EESQLOpenMode::OpenExisting;
	DB.Profile.bManagedWorld = true;
	if (!DB.Open()) return false;

	DB.Send(TEXT("offer"), TEXT(R"({"do":"dialogue_start","session":"gate","membership":"a","members":[{"player":"bo","membership":"b"}],
		"nodes":{"start":{"type":"start","next":"prompt"},
		"prompt":{"type":"line","decides":"anyone","options":["agree","leave"]},
		"agree":{"type":"option","button":"go","next":"give"},
		"leave":{"type":"option","button":"skip","next":"end"},
		"give":{"type":"step","actions":[{"do":"rule_change","key":"tickets","amount":1}],"next":"end"},
		"end":{"type":"end","outcome":"finished"}}})"));
	const auto Shown = DB.Send(TEXT("view"), TEXT(R"({"do":"dialogue_view","session":"gate","membership":"b"})"), 0, TEXT(""), TEXT("bo"));
	FESGDialogueHandle Handle;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	R.Issuer = TEXT("bo");
	R.ExpectedRevision = Shown.Revision;
	if (!TestTrue(TEXT("Bind the host's own view"), Handle.Publish(R.Scope, R.Issuer, Shown.Revision, *Parse(Shown.Output)))) return false;
	FESGIntent Intent;
	Intent.Verb = TEXT("dialogue_choose");
	Intent.Target = TEXT("gate");
	Intent.OfferedRevision = Shown.Revision;
	Intent.RequestId = FGuid::NewGuid();
	TestTrue(TEXT("No borrowed identity"), Handle.Resolve(R.Scope, TEXT("alice"), Intent).IsEmpty());
	TestTrue(TEXT("No borrowed scope"), Handle.Resolve(TEXT("other"), R.Issuer, Intent).IsEmpty());
	Intent.Selection = 32;
	TestTrue(TEXT("No fabricated edge"), Handle.Resolve(R.Scope, R.Issuer, Intent).IsEmpty());
	Intent.Selection = 0;
	Intent.Verb = TEXT("dialogue_resume");
	TestTrue(TEXT("No fabricated settlement"), Handle.Resolve(R.Scope, R.Issuer, Intent).IsEmpty());
	Intent.Verb = TEXT("dialogue_choose");
	const FString Command = Handle.Resolve(R.Scope, R.Issuer, Intent);
	if (!TestFalse(TEXT("Resolve offered intent"), Command.IsEmpty())) return false;
	const auto Plan = Parse(Command);
	TestEqual(TEXT("Controller selection binds exact edge"), Str(*Plan, TEXT("edge")), FString(TEXT("agree")));
	TestEqual(TEXT("Bound membership"), Str(*Plan, TEXT("membership")), FString(TEXT("b")));
	TestEqual(TEXT("Bound service revision"), Int(*Plan, TEXT("service_revision"), -1), int64(0));

	R.Input = TEXT(R"({"verb":"dialogue_choose","target":"gate","selection":0,"version":1})");
	auto Attempts = MakeShared<int32>(0);
	R.Resolve = [Attempts, Command](const FJsonObject&, const FJsonObject&) -> TSharedPtr<FJsonObject>
	{
		++*Attempts;
		return Parse(Command);
	};
	R.Request = TEXT("guest_") + LexToString(DB.Db->GetWorldEpoch()) + TEXT("_") + Intent.RequestId.ToString(EGuidFormats::Digits);
	const auto Taken = DB.Run(R);
	TestTrue(TEXT("Accepted once ") + Taken.Reason, Taken.bAccepted && !Taken.bReplay);
	Handle.Reset();
	if (!DB.Reopen()) return false;
	const auto Retry = DB.Run(R);
	TestTrue(TEXT("Lost reply resolves after disconnect"), Retry.bReplay && Retry.bAccepted && Retry.Output == Taken.Output);
	const auto Original = R.Input;
	R.Input = TEXT(R"({"verb":"dialogue_choose","target":"gate","selection":1,"version":1})");
	TestEqual(TEXT("Different payload"), DB.Run(R).Reason, FString(TEXT("request_conflict")));
	R.Input = Original;
	R.Disclose = [](){ return false; };
	const auto Private = DB.Run(R);
	TestTrue(TEXT("Revoked disclosure clears reply"), Private.bReplay && Private.Output.IsEmpty() && Private.Reason == TEXT("private"));
	R.Disclose = nullptr;
	auto Removed = MakeShared<bool>(false);
	PruneGuestReceipt(DB.Db.ToSharedRef(), R.Scope, R.Issuer, Intent.RequestId,
		[Removed](FESQLResult Result){ *Removed = Result.IsSuccess(); });
	DB.Drain();
	TestTrue(TEXT("Pruned"), *Removed);
	if (!DB.Reopen()) return false;
	const auto Expired = DB.Run(R);
	TestTrue(TEXT("Expiry preserves outcome without private details"), Expired.bReplay && Expired.bAccepted &&
		Expired.Output.IsEmpty() && Expired.Reason == TEXT("private"));
	TestEqual(TEXT("No plan rebuild on retry"), *Attempts, 1);
	const auto Paid = DB.Send(TEXT("tickets"), TEXT(R"({"do":"rule_read","key":"tickets"})"), 0, TEXT(""), TEXT("bo"));
	TestEqual(TEXT("One ticket"), Int(*Parse(Paid.Output), TEXT("value")), int64(1));
	return true;
}
#endif
