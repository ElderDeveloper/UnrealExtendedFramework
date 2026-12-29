// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGDay.h"
#include "ESGSimulationState.h"

// Hours and minutes of the day in descriptions. A day is as long as the clock of Rules says, so a town whose day takes
// twenty minutes lives by the same descriptions as one with a real day.
namespace ESG::Simulation
{
	/** A stretch of world time. */
	struct FSpan
	{
		int64 From = 0, End = LastTick;
		bool Holds(int64 Tick) const { return From <= Tick && Tick < End; }
	};
	/** "hours":[22,6] is every day from ten in the evening until six in the morning. */
	bool HasHours(const FRow& Row);
	/** The present stretch of a row at this tick, or the next one: by its hours, or by "from", "until" and "every". */
	FSpan SpanOf(const Day::FClock& Clock, const FRow& Row, int64 Tick);
	/** World milliseconds of so many minutes of the day, at least one. The people of a day that stands go on. */
	int64 MinutesOf(const Day::FClock& Clock, double Minutes);
	/** How long something lasts by "duration" or "minutes" of its row, or 0. */
	int64 LengthOf(const Day::FClock& Clock, const FRow& Row);
	/** Hours, minutes, and what they stand in place of. Empty, or the reason. */
	bool AreHours(const FRow& Row, std::initializer_list<const TCHAR*> Instead = {});
	bool AreMinutes(const FRow& Row);
	/** Time of the days since the world began, in milliseconds of a day of 24 hours. */
	int64 DayTime(const Day::FClock& Clock, int64 Now);
	/** The first tick of the world at that day time, or LastTick while the day stands. */
	int64 WorldTime(const Day::FClock& Clock, int64 Time);

	/** The host has moved the days. Everybody who plans by them decides again. */
	bool FollowDays();
	void ForgetDays();
}
