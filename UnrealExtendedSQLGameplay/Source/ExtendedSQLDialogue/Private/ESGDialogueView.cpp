// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGValidation.h"
#include "ESGWorld.h"

// What a player's screen may show of a talk, and what a host can ask about all of them.
namespace ESG::Dialogue
{
	static void Copy(const FJsonObject& From, FJsonObject& To, std::initializer_list<const TCHAR*> Fields)
	{
		for (const TCHAR* Field : Fields) if (const auto V = From.TryGetField(Field)) To.SetField(Field, V);
	}

	/** The receipts of one member. They stay readable, whatever happened to the talk since. */
	static void ShowReceipts(const FJsonObject& S, const FString& Player, const FString& Membership, FJsonObject& Out)
	{
		auto Own = MakeShared<FJsonObject>();
		int64 Latest = -1;
		if (const auto* Receipts = Obj(S, TEXT("receipts")))
			for (const auto& Pair : Receipts->Values)
			{
				const auto& R = *Pair.Value->AsObject();
				if (Str(R, TEXT("player")) != Player) continue;
				auto Shown = MakeShared<FJsonObject>();
				Copy(R, *Shown, {TEXT("service"), TEXT("operation"), TEXT("receipt"), TEXT("at")});
				Own->SetObjectField(Pair.Key, Shown);
				const int64 Step = FCString::Atoi64(*Pair.Key);
				if (Step > Latest)
				{
					Latest = Step;
					Out.SetField(TEXT("receipt"), R.TryGetField(TEXT("receipt")));
				}
			}
		if (Own->Values.Num()) Out.SetObjectField(TEXT("receipts"), Own);
		// A sale of the first saves had one receipt, for the controller who made it.
		else if (S.HasField(TEXT("receipt")) && !Obj(S, TEXT("receipts")) && Str(S, TEXT("leader")) == Player && Str(S, TEXT("receipt_for"), Membership) == Membership)
			Copy(S, Out, {TEXT("receipt")});
	}

	static void ShowWords(const FJsonObject* Texts, const FString& Text, const FJsonObject* Words, const FString& Culture, const TCHAR* Field, FJsonObject& Out)
	{
		const FString Shown = Localize(Texts ? Obj(*Texts, Text) : nullptr, Culture, Words);
		if (!Shown.IsEmpty()) Out.SetStringField(Field, Shown);
	}

	static void ViewLine(FESGContext& C, const FJsonObject& S, const FJsonObject& M, const FString& Culture, FJsonObject& Out)
	{
		const auto* Nodes = GraphPart(*C.Root, S, S, TEXT("nodes"));
		const auto* Texts = GraphPart(*C.Root, S, S, TEXT("texts"));
		const auto* N = Nodes ? Obj(*Nodes, Str(S, TEXT("node"))) : nullptr;
		if (!N) return;
		Out.SetStringField(TEXT("text"), Str(S, TEXT("text")));
		if (const auto* Speech = Obj(M, TEXT("speech"))) Caption(*Speech, Texts ? Obj(*Texts, Str(*Speech, TEXT("text"))) : nullptr, Culture, Out);
		Out.SetNumberField(TEXT("ends_at"), EndsAt(S));
		Out.SetStringField(TEXT("decides"), Str(*N, TEXT("decides"), TEXT("leader")));
		const auto& Menu = Arr(*N, TEXT("options"));
		const FString Paused = PausedBy(S);
		const bool bOpen = !IsExpired(C, S) && Paused.IsEmpty(), bDecides = CanDecide(S, *N, C.Issuer, M);
		bool bFresh = false;
		FValues Options;
		if (bDecides)
		{
			const auto Terms = ReadTerms(C, S, *Nodes, *N);
			const auto Now = ReadOffer(C, S, *Nodes, *N, Terms, C.Issuer, M);
			// An outdated offer shows nothing to press. The host publishes the new one.
			bFresh = !Compared(C, S, *N, Terms, Now, C.Issuer, M).bAny;
			Out.SetBoolField(TEXT("needs_refresh"), !bFresh);
			if (bFresh && M.HasField(TEXT("vote"))) Out.SetStringField(TEXT("vote"), Str(M, TEXT("vote")));
			if (bFresh && bOpen)
				for (const auto& Edge : Menu)
				{
					const FString Key = Edge->AsString();
					const bool bLocked = Now.Locked->HasField(Key);
					if (!bLocked && !Now.Edges.ContainsByPredicate([&](const FValue& V) { return V->AsString() == Key; })) continue;
					const auto& O = *Obj(*Nodes, Key);
					const auto* Words = Obj(*Now.Buttons, Key);
					auto Option = MakeShared<FJsonObject>();
					Option->SetStringField(TEXT("edge"), Key);
					Option->SetStringField(TEXT("button"), Str(O, TEXT("button")));
					if (Words) Option->SetObjectField(TEXT("words"), Clone(*Words));
					if (const auto* Shows = Obj(O, TEXT("shows"))) Option->SetObjectField(TEXT("shows"), Cues(C, S, *Shows));
					ShowWords(Texts, Str(O, TEXT("button")), Words, Culture, TEXT("localized"), *Option);
					if (bLocked)
					{
						Option->SetStringField(TEXT("locked"), Str(*Now.Locked, Key));
						ShowWords(Texts, Str(*Now.Locked, Key), Words, Culture, TEXT("localized_locked"), *Option);
					}
					Options.Add(MakeShared<FJsonValueObject>(Option));
				}
		}
		Out.SetArrayField(TEXT("options"), Options);
		Out.SetBoolField(TEXT("can_continue"), bDecides && bOpen && bFresh && Menu.IsEmpty() && !M.HasField(TEXT("vote")));
		if (!Paused.IsEmpty()) Out.SetStringField(TEXT("paused"), Paused);
		bool bAnswers = false;
		for (const auto& Pair : Obj(S, TEXT("members"))->Values) bAnswers |= !Arr(*Pair.Value->AsObject(), TEXT("edges")).IsEmpty();
		if (!bAnswers && !Menu.IsEmpty()) Copy(*N, Out, {TEXT("waits_for")});
	}

	/** View of the count in front of a group. It changes with every answer of somebody else, so it stands apart from
	 * the offer: a decision that names dialogue_view is not outdated because another member was faster. */
	static bool ShowVotes(FESGContext& C, const FJsonObject& A)
	{
		const FString Key = Str(A, TEXT("session"));
		const auto* S = FindTalk(*C.Root, Key);
		if (!S) return C.Fail(TEXT("missing_session"));
		const auto* Members = Obj(*S, TEXT("members"));
		const auto* M = Members ? Obj(*Members, C.Issuer) : nullptr;
		if (!M || IsRevoked(*S, C.Issuer)) return C.Fail(TEXT("not_member"));
		const auto* Nodes = GraphPart(*C.Root, *S, *S, TEXT("nodes"));
		const auto* N = Nodes ? Obj(*Nodes, Str(*S, TEXT("node"))) : nullptr;
		if (!N || Str(*S, TEXT("phase")) != TEXT("waiting")) return C.Fail(TEXT("no_vote"));
		FJsonObject Tally;
		int32 Voters = 0, Answered = 0;
		for (const auto& Pair : Members->Values)
		{
			const auto& Other = *Pair.Value->AsObject();
			if (!CanDecide(*S, *N, FString(*Pair.Key), Other)) continue;
			// How many have answered is no secret. What somebody else answered, or may answer, is.
			++Voters;
			const FString Vote = Str(Other, TEXT("vote"));
			if (Vote.IsEmpty()) continue;
			++Answered;
			Tally.SetNumberField(Vote, Int(Tally, Vote) + 1);
		}
		C.Output->SetStringField(TEXT("session"), Key);
		Copy(*S, *C.Output, {TEXT("step"), TEXT("ends_at")});
		C.Output->SetStringField(TEXT("decides"), Str(*N, TEXT("decides"), TEXT("leader")));
		C.Output->SetNumberField(TEXT("voters"), Voters);
		C.Output->SetNumberField(TEXT("answered"), Answered);
		Copy(*M, *C.Output, {TEXT("vote")});
		if (Bool(*N, TEXT("shows_votes"))) C.Output->SetObjectField(TEXT("tally"), Clone(Tally));
		return true;
	}

	static void ViewPrice(FESGContext& C, const FJsonObject& S, const FString& Culture, FJsonObject& Out)
	{
		const auto* Nodes = GraphPart(*C.Root, S, S, TEXT("nodes"));
		const FString Edge = Str(S, TEXT("proposal"));
		const auto* O = Nodes ? Obj(*Nodes, Edge) : nullptr;
		const auto* Price = O ? Obj(*O, TEXT("price")) : nullptr;
		Out.SetNumberField(TEXT("ends_at"), EndsAt(S));
		if (!Price || Resolve(S, Str(*Price, TEXT("payer"))) != C.Issuer) return;
		const auto* Terms = Obj(S, TEXT("terms"));
		const auto* Term = Terms ? Obj(*Terms, Edge) : nullptr;
		FJsonObject Frozen;
		Out.SetStringField(TEXT("button"), Str(*O, TEXT("button")));
		FreezeWords(C, S, C.Issuer, *O, Frozen);
		Copy(Frozen, Out, {TEXT("words")});
		ShowWords(GraphPart(*C.Root, S, S, TEXT("texts")), Str(*O, TEXT("button")), Obj(Out, TEXT("words")), Culture, TEXT("localized"), Out);
		if (!Price->HasField(TEXT("amount"))) return;
		const int64 Amount = Term ? Int(*Term, TEXT("amount")) : Int(*Price, TEXT("amount"));
		Out.SetStringField(TEXT("key"), FactOf(*Price));
		Out.SetNumberField(TEXT("amount"), Amount);
		// Only the payer learns whether the purse is deep enough.
		if (int64 Purse = 0; ReadFact(*C.Root, C.Issuer, FactOf(*Price), Purse)) Out.SetBoolField(TEXT("affordable"), Purse >= Amount);
	}

	bool View(FESGContext& C, const FString& Key, const FString& Culture)
	{
		const auto* Talk = FindTalk(*C.Root, Key);
		if (!Talk) return C.Fail(TEXT("missing_session"));
		const auto& S = *Talk;
		const auto* Members = Obj(S, TEXT("members"));
		const auto* M = Members ? Obj(*Members, C.Issuer) : nullptr;
		auto Out = MakeShared<FJsonObject>();
		if (IsRevoked(S, C.Issuer)) return C.Fail(TEXT("not_member"));
		if (!M)
		{
			// Somebody who bought something and left can still read the receipt, and nothing else.
			ShowReceipts(S, C.Issuer, FString(), *Out);
			if (Out->Values.IsEmpty()) return C.Fail(TEXT("not_member"));
			Out->SetStringField(TEXT("session"), Key);
			Out->SetStringField(TEXT("phase"), TEXT("left"));
			C.Output = Out;
			return true;
		}
		const FString Saved = Str(S, TEXT("phase"));
		const FString Phase = Saved != TEXT("closed") && !ProviderAvailable(S) ? TEXT("suspended") : Saved;
		const bool bLeads = Str(S, TEXT("leader")) == C.Issuer;
		Copy(S, *Out, {TEXT("dialogue"), TEXT("step"), TEXT("outcome"), TEXT("graph_version")});
		if (S.HasField(TEXT("dialogue"))) Out->SetField(TEXT("graph_version"), S.TryGetField(TEXT("version")));
		Out->SetStringField(TEXT("session"), Key);
		Out->SetStringField(TEXT("phase"), Phase);
		Out->SetStringField(TEXT("membership"), Str(*M, TEXT("membership")));
		Out->SetNumberField(TEXT("offer"), Phase == TEXT("closed") ? Int(S, TEXT("offer")) : Int(*M, TEXT("offer"), Int(S, TEXT("offer"))));
		Out->SetNumberField(TEXT("service_revision"), Int(S, TEXT("service_revision")));
		if (Phase != TEXT("closed")) Out->SetBoolField(TEXT("leads"), bLeads);
		if (Bool(*M, TEXT("observer"))) Out->SetBoolField(TEXT("observer"), true);
		if (Phase == TEXT("waiting")) ViewLine(C, S, *M, Culture, *Out);
		if (Phase == TEXT("confirming")) ViewPrice(C, S, Culture, *Out);
		if (Phase == TEXT("service") || Phase == TEXT("reconciling") || Phase == TEXT("settled"))
		{
			// The controls of a service belong to its present controller.
			const auto* Nodes = GraphPart(*C.Root, S, S, TEXT("nodes"));
			const auto* N = Nodes ? Obj(*Nodes, Str(S, TEXT("node"))) : nullptr;
			if (bLeads && N) Copy(*N, *Out, {TEXT("service"), TEXT("operation"), TEXT("owner")});
			if (bLeads || BuyerOf(S) == C.Issuer) Copy(S, *Out, {TEXT("result"), TEXT("reason")});
			if (Phase == TEXT("service") && EndsAt(S) > 0) Out->SetNumberField(TEXT("ends_at"), EndsAt(S));
			if (Phase == TEXT("settled")) Out->SetBoolField(TEXT("can_continue"), bLeads);
		}
		if (Phase == TEXT("suspended"))
		{
			const FString Reason = Str(S, TEXT("held_reason"));
			if (Reason == TEXT("away") || Reason == TEXT("speaker_lost")) Out->SetStringField(TEXT("reason"), Reason);
		}
		else if (Phase != TEXT("closed"))
		{
			if (const auto* Speakers = Obj(S, TEXT("speakers")))
			{
				// Which body speaks. A new generation is another actor, even under the same name.
				auto Bodies = MakeShared<FJsonObject>();
				for (const auto& Pair : Speakers->Values) Copy(*Pair.Value->AsObject(), Ensure(*Bodies, FString(*Pair.Key)), {TEXT("id"), TEXT("generation"), TEXT("lost")});
				Out->SetObjectField(TEXT("speakers"), Bodies);
			}
			if (const auto* Said = Obj(S, TEXT("said")))
			{
				auto Reply = MakeShared<FJsonObject>();
				Copy(*Said, *Reply, {TEXT("step"), TEXT("player"), TEXT("text"), TEXT("words"), TEXT("shows")});
				// The words of the dialogue in which it was chosen, which may be over already.
				const FString Text = Str(*Said, TEXT("text"));
				const auto* Texts = GraphPart(*C.Root, S, S, TEXT("texts"));
				const auto* Languages = Said->HasField(TEXT("dialogue")) ? WordsOf(*C.Root, Str(*Said, TEXT("dialogue")), Int(*Said, TEXT("version")), Text) : Texts ? Obj(*Texts, Text) : nullptr;
				if (const FString Shown = Localize(Languages, Culture, Obj(*Said, TEXT("words"))); !Shown.IsEmpty()) Reply->SetStringField(TEXT("localized"), Shown);
				Out->SetObjectField(TEXT("said"), Reply);
			}
			if (const auto* Roll = Obj(S, TEXT("roll"))) Out->SetObjectField(TEXT("roll"), Clone(*Roll));
		}
		ShowReceipts(S, C.Issuer, Str(*M, TEXT("membership")), *Out);
		C.Output = Out;
		return C.Error.IsEmpty();
	}

	/** View of one member of one talk. */
	static bool Show(FESGContext& C, const FJsonObject& A)
	{
		const FString Key = Str(A, TEXT("session"));
		const auto* S = FindTalk(*C.Root, Key);
		if (!S) return C.Fail(TEXT("missing_session"));
		if (Str(*S, TEXT("phase")) == TEXT("moving")) return C.Fail(TEXT("dialogue_busy"));
		const auto* Members = Obj(*S, TEXT("members"));
		const auto* M = Members ? Obj(*Members, C.Issuer) : nullptr;
		if (A.HasField(TEXT("membership")) && (!M || Str(*M, TEXT("membership")) != Str(A, TEXT("membership")))) return C.Fail(TEXT("not_member"));
		return View(C, Key, Str(A, TEXT("culture"), TEXT("en")));
	}

	static const FJsonObject* OpenTalks(const FESGContext& C)
	{
		const auto* State = Obj(*C.Root, TEXT("dialogue"));
		return State ? Obj(*State, TEXT("sessions")) : nullptr;
	}

	/** View of one player: the talks that the player is in, so that a returning client finds its seat. */
	static bool OwnTalks(FESGContext& C, const FJsonObject& A)
	{
		auto Out = MakeShared<FJsonObject>();
		if (const auto* Sessions = OpenTalks(C))
			for (const auto& Pair : Sessions->Values)
			{
				const auto& S = *Pair.Value->AsObject();
				const auto* Members = Obj(S, TEXT("members"));
				const auto* M = Members ? Obj(*Members, C.Issuer) : nullptr;
				if (!M || IsRevoked(S, C.Issuer) || Str(S, TEXT("phase")) == TEXT("closed")) continue;
				auto& Row = Ensure(*Out, FString(*Pair.Key));
				Copy(S, Row, {TEXT("dialogue"), TEXT("phase"), TEXT("step")});
				Copy(*M, Row, {TEXT("membership"), TEXT("role"), TEXT("roles")});
				Row.SetBoolField(TEXT("leads"), Str(S, TEXT("leader")) == C.Issuer);
				if (Bool(*M, TEXT("observer"))) Row.SetBoolField(TEXT("observer"), true);
				if (Bool(*M, TEXT("away")) || Str(S, TEXT("stepped_away")) == C.Issuer) Row.SetBoolField(TEXT("away"), true);
			}
		C.Output->SetObjectField(TEXT("talks"), Out);
		return true;
	}

	/** Every open talk with its position, for the host. */
	static bool ListTalks(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("dialogue_authority"));
		const FString Player = Str(A, TEXT("player")), Phase = Str(A, TEXT("phase")), After = Str(A, TEXT("after"));
		const int64 Limit = Int(A, TEXT("limit"), 64);
		auto Out = MakeShared<FJsonObject>();
		bool bMore = false;
		int64 Total = 0;
		if (const auto* Sessions = OpenTalks(C))
			for (const FString& Key : World::SortedKeys(*Sessions))
			{
				const auto& S = *Obj(*Sessions, Key);
				const auto* Members = Obj(S, TEXT("members"));
				if (Str(S, TEXT("phase")) == TEXT("closed") || (!Phase.IsEmpty() && Str(S, TEXT("phase")) != Phase) || (!Player.IsEmpty() && (!Members || !Members->HasField(Player)))) continue;
				++Total;
				if (!After.IsEmpty() && Key.Compare(After, ESearchCase::CaseSensitive) <= 0) continue;
				if (Out->Values.Num() >= Limit) { bMore = true; continue; }
				auto& Row = Ensure(*Out, Key);
				Copy(S, Row, {TEXT("dialogue"), TEXT("phase"), TEXT("held"), TEXT("held_reason"), TEXT("fault"), TEXT("retry"), TEXT("node"), TEXT("step"), TEXT("offer"), TEXT("leader"),
					TEXT("close_after"), TEXT("dispatch"), TEXT("operation"), TEXT("stepped_away"), TEXT("group"), TEXT("after_load")});
				if (const FString Slot = PausedBy(S); !Slot.IsEmpty()) Row.SetStringField(TEXT("paused"), Slot);
				Row.SetNumberField(TEXT("service_revision"), Int(S, TEXT("service_revision")));
				Row.SetNumberField(TEXT("graph_version"), Int(S, S.HasField(TEXT("dialogue")) ? TEXT("version") : TEXT("graph_version")));
				if (EndsAt(S) > 0) Row.SetNumberField(TEXT("ends_at"), EndsAt(S));
				auto& Seats = Ensure(Row, TEXT("members"));
				if (Members) for (const auto& Pair : Members->Values) Copy(*Pair.Value->AsObject(), Ensure(Seats, FString(*Pair.Key)), {TEXT("membership"), TEXT("role"), TEXT("roles"), TEXT("observer"), TEXT("away"), TEXT("vote")});
			}
		C.Output->SetNumberField(TEXT("count"), Total);
		C.Output->SetObjectField(TEXT("talks"), Out);
		C.Output->SetBoolField(TEXT("more"), bMore);
		return true;
	}

	/** Why a member may or may not press a button, for the author and the host. */
	static bool ExplainOffer(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("dialogue_authority"));
		const auto* S = FindTalk(*C.Root, Str(A, TEXT("session")));
		const FString Player = Str(A, TEXT("player"), C.Issuer);
		const auto* Members = S ? Obj(*S, TEXT("members")) : nullptr;
		const auto* M = Members ? Obj(*Members, Player) : nullptr;
		if (!S) return C.Fail(TEXT("missing_session"));
		if (!M) return C.Fail(TEXT("not_member"));
		const FString Phase = Str(*S, TEXT("phase"));
		const auto* Nodes = GraphPart(*C.Root, *S, *S, TEXT("nodes"));
		const auto* N = Nodes ? Obj(*Nodes, Str(*S, TEXT("node"))) : nullptr;
		auto Options = MakeShared<FJsonObject>();
		FString Reason;
		if (Phase != TEXT("waiting")) Reason = Phase;
		else if (IsExpired(C, *S)) Reason = TEXT("expired");
		else if (!PausedBy(*S).IsEmpty()) Reason = TEXT("speaker_lost");
		else if (IsRevoked(*S, Player)) Reason = TEXT("revoked");
		else if (Bool(*M, TEXT("observer"))) Reason = TEXT("observer");
		else if (Bool(*M, TEXT("away"))) Reason = TEXT("away");
		else if (Int(*M, TEXT("joined_at")) >= Int(*S, TEXT("step"))) Reason = TEXT("just_joined");
		else if (N && !CanDecide(*S, *N, Player, *M)) Reason = TEXT("not_leader");
		if (Phase == TEXT("waiting") && N)
		{
			// Ask as if this member had the word, so the conditions show even for somebody who may not answer now.
			auto Trial = Clone(*S);
			Trial->SetStringField(TEXT("leader"), Player);
			auto& Seat = Ensure(Ensure(*Trial, TEXT("members")), Player);
			Seat.SetNumberField(TEXT("joined_at"), 0);
			for (const TCHAR* Field : {TEXT("observer"), TEXT("away")}) Seat.RemoveField(Field);
			TMap<FString, FString> Reasons;
			ReadOffer(C, *Trial, *Nodes, *N, ReadTerms(C, *S, *Nodes, *N), Player, Seat, &Reasons);
			for (const auto& Edge : Arr(*N, TEXT("options")))
			{
				auto& Row = Ensure(*Options, Edge->AsString());
				const FString Cause = Reasons.FindRef(Edge->AsString());
				Row.SetBoolField(TEXT("open"), Cause.IsEmpty());
				if (!Cause.IsEmpty()) Row.SetStringField(TEXT("reason"), Cause);
			}
		}
		C.Output->SetBoolField(TEXT("value"), Reason.IsEmpty());
		if (!Reason.IsEmpty()) C.Output->SetStringField(TEXT("reason"), Reason);
		C.Output->SetObjectField(TEXT("options"), Options);
		return true;
	}
}

void RegisterESGDialogueViews()
{
	using namespace ESG::Dialogue;
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_view"), &Show, TEXT("view session:id membership:id? culture:id? > session:id phase:id membership:id? dialogue:id? step:int? offer:int? service_revision:int? graph_version:int? outcome:id? leads:bool? observer:bool? text:text? speaker:id? words:object? shows:object? localized:text? ends_at:int? decides:id? needs_refresh:bool? vote:id? options:array? can_continue:bool? paused:id? waits_for:id? button:id? key:id? amount:int? affordable:bool? service:id? operation:id? owner:id? result:id? reason:id? speakers:object? said:object? roll:object? receipts:object? receipt:id?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_votes"), &ShowVotes, TEXT("view session:id > session:id step:int decides:id voters:int answered:int vote:id? tally:object? ends_at:int"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_talks"), &OwnTalks, TEXT("view > talks:object"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_list"), &ListTalks, TEXT("host ask player:id? phase:id? after:id? limit:count? > count:int talks:object more:bool"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_why"), &ExplainOffer, TEXT("host ask session:id player:id? > value:bool reason:id? options:object"));
}
