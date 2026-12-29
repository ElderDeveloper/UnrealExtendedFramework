// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* commit, line 3306 */
FVal F_commit(const FCall& C)
{
	const FVal& label_ = C[0];
	const FVal& w0_ = C[1];
	const FVal& list_ = C[2];
	FVal ctx_ = C[3];
	if (IsUndef(ctx_)) ctx_ = NewObj();
	const FVal& mod_ = C[4];
	FVal r_ = Do(F_runPlan, {w0_, list_, ctx_});
	if (!Truthy(Get(r_, A.ok_)))
	{
		return FObjB().Spread(r_).Set(A.label_, label_).Set(A.all_, NewArr()).Set(A.notes_, NewArr()).End();
	}
	return FObjB().Spread(Do(F_settleAfter, {Get(r_, A.w_), Get(r_, A.events_)})).Set(A.ok_, FVal(true)).Set(A.trace_, Get(r_, A.trace_)).Set(A.label_, label_).Set(A.mod_, mod_).End();
}

/* line 3318 */
static FVal F_fn_430(const FCall& C)
{
	const FVal& c_ = C[0];
	return Get(c_, A.step_);
}

/* line 3318 */
static FVal F_fn_431(const FCall& C)
{
	const FVal& c_ = C[0];
	return FVal(Is(Get(c_, A.state_), A.pending_));
}

/* settleAfter, line 3311 */
FVal F_settleAfter(const FCall& C)
{
	FVal T1, T2, T3;
	FVal w_ = C[0];
	const FVal& first_ = C[1];
	(w_ = Do(F_clone, {w_}));
	FVal all_ = FArrB().Spread(first_).End();
	FVal notes_ = NewArr();
	double at_ = 0.;
	for (FIter Q1(first_); Q1.Next();)
	{
		FVal e_ = Q1.Value;
		{
			Do(F_note, {w_, e_});
		}
	}
	while (((at_ < LenN(all_)) && (at_ < 200.)))
	{
		FVal e_ = GetAt(all_, (at_++));
		FVal more_ = NewArr();
		for (FIter Q2(Values((T1 = Get(Get(P->S_, A.db_), A.quest_), Truthy(T1) ? T1 : NewObj()))); Q2.Next();)
		{
			FVal q_ = Q2.Value;
			{
				for (FIter Q3((T2 = Get(q_, A.begins_), Truthy(T2) ? T2 : NewArr())); Q3.Next();)
				{
					FVal b_ = Q3.Value;
					{
						if (((Same(Get(b_, A.event_), Get(e_, A.type_))) && (!Truthy(Get(b_, A.subject_)) || (Same(Get(b_, A.subject_), Get(e_, A.subject_))))))
						{
							FVal s_ = Do(F_startQuest, {w_, Get(q_, A.id_), Get(e_, A.who_), more_});
							if (Truthy(Get(s_, A.ok_)))
							{
								Send(notes_, A.push_, {Obj({{A.quest_, Get(q_, A.id_)}, {A.began_, FVal(true)}, {A.e_, e_}})});
							}
						}
					}
				}
			}
		}
		for (FIter Q4(Do(F_feedQuests, {w_, e_, more_})); Q4.Next();)
		{
			FVal n_ = Q4.Value;
			{
				Send(notes_, A.push_, {FObjB().Spread(n_).Set(A.e_, e_).End()});
			}
		}
		for (FKeyIter Q5((T3 = Get(w_, A.quests_), Truthy(T3) ? T3 : NewObj())); Q5.Next();)
		{
			FVal k_ = Q5.Value;
			{
				if ((Is(Get(GetAt(Get(w_, A.quests_), k_), A.status_), A.done_) || Truthy(Send(Get(GetAt(Get(w_, A.quests_), k_), A.claims_), A.some_, {Fn(F_fn_430, nullptr)}))))
				{
					if (Truthy(Send(Get(GetAt(Get(w_, A.quests_), k_), A.claims_), A.some_, {Fn(F_fn_431, nullptr)})))
					{
						Do(F_payClaims, {w_, k_, more_});
					}
				}
			}
		}
		for (FIter Q6(more_); Q6.Next();)
		{
			FVal m_ = Q6.Value;
			{
				Do(F_note, {w_, m_});
			}
		}
		Send(all_, A.push_, FArrB().Spread(more_).List());
	}
	return Obj({{A.w_, w_}, {A.all_, all_}, {A.notes_, notes_}});
}

/* line 3330 */
static FVal F_fn_432(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FObjB().Spread(e_).Set(A.id_, FVal(Step(P->ledgerSeq_, 1, true))).Set(A.group_, P0->V[1]).Set(A.label_, Get(P0->V[0], A.label_)).End();
}

/* keep, line 3325 */
FVal F_keep(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	FEnvPtr E1514 = NewEnv(nullptr, 2);
	E1514->V[0] = C[0];
	const FVal& mod_ = C[1];
	if (!Truthy(Get(E1514->V[0], A.ok_)))
	{
		Do(F_toast, {(T2 = (T1 = Get(E1514->V[0], A.say_), Truthy(T1) ? T1 : GetAt(P->WHY_, Get(E1514->V[0], A.why_))), Truthy(T2) ? T2 : V(A.Refused_)), V(A.bad_)});
		Put(P->S_, A.ledger_, Send(FArrB().Add(Obj({{A.id_, FVal(Step(P->ledgerSeq_, 1, true))}, {A.refused_, FVal(true)}, {A.mod_, (T3 = (Truthy(mod_) ? mod_ : Get(E1514->V[0], A.mod_)), Truthy(T3) ? T3 : V(A.rules_))}, {A.label_, Get(E1514->V[0], A.label_)}, {A.why_, (T5 = (T4 = Get(E1514->V[0], A.say_), Truthy(T4) ? T4 : GetAt(P->WHY_, Get(E1514->V[0], A.why_))), Truthy(T5) ? T5 : Do(F_words, {(T6 = Get(E1514->V[0], A.why_), Truthy(T6) ? T6 : V(K[5]))}))}, {A.at_, Get(E1514->V[0], A.at_)}, {A.day_, Get(Get(P->S_, A.world_), A.day_)}, {A.hour_, Get(Get(P->S_, A.world_), A.hour_)}})).Spread(Get(P->S_, A.ledger_)).End(), A.slice_, {FVal(0.), FVal(400.)}));
		Do(F_redrawAll, {});
		return E1514->V[0];
	}
	Put(P->S_, A.worldBack_, FArrB().Spread(Send((T7 = Get(P->S_, A.worldBack_), Truthy(T7) ? T7 : NewArr()), A.slice_, {FVal((-30.))})).Add(Obj({{A.w_, Get(P->S_, A.world_)}, {A.ledger_, Get(P->S_, A.ledger_)}})).End());
	Put(P->S_, A.world_, Get(E1514->V[0], A.w_));
	E1514->V[1] = FVal(Step(P->ledgerSeq_, 1, true));
	Put(P->S_, A.ledger_, Send(FArrB().Spread(Send(Send(Get(E1514->V[0], A.all_), A.map_, {Fn(F_fn_432, E1514)}), A.reverse_, {})).Spread(Get(P->S_, A.ledger_)).End(), A.slice_, {FVal(0.), FVal(400.)}));
	(T8 = Get(P->D_, A.wrote_), Send(T8, A.set_, {E1514->V[1], Do(F_syncWorld, {})}));
	if ((Gt(Get(Get(P->D_, A.wrote_), A.size_), 60.)))
	{
		(T9 = Get(P->D_, A.wrote_), Send(T9, A.delete_, {Get(Send(Send(Get(P->D_, A.wrote_), A.keys_, {}), A.next_, {}), A.value_)}));
	}
	Do(F_redrawAll, {});
	return E1514->V[0];
}

/* line 3343 */
static FVal F_fn_433(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), Get(P0->V[0], A.step_))));
}

/* eventText, line 3337 */
FVal F_eventText(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16, T17, T18, T19;
	FEnvPtr E1517 = NewEnv(nullptr, 1);
	E1517->V[0] = C[0];
	FVal t_ = (T5 = (T3 = (T1 = Get(E1517->V[0], A.kind_), Truthy(T1) ? (T2 = Do(F_rec, {Get(E1517->V[0], A.kind_), Get(E1517->V[0], A.subject_)}), IsNil(T2) ? FVal() : Get(T2, A.title_)) : T1), Truthy(T3) ? T3 : (T4 = Do(F_rec, {V(A.event_), Get(E1517->V[0], A.type_)}), IsNil(T4) ? FVal() : Get(T4, A.title_))), Truthy(T5) ? T5 : Do(F_title, {Get(E1517->V[0], A.type_)}));
	FVal who_ = Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(E1517->V[0], A.who_)});
	{
		const FVal Q1 = Get(E1517->V[0], A.type_);
		switch (Same(Q1, V(A.item_gained_)) ? 0 : Same(Q1, V(A.item_lost_)) ? 1 : Same(Q1, V(A.attribute_changed_)) ? 2 : Same(Q1, V(A.attribute_empty_)) ? 3 : Same(Q1, V(A.effect_applied_)) ? 4 : Same(Q1, V(A.effect_ended_)) ? 5 : Same(Q1, V(A.loot_paid_)) ? 6 : Same(Q1, V(A.quest_started_)) ? 7 : Same(Q1, V(A.quest_step_done_)) ? 8 : Same(Q1, V(A.quest_done_)) ? 9 : Same(Q1, V(A.quest_ready_)) ? 10 : Same(Q1, V(A.quest_failed_)) ? 11 : Same(Q1, V(A.fact_changed_)) ? 12 : Same(Q1, V(A.dialogue_started_)) ? 13 : Same(Q1, V(A.dialogue_ended_)) ? 14 : Same(Q1, V(A.rank_changed_)) ? 15 : Same(Q1, V(A.discovery_added_)) ? 16 : Same(Q1, V(A.state_changed_)) ? 17 : Same(Q1, V(A.work_scheduled_)) ? 18 : -1)
		{
		case 0:
		{
			return Cat({who_, V(K[1571]), Do(F_fmt, {Get(E1517->V[0], A.amount_)}), V(K[6]), t_});
		}
		break;
		case 1:
		{
			return Cat({who_, V(K[1572]), Do(F_fmt, {Get(E1517->V[0], A.amount_)}), V(K[6]), t_});
		}
		break;
		case 2:
		{
			return Cat({who_, V(K[1519]), Send(t_, A.toLowerCase_, {}), V(K[1573]), Do(F_fmt, {Get(E1517->V[0], A.from_)}), V(K[1212]), Do(F_fmt, {Get(E1517->V[0], A.to_)})});
		}
		break;
		case 3:
		{
			return Cat({who_, V(K[1519]), Send(t_, A.toLowerCase_, {}), V(K[1574])});
		}
		break;
		case 4:
		{
			return Cat({t_, V(K[1575]), who_});
		}
		break;
		case 5:
		{
			return Cat({t_, V(K[1576]), who_});
		}
		break;
		case 6:
		{
			return Cat({who_, V(K[1577]), t_});
		}
		break;
		case 7:
		{
			return Cat({t_, V(K[1578])});
		}
		break;
		case 8:
		{
			{
				FVal s_ = (T6 = Do(F_rec, {V(A.quest_), Get(E1517->V[0], A.subject_)}), IsNil(T6) ? FVal() : Send(Get(T6, A.steps_), A.find_, {Fn(F_fn_433, E1517)}));
				return Cat({t_, V(K[456]), (T8 = (T7 = s_, IsNil(T7) ? FVal() : Get(T7, A.title_)), Truthy(T8) ? T8 : Get(E1517->V[0], A.step_)), V(K[1579])});
			}
		}
		[[fallthrough]];
		case 9:
		{
			return Cat({t_, V(K[1579])});
		}
		break;
		case 10:
		{
			return Cat({t_, V(K[1580])});
		}
		break;
		case 11:
		{
			return Cat({t_, V(K[1581])});
		}
		break;
		case 12:
		{
			return Cat({t_, V(K[1573]), Do(F_fmt, {Get(E1517->V[0], A.from_)}), V(K[1212]), Do(F_fmt, {Get(E1517->V[0], A.to_)})});
		}
		break;
		case 13:
		{
			return Cat({t_, V(K[1582])});
		}
		break;
		case 14:
		{
			return Cat({t_, V(K[1583])});
		}
		break;
		case 15:
		{
			return Cat({who_, V(K[1584]), (T12 = (T9 = Do(F_rec, {V(A.track_), Get(E1517->V[0], A.track_)}), IsNil(T9) ? FVal() : (T10 = Get(T9, A.nodes_), IsNil(T10) ? FVal() : (T11 = GetAt(T10, Get(E1517->V[0], A.subject_)), IsNil(T11) ? FVal() : Get(T11, A.title_)))), Truthy(T12) ? T12 : Do(F_words, {Get(E1517->V[0], A.subject_)}))});
		}
		break;
		case 16:
		{
			return Cat({who_, V(K[1585]), (T16 = (T13 = Do(F_rec, {V(A.track_), Get(E1517->V[0], A.track_)}), IsNil(T13) ? FVal() : (T14 = Get(T13, A.nodes_), IsNil(T14) ? FVal() : (T15 = GetAt(T14, Get(E1517->V[0], A.subject_)), IsNil(T15) ? FVal() : Get(T15, A.title_)))), Truthy(T16) ? T16 : Do(F_words, {Get(E1517->V[0], A.subject_)}))});
		}
		break;
		case 17:
		{
			return Cat({t_, V(K[1586]), Do(F_words, {Get(E1517->V[0], A.to_)})});
		}
		break;
		case 18:
		{
			return Cat({V(K[1587]), Get(E1517->V[0], A.subject_)});
		}
		break;
		}
	}
	return (T17 = Get(E1517->V[0], A.text_), Truthy(T17) ? T17 : Cat({(T19 = (T18 = Do(F_rec, {V(A.event_), Get(E1517->V[0], A.type_)}), IsNil(T18) ? FVal() : Get(T18, A.title_)), Truthy(T19) ? T19 : Do(F_title, {Get(E1517->V[0], A.type_)})), (Truthy(Get(E1517->V[0], A.subject_)) ? (Add(V(K[1588]), Do(F_placeName, {Get(E1517->V[0], A.subject_)}))) : V(K[5])), ((Gt(Get(E1517->V[0], A.amount_), 1.)) ? (Add(V(K[1589]), Do(F_fmt, {Get(E1517->V[0], A.amount_)}))) : V(K[5]))}));
}

/* talkStart, line 3359 */
FVal F_talkStart(const FCall& C)
{
	const FVal& w_ = C[0];
	const FVal& id_ = C[1];
	const FVal& who_ = C[2];
	const FVal& from_ = C[3];
	FVal d_ = Do(F_rec, {V(A.dialogue_), id_});
	if (!Truthy(d_))
	{
		return Null;
	}
	FVal s_ = Obj({{A.dialogue_, id_}, {A.who_, (Truthy(who_) ? who_ : Get(w_, A.who_))}, {A.w_, Do(F_clone, {w_})}, {A.node_, Null}, {A.stack_, NewArr()}, {A.log_, NewArr()}, {A.path_, NewArr()}, {A.events_, NewArr()}, {A.done_, FVal(false)}, {A.rng_, Do(F_stream, {Get(w_, A.seed_)})}, {A.rolls_, FVal(0.)}, {A.votes_, NewObj()}, {A.seen_, NewArr()}});
	FVal first_ = (Truthy(from_) ? GetAt(Get(d_, A.nodes_), from_) : Do(F_entryOf, {d_}));
	if (!Truthy(first_))
	{
		Put(s_, A.done_, FVal(true));
		Put(s_, A.end_, V(K[1590]));
		return s_;
	}
	return Do(F_talkEnter, {s_, Get(first_, A.id_)});
}

/* line 3374 */
static FVal F_fn_434(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((!Truthy(Get(e_, A.only_when_)) || (Same(Get(Do(F_judge, {Get(e_, A.only_when_), P0->V[1]}), A.t_), FVal(true)))));
}

/* first, line 3374 */
static FVal F_first_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& way_ = C[0];
	return Send(Do(F_edgesFrom, {P0->V[0], P1->V[0], way_}), A.find_, {Fn(F_fn_434, P0)});
}

/* talkEnter, line 3367 */
FVal F_talkEnter(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	FEnvPtr E1561 = NewEnv(nullptr, 1);
	const FVal& s_ = C[0];
	E1561->V[0] = C[1];
	double guard_ = 0.;
	FVal returned_ = FVal(false);
	while (((guard_++) < 60.))
	{
		FEnvPtr E1562 = NewEnv(E1561, 2);
		E1562->V[0] = Do(F_rec, {V(A.dialogue_), Get(s_, A.dialogue_)});
		FVal n_ = (T1 = E1562->V[0], IsNil(T1) ? FVal() : GetAt(Get(T1, A.nodes_), E1561->V[0]));
		FVal back_ = returned_;
		(returned_ = FVal(false));
		if (!Truthy(n_))
		{
			Put(s_, A.done_, FVal(true));
			Put(s_, A.end_, V(K[1591]));
			return s_;
		}
		Put(s_, A.node_, E1561->V[0]);
		Send(Get(s_, A.path_), A.push_, {(Add((Add(Get(s_, A.dialogue_), V(K[27]))), E1561->V[0]))});
		Put(s_, A.roll_, Null);
		E1562->V[1] = Do(F_talkX, {s_});
		FVal first_ = Fn(F_first_1, E1562);
		if (Is(Get(n_, A.kind_), A.line_))
		{
			FVal t_ = Do(F_talkText, {E1562->V[0], n_, V(A.line_), E1562->V[1]});
			Put(s_, A.text_, t_);
			if (Truthy(t_))
			{
				(T2 = Get(s_, A.log_), Send(T2, A.push_, {Obj({{A.who_, Get(n_, A.speaker_)}, {A.text_, Do(F_fillText, {E1562->V[0], Get(t_, A.text_), E1562->V[1]})}, {A.node_, E1561->V[0]}})}));
			}
			Put(s_, A.view_, Do(F_talkView, {s_}));
			if ((!Truthy(t_) && !Truthy(LenN(Get(Get(s_, A.view_), A.options_)))))
			{
				FVal e_ = Call(first_, {V(A.next_)});
				if (!Truthy(e_))
				{
					break;
				}
				(E1561->V[0] = Get(e_, A.to_));
				continue;
			}
			return s_;
		}
		if (Is(Get(n_, A.kind_), A.option_))
		{
			FVal t_ = Do(F_talkText, {E1562->V[0], n_, V(A.says_), E1562->V[1]});
			if (Truthy(t_))
			{
				(T3 = Get(s_, A.log_), Send(T3, A.push_, {Obj({{A.who_, V(A.player_)}, {A.text_, Do(F_fillText, {E1562->V[0], Get(t_, A.text_), E1562->V[1]})}, {A.node_, E1561->V[0]}})}));
			}
		}
		if (Is(Get(n_, A.kind_), A.roll_))
		{
			FVal die_ = (T4 = Get(Get(n_, A.roll_), A.die_), Truthy(T4) ? T4 : FVal(20.));
			FVal a_ = (Truthy(Get(Get(n_, A.roll_), A.attribute_)) ? (T5 = Get(Do(F_attrOf, {Get(s_, A.w_), Get(s_, A.who_), Get(Get(n_, A.roll_), A.attribute_)}), A.value_), Truthy(T5) ? T5 : FVal(0.)) : FVal(0.));
			double u_ = (1. + FMath::FloorToDouble((Num(Send(s_, A.rng_, {})) * Num(die_))));
			FVal total_ = (Add((Add(FVal(u_), a_)), (T6 = Get(Get(n_, A.roll_), A.plus_), Truthy(T6) ? T6 : FVal(0.))));
			FVal ok_ = FVal((Ge(total_, Get(Get(n_, A.roll_), A.against_))));
			(StepAt(s_, A.rolls_, 1, false));
			Send(Get(s_, A.log_), A.push_, {Obj({{A.roll_, Obj({{A.die_, die_}, {A.u_, FVal(u_)}, {A.a_, a_}, {A.attribute_, Get(Get(n_, A.roll_), A.attribute_)}, {A.total_, total_}, {A.against_, Get(Get(n_, A.roll_), A.against_)}, {A.ok_, ok_}})}, {A.node_, E1561->V[0]}})});
			if (!Truthy(ok_))
			{
				FVal e_ = GetAt(Do(F_edgesFrom, {E1562->V[0], E1561->V[0], V(A.refused_)}), 0.);
				if (!Truthy(e_))
				{
					break;
				}
				(E1561->V[0] = Get(e_, A.to_));
				continue;
			}
		}
		if (Is(Get(n_, A.kind_), A.step_))
		{
			FVal r_ = Do(F_runPlan, {Get(s_, A.w_), Get(n_, A.actions_), Obj({{A.who_, Get(s_, A.who_)}})});
			(T7 = Get(s_, A.log_), Send(T7, A.push_, {Obj({{A.step_, FVal(true)}, {A.ok_, Get(r_, A.ok_)}, {A.why_, Get(r_, A.say_)}, {A.text_, Send(Send((T8 = Get(n_, A.actions_), Truthy(T8) ? T8 : NewArr()), A.map_, {P->planText_}), A.join_, {V(K[1465])})}, {A.node_, E1561->V[0]}})}));
			if (Truthy(Get(r_, A.ok_)))
			{
				Put(s_, A.w_, Get(r_, A.w_));
				Send(Get(s_, A.events_), A.push_, FArrB().Spread(Get(r_, A.events_)).List());
			}
			else
			{
				FVal e_ = GetAt(Do(F_edgesFrom, {E1562->V[0], E1561->V[0], V(A.refused_)}), 0.);
				if (!Truthy(e_))
				{
					Put(s_, A.done_, FVal(true));
					Put(s_, A.end_, Get(r_, A.say_));
					return s_;
				}
				(E1561->V[0] = Get(e_, A.to_));
				continue;
			}
		}
		if ((Is(Get(n_, A.kind_), A.call_) && !Truthy(back_)))
		{
			FVal t_ = Do(F_rec, {V(A.dialogue_), Get(n_, A.next_dialogue_)});
			FVal e_ = Do(F_entryOf, {t_});
			if ((!Truthy(e_) || (LenN(Get(s_, A.stack_)) > 6.)))
			{
				break;
			}
			Send(Get(s_, A.log_), A.push_, {Obj({{A.call_, Get(t_, A.title_)}, {A.node_, E1561->V[0]}})});
			Send(Get(s_, A.stack_), A.push_, {Obj({{A.dialogue_, Get(s_, A.dialogue_)}, {A.back_, E1561->V[0]}})});
			Put(s_, A.dialogue_, Get(t_, A.id_));
			(E1561->V[0] = Get(e_, A.id_));
			continue;
		}
		if (Is(Get(n_, A.kind_), A.end_))
		{
			if (Truthy(Get(n_, A.next_dialogue_)))
			{
				FVal t_ = Do(F_rec, {V(A.dialogue_), Get(n_, A.next_dialogue_)});
				FVal e_ = Do(F_entryOf, {t_});
				if (!Truthy(e_))
				{
					break;
				}
				Send(Get(s_, A.log_), A.push_, {Obj({{A.call_, Get(t_, A.title_)}, {A.node_, E1561->V[0]}})});
				Put(s_, A.dialogue_, Get(t_, A.id_));
				(E1561->V[0] = Get(e_, A.id_));
				continue;
			}
			Put(s_, A.w_, FObjB().Spread(Get(s_, A.w_)).Set(A.heard_, FObjB().Spread(Get(Get(s_, A.w_), A.heard_)).SetAt((Add((Add(Get(s_, A.who_), V(K[27]))), Get(s_, A.dialogue_))), FVal(1.)).End()).End());
			if ((Truthy(LenN(Get(s_, A.stack_))) && !Truthy(Get(n_, A.outcome_))))
			{
				FVal f_ = Send(Get(s_, A.stack_), A.pop_, {});
				Put(s_, A.dialogue_, Get(f_, A.dialogue_));
				(E1561->V[0] = Get(f_, A.back_));
				(returned_ = FVal(true));
				continue;
			}
			Put(s_, A.done_, FVal(true));
			Put(s_, A.end_, (Truthy(Get(n_, A.outcome_)) ? Do(F_title, {Get(n_, A.outcome_)}) : V(K[1592])));
			Put(s_, A.outcome_, Get(n_, A.outcome_));
			(T9 = Get(s_, A.events_), Send(T9, A.push_, {Do(F_eventRow, {Get(s_, A.w_), V(A.dialogue_ended_), Get(s_, A.who_), Obj({{A.subject_, Get(s_, A.dialogue_)}, {A.kind_, V(A.dialogue_)}})})}));
			return s_;
		}
		if (((!Is(Get(n_, A.kind_), A.line_) && !Is(Get(n_, A.kind_), A.check_)) && Truthy(Do(F_menuAt, {E1562->V[0], E1561->V[0]}))))
		{
			Put(s_, A.text_, Null);
			Put(s_, A.view_, Do(F_talkView, {s_}));
			return s_;
		}
		FVal e_ = Call(first_, {V(A.next_)});
		if (!Truthy(e_))
		{
			break;
		}
		(E1561->V[0] = Get(e_, A.to_));
	}
	Put(s_, A.done_, FVal(true));
	Put(s_, A.end_, ((guard_ > 59.) ? V(K[1593]) : V(K[1594])));
	Put(s_, A.stuck_, FVal(true));
	return s_;
}

/* line 3396 */
static FVal F_fn_435(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FVal(Is((T1 = GetAt(Get(P0->V[1], A.nodes_), Get(e_, A.to_)), IsNil(T1) ? FVal() : Get(T1, A.kind_)), A.option_));
}

/* line 3398 */
static FVal F_fn_436(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6;
	const FVal& e_ = C[0];
	FVal o_ = GetAt(Get(P0->V[1], A.nodes_), Get(e_, A.to_));
	FVal j_ = Do(F_judge, {Get(e_, A.only_when_), P0->V[2]});
	FVal open_ = FVal((Same(Get(j_, A.t_), FVal(true))));
	FVal lock_ = Do(F_talkText, {P0->V[1], o_, V(A.locked_), P0->V[2]});
	FVal used_ = (T2 = (T1 = Get(o_, A.only_once_), Truthy(T1) ? FVal(!Is(Get(o_, A.only_once_), A.no_)) : T1), Truthy(T2) ? Send(Get(P0->V[0], A.path_), A.includes_, {(Add((Add(Get(P0->V[0], A.dialogue_), V(K[27]))), Get(o_, A.id_)))}) : T2);
	return Obj({{A.edge_, e_}, {A.node_, o_}, {A.text_, Do(F_fillText, {P0->V[1], (T4 = (T3 = Do(F_talkText, {P0->V[1], o_, V(A.button_), P0->V[2]}), IsNil(T3) ? FVal() : Get(T3, A.text_)), Truthy(T4) ? T4 : V(K[1477])), P0->V[2]})}, {A.open_, (Truthy(open_) ? FVal(!Truthy(used_)) : open_)}, {A.why_, (Truthy(used_) ? V(K[1595]) : (Truthy(open_) ? Null : (T6 = (T5 = lock_, IsNil(T5) ? FVal() : Get(T5, A.text_)), Truthy(T6) ? T6 : Null)))}, {A.hidden_, ((!Truthy(open_) && !Truthy(lock_)) ? FVal(true) : used_)}, {A.unknown_, FVal(IsNull(Get(j_, A.t_)))}});
}

/* line 3398 */
static FVal F_fn_437(const FCall& C)
{
	const FVal& o_ = C[0];
	return FVal(!Truthy(Get(o_, A.hidden_)));
}

/* line 3399 */
static FVal F_fn_438(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((!Truthy(Get(e_, A.only_when_)) || (Same(Get(Do(F_judge, {Get(e_, A.only_when_), P0->V[2]}), A.t_), FVal(true)))));
}

/* talkView, line 3395 */
FVal F_talkView(const FCall& C)
{
	FEnvPtr E1580 = NewEnv(nullptr, 3);
	E1580->V[0] = C[0];
	E1580->V[1] = Do(F_rec, {V(A.dialogue_), Get(E1580->V[0], A.dialogue_)});
	FVal n_ = GetAt(Get(E1580->V[1], A.nodes_), Get(E1580->V[0], A.node_));
	E1580->V[2] = Do(F_talkX, {E1580->V[0]});
	FVal outs_ = Do(F_edgesFrom, {E1580->V[1], Get(E1580->V[0], A.node_)});
	FVal opts_ = Send(outs_, A.filter_, {Fn(F_fn_435, E1580)});
	return Obj({{A.node_, n_}, {A.speaker_, Get(n_, A.speaker_)}, {A.text_, ((Truthy(Get(E1580->V[0], A.text_)) && Is(Get(n_, A.kind_), A.line_)) ? Do(F_fillText, {E1580->V[1], Get(Get(E1580->V[0], A.text_), A.text_), E1580->V[2]}) : Null)}, {A.seconds_, Get(n_, A.seconds_)}, {A.options_, Send(Send(opts_, A.map_, {Fn(F_fn_436, E1580)}), A.filter_, {Fn(F_fn_437, E1580)})}, {A.next_, (!Truthy(LenN(opts_)) ? Send(outs_, A.find_, {Fn(F_fn_438, E1580)}) : FVal(false))}});
}

/* line 3352 */
static FVal F_fn_439(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FVal(((Same(Get(e_, A.from_), P0->V[0])) && (Same((T1 = Get(e_, A.way_), Truthy(T1) ? T1 : V(A.next_)), P0->V[1]))));
}

/* line 3352 */
static FVal F_fn_440(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return (T3 = FVal((Num((T1 = Get(a_, A.sort_), Truthy(T1) ? T1 : FVal(0.))) - Num((T2 = Get(b_, A.sort_), Truthy(T2) ? T2 : FVal(0.))))), Truthy(T3) ? T3 : FVal(((Lt(Get(a_, A.id_), Get(b_, A.id_))) ? (-1.) : 1.)));
}

/* edgesFrom, line 3352 */
FVal F_edgesFrom(const FCall& C)
{
	FEnvPtr E1539 = NewEnv(nullptr, 2);
	const FVal& d_ = C[0];
	E1539->V[0] = C[1];
	E1539->V[1] = C[2];
	if (IsUndef(E1539->V[1])) E1539->V[1] = V(A.next_);
	return Send(Send(Get(d_, A.edges_), A.filter_, {Fn(F_fn_439, E1539)}), A.sort_, {Fn(F_fn_440, E1539)});
}

/* line 3353 */
static FVal F_fn_441(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return FVal(((Same(Get(t_, A.slot_), P0->V[1])) && (!Truthy(Get(t_, A.only_when_)) || (Same(Get(Do(F_judge, {Get(t_, A.only_when_), P0->V[2]}), A.t_), FVal(true))))));
}

/* w, line 3353 */
static FVal F_w_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& t_ = C[0];
	return (Is(Get(P0->V[0], A.picks_), A.random_) ? (T1 = Get(t_, A.weight_), Truthy(T1) ? T1 : FVal(1.)) : FVal(1.));
}

/* line 3353 */
static FVal F_fn_442(const FCall& C)
{
	const FVal& t_ = C[0];
	return Get(t_, A.only_when_);
}

/* talkText, line 3353 */
FVal F_talkText(const FCall& C)
{
	FVal T1, T2;
	double D1 = 0;
	FEnvPtr E1542 = NewEnv(nullptr, 3);
	const FVal& d_ = C[0];
	E1542->V[0] = C[1];
	E1542->V[1] = C[2];
	E1542->V[2] = C[3];
	FVal list_ = Send((T1 = Get(E1542->V[0], A.texts_), Truthy(T1) ? T1 : NewArr()), A.filter_, {Fn(F_fn_441, E1542)});
	if (!Truthy(LenN(list_)))
	{
		return Null;
	}
	if (((Is(Get(E1542->V[0], A.picks_), A.random_) || Is(Get(E1542->V[0], A.picks_), A.shuffle_)) && Is(E1542->V[1], A.line_)))
	{
		FVal w_ = Fn(F_w_1, E1542);
		double u_ = (D1 = Num((Truthy(Get(E1542->V[2], A.rng_)) ? Send(E1542->V[2], A.rng_, {}) : FVal(0.))), D1 * Num(Do(F_sum, {Send(list_, A.map_, {w_})})));
		for (FIter Q1(list_); Q1.Next();)
		{
			FVal t_ = Q1.Value;
			(u_ -= Num(Call(w_, {t_})));
			if ((u_ < 0.))
			{
				return t_;
			}
		}
	}
	return (T2 = Send(list_, A.find_, {Fn(F_fn_442, E1542)}), Truthy(T2) ? T2 : GetAt(list_, 0.));
}

/* line 3354 */
static FVal F_fn_443(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& m_ = C[0];
	const FVal& k_ = C[1];
	if (Is(k_, A.player_))
	{
		return Send(P->W_, A.name_, {Get(P0->V[1], A.w_), Get(P0->V[1], A.who_)});
	}
	FVal q_ = (T1 = Get(P0->V[0], A.words_), IsNil(T1) ? FVal() : GetAt(T1, k_));
	if (!Truthy(q_))
	{
		return m_;
	}
	if ((IsType(q_, A.number_) || IsType(q_, A.string_)))
	{
		return q_;
	}
	FVal a_ = Do(F_answer, {q_, P0->V[1]});
	return (IsNil(a_) ? V(K[1477]) : Do(F_fmt, {a_}));
}

/* fillText, line 3354 */
FVal F_fillText(const FCall& C)
{
	FEnvPtr E1549 = NewEnv(nullptr, 2);
	E1549->V[0] = C[0];
	const FVal& text_ = C[1];
	E1549->V[1] = C[2];
	return Send(text_, A.replace_, {Rx(40), Fn(F_fn_443, E1549)});
}

/* line 3356 */
static FVal F_fn_444(const FCall& C)
{
	const FVal& n_ = C[0];
	return FVal(Is(Get(n_, A.kind_), A.start_));
}

/* line 3356 */
static FVal F_fn_445(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(Get(a_, A.y_)) - Num(Get(b_, A.y_))));
}

/* line 3356 */
static FVal F_fn_446(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return GetAt(Do(F_edgesFrom, {P0->V[0], Get(n_, A.id_)}), 0.);
}

/* entryOf, line 3356 */
FVal F_entryOf(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E1551 = NewEnv(nullptr, 1);
	E1551->V[0] = C[0];
	return Send(Send(Send(Values((T2 = (T1 = E1551->V[0], IsNil(T1) ? FVal() : Get(T1, A.nodes_)), Truthy(T2) ? T2 : NewObj())), A.filter_, {Fn(F_fn_444, E1551)}), A.sort_, {Fn(F_fn_445, E1551)}), A.find_, {Fn(F_fn_446, E1551)});
}

/* line 3358 */
static FVal F_fn_447(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return GetAt(Get(P0->V[0], A.nodes_), Get(e_, A.to_));
}

/* line 3358 */
static FVal F_fn_448(const FCall& C)
{
	FVal T1;
	const FVal& n_ = C[0];
	return FVal(Is((T1 = n_, IsNil(T1) ? FVal() : Get(T1, A.kind_)), A.option_));
}

/* menuAt, line 3358 */
FVal F_menuAt(const FCall& C)
{
	FEnvPtr E1555 = NewEnv(nullptr, 1);
	E1555->V[0] = C[0];
	const FVal& id_ = C[1];
	FVal to_ = Send(Do(F_edgesFrom, {E1555->V[0], id_}), A.map_, {Fn(F_fn_447, E1555)});
	return ((LenN(to_) > 0.) ? Send(to_, A.every_, {Fn(F_fn_448, E1555)}) : FVal(false));
}

/* talkX, line 3366 */
FVal F_talkX(const FCall& C)
{
	const FVal& s_ = C[0];
	return FObjB().Spread(Do(F_ctxOf, {Get(s_, A.w_)})).Set(A.w_, Get(s_, A.w_)).Set(A.who_, Get(s_, A.who_)).Set(A.rng_, Get(s_, A.rng_)).End();
}

/* line 3401 */
static FVal F_fn_449(const FCall& C)
{
	const FVal& f_ = C[0];
	return FObjB().Spread(f_).End();
}

/* talkGo, line 3401 */
FVal F_talkGo(const FCall& C)
{
	const FVal& s_ = C[0];
	const FVal& edge_ = C[1];
	FVal t_ = FObjB().Spread(s_).Set(A.stack_, Send(Get(s_, A.stack_), A.map_, {Fn(F_fn_449, nullptr)})).Set(A.log_, FArrB().Spread(Get(s_, A.log_)).End()).Set(A.path_, FArrB().Spread(Get(s_, A.path_)).End()).Set(A.events_, FArrB().Spread(Get(s_, A.events_)).End()).Set(A.w_, Do(F_clone, {Get(s_, A.w_)})).Set(A.votes_, NewObj()).End();
	return Do(F_talkEnter, {t_, Get(edge_, A.to_)});
}

/* line 3412 */
static FVal F_fn_450(const FCall& C)
{
	const FVal& a_ = C[0];
	return Get(a_, A.absorbed_by_);
}

/* line 3412 */
static FVal F_fn_451(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return FVal(!Truthy(Send(P0->V[0], A.has_, {Get(a_, A.id_)})));
}

/* line 3412 */
static FVal F_fn_452(const FCall& C)
{
	const FVal& a_ = C[0];
	return Send(Rx(42), A.test_, {(Add((Add(Get(a_, A.id_), V(K[6]))), Get(a_, A.title_)))});
}

/* line 3412 */
static FVal F_fn_453(const FCall& C)
{
	const FVal& a_ = C[0];
	return Get(a_, A.absorbed_by_);
}

/* line 3412 */
static FVal F_fn_454(const FCall& C)
{
	const FVal& a_ = C[0];
	return Get(a_, A.cap_id_);
}

/* line 3412 */
static FVal F_fn_455(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& a_ = C[0];
	return (T1 = ((!Same(a_, P0->V[1])) ? Get(a_, A.cap_id_) : FVal(false)), Truthy(T1) ? FVal(!Truthy(Send(P0->V[0], A.has_, {Get(a_, A.id_)}))) : T1);
}

/* vitals, line 3412 */
FVal F_vitals(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	FEnvPtr E1598 = NewEnv(nullptr, 2);
	const FVal& w_ = C[0];
	const FVal& who_ = C[1];
	FVal p_ = Do(F_poolsOf, {w_, who_});
	E1598->V[0] = NewSet(Send(Send(p_, A.map_, {Fn(F_fn_450, E1598)}), A.filter_, {W.Boolean_}));
	FVal life_ = Send(p_, A.filter_, {Fn(F_fn_451, E1598)});
	E1598->V[1] = (T3 = (T2 = (T1 = Send(life_, A.find_, {Fn(F_fn_452, E1598)}), Truthy(T1) ? T1 : Send(life_, A.find_, {Fn(F_fn_453, E1598)})), Truthy(T2) ? T2 : Send(life_, A.find_, {Fn(F_fn_454, E1598)})), Truthy(T3) ? T3 : GetAt(life_, 0.));
	return Obj({{A.main_, (T4 = E1598->V[1], IsNil(T4) ? FVal() : Get(T4, A.id_))}, {A.second_, (T5 = Send(p_, A.find_, {Fn(F_fn_455, E1598)}), IsNil(T5) ? FVal() : Get(T5, A.id_))}, {A.shield_, (T6 = E1598->V[1], IsNil(T6) ? FVal() : Get(T6, A.absorbed_by_))}});
}

/* has, line 3414 */
static FVal F_has_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return (Truthy(k_) ? FVal(!IsUndef(GetAt(Get(P0->V[0], A.amounts_), k_))) : k_);
}

/* line 3414 */
static FVal F_fn_456(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& a_ = C[0];
	return (Is(Get(a_, A.kind_), A.pool_) ? (T1 = Call(P0->V[1], {Get(a_, A.id_)}), Truthy(T1) ? T1 : Call(P0->V[1], {Get(a_, A.cap_id_)})) : FVal(false));
}

/* line 3414 */
static FVal F_fn_457(const FCall& C)
{
	const FVal& a_ = C[0];
	return Send(Rx(42), A.test_, {(Add((Add(Get(a_, A.id_), V(K[6]))), Get(a_, A.title_)))});
}

/* line 3414 */
static FVal F_fn_458(const FCall& C)
{
	const FVal& a_ = C[0];
	return Get(a_, A.cap_id_);
}

/* lifeOf, line 3414 */
FVal F_lifeOf(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E1605 = NewEnv(nullptr, 2);
	E1605->V[0] = C[0];
	const FVal& level_ = C[1];
	E1605->V[1] = Fn(F_has_1, E1605);
	FVal p_ = Send(Do(F_all, {V(A.attribute_)}), A.filter_, {Fn(F_fn_456, E1605)});
	FVal a_ = (T2 = (T1 = Send(p_, A.find_, {Fn(F_fn_457, E1605)}), Truthy(T1) ? T1 : Send(p_, A.find_, {Fn(F_fn_458, E1605)})), Truthy(T2) ? T2 : GetAt(p_, 0.));
	FVal most_ = (Truthy(a_) ? (Truthy(Call(E1605->V[1], {Get(a_, A.cap_id_)})) ? Do(F_setAmount, {Get(E1605->V[0], A.id_), Get(a_, A.cap_id_), level_}) : Get(a_, A.maximum_)) : a_);
	return ((Truthy(a_) && Truthy(most_)) ? Obj({{A.now_, (T3 = GetAt(Get(E1605->V[0], A.amounts_), Get(a_, A.id_)), IsNil(T3) ? most_ : T3)}, {A.most_, most_}}) : Null);
}

/* line 3429 */
static FVal F_fn_459(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Do(F_fit, {x_, P0->V[0]});
}

/* line 3430 */
static FVal F_fn_460(const FCall& C)
{
	const FVal& p_ = C[0];
	return Get(p_, A.id_);
}

/* line 3431 */
static FVal F_fn_461(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal a_ = ItemAt(Q1, 0);
	FVal v_ = ItemAt(Q1, 1);
	return Arr({Do(F_likeAttr, {a_}), v_});
}

/* line 3431 */
static FVal F_fn_462(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal a_ = ItemAt(Q1, 0);
	return a_;
}

/* line 3433 */
static FVal F_fn_463(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), Get(P0->V[1], A.state_))));
}

/* fit, line 3428 */
FVal F_fit(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12;
	FEnvPtr E1648 = NewEnv(nullptr, 2);
	const FVal& t_ = C[0];
	E1648->V[0] = C[1];
	if (IsArr(t_))
	{
		return Send(t_, A.map_, {Fn(F_fn_459, E1648)});
	}
	if (!Truthy(Do(F_isObj, {t_})))
	{
		return t_;
	}
	if (IsArr(Get(t_, A.places_)))
	{
		(E1648->V[0] = Send(Get(t_, A.places_), A.map_, {Fn(F_fn_460, E1648)}));
	}
	E1648->V[1] = NewObj();
	for (FKeyIter Q1(t_); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			Put(E1648->V[1], k_, ((IsType(GetAt(t_, k_), A.string_) && Truthy(GetAt(P->FITS_, k_))) ? ((Is(k_, A.place_) && Truthy((T1 = E1648->V[0], IsNil(T1) ? FVal() : Send(T1, A.includes_, {GetAt(t_, k_)})))) ? GetAt(t_, k_) : (Call(GetAt(P->FITS_, k_), {GetAt(t_, k_)}))) : (Is(k_, A.amounts_) ? FromEntries(Send(Send(Entries(GetAt(t_, k_)), A.map_, {Fn(F_fn_461, E1648)}), A.filter_, {Fn(F_fn_462, E1648)})) : Do(F_fit, {GetAt(t_, k_), E1648->V[0]}))));
		}
	}
	if (((IsType(Get(E1648->V[1], A.track_), A.string_) && (Has(E1648->V[1], V(A.node_)))) && !Truthy((T2 = Do(F_rec, {V(A.track_), Get(E1648->V[1], A.track_)}), IsNil(T2) ? FVal() : (T3 = Get(T2, A.nodes_), IsNil(T3) ? FVal() : GetAt(T3, Get(E1648->V[1], A.node_)))))))
	{
		Put(E1648->V[1], A.node_, (T6 = GetAt(Keys((T5 = (T4 = Do(F_rec, {V(A.track_), Get(E1648->V[1], A.track_)}), IsNil(T4) ? FVal() : Get(T4, A.nodes_)), Truthy(T5) ? T5 : NewObj())), 0.), IsNil(T6) ? V(K[5]) : T6));
	}
	if (((IsType(Get(E1648->V[1], A.object_), A.string_) && (Has(E1648->V[1], V(A.state_)))) && !Truthy((T7 = Do(F_rec, {V(A.object_), Get(E1648->V[1], A.object_)}), IsNil(T7) ? FVal() : (T8 = Get(T7, A.states_), IsNil(T8) ? FVal() : Send(T8, A.some_, {Fn(F_fn_463, E1648)}))))))
	{
		Put(E1648->V[1], A.state_, (T12 = (T9 = Do(F_rec, {V(A.object_), Get(E1648->V[1], A.object_)}), IsNil(T9) ? FVal() : (T10 = Get(T9, A.states_), IsNil(T10) ? FVal() : (T11 = GetAt(T10, FVal(0.)), IsNil(T11) ? FVal() : Get(T11, A.id_)))), IsNil(T12) ? V(K[5]) : T12));
	}
	if (((Has(E1648->V[1], V(A.subject_))) && (!Same(Get(t_, A.event_), Get(E1648->V[1], A.event_)))))
	{
		(Del(E1648->V[1], A.subject_));
	}
	return E1648->V[1];
}

/* line 3404 */
static FVal F_fn_464(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& id_ = C[0];
	return FVal(!Truthy(Get(GetAt(Get(P0->V[0], A.owners_), id_), A.other_)));
}

/* people, line 3404 */
FVal F_people(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E1587 = NewEnv(nullptr, 1);
	E1587->V[0] = C[0];
	if (IsUndef(E1587->V[0])) E1587->V[0] = Get(P->S_, A.world_);
	return Send(Keys((T2 = (T1 = E1587->V[0], IsNil(T1) ? FVal() : Get(T1, A.owners_)), Truthy(T2) ? T2 : NewObj())), A.filter_, {Fn(F_fn_464, E1587)});
}

/* sharers, line 3406 */
FVal F_sharers(const FCall& C)
{
	FVal T1, T2;
	const FVal& w_ = C[0];
	const FVal& r_ = C[1];
	const FVal& who_ = C[2];
	return (Is((T2 = (T1 = r_, IsNil(T1) ? FVal() : Get(T1, A.holder_)), Truthy(T2) ? T2 : V(A.character_)), A.character_) ? Arr({who_}) : Do(F_uniq, {FArrB().Add(who_).Spread(Do(F_people, {w_})).End()}));
}

/* line 3407 */
static FVal F_fn_465(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((!Same(p_, P0->V[0])));
}

/* partner, line 3407 */
FVal F_partner(const FCall& C)
{
	FVal T1;
	FEnvPtr E1590 = NewEnv(nullptr, 1);
	E1590->V[0] = C[0];
	return (T1 = Send(Do(F_people, {}), A.find_, {Fn(F_fn_465, E1590)}), Truthy(T1) ? T1 : E1590->V[0]);
}

/* line 3409 */
static FVal F_fn_466(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& id_ = C[0];
	return (T1 = Get(GetAt(P0->V[1], id_), A.other_), Truthy(T1) ? FVal(LenN(Do(F_poolsOf, {P0->V[0], id_}))) : T1);
}

/* line 3409 */
static FVal F_fn_467(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& id_ = C[0];
	return Get(GetAt(P0->V[1], id_), A.other_);
}

/* line 3409 */
static FVal F_fn_468(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& id_ = C[0];
	return FVal((!Same(id_, Get(P0->V[0], A.who_))));
}

/* foeOf, line 3409 */
FVal F_foeOf(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	FEnvPtr E1592 = NewEnv(nullptr, 2);
	E1592->V[0] = C[0];
	E1592->V[1] = (T2 = (T1 = E1592->V[0], IsNil(T1) ? FVal() : Get(T1, A.owners_)), Truthy(T2) ? T2 : NewObj());
	FVal ids_ = Keys(E1592->V[1]);
	return (T5 = (T4 = (T3 = Send(ids_, A.find_, {Fn(F_fn_466, E1592)}), Truthy(T3) ? T3 : Send(ids_, A.find_, {Fn(F_fn_467, E1592)})), Truthy(T4) ? T4 : Send(ids_, A.find_, {Fn(F_fn_468, E1592)})), Truthy(T5) ? T5 : (T6 = E1592->V[0], IsNil(T6) ? FVal() : Get(T6, A.who_)));
}

/* line 3410 */
static FVal F_fn_469(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return (Is(Get(a_, A.kind_), A.pool_) ? Do(F_holds, {P0->V[0], P0->V[1], Get(a_, A.id_)}) : FVal(false));
}

/* poolsOf, line 3410 */
FVal F_poolsOf(const FCall& C)
{
	FEnvPtr E1596 = NewEnv(nullptr, 2);
	E1596->V[0] = C[0];
	E1596->V[1] = C[1];
	return Send(Do(F_all, {V(A.attribute_)}), A.filter_, {Fn(F_fn_469, E1596)});
}

/* line 3416 */
static FVal F_fn_470(const FCall& C)
{
	const FVal& c_ = C[0];
	return FVal(Is(Get(c_, A.role_), A.equipment_));
}

/* wearDef, line 3416 */
FVal F_wearDef(const FCall& C)
{
	return Send(Do(F_all, {V(A.container_)}), A.find_, {Fn(F_fn_470, nullptr)});
}

/* line 3418 */
static FVal F_fn_472(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return Send(P0->V[0], A.add_, {t_});
}

/* walk, line 3418 */
static FVal F_walk_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	if (IsArr(v_))
	{
		Send(v_, A.forEach_, {P0->V[1]});
	}
	else
	{
		if (Truthy(Do(F_isObj, {v_})))
		{
			if ((Truthy(Get(v_, A.type_)) && IsArr(Get(v_, A.tags_))))
			{
				Send(Get(v_, A.tags_), A.forEach_, {Fn(F_fn_472, P0)});
			}
			if ((IsType(Get(v_, A.on_), A.string_) && Truthy(Get(v_, A.op_))))
			{
				Send(P0->V[0], A.add_, {Get(v_, A.on_)});
			}
			for (FKeyIter Q1(v_); Q1.Next();)
			{
				FVal k_ = Q1.Value;
				{
					Call(P0->V[1], {GetAt(v_, k_)});
				}
			}
		}
	}
	return FVal();
}

/* line 3418 */
static FVal F_fn_471(const FCall& C)
{
	FEnvPtr E1613 = NewEnv(nullptr, 2);
	E1613->V[0] = NewSet(Arr({V(A.repeatable_)}));
	E1613->V[1] = Fn(F_walk_4, E1613);
	for (FIter Q1(Arr({V(A.action_), V(A.modifier_)})); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			Send(Do(F_all, {k_}), A.forEach_, {E1613->V[1]});
		}
	}
	return Send(FArrB().Spread(E1613->V[0]).End(), A.sort_, {});
}

/* stepTags, line 3418 */
FVal F_stepTags(const FCall& C)
{
	return Do(F_once, {V(A.steptags_), Fn(F_fn_471, nullptr)});
}

/* line 3419 */
static FVal F_fn_473(const FCall& C)
{
	const FVal& a_ = C[0];
	return FVal(Is(Get(a_, A.kind_), A.pool_));
}

/* mainPool, line 3419 */
FVal F_mainPool(const FCall& C)
{
	FVal T1, T2, T3;
	FVal w_ = C[0];
	if (IsUndef(w_)) w_ = Get(P->S_, A.world_);
	FVal who_ = C[1];
	if (IsUndef(who_)) who_ = (T1 = w_, IsNil(T1) ? FVal() : Get(T1, A.who_));
	return (T2 = Get(Do(F_vitals, {w_, who_}), A.main_), Truthy(T2) ? T2 : (T3 = Send(Do(F_all, {V(A.attribute_)}), A.find_, {Fn(F_fn_473, nullptr)}), IsNil(T3) ? FVal() : Get(T3, A.id_)));
}

/* line 3421 */
static FVal F_fn_474(const FCall& C)
{
	const FVal& a_ = C[0];
	return Get(a_, A.cap_id_);
}

/* line 3421 */
static FVal F_fn_475(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return ((!Is(Get(a_, A.kind_), A.pool_) && !Truthy(Send(P0->V[2], A.has_, {Get(a_, A.id_)}))) ? Do(F_holds, {P0->V[0], P0->V[1], Get(a_, A.id_)}) : FVal(false));
}

/* line 3421 */
static FVal F_fn_476(const FCall& C)
{
	const FVal& a_ = C[0];
	return Get(a_, A.id_);
}

/* valuesOf, line 3421 */
FVal F_valuesOf(const FCall& C)
{
	FEnvPtr E1621 = NewEnv(nullptr, 3);
	E1621->V[0] = C[0];
	E1621->V[1] = C[1];
	FVal n_ = C[2];
	if (IsUndef(n_)) n_ = FVal(6.);
	E1621->V[2] = NewSet(Send(Send(Do(F_all, {V(A.attribute_)}), A.map_, {Fn(F_fn_474, E1621)}), A.filter_, {W.Boolean_}));
	return Send(Send(Send(Do(F_all, {V(A.attribute_)}), A.filter_, {Fn(F_fn_475, E1621)}), A.slice_, {FVal(0.), n_}), A.map_, {Fn(F_fn_476, E1621)});
}

/* like, line 3423 */
FVal F_like(const FCall& C)
{
	FVal T1, T2;
	const FVal& kind_ = C[0];
	FVal id_ = C[1];
	if (IsUndef(id_)) id_ = V(K[5]);
	return (Truthy(Do(F_rec, {kind_, id_})) ? id_ : (T2 = (T1 = GetAt(Do(F_all, {kind_}), FVal(0.)), IsNil(T1) ? FVal() : Get(T1, A.id_)), IsNil(T2) ? V(K[5]) : T2));
}

/* line 3424 */
static FVal F_fn_477(const FCall& C)
{
	const FVal& a_ = C[0];
	return Get(a_, A.cap_id_);
}

/* line 3424 */
static FVal F_fn_478(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return (Truthy(P0->V[1]) ? FVal(Is(Get(a_, A.kind_), A.pool_)) : (Truthy(P0->V[2]) ? Send(P0->V[0], A.has_, {Get(a_, A.id_)}) : FVal(((!Is(Get(a_, A.kind_), A.pool_) && !Truthy(Send(P0->V[0], A.has_, {Get(a_, A.id_)}))) && !Truthy(Get(a_, A.formula_))))));
}

/* likeAttr, line 3424 */
FVal F_likeAttr(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E1626 = NewEnv(nullptr, 3);
	const FVal& id_ = C[0];
	if (Truthy(Do(F_rec, {V(A.attribute_), id_})))
	{
		return id_;
	}
	E1626->V[0] = NewSet(Send(Send(Do(F_all, {V(A.attribute_)}), A.map_, {Fn(F_fn_477, E1626)}), A.filter_, {W.Boolean_}));
	E1626->V[1] = Send(Arr({V(A.health_), V(A.energy_), V(A.ward_), V(A.pressure_), V(A.fame_)}), A.includes_, {id_});
	E1626->V[2] = Send(Rx(43), A.test_, {id_});
	return (T3 = (T2 = (T1 = Send(Do(F_all, {V(A.attribute_)}), A.find_, {Fn(F_fn_478, E1626)}), Truthy(T1) ? T1 : GetAt(Do(F_all, {V(A.attribute_)}), 0.)), IsNil(T2) ? FVal() : Get(T2, A.id_)), IsNil(T3) ? V(K[5]) : T3);
}

/* line 3425 */
static FVal F_fn_479(const FCall& C)
{
	FVal T1;
	const FVal& i_ = C[0];
	return (T1 = Get(i_, A.tags_), IsNil(T1) ? FVal() : Send(T1, A.includes_, {V(A.currency_)}));
}

/* line 3425 */
static FVal F_fn_480(const FCall& C)
{
	FVal T1, T2;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num((T1 = Get(b_, A.max_stack_), Truthy(T1) ? T1 : FVal(1.))) - Num((T2 = Get(a_, A.max_stack_), Truthy(T2) ? T2 : FVal(1.)))));
}

/* money, line 3425 */
FVal F_money(const FCall& C)
{
	FVal T1, T2, T3;
	return (Truthy(Do(F_rec, {V(A.item_), V(A.coin_)})) ? V(A.coin_) : (T3 = (T2 = (T1 = Send(Do(F_all, {V(A.item_)}), A.find_, {Fn(F_fn_479, nullptr)}), Truthy(T1) ? T1 : GetAt(Send(Do(F_all, {V(A.item_)}), A.sort_, {Fn(F_fn_480, nullptr)}), 0.)), IsNil(T2) ? FVal() : Get(T2, A.id_)), IsNil(T3) ? V(K[5]) : T3));
}

/* item, line 3426 */
static FVal F_item_1(const FCall& C)
{
	const FVal& v_ = C[0];
	return (Is(v_, A.coin_) ? Do(F_money, {}) : Do(F_like, {V(A.item_), v_}));
}

/* effect, line 3426 */
static FVal F_effect_1(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_like, {V(A.effect_), v_});
}

/* loot, line 3426 */
static FVal F_loot_1(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_like, {V(A.loot_), v_});
}

/* dialogue, line 3426 */
static FVal F_dialogue_1(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_like, {V(A.dialogue_), v_});
}

/* quest, line 3426 */
static FVal F_quest_1(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_like, {V(A.quest_), v_});
}

/* track, line 3426 */
static FVal F_track_1(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_like, {V(A.track_), v_});
}

/* fact, line 3426 */
static FVal F_fact_1(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_like, {V(A.fact_), v_});
}

/* event, line 3426 */
static FVal F_event_1(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_like, {V(A.event_), v_});
}

/* group, line 3426 */
static FVal F_group_3(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_like, {V(A.group_), v_});
}

/* object, line 3426 */
static FVal F_object_1(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_like, {V(A.object_), v_});
}

/* set, line 3426 */
static FVal F_set_2(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_like, {V(A.set_), v_});
}

/* makes, line 3426 */
static FVal F_makes_1(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_like, {V(A.item_), v_});
}

/* line 3426 */
static FVal F_fn_481(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(GetAt(p_, 0.), P0->V[0])));
}

/* place, line 3426 */
static FVal F_place_1(const FCall& C)
{
	FEnvPtr E1644 = NewEnv(nullptr, 1);
	E1644->V[0] = C[0];
	return (Truthy(Send(Do(F_placeList, {}), A.some_, {Fn(F_fn_481, E1644)})) ? E1644->V[0] : Do(F_firstPlace, {}));
}

/* who, line 3426 */
static FVal F_who_2(const FCall& C)
{
	FVal T1, T2;
	const FVal& v_ = C[0];
	return (Truthy((T1 = Get(P->S_, A.world_), IsNil(T1) ? FVal() : GetAt(Get(T1, A.owners_), v_))) ? v_ : (T2 = GetAt(Do(F_people, {}), 0.), IsNil(T2) ? V(K[5]) : T2));
}

/* station, line 3426 */
static FVal F_station_1(const FCall& C)
{
	FVal T1;
	const FVal& v_ = C[0];
	FVal used_ = Do(F_stationList, {});
	return (Truthy(Send(used_, A.includes_, {v_})) ? v_ : (T1 = GetAt(used_, 0.), Truthy(T1) ? T1 : v_));
}

/* firstGoal, line 3438 */
FVal F_firstGoal(const FCall& C)
{
	const FVal& event_ = C[0];
	const FVal& subject_ = C[1];
	return (Truthy(LenN(Do(F_all, {V(A.event_)}))) ? Do(F_fit, {FObjB().Set(A.event_, event_).Spread((Truthy(subject_) ? Obj({{A.subject_, subject_}}) : NewObj())).End()}) : (Truthy(LenN(Do(F_all, {V(A.item_)}))) ? Obj({{A.done_when_, Obj({{A.ask_, V(A.item_count_)}, {A.item_, Do(F_money, {})}, {A.at_least_, FVal(1.)}})}}) : Obj({{A.when_over_, V(A.done_)}, {A.seconds_, FVal(60.)}})));
}

/* placeName, line 3440 */
FVal F_placeName(const FCall& C)
{
	FVal T1, T2;
	const FVal& p_ = C[0];
	return (T2 = (T1 = Do(F_rec, {V(A.place_), p_}), IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : Do(F_title, {(Truthy(p_) ? p_ : V(K[5]))}));
}

/* line 3441 */
static FVal F_fn_483(const FCall& C)
{
	const FVal& p_ = C[0];
	return Get(p_, A.id_);
}

/* line 3441 */
static FVal F_fn_484(const FCall& C)
{
	const FVal& id_ = C[0];
	return Arr({id_, Do(F_placeName, {id_})});
}

/* line 3441 */
static FVal F_fn_485(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return Send(GetAt(a_, 1.), A.localeCompare_, {GetAt(b_, 1.)});
}

/* line 3441 */
static FVal F_fn_482(const FCall& C)
{
	FVal used_ = NewSet(Send(Do(F_all, {V(A.place_)}), A.map_, {Fn(F_fn_483, nullptr)}));
	for (FIter Q1(Do(F_allRefs, {})); Q1.Next();)
	{
		FVal x_ = Q1.Value;
		{
			if ((Is(Get(Get(x_, A.to_), A.kind_), A.place_) && Truthy(Get(Get(x_, A.to_), A.id_))))
			{
				Send(used_, A.add_, {Get(Get(x_, A.to_), A.id_)});
			}
		}
	}
	return Send(Send(FArrB().Spread(used_).End(), A.map_, {Fn(F_fn_484, nullptr)}), A.sort_, {Fn(F_fn_485, nullptr)});
}

/* placeList, line 3441 */
FVal F_placeList(const FCall& C)
{
	return Do(F_once, {V(A.places_), Fn(F_fn_482, nullptr)});
}

/* line 3443 */
static FVal F_fn_486(const FCall& C)
{
	const FVal& r_ = C[0];
	return Get(r_, A.station_);
}

/* stationList, line 3443 */
FVal F_stationList(const FCall& C)
{
	return Send(Do(F_uniq, {Send(Send(Do(F_all, {V(A.recipe_)}), A.map_, {Fn(F_fn_486, nullptr)}), A.filter_, {W.Boolean_})}), A.sort_, {});
}

/* firstPlace, line 3444 */
FVal F_firstPlace(const FCall& C)
{
	FVal T1, T2;
	return (T2 = (T1 = GetAt(Do(F_placeList, {}), FVal(0.)), IsNil(T1) ? FVal() : GetAt(T1, FVal(0.))), Truthy(T2) ? T2 : V(A.somewhere_));
}

/* line 3446 */
static FVal F_fn_489(const FCall& C)
{
	const FVal& g_ = C[0];
	return Get(g_, A.label_);
}

/* line 3446 */
static FVal F_fn_488(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return Send((T1 = Get(e_, A.gives_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_489, P0)});
}

/* walk, line 3446 */
static FVal F_walk_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	if (IsArr(v_))
	{
		Send(v_, A.forEach_, {P0->V[1]});
	}
	else
	{
		if (Truthy(Do(F_isObj, {v_})))
		{
			if ((Is(Get(v_, A.ask_), A.effect_labels_) && Truthy(Get(v_, A.label_))))
			{
				Send(P0->V[0], A.add_, {Get(v_, A.label_)});
			}
			for (FKeyIter Q1(v_); Q1.Next();)
			{
				FVal k_ = Q1.Value;
				{
					Call(P0->V[1], {GetAt(v_, k_)});
				}
			}
		}
	}
	return FVal();
}

/* line 3446 */
static FVal F_fn_487(const FCall& C)
{
	FEnvPtr E1667 = NewEnv(nullptr, 2);
	E1667->V[0] = NewSet(Send(Send(Do(F_all, {V(A.effect_)}), A.flatMap_, {Fn(F_fn_488, E1667)}), A.filter_, {W.Boolean_}));
	E1667->V[1] = Fn(F_walk_5, E1667);
	for (FIter Q1(Arr({V(A.effect_), V(A.use_), V(A.rule_)})); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			Send(Do(F_all, {k_}), A.forEach_, {E1667->V[1]});
		}
	}
	return Send(FArrB().Spread(E1667->V[0]).End(), A.sort_, {});
}

/* labelList, line 3446 */
FVal F_labelList(const FCall& C)
{
	return Do(F_once, {V(A.labels_), Fn(F_fn_487, nullptr)});
}

/* at, line 3528 */
static FVal F_at_4(const FCall& C)
{
	FVal T1, T2;
	const FVal& a_ = C[0];
	return (T2 = (T1 = Do(F_rec, {V(A.attribute_), a_}), IsNil(T1) ? FVal() : Send(Get(T1, A.title_), A.toLowerCase_, {})), Truthy(T2) ? T2 : Do(F_words, {(Truthy(a_) ? a_ : V(K[1477]))}));
}

/* line 3530 */
static FVal F_fn_490(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& c_ = C[0];
	FVal n_ = (IsType(Get(c_, A.amount_), A.number_) ? Get(c_, A.amount_) : Null);
	FVal dr_ = (T1 = Get(c_, A.amount_), IsNil(T1) ? FVal() : Get(T1, A.random_));
	if (((Truthy(dr_) && (Lt(GetAt(dr_, 0.), 0.))) && (Le(GetAt(dr_, 1.), 0.))))
	{
		return Cat({V(K[1598]), Do(F_fmt, {FVal((-Num(GetAt(dr_, 1.))))}), V(K[1212]), Do(F_fmt, {FVal((-Num(GetAt(dr_, 0.))))}), V(K[6]), Call(P0->V[0], {Get(c_, A.attribute_)})});
	}
	return Cat({(!IsNil(n_) ? (T2 = ((Lt(n_, 0.)) ? V(K[1598]) : V(K[1599])), Add(T2, Do(F_fmt, {FVal(FMath::Abs(Num(n_)))}))) : V(A.changes_)), V(K[6]), Call(P0->V[0], {Get(c_, A.attribute_)}), (IsNil(n_) ? (Add(V(K[1600]), Do(F_amountText, {Get(c_, A.amount_)}))) : V(K[5])), (!IsNil(Get(c_, A.not_below_)) ? Cat({V(K[1601]), Do(F_fmt, {Get(c_, A.not_below_)}), V(K[192])}) : V(K[5]))});
}

/* line 3531 */
static FVal F_fn_491(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	FVal a_ = Get(c_, A.amount_);
	return (IsType(a_, A.number_) ? (Is(Get(c_, A.op_), A.multiply_) ? Cat({V(K[1602]), Call(P0->V[0], {Get(c_, A.attribute_)}), V(K[1600]), Do(F_fmt, {a_})}) : (Is(Get(c_, A.op_), A.percent_) ? Cat({((Lt(a_, 0.)) ? V(A.lowers_) : V(A.raises_)), V(K[6]), Call(P0->V[0], {Get(c_, A.attribute_)}), V(K[1600]), Do(F_pct, {FVal(FMath::Abs(Num(a_)))})}) : (Is(Get(c_, A.op_), A.set_) ? Cat({V(K[1603]), Call(P0->V[0], {Get(c_, A.attribute_)}), V(K[1212]), Do(F_fmt, {a_})}) : Cat({((Lt(a_, 0.)) ? V(A.lowers_) : V(A.raises_)), V(K[6]), Call(P0->V[0], {Get(c_, A.attribute_)}), V(K[1600]), Do(F_fmt, {FVal(FMath::Abs(Num(a_)))})})))) : Cat({V(K[1604]), Call(P0->V[0], {Get(c_, A.attribute_)}), V(K[1600]), Do(F_amountText, {a_})}));
}

/* line 3534 */
static FVal F_fn_492(const FCall& C)
{
	const FVal& g_ = C[0];
	return Get(g_, A.label_);
}

/* line 3534 */
static FVal F_fn_493(const FCall& C)
{
	const FVal& g_ = C[0];
	return Get(g_, A.label_);
}

/* line 3539 */
static FVal F_fn_494(const FCall& C)
{
	FVal T1;
	const FVal& p_ = C[0];
	return (T1 = Send(GetAt(p_, 0.), A.toUpperCase_, {}), Add(T1, Send(p_, A.slice_, {FVal(1.)})));
}

/* effectSay, line 3527 */
FVal F_effectSay(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16;
	FEnvPtr E1724 = NewEnv(nullptr, 1);
	const FVal& e_ = C[0];
	FVal parts_ = NewArr();
	E1724->V[0] = Fn(F_at_4, E1724);
	FVal life_ = (Is(Get(e_, A.lifetime_), A.timed_) ? Cat({V(K[1596]), (IsType(Get(e_, A.seconds_), A.number_) ? Do(F_timeText, {Get(e_, A.seconds_)}) : (Add(Do(F_amountText, {Get(e_, A.seconds_)}), V(K[1550]))))}) : (Is(Get(e_, A.lifetime_), A.endless_) ? V(K[1597]) : V(K[5])));
	FVal tick_ = Send(Send((T1 = Get(e_, A.on_tick_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_490, E1724)}), A.join_, {V(K[213])});
	FVal act_ = Send(Send((T2 = Get(e_, A.while_active_), Truthy(T2) ? T2 : NewArr()), A.map_, {Fn(F_fn_491, E1724)}), A.join_, {V(K[213])});
	if (Truthy(tick_))
	{
		Send(parts_, A.push_, {(Truthy(Get(e_, A.period_)) ? Cat({life_, V(K[1605]), ((Same(Get(e_, A.period_), FVal(1.))) ? V(A.second_) : Do(F_timeText, {Get(e_, A.period_)})), V(K[1606]), tick_}) : Cat({((Is(Get(e_, A.lifetime_), A.instant_) || !Truthy(Get(e_, A.lifetime_))) ? V(K[1607]) : (Add(life_, V(K[1608])))), V(K[6]), tick_}))});
	}
	if (Truthy(act_))
	{
		Send(parts_, A.push_, {Cat({(Truthy(tick_) ? V(K[1609]) : (Add(life_, V(K[1610])))), V(K[6]), act_})});
	}
	FVal labels_ = Send(Send((T3 = Get(e_, A.gives_), Truthy(T3) ? T3 : NewArr()), A.filter_, {Fn(F_fn_492, E1724)}), A.map_, {Fn(F_fn_493, E1724)});
	if (Truthy(LenN(labels_)))
	{
		Send(parts_, A.push_, {Cat({((Truthy(tick_) || Truthy(act_)) ? V(K[1611]) : (Add(life_, V(K[1612])))), V(K[1613]), Send(labels_, A.join_, {V(K[213])})})});
	}
	for (FIter Q1((T4 = Get(e_, A.alters_), Truthy(T4) ? T4 : NewArr())); Q1.Next();)
	{
		FVal g_ = Q1.Value;
		{
			Send(parts_, A.push_, {Cat({(((Truthy(tick_) || Truthy(act_)) || Truthy(LenN(labels_))) ? V(A.It_) : (Add(life_, V(K[1610])))), V(K[6]), ((!IsNil(Get(g_, A.times_)) || !IsNil(Get(g_, A.plus_))) ? Cat({V(K[1614]), (T5 = Get(g_, A.on_), Truthy(T5) ? T5 : V(A.loss_)), V(K[1542]), Call(E1724->V[0], {Get(g_, A.attribute_)})}) : Cat({V(K[1615]), (T6 = Get(g_, A.on_), Truthy(T6) ? T6 : V(A.loss_)), V(K[1542]), Call(E1724->V[0], {Get(g_, A.attribute_)})}))})});
		}
	}
	for (FIter Q2((T8 = (T7 = Get(e_, A.reacts_), IsNil(T7) ? FVal() : Get(T7, A.removes_)), Truthy(T8) ? T8 : NewArr())); Q2.Next();)
	{
		FVal r_ = Q2.Value;
		{
			Send(parts_, A.push_, {Cat({V(K[1616]), (Truthy(Get(r_, A.count_)) ? (Add(Do(F_fmt, {Get(r_, A.count_)}), V(K[6]))) : V(K[1617])), Send(Send((T10 = (T9 = Get(r_, A.tags_), IsNil(T9) ? FVal() : Get(T9, A.any_)), Truthy(T10) ? T10 : NewArr()), A.map_, {P->words_}), A.join_, {V(K[1540])}), V(K[1618]), ((Same(Get(r_, A.count_), FVal(1.))) ? V(K[5]) : V(A.s_))})});
		}
	}
	FVal st_ = (T11 = Get(e_, A.stacking_), Truthy(T11) ? T11 : NewObj());
	if (Truthy(Get(st_, A.by_)))
	{
		Send(parts_, A.push_, {((Gt((T12 = Get(st_, A.max_), Truthy(T12) ? T12 : FVal(1.)), 1.)) ? Cat({V(K[1619]), Get(st_, A.max_), V(K[6]), (Is(Get(st_, A.by_), A.source_) ? V(K[1620]) : V(A.stacks_))}) : V(K[1621]))});
	}
	if ((Is(Get(st_, A.again_), A.extend_) && Truthy(Get(st_, A.extend_to_))))
	{
		Send(parts_, A.push_, {Cat({V(K[1622]), Do(F_timeText, {Get(st_, A.extend_to_)})})});
	}
	for (FIter Q3((T13 = Get(e_, A.starts_), Truthy(T13) ? T13 : NewArr())); Q3.Next();)
	{
		FVal s_ = Q3.Value;
		{
			Send(parts_, A.push_, {Cat({V(K[1623]), (T14 = GetAt(Obj({{A.applied_, V(K[1624])}, {A.removed_, V(K[1625])}, {A.over_, V(K[1626])}, {A.ended_, V(K[1627])}, {A.altered_, V(K[1628])}, {A.ticked_, V(K[1629])}}), Get(s_, A.on_)), Truthy(T14) ? T14 : Get(s_, A.on_)), V(K[1465]), (T16 = (T15 = Do(F_rec, {V(A.effect_), Get(s_, A.effect_)}), IsNil(T15) ? FVal() : Get(T15, A.title_)), Truthy(T16) ? T16 : Get(s_, A.effect_)), V(K[1630]), (Is(Get(s_, A.whom_), A.striker_) ? V(K[1631]) : V(K[5]))})});
		}
	}
	return (Truthy(LenN(parts_)) ? (Add(Send(Send(parts_, A.map_, {Fn(F_fn_494, E1724)}), A.join_, {V(K[1632])}), V(K[10]))) : V(K[1633]));
}

/* line 3604 */
static FVal F_fn_496(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return (Is(Get(a_, A.do_), A.loot_roll_) ? Do(F_lootLoop, {P0->V[0], Get(a_, A.loot_), P0->V[1]}) : FVal(false));
}

/* line 3604 */
static FVal F_fn_495(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return Send((T1 = Get(e_, A.reward_), Truthy(T1) ? T1 : NewArr()), A.some_, {Fn(F_fn_496, P0)});
}

/* lootLoop, line 3604 */
FVal F_lootLoop(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E1773 = NewEnv(nullptr, 2);
	E1773->V[0] = C[0];
	const FVal& at_ = C[1];
	E1773->V[1] = C[2];
	if (IsUndef(E1773->V[1])) E1773->V[1] = NewSet(FVal());
	if ((Same(at_, E1773->V[0])))
	{
		return FVal(true);
	}
	if (Truthy(Send(E1773->V[1], A.has_, {at_})))
	{
		return FVal(false);
	}
	Send(E1773->V[1], A.add_, {at_});
	return Send((T2 = (T1 = Do(F_rec, {V(A.loot_), at_}), IsNil(T1) ? FVal() : Get(T1, A.entries_)), Truthy(T2) ? T2 : NewArr()), A.some_, {Fn(F_fn_495, E1773)});
}

/* bad, line 3622 */
static FVal F_bad_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& path_ = C[0];
	const FVal& msg_ = C[1];
	const FVal& level_ = C[2];
	return Send(P0->V[1], A.push_, {Obj({{A.path_, path_}, {A.msg_, msg_}, {A.level_, level_}})});
}

/* line 3622 */
static FVal F_fn_497(const FCall& C)
{
	const FVal& n_ = C[0];
	return FVal(Is(Get(n_, A.kind_), A.start_));
}

/* line 3623 */
static FVal F_fn_498(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((Same(Get(e_, A.from_), P0->V[0])));
}

/* outs, line 3623 */
static FVal F_outs_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E1800 = NewEnv(P0, 1);
	E1800->V[0] = C[0];
	return Send(Get(P0->V[0], A.edges_), A.filter_, {Fn(F_fn_498, E1800)});
}

/* line 3625 */
static FVal F_fn_499(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Call(P0->V[5], {Get(e_, A.to_)});
}

/* walk, line 3625 */
static FVal F_walk_6(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& id_ = C[0];
	if ((Truthy(Send(P0->V[4], A.has_, {id_})) || !Truthy(GetAt(P0->V[2], id_))))
	{
		return FVal();
	}
	Send(P0->V[4], A.add_, {id_});
	Send(Call(P0->V[3], {id_}), A.forEach_, {Fn(F_fn_499, P0)});
	if (Truthy(Get(GetAt(P0->V[2], id_), A.late_)))
	{
		Call(P0->V[5], {Get(GetAt(P0->V[2], id_), A.late_)});
	}
	return FVal();
}

/* line 3626 */
static FVal F_fn_500(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return Call(P0->V[5], {Get(s_, A.id_)});
}

/* line 3626 */
static FVal F_fn_501(const FCall& C)
{
	const FVal& n_ = C[0];
	return Get(n_, A.used_as_);
}

/* line 3626 */
static FVal F_fn_502(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return Call(P0->V[5], {Get(n_, A.id_)});
}

/* line 3628 */
static FVal F_fn_503(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	return FVal(Is((T1 = Get(e_, A.way_), Truthy(T1) ? T1 : V(A.next_)), A.next_));
}

/* line 3631 */
static FVal F_fn_504(const FCall& C)
{
	const FVal& t_ = C[0];
	return (Is(Get(t_, A.slot_), A.line_) ? Send(Get(t_, A.text_), A.trim_, {}) : FVal(false));
}

/* line 3631 */
static FVal F_fn_505(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FVal(Is((T1 = GetAt(P0->V[2], Get(e_, A.to_)), IsNil(T1) ? FVal() : Get(T1, A.kind_)), A.option_));
}

/* line 3632 */
static FVal F_fn_506(const FCall& C)
{
	const FVal& t_ = C[0];
	return (Is(Get(t_, A.slot_), A.button_) ? Send(Get(t_, A.text_), A.trim_, {}) : FVal(false));
}

/* line 3633 */
static FVal F_fn_507(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FVal(Is((T1 = GetAt(P0->V[2], Get(e_, A.to_)), IsNil(T1) ? FVal() : Get(T1, A.kind_)), A.option_));
}

/* line 3633 */
static FVal F_fn_508(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FVal(!Is((T1 = GetAt(P0->V[2], Get(e_, A.to_)), IsNil(T1) ? FVal() : Get(T1, A.kind_)), A.option_));
}

/* line 3634 */
static FVal F_fn_509(const FCall& C)
{
	const FVal& e_ = C[0];
	return Get(e_, A.only_when_);
}

/* line 3635 */
static FVal F_fn_510(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FVal(Is((T1 = GetAt(P0->V[2], Get(e_, A.to_)), IsNil(T1) ? FVal() : Get(T1, A.kind_)), A.option_));
}

/* line 3635 */
static FVal F_fn_511(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FVal((Is(Get(e_, A.way_), A.refused_) && Is((T1 = GetAt(P0->V[2], Get(e_, A.to_)), IsNil(T1) ? FVal() : Get(T1, A.kind_)), A.option_)));
}

/* line 3636 */
static FVal F_fn_512(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(Is(Get(e_, A.way_), A.refused_));
}

/* line 3637 */
static FVal F_fn_513(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FVal(Is((T1 = GetAt(P0->V[2], Get(e_, A.to_)), IsNil(T1) ? FVal() : Get(T1, A.kind_)), A.option_));
}

/* line 3639 */
static FVal F_fn_514(const FCall& C)
{
	const FVal& a_ = C[0];
	return FVal(Is(Get(a_, A.do_), A.dialogue_start_));
}

/* line 3641 */
static FVal F_fn_515(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(Is(Get(e_, A.way_), A.refused_));
}

/* line 3641 */
static FVal F_fn_516(const FCall& C)
{
	const FVal& a_ = C[0];
	return Send(Arr({V(A.item_take_), V(A.item_give_)}), A.includes_, {Get(a_, A.do_)});
}

/* talkIssues, line 3621 */
FVal F_talkIssues(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	FEnvPtr E1797 = NewEnv(nullptr, 6);
	E1797->V[0] = C[0];
	E1797->V[1] = NewArr();
	E1797->V[2] = Get(E1797->V[0], A.nodes_);
	FVal bad_ = Fn(F_bad_1, E1797);
	FVal starts_ = Send(Values(E1797->V[2]), A.filter_, {Fn(F_fn_497, E1797)});
	E1797->V[3] = Fn(F_outs_1, E1797);
	for (FIter Q1(Send(Get(E1797->V[0], A.edges_), A.entries_, {})); Q1.Next();)
	{
		const FVal Q2 = AsList(Q1.Value);
		FVal i_ = ItemAt(Q2, 0);
		FVal e_ = ItemAt(Q2, 1);
		{
			if ((!Truthy(GetAt(E1797->V[2], Get(e_, A.from_))) || !Truthy(GetAt(E1797->V[2], Get(e_, A.to_)))))
			{
				Call(bad_, {Cat({V(K[1634]), i_}), V(K[1635])});
			}
		}
	}
	E1797->V[4] = NewSet(FVal());
	E1797->V[5] = Fn(F_walk_6, E1797);
	Send(starts_, A.forEach_, {Fn(F_fn_500, E1797)});
	Send(Send(Values(E1797->V[2]), A.filter_, {Fn(F_fn_501, E1797)}), A.forEach_, {Fn(F_fn_502, E1797)});
	for (FIter Q3(Values(E1797->V[2])); Q3.Next();)
	{
		FVal n_ = Q3.Value;
		FVal p_ = (Add(V(K[1636]), Get(n_, A.id_)));
		FVal name_ = Send(Get(GetAt(P->NODE_, Get(n_, A.kind_)), A.label_), A.toLowerCase_, {});
		FVal all__ = Call(E1797->V[3], {Get(n_, A.id_)});
		FVal next_ = Send(all__, A.filter_, {Fn(F_fn_503, E1797)});
		if ((Truthy(LenN(starts_)) && !Truthy(Send(E1797->V[4], A.has_, {Get(n_, A.id_)}))))
		{
			Call(bad_, {p_, Cat({V(K[1637]), name_, V(K[10])}), V(A.warning_)});
		}
		if (((!Is(Get(n_, A.kind_), A.end_) && !Truthy(LenN(next_))) && !Truthy(Get(n_, A.used_as_))))
		{
			Call(bad_, {p_, Cat({V(K[1638]), name_, V(K[1639])})});
		}
		if (((Is(Get(n_, A.kind_), A.line_) && !Truthy(Send((T1 = Get(n_, A.texts_), Truthy(T1) ? T1 : NewArr()), A.some_, {Fn(F_fn_504, E1797)}))) && !Truthy(Send(next_, A.some_, {Fn(F_fn_505, E1797)}))))
		{
			Call(bad_, {p_, V(K[1640])});
		}
		if ((Is(Get(n_, A.kind_), A.option_) && !Truthy(Send((T2 = Get(n_, A.texts_), Truthy(T2) ? T2 : NewArr()), A.some_, {Fn(F_fn_506, E1797)}))))
		{
			Call(bad_, {p_, V(K[1641])});
		}
		if ((((LenN(next_) > 1.) && Truthy(Send(next_, A.some_, {Fn(F_fn_507, E1797)}))) && Truthy(Send(next_, A.some_, {Fn(F_fn_508, E1797)}))))
		{
			Call(bad_, {p_, V(K[1642])});
		}
		if (((Is(Get(n_, A.kind_), A.check_) && Truthy(LenN(next_))) && Truthy(Send(next_, A.every_, {Fn(F_fn_509, E1797)}))))
		{
			Call(bad_, {p_, V(K[1643])});
		}
		if (((Is(Get(n_, A.kind_), A.check_) && Truthy(Send(next_, A.some_, {Fn(F_fn_510, E1797)}))) || Truthy(Send(all__, A.some_, {Fn(F_fn_511, E1797)}))))
		{
			Call(bad_, {p_, Cat({V(K[1644]), name_, V(K[1645])})});
		}
		if ((Is(Get(n_, A.kind_), A.roll_) && !Truthy(Send(all__, A.some_, {Fn(F_fn_512, E1797)}))))
		{
			Call(bad_, {p_, V(K[1646]), V(A.warning_)});
		}
		if ((((Is(Get(n_, A.kind_), A.line_) && Truthy(Get(n_, A.seconds_))) && !Truthy(Get(n_, A.late_))) && Truthy(Send(next_, A.some_, {Fn(F_fn_513, E1797)}))))
		{
			Call(bad_, {(Add(p_, V(K[1647]))), V(K[1648]), V(A.warning_)});
		}
		if (((Truthy(Get(n_, A.next_dialogue_)) && Truthy(Do(F_rec, {V(A.dialogue_), Get(n_, A.next_dialogue_)}))) && !Truthy(Do(F_entryOf, {Do(F_rec, {V(A.dialogue_), Get(n_, A.next_dialogue_)})}))))
		{
			Call(bad_, {(Add(p_, V(K[1649]))), V(K[1650])});
		}
		if ((Is(Get(n_, A.kind_), A.step_) && Truthy(Send((T3 = Get(n_, A.actions_), Truthy(T3) ? T3 : NewArr()), A.some_, {Fn(F_fn_514, E1797)}))))
		{
			Call(bad_, {p_, V(K[1651])});
		}
		if ((Is(Get(n_, A.kind_), A.step_) && !Truthy(LenN((T4 = Get(n_, A.actions_), Truthy(T4) ? T4 : NewArr())))))
		{
			Call(bad_, {p_, V(K[1652])});
		}
		if (((Is(Get(n_, A.kind_), A.step_) && !Truthy(Send(all__, A.some_, {Fn(F_fn_515, E1797)}))) && Truthy(Send((T5 = Get(n_, A.actions_), Truthy(T5) ? T5 : NewArr()), A.some_, {Fn(F_fn_516, E1797)}))))
		{
			Call(bad_, {p_, V(K[1653]), V(A.warning_)});
		}
		if (((Is(Get(n_, A.kind_), A.line_) && Truthy(Get(n_, A.speaker_))) && !Truthy((T6 = Get(E1797->V[0], A.speakers_), IsNil(T6) ? FVal() : GetAt(T6, Get(n_, A.speaker_))))))
		{
			Call(bad_, {(Add(p_, V(K[1654]))), Cat({V(K[1655]), Get(n_, A.speaker_), V(K[1656])})});
		}
		for (FIter Q4(Send((T7 = Get(n_, A.texts_), Truthy(T7) ? T7 : NewArr()), A.entries_, {})); Q4.Next();)
		{
			const FVal Q5 = AsList(Q4.Value);
			FVal i_ = ItemAt(Q5, 0);
			FVal t_ = ItemAt(Q5, 1);
			{
				for (FIter Q6(Send(Get(t_, A.text_), A.matchAll_, {Rx(40)})); Q6.Next();)
				{
					FVal m_ = Q6.Value;
					{
						if ((!Is(GetAt(m_, 1.), A.player_) && !Truthy((T8 = Get(E1797->V[0], A.words_), IsNil(T8) ? FVal() : GetAt(T8, GetAt(m_, 1.))))))
						{
							Call(bad_, {Cat({p_, V(K[1657]), i_, V(K[1658])}), Cat({V(K[1659]), GetAt(m_, 1.), V(K[1660])})});
						}
					}
				}
			}
		}
	}
	return E1797->V[1];
}

/* cut, line 3711 */
static FVal F_cut_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	const FVal& k_ = C[1];
	if ((Truthy(o_) && (Has(o_, k_))))
	{
		(Del(o_, k_));
		(P0->V[1] = FVal(true));
	}
	return FVal();
}

/* line 3712 */
static FVal F_fn_517(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((!Same(Get(s_, A.item_), P0->V[0])));
}

/* line 3715 */
static FVal F_fn_518(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& L_ = C[0];
	return FVal((Same(Get(L_, A.effect_), P0->V[0])));
}

/* line 3715 */
static FVal F_fn_519(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& L_ = C[0];
	return FVal((!Same(Get(L_, A.effect_), P0->V[0])));
}

/* forgetIn, line 3710 */
FVal F_forgetIn(const FCall& C)
{
	FVal T1;
	FEnvPtr E1920 = NewEnv(nullptr, 2);
	const FVal& w_ = C[0];
	const FVal& kind_ = C[1];
	E1920->V[0] = C[2];
	E1920->V[1] = FVal(false);
	FVal cut_ = Fn(F_cut_1, E1920);
	if (Is(kind_, A.item_))
	{
		for (FIter Q1(Values(Get(w_, A.bags_))); Q1.Next();)
		{
			FVal b_ = Q1.Value;
			double n_ = LenN(Get(b_, A.stacks_));
			Put(b_, A.stacks_, Send(Get(b_, A.stacks_), A.filter_, {Fn(F_fn_517, E1920)}));
			(Truthy(E1920->V[1]) ? E1920->V[1] : (E1920->V[1] = FVal((n_ != LenN(Get(b_, A.stacks_))))));
		}
	}
	if (Is(kind_, A.container_))
	{
		for (FIter Q2(Values(Get(w_, A.bags_))); Q2.Next();)
		{
			FVal b_ = Q2.Value;
			{
				if ((Same(Get(b_, A.def_), E1920->V[0])))
				{
					Call(cut_, {Get(w_, A.bags_), Get(b_, A.id_)});
				}
			}
		}
	}
	if (Is(kind_, A.object_))
	{
		Call(cut_, {Get(w_, A.objects_), E1920->V[0]});
	}
	if (Is(kind_, A.fact_))
	{
		for (FIter Q3(Keys(Get(w_, A.facts_))); Q3.Next();)
		{
			FVal k_ = Q3.Value;
			{
				if (Truthy(Send(k_, A.endsWith_, {(Add(V(K[1272]), E1920->V[0]))})))
				{
					Call(cut_, {Get(w_, A.facts_), k_});
				}
			}
		}
	}
	for (FIter Q4(Values(Get(w_, A.owners_))); Q4.Next();)
	{
		FVal o_ = Q4.Value;
		if (Is(kind_, A.attribute_))
		{
			Call(cut_, {Get(o_, A.pool_), E1920->V[0]});
			Call(cut_, {Get(o_, A.earned_), E1920->V[0]});
		}
		if (Is(kind_, A.track_))
		{
			Call(cut_, {Get(o_, A.ranks_), E1920->V[0]});
			Call(cut_, {Get(o_, A.known_), E1920->V[0]});
		}
		if ((Is(kind_, A.effect_) && Truthy((T1 = Get(o_, A.live_), IsNil(T1) ? FVal() : Send(T1, A.some_, {Fn(F_fn_518, E1920)})))))
		{
			Put(o_, A.live_, Send(Get(o_, A.live_), A.filter_, {Fn(F_fn_519, E1920)}));
			(E1920->V[1] = FVal(true));
		}
	}
	return E1920->V[1];
}

/* line 3449 */
static FVal F_fn_520(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& id_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.path_, Do(F_joinPath, {P0->V[0], i_})}, {A.kind_, P0->V[1]}, {A.id_, id_}});
}

/* listRefs, line 3449 */
FVal F_listRefs(const FCall& C)
{
	FVal T1;
	FEnvPtr E1674 = NewEnv(nullptr, 2);
	const FVal& r_ = C[0];
	E1674->V[0] = C[1];
	E1674->V[1] = C[2];
	return Send((T1 = Do(F_getAt, {r_, E1674->V[0]}), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_520, E1674)});
}

/* span, line 3450 */
FVal F_span(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return (((Same(a_, b_)) || IsNil(b_)) ? Do(F_fmt, {a_}) : Cat({Do(F_fmt, {a_}), V(K[1661]), Do(F_fmt, {b_})}));
}

/* timeText, line 3451 */
FVal F_timeText(const FCall& C)
{
	const FVal& s_ = C[0];
	return (IsNil(s_) ? V(K[5]) : ((Ge(s_, 86400.)) ? Do(F_plural, {Do(F_tidy, {FVal((Num(s_) / 86400.))}), V(A.day_)}) : ((Ge(s_, 3600.)) ? (Add(Do(F_fmt, {FVal((Num(s_) / 3600.)), FVal(1.)}), V(K[1662]))) : ((Ge(s_, 120.)) ? (Add(Do(F_fmt, {FVal((Num(s_) / 60.)), FVal(1.)}), V(K[1663]))) : (Add(Do(F_fmt, {s_}), V(K[1550])))))));
}

/* make, line 3455 */
static FVal F_make_2(const FCall& C)
{
	return Obj({{A.description_, V(K[5])}, {A.max_stack_, FVal(1.)}, {A.weight_, FVal(0.1)}, {A.value_, FVal(1.)}, {A.width_, FVal(1.)}, {A.height_, FVal(1.)}, {A.tags_, NewArr()}, {A.gives_, NewArr()}, {A.traits_, NewObj()}, {A.desk_, NewObj()}});
}

/* group, line 3456 */
static FVal F_group_4(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T2 = (T1 = Get(r_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.shelf_)), Truthy(T2) ? T2 : V(A.Other_));
}

/* line, line 3457 */
static FVal F_line_2(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return Send(Send(Arr({(T2 = (T1 = Get(r_, A.tags_), IsNil(T1) ? FVal() : GetAt(T1, FVal(0.))), Truthy(T2) ? Do(F_title, {GetAt(Get(r_, A.tags_), 0.)}) : T2), (Truthy(Get(r_, A.value_)) ? (Add(Do(F_fmt, {Get(r_, A.value_)}), V(K[1664]))) : V(K[5])), (((Num(Get(r_, A.width_)) * Num(Get(r_, A.height_))) > 1.) ? Cat({Get(r_, A.width_), V(K[1665]), Get(r_, A.height_)}) : V(K[5]))}), A.filter_, {W.Boolean_}), A.join_, {V(K[1588])});
}

/* line 3458 */
static FVal F_fn_521(const FCall& C)
{
	const FVal& g_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.path_, Cat({V(K[1668]), i_, V(K[1669])})}, {A.kind_, V(A.effect_)}, {A.id_, Get(g_, A.effect_)}});
}

/* line 3458 */
static FVal F_fn_522(const FCall& C)
{
	const FVal& x_ = C[0];
	return (!Is(Get(x_, A.kind_), A.object_) ? FVal(true) : Get(P->KINDS_, A.object_));
}

/* refs, line 3458 */
static FVal F_refs_2(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& r_ = C[0];
	return Send(FArrB().Spread(Do(F_planRefs, {(T1 = Get(r_, A.traits_), IsNil(T1) ? FVal() : Get(T1, A.use_)), V(K[1666]), NewArr()})).Spread(Do(F_planRefs, {(T2 = Get(r_, A.traits_), IsNil(T2) ? FVal() : Get(T2, A.strikes_)), V(K[1667]), NewArr()})).Spread(Send((T3 = Get(r_, A.gives_), Truthy(T3) ? T3 : NewArr()), A.map_, {Fn(F_fn_521, nullptr)})).Spread(Do(F_one, {V(A.turns_into_), V(A.item_), Get(r_, A.turns_into_), FVal(true)})).Spread(Do(F_one, {V(A.inner_), V(A.container_), Get(r_, A.inner_), FVal(true)})).Spread((Truthy((T4 = Get(r_, A.traits_), IsNil(T4) ? FVal() : Get(T4, A.station_))) ? Arr({Obj({{A.path_, V(K[1670])}, {A.kind_, V(A.object_)}, {A.id_, Get(Get(r_, A.traits_), A.station_)}})}) : NewArr())).End(), A.filter_, {Fn(F_fn_522, nullptr)});
}

/* bad, line 3460 */
static FVal F_bad_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& path_ = C[0];
	const FVal& msg_ = C[1];
	const FVal& level_ = C[2];
	return Send(P0->V[0], A.push_, {Obj({{A.path_, path_}, {A.msg_, msg_}, {A.level_, level_}})});
}

/* issues, line 3459 */
static FVal F_issues_2(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	FEnvPtr E1684 = NewEnv(nullptr, 1);
	const FVal& r_ = C[0];
	E1684->V[0] = NewArr();
	FVal bad_ = Fn(F_bad_2, E1684);
	if ((Truthy(Get(r_, A.turns_into_)) && !Truthy(Get(r_, A.lasts_))))
	{
		Call(bad_, {V(A.lasts_), V(K[1671])});
	}
	if ((Same(Get(r_, A.turns_into_), Get(r_, A.id_))))
	{
		Call(bad_, {V(A.turns_into_), V(K[1672])});
	}
	if ((Truthy(Get(r_, A.inner_)) && (!Same(Get(r_, A.max_stack_), FVal(1.)))))
	{
		Call(bad_, {V(A.max_stack_), V(K[1673])});
	}
	for (FIter Q1(Send((T1 = Get(r_, A.gives_), Truthy(T1) ? T1 : NewArr()), A.entries_, {})); Q1.Next();)
	{
		const FVal Q2 = AsList(Q1.Value);
		FVal i_ = ItemAt(Q2, 0);
		FVal g_ = ItemAt(Q2, 1);
		FVal e_ = Do(F_rec, {V(A.effect_), Get(g_, A.effect_)});
		if ((Truthy(e_) && !Is(Get(e_, A.lifetime_), A.endless_)))
		{
			Call(bad_, {Cat({V(K[1668]), i_, V(K[1669])}), Cat({Get(e_, A.title_), V(K[1674])})});
		}
		if (Is((T2 = e_, IsNil(T2) ? FVal() : (T3 = Get(T2, A.stacking_), IsNil(T3) ? FVal() : Get(T3, A.by_))), A.target_))
		{
			Call(bad_, {Cat({V(K[1668]), i_, V(K[1669])}), Cat({Get(e_, A.title_), V(K[1675])}), V(A.warning_)});
		}
	}
	if ((Truthy((T4 = Get(r_, A.traits_), IsNil(T4) ? FVal() : (T5 = Get(T4, A.use_), IsNil(T5) ? FVal() : FVal(LenN(T5))))) && Truthy((T6 = Get(r_, A.tags_), IsNil(T6) ? FVal() : Send(T6, A.includes_, {V(A.relic_)})))))
	{
		Call(bad_, {V(K[1666]), V(K[1676]), V(A.warning_)});
	}
	return E1684->V[0];
}

/* make, line 3471 */
static FVal F_make_3(const FCall& C)
{
	return Obj({{A.role_, V(A.storage_)}, {A.slots_, FVal(24.)}, {A.columns_, FVal(6.)}, {A.accepts_, NewArr()}, {A.slot_names_, NewArr()}});
}

/* group, line 3471 */
static FVal F_group_5(const FCall& C)
{
	return V(A.Containers_);
}

/* line, line 3472 */
static FVal F_line_3(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& r_ = C[0];
	return (Truthy((T1 = Get(r_, A.slot_names_), IsNil(T1) ? FVal() : FVal(LenN(T1)))) ? Do(F_plural, {FVal(LenN(Get(r_, A.slot_names_))), V(K[1677])}) : (Truthy(Get(r_, A.slots_)) ? (T4 = Cat({(T2 = Get(r_, A.columns_), Truthy(T2) ? T2 : FVal(1.)), V(K[1514]), FVal(FMath::CeilToDouble((Num(Get(r_, A.slots_)) / Num((T3 = Get(r_, A.columns_), Truthy(T3) ? T3 : FVal(1.))))))}), Add(T4, (Truthy(Get(r_, A.max_weight_)) ? Cat({V(K[1588]), Do(F_fmt, {Get(r_, A.max_weight_)}), V(K[1678])}) : V(K[5])))) : V(K[1679])));
}

/* issues, line 3473 */
static FVal F_issues_3(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	FVal o_ = NewArr();
	if ((Truthy(Get(r_, A.columns_)) && Truthy((Mod(Num(Get(r_, A.slots_)), Num(Get(r_, A.columns_)))))))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.slots_)}, {A.msg_, Cat({Get(r_, A.slots_), V(K[1680]), Get(r_, A.columns_), V(K[10])})}})});
	}
	if ((Truthy((T1 = Get(r_, A.slot_names_), IsNil(T1) ? FVal() : FVal(LenN(T1)))) && Truthy(Get(r_, A.columns_))))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.columns_)}, {A.msg_, V(K[1681])}})});
	}
	return o_;
}

/* make, line 3477 */
static FVal F_make_4(const FCall& C)
{
	FVal T1;
	return Obj({{A.station_, (T1 = GetAt(Do(F_stationList, {}), 0.), Truthy(T1) ? T1 : V(K[5]))}, {A.inputs_, NewArr()}, {A.makes_, NewArr()}, {A.seconds_, FVal(10.)}, {A.fee_, FVal(0.)}, {A.policy_, V(A.reserve_)}});
}

/* group, line 3477 */
static FVal F_group_6(const FCall& C)
{
	return V(A.Recipes_);
}

/* line, line 3478 */
static FVal F_line_4(const FCall& C)
{
	const FVal& r_ = C[0];
	return Cat({Do(F_title, {Get(r_, A.station_)}), V(K[1588]), Do(F_timeText, {Get(r_, A.seconds_)})});
}

/* line 3479 */
static FVal F_fn_523(const FCall& C)
{
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.path_, Cat({V(K[1682]), i_, V(K[1683])})}, {A.kind_, V(A.item_)}, {A.id_, Get(x_, A.item_)}});
}

/* line 3479 */
static FVal F_fn_524(const FCall& C)
{
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.path_, Cat({V(K[1684]), i_, V(K[1683])})}, {A.kind_, V(A.item_)}, {A.id_, Get(x_, A.item_)}});
}

/* refs, line 3479 */
static FVal F_refs_3(const FCall& C)
{
	const FVal& r_ = C[0];
	return FArrB().Spread(Send(Get(r_, A.inputs_), A.map_, {Fn(F_fn_523, nullptr)})).Spread(Send(Get(r_, A.makes_), A.map_, {Fn(F_fn_524, nullptr)})).Spread(Do(F_one, {V(A.needs_tool_), V(A.item_), Get(r_, A.needs_tool_), FVal(true)})).Spread(Do(F_condRefs, {Get(r_, A.only_when_), V(A.only_when_), NewArr()})).End();
}

/* line 3480 */
static FVal F_fn_526(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return FVal((Same(Get(m_, A.item_), Get(P0->V[0], A.item_))));
}

/* line 3480 */
static FVal F_fn_525(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E1699 = NewEnv(P0, 1);
	E1699->V[0] = C[0];
	const FVal& i_ = C[1];
	if (Truthy(Send(Get(P0->V[0], A.makes_), A.some_, {Fn(F_fn_526, E1699)})))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1682]), i_, V(K[1683])})}, {A.msg_, V(K[1687])}, {A.level_, V(A.warning_)}})});
	}
	return FVal();
}

/* issues, line 3480 */
static FVal F_issues_4(const FCall& C)
{
	FEnvPtr E1698 = NewEnv(nullptr, 2);
	E1698->V[0] = C[0];
	E1698->V[1] = NewArr();
	if (!Truthy(LenN(Get(E1698->V[0], A.inputs_))))
	{
		Send(E1698->V[1], A.push_, {Obj({{A.path_, V(A.inputs_)}, {A.msg_, V(K[1685])}})});
	}
	if (!Truthy(LenN(Get(E1698->V[0], A.makes_))))
	{
		Send(E1698->V[1], A.push_, {Obj({{A.path_, V(A.makes_)}, {A.msg_, V(K[1686])}})});
	}
	Send(Get(E1698->V[0], A.inputs_), A.forEach_, {Fn(F_fn_525, E1698)});
	return E1698->V[1];
}

/* make, line 3484 */
static FVal F_make_5(const FCall& C)
{
	return Obj({{A.amounts_, Obj({{A.max_health_, FVal(100.)}})}, {A.desk_, NewObj()}});
}

/* group, line 3484 */
static FVal F_group_7(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T2 = (T1 = Get(r_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.shelf_)), Truthy(T2) ? T2 : V(A.Owners_));
}

/* line, line 3485 */
static FVal F_line_5(const FCall& C)
{
	const FVal& r_ = C[0];
	return Do(F_plural, {FVal(LenN(Keys(Get(r_, A.amounts_)))), V(A.attribute_)});
}

/* line 3486 */
static FVal F_fn_527(const FCall& C)
{
	const FVal& a_ = C[0];
	return Obj({{A.path_, (Add(V(K[1688]), a_))}, {A.kind_, V(A.attribute_)}, {A.id_, a_}, {A.keyed_, FVal(true)}});
}

/* line 3486 */
static FVal F_fn_528(const FCall& C)
{
	const FVal& a_ = C[0];
	return Obj({{A.path_, (Add(V(K[1689]), a_))}, {A.kind_, V(A.attribute_)}, {A.id_, a_}, {A.keyed_, FVal(true)}});
}

/* refs, line 3486 */
static FVal F_refs_4(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return FArrB().Spread(Send(Keys(Get(r_, A.amounts_)), A.map_, {Fn(F_fn_527, nullptr)})).Spread(Send(Keys((T1 = Get(r_, A.by_level_), Truthy(T1) ? T1 : NewObj())), A.map_, {Fn(F_fn_528, nullptr)})).End();
}

/* issues, line 3487 */
static FVal F_issues_5(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& r_ = C[0];
	FVal o_ = NewArr();
	for (FIter Q1(Entries(Get(r_, A.amounts_))); Q1.Next();)
	{
		const FVal Q2 = AsList(Q1.Value);
		FVal a_ = ItemAt(Q2, 0);
		FVal v_ = ItemAt(Q2, 1);
		FVal d_ = Do(F_rec, {V(A.attribute_), a_});
		if (!Truthy(d_))
		{
			continue;
		}
		FVal cap_ = (Truthy(Get(d_, A.cap_id_)) ? GetAt(Get(r_, A.amounts_), Get(d_, A.cap_id_)) : Get(d_, A.maximum_));
		if ((Truthy(Get(d_, A.cap_id_)) && !(Has(Get(r_, A.amounts_), Get(d_, A.cap_id_)))))
		{
			Send(o_, A.push_, {Obj({{A.path_, (Add(V(K[1688]), a_))}, {A.msg_, Cat({Get(d_, A.title_), V(K[1690]), (T2 = (T1 = Do(F_rec, {V(A.attribute_), Get(d_, A.cap_id_)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : Get(d_, A.cap_id_)), V(K[1691])})}})});
		}
		if ((!IsNil(cap_) && (Gt(v_, cap_))))
		{
			Send(o_, A.push_, {Obj({{A.path_, (Add(V(K[1688]), a_))}, {A.msg_, Cat({Get(d_, A.title_), V(K[1692]), Do(F_fmt, {v_}), V(K[1693]), Do(F_fmt, {cap_}), V(K[10])})}})});
		}
		if ((!IsNil(Get(d_, A.minimum_)) && (Lt(v_, Get(d_, A.minimum_)))))
		{
			Send(o_, A.push_, {Obj({{A.path_, (Add(V(K[1688]), a_))}, {A.msg_, Cat({Get(d_, A.title_), V(K[1694]), Do(F_fmt, {Get(d_, A.minimum_)}), V(K[10])})}})});
		}
		if ((Truthy(Get(d_, A.whole_)) && !IsInteger(v_)))
		{
			Send(o_, A.push_, {Obj({{A.path_, (Add(V(K[1688]), a_))}, {A.msg_, Cat({Get(d_, A.title_), V(K[1695])})}})});
		}
		if (Truthy(Get(d_, A.formula_)))
		{
			Send(o_, A.push_, {Obj({{A.path_, (Add(V(K[1688]), a_))}, {A.msg_, Cat({Get(d_, A.title_), V(K[1696])})}, {A.level_, V(A.warning_)}})});
		}
	}
	FVal twin_ = (T3 = Do(F_twins, {}), Send(T3, A.get_, {Do(F_amountsKey, {r_})}));
	if ((Truthy(twin_) && (Lt(Get(twin_, A.id_), Get(r_, A.id_)))))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.title_)}, {A.msg_, Cat({V(K[1697]), Get(twin_, A.title_), V(K[10])})}, {A.level_, V(A.warning_)}})});
	}
	return o_;
}

/* make, line 3504 */
static FVal F_make_6(const FCall& C)
{
	return Obj({{A.description_, V(K[5])}, {A.kind_, V(A.value_)}, {A.minimum_, FVal(0.)}, {A.writer_, V(A.open_)}, {A.tags_, NewArr()}, {A.seen_by_, V(A.everyone_)}, {A.desk_, Obj({{A.group_, V(A.Body_)}})}});
}

/* group, line 3504 */
static FVal F_group_8(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T2 = (T1 = Get(r_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.group_)), Truthy(T2) ? T2 : V(A.Other_));
}

/* line, line 3505 */
static FVal F_line_6(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& r_ = C[0];
	return (Is(Get(r_, A.kind_), A.pool_) ? (Add(V(A.Pool_), (Truthy(Get(r_, A.cap_id_)) ? (Add(V(K[1698]), (T2 = (T1 = Do(F_rec, {V(A.attribute_), Get(r_, A.cap_id_)}), IsNil(T1) ? FVal() : Send(Get(T1, A.title_), A.toLowerCase_, {})), Truthy(T2) ? T2 : Get(r_, A.cap_id_)))) : V(K[5])))) : (Truthy(Get(r_, A.formula_)) ? V(A.Calculated_) : (Is(Get(r_, A.writer_), A.domain_owned_) ? (Add(V(K[1699]), (T3 = Get(r_, A.domain_), Truthy(T3) ? T3 : V(K[1700])))) : (Is(Get(r_, A.writer_), A.external_) ? (Add(V(K[1701]), (T4 = Get(r_, A.domain_), Truthy(T4) ? T4 : V(K[1702])))) : V(A.Value_)))));
}

/* refs, line 3506 */
static FVal F_refs_5(const FCall& C)
{
	const FVal& r_ = C[0];
	return FArrB().Spread(Do(F_one, {V(A.cap_id_), V(A.attribute_), Get(r_, A.cap_id_), FVal(true)})).Spread(Do(F_one, {V(A.absorbed_by_), V(A.attribute_), Get(r_, A.absorbed_by_), FVal(true)})).Spread((Truthy(Get(r_, A.formula_)) ? Arr({Obj({{A.path_, V(K[1703])}, {A.kind_, V(A.attribute_)}, {A.id_, Get(Get(r_, A.formula_), A.attribute_)}})}) : NewArr())).End();
}

/* line 3520 */
static FVal F_fn_529(const FCall& C)
{
	FVal T1;
	const FVal& x_ = C[0];
	return (T1 = Do(F_rec, {V(A.attribute_), x_}), IsNil(T1) ? FVal() : Get(T1, A.title_));
}

/* issues, line 3507 */
static FVal F_issues_6(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	FVal o_ = NewArr();
	if ((Is(Get(r_, A.kind_), A.pool_) && IsNil(Get(r_, A.minimum_))))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.minimum_)}, {A.msg_, V(K[1704])}})});
	}
	if ((Truthy(Get(r_, A.cap_id_)) && !Is(Get(r_, A.kind_), A.pool_)))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.cap_id_)}, {A.msg_, V(K[1705])}})});
	}
	if ((Truthy(Get(r_, A.cap_id_)) && !IsNil(Get(r_, A.maximum_))))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.maximum_)}, {A.msg_, V(K[1706])}})});
	}
	if ((Same(Get(r_, A.absorbed_by_), Get(r_, A.id_))))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.absorbed_by_)}, {A.msg_, V(K[1707])}})});
	}
	FVal cap_ = Do(F_rec, {V(A.attribute_), Get(r_, A.cap_id_)});
	FVal shield_ = Do(F_rec, {V(A.attribute_), Get(r_, A.absorbed_by_)});
	FVal owned_ = FVal((Is(Get(r_, A.writer_), A.domain_owned_) || Is(Get(r_, A.writer_), A.external_)));
	if (((Truthy(Get(r_, A.whole_)) && Truthy(cap_)) && !Truthy(Get(cap_, A.whole_))))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.cap_id_)}, {A.msg_, Cat({V(K[1708]), Get(cap_, A.title_), V(K[1709])})}})});
	}
	if (Is((T1 = cap_, IsNil(T1) ? FVal() : Get(T1, A.writer_)), A.domain_owned_))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.cap_id_)}, {A.msg_, Cat({Get(cap_, A.title_), V(K[1710])})}})});
	}
	if ((Truthy(shield_) && (!!Truthy(Get(shield_, A.whole_)) != !!Truthy(Get(r_, A.whole_)))))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.absorbed_by_)}, {A.msg_, Cat({V(K[1711]), Get(shield_, A.title_), V(K[1712])})}})});
	}
	if ((Is(Get(r_, A.kind_), A.pool_) && Truthy(owned_)))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.writer_)}, {A.msg_, V(K[1713])}})});
	}
	if ((Truthy(Get(r_, A.formula_)) && Truthy(owned_)))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.formula_)}, {A.msg_, V(K[1714])}})});
	}
	if (((Is(Get(r_, A.writer_), A.domain_owned_) || Is(Get(r_, A.writer_), A.external_)) && !Truthy(Get(r_, A.domain_))))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.domain_)}, {A.msg_, V(K[1715])}})});
	}
	{
		FVal a_ = r_;
		FVal seen_ = Arr({Get(r_, A.id_)});
		for (; Truthy((T2 = a_, IsNil(T2) ? FVal() : Get(T2, A.formula_))); )
		{
			(a_ = Do(F_rec, {V(A.attribute_), Get(Get(a_, A.formula_), A.attribute_)}));
			if (!Truthy(a_))
			{
				break;
			}
			if (Truthy(Send(seen_, A.includes_, {Get(a_, A.id_)})))
			{
				Send(o_, A.push_, {Obj({{A.path_, V(K[1703])}, {A.msg_, (Add((Add(V(K[1716]), Send(Send(FArrB().Spread(seen_).Add(Get(a_, A.id_)).End(), A.map_, {Fn(F_fn_529, nullptr)}), A.join_, {V(K[1717])}))), V(K[10])))}})});
				break;
			}
			Send(seen_, A.push_, {Get(a_, A.id_)});
		}
	}
	return o_;
}

/* line 3525 */
static FVal F_fn_530(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_partRefs, {x_, Do(F_joinPath, {P0->V[0], i_}), P0->V[1]});
}

/* line 3525 */
static FVal F_fn_531(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	if (IsType(e_, A.string_))
	{
		Send(P1->V[1], A.push_, {Obj({{A.path_, Do(F_joinPath, {P0->V[0], i_})}, {A.kind_, V(A.effect_)}, {A.id_, e_}})});
	}
	return FVal();
}

/* partRefs, line 3525 */
FVal F_partRefs(const FCall& C)
{
	FEnvPtr E1719 = NewEnv(nullptr, 2);
	const FVal& v_ = C[0];
	E1719->V[0] = C[1];
	E1719->V[1] = C[2];
	if (IsArr(v_))
	{
		Send(v_, A.forEach_, {Fn(F_fn_530, E1719)});
	}
	else
	{
		if (Truthy(Do(F_isObj, {v_})))
		{
			for (FIter Q1(Entries(v_)); Q1.Next();)
			{
				const FVal Q2 = AsList(Q1.Value);
				FVal k_ = ItemAt(Q2, 0);
				FVal x_ = ItemAt(Q2, 1);
				{
					FEnvPtr E1722 = NewEnv(E1719, 1);
					E1722->V[0] = Do(F_joinPath, {E1719->V[0], k_});
					if (((Is(k_, A.attribute_) || Is(k_, A.effect_)) && IsType(x_, A.string_)))
					{
						Send(E1719->V[1], A.push_, {Obj({{A.path_, E1722->V[0]}, {A.kind_, k_}, {A.id_, x_}})});
					}
					else
					{
						if ((Is(k_, A.effects_) && IsArr(x_)))
						{
							Send(x_, A.forEach_, {Fn(F_fn_531, E1722)});
						}
						else
						{
							Do(F_partRefs, {x_, E1722->V[0], E1719->V[1]});
						}
					}
				}
			}
		}
	}
	return E1719->V[1];
}

/* make, line 3543 */
static FVal F_make_7(const FCall& C)
{
	return Obj({{A.description_, V(K[5])}, {A.tags_, NewArr()}, {A.lifetime_, V(A.timed_)}, {A.seconds_, FVal(5.)}, {A.desk_, Obj({{A.glyph_, V(A.star_)}, {A.tone_, V(A.violet_)}})}});
}

/* group, line 3543 */
static FVal F_group_9(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T2 = (T1 = Get(r_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.shelf_)), Truthy(T2) ? T2 : V(A.Other_));
}

/* line, line 3544 */
static FVal F_line_7(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return (Is(Get(r_, A.lifetime_), A.timed_) ? (T1 = (IsType(Get(r_, A.seconds_), A.number_) ? Do(F_timeText, {Get(r_, A.seconds_)}) : V(A.Timed_)), Add(T1, (Truthy(Get(r_, A.period_)) ? Cat({V(K[1718]), Do(F_timeText, {Get(r_, A.period_)})}) : V(K[5])))) : (Is(Get(r_, A.lifetime_), A.endless_) ? V(K[1719]) : V(K[1720])));
}

/* refs, line 3545 */
static FVal F_refs_6(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	FVal o_ = NewArr();
	for (FIter Q1(Arr({V(A.while_active_), V(A.on_tick_), V(A.alters_), V(A.starts_), V(A.seconds_), V(A.period_), V(A.calculates_), V(A.stacking_), V(A.reacts_)})); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			Do(F_partRefs, {GetAt(r_, k_), k_, o_});
		}
	}
	for (FIter Q2(Arr({V(A.to_start_), V(A.to_work_), V(A.to_stay_)})); Q2.Next();)
	{
		FVal k_ = Q2.Value;
		{
			Do(F_condRefs, {(T1 = Get(r_, A.needs_), IsNil(T1) ? FVal() : GetAt(T1, k_)), (Add(V(K[1721]), k_)), o_});
		}
	}
	return o_;
}

/* bad, line 3552 */
static FVal F_bad_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& path_ = C[0];
	const FVal& msg_ = C[1];
	const FVal& level_ = C[2];
	return Send(P0->V[1], A.push_, {Obj({{A.path_, path_}, {A.msg_, msg_}, {A.level_, level_}})});
}

/* line 3565 */
static FVal F_fn_532(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& c_ = C[0];
	const FVal& i_ = C[1];
	FVal d_ = Do(F_rec, {V(A.attribute_), Get(c_, A.attribute_)});
	if (!Truthy(d_))
	{
		return FVal();
	}
	if ((Is(P0->V[0], A.while_active_) && Is(Get(d_, A.kind_), A.pool_)))
	{
		Call(P1->V[2], {Cat({V(K[1739]), i_, V(K[1740])}), Cat({Get(d_, A.title_), V(K[1741]), (Truthy(Get(d_, A.cap_id_)) ? (Add((Add(V(K[1465]), (T1 = Do(F_rec, {V(A.attribute_), Get(d_, A.cap_id_)}), IsNil(T1) ? FVal() : Get(T1, A.title_)))), V(K[1742]))) : V(K[5])), V(K[1743])})});
	}
	if ((Is(Get(d_, A.writer_), A.domain_owned_) || Is(Get(d_, A.writer_), A.external_)))
	{
		Call(P1->V[2], {Cat({P0->V[0], V(K[27]), i_, V(K[1740])}), Cat({Get(d_, A.title_), V(K[1511]), Get(d_, A.domain_), V(K[1744])})});
	}
	return FVal();
}

/* line 3566 */
static FVal F_fn_533(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	if (((Same(Get(s_, A.effect_), Get(P0->V[0], A.id_))) && !Is(Get(s_, A.on_), A.ended_)))
	{
		Call(P0->V[2], {Cat({V(K[1745]), i_, V(K[1669])}), V(K[1746])});
	}
	return FVal();
}

/* issues, line 3551 */
static FVal F_issues_7(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16, T17, T18, T19, T20, T21, T22;
	FEnvPtr E1740 = NewEnv(nullptr, 3);
	E1740->V[0] = C[0];
	E1740->V[1] = NewArr();
	E1740->V[2] = Fn(F_bad_3, E1740);
	FVal inst_ = FVal((Is(Get(E1740->V[0], A.lifetime_), A.instant_) || !Truthy(Get(E1740->V[0], A.lifetime_))));
	if ((Truthy(inst_) && Truthy((T1 = Get(E1740->V[0], A.while_active_), IsNil(T1) ? FVal() : FVal(LenN(T1))))))
	{
		Call(E1740->V[2], {V(A.while_active_), V(K[1722])});
	}
	if ((Truthy(inst_) && Truthy(Get(E1740->V[0], A.period_))))
	{
		Call(E1740->V[2], {V(A.period_), V(K[1723])});
	}
	if ((Truthy(inst_) && Truthy((T2 = Get(E1740->V[0], A.gives_), IsNil(T2) ? FVal() : FVal(LenN(T2))))))
	{
		Call(E1740->V[2], {V(A.gives_), V(K[1724])});
	}
	if ((Truthy(inst_) && Truthy((T3 = Get(E1740->V[0], A.stacking_), IsNil(T3) ? FVal() : Get(T3, A.by_)))))
	{
		Call(E1740->V[2], {V(A.stacking_), V(K[1725])});
	}
	if ((Is(Get(E1740->V[0], A.lifetime_), A.timed_) && IsNil(Get(E1740->V[0], A.seconds_))))
	{
		Call(E1740->V[2], {V(A.seconds_), V(K[1726])});
	}
	if ((((!Truthy(inst_) && Truthy((T4 = Get(E1740->V[0], A.on_tick_), IsNil(T4) ? FVal() : FVal(LenN(T4))))) && !Truthy(Get(E1740->V[0], A.period_))) && !Truthy(Get(E1740->V[0], A.at_once_))))
	{
		Call(E1740->V[2], {V(A.on_tick_), V(K[1727])});
	}
	if (((IsType(Get(E1740->V[0], A.seconds_), A.number_) && IsType(Get(E1740->V[0], A.period_), A.number_)) && (Gt(Get(E1740->V[0], A.period_), Get(E1740->V[0], A.seconds_)))))
	{
		Call(E1740->V[2], {V(A.period_), V(K[1728])});
	}
	if (((Is((T5 = Get(E1740->V[0], A.stacking_), IsNil(T5) ? FVal() : Get(T5, A.time_)), A.each_) && Truthy((T6 = Get(E1740->V[0], A.stacking_), IsNil(T6) ? FVal() : Get(T6, A.numbers_)))) && !Is(Get(Get(E1740->V[0], A.stacking_), A.numbers_), A.each_)))
	{
		Call(E1740->V[2], {V(K[1729]), V(K[1730])});
	}
	if ((Is((T7 = Get(E1740->V[0], A.stacking_), IsNil(T7) ? FVal() : Get(T7, A.again_)), A.extend_) && !(Ge(Get(Get(E1740->V[0], A.stacking_), A.extend_to_), (IsType(Get(E1740->V[0], A.seconds_), A.number_) ? Get(E1740->V[0], A.seconds_) : FVal(0.1))))))
	{
		Call(E1740->V[2], {V(K[1731]), (IsNil(Get(Get(E1740->V[0], A.stacking_), A.extend_to_)) ? V(K[1732]) : V(K[1733]))});
	}
	if ((Is((T8 = Get(E1740->V[0], A.stacking_), IsNil(T8) ? FVal() : Get(T8, A.full_)), A.replace_) && !Is((T9 = Get(E1740->V[0], A.stacking_), IsNil(T9) ? FVal() : Get(T9, A.time_)), A.each_)))
	{
		Call(E1740->V[2], {V(K[1734]), V(K[1735])});
	}
	if ((Is((T10 = Get(E1740->V[0], A.stacking_), IsNil(T10) ? FVal() : Get(T10, A.time_)), A.each_) && Is((T11 = Get(E1740->V[0], A.stacking_), IsNil(T11) ? FVal() : Get(T11, A.full_)), A.refresh_)))
	{
		Call(E1740->V[2], {V(K[1734]), V(K[1736])});
	}
	if (((Is((T12 = Get(E1740->V[0], A.stacking_), IsNil(T12) ? FVal() : Get(T12, A.rhythm_)), A.own_) && Truthy((T13 = Get(E1740->V[0], A.stacking_), IsNil(T13) ? FVal() : Get(T13, A.numbers_)))) && !Is(Get(Get(E1740->V[0], A.stacking_), A.numbers_), A.each_)))
	{
		Call(E1740->V[2], {V(K[1737]), V(K[1738])});
	}
	for (FIter Q1(Arr({Arr({V(A.while_active_), Get(E1740->V[0], A.while_active_)}), Arr({V(A.on_tick_), Get(E1740->V[0], A.on_tick_)})})); Q1.Next();)
	{
		FEnvPtr E1742 = NewEnv(E1740, 1);
		const FVal Q2 = AsList(Q1.Value);
		E1742->V[0] = ItemAt(Q2, 0);
		FVal list_ = ItemAt(Q2, 1);
		{
			Send((Truthy(list_) ? list_ : NewArr()), A.forEach_, {Fn(F_fn_532, E1742)});
		}
	}
	Send((T14 = Get(E1740->V[0], A.starts_), Truthy(T14) ? T14 : NewArr()), A.forEach_, {Fn(F_fn_533, E1740)});
	if ((((((!Truthy((T15 = Get(E1740->V[0], A.on_tick_), IsNil(T15) ? FVal() : FVal(LenN(T15)))) && !Truthy((T16 = Get(E1740->V[0], A.while_active_), IsNil(T16) ? FVal() : FVal(LenN(T16))))) && !Truthy((T17 = Get(E1740->V[0], A.gives_), IsNil(T17) ? FVal() : FVal(LenN(T17))))) && !Truthy((T18 = Get(E1740->V[0], A.alters_), IsNil(T18) ? FVal() : FVal(LenN(T18))))) && !Truthy((T19 = Get(E1740->V[0], A.reacts_), IsNil(T19) ? FVal() : (T20 = Get(T19, A.removes_), IsNil(T20) ? FVal() : FVal(LenN(T20)))))) && !Truthy((T21 = Get(E1740->V[0], A.reacts_), IsNil(T21) ? FVal() : (T22 = Get(T21, A.immune_to_), IsNil(T22) ? FVal() : FVal(LenN(T22)))))))
	{
		Call(E1740->V[2], {V(K[5]), V(K[1747]), V(A.warning_)});
	}
	return E1740->V[1];
}

/* make, line 3573 */
static FVal F_make_8(const FCall& C)
{
	return Obj({{A.description_, V(K[5])}, {A.costs_, NewArr()}, {A.effects_, NewArr()}, {A.desk_, Obj({{A.glyph_, V(A.star_)}, {A.tone_, V(A.blue_)}})}});
}

/* group, line 3573 */
static FVal F_group_10(const FCall& C)
{
	return V(A.Abilities_);
}

/* line 3574 */
static FVal F_fn_534(const FCall& C)
{
	FVal T1, T2;
	const FVal& c_ = C[0];
	return Cat({Do(F_fmt, {Get(c_, A.amount_)}), V(K[6]), (T2 = (T1 = Do(F_rec, {V(A.attribute_), Get(c_, A.attribute_)}), IsNil(T1) ? FVal() : Send(Get(T1, A.title_), A.toLowerCase_, {})), Truthy(T2) ? T2 : Get(c_, A.attribute_))});
}

/* line, line 3574 */
static FVal F_line_8(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T2 = Send(Send((T1 = Get(r_, A.costs_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_534, nullptr)}), A.join_, {V(K[1465])}), Truthy(T2) ? T2 : V(A.Free_));
}

/* line 3575 */
static FVal F_fn_535(const FCall& C)
{
	const FVal& c_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.path_, Cat({V(K[1748]), i_, V(K[1740])})}, {A.kind_, V(A.attribute_)}, {A.id_, Get(c_, A.attribute_)}});
}

/* line 3575 */
static FVal F_fn_536(const FCall& C)
{
	const FVal& c_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.path_, Cat({V(K[1749]), i_, V(K[1669])})}, {A.kind_, V(A.effect_)}, {A.id_, Get(c_, A.effect_)}});
}

/* refs, line 3575 */
static FVal F_refs_7(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return FArrB().Spread(Send((T1 = Get(r_, A.costs_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_535, nullptr)})).Spread(Do(F_one, {V(A.rest_effect_), V(A.effect_), Get(r_, A.rest_effect_), FVal(true)})).Spread(Send((T2 = Get(r_, A.effects_), Truthy(T2) ? T2 : NewArr()), A.map_, {Fn(F_fn_536, nullptr)})).Spread(Do(F_condRefs, {Get(r_, A.only_when_), V(A.only_when_), NewArr()})).End();
}

/* line 3576 */
static FVal F_fn_537(const FCall& C)
{
	const FVal& c_ = C[0];
	const FVal& i_ = C[1];
	return (IsInteger(Get(c_, A.amount_)) ? NewArr() : Arr({Obj({{A.path_, Cat({V(K[1748]), i_, V(K[1751])})}, {A.msg_, V(K[1752])}})}));
}

/* issues, line 3576 */
static FVal F_issues_8(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return FArrB().Spread((Truthy(LenN((T1 = Get(r_, A.effects_), Truthy(T1) ? T1 : NewArr()))) ? NewArr() : Arr({Obj({{A.path_, V(A.effects_)}, {A.msg_, V(K[1750])}, {A.level_, V(A.warning_)}})}))).Spread(Send((T2 = Get(r_, A.costs_), Truthy(T2) ? T2 : NewArr()), A.flatMap_, {Fn(F_fn_537, nullptr)})).End();
}

/* rewardItem, line 3578 */
FVal F_rewardItem(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	return (((Same((T1 = Get(e_, A.reward_), IsNil(T1) ? FVal() : FVal(LenN(T1))), FVal(1.))) && Is(Get(GetAt(Get(e_, A.reward_), 0.), A.do_), A.item_give_)) ? Get(GetAt(Get(e_, A.reward_), 0.), A.item_) : Null);
}

/* make, line 3581 */
static FVal F_make_9(const FCall& C)
{
	const FVal& id_ = C[0];
	return Obj({{A.chance_, FVal(1.)}, {A.picks_min_, FVal(1.)}, {A.picks_max_, FVal(1.)}, {A.entries_, NewArr()}, {A.desk_, Obj({{A.art_, V(A.chest_)}, {A.shelf_, V(A.Chests_)}})}});
}

/* group, line 3581 */
static FVal F_group_11(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T2 = (T1 = Get(r_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.shelf_)), Truthy(T2) ? T2 : V(A.Tables_));
}

/* line 3582 */
static FVal F_fn_538(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(!IsNil(Get(e_, A.weight_)));
}

/* line 3582 */
static FVal F_fn_539(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(!IsNil(Get(e_, A.weight_)));
}

/* line 3582 */
static FVal F_fn_540(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(!IsNil(Get(e_, A.chance_)));
}

/* line 3582 */
static FVal F_fn_541(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(!IsNil(Get(e_, A.chance_)));
}

/* line, line 3582 */
static FVal F_line_9(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& r_ = C[0];
	return (T5 = Send(Send(Arr({(T1 = Send(Get(r_, A.entries_), A.some_, {Fn(F_fn_538, nullptr)}), Truthy(T1) ? Cat({Do(F_span, {(T2 = Get(r_, A.picks_min_), IsNil(T2) ? FVal(1.) : T2), Get(r_, A.picks_max_)}), V(K[1542]), FVal(LenN(Send(Get(r_, A.entries_), A.filter_, {Fn(F_fn_539, nullptr)})))}) : T1), (T3 = Send(Get(r_, A.entries_), A.some_, {Fn(F_fn_540, nullptr)}), Truthy(T3) ? Do(F_plural, {FVal(LenN(Send(Get(r_, A.entries_), A.filter_, {Fn(F_fn_541, nullptr)}))), V(A.chance_)}) : T3), (T4 = Get(r_, A.choose_), Truthy(T4) ? Cat({V(K[1755]), Get(r_, A.choose_)}) : T4)}), A.filter_, {W.Boolean_}), A.join_, {V(K[1588])}), Truthy(T5) ? T5 : V(A.Empty_));
}

/* line 3583 */
static FVal F_fn_542(const FCall& C)
{
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	return FArrB().Spread(Do(F_planRefs, {Get(e_, A.reward_), Cat({V(K[1756]), i_, V(K[1757])}), NewArr()})).Spread(Do(F_condRefs, {Get(e_, A.only_when_), Cat({V(K[1756]), i_, V(K[1758])}), NewArr()})).End();
}

/* refs, line 3583 */
static FVal F_refs_8(const FCall& C)
{
	const FVal& r_ = C[0];
	return Send(Get(r_, A.entries_), A.flatMap_, {Fn(F_fn_542, nullptr)});
}

/* line 3585 */
static FVal F_fn_543(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(!IsNil(Get(e_, A.weight_)));
}

/* line 3597 */
static FVal F_fn_545(const FCall& C)
{
	FVal T1;
	const FVal& a_ = C[0];
	return (T1 = Get(a_, A.when_), Truthy(T1) ? Send(JsonText(Arr({Get(a_, A.then_), Get(a_, A.else_)})), A.includes_, {V(K[1775])}) : T1);
}

/* line 3590 */
static FVal F_fn_544(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7;
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	if ((!IsNil(Get(e_, A.chance_)) == !IsNil(Get(e_, A.weight_))))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1756]), i_})}, {A.msg_, V(K[1765])}})});
	}
	if ((Lt((T2 = (T1 = Get(e_, A.count_max_), IsNil(T1) ? Get(e_, A.count_min_) : T1), IsNil(T2) ? FVal(1.) : T2), (T3 = Get(e_, A.count_min_), IsNil(T3) ? FVal(1.) : T3))))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1756]), i_, V(K[1766])})}, {A.msg_, V(K[1767])}})});
	}
	if ((Lt(Get(e_, A.quality_max_), Get(e_, A.quality_min_))))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1756]), i_, V(K[1768])})}, {A.msg_, V(K[1769])}})});
	}
	for (FIter Q1((T4 = Get(e_, A.reward_), Truthy(T4) ? T4 : NewArr())); Q1.Next();)
	{
		FVal a_ = Q1.Value;
		{
			if ((Is(Get(a_, A.do_), A.loot_roll_) && Truthy(Do(F_lootLoop, {Get(P0->V[0], A.id_), Get(a_, A.loot_)}))))
			{
				Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1756]), i_, V(K[1757])})}, {A.msg_, V(K[1770])}})});
			}
		}
	}
	if (!IsInteger((T5 = Get(e_, A.value_), Truthy(T5) ? T5 : FVal(0.))))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1756]), i_, V(K[1771])})}, {A.msg_, V(K[1772])}})});
	}
	if ((Truthy(Do(F_opensTable, {e_})) && Truthy(Get(e_, A.most_times_))))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1756]), i_, V(K[1773])})}, {A.msg_, V(K[1774])}})});
	}
	if (Truthy(Send((T6 = Get(e_, A.reward_), Truthy(T6) ? T6 : NewArr()), A.some_, {Fn(F_fn_545, P0)})))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1756]), i_, V(K[1757])})}, {A.msg_, V(K[1776])}})});
	}
	FVal it_ = Do(F_rec, {V(A.item_), Do(F_rewardItem, {e_})});
	if ((Truthy(it_) && (Gt((T7 = Get(e_, A.count_max_), IsNil(T7) ? FVal(1.) : T7), (Num(Get(it_, A.max_stack_)) * 8.)))))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1756]), i_, V(K[1766])})}, {A.msg_, Cat({Do(F_fmt, {Get(e_, A.count_max_)}), V(K[6]), Get(it_, A.title_), V(K[1777]), FVal(FMath::CeilToDouble((Num(Get(e_, A.count_max_)) / Num(Get(it_, A.max_stack_))))), V(K[1778])})}, {A.level_, V(A.warning_)}})});
	}
	return FVal();
}

/* issues, line 3584 */
static FVal F_issues_9(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E1764 = NewEnv(nullptr, 2);
	E1764->V[0] = C[0];
	E1764->V[1] = NewArr();
	FVal pool_ = Send(Get(E1764->V[0], A.entries_), A.filter_, {Fn(F_fn_543, E1764)});
	if (!Truthy(LenN(Get(E1764->V[0], A.entries_))))
	{
		Send(E1764->V[1], A.push_, {Obj({{A.path_, V(A.entries_)}, {A.msg_, V(K[1759])}, {A.level_, V(A.warning_)}})});
	}
	if (((Truthy(LenN(pool_)) && !Truthy(Get(E1764->V[0], A.again_))) && (Gt((T1 = Get(E1764->V[0], A.picks_max_), IsNil(T1) ? FVal(1.) : T1), LenN(pool_)))))
	{
		Send(E1764->V[1], A.push_, {Obj({{A.path_, V(A.picks_max_)}, {A.msg_, Cat({V(K[1760]), Get(E1764->V[0], A.picks_max_), V(K[1761]), FVal(LenN(pool_)), V(K[1762])})}, {A.level_, V(A.warning_)}})});
	}
	if ((Lt((T2 = Get(E1764->V[0], A.picks_max_), IsNil(T2) ? FVal(1.) : T2), (T3 = Get(E1764->V[0], A.picks_min_), IsNil(T3) ? FVal(1.) : T3))))
	{
		Send(E1764->V[1], A.push_, {Obj({{A.path_, V(A.picks_max_)}, {A.msg_, V(K[1763])}})});
	}
	for (FIter Q1(Entries((T4 = Get(E1764->V[0], A.by_level_), Truthy(T4) ? T4 : NewObj()))); Q1.Next();)
	{
		const FVal Q2 = AsList(Q1.Value);
		FVal k_ = ItemAt(Q2, 0);
		FVal v_ = ItemAt(Q2, 1);
		{
			for (FIter Q3(Arr({V(A.times_), V(A.quality_bias_)})); Q3.Next();)
			{
				FVal f_ = Q3.Value;
				{
					if ((!IsNil(GetAt(v_, f_)) && !(Gt(GetAt(v_, f_), 0.))))
					{
						Send(E1764->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1689]), k_, V(K[27]), f_})}, {A.msg_, V(K[1764])}})});
					}
				}
			}
		}
	}
	Send(Get(E1764->V[0], A.entries_), A.forEach_, {Fn(F_fn_544, E1764)});
	return E1764->V[1];
}

/* onCopy, line 3602 */
static FVal F_onCopy_1(const FCall& C)
{
	FVal T1;
	const FVal& c_ = C[0];
	const FVal& r_ = C[1];
	FVal entries_ = NewArr();
	for (FIter Q1(Get(c_, A.entries_)); Q1.Next();)
	{
		FVal e_ = Q1.Value;
		{
			Send(entries_, A.push_, {FObjB().Spread(e_).Set(A.id_, Do(F_freePart, {V(A.entry_), (T1 = (Add(Get(c_, A.id_), V(A.__))), Add(T1, Do(F_inner, {Get(e_, A.id_), Get(r_, A.id_)}))), Obj({{A.entries_, entries_}})})).End()});
		}
	}
	Put(c_, A.entries_, entries_);
	return FVal();
}

/* line 3611 */
static FVal F_fn_546(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Do(F_freePart, {V(A.node_), (Add((Add(P0->V[0], V(A.__))), k_))});
}

/* make, line 3611 */
static FVal F_make_10(const FCall& C)
{
	FEnvPtr E1776 = NewEnv(nullptr, 1);
	E1776->V[0] = C[0];
	const FVal Q1 = Send(Arr({V(A.start_), V(A.hello_), V(A.end_)}), A.map_, {Fn(F_fn_546, E1776)});
	const FVal Q2 = AsList(Q1);
	FVal start_ = ItemAt(Q2, 0);
	FVal hello_ = ItemAt(Q2, 1);
	FVal end_ = ItemAt(Q2, 2);
	return Obj({{A.speakers_, Obj({{A.npc_, Obj({{A.name_, V(A.Somebody_)}})}})}, {A.decides_, V(A.leader_)}, {A.words_, NewObj()}, {A.nodes_, FObjB().SetAt(start_, Obj({{A.id_, start_}, {A.kind_, V(A.start_)}, {A.x_, FVal(40.)}, {A.y_, FVal(160.)}})).SetAt(hello_, Obj({{A.id_, hello_}, {A.kind_, V(A.line_)}, {A.speaker_, V(A.npc_)}, {A.x_, FVal(240.)}, {A.y_, FVal(140.)}, {A.texts_, Arr({Obj({{A.id_, Do(F_freePart, {V(A.text_), hello_})}, {A.slot_, V(A.line_)}, {A.text_, V(K[1794])}})})}})).SetAt(end_, Obj({{A.id_, end_}, {A.kind_, V(A.end_)}, {A.x_, FVal(520.)}, {A.y_, FVal(160.)}})).End()}, {A.edges_, Arr({Obj({{A.id_, Do(F_freePart, {V(A.edge_), (Add(E1776->V[0], V(A._e1_)))})}, {A.from_, start_}, {A.to_, hello_}, {A.sort_, FVal(0.)}}), Obj({{A.id_, Do(F_freePart, {V(A.edge_), (Add(E1776->V[0], V(A._e2_)))})}, {A.from_, hello_}, {A.to_, end_}, {A.sort_, FVal(0.)}})})}, {A.desk_, Obj({{A.shelf_, V(A.Conversations_)}})}});
}

/* line 3615 */
static FVal F_fn_547(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	return (T1 = GetAt(P0->V[0], n_), Truthy(T1) ? T1 : n_);
}

/* onCopy, line 3612 */
static FVal F_onCopy_2(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10;
	FEnvPtr E1778 = NewEnv(nullptr, 1);
	const FVal& c_ = C[0];
	const FVal& r_ = C[1];
	E1778->V[0] = NewObj();
	FVal nodes_ = NewObj();
	for (FIter Q1(Values(Get(c_, A.nodes_))); Q1.Next();)
	{
		FVal n_ = Q1.Value;
		FVal id_ = (T1 = Get(n_, A.id_), Put(E1778->V[0], T1, Do(F_freePart, {V(A.node_), (T2 = (Add(Get(c_, A.id_), V(A.__))), Add(T2, Do(F_inner, {Get(n_, A.id_), Get(r_, A.id_)}))), Obj({{A.nodes_, nodes_}})})));
		Put(nodes_, id_, FObjB().Spread(n_).Set(A.id_, id_).End());
	}
	Put(c_, A.nodes_, nodes_);
	for (FIter Q2(Values(nodes_)); Q2.Next();)
	{
		FVal n_ = Q2.Value;
		if (Truthy(Get(n_, A.late_)))
		{
			Put(n_, A.late_, GetAt(E1778->V[0], Get(n_, A.late_)));
		}
		for (FIter Q3((T3 = Get(n_, A.texts_), Truthy(T3) ? T3 : NewArr())); Q3.Next();)
		{
			FVal t_ = Q3.Value;
			{
				Put(t_, A.id_, Do(F_freePart, {V(A.text_), (T4 = (Add(Get(c_, A.id_), V(A.__))), Add(T4, Do(F_inner, {Get(t_, A.id_), Get(r_, A.id_)}))), c_}));
			}
		}
	}
	FVal edges_ = NewArr();
	for (FIter Q4(Get(c_, A.edges_)); Q4.Next();)
	{
		FVal e_ = Q4.Value;
		{
			Send(edges_, A.push_, {FObjB().Spread(e_).Set(A.id_, Do(F_freePart, {V(A.edge_), (T5 = (Add(Get(c_, A.id_), V(A.__))), Add(T5, Do(F_inner, {Get(e_, A.id_), Get(r_, A.id_)}))), Obj({{A.edges_, edges_}})})).Set(A.from_, (T6 = GetAt(E1778->V[0], Get(e_, A.from_)), Truthy(T6) ? T6 : Get(e_, A.from_))).Set(A.to_, (T7 = GetAt(E1778->V[0], Get(e_, A.to_)), Truthy(T7) ? T7 : Get(e_, A.to_))).End()});
		}
	}
	Put(c_, A.edges_, edges_);
	for (FIter Q5((T9 = (T8 = Get(c_, A.desk_), IsNil(T8) ? FVal() : Get(T8, A.frames_)), Truthy(T9) ? T9 : NewArr())); Q5.Next();)
	{
		FVal f_ = Q5.Value;
		{
			Put(f_, A.nodes_, Send((T10 = Get(f_, A.nodes_), Truthy(T10) ? T10 : NewArr()), A.map_, {Fn(F_fn_547, E1778)}));
		}
	}
	return FVal();
}

/* group, line 3617 */
static FVal F_group_12(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T2 = (T1 = Get(r_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.shelf_)), Truthy(T2) ? T2 : V(A.Conversations_));
}

/* line 3617 */
static FVal F_fn_548(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.name_);
}

/* line, line 3617 */
static FVal F_line_10(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T1 = (Add(Do(F_plural, {FVal(LenN(Keys(Get(r_, A.nodes_)))), V(A.node_)}), V(K[1588]))), Add(T1, Send(Send(Send(Values((T2 = Get(r_, A.speakers_), Truthy(T2) ? T2 : NewObj())), A.map_, {Fn(F_fn_548, nullptr)}), A.slice_, {FVal(0.), FVal(2.)}), A.join_, {V(K[1465])})));
}

/* line 3618 */
static FVal F_fn_549(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& t_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_condRefs, {Get(t_, A.only_when_), Cat({V(K[1636]), Get(P0->V[0], A.id_), V(K[1657]), i_, V(K[1758])}), P1->V[0]});
}

/* line 3618 */
static FVal F_fn_550(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_condRefs, {Get(e_, A.only_when_), Cat({V(K[1634]), i_, V(K[1758])}), P0->V[0]});
}

/* refs, line 3618 */
static FVal F_refs_9(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E1790 = NewEnv(nullptr, 1);
	const FVal& r_ = C[0];
	E1790->V[0] = NewArr();
	for (FIter Q1(Values(Get(r_, A.nodes_))); Q1.Next();)
	{
		FEnvPtr E1791 = NewEnv(E1790, 1);
		E1791->V[0] = Q1.Value;
		if (Is(Get(E1791->V[0], A.kind_), A.step_))
		{
			Do(F_planRefs, {Get(E1791->V[0], A.actions_), Cat({V(K[1636]), Get(E1791->V[0], A.id_), V(K[1795])}), E1790->V[0]});
		}
		if ((Is(Get(E1791->V[0], A.kind_), A.call_) || Truthy(Get(E1791->V[0], A.next_dialogue_))))
		{
			Send(E1790->V[0], A.push_, {Obj({{A.path_, Cat({V(K[1636]), Get(E1791->V[0], A.id_), V(K[1649])})}, {A.kind_, V(A.dialogue_)}, {A.id_, Get(E1791->V[0], A.next_dialogue_)}})});
		}
		if (Truthy((T1 = Get(E1791->V[0], A.roll_), IsNil(T1) ? FVal() : Get(T1, A.attribute_))))
		{
			Send(E1790->V[0], A.push_, {Obj({{A.path_, Cat({V(K[1636]), Get(E1791->V[0], A.id_), V(K[1796])})}, {A.kind_, V(A.attribute_)}, {A.id_, Get(Get(E1791->V[0], A.roll_), A.attribute_)}})});
		}
		Send((T2 = Get(E1791->V[0], A.texts_), Truthy(T2) ? T2 : NewArr()), A.forEach_, {Fn(F_fn_549, E1791)});
	}
	Send(Get(r_, A.edges_), A.forEach_, {Fn(F_fn_550, E1790)});
	for (FIter Q2(Entries((T3 = Get(r_, A.words_), Truthy(T3) ? T3 : NewObj()))); Q2.Next();)
	{
		const FVal Q3 = AsList(Q2.Value);
		FVal k_ = ItemAt(Q3, 0);
		FVal q_ = ItemAt(Q3, 1);
		{
			Do(F_condRefs, {q_, (Add(V(K[1797]), k_)), E1790->V[0]});
		}
	}
	return E1790->V[0];
}

/* issues, line 3619 */
static FVal F_issues_10(const FCall& C)
{
	const FVal& r_ = C[0];
	return Do(F_talkIssues, {r_});
}

/* line 3649 */
static FVal F_fn_551(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	return (T1 = GetAt(P0->V[0], n_), Truthy(T1) ? T1 : n_);
}

/* onCopy, line 3649 */
static FVal F_onCopy_3(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E1826 = NewEnv(nullptr, 1);
	const FVal& c_ = C[0];
	const FVal& r_ = C[1];
	E1826->V[0] = NewObj();
	FVal steps_ = NewArr();
	for (FIter Q1(Get(c_, A.steps_)); Q1.Next();)
	{
		FVal s_ = Q1.Value;
		{
			Send(steps_, A.push_, {FObjB().Spread(s_).Set(A.id_, (T1 = Get(s_, A.id_), Put(E1826->V[0], T1, Do(F_freePart, {V(A.step_), (T2 = (Add(Get(c_, A.id_), V(A.__))), Add(T2, Do(F_inner, {Get(s_, A.id_), Get(r_, A.id_)}))), Obj({{A.steps_, steps_}})})))).End()});
		}
	}
	for (FIter Q2(steps_); Q2.Next();)
	{
		FVal s_ = Q2.Value;
		{
			for (FIter Q3(Arr({V(A.needs_), V(A.closes_)})); Q3.Next();)
			{
				FVal f_ = Q3.Value;
				{
					if (Truthy(GetAt(s_, f_)))
					{
						Put(s_, f_, Send(GetAt(s_, f_), A.map_, {Fn(F_fn_551, E1826)}));
					}
				}
			}
		}
	}
	Put(c_, A.steps_, steps_);
	return FVal();
}

/* make, line 3650 */
static FVal F_make_11(const FCall& C)
{
	const FVal& id_ = C[0];
	return Obj({{A.description_, V(K[5])}, {A.holder_, V(A.player_)}, {A.repeats_, V(A.never_)}, {A.ends_, V(A.by_itself_)}, {A.begins_, NewArr()}, {A.rewards_, NewArr()}, {A.steps_, Arr({FObjB().Set(A.id_, Do(F_freePart, {V(A.step_), (Add(id_, V(A._first_)))})).Set(A.title_, V(K[1798])).Spread(Do(F_firstGoal, {V(K[5])})).Set(A.target_, FVal(1.)).Set(A.x_, FVal(60.)).Set(A.y_, FVal(120.)).End()})}, {A.desk_, Obj({{A.shelf_, V(A.Side_)}, {A.art_, V(A.scroll_)}})}});
}

/* group, line 3650 */
static FVal F_group_13(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T2 = (T1 = Get(r_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.shelf_)), Truthy(T2) ? T2 : V(A.Quests_));
}

/* line, line 3651 */
static FVal F_line_11(const FCall& C)
{
	const FVal& r_ = C[0];
	return (Add((Add(Do(F_plural, {FVal(LenN(Get(r_, A.steps_))), V(A.step_)}), V(K[1588]))), GetAt(Obj({{A.player_, V(K[1799])}, {A.party_, V(A.party_)}, {A.group_, V(A.group_)}}), Get(r_, A.holder_))));
}

/* line 3652 */
static FVal F_fn_553(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& a_ = C[0];
	const FVal& j_ = C[1];
	return Send(P1->V[0], A.push_, FArrB().Add(Obj({{A.path_, Cat({P0->V[0], V(K[1803]), j_, V(K[1801])})}, {A.kind_, V(A.event_)}, {A.id_, Get(a_, A.event_)}})).Spread(Do(F_subjectRef, {Cat({P0->V[0], V(K[1803]), j_, V(K[1802])}), Get(a_, A.event_), Get(a_, A.subject_)})).List());
}

/* line 3652 */
static FVal F_fn_554(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& w_ = C[0];
	const FVal& j_ = C[1];
	return Do(F_planRefs, {Get(w_, A.actions_), Cat({P0->V[0], V(K[1806]), j_, V(K[1795])}), P1->V[0]});
}

/* line 3652 */
static FVal F_fn_552(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E1835 = NewEnv(P0, 1);
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	E1835->V[0] = Cat({V(K[1800]), i_});
	if (Truthy(Get(s_, A.event_)))
	{
		Send(P0->V[0], A.push_, FArrB().Add(Obj({{A.path_, (Add(E1835->V[0], V(K[1801])))}, {A.kind_, V(A.event_)}, {A.id_, Get(s_, A.event_)}})).Spread(Do(F_subjectRef, {(Add(E1835->V[0], V(K[1802]))), Get(s_, A.event_), Get(s_, A.subject_)})).List());
	}
	Send((T1 = Get(s_, A.also_), Truthy(T1) ? T1 : NewArr()), A.forEach_, {Fn(F_fn_553, E1835)});
	Do(F_condRefs, {Get(s_, A.done_when_), (Add(E1835->V[0], V(K[1804]))), P0->V[0]});
	Do(F_condRefs, {Get(s_, A.fail_when_), (Add(E1835->V[0], V(K[1805]))), P0->V[0]});
	Send((T2 = Get(s_, A.rewards_), Truthy(T2) ? T2 : NewArr()), A.forEach_, {Fn(F_fn_554, E1835)});
	return FVal();
}

/* line 3652 */
static FVal F_fn_555(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	const FVal& j_ = C[1];
	return Do(F_planRefs, {Get(w_, A.actions_), Cat({V(K[1807]), j_, V(K[1795])}), P0->V[0]});
}

/* line 3652 */
static FVal F_fn_556(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& b_ = C[0];
	const FVal& i_ = C[1];
	return Send(P0->V[0], A.push_, FArrB().Add(Obj({{A.path_, Cat({V(K[1808]), i_, V(K[1801])})}, {A.kind_, V(A.event_)}, {A.id_, Get(b_, A.event_)}})).Spread(Do(F_subjectRef, {Cat({V(K[1808]), i_, V(K[1802])}), Get(b_, A.event_), Get(b_, A.subject_)})).List());
}

/* refs, line 3652 */
static FVal F_refs_10(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E1834 = NewEnv(nullptr, 1);
	const FVal& r_ = C[0];
	E1834->V[0] = NewArr();
	Send(Get(r_, A.steps_), A.forEach_, {Fn(F_fn_552, E1834)});
	Send((T1 = Get(r_, A.rewards_), Truthy(T1) ? T1 : NewArr()), A.forEach_, {Fn(F_fn_555, E1834)});
	Send((T2 = Get(r_, A.begins_), Truthy(T2) ? T2 : NewArr()), A.forEach_, {Fn(F_fn_556, E1834)});
	Do(F_condRefs, {Get(r_, A.start_when_), V(A.start_when_), E1834->V[0]});
	Do(F_condRefs, {Get(r_, A.fail_when_), V(A.fail_when_), E1834->V[0]});
	Do(F_planRefs, {Get(r_, A.on_start_), V(A.on_start_), E1834->V[0]});
	Do(F_planRefs, {Get(r_, A.on_fail_), V(A.on_fail_), E1834->V[0]});
	if (Truthy(Get(r_, A.group_)))
	{
		Send(E1834->V[0], A.push_, {Obj({{A.path_, V(A.group_)}, {A.kind_, V(A.group_)}, {A.id_, Get(r_, A.group_)}})});
	}
	return E1834->V[0];
}

/* line 3654 */
static FVal F_fn_557(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.id_);
}

/* line 3657 */
static FVal F_fn_558(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	FVal p_ = Cat({V(K[1800]), i_});
	FVal ways_ = (Add((Add(FVal(!!Truthy(Get(s_, A.event_))), FVal(!!Truthy(Get(s_, A.done_when_))))), FVal(Is(Get(s_, A.when_over_), A.done_))));
	if ((!Same(ways_, FVal(1.))))
	{
		Send(P0->V[0], A.push_, {Obj({{A.path_, (Add(p_, V(K[1801])))}, {A.msg_, (Truthy(ways_) ? Cat({V(K[47]), Get(s_, A.title_), V(K[1811])}) : Cat({V(K[1812]), Get(s_, A.title_), V(K[34])}))}})});
	}
	for (FIter Q1((T1 = Get(s_, A.needs_), Truthy(T1) ? T1 : NewArr())); Q1.Next();)
	{
		FVal n_ = Q1.Value;
		{
			if (!Truthy(Send(P0->V[1], A.has_, {n_})))
			{
				Send(P0->V[0], A.push_, {Obj({{A.path_, (Add(p_, V(K[1813])))}, {A.msg_, Cat({V(K[47]), Get(s_, A.title_), V(K[1814])})}})});
			}
		}
	}
	if ((Is(Get(s_, A.when_over_), A.done_) && !Truthy(Get(s_, A.seconds_))))
	{
		Send(P0->V[0], A.push_, {Obj({{A.path_, (Add(p_, V(K[1647])))}, {A.msg_, Cat({V(K[47]), Get(s_, A.title_), V(K[1815])})}})});
	}
	if ((Is(Get(s_, A.counts_), A.in_order_) && !Truthy(LenN((T2 = Get(s_, A.in_order_), Truthy(T2) ? T2 : NewArr())))))
	{
		Send(P0->V[0], A.push_, {Obj({{A.path_, (Add(p_, V(K[1816])))}, {A.msg_, Cat({V(K[47]), Get(s_, A.title_), V(K[1817])})}})});
	}
	if ((Truthy(Send(Arr({V(A.different_), V(A.sum_), V(A.in_order_)}), A.includes_, {Get(s_, A.counts_)})) && !Truthy(Get(s_, A.count_key_))))
	{
		Send(P0->V[0], A.push_, {Obj({{A.path_, (Add(p_, V(K[1818])))}, {A.msg_, Cat({V(K[1819]), Get(s_, A.title_), V(K[1820])})}})});
	}
	return FVal();
}

/* line 3665 */
static FVal F_fn_559(const FCall& C)
{
	FVal T1;
	const FVal& s_ = C[0];
	return FVal(!Truthy(LenN((T1 = Get(s_, A.needs_), Truthy(T1) ? T1 : NewArr()))));
}

/* line 3665 */
static FVal F_fn_560(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.id_);
}

/* line 3665 */
static FVal F_fn_561(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return Send(P0->V[2], A.has_, {n_});
}

/* line 3666 */
static FVal F_fn_562(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	if (!Truthy(Send(P0->V[2], A.has_, {Get(s_, A.id_)})))
	{
		Send(P0->V[0], A.push_, {Obj({{A.path_, Cat({V(K[1800]), i_, V(K[1813])})}, {A.msg_, Cat({V(K[47]), Get(s_, A.title_), V(K[1821])})}})});
	}
	return FVal();
}

/* line 3667 */
static FVal F_fn_563(const FCall& C)
{
	FVal T1;
	const FVal& s_ = C[0];
	return FVal(LenN((T1 = Get(s_, A.rewards_), Truthy(T1) ? T1 : NewArr())));
}

/* issues, line 3653 */
static FVal F_issues_11(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E1840 = NewEnv(nullptr, 3);
	const FVal& r_ = C[0];
	E1840->V[0] = NewArr();
	E1840->V[1] = NewSet(Send(Get(r_, A.steps_), A.map_, {Fn(F_fn_557, E1840)}));
	if (!Truthy(LenN(Get(r_, A.steps_))))
	{
		Send(E1840->V[0], A.push_, {Obj({{A.path_, V(A.steps_)}, {A.msg_, V(K[1809])}})});
	}
	if ((Is(Get(r_, A.holder_), A.group_) && !Truthy(Get(r_, A.group_))))
	{
		Send(E1840->V[0], A.push_, {Obj({{A.path_, V(A.group_)}, {A.msg_, V(K[1810])}})});
	}
	Send(Get(r_, A.steps_), A.forEach_, {Fn(F_fn_558, E1840)});
	E1840->V[2] = NewSet(Send(Send(Get(r_, A.steps_), A.filter_, {Fn(F_fn_559, E1840)}), A.map_, {Fn(F_fn_560, E1840)}));
	{
		double k_ = 0.;
		for (; (k_ < LenN(Get(r_, A.steps_))); void((k_++)))
		{
			for (FIter Q1(Get(r_, A.steps_)); Q1.Next();)
			{
				FVal s_ = Q1.Value;
				{
					if ((!Truthy(Send(E1840->V[2], A.has_, {Get(s_, A.id_)})) && (Ge(LenN(Send((T1 = Get(s_, A.needs_), Truthy(T1) ? T1 : NewArr()), A.filter_, {Fn(F_fn_561, E1840)})), (T2 = Get(s_, A.needs_count_), Truthy(T2) ? T2 : FVal(LenN((T3 = Get(s_, A.needs_), Truthy(T3) ? T3 : NewArr()))))))))
					{
						Send(E1840->V[2], A.add_, {Get(s_, A.id_)});
					}
				}
			}
		}
	}
	Send(Get(r_, A.steps_), A.forEach_, {Fn(F_fn_562, E1840)});
	if ((!Truthy(LenN((T4 = Get(r_, A.rewards_), Truthy(T4) ? T4 : NewArr()))) && !Truthy(Send(Get(r_, A.steps_), A.some_, {Fn(F_fn_563, E1840)}))))
	{
		Send(E1840->V[0], A.push_, {Obj({{A.path_, V(A.rewards_)}, {A.msg_, V(K[1822])}, {A.level_, V(A.warning_)}})});
	}
	return E1840->V[0];
}

/* make, line 3673 */
static FVal F_make_12(const FCall& C)
{
	return Obj({{A.holder_, V(A.character_)}, {A.kind_, V(A.tree_)}, {A.price_, Obj({{A.item_, V(A.coin_)}, {A.per_weight_, FVal(100.)}, {A.growth_, FVal(0.04)}})}, {A.nodes_, Obj({{A.root_, Obj({{A.id_, V(A.root_)}, {A.title_, V(A.Start_)}, {A.x_, FVal(0.)}, {A.y_, FVal(0.)}, {A.ranks_, FVal(1.)}, {A.weight_, FVal(0.)}, {A.entry_, FVal(true)}, {A.desk_, Obj({{A.art_, V(A.star_)}})}})}})}, {A.links_, NewArr()}, {A.desk_, NewObj()}});
}

/* group, line 3673 */
static FVal F_group_14(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return (T1 = GetAt(Obj({{A.tree_, V(A.Trees_)}, {A.ladder_, V(A.Ladders_)}, {A.collection_, V(A.Collections_)}}), Get(r_, A.kind_)), Truthy(T1) ? T1 : V(A.Tracks_));
}

/* line, line 3674 */
static FVal F_line_12(const FCall& C)
{
	const FVal& r_ = C[0];
	return GetAt(Obj({{A.tree_, Cat({Do(F_plural, {FVal(LenN(Keys(Get(r_, A.nodes_)))), V(A.rank_)})})}, {A.ladder_, Cat({Do(F_plural, {FVal(LenN(Keys(Get(r_, A.nodes_)))), V(A.milestone_)})})}, {A.collection_, Cat({Do(F_plural, {FVal(LenN(Keys(Get(r_, A.nodes_)))), V(A.entry_), V(A.entries_)})})}}), Get(r_, A.kind_));
}

/* line 3675 */
static FVal F_fn_564(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& b_ = C[0];
	const FVal& i_ = C[1];
	return Send(P1->V[0], A.push_, {Obj({{A.path_, Cat({V(K[1636]), Get(P0->V[0], A.id_), V(K[1826]), i_, V(K[1740])})}, {A.kind_, V(A.attribute_)}, {A.id_, Get(b_, A.attribute_)}})});
}

/* refs, line 3675 */
static FVal F_refs_11(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E1854 = NewEnv(nullptr, 1);
	const FVal& r_ = C[0];
	E1854->V[0] = NewArr();
	if (Truthy((T1 = Get(r_, A.price_), IsNil(T1) ? FVal() : Get(T1, A.item_))))
	{
		Send(E1854->V[0], A.push_, {Obj({{A.path_, V(K[1823])}, {A.kind_, V(A.item_)}, {A.id_, Get(Get(r_, A.price_), A.item_)}})});
	}
	if (Truthy((T2 = Get(r_, A.counts_), IsNil(T2) ? FVal() : Get(T2, A.event_))))
	{
		Send(E1854->V[0], A.push_, FArrB().Add(Obj({{A.path_, V(K[1824])}, {A.kind_, V(A.event_)}, {A.id_, Get(Get(r_, A.counts_), A.event_)}})).Spread(Do(F_subjectRef, {V(K[1825]), Get(Get(r_, A.counts_), A.event_), Get(Get(r_, A.counts_), A.subject_)})).List());
	}
	for (FIter Q1(Values(Get(r_, A.nodes_))); Q1.Next();)
	{
		FEnvPtr E1855 = NewEnv(E1854, 1);
		E1855->V[0] = Q1.Value;
		Send((T3 = Get(E1855->V[0], A.bonus_), Truthy(T3) ? T3 : NewArr()), A.forEach_, {Fn(F_fn_564, E1855)});
		Do(F_planRefs, {Get(E1855->V[0], A.rewards_), Cat({V(K[1636]), Get(E1855->V[0], A.id_), V(K[1827])}), E1854->V[0]});
		Do(F_condRefs, {Get(E1855->V[0], A.only_when_), Cat({V(K[1636]), Get(E1855->V[0], A.id_), V(K[1758])}), E1854->V[0]});
	}
	return E1854->V[0];
}

/* line 3680 */
static FVal F_fn_565(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return FVal((Gt(Do(F_priceOf, {P0->V[0], n_, FVal(0.)}), 0.)));
}

/* line 3681 */
static FVal F_fn_566(const FCall& C)
{
	const FVal& n_ = C[0];
	return Get(n_, A.entry_);
}

/* line 3681 */
static FVal F_fn_567(const FCall& C)
{
	const FVal& n_ = C[0];
	return Get(n_, A.id_);
}

/* issues, line 3676 */
static FVal F_issues_12(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E1858 = NewEnv(nullptr, 1);
	E1858->V[0] = C[0];
	FVal o_ = NewArr();
	FVal N_ = Get(E1858->V[0], A.nodes_);
	if (Is(Get(E1858->V[0], A.kind_), A.ladder_))
	{
		FVal at_ = NewObj();
		for (FIter Q1(Values(N_)); Q1.Next();)
		{
			FVal n_ = Q1.Value;
			if ((!(Ge(Get(n_, A.at_), 1.)) || !IsInteger(Get(n_, A.at_))))
			{
				Send(o_, A.push_, {Obj({{A.path_, Cat({V(K[1636]), Get(n_, A.id_), V(K[1828])})}, {A.msg_, V(K[1829])}})});
			}
			else
			{
				if (Truthy(GetAt(at_, Get(n_, A.at_))))
				{
					Send(o_, A.push_, {Obj({{A.path_, Cat({V(K[1636]), Get(n_, A.id_), V(K[1828])})}, {A.msg_, Cat({GetAt(at_, Get(n_, A.at_)), V(K[1830])})}})});
				}
			}
			(T1 = at_, T2 = Get(n_, A.at_), T3 = Get(T1, T2), Truthy(T3) ? T3 : Put(T1, T2, Get(n_, A.title_)));
		}
	}
	if (!Is(Get(E1858->V[0], A.kind_), A.tree_))
	{
		return o_;
	}
	if ((!Truthy((T4 = Get(E1858->V[0], A.price_), IsNil(T4) ? FVal() : Get(T4, A.item_))) && Truthy(Send(Values(N_), A.some_, {Fn(F_fn_565, E1858)}))))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(K[1823])}, {A.msg_, V(K[1831])}})});
	}
	FVal reach_ = NewSet(Send(Send(Values(N_), A.filter_, {Fn(F_fn_566, E1858)}), A.map_, {Fn(F_fn_567, E1858)}));
	if (!Truthy(Get(reach_, A.size_)))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.nodes_)}, {A.msg_, V(K[1832])}})});
	}
	{
		double k_ = 0.;
		FVal grow_ = FVal(true);
		for (; (Truthy(grow_) && (k_ < 200.)); void((k_++)))
		{
			(grow_ = FVal(false));
			for (FIter Q2(Get(E1858->V[0], A.links_)); Q2.Next();)
			{
				const FVal Q3 = AsList(Q2.Value);
				FVal a_ = ItemAt(Q3, 0);
				FVal b_ = ItemAt(Q3, 1);
				if ((Truthy(Send(reach_, A.has_, {a_})) && !Truthy(Send(reach_, A.has_, {b_}))))
				{
					Send(reach_, A.add_, {b_});
					(grow_ = FVal(true));
				}
				if ((Truthy(Send(reach_, A.has_, {b_})) && !Truthy(Send(reach_, A.has_, {a_}))))
				{
					Send(reach_, A.add_, {a_});
					(grow_ = FVal(true));
				}
			}
		}
	}
	for (FIter Q4(Values(N_)); Q4.Next();)
	{
		FVal n_ = Q4.Value;
		{
			if (!Truthy(Send(reach_, A.has_, {Get(n_, A.id_)})))
			{
				Send(o_, A.push_, {Obj({{A.path_, (Add(V(K[1636]), Get(n_, A.id_)))}, {A.msg_, Cat({V(K[1833]), Get(n_, A.title_), V(K[1834])})}, {A.level_, V(A.warning_)}})});
			}
		}
	}
	return o_;
}

/* group, line 3688 */
static FVal F_group_15(const FCall& C)
{
	return V(A.Rules_);
}

/* make, line 3689 */
static FVal F_make_13(const FCall& C)
{
	return Obj({{A.description_, V(K[5])}, {A.when_, Obj({{A.all_, Arr({Obj({{A.ask_, V(A.item_count_)}, {A.item_, V(A.coin_)}, {A.at_least_, FVal(1.)}})})}})}, {A.do_, NewArr()}});
}

/* line, line 3689 */
static FVal F_line_13(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return (Truthy(Get(r_, A.settle_)) ? V(A.Settlement_) : Do(F_plural, {FVal(LenN((T1 = Get(r_, A.do_), Truthy(T1) ? T1 : NewArr()))), V(A.action_)}));
}

/* refs, line 3690 */
static FVal F_refs_12(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	FVal o_ = Do(F_condRefs, {Get(r_, A.when_), V(A.when_), NewArr()});
	Do(F_planRefs, {Get(r_, A.do_), V(A.do_), o_});
	if (Truthy((T1 = Get(r_, A.settle_), IsNil(T1) ? FVal() : Get(T1, A.pays_))))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(K[1835])}, {A.kind_, V(A.item_)}, {A.id_, Get(Get(r_, A.settle_), A.pays_)}})});
	}
	return o_;
}

/* line 3691 */
static FVal F_fn_568(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	return Call(P2->V[1], {x_, Do(F_joinPath, {P1->V[0], (Add((Add(P0->V[0], V(K[27]))), i_))})});
}

/* walk, line 3691 */
static FVal F_walk_7(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E1877 = NewEnv(P0, 1);
	const FVal& c_ = C[0];
	E1877->V[0] = C[1];
	if (!Truthy(c_))
	{
		return FVal();
	}
	for (FIter Q1(Arr({V(A.all_), V(A.any_)})); Q1.Next();)
	{
		FEnvPtr E1878 = NewEnv(E1877, 1);
		E1878->V[0] = Q1.Value;
		{
			if (Truthy(GetAt(c_, E1878->V[0])))
			{
				if ((!Truthy(LenN(GetAt(c_, E1878->V[0]))) && !Is(E1877->V[0], A.when_)))
				{
					Send(P0->V[0], A.push_, {Obj({{A.path_, E1877->V[0]}, {A.msg_, (Is(E1878->V[0], A.any_) ? V(K[1836]) : V(K[1837]))}, {A.level_, V(A.warning_)}})});
				}
				Send(GetAt(c_, E1878->V[0]), A.forEach_, {Fn(F_fn_568, E1878)});
			}
		}
	}
	if (Truthy(Get(c_, A.not_)))
	{
		Call(P0->V[1], {Get(c_, A.not_), Do(F_joinPath, {E1877->V[0], V(A.not_)})});
	}
	return FVal();
}

/* issues, line 3691 */
static FVal F_issues_13(const FCall& C)
{
	FVal T1;
	FEnvPtr E1876 = NewEnv(nullptr, 2);
	const FVal& r_ = C[0];
	E1876->V[0] = NewArr();
	E1876->V[1] = Fn(F_walk_7, E1876);
	Call(E1876->V[1], {Get(r_, A.when_), V(A.when_)});
	if ((!Truthy(LenN((T1 = Get(r_, A.do_), Truthy(T1) ? T1 : NewArr()))) && !Truthy(Get(r_, A.settle_))))
	{
		Send(E1876->V[0], A.push_, {Obj({{A.path_, V(A.do_)}, {A.msg_, V(K[1838])}, {A.level_, V(A.warning_)}})});
	}
	return E1876->V[0];
}

/* group, line 3693 */
static FVal F_group_16(const FCall& C)
{
	return V(A.Facts_);
}

/* make, line 3693 */
static FVal F_make_14(const FCall& C)
{
	return Obj({{A.starts_, FVal(0.)}, {A.least_, FVal(0.)}, {A.most_, FVal(10.)}, {A.holder_, V(A.player_)}, {A.seen_by_, V(A.owner_)}});
}

/* line, line 3693 */
static FVal F_line_14(const FCall& C)
{
	const FVal& r_ = C[0];
	return Cat({Do(F_fmt, {Get(r_, A.least_)}), V(K[1212]), Do(F_fmt, {Get(r_, A.most_)}), V(K[1588]), Get(r_, A.holder_)});
}

/* line 3693 */
static FVal F_fn_569(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal((!IsNil(GetAt(P0->V[0], k_)) && !IsInteger(GetAt(P0->V[0], k_))));
}

/* line 3693 */
static FVal F_fn_570(const FCall& C)
{
	const FVal& k_ = C[0];
	return Obj({{A.path_, k_}, {A.msg_, V(K[1198])}});
}

/* issues, line 3693 */
static FVal F_issues_14(const FCall& C)
{
	FEnvPtr E1884 = NewEnv(nullptr, 1);
	E1884->V[0] = C[0];
	return FArrB().Spread((((Lt(Get(E1884->V[0], A.starts_), Get(E1884->V[0], A.least_))) || (Gt(Get(E1884->V[0], A.starts_), Get(E1884->V[0], A.most_)))) ? Arr({Obj({{A.path_, V(A.starts_)}, {A.msg_, V(K[1839])}})}) : NewArr())).Spread(Send(Send(Arr({V(A.starts_), V(A.least_), V(A.most_)}), A.filter_, {Fn(F_fn_569, E1884)}), A.map_, {Fn(F_fn_570, E1884)})).End();
}

/* group, line 3694 */
static FVal F_group_17(const FCall& C)
{
	return V(A.Events_);
}

/* make, line 3694 */
static FVal F_make_15(const FCall& C)
{
	return Obj({{A.unit_, V(A.times_)}, {A.data_, NewObj()}, {A.from_, V(A.game_)}});
}

/* line, line 3694 */
static FVal F_line_15(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T1 = Cat({V(K[1840]), Get(r_, A.from_)}), Add(T1, (Truthy(LenN(Keys((T2 = Get(r_, A.data_), Truthy(T2) ? T2 : NewObj())))) ? Cat({V(K[1588]), Send(Send(Keys(Get(r_, A.data_)), A.map_, {P->words_}), A.join_, {V(K[1465])})}) : V(K[5]))));
}

/* issues, line 3694 */
static FVal F_issues_15(const FCall& C)
{
	const FVal& r_ = C[0];
	return (((Truthy(GetAt(P->MOD_, Get(r_, A.from_))) && !Truthy(Do(F_reporterOf, {Get(r_, A.id_)}))) && !Truthy(Do(F_reportedIn, {Get(r_, A.id_)}))) ? Arr({Obj({{A.path_, V(A.from_)}, {A.msg_, Cat({Get(GetAt(P->MOD_, Get(r_, A.from_)), A.title_), V(K[1841])})}, {A.level_, V(A.warning_)}})}) : NewArr());
}

/* group, line 3695 */
static FVal F_group_18(const FCall& C)
{
	return V(A.Settings_);
}

/* make, line 3695 */
static FVal F_make_16(const FCall& C)
{
	return Obj({{A.value_, FVal(1.)}, {A.unit_, V(K[5])}, {A.least_, FVal(0.)}, {A.most_, FVal(100.)}, {A.places_, NewObj()}, {A.pinned_, NewObj()}});
}

/* line, line 3695 */
static FVal F_line_16(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return Cat({Do(F_fmt, {Get(r_, A.value_)}), V(K[6]), (T1 = Get(r_, A.unit_), Truthy(T1) ? T1 : V(K[5]))});
}

/* line 3695 */
static FVal F_fn_571(const FCall& C)
{
	const FVal& p_ = C[0];
	return Obj({{A.path_, (Add(V(K[1842]), p_))}, {A.kind_, V(A.place_)}, {A.id_, p_}, {A.keyed_, FVal(true)}});
}

/* refs, line 3695 */
static FVal F_refs_13(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return Send(Keys((T1 = Get(r_, A.places_), Truthy(T1) ? T1 : NewObj())), A.map_, {Fn(F_fn_571, nullptr)});
}

/* group, line 3696 */
static FVal F_group_19(const FCall& C)
{
	return V(A.Schedules_);
}

/* make, line 3696 */
static FVal F_make_17(const FCall& C)
{
	return Obj({{A.every_, V(A.day_)}, {A.at_, FVal(6.)}, {A.do_, NewArr()}, {A.lanes_, FVal(1.)}});
}

/* line, line 3696 */
static FVal F_line_17(const FCall& C)
{
	const FVal& r_ = C[0];
	return (Is(Get(r_, A.every_), A.day_) ? Cat({V(K[1843]), Send(ToText(Get(r_, A.at_)), A.padStart_, {FVal(2.), V(K[30])}), V(K[1844])}) : Cat({V(K[1845]), Do(F_timeText, {Get(r_, A.seconds_)})}));
}

/* refs, line 3696 */
static FVal F_refs_14(const FCall& C)
{
	const FVal& r_ = C[0];
	return FArrB().Spread(Do(F_planRefs, {Get(r_, A.do_), V(A.do_), NewArr()})).Spread(Do(F_condRefs, {Get(r_, A.when_), V(A.when_), NewArr()})).End();
}

/* group, line 3697 */
static FVal F_group_20(const FCall& C)
{
	return V(A.Groups_);
}

/* make, line 3697 */
static FVal F_make_18(const FCall& C)
{
	return Obj({{A.members_, NewArr()}, {A.most_, FVal(8.)}});
}

/* line, line 3697 */
static FVal F_line_18(const FCall& C)
{
	const FVal& r_ = C[0];
	return Do(F_plural, {FVal(LenN(Get(r_, A.members_))), V(A.member_)});
}

/* line 3701 */
static FVal F_fn_573(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return Obj({{A.path_, Cat({V(K[1800]), P0->V[0], V(K[1852]), m_})}, {A.kind_, V(A.modifier_)}, {A.id_, m_}, {A.keyed_, FVal(true)}});
}

/* line 3701 */
static FVal F_fn_574(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	const FVal& j_ = C[1];
	return Obj({{A.path_, Cat({V(K[1800]), P0->V[0], V(K[1853]), j_, V(K[1854])})}, {A.kind_, Get(k_, A.kind_)}, {A.id_, Get(k_, A.id_)}});
}

/* line 3701 */
static FVal F_fn_572(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E1904 = NewEnv(nullptr, 1);
	const FVal& s_ = C[0];
	E1904->V[0] = C[1];
	return FArrB().Spread(Do(F_planRefs, {Get(s_, A.do_), Cat({V(K[1800]), E1904->V[0], V(K[1846])}), NewArr()})).Spread(Do(F_one, {Cat({V(K[1800]), E1904->V[0], V(K[1847])}), V(A.dialogue_), Get(s_, A.talk_), FVal(true)})).Spread(Do(F_one, {Cat({V(K[1800]), E1904->V[0], V(K[1848])}), V(A.rule_), Get(s_, A.rule_), FVal(true)})).Spread(Do(F_one, {Cat({V(K[1800]), E1904->V[0], V(K[1849])}), V(A.recipe_), Get(s_, A.recipe_), FVal(true)})).Spread(Do(F_one, {Cat({V(K[1800]), E1904->V[0], V(K[1850])}), V(A.item_), Get(s_, A.use_), FVal(true)})).Spread(Do(F_one, {Cat({V(K[1800]), E1904->V[0], V(K[1851])}), V(A.action_), Get(s_, A.press_), FVal(true)})).Spread(Send(Keys((T1 = Get(s_, A.stacks_), Truthy(T1) ? T1 : NewObj())), A.map_, {Fn(F_fn_573, E1904)})).Spread(Send((T2 = Get(s_, A.shows_), Truthy(T2) ? T2 : NewArr()), A.map_, {Fn(F_fn_574, E1904)})).End();
}

/* refs, line 3701 */
static FVal F_refs_15(const FCall& C)
{
	const FVal& r_ = C[0];
	return Send(Get(r_, A.steps_), A.flatMap_, {Fn(F_fn_572, nullptr)});
}

/* line 3703 */
static FVal F_fn_575(const FCall& C)
{
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.path_, (Add(V(K[1857]), i_))}, {A.kind_, V(A.place_)}, {A.id_, p_}});
}

/* line 3704 */
static FVal F_fn_577(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.path_, Cat({V(K[1858]), Get(P0->V[0], A.id_), V(K[1852]), i_, V(K[1683])})}, {A.kind_, V(A.item_)}, {A.id_, Get(s_, A.item_)}});
}

/* line 3704 */
static FVal F_fn_576(const FCall& C)
{
	FEnvPtr E1909 = NewEnv(nullptr, 1);
	E1909->V[0] = C[0];
	return FArrB().Add(Obj({{A.path_, Cat({V(K[1858]), Get(E1909->V[0], A.id_), V(K[1859])})}, {A.kind_, V(A.container_)}, {A.id_, Get(E1909->V[0], A.def_)}})).Spread(Send(Get(E1909->V[0], A.stacks_), A.map_, {Fn(F_fn_577, E1909)})).End();
}

/* line 3705 */
static FVal F_fn_580(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& a_ = C[0];
	return Obj({{A.path_, Cat({V(K[1860]), P1->V[0], V(K[27]), P0->V[0], V(K[27]), a_})}, {A.kind_, V(A.attribute_)}, {A.id_, a_}, {A.keyed_, FVal(true)}});
}

/* line 3705 */
static FVal F_fn_579(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E1912 = NewEnv(P0, 1);
	E1912->V[0] = C[0];
	return Send(Keys((T1 = GetAt(P0->V[1], E1912->V[0]), Truthy(T1) ? T1 : NewObj())), A.map_, {Fn(F_fn_580, E1912)});
}

/* line 3705 */
static FVal F_fn_582(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& t_ = C[0];
	return Obj({{A.path_, Cat({V(K[1860]), P1->V[0], V(K[27]), P0->V[0], V(K[27]), t_})}, {A.kind_, V(A.track_)}, {A.id_, t_}, {A.keyed_, FVal(true)}});
}

/* line 3705 */
static FVal F_fn_581(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E1914 = NewEnv(P0, 1);
	E1914->V[0] = C[0];
	return Send(Keys((T1 = GetAt(P0->V[1], E1914->V[0]), Truthy(T1) ? T1 : NewObj())), A.map_, {Fn(F_fn_582, E1914)});
}

/* line 3705 */
static FVal F_fn_583(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& L_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.path_, Cat({V(K[1860]), P0->V[0], V(K[1862]), i_, V(K[1669])})}, {A.kind_, V(A.effect_)}, {A.id_, Get(L_, A.effect_)}});
}

/* line 3705 */
static FVal F_fn_578(const FCall& C)
{
	FVal T1;
	FEnvPtr E1911 = NewEnv(nullptr, 2);
	const FVal Q1 = AsList(C[0]);
	E1911->V[0] = ItemAt(Q1, 0);
	E1911->V[1] = ItemAt(Q1, 1);
	return FArrB().Add(Obj({{A.path_, Cat({V(K[1860]), E1911->V[0], V(K[1861])})}, {A.kind_, V(A.set_)}, {A.id_, Get(E1911->V[1], A.set_)}})).Spread(Send(Arr({V(A.pool_), V(A.earned_)}), A.flatMap_, {Fn(F_fn_579, E1911)})).Spread(Send(Arr({V(A.ranks_), V(A.known_)}), A.flatMap_, {Fn(F_fn_581, E1911)})).Spread(Send((T1 = Get(E1911->V[1], A.live_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_583, E1911)})).End();
}

/* line 3706 */
static FVal F_fn_584(const FCall& C)
{
	const FVal& id_ = C[0];
	return Obj({{A.path_, (Add(V(K[1863]), id_))}, {A.kind_, V(A.object_)}, {A.id_, id_}, {A.keyed_, FVal(true)}});
}

/* as, line 3707 */
static FVal F_as_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return (Add(Send(P0->V[0], A.slice_, {FVal(0.), (Add(Send(P0->V[0], A.indexOf_, {V(K[1272])}), FVal(1.)))}), v_));
}

/* line 3707 */
static FVal F_fn_585(const FCall& C)
{
	FEnvPtr E1918 = NewEnv(nullptr, 1);
	E1918->V[0] = C[0];
	return Obj({{A.path_, (Add(V(K[1864]), E1918->V[0]))}, {A.kind_, V(A.fact_)}, {A.id_, Send(E1918->V[0], A.slice_, {(Add(Send(E1918->V[0], A.indexOf_, {V(K[1272])}), FVal(1.)))})}, {A.keyed_, FVal(true)}, {A.as_, Fn(F_as_1, E1918)}});
}

/* refs, line 3702 */
static FVal F_refs_16(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal Q1 = C[0];
	FVal w_ = Get(Q1, A.data_);
	return FArrB().Spread(Send((T1 = Get(w_, A.near_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_575, nullptr)})).Spread(Send(Values(Get(w_, A.bags_)), A.flatMap_, {Fn(F_fn_576, nullptr)})).Spread(Send(Entries(Get(w_, A.owners_)), A.flatMap_, {Fn(F_fn_578, nullptr)})).Spread(Send(Keys((T2 = Get(w_, A.objects_), Truthy(T2) ? T2 : NewObj())), A.map_, {Fn(F_fn_584, nullptr)})).Spread(Send(Keys((T3 = Get(w_, A.facts_), Truthy(T3) ? T3 : NewObj())), A.map_, {Fn(F_fn_585, nullptr)})).End();
}

void Hoist_OneCommit()
{
	P->commit_ = Fn(F_commit, nullptr);
	P->settleAfter_ = Fn(F_settleAfter, nullptr);
	P->keep_ = Fn(F_keep, nullptr);
	P->eventText_ = Fn(F_eventText, nullptr);
	P->talkStart_ = Fn(F_talkStart, nullptr);
	P->talkEnter_ = Fn(F_talkEnter, nullptr);
	P->talkView_ = Fn(F_talkView, nullptr);
	P->vitals_ = Fn(F_vitals, nullptr);
	P->lifeOf_ = Fn(F_lifeOf, nullptr);
	P->fit_ = Fn(F_fit, nullptr);
	P->effectSay_ = Fn(F_effectSay, nullptr);
	P->lootLoop_ = Fn(F_lootLoop, nullptr);
	P->talkIssues_ = Fn(F_talkIssues, nullptr);
	P->forgetIn_ = Fn(F_forgetIn, nullptr);
}

#pragma optimize("", off)
void Main_OneCommit()
{
	{
		P->ledgerSeq_ = FVal(0.);
		P->EVENT_MOD_ = Obj({{A.item_, V(A.items_)}, {A.attribute_, V(A.attributes_)}, {A.effect_, V(A.effects_)}, {A.loot_, V(A.loot_)}, {A.dialogue_, V(A.dialogue_)}, {A.quest_, V(A.quests_)}, {A.track_, V(A.progression_)}, {A.fact_, V(A.rules_)}, {A.event_, V(A.rules_)}, {A.object_, V(A.interactions_)}, {A.action_, V(A.dynamic_)}, {A.director_, V(A.director_)}, {A.scenario_, V(A.scenarios_)}, {A.site_, V(A.simulation_)}});
	}
	{
		P->edgesFrom_ = Fn(F_edgesFrom, nullptr);
		P->talkText_ = Fn(F_talkText, nullptr);
		P->fillText_ = Fn(F_fillText, nullptr);
		P->entryOf_ = Fn(F_entryOf, nullptr);
		P->menuAt_ = Fn(F_menuAt, nullptr);
		P->talkX_ = Fn(F_talkX, nullptr);
		P->talkGo_ = Fn(F_talkGo, nullptr);
	}
	{
		P->people_ = Fn(F_people, nullptr);
		P->sharers_ = Fn(F_sharers, nullptr);
		P->partner_ = Fn(F_partner, nullptr);
		P->foeOf_ = Fn(F_foeOf, nullptr);
		P->poolsOf_ = Fn(F_poolsOf, nullptr);
		P->wearDef_ = Fn(F_wearDef, nullptr);
		P->stepTags_ = Fn(F_stepTags, nullptr);
		P->mainPool_ = Fn(F_mainPool, nullptr);
		P->valuesOf_ = Fn(F_valuesOf, nullptr);
		P->like_ = Fn(F_like, nullptr);
		P->likeAttr_ = Fn(F_likeAttr, nullptr);
		P->money_ = Fn(F_money, nullptr);
		P->FITS_ = Obj({{A.item_, Fn(F_item_1, nullptr)}, {A.attribute_, P->likeAttr_}, {A.effect_, Fn(F_effect_1, nullptr)}, {A.loot_, Fn(F_loot_1, nullptr)}, {A.dialogue_, Fn(F_dialogue_1, nullptr)}, {A.quest_, Fn(F_quest_1, nullptr)}, {A.track_, Fn(F_track_1, nullptr)}, {A.fact_, Fn(F_fact_1, nullptr)}, {A.event_, Fn(F_event_1, nullptr)}, {A.group_, Fn(F_group_3, nullptr)}, {A.object_, Fn(F_object_1, nullptr)}, {A.set_, Fn(F_set_2, nullptr)}, {A.makes_, Fn(F_makes_1, nullptr)}, {A.place_, Fn(F_place_1, nullptr)}, {A.who_, Fn(F_who_2, nullptr)}, {A.station_, Fn(F_station_1, nullptr)}});
		P->firstGoal_ = Fn(F_firstGoal, nullptr);
		P->placeName_ = Fn(F_placeName, nullptr);
		P->placeList_ = Fn(F_placeList, nullptr);
		P->stationList_ = Fn(F_stationList, nullptr);
		P->firstPlace_ = Fn(F_firstPlace, nullptr);
		P->labelList_ = Fn(F_labelList, nullptr);
	}
	{
		P->listRefs_ = Fn(F_listRefs, nullptr);
		P->span_ = Fn(F_span, nullptr);
		P->timeText_ = Fn(F_timeText, nullptr);
		Do(F_defineKind, {V(A.item_), Obj({{A.mod_, V(A.items_)}, {A.one_, V(A.item_)}, {A.many_, V(A.Items_)}, {A.icon_, V(A.box_)}, {A.make_, Fn(F_make_2, nullptr)}, {A.group_, Fn(F_group_4, nullptr)}, {A.line_, Fn(F_line_2, nullptr)}, {A.refs_, Fn(F_refs_2, nullptr)}, {A.issues_, Fn(F_issues_2, nullptr)}})});
		Do(F_defineKind, {V(A.container_), Obj({{A.mod_, V(A.items_)}, {A.one_, V(A.container_)}, {A.many_, V(A.Containers_)}, {A.icon_, V(A.grid_)}, {A.make_, Fn(F_make_3, nullptr)}, {A.group_, Fn(F_group_5, nullptr)}, {A.line_, Fn(F_line_3, nullptr)}, {A.issues_, Fn(F_issues_3, nullptr)}})});
		Do(F_defineKind, {V(A.recipe_), Obj({{A.mod_, V(A.items_)}, {A.one_, V(A.recipe_)}, {A.many_, V(A.Recipes_)}, {A.icon_, V(A.flask_)}, {A.make_, Fn(F_make_4, nullptr)}, {A.group_, Fn(F_group_6, nullptr)}, {A.line_, Fn(F_line_4, nullptr)}, {A.refs_, Fn(F_refs_3, nullptr)}, {A.issues_, Fn(F_issues_4, nullptr)}})});
		Do(F_defineKind, {V(A.set_), Obj({{A.mod_, V(A.attributes_)}, {A.one_, V(A.owner_)}, {A.many_, V(A.Owners_)}, {A.icon_, V(A.user_)}, {A.make_, Fn(F_make_5, nullptr)}, {A.group_, Fn(F_group_7, nullptr)}, {A.line_, Fn(F_line_5, nullptr)}, {A.refs_, Fn(F_refs_4, nullptr)}, {A.issues_, Fn(F_issues_5, nullptr)}})});
		Do(F_defineKind, {V(A.attribute_), Obj({{A.mod_, V(A.attributes_)}, {A.one_, V(A.attribute_)}, {A.many_, V(A.Attributes_)}, {A.icon_, V(A.sliders_)}, {A.make_, Fn(F_make_6, nullptr)}, {A.group_, Fn(F_group_8, nullptr)}, {A.line_, Fn(F_line_6, nullptr)}, {A.refs_, Fn(F_refs_5, nullptr)}, {A.issues_, Fn(F_issues_6, nullptr)}})});
		P->partRefs_ = Fn(F_partRefs, nullptr);
		Do(F_defineKind, {V(A.effect_), Obj({{A.mod_, V(A.effects_)}, {A.one_, V(A.effect_)}, {A.many_, V(A.Effects_)}, {A.icon_, V(A.bolt_)}, {A.make_, Fn(F_make_7, nullptr)}, {A.group_, Fn(F_group_9, nullptr)}, {A.line_, Fn(F_line_7, nullptr)}, {A.refs_, Fn(F_refs_6, nullptr)}, {A.issues_, Fn(F_issues_7, nullptr)}})});
		Do(F_defineKind, {V(A.use_), Obj({{A.mod_, V(A.effects_)}, {A.one_, V(A.ability_)}, {A.many_, V(A.Abilities_)}, {A.icon_, V(A.spark_)}, {A.make_, Fn(F_make_8, nullptr)}, {A.group_, Fn(F_group_10, nullptr)}, {A.line_, Fn(F_line_8, nullptr)}, {A.refs_, Fn(F_refs_7, nullptr)}, {A.issues_, Fn(F_issues_8, nullptr)}})});
		P->rewardItem_ = Fn(F_rewardItem, nullptr);
		Do(F_defineKind, {V(A.loot_), Obj({{A.mod_, V(A.loot_)}, {A.one_, V(K[1753])}, {A.many_, V(K[1754])}, {A.icon_, V(A.chest_)}, {A.make_, Fn(F_make_9, nullptr)}, {A.group_, Fn(F_group_11, nullptr)}, {A.line_, Fn(F_line_9, nullptr)}, {A.refs_, Fn(F_refs_8, nullptr)}, {A.issues_, Fn(F_issues_9, nullptr)}, {A.onCopy_, Fn(F_onCopy_1, nullptr)}})});
		P->NODE_ = Obj({{A.start_, Obj({{A.label_, V(A.Start_)}, {A.icon_, V(A.flag_)}, {A.tone_, V(K[1779])}, {A.sub_, V(K[1780])}})}, {A.line_, Obj({{A.label_, V(A.Line_)}, {A.icon_, V(A.speech_)}, {A.tone_, V(K[1781])}, {A.sub_, V(K[1782])}})}, {A.option_, Obj({{A.label_, V(A.Answer_)}, {A.icon_, V(A.arrow_)}, {A.tone_, V(K[387])}, {A.sub_, V(K[1783])}})}, {A.check_, Obj({{A.label_, V(A.Check_)}, {A.icon_, V(A.branch_)}, {A.tone_, V(K[1784])}, {A.sub_, V(K[1785])}})}, {A.roll_, Obj({{A.label_, V(A.Roll_)}, {A.icon_, V(A.dice_)}, {A.tone_, V(K[1786])}, {A.sub_, V(K[1787])}})}, {A.step_, Obj({{A.label_, V(A.Action_)}, {A.icon_, V(A.bolt_)}, {A.tone_, V(K[1788])}, {A.sub_, V(K[1789])}})}, {A.call_, Obj({{A.label_, V(A.Scene_)}, {A.icon_, V(A.book_)}, {A.tone_, V(K[1790])}, {A.sub_, V(K[1791])}})}, {A.end_, Obj({{A.label_, V(A.End_)}, {A.icon_, V(A.stop_)}, {A.tone_, V(K[1792])}, {A.sub_, V(K[1793])}})}});
		Do(F_defineKind, {V(A.dialogue_), Obj({{A.mod_, V(A.dialogue_)}, {A.one_, V(A.conversation_)}, {A.many_, V(A.Conversations_)}, {A.icon_, V(A.speech_)}, {A.make_, Fn(F_make_10, nullptr)}, {A.onCopy_, Fn(F_onCopy_2, nullptr)}, {A.group_, Fn(F_group_12, nullptr)}, {A.line_, Fn(F_line_10, nullptr)}, {A.refs_, Fn(F_refs_9, nullptr)}, {A.issues_, Fn(F_issues_10, nullptr)}})});
		Do(F_defineKind, {V(A.quest_), Obj({{A.mod_, V(A.quests_)}, {A.one_, V(A.quest_)}, {A.many_, V(A.Quests_)}, {A.icon_, V(A.flag_)}, {A.onCopy_, Fn(F_onCopy_3, nullptr)}, {A.make_, Fn(F_make_11, nullptr)}, {A.group_, Fn(F_group_13, nullptr)}, {A.line_, Fn(F_line_11, nullptr)}, {A.refs_, Fn(F_refs_10, nullptr)}, {A.issues_, Fn(F_issues_11, nullptr)}})});
		Do(F_defineKind, {V(A.track_), Obj({{A.mod_, V(A.progression_)}, {A.one_, V(A.track_)}, {A.many_, V(A.Tracks_)}, {A.icon_, V(A.tree_)}, {A.make_, Fn(F_make_12, nullptr)}, {A.group_, Fn(F_group_14, nullptr)}, {A.line_, Fn(F_line_12, nullptr)}, {A.refs_, Fn(F_refs_11, nullptr)}, {A.issues_, Fn(F_issues_12, nullptr)}})});
		Do(F_defineKind, {V(A.rule_), Obj({{A.mod_, V(A.rules_)}, {A.one_, V(A.rule_)}, {A.many_, V(A.Rules_)}, {A.icon_, V(A.scale_)}, {A.group_, Fn(F_group_15, nullptr)}, {A.make_, Fn(F_make_13, nullptr)}, {A.line_, Fn(F_line_13, nullptr)}, {A.refs_, Fn(F_refs_12, nullptr)}, {A.issues_, Fn(F_issues_13, nullptr)}})});
		Do(F_defineKind, {V(A.fact_), Obj({{A.mod_, V(A.rules_)}, {A.one_, V(A.fact_)}, {A.many_, V(A.Facts_)}, {A.icon_, V(A.book_)}, {A.group_, Fn(F_group_16, nullptr)}, {A.make_, Fn(F_make_14, nullptr)}, {A.line_, Fn(F_line_14, nullptr)}, {A.issues_, Fn(F_issues_14, nullptr)}})});
		Do(F_defineKind, {V(A.event_), Obj({{A.mod_, V(A.rules_)}, {A.one_, V(A.event_)}, {A.many_, V(A.Events_)}, {A.icon_, V(A.wave_)}, {A.group_, Fn(F_group_17, nullptr)}, {A.make_, Fn(F_make_15, nullptr)}, {A.line_, Fn(F_line_15, nullptr)}, {A.issues_, Fn(F_issues_15, nullptr)}})});
		Do(F_defineKind, {V(A.setting_), Obj({{A.mod_, V(A.rules_)}, {A.one_, V(A.setting_)}, {A.many_, V(A.Settings_)}, {A.icon_, V(A.gear_)}, {A.group_, Fn(F_group_18, nullptr)}, {A.make_, Fn(F_make_16, nullptr)}, {A.line_, Fn(F_line_16, nullptr)}, {A.refs_, Fn(F_refs_13, nullptr)}})});
		Do(F_defineKind, {V(A.schedule_), Obj({{A.mod_, V(A.rules_)}, {A.one_, V(A.schedule_)}, {A.many_, V(A.Schedules_)}, {A.icon_, V(A.cal_)}, {A.group_, Fn(F_group_19, nullptr)}, {A.make_, Fn(F_make_17, nullptr)}, {A.line_, Fn(F_line_17, nullptr)}, {A.refs_, Fn(F_refs_14, nullptr)}})});
		Do(F_defineKind, {V(A.group_), Obj({{A.mod_, V(A.rules_)}, {A.one_, V(A.group_)}, {A.many_, V(A.Groups_)}, {A.icon_, V(A.users_)}, {A.group_, Fn(F_group_20, nullptr)}, {A.make_, Fn(F_make_18, nullptr)}, {A.line_, Fn(F_line_18, nullptr)}})});
		Do(F_defineKind, {V(A.loc_), Obj({{A.mod_, V(A.home_)}, {A.one_, V(A.language_)}, {A.many_, V(A.Languages_)}, {A.icon_, V(A.globe_)}, {A.hidden_, FVal(true)}})});
		Do(F_defineKind, {V(A.place_), Obj({{A.mod_, V(A.home_)}, {A.one_, V(A.place_)}, {A.many_, V(A.Places_)}, {A.icon_, V(A.pin_)}, {A.hidden_, FVal(true)}})});
		Do(F_defineKind, {V(A.story_), Obj({{A.mod_, V(A.home_)}, {A.one_, V(A.story_)}, {A.many_, V(A.Stories_)}, {A.icon_, V(A.play_)}, {A.hidden_, FVal(true)}, {A.refs_, Fn(F_refs_15, nullptr)}})});
		Do(F_defineKind, {V(A.world_), Obj({{A.mod_, V(A.home_)}, {A.one_, V(K[1855])}, {A.many_, V(K[1856])}, {A.icon_, V(A.globe_)}, {A.hidden_, FVal(true)}, {A.refs_, Fn(F_refs_16, nullptr)}})});
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
