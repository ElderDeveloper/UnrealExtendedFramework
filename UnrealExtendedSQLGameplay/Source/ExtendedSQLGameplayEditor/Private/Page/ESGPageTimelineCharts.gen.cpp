// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 777 */
static FVal F_fn_122(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_fmt, {v_});
}

/* at, line 778 */
static FVal F_at_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Cat({V(K[392]), Do(F_tidy, {FVal(((Num(v_) - Num(P0->V[0])) / Num(P0->V[6])))}), V(K[192])});
}

/* wide, line 778 */
static FVal F_wide_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return Cat({V(K[393]), Do(F_tidy, {FVal((JsMax({0., (Num(b_) - Num(a_))}) / Num(P0->V[6])))}), V(K[192])});
}

/* un, line 778 */
static FVal F_un_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	const FVal& r_ = C[1];
	return Do(F_clamp, {(Add(P0->V[0], FVal(((((Num(x_) - Num(Get(r_, A.left_))) - 9.) / (Num(Get(r_, A.width_)) - 18.)) * Num(P0->V[6]))))), P0->V[0], P0->V[1]});
}

/* move, line 780 */
static FVal F_move_9(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& m_ = C[0];
	return Call(P1->V[3], {Call(P1->V[10], {Get(m_, A.x_), P0->V[0]})});
}

/* seek, line 780 */
static FVal F_seek_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E417 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	E417->V[0] = Send(Get(e_, A.currentTarget_), A.getBoundingClientRect_, {});
	Call(P0->V[3], {Call(P0->V[10], {Get(e_, A.clientX_), E417->V[0]})});
	Do(F_drag, {e_, Obj({{A.move_, Fn(F_move_9, E417)}})});
	return FVal();
}

/* line 783 */
static FVal F_fn_123(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_html, {Tpl(53), v_, ((Same(v_, P0->V[0])) ? V(A.a_) : ((Ge(v_, (Num(P0->V[1]) - (Num(P0->V[7]) * 0.3)))) ? V(A.z_) : V(K[5]))), Obj({{A.left_, Call(P0->V[8], {v_})}}), Call(P0->V[4], {v_})});
}

/* line 783 */
static FVal F_fn_124(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_html, {Tpl(54), (Add(V(A.i_), v_)), Obj({{A.left_, Call(P0->V[8], {v_})}})});
}

/* line 784 */
static FVal F_fn_126(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Call(P1->V[5], {Get(P0->V[0], A.id_), Call(P1->V[10], {Get(e_, A.clientX_), Send(Get(e_, A.currentTarget_), A.getBoundingClientRect_, {})}), e_});
}

/* line 784 */
static FVal F_fn_127(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return Do(F_html, {Tpl(57), (Add(V(A.g_), v_)), Obj({{A.left_, Call(P1->V[8], {v_})}})});
}

/* line 784 */
static FVal F_fn_125(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E421 = NewEnv(P0, 1);
	E421->V[0] = C[0];
	return Do(F_html, {Tpl(56), Get(E421->V[0], A.id_), Do(F_cx, {V(A.tllab_), Get(E421->V[0], A.labCls_)}), Obj({{A.height_, (Add((T1 = Get(E421->V[0], A.h_), Truthy(T1) ? T1 : FVal(28.)), V(A.px_)))}}), Get(E421->V[0], A.label_), Do(F_cx, {V(A.tllane_), Get(E421->V[0], A.cls_)}), Get(E421->V[0], A.id_), Obj({{A.height_, (Add((T2 = Get(E421->V[0], A.h_), Truthy(T2) ? T2 : FVal(28.)), V(A.px_)))}}), (Truthy(P0->V[5]) ? Fn(F_fn_126, E421) : P0->V[5]), Send(P0->V[11], A.map_, {Fn(F_fn_127, E421)}), (IsType(Get(E421->V[0], A.items_), A.function_) ? Send(E421->V[0], A.items_, {P0->V[8], P0->V[9]}) : Get(E421->V[0], A.items_)), (!IsNil(P0->V[2]) ? Do(F_html, {Tpl(58), Obj({{A.left_, Call(P0->V[8], {P0->V[2]})}})}) : FVal(false))});
}

/* Timeline, line 777 */
FVal F_Timeline(const FCall& C)
{
	FEnvPtr E411 = NewEnv(nullptr, 12);
	const FVal Q1 = C[0];
	E411->V[0] = Get(Q1, A.from_);
	if (IsUndef(E411->V[0])) E411->V[0] = FVal(0.);
	E411->V[1] = Get(Q1, A.to_);
	FVal lanes_ = Get(Q1, A.lanes_);
	E411->V[2] = Get(Q1, A.head_);
	E411->V[3] = Get(Q1, A.onSeek_);
	E411->V[4] = Get(Q1, A.label_);
	if (IsUndef(E411->V[4])) E411->V[4] = Fn(F_fn_122, E411);
	FVal step_ = Get(Q1, A.step_);
	FVal corner_ = Get(Q1, A.corner_);
	FVal labelW_ = Get(Q1, A.labelW_);
	E411->V[5] = Get(Q1, A.onLane_);
	FVal cls_ = Get(Q1, A.cls_);
	E411->V[6] = FVal((Num(E411->V[1]) - Num(E411->V[0])));
	E411->V[7] = (Truthy(step_) ? step_ : Do(F_niceStep, {E411->V[6]}));
	E411->V[8] = Fn(F_at_1, E411);
	E411->V[9] = Fn(F_wide_1, E411);
	E411->V[10] = Fn(F_un_1, E411);
	E411->V[11] = NewArr();
	{
		FVal v_ = FVal((FMath::CeilToDouble(((Num(E411->V[0]) / Num(E411->V[7])) - 1e-09)) * Num(E411->V[7])));
		for (; (Le(v_, (Add(E411->V[1], FVal(1e-09))))); void((v_ = (Add(v_, E411->V[7])))))
		{
			Send(E411->V[11], A.push_, {Do(F_tidy, {v_})});
		}
	}
	FVal seek_ = Fn(F_seek_1, E411);
	return Do(F_html, {Tpl(52), Do(F_cx, {V(A.tl_), cls_}), (Truthy(labelW_) ? Obj({{K[398], (Add(labelW_, V(A.px_)))}}) : NewObj()), corner_, (Truthy(E411->V[3]) ? seek_ : E411->V[3]), Send(E411->V[11], A.map_, {Fn(F_fn_123, E411)}), Send(E411->V[11], A.map_, {Fn(F_fn_124, E411)}), (!IsNil(E411->V[2]) ? Do(F_html, {Tpl(55), Obj({{A.left_, Call(E411->V[8], {E411->V[2]})}})}) : FVal(false)), Send(lanes_, A.map_, {Fn(F_fn_125, E411)})});
}

/* line 790 */
static FVal F_fn_130(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return (((Truthy(s_) && (Same(GetAt(s_, 0.), P0->V[0]))) && (Same(GetAt(s_, 1.), P0->V[1]))) ? s_ : Arr({P0->V[0], P0->V[1]}));
}

/* line 790 */
static FVal F_fn_129(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E426 = NewEnv(P0, 2);
	E426->V[0] = FVal(JsRound(Num(Get(P0->V[0], A.clientWidth_))));
	E426->V[1] = FVal(JsRound(Num(Get(P0->V[0], A.clientHeight_))));
	Call(P1->V[1], {Fn(F_fn_130, E426)});
	return FVal();
}

/* line 790 */
static FVal F_fn_131(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(P0->V[1], A.disconnect_, {});
}

/* line 790 */
static FVal F_fn_128(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E425 = NewEnv(P0, 2);
	E425->V[0] = Get(P0->V[0], A.current_);
	E425->V[1] = New(A.ResizeObserver_, {Fn(F_fn_129, E425)});
	Send(E425->V[1], A.observe_, {E425->V[0]});
	return Fn(F_fn_131, E425);
}

/* line 791 */
static FVal F_fn_132(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[0], A.current_, el_);
}

/* Sized, line 788 */
FVal F_Sized(const FCall& C)
{
	FVal T1;
	FEnvPtr E424 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	FVal h_ = Get(Q1, A.h_);
	FVal draw_ = Get(Q1, A.draw_);
	FVal cls_ = Get(Q1, A.cls_);
	FVal style_ = Get(Q1, A.style_);
	E424->V[0] = Do(F_useRef, {Null});
	const FVal Q2 = Do(F_useState, {Null});
	const FVal Q3 = AsList(Q2);
	FVal size_ = ItemAt(Q3, 0);
	E424->V[1] = ItemAt(Q3, 1);
	Do(F_useEffect, {Fn(F_fn_128, E424), NewArr()});
	return Do(F_html, {Tpl(59), cls_, FObjB().Set(A.position_, V(A.relative_)).Set(A.minWidth_, FVal(0.)).Set(A.height_, (Truthy(h_) ? (Add(h_, V(A.px_))) : V(K[407]))).Spread(style_).End(), Fn(F_fn_132, E424), (T1 = (Truthy(size_) ? FVal((Gt(GetAt(size_, 0.), 4.))) : size_), Truthy(T1) ? Call(draw_, {GetAt(size_, 0.), GetAt(size_, 1.)}) : T1)});
}

/* line 794 */
static FVal F_fn_133(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_fmt, {v_});
}

/* line 794 */
static FVal F_fn_134(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_fmt, {v_});
}

/* line 796 */
static FVal F_fn_135(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.pts_);
}

/* line 797 */
static FVal F_fn_136(const FCall& C)
{
	const FVal& p_ = C[0];
	return GetAt(p_, 0.);
}

/* line 797 */
static FVal F_fn_137(const FCall& C)
{
	const FVal& p_ = C[0];
	return GetAt(p_, 0.);
}

/* line 797 */
static FVal F_fn_138(const FCall& C)
{
	const FVal& p_ = C[0];
	return GetAt(p_, 1.);
}

/* line 797 */
static FVal F_fn_139(const FCall& C)
{
	const FVal& p_ = C[0];
	return GetAt(p_, 1.);
}

/* sx, line 799 */
static FVal F_sx_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& v_ = C[0];
	return (Add(P0->V[5], FVal((((Num(v_) - Num(GetAt(P1->V[14], 0.))) / Num((T1 = FVal((Num(GetAt(P1->V[14], 1.)) - Num(GetAt(P1->V[14], 0.)))), Truthy(T1) ? T1 : FVal(1.)))) * ((Num(P0->V[0]) - Num(P0->V[5])) - Num(P0->V[3]))))));
}

/* sy, line 799 */
static FVal F_sy_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return (Add(P0->V[2], FVal(((1. - ((Num(v_) - Num(GetAt(P1->V[15], 0.))) / (Num(GetAt(P1->V[15], 1.)) - Num(GetAt(P1->V[15], 0.))))) * ((Num(P0->V[1]) - Num(P0->V[2])) - Num(P0->V[4]))))));
}

/* line 800 */
static FVal F_fn_141(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal s_ = Do(F_niceStep, {FVal((Num(GetAt(P1->V[14], 1.)) - Num(GetAt(P1->V[14], 0.)))), FVal(JsMax({2., (Num(P0->V[0]) / 80.)}))});
	FVal o_ = NewArr();
	{
		FVal v_ = FVal((FMath::CeilToDouble(((Num(GetAt(P1->V[14], 0.)) / Num(s_)) - 1e-09)) * Num(s_)));
		for (; (Le(v_, (Add(GetAt(P1->V[14], 1.), FVal(1e-09))))); void((v_ = (Add(v_, s_)))))
		{
			Send(o_, A.push_, {Do(F_tidy, {v_})});
		}
	}
	return o_;
}

/* line 800 */
static FVal F_fn_142(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal s_ = Do(F_niceStep, {FVal((Num(GetAt(P1->V[15], 1.)) - Num(GetAt(P1->V[15], 0.)))), FVal(JsMax({2., (Num(P0->V[1]) / 42.)}))});
	FVal o_ = NewArr();
	{
		FVal v_ = FVal((FMath::CeilToDouble(((Num(GetAt(P1->V[15], 0.)) / Num(s_)) - 1e-09)) * Num(s_)));
		for (; (Le(v_, (Add(GetAt(P1->V[15], 1.), FVal(1e-09))))); void((v_ = (Add(v_, s_)))))
		{
			Send(o_, A.push_, {Do(F_tidy, {v_})});
		}
	}
	return o_;
}

/* line 801 */
static FVal F_fn_143(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return (Truthy(i_) ? (Truthy(Get(P0->V[0], A.step_)) ? Cat({V(A.H_), Call(P1->V[6], {GetAt(p_, 0.)}), V(A.V_), Call(P1->V[7], {GetAt(p_, 1.)})}) : Cat({V(A.L_), Call(P1->V[6], {GetAt(p_, 0.)}), V(K[6]), Call(P1->V[7], {GetAt(p_, 1.)})})) : Cat({V(A.M_), Call(P1->V[6], {GetAt(p_, 0.)}), V(K[6]), Call(P1->V[7], {GetAt(p_, 1.)})}));
}

/* path, line 801 */
static FVal F_path_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E445 = NewEnv(P0, 1);
	E445->V[0] = C[0];
	return Send(Send(Get(E445->V[0], A.pts_), A.map_, {Fn(F_fn_143, E445)}), A.join_, {V(K[5])});
}

/* locate, line 802 */
static FVal F_locate_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	FVal q_ = Send(Get(e_, A.currentTarget_), A.getBoundingClientRect_, {});
	return Do(F_clamp, {(Add(GetAt(P1->V[14], 0.), FVal(((((Num(Get(e_, A.clientX_)) - Num(Get(q_, A.left_))) - Num(P0->V[5])) / ((Num(P0->V[0]) - Num(P0->V[5])) - Num(P0->V[3]))) * (Num(GetAt(P1->V[14], 1.)) - Num(GetAt(P1->V[14], 0.))))))), GetAt(P1->V[14], 0.), GetAt(P1->V[14], 1.)});
}

/* val, line 803 */
static FVal F_val_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& s_ = C[0];
	const FVal& x_ = C[1];
	FVal last_ = Null;
	{
		double i_ = 0.;
		for (; (i_ < LenN(Get(s_, A.pts_))); void((i_++)))
		{
			FVal p_ = GetAt(Get(s_, A.pts_), i_);
			if ((Gt(GetAt(p_, 0.), x_)))
			{
				if ((Truthy(Get(s_, A.step_)) || !Truthy(last_)))
				{
					return (T2 = (T1 = last_, IsNil(T1) ? FVal() : GetAt(T1, FVal(1.))), IsNil(T2) ? GetAt(p_, 1.) : T2);
				}
				double k_ = ((Num(x_) - Num(GetAt(last_, 0.))) / Num((T3 = FVal((Num(GetAt(p_, 0.)) - Num(GetAt(last_, 0.)))), Truthy(T3) ? T3 : FVal(1.))));
				return Do(F_lerp, {GetAt(last_, 1.), GetAt(p_, 1.), FVal(k_)});
			}
			(last_ = p_);
		}
	}
	return (T4 = last_, IsNil(T4) ? FVal() : GetAt(T4, FVal(1.)));
}

/* line 804 */
static FVal F_fn_144(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Call(P1->V[13], {Call(P0->V[9], {e_})});
}

/* line 804 */
static FVal F_fn_145(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[13], {Null});
}

/* move, line 804 */
static FVal F_move_10(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& m_ = C[0];
	return Call(P2->V[5], {Call(P1->V[9], {Obj({{A.currentTarget_, P0->V[0]}, {A.clientX_, Get(m_, A.x_)}})})});
}

/* line 804 */
static FVal F_fn_146(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E454 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	Call(P1->V[5], {Call(P0->V[9], {e_})});
	E454->V[0] = Get(e_, A.currentTarget_);
	Do(F_drag, {e_, Obj({{A.move_, Fn(F_move_10, E454)}})});
	return FVal();
}

/* line 805 */
static FVal F_fn_147(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	double D1 = 0;
	const FVal& d_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(62), (Add(V(A.b_), i_)), Call(P0->V[6], {Get(d_, A.a_)}), FVal(JsMax({0., (D1 = Num(Call(P0->V[6], {Get(d_, A.b_)})), D1 - Num(Call(P0->V[6], {Get(d_, A.a_)})))})), P0->V[2], FVal(((Num(P0->V[1]) - Num(P0->V[2])) - Num(P0->V[4]))), Get(d_, A.tone_), (T1 = Get(d_, A.o_), IsNil(T1) ? FVal(0.12) : T1)});
}

/* line 806 */
static FVal F_fn_148(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return Do(F_html, {Tpl(63), (Add(V(A.y_), v_)), P0->V[5], FVal((Num(P0->V[0]) - Num(P0->V[3]))), Call(P0->V[7], {v_}), Call(P0->V[7], {v_}), FVal((Num(P0->V[5]) - 6.)), (Add(Call(P0->V[7], {v_}), FVal(3.5))), Call(P1->V[2], {v_})});
}

/* line 807 */
static FVal F_fn_149(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return Do(F_html, {Tpl(64), (Add(V(A.x_), v_)), Call(P0->V[6], {v_}), FVal((Num(P0->V[1]) - 6.)), Call(P1->V[1], {v_})});
}

/* line 808 */
static FVal F_fn_150(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& d_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(65), (Add(V(A.h_), i_)), P0->V[5], FVal((Num(P0->V[0]) - Num(P0->V[3]))), Call(P0->V[7], {Get(d_, A.y_)}), Call(P0->V[7], {Get(d_, A.y_)}), (T1 = Get(d_, A.tone_), Truthy(T1) ? T1 : V(K[369])), (T2 = Get(d_, A.label_), Truthy(T2) ? Do(F_html, {Tpl(66), FVal(((Num(P0->V[0]) - Num(P0->V[3])) - 4.)), FVal((Num(Call(P0->V[7], {Get(d_, A.y_)})) - 4.)), (T3 = Get(d_, A.tone_), Truthy(T3) ? T3 : V(K[369])), Get(d_, A.label_)}) : T2)});
}

/* line 809 */
static FVal F_fn_151(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3, T4, T5;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(67), (Add(V(A.s_), i_)), (T1 = Get(s_, A.area_), Truthy(T1) ? Do(F_html, {Tpl(68), (T2 = Call(P0->V[8], {s_}), Add(T2, Cat({V(A.L_), Call(P0->V[6], {GetAt(GetAt(Get(s_, A.pts_), (LenN(Get(s_, A.pts_)) - 1.)), 0.)}), V(K[6]), Call(P0->V[7], {FVal(JsMax({Num(GetAt(P1->V[15], 0.)), 0.}))}), V(A.L_), Call(P0->V[6], {GetAt(GetAt(Get(s_, A.pts_), 0.), 0.)}), V(K[6]), Call(P0->V[7], {FVal(JsMax({Num(GetAt(P1->V[15], 0.)), 0.}))}), V(A.Z_)}))), (T3 = Get(s_, A.tone_), Truthy(T3) ? T3 : V(K[437]))}) : T1), Call(P0->V[8], {s_}), (T4 = Get(s_, A.tone_), Truthy(T4) ? T4 : V(K[437])), (T5 = Get(s_, A.width_), Truthy(T5) ? T5 : FVal(2.)), Get(s_, A.dash_)});
}

/* line 811 */
static FVal F_fn_152(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& m_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(70), (Add(V(A.m_), i_)), Call(P0->V[6], {Get(m_, A.x_)}), Call(P0->V[7], {Get(m_, A.y_)}), (T1 = Get(m_, A.r_), Truthy(T1) ? T1 : FVal(4.)), (T2 = Get(m_, A.tone_), Truthy(T2) ? T2 : V(K[369])), (T3 = Get(m_, A.label_), Truthy(T3) ? Do(F_html, {Tpl(71), Call(P0->V[6], {Get(m_, A.x_)}), FVal((Num(Call(P0->V[7], {Get(m_, A.y_)})) - 8.)), ((Gt(Call(P0->V[6], {Get(m_, A.x_)}), (Num(P0->V[0]) - 60.))) ? V(A.end_) : V(A.middle_)), Get(m_, A.label_)}) : T3)});
}

/* line 812 */
static FVal F_fn_153(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	FVal v_ = Call(P0->V[10], {s_, P1->V[12]});
	return (IsNil(v_) ? Null : Do(F_html, {Tpl(73), i_, Call(P0->V[6], {P1->V[12]}), Call(P0->V[7], {v_}), (T1 = Get(s_, A.tone_), Truthy(T1) ? T1 : V(K[437]))}));
}

/* line 813 */
static FVal F_fn_154(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return Call(P0->V[10], {GetAt(P1->V[0], s_), P1->V[12]});
}

/* line 813 */
static FVal F_fn_155(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(76), i_, Obj({{A.background_, (T1 = Get(s_, A.tone_), Truthy(T1) ? T1 : V(K[437]))}}), (T2 = Get(s_, A.name_), Truthy(T2) ? T2 : V(K[5])), Call(P1->V[2], {Do(F_tidy, {(T3 = Call(P0->V[10], {s_, P1->V[12]}), IsNil(T3) ? FVal(0.) : T3)})})});
}

/* line 798 */
static FVal F_fn_140(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E438 = NewEnv(P0, 11);
	E438->V[0] = C[0];
	E438->V[1] = C[1];
	const FVal Q1 = P0->V[6];
	const FVal Q2 = AsList(Q1);
	E438->V[2] = ItemAt(Q2, 0);
	E438->V[3] = ItemAt(Q2, 1);
	E438->V[4] = ItemAt(Q2, 2);
	E438->V[5] = ItemAt(Q2, 3);
	E438->V[6] = Fn(F_sx_1, E438);
	E438->V[7] = Fn(F_sy_1, E438);
	FVal xs_ = (Truthy(P0->V[7]) ? P0->V[7] : Call(Fn(F_fn_141, E438), {}));
	FVal ys_ = (Truthy(P0->V[8]) ? P0->V[8] : Call(Fn(F_fn_142, E438), {}));
	E438->V[8] = Fn(F_path_1, E438);
	E438->V[9] = Fn(F_locate_1, E438);
	E438->V[10] = Fn(F_val_1, E438);
	return Do(F_html, {Tpl(61), E438->V[0], E438->V[1], Fn(F_fn_144, E438), Fn(F_fn_145, E438), (Truthy(P0->V[5]) ? Fn(F_fn_146, E438) : P0->V[5]), Send(P0->V[10], A.map_, {Fn(F_fn_147, E438)}), Send(ys_, A.map_, {Fn(F_fn_148, E438)}), Send(xs_, A.map_, {Fn(F_fn_149, E438)}), Send(P0->V[11], A.map_, {Fn(F_fn_150, E438)}), Send(P0->V[0], A.map_, {Fn(F_fn_151, E438)}), (!IsNil(P0->V[4]) ? Do(F_html, {Tpl(69), Call(E438->V[6], {P0->V[4]}), Call(E438->V[6], {P0->V[4]}), FVal((Num(E438->V[2]) - 4.)), FVal((Num(E438->V[1]) - Num(E438->V[4])))}) : FVal(false)), Send(P0->V[3], A.map_, {Fn(F_fn_152, E438)}), (!IsNil(P0->V[12]) ? Do(F_html, {Tpl(72), Call(E438->V[6], {P0->V[12]}), Call(E438->V[6], {P0->V[12]}), E438->V[2], FVal((Num(E438->V[1]) - Num(E438->V[4]))), Send(P0->V[0], A.map_, {Fn(F_fn_153, E438)})}) : FVal(false)), (!IsNil(P0->V[12]) ? Do(F_html, {Tpl(74), Obj({{A.left_, (Add(Do(F_clamp, {(Add(Call(E438->V[6], {P0->V[12]}), FVal(10.))), FVal(0.), FVal((Num(E438->V[0]) - 150.))}), V(A.px_)))}, {A.top_, (Add(E438->V[2], V(A.px_)))}}), (Truthy(P0->V[9]) ? Call(P0->V[9], {P0->V[12], Fn(F_fn_154, E438)}) : Do(F_html, {Tpl(75), Call(P0->V[1], {Do(F_tidy, {P0->V[12]})}), Send(P0->V[0], A.map_, {Fn(F_fn_155, E438)})}))}) : FVal(false))});
}

/* Plot, line 794 */
FVal F_Plot(const FCall& C)
{
	FEnvPtr E430 = NewEnv(nullptr, 16);
	const FVal Q1 = C[0];
	FVal h_ = Get(Q1, A.h_);
	if (IsUndef(h_)) h_ = FVal(160.);
	E430->V[0] = Get(Q1, A.series_);
	FVal xr_ = Get(Q1, A.x_);
	FVal yr_ = Get(Q1, A.y_);
	E430->V[1] = Get(Q1, A.xl_);
	if (IsUndef(E430->V[1])) E430->V[1] = Fn(F_fn_133, E430);
	E430->V[2] = Get(Q1, A.yl_);
	if (IsUndef(E430->V[2])) E430->V[2] = Fn(F_fn_134, E430);
	E430->V[3] = Get(Q1, A.marks_);
	if (IsUndef(E430->V[3])) E430->V[3] = NewArr();
	E430->V[4] = Get(Q1, A.head_);
	E430->V[5] = Get(Q1, A.onPick_);
	E430->V[6] = Get(Q1, A.pad_);
	if (IsUndef(E430->V[6])) E430->V[6] = Arr({FVal(10.), FVal(12.), FVal(22.), FVal(38.)});
	E430->V[7] = Get(Q1, A.xt_);
	E430->V[8] = Get(Q1, A.yt_);
	E430->V[9] = Get(Q1, A.read_);
	E430->V[10] = Get(Q1, A.bands_);
	if (IsUndef(E430->V[10])) E430->V[10] = NewArr();
	E430->V[11] = Get(Q1, A.lines_);
	if (IsUndef(E430->V[11])) E430->V[11] = NewArr();
	const FVal Q2 = Do(F_useState, {Null});
	const FVal Q3 = AsList(Q2);
	E430->V[12] = ItemAt(Q3, 0);
	E430->V[13] = ItemAt(Q3, 1);
	FVal pts_ = Send(E430->V[0], A.flatMap_, {Fn(F_fn_135, E430)});
	E430->V[14] = (Truthy(xr_) ? xr_ : Arr({FVal(JsMinOf(FArrB().Spread(Send(pts_, A.map_, {Fn(F_fn_136, E430)})).List())), FVal(JsMaxOf(FArrB().Spread(Send(pts_, A.map_, {Fn(F_fn_137, E430)})).List()))}));
	FVal y0_ = (Truthy(yr_) ? yr_ : Arr({FVal(JsMinOf(FArrB().Add(FVal(0.)).Spread(Send(pts_, A.map_, {Fn(F_fn_138, E430)})).List())), FVal(JsMaxOf(FArrB().Spread(Send(pts_, A.map_, {Fn(F_fn_139, E430)})).Add(FVal(1e-09)).List()))}));
	E430->V[15] = ((Same(GetAt(y0_, 0.), GetAt(y0_, 1.))) ? Arr({GetAt(y0_, 0.), (Add(GetAt(y0_, 0.), FVal(1.)))}) : y0_);
	return Do(F_html, {Tpl(60), P->Sized_, h_, Fn(F_fn_140, E430)});
}

/* line 816 */
static FVal F_fn_156(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_fmt, {v_});
}

/* line 817 */
static FVal F_fn_157(const FCall& C)
{
	const FVal& d_ = C[0];
	return Get(d_, A.v_);
}

/* line 818 */
static FVal F_fn_159(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	return (T1 = P1->V[3], IsNil(T1) ? FVal() : Call(T1, {P0->V[0]}));
}

/* line 818 */
static FVal F_fn_158(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	FEnvPtr E468 = NewEnv(P0, 1);
	const FVal& d_ = C[0];
	E468->V[0] = C[1];
	return Do(F_html, {Tpl(78), E468->V[0], Do(F_cx, {V(A.barcol_), ((Same(P0->V[2], E468->V[0])) ? V(A.on_) : FVal(false))}), (T1 = Get(d_, A.tip_), Truthy(T1) ? T1 : Cat({Get(d_, A.k_), V(K[456]), Call(P0->V[1], {Get(d_, A.v_)})})), FVal(!Truthy(P0->V[3])), Fn(F_fn_159, E468), Obj({{A.height_, (Add(FVal(JsMax({((Gt(Get(d_, A.v_), 0.)) ? 2. : 0.), ((Num(Get(d_, A.v_)) / Num(P0->V[4])) * 100.)})), V(K[29])))}, {A.background_, (T3 = (T2 = Get(d_, A.tone_), Truthy(T2) ? T2 : P0->V[0]), Truthy(T3) ? T3 : V(K[437]))}}), Get(d_, A.k_)});
}

/* Bars, line 816 */
FVal F_Bars(const FCall& C)
{
	FEnvPtr E465 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	FVal h_ = Get(Q1, A.h_);
	if (IsUndef(h_)) h_ = FVal(120.);
	FVal data_ = Get(Q1, A.data_);
	E465->V[0] = Get(Q1, A.tone_);
	E465->V[1] = Get(Q1, A.yl_);
	if (IsUndef(E465->V[1])) E465->V[1] = Fn(F_fn_156, E465);
	E465->V[2] = Get(Q1, A.sel_);
	E465->V[3] = Get(Q1, A.onPick_);
	FVal max_ = Get(Q1, A.max_);
	E465->V[4] = (Truthy(max_) ? max_ : FVal(JsMaxOf(FArrB().Spread(Send(data_, A.map_, {Fn(F_fn_157, E465)})).Add(FVal(1e-09)).List())));
	return Do(F_html, {Tpl(77), Obj({{A.height_, (Add(h_, V(A.px_)))}}), Send(data_, A.map_, {Fn(F_fn_158, E465)})});
}

/* step, line 825 */
static FVal F_step_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& now_ = C[0];
	double dt_ = JsMin({0.1, ((Num(now_) - Num(P0->V[0])) / 1000.)});
	(P0->V[0] = now_);
	Send(P1->V[1], A.current_, {FVal(dt_)});
	(P0->V[1] = Call(W.requestAnimationFrame_, {FVal(C.Self)}));
	return FVal();
}

/* line 825 */
static FVal F_fn_161(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(W.cancelAnimationFrame_, {P0->V[1]});
}

/* line 825 */
static FVal F_fn_160(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E472 = NewEnv(P0, 2);
	if (!Truthy(P0->V[0]))
	{
		return FVal();
	}
	E472->V[0] = FVal(PerformanceNow());
	E472->V[1] = Call(W.requestAnimationFrame_, {Fn(F_step_1, E472)});
	return Fn(F_fn_161, E472);
}

/* useTicker, line 823 */
FVal F_useTicker(const FCall& C)
{
	FEnvPtr E471 = NewEnv(nullptr, 2);
	E471->V[0] = C[0];
	const FVal& fn_ = C[1];
	E471->V[1] = Do(F_useRef, {fn_});
	Put(E471->V[1], A.current_, fn_);
	Do(F_useEffect, {Fn(F_fn_160, E471), Arr({E471->V[0]})});
	return FVal();
}

/* niceStep, line 775 */
FVal F_niceStep(const FCall& C)
{
	const FVal& span_ = C[0];
	FVal target_ = C[1];
	if (IsUndef(target_)) target_ = FVal(10.);
	double raw_ = (Num(span_) / Num(target_));
	double m_ = (FMath::Pow(10., FMath::FloorToDouble(FMath::LogX(10., raw_))));
	double r_ = (raw_ / m_);
	return FVal((((r_ < 1.5) ? 1. : ((r_ < 3.5) ? 2. : ((r_ < 7.5) ? 5. : 10.))) * m_));
}

/* Meter, line 821 */
FVal F_Meter(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal v_ = Get(Q1, A.v_);
	FVal max_ = Get(Q1, A.max_);
	if (IsUndef(max_)) max_ = FVal(1.);
	FVal tone_ = Get(Q1, A.tone_);
	FVal h_ = Get(Q1, A.h_);
	return Do(F_html, {Tpl(79), FObjB().Set(K[235], tone_).Spread((Truthy(h_) ? Obj({{A.height_, (Add(h_, V(A.px_)))}}) : NewObj())).End(), Obj({{A.width_, (Add(FVal((Num(Do(F_clamp, {FVal((Num(v_) / Num(max_))), FVal(0.), FVal(1.)})) * 100.)), V(K[29])))}})});
}

/* Art, line 901 */
FVal F_Art(const FCall& C)
{
	FVal T1;
	const FVal Q1 = C[0];
	FVal id_ = Get(Q1, A.id_);
	FVal size_ = Get(Q1, A.size_);
	if (IsUndef(size_)) size_ = FVal(24.);
	FVal f_ = (T1 = GetAt(P->ART_, id_), Truthy(T1) ? T1 : Get(P->ART_, A.box_));
	return Do(F_html, {Tpl(80), size_, size_, Call(f_, {})});
}

/* Tile, line 903 */
FVal F_Tile(const FCall& C)
{
	FVal T1, T2;
	const FVal Q1 = C[0];
	FVal glyph_ = Get(Q1, A.glyph_);
	if (IsUndef(glyph_)) glyph_ = V(A.star_);
	FVal tone_ = Get(Q1, A.tone_);
	if (IsUndef(tone_)) tone_ = V(A.violet_);
	FVal size_ = Get(Q1, A.size_);
	if (IsUndef(size_)) size_ = FVal(24.);
	FVal round_ = Get(Q1, A.round_);
	FVal dead_ = Get(Q1, A.dead_);
	const FVal Q2 = (T1 = GetAt(P->TILE_, tone_), Truthy(T1) ? T1 : Get(P->TILE_, A.violet_));
	const FVal Q3 = AsList(Q2);
	FVal a_ = ItemAt(Q3, 0);
	FVal b_ = ItemAt(Q3, 1);
	FVal d_ = (T2 = GetAt(P->GLYPH_, glyph_), Truthy(T2) ? T2 : Get(P->GLYPH_, A.star_));
	FVal line_ = FVal(Is(glyph_, A.boon_));
	return Do(F_html, {Tpl(81), size_, size_, (Truthy(dead_) ? V(K[464]) : FVal()), Cat({V(K[465]), tone_, V(K[466]), a_, V(K[467]), b_, V(K[468]), FVal((Truthy(round_) ? 15.5 : 7.)), V(K[469]), tone_, V(K[470]), d_, V(K[471]), (Truthy(line_) ? V(A.none_) : V(K[472])), V(K[473]), (Truthy(line_) ? V(K[474]) : V(K[5])), V(K[475])})});
}

/* Face, line 923 */
FVal F_Face(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	double D1 = 0;
	const FVal Q1 = C[0];
	FVal id_ = Get(Q1, A.id_);
	FVal size_ = Get(Q1, A.size_);
	if (IsUndef(size_)) size_ = FVal(32.);
	FVal round_ = Get(Q1, A.round_);
	if (IsUndef(round_)) round_ = FVal(true);
	FVal cls_ = Get(Q1, A.cls_);
	if (Is(id_, A.wolf_))
	{
		return Do(F_html, {Tpl(82), Do(F_cx, {V(K[478]), cls_}), size_, size_, Obj({{A.borderRadius_, (Truthy(round_) ? V(K[479]) : V(K[480]))}}), P->WOLF_});
	}
	FVal f_ = (T1 = GetAt(P->FACES_, id_), Truthy(T1) ? T1 : (T2 = (Truthy(id_) ? FVal(!Is(id_, A.narrator_)) : id_), Truthy(T2) ? GetAt(P->FACES_, (T3 = Send(Keys(P->FACES_), A.sort_, {}), GetAt(T3, (D1 = Num(Do(F_hash32, {ToText(id_)})), Mod(D1, LenN(Keys(P->FACES_))))))) : T2));
	if (!Truthy(f_))
	{
		return Do(F_html, {Tpl(83), Do(F_cx, {V(A.face_), cls_}), Obj({{A.width_, (Add(size_, V(A.px_)))}, {A.height_, (Add(size_, V(A.px_)))}, {A.borderRadius_, (Truthy(round_) ? V(K[479]) : V(K[480]))}, {A.display_, V(K[481])}, {A.alignItems_, V(A.center_)}, {A.justifyContent_, V(A.center_)}, {A.background_, V(K[482])}, {A.color_, V(K[483])}, {A.flex_, V(A.none_)}}), Do(F_icon, {(Is(id_, A.narrator_) ? V(A.book_) : V(A.user_)), ((Lt(size_, 26.)) ? V(A.s_) : V(K[5]))})});
	}
	FVal h_ = Get(f_, A.hair_);
	FVal sh_ = V(K[484]);
	FVal g_ = (Add(V(K[485]), id_));
	FVal back_ = (T4 = GetAt(Obj({{A.braid_, Cat({V(K[486]), h_, V(K[487])})}, {A.long_, Cat({V(K[488]), h_, V(K[487])})}, {A.bob_, Cat({V(K[489]), h_, V(K[487])})}, {A.bun_, Cat({V(K[490]), h_, V(K[487])})}, {A.tied_, Cat({V(K[491]), h_, V(K[487])})}}), Get(f_, A.style_)), Truthy(T4) ? T4 : V(K[5]));
	FVal front_ = (T5 = GetAt(Obj({{A.braid_, Cat({V(K[492]), h_, V(K[487])})}, {A.short_, Cat({V(K[493]), h_, V(K[487])})}, {A.bob_, Cat({V(K[494]), h_, V(K[487])})}, {A.crop_, Cat({V(K[495]), h_, V(K[487])})}, {A.bun_, Cat({V(K[496]), h_, V(K[487])})}, {A.long_, Cat({V(K[497]), h_, V(K[487])})}, {A.tied_, Cat({V(K[498]), h_, V(K[487])})}, {A.side_, Cat({V(K[499]), h_, V(K[487])})}, {A.mess_, Cat({V(K[500]), h_, V(K[487])})}, {A.bald_, V(K[5])}}), Get(f_, A.style_)), Truthy(T5) ? T5 : V(K[5]));
	FVal hats_ = (T6 = GetAt(Obj({{A.cap_, Cat({V(K[501]), Get(f_, A.hatc_), V(K[502]), Get(f_, A.hatc_), V(K[503])})}, {A.captain_, Cat({V(K[504]), Get(f_, A.hatc_), V(K[505])})}, {A.hood_, Cat({V(K[506]), Get(f_, A.hatc_), V(K[507])})}}), Get(f_, A.hat_)), Truthy(T6) ? T6 : V(K[5]));
	FVal inner_ = Cat({V(K[508]), g_, V(K[466]), GetAt(Get(f_, A.bg_), 0.), V(K[467]), GetAt(Get(f_, A.bg_), 1.), V(K[509]), g_, V(K[510]), back_, V(K[511]), Get(f_, A.cloth_), V(K[512]), Get(f_, A.trim_), V(K[513]), Get(f_, A.skin_), V(K[514]), sh_, V(K[515]), Get(f_, A.skin_), V(K[516]), Get(f_, A.skin_), V(K[517]), Get(f_, A.skin_), V(K[518]), sh_, V(K[487]), (Truthy(Get(f_, A.beard_)) ? Cat({V(K[519]), Get(f_, A.beard_), V(K[520])}) : Cat({V(K[521])})), V(K[522]), Get(f_, A.hair_), V(K[523]), (Truthy(Get(f_, A.scar_)) ? V(K[524]) : V(K[5])), (Truthy(Get(f_, A.soot_)) ? V(K[525]) : V(K[5])), front_, hats_, (Truthy(Get(f_, A.glasses_)) ? V(K[526]) : V(K[5])), (Truthy(Get(f_, A.flower_)) ? V(K[527]) : V(K[5]))});
	return Do(F_html, {Tpl(84), Do(F_cx, {V(K[478]), cls_}), size_, size_, Obj({{A.borderRadius_, (Truthy(round_) ? V(K[479]) : V(K[480]))}}), inner_});
}

/* P, line 833 */
FVal F_P(const FCall& C)
{
	const FVal& d_ = C[0];
	const FVal& f_ = C[1];
	FVal x_ = C[2];
	if (IsUndef(x_)) x_ = V(K[5]);
	return Cat({V(K[587]), d_, V(K[471]), f_, V(K[473]), x_, V(K[588])});
}

/* bottle, line 834 */
FVal F_bottle(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& t_ = C[0];
	const FVal Q1 = GetAt(P->TONE_, t_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (Add((T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[589]), V(K[590])}), Add(T1, Do(F_P, {V(K[591]), V(K[592]), V(K[593])}))), Add(T2, Do(F_P, {V(K[594]), b_}))), Add(T3, Do(F_P, {V(K[595]), l_}))), Add(T4, Do(F_P, {V(K[596]), d_}))), Add(T5, Do(F_P, {V(K[597]), V(K[598]), V(K[599])}))), Cat({V(K[600]), l_, V(K[601]), l_, V(K[487])})));
}

/* gemArt, line 835 */
FVal F_gemArt(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	const FVal& t_ = C[0];
	const FVal Q1 = GetAt(P->TONE_, t_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (T6 = (T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[602]), b_}), Add(T1, Do(F_P, {V(K[603]), l_}))), Add(T2, Do(F_P, {V(K[604]), b_}))), Add(T3, Do(F_P, {V(K[605]), d_}))), Add(T4, Do(F_P, {V(K[606]), b_, V(K[607])}))), Add(T5, Do(F_P, {V(K[608]), V(K[598]), V(K[609])}))), Add(T6, Do(F_P, {V(K[610]), V(K[598]), V(K[611])})));
}

/* fishArt, line 836 */
FVal F_fishArt(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& t_ = C[0];
	const FVal Q1 = GetAt(P->TONE_, t_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (Add((T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[612]), d_}), Add(T1, Do(F_P, {V(K[613]), b_}))), Add(T2, Do(F_P, {V(K[614]), l_}))), Add(T3, Do(F_P, {V(K[615]), d_}))), Add(T4, Do(F_P, {V(K[616]), d_, V(K[599])}))), Cat({V(K[617])})));
}

/* tonic, line 838 */
static FVal F_tonic_1(const FCall& C)
{
	return Do(F_bottle, {V(A.red_)});
}

/* tonic_blue, line 838 */
static FVal F_tonic_blue_1(const FCall& C)
{
	return Do(F_bottle, {V(A.blue_)});
}

/* tonic_green, line 838 */
static FVal F_tonic_green_1(const FCall& C)
{
	return Do(F_bottle, {V(A.green_)});
}

/* oil, line 838 */
static FVal F_oil_1(const FCall& C)
{
	return Do(F_bottle, {V(A.amber_)});
}

/* leaf, line 839 */
static FVal F_leaf_1(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal Q1 = Get(P->TONE_, A.teal_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (Add((T3 = (T2 = (T1 = Do(F_P, {V(K[618]), b_}), Add(T1, Do(F_P, {V(K[619]), l_, V(K[607])}))), Add(T2, Do(F_P, {V(K[620]), d_}))), Add(T3, Do(F_P, {V(K[621]), V(A.none_), Cat({V(K[622]), d_, V(K[623])})}))), Cat({V(K[624])})));
}

/* ore, line 840 */
static FVal F_ore_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal Q1 = Get(P->TONE_, A.rock_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[625]), b_}), Add(T1, Do(F_P, {V(K[626]), l_}))), Add(T2, Do(F_P, {V(K[627]), d_}))), Add(T3, Do(F_P, {V(K[628]), b_}))), Add(T4, Do(F_P, {V(K[629]), V(K[630])}))), Add(T5, Do(F_P, {V(K[631]), V(K[632])})));
}

/* coal_ore, line 841 */
static FVal F_coal_ore_1(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal Q1 = Get(P->TONE_, A.rock_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (T3 = (T2 = (T1 = Do(F_P, {V(K[625]), b_}), Add(T1, Do(F_P, {V(K[626]), l_}))), Add(T2, Do(F_P, {V(K[627]), d_}))), Add(T3, Do(F_P, {V(K[633]), V(K[634])})));
}

/* bar, line 842 */
static FVal F_bar_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal Q1 = Get(P->TONE_, A.iron_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[635]), d_}), Add(T1, Do(F_P, {V(K[636]), b_}))), Add(T2, Do(F_P, {V(K[637]), l_}))), Add(T3, Do(F_P, {V(K[638]), d_}))), Add(T4, Do(F_P, {V(K[639]), V(K[598]), V(K[640])})));
}

/* sword, line 843 */
static FVal F_sword_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	return (Add((T6 = (T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[641]), V(K[642])}), Add(T1, Do(F_P, {V(K[643]), V(K[598])}))), Add(T2, Do(F_P, {V(K[644]), V(K[645])}))), Add(T3, Do(F_P, {V(K[646]), GetAt(Get(P->TONE_, A.gold_), 1.)}))), Add(T4, Do(F_P, {V(K[647]), GetAt(Get(P->TONE_, A.gold_), 0.)}))), Add(T5, Do(F_P, {V(K[648]), GetAt(Get(P->TONE_, A.leather_), 1.)}))), Add(T6, Do(F_P, {V(K[649]), GetAt(Get(P->TONE_, A.leather_), 0.)}))), Cat({V(K[650]), GetAt(Get(P->TONE_, A.gold_), 1.), V(K[651]), GetAt(Get(P->TONE_, A.gold_), 0.), V(K[487])})));
}

/* bow, line 844 */
static FVal F_bow_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	return (T6 = (T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[652]), GetAt(Get(P->TONE_, A.ash_), 1.)}), Add(T1, Do(F_P, {V(K[653]), GetAt(Get(P->TONE_, A.ash_), 0.)}))), Add(T2, Do(F_P, {V(K[654]), V(A.none_), V(K[655])}))), Add(T3, Do(F_P, {V(K[656]), GetAt(Get(P->TONE_, A.leather_), 1.)}))), Add(T4, Do(F_P, {V(K[657]), V(A.none_), Cat({V(K[622]), GetAt(Get(P->TONE_, A.wood_), 0.), V(K[658])})}))), Add(T5, Do(F_P, {V(K[659]), V(K[660])}))), Add(T6, Do(F_P, {V(K[661]), V(K[549])})));
}

/* shield, line 845 */
static FVal F_shield_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	return (T4 = (Add((T3 = (T2 = (T1 = Do(F_P, {V(K[662]), GetAt(Get(P->TONE_, A.iron_), 1.)}), Add(T1, Do(F_P, {V(K[663]), GetAt(Get(P->TONE_, A.wood_), 2.)}))), Add(T2, Do(F_P, {V(K[664]), GetAt(Get(P->TONE_, A.wood_), 1.)}))), Add(T3, Do(F_P, {V(K[665]), V(K[666]), V(K[667])}))), Cat({V(K[668]), GetAt(Get(P->TONE_, A.iron_), 1.), V(K[669]), GetAt(Get(P->TONE_, A.iron_), 0.), V(K[487])}))), Add(T4, Do(F_P, {V(K[670]), V(K[598]), V(K[671])})));
}

/* line 846 */
static FVal F_fn_162(const FCall& C)
{
	FVal T1, T2;
	const FVal& i_ = C[0];
	return (T2 = (T1 = Do(F_P, {Cat({V(A.M_), FVal((5. + (Num(i_) * 3.2))), V(K[6]), FVal((24. + (Num(i_) * 1.5))), V(A.L_), FVal((20. + (Num(i_) * 2.6))), V(K[6]), FVal((7. + (Num(i_) * 3.2)))}), V(A.none_), Cat({V(K[622]), GetAt(Get(P->TONE_, A.wood_), ((Same(i_, FVal(1.))) ? 0. : 1.)), V(K[658])})}), Add(T1, Do(F_P, {Cat({V(A.M_), FVal((19. + (Num(i_) * 2.6))), V(K[6]), FVal((4.5 + (Num(i_) * 3.2))), V(K[672])}), GetAt(Get(P->TONE_, A.steel_), ((Same(i_, FVal(1.))) ? 0. : 1.))}))), Add(T2, Do(F_P, {Cat({V(A.M_), FVal((3.5 + (Num(i_) * 3.2))), V(K[6]), FVal((23. + (Num(i_) * 1.5))), V(K[673])}), ((Same(i_, FVal(1.))) ? V(K[598]) : GetAt(Get(P->TONE_, A.red_), 0.))})));
}

/* arrow, line 846 */
static FVal F_arrow_1(const FCall& C)
{
	FVal T1;
	return (T1 = Send(Send(Arr({FVal(0.), FVal(1.), FVal(2.)}), A.map_, {Fn(F_fn_162, nullptr)}), A.join_, {V(K[5])}), Add(T1, Do(F_P, {V(K[674]), V(A.none_), Cat({V(K[622]), GetAt(Get(P->TONE_, A.leather_), 2.), V(K[675])})})));
}

/* key, line 847 */
static FVal F_key_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal Q1 = Get(P->TONE_, A.steel_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[676]), b_, V(K[677])}), Add(T1, Do(F_P, {V(K[678]), l_}))), Add(T2, Do(F_P, {V(K[679]), b_}))), Add(T3, Do(F_P, {V(K[680]), l_}))), Add(T4, Do(F_P, {V(K[681]), d_})));
}

/* badge, line 848 */
static FVal F_badge_1(const FCall& C)
{
	FVal T1, T2;
	return (T2 = (Add((T1 = Do(F_P, {V(K[682]), GetAt(Get(P->TONE_, A.blue_), 1.)}), Add(T1, Do(F_P, {V(K[683]), GetAt(Get(P->TONE_, A.blue_), 0.)}))), Cat({V(K[684]), GetAt(Get(P->TONE_, A.brass_), 2.), V(K[685]), GetAt(Get(P->TONE_, A.brass_), 1.), V(K[686]), GetAt(Get(P->TONE_, A.brass_), 0.), V(K[487])}))), Add(T2, Do(F_P, {V(K[687]), GetAt(Get(P->TONE_, A.brass_), 2.)})));
}

/* seal, line 849 */
static FVal F_seal_1(const FCall& C)
{
	FVal T1, T2;
	return (T2 = (Add((T1 = Do(F_P, {V(K[688]), GetAt(Get(P->TONE_, A.red_), 1.)}), Add(T1, Do(F_P, {V(K[689]), GetAt(Get(P->TONE_, A.red_), 0.)}))), Cat({V(K[690]), GetAt(Get(P->TONE_, A.red_), 2.), V(K[691]), GetAt(Get(P->TONE_, A.red_), 1.), V(K[487])}))), Add(T2, Do(F_P, {V(K[692]), V(A.none_), Cat({V(K[622]), GetAt(Get(P->TONE_, A.red_), 2.), V(K[658])})})));
}

/* pack, line 850 */
static FVal F_pack_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	const FVal Q1 = Get(P->TONE_, A.leather_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (T9 = (T8 = (T7 = (T6 = (T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[693]), d_}), Add(T1, Do(F_P, {V(K[694]), b_}))), Add(T2, Do(F_P, {V(K[695]), l_}))), Add(T3, Do(F_P, {V(K[696]), d_}))), Add(T4, Do(F_P, {V(K[697]), l_}))), Add(T5, Do(F_P, {V(K[698]), d_}))), Add(T6, Do(F_P, {V(K[699]), b_}))), Add(T7, Do(F_P, {V(K[700]), GetAt(Get(P->TONE_, A.brass_), 1.)}))), Add(T8, Do(F_P, {V(K[701]), d_}))), Add(T9, Do(F_P, {V(K[702]), d_})));
}

/* crate, line 851 */
static FVal F_crate_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	const FVal Q1 = Get(P->TONE_, A.wood_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (T6 = (T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[703]), l_}), Add(T1, Do(F_P, {V(K[704]), b_}))), Add(T2, Do(F_P, {V(K[705]), d_}))), Add(T3, Do(F_P, {V(K[706]), l_, V(K[707])}))), Add(T4, Do(F_P, {V(K[708]), b_, V(K[709])}))), Add(T5, Do(F_P, {V(K[710]), V(A.none_), Cat({V(K[622]), l_, V(K[711])})}))), Add(T6, Do(F_P, {V(K[712]), V(A.none_), Cat({V(K[622]), d_, V(K[713])})})));
}

/* lantern, line 852 */
static FVal F_lantern_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	return (T8 = (T7 = (T6 = (T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[714]), V(A.none_), Cat({V(K[622]), GetAt(Get(P->TONE_, A.brass_), 2.), V(K[715])})}), Add(T1, Do(F_P, {V(K[716]), GetAt(Get(P->TONE_, A.brass_), 1.)}))), Add(T2, Do(F_P, {V(K[717]), GetAt(Get(P->TONE_, A.brass_), 0.)}))), Add(T3, Do(F_P, {V(K[718]), V(K[719]), V(K[720])}))), Add(T4, Do(F_P, {V(K[721]), V(K[722])}))), Add(T5, Do(F_P, {V(K[723]), V(K[724])}))), Add(T6, Do(F_P, {V(K[725]), GetAt(Get(P->TONE_, A.brass_), 2.)}))), Add(T7, Do(F_P, {V(K[726]), GetAt(Get(P->TONE_, A.brass_), 1.)}))), Add(T8, Do(F_P, {V(K[727]), GetAt(Get(P->TONE_, A.brass_), 0.)})));
}

/* hive, line 853 */
static FVal F_hive_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	const FVal Q1 = Get(P->TONE_, A.amber_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (Add((T6 = (Add((T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[728]), GetAt(Get(P->TONE_, A.wood_), 2.)}), Add(T1, Do(F_P, {V(K[729]), l_}))), Add(T2, Do(F_P, {V(K[730]), b_}))), Add(T3, Do(F_P, {V(K[731]), l_}))), Add(T4, Do(F_P, {V(K[732]), b_}))), Add(T5, Do(F_P, {V(K[733]), d_}))), Cat({V(K[734])}))), Add(T6, Do(F_P, {V(K[735]), V(K[598]), V(K[607])}))), Cat({V(K[736])})));
}

/* honey, line 854 */
static FVal F_honey_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	const FVal Q1 = Get(P->TONE_, A.amber_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (T6 = (T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[737]), GetAt(Get(P->TONE_, A.wood_), 1.)}), Add(T1, Do(F_P, {V(K[738]), GetAt(Get(P->TONE_, A.wood_), 0.)}))), Add(T2, Do(F_P, {V(K[739]), b_}))), Add(T3, Do(F_P, {V(K[740]), l_}))), Add(T4, Do(F_P, {V(K[741]), d_}))), Add(T5, Do(F_P, {V(K[742]), GetAt(Get(P->TONE_, A.paper_), 0.)}))), Add(T6, Do(F_P, {V(K[743]), b_})));
}

/* fish, line 855 */
static FVal F_fish_1(const FCall& C)
{
	return Do(F_fishArt, {V(A.steel_)});
}

/* eel, line 855 */
static FVal F_eel_1(const FCall& C)
{
	FVal T1, T2;
	return (T2 = (Add((T1 = Do(F_P, {V(K[744]), GetAt(Get(P->TONE_, A.dark_), 1.)}), Add(T1, Do(F_P, {V(K[745]), GetAt(Get(P->TONE_, A.teal_), 1.)}))), Cat({V(K[746])}))), Add(T2, Do(F_P, {V(K[747]), V(A.none_), Cat({V(K[622]), GetAt(Get(P->TONE_, A.teal_), 0.), V(K[748])})})));
}

/* rotten, line 856 */
static FVal F_rotten_1(const FCall& C)
{
	FVal T1;
	return (T1 = Do(F_fishArt, {V(A.rot_)}), Add(T1, Do(F_P, {V(K[749]), V(A.none_), V(K[750])})));
}

/* egg, line 857 */
static FVal F_egg_1(const FCall& C)
{
	FVal T1, T2;
	return (Add((T2 = (T1 = Do(F_P, {V(K[751]), V(K[752])}), Add(T1, Do(F_P, {V(K[753]), V(K[754])}))), Add(T2, Do(F_P, {V(K[755]), GetAt(Get(P->TONE_, A.teal_), 1.)}))), Cat({V(K[756]), GetAt(Get(P->TONE_, A.gold_), 1.), V(K[757]), GetAt(Get(P->TONE_, A.gold_), 1.), V(K[758]), GetAt(Get(P->TONE_, A.gold_), 1.), V(K[487])})));
}

/* gem, line 858 */
static FVal F_gem_1(const FCall& C)
{
	return Do(F_gemArt, {V(A.red_)});
}

/* gem_blue, line 858 */
static FVal F_gem_blue_1(const FCall& C)
{
	return Do(F_gemArt, {V(A.blue_)});
}

/* gem_green, line 858 */
static FVal F_gem_green_1(const FCall& C)
{
	return Do(F_gemArt, {V(A.green_)});
}

/* pearl, line 858 */
static FVal F_pearl_1(const FCall& C)
{
	return Cat({V(K[759]), GetAt(Get(P->TONE_, A.pearl_), 2.), V(K[760]), GetAt(Get(P->TONE_, A.pearl_), 1.), V(K[761])});
}

/* ring, line 859 */
static FVal F_ring_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	return (T4 = (T3 = (T2 = (T1 = Cat({V(K[762]), GetAt(Get(P->TONE_, A.copper_), 1.), V(K[763])}), Add(T1, Do(F_P, {V(K[764]), GetAt(Get(P->TONE_, A.copper_), 0.)}))), Add(T2, Do(F_P, {V(K[765]), GetAt(Get(P->TONE_, A.blue_), 1.)}))), Add(T3, Do(F_P, {V(K[766]), GetAt(Get(P->TONE_, A.blue_), 0.)}))), Add(T4, Do(F_P, {V(K[767]), GetAt(Get(P->TONE_, A.blue_), 2.)})));
}

/* line 860 */
static FVal F_fn_163(const FCall& C)
{
	FVal T1;
	const FVal& y_ = C[0];
	const FVal& i_ = C[1];
	return (T1 = Cat({V(K[768]), y_, V(K[769]), GetAt(Get(P->TONE_, A.ash_), 2.), V(K[770]), FVal((Num(y_) - 1.2)), V(K[769]), GetAt(Get(P->TONE_, A.ash_), 1.), V(K[487])}), Add(T1, Do(F_P, {Cat({V(K[771]), FVal((Num(y_) - 2.)), V(K[772]), (Add(y_, FVal(1.))), V(K[773]), (Add(y_, FVal(2.))), V(K[774]), (Add(y_, FVal(1.))), V(K[775])}), V(A.none_), Cat({V(K[622]), GetAt(Get(P->TONE_, A.ash_), 2.), V(K[623])})})));
}

/* rope, line 860 */
static FVal F_rope_1(const FCall& C)
{
	return (Add(Send(Send(Arr({FVal(22.), FVal(16.5), FVal(11.)}), A.map_, {Fn(F_fn_163, nullptr)}), A.join_, {V(K[5])}), Cat({V(K[776]), GetAt(Get(P->TONE_, A.ash_), 2.), V(K[777])})));
}

/* map, line 861 */
static FVal F_map_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	return (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[778]), GetAt(Get(P->TONE_, A.paper_), 1.)}), Add(T1, Do(F_P, {V(K[779]), GetAt(Get(P->TONE_, A.paper_), 0.)}))), Add(T2, Do(F_P, {V(K[780]), V(A.none_), Cat({V(K[622]), GetAt(Get(P->TONE_, A.blue_), 1.), V(K[781])})}))), Add(T3, Do(F_P, {V(K[782]), V(A.none_), V(K[783])}))), Add(T4, Do(F_P, {V(K[784]), V(A.none_), V(K[785])})));
}

/* lens, line 862 */
static FVal F_lens_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	return (T4 = (T3 = (T2 = (T1 = Cat({V(K[786]), GetAt(Get(P->TONE_, A.brass_), 2.), V(K[787]), GetAt(Get(P->TONE_, A.brass_), 1.), V(K[788])}), Add(T1, Do(F_P, {V(K[789]), V(K[598]), V(K[790])}))), Add(T2, Do(F_P, {V(K[791]), V(A.none_), V(K[792])}))), Add(T3, Do(F_P, {V(K[793]), GetAt(Get(P->TONE_, A.wood_), 1.)}))), Add(T4, Do(F_P, {V(K[794]), GetAt(Get(P->TONE_, A.wood_), 0.)})));
}

/* bell, line 863 */
static FVal F_bell_1(const FCall& C)
{
	FVal T1, T2, T3;
	return (Add((T3 = (T2 = (T1 = Cat({V(K[795]), GetAt(Get(P->TONE_, A.gold_), 2.), V(K[796])}), Add(T1, Do(F_P, {V(K[797]), GetAt(Get(P->TONE_, A.gold_), 1.)}))), Add(T2, Do(F_P, {V(K[798]), GetAt(Get(P->TONE_, A.gold_), 0.)}))), Add(T3, Do(F_P, {V(K[799]), GetAt(Get(P->TONE_, A.gold_), 2.)}))), Cat({V(K[800]), GetAt(Get(P->TONE_, A.gold_), 1.), V(K[487])})));
}

/* pick, line 864 */
static FVal F_pick_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	return (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[801]), GetAt(Get(P->TONE_, A.wood_), 1.)}), Add(T1, Do(F_P, {V(K[802]), GetAt(Get(P->TONE_, A.wood_), 0.)}))), Add(T2, Do(F_P, {V(K[803]), GetAt(Get(P->TONE_, A.steel_), 1.)}))), Add(T3, Do(F_P, {V(K[804]), GetAt(Get(P->TONE_, A.steel_), 0.)}))), Add(T4, Do(F_P, {V(K[805]), GetAt(Get(P->TONE_, A.iron_), 2.)})));
}

/* rod, line 865 */
static FVal F_rod_1(const FCall& C)
{
	FVal T1, T2, T3;
	return (Add((T3 = (T2 = (T1 = Do(F_P, {V(K[806]), V(A.none_), Cat({V(K[622]), GetAt(Get(P->TONE_, A.wood_), 1.), V(K[807])})}), Add(T1, Do(F_P, {V(K[808]), V(A.none_), Cat({V(K[622]), GetAt(Get(P->TONE_, A.leather_), 2.), V(K[809])})}))), Add(T2, Do(F_P, {V(K[810]), V(A.none_), V(K[811])}))), Add(T3, Do(F_P, {V(K[812]), V(A.none_), V(K[813])}))), Cat({V(K[814]), GetAt(Get(P->TONE_, A.iron_), 1.), V(K[815]), GetAt(Get(P->TONE_, A.iron_), 2.), V(K[816]), GetAt(Get(P->TONE_, A.red_), 1.), V(K[487])})));
}

/* line 866 */
static FVal F_fn_164(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal x_ = ItemAt(Q1, 0);
	FVal y_ = ItemAt(Q1, 1);
	return Cat({V(K[817]), x_, V(K[818]), (Add(y_, FVal(1.5))), V(K[819]), GetAt(Get(P->TONE_, A.gold_), 2.), V(K[820]), x_, V(K[818]), y_, V(K[819]), GetAt(Get(P->TONE_, A.gold_), 1.), V(K[487])});
}

/* coin, line 866 */
static FVal F_coin_1(const FCall& C)
{
	return (Add(Send(Send(Arr({Arr({FVal(11.), FVal(22.)}), Arr({FVal(11.), FVal(19.)}), Arr({FVal(20.), FVal(24.)}), Arr({FVal(20.), FVal(21.)}), Arr({FVal(20.), FVal(18.)})}), A.map_, {Fn(F_fn_164, nullptr)}), A.join_, {V(K[5])}), Cat({V(K[821]), GetAt(Get(P->TONE_, A.gold_), 0.), V(K[822]), GetAt(Get(P->TONE_, A.gold_), 0.), V(K[823]), GetAt(Get(P->TONE_, A.gold_), 2.), V(K[824]), GetAt(Get(P->TONE_, A.gold_), 1.), V(K[825]), GetAt(Get(P->TONE_, A.gold_), 0.), V(K[487])})));
}

/* scroll, line 867 */
static FVal F_scroll_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	return (Add((T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[826]), GetAt(Get(P->TONE_, A.paper_), 1.)}), Add(T1, Do(F_P, {V(K[827]), GetAt(Get(P->TONE_, A.paper_), 0.)}))), Add(T2, Do(F_P, {V(K[828]), GetAt(Get(P->TONE_, A.paper_), 2.)}))), Add(T3, Do(F_P, {V(K[829]), GetAt(Get(P->TONE_, A.paper_), 0.)}))), Add(T4, Do(F_P, {V(K[830]), GetAt(Get(P->TONE_, A.paper_), 1.)}))), Add(T5, Do(F_P, {V(K[831]), V(A.none_), V(K[832])}))), Cat({V(K[833]), GetAt(Get(P->TONE_, A.red_), 1.), V(K[487])})));
}

/* helmet, line 868 */
static FVal F_helmet_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal Q1 = Get(P->TONE_, A.steel_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[834]), b_}), Add(T1, Do(F_P, {V(K[835]), l_}))), Add(T2, Do(F_P, {V(K[836]), d_}))), Add(T3, Do(F_P, {V(K[837]), V(K[838])}))), Add(T4, Do(F_P, {V(K[839]), GetAt(Get(P->TONE_, A.gold_), 1.)})));
}

/* boots, line 869 */
static FVal F_boots_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal Q1 = Get(P->TONE_, A.leather_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[840]), b_}), Add(T1, Do(F_P, {V(K[841]), l_}))), Add(T2, Do(F_P, {V(K[842]), d_}))), Add(T3, Do(F_P, {V(K[843]), b_}))), Add(T4, Do(F_P, {V(K[844]), GetAt(Get(P->TONE_, A.dark_), 1.)}))), Add(T5, Do(F_P, {V(K[845]), GetAt(Get(P->TONE_, A.brass_), 1.)})));
}

/* book, line 870 */
static FVal F_book_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	return (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[846]), GetAt(Get(P->TONE_, A.violet_), 2.)}), Add(T1, Do(F_P, {V(K[847]), GetAt(Get(P->TONE_, A.violet_), 1.)}))), Add(T2, Do(F_P, {V(K[848]), GetAt(Get(P->TONE_, A.violet_), 0.)}))), Add(T3, Do(F_P, {V(K[849]), GetAt(Get(P->TONE_, A.paper_), 0.)}))), Add(T4, Do(F_P, {V(K[850]), GetAt(Get(P->TONE_, A.gold_), 0.)})));
}

/* part, line 871 */
static FVal F_part_1(const FCall& C)
{
	FVal T1;
	return (T1 = Cat({V(K[851]), GetAt(Get(P->TONE_, A.iron_), 1.), V(K[852]), GetAt(Get(P->TONE_, A.iron_), 0.), V(K[853])}), Add(T1, Do(F_P, {V(K[854]), GetAt(Get(P->TONE_, A.iron_), 2.)})));
}

/* flag, line 872 */
static FVal F_flag_1(const FCall& C)
{
	FVal T1, T2;
	return (Add((T2 = (T1 = Do(F_P, {V(K[855]), GetAt(Get(P->TONE_, A.wood_), 1.)}), Add(T1, Do(F_P, {V(K[856]), GetAt(Get(P->TONE_, A.blue_), 1.)}))), Add(T2, Do(F_P, {V(K[857]), GetAt(Get(P->TONE_, A.blue_), 0.)}))), Cat({V(K[858]), GetAt(Get(P->TONE_, A.gold_), 1.), V(K[487])})));
}

/* feather, line 873 */
static FVal F_feather_1(const FCall& C)
{
	FVal T1, T2, T3;
	return (T3 = (T2 = (T1 = Do(F_P, {V(K[859]), V(K[860])}), Add(T1, Do(F_P, {V(K[861]), V(K[598])}))), Add(T2, Do(F_P, {V(K[862]), V(A.none_), V(K[863])}))), Add(T3, Do(F_P, {V(K[864]), V(A.none_), V(K[865])})));
}

/* hammer, line 874 */
static FVal F_hammer_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	return (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[866]), GetAt(Get(P->TONE_, A.wood_), 1.)}), Add(T1, Do(F_P, {V(K[867]), GetAt(Get(P->TONE_, A.wood_), 0.)}))), Add(T2, Do(F_P, {V(K[868]), GetAt(Get(P->TONE_, A.iron_), 1.)}))), Add(T3, Do(F_P, {V(K[869]), GetAt(Get(P->TONE_, A.iron_), 0.)}))), Add(T4, Do(F_P, {V(K[870]), GetAt(Get(P->TONE_, A.iron_), 2.)})));
}

/* box, line 875 */
static FVal F_box_1(const FCall& C)
{
	return Send(P->ART_, A.crate_, {});
}

/* chest, line 875 */
static FVal F_chest_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7;
	const FVal Q1 = Get(P->TONE_, A.wood_);
	const FVal Q2 = AsList(Q1);
	FVal l_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal d_ = ItemAt(Q2, 2);
	return (T7 = (T6 = (T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[871]), b_}), Add(T1, Do(F_P, {V(K[872]), l_}))), Add(T2, Do(F_P, {V(K[873]), d_}))), Add(T3, Do(F_P, {V(K[874]), b_}))), Add(T4, Do(F_P, {V(K[875]), GetAt(Get(P->TONE_, A.brass_), 1.)}))), Add(T5, Do(F_P, {V(K[876]), GetAt(Get(P->TONE_, A.brass_), 2.)}))), Add(T6, Do(F_P, {V(K[877]), GetAt(Get(P->TONE_, A.brass_), 0.)}))), Add(T7, Do(F_P, {V(K[878]), V(K[879])})));
}

/* telescope, line 876 */
static FVal F_telescope_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	return (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[880]), GetAt(Get(P->TONE_, A.brass_), 1.)}), Add(T1, Do(F_P, {V(K[881]), GetAt(Get(P->TONE_, A.brass_), 0.)}))), Add(T2, Do(F_P, {V(K[882]), GetAt(Get(P->TONE_, A.brass_), 2.)}))), Add(T3, Do(F_P, {V(K[883]), GetAt(Get(P->TONE_, A.wood_), 1.)}))), Add(T4, Do(F_P, {V(K[884]), GetAt(Get(P->TONE_, A.dark_), 1.)})));
}

/* sail, line 877 */
static FVal F_sail_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	return (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[885]), GetAt(Get(P->TONE_, A.wood_), 1.)}), Add(T1, Do(F_P, {V(K[886]), V(K[887])}))), Add(T2, Do(F_P, {V(K[888]), V(K[889])}))), Add(T3, Do(F_P, {V(K[890]), GetAt(Get(P->TONE_, A.wood_), 1.)}))), Add(T4, Do(F_P, {V(K[891]), GetAt(Get(P->TONE_, A.wood_), 0.)})));
}

/* beacon, line 878 */
static FVal F_beacon_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	return (T6 = (T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[892]), V(K[893])}), Add(T1, Do(F_P, {V(K[894]), V(K[598])}))), Add(T2, Do(F_P, {V(K[895]), GetAt(Get(P->TONE_, A.red_), 1.)}))), Add(T3, Do(F_P, {V(K[896]), GetAt(Get(P->TONE_, A.dark_), 1.)}))), Add(T4, Do(F_P, {V(K[897]), V(K[898])}))), Add(T5, Do(F_P, {V(K[899]), GetAt(Get(P->TONE_, A.red_), 2.)}))), Add(T6, Do(F_P, {V(K[900]), V(K[898]), V(K[901])})));
}

/* anchor, line 879 */
static FVal F_anchor_1(const FCall& C)
{
	FVal T1, T2, T3;
	return (T3 = (T2 = (Add((T1 = Do(F_P, {V(K[902]), V(A.none_), Cat({V(K[622]), GetAt(Get(P->TONE_, A.steel_), 1.), V(K[903])})}), Add(T1, Do(F_P, {V(K[904]), V(A.none_), Cat({V(K[622]), GetAt(Get(P->TONE_, A.steel_), 1.), V(K[905])})}))), Cat({V(K[906]), GetAt(Get(P->TONE_, A.steel_), 0.), V(K[907])}))), Add(T2, Do(F_P, {V(K[908]), GetAt(Get(P->TONE_, A.steel_), 1.)}))), Add(T3, Do(F_P, {V(K[909]), GetAt(Get(P->TONE_, A.steel_), 0.)})));
}

/* line 880 */
static FVal F_fn_165(const FCall& C)
{
	const FVal& i_ = C[0];
	double a_ = ((Num(i_) * UE_DOUBLE_PI) / 4.);
	double c_ = FMath::Cos(a_);
	double s_ = FMath::Sin(a_);
	return Do(F_P, {Cat({V(A.M_), FVal((16. + (c_ * 3.))), V(K[6]), FVal((16. + (s_ * 3.))), V(A.L_), FVal((16. + (c_ * 14.))), V(K[6]), FVal((16. + (s_ * 14.)))}), V(A.none_), Cat({V(K[622]), GetAt(Get(P->TONE_, A.wood_), (Truthy((Mod(Num(i_), 2.))) ? 1. : 0.)), V(K[913])})});
}

/* wheel, line 880 */
static FVal F_wheel_1(const FCall& C)
{
	FVal T1;
	return (Add((T1 = Cat({V(K[910]), GetAt(Get(P->TONE_, A.wood_), 1.), V(K[911]), GetAt(Get(P->TONE_, A.wood_), 0.), V(K[912])}), Add(T1, Send(Send(Do(F_range, {FVal(8.)}), A.map_, {Fn(F_fn_165, nullptr)}), A.join_, {V(K[5])}))), Cat({V(K[914]), GetAt(Get(P->TONE_, A.brass_), 1.), V(K[915]), GetAt(Get(P->TONE_, A.brass_), 0.), V(K[487])})));
}

/* compass, line 881 */
static FVal F_compass_1(const FCall& C)
{
	FVal T1, T2;
	return (Add((T2 = (T1 = Cat({V(K[916]), GetAt(Get(P->TONE_, A.brass_), 2.), V(K[917]), GetAt(Get(P->TONE_, A.brass_), 1.), V(K[918]), GetAt(Get(P->TONE_, A.paper_), 0.), V(K[487])}), Add(T1, Do(F_P, {V(K[919]), GetAt(Get(P->TONE_, A.red_), 1.)}))), Add(T2, Do(F_P, {V(K[920]), GetAt(Get(P->TONE_, A.dark_), 1.)}))), Cat({V(K[921]), GetAt(Get(P->TONE_, A.brass_), 0.), V(K[487])})));
}

/* star, line 882 */
static FVal F_star_1(const FCall& C)
{
	FVal T1, T2;
	return (T2 = (T1 = Do(F_P, {V(K[922]), GetAt(Get(P->TONE_, A.gold_), 1.)}), Add(T1, Do(F_P, {V(K[923]), GetAt(Get(P->TONE_, A.gold_), 0.)}))), Add(T2, Do(F_P, {V(K[924]), GetAt(Get(P->TONE_, A.gold_), 2.)})));
}

/* bench, line 883 */
static FVal F_bench_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7;
	return (T7 = (T6 = (T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[925]), GetAt(Get(P->TONE_, A.wood_), 0.)}), Add(T1, Do(F_P, {V(K[926]), GetAt(Get(P->TONE_, A.wood_), 2.)}))), Add(T2, Do(F_P, {V(K[927]), GetAt(Get(P->TONE_, A.wood_), 1.)}))), Add(T3, Do(F_P, {V(K[928]), GetAt(Get(P->TONE_, A.wood_), 2.)}))), Add(T4, Do(F_P, {V(K[929]), GetAt(Get(P->TONE_, A.wood_), 1.)}))), Add(T5, Do(F_P, {V(K[930]), GetAt(Get(P->TONE_, A.iron_), 1.)}))), Add(T6, Do(F_P, {V(K[931]), GetAt(Get(P->TONE_, A.brass_), 1.)}))), Add(T7, Do(F_P, {V(K[932]), GetAt(Get(P->TONE_, A.brass_), 0.)})));
}

/* press, line 884 */
static FVal F_press_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7;
	return (Add((T7 = (T6 = (T5 = (T4 = (T3 = (T2 = (T1 = Do(F_P, {V(K[933]), GetAt(Get(P->TONE_, A.iron_), 2.)}), Add(T1, Do(F_P, {V(K[934]), GetAt(Get(P->TONE_, A.iron_), 1.)}))), Add(T2, Do(F_P, {V(K[935]), GetAt(Get(P->TONE_, A.iron_), 0.)}))), Add(T3, Do(F_P, {V(K[936]), GetAt(Get(P->TONE_, A.brass_), 1.)}))), Add(T4, Do(F_P, {V(K[937]), GetAt(Get(P->TONE_, A.iron_), 1.)}))), Add(T5, Do(F_P, {V(K[938]), GetAt(Get(P->TONE_, A.iron_), 0.)}))), Add(T6, Do(F_P, {V(K[939]), GetAt(Get(P->TONE_, A.rock_), 1.)}))), Add(T7, Do(F_P, {V(K[940]), V(K[630])}))), Cat({V(K[941]), GetAt(Get(P->TONE_, A.red_), 1.), V(K[487])})));
}

/* bed, line 885 */
static FVal F_bed_1(const FCall& C)
{
	return Send(P->ART_, A.bench_, {});
}

void Hoist_TimelineCharts()
{
	P->Timeline_ = Fn(F_Timeline, nullptr);
	P->Sized_ = Fn(F_Sized, nullptr);
	P->Plot_ = Fn(F_Plot, nullptr);
	P->Bars_ = Fn(F_Bars, nullptr);
	P->useTicker_ = Fn(F_useTicker, nullptr);
	P->Art_ = Fn(F_Art, nullptr);
	P->Tile_ = Fn(F_Tile, nullptr);
	P->Face_ = Fn(F_Face, nullptr);
}

#pragma optimize("", off)
void Main_TimelineCharts()
{
	{
		P->niceStep_ = Fn(F_niceStep, nullptr);
		P->Meter_ = Fn(F_Meter, nullptr);
	}
	{
		P->TONE_ = Obj({{A.steel_, Arr({V(K[528]), V(K[529]), V(K[530])})}, {A.iron_, Arr({V(K[531]), V(K[532]), V(K[533])})}, {A.wood_, Arr({V(K[534]), V(K[535]), V(K[536])})}, {A.ash_, Arr({V(K[537]), V(K[538]), V(K[539])})}, {A.gold_, Arr({V(K[540]), V(K[387]), V(K[541])})}, {A.brass_, Arr({V(K[542]), V(K[543]), V(K[544])})}, {A.copper_, Arr({V(K[545]), V(K[546]), V(K[547])})}, {A.red_, Arr({V(K[548]), V(K[549]), V(K[550])})}, {A.blue_, Arr({V(K[551]), V(K[552]), V(K[553])})}, {A.teal_, Arr({V(K[554]), V(K[555]), V(K[556])})}, {A.green_, Arr({V(K[557]), V(K[558]), V(K[559])})}, {A.violet_, Arr({V(K[560]), V(K[561]), V(K[562])})}, {A.amber_, Arr({V(K[563]), V(K[564]), V(K[565])})}, {A.leather_, Arr({V(K[566]), V(K[567]), V(K[568])})}, {A.paper_, Arr({V(K[569]), V(K[570]), V(K[571])})}, {A.cloth_, Arr({V(K[572]), V(K[573]), V(K[574])})}, {A.rock_, Arr({V(K[575]), V(K[576]), V(K[577])})}, {A.pearl_, Arr({V(K[578]), V(K[579]), V(K[580])})}, {A.dark_, Arr({V(K[581]), V(K[582]), V(K[583])})}, {A.rot_, Arr({V(K[584]), V(K[585]), V(K[586])})}});
		P->P_ = Fn(F_P, nullptr);
		P->bottle_ = Fn(F_bottle, nullptr);
		P->gemArt_ = Fn(F_gemArt, nullptr);
		P->fishArt_ = Fn(F_fishArt, nullptr);
		P->ART_ = Obj({{A.tonic_, Fn(F_tonic_1, nullptr)}, {A.tonic_blue_, Fn(F_tonic_blue_1, nullptr)}, {A.tonic_green_, Fn(F_tonic_green_1, nullptr)}, {A.oil_, Fn(F_oil_1, nullptr)}, {A.leaf_, Fn(F_leaf_1, nullptr)}, {A.ore_, Fn(F_ore_1, nullptr)}, {A.coal_ore_, Fn(F_coal_ore_1, nullptr)}, {A.bar_, Fn(F_bar_1, nullptr)}, {A.sword_, Fn(F_sword_1, nullptr)}, {A.bow_, Fn(F_bow_1, nullptr)}, {A.shield_, Fn(F_shield_1, nullptr)}, {A.arrow_, Fn(F_arrow_1, nullptr)}, {A.key_, Fn(F_key_1, nullptr)}, {A.badge_, Fn(F_badge_1, nullptr)}, {A.seal_, Fn(F_seal_1, nullptr)}, {A.pack_, Fn(F_pack_1, nullptr)}, {A.crate_, Fn(F_crate_1, nullptr)}, {A.lantern_, Fn(F_lantern_1, nullptr)}, {A.hive_, Fn(F_hive_1, nullptr)}, {A.honey_, Fn(F_honey_1, nullptr)}, {A.fish_, Fn(F_fish_1, nullptr)}, {A.eel_, Fn(F_eel_1, nullptr)}, {A.rotten_, Fn(F_rotten_1, nullptr)}, {A.egg_, Fn(F_egg_1, nullptr)}, {A.gem_, Fn(F_gem_1, nullptr)}, {A.gem_blue_, Fn(F_gem_blue_1, nullptr)}, {A.gem_green_, Fn(F_gem_green_1, nullptr)}, {A.pearl_, Fn(F_pearl_1, nullptr)}, {A.ring_, Fn(F_ring_1, nullptr)}, {A.rope_, Fn(F_rope_1, nullptr)}, {A.map_, Fn(F_map_1, nullptr)}, {A.lens_, Fn(F_lens_1, nullptr)}, {A.bell_, Fn(F_bell_1, nullptr)}, {A.pick_, Fn(F_pick_1, nullptr)}, {A.rod_, Fn(F_rod_1, nullptr)}, {A.coin_, Fn(F_coin_1, nullptr)}, {A.scroll_, Fn(F_scroll_1, nullptr)}, {A.helmet_, Fn(F_helmet_1, nullptr)}, {A.boots_, Fn(F_boots_1, nullptr)}, {A.book_, Fn(F_book_1, nullptr)}, {A.part_, Fn(F_part_1, nullptr)}, {A.flag_, Fn(F_flag_1, nullptr)}, {A.feather_, Fn(F_feather_1, nullptr)}, {A.hammer_, Fn(F_hammer_1, nullptr)}, {A.box_, Fn(F_box_1, nullptr)}, {A.chest_, Fn(F_chest_1, nullptr)}, {A.telescope_, Fn(F_telescope_1, nullptr)}, {A.sail_, Fn(F_sail_1, nullptr)}, {A.beacon_, Fn(F_beacon_1, nullptr)}, {A.anchor_, Fn(F_anchor_1, nullptr)}, {A.wheel_, Fn(F_wheel_1, nullptr)}, {A.compass_, Fn(F_compass_1, nullptr)}, {A.star_, Fn(F_star_1, nullptr)}, {A.bench_, Fn(F_bench_1, nullptr)}, {A.press_, Fn(F_press_1, nullptr)}, {A.bed_, Fn(F_bed_1, nullptr)}});
		P->GLYPH_ = Obj({{A.mend_, V(K[942])}, {A.bleed_, V(K[943])}, {A.fire_, V(K[944])}, {A.slow_, V(K[945])}, {A.rage_, V(K[946])}, {A.tired_, V(K[947])}, {A.thorns_, V(K[948])}, {A.armor_, V(K[949])}, {A.cleanse_, V(K[950])}, {A.strength_, V(K[951])}, {A.speed_, V(K[952])}, {A.regen_, V(K[953])}, {A.frost_, V(K[954])}, {A.stun_, V(K[955])}, {A.ward_, V(K[956])}, {A.luck_, V(K[957])}, {A.winded_, V(K[958])}, {A.curse_, V(K[959])}, {A.fear_, V(K[960])}, {A.dash_, V(K[961])}, {A.carry_, V(K[962])}, {A.star_, V(K[963])}, {A.hook_, V(K[964])}, {A.eye_, V(K[965])}, {A.boon_, V(K[966])}, {A.ally_, V(K[967])}});
		P->TILE_ = Obj({{A.red_, Arr({V(K[968]), V(K[969])})}, {A.orange_, Arr({V(K[970]), V(K[971])})}, {A.gold_, Arr({V(K[972]), V(K[973])})}, {A.green_, Arr({V(K[974]), V(K[975])})}, {A.teal_, Arr({V(K[976]), V(K[977])})}, {A.blue_, Arr({V(K[978]), V(K[979])})}, {A.violet_, Arr({V(K[980]), V(K[981])})}, {A.pink_, Arr({V(K[982]), V(K[983])})}, {A.grey_, Arr({V(K[984]), V(K[985])})}});
		P->artSeq_ = FVal(0.);
		P->FACES_ = Obj({{A.braid_, Obj({{A.skin_, V(K[986])}, {A.hair_, V(K[987])}, {A.style_, V(A.braid_)}, {A.cloth_, V(K[988])}, {A.trim_, V(K[989])}, {A.bg_, Arr({V(K[990]), V(K[991])})}})}, {A.short_, Obj({{A.skin_, V(K[992])}, {A.hair_, V(K[993])}, {A.style_, V(A.short_)}, {A.cloth_, V(K[994])}, {A.trim_, V(K[995])}, {A.bg_, Arr({V(K[996]), V(K[997])})}, {A.beard_, V(K[998])}})}, {A.cap_, Obj({{A.skin_, V(K[999])}, {A.hair_, V(K[1000])}, {A.style_, V(A.bob_)}, {A.cloth_, V(K[1001])}, {A.trim_, V(K[1002])}, {A.bg_, Arr({V(K[1003]), V(K[1004])})}, {A.hat_, V(A.cap_)}, {A.hatc_, V(K[1005])}})}, {A.crop_, Obj({{A.skin_, V(K[1006])}, {A.hair_, V(K[1007])}, {A.style_, V(A.crop_)}, {A.cloth_, V(K[1008])}, {A.trim_, V(K[1009])}, {A.bg_, Arr({V(K[1010]), V(K[1011])})}, {A.scar_, FVal(true)}})}, {A.captain_, Obj({{A.skin_, V(K[1012])}, {A.hair_, V(K[1013])}, {A.style_, V(A.bun_)}, {A.cloth_, V(K[1014])}, {A.trim_, V(K[387])}, {A.bg_, Arr({V(K[1015]), V(K[1016])})}, {A.hat_, V(A.captain_)}, {A.hatc_, V(K[1017])}})}, {A.hood_, Obj({{A.skin_, V(K[1018])}, {A.hair_, V(K[1019])}, {A.style_, V(A.bald_)}, {A.cloth_, V(K[1020])}, {A.trim_, V(K[1021])}, {A.bg_, Arr({V(K[1022]), V(K[1023])})}, {A.beard_, V(K[1024])}, {A.hat_, V(A.hood_)}, {A.hatc_, V(K[1025])}})}, {A.tied_, Obj({{A.skin_, V(K[1026])}, {A.hair_, V(K[1027])}, {A.style_, V(A.tied_)}, {A.cloth_, V(K[1028])}, {A.trim_, V(K[1029])}, {A.bg_, Arr({V(K[1030]), V(K[1031])})}, {A.soot_, FVal(true)}})}, {A.long_, Obj({{A.skin_, V(K[1032])}, {A.hair_, V(K[1033])}, {A.style_, V(A.long_)}, {A.cloth_, V(K[1034])}, {A.trim_, V(K[1035])}, {A.bg_, Arr({V(K[1036]), V(K[1037])})}, {A.flower_, FVal(true)}})}, {A.glasses_, Obj({{A.skin_, V(K[1038])}, {A.hair_, V(K[1039])}, {A.style_, V(A.side_)}, {A.cloth_, V(K[1040])}, {A.trim_, V(K[1041])}, {A.bg_, Arr({V(K[1042]), V(K[1043])})}, {A.glasses_, FVal(true)}})}, {A.mess_, Obj({{A.skin_, V(K[1044])}, {A.hair_, V(K[1045])}, {A.style_, V(A.mess_)}, {A.cloth_, V(K[1046])}, {A.trim_, V(K[1047])}, {A.bg_, Arr({V(K[1048]), V(K[1049])})}, {A.hat_, V(A.cap_)}, {A.hatc_, V(K[1050])}})}, {A.bob_, Obj({{A.skin_, V(K[1051])}, {A.hair_, V(K[1052])}, {A.style_, V(A.short_)}, {A.cloth_, V(K[1053])}, {A.trim_, V(K[1054])}, {A.bg_, Arr({V(K[1055]), V(K[1056])})}})}, {A.beard_, Obj({{A.skin_, V(K[1057])}, {A.hair_, V(K[1058])}, {A.style_, V(A.crop_)}, {A.cloth_, V(K[1059])}, {A.trim_, V(K[1060])}, {A.bg_, Arr({V(K[1061]), V(K[1062])})}, {A.beard_, V(K[1058])}})}});
		P->WOLF_ = V(K[1063]);
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
