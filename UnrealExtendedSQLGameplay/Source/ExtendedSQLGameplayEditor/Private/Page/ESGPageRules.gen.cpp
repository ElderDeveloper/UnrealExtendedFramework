// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 4967 */
static FVal F_fn_1994(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Do(F_whyNot, {k_, P0->V[0], P0->V[1]});
}

/* line 4967 */
static FVal F_fn_1995(const FCall& C)
{
	const FVal& k_ = C[0];
	return Do(F_condText, {k_});
}

/* whyNot, line 4964 */
FVal F_whyNot(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7;
	FEnvPtr E4276 = NewEnv(nullptr, 2);
	FVal c_ = C[0];
	E4276->V[0] = C[1];
	E4276->V[1] = C[2];
	if (IsUndef(E4276->V[1])) E4276->V[1] = NewArr();
	FVal j_ = Do(F_judge, {c_, E4276->V[0]});
	if ((Same(Get(j_, A.t_), FVal(true))))
	{
		return E4276->V[1];
	}
	if (IsArr(c_))
	{
		(c_ = Obj({{A.all_, c_}}));
	}
	if (Truthy(Get(c_, A.all_)))
	{
		Send(Get(c_, A.all_), A.forEach_, {Fn(F_fn_1994, E4276)});
	}
	else
	{
		if (Truthy(Get(c_, A.any_)))
		{
			Send(E4276->V[1], A.push_, {Obj({{A.t_, Get(j_, A.t_)}, {A.text_, Send(Send(Get(c_, A.any_), A.map_, {Fn(F_fn_1995, E4276)}), A.join_, {V(K[3786])})}})});
		}
		else
		{
			FVal q_ = GetAt(P->QUESTIONS_, Get((T1 = Get(c_, A.not_), Truthy(T1) ? T1 : c_), A.ask_));
			Send(E4276->V[1], A.push_, {Obj({{A.t_, Get(j_, A.t_)}, {A.text_, ((!Truthy(Get(c_, A.not_)) && Truthy((T2 = q_, IsNil(T2) ? FVal() : Get(T2, A.miss_)))) ? (T5 = (T4 = (T3 = Get(q_, A.miss_), Send(T3, A.replace_, {V(K[4638]), Do(F_fmt, {Get(j_, A.need_)})})), Send(T4, A.replace_, {V(K[4639]), Do(F_fmt, {Get(j_, A.have_)})})), Send(T5, A.replace_, {V(K[4640]), (T7 = (T6 = Do(F_rec, {V(A.item_), Get(c_, A.item_)}), IsNil(T6) ? FVal() : Get(T6, A.title_)), Truthy(T7) ? T7 : Get(c_, A.item_))})) : Do(F_condText, {c_}))}, {A.have_, Get(j_, A.have_)}, {A.need_, Get(j_, A.need_)}})});
		}
	}
	return E4276->V[1];
}

/* run, line 4971 */
static FVal F_run_9(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FVal res_ = Do(F_commit, {Get(P0->V[2], A.title_), Get(P->S_, A.world_), (T1 = Get(P0->V[2], A.do_), Truthy(T1) ? T1 : NewArr()), Obj({{A.who_, P0->V[5]}, {A.target_, Get(P0->V[6], A.target_)}}), V(A.rules_)});
	Do(F_keep, {res_, V(A.rules_)});
	Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.res_, res_}, {A.again_, FVal(0.)}})});
	return FVal();
}

/* line 4971 */
static FVal F_fn_1996(const FCall& C)
{
	const FVal& t_ = C[0];
	return Get(t_, A.a_);
}

/* line 4971 */
static FVal F_fn_1997(const FCall& C)
{
	const FVal& t_ = C[0];
	return Arr({Get(t_, A.path_), t_});
}

/* line 4973 */
static FVal F_fn_1998(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.description_), Get(Get(e_, A.target_), A.value_), V(K[4649])});
}

/* line 4974 */
static FVal F_fn_1999(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.when_), (Truthy(v_) ? v_ : Obj({{A.all_, NewArr()}})), V(K[4650])});
}

/* line 4975 */
static FVal F_fn_2000(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.do_), v_, V(K[4652])});
}

/* line 4977 */
static FVal F_fn_2001(const FCall& C)
{
	const FVal& q_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(882), i_, Do(F_lamp, {Get(q_, A.t_)}), Get(q_, A.text_)});
}

/* line 4978 */
static FVal F_fn_2003(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	Put(n_, A.who_, P0->V[0]);
	return FVal();
}

/* act, line 4978 */
static FVal F_act_143(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setWorld, {Fn(F_fn_2003, P0)});
}

/* line 4978 */
static FVal F_fn_2002(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4289 = NewEnv(P0, 1);
	E4289->V[0] = C[0];
	return Obj({{A.label_, Send(P->W_, A.name_, {P0->V[3], E4289->V[0]})}, {A.art_, Do(F_html, {Tpl(883), P->Face_, E4289->V[0], FVal(22.)})}, {A.on_, FVal((Same(E4289->V[0], P0->V[5])))}, {A.act_, Fn(F_act_143, E4289)}});
}

/* act, line 4978 */
static FVal F_act_142(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Send(Do(F_people, {P0->V[3]}), A.map_, {Fn(F_fn_2002, P0)})});
}

/* line 4979 */
static FVal F_fn_2004(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(885), i_, Do(F_cx, {V(A.rstep_), ((Same(Get(t_, A.ok_), FVal(false))) ? V(A.bad_) : FVal(false)), ((!Truthy(Get(P0->V[7], A.ok_)) && (!Same(Get(t_, A.ok_), FVal(false)))) ? V(A.undone_) : FVal(false))}), Cat({V(K[4666]), FVal((Num(i_) * 90.)), V(A.ms_)}), Send(Get(t_, A.path_), A.replace_, {Rx(69), V(K[4667])}), (Truthy(Get(t_, A.branch_)) ? Cat({Get(t_, A.text_), V(K[456]), (Truthy(Get(t_, A.t_)) ? V(A.yes_) : ((Same(Get(t_, A.t_), FVal(false))) ? V(A.no_) : V(A.unknown_)))}) : Get(t_, A.text_)), ((!IsUndef(Get(t_, A.before_)) && (!Same(Get(t_, A.ok_), FVal(false)))) ? Do(F_html, {Tpl(886), Do(F_fmt, {Get(t_, A.before_)}), Do(F_fmt, {Get(t_, A.after_)})}) : ((Same(Get(t_, A.ok_), FVal(false))) ? Do(F_html, {Tpl(887), Do(F_words, {Get(t_, A.why_)})}) : Null))});
}

/* line 4979 */
static FVal F_fn_2005(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	return Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.again_, (Add((T1 = Get(P0->V[4], A.again_), Truthy(T1) ? T1 : FVal(0.)), FVal(1.)))}})});
}

/* RuleStage, line 4970 */
FVal F_RuleStage(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	FEnvPtr E4280 = NewEnv(nullptr, 8);
	const FVal Q1 = C[0];
	E4280->V[0] = Get(Q1, A.kind_);
	E4280->V[1] = Get(Q1, A.id_);
	E4280->V[2] = Get(Q1, A.r_);
	E4280->V[3] = Get(P->S_, A.world_);
	E4280->V[4] = Do(F_uiOf, {E4280->V[0], E4280->V[1], NewObj()});
	E4280->V[5] = Get(E4280->V[3], A.who_);
	E4280->V[6] = Obj({{A.w_, E4280->V[3]}, {A.who_, E4280->V[5]}, {A.target_, (T1 = Get(E4280->V[4], A.target_), Truthy(T1) ? T1 : Do(F_foeOf, {E4280->V[3]}))}});
	FVal j_ = Do(F_judge, {Get(E4280->V[2], A.when_), E4280->V[6]});
	FVal why_ = Do(F_whyNot, {Get(E4280->V[2], A.when_), E4280->V[6]});
	FVal run_ = Fn(F_run_9, E4280);
	E4280->V[7] = Get(E4280->V[4], A.res_);
	FVal marks_ = (Truthy(E4280->V[7]) ? FromEntries(Send(Send(Get(E4280->V[7], A.trace_), A.filter_, {Fn(F_fn_1996, E4280)}), A.map_, {Fn(F_fn_1997, E4280)})) : E4280->V[7]);
	if (Truthy(Get(E4280->V[2], A.settle_)))
	{
		return Do(F_html, {Tpl(878), P->SettleStage_, E4280->V[1], E4280->V[2]});
	}
	return Do(F_html, {Tpl(879), (T2 = Get(E4280->V[2], A.description_), Truthy(T2) ? T2 : V(K[5])), Fn(F_fn_1998, E4280), P->CondEdit_, (((Truthy((T3 = Get(E4280->V[2], A.when_), IsNil(T3) ? FVal() : Get(T3, A.all_))) || Truthy((T4 = Get(E4280->V[2], A.when_), IsNil(T4) ? FVal() : Get(T4, A.any_)))) && !Truthy(LenN((T5 = Get(Get(E4280->V[2], A.when_), A.all_), Truthy(T5) ? T5 : Get(Get(E4280->V[2], A.when_), A.any_))))) ? FVal() : Get(E4280->V[2], A.when_)), E4280->V[6], Fn(F_fn_1999, E4280), ((!Truthy(Get(E4280->V[2], A.when_)) || (Truthy(Get(Get(E4280->V[2], A.when_), A.all_)) && !Truthy(LenN(Get(Get(E4280->V[2], A.when_), A.all_))))) ? Do(F_html, {Tpl(880)}) : Null), Do(F_icon, {V(A.down_)}), P->PlanEdit_, (T6 = Get(E4280->V[2], A.do_), Truthy(T6) ? T6 : NewArr()), E4280->V[6], marks_, Fn(F_fn_2000, E4280), Do(F_cx, {V(A.verdict_), ((Same(Get(j_, A.t_), FVal(true))) ? V(A.yes_) : ((Same(Get(j_, A.t_), FVal(false))) ? V(A.no_) : V(A.dunno_)))}), P->Face_, Get(GetAt(Get(E4280->V[3], A.owners_), E4280->V[5]), A.face_), FVal(46.), FVal(false), ((Same(Get(j_, A.t_), FVal(true))) ? V(A.Yes_) : ((Same(Get(j_, A.t_), FVal(false))) ? V(A.No_) : V(K[4653]))), ((Same(Get(j_, A.t_), FVal(true))) ? Cat({Send(P->W_, A.name_, {E4280->V[3], E4280->V[5]}), V(K[4654])}) : ((Same(Get(j_, A.t_), FVal(false))) ? Cat({V(K[4655]), Send(P->W_, A.name_, {E4280->V[3], E4280->V[5]}), V(K[4656])}) : V(K[4657]))), (Truthy(LenN(why_)) ? Do(F_html, {Tpl(881), Send(why_, A.map_, {Fn(F_fn_2001, E4280)})}) : Null), FVal((!Same(Get(j_, A.t_), FVal(true)))), run_, Do(F_icon, {V(A.play_)}), Do(F_btn, {Obj({{A.icon_, V(A.user_)}, {A.tip_, V(K[4660])}, {A.act_, Fn(F_act_142, E4280)}})}), (Truthy(E4280->V[7]) ? Do(F_html, {Tpl(884), Do(F_cx, {V(A.receipt2_), (!Truthy(Get(E4280->V[7], A.ok_)) ? V(A.no_) : FVal(false))}), ((Same(Get(E4280->V[7], A.w_), Get(P->S_, A.world_))) ? V(A.r_) : V(A.x_)), Do(F_icon, {(Truthy(Get(E4280->V[7], A.ok_)) ? V(A.check_) : V(A.x_))}), (Truthy(Get(E4280->V[7], A.ok_)) ? V(A.Committed_) : V(K[4663])), Send(Get(E4280->V[7], A.trace_), A.map_, {Fn(F_fn_2004, E4280)}), (!Truthy(Get(E4280->V[7], A.ok_)) ? Do(F_html, {Tpl(888), Get(E4280->V[7], A.say_)}) : Do(F_html, {Tpl(889), Fn(F_fn_2005, E4280), Do(F_icon, {V(A.refresh_)}), (Truthy(Get(E4280->V[4], A.again_)) ? Do(F_html, {Tpl(890), ((Gt(Get(E4280->V[4], A.again_), 1.)) ? (Add(Get(E4280->V[4], A.again_), V(K[4675]))) : V(A.once_))}) : Null)}))}) : E4280->V[7])});
}

/* up, line 4983 */
static FVal F_up_11(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.rule_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* line 4983 */
static FVal F_fn_2006(const FCall& C)
{
	const FVal& o_ = C[0];
	const FVal& i_ = C[1];
	return FObjB().Spread(o_).Set(A.i_, i_).End();
}

/* line 4983 */
static FVal F_fn_2007(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal((Le(Get(o_, A.due_), Get(P0->V[1], A.day_))));
}

/* line 4983 */
static FVal F_fn_2008(const FCall& C)
{
	FVal T1, T2;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return (T2 = (T1 = FVal((Num(Get(a_, A.priority_)) - Num(Get(b_, A.priority_)))), Truthy(T1) ? T1 : FVal((Num(Get(a_, A.due_)) - Num(Get(b_, A.due_))))), Truthy(T2) ? T2 : FVal(((Lt(Get(a_, A.id_), Get(b_, A.id_))) ? (-1.) : 1.)));
}

/* line 4984 */
static FVal F_fn_2009(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_setField, {V(A.rule_), P0->V[0], V(A.description_), Get(Get(e_, A.target_), A.value_), V(K[4649])});
}

/* line 4984 */
static FVal F_fn_2010(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.rule_), P0->V[0], Obj({{A.income_, v_}, {A.done_, Null}})});
}

/* line 4984 */
static FVal F_fn_2011(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.rule_), P0->V[0], Obj({{A.day_, v_}})});
}

/* line 4985 */
static FVal F_fn_2012(const FCall& C)
{
	FEnv* const P0 = C.Env;
	double D1 = 0;
	const FVal& o_ = C[0];
	const FVal& k_ = C[1];
	return ((Gt(GetAt(P0->V[4], Get(o_, A.id_)), 0.)) ? Do(F_html, {Tpl(892), Get(o_, A.id_), Cat({V(K[2213]), FVal(((D1 = Num(GetAt(P0->V[4], Get(o_, A.id_))), D1 / JsMax({1., Num(Get(P0->V[1], A.income_))})) * 100.)), V(K[4688]), GetAt(P0->V[5], (Mod(Num(k_), 4.)))}), Do(F_fmt, {GetAt(P0->V[4], Get(o_, A.id_))}), Get(o_, A.title_)}) : FVal(false));
}

/* line 4986 */
static FVal F_fn_2015(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(Get(d_, A.settle_), A.owes_), P1->V[1]), A.title_, P0->V[0]);
	return FVal();
}

/* line 4986 */
static FVal F_fn_2014(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4306 = NewEnv(P0, 1);
	E4306->V[0] = C[0];
	return Call(P1->V[2], {V(K[4696]), Fn(F_fn_2015, E4306), (Add(V(A.ot_), P0->V[1]))});
}

/* line 4986 */
static FVal F_fn_2018(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(Get(d_, A.settle_), A.owes_), P2->V[1]), P1->V[0], P0->V[0]);
	return FVal();
}

/* line 4986 */
static FVal F_fn_2017(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E4309 = NewEnv(P0, 1);
	E4309->V[0] = C[0];
	return Call(P2->V[2], {V(K[4699]), Fn(F_fn_2018, E4309), (Add((Add(V(A.o_), P0->V[0])), P1->V[1]))});
}

/* line 4986 */
static FVal F_fn_2016(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4308 = NewEnv(P0, 1);
	E4308->V[0] = C[0];
	return Do(F_html, {Tpl(895), E4308->V[0], P->Num_, GetAt(P0->V[0], E4308->V[0]), FVal(0.), Do(F_words, {E4308->V[0]}), Fn(F_fn_2017, E4308)});
}

/* line 4986 */
static FVal F_fn_2019(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(Get(d_, A.settle_), A.owes_), A.splice_, {P0->V[1], FVal(1.)});
	return FVal();
}

/* act, line 4986 */
static FVal F_act_144(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[2], {V(K[4701]), Fn(F_fn_2019, P0)});
}

/* line 4986 */
static FVal F_fn_2013(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4305 = NewEnv(P0, 2);
	E4305->V[0] = C[0];
	E4305->V[1] = C[1];
	return Do(F_html, {Tpl(894), Get(E4305->V[0], A.id_), P->Text_, Get(E4305->V[0], A.title_), Fn(F_fn_2014, E4305), Send(Arr({V(A.priority_), V(A.due_), V(A.amount_), V(A.cap_)}), A.map_, {Fn(F_fn_2016, E4305)}), ((Le(Get(E4305->V[0], A.due_), Get(P0->V[1], A.day_))) ? Do(F_fmt, {GetAt(P0->V[4], Get(E4305->V[0], A.id_))}) : Do(F_html, {Tpl(896)})), Do(F_fmt, {FVal((Num(Get(E4305->V[0], A.amount_)) - Num((T1 = GetAt(P0->V[4], Get(E4305->V[0], A.id_)), Truthy(T1) ? T1 : FVal(0.)))))}), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2420])}, {A.tip_, V(A.Remove_)}, {A.act_, Fn(F_act_144, E4305)}})})});
}

/* line 4986 */
static FVal F_fn_2022(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal((Same(Get(o_, A.id_), (Add(V(A.debt__), P0->V[0])))));
}

/* line 4986 */
static FVal F_fn_2021(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4314 = NewEnv(P0, 1);
	const FVal& d_ = C[0];
	E4314->V[0] = FVal(1.);
	while (Truthy(Send(Get(Get(d_, A.settle_), A.owes_), A.some_, {Fn(F_fn_2022, E4314)})))
	{
		Step(E4314->V[0], 1, false);
	}
	Send(Get(Get(d_, A.settle_), A.owes_), A.push_, {Obj({{A.id_, (Add(V(A.debt__), E4314->V[0]))}, {A.title_, V(K[4703])}, {A.priority_, FVal(3.)}, {A.due_, FVal(2.)}, {A.amount_, FVal(10.)}, {A.cap_, FVal(10.)}})});
	return FVal();
}

/* line 4986 */
static FVal F_fn_2020(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[2], {V(K[4702]), Fn(F_fn_2021, P0)});
}

/* line 4986 */
static FVal F_fn_2023(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	return Do(F_setUi, {V(A.rule_), P0->V[0], Obj({{A.done_, (Truthy(Get(P0->V[1], A.done_)) ? FObjB().Spread(Get(P0->V[1], A.done_)).Set(A.again_, (Add((T1 = Get(Get(P0->V[1], A.done_), A.again_), Truthy(T1) ? T1 : FVal(0.)), FVal(1.)))).End() : Obj({{A.day_, Get(P0->V[1], A.day_)}, {A.left_, P0->V[3]}, {A.paid_, P0->V[4]}}))}})});
}

/* SettleStage, line 4982 */
FVal F_SettleStage(const FCall& C)
{
	FVal T1, T2, T3;
	double D1 = 0;
	FEnvPtr E4294 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E4294->V[0] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	E4294->V[1] = Do(F_uiOf, {V(A.rule_), E4294->V[0], Obj({{A.day_, FVal(2.)}, {A.income_, Get(Get(r_, A.settle_), A.income_)}})});
	E4294->V[2] = Fn(F_up_11, E4294);
	FVal due_ = Send(Send(Send(Get(Get(r_, A.settle_), A.owes_), A.map_, {Fn(F_fn_2006, E4294)}), A.filter_, {Fn(F_fn_2007, E4294)}), A.sort_, {Fn(F_fn_2008, E4294)});
	E4294->V[3] = Get(E4294->V[1], A.income_);
	E4294->V[4] = NewObj();
	for (FIter Q2(due_); Q2.Next();)
	{
		FVal o_ = Q2.Value;
		double p_ = JsMin({Num(Get(o_, A.amount_)), Num((T1 = Get(o_, A.cap_), IsNil(T1) ? FVal(Endless) : T1)), Num(E4294->V[3])});
		Put(E4294->V[4], Get(o_, A.id_), FVal(p_));
		(E4294->V[3] = FVal((Num(E4294->V[3]) - p_)));
	}
	E4294->V[5] = Arr({V(K[4676]), V(K[4677]), V(K[2155]), V(K[4678])});
	return Do(F_html, {Tpl(891), (T2 = Get(r_, A.description_), Truthy(T2) ? T2 : V(K[5])), Fn(F_fn_2009, E4294), P->Slider_, Get(E4294->V[1], A.income_), FVal(0.), FVal(200.), FVal(1.), Fn(F_fn_2010, E4294), Get(E4294->V[1], A.income_), P->Slider_, Get(E4294->V[1], A.day_), FVal(1.), FVal(7.), FVal(1.), Fn(F_fn_2011, E4294), Get(E4294->V[1], A.day_), Send(due_, A.map_, {Fn(F_fn_2012, E4294)}), ((Gt(E4294->V[3], 0.)) ? Do(F_html, {Tpl(893), Cat({V(K[2213]), FVal(((D1 = Num(E4294->V[3]), D1 / JsMax({1., Num(Get(E4294->V[1], A.income_))})) * 100.)), V(K[29])}), Do(F_fmt, {E4294->V[3]})}) : FVal(false)), Send(Get(Get(r_, A.settle_), A.owes_), A.map_, {Fn(F_fn_2013, E4294)}), Fn(F_fn_2020, E4294), Do(F_icon, {V(A.plus_), V(A.s_)}), Fn(F_fn_2023, E4294), Do(F_icon, {(Truthy(Get(E4294->V[1], A.done_)) ? V(A.refresh_) : V(A.check_))}), (Truthy(Get(E4294->V[1], A.done_)) ? V(K[4704]) : V(K[4705])), (T3 = Get(E4294->V[1], A.done_), Truthy(T3) ? Do(F_html, {Tpl(897), Get(Get(E4294->V[1], A.done_), A.day_), Do(F_fmt, {Do(F_sum, {Values(Get(Get(E4294->V[1], A.done_), A.paid_))})}), Do(F_fmt, {Get(Get(E4294->V[1], A.done_), A.left_)}), (Truthy(Get(Get(E4294->V[1], A.done_), A.again_)) ? Cat({V(K[4709]), Do(F_plural, {Get(Get(E4294->V[1], A.done_), A.again_), V(A.time_)}), V(K[4710])}) : V(K[5]))}) : T3)});
}

/* Row, line 4990 */
static FVal F_Row_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& label_ = C[0];
	const FVal& v_ = C[1];
	const FVal& set_ = C[2];
	const FVal& state_ = C[3];
	const FVal& i_ = C[4];
	return Do(F_html, {Tpl(898), (Add(label_, i_)), Do(F_cx, {V(A.setrow_), state_}), label_, (Truthy(set_) ? Do(F_html, {Tpl(899), P->Num_, v_, GetAt(Send((T1 = Get(P0->V[2], A.unit_), Truthy(T1) ? T1 : V(K[5])), A.split_, {V(K[6])}), 0.), Get(P0->V[2], A.least_), Get(P0->V[2], A.most_), label_, set_, FVal(Is(state_, A.own_))}) : Do(F_html, {Tpl(900), Do(F_fmt, {v_})})), GetAt(Obj({{A.own_, V(K[4714])}, {A.inherits_, V(K[4715])}, {A.pinned_, V(K[4716])}}), state_)});
}

/* line 4990 */
static FVal F_fn_2024(const FCall& C)
{
	const FVal& p_ = C[0];
	return GetAt(p_, 0.);
}

/* line 4990 */
static FVal F_fn_2025(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& p_ = C[0];
	return FVal(!(Has((T1 = Get(P0->V[2], A.places_), Truthy(T1) ? T1 : NewObj()), p_)));
}

/* line 4991 */
static FVal F_fn_2026(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.value_), v_, V(K[4725])});
}

/* line 4992 */
static FVal F_fn_2027(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return Call(P0->V[3], {Do(F_placeName, {p_}), Get(P0->V[2], A.value_), Null, V(A.inherits_), i_});
}

/* line 4992 */
static FVal F_fn_2029(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	(Del(Get(d_, A.places_), P0->V[0]));
	return FVal();
}

/* act, line 4992 */
static FVal F_act_145(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_change, {P1->V[0], P1->V[1], V(K[4728]), Fn(F_fn_2029, P0)});
}

/* line 4992 */
static FVal F_fn_2030(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	return Do(F_setField, {P1->V[0], P1->V[1], (Add(V(K[1842]), P0->V[0])), x_, V(K[4729])});
}

/* line 4992 */
static FVal F_fn_2028(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4323 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E4323->V[0] = ItemAt(Q1, 0);
	FVal v_ = ItemAt(Q1, 1);
	const FVal& i_ = C[1];
	return Call(P0->V[3], {Do(F_html, {Tpl(902), Do(F_placeName, {E4323->V[0]}), Do(F_btn, {Obj({{A.icon_, V(A.undo_)}, {A.kind_, V(K[2420])}, {A.tip_, V(K[4727])}, {A.act_, Fn(F_act_145, E4323)}})})}), v_, Fn(F_fn_2030, E4323), V(A.own_), i_});
}

/* line 4992 */
static FVal F_fn_2031(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal j_ = ItemAt(Q1, 0);
	FVal v_ = ItemAt(Q1, 1);
	const FVal& i_ = C[1];
	return Call(P0->V[3], {Do(F_title, {j_}), v_, Null, V(A.pinned_), i_});
}

/* line 4993 */
static FVal F_fn_2034(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& d_ = C[0];
	Put((T1 = d_, T2 = Get(T1, A.places_), Truthy(T2) ? T2 : Put(T1, A.places_, NewObj())), P0->V[0], Get(d_, A.value_));
	return FVal();
}

/* act, line 4993 */
static FVal F_act_146(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_change, {P1->V[0], P1->V[1], V(K[4730]), Fn(F_fn_2034, P0)});
}

/* line 4993 */
static FVal F_fn_2033(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4329 = NewEnv(P0, 1);
	E4329->V[0] = C[0];
	return Obj({{A.label_, Do(F_placeName, {E4329->V[0]})}, {A.icon_, V(A.pin_)}, {A.act_, Fn(F_act_146, E4329)}});
}

/* line 4993 */
static FVal F_fn_2032(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Send(P0->V[4], A.map_, {Fn(F_fn_2033, P0)}), Obj({{A.filter_, V(K[4731])}})});
}

/* line 4993 */
static FVal F_fn_2036(const FCall& C)
{
	FVal T1, T2;
	const FVal& d_ = C[0];
	double n_ = 15.;
	(T1 = d_, T2 = Get(T1, A.pinned_), Truthy(T2) ? T2 : Put(T1, A.pinned_, NewObj()));
	while (!IsUndef(GetAt(Get(d_, A.pinned_), (Add(V(K[4733]), FVal(n_))))))
	{
		(n_++);
	}
	Put(Get(d_, A.pinned_), (Add(V(K[4733]), FVal(n_))), Get(d_, A.value_));
	return FVal();
}

/* line 4993 */
static FVal F_fn_2035(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_change, {P0->V[0], P0->V[1], V(K[4732]), Fn(F_fn_2036, P0)});
}

/* SettingStage, line 4989 */
FVal F_SettingStage(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E4317 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E4317->V[0] = Get(Q1, A.kind_);
	E4317->V[1] = Get(Q1, A.id_);
	E4317->V[2] = Get(Q1, A.r_);
	E4317->V[3] = Fn(F_Row_1, E4317);
	E4317->V[4] = Send(Send(Do(F_placeList, {}), A.map_, {Fn(F_fn_2024, E4317)}), A.filter_, {Fn(F_fn_2025, E4317)});
	return Do(F_html, {Tpl(901), Get(E4317->V[2], A.title_), P->Num_, Get(E4317->V[2], A.value_), Get(E4317->V[2], A.least_), Get(E4317->V[2], A.most_), Fn(F_fn_2026, E4317), Get(E4317->V[2], A.unit_), Send(Send(E4317->V[4], A.slice_, {FVal(0.), FVal(3.)}), A.map_, {Fn(F_fn_2027, E4317)}), Send(Entries((T1 = Get(E4317->V[2], A.places_), Truthy(T1) ? T1 : NewObj())), A.map_, {Fn(F_fn_2028, E4317)}), Send(Entries((T2 = Get(E4317->V[2], A.pinned_), Truthy(T2) ? T2 : NewObj())), A.map_, {Fn(F_fn_2031, E4317)}), Fn(F_fn_2032, E4317), Do(F_icon, {V(A.plus_), V(A.s_)}), Fn(F_fn_2035, E4317), Do(F_icon, {V(A.lock_), V(A.s_)})});
}

/* line 4997 */
static FVal F_fn_2037(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return FVal(((Gt(t_, P0->V[4])) && (Le(t_, P0->V[5]))));
}

/* line 4998 */
static FVal F_fn_2038(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& t_ = C[0];
	FVal m_ = Send(P1->V[6], A.indexOf_, {t_});
	FVal st_ = ((Lt(m_, 0.)) ? V(A.run_) : ((Ge(m_, (LenN(P1->V[6]) - Num(P1->V[7])))) ? V(A.late_) : V(A.lost_)));
	return Do(F_html, {Tpl(903), t_, Do(F_cx, {V(K[4734]), st_}), Obj({{A.left_, Call(P0->V[0], {t_})}}), Cat({V(K[4735]), FVal((FMath::FloorToDouble((Num(t_) / 24.)) + 1.)), V(K[1465]), Do(F_clock, {FVal(((Mod(Num(t_), 24.)) * 60.))}), V(K[456]), GetAt(Obj({{A.run_, V(K[4736])}, {A.late_, V(K[4737])}, {A.lost_, V(A.waived_)}}), st_)})});
}

/* items, line 4998 */
static FVal F_items_7(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4337 = NewEnv(P0, 1);
	E4337->V[0] = C[0];
	return Send(P0->V[3], A.map_, {Fn(F_fn_2038, E4337)});
}

/* move, line 4998 */
static FVal F_move_22(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& m_ = C[0];
	double d_ = JsRound(((Num(Get(m_, A.dx_)) / (Num(Get(P0->V[0], A.width_)) - 18.)) * Num(P1->V[2])));
	Do(F_setUi, {P1->V[0], P1->V[1], Obj({{A.away_, (Truthy(P0->V[1]) ? Arr({P1->V[4], Do(F_clamp, {(Add(P1->V[5], FVal(d_))), (Add(P1->V[4], FVal(1.))), P1->V[2]})}) : Arr({Do(F_clamp, {(Add(P1->V[4], FVal(d_))), FVal(0.), FVal((Num(P1->V[2]) - (Num(P1->V[5]) - Num(P1->V[4]))))}), FVal((Num((Add(Do(F_clamp, {(Add(P1->V[4], FVal(d_))), FVal(0.), FVal((Num(P1->V[2]) - (Num(P1->V[5]) - Num(P1->V[4]))))}), P1->V[5]))) - Num(P1->V[4])))}))}})});
	return FVal();
}

/* line 4998 */
static FVal F_fn_2039(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4340 = NewEnv(P0, 2);
	const FVal& e_ = C[0];
	E4340->V[0] = Send(Get(Get(e_, A.currentTarget_), A.parentElement_), A.getBoundingClientRect_, {});
	E4340->V[1] = FVal((T1 = Get(e_, A.clientX_), Gt(T1, (Num(Get(Send(Get(e_, A.currentTarget_), A.getBoundingClientRect_, {}), A.right_)) - 12.))));
	Do(F_drag, {e_, Obj({{A.cursor_, (Truthy(E4340->V[1]) ? V(K[241]) : V(A.grabbing_))}, {A.move_, Fn(F_move_22, E4340)}})});
	return FVal();
}

/* items, line 4998 */
static FVal F_items_8(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& at_ = C[0];
	const FVal& wide_ = C[1];
	return Do(F_html, {Tpl(904), Obj({{A.left_, Call(at_, {P0->V[4]})}, {A.width_, Call(wide_, {P0->V[4], P0->V[5]})}, {K[235], V(K[1792])}, {A.cursor_, V(A.grab_)}}), Fn(F_fn_2039, P0)});
}

/* line 4999 */
static FVal F_fn_2040(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return ((Lt(v_, P0->V[2])) ? (Add(V(K[4735]), FVal(((Num(v_) / 24.) + 1.)))) : V(K[5]));
}

/* line 4999 */
static FVal F_fn_2041(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.do_), v_, V(K[4750])});
}

/* ScheduleStage, line 4996 */
FVal F_ScheduleStage(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E4334 = NewEnv(nullptr, 8);
	const FVal Q1 = C[0];
	E4334->V[0] = Get(Q1, A.kind_);
	E4334->V[1] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	FVal u_ = Do(F_uiOf, {E4334->V[0], E4334->V[1], Obj({{A.away_, Arr({FVal(26.), FVal(78.)})}})});
	E4334->V[2] = FVal(96.);
	double step_ = (Is(Get(r_, A.every_), A.day_) ? 24. : JsMax({0.5, (Num((T1 = Get(r_, A.seconds_), Truthy(T1) ? T1 : FVal(3600.))) / 3600.)}));
	FVal first_ = (Is(Get(r_, A.every_), A.day_) ? Get(r_, A.at_) : FVal(step_));
	E4334->V[3] = NewArr();
	{
		FVal t_ = first_;
		for (; ((Le(t_, E4334->V[2])) && (LenN(E4334->V[3]) < 60.)); void((t_ = (Add(t_, FVal(step_))))))
		{
			Send(E4334->V[3], A.push_, {t_});
		}
	}
	const FVal Q2 = Get(u_, A.away_);
	const FVal Q3 = AsList(Q2);
	E4334->V[4] = ItemAt(Q3, 0);
	E4334->V[5] = ItemAt(Q3, 1);
	E4334->V[6] = Send(E4334->V[3], A.filter_, {Fn(F_fn_2037, E4334)});
	E4334->V[7] = FVal(((LenN(E4334->V[6]) == 1.) ? 1. : JsMin({LenN(E4334->V[6]), Num((T2 = Get(r_, A.catch_up_), Truthy(T2) ? T2 : FVal(0.)))})));
	FVal lanes_ = Arr({Obj({{A.id_, V(A.due_)}, {A.h_, FVal(40.)}, {A.label_, Get(r_, A.title_)}, {A.items_, Fn(F_items_7, E4334)}}), Obj({{A.id_, V(A.away_)}, {A.h_, FVal(34.)}, {A.label_, V(K[4738])}, {A.items_, Fn(F_items_8, E4334)}})});
	return Do(F_html, {Tpl(905), P->Timeline_, E4334->V[2], FVal(24.), lanes_, Fn(F_fn_2040, E4334), FVal(LenN(E4334->V[3])), (Truthy(LenN(E4334->V[6])) ? Do(F_html, {Tpl(906), FVal(LenN(E4334->V[6])), E4334->V[7], Do(F_cx, {V(A.mono_), ((Gt(LenN(E4334->V[6]), E4334->V[7])) ? V(A.warn_) : FVal(false))}), FVal((LenN(E4334->V[6]) - Num(E4334->V[7])))}) : V(K[4749])), P->PlanEdit_, Get(r_, A.do_), Fn(F_fn_2041, E4334)});
}

/* X, line 5002 */
static FVal F_X_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& n_ = C[0];
	return FVal((((Num(n_) - Num(Get(P1->V[2], A.least_))) / Num((T1 = FVal((Num(Get(P1->V[2], A.most_)) - Num(Get(P1->V[2], A.least_)))), Truthy(T1) ? T1 : FVal(1.)))) * 100.));
}

/* line 5002 */
static FVal F_fn_2042(const FCall& C)
{
	FVal T1, T2;
	const FVal& u_ = C[0];
	return (T1 = Send(Rx(70), A.test_, {Get(u_, A.path_)}), Truthy(T1) ? FVal(!Truthy((T2 = Rx(71), Send(T2, A.test_, {Send(Send(Send(Get(u_, A.path_), A.split_, {V(K[27])}), A.slice_, {FVal((-3.))}), A.join_, {V(K[27])})})))) : T1);
}

/* line 5002 */
static FVal F_fn_2043(const FCall& C)
{
	const FVal& u_ = C[0];
	return (Add((Add(Get(Get(u_, A.from_), A.kind_), V(K[31]))), Get(Get(u_, A.from_), A.id_)));
}

/* line 5002 */
static FVal F_fn_2044(const FCall& C)
{
	const FVal& u_ = C[0];
	return (Add((Add(Get(Get(u_, A.from_), A.kind_), V(K[31]))), Get(Get(u_, A.from_), A.id_)));
}

/* line 5002 */
static FVal F_fn_2046(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& u_ = C[0];
	return ((Same((Add((Add(Get(Get(u_, A.from_), A.kind_), V(K[31]))), Get(Get(u_, A.from_), A.id_))), P0->V[0])) ? Send(Rx(72), A.test_, {Get(u_, A.path_)}) : FVal(false));
}

/* line 5002 */
static FVal F_fn_2045(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4350 = NewEnv(P0, 1);
	E4350->V[0] = C[0];
	return Send(P0->V[0], A.some_, {Fn(F_fn_2046, E4350)});
}

/* line 5003 */
static FVal F_fn_2048(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& n_ = C[0];
	return Do(F_setFact, {n_, P2->V[1], P0->V[0]});
}

/* line 5003 */
static FVal F_fn_2047(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4352 = NewEnv(P0, 1);
	E4352->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_2048, E4352)});
}

/* line 5003 */
static FVal F_fn_2049(const FCall& C)
{
	const FVal& k_ = C[0];
	return Do(F_html, {Tpl(908), P->Ref_, k_, GetAt(Send(k_, A.split_, {V(K[31])}), 0.), GetAt(Send(k_, A.split_, {V(K[31])}), 1.)});
}

/* line 5003 */
static FVal F_fn_2050(const FCall& C)
{
	const FVal& k_ = C[0];
	return Do(F_html, {Tpl(910), P->Ref_, k_, GetAt(Send(k_, A.split_, {V(K[31])}), 0.), GetAt(Send(k_, A.split_, {V(K[31])}), 1.)});
}

/* line 5004 */
static FVal F_fn_2051(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal(!Truthy(Get(GetAt(Get(P0->V[3], A.owners_), o_), A.other_)));
}

/* line 5004 */
static FVal F_fn_2054(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return FVal((!Same(m_, P0->V[0])));
}

/* line 5004 */
static FVal F_fn_2053(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	if ((!Truthy(P0->V[1]) && (Ge(LenN(Get(P1->V[2], A.members_)), (T1 = Get(P1->V[2], A.most_), Truthy(T1) ? T1 : FVal(99.))))))
	{
		return Do(F_toast, {V(K[4763]), V(A.bad_)});
	}
	Do(F_setField, {P1->V[0], P1->V[1], V(A.members_), (Truthy(P0->V[1]) ? Send(Get(P1->V[2], A.members_), A.filter_, {Fn(F_fn_2054, P0)}) : FArrB().Spread(Get(P1->V[2], A.members_)).Add(P0->V[0]).End()), (Truthy(P0->V[1]) ? V(K[4764]) : V(K[4765]))});
	return FVal();
}

/* line 5004 */
static FVal F_fn_2052(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4358 = NewEnv(P0, 2);
	E4358->V[0] = C[0];
	E4358->V[1] = Send(Get(P0->V[2], A.members_), A.includes_, {E4358->V[0]});
	return Do(F_html, {Tpl(913), E4358->V[0], Do(F_cx, {V(A.member_), (Truthy(E4358->V[1]) ? V(A.on_) : E4358->V[1])}), ToText(E4358->V[1]), Fn(F_fn_2053, E4358), P->Face_, E4358->V[0], FVal(84.), FVal(false), Get(GetAt(Get(P0->V[3], A.owners_), E4358->V[0]), A.name_), (Truthy(E4358->V[1]) ? V(A.member_) : V(K[4766]))});
}

/* line 5005 */
static FVal F_fn_2055(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((Same(Get(e_, A.type_), P0->V[1])));
}

/* line 5005 */
static FVal F_fn_2056(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(915), k_, Do(F_title, {k_}), t_});
}

/* line 5005 */
static FVal F_fn_2057(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal e_ = Do(F_eventRow, {Get(P->S_, A.world_), P0->V[1], Get(Get(P->S_, A.world_), A.who_), Obj({{A.subject_, (Is(Get(P0->V[2], A.subject_), A.place_) ? Do(F_firstPlace, {}) : V(K[5]))}})});
	FVal nw_ = Do(F_clone, {Get(P->S_, A.world_)});
	Do(F_note, {nw_, e_});
	FVal o_ = Do(F_settleAfter, {nw_, Arr({e_})});
	Do(F_keep, {Obj({{A.ok_, FVal(true)}, {A.label_, Get(P0->V[2], A.title_)}, {A.w_, Get(o_, A.w_)}, {A.all_, Get(o_, A.all_)}}), V(A.rules_)});
	return FVal();
}

/* line 5005 */
static FVal F_fn_2058(const FCall& C)
{
	const FVal& e_ = C[0];
	return Do(F_html, {Tpl(916), Get(e_, A.id_), Do(F_clock, {FVal((Num(Get(e_, A.hour_)) * 60.))}), Do(F_icon, {V(A.wave_)}), Do(F_eventText, {e_})});
}

/* line 5005 */
static FVal F_fn_2059(const FCall& C)
{
	const FVal& u_ = C[0];
	return (Add((Add(Get(Get(u_, A.from_), A.kind_), V(K[31]))), Get(Get(u_, A.from_), A.id_)));
}

/* line 5005 */
static FVal F_fn_2060(const FCall& C)
{
	const FVal& k_ = C[0];
	return Do(F_html, {Tpl(917), P->Ref_, k_, GetAt(Send(k_, A.split_, {V(K[31])}), 0.), GetAt(Send(k_, A.split_, {V(K[31])}), 1.)});
}

/* SmallStage, line 5001 */
FVal F_SmallStage(const FCall& C)
{
	FVal T1;
	FEnvPtr E4344 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E4344->V[0] = Get(Q1, A.kind_);
	E4344->V[1] = Get(Q1, A.id_);
	E4344->V[2] = Get(Q1, A.r_);
	E4344->V[3] = Get(P->S_, A.world_);
	if (Is(E4344->V[0], A.fact_))
	{
		FEnvPtr E4345 = NewEnv(E4344, 1);
		FVal v_ = Do(F_factOf, {E4344->V[3], E4344->V[1]});
		FVal X_ = Fn(F_X_4, E4345);
		E4345->V[0] = Do(F_usesOf, {V(A.fact_), E4344->V[1]});
		FVal wr_ = Do(F_uniq, {Send(Send(E4345->V[0], A.filter_, {Fn(F_fn_2042, E4345)}), A.map_, {Fn(F_fn_2043, E4345)})});
		FVal rd_ = Send(Do(F_uniq, {Send(E4345->V[0], A.map_, {Fn(F_fn_2044, E4345)})}), A.filter_, {Fn(F_fn_2045, E4345)});
		return Do(F_html, {Tpl(907), Do(F_fmt, {Get(E4344->V[2], A.least_)}), Do(F_fmt, {Get(E4344->V[2], A.most_)}), Cat({V(K[3132]), Call(X_, {v_}), V(K[29])}), Do(F_fmt, {v_}), Cat({V(K[3132]), Call(X_, {Get(E4344->V[2], A.starts_)}), V(K[29])}), P->Slider_, v_, Get(E4344->V[2], A.least_), Get(E4344->V[2], A.most_), FVal(1.), Get(E4344->V[2], A.title_), Fn(F_fn_2047, E4345), Send(wr_, A.map_, {Fn(F_fn_2049, E4345)}), (!Truthy(LenN(wr_)) ? Do(F_html, {Tpl(909)}) : FVal(false)), Send(rd_, A.map_, {Fn(F_fn_2050, E4345)}), (!Truthy(LenN(rd_)) ? Do(F_html, {Tpl(911)}) : FVal(false))});
	}
	if (Is(E4344->V[0], A.group_))
	{
		FVal people_ = Send(Keys(Get(E4344->V[3], A.owners_)), A.filter_, {Fn(F_fn_2051, E4344)});
		return Do(F_html, {Tpl(912), Send(people_, A.map_, {Fn(F_fn_2052, E4344)}), FVal(LenN(Get(E4344->V[2], A.members_))), Get(E4344->V[2], A.most_)});
	}
	FVal uses_ = Do(F_usesOf, {V(A.event_), E4344->V[1]});
	FVal last_ = Send(Send(Get(P->S_, A.ledger_), A.filter_, {Fn(F_fn_2055, E4344)}), A.slice_, {FVal(0.), FVal(6.)});
	return Do(F_html, {Tpl(914), (Truthy(Get(E4344->V[2], A.subject_)) ? (Add(V(K[1203]), Get(E4344->V[2], A.subject_))) : V(A.none_)), Get(E4344->V[2], A.unit_), Send(Entries((T1 = Get(E4344->V[2], A.data_), Truthy(T1) ? T1 : NewObj())), A.map_, {Fn(F_fn_2056, E4344)}), Fn(F_fn_2057, E4344), Do(F_icon, {V(A.wave_)}), Do(F_fmt, {Do(F_timesOf, {E4344->V[3], E4344->V[1]})}), Send(last_, A.map_, {Fn(F_fn_2058, E4344)}), Send(Do(F_uniq, {Send(uses_, A.map_, {Fn(F_fn_2059, E4344)})}), A.map_, {Fn(F_fn_2060, E4344)}), (!Truthy(LenN(uses_)) ? Do(F_html, {Tpl(918)}) : FVal(false))});
}

/* walk, line 5009 */
static FVal F_walk_12(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& v_ = C[0];
	if (IsArr(v_))
	{
		Send(v_, A.forEach_, {P0->V[1]});
	}
	else
	{
		if ((Truthy(v_) && IsType(v_, A.object_)))
		{
			if (Truthy(Get(v_, A.ask_)))
			{
				Put(P0->V[0], (Add(V(K[4777]), Get(v_, A.ask_))), (Add((T1 = GetAt(P0->V[0], (Add(V(K[4777]), Get(v_, A.ask_)))), Truthy(T1) ? T1 : FVal(0.)), FVal(1.))));
			}
			if (IsType(Get(v_, A.do_), A.string_))
			{
				Put(P0->V[0], (Add(V(K[4778]), Get(v_, A.do_))), (Add((T2 = GetAt(P0->V[0], (Add(V(K[4778]), Get(v_, A.do_)))), Truthy(T2) ? T2 : FVal(0.)), FVal(1.))));
			}
			Send(Values(v_), A.forEach_, {P0->V[1]});
		}
	}
	return FVal();
}

/* line 5009 */
static FVal F_fn_2061(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4368 = NewEnv(P0, 2);
	E4368->V[0] = NewObj();
	E4368->V[1] = Fn(F_walk_12, E4368);
	for (FKeyIter Q1(P->KINDS_); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			if (!Is(k_, A.loc_))
			{
				Send(Do(F_all, {k_}), A.forEach_, {E4368->V[1]});
			}
		}
	}
	return E4368->V[0];
}

/* line 5009 */
static FVal F_fn_2063(const FCall& C)
{
	const FVal& __ = C[0];
	const FVal& x_ = C[1];
	return (Add((Add(V(K[4787]), Do(F_words, {(Is(x_, A.cmp_) ? V(A.amount_) : x_)}))), V(K[4667])));
}

/* line 5009 */
static FVal F_fn_2062(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	FVal d_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(920), k_, Get(d_, A.mod_), Do(F_icon, {Get(GetAt(P->MOD_, Get(d_, A.mod_)), A.icon_)}), Get(d_, A.label_), k_, Send(Get(d_, A.say_), A.replace_, {Rx(40), Fn(F_fn_2063, P0)}), (T1 = Get(d_, A.host_), Truthy(T1) ? Do(F_html, {Tpl(921)}) : T1), Do(F_cx, {V(A.mono_), (Truthy(GetAt(P1->V[0], (Add(P0->V[0], k_)))) ? V(A.gold_) : V(A.dimmer_))}), (T2 = GetAt(P1->V[0], (Add(P0->V[0], k_))), Truthy(T2) ? T2 : FVal(0.))});
}

/* col, line 5009 */
static FVal F_col_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4372 = NewEnv(P0, 1);
	const FVal& t_ = C[0];
	const FVal& list_ = C[1];
	E4372->V[0] = C[2];
	const FVal& sub_ = C[3];
	return Do(F_html, {Tpl(919), t_, sub_, Send(Entries(list_), A.map_, {Fn(F_fn_2062, E4372)})});
}

/* VocabStage, line 5008 */
FVal F_VocabStage(const FCall& C)
{
	FEnvPtr E4367 = NewEnv(nullptr, 1);
	E4367->V[0] = Do(F_once, {V(A.vocab_), Fn(F_fn_2061, E4367)});
	FVal col_ = Fn(F_col_1, E4367);
	return Do(F_html, {Tpl(922), Call(col_, {V(A.Questions_), P->QUESTIONS_, V(K[4777]), V(K[4790])}), Call(col_, {V(A.Actions_), P->ACTIONS_, V(K[4778]), V(K[4791])})});
}

/* line 5016 */
static FVal F_fn_2064(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.title_, P0->V[0]);
	Put(d_, A.subject_, P0->V[1]);
	Put(d_, A.unit_, (Truthy(P0->V[2]) ? P0->V[2] : V(A.times_)));
	Put(d_, A.data_, NewObj());
	return FVal();
}

/* takeEvent, line 5013 */
FVal F_takeEvent(const FCall& C)
{
	FEnvPtr E4375 = NewEnv(nullptr, 3);
	const FVal& id_ = C[0];
	const FVal& name_ = C[1];
	const FVal Q1 = GetAt(GetAt(P->NATIVE_, Do(F_reporterOf, {name_})), name_);
	const FVal Q2 = AsList(Q1);
	E4375->V[0] = ItemAt(Q2, 0);
	E4375->V[1] = ItemAt(Q2, 1);
	E4375->V[2] = ItemAt(Q2, 2);
	if ((Same(id_, name_)))
	{
		return FVal();
	}
	if (Truthy(Do(F_rec, {V(A.event_), name_})))
	{
		return Do(F_go, {V(A.event_), name_});
	}
	if (Truthy(Do(F_renameId, {V(A.event_), id_, name_})))
	{
		Do(F_change, {V(A.event_), name_, (Add(V(K[2565]), E4375->V[0])), Fn(F_fn_2064, E4375)});
	}
	return FVal();
}

/* line 5020 */
static FVal F_fn_2066(const FCall& C)
{
	const FVal& c_ = C[0];
	return Send(c_, A.toLowerCase_, {});
}

/* line 5020 */
static FVal F_fn_2065(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return Send(Do(F_planText, {a_}), A.replace_, {Rx(9), Fn(F_fn_2066, P0)});
}

/* line 5022 */
static FVal F_fn_2068(const FCall& C)
{
	const FVal& e_ = C[0];
	return Get(e_, A.from_);
}

/* line 5022 */
static FVal F_fn_2070(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal((Same(GetAt(o_, 0.), P0->V[0])));
}

/* line 5022 */
static FVal F_fn_2069(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4382 = NewEnv(P0, 1);
	E4382->V[0] = C[0];
	return (Truthy(E4382->V[0]) ? FVal(!Truthy(Send(P0->V[0], A.some_, {Fn(F_fn_2070, E4382)}))) : E4382->V[0]);
}

/* line 5022 */
static FVal F_fn_2071(const FCall& C)
{
	const FVal& v_ = C[0];
	return Arr({v_, Do(F_title, {v_})});
}

/* line 5022 */
static FVal F_fn_2067(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4380 = NewEnv(P0, 1);
	E4380->V[0] = C[0];
	return FArrB().Spread(E4380->V[0]).Spread(Send(Send(Do(F_uniq, {Send(Do(F_all, {V(A.event_)}), A.map_, {Fn(F_fn_2068, E4380)})}), A.filter_, {Fn(F_fn_2069, E4380)}), A.map_, {Fn(F_fn_2071, E4380)})).End();
}

/* line 5022 */
static FVal F_fn_2072(const FCall& C)
{
	const FVal& m_ = C[0];
	return Get(m_, A.no_);
}

/* line 5022 */
static FVal F_fn_2073(const FCall& C)
{
	const FVal& m_ = C[0];
	return Arr({Get(m_, A.id_), Get(m_, A.title_)});
}

/* line 5022 */
static FVal F_fn_2075(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_takeEvent, {P1->V[1], P0->V[0]});
}

/* line 5022 */
static FVal F_fn_2074(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4387 = NewEnv(P0, 1);
	E4387->V[0] = C[0];
	return Do(F_html, {Tpl(929), E4387->V[0], Do(F_cx, {V(A.chip_), ((Same(E4387->V[0], P0->V[1])) ? V(A.on_) : FVal(false))}), Fn(F_fn_2075, E4387), GetAt(GetAt(GetAt(P->NATIVE_, Get(P0->V[2], A.from_)), E4387->V[0]), 0.)});
}

/* line 5024 */
static FVal F_fn_2076(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& d_ = C[0];
	const FVal& v_ = C[1];
	if (Is(v_, A.time_))
	{
		(T1 = d_, T2 = Get(T1, A.seconds_), IsNil(T2) ? Put(T1, A.seconds_, FVal(3600.)) : T2);
	}
	else
	{
		(T3 = d_, T4 = Get(T3, A.at_), IsNil(T4) ? Put(T3, A.at_, FVal(6.)) : T4);
	}
	return FVal();
}

/* line 5024 */
static FVal F_fn_2077(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.when_), v_, V(K[4839])});
}

/* RuleInspect, line 5018 */
FVal F_RuleInspect(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E4377 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E4377->V[0] = Get(Q1, A.kind_);
	E4377->V[1] = Get(Q1, A.id_);
	E4377->V[2] = Get(Q1, A.r_);
	FVal L_ = GetAt(Obj({{A.rule_, V(A.Rule_)}, {A.fact_, V(A.Fact_)}, {A.event_, V(A.Event_)}, {A.setting_, V(A.Setting_)}, {A.schedule_, V(A.Schedule_)}, {A.group_, V(A.Group_)}}), E4377->V[0]);
	return Do(F_html, {Tpl(923), P->InspHead_, Do(F_icon, {Get(GetAt(P->KINDS_, E4377->V[0]), A.icon_)}), Get(E4377->V[2], A.title_), L_, (Is(E4377->V[0], A.rule_) ? Do(F_html, {Tpl(924), P->Section_, (Truthy(Get(E4377->V[2], A.settle_)) ? Get(E4377->V[2], A.description_) : Do(F_html, {Tpl(925), Do(F_condText, {Get(E4377->V[2], A.when_)}), (T2 = Send(Send((T1 = Get(E4377->V[2], A.do_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_2065, E4377)}), A.join_, {V(K[4795])}), Truthy(T2) ? T2 : V(A.nothing_))})), P->Section_, P->Section_, P->Section_}) : FVal(false)), (Is(E4377->V[0], A.fact_) ? Do(F_html, {Tpl(926), P->Section_, P->NumF_, E4377->V[0], E4377->V[1], FVal(0.), P->NumF_, E4377->V[0], E4377->V[1], FVal(0.), P->NumF_, E4377->V[0], E4377->V[1], FVal(10.), P->Section_, P->Section_, P->PickF_, E4377->V[0], E4377->V[1], Arr({Arr({V(A.player_), V(K[3769]), V(K[5]), V(A.user_)}), Arr({V(A.group_), V(K[4540]), V(K[5]), V(A.users_)}), Arr({V(A.world_), V(K[4802]), V(K[5]), V(A.globe_)})}), P->PickF_, E4377->V[0], E4377->V[1], Arr({Arr({V(A.everyone_), V(A.Everybody_), V(K[5]), V(A.users_)}), Arr({V(A.owner_), V(K[3514]), V(K[5]), V(A.user_)}), Arr({V(A.server_), V(K[3515]), V(K[5]), V(A.eyeoff_)})}), P->Section_}) : FVal(false)), (Is(E4377->V[0], A.event_) ? Do(F_html, {Tpl(927), P->Section_, P->PickF_, E4377->V[0], E4377->V[1], Call(Fn(F_fn_2067, E4377), {FArrB().Add(Arr({V(A.game_), V(K[4807])})).Spread(Send(Send(P->MODULES_, A.filter_, {Fn(F_fn_2072, E4377)}), A.map_, {Fn(F_fn_2073, E4377)})).End()}), (T3 = GetAt(P->NATIVE_, Get(E4377->V[2], A.from_)), Truthy(T3) ? Do(F_html, {Tpl(928), P->Field_, Send(Keys(GetAt(P->NATIVE_, Get(E4377->V[2], A.from_))), A.map_, {Fn(F_fn_2074, E4377)}), P->Field_}) : T3), P->TextF_, E4377->V[0], E4377->V[1], P->PickF_, E4377->V[0], E4377->V[1], Arr({Arr({V(K[5]), V(A.None_)}), Arr({V(A.place_), V(K[4809])}), Arr({V(A.owner_), V(K[4810])}), Arr({V(A.person_), V(K[4811])}), Arr({V(A.object_), V(K[4812])}), Arr({V(A.item_), V(K[4813])}), Arr({V(A.action_), V(K[4814])}), Arr({V(A.entry_), V(K[4815])}), Arr({V(A.rank_), V(K[4816])}), Arr({V(A.attribute_), V(K[4817])}), Arr({V(A.effect_), V(K[4818])}), Arr({V(A.use_), V(K[4819])}), Arr({V(A.loot_), V(K[4820])}), Arr({V(A.dialogue_), V(K[4821])}), Arr({V(A.quest_), V(K[4822])}), Arr({V(A.fact_), V(K[4823])}), Arr({V(A.encounter_), V(K[4824])})}), P->Section_}) : FVal(false)), (Is(E4377->V[0], A.setting_) ? Do(F_html, {Tpl(930), P->Section_, P->NumF_, E4377->V[0], E4377->V[1], P->NumF_, E4377->V[0], E4377->V[1], P->TextF_, E4377->V[0], E4377->V[1], P->Section_}) : FVal(false)), (Is(E4377->V[0], A.schedule_) ? Do(F_html, {Tpl(931), P->Section_, P->PickF_, E4377->V[0], E4377->V[1], Arr({Arr({V(A.day_), V(K[4835])}), Arr({V(A.time_), V(K[4836])})}), Fn(F_fn_2076, E4377), (Is(Get(E4377->V[2], A.every_), A.day_) ? Do(F_html, {Tpl(932), P->NumF_, E4377->V[0], E4377->V[1], FVal(0.), FVal(23.), FVal(6.)}) : Do(F_html, {Tpl(933), P->NumF_, E4377->V[0], E4377->V[1], FVal(1.)})), P->NumF_, E4377->V[0], E4377->V[1], FVal(0.), FVal(0.), P->NumF_, E4377->V[0], E4377->V[1], FVal(1.), FVal(1.), P->Section_, P->Section_, P->CondEdit_, Get(E4377->V[2], A.when_), Obj({{A.w_, Get(P->S_, A.world_)}, {A.who_, Get(Get(P->S_, A.world_), A.who_)}}), Fn(F_fn_2077, E4377), P->Section_}) : FVal(false)), (Is(E4377->V[0], A.group_) ? Do(F_html, {Tpl(934), P->Section_, P->NumF_, E4377->V[0], E4377->V[1], FVal(1.), FVal(8.), P->Section_}) : FVal(false)), P->UsesSect_, E4377->V[0], E4377->V[1]});
}

/* views, line 5027 */
static FVal F_views_6(const FCall& C)
{
	const FVal& k_ = C[0];
	return (Is(k_, A.rule_) ? Arr({Arr({V(A.rule_), V(A.Rule_), V(A.scale_)}), Arr({V(A.vocab_), V(A.Vocabulary_), V(A.book_), V(K[4842])})}) : Arr({Arr({V(A.rule_), Do(F_title, {k_})})}));
}

/* Stage, line 5027 */
static FVal F_Stage_3(const FCall& C)
{
	const FVal& p_ = C[0];
	return (Is(Get(p_, A.view_), A.vocab_) ? Do(F_html, {Tpl(935), P->VocabStage_}) : (Is(Get(p_, A.kind_), A.rule_) ? Do(F_html, {Tpl(936), P->RuleStage_, p_}) : (Is(Get(p_, A.kind_), A.setting_) ? Do(F_html, {Tpl(937), P->SettingStage_, p_}) : (Is(Get(p_, A.kind_), A.schedule_) ? Do(F_html, {Tpl(938), P->ScheduleStage_, p_}) : Do(F_html, {Tpl(939), P->SmallStage_, p_})))));
}

/* has, line 5038 */
static FVal F_has_19(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& id_ = C[0];
	return FVal((Gt((T1 = GetAt(P0->V[1], id_), Truthy(T1) ? T1 : FVal(0.)), 0.)));
}

/* line 5038 */
static FVal F_fn_2078(const FCall& C)
{
	return NewObj();
}

/* line 5038 */
static FVal F_fn_2079(const FCall& C)
{
	return NewObj();
}

/* costs, line 5039 */
static FVal F_costs_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return FVal((Gt(Do(F_priceOf, {P0->V[0], GetAt(P0->V[3], v_), FVal(0.)}), 0.)));
}

/* line 5039 */
static FVal F_fn_2080(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	FVal price_ = Do(F_priceOf, {P1->V[0], GetAt(P1->V[3], s_), P0->V[0]});
	if ((Gt(price_, 0.)))
	{
		Step(P0->V[0], 1, false);
	}
	return Obj({{A.id_, s_}, {A.price_, price_}});
}

/* priced, line 5039 */
static FVal F_priced_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4406 = NewEnv(P0, 1);
	const FVal& steps_ = C[0];
	E4406->V[0] = P0->V[2];
	return Send(steps_, A.map_, {Fn(F_fn_2080, E4406)});
}

/* chain, line 5040 */
static FVal F_chain_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FVal q_ = C[0];
	FVal z_ = C[1];
	FVal o_ = NewArr();
	while ((!IsNil(q_) && !Truthy(Call(P0->V[4], {q_}))))
	{
		Send(o_, A.unshift_, {q_});
		(T1 = (T2 = GetAt(GetAt(P0->V[5], z_), q_), Truthy(T2) ? T2 : NewArr()), T1 = AsList(T1), q_ = ItemAt(T1, 0), z_ = ItemAt(T1, 1), T1);
	}
	return o_;
}

/* line 5043 */
static FVal F_fn_2081(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return (!Truthy(Call(P0->V[4], {v_})) ? Do(F_gateOpen, {GetAt(P0->V[3], v_)}) : FVal(false));
}

/* line 5056 */
static FVal F_fn_2082(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.price_);
}

/* line 5057 */
static FVal F_fn_2083(const FCall& C)
{
	FVal T1;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return (T1 = FVal((Num(Get(a_, A.cost_)) - Num(Get(b_, A.cost_)))), Truthy(T1) ? T1 : FVal((LenN(Get(a_, A.steps_)) - LenN(Get(b_, A.steps_)))));
}

/* routesTo, line 5037 */
FVal F_routesTo(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E4401 = NewEnv(nullptr, 6);
	E4401->V[0] = C[0];
	const FVal& target_ = C[1];
	E4401->V[1] = C[2];
	E4401->V[2] = C[3];
	E4401->V[3] = Get(E4401->V[0], A.nodes_);
	E4401->V[4] = Fn(F_has_19, E4401);
	double max_ = LenN(Keys(E4401->V[3]));
	FVal best_ = Send(Do(F_range, {FVal((max_ + 1.))}), A.map_, {Fn(F_fn_2078, E4401)});
	E4401->V[5] = Send(Do(F_range, {FVal((max_ + 1.))}), A.map_, {Fn(F_fn_2079, E4401)});
	FVal costs_ = Fn(F_costs_1, E4401);
	FVal priced_ = Fn(F_priced_1, E4401);
	FVal chain_ = Fn(F_chain_1, E4401);
	if (Truthy(Call(E4401->V[4], {target_})))
	{
		return ((Gt((T1 = Get(GetAt(E4401->V[3], target_), A.ranks_), Truthy(T1) ? T1 : FVal(1.)), GetAt(E4401->V[1], target_))) ? Arr({Obj({{A.steps_, Arr({Obj({{A.id_, target_}, {A.price_, Do(F_priceOf, {E4401->V[0], GetAt(E4401->V[3], target_), E4401->V[2]})}})})}, {A.cost_, Do(F_priceOf, {E4401->V[0], GetAt(E4401->V[3], target_), E4401->V[2]})}})}) : NewArr());
	}
	for (FKeyIter Q1(E4401->V[3]); Q1.Next();)
	{
		FVal id_ = Q1.Value;
		{
			if (Truthy(Call(E4401->V[4], {id_})))
			{
				Put(GetAt(best_, 0.), id_, FVal(0.));
			}
		}
	}
	FVal ends_ = NewArr();
	FVal open_ = Send(Keys(E4401->V[3]), A.filter_, {Fn(F_fn_2081, E4401)});
	{
		double k_ = 0.;
		for (; (k_ <= max_); void((k_++)))
		{
			{
				FVal more_ = FVal(true);
				for (; Truthy(more_); )
				{
					(more_ = FVal(false));
					for (FIter Q2(open_); Q2.Next();)
					{
						FVal v_ = Q2.Value;
						double z_ = (Truthy(Call(costs_, {v_})) ? (k_ - 1.) : k_);
						if ((z_ < 0.))
						{
							continue;
						}
						FVal p_ = Do(F_priceOf, {E4401->V[0], GetAt(E4401->V[3], v_), (Add(E4401->V[2], FVal(z_)))});
						FVal old_ = (T2 = GetAt(GetAt(best_, k_), v_), IsNil(T2) ? FVal(Endless) : T2);
						FVal b_ = ((Truthy(Get(GetAt(E4401->V[3], v_), A.entry_)) && (z_ == 0.)) ? p_ : FVal(Endless));
						FVal f_ = NewArr();
						for (FIter Q3(Do(F_nextTo, {E4401->V[0], v_})); Q3.Next();)
						{
							FVal u_ = Q3.Value;
							FVal c_ = GetAt(GetAt(best_, z_), u_);
							if (((!IsUndef(c_) && (Lt((Add(c_, p_)), b_))) && !Truthy(Send(Call(chain_, {u_, FVal(z_)}), A.includes_, {v_}))))
							{
								(b_ = (Add(c_, p_)));
								(f_ = Arr({u_, FVal(z_)}));
							}
						}
						if ((Lt(b_, old_)))
						{
							Put(GetAt(best_, k_), v_, b_);
							Put(GetAt(E4401->V[5], k_), v_, f_);
							(more_ = FVal(true));
						}
					}
				}
			}
		}
	}
	if (Truthy(Do(F_gateOpen, {GetAt(E4401->V[3], target_)})))
	{
		if (Truthy(Get(GetAt(E4401->V[3], target_), A.entry_)))
		{
			Send(ends_, A.push_, {Obj({{A.via_, V(K[5])}, {A.steps_, Call(priced_, {Arr({target_})})}})});
		}
		{
			double k_ = 0.;
			for (; (k_ <= max_); void((k_++)))
			{
				for (FIter Q4(Do(F_nextTo, {E4401->V[0], target_})); Q4.Next();)
				{
					FVal u_ = Q4.Value;
					{
						if (!IsUndef(GetAt(GetAt(best_, k_), u_)))
						{
							FVal way_ = Call(chain_, {u_, FVal(k_)});
							if (!Truthy(Send(way_, A.includes_, {target_})))
							{
								Send(ends_, A.push_, {Obj({{A.via_, u_}, {A.steps_, Call(priced_, {FArrB().Spread(way_).Add(target_).End()})}})});
							}
						}
					}
				}
			}
		}
	}
	for (FIter Q5(ends_); Q5.Next();)
	{
		FVal e_ = Q5.Value;
		{
			Put(e_, A.cost_, Do(F_sum, {Send(Get(e_, A.steps_), A.map_, {Fn(F_fn_2082, E4401)})}));
		}
	}
	FVal seen_ = NewSet(FVal());
	FVal out_ = NewArr();
	for (FIter Q6(Send(ends_, A.sort_, {Fn(F_fn_2083, E4401)})); Q6.Next();)
	{
		FVal e_ = Q6.Value;
		FVal key_ = (Add((Add(Get(GetAt(Get(e_, A.steps_), 0.), A.id_), V(K[19]))), Get(e_, A.via_)));
		if (Truthy(Send(seen_, A.has_, {key_})))
		{
			continue;
		}
		Send(seen_, A.add_, {key_});
		Send(out_, A.push_, {e_});
		if ((LenN(out_) > 2.))
		{
			break;
		}
	}
	return out_;
}

/* line 5061 */
static FVal F_fn_2084(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal(((Gt(GetAt(P0->V[1], k_), 0.)) && !Truthy(Send(P0->V[2], A.includes_, {k_}))));
}

/* line 5061 */
static FVal F_fn_2085(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& k_ = C[0];
	return (T1 = GetAt(Get(P0->V[0], A.nodes_), k_), IsNil(T1) ? FVal() : Get(T1, A.entry_));
}

/* line 5061 */
static FVal F_fn_2086(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return Send(P0->V[3], A.has_, {n_});
}

/* line 5061 */
static FVal F_fn_2087(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal(!Truthy(Send(P0->V[3], A.has_, {k_})));
}

/* strandedBy, line 5061 */
FVal F_strandedBy(const FCall& C)
{
	FEnvPtr E4431 = NewEnv(nullptr, 4);
	E4431->V[0] = C[0];
	E4431->V[1] = C[1];
	E4431->V[2] = C[2];
	FVal left_ = Send(Keys(E4431->V[1]), A.filter_, {Fn(F_fn_2084, E4431)});
	E4431->V[3] = NewSet(Send(left_, A.filter_, {Fn(F_fn_2085, E4431)}));
	{
		FVal grow_ = FVal(true);
		for (; Truthy(grow_); )
		{
			(grow_ = FVal(false));
			for (FIter Q1(left_); Q1.Next();)
			{
				FVal k_ = Q1.Value;
				{
					if ((!Truthy(Send(E4431->V[3], A.has_, {k_})) && Truthy(Send(Do(F_nextTo, {E4431->V[0], k_}), A.some_, {Fn(F_fn_2086, E4431)}))))
					{
						Send(E4431->V[3], A.add_, {k_});
						(grow_ = FVal(true));
					}
				}
			}
		}
	}
	return Send(left_, A.filter_, {Fn(F_fn_2087, E4431)});
}

/* line 5064 */
static FVal F_fn_2088(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.id_);
}

/* line 5064 */
static FVal F_fn_2089(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return GetAt(Get(P0->V[2], A.own_), k_);
}

/* line 5064 */
static FVal F_fn_2090(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.id_);
}

/* line 5065 */
static FVal F_fn_2092(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	return GetAt(Get(P1->V[2], A.own_), x_);
}

/* line 5065 */
static FVal F_fn_2093(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), Get(P0->V[0], A.id_))));
}

/* line 5065 */
static FVal F_fn_2094(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return Do(F_html, {Tpl(942), z_, ((Lt(z_, P0->V[1])) ? V(A.y_) : V(K[5]))});
}

/* line 5065 */
static FVal F_fn_2091(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	FEnvPtr E4445 = NewEnv(P0, 2);
	E4445->V[0] = C[0];
	E4445->V[1] = (T1 = GetAt(Get(P0->V[2], A.own_), Get(E4445->V[0], A.id_)), Truthy(T1) ? T1 : FVal(0.));
	double big_ = (Truthy(Get(E4445->V[0], A.capstone_)) ? 82. : 60.);
	FVal near_ = (T2 = (Truthy(E4445->V[1]) ? E4445->V[1] : Get(E4445->V[0], A.entry_)), Truthy(T2) ? T2 : Send(Do(F_nextTo, {P0->V[1], Get(E4445->V[0], A.id_)}), A.some_, {Fn(F_fn_2092, E4445)}));
	FVal open_ = (Truthy(near_) ? Do(F_gateOpen, {E4445->V[0]}) : near_);
	FVal i_ = (Truthy(P0->V[4]) ? Send(Get(P0->V[4], A.steps_), A.findIndex_, {Fn(F_fn_2093, E4445)}) : FVal((-1.)));
	return Obj({{A.id_, Get(E4445->V[0], A.id_)}, {A.x_, FVal((Num(Get(E4445->V[0], A.x_)) - (big_ / 2.)))}, {A.y_, FVal((Num(Get(E4445->V[0], A.y_)) - (big_ / 2.)))}, {A.w_, FVal(big_)}, {A.sel_, FVal((Same(Get(P0->V[2], A.pick_), Get(E4445->V[0], A.id_))))}, {A.tone_, (Truthy(E4445->V[1]) ? V(K[387]) : (Truthy(Send(P0->V[5], A.has_, {Get(E4445->V[0], A.id_)})) ? V(K[4426]) : V(K[4843])))}, {A.el_, Do(F_html, {Tpl(940), (Add(V(K[4847]), Get(E4445->V[0], A.id_))), Do(F_cx, {V(A.rank_), (Truthy(E4445->V[1]) ? V(A.own_) : E4445->V[1]), (T3 = (!Truthy(E4445->V[1]) ? open_ : FVal(false)), Truthy(T3) ? V(A.near_) : T3), (T4 = Send(P0->V[5], A.has_, {Get(E4445->V[0], A.id_)}), Truthy(T4) ? V(A.path_) : T4), (T5 = Get(E4445->V[0], A.capstone_), Truthy(T5) ? V(A.cap_) : T5)}), Cat({V(K[2213]), FVal(big_), V(K[2214]), FVal(big_), V(A.px_)}), (Truthy(Get(P0->V[2], A.pick_)) ? FVal() : Get(E4445->V[0], A.title_)), P->NodeArt_, E4445->V[0], FVal((Truthy(Get(E4445->V[0], A.capstone_)) ? 48. : 34.)), FVal(((!Truthy(E4445->V[1]) && !Truthy(open_)) && !Truthy(Send(P0->V[5], A.has_, {Get(E4445->V[0], A.id_)})))), ((Gt((T6 = Get(E4445->V[0], A.ranks_), Truthy(T6) ? T6 : FVal(1.)), 1.)) ? Do(F_html, {Tpl(941), Send(Do(F_range, {Get(E4445->V[0], A.ranks_)}), A.map_, {Fn(F_fn_2094, E4445)})}) : FVal(false)), ((Ge(i_, 0.)) ? Do(F_html, {Tpl(943), (Add(i_, FVal(1.)))}) : FVal(false)), (T8 = (T7 = Get(E4445->V[0], A.only_when_), Truthy(T7) ? FVal(!Truthy(Do(F_gateOpen, {E4445->V[0]}))) : T7), Truthy(T8) ? Do(F_html, {Tpl(944), Do(F_icon, {V(A.lock_), V(A.s_)})}) : T8), Get(E4445->V[0], A.title_)})}});
}

/* d, line 5066 */
static FVal F_d_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10;
	FVal A_ = GetAt(Get(P1->V[1], A.nodes_), P0->V[0]);
	FVal B_ = GetAt(Get(P1->V[1], A.nodes_), P0->V[1]);
	FVal f_ = (T1 = GetAt(P->BOARDS_, (Add(V(K[4851]), P1->V[0]))), IsNil(T1) ? FVal() : (!CanSend(T1, A.off_) ? FVal() : Send(T1, A.off_, {P0->V[0]})));
	FVal g_ = (T2 = GetAt(P->BOARDS_, (Add(V(K[4851]), P1->V[0]))), IsNil(T2) ? FVal() : (!CanSend(T2, A.off_) ? FVal() : Send(T2, A.off_, {P0->V[1]})));
	return Cat({V(A.M_), (Add(Get(A_, A.x_), (T4 = (T3 = f_, IsNil(T3) ? FVal() : Get(T3, A.dx_)), Truthy(T4) ? T4 : FVal(0.)))), V(K[6]), (Add(Get(A_, A.y_), (T6 = (T5 = f_, IsNil(T5) ? FVal() : Get(T5, A.dy_)), Truthy(T6) ? T6 : FVal(0.)))), V(A.L_), (Add(Get(B_, A.x_), (T8 = (T7 = g_, IsNil(T7) ? FVal() : Get(T7, A.dx_)), Truthy(T8) ? T8 : FVal(0.)))), V(K[6]), (Add(Get(B_, A.y_), (T10 = (T9 = g_, IsNil(T9) ? FVal() : Get(T9, A.dy_)), Truthy(T10) ? T10 : FVal(0.))))});
}

/* line 5066 */
static FVal F_fn_2095(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4449 = NewEnv(P0, 2);
	const FVal Q1 = AsList(C[0]);
	E4449->V[0] = ItemAt(Q1, 0);
	E4449->V[1] = ItemAt(Q1, 1);
	const FVal& i_ = C[1];
	FVal p_ = Send(P0->V[6], A.indexOf_, {E4449->V[0]});
	FVal q_ = Send(P0->V[6], A.indexOf_, {E4449->V[1]});
	FVal lit_ = FVal((((Ge(p_, 0.)) && (Ge(q_, 0.))) && (FMath::Abs((Num(p_) - Num(q_))) == 1.)));
	return Obj({{A.id_, (Add(V(A.l_), i_))}, {A.a_, E4449->V[0]}, {A.b_, E4449->V[1]}, {A.sel_, FVal((Same(Get(P0->V[2], A.link_), i_)))}, {A.cls_, Do(F_cx, {(Truthy(lit_) ? V(A.live_) : ((Truthy(GetAt(Get(P0->V[2], A.own_), E4449->V[0])) && Truthy(GetAt(Get(P0->V[2], A.own_), E4449->V[1]))) ? V(A.ownw_) : V(A.faint_)))})}, {A.d_, Fn(F_d_2, E4449)}});
}

/* up, line 5067 */
static FVal F_up_12(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.track_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* line 5067 */
static FVal F_fn_2096(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.nodes_), Put(T1, P0->V[1], Obj({{A.id_, P0->V[1]}, {A.title_, V(K[4853])}, {A.x_, FVal((JsRound((Num(Get(P0->V[0], A.x_)) / 10.)) * 10.))}, {A.y_, FVal((JsRound((Num(Get(P0->V[0], A.y_)) / 10.)) * 10.))}, {A.weight_, FVal(1.)}, {A.ranks_, FVal(1.)}, {A.desk_, Obj({{A.glyph_, V(A.star_)}, {A.tone_, V(A.gold_)}})}})));
	if (Truthy(Get(P1->V[2], A.pick_)))
	{
		Send(Get(d_, A.links_), A.push_, {Arr({Get(P1->V[2], A.pick_), P0->V[1]})});
	}
	return FVal();
}

/* add, line 5067 */
static FVal F_add_25(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4452 = NewEnv(P0, 2);
	E4452->V[0] = C[0];
	double k_ = 1.;
	while (Truthy(GetAt(Get(P0->V[1], A.nodes_), (Add(V(A.rank__), FVal(k_))))))
	{
		(k_++);
	}
	E4452->V[1] = (Add(V(A.rank__), FVal(k_)));
	Call(P0->V[7], {V(K[4852]), Fn(F_fn_2096, E4452)});
	Do(F_setUi, {V(A.track_), P0->V[0], Obj({{A.pick_, E4452->V[1]}})});
	return FVal();
}

/* line 5068 */
static FVal F_fn_2098(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return FVal(!Truthy(Send(l_, A.includes_, {P0->V[0]})));
}

/* line 5068 */
static FVal F_fn_2097(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	(Del(Get(d_, A.nodes_), P0->V[0]));
	Put(d_, A.links_, Send(Get(d_, A.links_), A.filter_, {Fn(F_fn_2098, P0)}));
	return FVal();
}

/* drop, line 5068 */
static FVal F_drop_22(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4454 = NewEnv(P0, 1);
	E4454->V[0] = C[0];
	Call(P0->V[7], {(Add(V(K[301]), Get(GetAt(Get(P0->V[1], A.nodes_), E4454->V[0]), A.title_))), Fn(F_fn_2097, E4454)});
	Do(F_setUi, {V(A.track_), P0->V[0], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 5069 */
static FVal F_fn_2099(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& l_ = C[0];
	return Do(F_setUi, {V(A.track_), P0->V[0], Obj({{A.pick_, (T1 = GetAt(l_, (LenN(l_) - 1.)), Truthy(T1) ? T1 : Null)}, {A.alt_, FVal(0.)}, {A.link_, Null}})});
}

/* line 5069 */
static FVal F_fn_2100(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	return Do(F_setUi, {V(A.track_), P0->V[0], Obj({{A.link_, FVal(Num(Send(w_, A.slice_, {FVal(1.)})))}, {A.pick_, Null}})});
}

/* line 5069 */
static FVal F_fn_2102(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	for (FIter Q1(P0->V[0]); Q1.Next();)
	{
		FVal m_ = Q1.Value;
		FVal n_ = GetAt(Get(d_, A.nodes_), Get(m_, A.id_));
		double big_ = (Truthy(Get(n_, A.capstone_)) ? 82. : 60.);
		Put(n_, A.x_, FVal(JsRound(Num((Add(Get(m_, A.x_), FVal((big_ / 2.))))))));
		Put(n_, A.y_, FVal(JsRound(Num((Add(Get(m_, A.y_), FVal((big_ / 2.))))))));
	}
	return FVal();
}

/* line 5069 */
static FVal F_fn_2101(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4459 = NewEnv(P0, 1);
	E4459->V[0] = C[0];
	return Call(P0->V[7], {V(K[4856]), Fn(F_fn_2102, E4459), V(A.mv_)});
}

/* line 5069 */
static FVal F_fn_2105(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& l_ = C[0];
	return (T1 = Send(l_, A.includes_, {P0->V[0]}), Truthy(T1) ? Send(l_, A.includes_, {P0->V[1]}) : T1);
}

/* line 5069 */
static FVal F_fn_2104(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	FVal i_ = Send(Get(d_, A.links_), A.findIndex_, {Fn(F_fn_2105, P0)});
	if ((Ge(i_, 0.)))
	{
		Send(Get(d_, A.links_), A.splice_, {i_, FVal(1.)});
	}
	else
	{
		Send(Get(d_, A.links_), A.push_, {Arr({P0->V[0], P0->V[1]})});
	}
	return FVal();
}

/* line 5069 */
static FVal F_fn_2103(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4463 = NewEnv(P0, 2);
	E4463->V[0] = C[0];
	const FVal& __ = C[1];
	E4463->V[1] = C[2];
	const FVal& p_ = C[3];
	return (Truthy(E4463->V[1]) ? Call(P0->V[7], {V(K[4857]), Fn(F_fn_2104, E4463)}) : (Truthy(p_) ? Call(P0->V[8], {p_}) : p_));
}

/* act, line 5069 */
static FVal F_act_147(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[9], {P0->V[1]});
}

/* act, line 5069 */
static FVal F_act_148(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[8], {P0->V[0]});
}

/* line 5069 */
static FVal F_fn_2106(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4466 = NewEnv(P0, 2);
	E4466->V[0] = C[0];
	E4466->V[1] = C[1];
	const FVal& scr_ = C[2];
	return Do(F_menu, {scr_, (Truthy(E4466->V[1]) ? Arr({Obj({{A.label_, V(A.Remove_)}, {A.icon_, V(A.trash_)}, {A.danger_, FVal(true)}, {A.act_, Fn(F_act_147, E4466)}})}) : Arr({Obj({{A.label_, V(K[4858])}, {A.icon_, V(A.plus_)}, {A.act_, Fn(F_act_148, E4466)}})}))});
}

/* line 5069 */
static FVal F_fn_2108(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.links_), A.splice_, {Get(P0->V[2], A.link_), FVal(1.)});
	return FVal();
}

/* line 5069 */
static FVal F_fn_2107(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	const FVal& sel_ = C[1];
	if ((Is(Get(e_, A.key_), A.Delete_) || Is(Get(e_, A.key_), A.Backspace_)))
	{
		Send(e_, A.preventDefault_, {});
		Send(e_, A.stopPropagation_, {});
		if (!IsNil(Get(P0->V[2], A.link_)))
		{
			Call(P0->V[7], {V(K[4859]), Fn(F_fn_2108, P0)});
			Do(F_setUi, {V(A.track_), P0->V[0], Obj({{A.link_, Null}})});
		}
		else
		{
			if (Truthy(GetAt(sel_, 0.)))
			{
				Call(P0->V[9], {GetAt(sel_, 0.)});
			}
		}
	}
	return FVal();
}

/* line 5070 */
static FVal F_fn_2109(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal n_ = (Truthy(P0->V[3]) ? P0->V[3] : GetAt(Values(Get(P0->V[1], A.nodes_)), 0.));
	Call(P0->V[8], {Obj({{A.x_, (Add(Get(n_, A.x_), FVal(150.)))}, {A.y_, (Add(Get(n_, A.y_), FVal(60.)))}})});
	return FVal();
}

/* TreeStage, line 5063 */
FVal F_TreeStage(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E4441 = NewEnv(nullptr, 10);
	const FVal Q1 = C[0];
	E4441->V[0] = Get(Q1, A.id_);
	E4441->V[1] = Get(Q1, A.r_);
	E4441->V[2] = Do(F_treeUi, {E4441->V[0]});
	E4441->V[3] = (T1 = Get(E4441->V[2], A.pick_), Truthy(T1) ? GetAt(Get(E4441->V[1], A.nodes_), Get(E4441->V[2], A.pick_)) : T1);
	FVal routes_ = (Truthy(E4441->V[3]) ? Do(F_routesTo, {E4441->V[1], Get(E4441->V[2], A.pick_), Get(E4441->V[2], A.own_), Do(F_paidIn, {E4441->V[1], E4441->V[2]})}) : NewArr());
	E4441->V[4] = (T3 = GetAt(routes_, (T2 = Get(E4441->V[2], A.alt_), Truthy(T2) ? T2 : FVal(0.))), Truthy(T3) ? T3 : GetAt(routes_, 0.));
	E4441->V[5] = NewSet((Truthy(E4441->V[4]) ? Send(Get(E4441->V[4], A.steps_), A.map_, {Fn(F_fn_2088, E4441)}) : NewArr()));
	FVal first_ = (Truthy(E4441->V[4]) ? Send(Do(F_nextTo, {E4441->V[1], Get(GetAt(Get(E4441->V[4], A.steps_), 0.), A.id_)}), A.find_, {Fn(F_fn_2089, E4441)}) : E4441->V[4]);
	E4441->V[6] = (Truthy(E4441->V[4]) ? FArrB().Add(first_).Spread(Send(Get(E4441->V[4], A.steps_), A.map_, {Fn(F_fn_2090, E4441)})).End() : NewArr());
	FVal nodes_ = Send(Values(Get(E4441->V[1], A.nodes_)), A.map_, {Fn(F_fn_2091, E4441)});
	FVal wires_ = Send(Get(E4441->V[1], A.links_), A.map_, {Fn(F_fn_2095, E4441)});
	E4441->V[7] = Fn(F_up_12, E4441);
	E4441->V[8] = Fn(F_add_25, E4441);
	E4441->V[9] = Fn(F_drop_22, E4441);
	Put(P->TreeStage_, A.drop_, E4441->V[9]);
	return Do(F_html, {Tpl(945), P->Board_, (Add(V(K[4851]), E4441->V[0])), E4441->V[0], nodes_, wires_, FVal(1.6), FVal(10.), Obj({{A.top_, FVal(46.)}, {A.side_, FVal(60.)}, {A.bottom_, FVal(74.)}}), Fn(F_fn_2099, E4441), Fn(F_fn_2100, E4441), Fn(F_fn_2101, E4441), Fn(F_fn_2103, E4441), Fn(F_fn_2106, E4441), Fn(F_fn_2107, E4441), Do(F_html, {Tpl(946), Fn(F_fn_2109, E4441), Do(F_icon, {V(A.plus_)}), P->RecArt_, Do(F_rec, {V(A.item_), (T4 = Get(E4441->V[1], A.price_), IsNil(T4) ? FVal() : Get(T4, A.item_))}), FVal(22.), Do(F_fmt, {Get(E4441->V[2], A.wallet_)}), Do(F_plural, {Do(F_sum, {Values(Get(E4441->V[2], A.own_))}), V(A.rank_)})})});
}

/* line 5074 */
static FVal F_fn_2110(const FCall& C)
{
	const FVal& p_ = C[0];
	return Get(p_, A.price_);
}

/* line 5075 */
static FVal F_fn_2111(const FCall& C)
{
	FVal T1;
	const FVal& o_ = C[0];
	const FVal& s_ = C[1];
	return FObjB().Spread(o_).SetAt(Get(s_, A.id_), (Add((T1 = GetAt(o_, Get(s_, A.id_)), Truthy(T1) ? T1 : FVal(0.)), FVal(1.)))).End();
}

/* buy, line 5075 */
static FVal F_buy_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.track_), P0->V[0], Obj({{A.wallet_, FVal((Num(Get(P0->V[2], A.wallet_)) - Num(Get(P0->V[4], A.cost_))))}, {A.own_, Send(Get(P0->V[4], A.steps_), A.reduce_, {Fn(F_fn_2111, P0), FObjB().Spread(Get(P0->V[2], A.own_)).End()})}, {A.paid_, FArrB().Spread(Get(P0->V[2], A.paid_)).Spread(Get(P0->V[4], A.steps_)).End()}})});
}

/* line 5075 */
static FVal F_fn_2112(const FCall& C)
{
	FVal T1;
	const FVal& o_ = C[0];
	const FVal& p_ = C[1];
	return FObjB().Spread(o_).SetAt(Get(p_, A.id_), FVal(JsMax({0., (Num((T1 = GetAt(o_, Get(p_, A.id_)), Truthy(T1) ? T1 : FVal(0.))) - 1.)}))).End();
}

/* reset, line 5075 */
static FVal F_reset_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.track_), P0->V[0], Obj({{A.wallet_, FVal((Num((Add(Get(P0->V[2], A.wallet_), P0->V[6]))) - Num(P0->V[7])))}, {A.own_, Send(Get(P0->V[2], A.paid_), A.reduce_, {Fn(F_fn_2112, P0), FObjB().Spread(Get(P0->V[2], A.own_)).End()})}, {A.paid_, NewArr()}})});
}

/* line 5076 */
static FVal F_fn_2113(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(953), (Add(Get(s_, A.id_), i_)), P->NodeArt_, GetAt(Get(P0->V[1], A.nodes_), Get(s_, A.id_)), FVal(30.), Get(GetAt(Get(P0->V[1], A.nodes_), Get(s_, A.id_)), A.title_), P0->V[5], Do(F_fmt, {Get(s_, A.price_)}), ((Lt(i_, (LenN(Get(P0->V[4], A.steps_)) - 1.))) ? Do(F_html, {Tpl(954), Do(F_icon, {V(A.right_), V(A.s_)})}) : FVal(false))});
}

/* line 5076 */
static FVal F_fn_2115(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return Get(GetAt(Get(P1->V[1], A.nodes_), Get(s_, A.id_)), A.title_);
}

/* line 5076 */
static FVal F_fn_2116(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.track_), P1->V[0], Obj({{A.alt_, P0->V[0]}})});
}

/* line 5076 */
static FVal F_fn_2114(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4481 = NewEnv(P0, 1);
	const FVal& q_ = C[0];
	E4481->V[0] = C[1];
	return Do(F_html, {Tpl(955), E4481->V[0], Do(F_cx, {V(A.chip_), ((Same((T1 = Get(P0->V[2], A.alt_), Truthy(T1) ? T1 : FVal(0.)), E4481->V[0])) ? V(A.on_) : FVal(false))}), Send(Send(Get(q_, A.steps_), A.map_, {Fn(F_fn_2115, E4481)}), A.join_, {V(K[4795])}), Fn(F_fn_2116, E4481), (Truthy(E4481->V[0]) ? (Add(V(K[28]), Do(F_fmt, {FVal((Num(Get(q_, A.cost_)) - Num(Get(GetAt(P0->V[3], 0.), A.cost_))))}))) : V(A.cheapest_)), ((LenN(Get(q_, A.steps_)) > 1.) ? (Add(V(K[4884]), Get(GetAt(Get(P0->V[1], A.nodes_), Get(GetAt(Get(q_, A.steps_), 0.), A.id_)), A.title_))) : V(A.directly_))});
}

/* line 5077 */
static FVal F_fn_2117(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.track_), P0->V[0], Obj({{A.wallet_, v_}})});
}

/* line 5077 */
static FVal F_fn_2118(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.track_), P0->V[0], Obj({{A.earlier_, v_}})});
}

/* line 5079 */
static FVal F_fn_2120(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	for (FIter Q1(Do(F_sharers, {n_, P0->V[1], Get(n_, A.who_)})); Q1.Next();)
	{
		FVal o_ = Q1.Value;
		{
			Put(GetAt(Get(n_, A.owners_), o_), A.ranks_, FObjB().Spread(Get(GetAt(Get(n_, A.owners_), o_), A.ranks_)).SetAt(P0->V[0], FObjB().Spread(Get(P0->V[2], A.own_)).End()).End());
		}
	}
	return FVal();
}

/* line 5079 */
static FVal F_fn_2119(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Do(F_setWorld, {Fn(F_fn_2120, P0)});
	Do(F_toast, {Cat({Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(Get(P->S_, A.world_), A.who_)}), V(K[4895])})});
	return FVal();
}

/* RouteTab, line 5073 */
FVal F_RouteTab(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12;
	FEnvPtr E4474 = NewEnv(nullptr, 8);
	const FVal Q1 = C[0];
	E4474->V[0] = Get(Q1, A.id_);
	E4474->V[1] = Get(Q1, A.r_);
	E4474->V[2] = Do(F_treeUi, {E4474->V[0]});
	FVal t_ = (T1 = Get(E4474->V[2], A.pick_), Truthy(T1) ? GetAt(Get(E4474->V[1], A.nodes_), Get(E4474->V[2], A.pick_)) : T1);
	FVal before_ = Do(F_paidIn, {E4474->V[1], E4474->V[2]});
	E4474->V[3] = (Truthy(t_) ? Do(F_routesTo, {E4474->V[1], Get(E4474->V[2], A.pick_), Get(E4474->V[2], A.own_), before_}) : NewArr());
	E4474->V[4] = (T3 = GetAt(E4474->V[3], (T2 = Get(E4474->V[2], A.alt_), Truthy(T2) ? T2 : FVal(0.))), Truthy(T3) ? T3 : GetAt(E4474->V[3], 0.));
	E4474->V[5] = Do(F_html, {Tpl(947), P->RecArt_, Do(F_rec, {V(A.item_), (T4 = Get(E4474->V[1], A.price_), IsNil(T4) ? FVal() : Get(T4, A.item_))}), FVal(15.)});
	E4474->V[6] = Do(F_sum, {Send(Get(E4474->V[2], A.paid_), A.map_, {Fn(F_fn_2110, E4474)})});
	E4474->V[7] = FVal((Num((T5 = Get(E4474->V[1], A.reset_fee_), Truthy(T5) ? T5 : FVal(0.))) * LenN(Get(E4474->V[2], A.paid_))));
	FVal full_ = (Truthy(t_) ? FVal((Ge((T6 = GetAt(Get(E4474->V[2], A.own_), Get(E4474->V[2], A.pick_)), Truthy(T6) ? T6 : FVal(0.)), (T7 = Get(t_, A.ranks_), Truthy(T7) ? T7 : FVal(1.))))) : t_);
	FVal buy_ = Fn(F_buy_1, E4474);
	FVal reset_ = Fn(F_reset_1, E4474);
	return Do(F_html, {Tpl(948), (!Truthy(t_) ? Do(F_html, {Tpl(949)}) : (Truthy(full_) ? Do(F_html, {Tpl(950), Get(t_, A.title_)}) : (!Truthy(E4474->V[4]) ? Do(F_html, {Tpl(951), (Truthy(Do(F_gateOpen, {t_})) ? V(K[4873]) : (Add(V(K[4874]), Do(F_condText, {Get(t_, A.only_when_)}))))}) : Do(F_html, {Tpl(952), Send(Get(E4474->V[4], A.steps_), A.map_, {Fn(F_fn_2113, E4474)}), Do(F_fmt, {Get(E4474->V[4], A.cost_)}), FVal((Lt(Get(E4474->V[2], A.wallet_), Get(E4474->V[4], A.cost_)))), buy_, Do(F_icon, {V(A.coin_)}), ((Lt(Get(E4474->V[2], A.wallet_), Get(E4474->V[4], A.cost_))) ? Cat({Do(F_fmt, {FVal((Num(Get(E4474->V[4], A.cost_)) - Num(Get(E4474->V[2], A.wallet_))))}), V(K[4881])}) : ((LenN(Get(E4474->V[4], A.steps_)) > 1.) ? Cat({V(K[4882]), FVal(LenN(Get(E4474->V[4], A.steps_)))}) : V(K[4883]))), ((LenN(E4474->V[3]) > 1.) ? Send(E4474->V[3], A.map_, {Fn(F_fn_2114, E4474)}) : FVal(false))})))), P->Slider_, Get(E4474->V[2], A.wallet_), FVal(0.), FVal(5000.), FVal(10.), Fn(F_fn_2117, E4474), Do(F_fmt, {Get(E4474->V[2], A.wallet_)}), (T9 = (T8 = Get(E4474->V[1], A.price_), IsNil(T8) ? FVal() : Get(T8, A.across_)), Truthy(T9) ? Do(F_html, {Tpl(956), P->Slider_, Get(E4474->V[2], A.earlier_), FVal(0.), FVal(25.), FVal(1.), Fn(F_fn_2118, E4474), Get(E4474->V[2], A.earlier_)}) : T9), (Truthy(LenN(Get(E4474->V[2], A.paid_))) ? Do(F_html, {Tpl(957), Do(F_plural, {FVal(LenN(Get(E4474->V[2], A.paid_))), V(A.rank_)}), Do(F_fmt, {E4474->V[6]}), Do(F_fmt, {(T10 = Get(E4474->V[1], A.reset_fee_), Truthy(T10) ? T10 : FVal(0.))}), Do(F_fmt, {E4474->V[7]}), Do(F_cx, {V(A.mono_), (((Num(E4474->V[6]) - Num(E4474->V[7])) >= 0.) ? V(A.ok_) : V(A.bad_))}), Do(F_fmt, {FVal((Num(E4474->V[6]) - Num(E4474->V[7])))}), FVal(((Num((Add(Get(E4474->V[2], A.wallet_), E4474->V[6]))) - Num(E4474->V[7])) < 0.)), reset_, Do(F_icon, {V(A.undo_)})}) : Do(F_html, {Tpl(958)})), Do(F_same, {Get(E4474->V[2], A.own_), (T12 = (T11 = Get(GetAt(Get(Get(P->S_, A.world_), A.owners_), Get(Get(P->S_, A.world_), A.who_)), A.ranks_), IsNil(T11) ? FVal() : GetAt(T11, E4474->V[0])), Truthy(T12) ? T12 : NewObj())}), Fn(F_fn_2119, E4474), Do(F_icon, {V(A.check_)}), Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(Get(P->S_, A.world_), A.who_)})});
}

/* line 5081 */
static FVal F_fn_2121(const FCall& C)
{
	const FVal& n_ = C[0];
	return Get(n_, A.weight_);
}

/* line 5081 */
static FVal F_fn_2122(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(a_) - Num(b_)));
}

/* line 5082 */
static FVal F_fn_2123(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(960), w_, Cat({V(K[2617]), GetAt(P0->V[1], (Mod(Num(i_), 6.)))}), w_, Do(F_fmt, {Do(F_priceOf, {P0->V[0], Obj({{A.weight_, w_}}), FVal(0.)})})});
}

/* line 5082 */
static FVal F_fn_2125(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& k_ = C[0];
	return Arr({k_, Do(F_priceOf, {P1->V[0], Obj({{A.weight_, P0->V[0]}}), k_})});
}

/* line 5082 */
static FVal F_fn_2124(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4493 = NewEnv(P0, 1);
	E4493->V[0] = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.pts_, Send(Do(F_range, {FVal(31.)}), A.map_, {Fn(F_fn_2125, E4493)})}, {A.tone_, GetAt(P0->V[1], (Mod(Num(i_), 6.)))}, {A.name_, (Add(V(K[4901]), E4493->V[0]))}});
}

/* line 5082 */
static FVal F_fn_2126(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_fmt, {v_, FVal(0.)});
}

/* PricesTab, line 5081 */
FVal F_PricesTab(const FCall& C)
{
	FEnvPtr E4489 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	E4489->V[0] = Get(Q1, A.r_);
	FVal ws_ = Send(Do(F_uniq, {Send(Send(Values(Get(E4489->V[0], A.nodes_)), A.map_, {Fn(F_fn_2121, E4489)}), A.filter_, {W.Boolean_})}), A.sort_, {Fn(F_fn_2122, E4489)});
	E4489->V[1] = Arr({V(K[4426]), V(K[1781]), V(K[1786]), V(K[387]), V(K[4427]), V(K[1865])});
	return Do(F_html, {Tpl(959), Send(ws_, A.map_, {Fn(F_fn_2123, E4489)}), P->Plot_, FVal((Num(Do(F_dockHeight, {V(A.progression_)})) - 56.)), Send(ws_, A.map_, {Fn(F_fn_2124, E4489)}), Fn(F_fn_2126, E4489)});
}

/* line 5085 */
static FVal F_fn_2127(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(Get(a_, A.at_)) - Num(Get(b_, A.at_))));
}

/* line 5085 */
static FVal F_fn_2128(const FCall& C)
{
	const FVal& n_ = C[0];
	return Get(n_, A.at_);
}

/* X, line 5085 */
static FVal F_X_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return FVal((FMath::Sqrt((Num(v_) / Num(P0->V[3]))) * 100.));
}

/* un, line 5085 */
static FVal F_un_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& f_ = C[0];
	return FVal(JsRound(((Num(f_) * Num(f_)) * Num(P0->V[3]))));
}

/* up, line 5085 */
static FVal F_up_13(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.track_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* line 5085 */
static FVal F_fn_2129(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return FVal((Gt(Get(n_, A.at_), Get(P0->V[4], A.have_))));
}

/* line 5086 */
static FVal F_fn_2130(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	return FVal((((Gt(Get(n_, A.at_), Get(P1->V[4], A.have_))) && (Le(Get(n_, A.at_), P0->V[0]))) && !Truthy(Send(Get(P1->V[4], A.got_), A.includes_, {Get(n_, A.id_)}))));
}

/* line 5086 */
static FVal F_fn_2131(const FCall& C)
{
	const FVal& n_ = C[0];
	return Get(n_, A.id_);
}

/* line 5086 */
static FVal F_fn_2132(const FCall& C)
{
	const FVal& n_ = C[0];
	return Get(n_, A.id_);
}

/* gain, line 5086 */
static FVal F_gain_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4503 = NewEnv(P0, 1);
	const FVal& k_ = C[0];
	E4503->V[0] = (Add(Get(P0->V[4], A.have_), k_));
	FVal cross_ = Send(P0->V[2], A.filter_, {Fn(F_fn_2130, E4503)});
	Do(F_setUi, {V(A.track_), P0->V[0], Obj({{A.have_, E4503->V[0]}, {A.got_, FArrB().Spread(Get(P0->V[4], A.got_)).Spread(Send(cross_, A.map_, {Fn(F_fn_2131, E4503)})).End()}, {A.last_, Obj({{A.k_, k_}, {A.ids_, Send(cross_, A.map_, {Fn(F_fn_2132, E4503)})}, {A.at_, FVal(DateNow())}})}})});
	return FVal();
}

/* line 5087 */
static FVal F_fn_2134(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[9], {P0->V[0]});
}

/* line 5087 */
static FVal F_fn_2133(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4507 = NewEnv(P0, 1);
	E4507->V[0] = C[0];
	return Do(F_html, {Tpl(962), E4507->V[0], (Add(V(K[4912]), E4507->V[0])), Fn(F_fn_2134, E4507), E4507->V[0]});
}

/* line 5087 */
static FVal F_fn_2135(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.track_), P0->V[0], Obj({{A.have_, FVal(0.)}, {A.got_, NewArr()}, {A.last_, Null}})});
}

/* line 5088 */
static FVal F_fn_2136(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[8], A.current_, el_);
}

/* line 5088 */
static FVal F_fn_2139(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.nodes_), Get(P1->V[0], A.id_)), A.at_, P0->V[0]);
	return FVal();
}

/* move, line 5088 */
static FVal F_move_23(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3, T4;
	FEnvPtr E4513 = NewEnv(P0, 1);
	const FVal& m_ = C[0];
	FVal q_ = Send(Get(P1->V[8], A.current_), A.getBoundingClientRect_, {});
	E4513->V[0] = Do(F_clamp, {Call(P1->V[6], {FVal(((Num(Get(m_, A.x_)) - Num(Get(q_, A.left_))) / Num(Get(q_, A.width_))))}), (Add((T2 = (T1 = GetAt(P1->V[2], FVal((Num(P0->V[1]) - 1.))), IsNil(T1) ? FVal() : Get(T1, A.at_)), Truthy(T2) ? T2 : FVal(0.)), FVal(1.))), FVal((Num((T4 = (T3 = GetAt(P1->V[2], (Add(P0->V[1], FVal(1.)))), IsNil(T3) ? FVal() : Get(T3, A.at_)), Truthy(T4) ? T4 : FVal(1000000.))) - 1.))});
	Call(P1->V[7], {V(K[4914]), Fn(F_fn_2139, E4513), (Add(V(A.at_), Get(P0->V[0], A.id_)))});
	return FVal();
}

/* line 5088 */
static FVal F_fn_2138(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	Do(F_setUi, {V(A.track_), P1->V[0], Obj({{A.pick_, Get(P0->V[0], A.id_)}})});
	Do(F_drag, {e_, Obj({{A.threshold_, FVal(3.)}, {A.cursor_, V(K[241])}, {A.move_, Fn(F_move_23, P0)}})});
	return FVal();
}

/* line 5088 */
static FVal F_fn_2137(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4511 = NewEnv(P0, 2);
	E4511->V[0] = C[0];
	E4511->V[1] = C[1];
	return Do(F_html, {Tpl(963), Get(E4511->V[0], A.id_), Do(F_cx, {V(A.rung_), ((Ge(Get(P0->V[4], A.have_), Get(E4511->V[0], A.at_))) ? V(A.yes_) : FVal(false)), ((Same(Get(P0->V[4], A.pick_), Get(E4511->V[0], A.id_))) ? V(A.on_) : FVal(false))}), Cat({V(K[3132]), Call(P0->V[5], {Get(E4511->V[0], A.at_)}), V(K[29])}), Fn(F_fn_2138, E4511), P->NodeArt_, E4511->V[0], FVal(30.), Do(F_fmt, {Get(E4511->V[0], A.at_)})});
}

/* line 5089 */
static FVal F_fn_2141(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.track_), P1->V[0], Obj({{A.pick_, Get(P0->V[0], A.id_)}})});
}

/* line 5089 */
static FVal F_fn_2140(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4515 = NewEnv(P0, 1);
	E4515->V[0] = C[0];
	const FVal& k_ = C[1];
	FVal got_ = FVal((Ge(Get(P0->V[4], A.have_), Get(E4515->V[0], A.at_))));
	FVal now_ = (T1 = Get(P0->V[4], A.last_), IsNil(T1) ? FVal() : Send(Get(T1, A.ids_), A.includes_, {Get(E4515->V[0], A.id_)}));
	return Do(F_html, {Tpl(964), Get(E4515->V[0], A.id_), Do(F_cx, {V(K[4917]), (Truthy(got_) ? V(A.got_) : got_), ((Same(Get(P0->V[4], A.pick_), Get(E4515->V[0], A.id_))) ? V(A.on_) : FVal(false))}), (Truthy(now_) ? Cat({V(K[4918]), FVal((Num(Send(Get(Get(P0->V[4], A.last_), A.ids_), A.indexOf_, {Get(E4515->V[0], A.id_)})) * 220.)), V(K[4919])}) : V(K[5])), Fn(F_fn_2141, E4515), P->NodeArt_, E4515->V[0], FVal(26.), Get(E4515->V[0], A.title_), (Truthy(got_) ? Do(F_html, {Tpl(965), Do(F_icon, {V(A.check_), V(A.s_)})}) : got_), P->RewardChips_, Get(E4515->V[0], A.rewards_)});
}

/* line 5089 */
static FVal F_fn_2143(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.nodes_), T2 = (Add(V(A.milestone__), P0->V[0])), Put(T1, T2, Obj({{A.id_, (Add(V(A.milestone__), P0->V[0]))}, {A.title_, V(K[4922])}, {A.at_, FVal(JsRound((Num((T4 = (T3 = P0->V[1], IsNil(T3) ? FVal() : Get(T3, A.at_)), Truthy(T4) ? T4 : FVal(5.))) * 1.5)))}, {A.rewards_, Arr({Obj({{A.do_, V(A.item_give_)}, {A.item_, Do(F_money, {})}, {A.count_, FVal(10.)}})})}, {A.desk_, Obj({{A.art_, V(A.star_)}})}})));
	return FVal();
}

/* line 5089 */
static FVal F_fn_2142(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4517 = NewEnv(P0, 2);
	E4517->V[0] = FVal(1.);
	while (Truthy(GetAt(Get(P0->V[1], A.nodes_), (Add(V(A.milestone__), E4517->V[0])))))
	{
		Step(E4517->V[0], 1, false);
	}
	E4517->V[1] = GetAt(P0->V[2], (LenN(P0->V[2]) - 1.));
	Call(P0->V[7], {V(K[4921]), Fn(F_fn_2143, E4517)});
	Do(F_setUi, {V(A.track_), P0->V[0], Obj({{A.pick_, (Add(V(A.milestone__), E4517->V[0]))}})});
	return FVal();
}

/* LadderStage, line 5084 */
FVal F_LadderStage(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E4496 = NewEnv(nullptr, 10);
	const FVal Q1 = C[0];
	E4496->V[0] = Get(Q1, A.id_);
	E4496->V[1] = Get(Q1, A.r_);
	E4496->V[2] = Send(Values(Get(E4496->V[1], A.nodes_)), A.sort_, {Fn(F_fn_2127, E4496)});
	E4496->V[3] = FVal((JsMaxOf(FArrB().Add(FVal(10.)).Spread(Send(E4496->V[2], A.map_, {Fn(F_fn_2128, E4496)})).List()) * 1.08));
	E4496->V[4] = Do(F_uiOf, {V(A.track_), E4496->V[0], Obj({{A.have_, FVal(8.)}, {A.got_, NewArr()}})});
	E4496->V[5] = Fn(F_X_5, E4496);
	E4496->V[6] = Fn(F_un_2, E4496);
	E4496->V[7] = Fn(F_up_13, E4496);
	E4496->V[8] = Do(F_useRef, {Null});
	FVal next_ = Send(E4496->V[2], A.find_, {Fn(F_fn_2129, E4496)});
	E4496->V[9] = Fn(F_gain_1, E4496);
	return Do(F_html, {Tpl(961), Do(F_fmt, {Get(E4496->V[4], A.have_)}), (T3 = (T2 = Do(F_rec, {V(A.event_), (T1 = Get(E4496->V[1], A.counts_), IsNil(T1) ? FVal() : Get(T1, A.event_))}), IsNil(T2) ? FVal() : Get(T2, A.unit_)), Truthy(T3) ? T3 : V(A.points_)), (Truthy(next_) ? Cat({V(K[1465]), Do(F_fmt, {FVal((Num(Get(next_, A.at_)) - Num(Get(E4496->V[4], A.have_))))}), V(K[1212]), Get(next_, A.title_)}) : V(K[4909])), Send(Arr({FVal(1.), FVal(5.), FVal(19.)}), A.map_, {Fn(F_fn_2133, E4496)}), Fn(F_fn_2135, E4496), Do(F_icon, {V(A.refresh_)}), Fn(F_fn_2136, E4496), Cat({V(K[2213]), FVal(JsMin({100., Num(Call(E4496->V[5], {Get(E4496->V[4], A.have_)}))})), V(K[29])}), Send(E4496->V[2], A.map_, {Fn(F_fn_2137, E4496)}), Send(E4496->V[2], A.map_, {Fn(F_fn_2140, E4496)}), Fn(F_fn_2142, E4496), Do(F_icon, {V(A.plus_)}), (T4 = Get(E4496->V[4], A.last_), Truthy(T4) ? Do(F_html, {Tpl(966), (Truthy(LenN(Get(Get(E4496->V[4], A.last_), A.ids_))) ? Do(F_html, {Tpl(967), Get(Get(E4496->V[4], A.last_), A.k_), Do(F_plural, {FVal(LenN(Get(Get(E4496->V[4], A.last_), A.ids_))), V(A.milestone_)})}) : Cat({V(K[4927])}))}) : T4)});
}

/* line 5093 */
static FVal F_fn_2145(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	if (!Truthy(Send(Get(e_, A.target_), A.closest_, {V(A.button_)})))
	{
		Do(F_setUi, {V(A.track_), P1->V[0], Obj({{A.pick_, Get(P0->V[0], A.id_)}})});
	}
	return FVal();
}

/* line 5093 */
static FVal F_fn_2148(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((!Same(x_, Get(P0->V[0], A.id_))));
}

/* line 5093 */
static FVal F_fn_2147(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& q_ = C[0];
	for (FIter Q1(Do(F_sharers, {q_, P1->V[1], Get(q_, A.who_)})); Q1.Next();)
	{
		FVal o_ = Q1.Value;
		{
			(T1 = GetAt(Get(q_, A.owners_), o_), Put(T1, A.known_, FObjB().Spread(Get(GetAt(Get(q_, A.owners_), o_), A.known_)).SetAt(P1->V[0], Send(P1->V[2], A.filter_, {Fn(F_fn_2148, P0)})).End()));
		}
	}
	return FVal();
}

/* line 5093 */
static FVal F_fn_2146(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return (Truthy(P0->V[1]) ? Do(F_setWorld, {Fn(F_fn_2147, P0)}) : Do(F_keep, {Do(F_commit, {(Add(V(K[4937]), Get(P0->V[0], A.title_))), Get(P->S_, A.world_), Arr({Obj({{A.do_, V(A.progression_discover_)}, {A.track_, P1->V[0]}, {A.node_, Get(P0->V[0], A.id_)}})}), NewObj(), V(A.progression_)})}));
}

/* line 5093 */
static FVal F_fn_2144(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4520 = NewEnv(P0, 2);
	E4520->V[0] = C[0];
	E4520->V[1] = Send(P0->V[2], A.includes_, {Get(E4520->V[0], A.id_)});
	return Do(F_html, {Tpl(969), Get(E4520->V[0], A.id_), Do(F_cx, {V(K[4936]), (Truthy(E4520->V[1]) ? V(A.known_) : E4520->V[1]), ((Same(Get(P0->V[3], A.pick_), Get(E4520->V[0], A.id_))) ? V(A.on_) : FVal(false))}), Fn(F_fn_2145, E4520), P->NodeArt_, E4520->V[0], FVal(76.), FVal(!Truthy(E4520->V[1])), (Truthy(E4520->V[1]) ? Get(E4520->V[0], A.title_) : V(K[1467])), (T1 = Get(E4520->V[0], A.hint_), Truthy(T1) ? T1 : V(K[5])), Fn(F_fn_2146, E4520), (Truthy(E4520->V[1]) ? V(K[2996]) : V(K[4938]))});
}

/* line 5093 */
static FVal F_fn_2150(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.nodes_), (Add(V(A.entry__), P0->V[0])), Obj({{A.id_, (Add(V(A.entry__), P0->V[0]))}, {A.title_, V(K[4940])}, {A.hint_, V(K[5])}, {A.desk_, Obj({{A.glyph_, V(A.star_)}, {A.tone_, V(A.blue_)}})}}));
	return FVal();
}

/* line 5093 */
static FVal F_fn_2149(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4526 = NewEnv(P0, 1);
	E4526->V[0] = FVal(1.);
	while (Truthy(GetAt(Get(P0->V[1], A.nodes_), (Add(V(A.entry__), E4526->V[0])))))
	{
		Step(E4526->V[0], 1, false);
	}
	Do(F_change, {V(A.track_), P0->V[0], V(K[4939]), Fn(F_fn_2150, E4526)});
	Do(F_setUi, {V(A.track_), P0->V[0], Obj({{A.pick_, (Add(V(A.entry__), E4526->V[0]))}})});
	return FVal();
}

/* CollectionStage, line 5091 */
FVal F_CollectionStage(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E4519 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E4519->V[0] = Get(Q1, A.id_);
	E4519->V[1] = Get(Q1, A.r_);
	FVal w_ = Get(P->S_, A.world_);
	E4519->V[2] = (T2 = (T1 = Get(GetAt(Get(w_, A.owners_), Get(w_, A.who_)), A.known_), IsNil(T1) ? FVal() : GetAt(T1, E4519->V[0])), Truthy(T2) ? T2 : NewArr());
	E4519->V[3] = Do(F_uiOf, {V(A.track_), E4519->V[0], NewObj()});
	FVal list_ = Values(Get(E4519->V[1], A.nodes_));
	return Do(F_html, {Tpl(968), P->Face_, Get(GetAt(Get(w_, A.owners_), Get(w_, A.who_)), A.face_), FVal(28.), FVal(LenN(E4519->V[2])), FVal(LenN(list_)), P->Meter_, FVal(LenN(E4519->V[2])), FVal(LenN(list_)), FVal(7.), Send(list_, A.map_, {Fn(F_fn_2144, E4519)}), Fn(F_fn_2149, E4519), Do(F_icon, {V(A.plus_)})});
}

/* up, line 5096 */
static FVal F_up_14(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {P0->V[0], P0->V[1], l_, f_, (Truthy(m_) ? (Add(P0->V[1], m_)) : m_)});
}

/* act, line 5099 */
static FVal F_act_149(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.track_), P0->V[1], Obj({{A.pick_, Null}})});
}

/* line 5099 */
static FVal F_fn_2152(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.nodes_), Get(P1->V[4], A.id_)), A.desk_, Obj({{A.art_, P0->V[0]}}));
	return FVal();
}

/* line 5099 */
static FVal F_fn_2151(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4531 = NewEnv(P0, 1);
	E4531->V[0] = C[0];
	return Call(P0->V[6], {V(K[3346]), Fn(F_fn_2152, E4531)});
}

/* line 5099 */
static FVal F_fn_2157(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2, T3;
	const FVal& d_ = C[0];
	(T1 = GetAt(Get(d_, A.nodes_), Get(P2->V[4], A.id_)), Put(T1, A.desk_, Obj({{A.glyph_, P0->V[0]}, {A.tone_, (T3 = (T2 = Get(P2->V[4], A.desk_), IsNil(T2) ? FVal() : Get(T2, A.tone_)), Truthy(T3) ? T3 : GetAt(Keys(P->TILE_), (Mod(Num(P0->V[1]), 9.))))}})));
	return FVal();
}

/* line 5099 */
static FVal F_fn_2156(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	Call(P1->V[0], {});
	Call(P2->V[6], {V(K[3346]), Fn(F_fn_2157, P0)});
	return FVal();
}

/* line 5099 */
static FVal F_fn_2155(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	FEnvPtr E4535 = NewEnv(P0, 2);
	E4535->V[0] = C[0];
	E4535->V[1] = C[1];
	return Do(F_html, {Tpl(977), E4535->V[0], E4535->V[0], Fn(F_fn_2156, E4535), P->Tile_, E4535->V[0], (T2 = (T1 = Get(P1->V[4], A.desk_), IsNil(T1) ? FVal() : Get(T1, A.tone_)), Truthy(T2) ? T2 : V(A.gold_)), FVal(27.)});
}

/* line 5099 */
static FVal F_fn_2154(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4534 = NewEnv(P0, 1);
	const FVal Q1 = C[0];
	E4534->V[0] = Get(Q1, A.close_);
	return Do(F_html, {Tpl(976), Send(Keys(P->GLYPH_), A.map_, {Fn(F_fn_2155, E4534)})});
}

/* line 5099 */
static FVal F_fn_2153(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_popover, {Get(e_, A.currentTarget_), Fn(F_fn_2154, P0)});
}

/* line 5101 */
static FVal F_fn_2160(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Send(Get(GetAt(Get(d_, A.nodes_), Get(P1->V[4], A.id_)), A.bonus_), A.splice_, {P0->V[0], FVal(1.)});
	return FVal();
}

/* line 5101 */
static FVal F_fn_2159(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[6], {V(K[4988]), Fn(F_fn_2160, P0)});
}

/* line 5101 */
static FVal F_fn_2162(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(GetAt(Get(d_, A.nodes_), Get(P2->V[4], A.id_)), A.bonus_), P1->V[0]), A.amount_, P0->V[0]);
	return FVal();
}

/* line 5101 */
static FVal F_fn_2161(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4541 = NewEnv(P0, 1);
	E4541->V[0] = C[0];
	return Call(P1->V[6], {V(K[4989]), Fn(F_fn_2162, E4541), (Add((Add(V(A.b_), Get(P1->V[4], A.id_))), P0->V[0]))});
}

/* line 5101 */
static FVal F_fn_2164(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(GetAt(Get(d_, A.nodes_), Get(P2->V[4], A.id_)), A.bonus_), P1->V[0]), A.attribute_, P0->V[0]);
	return FVal();
}

/* line 5101 */
static FVal F_fn_2163(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4543 = NewEnv(P0, 1);
	E4543->V[0] = C[0];
	return Call(P1->V[6], {V(K[4989]), Fn(F_fn_2164, E4543)});
}

/* line 5101 */
static FVal F_fn_2158(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4538 = NewEnv(P0, 1);
	const FVal& b_ = C[0];
	E4538->V[0] = C[1];
	return Do(F_html, {Tpl(982), P->Line_, E4538->V[0], Fn(F_fn_2159, E4538), P->SayNum_, Get(b_, A.amount_), Fn(F_fn_2161, E4538), P->Ref_, Get(b_, A.attribute_), Fn(F_fn_2163, E4538), P->Line_});
}

/* line 5101 */
static FVal F_fn_2166(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& d_ = C[0];
	(T3 = (T1 = GetAt(Get(d_, A.nodes_), Get(P0->V[4], A.id_)), T2 = Get(T1, A.bonus_), Truthy(T2) ? T2 : Put(T1, A.bonus_, NewArr())), Send(T3, A.push_, {Obj({{A.attribute_, Do(F_likeAttr, {V(A.strength_)})}, {A.amount_, FVal(1.)}})}));
	return FVal();
}

/* line 5101 */
static FVal F_fn_2165(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[6], {V(K[4990]), Fn(F_fn_2166, P0)});
}

/* line 5101 */
static FVal F_fn_2170(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& l_ = C[0];
	return FVal(!(Truthy(Send(l_, A.includes_, {Get(P1->V[4], A.id_)})) && Truthy(Send(l_, A.includes_, {P0->V[0]}))));
}

/* line 5101 */
static FVal F_fn_2169(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.links_, Send(Get(d_, A.links_), A.filter_, {Fn(F_fn_2170, P0)}));
	return FVal();
}

/* line 5101 */
static FVal F_fn_2168(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[6], {V(K[4859]), Fn(F_fn_2169, P0)});
}

/* line 5101 */
static FVal F_fn_2167(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4547 = NewEnv(P0, 1);
	E4547->V[0] = C[0];
	return Do(F_html, {Tpl(983), E4547->V[0], (T1 = GetAt(Get(P0->V[2], A.nodes_), E4547->V[0]), IsNil(T1) ? FVal() : Get(T1, A.title_)), Fn(F_fn_2168, E4547), Do(F_icon, {V(A.x_), V(A.s_)})});
}

/* line 5101 */
static FVal F_fn_2172(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Get(GetAt(Get(P0->V[2], A.nodes_), k_), A.title_);
}

/* line 5101 */
static FVal F_fn_2171(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal s_ = Do(F_strandedBy, {P0->V[2], Get(P0->V[3], A.own_), Arr({Get(P0->V[4], A.id_)})});
	return Do(F_html, {Tpl(984), (Truthy(LenN(s_)) ? Cat({V(K[4993]), Send(Send(s_, A.map_, {Fn(F_fn_2172, P0)}), A.join_, {V(K[213])}), V(K[4994])}) : V(K[4995]))});
}

/* line 5102 */
static FVal F_fn_2173(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], (Add(P0->V[5], V(K[1827]))), (Truthy(LenN(v_)) ? v_ : FVal()), V(K[4545])});
}

/* line 5102 */
static FVal F_fn_2174(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], (Add(P0->V[5], V(K[1758]))), v_, V(K[3771])});
}

/* line 5103 */
static FVal F_fn_2177(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return FVal(!Truthy(Send(l_, A.includes_, {Get(P0->V[4], A.id_)})));
}

/* line 5103 */
static FVal F_fn_2176(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	(Del(Get(d_, A.nodes_), Get(P0->V[4], A.id_)));
	Put(d_, A.links_, Send((T1 = Get(d_, A.links_), Truthy(T1) ? T1 : NewArr()), A.filter_, {Fn(F_fn_2177, P0)}));
	return FVal();
}

/* line 5103 */
static FVal F_fn_2175(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[6], {(Add(V(K[301]), Get(P0->V[4], A.title_))), Fn(F_fn_2176, P0)});
	Do(F_setUi, {V(A.track_), P0->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* TrackInspect, line 5095 */
FVal F_TrackInspect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11;
	FEnvPtr E4528 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E4528->V[0] = Get(Q1, A.kind_);
	E4528->V[1] = Get(Q1, A.id_);
	E4528->V[2] = Get(Q1, A.r_);
	E4528->V[3] = (Is(Get(E4528->V[2], A.kind_), A.tree_) ? Do(F_treeUi, {E4528->V[1]}) : Do(F_uiOf, {V(A.track_), E4528->V[1], NewObj()}));
	E4528->V[4] = (T1 = Get(E4528->V[3], A.pick_), Truthy(T1) ? GetAt(Get(E4528->V[2], A.nodes_), Get(E4528->V[3], A.pick_)) : T1);
	E4528->V[5] = (Add(V(K[1636]), Get(E4528->V[3], A.pick_)));
	FVal x_ = Obj({{A.w_, Get(P->S_, A.world_)}, {A.who_, Get(Get(P->S_, A.world_), A.who_)}});
	E4528->V[6] = Fn(F_up_14, E4528);
	FVal word_ = GetAt(Obj({{A.tree_, V(A.Rank_)}, {A.ladder_, V(A.Milestone_)}, {A.collection_, V(A.Entry_)}}), Get(E4528->V[2], A.kind_));
	if (!Truthy(E4528->V[4]))
	{
		return Do(F_html, {Tpl(970), P->InspHead_, Do(F_html, {Tpl(971), P->RecArt_, E4528->V[2], FVal(26.)}), Get(E4528->V[2], A.title_), Send(Get(P->KINDS_, A.track_), A.line_, {E4528->V[2]}), P->Section_, P->PickF_, E4528->V[0], E4528->V[1], Arr({Arr({V(A.tree_), V(K[4945]), V(K[4946]), V(A.tree_)}), Arr({V(A.ladder_), V(K[4947]), V(K[4948]), V(A.chart_)}), Arr({V(A.collection_), V(K[4949]), V(K[4950]), V(A.book_)})}), P->PickF_, E4528->V[0], E4528->V[1], Arr({Arr({V(A.character_), V(K[4951])}), Arr({V(A.party_), V(K[4538])}), Arr({V(A.group_), V(K[4540])}), Arr({V(A.world_), V(K[4802])})}), (!Is(Get(E4528->V[2], A.kind_), A.tree_) ? Do(F_html, {Tpl(972), P->RefF_, E4528->V[0], E4528->V[1]}) : FVal(false)), P->Section_, (Is(Get(E4528->V[2], A.kind_), A.tree_) ? Do(F_html, {Tpl(973), P->Section_, P->RefF_, E4528->V[0], E4528->V[1], P->NumF_, E4528->V[0], E4528->V[1], FVal(0.), FVal(100.), P->NumF_, E4528->V[0], E4528->V[1], FVal(100.), FVal(0.), FVal(0.01), FVal(0.), P->SwitchF_, E4528->V[0], E4528->V[1], P->NumF_, E4528->V[0], E4528->V[1], FVal(0.), FVal(0.), P->Section_}) : FVal(false)), P->UsesSect_, E4528->V[0], E4528->V[1]});
	}
	return Do(F_html, {Tpl(974), P->InspHead_, Do(F_html, {Tpl(975), P->NodeArt_, E4528->V[4], FVal(28.)}), Get(E4528->V[4], A.title_), word_, Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[4967])}, {A.act_, Fn(F_act_149, E4528)}})}), P->Section_, word_, P->TextF_, E4528->V[0], E4528->V[1], (Add(E4528->V[5], V(K[2806]))), P->Field_, P->ArtPick_, (T3 = (T2 = Get(E4528->V[4], A.desk_), IsNil(T2) ? FVal() : Get(T2, A.art_)), Truthy(T3) ? T3 : V(A.star_)), Fn(F_fn_2151, E4528), Fn(F_fn_2153, E4528), P->Tile_, (T5 = (T4 = Get(E4528->V[4], A.desk_), IsNil(T4) ? FVal() : Get(T4, A.glyph_)), Truthy(T5) ? T5 : V(A.star_)), (T7 = (T6 = Get(E4528->V[4], A.desk_), IsNil(T6) ? FVal() : Get(T6, A.tone_)), Truthy(T7) ? T7 : V(A.gold_)), FVal(30.), P->Field_, (Is(Get(E4528->V[2], A.kind_), A.tree_) ? Do(F_html, {Tpl(978), P->NumF_, E4528->V[0], E4528->V[1], (Add(E4528->V[5], V(K[4976]))), FVal(0.), FVal(0.5), FVal(1.), P->NumF_, E4528->V[0], E4528->V[1], (Add(E4528->V[5], V(K[4977]))), FVal(1.), FVal(10.), FVal(1.), P->SwitchF_, E4528->V[0], E4528->V[1], (Add(E4528->V[5], V(K[4978]))), P->SwitchF_, E4528->V[0], E4528->V[1], (Add(E4528->V[5], V(K[4979])))}) : FVal(false)), (Is(Get(E4528->V[2], A.kind_), A.ladder_) ? Do(F_html, {Tpl(979), P->NumF_, E4528->V[0], E4528->V[1], (Add(E4528->V[5], V(K[1828]))), FVal(1.)}) : FVal(false)), (Is(Get(E4528->V[2], A.kind_), A.collection_) ? Do(F_html, {Tpl(980), P->TextF_, E4528->V[0], E4528->V[1], (Add(E4528->V[5], V(K[4983]))), FVal(2.)}) : FVal(false)), P->Section_, (Is(Get(E4528->V[2], A.kind_), A.tree_) ? Do(F_html, {Tpl(981), P->Section_, Send((T8 = Get(E4528->V[4], A.bonus_), Truthy(T8) ? T8 : NewArr()), A.map_, {Fn(F_fn_2158, E4528)}), Fn(F_fn_2165, E4528), Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, P->Section_, (T9 = FVal(LenN(Do(F_nextTo, {E4528->V[2], Get(E4528->V[4], A.id_)}))), Truthy(T9) ? T9 : Null), Send(Do(F_nextTo, {E4528->V[2], Get(E4528->V[4], A.id_)}), A.map_, {Fn(F_fn_2167, E4528)}), ((Gt(GetAt(Get(E4528->V[3], A.own_), Get(E4528->V[4], A.id_)), 0.)) ? Call(Fn(F_fn_2171, E4528), {}) : FVal(false)), P->Section_}) : FVal(false)), P->Section_, FVal(!Truthy(LenN((T10 = Get(E4528->V[4], A.rewards_), Truthy(T10) ? T10 : NewArr())))), P->PlanEdit_, (T11 = Get(E4528->V[4], A.rewards_), Truthy(T11) ? T11 : NewArr()), Fn(F_fn_2173, E4528), P->Section_, (!Is(Get(E4528->V[2], A.kind_), A.ladder_) ? Do(F_html, {Tpl(985), P->Section_, FVal(!Truthy(Get(E4528->V[4], A.only_when_))), P->CondEdit_, Get(E4528->V[4], A.only_when_), x_, Fn(F_fn_2174, E4528), P->Section_}) : FVal(false)), Fn(F_fn_2175, E4528), Do(F_icon, {V(A.trash_)})});
}

/* treeUi, line 5030 */
FVal F_treeUi(const FCall& C)
{
	FVal T1, T2;
	const FVal& id_ = C[0];
	FVal own_ = (T2 = (T1 = Get(GetAt(Get(Get(P->S_, A.world_), A.owners_), Get(Get(P->S_, A.world_), A.who_)), A.ranks_), IsNil(T1) ? FVal() : GetAt(T1, id_)), Truthy(T2) ? T2 : NewObj());
	return Do(F_uiOf, {V(A.track_), id_, Obj({{A.pick_, Null}, {A.wallet_, FVal(1500.)}, {A.earlier_, FVal(0.)}, {A.own_, FObjB().Spread(own_).End()}, {A.paid_, NewArr()}})});
}

/* priceOf, line 5031 */
FVal F_priceOf(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& r_ = C[0];
	const FVal& n_ = C[1];
	const FVal& k_ = C[2];
	return FVal(JsRound(((Num((T1 = Get(n_, A.weight_), Truthy(T1) ? T1 : FVal(0.))) * Num((T3 = (T2 = Get(r_, A.price_), IsNil(T2) ? FVal() : Get(T2, A.per_weight_)), IsNil(T3) ? FVal(100.) : T3))) * (1. + (Num((T5 = (T4 = Get(r_, A.price_), IsNil(T4) ? FVal() : Get(T4, A.growth_)), Truthy(T5) ? T5 : FVal(0.))) * Num(k_))))));
}

/* line 5033 */
static FVal F_fn_2178(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal((Gt(Get(p_, A.price_), 0.)));
}

/* paidIn, line 5033 */
FVal F_paidIn(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	const FVal& u_ = C[1];
	return (T2 = (Truthy((T1 = Get(r_, A.price_), IsNil(T1) ? FVal() : Get(T1, A.across_))) ? Get(u_, A.earlier_) : FVal(0.)), Add(T2, FVal(LenN(Send(Get(u_, A.paid_), A.filter_, {Fn(F_fn_2178, nullptr)})))));
}

/* line 5034 */
static FVal F_fn_2179(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return Send(l_, A.includes_, {P0->V[0]});
}

/* line 5034 */
static FVal F_fn_2180(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return ((Same(GetAt(l_, 0.), P0->V[0])) ? GetAt(l_, 1.) : GetAt(l_, 0.));
}

/* nextTo, line 5034 */
FVal F_nextTo(const FCall& C)
{
	FEnvPtr E4397 = NewEnv(nullptr, 1);
	const FVal& r_ = C[0];
	E4397->V[0] = C[1];
	return Send(Send(Get(r_, A.links_), A.filter_, {Fn(F_fn_2179, E4397)}), A.map_, {Fn(F_fn_2180, E4397)});
}

/* gateOpen, line 5035 */
FVal F_gateOpen(const FCall& C)
{
	const FVal& n_ = C[0];
	return FVal((!Truthy(Get(n_, A.only_when_)) || (Same(Get(Do(F_judge, {Get(n_, A.only_when_), Obj({{A.w_, Get(P->S_, A.world_)}, {A.who_, Get(Get(P->S_, A.world_), A.who_)}})}), A.t_), FVal(true)))));
}

/* NodeArt, line 5062 */
FVal F_NodeArt(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal Q1 = C[0];
	FVal n_ = Get(Q1, A.n_);
	FVal size_ = Get(Q1, A.size_);
	FVal dead_ = Get(Q1, A.dead_);
	return (Truthy((T1 = Get(n_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.glyph_))) ? Do(F_html, {Tpl(986), P->Tile_, Get(Get(n_, A.desk_), A.glyph_), Get(Get(n_, A.desk_), A.tone_), size_, dead_}) : Do(F_html, {Tpl(987), (Truthy(dead_) ? V(K[4998]) : V(K[4999])), P->Art_, (T3 = (T2 = Get(n_, A.desk_), IsNil(T2) ? FVal() : Get(T2, A.art_)), Truthy(T3) ? T3 : V(A.star_)), size_}));
}

/* Stage, line 5105 */
static FVal F_Stage_4(const FCall& C)
{
	const FVal& p_ = C[0];
	return (Is(Get(Get(p_, A.r_), A.kind_), A.ladder_) ? Do(F_html, {Tpl(988), P->LadderStage_, p_}) : (Is(Get(Get(p_, A.r_), A.kind_), A.collection_) ? Do(F_html, {Tpl(989), P->CollectionStage_, p_}) : Do(F_html, {Tpl(990), P->TreeStage_, p_})));
}

/* dock, line 5105 */
static FVal F_dock_6(const FCall& C)
{
	const FVal& k_ = C[0];
	const FVal& r_ = C[1];
	return (Is(Get(r_, A.kind_), A.tree_) ? Arr({Arr({V(A.route_), V(K[5000]), V(A.route_), P->RouteTab_}), Arr({V(A.prices_), V(A.Prices_), V(A.chart_), P->PricesTab_})}) : NewArr());
}

/* reveal, line 5105 */
static FVal F_reveal_5(const FCall& C)
{
	const FVal& p_ = C[0];
	FVal m_ = Send(Rx(64), A.exec_, {Get(p_, A.path_)});
	if (Truthy(m_))
	{
		Do(F_setUi, {V(A.track_), Get(p_, A.id_), Obj({{A.pick_, GetAt(m_, 1.)}})});
	}
	return FVal();
}

void Hoist_Rules()
{
	P->whyNot_ = Fn(F_whyNot, nullptr);
	P->RuleStage_ = Fn(F_RuleStage, nullptr);
	P->SettleStage_ = Fn(F_SettleStage, nullptr);
	P->SettingStage_ = Fn(F_SettingStage, nullptr);
	P->ScheduleStage_ = Fn(F_ScheduleStage, nullptr);
	P->SmallStage_ = Fn(F_SmallStage, nullptr);
	P->VocabStage_ = Fn(F_VocabStage, nullptr);
	P->takeEvent_ = Fn(F_takeEvent, nullptr);
	P->RuleInspect_ = Fn(F_RuleInspect, nullptr);
	P->routesTo_ = Fn(F_routesTo, nullptr);
	P->strandedBy_ = Fn(F_strandedBy, nullptr);
	P->TreeStage_ = Fn(F_TreeStage, nullptr);
	P->RouteTab_ = Fn(F_RouteTab, nullptr);
	P->PricesTab_ = Fn(F_PricesTab, nullptr);
	P->LadderStage_ = Fn(F_LadderStage, nullptr);
	P->CollectionStage_ = Fn(F_CollectionStage, nullptr);
	P->TrackInspect_ = Fn(F_TrackInspect, nullptr);
}

#pragma optimize("", off)
void Main_Rules()
{
	{
		Do(F_studio, {V(A.rules_), Obj({{A.views_, Fn(F_views_6, nullptr)}, {A.Stage_, Fn(F_Stage_3, nullptr)}, {A.Inspect_, P->RuleInspect_}})});
	}
	{
		P->treeUi_ = Fn(F_treeUi, nullptr);
		P->priceOf_ = Fn(F_priceOf, nullptr);
		P->paidIn_ = Fn(F_paidIn, nullptr);
		P->nextTo_ = Fn(F_nextTo, nullptr);
		P->gateOpen_ = Fn(F_gateOpen, nullptr);
		P->NodeArt_ = Fn(F_NodeArt, nullptr);
		Do(F_studio, {V(A.progression_), Obj({{A.Stage_, Fn(F_Stage_4, nullptr)}, {A.Inspect_, P->TrackInspect_}, {A.dockUp_, FVal(true)}, {A.dockH_, FVal(232.)}, {A.dock_, Fn(F_dock_6, nullptr)}, {A.reveal_, Fn(F_reveal_5, nullptr)}})});
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
