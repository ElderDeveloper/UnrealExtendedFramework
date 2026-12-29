// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

namespace ESG::Travel
{
	/** Whether the records of a kind can go from one character to another. */
	enum class EHands : uint8
	{
		/** No feature has declared this kind. It is a matter of the project. */
		Unknown,
		/** They describe the character, such as its facts and effects. */
		Own,
		/** The key is the thing. */
		Changing
	};
	EHands HandsOf(const FString& Kind);
	/** The feature that has declared this kind of record, or nothing. */
	FString FeatureOf(const FString& Kind);
}
