// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"

class UBlueprint;
class UEdGraph;
class UEdGraphNode;
class UK2Node_ESQLContract;
struct FEdGraphPinType;

/** What the Blueprint tab needs of Unreal's own Blueprint editor: the real node, the open graphs, and a place for the node. */
namespace ESQL::Window::Graph
{
	/** One pin as the real node shows it. */
	struct FPin
	{
		/** The pin ID of the contract. Empty for the pins that every node has. */
		FString Id;
		FString Name;
		/** text localized int64 int32 double json bool bytes, or exec, rows, result. */
		FString Kind;
		bool bInput = false, bArray = false;
		/** The tick that says whether a nullable value is NULL. */
		bool bNull = false;
	};
	FString KindOf(const FEdGraphPinType& Type);
	TArray<FPin> PinsOf(const UK2Node_ESQLContract& Node);

	/** Builds the plugin's node for a contract that may not be saved yet, without a graph on the screen. */
	class FModel
	{
	public:
		/** Empty with a reason when the contract is not valid. The pins of the last contract are kept. */
		const TArray<FPin>& Pins(const FString& Profile, const FString& ContractJson, FString& Error);
	private:
		TStrongObjectPtr<UBlueprint> Owner;
		FString Known, Problem;
		TArray<FPin> List;
	};

	/** The graphs that are open in the editor and can hold the node. */
	TArray<UEdGraph*> OpenGraphs();

	/** Whether Unreal can use this contract now. The reason tells what to do. */
	enum class EReady : uint8 { Yes, NotRegistered, NotPublished };
	EReady Check(const FString& SourceDirectory, const FString& Profile, const FString& Id, const FString& ContractJson, FString& Reason);
	/** Adds the project to the cooking settings, as New SQL project does. */
	bool Register(const FString& SourceDirectory, FString& Error);

	/** Places the published contract in a graph, as the graph's own menu does. One undo step. */
	UEdGraphNode* Place(UEdGraph& Graph, const FString& Profile, const FString& Id, FString& Error);
	/** A new Actor Blueprint whose Begin Play runs the query. */
	UEdGraphNode* Create(const FString& Folder, const FString& Name, const FString& Profile, const FString& Id, FString& Error);
	void Show(const UObject& Object);
}
