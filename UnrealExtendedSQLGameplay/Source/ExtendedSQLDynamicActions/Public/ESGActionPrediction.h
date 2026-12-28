// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "UObject/Object.h"
#include "ESGActionPrediction.generated.h"

/** What the host says about the presses of one player: how far it is, and what the resource is worth after that. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLDYNAMICACTIONS_API FESGActionAnswer
{
	GENERATED_BODY()
	/** Revision of the scope or version of the view that this answer comes from. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int64 Revision = 0;
	/** The last press that the host has decided, accepted or not. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int64 Sequence = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int64 Units = 0;
	/** The build that the host used. Any text that changes with it, such as "definition/input revision". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString Build;
	/** The presses among the decided ones that the host refused, such as a swing that a wall stopped. A cue that was shown
	 * for one of them is taken back. Name the last few in every answer, because an answer can get lost. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") TArray<int64> Refused;
};

/** One resource on a client, such as the rounds in a magazine, while presses are on their way to the host. The host
 * decides everything. This class only says what the player may be shown until its answer arrives. */
class EXTENDEDSQLDYNAMICACTIONS_API FESGActionPrediction
{
public:
	/** The build that the client believes in. While the host uses another one, presses are still sent, but
	 * nothing is spent or shown in advance. */
	void SetBuild(const FString& Name);
	/** Remember a press that is sent now. True when its cost and its cue may be shown at once. */
	bool Press(int64 Sequence, int64 Cost);
	/** Take the host's word. Decided presses leave, the open ones are counted again in their order. An answer
	 * that is older than the last one changes nothing and returns false. */
	bool Reconcile(const FESGActionAnswer& Answer);
	/** What the player should see: the host's balance minus every open press that it covers. */
	int64 GetUnits() const { return Shown; }
	bool IsPredicting() const { return bKnown && Build == HostBuild; }
	int32 NumOpen() const { return Open.Num(); }
	/** Presses whose cue was shown although the host refused them or will not pay for them. Take them back once. */
	TArray<int64> TakeUndone();
private:
	struct FPress { int64 Sequence, Cost; bool bShown; };
	TArray<FPress> Open;
	TArray<int64> Undone;
	FString Build, HostBuild;
	int64 Revision = 0, Decided = 0, Units = 0, Shown = 0;
	bool bKnown = false;
	void Replay();
};

/** The same for Blueprint. Create one per resource on the owning client. */
UCLASS(BlueprintType)
class EXTENDEDSQLDYNAMICACTIONS_API UESGActionPredictor final : public UObject
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay") void SetPredictedBuild(const FString& Name) { State.SetBuild(Name); }
	/** Remember a press that is sent now. True when its cost and its cue may be shown at once. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay") bool PredictPress(int64 Sequence, int64 Cost) { return State.Press(Sequence, Cost); }
	/** Take the host's word and return the presses whose cue has to be taken back. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay") bool ReconcilePresses(const FESGActionAnswer& Answer, TArray<int64>& Undone)
	{
		const bool bNew = State.Reconcile(Answer);
		Undone = State.TakeUndone();
		return bNew;
	}
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay") int64 GetShownUnits() const { return State.GetUnits(); }
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay") bool IsPredicting() const { return State.IsPredicting(); }
private:
	FESGActionPrediction State;
};
