// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if EXTENDED_DEBUG_ENABLED
#include "EDbgScenario.h"

class AActor;
class UEDbgSubsystem;

enum class EEDbgRequestStage : uint8 { Sent, Accepted, Rejected, Applied, Disconnected };

/** No slot label, thumbnail, account or serialized game data. */
struct FEDbgSaveSummary
{
	int32 SchemaVersion = 0;
	FString Map;
	int64 Sequence = 0;
	/** Optional container version, independent of the game's schema. Older providers omit it. */
	int32 FileFormat = INDEX_NONE;
};

/** Keep one of these alongside the project's approved visual test scenario. Rectangles are half-open. */
struct EXTENDEDDEBUG_API FEDbgVisualScenario
{
	FString Id;
	FString Camera;
	FString Graphics;
	FString Platform;
	FIntPoint Size = FIntPoint::ZeroValue;
	TArray<FIntRect> Masks;
	uint8 ChannelTolerance = 0;
	double AllowedFraction = 0;
	double SettleSeconds = 0.5;
	bool IsValid() const;
};

struct EXTENDEDDEBUG_API FEDbgImageComparison
{
	int32 Compared = 0;
	int32 Changed = 0;
	bool bPassed = false;
	TArray<FColor> Difference;
	static bool Compare(const FEDbgVisualScenario& Scenario, TConstArrayView<FColor> Reference,
		TConstArrayView<FColor> Current, FEDbgImageComparison& Out);
};

using FEDbgActorField = TFunction<TOptional<FEDbgValue>(const AActor&)>;

/** Read-only observations. Game thread, per game instance, no reflection scan or remote command dispatch. */
class EXTENDEDDEBUG_API FEDbgInspect : public TSharedFromThis<FEDbgInspect>
{
public:
	/** Named project choices for the F10 picker. Never enumerate the world. */
	bool RegisterActor(const FString& Alias, AActor* Target, TMap<FString, FEDbgActorField> AllowedFields);
	bool NextActor(UEDbgSubsystem* Debug);
	bool SelectActor(AActor* Target, TMap<FString, FEDbgActorField> AllowedFields);
	void ClearActor();
	bool AddSaveSample(const FEDbgSaveSummary& Snapshot);
	/** Sent and Applied must be local to the same client. Pass the server decision back through a project-owned channel. */
	bool ObserveRequest(const FGuid& OccurrenceId, EEDbgRequestStage Stage, double LocalSeconds);
	FString Describe() const;

	/** Install a project-approved baseline, or leave it empty for a new test. Check must verify the fixed camera,
	 * graphics preset, settled rendering and absence of active performance recording before capture. */
	bool ConfigureVisual(const FEDbgVisualScenario& Scenario, TArray<FColor> Approved, TFunction<bool()> Check);
	bool RequestVisual(UEDbgSubsystem* Debug);
	bool IsCapturing() const { return bPending; }
	bool AcceptReviewedImage();
	bool OpenReview();
	const FEDbgImageComparison& GetImageComparison() const { return Comparison; }
	const FString& GetVisualStatus() const { return VisualStatus; }

	void Tick(UEDbgSubsystem* Debug, double Now);
	void Shutdown();

private:
	struct FSample
	{
		FEDbgActorField Read;
		TOptional<FEDbgValue> Value;
		int32 Changes = 0;
		double Updated = 0;
	};
	struct FRequest
	{
		FGuid Id;
		TOptional<double> Sent, Decision, Applied, Disconnected;
		bool bRejected = false;
	};
	void TickVisual(UEDbgSubsystem* Debug, double Now);
	void Captured(int32 Width, int32 Height, const TArray<FColor>& Pixels);
	void EndCapture();
	bool ExportImages();
	struct FChoice
	{
		FString Alias;
		TWeakObjectPtr<AActor> Target;
		TMap<FString, FEDbgActorField> Fields;
	};
	TArray<FChoice> Choices;
	FString SelectedAlias;
	TWeakObjectPtr<AActor> Actor;
	TMap<FString, FSample> Fields;
	double NextSample = 0;
	uint64 Selection = 0;
	TArray<FEDbgSaveSummary> Saves;
	TArray<FRequest> Requests;

	FEDbgVisualScenario Visual;
	TFunction<bool()> Ready;
	TArray<FColor> Reference;
	TArray<FColor> Candidate;
	FEDbgImageComparison Comparison;
	FString VisualStatus = TEXT("No visual scenario configured.");
	FString ReviewFile;
	FString RequestPath;
	TWeakObjectPtr<UEDbgSubsystem> Owner;
	FDelegateHandle Screenshot;
	double Deadline = 0;
	double SettledSince = -1;
	bool bPending = false;
	bool bReceived = false;
	bool bReviewed = false;
	bool bRestoreMenu = false;
	bool bRestoreWatches = false;
	bool bShutdown = false;
};
#endif
