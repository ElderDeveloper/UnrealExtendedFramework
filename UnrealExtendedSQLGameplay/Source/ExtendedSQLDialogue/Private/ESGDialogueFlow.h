// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

namespace ESG::Dialogue
{
	bool PrepareGraph(FJsonObject& Nodes);
	bool Generate(FESGContext& C,const FJsonObject& A,TSharedPtr<FJsonObject>& Definition,FString& Contract);
	bool BindProviders(FJsonObject& S,const FJsonObject& Nodes);
	bool ProviderAvailable(const FJsonObject& S);
	bool CompatibleFrames(const FJsonObject& S,const FJsonObject& Nodes);
	bool RenamePinned(FJsonObject& S, const FJsonObject& Args, FJsonObject& State);
	FString MemoryKey(const FJsonObject& State, const FString& Key);
	bool BindArguments(FESGContext& C, FJsonObject& S, const FJsonObject& Entry, const FJsonObject& Args);
	bool Enter(FESGContext& C, FJsonObject& S, const FJsonObject& Call);
	bool Return(FESGContext& C, FJsonObject& S, const FJsonObject& End, FString& Next);
	bool BindLocals(FESGContext& C, const FJsonObject& S, FJsonObject& Plan);
	bool Route(FESGContext& C, const FJsonObject& S, const FJsonObject& N, const FString& Field, FString& To);
	bool SelectText(FESGContext& C, FJsonObject& S, const FJsonObject& N, const FString& Player, FJsonObject& Out);
	bool Caption(FESGContext& C, const FJsonObject& Frozen, const FString& Culture, FJsonObject& Out);
}
