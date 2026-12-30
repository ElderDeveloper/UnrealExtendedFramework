// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 3886 */
static FVal F_fn_653(const FCall& C)
{
	const FVal& e_ = C[0];
	return Send(Get(e_, A.target_), A.select_, {});
}

/* line 3886 */
static FVal F_fn_654(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	Call(P0->V[3], {Get(Get(e_, A.target_), A.value_)});
	FVal v_ = Do(F_readNumber, {Get(Get(e_, A.target_), A.value_)});
	if ((!IsUndef(v_) && !IsNaN(v_)))
	{
		Call(P0->V[1], {(Truthy(P0->V[2]) ? Do(F_clamp, {((Truthy(Send(Get(Get(e_, A.target_), A.value_), A.includes_, {V(K[29])})) || (Gt(v_, 1.))) ? FVal((Num(v_) / 100.)) : v_), FVal(0.), FVal(1.)}) : v_)});
	}
	return FVal();
}

/* line 3886 */
static FVal F_fn_655(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[3], {Null});
}

/* line 3886 */
static FVal F_fn_656(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if (Is(Get(e_, A.key_), A.Enter_))
	{
		Send(Get(e_, A.target_), A.blur_, {});
	}
	FVal k_ = GetAt(Obj({{A.ArrowUp_, FVal(1.)}, {A.ArrowDown_, FVal((-1.))}}), Get(e_, A.key_));
	if (Truthy(k_))
	{
		Send(e_, A.preventDefault_, {});
		Call(P0->V[3], {Null});
		Call(P0->V[1], {Do(F_tidy, {(Add((Truthy(P0->V[0]) ? P0->V[0] : FVal(0.)), FVal(((Num(k_) * (Truthy(P0->V[2]) ? 0.05 : 1.)) * (Truthy(Get(e_, A.shiftKey_)) ? 10. : 1.)))))})});
	}
	return FVal();
}

/* SayNum, line 3884 */
FVal F_SayNum(const FCall& C)
{
	FEnvPtr E2101 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E2101->V[0] = Get(Q1, A.value_);
	E2101->V[1] = Get(Q1, A.set_);
	E2101->V[2] = Get(Q1, A.share_);
	FVal label_ = Get(Q1, A.label_);
	const FVal Q2 = Do(F_useState, {Null});
	const FVal Q3 = AsList(Q2);
	FVal d_ = ItemAt(Q3, 0);
	E2101->V[3] = ItemAt(Q3, 1);
	FVal s_ = (IsNil(d_) ? (Truthy(E2101->V[2]) ? (Add(Do(F_fmt, {FVal((Num(E2101->V[0]) * 100.))}), V(K[29]))) : ToText((IsNil(E2101->V[0]) ? V(K[5]) : E2101->V[0]))) : d_);
	return Do(F_html, {Tpl(111), (Truthy(label_) ? label_ : V(A.Number_)), s_, Obj({{A.width_, (Add(FVal(JsMax({3., (LenN(s_) + 1.6)})), V(A.ch_)))}}), Fn(F_fn_653, E2101), Fn(F_fn_654, E2101), Fn(F_fn_655, E2101), Fn(F_fn_656, E2101)});
}

/* put, line 3891 */
static FVal F_put_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Call(P0->V[3], {FObjB().Spread(P0->V[2]).SetAt(P0->V[0], x_).End()});
}

/* line 3893 */
static FVal F_fn_657(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.id_);
}

/* follow, line 3893 */
static FVal F_follow_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	const FVal& x_ = C[0];
	FVal n_ = FObjB().Spread(P0->V[2]).SetAt(P0->V[0], x_).End();
	FVal has_ = GetAt(Obj({{A.track_, Arr({V(A.node_), Keys((T2 = (T1 = Do(F_rec, {V(A.track_), x_}), IsNil(T1) ? FVal() : Get(T1, A.nodes_)), Truthy(T2) ? T2 : NewObj()))})}, {A.object_, Arr({V(A.state_), Send((T4 = (T3 = Do(F_rec, {V(A.object_), x_}), IsNil(T3) ? FVal() : Get(T3, A.states_)), Truthy(T4) ? T4 : NewArr()), A.map_, {Fn(F_fn_657, P0)})})}}), P0->V[1]);
	if (((Truthy(has_) && (Has(P0->V[2], GetAt(has_, 0.)))) && !Truthy(Send(GetAt(has_, 1.), A.includes_, {GetAt(P0->V[2], GetAt(has_, 0.))}))))
	{
		Put(n_, GetAt(has_, 0.), GetAt(GetAt(has_, 1.), 0.));
	}
	Call(P0->V[3], {n_});
	return FVal();
}

/* act, line 3895 */
static FVal F_act_8(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {(Is(P0->V[0], A.me_) ? FVal() : P0->V[0])});
}

/* line 3895 */
static FVal F_fn_659(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2114 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E2114->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Obj({{A.label_, (T1 = Send(GetAt(t_, 0.), A.toUpperCase_, {}), Add(T1, Send(t_, A.slice_, {FVal(1.)})))}, {A.on_, FVal((Same((Truthy(P0->V[4]) ? P0->V[4] : V(A.me_)), E2114->V[0])))}, {A.act_, Fn(F_act_8, E2114)}});
}

/* line 3895 */
static FVal F_fn_658(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Entries(P->ROLES_), A.map_, {Fn(F_fn_659, P0)});
}

/* line 3897 */
static FVal F_fn_660(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Call(P0->V[5], {(Is(P0->V[1], A.whole_) ? FVal(JsMax({1., JsRound(Num(x_))})) : x_)});
}

/* act, line 3898 */
static FVal F_act_9(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {P0->V[0]});
}

/* line 3898 */
static FVal F_fn_662(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2118 = NewEnv(P0, 1);
	E2118->V[0] = C[0];
	return Obj({{A.label_, Do(F_words, {E2118->V[0]})}, {A.on_, FVal((Same(E2118->V[0], P0->V[4])))}, {A.act_, Fn(F_act_9, E2118)}});
}

/* line 3898 */
static FVal F_fn_661(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Do(F_labelList, {}), A.map_, {Fn(F_fn_662, P0)});
}

/* act, line 3899 */
static FVal F_act_10(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {P0->V[0]});
}

/* line 3899 */
static FVal F_fn_664(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2121 = NewEnv(P0, 1);
	E2121->V[0] = C[0];
	return Obj({{A.label_, Do(F_words, {E2121->V[0]})}, {A.on_, FVal((Same(E2121->V[0], P0->V[4])))}, {A.act_, Fn(F_act_10, E2121)}});
}

/* line 3899 */
static FVal F_fn_663(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Do(F_TAG_LIST, {}), A.map_, {Fn(F_fn_664, P0)});
}

/* act, line 3900 */
static FVal F_act_11(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {P0->V[0]});
}

/* line 3900 */
static FVal F_fn_666(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2124 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E2124->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Obj({{A.label_, t_}, {A.icon_, V(A.pin_)}, {A.on_, FVal((Same(E2124->V[0], P0->V[4])))}, {A.act_, Fn(F_act_11, E2124)}});
}

/* act, line 3900 */
static FVal F_act_12(const FCall& C)
{
	return Do(F_openSheet, {Obj({{A.type_, V(A.places_)}})});
}

/* line 3900 */
static FVal F_fn_665(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return FArrB().Spread(Send(Do(F_placeList, {}), A.map_, {Fn(F_fn_666, P0)})).Add(V(K[190])).Add(Obj({{A.label_, V(K[2133])}, {A.icon_, V(A.plus_)}, {A.act_, Fn(F_act_12, P0)}})).End();
}

/* act, line 3901 */
static FVal F_act_13(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[5], {Get(P0->V[0], A.id_)});
}

/* line 3901 */
static FVal F_fn_668(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E2129 = NewEnv(P0, 1);
	E2129->V[0] = C[0];
	return Obj({{A.label_, Get(E2129->V[0], A.title_)}, {A.on_, FVal((Same(Get(E2129->V[0], A.id_), P1->V[4])))}, {A.act_, Fn(F_act_13, E2129)}});
}

/* line 3901 */
static FVal F_fn_667(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	return Send(Values((T2 = (T1 = P0->V[0], IsNil(T1) ? FVal() : Get(T1, A.nodes_)), Truthy(T2) ? T2 : NewObj())), A.map_, {Fn(F_fn_668, P0)});
}

/* act, line 3902 */
static FVal F_act_14(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	return Call(P2->V[5], {(T1 = Get(P0->V[0], A.id_), Truthy(T1) ? T1 : P0->V[0])});
}

/* line 3902 */
static FVal F_fn_670(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	FEnvPtr E2133 = NewEnv(P0, 1);
	E2133->V[0] = C[0];
	return Obj({{A.label_, (T1 = Get(E2133->V[0], A.title_), Truthy(T1) ? T1 : Do(F_words, {(T2 = Get(E2133->V[0], A.id_), Truthy(T2) ? T2 : E2133->V[0])}))}, {A.on_, FVal((Same((T3 = Get(E2133->V[0], A.id_), Truthy(T3) ? T3 : E2133->V[0]), P1->V[4])))}, {A.act_, Fn(F_act_14, E2133)}});
}

/* line 3902 */
static FVal F_fn_669(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	return Send((T2 = (T1 = P0->V[0], IsNil(T1) ? FVal() : Get(T1, A.states_)), Truthy(T2) ? T2 : NewArr()), A.map_, {Fn(F_fn_670, P0)});
}

/* act, line 3903 */
static FVal F_act_15(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[5], {P0->V[0]});
}

/* line 3903 */
static FVal F_fn_672(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2136 = NewEnv(P0, 1);
	E2136->V[0] = C[0];
	return Obj({{A.label_, Do(F_title, {E2136->V[0]})}, {A.on_, FVal((Same(E2136->V[0], P0->V[4])))}, {A.act_, Fn(F_act_15, E2136)}});
}

/* line 3903 */
static FVal F_fn_671(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(P0->V[1], A.map_, {Fn(F_fn_672, P0)});
}

/* Token, line 3890 */
FVal F_Token(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E2109 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E2109->V[0] = Get(Q1, A.name_);
	E2109->V[1] = Get(Q1, A.type_);
	E2109->V[2] = Get(Q1, A.c_);
	E2109->V[3] = Get(Q1, A.set_);
	E2109->V[4] = GetAt(E2109->V[2], E2109->V[0]);
	E2109->V[5] = Fn(F_put_4, E2109);
	FVal follow_ = Fn(F_follow_2, E2109);
	if ((Truthy(GetAt(P->KINDS_, E2109->V[1])) && !Is(E2109->V[1], A.place_)))
	{
		return Do(F_html, {Tpl(112), P->Ref_, E2109->V[1], E2109->V[4], follow_});
	}
	if (Is(E2109->V[1], A.role_))
	{
		return Do(F_html, {Tpl(113), Do(F_tokMenu, {(T1 = GetAt(P->ROLES_, (Truthy(E2109->V[4]) ? E2109->V[4] : V(A.me_))), Truthy(T1) ? T1 : Do(F_words, {E2109->V[4]})), Fn(F_fn_658, E2109)})});
	}
	if (Is(E2109->V[1], A.share_))
	{
		return Do(F_html, {Tpl(114), P->SayNum_, E2109->V[4], E2109->V[5]});
	}
	if ((Is(E2109->V[1], A.number_) || Is(E2109->V[1], A.whole_)))
	{
		return Do(F_html, {Tpl(115), P->SayNum_, (IsNil(E2109->V[4]) ? FVal((Is(E2109->V[1], A.whole_) ? 1. : 0.)) : E2109->V[4]), Fn(F_fn_660, E2109), Do(F_words, {E2109->V[0]})});
	}
	if (Is(E2109->V[1], A.label_))
	{
		return Do(F_html, {Tpl(116), Do(F_tokMenu, {Do(F_words, {(Truthy(E2109->V[4]) ? E2109->V[4] : V(K[1477]))}), Fn(F_fn_661, E2109), Obj({{A.filter_, V(K[2131])}})})});
	}
	if (Is(E2109->V[1], A.tag_))
	{
		return Do(F_html, {Tpl(117), Do(F_tokMenu, {Do(F_words, {(Truthy(E2109->V[4]) ? E2109->V[4] : V(K[1477]))}), Fn(F_fn_663, E2109), Obj({{A.filter_, V(K[2132])}})})});
	}
	if (Is(E2109->V[1], A.place_))
	{
		return Do(F_html, {Tpl(118), Do(F_tokMenu, {Do(F_placeName, {(Truthy(E2109->V[4]) ? E2109->V[4] : V(K[5]))}), Fn(F_fn_665, E2109)})});
	}
	if (Is(E2109->V[1], A.node_))
	{
		FEnvPtr E2127 = NewEnv(E2109, 1);
		E2127->V[0] = Do(F_rec, {V(A.track_), Get(E2109->V[2], A.track_)});
		return Do(F_html, {Tpl(119), Do(F_tokMenu, {(T5 = (T2 = E2127->V[0], IsNil(T2) ? FVal() : (T3 = Get(T2, A.nodes_), IsNil(T3) ? FVal() : (T4 = GetAt(T3, E2109->V[4]), IsNil(T4) ? FVal() : Get(T4, A.title_)))), Truthy(T5) ? T5 : Do(F_words, {(Truthy(E2109->V[4]) ? E2109->V[4] : V(K[1477]))})), Fn(F_fn_667, E2127), Obj({{A.filter_, V(K[2134])}})})});
	}
	if (Is(E2109->V[1], A.state_))
	{
		FEnvPtr E2131 = NewEnv(E2109, 1);
		E2131->V[0] = Do(F_rec, {V(A.object_), Get(E2109->V[2], A.object_)});
		return Do(F_html, {Tpl(120), Do(F_tokMenu, {Do(F_words, {(Truthy(E2109->V[4]) ? E2109->V[4] : V(K[1477]))}), Fn(F_fn_669, E2131)})});
	}
	if (IsArr(E2109->V[1]))
	{
		return Do(F_html, {Tpl(121), Do(F_tokMenu, {Do(F_words, {E2109->V[4]}), Fn(F_fn_671, E2109)})});
	}
	return Do(F_html, {Tpl(122), ToText((IsNil(E2109->V[4]) ? V(K[5]) : E2109->V[4]))});
}

/* put, line 3907 */
static FVal F_put_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	const FVal& x_ = C[1];
	FVal n_ = FObjB().Spread(P0->V[0]).End();
	for (FKeyIter Q1(P->OPS_); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			(Del(n_, k_));
		}
	}
	Put(n_, o_, x_);
	Call(P0->V[1], {n_});
	return FVal();
}

/* act, line 3908 */
static FVal F_act_16(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {P0->V[0], (IsNil(P1->V[3]) ? FVal(1.) : P1->V[3])});
}

/* line 3908 */
static FVal F_fn_674(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2142 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E2142->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Obj({{A.label_, Do(F_title, {t_})}, {A.on_, FVal((Same(E2142->V[0], P0->V[2])))}, {A.act_, Fn(F_act_16, E2142)}});
}

/* act, line 3908 */
static FVal F_act_17(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {P0->V[2], FVal(5.)});
}

/* act, line 3908 */
static FVal F_act_18(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {P0->V[2], Obj({{A.ask_, V(A.attribute_amount_)}, {A.attribute_, Get(P0->V[0], A.attribute_)}, {A.of_, V(A.target_)}, {A.plus_, FVal(0.)}})});
}

/* line 3908 */
static FVal F_fn_673(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return FArrB().Spread(Send(Entries(P->OPS_), A.map_, {Fn(F_fn_674, P0)})).Spread((Is(Get(P0->V[0], A.ask_), A.attribute_amount_) ? Arr({V(K[190]), (Truthy(Do(F_isObj, {P0->V[3]})) ? Obj({{A.label_, V(K[2136])}, {A.icon_, V(A.hash_)}, {A.act_, Fn(F_act_17, P0)}}) : Obj({{A.label_, V(K[2137])}, {A.icon_, V(A.users_)}, {A.sub_, V(K[2138])}, {A.act_, Fn(F_act_18, P0)}}))}) : NewArr())).End();
}

/* line 3908 */
static FVal F_fn_675(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Call(P0->V[4], {P0->V[2], FObjB().Spread(P0->V[3]).Set(A.attribute_, x_).End()});
}

/* line 3908 */
static FVal F_fn_676(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Call(P0->V[4], {P0->V[2], x_});
}

/* line 3908 */
static FVal F_fn_677(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Call(P0->V[4], {P0->V[2], FObjB().Spread(P0->V[3]).Set(A.plus_, x_).End()});
}

/* line 3908 */
static FVal F_fn_678(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Call(P0->V[4], {P0->V[2], x_});
}

/* Compare, line 3906 */
FVal F_Compare(const FCall& C)
{
	FVal T1;
	FEnvPtr E2138 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E2138->V[0] = Get(Q1, A.c_);
	E2138->V[1] = Get(Q1, A.set_);
	E2138->V[2] = Do(F_opOf, {E2138->V[0]});
	E2138->V[3] = GetAt(E2138->V[0], E2138->V[2]);
	E2138->V[4] = Fn(F_put_5, E2138);
	return Do(F_html, {Tpl(123), Do(F_tokMenu, {GetAt(P->OPS_, E2138->V[2]), Fn(F_fn_673, E2138)}), (Truthy(Do(F_isObj, {E2138->V[3]})) ? Do(F_html, {Tpl(124), P->Ref_, Get(E2138->V[3], A.attribute_), Fn(F_fn_675, E2138), Do(F_html, {Tpl(125), P->Token_, E2138->V[3], Fn(F_fn_676, E2138)}), Do(F_html, {Tpl(126), P->SayNum_, (T1 = Get(E2138->V[3], A.plus_), Truthy(T1) ? T1 : FVal(0.)), Fn(F_fn_677, E2138)})}) : Do(F_html, {Tpl(127), P->SayNum_, (IsNil(E2138->V[3]) ? FVal(1.) : E2138->V[3]), Fn(F_fn_678, E2138)}))});
}

/* line 3911 */
static FVal F_fn_680(const FCall& C)
{
	const FVal& x_ = C[0];
	return Send(x_, A.toUpperCase_, {});
}

/* line 3911 */
static FVal F_fn_679(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	FVal m_ = Send(Rx(45), A.exec_, {p_});
	if (!Truthy(m_))
	{
		return (Truthy(i_) ? p_ : Send(p_, A.replace_, {Rx(9), Fn(F_fn_680, P0)}));
	}
	return (Is(GetAt(m_, 1.), A.cmp_) ? Do(F_html, {Tpl(129), P->Compare_, i_, P0->V[1], P0->V[2]}) : Do(F_html, {Tpl(130), P->Token_, i_, GetAt(m_, 1.), GetAt(Get(P0->V[0], A.args_), GetAt(m_, 1.)), P0->V[1], P0->V[2]}));
}

/* Sentence, line 3910 */
FVal F_Sentence(const FCall& C)
{
	FEnvPtr E2150 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	FVal say_ = Get(Q1, A.say_);
	E2150->V[0] = Get(Q1, A.spec_);
	E2150->V[1] = Get(Q1, A.c_);
	E2150->V[2] = Get(Q1, A.set_);
	return Do(F_html, {Tpl(128), Send(Send(say_, A.split_, {Rx(44)}), A.map_, {Fn(F_fn_679, E2150)})});
}

/* line 3918 */
static FVal F_fn_681(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Do(F_askMenu, {P0->V[0]}), Obj({{A.filter_, V(K[2150])}})});
}

/* line 3920 */
static FVal F_fn_682(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	if (!Truthy(n_))
	{
		return Call(P0->V[0], {FVal()});
	}
	FVal list_ = (T1 = Get(n_, A.all_), Truthy(T1) ? T1 : Get(n_, A.any_));
	if ((Truthy(list_) && !Truthy(LenN(list_))))
	{
		return Call(P0->V[0], {FVal()});
	}
	Call(P0->V[0], {(((Truthy(Get(n_, A.all_)) && (LenN(Get(n_, A.all_)) == 1.)) && Truthy(P0->V[1])) ? GetAt(Get(n_, A.all_), 0.) : n_)});
	return FVal();
}

/* CondEdit, line 3916 */
FVal F_CondEdit(const FCall& C)
{
	FVal T1;
	FEnvPtr E2161 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	FVal value_ = Get(Q1, A.value_);
	E2161->V[0] = Get(Q1, A.set_);
	FVal x_ = Get(Q1, A.x_);
	FVal root_ = Get(Q1, A.root_);
	if (IsUndef(root_)) root_ = FVal(true);
	FVal c_ = (IsArr(value_) ? Obj({{A.all_, value_}}) : value_);
	if (!Truthy(c_))
	{
		return Do(F_html, {Tpl(131), Fn(F_fn_681, E2161), Do(F_icon, {V(A.plus_), V(A.s_)})});
	}
	E2161->V[1] = (T1 = (Truthy(root_) ? FVal(!Truthy(Get(c_, A.all_))) : root_), Truthy(T1) ? FVal(!Truthy(Get(c_, A.any_))) : T1);
	FVal group_ = (Truthy(E2161->V[1]) ? Obj({{A.all_, Arr({c_})}}) : c_);
	return Do(F_html, {Tpl(132), P->CondNode_, group_, x_, Fn(F_fn_682, E2161)});
}

/* put, line 3924 */
static FVal F_put_6(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& l_ = C[0];
	return Call(P1->V[1], {FObjB().SetAt(P0->V[0], l_).End()});
}

/* act, line 3926 */
static FVal F_act_19(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[1], {Obj({{A.all_, P0->V[1]}})});
}

/* act, line 3926 */
static FVal F_act_20(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[1], {Obj({{A.any_, P0->V[1]}})});
}

/* act, line 3926 */
static FVal F_act_21(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[1], {Null});
}

/* line 3926 */
static FVal F_fn_683(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return FArrB().Add(Obj({{A.label_, V(K[2157])}, {A.sub_, V(K[2159])}, {A.on_, FVal(Is(P0->V[0], A.all_))}, {A.act_, Fn(F_act_19, P0)}})).Add(Obj({{A.label_, V(K[2158])}, {A.sub_, V(K[2160])}, {A.on_, FVal(Is(P0->V[0], A.any_))}, {A.act_, Fn(F_act_20, P0)}})).Spread((!Truthy(P1->V[3]) ? Arr({V(K[190]), Obj({{A.label_, V(K[2161])}, {A.icon_, V(A.trash_)}, {A.danger_, FVal(true)}, {A.act_, Fn(F_act_21, P0)}})}) : NewArr())).End();
}

/* line 3927 */
static FVal F_fn_686(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& o_ = C[0];
	const FVal& n2_ = C[1];
	return ((Same(n2_, P1->V[0])) ? P0->V[0] : o_);
}

/* line 3927 */
static FVal F_fn_687(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& __ = C[0];
	const FVal& n2_ = C[1];
	return FVal((!Same(n2_, P1->V[0])));
}

/* line 3927 */
static FVal F_fn_685(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E2172 = NewEnv(P0, 1);
	E2172->V[0] = C[0];
	return Call(P1->V[2], {(Truthy(E2172->V[0]) ? Send(P1->V[1], A.map_, {Fn(F_fn_686, E2172)}) : Send(P1->V[1], A.filter_, {Fn(F_fn_687, E2172)}))});
}

/* line 3927 */
static FVal F_fn_684(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E2171 = NewEnv(P0, 1);
	const FVal& q_ = C[0];
	E2171->V[0] = C[1];
	return Do(F_html, {Tpl(135), P->CondNode_, E2171->V[0], q_, P1->V[2], Fn(F_fn_685, E2171)});
}

/* line 3928 */
static FVal F_fn_689(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return Call(P0->V[2], {FArrB().Spread(P0->V[1]).Add(q_).End()});
}

/* act, line 3928 */
static FVal F_act_22(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[2], {FArrB().Spread(P0->V[1]).Add(Obj({{A.any_, Arr({FObjB().Set(A.ask_, V(A.item_count_)).Spread(Do(F_fit, {Get(Get(P->QUESTIONS_, A.item_count_), A.def_)})).End()})}})).End()});
}

/* act, line 3928 */
static FVal F_act_23(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[2], {FArrB().Spread(P0->V[1]).Add(Obj({{A.all_, Arr({FObjB().Set(A.ask_, V(A.item_count_)).Spread(Do(F_fit, {Get(Get(P->QUESTIONS_, A.item_count_), A.def_)})).End()})}})).End()});
}

/* line 3928 */
static FVal F_fn_688(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), FArrB().Spread(Do(F_askMenu, {Fn(F_fn_689, P0)})).Add(V(K[190])).Add(Obj({{A.label_, V(K[2162])}, {A.icon_, V(A.branch_)}, {A.act_, Fn(F_act_22, P0)}})).Add(Obj({{A.label_, V(K[2163])}, {A.icon_, V(A.layers_)}, {A.act_, Fn(F_act_23, P0)}})).End(), Obj({{A.filter_, V(K[2150])}})});
}

/* line 3931 */
static FVal F_fn_690(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return Call(P0->V[1], {(Truthy(n_) ? Obj({{A.not_, n_}}) : Null)});
}

/* put, line 3933 */
static FVal F_put_7(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return Call(P0->V[1], {(Truthy(P0->V[4]) ? Obj({{A.not_, n_}}) : n_)});
}

/* act, line 3935 */
static FVal F_act_24(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[1], {(Truthy(P1->V[4]) ? P1->V[5] : Obj({{A.not_, P1->V[5]}}))});
}

/* line 3935 */
static FVal F_fn_692(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_menu, {Get(P0->V[0], A.target_), Do(F_askMenu, {P1->V[6]}), Obj({{A.filter_, V(K[2150])}})});
}

/* act, line 3935 */
static FVal F_act_25(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(W.setTimeout_, {Fn(F_fn_692, P0)});
}

/* act, line 3935 */
static FVal F_act_26(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[1], {Obj({{A.any_, Arr({P1->V[0]})}})});
}

/* act, line 3935 */
static FVal F_act_27(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[1], {Null});
}

/* line 3935 */
static FVal F_fn_691(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2181 = NewEnv(P0, 1);
	E2181->V[0] = C[0];
	return Do(F_menu, {Get(E2181->V[0], A.currentTarget_), Arr({Obj({{A.label_, (Truthy(P0->V[4]) ? V(K[2173]) : V(K[2174]))}, {A.icon_, (Truthy(P0->V[4]) ? V(A.check_) : V(A.x_))}, {A.act_, Fn(F_act_24, E2181)}}), Obj({{A.label_, V(K[2175])}, {A.icon_, V(A.refresh_)}, {A.act_, Fn(F_act_25, E2181)}}), Obj({{A.label_, V(K[2176])}, {A.icon_, V(A.branch_)}, {A.act_, Fn(F_act_26, E2181)}}), V(K[190]), Obj({{A.label_, V(A.Remove_)}, {A.icon_, V(A.trash_)}, {A.danger_, FVal(true)}, {A.act_, Fn(F_act_27, E2181)}})})});
}

/* CondNode, line 3922 */
FVal F_CondNode(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E2164 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E2164->V[0] = Get(Q1, A.c_);
	E2164->V[1] = Get(Q1, A.set_);
	E2164->V[2] = Get(Q1, A.x_);
	E2164->V[3] = Get(Q1, A.root_);
	if ((Truthy(Get(E2164->V[0], A.all_)) || Truthy(Get(E2164->V[0], A.any_))))
	{
		FEnvPtr E2165 = NewEnv(E2164, 3);
		E2165->V[0] = (Truthy(Get(E2164->V[0], A.all_)) ? V(A.all_) : V(A.any_));
		E2165->V[1] = GetAt(E2164->V[0], E2165->V[0]);
		FVal j_ = (Truthy(E2164->V[2]) ? Do(F_judge, {E2164->V[0], E2164->V[2]}) : Null);
		E2165->V[2] = Fn(F_put_6, E2165);
		return Do(F_html, {Tpl(133), Do(F_cx, {V(A.cgroup_), (Truthy(E2164->V[3]) ? V(A.root_) : E2164->V[3])}), Obj({{K[235], (Is(E2165->V[0], A.any_) ? V(K[387]) : V(K[2155]))}}), ((((LenN(E2165->V[1]) > 1.) || !Truthy(E2164->V[3])) || Is(E2165->V[0], A.any_)) ? Do(F_html, {Tpl(134), (T1 = (!Truthy(E2164->V[3]) ? E2164->V[2] : FVal(false)), Truthy(T1) ? Do(F_lamp, {Get(j_, A.t_)}) : T1), Do(F_tokMenu, {(Is(E2165->V[0], A.all_) ? V(K[2157]) : V(K[2158])), Fn(F_fn_683, E2165)})}) : FVal(false)), Send(E2165->V[1], A.map_, {Fn(F_fn_684, E2165)}), Fn(F_fn_688, E2165), Do(F_icon, {V(A.plus_), V(A.s_)})});
	}
	E2164->V[4] = FVal(!!Truthy(Get(E2164->V[0], A.not_)));
	E2164->V[5] = (Truthy(E2164->V[4]) ? Get(E2164->V[0], A.not_) : E2164->V[0]);
	FVal spec_ = GetAt(P->QUESTIONS_, Get(E2164->V[5], A.ask_));
	FVal j_ = (Truthy(E2164->V[2]) ? Do(F_judge, {E2164->V[0], E2164->V[2]}) : Null);
	if ((Truthy(E2164->V[4]) && (Truthy(Get(E2164->V[5], A.all_)) || Truthy(Get(E2164->V[5], A.any_)))))
	{
		return Do(F_html, {Tpl(136), P->CondNode_, E2164->V[5], E2164->V[2], Fn(F_fn_690, E2164)});
	}
	if (!Truthy(spec_))
	{
		return Do(F_html, {Tpl(137), Do(F_words, {(T2 = Get(E2164->V[5], A.ask_), Truthy(T2) ? T2 : V(K[5]))})});
	}
	E2164->V[6] = Fn(F_put_7, E2164);
	FVal say_ = ((Truthy(E2164->V[4]) && Truthy(Get(spec_, A.not_))) ? Get(spec_, A.not_) : Get(spec_, A.say_));
	return Do(F_html, {Tpl(138), Get(spec_, A.mod_), (Truthy(E2164->V[2]) ? Do(F_lamp, {Get(j_, A.t_)}) : E2164->V[2]), (T3 = (Truthy(E2164->V[4]) ? FVal(!Truthy(Get(spec_, A.not_))) : E2164->V[4]), Truthy(T3) ? Do(F_html, {Tpl(139)}) : T3), P->Sentence_, say_, spec_, E2164->V[5], E2164->V[6], (T5 = (T4 = (Truthy(E2164->V[2]) ? FVal(!IsUndef(Get(j_, A.have_))) : E2164->V[2]), Truthy(T4) ? FVal(IsType(Get(j_, A.have_), A.number_)) : T4), Truthy(T5) ? Do(F_html, {Tpl(140), Do(F_fmt, {Get(j_, A.have_)})}) : T5), Fn(F_fn_691, E2164), Do(F_icon, {V(A.more_)})});
}

/* line 3940 */
static FVal F_fn_693(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	const FVal& k_ = C[1];
	return ((Same(k_, P0->V[0])) ? P0->V[1] : o_);
}

/* line 3940 */
static FVal F_fn_694(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& __ = C[0];
	const FVal& k_ = C[1];
	return FVal((!Same(k_, P0->V[0])));
}

/* put, line 3940 */
static FVal F_put_8(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2191 = NewEnv(P0, 2);
	E2191->V[0] = C[0];
	E2191->V[1] = C[1];
	return Call(P0->V[1], {(Truthy(E2191->V[1]) ? Send(P0->V[0], A.map_, {Fn(F_fn_693, E2191)}) : Send(P0->V[0], A.filter_, {Fn(F_fn_694, E2191)}))});
}

/* shift, line 3941 */
static FVal F_shift_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& i_ = C[0];
	const FVal& d_ = C[1];
	FVal l_ = FArrB().Spread(P0->V[0]).End();
	const FVal Q1 = Send(l_, A.splice_, {i_, FVal(1.)});
	const FVal Q2 = AsList(Q1);
	FVal a_ = ItemAt(Q2, 0);
	Send(l_, A.splice_, {Do(F_clamp, {(Add(i_, d_)), FVal(0.), FVal(LenN(l_))}), FVal(0.), a_});
	Call(P0->V[1], {l_});
	return FVal();
}

/* line 3943 */
static FVal F_fn_696(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	return (Truthy(n_) ? Call(P1->V[6], {P0->V[0], FObjB().Spread(P0->V[1]).Set(A.when_, n_).End()}) : Call(P1->V[6], {P0->V[0], Null}));
}

/* line 3943 */
static FVal F_fn_697(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[6], {P0->V[0], Null});
}

/* line 3944 */
static FVal F_fn_698(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	return Call(P1->V[6], {P0->V[0], FObjB().Spread(P0->V[1]).Set(A.then_, n_).End()});
}

/* line 3944 */
static FVal F_fn_699(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	return Call(P1->V[6], {P0->V[0], FObjB().Spread(P0->V[1]).Set(A.else_, n_).End()});
}

/* line 3946 */
static FVal F_fn_700(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	return Call(P1->V[6], {P0->V[0], n_});
}

/* line 3947 */
static FVal F_fn_702(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& n_ = C[0];
	return Call(P2->V[6], {P1->V[0], FObjB().Spread(P1->V[1]).Set(A.inputs_, FObjB().Spread(Get(P1->V[1], A.inputs_)).SetAt(P0->V[0], n_).End()).End()});
}

/* line 3947 */
static FVal F_fn_701(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2201 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E2201->V[0] = ItemAt(Q1, 0);
	FVal v_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(146), E2201->V[0], Do(F_words, {E2201->V[0]}), (IsType(v_, A.number_) ? Do(F_html, {Tpl(147), P->SayNum_, v_, Fn(F_fn_702, E2201), Do(F_words, {E2201->V[0]})}) : Do(F_html, {Tpl(148), Do(F_amountText, {v_})}))});
}

/* line 3948 */
static FVal F_fn_703(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	return Call(P1->V[6], {P0->V[0], FObjB().Spread(P0->V[1]).Set(A.plan_, n_).End()});
}

/* act, line 3950 */
static FVal F_act_28(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[7], {P0->V[0], FVal((-1.))});
}

/* act, line 3950 */
static FVal F_act_29(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[7], {P0->V[0], FVal(1.)});
}

/* act, line 3950 */
static FVal F_act_30(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[1], {FArrB().Spread(Send(P1->V[0], A.slice_, {FVal(0.), (Add(P0->V[0], FVal(1.)))})).Add(Do(F_clone, {P0->V[1]})).Spread(Send(P1->V[0], A.slice_, {(Add(P0->V[0], FVal(1.)))})).End()});
}

/* act, line 3950 */
static FVal F_act_31(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal Q1 = P0->V[1];
	FVal s_ = Get(Q1, A.set_);
	FVal b_ = Omit(Q1, {A.set_});
	Call(P1->V[6], {P0->V[0], FObjB().Spread(b_).Set(A.add_, FVal(1.)).End()});
	return FVal();
}

/* act, line 3950 */
static FVal F_act_32(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal Q1 = P0->V[1];
	FVal s_ = Get(Q1, A.add_);
	FVal b_ = Omit(Q1, {A.add_});
	Call(P1->V[6], {P0->V[0], FObjB().Spread(b_).Set(A.set_, FVal(1.)).End()});
	return FVal();
}

/* act, line 3950 */
static FVal F_act_33(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[6], {P0->V[0], Null});
}

/* line 3950 */
static FVal F_fn_704(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), FArrB().Add(Obj({{A.label_, V(K[2204])}, {A.icon_, V(A.up_)}, {A.disabled_, FVal(!Truthy(P0->V[0]))}, {A.act_, Fn(F_act_28, P0)}})).Add(Obj({{A.label_, V(K[2205])}, {A.icon_, V(A.down_)}, {A.disabled_, FVal((Same(P0->V[0], FVal((LenN(P1->V[0]) - 1.)))))}, {A.act_, Fn(F_act_29, P0)}})).Add(Obj({{A.label_, V(A.Duplicate_)}, {A.icon_, V(A.copy_)}, {A.act_, Fn(F_act_30, P0)}})).Spread((Is(Get(P0->V[1], A.do_), A.rule_fact_) ? Arr({(!IsUndef(Get(P0->V[1], A.set_)) ? Obj({{A.label_, V(K[2206])}, {A.icon_, V(A.plus_)}, {A.act_, Fn(F_act_31, P0)}}) : Obj({{A.label_, V(K[2207])}, {A.icon_, V(A.target_)}, {A.act_, Fn(F_act_32, P0)}}))}) : NewArr())).Add(V(K[190])).Add(Obj({{A.label_, V(A.Remove_)}, {A.icon_, V(A.trash_)}, {A.danger_, FVal(true)}, {A.act_, Fn(F_act_33, P0)}})).End()});
}

/* line 3942 */
static FVal F_fn_695(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E2195 = NewEnv(P0, 2);
	const FVal& raw_ = C[0];
	E2195->V[0] = C[1];
	E2195->V[1] = (IsType(raw_, A.string_) ? Obj({{A.do_, raw_}}) : raw_);
	FVal p_ = (Add(P0->V[3], E2195->V[0]));
	FVal m_ = (T1 = P0->V[4], IsNil(T1) ? FVal() : GetAt(T1, p_));
	if (Truthy(Get(E2195->V[1], A.when_)))
	{
		return Do(F_html, {Tpl(142), E2195->V[0], (Add(E2195->V[0], FVal(1.))), Do(F_icon, {V(A.branch_), V(A.s_)}), P->CondEdit_, Get(E2195->V[1], A.when_), P0->V[2], Fn(F_fn_696, E2195), Fn(F_fn_697, E2195), Do(F_icon, {V(A.trash_)}), P->PlanEdit_, (T2 = Get(E2195->V[1], A.then_), Truthy(T2) ? T2 : NewArr()), Fn(F_fn_698, E2195), P0->V[2], (Add(p_, V(K[1546]))), P0->V[4], P->PlanEdit_, (T3 = Get(E2195->V[1], A.else_), Truthy(T3) ? T3 : NewArr()), Fn(F_fn_699, E2195), P0->V[2], (Add(p_, V(K[1547]))), P0->V[4]});
	}
	FVal spec_ = GetAt(P->ACTIONS_, Get(E2195->V[1], A.do_));
	if (!Truthy(spec_))
	{
		return Do(F_html, {Tpl(143), E2195->V[0], Do(F_words, {Get(E2195->V[1], A.do_)})});
	}
	return Do(F_html, {Tpl(144), E2195->V[0], Get(spec_, A.mod_), (Add(E2195->V[0], FVal(1.))), Do(F_icon, {Get(GetAt(P->MOD_, Get(spec_, A.mod_)), A.icon_), V(A.s_)}), P->Sentence_, ((Is(Get(E2195->V[1], A.do_), A.rule_fact_) && !IsUndef(Get(E2195->V[1], A.set_))) ? V(K[2196]) : Get(spec_, A.say_)), (Is(Get(E2195->V[1], A.do_), A.rule_fact_) ? Obj({{A.args_, FObjB().Spread(Get(spec_, A.args_)).Set(A.set_, V(A.number_)).End()}}) : spec_), E2195->V[1], Fn(F_fn_700, E2195), (T4 = (Is(Get(E2195->V[1], A.do_), A.effect_apply_) ? Get(E2195->V[1], A.inputs_) : FVal(false)), Truthy(T4) ? Do(F_html, {Tpl(145), Send(Entries(Get(E2195->V[1], A.inputs_)), A.map_, {Fn(F_fn_701, E2195)})}) : T4), (Is(Get(E2195->V[1], A.do_), A.rule_later_) ? Do(F_html, {Tpl(149), P->PlanEdit_, (T5 = Get(E2195->V[1], A.plan_), Truthy(T5) ? T5 : NewArr()), Fn(F_fn_703, E2195)}) : FVal(false)), (Truthy(m_) ? Do(F_html, {Tpl(150), Do(F_cx, {V(A.mono_), (Truthy(Get(m_, A.ok_)) ? V(A.live_) : V(A.bad_))}), (Truthy(Get(m_, A.ok_)) ? (!IsUndef(Get(m_, A.before_)) ? Cat({Do(F_fmt, {Get(m_, A.before_)}), V(K[1717]), Do(F_fmt, {Get(m_, A.after_)})}) : V(A.done_)) : Get(m_, A.why_))}) : m_), Fn(F_fn_704, E2195), Do(F_icon, {V(A.more_)})});
}

/* line 3951 */
static FVal F_fn_706(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return Call(P0->V[1], {FArrB().Spread(P0->V[0]).Add(a_).End()});
}

/* act, line 3951 */
static FVal F_act_34(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[1], {FArrB().Spread(P0->V[0]).Add(Obj({{A.when_, FObjB().Set(A.ask_, V(A.rule_fact_)).Spread(Do(F_fit, {Get(Get(P->QUESTIONS_, A.rule_fact_), A.def_)})).End()}, {A.then_, NewArr()}, {A.else_, NewArr()}})).End()});
}

/* line 3951 */
static FVal F_fn_705(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), FArrB().Spread(Do(F_doMenu, {Fn(F_fn_706, P0)})).Spread((Truthy(P0->V[5]) ? NewArr() : Arr({V(K[190]), Obj({{A.label_, V(K[2208])}, {A.icon_, V(A.branch_)}, {A.sub_, V(K[2209])}, {A.act_, Fn(F_act_34, P0)}})}))).End(), Obj({{A.filter_, V(K[2210])}})});
}

/* PlanEdit, line 3939 */
FVal F_PlanEdit(const FCall& C)
{
	FEnvPtr E2190 = NewEnv(nullptr, 8);
	const FVal Q1 = C[0];
	E2190->V[0] = Get(Q1, A.value_);
	if (IsUndef(E2190->V[0])) E2190->V[0] = NewArr();
	E2190->V[1] = Get(Q1, A.set_);
	E2190->V[2] = Get(Q1, A.x_);
	E2190->V[3] = Get(Q1, A.path_);
	if (IsUndef(E2190->V[3])) E2190->V[3] = V(K[5]);
	E2190->V[4] = Get(Q1, A.marks_);
	E2190->V[5] = Get(Q1, A.noBranch_);
	FVal add_ = Get(Q1, A.add_);
	if (IsUndef(add_)) add_ = V(K[2177]);
	E2190->V[6] = Fn(F_put_8, E2190);
	E2190->V[7] = Fn(F_shift_1, E2190);
	return Do(F_html, {Tpl(141), Send(E2190->V[0], A.map_, {Fn(F_fn_695, E2190)}), Fn(F_fn_705, E2190), Do(F_icon, {V(A.plus_), V(A.s_)}), add_});
}

/* line 3955 */
static FVal F_fn_707(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10;
	const FVal& a_ = C[0];
	const FVal& i_ = C[1];
	FVal spec_ = (T1 = GetAt(P->ACTIONS_, Get(a_, A.do_)), Truthy(T1) ? T1 : NewObj());
	FVal kind_ = GetAt(Obj({{A.item_give_, V(A.item_)}, {A.item_take_, V(A.item_)}, {A.loot_roll_, V(A.loot_)}, {A.effect_apply_, V(A.effect_)}, {A.quest_start_, V(A.quest_)}, {A.rule_fact_, V(A.fact_)}, {A.progression_grant_, V(A.track_)}, {A.progression_discover_, V(A.track_)}, {A.dialogue_start_, V(A.dialogue_)}}), Get(a_, A.do_));
	FVal id_ = GetAt(a_, kind_);
	FVal r_ = (Truthy(kind_) ? Do(F_rec, {kind_, id_}) : kind_);
	return Do(F_html, {Tpl(152), i_, Get(spec_, A.mod_), (Truthy(kind_) ? (Add((Add(kind_, V(K[31]))), id_)) : FVal()), (Truthy(kind_) ? Do(F_html, {Tpl(153), Cat({V(K[2213]), FVal((Num(P0->V[0]) - 4.)), V(K[2214]), FVal((Num(P0->V[0]) - 4.)), V(K[2215])}), P->RecArt_, kind_, r_, FVal((Num(P0->V[0]) - 4.))}) : Do(F_icon, {V(A.bolt_), V(A.s_)})), (Is(Get(a_, A.do_), A.rule_fact_) ? Cat({(T3 = (T2 = r_, IsNil(T2) ? FVal() : Get(T2, A.title_)), Truthy(T3) ? T3 : id_), V(K[6]), (!IsUndef(Get(a_, A.set_)) ? (Add(V(K[2216]), Get(a_, A.set_))) : Do(F_signed, {Get(a_, A.add_)}))}) : (T4 = ((Gt(Get(a_, A.count_), 1.)) ? (Add(Do(F_fmt, {Get(a_, A.count_)}), V(K[6]))) : V(K[5])), Add(T4, (Truthy(Get(a_, A.node_)) ? (T8 = (T5 = r_, IsNil(T5) ? FVal() : (T6 = Get(T5, A.nodes_), IsNil(T6) ? FVal() : (T7 = GetAt(T6, Get(a_, A.node_)), IsNil(T7) ? FVal() : Get(T7, A.title_)))), Truthy(T8) ? T8 : Get(a_, A.node_)) : (T10 = (T9 = r_, IsNil(T9) ? FVal() : Get(T9, A.title_)), Truthy(T10) ? T10 : Do(F_planText, {a_}))))))});
}

/* RewardChips, line 3954 */
FVal F_RewardChips(const FCall& C)
{
	FEnvPtr E2214 = NewEnv(nullptr, 1);
	const FVal Q1 = C[0];
	FVal actions_ = Get(Q1, A.actions_);
	if (IsUndef(actions_)) actions_ = NewArr();
	E2214->V[0] = Get(Q1, A.size_);
	if (IsUndef(E2214->V[0])) E2214->V[0] = FVal(22.);
	return Do(F_html, {Tpl(151), Send(actions_, A.map_, {Fn(F_fn_707, E2214)})});
}

/* line 3882 */
static FVal F_fn_709(const FCall& C)
{
	const FVal& k_ = C[0];
	return Do(F_all, {k_});
}

/* line 3882 */
static FVal F_fn_710(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return (T1 = Get(r_, A.tags_), Truthy(T1) ? T1 : NewArr());
}

/* line 3882 */
static FVal F_fn_708(const FCall& C)
{
	return Send(Do(F_uniq, {Send(Send(Arr({V(A.item_), V(A.effect_), V(A.quest_), V(A.action_)}), A.flatMap_, {Fn(F_fn_709, nullptr)}), A.flatMap_, {Fn(F_fn_710, nullptr)})}), A.sort_, {});
}

/* TAG_LIST, line 3882 */
FVal F_TAG_LIST(const FCall& C)
{
	return Do(F_once, {V(A.tags_), Fn(F_fn_708, nullptr)});
}

/* lamp, line 3883 */
FVal F_lamp(const FCall& C)
{
	const FVal& t_ = C[0];
	return Do(F_html, {Tpl(154), Do(F_cx, {V(A.lamp_), ((Same(t_, FVal(true))) ? V(A.yes_) : ((Same(t_, FVal(false))) ? V(A.no_) : (IsNull(t_) ? V(A.dunno_) : V(K[5]))))}), ((Same(t_, FVal(true))) ? V(K[2218]) : ((Same(t_, FVal(false))) ? V(K[2219]) : (IsNull(t_) ? V(K[2220]) : FVal())))});
}

/* line 3888 */
static FVal F_fn_711(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Call(P0->V[0], {}), P0->V[1]});
}

/* tokMenu, line 3888 */
FVal F_tokMenu(const FCall& C)
{
	FEnvPtr E2107 = NewEnv(nullptr, 2);
	const FVal& text_ = C[0];
	E2107->V[0] = C[1];
	E2107->V[1] = C[2];
	return Do(F_html, {Tpl(155), Fn(F_fn_711, E2107), text_});
}

/* line 3913 */
static FVal F_fn_712(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal d_ = ItemAt(Q1, 1);
	return FVal((Same(Get(d_, A.mod_), Get(P0->V[0], A.id_))));
}

/* byModule, line 3913 */
FVal F_byModule(const FCall& C)
{
	const FVal& list_ = C[0];
	const FVal& make_ = C[1];
	FVal out_ = NewArr();
	for (FIter Q1(P->MODULES_); Q1.Next();)
	{
		FEnvPtr E2154 = NewEnv(nullptr, 1);
		E2154->V[0] = Q1.Value;
		FVal mine_ = Send(Entries(list_), A.filter_, {Fn(F_fn_712, E2154)});
		if (!Truthy(LenN(mine_)))
		{
			continue;
		}
		Send(out_, A.push_, {Obj({{A.cap_, Get(E2154->V[0], A.title_)}})});
		for (FIter Q2(mine_); Q2.Next();)
		{
			const FVal Q3 = AsList(Q2.Value);
			FVal k_ = ItemAt(Q3, 0);
			FVal d_ = ItemAt(Q3, 1);
			{
				Send(out_, A.push_, {Call(make_, {k_, d_, E2154->V[0]})});
			}
		}
	}
	return out_;
}

/* act, line 3914 */
static FVal F_act_35(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[0], {FObjB().Set(A.ask_, P0->V[0]).Spread(Do(F_fit, {Do(F_clone, {Get(P0->V[1], A.def_)})})).End()});
}

/* line 3914 */
static FVal F_fn_713(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2159 = NewEnv(P0, 2);
	E2159->V[0] = C[0];
	E2159->V[1] = C[1];
	const FVal& m_ = C[2];
	return Obj({{A.label_, Get(E2159->V[1], A.label_)}, {A.icon_, Get(m_, A.icon_)}, {A.mod_, Get(m_, A.id_)}, {A.find_, Get(m_, A.title_)}, {A.act_, Fn(F_act_35, E2159)}});
}

/* askMenu, line 3914 */
FVal F_askMenu(const FCall& C)
{
	FEnvPtr E2158 = NewEnv(nullptr, 1);
	E2158->V[0] = C[0];
	return Do(F_byModule, {P->QUESTIONS_, Fn(F_fn_713, E2158)});
}

/* act, line 3937 */
static FVal F_act_36(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[0], {FObjB().Set(A.do_, P0->V[0]).Spread(Do(F_fit, {Do(F_clone, {Get(P0->V[1], A.def_)})})).End()});
}

/* line 3937 */
static FVal F_fn_714(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2188 = NewEnv(P0, 2);
	E2188->V[0] = C[0];
	E2188->V[1] = C[1];
	const FVal& m_ = C[2];
	return Obj({{A.label_, Get(E2188->V[1], A.label_)}, {A.icon_, Get(m_, A.icon_)}, {A.mod_, Get(m_, A.id_)}, {A.find_, Get(m_, A.title_)}, {A.act_, Fn(F_act_36, E2188)}});
}

/* doMenu, line 3937 */
FVal F_doMenu(const FCall& C)
{
	FEnvPtr E2187 = NewEnv(nullptr, 1);
	E2187->V[0] = C[0];
	return Do(F_byModule, {P->ACTIONS_, Fn(F_fn_714, E2187)});
}

/* views, line 3961 */
static FVal F_views_1(const FCall& C)
{
	return NewArr();
}

/* dock, line 3961 */
static FVal F_dock_1(const FCall& C)
{
	return NewArr();
}

/* studio, line 3961 */
FVal F_studio(const FCall& C)
{
	const FVal& id_ = C[0];
	const FVal& def_ = C[1];
	Put(P->STUDIO_, id_, FObjB().Set(A.views_, Fn(F_views_1, nullptr)).Set(A.dock_, Fn(F_dock_1, nullptr)).Spread(def_).End());
	return FVal();
}

/* line 3962 */
static FVal F_fn_715(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(GetAt(x_, 0.), P0->V[0])));
}

/* viewOf, line 3962 */
FVal F_viewOf(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E2219 = NewEnv(nullptr, 1);
	const FVal& mod_ = C[0];
	const FVal& kind_ = C[1];
	const FVal& r_ = C[2];
	FVal v_ = (T2 = (T1 = GetAt(P->STUDIO_, mod_), IsNil(T1) ? FVal() : Send(T1, A.views_, {kind_, r_})), Truthy(T2) ? T2 : NewArr());
	E2219->V[0] = GetAt(Get(Get(P->S_, A.ui_), A.view_), (Add((Add(mod_, V(K[27]))), kind_)));
	return (Truthy(Send(v_, A.some_, {Fn(F_fn_715, E2219)})) ? E2219->V[0] : (T3 = GetAt(v_, FVal(0.)), IsNil(T3) ? FVal() : GetAt(T3, FVal(0.))));
}

/* setView, line 3963 */
FVal F_setView(const FCall& C)
{
	const FVal& v_ = C[0];
	FVal c_ = Do(F_current, {});
	Put(Get(Get(P->S_, A.ui_), A.view_), (Add((Add(Get(Get(P->S_, A.ui_), A.module_), V(K[27]))), Get(c_, A.kind_))), v_);
	Do(F_saveLayout, {});
	Do(F_redrawAll, {});
	return FVal();
}

/* uiOf, line 3965 */
FVal F_uiOf(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& kind_ = C[0];
	const FVal& id_ = C[1];
	const FVal& init_ = C[2];
	FVal u_ = (T1 = Get(Get(P->S_, A.ui_), A.st_), T2 = (Add((Add((Add(V(K[2222]), kind_)), V(K[31]))), id_)), T3 = Get(T1, T2), Truthy(T3) ? T3 : Put(T1, T2, NewObj()));
	for (FKeyIter Q1(init_); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			if (!(Has(u_, k_)))
			{
				Put(u_, k_, GetAt(init_, k_));
			}
		}
	}
	return u_;
}

/* setUi, line 3966 */
FVal F_setUi(const FCall& C)
{
	const FVal& kind_ = C[0];
	const FVal& id_ = C[1];
	const FVal& patch_ = C[2];
	AssignAll({Do(F_uiOf, {kind_, id_}), patch_});
	Do(F_redrawAll, {});
	return FVal();
}

/* set, line 3973 */
static FVal F_set_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], P0->V[2], ((IsUndef(x_) || (((!Truthy(P0->V[6]) && (Same(x_, P0->V[4]))) && !IsUndef(P0->V[4])) && false)) ? FVal() : x_), (Add(V(K[2033]), Send(P0->V[3], A.toLowerCase_, {}))), P0->V[7]});
}

/* line 3973 */
static FVal F_fn_716(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.path_), P0->V[2])));
}

/* set, line 3974 */
static FVal F_set_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Call(P0->V[8], {(Truthy(P0->V[5]) ? FVal(JsRound(Num(x_))) : x_)});
}

/* line 3974 */
static FVal F_fn_717(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[8], {FVal()});
}

/* NumF, line 3972 */
FVal F_NumF(const FCall& C)
{
	FVal T1;
	FEnvPtr E2228 = NewEnv(nullptr, 9);
	const FVal Q1 = C[0];
	E2228->V[0] = Get(Q1, A.kind_);
	E2228->V[1] = Get(Q1, A.id_);
	E2228->V[2] = Get(Q1, A.path_);
	E2228->V[3] = Get(Q1, A.label_);
	E2228->V[4] = Get(Q1, A.def_);
	FVal unit_ = Get(Q1, A.unit_);
	FVal min_ = Get(Q1, A.min_);
	FVal max_ = Get(Q1, A.max_);
	FVal step_ = Get(Q1, A.step_);
	if (IsUndef(step_)) step_ = FVal(1.);
	E2228->V[5] = Get(Q1, A.whole_);
	FVal tip_ = Get(Q1, A.tip_);
	E2228->V[6] = Get(Q1, A.optional_);
	FVal ghost_ = Get(Q1, A.ghost_);
	FVal scale_ = Get(Q1, A.scale_);
	E2228->V[7] = Get(Q1, A.after_);
	FVal v_ = Do(F_getAt, {Do(F_rec, {E2228->V[0], E2228->V[1]}), E2228->V[2]});
	E2228->V[8] = Fn(F_set_3, E2228);
	FVal problem_ = Send(Do(F_problemsOf, {E2228->V[0], E2228->V[1]}), A.find_, {Fn(F_fn_716, E2228)});
	return Do(F_html, {Tpl(157), P->Field_, E2228->V[3], tip_, Obj({{A.value_, (T1 = (IsNil(v_) ? E2228->V[4] : v_), IsNil(T1) ? ghost_ : T1)}, {A.set_, Fn(F_set_4, E2228)}, {A.step_, step_}, {A.min_, min_}, {A.max_, max_}}), (((Truthy(E2228->V[6]) && !IsUndef(v_)) && !IsNull(v_)) ? Fn(F_fn_717, E2228) : Null), P->Num_, (Add(V(K[2238]), Send(E2228->V[2], A.replace_, {Rx(46), V(K[190])}))), (IsNil(v_) ? (Truthy(E2228->V[6]) ? Null : E2228->V[4]) : v_), (IsNil(ghost_) ? E2228->V[4] : ghost_), E2228->V[8], min_, max_, step_, unit_, E2228->V[5], E2228->V[6], (Truthy(E2228->V[6]) ? FVal(!IsNil(v_)) : E2228->V[6]), E2228->V[3], scale_, (Truthy(problem_) ? V(A.bad_) : V(K[5])), P->Field_, (Truthy(problem_) ? Do(F_html, {Tpl(158), Get(problem_, A.msg_)}) : problem_)});
}

/* line 3977 */
static FVal F_fn_718(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.path_), P0->V[2])));
}

/* line 3978 */
static FVal F_fn_719(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], P0->V[2], (Truthy(x_) ? x_ : (Is(P0->V[2], A.title_) ? V(K[5]) : FVal())), (Add(V(K[2033]), Send(P0->V[3], A.toLowerCase_, {})))});
}

/* TextF, line 3976 */
FVal F_TextF(const FCall& C)
{
	FVal T1;
	FEnvPtr E2233 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E2233->V[0] = Get(Q1, A.kind_);
	E2233->V[1] = Get(Q1, A.id_);
	E2233->V[2] = Get(Q1, A.path_);
	E2233->V[3] = Get(Q1, A.label_);
	FVal area_ = Get(Q1, A.area_);
	FVal tip_ = Get(Q1, A.tip_);
	FVal placeholder_ = Get(Q1, A.placeholder_);
	FVal mono_ = Get(Q1, A.mono_);
	FVal rows_ = Get(Q1, A.rows_);
	FVal v_ = (T1 = Do(F_getAt, {Do(F_rec, {E2233->V[0], E2233->V[1]}), E2233->V[2]}), Truthy(T1) ? T1 : V(K[5]));
	FVal problem_ = Send(Do(F_problemsOf, {E2233->V[0], E2233->V[1]}), A.find_, {Fn(F_fn_718, E2233)});
	return Do(F_html, {Tpl(159), P->Field_, E2233->V[3], tip_, (Truthy(area_) ? area_ : FVal(Is(E2233->V[2], A.icon_))), P->Text_, (Add(V(K[2238]), Send(E2233->V[2], A.replace_, {Rx(46), V(K[190])}))), v_, area_, rows_, mono_, placeholder_, E2233->V[3], Fn(F_fn_719, E2233), P->Field_, (Truthy(problem_) ? Do(F_html, {Tpl(160), Get(problem_, A.msg_)}) : problem_)});
}

/* line 3984 */
static FVal F_fn_720(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal p_ = Send(P->HOST_, A.pickAsset_, {P0->V[2]});
	if (Truthy(p_))
	{
		Do(F_setField, {P0->V[0], P0->V[1], V(A.icon_), p_, V(K[2246])});
	}
	return FVal();
}

/* line 3984 */
static FVal F_fn_721(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(P->HOST_, A.showAsset_, {P0->V[2]});
}

/* IconF, line 3982 */
FVal F_IconF(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E2236 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E2236->V[0] = Get(Q1, A.kind_);
	E2236->V[1] = Get(Q1, A.id_);
	E2236->V[2] = (T1 = Get(Do(F_rec, {E2236->V[0], E2236->V[1]}), A.icon_), Truthy(T1) ? T1 : V(K[5]));
	FVal there_ = (T2 = (Truthy(P->HOST_) ? E2236->V[2] : P->HOST_), Truthy(T2) ? Send(P->HOST_, A.hasAsset_, {E2236->V[2]}) : T2);
	return Do(F_html, {Tpl(161), P->TextF_, E2236->V[0], E2236->V[1], (Truthy(P->HOST_) ? Do(F_html, {Tpl(162), Fn(F_fn_720, E2236), Do(F_icon, {V(A.folder_), V(A.s_)}), (Truthy(there_) ? Do(F_html, {Tpl(163), Fn(F_fn_721, E2236), Do(F_icon, {V(A.search_), V(A.s_)})}) : (Truthy(E2236->V[2]) ? Do(F_html, {Tpl(164)}) : E2236->V[2]))}) : P->HOST_)});
}

/* line 3986 */
static FVal F_fn_724(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	Call(P0->V[0], {});
	Do(F_setField, {P1->V[0], P1->V[1], P1->V[2], GetAt(x_, (LenN(x_) - 1.)), (Add(V(K[2253]), P1->V[3]))});
	return FVal();
}

/* line 3986 */
static FVal F_fn_723(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2241 = NewEnv(P0, 1);
	const FVal Q1 = C[0];
	E2241->V[0] = Get(Q1, A.close_);
	return Do(F_html, {Tpl(166), P->TagPick_, (Truthy(P0->V[5]) ? Arr({P0->V[5]}) : NewArr()), P0->V[4], P0->V[3], Fn(F_fn_724, E2241)});
}

/* line 3986 */
static FVal F_fn_722(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_popover, {Get(e_, A.currentTarget_), Fn(F_fn_723, P0), Obj({{A.width_, FVal(230.)}})});
}

/* WordF, line 3986 */
FVal F_WordF(const FCall& C)
{
	FEnvPtr E2239 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E2239->V[0] = Get(Q1, A.kind_);
	E2239->V[1] = Get(Q1, A.id_);
	E2239->V[2] = Get(Q1, A.path_);
	FVal label_ = Get(Q1, A.label_);
	E2239->V[3] = Get(Q1, A.noun_);
	E2239->V[4] = Get(Q1, A.list_);
	FVal tip_ = Get(Q1, A.tip_);
	E2239->V[5] = Do(F_getAt, {Do(F_rec, {E2239->V[0], E2239->V[1]}), E2239->V[2]});
	return Do(F_html, {Tpl(165), P->Field_, label_, tip_, (Add(V(K[2238]), E2239->V[2])), label_, Fn(F_fn_722, E2239), Do(F_cx, {V(A.cut_), (!Truthy(E2239->V[5]) ? V(A.dim_) : FVal(false))}), (Truthy(E2239->V[5]) ? Do(F_title, {E2239->V[5]}) : V(K[280])), Do(F_icon, {V(A.down_)}), P->Field_});
}

/* line 3987 */
static FVal F_fn_725(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], P0->V[2], x_, (Add(V(K[2033]), Send(P0->V[3], A.toLowerCase_, {}))), P0->V[4]});
}

/* PickF, line 3987 */
FVal F_PickF(const FCall& C)
{
	FVal T1;
	FEnvPtr E2243 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E2243->V[0] = Get(Q1, A.kind_);
	E2243->V[1] = Get(Q1, A.id_);
	E2243->V[2] = Get(Q1, A.path_);
	E2243->V[3] = Get(Q1, A.label_);
	FVal options_ = Get(Q1, A.options_);
	FVal def_ = Get(Q1, A.def_);
	FVal tip_ = Get(Q1, A.tip_);
	E2243->V[4] = Get(Q1, A.after_);
	FVal v_ = (T1 = Do(F_getAt, {Do(F_rec, {E2243->V[0], E2243->V[1]}), E2243->V[2]}), IsNil(T1) ? def_ : T1);
	return Do(F_html, {Tpl(167), P->Field_, E2243->V[3], tip_, P->Pick_, (Add(V(K[2238]), Send(E2243->V[2], A.replace_, {Rx(46), V(K[190])}))), v_, options_, E2243->V[3], Fn(F_fn_725, E2243), P->Field_});
}

/* line 3988 */
static FVal F_fn_726(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& x_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], P0->V[2], ((Same(x_, P0->V[4])) ? FVal() : x_), (T1 = (Truthy(x_) ? V(K[2257]) : V(K[2258])), Add(T1, Send(P0->V[3], A.toLowerCase_, {}))), P0->V[5]});
}

/* SwitchF, line 3988 */
FVal F_SwitchF(const FCall& C)
{
	FVal T1;
	FEnvPtr E2245 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E2245->V[0] = Get(Q1, A.kind_);
	E2245->V[1] = Get(Q1, A.id_);
	E2245->V[2] = Get(Q1, A.path_);
	E2245->V[3] = Get(Q1, A.label_);
	FVal tip_ = Get(Q1, A.tip_);
	E2245->V[4] = Get(Q1, A.def_);
	if (IsUndef(E2245->V[4])) E2245->V[4] = FVal(false);
	E2245->V[5] = Get(Q1, A.after_);
	FVal v_ = (T1 = Do(F_getAt, {Do(F_rec, {E2245->V[0], E2245->V[1]}), E2245->V[2]}), IsNil(T1) ? E2245->V[4] : T1);
	return Do(F_html, {Tpl(168), P->Field_, E2245->V[3], tip_, P->Switch_, (Add(V(K[2238]), Send(E2245->V[2], A.replace_, {Rx(46), V(K[190])}))), v_, E2245->V[3], Fn(F_fn_726, E2245), P->Field_});
}

/* line 3989 */
static FVal F_fn_727(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.path_), P0->V[2])));
}

/* line 3989 */
static FVal F_fn_728(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], P0->V[2], x_, (Add(V(K[2033]), Send(P0->V[3], A.toLowerCase_, {}))), P0->V[4]});
}

/* RefF, line 3989 */
FVal F_RefF(const FCall& C)
{
	FEnvPtr E2247 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E2247->V[0] = Get(Q1, A.kind_);
	E2247->V[1] = Get(Q1, A.id_);
	E2247->V[2] = Get(Q1, A.path_);
	E2247->V[3] = Get(Q1, A.label_);
	FVal to_ = Get(Q1, A.to_);
	FVal optional_ = Get(Q1, A.optional_);
	FVal filter_ = Get(Q1, A.filter_);
	FVal tip_ = Get(Q1, A.tip_);
	E2247->V[4] = Get(Q1, A.after_);
	FVal v_ = Do(F_getAt, {Do(F_rec, {E2247->V[0], E2247->V[1]}), E2247->V[2]});
	FVal problem_ = Send(Do(F_problemsOf, {E2247->V[0], E2247->V[1]}), A.find_, {Fn(F_fn_727, E2247)});
	return Do(F_html, {Tpl(169), P->Field_, E2247->V[3], tip_, P->Ref_, to_, v_, optional_, filter_, E2247->V[3], Fn(F_fn_728, E2247), P->Field_, (Truthy(problem_) ? Do(F_html, {Tpl(170), Get(problem_, A.msg_)}) : problem_)});
}

/* line 3992 */
static FVal F_fn_729(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& u_ = C[0];
	return FVal(!Truthy(Send(P0->V[0], A.includes_, {(Add((Add(Get(Get(u_, A.from_), A.kind_), V(K[31]))), Get(Get(u_, A.from_), A.id_)))})));
}

/* line 3992 */
static FVal F_fn_730(const FCall& C)
{
	const FVal& u_ = C[0];
	return (Add((Add(Get(Get(u_, A.from_), A.kind_), V(K[31]))), Get(Get(u_, A.from_), A.id_)));
}

/* line 3993 */
static FVal F_fn_731(const FCall& C)
{
	const FVal& k_ = C[0];
	const FVal Q1 = Send(k_, A.split_, {V(K[31])});
	const FVal Q2 = AsList(Q1);
	FVal kk_ = ItemAt(Q2, 0);
	FVal i_ = ItemAt(Q2, 1);
	return Do(F_html, {Tpl(173), P->Ref_, k_, kk_, i_});
}

/* UsesSect, line 3991 */
FVal F_UsesSect(const FCall& C)
{
	FVal T1;
	FEnvPtr E2251 = NewEnv(nullptr, 1);
	const FVal Q1 = C[0];
	FVal kind_ = Get(Q1, A.kind_);
	FVal id_ = Get(Q1, A.id_);
	E2251->V[0] = Get(Q1, A.but_);
	if (IsUndef(E2251->V[0])) E2251->V[0] = NewArr();
	FVal t_ = Get(Q1, A.title_);
	if (IsUndef(t_)) t_ = V(K[2260]);
	FVal uses_ = Send(Do(F_usesOf, {kind_, id_}), A.filter_, {Fn(F_fn_729, E2251)});
	FVal by_ = Do(F_uniq, {Send(uses_, A.map_, {Fn(F_fn_730, E2251)})});
	return Do(F_html, {Tpl(171), P->Section_, V(A.uses_), t_, (T1 = FVal(LenN(by_)), Truthy(T1) ? T1 : Null), FVal(!Truthy(LenN(by_))), (Truthy(LenN(by_)) ? Do(F_html, {Tpl(172), Send(by_, A.map_, {Fn(F_fn_731, E2251)})}) : Do(F_html, {Tpl(174)})), P->Section_});
}

/* line 3970 */
static FVal F_fn_732(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal(!Truthy(Send(Rx(47), A.test_, {p_})));
}

/* line 3970 */
static FVal F_fn_733(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	Do(F_setAt, {d_, P0->V[0], P0->V[1]});
	(T1 = P0->V[2], IsNil(T1) ? FVal() : Call(T1, {d_, P0->V[1]}));
	return FVal();
}

/* setField, line 3970 */
FVal F_setField(const FCall& C)
{
	FVal T1;
	FEnvPtr E2225 = NewEnv(nullptr, 3);
	const FVal& kind_ = C[0];
	const FVal& id_ = C[1];
	E2225->V[0] = C[2];
	E2225->V[1] = C[3];
	const FVal& label_ = C[4];
	E2225->V[2] = C[5];
	return Do(F_change, {kind_, id_, (Truthy(label_) ? label_ : (Add(V(K[2033]), Do(F_words, {(T1 = Send(Send(Send(ToText(E2225->V[0]), A.split_, {V(K[27])}), A.filter_, {Fn(F_fn_732, E2225)}), A.pop_, {}), Truthy(T1) ? T1 : E2225->V[0])})))), Fn(F_fn_733, E2225), (Add((Add(kind_, id_)), E2225->V[0]))});
}

/* InspHead, line 3990 */
FVal F_InspHead(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal art_ = Get(Q1, A.art_);
	FVal t_ = Get(Q1, A.title_);
	FVal sub_ = Get(Q1, A.sub_);
	FVal tools_ = Get(Q1, A.tools_);
	return Do(F_html, {Tpl(175), art_, t_, sub_, tools_});
}

/* line 4000 */
static FVal F_fn_734(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(W.document_, A.title_, (Add((Add((Truthy(P0->V[0]) ? (Add(Get(Get(P0->V[0], A.r_), A.title_), V(K[1588]))) : V(K[5])), Get(P0->V[1], A.title_))), V(K[2271]))));
	try
	{
		FVal want_ = (Add((Add(V(K[11]), Get(P0->V[1], A.id_))), (Truthy(P0->V[0]) ? (Add((Add(V(K[27]), ((Same(Get(P0->V[0], A.kind_), GetAt(Get(P0->V[1], A.kinds_), 0.))) ? V(K[5]) : (Add(Get(P0->V[0], A.kind_), V(K[31])))))), Get(P0->V[0], A.id_))) : V(K[5]))));
		if ((((!Same(Get(W.location_, A.hash_), want_)) && !Is(Get(P0->V[1], A.id_), A.home_)) || (Is(Get(P0->V[1], A.id_), A.home_) && Truthy(Get(W.location_, A.hash_)))))
		{
			Send(W.history_, A.replaceState_, {Null, V(K[5]), (Is(Get(P0->V[1], A.id_), A.home_) ? Get(W.location_, A.pathname_) : want_)});
		}
	}
	catch (const FThrow& Q1)
	{
		(void)Q1;
		{
		}
	}
	return FVal();
}

/* line 4002 */
static FVal F_fn_735(const FCall& C)
{
	Send(Get(Get(P->S_, A.toast_), A.act_), A.run_, {});
	return FVal();
}

/* App, line 3997 */
FVal F_App(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E2255 = NewEnv(nullptr, 2);
	Do(F_syncAll, {});
	E2255->V[0] = (Is(Get(Get(P->S_, A.ui_), A.module_), A.home_) ? Null : Do(F_current, {}));
	E2255->V[1] = GetAt(P->MOD_, Get(Get(P->S_, A.ui_), A.module_));
	Do(F_useEffect, {Fn(F_fn_734, E2255)});
	return Do(F_html, {Tpl(176), Get(E2255->V[1], A.id_), P->Topbar_, P->Rail_, (Is(Get(E2255->V[1], A.id_), A.home_) ? Do(F_html, {Tpl(177), P->Home_}) : Do(F_html, {Tpl(178), (Truthy(Do(F_shows, {V(A.lib_)})) ? Do(F_html, {Tpl(179), P->Library_}) : Do(F_html, {Tpl(180)})), (Truthy(E2255->V[0]) ? Do(F_html, {Tpl(181), P->Workspace_, E2255->V[0]}) : Do(F_html, {Tpl(182), P->NothingYet_, E2255->V[1]})), (((Truthy(Do(F_shows, {V(A.insp_)})) && Truthy(E2255->V[0])) && !Truthy((T1 = GetAt(P->STUDIO_, Get(E2255->V[1], A.id_)), (T2 = T1, !CanSend(T2, A.wide_) ? FVal() : Send(T2, A.wide_, {Get(E2255->V[0], A.kind_), Do(F_viewOf, {Get(E2255->V[1], A.id_), Get(E2255->V[0], A.kind_), Get(E2255->V[0], A.r_)})}))))) ? Do(F_html, {Tpl(183), P->Inspector_, E2255->V[0]}) : Do(F_html, {Tpl(184)}))})), P->Status_, E2255->V[0], (T3 = Get(P->S_, A.sheet_), Truthy(T3) ? Do(F_html, {Tpl(185), P->Sheet_}) : T3), (T4 = Get(P->S_, A.palette_), Truthy(T4) ? Do(F_html, {Tpl(186), P->Palette_}) : T4), P->PopLayer_, P->TipBox_, (!Truthy(Get(P->S_, A.toast_)) ? Do(F_html, {Tpl(187)}) : Do(F_html, {Tpl(188), Do(F_cx, {V(A.toast_), Get(Get(P->S_, A.toast_), A.tone_)}), Get(Get(P->S_, A.toast_), A.id_), Do(F_icon, {(Is(Get(Get(P->S_, A.toast_), A.tone_), A.bad_) ? V(A.alert_) : V(A.check_))}), Get(Get(P->S_, A.toast_), A.text_), (T5 = Get(Get(P->S_, A.toast_), A.act_), Truthy(T5) ? Do(F_html, {Tpl(189), Fn(F_fn_735, E2255), Get(Get(Get(P->S_, A.toast_), A.act_), A.label_)}) : T5)}))});
}

/* line 4006 */
static FVal F_fn_736(const FCall& C)
{
	return Do(F_go, {V(A.home_)});
}

/* line 4007 */
static FVal F_fn_737(const FCall& C)
{
	const FVal& e_ = C[0];
	Do(F_loadRecent, {});
	Do(F_menu, {Get(e_, A.currentTarget_), P->databaseMenu_, Obj({{A.width_, FVal(300.)}})});
	return FVal();
}

/* line 4009 */
static FVal F_fn_738(const FCall& C)
{
	return Do(F_openPalette, {});
}

/* line 4011 */
static FVal F_fn_740(const FCall& C)
{
	return Do(F_html, {Tpl(192), P->WorldPanel_});
}

/* line 4011 */
static FVal F_fn_739(const FCall& C)
{
	const FVal& e_ = C[0];
	return Do(F_popover, {Get(e_, A.currentTarget_), Fn(F_fn_740, nullptr), Obj({{A.align_, V(A.end_)}, {A.width_, FVal(392.)}, {A.toggle_, V(A.world_)}, {A.focus_, FVal(false)}, {A.label_, V(K[1309])}})});
}

/* act, line 4012 */
static FVal F_act_37(const FCall& C)
{
	return Do(F_stepHistory, {FVal(true)});
}

/* act, line 4012 */
static FVal F_act_38(const FCall& C)
{
	return Do(F_stepHistory, {FVal(false)});
}

/* line 4013 */
static FVal F_fn_741(const FCall& C)
{
	return Do(F_openSheet, {Obj({{A.type_, V(A.review_)}})});
}

/* Topbar, line 4004 */
FVal F_Topbar(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FVal w_ = Get(P->S_, A.world_);
	FVal a_ = GetAt(Get(w_, A.owners_), Get(w_, A.who_));
	FVal pool_ = Get(Do(F_vitals, {w_, Get(w_, A.who_)}), A.main_);
	FVal hp_ = (Truthy(pool_) ? Do(F_attrOf, {w_, Get(w_, A.who_), pool_}) : pool_);
	double n_ = (LenN(Do(F_changes, {})) + LenN(Get(P->D_, A.added_)));
	return Do(F_html, {Tpl(190), Fn(F_fn_736, nullptr), P->mark_, (Truthy(Get(W.window_, A.esgProfile_)) ? Get(P->D_, A.name_) : (Truthy(n_) ? Cat({Do(F_plural, {FVal(n_), V(A.change_)}), V(K[2302])}) : (Truthy(Get(P->D_, A.handle_)) ? V(K[2303]) : Get(P->HOME_, A.copy_)))), Fn(F_fn_737, nullptr), Do(F_icon, {V(A.db_)}), Get(P->D_, A.name_), (Truthy(n_) ? Do(F_html, {Tpl(191)}) : V(K[5])), Do(F_icon, {V(A.down_), V(A.s_)}), Fn(F_fn_738, nullptr), Do(F_icon, {V(A.search_), V(A.s_)}), Cat({V(K[2305]), Get(a_, A.name_), V(K[2306]), Get(w_, A.day_)}), Fn(F_fn_739, nullptr), P->Face_, (T1 = Get(a_, A.face_), Truthy(T1) ? T1 : Get(w_, A.who_)), FVal(22.), Get(a_, A.name_), (T3 = (T2 = hp_, IsNil(T2) ? FVal() : Get(T2, A.held_)), Truthy(T3) ? Do(F_html, {Tpl(193), Do(F_fmt, {Get(hp_, A.value_)}), Do(F_fmt, {Get(hp_, A.max_)})}) : T3), Get(w_, A.day_), Do(F_clock, {FVal((Num(Get(w_, A.hour_)) * 60.))}), Do(F_btn, {Obj({{A.id_, V(A.undo_)}, {A.icon_, V(A.undo_)}, {A.tip_, (Truthy(LenN(Get(P->S_, A.undo_))) ? Cat({V(K[2307]), Get(GetAt(Get(P->S_, A.undo_), (LenN(Get(P->S_, A.undo_)) - 1.)), A.label_), V(K[2308])}) : V(K[2309]))}, {A.kind_, V(A.quiet_)}, {A.disabled_, FVal(!Truthy(LenN(Get(P->S_, A.undo_))))}, {A.act_, Fn(F_act_37, nullptr)}})}), Do(F_btn, {Obj({{A.id_, V(A.redo_)}, {A.icon_, V(A.redo_)}, {A.tip_, (Truthy(LenN(Get(P->S_, A.redo_))) ? Cat({V(K[2310]), Get(GetAt(Get(P->S_, A.redo_), (LenN(Get(P->S_, A.redo_)) - 1.)), A.label_), V(K[2311])}) : V(K[2312]))}, {A.kind_, V(A.quiet_)}, {A.disabled_, FVal(!Truthy(LenN(Get(P->S_, A.redo_))))}, {A.act_, Fn(F_act_38, nullptr)}})}), Fn(F_fn_741, nullptr), (Truthy(n_) ? Do(F_html, {Tpl(194), FVal(n_)}) : V(K[5])), Do(F_cx, {V(A.btn_), (T4 = FVal(n_), Truthy(T4) ? V(A.main_) : T4)}), FVal((!Truthy(n_) && !!Truthy(Get(P->D_, A.handle_)))), (Truthy(Get(P->D_, A.handle_)) ? Cat({V(K[2314]), Get(P->D_, A.name_), V(K[2315])}) : V(K[2316])), P->saveFile_, Do(F_icon, {V(A.save_)})});
}

/* line 4016 */
static FVal F_fn_743(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal(Is(Get(p_, A.level_), A.error_));
}

/* line 4016 */
static FVal F_fn_744(const FCall& C)
{
	const FVal& p_ = C[0];
	return Get(GetAt(P->KINDS_, Get(p_, A.kind_)), A.mod_);
}

/* line 4016 */
static FVal F_fn_742(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return NewSet(Send(Send(Do(F_problems, {}), A.filter_, {Fn(F_fn_743, P0)}), A.map_, {Fn(F_fn_744, P0)}));
}

/* line 4016 */
static FVal F_fn_746(const FCall& C)
{
	const FVal& c_ = C[0];
	return Get(GetAt(P->KINDS_, Get(c_, A.kind_)), A.mod_);
}

/* line 4016 */
static FVal F_fn_745(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return NewSet(Send(Do(F_changes, {}), A.map_, {Fn(F_fn_746, P0)}));
}

/* line 4017 */
static FVal F_fn_748(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(Get(P->S_, A.ui_), A.browse_, Null);
	Put(Get(P->S_, A.ui_), A.module_, Get(P0->V[0], A.id_));
	Put(P->S_, A.sheet_, Null);
	Do(F_closePops, {});
	Do(F_saveLayout, {});
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4017 */
static FVal F_fn_747(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2276 = NewEnv(P0, 1);
	E2276->V[0] = C[0];
	FVal sep_ = (((!Same(Get(E2276->V[0], A.group_), P0->V[2])) && !IsUndef(P0->V[2])) ? Get(E2276->V[0], A.group_) : FVal(false));
	(P0->V[2] = Get(E2276->V[0], A.group_));
	return Do(F_html, {Tpl(196), (Truthy(sep_) ? Do(F_html, {Tpl(197), (Add(V(A.h_), Get(E2276->V[0], A.id_)))}) : sep_), Get(E2276->V[0], A.id_), (Add(V(K[2321]), Get(E2276->V[0], A.id_))), Get(E2276->V[0], A.id_), ToText(FVal((Same(Get(Get(P->S_, A.ui_), A.module_), Get(E2276->V[0], A.id_))))), (Is(Get(E2276->V[0], A.id_), A.home_) ? FVal() : Get(E2276->V[0], A.title_)), Fn(F_fn_748, E2276), Do(F_icon, {Get(E2276->V[0], A.icon_)}), Get(E2276->V[0], A.short_), (Truthy(Send(P0->V[0], A.has_, {Get(E2276->V[0], A.id_)})) ? Do(F_html, {Tpl(198)}) : (Truthy(Send(P0->V[1], A.has_, {Get(E2276->V[0], A.id_)})) ? Do(F_html, {Tpl(199)}) : Null))});
}

/* Rail, line 4015 */
FVal F_Rail(const FCall& C)
{
	FEnvPtr E2270 = NewEnv(nullptr, 3);
	E2270->V[0] = Do(F_once, {V(A.railBad_), Fn(F_fn_742, E2270)});
	E2270->V[1] = Do(F_once, {V(A.railCh_), Fn(F_fn_745, E2270)});
	E2270->V[2] = V(K[5]);
	return Do(F_html, {Tpl(195), Send(P->MODULES_, A.map_, {Fn(F_fn_747, E2270)})});
}

/* line 4024 */
static FVal F_fn_749(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	(T1 = Get(P0->V[5], A.current_), IsNil(T1) ? FVal() : (T2 = Send(T1, A.querySelector_, {V(K[2324])}), IsNil(T2) ? FVal() : Send(T2, A.scrollIntoView_, {Obj({{A.block_, V(A.nearest_)}})})));
	return FVal();
}

/* line 4025 */
static FVal F_fn_751(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3, T4;
	const FVal& r_ = C[0];
	return (T4 = (T3 = (!Truthy(P1->V[3]) ? FVal(true) : Send(Send((T1 = (Add((Add((Add(Get(r_, A.title_), V(K[6]))), Get(r_, A.id_))), V(K[6]))), Add(T1, Send((T2 = Get(r_, A.tags_), Truthy(T2) ? T2 : NewArr()), A.join_, {V(K[6])}))), A.toLowerCase_, {}), A.includes_, {P1->V[3]})), Truthy(T3) ? (!Is(P1->V[4], A.changed_) ? FVal(true) : Do(F_isChanged, {P0->V[0], Get(r_, A.id_)})) : T3), Truthy(T4) ? (!Is(P1->V[4], A.problems_) ? FVal(true) : FVal(LenN(Do(F_problemsOf, {P0->V[0], Get(r_, A.id_)})))) : T4);
}

/* line 4025 */
static FVal F_fn_750(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2280 = NewEnv(P0, 1);
	E2280->V[0] = C[0];
	return Obj({{A.k_, E2280->V[0]}, {A.list_, Send(Do(F_all, {E2280->V[0]}), A.filter_, {Fn(F_fn_751, E2280)})}});
}

/* make, line 4026 */
static FVal F_make_25(const FCall& C)
{
	const FVal& k_ = C[0];
	const FVal& name_ = C[1];
	FVal r_ = Do(F_createRecord, {k_, name_});
	if (Truthy(r_))
	{
		Put(Get(P->S_, A.ui_), A.browse_, Null);
		Do(F_go, {k_, Get(r_, A.id_)});
	}
	return FVal();
}

/* line 4026 */
static FVal F_fn_753(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& x_ = C[0];
	if ((Is(Get(x_, A.key_), A.Enter_) && Truthy(Send(Get(Get(x_, A.target_), A.value_), A.trim_, {}))))
	{
		Call(P0->V[0], {});
		Call(P2->V[1], {P1->V[0], Get(Get(x_, A.target_), A.value_)});
	}
	return FVal();
}

/* line 4026 */
static FVal F_fn_752(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2286 = NewEnv(P0, 1);
	const FVal Q1 = C[0];
	E2286->V[0] = Get(Q1, A.close_);
	return Do(F_html, {Tpl(200), Get(GetAt(P->KINDS_, P0->V[0]), A.one_), Do(F_title, {Get(GetAt(P->KINDS_, P0->V[0]), A.one_)}), Fn(F_fn_753, E2286)});
}

/* one1, line 4026 */
static FVal F_one1_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2285 = NewEnv(P0, 1);
	E2285->V[0] = C[0];
	return Do(F_popover, {(T1 = Send(Get(P0->V[0], A.target_), A.closest_, {V(A.button_)}), Truthy(T1) ? T1 : Get(P0->V[0], A.target_)), Fn(F_fn_752, E2285), Obj({{A.width_, FVal(250.)}})});
}

/* line 4026 */
static FVal F_fn_755(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[2], {P0->V[0]});
}

/* act, line 4026 */
static FVal F_act_39(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(W.setTimeout_, {Fn(F_fn_755, P0)});
}

/* line 4026 */
static FVal F_fn_754(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2289 = NewEnv(P0, 1);
	E2289->V[0] = C[0];
	return Obj({{A.label_, (Add(V(K[2327]), Get(GetAt(P->KINDS_, E2289->V[0]), A.one_)))}, {A.icon_, Get(GetAt(P->KINDS_, E2289->V[0]), A.icon_)}, {A.act_, Fn(F_act_39, E2289)}});
}

/* add, line 4026 */
static FVal F_add_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2282 = NewEnv(P0, 3);
	E2282->V[0] = C[0];
	E2282->V[1] = Fn(F_make_25, E2282);
	E2282->V[2] = Fn(F_one1_1, E2282);
	((LenN(Get(P0->V[2], A.kinds_)) == 1.) ? Call(E2282->V[2], {GetAt(Get(P0->V[2], A.kinds_), 0.)}) : Do(F_menu, {Get(E2282->V[0], A.currentTarget_), Send(Get(P0->V[2], A.kinds_), A.map_, {Fn(F_fn_754, E2282)})}));
	return FVal();
}

/* line 4027 */
static FVal F_fn_757(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal(LenN(Get(x_, A.kinds_)));
}

/* act, line 4027 */
static FVal F_act_40(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	Put(Get(P->S_, A.ui_), A.browse_, ((Same(Get(P0->V[0], A.id_), P1->V[0])) ? Null : Get(P0->V[0], A.id_)));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4027 */
static FVal F_fn_758(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2294 = NewEnv(P0, 1);
	E2294->V[0] = C[0];
	return Obj({{A.label_, Get(E2294->V[0], A.title_)}, {A.icon_, Get(E2294->V[0], A.icon_)}, {A.on_, FVal((Same(Get(E2294->V[0], A.id_), P0->V[1])))}, {A.mod_, Get(E2294->V[0], A.id_)}, {A.act_, Fn(F_act_40, E2294)}});
}

/* line 4027 */
static FVal F_fn_756(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Send(Send(P->MODULES_, A.filter_, {Fn(F_fn_757, P0)}), A.map_, {Fn(F_fn_758, P0)})});
}

/* line 4028 */
static FVal F_fn_759(const FCall& C)
{
	Put(Get(P->S_, A.ui_), A.browse_, Null);
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4029 */
static FVal F_fn_760(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	Put(Get(Get(P->S_, A.ui_), A.q_), P0->V[1], Get(Get(e_, A.target_), A.value_));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4029 */
static FVal F_fn_761(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if (Is(Get(e_, A.key_), A.Escape_))
	{
		Put(Get(Get(P->S_, A.ui_), A.q_), P0->V[1], V(K[5]));
		Send(Get(e_, A.target_), A.blur_, {});
		Do(F_redrawAll, {});
	}
	return FVal();
}

/* act, line 4029 */
static FVal F_act_42(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(Get(P->S_, A.ui_), A.filter_, (Truthy(P0->V[0]) ? P0->V[0] : Null));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4029 */
static FVal F_fn_762(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2301 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E2301->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Obj({{A.label_, t_}, {A.on_, FVal((Same((Truthy(P0->V[4]) ? P0->V[4] : V(K[5])), E2301->V[0])))}, {A.act_, Fn(F_act_42, E2301)}});
}

/* act, line 4029 */
static FVal F_act_41(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Send(Arr({Arr({V(K[5]), V(A.Everything_)}), Arr({V(A.changed_), V(K[2337])}), Arr({V(A.problems_), V(K[2338])})}), A.map_, {Fn(F_fn_762, P0)})});
}

/* line 4030 */
static FVal F_fn_763(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Put(P0->V[5], A.current_, x_);
}

/* line 4030 */
static FVal F_fn_765(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& r_ = C[0];
	return FVal((Same(P1->V[6], (Add((Add(P0->V[0], V(K[31]))), Get(r_, A.id_))))));
}

/* line 4030 */
static FVal F_fn_766(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& r_ = C[0];
	return Send(GetAt(P->KINDS_, P0->V[0]), A.group_, {r_});
}

/* line 4030 */
static FVal F_fn_767(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(Get(Get(P->S_, A.ui_), A.st_), (Add(V(K[2340]), P0->V[0])), FVal(!Truthy(P0->V[2])));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4031 */
static FVal F_fn_769(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& r_ = C[0];
	return FVal((Same(Send(GetAt(P->KINDS_, P1->V[0]), A.group_, {r_}), P0->V[0])));
}

/* line 4031 */
static FVal F_fn_772(const FCall& C)
{
	const FVal& moved_ = C[0];
	if (Truthy(moved_))
	{
		Put(P->S_, A.justDragged_, FVal(DateNow()));
	}
	return FVal();
}

/* line 4031 */
static FVal F_fn_771(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& e_ = C[0];
	return Do(F_dragRecord, {e_, P2->V[0], Get(P0->V[0], A.id_), Fn(F_fn_772, P0)});
}

/* line 4031 */
static FVal F_fn_773(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	if (((DateNow() - Num((T1 = Get(P->S_, A.justDragged_), Truthy(T1) ? T1 : FVal(0.)))) < 80.))
	{
		return FVal();
	}
	Put(Get(P->S_, A.ui_), A.browse_, Null);
	Do(F_go, {P2->V[0], Get(P0->V[0], A.id_)});
	return FVal();
}

/* line 4031 */
static FVal F_fn_774(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal(Is(Get(x_, A.level_), A.error_));
}

/* line 4031 */
static FVal F_fn_770(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	FEnvPtr E2310 = NewEnv(P0, 1);
	E2310->V[0] = C[0];
	FVal p_ = Do(F_problemsOf, {P1->V[0], Get(E2310->V[0], A.id_)});
	FVal at_ = FVal((Same(P2->V[6], (Add((Add(P1->V[0], V(K[31]))), Get(E2310->V[0], A.id_))))));
	return Do(F_html, {Tpl(207), Get(E2310->V[0], A.id_), (Add((Add(P1->V[0], V(K[31]))), Get(E2310->V[0], A.id_))), ToText(at_), Fn(F_fn_771, E2310), Fn(F_fn_773, E2310), P->RecArt_, P1->V[0], E2310->V[0], FVal(24.), Get(E2310->V[0], A.title_), Send(GetAt(P->KINDS_, P1->V[0]), A.line_, {E2310->V[0]}), (T1 = Do(F_isChanged, {P1->V[0], Get(E2310->V[0], A.id_)}), Truthy(T1) ? Do(F_html, {Tpl(208)}) : T1), (Truthy(LenN(p_)) ? Do(F_html, {Tpl(209), (Truthy(Send(p_, A.some_, {Fn(F_fn_774, E2310)})) ? V(A.bad_) : V(A.warn_)), Get(GetAt(p_, 0.), A.msg_)}) : Null)});
}

/* line 4031 */
static FVal F_fn_768(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2308 = NewEnv(P0, 1);
	E2308->V[0] = C[0];
	return Do(F_html, {Tpl(205), E2308->V[0], ((LenN(P0->V[3]) > 1.) ? Do(F_html, {Tpl(206), E2308->V[0]}) : FVal(false)), Send(Send(P0->V[1], A.filter_, {Fn(F_fn_769, E2308)}), A.map_, {Fn(F_fn_770, E2308)})});
}

/* line 4031 */
static FVal F_fn_775(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(Get(Get(P->S_, A.ui_), A.st_), (Add(V(K[2339]), P0->V[0])), FVal(true));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4030 */
static FVal F_fn_764(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2304 = NewEnv(P0, 4);
	const FVal Q1 = C[0];
	E2304->V[0] = Get(Q1, A.k_);
	FVal found_ = Get(Q1, A.list_);
	double at0_ = JsMax({0., JsMin({(Num(Send(found_, A.findIndex_, {Fn(F_fn_765, E2304)})) - 120.), (LenN(found_) - Num(P->MANY_))})});
	E2304->V[1] = (((Gt(LenN(found_), P->MANY_)) && !Truthy(GetAt(Get(Get(P->S_, A.ui_), A.st_), (Add(V(K[2339]), E2304->V[0]))))) ? Send(found_, A.slice_, {FVal(at0_), (Add(FVal(at0_), P->MANY_))}) : found_);
	double more_ = (LenN(found_) - LenN(E2304->V[1]));
	E2304->V[2] = (T1 = GetAt(Get(Get(P->S_, A.ui_), A.st_), (Add(V(K[2340]), E2304->V[0]))), Truthy(T1) ? FVal(!Truthy(P0->V[3])) : T1);
	E2304->V[3] = Do(F_uniq, {Send(E2304->V[1], A.map_, {Fn(F_fn_766, E2304)})});
	if ((!Truthy(LenN(E2304->V[1])) && (Truthy(P0->V[3]) || Truthy(P0->V[4]))))
	{
		return Null;
	}
	return Do(F_html, {Tpl(203), E2304->V[0], ((LenN(Get(P0->V[2], A.kinds_)) > 1.) ? Do(F_html, {Tpl(204), ToText(FVal(!Truthy(E2304->V[2]))), Fn(F_fn_767, E2304), Do(F_icon, {(Truthy(E2304->V[2]) ? V(A.right_) : V(A.down_)), V(A.s_)}), Get(GetAt(P->KINDS_, E2304->V[0]), A.many_), Do(F_fmt, {FVal(LenN(found_))})}) : FVal(false)), (!Truthy(E2304->V[2]) ? Send(E2304->V[3], A.map_, {Fn(F_fn_768, E2304)}) : FVal(false)), ((!Truthy(E2304->V[2]) && (more_ > 0.)) ? Do(F_html, {Tpl(210), Fn(F_fn_775, E2304), Do(F_fmt, {FVal(more_)})}) : FVal(false))});
}

/* line 4032 */
static FVal F_fn_776(const FCall& C)
{
	const FVal& k_ = C[0];
	return FVal(LenN(Get(k_, A.list_)));
}

/* line 4032 */
static FVal F_fn_777(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(Get(Get(P->S_, A.ui_), A.q_), P0->V[1], V(K[5]));
	Put(Get(P->S_, A.ui_), A.filter_, Null);
	Do(F_redrawAll, {});
	return FVal();
}

/* move, line 4033 */
static FVal F_move_12(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(P->S_, A.ui_), Put(T1, A.libW_, Do(F_clamp, {(Add(P0->V[0], Get(d_, A.dx_))), FVal(180.), FVal(380.)})));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4033 */
static FVal F_fn_778(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2318 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	E2318->V[0] = Get(Get(P->S_, A.ui_), A.libW_);
	Do(F_drag, {e_, Obj({{A.cursor_, V(K[2356])}, {A.move_, Fn(F_move_12, E2318)}, {A.end_, P->saveLayout_}})});
	return FVal();
}

/* Library, line 4021 */
FVal F_Library(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E2278 = NewEnv(nullptr, 7);
	E2278->V[0] = Get(Get(P->S_, A.ui_), A.module_);
	E2278->V[1] = (T1 = Get(Get(P->S_, A.ui_), A.browse_), Truthy(T1) ? T1 : E2278->V[0]);
	E2278->V[2] = GetAt(P->MOD_, E2278->V[1]);
	E2278->V[3] = Send(Send((T2 = GetAt(Get(Get(P->S_, A.ui_), A.q_), E2278->V[1]), Truthy(T2) ? T2 : V(K[5])), A.trim_, {}), A.toLowerCase_, {});
	FVal cur_ = Do(F_current, {E2278->V[0]});
	E2278->V[4] = Get(Get(P->S_, A.ui_), A.filter_);
	E2278->V[5] = Do(F_useRef, {Null});
	E2278->V[6] = ((Truthy(cur_) && (Same(Get(GetAt(P->KINDS_, Get(cur_, A.kind_)), A.mod_), E2278->V[1]))) ? (Add((Add(Get(cur_, A.kind_), V(K[31]))), Get(cur_, A.id_))) : Null);
	Do(F_useEffect, {Fn(F_fn_749, E2278), Arr({E2278->V[6]})});
	FVal kinds_ = Send(Get(E2278->V[2], A.kinds_), A.map_, {Fn(F_fn_750, E2278)});
	FVal add_ = Fn(F_add_3, E2278);
	return Do(F_html, {Tpl(201), Obj({{A.width_, (Add(Get(Get(P->S_, A.ui_), A.libW_), V(A.px_)))}}), E2278->V[1], Fn(F_fn_756, E2278), Do(F_icon, {Get(E2278->V[2], A.icon_)}), ((LenN(Get(E2278->V[2], A.kinds_)) == 1.) ? Get(GetAt(P->KINDS_, GetAt(Get(E2278->V[2], A.kinds_), 0.)), A.many_) : Get(E2278->V[2], A.title_)), Do(F_icon, {V(A.down_), V(A.v_)}), Do(F_btn, {Obj({{A.icon_, V(A.plus_)}, {A.tip_, V(A.New_)}, {A.kind_, V(A.sm_)}, {A.id_, V(A.newRow_)}, {A.act_, add_}})}), (T3 = Get(Get(P->S_, A.ui_), A.browse_), Truthy(T3) ? Do(F_html, {Tpl(202), Fn(F_fn_759, E2278), Do(F_icon, {V(A.back_), V(A.s_)}), Send(Get(GetAt(P->MOD_, E2278->V[0]), A.short_), A.toLowerCase_, {})}) : T3), Do(F_icon, {V(A.search_), V(A.s_)}), (T4 = GetAt(Get(Get(P->S_, A.ui_), A.q_), E2278->V[1]), Truthy(T4) ? T4 : V(K[5])), Fn(F_fn_760, E2278), Fn(F_fn_761, E2278), Do(F_btn, {Obj({{A.icon_, V(A.filter_)}, {A.kind_, V(A.quiet_)}, {A.on_, (!!Truthy(E2278->V[4]) ? FVal(true) : FVal())}, {A.tip_, (Truthy(E2278->V[4]) ? Cat({V(K[1199]), E2278->V[4]}) : V(A.Filter_))}, {A.act_, Fn(F_act_41, E2278)}})}), Fn(F_fn_763, E2278), Send(kinds_, A.map_, {Fn(F_fn_764, E2278)}), (!Truthy(Send(kinds_, A.some_, {Fn(F_fn_776, E2278)})) ? Do(F_html, {Tpl(211), ((Truthy(E2278->V[3]) || Truthy(E2278->V[4])) ? V(K[279]) : V(K[2354])), ((Truthy(E2278->V[3]) || Truthy(E2278->V[4])) ? Do(F_html, {Tpl(212), Fn(F_fn_777, E2278)}) : Null)}) : FVal(false)), Fn(F_fn_778, E2278), Do(F_drawerEnd, {V(A.lib_), V(A.library_), V(K[41])})});
}

/* line 4035 */
static FVal F_fn_779(const FCall& C)
{
	const FVal& t_ = C[0];
	return FVal(!Truthy(Send(Get(P->D_, A.has_), A.has_, {t_})));
}

/* line 4035 */
static FVal F_fn_780(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_addTables, {Get(P0->V[0], A.id_)});
}

/* line 4035 */
static FVal F_fn_781(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal r_ = Do(F_createRecord, {GetAt(Get(P0->V[0], A.kinds_), 0.), (Add(V(K[2327]), Get(GetAt(P->KINDS_, GetAt(Get(P0->V[0], A.kinds_), 0.)), A.one_)))});
	if (Truthy(r_))
	{
		Do(F_go, {GetAt(Get(P0->V[0], A.kinds_), 0.), Get(r_, A.id_)});
	}
	return FVal();
}

/* NothingYet, line 4035 */
FVal F_NothingYet(const FCall& C)
{
	FEnvPtr E2320 = NewEnv(nullptr, 1);
	const FVal Q1 = C[0];
	E2320->V[0] = Get(Q1, A.m_);
	FVal miss_ = Send(Do(F_tablesOfModule, {Get(E2320->V[0], A.id_)}), A.filter_, {Fn(F_fn_779, E2320)});
	if (Truthy(LenN(miss_)))
	{
		return Do(F_html, {Tpl(213), Do(F_icon, {Get(E2320->V[0], A.icon_), V(A.l_)}), Get(P->D_, A.name_), Get(E2320->V[0], A.title_), Send(miss_, A.join_, {V(K[58])}), Fn(F_fn_780, E2320), Do(F_icon, {V(A.plus_)}), Do(F_plural, {FVal(LenN(miss_)), V(A.table_)})});
	}
	return Do(F_html, {Tpl(214), Do(F_icon, {Get(E2320->V[0], A.icon_), V(A.l_)}), Send(Get(GetAt(P->KINDS_, GetAt(Get(E2320->V[0], A.kinds_), 0.)), A.many_), A.toLowerCase_, {}), Fn(F_fn_781, E2320), Do(F_icon, {V(A.plus_)}), Get(GetAt(P->KINDS_, GetAt(Get(E2320->V[0], A.kinds_), 0.)), A.one_)});
}

/* line 4037 */
static FVal F_fn_782(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = C[0];
	FVal close_ = Get(Q1, A.close_);
	return Do(F_html, {Tpl(215), P->RenameBox_, P0->V[0], P0->V[1], close_});
}

/* renamePop, line 4036 */
FVal F_renamePop(const FCall& C)
{
	FEnvPtr E2324 = NewEnv(nullptr, 2);
	const FVal& el_ = C[0];
	E2324->V[0] = C[1];
	E2324->V[1] = C[2];
	Do(F_popover, {el_, Fn(F_fn_782, E2324), Obj({{A.width_, FVal(320.)}})});
	return FVal();
}

/* line 4040 */
static FVal F_fn_783(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal(((Same(Get(Get(x_, A.to_), A.kind_), P0->V[0])) && (Same(Get(Get(x_, A.to_), A.id_), P0->V[1]))));
}

/* line 4041 */
static FVal F_fn_784(const FCall& C)
{
	const FVal& k_ = C[0];
	return Do(F_all, {k_});
}

/* line 4041 */
static FVal F_fn_785(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& r_ = C[0];
	return (IsType(Get(r_, A.description_), A.string_) ? Send(Get(r_, A.description_), A.includes_, {P0->V[1]}) : FVal(false));
}

/* line 4042 */
static FVal F_fn_786(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Call(P0->V[4], {Get(Get(e_, A.target_), A.value_)});
}

/* line 4042 */
static FVal F_fn_787(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if ((Is(Get(e_, A.key_), A.Enter_) && !Truthy(P0->V[5])))
	{
		Call(P0->V[2], {});
		Do(F_renameId, {P0->V[0], P0->V[1], P0->V[3]});
	}
	return FVal();
}

/* line 4042 */
static FVal F_fn_788(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[2], {});
	Do(F_renameId, {P0->V[0], P0->V[1], P0->V[3]});
	return FVal();
}

/* RenameBox, line 4039 */
FVal F_RenameBox(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E2326 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E2326->V[0] = Get(Q1, A.kind_);
	E2326->V[1] = Get(Q1, A.id_);
	E2326->V[2] = Get(Q1, A.close_);
	const FVal Q2 = Do(F_useState, {E2326->V[1]});
	const FVal Q3 = AsList(Q2);
	E2326->V[3] = ItemAt(Q3, 0);
	E2326->V[4] = ItemAt(Q3, 1);
	FVal uses_ = Send(Do(F_allRefs, {}), A.filter_, {Fn(F_fn_783, E2326)});
	E2326->V[5] = ((Same(E2326->V[3], E2326->V[1])) ? Null : (!Truthy(Send(P->FLAT_, A.test_, {E2326->V[3]})) ? V(K[2367]) : (Truthy(Do(F_rec, {E2326->V[0], E2326->V[3]})) ? (Add(V(K[2368]), Get(Do(F_rec, {E2326->V[0], E2326->V[3]}), A.title_))) : Null)));
	FVal text_ = (T1 = FVal(LenN(Do(F_all, {E2326->V[0]}))), Truthy(T1) ? FVal(LenN(Send(Send(Keys(P->KINDS_), A.flatMap_, {Fn(F_fn_784, E2326)}), A.filter_, {Fn(F_fn_785, E2326)}))) : T1);
	return Do(F_html, {Tpl(216), (T2 = Do(F_rec, {E2326->V[0], E2326->V[1]}), IsNil(T2) ? FVal() : Get(T2, A.title_)), Do(F_cx, {V(A.inp_), (Truthy(E2326->V[5]) ? V(A.bad_) : E2326->V[5])}), E2326->V[3], Fn(F_fn_786, E2326), Fn(F_fn_787, E2326), (Truthy(E2326->V[5]) ? Do(F_html, {Tpl(217), E2326->V[5]}) : Do(F_html, {Tpl(218), (Truthy(LenN(uses_)) ? Cat({Do(F_plural, {FVal(LenN(uses_)), V(A.reference_)}), V(K[2378])}) : V(K[2379])), (Truthy(text_) ? Cat({V(K[6]), Do(F_plural, {text_, V(A.description_)}), V(K[2380])}) : V(K[5])), ((Truthy(Do(F_rec, {E2326->V[0], E2326->V[1], Get(P->S_, A.base_)})) || Truthy(Get(Do(F_rec, {E2326->V[0], E2326->V[1]}), A.was_))) ? (Is(E2326->V[0], A.group_) ? V(K[2381]) : V(K[2382])) : V(K[5]))})), (T3 = Get(Do(F_rec, {E2326->V[0], E2326->V[1]}), A.was_), Truthy(T3) ? Do(F_html, {Tpl(219), Send(Get(Do(F_rec, {E2326->V[0], E2326->V[1]}), A.was_), A.join_, {V(K[1465])})}) : T3), FVal((!!Truthy(E2326->V[5]) || (Same(E2326->V[3], E2326->V[1])))), Fn(F_fn_788, E2326), E2326->V[2]});
}

/* views, line 4045 */
static FVal F_views_2(const FCall& C)
{
	return NewArr();
}

/* dock, line 4045 */
static FVal F_dock_2(const FCall& C)
{
	return NewArr();
}

/* line 4045 */
static FVal F_fn_789(const FCall& C)
{
	const FVal& u_ = C[0];
	return (Add((Add(Get(Get(u_, A.from_), A.kind_), V(K[31]))), Get(Get(u_, A.from_), A.id_)));
}

/* act, line 4046 */
static FVal F_act_43(const FCall& C)
{
	return Do(F_show, {V(A.lib_)});
}

/* line 4046 */
static FVal F_fn_791(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.title_, Get(Get(P0->V[0], A.target_), A.value_));
	return FVal();
}

/* line 4046 */
static FVal F_fn_790(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2339 = NewEnv(P0, 1);
	E2339->V[0] = C[0];
	return Do(F_change, {P0->V[0], P0->V[1], (Add(V(K[2395]), Get(Get(E2339->V[0], A.target_), A.value_))), Fn(F_fn_791, E2339), (Add((Add(P0->V[0], P0->V[1])), V(A.title_)))});
}

/* line 4046 */
static FVal F_fn_792(const FCall& C)
{
	const FVal& e_ = C[0];
	if ((Is(Get(e_, A.key_), A.Enter_) || Is(Get(e_, A.key_), A.Escape_)))
	{
		Send(Get(e_, A.target_), A.blur_, {});
	}
	return FVal();
}

/* line 4046 */
static FVal F_fn_793(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_renamePop, {Get(e_, A.currentTarget_), P0->V[0], P0->V[1]});
}

/* line 4046 */
static FVal F_fn_794(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(P->S_, A.sheet_, Obj({{A.type_, V(A.uses_)}, {A.kind_, P0->V[0]}, {A.id_, P0->V[1]}}));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4046 */
static FVal F_fn_795(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(P->S_, A.sheet_, Obj({{A.type_, V(A.review_)}, {A.at_, (Add((Add(P0->V[0], V(K[31]))), P0->V[1]))}}));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4046 */
static FVal F_fn_796(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal(Is(Get(x_, A.level_), A.error_));
}

/* line 4046 */
static FVal F_fn_797(const FCall& C)
{
	return Do(F_openDock, {V(A.problems_)});
}

/* act, line 4048 */
static FVal F_act_44(const FCall& C)
{
	return Do(F_show, {V(A.insp_)});
}

/* act, line 4048 */
static FVal F_act_46(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_duplicate, {P0->V[0], P0->V[1]});
}

/* act, line 4048 */
static FVal F_act_47(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_renamePop, {Send(W.document_, A.getElementById_, {V(A.rename_)}), P0->V[0], P0->V[1]});
}

/* act, line 4048 */
static FVal F_act_48(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(P->S_, A.sheet_, Obj({{A.type_, V(A.uses_)}, {A.kind_, P0->V[0]}, {A.id_, P0->V[1]}}));
	Do(F_redrawAll, {});
	return FVal();
}

/* act, line 4048 */
static FVal F_act_49(const FCall& C)
{
	return Do(F_openDock, {V(A.sql_)});
}

/* act, line 4048 */
static FVal F_act_50(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(P->S_, A.sheet_, Obj({{A.type_, V(A.languages_)}, {A.q_, Get(P0->V[2], A.title_)}}));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4048 */
static FVal F_fn_798(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& w_ = C[0];
	Send(w_, A.rec_, {P0->V[0], P0->V[1]});
	(T1 = GetAt(Get(w_, A.db_), P0->V[0]), Put(T1, P0->V[1], Do(F_clone, {Do(F_rec, {P0->V[0], P0->V[1], Get(P->S_, A.base_)})})));
	return FVal();
}

/* act, line 4048 */
static FVal F_act_51(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_edit, {(Add(V(K[2408]), Get(P0->V[2], A.title_))), Fn(F_fn_798, P0)});
}

/* act, line 4048 */
static FVal F_act_52(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_removeRecord, {P0->V[0], P0->V[1]});
}

/* act, line 4048 */
static FVal F_act_45(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), FArrB().Add(Obj({{A.label_, V(A.Duplicate_)}, {A.icon_, V(A.copy_)}, {A.key_, V(K[2403])}, {A.id_, V(A.duplicate_)}, {A.act_, Fn(F_act_46, P0)}})).Add(Obj({{A.label_, V(K[2404])}, {A.icon_, V(A.hash_)}, {A.act_, Fn(F_act_47, P0)}})).Add(Obj({{A.label_, V(K[2405])}, {A.icon_, V(A.link_)}, {A.act_, Fn(F_act_48, P0)}})).Add(Obj({{A.label_, V(K[2406])}, {A.icon_, V(A.db_)}, {A.act_, Fn(F_act_49, P0)}})).Add(Obj({{A.label_, V(A.Translations_)}, {A.icon_, V(A.globe_)}, {A.act_, Fn(F_act_50, P0)}})).Spread(((Truthy(Do(F_isChanged, {P0->V[0], P0->V[1]})) && Truthy(Do(F_rec, {P0->V[0], P0->V[1], Get(P->S_, A.base_)}))) ? Arr({Obj({{A.label_, V(K[2407])}, {A.icon_, V(A.undo_)}, {A.act_, Fn(F_act_51, P0)}})}) : NewArr())).Add(V(K[190])).Add(Obj({{A.label_, V(A.Delete_)}, {A.icon_, V(A.trash_)}, {A.danger_, FVal(true)}, {A.key_, V(A.Del_)}, {A.id_, V(A.delete_)}, {A.act_, Fn(F_act_52, P0)}})).End()});
}

/* Workspace, line 4044 */
FVal F_Workspace(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E2334 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	FVal c_ = Get(Q1, A.c_);
	const FVal Q2 = c_;
	E2334->V[0] = Get(Q2, A.kind_);
	E2334->V[1] = Get(Q2, A.id_);
	E2334->V[2] = Get(Q2, A.r_);
	FVal m_ = GetAt(P->MOD_, Get(Get(P->S_, A.ui_), A.module_));
	FVal st_ = (T1 = GetAt(P->STUDIO_, Get(m_, A.id_)), Truthy(T1) ? T1 : Obj({{A.views_, Fn(F_views_2, E2334)}, {A.dock_, Fn(F_dock_2, E2334)}}));
	FVal views_ = Send(st_, A.views_, {E2334->V[0], E2334->V[2]});
	FVal view_ = Do(F_viewOf, {Get(m_, A.id_), E2334->V[0], E2334->V[2]});
	FVal p_ = Do(F_problemsOf, {E2334->V[0], E2334->V[1]});
	double uses_ = LenN(Do(F_uniq, {Send(Do(F_usesOf, {E2334->V[0], E2334->V[1]}), A.map_, {Fn(F_fn_789, E2334)})}));
	FVal ctx_ = Obj({{A.kind_, E2334->V[0]}, {A.id_, E2334->V[1]}, {A.r_, E2334->V[2]}, {A.view_, view_}});
	return Do(F_html, {Tpl(220), (!Truthy(Do(F_shows, {V(A.lib_)})) ? Do(F_btn, {Obj({{A.icon_, V(A.list_)}, {A.kind_, V(A.quiet_)}, {A.id_, V(A.chooseRow_)}, {A.tip_, V(K[2394])}, {A.act_, Fn(F_act_43, E2334)}})}) : FVal(false)), P->RecArt_, E2334->V[0], E2334->V[2], FVal(30.), Get(E2334->V[2], A.title_), Fn(F_fn_790, E2334), Fn(F_fn_792, E2334), Fn(F_fn_793, E2334), E2334->V[1], (Truthy(uses_) ? Do(F_html, {Tpl(221), Fn(F_fn_794, E2334), Do(F_icon, {V(A.link_), V(A.s_)}), FVal(uses_)}) : Null), (T2 = Do(F_isChanged, {E2334->V[0], E2334->V[1]}), Truthy(T2) ? Do(F_html, {Tpl(222), Fn(F_fn_795, E2334)}) : T2), (Truthy(LenN(p_)) ? Do(F_html, {Tpl(223), Do(F_cx, {V(A.idchip_), (Truthy(Send(p_, A.some_, {Fn(F_fn_796, E2334)})) ? V(A.bad_) : V(A.warn_))}), Fn(F_fn_797, E2334), Do(F_icon, {V(A.alert_), V(A.s_)}), FVal(LenN(p_))}) : Null), (T3 = st_, !CanSend(T3, A.tools_) ? FVal() : Send(T3, A.tools_, {ctx_})), ((LenN(views_) > 1.) ? Do(F_html, {Tpl(224), P->Seg_, view_, P->setView_, views_}) : FVal(false)), ((!Truthy(Do(F_shows, {V(A.insp_)})) && !Truthy((T4 = st_, !CanSend(T4, A.wide_) ? FVal() : Send(T4, A.wide_, {E2334->V[0], view_})))) ? Do(F_btn, {Obj({{A.icon_, V(A.sliders_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[2402])}, {A.id_, V(A.showDetails_)}, {A.act_, Fn(F_act_44, E2334)}})}) : FVal(false)), Do(F_btn, {Obj({{A.icon_, V(A.more_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(A.More_)}, {A.id_, V(A.more_)}, {A.act_, Fn(F_act_45, E2334)}})}), (Truthy(Get(st_, A.Stage_)) ? Do(F_html, {Tpl(225), Get(st_, A.Stage_), (Add((Add((Add((Add(E2334->V[0], V(K[31]))), E2334->V[1])), V(K[31]))), view_)), ctx_}) : Do(F_html, {Tpl(226)})), P->Dock_, ctx_, st_});
}

/* line 4056 */
static FVal F_fn_799(const FCall& C)
{
	const FVal& t_ = C[0];
	return FVal((Same(GetAt(t_, 0.), GetAt(Get(Get(P->S_, A.ui_), A.dockTab_), Get(Get(P->S_, A.ui_), A.module_)))));
}

/* line 4056 */
static FVal F_fn_800(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return FVal((Same(GetAt(t_, 0.), P0->V[1])));
}

/* move, line 4057 */
static FVal F_move_13(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(P->S_, A.ui_), Put(T1, A.dockH_, FObjB().Spread(Get(Get(P->S_, A.ui_), A.dockH_)).SetAt(P0->V[0], Do(F_clamp, {FVal((Num(P0->V[1]) - Num(Get(d_, A.dy_)))), FVal(120.), FVal((Num(Get(W.window_, A.innerHeight_)) - 260.))})).End()));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4057 */
static FVal F_fn_801(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2364 = NewEnv(P0, 2);
	const FVal& e_ = C[0];
	E2364->V[0] = Get(Get(P->S_, A.ui_), A.module_);
	E2364->V[1] = Do(F_dockHeight, {E2364->V[0]});
	Do(F_drag, {e_, Obj({{A.cursor_, V(K[2415])}, {A.move_, Fn(F_move_13, E2364)}, {A.end_, P->saveLayout_}})});
	return FVal();
}

/* line 4058 */
static FVal F_fn_803(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	if ((Truthy(P1->V[2]) && (Same(P0->V[0], P1->V[1]))))
	{
		Do(F_setDock, {FVal(false)});
	}
	else
	{
		Do(F_openDock, {P0->V[0]});
	}
	return FVal();
}

/* line 4058 */
static FVal F_fn_804(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal(Is(Get(p_, A.level_), A.error_));
}

/* line 4058 */
static FVal F_fn_802(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2366 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E2366->V[0] = ItemAt(Q1, 0);
	FVal label_ = ItemAt(Q1, 1);
	FVal ic_ = ItemAt(Q1, 2);
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(229), (((Same(i_, FVal(LenN(P0->V[0])))) && Truthy(LenN(P0->V[0]))) ? Do(F_html, {Tpl(230)}) : Null), E2366->V[0], (Add(V(K[2419]), E2366->V[0])), ToText((Truthy(P0->V[2]) ? FVal((Same(E2366->V[0], P0->V[1]))) : P0->V[2])), Fn(F_fn_803, E2366), Do(F_icon, {ic_}), label_, ((Is(E2366->V[0], A.problems_) && Truthy(P0->V[3])) ? Do(F_html, {Tpl(231), Do(F_cx, {V(A.count_), (Truthy(Send(Do(F_problems, {}), A.some_, {Fn(F_fn_804, E2366)})) ? V(A.bad_) : V(A.warn_))}), P0->V[3]}) : Null)});
}

/* act, line 4058 */
static FVal F_act_53(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setDock, {FVal(!Truthy(P0->V[2]))});
}

/* Dock, line 4055 */
FVal F_Dock(const FCall& C)
{
	FVal T1;
	FEnvPtr E2361 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	FVal ctx_ = Get(Q1, A.ctx_);
	FVal st_ = Get(Q1, A.st_);
	E2361->V[0] = Send(st_, A.dock_, {Get(ctx_, A.kind_), Get(ctx_, A.r_), Get(ctx_, A.view_)});
	FVal tabs_ = FArrB().Spread(E2361->V[0]).Add(Arr({V(A.sql_), V(A.SQL_), V(A.db_), P->SqlTab_})).Add(Arr({V(A.query_), V(A.Ask_), V(A.search_), P->QueryTab_})).Add(Arr({V(A.ledger_), V(A.Ledger_), V(A.history_), P->LedgerTab_})).Add(Arr({V(A.problems_), V(A.Problems_), V(A.alert_), P->ProblemsTab_})).End();
	E2361->V[1] = (Truthy(Send(tabs_, A.some_, {Fn(F_fn_799, E2361)})) ? GetAt(Get(Get(P->S_, A.ui_), A.dockTab_), Get(Get(P->S_, A.ui_), A.module_)) : GetAt(GetAt(tabs_, 0.), 0.));
	FVal T_ = Send(tabs_, A.find_, {Fn(F_fn_800, E2361)});
	E2361->V[2] = Do(F_dockOpen, {Get(Get(P->S_, A.ui_), A.module_)});
	E2361->V[3] = FVal(LenN(Do(F_problems, {})));
	return Do(F_html, {Tpl(227), Obj({{A.height_, (Truthy(E2361->V[2]) ? (Add(Do(F_dockHeight, {Get(Get(P->S_, A.ui_), A.module_)}), V(A.px_))) : V(K[2413]))}}), (Truthy(E2361->V[2]) ? Do(F_html, {Tpl(228), Fn(F_fn_801, E2361)}) : E2361->V[2]), Send(tabs_, A.map_, {Fn(F_fn_802, E2361)}), (Truthy(E2361->V[2]) ? (T1 = GetAt(T_, FVal(4.)), IsNil(T1) ? FVal() : Call(T1, {ctx_})) : E2361->V[2]), Do(F_btn, {Obj({{A.icon_, (Truthy(E2361->V[2]) ? V(A.down_) : V(A.up_))}, {A.kind_, V(K[2420])}, {A.tip_, (Truthy(E2361->V[2]) ? V(K[2421]) : V(K[2422]))}, {A.act_, Fn(F_act_53, E2361)}})}), (Truthy(E2361->V[2]) ? Do(F_html, {Tpl(232), E2361->V[1], GetAt(T_, 3.), ctx_}) : E2361->V[2])});
}

/* line 4063 */
static FVal F_fn_805(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	if (((!Truthy(P0->V[1]) || ((DateNow() - Num(Get(P0->V[1], A.at_))) > 900.)) || (!Same(Get(P0->V[1], A.id_), Get(P0->V[0], A.id_)))))
	{
		return FVal();
	}
	FVal el_ = Send(W.document_, A.getElementById_, {(Add(V(K[2238]), Send(Get(P0->V[1], A.path_), A.replace_, {Rx(46), V(K[190])})))});
	if (Truthy(el_))
	{
		Send(el_, A.scrollIntoView_, {Obj({{A.block_, V(A.center_)}})});
		(T1 = (Truthy(Send(el_, A.matches_, {V(K[2424])})) ? el_ : Send(el_, A.querySelector_, {V(K[2424])})), IsNil(T1) ? FVal() : Send(T1, A.focus_, {}));
		Put(Get(P->S_, A.ui_), A.focus_, Null);
	}
	return FVal();
}

/* move, line 4064 */
static FVal F_move_14(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(P->S_, A.ui_), Put(T1, A.inspW_, Do(F_clamp, {FVal((Num(P0->V[0]) - Num(Get(d_, A.dx_)))), FVal(260.), FVal(520.)})));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4064 */
static FVal F_fn_806(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2373 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	E2373->V[0] = Get(Get(P->S_, A.ui_), A.inspW_);
	Do(F_drag, {e_, Obj({{A.cursor_, V(K[2356])}, {A.move_, Fn(F_move_14, E2373)}, {A.end_, P->saveLayout_}})});
	return FVal();
}

/* Inspector, line 4061 */
FVal F_Inspector(const FCall& C)
{
	FEnvPtr E2370 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	E2370->V[0] = Get(Q1, A.c_);
	FVal st_ = GetAt(P->STUDIO_, Get(Get(P->S_, A.ui_), A.module_));
	FVal view_ = Do(F_viewOf, {Get(Get(P->S_, A.ui_), A.module_), Get(E2370->V[0], A.kind_), Get(E2370->V[0], A.r_)});
	FVal I_ = Get(st_, A.Inspect_);
	FVal box_ = Do(F_useRef, {Null});
	E2370->V[1] = Get(Get(P->S_, A.ui_), A.focus_);
	Do(F_useEffect, {Fn(F_fn_805, E2370)});
	return Do(F_html, {Tpl(233), Obj({{A.width_, (Add(Get(Get(P->S_, A.ui_), A.inspW_), V(A.px_)))}}), Fn(F_fn_806, E2370), Do(F_drawerEnd, {V(A.insp_), V(A.details_), V(K[44])}), (Truthy(I_) ? Do(F_html, {Tpl(234), I_, (Add(Get(E2370->V[0], A.kind_), Get(E2370->V[0], A.id_))), Get(E2370->V[0], A.kind_), Get(E2370->V[0], A.id_), Get(E2370->V[0], A.r_), view_}) : I_)});
}

/* line 4067 */
static FVal F_fn_807(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal(Is(Get(p_, A.level_), A.error_));
}

/* line 4068 */
static FVal F_fn_809(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return (Is(P0->V[0], A.dock_) ? Do(F_setDock, {FVal(!Truthy(Do(F_dockOpen, {Get(Get(P->S_, A.ui_), A.module_)})))}) : Do(F_show, {P0->V[0]}));
}

/* line 4068 */
static FVal F_fn_808(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2377 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E2377->V[0] = ItemAt(Q1, 0);
	FVal i_ = ItemAt(Q1, 1);
	FVal t_ = ItemAt(Q1, 2);
	FVal key_ = ItemAt(Q1, 3);
	return Do(F_html, {Tpl(236), E2377->V[0], ((Is(E2377->V[0], A.dock_) ? Truthy(Do(F_dockOpen, {Get(Get(P->S_, A.ui_), A.module_)})) : Truthy(Do(F_shows, {E2377->V[0]}))) ? V(A.ink_) : V(K[5])), (Add((Add((Add((Add(((Is(E2377->V[0], A.dock_) ? Truthy(Do(F_dockOpen, {Get(Get(P->S_, A.ui_), A.module_)})) : Truthy(Do(F_shows, {E2377->V[0]}))) ? V(A.Hide_) : V(A.Show_)), V(K[2434]))), t_)), V(K[58]))), key_)), ToText(FVal(!!(Is(E2377->V[0], A.dock_) ? Truthy(Do(F_dockOpen, {Get(Get(P->S_, A.ui_), A.module_)})) : Truthy(Do(F_shows, {E2377->V[0]}))))), Fn(F_fn_809, E2377), Do(F_icon, {i_})});
}

/* line 4069 */
static FVal F_fn_810(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_openSheet, {Obj({{A.type_, (Is(Get(P->S_, A.saved_), A.conflict_) ? V(A.conflict_) : (Truthy(P0->V[1]) ? V(A.review_) : V(A.database_)))}})});
}

/* line 4070 */
static FVal F_fn_811(const FCall& C)
{
	FEnv* const P0 = C.Env;
	if (Is(Get(Get(P->S_, A.ui_), A.module_), A.home_))
	{
		FVal p_ = GetAt(P0->V[0], 0.);
		if (Truthy(p_))
		{
			Do(F_go, {Get(p_, A.kind_), Get(p_, A.id_)});
		}
	}
	Do(F_openDock, {V(A.problems_)});
	return FVal();
}

/* line 4071 */
static FVal F_fn_812(const FCall& C)
{
	return Do(F_openSheet, {Obj({{A.type_, V(A.database_)}})});
}

/* Status, line 4066 */
FVal F_Status(const FCall& C)
{
	FVal T1;
	FEnvPtr E2375 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	FVal c_ = Get(Q1, A.c_);
	E2375->V[0] = Do(F_problems, {});
	double e_ = LenN(Send(E2375->V[0], A.filter_, {Fn(F_fn_807, E2375)}));
	FVal total_ = Do(F_countRecords, {});
	E2375->V[1] = FVal((LenN(Do(F_changes, {})) + LenN(Get(P->D_, A.added_))));
	return Do(F_html, {Tpl(235), Send(Arr({Arr({V(A.lib_), V(A.list_), V(A.library_), V(K[41])}), Arr({V(A.dock_), V(A.sheet_), V(A.panel_), V(K[2433])}), Arr({V(A.insp_), V(A.sliders_), V(A.details_), V(K[44])})}), A.map_, {Fn(F_fn_808, E2375)}), Fn(F_fn_810, E2375), ((Is(Get(P->S_, A.saved_), A.conflict_) || (Is(Get(P->S_, A.saved_), A.memory_) && Truthy(E2375->V[1]))) ? V(A.warn_) : V(K[5])), Do(F_icon, {((Is(Get(P->S_, A.saved_), A.conflict_) || (Is(Get(P->S_, A.saved_), A.memory_) && Truthy(E2375->V[1]))) ? V(A.alert_) : (Truthy(E2375->V[1]) ? V(A.pen_) : V(A.check_)))}), (Is(Get(P->S_, A.saved_), A.conflict_) ? Get(P->HOME_, A.other_) : (Truthy(E2375->V[1]) ? (Is(Get(P->S_, A.saved_), A.memory_) ? Cat({Do(F_plural, {E2375->V[1], V(A.change_)}), V(K[2435])}) : Cat({Do(F_plural, {E2375->V[1], V(A.change_)}), V(K[6]), Get(P->HOME_, A.keeps_)})) : (Truthy(Get(P->D_, A.savedAt_)) ? Cat({V(K[1498]), Get(P->D_, A.name_), V(K[2436]), Send(Send(New(A.Date_, {Get(P->D_, A.savedAt_)}), A.toTimeString_, {}), A.slice_, {FVal(0.), FVal(5.)})}) : Cat({Get(P->D_, A.name_), V(K[2437])})))), (Truthy(e_) ? V(A.bad_) : (Truthy(LenN(E2375->V[0])) ? V(A.warn_) : V(K[5]))), Fn(F_fn_811, E2375), Do(F_icon, {(Truthy(LenN(E2375->V[0])) ? V(A.alert_) : V(A.check_))}), (Truthy(LenN(E2375->V[0])) ? (T1 = (Truthy(e_) ? (Add(Do(F_plural, {FVal(e_), V(A.error_)}), ((LenN(E2375->V[0]) > e_) ? V(K[1465]) : V(K[5])))) : V(K[5])), Add(T1, ((LenN(E2375->V[0]) > e_) ? Do(F_plural, {FVal((LenN(E2375->V[0]) - e_)), V(A.warning_)}) : V(K[5])))) : V(K[2438])), Fn(F_fn_812, E2375), Do(F_icon, {V(A.db_)}), Do(F_plural, {total_, V(A.record_)}), Do(F_plural, {Get(Get(P->D_, A.has_), A.size_), V(A.table_)}), (Truthy(P->HOST_) ? Do(F_html, {Tpl(237), (Add(V(K[2440]), Get(P->HOST_, A.project_))), Get(P->HOST_, A.name_)}) : Do(F_html, {Tpl(238)}))});
}

/* dockHeight, line 4051 */
FVal F_dockHeight(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& m_ = C[0];
	return Do(F_clamp, {(T1 = GetAt(Get(Get(P->S_, A.ui_), A.dockH_), m_), IsNil(T1) ? FVal(JsMin({Num((T3 = (T2 = GetAt(P->STUDIO_, m_), IsNil(T2) ? FVal() : Get(T2, A.dockH_)), IsNil(T3) ? FVal(250.) : T3)), JsRound(((Num(Get(W.window_, A.innerHeight_)) - 150.) * 0.37))})) : T1), FVal(120.), FVal(JsMax({160., (Num(Get(W.window_, A.innerHeight_)) - 260.)}))});
}

/* dockOpen, line 4052 */
FVal F_dockOpen(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& m_ = C[0];
	if (!IsUndef(GetAt(Get(Get(P->S_, A.ui_), A.dockUp_), m_)))
	{
		return GetAt(Get(Get(P->S_, A.ui_), A.dockUp_), m_);
	}
	FVal c_ = (T2 = (!Is(m_, A.home_) ? (T1 = GetAt(P->STUDIO_, m_), IsNil(T1) ? FVal() : Get(T1, A.dockUp_)) : FVal(false)), Truthy(T2) ? Do(F_current, {m_}) : T2);
	return FVal((!!Truthy(c_) && (LenN((T3 = GetAt(P->STUDIO_, m_), Send(T3, A.dock_, {Get(c_, A.kind_), Get(c_, A.r_), Do(F_viewOf, {m_, Get(c_, A.kind_), Get(c_, A.r_)})}))) > 0.)));
}

/* setDock, line 4053 */
FVal F_setDock(const FCall& C)
{
	const FVal& v_ = C[0];
	Put(Get(P->S_, A.ui_), A.dockUp_, FObjB().Spread(Get(Get(P->S_, A.ui_), A.dockUp_)).SetAt(Get(Get(P->S_, A.ui_), A.module_), v_).End());
	Do(F_saveLayout, {});
	Do(F_redrawAll, {});
	return FVal();
}

/* openDock, line 4054 */
FVal F_openDock(const FCall& C)
{
	const FVal& tab_ = C[0];
	Put(Get(P->S_, A.ui_), A.dockUp_, FObjB().Spread(Get(Get(P->S_, A.ui_), A.dockUp_)).SetAt(Get(Get(P->S_, A.ui_), A.module_), FVal(true)).End());
	Put(Get(Get(P->S_, A.ui_), A.dockTab_), Get(Get(P->S_, A.ui_), A.module_), tab_);
	Do(F_saveLayout, {});
	Do(F_redrawAll, {});
	return FVal();
}

void Hoist_Sentences()
{
	P->SayNum_ = Fn(F_SayNum, nullptr);
	P->Token_ = Fn(F_Token, nullptr);
	P->Compare_ = Fn(F_Compare, nullptr);
	P->Sentence_ = Fn(F_Sentence, nullptr);
	P->CondEdit_ = Fn(F_CondEdit, nullptr);
	P->CondNode_ = Fn(F_CondNode, nullptr);
	P->PlanEdit_ = Fn(F_PlanEdit, nullptr);
	P->RewardChips_ = Fn(F_RewardChips, nullptr);
	P->studio_ = Fn(F_studio, nullptr);
	P->NumF_ = Fn(F_NumF, nullptr);
	P->TextF_ = Fn(F_TextF, nullptr);
	P->IconF_ = Fn(F_IconF, nullptr);
	P->WordF_ = Fn(F_WordF, nullptr);
	P->PickF_ = Fn(F_PickF, nullptr);
	P->SwitchF_ = Fn(F_SwitchF, nullptr);
	P->RefF_ = Fn(F_RefF, nullptr);
	P->UsesSect_ = Fn(F_UsesSect, nullptr);
	P->App_ = Fn(F_App, nullptr);
	P->Topbar_ = Fn(F_Topbar, nullptr);
	P->Rail_ = Fn(F_Rail, nullptr);
	P->Library_ = Fn(F_Library, nullptr);
	P->NothingYet_ = Fn(F_NothingYet, nullptr);
	P->renamePop_ = Fn(F_renamePop, nullptr);
	P->RenameBox_ = Fn(F_RenameBox, nullptr);
	P->Workspace_ = Fn(F_Workspace, nullptr);
	P->Dock_ = Fn(F_Dock, nullptr);
	P->Inspector_ = Fn(F_Inspector, nullptr);
	P->Status_ = Fn(F_Status, nullptr);
}

#pragma optimize("", off)
void Main_Sentences()
{
	{
		P->TAG_LIST_ = Fn(F_TAG_LIST, nullptr);
		P->lamp_ = Fn(F_lamp, nullptr);
		P->tokMenu_ = Fn(F_tokMenu, nullptr);
		P->byModule_ = Fn(F_byModule, nullptr);
		P->askMenu_ = Fn(F_askMenu, nullptr);
		P->doMenu_ = Fn(F_doMenu, nullptr);
	}
	{
		P->STUDIO_ = NewObj();
		P->viewOf_ = Fn(F_viewOf, nullptr);
		P->setView_ = Fn(F_setView, nullptr);
		P->uiOf_ = Fn(F_uiOf, nullptr);
		P->setUi_ = Fn(F_setUi, nullptr);
		P->mark_ = Do(F_html, {Tpl(156)});
	}
	{
		P->setField_ = Fn(F_setField, nullptr);
		P->InspHead_ = Fn(F_InspHead, nullptr);
	}
	{
		P->MANY_ = FVal(300.);
		P->dockHeight_ = Fn(F_dockHeight, nullptr);
		P->dockOpen_ = Fn(F_dockOpen, nullptr);
		P->setDock_ = Fn(F_setDock, nullptr);
		P->openDock_ = Fn(F_openDock, nullptr);
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
