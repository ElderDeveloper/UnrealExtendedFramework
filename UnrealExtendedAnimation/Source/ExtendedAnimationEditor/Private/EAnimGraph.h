// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphSchema.h"
#include "UObject/StrongObjectPtr.h"
#include "EAnimGraph.generated.h"

class SGraphEditor;
class UEAnimMotionProgram;

UCLASS(Transient)
class UEAnimGraphNode : public UEdGraphNode
{
	GENERATED_BODY()
public:
	FName List, Id;
	FString Title;
	FLinearColor Tint;
	virtual FText GetNodeTitle(ENodeTitleType::Type Type) const override { return FText::FromString(Title); }
	virtual FLinearColor GetNodeTitleColor() const override { return Tint; }
	virtual bool CanUserDeleteNode() const override { return false; }
	virtual bool CanDuplicateNode() const override { return false; }
};

UCLASS(Transient)
class UEAnimGraph : public UEdGraph
{
	GENERATED_BODY()
public:
	TFunction<void(FName, FName)> Connect;
};

UCLASS(Transient)
class UEAnimGraphSchema : public UEdGraphSchema
{
	GENERATED_BODY()
public:
	virtual const FPinConnectionResponse CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const override;
	virtual bool TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const override;
	virtual FLinearColor GetPinTypeColor(const FEdGraphPinType& Type) const override { return FLinearColor(.2f,.84f,.69f); }
	// Projection of the rules table. Deletion and replacement must go through that model.
	virtual void BreakNodeLinks(UEdGraphNode& Target) const override {}
	virtual void BreakPinLinks(UEdGraphPin& Target, bool bNotify) const override {}
	virtual void BreakSinglePinLink(UEdGraphPin* Source, UEdGraphPin* Target) const override {}
};

struct FEAnimGraphView
{
	TStrongObjectPtr<UEAnimGraph> Graph;
	TSharedPtr<SGraphEditor> Widget;
	FString LayoutSection;
	bool bSelecting = false;

	void Create(UEAnimMotionProgram& Program, TFunction<void(FName, FName)> OnConnect,
		TFunction<void(FName, FName)> OnSelect);
	void Rebuild(const UEAnimMotionProgram& Program);
	void Highlight(FName List, FName Id);
	void SaveLayout() const;
};
