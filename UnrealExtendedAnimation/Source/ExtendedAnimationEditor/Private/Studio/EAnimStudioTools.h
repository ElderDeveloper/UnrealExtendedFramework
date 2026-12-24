// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class SWidget;
class SVerticalBox;
struct FEditableTextBoxStyle;
struct FButtonStyle;
namespace EAnimStudio
{
	struct FStudioContext;
	// Capture the compiled program on a private editor-world handle. Never
	// replace a live recording or advance a PIE component.
	bool CapturePreview(TSharedRef<FStudioContext> C);
	void ClearValidationScan(FStudioContext& C);
	// Start a document's tools fresh. Unsaved project defaults belong to the project and stay revertible.
	void ResetTools(FStudioContext& C);
	TSharedRef<SWidget> Tools(TSharedRef<FStudioContext> C);
}

namespace EAnimStudio::StudioTools
{
	void Header(TSharedRef<SVerticalBox>, FName, const FString&, const FString&);
	void Jump(TSharedRef<FStudioContext>, TSharedRef<SVerticalBox>, FName, const FString&);
	TSharedRef<SVerticalBox> Section(TSharedRef<FStudioContext>, TSharedRef<SVerticalBox>, const FString&);
	TSharedRef<SWidget> DetailsTitle(TSharedRef<FStudioContext>);
	TSharedRef<SWidget> Badge(const FString&, uint32);
	TSharedRef<SWidget> ToolAction(const FString&, FName, TFunction<void()>, bool);
	const FEditableTextBoxStyle* EntryStyle();
	const FButtonStyle* ChoiceStyle();
}

namespace EAnimStudio::Quality
{
	// Elapsed CPU milliseconds in matching, consecutive pose batches for
	// direct, exact shared and hybrid evaluation. No extrapolated timings.
	struct FWorkloadTrace
	{
		TArray<double> Costs[3];
		int32 GroupSize = 1, GroupsPerFrame = 0;
		int32 Plan = INDEX_NONE, Inspected = INDEX_NONE;
		int32 Focus() const { return Inspected == INDEX_NONE ? Plan : Inspected; }
		int32 Peer() const { return Focus() == 2 || (Focus() == 0 && Plan == 2) ? 2 : 1; }
		// One frame per plot. A load that fits in a single batch plots every measured frame instead.
		int32 Window() const { return FMath::Min(Costs[0].Num(),FMath::Min(GroupsPerFrame < 2 ? 512 : GroupsPerFrame,512)); }
	};
	TSharedPtr<const FWorkloadTrace> WorkloadTrace(TSharedRef<FStudioContext> C);
	void InspectStrategy(TSharedRef<FStudioContext> C, int32 Strategy);
	void BudgetFields(TSharedRef<SVerticalBox> Stack, TSharedRef<FStudioContext> C);
	void CrowdLoad(TSharedRef<FStudioContext> C, TSharedRef<SVerticalBox> Body, TSharedRef<SVerticalBox> Details);
	void CrowdCandidates(TSharedRef<FStudioContext> C, TSharedRef<SVerticalBox> Body);
	TSharedRef<SWidget> LoadActions(TSharedRef<FStudioContext> C);
	TSharedRef<SWidget> WithWorkload(TSharedRef<FStudioContext> C, TSharedRef<SWidget> Content);
}
