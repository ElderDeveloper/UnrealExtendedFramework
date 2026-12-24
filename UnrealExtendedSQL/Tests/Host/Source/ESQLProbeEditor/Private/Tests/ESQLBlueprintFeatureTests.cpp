// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLAssets.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLWatch.h"
#include "ESQLPages.h"
#include "ESQLReceipt.h"
#include "ESQLMapping.h"
#include "ESQLMappingProbe.h"
#include "ESQLCheckpoints.h"
#include "ESQLEvents.h"
#include "ESQLCounter.h"
#include "ESQLJobs.h"
#include "ESQLWrites.h"
#include "ESQLSubsystem.h"
#include "Testing/EFTestHelpers.h"
#include "Engine/GameInstance.h"
#include "ESQLSettings.h"
#include "ESQLText.h"
#include "ESQLPersistence.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GameFramework/GameModeBase.h"
#include "K2Node_AsyncAction.h"
#include "K2Node_BreakStruct.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Event.h"
#include "K2Node_GetArrayItem.h"
#include "K2Node_MakeArray.h"
#include "K2Node_MakeStruct.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLBlueprintFeatures, "UnrealExtendedSQL.Editor.BlueprintFeatures",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLBlueprintFeatures::RunTest(const FString&)
{
	const FString Name = TEXT("BP_SQL_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*(TEXT("/Temp/") + Name));
	Package->SetFlags(RF_Transient);
	UBlueprint* BP = FKismetEditorUtilities::CreateBlueprint(AGameModeBase::StaticClass(), Package, *Name,
		BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	if (!TestNotNull(TEXT("Transient feature Blueprint"), BP)) return false;
	BP->SetFlags(RF_Transient);
	ON_SCOPE_EXIT { BP->ClearFlags(RF_Standalone); Package->SetDirtyFlag(false); };
	UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(BP);
	if (!TestNotNull(TEXT("Event graph"), Graph)) return false;
	const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
	auto Call = [Graph](UClass* Owner, FName Function)
	{
		FGraphNodeCreator<UK2Node_CallFunction> Creator(*Graph);
		auto* Created = Creator.CreateNode();
		Created->SetFromFunction(Owner->FindFunctionByName(Function));
		Creator.Finalize();
		return Created;
	};
	auto Async = [Graph](UClass* Owner, FName Function)
	{
		FGraphNodeCreator<UK2Node_AsyncAction> Creator(*Graph);
		auto* Created = Creator.CreateNode();
		Created->InitializeProxyFromFunction(Owner->FindFunctionByName(Function));
		Creator.Finalize();
		return Created;
	};
	auto Link = [this, Schema](UK2Node* A, FName Output, UK2Node* B, FName Input)
	{
		UEdGraphPin* From = A->FindPin(Output, EGPD_Output);
		UEdGraphPin* To = B->FindPin(Input, EGPD_Input);
		return TestTrue(*FString::Printf(TEXT("Connect %s.%s to %s.%s"), *A->GetName(), *Output.ToString(),
			*B->GetName(), *Input.ToString()), From && To && Schema->TryCreateConnection(From, To));
	};
	auto Exec = [&](UK2Node* A, UK2Node* B, FName Output = UEdGraphSchema_K2::PN_Then)
	{
		return Link(A, Output, B, UEdGraphSchema_K2::PN_Execute);
	};
	auto Set = [this, Schema](UK2Node* N, FName Input, const TCHAR* Value)
	{
		auto* Pin = N->FindPin(Input, EGPD_Input);
		if (!TestNotNull(*Input.ToString(), Pin)) return false;
		Schema->TrySetDefaultValue(*Pin, Value);
		return TestTrue(*Input.ToString(), Pin->DefaultValue.Equals(Value));
	};
	auto ArrayOf = [this](UK2Node* N, FName Output, UScriptStruct* Expected)
	{
		auto* Pin = N->FindPin(Output, EGPD_Output);
		return TestTrue(*Output.ToString(), Pin && Pin->PinType.IsArray() && Pin->PinType.PinSubCategoryObject == Expected);
	};

	FGraphNodeCreator<UK2Node_Event> BeginCreator(*Graph);
	auto* Begin = BeginCreator.CreateNode();
	Begin->EventReference.SetExternalMember(TEXT("ReceiveBeginPlay"), AActor::StaticClass());
	Begin->bOverrideFunction = true;
	BeginCreator.Finalize();
	auto* History = UESQLHistoryLibrary::StaticClass();
	auto* Enable = Call(History, GET_FUNCTION_NAME_CHECKED(UESQLHistoryLibrary, SetCapacity));
	auto* Recent = Call(History, GET_FUNCTION_NAME_CHECKED(UESQLHistoryLibrary, GetHistory));
	auto* Clear = Call(History, GET_FUNCTION_NAME_CHECKED(UESQLHistoryLibrary, ClearHistory));
	auto* Columns = Call(History, GET_FUNCTION_NAME_CHECKED(UESQLHistoryLibrary, GetColumns));
	auto* All = Async(UESQLWatch::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLWatch, WatchAll));
	auto* Table = Async(UESQLWatch::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLWatch, WatchTable));
	auto* Row = Async(UESQLWatch::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLWatch, WatchRow));
	auto* List = Async(UESQLWatch::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLWatch, WatchList));
	auto* Query = Async(UESQLWatchQuery::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLWatchQuery, WatchNamed));
	auto* Command = Async(UESQLExecute::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLExecute, ExecuteNamed));
	auto* Lookup = Call(UESQLRead::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLRead, FindResident));
	auto* Icon = Call(UESQLRead::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLRead, ReadField));
	auto* Lane = Call(UESQLRead::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLRead, ReadField));
	auto* Single = Async(UESQLLoadAssets::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLLoadAssets, LoadAsset));
	auto* Batch = Async(UESQLLoadAssets::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLLoadAssets, LoadColumn));
	UK2Node* ProfileNodes[] = { Enable, Recent, Clear, Columns, All, Table, Row, List, Query, Lookup, Command };
	for (auto* N : ProfileNodes)
		if (!Set(N, TEXT("ProfileId"), TEXT("expedition"))) return false;
	for (auto* N : {All, Table, Row, List})
		if (!ArrayOf(N, TEXT("Changes"), FESQLChange::StaticStruct()) ||
			!TestNotNull(TEXT("Failure pin"), N->FindPin(TEXT("OnFailure"), EGPD_Output))) return false;
	const FName Return = UEdGraphSchema_K2::PN_ReturnValue;
	if (!ArrayOf(Recent, Return, FESQLHistoryEntry::StaticStruct()) ||
		!ArrayOf(Query, TEXT("Rows"), FESQLRecord::StaticStruct()) ||
		!ArrayOf(Batch, TEXT("Assets"), FESQLLoadedAsset::StaticStruct()) ||
		!ArrayOf(Single, TEXT("Assets"), FESQLLoadedAsset::StaticStruct())) return false;

	// Watch the first changed key and its current list, then load its icon when the row changes.
	FGraphNodeCreator<UK2Node_GetArrayItem> FirstCreator(*Graph);
	auto* First = FirstCreator.CreateNode();
	FirstCreator.Finalize();
	FGraphNodeCreator<UK2Node_BreakStruct> BreakCreator(*Graph);
	auto* Change = BreakCreator.CreateNode();
	Change->StructType = FESQLChange::StaticStruct();
	BreakCreator.Finalize();
	if (!Exec(Begin, Enable) || !Exec(Enable, All) || !Set(All, TEXT("bTriggerOnce"), TEXT("true")) ||
		!Exec(All, Recent, TEXT("OnChanged")) || !Exec(Recent, Row) || !Exec(Row, List) ||
		!Link(All, TEXT("Changes"), First, TEXT("Array")) ||
		!Link(First, TEXT("Output"), Change, FESQLChange::StaticStruct()->GetFName())) return false;
	UK2Node* TableNodes[] = { Recent, Row, List, Lookup };
	for (auto* N : TableNodes)
		if (!Link(Change, TEXT("Table"), N, TEXT("Table"))) return false;
	if (!Link(Change, TEXT("Key"), Row, TEXT("Key")) || !Link(Change, TEXT("Key"), Lookup, TEXT("Key")) ||
		!Set(List, TEXT("Column"), TEXT("lane")) || !Set(Lane, TEXT("PinId"), TEXT("lane")) ||
		!Link(Lookup, TEXT("Row"), Lane, TEXT("Row")) || !Link(Lane, TEXT("Value"), List, TEXT("Value")) ||
		!Exec(List, Clear, TEXT("OnChanged")) || !Exec(Row, Single, TEXT("OnChanged")) ||
		!Set(Icon, TEXT("PinId"), TEXT("icon")) || !Link(Lookup, TEXT("Row"), Icon, TEXT("Row")) ||
		!Link(Icon, TEXT("Value"), Single, TEXT("Value"))) return false;

	// Show a column name for a table event. Route every refreshed query result into a batch load.
	FGraphNodeCreator<UK2Node_GetArrayItem> NameCreator(*Graph);
	auto* Column = NameCreator.CreateNode();
	NameCreator.Finalize();
	auto* Print = Call(UKismetSystemLibrary::StaticClass(), TEXT("PrintString"));
	if (!Exec(All, Table) || !Set(Table, TEXT("Table"), TEXT("progress")) ||
		!Exec(Table, Print, TEXT("OnChanged")) || !Set(Columns, TEXT("Table"), TEXT("progress")) ||
		!Link(Columns, Return, Column, TEXT("Array")) || !Link(Column, TEXT("Output"), Print, TEXT("InString")) ||
		!Exec(Table, Query) || !Set(Query, TEXT("Query"), TEXT("list_icons")) ||
		!Exec(Query, Batch, TEXT("OnResults")) || !Set(Batch, TEXT("FieldId"), TEXT("icon")) ||
		!Link(Query, TEXT("Rows"), Batch, TEXT("Rows")) ||
		!Exec(Query, Command) || !Set(Command, TEXT("Command"), TEXT("gain"))) return false;

	auto* Atomic = Async(UESQLExecute::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLExecute, ExecuteBatch));
	FGraphNodeCreator<UK2Node_MakeArray> ArrayCreator(*Graph);
	auto* Commands = ArrayCreator.CreateNode();
	ArrayCreator.Finalize();
	auto* Values = Call(UESQLSettings::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLSettings, GetSQLConfigByPrefix));
	auto* Defaults = Async(UESQLExecute::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLExecute, ApplyDefaults));
	auto* Setting = Async(UESQLWatch::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLWatch, WatchConfig));
	auto* Stream = Async(UESQLConsumeEvents::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLConsumeEvents, ConsumeEvents));
	auto* Confirm = Call(UESQLConsumeEvents::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLConsumeEvents, ConfirmSQLPage));
	auto* Localized = Call(UESQLText::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLText, SerializeSQLText));
	auto* Write = Async(UESQLExecute::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLExecute, SetConfig));
	auto* Reset = Async(UESQLExecute::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLExecute, ResetConfig));
	auto* Archive = Call(UESQLPersistenceLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLPersistenceLibrary, CheckSQLSaveArchive));
	auto Make = [Graph](UScriptStruct* Struct)
	{
		FGraphNodeCreator<UK2Node_MakeStruct> Creator(*Graph);
		auto* Node = Creator.CreateNode();
		Node->StructType = Struct;
		Creator.Finalize();
		return Node;
	};
	auto* Opts = Make(FESQLEventOptions::StaticStruct());
	auto* Plan = Make(FESQLWorldPlan::StaticStruct());
	auto* SourceText = Call(UESQLText::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLText, ReadSQLText));
	if (!Link(Opts, FESQLEventOptions::StaticStruct()->GetFName(), Stream, TEXT("Options")) ||
		!Link(Plan, FESQLWorldPlan::StaticStruct()->GetFName(), Archive, TEXT("Plan")) ||
		!Link(Icon, TEXT("Value"), SourceText, TEXT("Value")) ||
		!Link(SourceText, TEXT("Text"), Localized, TEXT("Text"))) return false;
	if (!Exec(Command, Atomic, TEXT("OnSuccess")) || !Link(Commands, TEXT("Array"), Atomic, TEXT("Commands")) ||
		!Exec(Atomic, Defaults, TEXT("OnSuccess")) || !Link(Values, Return, Defaults, TEXT("Defaults")) ||
		!Exec(Defaults, Setting, TEXT("OnSuccess")) || !Exec(Setting, Stream) ||
		!ArrayOf(Stream, TEXT("Records"), FESQLRecord::StaticStruct()) ||
		!Exec(Stream, Confirm, TEXT("OnEvents")) || !Link(Stream, TEXT("ThroughId"), Confirm, TEXT("ThroughId")) ||
		!Link(Stream, TEXT("AsyncTaskProxy"), Confirm, UEdGraphSchema_K2::PN_Self) ||
		!Exec(Stream, Write, TEXT("OnConfirmed")) || !Link(Localized, Return, Write, TEXT("Value")) ||
		!Exec(Write, Reset, TEXT("OnSuccess")) || !Exec(Reset, Archive, TEXT("OnSuccess")) ||
		!ArrayOf(Archive, TEXT("Checks"), FESQLSaveCheck::StaticStruct())) return false;

	auto* Caches = Call(UESQLCacheLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLCacheLibrary, ConfigureSQLCaches));
	auto* Cached = Async(UESQLRead::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLRead, ReadCached));
	auto* Map = Call(UESQLMapping::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLMapping, MapSQLRow));
	auto* MapMany = Call(UESQLMapping::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLMapping, MapSQLRows));
	auto* Bind = Call(UESQLMapping::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLMapping, BindSQLStruct));
	auto* Options = Make(FESQLMappingOptions::StaticStruct());
	auto* Inputs = Make(FESQLNamedCommand::StaticStruct());
	auto* RunBatch = Async(UESQLExecute::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLExecute, ExecuteBatch));
	auto* Saves = Call(UESQLCheckpointSubsystem::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLCheckpointSubsystem, ListSQLSaveSlots));
	for (auto* Node : {Map, MapMany, Bind})
		if (!Link(Options, FESQLMappingOptions::StaticStruct()->GetFName(), Node, TEXT("Options"))) return false;
	if (!Exec(Archive, Caches) || !Exec(Caches, Map) || !Exec(Map, Bind) || !Exec(Bind, Cached) ||
		!Link(Lookup, TEXT("Row"), Map, TEXT("Row")) ||
		!Link(Map, TEXT("OutStruct"), Cached, TEXT("Options")) ||
		!Link(Inputs, FESQLNamedCommand::StaticStruct()->GetFName(), Bind, TEXT("Struct")) ||
		!Link(Bind, TEXT("Inputs"), Cached, TEXT("Inputs")) ||
		!Exec(Cached, MapMany, TEXT("OnSuccess")) || !Link(Cached, TEXT("Rows"), MapMany, TEXT("Rows")) ||
		!Exec(MapMany, RunBatch) || !Link(MapMany, TEXT("OutStructs"), RunBatch, TEXT("Commands")) ||
		!Exec(RunBatch, Saves, TEXT("OnSuccess")) || !Link(Plan, FESQLWorldPlan::StaticStruct()->GetFName(), Saves, TEXT("Plan")) ||
		!ArrayOf(Saves, TEXT("Saves"), FESQLSaveInfo::StaticStruct())) return false;

	auto* Mutate = Async(UESQLMutation::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLMutation, Transaction));
	auto* Frame = Async(UESQLMutation::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLMutation, JoinFrame));
	auto* Patch = Async(UESQLMutation::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLMutation, PatchJSON));
	auto* Trace = Call(UESQLFrameWriter::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLFrameWriter, SetSQLProfiling));
	auto* Count = Async(UESQLCountEvents::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLCountEvents, CountEvents));
	auto* Jobs = Async(UESQLJobQueue::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLJobQueue, RunQueue));
	auto* Enqueue = Call(UESQLJobQueue::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLJobQueue, EnqueueSQLJob));
	auto* Budget = Call(UESQLCacheLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLCacheLibrary, SetSQLDeliveryBudget));
	auto* Pages = Async(UESQLReadPages::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLReadPages, ReadPages));
	auto* Receipt = Async(UESQLReceipt::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLReceipt, ExecuteOnce));
	auto* Scope = Call(UESQLSubsystem::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLSubsystem, GetSQLReceiptScope));
	auto* Identity = Make(FESQLReceiptRequest::StaticStruct());
	if (!Exec(Saves, Budget) || !Exec(Budget, Pages) || !Exec(Pages, Receipt, TEXT("OnCompleted")) ||
		!Link(Make(FESQLPageOptions::StaticStruct()), FESQLPageOptions::StaticStruct()->GetFName(), Pages, TEXT("Options")) ||
		!Link(Scope, TEXT("WorldId"), Identity, TEXT("WorldId")) || !Link(Scope, TEXT("Epoch"), Identity, TEXT("Epoch")) ||
		!Link(Identity, FESQLReceiptRequest::StaticStruct()->GetFName(), Receipt, TEXT("Request")) ||
		!Link(Commands, TEXT("Array"), Receipt, TEXT("Commands")) || !Exec(Receipt, Trace, TEXT("OnSuccess")) ||
		!ArrayOf(Pages, TEXT("Rows"), FESQLRecord::StaticStruct()) || !ArrayOf(Receipt, TEXT("Rows"), FESQLRecord::StaticStruct()) ||
		!Exec(Trace, Mutate) || !Link(Commands, TEXT("Array"), Mutate, TEXT("Commands")) ||
		!ArrayOf(Mutate, TEXT("Rows"), FESQLRecord::StaticStruct()) || !Exec(Mutate, Frame, TEXT("OnSuccess")) ||
		!Link(Commands, TEXT("Array"), Frame, TEXT("Commands")) || !Exec(Frame, Patch, TEXT("OnSuccess")) ||
		!Link(Make(FESQLKey::StaticStruct()), FESQLKey::StaticStruct()->GetFName(), Patch, TEXT("Key")) ||
		!Exec(Patch, Count, TEXT("OnSuccess")) || !Exec(Count, Jobs, TEXT("OnMilestone")) ||
		!Link(Make(FESQLCounterOptions::StaticStruct()), FESQLCounterOptions::StaticStruct()->GetFName(), Count, TEXT("Options")) ||
		!Link(Make(FESQLQueueOptions::StaticStruct()), FESQLQueueOptions::StaticStruct()->GetFName(), Jobs, TEXT("Options")) ||
		!Exec(Jobs, Enqueue) || !Link(Jobs, TEXT("AsyncTaskProxy"), Enqueue, UEdGraphSchema_K2::PN_Self)) return false;

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	FKismetEditorUtilities::CompileBlueprint(BP, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipFiBSearchMetaUpdate);
	if (!TestTrue(TEXT("Compiled all SQL nodes"), BP->Status == BS_UpToDate && BP->GeneratedClass)) return false;

	// Execute the wildcard thunks in the Blueprint VM with concrete single and array outputs.
	UBlueprint* Fixture = FKismetEditorUtilities::CreateBlueprint(UESQLMappingProbe::StaticClass(), Package, *(Name + TEXT("_Map")),
		BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	if (!TestNotNull(TEXT("Mapping Blueprint"), Fixture)) return false;
	Fixture->SetFlags(RF_Transient);
	ON_SCOPE_EXIT { Fixture->ClearFlags(RF_Standalone); };
	UEdGraph* VM = FBlueprintEditorUtils::FindEventGraph(Fixture);
	if (!TestNotNull(TEXT("Mapping graph"), VM)) return false;
	FGraphNodeCreator<UK2Node_Event> EventCreator(*VM);
	auto* Event = EventCreator.CreateNode();
	Event->EventReference.SetExternalMember(TEXT("MapRecords"), UESQLMappingProbe::StaticClass());
	Event->bOverrideFunction = true;
	EventCreator.Finalize();
	auto Method = [VM](UClass* Owner, FName Function)
	{
		FGraphNodeCreator<UK2Node_CallFunction> Creator(*VM);
		auto* Node = Creator.CreateNode();
		Node->SetFromFunction(Owner->FindFunctionByName(Function));
		Creator.Finalize();
		return Node;
	};
	auto* One = Method(UESQLMapping::StaticClass(), TEXT("MapSQLRow"));
	auto* Many = Method(UESQLMapping::StaticClass(), TEXT("MapSQLRows"));
	auto* BindOne = Method(UESQLMapping::StaticClass(), TEXT("BindSQLStruct"));
	auto* Receive = Method(UESQLMappingProbe::StaticClass(), TEXT("ReceiveRecords"));
	if (!Exec(Event, One) || !Exec(One, Many) || !Exec(Many, BindOne) || !Exec(BindOne, Receive) ||
		!Link(Event, TEXT("One"), One, TEXT("Row")) || !Link(Event, TEXT("Many"), Many, TEXT("Rows")) ||
		!Link(One, TEXT("OutStruct"), Receive, TEXT("Mission")) || !Link(Many, TEXT("OutStructs"), Receive, TEXT("Missions")) ||
		!Link(One, TEXT("OutStruct"), BindOne, TEXT("Struct")) || !Link(BindOne, TEXT("Inputs"), Receive, TEXT("Inputs"))) return false;
	FGraphNodeCreator<UK2Node_Event> AwardCreator(*VM);
	auto* Award = AwardCreator.CreateNode();
	Award->EventReference.SetExternalMember(TEXT("Award"), UESQLMappingProbe::StaticClass());
	Award->bOverrideFunction = true;
	AwardCreator.Finalize();
	FGraphNodeCreator<UK2Node_AsyncAction> AwardNodeCreator(*VM);
	auto* AwardNode = AwardNodeCreator.CreateNode();
	AwardNode->InitializeProxyFromFunction(UESQLMutation::StaticClass()->FindFunctionByName(TEXT("Transaction")));
	AwardNodeCreator.Finalize();
	auto* AwardReply = Method(UESQLMappingProbe::StaticClass(), TEXT("ReceiveAward"));
	if (!Exec(Award, AwardNode) || !Set(AwardNode, TEXT("ProfileId"), TEXT("vm_world")) ||
		!Link(Award, TEXT("Commands"), AwardNode, TEXT("Commands")) || !Exec(AwardNode, AwardReply, TEXT("OnSuccess")) ||
		!Link(AwardNode, TEXT("Rows"), AwardReply, TEXT("Rows")) || !Link(AwardNode, TEXT("Changes"), AwardReply, TEXT("Changes"))) return false;
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Fixture);
	FKismetEditorUtilities::CompileBlueprint(Fixture, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipFiBSearchMetaUpdate);
	if (!TestTrue(TEXT("Compiled mapping graph"), Fixture->Status == BS_UpToDate && Fixture->GeneratedClass)) return false;
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	FESQLProfile Profile;
	Profile.Id = TEXT("vm_world");
	Profile.InitialSchema = TEXT("CREATE TABLE reward(id INTEGER PRIMARY KEY) STRICT;");
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Blueprint world"), Owner && Owner->OpenSession(Profile, Session).IsSuccess() &&
		Session->LoadContract(TEXT("INSERT INTO reward(id) VALUES(27) RETURNING id"),
			TEXT(R"({"id":"award","version":1,"mode":"write","parameters":[],"expect_rows":[1],"cardinality":"one",
				"columns":[{"id":"new_id","alias":"id","type":"int64"}]})")).IsSuccess())) return false;
	auto* Instance = NewObject<UESQLMappingProbe>(Game.Get(), Fixture->GeneratedClass);
	FESQLRecord Sample;
	Sample.PinIds = {TEXT("mission_id"), TEXT("title"), TEXT("credits")};
	Sample.Values = {FESQLValue::Text(TEXT("test")), FESQLValue::Text(TEXT("Probe")), FESQLValue::Integer(17)};
	Instance->MapRecords(Sample, {Sample, Sample});
	FESQLNamedCommand AwardCall;
	AwardCall.Command = TEXT("award");
	Instance->Award({AwardCall});
	const double Deadline = FPlatformTime::Seconds() + 5;
	while (Session->NumPending() && FPlatformTime::Seconds() < Deadline)
	{
		Session->Update();
		FPlatformProcess::SleepNoStats(.001f);
	}
	TestTrue(TEXT("Blueprint VM received committed RETURNING row"), Instance->bAwarded);
	return TestTrue(TEXT("Blueprint VM round trip"), Instance->bCorrect);
}

#endif
