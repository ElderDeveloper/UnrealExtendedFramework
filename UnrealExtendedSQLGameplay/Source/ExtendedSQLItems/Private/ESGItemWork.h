// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGItemStore.h"

/** Operations that call each other across the files of this module. */
namespace ESGItems
{
// Reservations
/** The generation of a hold, also of one that ended. Names that were forgotten never start below it again. */
int64 Generation(const FStore& S, const FString& Hold);
/** A reservation has ended. Its number stays for a while, so a late request for it is still recognized. */
void EndGeneration(FStore& S, const FString& Hold);
struct FHoldRequest
{
	FString Hold, Purpose;
	/** Stack IDs, or rows with a stack, a count and what the caller observed. */
	FList Stacks;
	int64 Until = 0;
	bool bJob = false;
	/** An item that is worked on may have an interior. */
	FString Target;
};
/** Reserve all of these copies or none. A part of a stack becomes a stack of its own. */
bool Reserve(FStore& S, const FHoldRequest& R, const FJsonObject& A, FList& Reserved, int64& OutGeneration);
/** Give the copies of a hold free again. */
bool Unreserve(FStore& S, const FString& Hold);

// Changes of one stack
bool Patch(FStore& S, const FString& Key, const FJsonObject& A, FNote& Note, bool bFit = false);
/** Settle the overdue units of one stack. */
bool ExpireStack(FESGContext& C, const FString& Key, const FJsonObject& A);
bool ExpireDue(FESGContext& C, const FString& Key);
bool DeferExpiry(FESGContext& C, const FString& Key, const FString& Reason);
/** The stacks that are due now, the earliest first. */
TArray<FString> DueStacks(FStore& S, int32 Limit);

// Work
/** A job that still holds its inputs. */
inline bool Works(const FJsonObject& Job)
{
	const FString Status = Str(Job,TEXT("status"));
	return Status == TEXT("active") || Status == TEXT("waiting") || Status == TEXT("paused");
}
bool AdvanceJob(FESGContext& C, const FJsonObject& A, const FString& Action);
bool SettleAttempt(FESGContext& C, const FJsonObject& A);

// Definitions
bool ValidLimits(FESGContext& C, const FJsonObject& A, bool bStored = false);
void CopyLimits(const FJsonObject& A, FJsonObject& Row);
bool ReconcileGrants(FESGContext& C, const FJsonObject& A);
/** Look at every worn effect again, page by page, beginning now. */
void RegrantAll(FESGContext& C);

// Handlers that are registered in another file
bool Define(FESGContext& C, const FJsonObject& A);
bool DefineKind(FESGContext& C, const FJsonObject& A);
bool Migrate(FESGContext& C, const FJsonObject& A);
bool Grants(FESGContext& C, const FJsonObject& A);
bool Quote(FESGContext& C, const FJsonObject& A);
bool Compare(FESGContext& C, const FJsonObject& A);
bool Count(FESGContext& C, const FJsonObject& A);
bool Room(FESGContext& C, const FJsonObject& A);
bool Inspect(FESGContext& C, const FJsonObject& A);
bool Watch(FESGContext& C, const FJsonObject& A);
bool PinRead(FESGContext& C, const FJsonObject& A);
bool DueWork(FESGContext& C, const FJsonObject& A);
bool KnownCatalog(FESGContext& C, const FJsonObject& A);
bool ViewBags(FESGContext& C, const FJsonObject& A);
bool ViewContents(FESGContext& C, const FJsonObject& A);
bool ViewWorn(FESGContext& C, const FJsonObject& A);
bool ViewWork(FESGContext& C, const FJsonObject& A);
bool Recipe(FESGContext& C, const FJsonObject& A);
bool PrepareRecipe(FESGContext& C, const FJsonObject& A);
bool JobStatus(FESGContext& C, const FJsonObject& A);
bool StartJob(FESGContext& C, const FJsonObject& A);
bool CompleteJob(FESGContext& C, const FJsonObject& A);
bool CollectJob(FESGContext& C, const FJsonObject& A);
bool CancelJob(FESGContext& C, const FJsonObject& A);
bool HurryJob(FESGContext& C, const FJsonObject& A);
bool PauseJob(FESGContext& C, const FJsonObject& A);
bool AttemptStatus(FESGContext& C, const FJsonObject& A);
bool StartAttempt(FESGContext& C, const FJsonObject& A);
bool EndAttempt(FESGContext& C, const FJsonObject& A);
bool AttachmentInfo(FESGContext& C, const FJsonObject& A);
bool AttachmentPut(FESGContext& C, const FJsonObject& A);
bool AttachmentCollect(FESGContext& C, const FJsonObject& A);
bool ExportCheck(FESGContext& C, const FJsonObject& A);
bool CarryOut(FESGContext& C, const FJsonObject& A);
bool CarryIn(FESGContext& C, const FJsonObject& A);
/** Unpack what came home before this world knew it. */
bool OpenParcel(FESGContext& C, const FString& Key);
/** A step that starts an effect is meant for whoever uses the item and comes from it, unless its author says otherwise. */
inline void AimAtUser(FJsonObject& Step, const FString& User, const FString& Stack)
{
	const FString Op = Str(Step,TEXT("do"));
	if (Op != TEXT("effect_apply") && Op != TEXT("effect_hit") && Op != TEXT("effect_use")) return;
	if (!Step.HasField(TEXT("owner"))) Step.SetStringField(TEXT("owner"),User);
	if (!Step.HasField(TEXT("source"))) Step.SetStringField(TEXT("source"),Stack);
}
/** Where things lie by the name of their place, or by column and row. New limits of a container keep them there. */
struct FSpots
{
	TMap<FString,FString> Names;
	TMap<FString,FIntPoint> Cells;
};
FSpots NotePlaces(FStore& S, const FString& Bag);
void KeepPlaces(FStore& S, const FString& Bag, const FSpots& Was);
/** True if a definition with a revision says the same as the one that is installed. */
bool Unchanged(const FJsonObject* Old, const FJsonObject& New);
/** The name under which this world knows an item, also after a rename, or nothing. */
inline FString KnownItem(const FStore& S, const FString& Item)
{
	if (S.Definition(Item)) return Item;
	const FString Now = Str(S.Rows(TEXT("renamed")),Item);
	return S.Definition(Now) ? Now : FString();
}
bool Wake(FESGContext& C, const FJsonObject& A);
bool Retry(FESGContext& C, const FJsonObject& A);
}
