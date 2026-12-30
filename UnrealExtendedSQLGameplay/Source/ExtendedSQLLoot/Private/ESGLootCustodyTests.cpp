// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootGrantVariantTest, "UnrealExtendedSQLGameplay.Loot.GrantVariant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootGrantVariantTest::RunTest(const FString&)
{
	using namespace ESG;
	if (!IsFeatureLoaded(TEXT("items"))) { AddInfo(TEXT("Requires Items.")); return true; }
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("setup"),TEXT(R"({"do":[
		{"do":"item_define","item":"leaf","max_stack":10},
		{"do":"item_container_add","container":"bag","owner":"alice","slots":1},
		{"do":"item_container_add","container":"box","owner":"alice","slots":3},
		{"do":"item_give","item":"leaf","count":2,"to":"bag"},
		{"do":"item_give","item":"leaf","count":2,"to":"box"},
		{"do":"loot_define","table":"leaves","entries":[{"id":"leaf","weight":1,"actions":[{"do":"item_give","item":"leaf","to":"bag"}]}]},
		{"do":"loot_define","table":"parcel","entries":[{"id":"reward","weight":1,"most_times":1,"actions":[{"do":"item_give","item":"leaf","to":"box"}]}]}
	]})"));
	// The full bag can add to the original stack but has no slot for a different variant.
	const auto Forecast=DB.Send(TEXT("forecast"),TEXT(R"({"do":"loot_forecast","trials":2,"table":"leaves","grant_variant":"bonus",
		"choose":1,"preflight":true,"exclude_on":["no_room"]})"));
	TestEqual(TEXT("Forecast uses the new stack key"),Int(*Parse(Forecast.Output),TEXT("refused")),int64(2));
	DB.Send(TEXT("blocked"),TEXT(R"({"do":"loot_roll","roll":"fit","table":"leaves","grant_variant":"bonus","choose":1,
		"preflight":true,"exclude_on":["no_room"]})"),0,TEXT("short_offer"));
	DB.Send(TEXT("normal"),TEXT(R"({"do":"loot_roll","roll":"fit","table":"leaves"})"));
	DB.Send(TEXT("conflict"),TEXT(R"({"do":"loot_roll","roll":"overlap","grant_variant":"bonus","entries":[
		{"id":"other","chance":1,"actions":[{"do":"item_give","item":"leaf","to":"box","variant":"authored"}]}]})"),0,TEXT("grant_variant_conflict"));
	DB.Send(TEXT("external"),TEXT(R"({"do":"loot_roll","roll":"external","defer":true,"grant_variant":"bonus","provider":"mail","table":"leaves"})"),0,TEXT("bad_roll"));
	const auto Open=TEXT(R"({"do":"loot_open","roll":"delivery","seed":3,"choose":1,"preflight":true,
		"grant_variant":"bonus","reroll":{"fee":0},"entries":[{"id":"bundle","chance":1,"table":"parcel"}]})");
	FESGRequest Guest;
	Guest.Scope=TEXT("test_world");
	Guest.Issuer=TEXT("alice");
	Guest.Request=TEXT("untrusted");
	Guest.Input=Open;
	Guest.Resolve=[](const FJsonObject& Input,const FJsonObject&){return Clone(Input);};
	TestEqual(TEXT("A resolved guest cannot supply a grant variant"),DB.Run(Guest).Reason,FString(TEXT("denied")));
	DB.Send(TEXT("offer"),Open);
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("again"),TEXT(R"({"do":"loot_reroll","roll":"delivery","revision":1})"));
	DB.Send(TEXT("relabel"),TEXT(R"({"do":"loot_roll","roll":"delivery","grant_variant":"other"})"),0,TEXT("grant_variant_conflict"));
	const auto Take=TEXT(R"({"do":"loot_choose","roll":"delivery","revision":2,"picked":["option_1"]})");
	DB.Send(TEXT("accept"),Take);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Replayed claim"),DB.Send(TEXT("accept"),Take).bReplay);
	TestTrue(TEXT("Duplicate roll"),Bool(*Parse(DB.Send(TEXT("duplicate"),Open).Output),TEXT("duplicate")));
	DB.Send(TEXT("paid_relabel"),TEXT(R"({"do":"loot_roll","roll":"delivery","grant_variant":"other"})"),0,TEXT("grant_variant_conflict"));
	const auto Tagged=TEXT(R"({"do":"item_count","from":"box","item":"leaf","variant":"bonus"})");
	TestEqual(TEXT("Exactly one marked item after reopening"),Int(*Parse(DB.Send(TEXT("count"),Tagged).Output),TEXT("count"),-1),int64(1));
	DB.Send(TEXT("direct"),TEXT(R"({"do":"loot_roll","roll":"direct","grant_variant":"bonus","entries":[
		{"id":"simple","chance":1,"actions":[{"do":"item_give","item":"leaf","to":"box"}]}]})"));
	TestEqual(TEXT("Immediate and chosen grants agree"),Int(*Parse(DB.Send(TEXT("both"),Tagged).Output),TEXT("count"),-1),int64(2));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootFrozenUpgradeTest, "UnrealExtendedSQLGameplay.Loot.FrozenUpgrade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootFrozenUpgradeTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("create"), TEXT(R"({"do":"loot_source","source":"chest","players":["alice","bo","cy"],"shared":true})"));
	DB.Send(TEXT("author"), TEXT(R"({"do":"loot_define","table":"treasure","entries":[
		{"id":"amber","chance":1,"actions":[{"do":"rule_change","key":"gold","amount":2}]},
		{"id":"ruby","chance":1,"scope":"world","most_times":1,"actions":[{"do":"rule_change","key":"gold","amount":7}]}]})"));
	DB.Send(TEXT("open"), TEXT(R"({"do":"loot_roll","table":"treasure","roll":"old","seed":1,"choose":1,"catalog_version":4,
		"generation":1,"source":"chest"})"));
	DB.Send(TEXT("replace"), TEXT(R"({"do":"loot_define","table":"treasure","entries":[
		{"id":"ruby","chance":1,"actions":[{"do":"rule_change","key":"gold","amount":100}]}]})"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("premature"), TEXT(R"({"do":"loot_compact","roll":"old","revision":1,"generation":1})"), 0, TEXT("not_settled"));
	const auto Patch = Parse(TEXT(R"({"do":"loot_upgrade","roll":"old","owner":"alice","revision":1,"generation":1,
		"from_catalog":4,"catalog_version":5,"option_ids":["gem","gem"]})"));
	DB.Send(TEXT("ambiguous"), *Json(*Patch), 0, TEXT("invalid_upgrade"));
	Patch->SetBoolField(TEXT("quarantine"),true);
	DB.Send(TEXT("isolate"), *Json(*Patch));
	const auto Hidden = DB.Send(TEXT("hidden"), TEXT(R"({"do":"loot_view","roll":"old","generation":1})"));
	TestFalse(TEXT("Suspend incompatible claims"), Parse(Hidden.Output)->HasField(TEXT("options")));
	DB.Send(TEXT("blocked"), TEXT(R"({"do":"loot_restock","source":"chest","players":["alice"],"generation":1,"revision":1})"), 0, TEXT("source_busy"));
	Patch->SetBoolField(TEXT("quarantine"),false);
	Patch->SetNumberField(TEXT("revision"),2);
	Patch->SetField(TEXT("option_ids"),Parse(TEXT(R"({"v":["golden","red"]})"))->TryGetField(TEXT("v")));
	DB.Send(TEXT("repair"), *Json(*Patch));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("obsolete"), TEXT(R"({"do":"loot_choose","roll":"old","generation":1,"revision":1,"picked":["option_2"]})"), 0, TEXT("stale_offer"));
	const auto Redeem = TEXT(R"({"do":"loot_choose","roll":"old","generation":1,"revision":3,"picked":["red"]})");
	DB.Send(TEXT("winner"), Redeem, 0, TEXT(""), TEXT("bo"));
	TestEqual(TEXT("Original terms"), Int(*Parse(DB.Send(TEXT("reward"), TEXT(R"({"do":"rule_read","key":"gold"})"), 0, TEXT(""), TEXT("bo")).Output),TEXT("value")), int64(7));
	DB.Send(TEXT("settled_rename"), TEXT(R"({"do":"loot_upgrade","roll":"old","owner":"alice","revision":4,
		"generation":1,"from_catalog":5,"catalog_version":6,"option_ids":["first","second"]})"));
	DB.Send(TEXT("gc"), TEXT(R"({"do":"loot_compact","roll":"old","generation":1,"revision":5})"));
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Lost original reply"), DB.Send(TEXT("winner"), Redeem, 0, TEXT(""), TEXT("bo")).bReplay);
	const TCHAR* Read = TEXT(R"({"do":"loot_receipt","roll":"old","generation":1})");
	const auto Receipt = Parse(DB.Send(TEXT("restore"), Read, 0, TEXT(""), TEXT("bo")).Output);
	TestTrue(TEXT("Compact receipt"), Bool(*Receipt,TEXT("value")) && Bool(*Receipt,TEXT("compacted")) &&
		Arr(*Receipt,TEXT("picked")).Num() == 1 && Arr(*Receipt,TEXT("picked"))[0]->AsString()==TEXT("second"));
	TestFalse(TEXT("Another member cannot read picks"), Parse(DB.Send(TEXT("other"), Read).Output)->HasField(TEXT("outcomes")));
	const auto Earlier = DB.Send(TEXT("again"), TEXT(R"({"do":"loot_open","roll":"replacement","source":"chest","generation":1})"));
	TestEqual(TEXT("Compact source remains consumed"), Str(*Parse(Earlier.Output),TEXT("roll")), FString(TEXT("old")));
	DB.Send(TEXT("next"), TEXT(R"({"do":"loot_restock","source":"chest","generation":1,"revision":1,"players":["alice"]})"));
	// The chest is filled again. What bo has got from it stays readable for bo alone.
	TestEqual(TEXT("The recipient keeps the receipt"), Arr(*Parse(DB.Send(TEXT("own_receipt"), Read, 0, TEXT(""), TEXT("bo")).Output),TEXT("outcomes")).Num(), 1);
	DB.Send(TEXT("stale_generation"), Read, 0, TEXT("denied"), TEXT("cy"));
	DB.Send(TEXT("new_open"), TEXT(R"({"do":"loot_open","table":"treasure","roll":"fresh","generation":2,"source":"chest","seed":1})"));
	TestEqual(TEXT("Fresh stock uses current terms"), Int(*Parse(DB.Send(TEXT("balance"), TEXT(R"({"do":"rule_read","key":"gold"})")).Output),TEXT("value")), int64(100));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootLostConfirmationTest, "UnrealExtendedSQLGameplay.Loot.LostConfirmation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootLostConfirmationTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("source"), TEXT(R"({"do":"loot_source","source":"cache","players":["alice","bo"],"shared":true})"));
	DB.Send(TEXT("open"), TEXT(R"({"do":"loot_roll","roll":"parcel","provider":"mailer","source":"cache","generation":1,
		"seed":42,"ends_at":30,"defer":true,"entries":[{"id":"token","scope":"world","limit_by":"units","most_times":4,
		"chance":1,"count":4,"actions":[{"do":"loot_external","grant":"voucher","use_count":true}]}]})"));
	DB.Send(TEXT("no_local"), TEXT(R"({"do":"loot_take","roll":"parcel","revision":1,"generation":1})"), 0, TEXT("dispatch_required"));
	const TCHAR* Pending = TEXT(R"({"do":"loot_pending","source":"cache"})");
	TestEqual(TEXT("Rebuild after reconnect"),Int(*Parse(DB.Send(TEXT("list"),Pending,0,TEXT(""),TEXT("bo")).Output),TEXT("count")),int64(1));
	const TCHAR* First = TEXT(R"({"do":"loot_dispatch","roll":"parcel","dispatch":"first","provider":"mailer","revision":1,"generation":1})");
	DB.Send(TEXT("post"), First, 1, TEXT(""), TEXT("bo"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("negative"), TEXT(R"({"do":"loot_reconcile","roll":"parcel","revision":2,"generation":1,"dispatch":"first",
		"provider":"mailer","not_applied":true})"), 3);
	DB.Send(TEXT("same"), First, 3, TEXT("dispatch_used"));
	const TCHAR* Second = TEXT(R"({"do":"loot_dispatch","roll":"parcel","dispatch":"second","provider":"mailer","revision":3,"generation":1})");
	DB.Send(TEXT("retry"), Second, 4, TEXT(""), TEXT("bo"));
	if (!DB.Reopen()) return false;
	const TCHAR* Read = TEXT(R"({"do":"loot_outbox","dispatch":"second","provider":"mailer"})");
	const auto Letter = Parse(DB.Send(TEXT("payload"),Read,5).Output);
	TestTrue(TEXT("Frozen external request"), Str(*Letter,TEXT("owner"))==TEXT("bo") &&
		Json(*Letter).Contains(TEXT("voucher")) && Arr(*Letter,TEXT("payload")).Num()==1);
	DB.Send(TEXT("revoke"), TEXT(R"({"do":"loot_access","source":"cache","generation":1,"revision":1,"players":["alice"]})"),6);
	TestEqual(TEXT("Outstanding view cleared"),Int(*Parse(DB.Send(TEXT("revoked"),Pending,6,TEXT(""),TEXT("bo")).Output),TEXT("count")),int64(0));
	DB.Send(TEXT("expired"), TEXT(R"({"do":"loot_expire","roll":"parcel","revision":4,"generation":1})"),30,TEXT("stale_offer"));
	DB.Send(TEXT("restock"), TEXT(R"({"do":"loot_restock","source":"cache","revision":2,"generation":1,"players":["alice"]})"),30,TEXT("source_busy"));
	const TCHAR* Settle = TEXT(R"({"do":"loot_reconcile","roll":"parcel","dispatch":"second","provider":"mailer","revision":4,
		"generation":1,"confirmation":"confirmed"})");
	DB.Send(TEXT("accepted"), Settle, 31);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Lost settlement response"), DB.Send(TEXT("accepted"), Settle, 32).bReplay);
	DB.Send(TEXT("twice"), Settle, 32, TEXT("stale_dispatch"));
	const auto Done = Parse(DB.Send(TEXT("detail"),Read,32).Output);
	TestTrue(TEXT("Sent once, payload retired"), Str(*Done,TEXT("status"))==TEXT("paid") && !Done->HasField(TEXT("payload")));
	const auto Final = Parse(DB.Send(TEXT("counter"),TEXT(R"({"do":"loot_times","scope":"world","group":"token"})"),32).Output);
	TestTrue(TEXT("Reservation converted once"),Int(*Final,TEXT("reserved"))==0 && Int(*Final,TEXT("issued"))==4);
	// The access to the chest is gone, but not the proof of what came from it.
	const TCHAR* Proof = TEXT(R"({"do":"loot_receipt","roll":"parcel","generation":1})");
	TestEqual(TEXT("The recipient still reads it"),Arr(*Parse(DB.Send(TEXT("own"),Proof,32,TEXT(""),TEXT("bo")).Output),TEXT("outcomes")).Num(),1);
	TestFalse(TEXT("Nobody else learns the content"),Parse(DB.Send(TEXT("private"),Proof,32).Output)->HasField(TEXT("outcomes")));
	DB.Send(TEXT("unnamed"), TEXT(R"({"do":"loot_roll","roll":"missing","seed":42,"defer":true,"entries":[
		{"id":"token","chance":1,"actions":[{"do":"loot_external","grant":"voucher"}]}]})"),32,TEXT("mixed_delivery"));
	DB.Send(TEXT("mixed"), TEXT(R"({"do":"loot_roll","roll":"mixed","provider":"mailer","seed":42,"defer":true,"entries":[
		{"id":"coin","chance":1,"actions":[{"do":"rule_change","key":"coins","amount":1}]}]})"),32,TEXT("mixed_delivery"));
	DB.Send(TEXT("unknown"), TEXT(R"({"do":"loot_roll","roll":"unknown","seed":42,"defer":true,"entries":[
		{"id":"coin","chance":1,"actions":[{"do":"unregistered_provider"}]}]})"),32,TEXT("missing_provider"));
	DB.Send(TEXT("fund"),TEXT(R"({"do":"rule_fact","key":"coins","value":3})"),32);
	DB.Send(TEXT("mail_offer"),TEXT(R"({"do":"loot_roll","roll":"mail_offer","seed":42,"provider":"mailer","choose":1,
		"reroll":{"currency":"coins","fee":1},"entries":[{"id":"letter","chance":1,
		"actions":[{"do":"loot_external","grant":"badge"}]}]})"),32);
	if (!DB.Reopen()) return false;
	const auto Again = DB.Send(TEXT("another"),TEXT(R"({"do":"loot_reroll","roll":"mail_offer","revision":1})"),33);
	TestTrue(TEXT("Reroll preserves frozen provider"),Bool(*Parse(Again.Output),TEXT("external")));
	DB.Send(TEXT("retry_mail"),TEXT(R"({"do":"loot_dispatch","roll":"mail_offer","provider":"mailer",
		"revision":2,"dispatch":"third","picked":["option_1"]})"),33);
	DB.Send(TEXT("used_proof"),TEXT(R"({"do":"loot_reconcile","roll":"mail_offer","provider":"mailer",
		"revision":3,"dispatch":"third","confirmation":"confirmed"})"),33,TEXT("invalid_confirmation"));
	DB.Send(TEXT("fresh_proof"),TEXT(R"({"do":"loot_reconcile","roll":"mail_offer","provider":"mailer",
		"revision":3,"dispatch":"third","confirmation":"receipt_two"})"),33);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootRetainedDropTest, "UnrealExtendedSQLGameplay.Loot.RetainedDrop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootRetainedDropTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!IsFeatureLoaded(TEXT("items"))) { AddInfo(TEXT("Requires Items.")); return true; }
	if (!DB.Open()) return false;
	DB.Send(TEXT("inventory"), TEXT(R"({"do":[{"do":"item_container_add","container":"pack","owner":"alice","slots":1},
		{"do":"item_define","item":"rock","max_stack":1},{"do":"item_define","item":"prize","max_stack":1},
		{"do":"item_give","to":"pack","item":"rock","stack":"rock_one"}]})"));
	DB.Send(TEXT("drop"), TEXT(R"({"do":"loot_roll","roll":"fallen","seed":42,"defer":true,
		"entries":[{"id":"gear","quality":2,"chance":1,"actions":[{"do":"rule_change","key":"picked","amount":1},
		{"do":"item_give","to":"pack","item":"prize","stack":"reward","state":{"wear":{"roll":[5,9]}}}]}]})"));
	const TCHAR* Take = TEXT(R"({"do":"loot_take","roll":"fallen","revision":1})");
	DB.Send(TEXT("blocked"),Take,0,TEXT("no_room"));
	if (!DB.Reopen()) return false;
	TestEqual(TEXT("Failed grant rolls back earlier action"),Int(*Parse(DB.Send(TEXT("before"),TEXT(R"({"do":"rule_read","key":"picked"})")).Output),TEXT("value")),int64(0));
	TestEqual(TEXT("Durable drop after losing its actor"),Int(*Parse(DB.Send(TEXT("available"),TEXT(R"({"do":"loot_pending"})")).Output),TEXT("count")),int64(1));
	TestEqual(TEXT("Private drop stays private"),Int(*Parse(DB.Send(TEXT("guest"),TEXT(R"({"do":"loot_pending"})"),0,TEXT(""),TEXT("bo")).Output),TEXT("count")),int64(0));
	DB.Send(TEXT("clear"),TEXT(R"({"do":"item_take","from":"pack","item":"rock","count":1})"));
	DB.Send(TEXT("claim"),Take);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Lost pickup receipt"), DB.Send(TEXT("claim"),Take).bReplay);
	DB.Send(TEXT("duplicate"),Take,0,TEXT("stale_offer"));
	TestEqual(TEXT("One reward"),Int(*Parse(DB.Send(TEXT("count"),TEXT(R"({"do":"item_count","from":"pack","item":"prize"})")).Output),TEXT("count")),int64(1));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootRecipientFenceTest, "UnrealExtendedSQLGameplay.Loot.RecipientFence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootRecipientFenceTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	auto Offer = Parse(TEXT(R"({"do":"loot_roll","roll":"now","seed":1,"owner":"bo","entries":[
		{"id":"gold","chance":1,"actions":[{"do":"rule_change","key":"gold","amount":2}]}]})"));
	// The host opens it for bo. A guest cannot do that for somebody else.
	DB.Send(TEXT("instant"), *Json(*Offer));
	FESGRequest Guest;
	Guest.Scope = TEXT("test_world"); Guest.Issuer = TEXT("alice"); Guest.Request = TEXT("guest"); Guest.Input = TEXT("{}");
	Guest.Resolve = [Offer](const FJsonObject&, const FJsonObject&)
	{
		auto Own = Clone(*Offer);
		Own->SetStringField(TEXT("roll"),TEXT("stolen"));
		return TSharedPtr<FJsonObject>(Own);
	};
	TestEqual(TEXT("Only for oneself"), DB.Run(Guest).Reason, FString(TEXT("denied")));
	Offer->SetStringField(TEXT("roll"),TEXT("gift"));
	const TCHAR* Read = TEXT(R"({"do":"rule_read","key":"gold"})");
	TestEqual(TEXT("No award to opener"), Int(*Parse(DB.Send(TEXT("alice"),Read).Output),TEXT("value")), int64(0));
	TestEqual(TEXT("The one it was opened for has it"), Int(*Parse(DB.Send(TEXT("bo"),Read,0,TEXT(""),TEXT("bo")).Output),TEXT("value")), int64(2));
	Offer->SetBoolField(TEXT("defer"),true);
	DB.Send(TEXT("defer"),*Json(*Offer));
	Offer->RemoveField(TEXT("defer"));
	Offer->SetStringField(TEXT("roll"),TEXT("choice"));
	Offer->SetNumberField(TEXT("choose"),1);
	DB.Send(TEXT("choose"),*Json(*Offer));
	if (!DB.Reopen()) return false;
	const TCHAR* Take = TEXT(R"({"do":"loot_take","roll":"gift","revision":1})");
	DB.Send(TEXT("wrong"),Take,0,TEXT("denied"));
	DB.Send(TEXT("collect"),Take,0,TEXT(""),TEXT("bo"));
	DB.Send(TEXT("select"),TEXT(R"({"do":"loot_choose","roll":"choice","revision":1,"picked":["option_1"]})"),0,TEXT(""),TEXT("bo"));
	TestEqual(TEXT("All payments go to recipient"), Int(*Parse(DB.Send(TEXT("paid"),Read,0,TEXT(""),TEXT("bo")).Output),TEXT("value")), int64(6));
	TestEqual(TEXT("No payment to issuer"), Int(*Parse(DB.Send(TEXT("unpaid"),Read).Output),TEXT("value")), int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootAffixGuardsTest, "UnrealExtendedSQLGameplay.Loot.AffixGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootAffixGuardsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const TCHAR* Prefix = TEXT(R"({"do":"loot_define","table":"prefix","entries":[
		{"id":"hidden","weight":1,"eligible":false,"only_when":{"ask":"rule_scalar","key":"missing","is":1},"actions":[]},
		{"id":"bright","weight":1,"only_when":{"ask":"rule_read","key":"smith","is":1},"actions":[]}]})");
	DB.Send(TEXT("prefix"),Prefix);
	DB.Send(TEXT("suffix"),TEXT(R"({"do":"loot_define","table":"suffix","entries":[
		{"id":"bold","weight":1,"only_when":{"ask":"rule_read","key":"mage","is":1},"actions":[]}]})"));
	DB.Send(TEXT("rank"),TEXT(R"({"do":[{"do":"rule_fact","key":"smith","value":1},{"do":"rule_fact","key":"mage","value":1}]})"));
	const TCHAR* Reward = TEXT(R"({"do":"loot_roll","roll":"smithing","seed":7,"defer":true,"entries":[
		{"id":"disabled","chance":1,"eligible":false,"only_when":{"ask":"rule_scalar","key":"missing","is":1},"actions":[{"do":"rule_change","key":"hidden","amount":1}]},
		{"id":"gear","chance":1,"affixes":{"table":"prefix"},"actions":[
			{"do":"rule_change","key":"forged","amount":1},{"do":"rule_emit","event":"forged","traits":[{"table":"suffix"}]}]}]})");
	const auto Rolled = Parse(DB.Send(TEXT("roll"),Reward).Output);
	TestEqual(TEXT("Only active result"),Arr(*Rolled,TEXT("options")).Num(),1);
	if (!DB.Reopen()) return false;
	const TCHAR* Take = TEXT(R"({"do":"loot_take","roll":"smithing","revision":1})");
	DB.Send(TEXT("lock"),TEXT(R"({"do":"rule_fact","key":"smith","value":0})"));
	DB.Send(TEXT("blocked_prefix"),Take,0,TEXT("stale_build"));
	DB.Send(TEXT("swap"),TEXT(R"({"do":[{"do":"rule_fact","key":"smith","value":1},{"do":"rule_fact","key":"mage","value":0}]})"));
	DB.Send(TEXT("blocked_suffix"),Take,0,TEXT("stale_build"));
	DB.Send(TEXT("unlock"),TEXT(R"({"do":"rule_fact","key":"mage","value":1})"));
	DB.Send(TEXT("collect"),Take);
	TestEqual(TEXT("Paid once"),Int(*Parse(DB.Send(TEXT("result"),TEXT(R"({"do":"rule_read","key":"forged"})")).Output),TEXT("value")),int64(1));

	FESGContext Guest;
	Guest.Issuer = TEXT("alice");
	Guest.bResolvedIntent = true;
	TestFalse(TEXT("Resolved intent cannot author catalog"),Guest.Run(TEXT("loot_define"),*Parse(Prefix)));
	Guest.Error.Reset();
	TArray<FString> Grants;
	Guest.VisibleQuestions = &Grants;
	auto Plan = Parse(TEXT(R"({"roll":"check","seed":1,"entries":[
		{"id":"medal","chance":1,"only_when":{"ask":"rule_read","key":"private","is":0},
		"actions":[{"do":"rule_change","key":"medals","amount":1}]}]})"));
	// The condition was written by the host, so it may read what the guest may not ask.
	TestTrue(TEXT("The question of the author is answered"),Guest.Run(TEXT("loot_roll"),*Plan) && Arr(*Guest.Output,TEXT("options")).Num()==1);
	const auto Same = Parse(TEXT(R"({"when":{"ask":"rule_read","key":"private","is":0}})"));
	TestTrue(TEXT("The question of the guest stays unknown"),Guest.Run(TEXT("rule_evaluate"),*Same) && Str(*Guest.Output,TEXT("answer"))==TEXT("unknown"));
	return true;
}
#endif
