// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 552 */
static FVal F_fn_49(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.toggle_), Get(P0->V[0], A.toggle_))));
}

/* popover, line 549 */
FVal F_popover(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E252 = NewEnv(nullptr, 1);
	const FVal& anchor_ = C[0];
	const FVal& render_ = C[1];
	E252->V[0] = C[2];
	if (IsUndef(E252->V[0])) E252->V[0] = NewObj();
	if (Truthy(Do(F_heldBack, {})))
	{
		return FVal();
	}
	FVal at_ = (IsA(anchor_, A.Element_) ? Send(anchor_, A.getBoundingClientRect_, {}) : anchor_);
	if ((Truthy(Get(E252->V[0], A.toggle_)) && Truthy(Send(Get(P->S_, A.pops_), A.some_, {Fn(F_fn_49, E252)}))))
	{
		Do(F_closePops, {});
		return FVal();
	}
	FVal p_ = FObjB().Set(A.id_, FVal(Step(P->popSeq_, 1, true))).Set(A.el_, (IsA(anchor_, A.Element_) ? anchor_ : Null)).Set(A.at_, Obj({{A.left_, (T1 = Get(at_, A.left_), IsNil(T1) ? Get(at_, A.x_) : T1)}, {A.top_, (T2 = Get(at_, A.top_), IsNil(T2) ? Get(at_, A.y_) : T2)}, {A.right_, (T3 = Get(at_, A.right_), IsNil(T3) ? Get(at_, A.x_) : T3)}, {A.bottom_, (T4 = Get(at_, A.bottom_), IsNil(T4) ? Get(at_, A.y_) : T4)}})).Set(A.render_, render_).Spread(E252->V[0]).Set(A.back_, Get(W.document_, A.activeElement_)).End();
	if (!Truthy(Get(E252->V[0], A.over_)))
	{
		Put(P->S_, A.pops_, NewArr());
	}
	Put(P->S_, A.pops_, FArrB().Spread(Get(P->S_, A.pops_)).Add(p_).End());
	Do(F_redrawAll, {});
	return Get(p_, A.id_);
}

/* closePops, line 559 */
FVal F_closePops(const FCall& C)
{
	FVal T1;
	FVal from_ = C[0];
	if (IsUndef(from_)) from_ = FVal(0.);
	if ((Le(LenN(Get(P->S_, A.pops_)), from_)))
	{
		return FVal();
	}
	FVal gone_ = Send(Get(P->S_, A.pops_), A.slice_, {from_});
	Put(P->S_, A.pops_, Send(Get(P->S_, A.pops_), A.slice_, {FVal(0.), from_}));
	FVal back_ = Get(GetAt(gone_, 0.), A.back_);
	if (((Truthy(back_) && Truthy(Get(back_, A.isConnected_))) && ((Same(Get(W.document_, A.activeElement_), Get(W.document_, A.body_))) || Truthy((T1 = Get(W.document_, A.activeElement_), IsNil(T1) ? FVal() : (!CanSend(T1, A.closest_) ? FVal() : Send(T1, A.closest_, {V(K[247])})))))))
	{
		Send(back_, A.focus_, {Obj({{A.preventScroll_, FVal(true)}})});
	}
	Do(F_redrawAll, {});
	return FVal();
}

/* line 569 */
static FVal F_fn_50(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	FVal el_ = Get(P0->V[2], A.current_);
	if (!Truthy(el_))
	{
		return FVal();
	}
	FVal a_ = (Truthy((T1 = Get(P0->V[0], A.el_), IsNil(T1) ? FVal() : Get(T1, A.isConnected_))) ? Send(Get(P0->V[0], A.el_), A.getBoundingClientRect_, {}) : Get(P0->V[0], A.at_));
	FVal r_ = Send(el_, A.getBoundingClientRect_, {});
	FVal W_ = Get(W.window_, A.innerWidth_);
	FVal H_ = Get(W.window_, A.innerHeight_);
	FVal x_ = (Is(Get(P0->V[0], A.side_), A.right_) ? (Add(Get(a_, A.right_), FVal(6.))) : (Is(Get(P0->V[0], A.align_), A.end_) ? FVal((Num(Get(a_, A.right_)) - Num(Get(r_, A.width_)))) : (Is(Get(P0->V[0], A.align_), A.center_) ? FVal(((Num((Add(Get(a_, A.left_), Get(a_, A.right_)))) / 2.) - (Num(Get(r_, A.width_)) / 2.))) : Get(a_, A.left_))));
	FVal y_ = (Is(Get(P0->V[0], A.side_), A.right_) ? Get(a_, A.top_) : (Add(Get(a_, A.bottom_), FVal(5.))));
	if ((Is(Get(P0->V[0], A.side_), A.right_) && (Gt((Add(x_, Get(r_, A.width_))), (Num(W_) - 8.)))))
	{
		(x_ = FVal(((Num(Get(a_, A.left_)) - Num(Get(r_, A.width_))) - 6.)));
	}
	if ((!Is(Get(P0->V[0], A.side_), A.right_) && (Gt((Add(y_, Get(r_, A.height_))), (Num(H_) - 8.)))))
	{
		(y_ = FVal(((((Num(Get(a_, A.top_)) - 5.) - Num(Get(r_, A.height_))) > 8.) ? ((Num(Get(a_, A.top_)) - 5.) - Num(Get(r_, A.height_))) : JsMax({8., ((Num(H_) - 8.) - Num(Get(r_, A.height_)))}))));
	}
	(T2 = Get(el_, A.style_), Put(T2, A.left_, (Add(Do(F_clamp, {x_, FVal(8.), FVal(JsMax({8., ((Num(W_) - 8.) - Num(Get(r_, A.width_)))}))}), V(A.px_)))));
	(T3 = Get(el_, A.style_), Put(T3, A.top_, (Add(Do(F_clamp, {y_, FVal(8.), FVal(JsMax({8., ((Num(H_) - 8.) - Num(Get(r_, A.height_)))}))}), V(A.px_)))));
	Put(Get(el_, A.style_), A.visibility_, V(A.visible_));
	return FVal();
}

/* line 580 */
static FVal F_fn_51(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	FVal el_ = (T2 = (T1 = Get(P0->V[2], A.current_), IsNil(T1) ? FVal() : Send(T1, A.querySelector_, {V(K[248])})), Truthy(T2) ? T2 : ((!Same(Get(P0->V[0], A.focus_), FVal(false))) ? (T3 = Get(P0->V[2], A.current_), IsNil(T3) ? FVal() : Send(T3, A.querySelector_, {V(K[249])})) : Null));
	(T4 = el_, IsNil(T4) ? FVal() : Send(T4, A.focus_, {Obj({{A.preventScroll_, FVal(true)}})}));
	if (Truthy((T5 = el_, IsNil(T5) ? FVal() : Get(T5, A.select_))))
	{
		Send(el_, A.select_, {});
	}
	return FVal();
}

/* line 581 */
static FVal F_fn_52(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[2], A.current_, el_);
}

/* line 582 */
static FVal F_fn_53(const FCall& C)
{
	const FVal& e_ = C[0];
	if (Is(Get(e_, A.key_), A.Tab_))
	{
		FVal f_ = FArrB().Spread(Send(Get(e_, A.currentTarget_), A.querySelectorAll_, {V(K[252])})).End();
		if (!Truthy(LenN(f_)))
		{
			return FVal();
		}
		FVal i_ = Send(f_, A.indexOf_, {Get(W.document_, A.activeElement_)});
		if ((Truthy(Get(e_, A.shiftKey_)) ? (Le(i_, 0.)) : (Same(i_, FVal((LenN(f_) - 1.))))))
		{
			Send(e_, A.preventDefault_, {});
			Send(GetAt(f_, (Truthy(Get(e_, A.shiftKey_)) ? (LenN(f_) - 1.) : 0.)), A.focus_, {});
		}
	}
	return FVal();
}

/* close, line 582 */
static FVal F_close_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_closePops, {P0->V[1]});
}

/* PopBox, line 567 */
FVal F_PopBox(const FCall& C)
{
	FVal T1;
	FEnvPtr E256 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E256->V[0] = Get(Q1, A.p_);
	E256->V[1] = Get(Q1, A.index_);
	E256->V[2] = Do(F_useRef, {Null});
	Do(F_useEffect, {Fn(F_fn_50, E256)});
	Do(F_useEffect, {Fn(F_fn_51, E256), NewArr()});
	return Do(F_html, {Tpl(13), E256->V[1], (T1 = Get(E256->V[0], A.role_), Truthy(T1) ? T1 : V(A.dialog_)), Get(E256->V[0], A.label_), Obj({{A.width_, (Truthy(Get(E256->V[0], A.width_)) ? (Add(Get(E256->V[0], A.width_), V(A.px_))) : V(K[5]))}, {A.visibility_, V(A.hidden_)}}), Fn(F_fn_52, E256), Fn(F_fn_53, E256), Send(E256->V[0], A.render_, {Obj({{A.close_, Fn(F_close_1, E256)}})})});
}

/* line 584 */
static FVal F_fn_54(const FCall& C)
{
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(15), P->PopBox_, Get(p_, A.id_), p_, i_});
}

/* PopLayer, line 584 */
FVal F_PopLayer(const FCall& C)
{
	return Do(F_html, {Tpl(14), Send(Get(P->S_, A.pops_), A.map_, {Fn(F_fn_54, nullptr)})});
}

/* line 590 */
static FVal F_fn_55(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& i_ = C[0];
	return ((!Is(i_, K[190]) && !Truthy(Get(i_, A.cap_))) ? Send(Send((Add((Add((Add((Add(Get(i_, A.label_), V(K[6]))), (T1 = Get(i_, A.sub_), Truthy(T1) ? T1 : V(K[5])))), V(K[6]))), (T2 = Get(i_, A.find_), Truthy(T2) ? T2 : V(K[5])))), A.toLowerCase_, {}), A.includes_, {P0->V[5]}) : FVal(false));
}

/* line 591 */
static FVal F_fn_56(const FCall& C)
{
	const FVal& i_ = C[0];
	return FVal(((!Is(i_, K[190]) && !Truthy(Get(i_, A.cap_))) && !Truthy(Get(i_, A.disabled_))));
}

/* line 592 */
static FVal F_fn_57(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	(T1 = Get(P0->V[4], A.current_), IsNil(T1) ? FVal() : (T2 = Send(T1, A.querySelector_, {V(K[257])}), IsNil(T2) ? FVal() : Send(T2, A.scrollIntoView_, {Obj({{A.block_, V(A.nearest_)}})})));
	return FVal();
}

/* run, line 593 */
static FVal F_run_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& i_ = C[0];
	Call(P0->V[0], {});
	(T1 = i_, !CanSend(T1, A.act_) ? FVal() : Send(T1, A.act_, {}));
	return FVal();
}

/* keys, line 594 */
static FVal F_keys_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if ((Is(Get(e_, A.key_), A.ArrowDown_) || Is(Get(e_, A.key_), A.ArrowUp_)))
	{
		Send(e_, A.preventDefault_, {});
		Call(P0->V[3], {FVal((Truthy(LenN(P0->V[6])) ? (Mod(Num((Add((Add(Do(F_clamp, {P0->V[2], FVal((-1.)), FVal((LenN(P0->V[6]) - 1.))}), FVal((Is(Get(e_, A.key_), A.ArrowDown_) ? 1. : (-1.))))), FVal(LenN(P0->V[6]))))), LenN(P0->V[6]))) : (-1.)))});
	}
	if ((Is(Get(e_, A.key_), A.Enter_) && Truthy(P0->V[7])))
	{
		Send(e_, A.preventDefault_, {});
		Call(P0->V[8], {P0->V[7]});
	}
	return FVal();
}

/* line 599 */
static FVal F_fn_58(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	Call(P0->V[1], {Get(Get(e_, A.target_), A.value_)});
	Call(P0->V[3], {FVal(0.)});
	return FVal();
}

/* line 600 */
static FVal F_fn_59(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[4], A.current_, el_);
}

/* line 600 */
static FVal F_fn_61(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[8], {P0->V[0]});
}

/* line 600 */
static FVal F_fn_62(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal x_ = Send(P1->V[6], A.indexOf_, {P0->V[0]});
	if ((!Same(x_, P1->V[2])))
	{
		Call(P1->V[3], {x_});
	}
	return FVal();
}

/* line 600 */
static FVal F_fn_60(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7;
	FEnvPtr E278 = NewEnv(P0, 1);
	E278->V[0] = C[0];
	const FVal& k_ = C[1];
	return (Is(E278->V[0], K[190]) ? Do(F_html, {Tpl(18), (Add(V(A.s_), k_))}) : (Truthy(Get(E278->V[0], A.cap_)) ? Do(F_html, {Tpl(19), (Add(V(A.c_), k_)), Get(E278->V[0], A.cap_)}) : Do(F_html, {Tpl(20), (T1 = Get(E278->V[0], A.id_), IsNil(T1) ? (Add(Get(E278->V[0], A.label_), k_)) : T1), Get(E278->V[0], A.id_), Do(F_cx, {V(A.it_), (T2 = Get(E278->V[0], A.danger_), Truthy(T2) ? V(A.danger_) : T2), ((Same(E278->V[0], P0->V[7])) ? V(A.at_) : FVal(false))}), Get(E278->V[0], A.disabled_), Get(E278->V[0], A.mod_), Fn(F_fn_61, E278), Fn(F_fn_62, E278), (T3 = Get(E278->V[0], A.art_), Truthy(T3) ? T3 : (T4 = Get(E278->V[0], A.icon_), Truthy(T4) ? Do(F_icon, {Get(E278->V[0], A.icon_)}) : T4)), Get(E278->V[0], A.label_), (T5 = Get(E278->V[0], A.sub_), Truthy(T5) ? Do(F_html, {Tpl(21), Get(E278->V[0], A.sub_)}) : T5), (T6 = Get(E278->V[0], A.key_), Truthy(T6) ? Do(F_html, {Tpl(22), Get(E278->V[0], A.key_)}) : T6), (T7 = Get(E278->V[0], A.on_), Truthy(T7) ? Do(F_html, {Tpl(23), Do(F_icon, {V(A.check_), V(A.s_)})}) : T7)})));
}

/* MenuList, line 587 */
FVal F_MenuList(const FCall& C)
{
	FEnvPtr E268 = NewEnv(nullptr, 9);
	const FVal Q1 = C[0];
	FVal items_ = Get(Q1, A.items_);
	E268->V[0] = Get(Q1, A.close_);
	FVal filter_ = Get(Q1, A.filter_);
	FVal none_ = Get(Q1, A.none_);
	const FVal Q2 = Do(F_useState, {V(K[5])});
	const FVal Q3 = AsList(Q2);
	FVal q_ = ItemAt(Q3, 0);
	E268->V[1] = ItemAt(Q3, 1);
	const FVal Q4 = Do(F_useState, {FVal((Truthy(filter_) ? 0. : (-1.)))});
	const FVal Q5 = AsList(Q4);
	E268->V[2] = ItemAt(Q5, 0);
	E268->V[3] = ItemAt(Q5, 1);
	E268->V[4] = Do(F_useRef, {Null});
	E268->V[5] = Send(Send(q_, A.trim_, {}), A.toLowerCase_, {});
	FVal shown_ = (Truthy(E268->V[5]) ? Send(items_, A.filter_, {Fn(F_fn_55, E268)}) : items_);
	E268->V[6] = Send(shown_, A.filter_, {Fn(F_fn_56, E268)});
	E268->V[7] = GetAt(E268->V[6], Do(F_clamp, {E268->V[2], FVal((-1.)), FVal((LenN(E268->V[6]) - 1.))}));
	Do(F_useEffect, {Fn(F_fn_57, E268), Arr({E268->V[2]})});
	E268->V[8] = Fn(F_run_1, E268);
	FVal keys_ = Fn(F_keys_1, E268);
	return Do(F_html, {Tpl(16), keys_, (Truthy(filter_) ? Do(F_html, {Tpl(17), Do(F_icon, {V(A.search_), V(A.s_)}), filter_, filter_, q_, Fn(F_fn_58, E268)}) : filter_), (Truthy(filter_) ? FVal() : V(K[30])), Fn(F_fn_59, E268), (Truthy(LenN(shown_)) ? Send(shown_, A.map_, {Fn(F_fn_60, E268)}) : Do(F_html, {Tpl(24), (Truthy(none_) ? none_ : V(K[279]))}))});
}

/* line 607 */
static FVal F_fn_63(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal((Same(GetAt(o_, 0.), P0->V[0])));
}

/* act, line 608 */
static FVal F_act_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[2], {GetAt(P0->V[0], 0.)});
}

/* line 608 */
static FVal F_fn_65(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E286 = NewEnv(P0, 1);
	E286->V[0] = C[0];
	return Obj({{A.label_, GetAt(E286->V[0], 1.)}, {A.sub_, GetAt(E286->V[0], 2.)}, {A.icon_, GetAt(E286->V[0], 3.)}, {A.on_, FVal((Same(GetAt(E286->V[0], 0.), P0->V[0])))}, {A.act_, Fn(F_act_2, E286)}});
}

/* line 608 */
static FVal F_fn_64(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	FVal el_ = Get(e_, A.currentTarget_);
	Do(F_menu, {el_, Send(P0->V[1], A.map_, {Fn(F_fn_65, P0)}), Obj({{A.width_, FVal(JsMax({Num((Truthy(P0->V[3]) ? P0->V[3] : FVal(0.))), Num(Get(el_, A.offsetWidth_))}))}, {A.filter_, ((LenN(P0->V[1]) > 12.) ? V(A.Find_) : FVal())}})});
	return FVal();
}

/* Pick, line 606 */
FVal F_Pick(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E283 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E283->V[0] = Get(Q1, A.value_);
	E283->V[1] = Get(Q1, A.options_);
	E283->V[2] = Get(Q1, A.set_);
	FVal label_ = Get(Q1, A.label_);
	FVal id_ = Get(Q1, A.id_);
	FVal placeholder_ = Get(Q1, A.placeholder_);
	if (IsUndef(placeholder_)) placeholder_ = V(K[280]);
	E283->V[3] = Get(Q1, A.width_);
	FVal cur_ = Send(E283->V[1], A.find_, {Fn(F_fn_63, E283)});
	return Do(F_html, {Tpl(25), id_, label_, Fn(F_fn_64, E283), (T2 = (T1 = cur_, IsNil(T1) ? FVal() : GetAt(T1, FVal(3.))), Truthy(T2) ? Do(F_icon, {GetAt(cur_, 3.), V(A.s_)}) : T2), Do(F_cx, {V(A.cut_), (!Truthy(cur_) ? V(A.dim_) : FVal(false))}), (Truthy(cur_) ? GetAt(cur_, 1.) : (Truthy(E283->V[0]) ? (Add(Do(F_words, {E283->V[0]}), V(K[284]))) : placeholder_)), Do(F_icon, {V(A.down_)})});
}

/* line 612 */
static FVal F_fn_66(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(Get(Get(P->S_, A.ui_), A.st_), P0->V[0], FVal(!Truthy(P0->V[1])));
	Do(F_redrawAll, {});
	return FVal();
}

/* Section, line 610 */
FVal F_Section(const FCall& C)
{
	FVal T1;
	FEnvPtr E288 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	FVal id_ = Get(Q1, A.id_);
	FVal t_ = Get(Q1, A.title_);
	FVal count_ = Get(Q1, A.count_);
	FVal tools_ = Get(Q1, A.tools_);
	FVal children_ = Get(Q1, A.children_);
	FVal shut_ = Get(Q1, A.shut_);
	FVal hint_ = Get(Q1, A.hint_);
	E288->V[0] = (Add(V(K[285]), id_));
	E288->V[1] = (T1 = GetAt(Get(Get(P->S_, A.ui_), A.st_), E288->V[0]), IsNil(T1) ? FVal(!Truthy(shut_)) : T1);
	return Do(F_html, {Tpl(26), Do(F_cx, {V(A.sect_), (!Truthy(E288->V[1]) ? V(A.shut_) : FVal(false))}), id_, ToText(E288->V[1]), Fn(F_fn_66, E288), Do(F_icon, {V(A.down_), V(A.v_)}), t_, (!IsNil(count_) ? Do(F_html, {Tpl(27), count_}) : FVal(false)), tools_, (Truthy(E288->V[1]) ? Do(F_html, {Tpl(28), (Truthy(hint_) ? Do(F_html, {Tpl(29), hint_}) : hint_), children_}) : E288->V[1])});
}

/* line 615 */
static FVal F_fn_69(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((!Same(x_, P0->V[0])));
}

/* line 615 */
static FVal F_fn_68(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[1], {Send(P1->V[0], A.filter_, {Fn(F_fn_69, P0)})});
}

/* line 615 */
static FVal F_fn_67(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E291 = NewEnv(P0, 1);
	E291->V[0] = C[0];
	return Do(F_html, {Tpl(31), E291->V[0], Do(F_words, {E291->V[0]}), (Add(V(K[301]), Do(F_words, {E291->V[0]}))), Fn(F_fn_68, E291), Do(F_icon, {V(A.x_), V(A.s_)})});
}

/* line 615 */
static FVal F_fn_70(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_tagMenu, {Get(e_, A.currentTarget_), P0->V[0], P0->V[2], P0->V[1], P0->V[3]});
}

/* Tags, line 614 */
FVal F_Tags(const FCall& C)
{
	FEnvPtr E290 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E290->V[0] = Get(Q1, A.value_);
	if (IsUndef(E290->V[0])) E290->V[0] = NewArr();
	E290->V[1] = Get(Q1, A.set_);
	E290->V[2] = Get(Q1, A.suggest_);
	if (IsUndef(E290->V[2])) E290->V[2] = NewArr();
	E290->V[3] = Get(Q1, A.label_);
	if (IsUndef(E290->V[3])) E290->V[3] = V(A.tag_);
	return Do(F_html, {Tpl(30), Send(E290->V[0], A.map_, {Fn(F_fn_67, E290)}), (Add(V(K[302]), E290->V[3])), Fn(F_fn_70, E290), Do(F_icon, {V(A.plus_), V(A.s_)})});
}

/* line 618 */
static FVal F_fn_72(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	Call(P0->V[0], {});
	Call(P1->V[2], {v_});
	return FVal();
}

/* line 618 */
static FVal F_fn_71(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E296 = NewEnv(P0, 1);
	const FVal Q1 = C[0];
	E296->V[0] = Get(Q1, A.close_);
	return Do(F_html, {Tpl(32), P->TagPick_, P0->V[0], P0->V[1], Fn(F_fn_72, E296), P0->V[3]});
}

/* tagMenu, line 617 */
FVal F_tagMenu(const FCall& C)
{
	FEnvPtr E295 = NewEnv(nullptr, 4);
	const FVal& el_ = C[0];
	E295->V[0] = C[1];
	E295->V[1] = C[2];
	E295->V[2] = C[3];
	E295->V[3] = C[4];
	Do(F_popover, {el_, Fn(F_fn_71, E295), Obj({{A.width_, FVal(230.)}})});
	return FVal();
}

/* line 621 */
static FVal F_fn_73(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& t_ = C[0];
	return (!Truthy(Send(P0->V[0], A.includes_, {t_})) ? (T1 = Do(F_words, {t_}), Send(T1, A.includes_, {Send(Send(P0->V[2], A.trim_, {}), A.toLowerCase_, {})})) : FVal(false));
}

/* line 622 */
static FVal F_fn_74(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Call(P0->V[3], {Get(Get(e_, A.target_), A.value_)});
}

/* line 622 */
static FVal F_fn_76(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& h_ = C[0];
	return FVal((Same(h_, P0->V[4])));
}

/* line 622 */
static FVal F_fn_75(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	if (((Is(Get(e_, A.key_), A.Enter_) && Truthy(P0->V[4])) && !Truthy(Send(P0->V[0], A.includes_, {P0->V[4]}))))
	{
		Call(P0->V[1], {FArrB().Spread(P0->V[0]).Add((T1 = Send(P0->V[5], A.find_, {Fn(F_fn_76, P0)}), Truthy(T1) ? T1 : (((LenN(P0->V[5]) == 1.) && Truthy(P0->V[2])) ? GetAt(P0->V[5], 0.) : P0->V[4]))).End()});
	}
	return FVal();
}

/* line 623 */
static FVal F_fn_78(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[1], {FArrB().Spread(P1->V[0]).Add(P0->V[0]).End()});
}

/* line 623 */
static FVal F_fn_77(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E303 = NewEnv(P0, 1);
	E303->V[0] = C[0];
	return Do(F_html, {Tpl(34), E303->V[0], Fn(F_fn_78, E303), Do(F_icon, {V(A.tag_), V(A.s_)}), Do(F_words, {E303->V[0]})});
}

/* line 623 */
static FVal F_fn_79(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[1], {FArrB().Spread(P0->V[0]).Add(P0->V[4]).End()});
}

/* TagPick, line 620 */
FVal F_TagPick(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E298 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E298->V[0] = Get(Q1, A.value_);
	FVal suggest_ = Get(Q1, A.suggest_);
	E298->V[1] = Get(Q1, A.set_);
	FVal label_ = Get(Q1, A.label_);
	const FVal Q2 = Do(F_useState, {V(K[5])});
	const FVal Q3 = AsList(Q2);
	E298->V[2] = ItemAt(Q3, 0);
	E298->V[3] = ItemAt(Q3, 1);
	E298->V[4] = Do(F_slug, {E298->V[2]});
	E298->V[5] = Send(Send(suggest_, A.filter_, {Fn(F_fn_73, E298)}), A.slice_, {FVal(0.), FVal(40.)});
	return Do(F_html, {Tpl(33), Do(F_icon, {V(A.tag_), V(A.s_)}), (Add(V(K[309]), label_)), E298->V[2], Fn(F_fn_74, E298), Fn(F_fn_75, E298), Send(E298->V[5], A.map_, {Fn(F_fn_77, E298)}), (T2 = (T1 = (Truthy(E298->V[4]) ? FVal(!Truthy(Send(suggest_, A.includes_, {E298->V[4]}))) : E298->V[4]), Truthy(T1) ? FVal(!Truthy(Send(E298->V[0], A.includes_, {E298->V[4]}))) : T1), Truthy(T2) ? Do(F_html, {Tpl(35), Fn(F_fn_79, E298), Do(F_icon, {V(A.plus_), V(A.s_)}), label_, Do(F_words, {E298->V[4]})}) : T2), ((!Truthy(LenN(E298->V[5])) && !Truthy(E298->V[4])) ? Do(F_html, {Tpl(36)}) : FVal(false))});
}

/* line 585 */
static FVal F_fn_80(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& e_ = C[0];
	FVal inside_ = (T1 = Get(e_, A.target_), !CanSend(T1, A.closest_) ? FVal() : Send(T1, A.closest_, {V(K[316])}));
	if (Truthy(inside_))
	{
		Do(F_closePops, {FVal((Num(Get(Get(inside_, A.dataset_), A.pop_)) + 1.))});
	}
	else
	{
		if (Truthy(LenN(Get(P->S_, A.pops_))))
		{
			FVal own_ = (T3 = (T2 = Get(GetAt(Get(P->S_, A.pops_), FVal(0.)), A.el_), IsNil(T2) ? FVal() : Send(T2, A.contains_, {Get(e_, A.target_)})), Truthy(T3) ? Get(GetAt(Get(P->S_, A.pops_), 0.), A.toggle_) : T3);
			if (!Truthy(own_))
			{
				Do(F_closePops, {});
			}
		}
	}
	return FVal();
}

/* line 604 */
static FVal F_fn_81(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = C[0];
	FVal close_ = Get(Q1, A.close_);
	return Do(F_html, {Tpl(37), P->MenuList_, (IsType(P0->V[0], A.function_) ? Call(P0->V[0], {}) : P0->V[0]), close_, Get(P0->V[1], A.filter_), Get(P0->V[1], A.none_)});
}

/* menu, line 604 */
FVal F_menu(const FCall& C)
{
	FVal T1;
	FEnvPtr E281 = NewEnv(nullptr, 2);
	const FVal& anchor_ = C[0];
	E281->V[0] = C[1];
	E281->V[1] = C[2];
	if (IsUndef(E281->V[1])) E281->V[1] = NewObj();
	return Do(F_popover, {anchor_, Fn(F_fn_81, E281), FObjB().Set(A.role_, V(A.menu_)).Set(A.focus_, (!Truthy(Get(E281->V[1], A.filter_)) ? FVal(true) : FVal())).Set(A.width_, (T1 = Get(E281->V[1], A.width_), Truthy(T1) ? T1 : (Truthy(Get(E281->V[1], A.filter_)) ? FVal(280.) : FVal()))).Spread(E281->V[1]).End()});
}

/* hideTip, line 641 */
FVal F_hideTip(const FCall& C)
{
	if ((Truthy(Get(P->tipState_, A.tip_)) || Truthy(Get(P->tipState_, A.card_))))
	{
		Put(P->tipState_, A.tip_, Put(P->tipState_, A.card_, Null));
		Do(F_redrawAll, {});
	}
	return FVal();
}

/* line 645 */
static FVal F_fn_82(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FVal el_ = Get(P0->V[0], A.current_);
	if ((!Truthy(el_) || !Truthy(P0->V[1])))
	{
		return FVal();
	}
	FVal r_ = Send(el_, A.getBoundingClientRect_, {});
	FVal below_ = FVal((Lt((Add((Add(Get(Get(P0->V[1], A.at_), A.bottom_), FVal(8.))), Get(r_, A.height_))), (Num(Get(W.window_, A.innerHeight_)) - 4.))));
	(T1 = Get(el_, A.style_), Put(T1, A.left_, (Add(Do(F_clamp, {FVal(((Num((Add(Get(Get(P0->V[1], A.at_), A.left_), Get(Get(P0->V[1], A.at_), A.right_)))) / 2.) - (Num(Get(r_, A.width_)) / 2.))), FVal(6.), FVal(((Num(Get(W.window_, A.innerWidth_)) - Num(Get(r_, A.width_))) - 6.))}), V(A.px_)))));
	(T2 = Get(el_, A.style_), Put(T2, A.top_, (Add((Truthy(below_) ? (Add(Get(Get(P0->V[1], A.at_), A.bottom_), FVal(7.))) : FVal(JsMax({4., ((Num(Get(Get(P0->V[1], A.at_), A.top_)) - 7.) - Num(Get(r_, A.height_)))}))), V(A.px_)))));
	Put(Get(el_, A.style_), A.visibility_, V(A.visible_));
	return FVal();
}

/* line 646 */
static FVal F_fn_83(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[0], A.current_, el_);
}

/* line 647 */
static FVal F_fn_84(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[0], A.current_, el_);
}

/* TipBox, line 643 */
FVal F_TipBox(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E311 = NewEnv(nullptr, 2);
	E311->V[0] = Do(F_useRef, {Null});
	E311->V[1] = (T1 = Get(P->tipState_, A.tip_), Truthy(T1) ? T1 : Get(P->tipState_, A.card_));
	Do(F_useEffect, {Fn(F_fn_82, E311)});
	if (Truthy(Get(P->tipState_, A.tip_)))
	{
		return Do(F_html, {Tpl(38), Fn(F_fn_83, E311), Get(Get(P->tipState_, A.tip_), A.text_)});
	}
	if ((Truthy(Get(P->tipState_, A.card_)) && IsType(P->RecordCard_, A.function_)))
	{
		const FVal Q1 = Send(Get(Get(P->tipState_, A.card_), A.ref_), A.split_, {V(K[31])});
		const FVal Q2 = AsList(Q1);
		FVal kind_ = ItemAt(Q2, 0);
		FVal id_ = ItemAt(Q2, 1);
		return Do(F_html, {Tpl(39), (T2 = GetAt(P->KINDS_, kind_), IsNil(T2) ? FVal() : Get(T2, A.mod_)), Fn(F_fn_84, E311), P->RecordCard_, kind_, id_});
	}
	return Null;
}

/* line 634 */
static FVal F_fn_86(const FCall& C)
{
	FEnv* const P0 = C.Env;
	if ((!Truthy(Get(P0->V[0], A.isConnected_)) || Truthy(Send(Get(Get(W.document_, A.documentElement_), A.classList_), A.contains_, {V(A.dragging_)}))))
	{
		return FVal();
	}
	FVal r_ = Send(P0->V[0], A.getBoundingClientRect_, {});
	if ((Truthy(Get(Get(P0->V[0], A.dataset_), A.ref_)) && !Truthy(LenN(Get(P->S_, A.pops_)))))
	{
		Put(P->tipState_, A.card_, Obj({{A.at_, r_}, {A.ref_, Get(Get(P0->V[0], A.dataset_), A.ref_)}}));
	}
	else
	{
		if (Truthy(Get(Get(P0->V[0], A.dataset_), A.tip_)))
		{
			Put(P->tipState_, A.tip_, Obj({{A.at_, r_}, {A.text_, Get(Get(P0->V[0], A.dataset_), A.tip_)}}));
		}
	}
	Do(F_redrawAll, {});
	return FVal();
}

/* line 628 */
static FVal F_fn_85(const FCall& C)
{
	FVal T1;
	FEnvPtr E306 = NewEnv(nullptr, 1);
	const FVal& e_ = C[0];
	E306->V[0] = (T1 = Get(e_, A.target_), !CanSend(T1, A.closest_) ? FVal() : Send(T1, A.closest_, {V(K[326])}));
	if ((Same(E306->V[0], Get(P->tipState_, A.el_))))
	{
		return FVal();
	}
	Call(W.clearTimeout_, {Get(P->tipState_, A.timer_)});
	Do(F_hideTip, {});
	Put(P->tipState_, A.el_, E306->V[0]);
	if ((!Truthy(E306->V[0]) || Is(Get(e_, A.pointerType_), A.touch_)))
	{
		return FVal();
	}
	Put(P->tipState_, A.timer_, Call(W.setTimeout_, {Fn(F_fn_86, E306), FVal((Truthy(Get(Get(E306->V[0], A.dataset_), A.ref_)) ? 420. : 380.))}));
	return FVal();
}

/* line 642 */
static FVal F_fn_87(const FCall& C)
{
	Call(W.clearTimeout_, {Get(P->tipState_, A.timer_)});
	Do(F_hideTip, {});
	return FVal();
}

/* line 659 */
static FVal F_fn_88(const FCall& C)
{
	const FVal& n_ = C[0];
	return (Add(n_, FVal(1.)));
}

/* again, line 659 */
static FVal F_again_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[20], {Fn(F_fn_88, P0)});
}

/* line 661 */
static FVal F_fn_89(const FCall& C)
{
	const FVal& n_ = C[0];
	return Arr({Get(n_, A.id_), n_});
}

/* sizeOf, line 662 */
static FVal F_sizeOf_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& n_ = C[0];
	return (T1 = GetAt(Get(P0->V[19], A.size_), Get(n_, A.id_)), Truthy(T1) ? T1 : Obj({{A.w_, (T2 = Get(n_, A.w_), Truthy(T2) ? T2 : FVal(140.))}, {A.h_, (T3 = Get(n_, A.h_), Truthy(T3) ? T3 : FVal(48.))}}));
}

/* pos, line 663 */
static FVal F_pos_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	FVal o_ = ((Truthy(Get(P0->V[22], A.off_)) && Truthy(Send(Get(Get(P0->V[22], A.off_), A.ids_), A.includes_, {Get(n_, A.id_)}))) ? Get(P0->V[22], A.off_) : Null);
	return Obj({{A.x_, (Add(Get(n_, A.x_), (Truthy(o_) ? Get(o_, A.dx_) : FVal(0.))))}, {A.y_, (Add(Get(n_, A.y_), (Truthy(o_) ? Get(o_, A.dy_) : FVal(0.))))}});
}

/* bounds, line 664 */
static FVal F_bounds_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& list_ = C[0];
	if (!Truthy(LenN(list_)))
	{
		return Obj({{A.x_, FVal(0.)}, {A.y_, FVal(0.)}, {A.w_, FVal(400.)}, {A.h_, FVal(300.)}});
	}
	double a_ = 1000000000.;
	double b_ = 1000000000.;
	double c_ = (-1000000000.);
	double d_ = (-1000000000.);
	for (FIter Q1(list_); Q1.Next();)
	{
		FVal n_ = Q1.Value;
		FVal s_ = Call(P0->V[24], {n_});
		(a_ = JsMin({a_, Num(Get(n_, A.x_))}));
		(b_ = JsMin({b_, Num(Get(n_, A.y_))}));
		(c_ = JsMax({c_, Num((Add(Get(n_, A.x_), Get(s_, A.w_))))}));
		(d_ = JsMax({d_, Num((Add(Get(n_, A.y_), Get(s_, A.h_))))}));
	}
	return Obj({{A.x_, FVal(a_)}, {A.y_, FVal(b_)}, {A.w_, FVal((c_ - a_))}, {A.h_, FVal((d_ - b_))}});
}

/* toWorld, line 665 */
static FVal F_toWorld_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& cx__ = C[0];
	const FVal& cy_ = C[1];
	FVal r_ = Send(Get(P0->V[17], A.current_), A.getBoundingClientRect_, {});
	return Obj({{A.x_, FVal((((Num(cx__) - Num(Get(r_, A.left_))) - Num(Get(P0->V[18], A.x_))) / Num(Get(P0->V[18], A.z_))))}, {A.y_, FVal((((Num(cy_) - Num(Get(r_, A.top_))) - Num(Get(P0->V[18], A.y_))) / Num(Get(P0->V[18], A.z_))))}});
}

/* fit, line 666 */
static FVal F_fit_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FVal list_ = C[0];
	if (IsUndef(list_)) list_ = P0->V[0];
	FVal maxZoom_ = C[1];
	if (IsUndef(maxZoom_)) maxZoom_ = FVal(1.);
	FVal r_ = (T1 = Get(P0->V[17], A.current_), IsNil(T1) ? FVal() : Send(T1, A.getBoundingClientRect_, {}));
	if ((!Truthy(r_) || !Truthy(Get(r_, A.width_))))
	{
		return FVal();
	}
	FVal b_ = Call(P0->V[26], {(Truthy(LenN(list_)) ? list_ : P0->V[0])});
	FVal top_ = (IsType(P0->V[11], A.object_) ? Get(P0->V[11], A.top_) : P0->V[11]);
	FVal side_ = (IsType(P0->V[11], A.object_) ? Get(P0->V[11], A.side_) : P0->V[11]);
	FVal bot_ = (IsType(P0->V[11], A.object_) ? Get(P0->V[11], A.bottom_) : P0->V[11]);
	Put(P0->V[18], A.z_, Do(F_clamp, {FVal(JsMin({((Num(Get(r_, A.width_)) - (Num(side_) * 2.)) / Num(Get(b_, A.w_))), (((Num(Get(r_, A.height_)) - Num(top_)) - Num(bot_)) / Num(Get(b_, A.h_)))})), P0->V[12], maxZoom_}));
	Put(P0->V[18], A.x_, FVal((Num((Add(side_, FVal((((Num(Get(r_, A.width_)) - (Num(side_) * 2.)) - (Num(Get(b_, A.w_)) * Num(Get(P0->V[18], A.z_)))) / 2.))))) - (Num(Get(b_, A.x_)) * Num(Get(P0->V[18], A.z_))))));
	Put(P0->V[18], A.y_, FVal((Num((Add(top_, FVal(((((Num(Get(r_, A.height_)) - Num(top_)) - Num(bot_)) - (Num(Get(b_, A.h_)) * Num(Get(P0->V[18], A.z_)))) / 2.))))) - (Num(Get(b_, A.y_)) * Num(Get(P0->V[18], A.z_))))));
	Put(P0->V[18], A.fresh_, FVal(false));
	Put(P0->V[18], A.auto_, FVal(true));
	Call(P0->V[21], {});
	return FVal();
}

/* line 674 */
static FVal F_fn_90(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& n_ = C[1];
	return ((Lt(Get(n_, A.x_), Get(a_, A.x_))) ? n_ : a_);
}

/* open, line 674 */
static FVal F_open_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	Call(P0->V[28], {});
	FVal r_ = Send(Get(P0->V[17], A.current_), A.getBoundingClientRect_, {});
	if (((!Truthy(P0->V[16]) || (Ge(Get(P0->V[18], A.z_), P0->V[16]))) || !Truthy(LenN(P0->V[0]))))
	{
		return FVal();
	}
	FVal b_ = Call(P0->V[26], {P0->V[0]});
	FVal side_ = (T1 = Get(P0->V[11], A.side_), IsNil(T1) ? P0->V[11] : T1);
	FVal top_ = (T2 = Get(P0->V[11], A.top_), IsNil(T2) ? P0->V[11] : T2);
	FVal first_ = Send(P0->V[0], A.reduce_, {Fn(F_fn_90, P0)});
	FVal s_ = Call(P0->V[24], {first_});
	Put(P0->V[18], A.z_, P0->V[16]);
	Put(P0->V[18], A.x_, FVal((Num(side_) - (Num(Get(b_, A.x_)) * Num(Get(P0->V[18], A.z_))))));
	double mid_ = (Num((Add(Get(first_, A.y_), FVal((Num(Get(s_, A.h_)) / 2.))))) * Num(Get(P0->V[18], A.z_)));
	Put(P0->V[18], A.y_, (((Num(Get(b_, A.h_)) * Num(Get(P0->V[18], A.z_))) < ((Num(Get(r_, A.height_)) - Num(top_)) - Num((T3 = Get(P0->V[11], A.bottom_), IsNil(T3) ? P0->V[11] : T3)))) ? FVal((Num((Add(top_, FVal(((((Num(Get(r_, A.height_)) - Num(top_)) - Num((T4 = Get(P0->V[11], A.bottom_), IsNil(T4) ? P0->V[11] : T4))) - (Num(Get(b_, A.h_)) * Num(Get(P0->V[18], A.z_)))) / 2.))))) - (Num(Get(b_, A.y_)) * Num(Get(P0->V[18], A.z_))))) : Do(F_clamp, {FVal(((Num(Get(r_, A.height_)) / 2.) - mid_)), FVal(((Num(Get(r_, A.height_)) - Num((T5 = Get(P0->V[11], A.bottom_), IsNil(T5) ? P0->V[11] : T5))) - (Num((Add(Get(b_, A.y_), Get(b_, A.h_)))) * Num(Get(P0->V[18], A.z_))))), FVal((Num(top_) - (Num(Get(b_, A.y_)) * Num(Get(P0->V[18], A.z_)))))})));
	Call(P0->V[21], {});
	return FVal();
}

/* zoom, line 675 */
static FVal F_zoom_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& f_ = C[0];
	const FVal& cx__ = C[1];
	const FVal& cy_ = C[2];
	FVal r_ = Send(Get(P0->V[17], A.current_), A.getBoundingClientRect_, {});
	double px_ = (Num((IsNil(cx__) ? (Add(Get(r_, A.left_), FVal((Num(Get(r_, A.width_)) / 2.)))) : cx__)) - Num(Get(r_, A.left_)));
	double py_ = (Num((IsNil(cy_) ? (Add(Get(r_, A.top_), FVal((Num(Get(r_, A.height_)) / 2.)))) : cy_)) - Num(Get(r_, A.top_)));
	FVal z_ = Do(F_clamp, {FVal((Num(Get(P0->V[18], A.z_)) * Num(f_))), P0->V[12], P0->V[13]});
	Put(P0->V[18], A.x_, FVal((px_ - (((px_ - Num(Get(P0->V[18], A.x_))) * Num(z_)) / Num(Get(P0->V[18], A.z_))))));
	Put(P0->V[18], A.y_, FVal((py_ - (((py_ - Num(Get(P0->V[18], A.y_))) * Num(z_)) / Num(Get(P0->V[18], A.z_))))));
	Put(P0->V[18], A.z_, z_);
	Put(P0->V[18], A.auto_, FVal(false));
	Call(P0->V[21], {});
	return FVal();
}

/* line 676 */
static FVal F_fn_91(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& nid_ = C[0];
	return (Truthy((T1 = Get(P0->V[22], A.off_), IsNil(T1) ? FVal() : Send(Get(T1, A.ids_), A.includes_, {nid_}))) ? Get(P0->V[22], A.off_) : Null);
}

/* line 676 */
static FVal F_fn_92(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& nid_ = C[0];
	FVal n_ = Send(P0->V[23], A.get_, {nid_});
	FVal r_ = (T1 = Get(P0->V[17], A.current_), IsNil(T1) ? FVal() : Send(T1, A.getBoundingClientRect_, {}));
	if ((!Truthy(n_) || !Truthy(r_)))
	{
		return FVal();
	}
	FVal s_ = Call(P0->V[24], {n_});
	FVal x_ = (Add(FVal((Num(Get(n_, A.x_)) * Num(Get(P0->V[18], A.z_)))), Get(P0->V[18], A.x_)));
	FVal y_ = (Add(FVal((Num(Get(n_, A.y_)) * Num(Get(P0->V[18], A.z_)))), Get(P0->V[18], A.y_)));
	if (((((Lt(x_, 40.)) || (Lt(y_, 50.))) || (Gt((Add(x_, FVal((Num(Get(s_, A.w_)) * Num(Get(P0->V[18], A.z_)))))), (Num(Get(r_, A.width_)) - 40.)))) || (Gt((Add(y_, FVal((Num(Get(s_, A.h_)) * Num(Get(P0->V[18], A.z_)))))), (Num(Get(r_, A.height_)) - 40.)))))
	{
		Put(P0->V[18], A.x_, FVal(((Num(Get(r_, A.width_)) / 2.) - (Num((Add(Get(n_, A.x_), FVal((Num(Get(s_, A.w_)) / 2.))))) * Num(Get(P0->V[18], A.z_))))));
		Put(P0->V[18], A.y_, FVal(((Num(Get(r_, A.height_)) / 2.) - (Num((Add(Get(n_, A.y_), FVal((Num(Get(s_, A.h_)) / 2.))))) * Num(Get(P0->V[18], A.z_))))));
		Call(P0->V[21], {});
	}
	return FVal();
}

/* line 677 */
static FVal F_fn_93(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal el_ = Get(P0->V[17], A.current_);
	if (!Truthy(el_))
	{
		return FVal();
	}
	FVal changed_ = FVal(false);
	for (FIter Q1(Send(el_, A.querySelectorAll_, {V(K[327])})); Q1.Next();)
	{
		FVal d_ = Q1.Value;
		FVal nid_ = Get(Get(d_, A.dataset_), A.node_);
		FVal w_ = Get(d_, A.offsetWidth_);
		FVal h_ = Get(d_, A.offsetHeight_);
		FVal s_ = GetAt(Get(P0->V[19], A.size_), nid_);
		if (((!Truthy(s_) || (!Same(Get(s_, A.w_), w_))) || (!Same(Get(s_, A.h_), h_))))
		{
			Put(Get(P0->V[19], A.size_), nid_, Obj({{A.w_, w_}, {A.h_, h_}}));
			(changed_ = FVal(true));
		}
		for (FIter Q2(Send(d_, A.querySelectorAll_, {V(K[328])})); Q2.Next();)
		{
			FVal p_ = Q2.Value;
			FVal x_ = FVal((Num(Get(p_, A.offsetWidth_)) / 2.));
			FVal y_ = FVal((Num(Get(p_, A.offsetHeight_)) / 2.));
			FVal q_ = p_;
			while ((Truthy(q_) && (!Same(q_, d_))))
			{
				(x_ = (Add(x_, Get(q_, A.offsetLeft_))));
				(y_ = (Add(y_, Get(q_, A.offsetTop_))));
				(q_ = Get(q_, A.offsetParent_));
			}
			FVal k_ = (Add((Add(nid_, V(K[31]))), Get(Get(p_, A.dataset_), A.port_)));
			FVal o_ = GetAt(Get(P0->V[19], A.port_), k_);
			if (((!Truthy(o_) || (FMath::Abs((Num(Get(o_, A.x_)) - Num(x_))) > 0.5)) || (FMath::Abs((Num(Get(o_, A.y_)) - Num(y_))) > 0.5)))
			{
				Put(Get(P0->V[19], A.port_), k_, Obj({{A.x_, x_}, {A.y_, y_}}));
				(changed_ = FVal(true));
			}
		}
	}
	if ((Truthy(Get(P0->V[18], A.fresh_)) || (!Same(Get(P0->V[18], A.key_), P0->V[14]))))
	{
		Put(P0->V[18], A.key_, P0->V[14]);
		if (Truthy(Get(el_, A.clientWidth_)))
		{
			Call(P0->V[29], {});
		}
	}
	else
	{
		if (Truthy(changed_))
		{
			Call(P0->V[21], {});
		}
	}
	return FVal();
}

/* line 692 */
static FVal F_fn_95(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	if (((Truthy(Get(P1->V[18], A.fresh_)) || Truthy(Get(P1->V[18], A.auto_))) && Truthy((T1 = Get(P1->V[17], A.current_), IsNil(T1) ? FVal() : Get(T1, A.clientWidth_)))))
	{
		Send(P1->V[18], A.open_, {});
	}
	return FVal();
}

/* line 692 */
static FVal F_fn_96(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(P0->V[0], A.disconnect_, {});
}

/* line 692 */
static FVal F_fn_94(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E342 = NewEnv(P0, 1);
	E342->V[0] = New(A.ResizeObserver_, {Fn(F_fn_95, E342)});
	Send(E342->V[0], A.observe_, {Get(P0->V[17], A.current_)});
	return Fn(F_fn_96, E342);
}

/* end, line 693 */
static FVal F_end_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	const FVal& port_ = C[1];
	const FVal& side_ = C[2];
	FVal p_ = Call(P0->V[25], {n_});
	FVal s_ = Call(P0->V[24], {n_});
	FVal k_ = (Truthy(port_) ? GetAt(Get(P0->V[19], A.port_), (Add((Add(Get(n_, A.id_), V(K[31]))), port_))) : port_);
	if (Truthy(k_))
	{
		return Obj({{A.x_, (Add(Get(p_, A.x_), Get(k_, A.x_)))}, {A.y_, (Add(Get(p_, A.y_), Get(k_, A.y_)))}});
	}
	return (Truthy(P0->V[1]) ? Obj({{A.x_, (Add(Get(p_, A.x_), FVal((Num(Get(s_, A.w_)) / 2.))))}, {A.y_, (Add(Get(p_, A.y_), (Truthy(side_) ? Get(s_, A.h_) : FVal(0.))))}}) : Obj({{A.x_, (Add(Get(p_, A.x_), (Truthy(side_) ? Get(s_, A.w_) : FVal(0.))))}, {A.y_, (Add(Get(p_, A.y_), FVal((Num(Get(s_, A.h_)) / 2.))))}}));
}

/* curve, line 698 */
static FVal F_curve_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	if (Truthy(P0->V[15]))
	{
		return Cat({V(A.M_), Get(a_, A.x_), V(K[6]), Get(a_, A.y_), V(A.L_), Get(b_, A.x_), V(K[6]), Get(b_, A.y_)});
	}
	if (Truthy(P0->V[1]))
	{
		double c_ = JsMax({26., (FMath::Abs((Num(Get(b_, A.y_)) - Num(Get(a_, A.y_)))) * 0.5)});
		return Cat({V(A.M_), Get(a_, A.x_), V(K[6]), Get(a_, A.y_), V(A.C_), Get(a_, A.x_), V(K[6]), (Add(Get(a_, A.y_), FVal(c_))), V(K[6]), Get(b_, A.x_), V(K[6]), FVal((Num(Get(b_, A.y_)) - c_)), V(K[6]), Get(b_, A.x_), V(K[6]), Get(b_, A.y_)});
	}
	FVal back_ = FVal((Lt(Get(b_, A.x_), (Add(Get(a_, A.x_), FVal(10.))))));
	double c_ = (Truthy(back_) ? JsMax({70., JsMin({180., (FMath::Abs((Num(Get(b_, A.x_)) - Num(Get(a_, A.x_)))) * 0.5)})}) : JsMax({28., (FMath::Abs((Num(Get(b_, A.x_)) - Num(Get(a_, A.x_)))) * 0.5)}));
	return Cat({V(A.M_), Get(a_, A.x_), V(K[6]), Get(a_, A.y_), V(A.C_), (Add(Get(a_, A.x_), FVal(c_))), V(K[6]), Get(a_, A.y_), V(K[6]), FVal((Num(Get(b_, A.x_)) - c_)), V(K[6]), Get(b_, A.y_), V(K[6]), Get(b_, A.x_), V(K[6]), Get(b_, A.y_)});
}

/* line 704 */
static FVal F_fn_97(const FCall& C)
{
	const FVal& n_ = C[0];
	return Get(n_, A.sel_);
}

/* line 704 */
static FVal F_fn_98(const FCall& C)
{
	const FVal& n_ = C[0];
	return Get(n_, A.id_);
}

/* start, line 714 */
static FVal F_start_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Send(Get(Get(P2->V[17], A.current_), A.classList_), A.add_, {V(A.panning_)});
}

/* move, line 714 */
static FVal F_move_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& m_ = C[0];
	Put(P2->V[18], A.x_, (Add(P0->V[0], Get(m_, A.dx_))));
	Put(P2->V[18], A.y_, (Add(P0->V[1], Get(m_, A.dy_))));
	Put(P2->V[18], A.auto_, FVal(false));
	Call(P2->V[21], {});
	return FVal();
}

/* end, line 714 */
static FVal F_end_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2, T3;
	const FVal& m_ = C[0];
	(T1 = Get(P2->V[17], A.current_), IsNil(T1) ? FVal() : Send(Get(T1, A.classList_), A.remove_, {V(A.panning_)}));
	if (!Truthy(Get(m_, A.moved_)))
	{
		if (Truthy(P0->V[2]))
		{
			(T2 = P2->V[8], IsNil(T2) ? FVal() : Call(T2, {Call(P2->V[27], {Get(m_, A.x_), Get(m_, A.y_)}), (Truthy(P1->V[1]) ? P1->V[1] : Null), Obj({{A.x_, Get(m_, A.x_)}, {A.y_, Get(m_, A.y_)}})}));
		}
		else
		{
			if (!Truthy(P1->V[0]))
			{
				(T3 = P2->V[4], IsNil(T3) ? FVal() : Call(T3, {NewArr()}));
			}
		}
	}
	return FVal();
}

/* move, line 720 */
static FVal F_move_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2;
	const FVal& m_ = C[0];
	FVal t_ = (T1 = Send(W.document_, A.elementFromPoint_, {Get(m_, A.x_), Get(m_, A.y_)}), IsNil(T1) ? FVal() : (T2 = Send(T1, A.closest_, {V(K[330])}), IsNil(T2) ? FVal() : Get(Get(T2, A.dataset_), A.node_)));
	Put(P2->V[22], A.link_, Obj({{A.a_, Call(P2->V[31], {P0->V[0], P0->V[1], FVal(1.)})}, {A.b_, Call(P2->V[27], {Get(m_, A.x_), Get(m_, A.y_)})}, {A.to_, ((Truthy(t_) && (!Same(t_, P1->V[1]))) ? t_ : Null)}}));
	Call(P2->V[21], {});
	return FVal();
}

/* end, line 721 */
static FVal F_end_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& m_ = C[0];
	FVal link_ = Get(P2->V[22], A.link_);
	Put(P2->V[22], A.link_, Null);
	Call(P2->V[21], {});
	if (Truthy(Get(m_, A.cancelled_)))
	{
		return FVal();
	}
	if (!Truthy(Get(m_, A.moved_)))
	{
		Call(P2->V[6], {P1->V[1], P0->V[1], Null, Null, Obj({{A.x_, Get(m_, A.x_)}, {A.y_, Get(m_, A.y_)}})});
	}
	else
	{
		if (Truthy(link_))
		{
			Call(P2->V[6], {P1->V[1], P0->V[1], Get(link_, A.to_), (Truthy(Get(link_, A.to_)) ? Null : Call(P2->V[27], {Get(m_, A.x_), Get(m_, A.y_)})), Obj({{A.x_, Get(m_, A.x_)}, {A.y_, Get(m_, A.y_)}})});
		}
	}
	return FVal();
}

/* line 728 */
static FVal F_fn_99(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& x_ = C[0];
	return FVal((!Same(x_, P1->V[1])));
}

/* line 729 */
static FVal F_fn_100(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	const FVal& i_ = C[0];
	return FVal(!Truthy((T1 = Send(P2->V[23], A.get_, {i_}), IsNil(T1) ? FVal() : Get(T1, A.fixed_))));
}

/* g, line 731 */
static FVal F_g_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& v_ = C[0];
	return FVal((JsRound((Num(v_) / Num(P2->V[2]))) * Num(P2->V[2])));
}

/* move, line 731 */
static FVal F_move_6(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& m_ = C[0];
	FVal g_ = Fn(F_g_1, P0);
	Put(P2->V[22], A.off_, Obj({{A.ids_, P0->V[2]}, {A.dx_, Call(g_, {FVal((Num(Get(m_, A.dx_)) / Num(Get(P2->V[18], A.z_))))})}, {A.dy_, Call(g_, {FVal((Num(Get(m_, A.dy_)) / Num(Get(P2->V[18], A.z_))))})}}));
	Call(P2->V[21], {});
	return FVal();
}

/* line 732 */
static FVal F_fn_101(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& i_ = C[0];
	return Obj({{A.id_, i_}, {A.x_, (Add(Get(Send(P3->V[23], A.get_, {i_}), A.x_), Get(P0->V[0], A.dx_)))}, {A.y_, (Add(Get(Send(P3->V[23], A.get_, {i_}), A.y_), Get(P0->V[0], A.dy_)))}});
}

/* end, line 732 */
static FVal F_end_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	FEnvPtr E366 = NewEnv(P0, 1);
	const FVal& m_ = C[0];
	E366->V[0] = Get(P2->V[22], A.off_);
	Put(P2->V[22], A.off_, Null);
	if (((Truthy(E366->V[0]) && !Truthy(Get(m_, A.cancelled_))) && (Truthy(Get(E366->V[0], A.dx_)) || Truthy(Get(E366->V[0], A.dy_)))))
	{
		Call(P2->V[5], {Send(P0->V[2], A.map_, {Fn(F_fn_101, E366)})});
	}
	else
	{
		if ((((!Truthy(Get(m_, A.moved_)) && Truthy(P0->V[0])) && !Truthy(P0->V[1])) && (LenN(P2->V[33]) > 1.)))
		{
			(T1 = P2->V[4], IsNil(T1) ? FVal() : Call(T1, {Arr({P1->V[1]})}));
		}
	}
	Call(P2->V[21], {});
	return FVal();
}

/* move, line 736 */
static FVal F_move_7(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& m_ = C[0];
	FVal b_ = Call(P1->V[27], {Get(m_, A.x_), Get(m_, A.y_)});
	Put(P1->V[22], A.mar_, Obj({{A.x_, FVal(JsMin({Num(Get(P0->V[2], A.x_)), Num(Get(b_, A.x_))}))}, {A.y_, FVal(JsMin({Num(Get(P0->V[2], A.y_)), Num(Get(b_, A.y_))}))}, {A.w_, FVal(FMath::Abs((Num(Get(P0->V[2], A.x_)) - Num(Get(b_, A.x_)))))}, {A.h_, FVal(FMath::Abs((Num(Get(P0->V[2], A.y_)) - Num(Get(b_, A.y_)))))}}));
	Call(P1->V[21], {});
	return FVal();
}

/* line 737 */
static FVal F_fn_102(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& n_ = C[0];
	FVal s_ = Call(P2->V[24], {n_});
	return FVal(((((Lt(Get(n_, A.x_), (Add(Get(P0->V[0], A.x_), Get(P0->V[0], A.w_))))) && (Gt((Add(Get(n_, A.x_), Get(s_, A.w_))), Get(P0->V[0], A.x_)))) && (Lt(Get(n_, A.y_), (Add(Get(P0->V[0], A.y_), Get(P0->V[0], A.h_)))))) && (Gt((Add(Get(n_, A.y_), Get(s_, A.h_))), Get(P0->V[0], A.y_)))));
}

/* line 737 */
static FVal F_fn_103(const FCall& C)
{
	const FVal& n_ = C[0];
	return Get(n_, A.id_);
}

/* end, line 737 */
static FVal F_end_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	FEnvPtr E369 = NewEnv(P0, 1);
	const FVal& m_ = C[0];
	E369->V[0] = Get(P1->V[22], A.mar_);
	Put(P1->V[22], A.mar_, Null);
	if (!Truthy(Get(m_, A.moved_)))
	{
		(T1 = P1->V[4], IsNil(T1) ? FVal() : Call(T1, {NewArr()}));
	}
	else
	{
		if (Truthy(E369->V[0]))
		{
			(T2 = P1->V[4], IsNil(T2) ? FVal() : Call(T2, {Send(Send(P1->V[0], A.filter_, {Fn(F_fn_102, E369)}), A.map_, {Fn(F_fn_103, E369)})}));
		}
	}
	Call(P1->V[21], {});
	return FVal();
}

/* down, line 705 */
static FVal F_down_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	FEnvPtr E350 = NewEnv(P0, 3);
	const FVal& e_ = C[0];
	if (Truthy(Send(Get(e_, A.target_), A.closest_, {V(K[329])})))
	{
		return FVal();
	}
	FVal port_ = Send(Get(e_, A.target_), A.closest_, {V(K[328])});
	E350->V[0] = Send(Get(e_, A.target_), A.closest_, {V(K[330])});
	E350->V[1] = (T1 = E350->V[0], IsNil(T1) ? FVal() : Get(Get(T1, A.dataset_), A.node_));
	if (!Truthy(Send(Get(e_, A.target_), A.closest_, {V(K[331])})))
	{
		Send(Get(P0->V[17], A.current_), A.focus_, {Obj({{A.preventScroll_, FVal(true)}})});
	}
	FVal pan_ = (T2 = (((Same(Get(e_, A.button_), FVal(1.))) || (Same(Get(e_, A.button_), FVal(2.)))) ? FVal(true) : Get(P0->V[22], A.space_)), Truthy(T2) ? T2 : FVal(((!Truthy(E350->V[0]) && (Same(Get(e_, A.button_), FVal(0.)))) && !Truthy(P0->V[3]))));
	if (Truthy(pan_))
	{
		FEnvPtr E351 = NewEnv(E350, 3);
		E351->V[0] = Get(P0->V[18], A.x_);
		E351->V[1] = Get(P0->V[18], A.y_);
		E351->V[2] = FVal((Same(Get(e_, A.button_), FVal(2.))));
		if ((Same(Get(e_, A.button_), FVal(1.))))
		{
			Send(e_, A.preventDefault_, {});
		}
		FVal go_ = Obj({{A.button_, FVal(0.)}, {A.clientX_, Get(e_, A.clientX_)}, {A.clientY_, Get(e_, A.clientY_)}});
		Do(F_drag, {go_, Obj({{A.threshold_, FVal(3.)}, {A.start_, Fn(F_start_1, E351)}, {A.move_, Fn(F_move_4, E351)}, {A.end_, Fn(F_end_2, E351)}})});
		return FVal();
	}
	if (((Truthy(port_) && Truthy(P0->V[6])) && Truthy(Send(Get(Get(port_, A.dataset_), A.port_), A.startsWith_, {V(A.out_)}))))
	{
		FEnvPtr E356 = NewEnv(E350, 2);
		Send(e_, A.preventDefault_, {});
		E356->V[0] = Send(P0->V[23], A.get_, {E350->V[1]});
		E356->V[1] = Get(Get(port_, A.dataset_), A.port_);
		Do(F_drag, {e_, Obj({{A.threshold_, FVal(3.)}, {A.cursor_, V(A.crosshair_)}, {A.move_, Fn(F_move_5, E356)}, {A.end_, Fn(F_end_3, E356)}})});
		return FVal();
	}
	if (Truthy(E350->V[0]))
	{
		FEnvPtr E359 = NewEnv(E350, 3);
		if ((Truthy(Send(Get(e_, A.target_), A.closest_, {V(K[332])})) && !Truthy(Send(Get(e_, A.target_), A.closest_, {V(K[333])}))))
		{
			if (!Truthy((T3 = Send(P0->V[23], A.get_, {E350->V[1]}), IsNil(T3) ? FVal() : Get(T3, A.sel_))))
			{
				(T4 = P0->V[4], IsNil(T4) ? FVal() : Call(T4, {Arr({E350->V[1]})}));
			}
			return FVal();
		}
		E359->V[0] = Send(P0->V[33], A.includes_, {E350->V[1]});
		E359->V[1] = (T6 = (T5 = Get(e_, A.shiftKey_), Truthy(T5) ? T5 : Get(e_, A.ctrlKey_)), Truthy(T6) ? T6 : Get(e_, A.metaKey_));
		if (!Truthy(E359->V[0]))
		{
			(T7 = P0->V[4], IsNil(T7) ? FVal() : Call(T7, {(Truthy(E359->V[1]) ? FArrB().Spread(P0->V[33]).Add(E350->V[1]).End() : Arr({E350->V[1]}))}));
		}
		else
		{
			if (Truthy(E359->V[1]))
			{
				(T8 = P0->V[4], IsNil(T8) ? FVal() : Call(T8, {Send(P0->V[33], A.filter_, {Fn(F_fn_99, E359)})}));
				return FVal();
			}
		}
		E359->V[2] = Send((Truthy(E359->V[0]) ? P0->V[33] : (Truthy(E359->V[1]) ? FArrB().Spread(P0->V[33]).Add(E350->V[1]).End() : Arr({E350->V[1]}))), A.filter_, {Fn(F_fn_100, E359)});
		if ((!Truthy(P0->V[5]) || !Truthy(LenN(E359->V[2]))))
		{
			return FVal();
		}
		Do(F_drag, {e_, Obj({{A.threshold_, FVal(4.)}, {A.cursor_, V(A.move_)}, {A.move_, Fn(F_move_6, E359)}, {A.end_, Fn(F_end_4, E359)}})});
		return FVal();
	}
	E350->V[2] = Call(P0->V[27], {Get(e_, A.clientX_), Get(e_, A.clientY_)});
	Do(F_drag, {e_, Obj({{A.threshold_, FVal(3.)}, {A.move_, Fn(F_move_7, E350)}, {A.end_, Fn(F_end_5, E350)}})});
	return FVal();
}

/* line 743 */
static FVal F_fn_104(const FCall& C)
{
	const FVal& n_ = C[0];
	return Get(n_, A.sel_);
}

/* mid, line 747 */
static FVal F_mid_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& n_ = C[0];
	FVal s_ = Call(P2->V[24], {n_});
	return Arr({(Add(Get(n_, A.x_), FVal((Num(Get(s_, A.w_)) / 2.)))), (Add(Get(n_, A.y_), FVal((Num(Get(s_, A.h_)) / 2.))))});
}

/* line 749 */
static FVal F_fn_105(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Send(P2->V[18], A.reveal_, {Get(P0->V[0], A.id_)});
}

/* line 751 */
static FVal F_fn_106(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& i_ = C[0];
	return FVal(!Truthy(Get(Send(P2->V[23], A.get_, {i_}), A.fixed_)));
}

/* line 751 */
static FVal F_fn_107(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& i_ = C[0];
	return Obj({{A.id_, i_}, {A.x_, (Add(Get(Send(P2->V[23], A.get_, {i_}), A.x_), FVal((Num(GetAt(P1->V[0], 0.)) * Num(P0->V[0])))))}, {A.y_, (Add(Get(Send(P2->V[23], A.get_, {i_}), A.y_), FVal((Num(GetAt(P1->V[0], 1.)) * Num(P0->V[0])))))}});
}

/* keys, line 740 */
static FVal F_keys_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	double D1 = 0;
	FEnvPtr E372 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	if ((!Same(Get(e_, A.target_), Get(P0->V[17], A.current_))))
	{
		return FVal();
	}
	if (Is(Get(e_, A.key_), K[6]))
	{
		Send(e_, A.preventDefault_, {});
		Send(e_, A.stopPropagation_, {});
		if (!Truthy(Get(P0->V[22], A.space_)))
		{
			Put(P0->V[22], A.space_, FVal(true));
			Call(P0->V[21], {});
		}
		return FVal();
	}
	if ((Is(Get(e_, A.key_), A.f_) || Is(Get(e_, A.key_), A.F_)))
	{
		Send(e_, A.preventDefault_, {});
		Call(P0->V[28], {(Truthy(LenN(P0->V[33])) ? Send(P0->V[0], A.filter_, {Fn(F_fn_104, E372)}) : P0->V[0]), FVal((Truthy(LenN(P0->V[33])) ? 1.2 : 1.))});
		return FVal();
	}
	if ((Is(Get(e_, A.key_), K[28]) || Is(Get(e_, A.key_), K[334])))
	{
		Call(P0->V[30], {FVal(1.2)});
	}
	if (Is(Get(e_, A.key_), K[190]))
	{
		Call(P0->V[30], {FVal((1. / 1.2))});
	}
	if (Is(Get(e_, A.key_), K[30]))
	{
		Call(P0->V[30], {FVal((1. / Num(Get(P0->V[18], A.z_))))});
	}
	E372->V[0] = GetAt(Obj({{A.ArrowLeft_, Arr({FVal((-1.)), FVal(0.)})}, {A.ArrowRight_, Arr({FVal(1.), FVal(0.)})}, {A.ArrowUp_, Arr({FVal(0.), FVal((-1.))})}, {A.ArrowDown_, Arr({FVal(0.), FVal(1.)})}}), Get(e_, A.key_));
	if (((Truthy(E372->V[0]) && (Truthy(Get(e_, A.altKey_)) || !Truthy(LenN(P0->V[33])))) && Truthy(LenN(P0->V[0]))))
	{
		FEnvPtr E377 = NewEnv(E372, 1);
		Send(e_, A.preventDefault_, {});
		Send(e_, A.stopPropagation_, {});
		FVal from_ = Send(P0->V[23], A.get_, {GetAt(P0->V[33], 0.)});
		FVal mid_ = Fn(F_mid_1, E377);
		E377->V[0] = (Truthy(from_) ? Null : GetAt(P0->V[0], 0.));
		double far_ = Endless;
		if (Truthy(from_))
		{
			const FVal Q1 = Call(mid_, {from_});
			const FVal Q2 = AsList(Q1);
			FVal x_ = ItemAt(Q2, 0);
			FVal y_ = ItemAt(Q2, 1);
			for (FIter Q3(P0->V[0]); Q3.Next();)
			{
				FVal n_ = Q3.Value;
				if ((Same(n_, from_)))
				{
					continue;
				}
				const FVal Q4 = Call(mid_, {n_});
				const FVal Q5 = AsList(Q4);
				FVal a_ = ItemAt(Q5, 0);
				FVal b_ = ItemAt(Q5, 1);
				double along_ = (((Num(a_) - Num(x_)) * Num(GetAt(E372->V[0], 0.))) + ((Num(b_) - Num(y_)) * Num(GetAt(E372->V[0], 1.))));
				double off_ = (D1 = FMath::Abs(((Num(a_) - Num(x_)) * Num(GetAt(E372->V[0], 1.)))), D1 + FMath::Abs(((Num(b_) - Num(y_)) * Num(GetAt(E372->V[0], 0.)))));
				if (((along_ > 4.) && ((along_ + (off_ * 2.)) < far_)))
				{
					(far_ = (along_ + (off_ * 2.)));
					(E377->V[0] = n_);
				}
			}
		}
		if (Truthy(E377->V[0]))
		{
			(T1 = P0->V[4], IsNil(T1) ? FVal() : Call(T1, {Arr({Get(E377->V[0], A.id_)})}));
			Call(W.requestAnimationFrame_, {Fn(F_fn_105, E377)});
		}
		return FVal();
	}
	if (((Truthy(E372->V[0]) && Truthy(LenN(P0->V[33]))) && Truthy(P0->V[5])))
	{
		FEnvPtr E385 = NewEnv(E372, 1);
		Send(e_, A.preventDefault_, {});
		Send(e_, A.stopPropagation_, {});
		E385->V[0] = FVal((Num(P0->V[2]) * (Truthy(Get(e_, A.shiftKey_)) ? 5. : 1.)));
		Call(P0->V[5], {Send(Send(P0->V[33], A.filter_, {Fn(F_fn_106, E385)}), A.map_, {Fn(F_fn_107, E385)})});
		return FVal();
	}
	(T2 = P0->V[9], IsNil(T2) ? FVal() : Call(T2, {e_, P0->V[33]}));
	return FVal();
}

/* line 754 */
static FVal F_fn_108(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[17], A.current_, el_);
}

/* line 754 */
static FVal F_fn_109(const FCall& C)
{
	const FVal& e_ = C[0];
	return Send(e_, A.preventDefault_, {});
}

/* line 754 */
static FVal F_fn_110(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if ((Is(Get(e_, A.key_), K[6]) && Truthy(Get(P0->V[22], A.space_))))
	{
		Put(P0->V[22], A.space_, FVal(false));
		Call(P0->V[21], {});
	}
	return FVal();
}

/* line 755 */
static FVal F_fn_111(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& e_ = C[0];
	if (Truthy(Send(Get(e_, A.target_), A.closest_, {V(K[351])})))
	{
		return FVal();
	}
	Send(e_, A.preventDefault_, {});
	if (Truthy(Get(e_, A.shiftKey_)))
	{
		(T1 = P0->V[18], T2 = Get(T1, A.x_), Put(T1, A.x_, FVal(Num(T2) - Num((T3 = Get(e_, A.deltaY_), Truthy(T3) ? T3 : Get(e_, A.deltaX_))))));
		Put(P0->V[18], A.auto_, FVal(false));
		Call(P0->V[21], {});
	}
	else
	{
		Call(P0->V[30], {FVal(FMath::Exp(((-Num(Get(e_, A.deltaY_))) * (Truthy(Get(e_, A.ctrlKey_)) ? 0.01 : 0.0014)))), Get(e_, A.clientX_), Get(e_, A.clientY_)});
	}
	return FVal();
}

/* line 756 */
static FVal F_fn_112(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	FVal n_ = Send(Get(e_, A.target_), A.closest_, {V(K[330])});
	if ((Truthy(n_) && !Truthy(Send(Get(e_, A.target_), A.closest_, {V(K[331])}))))
	{
		(T1 = P0->V[10], IsNil(T1) ? FVal() : Call(T1, {Get(Get(n_, A.dataset_), A.node_)}));
	}
	return FVal();
}

/* line 759 */
static FVal F_fn_113(const FCall& C)
{
	const FVal& f_ = C[0];
	return Do(F_html, {Tpl(41), (Add(V(A.f_), Get(f_, A.id_))), Obj({{A.left_, (Add(Get(f_, A.x_), V(A.px_)))}, {A.top_, (Add(Get(f_, A.y_), V(A.px_)))}, {A.width_, (Add(Get(f_, A.w_), V(A.px_)))}, {A.height_, (Add(Get(f_, A.h_), V(A.px_)))}}), Get(f_, A.title_)});
}

/* line 760 */
static FVal F_fn_115(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	Send(e_, A.stopPropagation_, {});
	Call(P1->V[7], {Get(P0->V[0], A.id_)});
	return FVal();
}

/* line 760 */
static FVal F_fn_114(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E396 = NewEnv(P0, 1);
	E396->V[0] = C[0];
	FVal n_ = Send(P0->V[23], A.get_, {Get(E396->V[0], A.a_)});
	FVal m_ = Send(P0->V[23], A.get_, {Get(E396->V[0], A.b_)});
	if ((!Truthy(n_) || !Truthy(m_)))
	{
		return Null;
	}
	FVal p_ = Call(P0->V[31], {n_, Get(E396->V[0], A.ap_), FVal(1.)});
	FVal q_ = Call(P0->V[31], {m_, Get(E396->V[0], A.bp_), FVal(0.)});
	FVal d_ = (Truthy(Get(E396->V[0], A.d_)) ? Send(E396->V[0], A.d_, {p_, q_}) : Call(P0->V[32], {p_, q_}));
	return Do(F_html, {Tpl(42), Get(E396->V[0], A.id_), (Truthy(P0->V[7]) ? Do(F_html, {Tpl(43), d_, Fn(F_fn_115, E396)}) : P0->V[7]), Do(F_cx, {V(A.wire_), Get(E396->V[0], A.cls_), (T1 = Get(E396->V[0], A.sel_), Truthy(T1) ? V(A.sel_) : T1)}), (Truthy(Get(E396->V[0], A.tone_)) ? Cat({V(K[365]), Get(E396->V[0], A.tone_)}) : FVal()), d_, (((!Same(Get(E396->V[0], A.arrow_), FVal(false))) && !Truthy(P0->V[15])) ? Do(F_html, {Tpl(44), Get(q_, A.x_), Get(q_, A.y_), (Truthy(Get(E396->V[0], A.sel_)) ? V(K[369]) : (T2 = Get(E396->V[0], A.tone_), Truthy(T2) ? T2 : V(K[370])))}) : FVal(false))});
}

/* line 762 */
static FVal F_fn_117(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[7], {Get(P0->V[0], A.id_)});
}

/* line 762 */
static FVal F_fn_116(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E398 = NewEnv(P0, 1);
	E398->V[0] = C[0];
	if (!Truthy(Get(E398->V[0], A.label_)))
	{
		return Null;
	}
	FVal n_ = Send(P0->V[23], A.get_, {Get(E398->V[0], A.a_)});
	FVal m_ = Send(P0->V[23], A.get_, {Get(E398->V[0], A.b_)});
	if ((!Truthy(n_) || !Truthy(m_)))
	{
		return Null;
	}
	FVal p_ = Call(P0->V[31], {n_, Get(E398->V[0], A.ap_), FVal(1.)});
	FVal q_ = Call(P0->V[31], {m_, Get(E398->V[0], A.bp_), FVal(0.)});
	FVal t_ = (T1 = Get(E398->V[0], A.at_), IsNil(T1) ? FVal(0.5) : T1);
	return Do(F_html, {Tpl(46), (Add(V(A.l_), Get(E398->V[0], A.id_))), (Truthy(P0->V[7]) ? Fn(F_fn_117, E398) : P0->V[7]), Obj({{A.left_, (Add(Do(F_lerp, {Get(p_, A.x_), Get(q_, A.x_), t_}), V(A.px_)))}, {A.top_, (Add(Do(F_lerp, {Get(p_, A.y_), Get(q_, A.y_), t_}), V(A.px_)))}}), Get(E398->V[0], A.label_)});
}

/* line 763 */
static FVal F_fn_118(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& n_ = C[0];
	FVal p_ = Call(P0->V[25], {n_});
	return Do(F_html, {Tpl(47), Get(n_, A.id_), Get(n_, A.id_), Do(F_cx, {V(A.bnode_), (T1 = Get(n_, A.sel_), Truthy(T1) ? V(A.sel_) : T1), Get(n_, A.cls_), ((Same((T2 = Get(P0->V[22], A.link_), IsNil(T2) ? FVal() : Get(T2, A.to_)), Get(n_, A.id_))) ? V(A.aim_) : FVal(false))}), Obj({{A.left_, (Add(Get(p_, A.x_), V(A.px_)))}, {A.top_, (Add(Get(p_, A.y_), V(A.px_)))}, {A.width_, (Truthy(Get(n_, A.w_)) ? (Add(Get(n_, A.w_), V(A.px_))) : V(K[5]))}}), Get(n_, A.el_)});
}

/* to, line 768 */
static FVal F_to_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& cx__ = C[0];
	const FVal& cy_ = C[1];
	Put(P2->V[18], A.x_, FVal(((Num(Get(P1->V[0], A.width_)) / 2.) - (Num((Add(FVal((((Num(cx__) - Num(Get(P0->V[0], A.left_))) - Num(P0->V[2])) * Num(P0->V[1]))), P1->V[1]))) * Num(Get(P2->V[18], A.z_))))));
	Put(P2->V[18], A.y_, FVal(((Num(Get(P1->V[0], A.height_)) / 2.) - (Num((Add(FVal((((Num(cy_) - Num(Get(P0->V[0], A.top_))) - Num(P0->V[3])) * Num(P0->V[1]))), P1->V[2]))) * Num(Get(P2->V[18], A.z_))))));
	Call(P2->V[21], {});
	return FVal();
}

/* move, line 768 */
static FVal F_move_8(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return Call(P0->V[4], {Get(q_, A.x_), Get(q_, A.y_)});
}

/* jump, line 768 */
static FVal F_jump_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E402 = NewEnv(P0, 5);
	const FVal& e_ = C[0];
	E402->V[0] = Send(Get(e_, A.currentTarget_), A.getBoundingClientRect_, {});
	E402->V[1] = FVal(JsMax({(Num(P0->V[3]) / Num(Get(E402->V[0], A.width_))), (Num(P0->V[4]) / Num(Get(E402->V[0], A.height_)))}));
	E402->V[2] = FVal(((Num(Get(E402->V[0], A.width_)) - (Num(P0->V[3]) / Num(E402->V[1]))) / 2.));
	E402->V[3] = FVal(((Num(Get(E402->V[0], A.height_)) - (Num(P0->V[4]) / Num(E402->V[1]))) / 2.));
	E402->V[4] = Fn(F_to_2, E402);
	Send(e_, A.stopPropagation_, {});
	Call(E402->V[4], {Get(e_, A.clientX_), Get(e_, A.clientY_)});
	Do(F_drag, {e_, Obj({{A.move_, Fn(F_move_8, E402)}})});
	return FVal();
}

/* line 769 */
static FVal F_fn_120(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& n_ = C[0];
	FVal s_ = Call(P1->V[24], {n_});
	FVal p_ = Call(P1->V[25], {n_});
	return Do(F_html, {Tpl(51), Get(n_, A.id_), Get(p_, A.x_), Get(p_, A.y_), Get(s_, A.w_), Get(s_, A.h_), (Truthy(Get(n_, A.sel_)) ? V(K[387]) : (T1 = Get(n_, A.tone_), Truthy(T1) ? T1 : V(K[388])))});
}

/* line 767 */
static FVal F_fn_119(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E401 = NewEnv(P0, 5);
	E401->V[0] = (T2 = (T1 = Get(P0->V[17], A.current_), IsNil(T1) ? FVal() : Send(T1, A.getBoundingClientRect_, {})), Truthy(T2) ? T2 : Obj({{A.width_, FVal(800.)}, {A.height_, FVal(500.)}}));
	double vx_ = ((-Num(Get(P0->V[18], A.x_))) / Num(Get(P0->V[18], A.z_)));
	double vy_ = ((-Num(Get(P0->V[18], A.y_))) / Num(Get(P0->V[18], A.z_)));
	double vw_ = (Num(Get(E401->V[0], A.width_)) / Num(Get(P0->V[18], A.z_)));
	double vh_ = (Num(Get(E401->V[0], A.height_)) / Num(Get(P0->V[18], A.z_)));
	E401->V[1] = FVal((JsMin({Num(Get(P0->V[34], A.x_)), vx_}) - 40.));
	E401->V[2] = FVal((JsMin({Num(Get(P0->V[34], A.y_)), vy_}) - 40.));
	E401->V[3] = FVal(((JsMax({Num((Add(Get(P0->V[34], A.x_), Get(P0->V[34], A.w_)))), (vx_ + vw_)}) + 40.) - Num(E401->V[1])));
	E401->V[4] = FVal(((JsMax({Num((Add(Get(P0->V[34], A.y_), Get(P0->V[34], A.h_)))), (vy_ + vh_)}) + 40.) - Num(E401->V[2])));
	FVal jump_ = Fn(F_jump_1, E401);
	return Do(F_html, {Tpl(50), jump_, Cat({E401->V[1], V(K[6]), E401->V[2], V(K[6]), E401->V[3], V(K[6]), E401->V[4]}), Send(P0->V[0], A.map_, {Fn(F_fn_120, E401)}), FVal(vx_), FVal(vy_), FVal(vw_), FVal(vh_), FVal((Num(E401->V[3]) / 140.))});
}

/* act, line 770 */
static FVal F_act_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[30], {FVal((1. / 1.25))});
}

/* line 770 */
static FVal F_fn_121(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[30], {FVal((1. / Num(Get(P0->V[18], A.z_))))});
}

/* act, line 770 */
static FVal F_act_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[30], {FVal(1.25)});
}

/* act, line 770 */
static FVal F_act_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[28], {});
}

/* Board, line 657 */
FVal F_Board(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	FEnvPtr E316 = NewEnv(nullptr, 35);
	const FVal Q1 = C[0];
	FVal id_ = Get(Q1, A.id_);
	E316->V[0] = Get(Q1, A.nodes_);
	FVal wires_ = Get(Q1, A.wires_);
	if (IsUndef(wires_)) wires_ = NewArr();
	FVal frames_ = Get(Q1, A.frames_);
	FVal under_ = Get(Q1, A.under_);
	FVal over_ = Get(Q1, A.over_);
	E316->V[1] = Get(Q1, A.vertical_);
	E316->V[2] = Get(Q1, A.grid_);
	if (IsUndef(E316->V[2])) E316->V[2] = FVal(8.);
	E316->V[3] = Get(Q1, A.marquee_);
	E316->V[4] = Get(Q1, A.onSelect_);
	E316->V[5] = Get(Q1, A.onMove_);
	E316->V[6] = Get(Q1, A.onConnect_);
	E316->V[7] = Get(Q1, A.onWire_);
	E316->V[8] = Get(Q1, A.onMenu_);
	E316->V[9] = Get(Q1, A.onKey_);
	E316->V[10] = Get(Q1, A.onOpen_);
	FVal tools_ = Get(Q1, A.tools_);
	FVal map_ = Get(Q1, A.map_);
	if (IsUndef(map_)) map_ = FVal(true);
	E316->V[11] = Get(Q1, A.pad_);
	if (IsUndef(E316->V[11])) E316->V[11] = FVal(60.);
	E316->V[12] = Get(Q1, A.minZ_);
	if (IsUndef(E316->V[12])) E316->V[12] = FVal(0.2);
	E316->V[13] = Get(Q1, A.maxZ_);
	if (IsUndef(E316->V[13])) E316->V[13] = FVal(2.);
	E316->V[14] = Get(Q1, A.fitKey_);
	E316->V[15] = Get(Q1, A.straight_);
	E316->V[16] = Get(Q1, A.readable_);
	if (IsUndef(E316->V[16])) E316->V[16] = FVal(0.);
	E316->V[17] = Do(F_useRef, {Null});
	E316->V[18] = (T1 = P->BOARDS_, T2 = id_, T3 = Get(T1, T2), Truthy(T3) ? T3 : Put(T1, T2, Obj({{A.x_, FVal(0.)}, {A.y_, FVal(0.)}, {A.z_, FVal(1.)}, {A.fresh_, FVal(true)}, {A.key_, E316->V[14]}})));
	E316->V[19] = Get(Do(F_useRef, {Obj({{A.size_, NewObj()}, {A.port_, NewObj()}})}), A.current_);
	const FVal Q2 = Do(F_useState, {FVal(0.)});
	const FVal Q3 = AsList(Q2);
	E316->V[20] = ItemAt(Q3, 1);
	E316->V[21] = Fn(F_again_1, E316);
	E316->V[22] = Get(Do(F_useRef, {Obj({{A.off_, Null}, {A.link_, Null}, {A.mar_, Null}, {A.space_, FVal(false)}})}), A.current_);
	E316->V[23] = NewMap(Send(E316->V[0], A.map_, {Fn(F_fn_89, E316)}));
	E316->V[24] = Fn(F_sizeOf_1, E316);
	E316->V[25] = Fn(F_pos_1, E316);
	E316->V[26] = Fn(F_bounds_1, E316);
	E316->V[27] = Fn(F_toWorld_1, E316);
	E316->V[28] = Fn(F_fit_2, E316);
	E316->V[29] = Fn(F_open_1, E316);
	E316->V[30] = Fn(F_zoom_1, E316);
	Put(E316->V[18], A.fit_, E316->V[28]);
	Put(E316->V[18], A.open_, E316->V[29]);
	Put(E316->V[18], A.off_, Fn(F_fn_91, E316));
	Put(E316->V[18], A.reveal_, Fn(F_fn_92, E316));
	Do(F_useEffect, {Fn(F_fn_93, E316)});
	Do(F_useEffect, {Fn(F_fn_94, E316), NewArr()});
	E316->V[31] = Fn(F_end_1, E316);
	E316->V[32] = Fn(F_curve_1, E316);
	E316->V[33] = Send(Send(E316->V[0], A.filter_, {Fn(F_fn_97, E316)}), A.map_, {Fn(F_fn_98, E316)});
	FVal down_ = Fn(F_down_1, E316);
	E316->V[34] = Call(E316->V[26], {E316->V[0]});
	FVal keys_ = Fn(F_keys_2, E316);
	return Do(F_html, {Tpl(40), Do(F_cx, {V(A.board_), (T4 = Get(E316->V[22], A.space_), Truthy(T4) ? V(A.pan_) : T4)}), Fn(F_fn_108, E316), down_, Fn(F_fn_109, E316), keys_, Fn(F_fn_110, E316), Fn(F_fn_111, E316), Fn(F_fn_112, E316), Obj({{A.transform_, Cat({V(K[352]), Get(E316->V[18], A.x_), V(K[353]), Get(E316->V[18], A.y_), V(K[354]), Get(E316->V[18], A.z_), V(K[192])})}, {K[355], Get(E316->V[18], A.z_)}}), under_, (T5 = frames_, IsNil(T5) ? FVal() : Send(T5, A.map_, {Fn(F_fn_113, E316)})), Send(wires_, A.map_, {Fn(F_fn_114, E316)}), (T6 = Get(E316->V[22], A.link_), Truthy(T6) ? Do(F_html, {Tpl(45), Call(E316->V[32], {Get(Get(E316->V[22], A.link_), A.a_), (Truthy(Get(Get(E316->V[22], A.link_), A.to_)) ? Call(E316->V[31], {Send(E316->V[23], A.get_, {Get(Get(E316->V[22], A.link_), A.to_)}), V(A.in_), FVal(0.)}) : Get(Get(E316->V[22], A.link_), A.b_))})}) : T6), Send(wires_, A.map_, {Fn(F_fn_116, E316)}), Send(E316->V[0], A.map_, {Fn(F_fn_118, E316)}), (T7 = Get(E316->V[22], A.mar_), Truthy(T7) ? Do(F_html, {Tpl(48), Obj({{A.left_, (Add(Get(Get(E316->V[22], A.mar_), A.x_), V(A.px_)))}, {A.top_, (Add(Get(Get(E316->V[22], A.mar_), A.y_), V(A.px_)))}, {A.width_, (Add(Get(Get(E316->V[22], A.mar_), A.w_), V(A.px_)))}, {A.height_, (Add(Get(Get(E316->V[22], A.mar_), A.h_), V(A.px_)))}})}) : T7), (Truthy(over_) ? Do(F_html, {Tpl(49), over_}) : over_), (T9 = (T8 = (Truthy(map_) ? FVal((LenN(E316->V[0]) > 7.)) : map_), Truthy(T8) ? FVal(!(Truthy(Get(E316->V[17], A.current_)) && ((Lt(Get(Get(E316->V[17], A.current_), A.clientHeight_), 380.)) || (Lt(Get(Get(E316->V[17], A.current_), A.clientWidth_), 620.))))) : T8), Truthy(T9) ? Call(Fn(F_fn_119, E316), {}) : T9), tools_, Do(F_btn, {Obj({{A.icon_, V(A.minus_)}, {A.tip_, V(K[389])}, {A.act_, Fn(F_act_3, E316)}})}), Fn(F_fn_121, E316), FVal(JsRound((Num(Get(E316->V[18], A.z_)) * 100.))), Do(F_btn, {Obj({{A.icon_, V(A.plus_)}, {A.tip_, V(K[390])}, {A.act_, Fn(F_act_4, E316)}})}), Do(F_btn, {Obj({{A.icon_, V(A.fit_)}, {A.tip_, V(K[391])}, {A.act_, Fn(F_act_5, E316)}})})});
}

void Hoist_PopoversMenus()
{
	P->popover_ = Fn(F_popover, nullptr);
	P->closePops_ = Fn(F_closePops, nullptr);
	P->PopBox_ = Fn(F_PopBox, nullptr);
	P->PopLayer_ = Fn(F_PopLayer, nullptr);
	P->MenuList_ = Fn(F_MenuList, nullptr);
	P->Pick_ = Fn(F_Pick, nullptr);
	P->Section_ = Fn(F_Section, nullptr);
	P->Tags_ = Fn(F_Tags, nullptr);
	P->tagMenu_ = Fn(F_tagMenu, nullptr);
	P->TagPick_ = Fn(F_TagPick, nullptr);
	P->hideTip_ = Fn(F_hideTip, nullptr);
	P->TipBox_ = Fn(F_TipBox, nullptr);
	P->Board_ = Fn(F_Board, nullptr);
}

#pragma optimize("", off)
void Main_PopoversMenus()
{
	{
		P->popSeq_ = FVal(0.);
		Send(W.document_, A.addEventListener_, {V(A.pointerdown_), Fn(F_fn_80, nullptr), FVal(true)});
		P->menu_ = Fn(F_menu, nullptr);
	}
	{
		P->tipState_ = Obj({{A.tip_, Null}, {A.card_, Null}, {A.timer_, FVal(0.)}, {A.el_, Null}});
		Send(W.document_, A.addEventListener_, {V(A.pointerover_), Fn(F_fn_85, nullptr)});
		Send(W.document_, A.addEventListener_, {V(A.pointerdown_), Fn(F_fn_87, nullptr), FVal(true)});
	}
	{
		P->BOARDS_ = NewObj();
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
