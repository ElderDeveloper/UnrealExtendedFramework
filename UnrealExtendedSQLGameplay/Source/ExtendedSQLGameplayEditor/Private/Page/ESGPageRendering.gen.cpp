// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* pieces, line 15 */
static FVal F_pieces_1(const FCall& C)
{
	const FVal& s_ = C[0];
	FVal out_ = NewArr();
	for (FIter Q1(Send(s_, A.split_, {Rx(1)})); Q1.Next();)
	{
		FVal p_ = Q1.Value;
		{
			if (Truthy(p_))
			{
				Send(out_, A.push_, {(Is(GetAt(p_, 0.), K[0]) ? Obj({{A.slot_, FVal(Num(Send(p_, A.slice_, {FVal(1.), FVal((-1.))})))}}) : Obj({{A.text_, Do(F_decodeText, {p_})}}))});
			}
		}
	}
	return out_;
}

/* line 41 */
static FVal F_fn_1(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal(!IsUndef(Get(p_, A.text_)));
}

/* line 41 */
static FVal F_fn_2(const FCall& C)
{
	const FVal& p_ = C[0];
	return Get(p_, A.text_);
}

/* parseTpl, line 10 */
FVal F_parseTpl(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& strings_ = C[0];
	FVal src_ = GetAt(strings_, 0.);
	{
		double i_ = 1.;
		for (; (i_ < LenN(strings_)); void((i_++)))
		{
			(src_ = (Add(src_, (Add((Add((Add(V(K[0]), FVal((i_ - 1.)))), V(K[1]))), GetAt(strings_, i_))))));
		}
	}
	FVal root_ = Obj({{A.kids_, NewArr()}});
	FVal stack_ = Arr({root_});
	FVal re_ = Rx(0);
	FVal pieces_ = Fn(F_pieces_1, nullptr);
	FVal m_;
	while (Truthy((m_ = Send(re_, A.exec_, {src_}))))
	{
		FVal tok_ = GetAt(m_, 0.);
		FVal top_ = GetAt(stack_, (LenN(stack_) - 1.));
		if (Truthy(Send(tok_, A.startsWith_, {V(K[2])})))
		{
			continue;
		}
		if (!Is(GetAt(tok_, 0.), K[3]))
		{
			FVal t_ = tok_;
			if (Truthy(Send(t_, A.includes_, {V(K[4])})))
			{
				(t_ = Send(Send(Send(t_, A.replace_, {Rx(2), V(K[5])}), A.replace_, {Rx(3), V(K[5])}), A.replace_, {Rx(4), V(K[6])}));
			}
			if (Truthy(t_))
			{
				(T1 = Get(top_, A.kids_), Send(T1, A.push_, FArrB().Spread(Call(pieces_, {t_})).List()));
			}
			continue;
		}
		if (Truthy(GetAt(m_, 1.)))
		{
			Send(stack_, A.pop_, {});
			if (!Truthy(LenN(stack_)))
			{
				Throw(NewError((Add(V(K[7]), tok_))));
			}
			continue;
		}
		FVal rest_ = GetAt(m_, 3.);
		FVal self_ = Send(Rx(5), A.test_, {rest_});
		if (Truthy(self_))
		{
			(rest_ = Send(rest_, A.replace_, {Rx(5), V(K[5])}));
		}
		FVal node_ = Obj({{A.tag_, (Is(GetAt(GetAt(m_, 2.), 0.), K[0]) ? Obj({{A.slot_, FVal(Num(Send(GetAt(m_, 2.), A.slice_, {FVal(1.), FVal((-1.))})))}}) : GetAt(m_, 2.))}, {A.attrs_, NewArr()}, {A.kids_, NewArr()}});
		for (FIter Q1(Send(rest_, A.matchAll_, {Rx(6)})); Q1.Next();)
		{
			FVal a_ = Q1.Value;
			if (!IsUndef(GetAt(a_, 1.)))
			{
				Send(Get(node_, A.attrs_), A.push_, {Obj({{A.spread_, FVal(Num(GetAt(a_, 1.)))}})});
				continue;
			}
			FVal raw_ = (T3 = (T2 = GetAt(a_, 3.), IsNil(T2) ? GetAt(a_, 4.) : T2), IsNil(T3) ? GetAt(a_, 5.) : T3);
			if (IsUndef(raw_))
			{
				Send(Get(node_, A.attrs_), A.push_, {Obj({{A.name_, GetAt(a_, 2.)}, {A.value_, FVal(true)}})});
				continue;
			}
			FVal parts_ = Call(pieces_, {raw_});
			(T4 = Get(node_, A.attrs_), Send(T4, A.push_, {(((LenN(parts_) == 1.) && !IsUndef(Get(GetAt(parts_, 0.), A.slot_))) ? Obj({{A.name_, GetAt(a_, 2.)}, {A.slot_, Get(GetAt(parts_, 0.), A.slot_)}}) : (Truthy(Send(parts_, A.every_, {Fn(F_fn_1, nullptr)})) ? Obj({{A.name_, GetAt(a_, 2.)}, {A.value_, Send(Send(parts_, A.map_, {Fn(F_fn_2, nullptr)}), A.join_, {V(K[5])})}}) : Obj({{A.name_, GetAt(a_, 2.)}, {A.parts_, parts_}})))}));
		}
		Send(Get(top_, A.kids_), A.push_, {node_});
		if ((!Truthy(self_) && !(IsType(Get(node_, A.tag_), A.string_) && Truthy(Send(P->VOID_TAGS_, A.has_, {Get(node_, A.tag_)})))))
		{
			Send(stack_, A.push_, {node_});
		}
	}
	if ((LenN(stack_) != 1.))
	{
		Throw(NewError((T5 = (Add((Add(V(K[8]), Get(GetAt(stack_, (LenN(stack_) - 1.)), A.tag_))), V(K[9]))), Add(T5, Send(src_, A.slice_, {FVal(0.), FVal(160.)})))));
	}
	return Get(root_, A.kids_);
}

/* line 55 */
static FVal F_fn_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return (!IsUndef(Get(p_, A.slot_)) ? (((Same(GetAt(P0->V[0], Get(p_, A.slot_)), FVal(false))) || IsNil(GetAt(P0->V[0], Get(p_, A.slot_)))) ? V(K[5]) : GetAt(P0->V[0], Get(p_, A.slot_))) : Get(p_, A.text_));
}

/* line 57 */
static FVal F_fn_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return Do(F_buildTpl, {c_, P0->V[0]});
}

/* buildTpl, line 49 */
FVal F_buildTpl(const FCall& C)
{
	FVal T1;
	FEnvPtr E16 = NewEnv(nullptr, 1);
	const FVal& n_ = C[0];
	E16->V[0] = C[1];
	if (!IsUndef(Get(n_, A.text_)))
	{
		return Get(n_, A.text_);
	}
	if (!IsUndef(Get(n_, A.slot_)))
	{
		return GetAt(E16->V[0], Get(n_, A.slot_));
	}
	FVal props_ = NewObj();
	for (FIter Q1(Get(n_, A.attrs_)); Q1.Next();)
	{
		FVal a_ = Q1.Value;
		if (!IsUndef(Get(a_, A.spread_)))
		{
			AssignAll({props_, GetAt(E16->V[0], Get(a_, A.spread_))});
		}
		else
		{
			(T1 = Get(a_, A.name_), Put(props_, T1, (!IsUndef(Get(a_, A.slot_)) ? GetAt(E16->V[0], Get(a_, A.slot_)) : (Truthy(Get(a_, A.parts_)) ? Send(Send(Get(a_, A.parts_), A.map_, {Fn(F_fn_3, E16)}), A.join_, {V(K[5])}) : Get(a_, A.value_)))));
		}
	}
	return Obj({{A.t_, (IsType(Get(n_, A.tag_), A.string_) ? Get(n_, A.tag_) : GetAt(E16->V[0], Get(Get(n_, A.tag_), A.slot_)))}, {A.p_, props_}, {A.k_, Send(Get(n_, A.kids_), A.map_, {Fn(F_fn_4, E16)})}, {A.key_, Get(props_, A.key_)}});
}

/* line 62 */
static FVal F_fn_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return Do(F_buildTpl, {n_, P0->V[0]});
}

/* html, line 59 */
FVal F_html(const FCall& C)
{
	FEnvPtr E21 = NewEnv(nullptr, 1);
	const FVal& strings_ = C[0];
	E21->V[0] = Rest(C, 1);
	FVal t_ = Send(P->TPL_, A.get_, {strings_});
	if (!Truthy(t_))
	{
		Send(P->TPL_, A.set_, {strings_, (t_ = Do(F_parseTpl, {strings_}))});
	}
	return ((LenN(t_) == 1.) ? Do(F_buildTpl, {GetAt(t_, 0.), E21->V[0]}) : Send(t_, A.map_, {Fn(F_fn_5, E21)}));
}

/* flatKids, line 66 */
FVal F_flatKids(const FCall& C)
{
	const FVal& kids_ = C[0];
	const FVal& out_ = C[1];
	const FVal& pre_ = C[2];
	{
		double i_ = 0.;
		for (; (i_ < LenN(kids_)); void((i_++)))
		{
			FVal c_ = GetAt(kids_, i_);
			if ((((IsNil(c_) || (Same(c_, FVal(true)))) || (Same(c_, FVal(false)))) || Is(c_, K[5])))
			{
				continue;
			}
			if (IsArr(c_))
			{
				Do(F_flatKids, {c_, out_, (Add((Add(pre_, FVal(i_))), V(K[10])))});
			}
			else
			{
				if (IsType(c_, A.object_))
				{
					Put(c_, A.id_, (!IsNil(Get(c_, A.key_)) ? (Add((Add(pre_, V(A.k_))), Get(c_, A.key_))) : (Add(pre_, FVal(i_)))));
					Send(out_, A.push_, {c_});
				}
				else
				{
					Send(out_, A.push_, {Obj({{A.t_, V(K[11])}, {A.s_, ToText(c_)}, {A.id_, (Add(pre_, FVal(i_)))}})});
				}
			}
		}
	}
	return out_;
}

/* oneRoot, line 81 */
FVal F_oneRoot(const FCall& C)
{
	const FVal& out_ = C[0];
	const FVal& svgNs_ = C[1];
	if ((((IsNil(out_) || (Same(out_, FVal(false)))) || (Same(out_, FVal(true)))) || Is(out_, K[5])))
	{
		return Obj({{A.t_, V(K[11])}, {A.s_, V(K[5])}});
	}
	if (IsArr(out_))
	{
		return (Truthy(svgNs_) ? Obj({{A.t_, V(A.g_)}, {A.p_, NewObj()}, {A.k_, out_}}) : Obj({{A.t_, V(A.div_)}, {A.p_, Obj({{A.style_, V(K[12])}})}, {A.k_, out_}}));
	}
	if (!IsType(out_, A.object_))
	{
		return Obj({{A.t_, V(K[11])}, {A.s_, ToText(out_)}});
	}
	return out_;
}

/* runComp, line 87 */
FVal F_runComp(const FCall& C)
{
	const FVal& inst_ = C[0];
	FVal prev_ = P->CUR_;
	FVal ph_ = P->HOOK_;
	(P->CUR_ = inst_);
	(P->HOOK_ = FVal(0.));
	{
		FFinally Q1([&]()
		{
			(P->CUR_ = prev_);
			(P->HOOK_ = ph_);
		});
		try
		{
			return Do(F_oneRoot, {Send(inst_, A.type_, {Get(inst_, A.props_)}), Get(inst_, A.svgNs_)});
		}
		catch (const FThrow& Q2)
		{
			FVal e_ = Q2.Value;
			{
				LogError({e_});
				return (Truthy(Get(inst_, A.svgNs_)) ? Obj({{A.t_, V(A.g_)}, {A.p_, NewObj()}, {A.k_, NewArr()}}) : Obj({{A.t_, V(A.div_)}, {A.p_, Obj({{A.class_, V(A.crash_)}})}, {A.k_, Arr({(Add(V(K[13]), Get(e_, A.message_)))})}}));
			}
		}
	}
	return FVal();
}

/* propsOf, line 95 */
FVal F_propsOf(const FCall& C)
{
	FVal T1;
	const FVal& v_ = C[0];
	const FVal Q1 = (T1 = Get(v_, A.p_), Truthy(T1) ? T1 : NewObj());
	FVal key_ = Get(Q1, A.key_);
	FVal p_ = Omit(Q1, {A.key_});
	Put(p_, A.children_, Get(v_, A.k_));
	return p_;
}

/* create, line 96 */
FVal F_create(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& v_ = C[0];
	const FVal& svgNs_ = C[1];
	if (Is(Get(v_, A.t_), K[11]))
	{
		return Put(v_, A.dom_, Send(W.document_, A.createTextNode_, {Get(v_, A.s_)}));
	}
	if (IsType(Get(v_, A.t_), A.function_))
	{
		FVal inst_ = Put(v_, A.inst_, Obj({{A.type_, Get(v_, A.t_)}, {A.props_, Do(F_propsOf, {v_})}, {A.hooks_, NewArr()}, {A.svgNs_, svgNs_}, {A.alive_, FVal(true)}, {A.depth_, (Add((Truthy(P->CUR_) ? Get(P->CUR_, A.depth_) : FVal(0.)), FVal(1.)))}}));
		if (Truthy(Get(Get(v_, A.t_), A.deps_)))
		{
			Put(inst_, A.deps_, Send(Get(v_, A.t_), A.deps_, {Get(inst_, A.props_)}));
		}
		Put(inst_, A.out_, Do(F_runComp, {inst_}));
		FVal prev_ = P->CUR_;
		(P->CUR_ = inst_);
		FVal dom_ = Do(F_create, {Get(inst_, A.out_), svgNs_});
		(P->CUR_ = prev_);
		return dom_;
	}
	FVal ns_ = (Is(Get(v_, A.t_), A.svg_) ? FVal(true) : (Is(Get(v_, A.t_), A.foreignObject_) ? svgNs_ : svgNs_));
	FVal el_ = Put(v_, A.dom_, (Truthy(ns_) ? Send(W.document_, A.createElementNS_, {P->SVGNS_, Get(v_, A.t_)}) : Send(W.document_, A.createElement_, {Get(v_, A.t_)})));
	Do(F_setProps, {el_, NewObj(), (T1 = Get(v_, A.p_), Truthy(T1) ? T1 : NewObj()), ns_});
	if (IsUndef((T2 = Get(v_, A.p_), IsNil(T2) ? FVal() : Get(T2, A.innerHTML_))))
	{
		FVal kids_ = Put(v_, A.kids_, Do(F_flatKids, {(T3 = Get(v_, A.k_), Truthy(T3) ? T3 : NewArr()), NewArr(), V(K[5])}));
		FVal inner_ = (Truthy(ns_) ? FVal(!Is(Get(v_, A.t_), A.foreignObject_)) : ns_);
		for (FIter Q1(kids_); Q1.Next();)
		{
			FVal c_ = Q1.Value;
			{
				Send(el_, A.appendChild_, {Do(F_create, {c_, inner_})});
			}
		}
	}
	else
	{
		Put(v_, A.kids_, NewArr());
	}
	if ((!IsUndef((T4 = Get(v_, A.p_), IsNil(T4) ? FVal() : Get(T4, A.value_))) && Is(Get(v_, A.t_), A.select_)))
	{
		Put(el_, A.value_, Get(Get(v_, A.p_), A.value_));
	}
	if (Truthy((T5 = Get(v_, A.p_), IsNil(T5) ? FVal() : Get(T5, A.ref_))))
	{
		Send(Get(v_, A.p_), A.ref_, {el_});
	}
	return el_;
}

/* line 128 */
static FVal F_fn_6(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	return FVal(SameValue(x_, GetAt(Get(P0->V[0], A.deps_), i_)));
}

/* patch, line 120 */
FVal F_patch(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7;
	const FVal& o_ = C[0];
	const FVal& n_ = C[1];
	const FVal& svgNs_ = C[2];
	if ((Same(o_, n_)))
	{
		return Do(F_domOf, {n_});
	}
	if (Is(Get(n_, A.t_), K[11]))
	{
		Put(n_, A.dom_, Get(o_, A.dom_));
		if ((!Same(Get(o_, A.s_), Get(n_, A.s_))))
		{
			Put(Get(o_, A.dom_), A.nodeValue_, Get(n_, A.s_));
		}
		return Get(n_, A.dom_);
	}
	if (IsType(Get(n_, A.t_), A.function_))
	{
		FEnvPtr E42 = NewEnv(nullptr, 1);
		E42->V[0] = Put(n_, A.inst_, Get(o_, A.inst_));
		Put(E42->V[0], A.props_, Do(F_propsOf, {n_}));
		if (Truthy(Get(Get(n_, A.t_), A.deps_)))
		{
			FVal d_ = Send(Get(n_, A.t_), A.deps_, {Get(E42->V[0], A.props_)});
			if ((((Truthy(Get(E42->V[0], A.deps_)) && (LenN(d_) == LenN(Get(E42->V[0], A.deps_)))) && Truthy(Send(d_, A.every_, {Fn(F_fn_6, E42)}))) && !Truthy(Send(P->dirtySet_, A.has_, {E42->V[0]}))))
			{
				return Do(F_domOf, {Get(E42->V[0], A.out_)});
			}
			Put(E42->V[0], A.deps_, d_);
		}
		Do(F_renderInst, {E42->V[0]});
		return Do(F_domOf, {Get(E42->V[0], A.out_)});
	}
	FVal ns_ = (Is(Get(n_, A.t_), A.svg_) ? FVal(true) : svgNs_);
	FVal el_ = Put(n_, A.dom_, Get(o_, A.dom_));
	Do(F_setProps, {el_, (T1 = Get(o_, A.p_), Truthy(T1) ? T1 : NewObj()), (T2 = Get(n_, A.p_), Truthy(T2) ? T2 : NewObj()), ns_});
	if (IsUndef((T3 = Get(n_, A.p_), IsNil(T3) ? FVal() : Get(T3, A.innerHTML_))))
	{
		Put(n_, A.kids_, Do(F_flatKids, {(T4 = Get(n_, A.k_), Truthy(T4) ? T4 : NewArr()), NewArr(), V(K[5])}));
		Do(F_patchKids, {el_, (T5 = Get(o_, A.kids_), Truthy(T5) ? T5 : NewArr()), Get(n_, A.kids_), (Truthy(ns_) ? FVal(!Is(Get(n_, A.t_), A.foreignObject_)) : ns_)});
	}
	else
	{
		Put(n_, A.kids_, NewArr());
	}
	if (((!IsUndef((T6 = Get(n_, A.p_), IsNil(T6) ? FVal() : Get(T6, A.value_))) && Is(Get(n_, A.t_), A.select_)) && (T7 = Get(el_, A.value_), !Same(T7, ToText(Get(Get(n_, A.p_), A.value_))))))
	{
		Put(el_, A.value_, Get(Get(n_, A.p_), A.value_));
	}
	return el_;
}

/* line 145 */
static FVal F_fn_7(const FCall& C)
{
	const FVal& o_ = C[0];
	return Arr({Get(o_, A.id_), o_});
}

/* patchKids, line 143 */
FVal F_patchKids(const FCall& C)
{
	const FVal& el_ = C[0];
	const FVal& olds_ = C[1];
	const FVal& news_ = C[2];
	const FVal& svgNs_ = C[3];
	if ((!Truthy(LenN(olds_)) && !Truthy(LenN(news_))))
	{
		return FVal();
	}
	FVal byId_ = NewMap(Send(olds_, A.map_, {Fn(F_fn_7, nullptr)}));
	FVal keep_ = NewSet(FVal());
	for (FIter Q1(news_); Q1.Next();)
	{
		FVal n_ = Q1.Value;
		FVal o_ = Send(byId_, A.get_, {Get(n_, A.id_)});
		if ((Truthy(o_) && Truthy(Do(F_sameType, {o_, n_}))))
		{
			Send(keep_, A.add_, {o_});
		}
	}
	for (FIter Q2(olds_); Q2.Next();)
	{
		FVal o_ = Q2.Value;
		{
			if (!Truthy(Send(keep_, A.has_, {o_})))
			{
				Do(F_drop, {o_, FVal(true)});
			}
		}
	}
	FVal cur_ = Get(el_, A.firstChild_);
	for (FIter Q3(news_); Q3.Next();)
	{
		FVal n_ = Q3.Value;
		FVal o_ = Send(byId_, A.get_, {Get(n_, A.id_)});
		if ((!Truthy(o_) || !Truthy(Send(keep_, A.has_, {o_}))))
		{
			Send(el_, A.insertBefore_, {Do(F_create, {n_, svgNs_}), cur_});
			continue;
		}
		FVal here_ = FVal((Same(Do(F_domOf, {o_}), cur_)));
		FVal dom_ = Do(F_patch, {o_, n_, svgNs_});
		if (Truthy(here_))
		{
			(cur_ = Get(dom_, A.nextSibling_));
		}
		else
		{
			Send(el_, A.insertBefore_, {dom_, cur_});
		}
	}
	return FVal();
}

/* clean, line 158 */
static FVal F_clean_1(const FCall& C)
{
	FVal T1, T2;
	const FVal& x_ = C[0];
	if (Truthy(Get(x_, A.inst_)))
	{
		Put(Get(x_, A.inst_), A.alive_, FVal(false));
		for (FIter Q1(Get(Get(x_, A.inst_), A.hooks_)); Q1.Next();)
		{
			FVal h_ = Q1.Value;
			{
				if ((Truthy(h_) && Truthy(Get(h_, A.stop_))))
				{
					Send(h_, A.stop_, {});
				}
			}
		}
		Call(FVal(C.Self), {Get(Get(x_, A.inst_), A.out_)});
		return FVal();
	}
	if (Truthy((T1 = Get(x_, A.p_), IsNil(T1) ? FVal() : Get(T1, A.ref_))))
	{
		Send(Get(x_, A.p_), A.ref_, {Null});
	}
	for (FIter Q2((T2 = Get(x_, A.kids_), Truthy(T2) ? T2 : NewArr())); Q2.Next();)
	{
		FVal c_ = Q2.Value;
		{
			Call(FVal(C.Self), {c_});
		}
	}
	return FVal();
}

/* drop, line 156 */
FVal F_drop(const FCall& C)
{
	const FVal& v_ = C[0];
	const FVal& detach_ = C[1];
	FVal dom_ = (Truthy(detach_) ? Do(F_domOf, {v_}) : Null);
	Call(Fn(F_clean_1, nullptr), {v_});
	if ((Truthy(dom_) && Truthy(Get(dom_, A.parentNode_))))
	{
		Send(dom_, A.remove_, {});
	}
	return FVal();
}

/* renderInst, line 165 */
FVal F_renderInst(const FCall& C)
{
	FVal T1;
	const FVal& inst_ = C[0];
	Send(P->dirtySet_, A.delete_, {inst_});
	FVal out_ = Do(F_runComp, {inst_});
	FVal old_ = Get(inst_, A.out_);
	FVal prev_ = P->CUR_;
	(P->CUR_ = inst_);
	if (Truthy(Do(F_sameType, {old_, out_})))
	{
		Do(F_patch, {old_, out_, Get(inst_, A.svgNs_)});
	}
	else
	{
		FVal at_ = Do(F_domOf, {old_});
		FVal dom_ = Do(F_create, {out_, Get(inst_, A.svgNs_)});
		(T1 = Get(at_, A.parentNode_), IsNil(T1) ? FVal() : Send(T1, A.replaceChild_, {dom_, at_}));
		Do(F_drop, {old_, FVal(false)});
	}
	Put(inst_, A.out_, out_);
	(P->CUR_ = prev_);
	return FVal();
}

/* setProps, line 179 */
FVal F_setProps(const FCall& C)
{
	const FVal& el_ = C[0];
	const FVal& a_ = C[1];
	const FVal& b_ = C[2];
	const FVal& svgNs_ = C[3];
	for (FKeyIter Q1(a_); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			if (!(Has(b_, k_)))
			{
				Do(F_setProp, {el_, k_, FVal(), GetAt(a_, k_), svgNs_});
			}
		}
	}
	for (FKeyIter Q2(b_); Q2.Next();)
	{
		FVal k_ = Q2.Value;
		{
			if (((Is(k_, A.value_) || Is(k_, A.checked_)) || (!Same(GetAt(a_, k_), GetAt(b_, k_)))))
			{
				Do(F_setProp, {el_, k_, GetAt(b_, k_), GetAt(a_, k_), svgNs_});
			}
		}
	}
	return FVal();
}

/* line 187 */
static FVal F_fn_8(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	FVal f_ = GetAt(P0->V[1], (Add(P0->V[0], V(K[14]))));
	if (Truthy(f_))
	{
		return Send(f_, A.call_, {P1->V[0], e_});
	}
	return FVal();
}

/* setProp, line 183 */
FVal F_setProp(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E64 = NewEnv(nullptr, 1);
	E64->V[0] = C[0];
	const FVal& k_ = C[1];
	const FVal& v_ = C[2];
	const FVal& old_ = C[3];
	const FVal& svgNs_ = C[4];
	if (((Is(k_, A.key_) || Is(k_, A.ref_)) || Is(k_, A.children_)))
	{
		return FVal();
	}
	if ((Is(GetAt(k_, 0.), A.o_) && Is(GetAt(k_, 1.), A.n_)))
	{
		FEnvPtr E65 = NewEnv(E64, 2);
		E65->V[0] = Send(Send(k_, A.slice_, {FVal(2.)}), A.toLowerCase_, {});
		E65->V[1] = (T1 = Get(E64->V[0], A._h_), Truthy(T1) ? T1 : Put(E64->V[0], A._h_, NewObj()));
		if (!Truthy(GetAt(E65->V[1], E65->V[0])))
		{
			Send(E64->V[0], A.addEventListener_, {E65->V[0], Fn(F_fn_8, E65), ((Is(E65->V[0], A.wheel_) || Is(E65->V[0], A.touchmove_)) ? Obj({{A.passive_, FVal(false)}}) : FVal())});
		}
		Put(E65->V[1], E65->V[0], FVal(true));
		Put(E65->V[1], (Add(E65->V[0], V(K[14]))), (Truthy(v_) ? v_ : Null));
		return FVal();
	}
	if (Is(k_, A.innerHTML_))
	{
		if ((!Same(v_, old_)))
		{
			Put(E64->V[0], A.innerHTML_, (IsNil(v_) ? V(K[5]) : v_));
		}
		return FVal();
	}
	if (((Is(k_, A.style_) && Truthy(v_)) && IsType(v_, A.object_)))
	{
		FVal o_ = ((Truthy(old_) && IsType(old_, A.object_)) ? old_ : NewObj());
		for (FKeyIter Q1(o_); Q1.Next();)
		{
			FVal s_ = Q1.Value;
			{
				if (!(Has(v_, s_)))
				{
					(Truthy(Send(s_, A.startsWith_, {V(K[15])})) ? Send(Get(E64->V[0], A.style_), A.removeProperty_, {s_}) : Put(Get(E64->V[0], A.style_), s_, V(K[5])));
				}
			}
		}
		for (FKeyIter Q2(v_); Q2.Next();)
		{
			FVal s_ = Q2.Value;
			{
				if ((!Same(GetAt(v_, s_), GetAt(o_, s_))))
				{
					(Truthy(Send(s_, A.startsWith_, {V(K[15])})) ? Send(Get(E64->V[0], A.style_), A.setProperty_, {s_, GetAt(v_, s_)}) : Put(Get(E64->V[0], A.style_), s_, (T2 = GetAt(v_, s_), IsNil(T2) ? V(K[5]) : T2)));
				}
			}
		}
		return FVal();
	}
	if ((Truthy(Send(P->PROPS_, A.has_, {k_})) && !Truthy(svgNs_)))
	{
		if (Is(k_, A.value_))
		{
			FVal s_ = (IsNil(v_) ? V(K[5]) : ToText(v_));
			if ((!Same(Get(E64->V[0], A.value_), s_)))
			{
				Put(E64->V[0], A.value_, s_);
			}
		}
		else
		{
			Put(E64->V[0], k_, ((((Is(k_, A.disabled_) || Is(k_, A.checked_)) || Is(k_, A.indeterminate_)) || Is(k_, A.selected_)) ? FVal(!!Truthy(v_)) : v_));
		}
		return FVal();
	}
	if (((IsUndef(v_) || IsNull(v_)) || (Same(v_, FVal(false)))))
	{
		Send(E64->V[0], A.removeAttribute_, {k_});
	}
	else
	{
		Send(E64->V[0], A.setAttribute_, {k_, ((Same(v_, FVal(true))) ? V(K[5]) : v_)});
	}
	return FVal();
}

/* line 210 */
static FVal F_fn_9(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	FVal v_ = (IsType(n_, A.function_) ? Call(n_, {Get(P0->V[0], A.v_)}) : n_);
	if (!SameValue(v_, Get(P0->V[0], A.v_)))
	{
		Put(P0->V[0], A.v_, v_);
		Do(F_redraw, {P1->V[0]});
	}
	return FVal();
}

/* useState, line 206 */
FVal F_useState(const FCall& C)
{
	FVal T1;
	FEnvPtr E73 = NewEnv(nullptr, 1);
	const FVal& init_ = C[0];
	E73->V[0] = P->CUR_;
	double i_ = Step(P->HOOK_, 1, false);
	if (!Truthy(GetAt(Get(E73->V[0], A.hooks_), i_)))
	{
		FEnvPtr E74 = NewEnv(E73, 1);
		E74->V[0] = (T1 = Get(E73->V[0], A.hooks_), Put(T1, FVal(i_), Obj({{A.v_, (IsType(init_, A.function_) ? Call(init_, {}) : init_)}})));
		Put(E74->V[0], A.set_, Fn(F_fn_9, E74));
	}
	return Arr({Get(GetAt(Get(E73->V[0], A.hooks_), i_), A.v_), Get(GetAt(Get(E73->V[0], A.hooks_), i_), A.set_)});
}

/* useRef, line 214 */
FVal F_useRef(const FCall& C)
{
	FVal T1;
	const FVal& init_ = C[0];
	FVal I_ = P->CUR_;
	double i_ = Step(P->HOOK_, 1, false);
	return (T1 = GetAt(Get(I_, A.hooks_), i_), Truthy(T1) ? T1 : Put(Get(I_, A.hooks_), FVal(i_), Obj({{A.current_, init_}})));
}

/* line 217 */
static FVal F_fn_10(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	const FVal& j_ = C[1];
	return FVal(SameValue(d_, GetAt(Get(P0->V[0], A.deps_), j_)));
}

/* useMemo, line 215 */
FVal F_useMemo(const FCall& C)
{
	FVal T1;
	FEnvPtr E78 = NewEnv(nullptr, 1);
	const FVal& fn_ = C[0];
	const FVal& deps_ = C[1];
	FVal I_ = P->CUR_;
	double i_ = Step(P->HOOK_, 1, false);
	E78->V[0] = GetAt(Get(I_, A.hooks_), i_);
	if ((((Truthy(E78->V[0]) && Truthy(deps_)) && (LenN(Get(E78->V[0], A.deps_)) == LenN(deps_))) && Truthy(Send(deps_, A.every_, {Fn(F_fn_10, E78)}))))
	{
		return Get(E78->V[0], A.v_);
	}
	return Get((T1 = Get(I_, A.hooks_), Put(T1, FVal(i_), Obj({{A.v_, Call(fn_, {})}, {A.deps_, (Truthy(deps_) ? deps_ : NewArr())}}))), A.v_);
}

/* line 222 */
static FVal F_fn_11(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	const FVal& j_ = C[1];
	return FVal(SameValue(d_, GetAt(Get(P0->V[2], A.deps_), j_)));
}

/* line 224 */
static FVal F_fn_12(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	if (!Truthy(Get(P0->V[1], A.alive_)))
	{
		return FVal();
	}
	(T1 = P0->V[3], !CanSend(T1, A.stop_) ? FVal() : Send(T1, A.stop_, {}));
	Put(P0->V[3], A.stop_, Null);
	FVal s_ = Call(P0->V[0], {});
	if (IsType(s_, A.function_))
	{
		Put(P0->V[3], A.stop_, s_);
	}
	return FVal();
}

/* useEffect, line 220 */
FVal F_useEffect(const FCall& C)
{
	FVal T1;
	FEnvPtr E80 = NewEnv(nullptr, 4);
	E80->V[0] = C[0];
	const FVal& deps_ = C[1];
	E80->V[1] = P->CUR_;
	double i_ = Step(P->HOOK_, 1, false);
	E80->V[2] = GetAt(Get(E80->V[1], A.hooks_), i_);
	if (((((Truthy(E80->V[2]) && Truthy(deps_)) && Truthy(Get(E80->V[2], A.deps_))) && (LenN(Get(E80->V[2], A.deps_)) == LenN(deps_))) && Truthy(Send(deps_, A.every_, {Fn(F_fn_11, E80)}))))
	{
		return FVal();
	}
	E80->V[3] = Put(Get(E80->V[1], A.hooks_), FVal(i_), Obj({{A.deps_, deps_}, {A.stop_, (T1 = E80->V[2], IsNil(T1) ? FVal() : Get(T1, A.stop_))}}));
	Send(P->pendingFx_, A.push_, {Fn(F_fn_12, E80)});
	return FVal();
}

/* line 226 */
static FVal F_fn_13(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_redraw, {P0->V[0]});
}

/* useRedraw, line 226 */
FVal F_useRedraw(const FCall& C)
{
	FEnvPtr E83 = NewEnv(nullptr, 1);
	E83->V[0] = P->CUR_;
	Step(P->HOOK_, 1, false);
	return Fn(F_fn_13, E83);
}

/* redraw, line 227 */
FVal F_redraw(const FCall& C)
{
	const FVal& inst_ = C[0];
	Send(P->dirtySet_, A.add_, {inst_});
	if (!Truthy(P->flushQueued_))
	{
		(P->flushQueued_ = FVal(true));
		Call(W.queueMicrotask_, {P->flush_});
	}
	return FVal();
}

/* redrawAll, line 229 */
FVal F_redrawAll(const FCall& C)
{
	if (Truthy(P->ROOT_))
	{
		Do(F_redraw, {P->ROOT_});
	}
	return FVal();
}

/* line 238 */
static FVal F_fn_14(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(Get(a_, A.depth_)) - Num(Get(b_, A.depth_))));
}

/* flush, line 230 */
FVal F_flush(const FCall& C)
{
	(P->flushQueued_ = FVal(false));
	if (Truthy(P->flushing_))
	{
		return FVal();
	}
	(P->flushing_ = FVal(true));
	{
		FFinally Q1([&]()
		{
			(P->flushing_ = FVal(false));
		});
		{
			double guard_ = 0.;
			while ((Truthy(Get(P->dirtySet_, A.size_)) || Truthy(LenN(P->pendingFx_))))
			{
				if (((++guard_) > 60.))
				{
					Send(P->dirtySet_, A.clear_, {});
					Put(P->pendingFx_, A.length_, FVal(0.));
					LogError({V(K[16])});
					break;
				}
				for (FIter Q2(Send(FArrB().Spread(P->dirtySet_).End(), A.sort_, {Fn(F_fn_14, nullptr)})); Q2.Next();)
				{
					FVal i_ = Q2.Value;
					{
						if (Truthy(Send(P->dirtySet_, A.has_, {i_})))
						{
							if (Truthy(Get(i_, A.alive_)))
							{
								Do(F_renderInst, {i_});
							}
							else
							{
								Send(P->dirtySet_, A.delete_, {i_});
							}
						}
					}
				}
				for (FIter Q3(Send(P->pendingFx_, A.splice_, {FVal(0.)})); Q3.Next();)
				{
					FVal f_ = Q3.Value;
					{
						try
						{
							Call(f_, {});
						}
						catch (const FThrow& Q4)
						{
							FVal e_ = Q4.Value;
							{
								LogError({e_});
							}
						}
					}
				}
			}
		}
	}
	return FVal();
}

/* mount, line 243 */
FVal F_mount(const FCall& C)
{
	const FVal& App_ = C[0];
	const FVal& el_ = C[1];
	FVal v_ = Obj({{A.t_, App_}, {A.p_, NewObj()}, {A.k_, NewArr()}});
	Put(el_, A.textContent_, V(K[5]));
	Send(el_, A.appendChild_, {Do(F_create, {v_, FVal(false)})});
	(P->ROOT_ = Get(v_, A.inst_));
	Do(F_flush, {});
	return FVal();
}

/* line 8 */
static FVal F_fn_15(const FCall& C)
{
	const FVal& __ = C[0];
	const FVal& e_ = C[1];
	return GetAt(P->ENT_, e_);
}

/* decodeText, line 8 */
FVal F_decodeText(const FCall& C)
{
	const FVal& s_ = C[0];
	return Send(s_, A.replace_, {Rx(7), Fn(F_fn_15, nullptr)});
}

/* domOf, line 79 */
FVal F_domOf(const FCall& C)
{
	const FVal& v_ = C[0];
	return (Truthy(Get(v_, A.inst_)) ? Do(F_domOf, {Get(Get(v_, A.inst_), A.out_)}) : Get(v_, A.dom_));
}

/* sameType, line 119 */
FVal F_sameType(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Same(Get(a_, A.t_), Get(b_, A.t_))));
}

/* cx, line 250 */
FVal F_cx(const FCall& C)
{
	FVal a_ = Rest(C, 0);
	return Send(Send(Send(a_, A.flat_, {}), A.filter_, {W.Boolean_}), A.join_, {V(K[6])});
}

/* fmt, line 261 */
FVal F_fmt(const FCall& C)
{
	FVal T1;
	const FVal& v_ = C[0];
	FVal digits_ = C[1];
	if (IsUndef(digits_)) digits_ = FVal(3.);
	if ((IsNil(v_) || Is(v_, K[5])))
	{
		return V(K[22]);
	}
	if (!IsType(v_, A.number_))
	{
		return ToText(v_);
	}
	if (!IsFinite(v_))
	{
		return ((Gt(v_, 0.)) ? V(K[23]) : V(K[24]));
	}
	double r_ = (JsRound((Num(v_) * (FMath::Pow(10., Num(digits_))))) / (FMath::Pow(10., Num(digits_))));
	double a_ = FMath::Abs(r_);
	return (T1 = ((r_ < 0.) ? V(K[25]) : V(K[5])), Add(T1, (((a_ < 1000.) && ((a_ >= 1e-06) || !Truthy(a_))) ? ToText(FVal(a_)) : Send(FVal(a_), A.toLocaleString_, {V(K[26]), Obj({{A.maximumFractionDigits_, digits_}})}))));
}

/* line 275 */
static FVal F_fn_16(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal(!IsUndef(GetAt(P0->V[0], x_)));
}

/* line 275 */
static FVal F_fn_17(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal(!IsUndef(GetAt(P0->V[1], x_)));
}

/* line 276 */
static FVal F_fn_18(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Do(F_same, {GetAt(P0->V[0], x_), GetAt(P0->V[1], x_)});
}

/* same, line 272 */
FVal F_same(const FCall& C)
{
	bool B1 = false;
	FEnvPtr E116 = NewEnv(nullptr, 2);
	E116->V[0] = C[0];
	E116->V[1] = C[1];
	if (SameValue(E116->V[0], E116->V[1]))
	{
		return FVal(true);
	}
	if (((((!Truthy(E116->V[0]) || !Truthy(E116->V[1])) || !IsType(E116->V[0], A.object_)) || !IsType(E116->V[1], A.object_)) || (B1 = IsArr(E116->V[0]), B1 != IsArr(E116->V[1]))))
	{
		return FVal(false);
	}
	FVal k_ = Send(Keys(E116->V[0]), A.filter_, {Fn(F_fn_16, E116)});
	FVal l_ = Send(Keys(E116->V[1]), A.filter_, {Fn(F_fn_17, E116)});
	return ((LenN(k_) == LenN(l_)) ? Send(k_, A.every_, {Fn(F_fn_18, E116)}) : FVal(false));
}

/* setAt, line 279 */
FVal F_setAt(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& o_ = C[0];
	const FVal& path_ = C[1];
	const FVal& v_ = C[2];
	FVal p_ = (IsArr(path_) ? FArrB().Spread(path_).End() : Send(ToText(path_), A.split_, {V(K[27])}));
	FVal last_ = Send(p_, A.pop_, {});
	FVal at_ = o_;
	for (FIter Q1(p_); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			(at_ = (T1 = at_, T2 = k_, T3 = Get(T1, T2), IsNil(T3) ? Put(T1, T2, NewObj()) : T3));
		}
	}
	if (IsUndef(v_))
	{
		if (IsArr(at_))
		{
			Send(at_, A.splice_, {FVal(Num(last_)), FVal(1.)});
		}
		else
		{
			(Del(at_, last_));
		}
	}
	else
	{
		Put(at_, last_, v_);
	}
	return FVal();
}

/* hash32, line 289 */
FVal F_hash32(const FCall& C)
{
	double D1 = 0;
	const FVal& s_ = C[0];
	double h_ = 2166136261.;
	{
		double i_ = 0.;
		for (; (i_ < LenN(s_)); void((i_++)))
		{
			(h_ = (double(int32(uint32(I32((D1 = h_, double(I32(D1) ^ I32(Num(Send(s_, A.charCodeAt_, {FVal(i_)}))))))) * uint32(I32(16777619.))))));
		}
	}
	return FVal((double(uint32(I32(h_)) >> (I32(0.) & 31))));
}

/* next, line 294 */
static FVal F_next_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	(P0->V[0] = FVal((double(I32(((double(int32(uint32(I32(Num(P0->V[0]))) * uint32(I32(196314165.))))) + 907633515.)) | I32(0.)))));
	Put(P0->V[2], FVal(0.), FVal((double(I32(1065353216.) | I32((double(uint32(I32(Num(P0->V[0]))) >> (I32(9.) & 31))))))));
	return FVal((Num(GetAt(P0->V[1], 0.)) - 1.));
}

/* line 295 */
static FVal F_fn_19(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return FVal((double(I32(Num(P0->V[0])) | I32(0.))));
}

/* stream, line 291 */
FVal F_stream(const FCall& C)
{
	FEnvPtr E131 = NewEnv(nullptr, 3);
	const FVal& seed_ = C[0];
	E131->V[0] = FVal((double(I32(Num(seed_)) | I32(0.))));
	E131->V[1] = New(A.Float32Array_, {FVal(1.)});
	E131->V[2] = New(A.Uint32Array_, {Get(E131->V[1], A.buffer_)});
	FVal next_ = Fn(F_next_1, E131);
	Put(next_, A.state_, Fn(F_fn_19, E131));
	return next_;
}

/* clone, line 253 */
FVal F_clone(const FCall& C)
{
	const FVal& v_ = C[0];
	return Call(W.structuredClone_, {v_});
}

/* clamp, line 254 */
FVal F_clamp(const FCall& C)
{
	const FVal& v_ = C[0];
	const FVal& a_ = C[1];
	const FVal& b_ = C[2];
	return FVal(JsMin({Num(b_), JsMax({Num(a_), Num(v_)})}));
}

/* lerp, line 255 */
FVal F_lerp(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	const FVal& t_ = C[2];
	return (Add(a_, FVal(((Num(b_) - Num(a_)) * Num(t_)))));
}

/* line 256 */
static FVal F_fn_20(const FCall& C)
{
	const FVal& x_ = C[0];
	const FVal& y_ = C[1];
	return (Add(x_, y_));
}

/* sum, line 256 */
FVal F_sum(const FCall& C)
{
	const FVal& a_ = C[0];
	return Send(a_, A.reduce_, {Fn(F_fn_20, nullptr), FVal(0.)});
}

/* line 257 */
static FVal F_fn_21(const FCall& C)
{
	const FVal& __ = C[0];
	const FVal& i_ = C[1];
	return i_;
}

/* range, line 257 */
FVal F_range(const FCall& C)
{
	const FVal& n_ = C[0];
	return ArrayFrom(Obj({{A.length_, n_}}), Fn(F_fn_21, nullptr));
}

/* uniq, line 258 */
FVal F_uniq(const FCall& C)
{
	const FVal& a_ = C[0];
	return FArrB().Spread(NewSet(a_)).End();
}

/* isObj, line 259 */
FVal F_isObj(const FCall& C)
{
	FVal T1;
	const FVal& v_ = C[0];
	return (T1 = (Truthy(v_) ? FVal(IsType(v_, A.object_)) : v_), Truthy(T1) ? FVal(!IsArr(v_)) : T1);
}

/* plural, line 260 */
FVal F_plural(const FCall& C)
{
	const FVal& n_ = C[0];
	const FVal& one_ = C[1];
	const FVal& many_ = C[2];
	return (Add((Add(Do(F_fmt, {n_}), V(K[21]))), ((Same(n_, FVal(1.))) ? one_ : (Truthy(many_) ? many_ : (Add(one_, V(A.s_)))))));
}

/* signed, line 269 */
FVal F_signed(const FCall& C)
{
	FVal T1;
	const FVal& v_ = C[0];
	const FVal& d_ = C[1];
	return (T1 = ((Gt(v_, 0.)) ? V(K[28]) : V(K[5])), Add(T1, Do(F_fmt, {v_, d_})));
}

/* pct, line 270 */
FVal F_pct(const FCall& C)
{
	const FVal& v_ = C[0];
	const FVal& d_ = C[1];
	double p_ = (Num(v_) * 100.);
	return (Add(Do(F_fmt, {FVal(p_), (IsNil(d_) ? FVal((((p_ != 0.) && (FMath::Abs(p_) < 1.)) ? 2. : ((FMath::Abs(p_) < 10.) ? 1. : ((Truthy((Mod(p_, 1.))) && (FMath::Abs(p_) > 99.)) ? 2. : (Truthy((Mod(p_, 1.))) ? 1. : 0.))))) : d_)}), V(K[29])));
}

/* clock, line 271 */
FVal F_clock(const FCall& C)
{
	FVal T1;
	const FVal& s_ = C[0];
	double h_ = (Mod(FMath::FloorToDouble((Num(s_) / 60.)), 24.));
	double m_ = FMath::FloorToDouble((Mod(Num(s_), 60.)));
	return (T1 = (Add(Send(ToText(FVal(h_)), A.padStart_, {FVal(2.), V(K[30])}), V(K[31]))), Add(T1, Send(ToText(FVal(m_)), A.padStart_, {FVal(2.), V(K[30])})));
}

/* line 278 */
static FVal F_fn_22(const FCall& C)
{
	const FVal& v_ = C[0];
	const FVal& k_ = C[1];
	return (IsNil(v_) ? FVal() : GetAt(v_, k_));
}

/* getAt, line 278 */
FVal F_getAt(const FCall& C)
{
	const FVal& o_ = C[0];
	const FVal& path_ = C[1];
	return Send((IsArr(path_) ? path_ : Send(ToText(path_), A.split_, {V(K[27])})), A.reduce_, {Fn(F_fn_22, nullptr), o_});
}

/* words, line 285 */
FVal F_words(const FCall& C)
{
	const FVal& s_ = C[0];
	return Send(ToText(s_), A.replace_, {Rx(8), V(K[6])});
}

/* line 286 */
static FVal F_fn_23(const FCall& C)
{
	const FVal& c_ = C[0];
	return Send(c_, A.toUpperCase_, {});
}

/* title, line 286 */
FVal F_title(const FCall& C)
{
	const FVal& s_ = C[0];
	return Send(Do(F_words, {s_}), A.replace_, {Rx(9), Fn(F_fn_23, nullptr)});
}

/* slug, line 287 */
FVal F_slug(const FCall& C)
{
	const FVal& s_ = C[0];
	FVal r_ = Send(Send(Send(Send(Send(Send(Send(ToText(s_), A.normalize_, {V(A.NFD_)}), A.replace_, {Rx(10), V(K[5])}), A.replace_, {Rx(11), V(A.i_)}), A.toLowerCase_, {}), A.replace_, {Rx(12), V(A.__)}), A.replace_, {Rx(13), V(K[5])}), A.slice_, {FVal(0.), FVal(60.)});
	return (Truthy(Send(Rx(14), A.test_, {r_})) ? r_ : (Truthy(r_) ? (Add(V(A.n__), r_)) : V(K[5])));
}

/* recall, line 313 */
FVal F_recall(const FCall& C)
{
	const FVal& r_ = C[0];
	const FVal& what_ = C[1];
	const FVal& fn_ = C[2];
	if (Truthy(P->writing_))
	{
		return Call(fn_, {});
	}
	FVal mine_ = Send(P->memory_, A.get_, {r_});
	if (!Truthy(mine_))
	{
		Send(P->memory_, A.set_, {r_, (mine_ = NewObj())});
	}
	FVal known_ = GetAt(mine_, what_);
	if ((!Truthy(known_) || !Truthy(Do(F_stillSame, {Get(known_, A.looks_)}))))
	{
		FVal outer_ = P->looks_;
		(P->looks_ = NewArr());
		{
			FFinally Q1([&]()
			{
				(P->looks_ = outer_);
			});
			{
				(known_ = Obj({{A.out_, Call(fn_, {})}, {A.looks_, P->looks_}}));
			}
		}
		Put(mine_, what_, known_);
	}
	if (Truthy(P->looks_))
	{
		for (FIter Q2(Get(known_, A.looks_)); Q2.Next();)
		{
			FVal x_ = Q2.Value;
			{
				Send(P->looks_, A.push_, {x_});
			}
		}
	}
	return Get(known_, A.out_);
}

/* touch, line 321 */
FVal F_touch(const FCall& C)
{
	(StepAt(P->S_, A.rev_, 1, false));
	Do(F_redrawAll, {});
	return FVal();
}

/* own, line 326 */
static FVal F_own_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& kind_ = C[0];
	if (!Truthy(Send(P0->V[2], A.has_, {kind_})))
	{
		Put(P0->V[1], kind_, FObjB().Spread(GetAt(P0->V[1], kind_)).End());
		Send(P0->V[2], A.set_, {kind_, NewSet(FVal())});
	}
	return GetAt(P0->V[1], kind_);
}

/* rec, line 329 */
static FVal F_rec_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& kind_ = C[0];
	const FVal& id_ = C[1];
	FVal t_ = Call(P0->V[3], {kind_});
	if (!Truthy(GetAt(t_, id_)))
	{
		Throw(NewError((Add((Add((Add((Add(V(K[32]), kind_)), V(K[33]))), id_)), V(K[34])))));
	}
	if (!Truthy(Send(Send(P0->V[2], A.get_, {kind_}), A.has_, {id_})))
	{
		Put(t_, id_, Do(F_clone, {GetAt(t_, id_)}));
		Send(Send(P0->V[2], A.get_, {kind_}), A.add_, {id_});
	}
	return GetAt(t_, id_);
}

/* add, line 330 */
static FVal F_add_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& kind_ = C[0];
	const FVal& r_ = C[1];
	FVal t_ = Call(P0->V[3], {kind_});
	if (Truthy(GetAt(t_, Get(r_, A.id_))))
	{
		Throw(NewError((Add((Add(V(K[35]), Get(r_, A.id_))), V(K[36])))));
	}
	Put(t_, Get(r_, A.id_), r_);
	Send(Send(P0->V[2], A.get_, {kind_}), A.add_, {Get(r_, A.id_)});
	return r_;
}

/* drop, line 331 */
static FVal F_drop_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& kind_ = C[0];
	const FVal& id_ = C[1];
	(Del(Call(P0->V[3], {kind_}), id_));
	return FVal();
}

/* line 332 */
static FVal F_fn_24(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	FVal r_ = ItemAt(Q1, 1);
	return ((Same(k_, P0->V[0])) ? Arr({P0->V[1], FObjB().Spread(Do(F_clone, {r_})).Set(A.id_, P0->V[1]).End()}) : Arr({k_, r_}));
}

/* move, line 332 */
static FVal F_move_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E152 = NewEnv(P0, 2);
	const FVal& kind_ = C[0];
	E152->V[0] = C[1];
	E152->V[1] = C[2];
	FVal t_ = Call(P0->V[3], {kind_});
	if (Truthy(GetAt(t_, E152->V[1])))
	{
		Throw(NewError((Add((Add(V(K[35]), E152->V[1])), V(K[36])))));
	}
	Put(P0->V[1], kind_, FromEntries(Send(Entries(t_), A.map_, {Fn(F_fn_24, E152)})));
	Send(P0->V[2], A.set_, {kind_, NewSet(Arr({E152->V[1]}))});
	return FVal();
}

/* line 337 */
static FVal F_fn_26(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& i_ = C[0];
	return FVal((Same(GetAt(GetAt(P1->V[1], P0->V[0]), i_), (T1 = GetAt(P1->V[0], P0->V[0]), IsNil(T1) ? FVal() : GetAt(T1, i_)))));
}

/* line 337 */
static FVal F_fn_25(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	double D1 = 0;
	FEnvPtr E160 = NewEnv(P0, 1);
	E160->V[0] = C[0];
	return ((Same(GetAt(P0->V[1], E160->V[0]), GetAt(P0->V[0], E160->V[0]))) ? FVal(true) : ((D1 = LenN(Keys(GetAt(P0->V[1], E160->V[0]))), D1 == LenN(Keys((T1 = GetAt(P0->V[0], E160->V[0]), Truthy(T1) ? T1 : NewObj())))) ? Send(Keys(GetAt(P0->V[1], E160->V[0])), A.every_, {Fn(F_fn_26, E160)}) : FVal(false)));
}

/* edit, line 324 */
FVal F_edit(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E145 = NewEnv(nullptr, 4);
	const FVal& label_ = C[0];
	const FVal& fn_ = C[1];
	const FVal& merge_ = C[2];
	E145->V[0] = Get(P->S_, A.db_);
	E145->V[1] = FObjB().Spread(E145->V[0]).End();
	E145->V[2] = NewMap(FVal());
	E145->V[3] = Fn(F_own_1, E145);
	FVal w_ = Obj({{A.db_, E145->V[1]}, {A.rec_, Fn(F_rec_2, E145)}, {A.add_, Fn(F_add_1, E145)}, {A.drop_, Fn(F_drop_2, E145)}, {A.move_, Fn(F_move_1, E145)}});
	(P->writing_ = FVal(true));
	{
		FFinally Q1([&]()
		{
			(P->writing_ = FVal(false));
		});
		try
		{
			Call(fn_, {w_});
		}
		catch (const FThrow& Q2)
		{
			FVal e_ = Q2.Value;
			{
				Do(F_toast, {Get(e_, A.message_), V(A.bad_)});
				return FVal(false);
			}
		}
	}
	for (FIter Q3(E145->V[2]); Q3.Next();)
	{
		const FVal Q4 = AsList(Q3.Value);
		FVal kind_ = ItemAt(Q4, 0);
		FVal ids_ = ItemAt(Q4, 1);
		{
			for (FIter Q5(ids_); Q5.Next();)
			{
				FVal id_ = Q5.Value;
				{
					if (((Truthy(GetAt(GetAt(E145->V[1], kind_), id_)) && Truthy((T1 = GetAt(E145->V[0], kind_), IsNil(T1) ? FVal() : GetAt(T1, id_)))) && Truthy(Do(F_same, {GetAt(GetAt(E145->V[1], kind_), id_), GetAt(GetAt(E145->V[0], kind_), id_)}))))
					{
						Put(GetAt(E145->V[1], kind_), id_, GetAt(GetAt(E145->V[0], kind_), id_));
					}
				}
			}
		}
	}
	if (Truthy(Send(Keys(E145->V[1]), A.every_, {Fn(F_fn_25, E145)})))
	{
		return FVal(false);
	}
	FVal last_ = GetAt(Get(P->S_, A.undo_), (LenN(Get(P->S_, A.undo_)) - 1.));
	if ((((Truthy(merge_) && Truthy(last_)) && (Same(Get(last_, A.merge_), merge_))) && ((DateNow() - Num(Get(last_, A.at_))) < 1200.)))
	{
		Put(last_, A.at_, FVal(DateNow()));
		Put(last_, A.label_, label_);
	}
	else
	{
		(T2 = Get(P->S_, A.undo_), Send(T2, A.push_, {Obj({{A.db_, E145->V[0]}, {A.added_, Get(P->D_, A.added_)}, {A.era_, Get(P->D_, A.era_)}, {A.label_, label_}, {A.merge_, merge_}, {A.at_, FVal(DateNow())}, {A.where_, Obj({{A.module_, Get(Get(P->S_, A.ui_), A.module_)}, {A.rec_, GetAt(Get(Get(P->S_, A.ui_), A.rec_), Get(Get(P->S_, A.ui_), A.module_))}})}})}));
	}
	if ((LenN(Get(P->S_, A.undo_)) > 300.))
	{
		Send(Get(P->S_, A.undo_), A.shift_, {});
	}
	Put(Get(P->S_, A.redo_), A.length_, FVal(0.));
	Put(P->S_, A.db_, E145->V[1]);
	Do(F_invalidate, {});
	Do(F_autosave, {});
	Do(F_touch, {});
	return FVal(true);
}

/* line 358 */
static FVal F_fn_27(const FCall& C)
{
	const FVal& c_ = C[0];
	return Send(c_, A.toLowerCase_, {});
}

/* stepHistory, line 349 */
FVal F_stepHistory(const FCall& C)
{
	FVal T1;
	const FVal& back_ = C[0];
	if (Truthy(Do(F_heldBack, {})))
	{
		return FVal();
	}
	FVal from_ = (Truthy(back_) ? Get(P->S_, A.undo_) : Get(P->S_, A.redo_));
	FVal to_ = (Truthy(back_) ? Get(P->S_, A.redo_) : Get(P->S_, A.undo_));
	FVal e_ = Send(from_, A.pop_, {});
	if (!Truthy(e_))
	{
		return FVal();
	}
	Send(to_, A.push_, {FObjB().Spread(e_).Set(A.db_, Get(P->S_, A.db_)).Set(A.added_, Get(P->D_, A.added_)).Set(A.era_, Get(P->D_, A.era_)).End()});
	Put(P->S_, A.db_, Get(e_, A.db_));
	if (((Same(Get(e_, A.era_), Get(P->D_, A.era_))) && !Truthy(Do(F_same, {Get(e_, A.added_), Get(P->D_, A.added_)}))))
	{
		Do(F_rebuild, {Get(e_, A.added_)});
	}
	if (Truthy(Get(e_, A.rename_)))
	{
		(Truthy(back_) ? Do(F_renameInWorld, {Get(Get(e_, A.rename_), A.kind_), Get(Get(e_, A.rename_), A.to_), Get(Get(e_, A.rename_), A.from_)}) : Do(F_renameInWorld, {Get(Get(e_, A.rename_), A.kind_), Get(Get(e_, A.rename_), A.from_), Get(Get(e_, A.rename_), A.to_)}));
	}
	if (((!Same(Get(Get(e_, A.where_), A.module_), Get(Get(P->S_, A.ui_), A.module_))) || (Truthy(Get(Get(e_, A.where_), A.rec_)) && (!Same(Get(Get(e_, A.where_), A.rec_), GetAt(Get(Get(P->S_, A.ui_), A.rec_), Get(Get(P->S_, A.ui_), A.module_)))))))
	{
		Put(Get(P->S_, A.ui_), A.module_, Get(Get(e_, A.where_), A.module_));
		if (Truthy(Get(Get(e_, A.where_), A.rec_)))
		{
			Put(Get(Get(P->S_, A.ui_), A.rec_), Get(Get(e_, A.where_), A.module_), Get(Get(e_, A.where_), A.rec_));
		}
	}
	Do(F_invalidate, {});
	Do(F_autosave, {});
	Do(F_touch, {});
	Do(F_toast, {(T1 = (Truthy(back_) ? V(K[37]) : V(K[38])), Add(T1, Send(Get(e_, A.label_), A.replace_, {Rx(9), Fn(F_fn_27, nullptr)})))});
	return FVal();
}

/* line 363 */
static FVal F_fn_28(const FCall& C)
{
	const FVal Q1 = Get(P->S_, A.ui_);
	FVal lib_ = Get(Q1, A.lib_);
	FVal insp_ = Get(Q1, A.insp_);
	FVal dockUp_ = Get(Q1, A.dockUp_);
	FVal dockH_ = Get(Q1, A.dockH_);
	FVal libW_ = Get(Q1, A.libW_);
	FVal inspW_ = Get(Q1, A.inspW_);
	FVal r_ = Get(Q1, A.rec_);
	FVal view_ = Get(Q1, A.view_);
	Send(P->store_, A.set_, {Get(P->STORE_, A.layout_), JsonText(Obj({{A.lib_, lib_}, {A.insp_, insp_}, {A.dockUp_, dockUp_}, {A.dockH_, dockH_}, {A.libW_, libW_}, {A.inspW_, inspW_}, {A.rec_, (Is(Get(P->D_, A.key_), A.example_) ? r_ : NewObj())}, {A.view_, view_}}))});
	return FVal();
}

/* saveLayout, line 361 */
FVal F_saveLayout(const FCall& C)
{
	Call(W.clearTimeout_, {P->layoutTimer_});
	(P->layoutTimer_ = Call(W.setTimeout_, {Fn(F_fn_28, nullptr), FVal(300.)}));
	return FVal();
}

/* show, line 368 */
FVal F_show(const FCall& C)
{
	const FVal& k_ = C[0];
	FVal on_ = C[1];
	if (IsUndef(on_)) on_ = FVal(!Truthy(Do(F_shows, {k_})));
	if (Truthy(Do(F_lies, {k_})))
	{
		Put(Get(P->S_, A.ui_), A.over_, (Truthy(on_) ? k_ : Null));
	}
	else
	{
		Put(Get(P->S_, A.ui_), k_, on_);
		Do(F_saveLayout, {});
	}
	Do(F_redrawAll, {});
	return FVal();
}

/* walk, line 381 */
static FVal F_walk_1(const FCall& C)
{
	const FVal& v_ = C[0];
	if ((IsType(v_, A.number_) && (!IsFinite(v_) || (IsInteger(v_) && !IsSafeInteger(v_)))))
	{
		Throw(NewError(V(K[49])));
	}
	if ((Truthy(v_) && IsType(v_, A.object_)))
	{
		Send(Values(v_), A.forEach_, {FVal(C.Self)});
	}
	return FVal();
}

/* parseStrict, line 372 */
FVal F_parseStrict(const FCall& C)
{
	const FVal& text_ = C[0];
	if ((Gt(Get(New(A.Blob_, {Arr({text_})}), A.size_), (double(int32(uint32(I32(4.)) << (I32(20.) & 31)))))))
	{
		Throw(NewError(V(K[39])));
	}
	FVal value_ = JsonParse(text_);
	FVal stack_ = NewArr();
	for (FIter Q1(Send(text_, A.matchAll_, {Rx(16)})); Q1.Next();)
	{
		FVal m_ = Q1.Value;
		FVal t_ = GetAt(m_, 0.);
		if ((Is(t_, K[40]) || Is(t_, K[41])))
		{
			Send(stack_, A.push_, {NewSet(FVal())});
			if ((LenN(stack_) > 64.))
			{
				Throw(NewError(V(K[42])));
			}
		}
		else
		{
			if ((Is(t_, K[43]) || Is(t_, K[44])))
			{
				Send(stack_, A.pop_, {});
			}
			else
			{
				if (Truthy(Send(t_, A.endsWith_, {V(K[31])})))
				{
					FVal k_ = JsonParse(Send(t_, A.slice_, {FVal(0.), FVal((-1.))}));
					FVal s_ = GetAt(stack_, (LenN(stack_) - 1.));
					if (Truthy(Send(s_, A.has_, {k_})))
					{
						Throw(NewError((Add((Add(V(K[45]), k_)), V(K[46])))));
					}
					if (((Is(k_, A.__proto___) || Is(k_, A.constructor_)) || Is(k_, A.prototype_)))
					{
						Throw(NewError((Add((Add(V(K[47]), k_)), V(K[48])))));
					}
					Send(s_, A.add_, {k_});
				}
			}
		}
	}
	Call(Fn(F_walk_1, nullptr), {value_});
	return value_;
}

/* rec, line 309 */
FVal F_rec(const FCall& C)
{
	FVal T1, T2;
	const FVal& kind_ = C[0];
	const FVal& id_ = C[1];
	FVal db_ = C[2];
	if (IsUndef(db_)) db_ = Get(P->S_, A.db_);
	FVal r_ = (T1 = db_, IsNil(T1) ? FVal() : (T2 = GetAt(T1, kind_), IsNil(T2) ? FVal() : GetAt(T2, id_)));
	if (Truthy(P->looks_))
	{
		Send(P->looks_, A.push_, {((Same(db_, Get(P->S_, A.db_))) ? kind_ : V(K[5])), id_, r_});
	}
	return r_;
}

/* all, line 310 */
FVal F_all(const FCall& C)
{
	FVal T1;
	const FVal& kind_ = C[0];
	FVal db_ = C[1];
	if (IsUndef(db_)) db_ = Get(P->S_, A.db_);
	FVal l_ = (T1 = db_, IsNil(T1) ? FVal() : GetAt(T1, kind_));
	if (Truthy(P->looks_))
	{
		Send(P->looks_, A.push_, {((Same(db_, Get(P->S_, A.db_))) ? kind_ : V(K[5])), Null, l_});
	}
	return Values((Truthy(l_) ? l_ : NewObj()));
}

/* stillSame, line 311 */
FVal F_stillSame(const FCall& C)
{
	FVal T1;
	const FVal& l_ = C[0];
	{
		double i_ = 0.;
		for (; (i_ < LenN(l_)); void((i_ += 3.)))
		{
			FVal of_ = GetAt(Get(P->S_, A.db_), GetAt(l_, i_));
			if ((!Truthy(GetAt(l_, i_)) || (!Same((IsNull(GetAt(l_, (i_ + 1.))) ? of_ : (T1 = of_, IsNil(T1) ? FVal() : GetAt(T1, GetAt(l_, (i_ + 1.))))), GetAt(l_, (i_ + 2.))))))
			{
				return FVal(false);
			}
		}
	}
	return FVal(true);
}

/* line 348 */
static FVal F_fn_29(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	return Call(P0->V[2], {Send(w_, A.rec_, {P0->V[0], P0->V[1]}), w_});
}

/* change, line 348 */
FVal F_change(const FCall& C)
{
	FEnvPtr E163 = NewEnv(nullptr, 3);
	E163->V[0] = C[0];
	E163->V[1] = C[1];
	const FVal& label_ = C[2];
	E163->V[2] = C[3];
	const FVal& merge_ = C[4];
	return Do(F_edit, {label_, Fn(F_fn_29, E163), merge_});
}

/* lies, line 366 */
FVal F_lies(const FCall& C)
{
	const FVal& k_ = C[0];
	return FVal((Lt(Get(W.window_, A.innerWidth_), (Is(k_, A.lib_) ? 940. : 1180.))));
}

/* shows, line 367 */
FVal F_shows(const FCall& C)
{
	const FVal& k_ = C[0];
	return (Truthy(Do(F_lies, {k_})) ? FVal((Same(Get(Get(P->S_, A.ui_), A.over_), k_))) : GetAt(Get(P->S_, A.ui_), k_));
}

/* line 370 */
static FVal F_fn_30(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_show, {P0->V[0], FVal(false)});
}

/* drawerEnd, line 370 */
FVal F_drawerEnd(const FCall& C)
{
	FVal T1;
	FEnvPtr E174 = NewEnv(nullptr, 1);
	E174->V[0] = C[0];
	const FVal& what_ = C[1];
	const FVal& key_ = C[2];
	return (T1 = Do(F_lies, {E174->V[0]}), Truthy(T1) ? Do(F_html, {Tpl(0), (Add((Add(V(K[56]), E174->V[0])), V(A.end_))), (Add(E174->V[0], V(A.End_))), (Add(V(K[57]), what_)), Cat({V(K[57]), what_, V(K[58]), key_}), Fn(F_fn_30, E174), Do(F_icon, {V(A.x_)})}) : T1);
}

/* invalidate, line 390 */
FVal F_invalidate(const FCall& C)
{
	(P->derived_ = NewMap(FVal()));
	return FVal();
}

/* once, line 391 */
FVal F_once(const FCall& C)
{
	const FVal& key_ = C[0];
	const FVal& fn_ = C[1];
	FVal d_ = Send(P->derived_, A.get_, {key_});
	if ((!Truthy(d_) || (Truthy(P->looks_) && !Truthy(Get(d_, A.looks_)))))
	{
		FVal outer_ = P->looks_;
		(P->looks_ = (Truthy(outer_) ? NewArr() : outer_));
		{
			FFinally Q1([&]()
			{
				(P->looks_ = outer_);
			});
			{
				(d_ = Obj({{A.out_, Call(fn_, {})}, {A.looks_, P->looks_}}));
			}
		}
		Send(P->derived_, A.set_, {key_, d_});
	}
	if (Truthy(P->looks_))
	{
		for (FIter Q2(Get(d_, A.looks_)); Q2.Next();)
		{
			FVal x_ = Q2.Value;
			{
				Send(P->looks_, A.push_, {x_});
			}
		}
	}
	return Get(d_, A.out_);
}

/* line 408 */
static FVal F_fn_31(const FCall& C)
{
	Put(P->S_, A.toast_, Null);
	Do(F_redrawAll, {});
	return FVal();
}

/* toast, line 405 */
FVal F_toast(const FCall& C)
{
	const FVal& text_ = C[0];
	FVal tone_ = C[1];
	if (IsUndef(tone_)) tone_ = V(K[5]);
	const FVal& act_ = C[2];
	Put(P->S_, A.toast_, Obj({{A.text_, text_}, {A.tone_, tone_}, {A.act_, act_}, {A.id_, FVal(DateNow())}}));
	Call(W.clearTimeout_, {P->toastTimer_});
	(P->toastTimer_ = Call(W.setTimeout_, {Fn(F_fn_31, nullptr), FVal((Is(tone_, A.bad_) ? 5200. : (Truthy(act_) ? 6500. : 2800.)))}));
	Do(F_redrawAll, {});
	return FVal();
}

/* copyText, line 416 */
FVal F_copyText(const FCall& C)
{
	const FVal& text_ = C[0];
	FVal what_ = C[1];
	if (IsUndef(what_)) what_ = V(A.Copied_);
	try
	{
		Await(Send(Get(W.navigator_, A.clipboard_), A.writeText_, {text_}));
	}
	catch (const FThrow& Q1)
	{
		(void)Q1;
		{
			FVal t_ = Send(W.document_, A.createElement_, {V(A.textarea_)});
			Put(t_, A.value_, text_);
			Send(Get(W.document_, A.body_), A.append_, {t_});
			Send(t_, A.select_, {});
			Send(W.document_, A.execCommand_, {V(A.copy_)});
			Send(t_, A.remove_, {});
		}
	}
	Do(F_toast, {what_});
	return FVal();
}

/* on, line 428 */
static FVal F_on_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& m_ = C[0];
	if (!Truthy(P0->V[8]))
	{
		if ((Lt(JsHypot({(Num(Get(m_, A.clientX_)) - Num(P0->V[6])), (Num(Get(m_, A.clientY_)) - Num(P0->V[7]))}), P0->V[4])))
		{
			return FVal();
		}
		(P0->V[8] = FVal(true));
		(T1 = P0->V[5], IsNil(T1) ? FVal() : Call(T1, {P0->V[0]}));
	}
	if (Truthy(P0->V[3]))
	{
		Put(Get(Get(W.document_, A.documentElement_), A.style_), A.cursor_, P0->V[3]);
	}
	Send(Get(Get(W.document_, A.documentElement_), A.classList_), A.add_, {V(A.dragging_)});
	(T2 = P0->V[1], IsNil(T2) ? FVal() : Call(T2, {Obj({{A.dx_, FVal((Num(Get(m_, A.clientX_)) - Num(P0->V[6])))}, {A.dy_, FVal((Num(Get(m_, A.clientY_)) - Num(P0->V[7])))}, {A.x_, Get(m_, A.clientX_)}, {A.y_, Get(m_, A.clientY_)}, {A.e_, m_}})}));
	return FVal();
}

/* off, line 434 */
static FVal F_off_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& m_ = C[0];
	Send(W.window_, A.removeEventListener_, {V(A.pointermove_), P0->V[10]});
	Send(W.window_, A.removeEventListener_, {V(A.pointerup_), P0->V[11]});
	Send(W.window_, A.removeEventListener_, {V(A.pointercancel_), P0->V[11]});
	Send(W.window_, A.removeEventListener_, {V(A.keydown_), P0->V[12], FVal(true)});
	Put(Get(Get(W.document_, A.documentElement_), A.style_), A.cursor_, P0->V[9]);
	Send(Get(Get(W.document_, A.documentElement_), A.classList_), A.remove_, {V(A.dragging_)});
	(T1 = P0->V[2], IsNil(T1) ? FVal() : Call(T1, {Obj({{A.dx_, FVal((Num(Get(m_, A.clientX_)) - Num(P0->V[6])))}, {A.dy_, FVal((Num(Get(m_, A.clientY_)) - Num(P0->V[7])))}, {A.x_, Get(m_, A.clientX_)}, {A.y_, Get(m_, A.clientY_)}, {A.moved_, P0->V[8]}, {A.e_, m_}, {A.cancelled_, (Is(Get(m_, A.type_), A.pointercancel_) ? FVal(true) : Get(m_, A.cancelled_))}})}));
	return FVal();
}

/* esc, line 439 */
static FVal F_esc_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	if (Is(Get(k_, A.key_), A.Escape_))
	{
		Send(k_, A.preventDefault_, {});
		Send(k_, A.stopPropagation_, {});
		Call(P0->V[11], {Obj({{A.clientX_, P0->V[6]}, {A.clientY_, P0->V[7]}, {A.cancelled_, FVal(true)}, {A.type_, V(A.esc_)}})});
	}
	return FVal();
}

/* drag, line 422 */
FVal F_drag(const FCall& C)
{
	FVal T1;
	FEnvPtr E196 = NewEnv(nullptr, 13);
	E196->V[0] = C[0];
	const FVal Q1 = C[1];
	E196->V[1] = Get(Q1, A.move_);
	E196->V[2] = Get(Q1, A.end_);
	E196->V[3] = Get(Q1, A.cursor_);
	E196->V[4] = Get(Q1, A.threshold_);
	if (IsUndef(E196->V[4])) E196->V[4] = FVal(0.);
	E196->V[5] = Get(Q1, A.start_);
	if ((Gt(Get(E196->V[0], A.button_), 0.)))
	{
		return FVal();
	}
	E196->V[6] = Get(E196->V[0], A.clientX_);
	E196->V[7] = Get(E196->V[0], A.clientY_);
	E196->V[8] = FVal((Same(E196->V[4], FVal(0.))));
	if (Truthy(E196->V[8]))
	{
		(T1 = E196->V[5], IsNil(T1) ? FVal() : Call(T1, {E196->V[0]}));
	}
	E196->V[9] = Get(Get(Get(W.document_, A.documentElement_), A.style_), A.cursor_);
	E196->V[10] = Fn(F_on_1, E196);
	E196->V[11] = Fn(F_off_1, E196);
	E196->V[12] = Fn(F_esc_1, E196);
	Send(W.window_, A.addEventListener_, {V(A.pointermove_), E196->V[10]});
	Send(W.window_, A.addEventListener_, {V(A.pointerup_), E196->V[11]});
	Send(W.window_, A.addEventListener_, {V(A.pointercancel_), E196->V[11]});
	Send(W.window_, A.addEventListener_, {V(A.keydown_), E196->V[12], FVal(true)});
	return FVal();
}

/* reducedMotion, line 442 */
FVal F_reducedMotion(const FCall& C)
{
	return Get(Call(W.matchMedia_, {V(K[69])}), A.matches_);
}

/* icon, line 471 */
FVal F_icon(const FCall& C)
{
	FVal T1;
	const FVal& name_ = C[0];
	const FVal& cls_ = C[1];
	return Obj({{A.t_, V(A.svg_)}, {A.p_, Obj({{A.class_, (Add(V(A.ico_), (Truthy(cls_) ? (Add(V(K[6]), cls_)) : V(K[5]))))}, {A.viewBox_, V(K[183])}, {K[184], V(A.true_)}})}, {A.k_, Arr({Obj({{A.t_, V(A.path_)}, {A.p_, FObjB().Set(A.d_, (T1 = GetAt(P->ICONS_, name_), Truthy(T1) ? T1 : Get(P->ICONS_, A.box_))).Spread(((Is(name_, A.more_) || Is(name_, A.drag_)) ? Obj({{K[185], FVal(2.6)}}) : NewObj())).Spread(((Is(name_, A.play_) || Is(name_, A.stop_)) ? Obj({{A.fill_, V(A.currentColor_)}}) : NewObj())).End()}, {A.k_, NewArr()}})})}});
}

/* btn, line 474 */
FVal F_btn(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal i_ = Get(Q1, A.icon_);
	FVal label_ = Get(Q1, A.label_);
	FVal tip_ = Get(Q1, A.tip_);
	FVal act_ = Get(Q1, A.act_);
	FVal kind_ = Get(Q1, A.kind_);
	if (IsUndef(kind_)) kind_ = V(K[5]);
	FVal on_ = Get(Q1, A.on_);
	FVal disabled_ = Get(Q1, A.disabled_);
	FVal id_ = Get(Q1, A.id_);
	FVal aria_ = Get(Q1, A.aria_);
	return Do(F_html, {Tpl(1), Do(F_cx, {V(A.btn_), kind_, (!Truthy(label_) ? V(A.icon_) : FVal(false)), (Truthy(on_) ? V(A.on_) : on_)}), id_, tip_, (Truthy(aria_) ? aria_ : (!Truthy(label_) ? tip_ : FVal())), (IsUndef(on_) ? FVal() : ToText(FVal(!!Truthy(on_)))), disabled_, act_, (Truthy(i_) ? Do(F_icon, {i_}) : i_), label_});
}

/* line 480 */
static FVal F_fn_33(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return ((!Same(P0->V[0], P1->V[0])) ? Call(P1->V[1], {P0->V[0]}) : FVal(false));
}

/* line 478 */
static FVal F_fn_32(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E206 = NewEnv(P0, 1);
	const FVal& o_ = C[0];
	const FVal Q1 = (IsArr(o_) ? o_ : Arr({o_, Do(F_title, {o_})}));
	const FVal Q2 = AsList(Q1);
	E206->V[0] = ItemAt(Q2, 0);
	FVal text_ = ItemAt(Q2, 1);
	FVal ic_ = ItemAt(Q2, 2);
	FVal tip_ = ItemAt(Q2, 3);
	return Do(F_html, {Tpl(3), E206->V[0], (Truthy(P0->V[2]) ? (Add((Add(P0->V[2], V(K[192]))), E206->V[0])) : FVal()), ToText(FVal((Same(E206->V[0], P0->V[0])))), tip_, Fn(F_fn_33, E206), (Truthy(ic_) ? Do(F_icon, {ic_}) : ic_), text_});
}

/* Seg, line 477 */
FVal F_Seg(const FCall& C)
{
	FEnvPtr E205 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E205->V[0] = Get(Q1, A.value_);
	FVal options_ = Get(Q1, A.options_);
	E205->V[1] = Get(Q1, A.set_);
	FVal full_ = Get(Q1, A.full_);
	FVal label_ = Get(Q1, A.label_);
	E205->V[2] = Get(Q1, A.id_);
	return Do(F_html, {Tpl(2), Do(F_cx, {V(A.seg_), (Truthy(full_) ? V(A.full_) : full_)}), label_, E205->V[2], Send(options_, A.map_, {Fn(F_fn_32, E205)})});
}

/* one, line 487 */
static FVal F_one_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal t_ = GetAt(P0->V[0], Step(P0->V[1], 1, false));
	if (Is(t_, K[192]))
	{
		return FVal((-Num(Call(P0->V[2], {}))));
	}
	if (Is(t_, K[28]))
	{
		return Call(P0->V[2], {});
	}
	if (Is(t_, K[193]))
	{
		FVal v_ = Call(P0->V[4], {});
		return (Is(GetAt(P0->V[0], Step(P0->V[1], 1, false)), K[194]) ? v_ : FVal(NotANumber));
	}
	return FVal((IsUndef(t_) ? NotANumber : ToNumber(t_)));
}

/* product, line 488 */
static FVal F_product_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	double D1 = 0, D2 = 0;
	FVal v_ = Call(P0->V[2], {});
	while ((Is(GetAt(P0->V[0], P0->V[1]), K[195]) || Is(GetAt(P0->V[0], P0->V[1]), K[27])))
	{
		(v_ = FVal((Is(GetAt(P0->V[0], Step(P0->V[1], 1, false)), K[195]) ? (D1 = Num(v_), D1 * Num(Call(P0->V[2], {}))) : (D2 = Num(v_), D2 / Num(Call(P0->V[2], {}))))));
	}
	return v_;
}

/* sum, line 489 */
static FVal F_sum_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	double D1 = 0;
	FVal v_ = Call(P0->V[3], {});
	while ((Is(GetAt(P0->V[0], P0->V[1]), K[28]) || Is(GetAt(P0->V[0], P0->V[1]), K[192])))
	{
		(v_ = (Is(GetAt(P0->V[0], Step(P0->V[1], 1, false)), K[28]) ? (T1 = v_, Add(T1, Call(P0->V[3], {}))) : FVal((D1 = Num(v_), D1 - Num(Call(P0->V[3], {}))))));
	}
	return v_;
}

/* arithmetic, line 485 */
FVal F_arithmetic(const FCall& C)
{
	FVal T1;
	FEnvPtr E210 = NewEnv(nullptr, 5);
	const FVal& text_ = C[0];
	E210->V[0] = (T1 = Send(text_, A.match_, {Rx(17)}), Truthy(T1) ? T1 : NewArr());
	E210->V[1] = FVal(0.);
	E210->V[2] = Fn(F_one_2, E210);
	E210->V[3] = Fn(F_product_1, E210);
	E210->V[4] = Fn(F_sum_2, E210);
	FVal v_ = Call(E210->V[4], {});
	return ((Same(E210->V[1], FVal(LenN(E210->V[0])))) ? v_ : FVal(NotANumber));
}

/* readNumber, line 492 */
FVal F_readNumber(const FCall& C)
{
	const FVal& text_ = C[0];
	FVal t_ = Send(Send(ToText(text_), A.trim_, {}), A.replace_, {Rx(18), V(K[192])});
	(t_ = (Truthy(Send(Rx(19), A.test_, {t_})) ? Send(t_, A.replace_, {Rx(20), V(K[5])}) : Send(t_, A.replace_, {Rx(20), V(K[10])})));
	if (!Truthy(t_))
	{
		return FVal();
	}
	FVal p_ = Send(t_, A.endsWith_, {V(K[29])});
	if (Truthy(p_))
	{
		(t_ = Send(t_, A.slice_, {FVal(0.), FVal((-1.))}));
	}
	FVal v_ = FVal(ToNumber(t_));
	if ((IsNaN(v_) && Truthy(Send(Rx(21), A.test_, {t_}))))
	{
		(v_ = Do(F_arithmetic, {t_}));
	}
	return ((IsType(v_, A.number_) && IsFinite(v_)) ? v_ : FVal(NotANumber));
}

/* heldBack, line 505 */
FVal F_heldBack(const FCall& C)
{
	FVal T1, T2, T3;
	if ((Truthy((T1 = P->stuck_, IsNil(T1) ? FVal() : Get(T1, A.isConnected_))) && Is(Send(P->stuck_, A.getAttribute_, {V(K[196])}), A.true_)))
	{
		Send(P->stuck_, A.focus_, {});
		Do(F_toast, {(Add((T3 = (T2 = Send(P->stuck_, A.closest_, {V(K[197])}), IsNil(T2) ? FVal() : Get(Get(T2, A.dataset_), A.tip_)), Truthy(T3) ? T3 : V(K[198])), V(K[199]))), V(A.bad_)});
		return FVal(true);
	}
	(P->stuck_ = Null);
	return FVal(false);
}

/* ok, line 509 */
static FVal F_ok_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return (IsUndef(v_) ? P0->V[6] : FVal((((!IsNaN(v_) && (IsNil(P0->V[2]) || (Ge(v_, P0->V[2])))) && (IsNil(P0->V[3]) || (Le(v_, P0->V[3])))) && (!Truthy(P0->V[7]) || IsInteger(v_)))));
}

/* line 510 */
static FVal F_fn_34(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return ((IsUndef(v_) || IsNaN(v_)) ? v_ : Do(F_tidy, {FVal((Num(v_) / Num(P0->V[8])))}));
}

/* nudge, line 512 */
static FVal F_nudge_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	FVal g_ = ((IsType(P0->V[5], A.number_) && IsFinite(P0->V[5])) ? P0->V[5] : (IsNil(P0->V[2]) ? FVal(0.) : P0->V[2]));
	FVal v_ = Do(F_clamp, {Do(F_tidy, {(Add((IsNil(P0->V[0]) ? g_ : P0->V[0]), d_))}), (IsNil(P0->V[2]) ? FVal((-Endless)) : P0->V[2]), (IsNil(P0->V[3]) ? FVal(Endless) : P0->V[3])});
	Call(P0->V[9], {Null});
	Call(P0->V[1], {(Truthy(P0->V[7]) ? FVal(JsRound(Num(v_))) : v_)});
	return FVal();
}

/* line 515 */
static FVal F_fn_35(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	FVal t_ = Get(Get(e_, A.target_), A.value_);
	Call(P0->V[9], {t_});
	FVal v_ = Do(F_readNumber, {t_});
	FVal w_ = ((IsUndef(v_) || IsNaN(v_)) ? v_ : Do(F_tidy, {FVal((Num(v_) / Num(P0->V[8])))}));
	if (Truthy(Call(P0->V[10], {w_})))
	{
		Call(P0->V[1], {w_});
	}
	return FVal();
}

/* line 516 */
static FVal F_fn_36(const FCall& C)
{
	const FVal& e_ = C[0];
	if ((!Same(P->stuck_, Get(e_, A.target_))))
	{
		Send(Get(e_, A.target_), A.select_, {});
	}
	return FVal();
}

/* line 516 */
static FVal F_fn_38(const FCall& C)
{
	FEnv* const P0 = C.Env;
	if (((Same(P->stuck_, P0->V[0])) && !Truthy(LenN(Get(P->S_, A.pops_)))))
	{
		Do(F_heldBack, {});
	}
	return FVal();
}

/* line 516 */
static FVal F_fn_37(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E225 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	if (!Truthy(P0->V[11]))
	{
		return Call(P0->V[9], {Null});
	}
	E225->V[0] = (P->stuck_ = Get(e_, A.target_));
	Call(W.setTimeout_, {Fn(F_fn_38, E225)});
	return FVal();
}

/* line 517 */
static FVal F_fn_40(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(P0->V[0], A.blur_, {});
}

/* line 517 */
static FVal F_fn_39(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if ((Is(Get(e_, A.key_), A.ArrowUp_) || Is(Get(e_, A.key_), A.ArrowDown_)))
	{
		Send(e_, A.preventDefault_, {});
		Call(P0->V[12], {FVal((((Is(Get(e_, A.key_), A.ArrowUp_) ? 1. : (-1.)) * Num(P0->V[4])) * (Truthy(Get(e_, A.shiftKey_)) ? 10. : 1.)))});
	}
	if (Is(Get(e_, A.key_), A.Enter_))
	{
		Send(Get(e_, A.target_), A.blur_, {});
	}
	if (Is(Get(e_, A.key_), A.Escape_))
	{
		FEnvPtr E229 = NewEnv(P0, 1);
		Send(e_, A.stopPropagation_, {});
		(P->stuck_ = Null);
		Send(Get(e_, A.target_), A.removeAttribute_, {V(K[196])});
		E229->V[0] = Get(e_, A.target_);
		Call(P0->V[9], {Null});
		Call(W.setTimeout_, {Fn(F_fn_40, E229)});
	}
	return FVal();
}

/* line 519 */
static FVal F_fn_41(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[12], {P0->V[4]});
}

/* line 519 */
static FVal F_fn_42(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[12], {FVal((-Num(P0->V[4])))});
}

/* Num, line 506 */
FVal F_Num(const FCall& C)
{
	FEnvPtr E219 = NewEnv(nullptr, 13);
	const FVal Q1 = C[0];
	E219->V[0] = Get(Q1, A.value_);
	E219->V[1] = Get(Q1, A.set_);
	E219->V[2] = Get(Q1, A.min_);
	E219->V[3] = Get(Q1, A.max_);
	E219->V[4] = Get(Q1, A.step_);
	if (IsUndef(E219->V[4])) E219->V[4] = FVal(1.);
	FVal unit_ = Get(Q1, A.unit_);
	E219->V[5] = Get(Q1, A.ghost_);
	E219->V[6] = Get(Q1, A.optional_);
	FVal over_ = Get(Q1, A.over_);
	E219->V[7] = Get(Q1, A.whole_);
	FVal label_ = Get(Q1, A.label_);
	FVal id_ = Get(Q1, A.id_);
	FVal cls_ = Get(Q1, A.cls_);
	E219->V[8] = Get(Q1, A.scale_);
	if (IsUndef(E219->V[8])) E219->V[8] = FVal(1.);
	const FVal Q2 = Do(F_useState, {Null});
	const FVal Q3 = AsList(Q2);
	FVal draft_ = ItemAt(Q3, 0);
	E219->V[9] = ItemAt(Q3, 1);
	FVal shown_ = (IsNil(draft_) ? (IsNil(E219->V[0]) ? V(K[5]) : ToText(Do(F_tidy, {FVal((Num(E219->V[0]) * Num(E219->V[8])))}))) : draft_);
	E219->V[10] = Fn(F_ok_1, E219);
	FVal parsed_ = (IsNil(draft_) ? FVal() : Call(Fn(F_fn_34, E219), {Do(F_readNumber, {draft_})}));
	E219->V[11] = FVal((!IsNil(draft_) && !Truthy(Call(E219->V[10], {parsed_}))));
	E219->V[12] = Fn(F_nudge_1, E219);
	return Do(F_html, {Tpl(4), Do(F_cx, {V(K[212]), (Truthy(E219->V[11]) ? V(A.bad_) : E219->V[11]), (Truthy(over_) ? V(A.set_) : over_), cls_}), (Truthy(E219->V[11]) ? ((Truthy(E219->V[7]) && !IsInteger(parsed_)) ? V(K[213]) : ((!IsNil(E219->V[2]) && !IsNil(E219->V[3])) ? Cat({V(K[214]), Do(F_fmt, {FVal((Num(E219->V[2]) * Num(E219->V[8])))}), V(K[215]), Do(F_fmt, {FVal((Num(E219->V[3]) * Num(E219->V[8])))})}) : (!IsNil(E219->V[2]) ? Cat({V(K[216]), Do(F_fmt, {FVal((Num(E219->V[2]) * Num(E219->V[8])))})}) : V(K[198])))) : FVal()), id_, label_, (Truthy(E219->V[11]) ? V(A.true_) : FVal()), shown_, (IsNil(E219->V[5]) ? V(K[5]) : (IsType(E219->V[5], A.string_) ? E219->V[5] : Do(F_fmt, {FVal((Num(E219->V[5]) * Num(E219->V[8])))}))), Fn(F_fn_35, E219), Fn(F_fn_36, E219), Fn(F_fn_37, E219), Fn(F_fn_39, E219), (Truthy(unit_) ? Do(F_html, {Tpl(5), unit_}) : unit_), Fn(F_fn_41, E219), Do(F_icon, {V(A.up_)}), Fn(F_fn_42, E219), Do(F_icon, {V(A.down_)})});
}

/* line 525 */
static FVal F_fn_43(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	if ((Truthy(P0->V[1]) && Truthy(Get(P0->V[6], A.current_))))
	{
		Put(Get(Get(P0->V[6], A.current_), A.style_), A.height_, V(A.auto_));
		(T1 = Get(Get(P0->V[6], A.current_), A.style_), Put(T1, A.height_, (Add(FVal(JsMax({((Num(P0->V[2]) * 18.) + 12.), Num(Get(Get(P0->V[6], A.current_), A.scrollHeight_))})), V(A.px_)))));
	}
	return FVal();
}

/* onInput, line 528 */
static FVal F_onInput_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	FVal t_ = Get(Get(e_, A.target_), A.value_);
	if (Truthy(P0->V[3]))
	{
		Call(P0->V[5], {t_});
	}
	if ((!Truthy(P0->V[3]) || !Truthy(Call(P0->V[3], {t_}))))
	{
		Call(P0->V[0], {t_});
	}
	return FVal();
}

/* onBlur, line 529 */
static FVal F_onBlur_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[5], {Null});
}

/* onKeyDown, line 530 */
static FVal F_onKeyDown_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	if ((Is(Get(e_, A.key_), A.Enter_) && !Truthy(P0->V[1])))
	{
		(T1 = P0->V[4], IsNil(T1) ? FVal() : Call(T1, {}));
		Send(Get(e_, A.target_), A.blur_, {});
	}
	if (Is(Get(e_, A.key_), A.Escape_))
	{
		Call(P0->V[5], {Null});
		Send(Get(e_, A.target_), A.blur_, {});
	}
	return FVal();
}

/* line 532 */
static FVal F_fn_44(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[6], A.current_, el_);
}

/* Text, line 522 */
FVal F_Text(const FCall& C)
{
	FVal T1;
	FEnvPtr E233 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	FVal value_ = Get(Q1, A.value_);
	E233->V[0] = Get(Q1, A.set_);
	FVal placeholder_ = Get(Q1, A.placeholder_);
	E233->V[1] = Get(Q1, A.area_);
	FVal mono_ = Get(Q1, A.mono_);
	FVal label_ = Get(Q1, A.label_);
	FVal id_ = Get(Q1, A.id_);
	FVal cls_ = Get(Q1, A.cls_);
	E233->V[2] = Get(Q1, A.rows_);
	if (IsUndef(E233->V[2])) E233->V[2] = FVal(3.);
	E233->V[3] = Get(Q1, A.check_);
	E233->V[4] = Get(Q1, A.onEnter_);
	FVal auto_ = Get(Q1, A.auto_);
	const FVal Q2 = Do(F_useState, {Null});
	const FVal Q3 = AsList(Q2);
	FVal draft_ = ItemAt(Q3, 0);
	E233->V[5] = ItemAt(Q3, 1);
	FVal why_ = ((!IsNil(draft_) && Truthy(E233->V[3])) ? Call(E233->V[3], {draft_}) : Null);
	E233->V[6] = Do(F_useRef, {Null});
	Do(F_useEffect, {Fn(F_fn_43, E233)});
	FVal props_ = Obj({{A.id_, id_}, {K[219], label_}, {A.placeholder_, placeholder_}, {A.spellcheck_, (Truthy(mono_) ? V(A.false_) : FVal())}, {A.value_, (T1 = (IsNil(draft_) ? value_ : draft_), IsNil(T1) ? V(K[5]) : T1)}, {A.class_, (Truthy(mono_) ? V(A.mono_) : FVal())}, {A.autofocus_, auto_}, {A.onInput_, Fn(F_onInput_1, E233)}, {A.onBlur_, Fn(F_onBlur_1, E233)}, {A.onKeyDown_, Fn(F_onKeyDown_1, E233)}});
	return Do(F_html, {Tpl(6), Do(F_cx, {V(A.inp_), (Truthy(E233->V[1]) ? V(A.area_) : E233->V[1]), (Truthy(why_) ? V(A.bad_) : why_), cls_}), (Truthy(why_) ? why_ : FVal()), (Truthy(E233->V[1]) ? Do(F_html, {Tpl(7), props_, E233->V[2], Fn(F_fn_44, E233)}) : Do(F_html, {Tpl(8), props_}))});
}

/* put, line 536 */
static FVal F_put_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Call(P0->V[1], {Do(F_clamp, {Do(F_tidy, {FVal((JsRound((Num(v_) / Num(P0->V[4]))) * Num(P0->V[4])))}), P0->V[2], P0->V[3]})});
}

/* to, line 538 */
static FVal F_to_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	return Call(P1->V[5], {(Add(P1->V[2], FVal((Num(Do(F_clamp, {FVal(((Num(x_) - Num(Get(P0->V[0], A.left_))) / Num(Get(P0->V[0], A.width_)))), FVal(0.), FVal(1.)})) * (Num(P1->V[3]) - Num(P1->V[2]))))))});
}

/* move, line 538 */
static FVal F_move_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return Call(P0->V[1], {Get(m_, A.x_)});
}

/* line 538 */
static FVal F_fn_45(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E244 = NewEnv(P0, 2);
	const FVal& e_ = C[0];
	E244->V[0] = Send(Get(e_, A.currentTarget_), A.getBoundingClientRect_, {});
	E244->V[1] = Fn(F_to_1, E244);
	Send(Get(e_, A.currentTarget_), A.focus_, {Obj({{A.preventScroll_, FVal(true)}})});
	Call(E244->V[1], {Get(e_, A.clientX_)});
	Do(F_drag, {e_, Obj({{A.move_, Fn(F_move_2, E244)}})});
	return FVal();
}

/* line 539 */
static FVal F_fn_46(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	FVal d_ = GetAt(Obj({{A.ArrowLeft_, FVal((-1.))}, {A.ArrowDown_, FVal((-1.))}, {A.ArrowRight_, FVal(1.)}, {A.ArrowUp_, FVal(1.)}}), Get(e_, A.key_));
	if (Truthy(d_))
	{
		Send(e_, A.preventDefault_, {});
		Call(P0->V[5], {(Add(P0->V[0], FVal(((Num(d_) * Num(P0->V[4])) * (Truthy(Get(e_, A.shiftKey_)) ? 10. : 1.)))))});
	}
	return FVal();
}

/* Slider, line 534 */
FVal F_Slider(const FCall& C)
{
	FEnvPtr E242 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E242->V[0] = Get(Q1, A.value_);
	E242->V[1] = Get(Q1, A.set_);
	E242->V[2] = Get(Q1, A.min_);
	if (IsUndef(E242->V[2])) E242->V[2] = FVal(0.);
	E242->V[3] = Get(Q1, A.max_);
	if (IsUndef(E242->V[3])) E242->V[3] = FVal(1.);
	E242->V[4] = Get(Q1, A.step_);
	if (IsUndef(E242->V[4])) E242->V[4] = FVal(0.01);
	FVal tone_ = Get(Q1, A.tone_);
	FVal label_ = Get(Q1, A.label_);
	FVal id_ = Get(Q1, A.id_);
	FVal at_ = Do(F_clamp, {FVal(((Num(E242->V[0]) - Num(E242->V[2])) / (Num(E242->V[3]) - Num(E242->V[2])))), FVal(0.), FVal(1.)});
	E242->V[5] = Fn(F_put_1, E242);
	return Do(F_html, {Tpl(9), id_, label_, E242->V[2], E242->V[3], E242->V[0], (Truthy(tone_) ? Obj({{K[237], tone_}}) : NewObj()), Fn(F_fn_45, E242), Fn(F_fn_46, E242), Obj({{A.width_, (Add(FVal((Num(at_) * 100.)), V(K[29])))}}), Obj({{A.left_, (Add(FVal((Num(at_) * 100.)), V(K[29])))}})});
}

/* move, line 543 */
static FVal F_move_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3, T4, T5, T6;
	const FVal& m_ = C[0];
	FVal v_ = Do(F_tidy, {FVal((JsRound((Num((Add(P0->V[0], FVal(((Num(Get(m_, A.dx_)) * Num((T2 = (T1 = Get(P1->V[0], A.speed_), IsNil(T1) ? Get(P1->V[0], A.step_) : T1), IsNil(T2) ? FVal(1.) : T2))) / 4.))))) / Num((T3 = Get(P1->V[0], A.step_), IsNil(T3) ? FVal(1.) : T3)))) * Num((T4 = Get(P1->V[0], A.step_), IsNil(T4) ? FVal(1.) : T4))))});
	Send(P1->V[0], A.set_, {Do(F_clamp, {v_, (T5 = Get(P1->V[0], A.min_), IsNil(T5) ? FVal((-Endless)) : T5), (T6 = Get(P1->V[0], A.max_), IsNil(T6) ? FVal(Endless) : T6)})});
	return FVal();
}

/* line 543 */
static FVal F_fn_47(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E250 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	E250->V[0] = (IsFinite(Get(P0->V[0], A.value_)) ? Get(P0->V[0], A.value_) : (T1 = Get(P0->V[0], A.min_), IsNil(T1) ? FVal(0.) : T1));
	Do(F_drag, {e_, Obj({{A.cursor_, V(K[243])}, {A.threshold_, FVal(3.)}, {A.move_, Fn(F_move_3, E250)}})});
	return FVal();
}

/* Field, line 542 */
FVal F_Field(const FCall& C)
{
	FEnvPtr E249 = NewEnv(nullptr, 1);
	const FVal Q1 = C[0];
	FVal label_ = Get(Q1, A.label_);
	FVal tip_ = Get(Q1, A.tip_);
	FVal children_ = Get(Q1, A.children_);
	E249->V[0] = Get(Q1, A.scrub_);
	FVal reset_ = Get(Q1, A.reset_);
	FVal tall_ = Get(Q1, A.tall_);
	FVal top_ = Get(Q1, A.top_);
	FVal wide_ = Get(Q1, A.wide_);
	FVal id_ = Get(Q1, A.id_);
	return Do(F_html, {Tpl(10), Do(F_cx, {V(A.fld_), (Truthy(tall_) ? V(A.tall_) : tall_), (Truthy(top_) ? V(A.atop_) : top_), (Truthy(wide_) ? V(A.wide_) : wide_)}), id_, Do(F_cx, {V(A.lab_), (Truthy(E249->V[0]) ? V(A.scrub_) : E249->V[0])}), tip_, (Truthy(E249->V[0]) ? Fn(F_fn_47, E249) : FVal()), label_, (Truthy(reset_) ? Do(F_html, {Tpl(11), (Add(V(K[245]), label_)), reset_, Do(F_icon, {V(A.undo_), V(A.s_)})}) : reset_), children_});
}

/* line 483 */
static FVal F_fn_48(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[1], {FVal(!Truthy(P0->V[0]))});
}

/* Switch, line 483 */
FVal F_Switch(const FCall& C)
{
	FEnvPtr E208 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	E208->V[0] = Get(Q1, A.value_);
	E208->V[1] = Get(Q1, A.set_);
	FVal label_ = Get(Q1, A.label_);
	FVal id_ = Get(Q1, A.id_);
	FVal disabled_ = Get(Q1, A.disabled_);
	return Do(F_html, {Tpl(12), id_, ToText(FVal(!!Truthy(E208->V[0]))), label_, disabled_, Fn(F_fn_48, E208)});
}

/* tidy, line 502 */
FVal F_tidy(const FCall& C)
{
	const FVal& v_ = C[0];
	return FVal((JsRound((Num(v_) * 1000000.)) / 1000000.));
}

void Hoist_Rendering()
{
	P->parseTpl_ = Fn(F_parseTpl, nullptr);
	P->buildTpl_ = Fn(F_buildTpl, nullptr);
	P->html_ = Fn(F_html, nullptr);
	P->flatKids_ = Fn(F_flatKids, nullptr);
	P->oneRoot_ = Fn(F_oneRoot, nullptr);
	P->runComp_ = Fn(F_runComp, nullptr);
	P->propsOf_ = Fn(F_propsOf, nullptr);
	P->create_ = Fn(F_create, nullptr);
	P->patch_ = Fn(F_patch, nullptr);
	P->patchKids_ = Fn(F_patchKids, nullptr);
	P->drop_ = Fn(F_drop, nullptr);
	P->renderInst_ = Fn(F_renderInst, nullptr);
	P->setProps_ = Fn(F_setProps, nullptr);
	P->setProp_ = Fn(F_setProp, nullptr);
	P->useState_ = Fn(F_useState, nullptr);
	P->useRef_ = Fn(F_useRef, nullptr);
	P->useMemo_ = Fn(F_useMemo, nullptr);
	P->useEffect_ = Fn(F_useEffect, nullptr);
	P->useRedraw_ = Fn(F_useRedraw, nullptr);
	P->redraw_ = Fn(F_redraw, nullptr);
	P->redrawAll_ = Fn(F_redrawAll, nullptr);
	P->flush_ = Fn(F_flush, nullptr);
	P->mount_ = Fn(F_mount, nullptr);
	P->fmt_ = Fn(F_fmt, nullptr);
	P->same_ = Fn(F_same, nullptr);
	P->setAt_ = Fn(F_setAt, nullptr);
	P->hash32_ = Fn(F_hash32, nullptr);
	P->stream_ = Fn(F_stream, nullptr);
	P->recall_ = Fn(F_recall, nullptr);
	P->touch_ = Fn(F_touch, nullptr);
	P->edit_ = Fn(F_edit, nullptr);
	P->stepHistory_ = Fn(F_stepHistory, nullptr);
	P->saveLayout_ = Fn(F_saveLayout, nullptr);
	P->show_ = Fn(F_show, nullptr);
	P->parseStrict_ = Fn(F_parseStrict, nullptr);
	P->invalidate_ = Fn(F_invalidate, nullptr);
	P->once_ = Fn(F_once, nullptr);
	P->toast_ = Fn(F_toast, nullptr);
	P->download_ = Fn(N_download, nullptr);
	P->copyText_ = Fn(F_copyText, nullptr);
	P->drag_ = Fn(F_drag, nullptr);
	P->btn_ = Fn(F_btn, nullptr);
	P->Seg_ = Fn(F_Seg, nullptr);
	P->arithmetic_ = Fn(F_arithmetic, nullptr);
	P->readNumber_ = Fn(F_readNumber, nullptr);
	P->heldBack_ = Fn(F_heldBack, nullptr);
	P->Num_ = Fn(F_Num, nullptr);
	P->Text_ = Fn(F_Text, nullptr);
	P->Slider_ = Fn(F_Slider, nullptr);
	P->Field_ = Fn(F_Field, nullptr);
}

#pragma optimize("", off)
void Main_Rendering()
{
	{
		V(K[17]);
		P->SVGNS_ = V(K[18]);
		P->VOID_TAGS_ = NewSet(Arr({V(A.input_), V(A.img_), V(A.br_), V(A.hr_), V(A.path_), V(A.circle_), V(A.rect_), V(A.line_), V(A.ellipse_), V(A.polyline_), V(A.polygon_), V(A.use_), V(A.stop_)}));
		P->TPL_ = NewMap(FVal());
		P->ENT_ = Obj({{A.lt_, V(K[3])}, {A.gt_, V(K[19])}, {A.amp_, V(K[20])}, {A.nbsp_, V(K[21])}});
		P->decodeText_ = Fn(F_decodeText, nullptr);
		P->svg_ = P->html_;
		P->CUR_ = Null;
		P->HOOK_ = FVal(0.);
		P->pendingFx_ = NewArr();
		P->dirtySet_ = NewSet(FVal());
		P->flushing_ = FVal(false);
		P->flushQueued_ = FVal(false);
		P->domOf_ = Fn(F_domOf, nullptr);
		P->sameType_ = Fn(F_sameType, nullptr);
		P->PROPS_ = NewSet(Arr({V(A.value_), V(A.checked_), V(A.disabled_), V(A.indeterminate_), V(A.selected_), V(A.scrollTop_)}));
		P->ROOT_ = Null;
		P->cx_ = Fn(F_cx, nullptr);
	}
	{
		P->clone_ = Fn(F_clone, nullptr);
		P->clamp_ = Fn(F_clamp, nullptr);
		P->lerp_ = Fn(F_lerp, nullptr);
		P->sum_ = Fn(F_sum, nullptr);
		P->range_ = Fn(F_range, nullptr);
		P->uniq_ = Fn(F_uniq, nullptr);
		P->isObj_ = Fn(F_isObj, nullptr);
		P->plural_ = Fn(F_plural, nullptr);
		P->signed_ = Fn(F_signed, nullptr);
		P->pct_ = Fn(F_pct, nullptr);
		P->clock_ = Fn(F_clock, nullptr);
		P->getAt_ = Fn(F_getAt, nullptr);
		P->words_ = Fn(F_words, nullptr);
		P->title_ = Fn(F_title, nullptr);
		P->slug_ = Fn(F_slug, nullptr);
		P->FLAT_ = Rx(15);
	}
	{
		P->S_ = Obj({{A.db_, Null}, {A.base_, Null}, {A.rev_, FVal(0.)}, {A.undo_, NewArr()}, {A.redo_, NewArr()}, {A.ui_, Obj({{A.module_, V(A.home_)}, {A.rec_, NewObj()}, {A.view_, NewObj()}, {A.lib_, FVal(true)}, {A.insp_, FVal(true)}, {A.over_, Null}, {A.dockUp_, NewObj()}, {A.dockTab_, NewObj()}, {A.dockH_, NewObj()}, {A.libW_, FVal(236.)}, {A.inspW_, FVal(316.)}, {A.st_, NewObj()}, {A.q_, NewObj()}, {A.group_, NewObj()}})}, {A.world_, Null}, {A.ledger_, NewArr()}, {A.toast_, Null}, {A.pops_, NewArr()}, {A.sheet_, Null}, {A.saved_, V(A.saved_)}, {A.conflict_, Null}});
		P->looks_ = Null;
		P->writing_ = FVal(false);
		P->rec_ = Fn(F_rec, nullptr);
		P->all_ = Fn(F_all, nullptr);
		P->stillSame_ = Fn(F_stillSame, nullptr);
		P->memory_ = NewWeakMap(FVal());
		P->change_ = Fn(F_change, nullptr);
		P->layoutTimer_ = FVal(0.);
		P->lies_ = Fn(F_lies, nullptr);
		P->shows_ = Fn(F_shows, nullptr);
		P->drawerEnd_ = Fn(F_drawerEnd, nullptr);
	}
	{
		P->derived_ = NewMap(FVal());
	}
	{
		FVal T1;
		P->HOST_ = (T1 = Get(W.window_, A.esgHost_), Truthy(T1) ? T1 : Null);
		P->HOME_ = (Truthy(P->HOST_) ? Obj({{A.example_, V(K[59])}, {A.keeps_, V(K[60])}, {A.copy_, V(K[61])}, {A.who_, V(K[62])}, {A.other_, V(K[63])}}) : Obj({{A.example_, V(K[64])}, {A.keeps_, V(K[65])}, {A.copy_, V(K[66])}, {A.who_, V(K[67])}, {A.other_, V(K[68])}}));
	}
	{
		P->toastTimer_ = FVal(0.);
		P->reducedMotion_ = Fn(F_reducedMotion, nullptr);
	}
	{
		P->ICONS_ = Obj({{A.home_, V(K[70])}, {A.search_, V(K[71])}, {A.plus_, V(K[72])}, {A.minus_, V(K[73])}, {A.x_, V(K[74])}, {A.check_, V(K[75])}, {A.down_, V(K[76])}, {A.up_, V(K[77])}, {A.right_, V(K[78])}, {A.left_, V(K[79])}, {A.more_, V(K[80])}, {A.undo_, V(K[81])}, {A.redo_, V(K[82])}, {A.copy_, V(K[83])}, {A.trash_, V(K[84])}, {A.pen_, V(K[85])}, {A.link_, V(K[86])}, {A.open_, V(K[87])}, {A.eye_, V(K[88])}, {A.eyeoff_, V(K[89])}, {A.lock_, V(K[90])}, {A.unlock_, V(K[91])}, {A.play_, V(K[92])}, {A.pause_, V(K[93])}, {A.stop_, V(K[94])}, {A.next_, V(K[95])}, {A.prev_, V(K[96])}, {A.start_, V(K[96])}, {A.dice_, V(K[97])}, {A.clock_, V(K[98])}, {A.cal_, V(K[99])}, {A.sun_, V(K[100])}, {A.moon_, V(K[101])}, {A.grid_, V(K[102])}, {A.list_, V(K[103])}, {A.table_, V(K[104])}, {A.graph_, V(K[105])}, {A.map_, V(K[106])}, {A.layers_, V(K[107])}, {A.sliders_, V(K[108])}, {A.filter_, V(K[109])}, {A.sort_, V(K[110])}, {A.tag_, V(K[111])}, {A.globe_, V(K[112])}, {A.code_, V(K[113])}, {A.db_, V(K[114])}, {A.file_, V(K[115])}, {A.folder_, V(K[116])}, {A.save_, V(K[117])}, {A.down2_, V(K[118])}, {A.up2_, V(K[119])}, {A.alert_, V(K[120])}, {A.info_, V(K[121])}, {A.help_, V(K[122])}, {A.refresh_, V(K[123])}, {A.history_, V(K[124])}, {A.flag_, V(K[125])}, {A.target_, V(K[126])}, {A.pin_, V(K[127])}, {A.user_, V(K[128])}, {A.users_, V(K[129])}, {A.coin_, V(K[130])}, {A.heart_, V(K[131])}, {A.bolt_, V(K[132])}, {A.shield_, V(K[133])}, {A.key_, V(K[134])}, {A.gift_, V(K[135])}, {A.scroll_, V(K[136])}, {A.book_, V(K[137])}, {A.hand_, V(K[138])}, {A.gear_, V(K[139])}, {A.hammer_, V(K[140])}, {A.flask_, V(K[141])}, {A.leaf_, V(K[142])}, {A.box_, V(K[143])}, {A.crown_, V(K[144])}, {A.star_, V(K[145])}, {A.spark_, V(K[146])}, {A.branch_, V(K[147])}, {A.merge_, V(K[148])}, {A.arrow_, V(K[149])}, {A.back_, V(K[150])}, {A.max_, V(K[151])}, {A.fit_, V(K[152])}, {A.drag_, V(K[153])}, {A.note_, V(K[154])}, {A.mic_, V(K[155])}, {A.sound_, V(K[156])}, {A.wand_, V(K[157])}, {A.percent_, V(K[158])}, {A.scale_, V(K[159])}, {A.chart_, V(K[160])}, {A.wave_, V(K[161])}, {A.route_, V(K[162])}, {A.door_, V(K[163])}, {A.seat_, V(K[164])}, {A.bag_, V(K[165])}, {A.speech_, V(K[166])}, {A.sword_, V(K[167])}, {A.chest_, V(K[168])}, {A.tree_, V(K[169])}, {A.logic_, V(K[170])}, {A.radar_, V(K[171])}, {A.relay_, V(K[172])}, {A.factory_, V(K[173])}, {A.run_, V(K[174])}, {A.bug_, V(K[175])}, {A.skull_, V(K[176])}, {A.sheet_, V(K[177])}, {A.type_, V(K[178])}, {A.hash_, V(K[179])}, {A.ring_, V(K[180])}, {A.anchor_, V(K[181])}, {A.ear_, V(K[182])}});
		P->icon_ = Fn(F_icon, nullptr);
	}
	{
		P->Switch_ = Fn(F_Switch, nullptr);
		P->tidy_ = Fn(F_tidy, nullptr);
		P->stuck_ = Null;
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
