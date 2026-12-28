// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGContext.h"

namespace ESG
{
	/** "@issuer" stands for whoever runs an operation. Null, or the arguments with the name filled in. Steps and conditions
	 * among them keep it. They have an issuer of their own when they run. */
	TSharedPtr<FJsonObject> NameIssuer(const FJsonObject& Args, const FString& Issuer);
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
