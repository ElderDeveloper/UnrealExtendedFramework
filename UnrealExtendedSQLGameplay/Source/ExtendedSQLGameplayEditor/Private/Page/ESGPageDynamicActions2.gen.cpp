// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 3868 */
static FVal F_fn_2183(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	if (Is(Get(s_, A.type_), A.channel_))
	{
		(P0->V[0] = FVal(true));
	}
	return FVal();
}

/* heldAt, line 3866 */
FVal F_heldAt(const FCall& C)
{
	FEnvPtr E4555 = NewEnv(nullptr, 1);
	const FVal& r_ = C[0];
	if (!Is(Get(r_, A.gesture_), A.hold_))
	{
		return Null;
	}
	E4555->V[0] = FVal(false);
	double at_ = 0.;
	Do(F_walkSteps, {Get(r_, A.steps_), Fn(F_fn_2183, E4555)});
	if (Truthy(E4555->V[0]))
	{
		return Null;
	}
	{
		double i_ = 0.;
		for (; (i_ < LenN(Get(r_, A.steps_))); void((i_++)))
		{
			FVal t_ = Get(GetAt(Get(r_, A.steps_), i_), A.type_);
			if ((Is(t_, A.wait_) || Is(t_, A.target_)))
			{
				(at_ = (i_ + 1.));
			}
			else
			{
				if (!Is(t_, A.charge_))
				{
					break;
				}
			}
		}
	}
	return FVal(at_);
}

/* line 3877 */
static FVal F_fn_2184(const FCall& C)
{
	const FVal& l_ = C[0];
	return GetAt(l_, 0.);
}

/* line 3877 */
static FVal F_fn_2185(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal n_ = ItemAt(Q1, 1);
	return FVal((Gt(n_, 0.)));
}

/* line 3877 */
static FVal F_fn_2186(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal m_ = ItemAt(Q1, 0);
	FVal n_ = ItemAt(Q1, 1);
	return Obj({{A.m_, Do(F_rec, {V(A.modifier_), m_})}, {A.n_, n_}});
}

/* line 3877 */
static FVal F_fn_2187(const FCall& C)
{
	const FVal& x_ = C[0];
	return Get(x_, A.m_);
}

/* line 3877 */
static FVal F_fn_2188(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	double D1 = 0;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return (T4 = (T1 = FVal((D1 = Num(Send(P0->V[2], A.indexOf_, {Get(Get(a_, A.m_), A.layer_)})), D1 - Num(Send(P0->V[2], A.indexOf_, {Get(Get(b_, A.m_), A.layer_)})))), Truthy(T1) ? T1 : FVal((Num((T2 = Get(Get(a_, A.m_), A.priority_), Truthy(T2) ? T2 : FVal(0.))) - Num((T3 = Get(Get(b_, A.m_), A.priority_), Truthy(T3) ? T3 : FVal(0.)))))), Truthy(T4) ? T4 : FVal(((Lt(Get(Get(a_, A.m_), A.id_), Get(Get(b_, A.m_), A.id_))) ? (-1.) : 1.)));
}

/* line 3879 */
static FVal F_fn_2189(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& s_ = C[0];
	Put(s_, A.by_, P0->V[0]);
	if (Truthy(Get(s_, A.params_)))
	{
		for (FKeyIter Q1(Get(s_, A.params_)); Q1.Next();)
		{
			FVal k_ = Q1.Value;
			{
				if (Truthy(Do(F_isObj, {GetAt(Get(s_, A.params_), k_)})))
				{
					(T1 = Get(s_, A.params_), Put(T1, k_, Do(F_tidy, {Do(F_perStack, {GetAt(Get(s_, A.params_), k_), GetAt(P1->V[0], P0->V[0])})})));
				}
			}
		}
	}
	return FVal();
}

/* freshen, line 3879 */
static FVal F_freshen_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4566 = NewEnv(P0, 1);
	const FVal& node_ = C[0];
	E4566->V[0] = C[1];
	Do(F_walkSteps, {Arr({node_}), Fn(F_fn_2189, E4566)});
	return node_;
}

/* line 3881 */
static FVal F_fn_2190(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	if (Truthy(Do(F_hits, {s_, P0->V[1]})))
	{
		(P0->V[0] = FVal(true));
	}
	return FVal();
}

/* line 3885 */
static FVal F_fn_2191(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FVal T1;
	const FVal& s_ = C[0];
	const FVal& p_ = C[1];
	const FVal& list_ = C[2];
	if ((Truthy(Do(F_hits, {s_, (T1 = Get(P1->V[0], A.target_), Truthy(T1) ? T1 : NewObj())})) && !(Is(Get(P1->V[0], A.op_), A.child_) && (Same(Get(s_, A.by_), Get(P3->V[0], A.id_))))))
	{
		Send(P0->V[0], A.push_, {Arr({s_, list_})});
	}
	return FVal();
}

/* line 3887 */
static FVal F_fn_2192(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& z_ = C[0];
	return (Is(z_, A.x24wrapped_) ? P1->V[0] : (void(Call(P0->V[0], {z_})), z_));
}

/* put, line 3887 */
static FVal F_put_12(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	Put(q_, A.run_, Send(Get(q_, A.run_), A.map_, {Fn(F_fn_2192, P0)}));
	return FVal();
}

/* line 3890 */
static FVal F_fn_2193(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& e_ = C[0];
	return FVal((Same(Get(e_, A.key_), Get(Get(P2->V[0], A.entry_), A.key_))));
}

/* line 3890 */
static FVal F_fn_2194(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FEnv* const P4 = P3->Up;
	FEnv* const P5 = P4->Up;
	const FVal& q_ = C[0];
	return Call(P5->V[3], {q_, Get(P4->V[0], A.id_)});
}

/* line 3891 */
static FVal F_fn_2195(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& e_ = C[0];
	return FVal((Same(Get(e_, A.key_), Get(P2->V[0], A.entry_key_))));
}

/* line 3895 */
static FVal F_fn_2196(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2, T3, T4;
	const FVal& s_ = C[0];
	if (((!Truthy(Do(F_hits, {s_, (T1 = Get(P1->V[1], A.target_), Truthy(T1) ? T1 : NewObj())})) || !IsType((T2 = Get(s_, A.params_), IsNil(T2) ? FVal() : GetAt(T2, Get(P1->V[1], A.field_))), A.number_)) || Truthy(Get(s_, A.by_))))
	{
		return FVal();
	}
	FVal b_ = GetAt(Get(s_, A.params_), Get(P1->V[1], A.field_));
	FVal a_ = Do(F_tidy, {(Is(Get(P1->V[1], A.how_), A.multiply_) ? FVal((Num(b_) * Num(P0->V[0]))) : (Is(Get(P1->V[1], A.how_), A.set_) ? P0->V[0] : (Add(b_, P0->V[0]))))});
	if ((Same(a_, b_)))
	{
		return FVal();
	}
	Put(s_, A.was_, FObjB().Spread(Get(s_, A.was_)).SetAt(Get(P1->V[1], A.field_), (T4 = (T3 = Get(s_, A.was_), IsNil(T3) ? FVal() : GetAt(T3, Get(P1->V[1], A.field_))), IsNil(T4) ? b_ : T4)).End());
	Put(Get(s_, A.params_), Get(P1->V[1], A.field_), a_);
	(P0->V[1] = FVal(true));
	Send(P2->V[1], A.push_, {Obj({{A.m_, Get(P1->V[0], A.id_)}, {A.op_, V(A.stat_)}, {A.text_, Cat({Do(F_title, {Get(P1->V[1], A.field_)}), V(K[4893]), Do(F_words, {Get(s_, A.id_)}), V(K[1433])})}, {A.a_, b_}, {A.b_, a_}})});
	return FVal();
}

/* line 3895 */
static FVal F_fn_2197(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& l_ = C[0];
	return FVal((Same(Get(l_, A.m_), Get(P1->V[0], A.id_))));
}

/* line 3896 */
static FVal F_fn_2198(const FCall& C)
{
	const FVal& q_ = C[0];
	return FObjB().Spread(q_).Set(A.count_, FVal(0.)).End();
}

/* compileAction, line 3876 */
FVal F_compileAction(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E4560 = NewEnv(nullptr, 4);
	const FVal& r_ = C[0];
	E4560->V[0] = C[1];
	FVal steps_ = Do(F_clone, {Get(r_, A.steps_)});
	FVal cut_ = Do(F_heldAt, {r_});
	E4560->V[1] = NewArr();
	FVal skipped_ = NewObj();
	FVal rules_ = NewArr();
	E4560->V[2] = Send(P->LAYERS_, A.map_, {Fn(F_fn_2184, E4560)});
	FVal mods_ = Send(Send(Send(Send(Entries(E4560->V[0]), A.filter_, {Fn(F_fn_2185, E4560)}), A.map_, {Fn(F_fn_2186, E4560)}), A.filter_, {Fn(F_fn_2187, E4560)}), A.sort_, {Fn(F_fn_2188, E4560)});
	FVal nums_ = NewArr();
	if (!IsNull(cut_))
	{
		Send(steps_, A.splice_, {cut_, FVal(0.), Obj({{A.id_, V(A.let_go_)}, {A.type_, V(A.held_)}})});
	}
	E4560->V[3] = Fn(F_freshen_1, E4560);
	for (FIter Q1(mods_); Q1.Next();)
	{
		FEnvPtr E4569 = NewEnv(E4560, 1);
		const FVal Q2 = Q1.Value;
		E4569->V[0] = Get(Q2, A.m_);
		FVal n_ = Get(Q2, A.n_);
		{
			FEnvPtr E4570 = NewEnv(E4569, 2);
			E4570->V[0] = FVal(false);
			E4570->V[1] = (T1 = Get(E4569->V[0], A.applies_), Truthy(T1) ? T1 : NewObj());
			Do(F_walkSteps, {steps_, Fn(F_fn_2190, E4570)});
			if (!Truthy(E4570->V[0]))
			{
				(T2 = Get(E4569->V[0], A.id_), Put(skipped_, T2, (Is(Get(E4570->V[1], A.type_), A.pool_) ? V(K[4881]) : (Is(Get(E4570->V[1], A.type_), A.send_) ? V(K[4882]) : (Is(Get(E4570->V[1], A.type_), A.target_) ? V(K[4883]) : (Truthy(Get(E4570->V[1], A.tag_)) ? Cat({V(K[4884]), Do(F_words, {Get(E4570->V[1], A.tag_)})}) : V(K[4885])))))));
				continue;
			}
			for (FIter Q3(Get(E4569->V[0], A.ops_)); Q3.Next();)
			{
				FEnvPtr E4573 = NewEnv(E4570, 1);
				E4573->V[0] = Q3.Value;
				{
					FEnvPtr E4574 = NewEnv(E4573, 1);
					if (Is(Get(E4573->V[0], A.op_), A.stat_))
					{
						Send(nums_, A.push_, {Obj({{A.m_, E4569->V[0]}, {A.n_, n_}, {A.o_, E4573->V[0]}})});
						continue;
					}
					if (Is(Get(E4573->V[0], A.op_), A.rule_))
					{
						Send(rules_, A.push_, {Obj({{A.by_, Get(E4569->V[0], A.id_)}, {A.on_, Get(E4573->V[0], A.on_)}, {A.every_, FVal(JsMax({1., JsRound(Num(Do(F_perStack, {(T3 = Get(E4573->V[0], A.every_), IsNil(T3) ? FVal(1.) : T3), n_})))}))}, {A.node_, Call(E4560->V[3], {Do(F_clone, {Get(E4573->V[0], A.node_)}), Get(E4569->V[0], A.id_)})}, {A.count_, FVal(0.)}})});
						Send(E4560->V[1], A.push_, {Obj({{A.m_, Get(E4569->V[0], A.id_)}, {A.op_, V(A.rule_)}, {A.text_, Cat({V(K[1726]), ((Same(Do(F_perStack, {(T4 = Get(E4573->V[0], A.every_), IsNil(T4) ? FVal(1.) : T4), n_}), FVal(1.))) ? V(K[5]) : (Add(Do(F_perStack, {Get(E4573->V[0], A.every_), n_}), V(K[1513])))), Do(F_words, {Get(E4573->V[0], A.on_)}), V(K[458]), Send(Get(GetAt(P->STEP_, Get(Get(E4573->V[0], A.node_), A.type_)), A.label_), A.toLowerCase_, {})})}})});
						continue;
					}
					E4574->V[0] = NewArr();
					Do(F_walkSteps, {steps_, Fn(F_fn_2191, E4574)});
					for (FIter Q4(E4574->V[0]); Q4.Next();)
					{
						FEnvPtr E4578 = NewEnv(E4574, 1);
						const FVal Q5 = AsList(Q4.Value);
						E4578->V[0] = ItemAt(Q5, 0);
						FVal list_ = ItemAt(Q5, 1);
						FVal i_ = Send(list_, A.indexOf_, {E4578->V[0]});
						if ((Lt(i_, 0.)))
						{
							continue;
						}
						if (Is(Get(E4573->V[0], A.op_), A.wrap_))
						{
							FEnvPtr E4580 = NewEnv(E4578, 1);
							FVal w_ = Call(E4560->V[3], {Do(F_clone, {Get(E4573->V[0], A.node_)}), Get(E4569->V[0], A.id_)});
							E4580->V[0] = Fn(F_put_12, E4580);
							Call(E4580->V[0], {w_});
							Put(list_, i_, w_);
							Send(E4560->V[1], A.push_, {Obj({{A.m_, Get(E4569->V[0], A.id_)}, {A.op_, V(A.wrap_)}, {A.text_, Cat({V(K[4886]), Do(F_words, {Get(E4578->V[0], A.id_)}), V(K[1433])})}})});
						}
						if (Is(Get(E4573->V[0], A.op_), A.child_))
						{
							Send(list_, A.splice_, {(Add(i_, FVal(1.))), FVal(0.), Call(E4560->V[3], {Do(F_clone, {Get(E4573->V[0], A.node_)}), Get(E4569->V[0], A.id_)})});
							Send(E4560->V[1], A.push_, {Obj({{A.m_, Get(E4569->V[0], A.id_)}, {A.op_, V(A.child_)}, {A.text_, Cat({V(K[4887]), Do(F_words, {Get(E4578->V[0], A.id_)}), V(K[1433])})}})});
						}
						if (Is(Get(E4573->V[0], A.op_), A.replace_))
						{
							FVal q_ = Call(E4560->V[3], {Do(F_clone, {Get(E4573->V[0], A.node_)}), Get(E4569->V[0], A.id_)});
							Put(q_, A.id_, Get(E4578->V[0], A.id_));
							Put(list_, i_, q_);
							Send(E4560->V[1], A.push_, {Obj({{A.m_, Get(E4569->V[0], A.id_)}, {A.op_, V(A.replace_)}, {A.text_, Cat({V(K[4888]), Do(F_words, {Get(E4578->V[0], A.id_)}), V(K[1433])})}})});
						}
						if (Is(Get(E4573->V[0], A.op_), A.entry_))
						{
							if (!Truthy(Send(Get(E4578->V[0], A.entries_), A.some_, {Fn(F_fn_2193, E4578)})))
							{
								FVal e_ = Do(F_clone, {Get(E4573->V[0], A.entry_)});
								Put(e_, A.by_, Get(E4569->V[0], A.id_));
								Send(Get(e_, A.run_), A.forEach_, {Fn(F_fn_2194, E4578)});
								Send(Get(E4578->V[0], A.entries_), A.push_, {e_});
								Send(E4560->V[1], A.push_, {Obj({{A.m_, Get(E4569->V[0], A.id_)}, {A.op_, V(A.entry_)}, {A.text_, Cat({V(K[4889]), Do(F_words, {Get(Get(E4573->V[0], A.entry_), A.key_)}), V(K[4890])})}})});
							}
						}
						if (Is(Get(E4573->V[0], A.op_), A.weight_))
						{
							FVal e_ = Send(Get(E4578->V[0], A.entries_), A.find_, {Fn(F_fn_2195, E4578)});
							if (!Truthy(e_))
							{
								(T5 = Get(E4569->V[0], A.id_), Put(skipped_, T5, Cat({V(K[4891]), Do(F_words, {Get(E4573->V[0], A.entry_key_)})})));
								continue;
							}
							FVal b_ = Get(e_, A.weight_);
							Put(e_, A.weight_, Do(F_tidy, {Do(F_perStack, {Get(E4573->V[0], A.to_), n_})}));
							Put(e_, A.was_, FObjB().Spread(Get(e_, A.was_)).Set(A.weight_, b_).End());
							Send(E4560->V[1], A.push_, {Obj({{A.m_, Get(E4569->V[0], A.id_)}, {A.op_, V(A.weight_)}, {A.text_, Cat({Do(F_title, {Get(E4573->V[0], A.entry_key_)}), V(K[4892])})}, {A.a_, b_}, {A.b_, Get(e_, A.weight_)}})});
						}
					}
				}
			}
		}
	}
	for (FIter Q6(nums_); Q6.Next();)
	{
		FEnvPtr E4592 = NewEnv(E4560, 2);
		const FVal Q7 = Q6.Value;
		E4592->V[0] = Get(Q7, A.m_);
		FVal n_ = Get(Q7, A.n_);
		E4592->V[1] = Get(Q7, A.o_);
		{
			FEnvPtr E4593 = NewEnv(E4592, 2);
			E4593->V[0] = Do(F_perStack, {Obj({{A.base_, Get(E4592->V[1], A.base_)}, {A.per_stack_, Get(E4592->V[1], A.per_stack_)}, {A.least_, Get(E4592->V[1], A.least_)}}), n_});
			E4593->V[1] = FVal(false);
			Do(F_walkSteps, {steps_, Fn(F_fn_2196, E4593)});
			if ((!Truthy(E4593->V[1]) && !Truthy(Send(E4560->V[1], A.some_, {Fn(F_fn_2197, E4593)}))))
			{
				Put(skipped_, Get(E4592->V[0], A.id_), V(K[4894]));
			}
		}
	}
	return Obj({{A.steps_, steps_}, {A.log_, E4560->V[1]}, {A.skipped_, skipped_}, {A.rules_, rules_}, {A.hash_, Send((Add(V(K[4895]), Send(Do(F_hash32, {JsonText(Arr({steps_, Send(rules_, A.map_, {Fn(F_fn_2198, E4560)})}))}), A.toString_, {FVal(16.)}))), A.slice_, {FVal((-8.))})}});
}

/* count, line 3901 */
static FVal F_count_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& k_ = C[0];
	return Put(P0->V[5], k_, (Add((T1 = GetAt(P0->V[5], k_), Truthy(T1) ? T1 : FVal(0.)), FVal(1.))));
}

/* react, line 3902 */
static FVal F_react_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& s_ = C[0];
	for (FIter Q1(P0->V[4]); Q1.Next();)
	{
		FVal q_ = Q1.Value;
		{
			if ((Truthy(Send((T1 = Get(s_, A.tags_), Truthy(T1) ? T1 : NewArr()), A.includes_, {Get(q_, A.on_)})) || (Same(Get(s_, A.type_), Get(q_, A.on_)))))
			{
				if (((Mod(Num(Call(P0->V[7], {(Add((Add((Add(V(K[4896]), Get(q_, A.by_))), V(K[31]))), Get(q_, A.on_)))})), Num(Get(q_, A.every_)))) == 0.))
				{
					Call(P0->V[9], {Arr({Get(q_, A.node_)}), FVal(true)});
				}
			}
		}
	}
	return FVal();
}

/* put, line 3903 */
static FVal F_put_13(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& what_ = C[0];
	const FVal& o_ = C[1];
	return Send(P1->V[1], A.push_, {FObjB().Set(A.t_, Get(P1->V[6], A.t_)).Set(A.id_, Get(P0->V[0], A.id_)).Set(A.type_, Get(P0->V[0], A.type_)).Set(A.by_, Get(P0->V[0], A.by_)).Set(A.what_, what_).Spread(o_).End()});
}

/* line 3914 */
static FVal F_fn_2199(const FCall& C)
{
	const FVal& e_ = C[0];
	return Get(e_, A.weight_);
}

/* go1, line 3903 */
static FVal F_go1_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16, T17, T18, T19, T20, T21;
	double D1 = 0;
	const FVal& list_ = C[0];
	for (FIter Q1((Truthy(list_) ? list_ : NewArr())); Q1.Next();)
	{
		FEnvPtr E4603 = NewEnv(P0, 1);
		E4603->V[0] = Q1.Value;
		if (Truthy(Get(P0->V[6], A.denied_)))
		{
			return FVal();
		}
		FVal p_ = (T1 = Get(E4603->V[0], A.params_), Truthy(T1) ? T1 : NewObj());
		FVal put_ = Fn(F_put_13, E4603);
		if (Is(Get(E4603->V[0], A.type_), A.wait_))
		{
			Send(P0->V[1], A.push_, {Obj({{A.t_, Get(P0->V[6], A.t_)}, {A.b_, (Add(Get(P0->V[6], A.t_), Get(p_, A.seconds_)))}, {A.id_, Get(E4603->V[0], A.id_)}, {A.type_, V(A.wait_)}, {A.what_, Do(F_words, {Get(E4603->V[0], A.id_)})}, {A.by_, Get(E4603->V[0], A.by_)}})});
			Put(P0->V[6], A.t_, Do(F_tidy, {(Add(Get(P0->V[6], A.t_), Get(p_, A.seconds_)))}));
		}
		else
		{
			if (Is(Get(E4603->V[0], A.type_), A.charge_))
			{
				if ((Lt(Get(P0->V[6], A.energy_), Get(p_, A.amount_))))
				{
					Call(put_, {Cat({V(K[1408]), Do(F_fmt, {Get(p_, A.amount_)}), V(K[6]), (T2 = Do(F_rec, {V(A.attribute_), Get(p_, A.attribute_)}), IsNil(T2) ? FVal() : Send(Get(T2, A.title_), A.toLowerCase_, {}))}), Obj({{A.bad_, FVal(true)}})});
					Put(P0->V[6], A.denied_, FVal(true));
					return FVal();
				}
				(T3 = P0->V[6], T4 = Get(T3, A.energy_), Put(T3, A.energy_, FVal(Num(T4) - Num(Get(p_, A.amount_)))));
				(T5 = P0->V[6], T6 = Get(T5, A.paid_), Put(T5, A.paid_, Add(T6, Get(p_, A.amount_))));
				Call(put_, {Cat({V(K[25]), Do(F_fmt, {Get(p_, A.amount_)}), V(K[6]), (T7 = Do(F_rec, {V(A.attribute_), Get(p_, A.attribute_)}), IsNil(T7) ? FVal() : Send(Get(T7, A.title_), A.toLowerCase_, {}))}), Obj({{A.e_, Get(P0->V[6], A.energy_)}, {A.cost_, Get(p_, A.amount_)}})});
			}
			else
			{
				if (Is(Get(E4603->V[0], A.type_), A.held_))
				{
					FVal up_ = (T8 = Get(P0->V[0], A.hold_), IsNil(T8) ? Get(P0->V[6], A.t_) : T8);
					if ((Lt(up_, (Num(Get(P0->V[6], A.t_)) - 1e-09))))
					{
						{
							double i_ = (LenN(P0->V[1]) - 1.);
							for (; (i_ >= 0.); void((i_--)))
							{
								if ((Gt(Get(GetAt(P0->V[1], i_), A.t_), up_)))
								{
									const FVal Q2 = Send(P0->V[1], A.splice_, {FVal(i_), FVal(1.)});
									const FVal Q3 = AsList(Q2);
									FVal e_ = ItemAt(Q3, 0);
									if (Truthy(Get(e_, A.cost_)))
									{
										(T9 = P0->V[6], T10 = Get(T9, A.energy_), Put(T9, A.energy_, Add(T10, Get(e_, A.cost_))));
										(T11 = P0->V[6], T12 = Get(T11, A.paid_), Put(T11, A.paid_, FVal(Num(T12) - Num(Get(e_, A.cost_)))));
									}
								}
							}
						}
						Put(P0->V[6], A.t_, up_);
						Call(put_, {V(K[4897]), Obj({{A.bad_, FVal(true)}})});
						Put(P0->V[6], A.denied_, FVal(true));
						return FVal();
					}
					Put(P0->V[6], A.t_, up_);
					Call(put_, {V(K[4898])});
				}
				else
				{
					if (Is(Get(E4603->V[0], A.type_), A.give_))
					{
						(T13 = Get(p_, A.item_), Put(P0->V[2], T13, (T15 = (T14 = GetAt(P0->V[2], Get(p_, A.item_)), Truthy(T14) ? T14 : FVal(0.)), Add(T15, FVal(JsMax({0., JsRound(Num(Get(p_, A.amount_)))}))))));
						Call(put_, {Cat({V(K[28]), Do(F_fmt, {FVal(JsRound(Num(Get(p_, A.amount_))))}), V(K[6]), (T16 = Do(F_rec, {V(A.item_), Get(p_, A.item_)}), IsNil(T16) ? FVal() : Get(T16, A.title_))}), Obj({{A.item_, Get(p_, A.item_)}})});
						Call(P0->V[8], {E4603->V[0]});
					}
					else
					{
						if (Is(Get(E4603->V[0], A.type_), A.target_))
						{
							Put(P0->V[6], A.targets_, FVal(JsMin({Num(Get(p_, A.count_)), Num((T17 = Get(P0->V[0], A.near_), IsNil(T17) ? FVal(2.) : T17))})));
							Call(put_, {Cat({Get(P0->V[6], A.targets_), V(K[1423]), Get(p_, A.count_), V(K[6]), Get(p_, A.who_)})});
						}
						else
						{
							if (Is(Get(E4603->V[0], A.type_), A.effect_))
							{
								FVal n_ = (Is(Get(p_, A.whom_), K[1756]) ? Get(P0->V[6], A.targets_) : FVal(1.));
								{
									double i_ = 0.;
									for (; (Lt(i_, n_)); void((i_++)))
									{
										Call(put_, {Cat({(T18 = Do(F_rec, {V(A.effect_), Get(p_, A.effect_)}), IsNil(T18) ? FVal() : Get(T18, A.title_)), ((Gt(n_, 1.)) ? (Add(V(K[6]), FVal((i_ + 1.)))) : V(K[5]))}), Obj({{A.effect_, Get(p_, A.effect_)}})});
									}
								}
								Call(P0->V[8], {E4603->V[0]});
							}
							else
							{
								if (Is(Get(E4603->V[0], A.type_), A.send_))
								{
									Call(put_, {Cat({Do(F_title, {Get(p_, A.message_)}), V(K[1214]), Do(F_placeName, {Get(p_, A.place_)})})});
									Call(P0->V[8], {E4603->V[0]});
								}
								else
								{
									if (Is(Get(E4603->V[0], A.type_), A.note_))
									{
										Call(put_, {(T20 = (T19 = Do(F_rec, {V(A.event_), Get(p_, A.event_)}), IsNil(T19) ? FVal() : Get(T19, A.title_)), Truthy(T20) ? T20 : Get(p_, A.event_))});
									}
									else
									{
										if (Is(Get(E4603->V[0], A.type_), A.repeat_))
										{
											{
												double i_ = 0.;
												for (; (D1 = i_, D1 < JsMin({20., Num(Get(p_, A.times_))})); void((i_++)))
												{
													if (Truthy(i_))
													{
														Put(P0->V[6], A.t_, Do(F_tidy, {(Add(Get(P0->V[6], A.t_), FVal(0.16)))}));
													}
													Call(P0->V[9], {Get(E4603->V[0], A.run_)});
												}
											}
										}
										else
										{
											if (Is(Get(E4603->V[0], A.type_), A.every_))
											{
												if (((Mod(Num(Call(P0->V[7], {Get(E4603->V[0], A.id_)})), Num(Get(p_, A.n_)))) == 0.))
												{
													Call(P0->V[9], {Get(E4603->V[0], A.run_)});
												}
											}
											else
											{
												if (Is(Get(E4603->V[0], A.type_), A.chance_))
												{
													FVal q_ = Call(P0->V[3], {});
													Call(put_, {((Lt(q_, Get(p_, A.p_))) ? V(A.lucky_) : V(K[4899]))});
													if ((Lt(q_, Get(p_, A.p_))))
													{
														Call(P0->V[9], {Get(E4603->V[0], A.run_)});
													}
												}
												else
												{
													if (Is(Get(E4603->V[0], A.type_), A.channel_))
													{
														double hold_ = JsMin({Num(Get(p_, A.seconds_)), Num((T21 = Get(P0->V[0], A.hold_), IsNil(T21) ? Get(p_, A.seconds_) : T21))});
														FVal t0_ = Get(P0->V[6], A.t_);
														{
															double k_ = 1.;
															for (; ((k_ * Num(Get(p_, A.every_))) <= (hold_ + 1e-09)); void((k_++)))
															{
																Put(P0->V[6], A.t_, Do(F_tidy, {(Add(t0_, FVal((k_ * Num(Get(p_, A.every_))))))}));
																Call(P0->V[9], {Get(E4603->V[0], A.run_)});
																if (Truthy(Get(P0->V[6], A.denied_)))
																{
																	break;
																}
															}
														}
														Put(P0->V[6], A.t_, FVal(JsMax({Num(Get(P0->V[6], A.t_)), Num((Truthy(Get(P0->V[6], A.denied_)) ? Get(P0->V[6], A.t_) : Do(F_tidy, {(Add(t0_, FVal(hold_)))})))})));
														Put(P0->V[6], A.denied_, FVal(false));
													}
													else
													{
														if (Is(Get(E4603->V[0], A.type_), A.pool_))
														{
															FVal tot_ = Do(F_sum, {Send(Get(E4603->V[0], A.entries_), A.map_, {Fn(F_fn_2199, E4603)})});
															FVal q_ = Call(P0->V[3], {});
															double at_ = (Num(q_) * Num(tot_));
															FVal win_ = GetAt(Get(E4603->V[0], A.entries_), (LenN(Get(E4603->V[0], A.entries_)) - 1.));
															for (FIter Q4(Get(E4603->V[0], A.entries_)); Q4.Next();)
															{
																FVal e_ = Q4.Value;
																(at_ -= Num(Get(e_, A.weight_)));
																if ((at_ < 0.))
																{
																	(win_ = e_);
																	break;
																}
															}
															Call(put_, {Cat({V(K[4900]), Do(F_words, {Get(win_, A.key_)})}), Obj({{A.u_, q_}})});
															Call(P0->V[9], {Get(win_, A.run_)});
														}
													}
												}
											}
										}
									}
								}
							}
						}
					}
				}
			}
		}
	}
	return FVal();
}

/* line 3916 */
static FVal F_fn_2200(const FCall& C)
{
	const FVal& e_ = C[0];
	return Get(e_, A.bad_);
}

/* runAction, line 3899 */
FVal F_runAction(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E4597 = NewEnv(nullptr, 10);
	const FVal& b_ = C[0];
	E4597->V[0] = C[1];
	FVal energy_ = C[2];
	if (IsUndef(energy_)) energy_ = FVal(100.);
	E4597->V[1] = NewArr();
	E4597->V[2] = NewObj();
	E4597->V[3] = Do(F_stream, {(T1 = Get(E4597->V[0], A.seed_), Truthy(T1) ? T1 : FVal(42.))});
	E4597->V[4] = Get(b_, A.rules_);
	E4597->V[5] = FObjB().Spread((T2 = Get(E4597->V[0], A.counts_), Truthy(T2) ? T2 : NewObj())).End();
	E4597->V[6] = Obj({{A.t_, FVal(0.)}, {A.energy_, energy_}, {A.targets_, FVal(0.)}, {A.denied_, FVal(false)}, {A.paid_, FVal(0.)}});
	E4597->V[7] = Fn(F_count_1, E4597);
	E4597->V[8] = Fn(F_react_1, E4597);
	E4597->V[9] = Fn(F_go1_1, E4597);
	Call(E4597->V[9], {Get(b_, A.steps_)});
	return Obj({{A.ev_, E4597->V[1]}, {A.got_, E4597->V[2]}, {A.counts_, E4597->V[5]}, {A.end_, Get(E4597->V[6], A.t_)}, {A.energy_, Get(E4597->V[6], A.energy_)}, {A.paid_, Get(E4597->V[6], A.paid_)}, {A.denied_, Send(E4597->V[1], A.find_, {Fn(F_fn_2200, E4597)})}});
}

/* line 3919 */
static FVal F_fn_2201(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	return Call(P0->V[0], {Do(F_getAt, {q_, P1->V[2]}), q_});
}

/* up, line 3919 */
static FVal F_up_15(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4633 = NewEnv(P0, 1);
	const FVal& l_ = C[0];
	E4633->V[0] = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.action_), P0->V[1], l_, Fn(F_fn_2201, E4633), (Truthy(m_) ? (Add((Add(P0->V[1], P0->V[2])), m_)) : m_)});
}

/* line 3919 */
static FVal F_fn_2202(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	Put(q_, A.params_, P0->V[0]);
	return FVal();
}

/* setP, line 3919 */
static FVal F_setP_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4635 = NewEnv(P0, 1);
	E4635->V[0] = C[0];
	return Call(P0->V[10], {V(K[4901]), Fn(F_fn_2202, E4635), V(A.p_)});
}

/* line 3920 */
static FVal F_fn_2203(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	Send(e_, A.stopPropagation_, {});
	if (!Truthy(Send(Get(e_, A.target_), A.closest_, {V(K[4904])})))
	{
		Do(F_setUi, {V(A.action_), P0->V[1], Obj({{A.step_, ((Same(P0->V[5], Get(P0->V[0], A.id_))) ? Null : Get(P0->V[0], A.id_))}})});
	}
	return FVal();
}

/* line 3920 */
static FVal F_fn_2204(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& p_ = C[0];
	const FVal& k_ = C[1];
	FVal m_ = Send(Rx(45), A.exec_, {p_});
	if (!Truthy(m_))
	{
		return p_;
	}
	FVal v_ = (T1 = Get(P0->V[0], A.params_), IsNil(T1) ? FVal() : GetAt(T1, GetAt(m_, 1.)));
	FVal t_ = GetAt(Get(P0->V[9], A.args_), GetAt(m_, 1.));
	FVal w_ = (T2 = Get(P0->V[0], A.was_), IsNil(T2) ? FVal() : GetAt(T2, GetAt(m_, 1.)));
	return (Truthy(GetAt(P->KINDS_, t_)) ? Do(F_html, {Tpl(993), k_, P->Ref_, t_, v_}) : Do(F_html, {Tpl(994), k_, Do(F_cx, {V(A.mono_), (!IsUndef(w_) ? V(A.live_) : FVal(false))}), (!IsUndef(w_) ? Do(F_html, {Tpl(995), Do(F_fmt, {w_})}) : FVal(false)), (Is(t_, A.share_) ? Do(F_pct, {v_}) : (Is(t_, A.place_) ? Do(F_placeName, {v_}) : (IsType(v_, A.number_) ? Do(F_fmt, {v_}) : Do(F_words, {(IsNil(v_) ? V(K[5]) : v_)}))))}));
}

/* act, line 3920 */
static FVal F_act_151(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[8], {P0->V[6], FVal((-1.))});
}

/* act, line 3920 */
static FVal F_act_152(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[8], {P0->V[6], FVal(1.)});
}

/* act, line 3920 */
static FVal F_act_153(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[8], {P0->V[6], V(A.wrap_)});
}

/* act, line 3920 */
static FVal F_act_154(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[8], {P0->V[6], V(A.drop_)});
}

/* line 3920 */
static FVal F_fn_2205(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Arr({Obj({{A.label_, V(K[2086])}, {A.icon_, V(A.up_)}, {A.disabled_, FVal(!Truthy(P0->V[6]))}, {A.act_, Fn(F_act_151, P0)}}), Obj({{A.label_, V(K[2087])}, {A.icon_, V(A.down_)}, {A.disabled_, FVal((Same(P0->V[6], FVal((Num(P0->V[7]) - 1.)))))}, {A.act_, Fn(F_act_152, P0)}}), Obj({{A.label_, V(K[4911])}, {A.icon_, V(A.refresh_)}, {A.act_, Fn(F_act_153, P0)}}), V(K[192]), Obj({{A.label_, V(A.Remove_)}, {A.icon_, V(A.trash_)}, {A.danger_, FVal(true)}, {A.act_, Fn(F_act_154, P0)}})})});
}

/* line 3921 */
static FVal F_fn_2207(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	Put(q_, A.tags_, P0->V[0]);
	return FVal();
}

/* line 3921 */
static FVal F_fn_2206(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4644 = NewEnv(P0, 1);
	E4644->V[0] = C[0];
	return Call(P0->V[10], {V(K[3199]), Fn(F_fn_2207, E4644)});
}

/* line 3921 */
static FVal F_fn_2208(const FCall& C)
{
	const FVal& t_ = C[0];
	return Do(F_html, {Tpl(1000), t_, Do(F_words, {t_})});
}

/* line 3922 */
static FVal F_fn_2210(const FCall& C)
{
	const FVal& q_ = C[0];
	return Get(q_, A.weight_);
}

/* line 3922 */
static FVal F_fn_2212(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& q_ = C[0];
	(T1 = GetAt(Get(q_, A.entries_), P1->V[0]), Put(T1, A.weight_, FVal(JsMax({0., Num(P0->V[0])}))));
	return FVal();
}

/* line 3922 */
static FVal F_fn_2211(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4649 = NewEnv(P0, 1);
	E4649->V[0] = C[0];
	return Call(P1->V[10], {V(K[4206]), Fn(F_fn_2212, E4649), (Add(V(A.w_), P0->V[0]))});
}

/* line 3922 */
static FVal F_fn_2209(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6;
	FEnvPtr E4647 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	E4647->V[0] = C[1];
	FVal tot_ = Do(F_sum, {Send(Get(P0->V[0], A.entries_), A.map_, {Fn(F_fn_2210, E4647)})});
	return Do(F_html, {Tpl(1003), Get(e_, A.key_), Do(F_cx, {V(A.pent_), (T1 = Get(e_, A.by_), Truthy(T1) ? V(A.added_) : T1)}), (T2 = Get(e_, A.by_), Truthy(T2) ? Do(F_html, {Tpl(1004), P->Tile_, (T3 = Do(F_rec, {V(A.modifier_), Get(e_, A.by_)}), IsNil(T3) ? FVal() : Get(Get(T3, A.desk_), A.glyph_)), (T4 = Do(F_rec, {V(A.modifier_), Get(e_, A.by_)}), IsNil(T4) ? FVal() : Get(Get(T4, A.desk_), A.tone_)), FVal(16.)}) : T2), Do(F_title, {Get(e_, A.key_)}), (Truthy(P0->V[4]) ? Do(F_html, {Tpl(1005), P->SayNum_, Get(e_, A.weight_), Fn(F_fn_2211, E4647)}) : Do(F_html, {Tpl(1006), Do(F_cx, {V(A.mono_), (T5 = Get(e_, A.was_), Truthy(T5) ? V(A.live_) : T5)}), (T6 = Get(e_, A.was_), Truthy(T6) ? Do(F_html, {Tpl(1007), Do(F_fmt, {Get(Get(e_, A.was_), A.weight_)})}) : T6), Do(F_fmt, {Get(e_, A.weight_)})})), Do(F_pct, {FVal((Num(Get(e_, A.weight_)) / Num(tot_))), FVal(0.)}), P->StepList_, Get(e_, A.run_), P0->V[1], Cat({P0->V[2], V(K[1787]), E4647->V[0], V(K[1786])}), P0->V[3], P0->V[4], P0->V[5]});
}

/* line 3922 */
static FVal F_fn_2215(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal((Same(Get(o_, A.key_), P0->V[0])));
}

/* line 3922 */
static FVal F_fn_2214(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4653 = NewEnv(P0, 1);
	const FVal& q_ = C[0];
	E4653->V[0] = P0->V[0];
	double z_ = 2.;
	while (Truthy(Send(Get(q_, A.entries_), A.some_, {Fn(F_fn_2215, E4653)})))
	{
		(E4653->V[0] = (T1 = (Add(P0->V[0], V(A.__))), Add(T1, FVal((z_++)))));
	}
	Send(Get(q_, A.entries_), A.push_, {Obj({{A.key_, E4653->V[0]}, {A.weight_, FVal(1.)}, {A.run_, Arr({Obj({{A.id_, (Add(E4653->V[0], V(A._give_)))}, {A.type_, V(A.give_)}, {A.params_, Obj({{A.item_, P0->V[0]}, {A.amount_, FVal(1.)}})}})})}})});
	return FVal();
}

/* set, line 3922 */
static FVal F_set_13(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4652 = NewEnv(P0, 1);
	E4652->V[0] = C[0];
	return Call(P0->V[10], {V(K[4923]), Fn(F_fn_2214, E4652)});
}

/* line 3922 */
static FVal F_fn_2213(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_pickRecord, {Get(e_, A.currentTarget_), Obj({{A.kind_, V(A.item_)}, {A.create_, FVal(false)}, {A.set_, Fn(F_set_13, P0)}})});
}

/* StepBlock, line 3918 */
FVal F_StepBlock(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12;
	FEnvPtr E4632 = NewEnv(nullptr, 11);
	const FVal Q1 = C[0];
	E4632->V[0] = Get(Q1, A.s_);
	E4632->V[1] = Get(Q1, A.id_);
	E4632->V[2] = Get(Q1, A.path_);
	E4632->V[3] = Get(Q1, A.live_);
	E4632->V[4] = Get(Q1, A.edit_);
	E4632->V[5] = Get(Q1, A.pick_);
	E4632->V[6] = Get(Q1, A.i_);
	E4632->V[7] = Get(Q1, A.n_);
	E4632->V[8] = Get(Q1, A.pos_);
	E4632->V[9] = (T1 = GetAt(P->STEP_, Get(E4632->V[0], A.type_)), Truthy(T1) ? T1 : (Is(Get(E4632->V[0], A.type_), A.held_) ? P->HELD_ : Obj({{A.label_, Get(E4632->V[0], A.type_)}, {A.icon_, V(A.box_)}, {A.say_, V(K[5])}, {A.args_, NewObj()}})));
	FVal by_ = (T2 = Get(E4632->V[0], A.by_), Truthy(T2) ? Do(F_rec, {V(A.modifier_), Get(E4632->V[0], A.by_)}) : T2);
	E4632->V[10] = Fn(F_up_15, E4632);
	FVal num_ = Keys((T3 = Get(E4632->V[0], A.was_), Truthy(T3) ? T3 : NewObj()));
	FVal setP_ = Fn(F_setP_1, E4632);
	return Do(F_html, {Tpl(990), Do(F_cx, {V(A.blk_), (T4 = Get(E4632->V[9], A.run_), Truthy(T4) ? V(A.wrapb_) : T4), (T5 = Get(E4632->V[9], A.pool_), Truthy(T5) ? V(A.poolb_) : T5), (Truthy(by_) ? V(A.added_) : by_), (T6 = FVal(LenN(num_)), Truthy(T6) ? V(A.changed_) : T6), (T8 = (T7 = E4632->V[3], IsNil(T7) ? FVal() : Send(T7, A.has_, {Get(E4632->V[0], A.id_)})), Truthy(T8) ? V(A.firing_) : T8), ((Same(E4632->V[5], Get(E4632->V[0], A.id_))) ? V(A.on_) : FVal(false))}), Obj({{K[237], (Truthy(by_) ? V(K[371]) : Get(E4632->V[9], A.tone_))}}), Get(E4632->V[0], A.id_), Fn(F_fn_2203, E4632), Do(F_icon, {Get(E4632->V[9], A.icon_), V(A.s_)}), (Truthy(E4632->V[4]) ? Do(F_html, {Tpl(991), P->Sentence_, Get(E4632->V[9], A.say_), E4632->V[9], (T9 = Get(E4632->V[0], A.params_), Truthy(T9) ? T9 : NewObj()), setP_}) : Do(F_html, {Tpl(992), Send(Send(Get(E4632->V[9], A.say_), A.split_, {Rx(44)}), A.map_, {Fn(F_fn_2204, E4632)})})), (Truthy(by_) ? Do(F_html, {Tpl(996), (Add(V(K[4909]), Get(by_, A.id_))), P->Tile_, Get(Get(by_, A.desk_), A.glyph_), Get(Get(by_, A.desk_), A.tone_), FVal(15.), Get(by_, A.title_)}) : by_), (Truthy(E4632->V[4]) ? Do(F_html, {Tpl(997), Fn(F_fn_2205, E4632), Do(F_icon, {V(A.more_)})}) : E4632->V[4]), ((Truthy(LenN((T10 = Get(E4632->V[0], A.tags_), Truthy(T10) ? T10 : NewArr()))) && (Same(E4632->V[5], Get(E4632->V[0], A.id_)))) ? Do(F_html, {Tpl(998), (Truthy(E4632->V[4]) ? Do(F_html, {Tpl(999), P->Tags_, Get(E4632->V[0], A.tags_), Do(F_stepTags, {}), Fn(F_fn_2206, E4632)}) : Send(Get(E4632->V[0], A.tags_), A.map_, {Fn(F_fn_2208, E4632)}))}) : Null), (T11 = Get(E4632->V[0], A.run_), Truthy(T11) ? Do(F_html, {Tpl(1001), P->StepList_, Get(E4632->V[0], A.run_), E4632->V[1], (Add(E4632->V[2], V(K[1786]))), E4632->V[3], E4632->V[4], E4632->V[5]}) : T11), (T12 = Get(E4632->V[0], A.entries_), Truthy(T12) ? Do(F_html, {Tpl(1002), Send(Get(E4632->V[0], A.entries_), A.map_, {Fn(F_fn_2209, E4632)}), (Truthy(E4632->V[4]) ? Do(F_html, {Tpl(1008), Fn(F_fn_2213, E4632), Do(F_icon, {V(A.plus_), V(A.s_)})}) : E4632->V[4])}) : T12)});
}

/* line 3925 */
static FVal F_fn_2216(const FCall& C)
{
	const FVal& d_ = C[0];
	return Get(d_, A.steps_);
}

/* line 3925 */
static FVal F_fn_2217(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	return Do(F_getAt, {d_, P0->V[2]});
}

/* line 3925 */
static FVal F_fn_2218(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	FVal l_ = Call(P1->V[6], {d_});
	if (Is(P0->V[1], A.drop_))
	{
		Send(l_, A.splice_, {P0->V[0], FVal(1.)});
	}
	else
	{
		if (Is(P0->V[1], A.wrap_))
		{
			Put(l_, P0->V[0], Obj({{A.id_, Call(P1->V[8], {d_, V(A.repeat_)})}, {A.type_, V(A.repeat_)}, {A.params_, Obj({{A.times_, FVal(2.)}})}, {A.run_, Arr({GetAt(l_, P0->V[0])})}}));
		}
		else
		{
			const FVal Q1 = Send(l_, A.splice_, {P0->V[0], FVal(1.)});
			const FVal Q2 = AsList(Q1);
			FVal x_ = ItemAt(Q2, 0);
			Send(l_, A.splice_, {(Add(P0->V[0], P0->V[1])), FVal(0.), x_});
		}
	}
	return FVal();
}

/* pos, line 3925 */
static FVal F_pos_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4658 = NewEnv(P0, 2);
	E4658->V[0] = C[0];
	E4658->V[1] = C[1];
	return Do(F_change, {V(A.action_), P0->V[1], (Is(E4658->V[1], A.drop_) ? V(K[4328]) : (Is(E4658->V[1], A.wrap_) ? V(K[4924]) : V(K[4334]))), Fn(F_fn_2218, E4658)});
}

/* line 3925 */
static FVal F_fn_2219(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return Send(P0->V[0], A.add_, {Get(s_, A.id_)});
}

/* fresh, line 3925 */
static FVal F_fresh_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E4661 = NewEnv(P0, 1);
	const FVal& d_ = C[0];
	const FVal& b_ = C[1];
	E4661->V[0] = NewSet(FVal());
	Do(F_walkSteps, {Get(d_, A.steps_), Fn(F_fn_2219, E4661)});
	FVal k_ = b_;
	double n_ = 2.;
	while (Truthy(Send(E4661->V[0], A.has_, {k_})))
	{
		(k_ = (T1 = (Add(b_, V(A.__))), Add(T1, FVal((n_++)))));
	}
	return k_;
}

/* line 3926 */
static FVal F_fn_2220(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	return (IsType(s_, A.string_) ? Null : Do(F_html, {Tpl(1010), P->StepBlock_, (Add(Get(s_, A.id_), (T1 = Get(s_, A.by_), Truthy(T1) ? T1 : V(K[5])))), s_, P0->V[1], (Add((Add(P0->V[2], V(K[27]))), i_)), P0->V[3], P0->V[4], P0->V[5], i_, FVal(LenN(P0->V[0])), P0->V[7]}));
}

/* line 3926 */
static FVal F_fn_2223(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	FVal l_ = Call(P1->V[6], {q_});
	Send(l_, A.push_, {FObjB().Set(A.id_, Call(P1->V[8], {q_, ((Is(P0->V[0], A.give_) && !Truthy(LenN(l_))) ? V(A.core_) : P0->V[0])})).Set(A.type_, P0->V[0]).Set(A.params_, Do(F_fit, {Get(P0->V[1], A.def_)})).Spread((Truthy(Get(P0->V[1], A.run_)) ? Obj({{A.run_, Arr({Obj({{A.id_, Call(P1->V[8], {q_, V(A.inner_)})}, {A.type_, V(A.give_)}, {A.params_, Obj({{A.item_, Do(F_like, {V(A.item_), V(A.iron_ore_)})}, {A.amount_, FVal(1.)}})}})})}}) : NewObj())).Spread((Truthy(Get(P0->V[1], A.pool_)) ? Obj({{A.entries_, Arr({Obj({{A.key_, V(A.first_)}, {A.weight_, FVal(1.)}, {A.run_, Arr({Obj({{A.id_, Call(P1->V[8], {q_, V(A.first_)})}, {A.type_, V(A.give_)}, {A.params_, Obj({{A.item_, Do(F_money, {})}, {A.amount_, FVal(1.)}})}})})}})})}}) : NewObj())).End()});
	return FVal();
}

/* act, line 3926 */
static FVal F_act_155(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_change, {V(A.action_), P1->V[1], (Add((Add(V(K[3007]), Send(Get(P0->V[1], A.label_), A.toLowerCase_, {}))), V(K[1433]))), Fn(F_fn_2223, P0)});
}

/* line 3926 */
static FVal F_fn_2222(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4665 = NewEnv(P0, 2);
	const FVal Q1 = AsList(C[0]);
	E4665->V[0] = ItemAt(Q1, 0);
	E4665->V[1] = ItemAt(Q1, 1);
	return Obj({{A.label_, Get(E4665->V[1], A.label_)}, {A.sub_, Get(E4665->V[1], A.sub_)}, {A.icon_, Get(E4665->V[1], A.icon_)}, {A.act_, Fn(F_act_155, E4665)}});
}

/* line 3926 */
static FVal F_fn_2221(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Send(Entries(P->STEP_), A.map_, {Fn(F_fn_2222, P0)}), Obj({{A.width_, FVal(280.)}})});
}

/* StepList, line 3924 */
FVal F_StepList(const FCall& C)
{
	FEnvPtr E4655 = NewEnv(nullptr, 9);
	const FVal Q1 = C[0];
	E4655->V[0] = Get(Q1, A.list_);
	if (IsUndef(E4655->V[0])) E4655->V[0] = NewArr();
	E4655->V[1] = Get(Q1, A.id_);
	E4655->V[2] = Get(Q1, A.path_);
	E4655->V[3] = Get(Q1, A.live_);
	E4655->V[4] = Get(Q1, A.edit_);
	E4655->V[5] = Get(Q1, A.pick_);
	E4655->V[6] = (Is(E4655->V[2], A.steps_) ? Fn(F_fn_2216, E4655) : Fn(F_fn_2217, E4655));
	E4655->V[7] = Fn(F_pos_2, E4655);
	E4655->V[8] = Fn(F_fresh_1, E4655);
	return Do(F_html, {Tpl(1009), Send(E4655->V[0], A.map_, {Fn(F_fn_2220, E4655)}), (Truthy(E4655->V[4]) ? Do(F_html, {Tpl(1011), Fn(F_fn_2221, E4655), Do(F_icon, {V(A.plus_), V(A.s_)})}) : E4655->V[4])});
}

/* line 3930 */
static FVal F_fn_2224(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_compileAction, {P0->V[1], Get(P0->V[2], A.stacks_)});
}

/* line 3930 */
static FVal F_fn_2225(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	return Do(F_runAction, {P0->V[3], P0->V[2], (T1 = Get(P0->V[2], A.energy_), IsNil(T1) ? FVal(100.) : T1)});
}

/* line 3930 */
static FVal F_fn_2226(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return FVal(((Ge(Get(P0->V[2], A.head_), Get(e_, A.t_))) && (Lt(Get(P0->V[2], A.head_), (T1 = Get(e_, A.b_), IsNil(T1) ? (Add(Get(e_, A.t_), FVal(0.22))) : T1)))));
}

/* line 3930 */
static FVal F_fn_2227(const FCall& C)
{
	const FVal& e_ = C[0];
	return Get(e_, A.id_);
}

/* setS, line 3930 */
static FVal F_setS_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	const FVal& n_ = C[1];
	return Do(F_setUi, {V(A.action_), P0->V[0], Obj({{A.stacks_, FObjB().Spread(Get(P0->V[2], A.stacks_)).SetAt(m_, Do(F_clamp, {n_, FVal(0.), FVal(9.)})).End()}})});
}

/* line 3931 */
static FVal F_fn_2228(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_setField, {V(A.action_), P0->V[0], V(A.description_), Get(Get(e_, A.target_), A.value_), V(K[4934])});
}

/* line 3931 */
static FVal F_fn_2229(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {V(A.action_), P0->V[0], V(A.gesture_), v_, V(K[4938])});
}

/* line 3932 */
static FVal F_fn_2230(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return Do(F_html, {Tpl(1013), Get(q_, A.by_), Do(F_icon, {V(A.bolt_), V(A.s_)}), ((Gt(Get(q_, A.every_), 1.)) ? Do(F_html, {Tpl(1014), Get(q_, A.every_), ((Same(Get(q_, A.every_), FVal(2.))) ? V(A.nd_) : ((Same(Get(q_, A.every_), FVal(3.))) ? V(A.rd_) : V(A.th_)))}) : V(K[4945])), Do(F_words, {Get(q_, A.on_)}), P->Tile_, Get(Get(Do(F_rec, {V(A.modifier_), Get(q_, A.by_)}), A.desk_), A.glyph_), Get(Get(Do(F_rec, {V(A.modifier_), Get(q_, A.by_)}), A.desk_), A.tone_), FVal(15.), Get(Do(F_rec, {V(A.modifier_), Get(q_, A.by_)}), A.title_), P->StepList_, Arr({Get(q_, A.node_)}), P0->V[0], P0->V[4]});
}

/* act, line 3933 */
static FVal F_act_156(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.action_), P0->V[0], Obj({{A.stacks_, NewObj()}})});
}

/* line 3933 */
static FVal F_fn_2232(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return FVal((Same(Get(m_, A.layer_), P0->V[0])));
}

/* line 3934 */
static FVal F_fn_2234(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {V(A.modifier_), Get(P0->V[0], A.id_)});
}

/* line 3934 */
static FVal F_fn_2235(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[6], {Get(P0->V[0], A.id_), FVal((Num(P0->V[1]) - 1.))});
}

/* line 3934 */
static FVal F_fn_2236(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[6], {Get(P0->V[0], A.id_), (Add(P0->V[1], FVal(1.)))});
}

/* line 3933 */
static FVal F_fn_2233(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	FEnvPtr E4681 = NewEnv(P0, 2);
	E4681->V[0] = C[0];
	E4681->V[1] = (T1 = GetAt(Get(P1->V[2], A.stacks_), Get(E4681->V[0], A.id_)), Truthy(T1) ? T1 : FVal(0.));
	FVal one1_ = Do(F_compileAction, {P1->V[1], FObjB().SetAt(Get(E4681->V[0], A.id_), FVal(1.)).End()});
	FVal no_ = (Truthy(E4681->V[1]) ? GetAt(Get(P1->V[3], A.skipped_), Get(E4681->V[0], A.id_)) : ((Truthy(GetAt(Get(one1_, A.skipped_), Get(E4681->V[0], A.id_))) && (!Truthy(P1->V[5]) || Truthy(GetAt(Get(Do(F_compileAction, {P1->V[1], FObjB().Spread(Get(P1->V[2], A.stacks_)).SetAt(Get(E4681->V[0], A.id_), FVal(1.)).End()}), A.skipped_), Get(E4681->V[0], A.id_))))) ? GetAt(Get(one1_, A.skipped_), Get(E4681->V[0], A.id_)) : Null));
	return Do(F_html, {Tpl(1016), Get(E4681->V[0], A.id_), Do(F_cx, {V(A.modc_), (Truthy(E4681->V[1]) ? V(A.on_) : E4681->V[1]), (Truthy(no_) ? V(A.nofit_) : no_)}), (Add(V(K[2422]), Get(E4681->V[0], A.title_))), (Add(V(K[4909]), Get(E4681->V[0], A.id_))), Fn(F_fn_2234, E4681), P->Tile_, Get(Get(E4681->V[0], A.desk_), A.glyph_), Get(Get(E4681->V[0], A.desk_), A.tone_), FVal(30.), FVal(!!Truthy(no_)), Get(E4681->V[0], A.title_), (Truthy(no_) ? no_ : Get(E4681->V[0], A.description_)), (Truthy(E4681->V[1]) ? Do(F_html, {Tpl(1017), Fn(F_fn_2235, E4681), Do(F_icon, {V(A.minus_), V(A.s_)}), E4681->V[1]}) : Null), (Add(V(K[1339]), Get(E4681->V[0], A.title_))), (Add(V(K[4954]), Get(E4681->V[0], A.id_))), Fn(F_fn_2236, E4681), Do(F_icon, {V(A.plus_), V(A.s_)})});
}

/* line 3933 */
static FVal F_fn_2231(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4679 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E4679->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(1015), E4679->V[0], t_, Send(Send(Do(F_all, {V(A.modifier_)}), A.filter_, {Fn(F_fn_2232, E4679)}), A.map_, {Fn(F_fn_2233, E4679)})});
}

/* ActionStage, line 3929 */
FVal F_ActionStage(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E4669 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E4669->V[0] = Get(Q1, A.id_);
	E4669->V[1] = Get(Q1, A.r_);
	FVal view_ = Get(Q1, A.view_);
	E4669->V[2] = Do(F_buildUi, {E4669->V[0], E4669->V[1]});
	E4669->V[3] = Do(F_useMemo, {Fn(F_fn_2224, E4669), Arr({E4669->V[1], Get(P->S_, A.db_), JsonText(Get(E4669->V[2], A.stacks_))})});
	FVal authored_ = FVal(Is(view_, A.write_));
	FVal run_ = Do(F_useMemo, {Fn(F_fn_2225, E4669), Arr({E4669->V[3], Get(E4669->V[2], A.near_), Get(E4669->V[2], A.hold_), Get(E4669->V[2], A.energy_), Get(E4669->V[2], A.seed_)})});
	E4669->V[4] = ((!Truthy(authored_) && !IsNil(Get(E4669->V[2], A.play_))) ? NewSet(Send(Send(Get(run_, A.ev_), A.filter_, {Fn(F_fn_2226, E4669)}), A.map_, {Fn(F_fn_2227, E4669)})) : Null);
	E4669->V[5] = FVal(LenN(Send(Values(Get(E4669->V[2], A.stacks_)), A.filter_, {W.Boolean_})));
	E4669->V[6] = Fn(F_setS_1, E4669);
	return Do(F_html, {Tpl(1012), (T1 = Get(E4669->V[1], A.description_), Truthy(T1) ? T1 : V(K[5])), Fn(F_fn_2228, E4669), Do(F_icon, {(T2 = GetAt(Obj({{A.press_, V(A.hand_)}, {A.hold_, V(A.hand_)}, {A.auto_, V(A.refresh_)}}), Get(E4669->V[1], A.gesture_)), Truthy(T2) ? T2 : V(A.hand_))}), P->Pick_, (T3 = Get(E4669->V[1], A.gesture_), Truthy(T3) ? T3 : V(A.press_)), FVal(220.), Arr({Arr({V(A.press_), V(K[4935])}), Arr({V(A.hold_), V(K[4936])}), Arr({V(A.auto_), V(K[4937])})}), Fn(F_fn_2229, E4669), Get(E4669->V[3], A.hash_), P->StepList_, (Truthy(authored_) ? Get(E4669->V[1], A.steps_) : Get(E4669->V[3], A.steps_)), E4669->V[0], E4669->V[4], authored_, Get(E4669->V[2], A.step_), (!Truthy(authored_) ? Send(Get(E4669->V[3], A.rules_), A.map_, {Fn(F_fn_2230, E4669)}) : FVal(false)), (Truthy(E4669->V[5]) ? Do(F_plural, {E4669->V[5], V(A.modifier_)}) : V(K[4946])), (Truthy(E4669->V[5]) ? Do(F_btn, {Obj({{A.icon_, V(A.refresh_)}, {A.kind_, V(K[2303])}, {A.tip_, V(K[4947])}, {A.act_, Fn(F_act_156, E4669)}})}) : Null), Send(P->LAYERS_, A.map_, {Fn(F_fn_2231, E4669)})});
}

/* line 3938 */
static FVal F_fn_2237(const FCall& C)
{
	const FVal& s_ = C[0];
	return FVal(Is(Get(s_, A.type_), A.wait_));
}

/* line 3938 */
static FVal F_fn_2238(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(Get(s_, A.params_), A.seconds_);
}

/* line 3938 */
static FVal F_fn_2239(const FCall& C)
{
	const FVal& s_ = C[0];
	return FVal(Is(Get(s_, A.type_), A.channel_));
}

/* line 3938 */
static FVal F_fn_2240(const FCall& C)
{
	const FVal& s_ = C[0];
	return FVal(Is(Get(s_, A.type_), A.channel_));
}

/* line 3938 */
static FVal F_fn_2241(const FCall& C)
{
	const FVal& s_ = C[0];
	return FVal(Is(Get(s_, A.type_), A.target_));
}

/* line 3939 */
static FVal F_fn_2242(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& dt_ = C[0];
	FVal n_ = (Add(Get(P0->V[2], A.head_), dt_));
	if ((Ge(n_, (Add(Get(P0->V[4], A.end_), FVal(0.35))))))
	{
		Do(F_setUi, {V(A.action_), P0->V[0], Obj({{A.play_, FVal(false)}, {A.head_, (Add(Get(P0->V[4], A.end_), FVal(0.3)))}})});
	}
	else
	{
		Do(F_setUi, {V(A.action_), P0->V[0], Obj({{A.head_, n_}})});
	}
	return FVal();
}

/* line 3940 */
static FVal F_fn_2243(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(Is(Get(e_, A.type_), A.wait_));
}

/* line 3940 */
static FVal F_fn_2244(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(Is(Get(e_, A.type_), A.charge_));
}

/* line 3940 */
static FVal F_fn_2245(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(!Truthy(Send(Arr({V(A.wait_), V(A.charge_)}), A.includes_, {Get(e_, A.type_)})));
}

/* line 3940 */
static FVal F_fn_2246(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1018), i_, Obj({{A.left_, Call(P0->V[0], {Get(e_, A.t_)})}, {A.width_, Call(P0->V[1], {Get(e_, A.t_), Get(e_, A.b_)})}, {K[237], V(K[1673])}}), Get(e_, A.what_)});
}

/* items, line 3940 */
static FVal F_items_9(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4695 = NewEnv(P0, 2);
	E4695->V[0] = C[0];
	E4695->V[1] = C[1];
	return Send(P0->V[6], A.map_, {Fn(F_fn_2246, E4695)});
}

/* line 3940 */
static FVal F_fn_2247(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1019), i_, Do(F_cx, {V(A.evt_), (Truthy(Get(e_, A.bad_)) ? V(A.neg_) : V(A.cost_))}), Obj({{A.left_, Call(P0->V[0], {Get(e_, A.t_)})}}), Get(e_, A.what_)});
}

/* items, line 3940 */
static FVal F_items_10(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4697 = NewEnv(P0, 1);
	E4697->V[0] = C[0];
	return Send(P0->V[7], A.map_, {Fn(F_fn_2247, E4697)});
}

/* line 3940 */
static FVal F_fn_2248(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& l_ = C[0];
	return FVal(((Num(Get(P0->V[0], A.t_)) - Num(Get(GetAt(l_, (LenN(l_) - 1.)), A.t_))) > (Num(P1->V[5]) * 0.13)));
}

/* line 3940 */
static FVal F_fn_2250(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	const FVal& k_ = C[1];
	return Do(F_html, {Tpl(1020), k_, Do(F_cx, {V(A.evt_), (T1 = Get(e_, A.by_), Truthy(T1) ? V(A.bymod_) : T1)}), Obj({{A.left_, Call(P0->V[0], {Get(e_, A.t_)})}}), (Truthy(Get(e_, A.item_)) ? Do(F_html, {Tpl(1021), P->RecArt_, Do(F_rec, {V(A.item_), Get(e_, A.item_)}), FVal(15.)}) : Null), Get(e_, A.what_)});
}

/* items, line 3940 */
static FVal F_items_11(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4703 = NewEnv(P0, 1);
	E4703->V[0] = C[0];
	return Send(P0->V[0], A.map_, {Fn(F_fn_2250, E4703)});
}

/* line 3940 */
static FVal F_fn_2249(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4702 = NewEnv(P0, 1);
	E4702->V[0] = C[0];
	const FVal& i_ = C[1];
	return Send(P0->V[8], A.push_, {Obj({{A.id_, (Add(V(A.g_), i_))}, {A.h_, FVal(28.)}, {A.label_, (Truthy(i_) ? V(K[5]) : V(A.Gives_))}, {A.items_, Fn(F_items_11, E4702)}})});
}

/* line 3941 */
static FVal F_fn_2251(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.action_), P0->V[0], FObjB().Set(A.play_, FVal(true)).Set(A.head_, FVal(0.)).Set(A.pinned_, FObjB().Spread(Get(P0->V[2], A.stacks_)).End()).Set(A.last_, P0->V[4]).Spread((Truthy(Get(P0->V[2], A.done_)) ? Obj({{A.counts_, Get(P0->V[4], A.counts_)}}) : NewObj())).Set(A.done_, FVal(true)).End()});
}

/* line 3941 */
static FVal F_fn_2252(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.action_), P0->V[0], Obj({{A.hold_, v_}})});
}

/* line 3941 */
static FVal F_fn_2253(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.action_), P0->V[0], Obj({{A.near_, FVal(JsMax({0., JsRound(Num(v_))}))}})});
}

/* line 3941 */
static FVal F_fn_2254(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.action_), P0->V[0], Obj({{A.energy_, FVal(JsMax({0., Num(v_)}))}})});
}

/* line 3941 */
static FVal F_fn_2255(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.action_), P0->V[0], Obj({{A.head_, v_}, {A.play_, FVal(false)}})});
}

/* line 3941 */
static FVal F_fn_2256(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_fmt, {v_, FVal(2.)});
}

/* line 3942 */
static FVal F_fn_2257(const FCall& C)
{
	FVal T1;
	const FVal Q1 = AsList(C[0]);
	FVal i_ = ItemAt(Q1, 0);
	FVal n_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(1025), i_, P->RecArt_, Do(F_rec, {V(A.item_), i_}), FVal(17.), (T1 = Do(F_rec, {V(A.item_), i_}), IsNil(T1) ? FVal() : Get(T1, A.title_)), Do(F_fmt, {n_})});
}

/* line 3942 */
static FVal F_fn_2258(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(!Truthy(Send(Arr({V(A.wait_), V(A.charge_), V(A.give_)}), A.includes_, {Get(e_, A.type_)})));
}

/* line 3942 */
static FVal F_fn_2259(const FCall& C)
{
	FVal T1;
	const FVal& o_ = C[0];
	const FVal& e_ = C[1];
	return FObjB().Spread(o_).SetAt(Send(Get(e_, A.what_), A.replace_, {Rx(73), V(K[5])}), (Add((T1 = GetAt(o_, Send(Get(e_, A.what_), A.replace_, {Rx(73), V(K[5])})), Truthy(T1) ? T1 : FVal(0.)), FVal(1.)))).End();
}

/* line 3942 */
static FVal F_fn_2260(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	FVal n_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(1026), k_, k_, ((Gt(n_, 1.)) ? (Add(V(K[1546]), n_)) : V(K[5]))});
}

/* line 3943 */
static FVal F_fn_2262(const FCall& C)
{
	const FVal& s_ = C[0];
	return FVal(Is(Get(s_, A.type_), A.charge_));
}

/* line 3943 */
static FVal F_fn_2263(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal n_ = ItemAt(Q1, 1);
	return FVal((Gt(n_, 0.)));
}

/* line 3943 */
static FVal F_fn_2264(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal item_ = ItemAt(Q1, 0);
	FVal count_ = ItemAt(Q1, 1);
	return Obj({{A.do_, V(A.item_give_)}, {A.item_, item_}, {A.count_, count_}});
}

/* line 3943 */
static FVal F_fn_2261(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	return Do(F_keep, {Do(F_commit, {Get(P0->V[1], A.title_), Get(P->S_, A.world_), FArrB().Add(Obj({{A.do_, V(A.attribute_change_)}, {A.attribute_, (T2 = (T1 = Send(Get(P0->V[3], A.steps_), A.find_, {Fn(F_fn_2262, P0)}), IsNil(T1) ? FVal() : Get(Get(T1, A.params_), A.attribute_)), Truthy(T2) ? T2 : Do(F_likeAttr, {V(A.energy_)}))}, {A.by_, FVal((-Num(Get(P0->V[4], A.paid_))))}})).Spread(Send(Send(Entries(Get(P0->V[4], A.got_)), A.filter_, {Fn(F_fn_2263, P0)}), A.map_, {Fn(F_fn_2264, P0)})).End(), NewObj(), V(A.dynamic_)})});
}

/* RunTab, line 3937 */
FVal F_RunTab(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	FEnvPtr E4685 = NewEnv(nullptr, 9);
	const FVal Q1 = C[0];
	E4685->V[0] = Get(Q1, A.id_);
	E4685->V[1] = Get(Q1, A.r_);
	E4685->V[2] = Do(F_buildUi, {E4685->V[0], E4685->V[1]});
	E4685->V[3] = Do(F_compileAction, {E4685->V[1], Get(E4685->V[2], A.stacks_)});
	E4685->V[4] = Do(F_runAction, {E4685->V[3], E4685->V[2], (T1 = Get(E4685->V[2], A.energy_), IsNil(T1) ? FVal(100.) : T1)});
	E4685->V[5] = FVal(JsMax({1.6, (Num(Get(E4685->V[4], A.end_)) * 1.12)}));
	FVal first_ = Do(F_heldAt, {E4685->V[1]});
	FVal windup_ = (IsNull(first_) ? Null : Do(F_sum, {Send(Send(Send(Get(E4685->V[1], A.steps_), A.slice_, {FVal(0.), first_}), A.filter_, {Fn(F_fn_2237, E4685)}), A.map_, {Fn(F_fn_2238, E4685)})}));
	FVal hasHold_ = (Truthy(Send(Get(E4685->V[1], A.steps_), A.some_, {Fn(F_fn_2239, E4685)})) ? Get(Get(Send(Get(E4685->V[1], A.steps_), A.find_, {Fn(F_fn_2240, E4685)}), A.params_), A.seconds_) : (IsNull(windup_) ? Null : Do(F_tidy, {(Add(windup_, FVal(2.)))})));
	FVal hasT_ = Send(Get(E4685->V[1], A.steps_), A.some_, {Fn(F_fn_2241, E4685)});
	Do(F_useTicker, {Get(E4685->V[2], A.play_), Fn(F_fn_2242, E4685)});
	E4685->V[6] = Send(Get(E4685->V[4], A.ev_), A.filter_, {Fn(F_fn_2243, E4685)});
	E4685->V[7] = Send(Get(E4685->V[4], A.ev_), A.filter_, {Fn(F_fn_2244, E4685)});
	FVal rest_ = Send(Get(E4685->V[4], A.ev_), A.filter_, {Fn(F_fn_2245, E4685)});
	E4685->V[8] = Arr({Obj({{A.id_, V(A.w_)}, {A.h_, FVal(28.)}, {A.label_, V(A.Time_)}, {A.items_, Fn(F_items_9, E4685)}}), Obj({{A.id_, V(A.p_)}, {A.h_, FVal(28.)}, {A.label_, V(A.Pays_)}, {A.items_, Fn(F_items_10, E4685)}})});
	FVal rows_ = NewArr();
	for (FIter Q2(rest_); Q2.Next();)
	{
		FEnvPtr E4699 = NewEnv(E4685, 1);
		E4699->V[0] = Q2.Value;
		FVal k_ = Send(rows_, A.findIndex_, {Fn(F_fn_2248, E4699)});
		if ((Lt(k_, 0.)))
		{
			(k_ = FVal((Num(Send(rows_, A.push_, {NewArr()})) - 1.)));
		}
		Send(GetAt(rows_, k_), A.push_, {E4699->V[0]});
	}
	Send(Send(rows_, A.slice_, {FVal(0.), FVal(5.)}), A.forEach_, {Fn(F_fn_2249, E4685)});
	return Do(F_html, {Tpl(1022), Fn(F_fn_2251, E4685), Do(F_icon, {V(A.play_)}), (Is(Get(E4685->V[1], A.gesture_), A.hold_) ? V(K[4968]) : (Is(Get(E4685->V[1], A.gesture_), A.auto_) ? V(K[4969]) : V(A.Press_))), Do(F_fmt, {FVal(JsMin({Num(Get(E4685->V[2], A.head_)), Num(Get(E4685->V[4], A.end_))})), FVal(2.)}), Do(F_fmt, {Get(E4685->V[4], A.end_), FVal(2.)}), (Truthy(hasHold_) ? Do(F_html, {Tpl(1023), P->Slider_, (T3 = (T2 = Get(E4685->V[2], A.hold_), IsNil(T2) ? windup_ : T2), IsNil(T3) ? hasHold_ : T3), FVal(0.), hasHold_, FVal(0.1), Fn(F_fn_2252, E4685), Do(F_fmt, {(T5 = (T4 = Get(E4685->V[2], A.hold_), IsNil(T4) ? windup_ : T4), IsNil(T5) ? hasHold_ : T5), FVal(1.)})}) : hasHold_), (Truthy(hasT_) ? Do(F_html, {Tpl(1024), P->SayNum_, (T6 = Get(E4685->V[2], A.near_), IsNil(T6) ? FVal(2.) : T6), Fn(F_fn_2253, E4685)}) : hasT_), P->SayNum_, (T7 = Get(E4685->V[2], A.energy_), IsNil(T7) ? FVal(100.) : T7), Fn(F_fn_2254, E4685), P->Timeline_, E4685->V[5], E4685->V[8], FVal(JsMin({Num(Get(E4685->V[2], A.head_)), Num(E4685->V[5])})), Fn(F_fn_2255, E4685), Fn(F_fn_2256, E4685), FVal(74.), Do(F_cx, {V(A.receipt2_), (T9 = (T8 = Get(E4685->V[4], A.denied_), Truthy(T8) ? FVal(!Truthy(Get(E4685->V[4], A.end_))) : T8), Truthy(T9) ? V(A.no_) : T9)}), Do(F_icon, {V(A.scroll_)}), Get(E4685->V[3], A.hash_), Do(F_fmt, {Get(E4685->V[4], A.paid_)}), Send(Entries(Get(E4685->V[4], A.got_)), A.map_, {Fn(F_fn_2257, E4685)}), Send(Entries(Send(Send(Get(E4685->V[4], A.ev_), A.filter_, {Fn(F_fn_2258, E4685)}), A.reduce_, {Fn(F_fn_2259, E4685), NewObj()})), A.map_, {Fn(F_fn_2260, E4685)}), (Truthy(Get(E4685->V[4], A.denied_)) ? Do(F_html, {Tpl(1027), Get(Get(E4685->V[4], A.denied_), A.what_)}) : Null), FVal(!Truthy(LenN(Keys(Get(E4685->V[4], A.got_))))), Fn(F_fn_2261, E4685), Do(F_icon, {V(A.bag_)})});
}

/* line 3945 */
static FVal F_fn_2265(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal m_ = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Obj({{A.m_, m_}, {A.op_, V(A.skip_)}, {A.text_, t_}});
}

/* line 3945 */
static FVal F_fn_2266(const FCall& C)
{
	const FVal& l_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1029), i_, P->Ref_, Get(l_, A.m_), (Is(Get(l_, A.op_), A.skip_) ? V(K[4982]) : GetAt(GetAt(P->OPKIND_, Get(l_, A.op_)), 0.)), (Is(Get(l_, A.op_), A.skip_) ? V(A.warn_) : V(K[5])), Get(l_, A.text_), (!IsNil(Get(l_, A.a_)) ? Do(F_fmt, {Get(l_, A.a_)}) : V(K[5])), (!IsNil(Get(l_, A.b_)) ? Do(F_fmt, {Get(l_, A.b_)}) : V(K[5]))});
}

/* ChangesTab, line 3945 */
FVal F_ChangesTab(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal id_ = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	FVal u_ = Do(F_buildUi, {id_, r_});
	FVal b_ = Do(F_compileAction, {r_, Get(u_, A.stacks_)});
	FVal list_ = FArrB().Spread(Get(b_, A.log_)).Spread(Send(Entries(Get(b_, A.skipped_)), A.map_, {Fn(F_fn_2265, nullptr)})).End();
	return (Truthy(LenN(list_)) ? Do(F_html, {Tpl(1028), Send(list_, A.map_, {Fn(F_fn_2266, nullptr)})}) : Do(F_html, {Tpl(1030)}));
}

/* line 3947 */
static FVal F_fn_2268(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& s_ = C[0];
	return Send(P0->V[0], A.push_, FArrB().Spread((T1 = Get(s_, A.tags_), Truthy(T1) ? T1 : NewArr())).List());
}

/* line 3947 */
static FVal F_fn_2267(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4723 = NewEnv(P0, 1);
	const FVal& a_ = C[0];
	E4723->V[0] = NewArr();
	Do(F_walkSteps, {Get(a_, A.steps_), Fn(F_fn_2268, E4723)});
	return E4723->V[0];
}

/* line 3947 */
static FVal F_fn_2270(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return Send(P0->V[0], A.push_, {Get(s_, A.id_)});
}

/* line 3947 */
static FVal F_fn_2269(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4725 = NewEnv(P0, 1);
	const FVal& a_ = C[0];
	E4725->V[0] = NewArr();
	Do(F_walkSteps, {Get(a_, A.steps_), Fn(F_fn_2270, E4725)});
	return E4725->V[0];
}

/* line 3947 */
static FVal F_fn_2271(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(GetAt(x_, 0.), P0->V[2])));
}

/* act, line 3947 */
static FVal F_act_157(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[1], {FObjB().SetAt(P0->V[0], (Is(P0->V[0], A.type_) ? V(A.give_) : (Is(P0->V[0], A.tag_) ? V(A.repeatable_) : V(A.core_)))).End()});
}

/* line 3947 */
static FVal F_fn_2273(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4729 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E4729->V[0] = ItemAt(Q1, 0);
	FVal l_ = ItemAt(Q1, 1);
	return Obj({{A.label_, Do(F_title, {l_})}, {A.on_, FVal((Same(E4729->V[0], P0->V[2])))}, {A.act_, Fn(F_act_157, E4729)}});
}

/* line 3947 */
static FVal F_fn_2272(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(P->TARGETS_, A.map_, {Fn(F_fn_2273, P0)});
}

/* act, line 3947 */
static FVal F_act_158(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[1], {FObjB().SetAt(P1->V[2], P0->V[0]).End()});
}

/* line 3947 */
static FVal F_fn_2275(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4732 = NewEnv(P0, 1);
	E4732->V[0] = C[0];
	return Obj({{A.label_, (Is(P0->V[2], A.type_) ? Get(GetAt(P->STEP_, E4732->V[0]), A.label_) : Do(F_words, {E4732->V[0]}))}, {A.on_, FVal((Same(GetAt(P0->V[0], P0->V[2]), E4732->V[0])))}, {A.act_, Fn(F_act_158, E4732)}});
}

/* line 3947 */
static FVal F_fn_2274(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(P0->V[3], A.map_, {Fn(F_fn_2275, P0)});
}

/* TargetPick, line 3947 */
FVal F_TargetPick(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E4722 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E4722->V[0] = Get(Q1, A.t_);
	if (IsUndef(E4722->V[0])) E4722->V[0] = NewObj();
	E4722->V[1] = Get(Q1, A.set_);
	E4722->V[2] = (T1 = GetAt(Keys(E4722->V[0]), 0.), Truthy(T1) ? T1 : V(A.tag_));
	E4722->V[3] = (Is(E4722->V[2], A.tag_) ? Do(F_uniq, {Send(Do(F_all, {V(A.action_)}), A.flatMap_, {Fn(F_fn_2267, E4722)})}) : (Is(E4722->V[2], A.type_) ? Keys(P->STEP_) : Do(F_uniq, {Send(Do(F_all, {V(A.action_)}), A.flatMap_, {Fn(F_fn_2269, E4722)})})));
	return Do(F_html, {Tpl(1031), Do(F_tokMenu, {GetAt(Send(P->TARGETS_, A.find_, {Fn(F_fn_2271, E4722)}), 1.), Fn(F_fn_2272, E4722)}), Do(F_tokMenu, {(Is(E4722->V[2], A.type_) ? (T2 = GetAt(P->STEP_, GetAt(E4722->V[0], E4722->V[2])), IsNil(T2) ? FVal() : Send(Get(T2, A.label_), A.toLowerCase_, {})) : Do(F_words, {(T3 = GetAt(E4722->V[0], E4722->V[2]), Truthy(T3) ? T3 : V(K[1358]))})), Fn(F_fn_2274, E4722), Obj({{A.filter_, V(A.Find_)}})})});
}

/* line 3949 */
static FVal F_fn_2276(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return Obj({{A.a_, a_}, {A.b_, Do(F_compileAction, {a_, FObjB().SetAt(P0->V[0], Get(P0->V[2], A.n_)).End()})}});
}

/* up, line 3949 */
static FVal F_up_16(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.modifier_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* line 3949 */
static FVal F_fn_2277(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Call(P0->V[1], {FObjB().Spread(P0->V[0]).Set(A.base_, x_).End()});
}

/* line 3949 */
static FVal F_fn_2278(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Call(P0->V[1], {FObjB().Spread(P0->V[0]).Set(A.per_stack_, x_).End()});
}

/* per, line 3949 */
static FVal F_per_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E4737 = NewEnv(P0, 2);
	E4737->V[0] = C[0];
	const FVal& l_ = C[1];
	E4737->V[1] = C[2];
	return Do(F_html, {Tpl(1032), (Truthy(Do(F_isObj, {E4737->V[0]})) ? Do(F_html, {Tpl(1033), P->SayNum_, (T1 = Get(E4737->V[0], A.base_), Truthy(T1) ? T1 : FVal(0.)), l_, Fn(F_fn_2277, E4737), P->SayNum_, (T2 = Get(E4737->V[0], A.per_stack_), Truthy(T2) ? T2 : FVal(0.)), (Add(l_, V(K[1403]))), Fn(F_fn_2278, E4737)}) : Do(F_html, {Tpl(1034), P->SayNum_, (IsNil(E4737->V[0]) ? FVal(1.) : E4737->V[0]), l_, E4737->V[1]}))});
}

/* line 3950 */
static FVal F_fn_2279(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_setField, {V(A.modifier_), P0->V[0], V(A.description_), Get(Get(e_, A.target_), A.value_), V(K[4991])});
}

/* line 3950 */
static FVal F_fn_2280(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {V(A.modifier_), P0->V[0], V(A.applies_), v_, V(K[4992])});
}

/* line 3951 */
static FVal F_fn_2282(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.ops_), A.splice_, {P0->V[1], FVal(1.)});
	return FVal();
}

/* act, line 3951 */
static FVal F_act_159(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[3], {V(K[4995]), Fn(F_fn_2282, P0)});
}

/* line 3951 */
static FVal F_fn_2284(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.ops_), P1->V[1]), A.target_, P0->V[0]);
	return FVal();
}

/* line 3951 */
static FVal F_fn_2283(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4745 = NewEnv(P0, 1);
	E4745->V[0] = C[0];
	return Call(P1->V[3], {V(K[4997]), Fn(F_fn_2284, E4745)});
}

/* line 3952 */
static FVal F_fn_2287(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.ops_), P1->V[1]), A.field_, P0->V[0]);
	return FVal();
}

/* act, line 3952 */
static FVal F_act_160(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[3], {V(K[5001]), Fn(F_fn_2287, P0)});
}

/* line 3952 */
static FVal F_fn_2286(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4748 = NewEnv(P0, 1);
	E4748->V[0] = C[0];
	return Obj({{A.label_, Do(F_title, {E4748->V[0]})}, {A.on_, FVal((Same(E4748->V[0], Get(P0->V[0], A.field_))))}, {A.act_, Fn(F_act_160, E4748)}});
}

/* line 3952 */
static FVal F_fn_2285(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Arr({V(A.amount_), V(A.seconds_), V(A.times_), V(A.count_), V(A.range_), V(A.every_)}), A.map_, {Fn(F_fn_2286, P0)});
}

/* line 3952 */
static FVal F_fn_2290(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.ops_), P1->V[1]), A.how_, P0->V[0]);
	return FVal();
}

/* act, line 3952 */
static FVal F_act_161(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[3], {V(K[5002]), Fn(F_fn_2290, P0)});
}

/* line 3952 */
static FVal F_fn_2289(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4752 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E4752->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Obj({{A.label_, t_}, {A.act_, Fn(F_act_161, E4752)}});
}

/* line 3952 */
static FVal F_fn_2288(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Arr({Arr({V(A.add_), V(A.Plus_)}), Arr({V(A.multiply_), V(A.Times_)}), Arr({V(A.set_), V(A.Becomes_)})}), A.map_, {Fn(F_fn_2289, P0)});
}

/* line 3952 */
static FVal F_fn_2292(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.ops_), P1->V[1]), A.base_, P0->V[0]);
	return FVal();
}

/* line 3952 */
static FVal F_fn_2291(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4755 = NewEnv(P0, 1);
	E4755->V[0] = C[0];
	return Call(P1->V[3], {V(K[5003]), Fn(F_fn_2292, E4755), (Add(V(A.b_), P0->V[1]))});
}

/* line 3952 */
static FVal F_fn_2294(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.ops_), P1->V[1]), A.per_stack_, P0->V[0]);
	return FVal();
}

/* line 3952 */
static FVal F_fn_2293(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4757 = NewEnv(P0, 1);
	E4757->V[0] = C[0];
	return Call(P1->V[3], {V(K[5003]), Fn(F_fn_2294, E4757), (Add(V(A.ps_), P0->V[1]))});
}

/* line 3953 */
static FVal F_fn_2296(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.ops_), P1->V[1]), A.to_, P0->V[0]);
	return FVal();
}

/* line 3953 */
static FVal F_fn_2295(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4759 = NewEnv(P0, 1);
	E4759->V[0] = C[0];
	return Call(P1->V[3], {V(K[5006]), Fn(F_fn_2296, E4759), (Add(V(A.wt_), P0->V[1]))});
}

/* line 3953 */
static FVal F_fn_2298(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.ops_), P1->V[1]), A.every_, P0->V[0]);
	return FVal();
}

/* line 3953 */
static FVal F_fn_2297(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4761 = NewEnv(P0, 1);
	E4761->V[0] = C[0];
	return Call(P1->V[3], {V(K[5008]), Fn(F_fn_2298, E4761), (Add(V(A.ev_), P0->V[1]))});
}

/* line 3953 */
static FVal F_fn_2301(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.ops_), P1->V[1]), A.on_, P0->V[0]);
	return FVal();
}

/* act, line 3953 */
static FVal F_act_162(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[3], {V(K[5009]), Fn(F_fn_2301, P0)});
}

/* line 3953 */
static FVal F_fn_2300(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4764 = NewEnv(P0, 1);
	E4764->V[0] = C[0];
	return Obj({{A.label_, Do(F_words, {E4764->V[0]})}, {A.act_, Fn(F_act_162, E4764)}});
}

/* line 3953 */
static FVal F_fn_2299(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Do(F_stepTags, {}), A.map_, {Fn(F_fn_2300, P0)});
}

/* line 3954 */
static FVal F_fn_2303(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(Get(Get(GetAt(Get(d_, A.ops_), P1->V[1]), A.node_), A.params_), A.times_, P0->V[0]);
	return FVal();
}

/* line 3954 */
static FVal F_fn_2302(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4767 = NewEnv(P0, 1);
	E4767->V[0] = C[0];
	return Call(P1->V[3], {V(K[5014]), Fn(F_fn_2303, E4767), (Add(V(A.rt_), P0->V[1]))});
}

/* line 3954 */
static FVal F_fn_2305(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& d_ = C[0];
	Put((T1 = Get(GetAt(Get(d_, A.ops_), P1->V[1]), A.node_), Truthy(T1) ? T1 : GetAt(Get(Get(GetAt(Get(d_, A.ops_), P1->V[1]), A.entry_), A.run_), 0.)), A.params_, P0->V[0]);
	return FVal();
}

/* line 3954 */
static FVal F_fn_2304(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E4769 = NewEnv(P0, 1);
	E4769->V[0] = C[0];
	return Call(P1->V[3], {V(K[5015]), Fn(F_fn_2305, E4769), (Add(V(A.nd_), P0->V[1]))});
}

/* line 3951 */
static FVal F_fn_2281(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11;
	FEnvPtr E4742 = NewEnv(P0, 2);
	E4742->V[0] = C[0];
	E4742->V[1] = C[1];
	return Do(F_html, {Tpl(1036), E4742->V[1], Do(F_icon, {GetAt(GetAt(P->OPKIND_, Get(E4742->V[0], A.op_)), 1.)}), GetAt(GetAt(P->OPKIND_, Get(E4742->V[0], A.op_)), 0.), ((LenN(Get(P0->V[1], A.ops_)) > 1.) ? Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2303])}, {A.tip_, V(A.Remove_)}, {A.act_, Fn(F_act_159, E4742)}})}) : FVal(false)), (T1 = Get(E4742->V[0], A.target_), Truthy(T1) ? Do(F_html, {Tpl(1037), P->TargetPick_, Get(E4742->V[0], A.target_), Fn(F_fn_2283, E4742)}) : T1), (Is(Get(E4742->V[0], A.op_), A.stat_) ? Do(F_html, {Tpl(1038), Do(F_tokMenu, {Do(F_words, {Get(E4742->V[0], A.field_)}), Fn(F_fn_2285, E4742)}), Do(F_tokMenu, {GetAt(Obj({{A.add_, V(A.plus_)}, {A.multiply_, V(A.times_)}, {A.set_, V(A.becomes_)}}), Get(E4742->V[0], A.how_)), Fn(F_fn_2288, E4742)}), P->SayNum_, (T2 = Get(E4742->V[0], A.base_), Truthy(T2) ? T2 : FVal(0.)), Fn(F_fn_2291, E4742), P->SayNum_, (T3 = Get(E4742->V[0], A.per_stack_), Truthy(T3) ? T3 : FVal(0.)), Fn(F_fn_2293, E4742)}) : FVal(false)), (Is(Get(E4742->V[0], A.op_), A.weight_) ? Do(F_html, {Tpl(1039), Do(F_words, {Get(E4742->V[0], A.entry_key_)}), Call(P0->V[4], {Get(E4742->V[0], A.to_), V(A.Weight_), Fn(F_fn_2295, E4742)})}) : FVal(false)), (Is(Get(E4742->V[0], A.op_), A.rule_) ? Do(F_html, {Tpl(1040), Call(P0->V[4], {Get(E4742->V[0], A.every_), V(A.Every_), Fn(F_fn_2297, E4742)}), Do(F_tokMenu, {Do(F_words, {Get(E4742->V[0], A.on_)}), Fn(F_fn_2299, E4742)})}) : FVal(false)), (T5 = (T4 = Get(E4742->V[0], A.node_), Truthy(T4) ? T4 : Get(E4742->V[0], A.entry_)), Truthy(T5) ? Do(F_html, {Tpl(1041), Cat({V(K[5011]), (T7 = GetAt(P->STEP_, Get((T6 = Get(E4742->V[0], A.node_), Truthy(T6) ? T6 : GetAt(Get(Get(E4742->V[0], A.entry_), A.run_), 0.)), A.type_)), IsNil(T7) ? FVal() : Get(T7, A.tone_))}), Do(F_icon, {Get(GetAt(P->STEP_, Get((T8 = Get(E4742->V[0], A.node_), Truthy(T8) ? T8 : GetAt(Get(Get(E4742->V[0], A.entry_), A.run_), 0.)), A.type_)), A.icon_), V(A.s_)}), (Is(Get(E4742->V[0], A.op_), A.wrap_) ? Do(F_html, {Tpl(1042), Call(P0->V[4], {Get(Get(Get(E4742->V[0], A.node_), A.params_), A.times_), V(A.Times_), Fn(F_fn_2302, E4742)})}) : Do(F_html, {Tpl(1043), P->Sentence_, Get(GetAt(P->STEP_, Get((T9 = Get(E4742->V[0], A.node_), Truthy(T9) ? T9 : GetAt(Get(Get(E4742->V[0], A.entry_), A.run_), 0.)), A.type_)), A.say_), GetAt(P->STEP_, Get((T10 = Get(E4742->V[0], A.node_), Truthy(T10) ? T10 : GetAt(Get(Get(E4742->V[0], A.entry_), A.run_), 0.)), A.type_)), Get((T11 = Get(E4742->V[0], A.node_), Truthy(T11) ? T11 : GetAt(Get(Get(E4742->V[0], A.entry_), A.run_), 0.)), A.params_), Fn(F_fn_2304, E4742)})), (Is(Get(E4742->V[0], A.op_), A.wrap_) ? Do(F_html, {Tpl(1044)}) : FVal(false))}) : T5)});
}

/* line 3954 */
static FVal F_fn_2308(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.ops_), Send(T1, A.push_, {FObjB().Set(A.key_, (Add((Add(P0->V[0], V(A.__))), FVal((LenN(Get(d_, A.ops_)) + 1.))))).Set(A.op_, P0->V[0]).Spread((!Is(P0->V[0], A.rule_) ? Obj({{A.target_, ((Is(P0->V[0], A.entry_) || Is(P0->V[0], A.weight_)) ? Obj({{A.type_, V(A.pool_)}}) : Obj({{A.tag_, V(A.repeatable_)}}))}}) : Obj({{A.on_, V(A.swing_)}, {A.every_, FVal(2.)}}))).Spread((Is(P0->V[0], A.stat_) ? Obj({{A.field_, V(A.amount_)}, {A.how_, V(A.add_)}, {A.base_, FVal(0.)}, {A.per_stack_, FVal(1.)}}) : (Is(P0->V[0], A.wrap_) ? Obj({{A.node_, Obj({{A.id_, (Add(P1->V[0], V(A._repeat_)))}, {A.type_, V(A.repeat_)}, {A.params_, Obj({{A.times_, Obj({{A.base_, FVal(1.)}, {A.per_stack_, FVal(1.)}})}})}, {A.run_, Arr({V(A.x24wrapped_)})}})}}) : (Is(P0->V[0], A.entry_) ? Obj({{A.entry_, Obj({{A.key_, V(A.eel_)}, {A.weight_, FVal(1.)}, {A.run_, Arr({Obj({{A.id_, V(A.eel_)}, {A.type_, V(A.give_)}, {A.params_, Obj({{A.item_, Do(F_like, {V(A.item_), V(A.night_eel_)})}, {A.amount_, FVal(1.)}})}})})}})}}) : (Is(P0->V[0], A.weight_) ? Obj({{A.entry_key_, V(A.eel_)}, {A.to_, Obj({{A.base_, FVal(1.)}, {A.per_stack_, FVal(1.)}})}}) : Obj({{A.node_, Obj({{A.id_, (Add(P1->V[0], V(A._give_)))}, {A.type_, V(A.give_)}, {A.params_, Obj({{A.item_, Do(F_money, {})}, {A.amount_, FVal(1.)}})}})}})))))).End()}));
	return FVal();
}

/* act, line 3954 */
static FVal F_act_163(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[3], {V(K[5017]), Fn(F_fn_2308, P0)});
}

/* line 3954 */
static FVal F_fn_2307(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4772 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E4772->V[0] = ItemAt(Q1, 0);
	const FVal Q2 = AsList(ItemAt(Q1, 1));
	FVal t_ = ItemAt(Q2, 0);
	FVal ic_ = ItemAt(Q2, 1);
	return Obj({{A.label_, t_}, {A.icon_, ic_}, {A.act_, Fn(F_act_163, E4772)}});
}

/* line 3954 */
static FVal F_fn_2306(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Send(Entries(P->OPKIND_), A.map_, {Fn(F_fn_2307, P0)})});
}

/* line 3955 */
static FVal F_fn_2309(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.modifier_), P0->V[0], Obj({{A.n_, Do(F_clamp, {FVal(JsRound(Num(v_))), FVal(1.), FVal(9.)})}})});
}

/* line 3955 */
static FVal F_fn_2311(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	Put(Do(F_uiOf, {V(A.action_), Get(P0->V[0], A.id_), Obj({{A.stacks_, NewObj()}})}), A.stacks_, FObjB().SetAt(P1->V[0], Get(P1->V[2], A.n_)).End());
	Do(F_go, {V(A.action_), Get(P0->V[0], A.id_)});
	return FVal();
}

/* line 3955 */
static FVal F_fn_2312(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& l_ = C[0];
	return FVal((Same(Get(l_, A.m_), P1->V[0])));
}

/* line 3955 */
static FVal F_fn_2313(const FCall& C)
{
	const FVal& l_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(1047), i_, Get(l_, A.text_), (!IsNil(Get(l_, A.b_)) ? Cat({V(K[458]), Do(F_fmt, {Get(l_, A.a_)}), V(K[1598]), Do(F_fmt, {Get(l_, A.b_)})}) : V(K[5]))});
}

/* line 3955 */
static FVal F_fn_2310(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4776 = NewEnv(P0, 1);
	const FVal Q1 = C[0];
	E4776->V[0] = Get(Q1, A.a_);
	FVal b_ = Get(Q1, A.b_);
	FVal no_ = GetAt(Get(b_, A.skipped_), P0->V[0]);
	return Do(F_html, {Tpl(1045), Get(E4776->V[0], A.id_), Do(F_cx, {V(K[5020]), (Truthy(no_) ? V(A.nofit_) : no_)}), Fn(F_fn_2311, E4776), P->RecArt_, E4776->V[0], FVal(30.), Get(E4776->V[0], A.title_), (Truthy(no_) ? Do(F_html, {Tpl(1046), no_}) : Send(Send(Get(b_, A.log_), A.filter_, {Fn(F_fn_2312, E4776)}), A.map_, {Fn(F_fn_2313, E4776)}))});
}

/* ModStage, line 3948 */
FVal F_ModStage(const FCall& C)
{
	FVal T1;
	FEnvPtr E4734 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E4734->V[0] = Get(Q1, A.id_);
	E4734->V[1] = Get(Q1, A.r_);
	E4734->V[2] = Do(F_uiOf, {V(A.modifier_), E4734->V[0], Obj({{A.n_, FVal(1.)}})});
	FVal fits_ = Send(Do(F_all, {V(A.action_)}), A.map_, {Fn(F_fn_2276, E4734)});
	E4734->V[3] = Fn(F_up_16, E4734);
	E4734->V[4] = Fn(F_per_1, E4734);
	return Do(F_html, {Tpl(1035), (T1 = Get(E4734->V[1], A.description_), Truthy(T1) ? T1 : V(K[5])), Fn(F_fn_2279, E4734), P->TargetPick_, Get(E4734->V[1], A.applies_), Fn(F_fn_2280, E4734), Send(Get(E4734->V[1], A.ops_), A.map_, {Fn(F_fn_2281, E4734)}), Fn(F_fn_2306, E4734), Do(F_icon, {V(A.plus_), V(A.s_)}), P->SayNum_, Get(E4734->V[2], A.n_), Fn(F_fn_2309, E4734), Send(fits_, A.map_, {Fn(F_fn_2310, E4734)})});
}

/* line 3958 */
static FVal F_fn_2315(const FCall& C)
{
	const FVal& c_ = C[0];
	return Send(c_, A.toUpperCase_, {});
}

/* line 3958 */
static FVal F_fn_2314(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Arr({k_, Send(Send(t_, A.replace_, {V(K[1721]), V(K[5])}), A.replace_, {Rx(9), Fn(F_fn_2315, P0)})});
}

/* line 3959 */
static FVal F_fn_2316(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setArt, {P0->V[0], P0->V[1], v_});
}

/* line 3959 */
static FVal F_fn_2317(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.tags_), v_, V(K[3199])});
}

/* line 3959 */
static FVal F_fn_2319(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.desk_), A.shelf_, P0->V[0]);
	return FVal();
}

/* line 3959 */
static FVal F_fn_2318(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4785 = NewEnv(P0, 1);
	E4785->V[0] = C[0];
	return Do(F_change, {P0->V[0], P0->V[1], V(K[3200]), Fn(F_fn_2319, E4785), (Add(P0->V[1], V(A.shelf_)))});
}

/* line 3959 */
static FVal F_fn_2321(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	(Del(Get(d_, A.loadout_), P0->V[0]));
	return FVal();
}

/* act, line 3959 */
static FVal F_act_164(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_change, {P1->V[0], P1->V[1], V(K[5034]), Fn(F_fn_2321, P0)});
}

/* line 3959 */
static FVal F_fn_2320(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E4787 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E4787->V[0] = ItemAt(Q1, 0);
	FVal n_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(1052), E4787->V[0], P->Ref_, E4787->V[0], n_, Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2303])}, {A.tip_, V(K[5033])}, {A.act_, Fn(F_act_164, E4787)}})})});
}

/* line 3959 */
static FVal F_fn_2322(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal n_ = ItemAt(Q1, 1);
	return n_;
}

/* line 3959 */
static FVal F_fn_2324(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal n_ = ItemAt(Q1, 1);
	return n_;
}

/* line 3959 */
static FVal F_fn_2323(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.loadout_), FromEntries(Send(Entries(Get(P0->V[2], A.stacks_)), A.filter_, {Fn(F_fn_2324, P0)})), V(K[5035])});
}

/* ActInspect, line 3957 */
FVal F_ActInspect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E4780 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E4780->V[0] = Get(Q1, A.kind_);
	E4780->V[1] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	if (Is(E4780->V[0], A.modifier_))
	{
		return Do(F_html, {Tpl(1048), P->InspHead_, Do(F_html, {Tpl(1049), P->RecArt_, E4780->V[0], r_, FVal(28.)}), Get(r_, A.title_), P->Section_, P->PickF_, E4780->V[0], E4780->V[1], Send(P->LAYERS_, A.map_, {Fn(F_fn_2314, E4780)}), P->NumF_, E4780->V[0], E4780->V[1], FVal(10.), P->Section_, P->Section_, P->Field_, P->GlyphPick_, E4780->V[0], E4780->V[1], r_, P->Field_, P->Section_, P->UsesSect_, E4780->V[0], E4780->V[1]});
	}
	E4780->V[2] = Do(F_buildUi, {E4780->V[1], r_});
	return Do(F_html, {Tpl(1050), P->InspHead_, Do(F_html, {Tpl(1051), P->RecArt_, E4780->V[0], r_, FVal(28.)}), Get(r_, A.title_), Send(Get(P->KINDS_, A.action_), A.line_, {r_}), P->Section_, P->Field_, P->ArtPick_, E4780->V[0], r_, Fn(F_fn_2316, E4780), P->Field_, P->Field_, P->Tags_, (T1 = Get(r_, A.tags_), Truthy(T1) ? T1 : NewArr()), Do(F_TAG_LIST, {}), Fn(F_fn_2317, E4780), P->Field_, P->Field_, P->Text_, (T3 = (T2 = Get(r_, A.desk_), IsNil(T2) ? FVal() : Get(T2, A.shelf_)), Truthy(T3) ? T3 : V(K[5])), Fn(F_fn_2318, E4780), P->Field_, P->Section_, P->Section_, Send(Entries((T4 = Get(r_, A.loadout_), Truthy(T4) ? T4 : NewObj())), A.map_, {Fn(F_fn_2320, E4780)}), Do(F_same, {FromEntries(Send(Entries(Get(E4780->V[2], A.stacks_)), A.filter_, {Fn(F_fn_2322, E4780)})), (T5 = Get(r_, A.loadout_), Truthy(T5) ? T5 : NewObj())}), Fn(F_fn_2323, E4780), Do(F_icon, {V(A.save_), V(A.s_)}), P->Section_, P->UsesSect_, E4780->V[0], E4780->V[1]});
}

/* perStack, line 3864 */
FVal F_perStack(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& v_ = C[0];
	const FVal& n_ = C[1];
	return (Truthy(Do(F_isObj, {v_})) ? FVal(JsMax({Num((T1 = Get(v_, A.least_), IsNil(T1) ? FVal((-Endless)) : T1)), Num((Add((T2 = Get(v_, A.base_), Truthy(T2) ? T2 : FVal(0.)), FVal((Num((T3 = Get(v_, A.per_stack_), Truthy(T3) ? T3 : FVal(0.))) * Num(n_))))))})) : v_);
}

/* hits, line 3874 */
FVal F_hits(const FCall& C)
{
	FVal T1;
	const FVal& s_ = C[0];
	const FVal& t_ = C[1];
	return (((!Is(Get(s_, A.type_), A.held_) && (!Truthy(Get(t_, A.id_)) || (Same(Get(s_, A.id_), Get(t_, A.id_))))) && (!Truthy(Get(t_, A.type_)) || (Same(Get(s_, A.type_), Get(t_, A.type_))))) ? (!Truthy(Get(t_, A.tag_)) ? FVal(true) : Send((T1 = Get(s_, A.tags_), Truthy(T1) ? T1 : NewArr()), A.includes_, {Get(t_, A.tag_)})) : FVal(false));
}

/* buildUi, line 3928 */
FVal F_buildUi(const FCall& C)
{
	FVal T1;
	const FVal& id_ = C[0];
	const FVal& r_ = C[1];
	return Do(F_uiOf, {V(A.action_), id_, Obj({{A.stacks_, FObjB().Spread((T1 = Get(r_, A.loadout_), Truthy(T1) ? T1 : NewObj())).End()}, {A.head_, FVal(0.)}})});
}

/* views, line 3961 */
static FVal F_views_7(const FCall& C)
{
	const FVal& k_ = C[0];
	return (Is(k_, A.action_) ? Arr({Arr({V(A.build_), V(K[5042]), V(A.wand_), V(K[5043])}), Arr({V(A.write_), V(A.Write_), V(A.pen_), V(K[5044])})}) : Arr({Arr({V(A.mod_), V(A.Modifier_)})}));
}

/* Stage, line 3961 */
static FVal F_Stage_5(const FCall& C)
{
	const FVal& p_ = C[0];
	return (Is(Get(p_, A.kind_), A.modifier_) ? Do(F_html, {Tpl(1053), P->ModStage_, p_}) : Do(F_html, {Tpl(1054), P->ActionStage_, p_}));
}

/* dock, line 3961 */
static FVal F_dock_7(const FCall& C)
{
	const FVal& k_ = C[0];
	return (Is(k_, A.action_) ? Arr({Arr({V(A.run_), V(K[5045]), V(A.play_), P->RunTab_}), Arr({V(A.diff_), V(K[5046]), V(A.list_), P->ChangesTab_})}) : NewArr());
}

void Hoist_DynamicActions2()
{
	P->heldAt_ = Fn(F_heldAt, nullptr);
	P->compileAction_ = Fn(F_compileAction, nullptr);
	P->runAction_ = Fn(F_runAction, nullptr);
	P->StepBlock_ = Fn(F_StepBlock, nullptr);
	P->StepList_ = Fn(F_StepList, nullptr);
	P->ActionStage_ = Fn(F_ActionStage, nullptr);
	P->RunTab_ = Fn(F_RunTab, nullptr);
	P->ChangesTab_ = Fn(F_ChangesTab, nullptr);
	P->TargetPick_ = Fn(F_TargetPick, nullptr);
	P->ModStage_ = Fn(F_ModStage, nullptr);
	P->ActInspect_ = Fn(F_ActInspect, nullptr);
}

#pragma optimize("", off)
void Main_DynamicActions2()
{
	{
		P->perStack_ = Fn(F_perStack, nullptr);
		P->HELD_ = Obj({{A.label_, V(K[5036])}, {A.icon_, V(A.hand_)}, {A.tone_, V(K[1778])}, {A.say_, V(K[5037])}, {A.args_, NewObj()}, {A.sub_, V(K[5038])}});
		P->hits_ = Fn(F_hits, nullptr);
		P->buildUi_ = Fn(F_buildUi, nullptr);
		P->TARGETS_ = Arr({Arr({V(A.tag_), V(K[5039])}), Arr({V(A.type_), V(K[5040])}), Arr({V(A.id_), V(K[5041])})});
		Do(F_studio, {V(A.dynamic_), Obj({{A.views_, Fn(F_views_7, nullptr)}, {A.Stage_, Fn(F_Stage_5, nullptr)}, {A.Inspect_, P->ActInspect_}, {A.dockUp_, FVal(true)}, {A.dockH_, FVal(250.)}, {A.dock_, Fn(F_dock_7, nullptr)}})});
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
