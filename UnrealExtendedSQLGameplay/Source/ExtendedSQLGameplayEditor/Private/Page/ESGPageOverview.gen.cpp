// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 4172 */
static FVal F_fn_2814(const FCall& C)
{
	FVal T1;
	const FVal& o_ = C[0];
	return (T1 = Get(o_, A.open_), Truthy(T1) ? FVal(!Truthy(Get(o_, A.hidden_))) : T1);
}

/* talkThrough, line 4170 */
FVal F_talkThrough(const FCall& C)
{
	FVal T1;
	const FVal& id_ = C[0];
	const FVal& who_ = C[1];
	FVal s_ = Do(F_talkStart, {Get(P->S_, A.world_), id_, who_});
	if (!Truthy(s_))
	{
		return Obj({{A.ok_, FVal(false)}, {A.say_, V(K[5819])}});
	}
	{
		double i_ = 0.;
		for (; ((i_ < 40.) && !Truthy(Get(s_, A.done_))); void((i_++)))
		{
			FVal o_ = (T1 = Get(Get(s_, A.view_), A.options_), IsNil(T1) ? FVal() : Send(T1, A.find_, {Fn(F_fn_2814, nullptr)}));
			if (Truthy(o_))
			{
				(s_ = Do(F_talkGo, {s_, Get(o_, A.edge_)}));
			}
			else
			{
				if (Truthy(Get(Get(s_, A.view_), A.next_)))
				{
					(s_ = Do(F_talkGo, {s_, Get(Get(s_, A.view_), A.next_)}));
				}
				else
				{
					break;
				}
			}
		}
	}
	return (Truthy(Get(s_, A.done_)) ? FObjB().Spread(Do(F_settleAfter, {Get(s_, A.w_), Get(s_, A.events_)})).Set(A.ok_, FVal(true)).Set(A.label_, Get(Do(F_rec, {V(A.dialogue_), id_}), A.title_)).End() : Obj({{A.ok_, FVal(false)}, {A.say_, V(K[5820])}}));
}

/* go1, line 4177 */
static FVal F_go1_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& label_ = C[0];
	const FVal& list_ = C[1];
	return (Truthy((T1 = list_, IsNil(T1) ? FVal() : FVal(LenN(T1)))) ? Do(F_commit, {label_, Get(P->S_, A.world_), list_, Obj({{A.who_, P0->V[0]}})}) : Obj({{A.ok_, FVal(false)}, {A.say_, V(K[5821])}}));
}

/* line 4180 */
static FVal F_fn_2815(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal n_ = ItemAt(Q1, 1);
	return FVal((Gt(n_, 0.)));
}

/* line 4180 */
static FVal F_fn_2816(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal item_ = ItemAt(Q1, 0);
	FVal count_ = ItemAt(Q1, 1);
	return Obj({{A.do_, V(A.item_give_)}, {A.item_, item_}, {A.count_, count_}});
}

/* line 4181 */
static FVal F_fn_2817(const FCall& C)
{
	FVal T1;
	const FVal& t_ = C[0];
	return Obj({{A.do_, V(A.item_take_)}, {A.item_, Get(t_, A.item_)}, {A.count_, (T1 = Get(t_, A.count_), IsNil(T1) ? FVal(1.) : T1)}});
}

/* line 4181 */
static FVal F_fn_2818(const FCall& C)
{
	FVal T1;
	const FVal& t_ = C[0];
	return Obj({{A.do_, V(A.item_give_)}, {A.item_, Get(t_, A.item_)}, {A.count_, (T1 = Get(t_, A.count_), IsNil(T1) ? FVal(1.) : T1)}});
}

/* runStep, line 4176 */
FVal F_runStep(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	FEnvPtr E5519 = NewEnv(nullptr, 1);
	const FVal& s_ = C[0];
	E5519->V[0] = Get(Get(P->S_, A.world_), A.who_);
	FVal go1_ = Fn(F_go1_2, E5519);
	if (Truthy(Get(s_, A.talk_)))
	{
		return Do(F_talkThrough, {Get(s_, A.talk_), E5519->V[0]});
	}
	if (Truthy(Get(s_, A.use_)))
	{
		FVal it_ = Do(F_rec, {V(A.item_), Get(s_, A.use_)});
		return Call(go1_, {(T1 = it_, IsNil(T1) ? FVal() : Get(T1, A.title_)), (Truthy(it_) ? FArrB().Add(Obj({{A.do_, V(A.item_take_)}, {A.item_, Get(s_, A.use_)}, {A.count_, FVal(1.)}})).Spread((T3 = (T2 = Get(it_, A.traits_), IsNil(T2) ? FVal() : Get(T2, A.use_)), Truthy(T3) ? T3 : NewArr())).End() : it_)});
	}
	if (Truthy(Get(s_, A.press_)))
	{
		FVal a_ = Do(F_rec, {V(A.action_), Get(s_, A.press_)});
		return Call(go1_, {(T4 = a_, IsNil(T4) ? FVal() : Get(T4, A.title_)), (Truthy(a_) ? Send(Send(Entries(Get(Do(F_runAction, {Do(F_compileAction, {a_, (T5 = Get(s_, A.stacks_), Truthy(T5) ? T5 : NewObj())}), NewObj(), FVal(100.)}), A.got_)), A.filter_, {Fn(F_fn_2815, E5519)}), A.map_, {Fn(F_fn_2816, E5519)}) : a_)});
	}
	if (Truthy(Get(s_, A.recipe_)))
	{
		FVal r_ = Do(F_rec, {V(A.recipe_), Get(s_, A.recipe_)});
		return Call(go1_, {(T6 = r_, IsNil(T6) ? FVal() : Get(T6, A.title_)), (Truthy(r_) ? FArrB().Spread(Send(Get(r_, A.inputs_), A.map_, {Fn(F_fn_2817, E5519)})).Spread(Send(Get(r_, A.makes_), A.map_, {Fn(F_fn_2818, E5519)})).End() : r_)});
	}
	if (Truthy(Get(s_, A.rule_)))
	{
		return Call(go1_, {(T7 = Do(F_rec, {V(A.rule_), Get(s_, A.rule_)}), IsNil(T7) ? FVal() : Get(T7, A.title_)), (T8 = Do(F_rec, {V(A.rule_), Get(s_, A.rule_)}), IsNil(T8) ? FVal() : Get(T8, A.do_))});
	}
	return Call(go1_, {Get(s_, A.say_), Get(s_, A.do_)});
}

/* line 4191 */
static FVal F_fn_2819(const FCall& C)
{
	const FVal& a_ = C[0];
	return Get(a_, A.id_);
}

/* n, line 4192 */
static FVal F_n_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& w_ = C[0];
	FVal m_ = NewObj();
	for (FIter Q1(Do(F_bagsOf, {w_, P0->V[0]})); Q1.Next();)
	{
		FVal g_ = Q1.Value;
		{
			for (FIter Q2(Get(g_, A.stacks_)); Q2.Next();)
			{
				FVal s_ = Q2.Value;
				{
					Put(m_, Get(s_, A.item_), (Add((T1 = GetAt(m_, Get(s_, A.item_)), Truthy(T1) ? T1 : FVal(0.)), Get(s_, A.n_))));
				}
			}
		}
	}
	return m_;
}

/* line 4193 */
static FVal F_fn_2820(const FCall& C)
{
	const FVal& l_ = C[0];
	return Get(l_, A.effect_);
}

/* line 4193 */
static FVal F_fn_2821(const FCall& C)
{
	const FVal& l_ = C[0];
	return Get(l_, A.effect_);
}

/* worldDiff, line 4188 */
FVal F_worldDiff(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	FVal o_ = NewArr();
	FVal who_ = Send(FArrB().Spread(Get(b_, A.party_)).Add(Do(F_foeOf, {b_})).End(), A.filter_, {W.Boolean_});
	for (FIter Q1(who_); Q1.Next();)
	{
		FEnvPtr E5533 = NewEnv(nullptr, 1);
		E5533->V[0] = Q1.Value;
		for (FIter Q2(Send(Do(F_poolsOf, {b_, E5533->V[0]}), A.map_, {Fn(F_fn_2819, E5533)})); Q2.Next();)
		{
			FVal at_ = Q2.Value;
			FVal x_ = (T1 = Do(F_attrOf, {a_, E5533->V[0], at_}), IsNil(T1) ? FVal() : Get(T1, A.value_));
			FVal y_ = (T2 = Do(F_attrOf, {b_, E5533->V[0], at_}), IsNil(T2) ? FVal() : Get(T2, A.value_));
			if (((!IsUndef(x_) && !IsUndef(y_)) && (FMath::Abs((Num(x_) - Num(y_))) > 1e-06)))
			{
				Send(o_, A.push_, {Obj({{A.ref_, (Add(V(K[5822]), at_))}, {A.text_, Cat({Send(P->W_, A.name_, {b_, E5533->V[0]}), V(K[6]), Do(F_fmt, {x_}), V(K[1555]), Do(F_fmt, {y_})})}})});
			}
		}
		FVal n_ = Fn(F_n_1, E5533);
		FVal x_ = Call(n_, {a_});
		FVal y_ = Call(n_, {b_});
		for (FIter Q3(Do(F_uniq, {FArrB().Spread(Keys(x_)).Spread(Keys(y_)).End()})); Q3.Next();)
		{
			FVal k_ = Q3.Value;
			{
				if ((!Same((T3 = GetAt(x_, k_), Truthy(T3) ? T3 : FVal(0.)), (T4 = GetAt(y_, k_), Truthy(T4) ? T4 : FVal(0.)))))
				{
					Send(o_, A.push_, {Obj({{A.ref_, (Add(V(K[2353]), k_))}, {A.text_, Cat({(T6 = (T5 = Do(F_rec, {V(A.item_), k_}), IsNil(T5) ? FVal() : Get(T5, A.title_)), Truthy(T6) ? T6 : k_), V(K[6]), Do(F_signed, {FVal((Num((T7 = GetAt(y_, k_), Truthy(T7) ? T7 : FVal(0.))) - Num((T8 = GetAt(x_, k_), Truthy(T8) ? T8 : FVal(0.)))))})})}})});
				}
			}
		}
		FVal lx_ = Send((T10 = (T9 = GetAt(Get(a_, A.owners_), E5533->V[0]), IsNil(T9) ? FVal() : Get(T9, A.live_)), Truthy(T10) ? T10 : NewArr()), A.map_, {Fn(F_fn_2820, E5533)});
		FVal ly_ = Send((T12 = (T11 = GetAt(Get(b_, A.owners_), E5533->V[0]), IsNil(T11) ? FVal() : Get(T11, A.live_)), Truthy(T12) ? T12 : NewArr()), A.map_, {Fn(F_fn_2821, E5533)});
		for (FIter Q4(Do(F_uniq, {ly_})); Q4.Next();)
		{
			FVal e_ = Q4.Value;
			{
				if (!Truthy(Send(lx_, A.includes_, {e_})))
				{
					Send(o_, A.push_, {Obj({{A.ref_, (Add(V(K[2823]), e_))}, {A.text_, Cat({(T13 = Do(F_rec, {V(A.effect_), e_}), IsNil(T13) ? FVal() : Get(T13, A.title_)), V(K[5823]), Send(P->W_, A.name_, {b_, E5533->V[0]})})}})});
				}
			}
		}
	}
	for (FKeyIter Q5(Get(b_, A.quests_)); Q5.Next();)
	{
		FVal k_ = Q5.Value;
		{
			if ((!Same((T14 = GetAt(Get(a_, A.quests_), k_), IsNil(T14) ? FVal() : Get(T14, A.status_)), Get(GetAt(Get(b_, A.quests_), k_), A.status_))))
			{
				Send(o_, A.push_, {Obj({{A.ref_, (Add(V(K[4274]), Get(GetAt(Get(b_, A.quests_), k_), A.quest_)))}, {A.text_, Cat({(T15 = Do(F_rec, {V(A.quest_), Get(GetAt(Get(b_, A.quests_), k_), A.quest_)}), IsNil(T15) ? FVal() : Get(T15, A.title_)), V(K[6]), Get(GetAt(Get(b_, A.quests_), k_), A.status_)})}})});
			}
		}
	}
	for (FKeyIter Q6(Get(b_, A.facts_)); Q6.Next();)
	{
		FVal k_ = Q6.Value;
		{
			if ((!Same(GetAt(Get(a_, A.facts_), k_), GetAt(Get(b_, A.facts_), k_))))
			{
				FVal id_ = Send(k_, A.slice_, {(Add(Send(k_, A.indexOf_, {V(K[1250])}), FVal(1.)))});
				Send(o_, A.push_, {Obj({{A.ref_, (Add(V(K[5824]), id_))}, {A.text_, Cat({(T16 = Do(F_rec, {V(A.fact_), id_}), IsNil(T16) ? FVal() : Get(T16, A.title_)), V(K[6]), Do(F_fmt, {GetAt(Get(b_, A.facts_), k_)})})}})});
			}
		}
	}
	return o_;
}

/* storyStep, line 4201 */
FVal F_storyStep(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FVal u_ = Do(F_homeUi, {});
	FVal st_ = Do(F_rec, {V(A.story_), Get(u_, A.story_)});
	double i_ = LenN(Get(u_, A.done_));
	FVal step_ = (T1 = st_, IsNil(T1) ? FVal() : GetAt(Get(T1, A.steps_), FVal(i_)));
	if (!Truthy(step_))
	{
		return Do(F_setUi, {V(A.home_), V(A.home_), Obj({{A.play_, FVal(false)}})});
	}
	if (((i_ == 0.) && Truthy(LenN(Get(P->S_, A.ledger_)))))
	{
		Put(P->S_, A.worldBack_, FArrB().Spread((T2 = Get(P->S_, A.worldBack_), Truthy(T2) ? T2 : NewArr())).Add(Obj({{A.w_, Get(P->S_, A.world_)}, {A.ledger_, Get(P->S_, A.ledger_)}})).End());
		Put(P->S_, A.world_, Do(F_clone, {Get(Do(F_rec, {V(A.world_), V(A.start_)}), A.data_)}));
		Put(P->S_, A.ledger_, NewArr());
	}
	if (Truthy(Get(step_, A.again_)))
	{
		return Do(F_setUi, {V(A.home_), V(A.home_), Obj({{A.done_, FArrB().Spread(Get(u_, A.done_)).Add(Obj({{A.same_, FVal(true)}})).End()}, {A.lit_, Do(F_shown, {step_})}})});
	}
	FVal before_ = Get(P->S_, A.world_);
	FVal res_ = Do(F_runStep, {step_});
	if (!Truthy(Get(res_, A.ok_)))
	{
		Do(F_setUi, {V(A.home_), V(A.home_), Obj({{A.done_, FArrB().Spread(Get(u_, A.done_)).Add(Obj({{A.bad_, (T4 = (T3 = Get(res_, A.say_), Truthy(T3) ? T3 : GetAt(P->WHY_, Get(res_, A.why_))), Truthy(T4) ? T4 : V(A.Refused_))}})).End()}, {A.lit_, Do(F_shown, {step_})}, {A.play_, FVal(false)}})});
		return FVal();
	}
	Do(F_keep, {res_, V(A.rules_)});
	Do(F_setUi, {V(A.home_), V(A.home_), FObjB().Set(A.done_, FArrB().Spread(Get(u_, A.done_)).Add(Obj({{A.diff_, Do(F_worldDiff, {before_, Get(P->S_, A.world_)})}})).End()).Set(A.lit_, Do(F_shown, {step_})).Spread(((i_ == (LenN(Get(st_, A.steps_)) - 1.)) ? Obj({{A.play_, FVal(false)}}) : NewObj())).End()});
	return FVal();
}

/* line 4210 */
static FVal F_fn_2822(const FCall& C)
{
	return Do(F_openSheet, {Obj({{A.type_, V(A.database_)}})});
}

/* DatabaseCard, line 4209 */
FVal F_DatabaseCard(const FCall& C)
{
	double n_ = (LenN(Do(F_changes, {})) + LenN(Get(P->D_, A.added_)));
	return Do(F_html, {Tpl(1254), Fn(F_fn_2822, nullptr), Do(F_icon, {V(A.db_), V(A.l_)}), Get(P->D_, A.name_), (Truthy(Do(F_isExample, {})) ? Get(P->HOME_, A.example_) : (Truthy(Get(P->D_, A.handle_)) ? V(K[5831]) : Get(P->HOME_, A.copy_))), Do(F_fmt, {Do(F_countRecords, {})}), Get(Get(P->D_, A.has_), A.size_), (Truthy(n_) ? V(A.gold_) : V(K[5])), FVal(n_), Do(F_btn, {Obj({{A.icon_, V(A.folder_)}, {A.label_, V(K[5832])}, {A.id_, V(A.homeOpen_)}, {A.act_, P->pickDatabase_}})}), Do(F_btn, {Obj({{A.icon_, V(A.save_)}, {A.label_, ((Truthy(n_) || Truthy(Get(P->D_, A.handle_))) ? V(A.Save_) : V(K[2660]))}, {A.id_, V(A.homeSave_)}, {A.disabled_, FVal((!Truthy(n_) && !!Truthy(Get(P->D_, A.handle_))))}, {A.act_, ((Truthy(n_) || Truthy(Get(P->D_, A.handle_))) ? P->saveFile_ : P->saveFileAs_)}})})});
}

/* put, line 4216 */
static FVal F_put_15(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& k_ = C[0];
	FVal e_ = Send(Get(P0->V[1], A.by_), A.get_, {k_});
	if (Truthy(e_))
	{
		(T1 = Get(e_, A.classList_), Send(T1, A.toggle_, {V(A.lit_), (!!Truthy(P0->V[0]) ? Send(P0->V[0], A.has_, {k_}) : FVal(false))}));
		(T2 = Get(e_, A.classList_), Send(T2, A.toggle_, {V(A.faint_), FVal((!!Truthy(P0->V[0]) && !Truthy(Send(P0->V[0], A.has_, {k_}))))}));
	}
	return FVal();
}

/* lightUp, line 4215 */
FVal F_lightUp(const FCall& C)
{
	FEnvPtr E5558 = NewEnv(nullptr, 2);
	const FVal& el_ = C[0];
	E5558->V[0] = C[1];
	E5558->V[1] = Do(F_tilesOf, {el_});
	FVal was_ = Get(E5558->V[1], A.lit_);
	FVal put_ = Fn(F_put_15, E5558);
	if ((!IsUndef(was_) && (!Truthy(was_) == !Truthy(E5558->V[0]))))
	{
		for (FIter Q1((Truthy(was_) ? was_ : NewArr())); Q1.Next();)
		{
			FVal k_ = Q1.Value;
			{
				Call(put_, {k_});
			}
		}
		for (FIter Q2((Truthy(E5558->V[0]) ? E5558->V[0] : NewArr())); Q2.Next();)
		{
			FVal k_ = Q2.Value;
			{
				Call(put_, {k_});
			}
		}
	}
	else
	{
		for (FIter Q3(Send(Get(E5558->V[1], A.by_), A.keys_, {})); Q3.Next();)
		{
			FVal k_ = Q3.Value;
			{
				Call(put_, {k_});
			}
		}
	}
	Put(E5558->V[1], A.lit_, E5558->V[0]);
	return FVal();
}

/* point, line 4222 */
FVal F_point(const FCall& C)
{
	const FVal& k_ = C[0];
	Call(W.clearTimeout_, {P->pointing_});
	if ((!Same(Get(Do(F_homeUi, {}), A.hov_), k_)))
	{
		Do(F_setUi, {V(A.home_), V(A.home_), Obj({{A.hov_, k_}})});
	}
	return FVal();
}

/* line 4223 */
static FVal F_fn_2823(const FCall& C)
{
	FEnv* const P0 = C.Env;
	if ((Same(Get(Do(F_homeUi, {}), A.hov_), P0->V[0])))
	{
		Do(F_setUi, {V(A.home_), V(A.home_), Obj({{A.hov_, Null}})});
	}
	return FVal();
}

/* unpoint, line 4223 */
FVal F_unpoint(const FCall& C)
{
	FEnvPtr E5566 = NewEnv(nullptr, 1);
	E5566->V[0] = C[0];
	Call(W.clearTimeout_, {P->pointing_});
	(P->pointing_ = Call(W.setTimeout_, {Fn(F_fn_2823, E5566), FVal(80.)}));
	return FVal();
}

/* line 4226 */
static FVal F_fn_2824(const FCall& C)
{
	const FVal& p_ = C[0];
	return Send(p_, A.join_, {});
}

/* at, line 4229 */
static FVal F_at_8(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& k_ = C[0];
	if (!Truthy(Send(P0->V[2], A.has_, {k_})))
	{
		FVal r_ = (T1 = Send(P0->V[1], A.get_, {k_}), IsNil(T1) ? FVal() : Send(T1, A.getBoundingClientRect_, {}));
		Send(P0->V[2], A.set_, {k_, (Truthy(r_) ? Obj({{A.x_, FVal(((Num(Get(r_, A.left_)) - Num(Get(P0->V[0], A.left_))) + (Num(Get(r_, A.width_)) / 2.)))}, {A.y_, FVal(((Num(Get(r_, A.top_)) - Num(Get(P0->V[0], A.top_))) + (Num(Get(r_, A.height_)) / 2.)))}}) : Null)});
	}
	return Send(P0->V[2], A.get_, {k_});
}

/* line 4230 */
static FVal F_fn_2826(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal Q1 = AsList(C[0]);
	FVal a_ = ItemAt(Q1, 0);
	FVal b_ = ItemAt(Q1, 1);
	FVal tone_ = ItemAt(Q1, 2);
	FVal p_ = Call(P0->V[3], {a_});
	FVal q_ = Call(P0->V[3], {b_});
	if ((!Truthy(p_) || !Truthy(q_)))
	{
		return Null;
	}
	double dx_ = (Num(Get(q_, A.x_)) - Num(Get(p_, A.x_)));
	double dy_ = (Num(Get(q_, A.y_)) - Num(Get(p_, A.y_)));
	double far_ = JsHypot({dx_, dy_});
	double k_ = JsMin({90., (far_ * 0.28)});
	double nx_ = (((-dy_) / Num((T1 = FVal(far_), Truthy(T1) ? T1 : FVal(1.)))) * k_);
	double ny_ = ((dx_ / Num((T2 = FVal(far_), Truthy(T2) ? T2 : FVal(1.)))) * k_);
	return Obj({{A.d_, Cat({V(A.M_), Get(p_, A.x_), V(K[6]), Get(p_, A.y_), V(A.Q_), FVal(((Num((Add(Get(p_, A.x_), Get(q_, A.x_)))) / 2.) + nx_)), V(K[6]), FVal(((Num((Add(Get(p_, A.y_), Get(q_, A.y_)))) / 2.) + ny_)), V(K[6]), Get(q_, A.x_), V(K[6]), Get(q_, A.y_)})}, {A.tone_, tone_}, {A.x_, Get(q_, A.x_)}, {A.y_, Get(q_, A.y_)}});
}

/* line 4227 */
static FVal F_fn_2825(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5570 = NewEnv(P0, 4);
	FVal el_ = Get(P0->V[0], A.current_);
	if (!Truthy(el_))
	{
		return FVal();
	}
	E5570->V[0] = Send(el_, A.getBoundingClientRect_, {});
	E5570->V[1] = Get(Do(F_tilesOf, {el_}), A.by_);
	E5570->V[2] = NewMap(FVal());
	E5570->V[3] = Fn(F_at_8, E5570);
	Call(P0->V[2], {Send(Send(P0->V[1], A.map_, {Fn(F_fn_2826, E5570)}), A.filter_, {W.Boolean_})});
	return FVal();
}

/* line 4232 */
static FVal F_fn_2827(const FCall& C)
{
	const FVal& l_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1256), i_, Get(l_, A.d_), (Add(V(K[5835]), Get(l_, A.tone_)))});
}

/* MapLinks, line 4225 */
FVal F_MapLinks(const FCall& C)
{
	FEnvPtr E5568 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E5568->V[0] = Get(Q1, A.box_);
	E5568->V[1] = Get(Q1, A.pairs_);
	FVal tick_ = Get(Q1, A.tick_);
	const FVal Q2 = Do(F_useState, {NewArr()});
	const FVal Q3 = AsList(Q2);
	FVal d_ = ItemAt(Q3, 0);
	E5568->V[2] = ItemAt(Q3, 1);
	FVal key_ = (Add((Add(Send(Send(E5568->V[1], A.map_, {Fn(F_fn_2824, E5568)}), A.join_, {V(K[1250])}), V(K[11]))), tick_));
	Do(F_useEffect, {Fn(F_fn_2825, E5568), Arr({key_})});
	return Do(F_html, {Tpl(1255), Send(d_, A.map_, {Fn(F_fn_2827, E5568)})});
}

/* atRest, line 4235 */
FVal F_atRest(const FCall& C)
{
	FVal T1;
	FVal u_ = Do(F_homeUi, {});
	FVal step_ = (T1 = Do(F_rec, {V(A.story_), Get(u_, A.story_)}), IsNil(T1) ? FVal() : GetAt(Get(T1, A.steps_), FVal((LenN(Get(u_, A.done_)) - 1.))));
	Put(u_, A.hov_, Null);
	Put(u_, A.lit_, (Truthy(step_) ? Do(F_shown, {step_}) : Null));
	return FVal();
}

/* line 4239 */
static FVal F_fn_2828(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {P0->V[0], Get(P0->V[1], A.id_)});
}

/* line 4239 */
static FVal F_fn_2829(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_point, {P0->V[2]});
}

/* line 4239 */
static FVal F_fn_2830(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_unpoint, {P0->V[2]});
}

/* line 4239 */
static FVal F_fn_2831(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_point, {P0->V[2]});
}

/* line 4239 */
static FVal F_fn_2832(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_unpoint, {P0->V[2]});
}

/* One, line 4239 */
static FVal F_One_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E5577 = NewEnv(P0, 3);
	E5577->V[0] = C[0];
	E5577->V[1] = C[1];
	E5577->V[2] = (Add((Add(E5577->V[0], V(K[31]))), Get(E5577->V[1], A.id_)));
	FVal plain_ = Send(P->PLAIN_, A.has_, {E5577->V[0]});
	FVal issue_ = GetAt(Do(F_problemsOf, {E5577->V[0], Get(E5577->V[1], A.id_)}), 0.);
	return Do(F_html, {Tpl(1257), E5577->V[2], Do(F_cx, {(Truthy(plain_) ? V(A.mtile_) : V(A.mchip_)), (T1 = Do(F_isChanged, {E5577->V[0], Get(E5577->V[1], A.id_)}), Truthy(T1) ? V(A.edited_) : T1), (Truthy(issue_) ? V(A.issue_) : issue_)}), Get(E5577->V[1], A.title_), E5577->V[2], E5577->V[2], Fn(F_fn_2828, E5577), Fn(F_fn_2829, E5577), Fn(F_fn_2830, E5577), Fn(F_fn_2831, E5577), Fn(F_fn_2832, E5577), P->RecArt_, E5577->V[0], E5577->V[1], FVal((Truthy(plain_) ? 24. : 18.)), (!Truthy(plain_) ? Do(F_html, {Tpl(1258), Get(E5577->V[1], A.title_)}) : FVal(false))});
}

/* line 4240 */
static FVal F_fn_2834(const FCall& C)
{
	const FVal& t_ = C[0];
	return FVal(!Truthy(Send(Get(P->D_, A.has_), A.has_, {t_})));
}

/* line 4240 */
static FVal F_fn_2835(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {P0->V[0]});
}

/* line 4240 */
static FVal F_fn_2836(const FCall& C)
{
	const FVal& k_ = C[0];
	return FVal(LenN(Do(F_all, {k_})));
}

/* line 4240 */
static FVal F_fn_2838(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& r_ = C[0];
	return Call(P2->V[0], {P0->V[0], r_});
}

/* line 4240 */
static FVal F_fn_2837(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5587 = NewEnv(P0, 1);
	E5587->V[0] = C[0];
	return Send(Do(F_all, {E5587->V[0]}), A.map_, {Fn(F_fn_2838, E5587)});
}

/* line 4240 */
static FVal F_fn_2833(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5583 = NewEnv(P0, 1);
	E5583->V[0] = C[0];
	FVal mod_ = GetAt(P->MOD_, E5583->V[0]);
	FVal miss_ = Send(Do(F_tablesOfModule, {E5583->V[0]}), A.every_, {Fn(F_fn_2834, E5583)});
	return Do(F_html, {Tpl(1260), E5583->V[0], E5583->V[0], Fn(F_fn_2835, E5583), Do(F_icon, {Get(mod_, A.icon_)}), Get(mod_, A.title_), Do(F_sum, {Send(Get(mod_, A.kinds_), A.map_, {Fn(F_fn_2836, E5583)})}), Send(Get(mod_, A.kinds_), A.flatMap_, {Fn(F_fn_2837, E5583)}), (Truthy(miss_) ? Do(F_html, {Tpl(1261)}) : V(K[5]))});
}

/* MapColumn, line 4238 */
FVal F_MapColumn(const FCall& C)
{
	FEnvPtr E5576 = NewEnv(nullptr, 1);
	const FVal Q1 = C[0];
	FVal mods_ = Get(Q1, A.mods_);
	E5576->V[0] = Fn(F_One_1, E5576);
	return Do(F_html, {Tpl(1259), Send(mods_, A.map_, {Fn(F_fn_2833, E5576)})});
}

/* line 4247 */
static FVal F_fn_2839(const FCall& C)
{
	const FVal& s_ = C[0];
	return FVal(!Truthy(LenN(Do(F_lacks, {s_}))));
}

/* line 4247 */
static FVal F_fn_2840(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), Get(P0->V[0], A.story_))));
}

/* line 4248 */
static FVal F_fn_2843(const FCall& C)
{
	const FVal& t_ = C[0];
	return (Add(t_, FVal(1.)));
}

/* line 4248 */
static FVal F_fn_2842(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[3], {Fn(F_fn_2843, P0)});
}

/* line 4248 */
static FVal F_fn_2845(const FCall& C)
{
	const FVal& t_ = C[0];
	return (Add(t_, FVal(1.)));
}

/* line 4248 */
static FVal F_fn_2844(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[3], {Fn(F_fn_2845, P0)});
}

/* line 4248 */
static FVal F_fn_2846(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Send(P0->V[0], A.disconnect_, {});
	Do(F_atRest, {});
	return FVal();
}

/* line 4248 */
static FVal F_fn_2841(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E5597 = NewEnv(P0, 1);
	E5597->V[0] = New(A.ResizeObserver_, {Fn(F_fn_2842, E5597)});
	if (Truthy(Get(P0->V[1], A.current_)))
	{
		Send(E5597->V[0], A.observe_, {Get(P0->V[1], A.current_)});
	}
	(T1 = Get(W.document_, A.fonts_), IsNil(T1) ? FVal() : Send(Get(T1, A.ready_), A.then_, {Fn(F_fn_2844, E5597)}));
	return Fn(F_fn_2846, E5597);
}

/* line 4249 */
static FVal F_fn_2847(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& dt_ = C[0];
	(T1 = P0->V[2], T2 = Get(T1, A.current_), Put(T1, A.current_, Add(T2, dt_)));
	if ((Gt(Get(P0->V[2], A.current_), (Truthy(LenN(Get(P0->V[0], A.done_))) ? 1.5 : 0.1))))
	{
		Put(P0->V[2], A.current_, FVal(0.));
		Do(F_storyStep, {});
	}
	return FVal();
}

/* line 4250 */
static FVal F_fn_2848(const FCall& C)
{
	const FVal& x_ = C[0];
	return (Add((Add(Get(x_, A.kind_), V(K[31]))), Get(x_, A.id_)));
}

/* line 4250 */
static FVal F_fn_2849(const FCall& C)
{
	const FVal& x_ = C[0];
	return (Add((Add(Get(Get(x_, A.from_), A.kind_), V(K[31]))), Get(Get(x_, A.from_), A.id_)));
}

/* line 4251 */
static FVal F_fn_2850(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Arr({P0->V[5], k_, V(A.uses_)});
}

/* line 4251 */
static FVal F_fn_2851(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Arr({k_, P0->V[5], V(A.used_)});
}

/* line 4251 */
static FVal F_fn_2852(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	const FVal& i_ = C[1];
	return Arr({GetAt(Get(P0->V[0], A.lit_), i_), k_, V(A.told_)});
}

/* line 4252 */
static FVal F_fn_2853(const FCall& C)
{
	FEnv* const P0 = C.Env;
	if (Truthy(Get(P0->V[1], A.current_)))
	{
		Do(F_lightUp, {Get(P0->V[1], A.current_), P0->V[6]});
	}
	return FVal();
}

/* line 4254 */
static FVal F_fn_2855(const FCall& C)
{
	const FVal& k_ = C[0];
	return FVal(LenN(Do(F_all, {k_})));
}

/* line 4254 */
static FVal F_fn_2854(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return Send(Get(m_, A.kinds_), A.some_, {Fn(F_fn_2855, P0)});
}

/* line 4255 */
static FVal F_fn_2856(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[1], A.current_, el_);
}

/* line 4255 */
static FVal F_fn_2857(const FCall& C)
{
	const FVal& mods_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1263), P->MapColumn_, (Add(V(A.c_), i_)), mods_});
}

/* line 4256 */
static FVal F_fn_2859(const FCall& C)
{
	const FVal& k_ = C[0];
	return GetAt(Send(k_, A.split_, {V(K[31])}), 1.);
}

/* line 4256 */
static FVal F_fn_2860(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.home_), V(A.home_), Obj({{A.story_, Get(P0->V[0], A.id_)}, {A.done_, NewArr()}, {A.lit_, Null}, {A.play_, FVal(false)}})});
}

/* line 4256 */
static FVal F_fn_2858(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5615 = NewEnv(P0, 1);
	E5615->V[0] = C[0];
	return Do(F_html, {Tpl(1265), Get(E5615->V[0], A.id_), FVal(!!Truthy(LenN(Do(F_lacks, {E5615->V[0]})))), Do(F_cx, {V(A.sface_), ((Same(Get(E5615->V[0], A.id_), Get(P0->V[0], A.story_))) ? V(A.on_) : FVal(false))}), (Add(V(K[5859]), Get(E5615->V[0], A.id_))), ToText(FVal((Same(Get(E5615->V[0], A.id_), Get(P0->V[0], A.story_))))), (Truthy(LenN(Do(F_lacks, {E5615->V[0]}))) ? Cat({Get(E5615->V[0], A.title_), V(K[1535]), Send(Send(Do(F_lacks, {E5615->V[0]}), A.map_, {Fn(F_fn_2859, E5615)}), A.join_, {V(K[1319])})}) : Get(E5615->V[0], A.title_)), Fn(F_fn_2860, E5615), P->Face_, Get(E5615->V[0], A.face_), FVal(34.)});
}

/* line 4256 */
static FVal F_fn_2862(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.home_), V(A.home_), Obj({{A.lit_, Do(F_shown, {P0->V[0]})}})});
}

/* line 4256 */
static FVal F_fn_2863(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.home_), V(A.home_), Obj({{A.lit_, (Truthy(P1->V[7]) ? Do(F_shown, {GetAt(Get(P1->V[4], A.steps_), (Num(P1->V[7]) - 1.))}) : Null)}})});
}

/* line 4256 */
static FVal F_fn_2864(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal Q1 = Send((T1 = GetAt(Do(F_shown, {P0->V[0]}), 0.), Truthy(T1) ? T1 : V(K[5])), A.split_, {V(K[31])});
	const FVal Q2 = AsList(Q1);
	FVal k_ = ItemAt(Q2, 0);
	FVal id_ = ItemAt(Q2, 1);
	if (Truthy(id_))
	{
		Do(F_go, {k_, id_});
	}
	return FVal();
}

/* line 4256 */
static FVal F_fn_2865(const FCall& C)
{
	const FVal& c_ = C[0];
	const FVal& n_ = C[1];
	const FVal Q1 = Send(Get(c_, A.ref_), A.split_, {V(K[31])});
	const FVal Q2 = AsList(Q1);
	FVal k_ = ItemAt(Q2, 0);
	FVal id_ = ItemAt(Q2, 1);
	return Do(F_html, {Tpl(1270), n_, Get(c_, A.ref_), Get(GetAt(P->KINDS_, k_), A.mod_), P->RecArt_, k_, Do(F_rec, {k_, id_}), FVal(16.), Get(c_, A.text_)});
}

/* line 4256 */
static FVal F_fn_2861(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E5618 = NewEnv(P0, 1);
	E5618->V[0] = C[0];
	const FVal& i_ = C[1];
	FVal d_ = GetAt(Get(P0->V[0], A.done_), i_);
	return Do(F_html, {Tpl(1266), i_, Do(F_cx, {(Truthy(d_) ? V(A.past_) : d_), ((Same(i_, P0->V[7])) ? V(A.next_) : FVal(false)), (T2 = (T1 = d_, IsNil(T1) ? FVal() : Get(T1, A.bad_)), Truthy(T2) ? V(A.broke_) : T2)}), (Truthy(d_) ? Do(F_icon, {(Truthy(Get(d_, A.bad_)) ? V(A.x_) : V(A.check_)), V(A.s_)}) : (Add(i_, FVal(1.)))), Fn(F_fn_2862, E5618), Fn(F_fn_2863, E5618), Fn(F_fn_2864, E5618), Get(E5618->V[0], A.say_), (Truthy(d_) ? Do(F_html, {Tpl(1267), (Truthy(Get(d_, A.bad_)) ? Do(F_html, {Tpl(1268), Get(d_, A.bad_)}) : (Truthy(Get(d_, A.same_)) ? Do(F_html, {Tpl(1269)}) : (Truthy(LenN(Get(d_, A.diff_))) ? Send(Send(Get(d_, A.diff_), A.slice_, {FVal(0.), FVal(5.)}), A.map_, {Fn(F_fn_2865, E5618)}) : Do(F_html, {Tpl(1271)}))))}) : d_)});
}

/* act, line 4256 */
static FVal F_act_188(const FCall& C)
{
	return Do(F_setUi, {V(A.home_), V(A.home_), Obj({{A.done_, NewArr()}, {A.lit_, Null}, {A.play_, FVal(true)}})});
}

/* act, line 4256 */
static FVal F_act_189(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(P0->V[2], A.current_, FVal(9.));
	Do(F_setUi, {V(A.home_), V(A.home_), Obj({{A.play_, FVal(!Truthy(Get(P0->V[0], A.play_)))}})});
	return FVal();
}

/* line 4256 */
static FVal F_fn_2866(const FCall& C)
{
	FVal T1;
	return (T1 = Send(W.document_, A.getElementById_, {V(A.newRow_)}), IsNil(T1) ? FVal() : Send(T1, A.click_, {}));
}

/* act, line 4256 */
static FVal F_act_190(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Do(F_go, {V(A.items_)});
	Put(Get(P->S_, A.ui_), A.module_, V(A.items_));
	Do(F_redrawAll, {});
	Call(W.setTimeout_, {Fn(F_fn_2866, P0), FVal(60.)});
	return FVal();
}

/* line 4257 */
static FVal F_fn_2868(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	(T1 = GetAt(P->STUDIO_, Get(GetAt(P->KINDS_, Get(P0->V[0], A.kind_)), A.mod_)), IsNil(T1) ? FVal() : (!CanSend(T1, A.reveal_) ? FVal() : Send(T1, A.reveal_, {P0->V[0]})));
	Do(F_go, {Get(P0->V[0], A.kind_), Get(P0->V[0], A.id_), Get(P0->V[0], A.path_)});
	return FVal();
}

/* line 4257 */
static FVal F_fn_2867(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E5627 = NewEnv(P0, 1);
	E5627->V[0] = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1274), i_, Get(GetAt(P->KINDS_, Get(E5627->V[0], A.kind_)), A.mod_), Fn(F_fn_2868, E5627), (Is(Get(E5627->V[0], A.level_), A.error_) ? V(A.bad_) : V(A.warn_)), Do(F_icon, {V(A.alert_), V(A.s_)}), (T1 = Do(F_rec, {Get(E5627->V[0], A.kind_), Get(E5627->V[0], A.id_)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), Get(E5627->V[0], A.msg_)});
}

/* line 4258 */
static FVal F_fn_2870(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return (Truthy(Do(F_rec, {Get(P0->V[0], A.kind_), Get(P0->V[0], A.id_)})) ? Do(F_go, {Get(P0->V[0], A.kind_), Get(P0->V[0], A.id_)}) : (void(Put(P->S_, A.sheet_, Obj({{A.type_, V(A.review_)}}))), Do(F_redrawAll, {})));
}

/* line 4258 */
static FVal F_fn_2869(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E5629 = NewEnv(P0, 1);
	E5629->V[0] = C[0];
	return Do(F_html, {Tpl(1276), (Add(Get(E5629->V[0], A.kind_), Get(E5629->V[0], A.id_))), Get(GetAt(P->KINDS_, Get(E5629->V[0], A.kind_)), A.mod_), Fn(F_fn_2870, E5629), Do(F_icon, {Get(GetAt(P->KINDS_, Get(E5629->V[0], A.kind_)), A.icon_), V(A.s_)}), (T2 = (T1 = Do(F_rec, {Get(E5629->V[0], A.kind_), Get(E5629->V[0], A.id_)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : Get(E5629->V[0], A.id_))});
}

/* Home, line 4246 */
FVal F_Home(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E5594 = NewEnv(nullptr, 8);
	E5594->V[0] = Do(F_homeUi, {});
	E5594->V[1] = Do(F_useRef, {Null});
	E5594->V[2] = Do(F_useRef, {FVal(0.)});
	const FVal Q1 = Do(F_useState, {FVal(0.)});
	const FVal Q2 = AsList(Q1);
	FVal tick_ = ItemAt(Q2, 0);
	E5594->V[3] = ItemAt(Q2, 1);
	FVal stories_ = Do(F_storyList, {});
	FVal can_ = Send(stories_, A.filter_, {Fn(F_fn_2839, E5594)});
	E5594->V[4] = (T1 = Send(can_, A.find_, {Fn(F_fn_2840, E5594)}), Truthy(T1) ? T1 : GetAt(can_, 0.));
	FVal bad_ = Do(F_problems, {});
	FVal changed_ = Do(F_changes, {});
	Do(F_useEffect, {Fn(F_fn_2841, E5594), NewArr()});
	Do(F_useTicker, {Get(E5594->V[0], A.play_), Fn(F_fn_2847, E5594)});
	E5594->V[5] = ((Truthy(Get(E5594->V[0], A.hov_)) && Truthy(Do(F_rec, FArrB().Spread(Send(Get(E5594->V[0], A.hov_), A.split_, {V(K[31])})).List()))) ? Get(E5594->V[0], A.hov_) : Null);
	FVal out_ = (Truthy(E5594->V[5]) ? Do(F_uniq, {Send(Do(F_refsOf, {GetAt(Send(E5594->V[5], A.split_, {V(K[31])}), 0.), Do(F_rec, FArrB().Spread(Send(E5594->V[5], A.split_, {V(K[31])})).List())}), A.map_, {Fn(F_fn_2848, E5594)})}) : NewArr());
	FVal inn_ = (Truthy(E5594->V[5]) ? Do(F_uniq, {Send((T2 = Send(Do(F_usesIndex, {}), A.get_, {E5594->V[5]}), Truthy(T2) ? T2 : NewArr()), A.map_, {Fn(F_fn_2849, E5594)})}) : NewArr());
	E5594->V[6] = (Truthy(E5594->V[5]) ? NewSet(FArrB().Add(E5594->V[5]).Spread(out_).Spread(inn_).End()) : (Truthy(Get(E5594->V[0], A.lit_)) ? NewSet(Get(E5594->V[0], A.lit_)) : Null));
	FVal pairs_ = (Truthy(E5594->V[5]) ? FArrB().Spread(Send(out_, A.map_, {Fn(F_fn_2850, E5594)})).Spread(Send(inn_, A.map_, {Fn(F_fn_2851, E5594)})).End() : (Truthy(Get(E5594->V[0], A.lit_)) ? Send(Send(Get(E5594->V[0], A.lit_), A.slice_, {FVal(1.)}), A.map_, {Fn(F_fn_2852, E5594)}) : Do(F_web, {})));
	Do(F_useEffect, {Fn(F_fn_2853, E5594)});
	if ((Truthy(E5594->V[4]) && (!Same(Get(E5594->V[4], A.id_), Get(E5594->V[0], A.story_)))))
	{
		AssignAll({E5594->V[0], Obj({{A.story_, Get(E5594->V[4], A.id_)}, {A.done_, NewArr()}, {A.lit_, Null}, {A.play_, FVal(false)}})});
	}
	E5594->V[7] = FVal(LenN(Get(E5594->V[0], A.done_)));
	FVal over__ = FVal((!Truthy(E5594->V[4]) || (Ge(E5594->V[7], LenN(Get(E5594->V[4], A.steps_))))));
	FVal none_ = FVal(!Truthy(Send(P->MODULES_, A.some_, {Fn(F_fn_2854, E5594)})));
	return Do(F_html, {Tpl(1262), Fn(F_fn_2856, E5594), P->MapLinks_, E5594->V[1], pairs_, tick_, Send(P->COLUMNS_, A.map_, {Fn(F_fn_2857, E5594)}), Do(F_cx, {V(A.mkey_), (Truthy(E5594->V[5]) ? V(A.on_) : E5594->V[5])}), P->DatabaseCard_, (Truthy(E5594->V[4]) ? Do(F_html, {Tpl(1264), Send(stories_, A.map_, {Fn(F_fn_2858, E5594)}), Get(E5594->V[4], A.title_), Send(Get(E5594->V[4], A.steps_), A.map_, {Fn(F_fn_2861, E5594)}), (Truthy(over__) ? Do(F_btn, {Obj({{A.icon_, V(A.refresh_)}, {A.label_, V(K[5869])}, {A.kind_, V(A.live_)}, {A.id_, V(A.playStory_)}, {A.act_, Fn(F_act_188, E5594)}})}) : Do(F_btn, {Obj({{A.icon_, (Truthy(Get(E5594->V[0], A.play_)) ? V(A.pause_) : V(A.play_))}, {A.label_, (Truthy(Get(E5594->V[0], A.play_)) ? V(A.Pause_) : V(A.Play_))}, {A.kind_, V(A.live_)}, {A.id_, V(A.playStory_)}, {A.act_, Fn(F_act_189, E5594)}})})), ((!Truthy(over__) && !Truthy(Get(E5594->V[0], A.play_))) ? Do(F_btn, {Obj({{A.icon_, V(A.next_)}, {A.label_, V(K[5870])}, {A.id_, V(A.nextStep_)}, {A.act_, P->storyStep_}})}) : FVal(false))}) : Do(F_html, {Tpl(1272), (Truthy(none_) ? V(K[5873]) : V(K[5874])), Do(F_btn, {Obj({{A.icon_, V(A.plus_)}, {A.label_, V(K[5875])}, {A.kind_, V(A.main_)}, {A.id_, V(A.firstItem_)}, {A.act_, Fn(F_act_190, E5594)}})}), (!Truthy(Do(F_isExample, {})) ? Do(F_btn, {Obj({{A.icon_, V(A.db_)}, {A.label_, V(K[5876])}, {A.id_, V(A.homeSample_)}, {A.act_, P->swapToExample_}})}) : FVal(false))})), (Truthy(LenN(bad_)) ? V(K[5877]) : V(K[2260])), (Truthy(LenN(bad_)) ? Do(F_html, {Tpl(1273), FVal(LenN(bad_))}) : V(K[5])), Send(Send(bad_, A.slice_, {FVal(0.), FVal(5.)}), A.map_, {Fn(F_fn_2867, E5594)}), ((LenN(changed_) > 0.) ? Do(F_html, {Tpl(1275), FVal(LenN(changed_)), Send(Send(changed_, A.slice_, {FVal(0.), FVal(6.)}), A.map_, {Fn(F_fn_2869, E5594)})}) : FVal(false))});
}

/* line 4262 */
static FVal F_fn_2871(const FCall& C)
{
	FVal T1;
	const FVal& s_ = C[0];
	return (T1 = Get(s_, A.click_), Truthy(T1) ? T1 : Get(s_, A.shot_));
}

/* at, line 4262 */
static FVal F_at_9(const FCall& C)
{
	const FVal& mod_ = C[0];
	const FVal& row_ = C[1];
	const FVal& shot_ = C[2];
	return Send(FArrB().Add(Obj({{A.click_, (Add(V(K[5883]), mod_))}})).Spread((Truthy(row_) ? Arr({Obj({{A.click_, (Add(V(K[5884]), row_))}})}) : NewArr())).Spread((Truthy(shot_) ? Arr({Obj({{A.wait_, FVal(300.)}, {A.shot_, shot_}})}) : NewArr())).End(), A.filter_, {Fn(F_fn_2871, nullptr)});
}

/* line 4264 */
static FVal F_fn_2872(const FCall& C)
{
	return Obj({{A.click_, V(K[5886])}});
}

/* line 4277 */
static FVal F_fn_2873(const FCall& C)
{
	const FVal& i_ = C[0];
	return Obj({{A.click_, (Add(V(K[5955]), GetAt(GetAt(P->JR_, (Add(i_, FVal(1.)))), 0.)))}});
}

/* reviewSteps, line 4261 */
FVal F_reviewSteps(const FCall& C)
{
	FVal at_ = Fn(F_at_9, nullptr);
	return FArrB().Add(Obj({{A.click_, V(K[5885])}})).Spread(Send(Do(F_range, {FVal(4.)}), A.map_, {Fn(F_fn_2872, nullptr)})).Add(Obj({{A.wait_, FVal(500.)}, {A.shot_, V(K[5887])}})).Spread(Call(at_, {V(A.items_), V(K[5888])})).Add(Obj({{A.click_, V(K[5889])}})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5890])}})).Add(Obj({{A.click_, V(K[5891])}})).Add(Obj({{A.type_, V(K[5892])}, {A.into_, V(K[5891])}, {A.list_, FVal(true)}})).Add(Obj({{A.key_, V(K[5893])}})).Add(Obj({{A.key_, V(K[5894])}})).Add(Obj({{A.click_, V(K[5895])}, {A.shot_, V(K[5896])}})).Add(Obj({{A.click_, V(K[5897])}})).Add(Obj({{A.click_, V(K[5898])}})).Spread(Call(at_, {V(A.attributes_), V(K[5899]), V(K[5900])})).Spread(Call(at_, {V(A.effects_), V(K[1198]), V(K[5901])})).Spread(Call(at_, {V(A.loot_), V(K[5902])})).Add(Obj({{A.click_, V(K[5903])}})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5904])}})).Spread(Call(at_, {V(A.dialogue_), V(K[5905])})).Add(Obj({{A.click_, V(K[5906])}})).Add(Obj({{A.click_, V(K[5907])}})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5908])}})).Spread(Call(at_, {V(A.quests_), V(K[5909])})).Add(Obj({{A.click_, V(K[5910])}})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5911])}})).Spread(Call(at_, {V(A.rules_), V(K[5912])})).Add(Obj({{A.click_, V(K[5913])}})).Add(Obj({{A.click_, V(K[5914])}})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5915])}})).Add(Obj({{A.click_, V(K[5916])}})).Add(Obj({{A.type_, V(K[5917])}, {A.into_, V(K[5918])}})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5919])}})).Add(Obj({{A.click_, V(K[5898])}})).Spread(Call(at_, {V(A.progression_), V(K[5920])})).Add(Obj({{A.click_, V(K[5921])}})).Add(Obj({{A.click_, V(K[5922])}})).Add(Obj({{A.click_, V(K[5923])}})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5924])}})).Spread(Call(at_, {V(A.dynamic_), V(K[5925])})).Add(Obj({{A.click_, V(K[5926])}})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5927])}})).Spread(Call(at_, {V(A.director_), V(K[5928])})).Add(Obj({{A.click_, V(K[5929])}})).Add(Obj({{A.click_, V(K[5930])}})).Add(Obj({{A.click_, V(K[5931])}})).Add(Obj({{A.click_, V(K[5932])}})).Add(Obj({{A.click_, V(K[5933])}})).Add(Obj({{A.click_, V(K[5934])}})).Add(Obj({{A.click_, V(K[5935])}})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5936])}})).Spread(Call(at_, {V(A.interactions_), V(K[5937]), V(K[5938])})).Add(Obj({{A.click_, V(K[5939])}, {A.shot_, V(K[5940])}})).Spread(Call(at_, {V(A.scenarios_), V(K[5941])})).Add(Obj({{A.click_, V(K[5942])}, {A.shot_, V(K[5943])}})).Add(Obj({{A.click_, V(K[5944])}, {A.shot_, V(K[5945])}})).Add(Obj({{A.click_, V(K[5946])}})).Add(Obj({{A.click_, V(K[5947])}})).Add(Obj({{A.click_, V(K[5948])}})).Add(Obj({{A.click_, V(K[5949])}})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5950])}})).Spread(Call(at_, {V(A.simulation_), V(K[5951])})).Add(Obj({{A.click_, V(K[5952])}, {A.shot_, V(K[5953])}})).Add(Obj({{A.click_, V(K[5954])}})).Spread(Send(Do(F_range, {FVal(6.)}), A.map_, {Fn(F_fn_2873, nullptr)})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5956])}})).Add(Obj({{A.click_, V(K[5957])}})).Add(Obj({{A.click_, V(K[5958])}})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5959])}, {A.list_, FVal(true)}})).Add(Obj({{A.click_, V(K[5960])}})).Add(Obj({{A.key_, V(A.Escape_)}})).Add(Obj({{A.click_, V(K[5961])}})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5962])}, {A.list_, FVal(true)}})).Add(Obj({{A.click_, V(K[5897])}})).Add(Obj({{A.click_, V(K[5963])}})).Add(Obj({{A.click_, V(K[5895])}})).Add(Obj({{A.wait_, FVal(300.)}, {A.shot_, V(K[5964])}, {A.list_, FVal(true)}})).Add(Obj({{A.click_, V(K[5897])}})).End();
}

/* line 4185 */
static FVal F_fn_2874(const FCall& C)
{
	FVal T1, T2;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num((T1 = Get(a_, A.sort_), Truthy(T1) ? T1 : FVal(0.))) - Num((T2 = Get(b_, A.sort_), Truthy(T2) ? T2 : FVal(0.)))));
}

/* storyList, line 4185 */
FVal F_storyList(const FCall& C)
{
	return Send(Do(F_all, {V(A.story_)}), A.sort_, {Fn(F_fn_2874, nullptr)});
}

/* line 4186 */
static FVal F_fn_2875(const FCall& C)
{
	const FVal& x_ = C[0];
	return (Add((Add(Get(x_, A.kind_), V(K[31]))), Get(x_, A.id_)));
}

/* shown, line 4186 */
FVal F_shown(const FCall& C)
{
	FVal T1;
	const FVal& s_ = C[0];
	return Send((T1 = Get(s_, A.shows_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_2875, nullptr)});
}

/* line 4199 */
static FVal F_fn_2876(const FCall& C)
{
	const FVal& k_ = C[0];
	const FVal Q1 = Send(k_, A.split_, {V(K[31])});
	const FVal Q2 = AsList(Q1);
	FVal a_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	return FVal(!Truthy(Do(F_rec, {a_, b_})));
}

/* lacks, line 4199 */
FVal F_lacks(const FCall& C)
{
	const FVal& s_ = C[0];
	return Send(Do(F_uniq, {Send(Get(s_, A.steps_), A.flatMap_, {P->shown_})}), A.filter_, {Fn(F_fn_2876, nullptr)});
}

/* homeUi, line 4200 */
FVal F_homeUi(const FCall& C)
{
	return Do(F_uiOf, {V(A.home_), V(A.home_), Obj({{A.story_, Null}, {A.done_, NewArr()}, {A.hov_, Null}, {A.lit_, Null}, {A.play_, FVal(false)}})});
}

/* line 4213 */
static FVal F_fn_2877(const FCall& C)
{
	const FVal& e_ = C[0];
	return Arr({Get(Get(e_, A.dataset_), A.rec_), e_});
}

/* tilesOf, line 4213 */
FVal F_tilesOf(const FCall& C)
{
	const FVal& el_ = C[0];
	FVal t_ = Get(el_, A._tiles_);
	if ((((Truthy(t_) && (Same(Get(t_, A.db_), Get(P->S_, A.db_)))) && (Same(Get(t_, A.base_), Get(P->S_, A.base_)))) && (Same(Get(t_, A.era_), Get(P->D_, A.era_)))))
	{
		return t_;
	}
	return Put(el_, A._tiles_, Obj({{A.db_, Get(P->S_, A.db_)}, {A.base_, Get(P->S_, A.base_)}, {A.era_, Get(P->D_, A.era_)}, {A.lit_, FVal()}, {A.by_, NewMap(Send(FArrB().Spread(Send(el_, A.querySelectorAll_, {V(K[5965])})).End(), A.map_, {Fn(F_fn_2877, nullptr)}))}}));
}

/* line 4242 */
static FVal F_fn_2878(const FCall& C)
{
	return Arr({Get(P->S_, A.db_), Get(P->S_, A.base_), Get(P->D_, A.era_)});
}

/* line 4245 */
static FVal F_fn_2879(const FCall& C)
{
	FVal seen_ = NewSet(FVal());
	FVal o_ = NewArr();
	for (FIter Q1(Do(F_allRefs, {})); Q1.Next();)
	{
		FVal x_ = Q1.Value;
		FVal a_ = (Add((Add(Get(Get(x_, A.from_), A.kind_), V(K[31]))), Get(Get(x_, A.from_), A.id_)));
		FVal b_ = (Add((Add(Get(Get(x_, A.to_), A.kind_), V(K[31]))), Get(Get(x_, A.to_), A.id_)));
		if (((Same(a_, b_)) || Truthy(Send(seen_, A.has_, {(Add(a_, b_))}))))
		{
			continue;
		}
		Send(seen_, A.add_, {(Add(a_, b_))});
		Send(o_, A.push_, {Arr({a_, b_, V(A.rest_)})});
	}
	return ((LenN(o_) > 1200.) ? NewArr() : o_);
}

/* web, line 4245 */
FVal F_web(const FCall& C)
{
	return Do(F_once, {V(A.web_), Fn(F_fn_2879, nullptr)});
}

/* busy, line 4283 */
static FVal F_busy_1(const FCall& C)
{
	FVal T1;
	return (T1 = (Truthy(P->flushQueued_) ? P->flushQueued_ : FVal(Is(Get(P->S_, A.saved_), A.saving_))), Truthy(T1) ? T1 : FVal(!Truthy(Get(P->D_, A.live_))));
}

/* saved, line 4283 */
static FVal F_saved_1(const FCall& C)
{
	return FVal(Is(Get(P->S_, A.saved_), A.saved_));
}

/* files, line 4283 */
static FVal F_files_1(const FCall& C)
{
	return Obj({{K[5966], Do(F_patchText, {})}});
}

/* disk, line 4283 */
static FVal F_disk_1(const FCall& C)
{
	return Null;
}

void Hoist_Overview()
{
	P->talkThrough_ = Fn(F_talkThrough, nullptr);
	P->runStep_ = Fn(F_runStep, nullptr);
	P->worldDiff_ = Fn(F_worldDiff, nullptr);
	P->storyStep_ = Fn(F_storyStep, nullptr);
	P->DatabaseCard_ = Fn(F_DatabaseCard, nullptr);
	P->lightUp_ = Fn(F_lightUp, nullptr);
	P->point_ = Fn(F_point, nullptr);
	P->unpoint_ = Fn(F_unpoint, nullptr);
	P->MapLinks_ = Fn(F_MapLinks, nullptr);
	P->atRest_ = Fn(F_atRest, nullptr);
	P->MapColumn_ = Fn(F_MapColumn, nullptr);
	P->Home_ = Fn(F_Home, nullptr);
	P->reviewSteps_ = Fn(F_reviewSteps, nullptr);
}

#pragma optimize("", off)
void Main_Overview()
{
	{
		P->storyList_ = Fn(F_storyList, nullptr);
		P->shown_ = Fn(F_shown, nullptr);
		P->lacks_ = Fn(F_lacks, nullptr);
		P->homeUi_ = Fn(F_homeUi, nullptr);
		P->tilesOf_ = Fn(F_tilesOf, nullptr);
		P->pointing_ = FVal(0.);
		P->PLAIN_ = NewSet(Arr({V(A.item_), V(A.container_), V(A.attribute_), V(A.set_), V(A.effect_), V(A.use_), V(A.loot_), V(A.recipe_)}));
		Put(P->MapColumn_, A.deps_, Fn(F_fn_2878, nullptr));
		P->COLUMNS_ = Arr({Arr({V(A.items_), V(A.attributes_), V(A.effects_), V(A.loot_)}), Arr({V(A.dialogue_), V(A.quests_), V(A.progression_), V(A.dynamic_)}), Arr({V(A.rules_), V(A.director_), V(A.interactions_), V(A.scenarios_), V(A.simulation_)})});
		P->web_ = Fn(F_web, nullptr);
		Put(W.window_, A.esqlProject_, Freeze(Obj({{A.busy_, Fn(F_busy_1, nullptr)}, {A.saved_, Fn(F_saved_1, nullptr)}, {A.files_, Fn(F_files_1, nullptr)}, {A.disk_, Fn(F_disk_1, nullptr)}})));
		Do(F_boot, {});
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
