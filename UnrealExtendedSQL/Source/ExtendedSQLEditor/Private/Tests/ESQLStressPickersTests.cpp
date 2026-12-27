// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPropertyData.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "Containers/Ticker.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "ESQLCook.h"
#include "ESQLReferenceFixture.h"
#include "ESQLReferenceLibrary.h"
#include "ESQLReleaseReview.h"
#include "ESQLSlateTest.h"
#include "ESQLStressEditor.h"
#include "ESQLStressFixture.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/Level.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "NodeFactory.h"
#include "SESQLWorkbench.h"
#include "SGraphPin.h"
#include "SSearchableComboBox.h"
#include "UObject/Package.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"

namespace ESQL::Stress
{
	// The combo box keeps its options private. Explicit instantiation may name a private member, so the test reaches the real items.
	struct FComboOptions
	{
		using FType = const TArray<TSharedPtr<FString>>* SSearchableComboBox::*;
		friend FType Reach(FComboOptions);
	};
	template<class T, typename T::FType Member>
	struct TReach { friend typename T::FType Reach(T) { return Member; } };
	template struct TReach<FComboOptions, &SSearchableComboBox::OptionsSource>;

namespace
{
	constexpr EAutomationTestFlags PickerFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	/** Everything a widget shows, for a failure message. */
	FString Shown(TSharedRef<SWidget> Root)
	{
		FString Text = Root->GetType() == TEXT("STextBlock") ? TEXT("[") + StaticCastSharedRef<STextBlock>(Root)->GetText().ToString() + TEXT("]") : FString();
		if (FChildren* Children = Root->GetChildren())
			for (int32 I = 0; I < Children->Num(); ++I) Text += Shown(Children->GetChildAt(I));
		return Text;
	}

	bool FindControlText(TSharedRef<SWidget> Root, const FString& Text)
	{
		return ESQL::Authoring::FindControl(Root, TEXT("STextBlock"), Text).IsValid();
	}

	/** One STRICT table with a label, an asset path and a parent, in the generator's own row format. */
	bool SaveItems(const FScratch& Scratch, const FString& Profile, int32 Rows, TFunctionRef<FString(int32)> Icon)
	{
		FString Text;
		for (int32 I = 0; I < Rows; ++I)
			Text += FString::Printf(TEXT("INSERT INTO \"item\" (\"id\",\"title\",\"icon\",\"parent\") VALUES ('item_%06d','Item %d',%s,NULL);\n"), I, I, *Icon(I));
		return Scratch.Save(TEXT("profile.json"), FString::Printf(
				TEXT("{\"format\":1,\"id\":\"%s\",\"databases\":{\"catalog\":{\"storage\":\"image\",\"tables\":[\"item\"]}}}"), *Profile)) &&
			Scratch.Save(TEXT("schema/item.sql"), TEXT("CREATE TABLE item(id TEXT NOT NULL PRIMARY KEY,title TEXT,icon TEXT,parent TEXT REFERENCES item(id)) STRICT;\n")) &&
			Scratch.Save(TEXT("columns/item.json"), TEXT("{\"table\":\"item\",\"label\":\"title\",\"columns\":{\"icon\":{\"type\":\"asset\",\"class\":\"/Script/CoreUObject.Object\"}}}")) &&
			Scratch.Save(TEXT("rows/item.rows.sql"), Text);
	}

	/** The same widget that a Blueprint node shows for a row pin. */
	TSharedPtr<SGraphPin> MakeRowPin(const FString& Profile, const FString& Key, UEdGraphPin*& Pin)
	{
		auto* Graph = NewObject<UEdGraph>();
		Graph->Schema = UEdGraphSchema_K2::StaticClass();
		auto* Node = NewObject<UEdGraphNode>(Graph);
		Pin = Node->CreatePin(EGPD_Input, UEdGraphSchema_K2::PC_Struct, FESQLRowRef::StaticStruct(), TEXT("Item"));
		FESQLRowRef Ref;
		Ref.Profile = Profile;
		Ref.Table = TEXT("item");
		Ref.Key = Key;
		Ref.bHasKey = true;
		Pin->DefaultValue = Properties::ExportReference(Ref);
		return FNodeFactory::CreatePinWidget(Pin);
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPickerFrameTest, "UnrealExtendedSQL.Stress.Pickers.FrameWork", ESQL::Stress::PickerFlags)

bool FESQLStressPickerFrameTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	using namespace ESQL::Properties;
	// Slate asks for the visible text of a picker on every frame.
	const int32 Frames = 40;
	uint64 Cost[2] = {};
	const int32 Sizes[2] = { 200, 100000 };
	for (int32 Case = 0; Case < 2; ++Case)
	{
		TArray<FChoice> Options;
		for (int32 I = 0; I < Sizes[Case]; ++I)
		{
			FESQLRowRef Row;
			Row.Profile = TEXT("picker_stress");
			Row.Table = TEXT("item");
			Row.Key = FString::Printf(TEXT("item_%06d"), I);
			Row.bHasKey = true;
			Options.Add(FChoice{Token(Row), Row.Key, {}, false});
		}
		FString Selected = Options.Last().Value, Expected = Options.Last().Title;
		int32 Asked = 0;
		const auto Widget = Picker(MoveTemp(Options), [&]{ ++Asked; return TOptional<FString>(Selected); }, [](const FChoice*){}, true);
		const auto Text = StaticCastSharedPtr<STextBlock>(ESQL::Authoring::FindControl(Widget, TEXT("STextBlock"), Expected));
		if (!TestTrue(TEXT("The picker shows the selected row"), Text.IsValid())) return false;
		Asked = 0;
		const uint64 Start = Cycles();
		for (int32 Frame = 0; Frame < Frames; ++Frame) Widget->SlatePrepass();
		Cost[Case] = (Cycles() - Start) / Frames;
		TestTrue(TEXT("The text is evaluated on every frame"), Asked >= Frames);
		Selected = TEXT("gone");
		Widget->SlatePrepass();
		TestTrue(TEXT("A new value shows at once. ") + Text->GetText().ToString(), Text->GetText().ToString().StartsWith(TEXT("Missing")));
	}
	AddInfo(FString::Printf(TEXT("Cycles per frame for one picker: %llu with %d rows, %llu with %d rows"), Cost[0], Sizes[0], Cost[1], Sizes[1]));
	return TestTrue(FString::Printf(TEXT("A picker over %d rows costs %.1f times one over %d rows on every frame"), Sizes[1], double(Cost[1]) / Cost[0], Sizes[0]),
		Cost[1] < Cost[0] * 8);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPickerChoiceTest, "UnrealExtendedSQL.Stress.Pickers.RepeatedChoice", ESQL::Stress::PickerFlags)

bool FESQLStressPickerChoiceTest::RunTest(const FString&)
{
	using namespace ESQL::Properties;
	TArray<FChoice> Options;
	for (const TCHAR* Name : {TEXT("alpha"), TEXT("beta"), TEXT("gamma")}) Options.Add(FChoice{Name, Name});
	FString Value = TEXT("alpha");
	const auto Widget = Picker(MoveTemp(Options), [&]{ return TOptional<FString>(Value); },
		[&](const FChoice* Choice){ Value = Choice ? Choice->Value : FString(); }, true);
	const auto Combo = StaticCastSharedPtr<SSearchableComboBox>(ESQL::Authoring::FindControl(Widget, TEXT("SSearchableComboBox")));
	if (!TestTrue(TEXT("Picker control"), Combo.IsValid())) return false;
	const auto Item = [&](const TCHAR* Name) -> TSharedPtr<FString>
	{
		for (const auto& Option : *((*Combo).*Reach(ESQL::Stress::FComboOptions{}))) if (*Option == Name) return Option;
		return nullptr;
	};
	Combo->SetSelectedItem(Item(TEXT("beta")), ESelectInfo::OnNavigation);
	TestEqual(TEXT("Moving with the arrow keys changes nothing yet"), Value, FString(TEXT("alpha")));
	Combo->SetSelectedItem(Item(TEXT("beta")), ESelectInfo::OnKeyPress);
	TestEqual(TEXT("Enter takes the row reached with the arrow keys"), Value, FString(TEXT("beta")));
	Combo->SetSelectedItem(Item(TEXT("gamma")), ESelectInfo::OnMouseClick);
	Value = TEXT("alpha"); // Undo, a reset to default or an edit elsewhere.
	Combo->SetSelectedItem(Item(TEXT("gamma")), ESelectInfo::OnMouseClick);
	return TestEqual(TEXT("The same row can be chosen again after an undo"), Value, FString(TEXT("gamma")));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPickerLinksTest, "UnrealExtendedSQL.Stress.Pickers.ManyLinksToOneRow", ESQL::Stress::PickerFlags)

bool FESQLStressPickerLinksTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	using namespace ESQL::Properties;
	// A catalog where most rows name the same parent, such as one common category.
	const int32 Sizes[2] = { 2000, 16000 };
	uint64 Cost[2] = {};
	for (int32 Case = 0; Case < 2; ++Case)
	{
		const auto Reply = MakeShared<FJsonObject>();
		Reply->SetStringField(TEXT("profile"), TEXT("links_stress"));
		Reply->SetArrayField(TEXT("pages"), {});
		const auto Key = MakeShared<FJsonObject>();
		Key->SetStringField(TEXT("type"), TEXT("text"));
		Key->SetStringField(TEXT("value"), TEXT("common"));
		FValues Links;
		for (int32 I = 0; I < Sizes[Case]; ++I)
		{
			const auto Link = MakeShared<FJsonObject>();
			Link->SetStringField(TEXT("table"), TEXT("category"));
			Link->SetArrayField(TEXT("key"), {MakeShared<FJsonValueObject>(Key)});
			Link->SetStringField(TEXT("location"), FString::Printf(TEXT("item['item_%06d'].category"), I));
			Links.Add(MakeShared<FJsonValueObject>(Link));
		}
		const auto Repeated = Links[0]; // The same location twice still counts once.
		Links.Add(Repeated);
		const auto Other = MakeShared<FJsonObject>(*Repeated->AsObject()); // Another row whose key differs by case only.
		Other->SetStringField(TEXT("location"), TEXT("item['ITEM_000000'].category"));
		Links.Add(MakeShared<FJsonValueObject>(Other));
		Reply->SetArrayField(TEXT("links"), Links);
		FCatalog Catalog;
		FString Error;
		const uint64 Start = Cycles();
		if (!TestTrue(TEXT("Links read. ") + Error, Catalog.ReadPages(*Reply, Error))) return false;
		Cost[Case] = Cycles() - Start;
		FESQLRowRef Row;
		Row.Profile = TEXT("links_stress");
		Row.Table = TEXT("category");
		Row.Key = TEXT("common");
		Row.bHasKey = true;
		TArray<FString> Found;
		Catalog.Links.MultiFind(Token(Row), Found);
		TestEqual(TEXT("Every link is found once"), Found.Num(), Sizes[Case] + 1);
	}
	const double Growth = double(Cost[1]) / Cost[0], Rows = double(Sizes[1]) / Sizes[0];
	AddInfo(FString::Printf(TEXT("%.0f times the links cost %.1f times the cycles (%llu)"), Rows, Growth, Cost[1]));
	return TestTrue(FString::Printf(TEXT("%.0f times the links cost %.1f times the work"), Rows, Growth), Growth < Rows * 3);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPickerBrowseTest, "UnrealExtendedSQL.Stress.Pickers.BrowsingKeepsTheCatalog", ESQL::Stress::PickerFlags)

bool FESQLStressPickerBrowseTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	using namespace ESQL::Properties;
	const FScratch Scratch(TEXT("Browse"));
	const FString Profile = TEXT("browse_stress");
	if (!TestTrue(TEXT("Fixture"), SaveItems(Scratch, Profile, 200, [](int32){ return FString(TEXT("NULL")); }))) return false;
	const FESQLWorkbench Bench(Scratch.Source, Scratch.Work);
	auto& Files = FFileCounter::Get();
	WithIsolatedWorkbenches([&]
	{
		FString Error;
		FDocument Page;
		auto Request = MakeShared<FJsonObject>();
		Request->SetNumberField(TEXT("limit"), 32);
		if (!Bench.Run(TEXT("init"), Request, Page, Error)) { AddError(Error); return; }
		ESQL::TrackWorkbench(Bench, *Page);
		// One open Blueprint node with a row pin, on an unopened tab.
		UEdGraphPin* Pin = nullptr;
		const auto Widget = MakeRowPin(Profile, TEXT("item_000003"), Pin);
		if (!TestTrue(TEXT("Row pin shows its title. ") + (Widget ? Shown(Widget.ToSharedRef()) : FString()), Widget && ESQL::Authoring::FindControl(Widget.ToSharedRef(), TEXT("STextBlock"), TEXT("item  /  item_000003  |  Item 3")).IsValid())) return;
		Files.Reset();
		const int32 Pages = 4;
		for (int32 I = 0; I < Pages; ++I)
		{
			Request->SetArrayField(TEXT("after"), Page->GetArrayField(TEXT("next")));
			if (!Bench.Run(TEXT("page"), Request, Page, Error)) { AddError(Error); return; }
			ESQL::TrackWorkbench(Bench, *Page);
		}
		const int32 Extra = Files.ToolRuns() - Pages;
		AddInfo(FString::Printf(TEXT("%d pages viewed, %d further tool runs for one visible row pin"), Pages, Extra));
		TestEqual(TEXT("Viewing pages of an unchanged draft reloads the whole catalog"), Extra, 0);

		// A real edit must reach the open picker.
		const auto Edit = MakeShared<FJsonObject>();
		const auto Cell = [](const TCHAR* Value)
		{
			const auto Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("type"), TEXT("text"));
			Item->SetStringField(TEXT("value"), Value);
			return Item;
		};
		Edit->SetStringField(TEXT("table"), TEXT("item"));
		Edit->SetStringField(TEXT("column"), TEXT("title"));
		Edit->SetArrayField(TEXT("key"), {MakeShared<FJsonValueObject>(Cell(TEXT("item_000003")))});
		Edit->SetObjectField(TEXT("value"), Cell(TEXT("Renamed")));
		if (!Bench.Run(TEXT("edit"), Edit, Page, Error)) { AddError(Error); return; }
		ESQL::TrackWorkbench(Bench, *Page);
		TestTrue(TEXT("An edit reaches the visible picker"), ESQL::Authoring::FindControl(Widget.ToSharedRef(), TEXT("STextBlock"), TEXT("item  /  item_000003  |  Renamed")).IsValid());
	});
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPickerBrokenTest, "UnrealExtendedSQL.Stress.Pickers.BrokenSourceRunsOnce", ESQL::Stress::PickerFlags)

bool FESQLStressPickerBrokenTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	using namespace ESQL::Properties;
	const FScratch Scratch(TEXT("Broken"));
	const FString Profile = TEXT("broken_stress");
	const auto None = [](int32){ return FString(TEXT("NULL")); };
	if (!TestTrue(TEXT("Fixture"), SaveItems(Scratch, Profile, 5, None) &&
		Scratch.Save(TEXT("rows/item.rows.sql"), TEXT("INSERT INTO item VALUES('half a row'\n")))) return false;
	TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Scratch.Source});
	auto& Files = FFileCounter::Get();
	WithIsolatedWorkbenches([&]
	{
		Files.Reset();
		TArray<TSharedPtr<SGraphPin>> Pins;
		for (int32 I = 0; I < 6; ++I)
		{
			UEdGraphPin* Pin = nullptr;
			Pins.Add(MakeRowPin(Profile, FString::Printf(TEXT("item_%06d"), I), Pin));
		}
		AddInfo(FString::Printf(TEXT("%d row pins on a source that does not build, %d tool runs"), Pins.Num(), Files.ToolRuns()));
		TestTrue(TEXT("The reason is shown"), ESQL::Authoring::FindControl(Pins.Last().ToSharedRef(), TEXT("STextBlock"), TEXT("item_000005  ")).IsValid());
		TestEqual(TEXT("A source that does not build is tried again for every picker"), Files.ToolRuns(), 1);
		// Fixing the file must be noticed at once.
		FString Error;
		TestTrue(TEXT("Repaired fixture"), SaveItems(Scratch, Profile, 5, None));
		TestTrue(TEXT("A repaired source loads. ") + Error, Lookup(Profile, Error).IsValid());
	});
	return !HasAnyErrors();
}

#if ESQL_PROBE // Other tools of a game can search the whole project after every moved asset, which takes minutes. So it exists only in the test host.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressMovesTest, "UnrealExtendedSQL.Stress.Pickers.BulkAssetMove", ESQL::Stress::PickerFlags)

bool FESQLStressMovesTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	using namespace ESQL::Properties;
	const FScratch Scratch(TEXT("Moves"));
	const FString Profile = TEXT("moves_stress"), Folder = TEXT("/Game/ESQLMoves") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const int32 Assets = 20, Used = 3;
	TArray<UESQLReferenceFixture*> Objects;
	TArray<FString> Before;
	for (int32 I = 0; I < Assets; ++I)
	{
		const FString Name = FString::Printf(TEXT("Icon_%d"), I);
		auto* Object = NewObject<UESQLReferenceFixture>(CreatePackage(*(Folder / Name)), *Name, RF_Public | RF_Standalone);
		FAssetRegistryModule::AssetCreated(Object);
		Objects.Add(Object);
		Before.Add(Object->GetPathName());
	}
	ON_SCOPE_EXIT
	{
		for (auto* Object : Objects)
		{
			FAssetRegistryModule::AssetDeleted(Object);
			Object->ClearFlags(RF_Public | RF_Standalone);
			Object->MarkAsGarbage();
		}
	};
	// Three of the twenty icons are used by the catalog.
	if (!TestTrue(TEXT("Fixture"), SaveItems(Scratch, Profile, 40, [&](int32 Row)
		{ return Row < Used ? TEXT("'") + Before[Row * 5] + TEXT("'") : FString(TEXT("NULL")); }))) return false;
	const FESQLWorkbench Bench(Scratch.Source, Scratch.Work);
	auto& Files = FFileCounter::Get();
	WithIsolatedWorkbenches([&]
	{
		FString Error;
		FDocument Page;
		if (!Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return; }
		ESQL::TrackWorkbench(Bench, *Page);
		Files.Reset();
		for (int32 I = 0; I < Assets; ++I)
		{
			const FString Name = Objects[I]->GetName();
			if (!Objects[I]->Rename(*Name, CreatePackage(*(Folder / TEXT("Moved") / Name)), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty)) return;
			FAssetRegistryModule::AssetRenamed(Objects[I], Before[I]);
		}
		if (!Bench.Run(TEXT("page"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return; }
		const int32 Runs = Files.ToolRuns();
		AddInfo(FString::Printf(TEXT("%d moved assets, %d used by the catalog, %d tool runs"), Assets, Used, Runs));
		const auto& Rows = Page->GetArrayField(TEXT("rows"));
		for (int32 I = 0; I < Used; ++I)
			TestEqual(TEXT("The draft follows the moved asset"), Read(*Rows[I]->AsArray()[2]->AsObject(), TEXT("value")), Objects[I * 5]->GetPathName());
		TestTrue(TEXT("The repair is an ordinary undoable draft edit"), Page->GetBoolField(TEXT("draft")) && Page->GetBoolField(TEXT("can_undo")));
		TestTrue(FString::Printf(TEXT("Moving %d assets starts the tool %d times"), Assets, Runs), Runs <= 8);

		// Two used icons change places and a third one moves twice before anybody looks.
		const auto Move = [&](UObject* Object, const FString& Path)
		{
			const FString Old = Object->GetPathName();
			const FString Name = FPaths::GetBaseFilename(Path);
			if (TestTrue(TEXT("Move ") + Path, Object->Rename(*Name, CreatePackage(*Path), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty)))
				FAssetRegistryModule::AssetRenamed(Object, Old);
		};
		const FString First = Objects[0]->GetPackage()->GetName(), Second = Objects[5]->GetPackage()->GetName();
		Move(Objects[0], Folder / TEXT("Parked"));
		Move(Objects[5], First);
		Move(Objects[0], Second);
		Move(Objects[10], Folder / TEXT("Halfway"));
		Move(Objects[10], Folder / TEXT("Final"));
		if (!Bench.Run(TEXT("page"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return; }
		const auto& Swapped = Page->GetArrayField(TEXT("rows"));
		for (int32 I = 0; I < Used; ++I)
			TestEqual(TEXT("The draft follows a swapped or repeatedly moved asset"), Read(*Swapped[I]->AsArray()[2]->AsObject(), TEXT("value")), Objects[I * 5]->GetPathName());

		// An icon leaves, a new asset takes its path and moves on as well. The draft means the first one.
		const FString Vacated = Objects[0]->GetPackage()->GetName();
		Move(Objects[0], Folder / TEXT("Away"));
		auto* Fresh = NewObject<UESQLReferenceFixture>(CreatePackage(*Vacated), *FPaths::GetBaseFilename(Vacated), RF_Public | RF_Standalone);
		FAssetRegistryModule::AssetCreated(Fresh);
		Objects.Add(Fresh);
		Move(Fresh, Folder / TEXT("Elsewhere"));
		if (!Bench.Run(TEXT("page"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return; }
		TestEqual(TEXT("The draft follows the asset that left first"), Read(*Page->GetArrayField(TEXT("rows"))[0]->AsArray()[2]->AsObject(), TEXT("value")), Objects[0]->GetPathName());
	});
	return !HasAnyErrors();
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressReferenceTest, "UnrealExtendedSQL.Stress.Pickers.ReferencesInComponents", ESQL::Stress::PickerFlags)

bool FESQLStressReferenceTest::RunTest(const FString&)
{
	using namespace ESQL::Properties;
	const FString Name = TEXT("BP_StressRef_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*(TEXT("/Temp/") + Name));
	auto* BP = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), Package, *Name,
		BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	if (!TestTrue(TEXT("Actor Blueprint"), BP && BP->SimpleConstructionScript)) return false;
	ON_SCOPE_EXIT { BP->ClearFlags(RF_Standalone | RF_Public); Package->SetDirtyFlag(false); };
	FESQLRowRef Row;
	Row.Profile = TEXT("reference_stress");
	Row.Table = TEXT("item");
	Row.Key = TEXT("held_by_component");
	Row.bHasKey = true;
	auto* Node = BP->SimpleConstructionScript->CreateNode(UESQLStressComponent::StaticClass(), TEXT("Holder"));
	BP->SimpleConstructionScript->AddNode(Node);
	CastChecked<UESQLStressComponent>(Node->ComponentTemplate)->Item = Row;
	FKismetEditorUtilities::CompileBlueprint(BP, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipFiBSearchMetaUpdate);
	const FAssetData Data(BP);
	FString Tags;
	Data.GetTagValue(FName(TEXT("ExtendedSQLRows")), Tags);
	TestTrue(TEXT("A row chosen on a Blueprint's component is indexed. ") + Tags, Tags.Contains(TEXT("|") + Token(Row) + TEXT("|"), ESearchCase::CaseSensitive));

	// A map with the same component on a placed actor and another row named in its level Blueprint.
	UPackage* Map = CreatePackage(*(TEXT("/Temp/Map_") + Name));
	UWorld* World = UWorld::CreateWorld(EWorldType::Inactive, false, FName(FPackageName::GetShortName(Map)), Map);
	ON_SCOPE_EXIT { World->DestroyWorld(false); Map->SetDirtyFlag(false); };
	auto* Actor = World->SpawnActor<AActor>();
	auto* Held = NewObject<UESQLStressComponent>(Actor, TEXT("Holder"));
	Actor->AddInstanceComponent(Held);
	Row.Key = TEXT("held_in_map");
	Held->Item = Row;
	const FString Placed = Token(Row);
	auto* Graph = FBlueprintEditorUtils::FindEventGraph(World->PersistentLevel->GetLevelScriptBlueprint());
	if (!TestNotNull(TEXT("Level event graph"), Graph)) return false;
	auto* Call = NewObject<UEdGraphNode>(Graph);
	Graph->AddNode(Call);
	Row.Key = TEXT("named_in_level");
	Call->CreatePin(EGPD_Input, UEdGraphSchema_K2::PC_Struct, FESQLRowRef::StaticStruct(), TEXT("Item"))->DefaultValue = ExportReference(Row);
	const FAssetData Level(World);
	Tags.Reset();
	Level.GetTagValue(FName(TEXT("ExtendedSQLRows")), Tags);
	TestTrue(TEXT("A row chosen on a placed actor's component is indexed. ") + Tags, Tags.Contains(TEXT("|") + Placed + TEXT("|"), ESearchCase::CaseSensitive));
	TestTrue(TEXT("A row named in a level Blueprint is indexed. ") + Tags, Tags.Contains(TEXT("|") + Token(Row) + TEXT("|"), ESearchCase::CaseSensitive));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressTextTest, "UnrealExtendedSQL.Stress.Pickers.TextKeepsItsLines", ESQL::Stress::PickerFlags)

bool FESQLStressTextTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	using namespace ESQL::Properties;
	using ESQL::Authoring::FindControl;
	const FScratch Scratch(TEXT("Text"));
	const FString Profile = TEXT("text_stress");
	const auto Fixture = [&]
	{
		return Scratch.Save(TEXT("profile.json"), TEXT(R"({"format":1,"id":"text_stress","databases":{"catalog":{"storage":"image","tables":["line"]}}})")) &&
			Scratch.Save(TEXT("schema/line.sql"), TEXT("CREATE TABLE line(id TEXT NOT NULL PRIMARY KEY,spoken TEXT NOT NULL,note TEXT NOT NULL) STRICT;\n")) &&
			Scratch.Save(TEXT("columns/line.json"), TEXT(R"({"table":"line","columns":{"spoken":{"type":"localized","namespace":"Lines"}}})")) &&
			Scratch.Save(TEXT("rows/line.rows.sql"), TEXT("INSERT INTO \"line\" (\"id\",\"spoken\",\"note\") VALUES ")
				TEXT("('a','first'||char(10)||'second\u2028third\fend','one'||char(10)||'two');\n"));
	};
	if (!TestTrue(TEXT("Fixture"), Fixture())) return false;
	const FESQLWorkbench Bench(Scratch.Source, Scratch.Work);
	WithIsolatedWorkbenches([&]
	{
		FString Error;
		FDocument Page;
		const auto Load = [&]
		{
			if (Bench.Run(TEXT("page"), MakeShared<FJsonObject>(), Page, Error)) return true;
			AddError(Error);
			return false;
		};
		const auto Value = [&](int32 Column){ return Read(*Page->GetArrayField(TEXT("rows"))[0]->AsArray()[Column]->AsObject(), TEXT("value")); };
		if (!Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return; }
		ESQL::TrackWorkbench(Bench, *Page);
		const auto& Cells = Page->GetArrayField(TEXT("rows"))[0]->AsArray();
		const auto Editor = ESQL::MakePropertyEditor(Bench, TEXT("line"), TEXT("spoken"), {Cells[0]}, *Cells[1]->AsObject(), []{});
		const auto Box = Editor ? FindControl(Editor.ToSharedRef(), TEXT("SMultiLineEditableText")) : nullptr;
		if (!TestTrue(TEXT("Localized text editor"), Box.IsValid())) return;
		// Click into the text, then click somewhere else.
		const FFocusEvent Focus(EFocusCause::Mouse, 0);
		Box->OnFocusReceived(FGeometry(), Focus);
		Box->OnFocusLost(Focus);
		if (!Load()) return;
		TestFalse(TEXT("Leaving a text without an edit changes the draft"), Page->GetBoolField(TEXT("draft")));
		TestEqual(TEXT("Text after leaving it"), Value(1), FString(TEXT("first\nsecond\u2028third\fend")));

		// Type one word at the start of the plain note in the grid.
		const auto Grid = ESQL::MakeWorkbench(Bench);
		const auto Click = [&](const TCHAR* Label)
		{
			const auto Button = StaticCastSharedPtr<SButton>(FindControl(Grid, TEXT("SButton"), Label));
			if (!TestTrue(FString(TEXT("Button ")) + Label, Button.IsValid())) return false;
			Button->SimulateClick();
			return true;
		};
		if (!Click(TEXT("one\\ntwo"))) return;
		const auto Note = StaticCastSharedPtr<SMultiLineEditableTextBox>(FindControl(Grid, TEXT("SMultiLineEditableTextBox")));
		if (!TestTrue(TEXT("Cell editor"), Note.IsValid())) return;
		Note->GoTo(FTextLocation(0, 0));
		Note->InsertTextAtCursor(FString(TEXT("Now ")));
		if (!Click(TEXT("Apply to draft")) || !Load()) return;
		TestEqual(TEXT("Only the typed word changes"), Value(2), FString(TEXT("Now one\ntwo")));
	});
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressSharedTest, "UnrealExtendedSQL.Stress.Pickers.VisiblePickersShareRows", ESQL::Stress::PickerFlags)

bool FESQLStressSharedTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	using namespace ESQL::Properties;
	const FScratch Scratch(TEXT("Shared"));
	const FString Profile = TEXT("shared_stress");
	const int32 Rows = 4000, Pins = 12;
	if (!TestTrue(TEXT("Fixture"), SaveItems(Scratch, Profile, Rows, [](int32){ return FString(TEXT("NULL")); }))) return false;
	const FESQLWorkbench Bench(Scratch.Source, Scratch.Work);
	WithIsolatedWorkbenches([&]
	{
		FString Error;
		FDocument Page;
		if (!Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return; }
		ESQL::TrackWorkbench(Bench, *Page);
		if (!Lookup(Profile, Error)) { AddError(Error); return; }
		// A graph with a dozen nodes that name a row of the same table.
		TArray<TSharedPtr<SGraphPin>> Widgets;
		TArray<UEdGraphPin*> Values;
		uint64 Cost[2] = {};
		const auto Show = [&](int32 Index)
		{
			const uint64 Start = Cycles();
			Widgets.Add(MakeRowPin(Profile, FString::Printf(TEXT("item_%06d"), Index * 7), Values.AddZeroed_GetRef()));
			Cost[Index > 0] += Cycles() - Start;
		};
		Show(0);
		const uint64 Memory = FPlatformMemory::GetStats().UsedVirtual;
		for (int32 I = 1; I < Pins; ++I) Show(I);
		const double Megabytes = double(int64(FPlatformMemory::GetStats().UsedVirtual - Memory)) / (1024 * 1024);
		for (int32 I = 0; I < Pins; ++I)
			TestTrue(TEXT("Every pin shows its own row"), FindControlText(Widgets[I].ToSharedRef(), FString::Printf(TEXT("item  /  item_%06d  |  Item %d"), I * 7, I * 7)));
		const double Each = double(Cost[1]) / (Pins - 1) / Cost[0];
		AddInfo(FString::Printf(TEXT("%d rows: the first pin costs %llu cycles, each further one %.2f times that. %.1f MB more for %d pins"), Rows, Cost[0], Each, Megabytes, Pins - 1));
		TestTrue(FString::Printf(TEXT("A further picker over the same rows costs %.2f of the first one"), Each), Each < .5);
	});
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressStampTest, "UnrealExtendedSQL.Stress.Pickers.SourceFilesCheckedOncePerLookup", ESQL::Stress::PickerFlags)

bool FESQLStressStampTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	using namespace ESQL::Properties;
	const FScratch Scratch(TEXT("Stamp"));
	const FString Profile = TEXT("stamp_stress");
	bool bSaved = SaveItems(Scratch, Profile, 5, [](int32){ return FString(TEXT("NULL")); });
	const int32 Others = 60;
	for (int32 I = 0; I < Others; ++I) bSaved &= Scratch.Save(FString::Printf(TEXT("notes/readme_%d.txt"), I), TEXT("Not part of the catalog"));
	if (!TestTrue(TEXT("Fixture"), bSaved)) return false;
	TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Scratch.Source});
	auto& Files = FFileCounter::Get();
	WithIsolatedWorkbenches([&]
	{
		FString Error;
		if (!Lookup(Profile, Error)) { AddError(Error); return; }
		Files.Reset();
		const int32 Lookups = 10;
		for (int32 I = 0; I < Lookups; ++I) TestTrue(TEXT("Cached catalog"), Lookup(Profile, Error).IsValid());
		AddInfo(FString::Printf(TEXT("%d lookups of an unchanged source: %d file queries, %d tool runs"), Lookups, Files.StatQueries.Load(), Files.ToolRuns()));
		TestEqual(TEXT("Tool runs for an unchanged source"), Files.ToolRuns(), 0);
		TestTrue(FString::Printf(TEXT("%d lookups query %d files one by one"), Lookups, Files.StatQueries.Load()), Files.StatQueries.Load() < Others);
	});

	// The release monitor looks at a whole save archive on every poll.
	FESQLReleaseSuite Suite;
	Suite.PlanFile = Scratch.Root / TEXT("plan.json");
	Suite.ArchiveDirectory = Scratch.Root / TEXT("Archive");
	for (int32 I = 0; I < Others; ++I)
		if (!FFileHelper::SaveStringToFile(TEXT("save"), *(Suite.ArchiveDirectory / FString::Printf(TEXT("%d/world.db"), I)))) return false;
	auto* Monitor = GetMutableDefault<UESQLReleaseSettings>();
	TGuardValue<TArray<FESQLReleaseSuite>> Suites(Monitor->Suites, TArray<FESQLReleaseSuite>{Suite});
	TGuardValue<int32> OnlyOnce(Monitor->PollSeconds, 0);
	ON_SCOPE_EXIT { UESQLReleaseLibrary::EndMonitoring(); };
	AddExpectedErrorPlain(TEXT("Provide a valid release plan"), EAutomationExpectedErrorFlags::Contains, 1);
	Files.Reset();
	UESQLReleaseLibrary::BeginMonitoring();
	AddInfo(FString::Printf(TEXT("One poll of an archive with %d saves: %d file queries"), Others, Files.StatQueries.Load()));
	TestTrue(FString::Printf(TEXT("One poll queries %d archived files one by one"), Files.StatQueries.Load()), Files.StatQueries.Load() < Others);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressNamesTest, "UnrealExtendedSQL.Stress.Pickers.ManyAllowedNames", ESQL::Stress::PickerFlags)

bool FESQLStressNamesTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	using namespace ESQL::Properties;
	// Validation runs before every publication and cook. Projects have thousands of tags and many rows that name one.
	// Listing the names is one pass for each column. What a further row costs must not depend on how many names there are.
	const int32 Sizes[2] = { 400, 6400 }, Rows = 12000;
	uint64 Cost[2] = {};
	const FESQLWorkbench Bench;
	for (int32 Case = 0; Case < 2; ++Case)
	{
		const FString Name = FString::Printf(TEXT("EStress%d_"), Case) + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		auto* Enum = NewObject<UEnum>(CreatePackage(*(TEXT("/Temp/") + Name)), *Name);
		ON_SCOPE_EXIT { Enum->MarkAsGarbage(); };
		TArray<TPair<FName, int64>> Names;
		for (int32 I = 0; I < Sizes[Case]; ++I) Names.Emplace(FName(*FString::Printf(TEXT("Value_%06dx"), I)), I);
		Enum->SetEnums(Names, UEnum::ECppForm::Regular);
		const auto Field = MakeShared<FJsonObject>(), Fields = MakeShared<FJsonObject>(), Spec = MakeShared<FJsonObject>(), Metadata = MakeShared<FJsonObject>();
		Field->SetStringField(TEXT("type"), TEXT("enum"));
		Field->SetStringField(TEXT("enum"), Enum->GetPathName());
		Fields->SetObjectField(TEXT("kind"), Field);
		Spec->SetObjectField(TEXT("columns"), Fields);
		Metadata->SetObjectField(TEXT("item"), Spec);
		const auto Validate = [&](int32 Count, const FString& Extra, uint64& Cycled)
		{
			FValues Lines;
			for (int32 I = 0; I < Count; ++I)
			{
				const auto Cell = MakeShared<FJsonObject>();
				Cell->SetStringField(TEXT("type"), TEXT("text"));
				Cell->SetStringField(TEXT("value"), I == Count - 1 && !Extra.IsEmpty() ? Extra : FString::Printf(TEXT("Value_%06dx"), I % Sizes[Case]));
				Lines.Add(MakeShared<FJsonValueArray>(FValues{MakeShared<FJsonValueObject>(Cell)}));
			}
			const auto Table = MakeShared<FJsonObject>(), Tables = MakeShared<FJsonObject>(), State = MakeShared<FJsonObject>(), Preview = MakeShared<FJsonObject>();
			Table->SetArrayField(TEXT("columns"), {MakeShared<FJsonValueString>(TEXT("kind"))});
			Table->SetArrayField(TEXT("keys"), {MakeShared<FJsonValueString>(TEXT("kind"))});
			Table->SetArrayField(TEXT("rows"), Lines);
			Tables->SetObjectField(TEXT("item"), Table);
			State->SetObjectField(TEXT("tables"), Tables);
			Preview->SetObjectField(TEXT("candidate"), State);
			Preview->SetObjectField(TEXT("candidate_metadata"), Metadata);
			FString Error;
			const uint64 Start = Cycles();
			const bool bValid = ESQL::ValidateProperties(Bench, Error, nullptr, &Preview.Get());
			Cycled = Cycles() - Start;
			return bValid;
		};
		uint64 Least = MAX_uint64, All = MAX_uint64, Unused = 0;
		for (int32 Pass = 0; Pass < 4; ++Pass)
		{
			uint64 One = 0, Many = 0;
			if (!TestTrue(TEXT("Every value is allowed"), Validate(1, {}, One) && Validate(Rows, {}, Many))) return false;
			Least = FMath::Min(Least, One);
			All = FMath::Min(All, Many);
		}
		TestFalse(TEXT("A name in another case is refused"), Validate(3, TEXT("value_000001X"), Unused));
		TestFalse(TEXT("An unknown name is refused"), Validate(3, TEXT("Value_999999x"), Unused));
		Cost[Case] = All > Least ? (All - Least) / Rows : 1;
		AddInfo(FString::Printf(TEXT("%d names: %llu cycles to list them, %llu for each row"), Sizes[Case], Least, Cost[Case]));
	}
	const double Growth = double(Cost[1]) / Cost[0];
	return TestTrue(FString::Printf(TEXT("With %d times the allowed names every row costs %.1f times the work"), Sizes[1] / Sizes[0], Growth), Growth < 2.5);
}
#endif
