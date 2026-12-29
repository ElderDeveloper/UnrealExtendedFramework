// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"
#include "ESGWorld.h"

// Encounters of the Gameplay editor. Each one is a source that fills its place by itself. The bodies come from the
// provider "bodies" that the game registers.
namespace ESG::Content::Encounters
{
	static bool Holds(const FRow& Zone, const FRow& Site)
	{
		const double X = Num(Site,TEXT("x")), Y = Num(Site,TEXT("y")), Left = Num(Zone,TEXT("x")), Top = Num(Zone,TEXT("y"));
		return X >= Left && X <= Left + Num(Zone,TEXT("w")) && Y >= Top && Y <= Top + Num(Zone,TEXT("h"));
	}
	/** The areas of an encounter never move, and neither do its places. So a closed one is left out here. */
	static bool IsOpen(const FRow& Query, const FRow& Site)
	{
		bool bAllowed = false, bAny = false;
		for (const auto& V : Arr(Query,TEXT("zones")))
		{
			if (V->Type != EJson::Object) continue;
			const FRow& Zone = *V->AsObject();
			const bool bAllow = Str(Zone,TEXT("kind")) == TEXT("allow");
			bAny |= bAllow;
			if (!Holds(Zone,Site)) continue;
			if (!bAllow) return false;
			bAllowed = true;
		}
		return !Bool(Site,TEXT("blocked")) && (bAllowed || !bAny);
	}

	static void Read(FScribe& S)
	{
		static const FRow Nothing;
		for (const auto& Row : S.Rows(TEXT("director_trigger")))
		{
			const FString Id = Str(*Row,TEXT("director_trigger_id"));
			const FRow* Pressure = S.Find(TEXT("director_pressure"),TEXT("director_trigger_id"),Id);
			const FRow* Query = S.Find(TEXT("director_query"),TEXT("director_trigger_id"),Id);
			if (!Pressure) Pressure = &Nothing;
			if (!Query) Query = &Nothing;
			S.At(TEXT("director_trigger"),Id);
			FRow& D = S.Define(TEXT("encounter"),Id,*Row);
			D.SetStringField(TEXT("provider"),TEXT("bodies"));
			D.SetNumberField(TEXT("version"),1);
			D.SetNumberField(TEXT("duration"),FMath::Max<int64>(1,Ms(Num(*Row,TEXT("seconds"),60))));
			S.Part(TEXT("duration"),TEXT("seconds"));
			// Two encounters at one place share its spots.
			if (!IsEmpty(*Row,TEXT("place"))) D.SetStringField(TEXT("space"),Flat(Str(*Row,TEXT("place")),TEXT("here")));
			// After a long frame the ticks that were missed bring nobody.
			D.SetStringField(TEXT("missed"),TEXT("skip"));
			// Somebody who has arrived walks on, and the next one may come there as soon as the place has rested.
			D.SetStringField(TEXT("place"),TEXT("release"));
			if (const FRow* Starts = Obj(*Row,TEXT("starts")); Starts && !IsEmpty(*Starts,TEXT("event")))
			{
				FRow& Out = Ensure(D,TEXT("starts"));
				Copy(*Starts,Out,TEXT("event"));
				SetSubject(*Starts,Out,true);
			}
			else S.Miss(TEXT("the_game_starts_it"),TEXT("starts"));

			S.At(TEXT("director_pressure"),Id);
			S.Part(TEXT("curve"),TEXT("intensity"));
			S.Part(TEXT("interval"),TEXT("refill"));
			D.SetNumberField(TEXT("interval"),FMath::Max<int64>(1,Ms(Num(*Pressure,TEXT("refill"),1))));
			D.SetNumberField(TEXT("first"),0);
			FList Curve;
			for (const auto& V : Arr(*Pressure,TEXT("intensity")))
				if (V->Type == EJson::Array && V->AsArray().Num() == 2)
				{
					auto Point = MakeShared<FRow>();
					// Two points at one second are a step.
					const int64 At = Ms(V->AsArray()[0]->AsNumber());
					Point->SetNumberField(TEXT("at"),Curve.Num() ? FMath::Max(At,Int(*Curve.Last()->AsObject(),TEXT("at")) + 1) : At);
					Point->SetNumberField(TEXT("value"),FMath::RoundToDouble(V->AsArray()[1]->AsNumber() * 1000));
					Curve.Add(MakeShared<FJsonValueObject>(Point));
				}
			if (Curve.Num()) D.SetArrayField(TEXT("curve"),Curve);
			FRow& Fill = Ensure(D,TEXT("fill"));
			Fill.SetNumberField(TEXT("target"),Num(*Pressure,TEXT("base"),1));
			S.Part(TEXT("fill"),TEXT("base"));
			// Every further player wants a third more, as in the editor. They are the members of the group "party".
			Fill.SetNumberField(TEXT("each"),350);
			Fill.SetStringField(TEXT("group"),TEXT("party"));
			// How hard the world is says the game, in a fact of this name.
			Fill.SetStringField(TEXT("difficulty"),TEXT("difficulty"));
			Copy(*Pressure,Fill,TEXT("most_load>load most_heads>heads"));

			S.At(TEXT("director_query"),Id);
			S.Part(TEXT("fill.sites"),TEXT("sites"));
			if (const int64 Rest = Ms(Num(*Query,TEXT("gap")))) Fill.SetNumberField(TEXT("rest"),Rest);
			if (const int64 Ahead = Ms(Num(*Query,TEXT("warn")))) Fill.SetNumberField(TEXT("ahead"),Ahead);
			Copy(*Query,Fill,TEXT("safe"));
			FRow& Sites = Ensure(Fill,TEXT("sites"));
			const auto& Places = Arr(*Query,TEXT("sites"));
			for (int32 I = 0; I < Places.Num(); ++I)
			{
				if (Places[I]->Type != EJson::Object) continue;
				const FRow& Site = *Places[I]->AsObject();
				FScribe::FInside In(S,TEXT("sites"));
				FScribe::FInside Here(S,I);
				if (!IsOpen(*Query,Site)) { S.Miss(TEXT("in_a_closed_area")); continue; }
				Ensure(Sites,Str(Site,TEXT("id"))).SetNumberField(TEXT("score"),FMath::RoundToDouble(Num(Site,TEXT("score"))));
				S.Part(TEXT("fill.sites.") + Str(Site,TEXT("id")));
			}
			if (Sites.Values.IsEmpty()) S.Refuse(TEXT("no_open_place"),TEXT("sites"));

			FRow& Mix = Ensure(Fill,TEXT("mix"));
			for (const FRow* Who : S.Of(TEXT("director_pool_entry"),TEXT("director_trigger_id"),Id))
			{
				const FString Name = Str(*Who,TEXT("director_pool_entry_id"));
				S.At(TEXT("director_pool_entry"),Id + TEXT("/") + Name);
				S.Part(TEXT("fill.mix.") + Name);
				FRow& Out = Ensure(Mix,Name);
				// What it is stands in its attribute set. The provider makes a body of that kind.
				Copy(*Who,Out,TEXT("attribute_set_id>subject weight cost at_most>cap"));
				Out.SetNumberField(TEXT("stays"),FMath::Max<int64>(1,Ms(Num(*Who,TEXT("stays"),20))));
				if (Who->HasField(TEXT("from_intensity"))) Out.SetNumberField(TEXT("minimum"),FMath::RoundToDouble(Num(*Who,TEXT("from_intensity")) * 1000));
			}
			S.At(TEXT("director_trigger"),Id);
			if (Mix.Values.IsEmpty()) S.Refuse(TEXT("nobody_to_send"));
		}
	}

	// ---- Into a scope

	/** The trigger that starts the encounter. */
	static FString CallOf(const FString& Id) { return World::Named(TEXT("encounter_") + Id); }
	static bool Call(FESGContext& C, const FString& Id, const FRow* Starts)
	{
		const FString Name = CallOf(Id);
		const auto* Old = Held(*C.Root,TEXT("rules"),TEXT("triggers"),Name);
		if (!Starts) return !Old || Do(C,TEXT("rule_trigger_stop"),{{TEXT("trigger"),Name}});
		auto Begin = MakeShared<FRow>();
		Begin->SetStringField(TEXT("do"),TEXT("director_begin"));
		Begin->SetStringField(TEXT("definition"),Id);
		auto Next = Clone(*Starts);
		Next->SetStringField(TEXT("trigger"),Name);
		Next->SetStringField(TEXT("repeat"),TEXT("always"));
		Next->SetNumberField(TEXT("revision"),Old ? Int(*Old,TEXT("revision")) : 0);
		Next->SetArrayField(TEXT("actions"),{MakeShared<FJsonValueObject>(Begin)});
		return Do(C,TEXT("rule_trigger"),*Next);
	}
	static bool Install(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			const auto Starts = Body->TryGetField(TEXT("starts"));
			Body->RemoveField(TEXT("starts"));
			Body->SetStringField(TEXT("definition"),R.Id);
			Body->SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("director"),TEXT("definitions"),R.Id));
			return Do(C,TEXT("director_define"),*Body) && Call(C,R.Id,Starts ? &*Starts->AsObject() : nullptr);
		});
	}
	static bool Remove(FESGContext& C, const FString& Id)
	{
		FRow Step;
		Step.SetStringField(TEXT("definition"),Id);
		Step.SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("director"),TEXT("definitions"),Id));
		Step.SetBoolField(TEXT("remove"),true);
		return Call(C,Id,nullptr) && Do(C,TEXT("director_define"),Step);
	}
}

void RegisterESGDirectorContent()
{
	using namespace ESG::Content;
	namespace Own = ESG::Content::Encounters;
	FReader Reader;
	Reader.Tables = TEXT("director_trigger(director_trigger_id):starts director_pressure(director_trigger_id):intensity director_query(director_trigger_id):sites,zones director_pool_entry(director_trigger_id,director_pool_entry_id)");
	Reader.Read = &Own::Read;
	FKind Encounter;
	Encounter.Name = TEXT("encounter");
	Encounter.Order = 110;
	Encounter.Install = &Own::Install;
	Encounter.Has = [](const FJsonObject& Root, const FString& Id) { return Held(Root,TEXT("director"),TEXT("definitions"),Id) != nullptr; };
	Encounter.Rename = [](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("director_rename"),{{TEXT("definition"),From},{TEXT("to"),To}}) && RenameTrigger(C,Own::CallOf(From),Own::CallOf(To)); };
	Encounter.Remove = &Own::Remove;
	Reader.Kinds = {Encounter};
	Register(TEXT("director"),Reader);
}
