// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 4879 */
static FVal F_fn_1853(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& x_ = C[0];
	return (T1 = Get(x_, A.path_), Send(T1, A.startsWith_, {(Add(V(K[1800]), Send(Get(P0->V[0], A.steps_), A.indexOf_, {P0->V[1]})))}));
}

/* line 4880 */
static FVal F_fn_1856(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(P1->V[1], A.id_))));
}

/* line 4880 */
static FVal F_fn_1855(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Send(Get(d_, A.steps_), A.find_, {Fn(F_fn_1856, P0)}), A.title_, Get(Get(P0->V[0], A.target_), A.value_));
	return FVal();
}

/* line 4880 */
static FVal F_fn_1854(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4073 = NewEnv(P0, 1);
	E4073->V[0] = C[0];
	return Do(F_change, {V(A.quest_), Get(P0->V[0], A.id_), V(K[4392]), Fn(F_fn_1855, E4073), (Add((Add(Get(P0->V[0], A.id_), Get(P0->V[1], A.id_))), V(A.t_)))});
}

/* line 4880 */
static FVal F_fn_1857(const FCall& C)
{
	const FVal& ev_ = C[0];
	Send(ev_, A.stopPropagation_, {});
	if ((Is(Get(ev_, A.key_), A.Enter_) || Is(Get(ev_, A.key_), A.Escape_)))
	{
		Send(Send(Get(ev_, A.target_), A.closest_, {V(K[4108])}), A.focus_, {});
	}
	return FVal();
}

/* line 4880 */
static FVal F_fn_1858(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& k_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(806), i_, Do(F_cx, {V(A.tag_), ((Lt(i_, (T3 = (T1 = P0->V[2], IsNil(T1) ? FVal() : (T2 = Get(T1, A.got_), IsNil(T2) ? FVal() : FVal(LenN(T2)))), Truthy(T3) ? T3 : FVal(0.)))) ? V(A.hue_) : FVal(false))}), Do(F_words, {k_})});
}

/* line 4881 */
static FVal F_fn_1859(const FCall& C)
{
	const FVal& r_ = C[0];
	return Do(F_html, {Tpl(812), P->RewardChips_, Get(r_, A.id_), Get(r_, A.actions_), FVal(19.)});
}

/* StepNode, line 4878 */
FVal F_StepNode(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10;
	FEnvPtr E4071 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E4071->V[0] = Get(Q1, A.q_);
	E4071->V[1] = Get(Q1, A.s_);
	E4071->V[2] = Get(Q1, A.st_);
	FVal sel_ = Get(Q1, A.sel_);
	FVal w_ = Do(F_stepWay, {E4071->V[1]});
	FVal e_ = Do(F_rec, {V(A.event_), Get(E4071->V[1], A.event_)});
	FVal t_ = Do(F_stepTarget, {E4071->V[1]});
	double n_ = JsMin({Num((T2 = (T1 = E4071->V[2], IsNil(T1) ? FVal() : Get(T1, A.count_)), Truthy(T2) ? T2 : FVal(0.))), Num(t_)});
	FVal ic_ = (Is(w_, A.hold_) ? V(A.clock_) : (Is(w_, A.when_) ? V(A.scale_) : (T4 = GetAt(Obj({{A.items_, V(A.box_)}, {A.dialogue_, V(A.speech_)}, {A.interactions_, V(A.hand_)}, {A.rules_, V(A.scale_)}, {A.dynamic_, V(A.graph_)}}), (T3 = e_, IsNil(T3) ? FVal() : Get(T3, A.from_))), Truthy(T4) ? T4 : V(A.flag_))));
	FVal p_ = Send(Do(F_problemsOf, {V(A.quest_), Get(E4071->V[0], A.id_)}), A.find_, {Fn(F_fn_1853, E4071)});
	return Do(F_html, {Tpl(802), Do(F_cx, {V(A.qnode_), (Truthy(E4071->V[2]) ? (Add(V(K[4390]), Get(E4071->V[2], A.status_))) : E4071->V[2]), (T5 = Get(E4071->V[1], A.optional_), Truthy(T5) ? V(A.opt_) : T5)}), (Is((T6 = E4071->V[2], IsNil(T6) ? FVal() : Get(T6, A.status_)), A.done_) ? Do(F_icon, {V(A.check_)}) : Do(F_icon, {ic_})), (Truthy(sel_) ? Do(F_html, {Tpl(803), Get(E4071->V[1], A.title_), Fn(F_fn_1854, E4071), Fn(F_fn_1857, E4071)}) : Do(F_html, {Tpl(804), Get(E4071->V[1], A.title_)})), Do(F_stepLine, {E4071->V[1]}), (Is(Get(E4071->V[1], A.counts_), A.in_order_) ? Do(F_html, {Tpl(805), Send(Get(E4071->V[1], A.in_order_), A.map_, {Fn(F_fn_1858, E4071)})}) : ((((Gt(t_, 1.)) || Truthy(E4071->V[2])) && Is(w_, A.event_)) ? Do(F_html, {Tpl(807), P->Meter_, FVal(n_), t_, Do(F_fmt, {FVal(n_)}), Do(F_fmt, {t_})}) : Null)), ((((Truthy(Get(E4071->V[1], A.optional_)) || Truthy(Get(E4071->V[1], A.hidden_))) || (Truthy(Get(E4071->V[1], A.seconds_)) && !Is(w_, A.hold_))) || Truthy(LenN((T7 = Get(E4071->V[1], A.rewards_), Truthy(T7) ? T7 : NewArr())))) ? Do(F_html, {Tpl(808), (T8 = Get(E4071->V[1], A.optional_), Truthy(T8) ? Do(F_html, {Tpl(809)}) : T8), (T9 = Get(E4071->V[1], A.hidden_), Truthy(T9) ? Do(F_html, {Tpl(810), Do(F_icon, {V(A.eyeoff_), V(A.s_)})}) : T9), ((Truthy(Get(E4071->V[1], A.seconds_)) && !Is(w_, A.hold_)) ? Do(F_html, {Tpl(811), Do(F_timeText, {Get(E4071->V[1], A.seconds_)})}) : Null), Send((T10 = Get(E4071->V[1], A.rewards_), Truthy(T10) ? T10 : NewArr()), A.map_, {Fn(F_fn_1859, E4071)})}) : Null), (Truthy(p_) ? Do(F_html, {Tpl(813), Do(F_cx, {V(A.nwarn_), Get(p_, A.level_)}), Get(p_, A.msg_)}) : p_)});
}

/* line 4885 */
static FVal F_fn_1861(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3, T4;
	const FVal& k_ = C[0];
	return (T2 = Send((T1 = Get(k_, A.needs_), Truthy(T1) ? T1 : NewArr()), A.includes_, {Get(P0->V[0], A.id_)}), Truthy(T2) ? FVal(Is((T3 = P1->V[1], IsNil(T3) ? FVal() : (T4 = GetAt(Get(T3, A.steps_), Get(k_, A.id_)), IsNil(T4) ? FVal() : Get(T4, A.status_))), A.open_)) : T2);
}

/* line 4885 */
static FVal F_fn_1860(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	FEnvPtr E4080 = NewEnv(P0, 1);
	E4080->V[0] = C[0];
	FVal st_ = (T3 = (T1 = P0->V[1], IsNil(T1) ? FVal() : (T2 = GetAt(Get(T1, A.steps_), Get(E4080->V[0], A.id_)), IsNil(T2) ? FVal() : Get(T2, A.status_))), IsNil(T3) ? (Truthy(LenN((T4 = Get(E4080->V[0], A.needs_), Truthy(T4) ? T4 : NewArr()))) ? V(A.locked_) : V(A.open_)) : T3);
	return FVal((!Truthy(Get(E4080->V[0], A.hidden_)) && (Is(st_, A.open_) || (Is(st_, A.done_) && !Truthy(Send(Get(P0->V[0], A.steps_), A.some_, {Fn(F_fn_1861, E4080)}))))));
}

/* line 4886 */
static FVal F_fn_1862(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	const FVal& s_ = C[0];
	FVal st_ = (T1 = P0->V[1], IsNil(T1) ? FVal() : GetAt(Get(T1, A.steps_), Get(s_, A.id_)));
	FVal t_ = Do(F_stepTarget, {s_});
	FVal done_ = FVal(Is((T2 = st_, IsNil(T2) ? FVal() : Get(T2, A.status_)), A.done_));
	return Do(F_html, {Tpl(816), Get(s_, A.id_), Do(F_cx, {V(A.trow_), (Truthy(done_) ? V(A.did_) : done_)}), Get(s_, A.title_), (Truthy(Get(s_, A.optional_)) ? Do(F_html, {Tpl(817)}) : V(K[5])), ((Gt(t_, 1.)) ? Do(F_html, {Tpl(818), Do(F_fmt, {FVal(JsMin({Num((T4 = (T3 = st_, IsNil(T3) ? FVal() : Get(T3, A.count_)), Truthy(T4) ? T4 : FVal(0.))), Num(t_)}))}), Do(F_fmt, {t_})}) : FVal(false))});
}

/* Tracker, line 4884 */
FVal F_Tracker(const FCall& C)
{
	FEnvPtr E4079 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	E4079->V[0] = Get(Q1, A.r_);
	E4079->V[1] = Get(Q1, A.run_);
	FVal open_ = Send(Get(E4079->V[0], A.steps_), A.filter_, {Fn(F_fn_1860, E4079)});
	return Do(F_html, {Tpl(814), P->RecArt_, E4079->V[0], FVal(22.), Get(E4079->V[0], A.title_), ((Truthy(E4079->V[1]) && Truthy(Send(Arr({V(A.done_), V(A.ready_), V(A.failed_)}), A.includes_, {Get(E4079->V[1], A.status_)}))) ? Do(F_html, {Tpl(815), Do(F_cx, {V(A.trow_), (Is(Get(E4079->V[1], A.status_), A.failed_) ? V(A.bad_) : V(A.ok_))}), Do(F_icon, {(Is(Get(E4079->V[1], A.status_), A.failed_) ? V(A.x_) : V(A.check_)), V(A.s_)}), GetAt(Obj({{A.done_, V(A.Done_)}, {A.ready_, V(K[4405])}, {A.failed_, V(A.Failed_)}}), Get(E4079->V[1], A.status_))}) : Send(open_, A.map_, {Fn(F_fn_1862, E4079)})), (Truthy(Get(E4079->V[0], A.seconds_)) ? Do(F_html, {Tpl(819), Do(F_icon, {V(A.clock_), V(A.s_)}), Do(F_timeText, {Get(E4079->V[0], A.seconds_)})}) : Null)});
}

/* up, line 4889 */
static FVal F_up_8(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.quest_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* line 4889 */
static FVal F_fn_1863(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.x_);
}

/* line 4889 */
static FVal F_fn_1864(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.x_);
}

/* line 4889 */
static FVal F_fn_1865(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.y_);
}

/* line 4889 */
static FVal F_fn_1867(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& k_ = C[0];
	return Send((T1 = Get(k_, A.needs_), Truthy(T1) ? T1 : NewArr()), A.includes_, {Get(P0->V[0], A.id_)});
}

/* line 4889 */
static FVal F_fn_1866(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4088 = NewEnv(P0, 1);
	E4088->V[0] = C[0];
	return FVal((!Truthy(Send(Get(P0->V[1], A.steps_), A.some_, {Fn(F_fn_1867, E4088)})) && !Truthy(Get(E4088->V[0], A.optional_))));
}

/* line 4890 */
static FVal F_fn_1868(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	const FVal& s_ = C[0];
	return Obj({{A.id_, Get(s_, A.id_)}, {A.x_, Get(s_, A.x_)}, {A.y_, Get(s_, A.y_)}, {A.w_, FVal(226.)}, {A.sel_, FVal((Same(Get(P0->V[2], A.pick_), Get(s_, A.id_))))}, {A.tone_, (T3 = GetAt(Obj({{A.done_, V(K[4417])}, {A.open_, V(K[4418])}}), (T1 = P0->V[3], IsNil(T1) ? FVal() : (T2 = GetAt(Get(T1, A.steps_), Get(s_, A.id_)), IsNil(T2) ? FVal() : Get(T2, A.status_)))), Truthy(T3) ? T3 : V(K[388]))}, {A.el_, Do(F_html, {Tpl(821), P->StepNode_, P0->V[1], s_, (T4 = P0->V[3], IsNil(T4) ? FVal() : GetAt(Get(T4, A.steps_), Get(s_, A.id_))), FVal((Same(Get(P0->V[2], A.pick_), Get(s_, A.id_))))})}});
}

/* line 4890 */
static FVal F_fn_1869(const FCall& C)
{
	FVal T1;
	const FVal& x_ = C[0];
	return Do(F_html, {Tpl(823), Get(x_, A.id_), P->RewardChips_, Get(x_, A.actions_), (T1 = GetAt(Obj({{A.credited_, V(K[4427])}, {A.holder_, V(K[4428])}, {A.each_, V(K[4429])}}), Get(x_, A.allocation_)), Truthy(T1) ? T1 : V(K[5]))});
}

/* line 4891 */
static FVal F_fn_1870(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal((Same(Get(k_, A.id_), P0->V[0])));
}

/* d, line 4891 */
static FVal F_d_1(const FCall& C)
{
	const FVal& p_ = C[0];
	const FVal& q_ = C[1];
	double x_ = (Num(Get(p_, A.x_)) - 113.);
	return Cat({V(A.M_), FVal(x_), V(K[6]), (Add(Get(p_, A.y_), FVal(((Gt(Get(q_, A.y_), Get(p_, A.y_))) ? 34. : (-34.))))), V(A.L_), FVal(x_), V(K[6]), (Add(Get(q_, A.y_), FVal(((Gt(Get(q_, A.y_), Get(p_, A.y_))) ? (-34.) : 34.))))});
}

/* line 4892 */
static FVal F_fn_1871(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.steps_), Send(T1, A.push_, {FObjB().Set(A.id_, P0->V[2]).Set(A.title_, V(K[4438])).Spread(Do(F_firstGoal, {V(A.place_entered_)})).Set(A.target_, FVal(1.)).Set(A.x_, FVal((JsRound((Num(Get(P0->V[0], A.x_)) / 8.)) * 8.))).Set(A.y_, FVal((JsRound((Num(Get(P0->V[0], A.y_)) / 8.)) * 8.))).Spread((Truthy(P0->V[1]) ? Obj({{A.needs_, Arr({P0->V[1]})}}) : NewObj())).End()}));
	return FVal();
}

/* add, line 4892 */
static FVal F_add_24(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4099 = NewEnv(P0, 3);
	E4099->V[0] = C[0];
	E4099->V[1] = C[1];
	E4099->V[2] = Do(F_freePart, {V(A.step_), (Add((Add(P0->V[0], V(A._step__))), FVal((LenN(Get(P0->V[1], A.steps_)) + 1.)))), P0->V[1]});
	Call(P0->V[4], {V(K[4437]), Fn(F_fn_1871, E4099)});
	Do(F_setUi, {V(A.quest_), P0->V[0], Obj({{A.pick_, E4099->V[2]}})});
	return FVal();
}

/* line 4892 */
static FVal F_fn_1873(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((!Same(Get(s_, A.id_), P0->V[0])));
}

/* line 4892 */
static FVal F_fn_1874(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return FVal((!Same(n_, P0->V[0])));
}

/* line 4892 */
static FVal F_fn_1875(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return FVal((!Same(n_, P0->V[0])));
}

/* line 4892 */
static FVal F_fn_1872(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	Put(d_, A.steps_, Send(Get(d_, A.steps_), A.filter_, {Fn(F_fn_1873, P0)}));
	for (FIter Q1(Get(d_, A.steps_)); Q1.Next();)
	{
		FVal s_ = Q1.Value;
		if (Truthy(Get(s_, A.needs_)))
		{
			Put(s_, A.needs_, Send(Get(s_, A.needs_), A.filter_, {Fn(F_fn_1874, P0)}));
		}
		if (Truthy(Get(s_, A.closes_)))
		{
			Put(s_, A.closes_, Send(Get(s_, A.closes_), A.filter_, {Fn(F_fn_1875, P0)}));
		}
		if ((Gt(Get(s_, A.needs_count_), LenN((T1 = Get(s_, A.needs_), Truthy(T1) ? T1 : NewArr())))))
		{
			(Del(s_, A.needs_count_));
		}
	}
	return FVal();
}

/* drop, line 4892 */
static FVal F_drop_21(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4101 = NewEnv(P0, 1);
	E4101->V[0] = C[0];
	Call(P0->V[4], {V(K[4439]), Fn(F_fn_1872, E4101)});
	Do(F_setUi, {V(A.quest_), P0->V[0], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 4894 */
static FVal F_fn_1876(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& l_ = C[0];
	return Do(F_setUi, {V(A.quest_), P0->V[0], Obj({{A.pick_, (Truthy((T1 = GetAt(l_, FVal(0.)), IsNil(T1) ? FVal() : Send(T1, A.startsWith_, {V(K[4444])}))) ? Null : (T2 = GetAt(l_, (LenN(l_) - 1.)), Truthy(T2) ? T2 : Null))}, {A.wire_, Null}})});
}

/* line 4894 */
static FVal F_fn_1879(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(P0->V[0], A.id_))));
}

/* line 4894 */
static FVal F_fn_1878(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	for (FIter Q1(P0->V[0]); Q1.Next();)
	{
		FEnvPtr E4111 = NewEnv(P0, 1);
		E4111->V[0] = Q1.Value;
		FVal s_ = Send(Get(d_, A.steps_), A.find_, {Fn(F_fn_1879, E4111)});
		Put(s_, A.x_, Get(E4111->V[0], A.x_));
		Put(s_, A.y_, Get(E4111->V[0], A.y_));
	}
	return FVal();
}

/* line 4894 */
static FVal F_fn_1877(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4109 = NewEnv(P0, 1);
	E4109->V[0] = C[0];
	return Call(P0->V[4], {V(K[4445]), Fn(F_fn_1878, E4109), V(A.mv_)});
}

/* line 4894 */
static FVal F_fn_1881(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), P0->V[0])));
}

/* line 4894 */
static FVal F_fn_1882(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), P0->V[0])));
}

/* line 4894 */
static FVal F_fn_1883(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), P0->V[0])));
}

/* line 4894 */
static FVal F_fn_1884(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	return Call(P1->V[2], {n_, P0->V[1]});
}

/* loop, line 4894 */
static FVal F_loop_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	FEnvPtr E4117 = NewEnv(P0, 2);
	E4117->V[0] = C[0];
	E4117->V[1] = C[1];
	if (IsUndef(E4117->V[1])) E4117->V[1] = NewSet(FVal());
	return ((Same(E4117->V[0], P0->V[1])) ? FVal(true) : (!Truthy(Send(E4117->V[1], A.has_, {E4117->V[0]})) ? (void(Send(E4117->V[1], A.add_, {E4117->V[0]})), Send((T2 = (T1 = Send(Get(P1->V[1], A.steps_), A.find_, {Fn(F_fn_1883, E4117)}), IsNil(T1) ? FVal() : Get(T1, A.needs_)), Truthy(T2) ? T2 : NewArr()), A.some_, {Fn(F_fn_1884, E4117)})) : FVal(false)));
}

/* line 4894 */
static FVal F_fn_1886(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), P0->V[1])));
}

/* line 4894 */
static FVal F_fn_1885(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	FVal s_ = Send(Get(d_, A.steps_), A.find_, {Fn(F_fn_1886, P0)});
	Put(s_, A.needs_, Do(F_uniq, {FArrB().Spread((T1 = Get(s_, A.needs_), Truthy(T1) ? T1 : NewArr())).Add(P0->V[0]).End()}));
	return FVal();
}

/* line 4894 */
static FVal F_fn_1880(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4114 = NewEnv(P0, 3);
	E4114->V[0] = C[0];
	const FVal& port_ = C[1];
	E4114->V[1] = C[2];
	const FVal& p_ = C[3];
	const FVal& scr_ = C[4];
	if ((Truthy(Send(E4114->V[0], A.startsWith_, {V(K[4444])})) && !Truthy(E4114->V[1])))
	{
		return Call(P0->V[5], {(Truthy(p_) ? p_ : Obj({{A.x_, FVal(60.)}, {A.y_, FVal(120.)}}))});
	}
	if (!Truthy(E4114->V[1]))
	{
		return Call(P0->V[5], {(Truthy(p_) ? p_ : Obj({{A.x_, (Add(Get(Send(Get(P0->V[1], A.steps_), A.find_, {Fn(F_fn_1881, E4114)}), A.x_), FVal(280.)))}, {A.y_, Get(Send(Get(P0->V[1], A.steps_), A.find_, {Fn(F_fn_1882, E4114)}), A.y_)}})), E4114->V[0]});
	}
	if (Truthy(Send(E4114->V[1], A.startsWith_, {V(K[4444])})))
	{
		return FVal();
	}
	E4114->V[2] = Fn(F_loop_1, E4114);
	if (Truthy(Call(E4114->V[2], {E4114->V[0]})))
	{
		return Do(F_toast, {V(K[4446]), V(A.bad_)});
	}
	Call(P0->V[4], {V(K[4447]), Fn(F_fn_1885, E4114)});
	return FVal();
}

/* line 4895 */
static FVal F_fn_1887(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	FVal m_ = Send(Rx(67), A.exec_, {x_});
	if (Truthy(m_))
	{
		Do(F_setUi, {V(A.quest_), P0->V[0], Obj({{A.wire_, (Add((Add(GetAt(m_, 1.), V(K[31]))), GetAt(m_, 2.)))}, {A.pick_, Null}})});
	}
	return FVal();
}

/* line 4895 */
static FVal F_fn_1889(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), P0->V[1])));
}

/* act, line 4895 */
static FVal F_act_128(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal s_ = Send(Get(P1->V[1], A.steps_), A.find_, {Fn(F_fn_1889, P0)});
	Call(P1->V[5], {Obj({{A.x_, (Add(Get(s_, A.x_), FVal(280.)))}, {A.y_, Get(s_, A.y_)}}), P0->V[1]});
	return FVal();
}

/* act, line 4895 */
static FVal F_act_129(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[6], {P0->V[1]});
}

/* act, line 4895 */
static FVal F_act_130(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {P0->V[0]});
}

/* line 4895 */
static FVal F_fn_1888(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4123 = NewEnv(P0, 2);
	E4123->V[0] = C[0];
	E4123->V[1] = C[1];
	const FVal& scr_ = C[2];
	return Do(F_menu, {scr_, ((Truthy(E4123->V[1]) && !Truthy(Send(E4123->V[1], A.startsWith_, {V(K[4444])}))) ? Arr({Obj({{A.label_, V(K[4448])}, {A.icon_, V(A.plus_)}, {A.act_, Fn(F_act_128, E4123)}}), Obj({{A.label_, V(A.Remove_)}, {A.icon_, V(A.trash_)}, {A.danger_, FVal(true)}, {A.act_, Fn(F_act_129, E4123)}})}) : Arr({Obj({{A.label_, V(K[4437])}, {A.icon_, V(A.plus_)}, {A.act_, Fn(F_act_130, E4123)}})}))});
}

/* line 4895 */
static FVal F_fn_1892(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), P0->V[1])));
}

/* line 4895 */
static FVal F_fn_1893(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return FVal((!Same(n_, P0->V[0])));
}

/* line 4895 */
static FVal F_fn_1891(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	FVal s_ = Send(Get(d_, A.steps_), A.find_, {Fn(F_fn_1892, P0)});
	Put(s_, A.needs_, Send(Get(s_, A.needs_), A.filter_, {Fn(F_fn_1893, P0)}));
	if ((Gt(Get(s_, A.needs_count_), LenN(Get(s_, A.needs_)))))
	{
		(Del(s_, A.needs_count_));
	}
	return FVal();
}

/* line 4895 */
static FVal F_fn_1890(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	const FVal& sel_ = C[1];
	if ((Is(Get(e_, A.key_), A.Delete_) || Is(Get(e_, A.key_), A.Backspace_)))
	{
		Send(e_, A.preventDefault_, {});
		Send(e_, A.stopPropagation_, {});
		if (Truthy(Get(P0->V[2], A.wire_)))
		{
			FEnvPtr E4130 = NewEnv(P0, 2);
			const FVal Q1 = Send(Get(P0->V[2], A.wire_), A.split_, {V(K[31])});
			const FVal Q2 = AsList(Q1);
			E4130->V[0] = ItemAt(Q2, 0);
			E4130->V[1] = ItemAt(Q2, 1);
			Call(P0->V[4], {V(K[4449]), Fn(F_fn_1891, E4130)});
			Do(F_setUi, {V(A.quest_), P0->V[0], Obj({{A.wire_, Null}})});
		}
		else
		{
			if (Truthy(Get(P0->V[2], A.pick_)))
			{
				Call(P0->V[6], {Get(P0->V[2], A.pick_)});
			}
		}
	}
	return FVal();
}

/* line 4896 */
static FVal F_fn_1895(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(P0->V[2], A.pick_))));
}

/* line 4896 */
static FVal F_fn_1894(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FVal s_ = (T1 = Send(Get(P0->V[1], A.steps_), A.find_, {Fn(F_fn_1895, P0)}), Truthy(T1) ? T1 : GetAt(Get(P0->V[1], A.steps_), (LenN(Get(P0->V[1], A.steps_)) - 1.)));
	Call(P0->V[5], {(Truthy(s_) ? Obj({{A.x_, (Add(Get(s_, A.x_), FVal(280.)))}, {A.y_, Get(s_, A.y_)}}) : Obj({{A.x_, FVal(60.)}, {A.y_, FVal(120.)}})), (T2 = s_, IsNil(T2) ? FVal() : Get(T2, A.id_))});
	return FVal();
}

/* QuestStage, line 4888 */
FVal F_QuestStage(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16, T17;
	FEnvPtr E4083 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E4083->V[0] = Get(Q1, A.id_);
	E4083->V[1] = Get(Q1, A.r_);
	E4083->V[2] = Do(F_questUi, {E4083->V[0]});
	FVal w_ = Get(P->S_, A.world_);
	E4083->V[3] = Do(F_runOf, {w_, E4083->V[0]});
	E4083->V[4] = Fn(F_up_8, E4083);
	FVal startsBy_ = GetAt((T1 = Get(E4083->V[1], A.begins_), Truthy(T1) ? T1 : NewArr()), 0.);
	double minX_ = JsMinOf(FArrB().Spread(Send(Get(E4083->V[1], A.steps_), A.map_, {Fn(F_fn_1863, E4083)})).List());
	double maxX_ = JsMaxOf(FArrB().Spread(Send(Get(E4083->V[1], A.steps_), A.map_, {Fn(F_fn_1864, E4083)})).List());
	double midY_ = (Num(Do(F_sum, {Send(Get(E4083->V[1], A.steps_), A.map_, {Fn(F_fn_1865, E4083)})})) / Num((T2 = FVal(LenN(Get(E4083->V[1], A.steps_))), Truthy(T2) ? T2 : FVal(1.))));
	FVal leaves_ = Send(Get(E4083->V[1], A.steps_), A.filter_, {Fn(F_fn_1866, E4083)});
	FVal nodes_ = FArrB().Add(Obj({{A.id_, V(K[4410])}, {A.x_, FVal((minX_ - 230.))}, {A.y_, FVal(JsRound(midY_))}, {A.w_, FVal(176.)}, {A.fixed_, FVal(true)}, {A.tone_, V(K[1779])}, {A.sel_, FVal(Is(Get(E4083->V[2], A.pick_), K[4411]))}, {A.el_, Do(F_html, {Tpl(820), (Truthy(startsBy_) ? V(K[4414]) : V(K[4415])), (Truthy(startsBy_) ? Cat({(T3 = Do(F_rec, {V(A.event_), Get(startsBy_, A.event_)}), IsNil(T3) ? FVal() : Get(T3, A.title_)), (Truthy(Get(startsBy_, A.subject_)) ? (Add(V(K[2436]), Do(F_placeName, {Get(startsBy_, A.subject_)}))) : V(K[5]))}) : (Truthy(Get(E4083->V[1], A.start_when_)) ? (Add(V(K[3907]), Do(F_condText, {Get(E4083->V[1], A.start_when_)}))) : V(K[4416])))})}})).Spread(Send(Get(E4083->V[1], A.steps_), A.map_, {Fn(F_fn_1868, E4083)})).Add(Obj({{A.id_, V(K[4420])}, {A.x_, FVal((maxX_ + 300.))}, {A.y_, FVal((JsRound(midY_) - 10.))}, {A.w_, FVal(214.)}, {A.fixed_, FVal(true)}, {A.tone_, V(K[387])}, {A.sel_, FVal(false)}, {A.el_, Do(F_html, {Tpl(822), Do(F_cx, {V(K[4422]), (Is((T4 = E4083->V[3], IsNil(T4) ? FVal() : Get(T4, A.status_)), A.done_) ? V(A.got_) : FVal(false))}), (Is((T5 = E4083->V[3], IsNil(T5) ? FVal() : Get(T5, A.status_)), A.done_) ? V(A.Done_) : (Is(Get(E4083->V[1], A.ends_), A.claimed_) ? V(K[4423]) : V(K[4424]))), (Truthy(LenN((T6 = Get(E4083->V[1], A.rewards_), Truthy(T6) ? T6 : NewArr()))) ? Send(Get(E4083->V[1], A.rewards_), A.map_, {Fn(F_fn_1869, E4083)}) : Do(F_html, {Tpl(824)}))})}})).End();
	FVal wires_ = NewArr();
	for (FIter Q2(Get(E4083->V[1], A.steps_)); Q2.Next();)
	{
		FVal s_ = Q2.Value;
		FVal done_ = (T7 = E4083->V[3], IsNil(T7) ? FVal() : (T8 = GetAt(Get(T7, A.steps_), Get(s_, A.id_)), IsNil(T8) ? FVal() : Get(T8, A.status_)));
		if (!Truthy(LenN((T9 = Get(s_, A.needs_), Truthy(T9) ? T9 : NewArr()))))
		{
			Send(wires_, A.push_, {Obj({{A.id_, (Add(V(K[4431]), Get(s_, A.id_)))}, {A.a_, V(K[4410])}, {A.b_, Get(s_, A.id_)}, {A.bp_, V(A.in_)}, {A.cls_, Do(F_cx, {V(A.faint_), (Truthy(E4083->V[3]) ? V(A.live_) : E4083->V[3])})}})});
		}
		for (FIter Q3((T10 = Get(s_, A.needs_), Truthy(T10) ? T10 : NewArr())); Q3.Next();)
		{
			FVal n_ = Q3.Value;
			{
				Send(wires_, A.push_, {Obj({{A.id_, (Add((Add((Add(V(K[4432]), n_)), V(K[31]))), Get(s_, A.id_)))}, {A.a_, n_}, {A.b_, Get(s_, A.id_)}, {A.ap_, V(A.out_)}, {A.bp_, V(A.in_)}, {A.sel_, FVal((Same(Get(E4083->V[2], A.wire_), (Add((Add(n_, V(K[31]))), Get(s_, A.id_))))))}, {A.cls_, ((Is((T11 = E4083->V[3], IsNil(T11) ? FVal() : (T12 = GetAt(Get(T11, A.steps_), n_), IsNil(T12) ? FVal() : Get(T12, A.status_))), A.done_) && Truthy(Send(Arr({V(A.open_), V(A.done_)}), A.includes_, {done_}))) ? V(A.live_) : V(K[5]))}, {A.label_, (((Truthy(Get(s_, A.needs_count_)) && (Gt(LenN(Get(s_, A.needs_)), Get(s_, A.needs_count_)))) && (Same(Send(Get(s_, A.needs_), A.indexOf_, {n_}), FVal(0.)))) ? Do(F_html, {Tpl(825), Get(s_, A.needs_count_)}) : Null)}})});
			}
		}
		for (FIter Q4((T13 = Get(s_, A.closes_), Truthy(T13) ? T13 : NewArr())); Q4.Next();)
		{
			FEnvPtr E4095 = NewEnv(E4083, 1);
			E4095->V[0] = Q4.Value;
			{
				if (((Lt(Get(s_, A.id_), E4095->V[0])) || !Truthy(Send((T15 = (T14 = Send(Get(E4083->V[1], A.steps_), A.find_, {Fn(F_fn_1870, E4095)}), IsNil(T14) ? FVal() : Get(T14, A.closes_)), Truthy(T15) ? T15 : NewArr()), A.includes_, {Get(s_, A.id_)}))))
				{
					Send(wires_, A.push_, {Obj({{A.id_, (Add((Add((Add(V(K[4434]), Get(s_, A.id_))), V(K[31]))), E4095->V[0]))}, {A.a_, Get(s_, A.id_)}, {A.b_, E4095->V[0]}, {A.tone_, V(K[4145])}, {A.cls_, V(A.dash_)}, {A.d_, Fn(F_d_1, E4095)}, {A.arrow_, FVal(false)}, {A.label_, Do(F_html, {Tpl(826)})}})});
				}
			}
		}
	}
	for (FIter Q5(leaves_); Q5.Next();)
	{
		FVal s_ = Q5.Value;
		{
			Send(wires_, A.push_, {Obj({{A.id_, (Add(V(K[4436]), Get(s_, A.id_)))}, {A.a_, Get(s_, A.id_)}, {A.b_, V(K[4420])}, {A.ap_, V(A.out_)}, {A.bp_, V(A.in_)}, {A.cls_, Do(F_cx, {V(A.faint_), (Is((T16 = E4083->V[3], IsNil(T16) ? FVal() : (T17 = GetAt(Get(T16, A.steps_), Get(s_, A.id_)), IsNil(T17) ? FVal() : Get(T17, A.status_))), A.done_) ? V(A.live_) : FVal(false))})}})});
		}
	}
	E4083->V[5] = Fn(F_add_24, E4083);
	E4083->V[6] = Fn(F_drop_21, E4083);
	Put(P->QuestStage_, A.drop_, E4083->V[6]);
	return Do(F_html, {Tpl(827), P->Board_, (Add(V(K[4443]), E4083->V[0])), E4083->V[0], nodes_, wires_, FVal(0.88), Obj({{A.top_, FVal(40.)}, {A.side_, FVal(34.)}, {A.bottom_, FVal(54.)}}), Fn(F_fn_1876, E4083), Fn(F_fn_1877, E4083), Fn(F_fn_1880, E4083), Fn(F_fn_1887, E4083), Fn(F_fn_1888, E4083), Fn(F_fn_1890, E4083), Do(F_html, {Tpl(828), Fn(F_fn_1894, E4083), Do(F_icon, {V(A.plus_)}), P->Tracker_, E4083->V[1], E4083->V[3]})});
}

/* up, line 4900 */
static FVal F_up_9(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return Do(F_setUi, {V(A.quest_), P0->V[0], p_});
}

/* line 4901 */
static FVal F_fn_1896(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& n_ = C[0];
	return (T2 = Send((T1 = Get(n_, A.run_), Truthy(T1) ? T1 : V(K[5])), A.startsWith_, {(Add(P1->V[0], V(K[11])))}), Truthy(T2) ? T2 : FVal((Same(Get(n_, A.quest_), P1->V[0]))));
}

/* line 4901 */
static FVal F_fn_1897(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return FVal((!Same(a_, P0->V[0])));
}

/* send, line 4901 */
static FVal F_send_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E4138 = NewEnv(P0, 1);
	const FVal& ev_ = C[0];
	const FVal& label_ = C[1];
	E4138->V[0] = Do(F_eventRow, {Get(P->S_, A.world_), Get(ev_, A.type_), P0->V[5], Obj({{A.subject_, (T1 = Get(ev_, A.subject_), Truthy(T1) ? T1 : V(K[5]))}, {A.amount_, (T2 = Get(ev_, A.amount_), Truthy(T2) ? T2 : FVal(1.))}, {A.data_, Get(ev_, A.data_)}, {A.who_, P0->V[5]}})});
	FVal nw_ = Do(F_clone, {Get(P->S_, A.world_)});
	Do(F_note, {nw_, E4138->V[0]});
	FVal out_ = Do(F_settleAfter, {nw_, Arr({E4138->V[0]})});
	FVal mine_ = Send(Get(out_, A.notes_), A.filter_, {Fn(F_fn_1896, E4138)});
	Do(F_keep, {Obj({{A.ok_, FVal(true)}, {A.label_, label_}, {A.w_, Get(out_, A.w_)}, {A.all_, Get(out_, A.all_)}}), V(A.quests_)});
	Call(P0->V[6], {Obj({{A.hist_, Send(FArrB().Add(Obj({{A.id_, FVal(DateNow())}, {A.label_, label_}, {A.by_, P0->V[5]}, {A.notes_, mine_}, {A.first_, FVal((!Truthy(Get(Get(P->S_, A.world_), A.quests_)) || true))}, {A.all_, Send(Get(out_, A.all_), A.filter_, {Fn(F_fn_1897, E4138)})}})).Spread(P0->V[7]).End(), A.slice_, {FVal(0.), FVal(40.)})}})});
	return FVal();
}

/* force, line 4902 */
static FVal F_force_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& label_ = C[0];
	const FVal& fn_ = C[1];
	FVal nw_ = Do(F_clone, {Get(P->S_, A.world_)});
	FVal all__ = NewArr();
	FVal q_ = Do(F_runOf, {nw_, P0->V[0]});
	Call(fn_, {nw_, q_, all__});
	Do(F_settleQuest, {nw_, q_, all__});
	FVal out_ = Do(F_settleAfter, {nw_, all__});
	Do(F_keep, {Obj({{A.ok_, FVal(true)}, {A.label_, label_}, {A.w_, Get(out_, A.w_)}, {A.all_, Get(out_, A.all_)}}), V(A.quests_)});
	Call(P0->V[6], {Obj({{A.hist_, FArrB().Add(Obj({{A.id_, FVal(DateNow())}, {A.label_, label_}, {A.by_, P0->V[5]}, {A.notes_, NewArr()}, {A.all_, Get(out_, A.all_)}})).Spread(P0->V[7]).End()}})});
	return FVal();
}

/* line 4903 */
static FVal F_fn_1898(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	const FVal& q_ = C[1];
	const FVal& a_ = C[2];
	return Do(F_finishStep, {n_, q_, P1->V[1], P0->V[0], P1->V[5], a_});
}

/* act, line 4903 */
static FVal F_act_131(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[10], {Cat({Get(P0->V[0], A.title_), V(K[456]), Do(F_timeText, {Get(P0->V[0], A.seconds_)}), V(K[4453])}), Fn(F_fn_1898, P0)});
}

/* act, line 4903 */
static FVal F_act_132(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2;
	double D1 = 0;
	FVal res_ = Do(F_keep, {Do(F_commit, {(Add(V(K[4454]), (T1 = Do(F_rec, {V(A.item_), Get(P0->V[0], A.item_)}), IsNil(T1) ? FVal() : Get(T1, A.title_)))), Get(P->S_, A.world_), Arr({Obj({{A.do_, V(A.item_give_)}, {A.item_, Get(P0->V[0], A.item_)}, {A.count_, FVal(JsMax({1., (D1 = Num((T2 = Get(P0->V[0], A.at_least_), Truthy(T2) ? T2 : FVal(1.))), D1 - Num(Do(F_countItem, {Get(P->S_, A.world_), Get(P2->V[3], A.who_), Get(P0->V[0], A.item_)})))}))}})}), Obj({{A.who_, Get(P2->V[3], A.who_)}}), V(A.quests_)})});
	if (Truthy(Get(res_, A.ok_)))
	{
		Call(P2->V[6], {Obj({{A.hist_, FArrB().Add(Obj({{A.id_, FVal(DateNow())}, {A.label_, Get(res_, A.label_)}, {A.by_, Get(P2->V[3], A.who_)}, {A.notes_, NewArr()}, {A.all_, Get(res_, A.all_)}})).Spread(P2->V[7]).End()}})});
	}
	return FVal();
}

/* line 4904 */
static FVal F_fn_1899(const FCall& C)
{
	FVal T1;
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	FVal v_ = ItemAt(Q1, 1);
	return Arr({k_, (Truthy(Do(F_isObj, {v_})) ? (T1 = Get(v_, A.at_least_), IsNil(T1) ? FVal(1.) : T1) : (IsArr(v_) ? GetAt(v_, 0.) : v_))});
}

/* act, line 4904 */
static FVal F_act_133(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FEnv* const P4 = P3->Up;
	FVal T1;
	return Call(P4->V[9], {FObjB().Spread(P1->V[2]).Set(A.data_, FObjB().Spread(P1->V[1]).SetAt(Get(P3->V[0], A.count_key_), P0->V[0]).End()).End(), Cat({(T1 = P1->V[0], IsNil(T1) ? FVal() : Get(T1, A.title_)), V(K[456]), Do(F_words, {P0->V[0]})})});
}

/* line 4904 */
static FVal F_fn_1900(const FCall& C)
{
	const FVal& i_ = C[0];
	return Arr({Get(i_, A.id_), Get(i_, A.value_)});
}

/* act, line 4904 */
static FVal F_act_134(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FEnv* const P4 = P3->Up;
	FVal T1;
	return Call(P4->V[9], {FObjB().Spread(P1->V[2]).Set(A.data_, FObjB().Spread(P1->V[1]).Set(A.kind_, P0->V[0]).Set(A.value_, P0->V[1]).End()).End(), Cat({(T1 = Do(F_rec, {V(A.item_), P0->V[0]}), IsNil(T1) ? FVal() : Get(T1, A.title_)), V(K[4456])})});
}

/* act, line 4904 */
static FVal F_act_135(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FVal T1, T2, T3;
	return Call(P3->V[9], {FObjB().Spread(P0->V[2]).Set(A.amount_, (Is(Get(P2->V[0], A.counts_), A.events_) ? FVal(1.) : (T1 = Get(P3->V[4], A.n_), Truthy(T1) ? T1 : FVal(1.)))).End(), Cat({(T2 = P0->V[0], IsNil(T2) ? FVal() : Get(T2, A.title_)), ((Gt((T3 = Get(P3->V[4], A.n_), Truthy(T3) ? T3 : FVal(1.)), 1.)) ? (Add(V(K[1589]), Get(P3->V[4], A.n_))) : V(K[5]))})});
}

/* act, line 4904 */
static FVal F_act_136(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FEnv* const P4 = P3->Up;
	FVal T1;
	return Call(P4->V[9], {FObjB().Spread(P1->V[2]).Set(A.data_, FObjB().Spread(P1->V[1]).SetAt(P0->V[0], ((Same(P0->V[1], FVal(true))) ? FVal(false) : V(A.other_))).End()).End(), Cat({(T1 = P1->V[0], IsNil(T1) ? FVal() : Get(T1, A.title_)), V(K[1465]), ((Same(P0->V[1], FVal(true))) ? (Add(V(K[4458]), Do(F_words, {P0->V[0]}))) : (Add(V(K[4460]), Do(F_words, {P0->V[0]}))))})});
}

/* line 4904 */
static FVal F_fn_1901(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal Q1 = AsList(C[0]);
	FVal p_ = ItemAt(Q1, 0);
	return FVal((!Same(p_, Get(P1->V[0], A.subject_))));
}

/* act, line 4904 */
static FVal F_act_137(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FVal T1, T2, T3;
	return Call(P3->V[9], {FObjB().Spread(P0->V[2]).Set(A.subject_, (T2 = (T1 = Send(Do(F_placeList, {}), A.find_, {Fn(F_fn_1901, P0)}), IsNil(T1) ? FVal() : GetAt(T1, FVal(0.))), Truthy(T2) ? T2 : V(A.elsewhere_))).End(), Cat({(T3 = P0->V[0], IsNil(T3) ? FVal() : Get(T3, A.title_)), V(K[4462])})});
}

/* start, line 4905 */
static FVal F_start_6(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	if (Truthy(P0->V[8]))
	{
		return Call(P0->V[9], {Obj({{A.type_, Get(P0->V[8], A.event_)}, {A.subject_, Get(P0->V[8], A.subject_)}}), Cat({(T1 = Do(F_rec, {V(A.event_), Get(P0->V[8], A.event_)}), IsNil(T1) ? FVal() : Get(T1, A.title_))})});
	}
	FVal res_ = Do(F_keep, {Do(F_commit, {(Add(V(K[2564]), Get(P0->V[1], A.title_))), Get(P->S_, A.world_), Arr({Obj({{A.do_, V(A.quest_start_)}, {A.quest_, P0->V[0]}})}), Obj({{A.who_, P0->V[5]}}), V(A.quests_)})});
	if (Truthy(Get(res_, A.ok_)))
	{
		Call(P0->V[6], {Obj({{A.hist_, FArrB().Add(Obj({{A.id_, FVal(DateNow())}, {A.label_, (Add(V(K[4463]), Send(P->W_, A.name_, {Get(P->S_, A.world_), P0->V[5]})))}, {A.by_, P0->V[5]}, {A.notes_, NewArr()}, {A.all_, Get(res_, A.all_)}})).Spread(P0->V[7]).End()}})});
	}
	return FVal();
}

/* line 4906 */
static FVal F_fn_1903(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal q_ = ItemAt(Q1, 1);
	return FVal((!Same(Get(q_, A.quest_), P0->V[0])));
}

/* line 4906 */
static FVal F_fn_1902(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	Put(n_, A.quests_, FromEntries(Send(Entries(Get(n_, A.quests_)), A.filter_, {Fn(F_fn_1903, P0)})));
	return FVal();
}

/* forget, line 4906 */
static FVal F_forget_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Do(F_setWorld, {Fn(F_fn_1902, P0)});
	Call(P0->V[6], {Obj({{A.hist_, NewArr()}})});
	return FVal();
}

/* line 4907 */
static FVal F_fn_1905(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[6], {Obj({{A.by_, P0->V[0]}})});
}

/* line 4907 */
static FVal F_fn_1904(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E4168 = NewEnv(P0, 1);
	E4168->V[0] = C[0];
	return Do(F_html, {Tpl(830), E4168->V[0], Do(F_cx, {V(A.vface_), ((Same(E4168->V[0], P0->V[5])) ? V(A.on_) : FVal(false))}), ((Same(E4168->V[0], P0->V[5])) ? V(K[5]) : V(K[4467])), Cat({Send(P->W_, A.name_, {P0->V[2], E4168->V[0]}), (Truthy(Send(Do(F_holderOf, {P0->V[2], P0->V[1], (T2 = (T1 = P0->V[3], IsNil(T1) ? FVal() : Get(T1, A.who_)), Truthy(T2) ? T2 : Get(P0->V[2], A.who_))}), A.includes_, {E4168->V[0]})) ? V(K[5]) : V(K[4468]))}), Fn(F_fn_1905, E4168), P->Face_, Get(GetAt(Get(P0->V[2], A.owners_), E4168->V[0]), A.face_), FVal(26.)});
}

/* line 4908 */
static FVal F_fn_1906(const FCall& C)
{
	FEnv* const P0 = C.Env;
	if (Truthy(P0->V[3]))
	{
		Call(P0->V[13], {});
	}
	Call(W.setTimeout_, {P0->V[12]});
	return FVal();
}

/* line 4908 */
static FVal F_fn_1907(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal nw_ = Do(F_clone, {Get(P->S_, A.world_)});
	FVal ev_ = NewArr();
	Do(F_payClaims, {nw_, Get(P0->V[3], A.key_), ev_});
	FVal o_ = Do(F_settleAfter, {nw_, ev_});
	Do(F_keep, {Obj({{A.ok_, FVal(true)}, {A.label_, (Add(V(K[4476]), Get(P0->V[1], A.title_)))}, {A.w_, Get(o_, A.w_)}, {A.all_, Get(o_, A.all_)}}), V(A.quests_)});
	Call(P0->V[6], {Obj({{A.hist_, FArrB().Add(Obj({{A.id_, FVal(DateNow())}, {A.label_, V(K[4477])}, {A.by_, P0->V[5]}, {A.notes_, NewArr()}, {A.all_, Get(o_, A.all_)}})).Spread(P0->V[7]).End()}})});
	return FVal();
}

/* line 4909 */
static FVal F_fn_1908(const FCall& C)
{
	const FVal& o_ = C[0];
	return Get(o_, A.s_);
}

/* line 4909 */
static FVal F_fn_1910(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return ((Same(Get(o_, A.s_), P0->V[0])) ? Get(o_, A.amount_) : FVal(false));
}

/* line 4909 */
static FVal F_fn_1911(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return Call(P1->V[6], {Obj({{A.n_, FVal(JsMax({1., JsRound(Num(v_))}))}})});
}

/* line 4909 */
static FVal F_fn_1912(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal((Same(Get(o_, A.s_), P0->V[0])));
}

/* line 4909 */
static FVal F_fn_1913(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& o_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(837), i_, Do(F_cx, {V(K[4482]), (Truthy(Get(o_, A.bad_)) ? V(A.quiet_) : V(A.live_))}), (!Truthy(i_) ? (Add(V(K[4483]), Get(P0->V[0], A.id_))) : FVal()), Get(o_, A.off_), Get(o_, A.act_), Do(F_icon, {(T1 = Get(o_, A.icon_), Truthy(T1) ? T1 : V(A.arrow_))}), Get(o_, A.label_)});
}

/* line 4909 */
static FVal F_fn_1909(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	FEnvPtr E4173 = NewEnv(P0, 1);
	E4173->V[0] = C[0];
	return Do(F_html, {Tpl(835), Get(E4173->V[0], A.id_), Get(E4173->V[0], A.title_), (T2 = (T1 = Send(P0->V[11], A.some_, {Fn(F_fn_1910, E4173)}), Truthy(T1) ? FVal(!Is(Get(E4173->V[0], A.counts_), A.events_)) : T1), Truthy(T2) ? Do(F_html, {Tpl(836), P->SayNum_, (T3 = Get(P0->V[4], A.n_), Truthy(T3) ? T3 : FVal(1.)), Fn(F_fn_1911, E4173)}) : T2), Send(Send(P0->V[11], A.filter_, {Fn(F_fn_1912, E4173)}), A.map_, {Fn(F_fn_1913, E4173)})});
}

/* line 4909 */
static FVal F_fn_1915(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	const FVal& q_ = C[1];
	const FVal& a_ = C[2];
	Put(q_, A.status_, V(A.failed_));
	Send(a_, A.push_, {Do(F_eventRow, {n_, V(A.quest_failed_), P0->V[5], Obj({{A.subject_, P0->V[0]}, {A.kind_, V(A.quest_)}})})});
	return FVal();
}

/* line 4909 */
static FVal F_fn_1914(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[10], {V(K[4487]), Fn(F_fn_1915, P0)});
}

/* line 4910 */
static FVal F_fn_1918(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(P0->V[0], A.step_))));
}

/* line 4910 */
static FVal F_fn_1917(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4181 = NewEnv(P0, 1);
	E4181->V[0] = C[0];
	const FVal& i_ = C[1];
	FVal s_ = Send(Get(P0->V[1], A.steps_), A.find_, {Fn(F_fn_1918, E4181)});
	return Do(F_html, {Tpl(840), i_, (Truthy(Get(E4181->V[0], A.hit_)) ? V(A.live_) : (Truthy(Get(E4181->V[0], A.began_)) ? V(A.ok_) : V(A.warn_))), (Truthy(Get(E4181->V[0], A.began_)) ? V(K[4490]) : (Truthy(Get(E4181->V[0], A.hit_)) ? Cat({V(K[4491]), (T1 = s_, IsNil(T1) ? FVal() : Get(T1, A.title_)), V(K[4492]), Do(F_fmt, {Get(E4181->V[0], A.count_)}), V(K[1542]), Do(F_fmt, {Get(E4181->V[0], A.target_)})}) : Cat({V(K[4493]), (Truthy(s_) ? Cat({V(K[4494]), Get(s_, A.title_), V(K[1552])}) : V(K[5])), V(K[456]), Get(E4181->V[0], A.why_)})))});
}

/* line 4910 */
static FVal F_fn_1919(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(!Is(Get(e_, A.type_), A.quest_started_));
}

/* line 4910 */
static FVal F_fn_1920(const FCall& C)
{
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(841), (Add(V(A.e_), i_)), Do(F_eventText, {e_})});
}

/* line 4910 */
static FVal F_fn_1916(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& h_ = C[0];
	return Do(F_html, {Tpl(839), Get(h_, A.id_), P->Face_, (T1 = GetAt(Get(P0->V[2], A.owners_), Get(h_, A.by_)), IsNil(T1) ? FVal() : Get(T1, A.face_)), FVal(20.), Get(h_, A.label_), Send(Get(h_, A.notes_), A.map_, {Fn(F_fn_1917, P0)}), Send(Send(Get(h_, A.all_), A.filter_, {Fn(F_fn_1919, P0)}), A.map_, {Fn(F_fn_1920, P0)})});
}

/* QuestTab, line 4899 */
FVal F_QuestTab(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16, T17;
	FEnvPtr E4136 = NewEnv(nullptr, 14);
	const FVal Q1 = C[0];
	E4136->V[0] = Get(Q1, A.id_);
	E4136->V[1] = Get(Q1, A.r_);
	E4136->V[2] = Get(P->S_, A.world_);
	E4136->V[3] = Do(F_runOf, {E4136->V[2], E4136->V[0]});
	E4136->V[4] = Do(F_questUi, {E4136->V[0]});
	E4136->V[5] = (T1 = Get(E4136->V[4], A.by_), Truthy(T1) ? T1 : Get(E4136->V[2], A.who_));
	E4136->V[6] = Fn(F_up_9, E4136);
	E4136->V[7] = (T2 = Get(E4136->V[4], A.hist_), Truthy(T2) ? T2 : NewArr());
	E4136->V[8] = GetAt((T3 = Get(E4136->V[1], A.begins_), Truthy(T3) ? T3 : NewArr()), 0.);
	E4136->V[9] = Fn(F_send_1, E4136);
	E4136->V[10] = Fn(F_force_1, E4136);
	E4136->V[11] = NewArr();
	if (Is((T4 = E4136->V[3], IsNil(T4) ? FVal() : Get(T4, A.status_)), A.active_))
	{
		for (FIter Q2(Get(E4136->V[1], A.steps_)); Q2.Next();)
		{
			FEnvPtr E4142 = NewEnv(E4136, 1);
			E4142->V[0] = Q2.Value;
			FVal st_ = GetAt(Get(E4136->V[3], A.steps_), Get(E4142->V[0], A.id_));
			if (!Is(Get(st_, A.status_), A.open_))
			{
				continue;
			}
			FVal w1_ = Do(F_stepWay, {E4142->V[0]});
			if (Is(w1_, A.hold_))
			{
				Send(E4136->V[11], A.push_, {Obj({{A.s_, E4142->V[0]}, {A.label_, Cat({Do(F_timeText, {Get(E4142->V[0], A.seconds_)}), V(K[4453])})}, {A.icon_, V(A.clock_)}, {A.act_, Fn(F_act_131, E4142)}})});
				continue;
			}
			if (Is(w1_, A.when_))
			{
				FEnvPtr E4147 = NewEnv(E4142, 1);
				E4147->V[0] = Get(E4142->V[0], A.done_when_);
				FVal one1_ = (Is((T5 = E4147->V[0], IsNil(T5) ? FVal() : Get(T5, A.ask_)), A.item_count_) ? E4147->V[0] : FVal(false));
				Send(E4136->V[11], A.push_, {Obj({{A.s_, E4142->V[0]}, {A.label_, (Truthy(one1_) ? Cat({V(K[4454]), (T6 = Do(F_rec, {V(A.item_), Get(E4147->V[0], A.item_)}), IsNil(T6) ? FVal() : Send(Get(T6, A.title_), A.toLowerCase_, {}))}) : V(K[4455]))}, {A.icon_, V(A.gift_)}, {A.off_, FVal(!Truthy(one1_))}, {A.act_, Fn(F_act_132, E4147)}})});
				continue;
			}
			for (FIter Q3(FArrB().Add(Obj({{A.event_, Get(E4142->V[0], A.event_)}, {A.subject_, Get(E4142->V[0], A.subject_)}, {A.filter_, Get(E4142->V[0], A.filter_)}})).Spread((T7 = Get(E4142->V[0], A.also_), Truthy(T7) ? T7 : NewArr())).End()); Q3.Next();)
			{
				FEnvPtr E4149 = NewEnv(E4142, 1);
				E4149->V[0] = Q3.Value;
				{
					FEnvPtr E4150 = NewEnv(E4149, 3);
					E4150->V[0] = Do(F_rec, {V(A.event_), Get(E4149->V[0], A.event_)});
					E4150->V[1] = FromEntries(Send(Entries((T8 = Get(E4149->V[0], A.filter_), Truthy(T8) ? T8 : NewObj())), A.map_, {Fn(F_fn_1899, E4150)}));
					E4150->V[2] = Obj({{A.type_, Get(E4149->V[0], A.event_)}, {A.subject_, Get(E4149->V[0], A.subject_)}, {A.data_, E4150->V[1]}});
					if (Is(Get(E4142->V[0], A.counts_), A.in_order_))
					{
						for (FIter Q4(Do(F_uniq, {Get(E4142->V[0], A.in_order_)})); Q4.Next();)
						{
							FEnvPtr E4153 = NewEnv(E4150, 1);
							E4153->V[0] = Q4.Value;
							{
								Send(E4136->V[11], A.push_, {Obj({{A.s_, E4142->V[0]}, {A.label_, Cat({(T9 = E4150->V[0], IsNil(T9) ? FVal() : Get(T9, A.title_)), V(K[456]), Do(F_words, {E4153->V[0]})})}, {A.act_, Fn(F_act_133, E4153)}})});
							}
						}
					}
					else
					{
						if ((Is(Get(E4142->V[0], A.counts_), A.different_) || Is(Get(E4142->V[0], A.counts_), A.sum_)))
						{
							for (FIter Q5(Send(Send(Do(F_all, {V(A.item_)}), A.slice_, {FVal(0.), FVal(4.)}), A.map_, {Fn(F_fn_1900, E4150)})); Q5.Next();)
							{
								FEnvPtr E4156 = NewEnv(E4150, 2);
								const FVal Q6 = AsList(Q5.Value);
								E4156->V[0] = ItemAt(Q6, 0);
								E4156->V[1] = ItemAt(Q6, 1);
								{
									Send(E4136->V[11], A.push_, {Obj({{A.s_, E4142->V[0]}, {A.label_, Cat({(T10 = E4150->V[0], IsNil(T10) ? FVal() : Get(T10, A.title_)), V(K[456]), (T11 = Do(F_rec, {V(A.item_), E4156->V[0]}), IsNil(T11) ? FVal() : Get(T11, A.title_))})}, {A.act_, Fn(F_act_134, E4156)}})});
								}
							}
						}
						else
						{
							Send(E4136->V[11], A.push_, {Obj({{A.s_, E4142->V[0]}, {A.label_, Cat({(T12 = E4150->V[0], IsNil(T12) ? FVal() : Get(T12, A.title_)), (Truthy(Get(E4149->V[0], A.subject_)) ? (Add(V(K[1465]), Do(F_subjectName, {E4150->V[0], Get(E4149->V[0], A.subject_)}))) : V(K[5]))})}, {A.amount_, FVal(true)}, {A.act_, Fn(F_act_135, E4150)}})});
							for (FIter Q7(Entries((T13 = Get(E4149->V[0], A.filter_), Truthy(T13) ? T13 : NewObj()))); Q7.Next();)
							{
								FEnvPtr E4160 = NewEnv(E4150, 2);
								const FVal Q8 = AsList(Q7.Value);
								E4160->V[0] = ItemAt(Q8, 0);
								E4160->V[1] = ItemAt(Q8, 1);
								{
									Send(E4136->V[11], A.push_, {Obj({{A.s_, E4142->V[0]}, {A.bad_, FVal(true)}, {A.label_, Cat({V(K[4457]), ((Same(E4160->V[1], FVal(true))) ? (Add(V(K[4458]), Do(F_words, {E4160->V[0]}))) : (Add(Do(F_words, {E4160->V[0]}), V(K[4459]))))})}, {A.act_, Fn(F_act_136, E4160)}})});
								}
							}
							if ((Truthy(Get(E4149->V[0], A.subject_)) && Is((T14 = E4150->V[0], IsNil(T14) ? FVal() : Get(T14, A.subject_)), A.place_)))
							{
								Send(E4136->V[11], A.push_, {Obj({{A.s_, E4142->V[0]}, {A.bad_, FVal(true)}, {A.label_, V(K[4461])}, {A.act_, Fn(F_act_137, E4150)}})});
							}
						}
					}
				}
			}
		}
	}
	E4136->V[12] = Fn(F_start_6, E4136);
	E4136->V[13] = Fn(F_forget_1, E4136);
	return Do(F_html, {Tpl(829), Send(Send(Do(F_people, {E4136->V[2]}), A.slice_, {FVal(0.), FVal(6.)}), A.map_, {Fn(F_fn_1904, E4136)}), (Truthy(E4136->V[3]) ? Do(F_html, {Tpl(831), E4136->V[13], Do(F_icon, {V(A.refresh_)})}) : E4136->V[3]), (((!Truthy(E4136->V[3]) || Is(Get(E4136->V[3], A.status_), A.failed_)) || Is(Get(E4136->V[3], A.status_), A.done_)) ? Do(F_html, {Tpl(832), Fn(F_fn_1906, E4136), Do(F_icon, {V(A.flag_)}), (Truthy(E4136->V[3]) ? V(K[4472]) : (Truthy(E4136->V[8]) ? (T16 = (T15 = Do(F_rec, {V(A.event_), Get(E4136->V[8], A.event_)}), IsNil(T15) ? FVal() : Get(T15, A.title_)), Add(T16, (Truthy(Get(E4136->V[8], A.subject_)) ? (Add(V(K[2436]), Do(F_placeName, {Get(E4136->V[8], A.subject_)}))) : V(K[5])))) : V(K[4473])))}) : (Is(Get(E4136->V[3], A.status_), A.ready_) ? Do(F_html, {Tpl(833), Fn(F_fn_1907, E4136), Do(F_icon, {V(A.gift_)})}) : Null)), (Truthy(LenN(E4136->V[11])) ? Do(F_html, {Tpl(834), Send(Do(F_uniq, {Send(E4136->V[11], A.map_, {Fn(F_fn_1908, E4136)})}), A.map_, {Fn(F_fn_1909, E4136)}), (T17 = Get(E4136->V[1], A.seconds_), Truthy(T17) ? Do(F_html, {Tpl(838), Fn(F_fn_1914, E4136), Do(F_icon, {V(A.clock_)}), Do(F_timeText, {Get(E4136->V[1], A.seconds_)})}) : T17)}) : Null), (Truthy(LenN(E4136->V[7])) ? Send(E4136->V[7], A.map_, {Fn(F_fn_1916, E4136)}) : Do(F_html, {Tpl(842), (Truthy(E4136->V[3]) ? V(K[4497]) : V(K[4498]))}))});
}

/* line 4913 */
static FVal F_fn_1923(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	const FVal& k_ = C[1];
	return ((Same(k_, P1->V[0])) ? FObjB().Spread(q_).Set(A.allocation_, P0->V[0]).End() : q_);
}

/* line 4913 */
static FVal F_fn_1922(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4187 = NewEnv(P0, 1);
	E4187->V[0] = C[0];
	return Call(P1->V[1], {Send(P1->V[0], A.map_, {Fn(F_fn_1923, E4187)})});
}

/* line 4913 */
static FVal F_fn_1924(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& __ = C[0];
	const FVal& k_ = C[1];
	return FVal((!Same(k_, P0->V[0])));
}

/* act, line 4913 */
static FVal F_act_138(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[1], {Send(P1->V[0], A.filter_, {Fn(F_fn_1924, P0)})});
}

/* line 4913 */
static FVal F_fn_1926(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	const FVal& k_ = C[1];
	return ((Same(k_, P1->V[0])) ? FObjB().Spread(q_).Set(A.actions_, P0->V[0]).End() : q_);
}

/* line 4913 */
static FVal F_fn_1925(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4191 = NewEnv(P0, 1);
	E4191->V[0] = C[0];
	return Call(P1->V[1], {Send(P1->V[0], A.map_, {Fn(F_fn_1926, E4191)})});
}

/* line 4913 */
static FVal F_fn_1921(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E4186 = NewEnv(P0, 1);
	const FVal& r_ = C[0];
	E4186->V[0] = C[1];
	return Do(F_html, {Tpl(844), Get(r_, A.id_), P->Pick_, (T1 = Get(r_, A.allocation_), Truthy(T1) ? T1 : V(A.holder_)), P->ALLOC_, Fn(F_fn_1922, E4186), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2420])}, {A.tip_, V(A.Remove_)}, {A.act_, Fn(F_act_138, E4186)}})}), P->PlanEdit_, (T2 = Get(r_, A.actions_), Truthy(T2) ? T2 : NewArr()), Fn(F_fn_1925, E4186)});
}

/* line 4913 */
static FVal F_fn_1928(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& r_ = C[0];
	return FVal((Same(Get(r_, A.id_), (Add(V(A.reward__), P0->V[0])))));
}

/* line 4913 */
static FVal F_fn_1927(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4193 = NewEnv(P0, 1);
	E4193->V[0] = FVal(1.);
	while (Truthy(Send(P0->V[0], A.some_, {Fn(F_fn_1928, E4193)})))
	{
		Step(E4193->V[0], 1, false);
	}
	Call(P0->V[1], {FArrB().Spread(P0->V[0]).Add(Obj({{A.id_, (Add(V(A.reward__), E4193->V[0]))}, {A.allocation_, V(A.holder_)}, {A.actions_, Arr({Obj({{A.do_, V(A.item_give_)}, {A.item_, Do(F_money, {})}, {A.count_, FVal(10.)}})})}})).End()});
	return FVal();
}

/* Rewards, line 4913 */
FVal F_Rewards(const FCall& C)
{
	FEnvPtr E4185 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	E4185->V[0] = Get(Q1, A.list_);
	if (IsUndef(E4185->V[0])) E4185->V[0] = NewArr();
	E4185->V[1] = Get(Q1, A.set_);
	FVal x_ = Get(Q1, A.x_);
	return Do(F_html, {Tpl(843), Send(E4185->V[0], A.map_, {Fn(F_fn_1921, E4185)}), Fn(F_fn_1927, E4185), Do(F_icon, {V(A.plus_), V(A.s_)})});
}

/* line 4914 */
static FVal F_fn_1929(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Call(P0->V[1], {FObjB().Spread(P0->V[0]).Set(A.event_, v_).Set(A.subject_, FVal()).Set(A.filter_, FVal()).End()});
}

/* line 4914 */
static FVal F_fn_1930(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Call(P0->V[1], {FObjB().Spread(P0->V[0]).Set(A.subject_, (Truthy(v_) ? v_ : FVal())).End()});
}

/* line 4914 */
static FVal F_fn_1932(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[1], {FObjB().Spread(P1->V[0]).Set(A.filter_, FObjB().Spread(Get(P1->V[0], A.filter_)).SetAt(P0->V[0], (Is(GetAt(Get(P1->V[2], A.data_), P0->V[0]), K[4508]) ? FVal(true) : (Is(GetAt(Get(P1->V[2], A.data_), P0->V[0]), A.number_) ? Obj({{A.at_least_, FVal(1.)}}) : V(A.blade_)))).End()).End()});
}

/* line 4914 */
static FVal F_fn_1933(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	return Call(P1->V[1], {FObjB().Spread(P1->V[0]).Set(A.filter_, FObjB().Spread(Get(P1->V[0], A.filter_)).SetAt(P0->V[0], x_).End()).End()});
}

/* line 4914 */
static FVal F_fn_1934(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	return Call(P1->V[1], {FObjB().Spread(P1->V[0]).Set(A.filter_, FObjB().Spread(Get(P1->V[0], A.filter_)).SetAt(P0->V[0], Obj({{A.at_least_, x_}})).End()).End()});
}

/* line 4914 */
static FVal F_fn_1935(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	return Call(P1->V[1], {FObjB().Spread(P1->V[0]).Set(A.filter_, FObjB().Spread(Get(P1->V[0], A.filter_)).SetAt(P0->V[0], x_).End()).End()});
}

/* act, line 4914 */
static FVal F_act_139(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal f_ = FObjB().Spread(Get(P1->V[0], A.filter_)).End();
	(Del(f_, P0->V[0]));
	Call(P1->V[1], {FObjB().Spread(P1->V[0]).Set(A.filter_, (Truthy(LenN(Keys(f_))) ? f_ : FVal())).End()});
	return FVal();
}

/* line 4914 */
static FVal F_fn_1931(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4198 = NewEnv(P0, 1);
	E4198->V[0] = C[0];
	FVal v_ = (T1 = Get(P0->V[0], A.filter_), IsNil(T1) ? FVal() : GetAt(T1, E4198->V[0]));
	return Do(F_html, {Tpl(847), P->Field_, E4198->V[0], Do(F_title, {E4198->V[0]}), (IsUndef(v_) ? Do(F_html, {Tpl(848), Fn(F_fn_1932, E4198)}) : Do(F_html, {Tpl(849), (IsType(v_, A.boolean_) ? Do(F_html, {Tpl(850), P->Seg_, v_, Fn(F_fn_1933, E4198), Arr({Arr({FVal(true), V(A.Yes_)}), Arr({FVal(false), V(A.No_)})})}) : (Truthy(Do(F_isObj, {v_})) ? Do(F_html, {Tpl(851), P->Num_, Get(v_, A.at_least_), Fn(F_fn_1934, E4198)}) : Do(F_html, {Tpl(852), P->Text_, v_, Fn(F_fn_1935, E4198)}))), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2420])}, {A.tip_, V(A.Any_)}, {A.act_, Fn(F_act_139, E4198)}})})})), P->Field_});
}

/* EventPick, line 4914 */
FVal F_EventPick(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E4195 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E4195->V[0] = Get(Q1, A.a_);
	E4195->V[1] = Get(Q1, A.set_);
	FVal optional_ = Get(Q1, A.optional_);
	E4195->V[2] = Do(F_rec, {V(A.event_), Get(E4195->V[0], A.event_)});
	FVal subs_ = Do(F_subjectList, {E4195->V[2]});
	return Do(F_html, {Tpl(845), P->Field_, P->Ref_, Get(E4195->V[0], A.event_), optional_, Fn(F_fn_1929, E4195), P->Field_, (Truthy(LenN(subs_)) ? Do(F_html, {Tpl(846), P->Field_, (T1 = GetAt(Obj({{A.place_, V(A.Place_)}, {A.owner_, V(A.Who_)}, {A.person_, V(A.With_)}}), Get(E4195->V[2], A.subject_)), Truthy(T1) ? T1 : Do(F_title, {Get(E4195->V[2], A.subject_)})), P->Pick_, (T2 = Get(E4195->V[0], A.subject_), Truthy(T2) ? T2 : V(K[5])), FArrB().Add(Arr({V(K[5]), V(A.Any_)})).Spread(subs_).End(), Fn(F_fn_1930, E4195), P->Field_}) : Null), Send(Keys((T4 = (T3 = E4195->V[2], IsNil(T3) ? FVal() : Get(T3, A.data_)), Truthy(T4) ? T4 : NewObj())), A.map_, {Fn(F_fn_1931, E4195)})});
}

/* line 4916 */
static FVal F_fn_1936(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), Get(P0->V[2], A.pick_))));
}

/* line 4917 */
static FVal F_fn_1937(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setArt, {P0->V[0], P0->V[1], v_});
}

/* line 4917 */
static FVal F_fn_1939(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.desk_), A.shelf_, P0->V[0]);
	return FVal();
}

/* line 4917 */
static FVal F_fn_1938(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4207 = NewEnv(P0, 1);
	E4207->V[0] = C[0];
	return Do(F_change, {P0->V[0], P0->V[1], V(K[3311]), Fn(F_fn_1939, E4207), (Add(P0->V[1], V(A.shelf_)))});
}

/* line 4918 */
static FVal F_fn_1940(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& d_ = C[0];
	const FVal& v_ = C[1];
	if (Is(v_, A.group_))
	{
		(T1 = d_, T2 = Get(T1, A.group_), IsNil(T2) ? Put(T1, A.group_, (T3 = GetAt(Do(F_all, {V(A.group_)}), FVal(0.)), IsNil(T3) ? FVal() : Get(T3, A.id_))) : T2);
	}
	else
	{
		(Del(d_, A.group_));
	}
	return FVal();
}

/* line 4918 */
static FVal F_fn_1941(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.begins_), (Truthy(v_) ? Arr({Do(F_fit, {Obj({{A.event_, V(K[5])}})})}) : NewArr()), V(K[4534])});
}

/* line 4918 */
static FVal F_fn_1944(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(Get(d_, A.begins_), P1->V[0], P0->V[0]);
	return FVal();
}

/* line 4918 */
static FVal F_fn_1943(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4212 = NewEnv(P0, 1);
	E4212->V[0] = C[0];
	return Do(F_change, {P1->V[0], P1->V[1], V(K[4534]), Fn(F_fn_1944, E4212)});
}

/* line 4918 */
static FVal F_fn_1942(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4211 = NewEnv(P0, 1);
	const FVal& b_ = C[0];
	E4211->V[0] = C[1];
	return Do(F_html, {Tpl(856), P->EventPick_, E4211->V[0], b_, Fn(F_fn_1943, E4211)});
}

/* line 4918 */
static FVal F_fn_1945(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.start_when_), v_, V(K[4535])});
}

/* line 4919 */
static FVal F_fn_1946(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.rewards_), v_, V(K[4536])});
}

/* line 4920 */
static FVal F_fn_1947(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.fail_when_), v_, V(K[4541])});
}

/* line 4922 */
static FVal F_fn_1948(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	return Call(P0->V[0], {GetAt(Get(d_, A.steps_), P1->V[3]), d_});
}

/* up, line 4922 */
static FVal F_up_10(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4217 = NewEnv(P0, 1);
	const FVal& l_ = C[0];
	E4217->V[0] = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {P0->V[0], P0->V[1], l_, Fn(F_fn_1948, E4217), (Truthy(m_) ? (Add((Add(P0->V[1], Get(P0->V[4], A.id_))), m_)) : m_)});
}

/* line 4922 */
static FVal F_fn_1949(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal((!Same(Get(k_, A.id_), Get(P0->V[4], A.id_))));
}

/* act, line 4923 */
static FVal F_act_140(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.quest_), P0->V[1], Obj({{A.pick_, Null}})});
}

/* line 4924 */
static FVal F_fn_1951(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	for (FIter Q1(Arr({V(A.event_), V(A.subject_), V(A.filter_), V(A.also_), V(A.counts_), V(A.count_key_), V(A.in_order_), V(A.done_when_), V(A.when_over_)})); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			(Del(d_, k_));
		}
	}
	if (Is(P0->V[0], A.event_))
	{
		AssignAll({d_, Do(F_fit, {Obj({{A.event_, V(K[5])}, {A.subject_, V(K[5])}})})});
		Put(d_, A.target_, FVal(1.));
	}
	if (Is(P0->V[0], A.when_))
	{
		Put(d_, A.done_when_, Obj({{A.ask_, V(A.item_count_)}, {A.item_, Do(F_money, {})}, {A.at_least_, FVal(10.)}}));
	}
	if (Is(P0->V[0], A.hold_))
	{
		Put(d_, A.when_over_, V(A.done_));
		Put(d_, A.seconds_, FVal(60.));
	}
	return FVal();
}

/* line 4924 */
static FVal F_fn_1950(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4221 = NewEnv(P0, 1);
	E4221->V[0] = C[0];
	return Call(P0->V[5], {V(K[4561]), Fn(F_fn_1951, E4221)});
}

/* line 4925 */
static FVal F_fn_1953(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	for (FIter Q1(Arr({V(A.event_), V(A.subject_), V(A.filter_)})); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			if (IsUndef(GetAt(P0->V[0], k_)))
			{
				(Del(d_, k_));
			}
			else
			{
				Put(d_, k_, GetAt(P0->V[0], k_));
			}
		}
	}
	return FVal();
}

/* line 4925 */
static FVal F_fn_1952(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4226 = NewEnv(P0, 1);
	E4226->V[0] = C[0];
	return Call(P0->V[5], {V(K[4569]), Fn(F_fn_1953, E4226)});
}

/* line 4925 */
static FVal F_fn_1955(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.also_), A.splice_, {P0->V[0], FVal(1.)});
	if (!Truthy(LenN(Get(d_, A.also_))))
	{
		(Del(d_, A.also_));
	}
	return FVal();
}

/* act, line 4925 */
static FVal F_act_141(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {V(K[4571]), Fn(F_fn_1955, P0)});
}

/* line 4925 */
static FVal F_fn_1957(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.also_), Put(T1, P1->V[0], JsonParse(JsonText(P0->V[0]))));
	return FVal();
}

/* line 4925 */
static FVal F_fn_1956(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4232 = NewEnv(P0, 1);
	E4232->V[0] = C[0];
	return Call(P1->V[5], {V(K[4572]), Fn(F_fn_1957, E4232)});
}

/* line 4925 */
static FVal F_fn_1954(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4229 = NewEnv(P0, 1);
	const FVal& a_ = C[0];
	E4229->V[0] = C[1];
	return Do(F_html, {Tpl(861), E4229->V[0], Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2420])}, {A.tip_, V(A.Remove_)}, {A.act_, Fn(F_act_141, E4229)}})}), P->EventPick_, a_, Fn(F_fn_1956, E4229)});
}

/* line 4925 */
static FVal F_fn_1959(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& d_ = C[0];
	(T3 = (T1 = d_, T2 = Get(T1, A.also_), Truthy(T2) ? T2 : Put(T1, A.also_, NewArr())), Send(T3, A.push_, {Obj({{A.event_, Do(F_like, {V(A.event_)})}})}));
	return FVal();
}

/* line 4925 */
static FVal F_fn_1958(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[5], {V(K[4573]), Fn(F_fn_1959, P0)});
}

/* line 4926 */
static FVal F_fn_1960(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7;
	const FVal& d_ = C[0];
	const FVal& v_ = C[1];
	FVal q_ = GetAt(Get(d_, A.steps_), P0->V[3]);
	FVal keys_ = Keys((T2 = (T1 = P0->V[6], IsNil(T1) ? FVal() : Get(T1, A.data_)), Truthy(T2) ? T2 : NewObj()));
	if (Truthy(Send(Arr({V(A.different_), V(A.sum_), V(A.in_order_)}), A.includes_, {v_})))
	{
		(T3 = q_, T4 = Get(T3, A.count_key_), IsNil(T4) ? Put(T3, A.count_key_, (T5 = GetAt(keys_, 0.), Truthy(T5) ? T5 : V(A.kind_))) : T4);
	}
	else
	{
		(Del(q_, A.count_key_));
	}
	if (Is(v_, A.in_order_))
	{
		(T6 = q_, T7 = Get(T6, A.in_order_), IsNil(T7) ? Put(T6, A.in_order_, Arr({V(A.low_), V(A.high_)})) : T7);
	}
	else
	{
		(Del(q_, A.in_order_));
		(Del(q_, A.if_wrong_));
	}
	return FVal();
}

/* line 4926 */
static FVal F_fn_1961(const FCall& C)
{
	const FVal& k_ = C[0];
	return Arr({k_, Do(F_title, {k_})});
}

/* line 4927 */
static FVal F_fn_1964(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.in_order_), Put(T1, P1->V[0], (T2 = Do(F_slug, {Get(Get(P0->V[0], A.target_), A.value_)}), Truthy(T2) ? T2 : V(A.x_))));
	return FVal();
}

/* line 4927 */
static FVal F_fn_1963(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4240 = NewEnv(P0, 1);
	E4240->V[0] = C[0];
	return Call(P1->V[5], {V(K[4591]), Fn(F_fn_1964, E4240), (Add(V(A.o_), P0->V[0]))});
}

/* line 4927 */
static FVal F_fn_1966(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.in_order_), A.splice_, {P0->V[0], FVal(1.)});
	return FVal();
}

/* line 4927 */
static FVal F_fn_1965(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {V(K[4591]), Fn(F_fn_1966, P0)});
}

/* line 4927 */
static FVal F_fn_1962(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4239 = NewEnv(P0, 1);
	const FVal& k_ = C[0];
	E4239->V[0] = C[1];
	return Do(F_html, {Tpl(864), E4239->V[0], (Add(E4239->V[0], FVal(1.))), Obj({{A.width_, (Add(FVal((LenN(k_) + 2.)), V(A.ch_)))}, {A.color_, V(K[3903])}}), k_, (Add(V(K[4559]), (Add(E4239->V[0], FVal(1.))))), Fn(F_fn_1963, E4239), Fn(F_fn_1965, E4239), Do(F_icon, {V(A.x_), V(A.s_)})});
}

/* line 4927 */
static FVal F_fn_1968(const FCall& C)
{
	FVal T1;
	const FVal& d_ = C[0];
	Send(Get(d_, A.in_order_), A.push_, {(T1 = GetAt(Get(d_, A.in_order_), 0.), Truthy(T1) ? T1 : V(A.low_))});
	return FVal();
}

/* line 4927 */
static FVal F_fn_1967(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[5], {V(K[4591]), Fn(F_fn_1968, P0)});
}

/* line 4929 */
static FVal F_fn_1970(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.done_when_, (Truthy(P0->V[0]) ? P0->V[0] : Obj({{A.ask_, V(A.item_count_)}, {A.item_, Do(F_money, {})}, {A.at_least_, FVal(1.)}})));
	return FVal();
}

/* line 4929 */
static FVal F_fn_1969(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4246 = NewEnv(P0, 1);
	E4246->V[0] = C[0];
	return Call(P0->V[5], {V(K[4602]), Fn(F_fn_1970, E4246), V(A.dw_)});
}

/* line 4929 */
static FVal F_fn_1972(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	if (Truthy(P0->V[0]))
	{
		Put(d_, A.fail_when_, P0->V[0]);
	}
	else
	{
		(Del(d_, A.fail_when_));
	}
	return FVal();
}

/* line 4929 */
static FVal F_fn_1971(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4248 = NewEnv(P0, 1);
	E4248->V[0] = C[0];
	return Call(P0->V[5], {V(K[4541]), Fn(F_fn_1972, E4248)});
}

/* line 4930 */
static FVal F_fn_1976(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return FVal((!Same(n_, Get(P0->V[0], A.id_))));
}

/* line 4930 */
static FVal F_fn_1975(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& d_ = C[0];
	Put(d_, A.needs_, (Truthy(P0->V[1]) ? Send(Get(d_, A.needs_), A.filter_, {Fn(F_fn_1976, P0)}) : FArrB().Spread((T1 = Get(d_, A.needs_), Truthy(T1) ? T1 : NewArr())).Add(Get(P0->V[0], A.id_)).End()));
	if (!Truthy(LenN(Get(d_, A.needs_))))
	{
		(Del(d_, A.needs_));
	}
	if ((Gt(Get(d_, A.needs_count_), LenN((T2 = Get(d_, A.needs_), Truthy(T2) ? T2 : NewArr())))))
	{
		(Del(d_, A.needs_count_));
	}
	return FVal();
}

/* line 4930 */
static FVal F_fn_1974(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {V(K[4608]), Fn(F_fn_1975, P0)});
}

/* line 4930 */
static FVal F_fn_1973(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4250 = NewEnv(P0, 2);
	E4250->V[0] = C[0];
	E4250->V[1] = Send((T1 = Get(P0->V[4], A.needs_), Truthy(T1) ? T1 : NewArr()), A.includes_, {Get(E4250->V[0], A.id_)});
	return Do(F_html, {Tpl(869), Get(E4250->V[0], A.id_), Do(F_cx, {V(A.outrow_), (Truthy(E4250->V[1]) ? V(A.pickd_) : E4250->V[1])}), ToText(E4250->V[1]), Fn(F_fn_1974, E4250), Do(F_icon, {(Truthy(E4250->V[1]) ? V(A.check_) : V(A.plus_)), V(A.s_)}), Get(E4250->V[0], A.title_)});
}

/* line 4931 */
static FVal F_fn_1980(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return FVal((!Same(n_, Get(P0->V[0], A.id_))));
}

/* line 4931 */
static FVal F_fn_1979(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	Put(d_, A.closes_, (Truthy(P0->V[1]) ? Send(Get(d_, A.closes_), A.filter_, {Fn(F_fn_1980, P0)}) : FArrB().Spread((T1 = Get(d_, A.closes_), Truthy(T1) ? T1 : NewArr())).Add(Get(P0->V[0], A.id_)).End()));
	if (!Truthy(LenN(Get(d_, A.closes_))))
	{
		(Del(d_, A.closes_));
	}
	return FVal();
}

/* line 4931 */
static FVal F_fn_1978(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {V(K[4614]), Fn(F_fn_1979, P0)});
}

/* line 4931 */
static FVal F_fn_1977(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4254 = NewEnv(P0, 2);
	E4254->V[0] = C[0];
	E4254->V[1] = Send((T1 = Get(P0->V[4], A.closes_), Truthy(T1) ? T1 : NewArr()), A.includes_, {Get(E4254->V[0], A.id_)});
	return Do(F_html, {Tpl(873), Get(E4254->V[0], A.id_), Do(F_cx, {V(A.outrow_), (Truthy(E4254->V[1]) ? V(A.pickd_) : E4254->V[1])}), Fn(F_fn_1978, E4254), Do(F_icon, {(Truthy(E4254->V[1]) ? V(A.x_) : V(A.plus_)), V(A.s_)}), Get(E4254->V[0], A.title_)});
}

/* line 4933 */
static FVal F_fn_1982(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	if (Truthy(LenN(P0->V[0])))
	{
		Put(d_, A.rewards_, P0->V[0]);
	}
	else
	{
		(Del(d_, A.rewards_));
	}
	return FVal();
}

/* line 4933 */
static FVal F_fn_1981(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4258 = NewEnv(P0, 1);
	E4258->V[0] = C[0];
	return Call(P0->V[5], {V(K[4536]), Fn(F_fn_1982, E4258)});
}

/* line 4934 */
static FVal F_fn_1983(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(P->QuestStage_, A.drop_, {Get(P0->V[4], A.id_)});
}

/* QuestInspect, line 4915 */
FVal F_QuestInspect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13;
	FEnvPtr E4204 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E4204->V[0] = Get(Q1, A.kind_);
	E4204->V[1] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	E4204->V[2] = Do(F_questUi, {E4204->V[1]});
	E4204->V[3] = Send(Get(r_, A.steps_), A.findIndex_, {Fn(F_fn_1936, E4204)});
	E4204->V[4] = GetAt(Get(r_, A.steps_), E4204->V[3]);
	FVal p_ = (Add(V(K[1800]), E4204->V[3]));
	FVal x_ = Obj({{A.w_, Get(P->S_, A.world_)}, {A.who_, Get(Get(P->S_, A.world_), A.who_)}});
	if (!Truthy(E4204->V[4]))
	{
		return Do(F_html, {Tpl(853), P->InspHead_, Do(F_html, {Tpl(854), P->RecArt_, r_, FVal(26.)}), Get(r_, A.title_), Send(Get(P->KINDS_, A.quest_), A.line_, {r_}), P->Section_, P->TextF_, E4204->V[0], E4204->V[1], FVal(2.), P->Field_, P->ArtPick_, E4204->V[0], r_, Fn(F_fn_1937, E4204), P->Field_, P->Field_, P->Text_, (T2 = (T1 = Get(r_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.shelf_)), Truthy(T2) ? T2 : V(K[5])), Fn(F_fn_1938, E4204), P->Field_, P->Section_, P->Section_, P->PickF_, E4204->V[0], E4204->V[1], Arr({Arr({V(A.player_), V(K[4528]), V(K[5]), V(A.user_)}), Arr({V(A.party_), V(K[4529]), V(K[4530]), V(A.users_)}), Arr({V(A.group_), V(K[4531]), V(K[4532]), V(A.flag_)})}), Fn(F_fn_1940, E4204), (Is(Get(r_, A.holder_), A.group_) ? Do(F_html, {Tpl(855), P->RefF_, E4204->V[0], E4204->V[1]}) : FVal(false)), P->Switch_, FVal(!!Truthy(LenN((T3 = Get(r_, A.begins_), Truthy(T3) ? T3 : NewArr())))), Fn(F_fn_1941, E4204), Send((T4 = Get(r_, A.begins_), Truthy(T4) ? T4 : NewArr()), A.map_, {Fn(F_fn_1942, E4204)}), P->CondEdit_, Get(r_, A.start_when_), x_, Fn(F_fn_1945, E4204), P->Section_, P->Section_, (T6 = FVal(LenN((T5 = Get(r_, A.rewards_), Truthy(T5) ? T5 : NewArr()))), Truthy(T6) ? T6 : Null), P->Rewards_, Get(r_, A.rewards_), Fn(F_fn_1946, E4204), P->Section_, P->Section_, P->PickF_, E4204->V[0], E4204->V[1], Arr({Arr({V(A.by_itself_), V(K[4537]), V(K[4538])}), Arr({V(A.claimed_), V(K[4539]), V(K[4540])})}), P->NumF_, E4204->V[0], E4204->V[1], FVal(1.), P->NumF_, E4204->V[0], E4204->V[1], FVal(1.), P->SwitchF_, E4204->V[0], E4204->V[1], FVal(true), P->CondEdit_, Get(r_, A.fail_when_), x_, Fn(F_fn_1947, E4204), P->Section_, P->Section_, FVal(Is(Get(r_, A.repeats_), A.never_)), P->PickF_, E4204->V[0], E4204->V[1], Arr({Arr({V(A.never_), V(A.Never_)}), Arr({V(A.after_failure_), V(K[4542])}), Arr({V(A.always_), V(A.Always_)})}), (!Is(Get(r_, A.repeats_), A.never_) ? Do(F_html, {Tpl(857), P->NumF_, E4204->V[0], E4204->V[1], FVal(0.), P->PickF_, E4204->V[0], E4204->V[1], Arr({Arr({V(A.end_), V(K[4545])}), Arr({V(A.clock_), V(K[4546])}), Arr({V(A.day_), V(K[4547])})})}) : FVal(false)), P->Section_, P->UsesSect_, E4204->V[0], E4204->V[1]});
	}
	FVal w_ = Do(F_stepWay, {E4204->V[4]});
	E4204->V[5] = Fn(F_up_10, E4204);
	E4204->V[6] = Do(F_rec, {V(A.event_), Get(E4204->V[4], A.event_)});
	FVal others_ = Send(Get(r_, A.steps_), A.filter_, {Fn(F_fn_1949, E4204)});
	return Do(F_html, {Tpl(858), P->InspHead_, Do(F_html, {Tpl(859), Do(F_icon, {(Is(w_, A.hold_) ? V(A.clock_) : (Is(w_, A.when_) ? V(A.scale_) : V(A.flag_)))})}), Get(E4204->V[4], A.title_), Cat({V(K[4559]), (Add(E4204->V[3], FVal(1.))), V(K[1542]), FVal(LenN(Get(r_, A.steps_)))}), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[4560])}, {A.act_, Fn(F_act_140, E4204)}})}), P->Section_, P->Seg_, w_, Fn(F_fn_1950, E4204), Arr({Arr({V(A.event_), V(K[4562])}), Arr({V(A.when_), V(K[4563])}), Arr({V(A.hold_), V(K[4564])})}), (Is(w_, A.event_) ? Do(F_html, {Tpl(860), P->EventPick_, E4204->V[4], Fn(F_fn_1952, E4204), Send((T7 = Get(E4204->V[4], A.also_), Truthy(T7) ? T7 : NewArr()), A.map_, {Fn(F_fn_1954, E4204)}), Fn(F_fn_1958, E4204), Do(F_icon, {V(A.plus_), V(A.s_)}), P->PickF_, E4204->V[0], E4204->V[1], (Add(p_, V(K[4574]))), Arr({Arr({V(A.amounts_), V(A.Amounts_), V(K[4575])}), Arr({V(A.events_), V(A.Times_), V(K[4576])}), Arr({V(A.different_), V(K[4577]), V(K[4578])}), Arr({V(A.sum_), V(K[4579]), V(K[4580])}), Arr({V(A.in_order_), V(K[4581]), V(K[4582])})}), Fn(F_fn_1960, E4204), (!IsUndef(Get(E4204->V[4], A.count_key_)) ? Do(F_html, {Tpl(862), P->PickF_, E4204->V[0], E4204->V[1], (Add(p_, V(K[1818]))), Send(Do(F_uniq, {FArrB().Spread(Keys((T9 = (T8 = E4204->V[6], IsNil(T8) ? FVal() : Get(T8, A.data_)), Truthy(T9) ? T9 : NewObj()))).Add(Get(E4204->V[4], A.count_key_)).End()}), A.map_, {Fn(F_fn_1961, E4204)})}) : FVal(false)), (Is(Get(E4204->V[4], A.counts_), A.in_order_) ? Do(F_html, {Tpl(863), P->Field_, Send(Get(E4204->V[4], A.in_order_), A.map_, {Fn(F_fn_1962, E4204)}), Fn(F_fn_1967, E4204), Do(F_icon, {V(A.plus_), V(A.s_)}), P->Field_, P->PickF_, E4204->V[0], E4204->V[1], (Add(p_, V(K[4592]))), Arr({Arr({V(A.restart_), V(K[4593])}), Arr({V(A.ignore_), V(K[4594])}), Arr({V(A.fail_), V(K[4595])})})}) : Do(F_html, {Tpl(865), P->NumF_, E4204->V[0], E4204->V[1], (Add(p_, V(K[4597]))), FVal(1.), FVal(!Is(Get(E4204->V[4], A.counts_), A.sum_)), FVal(1.)})), P->PickF_, E4204->V[0], E4204->V[1], (Add(p_, V(K[4598]))), Arr({Arr({V(A.start_), V(K[4599])}), Arr({V(A.always_), V(K[4600]), V(K[4601])})})}) : FVal(false)), (Is(w_, A.when_) ? Do(F_html, {Tpl(866), P->CondEdit_, Get(E4204->V[4], A.done_when_), x_, Fn(F_fn_1969, E4204)}) : FVal(false)), (Is(w_, A.hold_) ? Do(F_html, {Tpl(867), P->NumF_, E4204->V[0], E4204->V[1], (Add(p_, V(K[1647]))), FVal(1.), FVal(60.), P->CondEdit_, Get(E4204->V[4], A.fail_when_), x_, Fn(F_fn_1971, E4204)}) : FVal(false)), P->Section_, P->Section_, (Truthy(LenN(others_)) ? Do(F_html, {Tpl(868), Send(others_, A.map_, {Fn(F_fn_1973, E4204)}), ((LenN((T10 = Get(E4204->V[4], A.needs_), Truthy(T10) ? T10 : NewArr())) > 1.) ? Do(F_html, {Tpl(870), P->NumF_, E4204->V[0], E4204->V[1], (Add(p_, V(K[4611]))), FVal(1.), FVal(LenN(Get(E4204->V[4], A.needs_)))}) : FVal(false))}) : Do(F_html, {Tpl(871)})), P->Section_, (Truthy(LenN(others_)) ? Do(F_html, {Tpl(872), P->Section_, FVal(!Truthy(LenN((T11 = Get(E4204->V[4], A.closes_), Truthy(T11) ? T11 : NewArr())))), Send(others_, A.map_, {Fn(F_fn_1977, E4204)}), P->Section_}) : Null), P->Section_, P->SwitchF_, E4204->V[0], E4204->V[1], (Add(p_, V(K[4615]))), P->SwitchF_, E4204->V[0], E4204->V[1], (Add(p_, V(K[4616]))), (!Is(w_, A.hold_) ? Do(F_html, {Tpl(874), P->NumF_, E4204->V[0], E4204->V[1], (Add(p_, V(K[1647]))), FVal(1.), (T12 = Get(E4204->V[4], A.seconds_), Truthy(T12) ? Do(F_html, {Tpl(875), P->PickF_, E4204->V[0], E4204->V[1], (Add(p_, V(K[4620]))), Arr({Arr({V(A.fail_), V(K[4595])}), Arr({V(A.skip_), V(K[4621])}), Arr({V(A.restart_), V(K[4622])})})}) : T12)}) : FVal(false)), P->Section_, P->Section_, FVal(!Truthy(LenN((T13 = Get(E4204->V[4], A.rewards_), Truthy(T13) ? T13 : NewArr())))), P->Rewards_, Get(E4204->V[4], A.rewards_), Fn(F_fn_1981, E4204), P->Section_, Fn(F_fn_1983, E4204), Do(F_icon, {V(A.trash_)})});
}

/* questUi, line 4870 */
FVal F_questUi(const FCall& C)
{
	const FVal& id_ = C[0];
	return Do(F_uiOf, {V(A.quest_), id_, Obj({{A.pick_, Null}, {A.by_, Null}})});
}

/* line 4871 */
static FVal F_fn_1984(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.quest_), P0->V[0])));
}

/* runOf, line 4871 */
FVal F_runOf(const FCall& C)
{
	FEnvPtr E4055 = NewEnv(nullptr, 1);
	const FVal& w_ = C[0];
	E4055->V[0] = C[1];
	return Send(Send(Values(Get(w_, A.quests_)), A.filter_, {Fn(F_fn_1984, E4055)}), A.pop_, {});
}

/* stepWay, line 4872 */
FVal F_stepWay(const FCall& C)
{
	const FVal& s_ = C[0];
	return (Truthy(Get(s_, A.event_)) ? V(A.event_) : (Is(Get(s_, A.when_over_), A.done_) ? V(A.hold_) : V(A.when_)));
}

/* stepTarget, line 4873 */
FVal F_stepTarget(const FCall& C)
{
	FVal T1, T2;
	const FVal& s_ = C[0];
	return (Is(Get(s_, A.counts_), A.in_order_) ? FVal(LenN((T1 = Get(s_, A.in_order_), Truthy(T1) ? T1 : NewArr()))) : (T2 = Get(s_, A.target_), Truthy(T2) ? T2 : FVal(1.)));
}

/* subjectName, line 4874 */
FVal F_subjectName(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	const FVal& e_ = C[0];
	const FVal& v_ = C[1];
	return ((!Truthy(v_) || Is(v_, K[193])) ? V(A.anywhere_) : (T9 = (T5 = GetAt(Obj({{A.place_, Do(F_placeName, {v_})}, {A.owner_, (T1 = Do(F_rec, {V(A.set_), v_}), IsNil(T1) ? FVal() : Get(T1, A.title_))}, {A.person_, (T3 = (T2 = GetAt(Get(Get(P->S_, A.world_), A.owners_), v_), IsNil(T2) ? FVal() : Get(T2, A.name_)), Truthy(T3) ? T3 : (Truthy(GetAt(P->FACES_, v_)) ? Do(F_title, {v_}) : Null))}}), (T4 = e_, IsNil(T4) ? FVal() : Get(T4, A.subject_))), Truthy(T5) ? T5 : (T7 = GetAt(P->SUBJECT_, (T6 = e_, IsNil(T6) ? FVal() : Get(T6, A.subject_))), Truthy(T7) ? (T8 = Do(F_rec, {GetAt(P->SUBJECT_, Get(e_, A.subject_)), v_}), IsNil(T8) ? FVal() : Get(T8, A.title_)) : T7)), Truthy(T9) ? T9 : Do(F_words, {v_})));
}

/* line 4875 */
static FVal F_fn_1985(const FCall& C)
{
	const FVal& c_ = C[0];
	return Send(c_, A.toUpperCase_, {});
}

/* stepLine, line 4875 */
FVal F_stepLine(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& s_ = C[0];
	FVal e_ = Do(F_rec, {V(A.event_), Get(s_, A.event_)});
	return (Truthy(Get(s_, A.event_)) ? Cat({(T2 = (T1 = e_, IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : Do(F_words, {Get(s_, A.event_)})), (Truthy(Get(s_, A.subject_)) ? (T4 = (Is((T3 = e_, IsNil(T3) ? FVal() : Get(T3, A.subject_)), A.place_) ? V(K[2436]) : V(K[1588])), Add(T4, Do(F_subjectName, {e_, Get(s_, A.subject_)}))) : V(K[5]))}) : (Is(Get(s_, A.when_over_), A.done_) ? Cat({V(K[4623]), Do(F_timeText, {Get(s_, A.seconds_)})}) : Send(Do(F_condText, {Get(s_, A.done_when_)}), A.replace_, {Rx(9), Fn(F_fn_1985, nullptr)})));
}

/* line 4876 */
static FVal F_fn_1986(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return FVal((Same(Get(t_, A.kind_), P0->V[0])));
}

/* line 4876 */
static FVal F_fn_1988(const FCall& C)
{
	const FVal& n_ = C[0];
	return Arr({Get(n_, A.id_), Get(n_, A.title_)});
}

/* line 4876 */
static FVal F_fn_1987(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return Send(Values(Get(t_, A.nodes_)), A.map_, {Fn(F_fn_1988, P0)});
}

/* nodesOf, line 4876 */
FVal F_nodesOf(const FCall& C)
{
	FEnvPtr E4062 = NewEnv(nullptr, 1);
	E4062->V[0] = C[0];
	return Send(Send(Do(F_all, {V(A.track_)}), A.filter_, {Fn(F_fn_1986, E4062)}), A.flatMap_, {Fn(F_fn_1987, E4062)});
}

/* line 4877 */
static FVal F_fn_1989(const FCall& C)
{
	const FVal& s_ = C[0];
	return Arr({Get(s_, A.id_), Get(s_, A.title_)});
}

/* line 4877 */
static FVal F_fn_1990(const FCall& C)
{
	FVal T1;
	const FVal& d_ = C[0];
	return Keys((T1 = Get(d_, A.speakers_), Truthy(T1) ? T1 : NewObj()));
}

/* line 4877 */
static FVal F_fn_1991(const FCall& C)
{
	FVal T1, T2;
	const FVal& f_ = C[0];
	return Arr({f_, (T2 = (T1 = GetAt(Get(Get(P->S_, A.world_), A.owners_), f_), IsNil(T1) ? FVal() : Get(T1, A.name_)), Truthy(T2) ? T2 : Do(F_title, {f_}))});
}

/* line 4877 */
static FVal F_fn_1992(const FCall& C)
{
	const FVal& r_ = C[0];
	return Arr({Get(r_, A.id_), Get(r_, A.title_)});
}

/* subjectList, line 4877 */
FVal F_subjectList(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& e_ = C[0];
	return (T3 = GetAt(Obj({{A.place_, Do(F_placeList, {})}, {A.owner_, Send(Do(F_all, {V(A.set_)}), A.map_, {Fn(F_fn_1989, nullptr)})}, {A.person_, Send(Do(F_uniq, {FArrB().Spread(Send(Values((T1 = Get(Get(P->S_, A.db_), A.dialogue_), Truthy(T1) ? T1 : NewObj())), A.flatMap_, {Fn(F_fn_1990, nullptr)})).Spread(Do(F_people, {})).End()}), A.map_, {Fn(F_fn_1991, nullptr)})}, {A.entry_, Do(F_nodesOf, {V(A.collection_)})}, {A.rank_, Do(F_nodesOf, {V(A.tree_)})}}), (T2 = e_, IsNil(T2) ? FVal() : Get(T2, A.subject_))), Truthy(T3) ? T3 : (Truthy(GetAt(P->SUBJECT_, (T4 = e_, IsNil(T4) ? FVal() : Get(T4, A.subject_)))) ? Send(Do(F_all, {GetAt(P->SUBJECT_, Get(e_, A.subject_))}), A.map_, {Fn(F_fn_1992, nullptr)}) : NewArr()));
}

/* dock, line 4936 */
static FVal F_dock_5(const FCall& C)
{
	return Arr({Arr({V(A.run_), V(A.Rehearse_), V(A.play_), P->QuestTab_})});
}

/* reveal, line 4936 */
static FVal F_reveal_4(const FCall& C)
{
	FVal T1, T2;
	const FVal& p_ = C[0];
	FVal i_ = (T1 = Send(Rx(68), A.exec_, {Get(p_, A.path_)}), IsNil(T1) ? FVal() : GetAt(T1, FVal(1.)));
	if (!IsNil(i_))
	{
		FVal s_ = (T2 = Do(F_rec, {V(A.quest_), Get(p_, A.id_)}), IsNil(T2) ? FVal() : GetAt(Get(T2, A.steps_), i_));
		if (Truthy(s_))
		{
			Do(F_setUi, {V(A.quest_), Get(p_, A.id_), Obj({{A.pick_, Get(s_, A.id_)}})});
		}
	}
	return FVal();
}

void Hoist_Quests2()
{
	P->StepNode_ = Fn(F_StepNode, nullptr);
	P->Tracker_ = Fn(F_Tracker, nullptr);
	P->QuestStage_ = Fn(F_QuestStage, nullptr);
	P->QuestTab_ = Fn(F_QuestTab, nullptr);
	P->Rewards_ = Fn(F_Rewards, nullptr);
	P->EventPick_ = Fn(F_EventPick, nullptr);
	P->QuestInspect_ = Fn(F_QuestInspect, nullptr);
}

#pragma optimize("", off)
void Main_Quests2()
{
	{
		P->questUi_ = Fn(F_questUi, nullptr);
		P->runOf_ = Fn(F_runOf, nullptr);
		P->stepWay_ = Fn(F_stepWay, nullptr);
		P->stepTarget_ = Fn(F_stepTarget, nullptr);
		P->subjectName_ = Fn(F_subjectName, nullptr);
		P->stepLine_ = Fn(F_stepLine, nullptr);
		P->nodesOf_ = Fn(F_nodesOf, nullptr);
		P->subjectList_ = Fn(F_subjectList, nullptr);
		P->ALLOC_ = Arr({Arr({V(A.credited_), V(K[4624]), V(K[4625])}), Arr({V(A.holder_), V(K[4626])}), Arr({V(A.each_), V(K[4627]), V(K[4628])})});
		Do(F_studio, {V(A.quests_), Obj({{A.Stage_, P->QuestStage_}, {A.Inspect_, P->QuestInspect_}, {A.dockUp_, FVal(true)}, {A.dockH_, FVal(240.)}, {A.dock_, Fn(F_dock_5, nullptr)}, {A.reveal_, Fn(F_reveal_4, nullptr)}})});
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
