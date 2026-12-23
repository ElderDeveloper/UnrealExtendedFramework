// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;

namespace ESQL
{
	bool Checkout(const FString& Directory, const TArray<FString>& Files, FString& Error);

	// One private candidate per preview or publication. The CLI rechecks all
	// original bytes under its own lock before using this recovered database.
	class FCandidate
	{
	public:
		FCandidate() = default;
		~FCandidate();
		FCandidate(const FCandidate&) = delete;
		FCandidate& operator=(const FCandidate&) = delete;
		bool Prepare(const FString& WorkDirectory, FJsonObject& Request, FString& Error);

	private:
		FString Scratch;
	};
}
