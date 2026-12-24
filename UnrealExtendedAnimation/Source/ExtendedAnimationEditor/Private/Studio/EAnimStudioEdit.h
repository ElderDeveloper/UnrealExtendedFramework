// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UEAnimMotionProgram;
struct FEAnimLayer;
struct FEAnimRule;
struct FEAnimBody;
enum class EEAnimShape : uint8;
enum class EEAnimLayerMode : uint8;

namespace EAnimStudio
{
	struct FStudioContext;

	// Joints and sections index into imported geometry. Only their source may change them.
	bool IsImported(const UObject* Asset, FName List);
	// These screens keep a record list for navigation without showing its rows.
	bool ShowsRecords(FName Screen);
	bool CanPlay(FName Screen);
	bool HasPreview(FName Screen);

	// Give a new or copied row the bindings it needs for the document to compile.
	// Call inside the transaction that added it. Returns what is left for the user to do.
	FString SeedRecord(FStudioContext& Context, FName List, FName Id, FName Copied, FName Selected);

	// Modes run in their declared order, and priority sorts each mode. Array order has no effect.
	TArray<FName> LayerOrder(const UEAnimMotionProgram& Program);
	// Rows in the order the screen lists them.
	TArray<FName> RowOrder(UObject* Asset, FName List);
	bool MoveLayer(UEAnimMotionProgram& Program, FName Id, int32 Direction, FString& Reason);
	FString ModeName(EEAnimLayerMode Mode);
	// Refuse a mode that the compiler would reject, and say why.
	bool CanCompose(const UEAnimMotionProgram& Program, const FEAnimLayer& Layer, EEAnimLayerMode Mode, FString& Reason);
	FString ShapeName(EEAnimShape Shape);
	FString ShapeSize(const FEAnimBody& Body);
	// Keep the body's volume close, and make its three half-sizes describe the new shape exactly.
	void SetShape(FEAnimBody& Body, EEAnimShape Shape);
	// Cancel the previewed scene at this time, or let it continue. Optionally move the playhead there.
	void CancelScene(FStudioContext& C, TOptional<double> At, bool bSeek = false);
	// Transfers that still happen when the giver hands over at Beat: 1 or 0.
	int32 ExpectedTransfers(const FStudioContext& C, double Beat);
	// The rule's open interval in source milliseconds.
	FString WindowText(const FEAnimRule& Rule);
}
