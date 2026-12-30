// Copyright Moon Punch Games. All Rights Reserved.

// EFSubtitleQueue.cpp

#include "EFSubtitleQueue.h"
#include "UnrealExtendedFramework/Systems/Subtitle/Data/EFSubtitleProjectSettings.h"

FEFActiveSubtitle FEFSubtitleQueue::InvalidSubtitle = FEFActiveSubtitle();


float FEFSubtitleQueue::CalculateDuration(const FEFSubtitleEntry& Entry)
{
	if (FMath::IsFinite(Entry.Duration) && Entry.Duration > 0.f) return Entry.Duration;
	const auto& Timing = GetDefault<UEFSubtitleProjectSettings>()->DurationSettings;
	const float Seconds = Entry.Text.ToString().Len() * Timing.TimePerLetter + Timing.TimeAfterComplete;
	return FMath::IsFinite(Seconds) ? FMath::Max(Seconds, 1.f) : 1.f;
}


int32 FEFSubtitleQueue::Enqueue(const FEFSubtitleEntry& Entry, const FEFSubtitleRequest& Request)
{
	FEFActiveSubtitle NewSub;
	NewSub.Entry = Entry;
	NewSub.Request = Request;
	NewSub.RequestId = Request.RequestId > 0 ? Request.RequestId : NextRequestId++;
	NewSub.Request.RequestId = NewSub.RequestId;
	NextRequestId = FMath::Max(NextRequestId, NewSub.RequestId + 1);
	NewSub.ElapsedTime = 0.0f;
	NewSub.RemainingTime = CalculateDuration(Entry);
	NewSub.DelayRemaining = FMath::IsFinite(Entry.Delay) ? FMath::Max(Entry.Delay, 0.f) : 0.f;
	NewSub.bHasStarted = false;

	switch (QueueMode)
	{
	case EEFSubtitleQueueMode::Replace:
	{
		// Install the replacement before notifying listeners. A listener may
		// in turn replace it, including while the new entry is still delayed.
		const int32 PreviousId = GetActive().RequestId;
		ActiveSubtitles.Reset();
		PendingSubtitles.Reset();
		ActiveSubtitles.Add(NewSub);
		if (PreviousId) OnExpired.ExecuteIfBound(PreviousId);
		if (FEFActiveSubtitle* Added = FindActive(NewSub.RequestId))
		{
			StartIfReady(*Added);
		}
		break;
	}

	case EEFSubtitleQueueMode::Queue:
	{
		if (ActiveSubtitles.Num() == 0)
		{
			ActiveSubtitles.Add(NewSub);
			StartIfReady(ActiveSubtitles.Last());
		}
		else
		{
			PendingSubtitles.Add(NewSub);
		}
		break;
	}

	case EEFSubtitleQueueMode::PriorityQueue:
	{
		if (ActiveSubtitles.Num() == 0)
		{
			ActiveSubtitles.Add(NewSub);
			StartIfReady(ActiveSubtitles.Last());
		}
		else
		{
			const FEFActiveSubtitle& Current = ActiveSubtitles[0];
			// Higher priority interrupts, unless current is uninterruptible
			if (Entry.Priority > Current.Entry.Priority && !Current.Entry.bUninterruptible)
			{
				// Move current to pending front, replace with new
				FEFActiveSubtitle Interrupted = ActiveSubtitles[0];
				Interrupted.bHasStarted = false;
				Interrupted.DelayRemaining = 0.0f;
				PendingSubtitles.Insert(Interrupted, 0);
				ActiveSubtitles[0] = NewSub;
				StartIfReady(ActiveSubtitles[0]);
			}
			else
			{
				// Insert into pending sorted by priority (high first)
				int32 InsertIdx = 0;
				for (; InsertIdx < PendingSubtitles.Num(); ++InsertIdx)
				{
					if (Entry.Priority > PendingSubtitles[InsertIdx].Entry.Priority)
					{
						break;
					}
				}
				PendingSubtitles.Insert(NewSub, InsertIdx);
			}
		}
		break;
	}

	case EEFSubtitleQueueMode::Stack:
	{
		if (ActiveSubtitles.Num() < MaxStacked)
		{
			ActiveSubtitles.Add(NewSub);
			StartIfReady(ActiveSubtitles.Last());
		}
		else
		{
			// Remove the oldest, add the new one
			const int32 OldId = ActiveSubtitles[0].RequestId;
			ActiveSubtitles.RemoveAt(0);
			ActiveSubtitles.Add(NewSub);
			OnExpired.ExecuteIfBound(OldId);
			if (FEFActiveSubtitle* Added = FindActive(NewSub.RequestId))
			{
				StartIfReady(*Added);
			}
		}
		break;
	}
	}

	return NewSub.RequestId;
}


void FEFSubtitleQueue::Cancel(int32 RequestId)
{
	// Check active
	for (int32 i = ActiveSubtitles.Num() - 1; i >= 0; --i)
	{
		if (ActiveSubtitles[i].RequestId == RequestId)
		{
			ActiveSubtitles.RemoveAt(i);
			OnExpired.ExecuteIfBound(RequestId);
			TryAdvance();
			return;
		}
	}

	// Check pending
	for (int32 i = PendingSubtitles.Num() - 1; i >= 0; --i)
	{
		if (PendingSubtitles[i].RequestId == RequestId)
		{
			PendingSubtitles.RemoveAt(i);
			return;
		}
	}
}


void FEFSubtitleQueue::ClearAll()
{
	TArray<FEFActiveSubtitle> Previous = MoveTemp(ActiveSubtitles);
	PendingSubtitles.Reset();
	for (const auto& Sub : Previous)
	{
		OnExpired.ExecuteIfBound(Sub.RequestId);
	}
}

FEFActiveSubtitle* FEFSubtitleQueue::FindActive(int32 RequestId)
{
	return ActiveSubtitles.FindByPredicate([RequestId](const FEFActiveSubtitle& Sub) { return Sub.RequestId == RequestId; });
}

void FEFSubtitleQueue::Tick(float DeltaTime)
{
	// Start and expiry delegates may cancel, replace or append entries. Only
	// charge time to the subtitles that were active at the start of this tick.
	TArray<int32, TInlineAllocator<4>> PendingTick;
	for (const FEFActiveSubtitle& Sub : ActiveSubtitles) PendingTick.Add(Sub.RequestId);
	for (int32 i = PendingTick.Num() - 1; i >= 0; --i)
	{
		const int32 Id = PendingTick[i];
		FEFActiveSubtitle* Subtitle = FindActive(Id);
		if (!Subtitle) continue;
		float DisplayDelta = FMath::Max(DeltaTime, 0.f);
		if (!Subtitle->bHasStarted)
		{
			Subtitle->DelayRemaining -= DisplayDelta;
			if (Subtitle->DelayRemaining > 0.f) continue;
			DisplayDelta = -Subtitle->DelayRemaining;
			Subtitle->DelayRemaining = 0.f;
			StartIfReady(*Subtitle);
			Subtitle = FindActive(Id);
			if (!Subtitle) continue;
		}

		Subtitle->ElapsedTime += DisplayDelta;
		Subtitle->RemainingTime -= DisplayDelta;
		if (Subtitle->RemainingTime <= 0.f)
		{
			ActiveSubtitles.RemoveAt(static_cast<int32>(Subtitle - ActiveSubtitles.GetData()));
			OnExpired.ExecuteIfBound(Id);
		}
	}
	TryAdvance();
}


const FEFActiveSubtitle& FEFSubtitleQueue::GetActive() const
{
	if (ActiveSubtitles.Num() > 0)
	{
		return ActiveSubtitles.Last();
	}
	return InvalidSubtitle;
}


void FEFSubtitleQueue::TryAdvance()
{
	if (QueueMode == EEFSubtitleQueueMode::Stack)
	{
		// Fill up to max stacked from pending
		while (ActiveSubtitles.Num() < MaxStacked && PendingSubtitles.Num() > 0)
		{
			FEFActiveSubtitle Next = PendingSubtitles[0];
			PendingSubtitles.RemoveAt(0);
			ActiveSubtitles.Add(Next);
			StartIfReady(ActiveSubtitles.Last());
		}
	}
	else
	{
		// For Replace/Queue/PriorityQueue: advance if no active
		if (ActiveSubtitles.Num() == 0 && PendingSubtitles.Num() > 0)
		{
			FEFActiveSubtitle Next = PendingSubtitles[0];
			PendingSubtitles.RemoveAt(0);
			ActiveSubtitles.Add(Next);
			StartIfReady(ActiveSubtitles.Last());
		}
	}
}

void FEFSubtitleQueue::StartIfReady(FEFActiveSubtitle& Subtitle)
{
	if (!Subtitle.bHasStarted && Subtitle.DelayRemaining <= 0.0f)
	{
		Subtitle.bHasStarted = true;
		// Keep reference parameters alive throughout reentrant Blueprint calls.
		const FEFActiveSubtitle Snapshot = Subtitle;
		OnActiveChanged.ExecuteIfBound(Snapshot);
	}
}
