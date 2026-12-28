// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

namespace ESG::Items
{
	/** Join one declared field of two stacks that become one. Pure: it only reads its arguments and returns the
	 * same value every time. False keeps the two stacks apart. Units say how many copies carry each value. */
	using FMixField = bool (*)(const FJsonValue& Held, int64 HeldUnits, const FJsonValue& Incoming, int64 IncomingUnits, TSharedPtr<FJsonValue>& Joined);

	/** Offer a project's own rule as "merge":"custom_name" in the fields of an item. Register it at module startup,
	 * before a world opens, on the server and in every tool that evaluates plans. */
	EXTENDEDSQLITEMS_API bool RegisterMixing(const FString& Name, FMixField Mix);
	EXTENDEDSQLITEMS_API void UnregisterMixing(const FString& Name);
}
