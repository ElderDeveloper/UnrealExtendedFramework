// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLCook.h"
#include "ESQLReplica.h"
#include "ESQLSubsystem.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Engine/Blueprint.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "K2Node_ESQLContract.h"
#include "K2Node_VariableSet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/UnrealType.h"

namespace ESQL::Window::PlayTests
{
namespace
{
	constexpr EAutomationTestFlags PlayFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	/** Blueprints that a test has created. Nothing of them reaches the disk. */
	struct FMade
	{
		FString Folder = TEXT("/Game/ESQLWindow_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		~FMade()
		{
			TArray<UBlueprint*> All;
			for (TObjectIterator<UBlueprint> It; It; ++It) if (It->GetPathName().StartsWith(Folder)) All.Add(*It);
			for (UBlueprint* One : All)
			{
				if (auto* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()) Editors->CloseAllEditorsForAsset(One);
				One->GetPackage()->SetDirtyFlag(false);
				One->ClearFlags(RF_Public | RF_Standalone);
				One->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
				One->Status = BS_UpToDate; // Play In Editor compiles whatever is out of date, also what nobody uses any more.
				One->MarkAsGarbage();
			}
		}
		UBlueprint* Find(const FString& Name) const { return FindObject<UBlueprint>(nullptr, *(Folder / Name + TEXT(".") + Name)); }
	};

	TArray<UK2Node_ESQLContract*> NodesIn(UBlueprint* Blueprint)
	{
		TArray<UK2Node_ESQLContract*> Result;
		if (Blueprint) FBlueprintEditorUtils::GetAllNodesOfClass(Blueprint, Result);
		return Result;
	}

	/** A query with every type as input, as output and as nullable output. */
	FString EveryType(FString& Contract)
	{
		struct FOne { const TCHAR* Name; const TCHAR* Type; const TCHAR* Pin; const TCHAR* Sql; };
		const FOne All[] = {{TEXT("words"), TEXT("text"), TEXT(""), TEXT("'a'")}, {TEXT("title"), TEXT("text"), TEXT("localized"), TEXT("'b'")}, {TEXT("big"), TEXT("int64"), TEXT(""), TEXT("9007199254740993")},
			{TEXT("small"), TEXT("int32"), TEXT(""), TEXT("7")}, {TEXT("share"), TEXT("double"), TEXT(""), TEXT("1.5")}, {TEXT("tree"), TEXT("text"), TEXT("json"), TEXT("'[1,{\"a\":2}]'")},
			{TEXT("done"), TEXT("bool"), TEXT(""), TEXT("1")}, {TEXT("photo"), TEXT("bytes"), TEXT(""), TEXT("X'01FF'")}};
		TArray<FString> Columns, Outputs, Inputs, Tests;
		int32 Number = 0;
		for (const bool bNull : {false, true})
			for (const auto& One : All)
			{
				const FString Name = FString(One.Name) + (bNull ? TEXT("_or_not") : TEXT("")), Pin = *One.Pin ? FString::Printf(TEXT(",\"pin\":\"%s\""), One.Pin) : FString();
				Columns.Add(FString::Printf(TEXT("%s AS %s"), bNull ? TEXT("NULL") : One.Sql, *Name));
				Outputs.Add(FString::Printf(TEXT("{\"id\":\"out_%02d\",\"alias\":\"%s\",\"type\":\"%s%s\"%s}"), ++Number, *Name, One.Type, bNull ? TEXT("?") : TEXT(""), *Pin));
				if (!Pin.IsEmpty()) continue;
				Inputs.Add(FString::Printf(TEXT("{\"id\":\"in_%02d\",\"name\":\"%s\",\"type\":\"%s%s\"}"), Number, *Name, One.Type, bNull ? TEXT("?") : TEXT("")));
				Tests.Add(FString::Printf(TEXT(":%s IS NOT 'never'"), *Name));
			}
		Contract = TEXT("{\"id\":\"every_type\",\"version\":1,\"mode\":\"read\",\"cardinality\":\"many\",\"parameters\":[") + FString::Join(Inputs, TEXT(",")) + TEXT("],\"columns\":[") + FString::Join(Outputs, TEXT(",")) + TEXT("]}");
		return TEXT("SELECT ") + FString::Join(Columns, TEXT(", ")) + TEXT(" WHERE ") + FString::Join(Tests, TEXT(" AND ")) + TEXT(";\n");
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowBlueprintNodeTest, "UnrealExtendedSQL.Window.Blueprint.RealNode", ESQL::Window::PlayTests::PlayFlags)

bool FESQLWindowBlueprintNodeTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::PlayTests;
	const FMade Made;
	const FProjectCopy Project;
	FString Contract;
	const FString Sql = EveryType(Contract);
	Project.Write(TEXT("queries/every_type.sql"), Sql);
	Project.Write(TEXT("queries/every_type.contract.json"), Contract);
	auto* Settings = GetMutableDefault<UESQLCookSettings>();
	TGuardValue<TArray<FString>> Sources(Settings->SourceDirectories, TArray<FString>{});
	FDriver D(Project, FIntPoint(1600, 1300));
	D.Window().Query = TEXT("every_type");
	const UObject* Front = nullptr;
	D.Window().Outside.ShowNode = [&Front](const UObject& Node) { Front = &Node; };
	D.Window().Outside.OpenGraphs = [&Made] { auto* Open = Made.Find(TEXT("BP_Types")); return Open ? TArray<UEdGraph*>{FBlueprintEditorUtils::FindEventGraph(Open)} : TArray<UEdGraph*>(); };
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:bp")) && D.Has(TEXT("node:row")))) return false;

	TestTrue(TEXT("Unreal has to know the project. ") + D.Error(), D.Click(TEXT("bpAdd")) && D.Has(TEXT("bpRegister")) && D.Click(TEXT("dismiss")));
	Settings->SourceDirectories = {Project.Source};
	if (!TestTrue(TEXT("Create a Blueprint. ") + D.Error() + D.Window().Message(), D.Click(TEXT("bpAdd")) && D.Type(TEXT("#bpFolder"), Made.Folder) && D.Type(TEXT("#bpName"), TEXT("BP_Types")) && D.Click(TEXT("bpNew")))) return false;
	auto* Blueprint = Made.Find(TEXT("BP_Types"));
	auto Nodes = NodesIn(Blueprint);
	if (!TestTrue(TEXT("The Blueprint has the node. ") + D.Window().Message(), Nodes.Num() == 1)) return false;
	TestTrue(TEXT("Unreal shows it"), Front == Nodes[0]);
	TestTrue(TEXT("Begin Play runs it and it compiles"), Nodes[0]->FindPinChecked(UEdGraphSchema_K2::PN_Execute)->LinkedTo.Num() == 1 && Blueprint->Status == BS_UpToDate);

	// Every pin that the real node shows is in the drawing, in the same order, and the types are those of the real pins.
	const FString Drawn = D.Label(TEXT("node:query")), Row = D.Label(TEXT("node:row"));
	int32 At = 0, Outputs = 0, Inputs = 0;
	TSet<FString> Kinds;
	for (const auto* Pin : Nodes[0]->Pins)
	{
		if (Pin->bHidden || Pin->PinName == UEdGraphSchema_K2::PN_Execute || Pin->PinName == UEdGraphSchema_K2::PN_Then) continue;
		const bool bField = Pin->PinName.ToString().StartsWith(TEXT("SQLValue_")), bInput = Pin->Direction == EGPD_Input;
		const FString Name = Pin->PinFriendlyName.ToString();
		if (bInput) { TestTrue(TEXT("Input ") + Name, Drawn.Contains(Name)); ++Inputs; continue; }
		if (Pin->PinName.ToString().StartsWith(TEXT("SQL")))
		{
			const int32 Found = Drawn.Find(Name + TEXT(" [ ]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At);
			TestTrue(FString::Printf(TEXT("Output %s after the one before it. %s"), *Name, *Drawn), Found >= At && Pin->PinType.IsArray());
			At = FMath::Max(At, Found);
		}
		if (!bField) continue;
		static const TMap<FString, FString> Titles = {{TEXT("String"), TEXT("String")}, {TEXT("Text"), TEXT("Text")}, {TEXT("Integer64"), TEXT("Int64")}, {TEXT("Integer"), TEXT("Int32")}, {TEXT("Boolean"), TEXT("Boolean")},
			{TEXT("Float (double-precision)"), TEXT("Double")}, {TEXT("ESQLBytes"), TEXT("Bytes")}, {TEXT("EF Json Value"), TEXT("JSON")}};
		FEdGraphPinType Single = Pin->PinType;
		Single.ContainerType = EPinContainerType::None;
		FString Type = UEdGraphSchema_K2::TypeToText(Single).ToString();
		Type.RemoveFromEnd(TEXT(" Structure"));
		const FString Title = Titles.FindRef(Type);
		Kinds.Add(Title);
		const bool bNullable = Nodes[0]->FindPin(FName(*Pin->PinName.ToString().Replace(TEXT("SQLValue_"), TEXT("SQLNull_")))) != nullptr;
		TestTrue(FString::Printf(TEXT("%s is a %s in Unreal and in the row. %s"), *Name, *Type, *Row), !Title.IsEmpty() && (TEXT(" ") + Row + TEXT(" ")).Contains(TEXT(" ") + Title + (bNullable ? TEXT("? ") : TEXT(" ")) + Name + TEXT(" ")));
		++Outputs;
	}
	TestTrue(FString::Printf(TEXT("All 16 outputs, 18 inputs with their NULL ticks and 8 types: %d %d %d"), Outputs, Inputs, Kinds.Num()), Outputs == 16 && Inputs == 18 && Kinds.Num() == 8);

	// A second node goes into the graph that is open now.
	TestTrue(TEXT("The open graph is offered. ") + D.Error(), D.Click(TEXT("bpAdd")) && D.Label(TEXT("bpInto:0")).Contains(TEXT("BP_Types")) && D.Click(TEXT("bpInto:0")));
	Nodes = NodesIn(Blueprint);
	TestTrue(TEXT("Two nodes that do not cover each other. ") + D.Window().Message(), Nodes.Num() == 2 && Nodes[0]->NodePosX != Nodes[1]->NodePosX);
	TestTrue(TEXT("The name is taken"), D.Click(TEXT("bpAdd")) && D.Type(TEXT("#bpFolder"), Made.Folder) && D.Type(TEXT("#bpName"), TEXT("BP_Types")) && D.Click(TEXT("bpNew")) && D.Window().Message().Contains(TEXT("already exists")) && D.Click(TEXT("dismiss")));
	TestTrue(TEXT("Both are found. ") + D.Error(), D.Click(TEXT("bpUses")) && D.Has(TEXT("bpOpen:1")) && !D.Has(TEXT("bpOpen:2")) && D.Label(TEXT("bpOpen:0")).Contains(TEXT("BP_Types")) && D.Click(TEXT("bpOpen:0")) && Nodes.Contains(Front));

	// A changed contract is not what a Blueprint would get.
	TestTrue(TEXT("Change a pin"), D.Pick(TEXT("bp:type:small"), TEXT("Int64")));
	TestTrue(TEXT("Publish first. ") + D.Error(), D.Click(TEXT("bpAdd")) && D.Words(TEXT("modal")).Contains(TEXT("publish your changes first")) && D.Click(TEXT("dismiss")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowBlueprintEditorTest, "UnrealExtendedSQL.Window.Blueprint.UnrealEditor", ESQL::Window::PlayTests::PlayFlags)

/** The same with Unreal's own Blueprint editor, which needs a renderer. */
bool FESQLWindowBlueprintEditorTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::PlayTests;
	if (FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) { AddInfo(TEXT("Run it with a renderer.")); return true; }
	const FMade Made;
	const FProjectCopy Project;
	TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Project.Source});
	FDriver D(Project);
	D.Window().Outside.ShowNode = nullptr;
	D.Window().Outside.OpenGraphs = nullptr;
	D.Window().Query = TEXT("list_missions");
	TestTrue(TEXT("Nothing is open. ") + D.Error(), D.Click(TEXT("tab:bp")) && D.Click(TEXT("bpAdd")) && !D.Has(TEXT("bpInto:0")) && D.Type(TEXT("#bpFolder"), Made.Folder) && D.Type(TEXT("#bpName"), TEXT("BP_Open")) && D.Click(TEXT("bpNew")));
	auto* Blueprint = Made.Find(TEXT("BP_Open"));
	if (!TestTrue(TEXT("Created. ") + D.Window().Message(), NodesIn(Blueprint).Num() == 1)) return false;
	TestTrue(TEXT("Unreal has opened it"), GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(Blueprint, false) != nullptr);
	TestTrue(TEXT("Its graph takes a second node. ") + D.Error(), D.Click(TEXT("bpAdd")) && D.Label(TEXT("bpInto:0")).Contains(TEXT("BP_Open")) && D.Click(TEXT("bpInto:0")) && NodesIn(Blueprint).Num() == 2);
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo in Unreal takes it back"), NodesIn(Blueprint).Num(), 1);
	return !HasAnyErrors();
}

namespace ESQL::Window::PlayTests
{
namespace
{
	/** A running game with a host and a guest, and the window beside it. */
	struct FPlay
	{
		FMade Made;
		FProjectCopy Project;
		TUniquePtr<FDriver> D;
		TArray<FString> OldSources;
		TSharedPtr<FESQLSession> Host;
		FESQLReplica Guest;
		TSharedPtr<FESQLPolicy> Policy;
		TWeakObjectPtr<AActor> Actor;
		FString Catalog;

		FPlay() : OldSources(GetDefault<UESQLCookSettings>()->SourceDirectories) { GetMutableDefault<UESQLCookSettings>()->SourceDirectories = {Project.Source}; }
		~FPlay()
		{
			D.Reset();
			Guest.Reset();
			GetMutableDefault<UESQLCookSettings>()->SourceDirectories = OldSources;
		}

		static UWorld* World(bool bHost)
		{
			for (const auto& Context : GEngine->GetWorldContexts())
			{
				UWorld* Found = Context.WorldType == EWorldType::PIE ? Context.World() : nullptr;
				if (Found && Found->HasBegunPlay() && Found->GetGameInstance() && (Found->GetNetMode() == NM_Client) != bHost) return Found;
			}
			return nullptr;
		}

		/** The host plays the sample with its rows, its queries and a watched world. */
		bool OpenHost(FAutomationTestBase& Test)
		{
			auto& W = D->Window();
			Catalog = Project.Root / TEXT("game.db");
			const auto Data = W.Call(TEXT("policy_data"), Json({{TEXT("path"), Project.Root / TEXT("rows.db")}}));
			if (!Data || !W.Call(TEXT("export_file"), Json({{TEXT("what"), TEXT("draft_catalog")}, {TEXT("path"), Catalog}}))) return false;
			FESQLProfile Profile;
			Profile.Id = TEXT("expedition");
			Profile.CatalogPath = Catalog;
			Profile.InitialSchema = Str(*Data, TEXT("schema"));
			for (const TCHAR* Table : {TEXT("crew_state"), TEXT("pilot"), TEXT("progress"), TEXT("audit_log")}) Profile.InitialSchema += TEXT("\n") + Project.Read(FString::Printf(TEXT("seeds/%s.rows.sql"), Table));
			Profile.Resident = {{TEXT("mission"), {}, true}, {TEXT("pilot"), {}, false}, {TEXT("progress"), {}, false}, {TEXT("crew_state"), {}, false}};
			auto* Owner = World(true)->GetGameInstance()->GetSubsystem<UESQLSubsystem>();
			const auto Opened = Owner->OpenSession(Profile, Host);
			if (!Test.TestTrue(TEXT("Open the host's session. ") + Opened.Message, Opened.IsSuccess())) return false;
			const auto Loaded = Host->LoadContract(Project.Read(TEXT("queries/list_missions.sql")), Project.Read(TEXT("queries/list_missions.contract.json")));
			Test.TestTrue(TEXT("Load the query. ") + Loaded.Message, Loaded.IsSuccess());

			TArray<FString> Rules;
			for (const TCHAR* Table : {TEXT("crew_state"), TEXT("pilot"), TEXT("progress")}) Rules.Add(Project.Read(FString::Printf(TEXT("policies/%s.policy.json"), Table)));
			Policy = MakeShared<FESQLPolicy>();
			const auto Compiled = Policy->Compile(Str(*Data, TEXT("schema")), Rules);
			if (!Test.TestTrue(TEXT("Compile the rules. ") + Compiled.Message, Compiled.IsSuccess() && Guest.Open(Policy.ToSharedRef()).IsSuccess())) return false;
			World(false)->GetGameInstance()->GetSubsystem<UESQLSubsystem>()->ShowPlaySession(Guest.Session().ToSharedRef(), EESQLRole::Replica);
			return true;
		}

		/** What Bo may see goes to the guest. */
		bool Send()
		{
			TArray<FESQLTableImage> Cut;
			FESQLViewer Bo;
			Bo.Player = TEXT("bo");
			Bo.Groups.Add(TEXT("crew"), TEXT("orion"));
			for (const auto& Known : {TPair<const TCHAR*, const TCHAR*>(TEXT("ada"), TEXT("orion")), {TEXT("bo"), TEXT("orion")}, {TEXT("mina"), TEXT("zenith")}})
				Bo.OwnerGroups.Add(FESQLKey({FESQLValue::Text(Known.Key)}), {{TEXT("crew"), Known.Value}});
			FESQLProjection Rows;
			return Host->CaptureResidents({TEXT("crew_state"), TEXT("pilot"), TEXT("progress")}, Cut) && Policy->Project(Cut, Bo, Rows).IsSuccess() && Guest.Apply(Rows);
		}

		void Run(const TCHAR* Sql)
		{
			FESQLCommand Command;
			Command.Statements.AddDefaulted_GetRef().Sql = Sql;
			Host->Write(MoveTemp(Command), [](FESQLResult Result) { if (!Result.IsSuccess()) UE_LOG(LogTemp, Error, TEXT("%s"), *Result.Message); });
		}

		/** The Blueprint that the window has made, with a variable that takes the number of rows. */
		bool SpawnBlueprint(FAutomationTestBase& Test)
		{
			D->Window().Query = TEXT("list_missions");
			if (!Test.TestTrue(TEXT("Make the Blueprint. ") + D->Error(), D->Click(TEXT("tab:bp")) && D->Click(TEXT("bpAdd")) && D->Type(TEXT("#bpFolder"), Made.Folder) && D->Type(TEXT("#bpName"), TEXT("BP_Board")) && D->Click(TEXT("bpNew")))) return false;
			auto* Blueprint = Made.Find(TEXT("BP_Board"));
			const auto Nodes = NodesIn(Blueprint);
			if (!Test.TestTrue(TEXT("One node. ") + D->Window().Message(), Nodes.Num() == 1)) return false;
			FEdGraphPinType Number;
			Number.PinCategory = UEdGraphSchema_K2::PC_Int;
			FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("Found"), Number);
			FKismetEditorUtilities::CompileBlueprint(Blueprint); // The setter needs the variable in the class.
			FGraphNodeCreator<UK2Node_VariableSet> Creator(*Nodes[0]->GetGraph());
			auto* Set = Creator.CreateNode();
			Set->VariableReference.SetSelfMember(TEXT("Found"));
			Creator.Finalize();
			const auto* Schema = GetDefault<UEdGraphSchema_K2>();
			if (!Test.TestTrue(TEXT("Connect it"), Schema->TryCreateConnection(Nodes[0]->FindPinChecked(TEXT("OnSuccess")), Set->GetExecPin()) && Schema->TryCreateConnection(Nodes[0]->FindPinChecked(TEXT("RowCount")), Set->FindPinChecked(TEXT("Found"), EGPD_Input)))) return false;
			Schema->TrySetDefaultValue(*Nodes[0]->FindPinChecked(TEXT("SQLValue_in_01")), TEXT("ada"));
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
			if (!Test.TestTrue(TEXT("Compile it"), Blueprint->Status == BS_UpToDate)) return false;
			Actor = World(true)->SpawnActor<AActor>(Blueprint->GeneratedClass);
			return Test.TestTrue(TEXT("Spawn it"), Actor.IsValid());
		}

		int32 Found() const
		{
			const auto* Property = Actor.IsValid() ? FindFProperty<FIntProperty>(Actor->GetClass(), TEXT("Found")) : nullptr;
			return Property ? Property->GetPropertyValue_InContainer(Actor.Get()) : INDEX_NONE;
		}
	};

	/** One thing after another, each repeated until it is true. */
	class FPlayScript final : public IAutomationLatentCommand
	{
	public:
		using FCheck = TFunction<bool(FPlay&)>;
		FPlayScript(FAutomationTestBase& InTest, const TArray<TPair<FString, FCheck>>& InSteps) : Test(InTest), Steps(InSteps), Play(MakeUnique<FPlay>()) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (!Since) Since = Now;
			if (!Steps.IsValidIndex(At)) return Finish(Now);
			if (const auto Guest = Play->Guest.Session()) Guest->Update(); // AESQLChannel does this in a real game.
			if (Play->D) Play->D->Settle();
			if (Steps[At].Value(*Play))
			{
				// Pictures of a real game for whoever changes the design: -RenderOffScreen -ESQLOut=<folder>.
				FString Out;
				if (Play->D && FParse::Value(FCommandLine::Get(), TEXT("-ESQLOut="), Out)) Play->D->Shot(Out / FString::Printf(TEXT("live%02d.png"), At));
				++At;
				Since = Now;
				return false;
			}
			if (Now - Since < 30 && !Test.HasAnyErrors()) return false;
			Test.AddError(FString::Printf(TEXT("%s. %s | %s | %s"), *Steps[At].Key, Play->D ? *Play->D->Error() : TEXT(""), Play->D ? *Play->D->Window().Message() : TEXT(""), Play->D ? *Play->D->Words(TEXT("work")).Left(900) : TEXT("")));
			At = Steps.Num();
			Since = Now;
			return false;
		}

	private:
		FAutomationTestBase& Test;
		TArray<TPair<FString, FCheck>> Steps;
		TUniquePtr<FPlay> Play;
		double Since = 0;
		int32 At = 0;
		bool bEnding = false;

		bool Finish(double Now)
		{
			if (Play)
			{
				if (Play->Host && FPlay::World(true)) FPlay::World(true)->GetGameInstance()->GetSubsystem<UESQLSubsystem>()->CloseSession(TEXT("expedition"));
				Play->Host.Reset();
				Play.Reset();
			}
			if (!bEnding)
			{
				bEnding = true;
				if (GEditor->IsPlayingSessionInEditor()) GEditor->RequestEndPlayMap();
				else if (GEditor->IsPlaySessionRequestQueued()) GEditor->CancelRequestPlaySession();
				return false;
			}
			if (GEditor->IsPlaySessionInProgress() && Now - Since < 60) return false;
			return true;
		}
	};
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowInspectorLiveTest, "UnrealExtendedSQL.Window.Inspector.LiveGame", ESQL::Window::PlayTests::PlayFlags)

bool FESQLWindowInspectorLiveTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::PlayTests;
	if (!TestTrue(TEXT("Idle editor"), GEditor && !GEditor->IsPlaySessionInProgress())) return false;
	auto* Settings = NewObject<ULevelEditorPlaySettings>(GetTransientPackage()); // The user's settings stay untouched.
	Settings->SetPlayNetMode(EPlayNetMode::PIE_ListenServer);
	Settings->SetPlayNumberOfClients(2);
	Settings->SetRunUnderOneProcess(true);
	Settings->bLaunchSeparateServer = false;
	Settings->NewWindowWidth = 400;
	Settings->NewWindowHeight = 300;
	FRequestPlaySessionParams Params;
	Params.EditorPlaySettings = Settings;
	Params.bAllowOnlineSubsystem = false;
	Params.StartLocation = FVector::ZeroVector;
	GEditor->RequestPlaySession(Params);

	const auto Says = [](FPlay& P, const TCHAR* Area, const TCHAR* Text) { return P.D->Words(Area).Contains(Text); };
	TArray<TPair<FString, FPlayScript::FCheck>> Steps;
	const auto Step = [&Steps](const TCHAR* Name, FPlayScript::FCheck Check) { Steps.Add({Name, MoveTemp(Check)}); };

	Step(TEXT("A host and a guest are running"), [](FPlay& P) { return FPlay::World(true) && FPlay::World(false); });
	Step(TEXT("The window opens beside the game"), [Says](FPlay& P)
	{
		P.D = MakeUnique<FDriver>(P.Project);
		return P.D->Click(TEXT("tab:pie")) && Says(P, TEXT("work"), TEXT("The game has no open SQL session"));
	});
	Step(TEXT("The game opens its sessions"), [this](FPlay& P) { return P.OpenHost(*this) && P.Send(); });
	Step(TEXT("The host appears by itself"), [Says](FPlay& P) { return P.D->Has(TEXT("bind:pieLiveTable")) && Says(P, TEXT("details"), TEXT("Server")) && P.D->Find(TEXT("bind:pieSession"))->Options.Num() == 2; });
	Step(TEXT("Its tables and rows"), [Says](FPlay& P) { return P.D->Pick(TEXT("bind:pieLiveTable"), TEXT("crew_state")) && Says(P, TEXT("work"), TEXT("orion 6")); });
	Step(TEXT("Copy A"), [Says](FPlay& P) { return P.D->Click(TEXT("pieTake:a")); });
	Step(TEXT("Copy A has arrived"), [Says](FPlay& P) { return Says(P, TEXT("details"), TEXT("Server · expedition · revision")); });
	Step(TEXT("Record changes"), [Says](FPlay& P) { return P.D->Click(TEXT("pieView:changes")) && P.D->Click(TEXT("pieRecord:on")) && Says(P, TEXT("work"), TEXT("Recording. Nothing has changed yet.")) && P.D->Click(TEXT("pieView:rows")); });
	Step(TEXT("The game changes a row"), [](FPlay& P) { P.Run(TEXT("UPDATE crew_state SET wins=wins+1 WHERE crew_id='orion'")); P.Run(TEXT("DELETE FROM audit_log WHERE event_id=1")); P.Run(TEXT("UPDATE progress SET stars=0 WHERE pilot_id='ada'")); return true; });
	Step(TEXT("The window shows it by itself"), [Says](FPlay& P) { return Says(P, TEXT("work"), TEXT("orion 7")); });
	Step(TEXT("One row in full"), [Says](FPlay& P) { return P.D->Click(TEXT("row:0")) && Says(P, TEXT("details"), TEXT("wins 7")); });
	Step(TEXT("Search"), [Says](FPlay& P) { return P.D->Write(TEXT("#pieFind"), TEXT("zen")) && !Says(P, TEXT("work"), TEXT("orion 7")) && Says(P, TEXT("work"), TEXT("zenith")) && Says(P, TEXT("work.foot"), TEXT("1 row")); });
	Step(TEXT("Nothing found"), [Says](FPlay& P) { return P.D->Write(TEXT("#pieFind"), TEXT("zzz")) && Says(P, TEXT("work"), TEXT("No row holds this text.")) && P.D->Write(TEXT("#pieFind"), TEXT("")); });
	Step(TEXT("The history has old and new values"), [Says](FPlay& P) { return P.D->Click(TEXT("pieView:changes")) && Says(P, TEXT("work"), TEXT("Changed crew_state orion wins 6 → 7")); });
	Step(TEXT("Filter the history"), [Says](FPlay& P) { return P.D->Write(TEXT("#pieFilter"), TEXT("progress")) && !Says(P, TEXT("work"), TEXT("crew_state orion")) && Says(P, TEXT("work"), TEXT("progress ada")); });
	Step(TEXT("A change in detail"), [Says](FPlay& P) { return P.D->Click(TEXT("row:0")) && Says(P, TEXT("details"), TEXT("Before After")) && P.D->Write(TEXT("#pieFilter"), TEXT("")); });
	Step(TEXT("Stop and forget"), [Says](FPlay& P) { return P.D->Click(TEXT("pieRecord:off")) && P.Host->GetHistoryCapacity() == 0 && Says(P, TEXT("work"), TEXT("Record changes to see")); });

	// A Blueprint that the window has made runs the query in the game.
	Step(TEXT("A Blueprint with the query"), [this](FPlay& P) { return P.SpawnBlueprint(*this); });
	Step(TEXT("It has its rows"), [](FPlay& P) { return P.Found() == 16; });
	Step(TEXT("The costs name the query"), [Says](FPlay& P) { return P.D->Click(TEXT("tab:pie")) && P.D->Click(TEXT("pieView:costs")) && Says(P, TEXT("work"), TEXT("list_missions 1")); });

	// Two copies of the same session.
	Step(TEXT("Copy B"), [](FPlay& P) { return P.D->Click(TEXT("pieDiff")) && P.D->Click(TEXT("pieTake:b")); });
	Step(TEXT("What changed since A"), [Says](FPlay& P) { return P.D->Has(TEXT("pieTable:crew_state")) && P.D->Click(TEXT("pieTable:crew_state")) && Says(P, TEXT("work"), TEXT("Changed orion wins 6 → 7")) && Says(P, TEXT("work"), TEXT("audit_log 3 2 0 1 0 Different")); });

	// The guest has only what the rules allow.
	Step(TEXT("The guest"), [Says](FPlay& P) { return P.D->Click(TEXT("pieLive")) && P.D->Pick(TEXT("bind:pieSession"), TEXT("Client 1 · replica")) && P.D->Click(TEXT("pieView:rows")); });
	Step(TEXT("The guest's rows"), [Says](FPlay& P)
	{
		const auto Table = P.D->Find(TEXT("bind:pieLiveTable"));
		return Table && !Table->Options.ContainsByPredicate([](const auto& Item) { return Item.Key == TEXT("audit_log"); }) && P.D->Pick(TEXT("bind:pieLiveTable"), TEXT("progress")) && Says(P, TEXT("work"), TEXT("bo")) && !Says(P, TEXT("work"), TEXT("ada"));
	});

	// New values from the draft, while the game runs.
	Step(TEXT("Edit a reward and apply the draft"), [](FPlay& P)
	{
		const auto Key = FCells{MakeShared<FJsonValueObject>(Cell(TEXT("text"), TEXT("beacon")))};
		P.D->Window().Call(TEXT("row_apply"), Json({{TEXT("table"), TEXT("mission")}, {TEXT("op"), TEXT("update")}, {TEXT("key"), Key}, {TEXT("values"), Json({{TEXT("reward"), Cell(TEXT("integer"), TEXT("4321"))}})}}));
		return P.D->Pick(TEXT("bind:pieSession"), TEXT("Server · expedition")) && P.D->Click(TEXT("pieApply")) && P.D->Click(TEXT("pieApplyDraft"));
	});
	Step(TEXT("The game plays with it"), [Says](FPlay& P) { return P.D->Window().Message().Contains(TEXT("Server now plays with the current draft.")); });
	Step(TEXT("The inspector shows it"), [Says](FPlay& P) { return P.D->Pick(TEXT("bind:pieLiveTable"), TEXT("mission")) && P.D->Write(TEXT("#pieFind"), TEXT("4321")) && Says(P, TEXT("work"), TEXT("beacon")) && Says(P, TEXT("details"), TEXT("Replaced 1 time")); });
	Step(TEXT("Another schema is refused"), [](FPlay& P)
	{
		const FString Other = P.Project.Root / TEXT("rows.db");
		P.D->Window().Outside.PickFile = [Other](const FString&, const FString&, const FString&, FString& Path) { Path = Other; return true; };
		return P.D->Write(TEXT("#pieFind"), TEXT("")) && P.D->Click(TEXT("pieApply")) && P.D->Click(TEXT("pieApplyFile"));
	});
	Step(TEXT("With a reason"), [](FPlay& P) { return P.D->Window().Message().Contains(TEXT("Reopen to change schema")); });

	Step(TEXT("The session ends"), [Says](FPlay& P)
	{
		FPlay::World(true)->GetGameInstance()->GetSubsystem<UESQLSubsystem>()->CloseSession(TEXT("expedition"));
		P.Host.Reset();
		return true;
	});
	Step(TEXT("The window goes to the guest, the copies stay"), [Says](FPlay& P) { return Says(P, TEXT("details"), TEXT("Client 1")) && Says(P, TEXT("details"), TEXT("A Server · expedition")); });
	ADD_LATENT_AUTOMATION_COMMAND(FPlayScript(*this, Steps));
	return true;
}

#endif
