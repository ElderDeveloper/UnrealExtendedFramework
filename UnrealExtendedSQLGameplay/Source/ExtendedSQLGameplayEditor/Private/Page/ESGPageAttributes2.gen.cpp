// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 3258 */
static FVal F_fn_1159(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return Obj({{A.s_, s_}, {A.v_, Do(F_amountIn, {s_, P0->V[0], P0->V[2]})}});
}

/* line 3258 */
static FVal F_fn_1160(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal(!IsUndef(Get(x_, A.v_)));
}

/* line 3258 */
static FVal F_fn_1161(const FCall& C)
{
	const FVal& x_ = C[0];
	return Get(x_, A.v_);
}

/* line 3258 */
static FVal F_fn_1162(const FCall& C)
{
	const FVal& x_ = C[0];
	const FVal& y_ = C[1];
	return FVal((Num(x_) - Num(y_)));
}

/* line 3258 */
static FVal F_fn_1158(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal rows_ = Send(Send(Do(F_all, {V(A.set_)}), A.map_, {Fn(F_fn_1159, P0)}), A.filter_, {Fn(F_fn_1160, P0)});
	FVal vs_ = Send(rows_, A.map_, {Fn(F_fn_1161, P0)});
	FVal srt_ = Send(FArrB().Spread(vs_).End(), A.sort_, {Fn(F_fn_1162, P0)});
	return Obj({{A.rows_, rows_}, {A.lo_, FVal(JsMinOf(FArrB().Spread(vs_).List()))}, {A.hi_, FVal(JsMaxOf(FArrB().Spread(vs_).List()))}, {A.med_, GetAt(srt_, (double(I32(LenN(srt_)) >> (I32(1.) & 31))))}});
}

/* X, line 3259 */
static FVal F_X_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return FVal(((Gt(P0->V[4], P0->V[3])) ? (((Num(v_) - Num(P0->V[3])) / (Num(P0->V[4]) - Num(P0->V[3]))) * 100.) : 50.));
}

/* line 3259 */
static FVal F_fn_1163(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	double k_ = JsRound(Num(Call(P0->V[5], {Get(x_, A.v_)})));
	return ((Same(Get(Get(x_, A.s_), A.id_), P0->V[1])) ? FVal(true) : (!Truthy(Send(P0->V[6], A.has_, {FVal(k_)})) ? Send(P0->V[6], A.add_, {FVal(k_)}) : FVal(false)));
}

/* line 3260 */
static FVal F_fn_1164(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Do(F_html, {Tpl(460), Get(Get(x_, A.s_), A.id_), ((Same(Get(Get(x_, A.s_), A.id_), P0->V[1])) ? V(A.me_) : V(K[5])), Cat({V(K[3012]), Call(P0->V[5], {Get(x_, A.v_)}), V(K[29])})});
}

/* Spread, line 3257 */
FVal F_Spread(const FCall& C)
{
	FEnvPtr E3025 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E3025->V[0] = Get(Q1, A.a_);
	E3025->V[1] = Get(Q1, A.at_);
	E3025->V[2] = Get(Q1, A.level_);
	if (IsUndef(E3025->V[2])) E3025->V[2] = FVal(1.);
	const FVal Q2 = Do(F_once, {Cat({V(K[3230]), E3025->V[0], V(K[6]), E3025->V[2]}), Fn(F_fn_1158, E3025)});
	FVal rows_ = Get(Q2, A.rows_);
	E3025->V[3] = Get(Q2, A.lo_);
	E3025->V[4] = Get(Q2, A.hi_);
	FVal med_ = Get(Q2, A.med_);
	E3025->V[5] = Fn(F_X_1, E3025);
	E3025->V[6] = NewSet(FVal());
	FVal marks_ = ((LenN(rows_) <= 60.) ? rows_ : Send(rows_, A.filter_, {Fn(F_fn_1163, E3025)}));
	return Do(F_html, {Tpl(458), ((LenN(rows_) > 1.) ? Cat({V(K[1721]), Do(F_fmt, {E3025->V[3]}), V(K[1214]), Do(F_fmt, {E3025->V[4]}), V(K[3232]), Do(F_fmt, {med_})}) : FVal()), ((LenN(rows_) > 1.) ? Do(F_html, {Tpl(459), Cat({V(K[3012]), Call(E3025->V[5], {med_}), V(K[29])})}) : FVal(false)), Send(marks_, A.map_, {Fn(F_fn_1164, E3025)})});
}

/* line 3264 */
static FVal F_fn_1166(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& c_ = C[0];
	return FVal((Same(Get(c_, A.attribute_), P1->V[1])));
}

/* line 3264 */
static FVal F_fn_1167(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& c_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.attribute_, P1->V[1]}, {A.op_, (T1 = Get(c_, A.op_), Truthy(T1) ? T1 : V(A.add_))}, {A.layer_, Get(c_, A.layer_)}, {A.amount_, Do(F_amountOf, {Get(c_, A.amount_), Obj({{A.w_, P1->V[2]}, {A.target_, P1->V[0]}, {A.source_, P1->V[0]}, {A.level_, FVal(1.)}})})}, {A.from_, Obj({{A.kind_, V(A.effect_)}, {A.id_, P0->V[0]}})}, {A.key_, (Add(P0->V[0], i_))}});
}

/* line 3264 */
static FVal F_fn_1165(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E3035 = NewEnv(P0, 1);
	E3035->V[0] = C[0];
	return Send(Send((T2 = (T1 = Do(F_rec, {V(A.effect_), E3035->V[0]}), IsNil(T1) ? FVal() : Get(T1, A.while_active_)), Truthy(T2) ? T2 : NewArr()), A.filter_, {Fn(F_fn_1166, E3035)}), A.map_, {Fn(F_fn_1167, E3035)});
}

/* line 3270 */
static FVal F_fn_1168(const FCall& C)
{
	const FVal& r_ = C[0];
	return Arr({Get(r_, A.from_), Get(r_, A.to_)});
}

/* line 3270 */
static FVal F_fn_1169(const FCall& C)
{
	const FVal& r_ = C[0];
	return Arr({Get(r_, A.from_), Get(r_, A.to_)});
}

/* X, line 3270 */
static FVal F_X_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	return FVal((((Num(n_) - Num(P0->V[4])) / Num((T1 = FVal((Num(P0->V[3]) - Num(P0->V[4]))), Truthy(T1) ? T1 : FVal(1.)))) * 100.));
}

/* line 3271 */
static FVal F_fn_1170(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	double D1 = 0;
	const FVal& r_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(463), i_, (Is((T1 = Get(r_, A.m_), IsNil(T1) ? FVal() : (T2 = Get(T1, A.from_), IsNil(T2) ? FVal() : Get(T2, A.kind_))), A.effect_) ? Do(F_html, {Tpl(464), P->Ref_, Get(Get(Get(r_, A.m_), A.from_), A.id_)}) : Get(r_, A.label_)), (T3 = Get(r_, A.via_), Truthy(T3) ? Do(F_html, {Tpl(465), Get(r_, A.via_)}) : T3), Cat({V(K[3012]), Call(P0->V[5], {FVal(JsMin({Num(Get(r_, A.from_)), Num(Get(r_, A.to_))}))}), V(K[3248]), FVal(JsMax({0.6, FMath::Abs((D1 = Num(Call(P0->V[5], {Get(r_, A.to_)})), D1 - Num(Call(P0->V[5], {Get(r_, A.from_)}))))})), V(K[3249]), (Truthy(Get(r_, A.base_)) ? V(K[439]) : (Truthy(Get(r_, A.soft_)) ? V(K[3250]) : ((Ge(Get(r_, A.to_), Get(r_, A.from_))) ? V(K[2497]) : V(K[2499]))))}), (T4 = Get(r_, A.tag_), Truthy(T4) ? T4 : Do(F_fmt, {(Truthy(Get(r_, A.base_)) ? Get(r_, A.to_) : FVal((Num(Get(r_, A.to_)) - Num(Get(r_, A.from_))))), FVal(2.)}))});
}

/* Explain, line 3263 */
FVal F_Explain(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	double D1 = 0;
	FEnvPtr E3034 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E3034->V[0] = Get(Q1, A.who_);
	E3034->V[1] = Get(Q1, A.a_);
	FVal extras_ = Get(Q1, A.extras_);
	if (IsUndef(extras_)) extras_ = NewArr();
	E3034->V[2] = Get(P->S_, A.world_);
	FVal d_ = Do(F_rec, {V(A.attribute_), E3034->V[1]});
	FVal extra_ = Send(extras_, A.flatMap_, {Fn(F_fn_1165, E3034)});
	FVal v_ = Do(F_attrOf, {E3034->V[2], E3034->V[0], E3034->V[1], Obj({{A.extra_, extra_}})});
	if (!Truthy(Get(v_, A.held_)))
	{
		return Do(F_html, {Tpl(461), Send(P->W_, A.name_, {E3034->V[2], E3034->V[0]}), Send(Get(d_, A.title_), A.toLowerCase_, {})});
	}
	FVal rows_ = Arr({Obj({{A.label_, (Truthy(Get(v_, A.formula_)) ? Cat({(T1 = Do(F_rec, {V(A.attribute_), Get(Get(v_, A.formula_), A.attribute_)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), V(K[1395]), Do(F_fmt, {(T2 = Get(Get(v_, A.formula_), A.times_), IsNil(T2) ? FVal(1.) : T2)}), (Truthy(Get(Get(v_, A.formula_), A.plus_)) ? (Add(V(K[1424]), Do(F_fmt, {Get(Get(v_, A.formula_), A.plus_)}))) : V(K[5]))}) : (Truthy(Get(v_, A.pool_)) ? V(A.Now_) : V(K[3235])))}, {A.from_, FVal(0.)}, {A.to_, (Truthy(Get(v_, A.pool_)) ? Get(v_, A.value_) : Get(v_, A.start_))}, {A.base_, FVal(true)}})});
	if (Truthy(Get(v_, A.earned_)))
	{
		Send(rows_, A.push_, {Obj({{A.label_, V(K[3236])}, {A.from_, Get(v_, A.start_)}, {A.to_, Get(v_, A.base_)}})});
	}
	for (FIter Q2((T3 = Get(v_, A.steps_), Truthy(T3) ? T3 : NewArr())); Q2.Next();)
	{
		FVal s_ = Q2.Value;
		FVal x_ = Get(s_, A.before_);
		FVal live_ = Get(s_, A.mods_);
		for (FIter Q3(live_); Q3.Next();)
		{
			FVal m_ = Q3.Value;
			FVal out_ = ((Is(Get(s_, A.label_), A.Add_) || Is(Get(s_, A.label_), K[1390])) ? (Add(x_, Get(m_, A.amount_))) : (Is(Get(s_, A.label_), A.Percent_) ? (Add(x_, FVal((Num(Get(s_, A.before_)) * Num(Get(m_, A.amount_)))))) : (Is(Get(s_, A.label_), A.Multiply_) ? FVal((Is(Get(m_, A.op_), A.divide_) ? (Num(x_) / Num(Get(m_, A.amount_))) : (Num(x_) * Num(Get(m_, A.amount_))))) : (Is(Get(s_, A.label_), A.Set_) ? Get(m_, A.amount_) : x_))));
			Send(rows_, A.push_, {Obj({{A.m_, m_}, {A.from_, x_}, {A.to_, out_}, {A.label_, (T6 = (Is((T4 = Get(m_, A.from_), IsNil(T4) ? FVal() : Get(T4, A.kind_)), A.effect_) ? (T5 = Do(F_rec, {V(A.effect_), Get(Get(m_, A.from_), A.id_)}), IsNil(T5) ? FVal() : Get(T5, A.title_)) : Get(m_, A.via_)), Truthy(T6) ? T6 : V(A.Bonus_))}, {A.via_, (Is((T7 = Get(m_, A.from_), IsNil(T7) ? FVal() : Get(T7, A.kind_)), A.effect_) ? Get(m_, A.via_) : FVal(false))}, {A.tag_, (Is(Get(s_, A.label_), A.Percent_) ? (Add(Do(F_signed, {FVal((Num(Get(m_, A.amount_)) * 100.))}), V(K[29]))) : (Is(Get(s_, A.label_), A.Multiply_) ? (T8 = (Is(Get(m_, A.op_), A.divide_) ? V(K[3237]) : V(K[1546])), Add(T8, Do(F_fmt, {Get(m_, A.amount_)}))) : (Is(Get(s_, A.label_), A.Set_) ? (Add(V(K[2098]), Do(F_fmt, {Get(m_, A.amount_)}))) : Do(F_signed, {Get(m_, A.amount_)}))))}})});
			(x_ = out_);
		}
	}
	if ((!IsUndef(Get(v_, A.raw_)) && (FMath::Abs((Num(Get(v_, A.raw_)) - Num(Get(v_, A.value_)))) > 1e-09)))
	{
		Send(rows_, A.push_, {Obj({{A.label_, ((Truthy(Get(d_, A.whole_)) && (FMath::Abs((Num(Get(v_, A.raw_)) - Num(Get(v_, A.value_)))) < 1.)) ? V(A.Rounded_) : V(K[3238]))}, {A.from_, Get(v_, A.raw_)}, {A.to_, Get(v_, A.value_)}, {A.soft_, FVal(true)}})});
	}
	E3034->V[3] = FVal(JsMaxOf(FArrB().Spread(Send(rows_, A.flatMap_, {Fn(F_fn_1168, E3034)})).Add(Get(v_, A.value_)).Add(FVal(1e-06)).List()));
	E3034->V[4] = FVal(JsMinOf(FArrB().Add(FVal(0.)).Spread(Send(rows_, A.flatMap_, {Fn(F_fn_1169, E3034)})).List()));
	E3034->V[5] = Fn(F_X_2, E3034);
	return Do(F_html, {Tpl(462), Send(rows_, A.map_, {Fn(F_fn_1170, E3034)}), (Truthy(Get(v_, A.pool_)) ? (Add(V(K[3251]), Do(F_fmt, {Get(v_, A.max_)}))) : V(A.Final_)), Cat({V(K[3012]), Call(E3034->V[5], {FVal(JsMin({0., Num(Get(v_, A.value_))}))}), V(K[3248]), FVal(FMath::Abs((D1 = Num(Call(E3034->V[5], {Get(v_, A.value_)})), D1 - Num(Call(E3034->V[5], {FVal(0.)}))))), V(K[3252])}), Do(F_fmt, {Get(v_, A.value_), FVal(2.)}), (Truthy(Get(d_, A.unit_)) ? (Add(V(K[6]), Get(d_, A.unit_))) : V(K[5]))});
}

/* set, line 3275 */
static FVal F_set_9(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.pick_, ((Same(P0->V[4], p_)) ? Null : p_)}})});
}

/* line 3276 */
static FVal F_fn_1171(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.attributes_), V(A.view_), Obj({{A.level_, v_}})});
}

/* line 3276 */
static FVal F_fn_1172(const FCall& C)
{
	return Do(F_setUi, {V(A.attributes_), V(A.view_), Obj({{A.level_, FVal(1.)}})});
}

/* line 3278 */
static FVal F_fn_1173(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return Send((T2 = (T1 = Get(a_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.shelf_)), Truthy(T2) ? T2 : V(K[5])), A.localeCompare_, {(T4 = (T3 = Get(b_, A.desk_), IsNil(T3) ? FVal() : Get(T3, A.shelf_)), Truthy(T4) ? T4 : V(K[5]))});
}

/* line 3278 */
static FVal F_fn_1174(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	if (IsUndef(P0->V[1]))
	{
		(Del(Get(d_, A.amounts_), P0->V[0]));
		if (Truthy(Get(d_, A.by_level_)))
		{
			(Del(Get(d_, A.by_level_), P0->V[0]));
		}
	}
	else
	{
		Put(Get(d_, A.amounts_), P0->V[0], P0->V[1]);
	}
	return FVal();
}

/* up, line 3278 */
static FVal F_up_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3055 = NewEnv(P0, 2);
	const FVal& sid_ = C[0];
	E3055->V[0] = C[1];
	E3055->V[1] = C[2];
	return Do(F_change, {V(A.set_), sid_, Cat({V(K[1915]), (T1 = Do(F_rec, {V(A.attribute_), E3055->V[0]}), IsNil(T1) ? FVal() : Send(Get(T1, A.title_), A.toLowerCase_, {})), V(K[1423]), Get(Do(F_rec, {V(A.set_), sid_}), A.title_)}), Fn(F_fn_1174, E3055), (Add(sid_, E3055->V[0]))});
}

/* line 3279 */
static FVal F_fn_1176(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {V(A.set_), Get(P0->V[0], A.id_)});
}

/* line 3279 */
static FVal F_fn_1175(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3058 = NewEnv(P0, 1);
	E3058->V[0] = C[0];
	return Do(F_html, {Tpl(469), Get(E3058->V[0], A.id_), ((Same(Get(E3058->V[0], A.id_), P1->V[1])) ? V(A.me_) : V(K[5])), Fn(F_fn_1176, E3058), P->RecArt_, E3058->V[0], FVal(26.), Get(E3058->V[0], A.title_)});
}

/* line 3279 */
static FVal F_fn_1179(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& o_ = C[0];
	return Do(F_setAmount, {Get(o_, A.id_), Get(P0->V[0], A.id_), P3->V[3]});
}

/* line 3279 */
static FVal F_fn_1180(const FCall& C)
{
	const FVal& v_ = C[0];
	return FVal(!IsUndef(v_));
}

/* line 3279 */
static FVal F_fn_1181(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {V(A.attribute_), Get(P0->V[0], A.id_)});
}

/* line 3279 */
static FVal F_fn_1183(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FVal T1;
	return Call(P3->V[1], {Get(P0->V[0], A.id_), Get(P1->V[0], A.id_), FVal(JsMax({0., Num((T1 = Get(P1->V[0], A.minimum_), IsNil(T1) ? FVal(0.) : T1))}))});
}

/* line 3279 */
static FVal F_fn_1184(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& x_ = C[0];
	return Call(P3->V[1], {Get(P0->V[0], A.id_), Get(P1->V[0], A.id_), x_});
}

/* line 3279 */
static FVal F_fn_1182(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FVal T1, T2;
	FEnvPtr E3065 = NewEnv(P0, 1);
	E3065->V[0] = C[0];
	FVal v_ = Do(F_setAmount, {Get(E3065->V[0], A.id_), Get(P0->V[0], A.id_), P3->V[3]});
	FVal curve_ = (T1 = Get(E3065->V[0], A.by_level_), IsNil(T1) ? FVal() : GetAt(T1, Get(P0->V[0], A.id_)));
	double f_ = (((Gt(P0->V[2], P0->V[1])) && !IsUndef(v_)) ? ((Num(v_) - Num(P0->V[1])) / (Num(P0->V[2]) - Num(P0->V[1]))) : (!IsUndef(v_) ? 0.5 : 0.));
	return Do(F_html, {Tpl(472), Get(E3065->V[0], A.id_), Do(F_cx, {V(A.cell_), ((Same(Get(E3065->V[0], A.id_), P3->V[1])) ? V(A.me_) : FVal(false)), (IsUndef(v_) ? V(A.none_) : FVal(false))}), (!IsUndef(v_) ? Cat({V(K[3268]), Do(F_tidy, {FVal((f_ * 0.34))}), V(K[3269]), (T2 = GetAt(P->AG_, P1->V[0]), Truthy(T2) ? T2 : V(K[1673]))}) : V(K[5])), (IsUndef(v_) ? (Truthy(Get(P0->V[0], A.formula_)) ? Do(F_html, {Tpl(473)}) : Do(F_html, {Tpl(474), Cat({V(K[3046]), Get(E3065->V[0], A.title_), V(K[6]), Get(P0->V[0], A.title_)}), Fn(F_fn_1183, E3065), Do(F_icon, {V(A.plus_), V(A.s_)})})) : ((Truthy(curve_) && (Gt(P3->V[3], 1.))) ? Do(F_html, {Tpl(475), Do(F_fmt, {v_, FVal(1.)})}) : Do(F_html, {Tpl(476), P->Num_, GetAt(Get(E3065->V[0], A.amounts_), Get(P0->V[0], A.id_)), Get(P0->V[0], A.minimum_), Get(P0->V[0], A.whole_), Cat({Get(E3065->V[0], A.title_), V(K[6]), Get(P0->V[0], A.title_)}), Fn(F_fn_1184, E3065)})))});
}

/* line 3279 */
static FVal F_fn_1178(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3061 = NewEnv(P0, 3);
	E3061->V[0] = C[0];
	FVal vs_ = Send(Send(P1->V[0], A.map_, {Fn(F_fn_1179, E3061)}), A.filter_, {Fn(F_fn_1180, E3061)});
	E3061->V[1] = FVal(JsMinOf(FArrB().Spread(vs_).List()));
	E3061->V[2] = FVal(JsMaxOf(FArrB().Spread(vs_).List()));
	return Do(F_html, {Tpl(471), Get(E3061->V[0], A.id_), Fn(F_fn_1181, E3061), Get(E3061->V[0], A.title_), Send(P1->V[0], A.map_, {Fn(F_fn_1182, E3061)})});
}

/* line 3279 */
static FVal F_fn_1177(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3060 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E3060->V[0] = ItemAt(Q1, 0);
	FVal list_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(470), E3060->V[0], FVal((LenN(P0->V[0]) + 1.)), Cat({V(K[3265]), (T1 = GetAt(P->AG_, E3060->V[0]), Truthy(T1) ? T1 : V(K[1673]))}), E3060->V[0], Send(list_, A.map_, {Fn(F_fn_1178, E3060)})});
}

/* line 3281 */
static FVal F_fn_1185(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal((Same(Get(GetAt(Get(Get(P->S_, A.world_), A.owners_), o_), A.set_), P0->V[1])));
}

/* line 3281 */
static FVal F_fn_1186(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return FVal((!(Has(Get(P0->V[2], A.amounts_), Get(a_, A.id_))) && !Truthy(Get(a_, A.formula_))));
}

/* line 3284 */
static FVal F_fn_1188(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& a_ = C[0];
	return ((Has(Get(P0->V[2], A.amounts_), Get(a_, A.id_))) ? FVal(true) : (T1 = Get(a_, A.formula_), Truthy(T1) ? FVal((Has(Get(P0->V[2], A.amounts_), Get(Get(a_, A.formula_), A.attribute_)))) : T1));
}

/* line 3284 */
static FVal F_fn_1190(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return Do(F_setAmount, {Get(s_, A.id_), Get(P0->V[0], A.id_), P1->V[3]});
}

/* line 3284 */
static FVal F_fn_1191(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal(!IsUndef(x_));
}

/* line 3284 */
static FVal F_fn_1192(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Gt(x_, P0->V[1])));
}

/* line 3284 */
static FVal F_fn_1193(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.path_), (Add(V(K[1569]), Get(P0->V[0], A.id_))))));
}

/* line 3284 */
static FVal F_fn_1194(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	if (!Truthy(Send(Get(e_, A.target_), A.closest_, {V(A.input_)})))
	{
		Call(P1->V[5], {Get(P0->V[0], A.id_)});
	}
	return FVal();
}

/* line 3284 */
static FVal F_fn_1195(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	return Do(F_setField, {V(A.set_), P1->V[1], (Add(V(K[1569]), Get(P0->V[0], A.id_))), x_, (Add(V(K[1915]), Send(Get(P0->V[0], A.title_), A.toLowerCase_, {})))});
}

/* line 3284 */
static FVal F_fn_1189(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E3072 = NewEnv(P0, 2);
	E3072->V[0] = C[0];
	E3072->V[1] = Do(F_setAmount, {P0->V[1], Get(E3072->V[0], A.id_), P0->V[3]});
	FVal calc_ = FVal(!!Truthy(Get(E3072->V[0], A.formula_)));
	FVal all__ = Send(Send(Do(F_all, {V(A.set_)}), A.map_, {Fn(F_fn_1190, E3072)}), A.filter_, {Fn(F_fn_1191, E3072)});
	double rank_ = (1. + LenN(Send(all__, A.filter_, {Fn(F_fn_1192, E3072)})));
	FVal p_ = Send(Do(F_problemsOf, {V(A.set_), P0->V[1]}), A.find_, {Fn(F_fn_1193, E3072)});
	FVal final_ = (Truthy(P0->V[6]) ? Get(Do(F_attrOf, {Get(P->S_, A.world_), P0->V[6], Get(E3072->V[0], A.id_)}), A.value_) : P0->V[6]);
	return Do(F_html, {Tpl(483), Get(E3072->V[0], A.id_), Do(F_cx, {V(A.arow_), ((Same(P0->V[4], Get(E3072->V[0], A.id_))) ? V(A.on_) : FVal(false))}), Fn(F_fn_1194, E3072), Get(E3072->V[0], A.title_), (Truthy(calc_) ? Do(F_html, {Tpl(484), Do(F_fmt, {(!IsUndef(E3072->V[1]) ? E3072->V[1] : (Add(FVal((Num((T1 = Do(F_setAmount, {P0->V[1], Get(Get(E3072->V[0], A.formula_), A.attribute_), P0->V[3]}), Truthy(T1) ? T1 : FVal(0.))) * Num((T2 = Get(Get(E3072->V[0], A.formula_), A.times_), IsNil(T2) ? FVal(1.) : T2)))), (T3 = Get(Get(E3072->V[0], A.formula_), A.plus_), Truthy(T3) ? T3 : FVal(0.))))), FVal(1.)})}) : ((Truthy((T4 = Get(P0->V[2], A.by_level_), IsNil(T4) ? FVal() : GetAt(T4, Get(E3072->V[0], A.id_)))) && (Gt(P0->V[3], 1.))) ? Do(F_html, {Tpl(485), Do(F_fmt, {E3072->V[1], FVal(1.)})}) : Do(F_html, {Tpl(486), P->Num_, GetAt(Get(P0->V[2], A.amounts_), Get(E3072->V[0], A.id_)), Get(E3072->V[0], A.minimum_), (Truthy(Get(E3072->V[0], A.cap_id_)) ? GetAt(Get(P0->V[2], A.amounts_), Get(E3072->V[0], A.cap_id_)) : Get(E3072->V[0], A.maximum_)), Get(E3072->V[0], A.whole_), Get(E3072->V[0], A.unit_), (Truthy(p_) ? V(A.bad_) : V(K[5])), Get(E3072->V[0], A.title_), Fn(F_fn_1195, E3072)}))), ((((Truthy(P0->V[6]) && !IsUndef(final_)) && (FMath::Abs((Num(final_) - Num(E3072->V[1]))) > 1e-06)) && (Same(P0->V[3], FVal(1.)))) ? Do(F_html, {Tpl(487), (Add(V(K[3289]), Send(P->W_, A.name_, {Get(P->S_, A.world_), P0->V[6]}))), Do(F_fmt, {final_, FVal(1.)})}) : Do(F_html, {Tpl(488)})), (Truthy(calc_) ? Do(F_html, {Tpl(489), (T5 = Do(F_rec, {V(A.attribute_), Get(Get(E3072->V[0], A.formula_), A.attribute_)}), IsNil(T5) ? FVal() : Send(Get(T5, A.title_), A.toLowerCase_, {}))}) : Do(F_html, {Tpl(490), P->Spread_, Get(E3072->V[0], A.id_), P0->V[1], P0->V[3], FVal(rank_), FVal(LenN(all__))}))});
}

/* line 3284 */
static FVal F_fn_1187(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal Q1 = AsList(C[0]);
	FVal g_ = ItemAt(Q1, 0);
	FVal list_ = ItemAt(Q1, 1);
	FVal mine_ = Send(list_, A.filter_, {Fn(F_fn_1188, P0)});
	return (Truthy(LenN(mine_)) ? Do(F_html, {Tpl(482), g_, Cat({V(K[3265]), (T1 = GetAt(P->AG_, g_), Truthy(T1) ? T1 : V(K[1673]))}), g_, Send(mine_, A.map_, {Fn(F_fn_1189, P0)})}) : Null);
}

/* line 3285 */
static FVal F_fn_1197(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	Do(F_setField, {V(A.set_), P1->V[1], (Add(V(K[1569]), Get(P0->V[0], A.id_))), FVal(JsMax({0., Num((T1 = Get(P0->V[0], A.minimum_), IsNil(T1) ? FVal(0.) : T1))})), (Add(V(K[3299]), Send(Get(P0->V[0], A.title_), A.toLowerCase_, {})))});
	Do(F_setUi, {P1->V[0], P1->V[1], Obj({{A.pick_, Get(P0->V[0], A.id_)}})});
	return FVal();
}

/* line 3285 */
static FVal F_fn_1196(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3079 = NewEnv(P0, 1);
	E3079->V[0] = C[0];
	return Do(F_html, {Tpl(492), Get(E3079->V[0], A.id_), Fn(F_fn_1197, E3079), Do(F_icon, {V(A.plus_), V(A.s_)}), Get(E3079->V[0], A.title_)});
}

/* SetStage, line 3274 */
FVal F_SetStage(const FCall& C)
{
	FVal T1, T2, T3, T4;
	double D1 = 0;
	FEnvPtr E3049 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E3049->V[0] = Get(Q1, A.kind_);
	E3049->V[1] = Get(Q1, A.id_);
	E3049->V[2] = Get(Q1, A.r_);
	FVal view_ = Get(Q1, A.view_);
	FVal u_ = Do(F_uiOf, {V(A.attributes_), V(A.view_), Obj({{A.level_, FVal(1.)}})});
	E3049->V[3] = Get(u_, A.level_);
	E3049->V[4] = Get(Do(F_uiOf, {E3049->V[0], E3049->V[1]}), A.pick_);
	E3049->V[5] = Fn(F_set_9, E3049);
	FVal levels_ = Do(F_html, {Tpl(466), P->Slider_, E3049->V[3], FVal(1.), FVal(50.), FVal(1.), Fn(F_fn_1171, E3049), E3049->V[3], ((Gt(E3049->V[3], 1.)) ? Do(F_html, {Tpl(467), Fn(F_fn_1172, E3049)}) : FVal(false))});
	if (Is(view_, A.all_))
	{
		FEnvPtr E3053 = NewEnv(E3049, 2);
		E3053->V[0] = Send(FArrB().Spread(Do(F_all, {V(A.set_)})).End(), A.sort_, {Fn(F_fn_1173, E3053)});
		E3053->V[1] = Fn(F_up_1, E3053);
		return Do(F_html, {Tpl(468), levels_, Send(E3053->V[0], A.map_, {Fn(F_fn_1175, E3053)}), Send(Do(F_attrsByGroup, {}), A.map_, {Fn(F_fn_1177, E3053)})});
	}
	E3049->V[6] = Send(Keys(Get(Get(P->S_, A.world_), A.owners_)), A.find_, {Fn(F_fn_1185, E3049)});
	FVal absent_ = Send(Do(F_all, {V(A.attribute_)}), A.filter_, {Fn(F_fn_1186, E3049)});
	FVal face_ = (T1 = Get(E3049->V[2], A.desk_), IsNil(T1) ? FVal() : Get(T1, A.face_));
	return Do(F_html, {Tpl(477), levels_, (Truthy(E3049->V[6]) ? Do(F_html, {Tpl(478), Send(P->W_, A.name_, {Get(P->S_, A.world_), E3049->V[6]})}) : E3049->V[6]), (Truthy(face_) ? Do(F_html, {Tpl(479), P->Face_, face_, FVal(128.), FVal(false)}) : Do(F_html, {Tpl(480), Do(F_icon, {(T3 = (T2 = Call(P->ownerIcon_, {E3049->V[2]}), IsNil(T2) ? FVal() : GetAt(T2, FVal(0.))), Truthy(T3) ? T3 : V(A.user_))})})), Get(E3049->V[2], A.title_), (T4 = Do(F_lifeOf, {E3049->V[2], E3049->V[3]}), Truthy(T4) ? Do(F_html, {Tpl(481), Obj({{A.width_, (Add(FVal((Num(Do(F_clamp, {FVal((D1 = Num(Get(Do(F_lifeOf, {E3049->V[2], E3049->V[3]}), A.now_)), D1 / Num(Get(Do(F_lifeOf, {E3049->V[2], E3049->V[3]}), A.most_)))), FVal(0.), FVal(1.)})) * 100.)), V(K[29])))}}), Do(F_fmt, {Get(Do(F_lifeOf, {E3049->V[2], E3049->V[3]}), A.now_), FVal(0.)}), Do(F_fmt, {Get(Do(F_lifeOf, {E3049->V[2], E3049->V[3]}), A.most_), FVal(0.)})}) : T4), P->Closest_, E3049->V[1], E3049->V[2], Send(Do(F_attrsByGroup, {}), A.map_, {Fn(F_fn_1187, E3049)}), (Truthy(LenN(absent_)) ? Do(F_html, {Tpl(491), Send(absent_, A.map_, {Fn(F_fn_1196, E3049)})}) : Null)});
}

/* line 3289 */
static FVal F_fn_1199(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return GetAt(Get(s_, A.amounts_), P0->V[0]);
}

/* line 3289 */
static FVal F_fn_1200(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal(!IsUndef(x_));
}

/* line 3289 */
static FVal F_fn_1198(const FCall& C)
{
	FEnv* const P0 = C.Env;
	double D1 = 0;
	FEnvPtr E3082 = NewEnv(P0, 1);
	E3082->V[0] = C[0];
	FVal v_ = Send(Send(Do(F_all, {V(A.set_)}), A.map_, {Fn(F_fn_1199, E3082)}), A.filter_, {Fn(F_fn_1200, E3082)});
	return Arr({E3082->V[0], FVal((D1 = JsMaxOf(FArrB().Spread(v_).List()), D1 - JsMinOf(FArrB().Spread(v_).List())))});
}

/* line 3289 */
static FVal F_fn_1201(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((!Same(Get(s_, A.id_), P0->V[0])));
}

/* line 3289 */
static FVal F_fn_1203(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& k_ = C[0];
	return FVal(((Has(Get(P0->V[0], A.amounts_), k_)) && (Gt(GetAt(P1->V[3], k_), 0.))));
}

/* line 3289 */
static FVal F_fn_1204(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& k_ = C[0];
	return FVal((FMath::Pow(((Num(GetAt(Get(P0->V[0], A.amounts_), k_)) - Num(GetAt(Get(P1->V[1], A.amounts_), k_))) / Num(GetAt(P1->V[3], k_))), 2.)));
}

/* line 3289 */
static FVal F_fn_1202(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3086 = NewEnv(P0, 1);
	E3086->V[0] = C[0];
	FVal both_ = Send(P0->V[2], A.filter_, {Fn(F_fn_1203, E3086)});
	return Obj({{A.s_, E3086->V[0]}, {A.n_, FVal(LenN(both_))}, {A.v_, FVal((Truthy(LenN(both_)) ? (1. - FMath::Sqrt((Num(Do(F_sum, {Send(both_, A.map_, {Fn(F_fn_1204, E3086)})})) / LenN(both_)))) : 0.))}});
}

/* line 3289 */
static FVal F_fn_1205(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal((Gt(Get(x_, A.n_), 2.)));
}

/* line 3289 */
static FVal F_fn_1206(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(Get(b_, A.v_)) - Num(Get(a_, A.v_))));
}

/* line 3290 */
static FVal F_fn_1207(const FCall& C)
{
	const FVal& x_ = C[0];
	return Do(F_html, {Tpl(494), Get(Get(x_, A.s_), A.id_), P->Ref_, Get(Get(x_, A.s_), A.id_), Do(F_pct, {Get(x_, A.v_), FVal(0.)})});
}

/* Closest, line 3288 */
FVal F_Closest(const FCall& C)
{
	FEnvPtr E3081 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E3081->V[0] = Get(Q1, A.id_);
	E3081->V[1] = Get(Q1, A.r_);
	E3081->V[2] = Keys(Get(E3081->V[1], A.amounts_));
	E3081->V[3] = FromEntries(Send(E3081->V[2], A.map_, {Fn(F_fn_1198, E3081)}));
	FVal list_ = Send(Send(Send(Send(Send(Do(F_all, {V(A.set_)}), A.filter_, {Fn(F_fn_1201, E3081)}), A.map_, {Fn(F_fn_1202, E3081)}), A.filter_, {Fn(F_fn_1205, E3081)}), A.sort_, {Fn(F_fn_1206, E3081)}), A.slice_, {FVal(0.), FVal(4.)});
	return (Truthy(LenN(list_)) ? Do(F_html, {Tpl(493), Send(list_, A.map_, {Fn(F_fn_1207, E3081)})}) : Null);
}

/* hit, line 3294 */
static FVal F_hit_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	double w_ = JsMin({Num(Get(s_, A.ward_)), Num(Get(P0->V[1], A.hit_))});
	return FObjB().Spread(s_).Set(A.ward_, FVal((Num(Get(s_, A.ward_)) - w_))).Set(A.hp_, FVal(JsMax({0., (Num(Get(s_, A.hp_)) - (Num(Get(P0->V[1], A.hit_)) - w_))}))).End();
}

/* grow, line 3294 */
static FVal F_grow_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	double c_ = JsRound((Num(Get(s_, A.cap_)) * Num(Get(P0->V[1], A.cap_))));
	return FObjB().Spread(s_).Set(A.cap_, FVal(c_)).Set(A.hp_, FVal((Is(P0->V[2], A.keep_share_) ? JsRound(((Num(Get(s_, A.hp_)) / Num(Get(s_, A.cap_))) * c_)) : JsMin({Num(Get(s_, A.hp_)), c_})))).End();
}

/* line 3295 */
static FVal F_fn_1208(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {V(A.attribute_), Get(P0->V[0], A.id_), V(A.when_cap_changes_), v_, V(K[3317])});
}

/* line 3295 */
static FVal F_fn_1209(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.attribute_), Get(P0->V[0], A.id_), Obj({{A.hit_, Do(F_clamp, {v_, FVal(0.), FVal(100.)})}})});
}

/* line 3295 */
static FVal F_fn_1210(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.attribute_), Get(P0->V[0], A.id_), Obj({{A.cap_, Do(F_clamp, {v_, FVal(0.1), FVal(4.)})}})});
}

/* line 3295 */
static FVal F_fn_1211(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.attribute_), Get(P0->V[0], A.id_), Obj({{A.ward_, Do(F_clamp, {v_, FVal(0.), FVal(100.)})}})});
}

/* line 3296 */
static FVal F_fn_1213(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(497), i_, (Truthy(i_) ? Do(F_icon, {V(A.arrow_), V(A.s_)}) : Null), Cat({V(K[2095]), FVal(((Num(Get(s_, A.cap_)) / Num(P0->V[3])) * 150.)), V(A.px_)}), Cat({V(K[2095]), FVal(((Num(Get(s_, A.hp_)) / Num(Get(s_, A.cap_))) * 100.)), V(K[29])}), ((Gt(Get(s_, A.ward_), 0.)) ? Do(F_html, {Tpl(498), Cat({V(K[2095]), FVal(((Num(Get(s_, A.ward_)) / Num(Get(s_, A.cap_))) * 100.)), V(K[29])})}) : FVal(false)), Get(s_, A.hp_), Get(s_, A.cap_)});
}

/* line 3296 */
static FVal F_fn_1212(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal t_ = ItemAt(Q1, 0);
	FVal st_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(496), t_, t_, Send(st_, A.map_, {Fn(F_fn_1213, P0)})});
}

/* OrderLab, line 3293 */
FVal F_OrderLab(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E3092 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E3092->V[0] = Get(Q1, A.r_);
	E3092->V[1] = Do(F_uiOf, {V(A.attribute_), Get(E3092->V[0], A.id_), Obj({{A.hit_, FVal(20.)}, {A.cap_, FVal(2.)}, {A.ward_, FVal(0.)}})});
	E3092->V[2] = (T1 = Get(E3092->V[0], A.when_cap_changes_), Truthy(T1) ? T1 : V(A.keep_share_));
	FVal S0_ = Obj({{A.hp_, FVal(100.)}, {A.cap_, FVal(100.)}, {A.ward_, Get(E3092->V[1], A.ward_)}});
	FVal hit_ = Fn(F_hit_2, E3092);
	FVal grow_ = Fn(F_grow_2, E3092);
	FVal runs_ = Arr({Arr({V(K[3304]), Arr({S0_, Call(hit_, {S0_}), Call(grow_, {Call(hit_, {S0_})})})}), Arr({V(K[3305]), Arr({S0_, Call(grow_, {S0_}), Call(hit_, {Call(grow_, {S0_})})})})});
	E3092->V[3] = FVal(JsMax({100., (100. * Num(Get(E3092->V[1], A.cap_)))}));
	return Do(F_html, {Tpl(495), P->Seg_, E3092->V[2], Fn(F_fn_1208, E3092), Arr({Arr({V(A.keep_share_), V(K[3318])}), Arr({V(A.keep_amount_), V(K[3319])})}), P->SayNum_, Get(E3092->V[1], A.hit_), Fn(F_fn_1209, E3092), P->SayNum_, Get(E3092->V[1], A.cap_), Fn(F_fn_1210, E3092), (T3 = (T2 = Do(F_rec, {V(A.attribute_), Get(E3092->V[0], A.absorbed_by_)}), IsNil(T2) ? FVal() : Get(T2, A.title_)), Truthy(T3) ? T3 : V(A.Shield_)), P->SayNum_, Get(E3092->V[1], A.ward_), Fn(F_fn_1211, E3092), Send(runs_, A.map_, {Fn(F_fn_1212, E3092)}), ((Same(Get(GetAt(GetAt(GetAt(runs_, 0.), 1.), 2.), A.hp_), Get(GetAt(GetAt(GetAt(runs_, 1.), 1.), 2.), A.hp_))) ? V(K[3323]) : Cat({V(K[3324]), Get(GetAt(GetAt(GetAt(runs_, 0.), 1.), 2.), A.hp_), V(K[1421]), Get(GetAt(GetAt(GetAt(runs_, 1.), 1.), 2.), A.hp_), V(K[3325])}))});
}

/* line 3299 */
static FVal F_fn_1214(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return Obj({{A.s_, s_}, {A.v_, GetAt(Get(s_, A.amounts_), P0->V[1])}});
}

/* line 3299 */
static FVal F_fn_1215(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal(!IsUndef(Get(x_, A.v_)));
}

/* line 3299 */
static FVal F_fn_1216(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(Get(a_, A.v_)) - Num(Get(b_, A.v_))));
}

/* line 3299 */
static FVal F_fn_1217(const FCall& C)
{
	const FVal& x_ = C[0];
	return Get(x_, A.v_);
}

/* line 3299 */
static FVal F_fn_1218(const FCall& C)
{
	const FVal& x_ = C[0];
	return Get(x_, A.v_);
}

/* X, line 3299 */
static FVal F_X_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& v_ = C[0];
	return FVal((((Num(v_) - Num(P0->V[4])) / Num((T1 = FVal((Num(P0->V[3]) - Num(P0->V[4]))), Truthy(T1) ? T1 : FVal(1.)))) * 100.));
}

/* line 3299 */
static FVal F_fn_1220(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& r_ = C[0];
	return FVal(((Num(P0->V[0]) - Num(r_)) >= 5.));
}

/* line 3299 */
static FVal F_fn_1219(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3108 = NewEnv(P0, 1);
	const FVal& x_ = C[0];
	E3108->V[0] = Call(P0->V[5], {Get(x_, A.v_)});
	FVal n_ = Send(P0->V[7], A.findIndex_, {Fn(F_fn_1220, E3108)});
	if ((Lt(n_, 0.)))
	{
		(n_ = FVal(((LenN(P0->V[7]) < 4.) ? LenN(P0->V[7]) : 3.)));
	}
	Put(P0->V[7], n_, E3108->V[0]);
	return FObjB().Spread(x_).Set(A.at_, E3108->V[0]).Set(A.n_, n_).End();
}

/* line 3299 */
static FVal F_fn_1221(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return FVal((Same(Get(a_, A.cap_id_), P0->V[1])));
}

/* line 3299 */
static FVal F_fn_1222(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& a_ = C[0];
	return FVal((Same((T1 = Get(a_, A.formula_), IsNil(T1) ? FVal() : Get(T1, A.attribute_)), P0->V[1])));
}

/* line 3299 */
static FVal F_fn_1223(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return FVal((Same(Get(a_, A.absorbed_by_), P0->V[1])));
}

/* line 3300 */
static FVal F_fn_1224(const FCall& C)
{
	const FVal& a_ = C[0];
	return Arr({V(K[3329]), a_});
}

/* line 3300 */
static FVal F_fn_1225(const FCall& C)
{
	const FVal& a_ = C[0];
	return Arr({V(A.shields_), a_});
}

/* line 3300 */
static FVal F_fn_1226(const FCall& C)
{
	const FVal& a_ = C[0];
	return Arr({V(A.decides_), a_});
}

/* line 3301 */
static FVal F_fn_1227(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	return FVal(((!Truthy(Get(x_, A.n_)) && (Gt(Get(x_, A.at_), (!IsNil(Get(P0->V[2], A.minimum_)) ? 4. : (-1.))))) && !(!IsNil(Get(P0->V[2], A.maximum_)) && (Gt(Get(x_, A.at_), 96.)))));
}

/* line 3301 */
static FVal F_fn_1228(const FCall& C)
{
	const FVal& x_ = C[0];
	return Do(F_html, {Tpl(503), (Add(V(A.v_), Get(Get(x_, A.s_), A.id_))), Cat({V(K[3012]), Get(x_, A.at_), V(K[29])}), Do(F_fmt, {Get(x_, A.v_)})});
}

/* line 3301 */
static FVal F_fn_1230(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {V(A.set_), Get(Get(P0->V[0], A.s_), A.id_)});
}

/* line 3301 */
static FVal F_fn_1229(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3118 = NewEnv(P0, 1);
	E3118->V[0] = C[0];
	return Do(F_html, {Tpl(504), Get(Get(E3118->V[0], A.s_), A.id_), Cat({V(K[3012]), Get(E3118->V[0], A.at_), V(K[3347]), FVal((Num(Get(E3118->V[0], A.n_)) * 32.)), V(K[3348]), FVal((9. - Num(Get(E3118->V[0], A.n_))))}), Cat({Get(Get(E3118->V[0], A.s_), A.title_), V(K[458]), Do(F_fmt, {Get(E3118->V[0], A.v_)})}), Fn(F_fn_1230, E3118), P->RecArt_, Get(E3118->V[0], A.s_), FVal(26.)});
}

/* line 3302 */
static FVal F_fn_1231(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal t_ = ItemAt(Q1, 0);
	FVal a_ = ItemAt(Q1, 1);
	const FVal& i_ = C[1];
	return (Truthy(a_) ? Do(F_html, {Tpl(507), i_, t_, P->Ref_, Get(a_, A.id_)}) : a_);
}

/* line 3304 */
static FVal F_fn_1234(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((!Same(x_, Get(P0->V[0], A.id_))));
}

/* line 3304 */
static FVal F_fn_1233(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {P1->V[0], P1->V[1], Obj({{A.on_, (Truthy(Send(Get(P1->V[6], A.on_), A.includes_, {Get(P0->V[0], A.id_)})) ? Send(Get(P1->V[6], A.on_), A.filter_, {Fn(F_fn_1234, P0)}) : FArrB().Spread(Get(P1->V[6], A.on_)).Add(Get(P0->V[0], A.id_)).End())}})});
}

/* line 3304 */
static FVal F_fn_1232(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3121 = NewEnv(P0, 1);
	E3121->V[0] = C[0];
	return Do(F_html, {Tpl(510), Get(E3121->V[0], A.id_), Do(F_cx, {V(A.chip_), (T1 = Send(Get(P0->V[6], A.on_), A.includes_, {Get(E3121->V[0], A.id_)}), Truthy(T1) ? V(A.on_) : T1)}), ToText(Send(Get(P0->V[6], A.on_), A.includes_, {Get(E3121->V[0], A.id_)})), Fn(F_fn_1233, E3121), P->RecArt_, E3121->V[0], FVal(17.), Get(E3121->V[0], A.title_)});
}

/* line 3305 */
static FVal F_fn_1235(const FCall& C)
{
	const FVal& x_ = C[0];
	return Send(Rx(59), A.test_, {Get(x_, A.path_)});
}

/* line 3305 */
static FVal F_fn_1236(const FCall& C)
{
	const FVal& x_ = C[0];
	return (Add(Get(Get(x_, A.from_), A.kind_), Get(Get(x_, A.from_), A.id_)));
}

/* line 3305 */
static FVal F_fn_1237(const FCall& C)
{
	const FVal& x_ = C[0];
	return Send(Rx(59), A.test_, {Get(x_, A.path_)});
}

/* line 3305 */
static FVal F_fn_1238(const FCall& C)
{
	const FVal& x_ = C[0];
	return (Add((Add(Get(Get(x_, A.from_), A.kind_), V(K[31]))), Get(Get(x_, A.from_), A.id_)));
}

/* line 3305 */
static FVal F_fn_1239(const FCall& C)
{
	const FVal& k_ = C[0];
	return Do(F_html, {Tpl(511), P->Ref_, k_, GetAt(Send(k_, A.split_, {V(K[31])}), 0.), GetAt(Send(k_, A.split_, {V(K[31])}), 1.)});
}

/* line 3305 */
static FVal F_fn_1240(const FCall& C)
{
	FVal T1;
	const FVal& x_ = C[0];
	return (T1 = Send(Rx(60), A.test_, {Get(x_, A.path_)}), Truthy(T1) ? FVal(!Truthy(Send(Rx(61), A.test_, {Get(x_, A.path_)}))) : T1);
}

/* line 3305 */
static FVal F_fn_1241(const FCall& C)
{
	const FVal& x_ = C[0];
	return (Add(Get(Get(x_, A.from_), A.kind_), Get(Get(x_, A.from_), A.id_)));
}

/* line 3305 */
static FVal F_fn_1242(const FCall& C)
{
	FVal T1;
	const FVal& x_ = C[0];
	return (T1 = Send(Rx(60), A.test_, {Get(x_, A.path_)}), Truthy(T1) ? FVal(!Truthy(Send(Rx(61), A.test_, {Get(x_, A.path_)}))) : T1);
}

/* line 3305 */
static FVal F_fn_1243(const FCall& C)
{
	const FVal& x_ = C[0];
	return (Add((Add(Get(Get(x_, A.from_), A.kind_), V(K[31]))), Get(Get(x_, A.from_), A.id_)));
}

/* line 3305 */
static FVal F_fn_1244(const FCall& C)
{
	const FVal& k_ = C[0];
	return Do(F_html, {Tpl(512), P->Ref_, k_, GetAt(Send(k_, A.split_, {V(K[31])}), 0.), GetAt(Send(k_, A.split_, {V(K[31])}), 1.)});
}

/* AttrStage, line 3298 */
FVal F_AttrStage(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	FEnvPtr E3101 = NewEnv(nullptr, 8);
	const FVal Q1 = C[0];
	E3101->V[0] = Get(Q1, A.kind_);
	E3101->V[1] = Get(Q1, A.id_);
	E3101->V[2] = Get(Q1, A.r_);
	FVal w_ = Get(P->S_, A.world_);
	FVal holders_ = Send(Send(Send(Do(F_all, {V(A.set_)}), A.map_, {Fn(F_fn_1214, E3101)}), A.filter_, {Fn(F_fn_1215, E3101)}), A.sort_, {Fn(F_fn_1216, E3101)});
	E3101->V[3] = FVal(JsMaxOf(FArrB().Add((T1 = Get(E3101->V[2], A.maximum_), IsNil(T1) ? FVal(0.) : T1)).Spread(Send(holders_, A.map_, {Fn(F_fn_1217, E3101)})).Add(FVal(1.)).List()));
	E3101->V[4] = FVal(JsMinOf(FArrB().Add((T2 = Get(E3101->V[2], A.minimum_), IsNil(T2) ? FVal(0.) : T2)).Spread(Send(holders_, A.map_, {Fn(F_fn_1218, E3101)})).List()));
	E3101->V[5] = Fn(F_X_3, E3101);
	FVal mods_ = Do(F_modifiersOf, {E3101->V[1]});
	E3101->V[6] = Do(F_uiOf, {E3101->V[0], E3101->V[1], Obj({{A.on_, NewArr()}})});
	FVal who_ = Get(w_, A.who_);
	FVal uses_ = Do(F_usesOf, {V(A.attribute_), E3101->V[1]});
	E3101->V[7] = NewArr();
	FVal pins_ = Send(holders_, A.map_, {Fn(F_fn_1219, E3101)});
	FVal poolOf_ = Send(Do(F_all, {V(A.attribute_)}), A.filter_, {Fn(F_fn_1221, E3101)});
	FVal feeds_ = Send(Do(F_all, {V(A.attribute_)}), A.filter_, {Fn(F_fn_1222, E3101)});
	FVal shields_ = Send(Do(F_all, {V(A.attribute_)}), A.filter_, {Fn(F_fn_1223, E3101)});
	FVal chain_ = Send(FArrB().Add((T3 = Get(E3101->V[2], A.cap_id_), Truthy(T3) ? Arr({V(K[3326]), Do(F_rec, {V(A.attribute_), Get(E3101->V[2], A.cap_id_)})}) : T3)).Add((T4 = Get(E3101->V[2], A.absorbed_by_), Truthy(T4) ? Arr({V(K[3327]), Do(F_rec, {V(A.attribute_), Get(E3101->V[2], A.absorbed_by_)})}) : T4)).Add((T5 = Get(E3101->V[2], A.formula_), Truthy(T5) ? Arr({V(K[3328]), Do(F_rec, {V(A.attribute_), Get(Get(E3101->V[2], A.formula_), A.attribute_)})}) : T5)).Spread(Send(poolOf_, A.map_, {Fn(F_fn_1224, E3101)})).Spread(Send(shields_, A.map_, {Fn(F_fn_1225, E3101)})).Spread(Send(feeds_, A.map_, {Fn(F_fn_1226, E3101)})).End(), A.filter_, {W.Boolean_});
	return Do(F_html, {Tpl(499), (T6 = Get(E3101->V[2], A.unit_), Truthy(T6) ? Do(F_html, {Tpl(500), Get(E3101->V[2], A.unit_)}) : T6), Cat({V(K[3343]), FVal(JsMax({0., (LenN(E3101->V[7]) - 1.)}))}), (!IsNil(Get(E3101->V[2], A.minimum_)) ? Do(F_html, {Tpl(501), Cat({V(K[3012]), Call(E3101->V[5], {Get(E3101->V[2], A.minimum_)}), V(K[29])}), Do(F_fmt, {Get(E3101->V[2], A.minimum_)})}) : FVal(false)), (!IsNil(Get(E3101->V[2], A.maximum_)) ? Do(F_html, {Tpl(502), Cat({V(K[3012]), Call(E3101->V[5], {Get(E3101->V[2], A.maximum_)}), V(K[29])}), Do(F_fmt, {Get(E3101->V[2], A.maximum_)})}) : FVal(false)), Send(Send(pins_, A.filter_, {Fn(F_fn_1227, E3101)}), A.map_, {Fn(F_fn_1228, E3101)}), Send(pins_, A.map_, {Fn(F_fn_1229, E3101)}), (!Truthy(LenN(holders_)) ? Do(F_html, {Tpl(505), (Truthy(Get(E3101->V[2], A.formula_)) ? V(K[3350]) : V(K[3351]))}) : FVal(false)), (Truthy(LenN(chain_)) ? Do(F_html, {Tpl(506), Send(chain_, A.map_, {Fn(F_fn_1231, E3101)})}) : Null), ((Is(Get(E3101->V[2], A.kind_), A.pool_) && Truthy(Get(E3101->V[2], A.cap_id_))) ? Do(F_html, {Tpl(508), P->OrderLab_, E3101->V[2]}) : Null), P->Face_, Get(GetAt(Get(w_, A.owners_), who_), A.face_), FVal(22.), Send(P->W_, A.name_, {w_, who_}), P->Explain_, who_, E3101->V[1], Get(E3101->V[6], A.on_), (Truthy(LenN(mods_)) ? Do(F_html, {Tpl(509), Send(mods_, A.map_, {Fn(F_fn_1232, E3101)})}) : Null), FVal(LenN(Do(F_uniq, {Send(Send(uses_, A.filter_, {Fn(F_fn_1235, E3101)}), A.map_, {Fn(F_fn_1236, E3101)})}))), Send(Do(F_uniq, {Send(Send(uses_, A.filter_, {Fn(F_fn_1237, E3101)}), A.map_, {Fn(F_fn_1238, E3101)})}), A.map_, {Fn(F_fn_1239, E3101)}), FVal(LenN(Do(F_uniq, {Send(Send(uses_, A.filter_, {Fn(F_fn_1240, E3101)}), A.map_, {Fn(F_fn_1241, E3101)})}))), Send(Do(F_uniq, {Send(Send(uses_, A.filter_, {Fn(F_fn_1242, E3101)}), A.map_, {Fn(F_fn_1243, E3101)})}), A.map_, {Fn(F_fn_1244, E3101)})});
}

/* line 3308 */
static FVal F_fn_1245(const FCall& C)
{
	FVal T1, T2;
	const FVal& d_ = C[0];
	const FVal& v_ = C[1];
	if (Is(v_, A.pool_))
	{
		(T1 = d_, T2 = Get(T1, A.minimum_), IsNil(T2) ? Put(T1, A.minimum_, FVal(0.)) : T2);
		Put(d_, A.writer_, V(A.resource_));
		(Del(d_, A.formula_));
	}
	else
	{
		(Del(d_, A.cap_id_));
		(Del(d_, A.absorbed_by_));
		(Del(d_, A.when_cap_changes_));
		Put(d_, A.writer_, V(A.open_));
	}
	return FVal();
}

/* line 3308 */
static FVal F_fn_1246(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	const FVal Q2 = AsList(ItemAt(Q1, 1));
	FVal t_ = ItemAt(Q2, 0);
	FVal ic_ = ItemAt(Q2, 1);
	FVal s_ = ItemAt(Q2, 2);
	return Arr({k_, t_, s_, ic_});
}

/* line 3308 */
static FVal F_fn_1247(const FCall& C)
{
	const FVal& g_ = C[0];
	return Arr({g_, g_});
}

/* line 3308 */
static FVal F_fn_1249(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.desk_), A.group_, P0->V[0]);
	return FVal();
}

/* line 3308 */
static FVal F_fn_1248(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3140 = NewEnv(P0, 1);
	E3140->V[0] = C[0];
	return Do(F_change, {P0->V[0], P0->V[1], V(K[3374]), Fn(F_fn_1249, E3140)});
}

/* line 3309 */
static FVal F_fn_1250(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return FVal(((!Same(Get(a_, A.id_), P0->V[1])) && !Is(Get(a_, A.kind_), A.pool_)));
}

/* line 3309 */
static FVal F_fn_1251(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return FVal(((!Same(Get(a_, A.id_), P0->V[1])) && Is(Get(a_, A.kind_), A.pool_)));
}

/* line 3310 */
static FVal F_fn_1254(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	return FVal(((!Same(Get(x_, A.id_), P1->V[1])) && !Is(Get(x_, A.kind_), A.pool_)));
}

/* line 3310 */
static FVal F_fn_1253(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& d_ = C[0];
	if (Truthy(P0->V[0]))
	{
		Put(d_, A.formula_, Obj({{A.attribute_, (T2 = (T1 = Send(Do(F_all, {V(A.attribute_)}), A.find_, {Fn(F_fn_1254, P0)}), IsNil(T1) ? FVal() : Get(T1, A.id_)), Truthy(T2) ? T2 : V(K[5]))}, {A.times_, FVal(1.)}, {A.plus_, FVal(0.)}}));
	}
	else
	{
		(Del(d_, A.formula_));
	}
	return FVal();
}

/* line 3310 */
static FVal F_fn_1252(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3144 = NewEnv(P0, 1);
	E3144->V[0] = C[0];
	return Do(F_change, {P0->V[0], P0->V[1], V(K[3381]), Fn(F_fn_1253, E3144)});
}

/* line 3310 */
static FVal F_fn_1255(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return FVal((!Same(Get(a_, A.id_), P0->V[1])));
}

/* line 3310 */
static FVal F_fn_1256(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(K[1584]), v_, V(K[3381])});
}

/* line 3310 */
static FVal F_fn_1257(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(K[3387]), v_, V(K[3381])});
}

/* line 3310 */
static FVal F_fn_1258(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(K[3388]), v_, V(K[3381])});
}

/* line 3310 */
static FVal F_fn_1259(const FCall& C)
{
	const FVal& p_ = C[0];
	return Send(Get(p_, A.path_), A.startsWith_, {V(A.formula_)});
}

/* line 3310 */
static FVal F_fn_1260(const FCall& C)
{
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(521), i_, Get(p_, A.msg_)});
}

/* line 3312 */
static FVal F_fn_1261(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal((Same(Get(GetAt(Get(Get(P->S_, A.world_), A.owners_), o_), A.set_), P0->V[1])));
}

/* act, line 3313 */
static FVal F_act_81(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {V(A.attribute_), P0->V[2]});
}

/* act, line 3313 */
static FVal F_act_82(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.pick_, Null}})});
}

/* line 3313 */
static FVal F_fn_1262(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_fmt, {v_, FVal(0.)});
}

/* line 3313 */
static FVal F_fn_1264(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(Get(d_, A.by_level_), P1->V[2], P0->V[0]);
	Put(Get(d_, A.amounts_), P1->V[2], GetAt(GetAt(P0->V[0], 0.), 1.));
	return FVal();
}

/* line 3313 */
static FVal F_fn_1263(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3158 = NewEnv(P0, 1);
	E3158->V[0] = C[0];
	return Do(F_change, {P0->V[0], P0->V[1], V(K[3407]), Fn(F_fn_1264, E3158), (Add((Add(P0->V[1], P0->V[2])), V(A.curve_)))});
}

/* line 3313 */
static FVal F_fn_1266(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	(Del(Get(d_, A.by_level_), P0->V[2]));
	if (!Truthy(LenN(Keys(Get(d_, A.by_level_)))))
	{
		(Del(d_, A.by_level_));
	}
	return FVal();
}

/* line 3313 */
static FVal F_fn_1265(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_change, {P0->V[0], P0->V[1], V(K[3408]), Fn(F_fn_1266, P0)});
}

/* line 3313 */
static FVal F_fn_1268(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	const FVal& d_ = C[0];
	(T3 = (T1 = d_, T2 = Get(T1, A.by_level_), Truthy(T2) ? T2 : Put(T1, A.by_level_, NewObj())), Put(T3, P0->V[2], Arr({Arr({FVal(1.), GetAt(Get(d_, A.amounts_), P0->V[2])}), Arr({FVal(50.), Do(F_tidy, {(T4 = FVal((Num(GetAt(Get(d_, A.amounts_), P0->V[2])) * 3.)), Truthy(T4) ? T4 : FVal(10.))})})})));
	return FVal();
}

/* line 3313 */
static FVal F_fn_1267(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_change, {P0->V[0], P0->V[1], V(K[3411]), Fn(F_fn_1268, P0)});
}

/* line 3313 */
static FVal F_fn_1270(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	(Del(Get(d_, A.amounts_), P0->V[2]));
	if (Truthy(Get(d_, A.by_level_)))
	{
		(Del(Get(d_, A.by_level_), P0->V[2]));
	}
	return FVal();
}

/* line 3313 */
static FVal F_fn_1269(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Do(F_change, {P0->V[0], P0->V[1], (Add(V(K[3415]), Send(Get(P0->V[3], A.title_), A.toLowerCase_, {}))), Fn(F_fn_1270, P0)});
	Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 3314 */
static FVal F_fn_1272(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.desk_), A.shelf_, P0->V[0]);
	return FVal();
}

/* line 3314 */
static FVal F_fn_1271(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3166 = NewEnv(P0, 1);
	E3166->V[0] = C[0];
	return Do(F_change, {P0->V[0], P0->V[1], V(K[3200]), Fn(F_fn_1272, E3166), (Add(P0->V[1], V(A.shelf_)))});
}

/* line 3314 */
static FVal F_fn_1277(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.desk_), A.face_, P0->V[0]);
	return FVal();
}

/* line 3314 */
static FVal F_fn_1276(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	Call(P1->V[0], {});
	Do(F_change, {P2->V[0], P2->V[1], V(K[3421]), Fn(F_fn_1277, P0)});
	return FVal();
}

/* line 3314 */
static FVal F_fn_1275(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3170 = NewEnv(P0, 1);
	E3170->V[0] = C[0];
	return Do(F_html, {Tpl(533), E3170->V[0], E3170->V[0], Fn(F_fn_1276, E3170), P->Face_, E3170->V[0], FVal(44.), FVal(false)});
}

/* line 3314 */
static FVal F_fn_1274(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3169 = NewEnv(P0, 1);
	const FVal Q1 = C[0];
	E3169->V[0] = Get(Q1, A.close_);
	return Do(F_html, {Tpl(532), Send(FArrB().Spread(Keys(P->FACES_)).Add(V(A.wolf_)).End(), A.map_, {Fn(F_fn_1275, E3169)})});
}

/* line 3314 */
static FVal F_fn_1273(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_popover, {Get(e_, A.currentTarget_), Fn(F_fn_1274, P0)});
}

/* line 3314 */
static FVal F_fn_1278(const FCall& C)
{
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(535), i_, Do(F_cx, {V(A.fieldbad_), (Is(Get(p_, A.level_), A.warning_) ? V(A.warn_) : FVal(false))}), Get(p_, A.msg_)});
}

/* AttrInspect, line 3307 */
FVal F_AttrInspect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11;
	FEnvPtr E3134 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E3134->V[0] = Get(Q1, A.kind_);
	E3134->V[1] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	FVal view_ = Get(Q1, A.view_);
	if (Is(E3134->V[0], A.attribute_))
	{
		return Do(F_html, {Tpl(513), P->InspHead_, Do(F_html, {Tpl(514), P->RecArt_, r_, FVal(24.)}), Get(r_, A.title_), Send(Get(P->KINDS_, A.attribute_), A.line_, {r_}), P->Section_, P->TextF_, E3134->V[0], E3134->V[1], FVal(2.), P->PickF_, E3134->V[0], E3134->V[1], Arr({Arr({V(A.value_), V(A.Value_), V(K[3371])}), Arr({V(A.pool_), V(A.Pool_), V(K[3372])})}), Fn(F_fn_1245, E3134), P->PickF_, E3134->V[0], E3134->V[1], Send(Entries(P->WRITER_), A.map_, {Fn(F_fn_1246, E3134)}), ((Is(Get(r_, A.writer_), A.domain_owned_) || Is(Get(r_, A.writer_), A.external_)) ? Do(F_html, {Tpl(515), P->TextF_, E3134->V[0], E3134->V[1]}) : FVal(false)), P->Field_, P->Pick_, (T1 = Get(r_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.group_)), Send(Do(F_uniq, {Send(FArrB().Spread(P->ATTR_GROUPS_).Add((T2 = Get(r_, A.desk_), IsNil(T2) ? FVal() : Get(T2, A.group_))).End(), A.filter_, {W.Boolean_})}), A.map_, {Fn(F_fn_1247, E3134)}), Fn(F_fn_1248, E3134), P->Field_, P->Section_, P->Section_, P->NumF_, E3134->V[0], E3134->V[1], FVal((-Endless)), (Is(Get(r_, A.kind_), A.pool_) ? Do(F_html, {Tpl(516), P->RefF_, E3134->V[0], E3134->V[1], Fn(F_fn_1250, E3134)}) : Do(F_html, {Tpl(517), P->NumF_, E3134->V[0], E3134->V[1], FVal(Endless)})), (Is(Get(r_, A.kind_), A.pool_) ? Do(F_html, {Tpl(518), P->RefF_, E3134->V[0], E3134->V[1], Fn(F_fn_1251, E3134)}) : FVal(false)), P->SwitchF_, E3134->V[0], E3134->V[1], P->TextF_, E3134->V[0], E3134->V[1], P->Section_, (!Is(Get(r_, A.kind_), A.pool_) ? Do(F_html, {Tpl(519), P->Section_, P->Switch_, FVal(!!Truthy(Get(r_, A.formula_))), Fn(F_fn_1252, E3134), (T3 = Get(r_, A.formula_), Truthy(T3) ? Do(F_html, {Tpl(520), P->Ref_, Get(Get(r_, A.formula_), A.attribute_), Fn(F_fn_1255, E3134), Fn(F_fn_1256, E3134), P->SayNum_, (T4 = Get(Get(r_, A.formula_), A.times_), IsNil(T4) ? FVal(1.) : T4), Fn(F_fn_1257, E3134), P->SayNum_, (T5 = Get(Get(r_, A.formula_), A.plus_), IsNil(T5) ? FVal(0.) : T5), Fn(F_fn_1258, E3134)}) : T3), P->PickF_, E3134->V[0], E3134->V[1], Arr({Arr({V(A.all_), V(K[3389])}), Arr({V(A.strongest_), V(K[3390]), V(K[3391])})}), Send(Send(Do(F_problemsOf, {E3134->V[0], E3134->V[1]}), A.filter_, {Fn(F_fn_1259, E3134)}), A.map_, {Fn(F_fn_1260, E3134)}), P->Section_}) : FVal(false)), P->Section_, P->PickF_, E3134->V[0], E3134->V[1], Arr({Arr({V(A.everyone_), V(K[3393]), V(K[5]), V(A.users_)}), Arr({V(A.owner_), V(K[3394]), V(K[5]), V(A.user_)}), Arr({V(A.server_), V(K[3395]), V(K[5]), V(A.eyeoff_)})}), P->SwitchF_, E3134->V[0], E3134->V[1], P->Section_});
	}
	E3134->V[2] = Get(Do(F_uiOf, {E3134->V[0], E3134->V[1]}), A.pick_);
	E3134->V[3] = (Truthy(E3134->V[2]) ? Do(F_rec, {V(A.attribute_), E3134->V[2]}) : E3134->V[2]);
	FVal who_ = Send(Keys(Get(Get(P->S_, A.world_), A.owners_)), A.find_, {Fn(F_fn_1261, E3134)});
	if (Truthy(E3134->V[3]))
	{
		FVal c_ = (T6 = Get(r_, A.by_level_), IsNil(T6) ? FVal() : GetAt(T6, E3134->V[2]));
		return Do(F_html, {Tpl(522), P->InspHead_, Do(F_html, {Tpl(523), Cat({V(K[3265]), GetAt(P->AG_, (T7 = Get(E3134->V[3], A.desk_), IsNil(T7) ? FVal() : Get(T7, A.group_)))})}), Get(E3134->V[3], A.title_), Cat({V(K[3398]), Get(r_, A.title_)}), Do(F_html, {Tpl(524), Do(F_btn, {Obj({{A.icon_, V(A.open_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[3399])}, {A.act_, Fn(F_act_81, E3134)}})}), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[3400])}, {A.act_, Fn(F_act_82, E3134)}})})}), ((!Truthy(Get(E3134->V[3], A.formula_)) && !Is(Get(E3134->V[3], A.kind_), A.pool_)) ? Do(F_html, {Tpl(525), P->Section_, (Truthy(c_) ? Do(F_html, {Tpl(526), P->Curve_, FVal(150.), c_, Fn(F_fn_1262, E3134), Get(Do(F_uiOf, {V(A.attributes_), V(A.view_), Obj({{A.level_, FVal(1.)}})}), A.level_), Fn(F_fn_1263, E3134), Fn(F_fn_1265, E3134), Do(F_icon, {V(A.x_), V(A.s_)})}) : Do(F_html, {Tpl(527), Fn(F_fn_1267, E3134), Do(F_icon, {V(A.chart_), V(A.s_)})})), P->Section_}) : FVal(false)), (Truthy(who_) ? Do(F_html, {Tpl(528), P->Section_, (Add(V(K[3289]), Send(P->W_, A.name_, {Get(P->S_, A.world_), who_}))), P->Explain_, who_, E3134->V[2], P->Section_}) : who_), (!Truthy(Get(E3134->V[3], A.formula_)) ? Do(F_html, {Tpl(529), Fn(F_fn_1269, E3134), Do(F_icon, {V(A.trash_)})}) : FVal(false))});
	}
	return Do(F_html, {Tpl(530), P->InspHead_, Do(F_html, {Tpl(531), P->RecArt_, r_, FVal(28.)}), Get(r_, A.title_), Send(Get(P->KINDS_, A.set_), A.line_, {r_}), P->Section_, P->Field_, P->Text_, (T9 = (T8 = Get(r_, A.desk_), IsNil(T8) ? FVal() : Get(T8, A.shelf_)), Truthy(T9) ? T9 : V(K[5])), Fn(F_fn_1271, E3134), P->Field_, P->Field_, Fn(F_fn_1273, E3134), Do(F_title, {(T11 = (T10 = Get(r_, A.desk_), IsNil(T10) ? FVal() : Get(T10, A.face_)), Truthy(T11) ? T11 : V(A.none_))}), Do(F_icon, {V(A.down_)}), P->Field_, P->Section_, (Truthy(LenN(Do(F_problemsOf, {E3134->V[0], E3134->V[1]}))) ? Do(F_html, {Tpl(534), P->Section_, Send(Do(F_problemsOf, {E3134->V[0], E3134->V[1]}), A.map_, {Fn(F_fn_1278, E3134)}), P->Section_}) : Null), P->UsesSect_, E3134->V[0], E3134->V[1]});
}

/* line 3254 */
static FVal F_fn_1279(const FCall& C)
{
	FVal T1, T2;
	const FVal& a_ = C[0];
	return (T2 = (T1 = Get(a_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.group_)), Truthy(T2) ? T2 : V(A.Other_));
}

/* line 3254 */
static FVal F_fn_1281(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& a_ = C[0];
	return FVal((Same((T2 = (T1 = Get(a_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.group_)), Truthy(T2) ? T2 : V(A.Other_)), P0->V[0])));
}

/* line 3254 */
static FVal F_fn_1280(const FCall& C)
{
	FEnvPtr E3022 = NewEnv(nullptr, 1);
	E3022->V[0] = C[0];
	return Arr({E3022->V[0], Send(Do(F_all, {V(A.attribute_)}), A.filter_, {Fn(F_fn_1281, E3022)})});
}

/* line 3254 */
static FVal F_fn_1282(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal l_ = ItemAt(Q1, 1);
	return FVal(LenN(l_));
}

/* attrsByGroup, line 3254 */
FVal F_attrsByGroup(const FCall& C)
{
	FVal g_ = Do(F_uniq, {FArrB().Spread(P->ATTR_GROUPS_).Spread(Send(Do(F_all, {V(A.attribute_)}), A.map_, {Fn(F_fn_1279, nullptr)})).End()});
	return Send(Send(g_, A.map_, {Fn(F_fn_1280, nullptr)}), A.filter_, {Fn(F_fn_1282, nullptr)});
}

/* line 3273 */
static FVal F_fn_1284(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return FVal((Same(Get(c_, A.attribute_), P0->V[0])));
}

/* line 3273 */
static FVal F_fn_1283(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return Send((T1 = Get(e_, A.while_active_), Truthy(T1) ? T1 : NewArr()), A.some_, {Fn(F_fn_1284, P0)});
}

/* modifiersOf, line 3273 */
FVal F_modifiersOf(const FCall& C)
{
	FEnvPtr E3046 = NewEnv(nullptr, 1);
	E3046->V[0] = C[0];
	return Send(Do(F_all, {V(A.effect_)}), A.filter_, {Fn(F_fn_1283, E3046)});
}

/* views, line 3316 */
static FVal F_views_4(const FCall& C)
{
	const FVal& k_ = C[0];
	return (Is(k_, A.set_) ? Arr({Arr({V(A.one_), V(A.Owner_), V(A.user_)}), Arr({V(A.all_), V(K[3431]), V(A.table_), V(K[3432])})}) : Arr({Arr({V(A.one_), V(A.Attribute_)})}));
}

/* Stage, line 3316 */
static FVal F_Stage_1(const FCall& C)
{
	const FVal& p_ = C[0];
	return (Is(Get(p_, A.kind_), A.set_) ? Do(F_html, {Tpl(536), P->SetStage_, p_}) : Do(F_html, {Tpl(537), P->AttrStage_, p_}));
}

/* reveal, line 3316 */
static FVal F_reveal_1(const FCall& C)
{
	const FVal& p_ = C[0];
	FVal m_ = Send(Rx(62), A.exec_, {Get(p_, A.path_)});
	if (Truthy(m_))
	{
		Do(F_setUi, {V(A.set_), Get(p_, A.id_), Obj({{A.pick_, GetAt(m_, 2.)}})});
	}
	return FVal();
}

/* line 3325 */
static FVal F_fn_1285(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	FVal o_ = (Truthy(P0->V[0]) ? Do(F_getAt, {d_, P0->V[0]}) : d_);
	FVal L_ = Do(F_layerOf, {o_, P0->V[1], P0->V[3]});
	if (!IsNil(L_))
	{
		Put(GetAt(Get(o_, A.by_level_), L_), P0->V[1], P0->V[2]);
	}
	else
	{
		Put(o_, P0->V[1], P0->V[2]);
	}
	return FVal();
}

/* setLayered, line 3325 */
FVal F_setLayered(const FCall& C)
{
	FEnvPtr E3184 = NewEnv(nullptr, 4);
	const FVal& id_ = C[0];
	E3184->V[0] = C[1];
	E3184->V[1] = C[2];
	E3184->V[2] = C[3];
	E3184->V[3] = C[4];
	const FVal& label_ = C[5];
	const FVal& merge_ = C[6];
	Do(F_change, {V(A.loot_), id_, label_, Fn(F_fn_1285, E3184), (Truthy(merge_) ? (Add((Add(id_, E3184->V[0])), E3184->V[1])) : merge_)});
	return FVal();
}

/* line 3327 */
static FVal F_fn_1286(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return (T1 = Get(e_, A.by_level_), IsNil(T1) ? FVal() : GetAt(T1, P0->V[0]));
}

/* own, line 3327 */
static FVal F_own_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E3187 = NewEnv(P0, 1);
	E3187->V[0] = C[0];
	return ((Gt(E3187->V[0], 0.)) ? (T2 = (T1 = Get(P0->V[1], A.by_level_), IsNil(T1) ? FVal() : GetAt(T1, E3187->V[0])), Truthy(T2) ? T2 : Send(Get(P0->V[1], A.entries_), A.some_, {Fn(F_fn_1286, E3187)})) : FVal(false));
}

/* line 3328 */
static FVal F_fn_1288(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.loot_), P1->V[0], Obj({{A.level_, P0->V[0]}})});
}

/* line 3328 */
static FVal F_fn_1287(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3189 = NewEnv(P0, 1);
	E3189->V[0] = C[0];
	return Do(F_html, {Tpl(539), E3189->V[0], Do(F_cx, {V(A.lvl_), ((Same(Get(P0->V[2], A.level_), E3189->V[0])) ? V(A.on_) : FVal(false)), (T1 = Call(P0->V[3], {E3189->V[0]}), Truthy(T1) ? V(A.own_) : T1)}), ToText(FVal((Same(Get(P0->V[2], A.level_), E3189->V[0])))), (Truthy(Call(P0->V[3], {E3189->V[0]})) ? V(K[3435]) : (Truthy(E3189->V[0]) ? V(K[3436]) : V(K[3437]))), Fn(F_fn_1288, E3189), (Truthy(E3189->V[0]) ? (Add(V(K[3438]), E3189->V[0])) : V(A.Base_))});
}

/* Level, line 3326 */
FVal F_Level(const FCall& C)
{
	FEnvPtr E3186 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E3186->V[0] = Get(Q1, A.id_);
	E3186->V[1] = Get(Q1, A.r_);
	E3186->V[2] = Do(F_lootUi, {E3186->V[0]});
	E3186->V[3] = Fn(F_own_2, E3186);
	return Do(F_html, {Tpl(538), Send(Do(F_range, {FVal(5.)}), A.map_, {Fn(F_fn_1287, E3186)})});
}

/* line 3332 */
static FVal F_fn_1289(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.e_, FObjB().Spread(Do(F_atLevel, {e_, Get(e_, A.by_level_), Get(P0->V[1], A.level_)})).End()}, {A.i_, i_}});
}

/* line 3332 */
static FVal F_fn_1290(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal((!IsNil(Get(Get(x_, A.e_), A.weight_)) && (Gt(Get(Get(x_, A.e_), A.weight_), 0.))));
}

/* line 3332 */
static FVal F_fn_1291(const FCall& C)
{
	const FVal& x_ = C[0];
	return Get(Get(x_, A.e_), A.weight_);
}

/* line 3334 */
static FVal F_fn_1292(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[4], A.current_, el_);
}

/* line 3334 */
static FVal F_fn_1294(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.loot_), P1->V[0], Obj({{A.pick_, Get(Get(P0->V[0], A.e_), A.id_)}})});
}

/* line 3334 */
static FVal F_fn_1296(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FVal T1, T2;
	const FVal& D_ = C[0];
	FVal A_ = GetAt(Get(D_, A.entries_), Get(P2->V[0], A.i_));
	FVal B_ = GetAt(Get(D_, A.entries_), Get(P2->V[1], A.i_));
	FVal la_ = Do(F_layerOf, {A_, V(A.weight_), Get(P3->V[1], A.level_)});
	FVal lb_ = Do(F_layerOf, {B_, V(A.weight_), Get(P3->V[1], A.level_)});
	(T1 = (!IsNil(la_) ? GetAt(Get(A_, A.by_level_), la_) : A_), Put(T1, A.weight_, Do(F_tidy, {(Add(P1->V[0], P0->V[0]))})));
	(T2 = (!IsNil(lb_) ? GetAt(Get(B_, A.by_level_), lb_) : B_), Put(T2, A.weight_, Do(F_tidy, {FVal((Num(P1->V[1]) - Num(P0->V[0])))})));
	return FVal();
}

/* move, line 3334 */
static FVal F_move_19(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E3199 = NewEnv(P0, 1);
	const FVal& m_ = C[0];
	E3199->V[0] = Do(F_clamp, {FVal((JsRound((((Num(Get(m_, A.dx_)) / Num(Get(P0->V[2], A.width_))) * Num(P2->V[3])) / Num(P0->V[3]))) * Num(P0->V[3]))), FVal((Num(P0->V[3]) - Num(P0->V[0]))), FVal((Num(P0->V[1]) - Num(P0->V[3])))});
	Do(F_change, {V(A.loot_), P2->V[0], V(K[3451]), Fn(F_fn_1296, E3199), (Add(P2->V[0], V(A.divide_)))});
	return FVal();
}

/* line 3334 */
static FVal F_fn_1295(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3198 = NewEnv(P0, 4);
	const FVal& e_ = C[0];
	Send(e_, A.stopPropagation_, {});
	E3198->V[0] = Get(Get(P0->V[0], A.e_), A.weight_);
	E3198->V[1] = Get(Get(P0->V[1], A.e_), A.weight_);
	E3198->V[2] = Send(Get(P1->V[4], A.current_), A.getBoundingClientRect_, {});
	E3198->V[3] = FVal(((Gt(P1->V[3], 40.)) ? 1. : ((Gt(P1->V[3], 8.)) ? 0.5 : 0.1)));
	Do(F_drag, {e_, Obj({{A.cursor_, V(K[243])}, {A.move_, Fn(F_move_19, E3198)}})});
	return FVal();
}

/* line 3334 */
static FVal F_fn_1298(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& D_ = C[0];
	(T1 = GetAt(Get(D_, A.entries_), Get(P1->V[0], A.i_)), Put(T1, A.weight_, Do(F_tidy, {P0->V[0]})));
	(T2 = GetAt(Get(D_, A.entries_), Get(P1->V[1], A.i_)), Put(T2, A.weight_, Do(F_tidy, {P0->V[1]})));
	return FVal();
}

/* line 3334 */
static FVal F_fn_1297(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	FVal d_ = GetAt(Obj({{A.ArrowLeft_, FVal((-1.))}, {A.ArrowRight_, FVal(1.)}}), Get(e_, A.key_));
	if (Truthy(d_))
	{
		FEnvPtr E3202 = NewEnv(P0, 2);
		Send(e_, A.preventDefault_, {});
		double s_ = ((Gt(P1->V[3], 40.)) ? 1. : 0.5);
		E3202->V[0] = (Add(Get(Get(P0->V[0], A.e_), A.weight_), FVal((Num(d_) * s_))));
		E3202->V[1] = FVal((Num(Get(Get(P0->V[1], A.e_), A.weight_)) - (Num(d_) * s_)));
		if (((Gt(E3202->V[0], 0.)) && (Gt(E3202->V[1], 0.))))
		{
			Do(F_change, {V(A.loot_), P1->V[0], V(K[3451]), Fn(F_fn_1298, E3202), (Add(P1->V[0], V(A.divide_)))});
		}
	}
	return FVal();
}

/* line 3334 */
static FVal F_fn_1293(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3196 = NewEnv(P0, 2);
	E3196->V[0] = C[0];
	const FVal& k_ = C[1];
	double a_ = (Num(P0->V[5]) / Num(P0->V[3]));
	(P0->V[5] = (Add(P0->V[5], Get(Get(E3196->V[0], A.e_), A.weight_))));
	double w_ = (Num(Get(Get(E3196->V[0], A.e_), A.weight_)) / Num(P0->V[3]));
	FVal t_ = Do(F_entryWhat, {Get(E3196->V[0], A.e_)});
	E3196->V[1] = GetAt(P0->V[2], (Add(k_, FVal(1.))));
	return Do(F_html, {Tpl(541), Get(Get(E3196->V[0], A.e_), A.id_), Do(F_cx, {V(A.spec_), ((Same(Get(P0->V[1], A.pick_), Get(Get(E3196->V[0], A.e_), A.id_))) ? V(A.on_) : FVal(false))}), Obj({{A.left_, (Add(FVal((a_ * 100.)), V(K[29])))}, {A.width_, (Add(FVal((w_ * 100.)), V(K[29])))}, {K[237], GetAt(P0->V[6], (Mod(Num(k_), LenN(P0->V[6]))))}}), Cat({Get(t_, A.title_), V(K[458]), Do(F_pct, {FVal(w_)}), V(K[3447])}), Fn(F_fn_1294, E3196), ((w_ > 0.045) ? Do(F_html, {Tpl(542), P->RecArt_, Get(t_, A.k_), Get(t_, A.r_), FVal(((w_ > 0.09) ? 28. : 20.))}) : FVal(false)), ((w_ > 0.11) ? Do(F_html, {Tpl(543), Do(F_pct, {FVal(w_)})}) : FVal(false)), (Truthy(E3196->V[1]) ? Do(F_html, {Tpl(544), Cat({V(K[3450]), Get(t_, A.title_), V(K[215]), Get(Do(F_entryWhat, {Get(E3196->V[1], A.e_)}), A.title_)}), Fn(F_fn_1295, E3196), Fn(F_fn_1297, E3196)}) : E3196->V[1])});
}

/* Spectrum, line 3331 */
FVal F_Spectrum(const FCall& C)
{
	FEnvPtr E3191 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E3191->V[0] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	E3191->V[1] = Do(F_lootUi, {E3191->V[0]});
	E3191->V[2] = Send(Send(Get(r_, A.entries_), A.map_, {Fn(F_fn_1289, E3191)}), A.filter_, {Fn(F_fn_1290, E3191)});
	E3191->V[3] = Do(F_sum, {Send(E3191->V[2], A.map_, {Fn(F_fn_1291, E3191)})});
	E3191->V[4] = Do(F_useRef, {Null});
	if (!Truthy(LenN(E3191->V[2])))
	{
		return Null;
	}
	E3191->V[5] = FVal(0.);
	E3191->V[6] = Arr({V(K[389]), V(K[3439]), V(K[3440]), V(K[3441]), V(K[3442]), V(K[3443]), V(K[3444]), V(K[3445])});
	return Do(F_html, {Tpl(540), Fn(F_fn_1292, E3191), Send(E3191->V[2], A.map_, {Fn(F_fn_1293, E3191)})});
}

/* line 3337 */
static FVal F_fn_1299(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	return Call(P0->V[0], {GetAt(Get(d_, A.entries_), P1->V[3]), d_});
}

/* up, line 3337 */
static FVal F_up_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3205 = NewEnv(P0, 1);
	const FVal& l_ = C[0];
	E3205->V[0] = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.loot_), P0->V[0], l_, Fn(F_fn_1299, E3205), (Truthy(m_) ? (Add((Add(P0->V[0], Get(P0->V[2], A.id_))), m_)) : m_)});
}

/* line 3338 */
static FVal F_fn_1301(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& d_ = C[0];
	Put(d_, A.reward_, (Is(P0->V[0], A.item_) ? Arr({Obj({{A.do_, V(A.item_give_)}, {A.item_, P0->V[1]}})}) : Arr({Obj({{A.do_, V(A.loot_roll_)}, {A.loot_, P0->V[1]}})})));
	if (Is(P0->V[0], A.item_))
	{
		Put(d_, A.value_, (T2 = (T1 = Do(F_rec, {V(A.item_), P0->V[1]}), IsNil(T1) ? FVal() : Get(T1, A.value_)), Truthy(T2) ? T2 : FVal(0.)));
	}
	return FVal();
}

/* line 3338 */
static FVal F_fn_1300(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3207 = NewEnv(P0, 2);
	E3207->V[0] = C[0];
	E3207->V[1] = C[1];
	return Call(P0->V[9], {V(K[3461]), Fn(F_fn_1301, E3207)});
}

/* line 3338 */
static FVal F_fn_1302(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& ev_ = C[0];
	if (!Truthy(Send(Get(ev_, A.target_), A.closest_, {V(K[3462])})))
	{
		Do(F_setUi, {V(A.loot_), P0->V[0], Obj({{A.pick_, ((Truthy(P0->V[8]) && !Truthy(Send(Get(ev_, A.target_), A.closest_, {V(A.button_)}))) ? Null : Get(P0->V[2], A.id_))}})});
	}
	return FVal();
}

/* line 3339 */
static FVal F_fn_1303(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Do(F_html, {Tpl(547), k_, Cat({V(K[2496]), (((Ge((Add(k_, FVal(1.))), P0->V[10])) && (Le((Add(k_, FVal(1.))), Get(P0->V[6], A.quality_max_)))) ? GetAt(GetAt(P->QUALITY_, (Add(k_, FVal(1.)))), 1.) : V(K[2500]))})});
}

/* line 3340 */
static FVal F_fn_1304(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Do(F_setLayered, {P0->V[0], (Add(V(K[1637]), P0->V[3])), P0->V[4], x_, Get(P0->V[5], A.level_), (Add(V(K[3469]), P0->V[4])), FVal(true)});
}

/* line 3342 */
static FVal F_fn_1306(const FCall& C)
{
	FVal T1;
	const FVal Q1 = AsList(C[0]);
	FVal a_ = ItemAt(Q1, 0);
	FVal b_ = ItemAt(Q1, 1);
	return (T1 = (Add(Do(F_words, {a_}), V(K[6]))), Add(T1, Do(F_fmt, {b_})));
}

/* line 3342 */
static FVal F_fn_1308(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& d_ = C[0];
	Put((T1 = d_, T2 = Get(T1, A.by_level_), Truthy(T2) ? T2 : Put(T1, A.by_level_, NewObj())), (Add(P0->V[0], FVal(1.))), FObjB().SetAt(P1->V[4], GetAt(P1->V[6], P1->V[4])).End());
	return FVal();
}

/* line 3342 */
static FVal F_fn_1307(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& ev_ = C[0];
	Send(ev_, A.stopPropagation_, {});
	if (!Truthy(P0->V[1]))
	{
		Call(P1->V[9], {Cat({V(K[3475]), (Add(P0->V[0], FVal(1.)))}), Fn(F_fn_1308, P0)});
	}
	Do(F_setUi, {V(A.loot_), P1->V[0], Obj({{A.pick_, Get(P1->V[2], A.id_)}, {A.level_, (Add(P0->V[0], FVal(1.)))}})});
	return FVal();
}

/* line 3342 */
static FVal F_fn_1305(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3212 = NewEnv(P0, 2);
	E3212->V[0] = C[0];
	E3212->V[1] = (T1 = Get(P0->V[2], A.by_level_), IsNil(T1) ? FVal() : GetAt(T1, (Add(E3212->V[0], FVal(1.)))));
	return Do(F_html, {Tpl(552), E3212->V[0], (Truthy(E3212->V[1]) ? V(A.has_) : V(K[5])), (Truthy(E3212->V[1]) ? Cat({V(K[3438]), (Add(E3212->V[0], FVal(1.))), V(K[458]), Send(Send(Entries(E3212->V[1]), A.map_, {Fn(F_fn_1306, E3212)}), A.join_, {V(K[1346])})}) : Cat({V(K[3473]), (Add(E3212->V[0], FVal(1.))), V(K[3474])})), Cat({V(K[3438]), (Add(E3212->V[0], FVal(1.)))}), Fn(F_fn_1307, E3212)});
}

/* act, line 3343 */
static FVal F_act_83(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {Get(P0->V[7], A.k_), Get(P0->V[7], A.id_)});
}

/* line 3343 */
static FVal F_fn_1310(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	if (Is(P0->V[4], A.weight_))
	{
		(Del(d_, A.weight_));
		Put(d_, A.chance_, FVal(0.1));
	}
	else
	{
		(Del(d_, A.chance_));
		Put(d_, A.weight_, FVal(1.));
		(Del(d_, A.party_step_));
	}
	(Del(d_, A.by_level_));
	return FVal();
}

/* act, line 3343 */
static FVal F_act_84(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[9], {V(K[3478]), Fn(F_fn_1310, P0)});
}

/* line 3343 */
static FVal F_fn_1311(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.entries_), Send(T1, A.splice_, {(Add(P0->V[3], FVal(1.))), FVal(0.), FObjB().Spread(Do(F_clone, {P0->V[2]})).Set(A.id_, Do(F_freePart, {V(A.entry_), Get(P0->V[2], A.id_), d_})).End()}));
	return FVal();
}

/* act, line 3343 */
static FVal F_act_85(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_change, {V(A.loot_), P0->V[0], (Add(V(K[1219]), Get(P0->V[7], A.title_))), Fn(F_fn_1311, P0)});
}

/* line 3343 */
static FVal F_fn_1312(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	const FVal Q1 = Send(Get(d_, A.entries_), A.splice_, {P0->V[3], FVal(1.)});
	const FVal Q2 = AsList(Q1);
	FVal x_ = ItemAt(Q2, 0);
	Send(Get(d_, A.entries_), A.splice_, {FVal((Num(P0->V[3]) - 1.)), FVal(0.), x_});
	return FVal();
}

/* act, line 3343 */
static FVal F_act_86(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_change, {V(A.loot_), P0->V[0], V(A.Reorder_), Fn(F_fn_1312, P0)});
}

/* line 3343 */
static FVal F_fn_1313(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	const FVal Q1 = Send(Get(d_, A.entries_), A.splice_, {P0->V[3], FVal(1.)});
	const FVal Q2 = AsList(Q1);
	FVal x_ = ItemAt(Q2, 0);
	Send(Get(d_, A.entries_), A.splice_, {(Add(P0->V[3], FVal(1.))), FVal(0.), x_});
	return FVal();
}

/* act, line 3343 */
static FVal F_act_87(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_change, {V(A.loot_), P0->V[0], V(A.Reorder_), Fn(F_fn_1313, P0)});
}

/* line 3343 */
static FVal F_fn_1314(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.entries_), A.splice_, {P0->V[3], FVal(1.)});
	return FVal();
}

/* act, line 3343 */
static FVal F_act_88(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_change, {V(A.loot_), P0->V[0], (Add(V(K[303]), Get(P0->V[7], A.title_))), Fn(F_fn_1314, P0)});
}

/* line 3343 */
static FVal F_fn_1309(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& ev_ = C[0];
	Send(ev_, A.stopPropagation_, {});
	Do(F_menu, {Get(ev_, A.currentTarget_), Arr({Obj({{A.label_, (Add(V(K[2422]), Get(P0->V[7], A.title_)))}, {A.icon_, V(A.open_)}, {A.disabled_, FVal(!Truthy(Get(P0->V[7], A.r_)))}, {A.act_, Fn(F_act_83, P0)}}), Obj({{A.label_, (Is(P0->V[4], A.weight_) ? V(K[3476]) : V(K[3477]))}, {A.icon_, V(A.refresh_)}, {A.act_, Fn(F_act_84, P0)}}), Obj({{A.label_, V(A.Duplicate_)}, {A.icon_, V(A.copy_)}, {A.act_, Fn(F_act_85, P0)}}), Obj({{A.label_, V(K[2086])}, {A.icon_, V(A.up_)}, {A.disabled_, FVal(!Truthy(P0->V[3]))}, {A.act_, Fn(F_act_86, P0)}}), Obj({{A.label_, V(K[2087])}, {A.icon_, V(A.down_)}, {A.disabled_, FVal((Same(P0->V[3], FVal((LenN(Get(P0->V[1], A.entries_)) - 1.)))))}, {A.act_, Fn(F_act_87, P0)}}), V(K[192]), Obj({{A.label_, V(A.Remove_)}, {A.icon_, V(A.trash_)}, {A.danger_, FVal(true)}, {A.act_, Fn(F_act_88, P0)}})})});
	return FVal();
}

/* EntryRow, line 3336 */
FVal F_EntryRow(const FCall& C)
{
	FVal T1;
	FEnvPtr E3204 = NewEnv(nullptr, 11);
	const FVal Q1 = C[0];
	E3204->V[0] = Get(Q1, A.id_);
	E3204->V[1] = Get(Q1, A.r_);
	E3204->V[2] = Get(Q1, A.e_);
	E3204->V[3] = Get(Q1, A.i_);
	FVal odds_ = Get(Q1, A.odds_);
	E3204->V[4] = Get(Q1, A.kind_);
	E3204->V[5] = Do(F_lootUi, {E3204->V[0]});
	E3204->V[6] = Do(F_atLevel, {E3204->V[2], Get(E3204->V[2], A.by_level_), Get(E3204->V[5], A.level_)});
	E3204->V[7] = Do(F_entryWhat, {E3204->V[2]});
	FVal o_ = GetAt(odds_, Get(E3204->V[2], A.id_));
	FVal L_ = Do(F_layerOf, {E3204->V[2], E3204->V[4], Get(E3204->V[5], A.level_)});
	E3204->V[8] = FVal((Same(Get(E3204->V[5], A.pick_), Get(E3204->V[2], A.id_))));
	E3204->V[9] = Fn(F_up_2, E3204);
	E3204->V[10] = Get(E3204->V[6], A.quality_min_);
	return Do(F_html, {Tpl(545), Do(F_cx, {V(A.entry_), (Truthy(E3204->V[8]) ? V(A.on_) : E3204->V[8]), ((Same(GetAt(E3204->V[6], E3204->V[4]), FVal(0.))) ? V(A.off_) : FVal(false))}), Get(E3204->V[2], A.id_), Do(F_dropFor, {Arr({V(A.item_), V(A.loot_)}), Fn(F_fn_1300, E3204)}), Fn(F_fn_1302, E3204), P->RecArt_, Get(E3204->V[7], A.k_), Get(E3204->V[7], A.r_), FVal(30.), Get(E3204->V[7], A.title_), (((Same(Get(E3204->V[6], A.count_min_), Get(E3204->V[6], A.count_max_))) || IsNil(Get(E3204->V[6], A.count_max_))) ? ((Same((T1 = Get(E3204->V[6], A.count_min_), Truthy(T1) ? T1 : FVal(1.)), FVal(1.))) ? V(A.one_) : Do(F_fmt, {Get(E3204->V[6], A.count_min_)})) : Cat({Do(F_fmt, {Get(E3204->V[6], A.count_min_)}), V(K[1214]), Do(F_fmt, {Get(E3204->V[6], A.count_max_)})})), (!IsNil(E3204->V[10]) ? Do(F_html, {Tpl(546), Send(Do(F_range, {FVal(5.)}), A.map_, {Fn(F_fn_1303, E3204)})}) : FVal(false)), ((Truthy(Get(E3204->V[2], A.help_step_)) || Truthy(Get(E3204->V[2], A.help_after_))) ? Do(F_html, {Tpl(548)}) : Null), (Truthy(Get(E3204->V[2], A.party_step_)) ? Do(F_html, {Tpl(549)}) : Null), (Truthy(Get(E3204->V[2], A.most_times_)) ? Do(F_html, {Tpl(550), ((Same(Get(E3204->V[2], A.most_times_), FVal(1.))) ? V(A.once_) : Cat({V(K[3466]), Get(E3204->V[2], A.most_times_)})), (Is(Get(E3204->V[2], A.times_by_), A.world_) ? V(K[3467]) : V(K[5]))}) : Null), (Truthy(Get(E3204->V[2], A.only_when_)) ? Do(F_html, {Tpl(551), Do(F_condText, {Get(E3204->V[2], A.only_when_)})}) : Null), P->Num_, GetAt(E3204->V[6], E3204->V[4]), FVal((Is(E3204->V[4], A.chance_) ? 100. : 1.)), (Is(E3204->V[4], A.chance_) ? V(K[29]) : FVal()), FVal(0.), (Is(E3204->V[4], A.chance_) ? FVal(1.) : FVal()), FVal((Is(E3204->V[4], A.chance_) ? 0.01 : 0.5)), FVal(!IsNil(L_)), Cat({Get(E3204->V[7], A.title_), V(K[6]), E3204->V[4]}), Fn(F_fn_1304, E3204), (Is(E3204->V[4], A.weight_) ? Cat({Do(F_pct, {Get(o_, A.share_)}), V(K[3470]), Do(F_pct, {Get(o_, A.p_)}), V(K[3471])}) : Cat({Do(F_pct, {Get(o_, A.share_)}), V(K[3472])})), P->Meter_, (Is(E3204->V[4], A.weight_) ? Get(o_, A.share_) : Get(o_, A.p_)), FVal(6.), (Is(E3204->V[4], A.weight_) ? FVal() : V(K[2406])), Do(F_pct, {Get(o_, A.p_)}), Send(Do(F_range, {FVal(4.)}), A.map_, {Fn(F_fn_1305, E3204)}), Fn(F_fn_1309, E3204), Do(F_icon, {V(A.more_)})});
}

/* line 3345 */
static FVal F_fn_1315(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.entries_), Send(T1, A.push_, {FObjB().Set(A.id_, P0->V[3]).SetAt(P0->V[0], FVal((Is(P0->V[0], A.chance_) ? 0.1 : 1.))).Set(A.reward_, (Is(P0->V[1], A.item_) ? Arr({Obj({{A.do_, V(A.item_give_)}, {A.item_, P0->V[2]}})}) : Arr({Obj({{A.do_, V(A.loot_roll_)}, {A.loot_, P0->V[2]}})}))).Set(A.count_min_, FVal(1.)).Set(A.count_max_, FVal(1.)).Set(A.value_, (T3 = (T2 = Do(F_rec, {V(A.item_), P0->V[2]}), IsNil(T2) ? FVal() : Get(T2, A.value_)), Truthy(T3) ? T3 : FVal(0.))).End()}));
	if ((Is(P0->V[0], A.weight_) && !Truthy(Get(d_, A.picks_max_))))
	{
		Put(d_, A.picks_min_, FVal(1.));
		Put(d_, A.picks_max_, FVal(1.));
	}
	return FVal();
}

/* addEntry, line 3345 */
FVal F_addEntry(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E3230 = NewEnv(nullptr, 4);
	const FVal& id_ = C[0];
	E3230->V[0] = C[1];
	E3230->V[1] = C[2];
	E3230->V[2] = C[3];
	E3230->V[3] = Do(F_freePart, {V(A.entry_), (Add((Add(id_, V(A.__))), E3230->V[2]))});
	Do(F_change, {V(A.loot_), id_, (Add(V(K[1339]), (T2 = (T1 = Do(F_rec, {E3230->V[1], E3230->V[2]}), IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : E3230->V[2]))), Fn(F_fn_1315, E3230)});
	Do(F_setUi, {V(A.loot_), id_, Obj({{A.pick_, E3230->V[3]}})});
	return FVal();
}

/* line 3347 */
static FVal F_fn_1316(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_lootOdds, {P0->V[1], Do(F_lootCtx, {P0->V[2], P0->V[1]})});
}

/* line 3347 */
static FVal F_fn_1317(const FCall& C)
{
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	return Arr({e_, i_});
}

/* line 3347 */
static FVal F_fn_1318(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal e_ = ItemAt(Q1, 0);
	return FVal(!IsNil(Get(e_, A.weight_)));
}

/* line 3347 */
static FVal F_fn_1319(const FCall& C)
{
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	return Arr({e_, i_});
}

/* line 3347 */
static FVal F_fn_1320(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal e_ = ItemAt(Q1, 0);
	return FVal(!IsNil(Get(e_, A.chance_)));
}

/* line 3348 */
static FVal F_fn_1321(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FVal((Num(Get(GetAt(P0->V[3], Get(e_, A.id_)), A.units_)) * Num((T1 = Get(e_, A.value_), Truthy(T1) ? T1 : FVal(0.)))));
}

/* line 3348 */
static FVal F_fn_1322(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	const FVal Q1 = AsList(C[1]);
	FVal e_ = ItemAt(Q1, 0);
	return FVal((Num(p_) * (1. - Num(Get(GetAt(P0->V[3], Get(e_, A.id_)), A.share_)))));
}

/* up, line 3348 */
static FVal F_up_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& f_ = C[0];
	const FVal& v_ = C[1];
	const FVal& l_ = C[2];
	return Do(F_setLayered, {P0->V[0], V(K[5]), f_, v_, Get(P0->V[2], A.level_), l_, FVal(true)});
}

/* line 3349 */
static FVal F_fn_1323(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& k_ = C[0];
	const FVal& x_ = C[1];
	return Do(F_addEntry, {P1->V[0], P0->V[0], k_, x_});
}

/* filter, line 3349 */
static FVal F_filter_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	const FVal& k_ = C[1];
	return FVal((!Is(k_, A.loot_) || (!Same(Get(x_, A.id_), P1->V[0]))));
}

/* set, line 3349 */
static FVal F_set_10(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	const FVal& k_ = C[1];
	return Do(F_addEntry, {P1->V[0], P0->V[0], k_, x_});
}

/* line 3349 */
static FVal F_fn_1324(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_pickRecord, {Get(e_, A.currentTarget_), Obj({{A.kinds_, Arr({V(A.item_), V(A.loot_)})}, {A.filter_, Fn(F_filter_1, P0)}, {A.create_, FVal(false)}, {A.set_, Fn(F_set_10, P0)}})});
}

/* adder, line 3349 */
static FVal F_adder_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3242 = NewEnv(P0, 1);
	E3242->V[0] = C[0];
	return Do(F_html, {Tpl(553), Do(F_dropFor, {Arr({V(A.item_), V(A.loot_)}), Fn(F_fn_1323, E3242)}), Fn(F_fn_1324, E3242), Do(F_icon, {V(A.plus_)})});
}

/* line 3351 */
static FVal F_fn_1325(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Call(P0->V[4], {V(A.chance_), v_, V(K[3499])});
}

/* line 3351 */
static FVal F_fn_1326(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Call(P0->V[4], {V(A.most_value_), v_, V(K[3500])});
}

/* line 3351 */
static FVal F_fn_1327(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {V(A.loot_), P0->V[0], V(A.choose_), v_, V(K[3501])});
}

/* line 3352 */
static FVal F_fn_1328(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Call(P0->V[4], {V(A.picks_min_), FVal(JsMax({0., JsRound(Num(v_))})), V(K[3504])});
}

/* line 3352 */
static FVal F_fn_1329(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Call(P0->V[4], {V(A.picks_max_), FVal(JsMax({0., JsRound(Num(v_))})), V(K[3504])});
}

/* line 3352 */
static FVal F_fn_1330(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setField, {V(A.loot_), P0->V[0], V(A.again_), (Truthy(Get(P0->V[1], A.again_)) ? FVal() : FVal(true)), V(K[3507])});
}

/* line 3352 */
static FVal F_fn_1331(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal e_ = ItemAt(Q1, 0);
	FVal i_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(558), P->EntryRow_, Get(e_, A.id_), P0->V[0], P0->V[1], e_, i_, P0->V[3]});
}

/* line 3353 */
static FVal F_fn_1332(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal e_ = ItemAt(Q1, 0);
	FVal i_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(560), P->EntryRow_, Get(e_, A.id_), P0->V[0], P0->V[1], e_, i_, P0->V[3]});
}

/* LootStage, line 3346 */
FVal F_LootStage(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	double D1 = 0;
	FEnvPtr E3233 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	FVal __ = Get(Q1, A.kind_);
	E3233->V[0] = Get(Q1, A.id_);
	E3233->V[1] = Get(Q1, A.r_);
	E3233->V[2] = Do(F_lootUi, {E3233->V[0]});
	FVal T_ = Do(F_atLevel, {E3233->V[1], Get(E3233->V[1], A.by_level_), Get(E3233->V[2], A.level_)});
	E3233->V[3] = Do(F_useMemo, {Fn(F_fn_1316, E3233), Arr({E3233->V[1], Get(P->S_, A.db_), Get(P->S_, A.world_), Get(E3233->V[2], A.level_), Get(E3233->V[2], A.party_), Get(E3233->V[2], A.fortune_), Get(E3233->V[2], A.misses_)})});
	FVal pool_ = Send(Send(Get(E3233->V[1], A.entries_), A.map_, {Fn(F_fn_1317, E3233)}), A.filter_, {Fn(F_fn_1318, E3233)});
	FVal ch_ = Send(Send(Get(E3233->V[1], A.entries_), A.map_, {Fn(F_fn_1319, E3233)}), A.filter_, {Fn(F_fn_1320, E3233)});
	FVal worth_ = Do(F_sum, {Send(Get(E3233->V[1], A.entries_), A.map_, {Fn(F_fn_1321, E3233)})});
	double none_ = (((D1 = Num((T1 = Get(T_, A.chance_), IsNil(T1) ? FVal(1.) : T1)), D1 * ((Truthy(LenN(pool_)) && (Gt((T2 = Get(T_, A.picks_min_), IsNil(T2) ? FVal(1.) : T2), 0.))) ? 0. : (Num(Send(ch_, A.reduce_, {Fn(F_fn_1322, E3233), FVal(1.)})) * (Truthy(LenN(pool_)) ? (1. / ((Num((T3 = Get(T_, A.picks_max_), IsNil(T3) ? FVal(1.) : T3)) - Num((T4 = Get(T_, A.picks_min_), IsNil(T4) ? FVal(0.) : T4))) + 1.)) : 1.)))) + 1.) - Num((T5 = Get(T_, A.chance_), IsNil(T5) ? FVal(1.) : T5)));
	E3233->V[4] = Fn(F_up_3, E3233);
	FVal adder_ = Fn(F_adder_1, E3233);
	return Do(F_html, {Tpl(554), P->Level_, E3233->V[0], E3233->V[1], P->SayNum_, (T6 = Get(T_, A.chance_), IsNil(T6) ? FVal(1.) : T6), Fn(F_fn_1325, E3233), Do(F_pct, {Do(F_clamp, {FVal(none_), FVal(0.), FVal(1.)})}), P->Art_, FVal(15.), Do(F_fmt, {worth_, FVal(1.)}), P->Num_, Get(T_, A.most_value_), FVal(Endless), FVal(1.), FVal(!IsNil(Do(F_layerOf, {E3233->V[1], V(A.most_value_), Get(E3233->V[2], A.level_)}))), Fn(F_fn_1326, E3233), P->Num_, Get(E3233->V[1], A.choose_), V(A.all_), FVal(1.), Fn(F_fn_1327, E3233), (!IsNil(Get(T_, A.times_)) ? Do(F_html, {Tpl(555), Do(F_fmt, {Get(T_, A.times_)})}) : FVal(false)), (!IsNil(Get(T_, A.quality_bias_)) ? Do(F_html, {Tpl(556), Do(F_fmt, {Get(T_, A.quality_bias_)})}) : FVal(false)), P->SayNum_, (T7 = Get(T_, A.picks_min_), IsNil(T7) ? FVal(1.) : T7), Fn(F_fn_1328, E3233), P->SayNum_, (T8 = Get(T_, A.picks_max_), IsNil(T8) ? FVal(1.) : T8), Fn(F_fn_1329, E3233), Do(F_cx, {V(A.chip_), (T9 = Get(E3233->V[1], A.again_), Truthy(T9) ? V(A.on_) : T9)}), (Truthy(Get(E3233->V[1], A.again_)) ? V(K[3505]) : V(K[3506])), Fn(F_fn_1330, E3233), (Truthy(Get(E3233->V[1], A.again_)) ? V(K[3508]) : V(K[3509])), P->Spectrum_, E3233->V[0], E3233->V[1], (Truthy(LenN(pool_)) ? Do(F_html, {Tpl(557), Send(pool_, A.map_, {Fn(F_fn_1331, E3233)})}) : Null), Call(adder_, {V(A.weight_)}), (Truthy(LenN(ch_)) ? Do(F_html, {Tpl(559), Send(ch_, A.map_, {Fn(F_fn_1332, E3233)})}) : Null), Call(adder_, {V(A.chance_)}), P->OpenIt_, E3233->V[0], E3233->V[1]});
}

/* open, line 3357 */
static FVal F_open_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FVal seed_ = ((Truthy(Get(P0->V[2], A.res_)) && !Truthy(Get(P0->V[2], A.lockSeed_))) ? FVal((Mod((double(uint32(I32(((double(int32(uint32(I32(Num(Get(P0->V[2], A.seed_)))) * uint32(I32(1103515245.))))) + 12345.))) >> (I32(0.) & 31))), 100000.))) : Get(P0->V[2], A.seed_));
	FVal ctx_ = Do(F_lootCtx, {P0->V[2], P0->V[1]});
	FVal out_ = Do(F_rollLoot, {P0->V[1], FObjB().Spread(ctx_).Set(A.rng_, Do(F_stream, {seed_})).Set(A.tally_, (T1 = Get(P0->V[2], A.live_), Truthy(T1) ? T1 : Get(ctx_, A.tally_))).End()});
	Do(F_setUi, {V(A.loot_), P0->V[0], Obj({{A.res_, out_}, {A.seed_, seed_}, {A.n_, (Add((T2 = Get(P0->V[2], A.n_), Truthy(T2) ? T2 : FVal(0.)), FVal(1.)))}, {A.took_, Null}})});
	return FVal();
}

/* line 3358 */
static FVal F_fn_1333(const FCall& C)
{
	const FVal& a_ = C[0];
	return Get(a_, A.actions_);
}

/* take, line 3358 */
static FVal F_take_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& i_ = C[0];
	FVal list_ = (IsNil(i_) ? Get(P0->V[3], A.awards_) : Arr({GetAt(Get(P0->V[3], A.awards_), i_)}));
	FVal out_ = Do(F_keep, {Do(F_commit, {(Add(V(K[2422]), Get(P0->V[1], A.title_))), Get(P->S_, A.world_), Send(list_, A.flatMap_, {Fn(F_fn_1333, P0)}), NewObj(), V(A.loot_)})});
	if (Truthy(Get(out_, A.ok_)))
	{
		Do(F_setUi, {V(A.loot_), P0->V[0], Obj({{A.took_, (IsNil(i_) ? V(A.all_) : i_)}})});
	}
	return FVal();
}

/* line 3359 */
static FVal F_fn_1334(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(P0->V[0], A.entry_))));
}

/* inWords, line 3359 */
static FVal F_inWords_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3259 = NewEnv(P0, 1);
	E3259->V[0] = C[0];
	FVal e_ = Send(Get(P0->V[1], A.entries_), A.find_, {Fn(F_fn_1334, E3259)});
	FVal t_ = (Truthy(e_) ? Get(Do(F_entryWhat, {e_}), A.title_) : V(K[3517]));
	return (Truthy(Get(E3259->V[0], A.gate_)) ? Cat({V(K[3518]), (Truthy(Get(E3259->V[0], A.hit_)) ? V(A.opens_) : V(K[3519]))}) : (Truthy(Get(E3259->V[0], A.skip_)) ? Cat({t_, V(K[3520]), (Is(Get(E3259->V[0], A.skip_), A.limit_) ? V(K[3521]) : (Is(Get(E3259->V[0], A.skip_), A.worth_) ? V(K[3522]) : V(K[3523])))}) : (Truthy(Get(E3259->V[0], A.sure_)) ? Cat({t_, V(K[3524])}) : (Truthy(Get(E3259->V[0], A.pick_)) ? Cat({V(K[3525]), Get(E3259->V[0], A.pick_), V(K[458]), t_}) : Cat({t_, V(K[458]), (Truthy(Get(E3259->V[0], A.hit_)) ? V(A.yes_) : V(A.no_))})))));
}

/* line 3361 */
static FVal F_fn_1336(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(P0->V[0], A.entry_))));
}

/* line 3361 */
static FVal F_fn_1337(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {P0->V[1]});
}

/* line 3361 */
static FVal F_fn_1335(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3261 = NewEnv(P0, 2);
	E3261->V[0] = C[0];
	E3261->V[1] = C[1];
	FVal e_ = Send(Get(P0->V[1], A.entries_), A.find_, {Fn(F_fn_1336, E3261)});
	FVal t_ = Do(F_entryWhat, {e_});
	FVal q_ = GetAt(P->QUALITY_, Get(E3261->V[0], A.quality_));
	return Do(F_html, {Tpl(564), E3261->V[1], Do(F_cx, {V(A.get_), (((!IsNil(Get(P0->V[2], A.took_)) && !Is(Get(P0->V[2], A.took_), A.all_)) && (!Same(Get(P0->V[2], A.took_), E3261->V[1]))) ? V(A.left_) : FVal(false))}), FVal((!Truthy(Get(P0->V[1], A.choose_)) || !IsNil(Get(P0->V[2], A.took_)))), Obj({{K[3539], (Truthy(q_) ? GetAt(q_, 1.) : V(K[3540]))}, {A.animationDelay_, (Add(FVal((Num(E3261->V[1]) * 90.)), V(A.ms_)))}}), (Truthy(Get(t_, A.k_)) ? (Add((Add(Get(t_, A.k_), V(K[31]))), Get(t_, A.id_))) : FVal()), Fn(F_fn_1337, E3261), P->RecArt_, Get(t_, A.k_), Get(t_, A.r_), FVal(38.), Get(t_, A.title_), ((Gt(Get(E3261->V[0], A.n_), 1.)) ? (Add(V(K[1546]), Do(F_fmt, {Get(E3261->V[0], A.n_)}))) : V(K[5])), (Truthy(q_) ? (Add(V(K[6]), GetAt(q_, 0.))) : V(K[5])), (Truthy(Get(E3261->V[0], A.trimmed_)) ? V(K[3541]) : V(K[5]))});
}

/* line 3361 */
static FVal F_fn_1338(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return ((Truthy(Get(P0->V[1], A.choose_)) && (LenN(Get(P0->V[3], A.awards_)) > 1.)) ? Do(F_toast, {Cat({V(K[1203]), Get(P0->V[1], A.choose_), V(K[3546])})}) : Call(P0->V[4], {}));
}

/* line 3362 */
static FVal F_fn_1339(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(567), i_, (Truthy(Get(d_, A.hit_)) ? V(A.y_) : V(K[5])), Call(P0->V[5], {d_}), (!IsNil(Get(d_, A.u_)) ? Do(F_html, {Tpl(568), (Truthy(Get(d_, A.pick_)) ? Cat({V(K[3551]), Do(F_fmt, {Get(d_, A.u_), FVal(4.)})}) : Cat({V(K[3551]), Do(F_fmt, {Get(d_, A.u_), FVal(4.)}), V(K[3552]), Do(F_fmt, {Get(d_, A.p_), FVal(4.)})})), Cat({V(K[2095]), FVal((Num(Get(d_, A.p_)) * 100.)), V(K[29])}), Cat({V(K[3012]), FVal((Num(Get(d_, A.u_)) * 100.)), V(K[29])})}) : FVal(false))});
}

/* line 3363 */
static FVal F_fn_1341(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.loot_), P1->V[0], FObjB().SetAt(P0->V[0], v_).End()});
}

/* line 3363 */
static FVal F_fn_1340(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3266 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E3266->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	FVal a_ = ItemAt(Q1, 2);
	FVal b_ = ItemAt(Q1, 3);
	FVal s_ = ItemAt(Q1, 4);
	return Do(F_html, {Tpl(569), E3266->V[0], t_, P->Slider_, GetAt(P0->V[2], E3266->V[0]), a_, b_, s_, t_, Fn(F_fn_1341, E3266), Do(F_fmt, {GetAt(P0->V[2], E3266->V[0])})});
}

/* line 3363 */
static FVal F_fn_1342(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.loot_), P0->V[0], Obj({{A.seed_, v_}, {A.res_, Null}})});
}

/* act, line 3363 */
static FVal F_act_89(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.loot_), P0->V[0], Obj({{A.lockSeed_, FVal(!Truthy(Get(P0->V[2], A.lockSeed_)))}})});
}

/* OpenIt, line 3356 */
FVal F_OpenIt(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E3255 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E3255->V[0] = Get(Q1, A.id_);
	E3255->V[1] = Get(Q1, A.r_);
	E3255->V[2] = Do(F_lootUi, {E3255->V[0]});
	E3255->V[3] = Get(E3255->V[2], A.res_);
	FVal open_ = Fn(F_open_2, E3255);
	E3255->V[4] = Fn(F_take_1, E3255);
	E3255->V[5] = Fn(F_inWords_1, E3255);
	return Do(F_html, {Tpl(561), Do(F_cx, {V(A.chestbox_), (Truthy(E3255->V[3]) ? V(A.open_) : E3255->V[3])}), (T1 = Get(E3255->V[2], A.n_), Truthy(T1) ? T1 : FVal(0.)), P->Art_, (Truthy(GetAt(P->ART_, Do(F_artOf, {E3255->V[1]}))) ? Do(F_artOf, {E3255->V[1]}) : V(A.chest_)), FVal(84.), (Truthy(E3255->V[3]) ? Do(F_html, {Tpl(562)}) : E3255->V[3]), open_, Do(F_icon, {V(A.dice_)}), (Truthy(E3255->V[3]) ? V(K[3534]) : V(K[3535])), (Truthy(E3255->V[3]) ? Do(F_html, {Tpl(563), Do(F_cx, {V(A.gets_), (T3 = (T2 = Get(E3255->V[1], A.choose_), Truthy(T2) ? FVal((LenN(Get(E3255->V[3], A.awards_)) > 1.)) : T2), Truthy(T3) ? V(A.offer_) : T3)}), (Add(V(A.g_), Get(E3255->V[2], A.n_))), (Truthy(LenN(Get(E3255->V[3], A.awards_))) ? Send(Get(E3255->V[3], A.awards_), A.map_, {Fn(F_fn_1335, E3255)}) : Do(F_html, {Tpl(565), (Truthy(Get(E3255->V[3], A.gate_)) ? V(K[3543]) : V(K[3544]))})), ((LenN(Get(E3255->V[3], A.awards_)) > 0.) ? Do(F_html, {Tpl(566), FVal(!IsNil(Get(E3255->V[2], A.took_))), Fn(F_fn_1338, E3255), Do(F_icon, {V(A.bag_)}), (!IsNil(Get(E3255->V[2], A.took_)) ? V(K[3547]) : ((Truthy(Get(E3255->V[1], A.choose_)) && (LenN(Get(E3255->V[3], A.awards_)) > 1.)) ? Cat({V(K[1203]), Get(E3255->V[1], A.choose_), V(K[1423]), FVal(LenN(Get(E3255->V[3], A.awards_)))}) : Cat({V(K[3548]), Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(Get(P->S_, A.world_), A.who_)})})))}) : FVal(false)), Send(Get(E3255->V[3], A.draws_), A.map_, {Fn(F_fn_1339, E3255)})}) : E3255->V[3]), Send(Arr({Arr({V(A.party_), V(A.Players_), FVal(1.), FVal(4.), FVal(1.)}), Arr({V(A.fortune_), V(A.Fortune_), FVal(0.), FVal(200.), FVal(5.)}), Arr({V(A.misses_), V(K[2763]), FVal(0.), FVal(60.), FVal(1.)})}), A.map_, {Fn(F_fn_1340, E3255)}), P->Num_, Get(E3255->V[2], A.seed_), FVal(0.), Fn(F_fn_1342, E3255), Do(F_btn, {Obj({{A.icon_, (Truthy(Get(E3255->V[2], A.lockSeed_)) ? V(A.lock_) : V(A.unlock_))}, {A.kind_, V(K[2303])}, {A.tip_, (Truthy(Get(E3255->V[2], A.lockSeed_)) ? V(K[3556]) : V(K[3557]))}, {A.act_, Fn(F_act_89, E3255)}})})});
}

/* line 3368 */
static FVal F_fn_1344(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(a_) - Num(b_)));
}

/* line 3368 */
static FVal F_fn_1343(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	FVal rng_ = Do(F_stream, {(T1 = Get(P0->V[2], A.fseed_), Truthy(T1) ? T1 : FVal(11.))});
	FVal hit_ = NewObj();
	FVal units_ = NewObj();
	FVal vals_ = NewArr();
	double empty_ = 0.;
	FVal run_ = NewObj();
	{
		double i_ = 0.;
		for (; (Lt(i_, P0->V[3])); void((i_++)))
		{
			FVal o_ = Do(F_rollLoot, {P0->V[1], FObjB().Spread(P0->V[4]).Set(A.rng_, rng_).Set(A.tally_, (Truthy(Get(P0->V[2], A.chain_)) ? run_ : Get(P0->V[4], A.tally_))).End()});
			if (Truthy(Get(P0->V[2], A.chain_)))
			{
				(run_ = Get(o_, A.tally_));
			}
			if (!Truthy(LenN(Get(o_, A.awards_))))
			{
				(empty_++);
			}
			FVal v_ = FVal(0.);
			FVal seen_ = NewSet(FVal());
			for (FIter Q1(Get(o_, A.awards_)); Q1.Next();)
			{
				FVal a_ = Q1.Value;
				if (!Truthy(Send(seen_, A.has_, {Get(a_, A.entry_)})))
				{
					Put(hit_, Get(a_, A.entry_), (Add((T2 = GetAt(hit_, Get(a_, A.entry_)), Truthy(T2) ? T2 : FVal(0.)), FVal(1.))));
					Send(seen_, A.add_, {Get(a_, A.entry_)});
				}
				Put(units_, Get(a_, A.entry_), (Add((T3 = GetAt(units_, Get(a_, A.entry_)), Truthy(T3) ? T3 : FVal(0.)), Get(a_, A.n_))));
				(v_ = (Add(v_, Get(a_, A.value_))));
			}
			Send(vals_, A.push_, {v_});
		}
	}
	Send(vals_, A.sort_, {Fn(F_fn_1344, P0)});
	return Obj({{A.hit_, hit_}, {A.units_, units_}, {A.vals_, vals_}, {A.empty_, FVal(empty_)}});
}

/* line 3369 */
static FVal F_fn_1345(const FCall& C)
{
	return FVal(0.);
}

/* wil, line 3369 */
static FVal F_wil_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	double p_ = (Num(k_) / Num(P0->V[3]));
	double z_ = 1.96;
	double d_ = (1. + ((z_ * z_) / Num(P0->V[3])));
	double c_ = (p_ + (((z_ * z_) / 2.) / Num(P0->V[3])));
	double s_ = (z_ * FMath::Sqrt((((p_ * (1. - p_)) / Num(P0->V[3])) + ((((z_ * z_) / 4.) / Num(P0->V[3])) / Num(P0->V[3])))));
	return Arr({FVal(((c_ - s_) / d_)), FVal(((c_ + s_) / d_))});
}

/* line 3370 */
static FVal F_fn_1347(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return Get(GetAt(P0->V[5], Get(q_, A.id_)), A.p_);
}

/* line 3370 */
static FVal F_fn_1346(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& e_ = C[0];
	FVal t_ = Do(F_entryWhat, {e_});
	FVal k_ = (T1 = GetAt(Get(P0->V[6], A.hit_), Get(e_, A.id_)), Truthy(T1) ? T1 : FVal(0.));
	const FVal Q1 = Call(P0->V[8], {k_});
	const FVal Q2 = AsList(Q1);
	FVal a_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal ex_ = Get(GetAt(P0->V[5], Get(e_, A.id_)), A.p_);
	double top_ = JsMaxOf(FArrB().Spread(Send(Get(P0->V[1], A.entries_), A.map_, {Fn(F_fn_1347, P0)})).Add(FVal(0.01)).List());
	return Do(F_html, {Tpl(571), Get(e_, A.id_), P->RecArt_, Get(t_, A.k_), Get(t_, A.r_), FVal(20.), Get(t_, A.title_), (Truthy(Get(P0->V[2], A.chain_)) ? V(K[22]) : Do(F_pct, {ex_, FVal(2.)})), Do(F_cx, {V(K[3570]), ((!Truthy(Get(P0->V[2], A.chain_)) && ((Lt(ex_, a_)) || (Gt(ex_, b_)))) ? V(A.warn_) : V(A.live_))}), Do(F_pct, {FVal((Num(k_) / Num(P0->V[3]))), FVal(2.)}), Cat({V(K[3012]), FVal(((Num(a_) / top_) * 96.)), V(K[3248]), FVal(JsMax({0.6, (((Num(b_) - Num(a_)) / top_) * 96.)})), V(K[29])}), (!Truthy(Get(P0->V[2], A.chain_)) ? Do(F_html, {Tpl(572), Cat({V(K[3012]), FVal(((Num(ex_) / top_) * 96.)), V(K[29])})}) : FVal(false)), Do(F_fmt, {FVal((Num((T2 = GetAt(Get(P0->V[6], A.units_), Get(e_, A.id_)), Truthy(T2) ? T2 : FVal(0.))) / Num(P0->V[3]))), FVal(2.)})});
}

/* line 3371 */
static FVal F_fn_1348(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.k_, (Truthy((Mod(Num(i_), 6.))) ? V(K[5]) : Do(F_fmt, {FVal(((Num(P0->V[7]) * Num(i_)) / 24.)), FVal(0.)}))}, {A.v_, v_}, {A.tip_, Cat({Do(F_fmt, {FVal(((Num(P0->V[7]) * Num(i_)) / 24.)), FVal(0.)}), V(K[1214]), Do(F_fmt, {FVal(((Num(P0->V[7]) * Num((Add(i_, FVal(1.))))) / 24.)), FVal(0.)}), V(K[3573]), Do(F_pct, {FVal((Num(v_) / Num(P0->V[3])))})})}});
}

/* line 3371 */
static FVal F_fn_1349(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.loot_), P0->V[0], Obj({{A.trials_, v_}})});
}

/* line 3371 */
static FVal F_fn_1350(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.loot_), P0->V[0], Obj({{A.chain_, v_}})});
}

/* act, line 3371 */
static FVal F_act_90(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	return Do(F_setUi, {V(A.loot_), P0->V[0], Obj({{A.fseed_, (Add((T1 = Get(P0->V[2], A.fseed_), Truthy(T1) ? T1 : FVal(11.)), FVal(1.)))}})});
}

/* ForecastTab, line 3366 */
FVal F_ForecastTab(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E3270 = NewEnv(nullptr, 9);
	const FVal Q1 = C[0];
	E3270->V[0] = Get(Q1, A.id_);
	E3270->V[1] = Get(Q1, A.r_);
	E3270->V[2] = Do(F_lootUi, {E3270->V[0]});
	E3270->V[3] = (T1 = Get(E3270->V[2], A.trials_), Truthy(T1) ? T1 : FVal(2000.));
	E3270->V[4] = Do(F_lootCtx, {E3270->V[2], E3270->V[1]});
	E3270->V[5] = Do(F_lootOdds, {E3270->V[1], E3270->V[4]});
	const FVal Q2 = Do(F_useState, {Null});
	const FVal Q3 = AsList(Q2);
	FVal busy_ = ItemAt(Q3, 0);
	FVal setBusy_ = ItemAt(Q3, 1);
	E3270->V[6] = Do(F_useMemo, {Fn(F_fn_1343, E3270), Arr({E3270->V[1], Get(P->S_, A.db_), E3270->V[3], Get(E3270->V[2], A.level_), Get(E3270->V[2], A.party_), Get(E3270->V[2], A.fortune_), Get(E3270->V[2], A.misses_), Get(E3270->V[2], A.chain_), Get(E3270->V[2], A.fseed_)})});
	E3270->V[7] = (T3 = (T2 = Get(E3270->V[6], A.vals_), GetAt(T2, FMath::FloorToDouble((Num(E3270->V[3]) * 0.98)))), Truthy(T3) ? T3 : FVal(1.));
	FVal bins_ = Send(Do(F_range, {FVal(24.)}), A.map_, {Fn(F_fn_1345, E3270)});
	for (FIter Q4(Get(E3270->V[6], A.vals_)); Q4.Next();)
	{
		FVal v_ = Q4.Value;
		{
			(StepAt(bins_, FVal(JsMin({23., FMath::FloorToDouble(((Num(v_) / Num((Truthy(E3270->V[7]) ? E3270->V[7] : FVal(1.)))) * 23.999))})), 1, false));
		}
	}
	double mean_ = (Num(Do(F_sum, {Get(E3270->V[6], A.vals_)})) / Num(E3270->V[3]));
	E3270->V[8] = Fn(F_wil_1, E3270);
	return Do(F_html, {Tpl(570), Send(Get(E3270->V[1], A.entries_), A.map_, {Fn(F_fn_1346, E3270)}), Do(F_fmt, {FVal(mean_), FVal(1.)}), Do(F_fmt, {GetAt(Get(E3270->V[6], A.vals_), (double(I32(Num(E3270->V[3])) >> (I32(1.) & 31))))}), Do(F_pct, {FVal((Num(Get(E3270->V[6], A.empty_)) / Num(E3270->V[3]))), FVal(1.)}), P->Bars_, FVal(100.), Send(bins_, A.map_, {Fn(F_fn_1348, E3270)}), P->Seg_, E3270->V[3], Fn(F_fn_1349, E3270), Arr({Arr({FVal(500.), V(K[3574])}), Arr({FVal(2000.), V(K[3575])}), Arr({FVal(20000.), V(K[3576])})}), P->Seg_, FVal(!!Truthy(Get(E3270->V[2], A.chain_))), Fn(F_fn_1350, E3270), Arr({Arr({FVal(false), V(A.Fresh_), Null, V(K[3577])}), Arr({FVal(true), V(K[3578]), Null, V(K[3579])})}), Do(F_btn, {Obj({{A.icon_, V(A.refresh_)}, {A.kind_, V(K[2303])}, {A.tip_, V(K[3580])}, {A.act_, Fn(F_act_90, E3270)}})})});
}

/* line 3375 */
static FVal F_fn_1351(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal((!IsNil(Get(e_, A.chance_)) && (Lt(Get(e_, A.chance_), 1.))));
}

/* line 3375 */
static FVal F_fn_1352(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.id_), Get(P0->V[2], A.pick_))));
}

/* line 3375 */
static FVal F_fn_1353(const FCall& C)
{
	FVal T1;
	const FVal& x_ = C[0];
	return (T1 = Get(x_, A.help_step_), Truthy(T1) ? T1 : Get(x_, A.help_after_));
}

/* p, line 3377 */
static FVal F_p_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return Do(F_entryChance, {P0->V[3], FObjB().Spread(Do(F_lootCtx, {P0->V[2], P0->V[1]})).Set(A.tally_, FObjB().SetAt(Do(F_counterOf, {P0->V[3]}), Obj({{A.misses_, m_}})).End()).End()});
}

/* line 3377 */
static FVal F_fn_1354(const FCall& C)
{
	FEnv* const P0 = C.Env;
	double q_ = 1.;
	double k_ = 0.;
	while (((q_ > 0.01) && (k_ < 240.)))
	{
		(q_ *= (1. - Num(Call(P0->V[4], {FVal((k_++))}))));
	}
	return FVal(k_);
}

/* line 3377 */
static FVal F_fn_1355(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal((Ge(GetAt(x_, 1.), 0.5)));
}

/* line 3378 */
static FVal F_fn_1356(const FCall& C)
{
	const FVal& x_ = C[0];
	return Arr({Get(x_, A.id_), Get(Do(F_entryWhat, {x_}), A.title_)});
}

/* line 3378 */
static FVal F_fn_1357(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.loot_), P0->V[0], Obj({{A.pick_, v_}})});
}

/* line 3378 */
static FVal F_fn_1358(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_pct, {v_, FVal(0.)});
}

/* line 3378 */
static FVal F_fn_1359(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_fmt, {v_, FVal(0.)});
}

/* PityTab, line 3374 */
FVal F_PityTab(const FCall& C)
{
	FVal T1, T2, T3;
	double D1 = 0;
	FEnvPtr E3287 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E3287->V[0] = Get(Q1, A.id_);
	E3287->V[1] = Get(Q1, A.r_);
	E3287->V[2] = Do(F_lootUi, {E3287->V[0]});
	FVal list_ = Send(Get(E3287->V[1], A.entries_), A.filter_, {Fn(F_fn_1351, E3287)});
	E3287->V[3] = (T2 = (T1 = Send(list_, A.find_, {Fn(F_fn_1352, E3287)}), Truthy(T1) ? T1 : Send(list_, A.find_, {Fn(F_fn_1353, E3287)})), Truthy(T2) ? T2 : GetAt(list_, 0.));
	if (!Truthy(E3287->V[3]))
	{
		return Do(F_html, {Tpl(573)});
	}
	E3287->V[4] = Fn(F_p_1, E3287);
	double n_ = JsMin({240., JsMax({20., Num(Call(Fn(F_fn_1354, E3287), {}))})});
	double q_ = 1.;
	FVal chance_ = NewArr();
	FVal sofar_ = NewArr();
	double mean_ = 0.;
	{
		double m_ = 0.;
		for (; (m_ <= n_); void((m_++)))
		{
			Send(chance_, A.push_, {Arr({FVal((m_ + 1.)), Call(E3287->V[4], {FVal(m_)})})});
			(mean_ += (D1 = ((m_ + 1.) * q_), D1 * Num(Call(E3287->V[4], {FVal(m_)}))));
			(q_ *= (1. - Num(Call(E3287->V[4], {FVal(m_)}))));
			Send(sofar_, A.push_, {Arr({FVal((m_ + 1.)), FVal((1. - q_))})});
		}
	}
	FVal half_ = (T3 = Send(sofar_, A.find_, {Fn(F_fn_1355, E3287)}), IsNil(T3) ? FVal() : GetAt(T3, FVal(0.)));
	FVal i_ = Send(Get(E3287->V[1], A.entries_), A.indexOf_, {E3287->V[3]});
	FVal t_ = Do(F_entryWhat, {E3287->V[3]});
	return Do(F_html, {Tpl(574), P->Pick_, Get(E3287->V[3], A.id_), Send(list_, A.map_, {Fn(F_fn_1356, E3287)}), Fn(F_fn_1357, E3287), P->NumF_, E3287->V[0], Cat({V(K[1637]), i_, V(K[3593])}), FVal(100.), FVal(0.), FVal(1.), FVal(0.005), FVal(0.), P->NumF_, E3287->V[0], Cat({V(K[1637]), i_, V(K[3594])}), FVal(1.), V(A.never_), (Truthy(half_) ? Do(F_fmt, {half_}) : (Add(V(K[3595]), FVal(n_)))), Do(F_fmt, {FVal(mean_), FVal(1.)}), P->Plot_, FVal(JsMax({120., (Num(Do(F_dockHeight, {V(A.loot_)})) - 60.)})), Arr({Obj({{A.pts_, sofar_}, {A.tone_, V(K[2406])}, {A.area_, FVal(true)}, {A.name_, V(K[3596])}}), Obj({{A.pts_, chance_}, {A.tone_, V(K[371])}, {A.name_, V(K[3597])}, {A.step_, FVal(true)}})}), Arr({FVal(0.), FVal(1.)}), Fn(F_fn_1358, E3287), Fn(F_fn_1359, E3287), (Truthy(half_) ? Arr({Obj({{A.x_, half_}, {A.y_, GetAt(GetAt(sofar_, (Num(half_) - 1.)), 1.)}, {A.tone_, V(K[2406])}, {A.label_, V(A.half_)}})}) : NewArr()), (Add(Get(E3287->V[2], A.misses_), FVal(1.)))});
}

/* line 3383 */
static FVal F_fn_1360(const FCall& C)
{
	const FVal& c_ = C[0];
	return Do(F_html, {Tpl(576), Get(c_, A.k_), Get(c_, A.tip_), Get(c_, A.t_)});
}

/* line 3383 */
static FVal F_fn_1362(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.loot_), P1->V[0], Obj({{A.level_, P0->V[0]}})});
}

/* line 3383 */
static FVal F_fn_1365(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2, T3, T4, T5;
	const FVal& d_ = C[0];
	if (!Truthy(P2->V[0]))
	{
		Put(d_, Get(P1->V[0], A.k_), P0->V[0]);
	}
	else
	{
		(T1 = d_, T2 = Get(T1, A.by_level_), Truthy(T2) ? T2 : Put(T1, A.by_level_, NewObj()));
		FVal L_ = (T3 = Get(d_, A.by_level_), T4 = P2->V[0], T5 = Get(T3, T4), Truthy(T5) ? T5 : Put(T3, T4, NewObj()));
		if (IsUndef(P0->V[0]))
		{
			(Del(L_, Get(P1->V[0], A.k_)));
		}
		else
		{
			Put(L_, Get(P1->V[0], A.k_), P0->V[0]);
		}
		if (!Truthy(LenN(Keys(L_))))
		{
			(Del(Get(d_, A.by_level_), P2->V[0]));
		}
		if (!Truthy(LenN(Keys(Get(d_, A.by_level_)))))
		{
			(Del(d_, A.by_level_));
		}
	}
	return FVal();
}

/* line 3383 */
static FVal F_fn_1364(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E3305 = NewEnv(P0, 1);
	E3305->V[0] = C[0];
	return Call(P2->V[3], {P1->V[0], Fn(F_fn_1365, E3305), (Add((Add(V(A.lv_), P1->V[0])), Get(P0->V[0], A.k_)))});
}

/* line 3383 */
static FVal F_fn_1363(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	FEnvPtr E3304 = NewEnv(P0, 1);
	E3304->V[0] = C[0];
	FVal v_ = (Truthy(P0->V[0]) ? (T1 = Get(P1->V[1], A.by_level_), IsNil(T1) ? FVal() : (T2 = GetAt(T1, P0->V[0]), IsNil(T2) ? FVal() : GetAt(T2, Get(E3304->V[0], A.k_)))) : GetAt(P1->V[1], Get(E3304->V[0], A.k_)));
	return Do(F_html, {Tpl(578), Get(E3304->V[0], A.k_), ((!Truthy(P0->V[0]) && Truthy(Get(E3304->V[0], A.rate_))) ? Do(F_html, {Tpl(579)}) : Do(F_html, {Tpl(580), P->Num_, v_, (T3 = GetAt(Do(F_atLevel, {P1->V[1], Get(P1->V[1], A.by_level_), P0->V[0]}), Get(E3304->V[0], A.k_)), IsNil(T3) ? FVal(1.) : T3), FVal((Gt(P0->V[0], 0.))), FVal(((Gt(P0->V[0], 0.)) && !IsNil(v_))), Get(E3304->V[0], A.scale_), FVal((Truthy(Get(E3304->V[0], A.rate_)) ? 0.01 : 0.)), Get(E3304->V[0], A.max_), (Truthy(Get(E3304->V[0], A.rate_)) ? FVal(0.1) : FVal()), Get(E3304->V[0], A.whole_), Cat({V(K[3438]), P0->V[0], V(K[6]), Do(F_words, {Get(E3304->V[0], A.k_)})}), Fn(F_fn_1364, E3304)}))});
}

/* line 3383 */
static FVal F_fn_1361(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3302 = NewEnv(P0, 1);
	E3302->V[0] = C[0];
	return Do(F_html, {Tpl(577), E3302->V[0], ((Same(Get(P0->V[4], A.level_), E3302->V[0])) ? V(A.at_) : V(K[5])), Fn(F_fn_1362, E3302), (Truthy(E3302->V[0]) ? E3302->V[0] : V(A.Base_)), Send(P0->V[2], A.map_, {Fn(F_fn_1363, E3302)})});
}

/* LevelTable, line 3381 */
FVal F_LevelTable(const FCall& C)
{
	FEnvPtr E3300 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E3300->V[0] = Get(Q1, A.id_);
	E3300->V[1] = Get(Q1, A.o_);
	E3300->V[2] = Get(Q1, A.cols_);
	E3300->V[3] = Get(Q1, A.set_);
	E3300->V[4] = Do(F_lootUi, {E3300->V[0]});
	return Do(F_html, {Tpl(575), Send(E3300->V[2], A.map_, {Fn(F_fn_1360, E3300)}), Send(Do(F_range, {FVal(5.)}), A.map_, {Fn(F_fn_1361, E3300)})});
}

/* line 3387 */
static FVal F_fn_1366(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((Same(Get(e_, A.id_), Get(P0->V[2], A.pick_))));
}

/* odds, line 3387 */
static FVal F_odds_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& k_ = C[0];
	return FVal((Num((T2 = (T1 = Get(P0->V[1], A.qualities_), IsNil(T1) ? FVal() : GetAt(T1, (Add(k_, FVal(1.))))), IsNil(T2) ? FVal(1.) : T2)) * (FMath::Pow(Num(P0->V[5]), Num(k_)))));
}

/* line 3388 */
static FVal F_fn_1369(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& d_ = C[0];
	(T1 = d_, T2 = Get(T1, A.qualities_), Truthy(T2) ? T2 : Put(T1, A.qualities_, NewObj()));
	if (IsUndef(P0->V[0]))
	{
		(Del(Get(d_, A.qualities_), (Add(P1->V[0], FVal(1.)))));
	}
	else
	{
		Put(Get(d_, A.qualities_), (Add(P1->V[0], FVal(1.))), P0->V[0]);
	}
	return FVal();
}

/* line 3388 */
static FVal F_fn_1368(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3312 = NewEnv(P0, 1);
	E3312->V[0] = C[0];
	return Do(F_change, {V(A.loot_), P1->V[0], V(K[3610]), Fn(F_fn_1369, E3312), (Add((Add(P1->V[0], V(A.q_))), P0->V[0]))});
}

/* line 3388 */
static FVal F_fn_1367(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	double D1 = 0;
	FEnvPtr E3311 = NewEnv(P0, 1);
	E3311->V[0] = C[0];
	return Do(F_html, {Tpl(583), P->Field_, E3311->V[0], Do(F_html, {Tpl(584), Cat({V(K[2496]), GetAt(GetAt(P->QUALITY_, (Add(E3311->V[0], FVal(1.)))), 1.)}), GetAt(GetAt(P->QUALITY_, (Add(E3311->V[0], FVal(1.)))), 0.)}), P->Num_, (T1 = Get(P0->V[1], A.qualities_), IsNil(T1) ? FVal() : GetAt(T1, (Add(E3311->V[0], FVal(1.))))), FVal(1.), FVal(0.), GetAt(GetAt(P->QUALITY_, (Add(E3311->V[0], FVal(1.)))), 0.), Fn(F_fn_1368, E3311), Do(F_pct, {FVal((D1 = Num(Call(P0->V[6], {E3311->V[0]})), D1 / Num(Do(F_sum, {Send(Do(F_range, {FVal(5.)}), A.map_, {P0->V[6]})})))), FVal(0.)}), P->Field_});
}

/* line 3388 */
static FVal F_fn_1370(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	const FVal& fn_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.loot_), P0->V[0], (Add(V(K[3475]), k_)), fn_, (Add(P0->V[0], m_))});
}

/* line 3388 */
static FVal F_fn_1371(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setArt, {V(A.loot_), P0->V[0], v_});
}

/* line 3388 */
static FVal F_fn_1373(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.desk_), A.shelf_, P0->V[0]);
	return FVal();
}

/* line 3388 */
static FVal F_fn_1372(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3316 = NewEnv(P0, 1);
	E3316->V[0] = C[0];
	return Do(F_change, {V(A.loot_), P0->V[0], V(K[3200]), Fn(F_fn_1373, E3316), (Add(P0->V[0], V(A.shelf_)))});
}

/* line 3389 */
static FVal F_fn_1374(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	return Call(P0->V[0], {GetAt(Get(d_, A.entries_), P1->V[3])});
}

/* up, line 3389 */
static FVal F_up_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3318 = NewEnv(P0, 1);
	const FVal& l_ = C[0];
	E3318->V[0] = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.loot_), P0->V[0], l_, Fn(F_fn_1374, E3318), (Truthy(m_) ? (Add((Add(P0->V[0], Get(P0->V[4], A.id_))), m_)) : m_)});
}

/* act, line 3390 */
static FVal F_act_91(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.loot_), P0->V[0], Obj({{A.pick_, Null}})});
}

/* line 3391 */
static FVal F_fn_1376(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.reward_, P0->V[0]);
	return FVal();
}

/* line 3391 */
static FVal F_fn_1375(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3321 = NewEnv(P0, 1);
	E3321->V[0] = C[0];
	return Call(P0->V[7], {V(K[3461]), Fn(F_fn_1376, E3321)});
}

/* line 3391 */
static FVal F_fn_1378(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	Put(d_, A.count_min_, P0->V[0]);
	if ((Lt((T1 = Get(d_, A.count_max_), IsNil(T1) ? FVal(1.) : T1), P0->V[0])))
	{
		Put(d_, A.count_max_, P0->V[0]);
	}
	return FVal();
}

/* line 3391 */
static FVal F_fn_1377(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3323 = NewEnv(P0, 1);
	E3323->V[0] = C[0];
	return Call(P0->V[7], {V(K[3629]), Fn(F_fn_1378, E3323), V(A.mn_)});
}

/* line 3391 */
static FVal F_fn_1380(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.count_max_, P0->V[0]);
	return FVal();
}

/* line 3391 */
static FVal F_fn_1379(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3325 = NewEnv(P0, 1);
	E3325->V[0] = C[0];
	return Call(P0->V[7], {V(K[3629]), Fn(F_fn_1380, E3325), V(A.mx_)});
}

/* line 3392 */
static FVal F_fn_1382(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.quality_min_, FVal(1.));
	Put(d_, A.quality_max_, FVal(5.));
	return FVal();
}

/* line 3392 */
static FVal F_fn_1381(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[7], {V(K[3634]), Fn(F_fn_1382, P0)});
}

/* line 3392 */
static FVal F_fn_1385(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	FVal n_ = (Add(P0->V[0], FVal(1.)));
	if ((Lt(n_, Get(d_, A.quality_min_))))
	{
		Put(d_, A.quality_min_, n_);
	}
	else
	{
		if ((Gt(n_, Get(d_, A.quality_max_))))
		{
			Put(d_, A.quality_max_, n_);
		}
		else
		{
			if (((Num(n_) - Num(Get(d_, A.quality_min_))) < (Num(Get(d_, A.quality_max_)) - Num(n_))))
			{
				Put(d_, A.quality_min_, FVal(JsMin({Num(Get(d_, A.quality_max_)), Num((Add(n_, FVal(((Same(n_, Get(d_, A.quality_min_))) ? 1. : 0.)))))})));
			}
			else
			{
				Put(d_, A.quality_max_, FVal(JsMax({Num(Get(d_, A.quality_min_)), (Num(n_) - ((Same(n_, Get(d_, A.quality_max_))) ? 1. : 0.))})));
			}
		}
	}
	return FVal();
}

/* line 3392 */
static FVal F_fn_1384(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[7], {V(K[3640]), Fn(F_fn_1385, P0)});
}

/* line 3392 */
static FVal F_fn_1383(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3329 = NewEnv(P0, 1);
	E3329->V[0] = C[0];
	FVal on_ = FVal(((Ge((Add(E3329->V[0], FVal(1.))), Get(P0->V[4], A.quality_min_))) && (Le((Add(E3329->V[0], FVal(1.))), Get(P0->V[4], A.quality_max_)))));
	return Do(F_html, {Tpl(590), E3329->V[0], Cat({V(K[3639]), GetAt(GetAt(P->QUALITY_, (Add(E3329->V[0], FVal(1.)))), 1.)}), (Truthy(on_) ? V(A.on_) : V(K[5])), ToText(on_), GetAt(GetAt(P->QUALITY_, (Add(E3329->V[0], FVal(1.)))), 0.), Fn(F_fn_1384, E3329), GetAt(GetAt(P->QUALITY_, (Add(E3329->V[0], FVal(1.)))), 0.)});
}

/* line 3392 */
static FVal F_fn_1387(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.quality_min_));
	(Del(d_, A.quality_max_));
	return FVal();
}

/* line 3392 */
static FVal F_fn_1386(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[7], {V(K[3641]), Fn(F_fn_1387, P0)});
}

/* line 3393 */
static FVal F_fn_1388(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	const FVal& fn_ = C[1];
	const FVal& m_ = C[2];
	return Call(P0->V[7], {(Add(V(K[3475]), k_)), fn_, m_});
}

/* line 3394 */
static FVal F_fn_1389(const FCall& C)
{
	return Do(F_openDock, {V(A.pity_)});
}

/* line 3395 */
static FVal F_fn_1391(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	if (Truthy(P0->V[0]))
	{
		Put(d_, A.only_when_, P0->V[0]);
	}
	else
	{
		(Del(d_, A.only_when_));
	}
	return FVal();
}

/* line 3395 */
static FVal F_fn_1390(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3336 = NewEnv(P0, 1);
	E3336->V[0] = C[0];
	return Call(P0->V[7], {V(K[3651]), Fn(F_fn_1391, E3336)});
}

/* LootInspect, line 3386 */
FVal F_LootInspect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	FEnvPtr E3308 = NewEnv(nullptr, 8);
	const FVal Q1 = C[0];
	FVal kind_ = Get(Q1, A.kind_);
	E3308->V[0] = Get(Q1, A.id_);
	E3308->V[1] = Get(Q1, A.r_);
	E3308->V[2] = Do(F_lootUi, {E3308->V[0]});
	E3308->V[3] = Send(Get(E3308->V[1], A.entries_), A.findIndex_, {Fn(F_fn_1366, E3308)});
	E3308->V[4] = GetAt(Get(E3308->V[1], A.entries_), E3308->V[3]);
	FVal p_ = (Add(V(K[1637]), E3308->V[3]));
	E3308->V[5] = (T1 = Get(Do(F_atLevel, {E3308->V[1], Get(E3308->V[1], A.by_level_), Get(E3308->V[2], A.level_)}), A.quality_bias_), IsNil(T1) ? FVal(1.) : T1);
	E3308->V[6] = Fn(F_odds_1, E3308);
	if (!Truthy(E3308->V[4]))
	{
		return Do(F_html, {Tpl(581), P->InspHead_, Do(F_html, {Tpl(582), P->RecArt_, E3308->V[1], FVal(26.)}), Get(E3308->V[1], A.title_), Send(Get(P->KINDS_, A.loot_), A.line_, {E3308->V[1]}), P->Section_, Send(Do(F_range, {FVal(5.)}), A.map_, {Fn(F_fn_1367, E3308)}), P->Section_, P->Section_, P->LevelTable_, E3308->V[0], E3308->V[1], P->TABLE_LEVELS_, Fn(F_fn_1370, E3308), P->Section_, P->Section_, P->Field_, P->ArtPick_, E3308->V[1], Fn(F_fn_1371, E3308), P->Field_, P->Field_, P->Text_, (T3 = (T2 = Get(E3308->V[1], A.desk_), IsNil(T2) ? FVal() : Get(T2, A.shelf_)), Truthy(T3) ? T3 : V(K[5])), Fn(F_fn_1372, E3308), P->Field_, P->Section_, P->UsesSect_, kind_, E3308->V[0]});
	}
	FVal t_ = Do(F_entryWhat, {E3308->V[4]});
	FVal f_ = (!IsNil(Get(E3308->V[4], A.chance_)) ? V(A.chance_) : V(A.weight_));
	E3308->V[7] = Fn(F_up_4, E3308);
	return Do(F_html, {Tpl(585), P->InspHead_, Do(F_html, {Tpl(586), P->RecArt_, Get(t_, A.k_), Get(t_, A.r_), FVal(26.)}), Get(t_, A.title_), (!IsNil(Get(E3308->V[4], A.chance_)) ? V(K[3626]) : V(K[3627])), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[3628])}, {A.act_, Fn(F_act_91, E3308)}})}), P->Section_, P->PlanEdit_, Get(E3308->V[4], A.reward_), Fn(F_fn_1375, E3308), P->Field_, P->Num_, Get(E3308->V[4], A.count_min_), FVal(1.), Fn(F_fn_1377, E3308), P->Num_, Get(E3308->V[4], A.count_max_), FVal(1.), Fn(F_fn_1379, E3308), P->Field_, ((Gt((T4 = Get(E3308->V[4], A.count_max_), IsNil(T4) ? FVal(1.) : T4), (T5 = Get(E3308->V[4], A.count_min_), IsNil(T5) ? FVal(1.) : T5))) ? Do(F_html, {Tpl(587), P->NumF_, E3308->V[0], (Add(p_, V(K[3632]))), FVal(1.), FVal(9.), FVal(1.)}) : FVal(false)), P->NumF_, E3308->V[0], (Add(p_, V(K[1652]))), FVal(0.), FVal(0.), P->Section_, P->Section_, FVal(IsNil(Get(E3308->V[4], A.quality_min_))), (IsNil(Get(E3308->V[4], A.quality_min_)) ? Do(F_html, {Tpl(588), Fn(F_fn_1381, E3308), Do(F_icon, {V(A.plus_), V(A.s_)})}) : Do(F_html, {Tpl(589), Send(Do(F_range, {FVal(5.)}), A.map_, {Fn(F_fn_1383, E3308)}), Fn(F_fn_1386, E3308), Do(F_icon, {V(A.x_), V(A.s_)})})), P->Section_, P->Section_, P->LevelTable_, E3308->V[0], E3308->V[4], Arr({Obj({{A.k_, f_}, {A.t_, Do(F_title, {f_})}, {A.scale_, FVal((Is(f_, A.chance_) ? 100. : 1.))}}), Obj({{A.k_, V(A.count_min_)}, {A.t_, V(A.Least_)}, {A.whole_, FVal(true)}}), Obj({{A.k_, V(A.count_max_)}, {A.t_, V(A.Most_)}, {A.whole_, FVal(true)}})}), Fn(F_fn_1388, E3308), P->Section_, (!IsNil(Get(E3308->V[4], A.chance_)) ? Do(F_html, {Tpl(591), P->Section_, P->NumF_, E3308->V[0], (Add(p_, V(K[3593]))), FVal(100.), FVal(0.), FVal(1.), FVal(0.005), FVal(0.), P->NumF_, E3308->V[0], (Add(p_, V(K[3594]))), FVal(1.), V(A.never_), P->NumF_, E3308->V[0], (Add(p_, V(K[3646]))), FVal(100.), FVal(0.), FVal(0.05), FVal(0.), Fn(F_fn_1389, E3308), Do(F_icon, {V(A.chart_), V(A.s_)}), P->Section_}) : FVal(false)), P->Section_, FVal((!Truthy(Get(E3308->V[4], A.most_times_)) && !Truthy(Get(E3308->V[4], A.only_when_)))), P->NumF_, E3308->V[0], (Add(p_, V(K[1654]))), FVal(1.), FVal(Endless), (T6 = Get(E3308->V[4], A.most_times_), Truthy(T6) ? Do(F_html, {Tpl(592), P->PickF_, E3308->V[0], (Add(p_, V(K[3648]))), Arr({Arr({V(A.player_), V(K[3649])}), Arr({V(A.world_), V(K[3650])})})}) : T6), P->CondEdit_, Get(E3308->V[4], A.only_when_), Obj({{A.w_, Get(P->S_, A.world_)}, {A.who_, Get(Get(P->S_, A.world_), A.who_)}}), Fn(F_fn_1390, E3308), P->Section_});
}

/* entryWhat, line 3320 */
FVal F_entryWhat(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7;
	const FVal& e_ = C[0];
	FVal a_ = (T2 = (T1 = Get(e_, A.reward_), IsNil(T1) ? FVal() : GetAt(T1, FVal(0.))), Truthy(T2) ? T2 : NewObj());
	FVal k_ = (Truthy(Get(a_, A.item_)) ? V(A.item_) : (Truthy(Get(a_, A.loot_)) ? V(A.loot_) : (Truthy(Get(a_, A.effect_)) ? V(A.effect_) : (Truthy(Get(a_, A.fact_)) ? V(A.fact_) : Null))));
	FVal id_ = (T5 = (T4 = (T3 = Get(a_, A.item_), Truthy(T3) ? T3 : Get(a_, A.loot_)), Truthy(T4) ? T4 : Get(a_, A.effect_)), Truthy(T5) ? T5 : Get(a_, A.fact_));
	return Obj({{A.k_, k_}, {A.id_, id_}, {A.r_, (Truthy(k_) ? Do(F_rec, {k_, id_}) : k_)}, {A.title_, (Truthy(k_) ? (T7 = (T6 = Do(F_rec, {k_, id_}), IsNil(T6) ? FVal() : Get(T6, A.title_)), Truthy(T7) ? T7 : id_) : Do(F_planText, {a_}))}});
}

/* line 3321 */
static FVal F_fn_1392(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Arr({Do(F_counterOf, {e_}), Obj({{A.misses_, Get(P0->V[0], A.misses_)}, {A.hits_, FVal(0.)}})});
}

/* lootCtx, line 3321 */
FVal F_lootCtx(const FCall& C)
{
	FEnvPtr E3178 = NewEnv(nullptr, 1);
	E3178->V[0] = C[0];
	const FVal& r_ = C[1];
	return Obj({{A.level_, Get(E3178->V[0], A.level_)}, {A.party_, Get(E3178->V[0], A.party_)}, {A.fortune_, Get(E3178->V[0], A.fortune_)}, {A.w_, Get(P->S_, A.world_)}, {A.who_, Get(Get(P->S_, A.world_), A.who_)}, {A.tally_, (Truthy(Get(E3178->V[0], A.misses_)) ? FromEntries(Send(Get(r_, A.entries_), A.map_, {Fn(F_fn_1392, E3178)})) : NewObj())}});
}

/* lootUi, line 3322 */
FVal F_lootUi(const FCall& C)
{
	const FVal& id_ = C[0];
	return Do(F_uiOf, {V(A.loot_), id_, Obj({{A.level_, FVal(0.)}, {A.party_, FVal(1.)}, {A.fortune_, FVal(0.)}, {A.misses_, FVal(0.)}, {A.seed_, FVal(42.)}, {A.pick_, Null}, {A.rolls_, FVal(0.)}})});
}

/* line 3324 */
static FVal F_fn_1393(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal(((Le(k_, P0->V[2])) && (Has(GetAt(Get(P0->V[0], A.by_level_), k_), P0->V[1]))));
}

/* line 3324 */
static FVal F_fn_1394(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(b_) - Num(a_)));
}

/* layerOf, line 3324 */
FVal F_layerOf(const FCall& C)
{
	FVal T1;
	FEnvPtr E3181 = NewEnv(nullptr, 3);
	E3181->V[0] = C[0];
	E3181->V[1] = C[1];
	E3181->V[2] = C[2];
	FVal ks_ = Send(Send(Send(Keys((T1 = Get(E3181->V[0], A.by_level_), Truthy(T1) ? T1 : NewObj())), A.map_, {W.Number_}), A.filter_, {Fn(F_fn_1393, E3181)}), A.sort_, {Fn(F_fn_1394, E3181)});
	return (Truthy(LenN(ks_)) ? GetAt(ks_, 0.) : Null);
}

/* dock, line 3397 */
static FVal F_dock_3(const FCall& C)
{
	return Arr({Arr({V(A.forecast_), V(A.Forecast_), V(A.chart_), P->ForecastTab_}), Arr({V(A.pity_), V(A.Misses_), V(A.wave_), P->PityTab_})});
}

/* reveal, line 3397 */
static FVal F_reveal_2(const FCall& C)
{
	FVal T1;
	const FVal& p_ = C[0];
	FVal m_ = Send(Rx(63), A.exec_, {Get(p_, A.path_)});
	FVal e_ = (Truthy(m_) ? (T1 = Do(F_rec, {V(A.loot_), Get(p_, A.id_)}), IsNil(T1) ? FVal() : GetAt(Get(T1, A.entries_), GetAt(m_, 1.))) : m_);
	if (Truthy(e_))
	{
		Do(F_setUi, {V(A.loot_), Get(p_, A.id_), Obj({{A.pick_, Get(e_, A.id_)}})});
	}
	return FVal();
}

void Hoist_Attributes2()
{
	P->Spread_ = Fn(F_Spread, nullptr);
	P->Explain_ = Fn(F_Explain, nullptr);
	P->SetStage_ = Fn(F_SetStage, nullptr);
	P->Closest_ = Fn(F_Closest, nullptr);
	P->OrderLab_ = Fn(F_OrderLab, nullptr);
	P->AttrStage_ = Fn(F_AttrStage, nullptr);
	P->AttrInspect_ = Fn(F_AttrInspect, nullptr);
	P->setLayered_ = Fn(F_setLayered, nullptr);
	P->Level_ = Fn(F_Level, nullptr);
	P->Spectrum_ = Fn(F_Spectrum, nullptr);
	P->EntryRow_ = Fn(F_EntryRow, nullptr);
	P->addEntry_ = Fn(F_addEntry, nullptr);
	P->LootStage_ = Fn(F_LootStage, nullptr);
	P->OpenIt_ = Fn(F_OpenIt, nullptr);
	P->ForecastTab_ = Fn(F_ForecastTab, nullptr);
	P->PityTab_ = Fn(F_PityTab, nullptr);
	P->LevelTable_ = Fn(F_LevelTable, nullptr);
	P->LootInspect_ = Fn(F_LootInspect, nullptr);
}

#pragma optimize("", off)
void Main_Attributes2()
{
	{
		P->ATTR_GROUPS_ = Arr({V(A.Vitals_), V(A.Body_), V(A.Mind_), V(A.Work_), V(A.Standing_)});
		P->AG_ = Obj({{A.Vitals_, V(K[1885])}, {A.Body_, V(K[1886])}, {A.Mind_, V(K[1667])}, {A.Work_, V(K[1778])}, {A.Standing_, V(K[389])}});
		P->attrsByGroup_ = Fn(F_attrsByGroup, nullptr);
		P->WRITER_ = Obj({{A.open_, Arr({V(K[3423]), V(A.unlock_), V(K[3424])})}, {A.resource_, Arr({V(K[3425]), V(A.heart_), V(K[3426])})}, {A.domain_owned_, Arr({V(K[3427]), V(A.lock_), V(K[3428])})}, {A.external_, Arr({V(K[3429]), V(A.open_), V(K[3430])})}});
		P->modifiersOf_ = Fn(F_modifiersOf, nullptr);
		Do(F_studio, {V(A.attributes_), Obj({{A.views_, Fn(F_views_4, nullptr)}, {A.Stage_, Fn(F_Stage_1, nullptr)}, {A.Inspect_, P->AttrInspect_}, {A.reveal_, Fn(F_reveal_1, nullptr)}})});
	}
	{
		P->QUALITY_ = Arr({Null, Arr({V(A.Common_), V(K[3652])}), Arr({V(A.Fine_), V(K[1837])}), Arr({V(A.Rare_), V(K[3653])}), Arr({V(A.Epic_), V(K[3654])}), Arr({V(A.Legendary_), V(K[3655])})});
		P->entryWhat_ = Fn(F_entryWhat, nullptr);
		P->lootCtx_ = Fn(F_lootCtx, nullptr);
		P->lootUi_ = Fn(F_lootUi, nullptr);
		P->layerOf_ = Fn(F_layerOf, nullptr);
		P->TABLE_LEVELS_ = Arr({Obj({{A.k_, V(A.chance_)}, {A.t_, V(A.Opens_)}, {A.scale_, FVal(100.)}, {A.max_, FVal(1.)}}), Obj({{A.k_, V(A.times_)}, {A.t_, V(K[3656])}, {A.rate_, FVal(true)}, {A.tip_, V(K[3657])}}), Obj({{A.k_, V(A.quality_bias_)}, {A.t_, V(K[3658])}, {A.rate_, FVal(true)}, {A.tip_, V(K[3659])}})});
		Do(F_studio, {V(A.loot_), Obj({{A.Stage_, P->LootStage_}, {A.Inspect_, P->LootInspect_}, {A.dockUp_, FVal(true)}, {A.dock_, Fn(F_dock_3, nullptr)}, {A.reveal_, Fn(F_reveal_2, nullptr)}})});
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
