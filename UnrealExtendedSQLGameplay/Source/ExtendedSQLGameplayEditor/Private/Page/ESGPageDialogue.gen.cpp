// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 4795 */
static FVal F_fn_1675(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((!Same(Get(q_, A.id_), Get(P0->V[0], A.id_))));
}

/* makeNode, line 4789 */
FVal F_makeNode(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E3786 = NewEnv(nullptr, 1);
	E3786->V[0] = C[0];
	const FVal& kind_ = C[1];
	const FVal& x_ = C[2];
	const FVal& y_ = C[3];
	FVal id_ = Do(F_newNodeId, {E3786->V[0], kind_});
	FVal n_ = Obj({{A.id_, id_}, {A.kind_, kind_}, {A.x_, FVal((JsRound((Num(x_) / 8.)) * 8.))}, {A.y_, FVal((JsRound((Num(y_) / 8.)) * 8.))}});
	FVal first_ = GetAt(Keys((T1 = Get(E3786->V[0], A.speakers_), Truthy(T1) ? T1 : NewObj())), 0.);
	if (Is(kind_, A.line_))
	{
		Put(n_, A.speaker_, first_);
		Put(n_, A.texts_, Arr({Obj({{A.id_, Do(F_freePart, {V(A.text_), id_, E3786->V[0]})}, {A.slot_, V(A.line_)}, {A.text_, V(K[5])}})}));
	}
	if (Is(kind_, A.option_))
	{
		Put(n_, A.texts_, Arr({Obj({{A.id_, Do(F_freePart, {V(A.text_), id_, E3786->V[0]})}, {A.slot_, V(A.button_)}, {A.text_, V(K[5])}})}));
	}
	if (Is(kind_, A.step_))
	{
		Put(n_, A.actions_, Arr({Obj({{A.do_, V(A.item_give_)}, {A.item_, Do(F_money, {})}, {A.count_, FVal(1.)}})}));
	}
	if (Is(kind_, A.roll_))
	{
		Put(n_, A.roll_, Obj({{A.die_, FVal(20.)}, {A.attribute_, Do(F_likeAttr, {V(A.charm_)})}, {A.against_, FVal(12.)}}));
	}
	if (Is(kind_, A.call_))
	{
		Put(n_, A.next_dialogue_, (T2 = Send(Do(F_all, {V(A.dialogue_)}), A.find_, {Fn(F_fn_1675, E3786)}), IsNil(T2) ? FVal() : Get(T2, A.id_)));
	}
	Put(Get(E3786->V[0], A.nodes_), id_, n_);
	return n_;
}

/* line 4799 */
static FVal F_fn_1677(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((!Truthy(Send(P0->V[0], A.includes_, {Get(e_, A.from_)})) && !Truthy(Send(P0->V[0], A.includes_, {Get(e_, A.to_)}))));
}

/* line 4799 */
static FVal F_fn_1678(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal(!Truthy(Send(P0->V[0], A.includes_, {x_})));
}

/* line 4799 */
static FVal F_fn_1676(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& d_ = C[0];
	for (FIter Q1(P0->V[0]); Q1.Next();)
	{
		FVal i_ = Q1.Value;
		{
			(Del(Get(d_, A.nodes_), i_));
		}
	}
	Put(d_, A.edges_, Send(Get(d_, A.edges_), A.filter_, {Fn(F_fn_1677, P0)}));
	for (FIter Q2(Values(Get(d_, A.nodes_))); Q2.Next();)
	{
		FVal n_ = Q2.Value;
		{
			if (Truthy(Send(P0->V[0], A.includes_, {Get(n_, A.late_)})))
			{
				(Del(n_, A.late_));
			}
		}
	}
	for (FIter Q3((T2 = (T1 = Get(d_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.frames_)), Truthy(T2) ? T2 : NewArr())); Q3.Next();)
	{
		FVal f_ = Q3.Value;
		{
			Put(f_, A.nodes_, Send(Get(f_, A.nodes_), A.filter_, {Fn(F_fn_1678, P0)}));
		}
	}
	return FVal();
}

/* dropNodes, line 4799 */
FVal F_dropNodes(const FCall& C)
{
	FEnvPtr E3792 = NewEnv(nullptr, 1);
	const FVal& id_ = C[0];
	E3792->V[0] = C[1];
	Do(F_change, {V(A.dialogue_), id_, (Add(V(K[301]), Do(F_plural, {FVal(LenN(E3792->V[0])), V(A.node_)}))), Fn(F_fn_1676, E3792)});
	Do(F_setUi, {V(A.dialogue_), id_, Obj({{A.sel_, NewArr()}, {A.edge_, Null}})});
	return FVal();
}

/* line 4800 */
static FVal F_fn_1679(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6;
	const FVal& d_ = C[0];
	FVal map_ = NewObj();
	for (FIter Q1(P0->V[0]); Q1.Next();)
	{
		FVal i_ = Q1.Value;
		FVal n_ = Do(F_clone, {GetAt(Get(d_, A.nodes_), i_)});
		FVal nid_ = Do(F_newNodeId, {d_, Get(n_, A.kind_)});
		Put(map_, i_, nid_);
		Put(n_, A.id_, nid_);
		(T1 = n_, T2 = Get(T1, A.x_), Put(T1, A.x_, Add(T2, FVal(40.))));
		(T3 = n_, T4 = Get(T3, A.y_), Put(T3, A.y_, Add(T4, FVal(60.))));
		Put(Get(d_, A.nodes_), nid_, n_);
		FVal old_ = Get(n_, A.texts_);
		if (Truthy(old_))
		{
			Put(n_, A.texts_, NewArr());
			for (FIter Q2(old_); Q2.Next();)
			{
				FVal t_ = Q2.Value;
				{
					(T5 = Get(n_, A.texts_), Send(T5, A.push_, {FObjB().Spread(t_).Set(A.id_, Do(F_freePart, {V(A.text_), nid_, d_})).End()}));
				}
			}
		}
	}
	for (FIter Q3(FArrB().Spread(Get(d_, A.edges_)).End()); Q3.Next();)
	{
		FVal e_ = Q3.Value;
		{
			if ((Truthy(GetAt(map_, Get(e_, A.from_))) && Truthy(GetAt(map_, Get(e_, A.to_)))))
			{
				(T6 = Get(d_, A.edges_), Send(T6, A.push_, {FObjB().Spread(Do(F_clone, {e_})).Set(A.id_, Do(F_newEdgeId, {d_})).Set(A.from_, GetAt(map_, Get(e_, A.from_))).Set(A.to_, GetAt(map_, Get(e_, A.to_))).End()}));
			}
		}
	}
	(P0->V[1] = Values(map_));
	return FVal();
}

/* copyNodes, line 4800 */
FVal F_copyNodes(const FCall& C)
{
	FEnvPtr E3799 = NewEnv(nullptr, 2);
	const FVal& id_ = C[0];
	E3799->V[0] = C[1];
	E3799->V[1] = NewArr();
	Do(F_change, {V(A.dialogue_), id_, (Add(V(K[1217]), Do(F_plural, {FVal(LenN(E3799->V[0])), V(A.node_)}))), Fn(F_fn_1679, E3799)});
	Do(F_setUi, {V(A.dialogue_), id_, Obj({{A.sel_, E3799->V[1]}})});
	return FVal();
}

/* line 4804 */
static FVal F_fn_1681(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((Same(Get(e_, A.from_), P0->V[0])));
}

/* walk, line 4804 */
static FVal F_walk_10(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3808 = NewEnv(P0, 1);
	E3808->V[0] = C[0];
	const FVal& k_ = C[1];
	const FVal& seen_ = C[2];
	if ((Truthy(Send(seen_, A.has_, {E3808->V[0]})) || !Truthy(GetAt(Get(P0->V[0], A.nodes_), E3808->V[0]))))
	{
		return FVal();
	}
	if ((Ge((T1 = GetAt(P0->V[1], E3808->V[0]), IsNil(T1) ? FVal((-1.)) : T1), k_)))
	{
		return FVal();
	}
	Put(P0->V[1], E3808->V[0], k_);
	FVal s_ = Send(NewSet(seen_), A.add_, {E3808->V[0]});
	for (FIter Q1(Send(Get(P0->V[0], A.edges_), A.filter_, {Fn(F_fn_1681, E3808)})); Q1.Next();)
	{
		FVal e_ = Q1.Value;
		{
			Call(P0->V[2], {Get(e_, A.to_), (Add(k_, FVal(1.))), s_});
		}
	}
	return FVal();
}

/* line 4805 */
static FVal F_fn_1682(const FCall& C)
{
	const FVal& n_ = C[0];
	return FVal(Is(Get(n_, A.kind_), A.start_));
}

/* line 4805 */
static FVal F_fn_1683(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return Call(P0->V[2], {Get(n_, A.id_), FVal(0.), NewSet(FVal())});
}

/* line 4805 */
static FVal F_fn_1684(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	if (IsUndef(GetAt(P0->V[1], Get(n_, A.id_))))
	{
		Call(P0->V[2], {Get(n_, A.id_), FVal(0.), NewSet(FVal())});
	}
	return FVal();
}

/* line 4807 */
static FVal F_fn_1686(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& e_ = C[0];
	return FVal(((Same(Get(e_, A.to_), Get(P0->V[0], A.id_))) && (Lt(GetAt(P2->V[1], Get(e_, A.from_)), P1->V[0]))));
}

/* line 4807 */
static FVal F_fn_1687(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	const FVal& e_ = C[0];
	return (Add((Add(Get(GetAt(Get(P2->V[0], A.nodes_), Get(e_, A.from_)), A.y_), FVal((Num((T1 = Get(e_, A.sort_), Truthy(T1) ? T1 : FVal(0.))) * 10.)))), FVal((Is(Get(e_, A.way_), A.refused_) ? 60. : 0.))));
}

/* at, line 4807 */
static FVal F_at_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3816 = NewEnv(P0, 1);
	E3816->V[0] = C[0];
	FVal p_ = Send(Get(P1->V[0], A.edges_), A.filter_, {Fn(F_fn_1686, E3816)});
	return (Truthy(LenN(p_)) ? FVal(JsMinOf(FArrB().Spread(Send(p_, A.map_, {Fn(F_fn_1687, E3816)})).List())) : Get(E3816->V[0], A.y_));
}

/* line 4807 */
static FVal F_fn_1688(const FCall& C)
{
	FEnv* const P0 = C.Env;
	double D1 = 0;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((D1 = Num(Call(P0->V[1], {a_})), D1 - Num(Call(P0->V[1], {b_}))));
}

/* line 4807 */
static FVal F_fn_1689(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2;
	const FVal& n_ = C[0];
	return (T2 = (T1 = GetAt(P2->V[0], Get(n_, A.id_)), IsNil(T1) ? FVal() : Get(T1, A.w_)), Truthy(T2) ? T2 : FVal(180.));
}

/* line 4807 */
static FVal F_fn_1685(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	FEnvPtr E3815 = NewEnv(P0, 2);
	const FVal& c_ = C[0];
	E3815->V[0] = C[1];
	if (!Truthy(c_))
	{
		return FVal();
	}
	E3815->V[1] = Fn(F_at_5, E3815);
	Send(c_, A.sort_, {Fn(F_fn_1688, E3815)});
	FVal y_ = FVal(24.);
	for (FIter Q1(c_); Q1.Next();)
	{
		FVal n_ = Q1.Value;
		FVal h_ = (T2 = (T1 = GetAt(P1->V[0], Get(n_, A.id_)), IsNil(T1) ? FVal() : Get(T1, A.h_)), Truthy(T2) ? T2 : FVal(60.));
		Put(n_, A.y_, FVal(JsMax({Num(y_), (JsRound(((Num(Call(E3815->V[1], {n_})) - 10.) / 8.)) * 8.)})));
		(y_ = (Add((Add(Get(n_, A.y_), h_)), FVal(26.))));
		Put(n_, A.x_, P0->V[3]);
	}
	(P0->V[3] = (T3 = P0->V[3], Add(T3, FVal((JsMaxOf(FArrB().Spread(Send(c_, A.map_, {Fn(F_fn_1689, E3815)})).List()) + 88.)))));
	return FVal();
}

/* line 4803 */
static FVal F_fn_1680(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	FEnvPtr E3807 = NewEnv(P0, 4);
	E3807->V[0] = C[0];
	E3807->V[1] = NewObj();
	FVal list_ = Values(Get(E3807->V[0], A.nodes_));
	E3807->V[2] = Fn(F_walk_10, E3807);
	Send(Send(list_, A.filter_, {Fn(F_fn_1682, E3807)}), A.forEach_, {Fn(F_fn_1683, E3807)});
	Send(list_, A.forEach_, {Fn(F_fn_1684, E3807)});
	FVal cols_ = NewArr();
	for (FIter Q1(list_); Q1.Next();)
	{
		FVal n_ = Q1.Value;
		{
			Send((T1 = cols_, T2 = GetAt(E3807->V[1], Get(n_, A.id_)), T3 = Get(T1, T2), Truthy(T3) ? T3 : Put(T1, T2, NewArr())), A.push_, {n_});
		}
	}
	E3807->V[3] = FVal(24.);
	Send(cols_, A.forEach_, {Fn(F_fn_1685, E3807)});
	return FVal();
}

/* arrange, line 4802 */
FVal F_arrange(const FCall& C)
{
	FEnvPtr E3806 = NewEnv(nullptr, 1);
	const FVal& id_ = C[0];
	E3806->V[0] = C[1];
	Do(F_change, {V(A.dialogue_), id_, V(K[4111]), Fn(F_fn_1680, E3806)});
	return FVal();
}

/* line 4811 */
static FVal F_fn_1691(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.slot_), P0->V[0])));
}

/* line 4811 */
static FVal F_fn_1690(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	const FVal& D_ = C[0];
	FVal m_ = GetAt(Get(D_, A.nodes_), Get(P1->V[1], A.id_));
	FVal t_ = Send((T1 = m_, T2 = Get(T1, A.texts_), Truthy(T2) ? T2 : Put(T1, A.texts_, NewArr())), A.find_, {Fn(F_fn_1691, P0)});
	if (!Truthy(t_))
	{
		(T3 = Get(m_, A.texts_), Send(T3, A.push_, {(t_ = Obj({{A.id_, Do(F_freePart, {V(A.text_), Get(P1->V[1], A.id_), D_})}, {A.slot_, P0->V[0]}, {A.text_, V(K[5])}}))}));
	}
	Put(t_, A.text_, P0->V[1]);
	return FVal();
}

/* set, line 4811 */
static FVal F_set_12(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3824 = NewEnv(P0, 2);
	E3824->V[0] = C[0];
	E3824->V[1] = C[1];
	return Do(F_change, {V(A.dialogue_), Get(P0->V[0], A.id_), (Add(V(K[4112]), (Is(E3824->V[0], A.button_) ? V(K[4113]) : V(K[4114])))), Fn(F_fn_1690, E3824), (Add((Add(Get(P0->V[0], A.id_), Get(P0->V[1], A.id_))), E3824->V[0]))});
}

/* line 4812 */
static FVal F_fn_1692(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	Call(P1->V[4], {P0->V[0], Get(Get(e_, A.target_), A.value_)});
	Put(Get(Get(e_, A.target_), A.style_), A.height_, V(A.auto_));
	Put(Get(Get(e_, A.target_), A.style_), A.height_, (Add(Get(Get(e_, A.target_), A.scrollHeight_), V(A.px_))));
	return FVal();
}

/* line 4812 */
static FVal F_fn_1694(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	Put(Get(P0->V[0], A.style_), A.height_, V(A.auto_));
	Put(Get(P0->V[0], A.style_), A.height_, (Add(Get(P0->V[0], A.scrollHeight_), V(A.px_))));
	(T1 = P2->V[3], IsNil(T1) ? FVal() : Call(T1, {}));
	return FVal();
}

/* line 4812 */
static FVal F_fn_1693(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3829 = NewEnv(P0, 1);
	E3829->V[0] = C[0];
	if (Truthy(E3829->V[0]))
	{
		Call(W.requestAnimationFrame_, {Fn(F_fn_1694, E3829)});
	}
	return FVal();
}

/* line 4812 */
static FVal F_fn_1695(const FCall& C)
{
	const FVal& e_ = C[0];
	if (Is(Get(e_, A.key_), A.Escape_))
	{
		Send(Send(Get(e_, A.target_), A.closest_, {V(K[4117])}), A.focus_, {});
	}
	Send(e_, A.stopPropagation_, {});
	return FVal();
}

/* text, line 4812 */
static FVal F_text_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E3827 = NewEnv(P0, 1);
	E3827->V[0] = C[0];
	const FVal& ph_ = C[1];
	FVal t_ = Do(F_mainText, {P0->V[1], E3827->V[0]});
	return (Truthy(P0->V[2]) ? Do(F_html, {Tpl(699), ph_, ph_, (T2 = (T1 = t_, IsNil(T1) ? FVal() : Get(T1, A.text_)), Truthy(T2) ? T2 : V(K[5])), Fn(F_fn_1692, E3827), Fn(F_fn_1693, E3827), Fn(F_fn_1695, E3827)}) : Do(F_html, {Tpl(700), Do(F_cx, {V(A.ntext_), (!Truthy((T3 = t_, IsNil(T3) ? FVal() : Get(T3, A.text_))) ? V(A.dimmer_) : FVal(false))}), (T5 = (T4 = t_, IsNil(T4) ? FVal() : Get(T4, A.text_)), Truthy(T5) ? T5 : ph_)}));
}

/* line 4813 */
static FVal F_fn_1696(const FCall& C)
{
	const FVal& t_ = C[0];
	return FVal(Is(Get(t_, A.slot_), A.line_));
}

/* line 4817 */
static FVal F_fn_1697(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((Same(Get(e_, A.from_), Get(P0->V[1], A.id_))));
}

/* NodeCard, line 4810 */
FVal F_NodeCard(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	FEnvPtr E3823 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E3823->V[0] = Get(Q1, A.d_);
	E3823->V[1] = Get(Q1, A.n_);
	E3823->V[2] = Get(Q1, A.sel_);
	FVal live_ = Get(Q1, A.live_);
	FVal here_ = Get(Q1, A.here_);
	FVal order_ = Get(Q1, A.order_);
	FVal issue_ = Get(Q1, A.issue_);
	E3823->V[3] = Get(Q1, A.again_);
	FVal gate_ = Get(Q1, A.gate_);
	FVal k_ = GetAt(P->NODE_, Get(E3823->V[1], A.kind_));
	FVal sp_ = Do(F_speakerOf, {E3823->V[0], Get(E3823->V[1], A.speaker_)});
	E3823->V[4] = Fn(F_set_12, E3823);
	FVal warn_ = (Truthy(issue_) ? Do(F_html, {Tpl(698), Do(F_cx, {V(A.nwarn_), Get(issue_, A.level_)}), Get(issue_, A.msg_)}) : issue_);
	FVal text_ = Fn(F_text_2, E3823);
	FVal cls_ = Do(F_cx, {V(A.tnode_), (Add(V(K[4118]), Get(E3823->V[1], A.kind_))), (Truthy(E3823->V[2]) ? V(A.sel_) : E3823->V[2]), (Truthy(live_) ? V(A.walked_) : live_), (Truthy(here_) ? V(A.here_) : here_)});
	FVal port_ = Do(F_html, {Tpl(701)});
	FVal out_ = Do(F_html, {Tpl(702)});
	double extra_ = LenN(Send((T1 = Get(E3823->V[1], A.texts_), Truthy(T1) ? T1 : NewArr()), A.filter_, {Fn(F_fn_1696, E3823)}));
	if ((Is(Get(E3823->V[1], A.kind_), A.start_) || Is(Get(E3823->V[1], A.kind_), A.end_)))
	{
		return Do(F_html, {Tpl(703), cls_, Obj({{K[235], Get(k_, A.tone_)}}), (Is(Get(E3823->V[1], A.kind_), A.end_) ? port_ : FVal(false)), Do(F_icon, {Get(k_, A.icon_), V(A.s_)}), (Is(Get(E3823->V[1], A.kind_), A.end_) ? (Truthy(Get(E3823->V[1], A.outcome_)) ? Do(F_title, {Get(E3823->V[1], A.outcome_)}) : V(A.Back_)) : V(A.Start_)), (Is(Get(E3823->V[1], A.kind_), A.start_) ? out_ : FVal(false)), warn_});
	}
	if (Is(Get(E3823->V[1], A.kind_), A.line_))
	{
		return Do(F_html, {Tpl(704), cls_, Obj({{K[235], Get(k_, A.tone_)}}), port_, P->Face_, Get(sp_, A.face_), FVal(24.), Get(sp_, A.name_), ((Is(Get(E3823->V[1], A.picks_), A.random_) || Is(Get(E3823->V[1], A.picks_), A.shuffle_)) ? Do(F_icon, {V(A.dice_), V(A.s_)}) : Null), ((extra_ > 1.) ? Do(F_html, {Tpl(705), Do(F_plural, {FVal(extra_), V(A.version_)}), FVal(extra_)}) : Null), (Truthy(Get(E3823->V[1], A.seconds_)) ? Do(F_html, {Tpl(706), Do(F_fmt, {Get(E3823->V[1], A.seconds_)})}) : Null), (Truthy(Get(E3823->V[1], A.used_as_)) ? Do(F_html, {Tpl(707), Do(F_words, {Get(E3823->V[1], A.used_as_)})}) : Null), Call(text_, {V(A.line_), V(K[4126])}), out_, warn_});
	}
	if (Is(Get(E3823->V[1], A.kind_), A.option_))
	{
		return Do(F_html, {Tpl(708), cls_, Obj({{K[235], Get(k_, A.tone_)}}), port_, (!IsNil(order_) ? Do(F_html, {Tpl(709), (Add(order_, FVal(1.)))}) : FVal(false)), Call(text_, {V(A.button_), V(K[4128])}), (T2 = Do(F_mainText, {E3823->V[1], V(A.locked_)}), Truthy(T2) ? Do(F_html, {Tpl(710), Do(F_icon, {V(A.lock_), V(A.s_)}), Get(Do(F_mainText, {E3823->V[1], V(A.locked_)}), A.text_)}) : T2), (Truthy(gate_) ? Do(F_html, {Tpl(711), Do(F_lamp, {Get(gate_, A.t_)}), Get(gate_, A.text_)}) : gate_), out_, warn_});
	}
	FVal body_ = (Is(Get(E3823->V[1], A.kind_), A.roll_) ? Do(F_html, {Tpl(712), (T4 = (T3 = Get(E3823->V[1], A.roll_), IsNil(T3) ? FVal() : Get(T3, A.die_)), Truthy(T4) ? T4 : FVal(20.)), (Truthy((T5 = Get(E3823->V[1], A.roll_), IsNil(T5) ? FVal() : Get(T5, A.attribute_))) ? Do(F_html, {Tpl(713), (T6 = Do(F_rec, {V(A.attribute_), Get(Get(E3823->V[1], A.roll_), A.attribute_)}), IsNil(T6) ? FVal() : Get(T6, A.title_))}) : V(K[5])), (T7 = Get(E3823->V[1], A.roll_), IsNil(T7) ? FVal() : Get(T7, A.against_))}) : (Is(Get(E3823->V[1], A.kind_), A.step_) ? Do(F_html, {Tpl(714), P->RewardChips_, Get(E3823->V[1], A.actions_)}) : (Is(Get(E3823->V[1], A.kind_), A.call_) ? Do(F_html, {Tpl(715), (T9 = (T8 = Do(F_rec, {V(A.dialogue_), Get(E3823->V[1], A.next_dialogue_)}), IsNil(T8) ? FVal() : Get(T8, A.title_)), Truthy(T9) ? T9 : V(K[4137]))}) : Do(F_html, {Tpl(716), Do(F_plural, {FVal(LenN(Send(Get(E3823->V[0], A.edges_), A.filter_, {Fn(F_fn_1697, E3823)}))), V(A.route_)})}))));
	return Do(F_html, {Tpl(717), cls_, Obj({{K[235], Get(k_, A.tone_)}}), port_, Do(F_icon, {Get(k_, A.icon_), V(A.s_)}), Get(k_, A.label_), body_, out_, ((Is(Get(E3823->V[1], A.kind_), A.roll_) || Is(Get(E3823->V[1], A.kind_), A.step_)) ? Do(F_html, {Tpl(718), (Is(Get(E3823->V[1], A.kind_), A.roll_) ? V(K[4143]) : V(K[4144]))}) : FVal(false)), warn_});
}

/* line 4821 */
static FVal F_fn_1698(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return Send(p_, A.startsWith_, {(Add(P0->V[0], V(K[27])))});
}

/* line 4821 */
static FVal F_fn_1699(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return Send(p_, A.slice_, {FVal((LenN(P0->V[0]) + 1.))});
}

/* line 4821 */
static FVal F_fn_1700(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FVal m_ = NewObj();
	for (FIter Q1(Do(F_problemsOf, {V(A.dialogue_), P0->V[0]})); Q1.Next();)
	{
		FVal p_ = Q1.Value;
		FVal n_ = (T1 = Send(Rx(64), A.exec_, {Get(p_, A.path_)}), IsNil(T1) ? FVal() : GetAt(T1, FVal(1.)));
		if ((Truthy(n_) && !Truthy(GetAt(m_, n_))))
		{
			Put(m_, n_, p_);
		}
	}
	return m_;
}

/* line 4822 */
static FVal F_fn_1701(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FVal(Is((T1 = GetAt(Get(P0->V[1], A.nodes_), Get(e_, A.to_)), IsNil(T1) ? FVal() : Get(T1, A.kind_)), A.option_));
}

/* line 4822 */
static FVal F_fn_1702(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	(T1 = P0->V[8], T2 = Get(e_, A.to_), T3 = Get(T1, T2), IsNil(T3) ? Put(T1, T2, i_) : T3);
	return FVal();
}

/* line 4823 */
static FVal F_fn_1703(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	if ((Truthy(P0->V[6]) && Truthy(Get(P0->V[2], A.follow_))))
	{
		(T1 = GetAt(P->BOARDS_, (Add(V(K[4145]), P0->V[0]))), IsNil(T1) ? FVal() : (!CanSend(T1, A.reveal_) ? FVal() : Send(T1, A.reveal_, {P0->V[6]})));
	}
	return FVal();
}

/* line 4825 */
static FVal F_fn_1704(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return Obj({{A.id_, Get(n_, A.id_)}, {A.x_, Get(n_, A.x_)}, {A.y_, Get(n_, A.y_)}, {A.w_, GetAt(Obj({{A.line_, FVal(236.)}, {A.option_, FVal(216.)}, {A.roll_, FVal(172.)}, {A.step_, FVal(190.)}, {A.call_, FVal(172.)}, {A.check_, FVal(160.)}}), Get(n_, A.kind_))}, {A.tone_, Get(GetAt(P->NODE_, Get(n_, A.kind_)), A.tone_)}, {A.sel_, Send(Get(P0->V[2], A.sel_), A.includes_, {Get(n_, A.id_)})}, {A.el_, Do(F_html, {Tpl(719), P->NodeCard_, P0->V[1], n_, FVal(((LenN(Get(P0->V[2], A.sel_)) == 1.) && (Same(GetAt(Get(P0->V[2], A.sel_), 0.), Get(n_, A.id_))))), Send(P0->V[5], A.has_, {Get(n_, A.id_)}), FVal((Same(P0->V[6], Get(n_, A.id_)))), GetAt(P0->V[8], Get(n_, A.id_)), GetAt(P0->V[7], Get(n_, A.id_)), GetAt(P0->V[9], Get(n_, A.id_))})}});
}

/* line 4826 */
static FVal F_fn_1706(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return FVal(((Same(p_, (Add((Add(P1->V[0], V(K[27]))), Get(P0->V[0], A.from_))))) && (Same(GetAt(Get(P1->V[3], A.path_), (Add(i_, FVal(1.)))), (Add((Add(P1->V[0], V(K[27]))), Get(P0->V[0], A.to_)))))));
}

/* line 4826 */
static FVal F_fn_1707(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.dialogue_), P1->V[0], Obj({{A.edge_, Get(P0->V[0], A.id_)}, {A.sel_, NewArr()}})});
}

/* line 4826 */
static FVal F_fn_1705(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	FEnvPtr E3846 = NewEnv(P0, 1);
	E3846->V[0] = C[0];
	FVal way_ = (T1 = Get(E3846->V[0], A.way_), Truthy(T1) ? T1 : V(A.next_));
	FVal t_ = GetAt(Get(P0->V[1], A.nodes_), Get(E3846->V[0], A.to_));
	FVal f_ = GetAt(Get(P0->V[1], A.nodes_), Get(E3846->V[0], A.from_));
	FVal sibs_ = Do(F_edgesFrom, {P0->V[1], Get(E3846->V[0], A.from_), way_});
	FVal j_ = (Truthy(Get(E3846->V[0], A.only_when_)) ? Get(Do(F_judge, {Get(E3846->V[0], A.only_when_), P0->V[4]}), A.t_) : Null);
	FVal on_ = (T3 = (T2 = Send(P0->V[5], A.has_, {Get(E3846->V[0], A.from_)}), Truthy(T2) ? Send(P0->V[5], A.has_, {Get(E3846->V[0], A.to_)}) : T2), Truthy(T3) ? Send((T5 = (T4 = P0->V[3], IsNil(T4) ? FVal() : Get(T4, A.path_)), Truthy(T5) ? T5 : NewArr()), A.some_, {Fn(F_fn_1706, E3846)}) : T3);
	FVal many_ = FVal((Is((T6 = f_, IsNil(T6) ? FVal() : Get(T6, A.kind_)), A.check_) && (LenN(sibs_) > 1.)));
	return Obj({{A.id_, Get(E3846->V[0], A.id_)}, {A.a_, Get(E3846->V[0], A.from_)}, {A.b_, Get(E3846->V[0], A.to_)}, {A.ap_, (Is(way_, A.refused_) ? V(K[4153]) : V(A.out_))}, {A.bp_, V(A.in_)}, {A.sel_, FVal((Same(Get(P0->V[2], A.edge_), Get(E3846->V[0], A.id_))))}, {A.tone_, (Is(way_, A.refused_) ? V(K[4154]) : (Is(way_, A.interrupt_) ? V(K[2004]) : FVal()))}, {A.cls_, Do(F_cx, {(Truthy(on_) ? V(A.live_) : on_), (Is(way_, A.interrupt_) ? V(A.dash_) : FVal(false))})}, {A.at_, FVal((Is((T7 = t_, IsNil(T7) ? FVal() : Get(T7, A.kind_)), A.option_) ? 0.62 : 0.5))}, {A.label_, (((Truthy(Get(E3846->V[0], A.only_when_)) && !Is((T8 = t_, IsNil(T8) ? FVal() : Get(T8, A.kind_)), A.option_)) || Truthy(many_)) ? Do(F_html, {Tpl(720), Do(F_cx, {V(A.econd_), ((Same(Get(P0->V[2], A.edge_), Get(E3846->V[0], A.id_))) ? V(A.on_) : FVal(false))}), Fn(F_fn_1707, E3846), (Truthy(many_) ? Do(F_html, {Tpl(721), (Add(Send(sibs_, A.indexOf_, {E3846->V[0]}), FVal(1.)))}) : many_), (Truthy(Get(E3846->V[0], A.only_when_)) ? Do(F_lamp, {j_}) : Null), (Truthy(Get(E3846->V[0], A.only_when_)) ? Send(Do(F_condText, {Get(E3846->V[0], A.only_when_)}), A.replace_, {Rx(65), V(K[5])}) : V(A.otherwise_))}) : Null)}});
}

/* line 4828 */
static FVal F_fn_1709(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& i_ = C[0];
	return GetAt(Get(P0->V[1], A.nodes_), i_);
}

/* line 4828 */
static FVal F_fn_1710(const FCall& C)
{
	const FVal& n_ = C[0];
	return Get(n_, A.x_);
}

/* line 4828 */
static FVal F_fn_1711(const FCall& C)
{
	const FVal& n_ = C[0];
	return Get(n_, A.y_);
}

/* line 4828 */
static FVal F_fn_1712(const FCall& C)
{
	const FVal& n_ = C[0];
	return (Add(Get(n_, A.x_), FVal(236.)));
}

/* line 4828 */
static FVal F_fn_1713(const FCall& C)
{
	const FVal& n_ = C[0];
	return (Add(Get(n_, A.y_), FVal(96.)));
}

/* line 4828 */
static FVal F_fn_1708(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& f_ = C[0];
	FVal list_ = Send(Send(Get(f_, A.nodes_), A.map_, {Fn(F_fn_1709, P0)}), A.filter_, {W.Boolean_});
	if (!Truthy(LenN(list_)))
	{
		return Null;
	}
	double x0_ = (JsMinOf(FArrB().Spread(Send(list_, A.map_, {Fn(F_fn_1710, P0)})).List()) - 18.);
	double y0_ = (JsMinOf(FArrB().Spread(Send(list_, A.map_, {Fn(F_fn_1711, P0)})).List()) - 34.);
	double x1_ = (JsMaxOf(FArrB().Spread(Send(list_, A.map_, {Fn(F_fn_1712, P0)})).List()) + 18.);
	double y1_ = (JsMaxOf(FArrB().Spread(Send(list_, A.map_, {Fn(F_fn_1713, P0)})).List()) + 14.);
	return Obj({{A.id_, Get(f_, A.id_)}, {A.title_, Get(f_, A.title_)}, {A.x_, FVal(x0_)}, {A.y_, FVal(y0_)}, {A.w_, FVal((x1_ - x0_))}, {A.h_, FVal((y1_ - y0_))}});
}

/* line 4829 */
static FVal F_fn_1714(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	(P0->V[4] = Get(Do(F_makeNode, {d_, P0->V[0], Get(P0->V[1], A.x_), Get(P0->V[1], A.y_)}), A.id_));
	if (Truthy(P0->V[2]))
	{
		Do(F_link, {d_, P0->V[2], P0->V[4], P0->V[3]});
	}
	return FVal();
}

/* line 4829 */
static FVal F_fn_1715(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	return (T1 = Send(W.document_, A.querySelector_, {Cat({V(K[4159]), P0->V[4], V(K[4160])})}), IsNil(T1) ? FVal() : Send(T1, A.focus_, {}));
}

/* add, line 4829 */
static FVal F_add_23(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3856 = NewEnv(P0, 5);
	E3856->V[0] = C[0];
	E3856->V[1] = C[1];
	E3856->V[2] = C[2];
	E3856->V[3] = C[3];
	E3856->V[4] = FVal();
	Do(F_change, {V(A.dialogue_), P0->V[0], (Add(V(K[1458]), Send(Get(GetAt(P->NODE_, E3856->V[0]), A.label_), A.toLowerCase_, {}))), Fn(F_fn_1714, E3856)});
	Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.sel_, Arr({E3856->V[4]})}, {A.edge_, Null}})});
	Call(W.setTimeout_, {Fn(F_fn_1715, E3856), FVal(60.)});
	return FVal();
}

/* line 4830 */
static FVal F_fn_1716(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	return FVal((!Is(k_, A.start_) || !Truthy(P0->V[1])));
}

/* act, line 4830 */
static FVal F_act_108(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[10], {P0->V[0], P1->V[0], P1->V[1], P1->V[2]});
}

/* line 4830 */
static FVal F_fn_1717(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3861 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E3861->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Obj({{A.label_, Get(t_, A.label_)}, {A.sub_, Get(t_, A.sub_)}, {A.icon_, Get(t_, A.icon_)}, {A.act_, Fn(F_act_108, E3861)}});
}

/* kinds, line 4830 */
static FVal F_kinds_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3859 = NewEnv(P0, 3);
	E3859->V[0] = C[0];
	E3859->V[1] = C[1];
	E3859->V[2] = C[2];
	return Send(Send(Entries(P->NODE_), A.filter_, {Fn(F_fn_1716, E3859)}), A.map_, {Fn(F_fn_1717, E3859)});
}

/* play, line 4831 */
static FVal F_play_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& from_ = C[0];
	Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.s_, Do(F_talkStart, {Get(P->S_, A.world_), P0->V[0], Get(Get(P->S_, A.world_), A.who_), from_})}, {A.hist_, NewArr()}})});
	Do(F_openDock, {V(A.play_)});
	return FVal();
}

/* line 4832 */
static FVal F_fn_1718(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	return Do(F_link, {d_, P0->V[0], P0->V[1], P0->V[2]});
}

/* conn, line 4832 */
static FVal F_conn_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3864 = NewEnv(P0, 3);
	E3864->V[0] = C[0];
	const FVal& port_ = C[1];
	E3864->V[1] = C[2];
	const FVal& p_ = C[3];
	const FVal& scr_ = C[4];
	E3864->V[2] = (Is(port_, K[4153]) ? V(A.refused_) : V(A.next_));
	FVal n_ = GetAt(Get(P0->V[1], A.nodes_), E3864->V[0]);
	if (Truthy(E3864->V[1]))
	{
		if (Is(Get(GetAt(Get(P0->V[1], A.nodes_), E3864->V[1]), A.kind_), A.start_))
		{
			return Do(F_toast, {V(K[4161]), V(A.bad_)});
		}
		Do(F_change, {V(A.dialogue_), P0->V[0], V(A.Connect_), Fn(F_fn_1718, E3864)});
	}
	else
	{
		Do(F_menu, {scr_, Call(P0->V[11], {(Truthy(p_) ? p_ : Obj({{A.x_, (Add(Get(n_, A.x_), FVal(330.)))}, {A.y_, (T1 = Get(n_, A.y_), Add(T1, FVal((LenN(Do(F_edgesFrom, {P0->V[1], E3864->V[0]})) * 90.))))}})), E3864->V[0], E3864->V[2]}), Obj({{A.width_, FVal(250.)}})});
	}
	return FVal();
}

/* act, line 4833 */
static FVal F_act_109(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[12], {P0->V[0]});
}

/* act, line 4833 */
static FVal F_act_110(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_copyNodes, {P1->V[0], P0->V[1]});
}

/* line 4833 */
static FVal F_fn_1719(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& d_ = C[0];
	(T3 = (T1 = Get(d_, A.desk_), T2 = Get(T1, A.frames_), Truthy(T2) ? T2 : Put(T1, A.frames_, NewArr())), Send(T3, A.push_, {Obj({{A.id_, (Add(V(A.f_), FVal(DateNow())))}, {A.title_, V(A.Frame_)}, {A.nodes_, P0->V[1]}})}));
	return FVal();
}

/* act, line 4833 */
static FVal F_act_111(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_change, {V(A.dialogue_), P1->V[0], V(K[4164]), Fn(F_fn_1719, P0)});
}

/* act, line 4833 */
static FVal F_act_112(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_dropNodes, {P1->V[0], P0->V[1]});
}

/* ctx, line 4833 */
static FVal F_ctx_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3867 = NewEnv(P0, 2);
	const FVal& p_ = C[0];
	E3867->V[0] = C[1];
	const FVal& scr_ = C[2];
	if ((Truthy(E3867->V[0]) && !Truthy(Send(Get(P0->V[2], A.sel_), A.includes_, {E3867->V[0]}))))
	{
		Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.sel_, Arr({E3867->V[0]})}, {A.edge_, Null}})});
	}
	E3867->V[1] = (Truthy(E3867->V[0]) ? (Truthy(Send(Get(P0->V[2], A.sel_), A.includes_, {E3867->V[0]})) ? Get(P0->V[2], A.sel_) : Arr({E3867->V[0]})) : NewArr());
	Do(F_menu, {scr_, (Truthy(E3867->V[0]) ? Arr({Obj({{A.label_, V(K[4162])}, {A.icon_, V(A.play_)}, {A.act_, Fn(F_act_109, E3867)}}), Obj({{A.label_, V(A.Duplicate_)}, {A.icon_, V(A.copy_)}, {A.key_, V(K[2403])}, {A.act_, Fn(F_act_110, E3867)}}), Obj({{A.label_, (Add(V(K[4163]), ((LenN(E3867->V[1]) > 1.) ? V(A.these_) : V(A.it_))))}, {A.icon_, V(A.fit_)}, {A.act_, Fn(F_act_111, E3867)}}), V(K[190]), Obj({{A.label_, V(A.Remove_)}, {A.icon_, V(A.trash_)}, {A.danger_, FVal(true)}, {A.key_, V(A.Del_)}, {A.act_, Fn(F_act_112, E3867)}})}) : FArrB().Add(Obj({{A.cap_, V(A.Add_)}})).Spread(Call(P0->V[11], {p_})).End()), Obj({{A.width_, FVal(250.)}})});
	return FVal();
}

/* line 4834 */
static FVal F_fn_1720(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& sel_ = C[0];
	return Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.sel_, sel_}, {A.edge_, Null}})});
}

/* line 4834 */
static FVal F_fn_1722(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	for (FIter Q1(P0->V[0]); Q1.Next();)
	{
		FVal m_ = Q1.Value;
		Put(GetAt(Get(d_, A.nodes_), Get(m_, A.id_)), A.x_, Get(m_, A.x_));
		Put(GetAt(Get(d_, A.nodes_), Get(m_, A.id_)), A.y_, Get(m_, A.y_));
	}
	return FVal();
}

/* line 4834 */
static FVal F_fn_1723(const FCall& C)
{
	const FVal& m_ = C[0];
	return Get(m_, A.id_);
}

/* line 4834 */
static FVal F_fn_1721(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3874 = NewEnv(P0, 1);
	E3874->V[0] = C[0];
	return Do(F_change, {V(A.dialogue_), P0->V[0], (Add(V(K[2753]), ((LenN(E3874->V[0]) > 1.) ? Do(F_plural, {FVal(LenN(E3874->V[0])), V(A.node_)}) : V(K[4180])))), Fn(F_fn_1722, E3874), (T1 = (Add(P0->V[0], V(A.mv_))), Add(T1, Send(Send(E3874->V[0], A.map_, {Fn(F_fn_1723, E3874)}), A.join_, {})))});
}

/* line 4834 */
static FVal F_fn_1724(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	return Do(F_setUi, {V(A.dialogue_), P0->V[0], (Truthy(Send(w_, A.startsWith_, {V(K[4155])})) ? Obj({{A.sel_, Arr({Send(w_, A.slice_, {FVal(5.)})})}, {A.edge_, Null}}) : Obj({{A.edge_, w_}, {A.sel_, NewArr()}}))});
}

/* line 4834 */
static FVal F_fn_1725(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& nid_ = C[0];
	FVal n_ = GetAt(Get(P0->V[1], A.nodes_), nid_);
	if ((Is(Get(n_, A.kind_), A.call_) || Truthy(Get(n_, A.next_dialogue_))))
	{
		Do(F_go, {V(A.dialogue_), Get(n_, A.next_dialogue_)});
	}
	return FVal();
}

/* line 4835 */
static FVal F_fn_1728(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((!Same(Get(q_, A.id_), Get(P0->V[2], A.edge_))));
}

/* line 4835 */
static FVal F_fn_1727(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.edges_, Send(Get(d_, A.edges_), A.filter_, {Fn(F_fn_1728, P0)}));
	return FVal();
}

/* line 4835 */
static FVal F_fn_1726(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	const FVal& sel_ = C[1];
	if ((Is(Get(e_, A.key_), A.Delete_) || Is(Get(e_, A.key_), A.Backspace_)))
	{
		Send(e_, A.preventDefault_, {});
		Send(e_, A.stopPropagation_, {});
		if (Truthy(Get(P0->V[2], A.edge_)))
		{
			Do(F_change, {V(A.dialogue_), P0->V[0], V(K[4181]), Fn(F_fn_1727, P0)});
			Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.edge_, Null}})});
		}
		else
		{
			if (Truthy(LenN(sel_)))
			{
				Do(F_dropNodes, {P0->V[0], sel_});
			}
		}
	}
	if ((((Truthy(Get(e_, A.ctrlKey_)) || Truthy(Get(e_, A.metaKey_))) && Is(Send(Get(e_, A.key_), A.toLowerCase_, {}), A.d_)) && Truthy(LenN(sel_))))
	{
		Send(e_, A.preventDefault_, {});
		Send(e_, A.stopPropagation_, {});
		Do(F_copyNodes, {P0->V[0], sel_});
	}
	if (((Truthy(Get(e_, A.ctrlKey_)) || Truthy(Get(e_, A.metaKey_))) && Is(Send(Get(e_, A.key_), A.toLowerCase_, {}), A.a_)))
	{
		Send(e_, A.preventDefault_, {});
		Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.sel_, Keys(Get(P0->V[1], A.nodes_))}})});
	}
	if (((Is(Get(e_, A.key_), A.Tab_) && (LenN(sel_) == 1.)) && !Truthy(Get(e_, A.shiftKey_))))
	{
		FVal n_ = GetAt(Get(P0->V[1], A.nodes_), GetAt(sel_, 0.));
		if (!Is(Get(n_, A.kind_), A.end_))
		{
			Send(e_, A.preventDefault_, {});
			FVal kids_ = Do(F_edgesFrom, {P0->V[1], Get(n_, A.id_)});
			Call(P0->V[10], {(Is(Get(n_, A.kind_), A.line_) ? ((Truthy(LenN(kids_)) && !Is(Get(GetAt(Get(P0->V[1], A.nodes_), Get(GetAt(kids_, 0.), A.to_)), A.kind_), A.option_)) ? V(A.line_) : V(A.option_)) : V(A.line_)), Obj({{A.x_, (Add(Get(n_, A.x_), FVal(320.)))}, {A.y_, (Add(Get(n_, A.y_), FVal((LenN(kids_) * 96.))))}}), Get(n_, A.id_)});
		}
	}
	if ((Is(Get(e_, A.key_), A.Enter_) && (LenN(sel_) == 1.)))
	{
		Send(e_, A.preventDefault_, {});
		Send(e_, A.stopPropagation_, {});
		(T1 = Send(W.document_, A.querySelector_, {Cat({V(K[4159]), GetAt(sel_, 0.), V(K[4160])})}), IsNil(T1) ? FVal() : Send(T1, A.focus_, {}));
	}
	return FVal();
}

/* line 4836 */
static FVal F_fn_1730(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	FVal V_ = GetAt(P->BOARDS_, (Add(V(K[4145]), P1->V[0])));
	FVal q_ = Send(Send(W.document_, A.querySelector_, {V(K[4117])}), A.getBoundingClientRect_, {});
	FVal last_ = ((LenN(Get(P1->V[2], A.sel_)) == 1.) ? GetAt(Get(P1->V[1], A.nodes_), GetAt(Get(P1->V[2], A.sel_), 0.)) : Null);
	Call(P1->V[10], {P0->V[0], (Truthy(last_) ? Obj({{A.x_, (Add(Get(last_, A.x_), FVal(320.)))}, {A.y_, (T1 = Get(last_, A.y_), Add(T1, FVal((LenN(Do(F_edgesFrom, {P1->V[1], Get(last_, A.id_)})) * 96.))))}}) : Obj({{A.x_, FVal(((((Num(Get(q_, A.width_)) / 2.) - Num(Get(V_, A.x_))) / Num(Get(V_, A.z_))) - 100.))}, {A.y_, FVal(((((Num(Get(q_, A.height_)) / 2.) - Num(Get(V_, A.y_))) / Num(Get(V_, A.z_))) - 30.))}})), (((Truthy(last_) && !Is(Get(last_, A.kind_), A.end_)) && !Is(P0->V[0], A.start_)) ? Get(last_, A.id_) : Null)});
	return FVal();
}

/* line 4836 */
static FVal F_fn_1729(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3891 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E3891->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(725), E3891->V[0], Get(t_, A.sub_), Obj({{K[235], Get(t_, A.tone_)}}), Fn(F_fn_1730, E3891), Do(F_icon, {Get(t_, A.icon_), V(A.s_)}), Get(t_, A.label_)});
}

/* line 4836 */
static FVal F_fn_1731(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(GetAt(P->BOARDS_, (Add(V(K[4145]), P0->V[0]))), A.fit_, {});
}

/* act, line 4836 */
static FVal F_act_113(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal z_ = NewObj();
	for (FIter Q1(Send(W.document_, A.querySelectorAll_, {V(K[4185])})); Q1.Next();)
	{
		FVal el_ = Q1.Value;
		{
			Put(z_, Get(Get(el_, A.dataset_), A.node_), Obj({{A.w_, Get(el_, A.offsetWidth_)}, {A.h_, Get(el_, A.offsetHeight_)}}));
		}
	}
	Do(F_arrange, {P0->V[0], z_});
	Call(W.setTimeout_, {Fn(F_fn_1731, P0), FVal(30.)});
	return FVal();
}

/* act, line 4836 */
static FVal F_act_114(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[12], {});
}

/* TalkGraph, line 4820 */
FVal F_TalkGraph(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10;
	FEnvPtr E3834 = NewEnv(nullptr, 13);
	const FVal Q1 = C[0];
	E3834->V[0] = Get(Q1, A.id_);
	E3834->V[1] = Get(Q1, A.r_);
	E3834->V[2] = Do(F_talkUi, {E3834->V[0]});
	E3834->V[3] = Get(E3834->V[2], A.s_);
	E3834->V[4] = Obj({{A.w_, (T2 = (T1 = E3834->V[3], IsNil(T1) ? FVal() : Get(T1, A.w_)), Truthy(T2) ? T2 : Get(P->S_, A.world_))}, {A.who_, Get(Get(P->S_, A.world_), A.who_)}, {A.rng_, Null}});
	E3834->V[5] = NewSet(Send(Send((T4 = (T3 = E3834->V[3], IsNil(T3) ? FVal() : Get(T3, A.path_)), Truthy(T4) ? T4 : NewArr()), A.filter_, {Fn(F_fn_1698, E3834)}), A.map_, {Fn(F_fn_1699, E3834)}));
	E3834->V[6] = (((Truthy(E3834->V[3]) && !Truthy(Get(E3834->V[3], A.done_))) && (Same(Get(E3834->V[3], A.dialogue_), E3834->V[0]))) ? Get(E3834->V[3], A.node_) : Null);
	E3834->V[7] = Do(F_once, {(Add(V(A.talkp_), E3834->V[0])), Fn(F_fn_1700, E3834)});
	E3834->V[8] = NewObj();
	for (FIter Q2(Values(Get(E3834->V[1], A.nodes_))); Q2.Next();)
	{
		FVal n_ = Q2.Value;
		{
			Send(Send(Do(F_edgesFrom, {E3834->V[1], Get(n_, A.id_)}), A.filter_, {Fn(F_fn_1701, E3834)}), A.forEach_, {Fn(F_fn_1702, E3834)});
		}
	}
	Do(F_useEffect, {Fn(F_fn_1703, E3834), Arr({E3834->V[6]})});
	E3834->V[9] = NewObj();
	for (FIter Q3(Get(E3834->V[1], A.edges_)); Q3.Next();)
	{
		FVal e_ = Q3.Value;
		{
			if ((Truthy(Get(e_, A.only_when_)) && Is((T5 = GetAt(Get(E3834->V[1], A.nodes_), Get(e_, A.to_)), IsNil(T5) ? FVal() : Get(T5, A.kind_)), A.option_)))
			{
				(T6 = E3834->V[9], T7 = Get(e_, A.to_), T8 = Get(T6, T7), IsNil(T8) ? Put(T6, T7, Obj({{A.t_, Get(Do(F_judge, {Get(e_, A.only_when_), E3834->V[4]}), A.t_)}, {A.text_, Send(Do(F_condText, {Get(e_, A.only_when_)}), A.replace_, {Rx(65), V(K[5])})}})) : T8);
			}
		}
	}
	FVal nodes_ = Send(Values(Get(E3834->V[1], A.nodes_)), A.map_, {Fn(F_fn_1704, E3834)});
	FVal wires_ = Send(Get(E3834->V[1], A.edges_), A.map_, {Fn(F_fn_1705, E3834)});
	for (FIter Q4(Values(Get(E3834->V[1], A.nodes_))); Q4.Next();)
	{
		FVal n_ = Q4.Value;
		{
			if ((Truthy(Get(n_, A.late_)) && Truthy(GetAt(Get(E3834->V[1], A.nodes_), Get(n_, A.late_)))))
			{
				Send(wires_, A.push_, {Obj({{A.id_, (Add(V(K[4155]), Get(n_, A.id_)))}, {A.a_, Get(n_, A.id_)}, {A.b_, Get(n_, A.late_)}, {A.ap_, V(A.out_)}, {A.bp_, V(A.in_)}, {A.cls_, V(K[4156])}, {A.tone_, V(K[2004])}, {A.label_, Do(F_html, {Tpl(722), Do(F_icon, {V(A.clock_), V(A.s_)})})}, {A.at_, FVal(0.35)}})});
			}
		}
	}
	FVal M_ = GetAt(P->BOARDS_, (Add(V(K[4145]), E3834->V[0])));
	FVal frames_ = Send(Send((T10 = (T9 = Get(E3834->V[1], A.desk_), IsNil(T9) ? FVal() : Get(T9, A.frames_)), Truthy(T10) ? T10 : NewArr()), A.map_, {Fn(F_fn_1708, E3834)}), A.filter_, {W.Boolean_});
	E3834->V[10] = Fn(F_add_23, E3834);
	E3834->V[11] = Fn(F_kinds_1, E3834);
	E3834->V[12] = Fn(F_play_1, E3834);
	FVal conn_ = Fn(F_conn_1, E3834);
	FVal ctx_ = Fn(F_ctx_1, E3834);
	return Do(F_html, {Tpl(723), P->Board_, (Add(V(K[4145]), E3834->V[0])), E3834->V[0], nodes_, wires_, frames_, FVal(0.86), Obj({{A.top_, FVal(60.)}, {A.side_, FVal(30.)}, {A.bottom_, FVal(50.)}}), Fn(F_fn_1720, E3834), Fn(F_fn_1721, E3834), conn_, Fn(F_fn_1724, E3834), ctx_, Fn(F_fn_1725, E3834), Fn(F_fn_1726, E3834), Do(F_html, {Tpl(724), Send(Entries(P->NODE_), A.map_, {Fn(F_fn_1729, E3834)})}), Do(F_html, {Tpl(726), Do(F_btn, {Obj({{A.icon_, V(A.graph_)}, {A.tip_, V(K[4184])}, {A.act_, Fn(F_act_113, E3834)}})}), Do(F_btn, {Obj({{A.icon_, V(A.play_)}, {A.tip_, V(K[4186])}, {A.act_, Fn(F_act_114, E3834)}})})})});
}

/* line 4840 */
static FVal F_fn_1732(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(GetAt(Get(GetAt(Get(d_, A.nodes_), Get(P0->V[0], A.id_)), A.texts_), P0->V[1]), A.text_, P0->V[2]);
	return FVal();
}

/* put, line 4840 */
static FVal F_put_11(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3898 = NewEnv(P0, 3);
	E3898->V[0] = C[0];
	E3898->V[1] = C[1];
	E3898->V[2] = C[2];
	return Do(F_change, {V(A.dialogue_), P0->V[0], V(K[4126]), Fn(F_fn_1732, E3898), (Add((Add(P0->V[0], Get(E3898->V[0], A.id_))), E3898->V[1]))});
}

/* line 4841 */
static FVal F_fn_1733(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return Call(P1->V[6], {P0->V[0], P0->V[1], v_});
}

/* area, line 4841 */
static FVal F_area_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	FEnvPtr E3900 = NewEnv(P0, 2);
	E3900->V[0] = C[0];
	E3900->V[1] = C[1];
	const FVal& cls_ = C[2];
	const FVal& ph_ = C[3];
	return Do(F_html, {Tpl(727), P->Text_, (Add(V(K[4188]), cls_)), FVal(1.), (T3 = (T1 = Get(E3900->V[0], A.texts_), IsNil(T1) ? FVal() : (T2 = GetAt(T1, E3900->V[1]), IsNil(T2) ? FVal() : Get(T2, A.text_))), Truthy(T3) ? T3 : V(K[5])), ph_, ph_, Fn(F_fn_1733, E3900)});
}

/* pickIt, line 4843 */
static FVal F_pickIt_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.dialogue_), P1->V[0], Obj({{A.sel_, Arr({P0->V[0]})}, {A.edge_, Null}})});
}

/* line 4844 */
static FVal F_fn_1734(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	Call(P0->V[4], {});
	(T1 = Send(W.document_, A.getElementById_, {(Add(V(K[4195]), P0->V[0]))}), IsNil(T1) ? FVal() : Send(T1, A.scrollIntoView_, {Obj({{A.block_, V(A.center_)}, {A.behavior_, V(A.smooth_)}})}));
	return FVal();
}

/* row, line 4845 */
static FVal F_row_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& body_ = C[0];
	const FVal& c_ = C[1];
	return Send(P1->V[5], A.push_, {Do(F_html, {Tpl(730), P0->V[0], (Add(V(K[4195]), P0->V[0])), Do(F_cx, {V(A.sline_), c_, (Truthy(P0->V[5]) ? V(A.sel_) : P0->V[5])}), P0->V[3], P0->V[4], body_})});
}

/* line 4846 */
static FVal F_fn_1735(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& t_ = C[0];
	const FVal& i_ = C[1];
	return (Is(Get(t_, A.slot_), A.line_) ? Do(F_html, {Tpl(732), Get(t_, A.id_), Call(P1->V[7], {P0->V[2], i_, V(A.sbig_), V(K[4126])}), (T1 = Get(t_, A.only_when_), Truthy(T1) ? Do(F_html, {Tpl(733), Do(F_lamp, {Get(Do(F_judge, {Get(t_, A.only_when_), P1->V[3]}), A.t_)}), Do(F_condText, {Get(t_, A.only_when_)})}) : T1)}) : FVal(false));
}

/* line 4847 */
static FVal F_fn_1736(const FCall& C)
{
	const FVal& t_ = C[0];
	return FVal(Is(Get(t_, A.slot_), A.button_));
}

/* line 4847 */
static FVal F_fn_1737(const FCall& C)
{
	const FVal& t_ = C[0];
	return FVal(Is(Get(t_, A.slot_), A.says_));
}

/* line 4850 */
static FVal F_fn_1738(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& q_ = C[0];
	if (((Truthy(P0->V[7]) && (LenN(P0->V[6]) > 1.)) && !Is((T1 = GetAt(Get(P1->V[1], A.nodes_), Get(q_, A.to_)), IsNil(T1) ? FVal() : Get(T1, A.kind_)), A.option_)))
	{
		Send(P1->V[5], A.push_, {Do(F_html, {Tpl(739), (Add(V(A.c_), Get(q_, A.id_))), Obj({{A.paddingLeft_, (Add(FVal((Num((Add(P0->V[1], FVal(1.)))) * 30.)), V(A.px_)))}}), (Truthy(Get(q_, A.only_when_)) ? Do(F_html, {Tpl(740), Do(F_lamp, {Get(Do(F_judge, {Get(q_, A.only_when_), P1->V[3]}), A.t_)}), Do(F_condText, {Get(q_, A.only_when_)})}) : V(A.otherwise_))})});
	}
	Call(P1->V[8], {Get(q_, A.to_), (Truthy(P0->V[7]) ? (Add(P0->V[1], FVal(1.))) : P0->V[1]), ((Is((T2 = GetAt(Get(P1->V[1], A.nodes_), Get(q_, A.to_)), IsNil(T2) ? FVal() : Get(T2, A.kind_)), A.option_) || (LenN(P0->V[6]) == 1.)) ? q_ : Null)});
	return FVal();
}

/* line 4851 */
static FVal F_fn_1739(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	Send(P1->V[5], A.push_, {Do(F_html, {Tpl(741), (Add(V(A.n_), Get(q_, A.id_))), Obj({{A.paddingLeft_, (Add(FVal((Num((Add(P0->V[1], FVal(1.)))) * 30.)), V(A.px_)))}}), (Is(Get(P0->V[2], A.kind_), A.roll_) ? V(K[4214]) : V(K[4215]))})});
	Call(P1->V[8], {Get(q_, A.to_), (Add(P0->V[1], FVal(1.)))});
	return FVal();
}

/* walk, line 4842 */
static FVal F_walk_11(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12;
	FEnvPtr E3902 = NewEnv(P0, 8);
	E3902->V[0] = C[0];
	E3902->V[1] = C[1];
	const FVal& e_ = C[2];
	E3902->V[2] = GetAt(Get(P0->V[1], A.nodes_), E3902->V[0]);
	if (!Truthy(E3902->V[2]))
	{
		return FVal();
	}
	E3902->V[3] = Obj({{A.paddingLeft_, (Add(FVal((Num(E3902->V[1]) * 30.)), V(A.px_)))}});
	E3902->V[4] = Fn(F_pickIt_1, E3902);
	FVal cond_ = (T2 = (T1 = e_, IsNil(T1) ? FVal() : Get(T1, A.only_when_)), Truthy(T2) ? Do(F_html, {Tpl(728), Do(F_lamp, {Get(Do(F_judge, {Get(e_, A.only_when_), P0->V[3]}), A.t_)}), Do(F_condText, {Get(e_, A.only_when_)})}) : T2);
	if (Truthy(Send(P0->V[2], A.has_, {E3902->V[0]})))
	{
		Send(P0->V[5], A.push_, {Do(F_html, {Tpl(729), (Add(V(A.b_), FVal(LenN(P0->V[5])))), E3902->V[3], Do(F_icon, {V(A.undo_), V(A.s_)}), Fn(F_fn_1734, E3902), (T6 = (T4 = (T3 = Do(F_mainText, {E3902->V[2], V(A.line_)}), Truthy(T3) ? T3 : Do(F_mainText, {E3902->V[2], V(A.button_)})), IsNil(T4) ? FVal() : (T5 = Get(T4, A.text_), IsNil(T5) ? FVal() : Send(T5, A.slice_, {FVal(0.), FVal(48.)}))), Truthy(T6) ? T6 : Get(GetAt(P->NODE_, Get(E3902->V[2], A.kind_)), A.label_))})});
		return FVal();
	}
	Send(P0->V[2], A.add_, {E3902->V[0]});
	E3902->V[5] = Send(Get(P0->V[4], A.sel_), A.includes_, {E3902->V[0]});
	FVal row_ = Fn(F_row_1, E3902);
	E3902->V[6] = Do(F_edgesFrom, {P0->V[1], E3902->V[0]});
	FVal no_ = Do(F_edgesFrom, {P0->V[1], E3902->V[0], V(A.refused_)});
	if (Is(Get(E3902->V[2], A.kind_), A.line_))
	{
		FVal sp_ = Do(F_speakerOf, {P0->V[1], Get(E3902->V[2], A.speaker_)});
		Call(row_, {Do(F_html, {Tpl(731), P->Face_, Get(sp_, A.face_), FVal(30.), Get(sp_, A.name_), cond_, Send((T7 = Get(E3902->V[2], A.texts_), Truthy(T7) ? T7 : NewArr()), A.map_, {Fn(F_fn_1735, E3902)})})});
	}
	else
	{
		if (Is(Get(E3902->V[2], A.kind_), A.option_))
		{
			FVal i_ = Send((T8 = Get(E3902->V[2], A.texts_), Truthy(T8) ? T8 : NewArr()), A.findIndex_, {Fn(F_fn_1736, E3902)});
			FVal says_ = Send((T9 = Get(E3902->V[2], A.texts_), Truthy(T9) ? T9 : NewArr()), A.findIndex_, {Fn(F_fn_1737, E3902)});
			Call(row_, {Do(F_html, {Tpl(734), (Add((T11 = (T10 = e_, IsNil(T10) ? FVal() : Get(T10, A.sort_)), Truthy(T11) ? T11 : FVal(0.)), FVal(1.))), Call(P0->V[7], {E3902->V[2], i_, V(A.sopt_), V(K[4128])}), cond_, ((Ge(says_, 0.)) ? Do(F_html, {Tpl(735), Call(P0->V[7], {E3902->V[2], says_, V(K[5]), V(K[4200])})}) : FVal(false))}), V(A.opt_)});
		}
		else
		{
			if (!Is(Get(E3902->V[2], A.kind_), A.start_))
			{
				Call(row_, {Do(F_html, {Tpl(736), Cat({V(K[4202]), Get(GetAt(P->NODE_, Get(E3902->V[2], A.kind_)), A.tone_), V(K[4203])}), Do(F_icon, {Get(GetAt(P->NODE_, Get(E3902->V[2], A.kind_)), A.icon_)}), (Is(Get(E3902->V[2], A.kind_), A.step_) ? Do(F_html, {Tpl(737), P->RewardChips_, Get(E3902->V[2], A.actions_)}) : (Is(Get(E3902->V[2], A.kind_), A.roll_) ? Cat({V(K[4204]), Get(Get(E3902->V[2], A.roll_), A.die_), V(K[1543]), (T12 = Do(F_rec, {V(A.attribute_), Get(Get(E3902->V[2], A.roll_), A.attribute_)}), IsNil(T12) ? FVal() : Send(Get(T12, A.title_), A.toLowerCase_, {})), V(K[4205]), Get(Get(E3902->V[2], A.roll_), A.against_)}) : (Is(Get(E3902->V[2], A.kind_), A.call_) ? Do(F_html, {Tpl(738), P->Ref_, Get(E3902->V[2], A.next_dialogue_)}) : (Is(Get(E3902->V[2], A.kind_), A.end_) ? (Truthy(Get(E3902->V[2], A.outcome_)) ? (Add(V(K[4208]), Do(F_words, {Get(E3902->V[2], A.outcome_)}))) : V(A.Returns_)) : V(K[4209]))))), cond_}), V(A.sys_)});
			}
		}
	}
	E3902->V[7] = (((LenN(E3902->V[6]) > 1.) || Is(Get(E3902->V[2], A.kind_), A.option_)) ? FVal(true) : FVal(LenN(no_)));
	Send(E3902->V[6], A.forEach_, {Fn(F_fn_1738, E3902)});
	Send(no_, A.forEach_, {Fn(F_fn_1739, E3902)});
	return FVal();
}

/* line 4853 */
static FVal F_fn_1740(const FCall& C)
{
	const FVal& n_ = C[0];
	return FVal(Is(Get(n_, A.kind_), A.start_));
}

/* line 4853 */
static FVal F_fn_1741(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return Call(P0->V[8], {Get(n_, A.id_), FVal(0.)});
}

/* line 4853 */
static FVal F_fn_1742(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return FVal(!Truthy(Send(P0->V[2], A.has_, {Get(n_, A.id_)})));
}

/* line 4853 */
static FVal F_fn_1743(const FCall& C)
{
	const FVal& n_ = C[0];
	return FVal(Is(Get(n_, A.kind_), A.start_));
}

/* line 4853 */
static FVal F_fn_1744(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	return Call(P0->V[8], {Get(n_, A.id_), FVal(0.)});
}

/* TalkScript, line 4839 */
FVal F_TalkScript(const FCall& C)
{
	FEnvPtr E3897 = NewEnv(nullptr, 9);
	const FVal Q1 = C[0];
	E3897->V[0] = Get(Q1, A.id_);
	E3897->V[1] = Get(Q1, A.r_);
	E3897->V[2] = NewSet(FVal());
	E3897->V[3] = Obj({{A.w_, Get(P->S_, A.world_)}, {A.who_, Get(Get(P->S_, A.world_), A.who_)}});
	E3897->V[4] = Do(F_talkUi, {E3897->V[0]});
	E3897->V[5] = NewArr();
	E3897->V[6] = Fn(F_put_11, E3897);
	E3897->V[7] = Fn(F_area_1, E3897);
	E3897->V[8] = Fn(F_walk_11, E3897);
	Send(Send(Values(Get(E3897->V[1], A.nodes_)), A.filter_, {Fn(F_fn_1740, E3897)}), A.forEach_, {Fn(F_fn_1741, E3897)});
	FVal rest_ = Send(Values(Get(E3897->V[1], A.nodes_)), A.filter_, {Fn(F_fn_1742, E3897)});
	if (Truthy(LenN(rest_)))
	{
		Send(E3897->V[5], A.push_, {Do(F_html, {Tpl(742), (Truthy(Send(Values(Get(E3897->V[1], A.nodes_)), A.some_, {Fn(F_fn_1743, E3897)})) ? V(K[4217]) : V(K[4218]))})});
		Send(rest_, A.forEach_, {Fn(F_fn_1744, E3897)});
	}
	return Do(F_html, {Tpl(743), E3897->V[5]});
}

/* start, line 4859 */
static FVal F_start_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.s_, Do(F_talkStart, {Get(P->S_, A.world_), P0->V[0], Get(Get(P->S_, A.world_), A.who_)})}, {A.hist_, NewArr()}, {A.votes_, NewObj()}, {A.voter_, GetAt(Get(Get(P->S_, A.world_), A.party_), 0.)}})});
}

/* step, line 4859 */
static FVal F_step_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.hist_, FArrB().Spread((T1 = Get(P0->V[2], A.hist_), Truthy(T1) ? T1 : NewArr())).Add(P0->V[3]).End()}, {A.s_, Do(F_talkGo, {P0->V[3], e_})}, {A.votes_, NewObj()}, {A.voter_, GetAt(Get(P0->V[4], A.party_), 0.)}})});
	return FVal();
}

/* line 4860 */
static FVal F_fn_1745(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal(!Truthy(GetAt(P0->V[0], p_)));
}

/* line 4860 */
static FVal F_fn_1747(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((Same(z_, Get(Get(P0->V[0], A.edge_), A.id_))));
}

/* line 4860 */
static FVal F_fn_1746(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3926 = NewEnv(P0, 1);
	E3926->V[0] = C[0];
	return Obj({{A.o_, E3926->V[0]}, {A.n_, FVal(LenN(Send(Values(P1->V[0]), A.filter_, {Fn(F_fn_1747, E3926)})))}});
}

/* line 4860 */
static FVal F_fn_1748(const FCall& C)
{
	const FVal& t_ = C[0];
	return Get(t_, A.n_);
}

/* line 4860 */
static FVal F_fn_1749(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return FVal((Same(Get(t_, A.n_), P0->V[0])));
}

/* line 4860 */
static FVal F_fn_1750(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& t_ = C[0];
	return FVal((Same(Get(Get(Get(t_, A.o_), A.edge_), A.id_), GetAt(P1->V[0], GetAt(Get(P2->V[4], A.party_), 0.)))));
}

/* line 4860 */
static FVal F_fn_1751(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal cur_ = Do(F_talkUi, {P2->V[0]});
	if ((Same(Get(cur_, A.s_), P2->V[3])))
	{
		Call(P2->V[10], {Get(Get(P0->V[2], A.o_), A.edge_)});
		Do(F_toast, {((LenN(P0->V[1]) > 1.) ? Cat({V(K[4220]), Send(P->W_, A.name_, {P2->V[4], GetAt(Get(P2->V[4], A.party_), 0.)}), V(K[4221]), Get(Get(P0->V[2], A.o_), A.text_), V(K[4222])}) : Cat({V(K[47]), Get(Get(P0->V[2], A.o_), A.text_), V(K[4223]), P0->V[0], V(K[1542]), FVal(LenN(Get(P2->V[4], A.party_))), V(K[10])}))});
	}
	return FVal();
}

/* cast, line 4860 */
static FVal F_cast_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E3923 = NewEnv(P0, 1);
	const FVal& o_ = C[0];
	if ((!Truthy(P0->V[7]) || (LenN(Get(P0->V[6], A.options_)) < 2.)))
	{
		return Call(P0->V[10], {Get(o_, A.edge_)});
	}
	E3923->V[0] = FObjB().Spread(P0->V[8]).SetAt(P0->V[9], Get(Get(o_, A.edge_), A.id_)).End();
	FVal left_ = Send(Get(P0->V[4], A.party_), A.filter_, {Fn(F_fn_1745, E3923)});
	Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.votes_, E3923->V[0]}, {A.voter_, (T1 = GetAt(left_, 0.), Truthy(T1) ? T1 : P0->V[9])}})});
	if (!Truthy(LenN(left_)))
	{
		FEnvPtr E3925 = NewEnv(E3923, 3);
		FVal tally_ = Send(Get(P0->V[6], A.options_), A.map_, {Fn(F_fn_1746, E3925)});
		E3925->V[0] = FVal(JsMaxOf(FArrB().Spread(Send(tally_, A.map_, {Fn(F_fn_1748, E3925)})).List()));
		E3925->V[1] = Send(tally_, A.filter_, {Fn(F_fn_1749, E3925)});
		E3925->V[2] = ((LenN(E3925->V[1]) == 1.) ? GetAt(E3925->V[1], 0.) : (T2 = Send(E3925->V[1], A.find_, {Fn(F_fn_1750, E3925)}), Truthy(T2) ? T2 : GetAt(E3925->V[1], 0.)));
		Call(W.setTimeout_, {Fn(F_fn_1751, E3925), FVal(420.)});
	}
	return FVal();
}

/* f, line 4861 */
static FVal F_f_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	const FVal& e_ = C[0];
	if ((((((Truthy((T1 = Get(e_, A.target_), !CanSend(T1, A.matches_) ? FVal() : Send(T1, A.matches_, {V(K[331])}))) || Truthy(LenN(Get(P->S_, A.pops_)))) || Truthy(Get(P->S_, A.palette_))) || Truthy(Get(P->S_, A.sheet_))) || !Truthy(P1->V[6])) || Truthy(Get(P1->V[3], A.done_))))
	{
		return FVal();
	}
	double i_ = (Num(Get(e_, A.key_)) - 1.);
	if (Truthy((T2 = GetAt(Get(P1->V[6], A.options_), FVal(i_)), IsNil(T2) ? FVal() : Get(T2, A.open_))))
	{
		Send(e_, A.preventDefault_, {});
		Send(e_, A.stopImmediatePropagation_, {});
		Call(P1->V[11], {GetAt(Get(P1->V[6], A.options_), i_)});
	}
	else
	{
		if (((Is(Get(e_, A.key_), A.Enter_) && Truthy(Get(P1->V[6], A.next_))) && !Truthy((T3 = Get(e_, A.target_), !CanSend(T3, A.closest_) ? FVal() : Send(T3, A.closest_, {V(A.button_)})))))
		{
			Send(e_, A.preventDefault_, {});
			Call(P1->V[10], {Get(P1->V[6], A.next_)});
		}
	}
	return FVal();
}

/* line 4861 */
static FVal F_fn_1753(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(W.window_, A.removeEventListener_, {V(A.keydown_), P0->V[0], FVal(true)});
}

/* line 4861 */
static FVal F_fn_1752(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3933 = NewEnv(P0, 1);
	E3933->V[0] = Fn(F_f_1, E3933);
	Send(W.window_, A.addEventListener_, {V(A.keydown_), E3933->V[0], FVal(true)});
	return Fn(F_fn_1753, E3933);
}

/* line 4862 */
static FVal F_fn_1754(const FCall& C)
{
	const FVal& n_ = C[0];
	return FVal(Is(Get(n_, A.kind_), A.start_));
}

/* line 4863 */
static FVal F_fn_1755(const FCall& C)
{
	const FVal& n_ = C[0];
	return FVal(Is(Get(n_, A.kind_), A.line_));
}

/* line 4863 */
static FVal F_fn_1758(const FCall& C)
{
	const FVal& q_ = C[0];
	return FVal(Is(Get(q_, A.slot_), A.line_));
}

/* line 4863 */
static FVal F_fn_1759(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& q_ = C[0];
	return FVal((!Same(Get(q_, A.id_), (T1 = P0->V[0], IsNil(T1) ? FVal() : Get(T1, A.id_)))));
}

/* line 4863 */
static FVal F_fn_1760(const FCall& C)
{
	FVal T1;
	const FVal& q_ = C[0];
	return (T1 = Get(q_, A.weight_), Truthy(T1) ? T1 : FVal(1.));
}

/* line 4863 */
static FVal F_fn_1757(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	double D1 = 0;
	FEnvPtr E3941 = NewEnv(P0, 1);
	FVal list_ = Send(Get(P0->V[0], A.texts_), A.filter_, {Fn(F_fn_1758, E3941)});
	E3941->V[0] = GetAt(P1->V[2], (Add(V(A.say_), Get(P0->V[0], A.id_))));
	FVal pool_ = (Is(Get(P0->V[0], A.picks_), A.shuffle_) ? Send(list_, A.filter_, {Fn(F_fn_1759, E3941)}) : list_);
	double z_ = (D1 = RandomNow(), D1 * Num(Do(F_sum, {Send(pool_, A.map_, {Fn(F_fn_1760, E3941)})})));
	FVal p_ = GetAt(pool_, 0.);
	for (FIter Q1(pool_); Q1.Next();)
	{
		FVal q_ = Q1.Value;
		(z_ -= Num((T1 = Get(q_, A.weight_), Truthy(T1) ? T1 : FVal(1.))));
		if ((z_ < 0.))
		{
			(p_ = q_);
			break;
		}
	}
	Do(F_setUi, {V(A.dialogue_), P1->V[0], FObjB().SetAt((Add(V(A.say_), Get(P0->V[0], A.id_))), FObjB().Spread(p_).Set(A.turn_, (Add((T3 = (T2 = E3941->V[0], IsNil(T2) ? FVal() : Get(T2, A.turn_)), Truthy(T3) ? T3 : FVal(0.)), FVal(1.)))).End()).End()});
	return FVal();
}

/* line 4863 */
static FVal F_fn_1756(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E3940 = NewEnv(P0, 1);
	E3940->V[0] = C[0];
	FVal sp_ = Do(F_speakerOf, {P0->V[1], Get(E3940->V[0], A.speaker_)});
	FVal t_ = GetAt(P0->V[2], (Add(V(A.say_), Get(E3940->V[0], A.id_))));
	return Do(F_html, {Tpl(745), Get(E3940->V[0], A.id_), P->Face_, Get(sp_, A.face_), FVal(34.), Get(sp_, A.name_), Do(F_words, {(T1 = Get(E3940->V[0], A.used_as_), Truthy(T1) ? T1 : V(K[5]))}), (T2 = GetAt(Obj({{A.random_, V(K[4230])}, {A.shuffle_, V(A.shuffled_)}}), Get(E3940->V[0], A.picks_)), Truthy(T2) ? T2 : V(K[4231])), Fn(F_fn_1757, E3940), Do(F_icon, {V(A.sound_)}), (Truthy(t_) ? Do(F_html, {Tpl(746), (Add((Add(Get(t_, A.id_), V(K[11]))), Get(t_, A.turn_))), Get(t_, A.text_)}) : t_)});
}

/* line 4866 */
static FVal F_fn_1761(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal q_ = Do(F_settleAfter, {Get(P0->V[3], A.w_), Get(P0->V[3], A.events_)});
	Do(F_keep, {Obj({{A.ok_, FVal(true)}, {A.label_, Get(P0->V[1], A.title_)}, {A.w_, Get(q_, A.w_)}, {A.all_, Get(q_, A.all_)}}), V(A.dialogue_)});
	Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.s_, Null}})});
	return FVal();
}

/* line 4866 */
static FVal F_fn_1762(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FVal on_ = (Truthy(Get(Get(P0->V[6], A.node_), A.late_)) ? Obj({{A.to_, Get(Get(P0->V[6], A.node_), A.late_)}}) : Get(P0->V[6], A.next_));
	if (Truthy(on_))
	{
		Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.hist_, FArrB().Spread((T1 = Get(P0->V[2], A.hist_), Truthy(T1) ? T1 : NewArr())).Add(P0->V[3]).End()}, {A.s_, Do(F_talkGo, {P0->V[3], on_})}, {A.votes_, NewObj()}})});
	}
	return FVal();
}

/* line 4866 */
static FVal F_fn_1764(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[11], {P0->V[0]});
}

/* line 4866 */
static FVal F_fn_1765(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal e_ = ItemAt(Q1, 1);
	return FVal((Same(e_, Get(Get(P0->V[0], A.edge_), A.id_))));
}

/* line 4866 */
static FVal F_fn_1766(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal Q1 = AsList(C[0]);
	FVal p_ = ItemAt(Q1, 0);
	return Do(F_html, {Tpl(756), P->Face_, p_, Get(GetAt(Get(P1->V[4], A.owners_), p_), A.face_), FVal(20.)});
}

/* line 4866 */
static FVal F_fn_1763(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3950 = NewEnv(P0, 1);
	E3950->V[0] = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(754), Get(Get(E3950->V[0], A.edge_), A.id_), Do(F_cx, {V(A.answer_), (!Truthy(Get(E3950->V[0], A.open_)) ? V(A.shut_) : FVal(false))}), (Add(V(K[4251]), (Add(i_, FVal(1.))))), FVal(!Truthy(Get(E3950->V[0], A.open_))), Fn(F_fn_1764, E3950), (Add(i_, FVal(1.))), Get(E3950->V[0], A.text_), (T1 = Get(E3950->V[0], A.why_), Truthy(T1) ? Do(F_html, {Tpl(755), Do(F_icon, {V(A.lock_), V(A.s_)}), Get(E3950->V[0], A.why_)}) : T1), Send(Send(Entries(P0->V[8]), A.filter_, {Fn(F_fn_1765, E3950)}), A.map_, {Fn(F_fn_1766, E3950)})});
}

/* line 4866 */
static FVal F_fn_1767(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[10], {Get(P0->V[6], A.next_)});
}

/* line 4867 */
static FVal F_fn_1769(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.dialogue_), P1->V[0], Obj({{A.voter_, P0->V[0]}})});
}

/* line 4867 */
static FVal F_fn_1768(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3955 = NewEnv(P0, 1);
	E3955->V[0] = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(759), E3955->V[0], Do(F_cx, {V(A.vface_), ((Same(E3955->V[0], P0->V[9])) ? V(A.on_) : FVal(false)), (T1 = GetAt(P0->V[8], E3955->V[0]), Truthy(T1) ? V(A.did_) : T1)}), (Add(Send(P->W_, A.name_, {P0->V[4], E3955->V[0]}), (Truthy(i_) ? V(K[5]) : V(K[4257])))), Fn(F_fn_1769, E3955), P->Face_, Get(GetAt(Get(P0->V[4], A.owners_), E3955->V[0]), A.face_), FVal(26.)});
}

/* line 4868 */
static FVal F_fn_1770(const FCall& C)
{
	const FVal& el_ = C[0];
	if (Truthy(el_))
	{
		Put(el_, A.scrollTop_, FVal(1000000.));
	}
	return FVal();
}

/* line 4868 */
static FVal F_fn_1772(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.dialogue_), P1->V[0], Obj({{A.sel_, (Truthy(GetAt(Get(P1->V[1], A.nodes_), Get(P0->V[0], A.node_))) ? Arr({Get(P0->V[0], A.node_)}) : NewArr())}})});
}

/* line 4868 */
static FVal F_fn_1771(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3958 = NewEnv(P0, 1);
	E3958->V[0] = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(760), i_, Do(F_cx, {V(A.tl1_), (Is(Get(E3958->V[0], A.who_), A.player_) ? V(A.me_) : FVal(false))}), Fn(F_fn_1772, E3958), (Truthy(Get(E3958->V[0], A.roll_)) ? Do(F_html, {Tpl(761), Do(F_cx, {V(A.rolled_), (Truthy(Get(Get(E3958->V[0], A.roll_), A.ok_)) ? V(A.ok_) : V(A.bad_))}), Do(F_icon, {V(A.dice_), V(A.s_)}), Get(Get(E3958->V[0], A.roll_), A.u_), (Truthy(Get(Get(E3958->V[0], A.roll_), A.attribute_)) ? Cat({V(K[1543]), Get(Get(E3958->V[0], A.roll_), A.a_), V(K[6]), (T1 = Do(F_rec, {V(A.attribute_), Get(Get(E3958->V[0], A.roll_), A.attribute_)}), IsNil(T1) ? FVal() : Send(Get(T1, A.title_), A.toLowerCase_, {}))}) : V(K[5])), Get(Get(E3958->V[0], A.roll_), A.total_), Get(Get(E3958->V[0], A.roll_), A.against_), (Truthy(Get(Get(E3958->V[0], A.roll_), A.ok_)) ? V(A.success_) : V(A.failure_))}) : (Truthy(Get(E3958->V[0], A.step_)) ? Do(F_html, {Tpl(762), (Truthy(Get(E3958->V[0], A.ok_)) ? V(A.live_) : V(A.bad_)), Do(F_icon, {(Truthy(Get(E3958->V[0], A.ok_)) ? V(A.check_) : V(A.x_)), V(A.s_)}), (Truthy(Get(E3958->V[0], A.ok_)) ? Get(E3958->V[0], A.text_) : Cat({V(K[4261]), Get(E3958->V[0], A.why_)}))}) : (Truthy(Get(E3958->V[0], A.call_)) ? Do(F_html, {Tpl(763), Do(F_icon, {V(A.book_), V(A.s_)}), Get(E3958->V[0], A.call_)}) : Do(F_html, {Tpl(764), (Is(Get(E3958->V[0], A.who_), A.player_) ? Send(P->W_, A.name_, {P0->V[4], Get(P0->V[3], A.who_)}) : Get(Do(F_speakerOf, {(Truthy(P0->V[5]) ? P0->V[5] : P0->V[1]), Get(E3958->V[0], A.who_)}), A.name_)), Get(E3958->V[0], A.text_)}))))});
}

/* PlayTab, line 4857 */
FVal F_PlayTab(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11;
	FEnvPtr E3920 = NewEnv(nullptr, 12);
	const FVal Q1 = C[0];
	E3920->V[0] = Get(Q1, A.id_);
	E3920->V[1] = Get(Q1, A.r_);
	E3920->V[2] = Do(F_talkUi, {E3920->V[0]});
	E3920->V[3] = Get(E3920->V[2], A.s_);
	E3920->V[4] = (T2 = (T1 = E3920->V[3], IsNil(T1) ? FVal() : Get(T1, A.w_)), Truthy(T2) ? T2 : Get(P->S_, A.world_));
	E3920->V[5] = (Truthy(E3920->V[3]) ? Do(F_rec, {V(A.dialogue_), Get(E3920->V[3], A.dialogue_)}) : E3920->V[3]);
	E3920->V[6] = (T3 = E3920->V[3], IsNil(T3) ? FVal() : Get(T3, A.view_));
	E3920->V[7] = FVal(Is(Get(E3920->V[1], A.decides_), A.vote_));
	E3920->V[8] = (T4 = Get(E3920->V[2], A.votes_), Truthy(T4) ? T4 : NewObj());
	E3920->V[9] = (T5 = Get(E3920->V[2], A.voter_), Truthy(T5) ? T5 : GetAt(Get(E3920->V[4], A.party_), 0.));
	FVal start_ = Fn(F_start_5, E3920);
	E3920->V[10] = Fn(F_step_3, E3920);
	E3920->V[11] = Fn(F_cast_1, E3920);
	Do(F_useEffect, {Fn(F_fn_1752, E3920)});
	FVal libr_ = FVal(!Truthy(Send(Values(Get(E3920->V[1], A.nodes_)), A.some_, {Fn(F_fn_1754, E3920)})));
	if (Truthy(libr_))
	{
		return Do(F_html, {Tpl(744), Send(Send(Values(Get(E3920->V[1], A.nodes_)), A.filter_, {Fn(F_fn_1755, E3920)}), A.map_, {Fn(F_fn_1756, E3920)})});
	}
	if (!Truthy(E3920->V[3]))
	{
		return Do(F_html, {Tpl(747), start_, Do(F_icon, {V(A.play_)}), Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(Get(P->S_, A.world_), A.who_)})});
	}
	FVal sp_ = (Truthy(E3920->V[5]) ? Do(F_speakerOf, {E3920->V[5], (T6 = E3920->V[6], IsNil(T6) ? FVal() : Get(T6, A.speaker_))}) : E3920->V[5]);
	return Do(F_html, {Tpl(748), P->Face_, (Truthy(Get(E3920->V[3], A.done_)) ? Get(GetAt(Get(Get(P->S_, A.world_), A.owners_), Get(E3920->V[3], A.who_)), A.face_) : (T7 = sp_, IsNil(T7) ? FVal() : Get(T7, A.face_))), FVal(92.), FVal(false), (Truthy(Get(E3920->V[3], A.done_)) ? Do(F_html, {Tpl(749), Get(E3920->V[3], A.end_), (Truthy(LenN(Get(E3920->V[3], A.events_))) ? Do(F_html, {Tpl(750), Fn(F_fn_1761, E3920), Do(F_icon, {V(A.check_)})}) : Null), start_, Do(F_icon, {V(A.refresh_)})}) : Do(F_html, {Tpl(751), Get(sp_, A.name_), ((LenN(Get(E3920->V[3], A.stack_)) > 0.) ? Do(F_html, {Tpl(752), Get(E3920->V[5], A.title_)}) : FVal(false)), (T8 = Get(E3920->V[6], A.seconds_), Truthy(T8) ? Do(F_html, {Tpl(753), Fn(F_fn_1762, E3920), Do(F_icon, {V(A.clock_), V(A.s_)}), Do(F_fmt, {Get(E3920->V[6], A.seconds_)})}) : T8), FVal(LenN(Get(E3920->V[3], A.path_))), Get(E3920->V[6], A.text_), Send(Get(E3920->V[6], A.options_), A.map_, {Fn(F_fn_1763, E3920)}), (T9 = Get(E3920->V[6], A.next_), Truthy(T9) ? Do(F_html, {Tpl(757), Fn(F_fn_1767, E3920), Do(F_icon, {V(A.right_), V(A.s_)})}) : T9)})), (T11 = (T10 = (Truthy(E3920->V[7]) ? FVal(!Truthy(Get(E3920->V[3], A.done_))) : E3920->V[7]), Truthy(T10) ? FVal((LenN(Get(E3920->V[6], A.options_)) > 1.)) : T10), Truthy(T11) ? Do(F_html, {Tpl(758), Send(Get(E3920->V[4], A.party_), A.map_, {Fn(F_fn_1768, E3920)}), Send(P->W_, A.name_, {E3920->V[4], E3920->V[9]})}) : T11), Fn(F_fn_1770, E3920), Send(Get(E3920->V[3], A.log_), A.map_, {Fn(F_fn_1771, E3920)})});
}

/* line 4872 */
static FVal F_fn_1773(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), Get(P0->V[3], A.edge_))));
}

/* act, line 4872 */
static FVal F_act_115(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.dialogue_), P0->V[1], Obj({{A.sel_, NewArr()}, {A.edge_, Null}})});
}

/* up, line 4872 */
static FVal F_up_7(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.dialogue_), P0->V[1], l_, f_, (Truthy(m_) ? (Add(P0->V[1], m_)) : m_)});
}

/* line 4873 */
static FVal F_fn_1774(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_copyNodes, {P0->V[1], Get(P0->V[3], A.sel_)});
}

/* line 4873 */
static FVal F_fn_1775(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_dropNodes, {P0->V[1], Get(P0->V[3], A.sel_)});
}

/* line 4874 */
static FVal F_fn_1777(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), Get(P2->V[5], A.id_))));
}

/* line 4874 */
static FVal F_fn_1778(const FCall& C)
{
	const FVal& q_ = C[0];
	const FVal& z_ = C[1];
	Put(q_, A.sort_, z_);
	return FVal();
}

/* line 4874 */
static FVal F_fn_1776(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	const FVal& D_ = C[0];
	FVal l_ = Do(F_edgesFrom, {D_, Get(P2->V[5], A.from_), P1->V[0]});
	FVal k_ = Send(l_, A.findIndex_, {Fn(F_fn_1777, P0)});
	FVal t_ = GetAt(l_, (Add(k_, P0->V[0])));
	if (!Truthy(t_))
	{
		return FVal();
	}
	Send(l_, A.forEach_, {Fn(F_fn_1778, P0)});
	(T1 = Arr({Get(t_, A.sort_), Get(GetAt(l_, k_), A.sort_)}), T1 = AsList(T1), Put(GetAt(l_, k_), A.sort_, ItemAt(T1, 0)), Put(t_, A.sort_, ItemAt(T1, 1)), T1);
	return FVal();
}

/* shift, line 4874 */
static FVal F_shift_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3971 = NewEnv(P0, 1);
	E3971->V[0] = C[0];
	return Call(P1->V[7], {V(K[4267]), Fn(F_fn_1776, E3971)});
}

/* name, line 4874 */
static FVal F_name_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3, T4, T5;
	const FVal& q_ = C[0];
	FVal m_ = GetAt(Get(P1->V[2], A.nodes_), q_);
	return (T5 = (T3 = (T2 = (T1 = Do(F_mainText, {m_, V(A.button_)}), Truthy(T1) ? T1 : Do(F_mainText, {m_, V(A.line_)})), IsNil(T2) ? FVal() : Send(Get(T2, A.text_), A.slice_, {FVal(0.), FVal(40.)})), Truthy(T3) ? T3 : (T4 = Get(m_, A.outcome_), Truthy(T4) ? Do(F_title, {Get(m_, A.outcome_)}) : T4)), Truthy(T5) ? T5 : Get(GetAt(P->NODE_, Get(m_, A.kind_)), A.label_));
}

/* line 4874 */
static FVal F_fn_1780(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& D_ = C[0];
	FVal q_ = GetAt(Get(D_, A.edges_), P1->V[1]);
	if (Truthy(P0->V[0]))
	{
		Put(q_, A.only_when_, P0->V[0]);
	}
	else
	{
		(Del(q_, A.only_when_));
	}
	return FVal();
}

/* line 4874 */
static FVal F_fn_1779(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3976 = NewEnv(P0, 1);
	E3976->V[0] = C[0];
	return Call(P1->V[7], {V(K[4274]), Fn(F_fn_1780, E3976), (Add(V(A.e_), P0->V[1]))});
}

/* act, line 4874 */
static FVal F_act_116(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[2], {FVal((-1.))});
}

/* act, line 4874 */
static FVal F_act_117(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[2], {FVal(1.)});
}

/* line 4874 */
static FVal F_fn_1782(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& D_ = C[0];
	Send(Get(D_, A.edges_), A.splice_, {P0->V[1], FVal(1.)});
	return FVal();
}

/* line 4874 */
static FVal F_fn_1781(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	Call(P1->V[7], {V(K[4181]), Fn(F_fn_1782, P0)});
	Do(F_setUi, {V(A.dialogue_), P1->V[1], Obj({{A.edge_, Null}})});
	return FVal();
}

/* line 4875 */
static FVal F_fn_1786(const FCall& C)
{
	const FVal& f_ = C[0];
	return FVal(!Truthy(Send(Do(F_people, {}), A.includes_, {f_})));
}

/* line 4875 */
static FVal F_fn_1789(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.speakers_), P2->V[0]), A.face_, P0->V[0]);
	return FVal();
}

/* line 4875 */
static FVal F_fn_1788(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	Call(P1->V[0], {});
	Call(P3->V[7], {V(K[4292]), Fn(F_fn_1789, P0)});
	return FVal();
}

/* line 4875 */
static FVal F_fn_1787(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3986 = NewEnv(P0, 1);
	E3986->V[0] = C[0];
	return Do(F_html, {Tpl(773), E3986->V[0], E3986->V[0], Fn(F_fn_1788, E3986), P->Face_, E3986->V[0], FVal(50.), FVal(false)});
}

/* line 4875 */
static FVal F_fn_1785(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3984 = NewEnv(P0, 1);
	const FVal Q1 = C[0];
	E3984->V[0] = Get(Q1, A.close_);
	return Do(F_html, {Tpl(772), Send(Send(Keys(P->FACES_), A.filter_, {Fn(F_fn_1786, E3984)}), A.map_, {Fn(F_fn_1787, E3984)})});
}

/* line 4875 */
static FVal F_fn_1784(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& ev_ = C[0];
	return Do(F_popover, {Get(ev_, A.currentTarget_), Fn(F_fn_1785, P0)});
}

/* line 4875 */
static FVal F_fn_1791(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.speakers_), P1->V[0]), A.name_, P0->V[0]);
	return FVal();
}

/* line 4875 */
static FVal F_fn_1790(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3989 = NewEnv(P0, 1);
	E3989->V[0] = C[0];
	return Call(P1->V[7], {V(K[4293]), Fn(F_fn_1791, E3989), (Add(V(A.sp_), P0->V[0]))});
}

/* line 4875 */
static FVal F_fn_1793(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.speakers_), P1->V[0]), A.role_, P0->V[0]);
	return FVal();
}

/* line 4875 */
static FVal F_fn_1792(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3991 = NewEnv(P0, 1);
	E3991->V[0] = C[0];
	return Call(P1->V[7], {V(K[4294]), Fn(F_fn_1793, E3991), (Add(V(A.sr_), P0->V[0]))});
}

/* line 4875 */
static FVal F_fn_1794(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.speaker_), P0->V[0])));
}

/* line 4875 */
static FVal F_fn_1795(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.speaker_), P0->V[0])));
}

/* line 4875 */
static FVal F_fn_1796(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	(Del(Get(d_, A.speakers_), P0->V[0]));
	return FVal();
}

/* act, line 4875 */
static FVal F_act_118(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[7], {V(K[4296]), Fn(F_fn_1796, P0)});
}

/* line 4875 */
static FVal F_fn_1783(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E3982 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E3982->V[0] = ItemAt(Q1, 0);
	FVal s_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(771), E3982->V[0], Fn(F_fn_1784, E3982), P->Face_, Get(s_, A.face_), FVal(42.), FVal(false), P->Text_, Get(s_, A.name_), Fn(F_fn_1790, E3982), P->Text_, (T1 = Get(s_, A.role_), Truthy(T1) ? T1 : V(K[5])), Fn(F_fn_1792, E3982), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2420])}, {A.tip_, (Truthy(Send(Values(Get(P0->V[2], A.nodes_)), A.some_, {Fn(F_fn_1794, E3982)})) ? V(K[4295]) : V(A.Remove_))}, {A.disabled_, Send(Values(Get(P0->V[2], A.nodes_)), A.some_, {Fn(F_fn_1795, E3982)})}, {A.act_, Fn(F_act_118, E3982)}})})});
}

/* line 4875 */
static FVal F_fn_1798(const FCall& C)
{
	FVal T1, T2;
	const FVal& d_ = C[0];
	double k_ = 1.;
	while (Truthy(GetAt(Get(d_, A.speakers_), (Add(V(A.speaker__), FVal(k_))))))
	{
		(k_++);
	}
	(T1 = Get(d_, A.speakers_), T2 = (Add(V(A.speaker__), FVal(k_))), Put(T1, T2, Obj({{A.name_, (Add(V(K[4298]), FVal(k_)))}, {A.face_, GetAt(Keys(P->FACES_), 0.)}})));
	return FVal();
}

/* line 4875 */
static FVal F_fn_1797(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[7], {V(K[4297]), Fn(F_fn_1798, P0)});
}

/* line 4877 */
static FVal F_fn_1800(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	(Del(Get(d_, A.words_), P0->V[0]));
	return FVal();
}

/* act, line 4877 */
static FVal F_act_119(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[7], {V(K[4309]), Fn(F_fn_1800, P0)});
}

/* line 4877 */
static FVal F_fn_1802(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal z_ = ItemAt(Q1, 1);
	return Get(z_, A.noun_);
}

/* line 4877 */
static FVal F_fn_1804(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	const FVal Q1 = Do(F_fit, {Get(P0->V[1], A.def_)});
	FVal at_least_ = Get(Q1, A.at_least_);
	FVal def_ = Omit(Q1, {A.at_least_});
	Put(Get(d_, A.words_), P1->V[0], FObjB().Set(A.ask_, P0->V[0]).Spread(def_).End());
	return FVal();
}

/* act, line 4877 */
static FVal F_act_120(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[7], {V(K[4312]), Fn(F_fn_1804, P0)});
}

/* line 4877 */
static FVal F_fn_1803(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4004 = NewEnv(P0, 2);
	const FVal Q1 = AsList(C[0]);
	E4004->V[0] = ItemAt(Q1, 0);
	E4004->V[1] = ItemAt(Q1, 1);
	return Obj({{A.label_, Get(E4004->V[1], A.label_)}, {A.icon_, Get(GetAt(P->MOD_, Get(E4004->V[1], A.mod_)), A.icon_)}, {A.mod_, Get(E4004->V[1], A.mod_)}, {A.on_, FVal((Same(E4004->V[0], Get(P0->V[1], A.ask_))))}, {A.act_, Fn(F_act_120, E4004)}});
}

/* line 4877 */
static FVal F_fn_1801(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& ev_ = C[0];
	return Do(F_menu, {Get(ev_, A.currentTarget_), Send(Send(Entries(P->QUESTIONS_), A.filter_, {Fn(F_fn_1802, P0)}), A.map_, {Fn(F_fn_1803, P0)})});
}

/* line 4877 */
static FVal F_fn_1806(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(Get(d_, A.words_), P1->V[0], P0->V[0]);
	return FVal();
}

/* line 4877 */
static FVal F_fn_1805(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4007 = NewEnv(P0, 1);
	E4007->V[0] = C[0];
	return Call(P1->V[7], {V(K[4312]), Fn(F_fn_1806, E4007), (Add(V(A.wd_), P0->V[0]))});
}

/* line 4877 */
static FVal F_fn_1799(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E3999 = NewEnv(P0, 2);
	const FVal Q1 = AsList(C[0]);
	E3999->V[0] = ItemAt(Q1, 0);
	E3999->V[1] = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(774), E3999->V[0], E3999->V[0], Do(F_fmt, {Do(F_answer, {E3999->V[1], FObjB().Spread(Do(F_ctxOf, {Get(P->S_, A.world_)})).Set(A.w_, Get(P->S_, A.world_)).End()})}), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2420])}, {A.tip_, V(A.Remove_)}, {A.act_, Fn(F_act_119, E3999)}})}), (T1 = GetAt(P->QUESTIONS_, Get(E3999->V[1], A.ask_)), Truthy(T1) ? Do(F_html, {Tpl(775), Fn(F_fn_1801, E3999), Do(F_icon, {Get(GetAt(P->MOD_, Get(GetAt(P->QUESTIONS_, Get(E3999->V[1], A.ask_)), A.mod_)), A.icon_), V(A.s_)}), P->Sentence_, (T2 = Get(GetAt(P->QUESTIONS_, Get(E3999->V[1], A.ask_)), A.noun_), Truthy(T2) ? T2 : Get(GetAt(P->QUESTIONS_, Get(E3999->V[1], A.ask_)), A.say_)), GetAt(P->QUESTIONS_, Get(E3999->V[1], A.ask_)), E3999->V[1], Fn(F_fn_1805, E3999)}) : T1)});
}

/* line 4877 */
static FVal F_fn_1810(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& d_ = C[0];
	(T3 = (T1 = d_, T2 = Get(T1, A.words_), Truthy(T2) ? T2 : Put(T1, A.words_, NewObj())), Put(T3, P0->V[0], Obj({{A.ask_, V(A.item_count_)}, {A.item_, Do(F_money, {})}})));
	return FVal();
}

/* line 4877 */
static FVal F_fn_1809(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4011 = NewEnv(P0, 1);
	const FVal& z_ = C[0];
	E4011->V[0] = Do(F_slug, {Get(Get(z_, A.target_), A.value_)});
	if ((Is(Get(z_, A.key_), A.Enter_) && Truthy(E4011->V[0])))
	{
		Call(P0->V[0], {});
		Call(P1->V[7], {V(K[3849]), Fn(F_fn_1810, E4011)});
	}
	return FVal();
}

/* line 4877 */
static FVal F_fn_1808(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4010 = NewEnv(P0, 1);
	const FVal Q1 = C[0];
	E4010->V[0] = Get(Q1, A.close_);
	return Do(F_html, {Tpl(776), Fn(F_fn_1809, E4010)});
}

/* line 4877 */
static FVal F_fn_1807(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& ev_ = C[0];
	return Do(F_popover, {Get(ev_, A.currentTarget_), Fn(F_fn_1808, P0), Obj({{A.width_, FVal(200.)}})});
}

/* line 4878 */
static FVal F_fn_1812(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.desk_), A.shelf_, P0->V[0]);
	return FVal();
}

/* line 4878 */
static FVal F_fn_1811(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4014 = NewEnv(P0, 1);
	E4014->V[0] = C[0];
	return Call(P0->V[7], {V(K[3320]), Fn(F_fn_1812, E4014), V(A.shelf_)});
}

/* line 4878 */
static FVal F_fn_1815(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(Get(d_, A.desk_), A.frames_), P1->V[0]), A.title_, P0->V[0]);
	return FVal();
}

/* line 4878 */
static FVal F_fn_1814(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4017 = NewEnv(P0, 1);
	E4017->V[0] = C[0];
	return Call(P1->V[7], {V(K[4316]), Fn(F_fn_1815, E4017), (Add(V(A.fr_), P0->V[0]))});
}

/* line 4878 */
static FVal F_fn_1816(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(Get(d_, A.desk_), A.frames_), A.splice_, {P0->V[0], FVal(1.)});
	return FVal();
}

/* act, line 4878 */
static FVal F_act_121(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[7], {V(K[4318]), Fn(F_fn_1816, P0)});
}

/* line 4878 */
static FVal F_fn_1813(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4016 = NewEnv(P0, 1);
	const FVal& f_ = C[0];
	E4016->V[0] = C[1];
	return Do(F_html, {Tpl(777), P->Field_, Get(f_, A.id_), P->Text_, Get(f_, A.title_), Fn(F_fn_1814, E4016), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2420])}, {A.tip_, V(K[4317])}, {A.act_, Fn(F_act_121, E4016)}})}), P->Field_});
}

/* line 4879 */
static FVal F_fn_1817(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.from_), Get(P0->V[4], A.id_))));
}

/* line 4879 */
static FVal F_fn_1818(const FCall& C)
{
	const FVal& t_ = C[0];
	const FVal& i_ = C[1];
	return Arr({t_, i_});
}

/* line 4879 */
static FVal F_fn_1819(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal t_ = ItemAt(Q1, 0);
	return FVal((Same(Get(t_, A.slot_), P0->V[0])));
}

/* texts, line 4879 */
static FVal F_texts_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4022 = NewEnv(P0, 1);
	E4022->V[0] = C[0];
	return Send(Send((T1 = Get(P0->V[4], A.texts_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_1818, E4022)}), A.filter_, {Fn(F_fn_1819, E4022)});
}

/* line 4879 */
static FVal F_fn_1820(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	const FVal& d_ = C[0];
	FVal m_ = GetAt(Get(d_, A.nodes_), Get(P1->V[4], A.id_));
	(T1 = m_, T2 = Get(T1, A.texts_), Truthy(T2) ? T2 : Put(T1, A.texts_, NewArr()));
	(T3 = Get(m_, A.texts_), Send(T3, A.push_, {Obj({{A.id_, Do(F_freePart, {V(A.text_), Get(P1->V[4], A.id_), d_})}, {A.slot_, P0->V[0]}, {A.text_, V(K[5])}})}));
	return FVal();
}

/* addText, line 4879 */
static FVal F_addText_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4025 = NewEnv(P0, 1);
	E4025->V[0] = C[0];
	return Call(P0->V[7], {V(K[4319]), Fn(F_fn_1820, E4025)});
}

/* line 4880 */
static FVal F_fn_1823(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(GetAt(Get(d_, A.nodes_), Get(P3->V[4], A.id_)), A.texts_), P1->V[1]), A.text_, P0->V[0]);
	return FVal();
}

/* line 4880 */
static FVal F_fn_1822(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E4029 = NewEnv(P0, 1);
	E4029->V[0] = C[0];
	return Call(P2->V[7], {V(K[4323]), Fn(F_fn_1823, E4029), (Add(Get(P2->V[4], A.id_), P0->V[1]))});
}

/* line 4880 */
static FVal F_fn_1825(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = GetAt(Get(GetAt(Get(d_, A.nodes_), Get(P3->V[4], A.id_)), A.texts_), P1->V[1]), Put(T1, A.weight_, FVal(JsMax({0.1, Num(P0->V[0])}))));
	return FVal();
}

/* line 4880 */
static FVal F_fn_1824(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E4031 = NewEnv(P0, 1);
	E4031->V[0] = C[0];
	return Call(P2->V[7], {V(K[4326]), Fn(F_fn_1825, E4031), (Add(V(A.tw_), P0->V[1]))});
}

/* line 4880 */
static FVal F_fn_1826(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& d_ = C[0];
	Send(Get(GetAt(Get(d_, A.nodes_), Get(P2->V[4], A.id_)), A.texts_), A.splice_, {P0->V[1], FVal(1.)});
	return FVal();
}

/* act, line 4880 */
static FVal F_act_122(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[7], {V(K[4328]), Fn(F_fn_1826, P0)});
}

/* line 4880 */
static FVal F_fn_1828(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	const FVal& d_ = C[0];
	FVal o_ = GetAt(Get(GetAt(Get(d_, A.nodes_), Get(P3->V[4], A.id_)), A.texts_), P1->V[1]);
	if (Truthy(P0->V[0]))
	{
		Put(o_, A.only_when_, P0->V[0]);
	}
	else
	{
		(Del(o_, A.only_when_));
	}
	return FVal();
}

/* line 4880 */
static FVal F_fn_1827(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E4035 = NewEnv(P0, 1);
	E4035->V[0] = C[0];
	return Call(P2->V[7], {V(K[4329]), Fn(F_fn_1828, E4035), (Add(V(A.tc_), P0->V[1]))});
}

/* line 4880 */
static FVal F_fn_1829(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& L_ = C[0];
	return Do(F_html, {Tpl(782), Get(L_, A.id_), Get(L_, A.id_), P->LocCell_, Get(L_, A.id_), Obj({{A.key_, Cat({V(K[2809]), P2->V[1], V(K[27]), Get(P0->V[0], A.id_)})}, {A.text_, Get(P0->V[0], A.text_)}})});
}

/* line 4880 */
static FVal F_fn_1821(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	FEnvPtr E4028 = NewEnv(P0, 2);
	const FVal Q1 = AsList(C[0]);
	E4028->V[0] = ItemAt(Q1, 0);
	E4028->V[1] = ItemAt(Q1, 1);
	const FVal& q_ = C[1];
	return Do(F_html, {Tpl(779), Get(E4028->V[0], A.id_), P->Text_, FVal(2.), Get(E4028->V[0], A.text_), P0->V[1], P0->V[2], Fn(F_fn_1822, E4028), ((Is(Get(P1->V[4], A.picks_), A.random_) && Is(P0->V[0], A.line_)) ? Do(F_html, {Tpl(780), P->SayNum_, (T1 = Get(E4028->V[0], A.weight_), Truthy(T1) ? T1 : FVal(1.)), Fn(F_fn_1824, E4028)}) : FVal(false)), (((LenN(Call(P1->V[9], {P0->V[0]})) > 1.) || (!Is(P0->V[0], A.line_) && !Is(P0->V[0], A.button_))) ? Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2420])}, {A.tip_, V(K[4327])}, {A.act_, Fn(F_act_122, E4028)}})}) : Null), ((Truthy(P0->V[3]) && ((LenN(Call(P1->V[9], {P0->V[0]})) > 1.) || Truthy(Get(E4028->V[0], A.only_when_)))) ? Do(F_html, {Tpl(781), P->CondEdit_, Get(E4028->V[0], A.only_when_), P1->V[6], Fn(F_fn_1827, E4028)}) : Null), Send(Do(F_all, {V(A.loc_)}), A.map_, {Fn(F_fn_1829, E4028)})});
}

/* Slot, line 4880 */
static FVal F_Slot_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4027 = NewEnv(P0, 4);
	E4027->V[0] = C[0];
	E4027->V[1] = C[1];
	E4027->V[2] = C[2];
	E4027->V[3] = C[3];
	return Do(F_html, {Tpl(778), Send(Call(P0->V[9], {E4027->V[0]}), A.map_, {Fn(F_fn_1821, E4027)})});
}

/* line 4882 */
static FVal F_fn_1830(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[10], {V(A.line_)});
}

/* line 4882 */
static FVal F_fn_1831(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal a_ = ItemAt(Q1, 0);
	FVal s_ = ItemAt(Q1, 1);
	return Arr({a_, Get(s_, A.name_)});
}

/* line 4882 */
static FVal F_fn_1832(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	const FVal& v_ = C[1];
	if (!Truthy(v_))
	{
		(Del(GetAt(Get(d_, A.nodes_), Get(P0->V[4], A.id_)), A.late_));
	}
	return FVal();
}

/* line 4882 */
static FVal F_fn_1834(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal(((!Same(Get(q_, A.id_), Get(P0->V[4], A.id_))) && !Is(Get(q_, A.kind_), A.start_)));
}

/* act, line 4882 */
static FVal F_act_123(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setField, {P1->V[0], P1->V[1], (Add(P1->V[8], V(K[4351]))), Get(P0->V[0], A.id_), V(K[4352])});
}

/* line 4882 */
static FVal F_fn_1835(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	FEnvPtr E4043 = NewEnv(P0, 1);
	E4043->V[0] = C[0];
	return Obj({{A.label_, (T3 = (T2 = (T1 = Do(F_mainText, {E4043->V[0], V(A.button_)}), Truthy(T1) ? T1 : Do(F_mainText, {E4043->V[0], V(A.line_)})), IsNil(T2) ? FVal() : Send(Get(T2, A.text_), A.slice_, {FVal(0.), FVal(44.)})), Truthy(T3) ? T3 : (Add((Add(Get(GetAt(P->NODE_, Get(E4043->V[0], A.kind_)), A.label_), V(K[6]))), Get(E4043->V[0], A.id_))))}, {A.icon_, Get(GetAt(P->NODE_, Get(E4043->V[0], A.kind_)), A.icon_)}, {A.on_, FVal((Same(Get(P0->V[4], A.late_), Get(E4043->V[0], A.id_))))}, {A.act_, Fn(F_act_123, E4043)}});
}

/* line 4882 */
static FVal F_fn_1833(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& ev_ = C[0];
	return Do(F_menu, {Get(ev_, A.currentTarget_), Send(Send(Values(Get(P0->V[2], A.nodes_)), A.filter_, {Fn(F_fn_1834, P0)}), A.map_, {Fn(F_fn_1835, P0)}), Obj({{A.filter_, V(K[4353])}})});
}

/* line 4883 */
static FVal F_fn_1836(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[10], {V(A.says_)});
}

/* line 4883 */
static FVal F_fn_1837(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[10], {V(A.locked_)});
}

/* line 4884 */
static FVal F_fn_1838(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6;
	FVal a_ = (Truthy((T1 = Get(P0->V[4], A.roll_), IsNil(T1) ? FVal() : Get(T1, A.attribute_))) ? (T2 = Get(Do(F_attrOf, {Get(P->S_, A.world_), Get(Get(P->S_, A.world_), A.who_), Get(Get(P0->V[4], A.roll_), A.attribute_)}), A.value_), Truthy(T2) ? T2 : FVal(0.)) : FVal(0.));
	FVal die_ = (T4 = (T3 = Get(P0->V[4], A.roll_), IsNil(T3) ? FVal() : Get(T3, A.die_)), Truthy(T4) ? T4 : FVal(20.));
	FVal q_ = Do(F_clamp, {FVal((((Num(die_) - (Num((T6 = (T5 = Get(P0->V[4], A.roll_), IsNil(T5) ? FVal() : Get(T5, A.against_)), Truthy(T6) ? T6 : FVal(12.))) - Num(a_))) + 1.) / Num(die_))), FVal(0.), FVal(1.)});
	return Do(F_html, {Tpl(793), Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(Get(P->S_, A.world_), A.who_)}), Do(F_pct, {q_, FVal(0.)}), P->Meter_, q_});
}

/* line 4885 */
static FVal F_fn_1839(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], (Add(P0->V[8], V(K[1795]))), v_, V(K[4380])});
}

/* line 4886 */
static FVal F_fn_1840(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((!Same(Get(q_, A.id_), P0->V[1])));
}

/* line 4888 */
static FVal F_fn_1841(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& way_ = C[0];
	return Do(F_edgesFrom, {P0->V[2], Get(P0->V[4], A.id_), way_});
}

/* line 4888 */
static FVal F_fn_1843(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.dialogue_), P1->V[1], Obj({{A.edge_, Get(P0->V[0], A.id_)}, {A.sel_, NewArr()}})});
}

/* line 4888 */
static FVal F_fn_1842(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	FEnvPtr E4051 = NewEnv(P0, 1);
	E4051->V[0] = C[0];
	FVal t_ = GetAt(Get(P0->V[2], A.nodes_), Get(E4051->V[0], A.to_));
	return Do(F_html, {Tpl(797), Get(E4051->V[0], A.id_), Fn(F_fn_1843, E4051), Cat({V(K[4202]), (T2 = GetAt(P->NODE_, (T1 = t_, IsNil(T1) ? FVal() : Get(T1, A.kind_))), IsNil(T2) ? FVal() : Get(T2, A.tone_)), V(K[4203])}), Do(F_icon, {(T5 = (T4 = GetAt(P->NODE_, (T3 = t_, IsNil(T3) ? FVal() : Get(T3, A.kind_))), IsNil(T4) ? FVal() : Get(T4, A.icon_)), Truthy(T5) ? T5 : V(A.x_)), V(A.s_)}), (Truthy(t_) ? (T8 = (T7 = (T6 = Do(F_mainText, {t_, V(A.button_)}), Truthy(T6) ? T6 : Do(F_mainText, {t_, V(A.line_)})), IsNil(T7) ? FVal() : Get(T7, A.text_)), Truthy(T8) ? T8 : (Truthy(Get(t_, A.outcome_)) ? Do(F_title, {Get(t_, A.outcome_)}) : Get(GetAt(P->NODE_, Get(t_, A.kind_)), A.label_))) : t_), (Is(Get(E4051->V[0], A.way_), A.refused_) ? Do(F_html, {Tpl(798)}) : (Is(Get(E4051->V[0], A.way_), A.interrupt_) ? Do(F_html, {Tpl(799)}) : Null)), (T9 = Get(E4051->V[0], A.only_when_), Truthy(T9) ? Do(F_lamp, {Get(Do(F_judge, {Get(E4051->V[0], A.only_when_), P0->V[6]}), A.t_)}) : T9)});
}

/* line 4888 */
static FVal F_fn_1845(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal(((!Same(Get(q_, A.id_), Get(P0->V[4], A.id_))) && !Is(Get(q_, A.kind_), A.start_)));
}

/* line 4888 */
static FVal F_fn_1847(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	return Do(F_link, {d_, Get(P1->V[4], A.id_), Get(P0->V[0], A.id_), V(A.interrupt_)});
}

/* act, line 4888 */
static FVal F_act_124(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[7], {V(K[4391]), Fn(F_fn_1847, P0)});
}

/* line 4888 */
static FVal F_fn_1846(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	FEnvPtr E4055 = NewEnv(P0, 1);
	E4055->V[0] = C[0];
	return Obj({{A.label_, (T3 = (T2 = (T1 = Do(F_mainText, {E4055->V[0], V(A.button_)}), Truthy(T1) ? T1 : Do(F_mainText, {E4055->V[0], V(A.line_)})), IsNil(T2) ? FVal() : Send(Get(T2, A.text_), A.slice_, {FVal(0.), FVal(44.)})), Truthy(T3) ? T3 : Get(GetAt(P->NODE_, Get(E4055->V[0], A.kind_)), A.label_))}, {A.icon_, Get(GetAt(P->NODE_, Get(E4055->V[0], A.kind_)), A.icon_)}, {A.act_, Fn(F_act_124, E4055)}});
}

/* line 4888 */
static FVal F_fn_1844(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& ev_ = C[0];
	return Do(F_menu, {Get(ev_, A.currentTarget_), Send(Send(Values(Get(P0->V[2], A.nodes_)), A.filter_, {Fn(F_fn_1845, P0)}), A.map_, {Fn(F_fn_1846, P0)}), Obj({{A.filter_, V(K[4392])}})});
}

/* line 4889 */
static FVal F_fn_1848(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Do(F_setUi, {V(A.dialogue_), P0->V[1], Obj({{A.s_, Do(F_talkStart, {Get(P->S_, A.world_), P0->V[1], Get(Get(P->S_, A.world_), A.who_), Get(P0->V[4], A.id_)})}, {A.hist_, NewArr()}})});
	Do(F_openDock, {V(A.play_)});
	return FVal();
}

/* line 4889 */
static FVal F_fn_1849(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_dropNodes, {P0->V[1], Arr({Get(P0->V[4], A.id_)})});
}

/* TalkInspect, line 4871 */
FVal F_TalkInspect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16, T17, T18, T19;
	FEnvPtr E3964 = NewEnv(nullptr, 11);
	const FVal Q1 = C[0];
	E3964->V[0] = Get(Q1, A.kind_);
	E3964->V[1] = Get(Q1, A.id_);
	E3964->V[2] = Get(Q1, A.r_);
	E3964->V[3] = Do(F_talkUi, {E3964->V[1]});
	E3964->V[4] = ((LenN(Get(E3964->V[3], A.sel_)) == 1.) ? GetAt(Get(E3964->V[2], A.nodes_), GetAt(Get(E3964->V[3], A.sel_), 0.)) : Null);
	E3964->V[5] = (T1 = Get(E3964->V[3], A.edge_), Truthy(T1) ? Send(Get(E3964->V[2], A.edges_), A.find_, {Fn(F_fn_1773, E3964)}) : T1);
	E3964->V[6] = Obj({{A.w_, Get(P->S_, A.world_)}, {A.who_, Get(Get(P->S_, A.world_), A.who_)}});
	FVal back_ = Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[4262])}, {A.act_, Fn(F_act_115, E3964)}})});
	E3964->V[7] = Fn(F_up_7, E3964);
	if ((LenN(Get(E3964->V[3], A.sel_)) > 1.))
	{
		return Do(F_html, {Tpl(765), P->InspHead_, Do(F_icon, {V(A.fit_)}), Do(F_plural, {FVal(LenN(Get(E3964->V[3], A.sel_))), V(A.node_)}), back_, Fn(F_fn_1774, E3964), Do(F_icon, {V(A.copy_)}), Fn(F_fn_1775, E3964), Do(F_icon, {V(A.trash_)})});
	}
	if (Truthy(E3964->V[5]))
	{
		FEnvPtr E3970 = NewEnv(E3964, 3);
		E3970->V[0] = (T2 = Get(E3964->V[5], A.way_), Truthy(T2) ? T2 : V(A.next_));
		FVal sibs_ = Do(F_edgesFrom, {E3964->V[2], Get(E3964->V[5], A.from_), E3970->V[0]});
		E3970->V[1] = Send(Get(E3964->V[2], A.edges_), A.indexOf_, {E3964->V[5]});
		E3970->V[2] = Fn(F_shift_2, E3970);
		FVal name_ = Fn(F_name_2, E3970);
		return Do(F_html, {Tpl(766), P->InspHead_, Do(F_icon, {V(A.arrow_)}), Cat({V(K[4271]), Call(name_, {Get(E3964->V[5], A.to_)})}), back_, P->Section_, (Is(E3970->V[0], A.refused_) ? Do(F_html, {Tpl(767), Send(Get(GetAt(P->NODE_, Get(GetAt(Get(E3964->V[2], A.nodes_), Get(E3964->V[5], A.from_)), A.kind_)), A.label_), A.toLowerCase_, {})}) : Do(F_html, {Tpl(768), P->CondEdit_, Get(E3964->V[5], A.only_when_), E3964->V[6], Fn(F_fn_1779, E3970)})), P->Section_, ((LenN(sibs_) > 1.) ? Do(F_html, {Tpl(769), P->Section_, (T4 = (T3 = Arr({V(A.first_), V(A.second_), V(A.third_), V(A.fourth_), V(A.fifth_)}), GetAt(T3, Send(sibs_, A.indexOf_, {E3964->V[5]}))), Truthy(T4) ? T4 : (Add((Add(Send(sibs_, A.indexOf_, {E3964->V[5]}), FVal(1.))), V(A.th_)))), FVal(LenN(sibs_)), Do(F_btn, {Obj({{A.icon_, V(A.up_)}, {A.kind_, V(A.sm_)}, {A.tip_, V(A.Earlier_)}, {A.disabled_, FVal(!Truthy(Send(sibs_, A.indexOf_, {E3964->V[5]})))}, {A.act_, Fn(F_act_116, E3970)}})}), Do(F_btn, {Obj({{A.icon_, V(A.down_)}, {A.kind_, V(A.sm_)}, {A.tip_, V(A.Later_)}, {A.disabled_, FVal((Same(Send(sibs_, A.indexOf_, {E3964->V[5]}), FVal((LenN(sibs_) - 1.)))))}, {A.act_, Fn(F_act_117, E3970)}})}), P->Section_}) : FVal(false)), Fn(F_fn_1781, E3970), Do(F_icon, {V(A.trash_)})});
	}
	if (!Truthy(E3964->V[4]))
	{
		return Do(F_html, {Tpl(770), P->InspHead_, Do(F_icon, {V(A.speech_)}), Get(E3964->V[2], A.title_), P->Section_, Send(Entries((T5 = Get(E3964->V[2], A.speakers_), Truthy(T5) ? T5 : NewObj())), A.map_, {Fn(F_fn_1783, E3964)}), Fn(F_fn_1797, E3964), Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, P->Section_, P->PickF_, E3964->V[0], E3964->V[1], Arr({Arr({V(A.leader_), V(K[4299]), V(K[4300]), V(A.crown_)}), Arr({V(A.anyone_), V(A.Anybody_), V(K[4301]), V(A.bolt_)}), Arr({V(A.vote_), V(K[4302]), V(K[4303]), V(A.users_)})}), P->PickF_, E3964->V[0], E3964->V[1], Arr({Arr({V(A.end_), V(K[4304])}), Arr({V(A.continue_), V(K[4305])})}), P->Section_, P->Section_, (T7 = FVal(LenN(Keys((T6 = Get(E3964->V[2], A.words_), Truthy(T6) ? T6 : NewObj())))), Truthy(T7) ? T7 : Null), Send(Entries((T8 = Get(E3964->V[2], A.words_), Truthy(T8) ? T8 : NewObj())), A.map_, {Fn(F_fn_1799, E3964)}), Fn(F_fn_1807, E3964), Do(F_icon, {V(A.plus_), V(A.s_)}), P->Section_, P->Section_, P->Field_, P->Text_, (T10 = (T9 = Get(E3964->V[2], A.desk_), IsNil(T9) ? FVal() : Get(T9, A.shelf_)), Truthy(T10) ? T10 : V(K[5])), Fn(F_fn_1811, E3964), P->Field_, Send((T12 = (T11 = Get(E3964->V[2], A.desk_), IsNil(T11) ? FVal() : Get(T11, A.frames_)), Truthy(T12) ? T12 : NewArr()), A.map_, {Fn(F_fn_1813, E3964)}), P->Section_, P->UsesSect_, E3964->V[0], E3964->V[1]});
	}
	E3964->V[8] = (Add(V(K[1636]), Get(E3964->V[4], A.id_)));
	FVal k_ = GetAt(P->NODE_, Get(E3964->V[4], A.kind_));
	FVal outs_ = Send(Get(E3964->V[2], A.edges_), A.filter_, {Fn(F_fn_1817, E3964)});
	E3964->V[9] = Fn(F_texts_1, E3964);
	E3964->V[10] = Fn(F_addText_1, E3964);
	FVal Slot_ = Fn(F_Slot_1, E3964);
	return Do(F_html, {Tpl(783), P->InspHead_, (Is(Get(E3964->V[4], A.kind_), A.line_) ? Do(F_html, {Tpl(784), P->Face_, Get(Do(F_speakerOf, {E3964->V[2], Get(E3964->V[4], A.speaker_)}), A.face_), FVal(28.), FVal(false)}) : Do(F_html, {Tpl(785), Cat({V(K[4202]), Get(k_, A.tone_), V(K[4203])}), Do(F_icon, {Get(k_, A.icon_)})})), (Is(Get(E3964->V[4], A.kind_), A.line_) ? Get(Do(F_speakerOf, {E3964->V[2], Get(E3964->V[4], A.speaker_)}), A.name_) : Get(k_, A.label_)), (Is(Get(E3964->V[4], A.kind_), A.line_) ? V(A.Line_) : Get(k_, A.sub_)), back_, (Is(Get(E3964->V[4], A.kind_), A.line_) ? Do(F_html, {Tpl(786), P->Section_, ((LenN(Call(E3964->V[9], {V(A.line_)})) > 1.) ? FVal(LenN(Call(E3964->V[9], {V(A.line_)}))) : Null), Call(Slot_, {V(A.line_), V(A.Line_), V(K[4126]), FVal(true)}), Fn(F_fn_1830, E3964), Do(F_icon, {V(A.plus_), V(A.s_)}), ((LenN(Call(E3964->V[9], {V(A.line_)})) > 1.) ? Do(F_html, {Tpl(787), P->PickF_, E3964->V[0], E3964->V[1], (Add(E3964->V[8], V(K[4343]))), Arr({Arr({V(A.first_), V(K[4344]), V(K[4345])}), Arr({V(A.random_), V(K[4346]), V(K[4347])}), Arr({V(A.shuffle_), V(K[4348]), V(K[4349])})})}) : FVal(false)), P->Section_, P->Section_, P->PickF_, E3964->V[0], E3964->V[1], (Add(E3964->V[8], V(K[1654]))), Send(Entries((T13 = Get(E3964->V[2], A.speakers_), Truthy(T13) ? T13 : NewObj())), A.map_, {Fn(F_fn_1831, E3964)}), P->NumF_, E3964->V[0], E3964->V[1], (Add(E3964->V[8], V(K[1647]))), FVal(1.), V(A.none_), Fn(F_fn_1832, E3964), (T14 = Get(E3964->V[4], A.seconds_), Truthy(T14) ? Do(F_html, {Tpl(788), P->Field_, Fn(F_fn_1833, E3964), (Truthy(Get(E3964->V[4], A.late_)) ? (T17 = Get((T16 = Do(F_mainText, {(T15 = GetAt(Get(E3964->V[2], A.nodes_), Get(E3964->V[4], A.late_)), Truthy(T15) ? T15 : NewObj()), V(A.button_)}), Truthy(T16) ? T16 : NewObj()), A.text_), Truthy(T17) ? T17 : Get(E3964->V[4], A.late_)) : V(K[4354])), Do(F_icon, {V(A.down_)}), P->Field_}) : T14), P->Section_}) : FVal(false)), (Is(Get(E3964->V[4], A.kind_), A.option_) ? Do(F_html, {Tpl(789), P->Section_, Call(Slot_, {V(A.button_), V(A.Button_), V(K[4128])}), P->Section_, P->Section_, FVal(!Truthy(LenN(Call(E3964->V[9], {V(A.says_)})))), Call(Slot_, {V(A.says_), V(A.Spoken_), V(K[4361])}), (!Truthy(LenN(Call(E3964->V[9], {V(A.says_)}))) ? Do(F_html, {Tpl(790), Fn(F_fn_1836, E3964), Do(F_icon, {V(A.plus_), V(A.s_)})}) : FVal(false)), P->Section_, P->Section_, FVal(!Truthy(LenN(Call(E3964->V[9], {V(A.locked_)})))), Call(Slot_, {V(A.locked_), V(A.Reason_), V(K[4363])}), (!Truthy(LenN(Call(E3964->V[9], {V(A.locked_)}))) ? Do(F_html, {Tpl(791), Fn(F_fn_1837, E3964), Do(F_icon, {V(A.plus_), V(A.s_)})}) : Null), P->Section_, P->Section_, P->PickF_, E3964->V[0], E3964->V[1], (Add(E3964->V[8], V(K[4365]))), Arr({Arr({V(A.no_), V(K[4366])}), Arr({V(A.talk_), V(K[4367])}), Arr({V(A.ever_), V(K[4368])})}), P->Section_}) : FVal(false)), (Is(Get(E3964->V[4], A.kind_), A.roll_) ? Do(F_html, {Tpl(792), P->Section_, P->NumF_, E3964->V[0], E3964->V[1], (Add(E3964->V[8], V(K[4373]))), FVal(2.), FVal(100.), FVal(20.), P->RefF_, E3964->V[0], E3964->V[1], (Add(E3964->V[8], V(K[1796]))), P->NumF_, E3964->V[0], E3964->V[1], (Add(E3964->V[8], V(K[4374]))), FVal(1.), FVal(12.), Call(Fn(F_fn_1838, E3964), {}), P->Section_}) : FVal(false)), (Is(Get(E3964->V[4], A.kind_), A.step_) ? Do(F_html, {Tpl(794), P->Section_, P->PlanEdit_, (T18 = Get(E3964->V[4], A.actions_), Truthy(T18) ? T18 : NewArr()), E3964->V[6], Fn(F_fn_1839, E3964), P->Section_}) : FVal(false)), (Is(Get(E3964->V[4], A.kind_), A.call_) ? Do(F_html, {Tpl(795), P->Section_, P->RefF_, E3964->V[0], E3964->V[1], (Add(E3964->V[8], V(K[1649]))), Fn(F_fn_1840, E3964), P->Section_}) : FVal(false)), (Is(Get(E3964->V[4], A.kind_), A.end_) ? Do(F_html, {Tpl(796), P->Section_, P->TextF_, E3964->V[0], E3964->V[1], (Add(E3964->V[8], V(K[4385]))), P->Section_}) : FVal(false)), P->Section_, (T19 = FVal(LenN(outs_)), Truthy(T19) ? T19 : Null), Send(Send(Arr({V(A.next_), V(A.refused_), V(A.interrupt_)}), A.flatMap_, {Fn(F_fn_1841, E3964)}), A.map_, {Fn(F_fn_1842, E3964)}), (Is(Get(E3964->V[4], A.kind_), A.line_) ? Do(F_html, {Tpl(800), Fn(F_fn_1844, E3964), Do(F_icon, {V(A.bolt_), V(A.s_)})}) : FVal(false)), P->Section_, Fn(F_fn_1848, E3964), Do(F_icon, {V(A.play_)}), Fn(F_fn_1849, E3964), Do(F_icon, {V(A.trash_)})});
}

/* talkUi, line 4784 */
FVal F_talkUi(const FCall& C)
{
	const FVal& id_ = C[0];
	return Do(F_uiOf, {V(A.dialogue_), id_, Obj({{A.sel_, NewArr()}, {A.edge_, Null}, {A.follow_, FVal(true)}})});
}

/* speakerOf, line 4785 */
FVal F_speakerOf(const FCall& C)
{
	FVal T1, T2;
	const FVal& d_ = C[0];
	const FVal& k_ = C[1];
	return (T2 = (T1 = Get(d_, A.speakers_), IsNil(T1) ? FVal() : GetAt(T1, k_)), Truthy(T2) ? T2 : (Truthy(k_) ? Obj({{A.name_, Do(F_title, {k_})}}) : Obj({{A.name_, V(A.Narrator_)}, {A.face_, V(A.narrator_)}})));
}

/* line 4786 */
static FVal F_fn_1850(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return FVal((Same(Get(t_, A.slot_), P0->V[0])));
}

/* mainText, line 4786 */
FVal F_mainText(const FCall& C)
{
	FVal T1;
	FEnvPtr E3782 = NewEnv(nullptr, 1);
	const FVal& n_ = C[0];
	E3782->V[0] = C[1];
	return Send((T1 = Get(n_, A.texts_), Truthy(T1) ? T1 : NewArr()), A.find_, {Fn(F_fn_1850, E3782)});
}

/* newNodeId, line 4787 */
FVal F_newNodeId(const FCall& C)
{
	const FVal& d_ = C[0];
	const FVal& k_ = C[1];
	return Do(F_freePart, {V(A.node_), (Add((Add(Get(d_, A.id_), V(A.__))), k_)), d_});
}

/* newEdgeId, line 4788 */
FVal F_newEdgeId(const FCall& C)
{
	const FVal& d_ = C[0];
	return Do(F_freePart, {V(A.edge_), (Add((Add(Get(d_, A.id_), V(A._e_))), FVal((LenN(Get(d_, A.edges_)) + 1.)))), d_});
}

/* line 4798 */
static FVal F_fn_1851(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FVal((((Same(Get(e_, A.from_), P0->V[0])) && (Same(Get(e_, A.to_), P0->V[1]))) && (Same((T1 = Get(e_, A.way_), Truthy(T1) ? T1 : V(A.next_)), (Truthy(P0->V[2]) ? P0->V[2] : V(A.next_))))));
}

/* line 4798 */
static FVal F_fn_1852(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FVal(((Same(Get(e_, A.from_), P0->V[0])) && (Same((T1 = Get(e_, A.way_), Truthy(T1) ? T1 : V(A.next_)), (Truthy(P0->V[2]) ? P0->V[2] : V(A.next_))))));
}

/* link, line 4798 */
FVal F_link(const FCall& C)
{
	FVal T1;
	FEnvPtr E3789 = NewEnv(nullptr, 3);
	const FVal& d_ = C[0];
	E3789->V[0] = C[1];
	E3789->V[1] = C[2];
	E3789->V[2] = C[3];
	if (Truthy(Send(Get(d_, A.edges_), A.some_, {Fn(F_fn_1851, E3789)})))
	{
		return FVal();
	}
	(T1 = Get(d_, A.edges_), Send(T1, A.push_, {FObjB().Set(A.id_, Do(F_newEdgeId, {d_})).Set(A.from_, E3789->V[0]).Set(A.to_, E3789->V[1]).Set(A.sort_, FVal(LenN(Send(Get(d_, A.edges_), A.filter_, {Fn(F_fn_1852, E3789)})))).Spread(((Truthy(E3789->V[2]) && !Is(E3789->V[2], A.next_)) ? Obj({{A.way_, E3789->V[2]}}) : NewObj())).Spread((Is(E3789->V[2], A.interrupt_) ? Obj({{A.only_when_, FObjB().Set(A.ask_, V(A.rule_fact_)).Spread(Do(F_fit, {Get(Get(P->QUESTIONS_, A.rule_fact_), A.def_)})).End()}}) : NewObj())).End()}));
	return FVal();
}

/* act, line 4870 */
static FVal F_act_125(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.s_, GetAt(Get(P0->V[1], A.hist_), (LenN(Get(P0->V[1], A.hist_)) - 1.))}, {A.hist_, Send(Get(P0->V[1], A.hist_), A.slice_, {FVal(0.), FVal((-1.))})}, {A.votes_, NewObj()}})});
}

/* act, line 4870 */
static FVal F_act_126(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.s_, Do(F_talkStart, {Get(P->S_, A.world_), P0->V[0], Get(Get(P->S_, A.world_), A.who_)})}, {A.hist_, NewArr()}, {A.votes_, NewObj()}})});
}

/* act, line 4870 */
static FVal F_act_127(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.dialogue_), P0->V[0], Obj({{A.follow_, FVal(!Truthy(Get(P0->V[1], A.follow_)))}})});
}

/* playTools, line 4870 */
FVal F_playTools(const FCall& C)
{
	FVal T1;
	FEnvPtr E3960 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	E3960->V[0] = Get(Q1, A.id_);
	E3960->V[1] = Do(F_talkUi, {E3960->V[0]});
	return (Truthy(Get(E3960->V[1], A.s_)) ? Do(F_html, {Tpl(801), Do(F_btn, {Obj({{A.icon_, V(A.back_)}, {A.label_, V(K[4393])}, {A.kind_, V(K[2420])}, {A.disabled_, FVal(!Truthy(LenN((T1 = Get(E3960->V[1], A.hist_), Truthy(T1) ? T1 : NewArr()))))}, {A.act_, Fn(F_act_125, E3960)}})}), Do(F_btn, {Obj({{A.icon_, V(A.refresh_)}, {A.label_, V(A.Restart_)}, {A.kind_, V(K[2420])}, {A.act_, Fn(F_act_126, E3960)}})}), Do(F_btn, {Obj({{A.icon_, V(A.eye_)}, {A.tip_, V(K[4394])}, {A.kind_, V(K[2420])}, {A.on_, Get(E3960->V[1], A.follow_)}, {A.act_, Fn(F_act_127, E3960)}})})}) : Null);
}

/* views, line 4891 */
static FVal F_views_5(const FCall& C)
{
	return Arr({Arr({V(A.graph_), V(A.Graph_), V(A.graph_)}), Arr({V(A.script_), V(A.Script_), V(A.scroll_), V(K[4395])})});
}

/* Stage, line 4891 */
static FVal F_Stage_2(const FCall& C)
{
	const FVal& p_ = C[0];
	return (Is(Get(p_, A.view_), A.script_) ? Do(F_html, {Tpl(802), P->TalkScript_, p_}) : Do(F_html, {Tpl(803), P->TalkGraph_, p_}));
}

/* dock, line 4891 */
static FVal F_dock_4(const FCall& C)
{
	return Arr({Arr({V(A.play_), V(A.Play_), V(A.play_), P->PlayTab_, P->playTools_})});
}

/* line 4891 */
static FVal F_fn_1853(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	return (T1 = GetAt(P->BOARDS_, (Add(V(K[4145]), Get(P0->V[0], A.id_)))), IsNil(T1) ? FVal() : (!CanSend(T1, A.reveal_) ? FVal() : Send(T1, A.reveal_, {P0->V[1]})));
}

/* reveal, line 4891 */
static FVal F_reveal_3(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E4063 = NewEnv(nullptr, 2);
	E4063->V[0] = C[0];
	E4063->V[1] = (T1 = Send(Rx(64), A.exec_, {Get(E4063->V[0], A.path_)}), IsNil(T1) ? FVal() : GetAt(T1, FVal(1.)));
	FVal e_ = (T2 = Send(Rx(66), A.exec_, {Get(E4063->V[0], A.path_)}), IsNil(T2) ? FVal() : GetAt(T2, FVal(1.)));
	if (Truthy(E4063->V[1]))
	{
		Do(F_setUi, {V(A.dialogue_), Get(E4063->V[0], A.id_), Obj({{A.sel_, Arr({E4063->V[1]})}, {A.edge_, Null}})});
		Call(W.setTimeout_, {Fn(F_fn_1853, E4063), FVal(60.)});
	}
	else
	{
		if (Truthy(e_))
		{
			Do(F_setUi, {V(A.dialogue_), Get(E4063->V[0], A.id_), Obj({{A.edge_, (T3 = Do(F_rec, {V(A.dialogue_), Get(E4063->V[0], A.id_)}), IsNil(T3) ? FVal() : (T4 = GetAt(Get(T3, A.edges_), e_), IsNil(T4) ? FVal() : Get(T4, A.id_)))}, {A.sel_, NewArr()}})});
		}
	}
	return FVal();
}

void Hoist_Dialogue()
{
	P->makeNode_ = Fn(F_makeNode, nullptr);
	P->dropNodes_ = Fn(F_dropNodes, nullptr);
	P->copyNodes_ = Fn(F_copyNodes, nullptr);
	P->arrange_ = Fn(F_arrange, nullptr);
	P->NodeCard_ = Fn(F_NodeCard, nullptr);
	P->TalkGraph_ = Fn(F_TalkGraph, nullptr);
	P->TalkScript_ = Fn(F_TalkScript, nullptr);
	P->PlayTab_ = Fn(F_PlayTab, nullptr);
	P->TalkInspect_ = Fn(F_TalkInspect, nullptr);
}

#pragma optimize("", off)
void Main_Dialogue()
{
	{
		P->talkUi_ = Fn(F_talkUi, nullptr);
		P->speakerOf_ = Fn(F_speakerOf, nullptr);
		P->mainText_ = Fn(F_mainText, nullptr);
		P->newNodeId_ = Fn(F_newNodeId, nullptr);
		P->newEdgeId_ = Fn(F_newEdgeId, nullptr);
		P->link_ = Fn(F_link, nullptr);
		P->playTools_ = Fn(F_playTools, nullptr);
		Do(F_studio, {V(A.dialogue_), Obj({{A.views_, Fn(F_views_5, nullptr)}, {A.Stage_, Fn(F_Stage_2, nullptr)}, {A.Inspect_, P->TalkInspect_}, {A.dockUp_, FVal(true)}, {A.dockH_, FVal(296.)}, {A.dock_, Fn(F_dock_4, nullptr)}, {A.reveal_, Fn(F_reveal_3, nullptr)}})});
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
