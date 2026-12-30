// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGDialogueFlow.h"
#include "ESGOpening.h"
#include "ESGPlan.h"
#include "ESGValidation.h"
#include "ESGWorld.h"

void RegisterESGDialogueSpeech();
void RegisterESGDialogueCatalog();
void RegisterESGDialogueRestore();
void RegisterESGDialogueRename();
void RegisterESGDialoguePortable();
void RegisterESGDialogueViews();

namespace ESG::Dialogue
{
	static FString CultureOf(const FJsonObject& A) { return Str(A, TEXT("culture"), TEXT("en")); }

	static int64 OfferOf(const FJsonObject& S, const FJsonObject& M) { return Int(M, TEXT("offer"), Int(S, TEXT("offer"))); }

	static const FJsonObject* MemberOf(const FJsonObject& S, const FString& Player)
	{
		const auto* Members = Obj(S, TEXT("members"));
		return Members ? Obj(*Members, Player) : nullptr;
	}

	FString SpeaksIn(const FESGContext& C, const FString& Player, const FString& Except)
	{
		const auto* State = Obj(*C.Root, TEXT("dialogue"));
		const auto* Sessions = State ? Obj(*State, TEXT("sessions")) : nullptr;
		if (!Sessions) return {};
		for (const auto& Pair : Sessions->Values)
		{
			const auto& S = *Pair.Value->AsObject();
			const FString Phase = Str(S, TEXT("phase"));
			if (FString(*Pair.Key) == Except || Phase == TEXT("closed") || Phase == TEXT("suspended")) continue;
			const auto* M = MemberOf(S, Player);
			if (M && !Bool(*M, TEXT("observer")) && !IsRevoked(S, Player)) return FString(*Pair.Key);
		}
		return {};
	}

	/** What the asker sees after the move. A move can also take the asker out of the talk. */
	static bool Answer(const FTalk& T, const FJsonObject& A)
	{
		auto& C = T.C;
		const auto* S = FindTalk(*C.Root, T.Key);
		if (S && MemberOf(*S, C.Issuer)) return View(C, T.Key, CultureOf(A));
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetStringField(TEXT("session"), T.Key);
		C.Output->SetStringField(TEXT("phase"), TEXT("left"));
		return true;
	}

	static bool Admit(FTalk& T, const FString& Player, const FJsonObject& Data, bool bReplace)
	{
		auto& C = T.C;
		const bool bListens = Bool(Data, TEXT("observer"));
		if (!Id(Player) || !OptionalIds(Data, {TEXT("role"), TEXT("membership")}) || !IdList(Data, TEXT("roles")) || !OptionalFields(Data, EJson::Boolean, {TEXT("observer")}))
			return C.Fail(TEXT("invalid_membership"));
		if (!bListens)
			if (const FString Other = SpeaksIn(C, Player, T.Key); !Other.IsEmpty())
			{
				// Leave the other talk as its own policy says. It may refuse, for example during a sale.
				FTalk Earlier(C, Other);
				FString Refusal;
				// Nobody walks out of a talk whose own step opens this one.
				if (Str(Earlier.Row(), TEXT("phase")) == TEXT("moving") || !bReplace || !C.Attempt([&] { return Play(Earlier, [&] { return Depart(Earlier, Player, TEXT("replaced")); }); }, Refusal)) return C.Fail(TEXT("already_speaking"));
			}
		auto& S = T.Row();
		auto& Members = Ensure(S, TEXT("members"));
		auto& Used = Ensure(S, TEXT("admissions"));
		const int64 Order = Int(S, TEXT("joins"), Used.Values.Num()) + 1;
		FString Key = Str(Data, TEXT("membership"));
		if (Key.IsEmpty())
			for (int64 Number = Order; Key.IsEmpty() || Used.HasField(Key); ++Number) Key = FString::Printf(TEXT("m%lld"), Number);
		if (Members.HasField(Player) || Used.HasField(Key) || Members.Values.Num() >= MaxMembers) return C.Fail(TEXT("invalid_membership"));
		Used.SetNumberField(Key, Order);
		S.SetNumberField(TEXT("joins"), Order);
		while (Used.Values.Num() > 256)
		{
			// Names of members who left long ago. A present one always keeps its own.
			FString Oldest;
			int64 First = MAX_int64;
			for (const auto& Pair : Used.Values)
				if (const int64 At = Int(Used, FString(*Pair.Key)); At < First)
				{
					bool bHeld = false;
					for (const auto& M : Members.Values) bHeld |= Str(*M.Value->AsObject(), TEXT("membership")) == FString(*Pair.Key);
					if (bHeld) continue;
					Oldest = Pair.Key;
					First = At;
				}
			Used.RemoveField(Oldest);
		}
		auto& M = Ensure(Members, Player);
		M.SetStringField(TEXT("membership"), Key);
		M.SetNumberField(TEXT("joined"), Order);
		M.SetNumberField(TEXT("joined_at"), Str(S, TEXT("arrivals")) == TEXT("now") ? 0 : Int(S, TEXT("step")));
		M.SetBoolField(TEXT("observer"), bListens);
		M.SetNumberField(TEXT("offer"), Int(S, TEXT("offer")));
		for (const TCHAR* Field : {TEXT("role"), TEXT("roles")}) if (const auto V = Data.TryGetField(Field)) M.SetField(Field, V);
		Announce(T, TEXT("dialogue_started"), Player, Key);
		return true;
	}

	static bool ValidPolicies(const FJsonObject& A)
	{
		const auto* Leaving = Obj(A, TEXT("leaving"));
		if (A.HasField(TEXT("leaving")) && !Leaving) return false;
		if (Leaving)
			for (const auto& Pair : Leaving->Values)
			{
				const FString Policy = Str(*Leaving, FString(*Pair.Key));
				if (!Id(FString(*Pair.Key)) || (Policy != TEXT("transfer") && Policy != TEXT("suspend") && Policy != TEXT("end") && Policy != TEXT("refuse") && Policy != TEXT("wait"))) return false;
			}
		if (const auto* Speakers = Obj(A, TEXT("speakers")))
			for (const auto& Pair : Speakers->Values)
			{
				const auto* Bound = World::AsRow(Pair.Value);
				const FString Loss = Bound ? Str(*Bound, TEXT("on_loss"), TEXT("end")) : FString();
				if (!Id(FString(*Pair.Key)) || !Bound || !OptionalIds(*Bound, {TEXT("id"), TEXT("on_loss")}) || !OptionalIntegers(*Bound, {TEXT("generation")}, 0) || !OptionalFields(*Bound, EJson::Boolean, {TEXT("main")}) ||
					(Loss != TEXT("end") && Loss != TEXT("suspend") && Loss != TEXT("wait") && Loss != TEXT("continue"))) return false;
			}
		else if (A.HasField(TEXT("speakers"))) return false;
		for (const TCHAR* Field : {TEXT("start_by"), TEXT("join_by")})
			if (const FString Who = Str(A, Field, TEXT("host")); Who != TEXT("host") && Who != TEXT("players") && Who != TEXT("listeners")) return false;
		const FString Load = Str(A, TEXT("after_load"), TEXT("continue")), Arrivals = Str(A, TEXT("arrivals"), TEXT("next"));
		return OptionalIds(A, {TEXT("after_load"), TEXT("arrivals"), TEXT("group"), TEXT("start_by"), TEXT("join_by")}) &&
			(Load == TEXT("continue") || Load == TEXT("end")) && (Arrivals == TEXT("next") || Arrivals == TEXT("now"));
	}
	bool ValidSettings(const FJsonObject& A) { return ValidPolicies(A); }

	/** Roles decide who pays and who may answer. A player's own request takes only those that the author leaves open. */
	static bool MayTakeRoles(FESGContext& C, const FJsonObject& A, const FJsonObject* Published)
	{
		TArray<FString> Wanted;
		if (A.HasField(TEXT("role"))) Wanted.Add(Str(A, TEXT("role")));
		for (const auto& V : Arr(A, TEXT("roles"))) Wanted.Add(V ? V->AsString() : FString());
		static const FValues None;
		const auto& Open = Published ? Arr(*Published, TEXT("open_roles")) : None;
		for (const FString& Role : Wanted)
			if (!Open.ContainsByPredicate([&](const FValue& V) { return V->AsString() == Role; }))
			{
				C.Where = TEXT("role");
				return C.Fail(TEXT("dialogue_authority"));
			}
		return true;
	}

	/** What a player may say about a talk that the player opens: which one, at which of its entries, with what values and
	 * in front of whom, where the author leaves that open. The other members, the version, the policies and the dice
	 * belong to the host and the author. */
	static bool MayStart(FESGContext& C, const FJsonObject& A, const FJsonObject* Published)
	{
		if (!Published) return C.Fail(TEXT("invalid_dialogue"));
		if (Str(*Published, TEXT("start_by")) != TEXT("players")) return C.Fail(TEXT("dialogue_authority"));
		for (const TCHAR* Field : {TEXT("members"), TEXT("leaving"), TEXT("seed"), TEXT("after_load"), TEXT("arrivals"), TEXT("join_by"), TEXT("provider"), TEXT("provider_version"), TEXT("graph_version"), TEXT("version")})
			if (A.HasField(Field))
			{
				C.Where = Field;
				return C.Fail(TEXT("dialogue_authority"));
			}
		const auto* Slots = Obj(*Published, TEXT("speakers"));
		if (const auto* Speakers = Obj(A, TEXT("speakers")))
			for (const auto& Pair : Speakers->Values)
				if (const auto* Bound = World::AsRow(Pair.Value))
				{
					// Limits are kept for a character. Whoever could put another name there would begin all of them anew.
					const auto* Slot = Slots ? Obj(*Slots, FString(*Pair.Key)) : nullptr;
					for (const auto& Part : Bound->Values)
						if (!Slot || (Part.Key != TEXT("generation") && (Part.Key != TEXT("id") || Slot->HasField(TEXT("id")))))
						{
							C.Where = TEXT("speakers.") + FString(*Pair.Key);
							return C.Fail(TEXT("dialogue_authority"));
						}
				}
		if (A.HasField(TEXT("group")))
		{
			// The memory of a group belongs to its members.
			const auto* Rules = Obj(*C.Root, TEXT("rules"));
			const auto* Groups = Rules ? Obj(*Rules, TEXT("groups")) : nullptr;
			const auto* Group = Groups ? Obj(*Groups, Str(A, TEXT("group"))) : nullptr;
			if (!Group || !Group->HasField(C.Issuer))
			{
				C.Where = TEXT("group");
				return C.Fail(TEXT("dialogue_authority"));
			}
		}
		return MayTakeRoles(C, A, Published);
	}

	static bool Start(FESGContext& C, const FJsonObject& A)
	{
		const FString Session = Str(A, TEXT("session")), Name = Str(A, TEXT("dialogue"));
		const auto* Published = Name.IsEmpty() ? nullptr : Definition(*C.Root, Name, Int(A, TEXT("version")));
		if (A.HasField(TEXT("dialogue")) && !Published) return C.Fail(TEXT("missing_dialogue"));
		if (C.bResolvedIntent && !MayStart(C, A, Published)) return false;
		if (!Id(Session) || FindTalk(*C.Root, Session) || Bool(A, TEXT("observer")) || !ValidPolicies(A) ||
			!OptionalIds(A, {TEXT("provider"), TEXT("entry")}) || !OptionalFields(A, EJson::Boolean, {TEXT("generated"), TEXT("replace")}) ||
			(A.HasField(TEXT("generator_inputs")) && !Bool(A, TEXT("generated"))) || (Published && (A.HasField(TEXT("nodes")) || A.HasField(TEXT("texts")) || Bool(A, TEXT("generated")))) ||
			A.HasField(TEXT("provider")) != A.HasField(TEXT("provider_version")) || !OptionalIntegers(A, {TEXT("seed")}) ||
			!OptionalIntegers(A, {TEXT("provider_version"), TEXT("graph_version"), TEXT("version")}, 1, MAX_int32) ||
			!OptionalFields(A, EJson::Object, {TEXT("texts"), TEXT("args")}) || !OptionalFields(A, EJson::Array, {TEXT("members")})) return C.Fail(TEXT("invalid_dialogue"));
		TSharedPtr<FJsonObject> Generated;
		FString Contract;
		if (Bool(A, TEXT("generated")) && !Generate(C, A, Generated, Contract)) return false;
		const FJsonObject& D = Published ? *Published : Generated ? *Generated : A;
		const FString Wanted = Str(A, TEXT("entry"), Published ? FString() : Str(D, TEXT("entry")));
		TSharedPtr<FJsonObject> Compiled;
		if (!Published)
		{
			if (!Accept(C, D, Wanted))
			{
				// The generator is fine. An action that its graph needs is not installed.
				if (Generated && C.Error.StartsWith(TEXT("missing_handler_"))) C.Error = TEXT("missing_provider");
				return false;
			}
			Compiled = Clone(*Obj(D, TEXT("nodes")));
			PrepareGraph(*Compiled);
		}
		// Better no talk than one that is held in its middle, because the dialogue that it calls is another one by now.
		for (const auto& Pair : (Compiled ? Compiled.Get() : Obj(D, TEXT("nodes")))->Values)
			if (FString Field; const TCHAR* Problem = CallProblem(C, *Pair.Value->AsObject(), Field))
			{
				C.Where = TEXT("nodes.") + FString(*Pair.Key) + TEXT(".") + Field;
				return C.Fail(Problem);
			}
		FTalk T(C, Session);
		{
			auto& S = T.Row();
			S.SetStringField(TEXT("session"), Session);
			S.SetStringField(TEXT("phase"), TEXT("moving"));
			for (const TCHAR* Field : {TEXT("after_load"), TEXT("arrivals"), TEXT("group"), TEXT("join_by")})
				if (const auto V = A.HasField(Field) ? A.TryGetField(Field) : D.TryGetField(Field)) S.SetField(Field, V);
			if (!S.HasField(TEXT("after_load"))) S.SetStringField(TEXT("after_load"), TEXT("continue"));
			// The definition names the policies and the cast. The start binds real people and may change a policy.
			for (const TCHAR* Field : {TEXT("leaving"), TEXT("speakers")})
				for (const auto* From : {&D, &A})
					if (const auto* Rows = Obj(*From, Field))
						for (const auto& Pair : Rows->Values)
							if (const auto* Bound = World::AsRow(Pair.Value))
							{
								auto& Slot = Ensure(Ensure(S, Field), FString(*Pair.Key));
								for (const auto& Part : Bound->Values) Slot.SetField(Part.Key, Part.Value);
							}
							else Ensure(S, Field).SetField(Pair.Key, Pair.Value);
			if (Published)
			{
				S.SetStringField(TEXT("dialogue"), Name);
				S.SetStringField(TEXT("first"), Name);
				S.SetNumberField(TEXT("version"), Int(D, TEXT("version")));
			}
			else
			{
				S.SetNumberField(TEXT("graph_version"), Int(D, TEXT("graph_version"), 1));
				S.SetObjectField(TEXT("nodes"), Compiled);
				if (const auto* Texts = Obj(D, TEXT("texts"))) S.SetObjectField(TEXT("texts"), Clone(*Texts));
			}
			if (Generated)
			{
				S.SetStringField(TEXT("generator_contract"), Contract);
				if (!BindProviders(S, *Compiled)) return C.Fail(TEXT("missing_provider"));
			}
			if (A.HasField(TEXT("provider")))
			{
				S.SetStringField(TEXT("provider"), Str(A, TEXT("provider")));
				S.SetNumberField(TEXT("provider_version"), Int(A, TEXT("provider_version")));
			}
			S.SetNumberField(TEXT("step"), 0);
			S.SetNumberField(TEXT("offer"), 0);
			S.SetStringField(TEXT("leader"), C.Issuer);
			S.SetNumberField(TEXT("seed"), FreshMark(C, A));
			S.SetBoolField(TEXT("seeded"), A.HasField(TEXT("seed")));
			S.SetStringField(TEXT("opened"), Opening::Session(C));
			S.SetStringField(TEXT("host"), Opening::Host(C));
		}
		// Everybody has a seat before the entry is chosen, because an entry may ask for a role.
		if (!Admit(T, C.Issuer, A, Bool(A, TEXT("replace")))) return false;
		for (const auto& V : Arr(A, TEXT("members")))
		{
			if (!World::AsRow(V)) return C.Fail(TEXT("invalid_member"));
			if (!Admit(T, Str(*V->AsObject(), TEXT("player")), *V->AsObject(), Bool(A, TEXT("replace")))) return false;
		}
		FString Entry;
		if (!PickEntry(T, T.Nodes(), Wanted, C.bResolvedIntent ? EEntry::Player : EEntry::Host, Entry)) return false;
		T.Row().SetStringField(TEXT("entry"), Entry);
		if (!BindArguments(T, *Obj(T.Nodes(), Entry), Obj(A, TEXT("args")))) return false;
		// A surprise on the way to the first line holds the talk like a later one. dialogue_restore begins it again.
		return Play(T, [&] { return Turn(T, Entry, C.Issuer); }) && View(C, Session, CultureOf(A));
	}

	// Offer: the exact offer on the screen of the asker. Place: the seat and the position of the talk. Seat: the seat
	// alone. Host: the position, as a host knows it. An answer is fenced most, a departure least.
	enum class EFence : uint8 { Offer, Place, Seat, Host };

	static bool Admitted(FTalk& T, const FJsonObject& A, EFence Fence)
	{
		auto& C = T.C;
		const auto* S = FindTalk(*C.Root, T.Key);
		if (!S) return C.Fail(TEXT("missing_session"));
		const FString Phase = Str(*S, TEXT("phase"));
		if (Phase == TEXT("moving")) return C.Fail(TEXT("dialogue_busy"));
		if (C.bResolvedIntent && (Fence == EFence::Host || Fence == EFence::Place)) return C.Fail(TEXT("dialogue_authority"));
		if (C.bResolvedIntent && Fence == EFence::Offer && !A.HasTypedField<EJson::Number>(TEXT("service_revision"))) return C.Fail(TEXT("stale_offer"));
		if (Fence != EFence::Host && IsRevoked(*S, C.Issuer)) return C.Fail(TEXT("not_member"));
		if (Phase == TEXT("closed")) return C.Fail(TEXT("session_closed"));
		if (Fence != EFence::Seat && (Phase == TEXT("suspended") || S->HasField(TEXT("close_after")) || !ProviderAvailable(*S))) return C.Fail(TEXT("dialogue_suspended"));
		if (Fence != EFence::Host)
		{
			const auto* M = MemberOf(*S, C.Issuer);
			if (!M || Str(*M, TEXT("membership")) != Str(A, TEXT("membership"))) return C.Fail(TEXT("stale_offer"));
			if (Fence == EFence::Seat) return true;
			if (Fence == EFence::Offer && Int(A, TEXT("offer"), -1) != OfferOf(*S, *M)) return C.Fail(TEXT("stale_offer"));
		}
		return (Int(A, TEXT("step"), -1) == Int(*S, TEXT("step")) && Int(A, TEXT("service_revision")) == Int(*S, TEXT("service_revision"))) || C.Fail(TEXT("stale_offer"));
	}

	static bool IsLine(const FString& Phase) { return Phase == TEXT("waiting") || Phase == TEXT("confirming"); }

	static bool Choose(FESGContext& C, const FJsonObject& A)
	{
		FTalk T(C, Str(A, TEXT("session")));
		if (!Admitted(T, A, EFence::Offer)) return false;
		const FString Edge = Str(A, TEXT("edge")), Phase = Str(T.Row(), TEXT("phase"));
		return Play(T, [&]
		{
			bool bTaken = false;
			if (IsLine(Phase) && !TakeInterrupt(T, bTaken)) return false;
			if (bTaken) return true;
			if (Phase == TEXT("confirming")) return C.Fail(TEXT("confirmation_unavailable"));
			if (Phase != TEXT("waiting")) return C.Fail(TEXT("dialogue_busy"));
			if (!PausedBy(T.Row()).IsEmpty()) return C.Fail(TEXT("speaker_lost"));
			if (IsExpired(C, T.Row()) || !CanDecide(T.Row(), *T.Node(), C.Issuer, *MemberOf(T.Row(), C.Issuer)) || !Id(Edge)) return C.Fail(TEXT("choice_unavailable"));
			const int64 Seen = OfferOf(T.Row(), *MemberOf(T.Row(), C.Issuer));
			// The own offer has to be true now. What changed for others is no reason to refuse this answer.
			const bool bStands = OfferStands(T, C.Issuer);
			if (!bStands && !Publish(T, false)) return false;
			if (OfferOf(T.Row(), *MemberOf(T.Row(), C.Issuer)) != Seen) return C.Fail(TEXT("stale_offer"));
			if (!Arr(*MemberOf(T.Row(), C.Issuer), TEXT("edges")).ContainsByPredicate([&](const FValue& V) { return V->AsString() == Edge; })) return C.Fail(TEXT("choice_unavailable"));
			Ensure(Ensure(T.Row(), TEXT("members")), C.Issuer).SetStringField(TEXT("vote"), Edge);
			if (Str(*T.Node(), TEXT("decides")) != TEXT("vote")) return Settle(T, C.Issuer);
			// Only the last ballot decides, and only then everybody else's offer has to be exact as well. A menu of
			// somebody that empties meanwhile is found by the alarm.
			if (bStands && SomebodyThinks(T)) return true;
			return (!bStands || Publish(T, false)) && Settle(T, C.Issuer);
		}) && Answer(T, A);
	}

	static bool Confirm(FESGContext& C, const FJsonObject& A)
	{
		FTalk T(C, Str(A, TEXT("session")));
		if (!Admitted(T, A, EFence::Offer)) return false;
		const FString Phase = Str(T.Row(), TEXT("phase"));
		return Play(T, [&]
		{
			bool bTaken = false;
			if (IsLine(Phase) && !TakeInterrupt(T, bTaken)) return false;
			if (bTaken) return true;
			const FString Edge = Str(T.Row(), TEXT("proposal"));
			const auto* Option = Phase == TEXT("confirming") ? Obj(T.Nodes(), Edge) : nullptr;
			const auto* Price = Option ? Obj(*Option, TEXT("price")) : nullptr;
			if (!Price || C.Issuer != Resolve(T.Row(), Str(*Price, TEXT("payer"))) || !A.HasTypedField<EJson::Boolean>(TEXT("accept"))) return C.Fail(TEXT("confirmation_unavailable"));
			if (!PausedBy(T.Row()).IsEmpty()) return C.Fail(TEXT("speaker_lost"));
			// Time decides before a consent does.
			if (IsExpired(C, T.Row())) return C.Fail(TEXT("choice_unavailable"));
			// Price, payer and the option itself have to be what the group agreed to.
			const auto Terms = ReadTerms(C, T.Row(), T.Nodes(), *T.Node());
			const auto* Term = Obj(*Terms.Prices, Edge);
			if (!ProposalStands(C, T.Row(), T.Nodes(), *T.Node(), Terms)) return C.Fail(TEXT("stale_offer"));
			if (!Bool(A, TEXT("accept"))) return Option->HasField(TEXT("declined")) ? Turn(T, Str(*Option, TEXT("declined")), C.Issuer) : BackToMenu(T);
			if (const int64 Amount = Int(*Term, TEXT("amount")))
			{
				FJsonObject Debit;
				Debit.SetStringField(TEXT("key"), FactOf(*Term));
				Debit.SetNumberField(TEXT("amount"), -Amount);
				if (!C.Run(TEXT("rule_change"), Debit)) return false;
			}
			return Take(T, Edge, C.Issuer);
		}) && Answer(T, A);
	}

	static bool Continue(FESGContext& C, const FJsonObject& A)
	{
		FTalk T(C, Str(A, TEXT("session")));
		if (!Admitted(T, A, EFence::Offer)) return false;
		const FString Phase = Str(T.Row(), TEXT("phase"));
		return Play(T, [&]
		{
			bool bTaken = false;
			if (IsLine(Phase) && !TakeInterrupt(T, bTaken)) return false;
			if (bTaken) return true;
			if (Phase == TEXT("confirming")) return C.Fail(TEXT("confirmation_unavailable"));
			const auto* N = T.Node();
			if (!N) return T.Break(TEXT("missing_node"));
			if (Phase == TEXT("settled") && Str(T.Row(), TEXT("leader")) == C.Issuer) return ReadResult(T);
			if (Phase != TEXT("waiting")) return C.Fail(TEXT("dialogue_busy"));
			if (!PausedBy(T.Row()).IsEmpty()) return C.Fail(TEXT("speaker_lost"));
			const auto& M = *MemberOf(T.Row(), C.Issuer);
			if (IsExpired(C, T.Row()) || Bool(M, TEXT("observer")) || Int(M, TEXT("joined_at")) >= Int(T.Row(), TEXT("step"))) return C.Fail(TEXT("choice_unavailable"));
			if (!CanDecide(T.Row(), *N, C.Issuer, M) || !Arr(*N, TEXT("options")).IsEmpty()) return C.Fail(TEXT("cannot_continue"));
			// Going on is an answer too, where the author says which words matter.
			if (N->HasField(TEXT("terms")) && !OfferStands(T, C.Issuer)) return C.Fail(TEXT("stale_offer"));
			Ensure(Ensure(T.Row(), TEXT("members")), C.Issuer).SetStringField(TEXT("vote"), TEXT("continue"));
			return Settle(T, C.Issuer);
		}) && Answer(T, A);
	}

	/** What a departure means now: the step of a service first, then the talk, then the usual. */
	static FString LeavingPolicy(const FTalk& T, const FString& Cause, bool bService)
	{
		const auto& S = T.Row();
		const auto* N = bService ? T.Node() : nullptr;
		// Whoever begins another talk walks out of this one.
		const FString Usual = Cause == TEXT("replaced") ? TEXT("left") : Cause;
		for (const FString& Named : {Cause, Usual})
			for (const auto* Row : {N, &S})
				if (const auto* Leaving = Row ? Obj(*Row, TEXT("leaving")) : nullptr)
					if (Leaving->HasField(Named)) return Str(*Leaving, Named);
		return bService && Cause != TEXT("revoked") ? TEXT("refuse") : TEXT("transfer");
	}

	/** Go on for those who are here. That the way of the group is refused now, or that its graph has a mistake, is no
	 * reason to keep somebody from leaving or from coming back. What is still to do is found by the alarm. */
	static bool GoOn(FTalk& T)
	{
		FString Refusal;
		if (T.C.Attempt([&] { return Look(T); }, Refusal) || !T.bBroken) return true;
		T.bBroken = false;
		Suspend(T, Refusal, true);
		return true;
	}

	/** Rest until this player joins again. */
	static bool RestFor(FTalk& T, const FString& Player)
	{
		T.Row().SetStringField(TEXT("stepped_away"), Player);
		Suspend(T, TEXT("away"));
		return true;
	}

	bool Depart(FTalk& T, const FString& Player, const FString& Cause)
	{
		auto& C = T.C;
		const FString Phase = Str(T.Row(), TEXT("phase")), Held = Phase == TEXT("suspended") ? Str(T.Row(), TEXT("held")) : Phase;
		const bool bLeads = Str(T.Row(), TEXT("leader")) == Player, bPays = Held == TEXT("reconciling"), bService = Held == TEXT("service") || bPays;
		FString Policy = LeavingPolicy(T, Cause, bService);
		// Whoever may not come back is not waited for, and no author decides whether the host may take an access away.
		if (Cause == TEXT("revoked") && Policy != TEXT("end")) Policy = TEXT("transfer");
		if (Policy == TEXT("wait"))
		{
			// The seat stays free for this player, for example until a lost connection is back. So does the ballot.
			Ensure(Ensure(T.Row(), TEXT("members")), Player).SetBoolField(TEXT("away"), true);
			return GoOn(T);
		}
		// Nobody may walk away from a payment whose result is not known yet.
		if (bPays && (bLeads || BuyerOf(T.Row()) == Player)) return C.Fail(TEXT("service_busy"));
		if (bLeads && Policy == TEXT("refuse")) return C.Fail(bService ? TEXT("service_busy") : TEXT("leave_refused"));
		if (bLeads && Policy == TEXT("suspend") && Phase != TEXT("suspended")) return RestFor(T, Player);
		// A talk that rests with something to hand over keeps it for the player, however often the player leaves.
		if (bLeads && Phase == TEXT("suspended") && Held == TEXT("settled") && Cause != TEXT("revoked") && Heir(T.Row()).IsEmpty()) return true;
		if (bLeads && Phase == TEXT("settled"))
		{
			// Whoever leaves at the receipt has read it. What follows from the deal comes first, so nothing is lost.
			FString Refusal;
			if (C.Attempt([&]
			{
				return ReadResult(T) && (Str(T.Row(), TEXT("phase")) == TEXT("closed") || Depart(T, Player, Cause));
			}, Refusal)) return true;
			const bool bFault = T.bBroken;
			T.bBroken = false;
			// It cannot be handed over now. Another member can try again. Without one the talk waits for the player, or for
			// the host if the player may not come back.
			if (bFault || (Heir(T.Row()).IsEmpty() && Cause == TEXT("revoked")))
			{
				Suspend(T, Refusal, bFault);
				return true;
			}
			if (Heir(T.Row()).IsEmpty()) return RestFor(T, Player);
		}
		if (bLeads && Policy == TEXT("end")) return Close(T, Cause);
		const bool bWaitedFor = Phase == TEXT("suspended") && Str(T.Row(), TEXT("stepped_away")) == Player;
		if (!Remove(T, Player, Cause)) return false;
		if (Str(T.Row(), TEXT("phase")) == TEXT("closed")) return true;
		// The one for whom the talk rests does not come back.
		if (bWaitedFor && !Awake(T, true)) return false;
		return GoOn(T);
	}

	static bool Leave(FESGContext& C, const FJsonObject& A)
	{
		FTalk T(C, Str(A, TEXT("session")));
		const FString Cause = Str(A, TEXT("cause"), TEXT("left"));
		if (!Admitted(T, A, EFence::Seat)) return false;
		if (!Id(Cause) || Cause == TEXT("revoked") || Cause == TEXT("replaced")) return C.Fail(TEXT("invalid_cause"));
		// A lost connection or a distance is something that the host sees. A player only walks away.
		if (C.bResolvedIntent && Cause != TEXT("left")) return C.Fail(TEXT("dialogue_authority"));
		if (!Play(T, [&] { return Depart(T, C.Issuer, Cause); })) return false;
		C.Output = MakeShared<FJsonObject>();
		return true;
	}

	static bool Transfer(FESGContext& C, const FJsonObject& A)
	{
		FTalk T(C, Str(A, TEXT("session")));
		if (!Admitted(T, A, EFence::Place)) return false;
		const FString To = Str(A, TEXT("to")), Phase = Str(T.Row(), TEXT("phase"));
		const auto* Next = MemberOf(T.Row(), To);
		if (Str(T.Row(), TEXT("leader")) != C.Issuer || To == C.Issuer || !Next || Bool(*Next, TEXT("observer")) || Bool(*Next, TEXT("away")) || IsRevoked(T.Row(), To) ||
			(!IsLine(Phase) && Phase != TEXT("service"))) return C.Fail(TEXT("transfer_denied"));
		return Play(T, [&]
		{
			SetLeader(T, To);
			bool bTaken = false;
			if (IsLine(Phase) && !TakeInterrupt(T, bTaken)) return false;
			return bTaken || (Renew(T) && Look(T));
		}) && Answer(T, A);
	}

	static bool Join(FESGContext& C, const FJsonObject& A)
	{
		FTalk T(C, Str(A, TEXT("session")));
		const auto* Found = FindTalk(*C.Root, T.Key);
		if (!Found) return C.Fail(TEXT("missing_session"));
		const FString Phase = Str(*Found, TEXT("phase"));
		if (Phase == TEXT("moving")) return C.Fail(TEXT("dialogue_busy"));
		const auto* Present = MemberOf(*Found, C.Issuer);
		const bool bReturns = Present && Str(*Present, TEXT("membership")) == Str(A, TEXT("membership"));
		const FString By = Str(*Found, TEXT("join_by"), TEXT("host"));
		if (C.bResolvedIntent && !bReturns)
		{
			if (By == TEXT("host")) return C.Fail(TEXT("dialogue_authority"));
			if (!MayTakeRoles(C, A, Found->HasField(TEXT("first")) ? Definition(*C.Root, Str(*Found, TEXT("first"))) : nullptr)) return false;
		}
		if (IsRevoked(*Found, C.Issuer)) return C.Fail(TEXT("not_member"));
		if (Phase == TEXT("closed")) return C.Fail(TEXT("session_closed"));
		if (bReturns)
		{
			const bool bAway = Bool(*Present, TEXT("away")), bResumes = Phase == TEXT("suspended") && Str(*Found, TEXT("stepped_away")) == C.Issuer;
			if (!bAway && !bResumes) return View(C, T.Key, CultureOf(A));
			if (const FString Other = SpeaksIn(C, C.Issuer, T.Key); !Other.IsEmpty()) return C.Fail(TEXT("already_speaking"));
			return Play(T, [&]
			{
				Ensure(Ensure(T.Row(), TEXT("members")), C.Issuer).RemoveField(TEXT("away"));
				return (!bResumes || Awake(T, false)) && GoOn(T);
			}) && Answer(T, A);
		}
		if (Phase == TEXT("suspended") || Found->HasField(TEXT("close_after")) || !ProviderAvailable(*Found)) return C.Fail(TEXT("dialogue_suspended"));
		auto Seat = Clone(A);
		if (C.bResolvedIntent && By == TEXT("listeners")) Seat->SetBoolField(TEXT("observer"), true);
		return Play(T, [&]
		{
			if (!Admit(T, C.Issuer, *Seat, Bool(A, TEXT("replace")))) return false;
			// A new arrival gets the present line without a new offer for the others. While a payer is asked, the
			// terms on the table must stay as they are.
			return Str(T.Row(), TEXT("phase")) != TEXT("waiting") || Publish(T, false);
		}) && Answer(T, A);
	}

	/** Answer what the asker sees now, by the number of the button. The host needs no copy of the offer: a decision
	 * that names its view was compared with that view inside this same transaction. */
	static bool AnswerShown(FESGContext& C, const FJsonObject& A)
	{
		const FString Key = Str(A, TEXT("session")), Kind = Str(A, TEXT("answer"));
		const auto* S = FindTalk(*C.Root, Key);
		if (!S) return C.Fail(TEXT("missing_session"));
		if (Str(*S, TEXT("phase")) == TEXT("moving")) return C.Fail(TEXT("dialogue_busy"));
		if (!View(C, Key, CultureOf(A))) return false;
		const TSharedRef<FJsonObject> Shown = C.Output;
		C.Output = MakeShared<FJsonObject>();
		if (!Shown->HasField(TEXT("membership"))) return C.Fail(TEXT("not_member"));
		FJsonObject Move;
		for (const TCHAR* Field : {TEXT("session"), TEXT("membership"), TEXT("step"), TEXT("offer"), TEXT("service_revision")}) Move.SetField(Field, Shown->TryGetField(Field));
		if (Kind == TEXT("leave")) return C.Run(TEXT("dialogue_leave"), Move);
		if (A.HasField(TEXT("culture"))) Move.SetField(TEXT("culture"), A.TryGetField(TEXT("culture")));
		if (Kind == TEXT("continue")) return C.Run(TEXT("dialogue_continue"), Move);
		if (Kind == TEXT("accept") || Kind == TEXT("decline"))
		{
			Move.SetBoolField(TEXT("accept"), Kind == TEXT("accept"));
			return C.Run(TEXT("dialogue_confirm"), Move);
		}
		if (Kind != TEXT("choose")) return C.Fail(TEXT("invalid_argument_answer"));
		const auto& Options = Arr(*Shown, TEXT("options"));
		const int64 Selection = Int(A, TEXT("selection"), -1);
		if (Selection < 0 || Selection >= Options.Num()) return C.Fail(TEXT("choice_unavailable"));
		const auto& Option = *Options[static_cast<int32>(Selection)]->AsObject();
		// A locked button counts, so that the numbers are those on the screen. It cannot be pressed.
		if (Option.HasField(TEXT("locked"))) return C.Fail(TEXT("choice_unavailable"));
		Move.SetField(TEXT("edge"), Option.TryGetField(TEXT("edge")));
		return C.Run(TEXT("dialogue_choose"), Move);
	}

	/** A number that a present member or the talk itself carries. Hosts know one of them. */
	static bool KnownOffer(const FJsonObject& S, const FJsonObject& A)
	{
		if (!A.HasField(TEXT("offer"))) return true;
		const int64 Offer = Int(A, TEXT("offer"), -1);
		if (Offer == Int(S, TEXT("offer"))) return true;
		for (const auto& Pair : Obj(S, TEXT("members"))->Values) if (Offer == OfferOf(S, *Pair.Value->AsObject())) return true;
		return false;
	}

	/** The clock, a refresh and a sync of the host. They return nothing, because what they start may be private. */
	enum class EHost : uint8 { Timeout, Refresh, Sync };
	template<EHost Move>
	static bool Tend(FESGContext& C, const FJsonObject& A)
	{
		FTalk T(C, Str(A, TEXT("session")));
		if (!Admitted(T, A, EFence::Host)) return false;
		// A deadline belongs to the line, not to one of its offers.
		if (Move != EHost::Timeout && !KnownOffer(T.Row(), A)) return C.Fail(TEXT("stale_offer"));
		const FString Phase = Str(T.Row(), TEXT("phase"));
		const bool bTimed = Move == EHost::Timeout && Phase == TEXT("service") && EndsAt(T.Row()) > 0;
		if (!IsLine(Phase) && !bTimed) return C.Fail(TEXT("dialogue_busy"));
		if (!Play(T, [&]
		{
			bool bTaken = false;
			if (IsLine(Phase) && !TakeInterrupt(T, bTaken)) return false;
			if (bTaken) return true;
			if (Move == EHost::Timeout && !IsExpired(C, T.Row())) return C.Fail(TEXT("too_early"));
			return Move != EHost::Refresh || IsExpired(C, T.Row()) ? Look(T) : BackToMenu(T);
		})) return false;
		C.Output = MakeShared<FJsonObject>();
		return true;
	}

	enum class EService : uint8 { Resume, Dispatch, Reconcile };
	template<EService Move>
	static bool Serve(FESGContext& C, const FJsonObject& A)
	{
		FTalk T(C, Str(A, TEXT("session")));
		const auto* Found = FindTalk(*C.Root, T.Key);
		if (!Found) return C.Fail(TEXT("missing_session"));
		if (C.bResolvedIntent) return C.Fail(TEXT("dialogue_authority"));
		// A payment on its way is settled even while the talk itself is held.
		const bool bHeld = Move != EService::Dispatch && Str(*Found, TEXT("phase")) == TEXT("suspended") && Str(*Found, TEXT("held")) == TEXT("reconciling");
		const FString Phase = bHeld ? FString(TEXT("reconciling")) : Str(*Found, TEXT("phase"));
		if (Phase == TEXT("moving")) return C.Fail(TEXT("dialogue_busy"));
		if (Phase == TEXT("closed")) return C.Fail(TEXT("session_closed"));
		const bool bUnready = Found->HasField(TEXT("close_after")) || !ProviderAvailable(*Found);
		if (Phase == TEXT("suspended") || (bUnready && (Move == EService::Dispatch || Phase != TEXT("reconciling")))) return C.Fail(TEXT("dialogue_suspended"));
		if (Int(A, TEXT("step"), -1) != Int(*Found, TEXT("step")) || !KnownOffer(*Found, A) || Int(A, TEXT("service_revision")) != Int(*Found, TEXT("service_revision"))) return C.Fail(TEXT("stale_offer"));
		const auto* At = T.Node();
		if (!At) return C.Fail(TEXT("invalid_dialogue"));
		const auto Held = Clone(*At);
		const auto& N = *Held;
		if (Str(A, TEXT("operation")) != Str(*Found, TEXT("operation")) || Str(A, TEXT("service")) != Str(N, TEXT("service")) || (N.HasField(TEXT("owner")) && Str(A, TEXT("owner")) != Str(N, TEXT("owner"))))
			return C.Fail(TEXT("invalid_service"));
		const bool bExternal = Bool(N, TEXT("external"));
		const FString Dispatch = Str(A, TEXT("dispatch"));
		// Time decides at the deadline, also if the alarm comes late.
		if (Phase == TEXT("service") && IsExpired(C, *Found)) return C.Fail(TEXT("too_late"));
		if (Move == EService::Dispatch)
		{
			Adopt(T);
			auto& S = T.Row();
			auto& Used = Ensure(S, TEXT("dispatches"));
			if (!bExternal || Phase != TEXT("service") || !Id(Dispatch) || Used.HasField(Dispatch) || Used.Values.Num() >= 128) return C.Fail(TEXT("invalid_service"));
			Used.SetNumberField(Dispatch, Int(S, TEXT("service_revision")));
			S.SetStringField(TEXT("dispatch"), Dispatch);
			S.SetStringField(TEXT("phase"), TEXT("reconciling"));
			// From here on the deal belongs to the present leader, whoever leads when the result is known.
			const FString Leader = Str(S, TEXT("leader"));
			auto& Buyer = Ensure(S, TEXT("buyer"));
			Buyer.SetStringField(TEXT("player"), Leader);
			Buyer.SetStringField(TEXT("membership"), Str(*MemberOf(S, Leader), TEXT("membership")));
			// Only the service knows the result, so no clock may decide it. The deadline waits for the case that nothing happened.
			S.SetNumberField(TEXT("kept_ends_at"), EndsAt(S));
			S.SetNumberField(TEXT("ends_at"), 0);
			return true;
		}
		if (bExternal && (Phase != TEXT("reconciling") || Dispatch != Str(*Found, TEXT("dispatch")))) return C.Fail(TEXT("invalid_service"));
		return Play(T, [&]
		{
			auto& S = T.Row();
			const TCHAR* Place = bHeld ? TEXT("held") : TEXT("phase");
			if (Move == EService::Reconcile)
			{
				if (!bExternal || !Bool(A, TEXT("not_applied")) || A.HasField(TEXT("receipt"))) return C.Fail(TEXT("invalid_service"));
				if (S.HasField(TEXT("close_after"))) return Close(T, Str(S, TEXT("close_after")));
				S.SetStringField(Place, TEXT("service"));
				S.SetNumberField(TEXT("service_revision"), Int(S, TEXT("service_revision")) + 1);
				for (const TCHAR* Field : {TEXT("dispatch"), TEXT("buyer")}) S.RemoveField(Field);
				RestoreClock(S);
				if (!Renew(T) || bHeld) return C.Error.IsEmpty();
				const FString Leader = Str(T.Row(), TEXT("leader"));
				return IsRevoked(T.Row(), Leader) ? Depart(T, Leader, TEXT("revoked")) : MindSpeakers(T);
			}
			const bool bRefused = Bool(A, TEXT("refused"));
			if ((!bExternal && Phase != TEXT("service")) || bRefused == A.HasField(TEXT("receipt")) || (!bRefused && !Id(Str(A, TEXT("receipt")))) || !OptionalIds(A, {TEXT("reason")})) return C.Fail(TEXT("invalid_service"));
			const auto* Values = Obj(A, TEXT("values"));
			if (!Matches(bRefused && !Values ? nullptr : Obj(N, TEXT("returns")), Values, false)) return C.Fail(TEXT("invalid_return"));
			if (Values) for (const auto& Pair : Values->Values) Ensure(S, TEXT("locals")).SetField(Pair.Key, Pair.Value);
			const FString Buyer = BuyerOf(S);
			const auto* Deal = Obj(S, TEXT("buyer"));
			const auto* Seat = Deal ? Deal : MemberOf(S, Buyer);
			const FString Membership = Seat ? Str(*Seat, TEXT("membership")) : FString();
			auto& Known = Ensure(S, TEXT("buyer"));
			Known.SetStringField(TEXT("player"), Buyer);
			Known.SetStringField(TEXT("membership"), Membership);
			S.SetStringField(TEXT("result"), bRefused ? TEXT("refused") : TEXT("settled"));
			if (A.HasField(TEXT("reason"))) S.SetField(TEXT("reason"), A.TryGetField(TEXT("reason")));
			if (!bRefused)
			{
				S.SetStringField(TEXT("receipt"), Str(A, TEXT("receipt")));
				S.SetStringField(TEXT("receipt_for"), Membership);
				// Every sale of the talk keeps its receipt for the one who made it.
				auto& Kept = Ensure(Ensure(S, TEXT("receipts")), LexToString(Int(S, TEXT("step"))));
				Kept.SetStringField(TEXT("player"), Buyer);
				Kept.SetStringField(TEXT("membership"), Membership);
				Kept.SetStringField(TEXT("service"), Str(N, TEXT("service")));
				Kept.SetStringField(TEXT("operation"), Str(N, TEXT("operation")));
				Kept.SetStringField(TEXT("receipt"), Str(A, TEXT("receipt")));
				Kept.SetNumberField(TEXT("at"), C.Now);
			}
			// A buyer who was let go while the talk was held may speak elsewhere by now. Then somebody else reads the result
			// for the group.
			const FString Leader = Str(S, TEXT("leader")), Next = Heir(S);
			const bool bBusy = !bHeld && !SpeaksIn(C, Leader, T.Key).IsEmpty();
			if (bBusy && !Next.IsEmpty())
			{
				Ensure(Ensure(S, TEXT("members")), Leader).SetBoolField(TEXT("observer"), true);
				SetLeader(T, Next);
			}
			S.SetStringField(Place, TEXT("settled"));
			S.SetNumberField(TEXT("ends_at"), 0);
			S.RemoveField(TEXT("kept_ends_at"));
			if (S.HasField(TEXT("close_after"))) return Close(T, Str(S, TEXT("close_after")));
			if (bHeld) return true;
			if (IsRevoked(S, Str(S, TEXT("leader")))) return Depart(T, Str(S, TEXT("leader")), TEXT("revoked"));
			if (bBusy && Next.IsEmpty()) return RestFor(T, Leader);
			// The service may have shown its own result. The talk goes straight on then.
			return Bool(N, TEXT("acknowledge"), true) || ReadResult(T);
		});
	}

	/** Host work that ends or holds a talk from outside. */
	static bool Halt(FESGContext& C, const FJsonObject& A)
	{
		FTalk T(C, Str(A, TEXT("session")));
		const auto* Found = FindTalk(*C.Root, T.Key);
		if (C.bResolvedIntent) return C.Fail(TEXT("dialogue_authority"));
		if (!Found) return C.Fail(TEXT("missing_session"));
		const FString Phase = Str(*Found, TEXT("phase")), Held = Phase == TEXT("suspended") ? Str(*Found, TEXT("held")) : Phase;
		if (Phase == TEXT("moving")) return C.Fail(TEXT("dialogue_busy"));
		if (Phase == TEXT("closed")) return C.Fail(TEXT("session_closed"));
		if (A.HasField(TEXT("step")) && Int(A, TEXT("step"), -1) != Int(*Found, TEXT("step"))) return C.Fail(TEXT("stale_offer"));
		if (C.Operation == TEXT("dialogue_suspend"))
		{
			const FString Reason = Str(A, TEXT("reason"), TEXT("host"));
			if (!Id(Reason)) return C.Fail(TEXT("invalid_reason"));
			if (Phase == TEXT("suspended")) return true;
			return Play(T, [&] { Suspend(T, Reason); return true; });
		}
		const FString Outcome = Str(A, TEXT("outcome"), TEXT("cancelled"));
		if (!Id(Outcome)) return C.Fail(TEXT("invalid_outcome"));
		if (Held == TEXT("reconciling"))
		{
			// The payment decides first. Then the talk ends with this outcome.
			auto& S = T.Row();
			S.SetStringField(TEXT("phase"), Held);
			S.SetStringField(TEXT("close_after"), Outcome);
			C.Output->SetBoolField(TEXT("reconcile"), true);
			return true;
		}
		const FString Policy = Bool(A, TEXT("force")) ? FString(TEXT("end")) : LeavingPolicy(T, TEXT("cancel"), Held == TEXT("service") || Held == TEXT("settled"));
		return Play(T, [&]
		{
			if (Policy == TEXT("suspend") && Phase != TEXT("suspended"))
			{
				Suspend(T, TEXT("cancelled"));
				return true;
			}
			const auto* Leaving = Obj(T.Row(), TEXT("leaving"));
			const auto* Own = T.Node() ? Obj(*T.Node(), TEXT("leaving")) : nullptr;
			// A plain cancel ends the talk. Only an author can refuse it.
			if (Policy == TEXT("refuse") && ((Leaving && Leaving->HasField(TEXT("cancel"))) || (Own && Own->HasField(TEXT("cancel"))))) return C.Fail(TEXT("service_busy"));
			return Close(T, Outcome);
		});
	}

	/** The actor behind a speaker is gone, or a new one takes its place. */
	static bool ReplaceSpeaker(FESGContext& C, const FJsonObject& A)
	{
		FTalk T(C, Str(A, TEXT("session")));
		const auto* Found = FindTalk(*C.Root, T.Key);
		if (C.bResolvedIntent) return C.Fail(TEXT("dialogue_authority"));
		if (!Found) return C.Fail(TEXT("missing_session"));
		const FString Phase = Str(*Found, TEXT("phase")), Slot = Str(A, TEXT("speaker"));
		if (Phase == TEXT("moving")) return C.Fail(TEXT("dialogue_busy"));
		if (Phase == TEXT("closed")) return C.Fail(TEXT("session_closed"));
		if (!Id(Slot) || !OptionalIds(A, {TEXT("id")}) || !OptionalIntegers(A, {TEXT("generation")}, 0) || !OptionalFields(A, EJson::Boolean, {TEXT("lost")})) return C.Fail(TEXT("invalid_speaker"));
		const auto* Speakers = Obj(*Found, TEXT("speakers"));
		const auto* Known = Speakers ? Obj(*Speakers, Slot) : nullptr;
		if (Bool(A, TEXT("lost")))
		{
			// A report about an actor that was replaced meanwhile says nothing about the present one.
			if (!Known || (A.HasField(TEXT("generation")) && Int(A, TEXT("generation")) != Int(*Known, TEXT("generation"), -1)) || (A.HasField(TEXT("id")) && Str(A, TEXT("id")) != Str(*Known, TEXT("id")))) return C.Fail(TEXT("stale_speaker"));
			if (Bool(*Known, TEXT("lost"))) return true;
			return Play(T, [&]
			{
				Ensure(Ensure(T.Row(), TEXT("speakers")), Slot).SetBoolField(TEXT("lost"), true);
				// A payment on its way is settled, a result on the table is read, and a held talk stays held. The loss counts
				// as soon as the talk waits for somebody again.
				return MindSpeakers(T);
			});
		}
		// The same person in a new body, or somebody else for good. A number that was used before is an old actor.
		const bool bSame = Known && (!A.HasField(TEXT("id")) || Str(A, TEXT("id")) == Str(*Known, TEXT("id")));
		if (bSame && Known->HasField(TEXT("generation")) && Int(A, TEXT("generation"), -1) <= Int(*Known, TEXT("generation"))) return C.Fail(TEXT("stale_speaker"));
		if (!Known && !A.HasField(TEXT("id"))) return C.Fail(TEXT("invalid_speaker"));
		return Play(T, [&]
		{
			auto& S = T.Row();
			auto& Bound = Ensure(Ensure(S, TEXT("speakers")), Slot);
			// Somebody else counts bodies of their own.
			for (const TCHAR* Field : {TEXT("lost"), TEXT("generation")}) Bound.RemoveField(Field);
			for (const TCHAR* Field : {TEXT("id"), TEXT("generation")}) if (const auto V = A.TryGetField(Field)) Bound.SetField(Field, V);
			if (Phase != TEXT("suspended") || Str(S, TEXT("held_reason")) != TEXT("speaker_lost")) return true;
			return Awake(T, true) && GoOn(T);
		});
	}

	/** Everything that became due by itself, one talk after the other: deadlines, interrupts and offers that are no
	 * longer true. A talk that cannot go on now waits longer each time and is finally held for the host. */
	static bool Advance(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("dialogue_authority"));
		const int64 Limit = Int(A, TEXT("limit"), 16);
		if (Limit < 1 || Limit > 128) return C.Fail(TEXT("invalid_limit"));
		TArray<TPair<int64, FString>> Due;
		if (const auto* State = Obj(*C.Root, TEXT("dialogue")))
			if (const auto* Sessions = Obj(*State, TEXT("sessions")))
				for (const auto& Pair : Sessions->Values)
					if (const int64 At = DueOf(C, *Pair.Value->AsObject()); At >= 0 && At <= C.Now) Due.Add({At, FString(*Pair.Key)});
		Due.Sort([](const auto& L, const auto& R) { return L.Key != R.Key ? L.Key < R.Key : L.Value.Compare(R.Value, ESearchCase::CaseSensitive) < 0; });
		int32 Done = 0;
		bool bMore = false;
		for (const auto& Next : Due)
		{
			if (Done >= Limit) { bMore = true; break; }
			// The steps of an earlier talk may have settled or closed this one.
			const auto* State = Obj(*C.Root, TEXT("dialogue"));
			const auto* Sessions = State ? Obj(*State, TEXT("sessions")) : nullptr;
			const auto* Known = Sessions ? Obj(*Sessions, Next.Value) : nullptr;
			if (const int64 At = Known ? DueOf(C, *Known) : -1; At < 0 || At > C.Now) continue;
			FTalk T(C, Next.Value);
			T.bAlone = !Done;
			FString Refusal;
			if (!C.Attempt([&] { return Play(T, [&] { return Look(T); }); }, Refusal))
			{
				// Nothing is wrong with the talk. The page is full, or effects that are due come first.
				if (IsNotNow(Refusal, T.bAlone)) { bMore = true; break; }
				const auto* Before = Obj(T.Row(), TEXT("retry"));
				const int64 Tries = (Before ? Int(*Before, TEXT("tries")) : 0) + 1;
				if (Tries > 8) Suspend(T, Refusal, true);
				else
				{
					auto& Retry = Ensure(T.Row(), TEXT("retry"));
					Retry.SetNumberField(TEXT("tries"), Tries);
					Retry.SetNumberField(TEXT("until"), C.Now + 1000 * (int64(1) << Tries));
					Retry.SetStringField(TEXT("reason"), Refusal);
				}
			}
			else if (const auto* Open = FindTalk(*C.Root, Next.Value); Open && Open->HasField(TEXT("retry"))) T.Row().RemoveField(TEXT("retry"));
			++Done;
		}
		// Loose lines that nobody can hear any more. They take a page of their own if this one is full.
		int32 Dropped = 0;
		if (FString Refusal; !bMore && !C.Attempt([&] { Dropped = SweepLines(C, Limit - Done, bMore); return C.Error.IsEmpty(); }, Refusal))
		{
			Dropped = 0;
			bMore = true;
		}
		Done += Dropped;
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetNumberField(TEXT("count"), Done);
		C.Output->SetBoolField(TEXT("more"), bMore);
		return C.Error.IsEmpty();
	}
}

void RegisterESGDialogue()
{
	using namespace ESG::Dialogue;
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_start"), &Start, TEXT("session:id membership:id? dialogue:id? version:count? entry:id? role:id? roles:ids? observer:bool? members:array? seed:int? args:object? nodes:object? texts:object? graph_version:count? speakers:object? leaving:object? arrivals:next|now? after_load:continue|end? group:id? join_by:host|players|listeners? provider:id? provider_version:count? generated:bool? generator_inputs:object? replace:bool? culture:id? > session:id phase:id membership:id? dialogue:id? step:int? offer:int? service_revision:int? graph_version:int? outcome:id? leads:bool? observer:bool? text:text? speaker:id? words:object? shows:object? localized:text? ends_at:int? decides:id? needs_refresh:bool? vote:id? options:array? can_continue:bool? paused:id? waits_for:id? button:id? key:id? amount:int? affordable:bool? service:id? operation:id? owner:id? result:id? reason:id? speakers:object? said:object? roll:object? receipts:object? receipt:id?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_choose"), &Choose, TEXT("session:id membership:id step:int offer:int edge:id service_revision:int? culture:id? > session:id phase:id membership:id? dialogue:id? step:int? offer:int? service_revision:int? graph_version:int? outcome:id? leads:bool? observer:bool? text:text? speaker:id? words:object? shows:object? localized:text? ends_at:int? decides:id? needs_refresh:bool? vote:id? options:array? can_continue:bool? paused:id? waits_for:id? button:id? key:id? amount:int? affordable:bool? service:id? operation:id? owner:id? result:id? reason:id? speakers:object? said:object? roll:object? receipts:object? receipt:id?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_confirm"), &Confirm, TEXT("session:id membership:id step:int offer:int accept:bool service_revision:int? culture:id? > session:id phase:id membership:id? dialogue:id? step:int? offer:int? service_revision:int? graph_version:int? outcome:id? leads:bool? observer:bool? text:text? speaker:id? words:object? shows:object? localized:text? ends_at:int? decides:id? needs_refresh:bool? vote:id? options:array? can_continue:bool? paused:id? waits_for:id? button:id? key:id? amount:int? affordable:bool? service:id? operation:id? owner:id? result:id? reason:id? speakers:object? said:object? roll:object? receipts:object? receipt:id?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_continue"), &Continue, TEXT("session:id membership:id step:int offer:int service_revision:int? culture:id? > session:id phase:id membership:id? dialogue:id? step:int? offer:int? service_revision:int? graph_version:int? outcome:id? leads:bool? observer:bool? text:text? speaker:id? words:object? shows:object? localized:text? ends_at:int? decides:id? needs_refresh:bool? vote:id? options:array? can_continue:bool? paused:id? waits_for:id? button:id? key:id? amount:int? affordable:bool? service:id? operation:id? owner:id? result:id? reason:id? speakers:object? said:object? roll:object? receipts:object? receipt:id?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_leave"), &Leave, TEXT("session:id membership:id step:int? offer:int? service_revision:int? cause:id?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_join"), &Join, TEXT("session:id membership:id? role:id? roles:ids? observer:bool? replace:bool? culture:id? > session:id phase:id membership:id? dialogue:id? step:int? offer:int? service_revision:int? graph_version:int? outcome:id? leads:bool? observer:bool? text:text? speaker:id? words:object? shows:object? localized:text? ends_at:int? decides:id? needs_refresh:bool? vote:id? options:array? can_continue:bool? paused:id? waits_for:id? button:id? key:id? amount:int? affordable:bool? service:id? operation:id? owner:id? result:id? reason:id? speakers:object? said:object? roll:object? receipts:object? receipt:id?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_answer"), &AnswerShown, TEXT("session:id answer:choose|continue|accept|decline|leave selection:int? culture:id? > session:id? phase:id? membership:id? dialogue:id? step:int? offer:int? service_revision:int? graph_version:int? outcome:id? leads:bool? observer:bool? text:text? speaker:id? words:object? shows:object? localized:text? ends_at:int? decides:id? needs_refresh:bool? vote:id? options:array? can_continue:bool? paused:id? waits_for:id? button:id? key:id? amount:int? affordable:bool? service:id? operation:id? owner:id? result:id? reason:id? speakers:object? said:object? roll:object? receipts:object? receipt:id?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_transfer"), &Transfer, TEXT("host session:id membership:id step:int offer:int? service_revision:int? to:id culture:id? > session:id phase:id membership:id? dialogue:id? step:int? offer:int? service_revision:int? graph_version:int? outcome:id? leads:bool? observer:bool? text:text? speaker:id? words:object? shows:object? localized:text? ends_at:int? decides:id? needs_refresh:bool? vote:id? options:array? can_continue:bool? paused:id? waits_for:id? button:id? key:id? amount:int? affordable:bool? service:id? operation:id? owner:id? result:id? reason:id? speakers:object? said:object? roll:object? receipts:object? receipt:id?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_timeout"), &Tend<EHost::Timeout>, TEXT("host session:id step:int offer:int? service_revision:int?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_refresh"), &Tend<EHost::Refresh>, TEXT("host session:id step:int offer:int? service_revision:int?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_sync"), &Tend<EHost::Sync>, TEXT("host session:id step:int offer:int? service_revision:int?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_resume"), &Serve<EService::Resume>, TEXT("host session:id step:int offer:int? service_revision:int service:id operation:id owner:id? dispatch:id? receipt:id? refused:bool? reason:id? values:object?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_dispatch"), &Serve<EService::Dispatch>, TEXT("host session:id step:int offer:int? service_revision:int service:id operation:id owner:id? dispatch:id"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_reconcile"), &Serve<EService::Reconcile>, TEXT("host session:id step:int offer:int? service_revision:int service:id operation:id owner:id? dispatch:id not_applied:bool"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_end"), &Halt, TEXT("host session:id step:int? outcome:id? force:bool? > reconcile:bool?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_suspend"), &Halt, TEXT("host session:id step:int? reason:id?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_speaker"), &ReplaceSpeaker, TEXT("host session:id speaker:id id:id? generation:int? lost:bool?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_advance"), &Advance, TEXT("host limit:count? > count:int more:bool"));
	RegisterESGDialogueSpeech();
	RegisterESGDialogueCatalog();
	RegisterESGDialogueRestore();
	RegisterESGDialogueRename();
	RegisterESGDialoguePortable();
	RegisterESGDialogueViews();
}
