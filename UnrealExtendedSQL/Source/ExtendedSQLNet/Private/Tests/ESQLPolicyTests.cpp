// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPolicy.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "ESQLReplica.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLPolicyTest, "UnrealExtendedSQL.Net.Policies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLPolicyTest::RunTest(const FString&)
{
	const FString Schema =
		TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY, crew TEXT NOT NULL, credits INTEGER CHECK(credits>=0),")
		TEXT("profile TEXT NOT NULL, note TEXT, tag TEXT UNIQUE, new_field TEXT DEFAULT 'hidden') STRICT;")
		TEXT("CREATE TABLE audit_log(id INTEGER PRIMARY KEY, secret TEXT) STRICT;");
	const FString Indexed = Schema + TEXT("CREATE INDEX by_crew ON pilot(crew);");
	const FString Json = TEXT(R"({
		"table":"pilot","version":1,"key":["id"],"columns":["id","credits","profile","tag","note"],
		"audience":{"kind":"everyone","owner_column":"id","group_columns":{"crew":"crew"}},
		"column_audiences":{"credits":"owner","profile":"everyone","tag":"everyone","note":"server_only"},
		"json_columns":["profile"],
		"fields":[
			{"column":"profile","path":["rank"],"type":"string","audience":"everyone"},
			{"column":"profile","path":["tools",null,"id"],"type":"string","audience":"crew"},
			{"column":"profile","path":["tools",null,"level"],"type":"number","audience":"owner"},
			{"column":"profile","path":["stats","hp"],"type":"number","audience":"everyone"},
			{"column":"profile","path":["perks",{"any":"key"},"active"],"type":"boolean","audience":"crew"}],
		"branch_limits":[{"column":"profile","path":["stats"],"type":"object","audience":"owner"}]
	})");
	FESQLPolicy Policy;
	const FESQLResult Setup = Policy.Compile(Indexed, {Json});
	if (!TestTrue(TEXT("Compile indexed input. ") + Setup.Message, Setup.IsSuccess())) return false;
	const FString& Guest = Policy.GuestSchema;
	TestTrue(TEXT("The compiled guest schema is unchanged"), Policy.HasGeneratedGuestSchema());
	FESQLPolicy Modified = Policy;
	Modified.GuestSchema[0] = TEXT('c');
	TestFalse(TEXT("A case-only DDL change needs the general path"), Modified.HasGeneratedGuestSchema());
	Modified.GuestSchema = Guest + TEXT("CREATE TRIGGER extra AFTER INSERT ON pilot BEGIN SELECT 1; END;");
	TestFalse(TEXT("Project triggers require the stored-row scan"), Modified.HasGeneratedGuestSchema());
	TestTrue(TEXT("Guest schema keeps ordinary indexes, strips hidden properties and server constraints"),
		Guest.Contains(TEXT("CREATE INDEX")) && Guest.Contains(TEXT("esql_shown")) &&
		!Guest.Contains(TEXT("note")) && !Guest.Contains(TEXT("audit_log")) && !Guest.Contains(TEXT("crew")) &&
		!Guest.Contains(TEXT("UNIQUE")) && !Guest.Contains(TEXT("CHECK")) && !Guest.Contains(TEXT("DEFAULT")) &&
		!Guest.Contains(TEXT("new_field")));
	const FString Query = TEXT(R"({"id":"pilot_card","mode":"read","version":1,"cardinality":"many",
		"columns":[{"id":"out_01","alias":"balance","type":"int64?"}],"parameters":[]})");
	TestTrue(TEXT("Guest contract prepares"), Policy.CheckQuery(TEXT("SELECT credits AS balance FROM pilot"), Query).IsSuccess());
	TestFalse(TEXT("Server column absent"), Policy.CheckQuery(TEXT("SELECT note AS balance FROM pilot"), Query).IsSuccess());

	FESQLTableImage Image;
	Image.Table = TEXT("pilot");
	Image.Columns = {TEXT("id"), TEXT("crew"), TEXT("credits"), TEXT("profile"), TEXT("note"), TEXT("tag"), TEXT("new_field")};
	const FString Data = TEXT(R"({"rank":"silver","new":"hidden","stats":{"hp":9007199254740993},
		"tools":[{"note":"hidden"},{"id":"hammer","level":4,"new_flag":true},{"id":"pen"}],
		"perks":{"forge":{"active":true,"secret":"hidden"},"other":{"secret":"hidden"}}})");
	Image.Rows.Add({FESQLValue::Text(TEXT("ada")), FESQLValue::Text(TEXT("orion")), FESQLValue::Integer(35),
		FESQLValue::Text(Data), FESQLValue::Text(TEXT("confidential")), FESQLValue::Null(), FESQLValue::Text(TEXT("secret"))});
	FESQLViewer Viewer;
	Viewer.Player = TEXT("ada");
	Viewer.Groups.Add(TEXT("crew"), TEXT("orion"));
	FESQLProjection Output;
	const auto Project = [&]()
	{
		const auto Status = Policy.Project({Image}, Viewer, Output);
		return TestTrue(TEXT("Single row. ") + Status.Message, Status.IsSuccess() && Output.Num() == 1 &&
			Output[0].Key.Parts.Num() == 1 && Output[0].Values.Num() == 4 && Output[0].IsShown(0));
	};
	if (!Project()) return false;
	const auto Profile = [&]() -> const FString& { return Output[0].Values[2].TextValue; };
	TestTrue(TEXT("Owner sees the authorized branch, nested map and tool levels only"),
		Output[0].Shown == 15 && Output[0].Values[1].IntegerValue == 35 &&
		Profile().Contains(TEXT("9007199254740993")) && Profile().Contains(TEXT("level")) &&
		!Profile().Contains(TEXT("hidden")) && !Profile().Contains(TEXT("new_flag")));
	Image.Rows.Add(TArray<FESQLValue>(Image.Rows[0]));
	Image.Rows[1][0] = FESQLValue::Text(TEXT("bo"));
	Image.Rows[1][1] = FESQLValue::Text(TEXT("ursa"));
	TestTrue(TEXT("Owner and crew grants expire before projecting the next row"),
		Policy.Project({Image}, Viewer, Output).IsSuccess() && Output.Num() == 2 &&
		Output[0].Shown == 15 && Output[1].Shown == 13 && Output[1].Values[1].Type == EESQLType::Null &&
		Output[1].Values[2].TextValue.Equals(TEXT(R"({"rank":"silver"})")));
	Image.Rows.Pop();
	Viewer.Player = TEXT("ADA");
	if (!Project()) return false;
	TestTrue(TEXT("Case-only identity difference does not grant ownership"),
		!Output[0].IsShown(1) && Output[0].Values[1].Type == EESQLType::Null &&
		Output[0].IsShown(3) && Output[0].Values[3].Type == EESQLType::Null);
	TestTrue(TEXT("Crew sees compact arrays and only approved map leaves, branch cap wins"),
		Profile().Equals(TEXT(R"({"perks":{"forge":{"active":true}},"rank":"silver","tools":[{"id":"hammer"},{"id":"pen"}]})")));
	Viewer.Groups.Add(TEXT("crew"), TEXT("Orion"));
	if (!Project()) return false;
	TestTrue(TEXT("Different group sees only public JSON"), Profile().Equals(TEXT(R"({"rank":"silver"})")));
	const auto Public = Output[0].Values;
	Image.Rows[0][3] = FESQLValue::Text(Data.Replace(TEXT("hammer"), TEXT("blade")));
	Image.Rows[0][2] = FESQLValue::Integer(100);
	if (!Project()) return false;
	TestTrue(TEXT("Changing invisible data leaves the whole projection unchanged"), Public == Output[0].Values);
	Image.Rows[0][2] = FESQLValue::Text(TEXT("100"));
	TestTrue(TEXT("Refuse storage drift"), !Policy.Project({Image}, Viewer, Output).IsSuccess() && Output.IsEmpty());
	Image.Rows[0][2] = FESQLValue::Null();
	Viewer.Player = TEXT("ada");
	if (!Project()) return false;
	TestTrue(TEXT("Visible SQL null"), Output[0].IsShown(1) && Output[0].Values[1].Type == EESQLType::Null);
	Viewer.Player.Reset();
	Viewer.Groups.Add(TEXT("crew"), TEXT("orion"));
	const FString Indirect = Json.Replace(TEXT("\"crew\":\"crew\""), TEXT("\"crew\":\"$owner\""));
	if (!TestTrue(TEXT("Indirect membership"), Policy.Compile(Schema, {Indirect}).IsSuccess())) return false;
	Viewer.OwnerGroups.FindOrAdd(FESQLKey(TArray<FESQLValue>{FESQLValue::Text(TEXT("ADA"))}))
		.Add(TEXT("crew"), TEXT("orion"));
	if (!Project()) return false;
	TestTrue(TEXT("Missing owner membership fails closed"), Profile().Equals(TEXT(R"({"rank":"silver"})")));
	Viewer.OwnerGroups.FindOrAdd(FESQLKey(TArray<FESQLValue>{FESQLValue::Text(TEXT("ada"))}))
		.Add(TEXT("crew"), TEXT("orion"));
	if (!Project()) return false;
	TestTrue(TEXT("Spectator gets authorized crew fields, never owner credits"),
		Profile().Contains(TEXT("blade")) && !Output[0].IsShown(1));
	if (!TestTrue(TEXT("Restore original policy"), Policy.Compile(Indexed, {Json}).IsSuccess())) return false;
	Image.Rows[0][3] = FESQLValue::Text(TEXT(R"({"rank":"visible","Rank":"private"})"));
	if (!Project()) return false;
	TestFalse(TEXT("Reject ambiguous JSON keys"), Output[0].IsShown(2));
	for (const TCHAR* Malformed : {TEXT("{\"rank\":\"visible\",}"), TEXT("{\"rank\":\"vis\tible\"}"), TEXT("{\"rank\":\"visible\",\"tools\":[1,]}"), TEXT("{\"rank\":\"vis\nible\"}"), TEXT("{\"rank\":\"visible\",\"on\":True}"), TEXT("{\"rank\":\"visible\",\"on\":}")})
	{
		Image.Rows[0][3] = FESQLValue::Text(Malformed);
		if (!Project()) return false;
		TestFalse(TEXT("Withhold malformed JSON"), Output[0].IsShown(2));
	}
	Image.Rows[0][3] = FESQLValue::Text(TEXT(" { \"rank\" : \"a,]\\\\\" , \"x\" : [ ] } "));
	if (!Project()) return false;
	TestTrue(TEXT("White space and brackets in a text are fine"), Output[0].IsShown(2) && Profile().Equals(TEXT(R"({"rank":"a,]\\"})")));
	Image.Rows[0][3] = FESQLValue::Text(TEXT(R"({"Rank":"private","rank2":3})"));
	if (!Project()) return false;
	TestFalse(TEXT("Path spelling is exact"), Output[0].IsShown(2));
	Image.Rows.Add(TArray<FESQLValue>(Image.Rows[0]));
	TestTrue(TEXT("Ambiguous keys fail without partial output"), !Policy.Project({Image}, Viewer, Output).IsSuccess() && Output.IsEmpty());

	const FString Id = Policy.Fingerprint;
	TestTrue(TEXT("Fingerprint covers rule version"), Policy.Compile(Indexed, {Json.Replace(TEXT(":1,"), TEXT(":2,"))}).IsSuccess() &&
		!Id.IsEmpty() && Id != Policy.Fingerprint);
	TestFalse(TEXT("Unindexed identity input"), Policy.Compile(Schema, {Json}).IsSuccess());
	TestTrue(TEXT("Failed compile invalidates old rules"), Policy.GuestSchema.IsEmpty() && Policy.Fingerprint.IsEmpty() &&
		!Policy.Project({Image}, Viewer, Output).IsSuccess());
	TestFalse(TEXT("Preview-only policy"), Policy.Compile(Indexed,
		{Json.Replace(TEXT("\"table\":"), TEXT("\"preview_only\":true,\"table\":"))}).IsSuccess());
	TestFalse(TEXT("Simulated recipient"), Policy.Compile(Indexed, {Json.Replace(TEXT("\"owner\""), TEXT("\"pilot:ada\""))}).IsSuccess());
	TestFalse(TEXT("Unknown field"), Policy.Compile(Indexed, {Json.Replace(TEXT("credits"), TEXT("bogus"))}).IsSuccess());
	TestFalse(TEXT("Wrong key"), Policy.Compile(Indexed, {Json.Replace(TEXT("[\"id\"]"), TEXT("[\"tag\"]"))}).IsSuccess());

	const FString MixedSchema = TEXT("CREATE TABLE sample(group_id INTEGER,code TEXT,price REAL,payload BLOB,")
		TEXT("PRIMARY KEY(group_id,code)) STRICT;");
	const FString MixedRule = TEXT(R"({"table":"sample","version":1,"key":["group_id","code"],
		"columns":["code","price","payload","group_id"],"audience":{"kind":"everyone"},
		"column_audiences":{"price":"everyone","payload":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]})");
	FESQLTableImage Mixed;
	Mixed.Table = TEXT("sample");
	Mixed.Columns = {TEXT("group_id"), TEXT("code"), TEXT("price"), TEXT("payload")};
	Mixed.Rows.Add({FESQLValue::Integer(MAX_int64), FESQLValue::Text(TEXT("aB")),
		FESQLValue::Real(-13.75), FESQLValue::Blob({0, 255, 7})});
	// Non-active members can be populated when an image was supplied by the caller.
	Mixed.Rows[0][0].TextValue = TEXT("private");
	Mixed.Rows[0][1].BlobValue.Add(42);
	if (!TestTrue(TEXT("Mixed storage and a composite key"),
		Policy.Compile(MixedSchema, {MixedRule}).IsSuccess() && Policy.Project({Mixed}, Viewer, Output).IsSuccess() &&
		Output.Num() == 1 && Output[0].Key.Parts.Num() == 2 && Output[0].Values.Num() == 4)) return false;
	Mixed.Rows.Reset();
	const auto& Projected = Output[0];
	TestTrue(TEXT("Projection owns only the active contents and keeps key order independent of column order"),
		Projected.Shown == 15 && Projected.Key.Parts[0] == FESQLValue::Integer(MAX_int64) &&
		Projected.Key.Parts[1] == FESQLValue::Text(TEXT("aB")) && Projected.Key.Parts[0].TextValue.IsEmpty() &&
		Projected.Values[0] == Projected.Key.Parts[1] && Projected.Values[0].BlobValue.IsEmpty() &&
		Projected.Values[1] == FESQLValue::Real(-13.75) && Projected.Values[2] == FESQLValue::Blob({0, 255, 7}) &&
		Projected.Values[3] == Projected.Key.Parts[0] && Projected.Values[3].TextValue.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLPolicyDependencyTest, "UnrealExtendedSQL.Net.DependentVisibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLPolicyDependencyTest::RunTest(const FString&)
{
	const FString Schema = TEXT("CREATE TABLE bag(id INTEGER PRIMARY KEY, owner TEXT, open INTEGER) STRICT;")
		TEXT("CREATE INDEX by_owner ON bag(owner); CREATE TABLE item(id TEXT PRIMARY KEY, bag_id INTEGER) STRICT;")
		TEXT("CREATE INDEX by_bag ON item(bag_id);");
	const FString Bag = TEXT(R"({"table":"bag","version":1,"key":["id"],"columns":["id"],"rows":"open = 1",
		"audience":{"kind":"owner","owner_column":"owner"},"column_audiences":{},"json_columns":[],"fields":[],"branch_limits":[]})");
	const FString Item = TEXT(R"({"table":"item","version":1,"key":["id"],"columns":["id"],
		"audience":{"kind":"same_as","table":"bag","column":"bag_id"},"column_audiences":{},"json_columns":[],"fields":[],"branch_limits":[]})");
	FESQLPolicy Policy;
	if (!TestTrue(TEXT("Compile in dependency order"), Policy.Compile(Schema, {Item, Bag}).IsSuccess())) return false;
	FESQLTableImage Bags, Items;
	Bags.Table = TEXT("bag");
	Bags.Columns = {TEXT("id"), TEXT("owner"), TEXT("open")};
	Bags.Rows.Add({FESQLValue::Integer(1), FESQLValue::Text(TEXT("ada")), FESQLValue::Integer(1)});
	Items.Table = TEXT("item");
	Items.Columns = {TEXT("id"), TEXT("bag_id")};
	Items.Rows.Add({FESQLValue::Text(TEXT("tool")), FESQLValue::Integer(1)});
	FESQLViewer Viewer;
	Viewer.Player = TEXT("ada");
	FESQLProjection Result;
	const auto Count = [&](int32 N)
	{
		return Policy.Project({Bags, Items}, Viewer, Result).IsSuccess() && Result.Num() == N;
	};
	if (!TestTrue(TEXT("Bag and item visible"), Count(2))) return false;
	{
		FESQLReplica Replica;
		if (!TestTrue(TEXT("Open two guest layouts"), Replica.Open(MakeShared<FESQLPolicy>(Policy)).IsSuccess())) return false;
		auto Second = Result[0];
		Second.Key.Parts[0] = Second.Values[0] = FESQLValue::Integer(2);
		Result.Add(MoveTemp(Second));
		TestTrue(TEXT("Interleaved rows use the original layout on return to a table"),
			Replica.Apply(Result) && Replica.Session()->FindRow(TEXT("bag"), Result.Last().Key) &&
			Replica.Session()->FindRow(TEXT("item"), Result[1].Key));
		const int64 Revision = Replica.Session()->GetRevision();
		Result.Swap(1, 2);
		Result[1].Table = TEXT("Bag");
		TestFalse(TEXT("A case change cannot reuse the last validated table"), Replica.Apply(Result));
		Result[1].Table = TEXT("bag");
		Result[1].Values[0] = FESQLValue::Text(TEXT("2"));
		TestFalse(TEXT("A later row in the same group still checks storage types"), Replica.Apply(Result));
		TestEqual(TEXT("Invalid groups preserve the prior revision"), Replica.Session()->GetRevision(), Revision);
		Replica.Reset();
	}
	Bags.Rows[0][1] = FESQLValue::Text(TEXT("bo"));
	TestTrue(TEXT("Owner change withdraws both"), Count(0));
	Viewer.Player = TEXT("bo");
	TestTrue(TEXT("New owner receives both"), Count(2));
	Bags.Rows[0][2] = FESQLValue::Integer(0);
	TestTrue(TEXT("Row condition removes dependents"), Count(0));
	TestFalse(TEXT("Cyclic inheritance"), Policy.Compile(Schema, {Item.Replace(TEXT("\"bag\""), TEXT("\"item\""))}).IsSuccess());

	const FString Registered = Bag.Replace(TEXT("\"kind\":\"owner\",\"owner_column\":\"owner\""),
		TEXT("\"kind\":\"custom\",\"rule\":{\"id\":\"MayOpen\",\"inputs\":[\"owner\"],\"version\":1}"));
	TestFalse(TEXT("Missing registration"), Policy.Compile(Schema, {Registered, Item}).IsSuccess());
	FESQLAudienceRule Rule;
	Rule.Id = TEXT("MayOpen");
	Rule.Version = 1;
	Rule.Inputs.Add(TEXT("owner"));
	Rule.Allows = [](const FESQLViewer& V, TConstArrayView<FESQLValue> Inputs)
	{
		return Inputs.Num() == 1 && Inputs[0].TextValue.Equals(V.Player);
	};
	Bags.Rows[0][2] = FESQLValue::Integer(1);
	TestTrue(TEXT("Registered rule sees selected inputs"), Policy.Compile(Schema, {Registered, Item}, {Rule}).IsSuccess() && Count(2));

	// Public keys and owner fields can use fixed masks even when source ordinals
	// differ from guest ordinals. The child still needs the parent's visible set.
	const FString Simple = TEXT(R"({"table":"bag","version":1,"key":["id"],"columns":["open","id"],
		"audience":{"kind":"everyone","owner_column":"owner"},"column_audiences":{"open":"owner"},
		"json_columns":[],"fields":[],"branch_limits":[]})");
	if (!TestTrue(TEXT("Compile fixed visibility masks"), Policy.Compile(Schema, {Simple, Item}).IsSuccess())) return false;
	TestTrue(TEXT("Compiled source order is independent of guest field order"),
		Count(2) && Result[0].Shown == 3 && Result[0].Values[0] == FESQLValue::Integer(1) &&
		Result[0].Values[1] == Result[0].Key.Parts[0]);
	Bags.Columns[1] = TEXT("Owner");
	TestTrue(TEXT("Case changes cannot bypass validation of the private source column"),
		!Policy.Project({Bags, Items}, Viewer, Result).IsSuccess() && Result.IsEmpty());
	Bags.Columns[1] = TEXT("owner");
	Swap(Bags.Columns[0], Bags.Columns[1]);
	Swap(Bags.Rows[0][0], Bags.Rows[0][1]);
	Bags.Rows[0][2] = FESQLValue::Null();
	if (!TestTrue(TEXT("Owner sees an explicit null before the key in the guest layout"),
		Count(2) && Result[0].Shown == 3 && Result[0].Values[0].Type == EESQLType::Null &&
		Result[0].Values[1] == FESQLValue::Integer(1))) return false;

	FESQLResidentCut Cut;
	Cut.Images = {Bags, Items};
	Cut.Images[0].Rows.Reset();
	const FESQLKey BagKey({FESQLValue::Integer(1)});
	const int32 Slot = ESQL::FReplicaRows::BucketFor(BagKey);
	auto Bucket = MakeShared<ESQL::FReplicaRows::FBucket>();
	Bucket->Add(BagKey, Bags.Rows[0]);
	auto Pinned = MakeShared<ESQL::FReplicaRows>();
	Pinned->Count = 1;
	Pinned->Buckets[Slot] = Bucket;
	Cut.Pinned.Add(Bags.Table, Pinned);
	Viewer.Player = TEXT("BO");
	TestTrue(TEXT("Case mismatch hides the nullable owner field but preserves parent and child"),
		Policy.ProjectPinned(Cut, Viewer, Result).IsSuccess() && Result.Num() == 2 && Result[0].Shown == 2);
	Swap(Cut.Images[0].Columns[0], Cut.Images[0].Columns[1]);
	auto& PinnedRow = Bucket->FindChecked(BagKey);
	Swap(PinnedRow[0], PinnedRow[1]);
	PinnedRow[2] = FESQLValue::Integer(7);
	TestTrue(TEXT("Returning to the compiled order keeps hidden pinned values null"),
		Policy.ProjectPinned(Cut, Viewer, Result).IsSuccess() && Result.Num() == 2 && Result[0].Shown == 2 &&
		Result[0].Values[0].Type == EESQLType::Null && Result[0].Values[1] == BagKey.Parts[0]);
	Viewer.Player = TEXT("bo");
	TestTrue(TEXT("The compiled order reuses no viewer decisions"),
		Policy.ProjectPinned(Cut, Viewer, Result).IsSuccess() && Result.Num() == 2 && Result[0].Shown == 3 &&
		Result[0].Values[0] == FESQLValue::Integer(7));
	PinnedRow[0] = FESQLValue::Integer(2);
	TestTrue(TEXT("Mismatched pinned key fails without partial output"),
		!Policy.ProjectPinned(Cut, Viewer, Result).IsSuccess() && Result.IsEmpty());
	PinnedRow[0] = BagKey.Parts[0];
	Pinned->Buckets[(Slot + 1) % ESQL::FReplicaRows::BucketCount] = Bucket;
	Pinned->Count = 2;
	TestTrue(TEXT("Duplicate pinned identity fails without partial output"),
		!Policy.ProjectPinned(Cut, Viewer, Result).IsSuccess() && Result.IsEmpty());
	Viewer.Player.Reset();
	if (!TestTrue(TEXT("Compile owner-only mask"),
		Policy.Compile(Schema, {Simple.Replace(TEXT("everyone"), TEXT("owner")), Item}).IsSuccess())) return false;
	Bags.Rows[0][0] = FESQLValue::Text(TEXT(""));
	TestTrue(TEXT("An empty identity never admits an owner or dependent"), Count(0));
	Bags.Rows[0][0] = FESQLValue::Integer(1);
	TestTrue(TEXT("Private columns are validated even on withheld rows"),
		!Policy.Project({Bags, Items}, Viewer, Result).IsSuccess() && Result.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLParentAudienceTest, "UnrealExtendedSQL.Stress.ParentAudience",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLParentAudienceTest::RunTest(const FString&)
{
	const FString Schema = TEXT("CREATE TABLE bag(id TEXT PRIMARY KEY, owner TEXT) STRICT;")
		TEXT("CREATE INDEX by_owner ON bag(owner); CREATE TABLE item(id TEXT PRIMARY KEY, bag_id TEXT, viewer TEXT, data TEXT) STRICT;")
		TEXT("CREATE INDEX by_bag ON item(bag_id);");
	const FString Bag = TEXT(R"({"table":"bag","version":1,"key":["id"],"columns":["id"],
		"audience":{"kind":"owner","owner_column":"owner"},"column_audiences":{},"json_columns":[],"fields":[],"branch_limits":[]})");
	const FString Item = TEXT(R"({"table":"item","version":2,"key":["id"],"columns":["id","viewer","data"],
		"audience":{"kind":"same_as","table":"bag","column":"bag_id","rule":{"id":"assigned","version":2,"inputs":["viewer","id"]}},
		"column_audiences":{"viewer":"server_only","data":"everyone"},"json_columns":["data"],"fields":[
			{"column":"data","path":["title"],"type":"string","audience":"everyone"},
			{"column":"data","path":["note"],"type":"string","audience":"server_only"}],"branch_limits":[]})");
	int32 Calls = 0;
	FESQLAudienceRule Assigned;
	Assigned.Id = TEXT("assigned");
	Assigned.Version = 2;
	Assigned.Inputs = {TEXT("viewer"), TEXT("id")};
	Assigned.Allows = [&Calls](const FESQLViewer& Who, TConstArrayView<FESQLValue> Values)
	{
		++Calls;
		return Values.Num() == 2 && Values[0] == FESQLValue::Text(Who.Player) && Values[1] == FESQLValue::Text(TEXT("tool"));
	};
	FESQLPolicy Policy;
	const auto Setup = Policy.Compile(Schema, {Item, Bag}, {Assigned});
	if (!TestTrue(TEXT("Compile parent and predicate. ") + Setup.Message, Setup.IsSuccess())) return false;
	TestTrue(TEXT("Private inputs stay off the guest"), !Policy.GuestSchema.Contains(TEXT("viewer")) &&
		!Policy.GuestSchema.Contains(TEXT("bag_id")) && Policy.Columns.FindChecked(TEXT("item")).Num() == 2);
	FESQLTableImage Bags, Items;
	Bags.Table = TEXT("bag");
	Bags.Columns = {TEXT("id"), TEXT("owner")};
	Bags.Rows.Add({FESQLValue::Text(TEXT("pack")), FESQLValue::Text(TEXT("ada"))});
	Items.Table = TEXT("item");
	Items.Columns = {TEXT("id"), TEXT("bag_id"), TEXT("viewer"), TEXT("data")};
	Items.Rows.Add({FESQLValue::Text(TEXT("tool")), FESQLValue::Text(TEXT("pack")), FESQLValue::Text(TEXT("ada")),
		FESQLValue::Text(TEXT(R"({"title":"hammer","note":"private"})"))});
	FESQLViewer Viewer;
	Viewer.Player = TEXT("ada");
	FESQLProjection Result;
	const auto Project = [&](int32 Rows, int32 Predicates)
	{
		Calls = 0;
		return Policy.Project({Bags, Items}, Viewer, Result).IsSuccess() && Result.Num() == Rows && Calls == Predicates;
	};
	TestTrue(TEXT("Both grants expose only the approved fields"), Project(2, 1) && Result[1].Shown == 3 &&
		Result[1].Values[1] == FESQLValue::Text(TEXT(R"({"title":"hammer"})")));
	Items.Rows[0][2] = FESQLValue::Text(TEXT("bo"));
	TestTrue(TEXT("A visible parent cannot override a denied predicate"), Project(1, 1));
	Viewer.Player = TEXT("bo");
	TestTrue(TEXT("A hidden parent short circuits the predicate"), Project(0, 0));
	Bags.Rows[0][1] = FESQLValue::Text(TEXT("bo"));
	TestTrue(TEXT("Reassigned parent and child become visible together"), Project(2, 1));
	Items.Rows[0][1] = FESQLValue::Null();
	TestTrue(TEXT("A null parent never reaches the predicate"), Project(1, 0));
	Items.Rows[0][1] = FESQLValue::Text(TEXT("missing"));
	TestTrue(TEXT("An absent parent never reaches the predicate"), Project(1, 0));
	FESQLPolicyIssue Issue;
	TestTrue(TEXT("No fallback if a callback is missing"), !Policy.Compile(Schema, {Item, Bag}, {}, &Issue).IsSuccess() &&
		Issue.Field == TEXT("audience.rule") && Policy.GuestSchema.IsEmpty());
	TestFalse(TEXT("Duplicate registration"), Policy.Compile(Schema, {Item, Bag}, {Assigned, Assigned}).IsSuccess());
	TestFalse(TEXT("Private parent"), Policy.Compile(Schema, {Item,
		Bag.Replace(TEXT("\"kind\":\"owner\""), TEXT("\"kind\":\"server_only\""))}, {Assigned}).IsSuccess());
	const auto Refuse = [&](const TCHAR* From, const TCHAR* To)
	{
		return !Policy.Compile(Schema, {Item.Replace(From, To), Bag}, {Assigned}).IsSuccess();
	};
	TestTrue(TEXT("Unknown restriction"), Refuse(TEXT("\"rule\":"), TEXT("\"extra\":true,\"rule\":")));
	TestTrue(TEXT("Unknown predicate input"), Refuse(TEXT("\"inputs\":"), TEXT("\"extra\":true,\"inputs\":")));
	TestTrue(TEXT("Stale version"), Refuse(TEXT("\"version\":2,\"inputs\""), TEXT("\"version\":1,\"inputs\"")));
	TestTrue(TEXT("Reordered inputs"), Refuse(TEXT("[\"viewer\",\"id\"]"), TEXT("[\"id\",\"viewer\"]")));
	TestTrue(TEXT("Parent owner grants are never inherited"), Refuse(TEXT("\"data\":\"everyone\""), TEXT("\"data\":\"owner\"")));
	return true;
}

#endif
