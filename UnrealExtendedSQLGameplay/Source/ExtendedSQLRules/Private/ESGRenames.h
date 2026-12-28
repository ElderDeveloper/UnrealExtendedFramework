// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

namespace ESG::Renames
{
	/** The names that content of one kind had before, each with the present one. Null if nothing was renamed. */
	const FJsonObject* Earlier(const FJsonObject& Root, const FString& Kind);
	/** Something new has this name now. It no longer leads to the renamed content. */
	void Forget(FESGContext& C, const FString& Kind, const FString& Name);
	/** A record from outside with the names that its content has today. */
	TSharedRef<FJsonObject> Today(const FESGContext& C, const FJsonObject& Row, const FString& Feature);
}
