// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGQuestPolicies.h"
#include "ESGWorld.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"

namespace ESG::Tests::QuestCatalog
{
	static const TCHAR* Advance = TEXT(R"({"do":"quest_advance","run":"run","limit":128})");

	static bool Replay(FAutomationTestBase& T, const FJsonObject& Case)
	{
		const auto* Start = Obj(Case,TEXT("start"));
		const auto& Events = Arr(Case,TEXT("events"));
		if (!Start || Events.IsEmpty()) return false;
		FJsonObject Batch;
		Batch.SetArrayField(TEXT("do"),Events);
		FESGRequest R;
		R.Issuer=TEXT("alice");
		R.Scope=TEXT("import");
		R.Request=TEXT("trace");
		auto Read=Parse(Advance);
		FString Baseline;
		for (const int32 Size : {1,3,8})
		{
			auto State=MakeShared<FJsonObject>();
			auto Begin=Evaluate(R,*Start,State);
			if (!T.TestTrue(TEXT("Compile projected quest ")+Begin.Reason,Begin.bAccepted)) return false;
			const auto Produced=Evaluate(R,Batch,State);
			if (!T.TestTrue(TEXT("Produce evidence ")+Produced.Reason,Produced.bAccepted)) return false;
			Read->SetNumberField(TEXT("limit"),Size);
			bool Finished=false;
			for (int32 Page=0; Page<=Events.Num()+1; ++Page)
			{
				if (Page==1) State=Parse(Json(*State));
				const auto Reply=Evaluate(R,*Read,State);
				if (!T.TestTrue(TEXT("Consume evidence ")+Reply.Reason,Reply.bAccepted)) return false;
				const auto& Run=*Quests::FindRun(*State,TEXT("run"));
				if (Str(Run,TEXT("status"))==TEXT("active")) continue;
				if (!T.TestEqual(TEXT("Completed projection"),Str(Run,TEXT("status")),FString(TEXT("done")))) return false;
				const auto& Progress=*Obj(Run,TEXT("progress"));
				for (const auto& V : Arr(*Start,TEXT("steps")))
				{
					const auto* Step=World::AsRow(V);
					if (!Step) return false;
					if (Bool(*Step,TEXT("optional"))) continue;
					const auto& Evidence=*Quests::ProgressOf(Run,Str(*Step,TEXT("quest_step_id")));
					if (!T.TestTrue(TEXT("Required target met"),Str(Evidence,TEXT("status"))==TEXT("done") &&
						Int(Evidence,TEXT("count"))==Int(*Step,TEXT("target"),1))) return false;
				}
				const FString Result=LexToString(Int(Run,TEXT("cursor")))+Json(Progress);
				if (Baseline.IsEmpty()) Baseline=Result;
				else if (!T.TestEqual(TEXT("Identical attempts and cursor across pages"),Result,Baseline)) return false;
				Finished=true;
				break;
			}
			if (!T.TestTrue(TEXT("Bounded replay"),Finished)) return false;
		}
		return true;
	}

	// Isolate the evidence filter from dependencies. The full graph above tests
	// dependency order with its original target, privacy and completion policy.
	static bool Cutover(FSQLFixture& DB,const FJsonObject& Sample,int32 Index)
	{
		const auto* Step=Obj(Sample,TEXT("step"));
		const auto* Event=Obj(Sample,TEXT("event"));
		if (!Step || !Event) return false;
		const bool Durable=Bool(Sample,TEXT("recount"));
		const bool Fresh=Bool(*Step,TEXT("since_admission"));
		auto State=MakeShared<FJsonObject>();
		FESGRequest R;
		R.Issuer=TEXT("alice");
		R.Scope=TEXT("cutover_")+LexToString(Index);
		auto Send=[&](const TCHAR* Key,const FJsonObject& Command)
		{
			R.Request=Key;
			R.Input=Json(Command);
			auto Answer=Durable ? DB.Run(R) : Evaluate(R,Command,State);
			DB.Test.TestTrue(R.Scope+TEXT(" ")+R.Request+TEXT(" ")+Answer.Reason,Answer.bAccepted);
			return Parse(Answer.Output);
		};
		auto Attempt=Clone(*Step);
		Attempt->SetBoolField(TEXT("hidden"),false);
		auto Offer=Parse(TEXT(R"({"do":"quest_start","run":"run","after":0})"));
		Offer->SetStringField(TEXT("quest_id"),Str(Sample,TEXT("quest")));
		Offer->SetArrayField(TEXT("steps"),{MakeShared<FJsonValueObject>(Attempt)});
		auto Count=[&](FJsonObject& Reply)
		{
			return Int(Ensure(Ensure(Reply,TEXT("steps")),Str(*Step,TEXT("quest_step_id"))),TEXT("count"),-1);
		};
		Send(TEXT("before"),*Event);
		Send(TEXT("gate"),*Offer);
		if (Event->HasField(TEXT("host_verified")))
		{
			auto Unproven=Clone(*Event);
			Unproven->RemoveField(TEXT("host_verified"));
			Send(TEXT("unproven"),*Unproven);
		}
		const auto Read=Parse(Advance);
		auto Reply=Send(TEXT("read"),*Read);
		if (!DB.Test.TestEqual(TEXT("Old evidence according to source policy"),Count(*Reply),Fresh ? int64(0) : int64(1))) return false;
		if (Durable)
		{
			auto Repair=Parse(TEXT(R"({"do":"quest_recount","run":"run","limit":1})"));
			Repair->SetNumberField(TEXT("revision"),Int(*Reply,TEXT("revision")));
			Reply=Send(TEXT("draft"),*Repair);
			if (!DB.Test.TestTrue(TEXT("Interrupted before publication"),Reply->HasField(TEXT("recount_cursor"))) || !DB.Reopen()) return false;
			Repair->SetNumberField(TEXT("revision"),Int(*Reply,TEXT("revision")));
			Repair->SetNumberField(TEXT("limit"),128);
			Reply=Send(TEXT("resume"),*Repair);
			if (!DB.Test.TestTrue(TEXT("Resumed without duplicate credit"),Reply->HasField(TEXT("recounted_through")) && Count(*Reply)==1)) return false;
		}
		else State=Parse(Json(*State));
		if (Fresh) Send(TEXT("new"),*Event);
		auto Last=Clone(*Event);
		if (Last->HasField(TEXT("copy"))) Last->SetStringField(TEXT("copy"),TEXT("next_copy"));
		Send(TEXT("last"),*Last);
		const auto Finished=Send(TEXT("apply"),*Read);
		return DB.Test.TestTrue(TEXT("Cutover exact final count"),Str(*Finished,TEXT("status"))==TEXT("done") && Count(*Finished)==2);
	}

	static bool Completion(FSQLFixture& DB,const FJsonObject& Event)
	{
		// The private adapter supplies a logical completion subject. The native close
		// and an interrupted conversation must not accidentally match its evidence.
		const TCHAR* Leave=TEXT(R"({"do":"dialogue_leave","session":"short","membership":"a","step":2,"offer":1})");
		DB.Send(TEXT("intro"),TEXT(R"({"do":"dialogue_start","session":"short","membership":"a","nodes":{
			"start":{"type":"start","next":"line"},"line":{"type":"line","next":"bye"},"bye":{"type":"end"}}})"));
		DB.Send(TEXT("leave"),Leave);
		const auto Early=Parse(DB.Send(TEXT("cancelled"),Advance).Output);
		DB.Test.TestEqual(TEXT("No credit on ordinary close"),Str(*Early,TEXT("status")),FString(TEXT("active")));
		auto Agreement=Parse(TEXT(R"({"do":"dialogue_start","session":"final","membership":"a","members":[{"player":"bob","membership":"b"}],
			"nodes":{"start":{"type":"start","next":"ask"},"ask":{"type":"line","decides":"anyone","options":["accept"]},
			"accept":{"type":"option","button":"yes","next":"seal"},"seal":{"type":"step","next":"done"},
			"done":{"type":"end","complete":true}}})"));
		auto Evidence=Clone(Event);
		Evidence->RemoveField(TEXT("actor"));
		auto Meeting=Parse(TEXT(R"({"do":"rule_emit","event":"npc_talked"})"));
		Meeting->SetStringField(TEXT("subject"),Str(Event,TEXT("npc_id")));
		auto First=Parse(TEXT(R"({"do":"rule_change","key":"first_meeting","amount":1,"max":1})"));
		Ensure(Ensure(*Agreement,TEXT("nodes")),TEXT("seal")).SetArrayField(TEXT("actions"),{
			MakeShared<FJsonValueObject>(Evidence),MakeShared<FJsonValueObject>(Meeting),MakeShared<FJsonValueObject>(First)});
		DB.Send(TEXT("meet"),*Json(*Agreement));
		const TCHAR* Accept=TEXT(R"({"do":"dialogue_choose","session":"final","membership":"b","step":2,"offer":1,"edge":"accept"})");
		const auto Won=DB.Send(TEXT("guest"),Accept,0,TEXT(""),TEXT("bob"));
		int32 Logical=0, Meetings=0;
		for (const auto& V : Won.Events)
		{
			const auto& E=*V->AsObject();
			if (Str(E,TEXT("actor"))!=TEXT("bob")) continue;
			if (Str(E,TEXT("event"))==Str(Event,TEXT("event")) && Str(E,TEXT("subject"))==Str(Event,TEXT("subject"))) ++Logical;
			if (Str(E,TEXT("event"))==TEXT("npc_talked")) ++Meetings;
		}
		DB.Test.TestTrue(TEXT("One attributed completion and meeting"),Logical==1 && Meetings==1);
		DB.Send(TEXT("late"),TEXT(R"({"do":"dialogue_choose","session":"final","membership":"a","step":2,"offer":1,"edge":"accept"})"),0,TEXT("session_closed"));
		if (!DB.Reopen()) return false;
		DB.Test.TestTrue(TEXT("Reply replay after reopen"),DB.Send(TEXT("guest"),Accept,0,TEXT(""),TEXT("bob")).bReplay);
		const auto After=Parse(DB.Send(TEXT("credit"),Advance).Output);
		return DB.Test.TestEqual(TEXT("Mapped conversation earns the objective"),Str(*After,TEXT("status")),FString(TEXT("done")));
	}

	static bool Probe(FAutomationTestBase& T,const FJsonObject& Sample)
	{
		FSQLFixture DB(T);
		if (!DB.Open()) return false;
		const auto Kind=Str(Sample,TEXT("kind"));
		const auto& Events=Arr(Sample,TEXT("events"));
		if (Events.IsEmpty() || Arr(Sample,TEXT("steps")).IsEmpty()) return false;
		auto Begin=Parse(TEXT(R"({"do":"quest_start","quest_id":"chapter","run":"run"})"));
		Begin->SetField(TEXT("steps"),Sample.TryGetField(TEXT("steps")));
		if (Kind==TEXT("completion"))
		{
			DB.Send(TEXT("start"),*Json(*Begin));
			return IsFeatureLoaded(TEXT("dialogue")) && World::AsRow(Events[0]) && Completion(DB,*World::AsRow(Events[0]));
		}
		const bool IsBoard=Kind==TEXT("calendar"), Past=Kind==TEXT("after");
		const int64 Day=1000;
		const int64 Last=IsBoard ? (5+Int(Sample,TEXT("days")))*Day-1 : 0;
		const int64 Rest=Int(Sample,TEXT("rest"))*Day;
		if (IsBoard)
		{
			Begin->SetNumberField(TEXT("day_ms"),Day);
			Begin->SetNumberField(TEXT("first_invalid_day"),5+Int(Sample,TEXT("days")));
			Begin->SetNumberField(TEXT("rest"),Rest);
			Begin->SetNumberField(TEXT("failure_rest"),0);
			Begin->SetStringField(TEXT("repeats"),TEXT("always"));
			Begin->SetStringField(TEXT("exclusion"),TEXT("board"));
			auto Award=Parse(TEXT(R"({"reward_id":"credit","allocation":"credited",
				"actions":[{"do":"rule_change","key":"contract_credit","amount":1}]})"));
			Begin->SetArrayField(TEXT("rewards"),{MakeShared<FJsonValueObject>(Award)});
			DB.Send(TEXT("old"),*Json(*Events[0]->AsObject()),4*Day);
		}
		if (!Past)
		{
			DB.Send(TEXT("start"),*Json(*Begin),IsBoard ? 5*Day : 0);
			if (IsBoard)
			{
				auto Parallel=Clone(*Begin);
				Parallel->SetStringField(TEXT("run"),TEXT("second"));
				DB.Send(TEXT("competing"),*Json(*Parallel),5*Day,TEXT("slot_occupied"));
				Parallel->SetStringField(TEXT("quest_id"),TEXT("other"));
				Parallel->SetStringField(TEXT("exclusion"),TEXT("other_board"));
				Ensure(*Arr(*Parallel,TEXT("steps"))[0]->AsObject(),TEXT("filter")).SetStringField(TEXT("trade_category"),TEXT("other"));
				DB.Send(TEXT("other"),*Json(*Parallel),5*Day);
			}
		}
		for (int32 I=0; I<Events.Num(); ++I)
		{
			if (!World::AsRow(Events[I])) return false;
			auto Event=Clone(*World::AsRow(Events[I]));
			if (IsBoard && I==Events.Num()-1)
			{
				// The project maps an away sale by staff to the host on return.
				Event->SetStringField(TEXT("actor"),TEXT("alice"));
				Event->SetStringField(TEXT("worker"),TEXT("clerk"));
			}
			DB.Send(*(TEXT("event_")+LexToString(I)),*Json(*Event),IsBoard && I<Events.Num()-1 ? 5*Day : Last);
		}
		if (Past)
		{
			Begin->SetNumberField(TEXT("after"),0);
			DB.Send(TEXT("retroactive"),*Json(*Begin));
		}
		if (!DB.Reopen()) return false;
		auto Page=Parse(Advance);
		Page->SetNumberField(TEXT("limit"),1);
		const int64 Now=IsBoard ? Last+1 : 0;
		const int32 Expected=Events.Num()+(Past ? 0 : IsBoard ? 2 : 1);
		for (int32 I=1; I<=Expected; ++I)
		{
			const auto Answer=Parse(DB.Send(*(TEXT("read_")+LexToString(I)),*Json(*Page),Now).Output);
			if (!T.TestEqual(Kind+TEXT(" decisive record"),Str(*Answer,TEXT("status")),
				FString(I==Expected ? TEXT("done") : TEXT("active")))) return false;
		}
		if (IsBoard)
		{
			const TCHAR* Claim=TEXT(R"({"do":"quest_claim","run":"run","reward_id":"credit"})");
			DB.Send(TEXT("worker"),Claim,Now,TEXT("claim_unavailable"),TEXT("clerk"));
			DB.Send(TEXT("host"),Claim,Now);
			if (!DB.Reopen()) return false;
			T.TestTrue(TEXT("Staff sale pays the host once"),DB.Send(TEXT("host"),Claim,Now).bReplay);
			const auto Balance=DB.Send(TEXT("host_credit"),TEXT(R"({"do":"rule_read","key":"contract_credit"})"),Now);
			T.TestEqual(TEXT("One credit from a delayed reader"),Int(*Parse(Balance.Output),TEXT("value")),int64(1));
			const auto Timeout=Parse(DB.Send(TEXT("timeout"),TEXT(R"({"do":"quest_advance","run":"second"})"),Now).Output);
			T.TestEqual(TEXT("Unfulfilled contract expires"),Str(*Timeout,TEXT("status")),FString(TEXT("failed")));
			Begin->SetStringField(TEXT("run"),TEXT("retry"));
			Begin->SetNumberField(TEXT("first_invalid_day"),15);
			auto Retry=Clone(*Begin);
			Retry->SetStringField(TEXT("run"),TEXT("after_timeout"));
			Retry->SetStringField(TEXT("quest_id"),TEXT("other"));
			Retry->SetStringField(TEXT("exclusion"),TEXT("other_board"));
			DB.Send(TEXT("no_failure_rest"),*Json(*Retry),Now);
			// The rest begins with the last sale, not with the look one moment later.
			DB.Send(TEXT("cooldown"),*Json(*Begin),Last+Rest-1,TEXT("quest_cooldown"));
			DB.Send(TEXT("mature"),*Json(*Begin),Last+Rest);
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsCatalogReplay, "UnrealExtendedSQLGameplay.Quests.CatalogReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsCatalogReplay::RunTest(const FString&)
{
	using namespace ESG;
	FString Path, Body;
	if (!FParse::Value(FCommandLine::Get(),TEXT("ESGNarrativeFixture="),Path))
	{
		AddInfo(TEXT("Skipped external quest replay. Supply -ESGNarrativeFixture=<file>."));
		return true;
	}
	TSharedPtr<FJsonObject> Root;
	if (!TestTrue(TEXT("External quest replay"),FFileHelper::LoadFileToString(Body,*Path) && Decode(Body,Root) &&
		Int(*Root,TEXT("version"))==1 && Obj(*Root,TEXT("quests")))) return false;
	const auto& Catalog=*Obj(*Root,TEXT("quests"));
	const auto& Cases=Arr(Catalog,TEXT("cases"));
	const auto& Probes=Arr(Catalog,TEXT("probes"));
	if (!Obj(Catalog,TEXT("stats")) || Cases.IsEmpty() || Probes.IsEmpty()) return false;
	const auto& Totals=*Obj(Catalog,TEXT("stats"));
	const auto& Cutovers=Arr(Catalog,TEXT("cutovers"));
	if (!TestEqual(TEXT("Every source objective has an admission test"),int64(Cutovers.Num()),Int(Totals,TEXT("objectives")))) return false;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	int64 Past=0, Repaired=0;
	for (int32 I=0; I<Cutovers.Num(); ++I)
	{
		const auto* Case=World::AsRow(Cutovers[I]);
		if (!Case || !Tests::QuestCatalog::Cutover(DB,*Case,I)) return false;
		Past+=!Bool(*Obj(*Case,TEXT("step")),TEXT("since_admission"));
		Repaired+=Bool(*Case,TEXT("recount"));
	}
	TestEqual(TEXT("Historical filters"),Past,Int(Totals,TEXT("past")));
	TestEqual(TEXT("Durable interrupted recounts"),Repaired,Int(Totals,TEXT("recount")));
	AddInfo(FString::Printf(TEXT("Admission filters %d, past %lld, interrupted SQL recounts %lld."),Cutovers.Num(),Past,Repaired));
	int32 Steps=0, Ran=0;
	for (int32 I=0; I<Cases.Num(); ++I)
	{
		const auto* Row=World::AsRow(Cases[I]);
		if (!Row || !Tests::QuestCatalog::Replay(*this,*Row))
		{
			AddError(TEXT("Quest replay failed at index ")+LexToString(I));
			return false;
		}
		Steps+=Arr(*Obj(*Row,TEXT("start")),TEXT("steps")).Num();
	}
	for (const auto& V : Probes)
	{
		const auto* Probe=World::AsRow(V);
		if (!Probe) return false;
		if (Str(*Probe,TEXT("kind"))==TEXT("completion") && !IsFeatureLoaded(TEXT("dialogue"))) continue;
		if (!Tests::QuestCatalog::Probe(*this,*Probe)) return false;
		++Ran;
	}
	TestEqual(TEXT("Every definition replayed"),int64(Cases.Num()),Int(Totals,TEXT("definitions")));
	TestTrue(TEXT("Every authored objective projected"),Steps>=Int(Totals,TEXT("objectives")));
	AddInfo(FString::Printf(TEXT("Quest %s. %d definitions, %lld objectives, %lld host-bound, pages 1/3/8, %d/%d SQL cases."),
		*Str(*Root,TEXT("digest")),Cases.Num(),Int(Totals,TEXT("objectives")),Int(Totals,TEXT("host_bound")),Ran,Probes.Num()));
	return true;
}
#endif
