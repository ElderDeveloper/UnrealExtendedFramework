// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/Screens/ESQLScreenBlueprintGraph.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "BlueprintEditorModule.h"
#include "ESQLCodegen.h"
#include "ESQLCook.h"
#include "ESQLRead.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GameFramework/Actor.h"
#include "K2Node_ESQLContract.h"
#include "K2Node_Event.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "Subsystems/AssetEditorSubsystem.h"

namespace ESQL::Window::Graph
{
namespace
{
	const ESQL::Bindings::FEntry* Find(const TArray<ESQL::Bindings::FEntry>& Entries, const FString& Profile, const FString& Id)
	{
		return Entries.FindByPredicate([&](const auto& Item) { return Item.Profile.Equals(Profile) && Item.Shape.Id.Equals(Id); });
	}

	UBlueprint* NewActor(UPackage* Package, FName Name)
	{
		return FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), Package, Name, BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	}

	UK2Node_ESQLContract* Spawn(UEdGraph& Graph, const ESQL::Bindings::FEntry& Entry, FVector2f At)
	{
		FGraphNodeCreator<UK2Node_ESQLContract> Creator(Graph);
		auto* Node = Creator.CreateNode();
		Node->Configure(Entry);
		Node->NodePosX = FMath::GridSnap(FMath::RoundToInt(At.X), 16);
		Node->NodePosY = FMath::GridSnap(FMath::RoundToInt(At.Y), 16);
		Creator.Finalize();
		return Node;
	}

	bool IsRegistered(const FString& SourceDirectory)
	{
		return GetDefault<UESQLCookSettings>()->SourceDirectories.ContainsByPredicate([&](const FString& Entry)
		{
			return FPaths::IsSamePath(FPaths::ConvertRelativePathToFull(FPaths::IsRelative(Entry) ? FPaths::ProjectDir() / Entry : Entry), FPaths::ConvertRelativePathToFull(SourceDirectory));
		});
	}
}

FString KindOf(const FEdGraphPinType& Type)
{
	using Schema = UEdGraphSchema_K2;
	if (Type.PinCategory == Schema::PC_Exec) return TEXT("exec");
	if (Type.PinCategory == Schema::PC_String) return TEXT("text");
	if (Type.PinCategory == Schema::PC_Text) return TEXT("localized");
	if (Type.PinCategory == Schema::PC_Int64) return TEXT("int64");
	if (Type.PinCategory == Schema::PC_Int) return TEXT("int32");
	if (Type.PinCategory == Schema::PC_Real) return TEXT("double");
	if (Type.PinCategory == Schema::PC_Boolean) return TEXT("bool");
	const auto* Struct = Type.PinSubCategoryObject.Get();
	if (Struct == FESQLBytes::StaticStruct()) return TEXT("bytes");
	if (Struct == FEFJsonValue::StaticStruct()) return TEXT("json");
	return Struct == FESQLRecord::StaticStruct() ? TEXT("rows") : TEXT("result");
}

TArray<FPin> PinsOf(const UK2Node_ESQLContract& Node)
{
	TArray<FPin> Result;
	for (const auto* Pin : Node.Pins)
	{
		if (Pin->bHidden || Pin->ParentPin) continue;
		auto& Out = Result.AddDefaulted_GetRef();
		Out.bInput = Pin->Direction == EGPD_Input;
		Out.Kind = KindOf(Pin->PinType);
		Out.bArray = Pin->PinType.IsArray();
		Out.Id = Pin->PinName.ToString();
		Out.bNull = Out.Id.RemoveFromStart(TEXT("SQLNull_"));
		if (!Out.bNull && !Out.Id.RemoveFromStart(TEXT("SQLValue_"))) Out.Id.Reset();
		Out.Name = Pin->PinName == UEdGraphSchema_K2::PN_Execute ? TEXT("Exec") : Pin->PinName == UEdGraphSchema_K2::PN_Then ? TEXT("Then") :
			Out.Id.IsEmpty() ? FName::NameToDisplayString(Pin->PinFriendlyName.IsEmpty() ? Pin->PinName.ToString() : Pin->PinFriendlyName.ToString(), false) : Pin->PinFriendlyName.ToString();
	}
	return Result;
}

const TArray<FPin>& FModel::Pins(const FString& Profile, const FString& ContractJson, FString& Error)
{
	if (!Known.Equals(ContractJson, ESearchCase::CaseSensitive))
	{
		Known = ContractJson;
		Problem.Reset();
		ESQL::Bindings::FEntry Entry;
		Entry.Profile = Profile;
		Entry.Json = ContractJson;
		if (!ESQL::DescribeContract(ContractJson, Entry.Shape)) Problem = TEXT("Unreal cannot read this contract.");
		else
		{
			// Pins that depend on the class, such as the world, need a Blueprint around the graph.
			if (!Owner) Owner.Reset(NewActor(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("ESQLPreview"))));
			auto* Graph = FBlueprintEditorUtils::FindEventGraph(Owner.Get());
			auto* Node = Spawn(*Graph, Entry, FVector2f::ZeroVector);
			List = PinsOf(*Node);
			Graph->RemoveNode(Node);
			Node->MarkAsGarbage();
		}
	}
	Error = Problem;
	return List;
}

TArray<UEdGraph*> OpenGraphs()
{
	TArray<UEdGraph*> Result;
	auto* Editors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!Editors) return Result;
	for (UObject* Asset : Editors->GetAllEditedAssets())
	{
		auto* Blueprint = Cast<UBlueprint>(Asset);
		const auto Editor = Blueprint ? FKismetEditorUtilities::GetIBlueprintEditorForObject(Blueprint, false) : nullptr;
		if (!Editor) continue;
		// The graph in front, else the event graph. A function cannot wait for a query.
		UEdGraph* Graph = Editor->GetFocusedGraph();
		const auto* Default = GetDefault<UK2Node_ESQLContract>();
		if (!Graph || !Graph->GetSchema()->IsA<UEdGraphSchema_K2>() || !Default->IsCompatibleWithGraph(Graph)) Graph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
		if (Graph && Default->IsCompatibleWithGraph(Graph)) Result.Add(Graph);
	}
	return Result;
}

EReady Check(const FString& SourceDirectory, const FString& Profile, const FString& Id, const FString& ContractJson, FString& Reason)
{
	TArray<ESQL::Bindings::FEntry> Entries;
	FString Error;
	if (!IsRegistered(SourceDirectory))
	{
		Reason = TEXT("Unreal does not know this SQL project yet. Register it to use its queries in Blueprints.");
		return EReady::NotRegistered;
	}
	ESQL::Bindings::FEntry Draft;
	const bool bFound = ESQL::Bindings::Discover(Entries, Error);
	const auto* Entry = Find(Entries, Profile, Id);
	if (Entry && ESQL::DescribeContract(ContractJson, Draft.Shape) && ESQL::Bindings::Signature(Entry->Shape) == ESQL::Bindings::Signature(Draft.Shape)) return EReady::Yes;
	Reason = bFound ? TEXT("A Blueprint uses the published query. Publish your changes first.") : Error;
	return EReady::NotPublished;
}

bool Register(const FString& SourceDirectory, FString& Error)
{
	auto* Settings = GetMutableDefault<UESQLCookSettings>();
	if (IsRegistered(SourceDirectory)) return true;
	FString Path = FPaths::ConvertRelativePathToFull(SourceDirectory);
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	if (Path.StartsWith(Root)) Path.RightChopInline(Root.Len());
	Settings->SourceDirectories.Add(Path);
	TArray<ESQL::Bindings::FEntry> Entries;
	if (ESQL::Bindings::Discover(Entries, Error))
	{
		if (Settings->TryUpdateDefaultConfigFile()) { UESQLCodegen::RefreshSQLNodes(); return true; }
		Error = TEXT("Could not write the project settings. Check out DefaultEditor.ini and try again.");
	}
	Settings->SourceDirectories.Pop();
	return false;
}

UEdGraphNode* Place(UEdGraph& Graph, const FString& Profile, const FString& Id, FString& Error)
{
	TArray<ESQL::Bindings::FEntry> Entries;
	if (!ESQL::Bindings::Discover(Entries, Error)) return nullptr;
	const auto* Entry = Find(Entries, Profile, Id);
	auto* Blueprint = FBlueprintEditorUtils::FindBlueprintForGraph(&Graph);
	if (!Entry || !Blueprint)
	{
		Error = Entry ? TEXT("This graph belongs to no Blueprint.") : TEXT("Publish this query first.");
		return nullptr;
	}
	// Right of everything that is there, so the new node covers nothing.
	FVector2f At(0, 0);
	bool bFirst = true;
	for (const UEdGraphNode* Node : Graph.Nodes)
	{
		if (!Node) continue;
		const FVector2f Corner(Node->NodePosX + FMath::Max(Node->NodeWidth, 240) + 64.f, Node->NodePosY);
		if (bFirst || Corner.X > At.X) At.X = Corner.X;
		if (bFirst || Corner.Y < At.Y) At.Y = Corner.Y;
		bFirst = false;
	}
	const FScopedTransaction Transaction(FText::FromString(TEXT("Add SQL query ") + Id));
	Blueprint->Modify();
	Graph.Modify();
	auto* Node = Spawn(Graph, *Entry, At);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
	return Node;
}

UEdGraphNode* Create(const FString& Folder, const FString& Name, const FString& Profile, const FString& Id, FString& Error)
{
	const FString Path = Folder.TrimStartAndEnd() / Name.TrimStartAndEnd();
	FText Reason;
	if (!FPackageName::IsValidLongPackageName(Path, false, &Reason) || !FName(*Name).IsValidObjectName(Reason))
	{
		Error = Reason.ToString();
		return nullptr;
	}
	if (FPackageName::DoesPackageExist(Path) || FindPackage(nullptr, *Path))
	{
		Error = Path + TEXT(" already exists.");
		return nullptr;
	}
	UPackage* Package = CreatePackage(*Path);
	auto* Blueprint = NewActor(Package, *Name.TrimStartAndEnd());
	auto* Graph = Blueprint ? FBlueprintEditorUtils::FindEventGraph(Blueprint) : nullptr;
	if (!Graph)
	{
		Error = TEXT("Unreal could not create the Blueprint.");
		return nullptr;
	}
	const FName Event(TEXT("ReceiveBeginPlay"));
	auto* Begin = FBlueprintEditorUtils::FindOverrideForFunction(Blueprint, AActor::StaticClass(), Event);
	int32 Y = 0;
	if (!Begin) Begin = FKismetEditorUtilities::AddDefaultEventNode(Blueprint, Graph, Event, AActor::StaticClass(), Y);
	auto* Node = Place(*Graph, Profile, Id, Error);
	if (Node && Begin)
	{
		// Unreal places the event greyed out until somebody uses it.
		Begin->SetEnabledState(ENodeEnabledState::Enabled);
		Begin->NodeComment.Reset();
		Begin->bCommentBubbleVisible = false;
		Node->NodePosX = Begin->NodePosX + 304;
		Node->NodePosY = Begin->NodePosY;
		GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(Begin->FindPin(UEdGraphSchema_K2::PN_Then), Node->FindPin(UEdGraphSchema_K2::PN_Execute));
	}
	FKismetEditorUtilities::CompileBlueprint(Blueprint);
	FAssetRegistryModule::AssetCreated(Blueprint);
	Package->MarkPackageDirty();
	return Node;
}

void Show(const UObject& Object) { FKismetEditorUtilities::BringKismetToFocusAttentionOnObject(&Object); }
}
