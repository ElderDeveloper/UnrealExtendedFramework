// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* sqlPaint, line 4076 */
FVal F_sqlPaint(const FCall& C)
{
	const FVal& t_ = C[0];
	FVal out_ = NewArr();
	FVal at_ = FVal(0.);
	for (FIter Q1(Send(t_, A.matchAll_, {P->SQL_WORD_})); Q1.Next();)
	{
		FVal m_ = Q1.Value;
		if ((Gt(Get(m_, A.index_), at_)))
		{
			Send(out_, A.push_, {Send(t_, A.slice_, {at_, Get(m_, A.index_)})});
		}
		Send(out_, A.push_, {Do(F_html, {Tpl(239), (Truthy(GetAt(m_, 1.)) ? V(A.s_) : (Truthy(GetAt(m_, 2.)) ? V(A.k_) : (Truthy(GetAt(m_, 3.)) ? V(A.n_) : V(A.c_)))), GetAt(m_, 0.)})});
		(at_ = (Add(Get(m_, A.index_), FVal(LenN(GetAt(m_, 0.))))));
	}
	Send(out_, A.push_, {Send(t_, A.slice_, {at_})});
	return out_;
}

/* misshapen, line 4078 */
FVal F_misshapen(const FCall& C)
{
	bool B1 = false;
	const FVal& kind_ = C[0];
	const FVal& v_ = C[1];
	FVal K_ = GetAt(P->KINDS_, kind_);
	FVal made_ = Send(K_, A.make_, {V(A.x_)});
	try
	{
		if (!IsType(Get(v_, A.title_), A.string_))
		{
			return V(K[2442]);
		}
		for (FKeyIter Q1(made_); Q1.Next();)
		{
			FVal k_ = Q1.Value;
			{
				if ((((B1 = IsArr(GetAt(made_, k_)), B1 != IsArr(GetAt(v_, k_))) && !IsUndef(GetAt(v_, k_))) || ((Truthy(Do(F_isObj, {GetAt(made_, k_)})) && !IsUndef(GetAt(v_, k_))) && !Truthy(Do(F_isObj, {GetAt(v_, k_)})))))
				{
					return Cat({V(K[47]), k_, V(K[2443]), (IsArr(GetAt(made_, k_)) ? V(K[2444]) : (Truthy(Do(F_isObj, {GetAt(made_, k_)})) ? V(K[2445]) : V(K[2446]))), V(K[10])});
				}
			}
		}
		Send(K_, A.refs_, {v_});
		Send(K_, A.issues_, {v_});
		Send(K_, A.line_, {v_});
		Send(K_, A.group_, {v_});
		Do(F_rowsOf, {kind_, v_});
		return Null;
	}
	catch (const FThrow& Q2)
	{
		(void)Q2;
		{
			return V(K[2447]);
		}
	}
	return FVal();
}

/* line 4083 */
static FVal F_fn_813(const FCall& C)
{
	const FVal& t_ = C[0];
	return Get(t_, A.table_);
}

/* line 4083 */
static FVal F_fn_815(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& w_ = C[0];
	Send(w_, A.rec_, {P1->V[0], P1->V[1]});
	Put(GetAt(Get(w_, A.db_), P1->V[0]), P1->V[1], P0->V[0]);
	return FVal();
}

/* line 4083 */
static FVal F_fn_814(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2396 = NewEnv(P0, 1);
	E2396->V[0] = Do(F_parseStrict, {P0->V[3]});
	if (Truthy(Do(F_edit, {(Add((Add(V(K[2459]), Get(P0->V[2], A.title_))), V(K[2460]))), Fn(F_fn_815, E2396)})))
	{
		Call(P0->V[4], {Null});
	}
	return FVal();
}

/* line 4083 */
static FVal F_fn_816(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {Null});
}

/* act, line 4083 */
static FVal F_act_54(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_copyText, {P0->V[6]});
}

/* line 4084 */
static FVal F_fn_817(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(248), i_, (Truthy(Send(P0->V[5], A.has_, {t_})) ? V(K[5]) : V(A.new_)), Do(F_sqlPaint, {t_})});
}

/* line 4084 */
static FVal F_fn_818(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Call(P0->V[4], {Get(Get(e_, A.target_), A.value_)});
}

/* SqlTab, line 4079 */
FVal F_SqlTab(const FCall& C)
{
	FVal T1;
	FEnvPtr E2391 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E2391->V[0] = Get(Q1, A.kind_);
	E2391->V[1] = Get(Q1, A.id_);
	E2391->V[2] = Get(Q1, A.r_);
	const FVal Q2 = Do(F_useState, {V(A.sql_)});
	const FVal Q3 = AsList(Q2);
	FVal mode_ = ItemAt(Q3, 0);
	FVal setMode_ = ItemAt(Q3, 1);
	const FVal Q4 = Do(F_useState, {Null});
	const FVal Q5 = AsList(Q4);
	E2391->V[3] = ItemAt(Q5, 0);
	E2391->V[4] = ItemAt(Q5, 1);
	FVal before_ = Do(F_rec, {E2391->V[0], E2391->V[1], Get(P->S_, A.base_)});
	E2391->V[5] = (Truthy(before_) ? NewSet(Send(Do(F_sqlText, {E2391->V[0], before_}), A.split_, {V(K[1208])})) : NewSet(FVal()));
	E2391->V[6] = (Is(mode_, A.sql_) ? Do(F_sqlText, {E2391->V[0], E2391->V[2]}) : (IsNil(E2391->V[3]) ? JsonText(E2391->V[2], Null, V(K[2448])) : E2391->V[3]));
	FVal bad_ = Null;
	if ((Is(mode_, A.json_) && !IsNil(E2391->V[3])))
	{
		try
		{
			FVal v_ = Do(F_parseStrict, {E2391->V[3]});
			if ((!Same(Get(v_, A.id_), E2391->V[1])))
			{
				(bad_ = V(K[2449]));
			}
			else
			{
				(bad_ = Do(F_misshapen, {E2391->V[0], v_}));
			}
		}
		catch (const FThrow& Q6)
		{
			FVal e_ = Q6.Value;
			{
				(bad_ = Get(e_, A.message_));
			}
		}
	}
	return Do(F_html, {Tpl(240), P->Seg_, mode_, setMode_, Arr({Arr({V(A.sql_), V(A.Rows_)}), Arr({V(A.json_), V(A.JSON_)})}), (Is(mode_, A.sql_) ? Do(F_html, {Tpl(241), Do(F_plural, {FVal(LenN(Do(F_rowsFast, {E2391->V[0], E2391->V[2]}))), V(A.row_)}), Send(Send(Do(F_uniq, {Send(Do(F_rowsFast, {E2391->V[0], E2391->V[2]}), A.map_, {Fn(F_fn_813, E2391)})}), A.slice_, {FVal(0.), FVal(4.)}), A.join_, {V(K[1465])}), (T1 = Send(Get(P->D_, A.refused_), A.has_, {(Add((Add(E2391->V[0], V(K[31]))), E2391->V[1]))}), Truthy(T1) ? Do(F_html, {Tpl(242), Send(Get(P->D_, A.refused_), A.get_, {(Add((Add(E2391->V[0], V(K[31]))), E2391->V[1]))})}) : T1)}) : (Truthy(bad_) ? Do(F_html, {Tpl(243), bad_}) : (!IsNil(E2391->V[3]) ? Do(F_html, {Tpl(244)}) : Do(F_html, {Tpl(245)})))), ((Is(mode_, A.json_) && !IsNil(E2391->V[3])) ? Do(F_html, {Tpl(246), FVal(!!Truthy(bad_)), Fn(F_fn_814, E2391), Fn(F_fn_816, E2391)}) : FVal(false)), Do(F_btn, {Obj({{A.icon_, V(A.copy_)}, {A.kind_, V(K[2420])}, {A.tip_, V(A.Copy_)}, {A.act_, Fn(F_act_54, E2391)}})}), (Is(mode_, A.sql_) ? Do(F_html, {Tpl(247), Send(Send(E2391->V[6], A.split_, {V(K[1208])}), A.map_, {Fn(F_fn_817, E2391)})}) : Do(F_html, {Tpl(249), E2391->V[6], Fn(F_fn_818, E2391)}))});
}

/* line 4088 */
static FVal F_fn_819(const FCall& C)
{
	FVal b_ = Send(Get(P->S_, A.worldBack_), A.pop_, {});
	Put(P->S_, A.world_, Get(b_, A.w_));
	Put(P->S_, A.ledger_, Get(b_, A.ledger_));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4089 */
static FVal F_fn_821(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	Put(P1->V[0], Get(P0->V[0], A.group_), FVal(!Truthy(GetAt(P1->V[0], Get(P0->V[0], A.group_)))));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4089 */
static FVal F_fn_820(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12;
	FEnvPtr E2404 = NewEnv(P0, 1);
	E2404->V[0] = C[0];
	const FVal& i_ = C[1];
	FVal mod_ = (Truthy(Get(E2404->V[0], A.refused_)) ? Get(E2404->V[0], A.mod_) : (T5 = (T1 = GetAt(P->EVENT_MOD_, Get(E2404->V[0], A.kind_)), Truthy(T1) ? T1 : (T3 = (T2 = Do(F_rec, {V(A.event_), Get(E2404->V[0], A.type_)}), IsNil(T2) ? FVal() : Get(T2, A.from_)), Truthy(T3) ? (T4 = GetAt(P->MOD_, Get(Do(F_rec, {V(A.event_), Get(E2404->V[0], A.type_)}), A.from_)), IsNil(T4) ? FVal() : Get(T4, A.id_)) : T3)), Truthy(T5) ? T5 : V(A.rules_)));
	FVal first_ = (T6 = Get(E2404->V[0], A.refused_), Truthy(T6) ? T6 : FVal((!Same((T7 = GetAt(Get(P->S_, A.ledger_), FVal((Num(i_) - 1.))), IsNil(T7) ? FVal() : Get(T7, A.group_)), Get(E2404->V[0], A.group_)))));
	FVal wrote_ = ((Truthy(first_) && !Truthy(Get(E2404->V[0], A.refused_))) ? Send(Get(P->D_, A.wrote_), A.get_, {Get(E2404->V[0], A.group_)}) : Null);
	return Do(F_html, {Tpl(252), (T8 = (Truthy(first_) ? FVal(!Truthy(Get(E2404->V[0], A.refused_))) : first_), Truthy(T8) ? Do(F_html, {Tpl(253), (Add(V(A.g_), Get(E2404->V[0], A.group_))), Get(E2404->V[0], A.label_), (Truthy((T9 = wrote_, IsNil(T9) ? FVal() : FVal(LenN(T9)))) ? Do(F_html, {Tpl(254), ToText(FVal(!!Truthy(GetAt(P0->V[0], Get(E2404->V[0], A.group_))))), Fn(F_fn_821, E2404), Do(F_icon, {(Truthy(GetAt(P0->V[0], Get(E2404->V[0], A.group_))) ? V(A.down_) : V(A.right_)), V(A.s_)}), Do(F_plural, {FVal(LenN(wrote_)), V(A.row_)})}) : V(K[5])), ((Truthy(GetAt(P0->V[0], Get(E2404->V[0], A.group_))) && Truthy(wrote_)) ? Do(F_html, {Tpl(255), P->RowList_, (Add(V(A.w_), Get(E2404->V[0], A.group_))), wrote_}) : V(K[5]))}) : T8), Get(E2404->V[0], A.id_), Do(F_cx, {V(A.lent_), (T10 = Get(E2404->V[0], A.refused_), Truthy(T10) ? V(A.no_) : T10)}), mod_, Do(F_clock, {FVal((Num(Get(E2404->V[0], A.hour_)) * 60.))}), Do(F_icon, {(Truthy(Get(E2404->V[0], A.refused_)) ? V(A.x_) : (T12 = (T11 = GetAt(P->MOD_, mod_), IsNil(T11) ? FVal() : Get(T11, A.icon_)), Truthy(T12) ? T12 : V(A.wave_)))}), (Truthy(Get(E2404->V[0], A.refused_)) ? Do(F_html, {Tpl(256), Get(E2404->V[0], A.label_), Get(E2404->V[0], A.why_)}) : Do(F_eventText, {E2404->V[0]})), (Truthy(Get(E2404->V[0], A.refused_)) ? V(K[5]) : Get(E2404->V[0], A.type_))});
}

/* LedgerTab, line 4086 */
FVal F_LedgerTab(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E2402 = NewEnv(nullptr, 1);
	E2402->V[0] = (T1 = Get(Get(P->S_, A.ui_), A.st_), T2 = Get(T1, A.wrote_), Truthy(T2) ? T2 : Put(T1, A.wrote_, NewObj()));
	if (!Truthy(LenN(Get(P->S_, A.ledger_))))
	{
		return Do(F_html, {Tpl(250)});
	}
	return Do(F_html, {Tpl(251), FVal(!Truthy((T3 = Get(P->S_, A.worldBack_), IsNil(T3) ? FVal() : FVal(LenN(T3))))), Fn(F_fn_819, E2402), Do(F_icon, {V(A.undo_)}), P->resetWorld_, Do(F_icon, {V(A.refresh_)}), Send(Get(P->S_, A.ledger_), A.map_, {Fn(F_fn_820, E2402)})});
}

/* resetWorld, line 4091 */
FVal F_resetWorld(const FCall& C)
{
	FVal T1;
	Put(P->S_, A.worldBack_, FArrB().Spread((T1 = Get(P->S_, A.worldBack_), Truthy(T1) ? T1 : NewArr())).Add(Obj({{A.w_, Get(P->S_, A.world_)}, {A.ledger_, Get(P->S_, A.ledger_)}})).End());
	Put(P->S_, A.world_, FObjB().Spread(Do(F_clone, {Get(Do(F_rec, {V(A.world_), V(A.start_)}), A.data_)})).Set(A.who_, (Truthy(GetAt(Get(Get(Do(F_rec, {V(A.world_), V(A.start_)}), A.data_), A.owners_), Get(Get(P->S_, A.world_), A.who_))) ? Get(Get(P->S_, A.world_), A.who_) : Get(Get(Do(F_rec, {V(A.world_), V(A.start_)}), A.data_), A.who_))).End());
	Put(P->S_, A.ledger_, NewArr());
	Do(F_toast, {V(K[2477])});
	return FVal();
}

/* line 4095 */
static FVal F_fn_822(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((!Truthy(P0->V[2]) || ((Same(Get(p_, A.kind_), P0->V[0])) && (Same(Get(p_, A.id_), P0->V[1])))));
}

/* line 4095 */
static FVal F_fn_823(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal(((Is(Get(a_, A.level_), A.error_) ? 0. : 1.) - (Is(Get(b_, A.level_), A.error_) ? 0. : 1.)));
}

/* line 4096 */
static FVal F_fn_825(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	Put(Get(Get(P->S_, A.ui_), A.st_), (Add((Add((Add(V(K[2488]), Get(P0->V[0], A.kind_))), V(K[31]))), Get(P0->V[0], A.id_))), Get(P0->V[0], A.path_));
	(T1 = GetAt(P->STUDIO_, Get(GetAt(P->KINDS_, Get(P0->V[0], A.kind_)), A.mod_)), IsNil(T1) ? FVal() : (!CanSend(T1, A.reveal_) ? FVal() : Send(T1, A.reveal_, {P0->V[0]})));
	Do(F_go, {Get(P0->V[0], A.kind_), Get(P0->V[0], A.id_), Get(P0->V[0], A.path_)});
	return FVal();
}

/* line 4096 */
static FVal F_fn_824(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	FEnvPtr E2414 = NewEnv(P0, 1);
	E2414->V[0] = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(258), i_, Get(GetAt(P->KINDS_, Get(E2414->V[0], A.kind_)), A.mod_), Fn(F_fn_825, E2414), (Is(Get(E2414->V[0], A.level_), A.error_) ? V(A.bad_) : V(A.warn_)), (Truthy(Get(E2414->V[0], A.db_)) ? V(K[2489]) : FVal()), Do(F_icon, {(Truthy(Get(E2414->V[0], A.db_)) ? V(A.db_) : V(A.alert_)), V(A.s_)}), Do(F_icon, {Get(GetAt(P->KINDS_, Get(E2414->V[0], A.kind_)), A.icon_), V(A.s_)}), (T2 = (T1 = Do(F_rec, {Get(E2414->V[0], A.kind_), Get(E2414->V[0], A.id_)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : Get(E2414->V[0], A.id_)), Get(E2414->V[0], A.msg_), (T4 = (T3 = Get(E2414->V[0], A.db_), Truthy(T3) ? Do(F_cure, {Get(E2414->V[0], A.msg_)}) : T3), Truthy(T4) ? Do(F_html, {Tpl(259), Get(Do(F_cure, {Get(E2414->V[0], A.msg_)}), A.act_), Do(F_icon, {V(A.plus_)}), Get(Do(F_cure, {Get(E2414->V[0], A.msg_)}), A.label_)}) : T4)});
}

/* ProblemsTab, line 4094 */
FVal F_ProblemsTab(const FCall& C)
{
	FEnvPtr E2411 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E2411->V[0] = Get(Q1, A.kind_);
	E2411->V[1] = Get(Q1, A.id_);
	const FVal Q2 = Do(F_useState, {FVal(false)});
	const FVal Q3 = AsList(Q2);
	E2411->V[2] = ItemAt(Q3, 0);
	FVal setMine_ = ItemAt(Q3, 1);
	FVal list_ = Send(Send(Do(F_problems, {}), A.filter_, {Fn(F_fn_822, E2411)}), A.sort_, {Fn(F_fn_823, E2411)});
	return Do(F_html, {Tpl(257), P->Seg_, E2411->V[2], setMine_, Arr({Arr({FVal(false), V(K[2480])}), Arr({FVal(true), V(K[2481])})}), (Truthy(P->HOST_) ? V(K[5]) : V(K[2482])), (Truthy(LenN(list_)) ? Send(list_, A.map_, {Fn(F_fn_824, E2411)}) : Do(F_html, {Tpl(260), Do(F_icon, {V(A.check_), V(A.l_)}), (Truthy(E2411->V[2]) ? V(K[2493]) : V(K[2494]))}))});
}

/* line 4093 */
static FVal F_fn_826(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.data_, FObjB().Spread(Do(F_clone, {Get(P->S_, A.world_)})).Set(A.who_, Get(Get(d_, A.data_), A.who_)).Set(A.view_, V(A.host_)).End());
	for (FIter Q1(Values(Get(Get(d_, A.data_), A.owners_))); Q1.Next();)
	{
		FVal o_ = Q1.Value;
		{
			(Del(o_, A.lent_));
		}
	}
	return FVal();
}

/* run, line 4093 */
static FVal F_run_4(const FCall& C)
{
	return Do(F_stepHistory, {FVal(true)});
}

/* keepWorld, line 4093 */
FVal F_keepWorld(const FCall& C)
{
	Do(F_change, {V(A.world_), V(A.start_), V(K[2495]), Fn(F_fn_826, nullptr)});
	Do(F_toast, {V(K[2496]), V(K[5]), Obj({{A.label_, V(A.Undo_)}, {A.run_, Fn(F_run_4, nullptr)}})});
	return FVal();
}

/* line 4102 */
static FVal F_fn_827(const FCall& C)
{
	const FVal& b_ = C[0];
	return Get(b_, A.stacks_);
}

/* line 4102 */
static FVal F_fn_828(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.item_);
}

/* line 4102 */
static FVal F_fn_829(const FCall& C)
{
	const FVal& q_ = C[0];
	return FVal((Is(Get(q_, A.status_), A.active_) || Is(Get(q_, A.status_), A.ready_)));
}

/* line 4103 */
static FVal F_fn_831(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	Put(GetAt(Get(n_, A.owners_), Get(n_, A.who_)), A.pool_, FObjB().Spread(Get(GetAt(Get(n_, A.owners_), Get(n_, A.who_)), A.pool_)).SetAt(P1->V[0], P0->V[0]).End());
	return FVal();
}

/* line 4103 */
static FVal F_fn_830(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2422 = NewEnv(P0, 1);
	E2422->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_831, E2422)});
}

/* Bar, line 4103 */
static FVal F_Bar_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E2421 = NewEnv(P0, 1);
	E2421->V[0] = C[0];
	const FVal& tone_ = C[1];
	FVal v_ = Do(F_attrOf, {P0->V[0], Get(P0->V[0], A.who_), E2421->V[0]});
	return Do(F_html, {Tpl(261), (T1 = Do(F_rec, {V(A.attribute_), E2421->V[0]}), IsNil(T1) ? FVal() : Get(T1, A.title_)), P->Slider_, Get(v_, A.value_), (T2 = Get(v_, A.min_), Truthy(T2) ? T2 : FVal(0.)), (IsFinite(Get(v_, A.max_)) ? Get(v_, A.max_) : FVal(100.)), FVal(1.), tone_, E2421->V[0], Fn(F_fn_830, E2421), Do(F_fmt, {Get(v_, A.value_)}), Do(F_fmt, {Get(v_, A.max_)})});
}

/* line 4104 */
static FVal F_fn_832(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return Arr({a_, Do(F_attrOf, {P0->V[0], Get(P0->V[0], A.who_), a_})});
}

/* line 4106 */
static FVal F_fn_835(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	Put(n_, A.who_, P0->V[0]);
	if (!Truthy(Send(Get(n_, A.party_), A.includes_, {P0->V[0]})))
	{
		Put(n_, A.party_, FArrB().Add(P0->V[0]).Spread(Send(Get(n_, A.party_), A.slice_, {FVal(1.)})).End());
	}
	return FVal();
}

/* line 4106 */
static FVal F_fn_834(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setWorld, {Fn(F_fn_835, P0)});
}

/* line 4106 */
static FVal F_fn_833(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	FEnvPtr E2425 = NewEnv(P0, 1);
	E2425->V[0] = C[0];
	return Do(F_html, {Tpl(263), E2425->V[0], Cat({V(K[2522]), ((Same(E2425->V[0], Get(P0->V[0], A.who_))) ? V(K[2523]) : V(A.transparent_)), V(K[2524]), ((Same(E2425->V[0], Get(P0->V[0], A.who_))) ? V(K[2525]) : V(A.none_))}), ToText(FVal((Same(E2425->V[0], Get(P0->V[0], A.who_))))), Fn(F_fn_834, E2425), P->Face_, (T1 = Get(GetAt(Get(P0->V[0], A.owners_), E2425->V[0]), A.face_), Truthy(T1) ? T1 : E2425->V[0]), FVal(36.), Get(GetAt(Get(P0->V[0], A.owners_), E2425->V[0]), A.name_), (T3 = (T2 = Do(F_rec, {V(A.set_), Get(GetAt(Get(P0->V[0], A.owners_), E2425->V[0]), A.set_)}), IsNil(T2) ? FVal() : Get(T2, A.title_)), Truthy(T3) ? T3 : V(K[22]))});
}

/* line 4108 */
static FVal F_fn_838(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& n_ = C[0];
	FVal o_ = GetAt(Get(n_, A.owners_), Get(n_, A.who_));
	Put(o_, A.earned_, FObjB().Spread(Get(o_, A.earned_)).SetAt(P1->V[0], FVal((Num((Add((T2 = (T1 = Get(o_, A.earned_), IsNil(T1) ? FVal() : GetAt(T1, P1->V[0])), Truthy(T2) ? T2 : FVal(0.)), P0->V[0]))) - Num(Get(P1->V[1], A.value_))))).End());
	return FVal();
}

/* line 4108 */
static FVal F_fn_837(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2429 = NewEnv(P0, 1);
	E2429->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_838, E2429)});
}

/* line 4108 */
static FVal F_fn_836(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2428 = NewEnv(P0, 2);
	const FVal Q1 = AsList(C[0]);
	E2428->V[0] = ItemAt(Q1, 0);
	E2428->V[1] = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(264), E2428->V[0], Get(Get(E2428->V[1], A.def_), A.title_), P->SayNum_, Get(E2428->V[1], A.value_), Get(Get(E2428->V[1], A.def_), A.title_), Fn(F_fn_837, E2428)});
}

/* line 4109 */
static FVal F_fn_840(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	FVal r_ = Do(F_giveItem, {n_, Get(n_, A.who_), P0->V[0], FVal(1.)});
	if (!Truthy(Get(r_, A.ok_)))
	{
		Do(F_toast, {(T1 = Get(r_, A.say_), Truthy(T1) ? T1 : GetAt(P->WHY_, Get(r_, A.why_))), V(A.bad_)});
	}
	return FVal();
}

/* set, line 4109 */
static FVal F_set_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2432 = NewEnv(P0, 1);
	E2432->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_840, E2432)});
}

/* line 4109 */
static FVal F_fn_839(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_pickRecord, {Get(e_, A.currentTarget_), Obj({{A.kind_, V(A.item_)}, {A.set_, Fn(F_set_5, P0)}, {A.create_, FVal(false)}})});
}

/* line 4109 */
static FVal F_fn_843(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	double D1 = 0;
	const FVal& q_ = C[0];
	double d_ = (D1 = JsRound(Num(P0->V[0])), D1 - Num(Do(F_countItem, {q_, Get(q_, A.who_), P1->V[0]})));
	if ((d_ > 0.))
	{
		Do(F_giveItem, {q_, Get(q_, A.who_), P1->V[0], FVal(d_)});
	}
	else
	{
		if ((d_ < 0.))
		{
			Do(F_takeItem, {q_, Get(q_, A.who_), P1->V[0], FVal((-d_))});
		}
	}
	return FVal();
}

/* line 4109 */
static FVal F_fn_842(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2435 = NewEnv(P0, 1);
	E2435->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_843, E2435)});
}

/* line 4109 */
static FVal F_fn_841(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E2434 = NewEnv(P0, 1);
	E2434->V[0] = C[0];
	FVal r_ = Do(F_rec, {V(A.item_), E2434->V[0]});
	FVal n_ = Do(F_countItem, {P0->V[0], Get(P0->V[0], A.who_), E2434->V[0]});
	return Do(F_html, {Tpl(265), E2434->V[0], (Add(V(K[2531]), E2434->V[0])), P->RecArt_, r_, FVal(17.), P->SayNum_, n_, (T2 = (T1 = r_, IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : E2434->V[0]), Fn(F_fn_842, E2434)});
}

/* line 4110 */
static FVal F_fn_846(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	return Do(F_setFact, {n_, Get(P1->V[0], A.id_), P0->V[0]});
}

/* line 4110 */
static FVal F_fn_845(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2438 = NewEnv(P0, 1);
	E2438->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_846, E2438)});
}

/* line 4110 */
static FVal F_fn_844(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2437 = NewEnv(P0, 1);
	E2437->V[0] = C[0];
	return Do(F_html, {Tpl(266), Get(E2437->V[0], A.id_), Get(E2437->V[0], A.title_), P->SayNum_, Do(F_factOf, {P0->V[0], Get(E2437->V[0], A.id_)}), Get(E2437->V[0], A.title_), Fn(F_fn_845, E2437)});
}

/* line 4111 */
static FVal F_fn_850(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal((!Same(Get(k_, A.id_), Get(P0->V[0], A.id_))));
}

/* line 4111 */
static FVal F_fn_849(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	(T1 = GetAt(Get(n_, A.owners_), Get(n_, A.who_)), Put(T1, A.live_, Send(Get(GetAt(Get(n_, A.owners_), Get(n_, A.who_)), A.live_), A.filter_, {Fn(F_fn_850, P0)})));
	return FVal();
}

/* line 4111 */
static FVal F_fn_848(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setWorld, {Fn(F_fn_849, P0)});
}

/* line 4111 */
static FVal F_fn_847(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2440 = NewEnv(P0, 1);
	E2440->V[0] = C[0];
	return Do(F_html, {Tpl(268), Get(E2440->V[0], A.id_), P->RecArt_, Do(F_rec, {V(A.effect_), Get(E2440->V[0], A.effect_)}), FVal(17.), (T1 = Do(F_rec, {V(A.effect_), Get(E2440->V[0], A.effect_)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), ((Gt(Get(E2440->V[0], A.stacks_), 1.)) ? (Add(V(K[1589]), Get(E2440->V[0], A.stacks_))) : V(K[5])), Fn(F_fn_848, E2440), Do(F_icon, {V(A.x_), V(A.s_)})});
}

/* line 4111 */
static FVal F_fn_851(const FCall& C)
{
	FVal T1;
	const FVal& q_ = C[0];
	return Do(F_html, {Tpl(269), Get(q_, A.key_), Do(F_icon, {V(A.flag_), V(A.s_)}), (T1 = Do(F_rec, {V(A.quest_), Get(q_, A.quest_)}), IsNil(T1) ? FVal() : Get(T1, A.title_))});
}

/* line 4112 */
static FVal F_fn_853(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	Put(n_, A.day_, FVal(JsMax({1., JsRound(Num(P0->V[0]))})));
	return FVal();
}

/* line 4112 */
static FVal F_fn_852(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2445 = NewEnv(P0, 1);
	E2445->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_853, E2445)});
}

/* line 4112 */
static FVal F_fn_855(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	Put(n_, A.hour_, P0->V[0]);
	return FVal();
}

/* line 4112 */
static FVal F_fn_854(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2447 = NewEnv(P0, 1);
	E2447->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_855, E2447)});
}

/* line 4112 */
static FVal F_fn_857(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	Put(n_, A.view_, P0->V[0]);
	return FVal();
}

/* line 4112 */
static FVal F_fn_856(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2449 = NewEnv(P0, 1);
	E2449->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_857, E2449)});
}

/* WorldPanel, line 4101 */
FVal F_WorldPanel(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E2417 = NewEnv(nullptr, 1);
	E2417->V[0] = Get(P->S_, A.world_);
	FVal me_ = GetAt(Get(E2417->V[0], A.owners_), Get(E2417->V[0], A.who_));
	FVal bag_ = Do(F_uniq, {Send(Send(Do(F_bagsOf, {E2417->V[0], Get(E2417->V[0], A.who_)}), A.flatMap_, {Fn(F_fn_827, E2417)}), A.map_, {Fn(F_fn_828, E2417)})});
	FVal live_ = (T1 = Get(me_, A.live_), Truthy(T1) ? T1 : NewArr());
	FVal quests_ = Send(Values(Get(E2417->V[0], A.quests_)), A.filter_, {Fn(F_fn_829, E2417)});
	FVal Bar_ = Fn(F_Bar_1, E2417);
	FVal nums_ = Send(Do(F_valuesOf, {E2417->V[0], Get(E2417->V[0], A.who_), FVal(6.)}), A.map_, {Fn(F_fn_832, E2417)});
	FVal vit_ = Do(F_vitals, {E2417->V[0], Get(E2417->V[0], A.who_)});
	return Do(F_html, {Tpl(262), Get(P->D_, A.name_), P->resetWorld_, Do(F_icon, {V(A.refresh_)}), FVal(!Truthy(Send(Get(P->D_, A.has_), A.has_, {V(A.attribute_owner_)}))), (Truthy(Send(Get(P->D_, A.has_), A.has_, {V(A.attribute_owner_)})) ? V(K[2517]) : Cat({Get(P->D_, A.name_), V(K[2518])})), P->keepWorld_, Do(F_icon, {V(A.pin_)}), Send(Send(Do(F_people, {E2417->V[0]}), A.slice_, {FVal(0.), FVal(6.)}), A.map_, {Fn(F_fn_833, E2417)}), (T2 = Get(vit_, A.main_), Truthy(T2) ? Call(Bar_, {Get(vit_, A.main_), V(K[1865])}) : T2), (T3 = Get(vit_, A.second_), Truthy(T3) ? Call(Bar_, {Get(vit_, A.second_), V(K[552])}) : T3), (T5 = (T4 = Get(vit_, A.shield_), Truthy(T4) ? Get(Do(F_attrOf, {E2417->V[0], Get(E2417->V[0], A.who_), Get(vit_, A.shield_)}), A.held_) : T4), Truthy(T5) ? Call(Bar_, {Get(vit_, A.shield_), V(K[2526])}) : T5), Send(nums_, A.map_, {Fn(F_fn_836, E2417)}), Do(F_fmt, {Do(F_sum, {Send(Do(F_bagsOf, {E2417->V[0], Get(E2417->V[0], A.who_)}), A.map_, {P->bagWeight_})}), FVal(1.)}), Fn(F_fn_839, E2417), Do(F_icon, {V(A.plus_), V(A.s_)}), Send(bag_, A.map_, {Fn(F_fn_841, E2417)}), Send(Do(F_all, {V(A.fact_)}), A.map_, {Fn(F_fn_844, E2417)}), ((Truthy(LenN(live_)) || Truthy(LenN(quests_))) ? Do(F_html, {Tpl(267), Send(live_, A.map_, {Fn(F_fn_847, E2417)}), Send(quests_, A.map_, {Fn(F_fn_851, E2417)})}) : Null), P->SayNum_, Get(E2417->V[0], A.day_), Fn(F_fn_852, E2417), P->Slider_, Get(E2417->V[0], A.hour_), FVal(0.), FVal(23.75), FVal(0.25), Fn(F_fn_854, E2417), Do(F_clock, {FVal((Num(Get(E2417->V[0], A.hour_)) * 60.))}), P->Seg_, Get(E2417->V[0], A.view_), Fn(F_fn_856, E2417), Arr({Arr({V(A.host_), V(A.Host_), Null, V(K[2537])}), Arr({V(A.guest_), V(A.Guest_), Null, V(K[2538])})})});
}

/* setWorld, line 4100 */
FVal F_setWorld(const FCall& C)
{
	const FVal& fn_ = C[0];
	FVal w_ = Do(F_clone, {Get(P->S_, A.world_)});
	Call(fn_, {w_});
	Put(P->S_, A.world_, w_);
	Do(F_redrawAll, {});
	return FVal();
}

/* act, line 4118 */
static FVal F_act_55(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(Get(P->S_, A.ui_), A.module_, Get(P0->V[0], A.id_));
	Do(F_saveLayout, {});
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4118 */
static FVal F_fn_858(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2453 = NewEnv(P0, 1);
	E2453->V[0] = C[0];
	return Obj({{A.label_, (Add(V(K[2539]), Get(E2453->V[0], A.title_)))}, {A.icon_, Get(E2453->V[0], A.icon_)}, {A.mod_, Get(E2453->V[0], A.id_)}, {A.act_, Fn(F_act_55, E2453)}});
}

/* line 4118 */
static FVal F_fn_859(const FCall& C)
{
	const FVal& k_ = C[0];
	return (!Truthy(Get(k_, A.hidden_)) ? Send(Get(P->D_, A.has_), A.has_, {Get(GetAt(P->LAY_, Get(k_, A.kind_)), A.t_)}) : FVal(false));
}

/* line 4118 */
static FVal F_fn_861(const FCall& C)
{
	FVal T1;
	return (T1 = Send(W.document_, A.getElementById_, {V(A.title_)}), IsNil(T1) ? FVal() : Send(T1, A.select_, {}));
}

/* act, line 4118 */
static FVal F_act_56(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal r_ = Do(F_createRecord, {Get(P0->V[0], A.kind_), (Add(V(K[2327]), Get(P0->V[0], A.one_)))});
	if (Truthy(r_))
	{
		Do(F_go, {Get(P0->V[0], A.kind_), Get(r_, A.id_)});
		Call(W.setTimeout_, {Fn(F_fn_861, P0), FVal(40.)});
	}
	return FVal();
}

/* line 4118 */
static FVal F_fn_860(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2456 = NewEnv(P0, 1);
	E2456->V[0] = C[0];
	return Obj({{A.label_, (Add(V(K[2327]), Get(E2456->V[0], A.one_)))}, {A.icon_, V(A.plus_)}, {A.mod_, Get(E2456->V[0], A.mod_)}, {A.act_, Fn(F_act_56, E2456)}});
}

/* act, line 4119 */
static FVal F_act_57(const FCall& C)
{
	Put(P->S_, A.sheet_, Obj({{A.type_, V(A.review_)}}));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4119 */
static FVal F_fn_862(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal((!Is(x_, K[190]) && !Truthy(Get(x_, A.disabled_))));
}

/* act, line 4120 */
static FVal F_act_58(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_duplicate, {Get(P0->V[0], A.kind_), Get(P0->V[0], A.id_)});
}

/* act, line 4120 */
static FVal F_act_59(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_removeRecord, {Get(P0->V[0], A.kind_), Get(P0->V[0], A.id_)});
}

/* commands, line 4117 */
FVal F_commands(const FCall& C)
{
	FEnvPtr E2452 = NewEnv(nullptr, 1);
	E2452->V[0] = Do(F_current, {});
	FVal list_ = FArrB().Spread(Send(P->MODULES_, A.map_, {Fn(F_fn_858, E2452)})).Spread(Send(Send(Values(P->KINDS_), A.filter_, {Fn(F_fn_859, E2452)}), A.map_, {Fn(F_fn_860, E2452)})).Add(Obj({{A.label_, V(K[2540])}, {A.icon_, V(A.check_)}, {A.act_, Fn(F_act_57, E2452)}})).Add(Obj({{A.label_, V(K[2541])}, {A.icon_, V(A.refresh_)}, {A.act_, P->resetWorld_}})).Spread(Send(Do(F_databaseMenu, {}), A.filter_, {Fn(F_fn_862, E2452)})).End();
	if ((!Is(Get(Get(P->S_, A.ui_), A.module_), A.home_) && Truthy(E2452->V[0])))
	{
		Send(list_, A.unshift_, {Obj({{A.label_, (Add(V(K[1217]), Get(Get(E2452->V[0], A.r_), A.title_)))}, {A.icon_, V(A.copy_)}, {A.key_, V(K[2403])}, {A.act_, Fn(F_act_58, E2452)}}), Obj({{A.label_, (Add(V(K[1218]), Get(Get(E2452->V[0], A.r_), A.title_)))}, {A.icon_, V(A.trash_)}, {A.act_, Fn(F_act_59, E2452)}})});
	}
	return list_;
}

/* walk, line 4125 */
static FVal F_walk_9(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& v_ = C[0];
	const FVal& path_ = C[1];
	if ((Ge(LenN(P2->V[2]), P2->V[1])))
	{
		return FVal();
	}
	if ((Truthy(v_) && IsType(v_, A.object_)))
	{
		for (FKeyIter Q1(v_); Q1.Next();)
		{
			FVal x_ = Q1.Value;
			{
				if ((!Is(x_, A.desk_) && !(Is(path_, K[5]) && ((Is(x_, A.title_) || Is(x_, A.id_)) || Is(x_, A.tags_)))))
				{
					Call(FVal(C.Self), {GetAt(v_, x_), Do(F_joinPath, {path_, x_})});
				}
			}
		}
	}
	else
	{
		if ((IsType(v_, A.string_) && Truthy(Send(Send(v_, A.toLowerCase_, {}), A.includes_, {P2->V[0]}))))
		{
			Send(P2->V[2], A.push_, {Obj({{A.k_, P1->V[0]}, {A.r_, P0->V[0]}, {A.path_, path_}, {A.text_, v_}})});
		}
	}
	return FVal();
}

/* deepHits, line 4123 */
FVal F_deepHits(const FCall& C)
{
	FEnvPtr E2464 = NewEnv(nullptr, 3);
	E2464->V[0] = C[0];
	E2464->V[1] = C[1];
	if (IsUndef(E2464->V[1])) E2464->V[1] = FVal(24.);
	E2464->V[2] = NewArr();
	for (FKeyIter Q1(P->KINDS_); Q1.Next();)
	{
		FEnvPtr E2465 = NewEnv(E2464, 1);
		E2465->V[0] = Q1.Value;
		{
			if (!Truthy(Get(GetAt(P->KINDS_, E2465->V[0]), A.hidden_)))
			{
				for (FIter Q2(Do(F_all, {E2465->V[0]})); Q2.Next();)
				{
					FEnvPtr E2466 = NewEnv(E2465, 1);
					E2466->V[0] = Q2.Value;
					Call(Fn(F_walk_9, E2466), {E2466->V[0], V(K[5])});
				}
			}
		}
	}
	return E2464->V[2];
}

/* close, line 4130 */
static FVal F_close_2(const FCall& C)
{
	Put(P->S_, A.palette_, Null);
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4130 */
static FVal F_fn_863(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	return Send(w_, A.startsWith_, {P0->V[4]});
}

/* score, line 4130 */
static FVal F_score_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal s_ = C[0];
	(s_ = Send(s_, A.toLowerCase_, {}));
	return FVal(((Same(s_, P0->V[4])) ? 0. : (Truthy(Send(s_, A.startsWith_, {P0->V[4]})) ? 1. : (Truthy(Send(Send(s_, A.split_, {Rx(49)}), A.some_, {Fn(F_fn_863, P0)})) ? 2. : (Truthy(Send(s_, A.includes_, {P0->V[4]})) ? 3. : 9.)))));
}

/* line 4131 */
static FVal F_fn_864(const FCall& C)
{
	const FVal& k_ = C[0];
	return FVal(!Truthy(Get(GetAt(P->KINDS_, k_), A.hidden_)));
}

/* line 4131 */
static FVal F_fn_866(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& r_ = C[0];
	return Obj({{A.k_, P0->V[0]}, {A.r_, r_}, {A.s_, FVal((Truthy(P1->V[4]) ? JsMin({Num(Call(P1->V[6], {Get(r_, A.title_)})), Num((Add(Call(P1->V[6], {Get(r_, A.id_)}), FVal(0.5))))}) : (Truthy(Do(F_isChanged, {P0->V[0], Get(r_, A.id_)})) ? 1. : 9.)))}});
}

/* line 4131 */
static FVal F_fn_865(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2476 = NewEnv(P0, 1);
	E2476->V[0] = C[0];
	return Send(Do(F_all, {E2476->V[0]}), A.map_, {Fn(F_fn_866, E2476)});
}

/* line 4131 */
static FVal F_fn_867(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal((Lt(Get(x_, A.s_), 9.)));
}

/* line 4131 */
static FVal F_fn_868(const FCall& C)
{
	FVal T1;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return (T1 = FVal((Num(Get(a_, A.s_)) - Num(Get(b_, A.s_)))), Truthy(T1) ? T1 : Send(Get(Get(a_, A.r_), A.title_), A.localeCompare_, {Get(Get(b_, A.r_), A.title_)}));
}

/* line 4131 */
static FVal F_fn_869(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return FVal((!Truthy(P0->V[4]) || (Lt(Call(P0->V[6], {Get(c_, A.label_)}), 9.))));
}

/* line 4132 */
static FVal F_fn_871(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {Get(P0->V[0], A.k_), Get(Get(P0->V[0], A.r_), A.id_)});
}

/* line 4132 */
static FVal F_fn_870(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2481 = NewEnv(P0, 1);
	E2481->V[0] = C[0];
	return Fn(F_fn_871, E2481);
}

/* line 4132 */
static FVal F_fn_872(const FCall& C)
{
	const FVal& c_ = C[0];
	return Get(c_, A.act_);
}

/* line 4132 */
static FVal F_fn_874(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	Put(Get(Get(P->S_, A.ui_), A.st_), (Add((Add((Add(V(K[2488]), Get(P0->V[0], A.k_))), V(K[31]))), Get(Get(P0->V[0], A.r_), A.id_))), Get(P0->V[0], A.path_));
	(T1 = GetAt(P->STUDIO_, Get(GetAt(P->KINDS_, Get(P0->V[0], A.k_)), A.mod_)), IsNil(T1) ? FVal() : (!CanSend(T1, A.reveal_) ? FVal() : Send(T1, A.reveal_, {Obj({{A.kind_, Get(P0->V[0], A.k_)}, {A.id_, Get(Get(P0->V[0], A.r_), A.id_)}, {A.path_, Get(P0->V[0], A.path_)}})})));
	Do(F_go, {Get(P0->V[0], A.k_), Get(Get(P0->V[0], A.r_), A.id_), Get(P0->V[0], A.path_)});
	return FVal();
}

/* line 4132 */
static FVal F_fn_873(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2484 = NewEnv(P0, 1);
	E2484->V[0] = C[0];
	return Fn(F_fn_874, E2484);
}

/* run, line 4132 */
static FVal F_run_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& i_ = C[0];
	Call(P0->V[5], {});
	(T1 = GetAt(P0->V[9], i_), IsNil(T1) ? FVal() : Call(T1, {}));
	return FVal();
}

/* line 4133 */
static FVal F_fn_875(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	(T1 = Get(P0->V[3], A.current_), IsNil(T1) ? FVal() : (T2 = Send(T1, A.querySelector_, {V(K[257])}), IsNil(T2) ? FVal() : Send(T2, A.scrollIntoView_, {Obj({{A.block_, V(A.nearest_)}})})));
	return FVal();
}

/* onPointerMove, line 4134 */
static FVal F_onPointerMove_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return ((!Same(P0->V[0], P1->V[1])) ? Call(P1->V[2], {P0->V[0]}) : FVal(false));
}

/* onClick, line 4134 */
static FVal F_onClick_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[10], {P0->V[0]});
}

/* hit, line 4134 */
static FVal F_hit_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2488 = NewEnv(P0, 1);
	E2488->V[0] = C[0];
	return Obj({{A.class_, Do(F_cx, {V(A.it_), ((Same(E2488->V[0], P0->V[1])) ? V(A.at_) : FVal(false))})}, {A.onPointerMove_, Fn(F_onPointerMove_1, E2488)}, {A.onClick_, Fn(F_onClick_1, E2488)}});
}

/* line 4135 */
static FVal F_fn_876(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if ((Same(Get(e_, A.target_), Get(e_, A.currentTarget_))))
	{
		Call(P0->V[5], {});
	}
	return FVal();
}

/* line 4135 */
static FVal F_fn_877(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if ((Is(Get(e_, A.key_), A.ArrowDown_) || Is(Get(e_, A.key_), A.ArrowUp_)))
	{
		Send(e_, A.preventDefault_, {});
		Call(P0->V[2], {FVal((Truthy(LenN(P0->V[9])) ? (Mod(Num((Add((Add(P0->V[1], FVal((Is(Get(e_, A.key_), A.ArrowDown_) ? 1. : (-1.))))), FVal(LenN(P0->V[9]))))), LenN(P0->V[9]))) : 0.))});
	}
	else
	{
		if (Is(Get(e_, A.key_), A.Enter_))
		{
			Send(e_, A.preventDefault_, {});
			Call(P0->V[10], {P0->V[1]});
		}
		else
		{
			if (Is(Get(e_, A.key_), A.Escape_))
			{
				Send(e_, A.preventDefault_, {});
				Send(e_, A.stopPropagation_, {});
				Call(P0->V[5], {});
			}
		}
	}
	return FVal();
}

/* line 4136 */
static FVal F_fn_879(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(P0->V[0], A.focus_, {});
}

/* line 4136 */
static FVal F_fn_878(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2496 = NewEnv(P0, 1);
	E2496->V[0] = C[0];
	if ((Truthy(E2496->V[0]) && !Truthy(Get(E2496->V[0], A._f_))))
	{
		Put(E2496->V[0], A._f_, FVal(1.));
		Call(W.setTimeout_, {Fn(F_fn_879, E2496)});
	}
	return FVal();
}

/* line 4136 */
static FVal F_fn_880(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	Call(P0->V[0], {Get(Get(e_, A.target_), A.value_)});
	Call(P0->V[2], {FVal(0.)});
	return FVal();
}

/* line 4137 */
static FVal F_fn_881(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[3], A.current_, el_);
}

/* line 4137 */
static FVal F_fn_882(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(272), (Add(Get(x_, A.k_), Get(Get(x_, A.r_), A.id_))), Get(GetAt(P->KINDS_, Get(x_, A.k_)), A.mod_), Call(P0->V[11], {i_}), P->RecArt_, Get(x_, A.k_), Get(x_, A.r_), FVal(25.), Get(Get(x_, A.r_), A.title_), Get(Get(x_, A.r_), A.id_), Do(F_title, {Get(GetAt(P->KINDS_, Get(x_, A.k_)), A.one_)})});
}

/* line 4138 */
static FVal F_fn_883(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& c_ = C[0];
	const FVal& j_ = C[1];
	return Do(F_html, {Tpl(274), Get(c_, A.label_), Get(c_, A.mod_), Call(P0->V[11], {(Add(FVal(LenN(P0->V[7])), j_))}), Do(F_icon, {Get(c_, A.icon_)}), Get(c_, A.label_), (T1 = Get(c_, A.key_), Truthy(T1) ? Do(F_html, {Tpl(275), Get(c_, A.key_)}) : T1)});
}

/* line 4139 */
static FVal F_fn_884(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& x_ = C[0];
	const FVal& j_ = C[1];
	FVal i_ = Send(Send(Get(x_, A.text_), A.toLowerCase_, {}), A.indexOf_, {P0->V[4]});
	return Do(F_html, {Tpl(277), (Add((Add(Get(x_, A.k_), Get(Get(x_, A.r_), A.id_))), Get(x_, A.path_))), Get(GetAt(P->KINDS_, Get(x_, A.k_)), A.mod_), Call(P0->V[11], {(Add(FVal((LenN(P0->V[7]) + LenN(P0->V[8]))), j_))}), Do(F_icon, {Get(GetAt(P->KINDS_, Get(x_, A.k_)), A.icon_)}), (T1 = Get(x_, A.text_), Send(T1, A.slice_, {FVal(JsMax({0., (Num(i_) - 30.)})), i_})), Send(Get(x_, A.text_), A.slice_, {i_, (Add(i_, FVal(LenN(P0->V[4]))))}), Send(Get(x_, A.text_), A.slice_, {(Add(i_, FVal(LenN(P0->V[4])))), (Add(i_, FVal(90.)))}), Get(Get(x_, A.r_), A.title_), Do(F_pathLabel, {Get(x_, A.r_), Get(x_, A.path_)})});
}

/* Palette, line 4128 */
FVal F_Palette(const FCall& C)
{
	FEnvPtr E2471 = NewEnv(nullptr, 12);
	const FVal Q1 = Do(F_useState, {Get(Get(P->S_, A.palette_), A.q_)});
	const FVal Q2 = AsList(Q1);
	FVal q_ = ItemAt(Q2, 0);
	E2471->V[0] = ItemAt(Q2, 1);
	const FVal Q3 = Do(F_useState, {FVal(0.)});
	const FVal Q4 = AsList(Q3);
	E2471->V[1] = ItemAt(Q4, 0);
	E2471->V[2] = ItemAt(Q4, 1);
	E2471->V[3] = Do(F_useRef, {Null});
	FVal n_ = Send(Send(q_, A.trim_, {}), A.toLowerCase_, {});
	FVal only_ = Send(n_, A.startsWith_, {V(K[19])});
	E2471->V[4] = (Truthy(only_) ? Send(Send(n_, A.slice_, {FVal(1.)}), A.trim_, {}) : n_);
	E2471->V[5] = Fn(F_close_2, E2471);
	E2471->V[6] = Fn(F_score_1, E2471);
	E2471->V[7] = (Truthy(only_) ? NewArr() : Send(Send(Send(Send(Send(Keys(P->KINDS_), A.filter_, {Fn(F_fn_864, E2471)}), A.flatMap_, {Fn(F_fn_865, E2471)}), A.filter_, {Fn(F_fn_867, E2471)}), A.sort_, {Fn(F_fn_868, E2471)}), A.slice_, {FVal(0.), FVal((Truthy(E2471->V[4]) ? 12. : 6.))}));
	E2471->V[8] = Send(Send(Do(F_commands, {}), A.filter_, {Fn(F_fn_869, E2471)}), A.slice_, {FVal(0.), FVal((Truthy(E2471->V[4]) ? 8. : (Truthy(only_) ? 40. : 7.)))});
	FVal text_ = ((!Truthy(only_) && (LenN(E2471->V[4]) > 2.)) ? Do(F_deepHits, {E2471->V[4]}) : NewArr());
	E2471->V[9] = FArrB().Spread(Send(E2471->V[7], A.map_, {Fn(F_fn_870, E2471)})).Spread(Send(E2471->V[8], A.map_, {Fn(F_fn_872, E2471)})).Spread(Send(text_, A.map_, {Fn(F_fn_873, E2471)})).End();
	E2471->V[10] = Fn(F_run_5, E2471);
	Do(F_useEffect, {Fn(F_fn_875, E2471), Arr({E2471->V[1]})});
	E2471->V[11] = Fn(F_hit_1, E2471);
	return Do(F_html, {Tpl(270), Fn(F_fn_876, E2471), Fn(F_fn_877, E2471), Do(F_icon, {V(A.search_)}), q_, Fn(F_fn_878, E2471), Fn(F_fn_880, E2471), Fn(F_fn_881, E2471), (Truthy(LenN(E2471->V[7])) ? Do(F_html, {Tpl(271), (Truthy(E2471->V[4]) ? V(A.Records_) : V(K[2545]))}) : Null), Send(E2471->V[7], A.map_, {Fn(F_fn_882, E2471)}), (Truthy(LenN(E2471->V[8])) ? Do(F_html, {Tpl(273)}) : Null), Send(E2471->V[8], A.map_, {Fn(F_fn_883, E2471)}), (Truthy(LenN(text_)) ? Do(F_html, {Tpl(276)}) : Null), Send(text_, A.map_, {Fn(F_fn_884, E2471)}), (!Truthy(LenN(E2471->V[9])) ? Do(F_html, {Tpl(278), q_}) : FVal(false))});
}

/* pathLabel, line 4143 */
FVal F_pathLabel(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7;
	const FVal& r_ = C[0];
	const FVal& path_ = C[1];
	FVal at_ = r_;
	FVal out_ = NewArr();
	for (FIter Q1(Send(ToText(path_), A.split_, {V(K[27])})); Q1.Next();)
	{
		FVal p_ = Q1.Value;
		FVal next_ = (T1 = at_, IsNil(T1) ? FVal() : GetAt(T1, p_));
		if (Truthy(Send(Rx(47), A.test_, {p_})))
		{
			FVal n_ = (Truthy(Do(F_isObj, {next_})) ? (T6 = (T4 = (T2 = Get(next_, A.title_), Truthy(T2) ? T2 : (T3 = Get(next_, A.id_), Truthy(T3) ? Do(F_words, {Get(next_, A.id_)}) : T3)), Truthy(T4) ? T4 : (T5 = Get(next_, A.attribute_), Truthy(T5) ? Do(F_words, {Get(next_, A.attribute_)}) : T5)), Truthy(T6) ? T6 : (T7 = Get(next_, A.effect_), Truthy(T7) ? Do(F_words, {Get(next_, A.effect_)}) : T7)) : Null);
			Send(out_, A.push_, {(Truthy(n_) ? n_ : (Add(V(K[11]), FVal((Num(p_) + 1.)))))});
		}
		else
		{
			if ((((Truthy(Do(F_isObj, {at_})) && Truthy(Do(F_isObj, {next_}))) && Truthy(Get(next_, A.title_))) && (Same(at_, Get(r_, A.nodes_)))))
			{
				Send(out_, A.push_, {Get(next_, A.title_)});
			}
			else
			{
				Send(out_, A.push_, {Do(F_words, {p_})});
			}
		}
		(at_ = next_);
	}
	return Send(out_, A.join_, {V(K[1588])});
}

/* openPalette, line 4116 */
FVal F_openPalette(const FCall& C)
{
	const FVal& q_ = C[0];
	Do(F_closePops, {});
	Put(P->S_, A.palette_, Obj({{A.q_, (Truthy(q_) ? q_ : V(K[5]))}}));
	Do(F_redrawAll, {});
	return FVal();
}

/* close, line 4151 */
static FVal F_close_3(const FCall& C)
{
	Put(P->S_, A.sheet_, Null);
	Do(F_redrawAll, {});
	return FVal();
}

/* line 4152 */
static FVal F_fn_885(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if ((Same(Get(e_, A.target_), Get(e_, A.currentTarget_))))
	{
		Call(P0->V[0], {});
	}
	return FVal();
}

/* Sheet, line 4150 */
FVal F_Sheet(const FCall& C)
{
	FEnvPtr E2508 = NewEnv(nullptr, 1);
	FVal s_ = Get(P->S_, A.sheet_);
	E2508->V[0] = Fn(F_close_3, E2508);
	FVal B_ = GetAt(P->SHEETS_, Get(s_, A.type_));
	return Do(F_html, {Tpl(279), Fn(F_fn_885, E2508), B_, s_, E2508->V[0]});
}

/* line 4189 */
static FVal F_fn_887(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return ((!Truthy(Get(GetAt(P->KINDS_, Get(c_, A.kind_)), A.hidden_)) || Is(Get(c_, A.kind_), A.loc_)) ? FVal(true) : P0->V[3]);
}

/* line 4189 */
static FVal F_fn_886(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	return (T1 = Get(P0->V[0], A.collisions_), Truthy(T1) ? T1 : Send(Do(F_changes, {(Truthy(P0->V[3]) ? Get(P->S_, A.base_) : Get(P->S_, A.db_)), P0->V[2]}), A.filter_, {Fn(F_fn_887, P0)}));
}

/* line 4189 */
static FVal F_fn_889(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& c_ = C[0];
	FVal mine_ = Do(F_rec, {Get(c_, A.kind_), Get(c_, A.id_)});
	FVal clash_ = (T1 = (Truthy(P0->V[3]) ? FVal(!Truthy(Do(F_sameRows, {Get(c_, A.kind_), mine_, Get(c_, A.from_)}))) : P0->V[3]), Truthy(T1) ? FVal(!Truthy(Do(F_sameRows, {Get(c_, A.kind_), mine_, Get(c_, A.to_)}))) : T1);
	return Arr({(Add((Add(Get(c_, A.kind_), V(K[31]))), Get(c_, A.id_))), (Truthy(clash_) ? Null : P0->V[3])});
}

/* line 4189 */
static FVal F_fn_888(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return FromEntries(Send(P0->V[4], A.map_, {Fn(F_fn_889, P0)}));
}

/* line 4189 */
static FVal F_fn_890(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return FVal(IsNull(GetAt(P0->V[5], (Add((Add(Get(c_, A.kind_), V(K[31]))), Get(c_, A.id_))))));
}

/* line 4189 */
static FVal F_fn_891(const FCall& C)
{
	const FVal& v_ = C[0];
	return FVal((Same(v_, FVal(true))));
}

/* merge, line 4190 */
static FVal F_merge_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	const FVal& w_ = C[0];
	for (FIter Q1(P0->V[4]); Q1.Next();)
	{
		FVal c_ = Q1.Value;
		{
			if (Truthy(GetAt(P0->V[5], (Add((Add(Get(c_, A.kind_), V(K[31]))), Get(c_, A.id_))))))
			{
				if (!Truthy(Get(c_, A.to_)))
				{
					if (Truthy((T1 = GetAt(Get(w_, A.db_), Get(c_, A.kind_)), IsNil(T1) ? FVal() : GetAt(T1, Get(c_, A.id_)))))
					{
						Send(w_, A.drop_, {Get(c_, A.kind_), Get(c_, A.id_)});
					}
				}
				else
				{
					if (Truthy((T2 = GetAt(Get(w_, A.db_), Get(c_, A.kind_)), IsNil(T2) ? FVal() : GetAt(T2, Get(c_, A.id_)))))
					{
						Send(w_, A.rec_, {Get(c_, A.kind_), Get(c_, A.id_)});
						(T3 = GetAt(Get(w_, A.db_), Get(c_, A.kind_)), T4 = Get(c_, A.id_), Put(T3, T4, Do(F_clone, {Get(c_, A.to_)})));
					}
					else
					{
						Send(w_, A.add_, {Get(c_, A.kind_), Do(F_clone, {Get(c_, A.to_)})});
					}
				}
			}
		}
	}
	return FVal();
}

/* done, line 4191 */
static FVal F_done_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	if (Truthy(Get(P0->V[0], A.collisions_)))
	{
		try
		{
			Await(Do(F_acceptProfile, {Obj({{A.disk_, Get(P0->V[0], A.disk_)}, {A.take_, P0->V[5]}})}));
		}
		catch (const FThrow& Q1)
		{
			FVal e_ = Q1.Value;
			{
				Do(F_toast, {(Add(V(K[2563]), Get(e_, A.message_))), V(A.bad_)});
			}
		}
		return FVal();
	}
	if (((Truthy(P0->V[7]) && !Truthy(Do(F_edit, {(Truthy(P0->V[3]) ? V(K[2564]) : (Add((Add((Add(V(K[2565]), Do(F_plural, {P0->V[7], V(A.record_)}))), V(K[2566]))), Get(P0->V[0], A.name_)))), P0->V[8]}))) && !Truthy(P0->V[3])))
	{
		return FVal();
	}
	Call(P0->V[1], {});
	if (Truthy(P0->V[3]))
	{
		Await(Do(F_rebase, {Get(P0->V[0], A.disk_), Get(P->S_, A.db_)}));
		Await(Do(F_saveFile, {}));
	}
	else
	{
		Do(F_toast, {(Add(Do(F_plural, {P0->V[7], V(A.record_)}), V(K[2567])))});
	}
	return FVal();
}

/* line 4198 */
static FVal F_fn_893(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return Arr({(Add((Add(Get(c_, A.kind_), V(K[31]))), Get(c_, A.id_))), FVal((Lt(P0->V[7], LenN(P0->V[4]))))});
}

/* line 4198 */
static FVal F_fn_892(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[6], {FromEntries(Send(P0->V[4], A.map_, {Fn(F_fn_893, P0)}))});
}

/* line 4198 */
static FVal F_fn_894(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[1], {});
	Await(Do(F_rebase, {Get(P0->V[0], A.disk_), Null}));
	Do(F_toast, {V(K[2587])});
	return FVal();
}

/* line 4199 */
static FVal F_fn_896(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& f_ = C[0];
	FVal mine_ = (Truthy(P1->V[3]) ? Do(F_getAt, {Do(F_rec, {Get(P0->V[0], A.kind_), Get(P0->V[0], A.id_)}), Get(f_, A.path_)}) : FVal());
	FVal both_ = (T1 = (Truthy(P1->V[3]) ? FVal(!Truthy(Do(F_same, {mine_, Get(f_, A.from_)}))) : P1->V[3]), Truthy(T1) ? FVal(!Truthy(Do(F_same, {mine_, Get(f_, A.to_)}))) : T1);
	return Do(F_html, {Tpl(288), Get(f_, A.path_), Do(F_pathLabel, {Get(P0->V[0], A.to_), Get(f_, A.path_)}), Do(F_showVal, {Get(f_, A.from_)}), Do(F_showVal, {Get(f_, A.to_)}), (Truthy(both_) ? Do(F_html, {Tpl(289), Do(F_showVal, {mine_})}) : both_)});
}

/* line 4199 */
static FVal F_fn_897(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return Call(P1->V[6], {FObjB().Spread(P1->V[5]).SetAt(P0->V[1], v_).End()});
}

/* line 4199 */
static FVal F_fn_895(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2579 = NewEnv(P0, 2);
	E2579->V[0] = C[0];
	E2579->V[1] = (Add((Add(Get(E2579->V[0], A.kind_), V(K[31]))), Get(E2579->V[0], A.id_)));
	FVal r_ = (T1 = Get(E2579->V[0], A.to_), Truthy(T1) ? T1 : Get(E2579->V[0], A.from_));
	return Do(F_html, {Tpl(286), E2579->V[1], Get(GetAt(P->KINDS_, Get(E2579->V[0], A.kind_)), A.mod_), P->RecArt_, Get(E2579->V[0], A.kind_), r_, FVal(22.), Get(r_, A.title_), (Is(Get(E2579->V[0], A.op_), A.edited_) ? Do(F_html, {Tpl(287), Send(Send(Get(E2579->V[0], A.fields_), A.slice_, {FVal(0.), FVal(4.)}), A.map_, {Fn(F_fn_896, E2579)}), ((LenN(Get(E2579->V[0], A.fields_)) > 4.) ? Do(F_html, {Tpl(290), FVal((LenN(Get(E2579->V[0], A.fields_)) - 4.))}) : FVal(false))}) : Do(F_html, {Tpl(291), (Is(Get(E2579->V[0], A.op_), A.added_) ? V(A.ok_) : V(A.bad_)), (Truthy(P0->V[3]) ? Get(E2579->V[0], A.op_) : (Is(Get(E2579->V[0], A.op_), A.added_) ? V(K[2608]) : V(K[2609])))})), P->Seg_, GetAt(P0->V[5], E2579->V[1]), Fn(F_fn_897, E2579), Arr({Arr({FVal(true), (Truthy(P0->V[3]) ? V(A.Theirs_) : V(K[2610]))}), Arr({FVal(false), (Truthy(P0->V[3]) ? V(A.Mine_) : V(K[2611]))})})});
}

/* ImportSheet, line 4188 */
FVal F_ImportSheet(const FCall& C)
{
	FVal T1;
	FEnvPtr E2558 = NewEnv(nullptr, 9);
	const FVal Q1 = C[0];
	E2558->V[0] = Get(Q1, A.s_);
	E2558->V[1] = Get(Q1, A.close_);
	E2558->V[2] = Get(Get(E2558->V[0], A.pack_), A.data_);
	E2558->V[3] = FVal(!!Truthy(Get(E2558->V[0], A.disk_)));
	E2558->V[4] = Do(F_useMemo, {Fn(F_fn_886, E2558), Arr({Get(E2558->V[0], A.pack_)})});
	const FVal Q2 = Do(F_useState, {Fn(F_fn_888, E2558)});
	const FVal Q3 = AsList(Q2);
	E2558->V[5] = ItemAt(Q3, 0);
	E2558->V[6] = ItemAt(Q3, 1);
	double open_ = LenN(Send(E2558->V[4], A.filter_, {Fn(F_fn_890, E2558)}));
	E2558->V[7] = FVal(LenN(Send(Values(E2558->V[5]), A.filter_, {Fn(F_fn_891, E2558)})));
	E2558->V[8] = Fn(F_merge_1, E2558);
	FVal done_ = Fn(F_done_1, E2558);
	return Do(F_html, {Tpl(280), P->SheetFrame_, (Truthy(Get(E2558->V[0], A.collisions_)) ? V(K[2572]) : (Truthy(E2558->V[3]) ? Cat({Get(E2558->V[0], A.name_), V(K[2573])}) : Cat({V(K[2574]), Get(E2558->V[0], A.name_)}))), E2558->V[1], (Truthy(Get(E2558->V[0], A.collisions_)) ? V(K[2575]) : (Truthy(E2558->V[3]) ? V(K[2576]) : (Truthy(LenN(E2558->V[4])) ? Cat({Do(F_plural, {FVal(LenN(E2558->V[4])), V(A.record_)}), V(K[2577]), ((LenN(E2558->V[4]) == 1.) ? V(A.s_) : V(K[5])), V(K[2578])}) : V(K[5])))), ((!Truthy(E2558->V[3]) && Truthy(LenN(E2558->V[4]))) ? Do(F_html, {Tpl(281), Fn(F_fn_892, E2558), ((Lt(E2558->V[7], LenN(E2558->V[4]))) ? V(K[2580]) : V(K[2581]))}) : Null), Do(F_html, {Tpl(282), FVal((!!Truthy(open_) || (!Truthy(E2558->V[3]) && !Truthy(E2558->V[7])))), done_, (Truthy(Get(E2558->V[0], A.collisions_)) ? V(K[2583]) : (Truthy(E2558->V[3]) ? V(K[2584]) : (Add(V(K[2565]), Do(F_plural, {E2558->V[7], V(A.record_)}))))), (T1 = (Truthy(E2558->V[3]) ? FVal(!Truthy(Get(E2558->V[0], A.collisions_))) : E2558->V[3]), Truthy(T1) ? Do(F_html, {Tpl(283), Fn(F_fn_894, E2558)}) : T1), (Truthy(open_) ? Do(F_html, {Tpl(284), Do(F_plural, {FVal(open_), V(A.record_)})}) : Null)}), (Truthy(LenN(E2558->V[4])) ? Do(F_html, {Tpl(285), (Truthy(E2558->V[3]) ? V(K[2593]) : V(K[2594])), Send(E2558->V[4], A.map_, {Fn(F_fn_895, E2558)})}) : Do(F_html, {Tpl(292)})), P->SheetFrame_});
}

/* line 4207 */
static FVal F_fn_898(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setLoc, {P0->V[0], P0->V[1], v_});
}

/* line 4207 */
static FVal F_fn_899(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setLoc, {P0->V[0], P0->V[1], Get(P0->V[2], A.to_)});
}

/* LocCell, line 4205 */
FVal F_LocCell(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E2594 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E2594->V[0] = Get(Q1, A.lang_);
	E2594->V[1] = Get(Q1, A.x_);
	E2594->V[2] = (T1 = Do(F_rec, {V(A.loc_), E2594->V[0]}), IsNil(T1) ? FVal() : GetAt(Get(T1, A.texts_), Get(E2594->V[1], A.key_)));
	FVal st_ = Do(F_locState, {E2594->V[0], E2594->V[1]});
	return Do(F_html, {Tpl(293), Cat({V(K[2617]), GetAt(Obj({{A.ok_, V(K[2618])}, {A.stale_, V(K[2619])}, {A.broken_, V(K[2620])}, {A.missing_, V(K[2621])}}), st_)}), GetAt(Obj({{A.ok_, V(K[2622])}, {A.stale_, (Add(V(K[2623]), (T2 = E2594->V[2], IsNil(T2) ? FVal() : Get(T2, A.from_))))}, {A.broken_, V(K[2624])}, {A.missing_, V(K[2625])}}), st_), P->Text_, (T4 = (T3 = E2594->V[2], IsNil(T3) ? FVal() : Get(T3, A.to_)), Truthy(T4) ? T4 : V(K[5])), Get(Do(F_rec, {V(A.loc_), E2594->V[0]}), A.title_), Fn(F_fn_898, E2594), (Is(st_, A.stale_) ? Do(F_html, {Tpl(294), Fn(F_fn_899, E2594), Do(F_icon, {V(A.check_)})}) : FVal(false))});
}

/* line 4210 */
static FVal F_fn_901(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& l_ = C[0];
	FVal st_ = Do(F_locState, {Get(l_, A.id_), P0->V[0]});
	return FVal((Is(P1->V[1], A.stale_) ? (Is(st_, A.stale_) || Is(st_, A.broken_)) : !Is(st_, A.ok_)));
}

/* line 4210 */
static FVal F_fn_900(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2598 = NewEnv(P0, 1);
	E2598->V[0] = C[0];
	return (T1 = (!Truthy(P0->V[4]) ? FVal(true) : Send(Send((Add((Add(Get(E2598->V[0], A.text_), V(K[6]))), Get(E2598->V[0], A.key_))), A.toLowerCase_, {}), A.includes_, {P0->V[4]})), Truthy(T1) ? (Is(P0->V[1], A.all_) ? FVal(true) : Send(P0->V[2], A.some_, {Fn(F_fn_901, E2598)})) : T1);
}

/* line 4211 */
static FVal F_fn_903(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal(Is(Do(F_locState, {Get(P0->V[0], A.id_), x_}), A.ok_));
}

/* line 4211 */
static FVal F_fn_902(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2600 = NewEnv(P0, 1);
	E2600->V[0] = C[0];
	return Cat({Get(E2600->V[0], A.title_), V(K[6]), Do(F_pct, {FVal((LenN(Send(P0->V[3], A.filter_, {Fn(F_fn_903, E2600)})) / Num((T1 = FVal(LenN(P0->V[3])), Truthy(T1) ? T1 : FVal(1.))))), FVal(0.)})});
}

/* line 4211 */
static FVal F_fn_904(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Call(P0->V[0], {Get(Get(e_, A.target_), A.value_)});
}

/* line 4211 */
static FVal F_fn_905(const FCall& C)
{
	const FVal& l_ = C[0];
	return Do(F_html, {Tpl(297), Get(l_, A.id_), Get(l_, A.title_)});
}

/* line 4211 */
static FVal F_fn_907(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	(T1 = GetAt(P->STUDIO_, Get(GetAt(P->KINDS_, Get(P0->V[0], A.k_)), A.mod_)), IsNil(T1) ? FVal() : (!CanSend(T1, A.reveal_) ? FVal() : Send(T1, A.reveal_, {Obj({{A.kind_, Get(P0->V[0], A.k_)}, {A.id_, Get(P0->V[0], A.id_)}, {A.path_, Get(P0->V[0], A.path_)}})})));
	Do(F_go, {Get(P0->V[0], A.k_), Get(P0->V[0], A.id_), Get(P0->V[0], A.path_)});
	return FVal();
}

/* line 4211 */
static FVal F_fn_908(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return Do(F_html, {Tpl(299), Get(l_, A.id_), P->LocCell_, Get(l_, A.id_), P0->V[0]});
}

/* line 4211 */
static FVal F_fn_906(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2604 = NewEnv(P0, 1);
	E2604->V[0] = C[0];
	return Do(F_html, {Tpl(298), Get(E2604->V[0], A.key_), Get(GetAt(P->KINDS_, Get(E2604->V[0], A.k_)), A.mod_), Fn(F_fn_907, E2604), Do(F_icon, {Get(GetAt(P->KINDS_, Get(E2604->V[0], A.k_)), A.icon_), V(A.s_)}), Get(E2604->V[0], A.text_), Send(P0->V[2], A.map_, {Fn(F_fn_908, E2604)})});
}

/* LanguagesSheet, line 4209 */
FVal F_LanguagesSheet(const FCall& C)
{
	FVal T1;
	FEnvPtr E2597 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	FVal s_ = Get(Q1, A.s_);
	FVal close_ = Get(Q1, A.close_);
	const FVal Q2 = Do(F_useState, {(T1 = Get(s_, A.q_), Truthy(T1) ? T1 : V(K[5]))});
	const FVal Q3 = AsList(Q2);
	FVal q_ = ItemAt(Q3, 0);
	E2597->V[0] = ItemAt(Q3, 1);
	const FVal Q4 = Do(F_useState, {(Truthy(Get(s_, A.q_)) ? V(A.all_) : V(A.open_))});
	const FVal Q5 = AsList(Q4);
	E2597->V[1] = ItemAt(Q5, 0);
	FVal setF_ = ItemAt(Q5, 1);
	E2597->V[2] = Do(F_all, {V(A.loc_)});
	E2597->V[3] = Do(F_allTexts, {});
	E2597->V[4] = Send(Send(q_, A.trim_, {}), A.toLowerCase_, {});
	FVal list_ = Send(Send(E2597->V[3], A.filter_, {Fn(F_fn_900, E2597)}), A.slice_, {FVal(0.), FVal(220.)});
	return Do(F_html, {Tpl(295), P->SheetFrame_, close_, Send(Send(E2597->V[2], A.map_, {Fn(F_fn_902, E2597)}), A.join_, {V(K[1588])}), Do(F_html, {Tpl(296), P->Seg_, E2597->V[1], setF_, Arr({Arr({V(A.open_), V(K[2633])}), Arr({V(A.stale_), V(K[2634])}), Arr({V(A.all_), V(A.All_)})}), Do(F_icon, {V(A.search_), V(A.s_)}), q_, Fn(F_fn_904, E2597)}), Send(E2597->V[2], A.map_, {Fn(F_fn_905, E2597)}), Send(list_, A.map_, {Fn(F_fn_906, E2597)}), (!Truthy(LenN(list_)) ? Do(F_html, {Tpl(300)}) : FVal(false)), P->SheetFrame_});
}

/* SheetFrame, line 4154 */
FVal F_SheetFrame(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal t_ = Get(Q1, A.title_);
	FVal sub_ = Get(Q1, A.sub_);
	FVal close_ = Get(Q1, A.close_);
	FVal children_ = Get(Q1, A.children_);
	FVal foot_ = Get(Q1, A.foot_);
	FVal small_ = Get(Q1, A.small_);
	FVal tall_ = Get(Q1, A.tall_);
	FVal tools_ = Get(Q1, A.tools_);
	return Do(F_html, {Tpl(301), Do(F_cx, {V(A.sheet_), (Truthy(small_) ? V(A.small_) : small_), (Truthy(tall_) ? V(A.tall_) : tall_)}), t_, t_, (Truthy(sub_) ? Do(F_html, {Tpl(302), sub_}) : sub_), tools_, close_, Do(F_icon, {V(A.x_)}), children_, (Truthy(foot_) ? Do(F_html, {Tpl(303), foot_}) : foot_)});
}

/* showVal, line 4155 */
FVal F_showVal(const FCall& C)
{
	const FVal& v_ = C[0];
	return ((IsUndef(v_) || IsNull(v_)) ? Do(F_html, {Tpl(304)}) : (IsType(v_, A.object_) ? JsonText(v_) : (IsType(v_, A.boolean_) ? (Truthy(v_) ? V(A.yes_) : V(A.no_)) : (IsType(v_, A.number_) ? Do(F_fmt, {v_, FVal(6.)}) : (Is(v_, K[5]) ? Do(F_html, {Tpl(305)}) : v_)))));
}

/* line 4158 */
static FVal F_fn_909(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same((Add((Add(Get(x_, A.kind_), V(K[31]))), Get(x_, A.id_))), P0->V[1])));
}

/* line 4159 */
static FVal F_fn_910(const FCall& C)
{
	const FVal& t_ = C[0];
	return Send(Rx(50), A.test_, {t_});
}

/* line 4159 */
static FVal F_fn_911(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[0], {});
	Do(F_saveFile, {});
	return FVal();
}

/* line 4159 */
static FVal F_fn_912(const FCall& C)
{
	return Do(N_download, {(Add(Send(Get(P->D_, A.name_), A.replace_, {Rx(51), V(K[5])}), V(K[2664]))), (Add((Add(V(K[2665]), Do(F_patchText, {}))), V(K[2666]))), V(K[2667])});
}

/* line 4160 */
static FVal F_fn_913(const FCall& C)
{
	const FVal& t_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(311), i_, Do(F_sqlPaint, {t_})});
}

/* line 4160 */
static FVal F_fn_915(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[2], {(Add((Add(Get(P0->V[0], A.kind_), V(K[31]))), Get(P0->V[0], A.id_)))});
}

/* line 4160 */
static FVal F_fn_914(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E2519 = NewEnv(P0, 1);
	E2519->V[0] = C[0];
	return Do(F_html, {Tpl(313), (Add(Get(E2519->V[0], A.kind_), Get(E2519->V[0], A.id_))), Get(GetAt(P->KINDS_, Get(E2519->V[0], A.kind_)), A.mod_), ToText(FVal((Same(E2519->V[0], P0->V[3])))), Fn(F_fn_915, E2519), P->RecArt_, Get(E2519->V[0], A.kind_), (T1 = Get(E2519->V[0], A.to_), Truthy(T1) ? T1 : Get(E2519->V[0], A.from_)), FVal(24.), Get((T2 = Get(E2519->V[0], A.to_), Truthy(T2) ? T2 : Get(E2519->V[0], A.from_)), A.title_), Do(F_title, {Get(GetAt(P->KINDS_, Get(E2519->V[0], A.kind_)), A.one_)}), (Is(Get(E2519->V[0], A.op_), A.edited_) ? Do(F_plural, {FVal(LenN(Get(E2519->V[0], A.fields_))), V(A.field_)}) : Get(E2519->V[0], A.op_)), (Is(Get(E2519->V[0], A.op_), A.added_) ? V(A.ok_) : (Is(Get(E2519->V[0], A.op_), A.removed_) ? V(A.bad_) : V(A.gold_))), Do(F_icon, {(Is(Get(E2519->V[0], A.op_), A.added_) ? V(A.plus_) : (Is(Get(E2519->V[0], A.op_), A.removed_) ? V(A.minus_) : V(A.pen_))), V(A.s_)})});
}

/* line 4161 */
static FVal F_fn_917(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& w_ = C[0];
	if (Is(Get(P0->V[3], A.op_), A.added_))
	{
		Send(w_, A.drop_, {Get(P0->V[3], A.kind_), Get(P0->V[3], A.id_)});
	}
	else
	{
		if (Is(Get(P0->V[3], A.op_), A.removed_))
		{
			Send(w_, A.add_, {Get(P0->V[3], A.kind_), Do(F_clone, {Get(P0->V[3], A.from_)})});
		}
		else
		{
			Send(w_, A.rec_, {Get(P0->V[3], A.kind_), Get(P0->V[3], A.id_)});
			(T1 = GetAt(Get(w_, A.db_), Get(P0->V[3], A.kind_)), T2 = Get(P0->V[3], A.id_), Put(T1, T2, Do(F_clone, {Get(P0->V[3], A.from_)})));
		}
	}
	return FVal();
}

/* line 4161 */
static FVal F_fn_916(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	return Do(F_edit, {(Add((Is(Get(P0->V[3], A.op_), A.added_) ? V(K[2683]) : V(K[2408])), Get((T1 = Get(P0->V[3], A.to_), Truthy(T1) ? T1 : Get(P0->V[3], A.from_)), A.title_))), Fn(F_fn_917, P0)});
}

/* line 4161 */
static FVal F_fn_918(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {Get(P0->V[3], A.kind_), Get(P0->V[3], A.id_)});
}

/* line 4162 */
static FVal F_fn_919(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& f_ = C[0];
	return Do(F_html, {Tpl(317), Get(f_, A.path_), Do(F_pathLabel, {Get(P0->V[3], A.to_), Get(f_, A.path_)}), Do(F_showVal, {Get(f_, A.from_)}), Do(F_showVal, {Get(f_, A.to_)})});
}

/* review, line 4157 */
static FVal F_review_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E2513 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	FVal s_ = Get(Q1, A.s_);
	E2513->V[0] = Get(Q1, A.close_);
	FVal list_ = Do(F_changes, {});
	const FVal Q2 = Do(F_useState, {(T1 = Get(s_, A.at_), Truthy(T1) ? T1 : (Truthy(GetAt(list_, 0.)) ? (Add((Add(Get(GetAt(list_, 0.), A.kind_), V(K[31]))), Get(GetAt(list_, 0.), A.id_))) : Null))});
	const FVal Q3 = AsList(Q2);
	E2513->V[1] = ItemAt(Q3, 0);
	E2513->V[2] = ItemAt(Q3, 1);
	const FVal Q4 = Do(F_useState, {FVal(false)});
	const FVal Q5 = AsList(Q4);
	FVal sql_ = ItemAt(Q5, 0);
	FVal setSql_ = ItemAt(Q5, 1);
	E2513->V[3] = (T2 = Send(list_, A.find_, {Fn(F_fn_909, E2513)}), Truthy(T2) ? T2 : GetAt(list_, 0.));
	double any_ = (LenN(list_) + LenN(Get(P->D_, A.added_)));
	FVal hid_ = (Truthy(E2513->V[3]) ? Get(GetAt(P->KINDS_, Get(E2513->V[3], A.kind_)), A.hidden_) : E2513->V[3]);
	return Do(F_html, {Tpl(306), P->SheetFrame_, (Truthy(any_) ? Cat({Do(F_plural, {FVal(LenN(list_)), V(A.record_)}), V(K[2577]), ((LenN(list_) == 1.) ? V(A.s_) : V(K[5])), V(K[2566]), Get(P->D_, A.name_), V(K[10]), (Truthy(LenN(Get(P->D_, A.added_))) ? Cat({V(K[6]), Do(F_plural, {FVal(LenN(Send(Get(P->D_, A.added_), A.filter_, {Fn(F_fn_910, E2513)}))), V(A.table_)}), V(K[2656])}) : V(K[5]))}) : Cat({V(K[2657]), Get(P->D_, A.name_), V(K[10])})), E2513->V[0], (Truthy(any_) ? Do(F_html, {Tpl(307), P->Seg_, sql_, setSql_, Arr({Arr({FVal(false), V(A.Fields_)}), Arr({FVal(true), V(A.SQL_)})})}) : Null), Do(F_html, {Tpl(308), FVal(!Truthy(any_)), Fn(F_fn_911, E2513), Do(F_icon, {V(A.save_)}), (Truthy(Get(P->D_, A.handle_)) ? (Add(V(K[2662]), Get(P->D_, A.name_))) : V(K[2663])), FVal(!Truthy(any_)), Fn(F_fn_912, E2513), Do(F_icon, {V(A.down2_)}), FVal(!Truthy(any_)), P->discardAll_, Do(F_icon, {V(A.undo_)}), (Truthy(Get(Get(P->D_, A.refused_), A.size_)) ? V(A.bad_) : V(A.dim_)), (Truthy(Get(Get(P->D_, A.refused_), A.size_)) ? Cat({Do(F_plural, {Get(Get(P->D_, A.refused_), A.size_), V(A.record_)}), V(K[2668]), ((Same(Get(Get(P->D_, A.refused_), A.size_), FVal(1.))) ? V(K[2669]) : V(K[2670])), V(K[2671])}) : (Truthy(any_) ? Do(F_plural, {FVal((LenN(Do(F_patchStatements, {})) + LenN(Get(P->D_, A.added_)))), V(A.statement_)}) : V(K[5])))}), (!Truthy(any_) ? Do(F_html, {Tpl(309)}) : ((Truthy(sql_) || !Truthy(E2513->V[3])) ? Do(F_html, {Tpl(310), Send(Send(Do(F_patchText, {}), A.split_, {V(K[1208])}), A.map_, {Fn(F_fn_913, E2513)})}) : Do(F_html, {Tpl(312), Send(list_, A.map_, {Fn(F_fn_914, E2513)}), Get(GetAt(P->KINDS_, Get(E2513->V[3], A.kind_)), A.mod_), Get((T3 = Get(E2513->V[3], A.to_), Truthy(T3) ? T3 : Get(E2513->V[3], A.from_)), A.title_), Get(GetAt(P->KINDS_, Get(E2513->V[3], A.kind_)), A.one_), Fn(F_fn_916, E2513), Do(F_icon, {V(A.undo_)}), (Is(Get(E2513->V[3], A.op_), A.added_) ? V(K[2684]) : V(K[2685])), (T5 = (T4 = Get(E2513->V[3], A.to_), Truthy(T4) ? FVal(!Truthy(hid_)) : T4), Truthy(T5) ? Do(F_html, {Tpl(314), Fn(F_fn_918, E2513), Do(F_icon, {V(A.open_)})}) : T5), (!Is(Get(E2513->V[3], A.op_), A.edited_) ? Do(F_html, {Tpl(315), (Is(Get(E2513->V[3], A.op_), A.added_) ? V(A.ok_) : V(A.bad_)), Get(GetAt(P->KINDS_, Get(E2513->V[3], A.kind_)), A.one_), Get(E2513->V[3], A.op_)}) : Do(F_html, {Tpl(316), Send(Get(E2513->V[3], A.fields_), A.map_, {Fn(F_fn_919, E2513)})}))}))), P->SheetFrame_});
}

/* line 4165 */
static FVal F_fn_920(const FCall& C)
{
	const FVal& x_ = C[0];
	return Do(F_rec, {Get(x_, A.kind_), Get(x_, A.id_)});
}

/* line 4165 */
static FVal F_fn_921(const FCall& C)
{
	const FVal& u_ = C[0];
	return (Add((Add(Get(Get(u_, A.from_), A.kind_), V(K[31]))), Get(Get(u_, A.from_), A.id_)));
}

/* line 4165 */
static FVal F_fn_922(const FCall& C)
{
	const FVal& x_ = C[0];
	return (Add((Add(Get(x_, A.kind_), V(K[31]))), Get(x_, A.id_)));
}

/* y, line 4166 */
static FVal F_y_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& i_ = C[0];
	const FVal& n_ = C[1];
	return FVal(((Num(P0->V[4]) / 2.) + ((Num(i_) - ((Num(n_) - 1.) / 2.)) * 38.)));
}

/* line 4167 */
static FVal F_fn_923(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(319), (Add(V(A.l_), k_)), Cat({V(K[2718]), Call(P0->V[5], {i_, FVal(LenN(P0->V[2]))}), V(K[2719]), Call(P0->V[5], {i_, FVal(LenN(P0->V[2]))}), V(K[2720]), FVal((Num(P0->V[4]) / 2.)), V(K[2721]), FVal((Num(P0->V[4]) / 2.))}), (Truthy(Get(P0->V[0], A.blocked_)) ? V(K[2620]) : V(K[370]))});
}

/* line 4167 */
static FVal F_fn_924(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(320), (Add(V(A.r_), k_)), Cat({V(K[2723]), FVal((Num(P0->V[4]) / 2.)), V(K[2724]), FVal((Num(P0->V[4]) / 2.)), V(K[2725]), Call(P0->V[5], {i_, FVal(LenN(P0->V[3]))}), V(K[2726]), Call(P0->V[5], {i_, FVal(LenN(P0->V[3]))})})});
}

/* line 4168 */
static FVal F_fn_927(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& u_ = C[0];
	return FVal((Same((Add((Add(Get(Get(u_, A.from_), A.kind_), V(K[31]))), Get(Get(u_, A.from_), A.id_))), P0->V[0])));
}

/* line 4168 */
static FVal F_fn_928(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& u_ = C[0];
	return Do(F_pathLabel, {Do(F_rec, {P0->V[1], P0->V[2]}), Get(u_, A.path_)});
}

/* line 4168 */
static FVal F_fn_926(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	FEnvPtr E2534 = NewEnv(P0, 3);
	E2534->V[0] = C[0];
	const FVal& i_ = C[1];
	const FVal Q1 = Send(E2534->V[0], A.split_, {V(K[31])});
	const FVal Q2 = AsList(Q1);
	E2534->V[1] = ItemAt(Q2, 0);
	E2534->V[2] = ItemAt(Q2, 1);
	FVal path_ = (Is(P0->V[1], K[2727]) ? Send(Send(P1->V[1], A.filter_, {Fn(F_fn_927, E2534)}), A.map_, {Fn(F_fn_928, E2534)}) : NewArr());
	return Do(F_html, {Tpl(321), (Add(P0->V[1], E2534->V[0])), Cat({V(K[2730]), P0->V[1], V(K[2731]), FVal((Num(Call(P1->V[5], {i_, FVal(LenN(P0->V[0]))})) - 13.)), V(A.px_)}), (T1 = Send(path_, A.join_, {V(K[4])}), Truthy(T1) ? T1 : FVal()), P->Ref_, E2534->V[1], E2534->V[2]});
}

/* line 4168 */
static FVal F_fn_925(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2533 = NewEnv(P0, 2);
	const FVal Q1 = AsList(C[0]);
	E2533->V[0] = ItemAt(Q1, 0);
	E2533->V[1] = ItemAt(Q1, 1);
	return Send(E2533->V[0], A.map_, {Fn(F_fn_926, E2533)});
}

/* uses, line 4164 */
static FVal F_uses_1(const FCall& C)
{
	FEnvPtr E2526 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E2526->V[0] = Get(Q1, A.s_);
	FVal close_ = Get(Q1, A.close_);
	FVal r_ = Do(F_rec, {Get(E2526->V[0], A.kind_), Get(E2526->V[0], A.id_)});
	E2526->V[1] = Do(F_usesOf, {Get(E2526->V[0], A.kind_), Get(E2526->V[0], A.id_)});
	FVal out_ = Send(Do(F_refsOf, {Get(E2526->V[0], A.kind_), r_}), A.filter_, {Fn(F_fn_920, E2526)});
	E2526->V[2] = Do(F_uniq, {Send(E2526->V[1], A.map_, {Fn(F_fn_921, E2526)})});
	E2526->V[3] = Do(F_uniq, {Send(out_, A.map_, {Fn(F_fn_922, E2526)})});
	E2526->V[4] = FVal(((JsMax({LenN(E2526->V[2]), LenN(E2526->V[3]), 4.}) * 38.) + 20.));
	E2526->V[5] = Fn(F_y_1, E2526);
	return Do(F_html, {Tpl(318), P->SheetFrame_, (Truthy(Get(E2526->V[0], A.blocked_)) ? Cat({Get(r_, A.title_), V(K[2706])}) : Cat({V(K[2707]), Get(r_, A.title_)})), (Truthy(Get(E2526->V[0], A.blocked_)) ? V(K[2708]) : Cat({V(K[2709]), FVal(LenN(E2526->V[2])), V(K[2710]), FVal(LenN(E2526->V[3])), V(K[10])})), close_, Get(GetAt(P->KINDS_, Get(E2526->V[0], A.kind_)), A.mod_), Cat({V(K[2711]), FVal(JsMax({Num(E2526->V[4]), 240.})), V(K[2712])}), Cat({V(K[2713]), E2526->V[4], V(K[2714])}), Cat({V(K[2715]), E2526->V[4]}), Send(E2526->V[2], A.map_, {Fn(F_fn_923, E2526)}), Send(E2526->V[3], A.map_, {Fn(F_fn_924, E2526)}), Send(Arr({Arr({E2526->V[2], V(K[2727])}), Arr({E2526->V[3], V(K[2728])})}), A.map_, {Fn(F_fn_925, E2526)}), Cat({V(K[2732]), FVal(((Num(E2526->V[4]) / 2.) - 34.)), V(K[2733])}), P->RecArt_, Get(E2526->V[0], A.kind_), r_, FVal(34.), Get(r_, A.title_), Get(GetAt(P->KINDS_, Get(E2526->V[0], A.kind_)), A.one_), (!Truthy(LenN(E2526->V[2])) ? Do(F_html, {Tpl(322), Cat({V(K[2736]), FVal(((Num(E2526->V[4]) / 2.) - 9.)), V(A.px_)})}) : FVal(false)), (!Truthy(LenN(E2526->V[3])) ? Do(F_html, {Tpl(323), Cat({V(K[2738]), FVal(((Num(E2526->V[4]) / 2.) - 9.)), V(A.px_)})}) : FVal(false)), P->SheetFrame_});
}

/* line 4174 */
static FVal F_fn_929(const FCall& C)
{
	const FVal& k_ = C[0];
	return Do(F_all, {k_});
}

/* line 4174 */
static FVal F_fn_930(const FCall& C)
{
	const FVal& r_ = C[0];
	return Get(r_, A.icon_);
}

/* line 4174 */
static FVal F_fn_932(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& r_ = C[0];
	return ((Same(Get(r_, A.icon_), P1->V[2])) ? FVal(true) : (T1 = Get(r_, A.icon_), IsNil(T1) ? FVal() : Send(T1, A.startsWith_, {(Add(P1->V[2], V(K[10])))})));
}

/* line 4174 */
static FVal F_fn_933(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& r_ = C[0];
	return Obj({{A.k_, P0->V[0]}, {A.r_, r_}});
}

/* line 4174 */
static FVal F_fn_931(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2540 = NewEnv(P0, 1);
	E2540->V[0] = C[0];
	return Send(Send(Do(F_all, {E2540->V[0]}), A.filter_, {Fn(F_fn_932, E2540)}), A.map_, {Fn(F_fn_933, E2540)});
}

/* line 4175 */
static FVal F_fn_935(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	for (FIter Q1(P0->V[6]); Q1.Next();)
	{
		FVal h_ = Q1.Value;
		FVal x_ = Send(w_, A.rec_, {Get(h_, A.k_), Get(Get(h_, A.r_), A.id_)});
		Put(x_, A.icon_, (Add(P0->V[4], Send(Get(x_, A.icon_), A.slice_, {FVal(LenN(P0->V[2]))}))));
	}
	return FVal();
}

/* line 4175 */
static FVal F_fn_934(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Do(F_edit, {(Add(V(K[2753]), Send(Send(P0->V[2], A.split_, {V(K[27])}), A.pop_, {}))), Fn(F_fn_935, P0)});
	Call(P0->V[0], {});
	Do(F_toast, {Cat({Do(F_plural, {FVal(LenN(P0->V[6])), V(A.path_)}), V(K[2754])})});
	return FVal();
}

/* act, line 4175 */
static FVal F_act_60(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[3], {P0->V[0]});
}

/* line 4175 */
static FVal F_fn_937(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2548 = NewEnv(P0, 1);
	E2548->V[0] = C[0];
	return Obj({{A.label_, E2548->V[0]}, {A.on_, FVal((Same(E2548->V[0], P0->V[2])))}, {A.act_, Fn(F_act_60, E2548)}});
}

/* line 4175 */
static FVal F_fn_936(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Send(P0->V[1], A.map_, {Fn(F_fn_937, P0)}), Obj({{A.filter_, V(K[2755])}, {A.width_, FVal(380.)}})});
}

/* line 4175 */
static FVal F_fn_938(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Call(P0->V[5], {Send(Get(Get(e_, A.target_), A.value_), A.trim_, {})});
}

/* line 4175 */
static FVal F_fn_939(const FCall& C)
{
	const FVal& h_ = C[0];
	return Do(F_html, {Tpl(327), P->Ref_, (Add(Get(h_, A.k_), Get(Get(h_, A.r_), A.id_))), Get(h_, A.k_), Get(Get(h_, A.r_), A.id_)});
}

/* asset, line 4173 */
static FVal F_asset_1(const FCall& C)
{
	FVal T1;
	FEnvPtr E2537 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E2537->V[0] = Get(Q1, A.close_);
	E2537->V[1] = Send(Do(F_uniq, {Send(Send(Send(Keys(P->KINDS_), A.flatMap_, {Fn(F_fn_929, E2537)}), A.map_, {Fn(F_fn_930, E2537)}), A.filter_, {W.Boolean_})}), A.sort_, {});
	const FVal Q2 = Do(F_useState, {(T1 = GetAt(E2537->V[1], 0.), Truthy(T1) ? T1 : V(K[5]))});
	const FVal Q3 = AsList(Q2);
	E2537->V[2] = ItemAt(Q3, 0);
	E2537->V[3] = ItemAt(Q3, 1);
	const FVal Q4 = Do(F_useState, {V(K[5])});
	const FVal Q5 = AsList(Q4);
	E2537->V[4] = ItemAt(Q5, 0);
	E2537->V[5] = ItemAt(Q5, 1);
	FVal good_ = Rx(52);
	FVal bad_ = ((Truthy(E2537->V[4]) && !Truthy(Send(good_, A.test_, {E2537->V[4]}))) ? V(K[2739]) : Null);
	E2537->V[6] = Send(Keys(P->KINDS_), A.flatMap_, {Fn(F_fn_931, E2537)});
	return Do(F_html, {Tpl(324), P->SheetFrame_, E2537->V[0], Do(F_html, {Tpl(325), FVal((((!Truthy(E2537->V[4]) || !!Truthy(bad_)) || !Truthy(LenN(E2537->V[6]))) || (Same(E2537->V[4], E2537->V[2])))), Fn(F_fn_934, E2537), (Truthy(LenN(E2537->V[6])) ? Do(F_plural, {FVal(LenN(E2537->V[6])), V(A.path_)}) : V(K[5])), E2537->V[0]}), P->Field_, Fn(F_fn_936, E2537), E2537->V[2], Do(F_icon, {V(A.down_)}), P->Field_, P->Field_, Do(F_cx, {V(A.inp_), (Truthy(bad_) ? V(A.bad_) : bad_)}), E2537->V[4], Send(E2537->V[2], A.replace_, {V(K[2756]), V(K[2757])}), Fn(F_fn_938, E2537), P->Field_, (Truthy(bad_) ? Do(F_html, {Tpl(326), bad_}) : bad_), Send(E2537->V[6], A.map_, {Fn(F_fn_939, E2537)}), P->SheetFrame_});
}

/* line 4179 */
static FVal F_fn_940(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(329), k_, k_, t_});
}

/* line 4179 */
static FVal F_fn_941(const FCall& C)
{
	const FVal& m_ = C[0];
	return Do(F_html, {Tpl(330), Get(m_, A.id_), Get(m_, A.id_), Get(m_, A.short_)});
}

/* help, line 4177 */
static FVal F_help_1(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal close_ = Get(Q1, A.close_);
	FVal keys_ = Arr({Arr({V(K[2758]), V(K[2759])}), Arr({V(K[2760]), V(K[2761])}), Arr({V(K[2762]), V(K[2763])}), Arr({V(K[2764]), V(K[2765])}), Arr({V(K[2766]), V(K[2767])}), Arr({V(K[2768]), V(K[2769])}), Arr({V(A.F2_), V(A.Rename_)}), Arr({V(A.Delete_), V(K[2770])}), Arr({V(K[2771]), V(K[2772])}), Arr({V(K[2773]), V(K[2774])}), Arr({V(A.Space_), V(K[2775])}), Arr({V(K[2776]), V(K[2777])}), Arr({V(A.F_), V(K[2778])}), Arr({V(K[2779]), V(K[2780])}), Arr({V(A.Arrows_), V(K[2781])}), Arr({V(K[2782]), V(K[2783])}), Arr({V(A.Wheel_), V(K[2784])}), Arr({V(K[2785]), V(K[2786])}), Arr({V(K[2787]), V(K[2788])})});
	return Do(F_html, {Tpl(328), P->SheetFrame_, close_, Send(keys_, A.map_, {Fn(F_fn_940, nullptr)}), Send(Send(P->MODULES_, A.slice_, {FVal(1.)}), A.map_, {Fn(F_fn_941, nullptr)}), P->SheetFrame_});
}

/* line 4182 */
static FVal F_fn_942(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FVal was_ = Get(P->S_, A.db_);
	FVal text_ = Get(P->S_, A.conflict_);
	Put(P->S_, A.conflict_, Null);
	Put(P->S_, A.db_, Get(P->S_, A.base_));
	Do(F_restoreDraft, {text_});
	(T1 = Get(P->S_, A.undo_), Send(T1, A.push_, {Obj({{A.db_, was_}, {A.label_, V(K[2803])}, {A.at_, FVal(DateNow())}, {A.where_, Obj({{A.module_, Get(Get(P->S_, A.ui_), A.module_)}})}})}));
	Put(P->S_, A.saved_, V(A.saved_));
	Do(F_invalidate, {});
	Call(P0->V[0], {});
	Do(F_touch, {});
	return FVal();
}

/* line 4182 */
static FVal F_fn_943(const FCall& C)
{
	FEnv* const P0 = C.Env;
	(P->seenText_ = Get(P->S_, A.conflict_));
	Put(P->S_, A.conflict_, Null);
	Put(P->S_, A.saved_, V(A.saving_));
	Do(F_saveNow, {});
	Call(P0->V[0], {});
	return FVal();
}

/* conflict, line 4181 */
static FVal F_conflict_1(const FCall& C)
{
	FEnvPtr E2555 = NewEnv(nullptr, 1);
	const FVal Q1 = C[0];
	E2555->V[0] = Get(Q1, A.close_);
	return Do(F_html, {Tpl(331), P->SheetFrame_, Get(P->HOME_, A.other_), Cat({V(K[2797]), Get(P->D_, A.name_), V(K[2798]), Get(P->HOME_, A.who_), V(K[2799])}), E2555->V[0], Do(F_html, {Tpl(332), Fn(F_fn_942, E2555), Fn(F_fn_943, E2555), (!Truthy(Get(W.window_, A.esgProfile_)) ? Do(F_html, {Tpl(333), P->saveFileAs_}) : FVal(false))}), P->SheetFrame_});
}

/* line 4202 */
static FVal F_fn_945(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	return Send(P2->V[0], A.push_, {Obj({{A.key_, Cat({V(K[2808]), Get(P0->V[0], A.id_), V(K[27]), Get(s_, A.id_)})}, {A.k_, P1->V[0]}, {A.id_, Get(P0->V[0], A.id_)}, {A.path_, Cat({V(K[1800]), i_, V(K[2806])})}, {A.text_, Get(s_, A.title_)}})});
}

/* line 4202 */
static FVal F_fn_946(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& t_ = C[0];
	const FVal& i_ = C[1];
	return Send(P2->V[0], A.push_, {Obj({{A.key_, Cat({V(K[2809]), Get(P1->V[0], A.id_), V(K[27]), Get(t_, A.id_)})}, {A.k_, V(A.dialogue_)}, {A.id_, Get(P1->V[0], A.id_)}, {A.path_, Cat({V(K[1636]), Get(P0->V[0], A.id_), V(K[1657]), i_, V(K[1658])})}, {A.text_, Get(t_, A.text_)}})});
}

/* line 4202 */
static FVal F_fn_944(const FCall& C)
{
	FVal T1;
	FEnvPtr E2583 = NewEnv(nullptr, 1);
	E2583->V[0] = NewArr();
	for (FIter Q1(Arr({V(A.item_), V(A.effect_), V(A.use_), V(A.quest_), V(A.attribute_)})); Q1.Next();)
	{
		FEnvPtr E2584 = NewEnv(E2583, 1);
		E2584->V[0] = Q1.Value;
		{
			for (FIter Q2(Do(F_all, {E2584->V[0]})); Q2.Next();)
			{
				FEnvPtr E2585 = NewEnv(E2584, 1);
				E2585->V[0] = Q2.Value;
				Send(E2583->V[0], A.push_, {Obj({{A.key_, Cat({E2584->V[0], V(K[27]), Get(E2585->V[0], A.id_), V(K[2806])})}, {A.k_, E2584->V[0]}, {A.id_, Get(E2585->V[0], A.id_)}, {A.path_, V(A.title_)}, {A.text_, Get(E2585->V[0], A.title_)}})});
				if (Truthy(Get(E2585->V[0], A.description_)))
				{
					Send(E2583->V[0], A.push_, {Obj({{A.key_, Cat({E2584->V[0], V(K[27]), Get(E2585->V[0], A.id_), V(K[2807])})}, {A.k_, E2584->V[0]}, {A.id_, Get(E2585->V[0], A.id_)}, {A.path_, V(A.description_)}, {A.text_, Get(E2585->V[0], A.description_)}})});
				}
				if (Is(E2584->V[0], A.quest_))
				{
					Send(Get(E2585->V[0], A.steps_), A.forEach_, {Fn(F_fn_945, E2585)});
				}
			}
		}
	}
	for (FIter Q3(Do(F_all, {V(A.dialogue_)})); Q3.Next();)
	{
		FEnvPtr E2588 = NewEnv(E2583, 1);
		E2588->V[0] = Q3.Value;
		{
			for (FIter Q4(Values(Get(E2588->V[0], A.nodes_))); Q4.Next();)
			{
				FEnvPtr E2589 = NewEnv(E2588, 1);
				E2589->V[0] = Q4.Value;
				{
					Send((T1 = Get(E2589->V[0], A.texts_), Truthy(T1) ? T1 : NewArr()), A.forEach_, {Fn(F_fn_946, E2589)});
				}
			}
		}
	}
	return E2583->V[0];
}

/* allTexts, line 4202 */
FVal F_allTexts(const FCall& C)
{
	return Do(F_once, {V(A.texts_), Fn(F_fn_944, nullptr)});
}

/* locState, line 4203 */
FVal F_locState(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& lang_ = C[0];
	const FVal& x_ = C[1];
	FVal t_ = (T1 = Do(F_rec, {V(A.loc_), lang_}), IsNil(T1) ? FVal() : GetAt(Get(T1, A.texts_), Get(x_, A.key_)));
	return (!Truthy((T2 = t_, IsNil(T2) ? FVal() : Get(T2, A.to_))) ? V(A.missing_) : ((!Same(Get(t_, A.from_), Get(x_, A.text_))) ? V(A.stale_) : ((T4 = Send(Send((T3 = Send(Get(t_, A.to_), A.match_, {Rx(53)}), Truthy(T3) ? T3 : NewArr()), A.sort_, {}), A.join_, {}), !Same(T4, Send(Send((T5 = Send(Get(x_, A.text_), A.match_, {Rx(53)}), Truthy(T5) ? T5 : NewArr()), A.sort_, {}), A.join_, {}))) ? V(A.broken_) : V(A.ok_))));
}

/* line 4204 */
static FVal F_fn_947(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	FVal L_ = Send(w_, A.rec_, {V(A.loc_), P0->V[0]});
	if (Truthy(P0->V[2]))
	{
		Put(Get(L_, A.texts_), Get(P0->V[1], A.key_), Obj({{A.from_, Get(P0->V[1], A.text_)}, {A.to_, P0->V[2]}}));
	}
	else
	{
		(Del(Get(L_, A.texts_), Get(P0->V[1], A.key_)));
	}
	return FVal();
}

/* setLoc, line 4204 */
FVal F_setLoc(const FCall& C)
{
	FEnvPtr E2592 = NewEnv(nullptr, 3);
	E2592->V[0] = C[0];
	E2592->V[1] = C[1];
	E2592->V[2] = C[2];
	return Do(F_edit, {(Add(V(K[2810]), Send(Get(E2592->V[1], A.text_), A.slice_, {FVal(0.), FVal(24.)}))), Fn(F_fn_947, E2592), (Add((Add(V(A.loc_), E2592->V[0])), Get(E2592->V[1], A.key_)))});
}

void Hoist_DockTabsEveryStudioShares()
{
	P->sqlPaint_ = Fn(F_sqlPaint, nullptr);
	P->misshapen_ = Fn(F_misshapen, nullptr);
	P->SqlTab_ = Fn(F_SqlTab, nullptr);
	P->LedgerTab_ = Fn(F_LedgerTab, nullptr);
	P->resetWorld_ = Fn(F_resetWorld, nullptr);
	P->ProblemsTab_ = Fn(F_ProblemsTab, nullptr);
	P->WorldPanel_ = Fn(F_WorldPanel, nullptr);
	P->commands_ = Fn(F_commands, nullptr);
	P->deepHits_ = Fn(F_deepHits, nullptr);
	P->Palette_ = Fn(F_Palette, nullptr);
	P->pathLabel_ = Fn(F_pathLabel, nullptr);
	P->Sheet_ = Fn(F_Sheet, nullptr);
	P->ImportSheet_ = Fn(F_ImportSheet, nullptr);
	P->LocCell_ = Fn(F_LocCell, nullptr);
	P->LanguagesSheet_ = Fn(F_LanguagesSheet, nullptr);
}

#pragma optimize("", off)
void Main_DockTabsEveryStudioShares()
{
	{
		P->SQL_WORD_ = Rx(48);
		P->keepWorld_ = Fn(F_keepWorld, nullptr);
	}
	{
		P->setWorld_ = Fn(F_setWorld, nullptr);
	}
	{
		P->openPalette_ = Fn(F_openPalette, nullptr);
	}
	{
		P->SheetFrame_ = Fn(F_SheetFrame, nullptr);
		P->showVal_ = Fn(F_showVal, nullptr);
		P->SHEETS_ = Obj({{A.review_, Fn(F_review_1, nullptr)}, {A.uses_, Fn(F_uses_1, nullptr)}, {A.languages_, P->LanguagesSheet_}, {A.asset_, Fn(F_asset_1, nullptr)}, {A.help_, Fn(F_help_1, nullptr)}, {A.conflict_, Fn(F_conflict_1, nullptr)}, {A.database_, P->DatabaseSheet_}, {A.places_, P->PlacesSheet_}, {A.import_, P->ImportSheet_}});
		P->allTexts_ = Fn(F_allTexts, nullptr);
		P->locState_ = Fn(F_locState, nullptr);
		P->setLoc_ = Fn(F_setLoc, nullptr);
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
