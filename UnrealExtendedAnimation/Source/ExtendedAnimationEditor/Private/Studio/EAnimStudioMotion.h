// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Attribute.h"
#include "Fonts/SlateFontInfo.h"

class SWidget;
struct FEAnimRule;

namespace EAnimStudio
{
	struct FStudioContext;
	namespace Motion
	{
		// Resolve the active source clock for the rule's group.
		TOptional<double> TriggerTime(const FStudioContext& C, const FEAnimRule& Rule);
		void OpenTransitionDialog(TSharedRef<FStudioContext> C, FName TemplateId = NAME_None, FName From = NAME_None, FName To = NAME_None);
		// Create a playable state in the selected group.
		void AddState(TSharedRef<FStudioContext> C);
		// Graph positions are stored by state name, per user.
		void RenameNode(const UObject& Program, FName Old, FName New);
		FSlateFontInfo NumberFont(float Pixels, bool bBold);
		// Rewind (0) or step by one baked sample on the current source clock.
		void Step(const TSharedRef<FStudioContext>& C, int32 Direction);
	}
	TSharedRef<SWidget> Graph(TSharedRef<FStudioContext> C);
	TSharedRef<SWidget> Timeline(TSharedRef<FStudioContext> C);
	// Inspect a frozen capture by sample without seeking or modifying the running actor.
	TSharedRef<SWidget> Timeline(TSharedRef<FStudioContext> C, TAttribute<int32> Sample, TFunction<void(int32)> SelectSample);
	// Optional local replay delay in seconds, never a measured wire latency.
	TSharedRef<SWidget> Timeline(TSharedRef<FStudioContext> C, TAttribute<TOptional<double>> ObserverDelay);
}
