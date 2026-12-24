// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWindowKit.h"
#include "ESQLWindowStyle.h"

/** The dotted area with nodes and wires, for the table diagram and the Blueprint preview. Positions are pixels at a scale of 1. */
namespace ESQL::Window
{
	/** One line of a node, 28 pixels high. With a command it is a control of the kind item. */
	FWidget Slot(const FString& Act, const FItems& Content, const FString& Tip = {}, bool bHighlight = false);
	/** The height of a node with this many lines, as the browser measures it. */
	float NodeHeight(int32 Slots);

	struct FNode
	{
		FString Id;
		FVector2f At = FVector2f::ZeroVector;
		float Width = 220;
		FItems Head;
		FLinearColor HeadColor = Style::Color(TEXT("#294765"));
		TArray<FWidget> Slots;
		/** Adds Head and Slots when the node comes into view, which keeps hundreds of nodes fast. Lines says how many slots will come. */
		TFunction<void(FNode&)> Fill;
		int32 Lines = 0;
		/** Sent by a click on the head, or with bControl on the whole node. */
		FString Act;
		/** Sent by a right click on the head. */
		FString Menu;
		/** The node itself is a control of the kind item. */
		bool bControl = false;
		/** Drawn with a blue frame. */
		bool bPick = false;
	};

	struct FWire
	{
		/** A start, then two handles and an end for every curve. */
		TArray<FVector2f> Path;
		FLinearColor Color = FLinearColor::White;
		float Width = 2;
		/** Dots at both ends. Transparent draws none. */
		FLinearColor Start = FLinearColor::Transparent, End = FLinearColor::Transparent;
	};

	struct FCanvas
	{
		/** Keeps the scroll position through a redraw. */
		FString Id;
		TArray<FNode> Nodes;
		FVector2f Size = FVector2f(850, 560);
		float Scale = 1;
		/** In the middle of a wider area instead of at its left edge. */
		bool bCenter = false;
		/** Asked again whenever a node moves. */
		TFunction<TArray<FWire>()> Wires;
		/** Dragging a head. Store the position, the wires follow. Unset: nodes stay where they are. */
		TFunction<void(const FString& Id, FVector2f At)> Moved;
	};
	FWidget Canvas(const FCanvas& Data);
	/** The size of the visible area, to compute a scale that fits. */
	FVector2f CanvasRoom(const FWidget& Root, const FString& Id);
	void ShowNode(const FWidget& Root, const FString& Id, const FString& Node);
}
