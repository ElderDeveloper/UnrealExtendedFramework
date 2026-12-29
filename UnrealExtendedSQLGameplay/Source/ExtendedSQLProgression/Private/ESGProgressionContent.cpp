// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"
#include "ESGWorld.h"

// Trees, ladders and collections of the Gameplay editor. All three are trees of the runtime: one with ranks, one with a
// counter that has levels, one with a list of entries. What a ladder or a collection counts comes from a trigger.
namespace ESG::Content::Progression
{
	static const TCHAR* Counter = TEXT("steps");
	static const TCHAR* Guide = TEXT("entries");

	// ---- Words

	static TSharedPtr<FRow> Track(FScribe& S, const FRow& A, const TCHAR* Kind, const TCHAR* Name)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(Kind,Name);
		Out->SetStringField(TEXT("of"),S.Who(A));
		Copy(A,*Out,TEXT("track"));
		// A track of the file has its nodes there too.
		const FString Id = Str(A,TEXT("track")), Node = Str(A,TEXT("node"));
		if (S.Find(TEXT("progression_track"),TEXT("progression_track_id"),Id) &&
			!S.Of(TEXT("progression_node"),TEXT("progression_track_id"),Id).ContainsByPredicate([&](const FRow* Row) { return Str(*Row,TEXT("progression_node_id")) == Node; })) S.Refuse(TEXT("unknown_node"),TEXT("node"));
		return Out;
	}
	static TSharedPtr<FRow> Grant(FScribe& S, const FRow& A)
	{
		auto Out = Track(S,A,TEXT("do"),TEXT("progression_grant"));
		Copy(A,*Out,TEXT("node"));
		Out->SetStringField(TEXT("source"),TEXT("@new"));
		return Out;
	}
	static TSharedPtr<FRow> Discover(FScribe& S, const FRow& A)
	{
		auto Out = Track(S,A,TEXT("do"),TEXT("progression_discover"));
		Out->SetStringField(TEXT("collection"),Guide);
		Copy(A,*Out,TEXT("node>entry"));
		Out->SetStringField(TEXT("occurrence"),TEXT("@new"));
		return Out;
	}
	static TSharedPtr<FRow> Rank(FScribe& S, const FRow& A)
	{
		auto Out = Track(S,A,TEXT("ask"),TEXT("progression_rank"));
		Copy(A,*Out,TEXT("node"));
		Out->SetNumberField(TEXT("at_least"),1);
		// A rule can ask about somebody else than the one who sets it off.
		Out->SetBoolField(TEXT("host"),true);
		return Out;
	}
	static TSharedPtr<FRow> Knows(FScribe& S, const FRow& A)
	{
		auto Out = Track(S,A,TEXT("ask"),TEXT("progression_knowledge"));
		Out->SetStringField(TEXT("collection"),Guide);
		Copy(A,*Out,TEXT("node>entry"));
		Out->SetBoolField(TEXT("is"),true);
		Out->SetBoolField(TEXT("host"),true);
		return Out;
	}

	// ---- Definitions

	/** Whoever buys or finds. On the track of one person that is always this person. */
	static const FVoice& Acting()
	{
		static const FVoice Voice = {{TEXT("me"),TEXT("@track.actor")}};
		return Voice;
	}
	/** Whoever gets something: the holder, or each of those who share the track. */
	static const FVoice& Getting()
	{
		static const FVoice Voice = {{TEXT("me"),TEXT("@track.recipient")}};
		return Voice;
	}

	static void ReadNodes(FScribe& S, const FRow& Row, const TArray<const FRow*>& Nodes, FRow& D)
	{
		const FString Id = Str(Row,TEXT("progression_track_id"));
		const FRow Free;
		const FRow* Price = Obj(Row,TEXT("price"));
		if (!Price) Price = &Free;
		const double PerWeight = Num(*Price,TEXT("per_weight"),100), Growth = Num(*Price,TEXT("growth"));
		// Whole prices that grow in whole steps need no help. The others are counted in thousandths.
		bool bWhole = true;
		for (const FRow* Node : Nodes)
			for (const double Part : {Num(*Node,TEXT("weight")) * PerWeight,Num(*Node,TEXT("weight")) * PerWeight * Growth}) bWhole &= FMath::IsNearlyEqual(Part,FMath::RoundToDouble(Part),1.e-9);
		if (!bWhole)
		{
			D.SetStringField(TEXT("price_policy"),TEXT("thousandths"));
			D.SetNumberField(TEXT("price_policy_version"),1);
		}
		TMap<FString,TSet<FString>> Links;
		for (const FRow* Edge : S.Of(TEXT("progression_edge"),TEXT("progression_track_id"),Id))
		{
			// A way can be walked from both ends.
			const FString From = Str(*Edge,TEXT("from_node")), To = Str(*Edge,TEXT("to_node"));
			Links.FindOrAdd(To).Add(From);
			Links.FindOrAdd(From).Add(To);
		}
		// A rank that no way leads to can be given, and the others can be bought all the same.
		TArray<FString> Reached;
		for (const FRow* Node : Nodes) if (Num(*Node,TEXT("entry")) != 0) Reached.Add(Str(*Node,TEXT("progression_node_id")));
		for (int32 I = 0; I < Reached.Num(); ++I) if (const auto* Next = Links.Find(Reached[I])) for (const FString& Other : *Next) Reached.AddUnique(Other);
		FRow& All = Ensure(D,TEXT("nodes"));
		for (const FRow* Node : Nodes)
		{
			const FString Name = Str(*Node,TEXT("progression_node_id"));
			S.At(TEXT("progression_node"),Id + TEXT("/") + Name);
			S.Part(TEXT("nodes.") + Name);
			FRow& N = Ensure(All,Name);
			const double Base = Num(*Node,TEXT("weight")) * PerWeight, Scale = bWhole ? 1. : 1000.;
			Copy(*Node,N,TEXT("title hint>text ranks>cap bonus>gives"));
			if (Base > 0 && IsEmpty(*Price,TEXT("item"))) S.Refuse(TEXT("no_currency"),TEXT("weight"));
			N.SetNumberField(TEXT("price"),FMath::RoundToDouble(Base * Scale));
			if (Growth != 0) N.SetNumberField(TEXT("increase"),FMath::RoundToDouble(Base * Growth * Scale));
			if (Num(*Node,TEXT("entry")) != 0) N.SetBoolField(TEXT("entry"),true);
			if (!Reached.Contains(Name)) { N.SetBoolField(TEXT("granted"),true); S.Miss(TEXT("no_way_there"),TEXT("entry")); }
			if (const auto* From = Links.Find(Name))
			{
				TArray<FString> Names = From->Array();
				Names.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
				FList List;
				for (const FString& Other : Names) List.Add(MakeShared<FJsonValueString>(Other));
				N.SetArrayField(TEXT("from"),List);
			}
			if (const FList Steps = S.StepsIn(*Node,TEXT("rewards"),Getting()); Steps.Num()) { N.SetArrayField(TEXT("on_buy"),Steps); S.Part(TEXT("nodes.") + Name + TEXT(".on_buy"),TEXT("rewards")); }
			if (const auto When = S.WhenIn(*Node,TEXT("only_when"),Acting())) { N.SetObjectField(TEXT("when"),When); S.Part(TEXT("nodes.") + Name + TEXT(".when"),TEXT("only_when")); }
		}
	}

	static void Read(FScribe& S)
	{
		for (const auto& Row : S.Rows(TEXT("progression_track")))
		{
			const FString Id = Str(*Row,TEXT("progression_track_id")), Kind = Str(*Row,TEXT("kind"),TEXT("tree"));
			S.At(TEXT("progression_track"),Id);
			FRow& D = S.Define(TEXT("track"),Id,*Row);
			const auto Nodes = S.Of(TEXT("progression_node"),TEXT("progression_track_id"),Id);
			if (const FString Holder = Str(*Row,TEXT("holder"),TEXT("character")); Holder != TEXT("character"))
			{
				// A party has neither attributes nor a bag. What it shares belongs to each of them, and whoever buys pays.
				Copy(*Row,D,TEXT("holder"));
				D.SetStringField(TEXT("to"),TEXT("each"));
				D.SetStringField(TEXT("paid_by"),TEXT("buyer"));
				if (Holder == TEXT("world")) D.SetStringField(TEXT("group"),TEXT("party"));
			}
			Ensure(D,TEXT("nodes"));
			// What a save has and the file does not is paid back. Nobody loses a rank because the way to it has gone.
			Ensure(D,TEXT("removed")).SetStringField(TEXT("*"),TEXT("refund"));
			D.SetStringField(TEXT("over_cap"),TEXT("refund"));
			D.SetStringField(TEXT("stranded"),TEXT("keep"));
			if (Kind == TEXT("tree"))
			{
				if (const FRow* Price = Obj(*Row,TEXT("price")); Price && Price->HasField(TEXT("item")))
				{
					D.SetStringField(TEXT("currency"),Str(*Price,TEXT("item")));
					D.SetStringField(TEXT("paid_with"),TEXT("item"));
					// One price for all trees of a holder, or for each tree its own.
					if (Bool(*Price,TEXT("across"))) D.SetStringField(TEXT("prices"),TEXT("holder"));
				}
				if (Num(*Row,TEXT("reset_fee")) > 0) D.SetNumberField(TEXT("reset_fee"),FMath::RoundToDouble(Num(*Row,TEXT("reset_fee"))));
				ReadNodes(S,*Row,Nodes,D);
				continue;
			}
			FList Levels, Entries;
			FRow Sets, Conditions;
			for (const FRow* Node : Nodes)
			{
				const FString Name = Str(*Node,TEXT("progression_node_id"));
				S.At(TEXT("progression_node"),Id + TEXT("/") + Name);
				Entries.Add(MakeShared<FJsonValueString>(Name));
				if (Kind != TEXT("ladder"))
				{
					S.Part(FString::Printf(TEXT("collections.%s"),Guide));
					if (const FList Steps = S.StepsIn(*Node,TEXT("rewards"),Getting()); Steps.Num())
					{
						FRow& Set = Ensure(Sets,Name);
						Set.SetArrayField(TEXT("entries"),{Entries.Last()});
						Set.SetArrayField(TEXT("actions"),Steps);
						S.Part(FString::Printf(TEXT("collections.%s.sets.%s"),Guide,*Name),TEXT("rewards"));
					}
					if (const auto When = S.WhenIn(*Node,TEXT("only_when"),Acting()))
					{
						Conditions.SetObjectField(Name,When);
						S.Part(FString::Printf(TEXT("collections.%s.when.%s"),Guide,*Name),TEXT("only_when"));
					}
					continue;
				}
				S.Part(FString::Printf(TEXT("metrics.%s.levels[%d]"),Counter,Levels.Num()));
				auto Level = MakeShared<FRow>();
				if (!Node->HasField(TEXT("at"))) S.Refuse(TEXT("no_count"),TEXT("at"));
				Level->SetNumberField(TEXT("at"),FMath::RoundToDouble(Num(*Node,TEXT("at"))));
				Level->SetArrayField(TEXT("actions"),S.StepsIn(*Node,TEXT("rewards"),Getting()));
				// Whoever has had this milestone does not get it again when it moves.
				Level->SetStringField(TEXT("id"),Name);
				Levels.Add(MakeShared<FJsonValueObject>(Level));
			}
			S.At(TEXT("progression_track"),Id);
			auto Step = MakeShared<FRow>();
			Step->SetStringField(TEXT("track"),Id);
			Step->SetStringField(TEXT("occurrence"),TEXT("@new"));
			if (Kind == TEXT("ladder"))
			{
				Levels.StableSort([](const FValue& L, const FValue& R) { return Num(*L->AsObject(),TEXT("at")) < Num(*R->AsObject(),TEXT("at")); });
				FRow& Metric = Ensure(Ensure(D,TEXT("metrics")),Counter);
				Metric.SetArrayField(TEXT("levels"),Levels);
				// A milestone of the editor pays as soon as it is reached.
				Metric.SetBoolField(TEXT("auto"),true);
				Step->SetStringField(TEXT("do"),TEXT("progression_add"));
				Step->SetStringField(TEXT("metric"),Counter);
				Step->SetStringField(TEXT("amount"),TEXT("@event.amount"));
			}
			else
			{
				FRow& Book = Ensure(Ensure(D,TEXT("collections")),Guide);
				Book.SetArrayField(TEXT("entries"),Entries);
				Book.SetBoolField(TEXT("auto"),true);
				if (Sets.Values.Num()) Book.SetObjectField(TEXT("sets"),Clone(Sets));
				if (Conditions.Values.Num()) Book.SetObjectField(TEXT("when"),Clone(Conditions));
				Step->SetStringField(TEXT("do"),TEXT("progression_discover"));
				Step->SetStringField(TEXT("collection"),Guide);
				Step->SetStringField(TEXT("entry"),TEXT("@event.subject"));
			}
			// The trigger that feeds it. Install takes this part out of the tree.
			if (const FRow* Counts = Obj(*Row,TEXT("counts")); Counts && !IsEmpty(*Counts,TEXT("event")))
			{
				FRow& Feed = Ensure(D,TEXT("feed"));
				Feed.SetStringField(TEXT("event"),Str(*Counts,TEXT("event")));
				// One event counts once for all who share a ladder, whoever it belongs to.
				Feed.SetStringField(TEXT("holder"),Kind == TEXT("ladder") && D.HasField(TEXT("to")) ? TEXT("scope") : TEXT("person"));
				const FString About = SubjectOf(Str(*Counts,TEXT("event")));
				SetSubject(*Counts,Feed,true);
				if (Kind != TEXT("ladder"))
				{
					if (IsEmpty(*Counts,TEXT("subject"))) Ensure(Feed,TEXT("filter")).SetArrayField(About,Entries);
					Step->SetStringField(TEXT("entry"),TEXT("@event.") + About);
				}
				Feed.SetArrayField(TEXT("actions"),{MakeShared<FJsonValueObject>(Step)});
			}
		}
	}

	// ---- In a scope

	static FString FeedOf(const FString& Id) { return World::Named(TEXT("track_") + Id); }
	static bool Feed(FESGContext& C, const FString& Id, const FRow* Source)
	{
		const FString Name = FeedOf(Id);
		const auto* Old = Held(*C.Root,TEXT("rules"),TEXT("triggers"),Name);
		if (!Source) return !Old || Do(C,TEXT("rule_trigger_stop"),{{TEXT("trigger"),Name}});
		auto Next = Clone(*Source);
		Next->SetStringField(TEXT("trigger"),Name);
		Next->SetStringField(TEXT("repeat"),TEXT("always"));
		Next->SetNumberField(TEXT("revision"),Old ? Int(*Old,TEXT("revision")) : 0);
		return Do(C,TEXT("rule_trigger"),*Next);
	}
	static bool Install(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			const auto Source = Body->TryGetField(TEXT("feed"));
			Body->RemoveField(TEXT("feed"));
			// The same content is no new edition. Every track would have to follow it.
			const auto* Old = Held(*C.Root,TEXT("progression"),TEXT("trees"),R.Id);
			const int64 Version = Old ? Int(*Old,TEXT("version")) : 0;
			Body->SetStringField(TEXT("tree"),R.Id);
			FString Conflict;
			Body->SetNumberField(TEXT("version"),FMath::Max<int64>(1,Version));
			if (!Version || !C.Attempt([&] { return Do(C,TEXT("progression_tree"),*Body); },Conflict))
			{
				Body->SetNumberField(TEXT("version"),Version + 1);
				if (!Do(C,TEXT("progression_tree"),*Body)) return false;
			}
			return Feed(C,R.Id,Source ? &*Source->AsObject() : nullptr);
		});
	}
}

void RegisterESGProgressionContent()
{
	using namespace ESG::Content;
	namespace Own = ESG::Content::Progression;
	FReader Reader;
	Reader.Tables = TEXT("progression_track(progression_track_id):price,counts progression_node(progression_track_id,progression_node_id):bonus,rewards,only_when progression_edge(progression_track_id,from_node,to_node)");
	Reader.Names = TEXT("track:progression_track:track");
	Reader.Read = &Own::Read;
	FKind Track;
	Track.Name = TEXT("track");
	Track.Order = 60;
	Track.Install = &Own::Install;
	Track.Has = [](const FJsonObject& Root, const FString& Id) { return Held(Root,TEXT("progression"),TEXT("trees"),Id) != nullptr; };
	Track.Rename = [](FESGContext& C, const FString& From, const FString& To)
	{
		FRow Next;
		Next.SetStringField(TEXT("track"),From);
		Next.SetStringField(TEXT("to"),To);
		Next.SetBoolField(TEXT("tree"),true);
		return Do(C,TEXT("progression_rename"),Next) && RenameTrigger(C,Own::FeedOf(From),Own::FeedOf(To));
	};
	Track.Remove = [](FESGContext& C, const FString& Id) { return Do(C,TEXT("progression_tree"),{{TEXT("tree"),Id}},TEXT("remove")) && Own::Feed(C,Id,nullptr); };
	Reader.Kinds = {Track};
	Reader.Actions = {{TEXT("progression_grant"),&Own::Grant},{TEXT("progression_discover"),&Own::Discover}};
	Reader.Questions = {{TEXT("progression_rank"),&Own::Rank},{TEXT("progression_known"),&Own::Knows}};
	Register(TEXT("progression"),Reader);
}
