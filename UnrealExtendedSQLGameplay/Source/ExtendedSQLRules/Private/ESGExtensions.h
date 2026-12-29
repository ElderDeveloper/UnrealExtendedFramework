// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGContext.h"

namespace ESG
{
	/** "@issuer" stands for whoever runs an operation, and "@new" for a name that nothing has had before. Null, or the
	 * arguments with the names filled in. Steps and conditions among them keep them. They are filled in when they run. */
	TSharedPtr<FJsonObject> NameIssuer(FESGContext& C, const FJsonObject& Args, const FString& Issuer);
	/** The same for a whole condition that is about to be asked. */
	void NameIssuerIn(TSharedPtr<FJsonValue>& Condition, const FString& Issuer);
	TSharedRef<FJsonObject> NameIssuerIn(const TSharedRef<FJsonObject>& Condition, const FString& Issuer);
}

namespace ESG::Extensions
{
	bool NativeQuestion(const FString& Name);
	bool Action(FESGContext& Context, const FJsonObject& Parameters);
	TSharedPtr<FJsonValue> Question(FESGContext& Context, const FJsonObject& Parameters);
}

void RegisterESGExtensions();
