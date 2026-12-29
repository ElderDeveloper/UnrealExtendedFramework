// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* sqlPaint, line 2844 */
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
		Send(out_, A.push_, {Do(F_html, {Tpl(240), (Truthy(GetAt(m_, 1.)) ? V(A.s_) : (Truthy(GetAt(m_, 2.)) ? V(A.k_) : (Truthy(GetAt(m_, 3.)) ? V(A.n_) : V(A.c_)))), GetAt(m_, 0.)})});
		(at_ = (Add(Get(m_, A.index_), FVal(LenN(GetAt(m_, 0.))))));
	}
	Send(out_, A.push_, {Send(t_, A.slice_, {at_})});
	return out_;
}

/* misshapen, line 2846 */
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
			return V(K[2325]);
		}
		for (FKeyIter Q1(made_); Q1.Next();)
		{
			FVal k_ = Q1.Value;
			{
				if ((((B1 = IsArr(GetAt(made_, k_)), B1 != IsArr(GetAt(v_, k_))) && !IsUndef(GetAt(v_, k_))) || ((Truthy(Do(F_isObj, {GetAt(made_, k_)})) && !IsUndef(GetAt(v_, k_))) && !Truthy(Do(F_isObj, {GetAt(v_, k_)})))))
				{
					return Cat({V(K[47]), k_, V(K[2326]), (IsArr(GetAt(made_, k_)) ? V(K[2327]) : (Truthy(Do(F_isObj, {GetAt(made_, k_)})) ? V(K[2328]) : V(K[2329]))), V(K[10])});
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
			return V(K[2330]);
		}
	}
	return FVal();
}

/* line 2851 */
static FVal F_fn_813(const FCall& C)
{
	const FVal& t_ = C[0];
	return Get(t_, A.table_);
}

/* line 2851 */
static FVal F_fn_815(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& w_ = C[0];
	Send(w_, A.rec_, {P1->V[0], P1->V[1]});
	Put(GetAt(Get(w_, A.db_), P1->V[0]), P1->V[1], P0->V[0]);
	return FVal();
}

/* line 2851 */
static FVal F_fn_814(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2395 = NewEnv(P0, 1);
	E2395->V[0] = Do(F_parseStrict, {P0->V[3]});
	if (Truthy(Do(F_edit, {(Add((Add(V(K[2342]), Get(P0->V[2], A.title_))), V(K[2343]))), Fn(F_fn_815, E2395)})))
	{
		Call(P0->V[4], {Null});
	}
	return FVal();
}

/* line 2851 */
static FVal F_fn_816(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {Null});
}

/* act, line 2851 */
static FVal F_act_54(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_copyText, {P0->V[6]});
}

/* line 2852 */
static FVal F_fn_817(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(249), i_, (Truthy(Send(P0->V[5], A.has_, {t_})) ? V(K[5]) : V(A.new_)), Do(F_sqlPaint, {t_})});
}

/* line 2852 */
static FVal F_fn_818(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Call(P0->V[4], {Get(Get(e_, A.target_), A.value_)});
}

/* SqlTab, line 2847 */
FVal F_SqlTab(const FCall& C)
{
	FVal T1;
	FEnvPtr E2390 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E2390->V[0] = Get(Q1, A.kind_);
	E2390->V[1] = Get(Q1, A.id_);
	E2390->V[2] = Get(Q1, A.r_);
	const FVal Q2 = Do(F_useState, {V(A.sql_)});
	const FVal Q3 = AsList(Q2);
	FVal mode_ = ItemAt(Q3, 0);
	FVal setMode_ = ItemAt(Q3, 1);
	const FVal Q4 = Do(F_useState, {Null});
	const FVal Q5 = AsList(Q4);
	E2390->V[3] = ItemAt(Q5, 0);
	E2390->V[4] = ItemAt(Q5, 1);
	FVal before_ = Do(F_rec, {E2390->V[0], E2390->V[1], Get(P->S_, A.base_)});
	E2390->V[5] = (Truthy(before_) ? NewSet(Send(Do(F_sqlText, {E2390->V[0], before_}), A.split_, {V(K[1210])})) : NewSet(FVal()));
	E2390->V[6] = (Is(mode_, A.sql_) ? Do(F_sqlText, {E2390->V[0], E2390->V[2]}) : (IsNil(E2390->V[3]) ? JsonText(E2390->V[2], Null, V(K[2331])) : E2390->V[3]));
	FVal bad_ = Null;
	if ((Is(mode_, A.json_) && !IsNil(E2390->V[3])))
	{
		try
		{
			FVal v_ = Do(F_parseStrict, {E2390->V[3]});
			if ((!Same(Get(v_, A.id_), E2390->V[1])))
			{
				(bad_ = V(K[2332]));
			}
			else
			{
				(bad_ = Do(F_misshapen, {E2390->V[0], v_}));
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
	return Do(F_html, {Tpl(241), P->Seg_, mode_, setMode_, Arr({Arr({V(A.sql_), V(A.Rows_)}), Arr({V(A.json_), V(A.JSON_)})}), (Is(mode_, A.sql_) ? Do(F_html, {Tpl(242), Do(F_plural, {FVal(LenN(Do(F_rowsFast, {E2390->V[0], E2390->V[2]}))), V(A.row_)}), Send(Send(Do(F_uniq, {Send(Do(F_rowsFast, {E2390->V[0], E2390->V[2]}), A.map_, {Fn(F_fn_813, E2390)})}), A.slice_, {FVal(0.), FVal(4.)}), A.join_, {V(K[1346])}), (T1 = Send(Get(P->D_, A.refused_), A.has_, {(Add((Add(E2390->V[0], V(K[31]))), E2390->V[1]))}), Truthy(T1) ? Do(F_html, {Tpl(243), Send(Get(P->D_, A.refused_), A.get_, {(Add((Add(E2390->V[0], V(K[31]))), E2390->V[1]))})}) : T1)}) : (Truthy(bad_) ? Do(F_html, {Tpl(244), bad_}) : (!IsNil(E2390->V[3]) ? Do(F_html, {Tpl(245)}) : Do(F_html, {Tpl(246)})))), ((Is(mode_, A.json_) && !IsNil(E2390->V[3])) ? Do(F_html, {Tpl(247), FVal(!!Truthy(bad_)), Fn(F_fn_814, E2390), Fn(F_fn_816, E2390)}) : FVal(false)), Do(F_btn, {Obj({{A.icon_, V(A.copy_)}, {A.kind_, V(K[2303])}, {A.tip_, V(A.Copy_)}, {A.act_, Fn(F_act_54, E2390)}})}), (Is(mode_, A.sql_) ? Do(F_html, {Tpl(248), Send(Send(E2390->V[6], A.split_, {V(K[1210])}), A.map_, {Fn(F_fn_817, E2390)})}) : Do(F_html, {Tpl(250), E2390->V[6], Fn(F_fn_818, E2390)}))});
}

/* line 2856 */
static FVal F_fn_819(const FCall& C)
{
	FVal b_ = Send(Get(P->S_, A.worldBack_), A.pop_, {});
	Put(P->S_, A.world_, Get(b_, A.w_));
	Put(P->S_, A.ledger_, Get(b_, A.ledger_));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 2857 */
static FVal F_fn_821(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	Put(P1->V[0], Get(P0->V[0], A.group_), FVal(!Truthy(GetAt(P1->V[0], Get(P0->V[0], A.group_)))));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 2857 */
static FVal F_fn_820(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12;
	FEnvPtr E2403 = NewEnv(P0, 1);
	E2403->V[0] = C[0];
	const FVal& i_ = C[1];
	FVal mod_ = (Truthy(Get(E2403->V[0], A.refused_)) ? Get(E2403->V[0], A.mod_) : (T5 = (T1 = GetAt(P->EVENT_MOD_, Get(E2403->V[0], A.kind_)), Truthy(T1) ? T1 : (T3 = (T2 = Do(F_rec, {V(A.event_), Get(E2403->V[0], A.type_)}), IsNil(T2) ? FVal() : Get(T2, A.from_)), Truthy(T3) ? (T4 = GetAt(P->MOD_, Get(Do(F_rec, {V(A.event_), Get(E2403->V[0], A.type_)}), A.from_)), IsNil(T4) ? FVal() : Get(T4, A.id_)) : T3)), Truthy(T5) ? T5 : V(A.rules_)));
	FVal first_ = (T6 = Get(E2403->V[0], A.refused_), Truthy(T6) ? T6 : FVal((!Same((T7 = GetAt(Get(P->S_, A.ledger_), FVal((Num(i_) - 1.))), IsNil(T7) ? FVal() : Get(T7, A.group_)), Get(E2403->V[0], A.group_)))));
	FVal wrote_ = ((Truthy(first_) && !Truthy(Get(E2403->V[0], A.refused_))) ? Send(Get(P->D_, A.wrote_), A.get_, {Get(E2403->V[0], A.group_)}) : Null);
	return Do(F_html, {Tpl(253), (T8 = (Truthy(first_) ? FVal(!Truthy(Get(E2403->V[0], A.refused_))) : first_), Truthy(T8) ? Do(F_html, {Tpl(254), (Add(V(A.g_), Get(E2403->V[0], A.group_))), Get(E2403->V[0], A.label_), (Truthy((T9 = wrote_, IsNil(T9) ? FVal() : FVal(LenN(T9)))) ? Do(F_html, {Tpl(255), ToText(FVal(!!Truthy(GetAt(P0->V[0], Get(E2403->V[0], A.group_))))), Fn(F_fn_821, E2403), Do(F_icon, {(Truthy(GetAt(P0->V[0], Get(E2403->V[0], A.group_))) ? V(A.down_) : V(A.right_)), V(A.s_)}), Do(F_plural, {FVal(LenN(wrote_)), V(A.row_)})}) : V(K[5])), ((Truthy(GetAt(P0->V[0], Get(E2403->V[0], A.group_))) && Truthy(wrote_)) ? Do(F_html, {Tpl(256), P->RowList_, (Add(V(A.w_), Get(E2403->V[0], A.group_))), wrote_}) : V(K[5]))}) : T8), Get(E2403->V[0], A.id_), Do(F_cx, {V(A.lent_), (T10 = Get(E2403->V[0], A.refused_), Truthy(T10) ? V(A.no_) : T10)}), mod_, Do(F_clock, {FVal((Num(Get(E2403->V[0], A.hour_)) * 60.))}), Do(F_icon, {(Truthy(Get(E2403->V[0], A.refused_)) ? V(A.x_) : (T12 = (T11 = GetAt(P->MOD_, mod_), IsNil(T11) ? FVal() : Get(T11, A.icon_)), Truthy(T12) ? T12 : V(A.wave_)))}), (Truthy(Get(E2403->V[0], A.refused_)) ? Do(F_html, {Tpl(257), Get(E2403->V[0], A.label_), Get(E2403->V[0], A.why_)}) : Do(F_eventText, {E2403->V[0]})), (Truthy(Get(E2403->V[0], A.refused_)) ? V(K[5]) : Get(E2403->V[0], A.type_))});
}

/* LedgerTab, line 2854 */
FVal F_LedgerTab(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E2401 = NewEnv(nullptr, 1);
	E2401->V[0] = (T1 = Get(Get(P->S_, A.ui_), A.st_), T2 = Get(T1, A.wrote_), Truthy(T2) ? T2 : Put(T1, A.wrote_, NewObj()));
	if (!Truthy(LenN(Get(P->S_, A.ledger_))))
	{
		return Do(F_html, {Tpl(251)});
	}
	return Do(F_html, {Tpl(252), FVal(!Truthy((T3 = Get(P->S_, A.worldBack_), IsNil(T3) ? FVal() : FVal(LenN(T3))))), Fn(F_fn_819, E2401), Do(F_icon, {V(A.undo_)}), P->resetWorld_, Do(F_icon, {V(A.refresh_)}), Send(Get(P->S_, A.ledger_), A.map_, {Fn(F_fn_820, E2401)})});
}

/* resetWorld, line 2859 */
FVal F_resetWorld(const FCall& C)
{
	FVal T1;
	Put(P->S_, A.worldBack_, FArrB().Spread((T1 = Get(P->S_, A.worldBack_), Truthy(T1) ? T1 : NewArr())).Add(Obj({{A.w_, Get(P->S_, A.world_)}, {A.ledger_, Get(P->S_, A.ledger_)}})).End());
	Put(P->S_, A.world_, FObjB().Spread(Do(F_clone, {Get(Do(F_rec, {V(A.world_), V(A.start_)}), A.data_)})).Set(A.who_, (Truthy(GetAt(Get(Get(Do(F_rec, {V(A.world_), V(A.start_)}), A.data_), A.owners_), Get(Get(P->S_, A.world_), A.who_))) ? Get(Get(P->S_, A.world_), A.who_) : Get(Get(Do(F_rec, {V(A.world_), V(A.start_)}), A.data_), A.who_))).End());
	Put(P->S_, A.ledger_, NewArr());
	Do(F_toast, {V(K[2360])});
	return FVal();
}

/* line 2863 */
static FVal F_fn_822(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((!Truthy(P0->V[2]) || ((Same(Get(p_, A.kind_), P0->V[0])) && (Same(Get(p_, A.id_), P0->V[1])))));
}

/* line 2863 */
static FVal F_fn_823(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal(((Is(Get(a_, A.level_), A.error_) ? 0. : 1.) - (Is(Get(b_, A.level_), A.error_) ? 0. : 1.)));
}

/* line 2864 */
static FVal F_fn_825(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	Put(Get(Get(P->S_, A.ui_), A.st_), (Add((Add((Add(V(K[2371]), Get(P0->V[0], A.kind_))), V(K[31]))), Get(P0->V[0], A.id_))), Get(P0->V[0], A.path_));
	(T1 = GetAt(P->STUDIO_, Get(GetAt(P->KINDS_, Get(P0->V[0], A.kind_)), A.mod_)), IsNil(T1) ? FVal() : (!CanSend(T1, A.reveal_) ? FVal() : Send(T1, A.reveal_, {P0->V[0]})));
	Do(F_go, {Get(P0->V[0], A.kind_), Get(P0->V[0], A.id_), Get(P0->V[0], A.path_)});
	return FVal();
}

/* line 2864 */
static FVal F_fn_824(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	FEnvPtr E2413 = NewEnv(P0, 1);
	E2413->V[0] = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(259), i_, Get(GetAt(P->KINDS_, Get(E2413->V[0], A.kind_)), A.mod_), Fn(F_fn_825, E2413), (Is(Get(E2413->V[0], A.level_), A.error_) ? V(A.bad_) : V(A.warn_)), (Truthy(Get(E2413->V[0], A.db_)) ? V(K[2372]) : FVal()), Do(F_icon, {(Truthy(Get(E2413->V[0], A.db_)) ? V(A.db_) : V(A.alert_)), V(A.s_)}), Do(F_icon, {Get(GetAt(P->KINDS_, Get(E2413->V[0], A.kind_)), A.icon_), V(A.s_)}), (T2 = (T1 = Do(F_rec, {Get(E2413->V[0], A.kind_), Get(E2413->V[0], A.id_)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : Get(E2413->V[0], A.id_)), Get(E2413->V[0], A.msg_), (T4 = (T3 = Get(E2413->V[0], A.db_), Truthy(T3) ? Do(F_cure, {Get(E2413->V[0], A.msg_)}) : T3), Truthy(T4) ? Do(F_html, {Tpl(260), Get(Do(F_cure, {Get(E2413->V[0], A.msg_)}), A.act_), Do(F_icon, {V(A.plus_)}), Get(Do(F_cure, {Get(E2413->V[0], A.msg_)}), A.label_)}) : T4)});
}

/* ProblemsTab, line 2862 */
FVal F_ProblemsTab(const FCall& C)
{
	FEnvPtr E2410 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E2410->V[0] = Get(Q1, A.kind_);
	E2410->V[1] = Get(Q1, A.id_);
	const FVal Q2 = Do(F_useState, {FVal(false)});
	const FVal Q3 = AsList(Q2);
	E2410->V[2] = ItemAt(Q3, 0);
	FVal setMine_ = ItemAt(Q3, 1);
	FVal list_ = Send(Send(Do(F_problems, {}), A.filter_, {Fn(F_fn_822, E2410)}), A.sort_, {Fn(F_fn_823, E2410)});
	return Do(F_html, {Tpl(258), P->Seg_, E2410->V[2], setMine_, Arr({Arr({FVal(false), V(K[2363])}), Arr({FVal(true), V(K[2364])})}), (Truthy(P->HOST_) ? V(K[5]) : V(K[2365])), (Truthy(LenN(list_)) ? Send(list_, A.map_, {Fn(F_fn_824, E2410)}) : Do(F_html, {Tpl(261), Do(F_icon, {V(A.check_), V(A.l_)}), (Truthy(E2410->V[2]) ? V(K[2376]) : V(K[2377]))}))});
}

/* line 2861 */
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

/* run, line 2861 */
static FVal F_run_4(const FCall& C)
{
	return Do(F_stepHistory, {FVal(true)});
}

/* keepWorld, line 2861 */
FVal F_keepWorld(const FCall& C)
{
	Do(F_change, {V(A.world_), V(A.start_), V(K[2378]), Fn(F_fn_826, nullptr)});
	Do(F_toast, {V(K[2379]), V(K[5]), Obj({{A.label_, V(A.Undo_)}, {A.run_, Fn(F_run_4, nullptr)}})});
	return FVal();
}

/* line 2870 */
static FVal F_fn_827(const FCall& C)
{
	const FVal& b_ = C[0];
	return Get(b_, A.stacks_);
}

/* line 2870 */
static FVal F_fn_828(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.item_);
}

/* line 2870 */
static FVal F_fn_829(const FCall& C)
{
	const FVal& q_ = C[0];
	return FVal((Is(Get(q_, A.status_), A.active_) || Is(Get(q_, A.status_), A.ready_)));
}

/* line 2871 */
static FVal F_fn_831(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	Put(GetAt(Get(n_, A.owners_), Get(n_, A.who_)), A.pool_, FObjB().Spread(Get(GetAt(Get(n_, A.owners_), Get(n_, A.who_)), A.pool_)).SetAt(P1->V[0], P0->V[0]).End());
	return FVal();
}

/* line 2871 */
static FVal F_fn_830(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2421 = NewEnv(P0, 1);
	E2421->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_831, E2421)});
}

/* Bar, line 2871 */
static FVal F_Bar_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E2420 = NewEnv(P0, 1);
	E2420->V[0] = C[0];
	const FVal& tone_ = C[1];
	FVal v_ = Do(F_attrOf, {P0->V[0], Get(P0->V[0], A.who_), E2420->V[0]});
	return Do(F_html, {Tpl(262), (T1 = Do(F_rec, {V(A.attribute_), E2420->V[0]}), IsNil(T1) ? FVal() : Get(T1, A.title_)), P->Slider_, Get(v_, A.value_), (T2 = Get(v_, A.min_), Truthy(T2) ? T2 : FVal(0.)), (IsFinite(Get(v_, A.max_)) ? Get(v_, A.max_) : FVal(100.)), FVal(1.), tone_, E2420->V[0], Fn(F_fn_830, E2420), Do(F_fmt, {Get(v_, A.value_)}), Do(F_fmt, {Get(v_, A.max_)})});
}

/* line 2872 */
static FVal F_fn_832(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return Arr({a_, Do(F_attrOf, {P0->V[0], Get(P0->V[0], A.who_), a_})});
}

/* line 2874 */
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

/* line 2874 */
static FVal F_fn_834(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setWorld, {Fn(F_fn_835, P0)});
}

/* line 2874 */
static FVal F_fn_833(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	FEnvPtr E2424 = NewEnv(P0, 1);
	E2424->V[0] = C[0];
	return Do(F_html, {Tpl(264), E2424->V[0], Cat({V(K[2405]), ((Same(E2424->V[0], Get(P0->V[0], A.who_))) ? V(K[2406]) : V(A.transparent_)), V(K[2407]), ((Same(E2424->V[0], Get(P0->V[0], A.who_))) ? V(K[2408]) : V(A.none_))}), ToText(FVal((Same(E2424->V[0], Get(P0->V[0], A.who_))))), Fn(F_fn_834, E2424), P->Face_, (T1 = Get(GetAt(Get(P0->V[0], A.owners_), E2424->V[0]), A.face_), Truthy(T1) ? T1 : E2424->V[0]), FVal(36.), Get(GetAt(Get(P0->V[0], A.owners_), E2424->V[0]), A.name_), (T3 = (T2 = Do(F_rec, {V(A.set_), Get(GetAt(Get(P0->V[0], A.owners_), E2424->V[0]), A.set_)}), IsNil(T2) ? FVal() : Get(T2, A.title_)), Truthy(T3) ? T3 : V(K[22]))});
}

/* line 2876 */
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

/* line 2876 */
static FVal F_fn_837(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2428 = NewEnv(P0, 1);
	E2428->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_838, E2428)});
}

/* line 2876 */
static FVal F_fn_836(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2427 = NewEnv(P0, 2);
	const FVal Q1 = AsList(C[0]);
	E2427->V[0] = ItemAt(Q1, 0);
	E2427->V[1] = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(265), E2427->V[0], Get(Get(E2427->V[1], A.def_), A.title_), P->SayNum_, Get(E2427->V[1], A.value_), Get(Get(E2427->V[1], A.def_), A.title_), Fn(F_fn_837, E2427)});
}

/* line 2877 */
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

/* set, line 2877 */
static FVal F_set_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2431 = NewEnv(P0, 1);
	E2431->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_840, E2431)});
}

/* line 2877 */
static FVal F_fn_839(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_pickRecord, {Get(e_, A.currentTarget_), Obj({{A.kind_, V(A.item_)}, {A.set_, Fn(F_set_5, P0)}, {A.create_, FVal(false)}})});
}

/* line 2877 */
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

/* line 2877 */
static FVal F_fn_842(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2434 = NewEnv(P0, 1);
	E2434->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_843, E2434)});
}

/* line 2877 */
static FVal F_fn_841(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E2433 = NewEnv(P0, 1);
	E2433->V[0] = C[0];
	FVal r_ = Do(F_rec, {V(A.item_), E2433->V[0]});
	FVal n_ = Do(F_countItem, {P0->V[0], Get(P0->V[0], A.who_), E2433->V[0]});
	return Do(F_html, {Tpl(266), E2433->V[0], (Add(V(K[2414]), E2433->V[0])), P->RecArt_, r_, FVal(17.), P->SayNum_, n_, (T2 = (T1 = r_, IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : E2433->V[0]), Fn(F_fn_842, E2433)});
}

/* line 2878 */
static FVal F_fn_846(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	return Do(F_setFact, {n_, Get(P1->V[0], A.id_), P0->V[0]});
}

/* line 2878 */
static FVal F_fn_845(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2437 = NewEnv(P0, 1);
	E2437->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_846, E2437)});
}

/* line 2878 */
static FVal F_fn_844(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2436 = NewEnv(P0, 1);
	E2436->V[0] = C[0];
	return Do(F_html, {Tpl(267), Get(E2436->V[0], A.id_), Get(E2436->V[0], A.title_), P->SayNum_, Do(F_factOf, {P0->V[0], Get(E2436->V[0], A.id_)}), Get(E2436->V[0], A.title_), Fn(F_fn_845, E2436)});
}

/* line 2879 */
static FVal F_fn_850(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal((!Same(Get(k_, A.id_), Get(P0->V[0], A.id_))));
}

/* line 2879 */
static FVal F_fn_849(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	(T1 = GetAt(Get(n_, A.owners_), Get(n_, A.who_)), Put(T1, A.live_, Send(Get(GetAt(Get(n_, A.owners_), Get(n_, A.who_)), A.live_), A.filter_, {Fn(F_fn_850, P0)})));
	return FVal();
}

/* line 2879 */
static FVal F_fn_848(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setWorld, {Fn(F_fn_849, P0)});
}

/* line 2879 */
static FVal F_fn_847(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2439 = NewEnv(P0, 1);
	E2439->V[0] = C[0];
	return Do(F_html, {Tpl(269), Get(E2439->V[0], A.id_), P->RecArt_, Do(F_rec, {V(A.effect_), Get(E2439->V[0], A.effect_)}), FVal(17.), (T1 = Do(F_rec, {V(A.effect_), Get(E2439->V[0], A.effect_)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), ((Gt(Get(E2439->V[0], A.stacks_), 1.)) ? (Add(V(K[1470]), Get(E2439->V[0], A.stacks_))) : V(K[5])), Fn(F_fn_848, E2439), Do(F_icon, {V(A.x_), V(A.s_)})});
}

/* line 2879 */
static FVal F_fn_851(const FCall& C)
{
	FVal T1;
	const FVal& q_ = C[0];
	return Do(F_html, {Tpl(270), Get(q_, A.key_), Do(F_icon, {V(A.flag_), V(A.s_)}), (T1 = Do(F_rec, {V(A.quest_), Get(q_, A.quest_)}), IsNil(T1) ? FVal() : Get(T1, A.title_))});
}

/* line 2880 */
static FVal F_fn_853(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	Put(n_, A.day_, FVal(JsMax({1., JsRound(Num(P0->V[0]))})));
	return FVal();
}

/* line 2880 */
static FVal F_fn_852(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2444 = NewEnv(P0, 1);
	E2444->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_853, E2444)});
}

/* line 2880 */
static FVal F_fn_855(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	Put(n_, A.hour_, P0->V[0]);
	return FVal();
}

/* line 2880 */
static FVal F_fn_854(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2446 = NewEnv(P0, 1);
	E2446->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_855, E2446)});
}

/* line 2880 */
static FVal F_fn_857(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	Put(n_, A.view_, P0->V[0]);
	return FVal();
}

/* line 2880 */
static FVal F_fn_856(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2448 = NewEnv(P0, 1);
	E2448->V[0] = C[0];
	return Do(F_setWorld, {Fn(F_fn_857, E2448)});
}

/* WorldPanel, line 2869 */
FVal F_WorldPanel(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E2416 = NewEnv(nullptr, 1);
	E2416->V[0] = Get(P->S_, A.world_);
	FVal me_ = GetAt(Get(E2416->V[0], A.owners_), Get(E2416->V[0], A.who_));
	FVal bag_ = Do(F_uniq, {Send(Send(Do(F_bagsOf, {E2416->V[0], Get(E2416->V[0], A.who_)}), A.flatMap_, {Fn(F_fn_827, E2416)}), A.map_, {Fn(F_fn_828, E2416)})});
	FVal live_ = (T1 = Get(me_, A.live_), Truthy(T1) ? T1 : NewArr());
	FVal quests_ = Send(Values(Get(E2416->V[0], A.quests_)), A.filter_, {Fn(F_fn_829, E2416)});
	FVal Bar_ = Fn(F_Bar_1, E2416);
	FVal nums_ = Send(Do(F_valuesOf, {E2416->V[0], Get(E2416->V[0], A.who_), FVal(6.)}), A.map_, {Fn(F_fn_832, E2416)});
	FVal vit_ = Do(F_vitals, {E2416->V[0], Get(E2416->V[0], A.who_)});
	return Do(F_html, {Tpl(263), Get(P->D_, A.name_), P->resetWorld_, Do(F_icon, {V(A.refresh_)}), FVal(!Truthy(Send(Get(P->D_, A.has_), A.has_, {V(A.attribute_owner_)}))), (Truthy(Send(Get(P->D_, A.has_), A.has_, {V(A.attribute_owner_)})) ? V(K[2400]) : Cat({Get(P->D_, A.name_), V(K[2401])})), P->keepWorld_, Do(F_icon, {V(A.pin_)}), Send(Send(Do(F_people, {E2416->V[0]}), A.slice_, {FVal(0.), FVal(6.)}), A.map_, {Fn(F_fn_833, E2416)}), (T2 = Get(vit_, A.main_), Truthy(T2) ? Call(Bar_, {Get(vit_, A.main_), V(K[1746])}) : T2), (T3 = Get(vit_, A.second_), Truthy(T3) ? Call(Bar_, {Get(vit_, A.second_), V(K[554])}) : T3), (T5 = (T4 = Get(vit_, A.shield_), Truthy(T4) ? Get(Do(F_attrOf, {E2416->V[0], Get(E2416->V[0], A.who_), Get(vit_, A.shield_)}), A.held_) : T4), Truthy(T5) ? Call(Bar_, {Get(vit_, A.shield_), V(K[2409])}) : T5), Send(nums_, A.map_, {Fn(F_fn_836, E2416)}), Do(F_fmt, {Do(F_sum, {Send(Do(F_bagsOf, {E2416->V[0], Get(E2416->V[0], A.who_)}), A.map_, {P->bagWeight_})}), FVal(1.)}), Fn(F_fn_839, E2416), Do(F_icon, {V(A.plus_), V(A.s_)}), Send(bag_, A.map_, {Fn(F_fn_841, E2416)}), Send(Do(F_all, {V(A.fact_)}), A.map_, {Fn(F_fn_844, E2416)}), ((Truthy(LenN(live_)) || Truthy(LenN(quests_))) ? Do(F_html, {Tpl(268), Send(live_, A.map_, {Fn(F_fn_847, E2416)}), Send(quests_, A.map_, {Fn(F_fn_851, E2416)})}) : Null), P->SayNum_, Get(E2416->V[0], A.day_), Fn(F_fn_852, E2416), P->Slider_, Get(E2416->V[0], A.hour_), FVal(0.), FVal(23.75), FVal(0.25), Fn(F_fn_854, E2416), Do(F_clock, {FVal((Num(Get(E2416->V[0], A.hour_)) * 60.))}), P->Seg_, Get(E2416->V[0], A.view_), Fn(F_fn_856, E2416), Arr({Arr({V(A.host_), V(A.Host_), Null, V(K[2420])}), Arr({V(A.guest_), V(A.Guest_), Null, V(K[2421])})})});
}

/* setWorld, line 2868 */
FVal F_setWorld(const FCall& C)
{
	const FVal& fn_ = C[0];
	FVal w_ = Do(F_clone, {Get(P->S_, A.world_)});
	Call(fn_, {w_});
	Put(P->S_, A.world_, w_);
	Do(F_redrawAll, {});
	return FVal();
}

/* act, line 2886 */
static FVal F_act_55(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(Get(P->S_, A.ui_), A.module_, Get(P0->V[0], A.id_));
	Do(F_saveLayout, {});
	Do(F_redrawAll, {});
	return FVal();
}

/* line 2886 */
static FVal F_fn_858(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2452 = NewEnv(P0, 1);
	E2452->V[0] = C[0];
	return Obj({{A.label_, (Add(V(K[2422]), Get(E2452->V[0], A.title_)))}, {A.icon_, Get(E2452->V[0], A.icon_)}, {A.mod_, Get(E2452->V[0], A.id_)}, {A.act_, Fn(F_act_55, E2452)}});
}

/* line 2886 */
static FVal F_fn_859(const FCall& C)
{
	const FVal& k_ = C[0];
	return (!Truthy(Get(k_, A.hidden_)) ? Send(Get(P->D_, A.has_), A.has_, {Get(GetAt(P->LAY_, Get(k_, A.kind_)), A.t_)}) : FVal(false));
}

/* line 2886 */
static FVal F_fn_861(const FCall& C)
{
	FVal T1;
	return (T1 = Send(W.document_, A.getElementById_, {V(A.title_)}), IsNil(T1) ? FVal() : Send(T1, A.select_, {}));
}

/* act, line 2886 */
static FVal F_act_56(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal r_ = Do(F_createRecord, {Get(P0->V[0], A.kind_), (Add(V(K[2210]), Get(P0->V[0], A.one_)))});
	if (Truthy(r_))
	{
		Do(F_go, {Get(P0->V[0], A.kind_), Get(r_, A.id_)});
		Call(W.setTimeout_, {Fn(F_fn_861, P0), FVal(40.)});
	}
	return FVal();
}

/* line 2886 */
static FVal F_fn_860(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2455 = NewEnv(P0, 1);
	E2455->V[0] = C[0];
	return Obj({{A.label_, (Add(V(K[2210]), Get(E2455->V[0], A.one_)))}, {A.icon_, V(A.plus_)}, {A.mod_, Get(E2455->V[0], A.mod_)}, {A.act_, Fn(F_act_56, E2455)}});
}

/* act, line 2887 */
static FVal F_act_57(const FCall& C)
{
	Put(P->S_, A.sheet_, Obj({{A.type_, V(A.review_)}}));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 2887 */
static FVal F_fn_862(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal((!Is(x_, K[192]) && !Truthy(Get(x_, A.disabled_))));
}

/* act, line 2888 */
static FVal F_act_58(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_duplicate, {Get(P0->V[0], A.kind_), Get(P0->V[0], A.id_)});
}

/* act, line 2888 */
static FVal F_act_59(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_removeRecord, {Get(P0->V[0], A.kind_), Get(P0->V[0], A.id_)});
}

/* commands, line 2885 */
FVal F_commands(const FCall& C)
{
	FEnvPtr E2451 = NewEnv(nullptr, 1);
	E2451->V[0] = Do(F_current, {});
	FVal list_ = FArrB().Spread(Send(P->MODULES_, A.map_, {Fn(F_fn_858, E2451)})).Spread(Send(Send(Values(P->KINDS_), A.filter_, {Fn(F_fn_859, E2451)}), A.map_, {Fn(F_fn_860, E2451)})).Add(Obj({{A.label_, V(K[2423])}, {A.icon_, V(A.check_)}, {A.act_, Fn(F_act_57, E2451)}})).Add(Obj({{A.label_, V(K[2424])}, {A.icon_, V(A.refresh_)}, {A.act_, P->resetWorld_}})).Spread(Send(Do(F_databaseMenu, {}), A.filter_, {Fn(F_fn_862, E2451)})).End();
	if ((!Is(Get(Get(P->S_, A.ui_), A.module_), A.home_) && Truthy(E2451->V[0])))
	{
		Send(list_, A.unshift_, {Obj({{A.label_, (Add(V(K[1219]), Get(Get(E2451->V[0], A.r_), A.title_)))}, {A.icon_, V(A.copy_)}, {A.key_, V(K[2286])}, {A.act_, Fn(F_act_58, E2451)}}), Obj({{A.label_, (Add(V(K[1220]), Get(Get(E2451->V[0], A.r_), A.title_)))}, {A.icon_, V(A.trash_)}, {A.act_, Fn(F_act_59, E2451)}})});
	}
	return list_;
}

/* walk, line 2893 */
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

/* deepHits, line 2891 */
FVal F_deepHits(const FCall& C)
{
	FEnvPtr E2463 = NewEnv(nullptr, 3);
	E2463->V[0] = C[0];
	E2463->V[1] = C[1];
	if (IsUndef(E2463->V[1])) E2463->V[1] = FVal(24.);
	E2463->V[2] = NewArr();
	for (FKeyIter Q1(P->KINDS_); Q1.Next();)
	{
		FEnvPtr E2464 = NewEnv(E2463, 1);
		E2464->V[0] = Q1.Value;
		{
			if (!Truthy(Get(GetAt(P->KINDS_, E2464->V[0]), A.hidden_)))
			{
				for (FIter Q2(Do(F_all, {E2464->V[0]})); Q2.Next();)
				{
					FEnvPtr E2465 = NewEnv(E2464, 1);
					E2465->V[0] = Q2.Value;
					Call(Fn(F_walk_9, E2465), {E2465->V[0], V(K[5])});
				}
			}
		}
	}
	return E2463->V[2];
}

/* close, line 2898 */
static FVal F_close_2(const FCall& C)
{
	Put(P->S_, A.palette_, Null);
	Do(F_redrawAll, {});
	return FVal();
}

/* line 2898 */
static FVal F_fn_863(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	return Send(w_, A.startsWith_, {P0->V[4]});
}

/* score, line 2898 */
static FVal F_score_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal s_ = C[0];
	(s_ = Send(s_, A.toLowerCase_, {}));
	return FVal(((Same(s_, P0->V[4])) ? 0. : (Truthy(Send(s_, A.startsWith_, {P0->V[4]})) ? 1. : (Truthy(Send(Send(s_, A.split_, {Rx(49)}), A.some_, {Fn(F_fn_863, P0)})) ? 2. : (Truthy(Send(s_, A.includes_, {P0->V[4]})) ? 3. : 9.)))));
}

/* line 2899 */
static FVal F_fn_864(const FCall& C)
{
	const FVal& k_ = C[0];
	return FVal(!Truthy(Get(GetAt(P->KINDS_, k_), A.hidden_)));
}

/* line 2899 */
static FVal F_fn_866(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& r_ = C[0];
	return Obj({{A.k_, P0->V[0]}, {A.r_, r_}, {A.s_, FVal((Truthy(P1->V[4]) ? JsMin({Num(Call(P1->V[6], {Get(r_, A.title_)})), Num((Add(Call(P1->V[6], {Get(r_, A.id_)}), FVal(0.5))))}) : (Truthy(Do(F_isChanged, {P0->V[0], Get(r_, A.id_)})) ? 1. : 9.)))}});
}

/* line 2899 */
static FVal F_fn_865(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2475 = NewEnv(P0, 1);
	E2475->V[0] = C[0];
	return Send(Do(F_all, {E2475->V[0]}), A.map_, {Fn(F_fn_866, E2475)});
}

/* line 2899 */
static FVal F_fn_867(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal((Lt(Get(x_, A.s_), 9.)));
}

/* line 2899 */
static FVal F_fn_868(const FCall& C)
{
	FVal T1;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return (T1 = FVal((Num(Get(a_, A.s_)) - Num(Get(b_, A.s_)))), Truthy(T1) ? T1 : Send(Get(Get(a_, A.r_), A.title_), A.localeCompare_, {Get(Get(b_, A.r_), A.title_)}));
}

/* line 2899 */
static FVal F_fn_869(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return FVal((!Truthy(P0->V[4]) || (Lt(Call(P0->V[6], {Get(c_, A.label_)}), 9.))));
}

/* line 2900 */
static FVal F_fn_871(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {Get(P0->V[0], A.k_), Get(Get(P0->V[0], A.r_), A.id_)});
}

/* line 2900 */
static FVal F_fn_870(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2480 = NewEnv(P0, 1);
	E2480->V[0] = C[0];
	return Fn(F_fn_871, E2480);
}

/* line 2900 */
static FVal F_fn_872(const FCall& C)
{
	const FVal& c_ = C[0];
	return Get(c_, A.act_);
}

/* line 2900 */
static FVal F_fn_874(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	Put(Get(Get(P->S_, A.ui_), A.st_), (Add((Add((Add(V(K[2371]), Get(P0->V[0], A.k_))), V(K[31]))), Get(Get(P0->V[0], A.r_), A.id_))), Get(P0->V[0], A.path_));
	(T1 = GetAt(P->STUDIO_, Get(GetAt(P->KINDS_, Get(P0->V[0], A.k_)), A.mod_)), IsNil(T1) ? FVal() : (!CanSend(T1, A.reveal_) ? FVal() : Send(T1, A.reveal_, {Obj({{A.kind_, Get(P0->V[0], A.k_)}, {A.id_, Get(Get(P0->V[0], A.r_), A.id_)}, {A.path_, Get(P0->V[0], A.path_)}})})));
	Do(F_go, {Get(P0->V[0], A.k_), Get(Get(P0->V[0], A.r_), A.id_), Get(P0->V[0], A.path_)});
	return FVal();
}

/* line 2900 */
static FVal F_fn_873(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2483 = NewEnv(P0, 1);
	E2483->V[0] = C[0];
	return Fn(F_fn_874, E2483);
}

/* run, line 2900 */
static FVal F_run_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& i_ = C[0];
	Call(P0->V[5], {});
	(T1 = GetAt(P0->V[9], i_), IsNil(T1) ? FVal() : Call(T1, {}));
	return FVal();
}

/* line 2901 */
static FVal F_fn_875(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	(T1 = Get(P0->V[3], A.current_), IsNil(T1) ? FVal() : (T2 = Send(T1, A.querySelector_, {V(K[259])}), IsNil(T2) ? FVal() : Send(T2, A.scrollIntoView_, {Obj({{A.block_, V(A.nearest_)}})})));
	return FVal();
}

/* onPointerMove, line 2902 */
static FVal F_onPointerMove_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return ((!Same(P0->V[0], P1->V[1])) ? Call(P1->V[2], {P0->V[0]}) : FVal(false));
}

/* onClick, line 2902 */
static FVal F_onClick_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[10], {P0->V[0]});
}

/* hit, line 2902 */
static FVal F_hit_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2487 = NewEnv(P0, 1);
	E2487->V[0] = C[0];
	return Obj({{A.class_, Do(F_cx, {V(A.it_), ((Same(E2487->V[0], P0->V[1])) ? V(A.at_) : FVal(false))})}, {A.onPointerMove_, Fn(F_onPointerMove_1, E2487)}, {A.onClick_, Fn(F_onClick_1, E2487)}});
}

/* line 2903 */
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

/* line 2903 */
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

/* line 2904 */
static FVal F_fn_879(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(P0->V[0], A.focus_, {});
}

/* line 2904 */
static FVal F_fn_878(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2495 = NewEnv(P0, 1);
	E2495->V[0] = C[0];
	if ((Truthy(E2495->V[0]) && !Truthy(Get(E2495->V[0], A._f_))))
	{
		Put(E2495->V[0], A._f_, FVal(1.));
		Call(W.setTimeout_, {Fn(F_fn_879, E2495)});
	}
	return FVal();
}

/* line 2904 */
static FVal F_fn_880(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	Call(P0->V[0], {Get(Get(e_, A.target_), A.value_)});
	Call(P0->V[2], {FVal(0.)});
	return FVal();
}

/* line 2905 */
static FVal F_fn_881(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[3], A.current_, el_);
}

/* line 2905 */
static FVal F_fn_882(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(273), (Add(Get(x_, A.k_), Get(Get(x_, A.r_), A.id_))), Get(GetAt(P->KINDS_, Get(x_, A.k_)), A.mod_), Call(P0->V[11], {i_}), P->RecArt_, Get(x_, A.k_), Get(x_, A.r_), FVal(25.), Get(Get(x_, A.r_), A.title_), Get(Get(x_, A.r_), A.id_), Do(F_title, {Get(GetAt(P->KINDS_, Get(x_, A.k_)), A.one_)})});
}

/* line 2906 */
static FVal F_fn_883(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& c_ = C[0];
	const FVal& j_ = C[1];
	return Do(F_html, {Tpl(275), Get(c_, A.label_), Get(c_, A.mod_), Call(P0->V[11], {(Add(FVal(LenN(P0->V[7])), j_))}), Do(F_icon, {Get(c_, A.icon_)}), Get(c_, A.label_), (T1 = Get(c_, A.key_), Truthy(T1) ? Do(F_html, {Tpl(276), Get(c_, A.key_)}) : T1)});
}

/* line 2907 */
static FVal F_fn_884(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& x_ = C[0];
	const FVal& j_ = C[1];
	FVal i_ = Send(Send(Get(x_, A.text_), A.toLowerCase_, {}), A.indexOf_, {P0->V[4]});
	return Do(F_html, {Tpl(278), (Add((Add(Get(x_, A.k_), Get(Get(x_, A.r_), A.id_))), Get(x_, A.path_))), Get(GetAt(P->KINDS_, Get(x_, A.k_)), A.mod_), Call(P0->V[11], {(Add(FVal((LenN(P0->V[7]) + LenN(P0->V[8]))), j_))}), Do(F_icon, {Get(GetAt(P->KINDS_, Get(x_, A.k_)), A.icon_)}), (T1 = Get(x_, A.text_), Send(T1, A.slice_, {FVal(JsMax({0., (Num(i_) - 30.)})), i_})), Send(Get(x_, A.text_), A.slice_, {i_, (Add(i_, FVal(LenN(P0->V[4]))))}), Send(Get(x_, A.text_), A.slice_, {(Add(i_, FVal(LenN(P0->V[4])))), (Add(i_, FVal(90.)))}), Get(Get(x_, A.r_), A.title_), Do(F_pathLabel, {Get(x_, A.r_), Get(x_, A.path_)})});
}

/* Palette, line 2896 */
FVal F_Palette(const FCall& C)
{
	FEnvPtr E2470 = NewEnv(nullptr, 12);
	const FVal Q1 = Do(F_useState, {Get(Get(P->S_, A.palette_), A.q_)});
	const FVal Q2 = AsList(Q1);
	FVal q_ = ItemAt(Q2, 0);
	E2470->V[0] = ItemAt(Q2, 1);
	const FVal Q3 = Do(F_useState, {FVal(0.)});
	const FVal Q4 = AsList(Q3);
	E2470->V[1] = ItemAt(Q4, 0);
	E2470->V[2] = ItemAt(Q4, 1);
	E2470->V[3] = Do(F_useRef, {Null});
	FVal n_ = Send(Send(q_, A.trim_, {}), A.toLowerCase_, {});
	FVal only_ = Send(n_, A.startsWith_, {V(K[19])});
	E2470->V[4] = (Truthy(only_) ? Send(Send(n_, A.slice_, {FVal(1.)}), A.trim_, {}) : n_);
	E2470->V[5] = Fn(F_close_2, E2470);
	E2470->V[6] = Fn(F_score_1, E2470);
	E2470->V[7] = (Truthy(only_) ? NewArr() : Send(Send(Send(Send(Send(Keys(P->KINDS_), A.filter_, {Fn(F_fn_864, E2470)}), A.flatMap_, {Fn(F_fn_865, E2470)}), A.filter_, {Fn(F_fn_867, E2470)}), A.sort_, {Fn(F_fn_868, E2470)}), A.slice_, {FVal(0.), FVal((Truthy(E2470->V[4]) ? 12. : 6.))}));
	E2470->V[8] = Send(Send(Do(F_commands, {}), A.filter_, {Fn(F_fn_869, E2470)}), A.slice_, {FVal(0.), FVal((Truthy(E2470->V[4]) ? 8. : (Truthy(only_) ? 40. : 7.)))});
	FVal text_ = ((!Truthy(only_) && (LenN(E2470->V[4]) > 2.)) ? Do(F_deepHits, {E2470->V[4]}) : NewArr());
	E2470->V[9] = FArrB().Spread(Send(E2470->V[7], A.map_, {Fn(F_fn_870, E2470)})).Spread(Send(E2470->V[8], A.map_, {Fn(F_fn_872, E2470)})).Spread(Send(text_, A.map_, {Fn(F_fn_873, E2470)})).End();
	E2470->V[10] = Fn(F_run_5, E2470);
	Do(F_useEffect, {Fn(F_fn_875, E2470), Arr({E2470->V[1]})});
	E2470->V[11] = Fn(F_hit_1, E2470);
	return Do(F_html, {Tpl(271), Fn(F_fn_876, E2470), Fn(F_fn_877, E2470), Do(F_icon, {V(A.search_)}), q_, Fn(F_fn_878, E2470), Fn(F_fn_880, E2470), Fn(F_fn_881, E2470), (Truthy(LenN(E2470->V[7])) ? Do(F_html, {Tpl(272), (Truthy(E2470->V[4]) ? V(A.Records_) : V(K[2428]))}) : Null), Send(E2470->V[7], A.map_, {Fn(F_fn_882, E2470)}), (Truthy(LenN(E2470->V[8])) ? Do(F_html, {Tpl(274)}) : Null), Send(E2470->V[8], A.map_, {Fn(F_fn_883, E2470)}), (Truthy(LenN(text_)) ? Do(F_html, {Tpl(277)}) : Null), Send(text_, A.map_, {Fn(F_fn_884, E2470)}), (!Truthy(LenN(E2470->V[9])) ? Do(F_html, {Tpl(279), q_}) : FVal(false))});
}

/* pathLabel, line 2911 */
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
	return Send(out_, A.join_, {V(K[1469])});
}

/* openPalette, line 2884 */
FVal F_openPalette(const FCall& C)
{
	const FVal& q_ = C[0];
	Do(F_closePops, {});
	Put(P->S_, A.palette_, Obj({{A.q_, (Truthy(q_) ? q_ : V(K[5]))}}));
	Do(F_redrawAll, {});
	return FVal();
}

/* close, line 2919 */
static FVal F_close_3(const FCall& C)
{
	Put(P->S_, A.sheet_, Null);
	Do(F_redrawAll, {});
	return FVal();
}

/* line 2920 */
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

/* Sheet, line 2918 */
FVal F_Sheet(const FCall& C)
{
	FEnvPtr E2507 = NewEnv(nullptr, 1);
	FVal s_ = Get(P->S_, A.sheet_);
	E2507->V[0] = Fn(F_close_3, E2507);
	FVal B_ = GetAt(P->SHEETS_, Get(s_, A.type_));
	return Do(F_html, {Tpl(280), Fn(F_fn_885, E2507), B_, s_, E2507->V[0]});
}

/* line 2957 */
static FVal F_fn_887(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return ((!Truthy(Get(GetAt(P->KINDS_, Get(c_, A.kind_)), A.hidden_)) || Is(Get(c_, A.kind_), A.loc_)) ? FVal(true) : P0->V[3]);
}

/* line 2957 */
static FVal F_fn_886(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(Do(F_changes, {(Truthy(P0->V[3]) ? Get(P->S_, A.base_) : Get(P->S_, A.db_)), P0->V[2]}), A.filter_, {Fn(F_fn_887, P0)});
}

/* line 2957 */
static FVal F_fn_889(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& c_ = C[0];
	FVal mine_ = Do(F_rec, {Get(c_, A.kind_), Get(c_, A.id_)});
	FVal clash_ = (T1 = (Truthy(P0->V[3]) ? FVal(!Truthy(Do(F_sameRows, {Get(c_, A.kind_), mine_, Get(c_, A.from_)}))) : P0->V[3]), Truthy(T1) ? FVal(!Truthy(Do(F_sameRows, {Get(c_, A.kind_), mine_, Get(c_, A.to_)}))) : T1);
	return Arr({(Add((Add(Get(c_, A.kind_), V(K[31]))), Get(c_, A.id_))), (Truthy(clash_) ? Null : P0->V[3])});
}

/* line 2957 */
static FVal F_fn_888(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return FromEntries(Send(P0->V[4], A.map_, {Fn(F_fn_889, P0)}));
}

/* line 2957 */
static FVal F_fn_890(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return FVal(IsNull(GetAt(P0->V[5], (Add((Add(Get(c_, A.kind_), V(K[31]))), Get(c_, A.id_))))));
}

/* line 2957 */
static FVal F_fn_891(const FCall& C)
{
	const FVal& v_ = C[0];
	return FVal((Same(v_, FVal(true))));
}

/* merge, line 2958 */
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

/* done, line 2959 */
static FVal F_done_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	if (((Truthy(P0->V[7]) && !Truthy(Do(F_edit, {(Truthy(P0->V[3]) ? V(K[2446]) : (Add((Add((Add(V(K[2447]), Do(F_plural, {P0->V[7], V(A.record_)}))), V(K[2448]))), Get(P0->V[0], A.name_)))), P0->V[8]}))) && !Truthy(P0->V[3])))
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
		Do(F_toast, {(Add(Do(F_plural, {P0->V[7], V(A.record_)}), V(K[2449])))});
	}
	return FVal();
}

/* line 2960 */
static FVal F_fn_893(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return Arr({(Add((Add(Get(c_, A.kind_), V(K[31]))), Get(c_, A.id_))), FVal((Lt(P0->V[7], LenN(P0->V[4]))))});
}

/* line 2960 */
static FVal F_fn_892(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[6], {FromEntries(Send(P0->V[4], A.map_, {Fn(F_fn_893, P0)}))});
}

/* line 2960 */
static FVal F_fn_894(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[1], {});
	Await(Do(F_rebase, {Get(P0->V[0], A.disk_), Null}));
	Do(F_toast, {V(K[2466])});
	return FVal();
}

/* line 2961 */
static FVal F_fn_896(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& f_ = C[0];
	FVal mine_ = (Truthy(P1->V[3]) ? Do(F_getAt, {Do(F_rec, {Get(P0->V[0], A.kind_), Get(P0->V[0], A.id_)}), Get(f_, A.path_)}) : FVal());
	FVal both_ = (T1 = (Truthy(P1->V[3]) ? FVal(!Truthy(Do(F_same, {mine_, Get(f_, A.from_)}))) : P1->V[3]), Truthy(T1) ? FVal(!Truthy(Do(F_same, {mine_, Get(f_, A.to_)}))) : T1);
	return Do(F_html, {Tpl(289), Get(f_, A.path_), Do(F_pathLabel, {Get(P0->V[0], A.to_), Get(f_, A.path_)}), Do(F_showVal, {Get(f_, A.from_)}), Do(F_showVal, {Get(f_, A.to_)}), (Truthy(both_) ? Do(F_html, {Tpl(290), Do(F_showVal, {mine_})}) : both_)});
}

/* line 2961 */
static FVal F_fn_897(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return Call(P1->V[6], {FObjB().Spread(P1->V[5]).SetAt(P0->V[1], v_).End()});
}

/* line 2961 */
static FVal F_fn_895(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2574 = NewEnv(P0, 2);
	E2574->V[0] = C[0];
	E2574->V[1] = (Add((Add(Get(E2574->V[0], A.kind_), V(K[31]))), Get(E2574->V[0], A.id_)));
	FVal r_ = (T1 = Get(E2574->V[0], A.to_), Truthy(T1) ? T1 : Get(E2574->V[0], A.from_));
	return Do(F_html, {Tpl(287), E2574->V[1], Get(GetAt(P->KINDS_, Get(E2574->V[0], A.kind_)), A.mod_), P->RecArt_, Get(E2574->V[0], A.kind_), r_, FVal(22.), Get(r_, A.title_), (Is(Get(E2574->V[0], A.op_), A.edited_) ? Do(F_html, {Tpl(288), Send(Send(Get(E2574->V[0], A.fields_), A.slice_, {FVal(0.), FVal(4.)}), A.map_, {Fn(F_fn_896, E2574)}), ((LenN(Get(E2574->V[0], A.fields_)) > 4.) ? Do(F_html, {Tpl(291), FVal((LenN(Get(E2574->V[0], A.fields_)) - 4.))}) : FVal(false))}) : Do(F_html, {Tpl(292), (Is(Get(E2574->V[0], A.op_), A.added_) ? V(A.ok_) : V(A.bad_)), (Truthy(P0->V[3]) ? Get(E2574->V[0], A.op_) : (Is(Get(E2574->V[0], A.op_), A.added_) ? V(K[2487]) : V(K[2488])))})), P->Seg_, GetAt(P0->V[5], E2574->V[1]), Fn(F_fn_897, E2574), Arr({Arr({FVal(true), (Truthy(P0->V[3]) ? V(A.Theirs_) : V(K[2489]))}), Arr({FVal(false), (Truthy(P0->V[3]) ? V(A.Mine_) : V(K[2490]))})})});
}

/* ImportSheet, line 2956 */
FVal F_ImportSheet(const FCall& C)
{
	FEnvPtr E2557 = NewEnv(nullptr, 9);
	const FVal Q1 = C[0];
	E2557->V[0] = Get(Q1, A.s_);
	E2557->V[1] = Get(Q1, A.close_);
	E2557->V[2] = Get(Get(E2557->V[0], A.pack_), A.data_);
	E2557->V[3] = FVal(!!Truthy(Get(E2557->V[0], A.disk_)));
	E2557->V[4] = Do(F_useMemo, {Fn(F_fn_886, E2557), Arr({Get(E2557->V[0], A.pack_)})});
	const FVal Q2 = Do(F_useState, {Fn(F_fn_888, E2557)});
	const FVal Q3 = AsList(Q2);
	E2557->V[5] = ItemAt(Q3, 0);
	E2557->V[6] = ItemAt(Q3, 1);
	double open_ = LenN(Send(E2557->V[4], A.filter_, {Fn(F_fn_890, E2557)}));
	E2557->V[7] = FVal(LenN(Send(Values(E2557->V[5]), A.filter_, {Fn(F_fn_891, E2557)})));
	E2557->V[8] = Fn(F_merge_1, E2557);
	FVal done_ = Fn(F_done_1, E2557);
	return Do(F_html, {Tpl(281), P->SheetFrame_, (Truthy(E2557->V[3]) ? Cat({Get(E2557->V[0], A.name_), V(K[2454])}) : Cat({V(K[2455]), Get(E2557->V[0], A.name_)})), E2557->V[1], (Truthy(E2557->V[3]) ? V(K[2456]) : (Truthy(LenN(E2557->V[4])) ? Cat({Do(F_plural, {FVal(LenN(E2557->V[4])), V(A.record_)}), V(K[2457]), ((LenN(E2557->V[4]) == 1.) ? V(A.s_) : V(K[5])), V(K[2458])}) : V(K[5]))), ((!Truthy(E2557->V[3]) && Truthy(LenN(E2557->V[4]))) ? Do(F_html, {Tpl(282), Fn(F_fn_892, E2557), ((Lt(E2557->V[7], LenN(E2557->V[4]))) ? V(K[2460]) : V(K[2461]))}) : Null), Do(F_html, {Tpl(283), FVal((!!Truthy(open_) || (!Truthy(E2557->V[3]) && !Truthy(E2557->V[7])))), done_, (Truthy(E2557->V[3]) ? V(K[2463]) : (Add(V(K[2447]), Do(F_plural, {E2557->V[7], V(A.record_)})))), (Truthy(E2557->V[3]) ? Do(F_html, {Tpl(284), Fn(F_fn_894, E2557)}) : E2557->V[3]), (Truthy(open_) ? Do(F_html, {Tpl(285), Do(F_plural, {FVal(open_), V(A.record_)})}) : Null)}), (Truthy(LenN(E2557->V[4])) ? Do(F_html, {Tpl(286), (Truthy(E2557->V[3]) ? V(K[2472]) : V(K[2473])), Send(E2557->V[4], A.map_, {Fn(F_fn_895, E2557)})}) : Do(F_html, {Tpl(293)})), P->SheetFrame_});
}

/* line 2969 */
static FVal F_fn_898(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setLoc, {P0->V[0], P0->V[1], v_});
}

/* line 2969 */
static FVal F_fn_899(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setLoc, {P0->V[0], P0->V[1], Get(P0->V[2], A.to_)});
}

/* LocCell, line 2967 */
FVal F_LocCell(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E2589 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E2589->V[0] = Get(Q1, A.lang_);
	E2589->V[1] = Get(Q1, A.x_);
	E2589->V[2] = (T1 = Do(F_rec, {V(A.loc_), E2589->V[0]}), IsNil(T1) ? FVal() : GetAt(Get(T1, A.texts_), Get(E2589->V[1], A.key_)));
	FVal st_ = Do(F_locState, {E2589->V[0], E2589->V[1]});
	return Do(F_html, {Tpl(294), Cat({V(K[2496]), GetAt(Obj({{A.ok_, V(K[2497])}, {A.stale_, V(K[2498])}, {A.broken_, V(K[2499])}, {A.missing_, V(K[2500])}}), st_)}), GetAt(Obj({{A.ok_, V(K[2501])}, {A.stale_, (Add(V(K[2502]), (T2 = E2589->V[2], IsNil(T2) ? FVal() : Get(T2, A.from_))))}, {A.broken_, V(K[2503])}, {A.missing_, V(K[2504])}}), st_), P->Text_, (T4 = (T3 = E2589->V[2], IsNil(T3) ? FVal() : Get(T3, A.to_)), Truthy(T4) ? T4 : V(K[5])), Get(Do(F_rec, {V(A.loc_), E2589->V[0]}), A.title_), Fn(F_fn_898, E2589), (Is(st_, A.stale_) ? Do(F_html, {Tpl(295), Fn(F_fn_899, E2589), Do(F_icon, {V(A.check_)})}) : FVal(false))});
}

/* line 2972 */
static FVal F_fn_901(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& l_ = C[0];
	FVal st_ = Do(F_locState, {Get(l_, A.id_), P0->V[0]});
	return FVal((Is(P1->V[1], A.stale_) ? (Is(st_, A.stale_) || Is(st_, A.broken_)) : !Is(st_, A.ok_)));
}

/* line 2972 */
static FVal F_fn_900(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2593 = NewEnv(P0, 1);
	E2593->V[0] = C[0];
	return (T1 = (!Truthy(P0->V[4]) ? FVal(true) : Send(Send((Add((Add(Get(E2593->V[0], A.text_), V(K[6]))), Get(E2593->V[0], A.key_))), A.toLowerCase_, {}), A.includes_, {P0->V[4]})), Truthy(T1) ? (Is(P0->V[1], A.all_) ? FVal(true) : Send(P0->V[2], A.some_, {Fn(F_fn_901, E2593)})) : T1);
}

/* line 2973 */
static FVal F_fn_903(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal(Is(Do(F_locState, {Get(P0->V[0], A.id_), x_}), A.ok_));
}

/* line 2973 */
static FVal F_fn_902(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2595 = NewEnv(P0, 1);
	E2595->V[0] = C[0];
	return Cat({Get(E2595->V[0], A.title_), V(K[6]), Do(F_pct, {FVal((LenN(Send(P0->V[3], A.filter_, {Fn(F_fn_903, E2595)})) / Num((T1 = FVal(LenN(P0->V[3])), Truthy(T1) ? T1 : FVal(1.))))), FVal(0.)})});
}

/* line 2973 */
static FVal F_fn_904(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Call(P0->V[0], {Get(Get(e_, A.target_), A.value_)});
}

/* line 2973 */
static FVal F_fn_905(const FCall& C)
{
	const FVal& l_ = C[0];
	return Do(F_html, {Tpl(298), Get(l_, A.id_), Get(l_, A.title_)});
}

/* line 2973 */
static FVal F_fn_907(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	(T1 = GetAt(P->STUDIO_, Get(GetAt(P->KINDS_, Get(P0->V[0], A.k_)), A.mod_)), IsNil(T1) ? FVal() : (!CanSend(T1, A.reveal_) ? FVal() : Send(T1, A.reveal_, {Obj({{A.kind_, Get(P0->V[0], A.k_)}, {A.id_, Get(P0->V[0], A.id_)}, {A.path_, Get(P0->V[0], A.path_)}})})));
	Do(F_go, {Get(P0->V[0], A.k_), Get(P0->V[0], A.id_), Get(P0->V[0], A.path_)});
	return FVal();
}

/* line 2973 */
static FVal F_fn_908(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return Do(F_html, {Tpl(300), Get(l_, A.id_), P->LocCell_, Get(l_, A.id_), P0->V[0]});
}

/* line 2973 */
static FVal F_fn_906(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2599 = NewEnv(P0, 1);
	E2599->V[0] = C[0];
	return Do(F_html, {Tpl(299), Get(E2599->V[0], A.key_), Get(GetAt(P->KINDS_, Get(E2599->V[0], A.k_)), A.mod_), Fn(F_fn_907, E2599), Do(F_icon, {Get(GetAt(P->KINDS_, Get(E2599->V[0], A.k_)), A.icon_), V(A.s_)}), Get(E2599->V[0], A.text_), Send(P0->V[2], A.map_, {Fn(F_fn_908, E2599)})});
}

/* LanguagesSheet, line 2971 */
FVal F_LanguagesSheet(const FCall& C)
{
	FVal T1;
	FEnvPtr E2592 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	FVal s_ = Get(Q1, A.s_);
	FVal close_ = Get(Q1, A.close_);
	const FVal Q2 = Do(F_useState, {(T1 = Get(s_, A.q_), Truthy(T1) ? T1 : V(K[5]))});
	const FVal Q3 = AsList(Q2);
	FVal q_ = ItemAt(Q3, 0);
	E2592->V[0] = ItemAt(Q3, 1);
	const FVal Q4 = Do(F_useState, {(Truthy(Get(s_, A.q_)) ? V(A.all_) : V(A.open_))});
	const FVal Q5 = AsList(Q4);
	E2592->V[1] = ItemAt(Q5, 0);
	FVal setF_ = ItemAt(Q5, 1);
	E2592->V[2] = Do(F_all, {V(A.loc_)});
	E2592->V[3] = Do(F_allTexts, {});
	E2592->V[4] = Send(Send(q_, A.trim_, {}), A.toLowerCase_, {});
	FVal list_ = Send(Send(E2592->V[3], A.filter_, {Fn(F_fn_900, E2592)}), A.slice_, {FVal(0.), FVal(220.)});
	return Do(F_html, {Tpl(296), P->SheetFrame_, close_, Send(Send(E2592->V[2], A.map_, {Fn(F_fn_902, E2592)}), A.join_, {V(K[1469])}), Do(F_html, {Tpl(297), P->Seg_, E2592->V[1], setF_, Arr({Arr({V(A.open_), V(K[2512])}), Arr({V(A.stale_), V(K[2513])}), Arr({V(A.all_), V(A.All_)})}), Do(F_icon, {V(A.search_), V(A.s_)}), q_, Fn(F_fn_904, E2592)}), Send(E2592->V[2], A.map_, {Fn(F_fn_905, E2592)}), Send(list_, A.map_, {Fn(F_fn_906, E2592)}), (!Truthy(LenN(list_)) ? Do(F_html, {Tpl(301)}) : FVal(false)), P->SheetFrame_});
}

/* SheetFrame, line 2922 */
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
	return Do(F_html, {Tpl(302), Do(F_cx, {V(A.sheet_), (Truthy(small_) ? V(A.small_) : small_), (Truthy(tall_) ? V(A.tall_) : tall_)}), t_, t_, (Truthy(sub_) ? Do(F_html, {Tpl(303), sub_}) : sub_), tools_, close_, Do(F_icon, {V(A.x_)}), children_, (Truthy(foot_) ? Do(F_html, {Tpl(304), foot_}) : foot_)});
}

/* showVal, line 2923 */
FVal F_showVal(const FCall& C)
{
	const FVal& v_ = C[0];
	return ((IsUndef(v_) || IsNull(v_)) ? Do(F_html, {Tpl(305)}) : (IsType(v_, A.object_) ? JsonText(v_) : (IsType(v_, A.boolean_) ? (Truthy(v_) ? V(A.yes_) : V(A.no_)) : (IsType(v_, A.number_) ? Do(F_fmt, {v_, FVal(6.)}) : (Is(v_, K[5]) ? Do(F_html, {Tpl(306)}) : v_)))));
}

/* line 2926 */
static FVal F_fn_909(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same((Add((Add(Get(x_, A.kind_), V(K[31]))), Get(x_, A.id_))), P0->V[1])));
}

/* line 2927 */
static FVal F_fn_910(const FCall& C)
{
	const FVal& t_ = C[0];
	return Send(Rx(50), A.test_, {t_});
}

/* line 2927 */
static FVal F_fn_911(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[0], {});
	Do(F_saveFile, {});
	return FVal();
}

/* line 2927 */
static FVal F_fn_912(const FCall& C)
{
	return Do(N_download, {(Add(Send(Get(P->D_, A.name_), A.replace_, {Rx(51), V(K[5])}), V(K[2543]))), (Add((Add(V(K[2544]), Do(F_patchText, {}))), V(K[2545]))), V(K[2546])});
}

/* line 2928 */
static FVal F_fn_913(const FCall& C)
{
	const FVal& t_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(312), i_, Do(F_sqlPaint, {t_})});
}

/* line 2928 */
static FVal F_fn_915(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[2], {(Add((Add(Get(P0->V[0], A.kind_), V(K[31]))), Get(P0->V[0], A.id_)))});
}

/* line 2928 */
static FVal F_fn_914(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E2518 = NewEnv(P0, 1);
	E2518->V[0] = C[0];
	return Do(F_html, {Tpl(314), (Add(Get(E2518->V[0], A.kind_), Get(E2518->V[0], A.id_))), Get(GetAt(P->KINDS_, Get(E2518->V[0], A.kind_)), A.mod_), ToText(FVal((Same(E2518->V[0], P0->V[3])))), Fn(F_fn_915, E2518), P->RecArt_, Get(E2518->V[0], A.kind_), (T1 = Get(E2518->V[0], A.to_), Truthy(T1) ? T1 : Get(E2518->V[0], A.from_)), FVal(24.), Get((T2 = Get(E2518->V[0], A.to_), Truthy(T2) ? T2 : Get(E2518->V[0], A.from_)), A.title_), Do(F_title, {Get(GetAt(P->KINDS_, Get(E2518->V[0], A.kind_)), A.one_)}), (Is(Get(E2518->V[0], A.op_), A.edited_) ? Do(F_plural, {FVal(LenN(Get(E2518->V[0], A.fields_))), V(A.field_)}) : Get(E2518->V[0], A.op_)), (Is(Get(E2518->V[0], A.op_), A.added_) ? V(A.ok_) : (Is(Get(E2518->V[0], A.op_), A.removed_) ? V(A.bad_) : V(A.gold_))), Do(F_icon, {(Is(Get(E2518->V[0], A.op_), A.added_) ? V(A.plus_) : (Is(Get(E2518->V[0], A.op_), A.removed_) ? V(A.minus_) : V(A.pen_))), V(A.s_)})});
}

/* line 2929 */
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

/* line 2929 */
static FVal F_fn_916(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	return Do(F_edit, {(Add((Is(Get(P0->V[3], A.op_), A.added_) ? V(K[2562]) : V(K[2291])), Get((T1 = Get(P0->V[3], A.to_), Truthy(T1) ? T1 : Get(P0->V[3], A.from_)), A.title_))), Fn(F_fn_917, P0)});
}

/* line 2929 */
static FVal F_fn_918(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {Get(P0->V[3], A.kind_), Get(P0->V[3], A.id_)});
}

/* line 2930 */
static FVal F_fn_919(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& f_ = C[0];
	return Do(F_html, {Tpl(318), Get(f_, A.path_), Do(F_pathLabel, {Get(P0->V[3], A.to_), Get(f_, A.path_)}), Do(F_showVal, {Get(f_, A.from_)}), Do(F_showVal, {Get(f_, A.to_)})});
}

/* review, line 2925 */
static FVal F_review_1(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E2512 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	FVal s_ = Get(Q1, A.s_);
	E2512->V[0] = Get(Q1, A.close_);
	FVal list_ = Do(F_changes, {});
	const FVal Q2 = Do(F_useState, {(T1 = Get(s_, A.at_), Truthy(T1) ? T1 : (Truthy(GetAt(list_, 0.)) ? (Add((Add(Get(GetAt(list_, 0.), A.kind_), V(K[31]))), Get(GetAt(list_, 0.), A.id_))) : Null))});
	const FVal Q3 = AsList(Q2);
	E2512->V[1] = ItemAt(Q3, 0);
	E2512->V[2] = ItemAt(Q3, 1);
	const FVal Q4 = Do(F_useState, {FVal(false)});
	const FVal Q5 = AsList(Q4);
	FVal sql_ = ItemAt(Q5, 0);
	FVal setSql_ = ItemAt(Q5, 1);
	E2512->V[3] = (T2 = Send(list_, A.find_, {Fn(F_fn_909, E2512)}), Truthy(T2) ? T2 : GetAt(list_, 0.));
	double any_ = (LenN(list_) + LenN(Get(P->D_, A.added_)));
	FVal hid_ = (Truthy(E2512->V[3]) ? Get(GetAt(P->KINDS_, Get(E2512->V[3], A.kind_)), A.hidden_) : E2512->V[3]);
	return Do(F_html, {Tpl(307), P->SheetFrame_, (Truthy(any_) ? Cat({Do(F_plural, {FVal(LenN(list_)), V(A.record_)}), V(K[2457]), ((LenN(list_) == 1.) ? V(A.s_) : V(K[5])), V(K[2448]), Get(P->D_, A.name_), V(K[10]), (Truthy(LenN(Get(P->D_, A.added_))) ? Cat({V(K[6]), Do(F_plural, {FVal(LenN(Send(Get(P->D_, A.added_), A.filter_, {Fn(F_fn_910, E2512)}))), V(A.table_)}), V(K[2535])}) : V(K[5]))}) : Cat({V(K[2536]), Get(P->D_, A.name_), V(K[10])})), E2512->V[0], (Truthy(any_) ? Do(F_html, {Tpl(308), P->Seg_, sql_, setSql_, Arr({Arr({FVal(false), V(A.Fields_)}), Arr({FVal(true), V(A.SQL_)})})}) : Null), Do(F_html, {Tpl(309), FVal(!Truthy(any_)), Fn(F_fn_911, E2512), Do(F_icon, {V(A.save_)}), (Truthy(Get(P->D_, A.handle_)) ? (Add(V(K[2541]), Get(P->D_, A.name_))) : V(K[2542])), FVal(!Truthy(any_)), Fn(F_fn_912, E2512), Do(F_icon, {V(A.down2_)}), FVal(!Truthy(any_)), P->discardAll_, Do(F_icon, {V(A.undo_)}), (Truthy(Get(Get(P->D_, A.refused_), A.size_)) ? V(A.bad_) : V(A.dim_)), (Truthy(Get(Get(P->D_, A.refused_), A.size_)) ? Cat({Do(F_plural, {Get(Get(P->D_, A.refused_), A.size_), V(A.record_)}), V(K[2547]), ((Same(Get(Get(P->D_, A.refused_), A.size_), FVal(1.))) ? V(K[2548]) : V(K[2549])), V(K[2550])}) : (Truthy(any_) ? Do(F_plural, {FVal((LenN(Do(F_patchStatements, {})) + LenN(Get(P->D_, A.added_)))), V(A.statement_)}) : V(K[5])))}), (!Truthy(any_) ? Do(F_html, {Tpl(310)}) : ((Truthy(sql_) || !Truthy(E2512->V[3])) ? Do(F_html, {Tpl(311), Send(Send(Do(F_patchText, {}), A.split_, {V(K[1210])}), A.map_, {Fn(F_fn_913, E2512)})}) : Do(F_html, {Tpl(313), Send(list_, A.map_, {Fn(F_fn_914, E2512)}), Get(GetAt(P->KINDS_, Get(E2512->V[3], A.kind_)), A.mod_), Get((T3 = Get(E2512->V[3], A.to_), Truthy(T3) ? T3 : Get(E2512->V[3], A.from_)), A.title_), Get(GetAt(P->KINDS_, Get(E2512->V[3], A.kind_)), A.one_), Fn(F_fn_916, E2512), Do(F_icon, {V(A.undo_)}), (Is(Get(E2512->V[3], A.op_), A.added_) ? V(K[2563]) : V(K[2564])), (T5 = (T4 = Get(E2512->V[3], A.to_), Truthy(T4) ? FVal(!Truthy(hid_)) : T4), Truthy(T5) ? Do(F_html, {Tpl(315), Fn(F_fn_918, E2512), Do(F_icon, {V(A.open_)})}) : T5), (!Is(Get(E2512->V[3], A.op_), A.edited_) ? Do(F_html, {Tpl(316), (Is(Get(E2512->V[3], A.op_), A.added_) ? V(A.ok_) : V(A.bad_)), Get(GetAt(P->KINDS_, Get(E2512->V[3], A.kind_)), A.one_), Get(E2512->V[3], A.op_)}) : Do(F_html, {Tpl(317), Send(Get(E2512->V[3], A.fields_), A.map_, {Fn(F_fn_919, E2512)})}))}))), P->SheetFrame_});
}

/* line 2933 */
static FVal F_fn_920(const FCall& C)
{
	const FVal& x_ = C[0];
	return Do(F_rec, {Get(x_, A.kind_), Get(x_, A.id_)});
}

/* line 2933 */
static FVal F_fn_921(const FCall& C)
{
	const FVal& u_ = C[0];
	return (Add((Add(Get(Get(u_, A.from_), A.kind_), V(K[31]))), Get(Get(u_, A.from_), A.id_)));
}

/* line 2933 */
static FVal F_fn_922(const FCall& C)
{
	const FVal& x_ = C[0];
	return (Add((Add(Get(x_, A.kind_), V(K[31]))), Get(x_, A.id_)));
}

/* y, line 2934 */
static FVal F_y_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& i_ = C[0];
	const FVal& n_ = C[1];
	return FVal(((Num(P0->V[4]) / 2.) + ((Num(i_) - ((Num(n_) - 1.) / 2.)) * 38.)));
}

/* line 2935 */
static FVal F_fn_923(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(320), (Add(V(A.l_), k_)), Cat({V(K[2597]), Call(P0->V[5], {i_, FVal(LenN(P0->V[2]))}), V(K[2598]), Call(P0->V[5], {i_, FVal(LenN(P0->V[2]))}), V(K[2599]), FVal((Num(P0->V[4]) / 2.)), V(K[2600]), FVal((Num(P0->V[4]) / 2.))}), (Truthy(Get(P0->V[0], A.blocked_)) ? V(K[2499]) : V(K[372]))});
}

/* line 2935 */
static FVal F_fn_924(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(321), (Add(V(A.r_), k_)), Cat({V(K[2602]), FVal((Num(P0->V[4]) / 2.)), V(K[2603]), FVal((Num(P0->V[4]) / 2.)), V(K[2604]), Call(P0->V[5], {i_, FVal(LenN(P0->V[3]))}), V(K[2605]), Call(P0->V[5], {i_, FVal(LenN(P0->V[3]))})})});
}

/* line 2936 */
static FVal F_fn_927(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& u_ = C[0];
	return FVal((Same((Add((Add(Get(Get(u_, A.from_), A.kind_), V(K[31]))), Get(Get(u_, A.from_), A.id_))), P0->V[0])));
}

/* line 2936 */
static FVal F_fn_928(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& u_ = C[0];
	return Do(F_pathLabel, {Do(F_rec, {P0->V[1], P0->V[2]}), Get(u_, A.path_)});
}

/* line 2936 */
static FVal F_fn_926(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	FEnvPtr E2533 = NewEnv(P0, 3);
	E2533->V[0] = C[0];
	const FVal& i_ = C[1];
	const FVal Q1 = Send(E2533->V[0], A.split_, {V(K[31])});
	const FVal Q2 = AsList(Q1);
	E2533->V[1] = ItemAt(Q2, 0);
	E2533->V[2] = ItemAt(Q2, 1);
	FVal path_ = (Is(P0->V[1], K[2606]) ? Send(Send(P1->V[1], A.filter_, {Fn(F_fn_927, E2533)}), A.map_, {Fn(F_fn_928, E2533)}) : NewArr());
	return Do(F_html, {Tpl(322), (Add(P0->V[1], E2533->V[0])), Cat({V(K[2609]), P0->V[1], V(K[2610]), FVal((Num(Call(P1->V[5], {i_, FVal(LenN(P0->V[0]))})) - 13.)), V(A.px_)}), (T1 = Send(path_, A.join_, {V(K[4])}), Truthy(T1) ? T1 : FVal()), P->Ref_, E2533->V[1], E2533->V[2]});
}

/* line 2936 */
static FVal F_fn_925(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2532 = NewEnv(P0, 2);
	const FVal Q1 = AsList(C[0]);
	E2532->V[0] = ItemAt(Q1, 0);
	E2532->V[1] = ItemAt(Q1, 1);
	return Send(E2532->V[0], A.map_, {Fn(F_fn_926, E2532)});
}

/* uses, line 2932 */
static FVal F_uses_1(const FCall& C)
{
	FEnvPtr E2525 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E2525->V[0] = Get(Q1, A.s_);
	FVal close_ = Get(Q1, A.close_);
	FVal r_ = Do(F_rec, {Get(E2525->V[0], A.kind_), Get(E2525->V[0], A.id_)});
	E2525->V[1] = Do(F_usesOf, {Get(E2525->V[0], A.kind_), Get(E2525->V[0], A.id_)});
	FVal out_ = Send(Do(F_refsOf, {Get(E2525->V[0], A.kind_), r_}), A.filter_, {Fn(F_fn_920, E2525)});
	E2525->V[2] = Do(F_uniq, {Send(E2525->V[1], A.map_, {Fn(F_fn_921, E2525)})});
	E2525->V[3] = Do(F_uniq, {Send(out_, A.map_, {Fn(F_fn_922, E2525)})});
	E2525->V[4] = FVal(((JsMax({LenN(E2525->V[2]), LenN(E2525->V[3]), 4.}) * 38.) + 20.));
	E2525->V[5] = Fn(F_y_1, E2525);
	return Do(F_html, {Tpl(319), P->SheetFrame_, (Truthy(Get(E2525->V[0], A.blocked_)) ? Cat({Get(r_, A.title_), V(K[2585])}) : Cat({V(K[2586]), Get(r_, A.title_)})), (Truthy(Get(E2525->V[0], A.blocked_)) ? V(K[2587]) : Cat({V(K[2588]), FVal(LenN(E2525->V[2])), V(K[2589]), FVal(LenN(E2525->V[3])), V(K[10])})), close_, Get(GetAt(P->KINDS_, Get(E2525->V[0], A.kind_)), A.mod_), Cat({V(K[2590]), FVal(JsMax({Num(E2525->V[4]), 240.})), V(K[2591])}), Cat({V(K[2592]), E2525->V[4], V(K[2593])}), Cat({V(K[2594]), E2525->V[4]}), Send(E2525->V[2], A.map_, {Fn(F_fn_923, E2525)}), Send(E2525->V[3], A.map_, {Fn(F_fn_924, E2525)}), Send(Arr({Arr({E2525->V[2], V(K[2606])}), Arr({E2525->V[3], V(K[2607])})}), A.map_, {Fn(F_fn_925, E2525)}), Cat({V(K[2611]), FVal(((Num(E2525->V[4]) / 2.) - 34.)), V(K[2612])}), P->RecArt_, Get(E2525->V[0], A.kind_), r_, FVal(34.), Get(r_, A.title_), Get(GetAt(P->KINDS_, Get(E2525->V[0], A.kind_)), A.one_), (!Truthy(LenN(E2525->V[2])) ? Do(F_html, {Tpl(323), Cat({V(K[2615]), FVal(((Num(E2525->V[4]) / 2.) - 9.)), V(A.px_)})}) : FVal(false)), (!Truthy(LenN(E2525->V[3])) ? Do(F_html, {Tpl(324), Cat({V(K[2617]), FVal(((Num(E2525->V[4]) / 2.) - 9.)), V(A.px_)})}) : FVal(false)), P->SheetFrame_});
}

/* line 2942 */
static FVal F_fn_929(const FCall& C)
{
	const FVal& k_ = C[0];
	return Do(F_all, {k_});
}

/* line 2942 */
static FVal F_fn_930(const FCall& C)
{
	const FVal& r_ = C[0];
	return Get(r_, A.icon_);
}

/* line 2942 */
static FVal F_fn_932(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& r_ = C[0];
	return ((Same(Get(r_, A.icon_), P1->V[2])) ? FVal(true) : (T1 = Get(r_, A.icon_), IsNil(T1) ? FVal() : Send(T1, A.startsWith_, {(Add(P1->V[2], V(K[10])))})));
}

/* line 2942 */
static FVal F_fn_933(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& r_ = C[0];
	return Obj({{A.k_, P0->V[0]}, {A.r_, r_}});
}

/* line 2942 */
static FVal F_fn_931(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2539 = NewEnv(P0, 1);
	E2539->V[0] = C[0];
	return Send(Send(Do(F_all, {E2539->V[0]}), A.filter_, {Fn(F_fn_932, E2539)}), A.map_, {Fn(F_fn_933, E2539)});
}

/* line 2943 */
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

/* line 2943 */
static FVal F_fn_934(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Do(F_edit, {(Add(V(K[2632]), Send(Send(P0->V[2], A.split_, {V(K[27])}), A.pop_, {}))), Fn(F_fn_935, P0)});
	Call(P0->V[0], {});
	Do(F_toast, {Cat({Do(F_plural, {FVal(LenN(P0->V[6])), V(A.path_)}), V(K[2633])})});
	return FVal();
}

/* act, line 2943 */
static FVal F_act_60(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[3], {P0->V[0]});
}

/* line 2943 */
static FVal F_fn_937(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2547 = NewEnv(P0, 1);
	E2547->V[0] = C[0];
	return Obj({{A.label_, E2547->V[0]}, {A.on_, FVal((Same(E2547->V[0], P0->V[2])))}, {A.act_, Fn(F_act_60, E2547)}});
}

/* line 2943 */
static FVal F_fn_936(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Send(P0->V[1], A.map_, {Fn(F_fn_937, P0)}), Obj({{A.filter_, V(K[2634])}, {A.width_, FVal(380.)}})});
}

/* line 2943 */
static FVal F_fn_938(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Call(P0->V[5], {Send(Get(Get(e_, A.target_), A.value_), A.trim_, {})});
}

/* line 2943 */
static FVal F_fn_939(const FCall& C)
{
	const FVal& h_ = C[0];
	return Do(F_html, {Tpl(328), P->Ref_, (Add(Get(h_, A.k_), Get(Get(h_, A.r_), A.id_))), Get(h_, A.k_), Get(Get(h_, A.r_), A.id_)});
}

/* asset, line 2941 */
static FVal F_asset_1(const FCall& C)
{
	FVal T1;
	FEnvPtr E2536 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E2536->V[0] = Get(Q1, A.close_);
	E2536->V[1] = Send(Do(F_uniq, {Send(Send(Send(Keys(P->KINDS_), A.flatMap_, {Fn(F_fn_929, E2536)}), A.map_, {Fn(F_fn_930, E2536)}), A.filter_, {W.Boolean_})}), A.sort_, {});
	const FVal Q2 = Do(F_useState, {(T1 = GetAt(E2536->V[1], 0.), Truthy(T1) ? T1 : V(K[5]))});
	const FVal Q3 = AsList(Q2);
	E2536->V[2] = ItemAt(Q3, 0);
	E2536->V[3] = ItemAt(Q3, 1);
	const FVal Q4 = Do(F_useState, {V(K[5])});
	const FVal Q5 = AsList(Q4);
	E2536->V[4] = ItemAt(Q5, 0);
	E2536->V[5] = ItemAt(Q5, 1);
	FVal good_ = Rx(52);
	FVal bad_ = ((Truthy(E2536->V[4]) && !Truthy(Send(good_, A.test_, {E2536->V[4]}))) ? V(K[2618]) : Null);
	E2536->V[6] = Send(Keys(P->KINDS_), A.flatMap_, {Fn(F_fn_931, E2536)});
	return Do(F_html, {Tpl(325), P->SheetFrame_, E2536->V[0], Do(F_html, {Tpl(326), FVal((((!Truthy(E2536->V[4]) || !!Truthy(bad_)) || !Truthy(LenN(E2536->V[6]))) || (Same(E2536->V[4], E2536->V[2])))), Fn(F_fn_934, E2536), (Truthy(LenN(E2536->V[6])) ? Do(F_plural, {FVal(LenN(E2536->V[6])), V(A.path_)}) : V(K[5])), E2536->V[0]}), P->Field_, Fn(F_fn_936, E2536), E2536->V[2], Do(F_icon, {V(A.down_)}), P->Field_, P->Field_, Do(F_cx, {V(A.inp_), (Truthy(bad_) ? V(A.bad_) : bad_)}), E2536->V[4], Send(E2536->V[2], A.replace_, {V(K[2635]), V(K[2636])}), Fn(F_fn_938, E2536), P->Field_, (Truthy(bad_) ? Do(F_html, {Tpl(327), bad_}) : bad_), Send(E2536->V[6], A.map_, {Fn(F_fn_939, E2536)}), P->SheetFrame_});
}

/* line 2947 */
static FVal F_fn_940(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(330), k_, k_, t_});
}

/* line 2947 */
static FVal F_fn_941(const FCall& C)
{
	const FVal& m_ = C[0];
	return Do(F_html, {Tpl(331), Get(m_, A.id_), Get(m_, A.id_), Get(m_, A.short_)});
}

/* help, line 2945 */
static FVal F_help_1(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal close_ = Get(Q1, A.close_);
	FVal keys_ = Arr({Arr({V(K[2637]), V(K[2638])}), Arr({V(K[2639]), V(K[2640])}), Arr({V(K[2641]), V(K[2642])}), Arr({V(K[2643]), V(K[2644])}), Arr({V(K[2645]), V(K[2646])}), Arr({V(K[2647]), V(K[2648])}), Arr({V(A.F2_), V(A.Rename_)}), Arr({V(A.Delete_), V(K[2649])}), Arr({V(K[2650]), V(K[2651])}), Arr({V(K[2652]), V(K[2653])}), Arr({V(A.Space_), V(K[2654])}), Arr({V(K[2655]), V(K[2656])}), Arr({V(A.F_), V(K[2657])}), Arr({V(K[2658]), V(K[2659])}), Arr({V(A.Arrows_), V(K[2660])}), Arr({V(K[2661]), V(K[2662])}), Arr({V(A.Wheel_), V(K[2663])}), Arr({V(K[2664]), V(K[2665])}), Arr({V(K[2666]), V(K[2667])})});
	return Do(F_html, {Tpl(329), P->SheetFrame_, close_, Send(keys_, A.map_, {Fn(F_fn_940, nullptr)}), Send(Send(P->MODULES_, A.slice_, {FVal(1.)}), A.map_, {Fn(F_fn_941, nullptr)}), P->SheetFrame_});
}

/* line 2950 */
static FVal F_fn_942(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FVal was_ = Get(P->S_, A.db_);
	FVal text_ = Get(P->S_, A.conflict_);
	Put(P->S_, A.conflict_, Null);
	Put(P->S_, A.db_, Get(P->S_, A.base_));
	Do(F_restoreDraft, {text_});
	(T1 = Get(P->S_, A.undo_), Send(T1, A.push_, {Obj({{A.db_, was_}, {A.label_, V(K[2683])}, {A.at_, FVal(DateNow())}, {A.where_, Obj({{A.module_, Get(Get(P->S_, A.ui_), A.module_)}})}})}));
	Put(P->S_, A.saved_, V(A.saved_));
	Do(F_invalidate, {});
	Call(P0->V[0], {});
	Do(F_touch, {});
	return FVal();
}

/* line 2950 */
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

/* conflict, line 2949 */
static FVal F_conflict_1(const FCall& C)
{
	FEnvPtr E2554 = NewEnv(nullptr, 1);
	const FVal Q1 = C[0];
	E2554->V[0] = Get(Q1, A.close_);
	return Do(F_html, {Tpl(332), P->SheetFrame_, Get(P->HOME_, A.other_), Cat({V(K[2676]), Get(P->D_, A.name_), V(K[2677]), Get(P->HOME_, A.who_), V(K[2678])}), E2554->V[0], Do(F_html, {Tpl(333), Fn(F_fn_942, E2554), Fn(F_fn_943, E2554), P->saveFileAs_}), P->SheetFrame_});
}

/* line 2964 */
static FVal F_fn_945(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	return Send(P2->V[0], A.push_, {Obj({{A.key_, Cat({V(K[2686]), Get(P0->V[0], A.id_), V(K[27]), Get(s_, A.id_)})}, {A.k_, P1->V[0]}, {A.id_, Get(P0->V[0], A.id_)}, {A.path_, Cat({V(K[1681]), i_, V(K[2684])})}, {A.text_, Get(s_, A.title_)}})});
}

/* line 2964 */
static FVal F_fn_946(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& t_ = C[0];
	const FVal& i_ = C[1];
	return Send(P2->V[0], A.push_, {Obj({{A.key_, Cat({V(K[2687]), Get(P1->V[0], A.id_), V(K[27]), Get(t_, A.id_)})}, {A.k_, V(A.dialogue_)}, {A.id_, Get(P1->V[0], A.id_)}, {A.path_, Cat({V(K[1517]), Get(P0->V[0], A.id_), V(K[1538]), i_, V(K[1539])})}, {A.text_, Get(t_, A.text_)}})});
}

/* line 2964 */
static FVal F_fn_944(const FCall& C)
{
	FVal T1;
	FEnvPtr E2578 = NewEnv(nullptr, 1);
	E2578->V[0] = NewArr();
	for (FIter Q1(Arr({V(A.item_), V(A.effect_), V(A.use_), V(A.quest_), V(A.attribute_)})); Q1.Next();)
	{
		FEnvPtr E2579 = NewEnv(E2578, 1);
		E2579->V[0] = Q1.Value;
		{
			for (FIter Q2(Do(F_all, {E2579->V[0]})); Q2.Next();)
			{
				FEnvPtr E2580 = NewEnv(E2579, 1);
				E2580->V[0] = Q2.Value;
				Send(E2578->V[0], A.push_, {Obj({{A.key_, Cat({E2579->V[0], V(K[27]), Get(E2580->V[0], A.id_), V(K[2684])})}, {A.k_, E2579->V[0]}, {A.id_, Get(E2580->V[0], A.id_)}, {A.path_, V(A.title_)}, {A.text_, Get(E2580->V[0], A.title_)}})});
				if (Truthy(Get(E2580->V[0], A.description_)))
				{
					Send(E2578->V[0], A.push_, {Obj({{A.key_, Cat({E2579->V[0], V(K[27]), Get(E2580->V[0], A.id_), V(K[2685])})}, {A.k_, E2579->V[0]}, {A.id_, Get(E2580->V[0], A.id_)}, {A.path_, V(A.description_)}, {A.text_, Get(E2580->V[0], A.description_)}})});
				}
				if (Is(E2579->V[0], A.quest_))
				{
					Send(Get(E2580->V[0], A.steps_), A.forEach_, {Fn(F_fn_945, E2580)});
				}
			}
		}
	}
	for (FIter Q3(Do(F_all, {V(A.dialogue_)})); Q3.Next();)
	{
		FEnvPtr E2583 = NewEnv(E2578, 1);
		E2583->V[0] = Q3.Value;
		{
			for (FIter Q4(Values(Get(E2583->V[0], A.nodes_))); Q4.Next();)
			{
				FEnvPtr E2584 = NewEnv(E2583, 1);
				E2584->V[0] = Q4.Value;
				{
					Send((T1 = Get(E2584->V[0], A.texts_), Truthy(T1) ? T1 : NewArr()), A.forEach_, {Fn(F_fn_946, E2584)});
				}
			}
		}
	}
	return E2578->V[0];
}

/* allTexts, line 2964 */
FVal F_allTexts(const FCall& C)
{
	return Do(F_once, {V(A.texts_), Fn(F_fn_944, nullptr)});
}

/* locState, line 2965 */
FVal F_locState(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& lang_ = C[0];
	const FVal& x_ = C[1];
	FVal t_ = (T1 = Do(F_rec, {V(A.loc_), lang_}), IsNil(T1) ? FVal() : GetAt(Get(T1, A.texts_), Get(x_, A.key_)));
	return (!Truthy((T2 = t_, IsNil(T2) ? FVal() : Get(T2, A.to_))) ? V(A.missing_) : ((!Same(Get(t_, A.from_), Get(x_, A.text_))) ? V(A.stale_) : ((T4 = Send(Send((T3 = Send(Get(t_, A.to_), A.match_, {Rx(53)}), Truthy(T3) ? T3 : NewArr()), A.sort_, {}), A.join_, {}), !Same(T4, Send(Send((T5 = Send(Get(x_, A.text_), A.match_, {Rx(53)}), Truthy(T5) ? T5 : NewArr()), A.sort_, {}), A.join_, {}))) ? V(A.broken_) : V(A.ok_))));
}

/* line 2966 */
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

/* setLoc, line 2966 */
FVal F_setLoc(const FCall& C)
{
	FEnvPtr E2587 = NewEnv(nullptr, 3);
	E2587->V[0] = C[0];
	E2587->V[1] = C[1];
	E2587->V[2] = C[2];
	return Do(F_edit, {(Add(V(K[2688]), Send(Get(E2587->V[1], A.text_), A.slice_, {FVal(0.), FVal(24.)}))), Fn(F_fn_947, E2587), (Add((Add(V(A.loc_), E2587->V[0])), Get(E2587->V[1], A.key_)))});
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
