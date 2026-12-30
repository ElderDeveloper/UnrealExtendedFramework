// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 1345 */
static FVal F_fn_240(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return GetAt(GetAt(Get(P->D_, A.cols_), P0->V[0]), c_);
}

/* line 1345 */
static FVal F_fn_241(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& c_ = C[0];
	return Arr({c_, (T1 = GetAt(P0->V[1], c_), IsNil(T1) ? Null : T1)});
}

/* put, line 1345 */
static FVal F_put_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E806 = NewEnv(P0, 2);
	E806->V[0] = C[0];
	E806->V[1] = C[1];
	return (T1 = Send(Get(P->D_, A.has_), A.has_, {E806->V[0]}), Truthy(T1) ? Send(P0->V[0], A.push_, {Obj({{A.table_, E806->V[0]}, {A.row_, FromEntries(Send(Send(GetAt(P->WORLD_COLS_, E806->V[0]), A.filter_, {Fn(F_fn_240, E806)}), A.map_, {Fn(F_fn_241, E806)}))}})}) : T1);
}

/* line 1354 */
static FVal F_fn_243(const FCall& C)
{
	const FVal& g_ = C[0];
	return Get(g_, A.label_);
}

/* line 1354 */
static FVal F_fn_242(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10;
	const FVal& L_ = C[0];
	const FVal& i_ = C[1];
	FVal e_ = (T1 = Do(F_rec, {V(A.effect_), Get(L_, A.effect_)}), Truthy(T1) ? T1 : NewObj());
	FVal left_ = (T2 = Get(L_, A.until_), IsNil(T2) ? Null : T2);
	Call(P1->V[1], {V(A.effect_live_), Obj({{A.effect_live_id_, Get(L_, A.id_)}, {A.effect_id_, Get(L_, A.effect_)}, {A.owner_id_, P0->V[0]}, {A.origin_id_, (T3 = Get(L_, A.source_), Truthy(T3) ? T3 : V(K[5]))}, {A.stack_key_, (Is((T4 = Get(e_, A.stacking_), IsNil(T4) ? FVal() : Get(T4, A.by_)), A.source_) ? (T5 = Get(L_, A.source_), Truthy(T5) ? T5 : V(K[5])) : V(K[5]))}, {A.stacks_, (T6 = Get(L_, A.stacks_), Truthy(T6) ? T6 : FVal(1.))}, {A.level_, (T7 = Get(L_, A.level_), Truthy(T7) ? T7 : FVal(1.))}, {A.program_, Call(P1->V[3], {Obj({{A.while_active_, Get(e_, A.while_active_)}, {A.on_tick_, Get(e_, A.on_tick_)}, {A.gives_, Get(e_, A.gives_)}, {A.alters_, Get(e_, A.alters_)}})})}, {A.numbers_, Call(P1->V[3], {(T8 = Get(L_, A.inputs_), Truthy(T8) ? T8 : NewObj())})}, {A.tags_, Call(P1->V[3], {(T9 = Get(e_, A.tags_), Truthy(T9) ? T9 : NewArr())})}, {A.labels_, Call(P1->V[3], {Send(Send((T10 = Get(e_, A.gives_), Truthy(T10) ? T10 : NewArr()), A.map_, {Fn(F_fn_243, P0)}), A.filter_, {W.Boolean_})})}, {A.about_, Call(P1->V[3], {(Truthy(Get(L_, A.via_)) ? Obj({{A.via_, Get(L_, A.via_)}}) : NewObj())})}, {A.sequence_, (Add(i_, FVal(1.)))}, {A.started_at_, P1->V[2]}, {A.seconds_, left_}, {A.ends_at_, (IsNull(left_) ? Null : (Add(P1->V[2], left_)))}, {A.period_, (IsType(Get(e_, A.period_), A.number_) ? Get(e_, A.period_) : Null)}, {A.tick_from_, P1->V[2]}})});
	return FVal();
}

/* line 1364 */
static FVal F_fn_244(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), P0->V[0])));
}

/* worldRows, line 1344 */
FVal F_worldRows(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16, T17, T18, T19, T20, T21, T22, T23, T24, T25, T26, T27, T28, T29, T30, T31, T32, T33;
	FEnvPtr E805 = NewEnv(nullptr, 4);
	const FVal& w_ = C[0];
	const FVal& file_ = C[1];
	E805->V[0] = NewArr();
	E805->V[1] = Fn(F_put_2, E805);
	E805->V[2] = Do(F_worldNow, {w_});
	E805->V[3] = FunctionOf(A.JSON_, A.stringify_);
	for (FIter Q1(Arr({Arr({V(A.day_), Get(w_, A.day_)}), Arr({V(A.hour_), Get(w_, A.hour_)}), Arr({V(A.seed_), Get(w_, A.seed_)})})); Q1.Next();)
	{
		const FVal Q2 = AsList(Q1.Value);
		FVal k_ = ItemAt(Q2, 0);
		FVal v_ = ItemAt(Q2, 1);
		{
			Call(E805->V[1], {V(A.rule_fact_), Obj({{A.holder_id_, V(A.world_)}, {A.fact_, k_}, {A.value_, v_}})});
		}
	}
	for (FIter Q3(Entries((T1 = Get(w_, A.facts_), Truthy(T1) ? T1 : NewObj()))); Q3.Next();)
	{
		const FVal Q4 = AsList(Q3.Value);
		FVal k_ = ItemAt(Q4, 0);
		FVal v_ = ItemAt(Q4, 1);
		FVal i_ = Send(k_, A.indexOf_, {V(K[1272])});
		Call(E805->V[1], {V(A.rule_fact_), Obj({{A.holder_id_, Send(k_, A.slice_, {FVal(0.), i_})}, {A.fact_, Send(k_, A.slice_, {(Add(i_, FVal(1.)))})}, {A.value_, v_}})});
	}
	for (FIter Q5(Entries((T2 = Get(w_, A.owners_), Truthy(T2) ? T2 : NewObj()))); Q5.Next();)
	{
		FEnvPtr E812 = NewEnv(E805, 1);
		const FVal Q6 = AsList(Q5.Value);
		E812->V[0] = ItemAt(Q6, 0);
		FVal o_ = ItemAt(Q6, 1);
		if ((!Truthy(Do(F_rec, {V(A.set_), Get(o_, A.set_)})) || (Truthy(file_) && Truthy(Get(o_, A.lent_)))))
		{
			continue;
		}
		Call(E805->V[1], {V(A.attribute_owner_), Obj({{A.owner_id_, E812->V[0]}, {A.attribute_set_id_, Get(o_, A.set_)}, {A.player_id_, (Truthy(Get(o_, A.other_)) ? V(K[5]) : E812->V[0])}, {A.area_id_, (Truthy(Get(o_, A.other_)) ? V(K[5]) : (T4 = GetAt((T3 = Get(w_, A.near_), Truthy(T3) ? T3 : NewArr()), 0.), Truthy(T4) ? T4 : V(K[5])))}, {A.level_, (T5 = Get(o_, A.level_), Truthy(T5) ? T5 : FVal(1.))}, {A.away_at_, ((Truthy(Get(o_, A.other_)) || Truthy(Send(Get(w_, A.party_), A.includes_, {E812->V[0]}))) ? Null : FVal(0.))}})});
		Call(E805->V[1], {V(A.editor_desk_), Obj({{A.kind_, V(A.owner_)}, {A.id_, E812->V[0]}, {A.desk_, Call(E805->V[3], {FObjB().Set(A.name_, Get(o_, A.name_)).Set(A.face_, Get(o_, A.face_)).Spread(((Truthy(Get(o_, A.other_)) || !Truthy(Send(Get(w_, A.party_), A.includes_, {E812->V[0]}))) ? NewObj() : Obj({{A.seat_, Send(Get(w_, A.party_), A.indexOf_, {E812->V[0]})}}))).End()})}})});
		FVal used_ = NewSet(FVal());
		for (FIter Q7(Do(F_all, {V(A.attribute_)})); Q7.Next();)
		{
			FVal a_ = Q7.Value;
			FVal v_ = Do(F_attrOf, {w_, E812->V[0], Get(a_, A.id_)});
			if (!Truthy(Get(v_, A.held_)))
			{
				continue;
			}
			Call(E805->V[1], {V(A.attribute_value_), Obj({{A.owner_id_, E812->V[0]}, {A.attribute_id_, Get(a_, A.id_)}, {A.value_, Get(v_, A.value_)}, {A.earned_, (Truthy(Get(v_, A.pool_)) ? FVal(0.) : (T6 = Get(v_, A.earned_), Truthy(T6) ? T6 : FVal(0.)))}, {A.empty_, FVal(((Truthy(Get(v_, A.pool_)) && (Le(Get(v_, A.value_), Get(v_, A.min_)))) ? 1. : 0.))}, {A.seen_, (T7 = GetAt(Obj({{A.server_, FVal(0.)}, {A.owner_, FVal(1.)}}), Get(a_, A.seen_by_)), IsNil(T7) ? FVal(2.) : T7)}, {A.tells_, FVal((Truthy(Get(a_, A.tells_)) ? 1. : 0.))}})});
			if (!Truthy(Get(v_, A.pool_)))
			{
				double n_ = 0.;
				for (FIter Q8(Do(F_modsOf, {w_, E812->V[0], Get(a_, A.id_)})); Q8.Next();)
				{
					FVal m_ = Q8.Value;
					const FVal Q9 = Send(Get(m_, A.key_), A.split_, {Rx(25)});
					const FVal Q10 = AsList(Q9);
					FVal src_ = ItemAt(Q10, 0);
					FVal part_ = ItemAt(Q10, 1);
					FVal tr_ = FVal(Is(Get(Get(m_, A.from_), A.kind_), A.track_));
					FVal sk_ = (Truthy(tr_) ? Get(m_, A.key_) : src_);
					FVal pn_ = (Truthy(tr_) ? FVal(0.) : (T8 = FVal(Num(part_)), Truthy(T8) ? T8 : FVal(0.)));
					while (Truthy(Send(used_, A.has_, {(Add((Add(sk_, V(K[1272]))), pn_))})))
					{
						Step(pn_, 1, false);
					}
					Send(used_, A.add_, {(Add((Add(sk_, V(K[1272]))), pn_))});
					Call(E805->V[1], {V(A.attribute_modifier_), Obj({{A.owner_id_, E812->V[0]}, {A.source_kind_, (Truthy(tr_) ? V(A.progression_) : V(A.effect_))}, {A.source_id_, sk_}, {A.part_, pn_}, {A.attribute_id_, Get(a_, A.id_)}, {A.layer_, (T9 = Get(m_, A.layer_), Truthy(T9) ? T9 : FVal(0.))}, {A.op_, (T10 = Get(m_, A.op_), Truthy(T10) ? T10 : V(A.add_))}, {A.amount_, Get(m_, A.amount_)}, {A.sequence_, FVal((++n_))}})});
				}
			}
		}
		Send((T11 = Get(o_, A.live_), Truthy(T11) ? T11 : NewArr()), A.forEach_, {Fn(F_fn_242, E812)});
		for (FIter Q11(Entries((T12 = Get(o_, A.ranks_), Truthy(T12) ? T12 : NewObj()))); Q11.Next();)
		{
			const FVal Q12 = AsList(Q11.Value);
			FVal t_ = ItemAt(Q12, 0);
			FVal ranks_ = ItemAt(Q12, 1);
			{
				for (FIter Q13(Entries(ranks_)); Q13.Next();)
				{
					const FVal Q14 = AsList(Q13.Value);
					FVal n_ = ItemAt(Q14, 0);
					FVal k_ = ItemAt(Q14, 1);
					{
						if ((Gt(k_, 0.)))
						{
							Call(E805->V[1], {V(A.progression_owned_), Obj({{A.holder_id_, E812->V[0]}, {A.progression_track_id_, t_}, {A.progression_node_id_, n_}, {A.ranks_, k_}})});
						}
					}
				}
			}
		}
		for (FIter Q15(Entries((T13 = Get(o_, A.known_), Truthy(T13) ? T13 : NewObj()))); Q15.Next();)
		{
			const FVal Q16 = AsList(Q15.Value);
			FVal t_ = ItemAt(Q16, 0);
			FVal list_ = ItemAt(Q16, 1);
			{
				for (FIter Q17(list_); Q17.Next();)
				{
					FVal n_ = Q17.Value;
					{
						Call(E805->V[1], {V(A.progression_discovery_), Obj({{A.holder_id_, E812->V[0]}, {A.progression_track_id_, t_}, {A.progression_node_id_, n_}})});
					}
				}
			}
		}
		for (FIter Q18(Entries((T14 = Get(o_, A.tally_), Truthy(T14) ? T14 : NewObj()))); Q18.Next();)
		{
			const FVal Q19 = AsList(Q18.Value);
			FVal c_ = ItemAt(Q19, 0);
			FVal v_ = ItemAt(Q19, 1);
			{
				Call(E805->V[1], {V(A.loot_tally_), Obj({{A.holder_id_, E812->V[0]}, {A.counter_, c_}, {A.misses_, (T15 = Get(v_, A.misses_), Truthy(T15) ? T15 : FVal(0.))}, {A.hits_, (T16 = Get(v_, A.hits_), Truthy(T16) ? T16 : FVal(0.))}})});
			}
		}
	}
	for (FIter Q20(Values((T17 = Get(w_, A.bags_), Truthy(T17) ? T17 : NewObj()))); Q20.Next();)
	{
		FVal b_ = Q20.Value;
		FVal d_ = Do(F_rec, {V(A.container_), Get(b_, A.def_)});
		Call(E805->V[1], {V(A.item_container_), Obj({{A.item_container_id_, Get(b_, A.id_)}, {A.item_container_def_id_, Get(b_, A.def_)}, {A.player_id_, (T18 = Get(b_, A.owner_), Truthy(T18) ? T18 : V(K[5]))}})});
		for (FIter Q21(Get(b_, A.stacks_)); Q21.Next();)
		{
			FVal s_ = Q21.Value;
			{
				Call(E805->V[1], {V(A.item_stack_), Obj({{A.item_stack_id_, Get(s_, A.id_)}, {A.item_container_id_, Get(b_, A.id_)}, {A.slot_, Do(F_cellOf, {d_, s_})}, {A.turned_, FVal((Truthy(Get(s_, A.turn_)) ? 1. : 0.))}, {A.item_id_, Get(s_, A.item_)}, {A.quantity_, Get(s_, A.n_)}, {A.held_by_, (T19 = Get(s_, A.held_), Truthy(T19) ? T19 : V(K[5]))}})});
			}
		}
	}
	for (FKeyIter Q22((T20 = Get(w_, A.heard_), Truthy(T20) ? T20 : NewObj())); Q22.Next();)
	{
		FVal k_ = Q22.Value;
		const FVal Q23 = Send(k_, A.split_, {V(K[27])});
		const FVal Q24 = AsList(Q23);
		FVal p_ = ItemAt(Q24, 0);
		FVal d_ = ItemAt(Q24, 1);
		Call(E805->V[1], {V(A.dialogue_seen_), Obj({{A.player_id_, p_}, {A.seen_id_, d_}, {A.times_, ((Same(GetAt(Get(w_, A.heard_), k_), FVal(true))) ? FVal(1.) : GetAt(Get(w_, A.heard_), k_))}})});
	}
	for (FIter Q25(Entries((T21 = Get(w_, A.objects_), Truthy(T21) ? T21 : NewObj()))); Q25.Next();)
	{
		const FVal Q26 = AsList(Q25.Value);
		FVal id_ = ItemAt(Q26, 0);
		FVal o_ = ItemAt(Q26, 1);
		{
			Call(E805->V[1], {V(A.interaction_instance_), Obj({{A.object_id_, id_}, {A.interaction_kind_id_, id_}, {A.state_, Get(o_, A.state_)}, {A.stock_, (T22 = Get(o_, A.stock_), Truthy(T22) ? T22 : FVal(0.))}})});
		}
	}
	if (Truthy(file_))
	{
		for (FIter Q27(Entries((T23 = Get(w_, A.totals_), Truthy(T23) ? T23 : NewObj()))); Q27.Next();)
		{
			const FVal Q28 = AsList(Q27.Value);
			FVal k_ = ItemAt(Q28, 0);
			FVal v_ = ItemAt(Q28, 1);
			const FVal Q29 = Send(k_, A.split_, {V(K[1272])});
			const FVal Q30 = AsList(Q29);
			FVal type_ = ItemAt(Q30, 0);
			FVal subject_ = ItemAt(Q30, 1);
			FVal player_id_ = ItemAt(Q30, 2);
			Call(E805->V[1], {V(A.rule_total_), Obj({{A.type_, type_}, {A.subject_, subject_}, {A.player_id_, player_id_}, {A.times_, Get(v_, A.times_)}, {A.amount_, Get(v_, A.amount_)}})});
		}
	}
	FVal last_ = NewObj();
	for (FIter Q31(Values((T24 = Get(w_, A.quests_), Truthy(T24) ? T24 : NewObj()))); Q31.Next();)
	{
		FVal q_ = Q31.Value;
		FVal d_ = Do(F_rec, {V(A.quest_), Get(q_, A.quest_)});
		FVal h_ = (Is((T25 = d_, IsNil(T25) ? FVal() : Get(T25, A.holder_)), A.party_) ? V(A.party_) : (Is((T26 = d_, IsNil(T26) ? FVal() : Get(T26, A.holder_)), A.group_) ? (T27 = Get(d_, A.group_), Truthy(T27) ? T27 : V(A.party_)) : Get(q_, A.who_)));
		Put(last_, (Add((Add(h_, V(K[1272]))), Get(q_, A.quest_))), Obj({{A.q_, q_}, {A.d_, d_}, {A.h_, h_}}));
	}
	for (FIter Q32(Values(last_)); Q32.Next();)
	{
		const FVal Q33 = Q32.Value;
		FVal q_ = Get(Q33, A.q_);
		FVal d_ = Get(Q33, A.d_);
		FVal h_ = Get(Q33, A.h_);
		Call(E805->V[1], {V(A.quest_state_), Obj({{A.holder_id_, h_}, {A.quest_id_, Get(q_, A.quest_)}, {A.status_, Get(q_, A.status_)}, {A.run_, (T28 = FVal(Num(GetAt(Send(Get(q_, A.key_), A.split_, {V(K[11])}), 1.))), Truthy(T28) ? T28 : FVal(1.))}, {A.day_, Get(w_, A.day_)}, {A.started_at_, E805->V[2]}, {A.data_, Call(E805->V[3], {Obj({{A.by_, Get(q_, A.who_)}, {A.claims_, Get(q_, A.claims_)}})})}})});
		for (FIter Q34(Entries(Get(q_, A.steps_))); Q34.Next();)
		{
			FEnvPtr E838 = NewEnv(E805, 1);
			const FVal Q35 = AsList(Q34.Value);
			E838->V[0] = ItemAt(Q35, 0);
			FVal v_ = ItemAt(Q35, 1);
			{
				Call(E805->V[1], {V(A.quest_progress_), Obj({{A.holder_id_, h_}, {A.quest_step_id_, E838->V[0]}, {A.quest_id_, Get(q_, A.quest_)}, {A.status_, (Is(Get(v_, A.status_), A.missed_) ? V(A.skipped_) : Get(v_, A.status_))}, {A.count_, (T29 = Get(v_, A.count_), Truthy(T29) ? T29 : FVal(0.))}, {A.target_, (T32 = (T30 = d_, IsNil(T30) ? FVal() : (T31 = Send(Get(T30, A.steps_), A.find_, {Fn(F_fn_244, E838)}), IsNil(T31) ? FVal() : Get(T31, A.target_))), Truthy(T32) ? T32 : FVal(1.))}, {A.got_, Call(E805->V[3], {(T33 = Get(v_, A.got_), Truthy(T33) ? T33 : NewArr())})}})});
			}
		}
	}
	return E805->V[0];
}

/* from, line 1369 */
static FVal F_from_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	FVal more_ = C[1];
	if (IsUndef(more_)) more_ = V(K[5]);
	return (Truthy(Send(Get(P->D_, A.has_), A.has_, {t_})) ? Call(P0->V[0], {Cat({V(K[1227]), t_, V(K[6]), more_})}) : NewArr());
}

/* line 1369 */
static FVal F_fn_245(const FCall& C)
{
	const FVal& x_ = C[0];
	return Arr({Get(x_, A.id_), JsonParse(Get(x_, A.desk_))});
}

/* line 1373 */
static FVal F_fn_246(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	double D1 = 0;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((D1 = Num((T2 = (T1 = Send(P0->V[1], A.get_, {a_}), IsNil(T1) ? FVal() : Get(T1, A.seat_)), IsNil(T2) ? FVal(99.) : T2)), D1 - Num((T4 = (T3 = Send(P0->V[1], A.get_, {b_}), IsNil(T3) ? FVal() : Get(T3, A.seat_)), IsNil(T4) ? FVal(99.) : T4))));
}

/* line 1385 */
static FVal F_fn_247(const FCall& C)
{
	FVal T1;
	const FVal& s_ = C[0];
	return (T1 = Get(s_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.face_));
}

/* readWorld, line 1368 */
FVal F_readWorld(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16, T17, T18, T19, T20, T21, T22, T23, T24, T25, T26, T27, T28, T29, T30, T31, T32, T33, T34, T35, T36, T37;
	FEnvPtr E840 = NewEnv(nullptr, 2);
	E840->V[0] = C[0];
	FVal from_ = Fn(F_from_1, E840);
	E840->V[1] = NewMap((Truthy(Send(Get(P->D_, A.has_), A.has_, {V(A.editor_desk_)})) ? Send(Call(E840->V[0], {V(K[1273])}), A.map_, {Fn(F_fn_245, E840)}) : NewArr()));
	FVal w_ = Obj({{A.who_, V(K[5])}, {A.party_, NewArr()}, {A.day_, FVal(1.)}, {A.hour_, FVal(12.)}, {A.seed_, FVal(1.)}, {A.view_, V(A.host_)}, {A.near_, NewArr()}, {A.facts_, NewObj()}, {A.totals_, NewObj()}, {A.opened_, NewObj()}, {A.heard_, NewObj()}, {A.quests_, NewObj()}, {A.owners_, NewObj()}, {A.bags_, NewObj()}, {A.objects_, NewObj()}});
	for (FIter Q1(Call(from_, {V(A.rule_fact_)})); Q1.Next();)
	{
		FVal f_ = Q1.Value;
		{
			if ((Is(Get(f_, A.holder_id_), A.world_) && Truthy(Send(Arr({V(A.day_), V(A.hour_), V(A.seed_)}), A.includes_, {Get(f_, A.fact_)}))))
			{
				Put(w_, Get(f_, A.fact_), Get(f_, A.value_));
			}
			else
			{
				Put(Get(w_, A.facts_), (Add((Add(Get(f_, A.holder_id_), V(K[1272]))), Get(f_, A.fact_))), Get(f_, A.value_));
			}
		}
	}
	for (FIter Q2(Call(from_, {V(A.attribute_owner_), V(K[1274])})); Q2.Next();)
	{
		FVal o_ = Q2.Value;
		FVal d_ = (T1 = Send(E840->V[1], A.get_, {Get(o_, A.owner_id_)}), Truthy(T1) ? T1 : NewObj());
		FVal player_ = FVal(!!Truthy(Get(o_, A.player_id_)));
		(T2 = Get(w_, A.owners_), T3 = Get(o_, A.owner_id_), Put(T2, T3, FObjB().Set(A.name_, (T4 = Get(d_, A.name_), Truthy(T4) ? T4 : Do(F_title, {Get(o_, A.owner_id_)}))).Set(A.face_, Get(d_, A.face_)).Set(A.set_, Get(o_, A.attribute_set_id_)).Set(A.level_, (T5 = Get(o_, A.level_), Truthy(T5) ? T5 : FVal(1.))).Set(A.live_, NewArr()).Set(A.ranks_, NewObj()).Set(A.known_, NewObj()).Spread((Truthy(player_) ? NewObj() : Obj({{A.other_, FVal(true)}}))).End()));
		if ((Truthy(player_) && IsNull(Get(o_, A.away_at_))))
		{
			Send(Get(w_, A.party_), A.push_, {Get(o_, A.owner_id_)});
		}
		if (((Truthy(player_) && Truthy(Get(o_, A.area_id_))) && !Truthy(Send(Get(w_, A.near_), A.includes_, {Get(o_, A.area_id_)}))))
		{
			Send(Get(w_, A.near_), A.push_, {Get(o_, A.area_id_)});
		}
	}
	Send(Get(w_, A.party_), A.sort_, {Fn(F_fn_246, E840)});
	for (FIter Q3(Call(from_, {V(A.attribute_value_)})); Q3.Next();)
	{
		FVal v_ = Q3.Value;
		FVal o_ = GetAt(Get(w_, A.owners_), Get(v_, A.owner_id_));
		FVal a_ = (T6 = Get(Get(P->D_, A.kinds_), A.attribute_), IsNil(T6) ? FVal() : GetAt(T6, Get(v_, A.attribute_id_)));
		if ((!Truthy(o_) || !Truthy(a_)))
		{
			continue;
		}
		if (Is(Get(a_, A.kind_), A.pool_))
		{
			Put((T7 = o_, T8 = Get(T7, A.pool_), Truthy(T8) ? T8 : Put(T7, A.pool_, NewObj())), Get(v_, A.attribute_id_), Get(v_, A.value_));
		}
		else
		{
			if (Truthy(Get(v_, A.earned_)))
			{
				Put((T9 = o_, T10 = Get(T9, A.earned_), Truthy(T10) ? T10 : Put(T9, A.earned_, NewObj())), Get(v_, A.attribute_id_), Get(v_, A.earned_));
			}
		}
	}
	for (FIter Q4(Call(from_, {V(A.effect_live_), V(K[1275])})); Q4.Next();)
	{
		FVal L_ = Q4.Value;
		{
			(T11 = GetAt(Get(w_, A.owners_), Get(L_, A.owner_id_)), IsNil(T11) ? FVal() : (T12 = Get(T11, A.live_), Send(T12, A.push_, {Obj({{A.id_, Get(L_, A.effect_live_id_)}, {A.effect_, Get(L_, A.effect_id_)}, {A.source_, (T13 = Get(L_, A.origin_id_), Truthy(T13) ? T13 : FVal())}, {A.level_, Get(L_, A.level_)}, {A.stacks_, Get(L_, A.stacks_)}, {A.inputs_, JsonParse(Get(L_, A.numbers_))}, {A.via_, Get(JsonParse(Get(L_, A.about_)), A.via_)}, {A.until_, Get(L_, A.seconds_)}})})));
		}
	}
	for (FIter Q5(Call(from_, {V(A.progression_owned_)})); Q5.Next();)
	{
		FVal p_ = Q5.Value;
		FVal o_ = GetAt(Get(w_, A.owners_), Get(p_, A.holder_id_));
		if (Truthy(o_))
		{
			Put((T14 = Get(o_, A.ranks_), T15 = Get(p_, A.progression_track_id_), T16 = Get(T14, T15), Truthy(T16) ? T16 : Put(T14, T15, NewObj())), Get(p_, A.progression_node_id_), Get(p_, A.ranks_));
		}
	}
	for (FIter Q6(Call(from_, {V(A.progression_discovery_)})); Q6.Next();)
	{
		FVal p_ = Q6.Value;
		FVal o_ = GetAt(Get(w_, A.owners_), Get(p_, A.holder_id_));
		if (Truthy(o_))
		{
			Send((T17 = Get(o_, A.known_), T18 = Get(p_, A.progression_track_id_), T19 = Get(T17, T18), Truthy(T19) ? T19 : Put(T17, T18, NewArr())), A.push_, {Get(p_, A.progression_node_id_)});
		}
	}
	for (FIter Q7(Call(from_, {V(A.loot_tally_)})); Q7.Next();)
	{
		FVal t_ = Q7.Value;
		FVal o_ = GetAt(Get(w_, A.owners_), Get(t_, A.holder_id_));
		if (Truthy(o_))
		{
			Put((T20 = o_, T21 = Get(T20, A.tally_), Truthy(T21) ? T21 : Put(T20, A.tally_, NewObj())), Get(t_, A.counter_), Obj({{A.misses_, Get(t_, A.misses_)}, {A.hits_, Get(t_, A.hits_)}}));
		}
	}
	for (FIter Q8(Call(from_, {V(A.item_container_), V(K[1274])})); Q8.Next();)
	{
		FVal c_ = Q8.Value;
		{
			Put(Get(w_, A.bags_), Get(c_, A.item_container_id_), Obj({{A.id_, Get(c_, A.item_container_id_)}, {A.def_, Get(c_, A.item_container_def_id_)}, {A.owner_, Get(c_, A.player_id_)}, {A.stacks_, NewArr()}}));
		}
	}
	for (FIter Q9(Call(from_, {V(A.item_stack_), V(K[1274])})); Q9.Next();)
	{
		FVal s_ = Q9.Value;
		FVal b_ = GetAt(Get(w_, A.bags_), Get(s_, A.item_container_id_));
		FVal d_ = (T22 = Get(Get(P->D_, A.kinds_), A.container_), IsNil(T22) ? FVal() : GetAt(T22, (T23 = b_, IsNil(T23) ? FVal() : Get(T23, A.def_))));
		FVal cols_ = (T25 = (T24 = d_, IsNil(T24) ? FVal() : Get(T24, A.columns_)), Truthy(T25) ? T25 : FVal(1.));
		if (Truthy(b_))
		{
			(T26 = Get(b_, A.stacks_), Send(T26, A.push_, {FObjB().Set(A.id_, Get(s_, A.item_stack_id_)).Set(A.item_, Get(s_, A.item_id_)).Set(A.n_, Get(s_, A.quantity_)).Spread((Truthy((T27 = d_, IsNil(T27) ? FVal() : (T28 = Get(T27, A.slot_names_), IsNil(T28) ? FVal() : FVal(LenN(T28))))) ? Obj({{A.x_, Get(s_, A.slot_)}, {A.y_, FVal(0.)}}) : Obj({{A.x_, FVal((Mod(Num(Get(s_, A.slot_)), Num(cols_))))}, {A.y_, FVal(FMath::FloorToDouble((Num(Get(s_, A.slot_)) / Num(cols_))))}}))).Spread((Truthy(Get(s_, A.turned_)) ? Obj({{A.turn_, FVal(true)}}) : NewObj())).Spread((Truthy(Get(s_, A.held_by_)) ? Obj({{A.held_, Get(s_, A.held_by_)}}) : NewObj())).End()}));
		}
	}
	for (FIter Q10(Call(from_, {V(A.dialogue_seen_)})); Q10.Next();)
	{
		FVal h_ = Q10.Value;
		{
			if (Truthy((T29 = Get(Get(P->D_, A.kinds_), A.dialogue_), IsNil(T29) ? FVal() : GetAt(T29, Get(h_, A.seen_id_)))))
			{
				Put(Get(w_, A.heard_), (Add((Add(Get(h_, A.player_id_), V(K[27]))), Get(h_, A.seen_id_))), Get(h_, A.times_));
			}
		}
	}
	for (FIter Q11(Call(from_, {V(A.rule_total_)})); Q11.Next();)
	{
		FVal t_ = Q11.Value;
		Put(Get(w_, A.totals_), (Add((Add((Add((Add(Get(t_, A.type_), V(K[1272]))), Get(t_, A.subject_))), V(K[1272]))), Get(t_, A.player_id_))), Obj({{A.times_, Get(t_, A.times_)}, {A.amount_, Get(t_, A.amount_)}}));
		if ((Is(Get(t_, A.type_), A.loot_paid_) && Truthy(Get(t_, A.subject_))))
		{
			Put(Get(w_, A.opened_), (Add((Add(Get(t_, A.player_id_), V(K[27]))), Get(t_, A.subject_))), Get(t_, A.times_));
		}
	}
	for (FIter Q12(Call(from_, {V(A.interaction_instance_)})); Q12.Next();)
	{
		FVal o_ = Q12.Value;
		{
			Put(Get(w_, A.objects_), Get(o_, A.object_id_), Obj({{A.state_, Get(o_, A.state_)}, {A.stock_, Get(o_, A.stock_)}}));
		}
	}
	for (FIter Q13(Call(from_, {V(A.quest_state_)})); Q13.Next();)
	{
		FVal q_ = Q13.Value;
		FVal x_ = JsonParse(Get(q_, A.data_));
		FVal key_ = (Add((Add(Get(q_, A.quest_id_), V(K[11]))), Get(q_, A.run_)));
		Put(Get(w_, A.quests_), key_, Obj({{A.key_, key_}, {A.quest_, Get(q_, A.quest_id_)}, {A.who_, (T30 = Get(x_, A.by_), Truthy(T30) ? T30 : Get(q_, A.holder_id_))}, {A.status_, Get(q_, A.status_)}, {A.steps_, NewObj()}, {A.claims_, (T31 = Get(x_, A.claims_), Truthy(T31) ? T31 : NewArr())}}));
		for (FIter Q14(Call(E840->V[0], {V(K[1276]), Arr({Get(q_, A.holder_id_), Get(q_, A.quest_id_)})})); Q14.Next();)
		{
			FVal p_ = Q14.Value;
			{
				(T32 = Get(GetAt(Get(w_, A.quests_), key_), A.steps_), T33 = Get(p_, A.quest_step_id_), Put(T32, T33, Obj({{A.status_, Get(p_, A.status_)}, {A.count_, Get(p_, A.count_)}, {A.got_, JsonParse(Get(p_, A.got_))}})));
			}
		}
	}
	if (!Truthy(LenN(Get(w_, A.party_))))
	{
		FVal sets_ = Values((T34 = Get(Get(P->D_, A.kinds_), A.set_), Truthy(T34) ? T34 : NewObj()));
		FVal set_ = (T36 = (T35 = Send(sets_, A.find_, {Fn(F_fn_247, E840)}), IsNil(T35) ? FVal() : Get(T35, A.id_)), Truthy(T36) ? T36 : (T37 = GetAt(sets_, FVal(0.)), IsNil(T37) ? FVal() : Get(T37, A.id_)));
		{
			double n_ = 1.;
			for (; (LenN(Get(w_, A.party_)) < 2.); void((n_++)))
			{
				FVal id_ = (Add(V(A.preview__), FVal(n_)));
				if (Truthy(GetAt(Get(w_, A.owners_), id_)))
				{
					continue;
				}
				Put(Get(w_, A.owners_), id_, Obj({{A.name_, (Add(V(K[1277]), FVal((LenN(Get(w_, A.party_)) + 1.))))}, {A.set_, set_}, {A.level_, FVal(1.)}, {A.live_, NewArr()}, {A.ranks_, NewObj()}, {A.known_, NewObj()}, {A.lent_, FVal(true)}}));
				Send(Get(w_, A.party_), A.push_, {id_});
			}
		}
	}
	Put(w_, A.who_, GetAt(Get(w_, A.party_), 0.));
	return w_;
}

/* worldNow, line 1332 */
FVal F_worldNow(const FCall& C)
{
	FVal T1, T2;
	const FVal& w_ = C[0];
	return FVal((((Num((T1 = Get(w_, A.day_), Truthy(T1) ? T1 : FVal(1.))) - 1.) * 86400.) + (Num((T2 = Get(w_, A.hour_), Truthy(T2) ? T2 : FVal(0.))) * 3600.)));
}

/* cellOf, line 1333 */
FVal F_cellOf(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	const FVal& def_ = C[0];
	const FVal& s_ = C[1];
	return (Truthy((T1 = def_, IsNil(T1) ? FVal() : (T2 = Get(T1, A.slot_names_), IsNil(T2) ? FVal() : FVal(LenN(T2))))) ? Get(s_, A.x_) : (Add(FVal((Num((T3 = Get(s_, A.y_), Truthy(T3) ? T3 : FVal(0.))) * Num((T5 = (T4 = def_, IsNil(T4) ? FVal() : Get(T4, A.columns_)), Truthy(T5) ? T5 : FVal(1.))))), (T6 = Get(s_, A.x_), Truthy(T6) ? T6 : FVal(0.)))));
}

/* line 1339 */
static FVal F_fn_248(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal t_ = ItemAt(Q1, 0);
	FVal c_ = ItemAt(Q1, 1);
	return Arr({t_, Send(c_, A.split_, {V(K[6])})});
}

/* get, line 1398 */
static FVal F_get_1(const FCall& C)
{
	const FVal& k_ = C[0];
	try
	{
		return Send(W.localStorage_, A.getItem_, {k_});
	}
	catch (const FThrow& Q1)
	{
		(void)Q1;
		{
			return Null;
		}
	}
	return FVal();
}

/* set, line 1398 */
static FVal F_set_1(const FCall& C)
{
	const FVal& k_ = C[0];
	const FVal& v_ = C[1];
	try
	{
		(IsNull(v_) ? Send(W.localStorage_, A.removeItem_, {k_}) : Send(W.localStorage_, A.setItem_, {k_, v_}));
		return FVal(true);
	}
	catch (const FThrow& Q1)
	{
		(void)Q1;
		{
			return FVal(false);
		}
	}
	return FVal();
}

/* startEngine, line 2625 */
FVal F_startEngine(const FCall& C)
{
	Put(P->D_, A.SQL_, Await(Do(N_loadEngine, {})));
	FVal own_ = Call(Get(Get(P->D_, A.SQL_), A.Database_), {});
	Send(own_, A.exec_, {V(A.BEGIN_)});
	for (FIter Q1(P->GAMEPLAY_SCHEMA_); Q1.Next();)
	{
		FVal sql_ = Q1.Value;
		{
			Send(own_, A.exec_, {sql_});
		}
	}
	Send(own_, A.exec_, {V(A.COMMIT_)});
	Put(P->D_, A.pattern_, Get(Do(F_inspect, {own_}), A.cols_));
	Put(P->D_, A.blank_, Send(own_, A.export_, {}));
	Put(P->D_, A.schema_, Call(Do(F_reader, {own_}), {V(K[1297])}));
	Send(own_, A.close_, {});
	return FVal();
}

/* line 2641 */
static FVal F_fn_249(const FCall& C)
{
	const FVal& v_ = C[0];
	return GetAt(v_, 0.);
}

/* line 2641 */
static FVal F_fn_250(const FCall& C)
{
	const FVal& v_ = C[0];
	return FVal(!Is(v_, A.ok_));
}

/* openCopy, line 2637 */
FVal F_openCopy(const FCall& C)
{
	FVal T1;
	FVal bytes_ = C[0];
	if (((LenN(bytes_) < 100.) || !Is(TextOfCodes(FArrB().Spread(Send(bytes_, A.slice_, {FVal(0.), FVal(15.)})).List()), K[1298])))
	{
		Throw(NewError(V(K[1299])));
	}
	FVal wal_ = FVal(false);
	if (((Same(GetAt(bytes_, 18.), FVal(2.))) || (Same(GetAt(bytes_, 19.), FVal(2.)))))
	{
		(bytes_ = Send(bytes_, A.slice_, {}));
		(T1 = bytes_, Put(T1, FVal(18.), Put(bytes_, FVal(19.), FVal(1.))));
		(wal_ = FVal(true));
	}
	FVal db_ = Call(Get(Get(P->D_, A.SQL_), A.Database_), {bytes_});
	try
	{
		Send(db_, A.exec_, {V(K[1300])});
		FVal bad_ = Send(Send(Get(GetAt(Send(db_, A.exec_, {V(K[1301])}), 0.), A.values_), A.map_, {Fn(F_fn_249, nullptr)}), A.filter_, {Fn(F_fn_250, nullptr)});
		if (Truthy(LenN(bad_)))
		{
			Throw(NewError((Add(V(K[1302]), GetAt(bad_, 0.)))));
		}
		Send(db_, A.exec_, {V(K[1303])});
	}
	catch (const FThrow& Q1)
	{
		FVal e_ = Q1.Value;
		{
			Send(db_, A.close_, {});
			Throw(e_);
		}
	}
	return Obj({{A.db_, db_}, {A.wal_, wal_}, {A.bytes_, bytes_}});
}

/* line 2649 */
static FVal F_fn_251(const FCall& C)
{
	const FVal& c_ = C[0];
	return Arr({Get(c_, A.name_), Obj({{A.dflt_, Do(F_plain, {Get(c_, A.dflt_value_)})}, {A.notnull_, FVal(!!Truthy(Get(c_, A.notnull_)))}, {A.type_, Get(c_, A.type_)}})});
}

/* line 2649 */
static FVal F_fn_252(const FCall& C)
{
	const FVal& c_ = C[0];
	return Get(c_, A.pk_);
}

/* line 2649 */
static FVal F_fn_253(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(Get(a_, A.pk_)) - Num(Get(b_, A.pk_))));
}

/* line 2649 */
static FVal F_fn_254(const FCall& C)
{
	const FVal& c_ = C[0];
	return Get(c_, A.name_);
}

/* line 2649 */
static FVal F_fn_255(const FCall& C)
{
	const FVal& i_ = C[0];
	return FVal(Is(Get(i_, A.origin_), A.u_));
}

/* line 2649 */
static FVal F_fn_257(const FCall& C)
{
	const FVal& c_ = C[0];
	return Get(c_, A.name_);
}

/* line 2649 */
static FVal F_fn_256(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& i_ = C[0];
	return Send(Call(P0->V[0], {Cat({V(K[1308]), Get(i_, A.name_), V(K[1306])})}), A.map_, {Fn(F_fn_257, P0)});
}

/* inspect, line 2647 */
FVal F_inspect(const FCall& C)
{
	FEnvPtr E898 = NewEnv(nullptr, 1);
	const FVal& db_ = C[0];
	E898->V[0] = Do(F_reader, {db_});
	FVal cols_ = NewObj();
	FVal pk_ = NewObj();
	FVal unique_ = NewObj();
	FVal has_ = NewSet(FVal());
	for (FIter Q1(Call(E898->V[0], {V(K[1304])})); Q1.Next();)
	{
		const FVal Q2 = Q1.Value;
		FVal name_ = Get(Q2, A.name_);
		Send(has_, A.add_, {name_});
		FVal info_ = Call(E898->V[0], {Cat({V(K[1305]), name_, V(K[1306])})});
		Put(cols_, name_, FromEntries(Send(info_, A.map_, {Fn(F_fn_251, E898)})));
		Put(pk_, name_, Send(Send(Send(info_, A.filter_, {Fn(F_fn_252, E898)}), A.sort_, {Fn(F_fn_253, E898)}), A.map_, {Fn(F_fn_254, E898)}));
		FVal own_ = Send(Send(Call(E898->V[0], {Cat({V(K[1307]), name_, V(K[1306])})}), A.filter_, {Fn(F_fn_255, E898)}), A.map_, {Fn(F_fn_256, E898)});
		if (Truthy(LenN(own_)))
		{
			Put(unique_, name_, own_);
		}
	}
	return Obj({{A.has_, has_}, {A.cols_, cols_}, {A.pk_, pk_}, {A.unique_, unique_}});
}

/* readAll, line 2653 */
FVal F_readAll(const FCall& C)
{
	const FVal& db_ = C[0];
	FVal read_ = Do(F_reader, {db_});
	FVal kinds_ = NewObj();
	Put(P->D_, A.kinds_, kinds_);
	for (FIter Q1(Keys(P->LAY_)); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			Put(kinds_, k_, Do(F_readKind, {k_, read_}));
		}
	}
	Put(kinds_, A.world_, Obj({{A.start_, Obj({{A.id_, V(A.start_)}, {A.title_, V(K[1309])}, {A.data_, Do(F_readWorld, {read_})}})}}));
	return kinds_;
}

/* peek, line 2660 */
FVal F_peek(const FCall& C)
{
	const FVal& bytes_ = C[0];
	FVal keep_ = Obj({{A.has_, Get(P->D_, A.has_)}, {A.cols_, Get(P->D_, A.cols_)}, {A.pk_, Get(P->D_, A.pk_)}, {A.unique_, Get(P->D_, A.unique_)}, {A.kinds_, Get(P->D_, A.kinds_)}});
	const FVal Q1 = Do(F_openCopy, {bytes_});
	FVal db_ = Get(Q1, A.db_);
	{
		FFinally Q2([&]()
		{
			Send(db_, A.close_, {});
			AssignAll({P->D_, keep_});
		});
		{
			AssignAll({P->D_, Do(F_inspect, {db_})});
			return Do(F_readAll, {db_});
		}
	}
	return FVal();
}

/* line 2635 */
static FVal F_fn_258(const FCall& C)
{
	const FVal& b_ = C[0];
	return Send(Send(b_, A.toString_, {FVal(16.)}), A.padStart_, {FVal(2.), V(K[30])});
}

/* digest, line 2635 */
FVal F_digest(const FCall& C)
{
	FVal T1;
	const FVal& bytes_ = C[0];
	if (Truthy((T1 = Get(W.globalThis_, A.crypto_), IsNil(T1) ? FVal() : Get(T1, A.subtle_))))
	{
		return Send(Send(FArrB().Spread(New(A.Uint8Array_, {Await(Send(Get(W.crypto_, A.subtle_), A.digest_, {V(K[1435]), bytes_}))})).End(), A.map_, {Fn(F_fn_258, nullptr)}), A.join_, {V(K[5])});
	}
	double h_ = 2166136261.;
	for (FIter Q1(bytes_); Q1.Next();)
	{
		FVal b_ = Q1.Value;
		{
			(h_ = (double(int32(uint32(I32((double(I32(h_) ^ I32(Num(b_)))))) * uint32(I32(16777619.))))));
		}
	}
	return (Add((Add(V(A.f_), Send(FVal((double(uint32(I32(h_)) >> (I32(0.) & 31)))), A.toString_, {FVal(16.)}))), FVal(LenN(bytes_))));
}

/* line 2644 */
static FVal F_fn_259(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& sql_ = C[0];
	const FVal& args_ = C[1];
	FVal st_ = Send(P0->V[0], A.prepare_, {sql_});
	FVal out_ = NewArr();
	{
		FFinally Q1([&]()
		{
			Send(st_, A.free_, {});
		});
		{
			if (Truthy(args_))
			{
				Send(st_, A.bind_, {args_});
			}
			while (Truthy(Send(st_, A.step_, {})))
			{
				Send(out_, A.push_, {Send(st_, A.getAsObject_, {})});
			}
		}
	}
	return out_;
}

/* reader, line 2644 */
FVal F_reader(const FCall& C)
{
	FEnvPtr E893 = NewEnv(nullptr, 1);
	E893->V[0] = C[0];
	return Fn(F_fn_259, E893);
}

/* plain, line 2646 */
FVal F_plain(const FCall& C)
{
	const FVal& t_ = C[0];
	return (((IsNull(t_) || IsUndef(t_)) || Truthy(Send(Rx(26), A.test_, {t_}))) ? Null : (Truthy(Send(Rx(27), A.test_, {t_})) ? Send(Send(t_, A.slice_, {FVal(1.), FVal((-1.))}), A.replace_, {Rx(28), V(K[1206])}) : (IsNaN(FVal(ToNumber(t_))) ? t_ : FVal(ToNumber(t_)))));
}

/* line 2665 */
static FVal F_fn_261(const FCall& C)
{
	const FVal& t_ = C[0];
	return (!Is(t_, A.editor_desk_) ? Send(Get(P->D_, A.has_), A.has_, {t_}) : FVal(false));
}

/* line 2665 */
static FVal F_fn_260(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Send(Do(F_tablesOf, {k_}), A.some_, {Fn(F_fn_261, P0)});
}

/* line 2669 */
static FVal F_fn_262(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Arr({k_, GetAt(P0->V[0], k_)});
}

/* openDatabase, line 2663 */
FVal F_openDatabase(const FCall& C)
{
	FVal T1;
	FEnvPtr E913 = NewEnv(nullptr, 1);
	const FVal& bytes_ = C[0];
	const FVal Q1 = C[1];
	FVal name_ = Get(Q1, A.name_);
	FVal key_ = Get(Q1, A.key_);
	FVal handle_ = Get(Q1, A.handle_);
	if (IsUndef(handle_)) handle_ = Null;
	const FVal& overlay_ = C[2];
	const FVal Q2 = Do(F_openCopy, {bytes_});
	FVal db_ = Get(Q2, A.db_);
	FVal wal_ = Get(Q2, A.wal_);
	FVal file_ = Get(Q2, A.bytes_);
	FVal old_ = Obj({{A.has_, Get(P->D_, A.has_)}, {A.cols_, Get(P->D_, A.cols_)}, {A.pk_, Get(P->D_, A.pk_)}, {A.unique_, Get(P->D_, A.unique_)}, {A.kinds_, Get(P->D_, A.kinds_)}});
	E913->V[0] = FVal();
	FVal none_;
	{
		FFinally Q3([&]()
		{
			AssignAll({P->D_, old_});
		});
		try
		{
			AssignAll({P->D_, Do(F_inspect, {db_})});
			(none_ = FVal(!Truthy(Send(Keys(P->LAY_), A.some_, {Fn(F_fn_260, E913)}))));
			(E913->V[0] = Do(F_readAll, {db_}));
		}
		catch (const FThrow& Q4)
		{
			FVal e_ = Q4.Value;
			{
				Send(db_, A.close_, {});
				Throw(e_);
			}
		}
	}
	if (Truthy(none_))
	{
		Send(db_, A.close_, {});
		Throw(NewError(Cat({name_, V(K[1436])})));
	}
	FVal hash_ = Await(Do(F_digest, {bytes_}));
	(T1 = Get(P->D_, A.live_), IsNil(T1) ? FVal() : Send(T1, A.close_, {}));
	Call(W.clearTimeout_, {P->saveTimer_});
	(P->rowsKept_ = NewWeakMap(FVal()));
	AssignAll({P->D_, Do(F_inspect, {db_}), Obj({{A.live_, db_}, {A.file_, file_}, {A.era_, (Add(Get(P->D_, A.era_), FVal(1.)))}, {A.kinds_, E913->V[0]}, {A.name_, name_}, {A.key_, key_}, {A.handle_, handle_}, {A.bytes_, FVal(LenN(bytes_))}, {A.hash_, hash_}, {A.savedAt_, Null}, {A.note_, (Truthy(wal_) ? V(K[1437]) : V(K[5]))}, {A.applied_, FromEntries(Send(Keys(P->LAY_), A.map_, {Fn(F_fn_262, E913)}))}, {A.refused_, NewMap(FVal())}, {A.added_, NewArr()}, {A.world_, Null}, {A.worldSeen_, Null}, {A.ledgerSeen_, Null}, {A.wrote_, NewMap(FVal())}, {A.worldError_, Null}})});
	Put(P->D_, A.startEvents_, (Truthy(Send(Get(P->D_, A.has_), A.has_, {V(A.rule_event_)})) ? Get(GetAt(Call(Do(F_reader, {db_}), {V(K[1438])}), 0.), A.n_) : FVal(0.)));
	if (Truthy(overlay_))
	{
		return Do(F_installProfile, {E913->V[0], overlay_});
	}
	AssignAll({P->S_, Obj({{A.base_, E913->V[0]}, {A.db_, E913->V[0]}, {A.undo_, NewArr()}, {A.redo_, NewArr()}, {A.conflict_, Null}, {A.saved_, V(A.saved_)}, {A.worldBack_, NewArr()}, {A.ledger_, NewArr()}, {A.sheet_, Null}})});
	Put(Get(P->S_, A.ui_), A.rec_, NewObj());
	Put(Get(P->S_, A.ui_), A.st_, NewObj());
	Put(Get(P->S_, A.ui_), A.browse_, Null);
	Do(F_invalidate, {});
	Do(F_restoreDraft, {});
	Put(P->S_, A.world_, Do(F_clone, {Get(Do(F_rec, {V(A.world_), V(A.start_)}), A.data_)}));
	Send(P->store_, A.set_, {Get(P->STORE_, A.last_), key_});
	return FVal();
}

/* openFile, line 2679 */
FVal F_openFile(const FCall& C)
{
	FVal T1;
	const FVal& file_ = C[0];
	FVal handle_ = C[1];
	if (IsUndef(handle_)) handle_ = Null;
	FVal key_ = C[2];
	if (Truthy(Get(W.window_, A.esgProfile_)))
	{
		return FVal();
	}
	try
	{
		if (!Truthy(key_))
		{
			(key_ = (Add(V(A.f_), Send(FVal(DateNow()), A.toString_, {FVal(36.)}))));
			for (FIter Q1(Await(Do(N_recents, {}))); Q1.Next();)
			{
				FVal r_ = Q1.Value;
				{
					if (((Truthy(handle_) && Truthy(Get(r_, A.handle_))) && Truthy(Await((T1 = Get(r_, A.handle_), !CanSend(T1, A.isSameEntry_) ? FVal() : Send(T1, A.isSameEntry_, {handle_}))))))
					{
						(key_ = Get(r_, A.key_));
					}
					else
					{
						if (((!Truthy(handle_) && !Truthy(Get(r_, A.handle_))) && (Same(Get(r_, A.name_), Get(file_, A.name_)))))
						{
							(key_ = Get(r_, A.key_));
						}
					}
				}
			}
		}
		FVal bytes_ = New(A.Uint8Array_, {Await(Send(file_, A.arrayBuffer_, {}))});
		if (Truthy(Get(P->S_, A.db_)))
		{
			Do(F_saveNow, {});
		}
		Await(Do(F_openDatabase, {bytes_, Obj({{A.name_, Get(file_, A.name_)}, {A.key_, key_}, {A.handle_, handle_}})}));
		Await(Do(N_remember, {FObjB().Set(A.key_, key_).Set(A.name_, Get(file_, A.name_)).Set(A.handle_, handle_).Spread((Truthy(handle_) ? NewObj() : Obj({{A.bytes_, bytes_}}))).End()}));
		Do(F_go, {V(A.home_)});
		Do(F_touch, {});
		Do(F_toast, {Cat({Get(file_, A.name_), V(K[1439]), Do(F_plural, {Do(F_countRecords, {}), V(A.record_)}), V(K[1440]), Do(F_plural, {Get(Get(P->D_, A.has_), A.size_), V(A.table_)}), V(K[10])})});
		return FVal(true);
	}
	catch (const FThrow& Q2)
	{
		FVal e_ = Q2.Value;
		{
			Do(F_toast, {Get(e_, A.message_), V(A.bad_)});
			return FVal(false);
		}
	}
	return FVal();
}

/* pickDatabase, line 2688 */
FVal F_pickDatabase(const FCall& C)
{
	if (Truthy(Get(W.window_, A.esgProfile_)))
	{
		return FVal();
	}
	if (Truthy(Get(W.window_, A.showOpenFilePicker_)))
	{
		try
		{
			const FVal Q1 = Await(Call(W.showOpenFilePicker_, {Obj({{A.id_, V(A.esg_)}, {A.types_, Arr({Obj({{A.description_, V(K[1441])}, {A.accept_, Obj({{K[1442], Arr({V(K[1443]), V(K[1444]), V(K[1445])})}})}})})}})}));
			const FVal Q2 = AsList(Q1);
			FVal h_ = ItemAt(Q2, 0);
			return Do(F_openFile, {Await(Send(h_, A.getFile_, {})), h_});
		}
		catch (const FThrow& Q3)
		{
			FVal e_ = Q3.Value;
			{
				if (Is(Get(e_, A.name_), A.AbortError_))
				{
					return FVal();
				}
			}
		}
	}
	FVal i_ = Send(W.document_, A.getElementById_, {V(A.databaseFile_)});
	Put(i_, A.value_, V(K[5]));
	Put(i_, A._then_, Null);
	Send(i_, A.click_, {});
	return FVal();
}

/* openRecent, line 2693 */
FVal F_openRecent(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	try
	{
		if (Truthy(Get(r_, A.handle_)))
		{
			if ((!Is(Await((T1 = Get(r_, A.handle_), !CanSend(T1, A.queryPermission_) ? FVal() : Send(T1, A.queryPermission_, {Obj({{A.mode_, V(A.readwrite_)}})}))), A.granted_) && Is(Await((T2 = Get(r_, A.handle_), !CanSend(T2, A.requestPermission_) ? FVal() : Send(T2, A.requestPermission_, {Obj({{A.mode_, V(A.readwrite_)}})}))), A.denied_)))
			{
				Throw(NewError(V(K[1446])));
			}
			return Do(F_openFile, {Await(Send(Get(r_, A.handle_), A.getFile_, {})), Get(r_, A.handle_), Get(r_, A.key_)});
		}
		return Do(F_openFile, {New(A.File_, {Arr({Get(r_, A.bytes_)}), Get(r_, A.name_)}), Null, Get(r_, A.key_)});
	}
	catch (const FThrow& Q1)
	{
		FVal e_ = Q1.Value;
		{
			Do(F_toast, {(Is(Get(e_, A.name_), A.NotFoundError_) ? Cat({Get(r_, A.name_), V(K[1447])}) : Get(e_, A.message_)), V(A.bad_)});
		}
	}
	return FVal();
}

/* newDatabase, line 2697 */
FVal F_newDatabase(const FCall& C)
{
	FVal initial_ = C[0];
	if (IsUndef(initial_)) initial_ = FVal(false);
	if (Truthy(Get(W.window_, A.esgProfile_)))
	{
		return FVal();
	}
	if (!Truthy(initial_))
	{
		Do(F_saveNow, {});
	}
	FVal name_ = V(K[1448]);
	FVal key_ = (Truthy(initial_) ? V(A.untitled_) : (Add(V(A.f_), Send(FVal(DateNow()), A.toString_, {FVal(36.)}))));
	Await(Do(F_openDatabase, {Get(P->D_, A.blank_), Obj({{A.name_, name_}, {A.key_, key_}})}));
	Await(Do(N_remember, {Obj({{A.key_, key_}, {A.name_, name_}, {A.bytes_, Get(P->D_, A.blank_)}})}));
	if (!Truthy(initial_))
	{
		Do(F_go, {V(A.home_)});
		Do(F_touch, {});
		Do(F_toast, {V(K[1449])});
	}
	return FVal();
}

/* grow, line 2709 */
FVal F_grow(const FCall& C)
{
	FVal T1;
	const FVal& list_ = C[0];
	const FVal& label_ = C[1];
	try
	{
		Send(Get(P->D_, A.live_), A.exec_, {V(A.BEGIN_)});
		for (FIter Q1(list_); Q1.Next();)
		{
			FVal s_ = Q1.Value;
			{
				Send(Get(P->D_, A.live_), A.exec_, {s_});
			}
		}
		Send(Get(P->D_, A.live_), A.exec_, {V(A.COMMIT_)});
	}
	catch (const FThrow& Q2)
	{
		FVal e_ = Q2.Value;
		{
			try
			{
				Send(Get(P->D_, A.live_), A.exec_, {V(A.ROLLBACK_)});
			}
			catch (const FThrow& Q3)
			{
				(void)Q3;
				{
				}
			}
			Do(F_toast, {Get(e_, A.message_), V(A.bad_)});
			return FVal(false);
		}
	}
	if (Truthy(label_))
	{
		(T1 = Get(P->S_, A.undo_), Send(T1, A.push_, {Obj({{A.db_, Get(P->S_, A.db_)}, {A.added_, Get(P->D_, A.added_)}, {A.era_, Get(P->D_, A.era_)}, {A.label_, label_}, {A.at_, FVal(DateNow())}, {A.where_, Obj({{A.module_, Get(Get(P->S_, A.ui_), A.module_)}, {A.rec_, GetAt(Get(Get(P->S_, A.ui_), A.rec_), Get(Get(P->S_, A.ui_), A.module_))}})}})}));
		Put(Get(P->S_, A.redo_), A.length_, FVal(0.));
	}
	Put(P->D_, A.added_, FArrB().Spread(Get(P->D_, A.added_)).Spread(list_).End());
	Do(F_refit, {});
	if (Truthy(label_))
	{
		Do(F_autosave, {});
		Do(F_touch, {});
	}
	return FVal(true);
}

/* refit, line 2715 */
FVal F_refit(const FCall& C)
{
	AssignAll({P->D_, Do(F_inspect, {Get(P->D_, A.live_)})});
	(P->rowsKept_ = NewWeakMap(FVal()));
	Put(P->D_, A.worldSeen_, Null);
	for (FIter Q1(Keys(P->LAY_)); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			Put(Get(P->D_, A.applied_), k_, FObjB().Spread(GetAt(Get(P->D_, A.applied_), k_)).End());
		}
	}
	Do(F_invalidate, {});
	return FVal();
}

/* line 2719 */
static FVal F_fn_263(const FCall& C)
{
	const FVal& k_ = C[0];
	return Arr({k_, GetAt(Get(P->S_, A.base_), k_)});
}

/* rebuild, line 2717 */
FVal F_rebuild(const FCall& C)
{
	const FVal& added_ = C[0];
	Send(Get(P->D_, A.live_), A.close_, {});
	Put(P->D_, A.live_, Get(Do(F_openCopy, {Get(P->D_, A.file_)}), A.db_));
	for (FIter Q1(added_); Q1.Next();)
	{
		FVal s_ = Q1.Value;
		{
			Send(Get(P->D_, A.live_), A.exec_, {s_});
		}
	}
	AssignAll({P->D_, Obj({{A.added_, added_}, {A.refused_, NewMap(FVal())}, {A.applied_, FromEntries(Send(Keys(P->LAY_), A.map_, {Fn(F_fn_263, nullptr)}))}, {A.world_, Null}, {A.ledgerSeen_, Null}})});
	for (FIter Q2(Get(P->S_, A.ledger_)); Q2.Next();)
	{
		FVal e_ = Q2.Value;
		{
			(Del(e_, A.row_));
		}
	}
	Do(F_refit, {});
	return FVal();
}

/* regrow, line 2722 */
FVal F_regrow(const FCall& C)
{
	const FVal& list_ = C[0];
	FVal took_ = NewArr();
	for (FIter Q1(list_); Q1.Next();)
	{
		FVal s_ = Q1.Value;
		{
			try
			{
				Send(Get(P->D_, A.live_), A.exec_, {s_});
				Send(took_, A.push_, {s_});
			}
			catch (const FThrow& Q2)
			{
				(void)Q2;
				{
				}
			}
		}
	}
	if (Truthy(LenN(took_)))
	{
		Put(P->D_, A.added_, took_);
		Do(F_refit, {});
	}
	return FVal();
}

/* line 2723 */
static FVal F_fn_264(const FCall& C)
{
	const FVal& t_ = C[0];
	return FVal(!Truthy(Send(Get(P->D_, A.has_), A.has_, {t_})));
}

/* addTables, line 2723 */
FVal F_addTables(const FCall& C)
{
	const FVal& m_ = C[0];
	FVal want_ = Send(Do(F_tablesOfModule, {m_}), A.filter_, {Fn(F_fn_264, nullptr)});
	if (Truthy(Do(F_grow, {Do(F_ddlOf, {want_}), (Add(V(K[1450]), Get(GetAt(P->MOD_, m_), A.title_)))})))
	{
		Do(F_toast, {Cat({Do(F_plural, {FVal(LenN(want_)), V(A.table_)}), V(K[1451])})});
	}
	return FVal();
}

/* line 2728 */
static FVal F_fn_265(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((!Truthy(P0->V[0]) || (Same(Get(x_, A.t_), P0->V[0]))));
}

/* line 2728 */
static FVal F_fn_267(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& c_ = C[0];
	return FVal((!Truthy(P1->V[1]) || (Same(c_, P1->V[1]))));
}

/* line 2728 */
static FVal F_fn_268(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& c_ = C[0];
	FVal def_ = GetAt((T1 = Call(W.RegExp_, {Cat({V(K[1452]), c_, V(K[1453])}), V(A.m_)}), Send(T1, A.exec_, {GetAt(Do(F_ddlOf, {Arr({P0->V[0]})}), 0.)})), 1.);
	FVal info_ = GetAt(GetAt(Get(P->D_, A.pattern_), P0->V[0]), c_);
	return Cat({V(K[1454]), P0->V[0], V(K[1455]), c_, V(K[6]), (Truthy(Send(Rx(29), A.test_, {def_})) ? V(A.TEXT_) : ((Truthy(Get(info_, A.notnull_)) && IsNull(Get(info_, A.dflt_))) ? (Add(def_, (Is(Get(info_, A.type_), A.TEXT_) ? V(K[1456]) : V(K[1457])))) : def_))});
}

/* line 2728 */
static FVal F_fn_266(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E998 = NewEnv(P0, 1);
	const FVal Q1 = C[0];
	E998->V[0] = Get(Q1, A.t_);
	FVal cols_ = Get(Q1, A.cols_);
	return Send(Send(cols_, A.filter_, {Fn(F_fn_267, E998)}), A.map_, {Fn(F_fn_268, E998)});
}

/* addColumns, line 2727 */
FVal F_addColumns(const FCall& C)
{
	FEnvPtr E996 = NewEnv(nullptr, 2);
	E996->V[0] = C[0];
	E996->V[1] = C[1];
	FVal list_ = Send(Send(Do(F_missingColumns, {}), A.filter_, {Fn(F_fn_265, E996)}), A.flatMap_, {Fn(F_fn_266, E996)});
	if (Truthy(Do(F_grow, {list_, (Add(V(K[1458]), Do(F_plural, {FVal(LenN(list_)), V(A.column_)})))})))
	{
		Do(F_toast, {Cat({Do(F_plural, {FVal(LenN(list_)), V(A.column_)}), V(K[1451])})});
	}
	return FVal();
}

/* line 2708 */
static FVal F_fn_269(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Send(P0->V[0], A.includes_, {Get(x_, A.tbl_name_)});
}

/* line 2708 */
static FVal F_fn_270(const FCall& C)
{
	const FVal& x_ = C[0];
	return Get(x_, A.sql_);
}

/* ddlOf, line 2708 */
FVal F_ddlOf(const FCall& C)
{
	FEnvPtr E964 = NewEnv(nullptr, 1);
	E964->V[0] = C[0];
	return Send(Send(Get(P->D_, A.schema_), A.filter_, {Fn(F_fn_269, E964)}), A.map_, {Fn(F_fn_270, E964)});
}

/* line 2725 */
static FVal F_fn_271(const FCall& C)
{
	FVal T1;
	const FVal& t_ = C[0];
	return (T1 = Send(Get(P->D_, A.has_), A.has_, {t_}), Truthy(T1) ? GetAt(Get(P->D_, A.pattern_), t_) : T1);
}

/* line 2725 */
static FVal F_fn_273(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return FVal(!Truthy(GetAt(GetAt(Get(P->D_, A.cols_), P0->V[0]), c_)));
}

/* line 2725 */
static FVal F_fn_272(const FCall& C)
{
	FEnvPtr E993 = NewEnv(nullptr, 1);
	E993->V[0] = C[0];
	return Obj({{A.t_, E993->V[0]}, {A.cols_, Send(Keys(GetAt(Get(P->D_, A.pattern_), E993->V[0])), A.filter_, {Fn(F_fn_273, E993)})}});
}

/* line 2725 */
static FVal F_fn_274(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal(LenN(Get(x_, A.cols_)));
}

/* missingColumns, line 2725 */
FVal F_missingColumns(const FCall& C)
{
	return Send(Send(Send(Keys(P->COLS_), A.filter_, {Fn(F_fn_271, nullptr)}), A.map_, {Fn(F_fn_272, nullptr)}), A.filter_, {Fn(F_fn_274, nullptr)});
}

/* act, line 2732 */
static FVal F_act_6(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_grow, {Do(F_ddlOf, {Arr({GetAt(P0->V[0], 2.)})}), (Add(V(K[1460]), GetAt(P0->V[0], 2.)))});
}

/* act, line 2732 */
static FVal F_act_7(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_addColumns, {GetAt(P0->V[0], 2.)});
}

/* cure, line 2732 */
FVal F_cure(const FCall& C)
{
	FEnvPtr E1001 = NewEnv(nullptr, 1);
	const FVal& msg_ = C[0];
	E1001->V[0] = Send(Rx(30), A.exec_, {msg_});
	return (!Truthy(E1001->V[0]) ? Null : (Is(GetAt(E1001->V[0], 1.), A.table_) ? Obj({{A.label_, V(K[1459])}, {A.act_, Fn(F_act_6, E1001)}}) : Obj({{A.label_, V(K[1461])}, {A.act_, Fn(F_act_7, E1001)}})));
}

/* line 2733 */
static FVal F_fn_275(const FCall& C)
{
	const FVal& k_ = C[0];
	return FVal(!Truthy(Send(P->HIDDEN_, A.includes_, {k_})));
}

/* line 2733 */
static FVal F_fn_276(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	const FVal& k_ = C[1];
	return (Add(n_, FVal(LenN(Keys((T1 = GetAt(P0->V[0], k_), Truthy(T1) ? T1 : NewObj()))))));
}

/* countRecords, line 2733 */
FVal F_countRecords(const FCall& C)
{
	FEnvPtr E1004 = NewEnv(nullptr, 1);
	E1004->V[0] = C[0];
	if (IsUndef(E1004->V[0])) E1004->V[0] = Get(P->S_, A.db_);
	return Send(Send(Keys(P->LAY_), A.filter_, {Fn(F_fn_275, E1004)}), A.reduce_, {Fn(F_fn_276, E1004), FVal(0.)});
}

/* line 2739 */
static FVal F_fn_277(const FCall& C)
{
	const FVal& x_ = C[0];
	return Arr({Do(F_rowKey, {x_}), x_});
}

/* line 2739 */
static FVal F_fn_278(const FCall& C)
{
	const FVal& x_ = C[0];
	return Arr({Do(F_rowKey, {x_}), x_});
}

/* line 2740 */
static FVal F_fn_279(const FCall& C)
{
	const FVal& k_ = C[0];
	return Cat({k_, V(K[1462])});
}

/* line 2740 */
static FVal F_fn_280(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return GetAt(Get(P0->V[0], A.row_), k_);
}

/* where, line 2740 */
static FVal F_where_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E1012 = NewEnv(P0, 1);
	E1012->V[0] = C[0];
	FVal ks_ = (Truthy((T1 = GetAt(Get(P->D_, A.pk_), Get(E1012->V[0], A.table_)), IsNil(T1) ? FVal() : FVal(LenN(T1)))) ? GetAt(Get(P->D_, A.pk_), Get(E1012->V[0], A.table_)) : Keys(Get(E1012->V[0], A.row_)));
	return Obj({{A.text_, Send(Send(ks_, A.map_, {Fn(F_fn_279, E1012)}), A.join_, {V(K[1226])})}, {A.args_, Send(ks_, A.map_, {Fn(F_fn_280, E1012)})}});
}

/* drop, line 2741 */
static FVal F_drop_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	FVal w_ = Call(P0->V[3], {x_});
	return Obj({{A.op_, V(A.delete_)}, {A.table_, Get(x_, A.table_)}, {A.key_, Get(w_, A.args_)}, {A.sql_, Cat({V(K[1463]), Get(x_, A.table_), V(K[1224]), Get(w_, A.text_)})}, {A.args_, Get(w_, A.args_)}});
}

/* line 2742 */
static FVal F_fn_281(const FCall& C)
{
	return V(K[1467]);
}

/* line 2742 */
static FVal F_fn_282(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return GetAt(Get(P0->V[0], A.row_), c_);
}

/* insert, line 2742 */
static FVal F_insert_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E1016 = NewEnv(P0, 1);
	E1016->V[0] = C[0];
	const FVal& cols_ = C[1];
	return Obj({{A.op_, V(A.insert_)}, {A.table_, Get(E1016->V[0], A.table_)}, {A.key_, Get(Call(P0->V[3], {E1016->V[0]}), A.args_)}, {A.cols_, cols_}, {A.sql_, Cat({V(K[1464]), Get(E1016->V[0], A.table_), V(K[191]), Send(cols_, A.join_, {V(K[1465])}), V(K[1466]), Send(Send(cols_, A.map_, {Fn(F_fn_281, E1016)}), A.join_, {V(K[1465])}), V(K[192])})}, {A.args_, Send(cols_, A.map_, {Fn(F_fn_282, E1016)})}});
}

/* line 2743 */
static FVal F_fn_283(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return GetAt(Get(P0->V[0], A.row_), c_);
}

/* line 2743 */
static FVal F_fn_284(const FCall& C)
{
	const FVal& c_ = C[0];
	return (Add(c_, V(K[1462])));
}

/* line 2743 */
static FVal F_fn_285(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return GetAt(Get(P0->V[1], A.row_), c_);
}

/* update, line 2743 */
static FVal F_update_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E1019 = NewEnv(P0, 2);
	E1019->V[0] = C[0];
	E1019->V[1] = C[1];
	const FVal& cols_ = C[2];
	FVal w_ = Call(P0->V[3], {E1019->V[1]});
	return Obj({{A.op_, V(A.update_)}, {A.table_, Get(E1019->V[1], A.table_)}, {A.key_, Get(w_, A.args_)}, {A.cols_, cols_}, {A.from_, Send(cols_, A.map_, {Fn(F_fn_283, E1019)})}, {A.sql_, Cat({V(K[1468]), Get(E1019->V[1], A.table_), V(K[1469]), Send(Send(cols_, A.map_, {Fn(F_fn_284, E1019)}), A.join_, {V(K[1465])}), V(K[1224]), Get(w_, A.text_)})}, {A.args_, FArrB().Spread(Send(cols_, A.map_, {Fn(F_fn_285, E1019)})).Spread(Get(w_, A.args_)).End()}});
}

/* line 2747 */
static FVal F_fn_286(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	const FVal& c_ = C[0];
	FVal v_ = GetAt(Get(P1->V[0], A.row_), c_);
	FVal d_ = (T4 = (T3 = (T1 = GetAt(P0->V[1], c_), Truthy(T1) ? T1 : (T2 = GetAt(Get(P->D_, A.pattern_), Get(P1->V[0], A.table_)), IsNil(T2) ? FVal() : GetAt(T2, c_))), IsNil(T3) ? FVal() : Get(T3, A.dflt_)), IsNil(T4) ? Null : T4);
	return (!IsNull(v_) ? (T6 = ((!Same(v_, d_)) ? FVal(true) : (T5 = GetAt(Get(P->D_, A.pk_), Get(P1->V[0], A.table_)), IsNil(T5) ? FVal() : Send(T5, A.includes_, {c_}))), Truthy(T6) ? T6 : (T8 = (T7 = GetAt(P0->V[1], c_), IsNil(T7) ? FVal() : Get(T7, A.notnull_)), Truthy(T8) ? FVal(IsNull(d_)) : T8)) : FVal(false));
}

/* line 2748 */
static FVal F_fn_287(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& c_ = C[0];
	return FVal(((!Same(GetAt(Get(P1->V[0], A.row_), c_), GetAt(Get(P0->V[0], A.row_), c_))) && !Truthy((T1 = GetAt(P->ONCE_, Get(P1->V[0], A.table_)), IsNil(T1) ? FVal() : Send(T1, A.includes_, {c_})))));
}

/* line 2752 */
static FVal F_fn_288(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return GetAt(Get(P0->V[0], A.row_), c_);
}

/* at, line 2752 */
static FVal F_at_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E1032 = NewEnv(P0, 1);
	E1032->V[0] = C[0];
	return JsonText(Send(P1->V[0], A.map_, {Fn(F_fn_288, E1032)}));
}

/* line 2752 */
static FVal F_fn_290(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return Send(Get(P0->V[0], A.cols_), A.includes_, {c_});
}

/* line 2752 */
static FVal F_fn_289(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E1034 = NewEnv(P0, 1);
	E1034->V[0] = C[0];
	return (((Same(Get(Get(E1034->V[0], A.x_), A.table_), P2->V[0])) && !Truthy(Get(E1034->V[0], A.lifted_))) ? Send(P1->V[0], A.some_, {Fn(F_fn_290, E1034)}) : FVal(false));
}

/* line 2752 */
static FVal F_fn_291(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return Call(P0->V[0], {Get(m_, A.x_)});
}

/* line 2753 */
static FVal F_fn_292(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return Send(P0->V[1], A.has_, {Call(P0->V[0], {Get(m_, A.o_)})});
}

/* line 2754 */
static FVal F_fn_294(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return FVal(IsType(GetAt(Get(Get(P0->V[0], A.o_), A.row_), c_), A.number_));
}

/* line 2756 */
static FVal F_fn_295(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return FVal(!IsNull(GetAt(Get(Get(P0->V[0], A.x_), A.row_), c_)));
}

/* line 2753 */
static FVal F_fn_293(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FEnvPtr E1038 = NewEnv(P0, 1);
	E1038->V[0] = C[0];
	const FVal& i_ = C[1];
	FVal c_ = Send(P1->V[0], A.find_, {Fn(F_fn_294, E1038)});
	if (Truthy(c_))
	{
		Send(P3->V[1], A.push_, {FObjB().Spread(Call(P3->V[6], {Get(E1038->V[0], A.o_), Obj({{A.table_, P2->V[0]}, {A.row_, FObjB().Spread(Get(Get(E1038->V[0], A.o_), A.row_)).SetAt(c_, FVal(((-1000.) - Num(i_)))).End()}}), Arr({c_})})).Set(A.aside_, FVal(true)).End()});
		if (!Truthy(Send(Get(E1038->V[0], A.cols_), A.includes_, {c_})))
		{
			Send(Get(E1038->V[0], A.cols_), A.push_, {c_});
		}
	}
	else
	{
		Put(E1038->V[0], A.lifted_, FVal(true));
		Send(P3->V[0], A.push_, {Call(P3->V[4], {Get(E1038->V[0], A.o_)})});
		Send(P3->V[2], A.push_, {Call(P3->V[5], {Get(E1038->V[0], A.x_), Send(Keys(Get(Get(E1038->V[0], A.x_), A.row_)), A.filter_, {Fn(F_fn_295, E1038)})})});
	}
	return FVal();
}

/* line 2759 */
static FVal F_fn_296(const FCall& C)
{
	const FVal& m_ = C[0];
	return FVal(!Truthy(Get(m_, A.lifted_)));
}

/* line 2759 */
static FVal F_fn_297(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return Call(P0->V[6], {Get(m_, A.o_), Get(m_, A.x_), Get(m_, A.cols_)});
}

/* diffRows, line 2738 */
FVal F_diffRows(const FCall& C)
{
	FVal T1;
	FEnvPtr E1009 = NewEnv(nullptr, 7);
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	FVal A_ = NewMap(Send(a_, A.map_, {Fn(F_fn_277, E1009)}));
	FVal B_ = NewMap(Send(b_, A.map_, {Fn(F_fn_278, E1009)}));
	E1009->V[0] = NewArr();
	E1009->V[1] = NewArr();
	FVal moved_ = NewArr();
	E1009->V[2] = NewArr();
	E1009->V[3] = Fn(F_where_1, E1009);
	E1009->V[4] = Fn(F_drop_3, E1009);
	E1009->V[5] = Fn(F_insert_1, E1009);
	E1009->V[6] = Fn(F_update_1, E1009);
	for (FIter Q1(A_); Q1.Next();)
	{
		const FVal Q2 = AsList(Q1.Value);
		FVal k_ = ItemAt(Q2, 0);
		FVal x_ = ItemAt(Q2, 1);
		{
			if (!Truthy(Send(B_, A.has_, {k_})))
			{
				Send(E1009->V[0], A.unshift_, {Call(E1009->V[4], {x_})});
			}
		}
	}
	for (FIter Q3(B_); Q3.Next();)
	{
		FEnvPtr E1024 = NewEnv(E1009, 1);
		const FVal Q4 = AsList(Q3.Value);
		FVal k_ = ItemAt(Q4, 0);
		E1024->V[0] = ItemAt(Q4, 1);
		{
			FEnvPtr E1025 = NewEnv(E1024, 2);
			E1025->V[0] = Send(A_, A.get_, {k_});
			E1025->V[1] = (T1 = GetAt(Get(P->D_, A.cols_), Get(E1024->V[0], A.table_)), Truthy(T1) ? T1 : NewObj());
			if (!Truthy(E1025->V[0]))
			{
				Send(E1009->V[2], A.push_, {Call(E1009->V[5], {E1024->V[0], Send(Keys(Get(E1024->V[0], A.row_)), A.filter_, {Fn(F_fn_286, E1025)})})});
				continue;
			}
			FVal cols_ = Send(Keys(Get(E1024->V[0], A.row_)), A.filter_, {Fn(F_fn_287, E1025)});
			if (Truthy(LenN(cols_)))
			{
				Send(moved_, A.push_, {Obj({{A.o_, E1025->V[0]}, {A.x_, E1024->V[0]}, {A.cols_, cols_}})});
			}
		}
	}
	for (FKeyIter Q5(Get(P->D_, A.unique_)); Q5.Next();)
	{
		FEnvPtr E1029 = NewEnv(E1009, 1);
		E1029->V[0] = Q5.Value;
		{
			for (FIter Q6(GetAt(Get(P->D_, A.unique_), E1029->V[0])); Q6.Next();)
			{
				FEnvPtr E1030 = NewEnv(E1029, 1);
				E1030->V[0] = Q6.Value;
				{
					FEnvPtr E1031 = NewEnv(E1030, 2);
					E1031->V[0] = Fn(F_at_2, E1031);
					FVal mine_ = Send(moved_, A.filter_, {Fn(F_fn_289, E1031)});
					E1031->V[1] = NewSet(Send(mine_, A.map_, {Fn(F_fn_291, E1031)}));
					if ((LenN(mine_) < 2.))
					{
						continue;
					}
					Send(Send(mine_, A.filter_, {Fn(F_fn_292, E1031)}), A.forEach_, {Fn(F_fn_293, E1031)});
				}
			}
		}
	}
	return FArrB().Spread(E1009->V[0]).Spread(E1009->V[1]).Spread(Send(Send(moved_, A.filter_, {Fn(F_fn_296, E1009)}), A.map_, {Fn(F_fn_297, E1009)})).Spread(E1009->V[2]).End();
}

/* attempt, line 2767 */
FVal F_attempt(const FCall& C)
{
	const FVal& list_ = C[0];
	Send(Get(P->D_, A.live_), A.exec_, {V(K[1470])});
	try
	{
		Do(F_execute, {list_});
		Send(Get(P->D_, A.live_), A.exec_, {V(A.COMMIT_)});
		return Null;
	}
	catch (const FThrow& Q1)
	{
		FVal e_ = Q1.Value;
		{
			try
			{
				Send(Get(P->D_, A.live_), A.exec_, {V(A.ROLLBACK_)});
			}
			catch (const FThrow& Q2)
			{
				(void)Q2;
				{
				}
			}
			return Get(e_, A.message_);
		}
	}
	return FVal();
}

/* refusal, line 2772 */
FVal F_refusal(const FCall& C)
{
	const FVal& msg_ = C[0];
	FVal m_ = Send(Rx(31), A.exec_, {msg_});
	if (Truthy(m_))
	{
		return Cat({V(K[1471]), GetAt(m_, 1.), V(K[1472]), Do(F_words, {GetAt(m_, 2.)}), V(K[10])});
	}
	(m_ = Send(Rx(32), A.exec_, {msg_}));
	if (Truthy(m_))
	{
		return Cat({GetAt(m_, 1.), V(K[1473]), Do(F_words, {GetAt(m_, 2.)}), V(K[10])});
	}
	if (Truthy(Send(Rx(33), A.test_, {msg_})))
	{
		return V(K[1474]);
	}
	(m_ = Send(Rx(34), A.exec_, {msg_}));
	if (Truthy(m_))
	{
		return (Truthy(Send(Rx(35), A.test_, {GetAt(m_, 1.)})) ? V(K[1475]) : Cat({V(K[1476]), ((LenN(GetAt(m_, 1.)) > 90.) ? (Add(Send(GetAt(m_, 1.), A.slice_, {FVal(0.), FVal(88.)}), V(K[1477]))) : GetAt(m_, 1.)), V(K[10])}));
	}
	(m_ = Send(Rx(36), A.exec_, {msg_}));
	if (Truthy(m_))
	{
		return Cat({GetAt(m_, 3.), V(K[1478]), (Is(GetAt(m_, 2.), A.INTEGER_) ? V(K[1479]) : (Is(GetAt(m_, 2.), A.REAL_) ? V(A.numbers_) : V(A.text_))), V(K[10])});
	}
	return msg_;
}

/* line 2785 */
static FVal F_fn_300(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& r_ = C[0];
	return FVal((Same(Get(r_, A.table_), P0->V[0])));
}

/* line 2785 */
static FVal F_fn_299(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& x_ = C[0];
	return (T1 = Get(x_, A.to_), Truthy(T1) ? Send(Do(F_rowsFast, {Get(x_, A.kind_), Get(x_, A.to_)}), A.some_, {Fn(F_fn_300, P0)}) : T1);
}

/* line 2785 */
static FVal F_fn_298(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E1068 = NewEnv(P0, 1);
	E1068->V[0] = C[0];
	return (!Truthy(Send(Get(P->D_, A.has_), A.has_, {E1068->V[0]})) ? Send(P0->V[0], A.some_, {Fn(F_fn_299, E1068)}) : FVal(false));
}

/* SQL, line 2786 */
static FVal F_SQL_1(const FCall& C)
{
	const FVal& t_ = C[0];
	return Do(F_diffRows, {(Truthy(Get(t_, A.from_)) ? Do(F_rowsFast, {Get(t_, A.kind_), Get(t_, A.from_)}) : NewArr()), (Truthy(Get(t_, A.to_)) ? Do(F_rowsFast, {Get(t_, A.kind_), Get(t_, A.to_)}) : NewArr())});
}

/* took, line 2786 */
static FVal F_took_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& t_ = C[0];
	FVal k_ = (T1 = P0->V[1], T2 = Get(t_, A.kind_), T3 = Get(T1, T2), Truthy(T3) ? T3 : Put(T1, T2, FObjB().Spread(GetAt(Get(P->D_, A.applied_), Get(t_, A.kind_))).End()));
	if (Truthy(Get(t_, A.to_)))
	{
		Put(k_, Get(t_, A.id_), Get(t_, A.to_));
	}
	else
	{
		(Del(k_, Get(t_, A.id_)));
	}
	return FVal();
}

/* line 2793 */
static FVal F_fn_301(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& i_ = C[0];
	return FVal((Same(GetAt(GetAt(P1->V[1], P0->V[0]), i_), GetAt(GetAt(Get(P->S_, A.db_), P0->V[0]), i_))));
}

/* syncDraft, line 2781 */
FVal F_syncDraft(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E1063 = NewEnv(nullptr, 2);
	E1063->V[0] = NewArr();
	for (FIter Q1(Keys(P->LAY_)); Q1.Next();)
	{
		FVal kind_ = Q1.Value;
		FVal a_ = (T1 = GetAt(Get(P->D_, A.applied_), kind_), Truthy(T1) ? T1 : NewObj());
		FVal b_ = (T2 = GetAt(Get(P->S_, A.db_), kind_), Truthy(T2) ? T2 : NewObj());
		if ((Same(a_, b_)))
		{
			continue;
		}
		for (FIter Q2(NewSet(FArrB().Spread(Keys(a_)).Spread(Keys(b_)).End())); Q2.Next();)
		{
			FVal id_ = Q2.Value;
			{
				if ((!Same(GetAt(a_, id_), GetAt(b_, id_))))
				{
					Send(E1063->V[0], A.push_, {Obj({{A.kind_, kind_}, {A.id_, id_}, {A.from_, GetAt(a_, id_)}, {A.to_, GetAt(b_, id_)}})});
				}
			}
		}
	}
	if (!Truthy(LenN(E1063->V[0])))
	{
		if (Truthy(Get(Get(P->D_, A.refused_), A.size_)))
		{
			Put(P->D_, A.refused_, NewMap(FVal()));
		}
		return FVal();
	}
	FVal own_ = Send(Arr({V(A.editor_desk_), V(A.editor_translation_)}), A.filter_, {Fn(F_fn_298, E1063)});
	if (Truthy(LenN(own_)))
	{
		Do(F_grow, {Do(F_ddlOf, {own_})});
	}
	FVal SQL_ = Fn(F_SQL_1, E1063);
	E1063->V[1] = NewObj();
	FVal took_ = Fn(F_took_1, E1063);
	FVal no_ = NewMap(FVal());
	if (!Truthy(Do(F_attempt, {Do(F_inOrder, {Send(E1063->V[0], A.flatMap_, {SQL_})})})))
	{
		Send(E1063->V[0], A.forEach_, {took_});
	}
	else
	{
		FVal left_ = E1063->V[0];
		while (Truthy(LenN(left_)))
		{
			FVal still_ = NewArr();
			for (FIter Q3(left_); Q3.Next();)
			{
				FVal t_ = Q3.Value;
				FVal why_ = Do(F_attempt, {Call(SQL_, {t_})});
				if (Truthy(why_))
				{
					Send(still_, A.push_, {t_});
					Send(no_, A.set_, {(Add((Add(Get(t_, A.kind_), V(K[31]))), Get(t_, A.id_))), Do(F_refusal, {why_})});
				}
				else
				{
					Call(took_, {t_});
					Send(no_, A.delete_, {(Add((Add(Get(t_, A.kind_), V(K[31]))), Get(t_, A.id_)))});
				}
			}
			if ((LenN(still_) == LenN(left_)))
			{
				break;
			}
			(left_ = still_);
		}
		if (((LenN(left_) > 1.) && !Truthy(Do(F_attempt, {Do(F_inOrder, {Send(left_, A.flatMap_, {SQL_})})}))))
		{
			for (FIter Q4(left_); Q4.Next();)
			{
				FVal t_ = Q4.Value;
				Call(took_, {t_});
				Send(no_, A.delete_, {(Add((Add(Get(t_, A.kind_), V(K[31]))), Get(t_, A.id_)))});
			}
		}
	}
	for (FKeyIter Q5(E1063->V[1]); Q5.Next();)
	{
		FEnvPtr E1081 = NewEnv(E1063, 1);
		E1081->V[0] = Q5.Value;
		{
			(T3 = Get(P->D_, A.applied_), Put(T3, E1081->V[0], ((Truthy(Do(F_same, {Keys(GetAt(E1063->V[1], E1081->V[0])), Keys((T4 = GetAt(Get(P->S_, A.db_), E1081->V[0]), Truthy(T4) ? T4 : NewObj()))})) && Truthy(Send(Keys(GetAt(E1063->V[1], E1081->V[0])), A.every_, {Fn(F_fn_301, E1081)}))) ? GetAt(Get(P->S_, A.db_), E1081->V[0]) : GetAt(E1063->V[1], E1081->V[0]))));
		}
	}
	Put(P->D_, A.refused_, no_);
	Put(P->D_, A.worldSeen_, Null);
	return FVal();
}

/* line 2736 */
static FVal F_fn_302(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return GetAt(Get(P0->V[0], A.row_), k_);
}

/* rowKey, line 2736 */
FVal F_rowKey(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E1007 = NewEnv(nullptr, 1);
	E1007->V[0] = C[0];
	return (T1 = (Add(Get(E1007->V[0], A.table_), V(K[0]))), Add(T1, Send(Send((Truthy((T2 = GetAt(Get(P->D_, A.pk_), Get(E1007->V[0], A.table_)), IsNil(T2) ? FVal() : FVal(LenN(T2)))) ? GetAt(Get(P->D_, A.pk_), Get(E1007->V[0], A.table_)) : Keys(Get(E1007->V[0], A.row_))), A.map_, {Fn(F_fn_302, E1007)}), A.join_, {V(K[1229])})));
}

/* line 2762 */
static FVal F_fn_303(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	return Do(F_sqlValue, {(T1 = Get(P0->V[0], A.args_), GetAt(T1, Step(P0->V[1], 1, false)))});
}

/* sqlLine, line 2762 */
FVal F_sqlLine(const FCall& C)
{
	FEnvPtr E1045 = NewEnv(nullptr, 2);
	E1045->V[0] = C[0];
	E1045->V[1] = FVal(0.);
	return (Add(Send(Send(Send(Get(E1045->V[0], A.sql_), A.replace_, {Rx(37), Fn(F_fn_303, E1045)}), A.replace_, {Rx(38), V(K[1480])}), A.replace_, {Rx(39), V(K[1481])}), V(K[1482])));
}

/* line 2763 */
static FVal F_fn_304(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return FVal(!Truthy(GetAt(GetAt(Get(P->D_, A.cols_), Get(P0->V[0], A.table_)), c_)));
}

/* execute, line 2763 */
FVal F_execute(const FCall& C)
{
	FVal T1;
	const FVal& list_ = C[0];
	for (FIter Q1(list_); Q1.Next();)
	{
		FEnvPtr E1048 = NewEnv(nullptr, 1);
		E1048->V[0] = Q1.Value;
		if (!Truthy(Send(Get(P->D_, A.has_), A.has_, {Get(E1048->V[0], A.table_)})))
		{
			Throw(NewError(Cat({V(K[1483]), Get(E1048->V[0], A.table_), V(K[10])})));
		}
		FVal miss_ = Send((T1 = Get(E1048->V[0], A.cols_), Truthy(T1) ? T1 : NewArr()), A.find_, {Fn(F_fn_304, E1048)});
		if (Truthy(miss_))
		{
			Throw(NewError(Cat({V(K[1484]), Get(E1048->V[0], A.table_), V(K[10]), miss_, V(K[10])})));
		}
		Send(Get(P->D_, A.live_), A.run_, {Get(E1048->V[0], A.sql_), Get(E1048->V[0], A.args_)});
		if ((!Is(Get(E1048->V[0], A.op_), A.insert_) && (!Same(Send(Get(P->D_, A.live_), A.getRowsModified_, {}), FVal(1.)))))
		{
			Throw(NewError(Cat({V(K[1485]), Get(E1048->V[0], A.table_), V(K[1486])})));
		}
	}
	return FVal();
}

/* line 2765 */
static FVal F_fn_306(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.op_), P0->V[0])));
}

/* line 2765 */
static FVal F_fn_305(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E1053 = NewEnv(P0, 1);
	E1053->V[0] = C[0];
	return Send(P0->V[0], A.filter_, {Fn(F_fn_306, E1053)});
}

/* inOrder, line 2765 */
FVal F_inOrder(const FCall& C)
{
	FEnvPtr E1052 = NewEnv(nullptr, 1);
	E1052->V[0] = C[0];
	return Send(Arr({V(A.delete_), V(A.update_), V(A.insert_)}), A.flatMap_, {Fn(F_fn_305, E1052)});
}

void Hoist_TestWorldItsRows()
{
	P->worldRows_ = Fn(F_worldRows, nullptr);
	P->readWorld_ = Fn(F_readWorld, nullptr);
	P->loadEngine_ = Fn(N_loadEngine, nullptr);
	P->startEngine_ = Fn(F_startEngine, nullptr);
	P->openCopy_ = Fn(F_openCopy, nullptr);
	P->inspect_ = Fn(F_inspect, nullptr);
	P->readAll_ = Fn(F_readAll, nullptr);
	P->peek_ = Fn(F_peek, nullptr);
	P->openDatabase_ = Fn(F_openDatabase, nullptr);
	P->openFile_ = Fn(F_openFile, nullptr);
	P->pickDatabase_ = Fn(F_pickDatabase, nullptr);
	P->openRecent_ = Fn(F_openRecent, nullptr);
	P->newDatabase_ = Fn(F_newDatabase, nullptr);
	P->grow_ = Fn(F_grow, nullptr);
	P->refit_ = Fn(F_refit, nullptr);
	P->rebuild_ = Fn(F_rebuild, nullptr);
	P->regrow_ = Fn(F_regrow, nullptr);
	P->addTables_ = Fn(F_addTables, nullptr);
	P->addColumns_ = Fn(F_addColumns, nullptr);
	P->diffRows_ = Fn(F_diffRows, nullptr);
	P->attempt_ = Fn(F_attempt, nullptr);
	P->refusal_ = Fn(F_refusal, nullptr);
	P->syncDraft_ = Fn(F_syncDraft, nullptr);
}

#pragma optimize("", off)
void Main_TestWorldItsRows()
{
	{
		P->worldNow_ = Fn(F_worldNow, nullptr);
		P->cellOf_ = Fn(F_cellOf, nullptr);
		P->WORLD_COLS_ = FromEntries(Send(Entries(Obj({{A.rule_fact_, V(K[1278])}, {A.attribute_owner_, V(K[1279])}, {A.editor_desk_, V(K[1280])}, {A.attribute_value_, V(K[1281])}, {A.attribute_modifier_, V(K[1282])}, {A.effect_live_, V(K[1283])}, {A.progression_owned_, V(K[1284])}, {A.progression_discovery_, V(K[1285])}, {A.loot_tally_, V(K[1286])}, {A.item_container_, V(K[1287])}, {A.item_stack_, V(K[1288])}, {A.dialogue_seen_, V(K[1289])}, {A.interaction_instance_, V(K[1290])}, {A.quest_state_, V(K[1291])}, {A.quest_progress_, V(K[1292])}, {A.rule_total_, V(K[1293])}})), A.map_, {Fn(F_fn_248, nullptr)}));
		P->ONCE_ = Obj({{A.effect_live_, Arr({V(A.program_), V(A.numbers_), V(A.tags_), V(A.labels_), V(A.about_), V(A.started_at_), V(A.ends_at_), V(A.tick_from_), V(A.period_)})}, {A.quest_state_, Arr({V(A.day_), V(A.started_at_)})}});
	}
	{
		P->D_ = Obj({{A.SQL_, Null}, {A.live_, Null}, {A.blank_, Null}, {A.name_, V(K[5])}, {A.key_, V(K[5])}, {A.handle_, Null}, {A.hash_, V(K[5])}, {A.bytes_, FVal(0.)}, {A.savedAt_, Null}, {A.note_, V(K[5])}, {A.has_, NewSet(FVal())}, {A.cols_, NewObj()}, {A.pk_, NewObj()}, {A.kinds_, NewObj()}, {A.applied_, NewObj()}, {A.refused_, NewMap(FVal())}, {A.added_, NewArr()}, {A.era_, FVal(0.)}, {A.file_, Null}, {A.pattern_, NewObj()}, {A.schema_, NewArr()}, {A.unique_, NewObj()}, {A.world_, Null}, {A.worldSeen_, Null}, {A.ledgerSeen_, Null}, {A.startEvents_, FVal(0.)}, {A.wrote_, NewMap(FVal())}, {A.worldError_, Null}});
		P->HIDDEN_ = Arr({V(A.world_), V(A.loc_), V(A.place_), V(A.story_)});
		P->STORE_ = Obj({{A.draft_, V(K[1294])}, {A.last_, V(K[1295])}, {A.layout_, V(K[1296])}});
		P->store_ = Obj({{A.get_, Fn(F_get_1, nullptr)}, {A.set_, Fn(F_set_1, nullptr)}});
	}
	{
		P->GAMEPLAY_SCHEMA_ = Arr({Cat({V(K[1310])}), Cat({V(K[1311])}), Cat({V(K[1312])}), Cat({V(K[1313])}), Cat({V(K[1314])}), Cat({V(K[1315])}), Cat({V(K[1316])}), Cat({V(K[1317])}), Cat({V(K[1318])}), Cat({V(K[1319])}), Cat({V(K[1320])}), Cat({V(K[1321])}), Cat({V(K[1322])}), Cat({V(K[1323])}), Cat({V(K[1324])}), Cat({V(K[1325])}), Cat({V(K[1326])}), Cat({V(K[1327])}), Cat({V(K[1328])}), Cat({V(K[1329])}), Cat({V(K[1330])}), Cat({V(K[1331])}), Cat({V(K[1332])}), Cat({V(K[1333])}), Cat({V(K[1334])}), Cat({V(K[1335])}), Cat({V(K[1336])}), Cat({V(K[1337])}), Cat({V(K[1338])}), Cat({V(K[1339])}), Cat({V(K[1340])}), Cat({V(K[1341])}), Cat({V(K[1342])}), Cat({V(K[1343])}), Cat({V(K[1344])}), Cat({V(K[1345])}), Cat({V(K[1346])}), Cat({V(K[1347])}), Cat({V(K[1348])}), Cat({V(K[1349])}), Cat({V(K[1350])}), Cat({V(K[1351])}), Cat({V(K[1352])}), Cat({V(K[1353])}), Cat({V(K[1354])}), Cat({V(K[1355])}), Cat({V(K[1356])}), Cat({V(K[1357])}), Cat({V(K[1358])}), Cat({V(K[1359])}), Cat({V(K[1360])}), Cat({V(K[1361])}), Cat({V(K[1362])}), Cat({V(K[1363])}), Cat({V(K[1364])}), Cat({V(K[1365])}), Cat({V(K[1366])}), Cat({V(K[1367])}), Cat({V(K[1368])}), Cat({V(K[1369])}), Cat({V(K[1370])}), Cat({V(K[1371])}), Cat({V(K[1372])}), Cat({V(K[1373])}), Cat({V(K[1374])}), Cat({V(K[1375])}), Cat({V(K[1376])}), Cat({V(K[1377])}), Cat({V(K[1378])}), Cat({V(K[1379])}), Cat({V(K[1380])}), Cat({V(K[1381])}), Cat({V(K[1382])}), Cat({V(K[1383])}), Cat({V(K[1384])}), Cat({V(K[1385])}), Cat({V(K[1386])}), Cat({V(K[1387])}), Cat({V(K[1388])}), Cat({V(K[1389])}), Cat({V(K[1390])}), Cat({V(K[1391])}), Cat({V(K[1392])}), Cat({V(K[1393])}), Cat({V(K[1394])}), Cat({V(K[1395])}), Cat({V(K[1396])}), Cat({V(K[1397])}), Cat({V(K[1398])}), Cat({V(K[1399])}), Cat({V(K[1400])}), Cat({V(K[1401])}), Cat({V(K[1402])}), Cat({V(K[1403])}), Cat({V(K[1404])}), Cat({V(K[1405])}), Cat({V(K[1406])}), Cat({V(K[1407])}), Cat({V(K[1408])}), Cat({V(K[1409])}), Cat({V(K[1410])}), Cat({V(K[1411])}), Cat({V(K[1412])}), Cat({V(K[1413])}), Cat({V(K[1414])}), Cat({V(K[1415])}), Cat({V(K[1416])}), Cat({V(K[1417])}), Cat({V(K[1418])}), Cat({V(K[1419])}), Cat({V(K[1420])}), Cat({V(K[1421])}), Cat({V(K[1422])}), Cat({V(K[1423])}), Cat({V(K[1424])}), Cat({V(K[1425])}), Cat({V(K[1426])}), Cat({V(K[1427])}), Cat({V(K[1428])}), Cat({V(K[1429])}), Cat({V(K[1430])}), Cat({V(K[1431])}), Cat({V(K[1432])}), Cat({V(K[1433])}), Cat({V(K[1434])})});
		P->digest_ = Fn(F_digest, nullptr);
		P->reader_ = Fn(F_reader, nullptr);
		P->plain_ = Fn(F_plain, nullptr);
	}
	{
		P->recents_ = Fn(N_recents, nullptr);
		P->remember_ = Fn(N_remember, nullptr);
		P->forget_ = Fn(N_forget, nullptr);
	}
	{
		P->ddlOf_ = Fn(F_ddlOf, nullptr);
		P->missingColumns_ = Fn(F_missingColumns, nullptr);
		P->cure_ = Fn(F_cure, nullptr);
		P->countRecords_ = Fn(F_countRecords, nullptr);
	}
	{
		P->rowKey_ = Fn(F_rowKey, nullptr);
		P->sqlLine_ = Fn(F_sqlLine, nullptr);
		P->execute_ = Fn(F_execute, nullptr);
		P->inOrder_ = Fn(F_inOrder, nullptr);
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
