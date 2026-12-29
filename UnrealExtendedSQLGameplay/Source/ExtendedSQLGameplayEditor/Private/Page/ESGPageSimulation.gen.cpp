// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 4208 */
static FVal F_fn_2709(const FCall& C)
{
	const FVal& p_ = C[0];
	return Arr({Get(p_, A.id_), Obj({{A.p_, p_}, {A.inside_, NewArr()}})});
}

/* openAt, line 4209 */
static FVal F_openAt_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& p_ = C[0];
	const FVal& t_ = C[1];
	return (T1 = Do(F_openHours, {p_, t_}), Truthy(T1) ? FVal(!(!IsUndef(GetAt(P0->V[2], Get(p_, A.id_))) && (Ge(t_, GetAt(P0->V[2], Get(p_, A.id_)))))) : T1);
}

/* why, line 4210 */
static FVal F_why_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& p_ = C[0];
	const FVal& t_ = C[1];
	return ((!IsUndef(GetAt(P0->V[2], Get(p_, A.id_))) && (Ge(t_, GetAt(P0->V[2], Get(p_, A.id_))))) ? V(K[5694]) : ((Lt((Mod(Num(t_), Num(P->DAY_))), (T1 = Get(p_, A.opens_), Truthy(T1) ? T1 : FVal(0.)))) ? Cat({V(K[5695]), Do(F_clock, {Get(p_, A.opens_)})}) : Cat({V(K[5696]), Do(F_clock, {Get(p_, A.closes_)})})));
}

/* line 4212 */
static FVal F_fn_2710(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& x_ = C[0];
	return (((!Same(x_, P0->V[1])) && (Same((T1 = Get(x_, A.goal_), IsNil(T1) ? FVal() : Get(T1, A.place_)), Get(P0->V[0], A.id_)))) ? Send(Arr({V(A.walk_), V(A.do_)}), A.includes_, {Get(x_, A.mode_)}) : FVal(false));
}

/* full, line 4212 */
static FVal F_full_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5375 = NewEnv(P0, 2);
	E5375->V[0] = C[0];
	E5375->V[1] = C[1];
	return FVal((Ge(LenN(Send(P0->V[8], A.filter_, {Fn(F_fn_2710, E5375)})), Get(E5375->V[0], A.room_))));
}

/* walk, line 4213 */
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

/* line 4214 */
static FVal F_fn_2712(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(Get(a_, A.from_)) - Num(Get(b_, A.from_))));
}

/* line 4214 */
static FVal F_fn_2711(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.p_, p_}, {A.i_, i_}, {A.rng_, Do(F_stream, {FVal((((Num(P0->V[1]) * 97.) + (Num(i_) * 13.)) + 1.))})}, {A.segs_, NewArr()}, {A.at_, (T2 = (T1 = GetAt(Get(p_, A.duties_), FVal(0.)), IsNil(T1) ? FVal() : Get(T1, A.place_)), Truthy(T2) ? T2 : (T3 = GetAt(Get(P0->V[0], A.places_), FVal(0.)), IsNil(T3) ? FVal() : Get(T3, A.id_)))}, {A.mode_, Null}, {A.duties_, Send(FArrB().Spread(Get(p_, A.duties_)).End(), A.sort_, {Fn(F_fn_2712, P0)})}});
}

/* put, line 4215 */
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

/* line 4216 */
static FVal F_fn_2713(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((!Same(x_, P0->V[0])));
}

/* leave, line 4216 */
static FVal F_leave_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5383 = NewEnv(P0, 1);
	E5383->V[0] = C[0];
	for (FIter Q1(Send(P0->V[3], A.values_, {})); Q1.Next();)
	{
		FVal q_ = Q1.Value;
		{
			Put(q_, A.inside_, Send(Get(q_, A.inside_), A.filter_, {Fn(F_fn_2713, E5383)}));
		}
	}
	return FVal();
}

/* line 4218 */
static FVal F_fn_2714(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	double D1 = 0;
	const FVal& d_ = C[0];
	return FVal(((Lt(P0->V[1], Get(d_, A.to_))) && (Ge(P0->V[1], (D1 = Num(Get(d_, A.from_)), D1 - Num(Call(P1->V[7], {Get(P0->V[0], A.at_), Get(d_, A.place_)})))))));
}

/* line 4218 */
static FVal F_fn_2715(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	return FVal((Gt(Get(d_, A.from_), P0->V[1])));
}

/* line 4221 */
static FVal F_fn_2716(const FCall& C)
{
	const FVal& f_ = C[0];
	return Get(f_, A.weight_);
}

/* choose, line 4217 */
static FVal F_choose_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	double D1 = 0, D2 = 0, D3 = 0;
	FEnvPtr E5386 = NewEnv(P0, 2);
	E5386->V[0] = C[0];
	E5386->V[1] = C[1];
	FVal seen_ = NewArr();
	FVal duty_ = Send(Get(E5386->V[0], A.duties_), A.find_, {Fn(F_fn_2714, E5386)});
	FVal next_ = Send(Get(E5386->V[0], A.duties_), A.find_, {Fn(F_fn_2715, E5386)});
	if (Truthy(duty_))
	{
		FVal p_ = (T1 = Send(P0->V[3], A.get_, {Get(duty_, A.place_)}), IsNil(T1) ? FVal() : Get(T1, A.p_));
		if (((Truthy(p_) && Truthy(Call(P0->V[4], {p_, FVal(JsMax({Num(E5386->V[1]), Num(Get(duty_, A.from_))}))}))) && !Truthy(Call(P0->V[6], {p_, E5386->V[0]}))))
		{
			Send(seen_, A.push_, {Obj({{A.place_, Get(duty_, A.place_)}, {A.say_, V(K[5697])}, {A.kind_, V(A.duty_)}, {A.win_, FVal(true)}})});
			for (FIter Q1(Get(Get(E5386->V[0], A.p_), A.free_)); Q1.Next();)
			{
				FVal f_ = Q1.Value;
				{
					Send(seen_, A.push_, {Obj({{A.place_, Get(f_, A.place_)}, {A.say_, V(K[5698])}, {A.kind_, V(A.free_)}})});
				}
			}
			return Obj({{A.place_, Get(duty_, A.place_)}, {A.to_, Get(duty_, A.to_)}, {A.kind_, V(A.duty_)}, {A.seen_, seen_}});
		}
		Send(seen_, A.push_, {Obj({{A.place_, Get(duty_, A.place_)}, {A.say_, (!Truthy(p_) ? V(A.gone_) : (Truthy(Call(P0->V[4], {p_, FVal(JsMax({Num(E5386->V[1]), Num(Get(duty_, A.from_))}))})) ? V(A.full_) : Call(P0->V[5], {p_, FVal(JsMax({Num(E5386->V[1]), Num(Get(duty_, A.from_))}))})))}, {A.kind_, V(A.duty_)}})});
	}
	FVal ok_ = NewArr();
	for (FIter Q2(Get(Get(E5386->V[0], A.p_), A.free_)); Q2.Next();)
	{
		FVal f_ = Q2.Value;
		FVal p_ = (T2 = Send(P0->V[3], A.get_, {Get(f_, A.place_)}), IsNil(T2) ? FVal() : Get(T2, A.p_));
		FVal w_ = Call(P0->V[7], {Get(E5386->V[0], A.at_), Get(f_, A.place_)});
		if (!Truthy(p_))
		{
			continue;
		}
		if (!Truthy(Call(P0->V[4], {p_, (Add(E5386->V[1], w_))})))
		{
			Send(seen_, A.push_, {Obj({{A.place_, Get(f_, A.place_)}, {A.say_, Call(P0->V[5], {p_, (Add(E5386->V[1], w_))})}, {A.kind_, V(A.free_)}})});
		}
		else
		{
			if (Truthy(Call(P0->V[6], {p_, E5386->V[0]})))
			{
				Send(seen_, A.push_, {Obj({{A.place_, Get(f_, A.place_)}, {A.say_, V(A.full_)}, {A.kind_, V(A.free_)}})});
			}
			else
			{
				if ((Truthy(next_) && (T3 = (Add((Add(E5386->V[1], w_)), FVal((Num(P->PACE_) * 3.)))), Gt(T3, (D1 = Num(Get(next_, A.from_)), D1 - Num(Call(P0->V[7], {Get(f_, A.place_), Get(next_, A.place_)})))))))
				{
					Send(seen_, A.push_, {Obj({{A.place_, Get(f_, A.place_)}, {A.say_, Cat({V(K[5699]), Do(F_clock, {Get(next_, A.from_)})})}, {A.kind_, V(A.free_)}})});
				}
				else
				{
					if (((Same(Get(f_, A.place_), Get(E5386->V[0], A.last_))) && (LenN(Get(Get(E5386->V[0], A.p_), A.free_)) > 1.)))
					{
						Send(seen_, A.push_, {Obj({{A.place_, Get(f_, A.place_)}, {A.say_, V(K[5700])}, {A.kind_, V(A.free_)}})});
					}
					else
					{
						Send(ok_, A.push_, {FObjB().Spread(f_).Set(A.w_, w_).End()});
					}
				}
			}
		}
	}
	FVal tot_ = Do(F_sum, {Send(ok_, A.map_, {Fn(F_fn_2716, E5386)})});
	if (!Truthy(tot_))
	{
		return Obj({{A.place_, Null}, {A.to_, (Truthy(next_) ? FVal((D2 = Num(Get(next_, A.from_)), D2 - Num(Call(P0->V[7], {Get(E5386->V[0], A.at_), Get(next_, A.place_)})))) : P->DAY_)}, {A.kind_, V(A.idle_)}, {A.seen_, seen_}});
	}
	double u_ = (Num(Send(E5386->V[0], A.rng_, {})) * Num(tot_));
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
			Send(seen_, A.push_, {Obj({{A.place_, Get(q_, A.place_)}, {A.say_, Cat({Do(F_pct, {FVal((Num(Get(q_, A.weight_)) / Num(tot_))), FVal(0.)}), V(K[5701])})}, {A.kind_, V(A.free_)}, {A.win_, FVal((Same(q_, f_)))}})});
		}
	}
	Put(E5386->V[0], A.last_, Get(f_, A.place_));
	return Obj({{A.place_, Get(f_, A.place_)}, {A.to_, FVal(JsMin({Num((Add((Add(E5386->V[1], Get(f_, A.w_))), Get(f_, A.takes_)))), Num((Truthy(next_) ? FVal((D3 = Num(Get(next_, A.from_)), D3 - Num(Call(P0->V[7], {Get(f_, A.place_), Get(next_, A.place_)})))) : P->DAY_))}))}, {A.kind_, V(A.free_)}, {A.seen_, seen_}});
}

/* begin, line 4226 */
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

/* arrive, line 4230 */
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

/* line 4234 */
static FVal F_fn_2717(const FCall& C)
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

/* line 4238 */
static FVal F_fn_2718(const FCall& C)
{
	const FVal& a_ = C[0];
	return Obj({{A.p_, Get(a_, A.p_)}, {A.i_, Get(a_, A.i_)}, {A.segs_, Get(a_, A.segs_)}});
}

/* line 4238 */
static FVal F_fn_2720(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal(((Ge(P0->V[0], Get(s_, A.a_))) && (Lt(P0->V[0], Get(s_, A.b_)))));
}

/* line 4238 */
static FVal F_fn_2719(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& a_ = C[0];
	return Obj({{A.p_, Get(a_, A.p_)}, {A.i_, Get(a_, A.i_)}, {A.seg_, (T1 = Send(Get(a_, A.segs_), A.find_, {Fn(F_fn_2720, P0)}), Truthy(T1) ? T1 : GetAt(Get(a_, A.segs_), (LenN(Get(a_, A.segs_)) - 1.)))}});
}

/* at, line 4238 */
static FVal F_at_7(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5416 = NewEnv(P0, 1);
	E5416->V[0] = C[0];
	return Send(P0->V[8], A.map_, {Fn(F_fn_2719, E5416)});
}

/* simDay, line 4207 */
FVal F_simDay(const FCall& C)
{
	FVal T1;
	FEnvPtr E5371 = NewEnv(nullptr, 14);
	E5371->V[0] = C[0];
	E5371->V[1] = C[1];
	E5371->V[2] = C[2];
	E5371->V[3] = NewMap(Send(Get(E5371->V[0], A.places_), A.map_, {Fn(F_fn_2709, E5371)}));
	FVal log_ = NewArr();
	E5371->V[4] = Fn(F_openAt_1, E5371);
	E5371->V[5] = Fn(F_why_1, E5371);
	E5371->V[6] = Fn(F_full_1, E5371);
	E5371->V[7] = Fn(F_walk_13, E5371);
	E5371->V[8] = Send(Get(E5371->V[0], A.people_), A.map_, {Fn(F_fn_2711, E5371)});
	E5371->V[9] = Fn(F_put_14, E5371);
	E5371->V[10] = Fn(F_leave_2, E5371);
	E5371->V[11] = Fn(F_choose_2, E5371);
	E5371->V[12] = Fn(F_begin_1, E5371);
	E5371->V[13] = Fn(F_arrive_1, E5371);
	{
		FEnvPtr E5403 = NewEnv(E5371, 1);
		E5403->V[0] = FVal(0.);
		for (; (Lt(E5403->V[0], P->DAY_)); E5403 = CopyEnv(E5403), void((E5403->V[0] = (Add(E5403->V[0], P->PACE_)))))
		{
			for (FIter Q1(Send(E5371->V[3], A.values_, {})); Q1.Next();)
			{
				FVal q_ = Q1.Value;
				{
					if (!Truthy(Call(E5371->V[4], {Get(q_, A.p_), E5403->V[0]})))
					{
						for (FIter Q2(FArrB().Spread(Get(q_, A.inside_)).End()); Q2.Next();)
						{
							FVal a_ = Q2.Value;
							Send(log_, A.push_, {Obj({{A.t_, E5403->V[0]}, {A.who_, Get(Get(a_, A.p_), A.id_)}, {A.place_, Get(Get(q_, A.p_), A.id_)}})});
							Call(E5371->V[12], {a_, E5403->V[0]});
						}
					}
				}
			}
			for (FIter Q3(E5371->V[8]); Q3.Next();)
			{
				FEnvPtr E5408 = NewEnv(E5403, 1);
				E5408->V[0] = Q3.Value;
				if (IsNull(Get(E5408->V[0], A.mode_)))
				{
					Call(E5371->V[12], {E5408->V[0], E5403->V[0]});
					continue;
				}
				if ((Truthy(Send(Arr({V(A.do_), V(A.idle_)}), A.includes_, {Get(E5408->V[0], A.mode_)})) && !Is((T1 = Get(E5408->V[0], A.goal_), IsNil(T1) ? FVal() : Get(T1, A.kind_)), A.duty_)))
				{
					FVal d_ = Send(Get(E5408->V[0], A.duties_), A.find_, {Fn(F_fn_2717, E5408)});
					if (Truthy(d_))
					{
						Call(E5371->V[12], {E5408->V[0], E5403->V[0]});
						continue;
					}
				}
				if ((Ge(E5403->V[0], Get(E5408->V[0], A.until_))))
				{
					(Is(Get(E5408->V[0], A.mode_), A.walk_) ? Call(E5371->V[13], {E5408->V[0], E5403->V[0]}) : Call(E5371->V[12], {E5408->V[0], E5403->V[0]}));
				}
			}
		}
	}
	for (FIter Q4(E5371->V[8]); Q4.Next();)
	{
		FVal a_ = Q4.Value;
		{
			Call(E5371->V[9], {a_, P->DAY_});
		}
	}
	return Obj({{A.who_, Send(E5371->V[8], A.map_, {Fn(F_fn_2718, E5371)})}, {A.at_, Fn(F_at_7, E5371)}, {A.log_, log_}, {A.walk_, E5371->V[7]}});
}

/* up, line 4242 */
static FVal F_up_23(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.site_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* line 4242 */
static FVal F_fn_2721(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return ((Same(Get(Get(a_, A.seg_), A.place_), Get(P0->V[0], A.id_))) ? Send(Arr({V(A.duty_), V(A.free_), V(A.idle_)}), A.includes_, {Get(Get(a_, A.seg_), A.kind_)}) : FVal(false));
}

/* by, line 4242 */
static FVal F_by_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5421 = NewEnv(P0, 1);
	E5421->V[0] = C[0];
	return Send(P0->V[5], A.filter_, {Fn(F_fn_2721, E5421)});
}

/* line 4243 */
static FVal F_fn_2722(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& d_ = C[0];
	(T1 = GetAt(Get(d_, A.places_), P1->V[0]), Put(T1, A.x_, FVal(JsRound(Num(Do(F_clamp, {(Add(Get(P1->V[2], A.x_), FVal(((Num(Get(P0->V[0], A.dx_)) / Num(Get(P1->V[1], A.width_))) * 100.)))), FVal(6.), FVal(94.)}))))));
	(T2 = GetAt(Get(d_, A.places_), P1->V[0]), Put(T2, A.y_, FVal(JsRound(Num(Do(F_clamp, {(Add(Get(P1->V[2], A.y_), FVal(((Num(Get(P0->V[0], A.dy_)) / Num(Get(P1->V[1], A.height_))) * 52.)))), FVal(7.), FVal(45.)}))))));
	return FVal();
}

/* move, line 4243 */
static FVal F_move_30(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5424 = NewEnv(P0, 1);
	E5424->V[0] = C[0];
	return Call(P1->V[4], {V(K[5076]), Fn(F_fn_2722, E5424), (Add(V(A.mp_), P0->V[0]))});
}

/* move, line 4243 */
static FVal F_move_29(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5423 = NewEnv(P0, 3);
	const FVal& e_ = C[0];
	E5423->V[0] = C[1];
	E5423->V[1] = Send(Send(Get(e_, A.currentTarget_), A.closest_, {V(K[5702])}), A.getBoundingClientRect_, {});
	E5423->V[2] = GetAt(Get(P0->V[1], A.places_), E5423->V[0]);
	Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.pick_, (Add(V(K[5253]), Get(E5423->V[2], A.id_)))}})});
	Do(F_drag, {e_, Obj({{A.threshold_, FVal(4.)}, {A.cursor_, V(A.move_)}, {A.move_, Fn(F_move_30, E5423)}})});
	return FVal();
}

/* line 4244 */
static FVal F_fn_2724(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return Do(F_html, {Tpl(1216), (Add(Get(P0->V[0], A.id_), Get(q_, A.id_))), Get(P0->V[0], A.x_), Get(P0->V[0], A.y_), Get(q_, A.x_), Get(q_, A.y_)});
}

/* line 4244 */
static FVal F_fn_2723(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5426 = NewEnv(P0, 1);
	E5426->V[0] = C[0];
	const FVal& i_ = C[1];
	return Send(Send(Get(P0->V[1], A.places_), A.slice_, {(Add(i_, FVal(1.)))}), A.map_, {Fn(F_fn_2724, E5426)});
}

/* line 4245 */
static FVal F_fn_2726(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Call(P1->V[7], {e_, P0->V[1]});
}

/* line 4245 */
static FVal F_fn_2727(const FCall& C)
{
	const FVal& e_ = C[0];
	return Send(e_, A.stopPropagation_, {});
}

/* line 4245 */
static FVal F_fn_2729(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	return FVal((!Same(k_, Get(P0->V[0], A.id_))));
}

/* line 4245 */
static FVal F_fn_2728(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.site_), P1->V[0], Obj({{A.shut_, (Truthy(P0->V[2]) ? FromEntries(Send(Entries(Get(P1->V[3], A.shut_)), A.filter_, {Fn(F_fn_2729, P0)})) : FObjB().Spread(Get(P1->V[3], A.shut_)).SetAt(Get(P0->V[0], A.id_), P1->V[2]).End())}})});
}

/* line 4245 */
static FVal F_fn_2730(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& k_ = C[0];
	return Do(F_html, {Tpl(1218), k_, (T1 = GetAt(P0->V[3], k_), Truthy(T1) ? Do(F_html, {Tpl(1219), P->Face_, Get(Get(GetAt(P0->V[3], k_), A.p_), A.face_), FVal(26.)}) : T1)});
}

/* line 4245 */
static FVal F_fn_2725(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E5428 = NewEnv(P0, 4);
	E5428->V[0] = C[0];
	E5428->V[1] = C[1];
	E5428->V[2] = FVal((!IsUndef(GetAt(Get(P0->V[3], A.shut_), Get(E5428->V[0], A.id_))) && (Ge(P0->V[2], GetAt(Get(P0->V[3], A.shut_), Get(E5428->V[0], A.id_))))));
	FVal open_ = (T1 = Do(F_openHours, {E5428->V[0], P0->V[2]}), Truthy(T1) ? FVal(!Truthy(E5428->V[2])) : T1);
	E5428->V[3] = Call(P0->V[6], {E5428->V[0]});
	return Do(F_html, {Tpl(1217), Get(E5428->V[0], A.id_), Do(F_cx, {V(A.spot_), (!Truthy(open_) ? V(A.shut_) : FVal(false)), ((Same(Get(P0->V[3], A.pick_), (Add(V(K[5253]), Get(E5428->V[0], A.id_))))) ? V(A.on_) : FVal(false))}), Obj({{A.left_, (Add(Get(E5428->V[0], A.x_), V(K[29])))}, {A.top_, (Add(FVal(((Num(Get(E5428->V[0], A.y_)) / 52.) * 100.)), V(K[29])))}}), Fn(F_fn_2726, E5428), P->Art_, Get(E5428->V[0], A.art_), FVal(22.), Get(E5428->V[0], A.title_), (Add(V(K[5713]), Get(E5428->V[0], A.id_))), (Truthy(E5428->V[2]) ? V(K[3534]) : V(K[5714])), (Truthy(E5428->V[2]) ? V(K[3534]) : V(K[5714])), Fn(F_fn_2727, E5428), Fn(F_fn_2728, E5428), Do(F_icon, {(Truthy(open_) ? V(A.unlock_) : V(A.lock_)), V(A.s_)}), Send(Do(F_range, {FVal(JsMin({Num(Get(E5428->V[0], A.room_)), 4.}))}), A.map_, {Fn(F_fn_2730, E5428)}), ((Gt(Get(E5428->V[0], A.room_), 4.)) ? Do(F_html, {Tpl(1220), FVal((Num(Get(E5428->V[0], A.room_)) - 4.))}) : FVal(false))});
}

/* line 4246 */
static FVal F_fn_2731(const FCall& C)
{
	const FVal& a_ = C[0];
	return FVal(Is(Get(Get(a_, A.seg_), A.kind_), A.walk_));
}

/* line 4246 */
static FVal F_fn_2733(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), Get(Get(P0->V[0], A.seg_), A.from_))));
}

/* line 4246 */
static FVal F_fn_2734(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((Same(Get(z_, A.id_), Get(Get(P0->V[0], A.seg_), A.place_))));
}

/* line 4246 */
static FVal F_fn_2732(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E5435 = NewEnv(P0, 1);
	E5435->V[0] = C[0];
	FVal p_ = Send(Get(P0->V[1], A.places_), A.find_, {Fn(F_fn_2733, E5435)});
	FVal q_ = Send(Get(P0->V[1], A.places_), A.find_, {Fn(F_fn_2734, E5435)});
	FVal k_ = Do(F_lerp, {FVal(0.16), FVal(0.84), Do(F_clamp, {FVal(((Num(P0->V[2]) - Num(Get(Get(E5435->V[0], A.seg_), A.a_))) / (Num(Get(Get(E5435->V[0], A.seg_), A.b_)) - Num(Get(Get(E5435->V[0], A.seg_), A.a_))))), FVal(0.), FVal(1.)})});
	return (T1 = (Truthy(p_) ? q_ : p_), Truthy(T1) ? Do(F_html, {Tpl(1221), (Add(V(A.w_), Get(Get(E5435->V[0], A.p_), A.id_))), Obj({{A.left_, (Add(Do(F_lerp, {Get(p_, A.x_), Get(q_, A.x_), k_}), V(K[29])))}, {A.top_, (Add(FVal(((Num(Do(F_lerp, {Get(p_, A.y_), Get(q_, A.y_), k_})) / 52.) * 100.)), V(K[29])))}}), Cat({Get(Get(E5435->V[0], A.p_), A.title_), V(K[5718]), Get(q_, A.title_)}), P->Face_, Get(Get(E5435->V[0], A.p_), A.face_), FVal(26.)}) : T1);
}

/* SiteMap, line 4241 */
FVal F_SiteMap(const FCall& C)
{
	FEnvPtr E5419 = NewEnv(nullptr, 8);
	const FVal Q1 = C[0];
	E5419->V[0] = Get(Q1, A.id_);
	E5419->V[1] = Get(Q1, A.r_);
	FVal day_ = Get(Q1, A.day_);
	E5419->V[2] = Get(Q1, A.t_);
	E5419->V[3] = Do(F_siUi, {E5419->V[0]});
	E5419->V[4] = Fn(F_up_23, E5419);
	E5419->V[5] = Send(day_, A.at_, {E5419->V[2]});
	E5419->V[6] = Fn(F_by_1, E5419);
	double dark_ = (Num(Do(F_clamp, {FVal(((Lt(E5419->V[2], 420.)) ? ((420. - Num(E5419->V[2])) / 120.) : ((Gt(E5419->V[2], 1140.)) ? ((Num(E5419->V[2]) - 1140.) / 120.) : 0.))), FVal(0.), FVal(1.)})) * 0.5);
	E5419->V[7] = Fn(F_move_29, E5419);
	return Do(F_html, {Tpl(1215), P->GROUND_, Send(Get(E5419->V[1], A.places_), A.flatMap_, {Fn(F_fn_2723, E5419)}), FVal(dark_), Send(Get(E5419->V[1], A.places_), A.map_, {Fn(F_fn_2725, E5419)}), Send(Send(E5419->V[5], A.filter_, {Fn(F_fn_2731, E5419)}), A.map_, {Fn(F_fn_2732, E5419)})});
}

/* line 4249 */
static FVal F_fn_2735(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_simDay, {P0->V[1], Get(P0->V[2], A.seed_), Get(P0->V[2], A.shut_)});
}

/* up, line 4249 */
static FVal F_up_24(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.site_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* line 4249 */
static FVal F_fn_2736(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), P0->V[0])));
}

/* name, line 4249 */
static FVal F_name_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E5441 = NewEnv(P0, 1);
	E5441->V[0] = C[0];
	return (T2 = (T1 = Send(Get(P0->V[1], A.places_), A.find_, {Fn(F_fn_2736, E5441)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : V(A.gone_));
}

/* line 4250 */
static FVal F_fn_2737(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& dt_ = C[0];
	return Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.at_, FVal((Mod(Num((Add(Get(P0->V[2], A.at_), FVal((Num(dt_) * 40.))))), Num(P->DAY_))))}})});
}

/* line 4251 */
static FVal F_fn_2738(const FCall& C)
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

/* move, line 4251 */
static FVal F_move_31(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5445 = NewEnv(P0, 1);
	E5445->V[0] = C[0];
	return Call(P1->V[5], {V(K[5719]), Fn(F_fn_2738, E5445), Cat({V(A.duty_), P0->V[0], V(K[31]), P0->V[1]})});
}

/* edge, line 4251 */
static FVal F_edge_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5444 = NewEnv(P0, 5);
	const FVal& e_ = C[0];
	E5444->V[0] = C[1];
	E5444->V[1] = C[2];
	E5444->V[2] = C[3];
	Send(e_, A.stopPropagation_, {});
	FVal lane_ = Send(Send(Get(e_, A.currentTarget_), A.closest_, {V(K[5508])}), A.getBoundingClientRect_, {});
	E5444->V[3] = FVal(((Num(Get(lane_, A.width_)) - 18.) / Num(P->DAY_)));
	E5444->V[4] = GetAt(Get(GetAt(Get(P0->V[1], A.people_), E5444->V[0]), A.duties_), E5444->V[1]);
	Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.pick_, Cat({V(K[4657]), Get(GetAt(Get(P0->V[1], A.people_), E5444->V[0]), A.id_), V(K[31]), E5444->V[1]})}})});
	Do(F_drag, {e_, Obj({{A.threshold_, FVal(3.)}, {A.cursor_, (Truthy(E5444->V[2]) ? V(K[243]) : V(A.move_))}, {A.move_, Fn(F_move_31, E5444)}})});
	return FVal();
}

/* line 4252 */
static FVal F_fn_2740(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.site_), P1->V[0], Obj({{A.pick_, (Add(V(K[4657]), Get(Get(P0->V[0], A.p_), A.id_)))}})});
}

/* line 4252 */
static FVal F_fn_2742(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), Get(P0->V[0], A.place_))));
}

/* line 4252 */
static FVal F_fn_2743(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& e_ = C[0];
	return Call(P3->V[7], {e_, P2->V[1], P0->V[1]});
}

/* line 4252 */
static FVal F_fn_2744(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& e_ = C[0];
	return Call(P3->V[7], {e_, P2->V[1], P0->V[1], V(A.from_)});
}

/* line 4252 */
static FVal F_fn_2745(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& e_ = C[0];
	return Call(P3->V[7], {e_, P2->V[1], P0->V[1], V(A.to_)});
}

/* line 4252 */
static FVal F_fn_2741(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	FEnvPtr E5451 = NewEnv(P0, 2);
	E5451->V[0] = C[0];
	E5451->V[1] = C[1];
	return Do(F_html, {Tpl(1224), (Add(V(A.d_), E5451->V[1])), Do(F_cx, {V(A.duty_), ((Same(Get(P2->V[2], A.pick_), Cat({V(K[4657]), Get(Get(P1->V[0], A.p_), A.id_), V(K[31]), E5451->V[1]}))) ? V(A.on_) : FVal(false))}), Obj({{A.left_, Call(P0->V[0], {Get(E5451->V[0], A.from_)})}, {A.width_, Call(P0->V[1], {Get(E5451->V[0], A.from_), Get(E5451->V[0], A.to_)})}, {K[237], (T1 = GetAt(P->TINT_, Send(Get(P2->V[1], A.places_), A.findIndex_, {Fn(F_fn_2742, E5451)})), Truthy(T1) ? T1 : V(K[5726]))}}), Cat({Call(P2->V[6], {Get(E5451->V[0], A.place_)}), V(K[1346]), Do(F_clock, {Get(E5451->V[0], A.from_)}), V(K[1214]), Do(F_clock, {FVal((Mod(Num(Get(E5451->V[0], A.to_)), Num(P->DAY_))))})}), Fn(F_fn_2743, E5451), Fn(F_fn_2744, E5451), Fn(F_fn_2745, E5451)});
}

/* line 4252 */
static FVal F_fn_2747(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), Get(P0->V[0], A.place_))));
}

/* line 4252 */
static FVal F_fn_2746(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	FEnvPtr E5456 = NewEnv(P0, 1);
	E5456->V[0] = C[0];
	const FVal& k_ = C[1];
	return Do(F_html, {Tpl(1225), (Add(V(A.s_), k_)), Do(F_cx, {V(A.lived_), Get(E5456->V[0], A.kind_), (((Ge(P2->V[4], Get(E5456->V[0], A.a_))) && (Lt(P2->V[4], Get(E5456->V[0], A.b_)))) ? V(A.now_) : FVal(false))}), Obj({{A.left_, Call(P0->V[0], {Get(E5456->V[0], A.a_)})}, {A.width_, Call(P0->V[1], {Get(E5456->V[0], A.a_), Get(E5456->V[0], A.b_)})}, {K[237], (T1 = GetAt(P->TINT_, Send(Get(P2->V[1], A.places_), A.findIndex_, {Fn(F_fn_2747, E5456)})), Truthy(T1) ? T1 : V(K[5727]))}}), Cat({GetAt(Obj({{A.duty_, V(K[5728])}, {A.free_, V(K[5729])}, {A.walk_, V(K[5730])}, {A.idle_, V(K[5731])}}), Get(E5456->V[0], A.kind_)), Call(P2->V[6], {Get(E5456->V[0], A.place_)}), V(K[4]), Do(F_clock, {Get(E5456->V[0], A.a_)}), V(K[1214]), Do(F_clock, {FVal((Mod(Num(Get(E5456->V[0], A.b_)), Num(P->DAY_))))})}), ((Is(Get(E5456->V[0], A.kind_), A.walk_) || ((Num(Get(E5456->V[0], A.b_)) - Num(Get(E5456->V[0], A.a_))) < 70.)) ? V(K[5]) : Call(P2->V[6], {Get(E5456->V[0], A.place_)}))});
}

/* items, line 4252 */
static FVal F_items_17(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5450 = NewEnv(P0, 2);
	E5450->V[0] = C[0];
	E5450->V[1] = C[1];
	return Do(F_html, {Tpl(1223), Send(Get(Get(P0->V[0], A.p_), A.duties_), A.map_, {Fn(F_fn_2741, E5450)}), Send(Get(P0->V[0], A.segs_), A.map_, {Fn(F_fn_2746, E5450)})});
}

/* line 4252 */
static FVal F_fn_2739(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E5448 = NewEnv(P0, 2);
	E5448->V[0] = C[0];
	E5448->V[1] = C[1];
	return Obj({{A.id_, Get(Get(E5448->V[0], A.p_), A.id_)}, {A.h_, FVal(42.)}, {A.labCls_, (T2 = (T1 = Get(P0->V[2], A.pick_), IsNil(T1) ? FVal() : Send(T1, A.startsWith_, {(Add(V(K[4657]), Get(Get(E5448->V[0], A.p_), A.id_)))})), Truthy(T2) ? V(A.chosen_) : T2)}, {A.label_, Do(F_html, {Tpl(1222), (Add(V(K[5723]), Get(Get(E5448->V[0], A.p_), A.id_))), Fn(F_fn_2740, E5448), P->Face_, Get(Get(E5448->V[0], A.p_), A.face_), FVal(26.), Get(Get(E5448->V[0], A.p_), A.title_), Get(Get(E5448->V[0], A.p_), A.job_)})}, {A.items_, Fn(F_items_17, E5448)}});
}

/* line 4252 */
static FVal F_fn_2748(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal((Lt(Get(p_, A.room_), 9.)));
}

/* line 4252 */
static FVal F_fn_2750(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return ((Same(Get(Get(a_, A.seg_), A.place_), Get(P0->V[0], A.id_))) ? Send(Arr({V(A.duty_), V(A.free_)}), A.includes_, {Get(Get(a_, A.seg_), A.kind_)}) : FVal(false));
}

/* line 4252 */
static FVal F_fn_2752(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return ((Same(Get(s_, A.place_), Get(P1->V[0], A.id_))) ? Arr({Get(s_, A.a_), Get(s_, A.b_)}) : NewArr());
}

/* line 4252 */
static FVal F_fn_2751(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return Send(Get(a_, A.segs_), A.flatMap_, {Fn(F_fn_2752, P0)});
}

/* line 4252 */
static FVal F_fn_2753(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(a_) - Num(b_)));
}

/* line 4252 */
static FVal F_fn_2754(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal a_ = ItemAt(Q1, 0);
	FVal b_ = ItemAt(Q1, 1);
	return FVal((Gt(b_, a_)));
}

/* line 4252 */
static FVal F_fn_2755(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal a_ = ItemAt(Q1, 0);
	FVal b_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(1228), (Add(V(A.o_), a_)), Obj({{A.left_, Call(P0->V[0], {a_})}, {A.width_, Call(P0->V[1], {a_, b_})}})});
}

/* line 4252 */
static FVal F_fn_2758(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2;
	const FVal& s_ = C[0];
	return (T2 = (T1 = ((Same(Get(s_, A.place_), Get(P2->V[0], A.id_))) ? Send(Arr({V(A.duty_), V(A.free_)}), A.includes_, {Get(s_, A.kind_)}) : FVal(false)), Truthy(T1) ? FVal((Ge(P0->V[0], Get(s_, A.a_)))) : T1), Truthy(T2) ? FVal((Lt(P0->V[0], Get(s_, A.b_)))) : T2);
}

/* line 4252 */
static FVal F_fn_2757(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return Send(Get(a_, A.segs_), A.some_, {Fn(F_fn_2758, P0)});
}

/* line 4252 */
static FVal F_fn_2756(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E5467 = NewEnv(P0, 1);
	const FVal& c_ = C[0];
	const FVal& k_ = C[1];
	E5467->V[0] = FVal((Num((Add(c_, GetAt(P0->V[2], (Add(k_, FVal(1.))))))) / 2.));
	double n_ = LenN(Send(Get(P2->V[3], A.who_), A.filter_, {Fn(F_fn_2757, E5467)}));
	return (Truthy(n_) ? Do(F_html, {Tpl(1230), k_, Do(F_cx, {V(A.occ_), ((Ge(n_, Get(P1->V[0], A.room_))) ? V(A.full_) : FVal(false))}), Obj({{A.left_, Call(P0->V[0], {c_})}, {A.width_, Call(P0->V[1], {c_, GetAt(P0->V[2], (Add(k_, FVal(1.))))})}, {A.height_, (Add(FVal(JsMax({3., ((n_ / Num(Get(P1->V[0], A.room_))) * 15.)})), V(A.px_)))}, {K[237], GetAt(P->TINT_, Send(Get(P2->V[1], A.places_), A.indexOf_, {P1->V[0]}))}}), Cat({FVal(n_), V(K[1423]), Get(P1->V[0], A.room_)})}) : Null);
}

/* items, line 4252 */
static FVal F_items_18(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	FEnvPtr E5461 = NewEnv(P0, 3);
	E5461->V[0] = C[0];
	E5461->V[1] = C[1];
	E5461->V[2] = Send(Do(F_uniq, {FArrB().Add(FVal(0.)).Add(P->DAY_).Spread(Send(Get(P1->V[3], A.who_), A.flatMap_, {Fn(F_fn_2751, E5461)})).End()}), A.sort_, {Fn(F_fn_2753, E5461)});
	FVal o_ = (T1 = Get(P0->V[0], A.opens_), Truthy(T1) ? T1 : FVal(0.));
	FVal z_ = (T2 = Get(P0->V[0], A.closes_), IsNil(T2) ? P->DAY_ : T2);
	return Do(F_html, {Tpl(1227), Send(Send(((Le(o_, z_)) ? Arr({Arr({FVal(0.), o_}), Arr({z_, P->DAY_})}) : Arr({Arr({z_, o_})})), A.filter_, {Fn(F_fn_2754, E5461)}), A.map_, {Fn(F_fn_2755, E5461)}), (!IsUndef(GetAt(Get(P1->V[2], A.shut_), Get(P0->V[0], A.id_))) ? Do(F_html, {Tpl(1229), Obj({{A.left_, Call(E5461->V[0], {GetAt(Get(P1->V[2], A.shut_), Get(P0->V[0], A.id_))})}, {A.width_, Call(E5461->V[1], {GetAt(Get(P1->V[2], A.shut_), Get(P0->V[0], A.id_)), (((Le(o_, z_)) && (Lt(GetAt(Get(P1->V[2], A.shut_), Get(P0->V[0], A.id_)), z_))) ? z_ : P->DAY_)})}})}) : FVal(false)), Send(Send(E5461->V[2], A.slice_, {FVal(0.), FVal((-1.))}), A.map_, {Fn(F_fn_2756, E5461)})});
}

/* line 4252 */
static FVal F_fn_2749(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5459 = NewEnv(P0, 1);
	E5459->V[0] = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.id_, (Add(V(A.pl_), Get(E5459->V[0], A.id_)))}, {A.h_, FVal(19.)}, {A.label_, Do(F_html, {Tpl(1226), Cat({V(K[2496]), GetAt(P->TINT_, Send(Get(P0->V[1], A.places_), A.indexOf_, {E5459->V[0]}))}), Get(E5459->V[0], A.title_), FVal(LenN(Send(Send(P0->V[3], A.at_, {P0->V[4]}), A.filter_, {Fn(F_fn_2750, E5459)}))), Get(E5459->V[0], A.room_)})}, {A.items_, Fn(F_items_18, E5459)}});
}

/* act, line 4253 */
static FVal F_act_181(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.play_, FVal(!Truthy(Get(P0->V[2], A.play_)))}})});
}

/* line 4253 */
static FVal F_fn_2759(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.shut_, NewObj()}})});
}

/* line 4253 */
static FVal F_fn_2760(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.seed_, FVal(JsRound(Num(v_)))}})});
}

/* act, line 4253 */
static FVal F_act_182(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.seed_, FVal((Mod(((Num(Get(P0->V[2], A.seed_)) * 7.) + 3.), 997.)))}})});
}

/* line 4253 */
static FVal F_fn_2761(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.site_), P0->V[0], Obj({{A.at_, FVal((JsRound((Num(v_) / 5.)) * 5.))}, {A.play_, FVal(false)}})});
}

/* line 4253 */
static FVal F_fn_2762(const FCall& C)
{
	const FVal& v_ = C[0];
	return Send(ToText(FVal((Num(v_) / 60.))), A.padStart_, {FVal(2.), V(K[30])});
}

/* SiStage, line 4248 */
FVal F_SiStage(const FCall& C)
{
	FEnvPtr E5438 = NewEnv(nullptr, 8);
	const FVal Q1 = C[0];
	E5438->V[0] = Get(Q1, A.id_);
	E5438->V[1] = Get(Q1, A.r_);
	E5438->V[2] = Do(F_siUi, {E5438->V[0]});
	E5438->V[3] = Do(F_useMemo, {Fn(F_fn_2735, E5438), Arr({E5438->V[1], Get(E5438->V[2], A.seed_), JsonText(Get(E5438->V[2], A.shut_))})});
	E5438->V[4] = Do(F_clamp, {Get(E5438->V[2], A.at_), FVal(0.), FVal((Num(P->DAY_) - 1.))});
	E5438->V[5] = Fn(F_up_24, E5438);
	E5438->V[6] = Fn(F_name_3, E5438);
	Do(F_useTicker, {Get(E5438->V[2], A.play_), Fn(F_fn_2737, E5438)});
	E5438->V[7] = Fn(F_edge_2, E5438);
	FVal lanes_ = FArrB().Spread(Send(Get(E5438->V[3], A.who_), A.map_, {Fn(F_fn_2739, E5438)})).Spread(Send(Send(Get(E5438->V[1], A.places_), A.filter_, {Fn(F_fn_2748, E5438)}), A.map_, {Fn(F_fn_2749, E5438)})).End();
	return Do(F_html, {Tpl(1231), P->SiteMap_, E5438->V[0], E5438->V[1], E5438->V[3], E5438->V[4], Do(F_btn, {Obj({{A.icon_, (Truthy(Get(E5438->V[2], A.play_)) ? V(A.pause_) : V(A.play_))}, {A.kind_, V(K[5484])}, {A.id_, V(A.playDay_)}, {A.tip_, V(K[5742])}, {A.act_, Fn(F_act_181, E5438)}})}), Do(F_clock, {E5438->V[4]}), ((LenN(Keys(Get(E5438->V[2], A.shut_))) > 0.) ? Do(F_html, {Tpl(1232), Fn(F_fn_2759, E5438), Do(F_plural, {FVal(LenN(Keys(Get(E5438->V[2], A.shut_)))), V(A.place_)}), Do(F_icon, {V(A.x_), V(A.s_)})}) : FVal(false)), P->SayNum_, Get(E5438->V[2], A.seed_), Fn(F_fn_2760, E5438), Do(F_btn, {Obj({{A.icon_, V(A.dice_)}, {A.kind_, V(K[2303])}, {A.id_, V(A.otherDay_)}, {A.tip_, V(K[5744])}, {A.act_, Fn(F_act_182, E5438)}})}), P->Timeline_, P->DAY_, FVal(120.), lanes_, E5438->V[4], Fn(F_fn_2761, E5438), Fn(F_fn_2762, E5438), FVal(142.)});
}

/* line 4257 */
static FVal F_fn_2763(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(Get(q_, A.p_), A.id_), P0->V[3])));
}

/* line 4257 */
static FVal F_fn_2764(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal(((Ge(Get(P0->V[2], A.at_), Get(q_, A.a_))) && (Lt(Get(P0->V[2], A.at_), Get(q_, A.b_)))));
}

/* line 4258 */
static FVal F_fn_2765(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), P0->V[0])));
}

/* nm, line 4258 */
static FVal F_nm_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5479 = NewEnv(P0, 1);
	E5479->V[0] = C[0];
	return Send(Get(P0->V[1], A.places_), A.find_, {Fn(F_fn_2765, E5479)});
}

/* line 4259 */
static FVal F_fn_2767(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.site_), P1->V[0], Obj({{A.pick_, (Add(V(K[4657]), Get(P0->V[0], A.id_)))}})});
}

/* line 4259 */
static FVal F_fn_2766(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5481 = NewEnv(P0, 1);
	E5481->V[0] = C[0];
	return Do(F_html, {Tpl(1235), Get(E5481->V[0], A.id_), Do(F_cx, {V(A.chip_), ((Same(Get(E5481->V[0], A.id_), P0->V[3])) ? V(A.on_) : FVal(false))}), Fn(F_fn_2767, E5481), P->Face_, Get(E5481->V[0], A.face_), FVal(17.), Get(E5481->V[0], A.title_)});
}

/* line 4259 */
static FVal F_fn_2768(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& c_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1236), i_, Do(F_cx, {V(A.whyr_), (T1 = Get(c_, A.win_), Truthy(T1) ? V(A.win_) : T1)}), (Add(i_, FVal(1.))), P->Art_, (T2 = Call(P0->V[4], {Get(c_, A.place_)}), IsNil(T2) ? FVal() : Get(T2, A.art_)), FVal(22.), (T3 = Call(P0->V[4], {Get(c_, A.place_)}), IsNil(T3) ? FVal() : Get(T3, A.title_)), (Is(Get(c_, A.kind_), A.duty_) ? V(A.duty_) : V(K[5758])), (Truthy(Get(c_, A.win_)) ? V(A.ok_) : V(A.dim_)), Get(c_, A.say_), Do(F_icon, {(Truthy(Get(c_, A.win_)) ? V(A.check_) : V(A.x_)), V(A.s_)})});
}

/* WhyTab, line 4256 */
FVal F_WhyTab(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E5476 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E5476->V[0] = Get(Q1, A.id_);
	E5476->V[1] = Get(Q1, A.r_);
	E5476->V[2] = Do(F_siUi, {E5476->V[0]});
	FVal day_ = Do(F_simDay, {E5476->V[1], Get(E5476->V[2], A.seed_), Get(E5476->V[2], A.shut_)});
	E5476->V[3] = (Truthy((T1 = Get(E5476->V[2], A.pick_), IsNil(T1) ? FVal() : Send(T1, A.startsWith_, {V(K[4657])}))) ? GetAt(Send(Get(E5476->V[2], A.pick_), A.split_, {V(K[31])}), 1.) : (T2 = GetAt(Get(E5476->V[1], A.people_), FVal(0.)), IsNil(T2) ? FVal() : Get(T2, A.id_)));
	FVal a_ = Send(Get(day_, A.who_), A.find_, {Fn(F_fn_2763, E5476)});
	FVal s_ = (T3 = a_, IsNil(T3) ? FVal() : Send(Get(T3, A.segs_), A.find_, {Fn(F_fn_2764, E5476)}));
	if (!Truthy(s_))
	{
		return Do(F_html, {Tpl(1233)});
	}
	E5476->V[4] = Fn(F_nm_1, E5476);
	FVal verb_ = GetAt(Obj({{A.duty_, V(K[5746])}, {A.free_, V(K[5747])}, {A.walk_, V(K[5748])}, {A.idle_, V(K[5749])}}), Get(s_, A.kind_));
	return Do(F_html, {Tpl(1234), P->Face_, Get(Get(a_, A.p_), A.face_), FVal(44.), Get(Get(a_, A.p_), A.title_), verb_, (T4 = Call(E5476->V[4], {Get(s_, A.place_)}), IsNil(T4) ? FVal() : Get(T4, A.title_)), Do(F_clock, {Get(s_, A.a_)}), Do(F_clock, {FVal((Mod(Num(Get(s_, A.b_)), Num(P->DAY_))))}), Send(Get(E5476->V[1], A.people_), A.map_, {Fn(F_fn_2766, E5476)}), Send(Get(s_, A.seen_), A.map_, {Fn(F_fn_2768, E5476)})});
}

/* rate, line 4263 */
static FVal F_rate_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return ((Truthy(Get(P0->V[1], A.change_)) && (Gt(t_, 5.))) ? P0->V[3] : P0->V[2]);
}

/* line 4263 */
static FVal F_fn_2769(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return FVal((Lt(c_, Get(P0->V[1], A.len_))));
}

/* line 4263 */
static FVal F_fn_2770(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(a_) - Num(b_)));
}

/* line 4264 */
static FVal F_fn_2771(const FCall& C)
{
	const FVal& c_ = C[0];
	return Get(c_, A.got_);
}

/* W_, line 4265 */
static FVal F_W__1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Cat({FVal(((Num(v_) / JsMax({1., Num(Get(P0->V[1], A.gross_))})) * 100.)), V(K[29])});
}

/* line 4265 */
static FVal F_fn_2772(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.away_), P1->V[0], FObjB().SetAt(P0->V[0], Do(F_clamp, {FVal(JsRound(Num(v_))), FVal(0.), P0->V[1]})).End()});
}

/* N, line 4265 */
static FVal F_N_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5492 = NewEnv(P0, 2);
	E5492->V[0] = C[0];
	const FVal& l_ = C[1];
	E5492->V[1] = C[2];
	if (IsUndef(E5492->V[1])) E5492->V[1] = FVal(999.);
	return Do(F_html, {Tpl(1237), l_, P->SayNum_, GetAt(P0->V[1], E5492->V[0]), l_, Fn(F_fn_2772, E5492)});
}

/* line 4266 */
static FVal F_fn_2774(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal(((Ge(P0->V[0], Get(q_, A.a_))) && (Lt(P0->V[0], Get(q_, A.b_)))));
}

/* line 4266 */
static FVal F_fn_2776(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((!Same(q_, (Add(P0->V[0], FVal(1.))))));
}

/* line 4266 */
static FVal F_fn_2775(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return ((Lt((Add(P0->V[0], FVal(1.))), Get(P1->V[1], A.len_))) ? Do(F_setUi, {V(A.away_), P1->V[0], Obj({{A.cuts_, (Truthy(Send(Get(P1->V[1], A.cuts_), A.includes_, {(Add(P0->V[0], FVal(1.)))})) ? Send(Get(P1->V[1], A.cuts_), A.filter_, {Fn(F_fn_2776, P0)}) : FArrB().Spread(Get(P1->V[1], A.cuts_)).Add((Add(P0->V[0], FVal(1.)))).End())}})}) : FVal(false));
}

/* line 4266 */
static FVal F_fn_2773(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E5494 = NewEnv(P0, 1);
	E5494->V[0] = C[0];
	FVal c_ = Send(P0->V[5], A.find_, {Fn(F_fn_2774, E5494)});
	FVal cut_ = Send(P0->V[4], A.includes_, {(Add(E5494->V[0], FVal(1.)))});
	return Do(F_html, {Tpl(1239), E5494->V[0], Do(F_cx, {V(A.tick_), ((Same((Add(E5494->V[0], FVal(1.))), Get(P0->V[1], A.len_))) ? V(A.z_) : FVal(false)), (Truthy(cut_) ? V(A.cut_) : cut_), (T2 = (T1 = Get(P0->V[1], A.change_), Truthy(T1) ? FVal((Ge(E5494->V[0], 5.))) : T1), Truthy(T2) ? V(A.fast_) : T2)}), ((Lt((Add(E5494->V[0], FVal(1.))), Get(P0->V[1], A.len_))) ? (Truthy(cut_) ? V(K[5779]) : V(K[5780])) : FVal()), Fn(F_fn_2775, E5494), (Add(E5494->V[0], FVal(1.)))});
}

/* line 4266 */
static FVal F_fn_2777(const FCall& C)
{
	const FVal& c_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1240), i_, Cat({V(K[5783]), FVal((Num(Get(c_, A.b_)) - Num(Get(c_, A.a_))))}), Get(c_, A.got_), Get(c_, A.carry_)});
}

/* line 4266 */
static FVal F_fn_2778(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.away_), P0->V[0], Obj({{A.change_, FVal(!Truthy(Get(P0->V[1], A.change_)))}})});
}

/* AwayTab, line 4262 */
FVal F_AwayTab(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E5484 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E5484->V[0] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	E5484->V[1] = Do(F_uiOf, {V(A.away_), E5484->V[0], Obj({{A.len_, FVal(8.)}, {A.cuts_, NewArr()}, {A.change_, FVal(false)}, {A.gross_, FVal(100.)}, {A.over_, FVal(30.)}, {A.due_, FVal(50.)}, {A.wage_, FVal(12.)}, {A.has_, FVal(5.)}, {A.owed_, FVal(3.)}})});
	FVal L_ = (T1 = Get(r_, A.line_), Truthy(T1) ? T1 : Obj({{A.every_, FVal(3.)}}));
	E5484->V[2] = Get(L_, A.every_);
	E5484->V[3] = FVal(JsMax({1., (Num(E5484->V[2]) - 1.)}));
	FVal rate_ = Fn(F_rate_2, E5484);
	E5484->V[4] = Send(Do(F_uniq, {FArrB().Spread(Send(Get(E5484->V[1], A.cuts_), A.filter_, {Fn(F_fn_2769, E5484)})).Spread(((Truthy(Get(E5484->V[1], A.change_)) && (Gt(Get(E5484->V[1], A.len_), 5.))) ? Arr({FVal(5.)}) : NewArr())).End()}), A.sort_, {Fn(F_fn_2770, E5484)});
	FVal parts_ = FArrB().Add(FVal(0.)).Spread(E5484->V[4]).Add(Get(E5484->V[1], A.len_)).End();
	double carry_ = 0.;
	E5484->V[5] = NewArr();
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
			Send(E5484->V[5], A.push_, {Obj({{A.a_, GetAt(parts_, (i_ - 1.))}, {A.b_, GetAt(parts_, i_)}, {A.got_, FVal(got_)}, {A.carry_, FVal(carry_)}, {A.e_, e_}, {A.t0_, FVal(t0_)}})});
		}
	}
	FVal made_ = Do(F_sum, {Send(E5484->V[5], A.map_, {Fn(F_fn_2771, E5484)})});
	double o1_ = JsMin({Num(Get(E5484->V[1], A.gross_)), Num(Get(E5484->V[1], A.over_))});
	double o2_ = JsMin({(Num(Get(E5484->V[1], A.gross_)) - o1_), Num(Get(E5484->V[1], A.due_))});
	double kept_ = ((Num(Get(E5484->V[1], A.gross_)) - o1_) - o2_);
	double paid_ = JsMin({Num(Get(E5484->V[1], A.has_)), Num((Add(Get(E5484->V[1], A.wage_), Get(E5484->V[1], A.owed_))))});
	double left_ = (Num((Add(Get(E5484->V[1], A.wage_), Get(E5484->V[1], A.owed_)))) - paid_);
	FVal W__ = Fn(F_W__1, E5484);
	FVal N_ = Fn(F_N_1, E5484);
	return Do(F_html, {Tpl(1238), Call(N_, {V(A.len_), V(K[5778]), FVal(24.)}), Send(Do(F_range, {Get(E5484->V[1], A.len_)}), A.map_, {Fn(F_fn_2773, E5484)}), Send(E5484->V[5], A.map_, {Fn(F_fn_2777, E5484)}), P->RecArt_, Do(F_rec, {V(A.item_), Get(L_, A.makes_)}), FVal(24.), made_, E5484->V[2], (Truthy(Get(E5484->V[1], A.change_)) ? Cat({V(K[5784]), E5484->V[3]}) : V(K[5])), FVal(carry_), Do(F_cx, {V(A.chip_), (T3 = Get(E5484->V[1], A.change_), Truthy(T3) ? V(A.on_) : T3)}), Fn(F_fn_2778, E5484), Call(N_, {V(A.gross_), V(A.Sales_)}), Cat({V(K[2095]), Call(W__, {FVal(o1_)}), V(K[5785])}), Cat({V(K[2095]), Call(W__, {FVal(o2_)}), V(K[5786])}), Cat({V(K[2095]), Call(W__, {FVal(kept_)}), V(K[5787])}), Call(N_, {V(A.over_), V(A.Overdue_)}), Call(N_, {V(A.due_), V(A.Due_)}), FVal(kept_), Call(N_, {V(A.wage_), V(K[5788])}), Cat({V(K[2095]), FVal(((paid_ / JsMax({1., Num((Add(Get(E5484->V[1], A.wage_), Get(E5484->V[1], A.owed_))))})) * 100.)), V(K[5789])}), Cat({V(K[2095]), FVal(((left_ / JsMax({1., Num((Add(Get(E5484->V[1], A.wage_), Get(E5484->V[1], A.owed_))))})) * 100.)), V(K[5790])}), Call(N_, {V(A.has_), V(K[5791])}), Call(N_, {V(A.owed_), V(K[5792])}), FVal(left_)});
}

/* journal, line 4272 */
FVal F_journal(const FCall& C)
{
	const FVal& step_ = C[0];
	const FVal& path_ = C[1];
	const FVal& full_ = C[2];
	FVal s_ = Obj({{A.stored_, FVal(10.)}, {A.wait_, NewArr()}, {A.out_, FVal(0.)}, {A.moved_, FVal(0.)}, {A.box_, FVal(0.)}, {A.held_, FVal(0.)}, {A.seq_, FVal(0.)}, {A.say_, V(K[5793])}});
	if ((Ge(step_, 1.)))
	{
		Put(s_, A.wait_, Arr({Obj({{A.n_, FVal(3.)}, {A.k_, FVal(1.)}})}));
		Put(s_, A.say_, V(K[5794]));
	}
	if ((Ge(step_, 2.)))
	{
		Put(s_, A.held_, FVal(1.));
		Put(s_, A.say_, V(K[5795]));
	}
	if ((Ge(step_, 3.)))
	{
		Put(s_, A.wait_, FArrB().Spread(Get(s_, A.wait_)).Add(Obj({{A.n_, FVal(2.)}, {A.k_, FVal(2.)}})).End());
		Put(s_, A.say_, V(K[5796]));
	}
	if ((Ge(step_, 4.)))
	{
		if (Is(path_, A.back_))
		{
			Put(s_, A.held_, FVal(0.));
			Put(s_, A.say_, V(K[5797]));
		}
		else
		{
			Put(s_, A.stored_, FVal(9.));
			Put(s_, A.wait_, Arr({Obj({{A.n_, FVal(2.)}, {A.k_, FVal(2.)}})}));
			Put(s_, A.out_, FVal(4.));
			Put(s_, A.held_, FVal(0.));
			Put(s_, A.seq_, FVal(1.));
			Put(s_, A.say_, (Is(path_, A.lost_) ? V(K[5798]) : V(K[5799])));
		}
	}
	if ((Ge(step_, 5.)))
	{
		Put(s_, A.stored_, FVal(11.));
		Put(s_, A.wait_, NewArr());
		Put(s_, A.out_, FVal(4.));
		Put(s_, A.seq_, FVal(2.));
		Put(s_, A.say_, (Is(path_, A.back_) ? V(K[5800]) : (Is(path_, A.lost_) ? V(K[5801]) : V(K[5802]))));
	}
	if ((Ge(step_, 6.)))
	{
		Put(s_, A.stored_, FVal(0.));
		if (Truthy(full_))
		{
			Put(s_, A.box_, FVal(11.));
			Put(s_, A.say_, V(K[5803]));
		}
		else
		{
			Put(s_, A.moved_, FVal(11.));
			Put(s_, A.say_, V(K[5804]));
		}
	}
	return s_;
}

/* line 4283 */
static FVal F_fn_2779(const FCall& C)
{
	const FVal& w_ = C[0];
	return Get(w_, A.n_);
}

/* line 4283 */
static FVal F_fn_2780(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& i_ = C[0];
	return Do(F_html, {Tpl(1242), P->RecArt_, i_, P0->V[2], FVal(23.)});
}

/* Heap, line 4283 */
static FVal F_Heap_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = C[0];
	FVal n_ = Get(Q1, A.n_);
	FVal t_ = Get(Q1, A.t_);
	FVal cls_ = Get(Q1, A.cls_);
	FVal sub_ = Get(Q1, A.sub_);
	return Do(F_html, {Tpl(1241), Do(F_cx, {V(A.heap_), cls_, (!Truthy(n_) ? V(A.none_) : FVal(false))}), Send(Do(F_range, {FVal(JsMin({Num(n_), 15.}))}), A.map_, {Fn(F_fn_2780, P0)}), n_, t_, (Truthy(sub_) ? Do(F_html, {Tpl(1243), sub_}) : sub_)});
}

/* line 4284 */
static FVal F_fn_2782(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.journal_), P1->V[0], Obj({{A.step_, P0->V[0]}})});
}

/* line 4284 */
static FVal F_fn_2781(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5515 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	E5515->V[0] = C[1];
	return Do(F_html, {Tpl(1245), k_, Do(F_cx, {((Same(E5515->V[0], Get(P0->V[1], A.step_))) ? V(A.on_) : FVal(false)), ((Lt(E5515->V[0], Get(P0->V[1], A.step_))) ? V(A.past_) : FVal(false))}), (Add(V(K[5817]), k_)), Fn(F_fn_2782, E5515), (Add(E5515->V[0], FVal(1.))), t_});
}

/* line 4284 */
static FVal F_fn_2783(const FCall& C)
{
	const FVal& w_ = C[0];
	return Get(w_, A.n_);
}

/* line 4284 */
static FVal F_fn_2784(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.journal_), P0->V[0], Obj({{A.path_, v_}})});
}

/* line 4284 */
static FVal F_fn_2785(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.journal_), P0->V[0], Obj({{A.full_, FVal(!Truthy(Get(P0->V[1], A.full_)))}})});
}

/* act, line 4284 */
static FVal F_act_183(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.journal_), P0->V[0], Obj({{A.step_, FVal((Num(Get(P0->V[1], A.step_)) - 1.))}})});
}

/* act, line 4284 */
static FVal F_act_184(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.journal_), P0->V[0], Obj({{A.step_, (Add(Get(P0->V[1], A.step_), FVal(1.)))}})});
}

/* JournalTab, line 4282 */
FVal F_JournalTab(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E5511 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E5511->V[0] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	E5511->V[1] = Do(F_uiOf, {V(A.journal_), E5511->V[0], Obj({{A.step_, FVal(3.)}, {A.path_, V(A.lost_)}, {A.full_, FVal(false)}})});
	FVal s_ = Do(F_journal, {Get(E5511->V[1], A.step_), Get(E5511->V[1], A.path_), Get(E5511->V[1], A.full_)});
	FVal all__ = (Add((Add((Add((T1 = Get(s_, A.stored_), Add(T1, Do(F_sum, {Send(Get(s_, A.wait_), A.map_, {Fn(F_fn_2779, E5511)})}))), Get(s_, A.out_))), Get(s_, A.moved_))), Get(s_, A.box_)));
	E5511->V[2] = Do(F_rec, {V(A.item_), (T2 = Get(r_, A.line_), IsNil(T2) ? FVal() : Get(T2, A.makes_))});
	FVal Heap_ = Fn(F_Heap_1, E5511);
	return Do(F_html, {Tpl(1244), Send(P->JR_, A.map_, {Fn(F_fn_2781, E5511)}), Heap_, Get(s_, A.stored_), (T3 = Get(s_, A.held_), Truthy(T3) ? V(A.held_) : T3), (Truthy(Get(s_, A.held_)) ? V(K[5818]) : V(K[5])), Heap_, Do(F_sum, {Send(Get(s_, A.wait_), A.map_, {Fn(F_fn_2783, E5511)})}), Heap_, Get(s_, A.out_), Heap_, (T4 = Get(s_, A.box_), Truthy(T4) ? T4 : Get(s_, A.moved_)), (Truthy(Get(s_, A.box_)) ? V(K[5819]) : V(K[5820])), (Truthy(Get(s_, A.box_)) ? V(A.pend_) : V(A.gone2_)), all__, P->Seg_, Get(E5511->V[1], A.path_), Fn(F_fn_2784, E5511), Arr({Arr({V(A.ok_), V(K[5821])}), Arr({V(A.lost_), V(K[5822])}), Arr({V(A.back_), V(K[5823])})}), Do(F_cx, {V(A.chip_), (T5 = Get(E5511->V[1], A.full_), Truthy(T5) ? V(A.on_) : T5)}), Fn(F_fn_2785, E5511), Get(s_, A.say_), Do(F_btn, {Obj({{A.icon_, V(A.back_)}, {A.kind_, V(A.sm_)}, {A.tip_, V(A.Back_)}, {A.disabled_, FVal(!Truthy(Get(E5511->V[1], A.step_)))}, {A.act_, Fn(F_act_183, E5511)}})}), Do(F_btn, {Obj({{A.icon_, V(A.arrow_)}, {A.label_, V(A.Next_)}, {A.kind_, V(A.sm_)}, {A.id_, V(K[5824])}, {A.disabled_, FVal((Ge(Get(E5511->V[1], A.step_), (LenN(P->JR_) - 1.))))}, {A.act_, Fn(F_act_184, E5511)}})})});
}

/* line 4287 */
static FVal F_fn_2786(const FCall& C)
{
	const FVal& v_ = C[0];
	return (IsNaN(Do(F_timeOf, {v_})) ? V(K[5829]) : Null);
}

/* line 4287 */
static FVal F_fn_2787(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Call(P0->V[0], {Do(F_timeOf, {v_})});
}

/* TimeNum, line 4287 */
FVal F_TimeNum(const FCall& C)
{
	FEnvPtr E5523 = NewEnv(nullptr, 1);
	const FVal Q1 = C[0];
	FVal value_ = Get(Q1, A.value_);
	E5523->V[0] = Get(Q1, A.set_);
	FVal label_ = Get(Q1, A.label_);
	return Do(F_html, {Tpl(1246), P->Text_, ((Is(Do(F_clock, {FVal((Mod(Num(value_), Num(P->DAY_))))}), K[5827]) && Truthy(value_)) ? V(K[5828]) : Do(F_clock, {value_})), label_, Fn(F_fn_2786, E5523), Fn(F_fn_2787, E5523)});
}

/* up, line 4289 */
static FVal F_up_25(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {P0->V[0], P0->V[1], l_, f_, (Truthy(m_) ? (Add(P0->V[1], m_)) : m_)});
}

/* act, line 4289 */
static FVal F_act_185(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.site_), P0->V[1], Obj({{A.pick_, Null}})});
}

/* line 4289 */
static FVal F_fn_2788(const FCall& C)
{
	const FVal& p_ = C[0];
	return Arr({Get(p_, A.id_), Get(p_, A.title_)});
}

/* line 4290 */
static FVal F_fn_2789(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), P0->V[3])));
}

/* line 4290 */
static FVal F_fn_2792(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.people_), P1->V[7]), A.face_, P0->V[0]);
	return FVal();
}

/* line 4290 */
static FVal F_fn_2791(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {V(K[5840]), Fn(F_fn_2792, P0)});
}

/* line 4290 */
static FVal F_fn_2790(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5531 = NewEnv(P0, 1);
	E5531->V[0] = C[0];
	return Do(F_html, {Tpl(1249), E5531->V[0], Do(F_cx, {V(A.facepick_), ((Same(Get(P0->V[8], A.face_), E5531->V[0])) ? V(A.on_) : FVal(false))}), Do(F_title, {E5531->V[0]}), Fn(F_fn_2791, E5531), P->Face_, E5531->V[0], FVal(24.)});
}

/* line 4291 */
static FVal F_fn_2794(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), Get(P0->V[0], A.place_))));
}

/* line 4291 */
static FVal F_fn_2796(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& q_ = C[0];
	Put(GetAt(Get(GetAt(Get(q_, A.people_), P2->V[7]), A.duties_), P1->V[1]), A.place_, P0->V[0]);
	return FVal();
}

/* line 4291 */
static FVal F_fn_2795(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5536 = NewEnv(P0, 1);
	E5536->V[0] = C[0];
	return Call(P1->V[5], {V(K[5844]), Fn(F_fn_2796, E5536)});
}

/* line 4291 */
static FVal F_fn_2798(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& q_ = C[0];
	FVal z_ = GetAt(Get(GetAt(Get(q_, A.people_), P2->V[7]), A.duties_), P1->V[1]);
	Put(z_, A.from_, FVal(JsMin({Num(P0->V[0]), (Num(Get(z_, A.to_)) - 5.)})));
	return FVal();
}

/* line 4291 */
static FVal F_fn_2797(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5538 = NewEnv(P0, 1);
	E5538->V[0] = C[0];
	return Call(P1->V[5], {V(K[5719]), Fn(F_fn_2798, E5538), Cat({V(A.df_), P1->V[7], V(K[31]), P0->V[1]})});
}

/* line 4291 */
static FVal F_fn_2800(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& q_ = C[0];
	FVal z_ = GetAt(Get(GetAt(Get(q_, A.people_), P2->V[7]), A.duties_), P1->V[1]);
	Put(z_, A.to_, FVal(JsMax({Num(P0->V[0]), Num((Add(Get(z_, A.from_), FVal(5.))))})));
	return FVal();
}

/* line 4291 */
static FVal F_fn_2799(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5540 = NewEnv(P0, 1);
	E5540->V[0] = C[0];
	return Call(P1->V[5], {V(K[5719]), Fn(F_fn_2800, E5540), Cat({V(A.dt_), P1->V[7], V(K[31]), P0->V[1]})});
}

/* line 4291 */
static FVal F_fn_2801(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	Send(Get(GetAt(Get(q_, A.people_), P1->V[7]), A.duties_), A.splice_, {P0->V[1], FVal(1.)});
	return FVal();
}

/* act, line 4291 */
static FVal F_act_186(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {V(K[5845]), Fn(F_fn_2801, P0)});
}

/* line 4291 */
static FVal F_fn_2793(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5534 = NewEnv(P0, 2);
	E5534->V[0] = C[0];
	E5534->V[1] = C[1];
	return Do(F_html, {Tpl(1250), E5534->V[1], Do(F_cx, {V(A.dutyrow_), ((Same(ToText(E5534->V[1]), P0->V[4])) ? V(A.on_) : FVal(false))}), Cat({V(K[2496]), GetAt(P->TINT_, Send(Get(P0->V[2], A.places_), A.findIndex_, {Fn(F_fn_2794, E5534)}))}), P->Pick_, Get(E5534->V[0], A.place_), P0->V[6], Fn(F_fn_2795, E5534), P->TimeNum_, Get(E5534->V[0], A.from_), Fn(F_fn_2797, E5534), P->TimeNum_, Get(E5534->V[0], A.to_), Fn(F_fn_2799, E5534), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2303])}, {A.tip_, V(A.Remove_)}, {A.act_, Fn(F_act_186, E5534)}})})});
}

/* line 4291 */
static FVal F_fn_2804(const FCall& C)
{
	const FVal& p_ = C[0];
	const FVal& z_ = C[1];
	return FVal((Num(Get(p_, A.from_)) - Num(Get(z_, A.from_))));
}

/* line 4291 */
static FVal F_fn_2805(const FCall& C)
{
	const FVal& p_ = C[0];
	const FVal& z_ = C[1];
	return FVal((Num(Get(p_, A.from_)) - Num(Get(z_, A.from_))));
}

/* line 4291 */
static FVal F_fn_2803(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& q_ = C[0];
	FVal l_ = Send(FArrB().Spread(Get(GetAt(Get(q_, A.people_), P0->V[7]), A.duties_)).End(), A.sort_, {Fn(F_fn_2804, P0)});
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
	Send(Get(GetAt(Get(q_, A.people_), P0->V[7]), A.duties_), A.sort_, {Fn(F_fn_2805, P0)});
	return FVal();
}

/* line 4291 */
static FVal F_fn_2802(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[5], {V(K[5846]), Fn(F_fn_2803, P0)});
}

/* line 4292 */
static FVal F_fn_2807(const FCall& C)
{
	const FVal& q_ = C[0];
	return Get(q_, A.weight_);
}

/* line 4292 */
static FVal F_fn_2808(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), Get(P0->V[0], A.place_))));
}

/* line 4292 */
static FVal F_fn_2810(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& q_ = C[0];
	Put(GetAt(Get(GetAt(Get(q_, A.people_), P2->V[7]), A.free_), P1->V[1]), A.place_, P0->V[0]);
	return FVal();
}

/* line 4292 */
static FVal F_fn_2809(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5554 = NewEnv(P0, 1);
	E5554->V[0] = C[0];
	return Call(P1->V[5], {V(K[5850]), Fn(F_fn_2810, E5554)});
}

/* line 4292 */
static FVal F_fn_2812(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& q_ = C[0];
	Put(GetAt(Get(GetAt(Get(q_, A.people_), P2->V[7]), A.free_), P1->V[1]), A.weight_, P0->V[0]);
	return FVal();
}

/* line 4292 */
static FVal F_fn_2811(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5556 = NewEnv(P0, 1);
	E5556->V[0] = C[0];
	return Call(P1->V[5], {V(K[5850]), Fn(F_fn_2812, E5556), Cat({V(A.fw_), P1->V[7], V(K[31]), P0->V[1]})});
}

/* line 4292 */
static FVal F_fn_2814(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& q_ = C[0];
	Put(GetAt(Get(GetAt(Get(q_, A.people_), P2->V[7]), A.free_), P1->V[1]), A.takes_, P0->V[0]);
	return FVal();
}

/* line 4292 */
static FVal F_fn_2813(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5558 = NewEnv(P0, 1);
	E5558->V[0] = C[0];
	return Call(P1->V[5], {V(K[5850]), Fn(F_fn_2814, E5558), Cat({V(A.ft_), P1->V[7], V(K[31]), P0->V[1]})});
}

/* line 4292 */
static FVal F_fn_2815(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	Send(Get(GetAt(Get(q_, A.people_), P1->V[7]), A.free_), A.splice_, {P0->V[1], FVal(1.)});
	return FVal();
}

/* act, line 4292 */
static FVal F_act_187(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {V(K[5851]), Fn(F_fn_2815, P0)});
}

/* line 4292 */
static FVal F_fn_2806(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5551 = NewEnv(P0, 2);
	E5551->V[0] = C[0];
	E5551->V[1] = C[1];
	FVal tot_ = Do(F_sum, {Send(Get(P0->V[8], A.free_), A.map_, {Fn(F_fn_2807, E5551)})});
	return Do(F_html, {Tpl(1251), E5551->V[1], Cat({V(K[2496]), GetAt(P->TINT_, Send(Get(P0->V[2], A.places_), A.findIndex_, {Fn(F_fn_2808, E5551)}))}), P->Pick_, Get(E5551->V[0], A.place_), P0->V[6], Fn(F_fn_2809, E5551), P->Num_, Get(E5551->V[0], A.weight_), FVal(0.), Fn(F_fn_2811, E5551), P->Num_, Get(E5551->V[0], A.takes_), FVal(5.), FVal(5.), Fn(F_fn_2813, E5551), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2303])}, {A.tip_, V(A.Remove_)}, {A.act_, Fn(F_act_187, E5551)}})})});
}

/* line 4292 */
static FVal F_fn_2817(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	Send(Get(GetAt(Get(q_, A.people_), P0->V[7]), A.free_), A.push_, {Obj({{A.place_, Get(GetAt(Get(q_, A.places_), 0.), A.id_)}, {A.weight_, FVal(1.)}, {A.takes_, FVal(60.)}})});
	return FVal();
}

/* line 4292 */
static FVal F_fn_2816(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[5], {V(K[5852]), Fn(F_fn_2817, P0)});
}

/* line 4292 */
static FVal F_fn_2819(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.people_), A.splice_, {P0->V[7], FVal(1.)});
	return FVal();
}

/* line 4292 */
static FVal F_fn_2818(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[5], {V(K[5853]), Fn(F_fn_2819, P0)});
	Do(F_setUi, {V(A.site_), P0->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 4293 */
static FVal F_fn_2820(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), P0->V[3])));
}

/* line 4293 */
static FVal F_fn_2822(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.places_), P1->V[9]), A.art_, P0->V[0]);
	return FVal();
}

/* line 4293 */
static FVal F_fn_2821(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5567 = NewEnv(P0, 1);
	E5567->V[0] = C[0];
	return Call(P0->V[5], {V(K[5860]), Fn(F_fn_2822, E5567)});
}

/* line 4293 */
static FVal F_fn_2824(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.places_), P1->V[9]), A.opens_, P0->V[0]);
	return FVal();
}

/* line 4293 */
static FVal F_fn_2823(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5569 = NewEnv(P0, 1);
	E5569->V[0] = C[0];
	return Call(P0->V[5], {V(K[5861]), Fn(F_fn_2824, E5569), (Add(V(A.op_), P0->V[9]))});
}

/* line 4293 */
static FVal F_fn_2826(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.places_), P1->V[9]), A.closes_, P0->V[0]);
	return FVal();
}

/* line 4293 */
static FVal F_fn_2825(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5571 = NewEnv(P0, 1);
	E5571->V[0] = C[0];
	return Call(P0->V[5], {V(K[5862]), Fn(F_fn_2826, E5571), (Add(V(A.cl_), P0->V[9]))});
}

/* line 4293 */
static FVal F_fn_2829(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((!Same(Get(z_, A.place_), Get(P0->V[10], A.id_))));
}

/* line 4293 */
static FVal F_fn_2830(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((!Same(Get(z_, A.place_), Get(P0->V[10], A.id_))));
}

/* line 4293 */
static FVal F_fn_2828(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.places_), A.splice_, {P0->V[9], FVal(1.)});
	for (FIter Q1(Get(d_, A.people_)); Q1.Next();)
	{
		FVal q_ = Q1.Value;
		Put(q_, A.duties_, Send(Get(q_, A.duties_), A.filter_, {Fn(F_fn_2829, P0)}));
		Put(q_, A.free_, Send(Get(q_, A.free_), A.filter_, {Fn(F_fn_2830, P0)}));
	}
	return FVal();
}

/* line 4293 */
static FVal F_fn_2827(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[5], {V(K[5173]), Fn(F_fn_2828, P0)});
	Do(F_setUi, {V(A.site_), P0->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 4294 */
static FVal F_fn_2831(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((Same(Get(z_, A.id_), (Add(V(A.person__), P0->V[0])))));
}

/* line 4294 */
static FVal F_fn_2832(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.people_), A.push_, {Obj({{A.id_, (Add(V(A.person__), P0->V[0]))}, {A.title_, V(K[5864])}, {A.face_, GetAt(Arr({V(A.hale_), V(A.pell_), V(A.osk_), V(A.wren_)}), (Mod(Num(P0->V[0]), 4.)))}, {A.job_, V(A.Helper_)}, {A.wage_, FVal(5.)}, {A.duties_, Arr({Obj({{A.place_, Get(GetAt(Get(d_, A.places_), 0.), A.id_)}, {A.from_, FVal(0.)}, {A.to_, FVal(420.)}}), Obj({{A.place_, Get(GetAt(Get(d_, A.places_), 0.), A.id_)}, {A.from_, FVal(1320.)}, {A.to_, FVal(1440.)}})})}, {A.free_, Arr({Obj({{A.place_, Get(GetAt(Get(d_, A.places_), (LenN(Get(d_, A.places_)) - 1.)), A.id_)}, {A.weight_, FVal(1.)}, {A.takes_, FVal(60.)}})})}})});
	return FVal();
}

/* addP, line 4294 */
static FVal F_addP_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5579 = NewEnv(P0, 1);
	E5579->V[0] = FVal(1.);
	while (Truthy(Send(Get(P0->V[2], A.people_), A.some_, {Fn(F_fn_2831, E5579)})))
	{
		Step(E5579->V[0], 1, false);
	}
	Call(P0->V[5], {V(K[5863]), Fn(F_fn_2832, E5579)});
	Do(F_setUi, {V(A.site_), P0->V[1], Obj({{A.pick_, (Add(V(K[5865]), E5579->V[0]))}})});
	return FVal();
}

/* line 4294 */
static FVal F_fn_2833(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((Same(Get(z_, A.id_), (Add(V(A.place__), P0->V[0])))));
}

/* line 4294 */
static FVal F_fn_2834(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.places_), A.push_, {Obj({{A.id_, (Add(V(A.place__), P0->V[0]))}, {A.title_, V(K[5212])}, {A.art_, V(A.box_)}, {A.room_, FVal(2.)}, {A.x_, FVal(52.)}, {A.y_, FVal(36.)}})});
	return FVal();
}

/* addS, line 4294 */
static FVal F_addS_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5582 = NewEnv(P0, 1);
	E5582->V[0] = FVal(1.);
	while (Truthy(Send(Get(P0->V[2], A.places_), A.some_, {Fn(F_fn_2833, E5582)})))
	{
		Step(E5582->V[0], 1, false);
	}
	Call(P0->V[5], {V(K[5211]), Fn(F_fn_2834, E5582)});
	Do(F_setUi, {V(A.site_), P0->V[1], Obj({{A.pick_, (Add(V(K[5866]), E5582->V[0]))}})});
	return FVal();
}

/* line 4295 */
static FVal F_fn_2836(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.site_), P1->V[1], Obj({{A.pick_, (Add(V(K[4657]), Get(P0->V[0], A.id_)))}})});
}

/* line 4295 */
static FVal F_fn_2835(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5585 = NewEnv(P0, 1);
	E5585->V[0] = C[0];
	return Do(F_html, {Tpl(1256), Get(E5585->V[0], A.id_), Fn(F_fn_2836, E5585), P->Face_, Get(E5585->V[0], A.face_), FVal(22.), Get(E5585->V[0], A.title_), Get(E5585->V[0], A.job_)});
}

/* line 4295 */
static FVal F_fn_2838(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.site_), P1->V[1], Obj({{A.pick_, (Add(V(K[5253]), Get(P0->V[0], A.id_)))}})});
}

/* line 4295 */
static FVal F_fn_2837(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5587 = NewEnv(P0, 1);
	E5587->V[0] = C[0];
	return Do(F_html, {Tpl(1257), Get(E5587->V[0], A.id_), Fn(F_fn_2838, E5587), P->Art_, Get(E5587->V[0], A.art_), FVal(20.), Get(E5587->V[0], A.title_), Get(E5587->V[0], A.room_)});
}

/* SiInspect, line 4288 */
FVal F_SiInspect(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E5526 = NewEnv(nullptr, 11);
	const FVal Q1 = C[0];
	E5526->V[0] = Get(Q1, A.kind_);
	E5526->V[1] = Get(Q1, A.id_);
	E5526->V[2] = Get(Q1, A.r_);
	FVal u_ = Do(F_siUi, {E5526->V[1]});
	const FVal Q2 = Send((T1 = Get(u_, A.pick_), Truthy(T1) ? T1 : V(K[5])), A.split_, {V(K[31])});
	const FVal Q3 = AsList(Q2);
	FVal k_ = ItemAt(Q3, 0);
	E5526->V[3] = ItemAt(Q3, 1);
	E5526->V[4] = ItemAt(Q3, 2);
	E5526->V[5] = Fn(F_up_25, E5526);
	FVal back_ = Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[5830])}, {A.act_, Fn(F_act_185, E5526)}})});
	E5526->V[6] = Send(Get(E5526->V[2], A.places_), A.map_, {Fn(F_fn_2788, E5526)});
	E5526->V[7] = Send(Get(E5526->V[2], A.people_), A.findIndex_, {Fn(F_fn_2789, E5526)});
	E5526->V[8] = (Is(k_, A.a_) ? GetAt(Get(E5526->V[2], A.people_), E5526->V[7]) : FVal(false));
	if (Truthy(E5526->V[8]))
	{
		return Do(F_html, {Tpl(1247), P->InspHead_, Do(F_html, {Tpl(1248), P->Face_, Get(E5526->V[8], A.face_), FVal(26.)}), Get(E5526->V[8], A.title_), Get(E5526->V[8], A.job_), back_, P->Section_, P->TextF_, E5526->V[0], E5526->V[1], Cat({V(K[1867]), E5526->V[7], V(K[2684])}), P->TextF_, E5526->V[0], E5526->V[1], Cat({V(K[1867]), E5526->V[7], V(K[5839])}), P->Field_, Send(Arr({V(A.ellis_), V(A.ivo_), V(A.tam_), V(A.mira_), V(A.hale_), V(A.pell_), V(A.osk_), V(A.wren_)}), A.map_, {Fn(F_fn_2790, E5526)}), P->Field_, P->NumF_, E5526->V[0], E5526->V[1], Cat({V(K[1867]), E5526->V[7], V(K[5841])}), FVal(0.), P->Section_, P->Section_, FVal(LenN(Get(E5526->V[8], A.duties_))), Send(Get(E5526->V[8], A.duties_), A.map_, {Fn(F_fn_2793, E5526)}), Fn(F_fn_2802, E5526), Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, P->Section_, Send(Get(E5526->V[8], A.free_), A.map_, {Fn(F_fn_2806, E5526)}), Fn(F_fn_2816, E5526), Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, Fn(F_fn_2818, E5526), Do(F_icon, {V(A.trash_)})});
	}
	E5526->V[9] = Send(Get(E5526->V[2], A.places_), A.findIndex_, {Fn(F_fn_2820, E5526)});
	E5526->V[10] = (Is(k_, A.p_) ? GetAt(Get(E5526->V[2], A.places_), E5526->V[9]) : FVal(false));
	if (Truthy(E5526->V[10]))
	{
		return Do(F_html, {Tpl(1252), P->InspHead_, Do(F_html, {Tpl(1253), P->Art_, Get(E5526->V[10], A.art_), FVal(26.)}), Get(E5526->V[10], A.title_), back_, P->Section_, P->TextF_, E5526->V[0], E5526->V[1], Cat({V(K[1723]), E5526->V[9], V(K[2684])}), P->Field_, P->ArtPick_, Get(E5526->V[10], A.art_), Fn(F_fn_2821, E5526), P->Field_, P->NumF_, E5526->V[0], E5526->V[1], Cat({V(K[1723]), E5526->V[9], V(K[1875])}), FVal(1.), FVal(99.), P->Field_, P->TimeNum_, (T2 = Get(E5526->V[10], A.opens_), Truthy(T2) ? T2 : FVal(0.)), Fn(F_fn_2823, E5526), P->TimeNum_, (T3 = Get(E5526->V[10], A.closes_), IsNil(T3) ? P->DAY_ : T3), Fn(F_fn_2825, E5526), P->Field_, P->Section_, FVal((LenN(Get(E5526->V[2], A.places_)) < 2.)), Fn(F_fn_2827, E5526), Do(F_icon, {V(A.trash_)})});
	}
	FVal addP_ = Fn(F_addP_1, E5526);
	FVal addS_ = Fn(F_addS_1, E5526);
	return Do(F_html, {Tpl(1254), P->InspHead_, Do(F_html, {Tpl(1255), P->RecArt_, E5526->V[0], E5526->V[2], FVal(26.)}), Get(E5526->V[2], A.title_), Send(Get(P->KINDS_, A.site_), A.line_, {E5526->V[2]}), P->Section_, P->TextF_, E5526->V[0], E5526->V[1], FVal(2.), P->NumF_, E5526->V[0], E5526->V[1], FVal(0.), FVal(0.05), P->Section_, P->Section_, P->RefF_, E5526->V[0], E5526->V[1], P->PickF_, E5526->V[0], E5526->V[1], E5526->V[6], P->NumF_, E5526->V[0], E5526->V[1], FVal(1.), P->NumF_, E5526->V[0], E5526->V[1], FVal(1.), P->Section_, P->Section_, FVal(LenN(Get(E5526->V[2], A.people_))), Send(Get(E5526->V[2], A.people_), A.map_, {Fn(F_fn_2835, E5526)}), addP_, Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, P->Section_, FVal(LenN(Get(E5526->V[2], A.places_))), Send(Get(E5526->V[2], A.places_), A.map_, {Fn(F_fn_2837, E5526)}), addS_, Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, P->UsesSect_, E5526->V[0], E5526->V[1]});
}

/* siUi, line 4203 */
FVal F_siUi(const FCall& C)
{
	const FVal& id_ = C[0];
	return Do(F_uiOf, {V(A.site_), id_, Obj({{A.pick_, Null}, {A.at_, FVal(((11. * 60.) + 5.))}, {A.seed_, FVal(5.)}, {A.shut_, NewObj()}, {A.play_, FVal(false)}})});
}

/* openHours, line 4205 */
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

/* timeOf, line 4286 */
FVal F_timeOf(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& t_ = C[0];
	FVal m_ = (T1 = Rx(77), Send(T1, A.exec_, {Send(t_, A.trim_, {})}));
	return (((Truthy(m_) && (Num(GetAt(m_, 1.)) <= 24.)) && (Num((T2 = GetAt(m_, 2.), Truthy(T2) ? T2 : FVal(0.))) < 60.)) ? Do(F_clamp, {FVal(((Num(GetAt(m_, 1.)) * 60.) + Num((T3 = GetAt(m_, 2.), Truthy(T3) ? T3 : FVal(0.))))), FVal(0.), P->DAY_}) : FVal(NotANumber));
}

/* dock, line 4297 */
static FVal F_dock_11(const FCall& C)
{
	return Arr({Arr({V(A.why_), V(K[5891]), V(A.help_), P->WhyTab_}), Arr({V(A.away_), V(K[5892]), V(A.moon_), P->AwayTab_}), Arr({V(A.stock_), V(K[5893]), V(A.box_), P->JournalTab_})});
}

/* keys, line 4297 */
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

/* reveal, line 4297 */
static FVal F_reveal_8(const FCall& C)
{
	FVal T1;
	const FVal& p_ = C[0];
	FVal m_ = Send(Rx(78), A.exec_, {Get(p_, A.path_)});
	FVal r_ = Do(F_rec, {V(A.site_), Get(p_, A.id_)});
	if ((Truthy(m_) && Truthy(r_)))
	{
		Do(F_setUi, {V(A.site_), Get(p_, A.id_), Obj({{A.pick_, (Add((Is(GetAt(m_, 1.), A.people_) ? V(K[4657]) : V(K[5253])), (T1 = GetAt(GetAt(r_, GetAt(m_, 1.)), GetAt(m_, 2.)), IsNil(T1) ? FVal() : Get(T1, A.id_))))}})});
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
		P->TINT_ = Arr({V(K[1752]), V(K[1662]), V(K[5881]), V(K[5882]), V(K[5883]), V(K[1782]), V(K[1667]), V(K[1669])});
		P->siUi_ = Fn(F_siUi, nullptr);
		P->openHours_ = Fn(F_openHours, nullptr);
		P->GROUND_ = Cat({V(K[5884])});
		P->JR_ = Arr({Arr({V(A.start_), V(K[5885])}), Arr({V(A.make_), V(K[5886])}), Arr({V(A.ask_), V(K[5887])}), Arr({V(A.more_), V(K[5888])}), Arr({V(A.answer_), V(K[5889])}), Arr({V(A.settle_), V(A.Checked_)}), Arr({V(A.pickup_), V(K[5890])})});
		P->timeOf_ = Fn(F_timeOf, nullptr);
		Do(F_studio, {V(A.simulation_), Obj({{A.Stage_, P->SiStage_}, {A.Inspect_, P->SiInspect_}, {A.dockH_, FVal(232.)}, {A.dock_, Fn(F_dock_11, nullptr)}, {A.keys_, Fn(F_keys_6, nullptr)}, {A.reveal_, Fn(F_reveal_8, nullptr)}})});
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
