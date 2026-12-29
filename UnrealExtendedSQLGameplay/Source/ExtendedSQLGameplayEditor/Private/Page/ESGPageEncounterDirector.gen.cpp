// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* goal, line 3969 */
static FVal F_goal_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	double D1 = 0;
	const FVal& t_ = C[0];
	return FVal(((Ge(t_, Get(P0->V[0], A.seconds_))) ? 0. : (D1 = ((Num(Get(P0->V[0], A.base_)) * Num(P0->V[4])) * (1. + (0.35 * (Num(P0->V[1]) - 1.)))), D1 * Num(Do(F_curveAt, {Get(P0->V[0], A.intensity_), t_})))));
}

/* line 3969 */
static FVal F_fn_2325(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal(((Ge(P0->V[0], Get(e_, A.a_))) && (Lt(P0->V[0], Get(e_, A.c_)))));
}

/* at, line 3969 */
static FVal F_at_6(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4798 = NewEnv(P0, 1);
	E4798->V[0] = C[0];
	return Send(P0->V[2], A.filter_, {Fn(F_fn_2325, E4798)});
}

/* line 3969 */
static FVal F_fn_2326(const FCall& C)
{
	const FVal& e_ = C[0];
	return Get(Get(e_, A.p_), A.cost_);
}

/* cost, line 3969 */
static FVal F_cost_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return Do(F_sum, {Send(Call(P0->V[5], {t_}), A.map_, {Fn(F_fn_2326, P0)})});
}

/* line 3973 */
static FVal F_fn_2328(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((Same(Get(Get(e_, A.p_), A.id_), Get(P0->V[0], A.id_))));
}

/* line 3973 */
static FVal F_fn_2327(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FEnvPtr E4806 = NewEnv(P0, 1);
	E4806->V[0] = C[0];
	return FVal(((((!Truthy(Get(E4806->V[0], A.from_)) || (Ge(P0->V[0], Get(E4806->V[0], A.from_)))) && (!Truthy(Get(E4806->V[0], A.most_)) || (Lt(LenN(Send(Call(P3->V[5], {P2->V[0]}), A.filter_, {Fn(F_fn_2328, E4806)})), Get(E4806->V[0], A.most_))))) && (Le((Add(P1->V[0], Get(E4806->V[0], A.cost_))), Get(Get(P3->V[0], A.limits_), A.load_)))) && (Lt(LenN(Call(P3->V[5], {P2->V[0]})), Get(Get(P3->V[0], A.limits_), A.heads_)))));
}

/* line 3973 */
static FVal F_fn_2330(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((Same(Get(Get(e_, A.p_), A.id_), Get(P0->V[0], A.id_))));
}

/* line 3973 */
static FVal F_fn_2329(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	double D1 = 0;
	FEnvPtr E4808 = NewEnv(P0, 1);
	E4808->V[0] = C[0];
	return FVal((D1 = Num(Get(E4808->V[0], A.weight_)), D1 / (FMath::Pow((1. + LenN(Send(Call(P3->V[5], {P2->V[0]}), A.filter_, {Fn(F_fn_2330, E4808)}))), 2.))));
}

/* line 3974 */
static FVal F_fn_2331(const FCall& C)
{
	const FVal& p_ = C[0];
	return Get(p_, A.cost_);
}

/* line 3974 */
static FVal F_fn_2332(const FCall& C)
{
	FVal T1;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return (T1 = FVal((Num(Get(b_, A.score_)) - Num(Get(a_, A.score_)))), Truthy(T1) ? T1 : FVal(((Lt(Get(a_, A.id_), Get(b_, A.id_))) ? (-1.) : 1.)));
}

/* line 3974 */
static FVal F_fn_2333(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FEnv* const P4 = P3->Up;
	const FVal& s_ = C[0];
	FVal why_ = Do(F_siteWhy, {P4->V[0], s_, Get(P4->V[0], A.people_), P4->V[3], P3->V[0]});
	if (Truthy(why_))
	{
		Send(P0->V[0], A.push_, {Arr({Get(s_, A.id_), why_})});
	}
	return FVal(!Truthy(why_));
}

/* line 3977 */
static FVal F_fn_2334(const FCall& C)
{
	const FVal& e_ = C[0];
	return Get(e_, A.c_);
}

/* line 3978 */
static FVal F_fn_2335(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return FVal((Le(Get(GetAt(l_, (LenN(l_) - 1.)), A.c_), Get(P0->V[0], A.a_))));
}

/* simDirector, line 3967 */
FVal F_simDirector(const FCall& C)
{
	FVal T1;
	double D1 = 0;
	FEnvPtr E4796 = NewEnv(nullptr, 6);
	E4796->V[0] = C[0];
	const FVal Q1 = C[1];
	FVal seed_ = Get(Q1, A.seed_);
	if (IsUndef(seed_)) seed_ = FVal(7.);
	E4796->V[1] = Get(Q1, A.party_);
	if (IsUndef(E4796->V[1])) E4796->V[1] = FVal(1.);
	FVal diff_ = Get(Q1, A.diff_);
	if (IsUndef(diff_)) diff_ = V(A.normal_);
	FVal rng_ = Do(F_stream, {seed_});
	E4796->V[2] = NewArr();
	E4796->V[3] = NewObj();
	FVal log_ = NewArr();
	FVal load_ = Arr({Arr({FVal(0.), FVal(0.)})});
	FVal target_ = NewArr();
	FVal cap_ = NewArr();
	E4796->V[4] = GetAt(GetAt(P->DIFF_, diff_), 1.);
	double step_ = 0.5;
	FVal next_ = FVal(0.);
	double n_ = 0.;
	FVal goal_ = Fn(F_goal_1, E4796);
	E4796->V[5] = Fn(F_at_6, E4796);
	FVal cost_ = Fn(F_cost_1, E4796);
	{
		FEnvPtr E4802 = NewEnv(E4796, 1);
		E4802->V[0] = FVal(0.);
		for (; (Le(E4802->V[0], (Add(Get(E4796->V[0], A.seconds_), FVal(1e-09))))); E4802 = CopyEnv(E4802), void((E4802->V[0] = Do(F_tidy, {(Add(E4802->V[0], FVal(step_)))}))))
		{
			Send(target_, A.push_, {Arr({E4802->V[0], FVal(JsMin({Num(Call(goal_, {E4802->V[0]})), Num(Get(Get(E4796->V[0], A.limits_), A.load_))}))})});
			if ((Ge(E4802->V[0], next_)))
			{
				FEnvPtr E4804 = NewEnv(E4802, 1);
				(next_ = Do(F_tidy, {(Add(E4802->V[0], FVal((Num(Get(E4796->V[0], A.refill_)) / Num(E4796->V[4])))))}));
				E4804->V[0] = Call(cost_, {E4802->V[0]});
				if ((Lt(E4804->V[0], Call(goal_, {E4802->V[0]}))))
				{
					FEnvPtr E4805 = NewEnv(E4804, 1);
					E4805->V[0] = Do(F_curveAt, {Get(E4796->V[0], A.intensity_), E4802->V[0]});
					FVal ok_ = Send(Get(E4796->V[0], A.pool_), A.filter_, {Fn(F_fn_2327, E4805)});
					FVal w_ = Send(ok_, A.map_, {Fn(F_fn_2329, E4805)});
					FVal tot_ = Do(F_sum, {w_});
					if (!Truthy(LenN(ok_)))
					{
						Send(log_, A.push_, {Obj({{A.t_, E4802->V[0]}, {A.no_, ((Gt((Add(E4804->V[0], FVal(JsMinOf(FArrB().Spread(Send(Get(E4796->V[0], A.pool_), A.map_, {Fn(F_fn_2331, E4805)})).List())))), Get(Get(E4796->V[0], A.limits_), A.load_))) ? V(K[5047]) : V(K[5048]))}})});
					}
					else
					{
						FEnvPtr E4811 = NewEnv(E4805, 1);
						double u_ = (Num(Call(rng_, {})) * Num(tot_));
						FVal p_ = GetAt(ok_, (LenN(ok_) - 1.));
						{
							double i_ = 0.;
							for (; (i_ < LenN(ok_)); void((i_++)))
							{
								(u_ -= Num(GetAt(w_, i_)));
								if ((u_ < 0.))
								{
									(p_ = GetAt(ok_, i_));
									break;
								}
							}
						}
						FVal sites_ = Send(FArrB().Spread(Get(E4796->V[0], A.sites_)).End(), A.sort_, {Fn(F_fn_2332, E4811)});
						E4811->V[0] = NewArr();
						FVal site_ = Send(sites_, A.find_, {Fn(F_fn_2333, E4811)});
						if (!Truthy(site_))
						{
							Send(log_, A.push_, {Obj({{A.t_, E4802->V[0]}, {A.no_, Cat({V(K[5049]), Send(Get(p_, A.title_), A.toLowerCase_, {})})}, {A.rej_, E4811->V[0]}})});
						}
						else
						{
							Put(E4796->V[3], Get(site_, A.id_), E4802->V[0]);
							FVal b_ = Do(F_tidy, {(Add(E4802->V[0], Get(E4796->V[0], A.warn_)))});
							double stays_ = (D1 = Num(Get(p_, A.stays_)), D1 * (0.75 + (Num(Call(rng_, {})) * 0.5)));
							FVal e_ = Obj({{A.id_, FVal((++n_))}, {A.p_, p_}, {A.site_, site_}, {A.a_, E4802->V[0]}, {A.b_, b_}, {A.c_, ((Lt(b_, Get(E4796->V[0], A.seconds_))) ? Do(F_tidy, {(Add(b_, FVal(stays_)))}) : Get(E4796->V[0], A.seconds_))}, {A.rej_, E4811->V[0]}, {A.aim_, (T1 = Get(E4796->V[0], A.people_), GetAt(T1, FMath::FloorToDouble((Num(Call(rng_, {})) * LenN(Get(E4796->V[0], A.people_))))))}, {A.w_, GetAt(w_, Send(ok_, A.indexOf_, {p_}))}, {A.L_, E4804->V[0]}});
							Send(E4796->V[2], A.push_, {e_});
							Send(log_, A.push_, {Obj({{A.t_, E4802->V[0]}, {A.e_, e_}})});
						}
					}
				}
			}
			Send(load_, A.push_, {Arr({E4802->V[0], Call(cost_, {E4802->V[0]})})});
		}
	}
	double to_ = JsMaxOf(FArrB().Add(Get(E4796->V[0], A.seconds_)).Spread(Send(E4796->V[2], A.map_, {Fn(F_fn_2334, E4796)})).List());
	{
		FVal t_ = Get(E4796->V[0], A.seconds_);
		for (; (Lt(t_, to_)); )
		{
			(t_ = FVal(JsMin({to_, Num(Do(F_tidy, {(Add(t_, FVal(step_)))}))})));
			Send(load_, A.push_, {Arr({t_, Call(cost_, {t_})})});
		}
	}
	FVal lanes_ = NewArr();
	for (FIter Q2(E4796->V[2]); Q2.Next();)
	{
		FEnvPtr E4821 = NewEnv(E4796, 1);
		E4821->V[0] = Q2.Value;
		FVal i_ = Send(lanes_, A.findIndex_, {Fn(F_fn_2335, E4821)});
		if ((Lt(i_, 0.)))
		{
			(i_ = FVal((Num(Send(lanes_, A.push_, {NewArr()})) - 1.)));
		}
		Send(GetAt(lanes_, i_), A.push_, {E4821->V[0]});
	}
	return Obj({{A.ents_, E4796->V[2]}, {A.log_, log_}, {A.load_, load_}, {A.target_, target_}, {A.lanes_, lanes_}, {A.goal_, goal_}, {A.at_, E4796->V[5]}, {A.cost_, cost_}, {A.to_, FVal(to_)}});
}

/* up, line 3984 */
static FVal F_up_17(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.director_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* snap, line 3984 */
static FVal F_snap_1(const FCall& C)
{
	const FVal& v_ = C[0];
	return FVal((JsRound((Num(v_) * 5.)) / 5.));
}

/* line 3984 */
static FVal F_fn_2336(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal(((Ge(P0->V[3], Get(e_, A.a_))) && (Lt(P0->V[3], Get(e_, A.c_)))));
}

/* move, line 3985 */
static FVal F_move_24(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return Call(P0->V[0], {FVal((Num(Get(m_, A.dx_)) * Num(P0->V[1]))), FVal((Num(Get(m_, A.dy_)) * Num(P0->V[1])))});
}

/* mv, line 3985 */
static FVal F_mv_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4829 = NewEnv(P0, 2);
	const FVal& e_ = C[0];
	E4829->V[0] = C[1];
	const FVal& t_ = C[2];
	Send(e_, A.stopPropagation_, {});
	FVal g_ = Get(Get(e_, A.currentTarget_), A.ownerSVGElement_);
	FVal q_ = Send(g_, A.getBoundingClientRect_, {});
	E4829->V[1] = FVal((25. / Num(Get(q_, A.width_))));
	Do(F_drag, {e_, Obj({{A.threshold_, FVal(2.)}, {A.cursor_, (Truthy(t_) ? t_ : V(A.move_))}, {A.move_, Fn(F_move_24, E4829)}})});
	return FVal();
}

/* line 3986 */
static FVal F_fn_2337(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.pick_, Null}})});
}

/* line 3987 */
static FVal F_fn_2341(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2;
	const FVal& d_ = C[0];
	(T1 = GetAt(Get(d_, A.zones_), P1->V[1]), Put(T1, A.x_, Call(P2->V[6], {Do(F_clamp, {(Add(Get(P1->V[0], A.x_), P0->V[0])), FVal(0.), FVal((25. - Num(Get(P1->V[0], A.w_))))})})));
	(T2 = GetAt(Get(d_, A.zones_), P1->V[1]), Put(T2, A.y_, Call(P2->V[6], {Do(F_clamp, {(Add(Get(P1->V[0], A.y_), P0->V[1])), FVal(0.), FVal((14.5 - Num(Get(P1->V[0], A.h_))))})})));
	return FVal();
}

/* line 3987 */
static FVal F_fn_2340(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4834 = NewEnv(P0, 2);
	E4834->V[0] = C[0];
	E4834->V[1] = C[1];
	return Call(P1->V[5], {V(K[5059]), Fn(F_fn_2341, E4834), (Add(V(A.z_), P0->V[1]))});
}

/* line 3987 */
static FVal F_fn_2339(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	Do(F_setUi, {V(A.director_), P1->V[0], Obj({{A.pick_, (Add(V(K[5058]), Get(P0->V[0], A.id_)))}})});
	Call(P1->V[8], {e_, Fn(F_fn_2340, P0)});
	return FVal();
}

/* line 3987 */
static FVal F_fn_2344(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2;
	const FVal& d_ = C[0];
	(T1 = GetAt(Get(d_, A.zones_), P1->V[1]), Put(T1, A.w_, Call(P2->V[6], {Do(F_clamp, {(Add(Get(P1->V[0], A.w_), P0->V[0])), FVal(1.), FVal((25. - Num(Get(P1->V[0], A.x_))))})})));
	(T2 = GetAt(Get(d_, A.zones_), P1->V[1]), Put(T2, A.h_, Call(P2->V[6], {Do(F_clamp, {(Add(Get(P1->V[0], A.h_), P0->V[1])), FVal(1.), FVal((14.5 - Num(Get(P1->V[0], A.y_))))})})));
	return FVal();
}

/* line 3987 */
static FVal F_fn_2343(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4837 = NewEnv(P0, 2);
	E4837->V[0] = C[0];
	E4837->V[1] = C[1];
	return Call(P1->V[5], {V(K[5060]), Fn(F_fn_2344, E4837), (Add(V(A.zs_), P0->V[1]))});
}

/* line 3987 */
static FVal F_fn_2342(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Call(P1->V[8], {e_, Fn(F_fn_2343, P0), V(K[2927])});
}

/* line 3987 */
static FVal F_fn_2338(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4832 = NewEnv(P0, 2);
	E4832->V[0] = C[0];
	E4832->V[1] = C[1];
	return Do(F_html, {Tpl(1056), Get(E4832->V[0], A.id_), Do(F_cx, {V(A.zone_), Get(E4832->V[0], A.kind_), ((Same(Get(P0->V[4], A.pick_), (Add(V(K[5058]), Get(E4832->V[0], A.id_))))) ? V(A.on_) : FVal(false))}), Fn(F_fn_2339, E4832), Get(E4832->V[0], A.x_), Get(E4832->V[0], A.y_), Get(E4832->V[0], A.w_), Get(E4832->V[0], A.h_), FVal((Num((Add(Get(E4832->V[0], A.x_), Get(E4832->V[0], A.w_)))) - 0.5)), FVal((Num((Add(Get(E4832->V[0], A.y_), Get(E4832->V[0], A.h_)))) - 0.5)), Fn(F_fn_2342, E4832)});
}

/* line 3988 */
static FVal F_fn_2345(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1057), (Add(V(A.s_), i_)), Get(p_, A.x_), Get(p_, A.y_), Get(P0->V[1], A.safe_)});
}

/* line 3989 */
static FVal F_fn_2346(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	double D1 = 0;
	const FVal& e_ = C[0];
	FVal g_ = FVal((Ge(P0->V[3], Get(e_, A.b_))));
	double f_ = (Num(Do(F_clamp, {FVal((D1 = (Num(P0->V[3]) - Num(Get(e_, A.b_))), D1 / JsMax({4., ((Num(Get(e_, A.c_)) - Num(Get(e_, A.b_))) * 0.6)}))), FVal(0.), FVal(1.)})) * 0.8);
	FVal x_ = (T1 = (Add(Get(Get(e_, A.site_), A.x_), FVal(((Num(Get(Get(e_, A.aim_), A.x_)) - Num(Get(Get(e_, A.site_), A.x_))) * f_)))), Add(T1, FVal(((FMath::Sin((Num(Get(e_, A.id_)) * 7.)) * 0.8) * f_))));
	FVal y_ = (T2 = (Add(Get(Get(e_, A.site_), A.y_), FVal(((Num(Get(Get(e_, A.aim_), A.y_)) - Num(Get(Get(e_, A.site_), A.y_))) * f_)))), Add(T2, FVal(((FMath::Cos((Num(Get(e_, A.id_)) * 5.)) * 0.8) * f_))));
	return Do(F_html, {Tpl(1058), (Add(V(A.e_), Get(e_, A.id_))), (Truthy(g_) ? Do(F_html, {Tpl(1059), Get(Get(e_, A.site_), A.x_), Get(Get(e_, A.site_), A.y_), x_, y_}) : g_), (Truthy(g_) ? x_ : Get(Get(e_, A.site_), A.x_)), (Truthy(g_) ? y_ : Get(Get(e_, A.site_), A.y_)), FVal((Truthy(g_) ? 0.5 : (0.5 + ((Num(P0->V[3]) - Num(Get(e_, A.a_))) * 0.6)))), (Truthy(g_) ? V(K[5065]) : V(A.none_)), (Truthy(g_) ? V(K[5066]) : V(K[5067])), (Truthy(g_) ? Do(F_html, {Tpl(1060), x_, (Add(y_, FVal(0.2))), GetAt(Get(Get(e_, A.p_), A.title_), 0.)}) : g_)});
}

/* line 3990 */
static FVal F_fn_2348(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return FVal(((Same(Get(Get(e_, A.site_), A.id_), Get(P0->V[0], A.id_))) && (Lt(P1->V[3], Get(e_, A.b_)))));
}

/* line 3990 */
static FVal F_fn_2349(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return FVal((Le(Get(e_, A.a_), P1->V[3])));
}

/* line 3990 */
static FVal F_fn_2350(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(GetAt(q_, 0.), Get(P0->V[0], A.id_))));
}

/* line 3990 */
static FVal F_fn_2353(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2;
	const FVal& d_ = C[0];
	(T1 = GetAt(Get(d_, A.sites_), P1->V[1]), Put(T1, A.x_, Call(P2->V[6], {Do(F_clamp, {(Add(Get(P1->V[0], A.x_), P0->V[0])), FVal(0.3), FVal(24.7)})})));
	(T2 = GetAt(Get(d_, A.sites_), P1->V[1]), Put(T2, A.y_, Call(P2->V[6], {Do(F_clamp, {(Add(Get(P1->V[0], A.y_), P0->V[1])), FVal(0.3), FVal(14.2)})})));
	return FVal();
}

/* line 3990 */
static FVal F_fn_2352(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4846 = NewEnv(P0, 2);
	E4846->V[0] = C[0];
	E4846->V[1] = C[1];
	return Call(P1->V[5], {V(K[5076]), Fn(F_fn_2353, E4846), (Add(V(A.s_), P0->V[1]))});
}

/* line 3990 */
static FVal F_fn_2351(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	Do(F_setUi, {V(A.director_), P1->V[0], Obj({{A.pick_, Get(P0->V[0], A.id_)}})});
	Call(P1->V[8], {e_, Fn(F_fn_2352, P0)});
	return FVal();
}

/* line 3990 */
static FVal F_fn_2347(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E4841 = NewEnv(P0, 2);
	E4841->V[0] = C[0];
	E4841->V[1] = C[1];
	FVal why_ = Do(F_siteWhy, {P0->V[1], E4841->V[0], Get(P0->V[1], A.people_), Null, P0->V[3]});
	FVal now_ = Send(P0->V[7], A.find_, {Fn(F_fn_2348, E4841)});
	FVal last_ = Send(Send(FArrB().Spread(Get(P0->V[2], A.ents_)).End(), A.reverse_, {}), A.find_, {Fn(F_fn_2349, E4841)});
	FVal rej_ = (T1 = (Truthy(last_) ? FVal(((Num(P0->V[3]) - Num(Get(last_, A.a_))) < 1.5)) : last_), Truthy(T1) ? Send(Get(last_, A.rej_), A.find_, {Fn(F_fn_2350, E4841)}) : T1);
	return Do(F_html, {Tpl(1061), Get(E4841->V[0], A.id_), Do(F_cx, {V(A.site_), (Truthy(why_) ? V(A.no_) : why_), (Truthy(now_) ? V(A.now_) : now_), ((Same(Get(P0->V[4], A.pick_), Get(E4841->V[0], A.id_))) ? V(A.on_) : FVal(false))}), (Truthy(why_) ? Cat({Get(E4841->V[0], A.title_), V(K[458]), why_}) : Cat({Get(E4841->V[0], A.title_), V(K[5075]), Get(E4841->V[0], A.score_)})), Fn(F_fn_2351, E4841), Cat({V(A.M_), Get(E4841->V[0], A.x_), V(K[6]), FVal((Num(Get(E4841->V[0], A.y_)) - 0.62)), V(A.L_), (Add(Get(E4841->V[0], A.x_), FVal(0.62))), V(K[6]), Get(E4841->V[0], A.y_), V(A.L_), Get(E4841->V[0], A.x_), V(K[6]), (Add(Get(E4841->V[0], A.y_), FVal(0.62))), V(A.L_), FVal((Num(Get(E4841->V[0], A.x_)) - 0.62)), V(K[6]), Get(E4841->V[0], A.y_), V(A.Z_)}), Get(E4841->V[0], A.x_), (Add(Get(E4841->V[0], A.y_), FVal(0.16))), (Truthy(why_) ? V(K[1546]) : Get(E4841->V[0], A.score_)), Get(E4841->V[0], A.x_), (Add(Get(E4841->V[0], A.y_), FVal(1.25))), Get(E4841->V[0], A.title_), (T2 = (Truthy(why_) ? why_ : rej_), Truthy(T2) ? Do(F_html, {Tpl(1062), Get(E4841->V[0], A.x_), (Add(Get(E4841->V[0], A.y_), FVal(1.85))), (Truthy(why_) ? why_ : GetAt(rej_, 1.))}) : T2)});
}

/* line 3991 */
static FVal F_fn_2357(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2;
	const FVal& d_ = C[0];
	(T1 = GetAt(Get(d_, A.people_), P1->V[1]), Put(T1, A.x_, Call(P2->V[6], {Do(F_clamp, {(Add(Get(P1->V[0], A.x_), P0->V[0])), FVal(0.5), FVal(24.5)})})));
	(T2 = GetAt(Get(d_, A.people_), P1->V[1]), Put(T2, A.y_, Call(P2->V[6], {Do(F_clamp, {(Add(Get(P1->V[0], A.y_), P0->V[1])), FVal(0.5), FVal(14.)})})));
	return FVal();
}

/* line 3991 */
static FVal F_fn_2356(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4850 = NewEnv(P0, 2);
	E4850->V[0] = C[0];
	E4850->V[1] = C[1];
	return Call(P1->V[5], {V(K[5082]), Fn(F_fn_2357, E4850), (Add(V(A.p_), P0->V[1]))});
}

/* line 3991 */
static FVal F_fn_2355(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Call(P1->V[8], {e_, Fn(F_fn_2356, P0)});
}

/* line 3991 */
static FVal F_fn_2354(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4848 = NewEnv(P0, 2);
	E4848->V[0] = C[0];
	E4848->V[1] = C[1];
	return Do(F_html, {Tpl(1063), (Add(V(A.p_), E4848->V[1])), Fn(F_fn_2355, E4848), Get(E4848->V[0], A.x_), Get(E4848->V[0], A.y_), FVal((Num(Get(E4848->V[0], A.x_)) - 0.56)), FVal((Num(Get(E4848->V[0], A.y_)) - 0.56)), P->Face_, Get(E4848->V[0], A.who_), FVal(32.)});
}

/* DirMap, line 3983 */
FVal F_DirMap(const FCall& C)
{
	FEnvPtr E4825 = NewEnv(nullptr, 9);
	const FVal Q1 = C[0];
	E4825->V[0] = Get(Q1, A.id_);
	E4825->V[1] = Get(Q1, A.r_);
	E4825->V[2] = Get(Q1, A.sim_);
	E4825->V[3] = Get(Q1, A.h_);
	E4825->V[4] = Do(F_dirUi, {E4825->V[0]});
	E4825->V[5] = Fn(F_up_17, E4825);
	E4825->V[6] = Fn(F_snap_1, E4825);
	E4825->V[7] = Send(Get(E4825->V[2], A.ents_), A.filter_, {Fn(F_fn_2336, E4825)});
	E4825->V[8] = Fn(F_mv_1, E4825);
	return Do(F_html, {Tpl(1055), Fn(F_fn_2337, E4825), P->HARBOUR_, Send(Get(E4825->V[1], A.zones_), A.map_, {Fn(F_fn_2338, E4825)}), Send(Get(E4825->V[1], A.people_), A.map_, {Fn(F_fn_2345, E4825)}), Send(E4825->V[7], A.map_, {Fn(F_fn_2346, E4825)}), Send(Get(E4825->V[1], A.sites_), A.map_, {Fn(F_fn_2347, E4825)}), Send(Get(E4825->V[1], A.people_), A.map_, {Fn(F_fn_2354, E4825)})});
}

/* line 3994 */
static FVal F_fn_2358(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_simDirector, {P0->V[1], P0->V[2]});
}

/* up, line 3994 */
static FVal F_up_18(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.director_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* line 3995 */
static FVal F_fn_2359(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& dt_ = C[0];
	FVal n_ = (Add(Get(P0->V[2], A.head_), FVal((Num(dt_) * Num((T1 = Get(P0->V[2], A.speed_), Truthy(T1) ? T1 : FVal(4.)))))));
	Do(F_setUi, {V(A.director_), P0->V[0], ((Ge(n_, Get(P0->V[3], A.to_))) ? Obj({{A.head_, FVal(0.)}, {A.play_, FVal(false)}}) : Obj({{A.head_, n_}}))});
	return FVal();
}

/* line 3996 */
static FVal F_fn_2360(const FCall& C)
{
	const FVal& p_ = C[0];
	return GetAt(p_, 1.);
}

/* line 3996 */
static FVal F_fn_2361(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return Cat({FVal(((Num(GetAt(p_, 0.)) / Num(Get(P0->V[3], A.to_))) * 1000.)), V(K[6]), FVal((100. - ((Num(GetAt(p_, 1.)) / Num(P0->V[6])) * 100.)))});
}

/* P, line 3996 */
static FVal F_P_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& pts_ = C[0];
	return (Add(V(A.M_), Send(Send(pts_, A.map_, {Fn(F_fn_2361, P0)}), A.join_, {V(A.L_)})));
}

/* line 3997 */
static FVal F_fn_2362(const FCall& C)
{
	const FVal& e_ = C[0];
	return Send(e_, A.stopPropagation_, {});
}

/* line 3997 */
static FVal F_fn_2363(const FCall& C)
{
	return V(K[5]);
}

/* line 3997 */
static FVal F_fn_2364(const FCall& C)
{
	return V(K[5]);
}

/* line 3997 */
static FVal F_fn_2367(const FCall& C)
{
	const FVal& p_ = C[0];
	return Arr({GetAt(p_, 0.), FVal(JsMax({0., Num(GetAt(p_, 1.))}))});
}

/* line 3997 */
static FVal F_fn_2366(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.intensity_, Send(P0->V[0], A.map_, {Fn(F_fn_2367, P0)}));
	return FVal();
}

/* line 3997 */
static FVal F_fn_2365(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4862 = NewEnv(P0, 1);
	E4862->V[0] = C[0];
	return Call(P0->V[5], {V(K[5086]), Fn(F_fn_2366, E4862), V(A.int_)});
}

/* line 3997 */
static FVal F_fn_2368(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return (Truthy(i_) ? Arr({Arr({GetAt(p_, 0.), GetAt(GetAt(Get(P0->V[3], A.load_), (Num(i_) - 1.)), 1.)}), p_}) : Arr({p_}));
}

/* line 3997 */
static FVal F_fn_2369(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return (Truthy(i_) ? Arr({Arr({GetAt(p_, 0.), GetAt(GetAt(Get(P0->V[3], A.load_), (Num(i_) - 1.)), 1.)}), p_}) : Arr({p_}));
}

/* line 3997 */
static FVal F_fn_2373(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), GetAt(P0->V[0], 0.))));
}

/* line 3997 */
static FVal F_fn_2372(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	FEnvPtr E4870 = NewEnv(P0, 1);
	E4870->V[0] = C[0];
	return Cat({(T1 = Send(Get(P2->V[1], A.sites_), A.find_, {Fn(F_fn_2373, E4870)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), V(K[5102]), GetAt(E4870->V[0], 1.), V(K[194])});
}

/* line 3997 */
static FVal F_fn_2371(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& e_ = C[0];
	return Do(F_html, {Tpl(1070), Get(e_, A.id_), Do(F_cx, {V(K[5098]), (((Ge(P2->V[4], Get(e_, A.a_))) && (Lt(P2->V[4], Get(e_, A.c_)))) ? V(A.now_) : FVal(false))}), Obj({{A.left_, Call(P0->V[0], {Get(e_, A.a_)})}, {A.width_, Call(P0->V[1], {Get(e_, A.a_), Get(e_, A.c_)})}, {K[237], ((Gt(Get(Get(e_, A.p_), A.cost_), 3.)) ? V(K[1667]) : V(K[1759]))}}), Cat({Get(Get(e_, A.p_), A.title_), V(K[2319]), Get(Get(e_, A.site_), A.title_), V(K[5099]), Do(F_fmt, {Get(e_, A.a_)}), V(K[5100]), Do(F_fmt, {Get(e_, A.L_)}), V(K[1598]), Do(F_fmt, {(Add(Get(e_, A.L_), Get(Get(e_, A.p_), A.cost_)))}), (Truthy(LenN(Get(e_, A.rej_))) ? (Add(V(K[5101]), Send(Send(Get(e_, A.rej_), A.map_, {Fn(F_fn_2372, P0)}), A.join_, {V(K[1346])}))) : V(K[5]))}), Cat({V(K[5103]), FVal((((Num(Get(e_, A.b_)) - Num(Get(e_, A.a_))) / (Num(Get(e_, A.c_)) - Num(Get(e_, A.a_)))) * 100.)), V(K[5104])}), Get(Get(e_, A.p_), A.title_)});
}

/* items, line 3997 */
static FVal F_items_12(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4868 = NewEnv(P0, 2);
	E4868->V[0] = C[0];
	E4868->V[1] = C[1];
	return Do(F_html, {Tpl(1068), ((Gt(Get(P1->V[3], A.to_), Get(P1->V[1], A.seconds_))) ? Do(F_html, {Tpl(1069), Obj({{A.left_, Call(E4868->V[0], {Get(P1->V[1], A.seconds_)})}})}) : FVal(false)), Send(P0->V[0], A.map_, {Fn(F_fn_2371, E4868)})});
}

/* line 3997 */
static FVal F_fn_2370(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4867 = NewEnv(P0, 1);
	E4867->V[0] = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.id_, (Add(V(A.e_), i_))}, {A.h_, FVal(23.)}, {A.label_, (Truthy(i_) ? V(K[5]) : V(A.Arrivals_))}, {A.items_, Fn(F_items_12, E4867)}});
}

/* line 3998 */
static FVal F_fn_2374(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_html, {Tpl(1072), Get(e_, A.id_), Cat({V(K[5119]), FVal(((Num(Get(Get(e_, A.p_), A.cost_)) / Num(Get(Get(P0->V[1], A.limits_), A.load_))) * 100.)), V(K[3249]), ((Gt(Get(Get(e_, A.p_), A.cost_), 3.)) ? V(K[1667]) : V(K[1759]))}), Get(Get(e_, A.p_), A.title_)});
}

/* act, line 3999 */
static FVal F_act_165(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.play_, FVal(!Truthy(Get(P0->V[2], A.play_)))}})});
}

/* line 3999 */
static FVal F_fn_2375(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.diff_, v_}})});
}

/* line 3999 */
static FVal F_fn_2376(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	const FVal Q2 = AsList(ItemAt(Q1, 1));
	FVal t_ = ItemAt(Q2, 0);
	return Arr({k_, t_});
}

/* line 3999 */
static FVal F_fn_2377(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.party_, v_}})});
}

/* line 3999 */
static FVal F_fn_2378(const FCall& C)
{
	const FVal& n_ = C[0];
	return Arr({n_, ToText(n_)});
}

/* line 3999 */
static FVal F_fn_2380(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Le(Get(x_, A.t_), P0->V[4])));
}

/* line 3999 */
static FVal F_fn_2379(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal q_ = Send(Send(FArrB().Spread(Get(P0->V[3], A.log_)).End(), A.reverse_, {}), A.find_, {Fn(F_fn_2380, P0)});
	return (Truthy(q_) ? (Truthy(Get(q_, A.e_)) ? Cat({Get(Get(Get(q_, A.e_), A.p_), A.title_), V(K[5121]), Get(Get(Get(q_, A.e_), A.site_), A.title_)}) : Get(q_, A.no_)) : V(K[5]));
}

/* line 3999 */
static FVal F_fn_2381(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.seed_, FVal(JsRound(Num(v_)))}})});
}

/* act, line 3999 */
static FVal F_act_166(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.seed_, FVal((Mod(((Num(Get(P0->V[2], A.seed_)) * 7.) + 13.), 9973.)))}, {A.head_, FVal(0.)}})});
}

/* line 3999 */
static FVal F_fn_2382(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.head_, v_}, {A.play_, FVal(false)}})});
}

/* line 3999 */
static FVal F_fn_2383(const FCall& C)
{
	const FVal& v_ = C[0];
	return (Add(Do(F_fmt, {v_}), (Truthy(v_) ? V(K[5]) : V(K[1431]))));
}

/* DirStage, line 3993 */
FVal F_DirStage(const FCall& C)
{
	FEnvPtr E4852 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E4852->V[0] = Get(Q1, A.id_);
	E4852->V[1] = Get(Q1, A.r_);
	E4852->V[2] = Do(F_dirUi, {E4852->V[0]});
	E4852->V[3] = Do(F_useMemo, {Fn(F_fn_2358, E4852), Arr({E4852->V[1], Get(E4852->V[2], A.seed_), Get(E4852->V[2], A.party_), Get(E4852->V[2], A.diff_)})});
	E4852->V[4] = Do(F_clamp, {Get(E4852->V[2], A.head_), FVal(0.), Get(E4852->V[3], A.to_)});
	FVal live_ = Send(E4852->V[3], A.at_, {E4852->V[4]});
	FVal L_ = Send(E4852->V[3], A.cost_, {E4852->V[4]});
	FVal I_ = Do(F_curveAt, {Get(E4852->V[1], A.intensity_), E4852->V[4]});
	E4852->V[5] = Fn(F_up_18, E4852);
	Do(F_useTicker, {Get(E4852->V[2], A.play_), Fn(F_fn_2359, E4852)});
	E4852->V[6] = FVal(JsMaxOf(FArrB().Add(FVal((Num(Get(Get(E4852->V[1], A.limits_), A.load_)) * 1.12))).Spread(Send(Get(E4852->V[3], A.target_), A.map_, {Fn(F_fn_2360, E4852)})).List()));
	FVal P_ = Fn(F_P_2, E4852);
	FVal lanes_ = FArrB().Add(Obj({{A.id_, V(A.i_)}, {A.h_, FVal(74.)}, {A.label_, Do(F_html, {Tpl(1064), Do(F_fmt, {I_, FVal(2.)})})}, {A.items_, Do(F_html, {Tpl(1065), Cat({V(K[5085]), Do(F_tidy, {FVal((Num(Get(E4852->V[1], A.seconds_)) / Num(Get(E4852->V[3], A.to_))))}), V(K[194])}), Fn(F_fn_2362, E4852), P->Curve_, FVal(74.), Get(E4852->V[1], A.intensity_), Fn(F_fn_2363, E4852), Fn(F_fn_2364, E4852), Fn(F_fn_2365, E4852)})}})).Add(Obj({{A.id_, V(A.l_)}, {A.h_, FVal(64.)}, {A.label_, Do(F_html, {Tpl(1066), Do(F_fmt, {L_}), Do(F_fmt, {FVal(JsMin({Num(Send(E4852->V[3], A.goal_, {E4852->V[4]})), Num(Get(Get(E4852->V[1], A.limits_), A.load_))})), FVal(1.)})})}, {A.items_, Do(F_html, {Tpl(1067), Cat({V(K[5095]), FVal((100. - ((Num(Get(Get(E4852->V[1], A.limits_), A.load_)) / Num(E4852->V[6])) * 100.))), V(A.H1000_)}), Call(P_, {Get(E4852->V[3], A.target_)}), (Add(Call(P_, {Send(Get(E4852->V[3], A.load_), A.flatMap_, {Fn(F_fn_2368, E4852)})}), V(K[3849]))), Call(P_, {Send(Get(E4852->V[3], A.load_), A.flatMap_, {Fn(F_fn_2369, E4852)})})})}})).Spread(Send(Send(Get(E4852->V[3], A.lanes_), A.slice_, {FVal(0.), FVal(7.)}), A.map_, {Fn(F_fn_2370, E4852)})).End();
	return Do(F_html, {Tpl(1071), P->DirMap_, E4852->V[0], E4852->V[1], E4852->V[3], E4852->V[4], Do(F_fmt, {FVal(LenN(live_))}), Get(Get(E4852->V[1], A.limits_), A.heads_), Send(live_, A.map_, {Fn(F_fn_2374, E4852)}), Cat({V(K[5120]), FVal((JsMin({1., (Num(Send(E4852->V[3], A.goal_, {E4852->V[4]})) / Num(Get(Get(E4852->V[1], A.limits_), A.load_)))}) * 100.)), V(K[29])}), Do(F_fmt, {L_}), Get(Get(E4852->V[1], A.limits_), A.load_), Do(F_btn, {Obj({{A.icon_, (Truthy(Get(E4852->V[2], A.play_)) ? V(A.pause_) : V(A.play_))}, {A.kind_, V(K[3883])}, {A.id_, V(A.play_)}, {A.tip_, V(K[3885])}, {A.act_, Fn(F_act_165, E4852)}})}), Do(F_fmt, {E4852->V[4], FVal(1.)}), P->Seg_, Get(E4852->V[2], A.diff_), Fn(F_fn_2375, E4852), Send(Entries(P->DIFF_), A.map_, {Fn(F_fn_2376, E4852)}), P->Seg_, Get(E4852->V[2], A.party_), Fn(F_fn_2377, E4852), Send(Arr({FVal(1.), FVal(2.), FVal(3.), FVal(4.)}), A.map_, {Fn(F_fn_2378, E4852)}), Call(Fn(F_fn_2379, E4852), {}), P->SayNum_, Get(E4852->V[2], A.seed_), Fn(F_fn_2381, E4852), Do(F_btn, {Obj({{A.icon_, V(A.dice_)}, {A.kind_, V(K[2303])}, {A.tip_, V(K[5122])}, {A.act_, Fn(F_act_166, E4852)}})}), P->Timeline_, Get(E4852->V[3], A.to_), lanes_, E4852->V[4], Fn(F_fn_2382, E4852), Fn(F_fn_2383, E4852), FVal(104.)});
}

/* say, line 4003 */
static FVal F_say_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	const FVal& t_ = C[1];
	const FVal& bad_ = C[2];
	return Do(F_setUi, {V(A.directorlab_), P0->V[0], FObjB().Spread(p_).Set(A.log_, Send(FArrB().Add(Obj({{A.t_, t_}, {A.bad_, bad_}, {A.k_, FVal(DateNow())}})).Spread(Get(P0->V[2], A.log_)).End(), A.slice_, {FVal(0.), FVal(12.)})).End()});
}

/* line 4003 */
static FVal F_fn_2384(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(Get(b_, A.score_)) - Num(Get(a_, A.score_))));
}

/* line 4003 */
static FVal F_fn_2385(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return FVal((!Truthy(Send(P0->V[0], A.includes_, {Get(s_, A.id_)})) && !Truthy(Do(F_siteWhy, {P1->V[1], s_, Get(P1->V[1], A.people_)}))));
}

/* pick, line 4003 */
static FVal F_pick_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4886 = NewEnv(P0, 1);
	E4886->V[0] = C[0];
	return Send(Send(FArrB().Spread(Get(P0->V[1], A.sites_)).End(), A.sort_, {Fn(F_fn_2384, E4886)}), A.find_, {Fn(F_fn_2385, E4886)});
}

/* line 4003 */
static FVal F_fn_2386(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), Get(P0->V[2], A.site_))));
}

/* line 4004 */
static FVal F_fn_2387(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal s_ = Call(P0->V[4], {P0->V[7]});
	(Truthy(s_) ? Call(P0->V[3], {Obj({{A.st_, V(A.held_)}, {A.site_, Get(s_, A.id_)}, {A.gen_, FVal(1.)}, {A.fall_, Null}}), Cat({Get(P0->V[6], A.title_), V(K[458]), Get(s_, A.title_), V(K[5123]), Get(P0->V[6], A.cost_), V(K[5124])})}) : Call(P0->V[3], {NewObj(), V(K[5125]), FVal(true)}));
	return FVal();
}

/* line 4004 */
static FVal F_fn_2389(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((!Same(x_, Get(P0->V[2], A.site_))));
}

/* line 4004 */
static FVal F_fn_2388(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FVal b_ = (Truthy(Send(P0->V[7], A.includes_, {Get(P0->V[2], A.site_)})) ? Send(P0->V[7], A.filter_, {Fn(F_fn_2389, P0)}) : FArrB().Spread(P0->V[7]).Add(Get(P0->V[2], A.site_)).End());
	Call(P0->V[3], {Obj({{A.block_, b_}}), (Truthy(Send(b_, A.includes_, {Get(P0->V[2], A.site_)})) ? Cat({V(K[5128]), (T1 = P0->V[5], IsNil(T1) ? FVal() : Get(T1, A.title_)), V(K[10])}) : Cat({(T2 = P0->V[5], IsNil(T2) ? FVal() : Get(T2, A.title_)), V(K[5129])}))});
	return FVal();
}

/* line 4004 */
static FVal F_fn_2390(const FCall& C)
{
	FEnv* const P0 = C.Env;
	if (!Truthy(Send(P0->V[7], A.includes_, {Get(P0->V[2], A.site_)})))
	{
		return Call(P0->V[3], {Obj({{A.st_, V(A.live_)}}), Cat({Get(P0->V[6], A.title_), V(K[5131]), Get(P0->V[5], A.title_), V(K[10])})});
	}
	FVal s_ = Call(P0->V[4], {P0->V[7]});
	(Truthy(s_) ? Call(P0->V[3], {Obj({{A.st_, V(A.live_)}, {A.site_, Get(s_, A.id_)}, {A.fall_, Get(P0->V[2], A.site_)}}), Cat({Get(P0->V[5], A.title_), V(K[5132]), Get(s_, A.title_), V(K[5133]), Get(P0->V[6], A.cost_), V(K[10])})}) : Call(P0->V[3], {Obj({{A.st_, V(A.none_)}}), V(K[5134]), FVal(true)}));
	return FVal();
}

/* line 4004 */
static FVal F_fn_2391(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[3], {Obj({{A.permit_, V(A.held_)}}), V(K[5136])});
}

/* line 4004 */
static FVal F_fn_2392(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[3], {Obj({{A.permit_, V(A.child_)}}), V(K[5138])});
}

/* line 4004 */
static FVal F_fn_2393(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[3], {Obj({{A.owner_, V(A.scenario_)}, {A.gen_, FVal(2.)}}), V(K[5140])});
}

/* line 4004 */
static FVal F_fn_2394(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[3], {Obj({{A.st_, V(A.gone_)}, {A.permit_, (Is(Get(P0->V[2], A.permit_), A.child_) ? V(A.child_) : Null)}}), Cat({V(K[5142]), Get(P0->V[6], A.cost_), V(K[1513]), (Is(Get(P0->V[2], A.permit_), A.child_) ? V(K[5143]) : V(K[5]))})});
}

/* line 4004 */
static FVal F_fn_2395(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[3], {Obj({{A.permit_, Null}}), V(K[5145])});
}

/* line 4005 */
static FVal F_fn_2396(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal t_ = ItemAt(Q1, 0);
	FVal on_ = ItemAt(Q1, 1);
	FVal f_ = ItemAt(Q1, 2);
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1074), i_, (Add(V(K[5152]), i_)), FVal(!Truthy(on_)), f_, t_});
}

/* line 4005 */
static FVal F_fn_2397(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(Get(Get(P->S_, A.ui_), A.st_), (Add(V(K[5154]), P0->V[0])), Obj({{A.st_, V(A.none_)}, {A.log_, NewArr()}}));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4005 */
static FVal F_fn_2398(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), Get(P0->V[2], A.fall_))));
}

/* line 4005 */
static FVal F_fn_2399(const FCall& C)
{
	FVal T1;
	const FVal& l_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1077), (Add(Get(l_, A.k_), i_)), Do(F_cx, {V(A.qh_), (T1 = Get(l_, A.bad_), Truthy(T1) ? V(A.bad_) : T1)}), Do(F_icon, {(Truthy(Get(l_, A.bad_)) ? V(A.x_) : V(A.check_)), V(A.s_)}), Get(l_, A.t_)});
}

/* ArrivalTab, line 4002 */
FVal F_ArrivalTab(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	FEnvPtr E4884 = NewEnv(nullptr, 8);
	const FVal Q1 = C[0];
	E4884->V[0] = Get(Q1, A.id_);
	E4884->V[1] = Get(Q1, A.r_);
	E4884->V[2] = Do(F_uiOf, {V(A.directorlab_), E4884->V[0], Obj({{A.st_, V(A.none_)}, {A.log_, NewArr()}})});
	E4884->V[3] = Fn(F_say_1, E4884);
	E4884->V[4] = Fn(F_pick_4, E4884);
	E4884->V[5] = Send(Get(E4884->V[1], A.sites_), A.find_, {Fn(F_fn_2386, E4884)});
	E4884->V[6] = GetAt(Get(E4884->V[1], A.pool_), 0.);
	E4884->V[7] = (T1 = Get(E4884->V[2], A.block_), Truthy(T1) ? T1 : NewArr());
	FVal steps_ = Arr({Arr({V(A.Reserve_), FVal(Is(Get(E4884->V[2], A.st_), A.none_)), Fn(F_fn_2387, E4884)}), Arr({(Truthy((T2 = Get(E4884->V[2], A.block_), IsNil(T2) ? FVal() : Send(T2, A.includes_, {Get(E4884->V[2], A.site_)}))) ? V(K[5126]) : V(K[5127])), FVal(Is(Get(E4884->V[2], A.st_), A.held_)), Fn(F_fn_2388, E4884)}), Arr({V(K[5130]), FVal(Is(Get(E4884->V[2], A.st_), A.held_)), Fn(F_fn_2390, E4884)}), Arr({V(K[5135]), FVal((Is(Get(E4884->V[2], A.st_), A.live_) && !Truthy(Get(E4884->V[2], A.permit_)))), Fn(F_fn_2391, E4884)}), Arr({V(K[5137]), FVal(Is(Get(E4884->V[2], A.permit_), A.held_)), Fn(F_fn_2392, E4884)}), Arr({V(K[5139]), FVal((Is(Get(E4884->V[2], A.st_), A.live_) && !Is(Get(E4884->V[2], A.owner_), A.scenario_))), Fn(F_fn_2393, E4884)}), Arr({V(K[5141]), FVal(Is(Get(E4884->V[2], A.st_), A.live_)), Fn(F_fn_2394, E4884)}), Arr({V(K[5144]), FVal(Is(Get(E4884->V[2], A.permit_), A.child_)), Fn(F_fn_2395, E4884)})});
	return Do(F_html, {Tpl(1073), Send(steps_, A.map_, {Fn(F_fn_2396, E4884)}), (!Is(Get(E4884->V[2], A.st_), A.none_) ? Do(F_html, {Tpl(1075), Fn(F_fn_2397, E4884), Do(F_icon, {V(A.refresh_)})}) : FVal(false)), (T4 = (T3 = E4884->V[5], IsNil(T3) ? FVal() : Get(T3, A.title_)), Truthy(T4) ? T4 : V(A.none_)), (T5 = Get(E4884->V[2], A.fall_), Truthy(T5) ? Do(F_html, {Tpl(1076), (T6 = Send(Get(E4884->V[1], A.sites_), A.find_, {Fn(F_fn_2398, E4884)}), IsNil(T6) ? FVal() : Get(T6, A.title_))}) : T5), (Is(Get(E4884->V[2], A.st_), A.none_) ? V(A.none_) : Do(F_title, {(T7 = Get(E4884->V[2], A.owner_), Truthy(T7) ? T7 : V(A.director_))})), (T8 = GetAt(Obj({{A.held_, V(K[5156])}, {A.child_, V(K[5157])}}), Get(E4884->V[2], A.permit_)), Truthy(T8) ? T8 : V(A.free_)), (Truthy(LenN(Get(E4884->V[2], A.log_))) ? Send(Get(E4884->V[2], A.log_), A.map_, {Fn(F_fn_2399, E4884)}) : Do(F_html, {Tpl(1078)}))});
}

/* line 4008 */
static FVal F_fn_2400(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(P0->V[3], A.pick_))));
}

/* line 4008 */
static FVal F_fn_2401(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same((Add(V(K[5058]), Get(x_, A.id_))), Get(P0->V[3], A.pick_))));
}

/* up, line 4008 */
static FVal F_up_19(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {P0->V[0], P0->V[1], l_, f_, (Truthy(m_) ? (Add(P0->V[1], m_)) : m_)});
}

/* act, line 4008 */
static FVal F_act_167(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.director_), P0->V[1], Obj({{A.pick_, Null}})});
}

/* line 4009 */
static FVal F_fn_2403(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.sites_), A.splice_, {P0->V[4], FVal(1.)});
	return FVal();
}

/* line 4009 */
static FVal F_fn_2402(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[6], {V(K[5173]), Fn(F_fn_2403, P0)});
	Do(F_setUi, {V(A.director_), P0->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 4010 */
static FVal F_fn_2405(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.zones_), P1->V[5]), A.kind_, P0->V[0]);
	return FVal();
}

/* line 4010 */
static FVal F_fn_2404(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4911 = NewEnv(P0, 1);
	E4911->V[0] = C[0];
	return Call(P0->V[6], {V(K[5179]), Fn(F_fn_2405, E4911)});
}

/* line 4010 */
static FVal F_fn_2407(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.zones_), A.splice_, {P0->V[5], FVal(1.)});
	return FVal();
}

/* line 4010 */
static FVal F_fn_2406(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[6], {V(K[5180]), Fn(F_fn_2407, P0)});
	Do(F_setUi, {V(A.director_), P0->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 4011 */
static FVal F_fn_2408(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.starts_), (Truthy(Get(v_, A.event_)) ? FObjB().Set(A.event_, Get(v_, A.event_)).Spread((Truthy(Get(v_, A.subject_)) ? Obj({{A.subject_, Get(v_, A.subject_)}}) : NewObj())).End() : FVal()), V(K[4938])});
}

/* line 4011 */
static FVal F_fn_2410(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Lt(GetAt(p_, 0.), P0->V[0])));
}

/* line 4011 */
static FVal F_fn_2409(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4916 = NewEnv(P0, 1);
	const FVal& d_ = C[0];
	E4916->V[0] = C[1];
	FVal l_ = GetAt(Get(d_, A.intensity_), (LenN(Get(d_, A.intensity_)) - 1.));
	Put(d_, A.intensity_, Send(Get(d_, A.intensity_), A.filter_, {Fn(F_fn_2410, E4916)}));
	Send(Get(d_, A.intensity_), A.push_, {Arr({E4916->V[0], GetAt(l_, 1.)})});
	return FVal();
}

/* line 4012 */
static FVal F_fn_2413(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.pool_), P1->V[1]), A.set_, P0->V[0]);
	(T1 = GetAt(Get(d_, A.pool_), P1->V[1]), Put(T1, A.title_, (T3 = (T2 = Do(F_rec, {V(A.set_), P0->V[0]}), IsNil(T2) ? FVal() : Get(T2, A.title_)), Truthy(T3) ? T3 : P0->V[0])));
	return FVal();
}

/* line 4012 */
static FVal F_fn_2412(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4919 = NewEnv(P0, 1);
	E4919->V[0] = C[0];
	return Call(P1->V[6], {V(K[5202]), Fn(F_fn_2413, E4919)});
}

/* line 4012 */
static FVal F_fn_2414(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.pool_), A.splice_, {P0->V[1], FVal(1.)});
	return FVal();
}

/* act, line 4012 */
static FVal F_act_168(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[6], {V(K[5203]), Fn(F_fn_2414, P0)});
}

/* line 4012 */
static FVal F_fn_2417(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& d_ = C[0];
	if (IsUndef(P0->V[0]))
	{
		(Del(GetAt(Get(d_, A.pool_), P2->V[1]), P1->V[0]));
	}
	else
	{
		Put(GetAt(Get(d_, A.pool_), P2->V[1]), P1->V[0], P0->V[0]);
	}
	return FVal();
}

/* line 4012 */
static FVal F_fn_2416(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E4924 = NewEnv(P0, 1);
	E4924->V[0] = C[0];
	return Call(P2->V[6], {V(K[5209]), Fn(F_fn_2417, E4924), (Add((Add(V(A.pl_), P1->V[1])), P0->V[0]))});
}

/* line 4012 */
static FVal F_fn_2415(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4923 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E4923->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	FVal st_ = ItemAt(Q1, 2);
	return Do(F_html, {Tpl(1084), E4923->V[0], t_, P->Num_, GetAt(P0->V[0], E4923->V[0]), st_, FVal(0.), FVal((Is(E4923->V[0], A.from_) || Is(E4923->V[0], A.most_))), FVal((Is(E4923->V[0], A.most_) ? Endless : 0.)), t_, Fn(F_fn_2416, E4923)});
}

/* line 4012 */
static FVal F_fn_2411(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4918 = NewEnv(P0, 2);
	E4918->V[0] = C[0];
	E4918->V[1] = C[1];
	return Do(F_html, {Tpl(1083), Get(E4918->V[0], A.id_), P->Ref_, Get(E4918->V[0], A.set_), Fn(F_fn_2412, E4918), ((LenN(Get(P0->V[2], A.pool_)) > 1.) ? Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2303])}, {A.tip_, V(A.Remove_)}, {A.act_, Fn(F_act_168, E4918)}})}) : FVal(false)), Send(Arr({Arr({V(A.weight_), V(A.Weight_), FVal(0.1)}), Arr({V(A.cost_), V(A.Load_), FVal(1.)}), Arr({V(A.stays_), V(K[5204]), FVal(1.)}), Arr({V(A.from_), V(K[5205]), FVal(0.1)}), Arr({V(A.most_), V(K[5206]), FVal(1.)})}), A.map_, {Fn(F_fn_2415, E4918)})});
}

/* line 4012 */
static FVal F_fn_2420(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), (Add((Add(P1->V[0], V(A.__))), P0->V[0])))));
}

/* line 4012 */
static FVal F_fn_2419(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E4928 = NewEnv(P0, 1);
	const FVal& d_ = C[0];
	E4928->V[0] = FVal(1.);
	while (Truthy(Send(Get(d_, A.pool_), A.some_, {Fn(F_fn_2420, E4928)})))
	{
		Step(E4928->V[0], 1, false);
	}
	(T1 = Get(d_, A.pool_), Send(T1, A.push_, {Obj({{A.id_, (Add((Add(P0->V[0], V(A.__))), E4928->V[0]))}, {A.set_, P0->V[0]}, {A.title_, (T2 = Do(F_rec, {V(A.set_), P0->V[0]}), IsNil(T2) ? FVal() : Get(T2, A.title_))}, {A.weight_, FVal(1.)}, {A.cost_, FVal(1.)}, {A.stays_, FVal(20.)}})}));
	return FVal();
}

/* set, line 4012 */
static FVal F_set_14(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4927 = NewEnv(P0, 1);
	E4927->V[0] = C[0];
	return Call(P0->V[6], {V(K[5210]), Fn(F_fn_2419, E4927)});
}

/* line 4012 */
static FVal F_fn_2418(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_pickRecord, {Get(e_, A.currentTarget_), Obj({{A.kind_, V(A.set_)}, {A.create_, FVal(false)}, {A.set_, Fn(F_set_14, P0)}})});
}

/* line 4014 */
static FVal F_fn_2422(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), (Add(V(A.place__), P0->V[0])))));
}

/* line 4014 */
static FVal F_fn_2423(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.sites_), A.push_, {Obj({{A.id_, (Add(V(A.place__), P0->V[0]))}, {A.title_, V(K[5212])}, {A.x_, FVal(12.)}, {A.y_, FVal(4.5)}, {A.score_, FVal(60.)}})});
	return FVal();
}

/* line 4014 */
static FVal F_fn_2421(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4930 = NewEnv(P0, 1);
	E4930->V[0] = FVal(1.);
	while (Truthy(Send(Get(P0->V[2], A.sites_), A.some_, {Fn(F_fn_2422, E4930)})))
	{
		Step(E4930->V[0], 1, false);
	}
	Call(P0->V[6], {V(K[5211]), Fn(F_fn_2423, E4930)});
	Do(F_setUi, {V(A.director_), P0->V[1], Obj({{A.pick_, (Add(V(A.place__), E4930->V[0]))}})});
	return FVal();
}

/* line 4014 */
static FVal F_fn_2425(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), (Add(V(A.area__), P0->V[0])))));
}

/* line 4014 */
static FVal F_fn_2426(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.zones_), A.push_, {Obj({{A.id_, (Add(V(A.area__), P0->V[0]))}, {A.kind_, V(A.deny_)}, {A.title_, V(K[1812])}, {A.x_, FVal(10.)}, {A.y_, FVal(8.)}, {A.w_, FVal(4.)}, {A.h_, FVal(3.)}})});
	return FVal();
}

/* line 4014 */
static FVal F_fn_2424(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4933 = NewEnv(P0, 1);
	E4933->V[0] = FVal(1.);
	while (Truthy(Send(Get(P0->V[2], A.zones_), A.some_, {Fn(F_fn_2425, E4933)})))
	{
		Step(E4933->V[0], 1, false);
	}
	Call(P0->V[6], {V(K[5213]), Fn(F_fn_2426, E4933)});
	Do(F_setUi, {V(A.director_), P0->V[1], Obj({{A.pick_, (Add(V(K[5214]), E4933->V[0]))}})});
	return FVal();
}

/* DirInspect, line 4007 */
FVal F_DirInspect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E4903 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E4903->V[0] = Get(Q1, A.kind_);
	E4903->V[1] = Get(Q1, A.id_);
	E4903->V[2] = Get(Q1, A.r_);
	E4903->V[3] = Do(F_dirUi, {E4903->V[1]});
	FVal s_ = Send(Get(E4903->V[2], A.sites_), A.find_, {Fn(F_fn_2400, E4903)});
	E4903->V[4] = Send(Get(E4903->V[2], A.sites_), A.indexOf_, {s_});
	FVal z_ = (T2 = (T1 = Get(E4903->V[3], A.pick_), IsNil(T1) ? FVal() : Send(T1, A.startsWith_, {V(K[5058])})), Truthy(T2) ? Send(Get(E4903->V[2], A.zones_), A.find_, {Fn(F_fn_2401, E4903)}) : T2);
	E4903->V[5] = Send(Get(E4903->V[2], A.zones_), A.indexOf_, {z_});
	E4903->V[6] = Fn(F_up_19, E4903);
	FVal back_ = Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[5159])}, {A.act_, Fn(F_act_167, E4903)}})});
	if (Truthy(s_))
	{
		FVal why_ = Do(F_siteWhy, {E4903->V[2], s_, Get(E4903->V[2], A.people_)});
		return Do(F_html, {Tpl(1079), P->InspHead_, Do(F_icon, {V(A.pin_)}), Get(s_, A.title_), (Truthy(why_) ? (Add(V(K[4141]), why_)) : V(K[5167])), back_, P->Section_, P->TextF_, E4903->V[0], E4903->V[1], Cat({V(K[5168]), E4903->V[4], V(K[2684])}), P->NumF_, E4903->V[0], E4903->V[1], Cat({V(K[5168]), E4903->V[4], V(K[5169])}), FVal(0.), FVal(100.), FVal(50.), P->NumF_, E4903->V[0], E4903->V[1], Cat({V(K[5168]), E4903->V[4], V(K[5170])}), FVal(0.2), FVal(0.), FVal(25.), P->NumF_, E4903->V[0], E4903->V[1], Cat({V(K[5168]), E4903->V[4], V(K[5171])}), FVal(0.2), FVal(0.), FVal(14.5), P->SwitchF_, E4903->V[0], E4903->V[1], Cat({V(K[5168]), E4903->V[4], V(K[5172])}), P->Section_, Fn(F_fn_2402, E4903), Do(F_icon, {V(A.trash_)})});
	}
	if (Truthy(z_))
	{
		return Do(F_html, {Tpl(1080), P->InspHead_, Do(F_icon, {V(A.fit_)}), Do(F_title, {(T3 = Get(z_, A.title_), Truthy(T3) ? T3 : V(A.Area_))}), (Is(Get(z_, A.kind_), A.allow_) ? V(K[5176]) : V(K[5177])), back_, P->Section_, P->TextF_, E4903->V[0], E4903->V[1], Cat({V(K[5178]), E4903->V[5], V(K[2684])}), P->Field_, P->Seg_, Get(z_, A.kind_), Fn(F_fn_2404, E4903), Arr({Arr({V(A.allow_), V(A.Allowed_)}), Arr({V(A.deny_), V(A.Never_)})}), P->Field_, P->Section_, Fn(F_fn_2406, E4903), Do(F_icon, {V(A.trash_)})});
	}
	return Do(F_html, {Tpl(1081), P->InspHead_, Do(F_html, {Tpl(1082), P->RecArt_, E4903->V[0], E4903->V[2], FVal(26.)}), Get(E4903->V[2], A.title_), Send(Get(P->KINDS_, A.director_), A.line_, {E4903->V[2]}), P->Section_, P->TextF_, E4903->V[0], E4903->V[1], FVal(2.), P->EventPick_, Obj({{A.event_, (T4 = Get(E4903->V[2], A.starts_), IsNil(T4) ? FVal() : Get(T4, A.event_))}, {A.subject_, (T5 = Get(E4903->V[2], A.starts_), IsNil(T5) ? FVal() : Get(T5, A.subject_))}}), Fn(F_fn_2408, E4903), P->NumF_, E4903->V[0], E4903->V[1], FVal(10.), FVal(600.), Fn(F_fn_2409, E4903), P->Section_, P->Section_, FVal(LenN(Get(E4903->V[2], A.pool_))), Send(Get(E4903->V[2], A.pool_), A.map_, {Fn(F_fn_2411, E4903)}), Fn(F_fn_2418, E4903), Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, P->Section_, P->NumF_, E4903->V[0], E4903->V[1], FVal(0.), FVal(0.5), P->NumF_, E4903->V[0], E4903->V[1], FVal(0.5), FVal(0.5), P->NumF_, E4903->V[0], E4903->V[1], FVal(1.), P->NumF_, E4903->V[0], E4903->V[1], FVal(1.), P->Section_, P->Section_, P->NumF_, E4903->V[0], E4903->V[1], FVal(0.), FVal(0.5), P->NumF_, E4903->V[0], E4903->V[1], FVal(0.), FVal(0.5), P->NumF_, E4903->V[0], E4903->V[1], FVal(0.), FVal(0.5), P->Section_, Fn(F_fn_2421, E4903), Do(F_icon, {V(A.pin_)}), Fn(F_fn_2424, E4903), Do(F_icon, {V(A.fit_)}), P->UsesSect_, E4903->V[0], E4903->V[1]});
}

/* dirUi, line 3981 */
FVal F_dirUi(const FCall& C)
{
	const FVal& id_ = C[0];
	return Do(F_uiOf, {V(A.director_), id_, Obj({{A.seed_, FVal(7.)}, {A.party_, FVal(2.)}, {A.diff_, V(A.normal_)}, {A.head_, FVal(0.)}, {A.pick_, Null}})});
}

/* dock, line 4016 */
static FVal F_dock_8(const FCall& C)
{
	return Arr({Arr({V(A.arrival_), V(K[5216]), V(A.pin_), P->ArrivalTab_})});
}

/* keys, line 4016 */
static FVal F_keys_4(const FCall& C)
{
	const FVal& e_ = C[0];
	const FVal& c_ = C[1];
	if (Is(Get(e_, A.key_), K[6]))
	{
		Do(F_setUi, {V(A.director_), Get(c_, A.id_), Obj({{A.play_, FVal(!Truthy(Get(Do(F_dirUi, {Get(c_, A.id_)}), A.play_)))}})});
		return FVal(true);
	}
	return FVal();
}

/* line 4024 */
static FVal F_fn_2427(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& v_ = C[0];
	return (T1 = Send(Get(v_, A.from_), A.includes_, {Get(P0->V[1], A.state_)}), Truthy(T1) ? FVal(!((Lt(Get(v_, A.stock_), 0.)) && (Lt(Get(P0->V[1], A.stock_), (-Num(Get(v_, A.stock_))))))) : T1);
}

/* line 4024 */
static FVal F_fn_2428(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	const FVal& v_ = C[0];
	FVal j_ = Do(F_judge, {Get(v_, A.when_), P0->V[4]});
	FVal busy_ = (T2 = (T1 = Get(P0->V[1], A.hold_), Truthy(T1) ? FVal((!Same(Get(Get(P0->V[1], A.hold_), A.who_), P0->V[2]))) : T1), Truthy(T2) ? FVal((Lt((T3 = Get(P0->V[0], A.slots_), Truthy(T3) ? T3 : FVal(1.)), 2.))) : T2);
	return Obj({{A.v_, v_}, {A.ok_, FVal(((Same(Get(j_, A.t_), FVal(true))) && !Truthy(busy_)))}, {A.why_, (Truthy(busy_) ? Cat({V(K[5217]), Send(P->W_, A.name_, {P0->V[3], Get(Get(P0->V[1], A.hold_), A.who_)})}) : ((Same(Get(j_, A.t_), FVal(true))) ? Null : (T5 = (T4 = GetAt(Do(F_whyNot, {Get(v_, A.when_), P0->V[4]}), FVal(0.)), IsNil(T4) ? FVal() : Get(T4, A.text_)), Truthy(T5) ? T5 : Do(F_condText, {Get(v_, A.when_)}))))}});
}

/* line 4026 */
static FVal F_fn_2429(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((((Same(Get(Get(q_, A.v_), A.part_), Get(Get(P0->V[0], A.v_), A.part_))) && (Same(Get(Get(q_, A.v_), A.key_), Get(Get(P0->V[0], A.v_), A.key_)))) && (Same(Get(Get(q_, A.v_), A.gesture_), Get(Get(P0->V[0], A.v_), A.gesture_)))));
}

/* twins, line 4026 */
static FVal F_twins_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4943 = NewEnv(P0, 1);
	E4943->V[0] = C[0];
	return Send(P0->V[5], A.filter_, {Fn(F_fn_2429, E4943)});
}

/* line 4027 */
static FVal F_fn_2431(const FCall& C)
{
	const FVal& q_ = C[0];
	return Get(q_, A.ok_);
}

/* line 4027 */
static FVal F_fn_2430(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& o_ = C[0];
	return FVal((Same(o_, (T1 = Send(Call(P0->V[6], {o_}), A.find_, {Fn(F_fn_2431, P0)}), Truthy(T1) ? T1 : GetAt(Call(P0->V[6], {o_}), 0.)))));
}

/* offersOf, line 4022 */
FVal F_offersOf(const FCall& C)
{
	FEnvPtr E4940 = NewEnv(nullptr, 7);
	E4940->V[0] = C[0];
	E4940->V[1] = C[1];
	E4940->V[2] = C[2];
	E4940->V[3] = Get(P->S_, A.world_);
	E4940->V[4] = Obj({{A.w_, E4940->V[3]}, {A.who_, E4940->V[2]}, {A.target_, Do(F_foeOf, {E4940->V[3]})}});
	E4940->V[5] = Send(Send(Get(E4940->V[0], A.verbs_), A.filter_, {Fn(F_fn_2427, E4940)}), A.map_, {Fn(F_fn_2428, E4940)});
	E4940->V[6] = Fn(F_twins_2, E4940);
	return Send(E4940->V[5], A.filter_, {Fn(F_fn_2430, E4940)});
}

/* log, line 4030 */
static FVal F_log_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	double D1 = 0;
	const FVal& t_ = C[0];
	const FVal& bad_ = C[1];
	return Obj({{A.t_, t_}, {A.bad_, bad_}, {A.who_, P0->V[2]}, {A.k_, FVal((D1 = DateNow(), D1 + RandomNow()))}, {A.fence_, Get(P0->V[3], A.fence_)}});
}

/* end, line 4030 */
static FVal F_end_9(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& p_ = C[0];
	return Do(F_setUi, {V(A.object_), P0->V[0], FObjB().Set(A.hold_, Null).Spread(p_).Set(A.log_, Send(FArrB().Spread((T1 = Get(p_, A.log_), Truthy(T1) ? T1 : NewArr())).Spread(Get(P0->V[3], A.log_)).End(), A.slice_, {FVal(0.), FVal(30.)})).End()});
}

/* line 4032 */
static FVal F_fn_2432(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& p_ = C[0];
	return FVal((!Same(Get(p_, A.part_), Get(P1->V[1], A.pair_))));
}

/* line 4032 */
static FVal F_fn_2433(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Le((Num(P0->V[1]) - Num(Get(p_, A.at_))), (Add(Get(P0->V[0], A.within_), FVal(1e-09))))));
}

/* line 4032 */
static FVal F_fn_2435(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.part_), P0->V[0])));
}

/* line 4032 */
static FVal F_fn_2434(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4953 = NewEnv(P0, 1);
	E4953->V[0] = C[0];
	return Send(P0->V[2], A.some_, {Fn(F_fn_2435, E4953)});
}

/* line 4032 */
static FVal F_fn_2436(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return FVal((!Same(Get(s_, A.id_), Get(P1->V[3], A.state_))));
}

/* line 4032 */
static FVal F_fn_2437(const FCall& C)
{
	const FVal& p_ = C[0];
	return Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(p_, A.who_)});
}

/* line 4032 */
static FVal F_fn_2438(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), Get(P1->V[1], A.pair_))));
}

/* finishVerb, line 4029 */
FVal F_finishVerb(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10;
	FEnvPtr E4947 = NewEnv(nullptr, 4);
	E4947->V[0] = C[0];
	const FVal& r_ = C[1];
	E4947->V[1] = C[2];
	E4947->V[2] = C[3];
	const FVal& again_ = C[4];
	E4947->V[3] = Do(F_objUi, {E4947->V[0], r_});
	FVal log_ = Fn(F_log_1, E4947);
	FVal end_ = Fn(F_end_9, E4947);
	if (Truthy(again_))
	{
		return Call(end_, {Obj({{A.log_, Arr({Call(log_, {Cat({V(K[47]), Get(E4947->V[1], A.title_), V(K[5218])})})})}})});
	}
	if (Truthy(Get(E4947->V[1], A.pair_)))
	{
		FEnvPtr E4950 = NewEnv(E4947, 3);
		E4950->V[0] = Get(r_, A.together_);
		E4950->V[1] = Get(E4947->V[3], A.clock_);
		FVal press_ = FArrB().Spread(Send(Get(E4947->V[3], A.press_), A.filter_, {Fn(F_fn_2432, E4950)})).Add(Obj({{A.part_, Get(E4947->V[1], A.pair_)}, {A.at_, E4950->V[1]}, {A.who_, E4947->V[2]}})).End();
		E4950->V[2] = Send(press_, A.filter_, {Fn(F_fn_2433, E4950)});
		FVal done_ = Send(Get(E4950->V[0], A.parts_), A.every_, {Fn(F_fn_2434, E4950)});
		if (Truthy(done_))
		{
			FVal to_ = (T3 = (T1 = Get(E4947->V[1], A.to_), Truthy(T1) ? T1 : (T2 = Send(Get(r_, A.states_), A.find_, {Fn(F_fn_2436, E4950)}), IsNil(T2) ? FVal() : Get(T2, A.id_))), Truthy(T3) ? T3 : Get(E4947->V[3], A.state_));
			FVal res_ = Do(F_keep, {Do(F_commit, {Get(r_, A.title_), Get(P->S_, A.world_), FArrB().Spread((T4 = Get(E4947->V[1], A.do_), Truthy(T4) ? T4 : NewArr())).Add(Obj({{A.do_, V(A.object_set_)}, {A.object_, E4947->V[0]}, {A.state_, to_}})).End(), Obj({{A.who_, E4947->V[2]}}), V(A.interactions_)})});
			if (!Truthy(Get(res_, A.ok_)))
			{
				return Call(end_, {Obj({{A.log_, Arr({Call(log_, {Cat({Get(E4947->V[1], A.title_), V(K[458]), (T5 = Get(res_, A.say_), Truthy(T5) ? T5 : GetAt(P->WHY_, Get(res_, A.why_))), V(K[5219]), Send(Get(r_, A.title_), A.toLowerCase_, {}), V(K[5220])}), FVal(true)})})}})});
			}
			return Call(end_, {Obj({{A.press_, NewArr()}, {A.marks_, FArrB().Spread((T6 = Get(E4947->V[3], A.marks_), Truthy(T6) ? T6 : NewArr())).Add(Obj({{A.part_, Get(E4947->V[1], A.pair_)}, {A.at_, E4950->V[1]}, {A.win_, FVal(true)}})).End()}, {A.log_, Arr({Call(log_, {Cat({V(K[5221]), Get(E4950->V[0], A.within_), V(K[5222]), Do(F_words, {to_}), V(K[5223]), Send(Do(F_uniq, {Send(E4950->V[2], A.map_, {Fn(F_fn_2437, E4950)})}), A.join_, {V(K[215])}), V(K[10])})})})}})});
		}
		return Call(end_, {Obj({{A.press_, press_}, {A.marks_, FArrB().Spread((T7 = Get(E4947->V[3], A.marks_), Truthy(T7) ? T7 : NewArr())).Add(Obj({{A.part_, Get(E4947->V[1], A.pair_)}, {A.at_, E4950->V[1]}})).End()}, {A.log_, Arr({Call(log_, {Cat({Get(Send(Get(r_, A.parts_), A.find_, {Fn(F_fn_2438, E4950)}), A.title_), V(K[5224]), Do(F_fmt, {E4950->V[1], FVal(1.)}), V(K[5225]), Get(E4950->V[0], A.within_), V(K[5226])})})})}})});
	}
	if (!IsNil(Get(E4947->V[1], A.chance_)))
	{
		FVal rng_ = Do(F_stream, {(Add(Get(Get(P->S_, A.world_), A.seed_), FVal((LenN(Get(E4947->V[3], A.log_)) * 31.))))});
		FVal q_ = Call(rng_, {});
		if ((Ge(q_, Get(E4947->V[1], A.chance_))))
		{
			return Call(end_, {Obj({{A.log_, Arr({Call(log_, {Cat({V(K[47]), Get(E4947->V[1], A.title_), V(K[5227]), Do(F_fmt, {q_, FVal(2.)}), V(K[3552]), Do(F_fmt, {Get(E4947->V[1], A.chance_), FVal(2.)}), V(K[5228]), Do(F_words, {Get(E4947->V[3], A.state_)}), V(K[10])}), FVal(true)})})}})});
		}
	}
	FVal was_ = Get(E4947->V[3], A.state_);
	FVal stock_ = ((Lt(Get(E4947->V[1], A.stock_), 0.)) ? (Add(Get(E4947->V[3], A.stock_), Get(E4947->V[1], A.stock_))) : ((Gt(Get(E4947->V[1], A.stock_), 0.)) ? Get(E4947->V[1], A.stock_) : Get(E4947->V[3], A.stock_)));
	FVal state_ = ((((Lt(Get(E4947->V[1], A.stock_), 0.)) && (Lt(stock_, (-Num(Get(E4947->V[1], A.stock_)))))) && Truthy(Get(E4947->V[1], A.empty_))) ? Get(E4947->V[1], A.empty_) : (T8 = Get(E4947->V[1], A.to_), Truthy(T8) ? T8 : was_));
	FVal list_ = FArrB().Spread((T9 = Get(E4947->V[1], A.do_), Truthy(T9) ? T9 : NewArr())).Spread((((Lt(Get(E4947->V[1], A.stock_), 0.)) && Truthy(Get(r_, A.stock_))) ? Arr({Obj({{A.do_, V(A.item_give_)}, {A.item_, Get(Get(r_, A.stock_), A.item_)}, {A.count_, FVal((-Num(Get(E4947->V[1], A.stock_))))}})}) : NewArr())).Spread((((!Same(state_, was_)) || (!Same(stock_, Get(E4947->V[3], A.stock_)))) ? Arr({Obj({{A.do_, V(A.object_set_)}, {A.object_, E4947->V[0]}, {A.state_, state_}, {A.stock_, stock_}})}) : NewArr())).End();
	FVal res_ = Do(F_keep, {Do(F_commit, {Cat({Get(E4947->V[1], A.title_), V(K[458]), Get(r_, A.title_)}), Get(P->S_, A.world_), list_, Obj({{A.who_, E4947->V[2]}}), V(A.interactions_)})});
	if (!Truthy(Get(res_, A.ok_)))
	{
		return Call(end_, {Obj({{A.log_, Arr({Call(log_, {Cat({Get(E4947->V[1], A.title_), V(K[458]), (T10 = Get(res_, A.say_), Truthy(T10) ? T10 : GetAt(P->WHY_, Get(res_, A.why_))), V(K[5219]), Send(Get(r_, A.title_), A.toLowerCase_, {}), V(K[5220])}), FVal(true)})})}})});
	}
	Call(end_, {Obj({{A.last_, Obj({{A.v_, E4947->V[1]}, {A.who_, E4947->V[2]}})}, {A.log_, Arr({Call(log_, {Cat({Send(P->W_, A.name_, {Get(P->S_, A.world_), E4947->V[2]}), V(K[458]), Get(E4947->V[1], A.title_), ((!Same(state_, was_)) ? Cat({V(K[5229]), Do(F_words, {state_}), V(K[5230])}) : V(K[5])), ((Lt(Get(E4947->V[1], A.stock_), 0.)) ? Cat({V(K[1513]), Do(F_fmt, {stock_}), V(K[5231])}) : V(K[5])), V(K[10])})})})}})});
	return FVal();
}

/* stop, line 4040 */
static FVal F_stop_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	Send(W.window_, A.removeEventListener_, {V(A.pointerup_), P0->V[1]});
	Send(W.window_, A.removeEventListener_, {V(A.keyup_), P0->V[1]});
	FVal c_ = Do(F_objUi, {P1->V[1], P1->V[2]});
	if ((Truthy(Get(c_, A.hold_)) && (Same(Get(c_, A.fence_), P0->V[0]))))
	{
		Do(F_setUi, {V(A.object_), P1->V[1], Obj({{A.hold_, Null}, {A.log_, FArrB().Add(Obj({{A.t_, Cat({Send(P->W_, A.name_, {Get(P->S_, A.world_), P1->V[3]}), V(K[5232]), Do(F_fmt, {Get(Get(c_, A.hold_), A.t_), FVal(1.)}), V(K[5233])})}, {A.bad_, FVal(true)}, {A.who_, P1->V[3]}, {A.k_, FVal(DateNow())}})).Spread(Get(c_, A.log_)).End()}})});
	}
	return FVal();
}

/* down, line 4040 */
static FVal F_down_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4961 = NewEnv(P0, 2);
	const FVal& e_ = C[0];
	Send(e_, A.preventDefault_, {});
	if ((!Truthy(Get(P0->V[0], A.ok_)) || Truthy(Get(P0->V[4], A.hold_))))
	{
		return FVal();
	}
	if (!Is(Get(P0->V[5], A.gesture_), A.hold_))
	{
		return Do(F_finishVerb, {P0->V[1], P0->V[2], P0->V[5], P0->V[3]});
	}
	E4961->V[0] = (Add(Get(P0->V[4], A.fence_), FVal(1.)));
	Do(F_setUi, {V(A.object_), P0->V[1], Obj({{A.hold_, Obj({{A.v_, Get(P0->V[5], A.id_)}, {A.who_, P0->V[3]}, {A.t_, FVal(0.)}})}, {A.fence_, E4961->V[0]}})});
	E4961->V[1] = Fn(F_stop_2, E4961);
	Send(W.window_, A.addEventListener_, {V(A.pointerup_), E4961->V[1]});
	Send(W.window_, A.addEventListener_, {V(A.keyup_), E4961->V[1]});
	return FVal();
}

/* line 4041 */
static FVal F_fn_2439(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if (((Is(Get(e_, A.key_), A.Enter_) || Is(Get(e_, A.key_), K[6])) && !Truthy(Get(e_, A.repeat_))))
	{
		Call(P0->V[6], {e_});
	}
	return FVal();
}

/* Prompt, line 4039 */
FVal F_Prompt(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E4960 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E4960->V[0] = Get(Q1, A.o_);
	E4960->V[1] = Get(Q1, A.id_);
	E4960->V[2] = Get(Q1, A.r_);
	E4960->V[3] = Get(Q1, A.who_);
	E4960->V[4] = Do(F_objUi, {E4960->V[1], E4960->V[2]});
	const FVal Q2 = E4960->V[0];
	E4960->V[5] = Get(Q2, A.v_);
	FVal mine_ = FVal(((Same((T1 = Get(E4960->V[4], A.hold_), IsNil(T1) ? FVal() : Get(T1, A.v_)), Get(E4960->V[5], A.id_))) && (Same(Get(Get(E4960->V[4], A.hold_), A.who_), E4960->V[3]))));
	E4960->V[6] = Fn(F_down_2, E4960);
	return Do(F_html, {Tpl(1085), Do(F_cx, {V(A.prompt_), (!Truthy(Get(E4960->V[0], A.ok_)) ? V(A.shut_) : FVal(false)), (Truthy(mine_) ? V(A.held_) : mine_)}), Cat({V(K[5236]), Get(E4960->V[5], A.id_), V(K[192]), E4960->V[3]}), E4960->V[6], Fn(F_fn_2439, E4960), (T2 = Get(E4960->V[0], A.why_), Truthy(T2) ? T2 : FVal()), Get(E4960->V[5], A.key_), (Is(Get(E4960->V[5], A.gesture_), A.hold_) ? Do(F_html, {Tpl(1086), FVal((100. - (Truthy(mine_) ? ((Num(Get(Get(E4960->V[4], A.hold_), A.t_)) / Num(Get(E4960->V[5], A.seconds_))) * 100.) : 0.)))}) : FVal(false)), Get(E4960->V[5], A.title_), (Is(Get(E4960->V[5], A.gesture_), A.hold_) ? Do(F_html, {Tpl(1087), Do(F_fmt, {Get(E4960->V[5], A.seconds_), FVal(1.)}), (!IsNil(Get(E4960->V[5], A.chance_)) ? Cat({V(K[1346]), Do(F_pct, {Get(E4960->V[5], A.chance_), FVal(0.)})}) : V(K[5]))}) : FVal(false)), (T3 = Get(E4960->V[0], A.why_), Truthy(T3) ? Do(F_html, {Tpl(1088), Get(E4960->V[0], A.why_)}) : T3)});
}

/* line 4044 */
static FVal F_fn_2440(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), Get(P0->V[2], A.state_))));
}

/* line 4045 */
static FVal F_fn_2442(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(Get(P0->V[0], A.hold_), A.v_))));
}

/* line 4045 */
static FVal F_fn_2441(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4966 = NewEnv(P0, 1);
	const FVal& dt_ = C[0];
	E4966->V[0] = Do(F_objUi, {P0->V[0], P0->V[1]});
	FVal n_ = Obj({{A.clock_, (Add(Get(E4966->V[0], A.clock_), dt_))}});
	if (Truthy(Get(E4966->V[0], A.hold_)))
	{
		FVal v_ = Send(Get(P0->V[1], A.verbs_), A.find_, {Fn(F_fn_2442, E4966)});
		FVal t_ = (Add(Get(Get(E4966->V[0], A.hold_), A.t_), dt_));
		if ((Ge(t_, Get(v_, A.seconds_))))
		{
			AssignAll({E4966->V[0], n_});
			return Do(F_finishVerb, {P0->V[0], P0->V[1], v_, Get(Get(E4966->V[0], A.hold_), A.who_)});
		}
		Put(n_, A.hold_, FObjB().Spread(Get(E4966->V[0], A.hold_)).Set(A.t_, t_).End());
	}
	Do(F_setUi, {V(A.object_), P0->V[0], n_});
	return FVal();
}

/* line 4046 */
static FVal F_fn_2443(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return Obj({{A.id_, Get(s_, A.id_)}, {A.x_, Get(s_, A.x_)}, {A.y_, Get(s_, A.y_)}, {A.w_, FVal(150.)}, {A.sel_, FVal((Same(Get(P0->V[2], A.pick_), (Add(V(K[4320]), Get(s_, A.id_))))))}, {A.tone_, ((Same(Get(s_, A.id_), Get(P0->V[2], A.state_))) ? V(K[4306]) : V(K[390]))}, {A.el_, Do(F_html, {Tpl(1089), Do(F_cx, {V(A.stnode_), ((Same(Get(s_, A.id_), Get(P0->V[2], A.state_))) ? V(A.now_) : FVal(false))}), ((Same(Get(s_, A.id_), Get(P0->V[1], A.starts_))) ? Do(F_html, {Tpl(1090)}) : FVal(false)), Get(s_, A.title_)})}});
}

/* line 4046 */
static FVal F_fn_2446(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((!Same(Get(s_, A.id_), P0->V[0])));
}

/* line 4046 */
static FVal F_fn_2447(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& q_ = C[0];
	return (T1 = Send(Get(q_, A.from_), A.includes_, {P0->V[0]}), Truthy(T1) ? FVal((Same((T2 = Get(q_, A.to_), Truthy(T2) ? T2 : Get(q_, A.empty_)), P0->V[1]))) : T1);
}

/* line 4046 */
static FVal F_fn_2448(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), P0->V[2])));
}

/* line 4046 */
static FVal F_fn_2449(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), P0->V[0])));
}

/* d, line 4046 */
static FVal F_d_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	const FVal& q_ = C[1];
	double bend_ = (Truthy(P0->V[5]) ? (74. + (Num(P0->V[4]) * 20.)) : ((Num(P0->V[4]) - ((LenN(P0->V[3]) - 1.) / 2.)) * 34.));
	double mx_ = (Num((Add(Get(p_, A.x_), Get(q_, A.x_)))) / 2.);
	double my_ = ((Num((Add(Get(p_, A.y_), Get(q_, A.y_)))) / 2.) + bend_);
	return (Truthy(P0->V[5]) ? Cat({V(A.M_), Get(p_, A.x_), V(K[6]), Get(p_, A.y_), V(A.C_), (Add(Get(p_, A.x_), FVal(60.))), V(K[6]), (Add(Get(p_, A.y_), FVal((bend_ * 1.3)))), V(K[6]), FVal((Num(Get(q_, A.x_)) - 60.)), V(K[6]), (Add(Get(q_, A.y_), FVal((bend_ * 1.3)))), V(K[6]), Get(q_, A.x_), V(K[6]), Get(q_, A.y_)}) : Cat({V(A.M_), Get(p_, A.x_), V(K[6]), Get(p_, A.y_), V(A.Q_), FVal(mx_), V(K[6]), FVal((my_ + (bend_ * 0.6))), V(K[6]), Get(q_, A.x_), V(K[6]), Get(q_, A.y_)}));
}

/* line 4046 */
static FVal F_fn_2450(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Do(F_setUi, {V(A.object_), P2->V[0], Obj({{A.pick_, (Add(V(K[5244]), Get(P1->V[0], A.id_)))}})});
}

/* line 4046 */
static FVal F_fn_2445(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	FEnvPtr E4972 = NewEnv(P0, 6);
	E4972->V[0] = C[0];
	const FVal& i_ = C[1];
	E4972->V[1] = (T1 = Get(P0->V[0], A.to_), Truthy(T1) ? T1 : Get(P0->V[0], A.empty_));
	if ((!Truthy(E4972->V[1]) && !Truthy(Get(P0->V[0], A.pair_))))
	{
		return Null;
	}
	E4972->V[2] = (Truthy(Get(P0->V[0], A.pair_)) ? (T2 = Send(Get(P1->V[1], A.states_), A.find_, {Fn(F_fn_2446, E4972)}), IsNil(T2) ? FVal() : Get(T2, A.id_)) : E4972->V[1]);
	E4972->V[3] = Send(Get(P1->V[1], A.verbs_), A.filter_, {Fn(F_fn_2447, E4972)});
	E4972->V[4] = Send(E4972->V[3], A.indexOf_, {P0->V[0]});
	E4972->V[5] = FVal((T3 = Send(Get(P1->V[1], A.states_), A.findIndex_, {Fn(F_fn_2448, E4972)}), Lt(T3, Send(Get(P1->V[1], A.states_), A.findIndex_, {Fn(F_fn_2449, E4972)}))));
	return Obj({{A.id_, (Add((Add(Get(P0->V[0], A.id_), V(K[31]))), E4972->V[0]))}, {A.a_, E4972->V[0]}, {A.b_, E4972->V[2]}, {A.ap_, V(A.out_)}, {A.bp_, V(A.in_)}, {A.sel_, FVal((Same(Get(P1->V[2], A.pick_), (Add(V(K[5244]), Get(P0->V[0], A.id_))))))}, {A.tone_, V(K[5245])}, {A.d_, Fn(F_d_3, E4972)}, {A.label_, (Truthy(i_) ? Null : Do(F_html, {Tpl(1091), Do(F_cx, {V(A.econd_), ((Same(Get(P1->V[2], A.pick_), (Add(V(K[5244]), Get(P0->V[0], A.id_))))) ? V(A.on_) : FVal(false))}), Cat({V(K[5246]), FVal((Truthy(E4972->V[5]) ? ((74. + (Num(E4972->V[4]) * 20.)) * 0.97) : ((Num(E4972->V[4]) - ((LenN(E4972->V[3]) - 1.) / 2.)) * 42.))), V(K[5247])}), Fn(F_fn_2450, E4972), Get(P0->V[0], A.key_), Get(P0->V[0], A.title_)}))}});
}

/* line 4046 */
static FVal F_fn_2444(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4971 = NewEnv(P0, 1);
	E4971->V[0] = C[0];
	return Send(Send(Get(E4971->V[0], A.from_), A.map_, {Fn(F_fn_2445, E4971)}), A.filter_, {W.Boolean_});
}

/* line 4047 */
static FVal F_fn_2453(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal((Same(Get(Get(o_, A.v_), A.part_), Get(P0->V[0], A.id_))));
}

/* line 4047 */
static FVal F_fn_2452(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	return Send(Do(F_offersOf, {P1->V[1], P1->V[2], q_}), A.some_, {Fn(F_fn_2453, P0)});
}

/* line 4047 */
static FVal F_fn_2456(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(P2->V[0], A.id_))));
}

/* line 4047 */
static FVal F_fn_2455(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	FVal z_ = Send(Get(d_, A.parts_), A.find_, {Fn(F_fn_2456, P0)});
	Put(z_, A.x_, FVal(JsRound(Num(Do(F_clamp, {FVal((((Num(Get(P0->V[0], A.x_)) - Num(Get(P1->V[0], A.left_))) / Num(Get(P1->V[0], A.width_))) * 100.)), FVal(2.), FVal(98.)})))));
	Put(z_, A.y_, FVal(JsRound(Num(Do(F_clamp, {FVal((((Num(Get(P0->V[0], A.y_)) - Num(Get(P1->V[0], A.top_))) / Num(Get(P1->V[0], A.height_))) * 100.)), FVal(2.), FVal(98.)})))));
	return FVal();
}

/* move, line 4047 */
static FVal F_move_25(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E4983 = NewEnv(P0, 1);
	E4983->V[0] = C[0];
	return Do(F_change, {V(A.object_), P2->V[0], V(K[5256]), Fn(F_fn_2455, E4983), (Add(P2->V[0], Get(P1->V[0], A.id_)))});
}

/* line 4047 */
static FVal F_fn_2454(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4982 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	Do(F_setUi, {V(A.object_), P1->V[0], Obj({{A.pick_, (Add(V(K[5253]), Get(P0->V[0], A.id_)))}})});
	E4982->V[0] = Send(Get(Get(e_, A.currentTarget_), A.parentElement_), A.getBoundingClientRect_, {});
	Do(F_drag, {e_, Obj({{A.threshold_, FVal(3.)}, {A.cursor_, V(A.move_)}, {A.move_, Fn(F_move_25, E4982)}})});
	return FVal();
}

/* line 4047 */
static FVal F_fn_2451(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4979 = NewEnv(P0, 1);
	E4979->V[0] = C[0];
	FVal has_ = Send(Arr({P0->V[3], P0->V[4]}), A.some_, {Fn(F_fn_2452, E4979)});
	return Do(F_html, {Tpl(1093), Get(E4979->V[0], A.id_), Do(F_cx, {V(A.hot_), (Truthy(has_) ? V(A.live_) : has_), ((Same(Get(P0->V[2], A.pick_), (Add(V(K[5253]), Get(E4979->V[0], A.id_))))) ? V(A.on_) : FVal(false))}), Cat({V(K[3012]), Get(E4979->V[0], A.x_), V(K[5254]), Get(E4979->V[0], A.y_), V(K[29])}), Get(E4979->V[0], A.title_), (Add(Get(E4979->V[0], A.title_), V(K[5255]))), Fn(F_fn_2454, E4979)});
}

/* line 4048 */
static FVal F_fn_2459(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal((Same(Get(Get(o_, A.v_), A.part_), Get(P0->V[0], A.id_))));
}

/* line 4048 */
static FVal F_fn_2458(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4987 = NewEnv(P0, 1);
	E4987->V[0] = C[0];
	return Arr({E4987->V[0], Send(P0->V[1], A.filter_, {Fn(F_fn_2459, E4987)})});
}

/* line 4048 */
static FVal F_fn_2460(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal l_ = ItemAt(Q1, 1);
	return FVal(LenN(l_));
}

/* line 4048 */
static FVal F_fn_2462(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& o_ = C[0];
	return Do(F_html, {Tpl(1097), P->Prompt_, Get(Get(o_, A.v_), A.id_), o_, P1->V[0], P1->V[1], P0->V[0]});
}

/* line 4048 */
static FVal F_fn_2461(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal p_ = ItemAt(Q1, 0);
	FVal l_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(1096), Get(p_, A.id_), Get(p_, A.title_), Send(l_, A.map_, {Fn(F_fn_2462, P0)})});
}

/* line 4048 */
static FVal F_fn_2457(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4986 = NewEnv(P0, 2);
	E4986->V[0] = C[0];
	E4986->V[1] = Do(F_offersOf, {P0->V[1], P0->V[2], E4986->V[0]});
	FVal by_ = Send(Send(Get(P0->V[1], A.parts_), A.map_, {Fn(F_fn_2458, E4986)}), A.filter_, {Fn(F_fn_2460, E4986)});
	return Do(F_html, {Tpl(1095), E4986->V[0], P->Face_, E4986->V[0], FVal(30.), Send(P->W_, A.name_, {Get(P->S_, A.world_), E4986->V[0]}), Send(by_, A.map_, {Fn(F_fn_2461, E4986)}), (!Truthy(LenN(by_)) ? Do(F_html, {Tpl(1098)}) : FVal(false))});
}

/* line 4049 */
static FVal F_fn_2463(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return Do(F_setUi, {V(A.object_), P0->V[0], Obj({{A.pick_, (Truthy(GetAt(l_, 0.)) ? (Add(V(K[4320]), GetAt(l_, 0.))) : Null)}})});
}

/* line 4049 */
static FVal F_fn_2466(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(P0->V[0], A.id_))));
}

/* line 4049 */
static FVal F_fn_2465(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	for (FIter Q1(P0->V[0]); Q1.Next();)
	{
		FEnvPtr E4995 = NewEnv(P0, 1);
		E4995->V[0] = Q1.Value;
		FVal s_ = Send(Get(d_, A.states_), A.find_, {Fn(F_fn_2466, E4995)});
		Put(s_, A.x_, Get(E4995->V[0], A.x_));
		Put(s_, A.y_, Get(E4995->V[0], A.y_));
	}
	return FVal();
}

/* line 4049 */
static FVal F_fn_2464(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4993 = NewEnv(P0, 1);
	E4993->V[0] = C[0];
	return Do(F_change, {V(A.object_), P0->V[0], V(K[5263]), Fn(F_fn_2465, E4993), (Add(P0->V[0], V(A.mv_)))});
}

/* line 4049 */
static FVal F_fn_2467(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	return Do(F_setUi, {V(A.object_), P0->V[0], Obj({{A.pick_, (Add(V(K[5244]), GetAt(Send(w_, A.split_, {V(K[31])}), 0.)))}})});
}

/* line 4049 */
static FVal F_fn_2470(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), (Add(V(A.state__), P0->V[0])))));
}

/* line 4049 */
static FVal F_fn_2471(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return FVal((Same(Get(v_, A.id_), (Add(V(A.verb__), P0->V[0])))));
}

/* line 4049 */
static FVal F_fn_2469(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E5000 = NewEnv(P0, 1);
	const FVal& d_ = C[0];
	if (!Truthy(P0->V[1]))
	{
		FEnvPtr E5001 = NewEnv(E5000, 1);
		E5001->V[0] = FVal(1.);
		while (Truthy(Send(Get(d_, A.states_), A.some_, {Fn(F_fn_2470, E5001)})))
		{
			Step(E5001->V[0], 1, false);
		}
		(P0->V[1] = (Add(V(A.state__), E5001->V[0])));
		(T1 = Get(d_, A.states_), Send(T1, A.push_, {Obj({{A.id_, P0->V[1]}, {A.title_, V(K[5265])}, {A.x_, FVal(JsRound(Num((T3 = (T2 = P0->V[2], IsNil(T2) ? FVal() : Get(T2, A.x_)), IsNil(T3) ? FVal(300.) : T3))))}, {A.y_, FVal(JsRound(Num((T5 = (T4 = P0->V[2], IsNil(T4) ? FVal() : Get(T4, A.y_)), IsNil(T5) ? FVal(100.) : T5))))}})}));
	}
	E5000->V[0] = FVal(1.);
	while (Truthy(Send(Get(d_, A.verbs_), A.some_, {Fn(F_fn_2471, E5000)})))
	{
		Step(E5000->V[0], 1, false);
	}
	(P0->V[3] = (Add(V(A.verb__), E5000->V[0])));
	Send(Get(d_, A.verbs_), A.push_, {Obj({{A.id_, P0->V[3]}, {A.title_, V(K[1679])}, {A.part_, Get(GetAt(Get(d_, A.parts_), 0.), A.id_)}, {A.from_, Arr({P0->V[0]})}, {A.to_, P0->V[1]}, {A.key_, V(A.E_)}, {A.gesture_, V(A.tap_)}, {A.do_, NewArr()}})});
	return FVal();
}

/* line 4049 */
static FVal F_fn_2468(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4999 = NewEnv(P0, 4);
	E4999->V[0] = C[0];
	const FVal& __ = C[1];
	E4999->V[1] = C[2];
	E4999->V[2] = C[3];
	E4999->V[3] = FVal();
	Do(F_change, {V(A.object_), P0->V[0], V(K[5264]), Fn(F_fn_2469, E4999)});
	Do(F_setUi, {V(A.object_), P0->V[0], Obj({{A.pick_, (Add(V(K[5244]), E4999->V[3]))}})});
	return FVal();
}

/* line 4049 */
static FVal F_fn_2474(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return FVal((!Same(Get(v_, A.id_), P0->V[0])));
}

/* line 4049 */
static FVal F_fn_2473(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.verbs_, Send(Get(d_, A.verbs_), A.filter_, {Fn(F_fn_2474, P0)}));
	return FVal();
}

/* line 4049 */
static FVal F_fn_2476(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((!Same(Get(s_, A.id_), P0->V[0])));
}

/* line 4049 */
static FVal F_fn_2478(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& f_ = C[0];
	return FVal((!Same(f_, P0->V[0])));
}

/* line 4049 */
static FVal F_fn_2477(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return FObjB().Spread(v_).Set(A.from_, Send(Get(v_, A.from_), A.filter_, {Fn(F_fn_2478, P0)})).Set(A.to_, ((Same(Get(v_, A.to_), P0->V[0])) ? FVal() : Get(v_, A.to_))).End();
}

/* line 4049 */
static FVal F_fn_2479(const FCall& C)
{
	const FVal& v_ = C[0];
	return FVal(LenN(Get(v_, A.from_)));
}

/* line 4049 */
static FVal F_fn_2475(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.states_, Send(Get(d_, A.states_), A.filter_, {Fn(F_fn_2476, P0)}));
	Put(d_, A.verbs_, Send(Send(Get(d_, A.verbs_), A.map_, {Fn(F_fn_2477, P0)}), A.filter_, {Fn(F_fn_2479, P0)}));
	if ((Same(Get(d_, A.starts_), P0->V[0])))
	{
		Put(d_, A.starts_, Get(GetAt(Get(d_, A.states_), 0.), A.id_));
	}
	return FVal();
}

/* line 4049 */
static FVal F_fn_2472(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	if ((Is(Get(e_, A.key_), A.Delete_) || Is(Get(e_, A.key_), A.Backspace_)))
	{
		FEnvPtr E5005 = NewEnv(P0, 1);
		Send(e_, A.preventDefault_, {});
		Send(e_, A.stopPropagation_, {});
		const FVal Q1 = Send((T1 = Get(P0->V[2], A.pick_), Truthy(T1) ? T1 : V(K[5])), A.split_, {V(K[31])});
		const FVal Q2 = AsList(Q1);
		FVal k_ = ItemAt(Q2, 0);
		E5005->V[0] = ItemAt(Q2, 1);
		if (Is(k_, A.v_))
		{
			Do(F_change, {V(A.object_), P0->V[0], V(K[5266]), Fn(F_fn_2473, E5005)});
		}
		if ((Is(k_, A.s_) && (LenN(Get(P0->V[1], A.states_)) > 1.)))
		{
			Do(F_change, {V(A.object_), P0->V[0], V(K[5267]), Fn(F_fn_2475, E5005)});
		}
		Do(F_setUi, {V(A.object_), P0->V[0], Obj({{A.pick_, Null}})});
	}
	return FVal();
}

/* ObjStage, line 4043 */
FVal F_ObjStage(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E4964 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E4964->V[0] = Get(Q1, A.id_);
	E4964->V[1] = Get(Q1, A.r_);
	E4964->V[2] = Do(F_objUi, {E4964->V[0], E4964->V[1]});
	E4964->V[3] = Get(E4964->V[2], A.who_);
	E4964->V[4] = Do(F_partner, {E4964->V[3]});
	FVal st_ = (T1 = Send(Get(E4964->V[1], A.states_), A.find_, {Fn(F_fn_2440, E4964)}), Truthy(T1) ? T1 : GetAt(Get(E4964->V[1], A.states_), 0.));
	Do(F_useTicker, {(!!Truthy(Get(E4964->V[2], A.hold_)) ? FVal(true) : Get(E4964->V[2], A.run_)), Fn(F_fn_2441, E4964)});
	FVal nodes_ = Send(Get(E4964->V[1], A.states_), A.map_, {Fn(F_fn_2443, E4964)});
	FVal wires_ = Send(Get(E4964->V[1], A.verbs_), A.flatMap_, {Fn(F_fn_2444, E4964)});
	return Do(F_html, {Tpl(1092), P->RecArt_, E4964->V[1], FVal(168.), Send(Get(E4964->V[1], A.parts_), A.map_, {Fn(F_fn_2451, E4964)}), (T2 = st_, IsNil(T2) ? FVal() : Get(T2, A.title_)), (Truthy(Get(E4964->V[1], A.stock_)) ? Do(F_html, {Tpl(1094), P->RecArt_, Do(F_rec, {V(A.item_), Get(Get(E4964->V[1], A.stock_), A.item_)}), FVal(15.), Do(F_fmt, {Get(E4964->V[2], A.stock_)})}) : Null), Send(Do(F_uniq, {Arr({E4964->V[3], E4964->V[4]})}), A.map_, {Fn(F_fn_2457, E4964)}), P->Board_, (Add(V(K[5262]), E4964->V[0])), E4964->V[0], nodes_, wires_, FVal(false), Obj({{A.top_, FVal(18.)}, {A.side_, FVal(26.)}, {A.bottom_, FVal(20.)}}), Fn(F_fn_2463, E4964), Fn(F_fn_2464, E4964), Fn(F_fn_2467, E4964), Fn(F_fn_2468, E4964), Fn(F_fn_2472, E4964)});
}

/* line 4052 */
static FVal F_fn_2481(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	return FVal((!Same(k_, P0->V[0])));
}

/* line 4052 */
static FVal F_fn_2480(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	Put(n_, A.objects_, FromEntries(Send(Entries((T1 = Get(n_, A.objects_), Truthy(T1) ? T1 : NewObj())), A.filter_, {Fn(F_fn_2481, P0)})));
	return FVal();
}

/* reset, line 4052 */
static FVal F_reset_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	(Del(Get(Get(P->S_, A.ui_), A.st_), (Add(V(K[5268]), P0->V[0]))));
	Do(F_setWorld, {Fn(F_fn_2480, P0)});
	return FVal();
}

/* line 4053 */
static FVal F_fn_2482(const FCall& C)
{
	FVal T1;
	const FVal& l_ = C[0];
	return Do(F_html, {Tpl(1100), Get(l_, A.k_), Do(F_cx, {V(A.qh_), (T1 = Get(l_, A.bad_), Truthy(T1) ? V(A.bad_) : T1)}), P->Face_, Get(l_, A.who_), FVal(20.), Get(l_, A.t_)});
}

/* line 4053 */
static FVal F_fn_2483(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.object_), P0->V[0], Obj({{A.run_, FVal(!Truthy(Get(P0->V[2], A.run_)))}})});
}

/* line 4053 */
static FVal F_fn_2485(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.object_), P1->V[0], Obj({{A.clock_, (Add(Get(P1->V[2], A.clock_), P0->V[0]))}})});
}

/* line 4053 */
static FVal F_fn_2484(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5019 = NewEnv(P0, 1);
	E5019->V[0] = C[0];
	return Do(F_html, {Tpl(1103), E5019->V[0], Fn(F_fn_2485, E5019), E5019->V[0]});
}

/* line 4053 */
static FVal F_fn_2487(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), P0->V[0])));
}

/* line 4053 */
static FVal F_fn_2488(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.part_), P1->V[0])));
}

/* line 4053 */
static FVal F_fn_2489(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& m_ = C[0];
	return FVal((Same(Get(m_, A.part_), P1->V[0])));
}

/* line 4053 */
static FVal F_fn_2490(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1106), i_, Obj({{A.left_, Call(P0->V[0], {Get(m_, A.at_)})}, {K[237], (Truthy(Get(m_, A.win_)) ? V(K[2497]) : V(K[600]))}})});
}

/* items, line 4053 */
static FVal F_items_13(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	FEnvPtr E5023 = NewEnv(P0, 1);
	E5023->V[0] = C[0];
	const FVal& wide_ = C[1];
	FVal pr_ = Send(Get(P1->V[2], A.press_), A.find_, {Fn(F_fn_2488, E5023)});
	return Do(F_html, {Tpl(1104), (Truthy(pr_) ? Do(F_html, {Tpl(1105), Obj({{A.left_, Call(E5023->V[0], {Get(pr_, A.at_)})}, {A.width_, Call(wide_, {Get(pr_, A.at_), (Add(Get(pr_, A.at_), Get(P1->V[3], A.within_)))})}, {K[237], V(K[389])}})}) : pr_), Send(Send((T1 = Get(P1->V[2], A.marks_), Truthy(T1) ? T1 : NewArr()), A.filter_, {Fn(F_fn_2489, E5023)}), A.map_, {Fn(F_fn_2490, E5023)})});
}

/* line 4053 */
static FVal F_fn_2486(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E5021 = NewEnv(P0, 1);
	E5021->V[0] = C[0];
	return Obj({{A.id_, E5021->V[0]}, {A.h_, FVal(28.)}, {A.label_, (T1 = Send(Get(P0->V[1], A.parts_), A.find_, {Fn(F_fn_2487, E5021)}), IsNil(T1) ? FVal() : Get(T1, A.title_))}, {A.items_, Fn(F_items_13, E5021)}});
}

/* line 4053 */
static FVal F_fn_2491(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_finishVerb, {P0->V[0], P0->V[1], Get(Get(P0->V[2], A.last_), A.v_), Get(Get(P0->V[2], A.last_), A.who_), FVal(true)});
}

/* UseTab, line 4051 */
FVal F_UseTab(const FCall& C)
{
	FVal T1;
	FEnvPtr E5013 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E5013->V[0] = Get(Q1, A.id_);
	E5013->V[1] = Get(Q1, A.r_);
	E5013->V[2] = Do(F_objUi, {E5013->V[0], E5013->V[1]});
	E5013->V[3] = Get(E5013->V[1], A.together_);
	FVal reset_ = Fn(F_reset_2, E5013);
	return Do(F_html, {Tpl(1099), (Truthy(E5013->V[3]) ? V(K[5275]) : V(K[5276])), (Truthy(LenN(Get(E5013->V[2], A.log_))) ? Send(Get(E5013->V[2], A.log_), A.map_, {Fn(F_fn_2482, E5013)}) : Do(F_html, {Tpl(1101)})), (Truthy(E5013->V[3]) ? Do(F_html, {Tpl(1102), Fn(F_fn_2483, E5013), Do(F_icon, {(Truthy(Get(E5013->V[2], A.run_)) ? V(A.pause_) : V(A.play_))}), (Truthy(Get(E5013->V[2], A.run_)) ? V(K[5281]) : V(K[5282])), Do(F_fmt, {Get(E5013->V[2], A.clock_), FVal(1.)}), Send(Arr({FVal(4.), FVal(10.)}), A.map_, {Fn(F_fn_2484, E5013)}), P->Timeline_, FVal(JsMax({16., FMath::CeilToDouble(Num((Add(Get(E5013->V[2], A.clock_), FVal(3.)))))})), FVal(86.), Get(E5013->V[2], A.clock_), Send(Get(E5013->V[3], A.parts_), A.map_, {Fn(F_fn_2486, E5013)})}) : Do(F_html, {Tpl(1107), (T1 = Get(E5013->V[1], A.slots_), Truthy(T1) ? T1 : FVal(1.)), (Truthy(Get(E5013->V[2], A.hold_)) ? Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(Get(E5013->V[2], A.hold_), A.who_)}) : V(A.nobody_)), Get(E5013->V[2], A.fence_)})), FVal(!Truthy(Get(E5013->V[2], A.last_))), Fn(F_fn_2491, E5013), Do(F_icon, {V(A.refresh_)}), reset_, Do(F_icon, {V(A.undo_)})});
}

/* line 4057 */
static FVal F_fn_2492(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return (!Is(Get(k_, A.at_), A.on_) ? k_ : (Is(P0->V[2], A.store_) ? FObjB().Spread(k_).Set(A.at_, (Truthy(Get(P0->V[1], A.room_)) ? V(A.stored_) : V(A.waiting_))).End() : (Is(P0->V[2], A.drop_) ? FObjB().Spread(k_).Set(A.at_, V(A.floor_)).End() : k_)));
}

/* line 4057 */
static FVal F_fn_2493(const FCall& C)
{
	const FVal& k_ = C[0];
	return FVal(Is(Get(k_, A.at_), A.on_));
}

/* gone, line 4057 */
static FVal F_gone_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal kids_ = Send(Get(P0->V[1], A.kids_), A.map_, {Fn(F_fn_2492, P0)});
	Do(F_setUi, {V(A.support_), P0->V[0], (Is(P0->V[2], A.refuse_) ? Obj({{A.log_, Cat({V(K[5288]), FVal(LenN(Send(Get(P0->V[1], A.kids_), A.filter_, {Fn(F_fn_2493, P0)}))), V(K[5289])})}}) : Obj({{A.shelf_, V(A.gone_)}, {A.kids_, kids_}, {A.log_, (Is(P0->V[2], A.store_) ? (Truthy(Get(P0->V[1], A.room_)) ? V(K[5290]) : V(K[5291])) : V(K[5292]))}}))});
	return FVal();
}

/* line 4058 */
static FVal F_fn_2494(const FCall& C)
{
	const FVal& k_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1109), Get(k_, A.id_), (Add(V(K[5299]), Get(k_, A.at_))), Cat({V(K[3012]), FVal((64. + (Num(i_) * 96.))), V(A.px_)}), P->Art_, Get(k_, A.art_), FVal(54.)});
}

/* line 4058 */
static FVal F_fn_2495(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {V(A.object_), P0->V[0], V(A.on_remove_), (Is(v_, A.store_) ? FVal() : v_), V(K[5300])});
}

/* line 4058 */
static FVal F_fn_2496(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.support_), P0->V[0], Obj({{A.shelf_, (Is(Get(P0->V[1], A.shelf_), A.far_) ? V(A.there_) : V(A.far_))}, {A.log_, (Is(Get(P0->V[1], A.shelf_), A.far_) ? V(K[5304]) : V(K[5305]))}})});
}

/* line 4058 */
static FVal F_fn_2497(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.support_), P0->V[0], Obj({{A.room_, FVal(!Truthy(Get(P0->V[1], A.room_)))}})});
}

/* line 4058 */
static FVal F_fn_2498(const FCall& C)
{
	FEnv* const P0 = C.Env;
	(Del(Get(Get(P->S_, A.ui_), A.st_), (Add(V(K[5308]), P0->V[0]))));
	Do(F_redrawAll, {});
	return FVal();
}

/* SupportTab, line 4056 */
FVal F_SupportTab(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E5028 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E5028->V[0] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	E5028->V[1] = Do(F_uiOf, {V(A.support_), E5028->V[0], Obj({{A.shelf_, V(A.there_)}, {A.kids_, Arr({Obj({{A.id_, V(A.lantern_)}, {A.art_, V(A.lantern_)}, {A.at_, V(A.on_)}}), Obj({{A.id_, V(A.crate_)}, {A.art_, V(A.crate_)}, {A.at_, V(A.on_)}})})}, {A.room_, FVal(true)}, {A.log_, Null}})});
	E5028->V[2] = (T1 = Get(r_, A.on_remove_), Truthy(T1) ? T1 : V(A.store_));
	FVal gone_ = Fn(F_gone_1, E5028);
	return Do(F_html, {Tpl(1108), Do(F_cx, {V(A.shelfscene_), Get(E5028->V[1], A.shelf_)}), Send(Get(E5028->V[1], A.kids_), A.map_, {Fn(F_fn_2494, E5028)}), P->Seg_, E5028->V[2], Fn(F_fn_2495, E5028), Arr({Arr({V(A.store_), V(K[5301])}), Arr({V(A.drop_), V(K[5302])}), Arr({V(A.refuse_), V(K[5303])})}), FVal(Is(Get(E5028->V[1], A.shelf_), A.gone_)), Fn(F_fn_2496, E5028), Do(F_icon, {(Is(Get(E5028->V[1], A.shelf_), A.far_) ? V(A.eye_) : V(A.eyeoff_))}), (Is(Get(E5028->V[1], A.shelf_), A.far_) ? V(K[5306]) : V(K[5307])), FVal(!Is(Get(E5028->V[1], A.shelf_), A.there_)), gone_, Do(F_icon, {V(A.trash_)}), Do(F_cx, {V(A.chip_), (!Truthy(Get(E5028->V[1], A.room_)) ? V(A.on_) : FVal(false))}), Fn(F_fn_2497, E5028), Fn(F_fn_2498, E5028), Do(F_icon, {V(A.refresh_)}), (T2 = Get(E5028->V[1], A.log_), Truthy(T2) ? Do(F_html, {Tpl(1110), Get(E5028->V[1], A.log_)}) : T2)});
}

/* up, line 4061 */
static FVal F_up_20(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {P0->V[0], P0->V[1], l_, f_, (Truthy(m_) ? (Add(P0->V[1], m_)) : m_)});
}

/* act, line 4061 */
static FVal F_act_169(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.object_), P0->V[1], Obj({{A.pick_, Null}})});
}

/* line 4062 */
static FVal F_fn_2499(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return FVal((Same(Get(v_, A.id_), P1->V[4])));
}

/* line 4062 */
static FVal F_fn_2500(const FCall& C)
{
	const FVal& q_ = C[0];
	return Arr({Get(q_, A.id_), Get(q_, A.title_)});
}

/* line 4062 */
static FVal F_fn_2501(const FCall& C)
{
	const FVal& q_ = C[0];
	return Arr({q_, q_});
}

/* line 4062 */
static FVal F_fn_2503(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.verbs_), P1->V[0]), A.gesture_, P0->V[0]);
	if (Is(P0->V[0], A.hold_))
	{
		(T1 = GetAt(Get(d_, A.verbs_), P1->V[0]), T2 = Get(T1, A.seconds_), IsNil(T2) ? Put(T1, A.seconds_, FVal(1.)) : T2);
	}
	else
	{
		(Del(GetAt(Get(d_, A.verbs_), P1->V[0]), A.seconds_));
		(Del(GetAt(Get(d_, A.verbs_), P1->V[0]), A.chance_));
	}
	return FVal();
}

/* line 4062 */
static FVal F_fn_2502(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5044 = NewEnv(P0, 1);
	E5044->V[0] = C[0];
	return Call(P1->V[5], {V(K[5325]), Fn(F_fn_2503, E5044)});
}

/* line 4063 */
static FVal F_fn_2507(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((!Same(q_, Get(P0->V[0], A.id_))));
}

/* line 4063 */
static FVal F_fn_2506(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& d_ = C[0];
	FVal f_ = Get(GetAt(Get(d_, A.verbs_), P1->V[0]), A.from_);
	(T1 = GetAt(Get(d_, A.verbs_), P1->V[0]), Put(T1, A.from_, (Truthy(Send(f_, A.includes_, {Get(P0->V[0], A.id_)})) ? ((LenN(f_) > 1.) ? Send(f_, A.filter_, {Fn(F_fn_2507, P0)}) : f_) : FArrB().Spread(f_).Add(Get(P0->V[0], A.id_)).End())));
	return FVal();
}

/* line 4063 */
static FVal F_fn_2505(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[5], {V(K[5329]), Fn(F_fn_2506, P0)});
}

/* line 4063 */
static FVal F_fn_2504(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E5047 = NewEnv(P0, 1);
	E5047->V[0] = C[0];
	return Do(F_html, {Tpl(1114), Get(E5047->V[0], A.id_), Do(F_cx, {V(A.chip_), (T1 = Send(Get(P0->V[1], A.from_), A.includes_, {Get(E5047->V[0], A.id_)}), Truthy(T1) ? V(A.on_) : T1)}), Fn(F_fn_2505, E5047), Get(E5047->V[0], A.title_)});
}

/* line 4063 */
static FVal F_fn_2509(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	if (Truthy(P0->V[0]))
	{
		Put(GetAt(Get(d_, A.verbs_), P1->V[0]), A.when_, P0->V[0]);
	}
	else
	{
		(Del(GetAt(Get(d_, A.verbs_), P1->V[0]), A.when_));
	}
	return FVal();
}

/* line 4063 */
static FVal F_fn_2508(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5051 = NewEnv(P0, 1);
	E5051->V[0] = C[0];
	return Call(P1->V[5], {V(K[5330]), Fn(F_fn_2509, E5051), (Add(V(A.vw_), P0->V[0]))});
}

/* line 4064 */
static FVal F_fn_2510(const FCall& C)
{
	const FVal& s_ = C[0];
	return Arr({Get(s_, A.id_), Get(s_, A.title_)});
}

/* line 4064 */
static FVal F_fn_2512(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	if (Truthy(P0->V[0]))
	{
		Put(GetAt(Get(d_, A.verbs_), P1->V[0]), A.to_, P0->V[0]);
	}
	else
	{
		(Del(GetAt(Get(d_, A.verbs_), P1->V[0]), A.to_));
	}
	return FVal();
}

/* line 4064 */
static FVal F_fn_2511(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5054 = NewEnv(P0, 1);
	E5054->V[0] = C[0];
	return Call(P1->V[5], {V(K[5332]), Fn(F_fn_2512, E5054)});
}

/* line 4064 */
static FVal F_fn_2514(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& d_ = C[0];
	if (Truthy(Num(P0->V[0])))
	{
		Put(GetAt(Get(d_, A.verbs_), P1->V[0]), A.stock_, FVal(Num(P0->V[0])));
	}
	else
	{
		(Del(GetAt(Get(d_, A.verbs_), P1->V[0]), A.stock_));
		(Del(GetAt(Get(d_, A.verbs_), P1->V[0]), A.empty_));
	}
	if ((Num(P0->V[0]) < 0.))
	{
		(T1 = GetAt(Get(d_, A.verbs_), P1->V[0]), T2 = Get(T1, A.empty_), IsNil(T2) ? Put(T1, A.empty_, Get(GetAt(Get(d_, A.states_), (LenN(Get(d_, A.states_)) - 1.)), A.id_)) : T2);
	}
	return FVal();
}

/* line 4064 */
static FVal F_fn_2513(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5056 = NewEnv(P0, 1);
	E5056->V[0] = C[0];
	return Call(P1->V[5], {V(K[5341]), Fn(F_fn_2514, E5056)});
}

/* line 4064 */
static FVal F_fn_2515(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& l_ = C[0];
	return Do(F_setField, {P1->V[0], P1->V[1], (Add(P0->V[2], V(K[1727]))), l_, V(K[5342])});
}

/* line 4064 */
static FVal F_fn_2517(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.verbs_), A.splice_, {P0->V[0], FVal(1.)});
	return FVal();
}

/* line 4064 */
static FVal F_fn_2516(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	Call(P1->V[5], {V(K[5266]), Fn(F_fn_2517, P0)});
	Do(F_setUi, {V(A.object_), P1->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 4065 */
static FVal F_fn_2518(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), P1->V[4])));
}

/* line 4065 */
static FVal F_fn_2519(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setField, {P1->V[0], P1->V[1], V(A.starts_), Get(P0->V[0], A.id_), V(K[5351])});
}

/* line 4065 */
static FVal F_fn_2520(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Send(Get(v_, A.from_), A.includes_, {Get(P0->V[0], A.id_)});
}

/* line 4065 */
static FVal F_fn_2522(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Do(F_setUi, {V(A.object_), P2->V[1], Obj({{A.pick_, (Add(V(K[5244]), Get(P0->V[0], A.id_)))}})});
}

/* line 4065 */
static FVal F_fn_2521(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5066 = NewEnv(P0, 1);
	E5066->V[0] = C[0];
	return Do(F_html, {Tpl(1117), Get(E5066->V[0], A.id_), Fn(F_fn_2522, E5066), Get(E5066->V[0], A.key_), Get(E5066->V[0], A.title_)});
}

/* line 4065 */
static FVal F_fn_2524(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	Put(n_, A.objects_, FObjB().Spread(Get(n_, A.objects_)).SetAt(P1->V[1], Obj({{A.state_, Get(P0->V[0], A.id_)}, {A.stock_, Get(P1->V[3], A.stock_)}})).End());
	return FVal();
}

/* line 4065 */
static FVal F_fn_2523(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setWorld, {Fn(F_fn_2524, P0)});
}

/* line 4066 */
static FVal F_fn_2525(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), P0->V[4])));
}

/* line 4066 */
static FVal F_fn_2526(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return FVal((Same(Get(v_, A.part_), Get(P0->V[6], A.id_))));
}

/* line 4066 */
static FVal F_fn_2528(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.object_), P1->V[1], Obj({{A.pick_, (Add(V(K[5244]), Get(P0->V[0], A.id_)))}})});
}

/* line 4066 */
static FVal F_fn_2527(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5072 = NewEnv(P0, 1);
	E5072->V[0] = C[0];
	return Do(F_html, {Tpl(1119), Get(E5072->V[0], A.id_), Fn(F_fn_2528, E5072), Get(E5072->V[0], A.key_), Get(E5072->V[0], A.title_)});
}

/* line 4067 */
static FVal F_fn_2529(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setArt, {P0->V[0], P0->V[1], v_});
}

/* line 4067 */
static FVal F_fn_2531(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.desk_), A.shelf_, P0->V[0]);
	return FVal();
}

/* line 4067 */
static FVal F_fn_2530(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5075 = NewEnv(P0, 1);
	E5075->V[0] = C[0];
	return Call(P0->V[5], {V(K[3200]), Fn(F_fn_2531, E5075), V(A.shelf_)});
}

/* line 4067 */
static FVal F_fn_2532(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.stock_), FVal(), V(K[5371])});
}

/* line 4067 */
static FVal F_fn_2533(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.stock_), Obj({{A.item_, Do(F_money, {})}, {A.count_, FVal(2.)}}), V(K[5373])});
}

/* line 4067 */
static FVal F_fn_2535(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), P0->V[0])));
}

/* line 4067 */
static FVal F_fn_2534(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E5079 = NewEnv(P0, 1);
	E5079->V[0] = C[0];
	return (T1 = Send(Get(P0->V[2], A.parts_), A.find_, {Fn(F_fn_2535, E5079)}), IsNil(T1) ? FVal() : Get(T1, A.title_));
}

/* line 4067 */
static FVal F_fn_2537(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), (Add(V(A.part__), P0->V[0])))));
}

/* line 4067 */
static FVal F_fn_2538(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.parts_), A.push_, {Obj({{A.id_, (Add(V(A.part__), P0->V[0]))}, {A.title_, V(K[5379])}, {A.x_, FVal(50.)}, {A.y_, FVal(50.)}})});
	return FVal();
}

/* line 4067 */
static FVal F_fn_2536(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5081 = NewEnv(P0, 1);
	E5081->V[0] = FVal(1.);
	while (Truthy(Send(Get(P0->V[2], A.parts_), A.some_, {Fn(F_fn_2537, E5081)})))
	{
		Step(E5081->V[0], 1, false);
	}
	Call(P0->V[5], {V(K[5378]), Fn(F_fn_2538, E5081)});
	Do(F_setUi, {V(A.object_), P0->V[1], Obj({{A.pick_, (Add(V(K[5380]), E5081->V[0]))}})});
	return FVal();
}

/* line 4067 */
static FVal F_fn_2540(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), (Add(V(A.state__), P0->V[0])))));
}

/* line 4067 */
static FVal F_fn_2542(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.x_);
}

/* line 4067 */
static FVal F_fn_2541(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.states_), Send(T1, A.push_, {Obj({{A.id_, (Add(V(A.state__), P0->V[0]))}, {A.title_, V(K[5265])}, {A.x_, FVal((JsMaxOf(FArrB().Spread(Send(Get(d_, A.states_), A.map_, {Fn(F_fn_2542, P0)})).List()) + 240.))}, {A.y_, FVal(100.)}})}));
	return FVal();
}

/* line 4067 */
static FVal F_fn_2539(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5084 = NewEnv(P0, 1);
	E5084->V[0] = FVal(1.);
	while (Truthy(Send(Get(P0->V[2], A.states_), A.some_, {Fn(F_fn_2540, E5084)})))
	{
		Step(E5084->V[0], 1, false);
	}
	Call(P0->V[5], {V(K[5381]), Fn(F_fn_2541, E5084)});
	Do(F_setUi, {V(A.object_), P0->V[1], Obj({{A.pick_, (Add(V(K[5382]), E5084->V[0]))}})});
	return FVal();
}

/* ObjInspect, line 4060 */
FVal F_ObjInspect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	FEnvPtr E5037 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E5037->V[0] = Get(Q1, A.kind_);
	E5037->V[1] = Get(Q1, A.id_);
	E5037->V[2] = Get(Q1, A.r_);
	E5037->V[3] = Do(F_objUi, {E5037->V[1], E5037->V[2]});
	const FVal Q2 = Send((T1 = Get(E5037->V[3], A.pick_), Truthy(T1) ? T1 : V(K[5])), A.split_, {V(K[31])});
	const FVal Q3 = AsList(Q2);
	FVal k_ = ItemAt(Q3, 0);
	E5037->V[4] = ItemAt(Q3, 1);
	E5037->V[5] = Fn(F_up_20, E5037);
	FVal ctx_ = Obj({{A.w_, Get(P->S_, A.world_)}, {A.who_, Get(E5037->V[3], A.who_)}});
	FVal back_ = Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[5310])}, {A.act_, Fn(F_act_169, E5037)}})});
	if (Is(k_, A.v_))
	{
		FEnvPtr E5040 = NewEnv(E5037, 3);
		E5040->V[0] = Send(Get(E5037->V[2], A.verbs_), A.findIndex_, {Fn(F_fn_2499, E5040)});
		E5040->V[1] = GetAt(Get(E5037->V[2], A.verbs_), E5040->V[0]);
		E5040->V[2] = (Add(V(K[1824]), E5040->V[0]));
		if (Truthy(E5040->V[1]))
		{
			return Do(F_html, {Tpl(1111), P->InspHead_, Do(F_html, {Tpl(1112), Get(E5040->V[1], A.key_)}), Get(E5040->V[1], A.title_), back_, P->Section_, P->TextF_, E5037->V[0], E5037->V[1], (Add(E5040->V[2], V(K[2684]))), P->PickF_, E5037->V[0], E5037->V[1], (Add(E5040->V[2], V(K[5324]))), Send(Get(E5037->V[2], A.parts_), A.map_, {Fn(F_fn_2500, E5040)}), P->PickF_, E5037->V[0], E5037->V[1], (Add(E5040->V[2], V(K[1831]))), Send(Arr({V(A.E_), V(A.F_), V(A.G_), V(A.R_), V(A.Q_)}), A.map_, {Fn(F_fn_2501, E5040)}), P->Field_, P->Seg_, Get(E5040->V[1], A.gesture_), Fn(F_fn_2502, E5040), Arr({Arr({V(A.tap_), V(A.Press_)}), Arr({V(A.hold_), V(A.Hold_)})}), P->Field_, (Is(Get(E5040->V[1], A.gesture_), A.hold_) ? Do(F_html, {Tpl(1113), P->NumF_, E5037->V[0], E5037->V[1], (Add(E5040->V[2], V(K[1528]))), FVal(0.1), FVal(0.1), P->NumF_, E5037->V[0], E5037->V[1], (Add(E5040->V[2], V(K[5328]))), FVal(100.), FVal(0.), FVal(1.), FVal(0.05)}) : FVal(false)), P->Section_, P->Section_, P->Field_, Send(Get(E5037->V[2], A.states_), A.map_, {Fn(F_fn_2504, E5040)}), P->Field_, P->CondEdit_, Get(E5040->V[1], A.when_), ctx_, Fn(F_fn_2508, E5040), P->Section_, P->Section_, P->Field_, P->Pick_, (T2 = Get(E5040->V[1], A.to_), Truthy(T2) ? T2 : V(K[5])), FArrB().Add(Arr({V(K[5]), V(K[5331])})).Spread(Send(Get(E5037->V[2], A.states_), A.map_, {Fn(F_fn_2510, E5040)})).End(), Fn(F_fn_2511, E5040), P->Field_, (T3 = Get(E5037->V[2], A.stock_), Truthy(T3) ? Do(F_html, {Tpl(1115), P->Field_, P->Pick_, ToText((T6 = Get(E5040->V[1], A.stock_), IsNil(T6) ? FVal(0.) : T6)), Arr({Arr({V(K[30]), V(K[5334])}), Arr({V(K[5335]), V(K[5336])}), Arr({V(K[5337]), V(K[5338])}), Arr({V(K[5339]), V(K[5340])})}), Fn(F_fn_2513, E5040), P->Field_}) : T3), P->PlanEdit_, (T7 = Get(E5040->V[1], A.do_), Truthy(T7) ? T7 : NewArr()), ctx_, Fn(F_fn_2515, E5040), P->Section_, Fn(F_fn_2516, E5040), Do(F_icon, {V(A.trash_)})});
		}
	}
	if (Is(k_, A.s_))
	{
		FEnvPtr E5062 = NewEnv(E5037, 1);
		FVal i_ = Send(Get(E5037->V[2], A.states_), A.findIndex_, {Fn(F_fn_2518, E5062)});
		E5062->V[0] = GetAt(Get(E5037->V[2], A.states_), i_);
		if (Truthy(E5062->V[0]))
		{
			return Do(F_html, {Tpl(1116), P->InspHead_, Do(F_icon, {V(A.stop_)}), Get(E5062->V[0], A.title_), back_, P->Section_, P->TextF_, E5037->V[0], E5037->V[1], Cat({V(K[5350]), i_, V(K[2684])}), P->Switch_, FVal((Same(Get(E5037->V[2], A.starts_), Get(E5062->V[0], A.id_)))), Fn(F_fn_2519, E5062), P->Section_, P->Section_, Send(Send(Get(E5037->V[2], A.verbs_), A.filter_, {Fn(F_fn_2520, E5062)}), A.map_, {Fn(F_fn_2521, E5062)}), P->Section_, Fn(F_fn_2523, E5062), Do(F_icon, {V(A.play_)})});
		}
	}
	FVal pi_ = Send(Get(E5037->V[2], A.parts_), A.findIndex_, {Fn(F_fn_2525, E5037)});
	E5037->V[6] = (Is(k_, A.p_) ? GetAt(Get(E5037->V[2], A.parts_), pi_) : FVal(false));
	if (Truthy(E5037->V[6]))
	{
		return Do(F_html, {Tpl(1118), P->InspHead_, Do(F_icon, {V(A.target_)}), Get(E5037->V[6], A.title_), back_, P->Section_, P->TextF_, E5037->V[0], E5037->V[1], Cat({V(K[5357]), pi_, V(K[2684])}), P->Section_, P->Section_, Send(Send(Get(E5037->V[2], A.verbs_), A.filter_, {Fn(F_fn_2526, E5037)}), A.map_, {Fn(F_fn_2527, E5037)}), P->Section_});
	}
	return Do(F_html, {Tpl(1120), P->InspHead_, Do(F_html, {Tpl(1121), P->RecArt_, E5037->V[0], E5037->V[2], FVal(26.)}), Get(E5037->V[2], A.title_), Send(Get(P->KINDS_, A.object_), A.line_, {E5037->V[2]}), P->Section_, P->TextF_, E5037->V[0], E5037->V[1], FVal(2.), P->Field_, P->ArtPick_, E5037->V[0], E5037->V[2], Fn(F_fn_2529, E5037), P->Field_, P->Field_, P->Text_, (T9 = (T8 = Get(E5037->V[2], A.desk_), IsNil(T8) ? FVal() : Get(T8, A.shelf_)), Truthy(T9) ? T9 : V(K[5])), Fn(F_fn_2530, E5037), P->Field_, P->Section_, P->Section_, P->NumF_, E5037->V[0], E5037->V[1], FVal(1.), FVal(1.), P->NumF_, E5037->V[0], E5037->V[1], FVal(0.5), FVal(0.1), FVal(2.), P->Section_, P->Section_, (Truthy(Get(E5037->V[2], A.stock_)) ? Do(F_html, {Tpl(1122), P->RefF_, E5037->V[0], E5037->V[1], P->NumF_, E5037->V[0], E5037->V[1], FVal(0.), Fn(F_fn_2532, E5037), Do(F_icon, {V(A.x_), V(A.s_)})}) : Do(F_html, {Tpl(1123), Fn(F_fn_2533, E5037), Do(F_icon, {V(A.plus_), V(A.s_)})})), P->Section_, P->Section_, FVal(!Truthy(Get(E5037->V[2], A.together_))), (Truthy(Get(E5037->V[2], A.together_)) ? Do(F_html, {Tpl(1124), P->NumF_, E5037->V[0], E5037->V[1], FVal(1.), Send(Send(Get(Get(E5037->V[2], A.together_), A.parts_), A.map_, {Fn(F_fn_2534, E5037)}), A.join_, {V(K[215])})}) : Do(F_html, {Tpl(1125)})), P->Section_, P->Section_, Fn(F_fn_2536, E5037), Do(F_icon, {V(A.plus_), V(A.s_)}), Fn(F_fn_2539, E5037), Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, P->UsesSect_, E5037->V[0], E5037->V[1]});
}

/* objUi, line 4020 */
FVal F_objUi(const FCall& C)
{
	const FVal& id_ = C[0];
	FVal u_ = Do(F_uiOf, {V(A.object_), id_, Obj({{A.pick_, Null}, {A.who_, Get(Get(P->S_, A.world_), A.who_)}, {A.hold_, Null}, {A.log_, NewArr()}, {A.fence_, FVal(0.)}, {A.clock_, FVal(0.)}, {A.press_, NewArr()}})});
	if (!Truthy(GetAt(Get(Get(P->S_, A.world_), A.owners_), Get(u_, A.who_))))
	{
		Put(u_, A.who_, Get(Get(P->S_, A.world_), A.who_));
	}
	return AssignAll({u_, Do(F_stateOf, {Get(P->S_, A.world_), id_})});
}

/* dock, line 4069 */
static FVal F_dock_9(const FCall& C)
{
	return Arr({Arr({V(A.use_), V(K[5383]), V(A.history_), P->UseTab_}), Arr({V(A.support_), V(K[5384]), V(A.layers_), P->SupportTab_})});
}

/* reveal, line 4069 */
static FVal F_reveal_6(const FCall& C)
{
	FVal T1;
	const FVal& p_ = C[0];
	FVal m_ = Send(Rx(74), A.exec_, {Get(p_, A.path_)});
	if (Truthy(m_))
	{
		FVal v_ = (T1 = Do(F_rec, {V(A.object_), Get(p_, A.id_)}), IsNil(T1) ? FVal() : GetAt(Get(T1, A.verbs_), GetAt(m_, 1.)));
		if (Truthy(v_))
		{
			Do(F_setUi, {V(A.object_), Get(p_, A.id_), Obj({{A.pick_, (Add(V(K[5244]), Get(v_, A.id_)))}})});
		}
	}
	return FVal();
}

void Hoist_EncounterDirector()
{
	P->simDirector_ = Fn(F_simDirector, nullptr);
	P->DirMap_ = Fn(F_DirMap, nullptr);
	P->DirStage_ = Fn(F_DirStage, nullptr);
	P->ArrivalTab_ = Fn(F_ArrivalTab, nullptr);
	P->DirInspect_ = Fn(F_DirInspect, nullptr);
	P->offersOf_ = Fn(F_offersOf, nullptr);
	P->finishVerb_ = Fn(F_finishVerb, nullptr);
	P->Prompt_ = Fn(F_Prompt, nullptr);
	P->ObjStage_ = Fn(F_ObjStage, nullptr);
	P->UseTab_ = Fn(F_UseTab, nullptr);
	P->SupportTab_ = Fn(F_SupportTab, nullptr);
	P->ObjInspect_ = Fn(F_ObjInspect, nullptr);
}

#pragma optimize("", off)
void Main_EncounterDirector()
{
	{
		P->DIFF_ = Obj({{A.calm_, Arr({V(A.Calm_), FVal(0.7)})}, {A.normal_, Arr({V(A.Normal_), FVal(1.)})}, {A.rough_, Arr({V(A.Rough_), FVal(1.4)})}});
		P->dirUi_ = Fn(F_dirUi, nullptr);
		P->HARBOUR_ = Cat({V(K[5215])});
		Do(F_studio, {V(A.director_), Obj({{A.Stage_, P->DirStage_}, {A.Inspect_, P->DirInspect_}, {A.dockH_, FVal(190.)}, {A.dock_, Fn(F_dock_8, nullptr)}, {A.keys_, Fn(F_keys_4, nullptr)}})});
	}
	{
		P->objUi_ = Fn(F_objUi, nullptr);
		Do(F_studio, {V(A.interactions_), Obj({{A.Stage_, P->ObjStage_}, {A.Inspect_, P->ObjInspect_}, {A.dockUp_, FVal(true)}, {A.dockH_, FVal(196.)}, {A.dock_, Fn(F_dock_9, nullptr)}, {A.reveal_, Fn(F_reveal_6, nullptr)}})});
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
