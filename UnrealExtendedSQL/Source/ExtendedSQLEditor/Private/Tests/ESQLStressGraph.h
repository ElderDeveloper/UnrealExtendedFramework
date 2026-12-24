// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLStressEditor.h"
#include "ESQLStressFixture.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "K2Node_AsyncAction.h"
#include "K2Node_CallFunction.h"
#include "K2Node_ESQLContract.h"
#include "K2Node_Event.h"
#include "K2Node_MakeArray.h"
#include "K2Node_MakeStruct.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

namespace ESQL::Stress
{
	// Legal SQL names that mean something to C++, Unreal or the generated code.
	inline const TCHAR* Awkward[] = { TEXT("class"), TEXT("int"), TEXT("default"), TEXT("operator"), TEXT("check"), TEXT("text"),
		TEXT("true"), TEXT("null"), TEXT("min"), TEXT("max"), TEXT("self"), TEXT("this"), TEXT("near"), TEXT("far"),
		TEXT("in"), TEXT("out"), TEXT("interface"), TEXT("cell"), TEXT("index"), TEXT("row"), TEXT("rows"), TEXT("ids"),
		TEXT("inputs"), TEXT("result"), TEXT("reply"), TEXT("session"), TEXT("values"), TEXT("item_id"), TEXT("itemid"),
		TEXT("item_id_"), TEXT("item__id"), TEXT("a_1"), TEXT("a_01"), TEXT("a1"), TEXT("none"), TEXT("name_none") };

	struct FContractText
	{
		FString Id;
		bool bWrite = false;
		int32 Inputs = 0, Outputs = 0;
		FString Json;
	};

	/** Any shape that the runtime's own parser accepts. Pin IDs are either short or in the visual designer's format. */
	inline FContractText MakeContract(FRandomStream& Random, const FString& Id, int32 Inputs, int32 Outputs, bool bDesigned, const TCHAR* Cardinality = nullptr)
	{
		FContractText Result{Id, Outputs == 0, Inputs, Outputs, {}};
		int32 Serial = 0;
		const auto Fields = [&](int32 Count, bool bInput)
		{
			TArray<FString> Items;
			TSet<FString> Names;
			for (int32 I = 0; I < Count; ++I)
			{
				FString Name = Random.FRand() < .5f ? FString(Awkward[Random.RandHelper(UE_ARRAY_COUNT(Awkward))]) : FString::Printf(TEXT("field_%d"), I);
				while (Names.Contains(Name)) Name = FString::Printf(TEXT("field_%d_%d"), I, Random.RandHelper(1000));
				Names.Add(Name);
				const FString Pin = (bInput ? TEXT("in_") : TEXT("out_")) + (bDesigned
					? FGuid(Random.GetUnsignedInt(), Random.GetUnsignedInt(), Random.GetUnsignedInt(), Random.GetUnsignedInt()).ToString(EGuidFormats::Digits).ToLower()
					: FString::Printf(TEXT("%02d"), ++Serial));
				const TCHAR* Types[] = { TEXT("text"), TEXT("int64"), TEXT("int32"), TEXT("double"), TEXT("bool"), TEXT("bytes") };
				const FString Type = Types[Random.RandHelper(6)];
				const bool bNullable = Random.FRand() < .4f;
				FString Item = FString::Printf(TEXT("{\"id\":\"%s\",\"%s\":\"%s\",\"type\":\"%s%s\""), *Pin,
					bInput ? TEXT("name") : TEXT("alias"), *Name, *Type, bNullable ? TEXT("?") : TEXT(""));
				if (bInput && Type != TEXT("bytes") && Random.FRand() < .5f)
				{
					FString Default;
					if (bNullable && Random.FRand() < .3f) Default = TEXT("null");
					else if (Type == TEXT("text"))
					{
						const TCHAR* Texts[] = { TEXT("\"\""), TEXT("\"it's \\\"quoted\\\"\""), TEXT("\"C:\\\\path\\\\n\""), TEXT("\"a\\nb\\r\\nc\""),
							TEXT("\"\\u96ea \\ud83d\\ude00\""), TEXT("\"%s %d \\t(x=1)\"") };
						Default = Texts[Random.RandHelper(6)];
					}
					else if (Type == TEXT("bool")) Default = Random.RandHelper(2) ? TEXT("true") : TEXT("false");
					else if (Type == TEXT("double"))
						Default = FString::Printf(TEXT("%.17g"), (Random.FRand() - .5) * FMath::Pow(10., Random.RandRange(-30, 30)));
					else if (Type == TEXT("int32")) Default = LexToString(Random.RandHelper(2) ? MIN_int32 : MAX_int32 - Random.RandHelper(9));
					else Default = LexToString((Random.RandHelper(2) ? -1ll : 1ll) * (9007199254740991ll - Random.RandHelper(9)));
					Item += TEXT(",\"default\":") + Default;
				}
				Items.Add(Item + TEXT("}"));
			}
			return FString::Join(Items, TEXT(","));
		};
		const FString In = Fields(Inputs, true), Out = Fields(Outputs, false);
		const TCHAR* Shapes[] = { TEXT("many"), TEXT("one"), TEXT("optional") };
		if (!Cardinality) Cardinality = Shapes[Random.RandHelper(3)];
		Result.Json = FString::Printf(TEXT("{\"id\":\"%s\",\"version\":1,\"mode\":\"%s\",\"parameters\":[%s]"), *Id,
			Result.bWrite ? TEXT("write") : TEXT("read"), *In);
		if (Outputs) Result.Json += FString::Printf(TEXT(",\"cardinality\":\"%s\",\"columns\":[%s]"), Cardinality, *Out);
		Result.Json += TEXT("}");
		return Result;
	}

	inline bool SaveProfile(const FScratch& Scratch, const FString& Profile, TConstArrayView<FContractText> Contracts)
	{
		bool bSaved = Scratch.Save(TEXT("profile.json"), FString::Printf(TEXT("{\"format\":1,\"id\":\"%s\"}"), *Profile));
		for (const auto& Item : Contracts)
		{
			const FString Base = (Item.bWrite ? TEXT("commands/") : TEXT("queries/")) + Item.Id;
			bSaved &= Scratch.Save(Base + TEXT(".contract.json"), Item.Json) && Scratch.Save(Base + TEXT(".sql"), TEXT("SELECT 1;\n"));
		}
		return bSaved;
	}

	/** A Blueprint with the few graph edits that these tests need. In memory, unless a content folder is given. */
	struct FGraph
	{
		FAutomationTestBase& Test;
		UBlueprint* Blueprint = nullptr;
		UEdGraph* Events = nullptr;

		explicit FGraph(FAutomationTestBase& InTest, const FString& Folder = {}) : Test(InTest)
		{
			const FString Name = TEXT("BP_Stress_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
			UPackage* Package = CreatePackage(*((Folder.IsEmpty() ? TEXT("/Temp") : Folder) / Name));
			if (Folder.IsEmpty()) Package->SetFlags(RF_Transient);
			Blueprint = FKismetEditorUtilities::CreateBlueprint(UESQLStressProbe::StaticClass(), Package, *Name,
				BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
			if (Folder.IsEmpty()) Blueprint->SetFlags(RF_Transient);
			Events = FBlueprintEditorUtils::FindEventGraph(Blueprint);
		}

		/** Edits an existing graph, such as a level's. */
		FGraph(FAutomationTestBase& InTest, UBlueprint* Owner) : Test(InTest), Blueprint(Owner), Events(FBlueprintEditorUtils::FindEventGraph(Owner)), bOwned(false) {}

		~FGraph()
		{
			if (!bOwned) return;
			Blueprint->ClearFlags(RF_Standalone);
			Blueprint->GetPackage()->SetDirtyFlag(false);
		}

		template<class T, class Setup>
		T* Add(Setup Configure)
		{
			FGraphNodeCreator<T> Creator(*Events);
			T* Node = Creator.CreateNode();
			Configure(*Node);
			Creator.Finalize();
			return Node;
		}

		UK2Node_ESQLContract* Contract(const ESQL::Bindings::FEntry& Entry)
		{
			return Add<UK2Node_ESQLContract>([&](auto& Node){ Node.Configure(Entry); });
		}

		UK2Node_Event* Fetch()
		{
			return Add<UK2Node_Event>([](auto& Node)
			{
				Node.EventReference.SetExternalMember(TEXT("Fetch"), UESQLStressProbe::StaticClass());
				Node.bOverrideFunction = true;
			});
		}

		bool Link(UK2Node* A, FName Out, UK2Node* B, FName In)
		{
			auto* From = A->FindPin(Out, EGPD_Output);
			auto* To = B->FindPin(In, EGPD_Input);
			return Test.TestTrue(FString::Printf(TEXT("Connect %s to %s"), *Out.ToString(), *In.ToString()),
				From && To && GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(From, To));
		}

		UK2Node_AsyncAction* Async(UClass* Owner, FName Function)
		{
			return Add<UK2Node_AsyncAction>([&](auto& Node){ Node.InitializeProxyFromFunction(Owner->FindFunctionByName(Function)); });
		}

		UK2Node_MakeStruct* Make(UScriptStruct* Type)
		{
			return Add<UK2Node_MakeStruct>([&](auto& Node){ Node.StructType = Type; });
		}

		bool Set(UK2Node* Node, FName Name, const FString& Value)
		{
			auto* Pin = Node->FindPin(Name, EGPD_Input);
			if (Pin) GetDefault<UEdGraphSchema_K2>()->TrySetDefaultValue(*Pin, Value);
			return Test.TestTrue(TEXT("Literal ") + Name.ToString(), Pin && Pin->DefaultValue.Equals(Value));
		}

		UK2Node_CallFunction* Call(FName Function)
		{
			return Add<UK2Node_CallFunction>([&](auto& Node){ Node.SetFromFunction(UESQLStressProbe::StaticClass()->FindFunctionByName(Function)); });
		}

		bool Compile()
		{
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
			FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipFiBSearchMetaUpdate);
			return Blueprint->Status == BS_UpToDate && Blueprint->GeneratedClass;
		}

	private:
		bool bOwned = true;
	};
}
