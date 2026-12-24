// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLPolicy.h"

/** The audience rules that the project writes in C++. The Replication tab offers them and shows what they allow.
 * Register the same rules here that the game passes to FESQLPolicy::Compile. */
class EXTENDEDSQLEDITOR_API FESQLAudiences final
{
public:
	/** Keep the token and unregister it before the project's module unloads. Invalid when the rule has no function or is registered already. */
	static FGuid Register(const FESQLAudienceRule& Rule);
	static bool Unregister(FGuid Token);
	static TArray<FESQLAudienceRule> All();
};
