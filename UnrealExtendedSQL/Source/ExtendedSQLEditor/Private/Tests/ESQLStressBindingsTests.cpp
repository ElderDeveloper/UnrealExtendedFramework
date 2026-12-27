// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCodegen.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintActionDatabase.h"
#include "ESQLContractPins.h"
#include "ESQLCook.h"
#include "ESQLStressGraph.h"
#include "ESQLSubsystem.h"
#include "EdGraphUtilities.h"
#include "K2Node_BreakStruct.h"
#include "K2Node_MacroInstance.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

namespace ESQL::Stress
{
namespace
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHeaderTest, "UnrealExtendedSQL.Stress.Bindings.HeaderFitsUHT", ESQL::Stress::Flags)

bool FESQLStressHeaderTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const int32 Start = Seed();
	FRandomStream Random(Start);
	const FScratch Scratch(TEXT("Header"));
	TArray<FContractText> Contracts;
	for (int32 I = 0; I < 40 * Scale(); ++I)
		Contracts.Add(MakeContract(Random, FString::Printf(TEXT("%s_%d"), Awkward[Random.RandHelper(UE_ARRAY_COUNT(Awkward))], I),
			Random.RandHelper(24), Random.RandHelper(48), Random.RandHelper(2) == 1));
	if (!TestTrue(TEXT("Sources saved"), SaveProfile(Scratch, TEXT("header_stress"), Contracts))) return false;
	TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Scratch.Source});
	FString Header, Error;
	if (!TestTrue(TEXT("Every contract is accepted. ") + Error, UESQLCodegen::PreviewSQLHeader(TEXT("header_stress"), TEXT("StressBindings"), Header, Error)))
		return false;

	// Unreal Header Tool stops at a string constant of 1,024 characters. Unreal names ignore case.
	TSet<FString> Structs;
	int32 Longest = 0, Refused = 0;
	TArray<FString> Lines;
	Header.ParseIntoArrayLines(Lines);
	for (const FString& Line : Lines)
	{
		int32 Open = INDEX_NONE;
		int32 Worst = 0;
		for (int32 I = 0; I < Line.Len(); ++I)
		{
			if (Line[I] == '\\' && Open != INDEX_NONE) ++I;
			else if (Line[I] == '"')
			{
				if (Open == INDEX_NONE) Open = I;
				else
				{
					Worst = FMath::Max(Worst, I + 1 - Open);
					Open = INDEX_NONE;
				}
			}
		}
		Longest = FMath::Max(Longest, Worst);
		if (Worst >= 1024) ++Refused;
		if (Line.StartsWith(TEXT("struct ")))
		{
			TestFalse(FString::Printf(TEXT("Seed %d: unique struct %s"), Start, *Line), Structs.Contains(Line));
			Structs.Add(Line);
		}
	}
	AddInfo(FString::Printf(TEXT("%d contracts, %d structs, longest string constant %d"), Contracts.Num(), Structs.Num(), Longest));
	TestEqual(FString::Printf(TEXT("Seed %d: string constants that Unreal Header Tool refuses"), Start), Refused, 0);

	// The signature must still notice every incompatible change, however long the contract is.
	TArray<ESQL::Bindings::FEntry> Entries;
	if (!ESQL::Bindings::Discover(Entries, Error)) { AddError(Error); return false; }
	for (const auto& Entry : Entries)
	{
		if (Entry.Shape.Fields.IsEmpty()) continue;
		const FString Before = ESQL::Bindings::Signature(Entry.Shape);
		auto Changed = Entry.Shape;
		auto& Field = Changed.Fields[Random.RandHelper(Changed.Fields.Num())];
		switch (Random.RandHelper(4))
		{
		case 0: Field.bNullable = !Field.bNullable; break;
		case 1: Field.Type = Field.Type == TEXT("text") ? TEXT("bytes") : TEXT("text"); break;
		case 2: Field.Id += TEXT("x"); break;
		default: Changed.Fields.RemoveAt(Random.RandHelper(Changed.Fields.Num())); break;
		}
		if (ESQL::Bindings::Signature(Changed) == Before)
			AddError(FString::Printf(TEXT("Seed %d: a changed contract %s kept its signature"), Start, *Entry.Shape.Id));
		auto Moved = Entry.Shape;
		Moved.Fields.Swap(0, Moved.Fields.Num() - 1);
		Moved.Fields[0].Name += TEXT("_renamed");
		if (ESQL::Bindings::Signature(Moved) != Before)
			AddError(FString::Printf(TEXT("Seed %d: a renamed and moved field of %s changed the signature"), Start, *Entry.Shape.Id));
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressDefaultsTest, "UnrealExtendedSQL.Stress.Bindings.NodeKeepsDefaults", ESQL::Stress::Flags)

bool FESQLStressDefaultsTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const int32 Start = Seed();
	FRandomStream Random(Start);
	int32 Checked = 0, Wrong = 0;
	FGraph Graph(*this);
	for (int32 Round = 0; Round < 60 * Scale(); ++Round)
	{
		const auto Contract = MakeContract(Random, FString::Printf(TEXT("defaults_%d"), Round), 12, 1, Random.RandHelper(2) == 1);
		ESQL::Bindings::FEntry Entry;
		Entry.Profile = TEXT("defaults_stress");
		Entry.Json = Contract.Json;
		if (!TestTrue(TEXT("Accepted contract"), ESQL::DescribeContract(Entry.Json, Entry.Shape))) return false;
		auto* Node = Graph.Contract(Entry);
		for (const auto& Field : Entry.Shape.Fields)
		{
			if (!Field.Default || Field.Default->Type == EESQLType::Null) continue;
			const auto* Pin = Node->FindPin(FName(*(TEXT("SQLValue_") + Field.Id)), EGPD_Input);
			if (!TestNotNull(*Field.Id, Pin)) return false;
			// The Blueprint compiler turns the pin's text into the literal that the call sends.
			const FString& Text = Pin->DefaultValue;
			FESQLValue Sent;
			if (Field.Type == TEXT("text")) Sent = FESQLValue::Text(Text);
			else if (Field.Type == TEXT("double")) Sent = FESQLValue::Real(FCString::Atod(*Text));
			else if (Field.Type == TEXT("bool")) Sent = FESQLValue::Integer(Text.ToBool() ? 1 : 0);
			else Sent = FESQLValue::Integer(FCString::Atoi64(*Text));
			++Checked;
			if (!(Sent == Field.Default.GetValue()) && ++Wrong <= 5)
				AddError(FString::Printf(TEXT("Seed %d round %d: %s %s declares %.17g / %lld / '%s', the node sends '%s'"), Start, Round,
					*Field.Type, *Field.Name, Field.Default->RealValue, Field.Default->IntegerValue, *Field.Default->TextValue, *Text));
		}
		Node->DestroyNode();
	}
	AddInfo(FString::Printf(TEXT("%d declared defaults, %d changed by the node"), Checked, Wrong));
	return TestEqual(TEXT("Defaults changed by the node"), Wrong, 0);
}

#if ESQL_PROBE // It writes a header into the source folder of the project, so it exists only in the test host.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCheckoutTest, "UnrealExtendedSQL.Stress.Bindings.HeaderAfterCheckout", ESQL::Stress::Flags)

bool FESQLStressCheckoutTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	FRandomStream Random(Seed());
	const FScratch Scratch(TEXT("Checkout"));
	const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()) / TEXT("Source/ESQLStress_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	if (!IFileManager::Get().MakeDirectory(*Folder, true)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Folder, false, true); };
	const FString File = Folder / TEXT("StressBindings.h");
	TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Scratch.Source});
	FString Error, Header;
	if (!SaveProfile(Scratch, TEXT("checkout_stress"), {MakeContract(Random, TEXT("first"), 2, 2, false)}) ||
		!UESQLCodegen::GenerateSQLHeader(TEXT("checkout_stress"), File, Error) || !FFileHelper::LoadFileToString(Header, *File))
	{
		AddError(Error);
		return false;
	}
	// Git for Windows checks text files out with CRLF by default.
	const FString Windows = Header.Replace(TEXT("\n"), TEXT("\r\n"));
	if (!FFileHelper::SaveStringToFile(Windows, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return false;
	TestTrue(TEXT("An unchanged checkout is current. ") + Error, UESQLCodegen::GenerateSQLHeader(TEXT("checkout_stress"), File, Error));
	if (!SaveProfile(Scratch, TEXT("checkout_stress"), {MakeContract(Random, TEXT("second"), 1, 3, false)})) return false;
	TestFalse(TEXT("A changed contract still needs the opt-in"), UESQLCodegen::GenerateSQLHeader(TEXT("checkout_stress"), File, Error));
	TestTrue(TEXT("The opt-in explains itself. ") + Error, Error.Contains(TEXT("opt into")));
	TestTrue(TEXT("A checked out header can be regenerated. ") + Error, UESQLCodegen::GenerateSQLHeader(TEXT("checkout_stress"), File, Error, true));
	TestTrue(TEXT("New contract written"), FFileHelper::LoadFileToString(Header, *File) && Header.Contains(TEXT("_second_Args")));
	if (!FFileHelper::SaveStringToFile(TEXT("// Written by hand\r\n") + Windows, *File)) return false;
	return TestFalse(TEXT("A foreign header stays refused"), UESQLCodegen::GenerateSQLHeader(TEXT("checkout_stress"), File, Error, true));
}
#endif

namespace ESQL::Stress
{
	static int32 Decodes = 0;
	static FNativeFuncPtr DecodeText = nullptr;

	static void CountDecode(UObject* Context, FFrame& Stack, RESULT_DECL)
	{
		++Decodes;
		DecodeText(Context, Stack, RESULT_PARAM);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressLoopTest, "UnrealExtendedSQL.Stress.Bindings.LoopDecodesOnce", ESQL::Stress::Flags)

bool FESQLStressLoopTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const int32 Rows = 150;
	const FScratch Scratch(TEXT("Loop"));
	FContractText Contract;
	Contract.Id = TEXT("list_names");
	Contract.Json = TEXT(R"({"id":"list_names","version":1,"mode":"read","cardinality":"many","parameters":[],
		"columns":[{"id":"out_01","alias":"name","type":"text"},{"id":"out_02","alias":"score","type":"int64?"}]})");
	if (!SaveProfile(Scratch, TEXT("loop_stress"), {Contract})) return false;
	TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Scratch.Source});
	TArray<ESQL::Bindings::FEntry> Entries;
	FString Error;
	if (!ESQL::Bindings::Discover(Entries, Error)) { AddError(Error); return false; }

	// Event -> typed query -> the engine's For Each Loop over one column.
	FGraph Graph(*this);
	auto* Standard = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
	UEdGraph* Macro = nullptr;
	if (Standard) for (UEdGraph* Item : Standard->MacroGraphs) if (Item && Item->GetFName() == TEXT("ForEachLoop")) Macro = Item;
	if (!TestNotNull(TEXT("Engine loop macro"), Macro)) return false;
	auto* Fetch = Graph.Fetch();
	auto* Query = Graph.Contract(Entries[0]);
	auto* Loop = Graph.Add<UK2Node_MacroInstance>([&](auto& Node){ Node.SetMacroGraph(Macro); });
	auto* Take = Graph.Add<UK2Node_CallFunction>([](auto& Node)
		{ Node.SetFromFunction(UESQLStressProbe::StaticClass()->FindFunctionByName(TEXT("Take"))); });
	if (!Graph.Link(Fetch, UEdGraphSchema_K2::PN_Then, Query, UEdGraphSchema_K2::PN_Execute) ||
		!Graph.Link(Query, TEXT("OnSuccess"), Loop, TEXT("Exec")) || !Graph.Link(Query, TEXT("SQLValue_out_01"), Loop, TEXT("Array")) ||
		!Graph.Link(Loop, TEXT("LoopBody"), Take, UEdGraphSchema_K2::PN_Execute) ||
		!Graph.Link(Loop, TEXT("Array Element"), Take, TEXT("Text"))) return false;
	if (!TestTrue(TEXT("Compile the loop"), Graph.Compile())) return false;

	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	FESQLProfile Profile;
	Profile.Id = TEXT("loop_stress");
	Profile.InitialSchema = TEXT("CREATE TABLE person(id INTEGER PRIMARY KEY,score INTEGER) STRICT;");
	for (int32 I = 0; I < Rows; ++I) Profile.InitialSchema += FString::Printf(TEXT("INSERT INTO person VALUES(%d,%s);"), I, I % 3 ? TEXT("7") : TEXT("NULL"));
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open the world"), Owner && Owner->OpenSession(Profile, Session).IsSuccess() &&
		Session->LoadContract(TEXT("SELECT 'person '||id AS name,score FROM person ORDER BY id"), Contract.Json).IsSuccess())) return false;

	// Count how often the Blueprint VM asks the runtime to decode the text column.
	UFunction* Decoder = UESQLContractPins::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UESQLContractPins, ReadString));
	DecodeText = Decoder->GetNativeFunc();
	Decoder->SetNativeFunc(&CountDecode);
	ON_SCOPE_EXIT { Decoder->SetNativeFunc(DecodeText); };
	auto* Instance = NewObject<UESQLStressProbe>(Game.Get(), Graph.Blueprint->GeneratedClass);
	for (int32 Pass = 1; Pass <= 2; ++Pass)
	{
		Decodes = 0;
		Instance->Taken.Reset();
		Instance->Fetch();
		const double Deadline = FPlatformTime::Seconds() + 10;
		while (Session->NumPending() && FPlatformTime::Seconds() < Deadline)
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		bool bExact = Instance->Taken.Num() == Rows;
		for (int32 I = 0; bExact && I < Rows; ++I) bExact = Instance->Taken[I].Equals(FString::Printf(TEXT("person %d"), I));
		TestTrue(FString::Printf(TEXT("Pass %d: every row reaches the loop once and in order (%d rows)"), Pass, Instance->Taken.Num()), bExact);
		AddInfo(FString::Printf(TEXT("Pass %d: %d rows, %d column decodes of %d rows each"), Pass, Rows, Decodes, Rows));
		TestTrue(FString::Printf(TEXT("Pass %d: a finished query decodes a column a fixed number of times, not once per loop step (%d)"), Pass, Decodes), Decodes <= 4);
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCompileTest, "UnrealExtendedSQL.Stress.Bindings.CompileReadsContractsOnce", ESQL::Stress::Flags)

bool FESQLStressCompileTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	FRandomStream Random(Seed());
	const FScratch Scratch(TEXT("Compile"));
	const int32 Count = 24;
	TArray<FContractText> Contracts;
	for (int32 I = 0; I < Count; ++I) Contracts.Add(MakeContract(Random, FString::Printf(TEXT("query_%d"), I), 2, 3, false));
	if (!SaveProfile(Scratch, TEXT("compile_stress"), Contracts)) return false;
	TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Scratch.Source});
	TArray<ESQL::Bindings::FEntry> Entries;
	FString Error;
	if (!ESQL::Bindings::Discover(Entries, Error)) { AddError(Error); return false; }
	FGraph Graph(*this);
	UK2Node* Previous = Graph.Fetch();
	for (const auto& Entry : Entries)
	{
		auto* Node = Graph.Contract(Entry);
		if (!Graph.Link(Previous, UEdGraphSchema_K2::PN_Then, Node, UEdGraphSchema_K2::PN_Execute)) return false;
		Previous = Node;
	}
	auto& Files = FFileCounter::Get();
	Files.Reset();
	TestTrue(TEXT("Compile every typed node"), Graph.Compile());
	const int32 First = Files.ContractReads.Load();
	AddInfo(FString::Printf(TEXT("%d nodes, %d contracts, %d contract files read"), Count, Entries.Num(), First));
	TestTrue(FString::Printf(TEXT("One compile reads a contract file at most twice, not once per node (%d reads of %d files)"), First, Count), First <= 2 * Count);

	// An edit on disk must still reach the very next compile.
	auto Broken = Contracts[7];
	Broken.Json.ReplaceInline(TEXT("out_"), TEXT("gone_"));
	if (!SaveProfile(Scratch, TEXT("compile_stress"), {Broken})) return false;
	AddExpectedErrorPlain(TEXT("Missing or incompatible SQL contract compile_stress/query_7"), EAutomationExpectedErrorFlags::Contains, 0);
	return TestFalse(TEXT("A contract changed on disk stops the compile"), Graph.Compile());
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressSilentTest, "UnrealExtendedSQL.Stress.Bindings.BrokenContractIsReported", ESQL::Stress::Flags)

bool FESQLStressSilentTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	FRandomStream Random(Seed());
	const FScratch Scratch(TEXT("Silent"));
	auto Broken = MakeContract(Random, TEXT("broken"), 1, 1, false);
	Broken.Json.LeftChopInline(1);
	if (!SaveProfile(Scratch, TEXT("silent_stress"), {MakeContract(Random, TEXT("healthy"), 1, 1, false), Broken})) return false;
	// The editor refreshes when it starts. Making the whole menu then would hold up its first map.
	if (!FBlueprintActionDatabase::TryGet())
	{
		UESQLCodegen::RefreshSQLNodes();
		TestNull(TEXT("A refresh does not make the menu"), FBlueprintActionDatabase::TryGet());
	}
	FBlueprintActionDatabase::Get();
	TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Scratch.Source});
	ON_SCOPE_EXIT
	{
		GetMutableDefault<UESQLCookSettings>()->SourceDirectories.Reset();
		UESQLCodegen::RefreshSQLNodes();
	};
	// One broken file removes every typed node from the menu. The log has to name it.
	AddExpectedMessagePlain(TEXT("broken.contract.json"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	UESQLCodegen::RefreshSQLNodes();
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressDecodeTest, "UnrealExtendedSQL.Stress.Bindings.WideRowsDecode", ESQL::Stress::Flags)

bool FESQLStressDecodeTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const int32 Width = 96, Count = 2000;
	FESQLRecord Row;
	for (int32 I = 0; I < Width; ++I)
	{
		Row.PinIds.Add(FString::Printf(TEXT("out_%04d"), I));
		Row.Values.Add(FESQLValue::Integer(I));
	}
	TArray<FESQLRecord> Rows;
	Rows.Init(Row, Count);
	// One row in another order and one without the column, as hand-built records can be.
	Rows[Count / 2].PinIds.Swap(0, Width - 1);
	Rows[Count / 2].Values.Swap(0, Width - 1);
	Rows[Count / 2 + 1].PinIds[Width - 1] = TEXT("other");
	uint64 Cost[2] = {};
	for (int32 Case = 0; Case < 2; ++Case)
	{
		int64 Value;
		TArray<int64> Values;
		bool bNull;
		TArray<bool> Nulls;
		const int32 Column = Case ? Width - 1 : 0;
		const uint64 Start = Cycles();
		for (int32 Pass = 0; Pass < 10; ++Pass) UESQLContractPins::ReadInteger64(Rows, Row.PinIds[Column], Value, Values, bNull, Nulls);
		Cost[Case] = Cycles() - Start;
		int32 Wrong = 0;
		for (int32 I = 0; I < Count; ++I)
		{
			const bool bMissing = Case && I == Count / 2 + 1;
			Wrong += Nulls[I] != bMissing || Values[I] != (bMissing ? 0 : Column);
		}
		TestEqual(FString::Printf(TEXT("Column %d decodes exactly"), Column), Wrong, 0);
	}
	const double Growth = double(Cost[1]) / Cost[0];
	AddInfo(FString::Printf(TEXT("Decoding the last of %d columns costs %.1f times the first one"), Width, Growth));
	return TestTrue(FString::Printf(TEXT("Decoding the last of %d columns costs %.1f times the first one"), Width, Growth), Growth < 3);
}

namespace ESQL::Stress
{
namespace
{
	/** A world that answers the typed nodes of one Blueprint. */
	struct FWorldForGraph
	{
		EFTest::FScopedGameInstance Game;
		TSharedPtr<FESQLSession> Session;
		UESQLStressProbe* Instance = nullptr;

		bool Open(FAutomationTestBase& Test, const FString& Id, const FGraph& Graph)
		{
			auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
			FESQLProfile Profile;
			Profile.Id = Id;
			Profile.InitialSchema = TEXT("CREATE TABLE unused(id INTEGER PRIMARY KEY) STRICT;");
			if (!Test.TestTrue(TEXT("Open the world"), Owner && Owner->OpenSession(Profile, Session).IsSuccess())) return false;
			Instance = NewObject<UESQLStressProbe>(Game.Get(), Graph.Blueprint->GeneratedClass);
			return true;
		}

		void Run()
		{
			Instance->Fetch();
			const double Deadline = FPlatformTime::Seconds() + 10;
			while (Session->NumPending() && FPlatformTime::Seconds() < Deadline)
			{
				Session->Update();
				FPlatformProcess::SleepNoStats(.001f);
			}
		}
	};
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressSplitTest, "UnrealExtendedSQL.Stress.Bindings.SplitBytesKeepTheirWire", ESQL::Stress::Flags)

bool FESQLStressSplitTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const FScratch Scratch(TEXT("Split"));
	FContractText Contract;
	Contract.Id = TEXT("echo_bytes");
	Contract.Json = TEXT(R"({"id":"echo_bytes","version":1,"mode":"read","cardinality":"one",
		"parameters":[{"id":"in_01","name":"payload","type":"bytes"}],"columns":[{"id":"out_01","alias":"payload","type":"bytes"}]})");
	if (!SaveProfile(Scratch, TEXT("split_stress"), {Contract})) return false;
	TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Scratch.Source});
	TArray<ESQL::Bindings::FEntry> Entries;
	FString Error;
	if (!ESQL::Bindings::Discover(Entries, Error)) { AddError(Error); return false; }
	const auto* Schema = GetDefault<UEdGraphSchema_K2>();
	// The array inside ESQL Bytes is reached with Make and Break nodes, or with Split Struct Pin on either side.
	for (int32 Case = 0; Case < 4; ++Case)
	{
		const bool bSplitInput = Case & 1, bSplitOutput = Case & 2;
		FGraph Graph(*this);
		auto* Fetch = Graph.Fetch();
		auto* Query = Graph.Contract(Entries[0]);
		auto* Give = Graph.Call(GET_FUNCTION_NAME_CHECKED(UESQLStressProbe, Give));
		auto* Take = Graph.Call(GET_FUNCTION_NAME_CHECKED(UESQLStressProbe, TakeBytes));
		bool bLinked = Graph.Link(Fetch, UEdGraphSchema_K2::PN_Then, Query, UEdGraphSchema_K2::PN_Execute) &&
			Graph.Link(Query, TEXT("OnSuccess"), Take, UEdGraphSchema_K2::PN_Execute);
		if (bSplitInput)
		{
			Schema->SplitPin(Query->FindPinChecked(TEXT("SQLValue_in_01"), EGPD_Input));
			bLinked &= Graph.Link(Give, UEdGraphSchema_K2::PN_ReturnValue, Query, TEXT("SQLValue_in_01_Data"));
		}
		else
		{
			auto* Make = Graph.Make(FESQLBytes::StaticStruct());
			bLinked &= Graph.Link(Give, UEdGraphSchema_K2::PN_ReturnValue, Make, TEXT("Data")) &&
				Graph.Link(Make, TEXT("ESQLBytes"), Query, TEXT("SQLValue_in_01"));
		}
		if (bSplitOutput)
		{
			Schema->SplitPin(Query->FindPinChecked(TEXT("SQLValue_out_01"), EGPD_Output));
			bLinked &= Graph.Link(Query, TEXT("SQLValue_out_01_Data"), Take, TEXT("Data"));
		}
		else
		{
			auto* Break = Graph.Add<UK2Node_BreakStruct>([](auto& Node){ Node.StructType = FESQLBytes::StaticStruct(); });
			bLinked &= Graph.Link(Query, TEXT("SQLValue_out_01"), Break, TEXT("ESQLBytes")) && Graph.Link(Break, TEXT("Data"), Take, TEXT("Data"));
		}
		const FString Name = FString::Printf(TEXT("Input %s, output %s"), bSplitInput ? TEXT("split") : TEXT("made"), bSplitOutput ? TEXT("split") : TEXT("broken"));
		if (!bLinked || !TestTrue(Name + TEXT(" compiles"), Graph.Compile())) return false;
		FWorldForGraph World;
		if (!World.Open(*this, TEXT("split_stress"), Graph) ||
			!TestTrue(TEXT("Contract"), World.Session->LoadContract(TEXT("SELECT :payload AS payload"), Contract.Json).IsSuccess())) return false;
		World.Instance->Given = {7, 0, 255, 42};
		World.Run();
		const auto& Taken = World.Instance->TakenBytes;
		TestTrue(FString::Printf(TEXT("%s: the connected bytes make the round trip (%d answers, %d of %d bytes)"), *Name, Taken.Num(),
			Taken.IsEmpty() ? 0 : Taken[0].Num(), World.Instance->Given.Num()), Taken.Num() == 1 && Taken[0] == World.Instance->Given);
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressChangedTest, "UnrealExtendedSQL.Stress.Bindings.ChangedContracts", ESQL::Stress::Flags)

bool FESQLStressChangedTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const int32 Start = Seed();
	FRandomStream Random(Start);
	const FScratch Scratch(TEXT("Changed"));
	TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Scratch.Source});
	struct FField
	{
		FString Id, Name;
		int32 Source;
	};
	int32 Accepted = 0, Refused = 0;
	for (int32 Round = 0; Round < 24 * Scale(); ++Round)
	{
		// Every output repeats one input, so a wire on the wrong pin shows in the data.
		const int32 Width = Random.RandRange(2, 6);
		TArray<FField> Inputs, Outputs;
		for (int32 I = 0; I < Width; ++I)
		{
			Inputs.Add({FString::Printf(TEXT("in_%02d"), I), FString::Printf(TEXT("%s_%d"), Awkward[Random.RandHelper(UE_ARRAY_COUNT(Awkward))], I), I});
			Outputs.Add({FString::Printf(TEXT("out_%02d"), I), FString::Printf(TEXT("%s_%d"), Awkward[Random.RandHelper(UE_ARRAY_COUNT(Awkward))], I), Random.RandHelper(Width)});
		}
		FString Sql;
		FContractText Contract;
		Contract.Id = TEXT("echo_text");
		const auto Write = [&](const FString& Type)
		{
			TArray<FString> In, Out, Select;
			for (const auto& Field : Inputs) In.Add(FString::Printf(TEXT("{\"id\":\"%s\",\"name\":\"%s\",\"type\":\"text\",\"default\":\"it's \\\"%s\\\"\\n\"}"), *Field.Id, *Field.Name, *Field.Id));
			for (const auto& Field : Outputs)
			{
				Out.Add(FString::Printf(TEXT("{\"id\":\"%s\",\"alias\":\"%s\",\"type\":\"%s\"}"), *Field.Id, *Field.Name, *Type));
				const auto* From = Inputs.FindByPredicate([&](const FField& Input){ return Input.Source == Field.Source; });
				Select.Add(FString::Printf(TEXT(":%s AS \"%s\""), From ? *From->Name : *Inputs[0].Name, *Field.Name));
			}
			TArray<FString> Used;
			for (const auto& Field : Inputs) Used.Add(TEXT("(:") + Field.Name + TEXT(" IS NULL OR 1)"));
			Sql = TEXT("SELECT ") + FString::Join(Select, TEXT(",")) + TEXT(" WHERE ") + FString::Join(Used, TEXT(" AND "));
			Contract.Json = FString::Printf(TEXT("{\"id\":\"echo_text\",\"version\":1,\"mode\":\"read\",\"cardinality\":\"one\",\"parameters\":[%s],\"columns\":[%s]}"),
				*FString::Join(In, TEXT(",")), *FString::Join(Out, TEXT(",")));
			return SaveProfile(Scratch, TEXT("changed_stress"), {Contract});
		};
		if (!Write(TEXT("text"))) return false;
		TArray<ESQL::Bindings::FEntry> Entries;
		FString Error;
		if (!ESQL::Bindings::Discover(Entries, Error)) { AddError(Error); return false; }

		// Literals on every input, every output taken in order.
		FGraph Original(*this);
		auto* Query = Original.Contract(Entries[0]);
		TArray<FString> Sent;
		for (const auto& Field : Inputs)
		{
			Sent.Add(Random.RandHelper(3) ? FString::Printf(TEXT("value %d of round %d"), Field.Source, Round) : FString::Printf(TEXT("it's \"%s\"\n"), *Field.Id));
			if (!Original.Set(Query, FName(*(TEXT("SQLValue_") + Field.Id)), Sent.Last())) return false;
		}
		UK2Node* Previous = Original.Fetch();
		if (!Original.Link(Previous, UEdGraphSchema_K2::PN_Then, Query, UEdGraphSchema_K2::PN_Execute)) return false;
		Previous = Query;
		FName Exec = TEXT("OnSuccess");
		for (const auto& Field : Outputs)
		{
			auto* Take = Original.Call(TEXT("Take"));
			if (!Original.Link(Previous, Exec, Take, UEdGraphSchema_K2::PN_Execute) || !Original.Link(Query, FName(*(TEXT("SQLValue_") + Field.Id)), Take, TEXT("Text"))) return false;
			Previous = Take;
			Exec = UEdGraphSchema_K2::PN_Then;
		}

		// Copy the whole graph into another Blueprint, as Ctrl+C and Ctrl+V do.
		TSet<UObject*> Selected;
		for (UEdGraphNode* Node : Original.Events->Nodes)
			if (Node->IsA<UK2Node_ESQLContract>() || Node->IsA<UK2Node_CallFunction>()) Selected.Add(Node);
		FString Clipboard;
		FEdGraphUtilities::ExportNodesToText(Selected, Clipboard);
		FGraph Pasted(*this);
		TSet<UEdGraphNode*> Imported;
		FEdGraphUtilities::ImportNodesFromText(Pasted.Events, Clipboard, Imported);
		UK2Node_ESQLContract* Copy = nullptr;
		for (UEdGraphNode* Node : Imported) if (auto* Found = Cast<UK2Node_ESQLContract>(Node)) Copy = Found;
		if (!TestTrue(FString::Printf(TEXT("Seed %d round %d: paste"), Start, Round), Copy && Imported.Num() == Selected.Num()) ||
			!Pasted.Link(Pasted.Fetch(), UEdGraphSchema_K2::PN_Then, Copy, UEdGraphSchema_K2::PN_Execute)) return false;

		// Names and order are free to change. Everything else is another contract.
		const int32 Change = Random.RandHelper(6);
		FString Type = TEXT("text");
		if (Change <= 2)
		{
			if (Change != 0) for (int32 I = Width - 1; I > 0; --I) Swap(Inputs[I].Name, Inputs[Random.RandHelper(I + 1)].Name); // Two parameters may trade names.
			if (Change != 1)
			{
				for (int32 I = Width - 1; I > 0; --I) Inputs.Swap(I, Random.RandHelper(I + 1));
				for (int32 I = Width - 1; I > 0; --I) Outputs.Swap(I, Random.RandHelper(I + 1));
			}
			Outputs[0].Name += TEXT("_renamed");
		}
		else if (Change == 3) Outputs.Pop();
		else if (Change == 4) Inputs.Add({TEXT("in_new"), TEXT("added"), Width});
		else Type = TEXT("text?");
		if (!Write(Type)) return false;
		const bool bCompatible = Change <= 2;
		if (!bCompatible) AddExpectedErrorPlain(TEXT("Missing or incompatible SQL contract changed_stress/echo_text"), EAutomationExpectedErrorFlags::Contains, 0);
		for (FGraph* Graph : {&Original, &Pasted})
		{
			const FString Where = FString::Printf(TEXT("Seed %d round %d change %d %s: "), Start, Round, Change, Graph == &Pasted ? TEXT("pasted") : TEXT("original"));
			if (!TestEqual(Where + TEXT("compiles"), Graph->Compile(), bCompatible)) return false;
			UK2Node_ESQLContract* Node = Graph == &Pasted ? Copy : Query;
			for (int32 I = 0; I < Width; ++I)
				if (!TestEqual(Where + TEXT("wires stay for inspection"), Node->FindPinChecked(FName(*FString::Printf(TEXT("SQLValue_out_%02d"), I)))->LinkedTo.Num(), 1)) return false;
			if (!bCompatible) continue;
			FWorldForGraph World;
			if (!World.Open(*this, TEXT("changed_stress"), *Graph)) return false;
			const auto Loaded = World.Session->LoadContract(Sql, Contract.Json);
			if (!TestTrue(Where + Loaded.Message, Loaded.IsSuccess())) return false;
			World.Run();
			TArray<FString> Expected;
			for (int32 I = 0; I < Width; ++I)
				Expected.Add(Sent[Outputs.FindByPredicate([&](const FField& Field){ return Field.Id == FString::Printf(TEXT("out_%02d"), I); })->Source]);
			if (!TestTrue(Where + TEXT("every value takes its own wire. ") + FString::Join(World.Instance->Taken, TEXT(" | ")), World.Instance->Taken == Expected)) return false;
		}
		++(bCompatible ? Accepted : Refused);
	}
	AddInfo(FString::Printf(TEXT("Seed %d: %d compatible and %d incompatible changes, each in an original and a pasted graph"), Start, Accepted, Refused));
	return TestTrue(TEXT("Both kinds of change were tried"), Accepted && Refused);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressTypesTest, "UnrealExtendedSQL.Stress.Bindings.EveryTypeArrives", ESQL::Stress::Flags)

bool FESQLStressTypesTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const FScratch Scratch(TEXT("Types"));
	const auto Describe = [](const TCHAR* Id, const TCHAR* Cardinality)
	{
		FContractText Contract;
		Contract.Id = Id;
		Contract.Json = FString::Printf(TEXT(R"({"id":"%s","version":1,"mode":"read","cardinality":"%s","parameters":[{"id":"in_01","name":"choice","type":"int64"}],
			"columns":[{"id":"out_01","alias":"large","type":"int64?"},{"id":"out_02","alias":"small","type":"int32"},{"id":"out_03","alias":"real","type":"double"},
			{"id":"out_04","alias":"flag","type":"bool"},{"id":"out_05","alias":"text","type":"text?"},{"id":"out_06","alias":"bytes","type":"bytes"}]})"), Id, Cardinality);
		return Contract;
	};
	const FContractText Contracts[] = { Describe(TEXT("one_row"), TEXT("optional")), Describe(TEXT("many_rows"), TEXT("many")) };
	if (!SaveProfile(Scratch, TEXT("types_stress"), Contracts)) return false;
	TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Scratch.Source});
	TArray<ESQL::Bindings::FEntry> Entries;
	FString Error;
	if (!ESQL::Bindings::Discover(Entries, Error)) { AddError(Error); return false; }
	// Choice 0 to 3 return that many rows. Choice 9 fails while the query runs.
	const FString Rows = TEXT("WITH item(n,large,small,real,flag,text,bytes) AS (VALUES(1,-9223372036854775807-1,-2147483648,0.0009765625,1,'it''s \"é\"',x'00ff'),")
		TEXT("(2,NULL,2147483647,-2.5,0,NULL,x''),(3,9223372036854775807,0,0.1,1,'',x'07')) ")
		TEXT("SELECT large,small,real,flag,text,bytes FROM item WHERE n<=:choice AND (:choice<9 OR abs(-9223372036854775807-n)>0)");
	const FString Values[] = { TEXT("-9223372036854775808 -2147483648 0.0009765625 1 'it's \"é\"' 00FF 0 0"), TEXT("0 2147483647 -2.5 0 '' _ 1 1"), TEXT("9223372036854775807 0 0.10000000000000001 1 '' 07 0 0") };
	for (const auto& Entry : Entries)
	{
		const bool bMany = Entry.Shape.Cardinality == TEXT("many");
		FGraph Graph(*this);
		auto* Fetch = Graph.Fetch();
		auto* Query = Graph.Contract(Entry);
		auto* Choose = Graph.Call(GET_FUNCTION_NAME_CHECKED(UESQLStressProbe, Choose));
		if (!Graph.Link(Fetch, UEdGraphSchema_K2::PN_Then, Query, UEdGraphSchema_K2::PN_Execute) ||
			!Graph.Link(Choose, UEdGraphSchema_K2::PN_ReturnValue, Query, TEXT("SQLValue_in_01"))) return false;
		// Both completions read the same pins, so a failure may not show the rows of an earlier success.
		for (const TCHAR* Completion : {TEXT("OnSuccess"), TEXT("OnFailure")})
		{
			auto* Take = Graph.Call(bMany ? GET_FUNCTION_NAME_CHECKED(UESQLStressProbe, TakeRows) : GET_FUNCTION_NAME_CHECKED(UESQLStressProbe, TakeRow));
			const TCHAR* Names[][2] = { {TEXT("SQLValue_out_01"), TEXT("Large")}, {TEXT("SQLValue_out_02"), TEXT("Small")}, {TEXT("SQLValue_out_03"), TEXT("Real")},
				{TEXT("SQLValue_out_04"), bMany ? TEXT("Flag") : TEXT("bFlag")}, {TEXT("SQLValue_out_05"), TEXT("Text")}, {TEXT("SQLValue_out_06"), TEXT("Bytes")},
				{TEXT("SQLNull_out_01"), bMany ? TEXT("LargeNull") : TEXT("bLargeNull")}, {TEXT("SQLNull_out_05"), bMany ? TEXT("TextNull") : TEXT("bTextNull")},
				{TEXT("RowCount"), TEXT("Count")} };
			if (!Graph.Link(Query, Completion, Take, UEdGraphSchema_K2::PN_Execute)) return false;
			for (const auto& Name : Names) if (!Graph.Link(Query, Name[0], Take, Name[1])) return false;
		}
		if (!TestTrue(Entry.Shape.Id + TEXT(" compiles"), Graph.Compile())) return false;
		FWorldForGraph World;
		if (!World.Open(*this, TEXT("types_stress"), Graph)) return false;
		const auto Loaded = World.Session->LoadContract(Rows, Entry.Json);
		if (!TestTrue(TEXT("Contract. ") + Loaded.Message, Loaded.IsSuccess())) return false;
		for (const int32 Choice : {3, 9, 1, 0, 2, 9, 3})
		{
			// A single-row contract refuses more than one row, which ends in the same failure pin.
			const int32 Count = Choice == 9 || (!bMany && Choice > 1) ? 0 : Choice;
			TArray<FString> Expected;
			for (int32 I = 0; I < Count; ++I) Expected.Add(FString::Printf(TEXT("%d: %s"), Count, *Values[I].Replace(TEXT("_"), TEXT(""))));
			if (!Count) Expected.Add(bMany ? TEXT("empty") : TEXT("0: 0 0 0 0 ''  1 1"));
			World.Instance->Taken.Reset();
			World.Instance->Choice = Choice;
			World.Run();
			const FString Seen = FString::Join(World.Instance->Taken, TEXT(" | "));
			TestEqual(FString::Printf(TEXT("%s with choice %d"), *Entry.Shape.Id, Choice), Seen, FString::Join(Expected, TEXT(" | ")));
		}
	}
	return !HasAnyErrors();
}
#endif
