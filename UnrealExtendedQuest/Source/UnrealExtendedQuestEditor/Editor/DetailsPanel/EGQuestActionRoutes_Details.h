// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "IDetailCustomization.h"

class UEGQuestActionRoutes;
struct FEFGameplayAction;

namespace EGQuestRoutePreview
{
	enum class EIssue : uint8 { Incomplete, InvalidAudience, Duplicate, Shadowed };

	struct FIssue
	{
		EIssue Kind;
		int32 Index;
		int32 Blocker = INDEX_NONE;
	};

	struct FResult
	{
		int32 Winner = INDEX_NONE;
		TArray<int32> Suppressed;
		TArray<FIssue> Issues;
	};

	/** The selected sample and the asset-wide audit are independent. No message is dispatched. */
	FResult Analyze(const UEGQuestActionRoutes& Asset, const FEFGameplayAction& Sample);
}

class FEGQuestActionRoutes_Details final : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance() { return MakeShared<FEGQuestActionRoutes_Details>(); }
	void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
};
