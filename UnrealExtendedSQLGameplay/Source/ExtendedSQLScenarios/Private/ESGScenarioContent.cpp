// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"
#include "ESGWorld.h"

// Scenarios of the Gameplay editor. A named seat is a team of one. Meeting up at the beginning is the lobby of the run.
// The game creates a run, and its players join it. What the author has written proves the phases.
namespace ESG::Content::Scenarios
{
	static FValue Value(const TSharedRef<FRow>& Row) { return MakeShared<FJsonValueObject>(Row); }

	/** Steps about "me" become a reward for each member: at a good ending for everybody at home, also for those who went earlier,
	 * and at a bad one for all who were there. The others happen once. */
	static FList Gives(const FList& Steps, const FString& End, bool bGood)
	{
		FList Out, Own;
		for (const FValue& Step : Steps)
		{
			const FString Text = Json(*Step->AsObject());
			if (!Text.Contains(TEXT("\"@member\""),ESearchCase::CaseSensitive)) { Out.Add(Step); continue; }
			Own.Add(Value(Parse(Text.Replace(TEXT("\"@member\""),TEXT("\"@run.player\""),ESearchCase::CaseSensitive))));
		}
		if (Own.Num())
		{
			auto Reward = MakeShared<FRow>();
			Reward->SetStringField(TEXT("do"),TEXT("scenario_entitle"));
			Reward->SetStringField(TEXT("run"),TEXT("@run.id"));
			Reward->SetStringField(TEXT("occurrence"),Flat(TEXT("end_") + End,TEXT("end")));
			Reward->SetStringField(TEXT("among"),bGood ? TEXT("home") : TEXT("all"));
			Reward->SetArrayField(TEXT("actions"),Own);
			Out.Add(Value(Reward));
		}
		return Out;
	}

	struct FMission
	{
		FScribe& S;
		const FRow& Row;
		const FString Id;
		TArray<const FRow*> Phases, Edges;
		FRow* D = nullptr;
		/** Triggers that prove a branch, by phase and branch. */
		FList Proofs;
		bool bFinds = false;

		FMission(FScribe& InS, const FRow& InRow) : S(InS), Row(InRow), Id(Str(InRow,TEXT("scenario_id")))
		{
			Phases = S.Of(TEXT("scenario_phase"),TEXT("scenario_id"),Id);
			Edges = S.Of(TEXT("scenario_edge"),TEXT("scenario_id"),Id);
		}
		const FRow* Find(const FString& Phase) const
		{
			for (const FRow* P : Phases) if (Str(*P,TEXT("scenario_phase_id")) == Phase) return P;
			return nullptr;
		}
		const FRow* Way(const FString& Phase, const TCHAR* Kind) const
		{
			for (const FRow* Edge : Edges) if (Str(*Edge,TEXT("from_phase")) == Phase && Str(*Edge,TEXT("way"),TEXT("done")) == Kind) return Edge;
			return nullptr;
		}
		void At(const FRow& P) { S.At(TEXT("scenario_phase"),Id + TEXT("/") + Str(P,TEXT("scenario_phase_id"))); }

		/** What this branch needs beside its number of attempts. */
		void Branch(FRow& N, const FString& Phase, const FString& Name, const FRow& P)
		{
			if (!IsEmpty(P,TEXT("team"))) Ensure(N,TEXT("crew")).SetField(Name,P.TryGetField(TEXT("team")));
			if (const FRow* Finds = Obj(P,TEXT("finds")); Finds && !IsEmpty(*Finds,TEXT("item")))
			{
				Copy(*Finds,Ensure(Ensure(N,TEXT("finds")),Name),TEXT("item>asset count"));
				bFinds = true;
			}
			// What a goal names has to happen, all of it.
			auto Parts = MakeShared<FRow>();
			const int32 Count = int32(!IsEmpty(P,TEXT("event"))) + int32(!IsEmpty(P,TEXT("quest_id"))) + int32(!IsEmpty(P,TEXT("director_trigger_id")));
			auto Needs = [&](const TCHAR* Part, const FString& Event, bool bAmount) -> TPair<FRow*,FRow*>
			{
				auto Trigger = MakeShared<FRow>();
				auto Step = MakeShared<FRow>();
				Step->SetStringField(TEXT("do"),TEXT("scenario_prove"));
				Step->SetStringField(TEXT("definition"),Id);
				Step->SetStringField(TEXT("phase"),Phase);
				Step->SetStringField(TEXT("branch"),Name);
				if (Count > 1) Step->SetStringField(TEXT("part"),Part);
				if (bAmount) Step->SetStringField(TEXT("amount"),TEXT("@event.amount"));
				Trigger->SetStringField(TEXT("event"),Event);
				Trigger->SetStringField(TEXT("holder"),TEXT("person"));
				Trigger->SetArrayField(TEXT("actions"),{Value(Step)});
				Proofs.Add(Value(Trigger));
				return {&*Trigger,&Ensure(*Parts,Part)};
			};
			if (!IsEmpty(P,TEXT("event")))
			{
				const auto Event = Needs(TEXT("event"),Str(P,TEXT("event")),true);
				SetSubject(P,*Event.Key,true);
				Event.Value->SetNumberField(TEXT("count"),FMath::Max<int64>(1,Int(P,TEXT("target"),1)));
			}
			if (!IsEmpty(P,TEXT("quest_id"))) Copy(P,Ensure(*Needs(TEXT("quest"),TEXT("quest_done"),false).Key,TEXT("filter")),TEXT("quest_id>subject"));
			if (!IsEmpty(P,TEXT("director_trigger_id")))
			{
				// The encounter is over. Nobody in particular has done that.
				const auto Encounter = Needs(TEXT("encounter"),TEXT("encounter_settled"),false);
				Copy(P,Ensure(*Encounter.Key,TEXT("filter")),TEXT("director_trigger_id>source"));
				Encounter.Value->SetBoolField(TEXT("anyone"),true);
			}
			FRow& Proof = Ensure(Ensure(N,TEXT("proofs")),Name);
			// Without any of them nothing reports it by itself. The game says it for the member who has done it, with scenario_prove.
			if (Count == 1) Proof = *Clone(*Parts->Values.begin()->Value->AsObject());
			else if (Count) Proof.SetObjectField(TEXT("parts"),Parts);
		}

		/** Where a phase leads, with what an ending gives. */
		FValue Edge(const FRow& E, const TCHAR* On)
		{
			auto Out = MakeShared<FRow>();
			const FString To = Str(E,TEXT("to_phase")), Name = Str(E,TEXT("scenario_edge_id"));
			const FRow* Next = Find(To);
			Out->SetStringField(TEXT("id"),FCString::Strcmp(On,TEXT("late")) == 0 ? Name + TEXT("_late") : Name);
			Out->SetStringField(TEXT("on"),FCString::Strcmp(On,TEXT("done")) == 0 ? TEXT("success") : FCString::Strcmp(On,TEXT("failed")) == 0 ? TEXT("failure") : TEXT("expired"));
			if (!Next || Str(*Next,TEXT("kind")) != TEXT("end")) { Out->SetStringField(TEXT("to"),To); return Value(Out); }
			const bool bGood = Str(*Next,TEXT("result")) == TEXT("success");
			Out->SetStringField(TEXT("end"),bGood ? TEXT("success") : TEXT("failure"));
			static const FVoice Crew = {{TEXT("me"),TEXT("@member")},{TEXT("leader"),TEXT("@run.leader_player")}};
			const FPlace Back = S.Here();
			At(*Next);
			FList Steps = Gives(S.StepsIn(*Next,TEXT("gives"),Crew),To,bGood);
			S.At(*Back.Table,Back.Key,Back.Field);
			if (const int64 Days = bGood ? Int(Row,TEXT("days")) : 0)
			{
				auto Later = MakeShared<FRow>();
				Later->SetStringField(TEXT("do"),TEXT("rule_day_set"));
				Later->SetNumberField(TEXT("add"),Days);
				Steps.Add(Value(Later));
			}
			if (Steps.Num()) Out->SetArrayField(TEXT("actions"),Steps);
			return Value(Out);
		}

		void Phase(const FRow& P)
		{
			const FString Name = Str(P,TEXT("scenario_phase_id")), Kind = Str(P,TEXT("kind"));
			FRow& N = Ensure(Ensure(*D,TEXT("phases")),Name);
			At(P);
			S.Part(TEXT("phases.") + Name);
			if (P.HasField(TEXT("seconds"))) N.SetNumberField(TEXT("duration"),FMath::Max<int64>(1,Ms(Num(P,TEXT("seconds")))));
			if (Kind == TEXT("gather"))
			{
				Ensure(N,TEXT("branches")).SetNumberField(TEXT("here"),1);
				if (IsEmpty(P,TEXT("place"))) N.SetNumberField(TEXT("present"),FMath::Max(1.,Num(Row,TEXT("least"),1)));
				else
				{
					// Only the level knows who is at a place. When the time is over the least number is enough.
					N.SetStringField(TEXT("scope"),TEXT("member"));
					N.SetNumberField(TEXT("enough"),FMath::Max(1.,Num(Row,TEXT("least"),1)));
					S.Miss(TEXT("the_game_says_who_is_there"),TEXT("place"));
				}
			}
			else if (Kind == TEXT("fork"))
			{
				int32 Count = 0;
				for (const FRow* Child : Phases)
					if (Str(*Child,TEXT("inside")) == Name)
					{
						const FString Own = Str(*Child,TEXT("scenario_phase_id"));
						At(*Child);
						S.Part(TEXT("phases.") + Name + TEXT(".branches.") + Own);
						if (Child->HasField(TEXT("seconds"))) S.Miss(TEXT("only_the_whole_phase_has_time"),TEXT("seconds"));
						Ensure(N,TEXT("branches")).SetNumberField(Own,Num(*Child,TEXT("tries"),1));
						Branch(N,Name,Own,*Child);
						++Count;
					}
				At(P);
				if (!Count) S.Refuse(TEXT("no_branches"));
				N.SetNumberField(TEXT("required"),Num(P,TEXT("need"),Count));
			}
			else
			{
				Ensure(N,TEXT("branches")).SetNumberField(TEXT("done"),Num(P,TEXT("tries"),1));
				Branch(N,Name,TEXT("done"),P);
			}
			if (Kind == TEXT("rounds"))
			{
				N.SetNumberField(TEXT("rounds"),Num(P,TEXT("rounds"),1));
				if (Num(P,TEXT("stake")) > 0)
				{
					const FString Coin = Money();
					if (Coin.IsEmpty()) S.Miss(TEXT("no_currency"),TEXT("stake"));
					else
					{
						// Players put in what they like up to this moment. The game says who has won.
						auto Open = MakeShared<FRow>();
						Open->SetStringField(TEXT("do"),TEXT("scenario_open_round"));
						Open->SetStringField(TEXT("run"),TEXT("@run.id"));
						Open->SetStringField(TEXT("round"),TEXT("@run.draw"));
						Open->SetStringField(TEXT("asset"),Coin);
						Open->SetNumberField(TEXT("closes"),FMath::Max<int64>(1,Ms(Num(P,TEXT("closes"),20))));
						Open->SetNumberField(TEXT("per_member"),1);
						N.SetArrayField(TEXT("on_round"),{Value(Open)});
						S.Miss(TEXT("the_game_takes_the_stakes"),TEXT("stake"));
					}
				}
			}
			if (Kind == TEXT("exit")) N.SetBoolField(TEXT("goes_home"),true);
			if (Kind != TEXT("gather") && !IsEmpty(P,TEXT("place"))) S.Miss(TEXT("the_game_shows_it"),TEXT("place"));
			FList Ways;
			for (const TCHAR* On : {TEXT("done"),TEXT("failed"),TEXT("expired")}) if (const FRow* E = Way(Name,On)) Ways.Add(Edge(*E,On));
			// Without a way of its own the end of the time counts as a failure.
			if (const FRow* E = P.HasField(TEXT("seconds")) && !Way(Name,TEXT("expired")) ? Way(Name,TEXT("failed")) : nullptr) Ways.Add(Edge(*E,TEXT("late")));
			if (Ways.Num()) N.SetArrayField(TEXT("edges"),Ways);
		}

		/** The item called coin, or one with the tag currency. Items does the same for the fee of a recipe. */
		FString Money()
		{
			if (S.Find(TEXT("item_def"),TEXT("item_id"),TEXT("coin"))) return TEXT("coin");
			for (const auto& Item : S.Rows(TEXT("item_def")))
				for (const auto& Tag : Arr(*Item,TEXT("tags"))) if (Tag->AsString() == TEXT("currency")) return Str(*Item,TEXT("item_id"));
			return {};
		}

		void Read()
		{
			S.At(TEXT("scenario_def"),Id);
			D = &S.Define(TEXT("scenario"),Id,Row);
			const auto& Seats = Arr(Row,TEXT("seats"));
			D->SetNumberField(TEXT("seats"),FMath::Max(1,Seats.Num()));
			S.Part(TEXT("teams"),TEXT("seats"));
			for (const auto& Seat : Seats) if (Seat->Type == EJson::Object) Ensure(Ensure(*D,TEXT("teams")),Str(*Seat->AsObject(),TEXT("id"))).SetNumberField(TEXT("max"),1);
			Copy(Row,*D,TEXT("least>quorum lives loses"));
			// Without any time to come back a seat is lost with the connection.
			D->SetNumberField(TEXT("grace_ms"),FMath::Max<int64>(1,Ms(Num(Row,TEXT("grace"),60))));
			// When nobody is left who could go on, what they were at has failed. Whoever is down when the others make it comes along.
			D->SetStringField(TEXT("last_member"),TEXT("fails"));
			D->SetStringField(TEXT("fallen"),TEXT("home"));
			FString First = Str(Row,TEXT("starts"));
			const FRow* Meet = Find(First);
			if (Meet && Str(*Meet,TEXT("kind")) == TEXT("gather"))
			{
				At(*Meet);
				if (Meet->HasField(TEXT("seconds"))) { D->SetNumberField(TEXT("gather_ms"),FMath::Max<int64>(1,Ms(Num(*Meet,TEXT("seconds"))))); S.Part(TEXT("gather_ms"),TEXT("seconds")); }
				const FRow* On = Way(First,TEXT("done"));
				if (!On) S.Refuse(TEXT("no_way_on"));
				else First = Str(*On,TEXT("to_phase"));
				if (const FRow* Few = Way(Str(*Meet,TEXT("scenario_phase_id")),TEXT("expired")))
				{
					const auto Out = Clone(*Edge(*Few,TEXT("expired"))->AsObject());
					for (const TCHAR* Field : {TEXT("id"),TEXT("on")}) Out->RemoveField(Field);
					D->SetObjectField(TEXT("too_few"),Out);
				}
				if (!IsEmpty(*Meet,TEXT("place"))) S.Miss(TEXT("the_game_shows_it"),TEXT("place"));
			}
			else Meet = nullptr;
			D->SetStringField(TEXT("first"),First);
			S.At(TEXT("scenario_def"),Id);
			S.Part(TEXT("first"),TEXT("starts"));
			FList Exits;
			for (const FRow* P : Phases)
			{
				if (P == Meet || Str(*P,TEXT("kind")) == TEXT("end") || !IsEmpty(*P,TEXT("inside"))) continue;
				if (Str(*P,TEXT("kind")) == TEXT("exit")) Exits.Add(MakeShared<FJsonValueString>(Str(*P,TEXT("scenario_phase_id"))));
				Phase(*P);
			}
			S.At(TEXT("scenario_def"),Id);
			// Whoever may not go home early has to wait for the way out, or for the end.
			if (!Bool(Row,TEXT("early_exit")) && !Int(Row,TEXT("early_exit")))
			{
				FRow& Exit = Ensure(*D,TEXT("exit"));
				if (Exits.IsEmpty()) Exit.SetBoolField(TEXT("closed"),true);
				else
				{
					Exit.SetArrayField(TEXT("forks"),Exits);
					Exit.SetNumberField(TEXT("required"),1);
				}
			}
			if (bFinds)
			{
				auto Give = MakeShared<FRow>();
				Give->SetStringField(TEXT("do"),TEXT("item_give"));
				Give->SetStringField(TEXT("owner"),TEXT("@run.player"));
				Give->SetStringField(TEXT("item"),TEXT("@run.asset"));
				Give->SetStringField(TEXT("count"),TEXT("@run.count"));
				D->SetArrayField(TEXT("hand_over"),{Value(Give)});
			}
			if (Proofs.Num()) D->SetArrayField(TEXT("_proofs"),Proofs);
			if (!Obj(*D,TEXT("phases"))) S.Refuse(TEXT("no_phases"));
		}
	};

	static void Read(FScribe& S)
	{
		for (const auto& Row : S.Rows(TEXT("scenario_def"))) FMission(S,*Row).Read();
	}

	// ---- Into a scope

	/** The triggers of a definition that prove its phases, by name. */
	static TArray<FString> TriggersOf(const FRow& Root, const FString& Id)
	{
		TArray<FString> Out;
		const FRow* Rules = Obj(Root,TEXT("rules"));
		const FRow* All = Rules ? Obj(*Rules,TEXT("triggers")) : nullptr;
		if (All)
			for (const auto& Pair : All->Values)
				if (const auto& Steps = Arr(*Pair.Value->AsObject(),TEXT("actions")); Steps.Num() == 1 && Str(*Steps[0]->AsObject(),TEXT("do")) == TEXT("scenario_prove") && Str(*Steps[0]->AsObject(),TEXT("definition")) == Id) Out.Add(FString(*Pair.Key));
		Out.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		return Out;
	}
	/** Does this phase take what the step reports? */
	static bool Takes(const FRow* Phases, const FRow& Step)
	{
		const FRow* Phase = Phases ? Obj(*Phases,Str(Step,TEXT("phase"))) : nullptr;
		const FRow* Wanted = Phase ? Obj(*Phase,TEXT("proofs")) : nullptr;
		const FRow* Proof = Wanted ? Obj(*Wanted,Str(Step,TEXT("branch"))) : nullptr;
		const FRow* Parts = Proof ? Obj(*Proof,TEXT("parts")) : nullptr;
		return Proof && (Parts ? Parts->HasField(Str(Step,TEXT("part"))) : !Step.HasField(TEXT("part")));
	}
	/** Crews play on with the edition that they began with. Its triggers stay as long as one of them can need them. */
	static bool IsPlayed(const FRow& Root, const FRow& Step)
	{
		const FRow* Module = Obj(Root,TEXT("scenarios"));
		const FRow* Runs = Module ? Obj(*Module,TEXT("runs")) : nullptr;
		const FRow* Plans = Module ? Obj(*Module,TEXT("plans")) : nullptr;
		if (Runs && Plans)
			for (const auto& Pair : Runs->Values)
			{
				const FString State = Str(*Pair.Value->AsObject(),TEXT("state"));
				const FRow* Plan = State == TEXT("closed") || State == TEXT("cancelled") ? nullptr : Obj(*Plans,FString(*Pair.Key));
				if (Plan && Str(*Plan,TEXT("definition")) == Str(Step,TEXT("definition")) && Takes(Obj(*Plan,TEXT("phases")),Step)) return true;
			}
		return false;
	}
	static const FRow& StepOf(const FRow& Trigger) { return *Arr(Trigger,TEXT("actions"))[0]->AsObject(); }
	static FString ProofOf(const FString& Id, const FRow& Step)
	{
		const FString Part = Str(Step,TEXT("part"));
		return World::Named(TEXT("proof_") + Id + TEXT("_") + Str(Step,TEXT("phase")) + TEXT("_") + Str(Step,TEXT("branch")) + (Part.IsEmpty() ? FString() : TEXT("_") + Part));
	}
	/** Make the triggers of a definition what they have to be. */
	static bool Prove(FESGContext& C, const FString& Id, const FList& Wanted)
	{
		TSet<FString> Names;
		for (const FValue& V : Wanted)
		{
			auto Trigger = Clone(*V->AsObject());
			const FString Name = ProofOf(Id,StepOf(*Trigger));
			const FRow* Old = Held(*C.Root,TEXT("rules"),TEXT("triggers"),Name);
			Names.Add(Name);
			Trigger->SetStringField(TEXT("trigger"),Name);
			Trigger->SetStringField(TEXT("repeat"),TEXT("always"));
			Trigger->SetNumberField(TEXT("revision"),Old ? Int(*Old,TEXT("revision")) : 0);
			if (!Do(C,TEXT("rule_trigger"),*Trigger)) return false;
		}
		for (const FString& Name : TriggersOf(*C.Root,Id))
		{
			if (Names.Contains(Name) || IsPlayed(*C.Root,StepOf(*Held(*C.Root,TEXT("rules"),TEXT("triggers"),Name)))) continue;
			if (!Do(C,TEXT("rule_trigger_stop"),{{TEXT("trigger"),Name}})) return false;
		}
		return true;
	}

	/** Triggers of a phase that no definition has any more, once the last crew that needed them is home. */
	static void Tidy(FESGContext& C)
	{
		const FRow* Rules = Obj(*C.Root,TEXT("rules"));
		const FRow* All = Rules ? Obj(*Rules,TEXT("triggers")) : nullptr;
		TArray<FString> Left;
		if (All)
			for (const auto& Pair : All->Values)
			{
				const auto& Steps = Arr(*Pair.Value->AsObject(),TEXT("actions"));
				const FRow* Step = FString(*Pair.Key).StartsWith(TEXT("proof_"),ESearchCase::CaseSensitive) && Steps.Num() == 1 ? &*Steps[0]->AsObject() : nullptr;
				if (!Step || Str(*Step,TEXT("do")) != TEXT("scenario_prove")) continue;
				const FRow* Now = Held(*C.Root,TEXT("scenarios"),TEXT("definitions"),Str(*Step,TEXT("definition")));
				if (!Takes(Now ? Obj(*Now,TEXT("phases")) : nullptr,*Step) && !IsPlayed(*C.Root,*Step)) Left.Add(FString(*Pair.Key));
			}
		Left.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		for (const FString& Name : Left) if (!Do(C,TEXT("rule_trigger_stop"),{{TEXT("trigger"),Name}})) return;
	}

	static bool Install(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			const FList Proofs = Arr(*Body,TEXT("_proofs"));
			Body->RemoveField(TEXT("_proofs"));
			Body->SetStringField(TEXT("definition"),R.Id);
			Body->SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("scenarios"),TEXT("definitions"),R.Id));
			return Do(C,TEXT("scenario_define"),*Body) && Prove(C,R.Id,Proofs);
		});
	}
	static bool Rename(FESGContext& C, const FString& From, const FString& To)
	{
		FRow Step;
		Step.SetStringField(TEXT("definition"),To);
		Step.SetStringField(TEXT("was"),From);
		Step.SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("scenarios"),TEXT("definitions"),From));
		if (!Do(C,TEXT("scenario_define"),Step)) return false;
		for (const FString& Name : TriggersOf(*C.Root,To)) if (!RenameTrigger(C,Name,ProofOf(To,StepOf(*Held(*C.Root,TEXT("rules"),TEXT("triggers"),Name))))) return false;
		return true;
	}
	static bool Remove(FESGContext& C, const FString& Id)
	{
		FRow Step;
		Step.SetStringField(TEXT("definition"),Id);
		Step.SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("scenarios"),TEXT("definitions"),Id));
		Step.SetBoolField(TEXT("close"),true);
		return Prove(C,Id,{}) && Do(C,TEXT("scenario_define"),Step);
	}
}

void RegisterESGScenarioContent()
{
	using namespace ESG::Content;
	namespace Own = ESG::Content::Scenarios;
	FReader Reader;
	Reader.Tables = TEXT("scenario_def(scenario_id):seats scenario_phase(scenario_id,scenario_phase_id):team,finds,gives scenario_edge(scenario_id,scenario_edge_id) item_def(item_id):tags");
	Reader.Read = &Own::Read;
	FKind Mission;
	Mission.Name = TEXT("scenario");
	Mission.Order = 120;
	Mission.Install = &Own::Install;
	Mission.Rename = &Own::Rename;
	Mission.Tidy = &Own::Tidy;
	Mission.Has = [](const FJsonObject& Root, const FString& Id) { return Held(Root,TEXT("scenarios"),TEXT("definitions"),Id) != nullptr; };
	Mission.Remove = &Own::Remove;
	Reader.Kinds = {Mission};
	Register(TEXT("scenarios"),Reader);
}
