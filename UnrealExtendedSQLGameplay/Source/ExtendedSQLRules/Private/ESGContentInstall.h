// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContent.h"

namespace ESG::Content
{
	const FKind* Find(const FString& Kind);
	/** All kinds in the order in which they are installed. */
	TArray<const FKind*> Kinds();
	/** The content for the session of this plan, or null when there is nothing to install. */
	TSharedPtr<const FContent> For(const FESGContext& Context);
	/** The part of rule_open that comes before all features. */
	void Open(FESGContext& Context, int64& Budget, bool& bMore);
	/** What was done with this content, for the answer of rule_open. */
	void Describe(const FESGContext& Context, FRow& Answer);
}
