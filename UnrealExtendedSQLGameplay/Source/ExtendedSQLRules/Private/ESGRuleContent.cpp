// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"

// Facts, event types, settings, groups, rules and schedules of the Gameplay editor, and the words of Rules in the steps
// and conditions of authors.
namespace ESG::Content::Rules
{
	static constexpr double Exact = 9007199254740991.;

	// ---- Words

	/** The declaration says whose the fact is. Whoever is named stands for the group with this member. */
	static bool Fact(FScribe& S, const FRow& A, FRow& Out)
	{
		const FString Name = Str(A,TEXT("fact"));
		const FRow* Known = S.Find(TEXT("rule_fact_def"),TEXT("fact"),Name);
		if (!Known) { S.Refuse(TEXT("unknown_fact"),TEXT("fact")); return false; }
		Out.SetStringField(TEXT("owner"),Str(*Known,TEXT("holder")) == TEXT("world") ? FString(TEXT("world")) : S.Who(A));
		Out.SetStringField(TEXT("fact"),Name);
		return true;
	}
	static bool IsWhole(const FRow& A, const TCHAR* Field) { return !A.HasField(Field) || (A.HasTypedField<EJson::Number>(Field) && FMath::Frac(A.GetNumberField(Field)) == 0.); }

	static TSharedPtr<FRow> ChangeFact(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("do"),TEXT("rule_fact"));
		if (!Fact(S,A,*Out)) return nullptr;
		for (const TCHAR* Field : {TEXT("add"),TEXT("set")}) if (!IsWhole(A,Field)) { S.Refuse(TEXT("whole_number"),Field); return nullptr; }
		if (A.HasField(TEXT("set"))) Out->SetNumberField(TEXT("value"),Num(A,TEXT("set")));
		else Out->SetNumberField(TEXT("add"),Num(A,TEXT("add")));
		// The editor stops at the end of the range.
		Out->SetBoolField(TEXT("clamp"),true);
		return Out;
	}
	static TSharedPtr<FRow> AskFact(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("ask"),TEXT("rule_fact"));
		return Fact(S,A,*Out) ? Out.ToSharedPtr() : nullptr;
	}
	static TSharedPtr<FRow> Report(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		// What a feature reports is what has really happened there.
		if (!FESGContext::EventOwner(Str(A,TEXT("event"))).IsEmpty()) { S.Refuse(TEXT("only_its_feature_reports_it"),TEXT("event")); return nullptr; }
		if (const FRow* Data = Obj(A,TEXT("data"))) *Out = *Clone(*Data);
		Out->SetStringField(TEXT("do"),TEXT("rule_emit"));
		Out->SetStringField(TEXT("event"),Str(A,TEXT("event")));
		if (!IsEmpty(A,TEXT("subject"))) Out->SetStringField(TEXT("subject"),Str(A,TEXT("subject")));
		Out->SetNumberField(TEXT("amount"),Num(A,TEXT("amount"),1));
		Out->SetStringField(TEXT("actor"),S.Speaks(TEXT("actor")) ? S.Who(A,TEXT("actor"),TEXT("actor")) : S.Who(A));
		return Out;
	}
	static TSharedPtr<FRow> Later(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("do"),TEXT("rule_later"));
		Out->SetStringField(TEXT("job"),TEXT("@new"));
		Out->SetNumberField(TEXT("duration"),Ms(Num(A,TEXT("seconds"))));
		FScribe::FInside In(S,TEXT("plan"));
		Out->SetArrayField(TEXT("actions"),S.Steps(A.TryGetField(TEXT("plan"))));
		return Out;
	}
	static TSharedPtr<FRow> Times(FScribe&, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("ask"),TEXT("rule_times"));
		Out->SetStringField(TEXT("event"),Str(A,TEXT("event")));
		return Out;
	}
	static TSharedPtr<FRow> Members(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("ask"),TEXT("rule_group"));
		Out->SetStringField(TEXT("group"),Str(A,TEXT("group")));
		Out->SetStringField(TEXT("member"),S.Who(A));
		Out->SetBoolField(TEXT("is"),true);
		return Out;
	}
	static TSharedPtr<FRow> Today(FScribe&, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("ask"),Str(A,TEXT("ask")) == TEXT("world_hour") ? TEXT("rule_hour") : TEXT("rule_day"));
		return Out;
	}
	static TSharedPtr<FRow> Luck(FScribe&, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetNumberField(TEXT("chance"),Num(A,TEXT("chance")));
		return Out;
	}
	/** Only the level knows where somebody stands. It answers under the name "near" of UESGWorldFacts. */
	static TSharedPtr<FRow> Near(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("ask"),TEXT("rule_world"));
		Out->SetStringField(TEXT("player"),S.Who(A));
		Out->SetStringField(TEXT("name"),TEXT("near"));
		Out->SetNumberField(TEXT("version"),1);
		Out->SetStringField(TEXT("target"),Str(A,TEXT("place")));
		Out->SetNumberField(TEXT("at_least"),1);
		return Out;
	}

	// ---- Definitions

	static void Read(FScribe& S)
	{
		for (const auto& Row : S.Rows(TEXT("rule_fact_def")))
		{
			const FString Id = Str(*Row,TEXT("fact"));
			S.At(TEXT("rule_fact_def"),Id);
			FRow& D = S.Define(TEXT("fact"),Id,*Row);
			for (const TCHAR* Field : {TEXT("starts"),TEXT("least"),TEXT("most")}) if (!IsWhole(*Row,Field)) S.Refuse(TEXT("whole_number"),Field);
			Copy(*Row,D,TEXT("starts>default least>min most>max"));
			if (Str(*Row,TEXT("holder"),TEXT("player")) != TEXT("player")) Copy(*Row,D,TEXT("holder"));
			D.SetStringField(TEXT("visible"),Audience(*Row));
		}
		// What the runtime calls the content that an author names. Totals follow it to a new ID.
		static const TMap<FString,FString> Contents = {{TEXT("entry"),TEXT("discovery")},{TEXT("rank"),TEXT("talent")},{TEXT("loot"),TEXT("table")},{TEXT("owner"),TEXT("attribute_set")}};
		static const TMap<FString,FString> Kinds = {{TEXT("yes or no"),TEXT("boolean")},{TEXT("number"),TEXT("integer")}};
		for (const auto& Row : S.Rows(TEXT("rule_event_def")))
		{
			const FString Id = Str(*Row,TEXT("type")), Source = Str(*Row,TEXT("source"));
			S.At(TEXT("rule_event_def"),Id);
			// What a feature reports by itself needs no declaration, and only that feature can report it. It is counted all the
			// same, for quests that look back and for questions how often it has happened.
			if (!FESGContext::EventOwner(Id).IsEmpty())
			{
				S.Define(TEXT("event"),Id,*Row).SetBoolField(TEXT("counted"),true);
				continue;
			}
			if (IsFeature(Source) && !S.Reports(Id)) S.Miss(TEXT("the_game_reports_it"),TEXT("source"));
			FRow& D = S.Define(TEXT("event"),Id,*Row);
			D.SetStringField(TEXT("producer"),TEXT("rules"));
			D.SetStringField(TEXT("unit"),Flat(Str(*Row,TEXT("unit")),TEXT("times")));
			const FString About = Flat(Str(*Row,TEXT("subject")),TEXT("none"));
			D.SetStringField(TEXT("subject_kind"),Contents.Contains(About) ? Contents[About] : About);
			D.SetStringField(TEXT("credit"),TEXT("actor"));
			FRow& Fields = Ensure(D,TEXT("fields"));
			if (const FRow* Data = Obj(*Row,TEXT("data")))
				for (const auto& Pair : Data->Values)
				{
					const FString Kind = Str(*Data,FString(*Pair.Key));
					Fields.SetStringField(Pair.Key,Kinds.Contains(Kind) ? Kinds[Kind] : FString(TEXT("text")));
				}
		}
		for (const auto& Row : S.Rows(TEXT("rule_setting_def")))
		{
			const FString Id = Str(*Row,TEXT("rule_setting_id"));
			S.At(TEXT("rule_setting_def"),Id);
			FRow& D = S.Define(TEXT("setting"),Id,*Row);
			D.SetStringField(TEXT("type"),TEXT("number"));
			D.SetNumberField(TEXT("default"),Num(*Row,TEXT("value")));
			D.SetNumberField(TEXT("min"),Num(*Row,TEXT("least"),-Exact));
			D.SetNumberField(TEXT("max"),Num(*Row,TEXT("most"),Exact));
			D.SetBoolField(TEXT("public"),true);
			FRow& Places = Ensure(D,TEXT("places"));
			for (const FRow* Own : S.Of(TEXT("rule_setting"),TEXT("rule_setting_id"),Id))
			{
				const FString Scope = Str(*Own,TEXT("scope"));
				S.At(TEXT("rule_setting"),Id + TEXT("/") + Str(*Own,TEXT("kind")) + TEXT("/") + Scope);
				// The value that a running job has agreed on belongs to that job, and jobs are made in play.
				if (Str(*Own,TEXT("kind")) != TEXT("place")) { S.Skip(TEXT("rule_setting"),Id + TEXT("/") + Str(*Own,TEXT("kind")) + TEXT("/") + Scope,TEXT("belongs_to_a_job")); continue; }
				S.Part(TEXT("places.") + Scope);
				Places.SetNumberField(Scope,Num(*Own,TEXT("value")));
			}
		}
		for (const auto& Row : S.Rows(TEXT("rule_group_def")))
		{
			const FString Id = Str(*Row,TEXT("group_id"));
			S.At(TEXT("rule_group_def"),Id);
			Copy(*Row,S.Define(TEXT("group"),Id,*Row),TEXT("most>capacity"));
		}
		// The people of the editor are not those who play.
		for (const auto& Row : S.Rows(TEXT("rule_group"))) S.Skip(TEXT("rule_group"),Str(*Row,TEXT("group_id")) + TEXT("/") + Str(*Row,TEXT("player_id")),TEXT("the_game_joins_people"));
		// Whoever runs a rule names the others: {"do":"custom_open_gate","target":"warden"}.
		static const TCHAR* Others[] = {TEXT("target"),TEXT("source"),TEXT("leader")};
		static const FVoice Ruling = {{TEXT("me"),TEXT("@issuer")},{TEXT("target"),TEXT("$target")},{TEXT("source"),TEXT("$source")},{TEXT("leader"),TEXT("$leader")}};
		for (const auto& Row : S.Rows(TEXT("rule_def")))
		{
			const FString Id = Str(*Row,TEXT("rule_id"));
			S.At(TEXT("rule_def"),Id);
			if (IsEmpty(*Row,TEXT("only_when")) && IsEmpty(*Row,TEXT("actions"))) { S.Miss(TEXT("empty_rule")); continue; }
			FRow& D = S.Define(TEXT("rule"),Id,*Row);
			if (const auto When = S.WhenIn(*Row,TEXT("only_when"),Ruling)) { D.SetObjectField(TEXT("condition"),When); S.Part(TEXT("condition"),TEXT("only_when")); }
			if (const FList Steps = S.StepsIn(*Row,TEXT("actions"),Ruling); Steps.Num()) D.SetArrayField(TEXT("actions"),Steps);
			if (!IsEmpty(*Row,TEXT("settle"))) S.Miss(TEXT("debts_are_records"),TEXT("settle"));
			FRow& Params = Ensure(D,TEXT("params"));
			const FString Text = Json(D);
			for (const TCHAR* Name : Others) if (Text.Contains(FString(TEXT("\"$")) + Name + TEXT("\""))) Params.SetStringField(Name,TEXT("id"));
		}
		// A schedule has no player. What it does to "me" happens to every member of the group "party".
		static const FVoice Everybody = {{TEXT("me"),TEXT("@member")},{TEXT("actor"),TEXT("world")}};
		for (const auto& Row : S.Rows(TEXT("rule_schedule_def")))
		{
			const FString Id = Str(*Row,TEXT("rule_schedule_id"));
			S.At(TEXT("rule_schedule_def"),Id);
			FRow& D = S.Define(TEXT("schedule"),Id,*Row);
			FList Steps = S.StepsIn(*Row,TEXT("actions"),Everybody);
			if (Steps.IsEmpty()) S.Refuse(TEXT("no_actions"),TEXT("actions"));
			// A time whose condition does not hold passes, and the next one comes.
			if (const auto When = S.WhenIn(*Row,TEXT("only_when"),Everybody)) Steps = {Branch(When.ToSharedRef(),MoveTemp(Steps))};
			D.SetArrayField(TEXT("actions"),ForMembers(MoveTemp(Steps),TEXT("party")));
			D.SetNumberField(TEXT("units"),1000000);
			D.SetNumberField(TEXT("catch_up"),Num(*Row,TEXT("catches_up")));
			D.SetStringField(TEXT("if_refused"),TEXT("skip"));
			if (Str(*Row,TEXT("every")) == TEXT("day")) D.SetNumberField(TEXT("hour"),Num(*Row,TEXT("hour")));
			else for (const TCHAR* Field : {TEXT("duration"),TEXT("interval")}) D.SetNumberField(Field,Ms(Num(*Row,TEXT("seconds"))));
			if (Num(*Row,TEXT("lanes"),1) != 1) S.Miss(TEXT("one_at_a_time"),TEXT("lanes"));
		}
	}

	// ---- In a scope

	static bool InstallFacts(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			Body->SetStringField(TEXT("key"),R.Id);
			Body->SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("rules"),TEXT("fact_types"),R.Id));
			return Do(C,TEXT("rule_fact_define"),*Body);
		});
	}
	static bool InstallEvents(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			const auto* Known = Held(*C.Root,TEXT("rules"),TEXT("event_types"),R.Id);
			Body->SetStringField(TEXT("type"),R.Id);
			Body->SetNumberField(TEXT("version"),Known ? Int(*Known,TEXT("version")) + 1 : 1);
			return Do(C,TEXT("rule_register_event"),*Body);
		});
	}
	static bool InstallSettings(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			Body->SetStringField(TEXT("key"),R.Id);
			Body->SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("rules"),TEXT("settings"),R.Id));
			Body->SetBoolField(TEXT("shared"),true);
			return Do(C,TEXT("rule_setting"),*Body);
		});
	}
	static bool InstallGroups(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			Body->SetStringField(TEXT("group"),R.Id);
			Body->SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("rules"),TEXT("group_types"),R.Id));
			return Do(C,TEXT("rule_group_define"),*Body);
		});
	}
	static bool InstallRules(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			// A rule has one edition at a time. Whoever calls it with its version or without one gets that.
			const auto Body = R.Body();
			Body->SetStringField(TEXT("name"),TEXT("custom_") + R.Id);
			Body->SetNumberField(TEXT("version"),1);
			Body->SetBoolField(TEXT("replace"),true);
			return Do(C,TEXT("rule_define"),*Body);
		});
	}
	/** A job that is planned already makes way for the one with the new plan. */
	static bool Unplan(FESGContext& C, const FString& Id)
	{
		const auto* Job = Held(*C.Root,TEXT("rules"),TEXT("jobs"),Id);
		if (!Job) return true;
		const FString Status = Str(*Job,TEXT("status"));
		FRow Cancel;
		Cancel.SetStringField(TEXT("job"),Id);
		Cancel.SetNumberField(TEXT("generation"),Int(*Job,TEXT("generation")));
		if (Status == TEXT("ready") || Status == TEXT("claim")) Cancel.SetBoolField(TEXT("forfeit"),true);
		return Do(C,TEXT("rule_cancel"),Cancel);
	}
	static int64 Generation(const FJsonObject& Root, const FString& Id)
	{
		const auto* Module = Obj(Root,TEXT("rules"));
		const auto* All = Module ? Obj(*Module,TEXT("job_generations")) : nullptr;
		if (!All) return 0;
		const auto* Ended = Obj(*All,Id);
		return Ended ? Int(*Ended,TEXT("generation")) : Int(*All,Id);
	}
	static bool InstallSchedules(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			const auto* Known = Held(*C.Root,TEXT("rules"),TEXT("jobs"),R.Id);
			TSharedPtr<FRow> Before;
			bool bSame = Known && Str(*Known,TEXT("status")) == TEXT("running");
			for (const TCHAR* Field : {TEXT("hour"),TEXT("interval")}) bSame = bSame && Num(*Obj(*Known,TEXT("plan")),Field,-1) == Num(*Body,Field,-1);
			if (bSame)
			{
				// It comes at the same times and only does something else. Its next turn stays, also one that is due already.
				Before = Clone(*Known);
				Ensure(C.State(TEXT("rules")),TEXT("jobs")).RemoveField(R.Id);
			}
			else if (!Unplan(C,R.Id)) return false;
			Body->SetStringField(TEXT("job"),R.Id);
			Body->SetNumberField(TEXT("generation"),Generation(*C.Root,R.Id) + 1);
			if (!Do(C,TEXT("rule_schedule"),*Body) || !Before) return C.Error.IsEmpty();
			FRow& Job = Ensure(Ensure(C.State(TEXT("rules")),TEXT("jobs")),R.Id);
			for (const TCHAR* Field : {TEXT("due"),TEXT("day"),TEXT("planned"),TEXT("retries"),TEXT("reason"),TEXT("completed"),TEXT("skipped"),TEXT("admitted"),TEXT("sequence")})
				if (const auto V = Before->TryGetField(Field)) Job.SetField(Field,V);
			return true;
		});
	}
	/** Its job goes on under the new name. No plan of another feature speaks of it. */
	static bool RenameSchedule(FESGContext& C, const FString& From, const FString& To)
	{
		const int64 Next = Generation(*C.Root,To) + 1;
		FRow& Rules = C.State(TEXT("rules"));
		FRow& Jobs = Ensure(Rules,TEXT("jobs"));
		const auto Job = Clone(*Obj(Jobs,From));
		auto Ended = MakeShared<FRow>();
		Ended->SetNumberField(TEXT("generation"),Int(*Job,TEXT("generation")));
		Ended->SetNumberField(TEXT("closed_at"),C.Now);
		for (FRow* Row : {&*Job,&Ensure(*Job,TEXT("plan"))})
		{
			Row->SetStringField(TEXT("job"),To);
			Row->SetNumberField(TEXT("generation"),Next);
		}
		Jobs.RemoveField(From);
		Jobs.SetObjectField(To,Job);
		FRow& Known = Ensure(Rules,TEXT("job_generations"));
		Known.SetObjectField(From,Ended);
		Known.SetNumberField(To,Next);
		return true;
	}

	template <int32 Family> static bool Has(const FJsonObject& Root, const FString& Id)
	{
		static const TCHAR* Families[] = {TEXT("fact_types"),TEXT("event_types"),TEXT("settings"),TEXT("group_types"),TEXT("extensions"),TEXT("jobs")};
		return Held(Root,TEXT("rules"),Families[Family],Family == 4 ? TEXT("custom_") + Id : Id) != nullptr;
	}
}

void RegisterESGRuleContent()
{
	using namespace ESG::Content;
	namespace Own = ESG::Content::Rules;
	FReader Reader;
	Reader.Tables = TEXT("rule_fact_def(fact) rule_event_def(type):data rule_setting_def(rule_setting_id) rule_setting(rule_setting_id,kind,scope) ")
		TEXT("rule_group_def(group_id) rule_group(group_id,player_id) rule_def(rule_id):only_when,actions,settle rule_schedule_def(rule_schedule_id):only_when,actions");
	Reader.Names = TEXT("event:rule_event_def:event fact:rule_fact_def:fact group:rule_group_def:group group_id:rule_group_def:group");
	Reader.Read = &Own::Read;
	auto Kind = [&](const TCHAR* Name, int32 Order, decltype(FKind::Install) Install, decltype(FKind::Has) Has, decltype(FKind::Rename) Rename, decltype(FKind::Remove) Remove)
	{
		FKind One;
		One.Name = Name;
		One.Order = Order;
		One.Install = Install;
		One.Has = Has;
		One.Rename = Rename;
		One.Remove = Remove;
		Reader.Kinds.Add(One);
	};
	Kind(TEXT("fact"),10,&Own::InstallFacts,&Own::Has<0>,[](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("rule_rename"),{{TEXT("kind"),TEXT("fact")},{TEXT("from"),From},{TEXT("to"),To}}); },
		[](FESGContext& C, const FString& Id) { return Do(C,TEXT("rule_fact_define"),{{TEXT("key"),Id}},TEXT("remove")); });
	Kind(TEXT("event"),11,&Own::InstallEvents,&Own::Has<1>,[](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("rule_rename"),{{TEXT("kind"),TEXT("event")},{TEXT("from"),From},{TEXT("to"),To}}); },
		[](FESGContext& C, const FString& Id) { return Do(C,TEXT("rule_register_event"),{{TEXT("type"),Id}},TEXT("remove")); });
	Kind(TEXT("setting"),12,&Own::InstallSettings,&Own::Has<2>,[](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("rule_rename"),{{TEXT("kind"),TEXT("setting")},{TEXT("from"),From},{TEXT("to"),To}}); },
		[](FESGContext& C, const FString& Id) { return Do(C,TEXT("rule_setting"),{{TEXT("key"),Id}},TEXT("remove")); });
	Kind(TEXT("group"),13,&Own::InstallGroups,&Own::Has<3>,nullptr,[](FESGContext& C, const FString& Id)
	{
		// The members have joined in play. As long as there are any, the group is needed.
		const auto* Members = Held(*C.Root,TEXT("rules"),TEXT("groups"),Id);
		if (Members && Members->Values.Num()) return C.Fail(TEXT("has_members"));
		return Do(C,TEXT("rule_group_close"),{{TEXT("group"),Id}});
	});
	Kind(TEXT("rule"),140,&Own::InstallRules,&Own::Has<4>,nullptr,[](FESGContext& C, const FString& Id) { return Do(C,TEXT("rule_define"),{{TEXT("name"),TEXT("custom_") + Id}},TEXT("remove")); });
	Kind(TEXT("schedule"),141,&Own::InstallSchedules,&Own::Has<5>,&Own::RenameSchedule,[](FESGContext& C, const FString& Id) { return Own::Unplan(C,Id); });
	Reader.Actions = {{TEXT("rule_fact"),&Own::ChangeFact},{TEXT("rule_note"),&Own::Report},{TEXT("rule_later"),&Own::Later}};
	Reader.Questions = {{TEXT("rule_fact"),&Own::AskFact},{TEXT("rule_times"),&Own::Times},{TEXT("rule_members"),&Own::Members},{TEXT("world_day"),&Own::Today},
		{TEXT("world_hour"),&Own::Today},{TEXT("chance"),&Own::Luck},{TEXT("near"),&Own::Near}};
	Register(TEXT("rules"),Reader);
}
