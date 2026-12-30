// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Misc/Paths.h"

namespace ESQL
{
	/** A completed publication or reconciliation of a Workbench project in this editor.
	 * Revision is the published source revision if available. No draft contents travel here. */
	struct FWorkbenchPublication
	{
		FString Source;
		FString Work;
		FString Revision;
	};

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnWorkbenchPublished, const FWorkbenchPublication&);
	/** Called on the editor thread after the workspace has been unlocked. Queue reads
	 * for the next safe editor tick so a publisher can finish updating its own view. */
	EXTENDEDSQLEDITOR_API FOnWorkbenchPublished& OnWorkbenchPublished();
}

/** A slow read that runs beside the editor. Ask Poll once a frame until it is true. Dropping the last reference cancels it. */
class EXTENDEDSQLEDITOR_API FESQLCall
{
public:
	~FESQLCall();

	/** True once there is a result or an error. */
	bool Poll();
	void Cancel();

	/** Null after a failure. */
	TSharedPtr<FJsonObject> Result;
	FString Error;

private:
	friend class FESQLWorkbench;
	int32 Id = 0;
	double CancelTime = 0;
	bool bDone = false;
};

/** Editor and commandlet clients use the same source, working file and on-disk draft.
 * Operations are explicit, synchronous barriers. The tool holds no open handle between calls. */
class EXTENDEDSQLEDITOR_API FESQLWorkbench
{
public:
	/** Use the same local directory for programmatic edits and the editor window. */
	static FESQLWorkbench ForSource(const FString& SourceDirectory);

	explicit FESQLWorkbench(const FString& SourceDirectory = FPaths::ProjectDir() / TEXT("Database"),
		const FString& WorkDirectory = FPaths::ProjectSavedDir() / TEXT("ExtendedSQL/Database"));

	/** Sync and recovery always verify checkout before replacing source files. */
	bool Run(const FString& Action, TSharedRef<FJsonObject> Request,
		TSharedPtr<FJsonObject>& OutResult, FString& OutError) const;

	/** For read actions that can take seconds. The editor and other actions go on meanwhile. */
	TSharedRef<FESQLCall> Start(const FString& Action, TSharedRef<FJsonObject> Request) const;

	const FString& GetSourceDirectory() const { return Source; }
	const FString& GetWorkDirectory() const { return Work; }

private:
	FString Source;
	FString Work;
	bool Execute(const FString& Action, TSharedRef<FJsonObject> Request,
		TSharedPtr<FJsonObject>& OutResult, FString& OutError) const;
};
