// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

/** The days of a world. World time only knows milliseconds. A game has days, and their length is its own: the clock of
 * a real day by default, or one that the host sets, moves on when everybody sleeps, or stops. */
namespace ESG::Day
{
	/** Milliseconds of day time, the first day begins at zero. A day always has Length of them. */
	struct EXTENDEDSQLRULES_API FClock
	{
		int64 Length = 86400000, At = 0, Time = 0;
		bool bStands = false;
		int64 TimeAt(int64 Now) const { return bStands ? Time : FMath::Max<int64>(0,Time + Now - At); }
		/** The day beginning with 1, and the hour from 0 up to 24. */
		int64 DayAt(int64 Now) const { return TimeAt(Now) / Length + 1; }
		double HourAt(int64 Now) const { return double(TimeAt(Now) % Length) * 24. / double(Length); }
		/** World time at which this hour of a day comes. A clock that stands never gets there by itself. */
		int64 When(int64 InDay, double Hour) const;
	};
	EXTENDEDSQLRULES_API FClock Read(const FJsonObject& Root);
	/** The first day whose hour is still to come. */
	int64 NextDay(const FClock& Clock, double Hour, int64 Now);

	/** For a feature that plans by the hour. The function runs in the plan of the host that moves the days. */
	using FMoved = void (*)(FESGContext& Context);
	EXTENDEDSQLRULES_API bool Follow(const FString& Feature, FMoved Moved);
	EXTENDEDSQLRULES_API void Unfollow(const FString& Feature);
}
