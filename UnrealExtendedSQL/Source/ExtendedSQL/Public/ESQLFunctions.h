// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESQLStatement.h"

/** Register before loading named contracts. Close all sessions before unregistering.
 * esql_call('name', known, given) invokes a deterministic calculation on the connection's
 * owning thread. Use only the two immutable inputs. Never call into the engine or wait
 * for another thread. Return a null, integer, finite real or UTF-8 text result. */
namespace ESQLFunctions
{
	using FCall = TFunction<FESQLValue(const FString& Known, const FString& Given)>;
	EXTENDEDSQL_API bool Register(const FString& Name, FCall Calculation);
	EXTENDEDSQL_API bool Unregister(const FString& Name);
}
