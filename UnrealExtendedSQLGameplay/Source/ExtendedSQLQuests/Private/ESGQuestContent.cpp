// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"
#include "ESGQuestPolicies.h"

// Quests of the Gameplay editor.
namespace ESG::Content::Quests
{
	/** A quest of a player speaks of that player. One of a group or of the party speaks of its members. */
	static bool IsShared(const FRow& Quest) { return Str(Quest,TEXT("holder"),TEXT("player")) != TEXT("player"); }
	static const FVoice& Playing(bool bShared)
	{
		static const FVoice One = {{TEXT("me"),TEXT("$owner")}}, Many = {{TEXT("me"),TEXT("@member")}};
		return bShared ? Many : One;
	}
	static const TCHAR* Crew = TEXT("$owner");

	// ---- Words

	static bool Owner(FScribe& S, const FRow& A, FRow& Out)
	{
		const FString Quest = Str(A,TEXT("quest"));
		Out.SetStringField(TEXT("quest_id"),Quest);
		const FRow* Known = S.Find(TEXT("quest_def"),TEXT("quest_id"),Quest);
		if (!Known) { S.Refuse(TEXT("unknown_quest"),TEXT("quest")); return false; }
		const FString Holder = Str(*Known,TEXT("holder"),TEXT("player")), Group = Str(*Known,TEXT("group_id"));
		Out.SetStringField(TEXT("owner"),Holder == TEXT("party") ? Holder : Holder == TEXT("group") && !Group.IsEmpty() ? Group : S.Who(A));
		return true;
	}
	static TSharedPtr<FRow> Start(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("do"),TEXT("quest_start"));
		Out->SetStringField(TEXT("run"),TEXT("@new"));
		return Owner(S,A,*Out) ? Out.ToSharedPtr() : nullptr;
	}
	static TSharedPtr<FRow> Status(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("ask"),TEXT("quest_status"));
		return Owner(S,A,*Out) ? Out.ToSharedPtr() : nullptr;
	}

	// ---- Definitions

	/** One field of a filter: a value, a list of values, or bounds and what it must not be. */
	static FValue Test(const FValue& V)
	{
		auto Out = MakeShared<FRow>();
		if (V && V->Type == EJson::Array) Out->SetField(TEXT("in"),V);
		else if (V && V->Type == EJson::Object)
		{
			Copy(*V->AsObject(),*Out,TEXT("at_least>min at_most>max min max in exclude"));
			if (const auto Not = V->AsObject()->TryGetField(TEXT("not"))) Out->SetArrayField(TEXT("exclude"),Not->Type == EJson::Array ? Not->AsArray() : FList{Not});
		}
		else return V;
		return MakeShared<FJsonValueObject>(Out);
	}
	/** Event, subject and filter. An empty subject means any. */
	static void Pattern(const FRow& Row, FRow& Out)
	{
		Copy(Row,Out,TEXT("event"));
		SetSubject(Row,Out);
		const auto* Filter = Obj(Row,TEXT("filter"));
		if (Filter && Filter->Values.Num()) for (const auto& Pair : Filter->Values) Ensure(Out,TEXT("filter")).SetField(Pair.Key,Test(Pair.Value));
	}
	static FList Patterns(const FRow& Row, const TCHAR* Field)
	{
		FList Out;
		for (const auto& V : Arr(Row,Field))
		{
			auto One = MakeShared<FRow>();
			if (V->Type == EJson::Object) Pattern(*V->AsObject(),*One);
			Out.Add(MakeShared<FJsonValueObject>(One));
		}
		return Out;
	}

	/** Nobody has to collect anything: a step pays when it is done, the quest when it is over. One that has to be handed in is
	 * over with quest_turn_in. */
	static FList Rewards(FScribe& S, const FRow& Row, bool bShared)
	{
		static const TMap<FString,FString> Shares = {{TEXT("credited"),TEXT("credited")},{TEXT("holder"),TEXT("owner")},{TEXT("each"),TEXT("members")}};
		static const FVoice Paid = {{TEXT("me"),TEXT("$recipient")}};
		FList Out;
		FScribe::FInside In(S,TEXT("rewards"));
		for (int32 I = 0; I < Arr(Row,TEXT("rewards")).Num(); ++I)
		{
			FScribe::FInside At(S,I);
			const FRow& Reward = *Arr(Row,TEXT("rewards"))[I]->AsObject();
			auto One = MakeShared<FRow>();
			Copy(Reward,*One,TEXT("id>reward_id"));
			One->SetStringField(TEXT("allocation"),Shares.FindRef(Str(Reward,TEXT("allocation"),TEXT("holder"))));
			// Time or a condition can finish something too. Then whoever has taken the quest is credited.
			if (Str(*One,TEXT("allocation")) == TEXT("credited")) One->SetStringField(TEXT("fallback"),TEXT("$taker"));
			// A party has no bag of its own. What belongs to the holder goes to the one who took the quest for the others.
			if (bShared && Str(*One,TEXT("allocation")) == TEXT("owner"))
			{
				One->SetStringField(TEXT("allocation"),TEXT("shared"));
				One->SetStringField(TEXT("beneficiary"),TEXT("$taker"));
			}
			One->SetBoolField(TEXT("automatic"),true);
			One->SetArrayField(TEXT("actions"),S.StepsIn(Reward,TEXT("actions"),Paid));
			Out.Add(MakeShared<FJsonValueObject>(One));
		}
		return Out;
	}

	static TSharedRef<FRow> ReadStep(FScribe& S, const FRow& Row, bool bShared)
	{
		auto D = MakeShared<FRow>();
		const bool bLasts = Str(Row,TEXT("when_over")) == TEXT("done"), bOrder = Str(Row,TEXT("counts")) == TEXT("in_order"), bEvent = !IsEmpty(Row,TEXT("event"));
		Copy(Row,*D,TEXT("quest_step_id needs needs_count closes was"));
		if (bEvent)
		{
			Pattern(Row,*D);
			// What the people of the quest do counts, and nobody else's deeds.
			D->SetStringField(TEXT("contributors"),TEXT("person"));
			Copy(Row,*D,TEXT("counts count_key"));
			// Something that names no amount has happened once.
			if (Str(Row,TEXT("counts")) == TEXT("amounts") && IsEmpty(Row,TEXT("count_key"))) D->SetNumberField(TEXT("default_amount"),1);
			if (const FList Also = Patterns(Row,TEXT("also")); Also.Num()) D->SetArrayField(TEXT("also"),Also);
			if (Str(Row,TEXT("since"),TEXT("start")) != TEXT("start")) Copy(Row,*D,TEXT("since"));
			if (bOrder) Copy(Row,*D,TEXT("in_order>sequence if_wrong"));
			else Copy(Row,*D,TEXT("target"));
		}
		for (const TCHAR* Field : {TEXT("optional"),TEXT("hidden")}) if (Num(Row,Field) != 0) D->SetBoolField(Field,true);
		for (const TCHAR* Field : {TEXT("done_when"),TEXT("fail_when")})
			if (const auto When = ForAnyMember(S.WhenIn(Row,Field,Playing(bShared)),Crew)) D->SetObjectField(Field,When);
		if (Row.HasField(TEXT("seconds")))
		{
			D->SetNumberField(TEXT("duration"),FMath::Max<int64>(1,Ms(Num(Row,TEXT("seconds")))));
			D->SetStringField(TEXT("when_over"),bLasts ? TEXT("done") : TEXT("missed"));
		}
		// One word says what happens when it takes too long and when it goes wrong.
		if (Row.HasField(TEXT("seconds")) && !bLasts) Copy(Row,*D,TEXT("if_missed"));
		if (D->HasField(TEXT("fail_when"))) Copy(Row,*D,TEXT("if_missed>if_failed"));
		if (const FList Paid = Rewards(S,Row,bShared); Paid.Num()) D->SetArrayField(TEXT("rewards"),Paid);
		FRow& Data = Ensure(*D,TEXT("data"));
		if (const auto* Shows = Obj(Row,TEXT("shows"))) Data = *Clone(*Shows);
		Copy(Row,Data,TEXT("title"));
		return D;
	}

	static void Read(FScribe& S)
	{
		for (const auto& Row : S.Rows(TEXT("quest_def")))
		{
			const FString Id = Str(*Row,TEXT("quest_id"));
			const bool bShared = IsShared(*Row);
			S.At(TEXT("quest_def"),Id);
			FRow& D = S.Define(TEXT("quest"),Id,*Row);
			Copy(*Row,D,TEXT("holder repeats ends most_runs needs_steps"));
			D.SetBoolField(TEXT("can_give_up"),Num(*Row,TEXT("can_give_up"),1) != 0);
			// A step that fails ends the quest, and the quest goes on without one that was skipped or closed.
			for (const TCHAR* Rule : {TEXT("ends_on_failure"),TEXT("excuses_skipped")}) D.SetBoolField(Rule,true);
			if (Str(*Row,TEXT("holder")) == TEXT("party")) D.SetStringField(TEXT("owner"),TEXT("party"));
			else if (bShared) Copy(*Row,D,TEXT("group_id>owner"));
			if (const FList Begins = Patterns(*Row,TEXT("begins")); Begins.Num())
			{
				D.SetArrayField(TEXT("begins"),Begins);
				D.SetStringField(TEXT("begins_for"),D.HasField(TEXT("owner")) ? TEXT("owner") : bShared ? TEXT("group") : TEXT("person"));
			}
			if (const auto When = ForAnyMember(S.WhenIn(*Row,TEXT("start_when"),Playing(bShared)),Crew)) D.SetObjectField(TEXT("start_when"),When);
			for (const TCHAR* Field : {TEXT("on_start"),TEXT("on_fail")})
				if (const FList Steps = ForMembers(S.StepsIn(*Row,Field,Playing(bShared)),Crew); Steps.Num()) D.SetArrayField(Field,Steps);
			if (const FList Paid = Rewards(S,*Row,bShared); Paid.Num()) D.SetArrayField(TEXT("rewards"),Paid);
			if (Row->HasField(TEXT("seconds"))) D.SetNumberField(TEXT("time_limit"),FMath::Max<int64>(1,Ms(Num(*Row,TEXT("seconds")))));
			if (Row->HasField(TEXT("rest")))
			{
				const FString By = Str(*Row,TEXT("rest_by"),TEXT("end"));
				const double Rest = Num(*Row,TEXT("rest"));
				if (By != TEXT("day")) D.SetNumberField(By == TEXT("clock") ? TEXT("period") : TEXT("rest"),FMath::Max<int64>(1,Ms(Rest)));
				else
				{
					FRow& Once = Ensure(D,TEXT("once_per"));
					Once.SetStringField(TEXT("clock"),TEXT("world"));
					Once.SetNumberField(TEXT("days"),FMath::Max(1.,FMath::RoundToDouble(Rest)));
					Once.SetBoolField(TEXT("rolling"),true);
				}
			}
			FList Needed;
			if (const auto* Roles = Obj(*Row,TEXT("roles")))
				for (const auto& Pair : Roles->Values)
				{
					Needed.Add(MakeShared<FJsonValueString>(*Pair.Key));
					// Whoever starts the quest names the people. The definition only says what happens without them.
					const auto* Role = Pair.Value->Type == EJson::Object ? Pair.Value->AsObject().Get() : nullptr;
					if (Role && !IsEmpty(*Role,TEXT("if_lost"))) Ensure(D,TEXT("on_loss")).SetStringField(Pair.Key,Str(*Role,TEXT("if_lost")));
				}
			if (Needed.Num()) { D.SetArrayField(TEXT("needs_roles"),Needed); S.Miss(TEXT("the_game_chooses"),TEXT("roles")); }
			FRow& Data = Ensure(D,TEXT("data"));
			if (const auto* Shows = Obj(*Row,TEXT("shows"))) Data = *Clone(*Shows);
			Copy(*Row,Data,TEXT("title description"));
			if (const auto* Words = Obj(*Row,TEXT("words")))
				for (const auto& Pair : Words->Values)
				{
					// A screen asks for them when it shows a text of the quest.
					FScribe::FInside In(S,TEXT("words"));
					static const FVoice Reading = {{TEXT("me"),TEXT("@issuer")}};
					const auto Asked = Pair.Value->Type == EJson::Object ? S.WhenIn(*Words,*Pair.Key,Reading) : nullptr;
					if (Asked) for (const TCHAR* Bound : {TEXT("at_least"),TEXT("at_most"),TEXT("is")}) Asked->RemoveField(Bound);
					Ensure(Data,TEXT("words")).SetField(Pair.Key,Asked ? FValue(MakeShared<FJsonValueObject>(Asked)) : Pair.Value);
				}
			FList Steps;
			for (const FRow* Step : S.Of(TEXT("quest_step"),TEXT("quest_id"),Id))
			{
				const FString Name = Str(*Step,TEXT("quest_step_id"));
				S.At(TEXT("quest_step"),Name);
				S.Part(FString::Printf(TEXT("steps[%d]"),Steps.Num()));
				S.Part(Name);
				Steps.Add(MakeShared<FJsonValueObject>(ReadStep(S,*Step,bShared)));
			}
			S.At(TEXT("quest_def"),Id);
			if (Steps.IsEmpty()) S.Refuse(TEXT("no_steps"));
			// What ends the whole quest is watched by a step of its own. Nobody sees it, nobody can do it, and it can only fail.
			auto Fails = ForAnyMember(S.WhenIn(*Row,TEXT("fail_when"),Playing(bShared)),Crew);
			if (Row->HasField(TEXT("days")))
			{
				auto Late = MakeShared<FRow>();
				Late->SetStringField(TEXT("ask"),TEXT("quest_days"));
				Late->SetStringField(TEXT("run"),TEXT("$run"));
				Late->SetNumberField(TEXT("at_least"),Num(*Row,TEXT("days")));
				if (Fails)
				{
					auto Either = MakeShared<FRow>();
					Either->SetArrayField(TEXT("any"),{MakeShared<FJsonValueObject>(Fails),MakeShared<FJsonValueObject>(Late)});
					Fails = Either;
				}
				else Fails = Late;
			}
			if (Fails)
			{
				S.Part(FString::Printf(TEXT("steps[%d]"),Steps.Num()),Row->HasField(TEXT("days")) ? TEXT("days") : TEXT("fail_when"));
				auto Watch = MakeShared<FRow>(), Never = MakeShared<FRow>(), Always = MakeShared<FRow>();
				Always->SetArrayField(TEXT("all"),{});
				Never->SetObjectField(TEXT("not"),Always);
				Watch->SetStringField(TEXT("quest_step_id"),TEXT("ends_the_quest"));
				for (const TCHAR* Field : {TEXT("optional"),TEXT("hidden"),TEXT("quiet")}) Watch->SetBoolField(Field,true);
				Watch->SetObjectField(TEXT("done_when"),Never);
				Watch->SetObjectField(TEXT("fail_when"),Fails);
				Steps.Add(MakeShared<FJsonValueObject>(Watch));
			}
			D.SetArrayField(TEXT("steps"),Steps);
		}
	}

	// ---- In a scope

	/** Steps and rewards by the names that they had, for the runs that go on. */
	static TSharedRef<FRow> Changes(const FRow& Before, const FRow& After, const TMap<FString,FString>& Named)
	{
		auto Names = [](const FRow& Terms, const TCHAR* List, const TCHAR* Field)
		{
			TSet<FString> Out;
			for (const auto& V : Arr(Terms,List)) Out.Add(Str(*V->AsObject(),Field));
			return Out;
		};
		auto Out = MakeShared<FRow>();
		const auto Now = Names(After,TEXT("steps"),TEXT("quest_step_id"));
		FList Gone;
		for (const FString& Step : Names(Before,TEXT("steps"),TEXT("quest_step_id")))
			if (const FString* Next = Named.Find(Step); Next && Now.Contains(*Next)) Ensure(*Out,TEXT("step_map")).SetStringField(Step,*Next);
			else if (!Now.Contains(Step)) Gone.Add(MakeShared<FJsonValueString>(Step));
		if (Gone.Num()) Out->SetArrayField(TEXT("remove"),Gone);
		return Out;
	}

	static bool Install(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			Body->SetStringField(TEXT("quest_id"),R.Id);
			// The former names of steps are for the runs, not for the definition.
			TMap<FString,FString> Named;
			for (const auto& V : Arr(*Body,TEXT("steps")))
			{
				FRow& Step = *V->AsObject();
				for (const auto& Former : Arr(Step,TEXT("was"))) Named.Add(Former->AsString(),Str(Step,TEXT("quest_step_id")));
				Step.RemoveField(TEXT("was"));
			}
			const auto* Old = Held(*C.Root,TEXT("quests"),TEXT("$catalog"),R.Id);
			const auto* Terms = Old ? Obj(*Old,TEXT("terms")) : nullptr;
			const int64 Version = Old ? Int(*Old,TEXT("version")) : 0;
			if (Terms)
			{
				auto Mine = Clone(*Body), Theirs = Clone(*Terms);
				for (const auto& Row : {Mine,Theirs}) for (const TCHAR* Field : {TEXT("version"),TEXT("quest_id"),TEXT("do")}) Row->RemoveField(Field);
				if (Same(FJsonValueObject(Mine),FJsonValueObject(Theirs)) && !Bool(*Old,TEXT("retired"))) return true;
				auto Upgrades = Obj(*Old,TEXT("upgrades")) ? Clone(*Obj(*Old,TEXT("upgrades"))) : MakeShared<FRow>();
				Upgrades->SetObjectField(LexToString(Version),Changes(*Terms,*Body,Named));
				Body->SetObjectField(TEXT("upgrades"),Upgrades);
			}
			Body->SetNumberField(TEXT("version"),Version + 1);
			return Do(C,TEXT("quest_define"),*Body);
		});
	}
}

void RegisterESGQuestContent()
{
	using namespace ESG;
	using namespace ESG::Content;
	namespace Own = ESG::Content::Quests;
	FReader Reader;
	Reader.Tables = TEXT("quest_def(quest_id):tags,begins,start_when,fail_when,on_start,on_fail,rewards,roles,words,shows quest_step(quest_step_id):filter,also,in_order,done_when,needs,closes,fail_when,rewards,shows");
	Reader.Names = TEXT("quest:quest_def:quest quest_id:quest_def:quest");
	Reader.Read = &Own::Read;
	FKind Quest;
	Quest.Name = TEXT("quest");
	Quest.Order = 70;
	Quest.Install = &Own::Install;
	Quest.Has = [](const FJsonObject& Root, const FString& Id) { const auto* Row = Held(Root,TEXT("quests"),TEXT("$catalog"),Id); return Row && !Bool(*Row,TEXT("retired")); };
	Quest.Rename = [](FESGContext& C, const FString& From, const FString& To)
	{
		// One step takes so many runs along, also those that were over long ago.
		for (bool bMore = true; bMore; bMore = Bool(*C.Output,TEXT("more")))
		{
			FRow Step;
			Step.SetStringField(TEXT("quest_id"),From);
			Step.SetStringField(TEXT("to"),To);
			Step.SetNumberField(TEXT("limit"),256);
			if (!Do(C,TEXT("quest_rename"),Step)) return false;
		}
		return true;
	};
	Quest.Remove = [](FESGContext& C, const FString& Id)
	{
		// Whoever plays it plays it to its end. Then it leaves, and nobody can take it any more.
		const auto Runs = ESG::Quests::RunNames(*C.Root,[&](const FRow& Run) { return Str(Run,TEXT("quest_id")) == Id && ESG::Quests::IsOpen(Run); });
		if (Runs.Num())
		{
			C.Where = TEXT("quests/") + Runs[0];
			return C.Fail(TEXT("quest_in_use"));
		}
		const auto* Old = Held(*C.Root,TEXT("quests"),TEXT("$catalog"),Id);
		FRow Gone;
		Gone.SetStringField(TEXT("quest_id"),Id);
		Gone.SetNumberField(TEXT("version"),Int(*Old,TEXT("version")) + 1);
		Gone.SetBoolField(TEXT("retired"),true);
		return Do(C,TEXT("quest_define"),Gone);
	};
	Reader.Kinds = {Quest};
	Reader.Actions = {{TEXT("quest_start"),&Own::Start}};
	Reader.Questions = {{TEXT("quest_status"),&Own::Status}};
	Register(TEXT("quests"),Reader);
}
