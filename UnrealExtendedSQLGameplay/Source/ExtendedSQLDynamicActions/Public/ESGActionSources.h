// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

/** Stacks of one modifier that another feature or the project owns. */
struct EXTENDEDSQLDYNAMICACTIONS_API FESGActionGrant
{
	/** Stable name of the giver, such as an equipped item. */
	FString Source;
	FString Modifier;
	int64 Stacks = 1, Layer = 0;
};

/** What a game adds to Dynamic Actions in C++. Register on the game thread before a world opens. */
namespace ESG
{
	/** Report what a player owns right now. The function only reads the rows of the scope and calls no game
	 * code, so a preview, a retry and a replay all see the same. Nothing of the answer is saved. */
	using FActionGrants = void (*)(const FJsonObject& Root, const FString& Player, int64 Now, TFunctionRef<void(const FESGActionGrant&)> Add);
	EXTENDEDSQLDYNAMICACTIONS_API bool RegisterActionSource(const FString& Kind, FActionGrants Read);
	EXTENDEDSQLDYNAMICACTIONS_API void UnregisterActionSource(const FString& Kind);

	/** Describe a step once for every definition: {"version":1,"type":"action","provider":"physics","params":{...},
	 * "inputs":{...},"outputs":{...},"continues":["hit","miss"]}. A definition writes {"use":"name","id":"shot"}.
	 * "work":5 says that one visit runs up to five commands. It counts that much in the budget of a pulse, so publication
	 * can refuse a graph that never fits. "reads":["attributes"] names features that must be loaded for it. Without them
	 * the definition is refused with its place. "thread":"game" is for a step that has to touch Unreal objects. The host
	 * plans on any thread, so such a step must be of "kind":"delivery" and is told after the commit.
	 * False for a description that contradicts itself or has a field that nobody reads. */
	EXTENDEDSQLDYNAMICACTIONS_API bool RegisterActionStep(const FString& Name, const FString& Description);
	EXTENDEDSQLDYNAMICACTIONS_API void UnregisterActionStep(const FString& Name);
}
