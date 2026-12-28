// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGInteractionInternal.h"
#include "ESGTransfer.h"

// A character that leaves for another world takes its purse along as it is. What an open use has reserved is not in it.
// It would come back into a purse that the return replaces, or into one that has already been packed.
namespace ESG::Interactions
{
static bool Refused(FString& Problem, const TCHAR* Reason, const FString& Attempt)
{
	const FString Name = FString(Reason) + TEXT("_") + Attempt;
	Problem = Id(Name) ? Name : FString(Reason);
	return false;
}

/** Something was reserved and not used up yet. After the commit it belongs to nobody any more. */
static bool HasStake(const FRow& T)
{
	const FString Status = Str(T, TEXT("status"));
	return !Arr(T, TEXT("refund")).IsEmpty() && (Status == TEXT("open") || (Status == TEXT("paused") && Str(T, TEXT("was")) != TEXT("session")));
}

/** Nothing of a use travels. A journey waits until every stake of the character is settled. */
static bool PackUses(const FESGTransfer& T, const FString& Holder, const FRow& State, FRow&, FString& Problem)
{
	if (T.Stage != EESGTransferStage::Depart && T.Stage != EESGTransferStage::Export) return true;
	if (const FRow* Owed = Family(State, TEXT("owed")))
		for (const FString& Key : SortedKeys(*Owed)) if (const FRow& Row = *Obj(*Owed, Key); Str(Row, TEXT("holder")) == Holder) return Refused(Problem, TEXT("owed_refund"), Str(Row, TEXT("attempt")));
	if (const FRow* Uses = Family(State, TEXT("attempts")))
		for (const FString& Key : SortedKeys(*Uses))
			if (const FRow& Row = *Obj(*Uses, Key); Str(Row, TEXT("holder")) == Holder && HasStake(Row)) return Refused(Problem, TEXT("open_use"), Str(Row, TEXT("attempt")));
	return true;
}

/** A seat, a pressed key or a place in a line stays behind. Nobody should wait for it. */
static bool EndUses(const FESGTransfer& T, const FString& Holder, const FRow& State, const FRow&, TArray<FValue>& Steps, FString&)
{
	if (T.Stage != EESGTransferStage::Depart && T.Stage != EESGTransferStage::Export) return true;
	int32 Count = 0;
	if (const FRow* Uses = Family(State, TEXT("attempts"))) for (const auto& Pair : Uses->Values) if (const FRow& Row = *AsRow(Pair.Value); Str(Row, TEXT("holder")) == Holder && Live(Row)) ++Count;
	for (; Count > 0; Count -= 32)
	{
		auto Step = MakeShared<FRow>();
		Step->SetStringField(TEXT("do"), TEXT("interaction_leave"));
		Step->SetStringField(TEXT("holder"), Holder);
		Step->SetNumberField(TEXT("limit"), 32);
		Steps.Add(MakeShared<FJsonValueObject>(Step));
	}
	return true;
}

void RegisterTravel()
{
	FESGPortable Uses;
	// No record of this kind is written. The name only tells other features that it is taken.
	Uses.Kinds.Add(TEXT("interaction_uses"), 1);
	Uses.Pack = &PackUses;
	Uses.Install = &EndUses;
	RegisterPortable(TEXT("interactions"), Uses);
}
}
