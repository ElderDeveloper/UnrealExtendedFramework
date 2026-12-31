// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimGraph.h"

#include "EAnimProgram.h"
#include "GraphEditor.h"
#include "Misc/ConfigCacheIni.h"

const FPinConnectionResponse UEAnimGraphSchema::CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const
{
	if (A && B && A->Direction != B->Direction && A->GetOwningNode()->GetGraph() == B->GetOwningNode()->GetGraph()
		&& CastChecked<UEAnimGraphNode>(A->GetOwningNode())->List == "States"
		&& CastChecked<UEAnimGraphNode>(B->GetOwningNode())->List == "States")
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_MAKE, TEXT("Add a transition"));
	}
	return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, TEXT("Connect a state output to a state input."));
}

bool UEAnimGraphSchema::TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const
{
	if (CanCreateConnection(A,B).Response != CONNECT_RESPONSE_MAKE) return false;
	if (A->Direction == EGPD_Input) Swap(A,B);
	auto* View = CastChecked<UEAnimGraph>(A->GetOwningNode()->GetGraph());
	if (!View->Connect) return false;
	View->Connect(CastChecked<UEAnimGraphNode>(A->GetOwningNode())->Id, CastChecked<UEAnimGraphNode>(B->GetOwningNode())->Id);
	return true;
}

void FEAnimGraphView::Create(UEAnimMotionProgram& Program, TFunction<void(FName, FName)> OnConnect,
	TFunction<void(FName, FName)> OnSelect)
{
	Graph.Reset(NewObject<UEAnimGraph>());
	Graph->Schema = UEAnimGraphSchema::StaticClass();
	Graph->Connect = MoveTemp(OnConnect);
	LayoutSection = TEXT("ExtendedAnimation.Layout.") + Program.GetPathName();
	SGraphEditor::FGraphEditorEvents Events;
	Events.OnSelectionChanged.BindLambda([Select = MoveTemp(OnSelect)](const FGraphPanelSelectionSet& Nodes)
	{
		for (auto* Object : Nodes)
		{
			if (auto* Node = Cast<UEAnimGraphNode>(Object))
			{
				Select(Node->List, Node->Id);
				break;
			}
		}
	});
	SAssignNew(Widget, SGraphEditor).GraphToEdit(Graph.Get()).GraphEvents(Events);
	Rebuild(Program);
}

static FString LayoutKey(const UEAnimGraphNode& N)
{
	return N.List.ToString() + TEXT(".") + N.Id.ToString().Replace(TEXT("="),TEXT("_"));
}

void FEAnimGraphView::SaveLayout() const
{
	if (!Graph || !GConfig) return;
	for (UEdGraphNode* Base : Graph->Nodes)
	{
		if (auto* Node = Cast<UEAnimGraphNode>(Base))
		{
			GConfig->SetVector2D(*LayoutSection, *LayoutKey(*Node), FVector2D(Node->NodePosX, Node->NodePosY), GEditorPerProjectIni);
		}
	}
}

void FEAnimGraphView::Highlight(FName List, FName Id)
{
	if (!Widget || bSelecting) return;
	TGuardValue<bool> Guard(bSelecting, true);
	Widget->ClearSelectionSet();
	for (UEdGraphNode* Base : Graph->Nodes)
	{
		auto* Node = CastChecked<UEAnimGraphNode>(Base);
		if (Node->Id == Id && Node->List == List)
		{
			Widget->SetNodeSelection(Node, true);
			break;
		}
	}
}

void FEAnimGraphView::Rebuild(const UEAnimMotionProgram& Program)
{
	if (!Widget) return;
	TGuardValue<bool> Guard(bSelecting, true);
	SaveLayout();
	Widget->ClearSelectionSet();
	Graph->Nodes.Reset();
	auto MakeNode = [&](FName List, FName Id, const FString& Label, FLinearColor Color, FVector2D Position)
	{
		auto* Node = NewObject<UEAnimGraphNode>(Graph.Get(), NAME_None, RF_Transient | RF_Transactional);
		Node->CreateNewGuid();
		Node->List = List;
		Node->Id = Id;
		Node->Title = Label;
		Node->Tint = Color;
		GConfig->GetVector2D(*LayoutSection, *LayoutKey(*Node), Position, GEditorPerProjectIni);
		Node->NodePosX = FMath::RoundToInt(Position.X);
		Node->NodePosY = FMath::RoundToInt(Position.Y);
		Node->CreatePin(EGPD_Input, TEXT("State"), TEXT("In"))->bDefaultValueIsIgnored = true;
		Node->CreatePin(EGPD_Output, TEXT("State"), TEXT("Out"));
		Graph->AddNode(Node, false, false);
		return Node;
	};
	TMap<FName, UEAnimGraphNode*> States;
	for (const auto& State : Program.States)
	{
		const int32 i = States.Num();
		const bool bEntry = State.Id == Program.Entry;
		auto* Node = MakeNode(TEXT("States"), State.Id,
			FString::Printf(TEXT("%s%s\n%s"), bEntry ? TEXT("Entry  ") : TEXT(""), *State.Id.ToString(), *State.Clip.ToString()),
			bEntry ? FLinearColor(0,.65f,.4f) : FLinearColor(.08f,.35f,.60f), FVector2D(500*(i%3), 340*(i/3)));
		States.Add(State.Id, Node);
	}
	int32 Index = 0;
	for (const auto& Rule : Program.Rules)
	{
		auto* From = States.FindRef(Rule.From);
		auto* To = States.FindRef(Rule.To);
		const FString Label = FString::Printf(TEXT("%s  [%d]\n%s"), *Rule.Trigger.ToString(), Rule.Priority, *Rule.Id.ToString());
		auto* Node = MakeNode(TEXT("Rules"), Rule.Id, Label, FLinearColor(.57f,.28f,.08f),
			FVector2D(240 + 500*(Index%3), 110 + 340*(Index/3)));
		if (From) From->Pins[1]->MakeLinkTo(Node->Pins[0]);
		if (To) Node->Pins[1]->MakeLinkTo(To->Pins[0]);
		++Index;
	}
	Widget->NotifyGraphChanged();
}
