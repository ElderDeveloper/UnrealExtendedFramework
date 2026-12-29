// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 5428 */
static FVal F_fn_2706(const FCall& C)
{
	const FVal& p_ = C[0];
	return Arr({Get(p_, A.id_), Obj({{A.p_, p_}, {A.inside_, NewArr()}})});
}

/* openAt, line 5429 */
static FVal F_openAt_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& p_ = C[0];
	const FVal& t_ = C[1];
	return (T1 = Do(F_openHours, {p_, t_}), Truthy(T1) ? FVal(!(!IsUndef(GetAt(P0->V[2], Get(p_, A.id_))) && (Ge(t_, GetAt(P0->V[2], Get(p_, A.id_)))))) : T1);
}

/* why, line 5430 */
static FVal F_why_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& p_ = C[0];
	const FVal& t_ = C[1];
	return ((!IsUndef(GetAt(P0->V[2], Get(p_, A.id_))) && (Ge(t_, GetAt(P0->V[2], Get(p_, A.id_))))) ? V(K[5805]) : ((Lt((Mod(Num(t_), Num(P->DAY_))), (T1 = Get(p_, A.opens_), Truthy(T1) ? T1 : FVal(0.)))) ? Cat({V(K[5806]), Do(F_clock, {Get(p_, A.opens_)})}) : Cat({V(K[5807]), Do(F_clock, {Get(p_, A.closes_)})})));
}

/* line 5432 */
static FVal F_fn_2707(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& x_ = C[0];
	return (((!Same(x_, P0->V[1])) && (Same((T1 = Get(x_, A.goal_), IsNil(T1) ? FVal() : Get(T1, A.place_)), Get(P0->V[0], A.id_)))) ? Send(Arr({V(A.walk_), V(A.do_)}), A.includes_, {Get(x_, A.mode_)}) : FVal(false));
}

/* full, line 5432 */
static FVal F_full_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5370 = NewEnv(P0, 2);
	E5370->V[0] = C[0];
	E5370->V[1] = C[1];
	return FVal((Ge(LenN(Send(P0->V[8], A.filter_, {Fn(F_fn_2707, E5370)})), Get(E5370->V[0], A.room_))));
}

/* walk, line 5433 */
static FVal F_walk_13(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	FVal p_ = (T1 = Send(P0->V[3], A.get_, {a_}), IsNil(T1) ? FVal() : Get(T1, A.p_));
	FVal q_ = (T2 = Send(P0->V[3], A.get_, {b_}), IsNil(T2) ? FVal() : Get(T2, A.p_));
	return FVal((((!Truthy(p_) || !Truthy(q_)) || (Same(a_, b_))) ? 0. : JsMax({Num(P->PACE_), (JsRound(((JsHypot({(Num(Get(p_, A.x_)) - Num(Get(q_, A.x_))), (Num(Get(p_, A.y_)) - Num(Get(q_, A.y_)))}) * Num(Get(P0->V[0], A.walk_))) / Num(P->PACE_))) * Num(P->PACE_))})));
}

/* line 5434 */
static FVal F_fn_2709(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(Get(a_, A.from_)) - Num(Get(b_, A.from_))));
}

/* line 5434 */
static FVal F_fn_2708(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.p_, p_}, {A.i_, i_}, {A.rng_, Do(F_stream, {FVal((((Num(P0->V[1]) * 97.) + (Num(i_) * 13.)) + 1.))})}, {A.segs_, NewArr()}, {A.at_, (T2 = (T1 = GetAt(Get(p_, A.duties_), FVal(0.)), IsNil(T1) ? FVal() : Get(T1, A.place_)), Truthy(T2) ? T2 : (T3 = GetAt(Get(P0->V[0], A.places_), FVal(0.)), IsNil(T3) ? FVal() : Get(T3, A.id_)))}, {A.mode_, Null}, {A.duties_, Send(FArrB().Spread(Get(p_, A.duties_)).End(), A.sort_, {Fn(F_fn_2709, P0)})}});
}

/* put, line 5435 */
static FVal F_put_14(const FCall& C)
{
	FVal T1;
	const FVal& a_ = C[0];
	const FVal& t_ = C[1];
	const FVal& seg_ = C[2];
	FVal l_ = GetAt(Get(a_, A.segs_), (LenN(Get(a_, A.segs_)) - 1.));
	if ((((Truthy(l_) && Is(Get(l_, A.kind_), A.idle_)) && Is((T1 = seg_, IsNil(T1) ? FVal() : Get(T1, A.kind_)), A.idle_)) && (Same(Get(l_, A.place_), Get(seg_, A.place_)))))
	{
		Put(l_, A.seen_, Get(seg_, A.seen_));
		return FVal();
	}
	if ((Truthy(l_) && IsUndef(Get(l_, A.b_))))
	{
		Put(l_, A.b_, t_);
		if ((Le(Get(l_, A.b_), Get(l_, A.a_))))
		{
			Send(Get(a_, A.segs_), A.pop_, {});
		}
	}
	if (Truthy(seg_))
	{
		Send(Get(a_, A.segs_), A.push_, {FObjB().Set(A.a_, t_).Spread(seg_).End()});
	}
	return FVal();
}

/* line 5436 */
static FVal F_fn_2710(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((!Same(x_, P0->V[0])));
}

/* leave, line 5436 */
static FVal F_leave_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5378 = NewEnv(P0, 1);
	E5378->V[0] = C[0];
	for (FIter Q1(Send(P0->V[3], A.values_, {})); Q1.Next();)
	{
		FVal q_ = Q1.Value;
		{
			Put(q_, A.inside_, Send(Get(q_, A.inside_), A.filter_, {Fn(F_fn_2710, E5378)}));
		}
	}
	return FVal();
}

/* line 5438 */
static FVal F_fn_2711(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	double D1 = 0;
	const FVal& d_ = C[0];
	return FVal(((Lt(P0->V[1], Get(d_, A.to_))) && (Ge(P0->V[1], (D1 = Num(Get(d_, A.from_)), D1 - Num(Call(P1->V[7], {Get(P0->V[0], A.at_), Get(d_, A.place_)})))))));
}

/* line 5438 */
static FVal F_fn_2712(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	return FVal((Gt(Get(d_, A.from_), P0->V[1])));
}

/* line 5441 */
static FVal F_fn_2713(const FCall& C)
{
	const FVal& f_ = C[0];
	return Get(f_, A.weight_);
}

/* choose, line 5437 */
static FVal F_choose_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	double D1 = 0, D2 = 0, D3 = 0;
	FEnvPtr E5381 = NewEnv(P0, 2);
	E5381->V[0] = C[0];
	E5381->V[1] = C[1];
	FVal seen_ = NewArr();
	FVal duty_ = Send(Get(E5381->V[0], A.duties_), A.find_, {Fn(F_fn_2711, E5381)});
	FVal next_ = Send(Get(E5381->V[0], A.duties_), A.find_, {Fn(F_fn_2712, E5381)});
	if (Truthy(duty_))
	{
		FVal p_ = (T1 = Send(P0->V[3], A.get_, {Get(duty_, A.place_)}), IsNil(T1) ? FVal() : Get(T1, A.p_));
		if (((Truthy(p_) && Truthy(Call(P0->V[4], {p_, FVal(JsMax({Num(E5381->V[1]), Num(Get(duty_, A.from_))}))}))) && !Truthy(Call(P0->V[6], {p_, E5381->V[0]}))))
		{
			Send(seen_, A.push_, {Obj({{A.place_, Get(duty_, A.place_)}, {A.say_, V(K[5808])}, {A.kind_, V(A.duty_)}, {A.win_, FVal(true)}})});
			for (FIter Q1(Get(Get(E5381->V[0], A.p_), A.free_)); Q1.Next();)
			{
				FVal f_ = Q1.Value;
				{
					Send(seen_, A.push_, {Obj({{A.place_, Get(f_, A.place_)}, {A.say_, V(K[5809])}, {A.kind_, V(A.free_)}})});
				}
			}
			return Obj({{A.place_, Get(duty_, A.place_)}, {A.to_, Get(duty_, A.to_)}, {A.kind_, V(A.duty_)}, {A.seen_, seen_}});
		}
		Send(seen_, A.push_, {Obj({{A.place_, Get(duty_, A.place_)}, {A.say_, (!Truthy(p_) ? V(A.gone_) : (Truthy(Call(P0->V[4], {p_, FVal(JsMax({Num(E5381->V[1]), Num(Get(duty_, A.from_))}))})) ? V(A.full_) : Call(P0->V[5], {p_, FVal(JsMax({Num(E5381->V[1]), Num(Get(duty_, A.from_))}))})))}, {A.kind_, V(A.duty_)}})});
	}
	FVal ok_ = NewArr();
	for (FIter Q2(Get(Get(E5381->V[0], A.p_), A.free_)); Q2.Next();)
	{
		FVal f_ = Q2.Value;
		FVal p_ = (T2 = Send(P0->V[3], A.get_, {Get(f_, A.place_)}), IsNil(T2) ? FVal() : Get(T2, A.p_));
		FVal w_ = Call(P0->V[7], {Get(E5381->V[0], A.at_), Get(f_, A.place_)});
		if (!Truthy(p_))
		{
			continue;
		}
		if (!Truthy(Call(P0->V[4], {p_, (Add(E5381->V[1], w_))})))
		{
			Send(seen_, A.push_, {Obj({{A.place_, Get(f_, A.place_)}, {A.say_, Call(P0->V[5], {p_, (Add(E5381->V[1], w_))})}, {A.kind_, V(A.free_)}})});
		}
		else
		{
			if (Truthy(Call(P0->V[6], {p_, E5381->V[0]})))
			{
				Send(seen_, A.push_, {Obj({{A.place_, Get(f_, A.place_)}, {A.say_, V(A.full_)}, {A.kind_, V(A.free_)}})});
			}
			else
			{
				if ((Truthy(next_) && (T3 = (Add((Add(E5381->V[1], w_)), FVal((Num(P->PACE_) * 3.)))), Gt(T3, (D1 = Num(Get(next_, A.from_)), D1 - Num(Call(P0->V[7], {Get(f_, A.place_), Get(next_, A.place_)})))))))
				{
					Send(seen_, A.push_, {Obj({{A.place_, Get(f_, A.place_)}, {A.say_, Cat({V(K[5810]), Do(F_clock, {Get(next_, A.from_)})})}, {A.kind_, V(A.free_)}})});
				}
				else
				{
					if (((Same(Get(f_, A.place_), Get(E5381->V[0], A.last_))) && (LenN(Get(Get(E5381->V[0], A.p_), A.free_)) > 1.)))
					{
						Send(seen_, A.push_, {Obj({{A.place_, Get(f_, A.place_)}, {A.say_, V(K[5811])}, {A.kind_, V(A.free_)}})});
					}
					else
					{
						Send(ok_, A.push_, {FObjB().Spread(f_).Set(A.w_, w_).End()});
					}
				}
			}
		}
	}
	FVal tot_ = Do(F_sum, {Send(ok_, A.map_, {Fn(F_fn_2713, E5381)})});
	if (!Truthy(tot_))
	{
		return Obj({{A.place_, Null}, {A.to_, (Truthy(next_) ? FVal((D2 = Num(Get(next_, A.from_)), D2 - Num(Call(P0->V[7], {Get(E5381->V[0], A.at_), Get(next_, A.place_)})))) : P->DAY_)}, {A.kind_, V(A.idle_)}, {A.seen_, seen_}});
	}
	double u_ = (Num(Send(E5381->V[0], A.rng_, {})) * Num(tot_));
	FVal f_ = GetAt(ok_, (LenN(ok_) - 1.));
	for (FIter Q3(ok_); Q3.Next();)
	{
		FVal q_ = Q3.Value;
		(u_ -= Num(Get(q_, A.weight_)));
		if ((u_ < 0.))
		{
			(f_ = q_);
			break;
		}
	}
	for (FIter Q4(ok_); Q4.Next();)
	{
		FVal q_ = Q4.Value;
		{
			Send(seen_, A.push_, {Obj({{A.place_, Get(q_, A.place_)}, {A.say_, Cat({Do(F_pct, {FVal((Num(Get(q_, A.weight_)) / Num(tot_))), FVal(0.)}), V(K[5812])})}, {A.kind_, V(A.free_)}, {A.win_, FVal((Same(q_, f_)))}})});
		}
	}
	Put(E5381->V[0], A.last_, Get(f_, A.place_));
	return Obj({{A.place_, Get(f_, A.place_)}, {A.to_, FVal(JsMin({Num((Add((Add(E5381->V[1], Get(f_, A.w_))), Get(f_, A.takes_)))), Num((Truthy(next_) ? FVal((D3 = Num(Get(next_, A.from_)), D3 - Num(Call(P0->V[7], {Get(f_, A.place_), Get(next_, A.place_)})))) : P->DAY_))}))}, {A.kind_, V(A.free_)}, {A.seen_, seen_}});
}

/* begin, line 5446 */
static FVal F_begin_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	const FVal& t_ = C[1];
	Call(P0->V[10], {a_});
	FVal c_ = Call(P0->V[11], {a_, t_});
	Put(a_, A.goal_, c_);
	if (!Truthy(Get(c_, A.place_)))
	{
		Put(a_, A.mode_, V(A.idle_));
		Put(a_, A.until_, FVal(JsMax({Num((Add(t_, P->PACE_))), JsMin({Num(Get(c_, A.to_)), Num((Add(t_, FVal(30.))))})})));
		Call(P0->V[9], {a_, t_, Obj({{A.kind_, V(A.idle_)}, {A.place_, Get(a_, A.at_)}, {A.seen_, Get(c_, A.seen_)}})});
		return FVal();
	}
	FVal w_ = Call(P0->V[7], {Get(a_, A.at_), Get(c_, A.place_)});
	if (Truthy(w_))
	{
		Put(a_, A.mode_, V(A.walk_));
		Put(a_, A.until_, (Add(t_, w_)));
		Call(P0->V[9], {a_, t_, Obj({{A.kind_, V(A.walk_)}, {A.from_, Get(a_, A.at_)}, {A.place_, Get(c_, A.place_)}, {A.seen_, Get(c_, A.seen_)}})});
	}
	else
	{
		Call(P0->V[13], {a_, t_});
	}
	return FVal();
}

/* arrive, line 5450 */
static FVal F_arrive_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	const FVal& t_ = C[1];
	FVal c_ = Get(a_, A.goal_);
	FVal q_ = Send(P0->V[3], A.get_, {Get(c_, A.place_)});
	Put(a_, A.at_, Get(c_, A.place_));
	if (!Truthy(Call(P0->V[4], {Get(q_, A.p_), t_})))
	{
		return Call(P0->V[12], {a_, t_});
	}
	Send(Get(q_, A.inside_), A.push_, {a_});
	Put(a_, A.mode_, V(A.do_));
	Put(a_, A.until_, FVal(JsMax({Num((Add(t_, P->PACE_))), Num(Get(c_, A.to_))})));
	Call(P0->V[9], {a_, t_, Obj({{A.kind_, Get(c_, A.kind_)}, {A.place_, Get(c_, A.place_)}, {A.seen_, Get(c_, A.seen_)}})});
	return FVal();
}

/* line 5454 */
static FVal F_fn_2714(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2, T3, T4, T5;
	double D1 = 0;
	const FVal& d_ = C[0];
	FVal p_ = (T1 = Send(P2->V[3], A.get_, {Get(d_, A.place_)}), IsNil(T1) ? FVal() : Get(T1, A.p_));
	return (T5 = (T4 = (T2 = (Truthy(p_) ? FVal((Lt(P1->V[0], Get(d_, A.to_)))) : p_), Truthy(T2) ? FVal((T3 = P1->V[0], Ge(T3, (D1 = Num(Get(d_, A.from_)), D1 - Num(Call(P2->V[7], {Get(P0->V[0], A.at_), Get(d_, A.place_)})))))) : T2), Truthy(T4) ? Call(P2->V[4], {p_, FVal(JsMax({Num(P1->V[0]), Num(Get(d_, A.from_))}))}) : T4), Truthy(T5) ? FVal(!Truthy(Call(P2->V[6], {p_, P0->V[0]}))) : T5);
}

/* line 5458 */
static FVal F_fn_2715(const FCall& C)
{
	const FVal& a_ = C[0];
	return Obj({{A.p_, Get(a_, A.p_)}, {A.i_, Get(a_, A.i_)}, {A.segs_, Get(a_, A.segs_)}});
}

/* line 5458 */
static FVal F_fn_2717(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal(((Ge(P0->V[0], Get(s_, A.a_))) && (Lt(P0->V[0], Get(s_, A.b_)))));
}

/* line 5458 */
static FVal F_fn_2716(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& a_ = C[0];
	return Obj({{A.p_, Get(a_, A.p_)}, {A.i_, Get(a_, A.i_)}, {A.seg_, (T1 = Send(Get(a_, A.segs_), A.find_, {Fn(F_fn_2717, P0)}), Truthy(T1) ? T1 : GetAt(Get(a_, A.segs_), (LenN(Get(a_, A.segs_)) - 1.)))}});
}

/* at, line 5458 */
static FVal F_at_7(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5411 = NewEnv(P0, 1);
	E5411->V[0] = C[0];
	return Send(P0->V[8], A.map_, {Fn(F_fn_2716, E5411)});
}

/* simDay, line 5427 */
FVal F_simDay(const FCall& C)
{
	FVal T1;
	FEnvPtr E5366 = NewEnv(nullptr, 14);
	E5366->V[0] = C[0];
	E5366->V[1] = C[1];
	E5366->V[2] = C[2];
	E5366->V[3] = NewMap(Send(Get(E5366->V[0], A.places_), A.map_, {Fn(F_fn_2706, E5366)}));
	FVal log_ = NewArr();
	E5366->V[4] = Fn(F_openAt_1, E5366);
	E5366->V[5] = Fn(F_why_1, E5366);
	E5366->V[6] = Fn(F_full_1, E5366);
	E5366->V[7] = Fn(F_walk_13, E5366);
	E5366->V[8] = Send(Get(E5366->V[0], A.people_), A.map_, {Fn(F_fn_2708, E5366)});
	E5366->V[9] = Fn(F_put_14, E5366);
	E5366->V[10] = Fn(F_leave_2, E5366);
	E5366->V[11] = Fn(F_choose_2, E5366);
	E5366->V[12] = Fn(F_begin_1, E5366);
	E5366->V[13] = Fn(F_arrive_1, E5366);
	{
		FEnvPtr E5398 = NewEnv(E5366, 1);
		E5398->V[0] = FVal(0.);
		for (; (Lt(E5398->V[0], P->DAY_)); E5398 = CopyEnv(E5398), void((E5398->V[0] = (Add(E5398->V[0], P->PACE_)))))
		{
			for (FIter Q1(Send(E5366->V[3], A.values_, {})); Q1.Next();)
			{
				FVal q_ = Q1.Value;
				{
					if (!Truthy(Call(E5366->V[4], {Get(q_, A.p_), E5398->V[0]})))
					{
						for (FIter Q2(FArrB().Spread(Get(q_, A.inside_)).End()); Q2.Next();)
						{
							FVal a_ = Q2.Value;
							Send(log_, A.push_, {Obj({{A.t_, E5398->V[0]}, {A.who_, Get(Get(a_, A.p_), A.id_)}, {A.place_, Get(Get(q_, A.p_), A.id_)}})});
							Call(E5366->V[12], {a_, E5398->V[0]});
						}
					}
				}
			}
			for (FIter Q3(E5366->V[8]); Q3.Next();)
			{
				FEnvPtr E5403 = NewEnv(E5398, 1);
				E5403->V[0] = Q3.Value;
				if (IsNull(Get(E5403->V[0], A.mode_)))
				{
					Call(E5366->V[12], {E5403->V[0], E5398->V[0]});
					continue;
				}
				if ((Truthy(Send(Arr({V(A.do_), V(A.idle_)}), A.includes_, {Get(E5403->V[0], A.mode_)})) && !Is((T1 = Get(E5403->V[0], A.goal_), IsNil(T1) ? FVal() : Get(T1, A.kind_)), A.duty_)))
				{
					FVal d_ = Send(Get(E5403->V[0], A.duties_), A.find_, {Fn(F_fn_2714, E5403)});
					if (Truthy(d_))
					{
						Call(E5366->V[12], {E5403->V[0], E5398->V[0]});
						continue;
					}
				}
				if ((Ge(E5398->V[0], Get(E5403->V[0], A.until_))))
				{
					(Is(Get(E5403->V[0], A.mode_), A.walk_) ? Call(E5366->V[13], {E5403->V[0], E5398->V[0]}) : Call(E5366->V[12], {E5403->V[0], E5398->V[0]}));
				}
			}
		}
	}
	for (FIter Q4(E5366->V[8]); Q4.Next();)
	{
		FVal a_ = Q4.Value;
		{
			Call(E5366->V[9], {a_, P->DAY_});
		}
	}
	return Obj({{A.who_, Send(E5366->V[8], A.map_, {Fn(F_fn_2715, E5366)})}, {A.at_, Fn(F_at_7, E5366)}, {A.log_, log_}, {A.walk_, E5366->V[7]}});
}

/* up, line 5462 */
static FVal F_up_23(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.site_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* line 5462 */
static FVal F_fn_2718(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return ((Same(Get(Get(a_, A.seg_), A.place_), Get(P0->V[0], A.id_))) ? Send(Arr({V(A.duty_), V(A.free_), V(A.idle_)}), A.includes_, {Get(Get(a_, A.seg_), A.kind_)}) : FVal(false));
}

/* by, line 5462 */
static FVal F_by_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5416 = NewEnv(P0, 1);
	E5416->V[0] = C[0];
	return Send(P0->V[5], A.filter_, {Fn(F_fn_2718, E5416)});
}

/* line 5463 */
static FVal F_fn_2719(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& d_ = C[0];
	(T1 = GetAt(Get(d_, A.places_), P1->V[0]), Put(T1, A.x_, FVal(JsRound(Num(Do(F_clamp, {(Add(Get(P1->V[2], A.x_), FVal(((Num(Get(P0->V[0], A.dx_)) / Num(Get(P1->V[1], A.width_))) * 100.)))), FVal(6.), FVal(94.)}))))));
	(T2 = GetAt(Get(d_, A.places_), P1->V[0]), Put(T2, A.y_, FVal(JsRound(Num(Do(F_clamp, {(Add(Get(P1->V[2], A.y_), FVal(((Num(Get(P0->V[0], A.dy_)) / Num(Get(P1->V[1], A.height_))) * 52.)))), FVal(7.), FVal(45.)}))))));
	return FVal();
}

/* move, line 5463 */
static FVal F_move_30(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5419 = NewEnv(P0, 1);
	E5419->V[0] = C[0];
	return Call(P1->V[4], {V(K[5187]), Fn(F_fn_2719, E5419), (Add(V(A.mp_), P0->V[0]))});
}

/* move, line 5463 */
static FVal F_move_29(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5418 = NewEnv(P0, 3);
	const FVal& e_ = C[0];
	E5418->V[0] = C[1];
	E5418->V[1] = Send(Send(Get(e_, A.currentTarget_), A.closest_, {V(K[5813])}), A.getBoundingClientRect_, {});
	E5418->V[2] = GetAt(Get(P0->V[1], A.places_), E5418->V[0]);
	Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.pick_, (Add(V(K[5364]), Get(E5418->V[2], A.id_)))}})});
	Do(F_drag, {e_, Obj({{A.threshold_, FVal(4.)}, {A.cursor_, V(A.move_)}, {A.move_, Fn(F_move_30, E5418)}})});
	return FVal();
}

/* line 5464 */
static FVal F_fn_2721(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return Do(F_html, {Tpl(1215), (Add(Get(P0->V[0], A.id_), Get(q_, A.id_))), Get(P0->V[0], A.x_), Get(P0->V[0], A.y_), Get(q_, A.x_), Get(q_, A.y_)});
}

/* line 5464 */
static FVal F_fn_2720(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5421 = NewEnv(P0, 1);
	E5421->V[0] = C[0];
	const FVal& i_ = C[1];
	return Send(Send(Get(P0->V[1], A.places_), A.slice_, {(Add(i_, FVal(1.)))}), A.map_, {Fn(F_fn_2721, E5421)});
}

/* line 5465 */
static FVal F_fn_2723(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Call(P1->V[7], {e_, P0->V[1]});
}

/* line 5465 */
static FVal F_fn_2724(const FCall& C)
{
	const FVal& e_ = C[0];
	return Send(e_, A.stopPropagation_, {});
}

/* line 5465 */
static FVal F_fn_2726(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	return FVal((!Same(k_, Get(P0->V[0], A.id_))));
}

/* line 5465 */
static FVal F_fn_2725(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.site_), P1->V[0], Obj({{A.shut_, (Truthy(P0->V[2]) ? FromEntries(Send(Entries(Get(P1->V[3], A.shut_)), A.filter_, {Fn(F_fn_2726, P0)})) : FObjB().Spread(Get(P1->V[3], A.shut_)).SetAt(Get(P0->V[0], A.id_), P1->V[2]).End())}})});
}

/* line 5465 */
static FVal F_fn_2727(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& k_ = C[0];
	return Do(F_html, {Tpl(1217), k_, (T1 = GetAt(P0->V[3], k_), Truthy(T1) ? Do(F_html, {Tpl(1218), P->Face_, Get(Get(GetAt(P0->V[3], k_), A.p_), A.face_), FVal(26.)}) : T1)});
}

/* line 5465 */
static FVal F_fn_2722(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E5423 = NewEnv(P0, 4);
	E5423->V[0] = C[0];
	E5423->V[1] = C[1];
	E5423->V[2] = FVal((!IsUndef(GetAt(Get(P0->V[3], A.shut_), Get(E5423->V[0], A.id_))) && (Ge(P0->V[2], GetAt(Get(P0->V[3], A.shut_), Get(E5423->V[0], A.id_))))));
	FVal open_ = (T1 = Do(F_openHours, {E5423->V[0], P0->V[2]}), Truthy(T1) ? FVal(!Truthy(E5423->V[2])) : T1);
	E5423->V[3] = Call(P0->V[6], {E5423->V[0]});
	return Do(F_html, {Tpl(1216), Get(E5423->V[0], A.id_), Do(F_cx, {V(A.spot_), (!Truthy(open_) ? V(A.shut_) : FVal(false)), ((Same(Get(P0->V[3], A.pick_), (Add(V(K[5364]), Get(E5423->V[0], A.id_))))) ? V(A.on_) : FVal(false))}), Obj({{A.left_, (Add(Get(E5423->V[0], A.x_), V(K[29])))}, {A.top_, (Add(FVal(((Num(Get(E5423->V[0], A.y_)) / 52.) * 100.)), V(K[29])))}}), Fn(F_fn_2723, E5423), P->Art_, Get(E5423->V[0], A.art_), FVal(22.), Get(E5423->V[0], A.title_), (Add(V(K[5824]), Get(E5423->V[0], A.id_))), (Truthy(E5423->V[2]) ? V(K[3645]) : V(K[5825])), (Truthy(E5423->V[2]) ? V(K[3645]) : V(K[5825])), Fn(F_fn_2724, E5423), Fn(F_fn_2725, E5423), Do(F_icon, {(Truthy(open_) ? V(A.unlock_) : V(A.lock_)), V(A.s_)}), Send(Do(F_range, {FVal(JsMin({Num(Get(E5423->V[0], A.room_)), 4.}))}), A.map_, {Fn(F_fn_2727, E5423)}), ((Gt(Get(E5423->V[0], A.room_), 4.)) ? Do(F_html, {Tpl(1219), FVal((Num(Get(E5423->V[0], A.room_)) - 4.))}) : FVal(false))});
}

/* line 5466 */
static FVal F_fn_2728(const FCall& C)
{
	const FVal& a_ = C[0];
	return FVal(Is(Get(Get(a_, A.seg_), A.kind_), A.walk_));
}

/* line 5466 */
static FVal F_fn_2730(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), Get(Get(P0->V[0], A.seg_), A.from_))));
}

/* line 5466 */
static FVal F_fn_2731(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((Same(Get(z_, A.id_), Get(Get(P0->V[0], A.seg_), A.place_))));
}

/* line 5466 */
static FVal F_fn_2729(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E5430 = NewEnv(P0, 1);
	E5430->V[0] = C[0];
	FVal p_ = Send(Get(P0->V[1], A.places_), A.find_, {Fn(F_fn_2730, E5430)});
	FVal q_ = Send(Get(P0->V[1], A.places_), A.find_, {Fn(F_fn_2731, E5430)});
	FVal k_ = Do(F_lerp, {FVal(0.16), FVal(0.84), Do(F_clamp, {FVal(((Num(P0->V[2]) - Num(Get(Get(E5430->V[0], A.seg_), A.a_))) / (Num(Get(Get(E5430->V[0], A.seg_), A.b_)) - Num(Get(Get(E5430->V[0], A.seg_), A.a_))))), FVal(0.), FVal(1.)})});
	return (T1 = (Truthy(p_) ? q_ : p_), Truthy(T1) ? Do(F_html, {Tpl(1220), (Add(V(A.w_), Get(Get(E5430->V[0], A.p_), A.id_))), Obj({{A.left_, (Add(Do(F_lerp, {Get(p_, A.x_), Get(q_, A.x_), k_}), V(K[29])))}, {A.top_, (Add(FVal(((Num(Do(F_lerp, {Get(p_, A.y_), Get(q_, A.y_), k_})) / 52.) * 100.)), V(K[29])))}}), Cat({Get(Get(E5430->V[0], A.p_), A.title_), V(K[5829]), Get(q_, A.title_)}), P->Face_, Get(Get(E5430->V[0], A.p_), A.face_), FVal(26.)}) : T1);
}

/* SiteMap, line 5461 */
FVal F_SiteMap(const FCall& C)
{
	FEnvPtr E5414 = NewEnv(nullptr, 8);
	const FVal Q1 = C[0];
	E5414->V[0] = Get(Q1, A.id_);
	E5414->V[1] = Get(Q1, A.r_);
	FVal day_ = Get(Q1, A.day_);
	E5414->V[2] = Get(Q1, A.t_);
	E5414->V[3] = Do(F_siUi, {E5414->V[0]});
	E5414->V[4] = Fn(F_up_23, E5414);
	E5414->V[5] = Send(day_, A.at_, {E5414->V[2]});
	E5414->V[6] = Fn(F_by_1, E5414);
	double dark_ = (Num(Do(F_clamp, {FVal(((Lt(E5414->V[2], 420.)) ? ((420. - Num(E5414->V[2])) / 120.) : ((Gt(E5414->V[2], 1140.)) ? ((Num(E5414->V[2]) - 1140.) / 120.) : 0.))), FVal(0.), FVal(1.)})) * 0.5);
	E5414->V[7] = Fn(F_move_29, E5414);
	return Do(F_html, {Tpl(1214), P->GROUND_, Send(Get(E5414->V[1], A.places_), A.flatMap_, {Fn(F_fn_2720, E5414)}), FVal(dark_), Send(Get(E5414->V[1], A.places_), A.map_, {Fn(F_fn_2722, E5414)}), Send(Send(E5414->V[5], A.filter_, {Fn(F_fn_2728, E5414)}), A.map_, {Fn(F_fn_2729, E5414)})});
}

/* line 5469 */
static FVal F_fn_2732(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_simDay, {P0->V[1], Get(P0->V[2], A.seed_), Get(P0->V[2], A.shut_)});
}

/* up, line 5469 */
static FVal F_up_24(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.site_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* line 5469 */
static FVal F_fn_2733(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), P0->V[0])));
}

/* name, line 5469 */
static FVal F_name_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E5436 = NewEnv(P0, 1);
	E5436->V[0] = C[0];
	return (T2 = (T1 = Send(Get(P0->V[1], A.places_), A.find_, {Fn(F_fn_2733, E5436)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : V(A.gone_));
}

/* line 5470 */
static FVal F_fn_2734(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& dt_ = C[0];
	return Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.at_, FVal((Mod(Num((Add(Get(P0->V[2], A.at_), FVal((Num(dt_) * 40.))))), Num(P->DAY_))))}})});
}

/* line 5471 */
static FVal F_fn_2735(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	FVal q_ = GetAt(Get(GetAt(Get(d_, A.people_), P1->V[0]), A.duties_), P1->V[1]);
	double dv_ = (JsRound(((Num(Get(P0->V[0], A.dx_)) / Num(P1->V[3])) / 15.)) * 15.);
	if (Is(P1->V[2], A.from_))
	{
		Put(q_, A.from_, Do(F_clamp, {(Add(Get(P1->V[4], A.from_), FVal(dv_))), FVal(0.), FVal((Num(Get(P1->V[4], A.to_)) - 15.))}));
	}
	else
	{
		if (Is(P1->V[2], A.to_))
		{
			Put(q_, A.to_, Do(F_clamp, {(Add(Get(P1->V[4], A.to_), FVal(dv_))), (Add(Get(P1->V[4], A.from_), FVal(15.))), P->DAY_}));
		}
		else
		{
			double len_ = (Num(Get(P1->V[4], A.to_)) - Num(Get(P1->V[4], A.from_)));
			Put(q_, A.from_, Do(F_clamp, {(Add(Get(P1->V[4], A.from_), FVal(dv_))), FVal(0.), FVal((Num(P->DAY_) - len_))}));
			Put(q_, A.to_, (Add(Get(q_, A.from_), FVal(len_))));
		}
	}
	return FVal();
}

/* move, line 5471 */
static FVal F_move_31(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5440 = NewEnv(P0, 1);
	E5440->V[0] = C[0];
	return Call(P1->V[5], {V(K[5830]), Fn(F_fn_2735, E5440), Cat({V(A.duty_), P0->V[0], V(K[31]), P0->V[1]})});
}

/* edge, line 5471 */
static FVal F_edge_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5439 = NewEnv(P0, 5);
	const FVal& e_ = C[0];
	E5439->V[0] = C[1];
	E5439->V[1] = C[2];
	E5439->V[2] = C[3];
	Send(e_, A.stopPropagation_, {});
	FVal lane_ = Send(Send(Get(e_, A.currentTarget_), A.closest_, {V(K[5619])}), A.getBoundingClientRect_, {});
	E5439->V[3] = FVal(((Num(Get(lane_, A.width_)) - 18.) / Num(P->DAY_)));
	E5439->V[4] = GetAt(Get(GetAt(Get(P0->V[1], A.people_), E5439->V[0]), A.duties_), E5439->V[1]);
	Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.pick_, Cat({V(K[4768]), Get(GetAt(Get(P0->V[1], A.people_), E5439->V[0]), A.id_), V(K[31]), E5439->V[1]})}})});
	Do(F_drag, {e_, Obj({{A.threshold_, FVal(3.)}, {A.cursor_, (Truthy(E5439->V[2]) ? V(K[241]) : V(A.move_))}, {A.move_, Fn(F_move_31, E5439)}})});
	return FVal();
}

/* line 5472 */
static FVal F_fn_2737(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.site_), P1->V[0], Obj({{A.pick_, (Add(V(K[4768]), Get(Get(P0->V[0], A.p_), A.id_)))}})});
}

/* line 5472 */
static FVal F_fn_2739(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), Get(P0->V[0], A.place_))));
}

/* line 5472 */
static FVal F_fn_2740(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& e_ = C[0];
	return Call(P3->V[7], {e_, P2->V[1], P0->V[1]});
}

/* line 5472 */
static FVal F_fn_2741(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& e_ = C[0];
	return Call(P3->V[7], {e_, P2->V[1], P0->V[1], V(A.from_)});
}

/* line 5472 */
static FVal F_fn_2742(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& e_ = C[0];
	return Call(P3->V[7], {e_, P2->V[1], P0->V[1], V(A.to_)});
}

/* line 5472 */
static FVal F_fn_2738(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	FEnvPtr E5446 = NewEnv(P0, 2);
	E5446->V[0] = C[0];
	E5446->V[1] = C[1];
	return Do(F_html, {Tpl(1223), (Add(V(A.d_), E5446->V[1])), Do(F_cx, {V(A.duty_), ((Same(Get(P2->V[2], A.pick_), Cat({V(K[4768]), Get(Get(P1->V[0], A.p_), A.id_), V(K[31]), E5446->V[1]}))) ? V(A.on_) : FVal(false))}), Obj({{A.left_, Call(P0->V[0], {Get(E5446->V[0], A.from_)})}, {A.width_, Call(P0->V[1], {Get(E5446->V[0], A.from_), Get(E5446->V[0], A.to_)})}, {K[235], (T1 = GetAt(P->TINT_, Send(Get(P2->V[1], A.places_), A.findIndex_, {Fn(F_fn_2739, E5446)})), Truthy(T1) ? T1 : V(K[5837]))}}), Cat({Call(P2->V[6], {Get(E5446->V[0], A.place_)}), V(K[1465]), Do(F_clock, {Get(E5446->V[0], A.from_)}), V(K[1212]), Do(F_clock, {FVal((Mod(Num(Get(E5446->V[0], A.to_)), Num(P->DAY_))))})}), Fn(F_fn_2740, E5446), Fn(F_fn_2741, E5446), Fn(F_fn_2742, E5446)});
}

/* line 5472 */
static FVal F_fn_2744(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), Get(P0->V[0], A.place_))));
}

/* line 5472 */
static FVal F_fn_2743(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	FEnvPtr E5451 = NewEnv(P0, 1);
	E5451->V[0] = C[0];
	const FVal& k_ = C[1];
	return Do(F_html, {Tpl(1224), (Add(V(A.s_), k_)), Do(F_cx, {V(A.lived_), Get(E5451->V[0], A.kind_), (((Ge(P2->V[4], Get(E5451->V[0], A.a_))) && (Lt(P2->V[4], Get(E5451->V[0], A.b_)))) ? V(A.now_) : FVal(false))}), Obj({{A.left_, Call(P0->V[0], {Get(E5451->V[0], A.a_)})}, {A.width_, Call(P0->V[1], {Get(E5451->V[0], A.a_), Get(E5451->V[0], A.b_)})}, {K[235], (T1 = GetAt(P->TINT_, Send(Get(P2->V[1], A.places_), A.findIndex_, {Fn(F_fn_2744, E5451)})), Truthy(T1) ? T1 : V(K[5838]))}}), Cat({GetAt(Obj({{A.duty_, V(K[5839])}, {A.free_, V(K[5840])}, {A.walk_, V(K[5841])}, {A.idle_, V(K[5842])}}), Get(E5451->V[0], A.kind_)), Call(P2->V[6], {Get(E5451->V[0], A.place_)}), V(K[4]), Do(F_clock, {Get(E5451->V[0], A.a_)}), V(K[1212]), Do(F_clock, {FVal((Mod(Num(Get(E5451->V[0], A.b_)), Num(P->DAY_))))})}), ((Is(Get(E5451->V[0], A.kind_), A.walk_) || ((Num(Get(E5451->V[0], A.b_)) - Num(Get(E5451->V[0], A.a_))) < 70.)) ? V(K[5]) : Call(P2->V[6], {Get(E5451->V[0], A.place_)}))});
}

/* items, line 5472 */
static FVal F_items_17(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5445 = NewEnv(P0, 2);
	E5445->V[0] = C[0];
	E5445->V[1] = C[1];
	return Do(F_html, {Tpl(1222), Send(Get(Get(P0->V[0], A.p_), A.duties_), A.map_, {Fn(F_fn_2738, E5445)}), Send(Get(P0->V[0], A.segs_), A.map_, {Fn(F_fn_2743, E5445)})});
}

/* line 5472 */
static FVal F_fn_2736(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E5443 = NewEnv(P0, 2);
	E5443->V[0] = C[0];
	E5443->V[1] = C[1];
	return Obj({{A.id_, Get(Get(E5443->V[0], A.p_), A.id_)}, {A.h_, FVal(42.)}, {A.labCls_, (T2 = (T1 = Get(P0->V[2], A.pick_), IsNil(T1) ? FVal() : Send(T1, A.startsWith_, {(Add(V(K[4768]), Get(Get(E5443->V[0], A.p_), A.id_)))})), Truthy(T2) ? V(A.chosen_) : T2)}, {A.label_, Do(F_html, {Tpl(1221), (Add(V(K[5834]), Get(Get(E5443->V[0], A.p_), A.id_))), Fn(F_fn_2737, E5443), P->Face_, Get(Get(E5443->V[0], A.p_), A.face_), FVal(26.), Get(Get(E5443->V[0], A.p_), A.title_), Get(Get(E5443->V[0], A.p_), A.job_)})}, {A.items_, Fn(F_items_17, E5443)}});
}

/* line 5472 */
static FVal F_fn_2745(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal((Lt(Get(p_, A.room_), 9.)));
}

/* line 5472 */
static FVal F_fn_2747(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return ((Same(Get(Get(a_, A.seg_), A.place_), Get(P0->V[0], A.id_))) ? Send(Arr({V(A.duty_), V(A.free_)}), A.includes_, {Get(Get(a_, A.seg_), A.kind_)}) : FVal(false));
}

/* line 5472 */
static FVal F_fn_2749(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return ((Same(Get(s_, A.place_), Get(P1->V[0], A.id_))) ? Arr({Get(s_, A.a_), Get(s_, A.b_)}) : NewArr());
}

/* line 5472 */
static FVal F_fn_2748(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return Send(Get(a_, A.segs_), A.flatMap_, {Fn(F_fn_2749, P0)});
}

/* line 5472 */
static FVal F_fn_2750(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(a_) - Num(b_)));
}

/* line 5472 */
static FVal F_fn_2751(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal a_ = ItemAt(Q1, 0);
	FVal b_ = ItemAt(Q1, 1);
	return FVal((Gt(b_, a_)));
}

/* line 5472 */
static FVal F_fn_2752(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal a_ = ItemAt(Q1, 0);
	FVal b_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(1227), (Add(V(A.o_), a_)), Obj({{A.left_, Call(P0->V[0], {a_})}, {A.width_, Call(P0->V[1], {a_, b_})}})});
}

/* line 5472 */
static FVal F_fn_2755(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2;
	const FVal& s_ = C[0];
	return (T2 = (T1 = ((Same(Get(s_, A.place_), Get(P2->V[0], A.id_))) ? Send(Arr({V(A.duty_), V(A.free_)}), A.includes_, {Get(s_, A.kind_)}) : FVal(false)), Truthy(T1) ? FVal((Ge(P0->V[0], Get(s_, A.a_)))) : T1), Truthy(T2) ? FVal((Lt(P0->V[0], Get(s_, A.b_)))) : T2);
}

/* line 5472 */
static FVal F_fn_2754(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return Send(Get(a_, A.segs_), A.some_, {Fn(F_fn_2755, P0)});
}

/* line 5472 */
static FVal F_fn_2753(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E5462 = NewEnv(P0, 1);
	const FVal& c_ = C[0];
	const FVal& k_ = C[1];
	E5462->V[0] = FVal((Num((Add(c_, GetAt(P0->V[2], (Add(k_, FVal(1.))))))) / 2.));
	double n_ = LenN(Send(Get(P2->V[3], A.who_), A.filter_, {Fn(F_fn_2754, E5462)}));
	return (Truthy(n_) ? Do(F_html, {Tpl(1229), k_, Do(F_cx, {V(A.occ_), ((Ge(n_, Get(P1->V[0], A.room_))) ? V(A.full_) : FVal(false))}), Obj({{A.left_, Call(P0->V[0], {c_})}, {A.width_, Call(P0->V[1], {c_, GetAt(P0->V[2], (Add(k_, FVal(1.))))})}, {A.height_, (Add(FVal(JsMax({3., ((n_ / Num(Get(P1->V[0], A.room_))) * 15.)})), V(A.px_)))}, {K[235], GetAt(P->TINT_, Send(Get(P2->V[1], A.places_), A.indexOf_, {P1->V[0]}))}}), Cat({FVal(n_), V(K[1542]), Get(P1->V[0], A.room_)})}) : Null);
}

/* items, line 5472 */
static FVal F_items_18(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	FEnvPtr E5456 = NewEnv(P0, 3);
	E5456->V[0] = C[0];
	E5456->V[1] = C[1];
	E5456->V[2] = Send(Do(F_uniq, {FArrB().Add(FVal(0.)).Add(P->DAY_).Spread(Send(Get(P1->V[3], A.who_), A.flatMap_, {Fn(F_fn_2748, E5456)})).End()}), A.sort_, {Fn(F_fn_2750, E5456)});
	FVal o_ = (T1 = Get(P0->V[0], A.opens_), Truthy(T1) ? T1 : FVal(0.));
	FVal z_ = (T2 = Get(P0->V[0], A.closes_), IsNil(T2) ? P->DAY_ : T2);
	return Do(F_html, {Tpl(1226), Send(Send(((Le(o_, z_)) ? Arr({Arr({FVal(0.), o_}), Arr({z_, P->DAY_})}) : Arr({Arr({z_, o_})})), A.filter_, {Fn(F_fn_2751, E5456)}), A.map_, {Fn(F_fn_2752, E5456)}), (!IsUndef(GetAt(Get(P1->V[2], A.shut_), Get(P0->V[0], A.id_))) ? Do(F_html, {Tpl(1228), Obj({{A.left_, Call(E5456->V[0], {GetAt(Get(P1->V[2], A.shut_), Get(P0->V[0], A.id_))})}, {A.width_, Call(E5456->V[1], {GetAt(Get(P1->V[2], A.shut_), Get(P0->V[0], A.id_)), (((Le(o_, z_)) && (Lt(GetAt(Get(P1->V[2], A.shut_), Get(P0->V[0], A.id_)), z_))) ? z_ : P->DAY_)})}})}) : FVal(false)), Send(Send(E5456->V[2], A.slice_, {FVal(0.), FVal((-1.))}), A.map_, {Fn(F_fn_2753, E5456)})});
}

/* line 5472 */
static FVal F_fn_2746(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5454 = NewEnv(P0, 1);
	E5454->V[0] = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.id_, (Add(V(A.pl_), Get(E5454->V[0], A.id_)))}, {A.h_, FVal(19.)}, {A.label_, Do(F_html, {Tpl(1225), Cat({V(K[2613]), GetAt(P->TINT_, Send(Get(P0->V[1], A.places_), A.indexOf_, {E5454->V[0]}))}), Get(E5454->V[0], A.title_), FVal(LenN(Send(Send(P0->V[3], A.at_, {P0->V[4]}), A.filter_, {Fn(F_fn_2747, E5454)}))), Get(E5454->V[0], A.room_)})}, {A.items_, Fn(F_items_18, E5454)}});
}

/* act, line 5473 */
static FVal F_act_180(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.play_, FVal(!Truthy(Get(P0->V[2], A.play_)))}})});
}

/* line 5473 */
static FVal F_fn_2756(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.shut_, NewObj()}})});
}

/* line 5473 */
static FVal F_fn_2757(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.seed_, FVal(JsRound(Num(v_)))}})});
}

/* act, line 5473 */
static FVal F_act_181(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.seed_, FVal((Mod(((Num(Get(P0->V[2], A.seed_)) * 7.) + 3.), 997.)))}})});
}

/* line 5473 */
static FVal F_fn_2758(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.at_, FVal((JsRound((Num(v_) / 5.)) * 5.))}, {A.play_, FVal(false)}})});
}

/* line 5473 */
static FVal F_fn_2759(const FCall& C)
{
	const FVal& v_ = C[0];
	return Send(ToText(FVal((Num(v_) / 60.))), A.padStart_, {FVal(2.), V(K[30])});
}

/* SiStage, line 5468 */
FVal F_SiStage(const FCall& C)
{
	FEnvPtr E5433 = NewEnv(nullptr, 8);
	const FVal Q1 = C[0];
	E5433->V[0] = Get(Q1, A.id_);
	E5433->V[1] = Get(Q1, A.r_);
	E5433->V[2] = Do(F_siUi, {E5433->V[0]});
	E5433->V[3] = Do(F_useMemo, {Fn(F_fn_2732, E5433), Arr({E5433->V[1], Get(E5433->V[2], A.seed_), JsonText(Get(E5433->V[2], A.shut_))})});
	E5433->V[4] = Do(F_clamp, {Get(E5433->V[2], A.at_), FVal(0.), FVal((Num(P->DAY_) - 1.))});
	E5433->V[5] = Fn(F_up_24, E5433);
	E5433->V[6] = Fn(F_name_3, E5433);
	Do(F_useTicker, {Get(E5433->V[2], A.play_), Fn(F_fn_2734, E5433)});
	E5433->V[7] = Fn(F_edge_2, E5433);
	FVal lanes_ = FArrB().Spread(Send(Get(E5433->V[3], A.who_), A.map_, {Fn(F_fn_2736, E5433)})).Spread(Send(Send(Get(E5433->V[1], A.places_), A.filter_, {Fn(F_fn_2745, E5433)}), A.map_, {Fn(F_fn_2746, E5433)})).End();
	return Do(F_html, {Tpl(1230), P->SiteMap_, E5433->V[0], E5433->V[1], E5433->V[3], E5433->V[4], Do(F_btn, {Obj({{A.icon_, (Truthy(Get(E5433->V[2], A.play_)) ? V(A.pause_) : V(A.play_))}, {A.kind_, V(K[5595])}, {A.id_, V(A.playDay_)}, {A.tip_, V(K[5853])}, {A.act_, Fn(F_act_180, E5433)}})}), Do(F_clock, {E5433->V[4]}), ((LenN(Keys(Get(E5433->V[2], A.shut_))) > 0.) ? Do(F_html, {Tpl(1231), Fn(F_fn_2756, E5433), Do(F_plural, {FVal(LenN(Keys(Get(E5433->V[2], A.shut_)))), V(A.place_)}), Do(F_icon, {V(A.x_), V(A.s_)})}) : FVal(false)), P->SayNum_, Get(E5433->V[2], A.seed_), Fn(F_fn_2757, E5433), Do(F_btn, {Obj({{A.icon_, V(A.dice_)}, {A.kind_, V(K[2420])}, {A.id_, V(A.otherDay_)}, {A.tip_, V(K[5855])}, {A.act_, Fn(F_act_181, E5433)}})}), P->Timeline_, P->DAY_, FVal(120.), lanes_, E5433->V[4], Fn(F_fn_2758, E5433), Fn(F_fn_2759, E5433), FVal(142.)});
}

/* line 5477 */
static FVal F_fn_2760(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(Get(q_, A.p_), A.id_), P0->V[3])));
}

/* line 5477 */
static FVal F_fn_2761(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal(((Ge(Get(P0->V[2], A.at_), Get(q_, A.a_))) && (Lt(Get(P0->V[2], A.at_), Get(q_, A.b_)))));
}

/* line 5478 */
static FVal F_fn_2762(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), P0->V[0])));
}

/* nm, line 5478 */
static FVal F_nm_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5474 = NewEnv(P0, 1);
	E5474->V[0] = C[0];
	return Send(Get(P0->V[1], A.places_), A.find_, {Fn(F_fn_2762, E5474)});
}

/* line 5479 */
static FVal F_fn_2764(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.site_), P1->V[0], Obj({{A.pick_, (Add(V(K[4768]), Get(P0->V[0], A.id_)))}})});
}

/* line 5479 */
static FVal F_fn_2763(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5476 = NewEnv(P0, 1);
	E5476->V[0] = C[0];
	return Do(F_html, {Tpl(1234), Get(E5476->V[0], A.id_), Do(F_cx, {V(A.chip_), ((Same(Get(E5476->V[0], A.id_), P0->V[3])) ? V(A.on_) : FVal(false))}), Fn(F_fn_2764, E5476), P->Face_, Get(E5476->V[0], A.face_), FVal(17.), Get(E5476->V[0], A.title_)});
}

/* line 5479 */
static FVal F_fn_2765(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& c_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1235), i_, Do(F_cx, {V(A.whyr_), (T1 = Get(c_, A.win_), Truthy(T1) ? V(A.win_) : T1)}), (Add(i_, FVal(1.))), P->Art_, (T2 = Call(P0->V[4], {Get(c_, A.place_)}), IsNil(T2) ? FVal() : Get(T2, A.art_)), FVal(22.), (T3 = Call(P0->V[4], {Get(c_, A.place_)}), IsNil(T3) ? FVal() : Get(T3, A.title_)), (Is(Get(c_, A.kind_), A.duty_) ? V(A.duty_) : V(K[5869])), (Truthy(Get(c_, A.win_)) ? V(A.ok_) : V(A.dim_)), Get(c_, A.say_), Do(F_icon, {(Truthy(Get(c_, A.win_)) ? V(A.check_) : V(A.x_)), V(A.s_)})});
}

/* WhyTab, line 5476 */
FVal F_WhyTab(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E5471 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E5471->V[0] = Get(Q1, A.id_);
	E5471->V[1] = Get(Q1, A.r_);
	E5471->V[2] = Do(F_siUi, {E5471->V[0]});
	FVal day_ = Do(F_simDay, {E5471->V[1], Get(E5471->V[2], A.seed_), Get(E5471->V[2], A.shut_)});
	E5471->V[3] = (Truthy((T1 = Get(E5471->V[2], A.pick_), IsNil(T1) ? FVal() : Send(T1, A.startsWith_, {V(K[4768])}))) ? GetAt(Send(Get(E5471->V[2], A.pick_), A.split_, {V(K[31])}), 1.) : (T2 = GetAt(Get(E5471->V[1], A.people_), FVal(0.)), IsNil(T2) ? FVal() : Get(T2, A.id_)));
	FVal a_ = Send(Get(day_, A.who_), A.find_, {Fn(F_fn_2760, E5471)});
	FVal s_ = (T3 = a_, IsNil(T3) ? FVal() : Send(Get(T3, A.segs_), A.find_, {Fn(F_fn_2761, E5471)}));
	if (!Truthy(s_))
	{
		return Do(F_html, {Tpl(1232)});
	}
	E5471->V[4] = Fn(F_nm_1, E5471);
	FVal verb_ = GetAt(Obj({{A.duty_, V(K[5857])}, {A.free_, V(K[5858])}, {A.walk_, V(K[5859])}, {A.idle_, V(K[5860])}}), Get(s_, A.kind_));
	return Do(F_html, {Tpl(1233), P->Face_, Get(Get(a_, A.p_), A.face_), FVal(44.), Get(Get(a_, A.p_), A.title_), verb_, (T4 = Call(E5471->V[4], {Get(s_, A.place_)}), IsNil(T4) ? FVal() : Get(T4, A.title_)), Do(F_clock, {Get(s_, A.a_)}), Do(F_clock, {FVal((Mod(Num(Get(s_, A.b_)), Num(P->DAY_))))}), Send(Get(E5471->V[1], A.people_), A.map_, {Fn(F_fn_2763, E5471)}), Send(Get(s_, A.seen_), A.map_, {Fn(F_fn_2765, E5471)})});
}

/* rate, line 5483 */
static FVal F_rate_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return ((Truthy(Get(P0->V[1], A.change_)) && (Gt(t_, 5.))) ? P0->V[3] : P0->V[2]);
}

/* line 5483 */
static FVal F_fn_2766(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return FVal((Lt(c_, Get(P0->V[1], A.len_))));
}

/* line 5483 */
static FVal F_fn_2767(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(a_) - Num(b_)));
}

/* line 5484 */
static FVal F_fn_2768(const FCall& C)
{
	const FVal& c_ = C[0];
	return Get(c_, A.got_);
}

/* W_, line 5485 */
static FVal F_W__1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Cat({FVal(((Num(v_) / JsMax({1., Num(Get(P0->V[1], A.gross_))})) * 100.)), V(K[29])});
}

/* line 5485 */
static FVal F_fn_2769(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.away_), P1->V[0], FObjB().SetAt(P0->V[0], Do(F_clamp, {FVal(JsRound(Num(v_))), FVal(0.), P0->V[1]})).End()});
}

/* N, line 5485 */
static FVal F_N_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5487 = NewEnv(P0, 2);
	E5487->V[0] = C[0];
	const FVal& l_ = C[1];
	E5487->V[1] = C[2];
	if (IsUndef(E5487->V[1])) E5487->V[1] = FVal(999.);
	return Do(F_html, {Tpl(1236), l_, P->SayNum_, GetAt(P0->V[1], E5487->V[0]), l_, Fn(F_fn_2769, E5487)});
}

/* line 5486 */
static FVal F_fn_2771(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal(((Ge(P0->V[0], Get(q_, A.a_))) && (Lt(P0->V[0], Get(q_, A.b_)))));
}

/* line 5486 */
static FVal F_fn_2773(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((!Same(q_, (Add(P0->V[0], FVal(1.))))));
}

/* line 5486 */
static FVal F_fn_2772(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return ((Lt((Add(P0->V[0], FVal(1.))), Get(P1->V[1], A.len_))) ? Do(F_setUi, {V(A.away_), P1->V[0], Obj({{A.cuts_, (Truthy(Send(Get(P1->V[1], A.cuts_), A.includes_, {(Add(P0->V[0], FVal(1.)))})) ? Send(Get(P1->V[1], A.cuts_), A.filter_, {Fn(F_fn_2773, P0)}) : FArrB().Spread(Get(P1->V[1], A.cuts_)).Add((Add(P0->V[0], FVal(1.)))).End())}})}) : FVal(false));
}

/* line 5486 */
static FVal F_fn_2770(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E5489 = NewEnv(P0, 1);
	E5489->V[0] = C[0];
	FVal c_ = Send(P0->V[5], A.find_, {Fn(F_fn_2771, E5489)});
	FVal cut_ = Send(P0->V[4], A.includes_, {(Add(E5489->V[0], FVal(1.)))});
	return Do(F_html, {Tpl(1238), E5489->V[0], Do(F_cx, {V(A.tick_), ((Same((Add(E5489->V[0], FVal(1.))), Get(P0->V[1], A.len_))) ? V(A.z_) : FVal(false)), (Truthy(cut_) ? V(A.cut_) : cut_), (T2 = (T1 = Get(P0->V[1], A.change_), Truthy(T1) ? FVal((Ge(E5489->V[0], 5.))) : T1), Truthy(T2) ? V(A.fast_) : T2)}), ((Lt((Add(E5489->V[0], FVal(1.))), Get(P0->V[1], A.len_))) ? (Truthy(cut_) ? V(K[5890]) : V(K[5891])) : FVal()), Fn(F_fn_2772, E5489), (Add(E5489->V[0], FVal(1.)))});
}

/* line 5486 */
static FVal F_fn_2774(const FCall& C)
{
	const FVal& c_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1239), i_, Cat({V(K[5894]), FVal((Num(Get(c_, A.b_)) - Num(Get(c_, A.a_))))}), Get(c_, A.got_), Get(c_, A.carry_)});
}

/* line 5486 */
static FVal F_fn_2775(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.away_), P0->V[0], Obj({{A.change_, FVal(!Truthy(Get(P0->V[1], A.change_)))}})});
}

/* AwayTab, line 5482 */
FVal F_AwayTab(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E5479 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E5479->V[0] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	E5479->V[1] = Do(F_uiOf, {V(A.away_), E5479->V[0], Obj({{A.len_, FVal(8.)}, {A.cuts_, NewArr()}, {A.change_, FVal(false)}, {A.gross_, FVal(100.)}, {A.over_, FVal(30.)}, {A.due_, FVal(50.)}, {A.wage_, FVal(12.)}, {A.has_, FVal(5.)}, {A.owed_, FVal(3.)}})});
	FVal L_ = (T1 = Get(r_, A.line_), Truthy(T1) ? T1 : Obj({{A.every_, FVal(3.)}}));
	E5479->V[2] = Get(L_, A.every_);
	E5479->V[3] = FVal(JsMax({1., (Num(E5479->V[2]) - 1.)}));
	FVal rate_ = Fn(F_rate_2, E5479);
	E5479->V[4] = Send(Do(F_uniq, {FArrB().Spread(Send(Get(E5479->V[1], A.cuts_), A.filter_, {Fn(F_fn_2766, E5479)})).Spread(((Truthy(Get(E5479->V[1], A.change_)) && (Gt(Get(E5479->V[1], A.len_), 5.))) ? Arr({FVal(5.)}) : NewArr())).End()}), A.sort_, {Fn(F_fn_2767, E5479)});
	FVal parts_ = FArrB().Add(FVal(0.)).Spread(E5479->V[4]).Add(Get(E5479->V[1], A.len_)).End();
	double carry_ = 0.;
	E5479->V[5] = NewArr();
	{
		double i_ = 1.;
		for (; (i_ < LenN(parts_)); void((i_++)))
		{
			FVal e_ = Call(rate_, {GetAt(parts_, i_)});
			double t0_ = carry_;
			(carry_ = (((i_ > 1.) && (T2 = Call(rate_, {GetAt(parts_, i_)}), !Same(T2, Call(rate_, {GetAt(parts_, (i_ - 1.))})))) ? 0. : carry_));
			double n_ = (Num((Add(FVal(carry_), GetAt(parts_, i_)))) - Num(GetAt(parts_, (i_ - 1.))));
			double got_ = FMath::FloorToDouble((n_ / Num(e_)));
			(carry_ = (Mod(n_, Num(e_))));
			Send(E5479->V[5], A.push_, {Obj({{A.a_, GetAt(parts_, (i_ - 1.))}, {A.b_, GetAt(parts_, i_)}, {A.got_, FVal(got_)}, {A.carry_, FVal(carry_)}, {A.e_, e_}, {A.t0_, FVal(t0_)}})});
		}
	}
	FVal made_ = Do(F_sum, {Send(E5479->V[5], A.map_, {Fn(F_fn_2768, E5479)})});
	double o1_ = JsMin({Num(Get(E5479->V[1], A.gross_)), Num(Get(E5479->V[1], A.over_))});
	double o2_ = JsMin({(Num(Get(E5479->V[1], A.gross_)) - o1_), Num(Get(E5479->V[1], A.due_))});
	double kept_ = ((Num(Get(E5479->V[1], A.gross_)) - o1_) - o2_);
	double paid_ = JsMin({Num(Get(E5479->V[1], A.has_)), Num((Add(Get(E5479->V[1], A.wage_), Get(E5479->V[1], A.owed_))))});
	double left_ = (Num((Add(Get(E5479->V[1], A.wage_), Get(E5479->V[1], A.owed_)))) - paid_);
	FVal W__ = Fn(F_W__1, E5479);
	FVal N_ = Fn(F_N_1, E5479);
	return Do(F_html, {Tpl(1237), Call(N_, {V(A.len_), V(K[5889]), FVal(24.)}), Send(Do(F_range, {Get(E5479->V[1], A.len_)}), A.map_, {Fn(F_fn_2770, E5479)}), Send(E5479->V[5], A.map_, {Fn(F_fn_2774, E5479)}), P->RecArt_, Do(F_rec, {V(A.item_), Get(L_, A.makes_)}), FVal(24.), made_, E5479->V[2], (Truthy(Get(E5479->V[1], A.change_)) ? Cat({V(K[5895]), E5479->V[3]}) : V(K[5])), FVal(carry_), Do(F_cx, {V(A.chip_), (T3 = Get(E5479->V[1], A.change_), Truthy(T3) ? V(A.on_) : T3)}), Fn(F_fn_2775, E5479), Call(N_, {V(A.gross_), V(A.Sales_)}), Cat({V(K[2213]), Call(W__, {FVal(o1_)}), V(K[5896])}), Cat({V(K[2213]), Call(W__, {FVal(o2_)}), V(K[5897])}), Cat({V(K[2213]), Call(W__, {FVal(kept_)}), V(K[5898])}), Call(N_, {V(A.over_), V(A.Overdue_)}), Call(N_, {V(A.due_), V(A.Due_)}), FVal(kept_), Call(N_, {V(A.wage_), V(K[5899])}), Cat({V(K[2213]), FVal(((paid_ / JsMax({1., Num((Add(Get(E5479->V[1], A.wage_), Get(E5479->V[1], A.owed_))))})) * 100.)), V(K[5900])}), Cat({V(K[2213]), FVal(((left_ / JsMax({1., Num((Add(Get(E5479->V[1], A.wage_), Get(E5479->V[1], A.owed_))))})) * 100.)), V(K[5901])}), Call(N_, {V(A.has_), V(K[5902])}), Call(N_, {V(A.owed_), V(K[5903])}), FVal(left_)});
}

/* journal, line 5492 */
FVal F_journal(const FCall& C)
{
	const FVal& step_ = C[0];
	const FVal& path_ = C[1];
	const FVal& full_ = C[2];
	FVal s_ = Obj({{A.stored_, FVal(10.)}, {A.wait_, NewArr()}, {A.out_, FVal(0.)}, {A.moved_, FVal(0.)}, {A.box_, FVal(0.)}, {A.held_, FVal(0.)}, {A.seq_, FVal(0.)}, {A.say_, V(K[5904])}});
	if ((Ge(step_, 1.)))
	{
		Put(s_, A.wait_, Arr({Obj({{A.n_, FVal(3.)}, {A.k_, FVal(1.)}})}));
		Put(s_, A.say_, V(K[5905]));
	}
	if ((Ge(step_, 2.)))
	{
		Put(s_, A.held_, FVal(1.));
		Put(s_, A.say_, V(K[5906]));
	}
	if ((Ge(step_, 3.)))
	{
		Put(s_, A.wait_, FArrB().Spread(Get(s_, A.wait_)).Add(Obj({{A.n_, FVal(2.)}, {A.k_, FVal(2.)}})).End());
		Put(s_, A.say_, V(K[5907]));
	}
	if ((Ge(step_, 4.)))
	{
		if (Is(path_, A.back_))
		{
			Put(s_, A.held_, FVal(0.));
			Put(s_, A.say_, V(K[5908]));
		}
		else
		{
			Put(s_, A.stored_, FVal(9.));
			Put(s_, A.wait_, Arr({Obj({{A.n_, FVal(2.)}, {A.k_, FVal(2.)}})}));
			Put(s_, A.out_, FVal(4.));
			Put(s_, A.held_, FVal(0.));
			Put(s_, A.seq_, FVal(1.));
			Put(s_, A.say_, (Is(path_, A.lost_) ? V(K[5909]) : V(K[5910])));
		}
	}
	if ((Ge(step_, 5.)))
	{
		Put(s_, A.stored_, FVal(11.));
		Put(s_, A.wait_, NewArr());
		Put(s_, A.out_, FVal(4.));
		Put(s_, A.seq_, FVal(2.));
		Put(s_, A.say_, (Is(path_, A.back_) ? V(K[5911]) : (Is(path_, A.lost_) ? V(K[5912]) : V(K[5913]))));
	}
	if ((Ge(step_, 6.)))
	{
		Put(s_, A.stored_, FVal(0.));
		if (Truthy(full_))
		{
			Put(s_, A.box_, FVal(11.));
			Put(s_, A.say_, V(K[5914]));
		}
		else
		{
			Put(s_, A.moved_, FVal(11.));
			Put(s_, A.say_, V(K[5915]));
		}
	}
	return s_;
}

/* line 5503 */
static FVal F_fn_2776(const FCall& C)
{
	const FVal& w_ = C[0];
	return Get(w_, A.n_);
}

/* line 5503 */
static FVal F_fn_2777(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& i_ = C[0];
	return Do(F_html, {Tpl(1241), P->RecArt_, i_, P0->V[2], FVal(23.)});
}

/* Heap, line 5503 */
static FVal F_Heap_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = C[0];
	FVal n_ = Get(Q1, A.n_);
	FVal t_ = Get(Q1, A.t_);
	FVal cls_ = Get(Q1, A.cls_);
	FVal sub_ = Get(Q1, A.sub_);
	return Do(F_html, {Tpl(1240), Do(F_cx, {V(A.heap_), cls_, (!Truthy(n_) ? V(A.none_) : FVal(false))}), Send(Do(F_range, {FVal(JsMin({Num(n_), 15.}))}), A.map_, {Fn(F_fn_2777, P0)}), n_, t_, (Truthy(sub_) ? Do(F_html, {Tpl(1242), sub_}) : sub_)});
}

/* line 5504 */
static FVal F_fn_2779(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.journal_), P1->V[0], Obj({{A.step_, P0->V[0]}})});
}

/* line 5504 */
static FVal F_fn_2778(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5510 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	E5510->V[0] = C[1];
	return Do(F_html, {Tpl(1244), k_, Do(F_cx, {((Same(E5510->V[0], Get(P0->V[1], A.step_))) ? V(A.on_) : FVal(false)), ((Lt(E5510->V[0], Get(P0->V[1], A.step_))) ? V(A.past_) : FVal(false))}), (Add(V(K[5928]), k_)), Fn(F_fn_2779, E5510), (Add(E5510->V[0], FVal(1.))), t_});
}

/* line 5504 */
static FVal F_fn_2780(const FCall& C)
{
	const FVal& w_ = C[0];
	return Get(w_, A.n_);
}

/* line 5504 */
static FVal F_fn_2781(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.journal_), P0->V[0], Obj({{A.path_, v_}})});
}

/* line 5504 */
static FVal F_fn_2782(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.journal_), P0->V[0], Obj({{A.full_, FVal(!Truthy(Get(P0->V[1], A.full_)))}})});
}

/* act, line 5504 */
static FVal F_act_182(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.journal_), P0->V[0], Obj({{A.step_, FVal((Num(Get(P0->V[1], A.step_)) - 1.))}})});
}

/* act, line 5504 */
static FVal F_act_183(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.journal_), P0->V[0], Obj({{A.step_, (Add(Get(P0->V[1], A.step_), FVal(1.)))}})});
}

/* JournalTab, line 5502 */
FVal F_JournalTab(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E5506 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E5506->V[0] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	E5506->V[1] = Do(F_uiOf, {V(A.journal_), E5506->V[0], Obj({{A.step_, FVal(3.)}, {A.path_, V(A.lost_)}, {A.full_, FVal(false)}})});
	FVal s_ = Do(F_journal, {Get(E5506->V[1], A.step_), Get(E5506->V[1], A.path_), Get(E5506->V[1], A.full_)});
	FVal all__ = (Add((Add((Add((T1 = Get(s_, A.stored_), Add(T1, Do(F_sum, {Send(Get(s_, A.wait_), A.map_, {Fn(F_fn_2776, E5506)})}))), Get(s_, A.out_))), Get(s_, A.moved_))), Get(s_, A.box_)));
	E5506->V[2] = Do(F_rec, {V(A.item_), (T2 = Get(r_, A.line_), IsNil(T2) ? FVal() : Get(T2, A.makes_))});
	FVal Heap_ = Fn(F_Heap_1, E5506);
	return Do(F_html, {Tpl(1243), Send(P->JR_, A.map_, {Fn(F_fn_2778, E5506)}), Heap_, Get(s_, A.stored_), (T3 = Get(s_, A.held_), Truthy(T3) ? V(A.held_) : T3), (Truthy(Get(s_, A.held_)) ? V(K[5929]) : V(K[5])), Heap_, Do(F_sum, {Send(Get(s_, A.wait_), A.map_, {Fn(F_fn_2780, E5506)})}), Heap_, Get(s_, A.out_), Heap_, (T4 = Get(s_, A.box_), Truthy(T4) ? T4 : Get(s_, A.moved_)), (Truthy(Get(s_, A.box_)) ? V(K[5930]) : V(K[5931])), (Truthy(Get(s_, A.box_)) ? V(A.pend_) : V(A.gone2_)), all__, P->Seg_, Get(E5506->V[1], A.path_), Fn(F_fn_2781, E5506), Arr({Arr({V(A.ok_), V(K[5932])}), Arr({V(A.lost_), V(K[5933])}), Arr({V(A.back_), V(K[5934])})}), Do(F_cx, {V(A.chip_), (T5 = Get(E5506->V[1], A.full_), Truthy(T5) ? V(A.on_) : T5)}), Fn(F_fn_2782, E5506), Get(s_, A.say_), Do(F_btn, {Obj({{A.icon_, V(A.back_)}, {A.kind_, V(A.sm_)}, {A.tip_, V(A.Back_)}, {A.disabled_, FVal(!Truthy(Get(E5506->V[1], A.step_)))}, {A.act_, Fn(F_act_182, E5506)}})}), Do(F_btn, {Obj({{A.icon_, V(A.arrow_)}, {A.label_, V(A.Next_)}, {A.kind_, V(A.sm_)}, {A.id_, V(K[5935])}, {A.disabled_, FVal((Ge(Get(E5506->V[1], A.step_), (LenN(P->JR_) - 1.))))}, {A.act_, Fn(F_act_183, E5506)}})})});
}

/* line 5507 */
static FVal F_fn_2783(const FCall& C)
{
	const FVal& v_ = C[0];
	return (IsNaN(Do(F_timeOf, {v_})) ? V(K[5940]) : Null);
}

/* line 5507 */
static FVal F_fn_2784(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Call(P0->V[0], {Do(F_timeOf, {v_})});
}

/* TimeNum, line 5507 */
FVal F_TimeNum(const FCall& C)
{
	FEnvPtr E5518 = NewEnv(nullptr, 1);
	const FVal Q1 = C[0];
	FVal value_ = Get(Q1, A.value_);
	E5518->V[0] = Get(Q1, A.set_);
	FVal label_ = Get(Q1, A.label_);
	return Do(F_html, {Tpl(1245), P->Text_, ((Is(Do(F_clock, {FVal((Mod(Num(value_), Num(P->DAY_))))}), K[5938]) && Truthy(value_)) ? V(K[5939]) : Do(F_clock, {value_})), label_, Fn(F_fn_2783, E5518), Fn(F_fn_2784, E5518)});
}

/* up, line 5509 */
static FVal F_up_25(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {P0->V[0], P0->V[1], l_, f_, (Truthy(m_) ? (Add(P0->V[1], m_)) : m_)});
}

/* act, line 5509 */
static FVal F_act_184(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.site_), P0->V[1], Obj({{A.pick_, Null}})});
}

/* line 5509 */
static FVal F_fn_2785(const FCall& C)
{
	const FVal& p_ = C[0];
	return Arr({Get(p_, A.id_), Get(p_, A.title_)});
}

/* line 5510 */
static FVal F_fn_2786(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), P0->V[3])));
}

/* line 5510 */
static FVal F_fn_2789(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.people_), P1->V[7]), A.face_, P0->V[0]);
	return FVal();
}

/* line 5510 */
static FVal F_fn_2788(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {V(K[5951]), Fn(F_fn_2789, P0)});
}

/* line 5510 */
static FVal F_fn_2787(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5526 = NewEnv(P0, 1);
	E5526->V[0] = C[0];
	return Do(F_html, {Tpl(1248), E5526->V[0], Do(F_cx, {V(A.facepick_), ((Same(Get(P0->V[8], A.face_), E5526->V[0])) ? V(A.on_) : FVal(false))}), Do(F_title, {E5526->V[0]}), Fn(F_fn_2788, E5526), P->Face_, E5526->V[0], FVal(24.)});
}

/* line 5511 */
static FVal F_fn_2791(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), Get(P0->V[0], A.place_))));
}

/* line 5511 */
static FVal F_fn_2793(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& q_ = C[0];
	Put(GetAt(Get(GetAt(Get(q_, A.people_), P2->V[7]), A.duties_), P1->V[1]), A.place_, P0->V[0]);
	return FVal();
}

/* line 5511 */
static FVal F_fn_2792(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5531 = NewEnv(P0, 1);
	E5531->V[0] = C[0];
	return Call(P1->V[5], {V(K[5955]), Fn(F_fn_2793, E5531)});
}

/* line 5511 */
static FVal F_fn_2795(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& q_ = C[0];
	FVal z_ = GetAt(Get(GetAt(Get(q_, A.people_), P2->V[7]), A.duties_), P1->V[1]);
	Put(z_, A.from_, FVal(JsMin({Num(P0->V[0]), (Num(Get(z_, A.to_)) - 5.)})));
	return FVal();
}

/* line 5511 */
static FVal F_fn_2794(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5533 = NewEnv(P0, 1);
	E5533->V[0] = C[0];
	return Call(P1->V[5], {V(K[5830]), Fn(F_fn_2795, E5533), Cat({V(A.df_), P1->V[7], V(K[31]), P0->V[1]})});
}

/* line 5511 */
static FVal F_fn_2797(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& q_ = C[0];
	FVal z_ = GetAt(Get(GetAt(Get(q_, A.people_), P2->V[7]), A.duties_), P1->V[1]);
	Put(z_, A.to_, FVal(JsMax({Num(P0->V[0]), Num((Add(Get(z_, A.from_), FVal(5.))))})));
	return FVal();
}

/* line 5511 */
static FVal F_fn_2796(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5535 = NewEnv(P0, 1);
	E5535->V[0] = C[0];
	return Call(P1->V[5], {V(K[5830]), Fn(F_fn_2797, E5535), Cat({V(A.dt_), P1->V[7], V(K[31]), P0->V[1]})});
}

/* line 5511 */
static FVal F_fn_2798(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	Send(Get(GetAt(Get(q_, A.people_), P1->V[7]), A.duties_), A.splice_, {P0->V[1], FVal(1.)});
	return FVal();
}

/* act, line 5511 */
static FVal F_act_185(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {V(K[5956]), Fn(F_fn_2798, P0)});
}

/* line 5511 */
static FVal F_fn_2790(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5529 = NewEnv(P0, 2);
	E5529->V[0] = C[0];
	E5529->V[1] = C[1];
	return Do(F_html, {Tpl(1249), E5529->V[1], Do(F_cx, {V(A.dutyrow_), ((Same(ToText(E5529->V[1]), P0->V[4])) ? V(A.on_) : FVal(false))}), Cat({V(K[2613]), GetAt(P->TINT_, Send(Get(P0->V[2], A.places_), A.findIndex_, {Fn(F_fn_2791, E5529)}))}), P->Pick_, Get(E5529->V[0], A.place_), P0->V[6], Fn(F_fn_2792, E5529), P->TimeNum_, Get(E5529->V[0], A.from_), Fn(F_fn_2794, E5529), P->TimeNum_, Get(E5529->V[0], A.to_), Fn(F_fn_2796, E5529), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2420])}, {A.tip_, V(A.Remove_)}, {A.act_, Fn(F_act_185, E5529)}})})});
}

/* line 5511 */
static FVal F_fn_2801(const FCall& C)
{
	const FVal& p_ = C[0];
	const FVal& z_ = C[1];
	return FVal((Num(Get(p_, A.from_)) - Num(Get(z_, A.from_))));
}

/* line 5511 */
static FVal F_fn_2802(const FCall& C)
{
	const FVal& p_ = C[0];
	const FVal& z_ = C[1];
	return FVal((Num(Get(p_, A.from_)) - Num(Get(z_, A.from_))));
}

/* line 5511 */
static FVal F_fn_2800(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& q_ = C[0];
	FVal l_ = Send(FArrB().Spread(Get(GetAt(Get(q_, A.people_), P0->V[7]), A.duties_)).End(), A.sort_, {Fn(F_fn_2801, P0)});
	FVal at_ = FVal(720.);
	{
		double i_ = 0.;
		for (; (i_ < LenN(l_)); void((i_++)))
		{
			FVal e_ = Get(GetAt(l_, i_), A.to_);
			FVal s_ = (T2 = (T1 = GetAt(l_, FVal((i_ + 1.))), IsNil(T1) ? FVal() : Get(T1, A.from_)), IsNil(T2) ? P->DAY_ : T2);
			if (((Num(s_) - Num(e_)) >= 60.))
			{
				(at_ = e_);
				break;
			}
		}
	}
	Send(Get(GetAt(Get(q_, A.people_), P0->V[7]), A.duties_), A.push_, {Obj({{A.place_, Get(GetAt(Get(q_, A.places_), 0.), A.id_)}, {A.from_, at_}, {A.to_, (Add(at_, FVal(60.)))}})});
	Send(Get(GetAt(Get(q_, A.people_), P0->V[7]), A.duties_), A.sort_, {Fn(F_fn_2802, P0)});
	return FVal();
}

/* line 5511 */
static FVal F_fn_2799(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[5], {V(K[5957]), Fn(F_fn_2800, P0)});
}

/* line 5512 */
static FVal F_fn_2804(const FCall& C)
{
	const FVal& q_ = C[0];
	return Get(q_, A.weight_);
}

/* line 5512 */
static FVal F_fn_2805(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), Get(P0->V[0], A.place_))));
}

/* line 5512 */
static FVal F_fn_2807(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& q_ = C[0];
	Put(GetAt(Get(GetAt(Get(q_, A.people_), P2->V[7]), A.free_), P1->V[1]), A.place_, P0->V[0]);
	return FVal();
}

/* line 5512 */
static FVal F_fn_2806(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5549 = NewEnv(P0, 1);
	E5549->V[0] = C[0];
	return Call(P1->V[5], {V(K[5961]), Fn(F_fn_2807, E5549)});
}

/* line 5512 */
static FVal F_fn_2809(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& q_ = C[0];
	Put(GetAt(Get(GetAt(Get(q_, A.people_), P2->V[7]), A.free_), P1->V[1]), A.weight_, P0->V[0]);
	return FVal();
}

/* line 5512 */
static FVal F_fn_2808(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5551 = NewEnv(P0, 1);
	E5551->V[0] = C[0];
	return Call(P1->V[5], {V(K[5961]), Fn(F_fn_2809, E5551), Cat({V(A.fw_), P1->V[7], V(K[31]), P0->V[1]})});
}

/* line 5512 */
static FVal F_fn_2811(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& q_ = C[0];
	Put(GetAt(Get(GetAt(Get(q_, A.people_), P2->V[7]), A.free_), P1->V[1]), A.takes_, P0->V[0]);
	return FVal();
}

/* line 5512 */
static FVal F_fn_2810(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5553 = NewEnv(P0, 1);
	E5553->V[0] = C[0];
	return Call(P1->V[5], {V(K[5961]), Fn(F_fn_2811, E5553), Cat({V(A.ft_), P1->V[7], V(K[31]), P0->V[1]})});
}

/* line 5512 */
static FVal F_fn_2812(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	Send(Get(GetAt(Get(q_, A.people_), P1->V[7]), A.free_), A.splice_, {P0->V[1], FVal(1.)});
	return FVal();
}

/* act, line 5512 */
static FVal F_act_186(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {V(K[5962]), Fn(F_fn_2812, P0)});
}

/* line 5512 */
static FVal F_fn_2803(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5546 = NewEnv(P0, 2);
	E5546->V[0] = C[0];
	E5546->V[1] = C[1];
	FVal tot_ = Do(F_sum, {Send(Get(P0->V[8], A.free_), A.map_, {Fn(F_fn_2804, E5546)})});
	return Do(F_html, {Tpl(1250), E5546->V[1], Cat({V(K[2613]), GetAt(P->TINT_, Send(Get(P0->V[2], A.places_), A.findIndex_, {Fn(F_fn_2805, E5546)}))}), P->Pick_, Get(E5546->V[0], A.place_), P0->V[6], Fn(F_fn_2806, E5546), P->Num_, Get(E5546->V[0], A.weight_), FVal(0.), Fn(F_fn_2808, E5546), P->Num_, Get(E5546->V[0], A.takes_), FVal(5.), FVal(5.), Fn(F_fn_2810, E5546), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2420])}, {A.tip_, V(A.Remove_)}, {A.act_, Fn(F_act_186, E5546)}})})});
}

/* line 5512 */
static FVal F_fn_2814(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	Send(Get(GetAt(Get(q_, A.people_), P0->V[7]), A.free_), A.push_, {Obj({{A.place_, Get(GetAt(Get(q_, A.places_), 0.), A.id_)}, {A.weight_, FVal(1.)}, {A.takes_, FVal(60.)}})});
	return FVal();
}

/* line 5512 */
static FVal F_fn_2813(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[5], {V(K[5963]), Fn(F_fn_2814, P0)});
}

/* line 5512 */
static FVal F_fn_2816(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.people_), A.splice_, {P0->V[7], FVal(1.)});
	return FVal();
}

/* line 5512 */
static FVal F_fn_2815(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[5], {V(K[5964]), Fn(F_fn_2816, P0)});
	Do(F_setUi, {V(A.site_), P0->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 5513 */
static FVal F_fn_2817(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), P0->V[3])));
}

/* line 5513 */
static FVal F_fn_2819(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.places_), P1->V[9]), A.art_, P0->V[0]);
	return FVal();
}

/* line 5513 */
static FVal F_fn_2818(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5562 = NewEnv(P0, 1);
	E5562->V[0] = C[0];
	return Call(P0->V[5], {V(K[5971]), Fn(F_fn_2819, E5562)});
}

/* line 5513 */
static FVal F_fn_2821(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.places_), P1->V[9]), A.opens_, P0->V[0]);
	return FVal();
}

/* line 5513 */
static FVal F_fn_2820(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5564 = NewEnv(P0, 1);
	E5564->V[0] = C[0];
	return Call(P0->V[5], {V(K[5972]), Fn(F_fn_2821, E5564), (Add(V(A.op_), P0->V[9]))});
}

/* line 5513 */
static FVal F_fn_2823(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.places_), P1->V[9]), A.closes_, P0->V[0]);
	return FVal();
}

/* line 5513 */
static FVal F_fn_2822(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5566 = NewEnv(P0, 1);
	E5566->V[0] = C[0];
	return Call(P0->V[5], {V(K[5973]), Fn(F_fn_2823, E5566), (Add(V(A.cl_), P0->V[9]))});
}

/* line 5513 */
static FVal F_fn_2826(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((!Same(Get(z_, A.place_), Get(P0->V[10], A.id_))));
}

/* line 5513 */
static FVal F_fn_2827(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((!Same(Get(z_, A.place_), Get(P0->V[10], A.id_))));
}

/* line 5513 */
static FVal F_fn_2825(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.places_), A.splice_, {P0->V[9], FVal(1.)});
	for (FIter Q1(Get(d_, A.people_)); Q1.Next();)
	{
		FVal q_ = Q1.Value;
		Put(q_, A.duties_, Send(Get(q_, A.duties_), A.filter_, {Fn(F_fn_2826, P0)}));
		Put(q_, A.free_, Send(Get(q_, A.free_), A.filter_, {Fn(F_fn_2827, P0)}));
	}
	return FVal();
}

/* line 5513 */
static FVal F_fn_2824(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[5], {V(K[5284]), Fn(F_fn_2825, P0)});
	Do(F_setUi, {V(A.site_), P0->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 5514 */
static FVal F_fn_2828(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((Same(Get(z_, A.id_), (Add(V(A.person__), P0->V[0])))));
}

/* line 5514 */
static FVal F_fn_2829(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	double D1 = 0;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.people_), Send(T1, A.push_, {Obj({{A.id_, (Add(V(A.person__), P0->V[0]))}, {A.title_, V(K[5975])}, {A.face_, (T2 = Keys(P->FACES_), GetAt(T2, (D1 = Num(P0->V[0]), Mod(D1, LenN(Keys(P->FACES_))))))}, {A.job_, V(A.Helper_)}, {A.wage_, FVal(5.)}, {A.duties_, Arr({Obj({{A.place_, Get(GetAt(Get(d_, A.places_), 0.), A.id_)}, {A.from_, FVal(0.)}, {A.to_, FVal(420.)}}), Obj({{A.place_, Get(GetAt(Get(d_, A.places_), 0.), A.id_)}, {A.from_, FVal(1320.)}, {A.to_, FVal(1440.)}})})}, {A.free_, Arr({Obj({{A.place_, Get(GetAt(Get(d_, A.places_), (LenN(Get(d_, A.places_)) - 1.)), A.id_)}, {A.weight_, FVal(1.)}, {A.takes_, FVal(60.)}})})}})}));
	return FVal();
}

/* addP, line 5514 */
static FVal F_addP_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5574 = NewEnv(P0, 1);
	E5574->V[0] = FVal(1.);
	while (Truthy(Send(Get(P0->V[2], A.people_), A.some_, {Fn(F_fn_2828, E5574)})))
	{
		Step(E5574->V[0], 1, false);
	}
	Call(P0->V[5], {V(K[5974]), Fn(F_fn_2829, E5574)});
	Do(F_setUi, {V(A.site_), P0->V[1], Obj({{A.pick_, (Add(V(K[5976]), E5574->V[0]))}})});
	return FVal();
}

/* line 5514 */
static FVal F_fn_2830(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((Same(Get(z_, A.id_), (Add(V(A.place__), P0->V[0])))));
}

/* line 5514 */
static FVal F_fn_2831(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.places_), A.push_, {Obj({{A.id_, (Add(V(A.place__), P0->V[0]))}, {A.title_, V(K[5323])}, {A.art_, V(A.box_)}, {A.room_, FVal(2.)}, {A.x_, FVal(52.)}, {A.y_, FVal(36.)}})});
	return FVal();
}

/* addS, line 5514 */
static FVal F_addS_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5577 = NewEnv(P0, 1);
	E5577->V[0] = FVal(1.);
	while (Truthy(Send(Get(P0->V[2], A.places_), A.some_, {Fn(F_fn_2830, E5577)})))
	{
		Step(E5577->V[0], 1, false);
	}
	Call(P0->V[5], {V(K[5322]), Fn(F_fn_2831, E5577)});
	Do(F_setUi, {V(A.site_), P0->V[1], Obj({{A.pick_, (Add(V(K[5977]), E5577->V[0]))}})});
	return FVal();
}

/* line 5515 */
static FVal F_fn_2833(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.site_), P1->V[1], Obj({{A.pick_, (Add(V(K[4768]), Get(P0->V[0], A.id_)))}})});
}

/* line 5515 */
static FVal F_fn_2832(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5580 = NewEnv(P0, 1);
	E5580->V[0] = C[0];
	return Do(F_html, {Tpl(1255), Get(E5580->V[0], A.id_), Fn(F_fn_2833, E5580), P->Face_, Get(E5580->V[0], A.face_), FVal(22.), Get(E5580->V[0], A.title_), Get(E5580->V[0], A.job_)});
}

/* line 5515 */
static FVal F_fn_2835(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.site_), P1->V[1], Obj({{A.pick_, (Add(V(K[5364]), Get(P0->V[0], A.id_)))}})});
}

/* line 5515 */
static FVal F_fn_2834(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5582 = NewEnv(P0, 1);
	E5582->V[0] = C[0];
	return Do(F_html, {Tpl(1256), Get(E5582->V[0], A.id_), Fn(F_fn_2835, E5582), P->Art_, Get(E5582->V[0], A.art_), FVal(20.), Get(E5582->V[0], A.title_), Get(E5582->V[0], A.room_)});
}

/* SiInspect, line 5508 */
FVal F_SiInspect(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E5521 = NewEnv(nullptr, 11);
	const FVal Q1 = C[0];
	E5521->V[0] = Get(Q1, A.kind_);
	E5521->V[1] = Get(Q1, A.id_);
	E5521->V[2] = Get(Q1, A.r_);
	FVal u_ = Do(F_siUi, {E5521->V[1]});
	const FVal Q2 = Send((T1 = Get(u_, A.pick_), Truthy(T1) ? T1 : V(K[5])), A.split_, {V(K[31])});
	const FVal Q3 = AsList(Q2);
	FVal k_ = ItemAt(Q3, 0);
	E5521->V[3] = ItemAt(Q3, 1);
	E5521->V[4] = ItemAt(Q3, 2);
	E5521->V[5] = Fn(F_up_25, E5521);
	FVal back_ = Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[5941])}, {A.act_, Fn(F_act_184, E5521)}})});
	E5521->V[6] = Send(Get(E5521->V[2], A.places_), A.map_, {Fn(F_fn_2785, E5521)});
	E5521->V[7] = Send(Get(E5521->V[2], A.people_), A.findIndex_, {Fn(F_fn_2786, E5521)});
	E5521->V[8] = (Is(k_, A.a_) ? GetAt(Get(E5521->V[2], A.people_), E5521->V[7]) : FVal(false));
	if (Truthy(E5521->V[8]))
	{
		return Do(F_html, {Tpl(1246), P->InspHead_, Do(F_html, {Tpl(1247), P->Face_, Get(E5521->V[8], A.face_), FVal(26.)}), Get(E5521->V[8], A.title_), Get(E5521->V[8], A.job_), back_, P->Section_, P->TextF_, E5521->V[0], E5521->V[1], Cat({V(K[1985]), E5521->V[7], V(K[2801])}), P->TextF_, E5521->V[0], E5521->V[1], Cat({V(K[1985]), E5521->V[7], V(K[5950])}), P->Field_, Send(Keys(P->FACES_), A.map_, {Fn(F_fn_2787, E5521)}), P->Field_, P->NumF_, E5521->V[0], E5521->V[1], Cat({V(K[1985]), E5521->V[7], V(K[5952])}), FVal(0.), P->Section_, P->Section_, FVal(LenN(Get(E5521->V[8], A.duties_))), Send(Get(E5521->V[8], A.duties_), A.map_, {Fn(F_fn_2790, E5521)}), Fn(F_fn_2799, E5521), Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, P->Section_, Send(Get(E5521->V[8], A.free_), A.map_, {Fn(F_fn_2803, E5521)}), Fn(F_fn_2813, E5521), Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, Fn(F_fn_2815, E5521), Do(F_icon, {V(A.trash_)})});
	}
	E5521->V[9] = Send(Get(E5521->V[2], A.places_), A.findIndex_, {Fn(F_fn_2817, E5521)});
	E5521->V[10] = (Is(k_, A.p_) ? GetAt(Get(E5521->V[2], A.places_), E5521->V[9]) : FVal(false));
	if (Truthy(E5521->V[10]))
	{
		return Do(F_html, {Tpl(1251), P->InspHead_, Do(F_html, {Tpl(1252), P->Art_, Get(E5521->V[10], A.art_), FVal(26.)}), Get(E5521->V[10], A.title_), back_, P->Section_, P->TextF_, E5521->V[0], E5521->V[1], Cat({V(K[1842]), E5521->V[9], V(K[2801])}), P->Field_, P->ArtPick_, Get(E5521->V[10], A.art_), Fn(F_fn_2818, E5521), P->Field_, P->NumF_, E5521->V[0], E5521->V[1], Cat({V(K[1842]), E5521->V[9], V(K[1993])}), FVal(1.), FVal(99.), P->Field_, P->TimeNum_, (T2 = Get(E5521->V[10], A.opens_), Truthy(T2) ? T2 : FVal(0.)), Fn(F_fn_2820, E5521), P->TimeNum_, (T3 = Get(E5521->V[10], A.closes_), IsNil(T3) ? P->DAY_ : T3), Fn(F_fn_2822, E5521), P->Field_, P->Section_, FVal((LenN(Get(E5521->V[2], A.places_)) < 2.)), Fn(F_fn_2824, E5521), Do(F_icon, {V(A.trash_)})});
	}
	FVal addP_ = Fn(F_addP_1, E5521);
	FVal addS_ = Fn(F_addS_1, E5521);
	return Do(F_html, {Tpl(1253), P->InspHead_, Do(F_html, {Tpl(1254), P->RecArt_, E5521->V[0], E5521->V[2], FVal(26.)}), Get(E5521->V[2], A.title_), Send(Get(P->KINDS_, A.site_), A.line_, {E5521->V[2]}), P->Section_, P->TextF_, E5521->V[0], E5521->V[1], FVal(2.), P->NumF_, E5521->V[0], E5521->V[1], FVal(0.), FVal(0.05), P->Section_, P->Section_, P->RefF_, E5521->V[0], E5521->V[1], P->PickF_, E5521->V[0], E5521->V[1], E5521->V[6], P->NumF_, E5521->V[0], E5521->V[1], FVal(1.), P->NumF_, E5521->V[0], E5521->V[1], FVal(1.), P->Section_, P->Section_, FVal(LenN(Get(E5521->V[2], A.people_))), Send(Get(E5521->V[2], A.people_), A.map_, {Fn(F_fn_2832, E5521)}), addP_, Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, P->Section_, FVal(LenN(Get(E5521->V[2], A.places_))), Send(Get(E5521->V[2], A.places_), A.map_, {Fn(F_fn_2834, E5521)}), addS_, Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, P->UsesSect_, E5521->V[0], E5521->V[1]});
}

/* siUi, line 5423 */
FVal F_siUi(const FCall& C)
{
	const FVal& id_ = C[0];
	return Do(F_uiOf, {V(A.site_), id_, Obj({{A.pick_, Null}, {A.at_, FVal(((11. * 60.) + 5.))}, {A.seed_, FVal(5.)}, {A.shut_, NewObj()}, {A.play_, FVal(false)}})});
}

/* openHours, line 5425 */
FVal F_openHours(const FCall& C)
{
	FVal T1, T2;
	const FVal& p_ = C[0];
	const FVal& t_ = C[1];
	FVal a_ = (T1 = Get(p_, A.opens_), Truthy(T1) ? T1 : FVal(0.));
	FVal b_ = (T2 = Get(p_, A.closes_), IsNil(T2) ? P->DAY_ : T2);
	double m_ = (Mod(Num((Add(FVal((Mod(Num(t_), Num(P->DAY_)))), P->DAY_))), Num(P->DAY_)));
	return FVal(((Le(a_, b_)) ? ((Ge(m_, a_)) && (Lt(m_, b_))) : ((Ge(m_, a_)) || (Lt(m_, b_)))));
}

/* timeOf, line 5506 */
FVal F_timeOf(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& t_ = C[0];
	FVal m_ = (T1 = Rx(77), Send(T1, A.exec_, {Send(t_, A.trim_, {})}));
	return (((Truthy(m_) && (Num(GetAt(m_, 1.)) <= 24.)) && (Num((T2 = GetAt(m_, 2.), Truthy(T2) ? T2 : FVal(0.))) < 60.)) ? Do(F_clamp, {FVal(((Num(GetAt(m_, 1.)) * 60.) + Num((T3 = GetAt(m_, 2.), Truthy(T3) ? T3 : FVal(0.))))), FVal(0.), P->DAY_}) : FVal(NotANumber));
}

/* dock, line 5517 */
static FVal F_dock_11(const FCall& C)
{
	return Arr({Arr({V(A.why_), V(K[6002]), V(A.help_), P->WhyTab_}), Arr({V(A.away_), V(K[6003]), V(A.moon_), P->AwayTab_}), Arr({V(A.stock_), V(K[6004]), V(A.box_), P->JournalTab_})});
}

/* keys, line 5517 */
static FVal F_keys_6(const FCall& C)
{
	const FVal& e_ = C[0];
	const FVal& c_ = C[1];
	if (Is(Get(e_, A.key_), K[6]))
	{
		Do(F_setUi, {V(A.site_), Get(c_, A.id_), Obj({{A.play_, FVal(!Truthy(Get(Do(F_siUi, {Get(c_, A.id_)}), A.play_)))}})});
		return FVal(true);
	}
	return FVal();
}

/* reveal, line 5517 */
static FVal F_reveal_8(const FCall& C)
{
	FVal T1;
	const FVal& p_ = C[0];
	FVal m_ = Send(Rx(78), A.exec_, {Get(p_, A.path_)});
	FVal r_ = Do(F_rec, {V(A.site_), Get(p_, A.id_)});
	if ((Truthy(m_) && Truthy(r_)))
	{
		Do(F_setUi, {V(A.site_), Get(p_, A.id_), Obj({{A.pick_, (Add((Is(GetAt(m_, 1.), A.people_) ? V(K[4768]) : V(K[5364])), (T1 = GetAt(GetAt(r_, GetAt(m_, 1.)), GetAt(m_, 2.)), IsNil(T1) ? FVal() : Get(T1, A.id_))))}})});
	}
	return FVal();
}

void Hoist_Simulation()
{
	P->simDay_ = Fn(F_simDay, nullptr);
	P->SiteMap_ = Fn(F_SiteMap, nullptr);
	P->SiStage_ = Fn(F_SiStage, nullptr);
	P->WhyTab_ = Fn(F_WhyTab, nullptr);
	P->AwayTab_ = Fn(F_AwayTab, nullptr);
	P->journal_ = Fn(F_journal, nullptr);
	P->JournalTab_ = Fn(F_JournalTab, nullptr);
	P->TimeNum_ = Fn(F_TimeNum, nullptr);
	P->SiInspect_ = Fn(F_SiInspect, nullptr);
}

#pragma optimize("", off)
void Main_Simulation()
{
	{
		P->PACE_ = FVal(5.);
		P->DAY_ = FVal(1440.);
		P->TINT_ = Arr({V(K[1871]), V(K[1781]), V(K[5992]), V(K[5993]), V(K[5994]), V(K[1901]), V(K[1786]), V(K[1788])});
		P->siUi_ = Fn(F_siUi, nullptr);
		P->openHours_ = Fn(F_openHours, nullptr);
		P->GROUND_ = Cat({V(K[5995])});
		P->JR_ = Arr({Arr({V(A.start_), V(K[5996])}), Arr({V(A.make_), V(K[5997])}), Arr({V(A.ask_), V(K[5998])}), Arr({V(A.more_), V(K[5999])}), Arr({V(A.answer_), V(K[6000])}), Arr({V(A.settle_), V(A.Checked_)}), Arr({V(A.pickup_), V(K[6001])})});
		P->timeOf_ = Fn(F_timeOf, nullptr);
		Do(F_studio, {V(A.simulation_), Obj({{A.Stage_, P->SiStage_}, {A.Inspect_, P->SiInspect_}, {A.dockH_, FVal(232.)}, {A.dock_, Fn(F_dock_11, nullptr)}, {A.keys_, Fn(F_keys_6, nullptr)}, {A.reveal_, Fn(F_reveal_8, nullptr)}})});
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
