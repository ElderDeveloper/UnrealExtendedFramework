// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* refs, line 956 */
static FVal F_refs_1(const FCall& C)
{
	return NewArr();
}

/* issues, line 956 */
static FVal F_issues_1(const FCall& C)
{
	return NewArr();
}

/* make, line 956 */
static FVal F_make_1(const FCall& C)
{
	return NewObj();
}

/* line, line 956 */
static FVal F_line_1(const FCall& C)
{
	return V(K[5]);
}

/* group, line 956 */
static FVal F_group_1(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T2 = GetAt((T1 = Get(r_, A.tags_), Truthy(T1) ? T1 : NewArr()), 0.), Truthy(T2) ? T2 : V(K[5]));
}

/* defineKind, line 956 */
FVal F_defineKind(const FCall& C)
{
	const FVal& kind_ = C[0];
	const FVal& def_ = C[1];
	Put(P->KINDS_, kind_, FObjB().Set(A.kind_, kind_).Set(A.refs_, Fn(F_refs_1, nullptr)).Set(A.issues_, Fn(F_issues_1, nullptr)).Set(A.make_, Fn(F_make_1, nullptr)).Set(A.line_, Fn(F_line_1, nullptr)).Set(A.group_, Fn(F_group_1, nullptr)).Spread(GetAt(P->KINDS_, kind_)).Spread(def_).End());
	return FVal();
}

/* line 953 */
static FVal F_fn_166(const FCall& C)
{
	const FVal& m_ = C[0];
	return Arr({Get(m_, A.id_), m_});
}

/* opOf, line 998 */
FVal F_opOf(const FCall& C)
{
	const FVal& c_ = C[0];
	return (!IsUndef(Get(c_, A.at_least_)) ? V(A.at_least_) : (!IsUndef(Get(c_, A.at_most_)) ? V(A.at_most_) : (!IsUndef(Get(c_, A.is_)) ? V(A.is_) : V(A.at_least_))));
}

/* line 1004 */
static FVal F_fn_167(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_condRefs, {x_, Do(F_joinPath, {P0->V[1], i_}), P0->V[2]});
}

/* line 1005 */
static FVal F_fn_168(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_condRefs, {x_, Do(F_joinPath, {P0->V[1], (Add((Truthy(Get(P0->V[0], A.any_)) ? V(K[1172]) : V(K[1173])), i_))}), P0->V[2]});
}

/* condRefs, line 1002 */
FVal F_condRefs(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E551 = NewEnv(nullptr, 3);
	E551->V[0] = C[0];
	E551->V[1] = C[1];
	E551->V[2] = C[2];
	if (!Truthy(E551->V[0]))
	{
		return E551->V[2];
	}
	if (IsArr(E551->V[0]))
	{
		Send(E551->V[0], A.forEach_, {Fn(F_fn_167, E551)});
	}
	else
	{
		if ((Truthy(Get(E551->V[0], A.any_)) || Truthy(Get(E551->V[0], A.all_))))
		{
			Send((T1 = Get(E551->V[0], A.any_), Truthy(T1) ? T1 : Get(E551->V[0], A.all_)), A.forEach_, {Fn(F_fn_168, E551)});
		}
		else
		{
			if (Truthy(Get(E551->V[0], A.not_)))
			{
				Do(F_condRefs, {Get(E551->V[0], A.not_), Do(F_joinPath, {E551->V[1], V(A.not_)}), E551->V[2]});
			}
			else
			{
				if (Truthy(Get(E551->V[0], A.ask_)))
				{
					for (FIter Q1(Entries((T3 = (T2 = GetAt(P->QUESTIONS_, Get(E551->V[0], A.ask_)), IsNil(T2) ? FVal() : Get(T2, A.args_)), Truthy(T3) ? T3 : NewObj()))); Q1.Next();)
					{
						const FVal Q2 = AsList(Q1.Value);
						FVal arg_ = ItemAt(Q2, 0);
						FVal type_ = ItemAt(Q2, 1);
						{
							if ((Truthy(GetAt(P->KINDS_, type_)) && !IsUndef(GetAt(E551->V[0], arg_))))
							{
								Send(E551->V[2], A.push_, {Obj({{A.path_, Do(F_joinPath, {E551->V[1], arg_})}, {A.kind_, type_}, {A.id_, GetAt(E551->V[0], arg_)}})});
							}
						}
					}
					for (FKeyIter Q3(P->OPS_); Q3.Next();)
					{
						FVal op_ = Q3.Value;
						{
							if (Truthy(Do(F_isObj, {GetAt(E551->V[0], op_)})))
							{
								Do(F_condRefs, {GetAt(E551->V[0], op_), Do(F_joinPath, {E551->V[1], op_}), E551->V[2]});
							}
						}
					}
				}
			}
		}
	}
	return E551->V[2];
}

/* line 1014 */
static FVal F_fn_169(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& a_ = C[0];
	const FVal& i_ = C[1];
	FVal p_ = Do(F_joinPath, {P0->V[0], i_});
	if (Truthy(Get(a_, A.when_)))
	{
		Do(F_condRefs, {Get(a_, A.when_), Do(F_joinPath, {p_, V(A.when_)}), P0->V[1]});
		Do(F_planRefs, {Get(a_, A.then_), Do(F_joinPath, {p_, V(A.then_)}), P0->V[1]});
		Do(F_planRefs, {Get(a_, A.else_), Do(F_joinPath, {p_, V(A.else_)}), P0->V[1]});
		return FVal();
	}
	for (FIter Q1(Entries((T2 = (T1 = GetAt(P->ACTIONS_, Get(a_, A.do_)), IsNil(T1) ? FVal() : Get(T1, A.args_)), Truthy(T2) ? T2 : NewObj()))); Q1.Next();)
	{
		const FVal Q2 = AsList(Q1.Value);
		FVal arg_ = ItemAt(Q2, 0);
		FVal type_ = ItemAt(Q2, 1);
		{
			if ((Truthy(GetAt(P->KINDS_, type_)) && !IsUndef(GetAt(a_, arg_))))
			{
				Send(P0->V[1], A.push_, {Obj({{A.path_, Do(F_joinPath, {p_, arg_})}, {A.kind_, type_}, {A.id_, GetAt(a_, arg_)}})});
			}
		}
	}
	if (Is(Get(a_, A.do_), A.rule_note_))
	{
		Send(P0->V[1], A.push_, FArrB().Spread(Do(F_subjectRef, {Do(F_joinPath, {p_, V(A.subject_)}), Get(a_, A.event_), Get(a_, A.subject_)})).List());
	}
	if (Is(Get(a_, A.do_), A.rule_later_))
	{
		Do(F_planRefs, {Get(a_, A.plan_), Do(F_joinPath, {p_, V(A.plan_)}), P0->V[1]});
	}
	return FVal();
}

/* planRefs, line 1013 */
FVal F_planRefs(const FCall& C)
{
	FEnvPtr E557 = NewEnv(nullptr, 2);
	const FVal& list_ = C[0];
	E557->V[0] = C[1];
	E557->V[1] = C[2];
	Send((Truthy(list_) ? list_ : NewArr()), A.forEach_, {Fn(F_fn_169, E557)});
	return E557->V[1];
}

/* joinPath, line 1001 */
FVal F_joinPath(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return (Is(a_, K[5]) ? ToText(b_) : (Add((Add(a_, V(K[27]))), b_)));
}

/* line 1038 */
static FVal F_fn_170(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return GetAt(GetAt(P->NATIVE_, m_), P0->V[0]);
}

/* reporterOf, line 1038 */
FVal F_reporterOf(const FCall& C)
{
	FEnvPtr E561 = NewEnv(nullptr, 1);
	E561->V[0] = C[0];
	return Send(Keys(P->NATIVE_), A.find_, {Fn(F_fn_170, E561)});
}

/* line 1040 */
static FVal F_fn_171(const FCall& C)
{
	const FVal& u_ = C[0];
	FVal at_ = Do(F_getAt, {Do(F_rec, {Get(Get(u_, A.from_), A.kind_), Get(Get(u_, A.from_), A.id_)}), Send(Send(Send(Get(u_, A.path_), A.split_, {V(K[27])}), A.slice_, {FVal(0.), FVal((-1.))}), A.join_, {V(K[27])})});
	return (Truthy(at_) ? (Is(Get(at_, A.do_), A.rule_note_) ? FVal(true) : ((!Truthy(Get(at_, A.do_)) && !Truthy(Get(at_, A.ask_))) ? Send(Arr({V(A.action_), V(A.modifier_)}), A.includes_, {Get(Get(u_, A.from_), A.kind_)}) : FVal(false))) : at_);
}

/* reportedIn, line 1040 */
FVal F_reportedIn(const FCall& C)
{
	const FVal& id_ = C[0];
	return Send(Do(F_usesOf, {V(A.event_), id_}), A.some_, {Fn(F_fn_171, nullptr)});
}

/* subjectRef, line 1041 */
FVal F_subjectRef(const FCall& C)
{
	FVal T1;
	const FVal& path_ = C[0];
	const FVal& event_ = C[1];
	const FVal& subject_ = C[2];
	FVal k_ = GetAt(P->SUBJECT_, (T1 = Do(F_rec, {V(A.event_), event_}), IsNil(T1) ? FVal() : Get(T1, A.subject_)));
	return ((((Truthy(k_) && Truthy(subject_)) && !Is(subject_, K[195])) && !Is(GetAt(subject_, 0.), A.x24_)) ? Arr({Obj({{A.path_, path_}, {A.kind_, k_}, {A.id_, subject_}})}) : NewArr());
}

/* one, line 1042 */
FVal F_one(const FCall& C)
{
	const FVal& path_ = C[0];
	const FVal& kind_ = C[1];
	const FVal& id_ = C[2];
	const FVal& optional_ = C[3];
	return (Truthy(id_) ? Arr({Obj({{A.path_, path_}, {A.kind_, kind_}, {A.id_, id_}})}) : (Truthy(optional_) ? NewArr() : Arr({Obj({{A.path_, path_}, {A.kind_, kind_}, {A.id_, (IsNil(id_) ? V(K[5]) : id_)}, {A.empty_, FVal(true)}})})));
}

/* line 1057 */
static FVal F_fn_172(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_pairs, {x_, Do(F_joinPath, {P0->V[1], i_}), P0->V[2]});
}

/* line 1061 */
static FVal F_fn_173(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), Get(P0->V[0], A.state_))));
}

/* pairs, line 1056 */
FVal F_pairs(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E586 = NewEnv(nullptr, 3);
	E586->V[0] = C[0];
	E586->V[1] = C[1];
	E586->V[2] = C[2];
	if (IsArr(E586->V[0]))
	{
		Send(E586->V[0], A.forEach_, {Fn(F_fn_172, E586)});
	}
	else
	{
		if (Truthy(Do(F_isObj, {E586->V[0]})))
		{
			FVal t_ = ((IsType(Get(E586->V[0], A.track_), A.string_) && IsType(Get(E586->V[0], A.node_), A.string_)) ? Do(F_rec, {V(A.track_), Get(E586->V[0], A.track_)}) : FVal(false));
			FVal o_ = ((IsType(Get(E586->V[0], A.object_), A.string_) && IsType(Get(E586->V[0], A.state_), A.string_)) ? Do(F_rec, {V(A.object_), Get(E586->V[0], A.object_)}) : FVal(false));
			if ((Truthy(t_) && !Truthy((T1 = Get(t_, A.nodes_), IsNil(T1) ? FVal() : GetAt(T1, Get(E586->V[0], A.node_))))))
			{
				Send(E586->V[2], A.push_, {Obj({{A.path_, Do(F_joinPath, {E586->V[1], V(A.node_)})}, {A.msg_, Cat({V(K[47]), Do(F_words, {Get(E586->V[0], A.node_)}), V(K[1198]), Get(t_, A.title_), V(K[10])})}})});
			}
			if ((Truthy(o_) && !Truthy((T2 = Get(o_, A.states_), IsNil(T2) ? FVal() : Send(T2, A.some_, {Fn(F_fn_173, E586)})))))
			{
				Send(E586->V[2], A.push_, {Obj({{A.path_, Do(F_joinPath, {E586->V[1], V(A.state_)})}, {A.msg_, Cat({Get(o_, A.title_), V(K[1199]), Do(F_words, {Get(E586->V[0], A.state_)}), V(K[34])})}})});
			}
			if (((Is(Get(E586->V[0], A.do_), A.rule_fact_) && IsType(Get(E586->V[0], A.add_), A.number_)) && !IsInteger(Get(E586->V[0], A.add_))))
			{
				Send(E586->V[2], A.push_, {Obj({{A.path_, Do(F_joinPath, {E586->V[1], V(A.add_)})}, {A.msg_, V(K[1200])}})});
			}
			if ((Is(Get(E586->V[0], A.do_), A.rule_note_) && Truthy(Do(F_reporterOf, {Get(E586->V[0], A.event_)}))))
			{
				Send(E586->V[2], A.push_, {Obj({{A.path_, Do(F_joinPath, {E586->V[1], V(A.event_)})}, {A.msg_, Cat({V(K[1201]), Get(GetAt(P->MOD_, Do(F_reporterOf, {Get(E586->V[0], A.event_)})), A.title_), V(K[1202])})}})});
			}
			for (FKeyIter Q1(E586->V[0]); Q1.Next();)
			{
				FVal k_ = Q1.Value;
				{
					if ((!Is(k_, A.desk_) && IsType(GetAt(E586->V[0], k_), A.object_)))
					{
						Do(F_pairs, {GetAt(E586->V[0], k_), Do(F_joinPath, {E586->V[1], k_}), E586->V[2]});
					}
				}
			}
		}
	}
	return E586->V[2];
}

/* line 1089 */
static FVal F_fn_174(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	return FVal((IsType(x_, A.object_) && IsType(GetAt(P0->V[0], i_), A.object_)));
}

/* line 1089 */
static FVal F_fn_175(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_leafDiff, {x_, GetAt(P0->V[0], i_), Do(F_joinPath, {P0->V[1], i_}), P0->V[2]});
}

/* leafDiff, line 1085 */
FVal F_leafDiff(const FCall& C)
{
	FEnvPtr E612 = NewEnv(nullptr, 3);
	const FVal& a_ = C[0];
	E612->V[0] = C[1];
	E612->V[1] = C[2];
	if (IsUndef(E612->V[1])) E612->V[1] = V(K[5]);
	E612->V[2] = C[3];
	if (IsUndef(E612->V[2])) E612->V[2] = NewArr();
	if (Truthy(Do(F_same, {a_, E612->V[0]})))
	{
		return E612->V[2];
	}
	FVal A_ = Do(F_isObj, {a_});
	FVal B_ = Do(F_isObj, {E612->V[0]});
	if ((Truthy(A_) && Truthy(B_)))
	{
		for (FIter Q1(Do(F_uniq, {FArrB().Spread(Keys(a_)).Spread(Keys(E612->V[0])).End()})); Q1.Next();)
		{
			FVal k_ = Q1.Value;
			{
				Do(F_leafDiff, {GetAt(a_, k_), GetAt(E612->V[0], k_), Do(F_joinPath, {E612->V[1], k_}), E612->V[2]});
			}
		}
		return E612->V[2];
	}
	if ((((IsArr(a_) && IsArr(E612->V[0])) && (LenN(a_) == LenN(E612->V[0]))) && Truthy(Send(a_, A.every_, {Fn(F_fn_174, E612)}))))
	{
		Send(a_, A.forEach_, {Fn(F_fn_175, E612)});
		return E612->V[2];
	}
	Send(E612->V[2], A.push_, {Obj({{A.path_, E612->V[1]}, {A.from_, a_}, {A.to_, E612->V[0]}})});
	return E612->V[2];
}

/* line 1045 */
static FVal F_fn_177(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal(!IsUndef(Get(x_, A.id_)));
}

/* line 1045 */
static FVal F_fn_176(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Send(GetAt(P->KINDS_, P0->V[0]), A.refs_, {P0->V[1]}), A.filter_, {Fn(F_fn_177, P0)});
}

/* refsOf, line 1045 */
FVal F_refsOf(const FCall& C)
{
	FEnvPtr E567 = NewEnv(nullptr, 2);
	E567->V[0] = C[0];
	E567->V[1] = C[1];
	return Do(F_recall, {E567->V[1], V(A.refs_), Fn(F_fn_176, E567)});
}

/* line 1046 */
static FVal F_fn_179(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Obj({{A.from_, Obj({{A.kind_, P0->V[0]}, {A.id_, Get(P0->V[1], A.id_)}})}, {A.path_, Get(x_, A.path_)}, {A.to_, Obj({{A.kind_, Get(x_, A.kind_)}, {A.id_, Get(x_, A.id_)}})}, {A.empty_, Get(x_, A.empty_)}, {A.keyed_, Get(x_, A.keyed_)}, {A.as_, Get(x_, A.as_)}});
}

/* line 1046 */
static FVal F_fn_178(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Do(F_refsOf, {P0->V[0], P0->V[1]}), A.map_, {Fn(F_fn_179, P0)});
}

/* linksOf, line 1046 */
FVal F_linksOf(const FCall& C)
{
	FEnvPtr E570 = NewEnv(nullptr, 2);
	E570->V[0] = C[0];
	E570->V[1] = C[1];
	return Do(F_recall, {E570->V[1], V(A.links_), Fn(F_fn_178, E570)});
}

/* line 1047 */
static FVal F_fn_180(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	return FArrB().Spread((T1 = Send(GetAt(P->KINDS_, P0->V[0]), A.issues_, {P0->V[1]}), Truthy(T1) ? T1 : NewArr())).Spread(Do(F_pairs, {P0->V[1], V(K[5]), NewArr()})).End();
}

/* issuesOf, line 1047 */
FVal F_issuesOf(const FCall& C)
{
	FEnvPtr E573 = NewEnv(nullptr, 2);
	E573->V[0] = C[0];
	E573->V[1] = C[1];
	return Do(F_recall, {E573->V[1], V(A.issues_), Fn(F_fn_180, E573)});
}

/* line 1048 */
static FVal F_fn_181(const FCall& C)
{
	FVal out_ = NewArr();
	for (FKeyIter Q1(P->KINDS_); Q1.Next();)
	{
		FVal kind_ = Q1.Value;
		{
			for (FIter Q2(Do(F_all, {kind_})); Q2.Next();)
			{
				FVal r_ = Q2.Value;
				{
					for (FIter Q3(Do(F_linksOf, {kind_, r_})); Q3.Next();)
					{
						FVal x_ = Q3.Value;
						{
							Send(out_, A.push_, {x_});
						}
					}
				}
			}
		}
	}
	return out_;
}

/* allRefs, line 1048 */
FVal F_allRefs(const FCall& C)
{
	return Do(F_once, {V(A.refs_), Fn(F_fn_181, nullptr)});
}

/* line 1053 */
static FVal F_fn_182(const FCall& C)
{
	FVal m_ = NewMap(FVal());
	for (FIter Q1(Do(F_allRefs, {})); Q1.Next();)
	{
		FVal x_ = Q1.Value;
		FVal k_ = (Add((Add(Get(Get(x_, A.to_), A.kind_), V(K[31]))), Get(Get(x_, A.to_), A.id_)));
		if (!Truthy(Send(m_, A.has_, {k_})))
		{
			Send(m_, A.set_, {k_, NewArr()});
		}
		Send(Send(m_, A.get_, {k_}), A.push_, {x_});
	}
	return m_;
}

/* usesIndex, line 1053 */
FVal F_usesIndex(const FCall& C)
{
	return Do(F_once, {V(A.uses_), Fn(F_fn_182, nullptr)});
}

/* line 1054 */
static FVal F_fn_183(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((!((Same(Get(Get(x_, A.from_), A.kind_), P0->V[0])) && (Same(Get(Get(x_, A.from_), A.id_), P0->V[1]))) && (!Truthy(Get(GetAt(P->KINDS_, Get(Get(x_, A.from_), A.kind_)), A.hidden_)) || (Is(Get(Get(x_, A.from_), A.kind_), A.world_) && Is(P0->V[0], A.set_)))));
}

/* usesOf, line 1054 */
FVal F_usesOf(const FCall& C)
{
	FVal T1;
	FEnvPtr E584 = NewEnv(nullptr, 2);
	E584->V[0] = C[0];
	E584->V[1] = C[1];
	return Send((T1 = Send(Do(F_usesIndex, {}), A.get_, {(Add((Add(E584->V[0], V(K[31]))), E584->V[1]))}), Truthy(T1) ? T1 : NewArr()), A.filter_, {Fn(F_fn_183, E584)});
}

/* line 1070 */
static FVal F_fn_184(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return FVal(!IsUndef(GetAt(Get(P0->V[0], A.amounts_), a_)));
}

/* line 1070 */
static FVal F_fn_185(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return Arr({a_, GetAt(Get(P0->V[0], A.amounts_), a_)});
}

/* amountsKey, line 1070 */
FVal F_amountsKey(const FCall& C)
{
	FEnvPtr E591 = NewEnv(nullptr, 1);
	E591->V[0] = C[0];
	FVal k_ = Send(P->amountKeys_, A.get_, {Get(E591->V[0], A.amounts_)});
	if (IsUndef(k_))
	{
		Send(P->amountKeys_, A.set_, {Get(E591->V[0], A.amounts_), (k_ = JsonText(Send(Send(Send(Keys(Get(E591->V[0], A.amounts_)), A.filter_, {Fn(F_fn_184, E591)}), A.sort_, {}), A.map_, {Fn(F_fn_185, E591)})))});
	}
	return k_;
}

/* line 1071 */
static FVal F_fn_186(const FCall& C)
{
	FVal m_ = NewMap(FVal());
	for (FIter Q1(Do(F_all, {V(A.set_)})); Q1.Next();)
	{
		FVal r_ = Q1.Value;
		FVal k_ = Do(F_amountsKey, {r_});
		FVal first_ = Send(m_, A.get_, {k_});
		if ((!Truthy(first_) || (Lt(Get(r_, A.id_), Get(first_, A.id_)))))
		{
			Send(m_, A.set_, {k_, r_});
		}
	}
	return m_;
}

/* twins, line 1071 */
FVal F_twins(const FCall& C)
{
	return Do(F_once, {V(A.twins_), Fn(F_fn_186, nullptr)});
}

/* line 1080 */
static FVal F_fn_188(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((((Same(Get(p_, A.kind_), P0->V[0])) && (Same(Get(p_, A.id_), P0->V[1]))) && Is(Get(p_, A.level_), A.error_)));
}

/* line 1072 */
static FVal F_fn_187(const FCall& C)
{
	FVal T1, T2;
	FVal out_ = NewArr();
	for (FIter Q1(Do(F_allRefs, {})); Q1.Next();)
	{
		FVal x_ = Q1.Value;
		{
			if (((!Is(Get(Get(x_, A.to_), A.kind_), A.place_) && !Truthy(Get(GetAt(P->KINDS_, Get(Get(x_, A.from_), A.kind_)), A.hidden_))) && !Truthy(Do(F_rec, {Get(Get(x_, A.to_), A.kind_), Get(Get(x_, A.to_), A.id_)}))))
			{
				Send(out_, A.push_, {Obj({{A.kind_, Get(Get(x_, A.from_), A.kind_)}, {A.id_, Get(Get(x_, A.from_), A.id_)}, {A.path_, Get(x_, A.path_)}, {A.level_, V(A.error_)}, {A.msg_, ((Truthy(Get(x_, A.empty_)) || !Truthy(Get(Get(x_, A.to_), A.id_))) ? (Add((Add((Add(V(K[1203]), (Truthy(Send(Rx(22), A.test_, {Get(GetAt(P->KINDS_, Get(Get(x_, A.to_), A.kind_)), A.one_)})) ? V(K[1204]) : V(K[1205])))), Get(GetAt(P->KINDS_, Get(Get(x_, A.to_), A.kind_)), A.one_))), V(K[10]))) : Cat({V(K[32]), Get(GetAt(P->KINDS_, Get(Get(x_, A.to_), A.kind_)), A.one_), V(K[33]), Get(Get(x_, A.to_), A.id_), V(K[34])}))}})});
			}
		}
	}
	for (FKeyIter Q2(P->KINDS_); Q2.Next();)
	{
		FVal kind_ = Q2.Value;
		{
			if (!Truthy(Get(GetAt(P->KINDS_, kind_), A.hidden_)))
			{
				for (FIter Q3(Do(F_all, {kind_})); Q3.Next();)
				{
					FVal r_ = Q3.Value;
					if (!Truthy(Send(ToText((T2 = Get(r_, A.title_), Truthy(T2) ? T2 : V(K[5]))), A.trim_, {})))
					{
						Send(out_, A.push_, {Obj({{A.kind_, kind_}, {A.id_, Get(r_, A.id_)}, {A.path_, V(A.title_)}, {A.level_, V(A.error_)}, {A.msg_, V(K[1206])}})});
					}
					for (FIter Q4(Do(F_issuesOf, {kind_, r_})); Q4.Next();)
					{
						FVal p_ = Q4.Value;
						{
							Send(out_, A.push_, {FObjB().Set(A.level_, V(A.error_)).Set(A.path_, V(K[5])).Spread(p_).Set(A.kind_, kind_).Set(A.id_, Get(r_, A.id_)).End()});
						}
					}
				}
			}
		}
	}
	for (FIter Q5(Get(P->D_, A.refused_)); Q5.Next();)
	{
		const FVal Q6 = AsList(Q5.Value);
		FVal k_ = ItemAt(Q6, 0);
		FVal msg_ = ItemAt(Q6, 1);
		{
			FEnvPtr E606 = NewEnv(nullptr, 2);
			FVal i_ = Send(k_, A.indexOf_, {V(K[31])});
			E606->V[0] = Send(k_, A.slice_, {FVal(0.), i_});
			E606->V[1] = Send(k_, A.slice_, {(Add(i_, FVal(1.)))});
			if (!Truthy(Send(out_, A.some_, {Fn(F_fn_188, E606)})))
			{
				Send(out_, A.push_, {Obj({{A.kind_, E606->V[0]}, {A.id_, E606->V[1]}, {A.path_, V(K[5])}, {A.level_, V(A.error_)}, {A.msg_, msg_}, {A.db_, FVal(true)}})});
			}
		}
	}
	return out_;
}

/* problems, line 1072 */
FVal F_problems(const FCall& C)
{
	return Do(F_once, {V(A.problems_), Fn(F_fn_187, nullptr)});
}

/* line 1083 */
static FVal F_fn_189(const FCall& C)
{
	FVal m_ = NewMap(FVal());
	for (FIter Q1(Do(F_problems, {})); Q1.Next();)
	{
		FVal p_ = Q1.Value;
		FVal k_ = (Add((Add(Get(p_, A.kind_), V(K[31]))), Get(p_, A.id_)));
		if (!Truthy(Send(m_, A.has_, {k_})))
		{
			Send(m_, A.set_, {k_, NewArr()});
		}
		Send(Send(m_, A.get_, {k_}), A.push_, {p_});
	}
	return m_;
}

/* problemsOf, line 1083 */
FVal F_problemsOf(const FCall& C)
{
	FVal T1;
	const FVal& kind_ = C[0];
	const FVal& id_ = C[1];
	return (T1 = Send(Do(F_once, {V(A.problemsBy_), Fn(F_fn_189, nullptr)}), A.get_, {(Add((Add(kind_, V(K[31]))), id_))}), Truthy(T1) ? T1 : NewArr());
}

/* blank, line 1093 */
FVal F_blank(const FCall& C)
{
	const FVal& v_ = C[0];
	return FVal(((((IsUndef(v_) || IsNull(v_)) || Is(v_, K[5])) || (Same(v_, FVal(false)))) || (IsType(v_, A.object_) && !Truthy(LenN(Keys(v_))))));
}

/* line 1094 */
static FVal F_fn_190(const FCall& C)
{
	const FVal& __ = C[0];
	const FVal& f_ = C[1];
	return Call(f_, {});
}

/* line 1103 */
static FVal F_fn_192(const FCall& C)
{
	const FVal& f_ = C[0];
	return FVal(!(Truthy(Do(F_blank, {Get(f_, A.from_)})) && Truthy(Do(F_blank, {Get(f_, A.to_)}))));
}

/* line 1094 */
static FVal F_fn_191(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FVal out_ = NewArr();
	for (FKeyIter Q1(P->KINDS_); Q1.Next();)
	{
		FVal kind_ = Q1.Value;
		FVal a_ = (T1 = GetAt(P0->V[0], kind_), Truthy(T1) ? T1 : NewObj());
		FVal b_ = (T2 = GetAt(P0->V[1], kind_), Truthy(T2) ? T2 : NewObj());
		if ((Same(a_, b_)))
		{
			continue;
		}
		for (FIter Q2(Do(F_uniq, {FArrB().Spread(Keys(a_)).Spread(Keys(b_)).End()})); Q2.Next();)
		{
			FVal id_ = Q2.Value;
			if ((Same(GetAt(a_, id_), GetAt(b_, id_))))
			{
				continue;
			}
			if (!Truthy(GetAt(a_, id_)))
			{
				Send(out_, A.push_, {Obj({{A.kind_, kind_}, {A.id_, id_}, {A.op_, V(A.added_)}, {A.to_, GetAt(b_, id_)}, {A.fields_, NewArr()}})});
			}
			else
			{
				if (!Truthy(GetAt(b_, id_)))
				{
					Send(out_, A.push_, {Obj({{A.kind_, kind_}, {A.id_, id_}, {A.op_, V(A.removed_)}, {A.from_, GetAt(a_, id_)}, {A.fields_, NewArr()}})});
				}
				else
				{
					if (!Truthy(Do(F_sameRows, {kind_, GetAt(a_, id_), GetAt(b_, id_)})))
					{
						Send(out_, A.push_, {Obj({{A.kind_, kind_}, {A.id_, id_}, {A.op_, V(A.edited_)}, {A.from_, GetAt(a_, id_)}, {A.to_, GetAt(b_, id_)}, {A.fields_, Send(Do(F_leafDiff, {GetAt(a_, id_), GetAt(b_, id_)}), A.filter_, {Fn(F_fn_192, P0)})}})});
					}
				}
			}
		}
	}
	return out_;
}

/* changes, line 1094 */
FVal F_changes(const FCall& C)
{
	FEnvPtr E619 = NewEnv(nullptr, 2);
	E619->V[0] = C[0];
	if (IsUndef(E619->V[0])) E619->V[0] = Get(P->S_, A.base_);
	E619->V[1] = C[1];
	if (IsUndef(E619->V[1])) E619->V[1] = Get(P->S_, A.db_);
	return Call((((Same(E619->V[0], Get(P->S_, A.base_))) && (Same(E619->V[1], Get(P->S_, A.db_)))) ? P->once_ : Fn(F_fn_190, E619)), {V(A.changes_), Fn(F_fn_191, E619)});
}

/* isChanged, line 1108 */
FVal F_isChanged(const FCall& C)
{
	FVal T1;
	const FVal& kind_ = C[0];
	const FVal& id_ = C[1];
	return FVal(((T1 = Do(F_rec, {kind_, id_}), !Same(T1, Do(F_rec, {kind_, id_, Get(P->S_, A.base_)}))) && !Truthy(Do(F_sameRows, {kind_, Do(F_rec, {kind_, id_}), Do(F_rec, {kind_, id_, Get(P->S_, A.base_)})}))));
}

/* sqlValue, line 1111 */
FVal F_sqlValue(const FCall& C)
{
	const FVal& v_ = C[0];
	return ((IsNull(v_) || IsUndef(v_)) ? V(A.NULL_) : (IsType(v_, A.number_) ? ToText(v_) : (IsType(v_, A.boolean_) ? (Truthy(v_) ? V(K[1207]) : V(K[30])) : (Add((Add(V(K[1208]), Send(ToText((IsType(v_, A.string_) ? v_ : JsonText(v_))), A.replace_, {Rx(23), V(K[1209])}))), V(K[1208]))))));
}

/* sqlText, line 1114 */
FVal F_sqlText(const FCall& C)
{
	const FVal& kind_ = C[0];
	const FVal& r_ = C[1];
	return Send(Send(Do(F_diffRows, {NewArr(), Do(F_rowsFast, {kind_, r_})}), A.map_, {P->sqlLine_}), A.join_, {V(K[1210])});
}

/* freePart, line 1120 */
FVal F_freePart(const FCall& C)
{
	FVal T1;
	const FVal& part_ = C[0];
	const FVal& want_ = C[1];
	const FVal& now_ = C[2];
	FVal used_ = NewSet(Send(FArrB().Spread(Do(F_all, {GetAt(P->PART_OF_, part_)})).Spread((Truthy(now_) ? Arr({now_}) : NewArr())).End(), A.flatMap_, {GetAt(P->PART_IDS_, part_)}));
	FVal base_ = Do(F_slug, {want_});
	FVal id_ = base_;
	double n_ = 2.;
	while (Truthy(Send(used_, A.has_, {id_})))
	{
		(id_ = (T1 = (Add(base_, V(A.__))), Add(T1, FVal((n_++)))));
	}
	return id_;
}

/* freeId, line 1123 */
FVal F_freeId(const FCall& C)
{
	FVal T1;
	const FVal& kind_ = C[0];
	const FVal& want_ = C[1];
	FVal db_ = C[2];
	if (IsUndef(db_)) db_ = Get(P->S_, A.db_);
	FVal base_ = (T1 = Do(F_slug, {want_}), Truthy(T1) ? T1 : Get(GetAt(P->KINDS_, kind_), A.kind_));
	if (!Truthy(Do(F_rec, {kind_, base_, db_})))
	{
		return base_;
	}
	double n_ = 2.;
	while (Truthy(Do(F_rec, {kind_, (Add((Add(base_, V(A.__))), FVal(n_))), db_})))
	{
		(n_++);
	}
	return (Add((Add(base_, V(A.__))), FVal(n_)));
}

/* renameKey, line 1125 */
FVal F_renameKey(const FCall& C)
{
	const FVal& r_ = C[0];
	const FVal& path_ = C[1];
	const FVal& to_ = C[2];
	FVal p_ = Send(path_, A.split_, {V(K[27])});
	FVal key_ = Send(p_, A.pop_, {});
	FVal at_ = (Truthy(LenN(p_)) ? Do(F_getAt, {r_, Send(p_, A.join_, {V(K[27])})}) : r_);
	FVal all__ = Entries(at_);
	for (FKeyIter Q1(at_); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			(Del(at_, k_));
		}
	}
	for (FIter Q2(all__); Q2.Next();)
	{
		const FVal Q3 = AsList(Q2.Value);
		FVal k_ = ItemAt(Q3, 0);
		FVal v_ = ItemAt(Q3, 1);
		{
			Put(at_, ((Same(k_, key_)) ? to_ : k_), v_);
		}
	}
	return FVal();
}

/* line 1128 */
static FVal F_fn_193(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal(((Same(Get(x_, A.kind_), P0->V[0])) && (Same(Get(x_, A.id_), P0->V[1]))));
}

/* renameInWorld, line 1127 */
FVal F_renameInWorld(const FCall& C)
{
	FEnvPtr E646 = NewEnv(nullptr, 2);
	E646->V[0] = C[0];
	E646->V[1] = C[1];
	const FVal& to_ = C[2];
	FVal w_ = Obj({{A.id_, V(A.start_)}, {A.data_, Do(F_clone, {Get(P->S_, A.world_)})}});
	FVal mine_ = Send(Do(F_refsOf, {V(A.world_), w_}), A.filter_, {Fn(F_fn_193, E646)});
	for (FIter Q1(mine_); Q1.Next();)
	{
		FVal u_ = Q1.Value;
		FVal v_ = (Truthy(Get(u_, A.as_)) ? Send(u_, A.as_, {to_}) : to_);
		if (Truthy(Get(u_, A.keyed_)))
		{
			Do(F_renameKey, {w_, Get(u_, A.path_), v_});
		}
		else
		{
			Do(F_setAt, {w_, Get(u_, A.path_), v_});
		}
	}
	if (Truthy(LenN(mine_)))
	{
		Put(P->S_, A.world_, Get(w_, A.data_));
	}
	return FVal();
}

/* kept, line 1134 */
static FVal F_kept_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& x_ = C[0];
	return Do(F_same, {(T2 = (T1 = Do(F_rec, {P0->V[0], Get(x_, A.id_), Get(P->S_, A.base_)}), IsNil(T1) ? FVal() : Get(T1, A.was_)), Truthy(T2) ? T2 : NewArr()), Get(x_, A.was_)});
}

/* line 1136 */
static FVal F_fn_194(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& x_ = C[0];
	return (T2 = (T1 = Get(x_, A.was_), Truthy(T1) ? FVal(!Truthy(Call(P0->V[3], {x_}))) : T1), Truthy(T2) ? Do(F_same, {Get(x_, A.was_), FArrB().Spread((T3 = Get(P0->V[2], A.was_), Truthy(T3) ? T3 : NewArr())).Add(P0->V[1]).End()}) : T2);
}

/* formerIds, line 1133 */
FVal F_formerIds(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E650 = NewEnv(nullptr, 4);
	E650->V[0] = C[0];
	const FVal& r_ = C[1];
	E650->V[1] = C[2];
	const FVal& to_ = C[3];
	FVal was_ = (T1 = Get(r_, A.was_), Truthy(T1) ? T1 : NewArr());
	E650->V[2] = Do(F_rec, {E650->V[0], E650->V[1], Get(P->S_, A.base_)});
	E650->V[3] = Fn(F_kept_1, E650);
	FVal given_ = (Truthy(E650->V[2]) ? Send(Do(F_all, {E650->V[0]}), A.some_, {Fn(F_fn_194, E650)}) : E650->V[2]);
	FVal list_ = (((Truthy(E650->V[2]) && !Truthy(given_)) && Truthy(Do(F_same, {(T2 = Get(E650->V[2], A.was_), Truthy(T2) ? T2 : NewArr()), was_}))) ? FArrB().Spread(was_).Add(E650->V[1]).End() : was_);
	return ((Truthy(LenN(list_)) && (Same(GetAt(list_, (LenN(list_) - 1.)), to_))) ? Send(list_, A.slice_, {FVal(0.), FVal((-1.))}) : list_);
}

/* line 1147 */
static FVal F_fn_195(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& b_ = C[0];
	return FVal((Same(GetAt(GetAt(P1->V[2], P0->V[0]), b_), b_)));
}

/* follow, line 1148 */
static FVal F_follow_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	const FVal& kind_ = C[0];
	const FVal& list_ = C[1];
	if (Truthy(Send(P0->V[3], A.has_, {list_})))
	{
		return Send(P0->V[3], A.get_, {list_});
	}
	FVal next_ = list_;
	for (FKeyIter Q1(list_); Q1.Next();)
	{
		FVal id_ = Q1.Value;
		FVal b_ = Do(F_savedAs, {P0->V[0], kind_, GetAt(list_, id_)});
		FVal t_ = (Truthy(b_) ? (T1 = GetAt(GetAt(P0->V[2], kind_), b_), Truthy(T1) ? T1 : b_) : b_);
		FVal want_ = ((Truthy(t_) && Truthy((T2 = GetAt(P0->V[1], kind_), IsNil(T2) ? FVal() : GetAt(T2, t_)))) ? ((Same(t_, id_)) ? (T3 = Get(GetAt(GetAt(P0->V[1], kind_), t_), A.was_), Truthy(T3) ? T3 : NewArr()) : FArrB().Spread((T4 = Get(GetAt(GetAt(P0->V[1], kind_), t_), A.was_), Truthy(T4) ? T4 : NewArr())).Add(t_).End()) : Null);
		if ((!Truthy(want_) || Truthy(Do(F_same, {want_, (T5 = Get(GetAt(list_, id_), A.was_), Truthy(T5) ? T5 : NewArr())}))))
		{
			continue;
		}
		if ((Same(next_, list_)))
		{
			(next_ = FObjB().Spread(list_).End());
		}
		Put(next_, id_, FObjB().Spread(GetAt(list_, id_)).Set(A.was_, want_).End());
		if (!Truthy(LenN(want_)))
		{
			(Del(GetAt(next_, id_), A.was_));
		}
	}
	Send(P0->V[3], A.set_, {list_, next_});
	return next_;
}

/* traceNames, line 1144 */
FVal F_traceNames(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	FEnvPtr E654 = NewEnv(nullptr, 4);
	E654->V[0] = C[0];
	E654->V[1] = C[1];
	E654->V[2] = NewObj();
	E654->V[3] = NewMap(FVal());
	for (FIter Q1(Keys(P->LAY_)); Q1.Next();)
	{
		FVal kind_ = Q1.Value;
		{
			for (FKeyIter Q2((T1 = GetAt(E654->V[1], kind_), Truthy(T1) ? T1 : NewObj())); Q2.Next();)
			{
				FVal id_ = Q2.Value;
				{
					if ((Truthy(Get(GetAt(GetAt(E654->V[1], kind_), id_), A.was_)) || Truthy((T2 = GetAt(E654->V[0], kind_), IsNil(T2) ? FVal() : (T3 = GetAt(T2, id_), IsNil(T3) ? FVal() : Get(T3, A.was_))))))
					{
						FVal b_ = Do(F_savedAs, {E654->V[0], kind_, GetAt(GetAt(E654->V[1], kind_), id_)});
						if (Truthy(b_))
						{
							Put((T4 = E654->V[2], T5 = kind_, T6 = Get(T4, T5), Truthy(T6) ? T6 : Put(T4, T5, NewObj())), b_, id_);
						}
					}
				}
			}
		}
	}
	for (FKeyIter Q3(E654->V[2]); Q3.Next();)
	{
		FEnvPtr E658 = NewEnv(E654, 1);
		E658->V[0] = Q3.Value;
		{
			if (Truthy(Send(Keys(GetAt(E654->V[2], E658->V[0])), A.every_, {Fn(F_fn_195, E658)})))
			{
				(Del(E654->V[2], E658->V[0]));
			}
		}
	}
	FVal follow_ = Fn(F_follow_1, E654);
	if (Truthy(LenN(Keys(E654->V[2]))))
	{
		for (FIter Q4(FArrB().Spread(Get(P->S_, A.undo_)).Spread(Get(P->S_, A.redo_)).End()); Q4.Next();)
		{
			FVal e_ = Q4.Value;
			{
				for (FKeyIter Q5(E654->V[2]); Q5.Next();)
				{
					FVal kind_ = Q5.Value;
					{
						if (Truthy(GetAt(Get(e_, A.db_), kind_)))
						{
							Put(e_, A.db_, FObjB().Spread(Get(e_, A.db_)).SetAt(kind_, Call(follow_, {kind_, GetAt(Get(e_, A.db_), kind_)})).End());
						}
					}
				}
			}
		}
	}
	return FVal();
}

/* line 1160 */
static FVal F_fn_196(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal(((Same(Get(Get(x_, A.to_), A.kind_), P0->V[0])) && (Same(Get(Get(x_, A.to_), A.id_), P0->V[1]))));
}

/* line 1164 */
static FVal F_fn_198(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Send(k_, A.startsWith_, {(Add((Add((Add(P0->V[0], V(K[27]))), P0->V[1])), V(K[27])))});
}

/* line 1161 */
static FVal F_fn_197(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& w_ = C[0];
	Send(w_, A.move_, {P0->V[0], P0->V[1], P0->V[2]});
	FVal own_ = Send(w_, A.rec_, {P0->V[0], P0->V[2]});
	FVal was_ = Do(F_formerIds, {P0->V[0], own_, P0->V[1], P0->V[2]});
	if (Truthy(LenN(was_)))
	{
		Put(own_, A.was_, was_);
	}
	else
	{
		(Del(own_, A.was_));
	}
	for (FIter Q1(P0->V[3]); Q1.Next();)
	{
		FVal u_ = Q1.Value;
		FVal r_ = Send(w_, A.rec_, {Get(Get(u_, A.from_), A.kind_), (((Same(Get(Get(u_, A.from_), A.kind_), P0->V[0])) && (Same(Get(Get(u_, A.from_), A.id_), P0->V[1]))) ? P0->V[2] : Get(Get(u_, A.from_), A.id_))});
		if (Truthy(Get(u_, A.keyed_)))
		{
			Do(F_renameKey, {r_, Get(u_, A.path_), (Truthy(Get(u_, A.as_)) ? Send(u_, A.as_, {P0->V[2]}) : P0->V[2])});
		}
		else
		{
			Do(F_setAt, {r_, Get(u_, A.path_), P0->V[2]});
		}
	}
	for (FKeyIter Q2((T1 = Get(Get(w_, A.db_), A.loc_), Truthy(T1) ? T1 : NewObj())); Q2.Next();)
	{
		FVal c_ = Q2.Value;
		FVal t_ = Get(GetAt(Get(Get(w_, A.db_), A.loc_), c_), A.texts_);
		FVal hit_ = Send(Keys(t_), A.filter_, {Fn(F_fn_198, P0)});
		if (Truthy(LenN(hit_)))
		{
			FVal L_ = Send(w_, A.rec_, {V(A.loc_), c_});
			for (FIter Q3(hit_); Q3.Next();)
			{
				FVal k_ = Q3.Value;
				(T2 = Get(L_, A.texts_), Put(T2, (T3 = (Add((Add((Add(P0->V[0], V(K[27]))), P0->V[2])), V(K[27]))), Add(T3, Send(k_, A.slice_, {FVal(LenN((Add((Add((Add(P0->V[0], V(K[27]))), P0->V[1])), V(K[27])))))}))), GetAt(Get(L_, A.texts_), k_)));
				(Del(Get(L_, A.texts_), k_));
			}
		}
	}
	return FVal();
}

/* renameId, line 1156 */
FVal F_renameId(const FCall& C)
{
	FVal T1;
	FEnvPtr E665 = NewEnv(nullptr, 4);
	E665->V[0] = C[0];
	E665->V[1] = C[1];
	E665->V[2] = C[2];
	if ((Same(E665->V[2], E665->V[1])))
	{
		return FVal(true);
	}
	if (!Truthy(Send(P->FLAT_, A.test_, {E665->V[2]})))
	{
		Do(F_toast, {V(K[1211]), V(A.bad_)});
		return FVal(false);
	}
	if (Truthy(Do(F_rec, {E665->V[0], E665->V[2]})))
	{
		Do(F_toast, {Cat({V(K[47]), E665->V[2], V(K[1212]), Get(Do(F_rec, {E665->V[0], E665->V[2]}), A.title_), V(K[10])}), V(A.bad_)});
		return FVal(false);
	}
	E665->V[3] = Send(Do(F_allRefs, {}), A.filter_, {Fn(F_fn_196, E665)});
	FVal ok_ = Do(F_edit, {(Add((Add((Add(V(K[1213]), E665->V[1])), V(K[1214]))), E665->V[2])), Fn(F_fn_197, E665)});
	if (Truthy(ok_))
	{
		Put(GetAt(Get(P->S_, A.undo_), (LenN(Get(P->S_, A.undo_)) - 1.)), A.rename_, Obj({{A.kind_, E665->V[0]}, {A.from_, E665->V[1]}, {A.to_, E665->V[2]}}));
		if ((Truthy(Get(Do(F_rec, {E665->V[0], E665->V[2]}), A.was_)) && !Truthy((T1 = GetAt(Get(P->D_, A.cols_), Get(GetAt(P->LAY_, E665->V[0]), A.t_)), IsNil(T1) ? FVal() : Get(T1, A.was_)))))
		{
			Do(F_addColumns, {Get(GetAt(P->LAY_, E665->V[0]), A.t_), V(A.was_)});
		}
		Do(F_renameInWorld, {E665->V[0], E665->V[1], E665->V[2]});
		FVal m_ = Get(GetAt(P->KINDS_, E665->V[0]), A.mod_);
		if ((Same(GetAt(Get(Get(P->S_, A.ui_), A.rec_), m_), (Add((Add(E665->V[0], V(K[31]))), E665->V[1])))))
		{
			Put(Get(Get(P->S_, A.ui_), A.rec_), m_, (Add((Add(E665->V[0], V(K[31]))), E665->V[2])));
		}
		Do(F_toast, {(Truthy(LenN(E665->V[3])) ? Cat({V(K[1215]), Do(F_plural, {FVal(LenN(E665->V[3])), V(A.reference_)}), V(K[1216])}) : V(K[1217]))});
	}
	return ok_;
}

/* line 1173 */
static FVal F_fn_199(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	Send(w_, A.add_, {P0->V[0], P0->V[2]});
	for (FIter Q1(Do(F_refsOf, {P0->V[0], P0->V[2]})); Q1.Next();)
	{
		FVal x_ = Q1.Value;
		{
			if (((Same(Get(x_, A.kind_), P0->V[0])) && (Same(Get(x_, A.id_), P0->V[1]))))
			{
				Do(F_setAt, {Send(w_, A.rec_, {P0->V[0], Get(P0->V[2], A.id_)}), Get(x_, A.path_), Get(P0->V[2], A.id_)});
			}
		}
	}
	return FVal();
}

/* duplicate, line 1169 */
FVal F_duplicate(const FCall& C)
{
	FVal T1;
	FEnvPtr E679 = NewEnv(nullptr, 3);
	E679->V[0] = C[0];
	E679->V[1] = C[1];
	FVal r_ = Do(F_rec, {E679->V[0], E679->V[1]});
	E679->V[2] = Do(F_clone, {r_});
	Put(E679->V[2], A.id_, Do(F_freeId, {E679->V[0], (Add(E679->V[1], V(A._copy_)))}));
	Put(E679->V[2], A.title_, (Add(Get(r_, A.title_), V(K[1218]))));
	(Del(E679->V[2], A.was_));
	(T1 = GetAt(P->KINDS_, E679->V[0]), !CanSend(T1, A.onCopy_) ? FVal() : Send(T1, A.onCopy_, {E679->V[2], r_}));
	if (Truthy(Do(F_edit, {(Add(V(K[1219]), Get(r_, A.title_))), Fn(F_fn_199, E679)})))
	{
		Do(F_go, {E679->V[0], Get(E679->V[2], A.id_)});
	}
	return FVal();
}

/* line 1178 */
static FVal F_fn_200(const FCall& C)
{
	const FVal& x_ = C[0];
	return Get(x_, A.id_);
}

/* line 1179 */
static FVal F_fn_201(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	Send(w_, A.drop_, {P0->V[0], P0->V[1]});
	FVal start_ = Do(F_clone, {Do(F_rec, {V(A.world_), V(A.start_)})});
	if ((Truthy(start_) && Truthy(Do(F_forgetIn, {Get(start_, A.data_), P0->V[0], P0->V[1]}))))
	{
		Send(w_, A.rec_, {V(A.world_), V(A.start_)});
		Put(Get(Get(w_, A.db_), A.world_), A.start_, start_);
	}
	return FVal();
}

/* run, line 1179 */
static FVal F_run_2(const FCall& C)
{
	return Do(F_stepHistory, {FVal(true)});
}

/* removeRecord, line 1175 */
FVal F_removeRecord(const FCall& C)
{
	FVal T1;
	FEnvPtr E682 = NewEnv(nullptr, 2);
	E682->V[0] = C[0];
	E682->V[1] = C[1];
	FVal r_ = Do(F_rec, {E682->V[0], E682->V[1]});
	FVal uses_ = Do(F_usesOf, {E682->V[0], E682->V[1]});
	if (Truthy(LenN(uses_)))
	{
		Put(P->S_, A.sheet_, Obj({{A.type_, V(A.uses_)}, {A.kind_, E682->V[0]}, {A.id_, E682->V[1]}, {A.blocked_, FVal(true)}}));
		Do(F_redrawAll, {});
		return FVal();
	}
	FVal m_ = Get(GetAt(P->KINDS_, E682->V[0]), A.mod_);
	FVal list_ = Send(Do(F_all, {E682->V[0]}), A.map_, {Fn(F_fn_200, E682)});
	FVal at_ = Send(list_, A.indexOf_, {E682->V[1]});
	if (Truthy(Do(F_edit, {(Add(V(K[1220]), Get(r_, A.title_))), Fn(F_fn_201, E682)})))
	{
		FVal next_ = (T1 = GetAt(list_, (Add(at_, FVal(1.)))), Truthy(T1) ? T1 : GetAt(list_, (Num(at_) - 1.)));
		Put(Get(Get(P->S_, A.ui_), A.rec_), m_, (Truthy(next_) ? (Add((Add(E682->V[0], V(K[31]))), next_)) : Null));
		Do(F_toast, {(Add(V(K[1221]), Get(r_, A.title_))), V(K[5]), Obj({{A.label_, V(A.Undo_)}, {A.run_, Fn(F_run_2, E682)}})});
	}
	return FVal();
}

/* settle, line 1182 */
FVal F_settle(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& kind_ = C[0];
	const FVal& r_ = C[1];
	FVal t_ = Get(GetAt(P->LAY_, kind_), A.t_);
	FVal cols_ = GetAt(Get(P->D_, A.cols_), t_);
	if (!Truthy(cols_))
	{
		return r_;
	}
	for (FIter Q1(GetAt(P->COLS_, t_)); Q1.Next();)
	{
		FVal c_ = Q1.Value;
		{
			if (((!Truthy(GetAt(cols_, Get(c_, A.col_))) && !Is(Get(c_, A.field_), A.id_)) && !IsUndef(Do(F_getAt, {r_, Send(Get(c_, A.path_), A.join_, {V(K[27])})}))))
			{
				FVal d_ = (Truthy(Get(c_, A.keep_)) ? (T3 = (T1 = GetAt(Get(P->D_, A.pattern_), t_), IsNil(T1) ? FVal() : (T2 = GetAt(T1, Get(c_, A.col_)), IsNil(T2) ? FVal() : Get(T2, A.dflt_))), IsNil(T3) ? Null : T3) : Null);
				if (IsNull(d_))
				{
					(T4 = Do(F_getAt, {r_, Send(Send(Get(c_, A.path_), A.slice_, {FVal(0.), FVal((-1.))}), A.join_, {V(K[27])})}), IsNil(T4) || Del(T4, GetAt(Get(c_, A.path_), (LenN(Get(c_, A.path_)) - 1.))));
				}
				else
				{
					Do(F_setAt, {r_, Send(Get(c_, A.path_), A.join_, {V(K[27])}), (Is(Get(c_, A.type_), A.j_) ? JsonParse(d_) : d_)});
				}
			}
		}
	}
	return r_;
}

/* line 1189 */
static FVal F_fn_202(const FCall& C)
{
	const FVal& t_ = C[0];
	return FVal(!Truthy(Send(Get(P->D_, A.has_), A.has_, {t_})));
}

/* line 1191 */
static FVal F_fn_203(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	return Send(w_, A.add_, {P0->V[0], P0->V[1]});
}

/* createRecord, line 1187 */
FVal F_createRecord(const FCall& C)
{
	FEnvPtr E692 = NewEnv(nullptr, 2);
	E692->V[0] = C[0];
	const FVal& name_ = C[1];
	const FVal& extra_ = C[2];
	FVal was_ = Get(P->D_, A.added_);
	FVal miss_ = Send(Do(F_tablesOf, {E692->V[0]}), A.filter_, {Fn(F_fn_202, E692)});
	if ((Truthy(LenN(miss_)) && !Truthy(Do(F_grow, {Do(F_ddlOf, {miss_})}))))
	{
		return Null;
	}
	FVal id_ = Do(F_freeId, {E692->V[0], name_});
	E692->V[1] = Do(F_settle, {E692->V[0], FObjB().Set(A.id_, id_).Set(A.title_, Send(name_, A.trim_, {})).Spread(Do(F_fit, {Send(GetAt(P->KINDS_, E692->V[0]), A.make_, {id_})})).Spread(extra_).End()});
	if (!Truthy(Do(F_edit, {(Add(V(K[1222]), Get(E692->V[1], A.title_))), Fn(F_fn_203, E692)})))
	{
		return Null;
	}
	if (Truthy(LenN(miss_)))
	{
		Put(GetAt(Get(P->S_, A.undo_), (LenN(Get(P->S_, A.undo_)) - 1.)), A.added_, was_);
		Do(F_toast, {Cat({Send(miss_, A.join_, {V(K[215])}), V(K[6]), ((LenN(miss_) > 1.) ? V(A.are_) : V(A.is_)), V(K[1223]), Get(P->D_, A.name_), V(K[1224]), ((LenN(miss_) > 1.) ? V(A.them_) : V(A.it_)), V(K[10])})});
	}
	return E692->V[1];
}

/* go, line 1194 */
FVal F_go(const FCall& C)
{
	FVal T1;
	const FVal& kind_ = C[0];
	const FVal& id_ = C[1];
	const FVal& focus_ = C[2];
	if (Truthy(Do(F_heldBack, {})))
	{
		return FVal();
	}
	if (Is(kind_, A.home_))
	{
		Put(Get(P->S_, A.ui_), A.module_, V(A.home_));
		Do(F_saveLayout, {});
		return Do(F_redrawAll, {});
	}
	FVal k_ = GetAt(P->KINDS_, kind_);
	if (!Truthy(k_))
	{
		return FVal();
	}
	Put(Get(P->S_, A.ui_), A.module_, Get(k_, A.mod_));
	if ((Truthy(id_) && Truthy(Do(F_rec, {kind_, id_}))))
	{
		Put(Get(Get(P->S_, A.ui_), A.rec_), Get(k_, A.mod_), (Add((Add(kind_, V(K[31]))), id_)));
	}
	Put(P->S_, A.sheet_, Null);
	Do(F_closePops, {});
	if (Is(Get(Get(P->S_, A.ui_), A.over_), A.lib_))
	{
		Put(Get(P->S_, A.ui_), A.over_, Null);
	}
	if (Truthy(focus_))
	{
		(T1 = Get(P->S_, A.ui_), Put(T1, A.focus_, Obj({{A.kind_, kind_}, {A.id_, id_}, {A.path_, focus_}, {A.at_, FVal(DateNow())}})));
		if (Truthy(Do(F_lies, {V(A.insp_)})))
		{
			Put(Get(P->S_, A.ui_), A.over_, V(A.insp_));
		}
		else
		{
			Put(Get(P->S_, A.ui_), A.insp_, FVal(true));
		}
	}
	Do(F_saveLayout, {});
	Do(F_redrawAll, {});
	return FVal();
}

/* node, line 1118 */
static FVal F_node_1(const FCall& C)
{
	FVal T1;
	const FVal& d_ = C[0];
	return Keys((T1 = Get(d_, A.nodes_), Truthy(T1) ? T1 : NewObj()));
}

/* line 1118 */
static FVal F_fn_205(const FCall& C)
{
	const FVal& t_ = C[0];
	return Get(t_, A.id_);
}

/* line 1118 */
static FVal F_fn_204(const FCall& C)
{
	FVal T1;
	const FVal& n_ = C[0];
	return Send((T1 = Get(n_, A.texts_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_205, nullptr)});
}

/* text, line 1118 */
static FVal F_text_1(const FCall& C)
{
	FVal T1;
	const FVal& d_ = C[0];
	return Send(Values((T1 = Get(d_, A.nodes_), Truthy(T1) ? T1 : NewObj())), A.flatMap_, {Fn(F_fn_204, nullptr)});
}

/* line 1118 */
static FVal F_fn_206(const FCall& C)
{
	const FVal& e_ = C[0];
	return Get(e_, A.id_);
}

/* edge, line 1118 */
static FVal F_edge_1(const FCall& C)
{
	FVal T1;
	const FVal& d_ = C[0];
	return Send((T1 = Get(d_, A.edges_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_206, nullptr)});
}

/* line 1118 */
static FVal F_fn_207(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.id_);
}

/* step, line 1118 */
static FVal F_step_2(const FCall& C)
{
	FVal T1;
	const FVal& q_ = C[0];
	return Send((T1 = Get(q_, A.steps_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_207, nullptr)});
}

/* line 1118 */
static FVal F_fn_208(const FCall& C)
{
	const FVal& e_ = C[0];
	return Get(e_, A.id_);
}

/* entry, line 1118 */
static FVal F_entry_1(const FCall& C)
{
	FVal T1;
	const FVal& t_ = C[0];
	return Send((T1 = Get(t_, A.entries_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_208, nullptr)});
}

/* inner, line 1122 */
FVal F_inner(const FCall& C)
{
	const FVal& id_ = C[0];
	const FVal& owner_ = C[1];
	return (Truthy(Send(id_, A.startsWith_, {(Add(owner_, V(A.__)))})) ? Send(id_, A.slice_, {FVal((LenN(owner_) + 1.))}) : id_);
}

/* savedAs, line 1141 */
FVal F_savedAs(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& base_ = C[0];
	const FVal& kind_ = C[1];
	const FVal& r_ = C[2];
	FVal was_ = (T1 = Get(r_, A.was_), Truthy(T1) ? T1 : NewArr());
	FVal here_ = (T2 = GetAt(base_, kind_), IsNil(T2) ? FVal() : GetAt(T2, Get(r_, A.id_)));
	FVal b_ = GetAt(was_, (LenN(was_) - 1.));
	return ((Truthy(here_) && Truthy(Do(F_same, {(T3 = Get(here_, A.was_), Truthy(T3) ? T3 : NewArr()), was_}))) ? Get(r_, A.id_) : (((Truthy(b_) && Truthy((T4 = GetAt(base_, kind_), IsNil(T4) ? FVal() : GetAt(T4, b_)))) && Truthy(Do(F_same, {(T5 = Get(GetAt(GetAt(base_, kind_), b_), A.was_), Truthy(T5) ? T5 : NewArr()), Send(was_, A.slice_, {FVal(0.), FVal((-1.))})}))) ? b_ : Null));
}

/* current, line 1206 */
FVal F_current(const FCall& C)
{
	FVal T1;
	FVal mod_ = C[0];
	if (IsUndef(mod_)) mod_ = Get(Get(P->S_, A.ui_), A.module_);
	FVal v_ = (T1 = GetAt(Get(Get(P->S_, A.ui_), A.rec_), mod_), Truthy(T1) ? T1 : GetAt(P->SHOW_, mod_));
	if (Truthy(v_))
	{
		const FVal Q1 = Send(v_, A.split_, {V(K[31])});
		const FVal Q2 = AsList(Q1);
		FVal k_ = ItemAt(Q2, 0);
		FVal id_ = ItemAt(Q2, 1);
		if (Truthy(Do(F_rec, {k_, id_})))
		{
			return Obj({{A.kind_, k_}, {A.id_, id_}, {A.r_, Do(F_rec, {k_, id_})}});
		}
	}
	for (FIter Q3(Get(GetAt(P->MOD_, mod_), A.kinds_)); Q3.Next();)
	{
		FVal k_ = Q3.Value;
		FVal r_ = GetAt(Do(F_all, {k_}), 0.);
		if (Truthy(r_))
		{
			return Obj({{A.kind_, k_}, {A.id_, Get(r_, A.id_)}, {A.r_, r_}});
		}
	}
	return Null;
}

/* toRow, line 1281 */
FVal F_toRow(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& table_ = C[0];
	const FVal& o_ = C[1];
	const FVal& more_ = C[2];
	FVal row_ = FObjB().Spread(more_).End();
	FVal info_ = (T1 = GetAt(Get(P->D_, A.cols_), table_), Truthy(T1) ? T1 : NewObj());
	for (FIter Q1(GetAt(P->COLS_, table_)); Q1.Next();)
	{
		FVal c_ = Q1.Value;
		FVal v_ = o_;
		for (FIter Q2(Get(c_, A.path_)); Q2.Next();)
		{
			FVal p_ = Q2.Value;
			{
				(v_ = (T2 = v_, IsNil(T2) ? FVal() : GetAt(T2, p_)));
			}
		}
		(T3 = Get(c_, A.col_), Put(row_, T3, Do(F_inSQL, {c_, v_, GetAt(info_, Get(c_, A.col_))})));
	}
	return AssignAll({row_, Get(o_, A.extra_)});
}

/* line 1294 */
static FVal F_fn_209(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal(!Truthy(Send(P0->V[1], A.has_, {k_})));
}

/* line 1294 */
static FVal F_fn_210(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Arr({k_, GetAt(P0->V[0], k_)});
}

/* fromRow, line 1286 */
FVal F_fromRow(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	FEnvPtr E757 = NewEnv(nullptr, 2);
	const FVal& table_ = C[0];
	E757->V[0] = C[1];
	FVal into_ = C[2];
	if (IsUndef(into_)) into_ = NewObj();
	FVal skip_ = C[3];
	if (IsUndef(skip_)) skip_ = NewArr();
	FVal info_ = (T1 = GetAt(Get(P->D_, A.cols_), table_), Truthy(T1) ? T1 : NewObj());
	E757->V[1] = NewSet(skip_);
	for (FIter Q1(GetAt(P->COLS_, table_)); Q1.Next();)
	{
		FVal c_ = Q1.Value;
		Send(E757->V[1], A.add_, {Get(c_, A.col_)});
		FVal raw_ = GetAt(E757->V[0], Get(c_, A.col_));
		FVal d_ = (T3 = (T2 = GetAt(info_, Get(c_, A.col_)), IsNil(T2) ? FVal() : Get(T2, A.dflt_)), IsNil(T3) ? Null : T3);
		if ((IsUndef(raw_) && Truthy(Get(c_, A.keep_))))
		{
			(raw_ = (T4 = GetAt(Get(P->D_, A.pattern_), table_), IsNil(T4) ? FVal() : (T5 = GetAt(T4, Get(c_, A.col_)), IsNil(T5) ? FVal() : Get(T5, A.dflt_))));
		}
		if (((IsUndef(raw_) || IsNull(raw_)) || (!Truthy(Get(c_, A.keep_)) && (Same(raw_, d_)))))
		{
			continue;
		}
		FVal v_ = (Is(Get(c_, A.type_), A.j_) ? JsonParse(raw_) : (Is(Get(c_, A.type_), A.b_) ? FVal(!!Truthy(raw_)) : raw_));
		if (IsNull(v_))
		{
			continue;
		}
		FVal at_ = into_;
		for (FIter Q2(Send(Get(c_, A.path_), A.slice_, {FVal(0.), FVal((-1.))})); Q2.Next();)
		{
			FVal p_ = Q2.Value;
			{
				(at_ = (T6 = at_, T7 = p_, T8 = Get(T6, T7), Truthy(T8) ? T8 : Put(T6, T7, NewObj())));
			}
		}
		Put(at_, GetAt(Get(c_, A.path_), (LenN(Get(c_, A.path_)) - 1.)), v_);
	}
	FVal extra_ = Send(Keys(E757->V[0]), A.filter_, {Fn(F_fn_209, E757)});
	if (Truthy(LenN(extra_)))
	{
		Put(into_, A.extra_, FObjB().Spread(Get(into_, A.extra_)).Spread(FromEntries(Send(extra_, A.map_, {Fn(F_fn_210, E757)}))).End());
	}
	return into_;
}

/* line 1302 */
static FVal F_fn_211(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2, T3, T4, T5;
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	Send(P2->V[0], A.push_, {Obj({{A.table_, Get(P0->V[0], A.t_)}, {A.row_, Do(F_toRow, {Get(P0->V[0], A.t_), x_, FObjB().Spread(Send(P0->V[0], A.fk_, FArrB().Spread(P1->V[0]).List())).Spread(Get(P0->V[0], A.only_)).Spread((Truthy(Get(P0->V[0], A.sort_)) ? Obj({{A.sort_, i_}}) : NewObj())).End()})}})});
	if (Truthy(Get(P0->V[0], A.desk_)))
	{
		FVal own_ = NewObj();
		for (FIter Q1(Get(P0->V[0], A.desk_)); Q1.Next();)
		{
			FVal f_ = Q1.Value;
			{
				if (!IsUndef(GetAt(x_, f_)))
				{
					Put(own_, f_, GetAt(x_, f_));
				}
			}
		}
		if (Truthy(LenN(Keys(own_))))
		{
			Put((T1 = (T2 = P1->V[1], T3 = Get(T2, A.parts_), Truthy(T3) ? T3 : Put(T2, A.parts_, NewObj())), T4 = Get(P0->V[0], A.at_), T5 = Get(T1, T4), Truthy(T5) ? T5 : Put(T1, T4, NewObj())), Get(x_, A.id_), own_);
		}
	}
	Call(P2->V[1], {P0->V[0], x_, FArrB().Spread(P1->V[0]).Add(x_).End(), P1->V[1]});
	return FVal();
}

/* kids, line 1302 */
static FVal F_kids_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	FEnvPtr E767 = NewEnv(P0, 2);
	const FVal& l_ = C[0];
	const FVal& o_ = C[1];
	E767->V[0] = C[2];
	E767->V[1] = C[3];
	for (FIter Q1((T1 = Get(l_, A.kids_), Truthy(T1) ? T1 : NewArr())); Q1.Next();)
	{
		FEnvPtr E768 = NewEnv(E767, 1);
		E768->V[0] = Q1.Value;
		FVal list_ = (Truthy(Get(E768->V[0], A.map_)) ? Values((T2 = GetAt(o_, Get(E768->V[0], A.at_)), Truthy(T2) ? T2 : NewObj())) : (T3 = GetAt(o_, Get(E768->V[0], A.at_)), Truthy(T3) ? T3 : NewArr()));
		Send(list_, A.forEach_, {Fn(F_fn_211, E768)});
	}
	return FVal();
}

/* rowsOf, line 1298 */
FVal F_rowsOf(const FCall& C)
{
	FVal T1;
	FEnvPtr E763 = NewEnv(nullptr, 2);
	const FVal& kind_ = C[0];
	const FVal& r_ = C[1];
	FVal db_ = C[2];
	if (IsUndef(db_)) db_ = Get(P->S_, A.db_);
	if ((Is(kind_, A.world_) && (!Same(db_, Get(P->S_, A.db_)))))
	{
		FVal now_ = Get(P->S_, A.db_);
		FVal kept_ = P->derived_;
		Put(P->S_, A.db_, db_);
		(P->derived_ = NewMap(FVal()));
		{
			FFinally Q1([&]()
			{
				Put(P->S_, A.db_, now_);
				(P->derived_ = kept_);
			});
			{
				return Do(F_worldRows, {Get(r_, A.data_), FVal(true)});
			}
		}
	}
	if (Is(kind_, A.world_))
	{
		return Do(F_worldRows, {Get(r_, A.data_), FVal(true)});
	}
	FVal L_ = GetAt(P->LAY_, kind_);
	E763->V[0] = NewArr();
	FVal desk_ = NewObj();
	FVal src_ = (Truthy(Get(L_, A.out_)) ? Send(L_, A.out_, {r_}) : r_);
	E763->V[1] = Fn(F_kids_1, E763);
	if (Truthy(Get(L_, A.t_)))
	{
		Send(E763->V[0], A.push_, {Obj({{A.table_, Get(L_, A.t_)}, {A.row_, Do(F_toRow, {Get(L_, A.t_), src_})}})});
		for (FIter Q2((T1 = Get(L_, A.more_), Truthy(T1) ? T1 : NewArr())); Q2.Next();)
		{
			FVal t_ = Q2.Value;
			{
				Send(E763->V[0], A.push_, {Obj({{A.table_, t_}, {A.row_, FObjB().SetAt(GetAt(Keys(Get(GetAt(E763->V[0], 0.), A.row_)), 0.), Get(r_, A.id_)).Spread(Do(F_toRow, {t_, src_})).End()}})});
			}
		}
	}
	Call(E763->V[1], {L_, src_, Arr({r_}), desk_});
	if (!Is(kind_, A.dialogue_))
	{
		FVal d_ = FObjB().Spread(((Same(Get(L_, A.desk_), FVal(true))) ? Do(F__omit, {src_, V(A.id_), V(A._rows_)}) : Get(src_, A.desk_))).Spread(desk_).End();
		if (IsArr(Get(L_, A.desk_)))
		{
			for (FIter Q3(Get(L_, A.desk_)); Q3.Next();)
			{
				FVal f_ = Q3.Value;
				{
					if (!IsUndef(GetAt(src_, f_)))
					{
						Put(d_, f_, GetAt(src_, f_));
					}
				}
			}
		}
		if (Truthy(LenN(Keys(d_))))
		{
			Send(E763->V[0], A.push_, {Obj({{A.table_, V(A.editor_desk_)}, {A.row_, Obj({{A.kind_, kind_}, {A.id_, Get(r_, A.id_)}, {A.desk_, JsonText(d_)}})}})});
		}
	}
	return E763->V[0];
}

/* line 1317 */
static FVal F_fn_212(const FCall& C)
{
	const FVal& x_ = C[0];
	return Arr({Get(x_, A.id_), JsonParse(Get(x_, A.desk_))});
}

/* line 1319 */
static FVal F_fn_213(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	FVal v_ = ItemAt(Q1, 1);
	return Cat({k_, V(K[1230]), v_, V(K[1208])});
}

/* line 1319 */
static FVal F_fn_214(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return GetAt(P0->V[0], c_);
}

/* group, line 1319 */
static FVal F_group_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& keys_ = C[1];
	FVal m_ = NewMap(FVal());
	if (!Truthy(Send(Get(P->D_, A.has_), A.has_, {Get(l_, A.t_)})))
	{
		return m_;
	}
	FVal w_ = (Truthy(Get(l_, A.only_)) ? (Add(V(K[1229]), Send(Send(Entries(Get(l_, A.only_)), A.map_, {Fn(F_fn_213, P0)}), A.join_, {V(K[1231])}))) : V(K[5]));
	for (FIter Q1(Call(P0->V[0], {Cat({V(K[1232]), Get(l_, A.t_), w_, (Truthy(Get(l_, A.sort_)) ? V(K[1233]) : V(K[5]))})})); Q1.Next();)
	{
		FEnvPtr E782 = NewEnv(P0, 1);
		E782->V[0] = Q1.Value;
		FVal k_ = Send(Send(keys_, A.map_, {Fn(F_fn_214, E782)}), A.join_, {V(K[1234])});
		if (!Truthy(Send(m_, A.has_, {k_})))
		{
			Send(m_, A.set_, {k_, NewArr()});
		}
		Send(Send(m_, A.get_, {k_}), A.push_, {E782->V[0]});
	}
	return m_;
}

/* line 1320 */
static FVal F_fn_215(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& k_ = C[0];
	FVal probe_ = Send(k_, A.fk_, {Obj({{A.id_, V(K[0])}}), Obj({{A.id_, V(K[1])}})});
	FVal keys_ = Keys(probe_);
	return Obj({{A.k_, k_}, {A.keys_, keys_}, {A.rows_, Call(P1->V[1], {k_, keys_})}, {A.kids_, Call(P1->V[2], {k_, (Add(P0->V[0], FVal(1.)))})}});
}

/* plan, line 1320 */
static FVal F_plan_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E785 = NewEnv(P0, 1);
	const FVal& l_ = C[0];
	E785->V[0] = C[1];
	return Send((T1 = Get(l_, A.kids_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_215, E785)});
}

/* line 1321 */
static FVal F_fn_216(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return GetAt(P0->V[0], c_);
}

/* line 1321 */
static FVal F_fn_217(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnv* const P3 = P2->Up;
	FVal T1, T2, T3;
	const FVal& row_ = C[0];
	FVal x_ = Do(F_fromRow, {Get(P1->V[0], A.t_), row_, (Truthy(Get(P1->V[0], A.pair_)) ? NewArr() : NewObj()), FArrB().Spread(P1->V[1]).Add(V(A.sort_)).Spread(Keys((T1 = Get(P1->V[0], A.only_), Truthy(T1) ? T1 : NewObj()))).End()});
	if (Truthy(Get(P1->V[0], A.desk_)))
	{
		AssignAll({x_, (T2 = P2->V[1], IsNil(T2) ? FVal() : (T3 = GetAt(T2, Get(P1->V[0], A.at_)), IsNil(T3) ? FVal() : GetAt(T3, Get(x_, A.id_))))});
	}
	Call(P3->V[3], {P1->V[2], x_, FArrB().Spread(P2->V[0]).Add(x_).End(), P2->V[1]});
	return x_;
}

/* line 1321 */
static FVal F_fn_218(const FCall& C)
{
	const FVal& x_ = C[0];
	return Arr({Get(x_, A.id_), x_});
}

/* fill, line 1321 */
static FVal F_fill_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E787 = NewEnv(P0, 2);
	const FVal& P_ = C[0];
	const FVal& o_ = C[1];
	E787->V[0] = C[2];
	E787->V[1] = C[3];
	for (FIter Q1(P_); Q1.Next();)
	{
		FEnvPtr E788 = NewEnv(E787, 3);
		const FVal Q2 = Q1.Value;
		E788->V[0] = Get(Q2, A.k_);
		E788->V[1] = Get(Q2, A.keys_);
		FVal rows_ = Get(Q2, A.rows_);
		E788->V[2] = Get(Q2, A.kids_);
		{
			FEnvPtr E789 = NewEnv(E788, 1);
			E789->V[0] = Send(E788->V[0], A.fk_, FArrB().Spread(E787->V[0]).List());
			FVal list_ = Send((T1 = Send(rows_, A.get_, {Send(Send(E788->V[1], A.map_, {Fn(F_fn_216, E789)}), A.join_, {V(K[1234])})}), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_217, E789)});
			if (((!Truthy(LenN(list_)) && !Truthy(Get(E788->V[0], A.map_))) && Is(Get(E788->V[0], A.t_), A.dialogue_text_)))
			{
				continue;
			}
			(T2 = Get(E788->V[0], A.at_), Put(o_, T2, (Truthy(Get(E788->V[0], A.map_)) ? FromEntries(Send(list_, A.map_, {Fn(F_fn_218, E789)})) : list_)));
		}
	}
	return FVal();
}

/* line 1322 */
static FVal F_fn_219(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal id_ = ItemAt(Q1, 0);
	FVal d_ = ItemAt(Q1, 1);
	return Obj({{A.id_, id_}, {A.d_, d_}});
}

/* line 1323 */
static FVal F_fn_221(const FCall& C)
{
	const FVal& x_ = C[0];
	return Arr({GetAt(Values(x_), 0.), x_});
}

/* line 1323 */
static FVal F_fn_220(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return Arr({t_, NewMap(Send((Truthy(Send(Get(P->D_, A.has_), A.has_, {t_})) ? Call(P0->V[0], {Cat({V(K[1232]), t_})}) : NewArr()), A.map_, {Fn(F_fn_221, P0)}))});
}

/* readKind, line 1316 */
FVal F_readKind(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E778 = NewEnv(nullptr, 4);
	const FVal& kind_ = C[0];
	E778->V[0] = C[1];
	FVal L_ = GetAt(P->LAY_, kind_);
	FVal out_ = NewObj();
	FVal desks_ = NewMap((Truthy(Send(Get(P->D_, A.has_), A.has_, {V(A.editor_desk_)})) ? Send(Call(E778->V[0], {V(K[1228]), Arr({kind_})}), A.map_, {Fn(F_fn_212, E778)}) : NewArr()));
	if ((Truthy(Get(L_, A.t_)) && !Truthy(Send(Get(P->D_, A.has_), A.has_, {Get(L_, A.t_)}))))
	{
		return out_;
	}
	E778->V[1] = Fn(F_group_2, E778);
	E778->V[2] = Fn(F_plan_1, E778);
	FVal P_ = Call(E778->V[2], {L_, FVal(0.)});
	E778->V[3] = Fn(F_fill_1, E778);
	FVal heads_ = (Truthy(Get(L_, A.t_)) ? Call(E778->V[0], {Cat({V(K[1232]), Get(L_, A.t_), V(K[1235])})}) : Send(FArrB().Spread(desks_).End(), A.map_, {Fn(F_fn_219, E778)}));
	FVal more_ = Send((T1 = Get(L_, A.more_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_220, E778)});
	for (FIter Q1(heads_); Q1.Next();)
	{
		FVal row_ = Q1.Value;
		FVal o_ = (Truthy(Get(L_, A.t_)) ? Do(F_fromRow, {Get(L_, A.t_), row_}) : FObjB().Set(A.id_, Get(row_, A.id_)).Spread(Get(row_, A.d_)).End());
		FVal d_ = (Is(kind_, A.dialogue_) ? Null : (Truthy(Get(L_, A.t_)) ? (T2 = Send(desks_, A.get_, {Get(o_, A.id_)}), Truthy(T2) ? T2 : NewObj()) : NewObj()));
		for (FIter Q2(more_); Q2.Next();)
		{
			const FVal Q3 = AsList(Q2.Value);
			FVal t_ = ItemAt(Q3, 0);
			FVal m_ = ItemAt(Q3, 1);
			{
				if (Truthy(Send(m_, A.has_, {Get(o_, A.id_)})))
				{
					Do(F_fromRow, {t_, Send(m_, A.get_, {Get(o_, A.id_)}), o_, Arr({GetAt(Keys(Send(m_, A.get_, {Get(o_, A.id_)})), 0.)})});
				}
			}
		}
		if (Truthy(d_))
		{
			const FVal Q4 = d_;
			FVal parts_ = Get(Q4, A.parts_);
			FVal own_ = Omit(Q4, {A.parts_});
			if (IsArr(Get(L_, A.desk_)))
			{
				for (FIter Q5(Get(L_, A.desk_)); Q5.Next();)
				{
					FVal f_ = Q5.Value;
					{
						if (!IsUndef(GetAt(own_, f_)))
						{
							Put(o_, f_, GetAt(own_, f_));
							(Del(own_, f_));
						}
					}
				}
			}
			if (Truthy(Get(L_, A.t_)))
			{
				Put(o_, A.desk_, own_);
			}
			Call(E778->V[3], {P_, o_, Arr({o_}), parts_});
		}
		else
		{
			Call(E778->V[3], {P_, o_, Arr({o_})});
		}
		(T3 = Get(o_, A.id_), Put(out_, T3, (Truthy(Get(L_, A.into_)) ? Send(L_, A.into_, {o_}) : o_)));
	}
	return out_;
}

/* line 1253 */
static FVal F_fn_223(const FCall& C)
{
	const FVal& c_ = C[0];
	const FVal Q1 = Send(Rx(24), A.exec_, {c_});
	const FVal Q2 = AsList(Q1);
	FVal col_ = ItemAt(Q2, 1);
	FVal field_ = ItemAt(Q2, 2);
	FVal type_ = ItemAt(Q2, 3);
	FVal keep_ = ItemAt(Q2, 4);
	return Obj({{A.col_, col_}, {A.field_, (Truthy(field_) ? field_ : col_)}, {A.path_, Send((Truthy(field_) ? field_ : col_), A.split_, {V(K[10])})}, {A.type_, type_}, {A.keep_, FVal(!!Truthy(keep_))}});
}

/* line 1253 */
static FVal F_fn_222(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal t_ = ItemAt(Q1, 0);
	FVal s_ = ItemAt(Q1, 1);
	return Arr({t_, Send(Send(s_, A.split_, {V(K[6])}), A.map_, {Fn(F_fn_223, nullptr)})});
}

/* fk, line 1258 */
static FVal F_fk_1(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.loot_table_id_, Get(r_, A.id_)}});
}

/* fk, line 1259 */
static FVal F_fk_2(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.dialogue_id_, Get(r_, A.id_)}});
}

/* fk, line 1259 */
static FVal F_fk_3(const FCall& C)
{
	const FVal& r_ = C[0];
	const FVal& n_ = C[1];
	return Obj({{A.dialogue_node_id_, Get(n_, A.id_)}});
}

/* fk, line 1259 */
static FVal F_fk_4(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.dialogue_id_, Get(r_, A.id_)}});
}

/* fk, line 1260 */
static FVal F_fk_5(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.quest_id_, Get(r_, A.id_)}});
}

/* fk, line 1261 */
static FVal F_fk_6(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.progression_track_id_, Get(r_, A.id_)}});
}

/* fk, line 1261 */
static FVal F_fk_7(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.progression_track_id_, Get(r_, A.id_)}});
}

/* fk, line 1263 */
static FVal F_fk_8(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.rule_setting_id_, Get(r_, A.id_)}});
}

/* line 1263 */
static FVal F_fn_224(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal scope_ = ItemAt(Q1, 0);
	FVal value_ = ItemAt(Q1, 1);
	return Obj({{A.kind_, V(A.place_)}, {A.scope_, scope_}, {A.value_, value_}});
}

/* line 1263 */
static FVal F_fn_225(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal scope_ = ItemAt(Q1, 0);
	FVal value_ = ItemAt(Q1, 1);
	return Obj({{A.kind_, V(A.job_)}, {A.scope_, scope_}, {A.value_, value_}});
}

/* out, line 1263 */
static FVal F_out_1(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return FObjB().Spread(r_).Set(A._rows_, FArrB().Spread(Send(Entries((T1 = Get(r_, A.places_), Truthy(T1) ? T1 : NewObj())), A.map_, {Fn(F_fn_224, nullptr)})).Spread(Send(Entries((T2 = Get(r_, A.pinned_), Truthy(T2) ? T2 : NewObj())), A.map_, {Fn(F_fn_225, nullptr)})).End()).End();
}

/* line 1263 */
static FVal F_fn_226(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal(Is(Get(x_, A.kind_), A.place_));
}

/* line 1263 */
static FVal F_fn_227(const FCall& C)
{
	const FVal& x_ = C[0];
	return Arr({Get(x_, A.scope_), Get(x_, A.value_)});
}

/* line 1263 */
static FVal F_fn_228(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal(Is(Get(x_, A.kind_), A.job_));
}

/* line 1263 */
static FVal F_fn_229(const FCall& C)
{
	const FVal& x_ = C[0];
	return Arr({Get(x_, A.scope_), Get(x_, A.value_)});
}

/* into, line 1263 */
static FVal F_into_1(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal _rows_ = Get(Q1, A._rows_);
	FVal r_ = Omit(Q1, {A._rows_});
	return FObjB().Spread(r_).Set(A.places_, FromEntries(Send(Send(_rows_, A.filter_, {Fn(F_fn_226, nullptr)}), A.map_, {Fn(F_fn_227, nullptr)}))).Set(A.pinned_, FromEntries(Send(Send(_rows_, A.filter_, {Fn(F_fn_228, nullptr)}), A.map_, {Fn(F_fn_229, nullptr)}))).End();
}

/* fk, line 1264 */
static FVal F_fk_9(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.group_id_, Get(r_, A.id_)}});
}

/* line 1264 */
static FVal F_fn_230(const FCall& C)
{
	const FVal& who_ = C[0];
	return Obj({{A.who_, who_}});
}

/* out, line 1264 */
static FVal F_out_2(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return FObjB().Spread(r_).Set(A._rows_, Send((T1 = Get(r_, A.members_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_230, nullptr)})).End();
}

/* line 1264 */
static FVal F_fn_231(const FCall& C)
{
	const FVal& x_ = C[0];
	return Get(x_, A.who_);
}

/* into, line 1264 */
static FVal F_into_2(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal _rows_ = Get(Q1, A._rows_);
	FVal r_ = Omit(Q1, {A._rows_});
	return FObjB().Spread(r_).Set(A.members_, Send(_rows_, A.map_, {Fn(F_fn_231, nullptr)})).End();
}

/* fk, line 1266 */
static FVal F_fk_10(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.director_trigger_id_, Get(r_, A.id_)}});
}

/* fk, line 1267 */
static FVal F_fk_11(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.interaction_kind_id_, Get(r_, A.id_)}});
}

/* fk, line 1268 */
static FVal F_fk_12(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.scenario_id_, Get(r_, A.id_)}});
}

/* fk, line 1268 */
static FVal F_fk_13(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.scenario_id_, Get(r_, A.id_)}});
}

/* line 1269 */
static FVal F_fn_232(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal who_ = Get(Q1, A.who_);
	FVal s_ = Omit(Q1, {A.who_});
	return s_;
}

/* line 1269 */
static FVal F_fn_233(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.who_);
}

/* line 1269 */
static FVal F_fn_234(const FCall& C)
{
	const FVal& s_ = C[0];
	return Arr({Get(s_, A.id_), Get(s_, A.who_)});
}

/* out, line 1269 */
static FVal F_out_3(const FCall& C)
{
	const FVal& r_ = C[0];
	return FObjB().Spread(r_).Set(A.seats_, Send(Get(r_, A.seats_), A.map_, {Fn(F_fn_232, nullptr)})).Set(A.desk_, FObjB().Spread(Get(r_, A.desk_)).Set(A.cast_, FromEntries(Send(Send(Get(r_, A.seats_), A.filter_, {Fn(F_fn_233, nullptr)}), A.map_, {Fn(F_fn_234, nullptr)}))).End()).End();
}

/* line 1269 */
static FVal F_fn_235(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FObjB().Spread(s_).Set(A.who_, GetAt(P0->V[0], Get(s_, A.id_))).End();
}

/* into, line 1269 */
static FVal F_into_3(const FCall& C)
{
	FEnvPtr E734 = NewEnv(nullptr, 1);
	const FVal& r_ = C[0];
	const FVal Q1 = Get(r_, A.desk_);
	E734->V[0] = Get(Q1, A.cast_);
	if (IsUndef(E734->V[0])) E734->V[0] = NewObj();
	FVal desk_ = Omit(Q1, {A.cast_});
	return FObjB().Spread(r_).Set(A.seats_, Send(Get(r_, A.seats_), A.map_, {Fn(F_fn_235, E734)})).Set(A.desk_, desk_).End();
}

/* fk, line 1270 */
static FVal F_fk_14(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.simulation_scene_id_, Get(r_, A.id_)}});
}

/* fk, line 1270 */
static FVal F_fk_15(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.simulation_scene_id_, Get(r_, A.id_)}});
}

/* fk, line 1271 */
static FVal F_fk_16(const FCall& C)
{
	const FVal& r_ = C[0];
	const FVal& p_ = C[1];
	return Obj({{A.simulation_scene_id_, Get(r_, A.id_)}, {A.simulation_profile_id_, Get(p_, A.id_)}});
}

/* line 1271 */
static FVal F_fn_236(const FCall& C)
{
	const FVal& kind_ = C[0];
	return Obj({{A.t_, V(A.simulation_routine_)}, {A.at_, (Is(kind_, A.duty_) ? V(A.duties_) : V(A.free_))}, {A.sort_, FVal(true)}, {A.only_, Obj({{A.kind_, kind_}})}, {A.fk_, Fn(F_fk_16, nullptr)}});
}

/* fk, line 1272 */
static FVal F_fk_17(const FCall& C)
{
	const FVal& r_ = C[0];
	return Obj({{A.culture_, Get(r_, A.id_)}});
}

/* line 1272 */
static FVal F_fn_237(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal text_key_ = ItemAt(Q1, 0);
	FVal v_ = ItemAt(Q1, 1);
	return Obj({{A.text_key_, text_key_}, {A.source_, Get(v_, A.from_)}, {A.text_, Get(v_, A.to_)}});
}

/* out, line 1272 */
static FVal F_out_4(const FCall& C)
{
	const FVal& r_ = C[0];
	return FObjB().Spread(Do(F__omit, {r_, V(A.texts_)})).Set(A._rows_, Send(Entries(Get(r_, A.texts_)), A.map_, {Fn(F_fn_237, nullptr)})).End();
}

/* line 1272 */
static FVal F_fn_238(const FCall& C)
{
	const FVal& x_ = C[0];
	return Arr({Get(x_, A.text_key_), Obj({{A.from_, Get(x_, A.source_)}, {A.to_, Get(x_, A.text_)}})});
}

/* into, line 1272 */
static FVal F_into_4(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal _rows_ = Get(Q1, A._rows_);
	FVal r_ = Omit(Q1, {A._rows_});
	return FObjB().Spread(r_).Set(A.texts_, FromEntries(Send((Truthy(_rows_) ? _rows_ : NewArr()), A.map_, {Fn(F_fn_238, nullptr)}))).End();
}

/* line 1274 */
static FVal F_fn_239(const FCall& C)
{
	const FVal& c_ = C[0];
	return Obj({{A.col_, c_}, {A.field_, c_}, {A.path_, Arr({c_})}, {A.keep_, FVal(true)}});
}

/* _omit, line 1275 */
FVal F__omit(const FCall& C)
{
	const FVal& o_ = C[0];
	FVal keys_ = Rest(C, 1);
	FVal c_ = FObjB().Spread(o_).End();
	for (FIter Q1(keys_); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			(Del(c_, k_));
		}
	}
	return c_;
}

/* walk, line 1277 */
static FVal F_walk_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& l_ = C[0];
	if (Truthy(Get(l_, A.t_)))
	{
		Send(P0->V[0], A.push_, FArrB().Add(Get(l_, A.t_)).Spread((T1 = Get(l_, A.more_), Truthy(T1) ? T1 : NewArr())).List());
	}
	for (FIter Q1((T2 = Get(l_, A.kids_), Truthy(T2) ? T2 : NewArr())); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			Call(P0->V[1], {k_});
		}
	}
	return FVal();
}

/* tablesOf, line 1277 */
FVal F_tablesOf(const FCall& C)
{
	FEnvPtr E748 = NewEnv(nullptr, 2);
	const FVal& kind_ = C[0];
	E748->V[0] = NewArr();
	E748->V[1] = Fn(F_walk_2, E748);
	Call(E748->V[1], {GetAt(P->LAY_, kind_)});
	return Do(F_uniq, {E748->V[0]});
}

/* tablesOfModule, line 1278 */
FVal F_tablesOfModule(const FCall& C)
{
	const FVal& m_ = C[0];
	return Do(F_uniq, {Send(Get(GetAt(P->MOD_, m_), A.kinds_), A.flatMap_, {P->tablesOf_})});
}

/* inSQL, line 1279 */
FVal F_inSQL(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& c_ = C[0];
	const FVal& v_ = C[1];
	const FVal& info_ = C[2];
	return (IsUndef(v_) ? (T2 = (T1 = info_, IsNil(T1) ? FVal() : Get(T1, A.dflt_)), IsNil(T2) ? Null : T2) : (IsNull(v_) ? ((Is(Get(c_, A.type_), A.j_) && Truthy((T3 = info_, IsNil(T3) ? FVal() : Get(T3, A.notnull_)))) ? V(A.null_) : Null) : (Is(Get(c_, A.type_), A.j_) ? JsonText(v_) : (Is(Get(c_, A.type_), A.b_) ? FVal((Truthy(v_) ? 1. : 0.)) : v_))));
}

/* rowsFast, line 1314 */
FVal F_rowsFast(const FCall& C)
{
	FVal T1;
	const FVal& kind_ = C[0];
	const FVal& r_ = C[1];
	FVal v_ = Send(P->rowsKept_, A.get_, {r_});
	if (!Truthy(v_))
	{
		(T1 = P->rowsKept_, Send(T1, A.set_, {r_, (v_ = Do(F_rowsOf, {kind_, r_}))}));
	}
	return v_;
}

void Hoist_ModulesRecordKinds()
{
	P->defineKind_ = Fn(F_defineKind, nullptr);
	P->condRefs_ = Fn(F_condRefs, nullptr);
	P->planRefs_ = Fn(F_planRefs, nullptr);
	P->pairs_ = Fn(F_pairs, nullptr);
	P->leafDiff_ = Fn(F_leafDiff, nullptr);
	P->freePart_ = Fn(F_freePart, nullptr);
	P->freeId_ = Fn(F_freeId, nullptr);
	P->renameKey_ = Fn(F_renameKey, nullptr);
	P->renameInWorld_ = Fn(F_renameInWorld, nullptr);
	P->formerIds_ = Fn(F_formerIds, nullptr);
	P->traceNames_ = Fn(F_traceNames, nullptr);
	P->renameId_ = Fn(F_renameId, nullptr);
	P->duplicate_ = Fn(F_duplicate, nullptr);
	P->removeRecord_ = Fn(F_removeRecord, nullptr);
	P->settle_ = Fn(F_settle, nullptr);
	P->createRecord_ = Fn(F_createRecord, nullptr);
	P->go_ = Fn(F_go, nullptr);
	P->toRow_ = Fn(F_toRow, nullptr);
	P->fromRow_ = Fn(F_fromRow, nullptr);
	P->rowsOf_ = Fn(F_rowsOf, nullptr);
	P->readKind_ = Fn(F_readKind, nullptr);
}

#pragma optimize("", off)
void Main_ModulesRecordKinds()
{
	{
		P->MODULES_ = Arr({Obj({{A.id_, V(A.home_)}, {A.title_, V(A.Overview_)}, {A.short_, V(A.Overview_)}, {A.icon_, V(A.home_)}, {A.group_, V(K[5])}, {A.kinds_, NewArr()}}), Obj({{A.id_, V(A.items_)}, {A.no_, V(K[1066])}, {A.title_, V(K[1067])}, {A.short_, V(A.Items_)}, {A.icon_, V(A.box_)}, {A.group_, V(A.Catalog_)}, {A.kinds_, Arr({V(A.item_), V(A.container_), V(A.recipe_)})}}), Obj({{A.id_, V(A.attributes_)}, {A.no_, V(K[1068])}, {A.title_, V(A.Attributes_)}, {A.short_, V(A.Attributes_)}, {A.icon_, V(A.sliders_)}, {A.group_, V(A.Catalog_)}, {A.kinds_, Arr({V(A.set_), V(A.attribute_)})}}), Obj({{A.id_, V(A.effects_)}, {A.no_, V(K[1069])}, {A.title_, V(A.Effects_)}, {A.short_, V(A.Effects_)}, {A.icon_, V(A.bolt_)}, {A.group_, V(A.Catalog_)}, {A.kinds_, Arr({V(A.effect_), V(A.use_)})}}), Obj({{A.id_, V(A.loot_)}, {A.no_, V(K[1070])}, {A.title_, V(A.Loot_)}, {A.short_, V(A.Loot_)}, {A.icon_, V(A.chest_)}, {A.group_, V(A.Catalog_)}, {A.kinds_, Arr({V(A.loot_)})}}), Obj({{A.id_, V(A.dialogue_)}, {A.no_, V(K[1071])}, {A.title_, V(A.Dialogue_)}, {A.short_, V(A.Dialogue_)}, {A.icon_, V(A.speech_)}, {A.group_, V(A.Story_)}, {A.kinds_, Arr({V(A.dialogue_)})}}), Obj({{A.id_, V(A.quests_)}, {A.no_, V(K[1072])}, {A.title_, V(A.Quests_)}, {A.short_, V(A.Quests_)}, {A.icon_, V(A.flag_)}, {A.group_, V(A.Story_)}, {A.kinds_, Arr({V(A.quest_)})}}), Obj({{A.id_, V(A.progression_)}, {A.no_, V(K[1073])}, {A.title_, V(A.Progression_)}, {A.short_, V(A.Progress_)}, {A.icon_, V(A.tree_)}, {A.group_, V(A.Story_)}, {A.kinds_, Arr({V(A.track_)})}}), Obj({{A.id_, V(A.rules_)}, {A.no_, V(K[1074])}, {A.title_, V(A.Rules_)}, {A.short_, V(A.Rules_)}, {A.icon_, V(A.scale_)}, {A.group_, V(A.Systems_)}, {A.kinds_, Arr({V(A.rule_), V(A.fact_), V(A.event_), V(A.setting_), V(A.schedule_), V(A.group_)})}}), Obj({{A.id_, V(A.dynamic_)}, {A.no_, V(K[1075])}, {A.title_, V(K[1076])}, {A.short_, V(A.Actions_)}, {A.icon_, V(A.graph_)}, {A.group_, V(A.Systems_)}, {A.kinds_, Arr({V(A.action_), V(A.modifier_)})}}), Obj({{A.id_, V(A.director_)}, {A.no_, V(K[1077])}, {A.title_, V(K[1078])}, {A.short_, V(A.Director_)}, {A.icon_, V(A.radar_)}, {A.group_, V(A.World_)}, {A.kinds_, Arr({V(A.director_)})}}), Obj({{A.id_, V(A.interactions_)}, {A.no_, V(K[1079])}, {A.title_, V(K[1080])}, {A.short_, V(A.Interact_)}, {A.icon_, V(A.hand_)}, {A.group_, V(A.World_)}, {A.kinds_, Arr({V(A.object_)})}}), Obj({{A.id_, V(A.scenarios_)}, {A.no_, V(K[1081])}, {A.title_, V(A.Scenarios_)}, {A.short_, V(A.Scenarios_)}, {A.icon_, V(A.route_)}, {A.group_, V(A.World_)}, {A.kinds_, Arr({V(A.scenario_)})}}), Obj({{A.id_, V(A.simulation_)}, {A.no_, V(K[1082])}, {A.title_, V(A.Simulation_)}, {A.short_, V(A.Simulate_)}, {A.icon_, V(A.factory_)}, {A.group_, V(A.World_)}, {A.kinds_, Arr({V(A.site_)})}})});
		P->MOD_ = FromEntries(Send(P->MODULES_, A.map_, {Fn(F_fn_166, nullptr)}));
		P->KINDS_ = NewObj();
	}
	{
		P->ROLES_ = Obj({{A.me_, V(K[1083])}, {A.target_, V(K[1084])}, {A.source_, V(K[1085])}, {A.leader_, V(K[1086])}, {A.party_, V(K[1087])}, {A.world_, V(K[1088])}});
		P->QUESTIONS_ = Obj({{A.item_count_, Obj({{A.noun_, V(K[1089])}, {A.mod_, V(A.items_)}, {A.label_, V(K[1090])}, {A.say_, V(K[1091])}, {A.args_, Obj({{A.of_, V(A.role_)}, {A.item_, V(A.item_)}})}, {A.cmp_, V(A.number_)}, {A.def_, Obj({{A.item_, V(A.coin_)}, {A.at_least_, FVal(1.)}})}, {A.miss_, V(K[1092])}})}, {A.item_tagged_, Obj({{A.noun_, V(K[1093])}, {A.mod_, V(A.items_)}, {A.label_, V(K[1094])}, {A.say_, V(K[1095])}, {A.args_, Obj({{A.of_, V(A.role_)}, {A.tag_, V(A.tag_)}})}, {A.cmp_, V(A.number_)}, {A.def_, Obj({{A.tag_, V(A.herb_)}, {A.at_least_, FVal(1.)}})}})}, {A.item_room_, Obj({{A.noun_, V(K[1096])}, {A.mod_, V(A.items_)}, {A.label_, V(K[1097])}, {A.say_, V(K[1098])}, {A.args_, Obj({{A.of_, V(A.role_)}, {A.item_, V(A.item_)}})}, {A.cmp_, V(A.number_)}, {A.def_, Obj({{A.item_, V(A.coin_)}, {A.at_least_, FVal(1.)}})}})}, {A.attribute_amount_, Obj({{A.noun_, V(K[1099])}, {A.mod_, V(A.attributes_)}, {A.label_, V(K[1100])}, {A.say_, V(K[1101])}, {A.args_, Obj({{A.of_, V(A.role_)}, {A.attribute_, V(A.attribute_)}})}, {A.cmp_, V(A.number_)}, {A.def_, Obj({{A.attribute_, V(A.strength_)}, {A.at_least_, FVal(5.)}})}})}, {A.effect_labels_, Obj({{A.mod_, V(A.effects_)}, {A.label_, V(K[1102])}, {A.say_, V(K[1103])}, {A.not_, V(K[1104])}, {A.args_, Obj({{A.of_, V(A.role_)}, {A.label_, V(A.label_)}})}, {A.cmp_, V(A.flag_)}, {A.def_, Obj({{A.label_, V(A.stunned_)}})}})}, {A.effect_live_, Obj({{A.mod_, V(A.effects_)}, {A.label_, V(K[1105])}, {A.say_, V(K[1106])}, {A.not_, V(K[1107])}, {A.args_, Obj({{A.of_, V(A.role_)}, {A.effect_, V(A.effect_)}})}, {A.cmp_, V(A.flag_)}, {A.def_, Obj({{A.effect_, V(A.burning_)}})}})}, {A.loot_times_, Obj({{A.noun_, V(K[1108])}, {A.mod_, V(A.loot_)}, {A.label_, V(K[1109])}, {A.say_, V(K[1110])}, {A.args_, Obj({{A.of_, V(A.role_)}, {A.loot_, V(A.loot_)}})}, {A.cmp_, V(A.number_)}, {A.def_, Obj({{A.loot_, V(A.supply_cache_)}, {A.at_least_, FVal(1.)}})}})}, {A.dialogue_seen_, Obj({{A.mod_, V(A.dialogue_)}, {A.label_, V(K[1111])}, {A.say_, V(K[1112])}, {A.not_, V(K[1113])}, {A.args_, Obj({{A.of_, V(A.role_)}, {A.dialogue_, V(A.dialogue_)}})}, {A.cmp_, V(A.flag_)}, {A.def_, Obj({{A.dialogue_, V(A.arrival_)}})}})}, {A.quest_status_, Obj({{A.mod_, V(A.quests_)}, {A.label_, V(K[1114])}, {A.say_, V(K[1115])}, {A.args_, Obj({{A.quest_, V(A.quest_)}, {A.is_, Arr({V(A.none_), V(A.active_), V(A.ready_), V(A.done_), V(A.failed_)})}})}, {A.cmp_, V(A.enum_)}, {A.def_, Obj({{A.quest_, V(A.first_delivery_)}, {A.is_, V(A.done_)}})}})}, {A.progression_rank_, Obj({{A.mod_, V(A.progression_)}, {A.label_, V(K[1116])}, {A.say_, V(K[1117])}, {A.not_, V(K[1118])}, {A.args_, Obj({{A.of_, V(A.role_)}, {A.track_, V(A.track_)}, {A.node_, V(A.node_)}})}, {A.cmp_, V(A.flag_)}, {A.def_, Obj({{A.track_, V(A.navigation_)}, {A.node_, V(A.coast_)}})}})}, {A.progression_known_, Obj({{A.mod_, V(A.progression_)}, {A.label_, V(K[1119])}, {A.say_, V(K[1120])}, {A.not_, V(K[1121])}, {A.args_, Obj({{A.of_, V(A.role_)}, {A.track_, V(A.track_)}, {A.node_, V(A.node_)}})}, {A.cmp_, V(A.flag_)}, {A.def_, Obj({{A.track_, V(A.sky_atlas_)}, {A.node_, V(A.red_moon_)}})}})}, {A.rule_fact_, Obj({{A.noun_, V(K[1122])}, {A.mod_, V(A.rules_)}, {A.label_, V(K[1123])}, {A.say_, V(K[1124])}, {A.args_, Obj({{A.fact_, V(A.fact_)}})}, {A.cmp_, V(A.number_)}, {A.def_, Obj({{A.fact_, V(A.trust_)}, {A.at_least_, FVal(1.)}})}})}, {A.rule_times_, Obj({{A.noun_, V(K[1125])}, {A.mod_, V(A.rules_)}, {A.label_, V(K[1126])}, {A.say_, V(K[1127])}, {A.args_, Obj({{A.event_, V(A.event_)}})}, {A.cmp_, V(A.number_)}, {A.def_, Obj({{A.event_, V(A.delivered_)}, {A.at_least_, FVal(1.)}})}})}, {A.rule_members_, Obj({{A.mod_, V(A.rules_)}, {A.label_, V(K[1128])}, {A.say_, V(K[1129])}, {A.not_, V(K[1130])}, {A.args_, Obj({{A.of_, V(A.role_)}, {A.group_, V(A.group_)}})}, {A.cmp_, V(A.flag_)}, {A.def_, Obj({{A.group_, V(A.dock_crew_)}})}})}, {A.world_day_, Obj({{A.noun_, V(K[1131])}, {A.mod_, V(A.rules_)}, {A.label_, V(K[1132])}, {A.say_, V(K[1133])}, {A.args_, NewObj()}, {A.cmp_, V(A.number_)}, {A.def_, Obj({{A.at_least_, FVal(2.)}})}})}, {A.world_hour_, Obj({{A.noun_, V(K[1134])}, {A.mod_, V(A.rules_)}, {A.label_, V(K[1135])}, {A.say_, V(K[1136])}, {A.args_, NewObj()}, {A.cmp_, V(A.number_)}, {A.def_, Obj({{A.at_least_, FVal(20.)}})}})}, {A.chance_, Obj({{A.mod_, V(A.rules_)}, {A.label_, V(K[1137])}, {A.say_, V(K[1138])}, {A.args_, Obj({{A.chance_, V(A.share_)}})}, {A.cmp_, V(A.flag_)}, {A.def_, Obj({{A.chance_, FVal(0.3)}})}})}, {A.near_, Obj({{A.mod_, V(A.interactions_)}, {A.label_, V(K[1139])}, {A.say_, V(K[1140])}, {A.not_, V(K[1141])}, {A.args_, Obj({{A.of_, V(A.role_)}, {A.place_, V(A.place_)}})}, {A.cmp_, V(A.flag_)}, {A.def_, Obj({{A.place_, V(A.north_depot_)}})}, {A.host_, FVal(true)}})}});
		P->ACTIONS_ = Obj({{A.item_give_, Obj({{A.mod_, V(A.items_)}, {A.label_, V(K[1142])}, {A.say_, V(K[1143])}, {A.args_, Obj({{A.count_, V(A.whole_)}, {A.item_, V(A.item_)}, {A.of_, V(A.role_)}})}, {A.def_, Obj({{A.item_, V(A.coin_)}, {A.count_, FVal(1.)}})}})}, {A.item_take_, Obj({{A.mod_, V(A.items_)}, {A.label_, V(K[1144])}, {A.say_, V(K[1145])}, {A.args_, Obj({{A.count_, V(A.whole_)}, {A.item_, V(A.item_)}, {A.of_, V(A.role_)}})}, {A.def_, Obj({{A.item_, V(A.coin_)}, {A.count_, FVal(1.)}})}})}, {A.attribute_change_, Obj({{A.mod_, V(A.attributes_)}, {A.label_, V(K[1146])}, {A.say_, V(K[1147])}, {A.args_, Obj({{A.attribute_, V(A.attribute_)}, {A.of_, V(A.role_)}, {A.by_, V(A.number_)}})}, {A.def_, Obj({{A.attribute_, V(A.health_)}, {A.by_, FVal(5.)}})}})}, {A.effect_apply_, Obj({{A.mod_, V(A.effects_)}, {A.label_, V(K[1148])}, {A.say_, V(K[1149])}, {A.args_, Obj({{A.effect_, V(A.effect_)}, {A.of_, V(A.role_)}, {A.inputs_, V(A.inputs_)}})}, {A.def_, Obj({{A.effect_, V(A.mend_)}, {A.inputs_, Obj({{A.power_, FVal(10.)}})}})}})}, {A.effect_remove_, Obj({{A.mod_, V(A.effects_)}, {A.label_, V(K[1150])}, {A.say_, V(K[1151])}, {A.args_, Obj({{A.effect_, V(A.effect_)}, {A.of_, V(A.role_)}})}, {A.def_, Obj({{A.effect_, V(A.burning_)}})}})}, {A.loot_roll_, Obj({{A.mod_, V(A.loot_)}, {A.label_, V(K[1152])}, {A.say_, V(K[1153])}, {A.args_, Obj({{A.loot_, V(A.loot_)}, {A.of_, V(A.role_)}})}, {A.def_, Obj({{A.loot_, V(A.supply_cache_)}})}})}, {A.dialogue_start_, Obj({{A.mod_, V(A.dialogue_)}, {A.label_, V(K[1154])}, {A.say_, V(K[1155])}, {A.args_, Obj({{A.dialogue_, V(A.dialogue_)}})}, {A.def_, Obj({{A.dialogue_, V(A.arrival_)}})}})}, {A.quest_start_, Obj({{A.mod_, V(A.quests_)}, {A.label_, V(K[1156])}, {A.say_, V(K[1157])}, {A.args_, Obj({{A.quest_, V(A.quest_)}})}, {A.def_, Obj({{A.quest_, V(A.first_delivery_)}})}})}, {A.progression_grant_, Obj({{A.mod_, V(A.progression_)}, {A.label_, V(K[1158])}, {A.say_, V(K[1159])}, {A.args_, Obj({{A.node_, V(A.node_)}, {A.track_, V(A.track_)}})}, {A.def_, Obj({{A.track_, V(A.navigation_)}, {A.node_, V(A.coast_)}})}})}, {A.progression_discover_, Obj({{A.mod_, V(A.progression_)}, {A.label_, V(K[1160])}, {A.say_, V(K[1161])}, {A.args_, Obj({{A.node_, V(A.node_)}, {A.track_, V(A.track_)}})}, {A.def_, Obj({{A.track_, V(A.sky_atlas_)}, {A.node_, V(A.red_moon_)}})}})}, {A.rule_fact_, Obj({{A.mod_, V(A.rules_)}, {A.label_, V(K[1162])}, {A.say_, V(K[1163])}, {A.args_, Obj({{A.add_, V(A.number_)}, {A.fact_, V(A.fact_)}})}, {A.def_, Obj({{A.fact_, V(A.trust_)}, {A.add_, FVal(1.)}})}})}, {A.rule_note_, Obj({{A.mod_, V(A.rules_)}, {A.label_, V(K[1164])}, {A.say_, V(K[1165])}, {A.args_, Obj({{A.event_, V(A.event_)}, {A.amount_, V(A.whole_)}})}, {A.def_, Obj({{A.event_, V(A.delivered_)}, {A.amount_, FVal(1.)}})}})}, {A.rule_later_, Obj({{A.mod_, V(A.rules_)}, {A.label_, V(K[1166])}, {A.say_, V(K[1167])}, {A.args_, Obj({{A.seconds_, V(A.number_)}, {A.plan_, V(A.plan_)}})}, {A.def_, Obj({{A.seconds_, FVal(60.)}, {A.plan_, NewArr()}})}})}, {A.object_set_, Obj({{A.mod_, V(A.interactions_)}, {A.label_, V(K[1168])}, {A.say_, V(K[1169])}, {A.args_, Obj({{A.object_, V(A.object_)}, {A.state_, V(A.state_)}})}, {A.def_, Obj({{A.object_, V(A.dock_chest_)}, {A.state_, V(A.unlocked_)}})}})}});
		P->OPS_ = Obj({{A.at_least_, V(K[1170])}, {A.at_most_, V(K[1171])}, {A.is_, V(A.exactly_)}});
		P->opOf_ = Fn(F_opOf, nullptr);
	}
	{
		P->joinPath_ = Fn(F_joinPath, nullptr);
		P->SUBJECT_ = Obj({{A.place_, V(A.place_)}, {A.owner_, V(A.set_)}, {A.object_, V(A.object_)}, {A.item_, V(A.item_)}, {A.quest_, V(A.quest_)}, {A.attribute_, V(A.attribute_)}, {A.effect_, V(A.effect_)}, {A.use_, V(A.use_)}, {A.loot_, V(A.loot_)}, {A.dialogue_, V(A.dialogue_)}, {A.fact_, V(A.fact_)}, {A.encounter_, V(A.director_)}});
		P->NATIVE_ = Obj({{A.items_, Obj({{A.item_gained_, Arr({V(K[1174]), V(A.item_), V(A.items_)})}, {A.item_lost_, Arr({V(K[1175]), V(A.item_), V(A.items_)})}, {A.item_used_, Arr({V(K[1176]), V(A.item_), V(A.items_)})}, {A.item_job_collected_, Arr({V(K[1177]), V(A.item_), V(A.items_)})}})}, {A.attributes_, Obj({{A.attribute_changed_, Arr({V(K[1178]), V(A.attribute_)})}, {A.attribute_empty_, Arr({V(K[1179]), V(A.attribute_)})}, {A.attribute_full_, Arr({V(K[1180]), V(A.attribute_)})}})}, {A.effects_, Obj({{A.effect_applied_, Arr({V(K[1181]), V(A.effect_)})}, {A.effect_ended_, Arr({V(K[1182]), V(A.effect_)})}, {A.effect_used_, Arr({V(K[1183]), V(A.use_)})}})}, {A.loot_, Obj({{A.loot_paid_, Arr({V(K[1184]), V(A.loot_), V(A.rewards_)})}})}, {A.dialogue_, Obj({{A.dialogue_started_, Arr({V(K[1185]), V(A.dialogue_)})}, {A.dialogue_ended_, Arr({V(K[1186]), V(A.dialogue_)})}})}, {A.quests_, Obj({{A.quest_started_, Arr({V(K[1187]), V(A.quest_)})}, {A.quest_step_done_, Arr({V(K[1188]), V(A.quest_)})}, {A.quest_ready_, Arr({V(K[1189]), V(A.quest_)})}, {A.quest_done_, Arr({V(K[1190]), V(A.quest_)})}, {A.quest_failed_, Arr({V(K[1191]), V(A.quest_)})}})}, {A.progression_, Obj({{A.rank_changed_, Arr({V(K[1192]), V(A.rank_), V(A.ranks_)})}, {A.discovery_added_, Arr({V(K[1193]), V(A.entry_), V(A.entries_)})}})}, {A.rules_, Obj({{A.fact_changed_, Arr({V(K[1194]), V(A.fact_)})}})}, {A.director_, Obj({{A.encounter_settled_, Arr({V(K[1195]), V(A.encounter_)})}})}, {A.interactions_, Obj({{A.object_used_, Arr({V(K[1196]), V(A.object_)})}, {A.state_changed_, Arr({V(K[1197]), V(A.object_)})}})}});
		P->reporterOf_ = Fn(F_reporterOf, nullptr);
		P->reportedIn_ = Fn(F_reportedIn, nullptr);
		P->subjectRef_ = Fn(F_subjectRef, nullptr);
		P->one_ = Fn(F_one, nullptr);
	}
	{
		P->refsOf_ = Fn(F_refsOf, nullptr);
		P->linksOf_ = Fn(F_linksOf, nullptr);
		P->issuesOf_ = Fn(F_issuesOf, nullptr);
		P->allRefs_ = Fn(F_allRefs, nullptr);
		P->usesIndex_ = Fn(F_usesIndex, nullptr);
		P->usesOf_ = Fn(F_usesOf, nullptr);
		P->amountKeys_ = NewWeakMap(FVal());
		P->amountsKey_ = Fn(F_amountsKey, nullptr);
		P->twins_ = Fn(F_twins, nullptr);
		P->problems_ = Fn(F_problems, nullptr);
		P->problemsOf_ = Fn(F_problemsOf, nullptr);
		P->blank_ = Fn(F_blank, nullptr);
		P->changes_ = Fn(F_changes, nullptr);
		P->isChanged_ = Fn(F_isChanged, nullptr);
	}
	{
		P->sqlValue_ = Fn(F_sqlValue, nullptr);
		P->sqlText_ = Fn(F_sqlText, nullptr);
	}
	{
		P->PART_IDS_ = Obj({{A.node_, Fn(F_node_1, nullptr)}, {A.text_, Fn(F_text_1, nullptr)}, {A.edge_, Fn(F_edge_1, nullptr)}, {A.step_, Fn(F_step_2, nullptr)}, {A.entry_, Fn(F_entry_1, nullptr)}});
		P->PART_OF_ = Obj({{A.node_, V(A.dialogue_)}, {A.text_, V(A.dialogue_)}, {A.edge_, V(A.dialogue_)}, {A.step_, V(A.quest_)}, {A.entry_, V(A.loot_)}});
		P->inner_ = Fn(F_inner, nullptr);
		P->savedAs_ = Fn(F_savedAs, nullptr);
		P->SHOW_ = Obj({{A.effects_, V(K[1225])}, {A.loot_, V(K[1226])}, {A.rules_, V(K[1227])}});
		P->current_ = Fn(F_current, nullptr);
	}
	{
		P->COLS_ = FromEntries(Send(Entries(Obj({{A.item_def_, V(K[1236])}, {A.item_container_def_, V(K[1237])}, {A.item_recipe_def_, V(K[1238])}, {A.attribute_def_, V(K[1239])}, {A.attribute_set_, V(K[1240])}, {A.effect_def_, V(K[1241])}, {A.effect_use_def_, V(K[1242])}, {A.loot_table_, V(K[1243])}, {A.loot_entry_, V(K[1244])}, {A.dialogue_, V(K[1245])}, {A.dialogue_node_, V(K[1246])}, {A.dialogue_text_, V(K[1247])}, {A.dialogue_edge_, V(K[1248])}, {A.quest_def_, V(K[1249])}, {A.quest_step_, V(K[1250])}, {A.progression_track_, V(K[1251])}, {A.progression_node_, V(K[1252])}, {A.progression_edge_, V(K[1253])}, {A.rule_def_, V(K[1254])}, {A.rule_fact_def_, V(K[1255])}, {A.rule_event_def_, V(K[1256])}, {A.rule_setting_def_, V(K[1257])}, {A.rule_setting_, V(K[1258])}, {A.rule_schedule_def_, V(K[1259])}, {A.rule_group_def_, V(K[1260])}, {A.rule_group_, V(K[1261])}, {A.dynamic_action_, V(K[1262])}, {A.dynamic_modifier_, V(K[1263])}, {A.director_trigger_, V(K[1264])}, {A.director_pressure_, V(K[1265])}, {A.director_query_, V(K[1266])}, {A.director_pool_entry_, V(K[1267])}, {A.interaction_kind_, V(K[1268])}, {A.interaction_verb_, V(K[1269])}, {A.scenario_def_, V(K[1270])}, {A.scenario_phase_, V(K[1271])}, {A.scenario_edge_, V(K[1272])}, {A.simulation_scene_, V(K[1273])}, {A.simulation_activity_, V(K[1274])}, {A.simulation_profile_, V(K[1275])}, {A.simulation_routine_, V(K[1276])}})), A.map_, {Fn(F_fn_222, nullptr)}));
		P->LAY_ = Obj({{A.item_, Obj({{A.t_, V(A.item_def_)}})}, {A.container_, Obj({{A.t_, V(A.item_container_def_)}})}, {A.recipe_, Obj({{A.t_, V(A.item_recipe_def_)}})}, {A.set_, Obj({{A.t_, V(A.attribute_set_)}})}, {A.attribute_, Obj({{A.t_, V(A.attribute_def_)}})}, {A.effect_, Obj({{A.t_, V(A.effect_def_)}})}, {A.use_, Obj({{A.t_, V(A.effect_use_def_)}})}, {A.loot_, Obj({{A.t_, V(A.loot_table_)}, {A.kids_, Arr({Obj({{A.t_, V(A.loot_entry_)}, {A.at_, V(A.entries_)}, {A.sort_, FVal(true)}, {A.fk_, Fn(F_fk_1, nullptr)}})})}})}, {A.dialogue_, Obj({{A.t_, V(A.dialogue_)}, {A.kids_, Arr({Obj({{A.t_, V(A.dialogue_node_)}, {A.at_, V(A.nodes_)}, {A.map_, FVal(true)}, {A.fk_, Fn(F_fk_2, nullptr)}, {A.kids_, Arr({Obj({{A.t_, V(A.dialogue_text_)}, {A.at_, V(A.texts_)}, {A.sort_, FVal(true)}, {A.fk_, Fn(F_fk_3, nullptr)}})})}}), Obj({{A.t_, V(A.dialogue_edge_)}, {A.at_, V(A.edges_)}, {A.fk_, Fn(F_fk_4, nullptr)}})})}})}, {A.quest_, Obj({{A.t_, V(A.quest_def_)}, {A.kids_, Arr({Obj({{A.t_, V(A.quest_step_)}, {A.at_, V(A.steps_)}, {A.sort_, FVal(true)}, {A.fk_, Fn(F_fk_5, nullptr)}})})}})}, {A.track_, Obj({{A.t_, V(A.progression_track_)}, {A.kids_, Arr({Obj({{A.t_, V(A.progression_node_)}, {A.at_, V(A.nodes_)}, {A.map_, FVal(true)}, {A.sort_, FVal(true)}, {A.desk_, Arr({V(A.desk_)})}, {A.fk_, Fn(F_fk_6, nullptr)}}), Obj({{A.t_, V(A.progression_edge_)}, {A.at_, V(A.links_)}, {A.pair_, FVal(true)}, {A.fk_, Fn(F_fk_7, nullptr)}})})}})}, {A.rule_, Obj({{A.t_, V(A.rule_def_)}})}, {A.fact_, Obj({{A.t_, V(A.rule_fact_def_)}})}, {A.event_, Obj({{A.t_, V(A.rule_event_def_)}})}, {A.schedule_, Obj({{A.t_, V(A.rule_schedule_def_)}})}, {A.setting_, Obj({{A.t_, V(A.rule_setting_def_)}, {A.kids_, Arr({Obj({{A.t_, V(A.rule_setting_)}, {A.at_, V(A._rows_)}, {A.fk_, Fn(F_fk_8, nullptr)}})})}, {A.out_, Fn(F_out_1, nullptr)}, {A.into_, Fn(F_into_1, nullptr)}})}, {A.group_, Obj({{A.t_, V(A.rule_group_def_)}, {A.kids_, Arr({Obj({{A.t_, V(A.rule_group_)}, {A.at_, V(A._rows_)}, {A.fk_, Fn(F_fk_9, nullptr)}})})}, {A.out_, Fn(F_out_2, nullptr)}, {A.into_, Fn(F_into_2, nullptr)}})}, {A.action_, Obj({{A.t_, V(A.dynamic_action_)}})}, {A.modifier_, Obj({{A.t_, V(A.dynamic_modifier_)}})}, {A.director_, Obj({{A.t_, V(A.director_trigger_)}, {A.more_, Arr({V(A.director_pressure_), V(A.director_query_)})}, {A.desk_, Arr({V(A.people_)})}, {A.kids_, Arr({Obj({{A.t_, V(A.director_pool_entry_)}, {A.at_, V(A.pool_)}, {A.sort_, FVal(true)}, {A.fk_, Fn(F_fk_10, nullptr)}})})}})}, {A.object_, Obj({{A.t_, V(A.interaction_kind_)}, {A.kids_, Arr({Obj({{A.t_, V(A.interaction_verb_)}, {A.at_, V(A.verbs_)}, {A.sort_, FVal(true)}, {A.fk_, Fn(F_fk_11, nullptr)}})})}})}, {A.scenario_, Obj({{A.t_, V(A.scenario_def_)}, {A.kids_, Arr({Obj({{A.t_, V(A.scenario_phase_)}, {A.at_, V(A.phases_)}, {A.sort_, FVal(true)}, {A.fk_, Fn(F_fk_12, nullptr)}}), Obj({{A.t_, V(A.scenario_edge_)}, {A.at_, V(A.edges_)}, {A.fk_, Fn(F_fk_13, nullptr)}})})}, {A.out_, Fn(F_out_3, nullptr)}, {A.into_, Fn(F_into_3, nullptr)}})}, {A.site_, Obj({{A.t_, V(A.simulation_scene_)}, {A.kids_, Arr({Obj({{A.t_, V(A.simulation_activity_)}, {A.at_, V(A.places_)}, {A.sort_, FVal(true)}, {A.desk_, Arr({V(A.art_)})}, {A.fk_, Fn(F_fk_14, nullptr)}}), Obj({{A.t_, V(A.simulation_profile_)}, {A.at_, V(A.people_)}, {A.sort_, FVal(true)}, {A.desk_, Arr({V(A.face_)})}, {A.fk_, Fn(F_fk_15, nullptr)}, {A.kids_, Send(Arr({V(A.duty_), V(A.free_)}), A.map_, {Fn(F_fn_236, nullptr)})}})})}})}, {A.place_, Obj({{A.desk_, FVal(true)}})}, {A.story_, Obj({{A.desk_, FVal(true)}})}, {A.loc_, Obj({{A.desk_, FVal(true)}, {A.kids_, Arr({Obj({{A.t_, V(A.editor_translation_)}, {A.at_, V(A._rows_)}, {A.fk_, Fn(F_fk_17, nullptr)}})})}, {A.out_, Fn(F_out_4, nullptr)}, {A.into_, Fn(F_into_4, nullptr)}})}});
		Put(P->COLS_, A.editor_translation_, Send(Arr({V(A.text_key_), V(A.source_), V(A.text_)}), A.map_, {Fn(F_fn_239, nullptr)}));
		P->_omit_ = Fn(F__omit, nullptr);
		P->tablesOf_ = Fn(F_tablesOf, nullptr);
		P->tablesOfModule_ = Fn(F_tablesOfModule, nullptr);
		P->inSQL_ = Fn(F_inSQL, nullptr);
		P->rowsKept_ = NewWeakMap(FVal());
		P->rowsFast_ = Fn(F_rowsFast, nullptr);
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
