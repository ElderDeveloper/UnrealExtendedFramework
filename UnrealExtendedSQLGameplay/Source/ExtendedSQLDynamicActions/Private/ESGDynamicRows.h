// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGDynamicTypes.h"

// Families of the module dynamic_actions. One thing is one row, so a change writes what changed:
//   definitions  action                              the published definition
//   library      template|name, modifier|name        shared parts of definitions
//   live         source                              a source that reads its stacks from other features
//   holders      player                              input revision and input slots
//   sources      player|kind|source                  pushed grants
//   cached       player|action                       which build is current
//   builds       digest                              an immutable compiled build, shared by all who use it
//   activations  activation                          work that is running or still owed
//   closed       activation                          the last results, for a late reply
//   memory       owner|player|key, object|holder|key counters, cooldowns and charges
//   scopes       object|holder, run|holder, world|holder
//   checkpoints  player|resource
//   drafts       draft                               a choice between upgrades
//   withdrawn    action|name, modifier|name, ...     the last revision of something that left the catalog
namespace ESG::Dynamic
{
	/** True for a request of a player and for the question of a viewer. */
	inline bool IsGuest(const FESGContext& C) { return C.bResolvedIntent || C.VisibleQuestions; }
	const FRow* Family(const FESGContext& C, const TCHAR* Name);
	const FRow* FindRow(const FESGContext& C, const TCHAR* Name, const FString& Key);
	/** The row for changes. Any command may replace rows, so ask again after each one. */
	FRow& ChangeRow(FESGContext& C, const TCHAR* Name, const FString& Key);
	void DropRow(FESGContext& C, const TCHAR* Name, const FString& Key);

	/** Grants of one player from the current rows and from the layout of an older save. */
	void EachSource(const FESGContext& C, const FString& Player, TFunctionRef<void(const FString& Label, const FRow& Source)> Visit);
	FString SourceKey(const FString& Player, const FString& Kind, const FString& Source);
	int64 InputRevision(const FESGContext& C, const FString& Player);
	/** Move the parts of an old holder row into rows of their own before the first change. */
	void AdoptHolder(FESGContext& C, const FString& Player);
	void AdoptScope(FESGContext& C, const FString& Key);
	/** True while a row still has the layout of an older release. */
	bool IsOldActivation(const FRow& Row);
	void AdoptActivation(FESGContext& C, const FString& Key);

	bool SharedScope(const FString& Kind);
	const FRow* FindMemory(const FESGContext& C, const FString& Key);
	FRow& ChangeMemory(FESGContext& C, const FString& Key);
	/** Drop all counters whose key begins with a prefix. */
	void ForgetMemory(FESGContext& C, const FString& Prefix);

	/** Store a compiled build once. The same content gives the same key. */
	FString KeepBuild(FESGContext& C, const FNode& Build);
	/** Null as well when the stored content no longer has the digest under which it was saved. */
	TSharedPtr<FRow> FindBuild(const FESGContext& C, const FString& Key);
	/** Drop a build that neither a running activation nor a current cache entry uses. */
	void ReleaseBuild(FESGContext& C, const FString& Key);
	FString DigestOf(const FRow& Row);
	/** An ID that depends on the whole text. Two texts never share one in practice. */
	FString DigestText(const FString& Text, TCHAR First);

	/** An ended activation leaves as soon as nothing is owed. A small result stays for a while. */
	bool TryClose(FESGContext& C, const FString& Key);
	static constexpr int32 MaxClosed = 256;
	static constexpr int32 MaxCached = 256;
	/** Characters of the cached builds that nothing else needs. A whole world has room for 4 MB in the shipped profile. */
	static constexpr int64 MaxCachedSize = 512 * 1024;
}
