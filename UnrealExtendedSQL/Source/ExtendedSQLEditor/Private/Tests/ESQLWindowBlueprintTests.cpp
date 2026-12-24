// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLCook.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"

namespace ESQL::Window::BlueprintTests
{
namespace
{
	constexpr EAutomationTestFlags BlueprintFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	/** The stored contract of a query in the draft. */
	TSharedPtr<FJsonObject> Stored(FWindow& W, const FString& Path)
	{
		const auto Reply = W.Call(TEXT("file_read"), Json({{TEXT("paths"), TArray<FString>{Path}}}));
		TSharedPtr<FJsonObject> Result;
		if (Reply) FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Member(*Reply, TEXT("files"))->GetStringField(Path)), Result);
		return Result;
	}

	TSharedPtr<FJsonObject> Pin(const TSharedPtr<FJsonObject>& Contract, const TCHAR* List, const TCHAR* Id)
	{
		if (Contract)
			for (const auto& Item : Items(*Contract, List))
				if (Str(*Item->AsObject(), TEXT("id")) == Id) return Item->AsObject();
		return MakeShared<FJsonObject>();
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowBlueprintVisualTest, "UnrealExtendedSQL.Window.Blueprint.Visual", ESQL::Window::BlueprintTests::BlueprintFlags)

bool FESQLWindowBlueprintVisualTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::BlueprintTests;
	const FProjectCopy Project;
	FDriver D(Project);
	const TCHAR* Path = TEXT("queries/list_missions.contract.json");
	D.Window().Query = TEXT("list_missions");
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:bp")) && D.Has(TEXT("node:query")) && D.Has(TEXT("node:row")))) return false;
	TestTrue(TEXT("Facts of the contract"), D.Value(TEXT("bp:name")) == TEXT("List Missions") && D.Value(TEXT("bp:row")) == TEXT("FMissionListRow") && D.Value(TEXT("bp:version")) == TEXT("1") &&
		D.Value(TEXT("bp:budget")) == TEXT("interaction") && D.Value(TEXT("bp:maxRows")) == TEXT("200") && D.Value(TEXT("bp:type:title")) == TEXT("localized"));
	TestTrue(TEXT("Nothing to save"), D.IsDisabled(TEXT("saveQuery")));
	TestTrue(TEXT("An output of a LEFT JOIN is always nullable"), D.IsDisabled(TEXT("bp:nullable:stars")) && D.Value(TEXT("bp:nullable:stars")) == TEXT("true"));
	TestTrue(TEXT("The node shows its inputs. ") + D.Label(TEXT("node:query")), D.Label(TEXT("node:query")).Contains(TEXT("pilot · ada")) && D.Label(TEXT("node:query")).Contains(TEXT("minimum · 0")));

	// The drawing follows every letter, the draft only the button.
	TestTrue(TEXT("Rename. ") + D.Error(), D.Write(TEXT("bp:name"), TEXT("Mission board")) && D.Label(TEXT("node:query")).Contains(TEXT("Mission board · Async")));
	TestTrue(TEXT("Now it can be saved"), !D.IsDisabled(TEXT("saveQuery")) && !D.Window().Project.Changes);
	TestTrue(TEXT("Rename a pin"), D.Type(TEXT("bp:pin:credits"), TEXT("Reward")) && D.Label(TEXT("node:row")).Contains(TEXT("Reward")) && D.Label(TEXT("node:query")).Contains(TEXT("Reward [ ]")));
	TestTrue(TEXT("A tick makes the default"), D.Pick(TEXT("param:pilot"), TEXT("Bo")) && D.Click(TEXT("bp:default:pilot")));
	TestTrue(TEXT("Move and hide. ") + D.Error(), D.Click(TEXT("pinDown:mission_id")) && D.Click(TEXT("pinShow:stars")) && !D.Has(TEXT("bp:pin:stars")) && !D.Label(TEXT("node:row")).Contains(TEXT("Stars")));
	TestTrue(TEXT("Save. ") + D.Error(), D.Click(TEXT("saveQuery")) && D.IsDisabled(TEXT("saveQuery")) && D.Window().Project.Changes > 0);
	auto Contract = Stored(D.Window(), Path);
	TestTrue(TEXT("The contract holds it all"), Contract && Str(*Contract, TEXT("node")) == TEXT("Mission board") && Str(*Pin(Contract, TEXT("columns"), TEXT("out_03")), TEXT("member")) == TEXT("Reward") &&
		Str(*Pin(Contract, TEXT("parameters"), TEXT("in_01")), TEXT("default")) == TEXT("bo") && Items(*Contract, TEXT("columns")).Num() == 3 &&
		Str(*Items(*Contract, TEXT("columns"))[0]->AsObject(), TEXT("id")) == TEXT("out_02"));
	TestTrue(TEXT("Unhide. ") + D.Error(), D.Click(TEXT("pinShow:stars")) && D.Has(TEXT("bp:pin:stars")));
	TestTrue(TEXT("Undo of the whole step"), D.Click(TEXT("undo")));
	Contract = Stored(D.Window(), Path);
	TestTrue(TEXT("Undone in the draft"), Contract && Str(*Contract, TEXT("node")) == TEXT("List Missions"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowBlueprintProblemsTest, "UnrealExtendedSQL.Window.Blueprint.Problems", ESQL::Window::BlueprintTests::BlueprintFlags)

bool FESQLWindowBlueprintProblemsTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::BlueprintTests;
	const FProjectCopy Project;
	FDriver D(Project);
	D.Window().Query = TEXT("list_missions");
	if (!D.Click(TEXT("tab:bp"))) return false;
	const auto Refused = [&](const TCHAR* Id, const TCHAR* Bad, const TCHAR* Reason)
	{
		const FString Before = D.Value(Id);
		TestTrue(FString::Printf(TEXT("%s = '%s': %s"), Id, Bad, *D.Error()), D.Type(Id, Bad));
		TestTrue(FString::Printf(TEXT("%s = '%s' says '%s', not '%s'"), Id, Bad, Reason, *D.Words(TEXT("work.foot"))), D.Words(TEXT("details")).Contains(Reason) && D.Words(TEXT("work.foot")).Contains(Reason));
		TestTrue(TEXT("Nothing can be done with it"), D.IsDisabled(TEXT("saveQuery")) && D.IsDisabled(TEXT("contract")) && D.IsDisabled(TEXT("contract:preview")));
		TestTrue(TEXT("Back"), D.Type(Id, Before) && !D.Words(TEXT("details")).Contains(Reason));
	};
	Refused(TEXT("bp:name"), TEXT(""), TEXT("Give the Blueprint node a display name."));
	Refused(TEXT("bp:row"), TEXT("Mission"), TEXT("Use an Unreal struct name such as FMissionListRow."));
	Refused(TEXT("bp:version"), TEXT(""), TEXT("Enter a positive whole number for the contract version."));
	Refused(TEXT("bp:maxRows"), TEXT("0"), TEXT("Enter a whole number of at least 1 as the row limit."));
	Refused(TEXT("bp:pin:credits"), TEXT("1st"), TEXT("Use a member name such as MissionTitle for credits."));
	Refused(TEXT("bp:pin:credits"), TEXT("title"), TEXT("Give each output a unique name. Pin names ignore case."));

	// The tool knows what other users of the query rely on.
	TestTrue(TEXT("Another type"), D.Pick(TEXT("bp:type:credits"), TEXT("Int32")));
	TestTrue(TEXT("Needs a new version. ") + D.Words(TEXT("work.foot")), D.Words(TEXT("details")).Contains(TEXT("Raise the version")) && D.IsDisabled(TEXT("saveQuery")));
	TestTrue(TEXT("Save draft refuses too"), D.Key(TEXT("Ctrl+S")) && !D.Window().Project.Changes && D.Window().Message().Contains(TEXT("Raise the version")));
	TestTrue(TEXT("The change waits while another tab is open"), D.Click(TEXT("tab:data")) && D.Click(TEXT("tab:bp")) && D.Value(TEXT("bp:type:credits")) == TEXT("int32"));
	TestTrue(TEXT("One button raises it, then Ctrl+S saves. ") + D.Error(), D.Click(TEXT("vqVersion")) && D.Value(TEXT("bp:version")) == TEXT("2") && !D.Has(TEXT("vqVersion")) && D.Key(TEXT("Ctrl+S")) && D.Window().Project.Changes > 0);
	TestTrue(TEXT("Only the last output cannot be hidden"), D.Click(TEXT("pinShow:mission_id")) && D.Click(TEXT("pinShow:title")) && D.Click(TEXT("pinShow:stars")) && D.Click(TEXT("pinShow:credits")) &&
		D.Window().Message().Contains(TEXT("at least one output")) && D.Has(TEXT("bp:pin:credits")));
	TestTrue(TEXT("Reset"), D.Click(TEXT("contract:reset")) && D.Value(TEXT("bp:name")) == TEXT("List Missions") && D.Value(TEXT("bp:row")) == TEXT("FListMissionsRow"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowBlueprintHandwrittenTest, "UnrealExtendedSQL.Window.Blueprint.Handwritten", ESQL::Window::BlueprintTests::BlueprintFlags)

bool FESQLWindowBlueprintHandwrittenTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::BlueprintTests;
	const FProjectCopy Project;
	FDriver D(Project);
	const FString Path = TEXT("queries/objective_list.contract.json");
	D.Window().Query = TEXT("objective_list");
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:bp")) && D.Has(TEXT("bp:pin:kind")))) return false;
	TestTrue(TEXT("The SQL decides order and presence"), D.IsDisabled(TEXT("pinUp:kind")) && D.IsDisabled(TEXT("pinDown:kind")) && D.IsDisabled(TEXT("pinShow:kind")));
	TestTrue(TEXT("The parameter offers the missions"), D.Value(TEXT("param:mission_id")) == TEXT("beacon") && D.Value(TEXT("bp:default:mission_id")) == TEXT("true"));
	TestTrue(TEXT("Edit. ") + D.Error(), D.Type(TEXT("bp:name"), TEXT("List objectives")) && D.Type(TEXT("bp:pin:kind"), TEXT("Kind")) && D.Pick(TEXT("bp:type:target"), TEXT("Text")) &&
		D.Pick(TEXT("bp:type:required_count"), TEXT("Int32")) && D.Click(TEXT("bp:default:mission_id")));
	const FString Exported = Project.Root / TEXT("exported.contract.json");
	D.Window().Outside.SaveFile = [&](const FString&, const FString&, const FString& Name, const FString&, FString& Out) { Out = Exported; return Name == TEXT("objective_list.contract.json"); };
	FString Text;
	TestTrue(TEXT("Export from the preview. ") + D.Error(), D.Click(TEXT("contract:preview")) && D.Words(TEXT("modal")).Contains(TEXT("Read-only preview")) && D.Click(TEXT("contract")) && D.Click(TEXT("dismiss")));
	TestTrue(TEXT("The exported file is the edited contract"), FFileHelper::LoadFileToString(Text, *Exported) && Text.Contains(TEXT("\"node\": \"List objectives\"")) && !Text.Contains(TEXT("\"default\"")));
	TestTrue(TEXT("Save. ") + D.Error(), D.Click(TEXT("saveQuery")) && D.IsDisabled(TEXT("saveQuery")) && D.Window().Project.Changes == 1);
	const auto Contract = Stored(D.Window(), Path);
	TestTrue(TEXT("Kinds"), Str(*Pin(Contract, TEXT("columns"), TEXT("out_04")), TEXT("pin")) == TEXT("localized") && Str(*Pin(Contract, TEXT("columns"), TEXT("out_04")), TEXT("type")) == TEXT("text?") &&
		Str(*Pin(Contract, TEXT("columns"), TEXT("out_05")), TEXT("type")) == TEXT("int32?") && !Pin(Contract, TEXT("parameters"), TEXT("in_01"))->HasField(TEXT("default")));

	// The game would refuse these rows, so the pins must not promise a text.
	const auto Number = [&D] { return D.Words(TEXT("details")).Contains(TEXT("Expected text for objective_index")); };
	TestTrue(TEXT("A pin that does not fit its values. ") + D.Error(), !Number() && D.Pick(TEXT("bp:type:objective_index"), TEXT("String")) && Number() && D.IsDisabled(TEXT("saveQuery")));
	TestTrue(TEXT("Another type fits. ") + D.Error(), D.Pick(TEXT("bp:type:objective_index"), TEXT("Int64")) && !Number() && D.Click(TEXT("contract:reset")));
	D.Window().Remember(TEXT("query text"), TEXT("SELECT id FROM region"), false);
	D.Window().Dispatch(TEXT("queryText:scratch"));
	D.Settle();
	TestTrue(TEXT("SQL without a contract. ") + D.Error(), D.Click(TEXT("tab:bp")) && D.Words(TEXT("work")).Contains(TEXT("Save this SQL as a query first.")) && !D.Has(TEXT("bpAdd")) && D.Click(TEXT("tab:query")));

	// The file is written for people, member by member in a fixed order.
	TestTrue(TEXT("Publish"), D.Window().Call(TEXT("sync")).IsValid());
	TestTrue(TEXT("Published text"), Project.Read(Path).Contains(TEXT("\"mode\": \"read\",\n  \"node\": \"List objectives\",\n  \"cardinality\"")) &&
		Project.Read(Path).Contains(TEXT("\"alias\": \"target\",\n      \"type\": \"text?\",\n      \"pin\": \"localized\"")));
	return !HasAnyErrors();
}

#endif
