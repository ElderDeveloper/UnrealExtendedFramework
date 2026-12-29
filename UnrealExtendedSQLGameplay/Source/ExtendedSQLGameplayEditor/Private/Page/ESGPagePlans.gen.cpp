// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* fail, line 1872 */
static FVal F_fail_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& i_ = C[0];
	const FVal& why_ = C[1];
	const FVal& say_ = C[2];
	return Obj({{A.ok_, FVal(false)}, {A.w_, P0->V[0]}, {A.trace_, P0->V[3]}, {A.events_, NewArr()}, {A.why_, why_}, {A.say_, say_}, {A.at_, i_}});
}

/* walk, line 1873 */
static FVal F_walk_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& acts_ = C[0];
	const FVal& pre_ = C[1];
	{
		double i_ = 0.;
		for (; (i_ < LenN((Truthy(acts_) ? acts_ : NewArr()))); void((i_++)))
		{
			FVal a_ = (IsType(GetAt(acts_, i_), A.string_) ? Obj({{A.do_, GetAt(acts_, i_)}}) : GetAt(acts_, i_));
			FVal path_ = (Add(pre_, FVal(i_)));
			if (Truthy(Get(a_, A.when_)))
			{
				FVal j_ = Do(F_judge, {Get(a_, A.when_), P0->V[2]});
				Send(P0->V[3], A.push_, {Obj({{A.path_, path_}, {A.branch_, FVal(true)}, {A.t_, Get(j_, A.t_)}, {A.text_, Do(F_planText, {a_})}})});
				if (IsNull(Get(j_, A.t_)))
				{
					return Call(P0->V[5], {path_, V(A.unknown_), V(K[1426])});
				}
				FVal r_ = Call(P0->V[6], {(Truthy(Get(j_, A.t_)) ? Get(a_, A.then_) : Get(a_, A.else_)), (Add(path_, (Truthy(Get(j_, A.t_)) ? V(K[1427]) : V(K[1428]))))});
				if (Truthy(r_))
				{
					return r_;
				}
				continue;
			}
			FVal r_ = Do(F_act, {P0->V[1], a_, P0->V[2], P0->V[4]});
			Send(P0->V[3], A.push_, {FObjB().Set(A.path_, path_).Set(A.a_, a_).Set(A.text_, Do(F_planText, {a_})).Spread(r_).End()});
			if (!Truthy(Get(r_, A.ok_)))
			{
				return Call(P0->V[5], {path_, Get(r_, A.why_), (T2 = (T1 = Get(r_, A.say_), Truthy(T1) ? T1 : GetAt(P->WHY_, Get(r_, A.why_))), Truthy(T2) ? T2 : Do(F_words, {(T3 = Get(r_, A.why_), Truthy(T3) ? T3 : V(K[5]))}))});
			}
		}
	}
	return Null;
}

/* runPlan, line 1870 */
FVal F_runPlan(const FCall& C)
{
	FEnvPtr E1306 = NewEnv(nullptr, 7);
	E1306->V[0] = C[0];
	const FVal& list_ = C[1];
	FVal ctx_ = C[2];
	if (IsUndef(ctx_)) ctx_ = NewObj();
	E1306->V[1] = Do(F_clone, {E1306->V[0]});
	E1306->V[2] = FObjB().Spread(Do(F_ctxOf, {E1306->V[1]})).Spread(ctx_).Set(A.w_, E1306->V[1]).End();
	E1306->V[3] = NewArr();
	E1306->V[4] = NewArr();
	E1306->V[5] = Fn(F_fail_1, E1306);
	E1306->V[6] = Fn(F_walk_3, E1306);
	FVal bad_ = Call(E1306->V[6], {list_, V(K[5])});
	if (Truthy(bad_))
	{
		return bad_;
	}
	for (FIter Q1(E1306->V[4]); Q1.Next();)
	{
		FVal e_ = Q1.Value;
		{
			Do(F_note, {E1306->V[1], e_});
		}
	}
	return Obj({{A.ok_, FVal(true)}, {A.w_, E1306->V[1]}, {A.trace_, E1306->V[3]}, {A.events_, E1306->V[4]}});
}

/* add, line 1890 */
static FVal F_add_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	const FVal& k_ = C[0];
	FVal o_ = GetAt(Get(P0->V[0], A.totals_), k_);
	Put(Get(P0->V[0], A.totals_), k_, Obj({{A.times_, (Add((T2 = (T1 = o_, IsNil(T1) ? FVal() : Get(T1, A.times_)), Truthy(T2) ? T2 : FVal(0.)), FVal(1.)))}, {A.amount_, (Add((T4 = (T3 = o_, IsNil(T3) ? FVal() : Get(T3, A.amount_)), Truthy(T4) ? T4 : FVal(0.)), P0->V[1]))}}));
	return FVal();
}

/* note, line 1890 */
FVal F_note(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E1313 = NewEnv(nullptr, 2);
	E1313->V[0] = C[0];
	const FVal& e_ = C[1];
	if (Truthy(Send(P->COUNTED_, A.has_, {e_})))
	{
		return FVal();
	}
	Send(P->COUNTED_, A.add_, {e_});
	FVal who_ = (Truthy((T1 = GetAt(Get(E1313->V[0], A.owners_), Get(e_, A.who_)), IsNil(T1) ? FVal() : Get(T1, A.other_))) ? V(K[5]) : (T2 = Get(e_, A.who_), Truthy(T2) ? T2 : V(K[5])));
	E1313->V[1] = FVal(JsMax({1., JsRound(Num((T3 = Get(e_, A.amount_), IsNil(T3) ? FVal(1.) : T3)))}));
	FVal add_ = Fn(F_add_2, E1313);
	Put(E1313->V[0], A.totals_, FObjB().Spread(Get(E1313->V[0], A.totals_)).End());
	Call(add_, {Cat({Get(e_, A.type_), V(K[1429]), who_})});
	if (Truthy(Get(e_, A.subject_)))
	{
		Call(add_, {Cat({Get(e_, A.type_), V(K[1277]), Get(e_, A.subject_), V(K[1277]), who_})});
	}
	return FVal();
}

/* ev, line 1900 */
static FVal F_ev_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& type_ = C[0];
	const FVal& extra_ = C[1];
	return Send(P0->V[2], A.push_, {Do(F_eventRow, {P0->V[0], type_, P0->V[3], extra_})});
}

/* line 1906 */
static FVal F_fn_378(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& L_ = C[0];
	return FVal((!Same(Get(L_, A.effect_), Get(P0->V[1], A.effect_))));
}

/* act, line 1898 */
FVal F_act(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16, T17, T18, T19, T20, T21, T22, T23, T24, T25, T26, T27, T28, T29, T30, T31;
	FEnvPtr E1324 = NewEnv(nullptr, 4);
	E1324->V[0] = C[0];
	E1324->V[1] = C[1];
	const FVal& x_ = C[2];
	E1324->V[2] = C[3];
	FVal who_ = Send(P->W_, A.role_, {E1324->V[0], x_, Get(E1324->V[1], A.of_)});
	FVal n_ = (T1 = Get(E1324->V[1], A.count_), IsNil(T1) ? FVal(1.) : T1);
	E1324->V[3] = (T2 = Get(x_, A.who_), Truthy(T2) ? T2 : Get(E1324->V[0], A.who_));
	FVal ev_ = Fn(F_ev_1, E1324);
	{
		const FVal Q1 = Get(E1324->V[1], A.do_);
		switch (Same(Q1, V(A.item_give_)) ? 0 : Same(Q1, V(A.item_take_)) ? 1 : Same(Q1, V(A.attribute_change_)) ? 2 : Same(Q1, V(A.effect_apply_)) ? 3 : Same(Q1, V(A.effect_remove_)) ? 4 : Same(Q1, V(A.loot_roll_)) ? 5 : Same(Q1, V(A.quest_start_)) ? 6 : Same(Q1, V(A.rule_fact_)) ? 7 : Same(Q1, V(A.rule_note_)) ? 8 : Same(Q1, V(A.dialogue_start_)) ? 9 : Same(Q1, V(A.progression_grant_)) ? 10 : Same(Q1, V(A.progression_discover_)) ? 11 : Same(Q1, V(A.rule_later_)) ? 12 : Same(Q1, V(A.object_set_)) ? 13 : -1)
		{
		case 0:
		{
			{
				FVal b_ = Do(F_countItem, {E1324->V[0], who_, Get(E1324->V[1], A.item_)});
				FVal r_ = Do(F_giveItem, {E1324->V[0], who_, Get(E1324->V[1], A.item_), n_});
				if (Truthy(Get(r_, A.ok_)))
				{
					Call(ev_, {V(A.item_gained_), Obj({{A.who_, who_}, {A.subject_, Get(E1324->V[1], A.item_)}, {A.kind_, V(A.item_)}, {A.amount_, n_}})});
				}
				return FObjB().Spread(r_).Set(A.before_, b_).Set(A.after_, (Add(b_, n_))).Set(A.kind_, V(A.item_)).Set(A.id_, Get(E1324->V[1], A.item_)).End();
			}
		}
		[[fallthrough]];
		case 1:
		{
			{
				FVal b_ = Do(F_countItem, {E1324->V[0], who_, Get(E1324->V[1], A.item_)});
				FVal r_ = Do(F_takeItem, {E1324->V[0], who_, Get(E1324->V[1], A.item_), n_});
				if (Truthy(Get(r_, A.ok_)))
				{
					Call(ev_, {V(A.item_lost_), Obj({{A.who_, who_}, {A.subject_, Get(E1324->V[1], A.item_)}, {A.kind_, V(A.item_)}, {A.amount_, n_}})});
				}
				return FObjB().Spread(r_).Set(A.before_, b_).Set(A.after_, FVal((Num(b_) - Num(n_)))).Set(A.kind_, V(A.item_)).Set(A.id_, Get(E1324->V[1], A.item_)).End();
			}
		}
		[[fallthrough]];
		case 2:
		{
			{
				FVal r_ = Do(F_changeAttr, {E1324->V[0], who_, Get(E1324->V[1], A.attribute_), (T3 = Get(E1324->V[1], A.by_), IsNil(T3) ? FVal(0.) : T3)});
				if ((Truthy(Get(r_, A.ok_)) && Truthy(Get(r_, A.delta_))))
				{
					Call(ev_, {V(A.attribute_changed_), Obj({{A.who_, who_}, {A.subject_, Get(E1324->V[1], A.attribute_)}, {A.kind_, V(A.attribute_)}, {A.from_, Get(r_, A.before_)}, {A.to_, Get(r_, A.after_)}})});
				}
				return FObjB().Spread(r_).Set(A.kind_, V(A.attribute_)).Set(A.id_, Get(E1324->V[1], A.attribute_)).End();
			}
		}
		[[fallthrough]];
		case 3:
		{
			{
				FVal r_ = Do(F_applyEffect, {E1324->V[0], who_, Get(E1324->V[1], A.effect_), Obj({{A.source_, E1324->V[3]}, {A.inputs_, Get(E1324->V[1], A.inputs_)}, {A.level_, Get(E1324->V[1], A.level_)}}), E1324->V[2]});
				return FObjB().Spread(r_).Set(A.kind_, (Truthy(Get(r_, A.attribute_)) ? V(A.attribute_) : V(A.effect_))).Set(A.id_, (T4 = Get(r_, A.attribute_), Truthy(T4) ? T4 : Get(E1324->V[1], A.effect_))).End();
			}
		}
		[[fallthrough]];
		case 4:
		{
			{
				FVal o_ = GetAt(Get(E1324->V[0], A.owners_), who_);
				double had_ = LenN((T5 = Get(o_, A.live_), Truthy(T5) ? T5 : NewArr()));
				Put(o_, A.live_, Send((T6 = Get(o_, A.live_), Truthy(T6) ? T6 : NewArr()), A.filter_, {Fn(F_fn_378, E1324)}));
				if ((had_ != LenN(Get(o_, A.live_))))
				{
					Call(ev_, {V(A.effect_ended_), Obj({{A.who_, who_}, {A.subject_, Get(E1324->V[1], A.effect_)}, {A.kind_, V(A.effect_)}})});
				}
				return Obj({{A.ok_, FVal(true)}, {A.before_, FVal(had_)}, {A.after_, FVal(LenN(Get(o_, A.live_)))}, {A.kind_, V(A.effect_)}, {A.id_, Get(E1324->V[1], A.effect_)}});
			}
		}
		[[fallthrough]];
		case 5:
		{
			{
				FVal t_ = Do(F_rec, {V(A.loot_), Get(E1324->V[1], A.loot_)});
				if (!Truthy(t_))
				{
					return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.not_known_)}});
				}
				FVal o_ = GetAt(Get(E1324->V[0], A.owners_), who_);
				FVal r_ = Do(F_rollLoot, {t_, Obj({{A.rng_, (T7 = Get(x_, A.rng_), Truthy(T7) ? T7 : Do(F_stream, {(Add(Get(E1324->V[0], A.seed_), FVal((Num((T9 = (T8 = Get(E1324->V[0], A.opened_), IsNil(T8) ? FVal() : GetAt(T8, (Add((Add(who_, V(K[27]))), Get(E1324->V[1], A.loot_))))), Truthy(T9) ? T9 : FVal(0.))) * 7919.))))}))}, {A.w_, E1324->V[0]}, {A.who_, who_}, {A.party_, FVal(LenN(Get(E1324->V[0], A.party_)))}, {A.fortune_, Do(F_fortuneOf, {E1324->V[0], who_})}, {A.tally_, (T10 = Get(o_, A.tally_), Truthy(T10) ? T10 : NewObj())}, {A.level_, (T11 = Get(x_, A.level_), Truthy(T11) ? T11 : FVal(0.))}})});
				FVal paid_ = Get(r_, A.awards_);
				if ((Truthy(Get(t_, A.choose_)) && (Gt(LenN(paid_), Get(t_, A.choose_)))))
				{
					(paid_ = Send(paid_, A.slice_, {FVal(0.), Get(t_, A.choose_)}));
				}
				for (FIter Q2(paid_); Q2.Next();)
				{
					FVal g_ = Q2.Value;
					{
						for (FIter Q3(Get(g_, A.actions_)); Q3.Next();)
						{
							FVal act2_ = Q3.Value;
							FVal q_ = Do(F_act, {E1324->V[0], act2_, x_, E1324->V[2]});
							if (!Truthy(Get(q_, A.ok_)))
							{
								return FObjB().Spread(q_).Set(A.kind_, V(A.loot_)).Set(A.id_, Get(E1324->V[1], A.loot_)).End();
							}
						}
					}
				}
				Put(o_, A.tally_, Get(r_, A.tally_));
				Put(E1324->V[0], A.opened_, FObjB().Spread(Get(E1324->V[0], A.opened_)).SetAt((Add((Add(who_, V(K[27]))), Get(E1324->V[1], A.loot_))), (Add((T13 = (T12 = Get(E1324->V[0], A.opened_), IsNil(T12) ? FVal() : GetAt(T12, (Add((Add(who_, V(K[27]))), Get(E1324->V[1], A.loot_))))), Truthy(T13) ? T13 : FVal(0.)), FVal(1.)))).End());
				Call(ev_, {V(A.loot_paid_), Obj({{A.who_, who_}, {A.subject_, Get(E1324->V[1], A.loot_)}, {A.kind_, V(A.loot_)}, {A.amount_, FVal(JsMax({1., LenN(paid_)}))}})});
				return Obj({{A.ok_, FVal(true)}, {A.kind_, V(A.loot_)}, {A.id_, Get(E1324->V[1], A.loot_)}, {A.roll_, r_}, {A.paid_, paid_}});
			}
		}
		[[fallthrough]];
		case 6:
		{
			{
				FVal r_ = Do(F_startQuest, {E1324->V[0], Get(E1324->V[1], A.quest_), who_, E1324->V[2]});
				return FObjB().Spread(r_).Set(A.kind_, V(A.quest_)).Set(A.id_, Get(E1324->V[1], A.quest_)).End();
			}
		}
		[[fallthrough]];
		case 7:
		{
			{
				FVal f_ = Do(F_rec, {V(A.fact_), Get(E1324->V[1], A.fact_)});
				if (!Truthy(f_))
				{
					return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.not_known_)}});
				}
				FVal b_ = Do(F_factOf, {E1324->V[0], Get(E1324->V[1], A.fact_), who_});
				Do(F_setFact, {E1324->V[0], Get(E1324->V[1], A.fact_), (T14 = Get(E1324->V[1], A.set_), IsNil(T14) ? (Add(b_, (T15 = Get(E1324->V[1], A.add_), IsNil(T15) ? FVal(0.) : T15))) : T14), who_});
				FVal v_ = Do(F_factOf, {E1324->V[0], Get(E1324->V[1], A.fact_), who_});
				if ((!Same(v_, b_)))
				{
					Call(ev_, {V(A.fact_changed_), Obj({{A.subject_, Get(E1324->V[1], A.fact_)}, {A.kind_, V(A.fact_)}, {A.from_, b_}, {A.to_, v_}})});
				}
				return Obj({{A.ok_, FVal(true)}, {A.before_, b_}, {A.after_, v_}, {A.kind_, V(A.fact_)}, {A.id_, Get(E1324->V[1], A.fact_)}});
			}
		}
		[[fallthrough]];
		case 8:
		{
			Call(ev_, {Get(E1324->V[1], A.event_), Obj({{A.subject_, (T16 = Get(E1324->V[1], A.subject_), Truthy(T16) ? T16 : V(K[5]))}, {A.amount_, (T17 = Get(E1324->V[1], A.amount_), IsNil(T17) ? FVal(1.) : T17)}, {A.data_, Get(E1324->V[1], A.data_)}})});
			return Obj({{A.ok_, FVal(true)}, {A.kind_, V(A.event_)}, {A.id_, Get(E1324->V[1], A.event_)}});
		}
		break;
		case 9:
		{
			Call(ev_, {V(A.dialogue_started_), Obj({{A.subject_, Get(E1324->V[1], A.dialogue_)}, {A.kind_, V(A.dialogue_)}})});
			return Obj({{A.ok_, FVal(true)}, {A.kind_, V(A.dialogue_)}, {A.id_, Get(E1324->V[1], A.dialogue_)}});
		}
		break;
		case 10:
		{
			{
				FVal t_ = Do(F_rec, {V(A.track_), Get(E1324->V[1], A.track_)});
				FVal b_ = (T20 = (T18 = Get(GetAt(Get(E1324->V[0], A.owners_), who_), A.ranks_), IsNil(T18) ? FVal() : (T19 = GetAt(T18, Get(E1324->V[1], A.track_)), IsNil(T19) ? FVal() : GetAt(T19, Get(E1324->V[1], A.node_)))), Truthy(T20) ? T20 : FVal(0.));
				FVal cap_ = (T24 = (T21 = t_, IsNil(T21) ? FVal() : (T22 = Get(T21, A.nodes_), IsNil(T22) ? FVal() : (T23 = GetAt(T22, Get(E1324->V[1], A.node_)), IsNil(T23) ? FVal() : Get(T23, A.ranks_)))), Truthy(T24) ? T24 : FVal(1.));
				if ((Ge(b_, cap_)))
				{
					return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.at_cap_)}, {A.say_, V(K[1430])}});
				}
				for (FIter Q4(Do(F_sharers, {E1324->V[0], t_, who_})); Q4.Next();)
				{
					FVal id_ = Q4.Value;
					FVal o_ = GetAt(Get(E1324->V[0], A.owners_), id_);
					Put(o_, A.ranks_, FObjB().Spread(Get(o_, A.ranks_)).SetAt(Get(E1324->V[1], A.track_), FObjB().Spread((T25 = Get(o_, A.ranks_), IsNil(T25) ? FVal() : GetAt(T25, Get(E1324->V[1], A.track_)))).SetAt(Get(E1324->V[1], A.node_), (Add(b_, FVal(1.)))).End()).End());
				}
				Call(ev_, {V(A.rank_changed_), Obj({{A.who_, who_}, {A.subject_, Get(E1324->V[1], A.node_)}, {A.kind_, V(A.track_)}, {A.from_, b_}, {A.to_, (Add(b_, FVal(1.)))}, {A.track_, Get(E1324->V[1], A.track_)}})});
				return Obj({{A.ok_, FVal(true)}, {A.before_, b_}, {A.after_, (Add(b_, FVal(1.)))}, {A.kind_, V(A.track_)}, {A.id_, Get(E1324->V[1], A.track_)}});
			}
		}
		[[fallthrough]];
		case 11:
		{
			{
				FVal k_ = (T27 = (T26 = Get(GetAt(Get(E1324->V[0], A.owners_), who_), A.known_), IsNil(T26) ? FVal() : GetAt(T26, Get(E1324->V[1], A.track_))), Truthy(T27) ? T27 : NewArr());
				FVal had_ = Send(k_, A.includes_, {Get(E1324->V[1], A.node_)});
				if (!Truthy(had_))
				{
					for (FIter Q5(Do(F_sharers, {E1324->V[0], Do(F_rec, {V(A.track_), Get(E1324->V[1], A.track_)}), who_})); Q5.Next();)
					{
						FVal id_ = Q5.Value;
						FVal o_ = GetAt(Get(E1324->V[0], A.owners_), id_);
						Put(o_, A.known_, FObjB().Spread(Get(o_, A.known_)).SetAt(Get(E1324->V[1], A.track_), FArrB().Spread(k_).Add(Get(E1324->V[1], A.node_)).End()).End());
					}
					Call(ev_, {V(A.discovery_added_), Obj({{A.who_, who_}, {A.subject_, Get(E1324->V[1], A.node_)}, {A.kind_, V(A.track_)}, {A.track_, Get(E1324->V[1], A.track_)}})});
				}
				return Obj({{A.ok_, FVal(true)}, {A.before_, FVal(LenN(k_))}, {A.after_, FVal((LenN(k_) + (Truthy(had_) ? 0. : 1.)))}, {A.kind_, V(A.track_)}, {A.id_, Get(E1324->V[1], A.track_)}});
			}
		}
		[[fallthrough]];
		case 12:
		{
			Put(E1324->V[0], A.later_, FArrB().Spread((T28 = Get(E1324->V[0], A.later_), Truthy(T28) ? T28 : NewArr())).Add(Obj({{A.seconds_, Get(E1324->V[1], A.seconds_)}, {A.plan_, (T29 = Get(E1324->V[1], A.plan_), Truthy(T29) ? T29 : NewArr())}})).End());
			Call(ev_, {V(A.work_scheduled_), Obj({{A.subject_, (Add(Get(E1324->V[1], A.seconds_), V(K[1431])))}})});
			return Obj({{A.ok_, FVal(true)}});
		}
		break;
		case 13:
		{
			{
				FVal o_ = Do(F_rec, {V(A.object_), Get(E1324->V[1], A.object_)});
				if (!Truthy(o_))
				{
					return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.not_known_)}});
				}
				const FVal Q6 = Do(F_stateOf, {E1324->V[0], Get(E1324->V[1], A.object_)});
				FVal b_ = Get(Q6, A.state_);
				FVal stock_ = Get(Q6, A.stock_);
				FVal to_ = (T30 = Get(E1324->V[1], A.state_), IsNil(T30) ? b_ : T30);
				Put(E1324->V[0], A.objects_, FObjB().Spread(Get(E1324->V[0], A.objects_)).SetAt(Get(E1324->V[1], A.object_), Obj({{A.state_, to_}, {A.stock_, (T31 = Get(E1324->V[1], A.stock_), IsNil(T31) ? stock_ : T31)}})).End());
				if ((!Same(b_, to_)))
				{
					Call(ev_, {V(A.state_changed_), Obj({{A.subject_, Get(E1324->V[1], A.object_)}, {A.kind_, V(A.object_)}, {A.from_, b_}, {A.to_, to_}})});
				}
				return Obj({{A.ok_, FVal(true)}, {A.before_, Do(F_words, {(Truthy(b_) ? b_ : V(K[5]))})}, {A.after_, Do(F_words, {to_})}, {A.kind_, V(A.object_)}, {A.id_, Get(E1324->V[1], A.object_)}});
			}
		}
		break;
		}
	}
	return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.not_known_)}, {A.say_, Cat({V(K[1432]), Do(F_words, {Get(E1324->V[1], A.do_)}), V(K[1433])})}});
}

/* planText, line 1867 */
FVal F_planText(const FCall& C)
{
	const FVal& a_ = C[0];
	if (IsType(a_, A.string_))
	{
		return Do(F_words, {a_});
	}
	if (Truthy(Get(a_, A.when_)))
	{
		return (Add(V(K[1434]), Do(F_condText, {Get(a_, A.when_)})));
	}
	FVal d_ = GetAt(P->ACTIONS_, Get(a_, A.do_));
	if (!Truthy(d_))
	{
		return Do(F_words, {Get(a_, A.do_)});
	}
	FVal t_ = Get(d_, A.say_);
	if ((Is(Get(a_, A.do_), A.rule_fact_) && !IsUndef(Get(a_, A.set_))))
	{
		(t_ = (Add(V(K[1435]), Do(F_fmt, {Get(a_, A.set_)}))));
	}
	if (((IsUndef(Get(a_, A.of_)) || Is(Get(a_, A.of_), A.me_)) && Truthy(Send(Rx(41), A.test_, {t_}))))
	{
		(t_ = Send(t_, A.replace_, {Rx(41), V(K[5])}));
	}
	return Do(F_sayText, {t_, FObjB().Set(A.count_, FVal(1.)).Set(A.amount_, FVal(1.)).Spread(a_).End(), d_});
}

/* eventRow, line 1868 */
FVal F_eventRow(const FCall& C)
{
	const FVal& w_ = C[0];
	const FVal& type_ = C[1];
	const FVal& who_ = C[2];
	const FVal& extra_ = C[3];
	return FObjB().Set(A.type_, type_).Set(A.who_, who_).Set(A.day_, Get(w_, A.day_)).Set(A.hour_, Get(w_, A.hour_)).Set(A.amount_, FVal(1.)).Spread(extra_).End();
}

/* line 1891 */
static FVal F_fn_379(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	return Send(k_, A.startsWith_, {Cat({P0->V[0], V(K[1277]), P0->V[1], V(K[1277])})});
}

/* line 1891 */
static FVal F_fn_380(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal v_ = ItemAt(Q1, 1);
	return Get(v_, A.amount_);
}

/* timesOf, line 1891 */
FVal F_timesOf(const FCall& C)
{
	FVal T1;
	FEnvPtr E1315 = NewEnv(nullptr, 2);
	const FVal& w_ = C[0];
	E1315->V[0] = C[1];
	E1315->V[1] = C[2];
	if (IsUndef(E1315->V[1])) E1315->V[1] = V(K[5]);
	return Do(F_sum, {Send(Send(Entries((T1 = Get(w_, A.totals_), Truthy(T1) ? T1 : NewObj())), A.filter_, {Fn(F_fn_379, E1315)}), A.map_, {Fn(F_fn_380, E1315)})});
}

/* line 1893 */
static FVal F_fn_381(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& g_ = C[0];
	return (T1 = Get(g_, A.members_), IsNil(T1) ? FVal() : Send(T1, A.includes_, {P0->V[0]}));
}

/* factHolder, line 1893 */
FVal F_factHolder(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E1318 = NewEnv(nullptr, 1);
	const FVal& f_ = C[0];
	E1318->V[0] = C[1];
	return (Is(Get(f_, A.holder_), A.world_) ? V(A.world_) : (Is(Get(f_, A.holder_), A.group_) ? (T2 = (T1 = Send(Do(F_all, {V(A.group_)}), A.find_, {Fn(F_fn_381, E1318)}), IsNil(T1) ? FVal() : Get(T1, A.id_)), Truthy(T2) ? T2 : V(A.world_)) : E1318->V[0]));
}

/* factOf, line 1894 */
FVal F_factOf(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& w_ = C[0];
	const FVal& id_ = C[1];
	FVal who_ = C[2];
	if (IsUndef(who_)) who_ = Get(w_, A.who_);
	FVal f_ = Do(F_rec, {V(A.fact_), id_});
	return (Truthy(f_) ? (T3 = (T2 = (T1 = Get(w_, A.facts_), GetAt(T1, (Add((Add(Do(F_factHolder, {f_, who_}), V(K[1277]))), id_)))), IsNil(T2) ? Get(f_, A.starts_) : T2), IsNil(T3) ? FVal(0.) : T3) : Null);
}

/* setFact, line 1895 */
FVal F_setFact(const FCall& C)
{
	FVal T1, T2;
	const FVal& w_ = C[0];
	const FVal& id_ = C[1];
	const FVal& v_ = C[2];
	FVal who_ = C[3];
	if (IsUndef(who_)) who_ = Get(w_, A.who_);
	FVal f_ = Do(F_rec, {V(A.fact_), id_});
	Put(w_, A.facts_, FObjB().Spread(Get(w_, A.facts_)).SetAt((Add((Add(Do(F_factHolder, {f_, who_}), V(K[1277]))), id_)), Do(F_clamp, {v_, (T1 = Get(f_, A.least_), IsNil(T1) ? FVal((-Endless)) : T1), (T2 = Get(f_, A.most_), IsNil(T2) ? FVal(Endless) : T2)})).End());
	return FVal();
}

/* line 1897 */
static FVal F_fn_382(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), (T1 = P0->V[0], IsNil(T1) ? FVal() : Get(T1, A.state_)))));
}

/* stateOf, line 1897 */
FVal F_stateOf(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	FEnvPtr E1322 = NewEnv(nullptr, 1);
	const FVal& w_ = C[0];
	const FVal& id_ = C[1];
	FVal o_ = Do(F_rec, {V(A.object_), id_});
	E1322->V[0] = (T1 = Get(w_, A.objects_), IsNil(T1) ? FVal() : GetAt(T1, id_));
	return Obj({{A.state_, (Truthy((T2 = o_, IsNil(T2) ? FVal() : Send(Get(T2, A.states_), A.some_, {Fn(F_fn_382, E1322)}))) ? Get(E1322->V[0], A.state_) : (T3 = o_, IsNil(T3) ? FVal() : Get(T3, A.starts_)))}, {A.stock_, (T8 = (T5 = (T4 = E1322->V[0], IsNil(T4) ? FVal() : Get(T4, A.stock_)), IsNil(T5) ? (T6 = o_, IsNil(T6) ? FVal() : (T7 = Get(T6, A.stock_), IsNil(T7) ? FVal() : Get(T7, A.count_))) : T5), IsNil(T8) ? FVal(0.) : T8)}});
}

/* line 1927 */
static FVal F_fn_383(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& t_ = C[0];
	return (T1 = Get(P0->V[7], A.tags_), IsNil(T1) ? FVal() : Send(T1, A.includes_, {t_}));
}

/* line 1929 */
static FVal F_fn_385(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& g_ = C[0];
	return (T1 = P0->V[0], IsNil(T1) ? FVal() : (T2 = Get(T1, A.tags_), IsNil(T2) ? FVal() : Send(T2, A.includes_, {g_})));
}

/* line 1929 */
static FVal F_fn_384(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	FEnvPtr E1366 = NewEnv(P0, 1);
	const FVal& L_ = C[0];
	E1366->V[0] = Do(F_rec, {V(A.effect_), Get(L_, A.effect_)});
	if ((((Gt(P0->V[1], 0.)) && !Truthy((T1 = E1366->V[0], IsNil(T1) ? FVal() : Get(T1, A.protected_)))) && Truthy(Send(P0->V[0], A.some_, {Fn(F_fn_385, E1366)}))))
	{
		Step(P0->V[1], -1, false);
		Step(P1->V[9], 1, false);
		Send(P1->V[6], A.push_, {Do(F_eventRow, {P1->V[0], V(A.effect_ended_), P1->V[1], Obj({{A.subject_, Get(L_, A.effect_)}, {A.kind_, V(A.effect_)}})})});
		return FVal(false);
	}
	return FVal(true);
}

/* strike, line 1930 */
static FVal F_strike_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	for (FIter Q1((T1 = Get(P0->V[7], A.on_tick_), Truthy(T1) ? T1 : NewArr())); Q1.Next();)
	{
		FVal c_ = Q1.Value;
		FVal by_ = Do(F_amountOf, {Get(c_, A.amount_), Obj({{A.w_, P0->V[0]}, {A.target_, P0->V[1]}, {A.source_, P0->V[3]}, {A.inputs_, P0->V[4]}, {A.level_, P0->V[5]}})});
		FVal r_ = Do(F_changeAttr, {P0->V[0], P0->V[1], Get(c_, A.attribute_), by_, Obj({{A.not_below_, Get(c_, A.not_below_)}})});
		if (!Truthy(Get(r_, A.ok_)))
		{
			return r_;
		}
		if (Truthy(Get(r_, A.delta_)))
		{
			Send(P0->V[6], A.push_, {Do(F_eventRow, {P0->V[0], V(A.attribute_changed_), P0->V[1], Obj({{A.subject_, Get(c_, A.attribute_)}, {A.kind_, V(A.attribute_)}, {A.from_, Get(r_, A.before_)}, {A.to_, Get(r_, A.after_)}})})});
		}
		if (Truthy(Get(r_, A.empty_)))
		{
			Send(P0->V[6], A.push_, {Do(F_eventRow, {P0->V[0], V(A.attribute_empty_), P0->V[1], Obj({{A.subject_, Get(c_, A.attribute_)}, {A.kind_, V(A.attribute_)}})})});
		}
		(P0->V[8] = FObjB().Spread(r_).Set(A.attribute_, Get(c_, A.attribute_)).End());
	}
	return Null;
}

/* line 1932 */
static FVal F_fn_386(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& L_ = C[0];
	return FVal(((Same(Get(L_, A.effect_), P0->V[2])) && (!Is(Get(P0->V[10], A.by_), A.source_) || (Same(Get(L_, A.source_), P0->V[3])))));
}

/* applyEffect, line 1921 */
FVal F_applyEffect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16, T17, T18, T19, T20, T21;
	FEnvPtr E1360 = NewEnv(nullptr, 11);
	E1360->V[0] = C[0];
	E1360->V[1] = C[1];
	E1360->V[2] = C[2];
	FVal Q1 = C[3];
	if (IsUndef(Q1)) Q1 = NewObj();
	E1360->V[3] = Get(Q1, A.source_);
	E1360->V[4] = Get(Q1, A.inputs_);
	E1360->V[5] = Get(Q1, A.level_);
	if (IsUndef(E1360->V[5])) E1360->V[5] = FVal(1.);
	FVal via_ = Get(Q1, A.via_);
	E1360->V[6] = C[4];
	if (IsUndef(E1360->V[6])) E1360->V[6] = NewArr();
	E1360->V[7] = Do(F_rec, {V(A.effect_), E1360->V[2]});
	FVal owner_ = GetAt(Get(E1360->V[0], A.owners_), E1360->V[1]);
	if (!Truthy(E1360->V[7]))
	{
		return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.not_known_)}});
	}
	if (!Truthy(owner_))
	{
		return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.not_known_)}, {A.say_, V(K[1436])}});
	}
	FVal x_ = FObjB().Spread(Do(F_ctxOf, {E1360->V[0]})).Set(A.w_, E1360->V[0]).Set(A.who_, E1360->V[1]).End();
	if ((Truthy((T1 = Get(E1360->V[7], A.needs_), IsNil(T1) ? FVal() : Get(T1, A.to_start_))) && (!Same(Get(Do(F_judge, {Get(Get(E1360->V[7], A.needs_), A.to_start_), x_}), A.t_), FVal(true)))))
	{
		return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.not_now_)}, {A.say_, Cat({Get(E1360->V[7], A.title_), V(K[1437]), Do(F_condText, {Get(Get(E1360->V[7], A.needs_), A.to_start_)})})}});
	}
	for (FIter Q2((T2 = Get(owner_, A.live_), Truthy(T2) ? T2 : NewArr())); Q2.Next();)
	{
		FVal L_ = Q2.Value;
		{
			for (FIter Q3((T5 = (T3 = Do(F_rec, {V(A.effect_), Get(L_, A.effect_)}), IsNil(T3) ? FVal() : (T4 = Get(T3, A.reacts_), IsNil(T4) ? FVal() : Get(T4, A.immune_to_))), Truthy(T5) ? T5 : NewArr())); Q3.Next();)
			{
				FVal im_ = Q3.Value;
				{
					if (Truthy(Send((T7 = (T6 = Get(im_, A.tags_), IsNil(T6) ? FVal() : Get(T6, A.any_)), Truthy(T7) ? T7 : NewArr()), A.some_, {Fn(F_fn_383, E1360)})))
					{
						return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.immune_)}, {A.say_, Cat({Get(Do(F_rec, {V(A.effect_), Get(L_, A.effect_)}), A.title_), V(K[1438]), Send(P->W_, A.name_, {E1360->V[0], E1360->V[1]}), V(K[1439])})}});
					}
				}
			}
		}
	}
	E1360->V[8] = Null;
	E1360->V[9] = FVal(0.);
	for (FIter Q4((T9 = (T8 = Get(E1360->V[7], A.reacts_), IsNil(T8) ? FVal() : Get(T8, A.removes_)), Truthy(T9) ? T9 : NewArr())); Q4.Next();)
	{
		FVal r_ = Q4.Value;
		{
			FEnvPtr E1365 = NewEnv(E1360, 2);
			E1365->V[0] = (T11 = (T10 = Get(r_, A.tags_), IsNil(T10) ? FVal() : Get(T10, A.any_)), Truthy(T11) ? T11 : NewArr());
			E1365->V[1] = (T12 = Get(r_, A.count_), IsNil(T12) ? FVal(Endless) : T12);
			Put(owner_, A.live_, Send((T13 = Get(owner_, A.live_), Truthy(T13) ? T13 : NewArr()), A.filter_, {Fn(F_fn_384, E1365)}));
		}
	}
	FVal strike_ = Fn(F_strike_1, E1360);
	if ((Is(Get(E1360->V[7], A.lifetime_), A.instant_) || !Truthy(Get(E1360->V[7], A.lifetime_))))
	{
		FVal bad_ = Call(strike_, {});
		if (Truthy(bad_))
		{
			return bad_;
		}
		Send(E1360->V[6], A.push_, {Do(F_eventRow, {E1360->V[0], V(A.effect_applied_), E1360->V[1], Obj({{A.subject_, E1360->V[2]}, {A.kind_, V(A.effect_)}})})});
		return (Truthy(E1360->V[8]) ? E1360->V[8] : Obj({{A.ok_, FVal(true)}, {A.before_, E1360->V[9]}, {A.after_, FVal(0.)}, {A.ended_, E1360->V[9]}}));
	}
	E1360->V[10] = (T14 = Get(E1360->V[7], A.stacking_), Truthy(T14) ? T14 : NewObj());
	FVal mine_ = Send((T15 = Get(owner_, A.live_), Truthy(T15) ? T15 : NewArr()), A.find_, {Fn(F_fn_386, E1360)});
	if ((Truthy(mine_) && (Truthy(Get(E1360->V[10], A.by_)) || Truthy(Put(E1360->V[10], A.by_, FVal())))))
	{
		FVal max_ = (T16 = Get(E1360->V[10], A.max_), Truthy(T16) ? T16 : FVal(1.));
		if ((Lt((T17 = Get(mine_, A.stacks_), Truthy(T17) ? T17 : FVal(1.)), max_)))
		{
			Put(mine_, A.stacks_, (Add((T18 = Get(mine_, A.stacks_), Truthy(T18) ? T18 : FVal(1.)), FVal(1.))));
		}
		else
		{
			if (Is(Get(E1360->V[10], A.full_), A.refuse_))
			{
				return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.full_)}, {A.say_, Cat({Get(E1360->V[7], A.title_), V(K[1440]), max_})}});
			}
		}
		if ((Is(Get(E1360->V[10], A.again_), A.extend_) && !IsNil(Get(mine_, A.until_))))
		{
			Put(mine_, A.until_, FVal(JsMin({Num((T19 = Get(E1360->V[10], A.extend_to_), IsNil(T19) ? FVal(Endless) : T19)), Num((T20 = Get(mine_, A.until_), Add(T20, Do(F_amountOf, {Get(E1360->V[7], A.seconds_), Obj({{A.w_, E1360->V[0]}, {A.target_, E1360->V[1]}, {A.source_, E1360->V[3]}, {A.inputs_, E1360->V[4]}, {A.level_, E1360->V[5]}})}))))})));
		}
	}
	else
	{
		Put(owner_, A.live_, FArrB().Spread((T21 = Get(owner_, A.live_), Truthy(T21) ? T21 : NewArr())).Add(Obj({{A.id_, (Add(V(A.L_), FVal(Step(P->stackSeq_, 1, true))))}, {A.effect_, E1360->V[2]}, {A.source_, E1360->V[3]}, {A.level_, E1360->V[5]}, {A.inputs_, E1360->V[4]}, {A.stacks_, FVal(1.)}, {A.via_, via_}, {A.until_, (Is(Get(E1360->V[7], A.lifetime_), A.timed_) ? Do(F_amountOf, {Get(E1360->V[7], A.seconds_), Obj({{A.w_, E1360->V[0]}, {A.target_, E1360->V[1]}, {A.source_, E1360->V[3]}, {A.inputs_, E1360->V[4]}, {A.level_, E1360->V[5]}})}) : Null)}})).End());
	}
	if (Truthy(Get(E1360->V[7], A.at_once_)))
	{
		FVal bad_ = Call(strike_, {});
		if (Truthy(bad_))
		{
			return bad_;
		}
	}
	Send(E1360->V[6], A.push_, {Do(F_eventRow, {E1360->V[0], V(A.effect_applied_), E1360->V[1], Obj({{A.subject_, E1360->V[2]}, {A.kind_, V(A.effect_)}})})});
	return (Truthy(E1360->V[8]) ? E1360->V[8] : Obj({{A.ok_, FVal(true)}, {A.before_, V(K[5])}, {A.after_, V(A.active_)}}));
}

/* line 1941 */
static FVal F_fn_387(const FCall& C)
{
	FVal T1;
	const FVal& x_ = C[0];
	return (T1 = Get(x_, A.tags_), IsNil(T1) ? FVal() : Send(T1, A.includes_, {V(A.fortune_)}));
}

/* fortuneOf, line 1941 */
FVal F_fortuneOf(const FCall& C)
{
	FVal T1, T2;
	const FVal& w_ = C[0];
	const FVal& who_ = C[1];
	FVal a_ = (T1 = Do(F_rec, {V(A.attribute_), V(A.fortune_)}), Truthy(T1) ? T1 : Send(Do(F_all, {V(A.attribute_)}), A.find_, {Fn(F_fn_387, nullptr)}));
	return (Truthy(a_) ? (T2 = Get(Do(F_attrOf, {w_, who_, Get(a_, A.id_)}), A.value_), Truthy(T2) ? T2 : FVal(0.)) : FVal(0.));
}

/* entryChance, line 1952 */
FVal F_entryChance(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& e_ = C[0];
	const FVal& x_ = C[1];
	FVal m_ = (T3 = (T1 = Get(x_, A.tally_), IsNil(T1) ? FVal() : (T2 = GetAt(T1, Do(F_counterOf, {e_})), IsNil(T2) ? FVal() : Get(T2, A.misses_))), Truthy(T3) ? T3 : FVal(0.));
	if (IsNil(Get(e_, A.chance_)))
	{
		return Null;
	}
	if ((Truthy(Get(e_, A.help_after_)) && (Ge(m_, Get(e_, A.help_after_)))))
	{
		return FVal(1.);
	}
	return ((Ge(Get(e_, A.chance_), 1.)) ? FVal(1.) : Do(F_chanceNow, {Get(e_, A.chance_), Obj({{A.help_, FVal((Num(m_) * Num((T4 = Get(e_, A.help_step_), Truthy(T4) ? T4 : FVal(0.)))))}, {A.party_, Get(x_, A.party_)}, {A.partyStep_, (T5 = Get(e_, A.party_step_), Truthy(T5) ? T5 : FVal(0.))}, {A.fortune_, Get(x_, A.fortune_)}})}));
}

/* line 1960 */
static FVal F_fn_388(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	const FVal& i_ = C[0];
	return Obj({{A.q_, (Add(Get(P0->V[0], A.quality_min_), i_))}, {A.w_, FVal((Num((T2 = (T1 = Get(P1->V[0], A.qualities_), IsNil(T1) ? FVal() : GetAt(T1, (Add(Get(P0->V[0], A.quality_min_), i_)))), IsNil(T2) ? FVal(1.) : T2)) * (FMath::Pow(Num((T3 = Get(P1->V[2], A.quality_bias_), IsNil(T3) ? FVal(1.) : T3)), Num(i_)))))}});
}

/* line 1960 */
static FVal F_fn_389(const FCall& C)
{
	const FVal& k_ = C[0];
	return Get(k_, A.w_);
}

/* put, line 1955 */
static FVal F_put_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11;
	FEnvPtr E1391 = NewEnv(P0, 1);
	E1391->V[0] = C[0];
	const FVal& forced_ = C[1];
	FVal n_ = (T1 = Get(E1391->V[0], A.count_min_), IsNil(T1) ? FVal(1.) : T1);
	FVal hi_ = (T2 = Get(E1391->V[0], A.count_max_), IsNil(T2) ? n_ : T2);
	if ((Gt(hi_, n_)))
	{
		FVal rolls_ = (T3 = Get(E1391->V[0], A.count_rolls_), Truthy(T3) ? T3 : FVal(1.));
		FVal s_ = FVal(0.);
		{
			double i_ = 0.;
			for (; (Lt(i_, rolls_)); void((i_++)))
			{
				(s_ = (T4 = s_, Add(T4, (T6 = (T5 = Get(E1391->V[0], A.count_min_), IsNil(T5) ? FVal(1.) : T5), Add(T6, FVal(FMath::FloorToDouble((Num(Call(P0->V[3], {})) * ((Num(hi_) - Num((T7 = Get(E1391->V[0], A.count_min_), IsNil(T7) ? FVal(1.) : T7))) + 1.)))))))));
			}
		}
		(n_ = FVal(JsRound((Num(s_) / Num(rolls_)))));
	}
	if ((!IsNil(Get(P0->V[2], A.times_)) && !Truthy(Do(F_opensTable, {E1391->V[0]}))))
	{
		FVal v_ = Do(F_tidy, {FVal((Num(n_) * Num(Get(P0->V[2], A.times_))))});
		double f_ = FMath::FloorToDouble(Num(v_));
		(n_ = FVal((f_ + (((Gt(v_, f_)) && (Lt(Call(P0->V[3], {}), (Num(v_) - f_)))) ? 1. : 0.))));
	}
	FVal quality_ = Null;
	if (!IsNil(Get(E1391->V[0], A.quality_min_)))
	{
		FVal q_ = Send(Do(F_range, {FVal((JsMax({0., (Num(Get(E1391->V[0], A.quality_max_)) - Num(Get(E1391->V[0], A.quality_min_)))}) + 1.))}), A.map_, {Fn(F_fn_388, E1391)});
		FVal tot_ = Do(F_sum, {Send(q_, A.map_, {Fn(F_fn_389, E1391)})});
		double u_ = (Num(Call(P0->V[3], {})) * Num(tot_));
		for (FIter Q1(q_); Q1.Next();)
		{
			FVal k_ = Q1.Value;
			(u_ -= Num(Get(k_, A.w_)));
			if ((u_ < 0.))
			{
				(quality_ = Get(k_, A.q_));
				break;
			}
		}
		(IsNil(quality_) ? (quality_ = Get(E1391->V[0], A.quality_max_)) : quality_);
	}
	FVal unit_ = (Truthy(Do(F_opensTable, {E1391->V[0]})) ? FVal(0.) : (T8 = Get(E1391->V[0], A.value_), Truthy(T8) ? T8 : FVal(0.)));
	FVal fits_ = ((Gt(unit_, 0.)) ? FVal(JsMin({Num(n_), FMath::FloorToDouble((Num(P0->V[6]) / Num(unit_)))})) : n_);
	FVal trimmed_ = FVal((Lt(fits_, n_)));
	(n_ = fits_);
	if ((Lt(n_, 1.)))
	{
		return FVal();
	}
	(P0->V[6] = FVal((Num(P0->V[6]) - (Num(unit_) * Num(n_)))));
	(T9 = Do(F_counterOf, {E1391->V[0]}), Put(P0->V[5], T9, Obj({{A.misses_, FVal(0.)}, {A.hits_, (Add((T11 = (T10 = GetAt(P0->V[5], Do(F_counterOf, {E1391->V[0]})), IsNil(T10) ? FVal() : Get(T10, A.hits_)), Truthy(T11) ? T11 : FVal(0.)), FVal(1.)))}})));
	Send(P0->V[4], A.push_, {Obj({{A.entry_, Get(E1391->V[0], A.id_)}, {A.n_, n_}, {A.quality_, quality_}, {A.forced_, forced_}, {A.trimmed_, trimmed_}, {A.value_, FVal((Num(unit_) * Num(n_)))}, {A.actions_, Do(F_manyOf, {Get(E1391->V[0], A.reward_), n_})}})});
	return FVal();
}

/* eligible, line 1966 */
static FVal F_eligible_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& e_ = C[0];
	FVal m_ = GetAt(P0->V[5], Do(F_counterOf, {e_}));
	if ((Truthy(Get(e_, A.most_times_)) && (Ge((T2 = (T1 = m_, IsNil(T1) ? FVal() : Get(T1, A.hits_)), Truthy(T2) ? T2 : FVal(0.)), Get(e_, A.most_times_)))))
	{
		return V(A.limit_);
	}
	if ((Truthy(Get(e_, A.only_when_)) && Truthy(Get(P0->V[1], A.w_))))
	{
		FVal j_ = Do(F_judge, {Get(e_, A.only_when_), Obj({{A.w_, Get(P0->V[1], A.w_)}, {A.who_, Get(P0->V[1], A.who_)}, {A.rng_, Null}})});
		if ((!Same(Get(j_, A.t_), FVal(true))))
		{
			return V(A.condition_);
		}
	}
	return Null;
}

/* line 1967 */
static FVal F_fn_390(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	return FObjB().Spread(Do(F_atLevel, {e_, Get(e_, A.by_level_), (T1 = Get(P0->V[1], A.level_), Truthy(T1) ? T1 : FVal(0.))})).Set(A.sort_, (T2 = Get(e_, A.sort_), IsNil(T2) ? i_ : T2)).End();
}

/* line 1967 */
static FVal F_fn_391(const FCall& C)
{
	FVal T1;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return (T1 = FVal((Num(Get(a_, A.sort_)) - Num(Get(b_, A.sort_)))), Truthy(T1) ? T1 : FVal(((Lt(Get(a_, A.id_), Get(b_, A.id_))) ? (-1.) : 1.)));
}

/* line 1969 */
static FVal F_fn_392(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal((!IsNil(Get(e_, A.chance_)) && (Gt(Get(e_, A.chance_), 0.))));
}

/* line 1976 */
static FVal F_fn_393(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal(((!IsNil(Get(e_, A.weight_)) && (Gt(Get(e_, A.weight_), 0.))) && !Truthy(Call(P0->V[7], {e_}))));
}

/* line 1980 */
static FVal F_fn_394(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Do(F_weightNow, {e_, P1->V[5], (Truthy(Do(F_opensTable, {e_})) ? FVal(Endless) : P1->V[6])});
}

/* line 1981 */
static FVal F_fn_395(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	const FVal& e_ = C[0];
	const FVal& k_ = C[1];
	return (T1 = ((Gt(GetAt(P0->V[0], k_), 0.)) ? Get(e_, A.help_after_) : FVal(false)), Truthy(T1) ? FVal((Ge((T3 = (T2 = GetAt(P1->V[5], Do(F_counterOf, {e_})), IsNil(T2) ? FVal() : Get(T2, A.misses_)), Truthy(T3) ? T3 : FVal(0.)), Get(e_, A.help_after_)))) : T1);
}

/* line 1981 */
static FVal F_fn_396(const FCall& C)
{
	const FVal& m_ = C[0];
	const FVal& x_ = C[1];
	const FVal& q_ = C[2];
	return ((Gt(x_, 0.)) ? q_ : m_);
}

/* line 1983 */
static FVal F_fn_397(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& e_ = C[0];
	const FVal& q_ = C[1];
	return (T2 = (((!Same(q_, P0->V[1])) && (Gt(GetAt(P0->V[0], q_), 0.))) ? (T1 = Get(e_, A.help_step_), Truthy(T1) ? T1 : Get(e_, A.help_after_)) : FVal(false)), Truthy(T2) ? FVal((T3 = Do(F_counterOf, {e_}), !Same(T3, Do(F_counterOf, {P0->V[2]})))) : T2);
}

/* line 1986 */
static FVal F_fn_398(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((!Same(e_, P0->V[2])));
}

/* rollLoot, line 1953 */
FVal F_rollLoot(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16;
	FEnvPtr E1390 = NewEnv(nullptr, 8);
	E1390->V[0] = C[0];
	E1390->V[1] = C[1];
	E1390->V[2] = Do(F_atLevel, {E1390->V[0], Get(E1390->V[0], A.by_level_), (T1 = Get(E1390->V[1], A.level_), Truthy(T1) ? T1 : FVal(0.))});
	E1390->V[3] = Get(E1390->V[1], A.rng_);
	FVal draws_ = NewArr();
	E1390->V[4] = NewArr();
	E1390->V[5] = Do(F_clone, {(T2 = Get(E1390->V[1], A.tally_), Truthy(T2) ? T2 : NewObj())});
	E1390->V[6] = FVal((Truthy(Get(E1390->V[2], A.most_value_)) ? FMath::FloorToDouble(Num(Get(E1390->V[2], A.most_value_))) : Endless));
	FVal put_ = Fn(F_put_3, E1390);
	E1390->V[7] = Fn(F_eligible_1, E1390);
	FVal list_ = Send(Send(Get(E1390->V[0], A.entries_), A.map_, {Fn(F_fn_390, E1390)}), A.sort_, {Fn(F_fn_391, E1390)});
	if ((Lt((T3 = Get(E1390->V[2], A.chance_), IsNil(T3) ? FVal(1.) : T3), 1.)))
	{
		FVal u_ = Call(E1390->V[3], {});
		Send(draws_, A.push_, {Obj({{A.gate_, FVal(true)}, {A.u_, u_}, {A.p_, Get(E1390->V[2], A.chance_)}, {A.hit_, FVal((Lt(u_, Get(E1390->V[2], A.chance_))))}})});
		if ((Ge(u_, Get(E1390->V[2], A.chance_))))
		{
			return Obj({{A.gate_, FVal(false)}, {A.draws_, draws_}, {A.awards_, E1390->V[4]}, {A.tally_, E1390->V[5]}, {A.state_, Send(E1390->V[3], A.state_, {})}});
		}
	}
	for (FIter Q1(Send(list_, A.filter_, {Fn(F_fn_392, E1390)})); Q1.Next();)
	{
		FVal e_ = Q1.Value;
		FVal no_ = (T4 = Call(E1390->V[7], {e_}), Truthy(T4) ? T4 : ((!Truthy(Do(F_opensTable, {e_})) && (Gt((T5 = Get(e_, A.value_), Truthy(T5) ? T5 : FVal(0.)), E1390->V[6]))) ? V(A.worth_) : Null));
		if (Truthy(no_))
		{
			Send(draws_, A.push_, {Obj({{A.entry_, Get(e_, A.id_)}, {A.skip_, no_}})});
			continue;
		}
		FVal p_ = Do(F_entryChance, {e_, FObjB().Spread(E1390->V[1]).Set(A.tally_, E1390->V[5]).End()});
		if ((Ge(Get(e_, A.chance_), 1.)))
		{
			Send(draws_, A.push_, {Obj({{A.entry_, Get(e_, A.id_)}, {A.p_, FVal(1.)}, {A.hit_, FVal(true)}, {A.sure_, FVal(true)}})});
			Call(put_, {e_});
			continue;
		}
		FVal u_ = Call(E1390->V[3], {});
		FVal hit_ = FVal((Lt(u_, p_)));
		Send(draws_, A.push_, {Obj({{A.entry_, Get(e_, A.id_)}, {A.u_, u_}, {A.p_, p_}, {A.hit_, hit_}})});
		if (Truthy(hit_))
		{
			Call(put_, {e_, FVal((Ge(p_, 1.)))});
		}
		else
		{
			(T6 = Do(F_counterOf, {e_}), Put(E1390->V[5], T6, Obj({{A.misses_, (Add((T8 = (T7 = GetAt(E1390->V[5], Do(F_counterOf, {e_})), IsNil(T7) ? FVal() : Get(T7, A.misses_)), Truthy(T8) ? T8 : FVal(0.)), FVal(1.)))}, {A.hits_, (T10 = (T9 = GetAt(E1390->V[5], Do(F_counterOf, {e_})), IsNil(T9) ? FVal() : Get(T9, A.hits_)), Truthy(T10) ? T10 : FVal(0.))}})));
		}
	}
	FVal pool_ = Send(list_, A.filter_, {Fn(F_fn_393, E1390)});
	if (Truthy(LenN(pool_)))
	{
		FVal a_ = (T11 = Get(E1390->V[2], A.picks_min_), IsNil(T11) ? FVal(1.) : T11);
		double b_ = JsMax({Num(a_), Num((T12 = Get(E1390->V[2], A.picks_max_), IsNil(T12) ? a_ : T12))});
		FVal picks_ = ((Gt(b_, a_)) ? (Add(a_, FVal(FMath::FloorToDouble((Num(Call(E1390->V[3], {})) * ((b_ - Num(a_)) + 1.)))))) : a_);
		{
			double i_ = 0.;
			for (; ((Lt(i_, picks_)) && Truthy(LenN(pool_))); void((i_++)))
			{
				FEnvPtr E1414 = NewEnv(E1390, 3);
				E1414->V[0] = Send(pool_, A.map_, {Fn(F_fn_394, E1414)});
				FVal tot_ = Do(F_sum, {E1414->V[0]});
				if ((Le(tot_, 0.)))
				{
					break;
				}
				FVal due_ = Send(pool_, A.findIndex_, {Fn(F_fn_395, E1414)});
				FVal u_ = Call(E1390->V[3], {});
				double at_ = (Num(u_) * Num(tot_));
				E1414->V[1] = ((Ge(due_, 0.)) ? due_ : Send(E1414->V[0], A.reduce_, {Fn(F_fn_396, E1414), FVal(0.)}));
				if ((Lt(due_, 0.)))
				{
					{
						double q_ = 0.;
						for (; (q_ < LenN(pool_)); void((q_++)))
						{
							(at_ -= Num(GetAt(E1414->V[0], q_)));
							if ((at_ < 0.))
							{
								(E1414->V[1] = FVal(q_));
								break;
							}
						}
					}
				}
				E1414->V[2] = GetAt(pool_, E1414->V[1]);
				FVal lost_ = Send(pool_, A.filter_, {Fn(F_fn_397, E1414)});
				Send(draws_, A.push_, {Obj({{A.entry_, Get(E1414->V[2], A.id_)}, {A.pick_, FVal((i_ + 1.))}, {A.u_, u_}, {A.p_, FVal(((Ge(due_, 0.)) ? 1. : (Num(GetAt(E1414->V[0], E1414->V[1])) / Num(tot_))))}, {A.hit_, FVal(true)}})});
				Call(put_, {E1414->V[2], FVal((Ge(due_, 0.)))});
				for (FIter Q2(Do(F_uniq, {Send(lost_, A.map_, {P->counterOf_})})); Q2.Next();)
				{
					FVal c_ = Q2.Value;
					{
						Put(E1390->V[5], c_, Obj({{A.misses_, (Add((T14 = (T13 = GetAt(E1390->V[5], c_), IsNil(T13) ? FVal() : Get(T13, A.misses_)), Truthy(T14) ? T14 : FVal(0.)), FVal(1.)))}, {A.hits_, (T16 = (T15 = GetAt(E1390->V[5], c_), IsNil(T15) ? FVal() : Get(T15, A.hits_)), Truthy(T16) ? T16 : FVal(0.))}}));
					}
				}
				if (!Truthy(Get(E1390->V[2], A.again_)))
				{
					(pool_ = Send(pool_, A.filter_, {Fn(F_fn_398, E1414)}));
				}
			}
		}
	}
	return Obj({{A.gate_, FVal(true)}, {A.draws_, draws_}, {A.awards_, E1390->V[4]}, {A.tally_, E1390->V[5]}, {A.state_, Send(E1390->V[3], A.state_, {})}});
}

/* line 1993 */
static FVal F_fn_399(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FObjB().Spread(Do(F_atLevel, {e_, Get(e_, A.by_level_), (T1 = Get(P0->V[0], A.level_), Truthy(T1) ? T1 : FVal(0.))})).End();
}

/* mean, line 1994 */
static FVal F_mean_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	double D1 = 0;
	const FVal& e_ = C[0];
	return FVal((D1 = (Num((T2 = (T1 = Get(e_, A.count_min_), IsNil(T1) ? FVal(1.) : T1), Add(T2, FVal(JsMax({Num((T3 = Get(e_, A.count_min_), IsNil(T3) ? FVal(1.) : T3)), Num((T4 = Get(e_, A.count_max_), IsNil(T4) ? FVal(1.) : T4))}))))) / 2.), D1 * Num((Truthy(Do(F_opensTable, {e_})) ? FVal(1.) : (T5 = Get(P0->V[1], A.times_), IsNil(T5) ? FVal(1.) : T5)))));
}

/* ok, line 1995 */
static FVal F_ok_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal(!((Truthy(Get(e_, A.only_when_)) && Truthy(Get(P0->V[0], A.w_))) && (!Same(Get(Do(F_judge, {Get(e_, A.only_when_), Obj({{A.w_, Get(P0->V[0], A.w_)}, {A.who_, Get(P0->V[0], A.who_)}})}), A.t_), FVal(true)))));
}

/* line 1997 */
static FVal F_fn_400(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return ((!IsNil(Get(e_, A.weight_)) && (Gt(Get(e_, A.weight_), 0.))) ? Call(P0->V[5], {e_}) : FVal(false));
}

/* line 1997 */
static FVal F_fn_401(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FObjB().Spread(e_).Set(A.weight_, Do(F_weightNow, {e_, Get(P0->V[0], A.tally_)})).End();
}

/* line 1997 */
static FVal F_fn_402(const FCall& C)
{
	const FVal& e_ = C[0];
	return Get(e_, A.weight_);
}

/* line 1998 */
static FVal F_fn_403(const FCall& C)
{
	return FVal(0.);
}

/* line 1998 */
static FVal F_fn_404(const FCall& C)
{
	return FVal(0.);
}

/* line 1999 */
static FVal F_fn_405(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3, T4, T5, T6;
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	double q_ = (Num(Get(e_, A.weight_)) / Num(P1->V[6]));
	(T1 = P1->V[9], T2 = i_, T3 = Get(T1, T2), Put(T1, T2, Add(T3, FVal(((1. - (FMath::Pow((1. - q_), Num(P0->V[0])))) / ((Num(P1->V[8]) - Num(P1->V[7])) + 1.))))));
	(T4 = P1->V[10], T5 = i_, T6 = Get(T4, T5), Put(T4, T5, Add(T6, FVal(((Num(P0->V[0]) * q_) / ((Num(P1->V[8]) - Num(P1->V[7])) + 1.))))));
	return FVal();
}

/* line 2000 */
static FVal F_fn_406(const FCall& C)
{
	return FVal(0.);
}

/* line 2000 */
static FVal F_fn_407(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	return (Truthy((double(I32((double(I32(Num(P1->V[0])) >> (I32(Num(i_)) & 31)))) & I32(1.)))) ? Get(e_, A.weight_) : FVal(0.));
}

/* line 2000 */
static FVal F_fn_408(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2, T3, T4;
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	if (Truthy((double(I32((double(I32(Num(P1->V[0])) >> (I32(Num(i_)) & 31)))) & I32(1.)))))
	{
		return FVal();
	}
	double q_ = ((Num(P1->V[1]) * Num(Get(e_, A.weight_))) / Num(P0->V[0]));
	(T1 = P2->V[1], T2 = i_, T3 = Get(T1, T2), Put(T1, T2, Add(T3, FVal(q_))));
	double m_ = (double(I32(Num(P1->V[0])) | I32((double(int32(uint32(I32(1.)) << (I32(Num(i_)) & 31)))))));
	Send(P2->V[0], A.set_, {FVal(m_), (Add((T4 = Send(P2->V[0], A.get_, {FVal(m_)}), Truthy(T4) ? T4 : FVal(0.)), FVal(q_)))});
	return FVal();
}

/* line 2000 */
static FVal F_fn_409(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	FVal q_ = (T2 = (T1 = GetAt(P1->V[0], P0->V[0]), IsNil(T1) ? FVal() : GetAt(T1, i_)), IsNil(T2) ? FVal(0.) : T2);
	(T3 = P2->V[9], T4 = i_, T5 = Get(T3, T4), Put(T3, T4, Add(T5, FVal((Num(q_) / ((Num(P2->V[8]) - Num(P2->V[7])) + 1.))))));
	(T6 = P2->V[10], T7 = i_, T8 = Get(T6, T7), Put(T6, T7, Add(T8, FVal((Num(q_) / ((Num(P2->V[8]) - Num(P2->V[7])) + 1.))))));
	return FVal();
}

/* line 2001 */
static FVal F_fn_410(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	double D1 = 0;
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	(T1 = Get(e_, A.id_), Put(P0->V[3], T1, Obj({{A.p_, FVal((Num(GetAt(P0->V[9], i_)) * Num(P0->V[2])))}, {A.share_, FVal((Num(Get(e_, A.weight_)) / Num(P0->V[6])))}, {A.units_, FVal((D1 = (Num(GetAt(P0->V[10], i_)) * Num(P0->V[2])), D1 * Num(Call(P0->V[4], {e_}))))}})));
	return FVal();
}

/* lootOdds, line 1992 */
FVal F_lootOdds(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	double D1 = 0;
	FEnvPtr E1424 = NewEnv(nullptr, 11);
	const FVal& table_ = C[0];
	E1424->V[0] = C[1];
	if (IsUndef(E1424->V[0])) E1424->V[0] = NewObj();
	E1424->V[1] = Do(F_atLevel, {table_, Get(table_, A.by_level_), (T1 = Get(E1424->V[0], A.level_), Truthy(T1) ? T1 : FVal(0.))});
	E1424->V[2] = (T2 = Get(E1424->V[1], A.chance_), IsNil(T2) ? FVal(1.) : T2);
	E1424->V[3] = NewObj();
	FVal list_ = Send(Get(table_, A.entries_), A.map_, {Fn(F_fn_399, E1424)});
	E1424->V[4] = Fn(F_mean_1, E1424);
	E1424->V[5] = Fn(F_ok_2, E1424);
	for (FIter Q1(list_); Q1.Next();)
	{
		FVal e_ = Q1.Value;
		{
			if (!IsNil(Get(e_, A.chance_)))
			{
				FVal p_ = (Truthy(Call(E1424->V[5], {e_})) ? Do(F_entryChance, {e_, E1424->V[0]}) : FVal(0.));
				(T3 = Get(e_, A.id_), Put(E1424->V[3], T3, Obj({{A.p_, FVal((Num(p_) * Num(E1424->V[2])))}, {A.share_, p_}, {A.units_, FVal((D1 = (Num(p_) * Num(E1424->V[2])), D1 * Num(Call(E1424->V[4], {e_}))))}})));
			}
		}
	}
	FVal pool_ = Send(Send(list_, A.filter_, {Fn(F_fn_400, E1424)}), A.map_, {Fn(F_fn_401, E1424)});
	E1424->V[6] = Do(F_sum, {Send(pool_, A.map_, {Fn(F_fn_402, E1424)})});
	E1424->V[7] = (T4 = Get(E1424->V[1], A.picks_min_), IsNil(T4) ? FVal(1.) : T4);
	E1424->V[8] = FVal(JsMax({Num(E1424->V[7]), Num((T5 = Get(E1424->V[1], A.picks_max_), IsNil(T5) ? E1424->V[7] : T5))}));
	E1424->V[9] = Send(pool_, A.map_, {Fn(F_fn_403, E1424)});
	E1424->V[10] = Send(pool_, A.map_, {Fn(F_fn_404, E1424)});
	if (Truthy(Get(E1424->V[1], A.again_)))
	{
		{
			FEnvPtr E1435 = NewEnv(E1424, 1);
			E1435->V[0] = E1424->V[7];
			for (; (Le(E1435->V[0], E1424->V[8])); E1435 = CopyEnv(E1435), void(Step(E1435->V[0], 1, false)))
			{
				Send(pool_, A.forEach_, {Fn(F_fn_405, E1435)});
			}
		}
	}
	else
	{
		FEnvPtr E1437 = NewEnv(E1424, 1);
		FVal layer_ = NewMap(Arr({Arr({FVal(0.), FVal(1.)})}));
		E1437->V[0] = Arr({Send(pool_, A.map_, {Fn(F_fn_406, E1437)})});
		{
			double k_ = 1.;
			for (; ((Le(k_, E1424->V[8])) && (LenN(pool_) <= 16.)); void((k_++)))
			{
				FEnvPtr E1440 = NewEnv(E1437, 2);
				E1440->V[0] = NewMap(FVal());
				E1440->V[1] = FArrB().Spread(GetAt(E1437->V[0], (k_ - 1.))).End();
				for (FIter Q2(layer_); Q2.Next();)
				{
					FEnvPtr E1441 = NewEnv(E1440, 2);
					const FVal Q3 = AsList(Q2.Value);
					E1441->V[0] = ItemAt(Q3, 0);
					E1441->V[1] = ItemAt(Q3, 1);
					{
						FEnvPtr E1442 = NewEnv(E1441, 1);
						E1442->V[0] = FVal((Num(E1424->V[6]) - Num(Do(F_sum, {Send(pool_, A.map_, {Fn(F_fn_407, E1442)})}))));
						if ((Le(E1442->V[0], 1e-12)))
						{
							Send(E1440->V[0], A.set_, {E1441->V[0], (Add((T6 = Send(E1440->V[0], A.get_, {E1441->V[0]}), Truthy(T6) ? T6 : FVal(0.)), E1441->V[1]))});
							continue;
						}
						Send(pool_, A.forEach_, {Fn(F_fn_408, E1442)});
					}
				}
				(layer_ = E1440->V[0]);
				Send(E1437->V[0], A.push_, {E1440->V[1]});
			}
		}
		{
			FEnvPtr E1446 = NewEnv(E1437, 1);
			E1446->V[0] = E1424->V[7];
			for (; (Le(E1446->V[0], E1424->V[8])); E1446 = CopyEnv(E1446), void(Step(E1446->V[0], 1, false)))
			{
				Send(pool_, A.forEach_, {Fn(F_fn_409, E1446)});
			}
		}
	}
	Send(pool_, A.forEach_, {Fn(F_fn_410, E1424)});
	for (FIter Q4(list_); Q4.Next();)
	{
		FVal e_ = Q4.Value;
		{
			(T7 = E1424->V[3], T8 = Get(e_, A.id_), T9 = Get(T7, T8), Truthy(T9) ? T9 : Put(T7, T8, Obj({{A.p_, FVal(0.)}, {A.share_, FVal(0.)}, {A.units_, FVal(0.)}})));
		}
	}
	return E1424->V[3];
}

/* line 1943 */
static FVal F_fn_411(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(a_) - Num(b_)));
}

/* atLevel, line 1943 */
FVal F_atLevel(const FCall& C)
{
	const FVal& base_ = C[0];
	const FVal& by_ = C[1];
	const FVal& level_ = C[2];
	FVal out_ = FObjB().Spread(base_).End();
	for (FIter Q1(Send(Send(Keys((Truthy(by_) ? by_ : NewObj())), A.map_, {W.Number_}), A.sort_, {Fn(F_fn_411, nullptr)})); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			if ((Le(k_, level_)))
			{
				AssignAll({out_, GetAt(by_, k_)});
			}
		}
	}
	return out_;
}

/* chanceNow, line 1944 */
FVal F_chanceNow(const FCall& C)
{
	double D1 = 0, D2 = 0;
	const FVal& p_ = C[0];
	const FVal Q1 = C[1];
	FVal help_ = Get(Q1, A.help_);
	if (IsUndef(help_)) help_ = FVal(0.);
	FVal party_ = Get(Q1, A.party_);
	if (IsUndef(party_)) party_ = FVal(1.);
	FVal partyStep_ = Get(Q1, A.partyStep_);
	if (IsUndef(partyStep_)) partyStep_ = FVal(0.);
	FVal fortune_ = Get(Q1, A.fortune_);
	if (IsUndef(fortune_)) fortune_ = FVal(0.);
	FVal a_ = Do(F_clamp, {FVal((D1 = Num((Add(p_, help_))), D1 * (1. + (Num(partyStep_) * (JsMax({1., Num(party_)}) - 1.))))), FVal(0.), FVal(1.)});
	return FVal((1. - (D2 = (1. - Num(a_)), FMath::Pow(D2, (1. + (JsMax({0., Num(fortune_)}) / 100.))))));
}

/* counterOf, line 1945 */
FVal F_counterOf(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	return (T1 = Get(e_, A.counter_), Truthy(T1) ? T1 : Get(e_, A.id_));
}

/* line 1947 */
static FVal F_fn_413(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return P0->V[0];
}

/* line 1947 */
static FVal F_fn_412(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E1384 = NewEnv(P0, 1);
	E1384->V[0] = C[0];
	return (Truthy(Get(E1384->V[0], A.when_)) ? Arr({FObjB().Spread(E1384->V[0]).Set(A.then_, Do(F_manyOf, {Get(E1384->V[0], A.then_), P0->V[0]})).Set(A.else_, Do(F_manyOf, {Get(E1384->V[0], A.else_), P0->V[0]})).End()}) : (Is(Get(E1384->V[0], A.do_), A.loot_roll_) ? Send(Do(F_range, {P0->V[0]}), A.map_, {Fn(F_fn_413, E1384)}) : ((((Has(E1384->V[0], V(A.count_))) || Is(Get(E1384->V[0], A.do_), A.item_give_)) || Is(Get(E1384->V[0], A.do_), A.item_take_)) ? Arr({FObjB().Spread(E1384->V[0]).Set(A.count_, FVal((Num((T1 = Get(E1384->V[0], A.count_), IsNil(T1) ? FVal(1.) : T1)) * Num(P0->V[0])))).End()}) : Arr({E1384->V[0]}))));
}

/* manyOf, line 1947 */
FVal F_manyOf(const FCall& C)
{
	FEnvPtr E1383 = NewEnv(nullptr, 1);
	const FVal& list_ = C[0];
	E1383->V[0] = C[1];
	return Send((Truthy(list_) ? list_ : NewArr()), A.flatMap_, {Fn(F_fn_412, E1383)});
}

/* weightNow, line 1949 */
FVal F_weightNow(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	double D1 = 0, D2 = 0;
	const FVal& e_ = C[0];
	const FVal& tally_ = C[1];
	FVal left_ = C[2];
	if (IsUndef(left_)) left_ = FVal(Endless);
	return FVal(((Gt((T1 = Get(e_, A.value_), Truthy(T1) ? T1 : FVal(0.)), left_)) ? 0. : (D1 = Num(Get(e_, A.weight_)), D1 * (1. + (D2 = Num((T2 = Get(e_, A.help_step_), Truthy(T2) ? T2 : FVal(0.))), D2 * Num((T5 = (T3 = tally_, IsNil(T3) ? FVal() : (T4 = GetAt(T3, Do(F_counterOf, {e_})), IsNil(T4) ? FVal() : Get(T4, A.misses_))), Truthy(T5) ? T5 : FVal(0.))))))));
}

/* line 1951 */
static FVal F_fn_414(const FCall& C)
{
	const FVal& a_ = C[0];
	return FVal(Is(Get(a_, A.do_), A.loot_roll_));
}

/* opensTable, line 1951 */
FVal F_opensTable(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	return Send((T1 = Get(e_, A.reward_), Truthy(T1) ? T1 : NewArr()), A.some_, {Fn(F_fn_414, nullptr)});
}

/* line 2010 */
static FVal F_fn_415(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& r_ = C[0];
	return FVal((Same(Get(r_, A.quest_), P0->V[0])));
}

/* line 2011 */
static FVal F_fn_416(const FCall& C)
{
	const FVal& r_ = C[0];
	return FVal((Is(Get(r_, A.status_), A.active_) || Is(Get(r_, A.status_), A.ready_)));
}

/* line 2015 */
static FVal F_fn_417(const FCall& C)
{
	FVal T1;
	const FVal& s_ = C[0];
	return Arr({Get(s_, A.id_), Obj({{A.status_, (Truthy(LenN((T1 = Get(s_, A.needs_), Truthy(T1) ? T1 : NewArr()))) ? V(A.locked_) : V(A.open_))}, {A.count_, FVal(0.)}, {A.got_, NewArr()}})});
}

/* startQuest, line 2008 */
FVal F_startQuest(const FCall& C)
{
	FVal T1;
	FEnvPtr E1451 = NewEnv(nullptr, 1);
	const FVal& w_ = C[0];
	E1451->V[0] = C[1];
	const FVal& who_ = C[2];
	FVal events_ = C[3];
	if (IsUndef(events_)) events_ = NewArr();
	FVal q_ = Do(F_rec, {V(A.quest_), E1451->V[0]});
	if (!Truthy(q_))
	{
		return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.not_known_)}});
	}
	FVal runs_ = Send(Values((T1 = Get(w_, A.quests_), Truthy(T1) ? T1 : NewObj())), A.filter_, {Fn(F_fn_415, E1451)});
	if (Truthy(Send(runs_, A.some_, {Fn(F_fn_416, E1451)})))
	{
		return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.already_)}, {A.say_, Cat({Get(q_, A.title_), V(K[1441])})}});
	}
	if ((Truthy(LenN(runs_)) && Is(Get(q_, A.repeats_), A.never_)))
	{
		return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.once_)}, {A.say_, Cat({Get(q_, A.title_), V(K[1442])})}});
	}
	if ((Truthy(Get(q_, A.start_when_)) && (!Same(Get(Do(F_judge, {Get(q_, A.start_when_), FObjB().Spread(Do(F_ctxOf, {w_})).Set(A.w_, w_).Set(A.who_, who_).End()}), A.t_), FVal(true)))))
	{
		return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.not_now_)}, {A.say_, Cat({Get(q_, A.title_), V(K[1443]), Do(F_condText, {Get(q_, A.start_when_)})})}});
	}
	FVal key_ = (Add((Add(E1451->V[0], V(K[11]))), FVal((LenN(runs_) + 1.))));
	Put(w_, A.quests_, FObjB().Spread(Get(w_, A.quests_)).SetAt(key_, Obj({{A.key_, key_}, {A.quest_, E1451->V[0]}, {A.who_, who_}, {A.status_, V(A.active_)}, {A.steps_, FromEntries(Send(Get(q_, A.steps_), A.map_, {Fn(F_fn_417, E1451)}))}, {A.claims_, NewArr()}})).End());
	Send(events_, A.push_, {Do(F_eventRow, {w_, V(A.quest_started_), who_, Obj({{A.subject_, E1451->V[0]}, {A.kind_, V(A.quest_)}})})});
	Do(F_settleQuest, {w_, GetAt(Get(w_, A.quests_), key_), events_});
	return Obj({{A.ok_, FVal(true)}, {A.before_, V(K[1444])}, {A.after_, V(A.active_)}});
}

/* line 2022 */
static FVal F_fn_418(const FCall& C)
{
	const FVal& a_ = C[0];
	return Get(a_, A.event_);
}

/* line 2024 */
static FVal F_fn_419(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	FVal v_ = ItemAt(Q1, 1);
	return FVal(!Truthy(Do(F_fieldPass, {v_, (T1 = Get(P0->V[0], A.data_), IsNil(T1) ? FVal() : GetAt(T1, k_))})));
}

/* stepMatch, line 2021 */
FVal F_stepMatch(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E1456 = NewEnv(nullptr, 1);
	const FVal& s_ = C[0];
	E1456->V[0] = C[1];
	FVal alts_ = Send(FArrB().Add(Obj({{A.event_, Get(s_, A.event_)}, {A.subject_, Get(s_, A.subject_)}, {A.filter_, Get(s_, A.filter_)}})).Spread((T1 = Get(s_, A.also_), Truthy(T1) ? T1 : NewArr())).End(), A.filter_, {Fn(F_fn_418, E1456)});
	FVal why_ = V(K[1445]);
	for (FIter Q1(alts_); Q1.Next();)
	{
		FVal a_ = Q1.Value;
		if ((!Same(Get(a_, A.event_), Get(E1456->V[0], A.type_))))
		{
			continue;
		}
		if (((Truthy(Get(a_, A.subject_)) && !Is(Get(a_, A.subject_), K[195])) && (!Same(Get(a_, A.subject_), Get(E1456->V[0], A.subject_)))))
		{
			(why_ = Cat({V(K[1446]), Do(F_words, {(T2 = Get(E1456->V[0], A.subject_), Truthy(T2) ? T2 : V(A.none_))})}));
			continue;
		}
		FVal bad_ = Send(Entries((T3 = Get(a_, A.filter_), Truthy(T3) ? T3 : NewObj())), A.find_, {Fn(F_fn_419, E1456)});
		if (Truthy(bad_))
		{
			(why_ = Cat({Do(F_words, {GetAt(bad_, 0.)}), V(K[1447])}));
			continue;
		}
		return Obj({{A.hit_, FVal(true)}});
	}
	return Obj({{A.hit_, FVal(false)}, {A.why_, why_}});
}

/* feedQuests, line 2028 */
FVal F_feedQuests(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10;
	const FVal& w_ = C[0];
	const FVal& e_ = C[1];
	FVal events_ = C[2];
	if (IsUndef(events_)) events_ = NewArr();
	FVal notes_ = NewArr();
	for (FKeyIter Q1((T1 = Get(w_, A.quests_), Truthy(T1) ? T1 : NewObj())); Q1.Next();)
	{
		FVal key_ = Q1.Value;
		FVal run_ = Put(Get(w_, A.quests_), key_, FObjB().Spread(GetAt(Get(w_, A.quests_), key_)).Set(A.steps_, FObjB().Spread(Get(GetAt(Get(w_, A.quests_), key_), A.steps_)).End()).End());
		FVal q_ = Do(F_rec, {V(A.quest_), Get(run_, A.quest_)});
		if ((!Truthy(q_) || !Is(Get(run_, A.status_), A.active_)))
		{
			continue;
		}
		if (!Truthy(Send(Do(F_holderOf, {w_, q_, Get(run_, A.who_)}), A.includes_, {Get(e_, A.who_)})))
		{
			Send(notes_, A.push_, {Obj({{A.run_, key_}, {A.why_, Cat({Send(P->W_, A.name_, {w_, Get(e_, A.who_)}), V(K[1448])})}})});
			continue;
		}
		for (FIter Q2(Get(q_, A.steps_)); Q2.Next();)
		{
			FVal s_ = Q2.Value;
			FVal st_ = Put(Get(run_, A.steps_), Get(s_, A.id_), FObjB().Spread(GetAt(Get(run_, A.steps_), Get(s_, A.id_))).End());
			if ((!Is(Get(st_, A.status_), A.open_) || !Truthy(Get(s_, A.event_))))
			{
				continue;
			}
			FVal m_ = Do(F_stepMatch, {s_, e_});
			if (!Truthy(Get(m_, A.hit_)))
			{
				if (!Is(Get(m_, A.why_), K[1445]))
				{
					Send(notes_, A.push_, {Obj({{A.run_, key_}, {A.step_, Get(s_, A.id_)}, {A.why_, Get(m_, A.why_)}})});
				}
				continue;
			}
			FVal target_ = (Is(Get(s_, A.counts_), A.in_order_) ? FVal(LenN((T2 = Get(s_, A.in_order_), Truthy(T2) ? T2 : NewArr()))) : (T3 = Get(s_, A.target_), Truthy(T3) ? T3 : FVal(1.)));
			FVal val_ = (T4 = Get(e_, A.data_), IsNil(T4) ? FVal() : GetAt(T4, Get(s_, A.count_key_)));
			if (Is(Get(s_, A.counts_), A.events_))
			{
				(StepAt(st_, A.count_, 1, false));
			}
			else
			{
				if (Is(Get(s_, A.counts_), A.different_))
				{
					if (Truthy(Send(Get(st_, A.got_), A.includes_, {val_})))
					{
						Send(notes_, A.push_, {Obj({{A.run_, key_}, {A.step_, Get(s_, A.id_)}, {A.why_, Cat({Do(F_words, {val_}), V(K[1449])})}})});
						continue;
					}
					Put(st_, A.got_, FArrB().Spread(Get(st_, A.got_)).Add(val_).End());
					Put(st_, A.count_, FVal(LenN(Get(st_, A.got_))));
				}
				else
				{
					if (Is(Get(s_, A.counts_), A.sum_))
					{
						(T5 = st_, T6 = Get(T5, A.count_), Put(T5, A.count_, Add(T6, (T7 = FVal(Num(val_)), Truthy(T7) ? T7 : FVal(0.)))));
					}
					else
					{
						if (Is(Get(s_, A.counts_), A.in_order_))
						{
							FVal want_ = GetAt(Get(s_, A.in_order_), LenN(Get(st_, A.got_)));
							if ((Same(val_, want_)))
							{
								Put(st_, A.got_, FArrB().Spread(Get(st_, A.got_)).Add(val_).End());
							}
							else
							{
								if (Is(Get(s_, A.if_wrong_), A.fail_))
								{
									Put(st_, A.status_, V(A.missed_));
									Put(run_, A.status_, V(A.failed_));
								}
								else
								{
									if (!Is(Get(s_, A.if_wrong_), A.ignore_))
									{
										Put(st_, A.got_, ((Same(val_, GetAt(Get(s_, A.in_order_), 0.))) ? Arr({val_}) : NewArr()));
									}
								}
							}
							Put(st_, A.count_, FVal(LenN(Get(st_, A.got_))));
							if ((!Same(val_, want_)))
							{
								Send(notes_, A.push_, {Obj({{A.run_, key_}, {A.step_, Get(s_, A.id_)}, {A.why_, (Is(Get(s_, A.if_wrong_), A.ignore_) ? V(K[1450]) : Cat({V(K[1451])}))}})});
								continue;
							}
						}
						else
						{
							(T8 = st_, T9 = Get(T8, A.count_), Put(T8, A.count_, Add(T9, (T10 = Get(e_, A.amount_), Truthy(T10) ? T10 : FVal(1.)))));
						}
					}
				}
			}
			Put(st_, A.by_, Get(e_, A.who_));
			Send(notes_, A.push_, {Obj({{A.run_, key_}, {A.step_, Get(s_, A.id_)}, {A.hit_, FVal(true)}, {A.count_, FVal(JsMin({Num(Get(st_, A.count_)), Num(target_)}))}, {A.target_, target_}})});
			if ((Ge(Get(st_, A.count_), target_)))
			{
				Do(F_finishStep, {w_, run_, q_, s_, Get(e_, A.who_), events_});
			}
		}
		Do(F_settleQuest, {w_, run_, events_});
	}
	return notes_;
}

/* finishStep, line 2050 */
FVal F_finishStep(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& w_ = C[0];
	const FVal& run_ = C[1];
	const FVal& q_ = C[2];
	const FVal& s_ = C[3];
	const FVal& who_ = C[4];
	const FVal& events_ = C[5];
	Put(Get(run_, A.steps_), Get(s_, A.id_), FObjB().Spread(GetAt(Get(run_, A.steps_), Get(s_, A.id_))).Set(A.status_, V(A.done_)).Set(A.by_, who_).End());
	for (FIter Q1((T1 = Get(s_, A.closes_), Truthy(T1) ? T1 : NewArr())); Q1.Next();)
	{
		FVal c_ = Q1.Value;
		{
			if (Truthy(Send(Arr({V(A.open_), V(A.locked_)}), A.includes_, {(T2 = GetAt(Get(run_, A.steps_), c_), IsNil(T2) ? FVal() : Get(T2, A.status_))})))
			{
				Put(Get(run_, A.steps_), c_, FObjB().Spread(GetAt(Get(run_, A.steps_), c_)).Set(A.status_, V(A.skipped_)).End());
			}
		}
	}
	Send(events_, A.push_, {Do(F_eventRow, {w_, V(A.quest_step_done_), who_, Obj({{A.subject_, Get(q_, A.id_)}, {A.kind_, V(A.quest_)}, {A.step_, Get(s_, A.id_)}})})});
	for (FIter Q2((T3 = Get(s_, A.rewards_), Truthy(T3) ? T3 : NewArr())); Q2.Next();)
	{
		FVal r_ = Q2.Value;
		{
			Put(run_, A.claims_, FArrB().Spread(Get(run_, A.claims_)).Add(Obj({{A.reward_, Get(r_, A.id_)}, {A.step_, Get(s_, A.id_)}, {A.for_, who_}, {A.actions_, Get(r_, A.actions_)}, {A.state_, V(A.pending_)}})).End());
		}
	}
	return FVal();
}

/* line 2061 */
static FVal F_fn_420(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	return FVal(Is((T1 = GetAt(Get(P0->V[0], A.steps_), n_), IsNil(T1) ? FVal() : Get(T1, A.status_)), A.done_));
}

/* line 2061 */
static FVal F_fn_421(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	return Send(Arr({V(A.skipped_), V(A.missed_)}), A.includes_, {(T1 = GetAt(Get(P0->V[0], A.steps_), n_), IsNil(T1) ? FVal() : Get(T1, A.status_))});
}

/* line 2066 */
static FVal F_fn_422(const FCall& C)
{
	const FVal& s_ = C[0];
	return FVal(!Truthy(Get(s_, A.optional_)));
}

/* line 2066 */
static FVal F_fn_423(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal(Is(Get(GetAt(Get(P0->V[0], A.steps_), Get(s_, A.id_)), A.status_), A.done_));
}

/* line 2066 */
static FVal F_fn_424(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return Send(Arr({V(A.open_), V(A.locked_)}), A.includes_, {Get(GetAt(Get(P0->V[0], A.steps_), Get(s_, A.id_)), A.status_)});
}

/* line 2066 */
static FVal F_fn_425(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal(!Is(Get(GetAt(Get(P0->V[0], A.steps_), Get(s_, A.id_)), A.status_), A.skipped_));
}

/* line 2069 */
static FVal F_fn_426(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return GetAt(Get(P1->V[0], A.steps_), Get(s_, A.id_));
}

/* line 2069 */
static FVal F_fn_427(const FCall& C)
{
	const FVal& s_ = C[0];
	return FVal(Is(Get(s_, A.status_), A.done_));
}

/* line 2070 */
static FVal F_fn_428(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& r_ = C[0];
	return Obj({{A.reward_, Get(r_, A.id_)}, {A.for_, (Is(Get(r_, A.allocation_), A.holder_) ? Get(P1->V[0], A.who_) : P0->V[0])}, {A.all_, FVal(Is(Get(r_, A.allocation_), A.each_))}, {A.actions_, Get(r_, A.actions_)}, {A.state_, V(A.pending_)}});
}

/* settleQuest, line 2056 */
FVal F_settleQuest(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	FEnvPtr E1478 = NewEnv(nullptr, 1);
	const FVal& w_ = C[0];
	E1478->V[0] = C[1];
	FVal events_ = C[2];
	if (IsUndef(events_)) events_ = NewArr();
	FVal q_ = Do(F_rec, {V(A.quest_), Get(E1478->V[0], A.quest_)});
	FVal moved_ = FVal(true);
	double guard_ = 0.;
	while (((Truthy(moved_) && ((guard_++) < 20.)) && Is(Get(E1478->V[0], A.status_), A.active_)))
	{
		(moved_ = FVal(false));
		for (FIter Q1(Get(q_, A.steps_)); Q1.Next();)
		{
			FVal s_ = Q1.Value;
			FVal st_ = GetAt(Get(E1478->V[0], A.steps_), Get(s_, A.id_));
			if (Is(Get(st_, A.status_), A.locked_))
			{
				double done_ = LenN(Send((T1 = Get(s_, A.needs_), Truthy(T1) ? T1 : NewArr()), A.filter_, {Fn(F_fn_420, E1478)}));
				if ((Ge(done_, (T2 = Get(s_, A.needs_count_), Truthy(T2) ? T2 : FVal(LenN((T3 = Get(s_, A.needs_), Truthy(T3) ? T3 : NewArr())))))))
				{
					Put(Get(E1478->V[0], A.steps_), Get(s_, A.id_), FObjB().Spread(st_).Set(A.status_, V(A.open_)).End());
					(moved_ = FVal(true));
				}
				else
				{
					if ((Truthy(Send((T4 = Get(s_, A.needs_), Truthy(T4) ? T4 : NewArr()), A.every_, {Fn(F_fn_421, E1478)})) && Truthy(LenN(Get(s_, A.needs_)))))
					{
						Put(Get(E1478->V[0], A.steps_), Get(s_, A.id_), FObjB().Spread(st_).Set(A.status_, V(A.skipped_)).End());
						(moved_ = FVal(true));
					}
				}
			}
			else
			{
				if ((Is(Get(st_, A.status_), A.open_) && Truthy(Get(s_, A.done_when_))))
				{
					FVal j_ = Do(F_judge, {Get(s_, A.done_when_), FObjB().Spread(Do(F_ctxOf, {w_})).Set(A.w_, w_).Set(A.who_, Get(E1478->V[0], A.who_)).End()});
					if ((!IsUndef(Get(j_, A.have_)) && IsType(Get(j_, A.have_), A.number_)))
					{
						Put(Get(E1478->V[0], A.steps_), Get(s_, A.id_), FObjB().Spread(st_).Set(A.count_, Get(j_, A.have_)).End());
					}
					if ((Same(Get(j_, A.t_), FVal(true))))
					{
						Do(F_finishStep, {w_, E1478->V[0], q_, s_, Get(E1478->V[0], A.who_), events_});
						(moved_ = FVal(true));
					}
				}
			}
		}
		if ((Truthy(Get(q_, A.fail_when_)) && (Same(Get(Do(F_judge, {Get(q_, A.fail_when_), FObjB().Spread(Do(F_ctxOf, {w_})).Set(A.w_, w_).Set(A.who_, Get(E1478->V[0], A.who_)).End()}), A.t_), FVal(true)))))
		{
			Put(E1478->V[0], A.status_, V(A.failed_));
			Send(events_, A.push_, {Do(F_eventRow, {w_, V(A.quest_failed_), Get(E1478->V[0], A.who_), Obj({{A.subject_, Get(q_, A.id_)}, {A.kind_, V(A.quest_)}})})});
			return FVal();
		}
	}
	FVal need_ = Send(Get(q_, A.steps_), A.filter_, {Fn(F_fn_422, E1478)});
	double done_ = LenN(Send(need_, A.filter_, {Fn(F_fn_423, E1478)}));
	FVal open_ = Send(need_, A.some_, {Fn(F_fn_424, E1478)});
	FVal want_ = (T5 = Get(q_, A.needs_steps_), Truthy(T5) ? T5 : FVal(LenN(Send(need_, A.filter_, {Fn(F_fn_425, E1478)}))));
	if (((Is(Get(E1478->V[0], A.status_), A.active_) && (Ge(done_, want_))) && (Truthy(Get(q_, A.needs_steps_)) || !Truthy(open_))))
	{
		FEnvPtr E1494 = NewEnv(E1478, 1);
		Put(E1478->V[0], A.status_, (Is(Get(q_, A.ends_), A.by_itself_) ? V(A.done_) : V(A.ready_)));
		E1494->V[0] = (T7 = (T6 = Send(Send(Send(Get(q_, A.steps_), A.map_, {Fn(F_fn_426, E1494)}), A.filter_, {Fn(F_fn_427, E1494)}), A.pop_, {}), IsNil(T6) ? FVal() : Get(T6, A.by_)), Truthy(T7) ? T7 : Get(E1478->V[0], A.who_));
		Put(E1478->V[0], A.claims_, FArrB().Spread(Get(E1478->V[0], A.claims_)).Spread(Send((T8 = Get(q_, A.rewards_), Truthy(T8) ? T8 : NewArr()), A.map_, {Fn(F_fn_428, E1494)})).End());
		Send(events_, A.push_, {Do(F_eventRow, {w_, (Is(Get(E1478->V[0], A.status_), A.done_) ? V(A.quest_done_) : V(A.quest_ready_)), E1494->V[0], Obj({{A.subject_, Get(q_, A.id_)}, {A.kind_, V(A.quest_)}})})});
	}
	return FVal();
}

/* line 2077 */
static FVal F_fn_429(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	if (Is(Get(c_, A.state_), A.paid_))
	{
		return c_;
	}
	for (FIter Q1((Truthy(Get(c_, A.all_)) ? Get(P0->V[0], A.party_) : Arr({Get(c_, A.for_)}))); Q1.Next();)
	{
		FVal p_ = Q1.Value;
		FVal r_ = Do(F_runPlan, {P0->V[0], Get(c_, A.actions_), Obj({{A.who_, p_}})});
		Send(P0->V[2], A.push_, {Obj({{A.claim_, c_}, {A.r_, r_}})});
		if (!Truthy(Get(r_, A.ok_)))
		{
			return c_;
		}
		AssignAll({P0->V[0], Get(r_, A.w_), Obj({{A.quests_, Get(P0->V[0], A.quests_)}})});
		Send(P0->V[1], A.push_, FArrB().Spread(Get(r_, A.events_)).List());
	}
	return FObjB().Spread(c_).Set(A.state_, V(A.paid_)).End();
}

/* payClaims, line 2075 */
FVal F_payClaims(const FCall& C)
{
	FEnvPtr E1498 = NewEnv(nullptr, 3);
	E1498->V[0] = C[0];
	const FVal& key_ = C[1];
	E1498->V[1] = C[2];
	if (IsUndef(E1498->V[1])) E1498->V[1] = NewArr();
	FVal run_ = GetAt(Get(E1498->V[0], A.quests_), key_);
	E1498->V[2] = NewArr();
	Put(run_, A.claims_, Send(Get(run_, A.claims_), A.map_, {Fn(F_fn_429, E1498)}));
	if (Is(Get(run_, A.status_), A.ready_))
	{
		Put(run_, A.status_, V(A.done_));
		Send(E1498->V[1], A.push_, {Do(F_eventRow, {E1498->V[0], V(A.quest_done_), Get(run_, A.who_), Obj({{A.subject_, Get(run_, A.quest_)}, {A.kind_, V(A.quest_)}})})});
	}
	return E1498->V[2];
}

/* holderOf, line 2007 */
FVal F_holderOf(const FCall& C)
{
	FVal T1, T2;
	const FVal& w_ = C[0];
	const FVal& q_ = C[1];
	const FVal& who_ = C[2];
	return (Is(Get(q_, A.holder_), A.party_) ? Get(w_, A.party_) : (Is(Get(q_, A.holder_), A.group_) ? (T2 = (T1 = Do(F_rec, {V(A.group_), Get(q_, A.group_)}), IsNil(T1) ? FVal() : Get(T1, A.members_)), Truthy(T2) ? T2 : Get(w_, A.party_)) : Arr({who_})));
}

/* fieldPass, line 2020 */
FVal F_fieldPass(const FCall& C)
{
	const FVal& want_ = C[0];
	const FVal& got_ = C[1];
	return (IsArr(want_) ? Send(want_, A.includes_, {got_}) : FVal((Truthy(Do(F_isObj, {want_})) ? (((IsUndef(Get(want_, A.at_least_)) || (Ge(got_, Get(want_, A.at_least_)))) && (IsUndef(Get(want_, A.at_most_)) || (Le(got_, Get(want_, A.at_most_))))) && (IsUndef(Get(want_, A.not_)) || (!Same(got_, Get(want_, A.not_))))) : (Same(want_, got_)))));
}

void Hoist_Plans()
{
	P->runPlan_ = Fn(F_runPlan, nullptr);
	P->note_ = Fn(F_note, nullptr);
	P->act_ = Fn(F_act, nullptr);
	P->applyEffect_ = Fn(F_applyEffect, nullptr);
	P->entryChance_ = Fn(F_entryChance, nullptr);
	P->rollLoot_ = Fn(F_rollLoot, nullptr);
	P->lootOdds_ = Fn(F_lootOdds, nullptr);
	P->startQuest_ = Fn(F_startQuest, nullptr);
	P->stepMatch_ = Fn(F_stepMatch, nullptr);
	P->feedQuests_ = Fn(F_feedQuests, nullptr);
	P->finishStep_ = Fn(F_finishStep, nullptr);
	P->settleQuest_ = Fn(F_settleQuest, nullptr);
	P->payClaims_ = Fn(F_payClaims, nullptr);
}

#pragma optimize("", off)
void Main_Plans()
{
	{
		P->planText_ = Fn(F_planText, nullptr);
		P->eventRow_ = Fn(F_eventRow, nullptr);
		P->COUNTED_ = NewWeakSet(FVal());
		P->timesOf_ = Fn(F_timesOf, nullptr);
		P->factHolder_ = Fn(F_factHolder, nullptr);
		P->factOf_ = Fn(F_factOf, nullptr);
		P->setFact_ = Fn(F_setFact, nullptr);
		P->stateOf_ = Fn(F_stateOf, nullptr);
	}
	{
		P->fortuneOf_ = Fn(F_fortuneOf, nullptr);
	}
	{
		P->atLevel_ = Fn(F_atLevel, nullptr);
		P->chanceNow_ = Fn(F_chanceNow, nullptr);
		P->counterOf_ = Fn(F_counterOf, nullptr);
		P->manyOf_ = Fn(F_manyOf, nullptr);
		P->weightNow_ = Fn(F_weightNow, nullptr);
		P->opensTable_ = Fn(F_opensTable, nullptr);
	}
	{
		P->holderOf_ = Fn(F_holderOf, nullptr);
		P->fieldPass_ = Fn(F_fieldPass, nullptr);
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
