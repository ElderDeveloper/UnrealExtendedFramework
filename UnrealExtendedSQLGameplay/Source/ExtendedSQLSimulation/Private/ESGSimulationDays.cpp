// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationDays.h"
#include "ESGSimulationAgents.h"
#include "ESGSimulationUpkeep.h"

namespace ESG::Simulation
{
static constexpr int64 RealDay = 86400000;

bool HasHours(const FRow& Row) { return Arr(Row, TEXT("hours")).Num() == 2; }

FSpan SpanOf(const Day::FClock& Clock, const FRow& Row, int64 Tick)
{
	FSpan Out;
	if (const auto& Hours = Arr(Row, TEXT("hours")); Hours.Num() == 2)
	{
		const double First = Hours[0]->AsNumber(), Last = Hours[1]->AsNumber();
		// A night begins on the day before.
		for (int64 InDay = Clock.DayAt(Tick) - 1;; ++InDay)
		{
			Out.From = Clock.When(InDay, First);
			Out.End = Clock.When(Last > First ? InDay : InDay + 1, Last);
			if (Out.End > Tick) return Out;
		}
	}
	const int64 Every = Int(Row, TEXT("every"));
	Out.From = Int(Row, TEXT("from"));
	Out.End = Int(Row, TEXT("until"), MAX_int64);
	if (Every && Tick > Out.From)
	{
		// The same hours on another day.
		const int64 Passed = (Tick - Out.From) / Every * Every;
		Out.From += Passed;
		Out.End += Passed;
		if (Out.End <= Tick) { Out.From += Every; Out.End += Every; }
	}
	return Out;
}

int64 MinutesOf(const Day::FClock& Clock, double Minutes)
{
	return FMath::Clamp<int64>(int64(FMath::RoundToDouble(FMath::Min(Minutes, 1.e9) * double(Clock.Length) / 1440.)), 1, LastTick / 4);
}

int64 LengthOf(const Day::FClock& Clock, const FRow& Row)
{
	return Row.HasField(TEXT("minutes")) ? MinutesOf(Clock, Num(Row, TEXT("minutes"))) : Int(Row, TEXT("duration"));
}

bool AreHours(const FRow& Row, std::initializer_list<const TCHAR*> Instead)
{
	if (!Row.HasField(TEXT("hours"))) return true;
	for (const TCHAR* Other : Instead) if (Row.HasField(Other)) return false;
	const auto& Hours = Arr(Row, TEXT("hours"));
	if (Hours.Num() != 2) return false;
	for (const FValue& Hour : Hours) if (!Hour || Hour->Type != EJson::Number || !(Hour->AsNumber() >= 0 && Hour->AsNumber() <= 24)) return false;
	return Hours[0]->AsNumber() < 24 && Hours[0]->AsNumber() != Hours[1]->AsNumber();
}

bool AreMinutes(const FRow& Row)
{
	return !Row.HasField(TEXT("minutes")) || (!Row.HasField(TEXT("duration")) && Row.HasTypedField<EJson::Number>(TEXT("minutes")) && Num(Row, TEXT("minutes")) > 0 && Num(Row, TEXT("minutes")) <= 1.e9);
}

int64 DayTime(const Day::FClock& Clock, int64 Now)
{
	const int64 Time = Clock.TimeAt(Now), Rest = Time % Clock.Length;
	// Whole numbers, as long as they are exact. Only a day of more than 29 hours needs the other way.
	return Time / Clock.Length * RealDay + (Clock.Length <= LastTick / RealDay ? Rest * RealDay / Clock.Length : int64(double(Rest) / double(Clock.Length) * double(RealDay)));
}

int64 WorldTime(const Day::FClock& Clock, int64 Time)
{
	const int64 Rest = Time % RealDay;
	const int64 Then = Time / RealDay * Clock.Length + (Clock.Length <= LastTick / RealDay ? (Rest * Clock.Length + RealDay - 1) / RealDay : int64(FMath::CeilToDouble(double(Rest) / double(RealDay) * double(Clock.Length))));
	return Then > Clock.Time && Clock.bStands ? LastTick : FMath::Clamp<int64>(Clock.At + Then - Clock.Time, 0, LastTick);
}

static void DaysMoved(FContext& C)
{
	const FRow* Agents = Rows(*C.Root, TEXT("agents"));
	if (!Agents) return;
	for (const FString& Agent : SortedKeys(*Agents))
	{
		const FRow* Worker = Find(*C.Root, TEXT("agents"), Agent);
		if (!Worker || !Bool(*Worker, TEXT("by_day"))) continue;
		// Nobody keeps a place until an hour that will come at another time.
		if (const FString Post = Str(*Worker, TEXT("post")); !Post.IsEmpty() && !PostTaken(*C.Root, Post, Agent, C.Now)) TakePost(C, Agent, Post, C.Now);
		Edit(C, TEXT("agents"), Agent).RemoveField(TEXT("arrives"));
		WakeAgent(C, Agent, TEXT("day_changed"), true);
	}
}

bool FollowDays() { return Day::Follow(TEXT("simulation"), &DaysMoved); }
void ForgetDays() { Day::Unfollow(TEXT("simulation")); }
}
