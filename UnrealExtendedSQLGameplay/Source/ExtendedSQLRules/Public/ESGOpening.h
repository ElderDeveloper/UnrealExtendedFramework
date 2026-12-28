// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

/** What has to happen in a saved world after it was opened and before anyone plays: adopt new definitions,
 * end what does not outlive a session, release leases of a host that is gone. rule_open runs the work of all
 * features page by page. Other plans of the scope wait until it is done. */
namespace ESG::Opening
{
	/** One page of one feature. Do at most Budget pieces of work, each in Context.Attempt, take them from Budget
	 * and set bMore while something is left. Find the place in the rows themselves: the work may be interrupted
	 * at any page and starts again after a crash. It must never pay or grant twice. */
	using FOpen = void (*)(FESGContext& Context, int64& Budget, bool& bMore);
	EXTENDEDSQLRULES_API bool Register(const FString& Feature, FOpen Open);
	EXTENDEDSQLRULES_API void Unregister(const FString& Feature);
	/** Name a record that could not be repaired. It stays untouched, the world opens without it and the host
	 * receives the list. */
	EXTENDEDSQLRULES_API void Report(FESGContext& Context, const FString& Record, const FString& Reason);
	/** The opening that this scope is in or has last passed, empty before the first rule_open. It is another one after a
	 * restart and after new definitions were installed during play. Remember it to find your place in the pages. */
	EXTENDEDSQLRULES_API FString Session(const FESGContext& Context);
	/** The process that holds the world open. It stays the same when new definitions are installed during play. Store it
	 * in a row that must not outlive the players of now, such as a taken seat or a held key. */
	EXTENDEDSQLRULES_API FString Host(const FESGContext& Context);
	/** True while a world is opened by another process than before. Everybody has left it then. Only this ends seats,
	 * holds and leases. Otherwise the players are still there. */
	EXTENDEDSQLRULES_API bool IsNewHost(const FESGContext& Context);
	/** False while the pages of rule_open are not finished. */
	bool IsReady(const FJsonObject& Root);
	/** Host plans that run while the pages are not finished: the pages themselves, the cleaning that makes room for them and
	 * the question what fills the scope. */
	bool RunsWhileOpening(const FString& Action);
	/** True for the cleaning, for the page without work that begins a session and for one that gives a feature up. They may
	 * use the last rows of a full scope. */
	bool MakesRoom(const FJsonObject& Plan);
	/** False for a feature that has not finished its pages yet. */
	bool HasOpened(const FJsonObject& Root, const FString& Feature);
	/** Features in the order in which one builds on the other. Those of a project follow in order of their names. */
	TArray<FString> InOrder(TArray<FString> Features);
}
