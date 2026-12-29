// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDay.h"
#include "ESGValidation.h"

namespace ESG::Scheduler { void MoveDays(FESGContext& C); }
namespace ESG::Day
{
	static constexpr int64 LastTick = 9007199254740991LL, MaxDays = 1000000000;

	int64 FClock::When(int64 InDay, double Hour) const
	{
		const int64 Then = (InDay - 1) * Length + int64(FMath::RoundToDouble(Hour * double(Length) / 24.));
		if (Then > Time && bStands) return LastTick;
		return FMath::Clamp<int64>(At + Then - Time,0,LastTick);
	}
	FClock Read(const FJsonObject& Root)
	{
		FClock Clock;
		const auto* Rules = Obj(Root,TEXT("rules"));
		const auto* Rows = Rules ? Obj(*Rules,TEXT("days")) : nullptr;
		if (const auto* Row = Rows ? Obj(*Rows,TEXT("world")) : nullptr)
		{
			Clock.Length = FMath::Max<int64>(1,Int(*Row,TEXT("length"),Clock.Length));
			Clock.At = Int(*Row,TEXT("at"));
			Clock.Time = Int(*Row,TEXT("time"));
			Clock.bStands = Bool(*Row,TEXT("stands"));
		}
		return Clock;
	}
	int64 NextDay(const FClock& Clock, double Hour, int64 Now)
	{
		const int64 Today = Clock.DayAt(Now);
		return Clock.HourAt(Now) < Hour ? Today : Today + 1;
	}

	static TMap<FString,FMoved>& Followers()
	{
		static TMap<FString,FMoved> All;
		return All;
	}
	bool Follow(const FString& Feature, FMoved Moved)
	{
		check(IsInGameThread());
		if (!Id(Feature) || !Moved || Followers().Contains(Feature)) return false;
		Followers().Add(Feature,Moved);
		return true;
	}
	void Unfollow(const FString& Feature) { Followers().Remove(Feature); }

	static void Tell(const FClock& Clock, int64 Now, FJsonObject& Out)
	{
		const double Hour = Clock.HourAt(Now);
		Out.SetNumberField(TEXT("day"),Clock.DayAt(Now));
		Out.SetNumberField(TEXT("hour"),FMath::FloorToInt32(Hour));
		Out.SetNumberField(TEXT("minute"),FMath::Min(59,FMath::FloorToInt32(FMath::Frac(Hour) * 60. + 1.e-6)));
		Out.SetNumberField(TEXT("length"),Clock.Length);
		Out.SetBoolField(TEXT("stands"),Clock.bStands);
	}

	/** Set the length of a day, move to another day or hour, stop the clock or let it go on. The present time stays what
	 * it is, unless the host names another one. What is planned for an hour of the day follows. */
	static bool Set(FESGContext& C, const FJsonObject& A)
	{
		FClock Clock = Read(*C.Root);
		const int64 Length = Int(A,TEXT("length"),Clock.Length), Now = Clock.TimeAt(C.Now), Add = Int(A,TEXT("add"));
		const int64 Today = Int(A,TEXT("day"),Clock.DayAt(C.Now)) + Add;
		const double Hour = Num(A,TEXT("hour"),Clock.HourAt(C.Now));
		if (!OptionalIntegers(A,{TEXT("length")},1000,LastTick) || !OptionalIntegers(A,{TEXT("day")},1,MaxDays) || !OptionalIntegers(A,{TEXT("add")},0,MaxDays) ||
			!OptionalFields(A,EJson::Number,{TEXT("hour")}) || !OptionalFields(A,EJson::Boolean,{TEXT("stands")}) || Hour < 0 || Hour >= 24 || Today > LastTick / FMath::Max<int64>(1,Length) - 2)
			return C.Fail(TEXT("invalid_day"));
		const int64 Then = (Today - 1) * Length + int64(FMath::RoundToDouble(Hour * double(Length) / 24.));
		// Day time never runs backwards. Whatever was done at an hour would be done again.
		if (double(Then) / double(Length) < double(Now) / double(Clock.Length) - 1.e-9) return C.Fail(TEXT("day_is_over"));
		auto Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("length"),Length);
		Row->SetNumberField(TEXT("at"),C.Now);
		Row->SetNumberField(TEXT("time"),Then);
		if (Bool(A,TEXT("stands"),Clock.bStands)) Row->SetBoolField(TEXT("stands"),true);
		Ensure(C.State(TEXT("rules")),TEXT("days")).SetObjectField(TEXT("world"),Row);
		Scheduler::MoveDays(C);
		TArray<FString> Features;
		Followers().GenerateKeyArray(Features);
		Features.Sort();
		for (const FString& Feature : Features) if (C.Error.IsEmpty()) Followers()[Feature](C);
		C.Output = MakeShared<FJsonObject>();
		Tell(Read(*C.Root),C.Now,*C.Output);
		C.Emit(TEXT("day_changed"),*C.Output);
		return C.Error.IsEmpty();
	}

	static bool Ask(FESGContext& C, const FJsonObject&)
	{
		Tell(Read(*C.Root),C.Now,*C.Output);
		C.Output->SetNumberField(TEXT("value"),Num(*C.Output,C.Operation == TEXT("rule_hour") ? TEXT("hour") : TEXT("day")));
		return true;
	}
}

void RegisterESGDay()
{
	FESGContext::Register(TEXT("rules"),TEXT("rule_day_set"),&ESG::Day::Set,TEXT("host length:int? day:int? hour:number? add:int? stands:bool? > day:int hour:int minute:int length:int stands:bool"));
	FESGContext::Register(TEXT("rules"),TEXT("rule_day"),&ESG::Day::Ask,TEXT("live > value:int day:int hour:int minute:int length:int stands:bool"));
	FESGContext::Register(TEXT("rules"),TEXT("rule_hour"),&ESG::Day::Ask,TEXT("live > value:int day:int hour:int minute:int length:int stands:bool"));
}
