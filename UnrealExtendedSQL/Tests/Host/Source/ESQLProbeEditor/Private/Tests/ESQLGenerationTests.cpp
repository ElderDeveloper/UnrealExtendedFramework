// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLGeneratedProbe.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLCodegen.h"
#include "ESQLCook.h"
#include "ESQLExpedition.h"
#include "ESQLSubsystem.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/GameInstance.h"
#include "K2Node_CallFunction.h"
#include "K2Node_ESQLContract.h"
#include "K2Node_Event.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/Package.h"

#if __has_include("../../../ESQLProbe/GeneratedExpedition.h")
#include "../../../ESQLProbe/GeneratedExpedition.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLGenerationTest, "UnrealExtendedSQL.Editor.ContractGeneration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLGenerationTest::RunTest(const FString&)
{
	auto* Settings = GetMutableDefault<UESQLCookSettings>();
	TGuardValue<TArray<FString>> Restore(Settings->SourceDirectories, TArray<FString>{TEXT("Database/Expedition")});
	FString Error, Source;
	if (!UESQLCodegen::PreviewSQLHeader(TEXT("expedition"), TEXT("GeneratedExpedition"), Source, Error))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("Typed native read/write bindings"), Source.Contains(TEXT("Input_minimum")) &&
		Source.Contains(TEXT("Field_credits")) && Source.Contains(TEXT("WriteNamed")) && Source.Contains(TEXT("bNull_score")));
	TestFalse(TEXT("Unsafe header name"), UESQLCodegen::PreviewSQLHeader(TEXT("expedition"), TEXT("../evil"), Source, Error));
	TArray<ESQL::Bindings::FEntry> Entries;
	if (!ESQL::Bindings::Discover(Entries, Error)) { AddError(Error); return false; }
	const auto* Read = Entries.FindByPredicate([](const auto& Entry){ return Entry.Shape.Id == TEXT("list_missions"); });
	if (!TestNotNull(TEXT("Source contract"), Read)) return false;
	FESQLMappingOptions Map;
	TestTrue(TEXT("Matching user struct"), UESQLCodegen::CheckSQLStruct(TEXT("expedition"), TEXT("list_missions"),
		FESQLProbeMission::StaticStruct(), false, Map, Error));
	Map.Fields.Add(TEXT("Title"), TEXT("out_03"));
	TestFalse(TEXT("Incompatible struct type"), UESQLCodegen::CheckSQLStruct(TEXT("expedition"), TEXT("list_missions"),
		FESQLProbeMission::StaticStruct(), false, Map, Error));
	const auto* Write = Entries.FindByPredicate([](const auto& Entry){ return Entry.Shape.Id == TEXT("buy_perk"); });
	if (!TestNotNull(TEXT("Write contract"), Write)) return false;
	const FString Name = TEXT("BP_GeneratedSQL_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*(TEXT("/Temp/") + Name));
	Package->SetFlags(RF_Transient);
	UBlueprint* BP = FKismetEditorUtilities::CreateBlueprint(UESQLGeneratedProbe::StaticClass(), Package, *Name,
		BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	if (!TestNotNull(TEXT("Blueprint"), BP)) return false;
	BP->SetFlags(RF_Transient);
	ON_SCOPE_EXIT { BP->ClearFlags(RF_Standalone); Package->SetDirtyFlag(false); };
	auto* Graph = FBlueprintEditorUtils::FindEventGraph(BP);
	if (!TestNotNull(TEXT("Generated graph"), Graph)) return false;
	const auto* Schema = GetDefault<UEdGraphSchema_K2>();
	FGraphNodeCreator<UK2Node_Event> EventCreator(*Graph);
	auto* Fetch = EventCreator.CreateNode();
	Fetch->EventReference.SetExternalMember(TEXT("Fetch"), UESQLGeneratedProbe::StaticClass());
	Fetch->bOverrideFunction = true;
	EventCreator.Finalize();
	FGraphNodeCreator<UK2Node_ESQLContract> Reader(*Graph);
	auto* Query = Reader.CreateNode();
	Query->Configure(*Read);
	Reader.Finalize();
	FGraphNodeCreator<UK2Node_CallFunction> Sink(*Graph);
	auto* Reply = Sink.CreateNode();
	Reply->SetFromFunction(UESQLGeneratedProbe::StaticClass()->FindFunctionByName(TEXT("Receive")));
	Sink.Finalize();
	auto Link = [this, Schema](UK2Node* A, FName Out, UK2Node* B, FName In)
	{
		auto* From = A->FindPin(Out, EGPD_Output);
		auto* To = B->FindPin(In, EGPD_Input);
		return TestTrue(FString(TEXT("Connect ")) + Out.ToString(), From && To && Schema->TryCreateConnection(From, To));
	};
	if (!Link(Fetch, UEdGraphSchema_K2::PN_Then, Query, UEdGraphSchema_K2::PN_Execute) ||
		!Link(Fetch, TEXT("Minimum"), Query, TEXT("SQLValue_in_01")) ||
		!Link(Query, TEXT("OnSuccess"), Reply, UEdGraphSchema_K2::PN_Execute) ||
		!Link(Query, TEXT("SQLValue_out_02"), Reply, TEXT("Titles")) ||
		!Link(Query, TEXT("SQLValue_out_03"), Reply, TEXT("Credits")) ||
		!Link(Query, TEXT("RowCount"), Reply, TEXT("Count"))) return false;
	FGraphNodeCreator<UK2Node_Event> GrantCreator(*Graph);
	auto* Grant = GrantCreator.CreateNode();
	Grant->EventReference.SetExternalMember(TEXT("Grant"), UESQLGeneratedProbe::StaticClass());
	Grant->bOverrideFunction = true;
	GrantCreator.Finalize();
	FGraphNodeCreator<UK2Node_ESQLContract> Writer(*Graph);
	auto* Purchase = Writer.CreateNode();
	Purchase->Configure(*Write);
	Writer.Finalize();
	FGraphNodeCreator<UK2Node_CallFunction> Confirmation(*Graph);
	auto* Confirm = Confirmation.CreateNode();
	Confirm->SetFromFunction(UESQLGeneratedProbe::StaticClass()->FindFunctionByName(TEXT("Confirm")));
	Confirmation.Finalize();
	if (!Link(Grant, UEdGraphSchema_K2::PN_Then, Purchase, UEdGraphSchema_K2::PN_Execute) ||
		!Link(Grant, TEXT("Perk"), Purchase, TEXT("SQLValue_in_01")) ||
		!Link(Purchase, TEXT("OnSuccess"), Confirm, UEdGraphSchema_K2::PN_Execute) ||
		!Link(Purchase, TEXT("Changes"), Confirm, TEXT("Changes"))) return false;
	TArray<FString> Errors, Notes;
	TestTrue(TEXT("Audit generated graph"), UESQLCodegen::CheckSQLBlueprint(BP, Errors, Notes));
	auto Broken = *Read;
	Broken.Shape.Fields[0].Type = TEXT("bool");
	TestFalse(TEXT("Reject incompatible type"), Query->CheckBinding({Broken}, Error));
	TestFalse(TEXT("Reject removed contract"), Query->CheckBinding({}, Error));
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	FKismetEditorUtilities::CompileBlueprint(BP, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipFiBSearchMetaUpdate);
	if (!TestTrue(TEXT("Compile generated contract"), BP->Status == BS_UpToDate && BP->GeneratedClass)) return false;

	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	FESQLProfile Profile;
	Profile.Id = TEXT("expedition");
	Profile.InitialSchema = TEXT("CREATE TABLE test(id TEXT PRIMARY KEY) STRICT;");
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Install typed query"), Owner && Owner->OpenSession(Profile, Session).IsSuccess() &&
		Session->LoadContract(TEXT("INSERT INTO test VALUES (:perk_id); INSERT INTO test VALUES ('other');"), Write->Json).IsSuccess() &&
		Session->LoadContract(TEXT("SELECT 'demo' AS mission_id,'Example' AS title,:minimum AS credits"), Read->Json).IsSuccess())) return false;
	auto* Instance = NewObject<UESQLGeneratedProbe>(Game.Get(), BP->GeneratedClass);
	Instance->Fetch(27);
	Instance->Grant(TEXT("map"));
#if __has_include("../../../ESQLProbe/GeneratedExpedition.h")
	FGeneratedExpedition_list_missions_Args Request;
	Request.Input_minimum = 42;
	const auto Received = MakeShared<bool>(false);
	Request.Run(*Session, [Received](FESQLResult Result, TArray<FGeneratedExpedition_list_missions_Row> Rows)
	{
		*Received = Result.IsSuccess() && Rows.Num() == 1 && Rows[0].Field_credits == 42 && Rows[0].Field_title == TEXT("Example");
	});
#endif
	const double Deadline = FPlatformTime::Seconds() + 5;
	while (Session->NumPending() && FPlatformTime::Seconds() < Deadline)
	{
		Session->Update();
		FPlatformProcess::SleepNoStats(.001f);
	}
#if __has_include("../../../ESQLProbe/GeneratedExpedition.h")
	TestTrue(TEXT("Generated native function receives typed fields"), *Received);
	AddInfo(TEXT("GeneratedExpedition.h exercised in native code."));
#endif
	return TestTrue(TEXT("Typed Blueprint VM output"), Instance->bReceived && Instance->bGranted);
}
#endif
