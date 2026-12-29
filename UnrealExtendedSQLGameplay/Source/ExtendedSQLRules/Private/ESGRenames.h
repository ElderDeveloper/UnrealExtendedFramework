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
	/** Luggage speaks of everything as home has called it at the departure. Either world can give new names during the journey,
	 * and an old one can mean something else by then. So these steps are taken in their order, or all of them back, and in
	 * each of them two names change places. */
	void Translate(const FESGContext& C, TArrayView<const TSharedPtr<FJsonValue>> Steps, bool bBack, FJsonObject& Records);
}
