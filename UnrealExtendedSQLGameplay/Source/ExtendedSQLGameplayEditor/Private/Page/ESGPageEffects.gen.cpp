// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* ms, line 4646 */
static FVal F_ms_1(const FCall& C)
{
	const FVal& v_ = C[0];
	return FVal(JsRound((Num(v_) * 1000.)));
}

/* line 4648 */
static FVal F_fn_1396(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& L_ = C[0];
	return FVal((!Same(Get(L_, A.effect_), P0->V[0])));
}

/* line 4648 */
static FVal F_fn_1397(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& g_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.id_, (Add(V(A.g_), i_))}, {A.effect_, g_}, {A.source_, P0->V[8]}, {A.level_, FVal(1.)}});
}

/* line 4649 */
static FVal F_fn_1398(const FCall& C)
{
	const FVal& c_ = C[0];
	return Get(c_, A.attribute_);
}

/* line 4649 */
static FVal F_fn_1399(const FCall& C)
{
	const FVal& c_ = C[0];
	return Get(c_, A.attribute_);
}

/* line 4649 */
static FVal F_fn_1400(const FCall& C)
{
	FVal T1;
	const FVal& c_ = C[0];
	return (T1 = Do(F_rec, {V(A.attribute_), Get(c_, A.attribute_)}), IsNil(T1) ? FVal() : Get(T1, A.absorbed_by_));
}

/* line 4649 */
static FVal F_fn_1401(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& s_ = C[0];
	return (T1 = (Truthy(s_) ? Get(Do(F_attrOf, {P0->V[5], P0->V[8], s_}), A.held_) : s_), Truthy(T1) ? ((Gt(Get(Do(F_attrOf, {P0->V[5], P0->V[8], s_}), A.value_), 0.)) ? FVal(true) : FVal(LenN(P0->V[2]))) : T1);
}

/* line 4649 */
static FVal F_fn_1402(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return Get(Do(F_attrOf, {P0->V[5], P0->V[8], a_}), A.held_);
}

/* line 4649 */
static FVal F_fn_1403(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return Arr({a_, Arr({Arr({FVal(0.), Get(Do(F_attrOf, {P0->V[5], P0->V[8], a_}), A.value_)})})});
}

/* mark, line 4650 */
static FVal F_mark_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	for (FIter Q1(P0->V[18]); Q1.Next();)
	{
		FVal a_ = Q1.Value;
		FVal v_ = Get(Do(F_attrOf, {P0->V[5], P0->V[8], a_}), A.value_);
		FVal s_ = GetAt(P0->V[19], a_);
		FVal last_ = GetAt(s_, (LenN(s_) - 1.));
		if ((!Same(GetAt(last_, 1.), v_)))
		{
			Send(s_, A.push_, {Arr({FVal((Num(t_) / 1000.)), GetAt(last_, 1.)}), Arr({FVal((Num(t_) / 1000.)), v_})});
		}
	}
	return FVal();
}

/* put, line 4652 */
static FVal F_put_10(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	Put(GetAt(Get(P0->V[5], A.owners_), P0->V[8]), A.live_, FArrB().Spread(Get(GetAt(Get(P0->V[5], A.owners_), P0->V[8]), A.live_)).Add(Obj({{A.id_, (Add(V(A.m_), Get(m_, A.seq_)))}, {A.effect_, P0->V[0]}, {A.source_, Get(m_, A.source_)}, {A.level_, Get(m_, A.level_)}, {A.stacks_, FVal(1.)}})).End());
	return FVal();
}

/* line 4652 */
static FVal F_fn_1404(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& L_ = C[0];
	return FVal((!Same(Get(L_, A.id_), (Add(V(A.m_), Get(P0->V[0], A.seq_))))));
}

/* take, line 4652 */
static FVal F_take_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3363 = NewEnv(P0, 1);
	E3363->V[0] = C[0];
	(T1 = GetAt(Get(P0->V[5], A.owners_), P0->V[8]), Put(T1, A.live_, Send(Get(GetAt(Get(P0->V[5], A.owners_), P0->V[8]), A.live_), A.filter_, {Fn(F_fn_1404, E3363)})));
	return FVal();
}

/* follow, line 4653 */
static FVal F_follow_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& on_ = C[0];
	const FVal& t_ = C[1];
	const FVal& m_ = C[2];
	for (FIter Q1((T1 = Get(P0->V[4], A.starts_), Truthy(T1) ? T1 : NewArr())); Q1.Next();)
	{
		FVal s_ = Q1.Value;
		{
			if (((Same(Get(s_, A.on_), on_)) || (Is(Get(s_, A.on_), A.ended_) && (Is(on_, A.over_) || Is(on_, A.removed_)))))
			{
				FVal f_ = Do(F_rec, {V(A.effect_), Get(s_, A.effect_)});
				Send(P0->V[11], A.push_, {Obj({{A.t_, t_}, {A.type_, V(A.start_)}, {A.effect_, Get(s_, A.effect_)}, {A.who_, ((Is(Get(s_, A.whom_), A.striker_) || Is(Get(s_, A.whom_), A.source_)) ? Get(m_, A.source_) : P0->V[8])}})});
				if (((Truthy(f_) && Is(Get(f_, A.lifetime_), A.timed_)) && !Is(Get(s_, A.whom_), A.striker_)))
				{
					FVal b_ = (Add(t_, Call(P0->V[9], {(IsType(Get(f_, A.seconds_), A.number_) ? Get(f_, A.seconds_) : FVal(5.))})));
					FVal L_ = Obj({{A.id_, (Add(V(A.f_), FVal(Step(P0->V[22], 1, true))))}, {A.effect_, Get(s_, A.effect_)}, {A.source_, P0->V[8]}, {A.level_, FVal(1.)}});
					Put(GetAt(Get(P0->V[5], A.owners_), P0->V[8]), A.live_, FArrB().Spread(Get(GetAt(Get(P0->V[5], A.owners_), P0->V[8]), A.live_)).Add(L_).End());
					Send(P0->V[13], A.push_, {Obj({{A.effect_, Get(s_, A.effect_)}, {A.a_, t_}, {A.b_, b_}, {A.L_, L_}})});
				}
			}
		}
	}
	return FVal();
}

/* line 4655 */
static FVal F_fn_1406(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& k_ = C[0];
	return (T1 = Get(P1->V[4], A.tags_), IsNil(T1) ? FVal() : Send(T1, A.includes_, {k_}));
}

/* line 4654 */
static FVal F_fn_1405(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15;
	const FVal& c_ = C[0];
	const FVal& i_ = C[1];
	FVal now_ = Do(F_attrOf, {P1->V[5], P1->V[8], Get(c_, A.attribute_)});
	if (!Truthy(Get(now_, A.held_)))
	{
		return FVal();
	}
	FVal by_ = Do(F_amountOf, {Get(c_, A.amount_), Obj({{A.w_, P1->V[5]}, {A.target_, P1->V[8]}, {A.source_, Get(P0->V[0], A.source_)}, {A.level_, Get(P0->V[0], A.level_)}, {A.stacks_, (T2 = (T1 = GetAt(P1->V[23], Get(P0->V[0], A.key_)), IsNil(T1) ? FVal() : FVal(LenN(T1))), Truthy(T2) ? T2 : FVal(1.))}, {A.inputs_, (T3 = Get(P0->V[0], A.inputs_), Truthy(T3) ? T3 : Obj({{A.power_, FVal(25.)}, {A.damage_, FVal(4.)}}))}, {A.rng_, P1->V[10]}})});
	FVal want_ = by_;
	double guarded_ = 0.;
	if ((Lt(by_, 0.)))
	{
		for (FIter Q1(Get(GetAt(Get(P1->V[5], A.owners_), P1->V[8]), A.live_)); Q1.Next();)
		{
			FVal L_ = Q1.Value;
			FVal g_ = Do(F_rec, {V(A.effect_), Get(L_, A.effect_)});
			for (FIter Q2((T5 = (T4 = g_, IsNil(T4) ? FVal() : Get(T4, A.alters_)), Truthy(T5) ? T5 : NewArr())); Q2.Next();)
			{
				FVal al_ = Q2.Value;
				if (((!Same(Get(al_, A.attribute_), Get(c_, A.attribute_))) || !Is((T6 = Get(al_, A.on_), Truthy(T6) ? T6 : V(A.loss_)), A.loss_)))
				{
					continue;
				}
				FVal tags_ = (T7 = Get(al_, A.from_), IsNil(T7) ? FVal() : (T8 = Get(T7, A.tags_), IsNil(T8) ? FVal() : Get(T8, A.any_)));
				FVal not_ = (T9 = Get(al_, A.from_), IsNil(T9) ? FVal() : (T10 = Get(T9, A.not_), IsNil(T10) ? FVal() : Get(T10, A.effects_)));
				if (((Truthy(tags_) && !Truthy(Send(tags_, A.some_, {Fn(F_fn_1406, P0)}))) || Truthy((T11 = not_, IsNil(T11) ? FVal() : Send(T11, A.includes_, {P1->V[0]})))))
				{
					continue;
				}
				double hit_ = (-Num(by_));
				FVal v_ = FVal((!IsNil(Get(al_, A.times_)) ? (hit_ * Num(Do(F_amountOf, {Get(al_, A.times_), Obj({{A.w_, P1->V[5]}, {A.target_, P1->V[8]}, {A.source_, Get(P0->V[0], A.source_)}, {A.hit_, FVal(hit_)}})}))) : hit_));
				if (!IsNil(Get(al_, A.plus_)))
				{
					(v_ = (T12 = v_, Add(T12, Do(F_amountOf, {Get(al_, A.plus_), Obj({{A.w_, P1->V[5]}, {A.target_, P1->V[8]}, {A.source_, Get(P0->V[0], A.source_)}, {A.hit_, FVal(hit_)}})}))));
				}
				(v_ = FVal(JsMax({0., Num(v_)})));
				(guarded_ += (hit_ - Num(v_)));
				(by_ = FVal((-Num(v_))));
				for (FIter Q3((T13 = Get(g_, A.starts_), Truthy(T13) ? T13 : NewArr())); Q3.Next();)
				{
					FVal s_ = Q3.Value;
					{
						if (Is(Get(s_, A.on_), A.altered_))
						{
							Send(P1->V[11], A.push_, {Obj({{A.t_, P0->V[1]}, {A.type_, V(A.start_)}, {A.effect_, Get(s_, A.effect_)}, {A.who_, Get(P0->V[0], A.source_)}, {A.by_, Get(L_, A.effect_)}, {A.amount_, Do(F_amountOf, {(T14 = Get(s_, A.inputs_), IsNil(T14) ? FVal() : Get(T14, A.damage_)), Obj({{A.hit_, FVal(hit_)}})})}})});
						}
					}
				}
			}
		}
	}
	FVal r_ = Do(F_changeAttr, {P1->V[5], P1->V[8], Get(c_, A.attribute_), by_, Obj({{A.not_below_, Get(c_, A.not_below_)}})});
	Send(P1->V[11], A.push_, {Obj({{A.t_, P0->V[1]}, {A.type_, V(A.tick_)}, {A.m_, Get(P0->V[0], A.seq_)}, {A.source_, Get(P0->V[0], A.source_)}, {A.a_, Get(c_, A.attribute_)}, {A.want_, want_}, {A.by_, (Truthy(Get(r_, A.ok_)) ? Get(r_, A.delta_) : FVal(0.))}, {A.guarded_, Do(F_tidy, {FVal(guarded_)})}, {A.soaked_, (T15 = Get(r_, A.soaked_), Truthy(T15) ? T15 : FVal(0.))}, {A.ord_, P0->V[2]}, {A.i_, i_}})});
	return FVal();
}

/* strike, line 4654 */
static FVal F_strike_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E3369 = NewEnv(P0, 3);
	E3369->V[0] = C[0];
	E3369->V[1] = C[1];
	E3369->V[2] = C[2];
	Send((T1 = Get(P0->V[4], A.on_tick_), Truthy(T1) ? T1 : NewArr()), A.forEach_, {Fn(F_fn_1405, E3369)});
	for (FIter Q1((T2 = Get(P0->V[4], A.shows_), Truthy(T2) ? T2 : NewArr())); Q1.Next();)
	{
		FVal s_ = Q1.Value;
		{
			if (Is(Get(s_, A.on_), A.ticked_))
			{
				Send(P0->V[14], A.push_, {Obj({{A.cue_, Get(s_, A.cue_)}, {A.a_, E3369->V[1]}, {A.b_, E3369->V[1]}})});
			}
		}
	}
	Call(P0->V[20], {E3369->V[1]});
	Call(P0->V[26], {V(A.ticked_), E3369->V[1], E3369->V[0]});
	return FVal();
}

/* line 4657 */
static FVal F_fn_1407(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((!Same(x_, P0->V[0])));
}

/* line 4657 */
static FVal F_fn_1408(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((!Same(x_, P0->V[0])));
}

/* leave, line 4657 */
static FVal F_leave_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E3378 = NewEnv(P0, 1);
	E3378->V[0] = C[0];
	const FVal& t_ = C[1];
	const FVal& why_ = C[2];
	(P0->V[21] = Send(P0->V[21], A.filter_, {Fn(F_fn_1407, E3378)}));
	(T1 = Get(E3378->V[0], A.key_), Put(P0->V[23], T1, Send((T2 = GetAt(P0->V[23], Get(E3378->V[0], A.key_)), Truthy(T2) ? T2 : NewArr()), A.filter_, {Fn(F_fn_1408, E3378)})));
	Call(P0->V[25], {E3378->V[0]});
	Put(Get(E3378->V[0], A.bar_), A.b_, t_);
	Put(Get(E3378->V[0], A.bar_), A.why_, why_);
	Call(P0->V[20], {t_});
	Send(P0->V[11], A.push_, {Obj({{A.t_, t_}, {A.type_, (Is(why_, A.over_) ? V(A.over_) : V(A.removed_))}, {A.m_, Get(E3378->V[0], A.seq_)}, {A.source_, Get(E3378->V[0], A.source_)}})});
	if (!Is(why_, A.pushed_))
	{
		Call(P0->V[26], {(Is(why_, A.over_) ? V(A.over_) : V(A.removed_)), t_, E3378->V[0]});
	}
	return FVal();
}

/* add, line 4661 */
static FVal F_add_13(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	FVal m_ = Obj({{A.seq_, FVal(Step(P1->V[22], 1, true))}, {A.key_, P0->V[2]}, {A.source_, Get(P0->V[0], A.source_)}, {A.level_, (T1 = Get(P0->V[0], A.level_), Truthy(T1) ? T1 : P1->V[3])}, {A.from_, P0->V[1]}, {A.ends_, (IsNil(P1->V[15]) ? Null : ((!Is(Get(P1->V[6], A.time_), A.each_) && Truthy(LenN(P0->V[3]))) ? Get(GetAt(P0->V[3], 0.), A.ends_) : (Add(P0->V[1], P1->V[15]))))}, {A.next_, (Truthy(P1->V[16]) ? (((Is(Get(P1->V[6], A.rhythm_), A.own_) || Is(Get(P1->V[6], A.time_), A.each_)) || !Truthy(LenN(P0->V[3]))) ? (Add(P0->V[1], P1->V[16])) : Get(GetAt(P0->V[3], 0.), A.next_)) : Null)}, {A.ord_, FVal(0.)}});
	Put(m_, A.bar_, Obj({{A.id_, Get(m_, A.seq_)}, {A.source_, Get(P0->V[0], A.source_)}, {A.a_, P0->V[1]}, {A.b_, Null}, {A.ticks_, NewArr()}}));
	Send(P1->V[12], A.push_, {Get(m_, A.bar_)});
	Send(P0->V[3], A.push_, {m_});
	Send(P1->V[21], A.push_, {m_});
	Call(P1->V[24], {m_});
	Send(P1->V[11], A.push_, {Obj({{A.t_, P0->V[1]}, {A.type_, V(A.applied_)}, {A.m_, Get(m_, A.seq_)}, {A.source_, Get(P0->V[0], A.source_)}})});
	Call(P1->V[20], {P0->V[1]});
	if (Truthy(Get(P1->V[4], A.at_once_)))
	{
		Call(P1->V[27], {m_, P0->V[1], FVal(0.)});
	}
	Call(P1->V[26], {V(A.applied_), P0->V[1], m_});
	return m_;
}

/* renew, line 4662 */
static FVal F_renew_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	for (FIter Q1(P0->V[3]); Q1.Next();)
	{
		FVal m_ = Q1.Value;
		if ((!IsNil(P1->V[15]) && !IsNil(Get(m_, A.ends_))))
		{
			Put(m_, A.ends_, (Is(P0->V[4], A.keep_) ? Get(m_, A.ends_) : (Is(P0->V[4], A.extend_) ? FVal(JsMin({Num((Add(P0->V[1], Call(P1->V[9], {(T1 = Get(P1->V[6], A.extend_to_), IsNil(T1) ? P1->V[1] : T1)})))), Num((Add(Get(m_, A.ends_), P1->V[15])))})) : (Add(P0->V[1], P1->V[15])))));
		}
		if ((Truthy(P1->V[16]) && Is(Get(P1->V[6], A.rhythm_), A.again_)))
		{
			Put(m_, A.next_, (Add(P0->V[1], P1->V[16])));
		}
	}
	return FVal();
}

/* admit, line 4658 */
static FVal F_admit_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E3381 = NewEnv(P0, 5);
	E3381->V[0] = C[0];
	E3381->V[1] = C[1];
	E3381->V[2] = (!Truthy(Get(P0->V[6], A.by_)) ? (Add(V(A.x_), FVal(Step(P0->V[22], 1, true)))) : (Is(Get(P0->V[6], A.by_), A.target_) ? V(A.t_) : (Add(V(A.s_), Get(E3381->V[0], A.source_)))));
	E3381->V[3] = (T1 = P0->V[23], T2 = E3381->V[2], T3 = Get(T1, T2), Truthy(T3) ? T3 : Put(T1, T2, NewArr()));
	E3381->V[4] = (T4 = Get(P0->V[6], A.again_), Truthy(T4) ? T4 : (Is(Get(P0->V[6], A.time_), A.each_) ? V(A.keep_) : V(A.restart_)));
	if (Truthy(P0->V[7]))
	{
		Call(P0->V[27], {Obj({{A.seq_, FVal(Step(P0->V[22], 1, true))}, {A.source_, Get(E3381->V[0], A.source_)}, {A.level_, (T5 = Get(E3381->V[0], A.level_), Truthy(T5) ? T5 : P0->V[3])}, {A.key_, E3381->V[2]}}), E3381->V[1], FVal(0.)});
		Send(P0->V[11], A.push_, {Obj({{A.t_, E3381->V[1]}, {A.type_, V(A.applied_)}, {A.source_, Get(E3381->V[0], A.source_)}})});
		return FVal();
	}
	FVal add_ = Fn(F_add_13, E3381);
	FVal renew_ = Fn(F_renew_1, E3381);
	if ((Lt(LenN(E3381->V[3]), P0->V[17])))
	{
		Call(add_, {});
		if (((Truthy(Get(P0->V[6], A.by_)) && !Is(Get(P0->V[6], A.time_), A.each_)) && (LenN(E3381->V[3]) > 1.)))
		{
			Call(renew_, {});
		}
		return FVal();
	}
	if (Is(Get(P0->V[6], A.full_), A.refuse_))
	{
		return Send(P0->V[11], A.push_, {Obj({{A.t_, E3381->V[1]}, {A.type_, V(A.refused_)}, {A.source_, Get(E3381->V[0], A.source_)}})});
	}
	if (Is(Get(P0->V[6], A.full_), A.replace_))
	{
		Call(P0->V[28], {GetAt(E3381->V[3], 0.), E3381->V[1], V(A.pushed_)});
		Call(add_, {});
		return FVal();
	}
	if (Is(Get(P0->V[6], A.full_), A.clear_))
	{
		for (FIter Q1(FArrB().Spread(E3381->V[3]).End()); Q1.Next();)
		{
			FVal m_ = Q1.Value;
			{
				Call(P0->V[28], {m_, E3381->V[1], V(A.removed_)});
			}
		}
		return FVal();
	}
	Call(renew_, {});
	Send(P0->V[11], A.push_, {Obj({{A.t_, E3381->V[1]}, {A.type_, V(A.refreshed_)}, {A.source_, Get(E3381->V[0], A.source_)}})});
	return FVal();
}

/* line 4669 */
static FVal F_fn_1409(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return FObjB().Spread(a_).Set(A.t_, Call(P0->V[9], {Get(a_, A.at_)})).End();
}

/* line 4669 */
static FVal F_fn_1410(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(Get(a_, A.t_)) - Num(Get(b_, A.t_))));
}

/* line 4671 */
static FVal F_fn_1411(const FCall& C)
{
	FVal T1, T2;
	const FVal& m_ = C[0];
	return FVal(JsMin({Num((T1 = Get(m_, A.ends_), IsNil(T1) ? FVal(Endless) : T1)), Num((T2 = Get(m_, A.next_), IsNil(T2) ? FVal(Endless) : T2))}));
}

/* line 4671 */
static FVal F_fn_1412(const FCall& C)
{
	const FVal& f_ = C[0];
	return FVal(!Truthy(Get(f_, A.gone_)));
}

/* line 4671 */
static FVal F_fn_1413(const FCall& C)
{
	const FVal& f_ = C[0];
	return Get(f_, A.b_);
}

/* line 4674 */
static FVal F_fn_1414(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	FVal G_ = GetAt(P0->V[23], Get(m_, A.key_));
	return FVal((Same(GetAt(G_, ((Is(Get(P0->V[6], A.numbers_), A.newest_) || Is(Get(P0->V[6], A.numbers_), A.strongest_)) ? (LenN(G_) - 1.) : 0.)), m_)));
}

/* line 4674 */
static FVal F_fn_1415(const FCall& C)
{
	return FVal(true);
}

/* line 4677 */
static FVal F_fn_1416(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& L_ = C[0];
	return FVal(((!Same(L_, Get(P0->V[0], A.L_))) && (!Same(Get(L_, A.id_), Get(Get(P0->V[0], A.L_), A.id_)))));
}

/* line 4680 */
static FVal F_fn_1417(const FCall& C)
{
	const FVal& x_ = C[0];
	const FVal& y_ = C[1];
	return FVal((Num(Get(x_, A.a_)) - Num(Get(y_, A.a_))));
}

/* line 4681 */
static FVal F_fn_1418(const FCall& C)
{
	const FVal& b_ = C[0];
	return Get(b_, A.a_);
}

/* line 4681 */
static FVal F_fn_1419(const FCall& C)
{
	const FVal& b_ = C[0];
	return Get(b_, A.b_);
}

/* simEffect, line 4645 */
FVal F_simEffect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15;
	FEnvPtr E3349 = NewEnv(nullptr, 29);
	E3349->V[0] = C[0];
	const FVal Q1 = C[1];
	FVal target_ = Get(Q1, A.target_);
	FVal apps_ = Get(Q1, A.apps_);
	E3349->V[1] = Get(Q1, A.until_);
	if (IsUndef(E3349->V[1])) E3349->V[1] = FVal(12.);
	E3349->V[2] = Get(Q1, A.guards_);
	if (IsUndef(E3349->V[2])) E3349->V[2] = NewArr();
	E3349->V[3] = Get(Q1, A.level_);
	if (IsUndef(E3349->V[3])) E3349->V[3] = FVal(1.);
	E3349->V[4] = Do(F_rec, {V(A.effect_), E3349->V[0]});
	E3349->V[5] = Do(F_clone, {Get(P->S_, A.world_)});
	E3349->V[6] = (T1 = Get(E3349->V[4], A.stacking_), Truthy(T1) ? T1 : NewObj());
	E3349->V[7] = FVal((Is(Get(E3349->V[4], A.lifetime_), A.instant_) || !Truthy(Get(E3349->V[4], A.lifetime_))));
	E3349->V[8] = target_;
	E3349->V[9] = Fn(F_ms_1, E3349);
	FVal end_ = Call(E3349->V[9], {E3349->V[1]});
	E3349->V[10] = Do(F_stream, {FVal(7.)});
	E3349->V[11] = NewArr();
	E3349->V[12] = NewArr();
	E3349->V[13] = NewArr();
	FVal labels_ = NewArr();
	E3349->V[14] = NewArr();
	E3349->V[15] = (Is(Get(E3349->V[4], A.lifetime_), A.timed_) ? Call(E3349->V[9], {Do(F_amountOf, {Get(E3349->V[4], A.seconds_), Obj({{A.w_, E3349->V[5]}, {A.target_, E3349->V[8]}, {A.level_, E3349->V[3]}})})}) : Null);
	E3349->V[16] = (Truthy(Get(E3349->V[4], A.period_)) ? Call(E3349->V[9], {Do(F_amountOf, {Get(E3349->V[4], A.period_), Obj({{A.w_, E3349->V[5]}, {A.target_, E3349->V[8]}, {A.level_, E3349->V[3]}})})}) : Null);
	E3349->V[17] = (Truthy(Get(E3349->V[6], A.by_)) ? (T2 = Get(E3349->V[6], A.max_), Truthy(T2) ? T2 : FVal(1.)) : FVal(Endless));
	(T3 = GetAt(Get(E3349->V[5], A.owners_), E3349->V[8]), Put(T3, A.live_, FArrB().Spread(Send((T4 = Get(GetAt(Get(E3349->V[5], A.owners_), E3349->V[8]), A.live_), Truthy(T4) ? T4 : NewArr()), A.filter_, {Fn(F_fn_1396, E3349)})).Spread(Send(E3349->V[2], A.map_, {Fn(F_fn_1397, E3349)})).End()));
	E3349->V[18] = Send(Do(F_uniq, {FArrB().Spread(Send((T5 = Get(E3349->V[4], A.on_tick_), Truthy(T5) ? T5 : NewArr()), A.map_, {Fn(F_fn_1398, E3349)})).Spread(Send((T6 = Get(E3349->V[4], A.while_active_), Truthy(T6) ? T6 : NewArr()), A.map_, {Fn(F_fn_1399, E3349)})).Spread(Send(Send((T7 = Get(E3349->V[4], A.on_tick_), Truthy(T7) ? T7 : NewArr()), A.map_, {Fn(F_fn_1400, E3349)}), A.filter_, {Fn(F_fn_1401, E3349)})).End()}), A.filter_, {Fn(F_fn_1402, E3349)});
	E3349->V[19] = FromEntries(Send(E3349->V[18], A.map_, {Fn(F_fn_1403, E3349)}));
	E3349->V[20] = Fn(F_mark_1, E3349);
	E3349->V[21] = NewArr();
	E3349->V[22] = FVal(0.);
	E3349->V[23] = NewObj();
	E3349->V[24] = Fn(F_put_10, E3349);
	E3349->V[25] = Fn(F_take_2, E3349);
	E3349->V[26] = Fn(F_follow_3, E3349);
	E3349->V[27] = Fn(F_strike_2, E3349);
	E3349->V[28] = Fn(F_leave_1, E3349);
	FVal admit_ = Fn(F_admit_1, E3349);
	FVal q_ = Send(Send(FArrB().Spread(apps_).End(), A.map_, {Fn(F_fn_1409, E3349)}), A.sort_, {Fn(F_fn_1410, E3349)});
	double guard_ = 0.;
	while (((guard_++) < 900.))
	{
		double t_ = JsMinOf(FArrB().Add((T9 = (T8 = GetAt(q_, FVal(0.)), IsNil(T8) ? FVal() : Get(T8, A.t_)), IsNil(T9) ? FVal(Endless) : T9)).Spread(Send(E3349->V[21], A.map_, {Fn(F_fn_1411, E3349)})).Spread(Send(Send(E3349->V[13], A.filter_, {Fn(F_fn_1412, E3349)}), A.map_, {Fn(F_fn_1413, E3349)})).List());
		if ((Gt(t_, end_)))
		{
			break;
		}
		while ((Same((T10 = GetAt(q_, FVal(0.)), IsNil(T10) ? FVal() : Get(T10, A.t_)), FVal(t_))))
		{
			Call(admit_, {Send(q_, A.shift_, {}), FVal(t_)});
		}
		FVal first_ = FVal(!Is(Get(E3349->V[4], A.final_tick_), A.tick_first_));
		if (Truthy(first_))
		{
			for (FIter Q2(FArrB().Spread(E3349->V[21]).End()); Q2.Next();)
			{
				FVal m_ = Q2.Value;
				{
					if ((Same(Get(m_, A.ends_), FVal(t_))))
					{
						Call(E3349->V[28], {m_, FVal(t_), V(A.over_)});
					}
				}
			}
		}
		FVal reps_ = (((Truthy(Get(E3349->V[6], A.by_)) && Truthy(Get(E3349->V[6], A.numbers_))) && !Is(Get(E3349->V[6], A.numbers_), A.each_)) ? Fn(F_fn_1414, E3349) : Fn(F_fn_1415, E3349));
		for (FIter Q3(FArrB().Spread(E3349->V[21]).End()); Q3.Next();)
		{
			FVal m_ = Q3.Value;
			{
				if (((Same(Get(m_, A.next_), FVal(t_))) && (IsNil(Get(m_, A.ends_)) || (Le(t_, Get(m_, A.ends_))))))
				{
					(StepAt(m_, A.ord_, 1, false));
					Put(m_, A.next_, (Add(FVal(t_), E3349->V[16])));
					Send(Get(Get(m_, A.bar_), A.ticks_), A.push_, {FVal(t_)});
					if (Truthy(Call(reps_, {m_})))
					{
						Call(E3349->V[27], {m_, FVal(t_), Get(m_, A.ord_)});
					}
				}
			}
		}
		for (FIter Q4(FArrB().Spread(E3349->V[21]).End()); Q4.Next();)
		{
			FVal m_ = Q4.Value;
			{
				if ((Same(Get(m_, A.ends_), FVal(t_))))
				{
					Call(E3349->V[28], {m_, FVal(t_), V(A.over_)});
				}
			}
		}
		for (FIter Q5(E3349->V[13]); Q5.Next();)
		{
			FEnvPtr E3403 = NewEnv(E3349, 1);
			E3403->V[0] = Q5.Value;
			{
				if ((!Truthy(Get(E3403->V[0], A.gone_)) && (Same(Get(E3403->V[0], A.b_), FVal(t_)))))
				{
					Put(E3403->V[0], A.gone_, FVal(true));
					(T11 = GetAt(Get(E3349->V[5], A.owners_), E3349->V[8]), Put(T11, A.live_, Send(Get(GetAt(Get(E3349->V[5], A.owners_), E3349->V[8]), A.live_), A.filter_, {Fn(F_fn_1416, E3403)})));
					Call(E3349->V[20], {FVal(t_)});
				}
			}
		}
	}
	for (FIter Q6(E3349->V[12]); Q6.Next();)
	{
		FVal b_ = Q6.Value;
		{
			if (IsNil(Get(b_, A.b_)))
			{
				Put(b_, A.b_, end_);
				Put(b_, A.open_, FVal(true));
			}
		}
	}
	for (FIter Q7((T12 = Get(E3349->V[4], A.gives_), Truthy(T12) ? T12 : NewArr())); Q7.Next();)
	{
		FVal g_ = Q7.Value;
		{
			if (Truthy(Get(g_, A.label_)))
			{
				FVal cur_ = Null;
				for (FIter Q8(Send(FArrB().Spread(E3349->V[12]).End(), A.sort_, {Fn(F_fn_1417, E3349)})); Q8.Next();)
				{
					FVal b_ = Q8.Value;
					if ((Truthy(cur_) && (Le(Get(b_, A.a_), Get(cur_, A.b_)))))
					{
						(T13 = cur_, Put(T13, A.b_, FVal(JsMax({Num(Get(cur_, A.b_)), Num(Get(b_, A.b_))}))));
					}
					else
					{
						Send(labels_, A.push_, {(cur_ = Obj({{A.label_, Get(g_, A.label_)}, {A.a_, Get(b_, A.a_)}, {A.b_, Get(b_, A.b_)}}))});
					}
				}
			}
		}
	}
	for (FIter Q9((T14 = Get(E3349->V[4], A.shows_), Truthy(T14) ? T14 : NewArr())); Q9.Next();)
	{
		FVal s_ = Q9.Value;
		{
			if (Truthy(Get(s_, A.lasts_)))
			{
				for (FIter Q10((Truthy(LenN(labels_)) ? labels_ : (Truthy(LenN(E3349->V[12])) ? Arr({Obj({{A.a_, FVal(JsMinOf(FArrB().Spread(Send(E3349->V[12], A.map_, {Fn(F_fn_1418, E3349)})).List()))}, {A.b_, FVal(JsMaxOf(FArrB().Spread(Send(E3349->V[12], A.map_, {Fn(F_fn_1419, E3349)})).List()))}})}) : NewArr()))); Q10.Next();)
				{
					FVal L_ = Q10.Value;
					{
						Send(E3349->V[14], A.push_, {Obj({{A.cue_, Get(s_, A.cue_)}, {A.a_, Get(L_, A.a_)}, {A.b_, Get(L_, A.b_)}})});
					}
				}
			}
		}
	}
	for (FIter Q11(E3349->V[18]); Q11.Next();)
	{
		FVal a_ = Q11.Value;
		{
			(T15 = GetAt(E3349->V[19], a_), Send(T15, A.push_, {Arr({E3349->V[1], Get(Do(F_attrOf, {E3349->V[5], E3349->V[8], a_}), A.value_)})}));
		}
	}
	return Obj({{A.log_, E3349->V[11]}, {A.bars_, E3349->V[12]}, {A.series_, E3349->V[19]}, {A.labels_, labels_}, {A.cues_, E3349->V[14]}, {A.extra_, E3349->V[13]}, {A.w_, E3349->V[5]}});
}

/* act, line 4692 */
static FVal F_act_91(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return ((!Same(P0->V[0], P1->V[1])) ? Call(P1->V[0], {Call(P0->V[1], {})}) : FVal(false));
}

/* line 4692 */
static FVal F_fn_1421(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3430 = NewEnv(P0, 2);
	const FVal Q1 = AsList(C[0]);
	E3430->V[0] = ItemAt(Q1, 0);
	const FVal Q2 = AsList(ItemAt(Q1, 1));
	FVal t_ = ItemAt(Q2, 0);
	FVal ic_ = ItemAt(Q2, 1);
	E3430->V[1] = ItemAt(Q2, 2);
	return Obj({{A.label_, t_}, {A.icon_, ic_}, {A.on_, FVal((Same(E3430->V[0], P0->V[1])))}, {A.act_, Fn(F_act_91, E3430)}});
}

/* line 4692 */
static FVal F_fn_1420(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Send(Entries(P->AMOUNTS_), A.map_, {Fn(F_fn_1421, P0)})});
}

/* line 4693 */
static FVal F_fn_1422(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	return Call(P1->V[0], {FObjB().Spread(P1->V[2]).SetAt(P0->V[0], x_).End()});
}

/* num, line 4693 */
static FVal F_num_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E3432 = NewEnv(P0, 1);
	E3432->V[0] = C[0];
	const FVal& l_ = C[1];
	const FVal& o_ = C[2];
	return Do(F_html, {Tpl(595), P->SayNum_, (T2 = (T1 = GetAt(P0->V[2], E3432->V[0]), IsNil(T1) ? o_ : T1), IsNil(T2) ? FVal(0.) : T2), l_, Fn(F_fn_1422, E3432)});
}

/* line 4694 */
static FVal F_fn_1423(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Call(P0->V[0], {FObjB().Spread(P0->V[2]).Set(A.attribute_, x_).End()});
}

/* act, line 4694 */
static FVal F_act_92(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[0], {FObjB().Spread(P1->V[2]).Set(A.read_, (Is(P0->V[0], A.value_) ? FVal() : P0->V[0])).End()});
}

/* line 4694 */
static FVal F_fn_1425(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3436 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E3436->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Obj({{A.label_, t_}, {A.on_, FVal((Same((T1 = Get(P0->V[2], A.read_), Truthy(T1) ? T1 : V(A.value_)), E3436->V[0])))}, {A.act_, Fn(F_act_92, E3436)}});
}

/* line 4694 */
static FVal F_fn_1424(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Arr({Arr({V(A.value_), V(K[3791])}), Arr({V(A.share_), V(K[3792])}), Arr({V(A.base_), V(K[3793])})}), A.map_, {Fn(F_fn_1425, P0)});
}

/* act, line 4694 */
static FVal F_act_93(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[0], {FObjB().Spread(P1->V[2]).Set(A.of_, (Is(P0->V[0], A.target_) ? FVal() : P0->V[0])).End()});
}

/* line 4694 */
static FVal F_fn_1427(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3439 = NewEnv(P0, 1);
	E3439->V[0] = C[0];
	return Obj({{A.label_, (Add(V(K[3794]), E3439->V[0]))}, {A.act_, Fn(F_act_93, E3439)}});
}

/* line 4694 */
static FVal F_fn_1426(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Arr({V(A.target_), V(A.source_), V(A.striker_)}), A.map_, {Fn(F_fn_1427, P0)});
}

/* line 4695 */
static FVal F_fn_1428(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Call(P0->V[0], {FObjB().Spread(P0->V[2]).Set(A.random_, Arr({x_, GetAt(Get(P0->V[2], A.random_), 1.)})).End()});
}

/* line 4695 */
static FVal F_fn_1429(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Call(P0->V[0], {FObjB().Spread(P0->V[2]).Set(A.random_, Arr({GetAt(Get(P0->V[2], A.random_), 0.), x_})).End()});
}

/* line 4695 */
static FVal F_fn_1430(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Call(P0->V[0], {FObjB().Spread(P0->V[2]).Set(A.at_, FObjB().Spread(Get(P0->V[2], A.at_)).Set(A.attribute_, x_).End()).End()});
}

/* Amount, line 4690 */
FVal F_Amount(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E3428 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	FVal value_ = Get(Q1, A.value_);
	E3428->V[0] = Get(Q1, A.set_);
	FVal share_ = Get(Q1, A.share_);
	E3428->V[1] = Do(F_amountKind, {value_});
	E3428->V[2] = value_;
	FVal how_ = Do(F_html, {Tpl(594), GetAt(GetAt(P->AMOUNTS_, E3428->V[1]), 0.), Fn(F_fn_1420, E3428), Do(F_icon, {GetAt(GetAt(P->AMOUNTS_, E3428->V[1]), 1.), V(A.s_)})});
	FVal num_ = Fn(F_num_1, E3428);
	return Do(F_html, {Tpl(596), how_, (Is(E3428->V[1], A.number_) ? Do(F_html, {Tpl(597), P->SayNum_, (IsNil(E3428->V[2]) ? FVal(0.) : E3428->V[2]), share_, E3428->V[0]}) : (Is(E3428->V[1], A.given_) ? Do(F_html, {Tpl(598), Do(F_words, {Get(E3428->V[2], A.given_)}), ((Same(Get(E3428->V[2], A.times_), FVal((-1.)))) ? V(K[3787]) : V(K[5])), Call(num_, {V(A.default_), V(A.Default_), FVal(0.)})}) : (Is(E3428->V[1], A.level_) ? Do(F_html, {Tpl(599), Call(num_, {V(A.level_), V(K[3789])}), Call(num_, {V(A.plus_), V(A.Plus_)})}) : (Is(E3428->V[1], A.attribute_) ? Do(F_html, {Tpl(600), Call(num_, {V(A.times_), V(A.Times_), FVal(1.)}), P->Ref_, Get(E3428->V[2], A.attribute_), Fn(F_fn_1423, E3428), Do(F_tokMenu, {(Is(Get(E3428->V[2], A.read_), A.share_) ? V(A.share_) : V(A.value_)), Fn(F_fn_1424, E3428)}), Do(F_tokMenu, {((Is(Get(E3428->V[2], A.of_), A.source_) || Is(Get(E3428->V[2], A.of_), A.striker_)) ? (Add(V(K[1518]), Get(E3428->V[2], A.of_))) : V(K[1082])), Fn(F_fn_1426, E3428)})}) : (Is(E3428->V[1], A.random_) ? Do(F_html, {Tpl(601), P->SayNum_, GetAt(Get(E3428->V[2], A.random_), 0.), Fn(F_fn_1428, E3428), P->SayNum_, GetAt(Get(E3428->V[2], A.random_), 1.), Fn(F_fn_1429, E3428), (Truthy(Get(E3428->V[2], A.whole_)) ? V(K[3798]) : V(K[5]))}) : (Is(E3428->V[1], A.hit_) ? Do(F_html, {Tpl(602), Call(num_, {V(A.times_), V(A.Times_), FVal(1.)})}) : Do(F_html, {Tpl(603), P->Ref_, (T1 = Get(E3428->V[2], A.at_), IsNil(T1) ? FVal() : Get(T1, A.attribute_)), Fn(F_fn_1430, E3428), (Is((T2 = Get(E3428->V[2], A.at_), IsNil(T2) ? FVal() : Get(T2, A.read_)), A.share_) ? V(K[1520]) : V(K[5]))})))))))});
}

/* line 4699 */
static FVal F_fn_1431(const FCall& C)
{
	const FVal& p_ = C[0];
	return GetAt(p_, 0.);
}

/* line 4699 */
static FVal F_fn_1432(const FCall& C)
{
	const FVal& p_ = C[0];
	return GetAt(p_, 1.);
}

/* sx, line 4700 */
static FVal F_sx_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& v_ = C[0];
	return (Add(P0->V[2], FVal((((Num(v_) - Num(GetAt(P1->V[6], 0.))) / Num((T1 = FVal((Num(GetAt(P1->V[6], 1.)) - Num(GetAt(P1->V[6], 0.)))), Truthy(T1) ? T1 : FVal(1.)))) * ((Num(P0->V[0]) - Num(P0->V[2])) - Num(P0->V[3]))))));
}

/* sy, line 4700 */
static FVal F_sy_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return (Add(P0->V[4], FVal(((1. - ((Num(v_) - Num(GetAt(P1->V[7], 0.))) / (Num(GetAt(P1->V[7], 1.)) - Num(GetAt(P1->V[7], 0.))))) * ((Num(P0->V[1]) - Num(P0->V[4])) - Num(P0->V[5]))))));
}

/* ix, line 4700 */
static FVal F_ix_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& p_ = C[0];
	return (Add(GetAt(P1->V[6], 0.), FVal((((Num(p_) - Num(P0->V[2])) / ((Num(P0->V[0]) - Num(P0->V[2])) - Num(P0->V[3]))) * (Num(GetAt(P1->V[6], 1.)) - Num(GetAt(P1->V[6], 0.)))))));
}

/* iy, line 4700 */
static FVal F_iy_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& p_ = C[0];
	return (Add(GetAt(P1->V[7], 0.), FVal(((1. - ((Num(p_) - Num(P0->V[4])) / ((Num(P0->V[1]) - Num(P0->V[4])) - Num(P0->V[5])))) * (Num(GetAt(P1->V[7], 1.)) - Num(GetAt(P1->V[7], 0.)))))));
}

/* round, line 4701 */
static FVal F_round_1(const FCall& C)
{
	const FVal& v_ = C[0];
	const FVal& s_ = C[1];
	double k_ = (FMath::Pow(10., JsMax({0., (2. - FMath::FloorToDouble(FMath::LogX(10., Num((Truthy(s_) ? s_ : FVal(1.))))))})));
	return FVal((JsRound((Num(v_) * k_)) / k_));
}

/* line 4702 */
static FVal F_fn_1435(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& c_ = C[1];
	return FVal((Num(GetAt(a_, 0.)) - Num(GetAt(c_, 0.))));
}

/* line 4702 */
static FVal F_fn_1434(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	FVal q_ = Send(Get(e_, A.currentTarget_), A.getBoundingClientRect_, {});
	Call(P1->V[1], {Send(FArrB().Spread(P1->V[0]).Add(Arr({Call(P0->V[10], {Do(F_clamp, {Call(P0->V[8], {FVal((Num(Get(e_, A.clientX_)) - Num(Get(q_, A.left_))))}), GetAt(P1->V[6], 0.), GetAt(P1->V[6], 1.)}), FVal((Num(GetAt(P1->V[6], 1.)) - Num(GetAt(P1->V[6], 0.))))}), Call(P0->V[10], {Call(P0->V[9], {FVal((Num(Get(e_, A.clientY_)) - Num(Get(q_, A.top_))))}), FVal((Num(GetAt(P1->V[7], 1.)) - Num(GetAt(P1->V[7], 0.))))})})).End(), A.sort_, {Fn(F_fn_1435, P0)})});
	return FVal();
}

/* line 4702 */
static FVal F_fn_1436(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& f_ = C[0];
	FVal v_ = (Add(GetAt(P1->V[7], 0.), FVal((Num(f_) * (Num(GetAt(P1->V[7], 1.)) - Num(GetAt(P1->V[7], 0.)))))));
	return Do(F_html, {Tpl(606), f_, P0->V[2], FVal((Num(P0->V[0]) - Num(P0->V[3]))), Call(P0->V[7], {v_}), Call(P0->V[7], {v_}), FVal((Num(P0->V[2]) - 5.)), (Add(Call(P0->V[7], {v_}), FVal(3.))), (Truthy(P1->V[3]) ? Call(P1->V[3], {v_}) : Do(F_fmt, {v_, FVal(1.)}))});
}

/* line 4702 */
static FVal F_fn_1437(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return Do(F_html, {Tpl(607), (Add(V(A.x_), v_)), Call(P0->V[6], {v_}), FVal((Num(P0->V[1]) - 5.)), (Truthy(P1->V[2]) ? Call(P1->V[2], {v_}) : Do(F_fmt, {v_, FVal(1.)}))});
}

/* line 4703 */
static FVal F_fn_1438(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return (T2 = (Add((T1 = (Truthy(i_) ? V(A.L_) : V(A.M_)), Add(T1, Call(P0->V[6], {GetAt(p_, 0.)}))), V(K[6]))), Add(T2, Call(P0->V[7], {GetAt(p_, 1.)})));
}

/* line 4704 */
static FVal F_fn_1441(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& __ = C[0];
	const FVal& k_ = C[1];
	return FVal((!Same(k_, P0->V[1])));
}

/* line 4704 */
static FVal F_fn_1440(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& e_ = C[0];
	Send(e_, A.preventDefault_, {});
	if ((LenN(P2->V[0]) > 2.))
	{
		Call(P2->V[1], {Send(P2->V[0], A.filter_, {Fn(F_fn_1441, P0)})});
	}
	return FVal();
}

/* line 4704 */
static FVal F_fn_1443(const FCall& C)
{
	const FVal& z_ = C[0];
	return FArrB().Spread(z_).End();
}

/* move, line 4704 */
static FVal F_move_20(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& m_ = C[0];
	FVal lo_ = (Truthy(P1->V[1]) ? GetAt(GetAt(P3->V[0], (Num(P1->V[1]) - 1.)), 0.) : GetAt(P3->V[6], 0.));
	FVal hi_ = ((Lt(P1->V[1], (LenN(P3->V[0]) - 1.))) ? GetAt(GetAt(P3->V[0], (Add(P1->V[1], FVal(1.)))), 0.) : GetAt(P3->V[6], 1.));
	FVal n_ = Send(P3->V[0], A.map_, {Fn(F_fn_1443, P0)});
	Put(n_, P1->V[1], Arr({(((Same(P1->V[1], FVal(0.))) || (Same(P1->V[1], FVal((LenN(P3->V[0]) - 1.))))) ? GetAt(P1->V[0], 0.) : Call(P2->V[10], {Do(F_clamp, {Call(P2->V[8], {FVal((Num(Get(m_, A.x_)) - Num(Get(P0->V[0], A.left_))))}), lo_, hi_}), FVal((Num(GetAt(P3->V[6], 1.)) - Num(GetAt(P3->V[6], 0.))))})), Call(P2->V[10], {Call(P2->V[9], {Do(F_clamp, {FVal((Num(Get(m_, A.y_)) - Num(Get(P0->V[0], A.top_)))), P2->V[4], FVal((Num(P2->V[1]) - Num(P2->V[5])))})}), FVal((Num(GetAt(P3->V[7], 1.)) - Num(GetAt(P3->V[7], 0.))))})}));
	Call(P3->V[1], {n_});
	return FVal();
}

/* end, line 4704 */
static FVal F_end_8(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	Put(P3->V[5], A.hold_, Null);
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4704 */
static FVal F_fn_1442(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E3461 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	Send(e_, A.stopPropagation_, {});
	if (Truthy(Get(e_, A.button_)))
	{
		return FVal();
	}
	E3461->V[0] = Send(Get(Get(e_, A.currentTarget_), A.ownerSVGElement_), A.getBoundingClientRect_, {});
	Put(P2->V[5], A.hold_, P2->V[7]);
	Do(F_drag, {e_, Obj({{A.move_, Fn(F_move_20, E3461)}, {A.end_, Fn(F_end_8, E3461)}})});
	return FVal();
}

/* line 4704 */
static FVal F_fn_1445(const FCall& C)
{
	const FVal& z_ = C[0];
	return FArrB().Spread(z_).End();
}

/* line 4704 */
static FVal F_fn_1446(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& __ = C[0];
	const FVal& k_ = C[1];
	return FVal((!Same(k_, P0->V[1])));
}

/* line 4704 */
static FVal F_fn_1444(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	const FVal& e_ = C[0];
	FVal d_ = GetAt(Obj({{A.ArrowUp_, FVal(1.)}, {A.ArrowDown_, FVal((-1.))}}), Get(e_, A.key_));
	if (Truthy(d_))
	{
		Send(e_, A.preventDefault_, {});
		FVal n_ = Send(P2->V[0], A.map_, {Fn(F_fn_1445, P0)});
		(T1 = GetAt(n_, P0->V[1]), Put(T1, FVal(1.), Do(F_tidy, {(Add(GetAt(GetAt(n_, P0->V[1]), 1.), FVal(((Num(d_) * (Num(GetAt(P2->V[7], 1.)) - Num(GetAt(P2->V[7], 0.)))) / 40.))))})));
		Call(P2->V[1], {n_});
	}
	if ((Is(Get(e_, A.key_), A.Delete_) && (LenN(P2->V[0]) > 2.)))
	{
		Send(e_, A.stopPropagation_, {});
		Call(P2->V[1], {Send(P2->V[0], A.filter_, {Fn(F_fn_1446, P0)})});
	}
	return FVal();
}

/* line 4704 */
static FVal F_fn_1439(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3458 = NewEnv(P0, 2);
	E3458->V[0] = C[0];
	E3458->V[1] = C[1];
	return Do(F_html, {Tpl(609), E3458->V[1], Call(P0->V[6], {GetAt(E3458->V[0], 0.)}), Call(P0->V[7], {GetAt(E3458->V[0], 1.)}), (T1 = (Add(Do(F_fmt, {GetAt(E3458->V[0], 0.)}), V(K[1465]))), Add(T1, Do(F_fmt, {GetAt(E3458->V[0], 1.)}))), Fn(F_fn_1440, E3458), Fn(F_fn_1442, E3458), Fn(F_fn_1444, E3458)});
}

/* line 4700 */
static FVal F_fn_1433(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3447 = NewEnv(P0, 11);
	E3447->V[0] = C[0];
	E3447->V[1] = C[1];
	E3447->V[2] = FVal(34.);
	E3447->V[3] = FVal(12.);
	E3447->V[4] = FVal(8.);
	E3447->V[5] = FVal(20.);
	E3447->V[6] = Fn(F_sx_2, E3447);
	E3447->V[7] = Fn(F_sy_2, E3447);
	E3447->V[8] = Fn(F_ix_2, E3447);
	E3447->V[9] = Fn(F_iy_1, E3447);
	E3447->V[10] = Fn(F_round_1, E3447);
	return Do(F_html, {Tpl(605), E3447->V[0], E3447->V[1], Fn(F_fn_1434, E3447), Send(Arr({FVal(0.), FVal(0.5), FVal(1.)}), A.map_, {Fn(F_fn_1436, E3447)}), Send(Do(F_uniq, {Arr({GetAt(P0->V[6], 0.), FVal((Num((Add(GetAt(P0->V[6], 0.), GetAt(P0->V[6], 1.)))) / 2.)), GetAt(P0->V[6], 1.)})}), A.map_, {Fn(F_fn_1437, E3447)}), Send(Send(P0->V[0], A.map_, {Fn(F_fn_1438, E3447)}), A.join_, {V(K[5])}), (!IsNil(P0->V[4]) ? Do(F_html, {Tpl(608), Call(E3447->V[6], {P0->V[4]}), Call(E3447->V[6], {P0->V[4]}), E3447->V[4], FVal((Num(E3447->V[1]) - Num(E3447->V[5]))), Call(E3447->V[6], {P0->V[4]}), Call(E3447->V[7], {Do(F_curveAt, {P0->V[0], P0->V[4]})})}) : FVal(false)), Send(P0->V[0], A.map_, {Fn(F_fn_1439, E3447)})});
}

/* Curve, line 4698 */
FVal F_Curve(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E3444 = NewEnv(nullptr, 8);
	const FVal Q1 = C[0];
	E3444->V[0] = Get(Q1, A.pts_);
	E3444->V[1] = Get(Q1, A.set_);
	FVal h_ = Get(Q1, A.h_);
	if (IsUndef(h_)) h_ = FVal(120.);
	E3444->V[2] = Get(Q1, A.xl_);
	E3444->V[3] = Get(Q1, A.yl_);
	E3444->V[4] = Get(Q1, A.head_);
	E3444->V[5] = Get(Do(F_useRef, {NewObj()}), A.current_);
	FVal xs_ = Send(E3444->V[0], A.map_, {Fn(F_fn_1431, E3444)});
	FVal ys_ = Send(E3444->V[0], A.map_, {Fn(F_fn_1432, E3444)});
	E3444->V[6] = Arr({FVal(JsMinOf(FArrB().Spread(xs_).List())), FVal(JsMaxOf(FArrB().Spread(xs_).List()))});
	double top_ = JsMaxOf(FArrB().Spread(ys_).List());
	double low_ = JsMinOf(FArrB().Add(FVal(0.)).Spread(ys_).List());
	E3444->V[7] = (T1 = Get(E3444->V[5], A.hold_), Truthy(T1) ? T1 : Arr({FVal(low_), FVal((top_ + (Num((T2 = FVal((top_ - low_)), Truthy(T2) ? T2 : FVal(1.))) * 0.18)))}));
	return Do(F_html, {Tpl(604), P->Sized_, h_, Fn(F_fn_1433, E3444)});
}

/* line 4719 */
static FVal F_fn_1447(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_change, {P0->V[0], P0->V[1], (Add((Add(V(K[3019]), Send(Get(P0->V[2], A.title_), A.toLowerCase_, {}))), V(K[1552]))), Get(P0->V[2], A.drop_)});
}

/* Part, line 4719 */
FVal F_Part(const FCall& C)
{
	FEnvPtr E3498 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	FVal k_ = Get(Q1, A.k_);
	E3498->V[0] = Get(Q1, A.kind_);
	E3498->V[1] = Get(Q1, A.id_);
	FVal children_ = Get(Q1, A.children_);
	FVal tools_ = Get(Q1, A.tools_);
	E3498->V[2] = GetAt(P->PART_, k_);
	return Do(F_html, {Tpl(610), (Add(V(K[3814]), k_)), Do(F_icon, {Get(E3498->V[2], A.icon_)}), Get(E3498->V[2], A.title_), tools_, (Add(V(K[301]), Get(E3498->V[2], A.title_))), Fn(F_fn_1447, E3498), Do(F_icon, {V(A.x_)}), children_});
}

/* line 4728 */
static FVal F_fn_1448(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Send(GetAt(P->PART_, k_), A.has_, {P0->V[2]});
}

/* line 4728 */
static FVal F_fn_1449(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal(!Truthy(Send(GetAt(P->PART_, k_), A.has_, {P0->V[2]})));
}

/* up, line 4728 */
static FVal F_up_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& label_ = C[0];
	const FVal& fn_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {P0->V[0], P0->V[1], label_, fn_, (Truthy(m_) ? (Add(P0->V[1], m_)) : m_)});
}

/* line 4729 */
static FVal F_fn_1450(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& q_ = C[0];
	return (T1 = Send(Get(q_, A.path_), A.startsWith_, {P0->V[0]}), Truthy(T1) ? Get(q_, A.path_) : T1);
}

/* line 4729 */
static FVal F_fn_1451(const FCall& C)
{
	const FVal& q_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(611), i_, Do(F_cx, {V(A.fieldbad_), (Is(Get(q_, A.level_), A.warning_) ? V(A.warn_) : FVal(false))}), Get(q_, A.msg_)});
}

/* probs, line 4729 */
static FVal F_probs_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3505 = NewEnv(P0, 1);
	E3505->V[0] = C[0];
	return Send(Send(Do(F_problemsOf, {P0->V[0], P0->V[1]}), A.filter_, {Fn(F_fn_1450, E3505)}), A.map_, {Fn(F_fn_1451, E3505)});
}

/* line 4729 */
static FVal F_fn_1453(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(GetAt(d_, P0->V[0]), A.splice_, {P0->V[1], FVal(1.)});
	if (!Truthy(LenN(GetAt(d_, P0->V[0]))))
	{
		(Del(d_, P0->V[0]));
	}
	return FVal();
}

/* line 4729 */
static FVal F_fn_1452(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {V(K[3815]), Fn(F_fn_1453, P0)});
}

/* del, line 4729 */
static FVal F_del_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3508 = NewEnv(P0, 2);
	E3508->V[0] = C[0];
	E3508->V[1] = C[1];
	return Fn(F_fn_1452, E3508);
}

/* more, line 4729 */
static FVal F_more_1(const FCall& C)
{
	const FVal& label_ = C[0];
	const FVal& fn_ = C[1];
	return Do(F_html, {Tpl(612), fn_, Do(F_icon, {V(A.plus_), V(A.s_)}), label_});
}

/* line 4730 */
static FVal F_fn_1455(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& d_ = C[0];
	Put(Get(d_, A.stacking_), P1->V[0], P0->V[0]);
	if (Is(P1->V[0], A.again_))
	{
		if (Is(P0->V[0], A.extend_))
		{
			Put(Get(d_, A.stacking_), A.extend_to_, FVal((IsType(Get(P2->V[2], A.seconds_), A.number_) ? (Num(Get(P2->V[2], A.seconds_)) * 2.) : 10.)));
		}
		else
		{
			(Del(Get(d_, A.stacking_), A.extend_to_));
		}
	}
	if ((Is(P1->V[0], A.time_) && Is(P0->V[0], A.each_)))
	{
		Put(Get(d_, A.stacking_), A.numbers_, V(A.each_));
		Put(Get(d_, A.stacking_), A.full_, V(A.replace_));
		Put(Get(d_, A.stacking_), A.rhythm_, V(A.own_));
		(Del(Get(d_, A.stacking_), A.again_));
		(Del(Get(d_, A.stacking_), A.extend_to_));
	}
	if ((Is(P1->V[0], A.time_) && !Is(P0->V[0], A.each_)))
	{
		if (Is(Get(Get(d_, A.stacking_), A.full_), A.replace_))
		{
			(Del(Get(d_, A.stacking_), A.full_));
		}
		if (Is(Get(Get(d_, A.stacking_), A.rhythm_), A.own_))
		{
			(Del(Get(d_, A.stacking_), A.rhythm_));
		}
	}
	return FVal();
}

/* line 4730 */
static FVal F_fn_1454(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3513 = NewEnv(P0, 1);
	E3513->V[0] = C[0];
	return Call(P1->V[4], {V(K[3816]), Fn(F_fn_1455, E3513)});
}

/* pick, line 4730 */
static FVal F_pick_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3512 = NewEnv(P0, 1);
	E3512->V[0] = C[0];
	const FVal& def_ = C[1];
	return Do(F_html, {Tpl(613), P->Pick_, (T1 = GetAt(P0->V[6], E3512->V[0]), Truthy(T1) ? T1 : def_), GetAt(P->SAYS_, E3512->V[0]), Fn(F_fn_1454, E3512)});
}

/* line 4732 */
static FVal F_fn_1458(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.on_tick_), P1->V[1]), A.amount_, (IsType(P0->V[0], A.number_) ? ((Lt(Get(P1->V[0], A.amount_), 0.)) ? FVal((-Num(P0->V[0]))) : P0->V[0]) : P0->V[0]));
	return FVal();
}

/* line 4732 */
static FVal F_fn_1457(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3520 = NewEnv(P0, 1);
	E3520->V[0] = C[0];
	return Call(P1->V[4], {V(K[3822]), Fn(F_fn_1458, E3520), (Add(V(A.t_), P0->V[1]))});
}

/* line 4732 */
static FVal F_fn_1460(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.on_tick_), P1->V[1]), A.amount_, P0->V[0]);
	return FVal();
}

/* line 4732 */
static FVal F_fn_1459(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3522 = NewEnv(P0, 1);
	E3522->V[0] = C[0];
	return Call(P1->V[4], {V(K[3822]), Fn(F_fn_1460, E3522), (Add(V(A.t_), P0->V[1]))});
}

/* line 4732 */
static FVal F_fn_1462(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.on_tick_), P1->V[1]), A.attribute_, P0->V[0]);
	return FVal();
}

/* line 4732 */
static FVal F_fn_1461(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3524 = NewEnv(P0, 1);
	E3524->V[0] = C[0];
	return Call(P1->V[4], {V(K[1144]), Fn(F_fn_1462, E3524)});
}

/* line 4732 */
static FVal F_fn_1464(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& d_ = C[0];
	(T1 = GetAt(Get(d_, A.on_tick_), P0->V[1]), T2 = Get(T1, A.amount_), Put(T1, A.amount_, FVal(Num(T2) * (-1.))));
	return FVal();
}

/* line 4732 */
static FVal F_fn_1463(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {V(K[3824]), Fn(F_fn_1464, P0)});
}

/* line 4732 */
static FVal F_fn_1466(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.on_tick_), P1->V[1]), A.not_below_, P0->V[0]);
	return FVal();
}

/* line 4732 */
static FVal F_fn_1465(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3528 = NewEnv(P0, 1);
	E3528->V[0] = C[0];
	return Call(P1->V[4], {V(K[3829]), Fn(F_fn_1466, E3528), (Add(V(A.nb_), P0->V[1]))});
}

/* line 4732 */
static FVal F_fn_1468(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.on_tick_), P0->V[1]), A.not_below_, FVal(1.));
	return FVal();
}

/* line 4732 */
static FVal F_fn_1467(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {V(K[3831]), Fn(F_fn_1468, P0)});
}

/* line 4732 */
static FVal F_fn_1470(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(Get(GetAt(Get(d_, A.on_tick_), P1->V[1]), A.amount_), A.curve_, P0->V[0]);
	return FVal();
}

/* line 4732 */
static FVal F_fn_1469(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3532 = NewEnv(P0, 1);
	E3532->V[0] = C[0];
	return Call(P1->V[4], {V(K[3832]), Fn(F_fn_1470, E3532), (Add(V(A.tc_), P0->V[1]))});
}

/* line 4732 */
static FVal F_fn_1456(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3519 = NewEnv(P0, 2);
	E3519->V[0] = C[0];
	E3519->V[1] = C[1];
	return Do(F_html, {Tpl(615), E3519->V[1], P->Line_, Call(P0->V[8], {V(A.on_tick_), E3519->V[1]}), (IsType(Get(E3519->V[0], A.amount_), A.number_) ? ((Lt(Get(E3519->V[0], A.amount_), 0.)) ? V(K[3819]) : V(K[3820])) : V(K[3821])), (IsType(Get(E3519->V[0], A.amount_), A.number_) ? Do(F_html, {Tpl(616), P->Amount_, FVal(FMath::Abs(Num(Get(E3519->V[0], A.amount_)))), Fn(F_fn_1457, E3519)}) : Do(F_html, {Tpl(617), P->Amount_, Get(E3519->V[0], A.amount_), Fn(F_fn_1459, E3519)})), P->Ref_, Get(E3519->V[0], A.attribute_), Fn(F_fn_1461, E3519), (IsType(Get(E3519->V[0], A.amount_), A.number_) ? Do(F_html, {Tpl(618), Fn(F_fn_1463, E3519), ((Lt(Get(E3519->V[0], A.amount_), 0.)) ? V(K[3825]) : V(K[3826]))}) : FVal(false)), (!IsNil(Get(E3519->V[0], A.not_below_)) ? Do(F_html, {Tpl(619), P->SayNum_, Get(E3519->V[0], A.not_below_), Fn(F_fn_1465, E3519)}) : Do(F_html, {Tpl(620), Fn(F_fn_1467, E3519)})), P->Line_, (Is(Do(F_amountKind, {Get(E3519->V[0], A.amount_)}), A.curve_) ? Do(F_html, {Tpl(621), P->Curve_, Get(Get(E3519->V[0], A.amount_), A.curve_), Fn(F_fn_1469, E3519)}) : FVal(false))});
}

/* line 4732 */
static FVal F_fn_1472(const FCall& C)
{
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.on_tick_), Send(T1, A.push_, {Obj({{A.attribute_, Do(F_likeAttr, {V(A.health_)})}, {A.amount_, FVal((-1.))}})}));
	return FVal();
}

/* line 4732 */
static FVal F_fn_1471(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {V(K[3834]), Fn(F_fn_1472, P0)});
}

/* on_tick, line 4732 */
static FVal F_on_tick_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_html, {Tpl(614), Send(Get(P0->V[2], A.on_tick_), A.map_, {Fn(F_fn_1456, P0)}), Call(P0->V[7], {V(A.on_tick_)}), Call(P0->V[9], {V(K[3833]), Fn(F_fn_1471, P0)})});
}

/* line 4733 */
static FVal F_fn_1475(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.while_active_), P1->V[1]), A.attribute_, P0->V[0]);
	return FVal();
}

/* line 4733 */
static FVal F_fn_1474(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3538 = NewEnv(P0, 1);
	E3538->V[0] = C[0];
	return Call(P1->V[4], {V(K[1144]), Fn(F_fn_1475, E3538)});
}

/* line 4733 */
static FVal F_fn_1478(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.while_active_), P1->V[1]), A.op_, P0->V[0]);
	if (IsType(Get(GetAt(Get(d_, A.while_active_), P1->V[1]), A.amount_), A.number_))
	{
		Put(GetAt(Get(d_, A.while_active_), P1->V[1]), A.amount_, FVal((Is(P0->V[0], A.percent_) ? 0.1 : (Is(P0->V[0], A.multiply_) ? 1.2 : 1.))));
	}
	return FVal();
}

/* act, line 4733 */
static FVal F_act_94(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[4], {V(K[3847]), Fn(F_fn_1478, P0)});
}

/* line 4733 */
static FVal F_fn_1477(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3541 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E3541->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	FVal s_ = ItemAt(Q1, 2);
	return Obj({{A.label_, t_}, {A.sub_, s_}, {A.on_, FVal((Same((T1 = Get(P0->V[0], A.op_), Truthy(T1) ? T1 : V(A.add_)), E3541->V[0])))}, {A.act_, Fn(F_act_94, E3541)}});
}

/* line 4733 */
static FVal F_fn_1476(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Arr({Arr({V(A.add_), V(A.Add_), V(K[3840])}), Arr({V(A.percent_), V(K[3841]), V(K[3842])}), Arr({V(A.multiply_), V(A.Multiply_), V(K[3843])}), Arr({V(A.add_last_), V(K[3844]), V(K[3845])}), Arr({V(A.set_), V(A.Set_), V(K[3846])})}), A.map_, {Fn(F_fn_1477, P0)});
}

/* line 4733 */
static FVal F_fn_1480(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.while_active_), P1->V[1]), A.amount_, P0->V[0]);
	return FVal();
}

/* line 4733 */
static FVal F_fn_1479(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3544 = NewEnv(P0, 1);
	E3544->V[0] = C[0];
	return Call(P1->V[4], {V(K[3822]), Fn(F_fn_1480, E3544), (Add(V(A.w_), P0->V[1]))});
}

/* line 4733 */
static FVal F_fn_1481(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& v_ = C[0];
	return (Is((T1 = Get(Get(P0->V[0], A.amount_), A.at_), IsNil(T1) ? FVal() : Get(T1, A.read_)), A.share_) ? Do(F_pct, {v_}) : Do(F_fmt, {v_, FVal(1.)}));
}

/* line 4733 */
static FVal F_fn_1482(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return (Is(Get(P0->V[0], A.op_), A.multiply_) ? (Add(V(K[1665]), Do(F_fmt, {v_, FVal(2.)}))) : Do(F_fmt, {v_, FVal(2.)}));
}

/* line 4733 */
static FVal F_fn_1484(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(Get(GetAt(Get(d_, A.while_active_), P1->V[1]), A.amount_), A.curve_, P0->V[0]);
	return FVal();
}

/* line 4733 */
static FVal F_fn_1483(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3548 = NewEnv(P0, 1);
	E3548->V[0] = C[0];
	return Call(P1->V[4], {V(K[3832]), Fn(F_fn_1484, E3548), (Add(V(A.wc_), P0->V[1]))});
}

/* line 4733 */
static FVal F_fn_1473(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3537 = NewEnv(P0, 2);
	E3537->V[0] = C[0];
	E3537->V[1] = C[1];
	FVal share_ = FVal((Is(Get(E3537->V[0], A.op_), A.percent_) || Is(Get(E3537->V[0], A.op_), A.percent_less_)));
	return Do(F_html, {Tpl(623), E3537->V[1], P->Line_, Call(P0->V[8], {V(A.while_active_), E3537->V[1]}), P->Ref_, Get(E3537->V[0], A.attribute_), Fn(F_fn_1474, E3537), Do(F_tokMenu, {GetAt(Obj({{A.add_, V(A.plus_)}, {A.percent_, V(K[3836])}, {A.multiply_, V(A.times_)}, {A.set_, V(K[3837])}, {A.divide_, V(K[3838])}, {A.add_last_, V(K[3839])}}), (T1 = Get(E3537->V[0], A.op_), Truthy(T1) ? T1 : V(A.add_))), Fn(F_fn_1476, E3537)}), P->Amount_, Get(E3537->V[0], A.amount_), share_, Fn(F_fn_1479, E3537), P->Line_, (Is(Do(F_amountKind, {Get(E3537->V[0], A.amount_)}), A.curve_) ? Do(F_html, {Tpl(624), P->Curve_, Get(Get(E3537->V[0], A.amount_), A.curve_), Fn(F_fn_1481, E3537), Fn(F_fn_1482, E3537), Do(F_amountOf, {Get(Get(E3537->V[0], A.amount_), A.at_), Obj({{A.w_, Get(P->S_, A.world_)}, {A.target_, Get(Get(P->S_, A.world_), A.who_)}})}), Fn(F_fn_1483, E3537)}) : FVal(false))});
}

/* line 4733 */
static FVal F_fn_1486(const FCall& C)
{
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.while_active_), Send(T1, A.push_, {Obj({{A.attribute_, Do(F_likeAttr, {V(A.strength_)})}, {A.op_, V(A.add_)}, {A.amount_, FVal(1.)}})}));
	return FVal();
}

/* line 4733 */
static FVal F_fn_1485(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {V(K[3849]), Fn(F_fn_1486, P0)});
}

/* while_active, line 4733 */
static FVal F_while_active_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_html, {Tpl(622), Send(Get(P0->V[2], A.while_active_), A.map_, {Fn(F_fn_1473, P0)}), Call(P0->V[7], {V(A.while_active_)}), Call(P0->V[9], {V(K[3848]), Fn(F_fn_1485, P0)})});
}

/* line 4734 */
static FVal F_fn_1488(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.stacking_), A.max_, P0->V[0]);
	return FVal();
}

/* line 4734 */
static FVal F_fn_1487(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3553 = NewEnv(P0, 1);
	E3553->V[0] = C[0];
	return Call(P0->V[4], {V(K[3854]), Fn(F_fn_1488, E3553), V(A.max_)});
}

/* line 4734 */
static FVal F_fn_1490(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.stacking_), Put(T1, A.extend_to_, FVal(JsMax({0.1, Num(P0->V[0])}))));
	return FVal();
}

/* line 4734 */
static FVal F_fn_1489(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3555 = NewEnv(P0, 1);
	E3555->V[0] = C[0];
	return Call(P0->V[4], {V(K[3862]), Fn(F_fn_1490, E3555), V(A.extend_)});
}

/* stacking, line 4734 */
static FVal F_stacking_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	return Do(F_html, {Tpl(625), Call(P0->V[10], {V(A.by_), V(A.target_)}), P->Num_, (T1 = Get(P0->V[6], A.max_), Truthy(T1) ? T1 : FVal(1.)), FVal(1.), FVal(99.), Fn(F_fn_1487, P0), ((Gt((T2 = Get(P0->V[6], A.max_), Truthy(T2) ? T2 : FVal(1.)), 1.)) ? Do(F_html, {Tpl(626), Call(P0->V[10], {V(A.time_), V(A.shared_)}), (Is(Get(P0->V[6], A.time_), A.each_) ? Do(F_html, {Tpl(627)}) : Call(P0->V[10], {V(A.numbers_), V(A.each_)}))}) : Null), (!Is(Get(P0->V[6], A.time_), A.each_) ? Do(F_html, {Tpl(628), Call(P0->V[10], {V(A.again_), V(A.restart_)})}) : Null), (Is(Get(P0->V[6], A.again_), A.extend_) ? Do(F_html, {Tpl(629), P->SayNum_, Get(P0->V[6], A.extend_to_), Fn(F_fn_1489, P0)}) : Null), ((Truthy(Get(P0->V[2], A.period_)) && !Is(Get(P0->V[6], A.time_), A.each_)) ? Do(F_html, {Tpl(630), Call(P0->V[10], {V(A.rhythm_), V(A.on_)})}) : Null), Call(P0->V[10], {V(A.full_), V(A.refresh_)}), Call(P0->V[7], {V(A.stacking_)})});
}

/* line 4735 */
static FVal F_fn_1491(const FCall& C)
{
	const FVal& g_ = C[0];
	return Get(g_, A.label_);
}

/* line 4735 */
static FVal F_fn_1494(const FCall& C)
{
	const FVal& l_ = C[0];
	return Obj({{A.label_, l_}});
}

/* line 4735 */
static FVal F_fn_1493(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.gives_, Send(P0->V[0], A.map_, {Fn(F_fn_1494, P0)}));
	if (!Truthy(LenN(P0->V[0])))
	{
		(Del(d_, A.gives_));
	}
	return FVal();
}

/* line 4735 */
static FVal F_fn_1492(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3559 = NewEnv(P0, 1);
	E3559->V[0] = C[0];
	return Call(P0->V[4], {V(K[3865]), Fn(F_fn_1493, E3559)});
}

/* gives, line 4735 */
static FVal F_gives_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_html, {Tpl(631), P->Tags_, Send(Send(Get(P0->V[2], A.gives_), A.map_, {Fn(F_fn_1491, P0)}), A.filter_, {W.Boolean_}), Do(F_labelList, {}), Fn(F_fn_1492, P0), Call(P0->V[7], {V(A.gives_)})});
}

/* line 4736 */
static FVal F_fn_1498(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.alters_), P1->V[0]), A.on_, P0->V[0]);
	return FVal();
}

/* act, line 4736 */
static FVal F_act_95(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[4], {V(K[3868]), Fn(F_fn_1498, P0)});
}

/* line 4736 */
static FVal F_fn_1497(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3565 = NewEnv(P0, 1);
	E3565->V[0] = C[0];
	return Obj({{A.label_, Do(F_title, {E3565->V[0]})}, {A.act_, Fn(F_act_95, E3565)}});
}

/* line 4736 */
static FVal F_fn_1496(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Arr({V(A.loss_), V(A.gain_)}), A.map_, {Fn(F_fn_1497, P0)});
}

/* line 4736 */
static FVal F_fn_1500(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.alters_), P1->V[0]), A.attribute_, P0->V[0]);
	return FVal();
}

/* line 4736 */
static FVal F_fn_1499(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3568 = NewEnv(P0, 1);
	E3568->V[0] = C[0];
	return Call(P1->V[4], {V(K[3868]), Fn(F_fn_1500, E3568)});
}

/* line 4736 */
static FVal F_fn_1502(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.alters_), P1->V[0]), A.from_, (Truthy(LenN(P0->V[0])) ? Obj({{A.tags_, Obj({{A.any_, P0->V[0]}})}}) : FVal()));
	return FVal();
}

/* line 4736 */
static FVal F_fn_1501(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3570 = NewEnv(P0, 1);
	E3570->V[0] = C[0];
	return Call(P1->V[4], {V(K[3868]), Fn(F_fn_1502, E3570)});
}

/* line 4736 */
static FVal F_fn_1504(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.alters_), P0->V[0]), A.from_, Obj({{A.tags_, Obj({{A.any_, Arr({V(A.blade_)})}})}}));
	return FVal();
}

/* line 4736 */
static FVal F_fn_1503(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {V(K[3871]), Fn(F_fn_1504, P0)});
}

/* line 4736 */
static FVal F_fn_1506(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.alters_), P1->V[0]), A.times_, P0->V[0]);
	return FVal();
}

/* line 4736 */
static FVal F_fn_1505(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3574 = NewEnv(P0, 1);
	E3574->V[0] = C[0];
	return Call(P1->V[4], {V(K[3868]), Fn(F_fn_1506, E3574), (Add(V(A.g_), P0->V[0]))});
}

/* line 4736 */
static FVal F_fn_1508(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.alters_), P0->V[0]), A.times_, FVal(0.5));
	return FVal();
}

/* line 4736 */
static FVal F_fn_1507(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {V(K[3877]), Fn(F_fn_1508, P0)});
}

/* line 4736 */
static FVal F_fn_1495(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	FEnvPtr E3563 = NewEnv(P0, 1);
	const FVal& c_ = C[0];
	E3563->V[0] = C[1];
	return Do(F_html, {Tpl(633), P->Line_, E3563->V[0], Call(P0->V[8], {V(A.alters_), E3563->V[0]}), Do(F_tokMenu, {(T1 = Get(c_, A.on_), Truthy(T1) ? T1 : V(A.loss_)), Fn(F_fn_1496, E3563)}), P->Ref_, Get(c_, A.attribute_), Fn(F_fn_1499, E3563), (Truthy((T2 = Get(c_, A.from_), IsNil(T2) ? FVal() : Get(T2, A.tags_))) ? Do(F_html, {Tpl(634), P->Tags_, (T3 = Get(Get(Get(c_, A.from_), A.tags_), A.any_), Truthy(T3) ? T3 : NewArr()), Do(F_TAG_LIST, {}), Fn(F_fn_1501, E3563)}) : Do(F_html, {Tpl(635), Fn(F_fn_1503, E3563), (Truthy(Get(c_, A.from_)) ? V(K[3872]) : V(K[3873]))})), (!IsNil(Get(c_, A.times_)) ? Do(F_html, {Tpl(636), P->Amount_, Get(c_, A.times_), Fn(F_fn_1505, E3563)}) : Do(F_html, {Tpl(637), Fn(F_fn_1507, E3563)})), P->Line_});
}

/* line 4736 */
static FVal F_fn_1510(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	const FVal& v_ = C[0];
	return (T1 = (Add(Do(F_fmt, {v_, FVal(0.)}), V(K[6]))), Add(T1, (T4 = (T3 = Do(F_rec, {V(A.attribute_), (T2 = Get(Get(P0->V[0], A.times_), A.at_), IsNil(T2) ? FVal() : Get(T2, A.attribute_))}), IsNil(T3) ? FVal() : Send(Get(T3, A.title_), A.toLowerCase_, {})), Truthy(T4) ? T4 : V(K[5]))));
}

/* line 4736 */
static FVal F_fn_1511(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_pct, {v_, FVal(0.)});
}

/* line 4736 */
static FVal F_fn_1513(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(Get(GetAt(Get(d_, A.alters_), P1->V[1]), A.times_), A.curve_, P0->V[0]);
	return FVal();
}

/* line 4736 */
static FVal F_fn_1512(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3581 = NewEnv(P0, 1);
	E3581->V[0] = C[0];
	return Call(P1->V[4], {V(K[3878]), Fn(F_fn_1513, E3581), (Add(V(A.gc_), P0->V[1]))});
}

/* line 4736 */
static FVal F_fn_1509(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3578 = NewEnv(P0, 2);
	E3578->V[0] = C[0];
	E3578->V[1] = C[1];
	return (Is(Do(F_amountKind, {Get(E3578->V[0], A.times_)}), A.curve_) ? Do(F_html, {Tpl(638), P->Curve_, (Add(V(A.c_), E3578->V[1])), Get(Get(E3578->V[0], A.times_), A.curve_), Fn(F_fn_1510, E3578), Fn(F_fn_1511, E3578), Get(Do(F_attrOf, {Get(P->S_, A.world_), Get(Get(P->S_, A.world_), A.who_), (T1 = Get(Get(E3578->V[0], A.times_), A.at_), IsNil(T1) ? FVal() : Get(T1, A.attribute_))}), A.value_), Fn(F_fn_1512, E3578)}) : FVal(false));
}

/* alters, line 4736 */
static FVal F_alters_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_html, {Tpl(632), Send(Get(P0->V[2], A.alters_), A.map_, {Fn(F_fn_1495, P0)}), Send(Get(P0->V[2], A.alters_), A.map_, {Fn(F_fn_1509, P0)})});
}

/* line 4737 */
static FVal F_fn_1516(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	if (Truthy(P0->V[0]))
	{
		Put(Get(d_, A.needs_), P1->V[0], P0->V[0]);
	}
	else
	{
		(Del(Get(d_, A.needs_), P1->V[0]));
	}
	return FVal();
}

/* line 4737 */
static FVal F_fn_1515(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3585 = NewEnv(P0, 1);
	E3585->V[0] = C[0];
	return Call(P1->V[4], {V(K[3883]), Fn(F_fn_1516, E3585), (Add(V(A.n_), P0->V[0]))});
}

/* line 4737 */
static FVal F_fn_1514(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3584 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E3584->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(640), E3584->V[0], t_, P->CondEdit_, GetAt(Get(P0->V[2], A.needs_), E3584->V[0]), P0->V[5], Fn(F_fn_1515, E3584)});
}

/* needs, line 4737 */
static FVal F_needs_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_html, {Tpl(639), Send(Arr({Arr({V(A.to_start_), V(K[3879])}), Arr({V(A.to_work_), V(K[3880])}), Arr({V(A.to_stay_), V(K[3881])})}), A.map_, {Fn(F_fn_1514, P0)})});
}

/* line 4738 */
static FVal F_fn_1519(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(Get(d_, A.reacts_), A.removes_), A.splice_, {P0->V[0], FVal(1.)});
	return FVal();
}

/* line 4738 */
static FVal F_fn_1518(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {V(K[3815]), Fn(F_fn_1519, P0)});
}

/* line 4738 */
static FVal F_fn_1521(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = GetAt(Get(Get(d_, A.reacts_), A.removes_), P1->V[0]), Put(T1, A.count_, FVal(JsMax({1., JsRound(Num(P0->V[0]))}))));
	return FVal();
}

/* line 4738 */
static FVal F_fn_1520(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3591 = NewEnv(P0, 1);
	E3591->V[0] = C[0];
	return Call(P1->V[4], {V(K[3888]), Fn(F_fn_1521, E3591), (Add(V(A.rc_), P0->V[0]))});
}

/* line 4738 */
static FVal F_fn_1523(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(Get(d_, A.reacts_), A.removes_), P1->V[0]), A.tags_, Obj({{A.any_, P0->V[0]}}));
	return FVal();
}

/* line 4738 */
static FVal F_fn_1522(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3593 = NewEnv(P0, 1);
	E3593->V[0] = C[0];
	return Call(P1->V[4], {V(K[3889]), Fn(F_fn_1523, E3593)});
}

/* line 4738 */
static FVal F_fn_1517(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E3588 = NewEnv(P0, 1);
	const FVal& c_ = C[0];
	E3588->V[0] = C[1];
	return Do(F_html, {Tpl(642), P->Line_, (Add(V(A.r_), E3588->V[0])), Fn(F_fn_1518, E3588), (Truthy(Get(c_, A.count_)) ? Do(F_html, {Tpl(643), P->SayNum_, Get(c_, A.count_), Fn(F_fn_1520, E3588)}) : V(A.every_)), P->Tags_, (T2 = (T1 = Get(c_, A.tags_), IsNil(T1) ? FVal() : Get(T1, A.any_)), Truthy(T2) ? T2 : NewArr()), Do(F_TAG_LIST, {}), Fn(F_fn_1522, E3588), P->Line_});
}

/* line 4738 */
static FVal F_fn_1526(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(Get(d_, A.reacts_), A.immune_to_), A.splice_, {P0->V[0], FVal(1.)});
	return FVal();
}

/* line 4738 */
static FVal F_fn_1525(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {V(K[3815]), Fn(F_fn_1526, P0)});
}

/* line 4738 */
static FVal F_fn_1528(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(Get(d_, A.reacts_), A.immune_to_), P1->V[0]), A.tags_, Obj({{A.any_, P0->V[0]}}));
	return FVal();
}

/* line 4738 */
static FVal F_fn_1527(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3598 = NewEnv(P0, 1);
	E3598->V[0] = C[0];
	return Call(P1->V[4], {V(K[3891]), Fn(F_fn_1528, E3598)});
}

/* line 4738 */
static FVal F_fn_1524(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E3595 = NewEnv(P0, 1);
	const FVal& c_ = C[0];
	E3595->V[0] = C[1];
	return Do(F_html, {Tpl(644), P->Line_, (Add(V(A.i_), E3595->V[0])), Fn(F_fn_1525, E3595), P->Tags_, (T2 = (T1 = Get(c_, A.tags_), IsNil(T1) ? FVal() : Get(T1, A.any_)), Truthy(T2) ? T2 : NewArr()), Do(F_TAG_LIST, {}), Fn(F_fn_1527, E3595), P->Line_});
}

/* line 4738 */
static FVal F_fn_1530(const FCall& C)
{
	FVal T1, T2;
	const FVal& d_ = C[0];
	Send((T1 = Get(d_, A.reacts_), T2 = Get(T1, A.removes_), Truthy(T2) ? T2 : Put(T1, A.removes_, NewArr())), A.push_, {Obj({{A.tags_, Obj({{A.any_, Arr({V(A.wound_)})}})}, {A.count_, FVal(1.)}})});
	return FVal();
}

/* line 4738 */
static FVal F_fn_1529(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {V(K[3893]), Fn(F_fn_1530, P0)});
}

/* line 4738 */
static FVal F_fn_1532(const FCall& C)
{
	FVal T1, T2;
	const FVal& d_ = C[0];
	Send((T1 = Get(d_, A.reacts_), T2 = Get(T1, A.immune_to_), Truthy(T2) ? T2 : Put(T1, A.immune_to_, NewArr())), A.push_, {Obj({{A.tags_, Obj({{A.any_, Arr({V(A.fear_)})}})}})});
	return FVal();
}

/* line 4738 */
static FVal F_fn_1531(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {V(K[3895]), Fn(F_fn_1532, P0)});
}

/* reacts, line 4738 */
static FVal F_reacts_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	return Do(F_html, {Tpl(641), Send((T1 = Get(Get(P0->V[2], A.reacts_), A.removes_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_1517, P0)}), Send((T2 = Get(Get(P0->V[2], A.reacts_), A.immune_to_), Truthy(T2) ? T2 : NewArr()), A.map_, {Fn(F_fn_1524, P0)}), Call(P0->V[9], {V(K[3892]), Fn(F_fn_1529, P0)}), Call(P0->V[9], {V(K[3894]), Fn(F_fn_1531, P0)})});
}

/* line 4739 */
static FVal F_fn_1534(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return FVal((Same(GetAt(m_, 0.), Get(P0->V[0], A.on_))));
}

/* line 4739 */
static FVal F_fn_1537(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.starts_), P1->V[1]), A.on_, P0->V[0]);
	return FVal();
}

/* act, line 4739 */
static FVal F_act_96(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[4], {V(K[3899]), Fn(F_fn_1537, P0)});
}

/* line 4739 */
static FVal F_fn_1536(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3608 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E3608->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Obj({{A.label_, Do(F_title, {t_})}, {A.on_, FVal((Same(E3608->V[0], Get(P0->V[0], A.on_))))}, {A.act_, Fn(F_act_96, E3608)}});
}

/* line 4739 */
static FVal F_fn_1535(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(P->MOMENTS_, A.map_, {Fn(F_fn_1536, P0)});
}

/* line 4739 */
static FVal F_fn_1539(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.starts_), P1->V[1]), A.effect_, P0->V[0]);
	return FVal();
}

/* line 4739 */
static FVal F_fn_1538(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3611 = NewEnv(P0, 1);
	E3611->V[0] = C[0];
	return Call(P1->V[4], {V(K[3900]), Fn(F_fn_1539, E3611)});
}

/* line 4739 */
static FVal F_fn_1542(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	if (Truthy(P0->V[0]))
	{
		Put(GetAt(Get(d_, A.starts_), P1->V[1]), A.whom_, P0->V[0]);
	}
	else
	{
		(Del(GetAt(Get(d_, A.starts_), P1->V[1]), A.whom_));
	}
	return FVal();
}

/* act, line 4739 */
static FVal F_act_97(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[4], {V(K[3906]), Fn(F_fn_1542, P0)});
}

/* line 4739 */
static FVal F_fn_1541(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3614 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E3614->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Obj({{A.label_, t_}, {A.act_, Fn(F_act_97, E3614)}});
}

/* line 4739 */
static FVal F_fn_1540(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Arr({Arr({V(K[5]), V(K[3903])}), Arr({V(A.source_), V(K[3904])}), Arr({V(A.striker_), V(K[3905])})}), A.map_, {Fn(F_fn_1541, P0)});
}

/* line 4739 */
static FVal F_fn_1533(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	FEnvPtr E3605 = NewEnv(P0, 2);
	E3605->V[0] = C[0];
	E3605->V[1] = C[1];
	return Do(F_html, {Tpl(646), P->Line_, E3605->V[1], Call(P0->V[8], {V(A.starts_), E3605->V[1]}), Do(F_tokMenu, {(T2 = (T1 = Send(P->MOMENTS_, A.find_, {Fn(F_fn_1534, E3605)}), IsNil(T1) ? FVal() : GetAt(T1, FVal(1.))), Truthy(T2) ? T2 : Get(E3605->V[0], A.on_)), Fn(F_fn_1535, E3605)}), P->Ref_, Get(E3605->V[0], A.effect_), Fn(F_fn_1538, E3605), Do(F_tokMenu, {(T3 = GetAt(Obj({{A.striker_, V(K[3901])}, {A.source_, V(K[1083])}}), Get(E3605->V[0], A.whom_)), Truthy(T3) ? T3 : V(K[3902])), Fn(F_fn_1540, E3605)}), P->Line_});
}

/* line 4739 */
static FVal F_fn_1544(const FCall& C)
{
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.starts_), Send(T1, A.push_, {Obj({{A.on_, V(A.over_)}, {A.effect_, Do(F_like, {V(A.effect_)})}})}));
	return FVal();
}

/* line 4739 */
static FVal F_fn_1543(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {V(K[3907]), Fn(F_fn_1544, P0)});
}

/* starts, line 4739 */
static FVal F_starts_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_html, {Tpl(645), Send(Get(P0->V[2], A.starts_), A.map_, {Fn(F_fn_1533, P0)}), Call(P0->V[7], {V(A.starts_)}), Call(P0->V[9], {V(A.Another_), Fn(F_fn_1543, P0)})});
}

/* line 4740 */
static FVal F_fn_1547(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& d_ = C[0];
	(T1 = GetAt(Get(d_, A.shows_), P1->V[1]), Put(T1, A.cue_, (T2 = Do(F_slug, {Get(Get(P0->V[0], A.target_), A.value_)}), Truthy(T2) ? T2 : V(A.cue_))));
	return FVal();
}

/* line 4740 */
static FVal F_fn_1546(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3621 = NewEnv(P0, 1);
	E3621->V[0] = C[0];
	return Call(P1->V[4], {V(K[3914]), Fn(F_fn_1547, E3621), (Add(V(A.cue_), P0->V[1]))});
}

/* line 4740 */
static FVal F_fn_1548(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& m_ = C[0];
	return FVal((Same(GetAt(m_, 0.), (T1 = Get(P0->V[0], A.on_), Truthy(T1) ? T1 : V(A.applied_)))));
}

/* line 4740 */
static FVal F_fn_1550(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	(Del(GetAt(Get(d_, A.shows_), P0->V[1]), A.on_));
	Put(GetAt(Get(d_, A.shows_), P0->V[1]), A.lasts_, FVal(true));
	return FVal();
}

/* act, line 4740 */
static FVal F_act_98(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {V(K[3914]), Fn(F_fn_1550, P0)});
}

/* line 4740 */
static FVal F_fn_1552(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	(Del(GetAt(Get(d_, A.shows_), P1->V[1]), A.lasts_));
	Put(GetAt(Get(d_, A.shows_), P1->V[1]), A.on_, P0->V[0]);
	return FVal();
}

/* act, line 4740 */
static FVal F_act_99(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[4], {V(K[3914]), Fn(F_fn_1552, P0)});
}

/* line 4740 */
static FVal F_fn_1551(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3627 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E3627->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Obj({{A.label_, (Add(V(K[1623]), t_))}, {A.act_, Fn(F_act_99, E3627)}});
}

/* line 4740 */
static FVal F_fn_1549(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return FArrB().Add(Obj({{A.label_, V(K[3917])}, {A.act_, Fn(F_act_98, P0)}})).Spread(Send(Send(P->MOMENTS_, A.slice_, {FVal(0.), FVal(5.)}), A.map_, {Fn(F_fn_1551, P0)})).End();
}

/* line 4740 */
static FVal F_fn_1555(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	if (Truthy(P0->V[0]))
	{
		Put(GetAt(Get(d_, A.shows_), P1->V[1]), A.for_, P0->V[0]);
	}
	else
	{
		(Del(GetAt(Get(d_, A.shows_), P1->V[1]), A.for_));
	}
	return FVal();
}

/* act, line 4740 */
static FVal F_act_100(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[4], {V(K[3914]), Fn(F_fn_1555, P0)});
}

/* line 4740 */
static FVal F_fn_1554(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3631 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E3631->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Obj({{A.label_, t_}, {A.act_, Fn(F_act_100, E3631)}});
}

/* line 4740 */
static FVal F_fn_1553(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Arr({Arr({V(K[5]), V(K[3513])}), Arr({V(A.source_), V(K[3919])})}), A.map_, {Fn(F_fn_1554, P0)});
}

/* line 4740 */
static FVal F_fn_1545(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3620 = NewEnv(P0, 2);
	E3620->V[0] = C[0];
	E3620->V[1] = C[1];
	return Do(F_html, {Tpl(648), P->Line_, E3620->V[1], Call(P0->V[8], {V(A.shows_), E3620->V[1]}), Obj({{A.width_, (Add(FVal(JsMax({8., (LenN(Get(E3620->V[0], A.cue_)) + 2.)})), V(A.ch_)))}, {A.color_, V(K[3912])}, {A.maxWidth_, V(K[3913])}}), Get(E3620->V[0], A.cue_), Fn(F_fn_1546, E3620), Do(F_tokMenu, {(Truthy(Get(E3620->V[0], A.lasts_)) ? V(K[3915]) : (Add(V(K[3916]), (T1 = Send(P->MOMENTS_, A.find_, {Fn(F_fn_1548, E3620)}), IsNil(T1) ? FVal() : GetAt(T1, FVal(1.)))))), Fn(F_fn_1549, E3620)}), Do(F_tokMenu, {(Is(Get(E3620->V[0], A.for_), A.source_) ? V(K[1083]) : V(K[3918])), Fn(F_fn_1553, E3620)}), P->Line_});
}

/* line 4740 */
static FVal F_fn_1557(const FCall& C)
{
	const FVal& d_ = C[0];
	Send(Get(d_, A.shows_), A.push_, {Obj({{A.cue_, V(A.sparkle_)}, {A.on_, V(A.applied_)}, {A.at_, V(A.target_)}})});
	return FVal();
}

/* line 4740 */
static FVal F_fn_1556(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {V(K[3921]), Fn(F_fn_1557, P0)});
}

/* shows, line 4740 */
static FVal F_shows_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_html, {Tpl(647), Send(Get(P0->V[2], A.shows_), A.map_, {Fn(F_fn_1545, P0)}), Call(P0->V[9], {V(K[3920]), Fn(F_fn_1556, P0)})});
}

/* line 4742 */
static FVal F_fn_1559(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& d_ = C[0];
	Put(d_, A.lifetime_, P0->V[0]);
	if (Is(P0->V[0], A.timed_))
	{
		(T1 = d_, T2 = Get(T1, A.seconds_), IsNil(T2) ? Put(T1, A.seconds_, FVal(5.)) : T2);
	}
	else
	{
		(Del(d_, A.seconds_));
	}
	if (Is(P0->V[0], A.instant_))
	{
		(Del(d_, A.period_));
		(Del(d_, A.at_once_));
		(Del(d_, A.final_tick_));
	}
	else
	{
		if (((Truthy((T3 = Get(d_, A.on_tick_), IsNil(T3) ? FVal() : FVal(LenN(T3)))) && !Truthy(Get(d_, A.period_))) && !Truthy(Get(d_, A.at_once_))))
		{
			Put(d_, A.period_, FVal(1.));
		}
	}
	return FVal();
}

/* line 4742 */
static FVal F_fn_1558(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3636 = NewEnv(P0, 1);
	E3636->V[0] = C[0];
	return Call(P0->V[4], {V(K[3927]), Fn(F_fn_1559, E3636)});
}

/* line 4743 */
static FVal F_fn_1561(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.seconds_, FVal(JsMax({0.1, Num(P0->V[0])})));
	return FVal();
}

/* line 4743 */
static FVal F_fn_1560(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3639 = NewEnv(P0, 1);
	E3639->V[0] = C[0];
	return Call(P0->V[4], {V(K[3932]), Fn(F_fn_1561, E3639), V(A.sec_)});
}

/* line 4744 */
static FVal F_fn_1563(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.period_, FVal(JsMax({0.05, Num(P0->V[0])})));
	return FVal();
}

/* line 4744 */
static FVal F_fn_1562(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3641 = NewEnv(P0, 1);
	E3641->V[0] = C[0];
	return Call(P0->V[4], {V(K[3938]), Fn(F_fn_1563, E3641), V(A.per_)});
}

/* line 4744 */
static FVal F_fn_1565(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.period_));
	Put(d_, A.at_once_, FVal(true));
	return FVal();
}

/* line 4744 */
static FVal F_fn_1564(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {V(K[3939]), Fn(F_fn_1565, P0)});
}

/* line 4744 */
static FVal F_fn_1567(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.period_, FVal(1.));
	(Del(d_, A.at_once_));
	return FVal();
}

/* line 4744 */
static FVal F_fn_1566(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {V(K[3942]), Fn(F_fn_1567, P0)});
}

/* line 4744 */
static FVal F_fn_1569(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	if (Truthy(P0->V[0]))
	{
		Put(d_, A.at_once_, FVal(true));
	}
	else
	{
		(Del(d_, A.at_once_));
	}
	return FVal();
}

/* line 4744 */
static FVal F_fn_1568(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3647 = NewEnv(P0, 1);
	E3647->V[0] = C[0];
	return Call(P0->V[4], {V(K[3945]), Fn(F_fn_1569, E3647)});
}

/* line 4744 */
static FVal F_fn_1571(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	if (Is(P0->V[0], A.tick_first_))
	{
		Put(d_, A.final_tick_, P0->V[0]);
	}
	else
	{
		(Del(d_, A.final_tick_));
	}
	return FVal();
}

/* line 4744 */
static FVal F_fn_1570(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3649 = NewEnv(P0, 1);
	E3649->V[0] = C[0];
	return Call(P0->V[4], {V(K[3947]), Fn(F_fn_1571, E3649)});
}

/* line 4745 */
static FVal F_fn_1572(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Do(F_html, {Tpl(656), P->Part_, k_, k_, P0->V[0], P0->V[1], (Call(GetAt(P0->V[11], k_), {})), P->Part_});
}

/* act, line 4745 */
static FVal F_act_101(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {(Add((Add(V(K[3127]), Send(Get(GetAt(P->PART_, P0->V[0]), A.title_), A.toLowerCase_, {}))), V(K[1552]))), Get(GetAt(P->PART_, P0->V[0]), A.add_)});
}

/* line 4745 */
static FVal F_fn_1574(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3653 = NewEnv(P0, 1);
	E3653->V[0] = C[0];
	return Obj({{A.label_, Get(GetAt(P->PART_, E3653->V[0]), A.title_)}, {A.sub_, Get(GetAt(P->PART_, E3653->V[0]), A.sub_)}, {A.icon_, Get(GetAt(P->PART_, E3653->V[0]), A.icon_)}, {A.act_, Fn(F_act_101, E3653)}});
}

/* line 4745 */
static FVal F_fn_1573(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Send(P0->V[3], A.map_, {Fn(F_fn_1574, P0)}), Obj({{A.width_, FVal(300.)}})});
}

/* EffectParts, line 4727 */
FVal F_EffectParts(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E3501 = NewEnv(nullptr, 12);
	const FVal Q1 = C[0];
	E3501->V[0] = Get(Q1, A.kind_);
	E3501->V[1] = Get(Q1, A.id_);
	E3501->V[2] = Get(Q1, A.r_);
	FVal has_ = Send(Keys(P->PART_), A.filter_, {Fn(F_fn_1448, E3501)});
	E3501->V[3] = Send(Keys(P->PART_), A.filter_, {Fn(F_fn_1449, E3501)});
	FVal inst_ = FVal((Is(Get(E3501->V[2], A.lifetime_), A.instant_) || !Truthy(Get(E3501->V[2], A.lifetime_))));
	E3501->V[4] = Fn(F_up_5, E3501);
	E3501->V[5] = Obj({{A.w_, Get(P->S_, A.world_)}, {A.who_, Get(Get(P->S_, A.world_), A.who_)}});
	E3501->V[6] = (T1 = Get(E3501->V[2], A.stacking_), Truthy(T1) ? T1 : NewObj());
	E3501->V[7] = Fn(F_probs_1, E3501);
	E3501->V[8] = Fn(F_del_1, E3501);
	E3501->V[9] = Fn(F_more_1, E3501);
	E3501->V[10] = Fn(F_pick_3, E3501);
	E3501->V[11] = Obj({{A.on_tick_, Fn(F_on_tick_1, E3501)}, {A.while_active_, Fn(F_while_active_1, E3501)}, {A.stacking_, Fn(F_stacking_1, E3501)}, {A.gives_, Fn(F_gives_1, E3501)}, {A.alters_, Fn(F_alters_1, E3501)}, {A.needs_, Fn(F_needs_1, E3501)}, {A.reacts_, Fn(F_reacts_1, E3501)}, {A.starts_, Fn(F_starts_1, E3501)}, {A.shows_, Fn(F_shows_2, E3501)}});
	return Do(F_html, {Tpl(649), Do(F_icon, {V(A.clock_)}), P->Seg_, (T2 = Get(E3501->V[2], A.lifetime_), Truthy(T2) ? T2 : V(A.instant_)), Fn(F_fn_1558, E3501), Arr({Arr({V(A.instant_), V(K[1720])}), Arr({V(A.timed_), V(K[3928])}), Arr({V(A.endless_), V(K[1719])})}), (Is(Get(E3501->V[2], A.lifetime_), A.timed_) ? Do(F_html, {Tpl(650), P->SayNum_, Get(E3501->V[2], A.seconds_), Fn(F_fn_1560, E3501)}) : FVal(false)), (!Truthy(inst_) ? (Truthy((T3 = Get(E3501->V[2], A.on_tick_), IsNil(T3) ? FVal() : FVal(LenN(T3)))) ? Do(F_html, {Tpl(651), (Truthy(Get(E3501->V[2], A.period_)) ? Do(F_html, {Tpl(652), P->SayNum_, Get(E3501->V[2], A.period_), Fn(F_fn_1562, E3501), Fn(F_fn_1564, E3501)}) : Do(F_html, {Tpl(653), Fn(F_fn_1566, E3501)})), (T4 = Get(E3501->V[2], A.period_), Truthy(T4) ? Do(F_html, {Tpl(654), P->Switch_, Get(E3501->V[2], A.at_once_), Fn(F_fn_1568, E3501), (Is(Get(E3501->V[2], A.lifetime_), A.timed_) ? Do(F_html, {Tpl(655), P->Seg_, (T5 = Get(E3501->V[2], A.final_tick_), Truthy(T5) ? T5 : V(A.expiry_first_)), Fn(F_fn_1570, E3501), Arr({Arr({V(A.tick_first_), V(A.counts_)}), Arr({V(A.expiry_first_), V(K[3948])})})}) : FVal(false))}) : T4)}) : Null) : FVal(false)), Call(E3501->V[7], {V(A.seconds_)}), Call(E3501->V[7], {V(A.period_)}), Send(has_, A.map_, {Fn(F_fn_1572, E3501)}), Fn(F_fn_1573, E3501), Do(F_icon, {V(A.plus_)})});
}

/* line 4749 */
static FVal F_fn_1575(const FCall& C)
{
	const FVal& a_ = C[0];
	return Get(a_, A.at_);
}

/* line 4750 */
static FVal F_fn_1576(const FCall& C)
{
	FVal T1;
	const FVal& c_ = C[0];
	return FVal(((!IsType(Get(c_, A.amount_), A.number_) && Is((T1 = Get(c_, A.amount_), IsNil(T1) ? FVal() : Get(T1, A.given_)), A.power_)) || (Gt(Get(c_, A.amount_), 0.))));
}

/* line 4750 */
static FVal F_fn_1577(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_simEffect, {P0->V[1], Obj({{A.target_, P0->V[5]}, {A.apps_, Get(P0->V[3], A.apps_)}, {A.until_, P0->V[4]}, {A.guards_, Get(P0->V[3], A.guards_)}})});
}

/* line 4751 */
static FVal F_fn_1578(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& dt_ = C[0];
	FVal n_ = (Add(Get(P0->V[3], A.head_), dt_));
	Do(F_setUi, {P0->V[0], P0->V[1], ((Ge(n_, P0->V[4])) ? Obj({{A.head_, FVal(0.)}, {A.play_, FVal((!Same(Get(P0->V[3], A.loop_), FVal(false))))}}) : Obj({{A.head_, n_}}))});
	return FVal();
}

/* line 4752 */
static FVal F_fn_1580(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal v_ = GetAt(GetAt(P0->V[0], 0.), 1.);
	for (FIter Q1(P0->V[0]); Q1.Next();)
	{
		FVal p_ = Q1.Value;
		{
			if ((Le(GetAt(p_, 0.), P1->V[9])))
			{
				(v_ = GetAt(p_, 1.));
			}
		}
	}
	return v_;
}

/* line 4752 */
static FVal F_fn_1579(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3660 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	FVal a_ = ItemAt(Q1, 0);
	E3660->V[0] = ItemAt(Q1, 1);
	return Arr({a_, Call(Fn(F_fn_1580, E3660), {})});
}

/* line 4752 */
static FVal F_fn_1581(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& b_ = C[0];
	return FVal(((Le((Num(Get(b_, A.a_)) / 1000.), P0->V[9])) && (Lt(P0->V[9], (Num(Get(b_, A.b_)) / 1000.)))));
}

/* line 4752 */
static FVal F_fn_1582(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return FVal((((Le((Num(Get(l_, A.t_)) / 1000.), P0->V[9])) && ((Num(P0->V[9]) - (Num(Get(l_, A.t_)) / 1000.)) < 0.9)) && Is(Get(l_, A.type_), A.tick_)));
}

/* line 4753 */
static FVal F_fn_1583(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return FVal((Is(Get(l_, A.type_), A.tick_) && (Same(Get(l_, A.a_), P0->V[7]))));
}

/* line 4753 */
static FVal F_fn_1584(const FCall& C)
{
	const FVal& l_ = C[0];
	return Get(l_, A.by_);
}

/* who, line 4753 */
static FVal F_who_3(const FCall& C)
{
	const FVal& s_ = C[0];
	return Send(P->W_, A.name_, {Get(P->S_, A.world_), s_});
}

/* line 4754 */
static FVal F_fn_1585(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.apps_, FArrB().Spread(Get(P0->V[3], A.apps_)).Add(Obj({{A.id_, FVal(DateNow())}, {A.at_, FVal((JsRound((Num(Do(F_clamp, {P0->V[9], FVal(0.), P0->V[4]})) * 4.)) / 4.))}, {A.source_, P0->V[2]}})).End()}})});
}

/* line 4754 */
static FVal F_fn_1588(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FEnv* const P4 = P3->Up;
	const FVal& q_ = C[0];
	return ((Same(Get(q_, A.id_), Get(P2->V[0], A.id_))) ? FObjB().Spread(q_).Set(A.at_, Do(F_clamp, {FVal((JsRound((((((Num(Get(P0->V[0], A.x_)) - Num(Get(P1->V[0], A.left_))) - 9.) / (Num(Get(P1->V[0], A.width_)) - 18.)) * Num(P4->V[4])) * 4.)) / 4.)), FVal(0.), P4->V[4]})).End() : q_);
}

/* move, line 4754 */
static FVal F_move_21(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FEnvPtr E3672 = NewEnv(P0, 1);
	E3672->V[0] = C[0];
	return Do(F_setUi, {P3->V[0], P3->V[1], Obj({{A.apps_, Send(Get(P3->V[3], A.apps_), A.map_, {Fn(F_fn_1588, E3672)})}})});
}

/* line 4754 */
static FVal F_fn_1587(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3671 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	if (Truthy(Get(e_, A.button_)))
	{
		return FVal();
	}
	Send(e_, A.stopPropagation_, {});
	E3671->V[0] = Send(Get(Get(e_, A.currentTarget_), A.parentElement_), A.getBoundingClientRect_, {});
	Do(F_drag, {e_, Obj({{A.threshold_, FVal(3.)}, {A.cursor_, V(K[241])}, {A.move_, Fn(F_move_21, E3671)}})});
	return FVal();
}

/* line 4754 */
static FVal F_fn_1591(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	return ((Same(Get(q_, A.id_), Get(P1->V[0], A.id_))) ? FObjB().Spread(q_).Set(A.source_, P0->V[0]).End() : q_);
}

/* act, line 4754 */
static FVal F_act_102(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	return Do(F_setUi, {P3->V[0], P3->V[1], Obj({{A.apps_, Send(Get(P3->V[3], A.apps_), A.map_, {Fn(F_fn_1591, P0)})}})});
}

/* line 4754 */
static FVal F_fn_1590(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E3675 = NewEnv(P0, 1);
	E3675->V[0] = C[0];
	return Obj({{A.label_, (Add(V(K[3958]), Call(P2->V[11], {E3675->V[0]})))}, {A.on_, FVal((Same(Get(P0->V[0], A.source_), E3675->V[0])))}, {A.act_, Fn(F_act_102, E3675)}});
}

/* line 4754 */
static FVal F_fn_1592(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((!Same(Get(q_, A.id_), Get(P0->V[0], A.id_))));
}

/* act, line 4754 */
static FVal F_act_103(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Do(F_setUi, {P2->V[0], P2->V[1], Obj({{A.apps_, Send(Get(P2->V[3], A.apps_), A.filter_, {Fn(F_fn_1592, P0)})}})});
}

/* line 4754 */
static FVal F_fn_1589(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	Send(e_, A.preventDefault_, {});
	Do(F_menu, {Get(e_, A.currentTarget_), FArrB().Spread(Send(Send(Do(F_uniq, {FArrB().Spread(Send(Do(F_people, {}), A.slice_, {FVal(0.), FVal(3.)})).Add(Do(F_foeOf, {Get(P->S_, A.world_)})).End()}), A.filter_, {W.Boolean_}), A.map_, {Fn(F_fn_1590, P0)})).Add(V(K[190])).Add(Obj({{A.label_, V(A.Remove_)}, {A.icon_, V(A.trash_)}, {A.danger_, FVal(true)}, {A.act_, Fn(F_act_103, P0)}})).End()});
	return FVal();
}

/* line 4754 */
static FVal F_fn_1586(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3670 = NewEnv(P0, 1);
	E3670->V[0] = C[0];
	return Do(F_html, {Tpl(658), Get(E3670->V[0], A.id_), Obj({{A.left_, Call(P0->V[0], {Get(E3670->V[0], A.at_)})}, {K[235], Do(F_sourceTone, {Get(E3670->V[0], A.source_)})}}), Cat({Call(P1->V[11], {Get(E3670->V[0], A.source_)}), V(K[2436]), Do(F_fmt, {Get(E3670->V[0], A.at_)}), V(K[3955])}), Cat({V(K[3956]), Call(P1->V[11], {Get(E3670->V[0], A.source_)}), V(K[2436]), Do(F_fmt, {Get(E3670->V[0], A.at_)}), V(K[3957])}), Fn(F_fn_1587, E3670), Fn(F_fn_1589, E3670)});
}

/* items, line 4754 */
static FVal F_items_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3669 = NewEnv(P0, 1);
	E3669->V[0] = C[0];
	return Send(Get(P0->V[3], A.apps_), A.map_, {Fn(F_fn_1586, E3669)});
}

/* line 4755 */
static FVal F_fn_1593(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return FVal((Le(Get(GetAt(l_, (LenN(l_) - 1.)), A.b_), Get(P0->V[0], A.a_))));
}

/* line 4755 */
static FVal F_fn_1596(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& t_ = C[0];
	return Do(F_html, {Tpl(660), t_, Obj({{A.left_, (Add(FVal((((Num(t_) - Num(Get(P0->V[0], A.a_))) / Num((T1 = FVal((Num(Get(P0->V[0], A.b_)) - Num(Get(P0->V[0], A.a_)))), Truthy(T1) ? T1 : FVal(1.)))) * 100.)), V(K[29])))}})});
}

/* line 4755 */
static FVal F_fn_1595(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FEnvPtr E3686 = NewEnv(P0, 1);
	E3686->V[0] = C[0];
	return Do(F_html, {Tpl(659), Get(E3686->V[0], A.id_), Do(F_cx, {V(A.bar_), ((Gt((Num(Get(E3686->V[0], A.a_)) / 1000.), P3->V[9])) ? V(A.ghosted_) : FVal(false))}), Obj({{A.left_, Call(P0->V[0], {FVal((Num(Get(E3686->V[0], A.a_)) / 1000.))})}, {A.width_, Call(P0->V[1], {FVal((Num(Get(E3686->V[0], A.a_)) / 1000.)), FVal((Num(Get(E3686->V[0], A.b_)) / 1000.))})}, {K[235], Do(F_sourceTone, {Get(E3686->V[0], A.source_)})}}), Call(P3->V[11], {Get(E3686->V[0], A.source_)}), (Is(Get(E3686->V[0], A.why_), A.pushed_) ? V(K[3960]) : V(K[5])), Send(Get(E3686->V[0], A.ticks_), A.map_, {Fn(F_fn_1596, E3686)})});
}

/* items, line 4755 */
static FVal F_items_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3685 = NewEnv(P0, 2);
	E3685->V[0] = C[0];
	E3685->V[1] = C[1];
	return Send(P0->V[0], A.map_, {Fn(F_fn_1595, E3685)});
}

/* line 4755 */
static FVal F_fn_1594(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3684 = NewEnv(P0, 1);
	E3684->V[0] = C[0];
	const FVal& i_ = C[1];
	return Send(P1->V[10], A.push_, {Obj({{A.id_, (Add(V(A.s_), i_))}, {A.h_, FVal(26.)}, {A.label_, ((LenN(P0->V[0]) > 1.) ? Cat({V(K[3959]), (Add(i_, FVal(1.)))}) : V(A.Active_))}, {A.items_, Fn(F_items_2, E3684)}})});
}

/* line 4756 */
static FVal F_fn_1597(const FCall& C)
{
	const FVal& p_ = C[0];
	return GetAt(p_, 1.);
}

/* line 4756 */
static FVal F_fn_1598(const FCall& C)
{
	const FVal& p_ = C[0];
	return GetAt(p_, 1.);
}

/* line 4756 */
static FVal F_fn_1599(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& p_ = C[0];
	return Cat({FVal(((Num(GetAt(p_, 0.)) / Num(P3->V[4])) * 1000.)), V(K[6]), FVal((100. - (((Num(GetAt(p_, 1.)) - Num(P1->V[0])) / (Num(P1->V[1]) - Num(P1->V[0]))) * 100.)))});
}

/* line 4756 */
static FVal F_fn_1600(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& p_ = C[0];
	return Cat({FVal(((Num(GetAt(p_, 0.)) / Num(P3->V[4])) * 1000.)), V(K[6]), FVal((100. - (((Num(GetAt(p_, 1.)) - Num(P1->V[0])) / (Num(P1->V[1]) - Num(P1->V[0]))) * 100.)))});
}

/* line 4756 */
static FVal F_fn_1601(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	const FVal& l_ = C[0];
	return ((Is(Get(l_, A.type_), A.tick_) && (Same(Get(l_, A.a_), P2->V[0]))) ? (T1 = Get(l_, A.by_), Truthy(T1) ? T1 : Get(l_, A.guarded_)) : FVal(false));
}

/* line 4756 */
static FVal F_fn_1602(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(663), i_, Do(F_cx, {V(A.tickno_), ((Lt(Get(l_, A.by_), 0.)) ? V(A.neg_) : V(A.pos_))}), Obj({{A.left_, Call(P0->V[0], {FVal((Num(Get(l_, A.t_)) / 1000.))})}, {A.bottom_, (Add(FVal((4. + ((Mod(Num(i_), 2.)) * 11.))), V(A.px_)))}}), ((Truthy(Get(l_, A.guarded_)) || Truthy(Get(l_, A.soaked_))) ? Cat({V(K[3970]), Do(F_fmt, {Get(l_, A.want_)}), (Truthy(Get(l_, A.guarded_)) ? Cat({V(K[3971]), Do(F_fmt, {Get(l_, A.guarded_)})}) : V(K[5])), (Truthy(Get(l_, A.soaked_)) ? Cat({V(K[3972]), Do(F_fmt, {Get(l_, A.soaked_)})}) : V(K[5]))}) : FVal()), Do(F_signed, {Get(l_, A.by_), FVal(1.)})});
}

/* items, line 4756 */
static FVal F_items_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E3692 = NewEnv(P0, 1);
	E3692->V[0] = C[0];
	return Do(F_html, {Tpl(662), Cat({V(K[3968])}), (Add((Add(V(A.M_), Send(Send(P1->V[1], A.map_, {Fn(F_fn_1599, E3692)}), A.join_, {V(A.L_)}))), V(K[3969]))), P0->V[2], (Add(V(A.M_), Send(Send(P1->V[1], A.map_, {Fn(F_fn_1600, E3692)}), A.join_, {V(A.L_)}))), P0->V[2], Send(Send(Send(Get(P2->V[8], A.log_), A.filter_, {Fn(F_fn_1601, E3692)}), A.slice_, {FVal(0.), FVal(60.)}), A.map_, {Fn(F_fn_1602, E3692)})});
}

/* line 4757 */
static FVal F_fn_1603(const FCall& C)
{
	const FVal& l_ = C[0];
	return Get(l_, A.label_);
}

/* line 4757 */
static FVal F_fn_1604(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& l_ = C[0];
	return FVal((Same(Get(l_, A.label_), P1->V[0])));
}

/* line 4757 */
static FVal F_fn_1605(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(665), i_, Obj({{A.left_, Call(P0->V[0], {FVal((Num(Get(l_, A.a_)) / 1000.))})}, {A.width_, Call(P0->V[1], {FVal((Num(Get(l_, A.a_)) / 1000.)), FVal((Num(Get(l_, A.b_)) / 1000.))})}, {K[235], V(K[3974])}})});
}

/* items, line 4757 */
static FVal F_items_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3699 = NewEnv(P0, 2);
	E3699->V[0] = C[0];
	E3699->V[1] = C[1];
	return Send(Send(Get(P1->V[8], A.labels_), A.filter_, {Fn(F_fn_1604, E3699)}), A.map_, {Fn(F_fn_1605, E3699)});
}

/* items, line 4758 */
static FVal F_items_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& at_ = C[0];
	const FVal& wide_ = C[1];
	return Do(F_html, {Tpl(667), Obj({{A.left_, Call(at_, {FVal((Num(Get(P0->V[0], A.a_)) / 1000.))})}, {A.width_, Call(wide_, {FVal((Num(Get(P0->V[0], A.a_)) / 1000.)), FVal(JsMin({Num(P1->V[4]), (Num(Get(P0->V[0], A.b_)) / 1000.)}))})}, {K[235], V(K[1792])}})});
}

/* line 4759 */
static FVal F_fn_1606(const FCall& C)
{
	const FVal& l_ = C[0];
	return Get(l_, A.cue_);
}

/* line 4759 */
static FVal F_fn_1607(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& l_ = C[0];
	return FVal((Same(Get(l_, A.cue_), P1->V[0])));
}

/* line 4759 */
static FVal F_fn_1608(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& i_ = C[1];
	return ((Same(Get(l_, A.a_), Get(l_, A.b_))) ? Do(F_html, {Tpl(669), i_, Obj({{A.left_, Call(P0->V[0], {FVal((Num(Get(l_, A.a_)) / 1000.))})}, {K[235], V(K[3978])}})}) : Do(F_html, {Tpl(670), i_, Obj({{A.left_, Call(P0->V[0], {FVal((Num(Get(l_, A.a_)) / 1000.))})}, {A.width_, Call(P0->V[1], {FVal((Num(Get(l_, A.a_)) / 1000.)), FVal((Num(Get(l_, A.b_)) / 1000.))})}, {K[235], V(K[370])}})}));
}

/* items, line 4759 */
static FVal F_items_6(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3706 = NewEnv(P0, 2);
	E3706->V[0] = C[0];
	E3706->V[1] = C[1];
	return Send(Send(Send(Get(P1->V[8], A.cues_), A.filter_, {Fn(F_fn_1607, E3706)}), A.slice_, {FVal(0.), FVal(60.)}), A.map_, {Fn(F_fn_1608, E3706)});
}

/* line 4760 */
static FVal F_fn_1609(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return FVal(((Le((Num(Get(l_, A.t_)) / 1000.), (Add(P0->V[9], FVal(1e-06))))) && !Is(Get(l_, A.type_), A.start_)));
}

/* line 4760 */
static FVal F_fn_1611(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& c_ = C[0];
	return FVal((T1 = Get(c_, A.attribute_), Same(T1, (T2 = Do(F_rec, {V(A.attribute_), Get(P0->V[6], A.shield_)}), IsNil(T2) ? FVal() : Get(T2, A.cap_id_)))));
}

/* line 4760 */
static FVal F_fn_1610(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& e_ = C[0];
	return (T2 = (T1 = Get(e_, A.alters_), IsNil(T1) ? FVal() : FVal(LenN(T1))), Truthy(T2) ? T2 : Send((T3 = Get(e_, A.while_active_), Truthy(T3) ? T3 : NewArr()), A.some_, {Fn(F_fn_1611, P0)}));
}

/* line 4761 */
static FVal F_fn_1612(const FCall& C)
{
	const FVal& l_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(672), (Add((Add(Get(l_, A.t_), V(K[190]))), i_)), Do(F_cx, {V(A.pop1_), ((Lt(Get(l_, A.by_), 0.)) ? V(A.neg_) : V(A.pos_))}), Obj({{A.left_, (Add(FVal((50. + (((Mod(Num(i_), 3.)) - 1.) * 22.))), V(K[29])))}}), Do(F_signed, {Get(l_, A.by_), FVal(1.)})});
}

/* line 4761 */
static FVal F_fn_1613(const FCall& C)
{
	const FVal& b_ = C[0];
	return Get(b_, A.a_);
}

/* line 4762 */
static FVal F_fn_1614(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.target_, v_}, {A.targetSet_, FVal(true)}})});
}

/* line 4762 */
static FVal F_fn_1615(const FCall& C)
{
	const FVal& o_ = C[0];
	return Arr({o_, Send(Send(Send(P->W_, A.name_, {Get(P->S_, A.world_), o_}), A.split_, {V(K[6])}), A.pop_, {})});
}

/* line 4762 */
static FVal F_fn_1618(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((!Same(q_, Get(P0->V[0], A.id_))));
}

/* act, line 4762 */
static FVal F_act_104(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {P1->V[0], P1->V[1], Obj({{A.guards_, (Truthy(Send(Get(P1->V[3], A.guards_), A.includes_, {Get(P0->V[0], A.id_)})) ? Send(Get(P1->V[3], A.guards_), A.filter_, {Fn(F_fn_1618, P0)}) : FArrB().Spread(Get(P1->V[3], A.guards_)).Add(Get(P0->V[0], A.id_)).End())}})});
}

/* line 4762 */
static FVal F_fn_1617(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3717 = NewEnv(P0, 1);
	E3717->V[0] = C[0];
	return Obj({{A.label_, Get(E3717->V[0], A.title_)}, {A.sub_, GetAt(Send(Do(F_effectSay, {E3717->V[0]}), A.split_, {V(K[1632])}), 0.)}, {A.on_, Send(Get(P0->V[3], A.guards_), A.includes_, {Get(E3717->V[0], A.id_)})}, {A.art_, Do(F_html, {Tpl(677), P->RecArt_, E3717->V[0], FVal(20.)})}, {A.act_, Fn(F_act_104, E3717)}});
}

/* line 4762 */
static FVal F_fn_1616(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Send(P0->V[12], A.map_, {Fn(F_fn_1617, P0)}), Obj({{A.width_, FVal(290.)}})});
}

/* line 4762 */
static FVal F_fn_1619(const FCall& C)
{
	FVal T1;
	const FVal& g_ = C[0];
	return (T1 = Do(F_rec, {V(A.effect_), g_}), IsNil(T1) ? FVal() : Get(T1, A.title_));
}

/* line 4762 */
static FVal F_fn_1620(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return FVal((Same(Get(c_, A.attribute_), P0->V[7])));
}

/* act, line 4763 */
static FVal F_act_105(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.play_, FVal(!Truthy(Get(P0->V[3], A.play_)))}})});
}

/* act, line 4763 */
static FVal F_act_106(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.head_, FVal(0.)}, {A.play_, FVal(false)}})});
}

/* line 4763 */
static FVal F_fn_1621(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.until_, Do(F_clamp, {v_, FVal(1.), FVal(120.)})}})});
}

/* line 4763 */
static FVal F_fn_1622(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.head_, v_}, {A.play_, FVal(false)}})});
}

/* line 4763 */
static FVal F_fn_1623(const FCall& C)
{
	const FVal& v_ = C[0];
	return (Add(Do(F_fmt, {v_}), (Truthy(v_) ? V(K[5]) : V(K[1550]))));
}

/* EffectRun, line 4748 */
FVal F_EffectRun(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13;
	FEnvPtr E3655 = NewEnv(nullptr, 13);
	const FVal Q1 = C[0];
	E3655->V[0] = Get(Q1, A.kind_);
	E3655->V[1] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	E3655->V[2] = Get(Get(P->S_, A.world_), A.who_);
	FVal inst_ = FVal((Is(Get(r_, A.lifetime_), A.instant_) || !Truthy(Get(r_, A.lifetime_))));
	FVal len_ = ((Is(Get(r_, A.lifetime_), A.timed_) && IsType(Get(r_, A.seconds_), A.number_)) ? Get(r_, A.seconds_) : FVal((Truthy(inst_) ? 1. : 8.)));
	E3655->V[3] = Do(F_uiOf, {E3655->V[0], E3655->V[1], Obj({{A.apps_, ((Gt((T1 = Get(r_, A.stacking_), IsNil(T1) ? FVal() : Get(T1, A.max_)), 1.)) ? Arr({Obj({{A.id_, FVal(1.)}, {A.at_, FVal(0.)}, {A.source_, E3655->V[2]}}), Obj({{A.id_, FVal(2.)}, {A.at_, FVal(1.5)}, {A.source_, E3655->V[2]}}), Obj({{A.id_, FVal(3.)}, {A.at_, FVal(2.5)}, {A.source_, Do(F_partner, {E3655->V[2]})}})}) : Arr({Obj({{A.id_, FVal(1.)}, {A.at_, FVal((Truthy(inst_) ? 0.5 : 0.))}, {A.source_, E3655->V[2]}})}))}, {A.head_, FVal(0.)}, {A.target_, Do(F_foeOf, {Get(P->S_, A.world_)})}, {A.guards_, NewArr()}})});
	E3655->V[4] = (T2 = Get(E3655->V[3], A.until_), Truthy(T2) ? T2 : FVal(JsMax({4., JsMin({60., FMath::CeilToDouble((Num((Add(len_, FVal(JsMaxOf(FArrB().Spread(Send(Get(E3655->V[3], A.apps_), A.map_, {Fn(F_fn_1575, E3655)})).Add(FVal(0.)).List()))))) * 1.25))})})));
	FVal box_ = Do(F_useRef, {Null});
	FVal T_ = (Truthy(GetAt(Get(Get(P->S_, A.world_), A.owners_), Get(E3655->V[3], A.target_))) ? Get(E3655->V[3], A.target_) : E3655->V[2]);
	E3655->V[5] = ((Truthy(Send((T3 = Get(r_, A.on_tick_), Truthy(T3) ? T3 : NewArr()), A.some_, {Fn(F_fn_1576, E3655)})) && !Truthy(Get(E3655->V[3], A.targetSet_))) ? E3655->V[2] : T_);
	E3655->V[6] = Do(F_vitals, {Get(P->S_, A.world_), E3655->V[5]});
	E3655->V[7] = Get(E3655->V[6], A.main_);
	E3655->V[8] = Do(F_useMemo, {Fn(F_fn_1577, E3655), Arr({r_, Get(P->S_, A.db_), Get(P->S_, A.world_), JsonText(Get(E3655->V[3], A.apps_)), E3655->V[5], E3655->V[4], Send(Get(E3655->V[3], A.guards_), A.join_, {})})});
	E3655->V[9] = Do(F_clamp, {Get(E3655->V[3], A.head_), FVal(0.), E3655->V[4]});
	Do(F_useTicker, {Get(E3655->V[3], A.play_), Fn(F_fn_1578, E3655)});
	FVal now_ = FromEntries(Send(Entries(Get(E3655->V[8], A.series_)), A.map_, {Fn(F_fn_1579, E3655)}));
	FVal on_ = Send(Get(E3655->V[8], A.bars_), A.filter_, {Fn(F_fn_1581, E3655)});
	FVal recent_ = Send(Get(E3655->V[8], A.log_), A.filter_, {Fn(F_fn_1582, E3655)});
	FVal hpv_ = (T4 = GetAt(now_, E3655->V[7]), IsNil(T4) ? Get(Do(F_attrOf, {Get(P->S_, A.world_), E3655->V[5], E3655->V[7]}), A.value_) : T4);
	FVal hpm_ = Get(Do(F_attrOf, {Get(E3655->V[8], A.w_), E3655->V[5], E3655->V[7]}), A.max_);
	FVal names_ = Obj({{A.applied_, V(A.starts_)}, {A.refused_, V(K[3949])}, {A.refreshed_, V(K[3950])}, {A.over_, V(K[3951])}, {A.removed_, V(K[3952])}});
	FVal tot_ = Do(F_sum, {Send(Send(Get(E3655->V[8], A.log_), A.filter_, {Fn(F_fn_1583, E3655)}), A.map_, {Fn(F_fn_1584, E3655)})});
	E3655->V[10] = NewArr();
	E3655->V[11] = Fn(F_who_3, E3655);
	Send(E3655->V[10], A.push_, {Obj({{A.id_, V(A.apps_)}, {A.h_, FVal(30.)}, {A.label_, Do(F_html, {Tpl(657), Fn(F_fn_1585, E3655), Do(F_icon, {V(A.plus_)})})}, {A.items_, Fn(F_items_1, E3655)}})});
	if (!Truthy(inst_))
	{
		FEnvPtr E3680 = NewEnv(E3655, 1);
		E3680->V[0] = NewArr();
		for (FIter Q2(Get(E3655->V[8], A.bars_)); Q2.Next();)
		{
			FEnvPtr E3681 = NewEnv(E3680, 1);
			E3681->V[0] = Q2.Value;
			FVal k_ = Send(E3680->V[0], A.findIndex_, {Fn(F_fn_1593, E3681)});
			if ((Lt(k_, 0.)))
			{
				(k_ = FVal((Num(Send(E3680->V[0], A.push_, {NewArr()})) - 1.)));
			}
			Send(GetAt(E3680->V[0], k_), A.push_, {E3681->V[0]});
		}
		Send(Send(E3680->V[0], A.slice_, {FVal(0.), FVal(6.)}), A.forEach_, {Fn(F_fn_1594, E3680)});
	}
	for (FIter Q3(Entries(Get(E3655->V[8], A.series_))); Q3.Next();)
	{
		FEnvPtr E3688 = NewEnv(E3655, 2);
		const FVal Q4 = AsList(Q3.Value);
		E3688->V[0] = ItemAt(Q4, 0);
		E3688->V[1] = ItemAt(Q4, 1);
		{
			FEnvPtr E3689 = NewEnv(E3688, 3);
			FVal d_ = Do(F_rec, {V(A.attribute_), E3688->V[0]});
			FVal m_ = Do(F_attrOf, {Get(E3655->V[8], A.w_), E3655->V[5], E3688->V[0]});
			double hi_ = JsMaxOf(FArrB().Spread(Send(E3688->V[1], A.map_, {Fn(F_fn_1597, E3689)})).List());
			double lo_ = JsMinOf(FArrB().Spread(Send(E3688->V[1], A.map_, {Fn(F_fn_1598, E3689)})).List());
			FVal flat_ = FVal((hi_ == lo_));
			E3689->V[0] = FVal((Truthy(flat_) ? (hi_ - 1.) : (lo_ - ((hi_ - lo_) * 0.25))));
			E3689->V[1] = FVal((Truthy(flat_) ? (hi_ + 1.) : (hi_ + ((hi_ - lo_) * 0.3))));
			E3689->V[2] = ((Same(E3688->V[0], E3655->V[7])) ? V(K[2003]) : ((Same(E3688->V[0], Get(E3655->V[6], A.shield_))) ? V(K[2526]) : V(K[437])));
			Send(E3655->V[10], A.push_, {Obj({{A.id_, (Add(V(A.a_), E3688->V[0]))}, {A.h_, FVal(52.)}, {A.label_, Do(F_html, {Tpl(661), (T5 = d_, IsNil(T5) ? FVal() : Get(T5, A.title_)), Do(F_fmt, {GetAt(now_, E3688->V[0]), FVal(2.)})})}, {A.items_, Fn(F_items_3, E3689)}})});
		}
	}
	for (FIter Q5(Do(F_uniq, {Send(Get(E3655->V[8], A.labels_), A.map_, {Fn(F_fn_1603, E3655)})})); Q5.Next();)
	{
		FEnvPtr E3698 = NewEnv(E3655, 1);
		E3698->V[0] = Q5.Value;
		{
			Send(E3655->V[10], A.push_, {Obj({{A.id_, (Add(V(A.l_), E3698->V[0]))}, {A.h_, FVal(24.)}, {A.label_, Do(F_html, {Tpl(664), Do(F_icon, {V(A.tag_), V(A.s_)}), Do(F_words, {E3698->V[0]})})}, {A.items_, Fn(F_items_4, E3698)}})});
		}
	}
	for (FIter Q6(Get(E3655->V[8], A.extra_)); Q6.Next();)
	{
		FEnvPtr E3702 = NewEnv(E3655, 1);
		E3702->V[0] = Q6.Value;
		{
			Send(E3655->V[10], A.push_, {Obj({{A.id_, (Add((Add(V(A.f_), Get(E3702->V[0], A.effect_))), Get(E3702->V[0], A.a_)))}, {A.h_, FVal(24.)}, {A.label_, Do(F_html, {Tpl(666), P->RecArt_, Do(F_rec, {V(A.effect_), Get(E3702->V[0], A.effect_)}), FVal(15.), (T6 = Do(F_rec, {V(A.effect_), Get(E3702->V[0], A.effect_)}), IsNil(T6) ? FVal() : Get(T6, A.title_))})}, {A.items_, Fn(F_items_5, E3702)}})});
		}
	}
	for (FIter Q7(Do(F_uniq, {Send(Get(E3655->V[8], A.cues_), A.map_, {Fn(F_fn_1606, E3655)})})); Q7.Next();)
	{
		FEnvPtr E3705 = NewEnv(E3655, 1);
		E3705->V[0] = Q7.Value;
		{
			Send(E3655->V[10], A.push_, {Obj({{A.id_, (Add(V(A.c_), E3705->V[0]))}, {A.h_, FVal(24.)}, {A.label_, Do(F_html, {Tpl(668), Do(F_icon, {V(A.sound_), V(A.s_)}), Do(F_words, {E3705->V[0]})})}, {A.items_, Fn(F_items_6, E3705)}})});
		}
	}
	FVal sofar_ = GetAt(Send(Send(Get(E3655->V[8], A.log_), A.filter_, {Fn(F_fn_1609, E3655)}), A.slice_, {FVal((-1.))}), 0.);
	E3655->V[12] = Send(Do(F_all, {V(A.effect_)}), A.filter_, {Fn(F_fn_1610, E3655)});
	return Do(F_html, {Tpl(671), P->Face_, (T8 = (T7 = GetAt(Get(Get(P->S_, A.world_), A.owners_), E3655->V[5]), IsNil(T7) ? FVal() : Get(T7, A.face_)), Truthy(T8) ? T8 : E3655->V[5]), FVal(74.), FVal(false), Send(recent_, A.map_, {Fn(F_fn_1612, E3655)}), Send(P->W_, A.name_, {Get(P->S_, A.world_), E3655->V[5]}), Obj({{A.width_, (Add(FVal((Num(Do(F_clamp, {FVal((Num(hpv_) / Num((Truthy(hpm_) ? hpm_ : FVal(1.))))), FVal(0.), FVal(1.)})) * 100.)), V(K[29])))}, {A.transition_, V(K[3996])}}), Do(F_fmt, {hpv_}), Do(F_fmt, {hpm_}), (Truthy(LenN(on_)) ? Do(F_html, {Tpl(673), P->RecArt_, r_, FVal(28.), ((LenN(on_) > 1.) ? Do(F_html, {Tpl(674), FVal(LenN(on_))}) : FVal(false)), (Is(Get(r_, A.lifetime_), A.timed_) ? Do(F_html, {Tpl(675), FVal((88. * Num(Do(F_clamp, {FVal(((Num(E3655->V[9]) - (JsMaxOf(FArrB().Spread(Send(on_, A.map_, {Fn(F_fn_1613, E3655)})).List()) / 1000.)) / Num((Truthy(len_) ? len_ : FVal(1.))))), FVal(0.), FVal(1.)}))))}) : FVal(false))}) : Do(F_html, {Tpl(676)})), P->Seg_, E3655->V[5], Fn(F_fn_1614, E3655), Send(Send(Do(F_uniq, {FArrB().Spread(Send(Do(F_people, {}), A.slice_, {FVal(0.), FVal(2.)})).Add(Do(F_foeOf, {Get(P->S_, A.world_)})).End()}), A.filter_, {W.Boolean_}), A.map_, {Fn(F_fn_1615, E3655)}), Fn(F_fn_1616, E3655), (Truthy(LenN(Get(E3655->V[3], A.guards_))) ? Send(Send(Get(E3655->V[3], A.guards_), A.map_, {Fn(F_fn_1619, E3655)}), A.join_, {V(K[1465])}) : V(A.Nothing_)), Do(F_icon, {V(A.down_), V(A.s_)}), (T10 = Send((T9 = Get(r_, A.on_tick_), Truthy(T9) ? T9 : NewArr()), A.some_, {Fn(F_fn_1620, E3655)}), Truthy(T10) ? Do(F_html, {Tpl(678), (T11 = Do(F_rec, {V(A.attribute_), E3655->V[7]}), IsNil(T11) ? FVal() : Get(T11, A.title_)), Do(F_cx, {V(A.mono_), ((Lt(tot_, 0.)) ? V(A.bad_) : V(A.ok_))}), Do(F_signed, {tot_})}) : T10), Do(F_btn, {Obj({{A.icon_, (Truthy(Get(E3655->V[3], A.play_)) ? V(A.pause_) : V(A.play_))}, {A.kind_, V(K[4003])}, {A.tip_, (Truthy(Get(E3655->V[3], A.play_)) ? V(K[4004]) : V(K[4005]))}, {A.id_, V(A.play_)}, {A.act_, Fn(F_act_105, E3655)}})}), Do(F_btn, {Obj({{A.icon_, V(A.start_)}, {A.kind_, V(K[2420])}, {A.tip_, V(K[4006])}, {A.act_, Fn(F_act_106, E3655)}})}), Do(F_fmt, {E3655->V[9], FVal(2.)}), (Truthy(sofar_) ? Cat({(Is(Get(sofar_, A.type_), A.tick_) ? Cat({Do(F_signed, {Get(sofar_, A.by_), FVal(1.)}), V(K[6]), (T12 = Do(F_rec, {V(A.attribute_), Get(sofar_, A.a_)}), IsNil(T12) ? FVal() : Send(Get(T12, A.title_), A.toLowerCase_, {})), V(K[2566]), Call(E3655->V[11], {Get(sofar_, A.source_)})}) : Cat({Get(r_, A.title_), V(K[6]), (T13 = GetAt(names_, Get(sofar_, A.type_)), Truthy(T13) ? T13 : Get(sofar_, A.type_))})), V(K[2436]), Do(F_fmt, {FVal((Num(Get(sofar_, A.t_)) / 1000.)), FVal(2.)}), V(K[1550])}) : V(K[4007])), P->SayNum_, E3655->V[4], Fn(F_fn_1621, E3655), P->Timeline_, E3655->V[4], E3655->V[10], E3655->V[9], Fn(F_fn_1622, E3655), Fn(F_fn_1623, E3655), FVal(134.)});
}

/* EffectStage, line 4765 */
FVal F_EffectStage(const FCall& C)
{
	const FVal& p_ = C[0];
	return (Is(Get(p_, A.kind_), A.use_) ? Do(F_html, {Tpl(679), P->UseStage_, p_}) : Do(F_html, {Tpl(680), Do(F_effectSay, {Get(p_, A.r_)}), P->EffectRun_, p_, P->EffectParts_, p_}));
}

/* line 4768 */
static FVal F_fn_1624(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return FObjB().Spread(c_).Set(A.have_, Get(Do(F_attrOf, {P0->V[3], Get(P0->V[3], A.who_), Get(c_, A.attribute_)}), A.value_)).End();
}

/* line 4768 */
static FVal F_fn_1625(const FCall& C)
{
	const FVal& c_ = C[0];
	return FVal((Lt(Get(c_, A.have_), Get(c_, A.amount_))));
}

/* up, line 4768 */
static FVal F_up_6(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {P0->V[0], P0->V[1], l_, f_, (Truthy(m_) ? (Add(P0->V[1], m_)) : m_)});
}

/* line 4769 */
static FVal F_fn_1626(const FCall& C)
{
	const FVal& c_ = C[0];
	return Obj({{A.do_, V(A.attribute_change_)}, {A.attribute_, Get(c_, A.attribute_)}, {A.by_, FVal((-Num(Get(c_, A.amount_))))}});
}

/* line 4769 */
static FVal F_fn_1627(const FCall& C)
{
	const FVal& c_ = C[0];
	return Obj({{A.do_, V(A.effect_apply_)}, {A.effect_, Get(c_, A.effect_)}, {A.of_, (Is(Get(c_, A.of_), A.target_) ? V(A.target_) : FVal())}});
}

/* fire, line 4769 */
static FVal F_fire_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FVal res_ = Do(F_keep, {Do(F_commit, {(Add(V(K[3059]), Get(P0->V[2], A.title_))), P0->V[3], FArrB().Spread(Send((T1 = Get(P0->V[2], A.costs_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_1626, P0)})).Spread(Send((T2 = Get(P0->V[2], A.effects_), Truthy(T2) ? T2 : NewArr()), A.map_, {Fn(F_fn_1627, P0)})).Spread((Truthy(Get(P0->V[2], A.rest_effect_)) ? Arr({Obj({{A.do_, V(A.effect_apply_)}, {A.effect_, Get(P0->V[2], A.rest_effect_)}})}) : NewArr())).End(), NewObj(), V(A.effects_)})});
	Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.last_, res_}})});
	return FVal();
}

/* line 4770 */
static FVal F_fn_1628(const FCall& C)
{
	FVal T1;
	const FVal& c_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(682), i_, Do(F_fmt, {Get(c_, A.amount_)}), (T1 = Do(F_rec, {V(A.attribute_), Get(c_, A.attribute_)}), IsNil(T1) ? FVal() : Send(Get(T1, A.title_), A.toLowerCase_, {}))});
}

/* line 4770 */
static FVal F_fn_1629(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& L_ = C[0];
	return FVal((Same(Get(L_, A.effect_), Get(P0->V[2], A.rest_effect_))));
}

/* line 4770 */
static FVal F_fn_1632(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& L_ = C[0];
	return FVal((!Same(Get(L_, A.effect_), Get(P0->V[2], A.rest_effect_))));
}

/* line 4770 */
static FVal F_fn_1631(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	(T1 = GetAt(Get(n_, A.owners_), Get(n_, A.who_)), Put(T1, A.live_, Send(Get(GetAt(Get(n_, A.owners_), Get(n_, A.who_)), A.live_), A.filter_, {Fn(F_fn_1632, P0)})));
	return FVal();
}

/* line 4770 */
static FVal F_fn_1630(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setWorld, {Fn(F_fn_1631, P0)});
}

/* line 4771 */
static FVal F_fn_1635(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.costs_), A.splice_, {P0->V[0], FVal(1.)});
	return FVal();
}

/* line 4771 */
static FVal F_fn_1634(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {V(K[4037]), Fn(F_fn_1635, P0)});
}

/* line 4771 */
static FVal F_fn_1637(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = GetAt(Get(d_, A.costs_), P1->V[0]), Put(T1, A.amount_, FVal(JsMax({0., Num(P0->V[0])}))));
	return FVal();
}

/* line 4771 */
static FVal F_fn_1636(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3743 = NewEnv(P0, 1);
	E3743->V[0] = C[0];
	return Call(P1->V[4], {V(K[4038]), Fn(F_fn_1637, E3743), (Add(V(A.c_), P0->V[0]))});
}

/* line 4771 */
static FVal F_fn_1638(const FCall& C)
{
	const FVal& a_ = C[0];
	return FVal(Is(Get(a_, A.kind_), A.pool_));
}

/* line 4771 */
static FVal F_fn_1640(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.costs_), P1->V[0]), A.attribute_, P0->V[0]);
	return FVal();
}

/* line 4771 */
static FVal F_fn_1639(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3746 = NewEnv(P0, 1);
	E3746->V[0] = C[0];
	return Call(P1->V[4], {V(K[4038]), Fn(F_fn_1640, E3746)});
}

/* line 4771 */
static FVal F_fn_1633(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3740 = NewEnv(P0, 1);
	const FVal& c_ = C[0];
	E3740->V[0] = C[1];
	return Do(F_html, {Tpl(685), P->Line_, E3740->V[0], Fn(F_fn_1634, E3740), P->SayNum_, Get(c_, A.amount_), Fn(F_fn_1636, E3740), P->Ref_, Get(c_, A.attribute_), Fn(F_fn_1638, E3740), Fn(F_fn_1639, E3740), P->Line_});
}

/* line 4771 */
static FVal F_fn_1642(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& d_ = C[0];
	(T3 = (T1 = d_, T2 = Get(T1, A.costs_), Truthy(T2) ? T2 : Put(T1, A.costs_, NewArr())), Send(T3, A.push_, {Obj({{A.attribute_, Do(F_likeAttr, {V(A.energy_)})}, {A.amount_, FVal(10.)}})}));
	return FVal();
}

/* line 4771 */
static FVal F_fn_1641(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {V(K[4039]), Fn(F_fn_1642, P0)});
}

/* line 4772 */
static FVal F_fn_1645(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.effects_), A.splice_, {P0->V[0], FVal(1.)});
	return FVal();
}

/* line 4772 */
static FVal F_fn_1644(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {V(K[1148]), Fn(F_fn_1645, P0)});
}

/* line 4772 */
static FVal F_fn_1647(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.effects_), P1->V[0]), A.effect_, P0->V[0]);
	return FVal();
}

/* line 4772 */
static FVal F_fn_1646(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3753 = NewEnv(P0, 1);
	E3753->V[0] = C[0];
	return Call(P1->V[4], {V(K[4042]), Fn(F_fn_1647, E3753)});
}

/* line 4772 */
static FVal F_fn_1650(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.effects_), P1->V[0]), A.of_, P0->V[0]);
	return FVal();
}

/* act, line 4772 */
static FVal F_act_107(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[4], {V(K[4043]), Fn(F_fn_1650, P0)});
}

/* line 4772 */
static FVal F_fn_1649(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3756 = NewEnv(P0, 1);
	E3756->V[0] = C[0];
	return Obj({{A.label_, Do(F_title, {GetAt(P->ROLES_, E3756->V[0])})}, {A.act_, Fn(F_act_107, E3756)}});
}

/* line 4772 */
static FVal F_fn_1648(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Arr({V(A.me_), V(A.target_)}), A.map_, {Fn(F_fn_1649, P0)});
}

/* line 4772 */
static FVal F_fn_1643(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3750 = NewEnv(P0, 1);
	const FVal& c_ = C[0];
	E3750->V[0] = C[1];
	return Do(F_html, {Tpl(686), P->Line_, E3750->V[0], Fn(F_fn_1644, E3750), P->Ref_, Get(c_, A.effect_), Fn(F_fn_1646, E3750), Do(F_tokMenu, {GetAt(P->ROLES_, (T1 = Get(c_, A.of_), Truthy(T1) ? T1 : V(A.me_))), Fn(F_fn_1648, E3750)}), P->Line_});
}

/* line 4772 */
static FVal F_fn_1652(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& d_ = C[0];
	Send((T1 = d_, T2 = Get(T1, A.effects_), Truthy(T2) ? T2 : Put(T1, A.effects_, NewArr())), A.push_, {Obj({{A.effect_, P0->V[0]}, {A.of_, V(A.me_)}})});
	return FVal();
}

/* set, line 4772 */
static FVal F_set_11(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3760 = NewEnv(P0, 1);
	E3760->V[0] = C[0];
	return Call(P0->V[4], {V(K[4044]), Fn(F_fn_1652, E3760)});
}

/* line 4772 */
static FVal F_fn_1651(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_pickRecord, {Get(e_, A.currentTarget_), Obj({{A.kind_, V(A.effect_)}, {A.set_, Fn(F_set_11, P0)}})});
}

/* line 4773 */
static FVal F_fn_1654(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.rest_effect_, P0->V[0]);
	if (!Truthy(P0->V[0]))
	{
		(Del(d_, A.rest_effect_));
	}
	return FVal();
}

/* line 4773 */
static FVal F_fn_1653(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3762 = NewEnv(P0, 1);
	E3762->V[0] = C[0];
	return Call(P0->V[4], {V(K[4045]), Fn(F_fn_1654, E3762)});
}

/* line 4774 */
static FVal F_fn_1655(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.only_when_), v_, V(K[4047])});
}

/* UseStage, line 4767 */
FVal F_UseStage(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10;
	FEnvPtr E3728 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E3728->V[0] = Get(Q1, A.kind_);
	E3728->V[1] = Get(Q1, A.id_);
	E3728->V[2] = Get(Q1, A.r_);
	E3728->V[3] = Get(P->S_, A.world_);
	FVal ui_ = Do(F_uiOf, {E3728->V[0], E3728->V[1]});
	FVal x_ = Obj({{A.w_, E3728->V[3]}, {A.who_, Get(E3728->V[3], A.who_)}});
	FVal ready_ = FVal((!Truthy(Get(E3728->V[2], A.only_when_)) || (Same(Get(Do(F_judge, {Get(E3728->V[2], A.only_when_), x_}), A.t_), FVal(true)))));
	FVal pay_ = Send((T1 = Get(E3728->V[2], A.costs_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_1624, E3728)});
	FVal short_ = Send(pay_, A.find_, {Fn(F_fn_1625, E3728)});
	FVal rest_ = Do(F_rec, {V(A.effect_), Get(E3728->V[2], A.rest_effect_)});
	E3728->V[4] = Fn(F_up_6, E3728);
	FVal fire_ = Fn(F_fire_1, E3728);
	return Do(F_html, {Tpl(681), Do(F_cx, {V(A.abil_), (T2 = (!Truthy(ready_) ? FVal(true) : short_), Truthy(T2) ? V(A.off_) : T2)}), (Add(V(K[3059]), Get(E3728->V[2], A.title_))), fire_, P->RecArt_, E3728->V[2], FVal(92.), Get(E3728->V[2], A.title_), Get(E3728->V[2], A.description_), Send(pay_, A.map_, {Fn(F_fn_1628, E3728)}), (T4 = (T3 = rest_, IsNil(T3) ? FVal() : Get(T3, A.seconds_)), Truthy(T4) ? Do(F_html, {Tpl(683), Do(F_fmt, {Get(rest_, A.seconds_)})}) : T4), FVal((!Truthy(ready_) || !!Truthy(short_))), fire_, Do(F_icon, {V(A.play_)}), (Truthy(short_) ? Cat({V(K[4030]), Do(F_fmt, {Get(short_, A.amount_)}), V(K[6]), (T5 = Do(F_rec, {V(A.attribute_), Get(short_, A.attribute_)}), IsNil(T5) ? FVal() : Send(Get(T5, A.title_), A.toLowerCase_, {}))}) : (Truthy(ready_) ? V(K[4031]) : (Add(V(K[4032]), Do(F_condText, {Get(E3728->V[2], A.only_when_)}))))), P->Hud_, E3728->V[3], Get(E3728->V[3], A.who_), (T7 = (Truthy(rest_) ? Send((T6 = Get(GetAt(Get(E3728->V[3], A.owners_), Get(E3728->V[3], A.who_)), A.live_), Truthy(T6) ? T6 : NewArr()), A.some_, {Fn(F_fn_1629, E3728)}) : rest_), Truthy(T7) ? Do(F_html, {Tpl(684), Fn(F_fn_1630, E3728), Do(F_icon, {V(A.clock_)}), Do(F_fmt, {Get(rest_, A.seconds_)})}) : T7), Do(F_icon, {V(A.coin_)}), Send((T8 = Get(E3728->V[2], A.costs_), Truthy(T8) ? T8 : NewArr()), A.map_, {Fn(F_fn_1633, E3728)}), Fn(F_fn_1641, E3728), Do(F_icon, {V(A.plus_), V(A.s_)}), Do(F_icon, {V(A.bolt_)}), Send((T9 = Get(E3728->V[2], A.effects_), Truthy(T9) ? T9 : NewArr()), A.map_, {Fn(F_fn_1643, E3728)}), Fn(F_fn_1651, E3728), Do(F_icon, {V(A.plus_), V(A.s_)}), Do(F_icon, {V(A.clock_)}), P->Ref_, Get(E3728->V[2], A.rest_effect_), Fn(F_fn_1653, E3728), (Truthy((T10 = rest_, IsNil(T10) ? FVal() : Get(T10, A.seconds_))) ? Cat({V(K[4046]), Do(F_fmt, {Get(rest_, A.seconds_)}), V(K[1550])}) : V(K[5])), Do(F_icon, {V(A.scale_)}), P->CondEdit_, Get(E3728->V[2], A.only_when_), x_, Fn(F_fn_1655, E3728)});
}

/* line 4776 */
static FVal F_fn_1660(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.desk_), A.glyph_, P0->V[0]);
	return FVal();
}

/* line 4776 */
static FVal F_fn_1659(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_change, {P1->V[0], P1->V[1], V(K[3346]), Fn(F_fn_1660, P0)});
}

/* line 4776 */
static FVal F_fn_1658(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3768 = NewEnv(P0, 1);
	E3768->V[0] = C[0];
	return Do(F_html, {Tpl(689), E3768->V[0], Do(F_cx, {V(A.fitcell_), ((Same(Get(Get(Do(F_rec, {P0->V[0], P0->V[1]}), A.desk_), A.glyph_), E3768->V[0])) ? V(A.on_) : FVal(false))}), E3768->V[0], Fn(F_fn_1659, E3768), P->Tile_, E3768->V[0], Get(Get(Do(F_rec, {P0->V[0], P0->V[1]}), A.desk_), A.tone_), FVal(27.)});
}

/* line 4776 */
static FVal F_fn_1663(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.desk_), A.tone_, P0->V[0]);
	return FVal();
}

/* line 4776 */
static FVal F_fn_1662(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_change, {P1->V[0], P1->V[1], V(K[4054]), Fn(F_fn_1663, P0)});
}

/* line 4776 */
static FVal F_fn_1661(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3771 = NewEnv(P0, 1);
	E3771->V[0] = C[0];
	return Do(F_html, {Tpl(690), E3771->V[0], E3771->V[0], Cat({V(K[4052]), GetAt(GetAt(P->TILE_, E3771->V[0]), 0.), V(K[1742]), GetAt(GetAt(P->TILE_, E3771->V[0]), 1.), V(K[4053]), ((Same(Get(Get(Do(F_rec, {P0->V[0], P0->V[1]}), A.desk_), A.tone_), E3771->V[0])) ? V(K[369]) : V(A.transparent_))}), Fn(F_fn_1662, E3771)});
}

/* line 4776 */
static FVal F_fn_1657(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_html, {Tpl(688), Send(Keys(P->GLYPH_), A.map_, {Fn(F_fn_1658, P0)}), Send(Keys(P->TILE_), A.map_, {Fn(F_fn_1661, P0)})});
}

/* line 4776 */
static FVal F_fn_1656(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_popover, {Get(e_, A.currentTarget_), Fn(F_fn_1657, P0)});
}

/* GlyphPick, line 4776 */
FVal F_GlyphPick(const FCall& C)
{
	FEnvPtr E3765 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	E3765->V[0] = Get(Q1, A.kind_);
	E3765->V[1] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	return Do(F_html, {Tpl(687), Fn(F_fn_1656, E3765), P->RecArt_, E3765->V[0], r_, FVal(32.)});
}

/* line 4778 */
static FVal F_fn_1664(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.tags_), v_, V(K[3319])});
}

/* line 4778 */
static FVal F_fn_1666(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.desk_), A.shelf_, P0->V[0]);
	return FVal();
}

/* line 4778 */
static FVal F_fn_1665(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3776 = NewEnv(P0, 1);
	E3776->V[0] = C[0];
	return Do(F_change, {P0->V[0], P0->V[1], V(K[3320]), Fn(F_fn_1666, E3776), (Add(P0->V[1], V(A.shelf_)))});
}

/* EffectInspect, line 4777 */
FVal F_EffectInspect(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E3774 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	E3774->V[0] = Get(Q1, A.kind_);
	E3774->V[1] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	return Do(F_html, {Tpl(691), P->InspHead_, Do(F_html, {Tpl(692), P->RecArt_, E3774->V[0], r_, FVal(28.)}), Get(r_, A.title_), Send(GetAt(P->KINDS_, E3774->V[0]), A.line_, {r_}), P->Section_, P->TextF_, E3774->V[0], E3774->V[1], FVal(2.), P->Field_, P->GlyphPick_, E3774->V[0], E3774->V[1], r_, P->Field_, (Is(E3774->V[0], A.effect_) ? Do(F_html, {Tpl(693), P->IconF_, E3774->V[0], E3774->V[1]}) : FVal(false)), P->Field_, P->Tags_, (T1 = Get(r_, A.tags_), Truthy(T1) ? T1 : NewArr()), Do(F_TAG_LIST, {}), Fn(F_fn_1664, E3774), P->Field_, P->Field_, P->Text_, (T3 = (T2 = Get(r_, A.desk_), IsNil(T2) ? FVal() : Get(T2, A.shelf_)), Truthy(T3) ? T3 : V(K[5])), Fn(F_fn_1665, E3774), P->Field_, P->Section_, (Is(E3774->V[0], A.effect_) ? Do(F_html, {Tpl(694), P->Section_, P->SwitchF_, E3774->V[0], E3774->V[1], P->SwitchF_, E3774->V[0], E3774->V[1], P->PickF_, E3774->V[0], E3774->V[1], Arr({Arr({V(A.everyone_), V(K[3513]), V(K[5]), V(A.users_)}), Arr({V(A.owner_), V(K[3514]), V(K[5]), V(A.user_)}), Arr({V(A.server_), V(K[3515]), V(K[5]), V(A.eyeoff_)})}), P->Section_}) : Do(F_html, {Tpl(695), P->Section_, P->SwitchF_, E3774->V[0], E3774->V[1], P->Section_})), P->UsesSect_, E3774->V[0], E3774->V[1]});
}

/* sourceTone, line 4685 */
FVal F_sourceTone(const FCall& C)
{
	FVal T1;
	const FVal& id_ = C[0];
	return (T1 = Arr({V(K[4063]), V(K[2004]), V(K[4064]), V(K[4065]), V(K[4066])}), GetAt(T1, (Mod(Num(Do(F_hash32, {ToText(id_)})), 5.))));
}

/* line 4687 */
static FVal F_fn_1667(const FCall& C)
{
	return FVal(5.);
}

/* line 4687 */
static FVal F_fn_1668(const FCall& C)
{
	return Obj({{A.given_, V(A.power_)}, {A.default_, FVal(10.)}});
}

/* line 4687 */
static FVal F_fn_1669(const FCall& C)
{
	return Obj({{A.level_, FVal(1.)}, {A.plus_, FVal(0.)}});
}

/* line 4687 */
static FVal F_fn_1670(const FCall& C)
{
	return Obj({{A.attribute_, Do(F_likeAttr, {V(A.strength_)})}, {A.times_, FVal(1.)}});
}

/* line 4687 */
static FVal F_fn_1671(const FCall& C)
{
	return Obj({{A.random_, Arr({FVal(1.), FVal(4.)})}, {A.whole_, FVal(true)}});
}

/* line 4687 */
static FVal F_fn_1672(const FCall& C)
{
	return Obj({{A.curve_, Arr({Arr({FVal(0.), FVal(1.)}), Arr({FVal(1.), FVal(2.)})})}, {A.at_, Obj({{A.attribute_, Do(F_likeAttr, {V(A.health_)})}, {A.read_, V(A.share_)}})}});
}

/* line 4687 */
static FVal F_fn_1673(const FCall& C)
{
	return Obj({{A.hit_, FVal(1.)}, {A.times_, FVal(0.5)}});
}

/* line 4688 */
static FVal F_fn_1674(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal((Has(P0->V[0], k_)));
}

/* amountKind, line 4688 */
FVal F_amountKind(const FCall& C)
{
	FVal T1;
	FEnvPtr E3426 = NewEnv(nullptr, 1);
	E3426->V[0] = C[0];
	return ((IsType(E3426->V[0], A.number_) || IsNil(E3426->V[0])) ? V(A.number_) : (T1 = Send(Keys(P->AMOUNTS_), A.find_, {Fn(F_fn_1674, E3426)}), Truthy(T1) ? T1 : V(A.number_)));
}

/* lasting, line 4707 */
FVal F_lasting(const FCall& C)
{
	FVal T1;
	const FVal& d_ = C[0];
	if ((Truthy(Get(d_, A.lifetime_)) && !Is(Get(d_, A.lifetime_), A.instant_)))
	{
		return FVal();
	}
	Put(d_, A.lifetime_, V(A.timed_));
	Put(d_, A.seconds_, FVal(5.));
	if ((Truthy((T1 = Get(d_, A.on_tick_), IsNil(T1) ? FVal() : FVal(LenN(T1)))) && !Truthy(Get(d_, A.period_))))
	{
		Put(d_, A.at_once_, FVal(true));
	}
	return FVal();
}

/* has, line 4709 */
static FVal F_has_10(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	return (T1 = Get(e_, A.on_tick_), IsNil(T1) ? FVal() : FVal(LenN(T1)));
}

/* add, line 4709 */
static FVal F_add_14(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.on_tick_, Arr({Obj({{A.attribute_, Do(F_likeAttr, {V(A.health_)})}, {A.amount_, FVal((-1.))}})}));
	if ((!Is(Get(d_, A.lifetime_), A.instant_) && !Truthy(Get(d_, A.period_))))
	{
		Put(d_, A.period_, FVal(1.));
	}
	return FVal();
}

/* drop, line 4709 */
static FVal F_drop_12(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.on_tick_));
	return FVal();
}

/* has, line 4710 */
static FVal F_has_11(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	return (T1 = Get(e_, A.while_active_), IsNil(T1) ? FVal() : FVal(LenN(T1)));
}

/* add, line 4710 */
static FVal F_add_15(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.while_active_, Arr({Obj({{A.attribute_, Do(F_likeAttr, {V(A.speed_)})}, {A.op_, V(A.percent_)}, {A.amount_, FVal(0.1)}})}));
	Do(F_lasting, {d_});
	return FVal();
}

/* drop, line 4710 */
static FVal F_drop_13(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.while_active_));
	return FVal();
}

/* has, line 4711 */
static FVal F_has_12(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	return (T1 = Get(e_, A.stacking_), IsNil(T1) ? FVal() : Get(T1, A.by_));
}

/* add, line 4711 */
static FVal F_add_16(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.stacking_, Obj({{A.by_, V(A.target_)}, {A.max_, FVal(1.)}, {A.again_, V(A.restart_)}}));
	Do(F_lasting, {d_});
	return FVal();
}

/* drop, line 4711 */
static FVal F_drop_14(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.stacking_));
	return FVal();
}

/* has, line 4712 */
static FVal F_has_13(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	return (T1 = Get(e_, A.gives_), IsNil(T1) ? FVal() : FVal(LenN(T1)));
}

/* add, line 4712 */
static FVal F_add_17(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.gives_, Arr({Obj({{A.label_, V(A.marked_)}})}));
	Do(F_lasting, {d_});
	return FVal();
}

/* drop, line 4712 */
static FVal F_drop_15(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.gives_));
	return FVal();
}

/* has, line 4713 */
static FVal F_has_14(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	return (T1 = Get(e_, A.alters_), IsNil(T1) ? FVal() : FVal(LenN(T1)));
}

/* add, line 4713 */
static FVal F_add_18(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.alters_, Arr({Obj({{A.attribute_, Do(F_likeAttr, {V(A.health_)})}, {A.on_, V(A.loss_)}, {A.times_, FVal(0.5)}})}));
	return FVal();
}

/* drop, line 4713 */
static FVal F_drop_16(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.alters_));
	return FVal();
}

/* has, line 4714 */
static FVal F_has_15(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	return (T1 = Get(e_, A.needs_), Truthy(T1) ? Send(Values(Get(e_, A.needs_)), A.some_, {W.Boolean_}) : T1);
}

/* add, line 4714 */
static FVal F_add_19(const FCall& C)
{
	FVal T1;
	const FVal& d_ = C[0];
	Put(d_, A.needs_, Obj({{A.to_work_, Obj({{A.not_, Obj({{A.ask_, V(A.effect_labels_)}, {A.label_, (T1 = GetAt(Do(F_labelList, {}), 0.), Truthy(T1) ? T1 : V(A.stunned_))}})}})}}));
	return FVal();
}

/* drop, line 4714 */
static FVal F_drop_17(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.needs_));
	return FVal();
}

/* has, line 4715 */
static FVal F_has_16(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& e_ = C[0];
	return (T3 = (T1 = Get(e_, A.reacts_), IsNil(T1) ? FVal() : (T2 = Get(T1, A.removes_), IsNil(T2) ? FVal() : FVal(LenN(T2)))), Truthy(T3) ? T3 : (T4 = Get(e_, A.reacts_), IsNil(T4) ? FVal() : (T5 = Get(T4, A.immune_to_), IsNil(T5) ? FVal() : FVal(LenN(T5)))));
}

/* add, line 4715 */
static FVal F_add_20(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.reacts_, Obj({{A.removes_, Arr({Obj({{A.tags_, Obj({{A.any_, Arr({V(A.wound_)})}})}, {A.count_, FVal(1.)}})})}}));
	return FVal();
}

/* drop, line 4715 */
static FVal F_drop_18(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.reacts_));
	return FVal();
}

/* has, line 4716 */
static FVal F_has_17(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	return (T1 = Get(e_, A.starts_), IsNil(T1) ? FVal() : FVal(LenN(T1)));
}

/* add, line 4716 */
static FVal F_add_21(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.starts_, Arr({Obj({{A.on_, V(A.over_)}, {A.effect_, Do(F_like, {V(A.effect_)})}})}));
	return FVal();
}

/* drop, line 4716 */
static FVal F_drop_19(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.starts_));
	return FVal();
}

/* has, line 4717 */
static FVal F_has_18(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	return (T1 = Get(e_, A.shows_), IsNil(T1) ? FVal() : FVal(LenN(T1)));
}

/* add, line 4717 */
static FVal F_add_22(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.shows_, Arr({Obj({{A.cue_, V(A.sparkle_)}, {A.on_, V(A.applied_)}, {A.at_, V(A.target_)}})}));
	return FVal();
}

/* drop, line 4717 */
static FVal F_drop_20(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.shows_));
	return FVal();
}

/* Line, line 4720 */
FVal F_Line(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal children_ = Get(Q1, A.children_);
	FVal drop_ = Get(Q1, A.drop_);
	return Do(F_html, {Tpl(696), children_, (Truthy(drop_) ? Do(F_html, {Tpl(697), drop_, Do(F_icon, {V(A.x_)})}) : drop_)});
}

/* keys, line 4781 */
static FVal F_keys_3(const FCall& C)
{
	const FVal& e_ = C[0];
	const FVal& c_ = C[1];
	if ((Is(Get(e_, A.key_), K[6]) && Is(Get(c_, A.kind_), A.effect_)))
	{
		Do(F_setUi, {Get(c_, A.kind_), Get(c_, A.id_), Obj({{A.play_, FVal(!Truthy(Get(Do(F_uiOf, {Get(c_, A.kind_), Get(c_, A.id_)}), A.play_)))}})});
		return FVal(true);
	}
	return FVal();
}

void Hoist_Effects()
{
	P->simEffect_ = Fn(F_simEffect, nullptr);
	P->Amount_ = Fn(F_Amount, nullptr);
	P->Curve_ = Fn(F_Curve, nullptr);
	P->Part_ = Fn(F_Part, nullptr);
	P->EffectParts_ = Fn(F_EffectParts, nullptr);
	P->EffectRun_ = Fn(F_EffectRun, nullptr);
	P->EffectStage_ = Fn(F_EffectStage, nullptr);
	P->UseStage_ = Fn(F_UseStage, nullptr);
	P->GlyphPick_ = Fn(F_GlyphPick, nullptr);
	P->EffectInspect_ = Fn(F_EffectInspect, nullptr);
}

#pragma optimize("", off)
void Main_Effects()
{
	{
		P->sourceTone_ = Fn(F_sourceTone, nullptr);
		P->MOMENTS_ = Arr({Arr({V(A.applied_), V(K[1624])}), Arr({V(A.ticked_), V(K[1629])}), Arr({V(A.over_), V(K[1626])}), Arr({V(A.removed_), V(K[1625])}), Arr({V(A.ended_), V(K[4067])}), Arr({V(A.altered_), V(K[1628])})});
		P->AMOUNTS_ = Obj({{A.number_, Arr({V(K[4068]), V(A.hash_), Fn(F_fn_1667, nullptr)})}, {A.given_, Arr({V(K[4069]), V(A.gift_), Fn(F_fn_1668, nullptr)})}, {A.level_, Arr({V(K[4070]), V(A.up_), Fn(F_fn_1669, nullptr)})}, {A.attribute_, Arr({V(K[4071]), V(A.sliders_), Fn(F_fn_1670, nullptr)})}, {A.random_, Arr({V(K[4072]), V(A.dice_), Fn(F_fn_1671, nullptr)})}, {A.curve_, Arr({V(K[4073]), V(A.wave_), Fn(F_fn_1672, nullptr)})}, {A.hit_, Arr({V(K[4074]), V(A.sword_), Fn(F_fn_1673, nullptr)})}});
		P->amountKind_ = Fn(F_amountKind, nullptr);
		P->lasting_ = Fn(F_lasting, nullptr);
		P->PART_ = Obj({{A.on_tick_, Obj({{A.title_, V(A.Changes_)}, {A.icon_, V(A.bolt_)}, {A.sub_, V(K[4075])}, {A.has_, Fn(F_has_10, nullptr)}, {A.add_, Fn(F_add_14, nullptr)}, {A.drop_, Fn(F_drop_12, nullptr)}})}, {A.while_active_, Obj({{A.title_, V(K[3917])}, {A.icon_, V(A.sliders_)}, {A.sub_, V(K[4076])}, {A.has_, Fn(F_has_11, nullptr)}, {A.add_, Fn(F_add_15, nullptr)}, {A.drop_, Fn(F_drop_13, nullptr)}})}, {A.stacking_, Obj({{A.title_, V(A.Stacking_)}, {A.icon_, V(A.layers_)}, {A.sub_, V(K[4077])}, {A.has_, Fn(F_has_12, nullptr)}, {A.add_, Fn(F_add_16, nullptr)}, {A.drop_, Fn(F_drop_14, nullptr)}})}, {A.gives_, Obj({{A.title_, V(A.Labels_)}, {A.icon_, V(A.tag_)}, {A.sub_, V(K[4078])}, {A.has_, Fn(F_has_13, nullptr)}, {A.add_, Fn(F_add_17, nullptr)}, {A.drop_, Fn(F_drop_15, nullptr)}})}, {A.alters_, Obj({{A.title_, V(A.Guards_)}, {A.icon_, V(A.shield_)}, {A.sub_, V(K[4079])}, {A.has_, Fn(F_has_14, nullptr)}, {A.add_, Fn(F_add_18, nullptr)}, {A.drop_, Fn(F_drop_16, nullptr)}})}, {A.needs_, Obj({{A.title_, V(A.Conditions_)}, {A.icon_, V(A.scale_)}, {A.sub_, V(K[4080])}, {A.has_, Fn(F_has_15, nullptr)}, {A.add_, Fn(F_add_19, nullptr)}, {A.drop_, Fn(F_drop_17, nullptr)}})}, {A.reacts_, Obj({{A.title_, V(K[4081])}, {A.icon_, V(A.x_)}, {A.sub_, V(K[4082])}, {A.has_, Fn(F_has_16, nullptr)}, {A.add_, Fn(F_add_20, nullptr)}, {A.drop_, Fn(F_drop_18, nullptr)}})}, {A.starts_, Obj({{A.title_, V(K[4083])}, {A.icon_, V(A.route_)}, {A.sub_, V(K[4084])}, {A.has_, Fn(F_has_17, nullptr)}, {A.add_, Fn(F_add_21, nullptr)}, {A.drop_, Fn(F_drop_19, nullptr)}})}, {A.shows_, Obj({{A.title_, V(K[4085])}, {A.icon_, V(A.sound_)}, {A.sub_, V(K[4086])}, {A.has_, Fn(F_has_18, nullptr)}, {A.add_, Fn(F_add_22, nullptr)}, {A.drop_, Fn(F_drop_20, nullptr)}})}});
		P->Line_ = Fn(F_Line, nullptr);
		P->SAYS_ = Obj({{A.by_, Arr({Arr({V(A.target_), V(K[4089]), V(K[4090])}), Arr({V(A.source_), V(K[4091]), V(K[4092])}), Arr({V(A.origin_), V(K[4093]), V(K[4094])})})}, {A.numbers_, Arr({Arr({V(A.each_), V(K[4095])}), Arr({V(A.equal_), V(K[4096])}), Arr({V(A.newest_), V(K[4097])}), Arr({V(A.strongest_), V(K[4098])})})}, {A.time_, Arr({Arr({V(A.shared_), V(K[4099])}), Arr({V(A.each_), V(K[4100])})})}, {A.again_, Arr({Arr({V(A.keep_), V(K[4101])}), Arr({V(A.restart_), V(K[4102])}), Arr({V(A.extend_), V(K[4103])})})}, {A.rhythm_, Arr({Arr({V(A.on_), V(K[4104])}), Arr({V(A.again_), V(K[4105])}), Arr({V(A.own_), V(K[4106])})})}, {A.full_, Arr({Arr({V(A.refresh_), V(K[4107])}), Arr({V(A.refuse_), V(K[4108])}), Arr({V(A.replace_), V(K[4109])}), Arr({V(A.clear_), V(K[4110])})})}});
		Do(F_studio, {V(A.effects_), Obj({{A.Stage_, P->EffectStage_}, {A.Inspect_, P->EffectInspect_}, {A.keys_, Fn(F_keys_3, nullptr)}})});
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
