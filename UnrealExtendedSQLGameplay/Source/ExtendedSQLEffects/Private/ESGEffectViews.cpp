// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectState.h"
#include "ESGEffectCueAccess.h"

namespace ESGEffects
{
bool Discloses(const FEffects& E, const FJsonObject& M, const FString& Viewer)
{
	const FString SeenBy = Str(E.ProgramOf(M),TEXT("seen_by"),TEXT("everyone"));
	return SeenBy == TEXT("everyone") || (SeenBy == TEXT("owner") && Str(M,TEXT("owner")) == Viewer);
}

// Rejoining viewers receive desired loops, never past impacts. No source
// identity, program body or captured attribute is part of the projection.
bool Cues(FESGContext& C, const FJsonObject& A)
{
	const FReading Reading(C);
	FEffects E(C);
	const auto Owner = Str(A,TEXT("owner"));
	const auto* Target = E.Target(Owner);
	const int64 Generation = E.GenerationOf(Owner);
	if (!Id(Owner) || !OptionalFields(A,EJson::Boolean,{TEXT("visible")}) || Int(A,TEXT("generation"),-1) != Generation) return C.Fail(TEXT("stale_owner"));
	C.Output->SetStringField(TEXT("owner"),Owner);
	C.Output->SetNumberField(TEXT("generation"),Generation);
	static const FJsonObject Nothing{};
	const auto* Saved = Obj(*C.Root,TEXT("rules"));
	const auto& Rules = Saved ? *Saved : Nothing;
	const int64 Committed = Int(Rules,TEXT("seq"));
	int64 Watermark = Committed + C.Events.Num();
	if (!OptionalFields(A,EJson::Boolean,{TEXT("socket_ready")}) || !IdList(A,TEXT("fields")) || !OptionalFields(A,EJson::Object,{TEXT("related_fields"),TEXT("input_fields")}) ||
		!OptionalIntegers(A,{TEXT("after")},0,Watermark)) return C.Fail(TEXT("invalid_cursor"));
	const auto* Related = Obj(A,TEXT("related_fields"));
	const auto* Inputs = Obj(A,TEXT("input_fields"));
	if (Related)
		for (const auto& Pair : Related->Values)
		{
			const auto* Grant = World::AsRow(Pair.Value);
			if (!Id(FString(*Pair.Key)) || FString(*Pair.Key) == Owner || !Grant || Int(*Grant,TEXT("generation")) <= 0 || !Grant->HasField(TEXT("fields")) || !IdList(*Grant,TEXT("fields"))) return C.Fail(TEXT("invalid_fields"));
		}
	if (Inputs)
		for (const auto& Pair : Inputs->Values)
			if (!Id(FString(*Pair.Key)) || !IdList(*Inputs,FString(*Pair.Key))) return C.Fail(TEXT("invalid_fields"));
	const auto* Viewer = E.Target(C.Issuer);
	const int64 ViewerGeneration = Viewer ? Int(*Viewer,TEXT("generation")) : 0;
	if (A.HasField(TEXT("viewer_generation")) && Int(A,TEXT("viewer_generation"),-1) != ViewerGeneration) return C.Fail(TEXT("stale_viewer"));
	if (A.HasField(TEXT("cue_ticket")))
	{
		const auto Ticket = Str(A,TEXT("cue_ticket"));
		if (!Id(Ticket)) return C.Fail(TEXT("invalid_cursor"));
		C.Output->SetStringField(TEXT("cue_ticket"),Ticket);
	}
	const bool bVisible = Bool(A,TEXT("visible"),true) && !E.Away(Owner) && !E.Away(C.Issuer) && (!Viewer || !Viewer->HasField(TEXT("quarantine"))) && (!Target || !Target->HasField(TEXT("quarantine")));
	auto Permitted = [&](const FJsonObject& Required)
	{
		if (const auto* People = Obj(Required,TEXT("owners")))
			for (const auto& Pair : People->Values)
			{
				const auto* Need = World::AsRow(Pair.Value);
				const auto* Fields = Need ? Obj(*Need,TEXT("fields")) : nullptr;
				const auto* Subject = E.Target(FString(*Pair.Key));
				const auto* Attributes = Subject ? Obj(*Subject,TEXT("attributes")) : nullptr;
				const auto* Grant = FString(*Pair.Key) == Owner ? &A : Related ? Obj(*Related,FString(*Pair.Key)) : nullptr;
				if (!Fields || !Grant || !Attributes || E.Away(FString(*Pair.Key)) || Subject->HasField(TEXT("quarantine")) ||
					Int(*Subject,TEXT("generation")) != Int(*Need,TEXT("generation")) || Int(*Grant,TEXT("generation")) != Int(*Need,TEXT("generation"))) return false;
				for (const auto& Field : Fields->Values)
				{
					const auto* D = Obj(*Attributes,FString(*Field.Key));
					if (!D || !Bool(*D,TEXT("available"),true) || !Has(Arr(*Grant,TEXT("fields")),FString(*Field.Key))) return false;
					if (const auto* Deltas = Obj(*Need,TEXT("deltas")); Deltas && Deltas->HasField(Field.Key) && !Bool(*D,TEXT("tells"))) return false;
				}
			}
		if (const auto* Names = Obj(Required,TEXT("inputs")))
			for (const auto& Pair : Names->Values)
				if (!Inputs || !Has(Arr(*Inputs,Str(Required,TEXT("effect"))),FString(*Pair.Key))) return false;
		return true;
	};
	auto Attach = [&](FJsonObject& Notice)
	{
		if (Str(Notice,TEXT("socket")).IsEmpty() || Bool(A,TEXT("socket_ready"),true)) return true;
		if (Str(Notice,TEXT("fallback")) != TEXT("world")) return false;
		Notice.SetStringField(TEXT("attach"),TEXT("world"));
		Notice.RemoveField(TEXT("socket"));
		return true;
	};
	FList Impacts;
	if (A.HasField(TEXT("after")) && bVisible)
	{
		const int64 After = Int(A,TEXT("after"));
		const auto* History = Obj(Rules,TEXT("history"));
		if (After < Int(Rules,TEXT("trimmed"))) C.Output->SetBoolField(TEXT("reset"),true);
		else for (int64 Seq=After+1; Seq<=Watermark; ++Seq)
		{
			const auto* Entry = Seq > Committed ? C.Events[int32(Seq-Committed-1)]->AsObject().Get() : (History ? Obj(*History,LexToString(Seq)) : nullptr);
			if (!Entry || Str(*Entry,TEXT("event")) != TEXT("effect_cue") || Str(*Entry,TEXT("owner")) != Owner || Int(*Entry,TEXT("generation")) != Generation || Str(*Entry,TEXT("recipient")) != C.Issuer) continue;
			// Earlier events did not record formula dependencies. They cannot
			// safely be exposed to a viewer after upgrading a saved world.
			const auto* Required = Obj(*Entry,TEXT("cue_access"));
			if (!Required || Int(*Entry,TEXT("recipient_generation"),-1) != ViewerGeneration || !Permitted(*Required)) continue;
			auto Notice = MakeShared<FJsonObject>();
			Notice->SetNumberField(TEXT("seq"),Seq);
			for (const TCHAR* Field : {TEXT("cue"),TEXT("attach"),TEXT("socket"),TEXT("fallback"),TEXT("strength"),TEXT("reliable"),TEXT("with"),TEXT("data")})
				if (Entry->HasField(Field)) Notice->SetField(Field,Entry->TryGetField(Field));
			if (Attach(*Notice)) Impacts.Add(MakeShared<FJsonValueObject>(Notice));
			if (Impacts.Num() == 64) { Watermark = Seq; break; }
		}
	}
	C.Output->SetArrayField(TEXT("impacts"),Impacts);
	C.Output->SetNumberField(TEXT("watermark"),Watermark);
	auto& Loops = Ensure(*C.Output,TEXT("loops"));
	if (bVisible)
		for (const FString& Key : E.Ordered(Owner))
		{
			const auto Row = E.Hold(Key);
			const auto& M = *Row;
			if (!E.IsOn(M) || !Bool(M,TEXT("selected")) || Int(M,TEXT("generation")) != Generation || !Discloses(E,M,C.Issuer)) continue;
			for (const auto& V : Arr(E.ProgramOf(M),TEXT("shows")))
			{
				const auto& Show = *V->AsObject();
				if (Show.HasField(TEXT("on"))) continue;
				const FString Role = Str(Show,TEXT("for"),TEXT("target"));
				if (Str(M,Role == TEXT("target") ? FString(TEXT("owner")) : Role) != C.Issuer || E.Bound(M,Role) != ViewerGeneration) continue;
				const FString Cue = Str(Show,TEXT("cue"));
				const FString Name = (Bool(Show,TEXT("first")) ? Str(M,TEXT("cue_group"),Key) : Key) + TEXT("/") + Cue;
				if (Loops.HasField(Name)) continue;
				FJsonObject Required;
				if (!FCueAccess{E,M,Required}.Gather(Show) || !Permitted(Required)) continue;
				double Strength = 1;
				auto Extras = MakeShared<FJsonObject>();
				if (!E.ShowValue(Show,M,nullptr,Strength,*Extras)) continue;
				auto& Loop = Ensure(Loops,Name);
				Loop.SetStringField(TEXT("cue"),Cue);
				if (!Extras->Values.IsEmpty()) Loop.SetObjectField(TEXT("with"),Extras);
				if (const auto* Data = Obj(Show,TEXT("data"))) Loop.SetObjectField(TEXT("data"),Clone(*Data));
				Loop.SetStringField(TEXT("attach"),Str(Show,TEXT("at"),TEXT("target")));
				Loop.SetStringField(TEXT("socket"),Str(Show,TEXT("socket")));
				Loop.SetStringField(TEXT("fallback"),Str(Show,TEXT("fallback"),TEXT("skip")));
				Loop.SetNumberField(TEXT("strength"),Strength);
				if (!Attach(Loop)) Loops.RemoveField(Name);
			}
		}
	C.Output->SetNumberField(TEXT("count"),Loops.Values.Num());
	return true;
}

/** effect_find, effect_left, effect_stacks and effect_labels. A count and the last match for a condition. For the host also
 * every match, in pages. */
bool Look(FESGContext& C, const FJsonObject& A)
{
	const FReading Reading(C);
	FEffects E(C);
	const FString Owner = Str(A,TEXT("owner")), Handle = Str(A,TEXT("handle")), Effect = Str(A,TEXT("effect")), Source = Str(A,TEXT("source"));
	const auto* Query = Obj(A,TEXT("query"));
	const bool bViewer = IsRestricted(C), bList = C.Operation == TEXT("effect_find") && !bViewer;
	const int64 After = Int(A,TEXT("after")), Limit = Int(A,TEXT("limit"),64);
	FString Field;
	if (A.HasField(TEXT("query")) && (!Query || (!Query->Values.IsEmpty() && !CheckCondition(*Query,Field)))) return C.Fail(TEXT("invalid_filter"));
	if (!OptionalIds(A,{TEXT("owner"),TEXT("source"),TEXT("label"),TEXT("effect")}) || !OptionalIntegers(A,{TEXT("after"),TEXT("limit")},0) || Limit < 1 || Limit > 256 || (bViewer && Owner.IsEmpty())) return C.Fail(TEXT("invalid_filter"));
	TArray<FString> Handles;
	if (!Handle.IsEmpty()) { if (E.Member(Handle)) Handles.Add(Handle); }
	else if (!Owner.IsEmpty()) Handles = E.Ordered(Owner);
	else if (!Source.IsEmpty() && E.Target(Source))
	{
		// What somebody has cast on themselves is not in the list of what they have sent.
		Handles = E.Sent(Source);
		for (const FString& Key : E.Ordered(Source)) Handles.AddUnique(Key);
		Handles.Sort([&](const FString& L, const FString& R) { return Int(*E.Member(L),TEXT("sequence")) < Int(*E.Member(R),TEXT("sequence")); });
	}
	else Handles = E.Everybody();
	int32 Count = 0;
	bool bMore = false, bHidden = false;
	auto Rows = MakeShared<FJsonObject>();
	for (const FString& Key : Handles)
	{
		const auto M = E.Hold(Key);
		if ((!Owner.IsEmpty() && Str(*M,TEXT("owner")) != Owner) || (!Effect.IsEmpty() && Str(*M,TEXT("effect")) != Effect) || (!Source.IsEmpty() && Str(*M,TEXT("source")) != Source && Str(*M,TEXT("origin")) != Source) ||
			(Bool(A,TEXT("eligible")) && !E.IsOn(*M)) || (Query && !Query->Values.IsEmpty() && E.Match(*Query,*M) != 1)) continue;
		// The host approved this question, but the definition says that nobody may know the answer.
		if (bViewer && !Discloses(E,*M,C.Issuer)) { bHidden = true; continue; }
		if (Handle.IsEmpty() && Int(*M,TEXT("sequence")) <= After) continue;
		if (bList && Rows->Values.Num() >= Limit) { bMore = true; break; }
		E.Report(*M);
		++Count;
		if (!bList) continue;
		const auto Row = C.Output;
		for (const TCHAR* K : {TEXT("effect"),TEXT("origin"),TEXT("source"),TEXT("source_kind"),TEXT("grant"),TEXT("level"),TEXT("copies"),TEXT("strength"),TEXT("clock"),TEXT("set")}) if (M->HasField(K)) Row->SetField(K,M->TryGetField(K));
		if (M->HasField(TEXT("end"))) Row->SetNumberField(TEXT("ends_at"),Int(*M,TEXT("end")));
		if (M->HasField(TEXT("inhibited"))) Row->SetBoolField(TEXT("held"),true);
		for (const TCHAR* K : {TEXT("freezes"),TEXT("silences")})
			if (const auto* Reasons = Obj(*M,K); Reasons && Reasons->Values.Num())
			{
				FList Names;
				for (const FString& Reason : World::SortedKeys(*Reasons)) Names.Add(MakeShared<FJsonValueString>(Reason));
				Row->SetArrayField(FString(K) == TEXT("freezes") ? TEXT("frozen_by") : TEXT("silenced_by"),Names);
			}
		// Why it does not do what it should: a value that cannot be folded, or an ending that was refused.
		for (const TCHAR* K : {TEXT("trouble"),TEXT("stuck")}) if (const auto* Problem = Obj(*M,K)) Row->SetStringField(TEXT("problem"),Str(*Problem,TEXT("reason")));
		Rows->SetObjectField(Key,Row);
		C.Output = MakeShared<FJsonObject>(*Row);
	}
	if (bHidden && !Count) return C.Fail(TEXT("private"));
	C.Output->SetNumberField(TEXT("count"),Count);
	if (bList) { C.Output->SetObjectField(TEXT("effects"),Rows); C.Output->SetBoolField(TEXT("more"),bMore); }
	if (A.HasField(TEXT("label")))
	{
		const FString Label = Str(A,TEXT("label"));
		const int32 Holders = E.LabelCount(Owner,Label);
		if (bViewer && Holders)
		{
			int32 Secret = 0;
			for (const FString& Key : E.Ordered(Owner))
				if (const auto& M = *E.Member(Key); E.Works(M,TEXT("labels")) && !Discloses(E,M,C.Issuer)) Secret += Has(Arr(E.ProgramOf(M),TEXT("labels")),Label) || Has(Arr(M,TEXT("labels")),Label);
			if (Secret == Holders) return C.Fail(TEXT("private"));
		}
		C.Output->SetBoolField(TEXT("present"),Holders > 0);
		C.Output->SetBoolField(TEXT("value"),Holders > 0);
	}
	if (C.Operation == TEXT("effect_left") && Count) C.Output->SetNumberField(TEXT("value"),Int(*C.Output,TEXT("remaining")));
	return true;
}

bool Levels(FESGContext& C, const FJsonObject& A)
{
	const FReading Reading(C);
	FEffects E(C);
	const auto Owner = Str(A,TEXT("owner")), Name = Str(A,TEXT("effect"));
	if (!Id(Owner) || !Id(Name) || (IsRestricted(C) && C.Issuer != Owner)) return C.Fail(TEXT("access_denied"));
	double Total = 0;
	int32 Count = 0;
	for (const FString& Key : E.Ordered(Owner))
	{
		const auto& M = *E.Member(Key);
		if (!E.Works(M,TEXT("values")) || Str(M,TEXT("effect")) != Name) continue;
		if (IsRestricted(C) && !Discloses(E,M,C.Issuer)) return C.Fail(TEXT("private"));
		Total += Num(M,TEXT("level"),1);
		++Count;
	}
	if (!FMath::IsFinite(Total)) return C.Fail(TEXT("invalid_amount"));
	C.Output->SetNumberField(TEXT("value"),Total);
	C.Output->SetNumberField(TEXT("count"),Count);
	return true;
}

static void DescribeFor(const FJsonObject& D, FJsonObject& Out)
{
	for (const TCHAR* K : {TEXT("title"),TEXT("description"),TEXT("icon"),TEXT("tags"),TEXT("display")}) if (D.HasField(K)) Out.SetField(K,D.TryGetField(K));
}

/** What one player may know about the effects on somebody, for icons and timers. One entry for each group. Which owners a
 * player may look at is for the host to decide, in Allow Gameplay View. */
static bool ViewEffects(FEffects& E, const FJsonObject& A)
{
	auto& C = E.C;
	const FString Owner = Str(A,TEXT("owner"),C.Issuer);
	if (!Id(Owner)) return C.Fail(TEXT("invalid_view"));
	const auto* Row = E.Target(Owner);
	C.Output->SetStringField(TEXT("owner"),Owner);
	auto& Shown = Ensure(*C.Output,TEXT("effects"));
	if (Row && Row->HasField(TEXT("quarantine"))) { C.Output->SetBoolField(TEXT("partial"),true); return true; }
	C.Output->SetNumberField(TEXT("generation"),E.GenerationOf(Owner));
	const bool bOwn = Owner == C.Issuer;
	bool bPartial = false;
	for (const FString& Handle : E.Ordered(Owner))
	{
		const auto& M = *E.Member(Handle);
		if (!Discloses(E,M,C.Issuer)) { bPartial = true; continue; }
		const FString Key = Str(M,TEXT("cue_group"),Handle);
		const bool bNew = !Shown.HasField(Key);
		auto& Entry = Ensure(Shown,Key);
		if (bNew)
		{
			Entry.SetStringField(TEXT("effect"),Str(M,TEXT("effect")));
			if (M.HasField(TEXT("clock"))) Entry.SetField(TEXT("clock"),M.TryGetField(TEXT("clock")));
		}
		Entry.SetNumberField(TEXT("stacks"),Int(Entry,TEXT("stacks"))+1);
		if (bOwn && (bNew || Bool(M,TEXT("selected")))) Entry.SetNumberField(TEXT("level"),Num(M,TEXT("level"),1));
		if (!E.IsOn(M)) Entry.SetBoolField(TEXT("held"),true);
		if (M.HasField(TEXT("paused_at")))
		{
			// Time stands still. A rest that does not run is no end that can be shown.
			if (M.HasField(TEXT("end"))) Entry.SetNumberField(TEXT("left_ms"),FMath::Max<int64>(0,Int(M,TEXT("end"))-Int(M,TEXT("paused_at"))));
			continue;
		}
		if (M.HasField(TEXT("end")))
		{
			// Members with clocks of their own: the next one that leaves, and the last.
			const int64 End = Int(M,TEXT("end")), First = Int(Entry,TEXT("ends_at"),MAX_int64), Last = FMath::Max(Int(Entry,TEXT("last_ends_at")),First == MAX_int64 ? 0 : First);
			Entry.SetNumberField(TEXT("ends_at"),FMath::Min(First,End));
			if (FMath::Max(Last,End) != FMath::Min(First,End)) Entry.SetNumberField(TEXT("last_ends_at"),FMath::Max(Last,End));
		}
		if (bOwn && M.HasField(TEXT("next")) && E.Strikes(M)) Entry.SetNumberField(TEXT("next_at"),FMath::Min(Int(Entry,TEXT("next_at"),MAX_int64),Int(M,TEXT("next"))));
	}
	if (bPartial) C.Output->SetBoolField(TEXT("partial"),true);
	return true;
}

/** The actions of the player who asks: which ones are ready, when the others are, and what is running. */
static bool ViewActions(FEffects& E, const FJsonObject& A)
{
	auto& C = E.C;
	const FString Owner = C.Issuer;
	const auto* Row = E.Target(Owner);
	C.Output->SetNumberField(TEXT("generation"),E.GenerationOf(Owner));
	auto& Shown = Ensure(*C.Output,TEXT("actions"));
	auto& Running = Ensure(*C.Output,TEXT("running"));
	const auto* Actions = E.Family(TEXT("actions"));
	if (!IdList(A,TEXT("uses"))) return C.Fail(TEXT("invalid_view"));
	if (!Actions || !Row || Row->HasField(TEXT("quarantine")) || E.Away(Owner)) return true;
	const FList Chosen = Arr(A,TEXT("uses"));
	int32 Count = 0;
	for (const FString& Name : World::SortedKeys(*Actions))
	{
		const auto* Known = Obj(*Actions,Name);
		if (!Known) continue;
		const auto& D = *Known;
		if (Str(D,TEXT("seen_by")) == TEXT("server") || (!Chosen.IsEmpty() && !Has(Chosen,Name)) || ++Count > 64) continue;
		FJsonObject Ask, Why;
		Ask.SetStringField(TEXT("owner"),Owner);
		Ask.SetStringField(TEXT("use"),Name);
		Ask.SetNumberField(TEXT("version"),Int(D,TEXT("version")));
		Ask.SetNumberField(TEXT("generation"),E.GenerationOf(Owner));
		const FString Status = AskUse(C,Ask,&Why);
		if (Status == TEXT("not_given")) continue;
		auto& Entry = Ensure(Shown,Name);
		Entry.SetNumberField(TEXT("version"),Int(D,TEXT("version")));
		// The rest and the price are the player's own. Any other reason may tell about somebody else.
		Entry.SetStringField(TEXT("status"),Listed(TEXT("ready resting too_expensive"),Status) ? Status : FString(TEXT("refused")));
		if (Status == TEXT("resting") && Int(Why,TEXT("remaining")) > 0) Entry.SetNumberField(TEXT("ready_at"),C.Now + Int(Why,TEXT("remaining")));
		if (Status == TEXT("too_expensive") && Str(Why,TEXT("payer")) == Owner) for (const TCHAR* K : {TEXT("attribute"),TEXT("shortfall")}) if (Why.HasField(K)) Entry.SetField(K,Why.TryGetField(K));
	}
	auto Handles = E.Ordered(Owner);
	for (const FString& Handle : E.Sent(Owner)) Handles.AddUnique(Handle);
	for (const FString& Handle : Handles)
	{
		const auto& M = *E.Member(Handle);
		if (Str(M,TEXT("use_owner")) != Owner || Int(M,TEXT("use_generation")) != E.GenerationOf(Owner)) continue;
		const auto* Action = E.Find(TEXT("actions"),Str(M,TEXT("use")));
		if ((Action && Str(*Action,TEXT("seen_by")) == TEXT("server")) || !Discloses(E,M,Owner)) continue;
		auto& Entry = Ensure(Running,LexToString(Int(M,TEXT("use_occurrence"))));
		Entry.SetStringField(TEXT("use"),Str(M,TEXT("use")));
		Entry.SetNumberField(TEXT("version"),Int(M,TEXT("use_version")));
		if (Bool(M,TEXT("use_cancellable"))) Entry.SetBoolField(TEXT("cancellable"),true);
	}
	return true;
}

/** effect_view, effect_actions and effect_info. A client can open these directly. */
bool View(FESGContext& C, const FJsonObject& A)
{
	const FReading Reading(C);
	FEffects E(C);
	return C.Operation == TEXT("effect_actions") ? ViewActions(E,A) : ViewEffects(E,A);
}

/** The words and pictures of definitions, and nothing of their rules. */
bool Info(FESGContext& C, const FJsonObject& A)
{
	const FReading Reading(C);
	FEffects E(C);
	if (!IdList(A,TEXT("effects")) || !IdList(A,TEXT("uses")) || Arr(A,TEXT("effects")).Num() + Arr(A,TEXT("uses")).Num() > 64) return C.Fail(TEXT("invalid_view"));
	auto& Effects = Ensure(*C.Output,TEXT("effects"));
	for (const auto& V : Arr(A,TEXT("effects")))
	{
		const auto* D = E.Definition(V->AsString());
		if (!D) continue;
		const FString SeenBy = Str(*D,TEXT("seen_by"),TEXT("everyone"));
		bool bAllowed = !IsRestricted(C) || SeenBy == TEXT("everyone");
		if (!bAllowed && SeenBy == TEXT("owner"))
			for (const FString& Handle : E.Ordered(C.Issuer)) bAllowed |= Str(*E.Member(Handle),TEXT("effect")) == V->AsString();
		if (!bAllowed) { C.Output->SetBoolField(TEXT("partial"),true); continue; }
		auto& Entry = Ensure(Effects,V->AsString());
		Entry.SetNumberField(TEXT("revision"),Int(*D,TEXT("revision")));
		DescribeFor(*D,Entry);
	}
	auto& Uses = Ensure(*C.Output,TEXT("uses"));
	for (const auto& V : Arr(A,TEXT("uses")))
	{
		const auto* D = E.Find(TEXT("actions"),V->AsString());
		if (!D) continue;
		if (IsRestricted(C) && Str(*D,TEXT("seen_by")) == TEXT("server")) { C.Output->SetBoolField(TEXT("partial"),true); continue; }
		auto& Entry = Ensure(Uses,V->AsString());
		Entry.SetNumberField(TEXT("version"),Int(*D,TEXT("version")));
		DescribeFor(*D,Entry);
		// A price is offered to whoever pays it.
		if (D->HasField(TEXT("costs"))) Entry.SetArrayField(TEXT("costs"),Arr(*D,TEXT("costs")));
	}
	return true;
}
}
