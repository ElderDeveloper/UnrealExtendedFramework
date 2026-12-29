// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

/** Shared, immutable result of lexing one source or translation. No Slate or asset access. */
namespace EELocFormat
{
	struct FSpan
	{
		int32 Start;
		int32 Length;
		/** Modifier syntax must survive pseudo-localization but can vary between cultures. */
		bool bExpose;
	};

	struct FProblem
	{
		FString Message;
		int32 Start = INDEX_NONE;
		int32 Length = 0;
		bool bRichText = false;
		bool bSource = false;
	};

	struct FToken
	{
		FString Value;
		int32 Start;
		/** Branch name -> index into the pattern's flat list of sub-expressions. */
		TMap<FString, int32> Branches;
		int32 ModifierEnd = INDEX_NONE;
	};

	struct FExpression
	{
		int32 Start = 0;
		int32 End = 0;
		TArray<FToken> Arguments;
		TArray<FToken> Sequential;
		TArray<FToken> Tags;
	};

	struct FPattern
	{
		explicit FPattern(const FString& Text);

		/** Source-order, disjoint ranges. Transform only text between them. */
		TArray<FSpan> Spans;
		TArray<FExpression> Expressions;
		FProblem Error;

		/** Returns the first incompatible token, including nested modifier branches. */
		FProblem Compare(const FPattern& Translation) const;
	};
}

#endif // WITH_EDITOR
