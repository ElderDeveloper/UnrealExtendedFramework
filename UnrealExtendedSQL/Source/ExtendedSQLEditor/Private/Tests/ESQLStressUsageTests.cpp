// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCodegen.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "ESQLCook.h"
#include "ESQLPages.h"
#include "ESQLReceipt.h"
#include "ESQLStressGraph.h"
#include "ESQLWatch.h"
#include "ESQLWrites.h"
#include "Engine/Level.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Engine/World.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "Tests/ESQLTestProperty.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"

namespace ESQL::Stress
{
namespace
{
	constexpr EAutomationTestFlags UsageFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
	const FString UsageProfile = TEXT("usage_stress");

	FContractText Simple(const TCHAR* Id, bool bWrite)
	{
		FContractText Contract;
		Contract.Id = Id;
		Contract.bWrite = bWrite;
		Contract.Json = FString::Printf(TEXT("{\"id\":\"%s\",\"version\":1,\"mode\":\"%s\",\"parameters\":[]%s}"), Id, bWrite ? TEXT("write") : TEXT("read"),
			bWrite ? TEXT("") : TEXT(",\"cardinality\":\"many\",\"columns\":[{\"id\":\"out_01\",\"alias\":\"name\",\"type\":\"text\"}]"));
		return Contract;
	}

	/** Every node that names a query or a command as a literal. Returns the node that must be reported once the name is gone. */
	struct FLiteralCall
	{
		const TCHAR* Title;
		TFunction<UK2Node*(FGraph&, const TCHAR* Query, const TCHAR* Command)> Build;
	};

	UK2Node* CommandCall(FGraph& Graph, UClass* Owner, FName Function, const TCHAR* Command, const TCHAR* Guard = nullptr)
	{
		auto* Call = Graph.Async(Owner, Function);
		auto* List = Graph.Add<UK2Node_MakeArray>([](auto&){});
		auto* One = Graph.Make(FESQLNamedCommand::StaticStruct());
		if (!Graph.Set(Call, TEXT("ProfileId"), UsageProfile) || !Graph.Link(List, TEXT("Array"), Call, TEXT("Commands")) ||
			!Graph.Link(One, FESQLNamedCommand::StaticStruct()->GetFName(), List, TEXT("[0]")) || !Graph.Set(One, TEXT("Command"), Command)) return nullptr;
		if (Guard)
		{
			auto* Rules = Graph.Add<UK2Node_MakeArray>([](auto&){});
			auto* Rule = Graph.Make(FESQLPrecondition::StaticStruct());
			if (!Graph.Link(Rules, TEXT("Array"), One, TEXT("Preconditions")) || !Graph.Set(Rule, TEXT("Query"), Guard) ||
				!Graph.Link(Rule, FESQLPrecondition::StaticStruct()->GetFName(), Rules, TEXT("[0]"))) return nullptr;
		}
		return Call;
	}

	UK2Node* QueryCall(FGraph& Graph, UClass* Owner, FName Function, const TCHAR* Name, const TCHAR* Pin)
	{
		auto* Call = Graph.Async(Owner, Function);
		return Graph.Set(Call, TEXT("ProfileId"), UsageProfile) && Graph.Set(Call, Pin, Name) ? Call : nullptr;
	}

	TArray<FLiteralCall> LiteralCalls()
	{
		return {
			{TEXT("Read Named Query"), [](FGraph& G, const TCHAR* Q, const TCHAR*){ return QueryCall(G, UESQLRead::StaticClass(), TEXT("ReadNamed"), Q, TEXT("Query")); }},
			{TEXT("Read Cached SQL Query"), [](FGraph& G, const TCHAR* Q, const TCHAR*){ return QueryCall(G, UESQLRead::StaticClass(), TEXT("ReadCached"), Q, TEXT("Query")); }},
			{TEXT("Watch Named SQL Query"), [](FGraph& G, const TCHAR* Q, const TCHAR*){ return QueryCall(G, UESQLWatchQuery::StaticClass(), TEXT("WatchNamed"), Q, TEXT("Query")); }},
			{TEXT("Execute Named SQL Command"), [](FGraph& G, const TCHAR*, const TCHAR* C){ return QueryCall(G, UESQLExecute::StaticClass(), TEXT("ExecuteNamed"), C, TEXT("Command")); }},
			{TEXT("Read SQL Pages"), [](FGraph& G, const TCHAR* Q, const TCHAR*) -> UK2Node*
			{
				auto* Call = G.Async(UESQLReadPages::StaticClass(), TEXT("ReadPages"));
				auto* Options = G.Make(FESQLPageOptions::StaticStruct());
				return G.Set(Call, TEXT("ProfileId"), UsageProfile) && G.Set(Options, TEXT("Query"), Q) &&
					G.Link(Options, FESQLPageOptions::StaticStruct()->GetFName(), Call, TEXT("Options")) ? Call : nullptr;
			}},
			{TEXT("Execute Atomic SQL Batch"), [](FGraph& G, const TCHAR*, const TCHAR* C){ return CommandCall(G, UESQLExecute::StaticClass(), TEXT("ExecuteBatch"), C); }},
			{TEXT("Execute SQL Transaction"), [](FGraph& G, const TCHAR*, const TCHAR* C){ return CommandCall(G, UESQLMutation::StaticClass(), TEXT("Transaction"), C); }},
			{TEXT("Join SQL Frame Transaction"), [](FGraph& G, const TCHAR*, const TCHAR* C){ return CommandCall(G, UESQLMutation::StaticClass(), TEXT("JoinFrame"), C); }},
			{TEXT("Execute Replayable SQL Transaction"), [](FGraph& G, const TCHAR*, const TCHAR* C){ return CommandCall(G, UESQLReceipt::StaticClass(), TEXT("ExecuteOnce"), C); }},
			{TEXT("Precondition of a transaction"), [](FGraph& G, const TCHAR* Q, const TCHAR*){ return CommandCall(G, UESQLMutation::StaticClass(), TEXT("Transaction"), TEXT("steady_write"), Q); }},
		};
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressLiteralTest, "UnrealExtendedSQL.Stress.Usage.EveryLiteralCall", ESQL::Stress::UsageFlags)

bool FESQLStressLiteralTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const FScratch Scratch(TEXT("Usage"));
	if (!SaveProfile(Scratch, UsageProfile, {Simple(TEXT("some_read"), false), Simple(TEXT("some_write"), true), Simple(TEXT("steady_write"), true)})) return false;
	TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Scratch.Source});
	int32 Missed = 0;
	const auto Calls = LiteralCalls();
	for (const auto& Call : Calls)
	{
		TArray<FString> Errors, Notes;
		{
			FGraph Graph(*this);
			if (!TestNotNull(Call.Title, Call.Build(Graph, TEXT("some_read"), TEXT("some_write")))) return false;
			UESQLCodegen::CheckSQLBlueprint(Graph.Blueprint, Errors, Notes);
			TestTrue(FString(Call.Title) + TEXT(" with a current name is accepted. ") + FString::Join(Errors, TEXT(" ")), Errors.IsEmpty());
		}
		FGraph Graph(*this);
		if (!Call.Build(Graph, TEXT("removed_read"), TEXT("removed_write"))) return false;
		UESQLCodegen::CheckSQLBlueprint(Graph.Blueprint, Errors, Notes);
		if (FString::Join(Errors, TEXT(" ")).Contains(TEXT("removed_"))) continue;
		++Missed;
		AddError(FString::Printf(TEXT("%s names a contract that no longer exists. Errors: %d, notes: %d"), Call.Title, Errors.Num(), Notes.Num()));
	}
	AddInfo(FString::Printf(TEXT("%d kinds of literal calls, %d not reported"), Calls.Num(), Missed));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressNativeTest, "UnrealExtendedSQL.Stress.Usage.NativeDefaultRemoved", ESQL::Stress::UsageFlags)

bool FESQLStressNativeTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const FScratch Scratch(TEXT("Native"));
	const auto Contract = [](const TCHAR* Default)
	{
		FContractText Result;
		Result.Id = TEXT("native_call");
		Result.bWrite = true;
		Result.Json = FString::Printf(TEXT("{\"id\":\"native_call\",\"version\":1,\"mode\":\"write\",\"parameters\":[{\"id\":\"in_01\",\"name\":\"amount\",\"type\":\"int64\"%s}]}"), Default);
		return Result;
	};
	if (!SaveProfile(Scratch, UsageProfile, {Contract(TEXT(",\"default\":5"))})) return false;
	TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Scratch.Source});
	FString Header, Error;
	if (!UESQLCodegen::PreviewSQLHeader(UsageProfile, TEXT("StressNative"), Header, Error)) { AddError(Error); return false; }
	TestTrue(TEXT("The generated struct leaves the value to the contract by default"), Header.Contains(TEXT("bool bUseDefault_amount = true")) &&
		Header.Contains(TEXT("if (!bUseDefault_amount) Inputs.Add")));
	TArray<ESQL::Bindings::FEntry> Entries;
	if (!ESQL::Bindings::Discover(Entries, Error)) { AddError(Error); return false; }

	// What Unreal Header Tool makes of that header, without a compiler.
	auto* Struct = NewObject<UScriptStruct>(GetTransientPackage(), TEXT("StressNative_native_call_Args"));
	ON_SCOPE_EXIT { Struct->MarkAsGarbage(); };
	Struct->SetMetaData(TEXT("ESQLProfile"), *UsageProfile);
	Struct->SetMetaData(TEXT("ESQLContract"), TEXT("native_call"));
	Struct->SetMetaData(TEXT("ESQLSignature"), *ESQL::Bindings::Signature(Entries[0].Shape));
	Struct->AddCppProperty(ESQL::NewTestProperty<FBoolProperty>(Struct, TEXT("bUseDefault_amount")));
	Struct->AddCppProperty(ESQL::NewTestProperty<FInt64Property>(Struct, TEXT("Input_amount")));
	Struct->Bind();
	Struct->StaticLink(true);
	const auto Reported = [&]
	{
		TArray<FString> Errors, Notes;
		UESQLCodegen::ValidateSQLUsage(Errors, Notes, false);
		Errors.RemoveAll([](const FString& Text){ return !Text.Contains(TEXT("StressNative_native_call_Args")); });
		return FString::Join(Errors, TEXT(" "));
	};
	TestEqual(TEXT("A current struct is accepted"), Reported(), FString());
	// Every existing call now omits a required parameter and fails at run time with InvalidArgument.
	if (!SaveProfile(Scratch, UsageProfile, {Contract(TEXT(""))})) return false;
	TestFalse(TEXT("A struct that omits a required parameter is reported"), Reported().IsEmpty());
	return !HasAnyErrors();
}

#endif
