// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionPrediction.h"

void FESGActionPrediction::SetBuild(const FString& Name)
{
	if (Build == Name) return;
	Build = Name;
	Replay();
}

bool FESGActionPrediction::Press(int64 Sequence, int64 Cost)
{
	if (Sequence <= Decided || Cost < 0 || Cost > 9007199254740991LL || Open.Num() >= 256 || (Open.Num() && Sequence <= Open.Last().Sequence)) return false;
	const bool bShow = IsPredicting() && Shown >= Cost;
	Open.Add({Sequence, Cost, bShow});
	if (bShow) Shown -= Cost;
	return bShow;
}

bool FESGActionPrediction::Reconcile(const FESGActionAnswer& Answer)
{
	if (Answer.Revision < 1 || Answer.Sequence < 0 || Answer.Units < 0 || (bKnown && (Answer.Revision < Revision || Answer.Sequence < Decided))) return false;
	bKnown = true;
	Revision = Answer.Revision;
	Decided = Answer.Sequence;
	Units = Answer.Units;
	HostBuild = Answer.Build;
	Open.RemoveAll([&](const FPress& Item)
	{
		if (Item.Sequence > Decided) return false;
		if (Item.bShown && Answer.Refused.Contains(Item.Sequence)) Undone.Add(Item.Sequence);
		return true;
	});
	Replay();
	return true;
}

// Only what the host has not decided yet is counted again, in the order of the presses.
void FESGActionPrediction::Replay()
{
	Shown = Units;
	for (auto& Item : Open)
	{
		const bool bPays = IsPredicting() && Shown >= Item.Cost;
		if (bPays) Shown -= Item.Cost;
		// A cue that was never shown is not shown late. One that was shown is taken back.
		else if (Item.bShown) Undone.Add(Item.Sequence);
		Item.bShown &= bPays;
	}
}

TArray<int64> FESGActionPrediction::TakeUndone()
{
	TArray<int64> List = MoveTemp(Undone);
	Undone.Reset();
	return List;
}
