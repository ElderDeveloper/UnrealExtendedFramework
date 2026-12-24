// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Misc/Paths.h"

/** Editor and commandlet clients use the same source, working file and on-disk draft.
 * Operations are explicit, synchronous barriers. No child holds an open handle between calls. */
class EXTENDEDSQLEDITOR_API FESQLWorkbench
{
public:
	/** Use the same local directory for programmatic edits and the editor window. */
	static FESQLWorkbench ForSource(const FString& SourceDirectory);

	explicit FESQLWorkbench(const FString& SourceDirectory = FPaths::ProjectDir() / TEXT("Database/Expedition"),
		const FString& WorkDirectory = FPaths::ProjectSavedDir() / TEXT("ExtendedSQL/Expedition"));

	/** Sync and recovery always verify checkout before replacing source files. */
	bool Run(const FString& Action, TSharedRef<FJsonObject> Request,
		TSharedPtr<FJsonObject>& OutResult, FString& OutError) const;

	const FString& GetSourceDirectory() const { return Source; }
	const FString& GetWorkDirectory() const { return Work; }

private:
	FString Source;
	FString Work;
	bool Execute(const FString& Action, TSharedRef<FJsonObject> Request,
		TSharedPtr<FJsonObject>& OutResult, FString& OutError) const;
};
