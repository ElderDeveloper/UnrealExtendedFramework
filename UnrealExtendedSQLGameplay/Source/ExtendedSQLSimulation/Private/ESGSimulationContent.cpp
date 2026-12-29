// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"
#include "ESGWorld.h"

// Sites of the Gameplay editor: their places, the people who live by the hours of the day, and what they make. A place
// or person has the ID of its site in front, because two sites can have a home each.
namespace ESG::Content::Sites
{
	static constexpr double DayMinutes = 1440, Hour = 3600000;

	static FString Of(const FString& Site, const FString& Own) { return World::Named(Site + TEXT("_") + Own); }
	static TArray<FString> NamesOf(const FRow& Row, const FString& Id)
	{
		TArray<FString> Out;
		for (const auto& V : Arr(Row,TEXT("was"))) if (V->Type == EJson::String) Out.Add(V->AsString());
		Out.Add(Id);
		return Out;
	}
	/** Begin a part of a site. It may have had another name, its site, or both. */
	static FRow& Define(FScribe& S, const TCHAR* Kind, const FRow& Site, const FString& SiteId, const FRow& Part, const FString& PartId)
	{
		const TArray<FString> Sites = NamesOf(Site,SiteId), Parts = NamesOf(Part,PartId);
		auto Life = [&](int32 I, int32 K)
		{
			const FString Own = LifeOf(TArray<FString>(Parts.GetData(),K + 1));
			return LifeOf(TArray<FString>(Sites.GetData(),I + 1)) + (Own.IsEmpty() ? FString() : TEXT("-") + Own);
		};
		// Nobody knows which of the two has changed first, so every pair was possible.
		const int32 Last = Sites.Num() + Parts.Num() - 2;
		TArray<FFormer> Was;
		for (int32 Changes = 0; Changes < Last; ++Changes)
			for (int32 I = 0; I < Sites.Num(); ++I) if (const int32 K = Changes - I; Parts.IsValidIndex(K)) Was.Add({Of(Sites[I],Parts[K]),Life(I,K)});
		FRow& Out = S.Define(Kind,Of(SiteId,PartId),FRow());
		S.Formerly(Was,Life(Sites.Num() - 1,Parts.Num() - 1));
		return Out;
	}
	static void SetHours(FRow& Out, double From, double To)
	{
		Out.SetArrayField(TEXT("hours"),{MakeShared<FJsonValueNumber>(From / 60),MakeShared<FJsonValueNumber>(To / 60)});
	}

	static void ReadPlaces(FScribe& S, const FRow& Site, const FString& Id)
	{
		for (const FRow* Row : S.Of(TEXT("simulation_activity"),TEXT("simulation_scene_id"),Id))
		{
			const FString Place = Str(*Row,TEXT("simulation_activity_id"));
			S.At(TEXT("simulation_activity"),Id + TEXT("/") + Place);
			FRow& D = Define(S,TEXT("place"),Site,Id,*Row,Place);
			Copy(*Row,D,TEXT("room"));
			const double Opens = Num(*Row,TEXT("opens")), Closes = Num(*Row,TEXT("closes"),DayMinutes);
			S.Part(TEXT("hours"),TEXT("opens"));
			if (Opens == Closes) S.Refuse(TEXT("never_open"),TEXT("opens"));
			else if (Opens > 0 || Closes < DayMinutes) SetHours(D,Opens,Closes);
			S.Part(TEXT("at"),TEXT("x"));
			Copy(*Row,Ensure(D,TEXT("at")),TEXT("x y"));
		}
	}

	static void ReadPeople(FScribe& S, const FRow& Site, const FString& Id)
	{
		TSet<FString> Places;
		for (const FRow* Row : S.Of(TEXT("simulation_activity"),TEXT("simulation_scene_id"),Id)) Places.Add(Str(*Row,TEXT("simulation_activity_id")));
		for (const FRow* Row : S.Of(TEXT("simulation_profile"),TEXT("simulation_scene_id"),Id))
		{
			const FString Person = Str(*Row,TEXT("simulation_profile_id"));
			S.At(TEXT("simulation_profile"),Id + TEXT("/") + Person);
			FRow& D = Define(S,TEXT("person"),Site,Id,*Row,Person);
			D.SetStringField(TEXT("role"),Flat(Str(*Row,TEXT("job")),TEXT("person")));
			S.Part(TEXT("role"),TEXT("job"));
			Copy(*Row,D,TEXT("wage"));

			FList Shifts;
			auto Free = MakeShared<FRow>();
			for (const FRow* One : S.Of(TEXT("simulation_routine"),TEXT("simulation_scene_id"),Id))
			{
				if (Str(*One,TEXT("simulation_profile_id")) != Person) continue;
				const bool bDuty = Str(*One,TEXT("kind")) == TEXT("duty");
				const FString Place = Str(*One,TEXT("simulation_activity_id")), Duty = Of(Id,Place);
				S.At(TEXT("simulation_routine"),FString::Printf(TEXT("%s/%s/%s/%lld"),*Id,*Person,*Str(*One,TEXT("kind")),Int(*One,TEXT("sort"))));
				if (!Places.Contains(Place)) { S.Refuse(TEXT("unknown_place"),TEXT("simulation_activity_id")); continue; }
				if (bDuty)
				{
					const double From = Num(*One,TEXT("from_minute")), To = Num(*One,TEXT("to_minute"));
					if (To == From) { S.Miss(TEXT("takes_no_time"),TEXT("to_minute")); continue; }
					auto Shift = MakeShared<FRow>();
					Shift->SetStringField(TEXT("duty"),Duty);
					SetHours(*Shift,From,To);
					// It ends with its hours. Without a length the schedule would look at it again every half hour.
					Shift->SetNumberField(TEXT("minutes"),DayMinutes);
					Shift->SetNumberField(TEXT("priority"),1);
					S.Part(FString::Printf(TEXT("schedule.shifts[%d]"),Shifts.Num()));
					Shifts.Add(MakeShared<FJsonValueObject>(Shift));
					continue;
				}
				if (Free->HasField(Duty)) { S.Miss(TEXT("the_same_place_twice"),TEXT("simulation_activity_id")); continue; }
				FRow& Choice = Ensure(*Free,Duty);
				Choice.SetNumberField(TEXT("weight"),FMath::RoundToDouble(Num(*One,TEXT("weight"),1) * 1000));
				Copy(*One,Choice,TEXT("minutes"));
				// Nobody spends all of the free time at one place.
				Choice.SetBoolField(TEXT("again"),false);
				S.Part(TEXT("schedule.routine[0].") + Duty);
			}
			S.At(TEXT("simulation_profile"),Id + TEXT("/") + Person);
			if (Shifts.IsEmpty() && Free->Values.IsEmpty()) continue;
			FRow& Plan = Ensure(D,TEXT("schedule"));
			// Somebody with nothing to do looks around again after half an hour.
			Plan.SetNumberField(TEXT("minutes"),30);
			if (const double Walk = Num(Site,TEXT("walk")); Walk > 0) Plan.SetNumberField(TEXT("pace"),Walk);
			if (Shifts.Num()) Plan.SetArrayField(TEXT("shifts"),Shifts);
			if (Free->Values.IsEmpty()) continue;
			Plan.SetArrayField(TEXT("step_ids"),{MakeShared<FJsonValueString>(TEXT("free"))});
			Plan.SetArrayField(TEXT("routine"),{MakeShared<FJsonValueObject>(Free)});
		}
	}

	static void Read(FScribe& S)
	{
		for (const auto& Site : S.Rows(TEXT("simulation_scene")))
		{
			const FString Id = Str(*Site,TEXT("simulation_scene_id"));
			ReadPlaces(S,*Site,Id);
			ReadPeople(S,*Site,Id);
			const FRow* Line = Obj(*Site,TEXT("line"));
			S.At(TEXT("simulation_scene"),Id);
			if (!Line || IsEmpty(*Line,TEXT("makes"))) continue;
			FRow& D = S.Define(TEXT("line"),Id,*Site);
			FScribe::FInside In(S,TEXT("line"));
			Copy(*Line,D,TEXT("makes>unit holds>room"));
			S.Part(TEXT("unit"),TEXT("makes"));
			S.Part(TEXT("room"),TEXT("holds"));
			S.Part(TEXT("every"),TEXT("every"));
			D.SetNumberField(TEXT("every"),FMath::RoundToDouble(Num(*Line,TEXT("every"),1) * Hour));
			if (!IsEmpty(*Line,TEXT("at"))) D.SetStringField(TEXT("post"),Of(Id,Str(*Line,TEXT("at"))));
			if (Line->HasField(TEXT("sells"))) S.Miss(TEXT("the_game_sells_it"),TEXT("sells"));
		}
	}

	// ---- Into a scope

	template <const TCHAR* const* Kind>
	static FKind Described(const TCHAR* Name, int32 Order)
	{
		struct FHeld
		{
			static const FRow* Head(const FRow& Root, const FString& Id) { return Held(Root,TEXT("simulation"),TEXT("definitions"),FString(*Kind) + TEXT("|") + Id); }
		};
		FKind Out;
		Out.Name = Name;
		Out.Order = Order;
		// Whoever lives by an older version gets the newest one with the pages of Simulation that follow.
		Out.Install = [](FESGContext& C, const TArray<const FRecord*>& All, int32& At)
		{
			return Each(C,All,At,[](FESGContext& C, const FRecord& R)
			{
				const FRow* Head = FHeld::Head(*C.Root,R.Id);
				FRow Step;
				Step.SetStringField(TEXT("kind"),*Kind);
				Step.SetStringField(TEXT("id"),R.Id);
				Step.SetNumberField(TEXT("version"),Head ? Int(*Head,TEXT("latest")) + 1 : 1);
				Step.SetObjectField(TEXT("spec"),R.Body());
				return Do(C,TEXT("simulation_define"),Step);
			});
		};
		Out.Has = [](const FJsonObject& Root, const FString& Id) { return FHeld::Head(Root,Id) != nullptr; };
		// What somebody is still bound to is only retired. It leaves with a later opening.
		Out.Remove = [](FESGContext& C, const FString& Id) { return Do(C,TEXT("simulation_define"),{{TEXT("kind"),*Kind},{TEXT("id"),Id}},TEXT("remove")); };
		return Out;
	}
	static const TCHAR* Activity = TEXT("activity");
	static const TCHAR* Profile = TEXT("profile");
	static const TCHAR* Line = TEXT("line");
}

void RegisterESGSimulationContent()
{
	using namespace ESG::Content;
	namespace Own = ESG::Content::Sites;
	FReader Reader;
	Reader.Tables = TEXT("simulation_scene(simulation_scene_id):line simulation_activity(simulation_scene_id,simulation_activity_id) simulation_profile(simulation_scene_id,simulation_profile_id) ")
		TEXT("simulation_routine(simulation_scene_id,simulation_profile_id,kind,sort)");
	Reader.Read = &Own::Read;
	FKind Place = Own::Described<&Own::Activity>(TEXT("place"),130), Person = Own::Described<&Own::Profile>(TEXT("person"),131), Made = Own::Described<&Own::Line>(TEXT("line"),132);
	Place.Rename = [](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("simulation_rename"),{{TEXT("kind"),TEXT("duty")},{TEXT("from"),From},{TEXT("to"),To}}); };
	Person.Rename = [](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("simulation_rename"),{{TEXT("kind"),TEXT("profile")},{TEXT("from"),From},{TEXT("to"),To}}); };
	Made.Rename = [](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("simulation_rename"),{{TEXT("kind"),TEXT("line")},{TEXT("from"),From},{TEXT("to"),To}}); };
	Reader.Kinds = {Place,Person,Made};
	Register(TEXT("simulation"),Reader);
}
