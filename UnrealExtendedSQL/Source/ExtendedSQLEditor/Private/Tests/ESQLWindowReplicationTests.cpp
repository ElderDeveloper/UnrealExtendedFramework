// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLAudiences.h"
#include "ESQLHostStream.h"
#include "ESQLReplica.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Window/ESQLVisibility.h"
#include "Window/Screens/ESQLScreenReplication.h"

namespace ESQL::Window::ReplicationTests
{
namespace
{
	const TCHAR* PilotRule = TEXT("policies/pilot.policy.json");
	const TCHAR* Rank = TEXT("net-grant:profile.stats.rank:string");

	/** The lines of the preview, in any order. */
	TArray<FString> Sorted(TArray<FString> Lines)
	{
		Lines.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
		return Lines;
	}

	TArray<FString> LinesOf(const FSeen& Seen)
	{
		TArray<FString> Result;
		for (int32 I = 0; I < Seen.Rows.Num(); ++I) Result.Add(Seen.Line(I));
		return Sorted(Result);
	}

	/** A match with the published files: a host session with the world's rows, the host's stream and a guest's replica. Returns what the guest holds. */
	struct FMatch
	{
		TSharedPtr<FESQLPolicy> Policy = MakeShared<FESQLPolicy>();
		TSharedPtr<FESQLSession> Host;
		FString Error;

		FMatch(const FProjectCopy& Project, const FVisibility& Rules, const FString& Schema, const TArray<FString>& Seeds)
		{
			TArray<FString> Texts;
			for (const auto& Item : Rules.All()) Texts.Add(Project.Read(TEXT("policies/") + Item.Key + TEXT(".policy.json")));
			auto Status = Policy->Compile(Schema, Texts, FESQLAudiences::All());
			FESQLProfile Profile;
			Profile.Id = TEXT("preview_match");
			Profile.InitialSchema = Schema;
			for (const FString& Table : Seeds) Profile.InitialSchema += Project.Read(TEXT("seeds/") + Table + TEXT(".rows.sql"));
			for (const auto& Item : Policy->Columns) Profile.Resident.Add({Item.Key, {}});
			if (Status.IsSuccess()) Status = FESQLSession::Open(Profile, Host);
			Error = Status.Message;
		}
		~FMatch() { if (Host) Host->Close(); }

		TMap<FString, TArray<FString>> Guest(const FVisibility& Rules, const FPerson& Who)
		{
			TMap<FString, TArray<FString>> Result;
			TArray<FString> Tables;
			Policy->Columns.GetKeys(Tables);
			const auto Cut = Host ? Host->PinResidents(Tables) : nullptr;
			if (!Cut) { Error = TEXT("No committed cut"); return Result; }
			FESQLViewer Viewer;
			Viewer.Player = Who.Id;
			for (const auto& Group : Who.Groups) Viewer.Groups.Add(Group.Key, Group.Value);
			for (const FPerson& Person : Rules.People())
			{
				TMap<FString, FString> Groups;
				for (const auto& Group : Person.Groups) Groups.Add(Group.Key, Group.Value);
				Viewer.OwnerGroups.Add(FESQLKey(TArray<FESQLValue>{FESQLValue::Text(Person.Id)}), Groups);
			}
			FESQLHostStream Sender;
			FESQLStreamClient Client;
			FESQLReplica Replica;
			if (!Replica.Open(Policy.ToSharedRef()).IsSuccess() || !Sender.Begin(TEXT("match"), Policy.ToSharedRef(), Cut.ToSharedRef(), Viewer)) { Error = TEXT("The host's stream did not start"); return Result; }
			const double Deadline = FPlatformTime::Seconds() + 20;
			bool bApplied = false;
			while (!(bApplied && Sender.Idle()) && FPlatformTime::Seconds() < Deadline)
			{
				TArray<uint8> Packet, Receipt, Confirmation;
				if (!Sender.Pump()) { Error = TEXT("The host's stream failed"); break; }
				if (!Sender.Pop(Packet)) { FPlatformProcess::SleepNoStats(.001f); continue; }
				if (!Client.Receive(Packet, [&](const FESQLProjection& Rows) { return bApplied = Replica.Apply(Rows); }, Receipt, Confirmation)) { Error = TEXT("The guest refused a packet"); break; }
				if (!Receipt.IsEmpty()) Sender.Acknowledge(Receipt);
				if (!Confirmation.IsEmpty()) Sender.Acknowledge(Confirmation);
			}
			if (!bApplied) { if (Error.IsEmpty()) Error = TEXT("Nothing arrived in time"); return Result; }
			for (const auto& Table : Policy->Columns)
			{
				FSeen Seen;
				FRule Rule;
				FString Reason;
				FRule::Read(Rules.Text(Table.Key), Rule, Reason);
				Seen.Columns = Table.Value;
				for (const FString& Column : Seen.Columns) Seen.Json.Add(Rule.JsonColumns.Contains(Column));
				for (const auto& Row : Client.Rows())
				{
					if (Row.Table != Table.Key) continue;
					Seen.Rows.Add(Row);
					if (!Replica.Session()->FindRow(Row.Table, Row.Key)) Error = TEXT("The replica misses a row of ") + Row.Table;
				}
				Result.Add(Table.Key, LinesOf(Seen));
			}
			Replica.Reset();
			return Result;
		}
	};
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLReplicationRuleTest, "UnrealExtendedSQL.Window.Replication.Rule", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLReplicationRuleTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ReplicationTests;
	const FProjectCopy Project;
	FRule Rule;
	FString Error;
	for (const TCHAR* Table : {TEXT("pilot"), TEXT("progress"), TEXT("crew_state")})
	{
		const FString Text = Project.Read(FString(TEXT("policies/")) + Table + TEXT(".policy.json"));
		TestTrue(FString(Table) + TEXT(" keeps every byte. ") + Error, !Text.IsEmpty() && FRule::Read(Text, Rule, Error) && Rule.Write().Equals(Text, ESearchCase::CaseSensitive));
	}
	// Everything that the format can say and the controls cannot make.
	const FString Rare = TEXT(R"({"table":"bag","version":7,"key":["id"],"columns":["data","id","note"],"audience":{"kind":"custom","owner_column":"owner","group_columns":{"guild":"$owner","crew":"crew_id"},
		"rule":{"id":"MayOpen","version":3,"inputs":["owner","open"]}},"column_audiences":{"note":"guild","data":"everyone"},"json_columns":["data"],
		"fields":[{"column":"data","path":["slots",{"any":"key"},"a \"b\"\n",null],"type":"null","audience":"guild"},{"column":"data","path":[],"type":"string","audience":"owner"}],
		"branch_limits":[{"column":"data","path":[],"type":"object","audience":"crew"},{"column":"data","path":["slots",{"any":"key"}],"type":"object","audience":"server_only"}],"rows":"open = 0"})");
	FRule Again;
	if (!TestTrue(TEXT("Read a rule with every feature. ") + Error, FRule::Read(Rare, Rule, Error))) return false;
	const FString Written = Rule.Write();
	TestTrue(TEXT("Nothing is lost"), FRule::Read(Written, Again, Error) && Again.Write() == Written && Again.Grants.Num() == 4 && Again.RuleInputs.Num() == 2 && Again.Group(TEXT("guild")) == TEXT("$owner") &&
		Again.Rows == TEXT("open = 0") && Again.Version == TEXT("7") && Written.Contains(TEXT("\"any\": \"key\"")) && Written.Contains(TEXT("\"a \\\"b\\\"\\n\"")) && Written.Contains(TEXT("\"path\": [],")));
	TestEqual(TEXT("The name of a place"), Rule.Grants[0].Id(), FString(TEXT("data.slots.*[\"a \\\"b\\\"\\n\"][]:null")));
	TestTrue(TEXT("same_as"), FRule::Read(TEXT(R"({"table":"item","version":1,"key":["id"],"columns":["id"],"audience":{"kind":"same_as","table":"bag","column":"bag_id"},"column_audiences":{},"json_columns":[],"fields":[],"branch_limits":[]})"), Rule, Error) &&
		Rule.Parent == TEXT("bag") && Rule.Write().Contains(TEXT("\"column\": \"bag_id\"")) && !Rule.Write().Contains(TEXT("owner_column")));
	for (const TCHAR* Bad : {TEXT("[]"), TEXT("{"), TEXT("{\"table\":\"bag\",\"more\":1}"), TEXT("{\"table\":7}")})
		TestTrue(FString(TEXT("Refused with a reason: ")) + Bad, !FRule::Read(Bad, Rule, Error) && !Error.IsEmpty());
	// Order of a column that comes back, and the fields of a column that pauses.
	const TArray<FString> Order = {TEXT("id"), TEXT("a"), TEXT("b"), TEXT("c")};
	FRule Small;
	Small.Keys = Small.Columns = {TEXT("id")};
	for (const TCHAR* Column : {TEXT("c"), TEXT("a"), TEXT("b")}) Small.SetGate(Column, TEXT("everyone"), Order, FString(Column) == TEXT("b"));
	TestEqual(TEXT("Table order"), FString::Join(Small.Columns, TEXT(",")), FString(TEXT("id,a,b,c")));
	Small.SetGrant({TEXT("b"), {FPathPart::Key(TEXT("x"))}, TEXT("number"), TEXT("everyone")});
	Small.SetGate(TEXT("b"), TEXT("server_only"), Order, true);
	Small.SetGate(TEXT("a"), TEXT("server_only"), Order, false);
	TestTrue(TEXT("A plain column leaves the rule, a JSON column keeps its fields"), !Small.Columns.Contains(TEXT("a")) && Small.Gate(TEXT("b")) == TEXT("server_only") && Small.Columns.Contains(TEXT("b")) && Small.Grants.Num() == 1);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLReplicationPreviewTest, "UnrealExtendedSQL.Window.Replication.Preview", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLReplicationPreviewTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ReplicationTests;
	const FProjectCopy Project;
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:net")))) return false;
	TestEqual(TEXT("The first table with something to decide"), D.Window().PolicyTable, FString(TEXT("pilot")));
	TestEqual(TEXT("Ada is the first player"), D.Value(TEXT("bind:viewer")), FString(TEXT("ada")));
	const FString Work = D.Words(TEXT("work"));
	TestTrue(TEXT("Ada gets her own row"), Work.Contains(TEXT("{\"id\":\"ada\",\"display_name\":\"Ada\",\"crew_id\":\"orion\",\"profile\":{\"preferences\":{\"color\":\"cyan\"},\"stats\":{\"missions\":4,\"rank\":\"scout\"}},\"loadout\":{\"preferences\":{\"alerts\":true},\"tools\":[{\"id\":\"scanner\",\"level\":2},{\"id\":\"radio\",\"level\":1}]}}")));
	TestTrue(TEXT("Counted"), Work.Contains(TEXT("1 of 3 records visible to Ada")) && Work.Contains(TEXT("3 / 5 fields")) && Work.Contains(TEXT("1 / 1 rows")) && !Work.Contains(TEXT("Bo\"")));
	TestTrue(TEXT("Every table has a chip with its audience"), D.Label(TEXT("policy:mission")).Contains(TEXT("Catalog")) && D.Label(TEXT("policy:pilot")).Contains(TEXT("Owner")) &&
		D.Label(TEXT("policy:crew_state")).Contains(TEXT("Crew")) && D.Label(TEXT("policy:audit_log")).Contains(TEXT("Server only")));
	TestTrue(TEXT("A crew table for Mina. ") + D.Error(), D.Click(TEXT("policy:crew_state")) && D.Pick(TEXT("bind:viewer"), TEXT("mina")) &&
		D.Words(TEXT("work")).Contains(TEXT("{\"crew_id\":\"zenith\",\"wins\":4,\"level\":1}")) && !D.Words(TEXT("work")).Contains(TEXT("\"orion\"")));
	TestTrue(TEXT("The crew of the owner. ") + D.Error(), D.Click(TEXT("policy:progress")) && D.Pick(TEXT("bind:scope"), TEXT("crew")) && D.Pick(TEXT("bind:viewer"), TEXT("ada")) &&
		D.Words(TEXT("work")).Contains(TEXT("5 of 6 records visible to Ada")));
	TestTrue(TEXT("A spectator sees nothing of it. ") + D.Error(), D.Pick(TEXT("bind:viewer"), TEXT("Spectator")) && D.Words(TEXT("work")).Contains(TEXT("0 of 6 records visible to Spectator")) && D.Words(TEXT("work")).Contains(TEXT("[]")));
	TestTrue(TEXT("Table view. ") + D.Error(), D.Click(TEXT("policy:pilot")) && D.Pick(TEXT("bind:viewer"), TEXT("bo")) && D.Click(TEXT("net-format:Table")) && D.Has(TEXT("#netGrid")) && D.Words(TEXT("work")).Contains(TEXT("display_name")));
	TestTrue(TEXT("The choice of the player stays. ") + D.Error(), D.Click(TEXT("tab:data")) && D.Click(TEXT("tab:net")) && D.Value(TEXT("bind:viewer")) == TEXT("bo"));
	TestTrue(TEXT("A catalog is public and has nothing to edit. ") + D.Error(), D.Click(TEXT("policy:mission")) && D.Words(TEXT("work")).Contains(TEXT("Every player can inspect this catalog")) && D.Words(TEXT("work")).Contains(TEXT("16 of 16")) &&
		!D.Has(TEXT("bind:scope")) && !D.Has(TEXT("resetPolicy")) && D.IsDisabled(TEXT("allowed:title")) && D.IsDisabled(TEXT("policyExport")));
	TestTrue(TEXT("A table without a rule says so. ") + D.Error(), D.Click(TEXT("policy:audit_log")) && D.Words(TEXT("work")).Contains(TEXT("This table has no rule")) && D.Words(TEXT("details")).Contains(TEXT("No policy file yet")) && D.IsDisabled(TEXT("policyExport")));
	TestTrue(TEXT("From the explorer and from the menu of a table. ") + D.Error(), D.Click(TEXT("open:progress")) && D.Window().PolicyTable == TEXT("progress") && D.Click(TEXT("tab:data")) &&
		D.Click(TEXT("tableMenu:crew_state")) && D.Click(TEXT("rulesFor:crew_state")) && D.Window().Tab == TEXT("net") && D.Window().PolicyTable == TEXT("crew_state"));
	TestTrue(TEXT("From the list. ") + D.Error(), D.Pick(TEXT("bind:policyTable"), TEXT("pilot")) && D.Window().PolicyTable == TEXT("pilot"));
	// Search and folds change what is listed and nothing else.
	TestTrue(TEXT("Search. ") + D.Error(), D.Write(TEXT("#pathSearch"), TEXT("STATS")) && D.Has(Rank) && !D.Has(TEXT("net-grant:profile.preferences.color:string")) && D.Focused() == TEXT("#pathSearch"));
	TestTrue(TEXT("Fold. ") + D.Error(), D.Write(TEXT("#pathSearch"), TEXT("")) && D.Click(TEXT("net-fold:profile.stats:object")) && !D.Has(Rank) && D.Has(TEXT("net-grant:profile.preferences.color:string")) &&
		D.Click(TEXT("net-fold:profile.stats:object")) && D.Has(Rank));
	TestEqual(TEXT("Looking changes only the one rule"), D.Window().Project.Changes, 1);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLReplicationEditsTest, "UnrealExtendedSQL.Window.Replication.Edits", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLReplicationEditsTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ReplicationTests;
	const FProjectCopy Project;
	FDriver D(Project);
	const auto Changes = [&] { return D.Window().Project.Changes; };
	const auto Text = [&](const TCHAR* Table) { return VisibilityOf(D.Window())->Text(Table); };
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:net")) && D.Pick(TEXT("bind:viewer"), TEXT("mina")))) return false;
	const FString Before = Project.Read(PilotRule);

	// Open the rank to everyone. It arrives as soon as the rows do.
	TestTrue(TEXT("Rank for everyone. ") + D.Error(), D.Pick(Rank, TEXT("everyone")) && Changes() == 1);
	TestTrue(TEXT("Rows for everyone. ") + D.Error(), D.Pick(TEXT("bind:scope"), TEXT("Everyone")) && D.Words(TEXT("work")).Contains(TEXT("3 of 3 records visible to Mina")) &&
		D.Words(TEXT("work")).Contains(TEXT("{\"id\":\"ada\",\"display_name\":\"Ada\",\"crew_id\":\"orion\",\"profile\":{\"stats\":{\"rank\":\"scout\"}}}")) && D.Words(TEXT("work")).Contains(TEXT("3 / 3 rows")));
	// Limit the group to the crew: Mina keeps only her own.
	TestTrue(TEXT("Limit the group. ") + D.Error(), D.Pick(TEXT("net-parent:profile.stats:object"), TEXT("crew")) && D.Words(TEXT("work")).Contains(TEXT("{\"id\":\"ada\",\"display_name\":\"Ada\",\"crew_id\":\"orion\"}")) &&
		D.Words(TEXT("work")).Contains(TEXT("1 / 3 rows")));
	TestTrue(TEXT("Take a column away. ") + D.Error(), D.Click(TEXT("allowed:display_name")) && !D.Words(TEXT("work")).Contains(TEXT("display_name\":")) && D.Value(TEXT("net-column:display_name")) == TEXT("server_only"));
	TestTrue(TEXT("Pause a JSON column and keep its fields. ") + D.Error(), D.Click(TEXT("net-enable:loadout")) && D.IsDisabled(TEXT("net-grant:loadout.tools[].id:string")) && D.Value(TEXT("net-grant:loadout.tools[].id:string")) == TEXT("crew") && Text(TEXT("pilot")).Contains(TEXT("\"loadout\": \"server_only\"")));
	TestTrue(TEXT("The version is a warning until it is raised. ") + D.Error(), D.Words(TEXT("details")).Contains(TEXT("changed since version 1")) && D.Type(TEXT("net-version"), TEXT("2")) && Text(TEXT("pilot")).Contains(TEXT("\"version\": 2")) && !D.Words(TEXT("details")).Contains(TEXT("changed since version")));

	// A rule for a table without one. The only column that points at the players becomes the owner.
	TestTrue(TEXT("New rule. ") + D.Error(), D.Click(TEXT("policy:audit_log")) && D.Pick(TEXT("bind:scope"), TEXT("owner")) && D.Value(TEXT("net-map:owner")) == TEXT("pilot_id") && Changes() == 2 &&
		D.Words(TEXT("work")).Contains(TEXT("{\"event_id\":3}")) && D.Click(TEXT("allowed:action")) && D.Words(TEXT("work")).Contains(TEXT("{\"event_id\":3,\"action\":\"mission_complete\"}")));
	TestTrue(TEXT("Undo both. ") + D.Error(), D.Click(TEXT("undo")) && D.Click(TEXT("undo")) && Text(TEXT("audit_log")).IsEmpty() && D.Words(TEXT("work")).Contains(TEXT("This table has no rule")) && D.Value(TEXT("bind:scope")) == TEXT("server_only"));
	TestTrue(TEXT("Redo both. ") + D.Error(), D.Click(TEXT("redo")) && D.Click(TEXT("redo")) && D.Words(TEXT("work")).Contains(TEXT("\"action\"")) && Changes() == 2);

	// What the preview shows is what a guest gets from the published files.
	const auto Rules = VisibilityOf(D.Window());
	TMap<FString, TArray<FString>> Shown;
	TArray<FPerson> People = Rules->People();
	People.Add(Rules->Person(FString()));
	TArray<FString> Tables;
	Rules->All().GetKeys(Tables);
	for (const FPerson& Person : People) for (const FString& Table : Tables) Shown.Add(Person.Id + TEXT("|") + Table, LinesOf(Rules->See(Table, Person)));
	const FString Draft = Text(TEXT("pilot")), New = Text(TEXT("audit_log"));
	TestTrue(TEXT("The published file is untouched so far"), Project.Read(PilotRule) == Before);
	FString Error;
	if (!TestTrue(TEXT("Publish. ") + Error, D.Window().Call(TEXT("sync"), nullptr, &Error).IsValid())) return false;
	TestTrue(TEXT("The files hold the draft"), Project.Read(PilotRule).Equals(Draft, ESearchCase::CaseSensitive) && Project.Read(TEXT("policies/audit_log.policy.json")).Equals(New, ESearchCase::CaseSensitive));
	const FString File = Project.Root / TEXT("proof.db");
	const auto Data = D.Window().Call(TEXT("policy_data"), Json({{TEXT("path"), File}}), &Error);
	if (!TestTrue(TEXT("The world's schema. ") + Error, Data.IsValid())) return false;
	FMatch Match(Project, *Rules, Str(*Data, TEXT("schema")), {TEXT("crew_state"), TEXT("pilot"), TEXT("progress"), TEXT("audit_log")});
	if (!TestTrue(TEXT("The game opens the published project. ") + Match.Error, Match.Host.IsValid())) return false;
	int32 Rows = 0;
	for (const FPerson& Person : People)
	{
		const auto Got = Match.Guest(*Rules, Person);
		if (!TestTrue(TEXT("A guest joins. ") + Match.Error, Match.Error.IsEmpty())) return false;
		for (const FString& Table : Tables)
		{
			const auto& Preview = Shown.FindChecked(Person.Id + TEXT("|") + Table);
			const auto Received = Got.FindRef(Table);
			bool bEqual = Preview.Num() == Received.Num();
			for (int32 I = 0; bEqual && I < Preview.Num(); ++I) bEqual = Preview[I].Equals(Received[I], ESearchCase::CaseSensitive);
			TestTrue(FString::Printf(TEXT("%s of %s arrives as shown: %s"), *Table, *Person.Name, *FString::Join(Received, TEXT(" "))), bEqual);
			Rows += Received.Num();
		}
	}
	TestTrue(TEXT("The comparison had rows"), Rows > 10);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLReplicationRefusedTest, "UnrealExtendedSQL.Window.Replication.Refused", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLReplicationRefusedTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ReplicationTests;
	const FProjectCopy Project;
	FDriver D(Project);
	const auto Clean = [&] { return D.Window().Project.Changes == 0; };
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:net")))) return false;
	TestTrue(TEXT("A column without an index: the reason stands beside the field, nothing is saved and nothing is shown. ") + D.Error(), D.Pick(TEXT("net-map:owner"), TEXT("display_name")) && Clean() &&
		D.Value(TEXT("net-map:owner")) == TEXT("display_name") && D.Words(TEXT("details")).Contains(TEXT("Give pilot.display_name an index")) && D.Words(TEXT("work")).Contains(TEXT("0 of 3 records")) &&
		D.Words(TEXT("work")).Contains(TEXT("Not saved")) && D.IsDisabled(TEXT("policyExport")));
	TestTrue(TEXT("Leaving asks. ") + D.Error(), D.Click(TEXT("tab:data")) && D.Has(TEXT("ruleDiscard")) && D.Click(TEXT("dismiss")) && D.Window().Tab == TEXT("net") && D.Value(TEXT("net-map:owner")) == TEXT("display_name"));
	TestTrue(TEXT("So does another table. ") + D.Error(), D.Click(TEXT("policy:progress")) && D.Has(TEXT("ruleDiscard")) && D.Click(TEXT("dismiss")) && D.Window().PolicyTable == TEXT("pilot") &&
		D.Pick(TEXT("bind:policyTable"), TEXT("progress")) && D.Has(TEXT("ruleDiscard")) && D.Click(TEXT("dismiss")) && D.Value(TEXT("bind:policyTable")) == TEXT("pilot"));
	TestTrue(TEXT("Save says what is missing. ") + D.Error(), D.Key(TEXT("Ctrl+S")) && D.Window().Message().Contains(TEXT("index")) && Clean());
	TestTrue(TEXT("The other half makes it whole, in one step. ") + D.Error(), D.Pick(TEXT("net-map:owner"), TEXT("crew_id")) && D.Window().Project.Changes == 1 && !D.Words(TEXT("work")).Contains(TEXT("Not saved")) && D.Click(TEXT("undo")) && Clean());
	TestTrue(TEXT("Discard and go on. ") + D.Error(), D.Pick(TEXT("net-map:owner"), TEXT("display_name")) && D.Click(TEXT("tab:data")) && D.Click(TEXT("ruleDiscard")) && D.Window().Tab == TEXT("data") && D.Click(TEXT("tab:net")) && D.Value(TEXT("net-map:owner")) == TEXT("id"));
	for (const TCHAR* Version : {TEXT("0"), TEXT("-3"), TEXT("1.5"), TEXT("1e3"), TEXT(""), TEXT("99999999999")})
		TestTrue(FString(TEXT("Version ")) + Version + TEXT(". ") + D.Error(), D.Type(TEXT("net-version"), Version) && D.Words(TEXT("details")).Contains(TEXT("Enter a whole number from 1.")) && Clean());
	TestTrue(TEXT("Restore. ") + D.Error(), D.Click(TEXT("resetPolicy")) && D.Value(TEXT("net-version")) == TEXT("1") && D.IsDisabled(TEXT("resetPolicy")) && Clean());
	TestTrue(TEXT("Without an owner the owner's fields have nobody. ") + D.Error(), D.Pick(TEXT("bind:scope"), TEXT("everyone")) && D.Pick(TEXT("net-map:owner"), FString()) && D.Value(TEXT("net-map:owner")) == TEXT("id"));

	// Following another table, a circle, and a parent that others follow.
	TestTrue(TEXT("Follow the pilot. ") + D.Error(), D.Click(TEXT("policy:progress")) && D.Pick(TEXT("bind:scope"), TEXT("same_as")) && D.Words(TEXT("details")).Contains(TEXT("Choose the table to follow.")) && D.Pick(TEXT("bind:follow"), TEXT("pilot")) &&
		D.Value(TEXT("bind:followBy")) == TEXT("pilot_id") && VisibilityOf(D.Window())->Text(TEXT("progress")).Contains(TEXT("\"same_as\"")) && D.Words(TEXT("work")).Contains(TEXT("6 of 6 records")));
	TestTrue(TEXT("A parent with followers cannot fall silent. ") + D.Error(), D.Click(TEXT("policy:pilot")) && D.Pick(TEXT("bind:scope"), TEXT("server_only")) && D.Words(TEXT("work")).Contains(TEXT("progress: pilot sends nothing to guests.")) && D.Click(TEXT("tab:data")) && D.Click(TEXT("ruleDiscard")));

	// The project's own C++ rules.
	TestTrue(TEXT("No C++ rule. ") + D.Error(), D.Click(TEXT("tab:net")) && D.Click(TEXT("policy:crew_state")) && D.Pick(TEXT("bind:scope"), TEXT("custom")) && D.Words(TEXT("details")).Contains(TEXT("Name the C++ rule that decides.")) && D.Click(TEXT("resetPolicy")));
	FESQLAudienceRule Rich{TEXT("Rich"), 2, {TEXT("wins")}, [](const FESQLViewer&, TConstArrayView<FESQLValue> Inputs) { return Inputs[0].IntegerValue > 5; }};
	const FGuid Token = FESQLAudiences::Register(Rich);
	TestTrue(TEXT("One registration per version"), Token.IsValid() && !FESQLAudiences::Register(Rich).IsValid());
	TestTrue(TEXT("A registered rule decides in the preview. ") + D.Error(), D.Pick(TEXT("bind:scope"), TEXT("custom")) && D.Pick(TEXT("bind:rule"), TEXT("Rich|2|wins")) && D.Words(TEXT("work")).Contains(TEXT("1 of 2 records")) && D.Words(TEXT("work")).Contains(TEXT("{\"crew_id\":\"orion\",\"wins\":6,\"level\":2}")));
	FESQLAudiences::Unregister(Token);
	TestTrue(TEXT("Without it the editor cannot tell, and says so. ") + D.Error(), D.Click(TEXT("policy:pilot")) && D.Click(TEXT("policy:crew_state")) && D.Words(TEXT("work")).Contains(TEXT("not registered in the editor")) && D.Value(TEXT("bind:rule")) == TEXT("Rich|2|wins"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLReplicationTextTest, "UnrealExtendedSQL.Window.Replication.Text", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLReplicationTextTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ReplicationTests;
	const FProjectCopy Project;
	FProjectCopy Target;
	FOptions Options = FDriver::Quiet(Project.Bench());
	Options.Outside.SaveFile = [&](const FString&, const FString&, const FString& Name, const FString&, FString& Path) { Path = Target.Root / Name; return true; };
	FDriver D(Options);
	const auto Write = [&](const FString& Text) { return D.Click(TEXT("policyText")) && D.Type(TEXT("#policyText"), Text) && D.Click(TEXT("policyTextSave")); };
	const FString Before = Project.Read(PilotRule);
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:net")) && D.Click(TEXT("policyText")) && D.Value(TEXT("#policyText")) == Before && D.Click(TEXT("dismiss")))) return false;
	TestTrue(TEXT("Broken JSON. ") + D.Error(), Write(TEXT("{ \"table\": ")) && D.Words(TEXT("modal")).Contains(TEXT("not valid JSON")) && D.Click(TEXT("dismiss")));
	TestTrue(TEXT("Another table. ") + D.Error(), Write(Before.Replace(TEXT("\"pilot\""), TEXT("\"progress\""))) && D.Words(TEXT("modal")).Contains(TEXT("its own table")) && D.Click(TEXT("dismiss")));
	TestTrue(TEXT("The place of a mistake. ") + D.Error(), Write(Before.Replace(TEXT("\"type\": \"number\""), TEXT("\"type\": \"int\""))) && D.Words(TEXT("modal")).Contains(TEXT("fields[0]: A field is a string")) && D.Click(TEXT("dismiss")));
	// Any key, a limit on the items of an array, and a field that no row has.
	const FString Rare = Before.Replace(TEXT("\"branch_limits\": []"), TEXT("\"branch_limits\": [{\"column\":\"loadout\",\"path\":[\"tools\",null],\"type\":\"object\",\"audience\":\"owner\"}]"))
		.Replace(TEXT("\"fields\": ["), TEXT("\"fields\": [{\"column\":\"profile\",\"path\":[\"slots\",{\"any\":\"key\"},\"id\"],\"type\":\"string\",\"audience\":\"crew\"},"));
	TestTrue(TEXT("Rare rules are saved as typed. ") + D.Error(), Write(Rare) && !D.Window().HasModal() && VisibilityOf(D.Window())->Text(TEXT("pilot")).Equals(Rare, ESearchCase::CaseSensitive));
	TestTrue(TEXT("They have controls. ") + D.Error(), D.Value(TEXT("net-grant:profile.slots.*.id:string")) == TEXT("crew") && D.Value(TEXT("net-parent:loadout.tools[]:object")) == TEXT("owner"));
	TestTrue(TEXT("Another edit keeps them. ") + D.Error(), D.Pick(TEXT("net-parent:loadout.tools[]:object"), TEXT("crew")) && VisibilityOf(D.Window())->Text(TEXT("pilot")).Contains(TEXT("\"any\": \"key\"")));
	FString Exported;
	TestTrue(TEXT("Export the draft's rule. ") + D.Error(), D.Click(TEXT("policyExport")) && FFileHelper::LoadFileToString(Exported, *(Target.Root / TEXT("pilot.policy.json"))) && Exported.Equals(VisibilityOf(D.Window())->Text(TEXT("pilot")), ESearchCase::CaseSensitive));
	TestTrue(TEXT("An empty text removes the rule. ") + D.Error(), Write(FString()) && VisibilityOf(D.Window())->Text(TEXT("pilot")).IsEmpty() && D.Words(TEXT("work")).Contains(TEXT("This table has no rule")));
	TestTrue(TEXT("Restore the published one. ") + D.Error(), D.Click(TEXT("resetPolicy")) && VisibilityOf(D.Window())->Text(TEXT("pilot")).Equals(Before, ESearchCase::CaseSensitive) && D.Window().Project.Changes == 0);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLReplicationViewersTest, "UnrealExtendedSQL.Window.Replication.Viewers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLReplicationViewersTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ReplicationTests;
	const FProjectCopy Project;
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:net")) && D.Click(TEXT("viewerSetup")))) return false;
	TestTrue(TEXT("The rules lead to the players"), D.Value(TEXT("bind:viewerTable")) == TEXT("pilot") && D.Value(TEXT("bind:viewerId")) == TEXT("id") && D.Value(TEXT("bind:viewerName")) == TEXT("display_name") && D.Value(TEXT("bind:viewerGroup:crew")) == TEXT("crew_id"));
	TestTrue(TEXT("Another table. ") + D.Error(), D.Pick(TEXT("bind:viewerTable"), TEXT("crew_state")) && D.Value(TEXT("bind:viewerId")) == TEXT("crew_id") && D.Pick(TEXT("bind:viewerGroup:crew"), TEXT("crew_id")) && D.Click(TEXT("viewerSave")) &&
		D.Value(TEXT("bind:viewer")) == TEXT("orion") && D.Words(TEXT("work")).Contains(TEXT("0 of 3 records visible to orion")));
	TestTrue(TEXT("It belongs to the project's editor settings and not to a rule"), D.Window().Project.Changes == 0 && D.Window().Recall(TEXT("viewers expedition")).Contains(TEXT("crew_state")));
	TestTrue(TEXT("A new group. ") + D.Error(), D.Click(TEXT("viewerSetup")) && D.Pick(TEXT("bind:viewerTable"), TEXT("pilot")) && D.Click(TEXT("viewerGroup")) && D.Words(TEXT("modal")).Contains(TEXT("Enter the name of a new group")) &&
		D.Type(TEXT("#viewerGroupName"), TEXT("squad")) && D.Click(TEXT("viewerGroup")) && D.Pick(TEXT("bind:viewerGroup:squad"), TEXT("display_name")) && D.Click(TEXT("viewerSave")) && D.Has(TEXT("net-map:squad")));
	TestTrue(TEXT("Rules can use it. ") + D.Error(), D.Pick(TEXT("net-map:squad"), TEXT("crew_id")) && D.Pick(TEXT("net-column:display_name"), TEXT("squad")) && VisibilityOf(D.Window())->Text(TEXT("pilot")).Contains(TEXT("\"display_name\": \"squad\"")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLReplicationLargeTest, "UnrealExtendedSQL.Window.Replication.Large", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLReplicationLargeTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ReplicationTests;
	const FProjectCopy Project;
	constexpr int32 Many = 100000;
	FString Rows;
	Rows.Reserve(Many * 190);
	for (int32 I = 0; I < Many; ++I)
		Rows += FString::Printf(TEXT("INSERT INTO \"pilot\" (\"id\",\"display_name\",\"crew_id\",\"profile\",\"loadout\") VALUES ('p%06d','Pilot %d','%s','{\"stats\":{\"missions\":%d,\"rank\":\"scout\"}}','{\"tools\":[{\"id\":\"radio\",\"level\":1}]}');\n"), I, I, I % 2 ? TEXT("orion") : TEXT("zenith"), I % 90);
	for (const TCHAR* Table : {TEXT("progress"), TEXT("audit_log")}) IFileManager::Get().Delete(*(Project.Source / TEXT("seeds") / Table + TEXT(".rows.sql")));
	if (!TestTrue(TEXT("Write the rows"), Project.Write(TEXT("seeds/pilot.rows.sql"), Rows))) return false;
	FDriver D(Project);
	const double Start = FPlatformTime::Seconds();
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:net")))) return false;
	const double Opened = FPlatformTime::Seconds();
	TestTrue(TEXT("The owner's one row of all. ") + D.Words(TEXT("work")).Left(700), D.Words(TEXT("work")).Contains(TEXT("1 of 100,000 records visible to Pilot 0")));
	TestTrue(TEXT("Everyone. ") + D.Error() + D.Words(TEXT("work")).Right(500), D.Pick(TEXT("bind:scope"), TEXT("everyone")) && D.Words(TEXT("work")).Contains(TEXT("100,000 of 100,000 records")) && D.Words(TEXT("work")).Contains(TEXT("The first 200 are shown.")));
	const double Edited = FPlatformTime::Seconds();
	TestTrue(TEXT("Another look needs no new rows. ") + D.Error(), D.Click(TEXT("net-format:Table")) && D.Click(TEXT("net-format:JSON")));
	const double Twice = FPlatformTime::Seconds();
	const auto Rules = VisibilityOf(D.Window());
	FRule Rule;
	FString Reason;
	FRule::Read(Rules->Text(TEXT("pilot")), Rule, Reason);
	const FSeen Seen = Rules->See(TEXT("pilot"), Rules->Person(FString()));
	const double Projected = FPlatformTime::Seconds();
	TestTrue(TEXT("The parts keep the order of the rows"), Seen.Rows.Num() == Many && Seen.Rows[77777].Key.Parts[0] == FESQLValue::Text(TEXT("p077777")));
	const auto Counts = CountFields(Seen, Rule);
	AddInfo(FString::Printf(TEXT("project %.2f s, count the fields %.2f s"), Projected - Twice, FPlatformTime::Seconds() - Projected));
	AddInfo(FString::Printf(TEXT("100,000 rows: open %.2f s, change the audience %.2f s, change the format twice %.2f s"), Opened - Start, Edited - Opened, Twice - Edited));
	return !HasAnyErrors();
}

#endif
