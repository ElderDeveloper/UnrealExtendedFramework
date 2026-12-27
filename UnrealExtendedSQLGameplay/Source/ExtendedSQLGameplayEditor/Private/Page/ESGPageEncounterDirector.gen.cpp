// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* goal, line 3845 */
static FVal F_goal_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	double D1 = 0;
	const FVal& t_ = C[0];
	return FVal((D1 = ((Num(Get(P0->V[0], A.base_)) * Num(P0->V[4])) * (1. + (0.35 * (Num(P0->V[1]) - 1.)))), D1 * Num(Do(F_curveAt, {Get(P0->V[0], A.intensity_), t_}))));
}

/* line 3845 */
static FVal F_fn_2299(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal(((Ge(P0->V[0], Get(e_, A.a_))) && (Lt(P0->V[0], Get(e_, A.c_)))));
}

/* at, line 3845 */
static FVal F_at_6(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4720 = NewEnv(P0, 1);
	E4720->V[0] = C[0];
	return Send(P0->V[2], A.filter_, {Fn(F_fn_2299, E4720)});
}

/* line 3845 */
static FVal F_fn_2300(const FCall& C)
{
	const FVal& e_ = C[0];
	return Get(Get(e_, A.p_), A.cost_);
}

/* cost, line 3845 */
static FVal F_cost_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return Do(F_sum, {Send(Call(P0->V[5], {t_}), A.map_, {Fn(F_fn_2300, P0)})});
}

/* line 3849 */
static FVal F_fn_2302(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((Same(Get(Get(e_, A.p_), A.id_), Get(P0->V[0], A.id_))));
}

/* line 3849 */
static FVal F_fn_2301(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FEnvPtr E4728 = NewEnv(P0, 1);
	E4728->V[0] = C[0];
	return FVal(((((!Truthy(Get(E4728->V[0], A.from_)) || (Ge(P0->V[0], Get(E4728->V[0], A.from_)))) && (!Truthy(Get(E4728->V[0], A.most_)) || (Lt(LenN(Send(Call(P3->V[5], {P2->V[0]}), A.filter_, {Fn(F_fn_2302, E4728)})), Get(E4728->V[0], A.most_))))) && (Le((Add(P1->V[0], Get(E4728->V[0], A.cost_))), Get(Get(P3->V[0], A.limits_), A.load_)))) && (Lt(LenN(Call(P3->V[5], {P2->V[0]})), Get(Get(P3->V[0], A.limits_), A.heads_)))));
}

/* line 3849 */
static FVal F_fn_2304(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((Same(Get(Get(e_, A.p_), A.id_), Get(P0->V[0], A.id_))));
}

/* line 3849 */
static FVal F_fn_2303(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	double D1 = 0;
	FEnvPtr E4730 = NewEnv(P0, 1);
	E4730->V[0] = C[0];
	return FVal((D1 = Num(Get(E4730->V[0], A.weight_)), D1 / (FMath::Pow((1. + LenN(Send(Call(P3->V[5], {P2->V[0]}), A.filter_, {Fn(F_fn_2304, E4730)}))), 2.))));
}

/* line 3850 */
static FVal F_fn_2305(const FCall& C)
{
	const FVal& p_ = C[0];
	return Get(p_, A.cost_);
}

/* line 3850 */
static FVal F_fn_2306(const FCall& C)
{
	FVal T1;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return (T1 = FVal((Num(Get(b_, A.score_)) - Num(Get(a_, A.score_)))), Truthy(T1) ? T1 : FVal(((Lt(Get(a_, A.id_), Get(b_, A.id_))) ? (-1.) : 1.)));
}

/* line 3850 */
static FVal F_fn_2307(const FCall& C)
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

/* line 3853 */
static FVal F_fn_2308(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return FVal((Le(Get(GetAt(l_, (LenN(l_) - 1.)), A.c_), Get(P0->V[0], A.a_))));
}

/* simDirector, line 3843 */
FVal F_simDirector(const FCall& C)
{
	FVal T1, T2;
	double D1 = 0;
	FEnvPtr E4718 = NewEnv(nullptr, 6);
	E4718->V[0] = C[0];
	const FVal Q1 = C[1];
	FVal seed_ = Get(Q1, A.seed_);
	if (IsUndef(seed_)) seed_ = FVal(7.);
	E4718->V[1] = Get(Q1, A.party_);
	if (IsUndef(E4718->V[1])) E4718->V[1] = FVal(1.);
	FVal diff_ = Get(Q1, A.diff_);
	if (IsUndef(diff_)) diff_ = V(A.normal_);
	FVal rng_ = Do(F_stream, {seed_});
	E4718->V[2] = NewArr();
	E4718->V[3] = NewObj();
	FVal log_ = NewArr();
	FVal load_ = Arr({Arr({FVal(0.), FVal(0.)})});
	FVal target_ = NewArr();
	FVal cap_ = NewArr();
	E4718->V[4] = GetAt(GetAt(P->DIFF_, diff_), 1.);
	double step_ = 0.5;
	FVal next_ = FVal(0.);
	double n_ = 0.;
	FVal goal_ = Fn(F_goal_1, E4718);
	E4718->V[5] = Fn(F_at_6, E4718);
	FVal cost_ = Fn(F_cost_1, E4718);
	{
		FEnvPtr E4724 = NewEnv(E4718, 1);
		E4724->V[0] = FVal(0.);
		for (; (Le(E4724->V[0], (Add(Get(E4718->V[0], A.seconds_), FVal(1e-09))))); E4724 = CopyEnv(E4724), void((E4724->V[0] = Do(F_tidy, {(Add(E4724->V[0], FVal(step_)))}))))
		{
			Send(target_, A.push_, {Arr({E4724->V[0], FVal(JsMin({Num(Call(goal_, {E4724->V[0]})), Num(Get(Get(E4718->V[0], A.limits_), A.load_))}))})});
			if ((Ge(E4724->V[0], next_)))
			{
				FEnvPtr E4726 = NewEnv(E4724, 1);
				(next_ = Do(F_tidy, {(Add(E4724->V[0], FVal((Num(Get(E4718->V[0], A.refill_)) / Num(E4718->V[4])))))}));
				E4726->V[0] = Call(cost_, {E4724->V[0]});
				if ((Lt(E4726->V[0], Call(goal_, {E4724->V[0]}))))
				{
					FEnvPtr E4727 = NewEnv(E4726, 1);
					E4727->V[0] = Do(F_curveAt, {Get(E4718->V[0], A.intensity_), E4724->V[0]});
					FVal ok_ = Send(Get(E4718->V[0], A.pool_), A.filter_, {Fn(F_fn_2301, E4727)});
					FVal w_ = Send(ok_, A.map_, {Fn(F_fn_2303, E4727)});
					FVal tot_ = Do(F_sum, {w_});
					if (!Truthy(LenN(ok_)))
					{
						Send(log_, A.push_, {Obj({{A.t_, E4724->V[0]}, {A.no_, ((Gt((Add(E4726->V[0], FVal(JsMinOf(FArrB().Spread(Send(Get(E4718->V[0], A.pool_), A.map_, {Fn(F_fn_2305, E4727)})).List())))), Get(Get(E4718->V[0], A.limits_), A.load_))) ? V(K[4972]) : V(K[4973]))}})});
					}
					else
					{
						FEnvPtr E4733 = NewEnv(E4727, 1);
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
						FVal sites_ = Send(FArrB().Spread(Get(E4718->V[0], A.sites_)).End(), A.sort_, {Fn(F_fn_2306, E4733)});
						E4733->V[0] = NewArr();
						FVal site_ = Send(sites_, A.find_, {Fn(F_fn_2307, E4733)});
						if (!Truthy(site_))
						{
							Send(log_, A.push_, {Obj({{A.t_, E4724->V[0]}, {A.no_, Cat({V(K[4974]), Send(Get(p_, A.title_), A.toLowerCase_, {})})}, {A.rej_, E4733->V[0]}})});
						}
						else
						{
							Put(E4718->V[3], Get(site_, A.id_), E4724->V[0]);
							FVal e_ = Obj({{A.id_, FVal((++n_))}, {A.p_, p_}, {A.site_, site_}, {A.a_, E4724->V[0]}, {A.b_, Do(F_tidy, {(Add(E4724->V[0], Get(E4718->V[0], A.warn_)))})}, {A.c_, FVal(JsMin({Num(Get(E4718->V[0], A.seconds_)), Num(Do(F_tidy, {(T1 = (Add(E4724->V[0], Get(E4718->V[0], A.warn_))), Add(T1, FVal((D1 = Num(Get(p_, A.stays_)), D1 * (0.75 + (Num(Call(rng_, {})) * 0.5))))))}))}))}, {A.rej_, E4733->V[0]}, {A.aim_, (T2 = Get(E4718->V[0], A.people_), GetAt(T2, FMath::FloorToDouble((Num(Call(rng_, {})) * LenN(Get(E4718->V[0], A.people_))))))}, {A.w_, GetAt(w_, Send(ok_, A.indexOf_, {p_}))}, {A.L_, E4726->V[0]}});
							Send(E4718->V[2], A.push_, {e_});
							Send(log_, A.push_, {Obj({{A.t_, E4724->V[0]}, {A.e_, e_}})});
						}
					}
				}
			}
			Send(load_, A.push_, {Arr({E4724->V[0], Call(cost_, {E4724->V[0]})})});
		}
	}
	FVal lanes_ = NewArr();
	for (FIter Q2(E4718->V[2]); Q2.Next();)
	{
		FEnvPtr E4740 = NewEnv(E4718, 1);
		E4740->V[0] = Q2.Value;
		FVal i_ = Send(lanes_, A.findIndex_, {Fn(F_fn_2308, E4740)});
		if ((Lt(i_, 0.)))
		{
			(i_ = FVal((Num(Send(lanes_, A.push_, {NewArr()})) - 1.)));
		}
		Send(GetAt(lanes_, i_), A.push_, {E4740->V[0]});
	}
	return Obj({{A.ents_, E4718->V[2]}, {A.log_, log_}, {A.load_, load_}, {A.target_, target_}, {A.lanes_, lanes_}, {A.goal_, goal_}, {A.at_, E4718->V[5]}, {A.cost_, cost_}});
}

/* up, line 3859 */
static FVal F_up_17(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.director_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* snap, line 3859 */
static FVal F_snap_1(const FCall& C)
{
	const FVal& v_ = C[0];
	return FVal((JsRound((Num(v_) * 5.)) / 5.));
}

/* line 3859 */
static FVal F_fn_2309(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal(((Ge(P0->V[3], Get(e_, A.a_))) && (Lt(P0->V[3], Get(e_, A.c_)))));
}

/* move, line 3860 */
static FVal F_move_24(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return Call(P0->V[0], {FVal((Num(Get(m_, A.dx_)) * Num(P0->V[1]))), FVal((Num(Get(m_, A.dy_)) * Num(P0->V[1])))});
}

/* mv, line 3860 */
static FVal F_mv_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4748 = NewEnv(P0, 2);
	const FVal& e_ = C[0];
	E4748->V[0] = C[1];
	const FVal& t_ = C[2];
	Send(e_, A.stopPropagation_, {});
	FVal g_ = Get(Get(e_, A.currentTarget_), A.ownerSVGElement_);
	FVal q_ = Send(g_, A.getBoundingClientRect_, {});
	E4748->V[1] = FVal((25. / Num(Get(q_, A.width_))));
	Do(F_drag, {e_, Obj({{A.threshold_, FVal(2.)}, {A.cursor_, (Truthy(t_) ? t_ : V(A.move_))}, {A.move_, Fn(F_move_24, E4748)}})});
	return FVal();
}

/* line 3861 */
static FVal F_fn_2310(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.pick_, Null}})});
}

/* line 3862 */
static FVal F_fn_2314(const FCall& C)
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

/* line 3862 */
static FVal F_fn_2313(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4753 = NewEnv(P0, 2);
	E4753->V[0] = C[0];
	E4753->V[1] = C[1];
	return Call(P1->V[5], {V(K[4984]), Fn(F_fn_2314, E4753), (Add(V(A.z_), P0->V[1]))});
}

/* line 3862 */
static FVal F_fn_2312(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	Do(F_setUi, {V(A.director_), P1->V[0], Obj({{A.pick_, (Add(V(K[4983]), Get(P0->V[0], A.id_)))}})});
	Call(P1->V[8], {e_, Fn(F_fn_2313, P0)});
	return FVal();
}

/* line 3862 */
static FVal F_fn_2317(const FCall& C)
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

/* line 3862 */
static FVal F_fn_2316(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4756 = NewEnv(P0, 2);
	E4756->V[0] = C[0];
	E4756->V[1] = C[1];
	return Call(P1->V[5], {V(K[4985]), Fn(F_fn_2317, E4756), (Add(V(A.zs_), P0->V[1]))});
}

/* line 3862 */
static FVal F_fn_2315(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Call(P1->V[8], {e_, Fn(F_fn_2316, P0), V(K[2866])});
}

/* line 3862 */
static FVal F_fn_2311(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4751 = NewEnv(P0, 2);
	E4751->V[0] = C[0];
	E4751->V[1] = C[1];
	return Do(F_html, {Tpl(1052), Get(E4751->V[0], A.id_), Do(F_cx, {V(A.zone_), Get(E4751->V[0], A.kind_), ((Same(Get(P0->V[4], A.pick_), (Add(V(K[4983]), Get(E4751->V[0], A.id_))))) ? V(A.on_) : FVal(false))}), Fn(F_fn_2312, E4751), Get(E4751->V[0], A.x_), Get(E4751->V[0], A.y_), Get(E4751->V[0], A.w_), Get(E4751->V[0], A.h_), FVal((Num((Add(Get(E4751->V[0], A.x_), Get(E4751->V[0], A.w_)))) - 0.5)), FVal((Num((Add(Get(E4751->V[0], A.y_), Get(E4751->V[0], A.h_)))) - 0.5)), Fn(F_fn_2315, E4751)});
}

/* line 3863 */
static FVal F_fn_2318(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1053), (Add(V(A.s_), i_)), Get(p_, A.x_), Get(p_, A.y_), Get(P0->V[1], A.safe_)});
}

/* line 3864 */
static FVal F_fn_2319(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	double D1 = 0;
	const FVal& e_ = C[0];
	FVal g_ = FVal((Ge(P0->V[3], Get(e_, A.b_))));
	double f_ = (Num(Do(F_clamp, {FVal((D1 = (Num(P0->V[3]) - Num(Get(e_, A.b_))), D1 / JsMax({4., ((Num(Get(e_, A.c_)) - Num(Get(e_, A.b_))) * 0.6)}))), FVal(0.), FVal(1.)})) * 0.8);
	FVal x_ = (T1 = (Add(Get(Get(e_, A.site_), A.x_), FVal(((Num(Get(Get(e_, A.aim_), A.x_)) - Num(Get(Get(e_, A.site_), A.x_))) * f_)))), Add(T1, FVal(((FMath::Sin((Num(Get(e_, A.id_)) * 7.)) * 0.8) * f_))));
	FVal y_ = (T2 = (Add(Get(Get(e_, A.site_), A.y_), FVal(((Num(Get(Get(e_, A.aim_), A.y_)) - Num(Get(Get(e_, A.site_), A.y_))) * f_)))), Add(T2, FVal(((FMath::Cos((Num(Get(e_, A.id_)) * 5.)) * 0.8) * f_))));
	return Do(F_html, {Tpl(1054), (Add(V(A.e_), Get(e_, A.id_))), (Truthy(g_) ? Do(F_html, {Tpl(1055), Get(Get(e_, A.site_), A.x_), Get(Get(e_, A.site_), A.y_), x_, y_}) : g_), (Truthy(g_) ? x_ : Get(Get(e_, A.site_), A.x_)), (Truthy(g_) ? y_ : Get(Get(e_, A.site_), A.y_)), FVal((Truthy(g_) ? 0.5 : (0.5 + ((Num(P0->V[3]) - Num(Get(e_, A.a_))) * 0.6)))), (Truthy(g_) ? V(K[4990]) : V(A.none_)), (Truthy(g_) ? V(K[4991]) : V(K[4992])), (Truthy(g_) ? Do(F_html, {Tpl(1056), x_, (Add(y_, FVal(0.2))), GetAt(Get(Get(e_, A.p_), A.title_), 0.)}) : g_)});
}

/* line 3865 */
static FVal F_fn_2321(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return FVal(((Same(Get(Get(e_, A.site_), A.id_), Get(P0->V[0], A.id_))) && (Lt(P1->V[3], Get(e_, A.b_)))));
}

/* line 3865 */
static FVal F_fn_2322(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return FVal((Le(Get(e_, A.a_), P1->V[3])));
}

/* line 3865 */
static FVal F_fn_2323(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(GetAt(q_, 0.), Get(P0->V[0], A.id_))));
}

/* line 3865 */
static FVal F_fn_2326(const FCall& C)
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

/* line 3865 */
static FVal F_fn_2325(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4765 = NewEnv(P0, 2);
	E4765->V[0] = C[0];
	E4765->V[1] = C[1];
	return Call(P1->V[5], {V(K[5001]), Fn(F_fn_2326, E4765), (Add(V(A.s_), P0->V[1]))});
}

/* line 3865 */
static FVal F_fn_2324(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	Do(F_setUi, {V(A.director_), P1->V[0], Obj({{A.pick_, Get(P0->V[0], A.id_)}})});
	Call(P1->V[8], {e_, Fn(F_fn_2325, P0)});
	return FVal();
}

/* line 3865 */
static FVal F_fn_2320(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E4760 = NewEnv(P0, 2);
	E4760->V[0] = C[0];
	E4760->V[1] = C[1];
	FVal why_ = Do(F_siteWhy, {P0->V[1], E4760->V[0], Get(P0->V[1], A.people_), Null, P0->V[3]});
	FVal now_ = Send(P0->V[7], A.find_, {Fn(F_fn_2321, E4760)});
	FVal last_ = Send(Send(FArrB().Spread(Get(P0->V[2], A.ents_)).End(), A.reverse_, {}), A.find_, {Fn(F_fn_2322, E4760)});
	FVal rej_ = (T1 = (Truthy(last_) ? FVal(((Num(P0->V[3]) - Num(Get(last_, A.a_))) < 1.5)) : last_), Truthy(T1) ? Send(Get(last_, A.rej_), A.find_, {Fn(F_fn_2323, E4760)}) : T1);
	return Do(F_html, {Tpl(1057), Get(E4760->V[0], A.id_), Do(F_cx, {V(A.site_), (Truthy(why_) ? V(A.no_) : why_), (Truthy(now_) ? V(A.now_) : now_), ((Same(Get(P0->V[4], A.pick_), Get(E4760->V[0], A.id_))) ? V(A.on_) : FVal(false))}), (Truthy(why_) ? Cat({Get(E4760->V[0], A.title_), V(K[458]), why_}) : Cat({Get(E4760->V[0], A.title_), V(K[5000]), Get(E4760->V[0], A.score_)})), Fn(F_fn_2324, E4760), Cat({V(A.M_), Get(E4760->V[0], A.x_), V(K[6]), FVal((Num(Get(E4760->V[0], A.y_)) - 0.62)), V(A.L_), (Add(Get(E4760->V[0], A.x_), FVal(0.62))), V(K[6]), Get(E4760->V[0], A.y_), V(A.L_), Get(E4760->V[0], A.x_), V(K[6]), (Add(Get(E4760->V[0], A.y_), FVal(0.62))), V(A.L_), FVal((Num(Get(E4760->V[0], A.x_)) - 0.62)), V(K[6]), Get(E4760->V[0], A.y_), V(A.Z_)}), Get(E4760->V[0], A.x_), (Add(Get(E4760->V[0], A.y_), FVal(0.16))), (Truthy(why_) ? V(K[1511]) : Get(E4760->V[0], A.score_)), Get(E4760->V[0], A.x_), (Add(Get(E4760->V[0], A.y_), FVal(1.25))), Get(E4760->V[0], A.title_), (T2 = (Truthy(why_) ? why_ : rej_), Truthy(T2) ? Do(F_html, {Tpl(1058), Get(E4760->V[0], A.x_), (Add(Get(E4760->V[0], A.y_), FVal(1.85))), (Truthy(why_) ? why_ : GetAt(rej_, 1.))}) : T2)});
}

/* line 3866 */
static FVal F_fn_2330(const FCall& C)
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

/* line 3866 */
static FVal F_fn_2329(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4769 = NewEnv(P0, 2);
	E4769->V[0] = C[0];
	E4769->V[1] = C[1];
	return Call(P1->V[5], {V(K[5007]), Fn(F_fn_2330, E4769), (Add(V(A.p_), P0->V[1]))});
}

/* line 3866 */
static FVal F_fn_2328(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Call(P1->V[8], {e_, Fn(F_fn_2329, P0)});
}

/* line 3866 */
static FVal F_fn_2327(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4767 = NewEnv(P0, 2);
	E4767->V[0] = C[0];
	E4767->V[1] = C[1];
	return Do(F_html, {Tpl(1059), (Add(V(A.p_), E4767->V[1])), Fn(F_fn_2328, E4767), Get(E4767->V[0], A.x_), Get(E4767->V[0], A.y_), FVal((Num(Get(E4767->V[0], A.x_)) - 0.56)), FVal((Num(Get(E4767->V[0], A.y_)) - 0.56)), P->Face_, Get(E4767->V[0], A.who_), FVal(32.)});
}

/* DirMap, line 3858 */
FVal F_DirMap(const FCall& C)
{
	FEnvPtr E4744 = NewEnv(nullptr, 9);
	const FVal Q1 = C[0];
	E4744->V[0] = Get(Q1, A.id_);
	E4744->V[1] = Get(Q1, A.r_);
	E4744->V[2] = Get(Q1, A.sim_);
	E4744->V[3] = Get(Q1, A.h_);
	E4744->V[4] = Do(F_dirUi, {E4744->V[0]});
	E4744->V[5] = Fn(F_up_17, E4744);
	E4744->V[6] = Fn(F_snap_1, E4744);
	E4744->V[7] = Send(Get(E4744->V[2], A.ents_), A.filter_, {Fn(F_fn_2309, E4744)});
	E4744->V[8] = Fn(F_mv_1, E4744);
	return Do(F_html, {Tpl(1051), Fn(F_fn_2310, E4744), P->HARBOUR_, Send(Get(E4744->V[1], A.zones_), A.map_, {Fn(F_fn_2311, E4744)}), Send(Get(E4744->V[1], A.people_), A.map_, {Fn(F_fn_2318, E4744)}), Send(E4744->V[7], A.map_, {Fn(F_fn_2319, E4744)}), Send(Get(E4744->V[1], A.sites_), A.map_, {Fn(F_fn_2320, E4744)}), Send(Get(E4744->V[1], A.people_), A.map_, {Fn(F_fn_2327, E4744)})});
}

/* line 3869 */
static FVal F_fn_2331(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_simDirector, {P0->V[1], P0->V[2]});
}

/* up, line 3869 */
static FVal F_up_18(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.director_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* line 3870 */
static FVal F_fn_2332(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& dt_ = C[0];
	FVal n_ = (Add(Get(P0->V[2], A.head_), FVal((Num(dt_) * Num((T1 = Get(P0->V[2], A.speed_), Truthy(T1) ? T1 : FVal(4.)))))));
	Do(F_setUi, {V(A.director_), P0->V[0], ((Ge(n_, Get(P0->V[1], A.seconds_))) ? Obj({{A.head_, FVal(0.)}, {A.play_, FVal(false)}}) : Obj({{A.head_, n_}}))});
	return FVal();
}

/* line 3871 */
static FVal F_fn_2333(const FCall& C)
{
	const FVal& p_ = C[0];
	return GetAt(p_, 1.);
}

/* line 3871 */
static FVal F_fn_2334(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return Cat({FVal(((Num(GetAt(p_, 0.)) / Num(Get(P0->V[1], A.seconds_))) * 1000.)), V(K[6]), FVal((100. - ((Num(GetAt(p_, 1.)) / Num(P0->V[6])) * 100.)))});
}

/* P, line 3871 */
static FVal F_P_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& pts_ = C[0];
	return (Add(V(A.M_), Send(Send(pts_, A.map_, {Fn(F_fn_2334, P0)}), A.join_, {V(A.L_)})));
}

/* line 3872 */
static FVal F_fn_2335(const FCall& C)
{
	const FVal& e_ = C[0];
	return Send(e_, A.stopPropagation_, {});
}

/* line 3872 */
static FVal F_fn_2336(const FCall& C)
{
	return V(K[5]);
}

/* line 3872 */
static FVal F_fn_2337(const FCall& C)
{
	return V(K[5]);
}

/* line 3872 */
static FVal F_fn_2340(const FCall& C)
{
	const FVal& p_ = C[0];
	return Arr({GetAt(p_, 0.), FVal(JsMax({0., Num(GetAt(p_, 1.))}))});
}

/* line 3872 */
static FVal F_fn_2339(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.intensity_, Send(P0->V[0], A.map_, {Fn(F_fn_2340, P0)}));
	return FVal();
}

/* line 3872 */
static FVal F_fn_2338(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4781 = NewEnv(P0, 1);
	E4781->V[0] = C[0];
	return Call(P0->V[5], {V(K[5010]), Fn(F_fn_2339, E4781), V(A.int_)});
}

/* line 3872 */
static FVal F_fn_2341(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return (Truthy(i_) ? Arr({Arr({GetAt(p_, 0.), GetAt(GetAt(Get(P0->V[3], A.load_), (Num(i_) - 1.)), 1.)}), p_}) : Arr({p_}));
}

/* line 3872 */
static FVal F_fn_2342(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return (Truthy(i_) ? Arr({Arr({GetAt(p_, 0.), GetAt(GetAt(Get(P0->V[3], A.load_), (Num(i_) - 1.)), 1.)}), p_}) : Arr({p_}));
}

/* line 3872 */
static FVal F_fn_2346(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), GetAt(P0->V[0], 0.))));
}

/* line 3872 */
static FVal F_fn_2345(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	FEnvPtr E4789 = NewEnv(P0, 1);
	E4789->V[0] = C[0];
	return Cat({(T1 = Send(Get(P2->V[1], A.sites_), A.find_, {Fn(F_fn_2346, E4789)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), V(K[5025]), GetAt(E4789->V[0], 1.), V(K[194])});
}

/* line 3872 */
static FVal F_fn_2344(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& e_ = C[0];
	return Do(F_html, {Tpl(1064), Get(e_, A.id_), Do(F_cx, {V(K[5021]), (((Ge(P2->V[4], Get(e_, A.a_))) && (Lt(P2->V[4], Get(e_, A.c_)))) ? V(A.now_) : FVal(false))}), Obj({{A.left_, Call(P0->V[0], {Get(e_, A.a_)})}, {A.width_, Call(P0->V[1], {Get(e_, A.a_), Get(e_, A.c_)})}, {K[237], ((Gt(Get(Get(e_, A.p_), A.cost_), 3.)) ? V(K[1618]) : V(K[1705]))}}), Cat({Get(Get(e_, A.p_), A.title_), V(K[2258]), Get(Get(e_, A.site_), A.title_), V(K[5022]), Do(F_fmt, {Get(e_, A.a_)}), V(K[5023]), Do(F_fmt, {Get(e_, A.L_)}), V(K[1555]), Do(F_fmt, {(Add(Get(e_, A.L_), Get(Get(e_, A.p_), A.cost_)))}), (Truthy(LenN(Get(e_, A.rej_))) ? (Add(V(K[5024]), Send(Send(Get(e_, A.rej_), A.map_, {Fn(F_fn_2345, P0)}), A.join_, {V(K[1319])}))) : V(K[5]))}), Cat({V(K[5026]), FVal((((Num(Get(e_, A.b_)) - Num(Get(e_, A.a_))) / (Num(Get(e_, A.c_)) - Num(Get(e_, A.a_)))) * 100.)), V(K[5027])}), Get(Get(e_, A.p_), A.title_)});
}

/* items, line 3872 */
static FVal F_items_12(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4787 = NewEnv(P0, 2);
	E4787->V[0] = C[0];
	E4787->V[1] = C[1];
	return Send(P0->V[0], A.map_, {Fn(F_fn_2344, E4787)});
}

/* line 3872 */
static FVal F_fn_2343(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4786 = NewEnv(P0, 1);
	E4786->V[0] = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.id_, (Add(V(A.e_), i_))}, {A.h_, FVal(23.)}, {A.label_, (Truthy(i_) ? V(K[5]) : V(A.Arrivals_))}, {A.items_, Fn(F_items_12, E4786)}});
}

/* line 3873 */
static FVal F_fn_2347(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_html, {Tpl(1066), Get(e_, A.id_), Cat({V(K[5042]), FVal(((Num(Get(Get(e_, A.p_), A.cost_)) / Num(Get(Get(P0->V[1], A.limits_), A.load_))) * 100.)), V(K[3189]), ((Gt(Get(Get(e_, A.p_), A.cost_), 3.)) ? V(K[1618]) : V(K[1705]))}), Get(Get(e_, A.p_), A.title_)});
}

/* act, line 3874 */
static FVal F_act_165(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.play_, FVal(!Truthy(Get(P0->V[2], A.play_)))}})});
}

/* line 3874 */
static FVal F_fn_2348(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.diff_, v_}})});
}

/* line 3874 */
static FVal F_fn_2349(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	const FVal Q2 = AsList(ItemAt(Q1, 1));
	FVal t_ = ItemAt(Q2, 0);
	return Arr({k_, t_});
}

/* line 3874 */
static FVal F_fn_2350(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.party_, v_}})});
}

/* line 3874 */
static FVal F_fn_2351(const FCall& C)
{
	const FVal& n_ = C[0];
	return Arr({n_, ToText(n_)});
}

/* line 3874 */
static FVal F_fn_2353(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Le(Get(x_, A.t_), P0->V[4])));
}

/* line 3874 */
static FVal F_fn_2352(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal q_ = Send(Send(FArrB().Spread(Get(P0->V[3], A.log_)).End(), A.reverse_, {}), A.find_, {Fn(F_fn_2353, P0)});
	return (Truthy(q_) ? (Truthy(Get(q_, A.e_)) ? Cat({Get(Get(Get(q_, A.e_), A.p_), A.title_), V(K[5044]), Get(Get(Get(q_, A.e_), A.site_), A.title_)}) : Get(q_, A.no_)) : V(K[5]));
}

/* line 3874 */
static FVal F_fn_2354(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.seed_, FVal(JsRound(Num(v_)))}})});
}

/* act, line 3874 */
static FVal F_act_166(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.seed_, FVal((Mod(((Num(Get(P0->V[2], A.seed_)) * 7.) + 13.), 9973.)))}, {A.head_, FVal(0.)}})});
}

/* line 3874 */
static FVal F_fn_2355(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.director_), P0->V[0], Obj({{A.head_, v_}, {A.play_, FVal(false)}})});
}

/* line 3874 */
static FVal F_fn_2356(const FCall& C)
{
	const FVal& v_ = C[0];
	return (Add(Do(F_fmt, {v_}), (Truthy(v_) ? V(K[5]) : V(K[1404]))));
}

/* DirStage, line 3868 */
FVal F_DirStage(const FCall& C)
{
	FEnvPtr E4771 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E4771->V[0] = Get(Q1, A.id_);
	E4771->V[1] = Get(Q1, A.r_);
	E4771->V[2] = Do(F_dirUi, {E4771->V[0]});
	E4771->V[3] = Do(F_useMemo, {Fn(F_fn_2331, E4771), Arr({E4771->V[1], Get(E4771->V[2], A.seed_), Get(E4771->V[2], A.party_), Get(E4771->V[2], A.diff_)})});
	E4771->V[4] = Do(F_clamp, {Get(E4771->V[2], A.head_), FVal(0.), Get(E4771->V[1], A.seconds_)});
	FVal live_ = Send(E4771->V[3], A.at_, {E4771->V[4]});
	FVal L_ = Send(E4771->V[3], A.cost_, {E4771->V[4]});
	FVal I_ = Do(F_curveAt, {Get(E4771->V[1], A.intensity_), E4771->V[4]});
	E4771->V[5] = Fn(F_up_18, E4771);
	Do(F_useTicker, {Get(E4771->V[2], A.play_), Fn(F_fn_2332, E4771)});
	E4771->V[6] = FVal(JsMaxOf(FArrB().Add(FVal((Num(Get(Get(E4771->V[1], A.limits_), A.load_)) * 1.12))).Spread(Send(Get(E4771->V[3], A.target_), A.map_, {Fn(F_fn_2333, E4771)})).List()));
	FVal P_ = Fn(F_P_2, E4771);
	FVal lanes_ = FArrB().Add(Obj({{A.id_, V(A.i_)}, {A.h_, FVal(74.)}, {A.label_, Do(F_html, {Tpl(1060), Do(F_fmt, {I_, FVal(2.)})})}, {A.items_, Do(F_html, {Tpl(1061), Fn(F_fn_2335, E4771), P->Curve_, FVal(74.), Get(E4771->V[1], A.intensity_), Fn(F_fn_2336, E4771), Fn(F_fn_2337, E4771), Fn(F_fn_2338, E4771)})}})).Add(Obj({{A.id_, V(A.l_)}, {A.h_, FVal(64.)}, {A.label_, Do(F_html, {Tpl(1062), Do(F_fmt, {L_}), Do(F_fmt, {FVal(JsMin({Num(Send(E4771->V[3], A.goal_, {E4771->V[4]})), Num(Get(Get(E4771->V[1], A.limits_), A.load_))})), FVal(1.)})})}, {A.items_, Do(F_html, {Tpl(1063), Cat({V(K[5019]), FVal((100. - ((Num(Get(Get(E4771->V[1], A.limits_), A.load_)) / Num(E4771->V[6])) * 100.))), V(A.H1000_)}), Call(P_, {Get(E4771->V[3], A.target_)}), (Add(Call(P_, {Send(Get(E4771->V[3], A.load_), A.flatMap_, {Fn(F_fn_2341, E4771)})}), V(K[3791]))), Call(P_, {Send(Get(E4771->V[3], A.load_), A.flatMap_, {Fn(F_fn_2342, E4771)})})})}})).Spread(Send(Send(Get(E4771->V[3], A.lanes_), A.slice_, {FVal(0.), FVal(7.)}), A.map_, {Fn(F_fn_2343, E4771)})).End();
	return Do(F_html, {Tpl(1065), P->DirMap_, E4771->V[0], E4771->V[1], E4771->V[3], E4771->V[4], Do(F_fmt, {FVal(LenN(live_))}), Get(Get(E4771->V[1], A.limits_), A.heads_), Send(live_, A.map_, {Fn(F_fn_2347, E4771)}), Cat({V(K[5043]), FVal((JsMin({1., (Num(Send(E4771->V[3], A.goal_, {E4771->V[4]})) / Num(Get(Get(E4771->V[1], A.limits_), A.load_)))}) * 100.)), V(K[29])}), Do(F_fmt, {L_}), Get(Get(E4771->V[1], A.limits_), A.load_), Do(F_btn, {Obj({{A.icon_, (Truthy(Get(E4771->V[2], A.play_)) ? V(A.pause_) : V(A.play_))}, {A.kind_, V(K[3825])}, {A.id_, V(A.play_)}, {A.tip_, V(K[3827])}, {A.act_, Fn(F_act_165, E4771)}})}), Do(F_fmt, {E4771->V[4], FVal(1.)}), P->Seg_, Get(E4771->V[2], A.diff_), Fn(F_fn_2348, E4771), Send(Entries(P->DIFF_), A.map_, {Fn(F_fn_2349, E4771)}), P->Seg_, Get(E4771->V[2], A.party_), Fn(F_fn_2350, E4771), Send(Arr({FVal(1.), FVal(2.), FVal(3.), FVal(4.)}), A.map_, {Fn(F_fn_2351, E4771)}), Call(Fn(F_fn_2352, E4771), {}), P->SayNum_, Get(E4771->V[2], A.seed_), Fn(F_fn_2354, E4771), Do(F_btn, {Obj({{A.icon_, V(A.dice_)}, {A.kind_, V(K[2242])}, {A.tip_, V(K[5045])}, {A.act_, Fn(F_act_166, E4771)}})}), P->Timeline_, Get(E4771->V[1], A.seconds_), lanes_, E4771->V[4], Fn(F_fn_2355, E4771), Fn(F_fn_2356, E4771), FVal(104.)});
}

/* say, line 3878 */
static FVal F_say_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	const FVal& t_ = C[1];
	const FVal& bad_ = C[2];
	return Do(F_setUi, {V(A.directorlab_), P0->V[0], FObjB().Spread(p_).Set(A.log_, Send(FArrB().Add(Obj({{A.t_, t_}, {A.bad_, bad_}, {A.k_, FVal(DateNow())}})).Spread(Get(P0->V[2], A.log_)).End(), A.slice_, {FVal(0.), FVal(12.)})).End()});
}

/* line 3878 */
static FVal F_fn_2357(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(Get(b_, A.score_)) - Num(Get(a_, A.score_))));
}

/* line 3878 */
static FVal F_fn_2358(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return FVal((!Truthy(Send(P0->V[0], A.includes_, {Get(s_, A.id_)})) && !Truthy(Do(F_siteWhy, {P1->V[1], s_, Get(P1->V[1], A.people_)}))));
}

/* pick, line 3878 */
static FVal F_pick_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4805 = NewEnv(P0, 1);
	E4805->V[0] = C[0];
	return Send(Send(FArrB().Spread(Get(P0->V[1], A.sites_)).End(), A.sort_, {Fn(F_fn_2357, E4805)}), A.find_, {Fn(F_fn_2358, E4805)});
}

/* line 3878 */
static FVal F_fn_2359(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), Get(P0->V[2], A.site_))));
}

/* line 3879 */
static FVal F_fn_2360(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal s_ = Call(P0->V[4], {P0->V[7]});
	(Truthy(s_) ? Call(P0->V[3], {Obj({{A.st_, V(A.held_)}, {A.site_, Get(s_, A.id_)}, {A.gen_, FVal(1.)}, {A.fall_, Null}}), Cat({Get(P0->V[6], A.title_), V(K[458]), Get(s_, A.title_), V(K[5046]), Get(P0->V[6], A.cost_), V(K[5047])})}) : Call(P0->V[3], {NewObj(), V(K[5048]), FVal(true)}));
	return FVal();
}

/* line 3879 */
static FVal F_fn_2362(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((!Same(x_, Get(P0->V[2], A.site_))));
}

/* line 3879 */
static FVal F_fn_2361(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FVal b_ = (Truthy(Send(P0->V[7], A.includes_, {Get(P0->V[2], A.site_)})) ? Send(P0->V[7], A.filter_, {Fn(F_fn_2362, P0)}) : FArrB().Spread(P0->V[7]).Add(Get(P0->V[2], A.site_)).End());
	Call(P0->V[3], {Obj({{A.block_, b_}}), (Truthy(Send(b_, A.includes_, {Get(P0->V[2], A.site_)})) ? Cat({V(K[5051]), (T1 = P0->V[5], IsNil(T1) ? FVal() : Get(T1, A.title_)), V(K[10])}) : Cat({(T2 = P0->V[5], IsNil(T2) ? FVal() : Get(T2, A.title_)), V(K[5052])}))});
	return FVal();
}

/* line 3879 */
static FVal F_fn_2363(const FCall& C)
{
	FEnv* const P0 = C.Env;
	if (!Truthy(Send(P0->V[7], A.includes_, {Get(P0->V[2], A.site_)})))
	{
		return Call(P0->V[3], {Obj({{A.st_, V(A.live_)}}), Cat({Get(P0->V[6], A.title_), V(K[5054]), Get(P0->V[5], A.title_), V(K[10])})});
	}
	FVal s_ = Call(P0->V[4], {P0->V[7]});
	(Truthy(s_) ? Call(P0->V[3], {Obj({{A.st_, V(A.live_)}, {A.site_, Get(s_, A.id_)}, {A.fall_, Get(P0->V[2], A.site_)}}), Cat({Get(P0->V[5], A.title_), V(K[5055]), Get(s_, A.title_), V(K[5056]), Get(P0->V[6], A.cost_), V(K[10])})}) : Call(P0->V[3], {Obj({{A.st_, V(A.none_)}}), V(K[5057]), FVal(true)}));
	return FVal();
}

/* line 3879 */
static FVal F_fn_2364(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[3], {Obj({{A.permit_, V(A.held_)}}), V(K[5059])});
}

/* line 3879 */
static FVal F_fn_2365(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[3], {Obj({{A.permit_, V(A.child_)}}), V(K[5061])});
}

/* line 3879 */
static FVal F_fn_2366(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[3], {Obj({{A.owner_, V(A.scenario_)}, {A.gen_, FVal(2.)}}), V(K[5063])});
}

/* line 3879 */
static FVal F_fn_2367(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[3], {Obj({{A.st_, V(A.gone_)}, {A.permit_, (Is(Get(P0->V[2], A.permit_), A.child_) ? V(A.child_) : Null)}}), Cat({V(K[5065]), Get(P0->V[6], A.cost_), V(K[1486]), (Is(Get(P0->V[2], A.permit_), A.child_) ? V(K[5066]) : V(K[5]))})});
}

/* line 3879 */
static FVal F_fn_2368(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[3], {Obj({{A.permit_, Null}}), V(K[5068])});
}

/* line 3880 */
static FVal F_fn_2369(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal t_ = ItemAt(Q1, 0);
	FVal on_ = ItemAt(Q1, 1);
	FVal f_ = ItemAt(Q1, 2);
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1068), i_, (Add(V(K[5075]), i_)), FVal(!Truthy(on_)), f_, t_});
}

/* line 3880 */
static FVal F_fn_2370(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(Get(Get(P->S_, A.ui_), A.st_), (Add(V(K[5077]), P0->V[0])), Obj({{A.st_, V(A.none_)}, {A.log_, NewArr()}}));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 3880 */
static FVal F_fn_2371(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), Get(P0->V[2], A.fall_))));
}

/* line 3880 */
static FVal F_fn_2372(const FCall& C)
{
	FVal T1;
	const FVal& l_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1071), (Add(Get(l_, A.k_), i_)), Do(F_cx, {V(A.qh_), (T1 = Get(l_, A.bad_), Truthy(T1) ? V(A.bad_) : T1)}), Do(F_icon, {(Truthy(Get(l_, A.bad_)) ? V(A.x_) : V(A.check_)), V(A.s_)}), Get(l_, A.t_)});
}

/* ArrivalTab, line 3877 */
FVal F_ArrivalTab(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	FEnvPtr E4803 = NewEnv(nullptr, 8);
	const FVal Q1 = C[0];
	E4803->V[0] = Get(Q1, A.id_);
	E4803->V[1] = Get(Q1, A.r_);
	E4803->V[2] = Do(F_uiOf, {V(A.directorlab_), E4803->V[0], Obj({{A.st_, V(A.none_)}, {A.log_, NewArr()}})});
	E4803->V[3] = Fn(F_say_1, E4803);
	E4803->V[4] = Fn(F_pick_4, E4803);
	E4803->V[5] = Send(Get(E4803->V[1], A.sites_), A.find_, {Fn(F_fn_2359, E4803)});
	E4803->V[6] = GetAt(Get(E4803->V[1], A.pool_), 0.);
	E4803->V[7] = (T1 = Get(E4803->V[2], A.block_), Truthy(T1) ? T1 : NewArr());
	FVal steps_ = Arr({Arr({V(A.Reserve_), FVal(Is(Get(E4803->V[2], A.st_), A.none_)), Fn(F_fn_2360, E4803)}), Arr({(Truthy((T2 = Get(E4803->V[2], A.block_), IsNil(T2) ? FVal() : Send(T2, A.includes_, {Get(E4803->V[2], A.site_)}))) ? V(K[5049]) : V(K[5050])), FVal(Is(Get(E4803->V[2], A.st_), A.held_)), Fn(F_fn_2361, E4803)}), Arr({V(K[5053]), FVal(Is(Get(E4803->V[2], A.st_), A.held_)), Fn(F_fn_2363, E4803)}), Arr({V(K[5058]), FVal((Is(Get(E4803->V[2], A.st_), A.live_) && !Truthy(Get(E4803->V[2], A.permit_)))), Fn(F_fn_2364, E4803)}), Arr({V(K[5060]), FVal(Is(Get(E4803->V[2], A.permit_), A.held_)), Fn(F_fn_2365, E4803)}), Arr({V(K[5062]), FVal((Is(Get(E4803->V[2], A.st_), A.live_) && !Is(Get(E4803->V[2], A.owner_), A.scenario_))), Fn(F_fn_2366, E4803)}), Arr({V(K[5064]), FVal(Is(Get(E4803->V[2], A.st_), A.live_)), Fn(F_fn_2367, E4803)}), Arr({V(K[5067]), FVal(Is(Get(E4803->V[2], A.permit_), A.child_)), Fn(F_fn_2368, E4803)})});
	return Do(F_html, {Tpl(1067), Send(steps_, A.map_, {Fn(F_fn_2369, E4803)}), (!Is(Get(E4803->V[2], A.st_), A.none_) ? Do(F_html, {Tpl(1069), Fn(F_fn_2370, E4803), Do(F_icon, {V(A.refresh_)})}) : FVal(false)), (T4 = (T3 = E4803->V[5], IsNil(T3) ? FVal() : Get(T3, A.title_)), Truthy(T4) ? T4 : V(A.none_)), (T5 = Get(E4803->V[2], A.fall_), Truthy(T5) ? Do(F_html, {Tpl(1070), (T6 = Send(Get(E4803->V[1], A.sites_), A.find_, {Fn(F_fn_2371, E4803)}), IsNil(T6) ? FVal() : Get(T6, A.title_))}) : T5), (Is(Get(E4803->V[2], A.st_), A.none_) ? V(A.none_) : Do(F_title, {(T7 = Get(E4803->V[2], A.owner_), Truthy(T7) ? T7 : V(A.director_))})), (T8 = GetAt(Obj({{A.held_, V(K[5079])}, {A.child_, V(K[5080])}}), Get(E4803->V[2], A.permit_)), Truthy(T8) ? T8 : V(A.free_)), (Truthy(LenN(Get(E4803->V[2], A.log_))) ? Send(Get(E4803->V[2], A.log_), A.map_, {Fn(F_fn_2372, E4803)}) : Do(F_html, {Tpl(1072)}))});
}

/* line 3883 */
static FVal F_fn_2373(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(P0->V[3], A.pick_))));
}

/* line 3883 */
static FVal F_fn_2374(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same((Add(V(K[4983]), Get(x_, A.id_))), Get(P0->V[3], A.pick_))));
}

/* up, line 3883 */
static FVal F_up_19(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {P0->V[0], P0->V[1], l_, f_, (Truthy(m_) ? (Add(P0->V[1], m_)) : m_)});
}

/* act, line 3883 */
static FVal F_act_167(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.director_), P0->V[1], Obj({{A.pick_, Null}})});
}

/* line 3884 */
static FVal F_fn_2376(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.sites_), A.splice_, {P0->V[4], FVal(1.)});
	return FVal();
}

/* line 3884 */
static FVal F_fn_2375(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[6], {V(K[5096]), Fn(F_fn_2376, P0)});
	Do(F_setUi, {V(A.director_), P0->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 3885 */
static FVal F_fn_2378(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.zones_), P1->V[5]), A.kind_, P0->V[0]);
	return FVal();
}

/* line 3885 */
static FVal F_fn_2377(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4830 = NewEnv(P0, 1);
	E4830->V[0] = C[0];
	return Call(P0->V[6], {V(K[5102]), Fn(F_fn_2378, E4830)});
}

/* line 3885 */
static FVal F_fn_2380(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.zones_), A.splice_, {P0->V[5], FVal(1.)});
	return FVal();
}

/* line 3885 */
static FVal F_fn_2379(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[6], {V(K[5103]), Fn(F_fn_2380, P0)});
	Do(F_setUi, {V(A.director_), P0->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 3886 */
static FVal F_fn_2381(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.starts_), (Truthy(Get(v_, A.event_)) ? FObjB().Set(A.event_, Get(v_, A.event_)).Spread((Truthy(Get(v_, A.subject_)) ? Obj({{A.subject_, Get(v_, A.subject_)}}) : NewObj())).End() : FVal()), V(K[4866])});
}

/* line 3886 */
static FVal F_fn_2383(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Lt(GetAt(p_, 0.), P0->V[0])));
}

/* line 3886 */
static FVal F_fn_2382(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4835 = NewEnv(P0, 1);
	const FVal& d_ = C[0];
	E4835->V[0] = C[1];
	FVal l_ = GetAt(Get(d_, A.intensity_), (LenN(Get(d_, A.intensity_)) - 1.));
	Put(d_, A.intensity_, Send(Get(d_, A.intensity_), A.filter_, {Fn(F_fn_2383, E4835)}));
	Send(Get(d_, A.intensity_), A.push_, {Arr({E4835->V[0], GetAt(l_, 1.)})});
	return FVal();
}

/* line 3887 */
static FVal F_fn_2386(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.pool_), P1->V[1]), A.set_, P0->V[0]);
	(T1 = GetAt(Get(d_, A.pool_), P1->V[1]), Put(T1, A.title_, (T3 = (T2 = Do(F_rec, {V(A.set_), P0->V[0]}), IsNil(T2) ? FVal() : Get(T2, A.title_)), Truthy(T3) ? T3 : P0->V[0])));
	return FVal();
}

/* line 3887 */
static FVal F_fn_2385(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4838 = NewEnv(P0, 1);
	E4838->V[0] = C[0];
	return Call(P1->V[6], {V(K[5124]), Fn(F_fn_2386, E4838)});
}

/* line 3887 */
static FVal F_fn_2387(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.pool_), A.splice_, {P0->V[1], FVal(1.)});
	return FVal();
}

/* act, line 3887 */
static FVal F_act_168(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[6], {V(K[5125]), Fn(F_fn_2387, P0)});
}

/* line 3887 */
static FVal F_fn_2390(const FCall& C)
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

/* line 3887 */
static FVal F_fn_2389(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E4843 = NewEnv(P0, 1);
	E4843->V[0] = C[0];
	return Call(P2->V[6], {V(K[5131]), Fn(F_fn_2390, E4843), (Add((Add(V(A.pl_), P1->V[1])), P0->V[0]))});
}

/* line 3887 */
static FVal F_fn_2388(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4842 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E4842->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	FVal st_ = ItemAt(Q1, 2);
	return Do(F_html, {Tpl(1078), E4842->V[0], t_, P->Num_, GetAt(P0->V[0], E4842->V[0]), st_, FVal(0.), FVal((Is(E4842->V[0], A.from_) || Is(E4842->V[0], A.most_))), FVal((Is(E4842->V[0], A.most_) ? Endless : 0.)), t_, Fn(F_fn_2389, E4842)});
}

/* line 3887 */
static FVal F_fn_2384(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4837 = NewEnv(P0, 2);
	E4837->V[0] = C[0];
	E4837->V[1] = C[1];
	return Do(F_html, {Tpl(1077), Get(E4837->V[0], A.id_), P->Ref_, Get(E4837->V[0], A.set_), Fn(F_fn_2385, E4837), ((LenN(Get(P0->V[2], A.pool_)) > 1.) ? Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2242])}, {A.tip_, V(A.Remove_)}, {A.act_, Fn(F_act_168, E4837)}})}) : FVal(false)), Send(Arr({Arr({V(A.weight_), V(A.Weight_), FVal(0.1)}), Arr({V(A.cost_), V(A.Load_), FVal(1.)}), Arr({V(A.stays_), V(K[5126]), FVal(1.)}), Arr({V(A.from_), V(K[5127]), FVal(0.1)}), Arr({V(A.most_), V(K[5128]), FVal(1.)})}), A.map_, {Fn(F_fn_2388, E4837)})});
}

/* line 3887 */
static FVal F_fn_2393(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), (Add((Add(P1->V[0], V(A.__))), P0->V[0])))));
}

/* line 3887 */
static FVal F_fn_2392(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E4847 = NewEnv(P0, 1);
	const FVal& d_ = C[0];
	E4847->V[0] = FVal(1.);
	while (Truthy(Send(Get(d_, A.pool_), A.some_, {Fn(F_fn_2393, E4847)})))
	{
		Step(E4847->V[0], 1, false);
	}
	(T1 = Get(d_, A.pool_), Send(T1, A.push_, {Obj({{A.id_, (Add((Add(P0->V[0], V(A.__))), E4847->V[0]))}, {A.set_, P0->V[0]}, {A.title_, (T2 = Do(F_rec, {V(A.set_), P0->V[0]}), IsNil(T2) ? FVal() : Get(T2, A.title_))}, {A.weight_, FVal(1.)}, {A.cost_, FVal(1.)}, {A.stays_, FVal(20.)}})}));
	return FVal();
}

/* set, line 3887 */
static FVal F_set_14(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4846 = NewEnv(P0, 1);
	E4846->V[0] = C[0];
	return Call(P0->V[6], {V(K[5132]), Fn(F_fn_2392, E4846)});
}

/* line 3887 */
static FVal F_fn_2391(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_pickRecord, {Get(e_, A.currentTarget_), Obj({{A.kind_, V(A.set_)}, {A.create_, FVal(false)}, {A.set_, Fn(F_set_14, P0)}})});
}

/* line 3889 */
static FVal F_fn_2395(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), (Add(V(A.place__), P0->V[0])))));
}

/* line 3889 */
static FVal F_fn_2396(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.sites_), A.push_, {Obj({{A.id_, (Add(V(A.place__), P0->V[0]))}, {A.title_, V(K[5134])}, {A.x_, FVal(12.)}, {A.y_, FVal(4.5)}, {A.score_, FVal(60.)}})});
	return FVal();
}

/* line 3889 */
static FVal F_fn_2394(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4849 = NewEnv(P0, 1);
	E4849->V[0] = FVal(1.);
	while (Truthy(Send(Get(P0->V[2], A.sites_), A.some_, {Fn(F_fn_2395, E4849)})))
	{
		Step(E4849->V[0], 1, false);
	}
	Call(P0->V[6], {V(K[5133]), Fn(F_fn_2396, E4849)});
	Do(F_setUi, {V(A.director_), P0->V[1], Obj({{A.pick_, (Add(V(A.place__), E4849->V[0]))}})});
	return FVal();
}

/* line 3889 */
static FVal F_fn_2398(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), (Add(V(A.area__), P0->V[0])))));
}

/* line 3889 */
static FVal F_fn_2399(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.zones_), A.push_, {Obj({{A.id_, (Add(V(A.area__), P0->V[0]))}, {A.kind_, V(A.deny_)}, {A.title_, V(K[1758])}, {A.x_, FVal(10.)}, {A.y_, FVal(8.)}, {A.w_, FVal(4.)}, {A.h_, FVal(3.)}})});
	return FVal();
}

/* line 3889 */
static FVal F_fn_2397(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4852 = NewEnv(P0, 1);
	E4852->V[0] = FVal(1.);
	while (Truthy(Send(Get(P0->V[2], A.zones_), A.some_, {Fn(F_fn_2398, E4852)})))
	{
		Step(E4852->V[0], 1, false);
	}
	Call(P0->V[6], {V(K[5135]), Fn(F_fn_2399, E4852)});
	Do(F_setUi, {V(A.director_), P0->V[1], Obj({{A.pick_, (Add(V(K[5136]), E4852->V[0]))}})});
	return FVal();
}

/* DirInspect, line 3882 */
FVal F_DirInspect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E4822 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E4822->V[0] = Get(Q1, A.kind_);
	E4822->V[1] = Get(Q1, A.id_);
	E4822->V[2] = Get(Q1, A.r_);
	E4822->V[3] = Do(F_dirUi, {E4822->V[1]});
	FVal s_ = Send(Get(E4822->V[2], A.sites_), A.find_, {Fn(F_fn_2373, E4822)});
	E4822->V[4] = Send(Get(E4822->V[2], A.sites_), A.indexOf_, {s_});
	FVal z_ = (T2 = (T1 = Get(E4822->V[3], A.pick_), IsNil(T1) ? FVal() : Send(T1, A.startsWith_, {V(K[4983])})), Truthy(T2) ? Send(Get(E4822->V[2], A.zones_), A.find_, {Fn(F_fn_2374, E4822)}) : T2);
	E4822->V[5] = Send(Get(E4822->V[2], A.zones_), A.indexOf_, {z_});
	E4822->V[6] = Fn(F_up_19, E4822);
	FVal back_ = Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[5082])}, {A.act_, Fn(F_act_167, E4822)}})});
	if (Truthy(s_))
	{
		FVal why_ = Do(F_siteWhy, {E4822->V[2], s_, Get(E4822->V[2], A.people_)});
		return Do(F_html, {Tpl(1073), P->InspHead_, Do(F_icon, {V(A.pin_)}), Get(s_, A.title_), (Truthy(why_) ? (Add(V(K[4083]), why_)) : V(K[5090])), back_, P->Section_, P->TextF_, E4822->V[0], E4822->V[1], Cat({V(K[5091]), E4822->V[4], V(K[2623])}), P->NumF_, E4822->V[0], E4822->V[1], Cat({V(K[5091]), E4822->V[4], V(K[5092])}), FVal(0.), FVal(100.), FVal(50.), P->NumF_, E4822->V[0], E4822->V[1], Cat({V(K[5091]), E4822->V[4], V(K[5093])}), FVal(0.2), FVal(0.), FVal(25.), P->NumF_, E4822->V[0], E4822->V[1], Cat({V(K[5091]), E4822->V[4], V(K[5094])}), FVal(0.2), FVal(0.), FVal(14.5), P->SwitchF_, E4822->V[0], E4822->V[1], Cat({V(K[5091]), E4822->V[4], V(K[5095])}), P->Section_, Fn(F_fn_2375, E4822), Do(F_icon, {V(A.trash_)})});
	}
	if (Truthy(z_))
	{
		return Do(F_html, {Tpl(1074), P->InspHead_, Do(F_icon, {V(A.fit_)}), Do(F_title, {(T3 = Get(z_, A.title_), Truthy(T3) ? T3 : V(A.Area_))}), (Is(Get(z_, A.kind_), A.allow_) ? V(K[5099]) : V(K[5100])), back_, P->Section_, P->TextF_, E4822->V[0], E4822->V[1], Cat({V(K[5101]), E4822->V[5], V(K[2623])}), P->Field_, P->Seg_, Get(z_, A.kind_), Fn(F_fn_2377, E4822), Arr({Arr({V(A.allow_), V(A.Allowed_)}), Arr({V(A.deny_), V(A.Never_)})}), P->Field_, P->Section_, Fn(F_fn_2379, E4822), Do(F_icon, {V(A.trash_)})});
	}
	return Do(F_html, {Tpl(1075), P->InspHead_, Do(F_html, {Tpl(1076), P->RecArt_, E4822->V[0], E4822->V[2], FVal(26.)}), Get(E4822->V[2], A.title_), Send(Get(P->KINDS_, A.director_), A.line_, {E4822->V[2]}), P->Section_, P->TextF_, E4822->V[0], E4822->V[1], FVal(2.), P->EventPick_, Obj({{A.event_, (T4 = Get(E4822->V[2], A.starts_), IsNil(T4) ? FVal() : Get(T4, A.event_))}, {A.subject_, (T5 = Get(E4822->V[2], A.starts_), IsNil(T5) ? FVal() : Get(T5, A.subject_))}}), Fn(F_fn_2381, E4822), P->NumF_, E4822->V[0], E4822->V[1], FVal(10.), FVal(600.), Fn(F_fn_2382, E4822), P->Section_, P->Section_, FVal(LenN(Get(E4822->V[2], A.pool_))), Send(Get(E4822->V[2], A.pool_), A.map_, {Fn(F_fn_2384, E4822)}), Fn(F_fn_2391, E4822), Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, P->Section_, P->NumF_, E4822->V[0], E4822->V[1], FVal(0.), FVal(0.5), P->NumF_, E4822->V[0], E4822->V[1], FVal(0.5), FVal(0.5), P->NumF_, E4822->V[0], E4822->V[1], FVal(1.), P->NumF_, E4822->V[0], E4822->V[1], FVal(1.), P->Section_, P->Section_, P->NumF_, E4822->V[0], E4822->V[1], FVal(0.), FVal(0.5), P->NumF_, E4822->V[0], E4822->V[1], FVal(0.), FVal(0.5), P->NumF_, E4822->V[0], E4822->V[1], FVal(0.), FVal(0.5), P->Section_, Fn(F_fn_2394, E4822), Do(F_icon, {V(A.pin_)}), Fn(F_fn_2397, E4822), Do(F_icon, {V(A.fit_)}), P->UsesSect_, E4822->V[0], E4822->V[1]});
}

/* dirUi, line 3856 */
FVal F_dirUi(const FCall& C)
{
	const FVal& id_ = C[0];
	return Do(F_uiOf, {V(A.director_), id_, Obj({{A.seed_, FVal(7.)}, {A.party_, FVal(2.)}, {A.diff_, V(A.normal_)}, {A.head_, FVal(0.)}, {A.pick_, Null}})});
}

/* dock, line 3891 */
static FVal F_dock_8(const FCall& C)
{
	return Arr({Arr({V(A.arrival_), V(K[5138]), V(A.pin_), P->ArrivalTab_})});
}

/* keys, line 3891 */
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

/* line 3899 */
static FVal F_fn_2400(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& v_ = C[0];
	return (T1 = Send(Get(v_, A.from_), A.includes_, {Get(P0->V[1], A.state_)}), Truthy(T1) ? FVal(!((Lt(Get(v_, A.stock_), 0.)) && (Le(Get(P0->V[1], A.stock_), 0.)))) : T1);
}

/* line 3899 */
static FVal F_fn_2401(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	const FVal& v_ = C[0];
	FVal j_ = Do(F_judge, {Get(v_, A.when_), P0->V[4]});
	FVal busy_ = (T2 = (T1 = Get(P0->V[1], A.hold_), Truthy(T1) ? FVal((!Same(Get(Get(P0->V[1], A.hold_), A.who_), P0->V[2]))) : T1), Truthy(T2) ? FVal((Lt((T3 = Get(P0->V[0], A.slots_), Truthy(T3) ? T3 : FVal(1.)), 2.))) : T2);
	return Obj({{A.v_, v_}, {A.ok_, FVal(((Same(Get(j_, A.t_), FVal(true))) && !Truthy(busy_)))}, {A.why_, (Truthy(busy_) ? Cat({V(K[5139]), Send(P->W_, A.name_, {P0->V[3], Get(Get(P0->V[1], A.hold_), A.who_)})}) : ((Same(Get(j_, A.t_), FVal(true))) ? Null : (T5 = (T4 = GetAt(Do(F_whyNot, {Get(v_, A.when_), P0->V[4]}), FVal(0.)), IsNil(T4) ? FVal() : Get(T4, A.text_)), Truthy(T5) ? T5 : Do(F_condText, {Get(v_, A.when_)}))))}});
}

/* offersOf, line 3897 */
FVal F_offersOf(const FCall& C)
{
	FEnvPtr E4859 = NewEnv(nullptr, 5);
	E4859->V[0] = C[0];
	E4859->V[1] = C[1];
	E4859->V[2] = C[2];
	E4859->V[3] = Get(P->S_, A.world_);
	E4859->V[4] = Obj({{A.w_, E4859->V[3]}, {A.who_, E4859->V[2]}, {A.target_, Do(F_foeOf, {E4859->V[3]})}});
	return Send(Send(Get(E4859->V[0], A.verbs_), A.filter_, {Fn(F_fn_2400, E4859)}), A.map_, {Fn(F_fn_2401, E4859)});
}

/* log, line 3902 */
static FVal F_log_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	double D1 = 0;
	const FVal& t_ = C[0];
	const FVal& bad_ = C[1];
	return Obj({{A.t_, t_}, {A.bad_, bad_}, {A.who_, P0->V[2]}, {A.k_, FVal((D1 = DateNow(), D1 + RandomNow()))}, {A.fence_, Get(P0->V[3], A.fence_)}});
}

/* end, line 3902 */
static FVal F_end_9(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& p_ = C[0];
	return Do(F_setUi, {V(A.object_), P0->V[0], FObjB().Set(A.hold_, Null).Spread(p_).Set(A.log_, Send(FArrB().Spread((T1 = Get(p_, A.log_), Truthy(T1) ? T1 : NewArr())).Spread(Get(P0->V[3], A.log_)).End(), A.slice_, {FVal(0.), FVal(30.)})).End()});
}

/* line 3904 */
static FVal F_fn_2402(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& p_ = C[0];
	return FVal((!Same(Get(p_, A.part_), Get(P1->V[1], A.pair_))));
}

/* line 3904 */
static FVal F_fn_2403(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Le((Num(P0->V[1]) - Num(Get(p_, A.at_))), (Add(Get(P0->V[0], A.within_), FVal(1e-09))))));
}

/* line 3904 */
static FVal F_fn_2405(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.part_), P0->V[0])));
}

/* line 3904 */
static FVal F_fn_2404(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4868 = NewEnv(P0, 1);
	E4868->V[0] = C[0];
	return Send(P0->V[2], A.some_, {Fn(F_fn_2405, E4868)});
}

/* line 3904 */
static FVal F_fn_2406(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return FVal((!Same(Get(s_, A.id_), Get(P1->V[3], A.state_))));
}

/* line 3904 */
static FVal F_fn_2407(const FCall& C)
{
	const FVal& p_ = C[0];
	return Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(p_, A.who_)});
}

/* line 3904 */
static FVal F_fn_2408(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), Get(P1->V[1], A.pair_))));
}

/* finishVerb, line 3901 */
FVal F_finishVerb(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E4862 = NewEnv(nullptr, 4);
	E4862->V[0] = C[0];
	const FVal& r_ = C[1];
	E4862->V[1] = C[2];
	E4862->V[2] = C[3];
	const FVal& again_ = C[4];
	E4862->V[3] = Do(F_objUi, {E4862->V[0], r_});
	FVal log_ = Fn(F_log_1, E4862);
	FVal end_ = Fn(F_end_9, E4862);
	if (Truthy(again_))
	{
		return Call(end_, {Obj({{A.log_, Arr({Call(log_, {Cat({V(K[47]), Get(E4862->V[1], A.title_), V(K[5140])})})})}})});
	}
	if (Truthy(Get(E4862->V[1], A.pair_)))
	{
		FEnvPtr E4865 = NewEnv(E4862, 3);
		E4865->V[0] = Get(r_, A.together_);
		E4865->V[1] = Get(E4862->V[3], A.clock_);
		FVal press_ = FArrB().Spread(Send(Get(E4862->V[3], A.press_), A.filter_, {Fn(F_fn_2402, E4865)})).Add(Obj({{A.part_, Get(E4862->V[1], A.pair_)}, {A.at_, E4865->V[1]}, {A.who_, E4862->V[2]}})).End();
		E4865->V[2] = Send(press_, A.filter_, {Fn(F_fn_2403, E4865)});
		FVal done_ = Send(Get(E4865->V[0], A.parts_), A.every_, {Fn(F_fn_2404, E4865)});
		if (Truthy(done_))
		{
			FVal s_ = Send(Get(r_, A.states_), A.find_, {Fn(F_fn_2406, E4865)});
			Do(F_keep, {Do(F_commit, {Get(r_, A.title_), Get(P->S_, A.world_), Arr({Obj({{A.do_, V(A.object_set_)}, {A.object_, E4862->V[0]}, {A.state_, Get(s_, A.id_)}})}), Obj({{A.who_, E4862->V[2]}}), V(A.interactions_)})});
			return Call(end_, {Obj({{A.press_, NewArr()}, {A.marks_, FArrB().Spread((T1 = Get(E4862->V[3], A.marks_), Truthy(T1) ? T1 : NewArr())).Add(Obj({{A.part_, Get(E4862->V[1], A.pair_)}, {A.at_, E4865->V[1]}, {A.win_, FVal(true)}})).End()}, {A.log_, Arr({Call(log_, {Cat({V(K[5141]), Get(E4865->V[0], A.within_), V(K[5142]), Send(Do(F_uniq, {Send(E4865->V[2], A.map_, {Fn(F_fn_2407, E4865)})}), A.join_, {V(K[215])}), V(K[10])})})})}})});
		}
		return Call(end_, {Obj({{A.press_, press_}, {A.marks_, FArrB().Spread((T2 = Get(E4862->V[3], A.marks_), Truthy(T2) ? T2 : NewArr())).Add(Obj({{A.part_, Get(E4862->V[1], A.pair_)}, {A.at_, E4865->V[1]}})).End()}, {A.log_, Arr({Call(log_, {Cat({Get(Send(Get(r_, A.parts_), A.find_, {Fn(F_fn_2408, E4865)}), A.title_), V(K[5143]), Do(F_fmt, {E4865->V[1], FVal(1.)}), V(K[5144]), Get(E4865->V[0], A.within_), V(K[5145])})})})}})});
	}
	if (!IsNil(Get(E4862->V[1], A.chance_)))
	{
		FVal rng_ = Do(F_stream, {(Add(Get(Get(P->S_, A.world_), A.seed_), FVal((LenN(Get(E4862->V[3], A.log_)) * 31.))))});
		FVal q_ = Call(rng_, {});
		if ((Ge(q_, Get(E4862->V[1], A.chance_))))
		{
			return Call(end_, {Obj({{A.log_, Arr({Call(log_, {Cat({V(K[47]), Get(E4862->V[1], A.title_), V(K[5146]), Do(F_fmt, {q_, FVal(2.)}), V(K[3492]), Do(F_fmt, {Get(E4862->V[1], A.chance_), FVal(2.)}), V(K[5147]), Do(F_words, {Get(E4862->V[3], A.state_)}), V(K[10])}), FVal(true)})})}})});
		}
	}
	FVal was_ = Get(E4862->V[3], A.state_);
	FVal stock_ = ((Lt(Get(E4862->V[1], A.stock_), 0.)) ? FVal((Num(Get(E4862->V[3], A.stock_)) - 1.)) : ((Gt(Get(E4862->V[1], A.stock_), 0.)) ? Get(E4862->V[1], A.stock_) : Get(E4862->V[3], A.stock_)));
	FVal state_ = ((((Lt(Get(E4862->V[1], A.stock_), 0.)) && (Le(stock_, 0.))) && Truthy(Get(E4862->V[1], A.empty_))) ? Get(E4862->V[1], A.empty_) : (T3 = Get(E4862->V[1], A.to_), Truthy(T3) ? T3 : was_));
	FVal list_ = FArrB().Spread((T4 = Get(E4862->V[1], A.do_), Truthy(T4) ? T4 : NewArr())).Spread((((Lt(Get(E4862->V[1], A.stock_), 0.)) && Truthy(Get(r_, A.stock_))) ? Arr({Obj({{A.do_, V(A.item_give_)}, {A.item_, Get(Get(r_, A.stock_), A.item_)}, {A.count_, FVal(1.)}})}) : NewArr())).Spread((((!Same(state_, was_)) || (!Same(stock_, Get(E4862->V[3], A.stock_)))) ? Arr({Obj({{A.do_, V(A.object_set_)}, {A.object_, E4862->V[0]}, {A.state_, state_}, {A.stock_, stock_}})}) : NewArr())).End();
	FVal res_ = Do(F_keep, {Do(F_commit, {Cat({Get(E4862->V[1], A.title_), V(K[458]), Get(r_, A.title_)}), Get(P->S_, A.world_), list_, Obj({{A.who_, E4862->V[2]}}), V(A.interactions_)})});
	if (!Truthy(Get(res_, A.ok_)))
	{
		return Call(end_, {Obj({{A.log_, Arr({Call(log_, {Cat({Get(E4862->V[1], A.title_), V(K[458]), (T5 = Get(res_, A.say_), Truthy(T5) ? T5 : GetAt(P->WHY_, Get(res_, A.why_))), V(K[5148]), Send(Get(r_, A.title_), A.toLowerCase_, {}), V(K[5149])}), FVal(true)})})}})});
	}
	Call(end_, {Obj({{A.last_, Obj({{A.v_, E4862->V[1]}, {A.who_, E4862->V[2]}})}, {A.log_, Arr({Call(log_, {Cat({Send(P->W_, A.name_, {Get(P->S_, A.world_), E4862->V[2]}), V(K[458]), Get(E4862->V[1], A.title_), ((!Same(state_, was_)) ? Cat({V(K[5150]), Do(F_words, {state_}), V(K[5151])}) : V(K[5])), ((Lt(Get(E4862->V[1], A.stock_), 0.)) ? Cat({V(K[1486]), Do(F_fmt, {stock_}), V(K[5152])}) : V(K[5])), V(K[10])})})})}})});
	return FVal();
}

/* stop, line 3912 */
static FVal F_stop_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	Send(W.window_, A.removeEventListener_, {V(A.pointerup_), P0->V[1]});
	Send(W.window_, A.removeEventListener_, {V(A.keyup_), P0->V[1]});
	FVal c_ = Do(F_objUi, {P1->V[1], P1->V[2]});
	if ((Truthy(Get(c_, A.hold_)) && (Same(Get(c_, A.fence_), P0->V[0]))))
	{
		Do(F_setUi, {V(A.object_), P1->V[1], Obj({{A.hold_, Null}, {A.log_, FArrB().Add(Obj({{A.t_, Cat({Send(P->W_, A.name_, {Get(P->S_, A.world_), P1->V[3]}), V(K[5153]), Do(F_fmt, {Get(Get(c_, A.hold_), A.t_), FVal(1.)}), V(K[5154])})}, {A.bad_, FVal(true)}, {A.who_, P1->V[3]}, {A.k_, FVal(DateNow())}})).Spread(Get(c_, A.log_)).End()}})});
	}
	return FVal();
}

/* down, line 3912 */
static FVal F_down_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4876 = NewEnv(P0, 2);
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
	E4876->V[0] = (Add(Get(P0->V[4], A.fence_), FVal(1.)));
	Do(F_setUi, {V(A.object_), P0->V[1], Obj({{A.hold_, Obj({{A.v_, Get(P0->V[5], A.id_)}, {A.who_, P0->V[3]}, {A.t_, FVal(0.)}})}, {A.fence_, E4876->V[0]}})});
	E4876->V[1] = Fn(F_stop_2, E4876);
	Send(W.window_, A.addEventListener_, {V(A.pointerup_), E4876->V[1]});
	Send(W.window_, A.addEventListener_, {V(A.keyup_), E4876->V[1]});
	return FVal();
}

/* line 3913 */
static FVal F_fn_2409(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if (((Is(Get(e_, A.key_), A.Enter_) || Is(Get(e_, A.key_), K[6])) && !Truthy(Get(e_, A.repeat_))))
	{
		Call(P0->V[6], {e_});
	}
	return FVal();
}

/* Prompt, line 3911 */
FVal F_Prompt(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E4875 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E4875->V[0] = Get(Q1, A.o_);
	E4875->V[1] = Get(Q1, A.id_);
	E4875->V[2] = Get(Q1, A.r_);
	E4875->V[3] = Get(Q1, A.who_);
	E4875->V[4] = Do(F_objUi, {E4875->V[1], E4875->V[2]});
	const FVal Q2 = E4875->V[0];
	E4875->V[5] = Get(Q2, A.v_);
	FVal mine_ = FVal(((Same((T1 = Get(E4875->V[4], A.hold_), IsNil(T1) ? FVal() : Get(T1, A.v_)), Get(E4875->V[5], A.id_))) && (Same(Get(Get(E4875->V[4], A.hold_), A.who_), E4875->V[3]))));
	E4875->V[6] = Fn(F_down_2, E4875);
	return Do(F_html, {Tpl(1079), Do(F_cx, {V(A.prompt_), (!Truthy(Get(E4875->V[0], A.ok_)) ? V(A.shut_) : FVal(false)), (Truthy(mine_) ? V(A.held_) : mine_)}), Cat({V(K[5157]), Get(E4875->V[5], A.id_), V(K[192]), E4875->V[3]}), E4875->V[6], Fn(F_fn_2409, E4875), (T2 = Get(E4875->V[0], A.why_), Truthy(T2) ? T2 : FVal()), Get(E4875->V[5], A.key_), (Is(Get(E4875->V[5], A.gesture_), A.hold_) ? Do(F_html, {Tpl(1080), FVal((100. - (Truthy(mine_) ? ((Num(Get(Get(E4875->V[4], A.hold_), A.t_)) / Num(Get(E4875->V[5], A.seconds_))) * 100.) : 0.)))}) : FVal(false)), Get(E4875->V[5], A.title_), (Is(Get(E4875->V[5], A.gesture_), A.hold_) ? Do(F_html, {Tpl(1081), Do(F_fmt, {Get(E4875->V[5], A.seconds_), FVal(1.)}), (!IsNil(Get(E4875->V[5], A.chance_)) ? Cat({V(K[1319]), Do(F_pct, {Get(E4875->V[5], A.chance_), FVal(0.)})}) : V(K[5]))}) : FVal(false)), (T3 = Get(E4875->V[0], A.why_), Truthy(T3) ? Do(F_html, {Tpl(1082), Get(E4875->V[0], A.why_)}) : T3)});
}

/* line 3916 */
static FVal F_fn_2410(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), Get(P0->V[2], A.state_))));
}

/* line 3917 */
static FVal F_fn_2412(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(Get(P0->V[0], A.hold_), A.v_))));
}

/* line 3917 */
static FVal F_fn_2411(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4881 = NewEnv(P0, 1);
	const FVal& dt_ = C[0];
	E4881->V[0] = Do(F_objUi, {P0->V[0], P0->V[1]});
	FVal n_ = Obj({{A.clock_, (Add(Get(E4881->V[0], A.clock_), dt_))}});
	if (Truthy(Get(E4881->V[0], A.hold_)))
	{
		FVal v_ = Send(Get(P0->V[1], A.verbs_), A.find_, {Fn(F_fn_2412, E4881)});
		FVal t_ = (Add(Get(Get(E4881->V[0], A.hold_), A.t_), dt_));
		if ((Ge(t_, Get(v_, A.seconds_))))
		{
			AssignAll({E4881->V[0], n_});
			return Do(F_finishVerb, {P0->V[0], P0->V[1], v_, Get(Get(E4881->V[0], A.hold_), A.who_)});
		}
		Put(n_, A.hold_, FObjB().Spread(Get(E4881->V[0], A.hold_)).Set(A.t_, t_).End());
	}
	Do(F_setUi, {V(A.object_), P0->V[0], n_});
	return FVal();
}

/* line 3918 */
static FVal F_fn_2413(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return Obj({{A.id_, Get(s_, A.id_)}, {A.x_, Get(s_, A.x_)}, {A.y_, Get(s_, A.y_)}, {A.w_, FVal(150.)}, {A.sel_, FVal((Same(Get(P0->V[2], A.pick_), (Add(V(K[4262]), Get(s_, A.id_))))))}, {A.tone_, ((Same(Get(s_, A.id_), Get(P0->V[2], A.state_))) ? V(K[4248]) : V(K[390]))}, {A.el_, Do(F_html, {Tpl(1083), Do(F_cx, {V(A.stnode_), ((Same(Get(s_, A.id_), Get(P0->V[2], A.state_))) ? V(A.now_) : FVal(false))}), ((Same(Get(s_, A.id_), Get(P0->V[1], A.starts_))) ? Do(F_html, {Tpl(1084)}) : FVal(false)), Get(s_, A.title_)})}});
}

/* line 3918 */
static FVal F_fn_2416(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((!Same(Get(s_, A.id_), P0->V[0])));
}

/* line 3918 */
static FVal F_fn_2417(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& q_ = C[0];
	return (T1 = Send(Get(q_, A.from_), A.includes_, {P0->V[0]}), Truthy(T1) ? FVal((Same((T2 = Get(q_, A.to_), Truthy(T2) ? T2 : Get(q_, A.empty_)), P0->V[1]))) : T1);
}

/* line 3918 */
static FVal F_fn_2418(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), P0->V[2])));
}

/* line 3918 */
static FVal F_fn_2419(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), P0->V[0])));
}

/* d, line 3918 */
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

/* line 3918 */
static FVal F_fn_2420(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Do(F_setUi, {V(A.object_), P2->V[0], Obj({{A.pick_, (Add(V(K[5165]), Get(P1->V[0], A.id_)))}})});
}

/* line 3918 */
static FVal F_fn_2415(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	FEnvPtr E4887 = NewEnv(P0, 6);
	E4887->V[0] = C[0];
	const FVal& i_ = C[1];
	E4887->V[1] = (T1 = Get(P0->V[0], A.to_), Truthy(T1) ? T1 : Get(P0->V[0], A.empty_));
	if ((!Truthy(E4887->V[1]) && !Truthy(Get(P0->V[0], A.pair_))))
	{
		return Null;
	}
	E4887->V[2] = (Truthy(Get(P0->V[0], A.pair_)) ? (T2 = Send(Get(P1->V[1], A.states_), A.find_, {Fn(F_fn_2416, E4887)}), IsNil(T2) ? FVal() : Get(T2, A.id_)) : E4887->V[1]);
	E4887->V[3] = Send(Get(P1->V[1], A.verbs_), A.filter_, {Fn(F_fn_2417, E4887)});
	E4887->V[4] = Send(E4887->V[3], A.indexOf_, {P0->V[0]});
	E4887->V[5] = FVal((T3 = Send(Get(P1->V[1], A.states_), A.findIndex_, {Fn(F_fn_2418, E4887)}), Lt(T3, Send(Get(P1->V[1], A.states_), A.findIndex_, {Fn(F_fn_2419, E4887)}))));
	return Obj({{A.id_, (Add((Add(Get(P0->V[0], A.id_), V(K[31]))), E4887->V[0]))}, {A.a_, E4887->V[0]}, {A.b_, E4887->V[2]}, {A.ap_, V(A.out_)}, {A.bp_, V(A.in_)}, {A.sel_, FVal((Same(Get(P1->V[2], A.pick_), (Add(V(K[5165]), Get(P0->V[0], A.id_))))))}, {A.tone_, V(K[5166])}, {A.d_, Fn(F_d_3, E4887)}, {A.label_, (Truthy(i_) ? Null : Do(F_html, {Tpl(1085), Do(F_cx, {V(A.econd_), ((Same(Get(P1->V[2], A.pick_), (Add(V(K[5165]), Get(P0->V[0], A.id_))))) ? V(A.on_) : FVal(false))}), Cat({V(K[5167]), FVal((Truthy(E4887->V[5]) ? ((74. + (Num(E4887->V[4]) * 20.)) * 0.97) : ((Num(E4887->V[4]) - ((LenN(E4887->V[3]) - 1.) / 2.)) * 42.))), V(K[5168])}), Fn(F_fn_2420, E4887), Get(P0->V[0], A.key_), Get(P0->V[0], A.title_)}))}});
}

/* line 3918 */
static FVal F_fn_2414(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4886 = NewEnv(P0, 1);
	E4886->V[0] = C[0];
	return Send(Send(Get(E4886->V[0], A.from_), A.map_, {Fn(F_fn_2415, E4886)}), A.filter_, {W.Boolean_});
}

/* line 3919 */
static FVal F_fn_2423(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal((Same(Get(Get(o_, A.v_), A.part_), Get(P0->V[0], A.id_))));
}

/* line 3919 */
static FVal F_fn_2422(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	return Send(Do(F_offersOf, {P1->V[1], P1->V[2], q_}), A.some_, {Fn(F_fn_2423, P0)});
}

/* line 3919 */
static FVal F_fn_2426(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(P2->V[0], A.id_))));
}

/* line 3919 */
static FVal F_fn_2425(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	FVal z_ = Send(Get(d_, A.parts_), A.find_, {Fn(F_fn_2426, P0)});
	Put(z_, A.x_, FVal(JsRound(Num(Do(F_clamp, {FVal((((Num(Get(P0->V[0], A.x_)) - Num(Get(P1->V[0], A.left_))) / Num(Get(P1->V[0], A.width_))) * 100.)), FVal(2.), FVal(98.)})))));
	Put(z_, A.y_, FVal(JsRound(Num(Do(F_clamp, {FVal((((Num(Get(P0->V[0], A.y_)) - Num(Get(P1->V[0], A.top_))) / Num(Get(P1->V[0], A.height_))) * 100.)), FVal(2.), FVal(98.)})))));
	return FVal();
}

/* move, line 3919 */
static FVal F_move_25(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E4898 = NewEnv(P0, 1);
	E4898->V[0] = C[0];
	return Do(F_change, {V(A.object_), P2->V[0], V(K[5177]), Fn(F_fn_2425, E4898), (Add(P2->V[0], Get(P1->V[0], A.id_)))});
}

/* line 3919 */
static FVal F_fn_2424(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4897 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	Do(F_setUi, {V(A.object_), P1->V[0], Obj({{A.pick_, (Add(V(K[5174]), Get(P0->V[0], A.id_)))}})});
	E4897->V[0] = Send(Get(Get(e_, A.currentTarget_), A.parentElement_), A.getBoundingClientRect_, {});
	Do(F_drag, {e_, Obj({{A.threshold_, FVal(3.)}, {A.cursor_, V(A.move_)}, {A.move_, Fn(F_move_25, E4897)}})});
	return FVal();
}

/* line 3919 */
static FVal F_fn_2421(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4894 = NewEnv(P0, 1);
	E4894->V[0] = C[0];
	FVal has_ = Send(Arr({P0->V[3], P0->V[4]}), A.some_, {Fn(F_fn_2422, E4894)});
	return Do(F_html, {Tpl(1087), Get(E4894->V[0], A.id_), Do(F_cx, {V(A.hot_), (Truthy(has_) ? V(A.live_) : has_), ((Same(Get(P0->V[2], A.pick_), (Add(V(K[5174]), Get(E4894->V[0], A.id_))))) ? V(A.on_) : FVal(false))}), Cat({V(K[2952]), Get(E4894->V[0], A.x_), V(K[5175]), Get(E4894->V[0], A.y_), V(K[29])}), Get(E4894->V[0], A.title_), (Add(Get(E4894->V[0], A.title_), V(K[5176]))), Fn(F_fn_2424, E4894)});
}

/* line 3920 */
static FVal F_fn_2429(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal((Same(Get(Get(o_, A.v_), A.part_), Get(P0->V[0], A.id_))));
}

/* line 3920 */
static FVal F_fn_2428(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4902 = NewEnv(P0, 1);
	E4902->V[0] = C[0];
	return Arr({E4902->V[0], Send(P0->V[1], A.filter_, {Fn(F_fn_2429, E4902)})});
}

/* line 3920 */
static FVal F_fn_2430(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal l_ = ItemAt(Q1, 1);
	return FVal(LenN(l_));
}

/* line 3920 */
static FVal F_fn_2432(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& o_ = C[0];
	return Do(F_html, {Tpl(1091), P->Prompt_, Get(Get(o_, A.v_), A.id_), o_, P1->V[0], P1->V[1], P0->V[0]});
}

/* line 3920 */
static FVal F_fn_2431(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal p_ = ItemAt(Q1, 0);
	FVal l_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(1090), Get(p_, A.id_), Get(p_, A.title_), Send(l_, A.map_, {Fn(F_fn_2432, P0)})});
}

/* line 3920 */
static FVal F_fn_2427(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4901 = NewEnv(P0, 2);
	E4901->V[0] = C[0];
	E4901->V[1] = Do(F_offersOf, {P0->V[1], P0->V[2], E4901->V[0]});
	FVal by_ = Send(Send(Get(P0->V[1], A.parts_), A.map_, {Fn(F_fn_2428, E4901)}), A.filter_, {Fn(F_fn_2430, E4901)});
	return Do(F_html, {Tpl(1089), E4901->V[0], P->Face_, E4901->V[0], FVal(30.), Send(P->W_, A.name_, {Get(P->S_, A.world_), E4901->V[0]}), Send(by_, A.map_, {Fn(F_fn_2431, E4901)}), (!Truthy(LenN(by_)) ? Do(F_html, {Tpl(1092)}) : FVal(false))});
}

/* line 3921 */
static FVal F_fn_2433(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return Do(F_setUi, {V(A.object_), P0->V[0], Obj({{A.pick_, (Truthy(GetAt(l_, 0.)) ? (Add(V(K[4262]), GetAt(l_, 0.))) : Null)}})});
}

/* line 3921 */
static FVal F_fn_2436(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(P0->V[0], A.id_))));
}

/* line 3921 */
static FVal F_fn_2435(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	for (FIter Q1(P0->V[0]); Q1.Next();)
	{
		FEnvPtr E4910 = NewEnv(P0, 1);
		E4910->V[0] = Q1.Value;
		FVal s_ = Send(Get(d_, A.states_), A.find_, {Fn(F_fn_2436, E4910)});
		Put(s_, A.x_, Get(E4910->V[0], A.x_));
		Put(s_, A.y_, Get(E4910->V[0], A.y_));
	}
	return FVal();
}

/* line 3921 */
static FVal F_fn_2434(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4908 = NewEnv(P0, 1);
	E4908->V[0] = C[0];
	return Do(F_change, {V(A.object_), P0->V[0], V(K[5184]), Fn(F_fn_2435, E4908), (Add(P0->V[0], V(A.mv_)))});
}

/* line 3921 */
static FVal F_fn_2437(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	return Do(F_setUi, {V(A.object_), P0->V[0], Obj({{A.pick_, (Add(V(K[5165]), GetAt(Send(w_, A.split_, {V(K[31])}), 0.)))}})});
}

/* line 3921 */
static FVal F_fn_2440(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), (Add(V(A.state__), P0->V[0])))));
}

/* line 3921 */
static FVal F_fn_2441(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return FVal((Same(Get(v_, A.id_), (Add(V(A.verb__), P0->V[0])))));
}

/* line 3921 */
static FVal F_fn_2439(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E4915 = NewEnv(P0, 1);
	const FVal& d_ = C[0];
	if (!Truthy(P0->V[1]))
	{
		FEnvPtr E4916 = NewEnv(E4915, 1);
		E4916->V[0] = FVal(1.);
		while (Truthy(Send(Get(d_, A.states_), A.some_, {Fn(F_fn_2440, E4916)})))
		{
			Step(E4916->V[0], 1, false);
		}
		(P0->V[1] = (Add(V(A.state__), E4916->V[0])));
		(T1 = Get(d_, A.states_), Send(T1, A.push_, {Obj({{A.id_, P0->V[1]}, {A.title_, V(K[5186])}, {A.x_, FVal(JsRound(Num((T3 = (T2 = P0->V[2], IsNil(T2) ? FVal() : Get(T2, A.x_)), IsNil(T3) ? FVal(300.) : T3))))}, {A.y_, FVal(JsRound(Num((T5 = (T4 = P0->V[2], IsNil(T4) ? FVal() : Get(T4, A.y_)), IsNil(T5) ? FVal(100.) : T5))))}})}));
	}
	E4915->V[0] = FVal(1.);
	while (Truthy(Send(Get(d_, A.verbs_), A.some_, {Fn(F_fn_2441, E4915)})))
	{
		Step(E4915->V[0], 1, false);
	}
	(P0->V[3] = (Add(V(A.verb__), E4915->V[0])));
	Send(Get(d_, A.verbs_), A.push_, {Obj({{A.id_, P0->V[3]}, {A.title_, V(K[1631])}, {A.part_, Get(GetAt(Get(d_, A.parts_), 0.), A.id_)}, {A.from_, Arr({P0->V[0]})}, {A.to_, P0->V[1]}, {A.key_, V(A.E_)}, {A.gesture_, V(A.tap_)}, {A.do_, NewArr()}})});
	return FVal();
}

/* line 3921 */
static FVal F_fn_2438(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4914 = NewEnv(P0, 4);
	E4914->V[0] = C[0];
	const FVal& __ = C[1];
	E4914->V[1] = C[2];
	E4914->V[2] = C[3];
	E4914->V[3] = FVal();
	Do(F_change, {V(A.object_), P0->V[0], V(K[5185]), Fn(F_fn_2439, E4914)});
	Do(F_setUi, {V(A.object_), P0->V[0], Obj({{A.pick_, (Add(V(K[5165]), E4914->V[3]))}})});
	return FVal();
}

/* line 3921 */
static FVal F_fn_2444(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return FVal((!Same(Get(v_, A.id_), P0->V[0])));
}

/* line 3921 */
static FVal F_fn_2443(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.verbs_, Send(Get(d_, A.verbs_), A.filter_, {Fn(F_fn_2444, P0)}));
	return FVal();
}

/* line 3921 */
static FVal F_fn_2446(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((!Same(Get(s_, A.id_), P0->V[0])));
}

/* line 3921 */
static FVal F_fn_2448(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& f_ = C[0];
	return FVal((!Same(f_, P0->V[0])));
}

/* line 3921 */
static FVal F_fn_2447(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return FObjB().Spread(v_).Set(A.from_, Send(Get(v_, A.from_), A.filter_, {Fn(F_fn_2448, P0)})).Set(A.to_, ((Same(Get(v_, A.to_), P0->V[0])) ? FVal() : Get(v_, A.to_))).End();
}

/* line 3921 */
static FVal F_fn_2449(const FCall& C)
{
	const FVal& v_ = C[0];
	return FVal(LenN(Get(v_, A.from_)));
}

/* line 3921 */
static FVal F_fn_2445(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.states_, Send(Get(d_, A.states_), A.filter_, {Fn(F_fn_2446, P0)}));
	Put(d_, A.verbs_, Send(Send(Get(d_, A.verbs_), A.map_, {Fn(F_fn_2447, P0)}), A.filter_, {Fn(F_fn_2449, P0)}));
	if ((Same(Get(d_, A.starts_), P0->V[0])))
	{
		Put(d_, A.starts_, Get(GetAt(Get(d_, A.states_), 0.), A.id_));
	}
	return FVal();
}

/* line 3921 */
static FVal F_fn_2442(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	if ((Is(Get(e_, A.key_), A.Delete_) || Is(Get(e_, A.key_), A.Backspace_)))
	{
		FEnvPtr E4920 = NewEnv(P0, 1);
		Send(e_, A.preventDefault_, {});
		Send(e_, A.stopPropagation_, {});
		const FVal Q1 = Send((T1 = Get(P0->V[2], A.pick_), Truthy(T1) ? T1 : V(K[5])), A.split_, {V(K[31])});
		const FVal Q2 = AsList(Q1);
		FVal k_ = ItemAt(Q2, 0);
		E4920->V[0] = ItemAt(Q2, 1);
		if (Is(k_, A.v_))
		{
			Do(F_change, {V(A.object_), P0->V[0], V(K[5187]), Fn(F_fn_2443, E4920)});
		}
		if ((Is(k_, A.s_) && (LenN(Get(P0->V[1], A.states_)) > 1.)))
		{
			Do(F_change, {V(A.object_), P0->V[0], V(K[5188]), Fn(F_fn_2445, E4920)});
		}
		Do(F_setUi, {V(A.object_), P0->V[0], Obj({{A.pick_, Null}})});
	}
	return FVal();
}

/* ObjStage, line 3915 */
FVal F_ObjStage(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E4879 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E4879->V[0] = Get(Q1, A.id_);
	E4879->V[1] = Get(Q1, A.r_);
	E4879->V[2] = Do(F_objUi, {E4879->V[0], E4879->V[1]});
	E4879->V[3] = Get(E4879->V[2], A.who_);
	E4879->V[4] = Do(F_partner, {E4879->V[3]});
	FVal st_ = (T1 = Send(Get(E4879->V[1], A.states_), A.find_, {Fn(F_fn_2410, E4879)}), Truthy(T1) ? T1 : GetAt(Get(E4879->V[1], A.states_), 0.));
	Do(F_useTicker, {(!!Truthy(Get(E4879->V[2], A.hold_)) ? FVal(true) : Get(E4879->V[2], A.run_)), Fn(F_fn_2411, E4879)});
	FVal nodes_ = Send(Get(E4879->V[1], A.states_), A.map_, {Fn(F_fn_2413, E4879)});
	FVal wires_ = Send(Get(E4879->V[1], A.verbs_), A.flatMap_, {Fn(F_fn_2414, E4879)});
	return Do(F_html, {Tpl(1086), P->RecArt_, E4879->V[1], FVal(168.), Send(Get(E4879->V[1], A.parts_), A.map_, {Fn(F_fn_2421, E4879)}), (T2 = st_, IsNil(T2) ? FVal() : Get(T2, A.title_)), (Truthy(Get(E4879->V[1], A.stock_)) ? Do(F_html, {Tpl(1088), P->RecArt_, Do(F_rec, {V(A.item_), Get(Get(E4879->V[1], A.stock_), A.item_)}), FVal(15.), Do(F_fmt, {Get(E4879->V[2], A.stock_)})}) : Null), Send(Do(F_uniq, {Arr({E4879->V[3], E4879->V[4]})}), A.map_, {Fn(F_fn_2427, E4879)}), P->Board_, (Add(V(K[5183]), E4879->V[0])), E4879->V[0], nodes_, wires_, FVal(false), Obj({{A.top_, FVal(18.)}, {A.side_, FVal(26.)}, {A.bottom_, FVal(20.)}}), Fn(F_fn_2433, E4879), Fn(F_fn_2434, E4879), Fn(F_fn_2437, E4879), Fn(F_fn_2438, E4879), Fn(F_fn_2442, E4879)});
}

/* line 3924 */
static FVal F_fn_2451(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	return FVal((!Same(k_, P0->V[0])));
}

/* line 3924 */
static FVal F_fn_2450(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	Put(n_, A.objects_, FromEntries(Send(Entries((T1 = Get(n_, A.objects_), Truthy(T1) ? T1 : NewObj())), A.filter_, {Fn(F_fn_2451, P0)})));
	return FVal();
}

/* reset, line 3924 */
static FVal F_reset_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	(Del(Get(Get(P->S_, A.ui_), A.st_), (Add(V(K[5189]), P0->V[0]))));
	Do(F_setWorld, {Fn(F_fn_2450, P0)});
	return FVal();
}

/* line 3925 */
static FVal F_fn_2452(const FCall& C)
{
	FVal T1;
	const FVal& l_ = C[0];
	return Do(F_html, {Tpl(1094), Get(l_, A.k_), Do(F_cx, {V(A.qh_), (T1 = Get(l_, A.bad_), Truthy(T1) ? V(A.bad_) : T1)}), P->Face_, Get(l_, A.who_), FVal(20.), Get(l_, A.t_)});
}

/* line 3925 */
static FVal F_fn_2453(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.object_), P0->V[0], Obj({{A.run_, FVal(!Truthy(Get(P0->V[2], A.run_)))}})});
}

/* line 3925 */
static FVal F_fn_2455(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.object_), P1->V[0], Obj({{A.clock_, (Add(Get(P1->V[2], A.clock_), P0->V[0]))}})});
}

/* line 3925 */
static FVal F_fn_2454(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4934 = NewEnv(P0, 1);
	E4934->V[0] = C[0];
	return Do(F_html, {Tpl(1097), E4934->V[0], Fn(F_fn_2455, E4934), E4934->V[0]});
}

/* line 3925 */
static FVal F_fn_2457(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), P0->V[0])));
}

/* line 3925 */
static FVal F_fn_2458(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.part_), P1->V[0])));
}

/* line 3925 */
static FVal F_fn_2459(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& m_ = C[0];
	return FVal((Same(Get(m_, A.part_), P1->V[0])));
}

/* line 3925 */
static FVal F_fn_2460(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1100), i_, Obj({{A.left_, Call(P0->V[0], {Get(m_, A.at_)})}, {K[237], (Truthy(Get(m_, A.win_)) ? V(K[2436]) : V(K[600]))}})});
}

/* items, line 3925 */
static FVal F_items_13(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	FEnvPtr E4938 = NewEnv(P0, 1);
	E4938->V[0] = C[0];
	const FVal& wide_ = C[1];
	FVal pr_ = Send(Get(P1->V[2], A.press_), A.find_, {Fn(F_fn_2458, E4938)});
	return Do(F_html, {Tpl(1098), (Truthy(pr_) ? Do(F_html, {Tpl(1099), Obj({{A.left_, Call(E4938->V[0], {Get(pr_, A.at_)})}, {A.width_, Call(wide_, {Get(pr_, A.at_), (Add(Get(pr_, A.at_), Get(P1->V[3], A.within_)))})}, {K[237], V(K[389])}})}) : pr_), Send(Send((T1 = Get(P1->V[2], A.marks_), Truthy(T1) ? T1 : NewArr()), A.filter_, {Fn(F_fn_2459, E4938)}), A.map_, {Fn(F_fn_2460, E4938)})});
}

/* line 3925 */
static FVal F_fn_2456(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4936 = NewEnv(P0, 1);
	E4936->V[0] = C[0];
	return Obj({{A.id_, E4936->V[0]}, {A.h_, FVal(28.)}, {A.label_, (T1 = Send(Get(P0->V[1], A.parts_), A.find_, {Fn(F_fn_2457, E4936)}), IsNil(T1) ? FVal() : Get(T1, A.title_))}, {A.items_, Fn(F_items_13, E4936)}});
}

/* line 3925 */
static FVal F_fn_2461(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_finishVerb, {P0->V[0], P0->V[1], Get(Get(P0->V[2], A.last_), A.v_), Get(Get(P0->V[2], A.last_), A.who_), FVal(true)});
}

/* UseTab, line 3923 */
FVal F_UseTab(const FCall& C)
{
	FVal T1;
	FEnvPtr E4928 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E4928->V[0] = Get(Q1, A.id_);
	E4928->V[1] = Get(Q1, A.r_);
	E4928->V[2] = Do(F_objUi, {E4928->V[0], E4928->V[1]});
	E4928->V[3] = Get(E4928->V[1], A.together_);
	FVal reset_ = Fn(F_reset_2, E4928);
	return Do(F_html, {Tpl(1093), (Truthy(E4928->V[3]) ? V(K[5196]) : V(K[5197])), (Truthy(LenN(Get(E4928->V[2], A.log_))) ? Send(Get(E4928->V[2], A.log_), A.map_, {Fn(F_fn_2452, E4928)}) : Do(F_html, {Tpl(1095)})), (Truthy(E4928->V[3]) ? Do(F_html, {Tpl(1096), Fn(F_fn_2453, E4928), Do(F_icon, {(Truthy(Get(E4928->V[2], A.run_)) ? V(A.pause_) : V(A.play_))}), (Truthy(Get(E4928->V[2], A.run_)) ? V(K[5202]) : V(K[5203])), Do(F_fmt, {Get(E4928->V[2], A.clock_), FVal(1.)}), Send(Arr({FVal(4.), FVal(10.)}), A.map_, {Fn(F_fn_2454, E4928)}), P->Timeline_, FVal(JsMax({16., FMath::CeilToDouble(Num((Add(Get(E4928->V[2], A.clock_), FVal(3.)))))})), FVal(86.), Get(E4928->V[2], A.clock_), Send(Get(E4928->V[3], A.parts_), A.map_, {Fn(F_fn_2456, E4928)})}) : Do(F_html, {Tpl(1101), (T1 = Get(E4928->V[1], A.slots_), Truthy(T1) ? T1 : FVal(1.)), (Truthy(Get(E4928->V[2], A.hold_)) ? Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(Get(E4928->V[2], A.hold_), A.who_)}) : V(A.nobody_)), Get(E4928->V[2], A.fence_)})), FVal(!Truthy(Get(E4928->V[2], A.last_))), Fn(F_fn_2461, E4928), Do(F_icon, {V(A.refresh_)}), reset_, Do(F_icon, {V(A.undo_)})});
}

/* line 3929 */
static FVal F_fn_2462(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return (!Is(Get(k_, A.at_), A.on_) ? k_ : (Is(P0->V[2], A.store_) ? FObjB().Spread(k_).Set(A.at_, (Truthy(Get(P0->V[1], A.room_)) ? V(A.stored_) : V(A.waiting_))).End() : (Is(P0->V[2], A.drop_) ? FObjB().Spread(k_).Set(A.at_, V(A.floor_)).End() : k_)));
}

/* line 3929 */
static FVal F_fn_2463(const FCall& C)
{
	const FVal& k_ = C[0];
	return FVal(Is(Get(k_, A.at_), A.on_));
}

/* gone, line 3929 */
static FVal F_gone_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal kids_ = Send(Get(P0->V[1], A.kids_), A.map_, {Fn(F_fn_2462, P0)});
	Do(F_setUi, {V(A.support_), P0->V[0], (Is(P0->V[2], A.refuse_) ? Obj({{A.log_, Cat({V(K[5209]), FVal(LenN(Send(Get(P0->V[1], A.kids_), A.filter_, {Fn(F_fn_2463, P0)}))), V(K[5210])})}}) : Obj({{A.shelf_, V(A.gone_)}, {A.kids_, kids_}, {A.log_, (Is(P0->V[2], A.store_) ? (Truthy(Get(P0->V[1], A.room_)) ? V(K[5211]) : V(K[5212])) : V(K[5213]))}}))});
	return FVal();
}

/* line 3930 */
static FVal F_fn_2464(const FCall& C)
{
	const FVal& k_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1103), Get(k_, A.id_), (Add(V(K[5220]), Get(k_, A.at_))), Cat({V(K[2952]), FVal((64. + (Num(i_) * 96.))), V(A.px_)}), P->Art_, Get(k_, A.art_), FVal(54.)});
}

/* line 3930 */
static FVal F_fn_2465(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {V(A.object_), P0->V[0], V(A.on_remove_), (Is(v_, A.store_) ? FVal() : v_), V(K[5221])});
}

/* line 3930 */
static FVal F_fn_2466(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.support_), P0->V[0], Obj({{A.shelf_, (Is(Get(P0->V[1], A.shelf_), A.far_) ? V(A.there_) : V(A.far_))}, {A.log_, (Is(Get(P0->V[1], A.shelf_), A.far_) ? V(K[5225]) : V(K[5226]))}})});
}

/* line 3930 */
static FVal F_fn_2467(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.support_), P0->V[0], Obj({{A.room_, FVal(!Truthy(Get(P0->V[1], A.room_)))}})});
}

/* line 3930 */
static FVal F_fn_2468(const FCall& C)
{
	FEnv* const P0 = C.Env;
	(Del(Get(Get(P->S_, A.ui_), A.st_), (Add(V(K[5229]), P0->V[0]))));
	Do(F_redrawAll, {});
	return FVal();
}

/* SupportTab, line 3928 */
FVal F_SupportTab(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E4943 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E4943->V[0] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	E4943->V[1] = Do(F_uiOf, {V(A.support_), E4943->V[0], Obj({{A.shelf_, V(A.there_)}, {A.kids_, Arr({Obj({{A.id_, V(A.lantern_)}, {A.art_, V(A.lantern_)}, {A.at_, V(A.on_)}}), Obj({{A.id_, V(A.crate_)}, {A.art_, V(A.crate_)}, {A.at_, V(A.on_)}})})}, {A.room_, FVal(true)}, {A.log_, Null}})});
	E4943->V[2] = (T1 = Get(r_, A.on_remove_), Truthy(T1) ? T1 : V(A.store_));
	FVal gone_ = Fn(F_gone_1, E4943);
	return Do(F_html, {Tpl(1102), Do(F_cx, {V(A.shelfscene_), Get(E4943->V[1], A.shelf_)}), Send(Get(E4943->V[1], A.kids_), A.map_, {Fn(F_fn_2464, E4943)}), P->Seg_, E4943->V[2], Fn(F_fn_2465, E4943), Arr({Arr({V(A.store_), V(K[5222])}), Arr({V(A.drop_), V(K[5223])}), Arr({V(A.refuse_), V(K[5224])})}), FVal(Is(Get(E4943->V[1], A.shelf_), A.gone_)), Fn(F_fn_2466, E4943), Do(F_icon, {(Is(Get(E4943->V[1], A.shelf_), A.far_) ? V(A.eye_) : V(A.eyeoff_))}), (Is(Get(E4943->V[1], A.shelf_), A.far_) ? V(K[5227]) : V(K[5228])), FVal(!Is(Get(E4943->V[1], A.shelf_), A.there_)), gone_, Do(F_icon, {V(A.trash_)}), Do(F_cx, {V(A.chip_), (!Truthy(Get(E4943->V[1], A.room_)) ? V(A.on_) : FVal(false))}), Fn(F_fn_2467, E4943), Fn(F_fn_2468, E4943), Do(F_icon, {V(A.refresh_)}), (T2 = Get(E4943->V[1], A.log_), Truthy(T2) ? Do(F_html, {Tpl(1104), Get(E4943->V[1], A.log_)}) : T2)});
}

/* up, line 3933 */
static FVal F_up_20(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {P0->V[0], P0->V[1], l_, f_, (Truthy(m_) ? (Add(P0->V[1], m_)) : m_)});
}

/* act, line 3933 */
static FVal F_act_169(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.object_), P0->V[1], Obj({{A.pick_, Null}})});
}

/* line 3934 */
static FVal F_fn_2469(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return FVal((Same(Get(v_, A.id_), P1->V[4])));
}

/* line 3934 */
static FVal F_fn_2470(const FCall& C)
{
	const FVal& q_ = C[0];
	return Arr({Get(q_, A.id_), Get(q_, A.title_)});
}

/* line 3934 */
static FVal F_fn_2471(const FCall& C)
{
	const FVal& q_ = C[0];
	return Arr({q_, q_});
}

/* line 3934 */
static FVal F_fn_2473(const FCall& C)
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

/* line 3934 */
static FVal F_fn_2472(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4959 = NewEnv(P0, 1);
	E4959->V[0] = C[0];
	return Call(P1->V[5], {V(K[5246]), Fn(F_fn_2473, E4959)});
}

/* line 3935 */
static FVal F_fn_2477(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((!Same(q_, Get(P0->V[0], A.id_))));
}

/* line 3935 */
static FVal F_fn_2476(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& d_ = C[0];
	FVal f_ = Get(GetAt(Get(d_, A.verbs_), P1->V[0]), A.from_);
	(T1 = GetAt(Get(d_, A.verbs_), P1->V[0]), Put(T1, A.from_, (Truthy(Send(f_, A.includes_, {Get(P0->V[0], A.id_)})) ? ((LenN(f_) > 1.) ? Send(f_, A.filter_, {Fn(F_fn_2477, P0)}) : f_) : FArrB().Spread(f_).Add(Get(P0->V[0], A.id_)).End())));
	return FVal();
}

/* line 3935 */
static FVal F_fn_2475(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[5], {V(K[5250]), Fn(F_fn_2476, P0)});
}

/* line 3935 */
static FVal F_fn_2474(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4962 = NewEnv(P0, 1);
	E4962->V[0] = C[0];
	return Do(F_html, {Tpl(1108), Get(E4962->V[0], A.id_), Do(F_cx, {V(A.chip_), (T1 = Send(Get(P0->V[1], A.from_), A.includes_, {Get(E4962->V[0], A.id_)}), Truthy(T1) ? V(A.on_) : T1)}), Fn(F_fn_2475, E4962), Get(E4962->V[0], A.title_)});
}

/* line 3935 */
static FVal F_fn_2479(const FCall& C)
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

/* line 3935 */
static FVal F_fn_2478(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4966 = NewEnv(P0, 1);
	E4966->V[0] = C[0];
	return Call(P1->V[5], {V(K[5251]), Fn(F_fn_2479, E4966), (Add(V(A.vw_), P0->V[0]))});
}

/* line 3936 */
static FVal F_fn_2480(const FCall& C)
{
	const FVal& s_ = C[0];
	return Arr({Get(s_, A.id_), Get(s_, A.title_)});
}

/* line 3936 */
static FVal F_fn_2482(const FCall& C)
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

/* line 3936 */
static FVal F_fn_2481(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4969 = NewEnv(P0, 1);
	E4969->V[0] = C[0];
	return Call(P1->V[5], {V(K[5253]), Fn(F_fn_2482, E4969)});
}

/* line 3936 */
static FVal F_fn_2484(const FCall& C)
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

/* line 3936 */
static FVal F_fn_2483(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4971 = NewEnv(P0, 1);
	E4971->V[0] = C[0];
	return Call(P1->V[5], {V(K[5262]), Fn(F_fn_2484, E4971)});
}

/* line 3936 */
static FVal F_fn_2485(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& l_ = C[0];
	return Do(F_setField, {P1->V[0], P1->V[1], (Add(P0->V[2], V(K[1673]))), l_, V(K[5263])});
}

/* line 3936 */
static FVal F_fn_2487(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.verbs_), A.splice_, {P0->V[0], FVal(1.)});
	return FVal();
}

/* line 3936 */
static FVal F_fn_2486(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	Call(P1->V[5], {V(K[5187]), Fn(F_fn_2487, P0)});
	Do(F_setUi, {V(A.object_), P1->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 3937 */
static FVal F_fn_2488(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), P1->V[4])));
}

/* line 3937 */
static FVal F_fn_2489(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setField, {P1->V[0], P1->V[1], V(A.starts_), Get(P0->V[0], A.id_), V(K[5272])});
}

/* line 3937 */
static FVal F_fn_2490(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Send(Get(v_, A.from_), A.includes_, {Get(P0->V[0], A.id_)});
}

/* line 3937 */
static FVal F_fn_2492(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Do(F_setUi, {V(A.object_), P2->V[1], Obj({{A.pick_, (Add(V(K[5165]), Get(P0->V[0], A.id_)))}})});
}

/* line 3937 */
static FVal F_fn_2491(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4981 = NewEnv(P0, 1);
	E4981->V[0] = C[0];
	return Do(F_html, {Tpl(1111), Get(E4981->V[0], A.id_), Fn(F_fn_2492, E4981), Get(E4981->V[0], A.key_), Get(E4981->V[0], A.title_)});
}

/* line 3937 */
static FVal F_fn_2494(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	Put(n_, A.objects_, FObjB().Spread(Get(n_, A.objects_)).SetAt(P1->V[1], Obj({{A.state_, Get(P0->V[0], A.id_)}, {A.stock_, Get(P1->V[3], A.stock_)}})).End());
	return FVal();
}

/* line 3937 */
static FVal F_fn_2493(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setWorld, {Fn(F_fn_2494, P0)});
}

/* line 3938 */
static FVal F_fn_2495(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), P0->V[4])));
}

/* line 3938 */
static FVal F_fn_2496(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return FVal((Same(Get(v_, A.part_), Get(P0->V[6], A.id_))));
}

/* line 3938 */
static FVal F_fn_2498(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.object_), P1->V[1], Obj({{A.pick_, (Add(V(K[5165]), Get(P0->V[0], A.id_)))}})});
}

/* line 3938 */
static FVal F_fn_2497(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4987 = NewEnv(P0, 1);
	E4987->V[0] = C[0];
	return Do(F_html, {Tpl(1113), Get(E4987->V[0], A.id_), Fn(F_fn_2498, E4987), Get(E4987->V[0], A.key_), Get(E4987->V[0], A.title_)});
}

/* line 3939 */
static FVal F_fn_2499(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setArt, {P0->V[0], P0->V[1], v_});
}

/* line 3939 */
static FVal F_fn_2501(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.desk_), A.shelf_, P0->V[0]);
	return FVal();
}

/* line 3939 */
static FVal F_fn_2500(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4990 = NewEnv(P0, 1);
	E4990->V[0] = C[0];
	return Call(P0->V[5], {V(K[3140]), Fn(F_fn_2501, E4990), V(A.shelf_)});
}

/* line 3939 */
static FVal F_fn_2502(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.stock_), FVal(), V(K[5292])});
}

/* line 3939 */
static FVal F_fn_2503(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.stock_), Obj({{A.item_, Do(F_money, {})}, {A.count_, FVal(2.)}}), V(K[5294])});
}

/* line 3939 */
static FVal F_fn_2505(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), P0->V[0])));
}

/* line 3939 */
static FVal F_fn_2504(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4994 = NewEnv(P0, 1);
	E4994->V[0] = C[0];
	return (T1 = Send(Get(P0->V[2], A.parts_), A.find_, {Fn(F_fn_2505, E4994)}), IsNil(T1) ? FVal() : Get(T1, A.title_));
}

/* line 3939 */
static FVal F_fn_2507(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), (Add(V(A.part__), P0->V[0])))));
}

/* line 3939 */
static FVal F_fn_2508(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.parts_), A.push_, {Obj({{A.id_, (Add(V(A.part__), P0->V[0]))}, {A.title_, V(K[5300])}, {A.x_, FVal(50.)}, {A.y_, FVal(50.)}})});
	return FVal();
}

/* line 3939 */
static FVal F_fn_2506(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4996 = NewEnv(P0, 1);
	E4996->V[0] = FVal(1.);
	while (Truthy(Send(Get(P0->V[2], A.parts_), A.some_, {Fn(F_fn_2507, E4996)})))
	{
		Step(E4996->V[0], 1, false);
	}
	Call(P0->V[5], {V(K[5299]), Fn(F_fn_2508, E4996)});
	Do(F_setUi, {V(A.object_), P0->V[1], Obj({{A.pick_, (Add(V(K[5301]), E4996->V[0]))}})});
	return FVal();
}

/* line 3939 */
static FVal F_fn_2510(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), (Add(V(A.state__), P0->V[0])))));
}

/* line 3939 */
static FVal F_fn_2512(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.x_);
}

/* line 3939 */
static FVal F_fn_2511(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.states_), Send(T1, A.push_, {Obj({{A.id_, (Add(V(A.state__), P0->V[0]))}, {A.title_, V(K[5186])}, {A.x_, FVal((JsMaxOf(FArrB().Spread(Send(Get(d_, A.states_), A.map_, {Fn(F_fn_2512, P0)})).List()) + 240.))}, {A.y_, FVal(100.)}})}));
	return FVal();
}

/* line 3939 */
static FVal F_fn_2509(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4999 = NewEnv(P0, 1);
	E4999->V[0] = FVal(1.);
	while (Truthy(Send(Get(P0->V[2], A.states_), A.some_, {Fn(F_fn_2510, E4999)})))
	{
		Step(E4999->V[0], 1, false);
	}
	Call(P0->V[5], {V(K[5302]), Fn(F_fn_2511, E4999)});
	Do(F_setUi, {V(A.object_), P0->V[1], Obj({{A.pick_, (Add(V(K[5303]), E4999->V[0]))}})});
	return FVal();
}

/* ObjInspect, line 3932 */
FVal F_ObjInspect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	FEnvPtr E4952 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E4952->V[0] = Get(Q1, A.kind_);
	E4952->V[1] = Get(Q1, A.id_);
	E4952->V[2] = Get(Q1, A.r_);
	E4952->V[3] = Do(F_objUi, {E4952->V[1], E4952->V[2]});
	const FVal Q2 = Send((T1 = Get(E4952->V[3], A.pick_), Truthy(T1) ? T1 : V(K[5])), A.split_, {V(K[31])});
	const FVal Q3 = AsList(Q2);
	FVal k_ = ItemAt(Q3, 0);
	E4952->V[4] = ItemAt(Q3, 1);
	E4952->V[5] = Fn(F_up_20, E4952);
	FVal ctx_ = Obj({{A.w_, Get(P->S_, A.world_)}, {A.who_, Get(E4952->V[3], A.who_)}});
	FVal back_ = Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[5231])}, {A.act_, Fn(F_act_169, E4952)}})});
	if (Is(k_, A.v_))
	{
		FEnvPtr E4955 = NewEnv(E4952, 3);
		E4955->V[0] = Send(Get(E4952->V[2], A.verbs_), A.findIndex_, {Fn(F_fn_2469, E4955)});
		E4955->V[1] = GetAt(Get(E4952->V[2], A.verbs_), E4955->V[0]);
		E4955->V[2] = (Add(V(K[1769]), E4955->V[0]));
		if (Truthy(E4955->V[1]))
		{
			return Do(F_html, {Tpl(1105), P->InspHead_, Do(F_html, {Tpl(1106), Get(E4955->V[1], A.key_)}), Get(E4955->V[1], A.title_), back_, P->Section_, P->TextF_, E4952->V[0], E4952->V[1], (Add(E4955->V[2], V(K[2623]))), P->PickF_, E4952->V[0], E4952->V[1], (Add(E4955->V[2], V(K[5245]))), Send(Get(E4952->V[2], A.parts_), A.map_, {Fn(F_fn_2470, E4955)}), P->PickF_, E4952->V[0], E4952->V[1], (Add(E4955->V[2], V(K[1776]))), Send(Arr({V(A.E_), V(A.F_), V(A.G_), V(A.R_), V(A.Q_)}), A.map_, {Fn(F_fn_2471, E4955)}), P->Field_, P->Seg_, Get(E4955->V[1], A.gesture_), Fn(F_fn_2472, E4955), Arr({Arr({V(A.tap_), V(A.Press_)}), Arr({V(A.hold_), V(A.Hold_)})}), P->Field_, (Is(Get(E4955->V[1], A.gesture_), A.hold_) ? Do(F_html, {Tpl(1107), P->NumF_, E4952->V[0], E4952->V[1], (Add(E4955->V[2], V(K[1648]))), FVal(0.1), FVal(0.1), P->NumF_, E4952->V[0], E4952->V[1], (Add(E4955->V[2], V(K[5249]))), FVal(100.), FVal(0.), FVal(1.), FVal(0.05)}) : FVal(false)), P->Section_, P->Section_, P->Field_, Send(Get(E4952->V[2], A.states_), A.map_, {Fn(F_fn_2474, E4955)}), P->Field_, P->CondEdit_, Get(E4955->V[1], A.when_), ctx_, Fn(F_fn_2478, E4955), P->Section_, P->Section_, P->Field_, P->Pick_, (T2 = Get(E4955->V[1], A.to_), Truthy(T2) ? T2 : V(K[5])), FArrB().Add(Arr({V(K[5]), V(K[5252])})).Spread(Send(Get(E4952->V[2], A.states_), A.map_, {Fn(F_fn_2480, E4955)})).End(), Fn(F_fn_2481, E4955), P->Field_, (T3 = Get(E4952->V[2], A.stock_), Truthy(T3) ? Do(F_html, {Tpl(1109), P->Field_, P->Pick_, ToText((T6 = Get(E4955->V[1], A.stock_), IsNil(T6) ? FVal(0.) : T6)), Arr({Arr({V(K[30]), V(K[5255])}), Arr({V(K[5256]), V(K[5257])}), Arr({V(K[5258]), V(K[5259])}), Arr({V(K[5260]), V(K[5261])})}), Fn(F_fn_2483, E4955), P->Field_}) : T3), P->PlanEdit_, (T7 = Get(E4955->V[1], A.do_), Truthy(T7) ? T7 : NewArr()), ctx_, Fn(F_fn_2485, E4955), P->Section_, Fn(F_fn_2486, E4955), Do(F_icon, {V(A.trash_)})});
		}
	}
	if (Is(k_, A.s_))
	{
		FEnvPtr E4977 = NewEnv(E4952, 1);
		FVal i_ = Send(Get(E4952->V[2], A.states_), A.findIndex_, {Fn(F_fn_2488, E4977)});
		E4977->V[0] = GetAt(Get(E4952->V[2], A.states_), i_);
		if (Truthy(E4977->V[0]))
		{
			return Do(F_html, {Tpl(1110), P->InspHead_, Do(F_icon, {V(A.stop_)}), Get(E4977->V[0], A.title_), back_, P->Section_, P->TextF_, E4952->V[0], E4952->V[1], Cat({V(K[5271]), i_, V(K[2623])}), P->Switch_, FVal((Same(Get(E4952->V[2], A.starts_), Get(E4977->V[0], A.id_)))), Fn(F_fn_2489, E4977), P->Section_, P->Section_, Send(Send(Get(E4952->V[2], A.verbs_), A.filter_, {Fn(F_fn_2490, E4977)}), A.map_, {Fn(F_fn_2491, E4977)}), P->Section_, Fn(F_fn_2493, E4977), Do(F_icon, {V(A.play_)})});
		}
	}
	FVal pi_ = Send(Get(E4952->V[2], A.parts_), A.findIndex_, {Fn(F_fn_2495, E4952)});
	E4952->V[6] = (Is(k_, A.p_) ? GetAt(Get(E4952->V[2], A.parts_), pi_) : FVal(false));
	if (Truthy(E4952->V[6]))
	{
		return Do(F_html, {Tpl(1112), P->InspHead_, Do(F_icon, {V(A.target_)}), Get(E4952->V[6], A.title_), back_, P->Section_, P->TextF_, E4952->V[0], E4952->V[1], Cat({V(K[5278]), pi_, V(K[2623])}), P->Section_, P->Section_, Send(Send(Get(E4952->V[2], A.verbs_), A.filter_, {Fn(F_fn_2496, E4952)}), A.map_, {Fn(F_fn_2497, E4952)}), P->Section_});
	}
	return Do(F_html, {Tpl(1114), P->InspHead_, Do(F_html, {Tpl(1115), P->RecArt_, E4952->V[0], E4952->V[2], FVal(26.)}), Get(E4952->V[2], A.title_), Send(Get(P->KINDS_, A.object_), A.line_, {E4952->V[2]}), P->Section_, P->TextF_, E4952->V[0], E4952->V[1], FVal(2.), P->Field_, P->ArtPick_, E4952->V[0], E4952->V[2], Fn(F_fn_2499, E4952), P->Field_, P->Field_, P->Text_, (T9 = (T8 = Get(E4952->V[2], A.desk_), IsNil(T8) ? FVal() : Get(T8, A.shelf_)), Truthy(T9) ? T9 : V(K[5])), Fn(F_fn_2500, E4952), P->Field_, P->Section_, P->Section_, P->NumF_, E4952->V[0], E4952->V[1], FVal(1.), FVal(1.), P->NumF_, E4952->V[0], E4952->V[1], FVal(0.5), FVal(0.1), FVal(2.), P->Section_, P->Section_, (Truthy(Get(E4952->V[2], A.stock_)) ? Do(F_html, {Tpl(1116), P->RefF_, E4952->V[0], E4952->V[1], P->NumF_, E4952->V[0], E4952->V[1], FVal(0.), Fn(F_fn_2502, E4952), Do(F_icon, {V(A.x_), V(A.s_)})}) : Do(F_html, {Tpl(1117), Fn(F_fn_2503, E4952), Do(F_icon, {V(A.plus_), V(A.s_)})})), P->Section_, P->Section_, FVal(!Truthy(Get(E4952->V[2], A.together_))), (Truthy(Get(E4952->V[2], A.together_)) ? Do(F_html, {Tpl(1118), P->NumF_, E4952->V[0], E4952->V[1], FVal(1.), Send(Send(Get(Get(E4952->V[2], A.together_), A.parts_), A.map_, {Fn(F_fn_2504, E4952)}), A.join_, {V(K[215])})}) : Do(F_html, {Tpl(1119)})), P->Section_, P->Section_, Fn(F_fn_2506, E4952), Do(F_icon, {V(A.plus_), V(A.s_)}), Fn(F_fn_2509, E4952), Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, P->UsesSect_, E4952->V[0], E4952->V[1]});
}

/* objUi, line 3895 */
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

/* dock, line 3941 */
static FVal F_dock_9(const FCall& C)
{
	return Arr({Arr({V(A.use_), V(K[5304]), V(A.history_), P->UseTab_}), Arr({V(A.support_), V(K[5305]), V(A.layers_), P->SupportTab_})});
}

/* reveal, line 3941 */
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
			Do(F_setUi, {V(A.object_), Get(p_, A.id_), Obj({{A.pick_, (Add(V(K[5165]), Get(v_, A.id_)))}})});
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
		P->HARBOUR_ = Cat({V(K[5137])});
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
