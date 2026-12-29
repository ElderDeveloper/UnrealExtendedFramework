// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 3005 */
static FVal F_fn_948(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Do(F_rec, {k_, P0->V[0]});
}

/* readHash, line 3003 */
FVal F_readHash(const FCall& C)
{
	FEnvPtr E2628 = NewEnv(nullptr, 1);
	const FVal Q1 = Send(Call(W.decodeURIComponent_, {Send(Get(W.location_, A.hash_), A.slice_, {FVal(1.)})}), A.split_, {V(K[27])});
	const FVal Q2 = AsList(Q1);
	FVal m_ = ItemAt(Q2, 0);
	E2628->V[0] = ItemAt(Q2, 1);
	if (!Truthy(GetAt(P->MOD_, m_)))
	{
		return FVal(false);
	}
	Put(Get(P->S_, A.ui_), A.module_, m_);
	if (Truthy(E2628->V[0]))
	{
		const FVal Q3 = (Truthy(Send(E2628->V[0], A.includes_, {V(K[31])})) ? Send(E2628->V[0], A.split_, {V(K[31])}) : Arr({Send(Get(GetAt(P->MOD_, m_), A.kinds_), A.find_, {Fn(F_fn_948, E2628)}), E2628->V[0]}));
		const FVal Q4 = AsList(Q3);
		FVal k_ = ItemAt(Q4, 0);
		FVal id_ = ItemAt(Q4, 1);
		if ((Truthy(k_) && Truthy(Do(F_rec, {k_, id_}))))
		{
			Put(Get(Get(P->S_, A.ui_), A.rec_), m_, (Add((Add(k_, V(K[31]))), id_)));
		}
	}
	return FVal(true);
}

/* stop, line 3009 */
static FVal F_stop_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& t_ = C[0];
	const FVal& e_ = C[1];
	Put(P0->V[0], A.innerHTML_, V(K[5]));
	FVal d_ = Send(W.document_, A.createElement_, {V(A.div_)});
	Put(d_, A.className_, V(A.splash_));
	Put(d_, A.textContent_, Cat({t_, V(K[6]), (T2 = (T1 = e_, IsNil(T1) ? FVal() : Get(T1, A.message_)), Truthy(T2) ? T2 : V(K[5]))}));
	Send(P0->V[0], A.append_, {d_});
	return FVal();
}

/* line 3010 */
static FVal F_fn_949(const FCall& C)
{
	FVal T1;
	try
	{
		return JsonParse((T1 = Send(P->store_, A.get_, {Get(P->STORE_, A.layout_)}), Truthy(T1) ? T1 : V(A.null_)));
	}
	catch (const FThrow& Q1)
	{
		(void)Q1;
		{
			return Null;
		}
	}
	return FVal();
}

/* line 3013 */
static FVal F_fn_950(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Same(Get(x_, A.key_), P0->V[1])));
}

/* run, line 3017 */
static FVal F_run_6(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(P->S_, A.toast_, Null);
	Do(F_openRecent, {P0->V[2]});
	return FVal();
}

/* line 3018 */
static FVal F_fn_951(const FCall& C)
{
	if (Truthy(Do(F_readHash, {})))
	{
		Do(F_redrawAll, {});
	}
	return FVal();
}

/* line 3020 */
static FVal F_fn_952(const FCall& C)
{
	if ((Truthy(Get(Get(P->S_, A.ui_), A.over_)) && !Truthy(Do(F_lies, {Get(Get(P->S_, A.ui_), A.over_)}))))
	{
		Put(Get(P->S_, A.ui_), A.over_, Null);
	}
	Do(F_redrawAll, {});
	return FVal();
}

/* line 3021 */
static FVal F_fn_953(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	if ((((Same(Get(e_, A.key_), (Add(Get(P->STORE_, A.draft_), Get(P->D_, A.key_))))) && (!Same(Get(e_, A.newValue_), P->seenText_))) && (T1 = Get(e_, A.newValue_), !Same(T1, Do(F_draftText, {})))))
	{
		if ((!Truthy(LenN(Do(F_changes, {}))) && !Truthy(LenN(Get(P->D_, A.added_)))))
		{
			Put(P->S_, A.db_, Get(P->S_, A.base_));
			Do(F_restoreDraft, {Get(e_, A.newValue_)});
			Do(F_touch, {});
		}
		else
		{
			Put(P->S_, A.conflict_, Get(e_, A.newValue_));
			Put(P->S_, A.saved_, V(A.conflict_));
			Do(F_redrawAll, {});
		}
	}
	return FVal();
}

/* line 3022 */
static FVal F_fn_954(const FCall& C)
{
	const FVal& e_ = C[0];
	if (Is(Get(P->S_, A.saved_), A.memory_))
	{
		Put(P->S_, A.saved_, V(A.saving_));
	}
	if (Is(Get(P->S_, A.saved_), A.saving_))
	{
		Do(F_saveNow, {});
	}
	if ((Is(Get(P->S_, A.saved_), A.conflict_) || (Is(Get(P->S_, A.saved_), A.memory_) && Truthy(LenN(Do(F_changes, {}))))))
	{
		Send(e_, A.preventDefault_, {});
		Put(e_, A.returnValue_, V(K[5]));
	}
	return FVal();
}

/* boot, line 3008 */
FVal F_boot(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E2631 = NewEnv(nullptr, 3);
	E2631->V[0] = Send(W.document_, A.getElementById_, {V(A.app_)});
	FVal stop_ = Fn(F_stop_1, E2631);
	FVal l_ = Call(Fn(F_fn_949, E2631), {});
	if (Truthy(l_))
	{
		for (FIter Q1(Arr({V(A.lib_), V(A.insp_), V(A.dockUp_), V(A.dockH_), V(A.libW_), V(A.inspW_), V(A.view_)})); Q1.Next();)
		{
			FVal k_ = Q1.Value;
			{
				if ((Same(TypeOf(GetAt(l_, k_)), TypeOf(GetAt(Get(P->S_, A.ui_), k_)))))
				{
					Put(Get(P->S_, A.ui_), k_, GetAt(l_, k_));
				}
			}
		}
	}
	try
	{
		Await(Do(F_startEngine, {}));
	}
	catch (const FThrow& Q2)
	{
		FVal e_ = Q2.Value;
		{
			return Call(stop_, {V(K[2689]), e_});
		}
	}
	E2631->V[1] = Send(P->store_, A.get_, {Get(P->STORE_, A.last_)});
	E2631->V[2] = Null;
	Put(P->D_, A.recent_, Await(Do(N_recents, {})));
	if ((Truthy(E2631->V[1]) && !Is(E2631->V[1], A.example_)))
	{
		FVal r_ = Send(Get(P->D_, A.recent_), A.find_, {Fn(F_fn_950, E2631)});
		try
		{
			if (Truthy((T1 = r_, IsNil(T1) ? FVal() : Get(T1, A.bytes_))))
			{
				Await(Do(F_openDatabase, {Get(r_, A.bytes_), Obj({{A.name_, Get(r_, A.name_)}, {A.key_, Get(r_, A.key_)}})}));
			}
			else
			{
				if ((Truthy((T2 = r_, IsNil(T2) ? FVal() : Get(T2, A.handle_))) && Is(Await((T3 = Get(r_, A.handle_), !CanSend(T3, A.queryPermission_) ? FVal() : Send(T3, A.queryPermission_, {Obj({{A.mode_, V(A.readwrite_)}})}))), A.granted_)))
				{
					FVal f_ = Await(Send(Get(r_, A.handle_), A.getFile_, {}));
					Await(Do(F_openDatabase, {New(A.Uint8Array_, {Await(Send(f_, A.arrayBuffer_, {}))}), Obj({{A.name_, Get(r_, A.name_)}, {A.key_, Get(r_, A.key_)}, {A.handle_, Get(r_, A.handle_)}})}));
				}
				else
				{
					(E2631->V[2] = r_);
				}
			}
		}
		catch (const FThrow& Q3)
		{
			(void)Q3;
			{
				(E2631->V[2] = r_);
			}
		}
	}
	try
	{
		if (!Truthy(Get(P->D_, A.live_)))
		{
			Await(Do(F_openExample, {}));
		}
	}
	catch (const FThrow& Q4)
	{
		FVal e_ = Q4.Value;
		{
			return Call(stop_, {V(K[2690]), e_});
		}
	}
	if ((Truthy(Do(F_isExample, {})) && Truthy(Do(F_isObj, {(T4 = l_, IsNil(T4) ? FVal() : Get(T4, A.rec_))}))))
	{
		Put(Get(P->S_, A.ui_), A.rec_, Get(l_, A.rec_));
	}
	Do(F_readHash, {});
	Put(E2631->V[0], A.innerHTML_, V(K[5]));
	Do(F_mount, {P->App_, E2631->V[0]});
	if (Truthy(E2631->V[2]))
	{
		Do(F_toast, {Cat({Get(E2631->V[2], A.name_), V(K[2691])}), V(K[5]), Obj({{A.label_, V(K[2692])}, {A.run_, Fn(F_run_6, E2631)}})});
	}
	Call(W.addEventListener_, {V(A.hashchange_), Fn(F_fn_951, E2631)});
	if (Truthy(P->HOST_))
	{
		Call(W.addEventListener_, {V(A.assets_), P->redrawAll_});
	}
	Call(W.addEventListener_, {V(A.resize_), Fn(F_fn_952, E2631)});
	Call(W.addEventListener_, {V(A.storage_), Fn(F_fn_953, E2631)});
	Call(W.addEventListener_, {V(A.beforeunload_), Fn(F_fn_954, E2631)});
	return FVal();
}

/* line 2997 */
static FVal F_fn_956(const FCall& C)
{
	const FVal& r_ = C[0];
	return FVal(Is(Send(r_, A.getAttribute_, {V(K[2695])}), A.true_));
}

/* line 2977 */
static FVal F_fn_955(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	const FVal& e_ = C[0];
	FVal typing_ = (T1 = Get(e_, A.target_), !CanSend(T1, A.matches_) ? FVal() : Send(T1, A.matches_, {V(K[2693])}));
	FVal mod_ = (T2 = Get(e_, A.ctrlKey_), Truthy(T2) ? T2 : Get(e_, A.metaKey_));
	FVal k_ = Send(Get(e_, A.key_), A.toLowerCase_, {});
	if ((Truthy(mod_) && Is(k_, A.k_)))
	{
		Send(e_, A.preventDefault_, {});
		return (Truthy(Get(P->S_, A.palette_)) ? (void(Put(P->S_, A.palette_, Null)), Do(F_redrawAll, {})) : Do(F_openPalette, {}));
	}
	if ((Truthy(mod_) && Is(k_, A.f_)))
	{
		Send(e_, A.preventDefault_, {});
		if (Truthy(Get(e_, A.shiftKey_)))
		{
			return Do(F_openPalette, {});
		}
		FVal f_ = Send(W.document_, A.getElementById_, {V(A.filter_)});
		if (Truthy(f_))
		{
			Send(f_, A.focus_, {});
			Send(f_, A.select_, {});
		}
		else
		{
			Do(F_openPalette, {});
		}
		return FVal();
	}
	if ((Truthy(mod_) && Is(k_, A.s_)))
	{
		Send(e_, A.preventDefault_, {});
		(T3 = Get(W.document_, A.activeElement_), IsNil(T3) ? FVal() : (!CanSend(T3, A.blur_) ? FVal() : Send(T3, A.blur_, {})));
		return (Truthy(Get(e_, A.shiftKey_)) ? Do(F_saveFileAs, {}) : Do(F_saveFile, {}));
	}
	if ((Truthy(mod_) && Is(k_, A.o_)))
	{
		Send(e_, A.preventDefault_, {});
		return Do(F_pickDatabase, {});
	}
	if (Is(Get(e_, A.key_), A.Escape_))
	{
		if (Truthy(LenN(Get(P->S_, A.pops_))))
		{
			Send(e_, A.preventDefault_, {});
			Do(F_closePops, {FVal((LenN(Get(P->S_, A.pops_)) - 1.))});
		}
		else
		{
			if (Truthy(Get(P->S_, A.sheet_)))
			{
				Put(P->S_, A.sheet_, Null);
				Do(F_redrawAll, {});
			}
		}
		return FVal();
	}
	if (((Truthy(mod_) && !Truthy(typing_)) && (Is(k_, A.z_) || Is(k_, A.y_))))
	{
		Send(e_, A.preventDefault_, {});
	}
	if (((Truthy(LenN(Get(P->S_, A.pops_))) || Truthy(Get(P->S_, A.sheet_))) || Truthy(Get(P->S_, A.palette_))))
	{
		return FVal();
	}
	if (((Truthy(mod_) && !Truthy(typing_)) && Is(k_, A.z_)))
	{
		Send(e_, A.preventDefault_, {});
		return Do(F_stepHistory, {FVal(!Truthy(Get(e_, A.shiftKey_)))});
	}
	if (((Truthy(mod_) && !Truthy(typing_)) && Is(k_, A.y_)))
	{
		Send(e_, A.preventDefault_, {});
		return Do(F_stepHistory, {FVal(false)});
	}
	if (Truthy(typing_))
	{
		return FVal();
	}
	FVal c_ = (Is(Get(Get(P->S_, A.ui_), A.module_), A.home_) ? Null : Do(F_current, {}));
	FVal own_ = (Truthy(c_) ? (T4 = GetAt(P->STUDIO_, Get(Get(P->S_, A.ui_), A.module_)), IsNil(T4) ? FVal() : (!CanSend(T4, A.keys_) ? FVal() : Send(T4, A.keys_, {e_, c_}))) : c_);
	if (Truthy(own_))
	{
		Send(e_, A.preventDefault_, {});
		return FVal();
	}
	if (((Truthy(mod_) && Is(k_, A.d_)) && Truthy(c_)))
	{
		Send(e_, A.preventDefault_, {});
		return Do(F_duplicate, {Get(c_, A.kind_), Get(c_, A.id_)});
	}
	if ((Truthy(mod_) || Truthy(Get(e_, A.altKey_))))
	{
		return FVal();
	}
	if (Is(k_, K[41]))
	{
		return Do(F_show, {V(A.lib_)});
	}
	if (Is(k_, K[44]))
	{
		return Do(F_show, {V(A.insp_)});
	}
	if (Is(k_, K[2316]))
	{
		return Do(F_setDock, {FVal(!Truthy(Do(F_dockOpen, {Get(Get(P->S_, A.ui_), A.module_)})))});
	}
	if (Is(k_, K[1348]))
	{
		Put(P->S_, A.sheet_, Obj({{A.type_, V(A.help_)}}));
		return Do(F_redrawAll, {});
	}
	if (!Truthy(c_))
	{
		return FVal();
	}
	if (Is(Get(e_, A.key_), A.F2_))
	{
		Send(e_, A.preventDefault_, {});
		FVal t_ = Send(W.document_, A.getElementById_, {V(A.title_)});
		(T5 = t_, IsNil(T5) ? FVal() : Send(T5, A.focus_, {}));
		(T6 = t_, IsNil(T6) ? FVal() : Send(T6, A.select_, {}));
	}
	if (Is(Get(e_, A.key_), A.Delete_))
	{
		Send(e_, A.preventDefault_, {});
		Do(F_removeRecord, {Get(c_, A.kind_), Get(c_, A.id_)});
	}
	if ((Is(k_, A.j_) || Is(k_, A.k_)))
	{
		FVal rows_ = FArrB().Spread(Send(W.document_, A.querySelectorAll_, {V(K[2694])})).End();
		FVal i_ = Send(rows_, A.findIndex_, {Fn(F_fn_956, nullptr)});
		FVal n_ = GetAt(rows_, (Add(i_, FVal((Is(k_, A.j_) ? 1. : (-1.))))));
		if (Truthy(n_))
		{
			Do(F_go, FArrB().Spread(Send(Get(Get(n_, A.dataset_), A.row_), A.split_, {V(K[31])})).List());
		}
	}
	if (Truthy(Send(Rx(54), A.test_, {Get(e_, A.key_)})))
	{
		FVal v_ = GetAt(Send(GetAt(P->STUDIO_, Get(Get(P->S_, A.ui_), A.module_)), A.views_, {Get(c_, A.kind_), Get(c_, A.r_)}), (Num(Get(e_, A.key_)) - 1.));
		if (Truthy(v_))
		{
			Do(F_setView, {GetAt(v_, 0.)});
		}
	}
	return FVal();
}

/* line 3000 */
static FVal F_fn_957(const FCall& C)
{
	FVal T1;
	const FVal& e_ = C[0];
	if (Truthy((T1 = Get(e_, A.dataTransfer_), IsNil(T1) ? FVal() : Send(Get(T1, A.types_), A.includes_, {V(A.Files_)}))))
	{
		Send(e_, A.preventDefault_, {});
	}
	return FVal();
}

/* line 3001 */
static FVal F_fn_959(const FCall& C)
{
	const FVal& i_ = C[0];
	return FVal(Is(Get(i_, A.kind_), A.file_));
}

/* line 3001 */
static FVal F_fn_958(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& e_ = C[0];
	FVal it_ = Send(FArrB().Spread((T2 = (T1 = Get(e_, A.dataTransfer_), IsNil(T1) ? FVal() : Get(T1, A.items_)), Truthy(T2) ? T2 : NewArr())).End(), A.find_, {Fn(F_fn_959, nullptr)});
	FVal f_ = (T3 = it_, IsNil(T3) ? FVal() : Send(T3, A.getAsFile_, {}));
	if (!Truthy(f_))
	{
		return FVal();
	}
	Send(e_, A.preventDefault_, {});
	FVal h_ = Null;
	try
	{
		(h_ = Await((T4 = it_, !CanSend(T4, A.getAsFileSystemHandle_) ? FVal() : Send(T4, A.getAsFileSystemHandle_, {}))));
	}
	catch (const FThrow& Q1)
	{
		(void)Q1;
		{
		}
	}
	Do(F_openFile, {f_, (Is((T5 = h_, IsNil(T5) ? FVal() : Get(T5, A.kind_)), A.file_) ? h_ : Null)});
	return FVal();
}

/* line 3002 */
static FVal F_fn_960(const FCall& C)
{
	const FVal& e_ = C[0];
	FVal f_ = GetAt(Get(Get(e_, A.target_), A.files_), 0.);
	FVal then_ = Get(Get(e_, A.target_), A._then_);
	Put(Get(e_, A.target_), A._then_, Null);
	if (Truthy(f_))
	{
		(Truthy(then_) ? Call(then_, {f_}) : Do(F_openFile, {f_}));
	}
	return FVal();
}

/* run, line 3045 */
static FVal F_run_7(const FCall& C)
{
	return Do(F_stepHistory, {FVal(true)});
}

/* discardAll, line 3043 */
FVal F_discardAll(const FCall& C)
{
	FVal T1, T2;
	(T1 = Get(P->S_, A.undo_), Send(T1, A.push_, {Obj({{A.db_, Get(P->S_, A.db_)}, {A.added_, Get(P->D_, A.added_)}, {A.era_, Get(P->D_, A.era_)}, {A.label_, V(K[2696])}, {A.at_, FVal(DateNow())}, {A.where_, Obj({{A.module_, Get(Get(P->S_, A.ui_), A.module_)}, {A.rec_, GetAt(Get(Get(P->S_, A.ui_), A.rec_), Get(Get(P->S_, A.ui_), A.module_))}})}})}));
	Put(Get(P->S_, A.redo_), A.length_, FVal(0.));
	Put(P->S_, A.db_, Get(P->S_, A.base_));
	if (Truthy(LenN(Get(P->D_, A.added_))))
	{
		Do(F_rebuild, {NewArr()});
	}
	Do(F_invalidate, {});
	Do(F_autosave, {});
	if (Is((T2 = Get(P->S_, A.sheet_), IsNil(T2) ? FVal() : Get(T2, A.type_)), A.review_))
	{
		Put(P->S_, A.sheet_, Null);
	}
	Do(F_touch, {});
	Do(F_toast, {V(K[2697]), V(K[5]), Obj({{A.label_, V(A.Undo_)}, {A.run_, Fn(F_run_7, nullptr)}})});
	return FVal();
}

/* rebase, line 3051 */
FVal F_rebase(const FCall& C)
{
	const FVal& disk_ = C[0];
	const FVal& merged_ = C[1];
	const FVal Q1 = P->S_;
	FVal undo_ = Get(Q1, A.undo_);
	FVal base_ = Get(Q1, A.base_);
	const FVal Q2 = P->D_;
	FVal handle_ = Get(Q2, A.handle_);
	FVal name_ = Get(Q2, A.name_);
	FVal key_ = Get(Q2, A.key_);
	FVal added_ = Get(Q2, A.added_);
	FVal rec__ = Get(Get(P->S_, A.ui_), A.rec_);
	Send(P->store_, A.set_, {(Add(Get(P->STORE_, A.draft_), key_)), Null});
	Await(Do(F_openDatabase, {disk_, Obj({{A.name_, name_}, {A.key_, key_}, {A.handle_, handle_}})}));
	if (Truthy(merged_))
	{
		Do(F_regrow, {added_});
	}
	Put(P->S_, A.undo_, undo_);
	Do(F_traceNames, {base_, Get(P->S_, A.base_)});
	Put(Get(P->S_, A.ui_), A.rec_, rec__);
	if (Truthy(merged_))
	{
		Put(P->S_, A.db_, merged_);
	}
	Do(F_invalidate, {});
	Put(P->S_, A.saved_, V(A.saving_));
	Do(F_saveNow, {});
	Do(F_touch, {});
	return FVal();
}

/* ask, line 3072 */
FVal F_ask(const FCall& C)
{
	FVal T1, T2;
	const FVal& sql_ = C[0];
	double t_ = PerformanceNow();
	FVal out_ = Obj({{A.cols_, NewArr()}, {A.rows_, NewArr()}, {A.more_, FVal(false)}});
	Do(F_syncAll, {});
	Send(Get(P->D_, A.live_), A.exec_, {V(K[2698])});
	FVal st_;
	{
		FFinally Q1([&]()
		{
			(T1 = st_, IsNil(T1) ? FVal() : Send(T1, A.free_, {}));
			Send(Get(P->D_, A.live_), A.exec_, {V(K[2699])});
		});
		try
		{
			(st_ = Send(Get(P->D_, A.live_), A.prepare_, {sql_}));
			Put(out_, A.cols_, Send(st_, A.getColumnNames_, {}));
			while (Truthy(Send(st_, A.step_, {})))
			{
				if ((LenN(Get(out_, A.rows_)) >= 500.))
				{
					Put(out_, A.more_, FVal(true));
					break;
				}
				(T2 = Get(out_, A.rows_), Send(T2, A.push_, {Send(st_, A.get_, {})}));
			}
		}
		catch (const FThrow& Q2)
		{
			FVal e_ = Q2.Value;
			{
				Put(out_, A.error_, (Truthy(Send(Rx(55), A.test_, {Get(e_, A.message_)})) ? V(K[2700]) : Get(e_, A.message_)));
			}
		}
	}
	Put(out_, A.ms_, FVal((PerformanceNow() - t_)));
	return out_;
}

/* run, line 3080 */
static FVal F_run_8(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(P0->V[0], A.res_, Do(F_ask, {Get(P0->V[0], A.text_)}));
	Put(P0->V[0], A.at_, Get(P->S_, A.rev_));
	Do(F_redrawAll, {});
	return FVal();
}

/* line 3081 */
static FVal F_fn_961(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	Put(P0->V[0], A.text_, Get(Get(e_, A.target_), A.value_));
	Put(P0->V[0], A.auto_, FVal(false));
	return FVal();
}

/* line 3081 */
static FVal F_fn_962(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if ((Is(Get(e_, A.key_), A.Enter_) && (Truthy(Get(e_, A.ctrlKey_)) || Truthy(Get(e_, A.metaKey_)))))
	{
		Send(e_, A.preventDefault_, {});
		Send(e_, A.stopPropagation_, {});
		Call(P0->V[2], {});
	}
	return FVal();
}

/* line 3081 */
static FVal F_fn_964(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	AssignAll({P1->V[0], Obj({{A.text_, P0->V[0]}, {A.auto_, FVal(true)}, {A.for_, P1->V[1]}, {A.nr_, P0->V[1]}, {A.res_, Null}})});
	Do(F_redrawAll, {});
	return FVal();
}

/* line 3081 */
static FVal F_fn_963(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2712 = NewEnv(P0, 2);
	const FVal Q1 = AsList(C[0]);
	FVal t_ = ItemAt(Q1, 0);
	E2712->V[0] = ItemAt(Q1, 1);
	E2712->V[1] = C[1];
	return Do(F_html, {Tpl(335), t_, Do(F_cx, {V(A.chip_), ((Same(Get(P0->V[0], A.text_), E2712->V[0])) ? V(A.on_) : FVal(false))}), Fn(F_fn_964, E2712), t_});
}

/* line 3082 */
static FVal F_fn_965(const FCall& C)
{
	const FVal& c_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(338), i_, c_});
}

/* line 3082 */
static FVal F_fn_967(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	const FVal& j_ = C[1];
	return Do(F_html, {Tpl(340), j_, P->Cell_, GetAt(Get(P0->V[3], A.cols_), j_), v_});
}

/* line 3082 */
static FVal F_fn_966(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& r_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(339), i_, Send(r_, A.map_, {Fn(F_fn_967, P0)})});
}

/* QueryTab, line 3078 */
FVal F_QueryTab(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E2706 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	FVal kind_ = Get(Q1, A.kind_);
	FVal id_ = Get(Q1, A.id_);
	E2706->V[0] = (T1 = Get(Get(P->S_, A.ui_), A.st_), T2 = Get(T1, A.query_), Truthy(T2) ? T2 : Put(T1, A.query_, Obj({{A.text_, Null}, {A.for_, V(K[5])}})));
	FVal list_ = Do(F_askFor, {kind_, id_});
	E2706->V[1] = (Add((Add(kind_, V(K[31]))), id_));
	if ((IsNull(Get(E2706->V[0], A.text_)) || (Truthy(Get(E2706->V[0], A.auto_)) && (!Same(Get(E2706->V[0], A.for_), E2706->V[1])))))
	{
		AssignAll({E2706->V[0], Obj({{A.text_, GetAt(GetAt(list_, JsMin({Num((T3 = Get(E2706->V[0], A.nr_), Truthy(T3) ? T3 : FVal(0.))), (LenN(list_) - 1.)})), 1.)}, {A.auto_, FVal(true)}, {A.for_, E2706->V[1]}, {A.res_, Null}})});
	}
	E2706->V[2] = Fn(F_run_8, E2706);
	if (((!Truthy(Get(E2706->V[0], A.res_)) || ((!Same(Get(E2706->V[0], A.at_), Get(P->S_, A.rev_))) && !Truthy(Get(Get(E2706->V[0], A.res_), A.error_)))) || (!Same(Get(E2706->V[0], A.world_), Get(P->S_, A.world_)))))
	{
		Put(E2706->V[0], A.res_, Do(F_ask, {Get(E2706->V[0], A.text_)}));
		Put(E2706->V[0], A.at_, Get(P->S_, A.rev_));
		Put(E2706->V[0], A.world_, Get(P->S_, A.world_));
	}
	E2706->V[3] = Get(E2706->V[0], A.res_);
	return Do(F_html, {Tpl(334), Get(E2706->V[0], A.text_), Fn(F_fn_961, E2706), Fn(F_fn_962, E2706), E2706->V[2], Do(F_icon, {V(A.play_)}), Send(list_, A.map_, {Fn(F_fn_963, E2706)}), (Truthy(Get(E2706->V[3], A.error_)) ? Do(F_html, {Tpl(336), Get(E2706->V[3], A.error_)}) : Do(F_html, {Tpl(337), Send(Get(E2706->V[3], A.cols_), A.map_, {Fn(F_fn_965, E2706)}), Send(Get(E2706->V[3], A.rows_), A.map_, {Fn(F_fn_966, E2706)}), (Truthy(Get(E2706->V[3], A.more_)) ? V(K[2711]) : Do(F_plural, {FVal(LenN(Get(E2706->V[3], A.rows_))), V(A.row_)})), Do(F_fmt, {Get(E2706->V[3], A.ms_), FVal(1.)})}))});
}

/* openSheet, line 3026 */
FVal F_openSheet(const FCall& C)
{
	const FVal& s_ = C[0];
	if (Truthy(Do(F_heldBack, {})))
	{
		return FVal();
	}
	Do(F_closePops, {});
	Put(P->S_, A.sheet_, s_);
	Do(F_redrawAll, {});
	return FVal();
}

/* isExample, line 3027 */
FVal F_isExample(const FCall& C)
{
	return FVal(Is(Get(P->D_, A.key_), A.example_));
}

/* loadRecent, line 3028 */
FVal F_loadRecent(const FCall& C)
{
	Put(P->D_, A.recent_, Await(Do(N_recents, {})));
	Do(F_redrawAll, {});
	return FVal();
}

/* waiting, line 3029 */
FVal F_waiting(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& key_ = C[0];
	try
	{
		return (T4 = (T2 = JsonParse((T1 = Send(P->store_, A.get_, {(Add(Get(P->STORE_, A.draft_), key_))}), Truthy(T1) ? T1 : V(A.null_))), IsNil(T2) ? FVal() : (T3 = Get(T2, A.changes_), IsNil(T3) ? FVal() : FVal(LenN(T3)))), Truthy(T4) ? T4 : FVal(0.));
	}
	catch (const FThrow& Q1)
	{
		(void)Q1;
		{
			return FVal(0.);
		}
	}
	return FVal();
}

/* line 3030 */
static FVal F_fn_968(const FCall& C)
{
	const FVal& r_ = C[0];
	return FVal((!Same(Get(r_, A.key_), Get(P->D_, A.key_))));
}

/* act, line 3032 */
static FVal F_act_61(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_openRecent, {P0->V[0]});
}

/* line 3032 */
static FVal F_fn_969(const FCall& C)
{
	FEnvPtr E2668 = NewEnv(nullptr, 1);
	E2668->V[0] = C[0];
	return Obj({{A.label_, Get(E2668->V[0], A.name_)}, {A.icon_, V(A.db_)}, {A.id_, (Add(V(A.recent__), Get(E2668->V[0], A.key_)))}, {A.sub_, (Truthy(Do(F_waiting, {Get(E2668->V[0], A.key_)})) ? (Add(Do(F_plural, {Do(F_waiting, {Get(E2668->V[0], A.key_)}), V(A.change_)}), V(K[2715]))) : V(K[2716]))}, {A.act_, Fn(F_act_61, E2668)}});
}

/* act, line 3034 */
static FVal F_act_62(const FCall& C)
{
	return Do(F_newDatabase, {});
}

/* line 3036 */
static FVal F_fn_970(const FCall& C)
{
	const FVal& f_ = C[0];
	try
	{
		Do(F_openSheet, {Obj({{A.type_, V(A.import_)}, {A.pack_, Obj({{A.data_, Do(F_peek, {New(A.Uint8Array_, {Await(Send(f_, A.arrayBuffer_, {}))})})}})}, {A.name_, Get(f_, A.name_)}})});
	}
	catch (const FThrow& Q1)
	{
		FVal e_ = Q1.Value;
		{
			Do(F_toast, {Get(e_, A.message_), V(A.bad_)});
		}
	}
	return FVal();
}

/* act, line 3036 */
static FVal F_act_63(const FCall& C)
{
	return Do(N_pickFile, {Fn(F_fn_970, nullptr)});
}

/* act, line 3037 */
static FVal F_act_64(const FCall& C)
{
	return Do(F_openSheet, {Obj({{A.type_, V(A.database_)}})});
}

/* act, line 3038 */
static FVal F_act_65(const FCall& C)
{
	return Do(F_openSheet, {Obj({{A.type_, V(A.languages_)}})});
}

/* act, line 3038 */
static FVal F_act_66(const FCall& C)
{
	return Do(F_openSheet, {Obj({{A.type_, V(A.places_)}})});
}

/* act, line 3038 */
static FVal F_act_67(const FCall& C)
{
	return Do(F_openSheet, {Obj({{A.type_, V(A.asset_)}})});
}

/* act, line 3039 */
static FVal F_act_68(const FCall& C)
{
	return Do(N_download, {V(K[2731]), JsonText(Do(F_reviewSteps, {}), Null, V(K[2331]))});
}

/* act, line 3040 */
static FVal F_act_69(const FCall& C)
{
	return Do(F_openSheet, {Obj({{A.type_, V(A.help_)}})});
}

/* databaseMenu, line 3030 */
FVal F_databaseMenu(const FCall& C)
{
	FVal T1;
	double n_ = (LenN(Do(F_changes, {})) + LenN(Get(P->D_, A.added_)));
	FVal more_ = Send(Send((T1 = Get(P->D_, A.recent_), Truthy(T1) ? T1 : NewArr()), A.filter_, {Fn(F_fn_968, nullptr)}), A.slice_, {FVal(0.), FVal(5.)});
	return FArrB().Add(Obj({{A.label_, V(K[2712])}, {A.icon_, V(A.folder_)}, {A.key_, V(K[2713])}, {A.id_, V(A.openDb_)}, {A.sub_, V(K[2714])}, {A.act_, P->pickDatabase_}})).Spread(Send(more_, A.map_, {Fn(F_fn_969, nullptr)})).Spread((Truthy(Do(F_isExample, {})) ? NewArr() : Arr({Obj({{A.label_, Get(P->D_, A.exampleName_)}, {A.icon_, V(A.db_)}, {A.id_, V(A.openExample_)}, {A.sub_, (Truthy(Do(F_waiting, {V(A.example_)})) ? (Add(Do(F_plural, {Do(F_waiting, {V(A.example_)}), V(A.change_)}), V(K[2717]))) : V(K[2718]))}, {A.act_, P->swapToExample_}})}))).Add(Obj({{A.label_, V(K[2719])}, {A.icon_, V(A.plus_)}, {A.id_, V(A.newDb_)}, {A.act_, Fn(F_act_62, nullptr)}})).Add(V(K[192])).Add(Obj({{A.label_, V(A.Save_)}, {A.icon_, V(A.save_)}, {A.key_, V(K[2720])}, {A.id_, V(A.saveDb_)}, {A.disabled_, FVal((!Truthy(n_) && !!Truthy(Get(P->D_, A.handle_))))}, {A.act_, P->saveFile_}})).Add(Obj({{A.label_, V(K[2721])}, {A.icon_, V(A.down2_)}, {A.id_, V(A.saveAs_)}, {A.act_, P->saveFileAs_}})).Add(Obj({{A.label_, V(K[2722])}, {A.icon_, V(A.merge_)}, {A.id_, V(A.compareDb_)}, {A.sub_, V(K[2723])}, {A.act_, Fn(F_act_63, nullptr)}})).Add(Obj({{A.label_, V(K[2696])}, {A.icon_, V(A.undo_)}, {A.id_, V(A.discardDb_)}, {A.disabled_, FVal(!Truthy(n_))}, {A.act_, P->discardAll_}})).Add(Obj({{A.label_, V(K[2724])}, {A.icon_, V(A.info_)}, {A.id_, V(A.aboutDb_)}, {A.sub_, V(K[2725])}, {A.act_, Fn(F_act_64, nullptr)}})).Add(V(K[192])).Add(Obj({{A.label_, V(A.Languages_)}, {A.icon_, V(A.globe_)}, {A.id_, V(A.languages_)}, {A.sub_, V(K[2726])}, {A.act_, Fn(F_act_65, nullptr)}})).Add(Obj({{A.label_, V(A.Places_)}, {A.icon_, V(A.pin_)}, {A.id_, V(A.places_)}, {A.sub_, V(K[2727])}, {A.act_, Fn(F_act_66, nullptr)}})).Add(Obj({{A.label_, V(K[2728])}, {A.icon_, V(A.folder_)}, {A.id_, V(A.asset_move_)}, {A.act_, Fn(F_act_67, nullptr)}})).Add(Obj({{A.label_, V(K[2729])}, {A.icon_, V(A.list_)}, {A.id_, V(A.steps_)}, {A.sub_, V(K[2730])}, {A.act_, Fn(F_act_68, nullptr)}})).Add(V(K[192])).Add(Obj({{A.label_, V(K[2732])}, {A.icon_, V(A.help_)}, {A.key_, V(K[1348])}, {A.id_, V(A.help_)}, {A.act_, Fn(F_act_69, nullptr)}})).End();
}

/* line 3048 */
static FVal F_fn_971(const FCall& C)
{
	const FVal& c_ = C[0];
	return FVal(!Truthy(Send(Get(P->D_, A.refused_), A.has_, {(Add((Add(Get(c_, A.kind_), V(K[31]))), Get(c_, A.id_)))})));
}

/* line 3048 */
static FVal F_fn_972(const FCall& C)
{
	const FVal& c_ = C[0];
	return Do(F_diffRows, {(Truthy(Get(c_, A.from_)) ? Do(F_rowsOf, {Get(c_, A.kind_), Get(c_, A.from_), Get(P->S_, A.base_)}) : NewArr()), (Truthy(Get(c_, A.to_)) ? Do(F_rowsOf, {Get(c_, A.kind_), Get(c_, A.to_)}) : NewArr())});
}

/* patchStatements, line 3048 */
FVal F_patchStatements(const FCall& C)
{
	FVal list_ = Send(Send(Do(F_changes, {}), A.filter_, {Fn(F_fn_971, nullptr)}), A.flatMap_, {Fn(F_fn_972, nullptr)});
	return Do(F_inOrder, {list_});
}

/* line 3049 */
static FVal F_fn_973(const FCall& C)
{
	const FVal& s_ = C[0];
	return (Add(s_, V(K[1363])));
}

/* patchText, line 3049 */
FVal F_patchText(const FCall& C)
{
	return Send(FArrB().Spread(Send(Get(P->D_, A.added_), A.map_, {Fn(F_fn_973, nullptr)})).Spread(Send(Do(F_patchStatements, {}), A.map_, {P->sqlLine_})).End(), A.join_, {V(K[1210])});
}

/* line 3054 */
static FVal F_fn_975(const FCall& C)
{
	const FVal& c_ = C[0];
	return FVal(Is(Get(c_, A.field_), A.id_));
}

/* line 3054 */
static FVal F_fn_974(const FCall& C)
{
	FVal o_ = Obj({{A.who_, Null}});
	for (FIter Q1(Keys(P->LAY_)); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			if ((Truthy(Get(GetAt(P->LAY_, k_), A.t_)) && !Truthy(Send(P->HIDDEN_, A.includes_, {k_}))))
			{
				Put(o_, Get(Send(GetAt(P->COLS_, Get(GetAt(P->LAY_, k_), A.t_)), A.find_, {Fn(F_fn_975, nullptr)}), A.col_), k_);
			}
		}
	}
	return FObjB().Spread(o_).Set(A.fact_, V(A.fact_)).Set(A.type_, V(A.event_)).Set(A.cap_id_, V(A.attribute_)).Set(A.absorbed_by_, V(A.attribute_)).Set(A.rest_effect_, V(A.effect_)).Set(A.turns_into_, V(A.item_)).Set(A.inner_, V(A.container_)).Set(A.stock_item_, V(A.item_)).Set(A.item_, V(A.item_)).Set(A.effect_, V(A.effect_)).Set(A.attribute_, V(A.attribute_)).Set(A.quest_, V(A.quest_)).Set(A.next_dialogue_, V(A.dialogue_)).End();
}

/* ID_COLS, line 3054 */
FVal F_ID_COLS(const FCall& C)
{
	return Do(F_once, {V(A.idcols_), Fn(F_fn_974, nullptr)});
}

/* line 3070 */
static FVal F_fn_976(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal t_ = ItemAt(Q1, 0);
	FVal q_ = ItemAt(Q1, 1);
	return Arr({t_, Send(q_, A.replaceAll_, {V(K[2809]), P0->V[0]})});
}

/* askFor, line 3070 */
FVal F_askFor(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E2695 = NewEnv(nullptr, 1);
	const FVal& kind_ = C[0];
	E2695->V[0] = C[1];
	return Send(FArrB().Spread((T1 = GetAt(P->ASK_, kind_), Truthy(T1) ? T1 : (Truthy((T2 = GetAt(P->LAY_, kind_), IsNil(T2) ? FVal() : Get(T2, A.t_))) ? Arr({Arr({V(K[2733]), Cat({V(K[2804]), Get(GetAt(P->LAY_, kind_), A.t_), V(K[2805]), (T3 = GetAt(Get(P->D_, A.pk_), Get(GetAt(P->LAY_, kind_), A.t_)), IsNil(T3) ? FVal() : GetAt(T3, FVal(0.))), V(K[2806])})})}) : NewArr()))).Add(Arr({V(K[2807]), V(K[2808])})).End(), A.map_, {Fn(F_fn_976, E2695)});
}

/* line 3077 */
static FVal F_fn_977(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {P0->V[1], P0->V[0]});
}

/* Cell, line 3077 */
FVal F_Cell(const FCall& C)
{
	FEnvPtr E2704 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	FVal col_ = Get(Q1, A.col_);
	E2704->V[0] = Get(Q1, A.v_);
	E2704->V[1] = (!IsNull(E2704->V[0]) ? GetAt(Do(F_ID_COLS, {}), col_) : FVal(false));
	FVal r_ = (Truthy(E2704->V[1]) ? Do(F_rec, {E2704->V[1], E2704->V[0]}) : E2704->V[1]);
	if (IsNull(E2704->V[0]))
	{
		return Do(F_html, {Tpl(341)});
	}
	if (Truthy(r_))
	{
		return Do(F_html, {Tpl(342), Get(GetAt(P->KINDS_, E2704->V[1]), A.mod_), (Add((Add(E2704->V[1], V(K[31]))), E2704->V[0])), Fn(F_fn_977, E2704), P->RecArt_, E2704->V[1], r_, FVal(16.), E2704->V[0]});
	}
	if (IsType(E2704->V[0], A.number_))
	{
		return Do(F_html, {Tpl(343), E2704->V[0]});
	}
	if (IsA(E2704->V[0], A.Uint8Array_))
	{
		return Do(F_html, {Tpl(344), Do(F_plural, {FVal(LenN(E2704->V[0])), V(A.byte_)})});
	}
	return Do(F_html, {Tpl(345), ((LenN(E2704->V[0]) > 60.) ? Send(E2704->V[0], A.slice_, {FVal(0.), FVal(600.)}) : FVal()), E2704->V[0]});
}

/* line 3085 */
static FVal F_fn_979(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& c_ = C[0];
	return FVal(!Truthy((T1 = GetAt(Get(P->D_, A.pk_), Get(P0->V[0], A.table_)), IsNil(T1) ? FVal() : Send(T1, A.includes_, {c_}))));
}

/* show, line 3085 */
static FVal F_show_2(const FCall& C)
{
	const FVal& v_ = C[0];
	return ((IsNull(v_) || IsUndef(v_)) ? V(A.NULL_) : ((LenN(ToText(v_)) > 34.) ? (Add(Send(ToText(v_), A.slice_, {FVal(0.), FVal(32.)}), V(K[1358]))) : v_));
}

/* line 3085 */
static FVal F_fn_980(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	const FVal& j_ = C[1];
	FVal at_ = Send(Get(P0->V[0], A.cols_), A.indexOf_, {c_});
	FVal show_ = Fn(F_show_2, P0);
	return Do(F_html, {Tpl(348), c_, (Truthy(j_) ? V(K[58]) : V(K[5])), c_, (Truthy(Get(P0->V[0], A.from_)) ? Do(F_html, {Tpl(349), Call(show_, {GetAt(Get(P0->V[0], A.from_), at_)})}) : V(K[5])), Call(show_, {GetAt(Get(P0->V[0], A.args_), at_)})});
}

/* line 3085 */
static FVal F_fn_978(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E2718 = NewEnv(nullptr, 1);
	E2718->V[0] = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(347), i_, Get(E2718->V[0], A.op_), GetAt(Obj({{A.insert_, V(K[28])}, {A.delete_, V(K[25])}, {A.update_, V(K[2820])}}), Get(E2718->V[0], A.op_)), Get(E2718->V[0], A.table_), Send((T1 = Get(E2718->V[0], A.key_), Truthy(T1) ? T1 : NewArr()), A.join_, {V(K[6])}), (Is(Get(E2718->V[0], A.op_), A.delete_) ? V(K[5]) : Send(Send(Send((T2 = Get(E2718->V[0], A.cols_), Truthy(T2) ? T2 : NewArr()), A.filter_, {Fn(F_fn_979, E2718)}), A.slice_, {FVal(0.), FVal(6.)}), A.map_, {Fn(F_fn_980, E2718)}))});
}

/* RowList, line 3085 */
FVal F_RowList(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal list_ = Get(Q1, A.list_);
	return Do(F_html, {Tpl(346), Send(Send(list_, A.slice_, {FVal(0.), FVal(60.)}), A.map_, {Fn(F_fn_978, nullptr)}), ((LenN(list_) > 60.) ? Do(F_html, {Tpl(350), FVal((LenN(list_) - 60.))}) : V(K[5]))});
}

/* line 3092 */
static FVal F_fn_981(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal p_ = ItemAt(Q1, 0);
	return Send(P0->V[0], A.startsWith_, {p_});
}

/* line 3093 */
static FVal F_fn_982(const FCall& C)
{
	FVal T1;
	const FVal& x_ = C[0];
	return (T1 = FVal(LenN(Get(x_, A.kinds_))), Truthy(T1) ? Do(F_current, {Get(x_, A.id_)}) : T1);
}

/* see, line 3093 */
static FVal F_see_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& t_ = C[0];
	Call(P0->V[0], {});
	FVal c0_ = (T1 = Do(F_current, {}), Truthy(T1) ? T1 : Obj({{A.kind_, V(A.item_)}, {A.id_, V(K[5])}}));
	if (Is(Get(Get(P->S_, A.ui_), A.module_), A.home_))
	{
		FVal m_ = (T2 = Get(P0->V[2], A.size_), Truthy(T2) ? Send(P->MODULES_, A.find_, {Fn(F_fn_982, P0)}) : T2);
		if (Truthy(m_))
		{
			Put(Get(P->S_, A.ui_), A.module_, Get(m_, A.id_));
		}
	}
	Put(Get(Get(P->S_, A.ui_), A.st_), A.query_, Obj({{A.text_, Cat({V(K[2804]), t_, V(K[2827])})}, {A.auto_, FVal(false)}}));
	Do(F_openDock, {V(A.query_)});
	return c0_;
}

/* line 3095 */
static FVal F_fn_983(const FCall& C)
{
	const FVal& m_ = C[0];
	return Get(m_, A.id_);
}

/* line 3095 */
static FVal F_fn_984(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return Send(P0->V[2], A.has_, {m_});
}

/* line 3095 */
static FVal F_fn_987(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[3], {P0->V[0]});
}

/* line 3095 */
static FVal F_fn_986(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2740 = NewEnv(P0, 1);
	const FVal Q1 = C[0];
	E2740->V[0] = Get(Q1, A.t_);
	FVal n_ = Get(Q1, A.n_);
	FVal authored_ = Get(Q1, A.authored_);
	return Do(F_html, {Tpl(355), E2740->V[0], (Truthy(authored_) ? V(K[5]) : V(A.live2_)), (Truthy(authored_) ? V(K[2848]) : V(K[2849])), Fn(F_fn_987, E2740), E2740->V[0], (Truthy(Send(P0->V[1], A.get_, {E2740->V[0]})) ? Do(F_html, {Tpl(356), Send(P0->V[1], A.get_, {E2740->V[0]})}) : V(K[5])), Do(F_fmt, {n_})});
}

/* line 3095 */
static FVal F_fn_985(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return Do(F_html, {Tpl(353), m_, (Truthy(m_) ? m_ : V(A.home_)), (Truthy(m_) ? Do(F_html, {Tpl(354), Do(F_icon, {(Is(m_, A.home_) ? V(A.pen_) : Get(GetAt(P->MOD_, m_), A.icon_)), V(A.s_)}), (Is(m_, A.home_) ? V(K[2843]) : Get(GetAt(P->MOD_, m_), A.title_))}) : V(K[2844])), Send(Send(P0->V[2], A.get_, {m_}), A.map_, {Fn(F_fn_986, P0)})});
}

/* line 3097 */
static FVal F_fn_988(const FCall& C)
{
	const FVal& x_ = C[0];
	return Cat({Get(x_, A.t_), V(K[2859]), Send(Send(Get(x_, A.cols_), A.slice_, {FVal(0.), FVal(5.)}), A.join_, {V(K[1346])}), ((LenN(Get(x_, A.cols_)) > 5.) ? Cat({V(K[215]), FVal((LenN(Get(x_, A.cols_)) - 5.)), V(K[2860])}) : V(K[5]))});
}

/* line 3097 */
static FVal F_fn_989(const FCall& C)
{
	return Do(F_addColumns, {});
}

/* line 3097 */
static FVal F_fn_990(const FCall& C)
{
	const FVal& x_ = C[0];
	return FVal(LenN(Get(x_, A.cols_)));
}

/* line 3097 */
static FVal F_fn_992(const FCall& C)
{
	const FVal& t_ = C[0];
	return FVal(!Truthy(Send(Get(P->D_, A.has_), A.has_, {t_})));
}

/* line 3097 */
static FVal F_fn_991(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& m_ = C[0];
	return (T1 = FVal(LenN(Get(m_, A.kinds_))), Truthy(T1) ? Send(Do(F_tablesOfModule, {Get(m_, A.id_)}), A.some_, {Fn(F_fn_992, P0)}) : T1);
}

/* line 3097 */
static FVal F_fn_994(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_addTables, {Get(P0->V[0], A.id_)});
}

/* line 3097 */
static FVal F_fn_993(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2747 = NewEnv(P0, 1);
	E2747->V[0] = C[0];
	return Do(F_html, {Tpl(359), Get(E2747->V[0], A.id_), Fn(F_fn_994, E2747), Do(F_icon, {V(A.plus_)}), Get(E2747->V[0], A.title_)});
}

/* DatabaseSheet, line 3089 */
FVal F_DatabaseSheet(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7;
	FEnvPtr E2727 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E2727->V[0] = Get(Q1, A.close_);
	FVal c_ = Do(F_checks, {});
	E2727->V[1] = NewMap(FVal());
	for (FIter Q2(Do(F_patchStatements, {})); Q2.Next();)
	{
		FVal s_ = Q2.Value;
		{
			Send(E2727->V[1], A.set_, {Get(s_, A.table_), (Add((T1 = Send(E2727->V[1], A.get_, {Get(s_, A.table_)}), Truthy(T1) ? T1 : FVal(0.)), FVal(1.)))});
		}
	}
	FVal own_ = NewMap(FVal());
	for (FIter Q3(P->MODULES_); Q3.Next();)
	{
		FVal m_ = Q3.Value;
		{
			if (Truthy(LenN(Get(m_, A.kinds_))))
			{
				for (FIter Q4(Do(F_tablesOfModule, {Get(m_, A.id_)})); Q4.Next();)
				{
					FVal t_ = Q4.Value;
					{
						if (!Truthy(Send(own_, A.has_, {t_})))
						{
							Send(own_, A.set_, {t_, Get(m_, A.id_)});
						}
					}
				}
			}
		}
	}
	FVal areas_ = Arr({Arr({V(A.item__), V(A.items_)}), Arr({V(A.dynamic__), V(A.dynamic_)}), Arr({V(A.director__), V(A.director_)}), Arr({V(A.scenario__), V(A.scenarios_)}), Arr({V(A.simulation__), V(A.simulation_)}), Arr({V(A.attribute__), V(A.attributes_)}), Arr({V(A.effect__), V(A.effects_)}), Arr({V(A.loot__), V(A.loot_)}), Arr({V(A.dialogue_), V(A.dialogue_)}), Arr({V(A.quest__), V(A.quests_)}), Arr({V(A.rule__), V(A.rules_)}), Arr({V(A.progression__), V(A.progression_)}), Arr({V(A.interaction__), V(A.interactions_)}), Arr({V(A.editor__), V(A.home_)})});
	E2727->V[2] = NewMap(FVal());
	for (FIter Q5(Send(FArrB().Spread(Get(P->D_, A.has_)).End(), A.sort_, {})); Q5.Next();)
	{
		FEnvPtr E2731 = NewEnv(E2727, 1);
		E2731->V[0] = Q5.Value;
		FVal m_ = (T4 = (T2 = Send(own_, A.get_, {E2731->V[0]}), Truthy(T2) ? T2 : (T3 = Send(areas_, A.find_, {Fn(F_fn_981, E2731)}), IsNil(T3) ? FVal() : GetAt(T3, FVal(1.)))), Truthy(T4) ? T4 : V(K[5]));
		if (!Truthy(Send(E2727->V[2], A.has_, {m_})))
		{
			Send(E2727->V[2], A.set_, {m_, NewArr()});
		}
		(T5 = Send(E2727->V[2], A.get_, {m_}), Send(T5, A.push_, {Obj({{A.t_, E2731->V[0]}, {A.authored_, (T6 = Send(own_, A.has_, {E2731->V[0]}), Truthy(T6) ? T6 : Send(E2731->V[0], A.startsWith_, {V(A.editor__)}))}, {A.n_, GetAt(GetAt(Get(GetAt(Send(Get(P->D_, A.live_), A.exec_, {Cat({V(K[2825]), E2731->V[0], V(K[2826])})}), 0.), A.values_), 0.), 0.)}})}));
	}
	E2727->V[3] = Fn(F_see_1, E2727);
	return Do(F_html, {Tpl(351), P->SheetFrame_, Get(P->D_, A.name_), E2727->V[0], (Truthy(Do(F_isExample, {})) ? (Add(Get(P->HOME_, A.example_), V(K[2834]))) : (Truthy(Get(P->D_, A.handle_)) ? V(K[2835]) : (Add(Get(P->HOME_, A.copy_), V(K[2836]))))), Do(F_html, {Tpl(352), P->pickDatabase_, Do(F_icon, {V(A.folder_)}), P->saveFileAs_, Do(F_icon, {V(A.down2_)}), Get(c_, A.version_), Do(F_fmt, {FVal((Num(Get(P->D_, A.bytes_)) / 1024.)), FVal(0.)}), Do(F_plural, {Get(Get(P->D_, A.has_), A.size_), V(A.table_)})}), Send(Send(FArrB().Spread(Send(Send(P->MODULES_, A.slice_, {FVal(1.)}), A.map_, {Fn(F_fn_983, E2727)})).Add(V(A.home_)).Add(V(K[5])).End(), A.filter_, {Fn(F_fn_984, E2727)}), A.map_, {Fn(F_fn_985, E2727)}), (Truthy(LenN(Get(c_, A.whole_))) ? V(A.bad_) : V(A.ok_)), Do(F_icon, {(Truthy(LenN(Get(c_, A.whole_))) ? V(A.x_) : V(A.check_))}), (Truthy(LenN(Get(c_, A.whole_))) ? GetAt(Get(c_, A.whole_), 0.) : V(K[2850])), (Truthy(LenN(Get(c_, A.keys_))) ? V(A.bad_) : V(A.ok_)), Do(F_icon, {(Truthy(LenN(Get(c_, A.keys_))) ? V(A.x_) : V(A.check_))}), (Truthy(LenN(Get(c_, A.keys_))) ? Cat({GetAt(GetAt(Get(c_, A.keys_), 0.), 0.), V(K[2851]), GetAt(GetAt(Get(c_, A.keys_), 0.), 2.)}) : V(K[2852])), ((Truthy(Get(Get(P->D_, A.refused_), A.size_)) || Truthy(Get(P->D_, A.worldError_))) ? V(A.bad_) : V(A.ok_)), Do(F_icon, {((Truthy(Get(Get(P->D_, A.refused_), A.size_)) || Truthy(Get(P->D_, A.worldError_))) ? V(A.x_) : V(A.check_))}), (Truthy(Get(Get(P->D_, A.refused_), A.size_)) ? Cat({Do(F_plural, {Get(Get(P->D_, A.refused_), A.size_), V(A.record_)}), V(K[2853])}) : (Truthy(Get(P->D_, A.worldError_)) ? (Add(V(K[2854]), Get(P->D_, A.worldError_))) : V(K[2855]))), (T7 = Get(P->D_, A.note_), Truthy(T7) ? Do(F_html, {Tpl(357), Get(P->D_, A.note_)}) : T7), ((LenN(Do(F_missingColumns, {})) > 0.) ? Do(F_html, {Tpl(358), Send(Send(Send(Do(F_missingColumns, {}), A.slice_, {FVal(0.), FVal(3.)}), A.map_, {Fn(F_fn_988, E2727)}), A.join_, {V(K[1513])}), Fn(F_fn_989, E2727), Do(F_icon, {V(A.plus_)}), Do(F_plural, {Do(F_sum, {Send(Do(F_missingColumns, {}), A.map_, {Fn(F_fn_990, E2727)})}), V(A.column_)})}) : FVal(false)), ((Truthy(LenN(Do(F_changes, {}))) || Truthy(LenN(Get(P->D_, A.added_)))) ? Cat({Do(F_plural, {FVal((LenN(Do(F_patchStatements, {})) + LenN(Get(P->D_, A.added_)))), V(A.statement_)}), V(K[2861])}) : V(K[2862])), Send(Send(P->MODULES_, A.filter_, {Fn(F_fn_991, E2727)}), A.map_, {Fn(F_fn_993, E2727)}), P->SheetFrame_});
}

/* add, line 3100 */
static FVal F_add_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	if (!Truthy(Send(P0->V[0], A.trim_, {})))
	{
		return FVal();
	}
	FVal r_ = Do(F_createRecord, {V(A.place_), P0->V[0]});
	if (Truthy(r_))
	{
		Call(P0->V[1], {V(K[5])});
	}
	return FVal();
}

/* line 3101 */
static FVal F_fn_996(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((Is(Get(Get(x_, A.to_), A.kind_), A.place_) && (Same(Get(Get(x_, A.to_), A.id_), P0->V[0]))));
}

/* line 3101 */
static FVal F_fn_997(const FCall& C)
{
	const FVal& x_ = C[0];
	return (Add(Get(Get(x_, A.from_), A.kind_), Get(Get(x_, A.from_), A.id_)));
}

/* line 3101 */
static FVal F_fn_999(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.title_, P0->V[0]);
	return FVal();
}

/* line 3101 */
static FVal F_fn_1000(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& w_ = C[0];
	return Send(w_, A.add_, {V(A.place_), Obj({{A.id_, P1->V[0]}, {A.title_, P0->V[0]}})});
}

/* line 3101 */
static FVal F_fn_998(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2754 = NewEnv(P0, 1);
	E2754->V[0] = C[0];
	return (Truthy(P0->V[1]) ? Do(F_change, {V(A.place_), P0->V[0], V(K[2873]), Fn(F_fn_999, E2754), (Add(V(A.place_), P0->V[0]))}) : Do(F_edit, {V(K[2874]), Fn(F_fn_1000, E2754)}));
}

/* line 3101 */
static FVal F_fn_1001(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	return Send(w_, A.drop_, {V(A.place_), P0->V[0]});
}

/* act, line 3101 */
static FVal F_act_70(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_edit, {V(K[2877]), Fn(F_fn_1001, P0)});
}

/* line 3101 */
static FVal F_fn_995(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2751 = NewEnv(P0, 2);
	const FVal Q1 = AsList(C[0]);
	E2751->V[0] = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	E2751->V[1] = Do(F_rec, {V(A.place_), E2751->V[0]});
	double n_ = LenN(Do(F_uniq, {Send(Send(Do(F_allRefs, {}), A.filter_, {Fn(F_fn_996, E2751)}), A.map_, {Fn(F_fn_997, E2751)})}));
	return Do(F_html, {Tpl(361), E2751->V[0], Do(F_icon, {V(A.pin_)}), P->Text_, t_, (Add(V(K[2872]), E2751->V[0])), Fn(F_fn_998, E2751), E2751->V[0], (Truthy(n_) ? Do(F_plural, {FVal(n_), V(A.use_)}) : V(A.unused_)), Do(F_btn, {Obj({{A.icon_, V(A.trash_)}, {A.kind_, V(K[2303])}, {A.tip_, (Truthy(n_) ? V(K[2875]) : V(K[2876]))}, {A.disabled_, FVal((!!Truthy(n_) || !Truthy(E2751->V[1])))}, {A.act_, Fn(F_act_70, E2751)}})})});
}

/* line 3101 */
static FVal F_fn_1002(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Call(P0->V[1], {Get(Get(e_, A.target_), A.value_)});
}

/* line 3101 */
static FVal F_fn_1003(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if (Is(Get(e_, A.key_), A.Enter_))
	{
		Call(P0->V[2], {});
	}
	return FVal();
}

/* PlacesSheet, line 3099 */
FVal F_PlacesSheet(const FCall& C)
{
	FEnvPtr E2749 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	FVal close_ = Get(Q1, A.close_);
	const FVal Q2 = Do(F_useState, {V(K[5])});
	const FVal Q3 = AsList(Q2);
	E2749->V[0] = ItemAt(Q3, 0);
	E2749->V[1] = ItemAt(Q3, 1);
	E2749->V[2] = Fn(F_add_4, E2749);
	return Do(F_html, {Tpl(360), P->SheetFrame_, close_, Send(Do(F_placeList, {}), A.map_, {Fn(F_fn_995, E2749)}), E2749->V[0], Fn(F_fn_1002, E2749), Fn(F_fn_1003, E2749), Do(F_btn, {Obj({{A.icon_, V(A.plus_)}, {A.label_, V(A.Add_)}, {A.act_, E2749->V[2]}, {A.disabled_, FVal(!Truthy(Send(E2749->V[0], A.trim_, {})))}})}), P->SheetFrame_});
}

/* q, line 3088 */
static FVal F_q_1(const FCall& C)
{
	FVal T1, T2;
	const FVal& s_ = C[0];
	return (T2 = (T1 = GetAt(Send(Get(P->D_, A.live_), A.exec_, {s_}), FVal(0.)), IsNil(T1) ? FVal() : Get(T1, A.values_)), Truthy(T2) ? T2 : NewArr());
}

/* line 3088 */
static FVal F_fn_1005(const FCall& C)
{
	const FVal& v_ = C[0];
	return GetAt(v_, 0.);
}

/* line 3088 */
static FVal F_fn_1006(const FCall& C)
{
	const FVal& v_ = C[0];
	return FVal(!Is(v_, A.ok_));
}

/* line 3088 */
static FVal F_fn_1004(const FCall& C)
{
	FVal q_ = Fn(F_q_1, nullptr);
	return Obj({{A.whole_, Send(Send(Call(q_, {V(K[2878])}), A.map_, {Fn(F_fn_1005, nullptr)}), A.filter_, {Fn(F_fn_1006, nullptr)})}, {A.keys_, Send(Call(q_, {V(K[2879])}), A.slice_, {FVal(0.), FVal(5.)})}, {A.version_, GetAt(GetAt(Call(q_, {V(K[2880])}), 0.), 0.)}});
}

/* checks, line 3088 */
FVal F_checks(const FCall& C)
{
	return Do(F_once, {V(A.dbchecks_), Fn(F_fn_1004, nullptr)});
}

/* line 3109 */
static FVal F_fn_1007(const FCall& C)
{
	const FVal& L_ = C[0];
	return Do(F_html, {Tpl(363), Get(L_, A.id_), (Add(V(K[2884]), Get(L_, A.effect_))), P->RecArt_, Do(F_rec, {V(A.effect_), Get(L_, A.effect_)}), FVal(18.)});
}

/* Hud, line 3106 */
FVal F_Hud(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal Q1 = C[0];
	FVal w_ = Get(Q1, A.w_);
	FVal who_ = Get(Q1, A.who_);
	FVal compact_ = Get(Q1, A.compact_);
	FVal o_ = GetAt(Get(w_, A.owners_), who_);
	if (!Truthy(o_))
	{
		return Null;
	}
	FVal vit_ = Do(F_vitals, {w_, who_});
	FVal hp_ = Do(F_attrOf, {w_, who_, Get(vit_, A.main_)});
	FVal en_ = Do(F_attrOf, {w_, who_, Get(vit_, A.second_)});
	FVal wa_ = Do(F_attrOf, {w_, who_, Get(vit_, A.shield_)});
	FVal live_ = Do(F_liveOf, {w_, who_});
	return Do(F_html, {Tpl(362), P->Face_, Get(o_, A.face_), FVal((Truthy(compact_) ? 34. : 44.)), FVal(false), Get(o_, A.name_), Send(Send(live_, A.slice_, {FVal(0.), FVal(7.)}), A.map_, {Fn(F_fn_1007, nullptr)}), (T1 = Get(hp_, A.held_), Truthy(T1) ? Do(F_html, {Tpl(364), Obj({{A.width_, (Add(FVal(((Num(Get(hp_, A.value_)) / Num(Get(hp_, A.max_))) * 100.)), V(K[29])))}}), Obj({{A.width_, (Add(FVal(((Num(Get(hp_, A.value_)) / Num(Get(hp_, A.max_))) * 100.)), V(K[29])))}}), (T3 = (T2 = Get(wa_, A.held_), Truthy(T2) ? FVal((Gt(Get(wa_, A.value_), 0.))) : T2), Truthy(T3) ? Do(F_html, {Tpl(365), Obj({{A.width_, (Add(FVal(JsMin({100., ((Num(Get(wa_, A.value_)) / Num(Get(hp_, A.max_))) * 100.)})), V(K[29])))}})}) : T3), Do(F_fmt, {Get(hp_, A.value_)}), Do(F_fmt, {Get(hp_, A.max_)}), ((Truthy(Get(wa_, A.held_)) && (Gt(Get(wa_, A.value_), 0.))) ? Cat({V(K[2889]), Do(F_fmt, {Get(wa_, A.value_)})}) : V(K[5]))}) : T1), (T5 = (T4 = Get(en_, A.held_), Truthy(T4) ? FVal(!Truthy(compact_)) : T4), Truthy(T5) ? Do(F_html, {Tpl(366), Obj({{A.width_, (Add(FVal(((Num(Get(en_, A.value_)) / Num(Get(en_, A.max_))) * 100.)), V(K[29])))}})}) : T5)});
}

/* line 3114 */
static FVal F_fn_1009(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((!Same(Get(Get(x_, A.from_), A.id_), P0->V[2])));
}

/* line 3114 */
static FVal F_fn_1008(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& c_ = C[0];
	FVal m_ = Obj({{A.attribute_, Get(c_, A.attribute_)}, {A.op_, (T1 = Get(c_, A.op_), Truthy(T1) ? T1 : V(A.add_))}, {A.layer_, Get(c_, A.layer_)}, {A.amount_, Do(F_amountOf, {Get(c_, A.amount_), Obj({{A.w_, P0->V[0]}, {A.target_, P0->V[1]}, {A.source_, P0->V[1]}, {A.level_, P0->V[3]}})})}, {A.key_, V(A.try_)}});
	FVal now_ = Do(F_attrOf, {P0->V[0], P0->V[1], Get(c_, A.attribute_)});
	if (!Truthy(Get(now_, A.held_)))
	{
		return Null;
	}
	if (Truthy(P0->V[4]))
	{
		FVal mods_ = Send(Do(F_modsOf, {P0->V[0], P0->V[1], Get(c_, A.attribute_)}), A.filter_, {Fn(F_fn_1009, P0)});
		FVal d_ = Get(now_, A.def_);
		FVal base_ = Get(now_, A.base_);
		FVal f_ = Get(Do(F_fold, {base_, mods_, d_}), A.value_);
		return Obj({{A.a_, Get(c_, A.attribute_)}, {A.before_, Do(F_clamp, {(Truthy(Get(d_, A.whole_)) ? FVal(JsRound(Num(f_))) : f_), Get(now_, A.min_), Get(now_, A.max_)})}, {A.after_, Get(now_, A.value_)}});
	}
	return Obj({{A.a_, Get(c_, A.attribute_)}, {A.before_, Get(now_, A.value_)}, {A.after_, Get(Do(F_attrOf, {P0->V[0], P0->V[1], Get(c_, A.attribute_), Obj({{A.extra_, Arr({m_})}})}), A.value_)}});
}

/* grantDelta, line 3112 */
FVal F_grantDelta(const FCall& C)
{
	FVal T1;
	FEnvPtr E2763 = NewEnv(nullptr, 5);
	E2763->V[0] = C[0];
	E2763->V[1] = C[1];
	E2763->V[2] = C[2];
	E2763->V[3] = C[3];
	E2763->V[4] = C[4];
	FVal e_ = Do(F_rec, {V(A.effect_), E2763->V[2]});
	if (!Truthy(e_))
	{
		return NewArr();
	}
	return Send(Send((T1 = Get(e_, A.while_active_), Truthy(T1) ? T1 : NewArr()), A.map_, {Fn(F_fn_1008, E2763)}), A.filter_, {W.Boolean_});
}

/* line 3127 */
static FVal F_fn_1010(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_change, {P0->V[0], P0->V[1], (Add((Add(V(K[2899]), Send(Get(P0->V[2], A.title_), A.toLowerCase_, {}))), V(K[1433]))), Get(P0->V[2], A.drop_)});
}

/* Behaviour, line 3127 */
FVal F_Behaviour(const FCall& C)
{
	FEnvPtr E2791 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	FVal k_ = Get(Q1, A.k_);
	E2791->V[0] = Get(Q1, A.kind_);
	E2791->V[1] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	FVal children_ = Get(Q1, A.children_);
	FVal tools_ = Get(Q1, A.tools_);
	E2791->V[2] = GetAt(P->BEHAVE_, k_);
	return Do(F_html, {Tpl(367), Do(F_icon, {Get(E2791->V[2], A.icon_)}), Get(E2791->V[2], A.title_), tools_, (Add(V(K[2898]), Get(E2791->V[2], A.title_))), Fn(F_fn_1010, E2791), Do(F_icon, {V(A.x_)}), children_});
}

/* line, line 3131 */
static FVal F_line_25(const FCall& C)
{
	const FVal& tone_ = C[0];
	const FVal& t_ = C[1];
	const FVal& k_ = C[2];
	return Do(F_html, {Tpl(368), k_, Cat({V(K[2496]), tone_}), t_});
}

/* line 3133 */
static FVal F_fn_1011(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	Do(F_setField, {P0->V[0], P0->V[1], V(A.description_), Get(Get(e_, A.target_), A.value_), V(K[2911])});
	Put(Get(Get(e_, A.target_), A.style_), A.height_, V(A.auto_));
	Put(Get(Get(e_, A.target_), A.style_), A.height_, (Add(Get(Get(e_, A.target_), A.scrollHeight_), V(A.px_))));
	return FVal();
}

/* line 3133 */
static FVal F_fn_1013(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Put(Get(P0->V[0], A.style_), A.height_, V(A.auto_));
	Put(Get(P0->V[0], A.style_), A.height_, (Add(Get(P0->V[0], A.scrollHeight_), V(A.px_))));
	return FVal();
}

/* line 3133 */
static FVal F_fn_1012(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2796 = NewEnv(P0, 1);
	E2796->V[0] = C[0];
	if (Truthy(E2796->V[0]))
	{
		Call(W.requestAnimationFrame_, {Fn(F_fn_1013, E2796)});
	}
	return FVal();
}

/* line 3134 */
static FVal F_fn_1014(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	const FVal& a_ = C[0];
	const FVal& i_ = C[1];
	FVal e_ = (T1 = Get(a_, A.effect_), Truthy(T1) ? Do(F_rec, {V(A.effect_), Get(a_, A.effect_)}) : T1);
	FVal t_ = (T2 = e_, IsNil(T2) ? FVal() : (T3 = Get(T2, A.on_tick_), IsNil(T3) ? FVal() : GetAt(T3, FVal(0.))));
	return Call(P0->V[3], {V(K[2912]), Do(F_html, {Tpl(371), (Truthy(e_) ? ((Truthy(t_) && Is(Get(e_, A.lifetime_), A.instant_)) ? Cat({((Ge(Do(F_amountOf, {Get(t_, A.amount_), Obj({{A.inputs_, Get(a_, A.inputs_)}})}), 0.)) ? V(A.Restores_) : V(A.Takes_)), V(K[6]), Do(F_fmt, {FVal(FMath::Abs(Num(Do(F_amountOf, {Get(t_, A.amount_), Obj({{A.inputs_, Get(a_, A.inputs_)}})}))))}), V(K[6]), (T4 = Do(F_rec, {V(A.attribute_), Get(t_, A.attribute_)}), IsNil(T4) ? FVal() : Send(Get(T4, A.title_), A.toLowerCase_, {}))}) : GetAt(Send(Do(F_effectSay, {e_}), A.split_, {V(K[1513])}), 0.)) : Do(F_planText, {a_}))}), (Add(V(A.u_), i_))});
}

/* line 3135 */
static FVal F_fn_1016(const FCall& C)
{
	FVal T1;
	const FVal& x_ = C[0];
	return Cat({Do(F_signed, {Do(F_tidy, {FVal((Num(Get(x_, A.after_)) - Num(Get(x_, A.before_))))})}), V(K[6]), (T1 = Do(F_rec, {V(A.attribute_), Get(x_, A.a_)}), IsNil(T1) ? FVal() : Send(Get(T1, A.title_), A.toLowerCase_, {}))});
}

/* line 3135 */
static FVal F_fn_1015(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6;
	const FVal& g_ = C[0];
	const FVal& i_ = C[1];
	FVal d_ = Do(F_grantDelta, {P0->V[2], Get(P0->V[2], A.who_), Get(g_, A.effect_), (Add(FVal(1.), (T2 = (T1 = Get(g_, A.level_), IsNil(T1) ? FVal() : Get(T1, A.plus_)), Truthy(T2) ? T2 : FVal(0.))))});
	FVal e_ = Do(F_rec, {V(A.effect_), Get(g_, A.effect_)});
	return Call(P0->V[3], {V(K[2914]), Do(F_html, {Tpl(372), (T6 = (T5 = GetAt(P->WHERE_, (T4 = (T3 = Get(g_, A.in_), IsNil(T3) ? FVal() : GetAt(T3, FVal(0.))), Truthy(T4) ? T4 : V(A.equipment_))), IsNil(T5) ? FVal() : GetAt(T5, FVal(0.))), Truthy(T6) ? T6 : V(A.Held_)), (Truthy(LenN(d_)) ? Send(Send(d_, A.map_, {Fn(F_fn_1016, P0)}), A.join_, {V(K[1346])}) : (Truthy(e_) ? Send(GetAt(Send(Do(F_effectSay, {e_}), A.split_, {V(K[1513])}), 0.), A.replace_, {V(K[2916]), V(A.It_)}) : V(K[1358])))}), (Add(V(A.g_), i_))});
}

/* line 3136 */
static FVal F_fn_1017(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& a_ = C[0];
	const FVal& i_ = C[1];
	return Call(P0->V[3], {V(K[2917]), Do(F_html, {Tpl(373), (T2 = (T1 = Do(F_rec, {V(A.effect_), Get(a_, A.effect_)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : Do(F_planText, {a_}))}), (Add(V(A.s_), i_))});
}

/* ItemCard, line 3129 */
FVal F_ItemCard(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15;
	FEnvPtr E2793 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E2793->V[0] = Get(Q1, A.kind_);
	E2793->V[1] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	E2793->V[2] = Get(P->S_, A.world_);
	FVal use_ = (T2 = (T1 = Get(r_, A.traits_), IsNil(T1) ? FVal() : Get(T1, A.use_)), Truthy(T2) ? T2 : NewArr());
	FVal n_ = Do(F_countItem, {E2793->V[2], Get(E2793->V[2], A.who_), E2793->V[1]});
	E2793->V[3] = Fn(F_line_25, E2793);
	return Do(F_html, {Tpl(369), P->RecArt_, r_, FVal(104.), ((Gt(Get(r_, A.max_stack_), 1.)) ? Do(F_html, {Tpl(370), Do(F_fmt, {Get(r_, A.max_stack_)})}) : FVal(false)), (T3 = Get(r_, A.title_), Truthy(T3) ? T3 : V(A.Unnamed_)), (T5 = Send(Send((T4 = Get(r_, A.tags_), Truthy(T4) ? T4 : NewArr()), A.map_, {P->words_}), A.join_, {V(K[1469])}), Truthy(T5) ? T5 : V(K[2910])), (T6 = Get(r_, A.description_), Truthy(T6) ? T6 : V(K[5])), Fn(F_fn_1011, E2793), Fn(F_fn_1012, E2793), Send(use_, A.map_, {Fn(F_fn_1014, E2793)}), Send((T7 = Get(r_, A.gives_), Truthy(T7) ? T7 : NewArr()), A.map_, {Fn(F_fn_1015, E2793)}), Send((T9 = (T8 = Get(r_, A.traits_), IsNil(T8) ? FVal() : Get(T8, A.strikes_)), Truthy(T9) ? T9 : NewArr()), A.map_, {Fn(F_fn_1017, E2793)}), (T10 = Get(r_, A.lasts_), Truthy(T10) ? Call(E2793->V[3], {V(K[2919]), Do(F_html, {Tpl(374), Do(F_timeText, {Get(r_, A.lasts_)})}), V(A.l_)}) : T10), (T11 = Get(r_, A.inner_), Truthy(T11) ? Call(E2793->V[3], {V(K[2921]), Do(F_html, {Tpl(375), (Truthy((T12 = Do(F_rec, {V(A.container_), Get(r_, A.inner_)}), IsNil(T12) ? FVal() : (T13 = Get(T12, A.slot_names_), IsNil(T13) ? FVal() : FVal(LenN(T13))))) ? Do(F_plural, {FVal(LenN(Get(Do(F_rec, {V(A.container_), Get(r_, A.inner_)}), A.slot_names_))), V(A.gem_)}) : Do(F_plural, {(T15 = (T14 = Do(F_rec, {V(A.container_), Get(r_, A.inner_)}), IsNil(T14) ? FVal() : Get(T14, A.slots_)), Truthy(T15) ? T15 : FVal(0.)), V(A.place_)}))}), V(A.i_)}) : T11), (Is(Get(r_, A.stays_), A.player_) ? Call(E2793->V[3], {V(K[2923]), V(K[2924]), V(A.b_)}) : FVal(false)), P->Art_, FVal(15.), Do(F_fmt, {Get(r_, A.value_)}), Do(F_fmt, {Get(r_, A.weight_)}), (Truthy(n_) ? Cat({Send(P->W_, A.name_, {E2793->V[2], Get(E2793->V[2], A.who_)}), V(K[2925]), Do(F_fmt, {n_})}) : V(K[5]))});
}

/* line 3141 */
static FVal F_fn_1018(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.width_, P0->V[0]);
	Put(d_, A.height_, P0->V[1]);
	return FVal();
}

/* move, line 3141 */
static FVal F_move_15(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E2804 = NewEnv(P0, 2);
	const FVal& m_ = C[0];
	E2804->V[0] = Do(F_clamp, {FVal(JsRound(((Num(Get(m_, A.x_)) - Num(Get(P0->V[0], A.left_))) / Num(P1->V[2])))), FVal(1.), P1->V[3]});
	E2804->V[1] = Do(F_clamp, {FVal(JsRound(((Num(Get(m_, A.y_)) - Num(Get(P0->V[0], A.top_))) / Num(P1->V[2])))), FVal(1.), P1->V[4]});
	if (((!Same(E2804->V[0], Get(Do(F_rec, {P1->V[0], P1->V[1]}), A.width_))) || (!Same(E2804->V[1], Get(Do(F_rec, {P1->V[0], P1->V[1]}), A.height_)))))
	{
		Do(F_change, {P1->V[0], P1->V[1], V(A.Resize_), Fn(F_fn_1018, E2804), (Add(P1->V[1], V(A.foot_)))});
	}
	return FVal();
}

/* size, line 3141 */
static FVal F_size_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2803 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	Send(e_, A.stopPropagation_, {});
	E2803->V[0] = Send(Send(Get(e_, A.currentTarget_), A.closest_, {V(K[2926])}), A.getBoundingClientRect_, {});
	Do(F_drag, {e_, Obj({{A.cursor_, V(K[2927])}, {A.move_, Fn(F_move_15, E2803)}})});
	return FVal();
}

/* line 3142 */
static FVal F_fn_1020(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& x_ = C[0];
	Put(x_, A.width_, Do(F_clamp, {(Add((T1 = Get(x_, A.width_), Truthy(T1) ? T1 : FVal(1.)), GetAt(P0->V[0], 0.))), FVal(1.), P1->V[3]}));
	Put(x_, A.height_, Do(F_clamp, {(Add((T2 = Get(x_, A.height_), Truthy(T2) ? T2 : FVal(1.)), GetAt(P0->V[0], 1.))), FVal(1.), P1->V[4]}));
	return FVal();
}

/* line 3142 */
static FVal F_fn_1019(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2806 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	E2806->V[0] = GetAt(Obj({{A.ArrowRight_, Arr({FVal(1.), FVal(0.)})}, {A.ArrowLeft_, Arr({FVal((-1.)), FVal(0.)})}, {A.ArrowDown_, Arr({FVal(0.), FVal(1.)})}, {A.ArrowUp_, Arr({FVal(0.), FVal((-1.))})}}), Get(e_, A.key_));
	if (Truthy(E2806->V[0]))
	{
		Send(e_, A.preventDefault_, {});
		Do(F_change, {P0->V[0], P0->V[1], V(A.Resize_), Fn(F_fn_1020, E2806), (Add(P0->V[1], V(A.foot_)))});
	}
	return FVal();
}

/* Footprint, line 3139 */
FVal F_Footprint(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E2802 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E2802->V[0] = Get(Q1, A.kind_);
	E2802->V[1] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	E2802->V[2] = FVal(26.);
	E2802->V[3] = FVal(6.);
	E2802->V[4] = FVal(4.);
	FVal w_ = (T1 = Get(r_, A.width_), Truthy(T1) ? T1 : FVal(1.));
	FVal h_ = (T2 = Get(r_, A.height_), Truthy(T2) ? T2 : FVal(1.));
	FVal size_ = Fn(F_size_1, E2802);
	return Do(F_html, {Tpl(376), Cat({V(K[2095]), FVal((Num(E2802->V[3]) * Num(E2802->V[2]))), V(K[2096]), FVal((Num(E2802->V[4]) * Num(E2802->V[2]))), V(K[2934]), E2802->V[2], V(A.px_)}), Cat({V(K[2095]), FVal((Num(w_) * Num(E2802->V[2]))), V(K[2096]), FVal((Num(h_) * Num(E2802->V[2]))), V(A.px_)}), P->RecArt_, r_, FVal(((JsMin({Num(w_), Num(h_)}) * Num(E2802->V[2])) - 4.)), size_, Fn(F_fn_1019, E2802), w_, h_, ((Same(w_, h_)) ? V(K[2935]) : V(K[2936]))});
}

/* ItemStage, line 3144 */
FVal F_ItemStage(const FCall& C)
{
	const FVal& p_ = C[0];
	return (Is(Get(p_, A.view_), A.bag_) ? Do(F_html, {Tpl(377), P->BagStage_, p_}) : (Is(Get(p_, A.view_), A.sheet_) ? Do(F_html, {Tpl(378), P->ItemSheet_, p_}) : (Is(Get(p_, A.kind_), A.recipe_) ? Do(F_html, {Tpl(379), P->RecipeStage_, p_}) : (Is(Get(p_, A.kind_), A.container_) ? Do(F_html, {Tpl(380), P->BoxStage_, p_}) : Do(F_html, {Tpl(381), P->ItemMain_, p_})))));
}

/* line 3146 */
static FVal F_fn_1021(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Send(GetAt(P->BEHAVE_, k_), A.has_, {P0->V[2]});
}

/* line 3146 */
static FVal F_fn_1022(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal(!Truthy(Send(GetAt(P->BEHAVE_, k_), A.has_, {P0->V[2]})));
}

/* line 3146 */
static FVal F_fn_1023(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return Send(Get(p_, A.path_), A.startsWith_, {P0->V[0]});
}

/* line 3146 */
static FVal F_fn_1024(const FCall& C)
{
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(382), i_, (Is(Get(p_, A.level_), A.error_) ? V(A.fieldbad_) : V(K[2938])), Get(p_, A.msg_)});
}

/* pr, line 3146 */
static FVal F_pr_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2813 = NewEnv(P0, 1);
	E2813->V[0] = C[0];
	return Send(Send(Do(F_problemsOf, {P0->V[0], P0->V[1]}), A.filter_, {Fn(F_fn_1023, E2813)}), A.map_, {Fn(F_fn_1024, E2813)});
}

/* tryUse, line 3147 */
static FVal F_tryUse_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FVal w0_ = P0->V[3];
	FVal given_ = FVal(false);
	if (!Truthy(Do(F_countItem, {P0->V[3], Get(P0->V[3], A.who_), P0->V[1]})))
	{
		(w0_ = Do(F_clone, {P0->V[3]}));
		FVal g_ = Do(F_giveItem, {w0_, Get(w0_, A.who_), P0->V[1], FVal(1.)});
		if (!Truthy(Get(g_, A.ok_)))
		{
			return Do(F_toast, {(T1 = Get(g_, A.say_), Truthy(T1) ? T1 : GetAt(P->WHY_, Get(g_, A.why_))), V(A.bad_)});
		}
		(given_ = FVal(true));
	}
	FVal res_ = Do(F_keep, {Do(F_commit, {(Add(V(K[2939]), Get(P0->V[2], A.title_))), w0_, FArrB().Add(Obj({{A.do_, V(A.item_take_)}, {A.item_, P0->V[1]}, {A.count_, FVal(1.)}})).Spread(Get(Get(P0->V[2], A.traits_), A.use_)).End(), NewObj(), V(A.items_)})});
	Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.used_, Obj({{A.ok_, Get(res_, A.ok_)}, {A.given_, given_}, {A.trace_, Get(res_, A.trace_)}, {A.at_, FVal(DateNow())}})}})});
	return FVal();
}

/* line 3150 */
static FVal F_fn_1026(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(K[1547]), (Truthy(LenN(v_)) ? v_ : FVal()), V(K[2950])});
}

/* line 3150 */
static FVal F_fn_1027(const FCall& C)
{
	const FVal& t_ = C[0];
	const FVal& i_ = C[1];
	return Arr({ToText(i_), t_});
}

/* line 3151 */
static FVal F_fn_1029(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	return Call(P0->V[0], {GetAt(Get(n_, A.gives_), P1->V[1]), n_});
}

/* set, line 3151 */
static FVal F_set_6(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E2822 = NewEnv(P0, 1);
	E2822->V[0] = C[0];
	const FVal& label_ = C[1];
	return Do(F_change, {P1->V[0], P1->V[1], label_, Fn(F_fn_1029, E2822)});
}

/* line 3151 */
static FVal F_fn_1031(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	Put(q_, A.effect_, P0->V[0]);
	return FVal();
}

/* line 3151 */
static FVal F_fn_1030(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2824 = NewEnv(P0, 1);
	E2824->V[0] = C[0];
	return Call(P0->V[2], {Fn(F_fn_1031, E2824), V(K[2960])});
}

/* line 3151 */
static FVal F_fn_1035(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((!Same(z_, P0->V[0])));
}

/* line 3151 */
static FVal F_fn_1034(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& q_ = C[0];
	FVal a_ = (T1 = Get(q_, A.in_), Truthy(T1) ? T1 : Arr({V(A.equipment_)}));
	Put(q_, A.in_, (Truthy(Send(a_, A.includes_, {P0->V[0]})) ? ((LenN(a_) > 1.) ? Send(a_, A.filter_, {Fn(F_fn_1035, P0)}) : a_) : FArrB().Spread(a_).Add(P0->V[0]).End()));
	return FVal();
}

/* line 3151 */
static FVal F_fn_1033(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[2], {Fn(F_fn_1034, P0), V(K[2961])});
}

/* line 3151 */
static FVal F_fn_1032(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E2826 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E2826->V[0] = ItemAt(Q1, 0);
	const FVal Q2 = AsList(ItemAt(Q1, 1));
	FVal t_ = ItemAt(Q2, 0);
	FVal ic_ = ItemAt(Q2, 1);
	return Do(F_html, {Tpl(388), E2826->V[0], Do(F_cx, {V(A.chip_), (T2 = Send((T1 = Get(P0->V[0], A.in_), Truthy(T1) ? T1 : Arr({V(A.equipment_)})), A.includes_, {E2826->V[0]}), Truthy(T2) ? V(A.on_) : T2)}), ToText(Send((T5 = Get(P0->V[0], A.in_), Truthy(T5) ? T5 : Arr({V(A.equipment_)})), A.includes_, {E2826->V[0]})), Fn(F_fn_1033, E2826), Do(F_icon, {ic_, V(A.s_)}), t_});
}

/* line 3151 */
static FVal F_fn_1036(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& n_ = C[0];
	Send(Get(n_, A.gives_), A.splice_, {P0->V[1], FVal(1.)});
	return FVal();
}

/* act, line 3151 */
static FVal F_act_71(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_change, {P1->V[0], P1->V[1], V(K[2962]), Fn(F_fn_1036, P0)});
}

/* line 3152 */
static FVal F_fn_1038(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& q_ = C[0];
	Put(q_, A.level_, (Is(P0->V[0], A.level_) ? Obj({{A.state_, V(A.level_)}, {A.plus_, (T2 = (T1 = Get(q_, A.level_), IsNil(T1) ? FVal() : Get(T1, A.plus_)), Truthy(T2) ? T2 : FVal(0.))}}) : (Truthy((T3 = Get(q_, A.level_), IsNil(T3) ? FVal() : Get(T3, A.plus_))) ? Obj({{A.plus_, Get(Get(q_, A.level_), A.plus_)}}) : FVal())));
	return FVal();
}

/* line 3152 */
static FVal F_fn_1037(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2832 = NewEnv(P0, 1);
	E2832->V[0] = C[0];
	return Call(P0->V[2], {Fn(F_fn_1038, E2832), V(K[2963])});
}

/* line 3152 */
static FVal F_fn_1040(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	Put(q_, A.level_, FObjB().Spread(Get(q_, A.level_)).Set(A.plus_, FVal(JsMax({0., JsRound(Num(P0->V[0]))}))).End());
	return FVal();
}

/* line 3152 */
static FVal F_fn_1039(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2834 = NewEnv(P0, 1);
	E2834->V[0] = C[0];
	return Call(P0->V[2], {Fn(F_fn_1040, E2834), V(K[2963])});
}

/* line 3152 */
static FVal F_fn_1041(const FCall& C)
{
	FVal T1;
	const FVal& c_ = C[0];
	return Do(F_html, {Tpl(390), Get(c_, A.a_), (T1 = Do(F_rec, {V(A.attribute_), Get(c_, A.a_)}), IsNil(T1) ? FVal() : Get(T1, A.title_)), Do(F_fmt, {Get(c_, A.before_)}), Do(F_icon, {V(A.arrow_), V(A.s_)}), Do(F_fmt, {Get(c_, A.after_)})});
}

/* line 3151 */
static FVal F_fn_1028(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6;
	FEnvPtr E2821 = NewEnv(P0, 3);
	E2821->V[0] = C[0];
	E2821->V[1] = C[1];
	FVal lv_ = (Add(FVal(1.), (T2 = (T1 = Get(E2821->V[0], A.level_), IsNil(T1) ? FVal() : Get(T1, A.plus_)), Truthy(T2) ? T2 : FVal(0.))));
	FVal d_ = Do(F_grantDelta, {P0->V[3], Get(P0->V[3], A.who_), Get(E2821->V[0], A.effect_), lv_});
	E2821->V[2] = Fn(F_set_6, E2821);
	return Do(F_html, {Tpl(387), E2821->V[1], P->Ref_, Get(E2821->V[0], A.effect_), Fn(F_fn_1030, E2821), Send(Entries(P->WHERE_), A.map_, {Fn(F_fn_1032, E2821)}), ((LenN(Get(P0->V[2], A.gives_)) > 1.) ? Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2303])}, {A.tip_, V(A.Remove_)}, {A.act_, Fn(F_act_71, E2821)}})}) : FVal(false)), Do(F_html, {Tpl(389), P->Seg_, (Truthy((T3 = Get(E2821->V[0], A.level_), IsNil(T3) ? FVal() : Get(T3, A.state_))) ? V(A.level_) : V(A.fixed_)), Fn(F_fn_1037, E2821), Arr({Arr({V(A.fixed_), V(A.Fixed_)}), Arr({V(A.level_), V(K[2964])})})}), P->SayNum_, (T5 = (T4 = Get(E2821->V[0], A.level_), IsNil(T4) ? FVal() : Get(T4, A.plus_)), Truthy(T5) ? T5 : FVal(0.)), Fn(F_fn_1039, E2821), Send(d_, A.map_, {Fn(F_fn_1041, E2821)}), (!Truthy(LenN(d_)) ? Do(F_html, {Tpl(391), Do(F_effectSay, {(T6 = Do(F_rec, {V(A.effect_), Get(E2821->V[0], A.effect_)}), Truthy(T6) ? T6 : NewObj())})}) : FVal(false)), Call(P0->V[7], {Cat({V(K[1549]), E2821->V[1]})})});
}

/* line 3152 */
static FVal F_fn_1043(const FCall& C)
{
	FVal T1;
	const FVal& n_ = C[0];
	(T1 = Get(n_, A.gives_), Send(T1, A.push_, {Obj({{A.as_, (Add(V(A.bonus__), FVal((LenN(Get(n_, A.gives_)) + 1.))))}, {A.effect_, Do(F_like, {V(A.effect_), V(A.momentum_)})}, {A.in_, Arr({V(A.equipment_)})}})}));
	return FVal();
}

/* line 3152 */
static FVal F_fn_1042(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_change, {P0->V[0], P0->V[1], V(K[2968]), Fn(F_fn_1043, P0)});
}

/* line 3153 */
static FVal F_fn_1044(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(K[1548]), (Truthy(LenN(v_)) ? v_ : FVal()), V(K[2970])});
}

/* line 3154 */
static FVal F_fn_1045(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.lasts_), FVal(JsMax({1., JsRound((Num(v_) * 3600.))})), V(K[2979])});
}

/* line 3154 */
static FVal F_fn_1046(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((!Same(Get(q_, A.id_), P0->V[1])));
}

/* line 3154 */
static FVal F_fn_1047(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.turns_into_), v_, V(K[2981])});
}

/* line 3155 */
static FVal F_fn_1048(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.inner_), v_, V(K[2986])});
}

/* line 3156 */
static FVal F_fn_1049(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.stays_), (Is(v_, A.free_) ? FVal() : v_), V(K[2992])});
}

/* line 3156 */
static FVal F_fn_1050(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.most_owned_), v_, V(K[2996])});
}

/* line 3157 */
static FVal F_fn_1054(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((!Same(z_, Get(P0->V[0], A.name_))));
}

/* line 3157 */
static FVal F_fn_1053(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.also_fills_, (Truthy(Send(Get(d_, A.also_fills_), A.includes_, {Get(P0->V[0], A.name_)})) ? Send(Get(d_, A.also_fills_), A.filter_, {Fn(F_fn_1054, P0)}) : FArrB().Spread(Get(d_, A.also_fills_)).Add(Get(P0->V[0], A.name_)).End()));
	return FVal();
}

/* line 3157 */
static FVal F_fn_1052(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_change, {P1->V[0], P1->V[1], V(K[2999]), Fn(F_fn_1053, P0)});
}

/* line 3157 */
static FVal F_fn_1051(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2846 = NewEnv(P0, 1);
	E2846->V[0] = C[0];
	return Do(F_html, {Tpl(399), Get(E2846->V[0], A.name_), Do(F_cx, {V(A.chip_), (T1 = Send(Get(P0->V[2], A.also_fills_), A.includes_, {Get(E2846->V[0], A.name_)}), Truthy(T1) ? V(A.on_) : T1)}), Fn(F_fn_1052, E2846), Do(F_words, {Get(E2846->V[0], A.name_)})});
}

/* line 3158 */
static FVal F_fn_1055(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(K[3003]), v_, V(K[3004])});
}

/* line 3158 */
static FVal F_fn_1056(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(K[3005]), FVal(JsMax({0., Num(v_)})), V(K[3006])});
}

/* line 3150 */
static FVal F_fn_1025(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& k_ = C[0];
	return (Is(k_, A.use_) ? Do(F_html, {Tpl(384), P->Behaviour_, k_, k_, P0->V[0], P0->V[1], P0->V[2], Do(F_html, {Tpl(385), P0->V[8], Do(F_icon, {V(A.play_)})}), P->PlanEdit_, Get(Get(P0->V[2], A.traits_), A.use_), P0->V[4], Fn(F_fn_1026, P0), ((Truthy(Get(P0->V[6], A.used_)) && ((DateNow() - Num(Get(Get(P0->V[6], A.used_), A.at_))) < 60000.)) ? FromEntries(Send(Send(Get(Get(P0->V[6], A.used_), A.trace_), A.slice_, {FVal(1.)}), A.map_, {Fn(F_fn_1027, P0)})) : Null), Call(P0->V[7], {V(K[1547])}), P->Hud_, P0->V[3], Get(P0->V[3], A.who_), P->Behaviour_}) : (Is(k_, A.gives_) ? Do(F_html, {Tpl(386), P->Behaviour_, k_, k_, P0->V[0], P0->V[1], P0->V[2], Send(Get(P0->V[2], A.gives_), A.map_, {Fn(F_fn_1028, P0)}), Fn(F_fn_1042, P0), Do(F_icon, {V(A.plus_), V(A.s_)}), P->Behaviour_}) : (Is(k_, A.strikes_) ? Do(F_html, {Tpl(392), P->Behaviour_, k_, k_, P0->V[0], P0->V[1], P0->V[2], P->PlanEdit_, Get(Get(P0->V[2], A.traits_), A.strikes_), Fn(F_fn_1044, P0), P->Behaviour_}) : (Is(k_, A.spoil_) ? Do(F_html, {Tpl(393), P->Behaviour_, k_, k_, P0->V[0], P0->V[1], P0->V[2], P->RecArt_, P0->V[2], FVal(40.), P->SayNum_, Do(F_tidy, {FVal((Num(Get(P0->V[2], A.lasts_)) / 3600.))}), Fn(F_fn_1045, P0), ((Ge(Get(P0->V[2], A.lasts_), 86400.)) ? (Add(V(K[1346]), Do(F_timeText, {Get(P0->V[2], A.lasts_)}))) : V(K[5])), (Truthy(Get(P0->V[2], A.turns_into_)) ? Do(F_html, {Tpl(394), P->RecArt_, Do(F_rec, {V(A.item_), Get(P0->V[2], A.turns_into_)}), FVal(40.)}) : Do(F_html, {Tpl(395), Do(F_icon, {V(A.x_)})})), P->Ref_, Get(P0->V[2], A.turns_into_), Fn(F_fn_1046, P0), Fn(F_fn_1047, P0), Call(P0->V[7], {V(A.turns_into_)}), Call(P0->V[7], {V(A.lasts_)}), P->Behaviour_}) : (Is(k_, A.inner_) ? Do(F_html, {Tpl(396), P->Behaviour_, k_, k_, P0->V[0], P0->V[1], P0->V[2], P->Ref_, Get(P0->V[2], A.inner_), Fn(F_fn_1048, P0), P->MiniBox_, Do(F_rec, {V(A.container_), Get(P0->V[2], A.inner_)}), Call(P0->V[7], {V(A.max_stack_)}), Call(P0->V[7], {V(A.inner_)}), P->Behaviour_}) : (Is(k_, A.keep_) ? Do(F_html, {Tpl(397), P->Behaviour_, k_, k_, P0->V[0], P0->V[1], P0->V[2], P->Seg_, (T1 = Get(P0->V[2], A.stays_), Truthy(T1) ? T1 : V(A.free_)), Fn(F_fn_1049, P0), Arr({Arr({V(A.free_), V(K[2993])}), Arr({V(A.player_), V(K[2994])}), Arr({V(A.container_), V(K[2995])})}), P->Num_, Get(P0->V[2], A.most_owned_), FVal(Endless), FVal(1.), Fn(F_fn_1050, P0), P->Behaviour_}) : (Is(k_, A.hands_) ? Do(F_html, {Tpl(398), P->Behaviour_, k_, k_, P0->V[0], P0->V[1], P0->V[2], Send((T3 = (T2 = Do(F_wearDef, {}), IsNil(T2) ? FVal() : Get(T2, A.slot_names_)), Truthy(T3) ? T3 : NewArr()), A.map_, {Fn(F_fn_1051, P0)}), P->Behaviour_}) : Do(F_html, {Tpl(400), P->Behaviour_, k_, k_, P0->V[0], P0->V[1], P0->V[2], P->Seg_, Get(Get(Get(P0->V[2], A.traits_), A.place_), A.surface_), Fn(F_fn_1055, P0), Arr({Arr({V(A.floor_), V(A.Floor_)}), Arr({V(A.wall_), V(A.Wall_)}), Arr({V(A.ceiling_), V(A.Ceiling_)})}), P->SayNum_, Get(Get(Get(P0->V[2], A.traits_), A.place_), A.clear_), Fn(F_fn_1056, P0), P->Behaviour_}))))))));
}

/* line 3159 */
static FVal F_fn_1059(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& d_ = C[0];
	(T1 = d_, T2 = Get(T1, A.traits_), Truthy(T2) ? T2 : Put(T1, A.traits_, NewObj()));
	Send(GetAt(P->BEHAVE_, P0->V[0]), A.add_, {d_});
	return FVal();
}

/* act, line 3159 */
static FVal F_act_72(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_change, {P1->V[0], P1->V[1], (Add((Add(V(K[3007]), Send(Get(GetAt(P->BEHAVE_, P0->V[0]), A.title_), A.toLowerCase_, {}))), V(K[1433]))), Fn(F_fn_1059, P0)});
}

/* line 3159 */
static FVal F_fn_1058(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2853 = NewEnv(P0, 1);
	E2853->V[0] = C[0];
	return Obj({{A.label_, Get(GetAt(P->BEHAVE_, E2853->V[0]), A.title_)}, {A.sub_, Get(GetAt(P->BEHAVE_, E2853->V[0]), A.sub_)}, {A.icon_, Get(GetAt(P->BEHAVE_, E2853->V[0]), A.icon_)}, {A.act_, Fn(F_act_72, E2853)}});
}

/* line 3159 */
static FVal F_fn_1057(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Send(P0->V[5], A.map_, {Fn(F_fn_1058, P0)}), Obj({{A.width_, FVal(300.)}})});
}

/* ItemMain, line 3145 */
FVal F_ItemMain(const FCall& C)
{
	FEnvPtr E2810 = NewEnv(nullptr, 9);
	const FVal Q1 = C[0];
	E2810->V[0] = Get(Q1, A.kind_);
	E2810->V[1] = Get(Q1, A.id_);
	E2810->V[2] = Get(Q1, A.r_);
	E2810->V[3] = Get(P->S_, A.world_);
	E2810->V[4] = Obj({{A.w_, E2810->V[3]}, {A.who_, Get(E2810->V[3], A.who_)}, {A.target_, Do(F_foeOf, {E2810->V[3]})}});
	FVal has_ = Send(Keys(P->BEHAVE_), A.filter_, {Fn(F_fn_1021, E2810)});
	E2810->V[5] = Send(Keys(P->BEHAVE_), A.filter_, {Fn(F_fn_1022, E2810)});
	E2810->V[6] = Do(F_uiOf, {E2810->V[0], E2810->V[1]});
	E2810->V[7] = Fn(F_pr_1, E2810);
	E2810->V[8] = Fn(F_tryUse_1, E2810);
	return Do(F_html, {Tpl(383), P->ItemCard_, E2810->V[0], E2810->V[1], E2810->V[2], P->Footprint_, E2810->V[0], E2810->V[1], E2810->V[2], Send(has_, A.map_, {Fn(F_fn_1025, E2810)}), Fn(F_fn_1057, E2810), Do(F_icon, {V(A.plus_)}), (Truthy(LenN(has_)) ? V(K[3008]) : V(K[3009]))});
}

/* line 3169 */
static FVal F_fn_1061(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Send(P1->V[3], A.start_, {e_, P1->V[0], P0->V[0]});
}

/* line 3169 */
static FVal F_fn_1062(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	Send(e_, A.preventDefault_, {});
	Send(P1->V[3], A.menu_, {e_, P1->V[0], P0->V[0]});
	return FVal();
}

/* line 3169 */
static FVal F_fn_1063(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Send(P1->V[3], A.quick_, {P1->V[0], P0->V[0]});
}

/* line 3169 */
static FVal F_fn_1064(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	if (Is(Get(e_, A.key_), A.Enter_))
	{
		Send(P1->V[3], A.quick_, {P1->V[0], P0->V[0]});
	}
	return FVal();
}

/* line 3168 */
static FVal F_fn_1060(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E2860 = NewEnv(P0, 1);
	E2860->V[0] = C[0];
	FVal it_ = Do(F_rec, {V(A.item_), Get(E2860->V[0], A.item_)});
	const FVal Q1 = (Truthy(P0->V[5]) ? Arr({FVal(1.), FVal(1.)}) : Do(F_sizeOfStack, {E2860->V[0]}));
	const FVal Q2 = AsList(Q1);
	FVal a_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	FVal mine_ = FVal((Same((T1 = P0->V[2], IsNil(T1) ? FVal() : Get(Get(T1, A.stack_), A.id_)), Get(E2860->V[0], A.id_))));
	return Do(F_html, {Tpl(401), Get(E2860->V[0], A.id_), Do(F_cx, {V(A.piece_), (Truthy(mine_) ? V(A.held_) : mine_), ((Same(P0->V[4], Get(E2860->V[0], A.item_))) ? V(A.lit_) : FVal(false))}), (Truthy(P0->V[2]) ? FVal() : (Add(V(K[2414]), Get(E2860->V[0], A.item_)))), Cat({V(K[3012]), FVal((Num((Truthy(P0->V[5]) ? FVal(0.) : Get(E2860->V[0], A.x_))) * Num(P0->V[1]))), V(K[3013]), FVal((Num((Truthy(P0->V[5]) ? Get(E2860->V[0], A.x_) : Get(E2860->V[0], A.y_))) * Num(P0->V[1]))), V(K[3014]), FVal((Num(a_) * Num(P0->V[1]))), V(K[2096]), FVal((Num(b_) * Num(P0->V[1]))), V(A.px_)}), Cat({(T2 = it_, IsNil(T2) ? FVal() : Get(T2, A.title_)), V(K[1470]), Get(E2860->V[0], A.n_)}), Fn(F_fn_1061, E2860), Fn(F_fn_1062, E2860), Fn(F_fn_1063, E2860), Fn(F_fn_1064, E2860), P->RecArt_, it_, FVal(((JsMin({Num(a_), Num(b_)}) * Num(P0->V[1])) - 8.)), ((Gt(Get(E2860->V[0], A.n_), 1.)) ? Do(F_html, {Tpl(402), Do(F_fmt, {Get(E2860->V[0], A.n_)})}) : FVal(false))});
}

/* line 3170 */
static FVal F_fn_1065(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	return Do(F_html, {Tpl(404), Get(s_, A.name_), Cat({V(K[3017]), FVal((Num(i_) * Num(P0->V[1]))), V(K[2096]), P0->V[1], V(K[3018]), (Add(P0->V[1], FVal(8.))), V(A.px_)}), Do(F_title, {Get(s_, A.name_)})});
}

/* BagGrid, line 3165 */
FVal F_BagGrid(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E2859 = NewEnv(nullptr, 6);
	const FVal Q1 = C[0];
	E2859->V[0] = Get(Q1, A.bag_);
	E2859->V[1] = Get(Q1, A.cell_);
	if (IsUndef(E2859->V[1])) E2859->V[1] = P->CELL_;
	E2859->V[2] = Get(Q1, A.hold_);
	E2859->V[3] = Get(Q1, A.setHold_);
	E2859->V[4] = Get(Q1, A.focus_);
	FVal onDrop_ = Get(Q1, A.onDrop_);
	FVal d_ = Do(F_rec, {V(A.container_), Get(E2859->V[0], A.def_)});
	FVal w_ = Get(P->S_, A.world_);
	if (!Truthy(d_))
	{
		return Null;
	}
	E2859->V[5] = FVal(!!Truthy((T1 = Get(d_, A.slot_names_), IsNil(T1) ? FVal() : FVal(LenN(T1)))));
	FVal cols_ = (Truthy(E2859->V[5]) ? FVal(1.) : (T2 = Get(d_, A.columns_), Truthy(T2) ? T2 : FVal(1.)));
	FVal rows_ = (Truthy(E2859->V[5]) ? FVal(LenN(Get(d_, A.slot_names_))) : Do(F_rowsOfBag, {d_}));
	FVal over_ = ((Truthy(E2859->V[2]) && (Same(Get(E2859->V[2], A.over_), Get(E2859->V[0], A.id_)))) ? E2859->V[2] : Null);
	FVal pieces_ = Send(Get(E2859->V[0], A.stacks_), A.map_, {Fn(F_fn_1060, E2859)});
	return Do(F_html, {Tpl(403), Do(F_cx, {V(A.baggrid_), (Truthy(E2859->V[5]) ? V(A.named_) : E2859->V[5])}), Get(E2859->V[0], A.id_), Cat({V(K[2095]), FVal((Truthy(E2859->V[5]) ? 190. : (Num(cols_) * Num(E2859->V[1])))), V(K[2096]), FVal((Num(rows_) * Num(E2859->V[1]))), V(K[2934]), E2859->V[1], V(A.px_)}), (Truthy(E2859->V[5]) ? Send(Get(d_, A.slot_names_), A.map_, {Fn(F_fn_1065, E2859)}) : E2859->V[5]), pieces_, (Truthy(over_) ? Do(F_html, {Tpl(405), Do(F_cx, {V(A.aimbox_), (T3 = Get(over_, A.why_), Truthy(T3) ? V(A.no_) : T3)}), Cat({V(K[3012]), FVal((Truthy(E2859->V[5]) ? 0. : (Num(Get(over_, A.x_)) * Num(E2859->V[1])))), V(K[3013]), FVal((Num((Truthy(E2859->V[5]) ? Get(over_, A.x_) : Get(over_, A.y_))) * Num(E2859->V[1]))), V(K[3014]), FVal((Num((Truthy(E2859->V[5]) ? FVal(1.) : GetAt(Get(over_, A.size_), 0.))) * Num(E2859->V[1]))), V(K[2096]), FVal((Num((Truthy(E2859->V[5]) ? FVal(1.) : GetAt(Get(over_, A.size_), 1.))) * Num(E2859->V[1]))), V(A.px_)})}) : over_)});
}

/* roleOf, line 3173 */
static FVal F_roleOf_1(const FCall& C)
{
	FVal T1;
	const FVal& b_ = C[0];
	return (T1 = Do(F_rec, {V(A.container_), Get(b_, A.def_)}), IsNil(T1) ? FVal() : Get(T1, A.role_));
}

/* line 3173 */
static FVal F_fn_1066(const FCall& C)
{
	const FVal& c_ = C[0];
	return FVal(Is(Get(c_, A.role_), A.equipment_));
}

/* line 3173 */
static FVal F_fn_1067(const FCall& C)
{
	const FVal& c_ = C[0];
	return FVal(Is(Get(c_, A.role_), A.bag_));
}

/* line 3173 */
static FVal F_fn_1068(const FCall& C)
{
	const FVal& c_ = C[0];
	return FVal(!Is(Get(c_, A.role_), A.equipment_));
}

/* line 3173 */
static FVal F_fn_1069(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& b_ = C[0];
	return FVal(!Is(Call(P0->V[6], {b_}), A.equipment_));
}

/* line 3173 */
static FVal F_fn_1070(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& b_ = C[0];
	return FVal(Is(Call(P0->V[6], {b_}), A.equipment_));
}

/* line 3173 */
static FVal F_fn_1071(const FCall& C)
{
	const FVal& b_ = C[0];
	return FVal(!Truthy(Get(b_, A.owner_)));
}

/* line 3173 */
static FVal F_fn_1072(const FCall& C)
{
	const FVal& c_ = C[0];
	return FVal(Is(Get(c_, A.role_), A.storage_));
}

/* put, line 3174 */
static FVal F_put_9(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	Put(P0->V[3], A.current_, v_);
	Call(P0->V[2], {v_});
	return FVal();
}

/* bagAt, line 3175 */
static FVal F_bagAt_1(const FCall& C)
{
	FVal T1;
	const FVal& x_ = C[0];
	const FVal& y_ = C[1];
	FVal g_ = (T1 = Send(W.document_, A.elementFromPoint_, {x_, y_}), IsNil(T1) ? FVal() : Send(T1, A.closest_, {V(K[3019])}));
	if (!Truthy(g_))
	{
		return Null;
	}
	FVal q_ = Send(g_, A.getBoundingClientRect_, {});
	return Obj({{A.id_, Get(Get(g_, A.dataset_), A.bag_)}, {A.px_, FVal((Num(x_) - Num(Get(q_, A.left_))))}, {A.py_, FVal((Num(y_) - Num(Get(q_, A.top_))))}});
}

/* get, line 3176 */
static FVal F_get_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& bid_ = C[0];
	return (T1 = GetAt(Get(Get(P->S_, A.world_), A.bags_), bid_), Truthy(T1) ? T1 : ((Same(bid_, Get(P0->V[8], A.id_))) ? P0->V[8] : Null));
}

/* line 3178 */
static FVal F_fn_1073(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal((Same(Get(k_, A.id_), Get(P0->V[0], A.id_))));
}

/* line 3179 */
static FVal F_fn_1074(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	if ((Same(Get(o_, A.id_), Get(P0->V[0], A.id_))))
	{
		return FVal(false);
	}
	if (Truthy(P0->V[4]))
	{
		return FVal((Same(Get(o_, A.x_), P0->V[1])));
	}
	const FVal Q1 = Do(F_sizeOfStack, {o_});
	const FVal Q2 = AsList(Q1);
	FVal a_ = ItemAt(Q2, 0);
	FVal b_ = ItemAt(Q2, 1);
	return FVal(((((Ge(P0->V[1], Get(o_, A.x_))) && (Lt(P0->V[1], (Add(Get(o_, A.x_), a_))))) && (Ge(P0->V[2], Get(o_, A.y_)))) && (Lt(P0->V[2], (Add(Get(o_, A.y_), b_))))));
}

/* line 3181 */
static FVal F_fn_1075(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal((!Same(k_, P0->V[3])));
}

/* line 3182 */
static FVal F_fn_1076(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal((!Same(Get(k_, A.id_), Get(P0->V[0], A.id_))));
}

/* line 3182 */
static FVal F_fn_1077(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal((!Same(Get(k_, A.id_), Get(P0->V[0], A.id_))));
}

/* move, line 3177 */
static FVal F_move_16(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	FEnvPtr E2878 = NewEnv(P0, 5);
	const FVal& from_ = C[0];
	E2878->V[0] = C[1];
	const FVal& to_ = C[2];
	E2878->V[1] = C[3];
	E2878->V[2] = C[4];
	const FVal& turn_ = C[5];
	FVal n_ = C[6];
	if (IsUndef(n_)) n_ = Get(E2878->V[0], A.n_);
	FVal nw_ = Do(F_clone, {Get(P->S_, A.world_)});
	if (!Truthy(GetAt(Get(nw_, A.bags_), to_)))
	{
		(T1 = Get(nw_, A.bags_), Put(T1, to_, Do(F_clone, {Call(P0->V[13], {to_})})));
	}
	FVal A_ = GetAt(Get(nw_, A.bags_), from_);
	FVal B_ = GetAt(Get(nw_, A.bags_), to_);
	E2878->V[3] = Send(Get(A_, A.stacks_), A.find_, {Fn(F_fn_1073, E2878)});
	FVal it_ = Do(F_rec, {V(A.item_), Get(E2878->V[0], A.item_)});
	E2878->V[4] = (T2 = Get(Do(F_rec, {V(A.container_), Get(B_, A.def_)}), A.slot_names_), IsNil(T2) ? FVal() : FVal(LenN(T2)));
	FVal under_ = Send(Get(B_, A.stacks_), A.find_, {Fn(F_fn_1074, E2878)});
	FVal why_ = Null;
	FVal what_ = Cat({((Gt(n_, 1.)) ? (Add(Do(F_fmt, {n_}), V(K[6]))) : V(K[5])), Get(it_, A.title_)});
	if (((Truthy(under_) && (Same(Get(under_, A.item_), Get(E2878->V[0], A.item_)))) && (Gt(Get(it_, A.max_stack_), 1.))))
	{
		double add_ = JsMin({Num(n_), (Num(Get(it_, A.max_stack_)) - Num(Get(under_, A.n_)))});
		if (!Truthy(add_))
		{
			(why_ = V(A.no_place_));
		}
		else
		{
			(T3 = under_, T4 = Get(T3, A.n_), Put(T3, A.n_, Add(T4, FVal(add_))));
			(T5 = E2878->V[3], T6 = Get(T5, A.n_), Put(T5, A.n_, FVal(Num(T6) - add_)));
			if (!Truthy(Get(E2878->V[3], A.n_)))
			{
				Put(A_, A.stacks_, Send(Get(A_, A.stacks_), A.filter_, {Fn(F_fn_1075, E2878)}));
			}
		}
	}
	else
	{
		FVal piece_ = FObjB().Spread(E2878->V[3]).Set(A.x_, E2878->V[1]).Set(A.y_, (Truthy(E2878->V[4]) ? FVal(0.) : E2878->V[2])).Set(A.turn_, turn_).Set(A.n_, n_).Spread(((Lt(n_, Get(E2878->V[3], A.n_))) ? Obj({{A.id_, (Add(V(A.s_), FVal(Step(P->stackSeq_, 1, true))))}}) : NewObj())).End();
		FVal tB_ = FObjB().Spread(B_).Set(A.stacks_, (((Same(from_, to_)) && (Same(n_, Get(E2878->V[3], A.n_)))) ? Send(Get(B_, A.stacks_), A.filter_, {Fn(F_fn_1076, E2878)}) : Get(B_, A.stacks_))).End();
		(why_ = Do(F_cannotPlace, {nw_, tB_, piece_, E2878->V[1], (Truthy(E2878->V[4]) ? FVal(0.) : E2878->V[2])}));
		if (!Truthy(why_))
		{
			if ((Same(n_, Get(E2878->V[3], A.n_))))
			{
				Put(A_, A.stacks_, Send(Get(A_, A.stacks_), A.filter_, {Fn(F_fn_1077, E2878)}));
			}
			else
			{
				(T7 = E2878->V[3], T8 = Get(T7, A.n_), Put(T7, A.n_, FVal(Num(T8) - Num(n_))));
			}
			Send(Get(GetAt(Get(nw_, A.bags_), to_), A.stacks_), A.push_, {piece_});
		}
	}
	FVal label_ = Cat({V(K[2632]), what_, V(K[1214]), Send(Get(Do(F_rec, {V(A.container_), Get(Call(P0->V[13], {to_}), A.def_)}), A.title_), A.toLowerCase_, {})});
	if (Truthy(why_))
	{
		return Do(F_keep, {Obj({{A.ok_, FVal(false)}, {A.why_, why_}, {A.label_, label_}, {A.say_, GetAt(P->WHY_, why_)}}), V(A.items_)});
	}
	FVal ev_ = NewArr();
	FVal a_ = Get(Call(P0->V[13], {from_}), A.owner_);
	FVal b_ = Get(Call(P0->V[13], {to_}), A.owner_);
	if ((!Same(a_, b_)))
	{
		if (Truthy(a_))
		{
			Send(ev_, A.push_, {Do(F_eventRow, {nw_, V(A.item_lost_), a_, Obj({{A.subject_, Get(E2878->V[0], A.item_)}, {A.kind_, V(A.item_)}, {A.amount_, n_}})})});
		}
		if (Truthy(b_))
		{
			Send(ev_, A.push_, {Do(F_eventRow, {nw_, V(A.item_gained_), b_, Obj({{A.subject_, Get(E2878->V[0], A.item_)}, {A.kind_, V(A.item_)}, {A.amount_, n_}})})});
		}
	}
	FVal done_ = Do(F_settleAfter, {nw_, ev_});
	Do(F_keep, {Obj({{A.ok_, FVal(true)}, {A.label_, label_}, {A.w_, Get(done_, A.w_)}, {A.all_, (Truthy(LenN(Get(done_, A.all_))) ? Get(done_, A.all_) : Arr({Obj({{A.type_, V(A.item_moved_)}, {A.who_, P0->V[5]}, {A.kind_, V(A.item_)}, {A.subject_, Get(E2878->V[0], A.item_)}, {A.amount_, n_}, {A.day_, Get(nw_, A.day_)}, {A.hour_, Get(nw_, A.hour_)}, {A.text_, label_}})}))}}), V(A.items_)});
	return FVal();
}

/* line 3191 */
static FVal F_fn_1078(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2;
	double D1 = 0, D2 = 0;
	const FVal& k_ = C[0];
	return FVal(((((((!Same(Get(k_, A.id_), Get(P2->V[1], A.id_))) && !Truthy(P0->V[0])) && (Ge(FMath::FloorToDouble((Num(Get(P1->V[0], A.px_)) / Num(P->CELL_))), Get(k_, A.x_)))) && (D1 = FMath::FloorToDouble((Num(Get(P1->V[0], A.px_)) / Num(P->CELL_))), Lt(D1, (T1 = Get(k_, A.x_), Add(T1, GetAt(Do(F_sizeOfStack, {k_}), 0.)))))) && (Ge(FMath::FloorToDouble((Num(Get(P1->V[0], A.py_)) / Num(P->CELL_))), Get(k_, A.y_)))) && (D2 = FMath::FloorToDouble((Num(Get(P1->V[0], A.py_)) / Num(P->CELL_))), Lt(D2, (T2 = Get(k_, A.y_), Add(T2, GetAt(Do(F_sizeOfStack, {k_}), 1.)))))));
}

/* aim, line 3191 */
static FVal F_aim_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3, T4, T5;
	double D1 = 0, D2 = 0;
	FEnvPtr E2890 = NewEnv(P0, 1);
	const FVal& x_ = C[0];
	const FVal& y_ = C[1];
	const FVal& turn_ = C[2];
	const FVal& split_ = C[3];
	E2890->V[0] = Call(P1->V[12], {x_, y_});
	FVal st_ = FObjB().Spread(P0->V[1]).Set(A.turn_, turn_).End();
	const FVal Q1 = Do(F_sizeOfStack, {st_});
	const FVal Q2 = AsList(Q1);
	FVal a_ = ItemAt(Q2, 0);
	FVal c_ = ItemAt(Q2, 1);
	FVal n_ = (Truthy(split_) ? FVal(FMath::CeilToDouble((Num(Get(P0->V[1], A.n_)) / 2.))) : Get(P0->V[1], A.n_));
	FVal o_ = Obj({{A.stack_, P0->V[1]}, {A.from_, Get(P0->V[0], A.id_)}, {A.px_, x_}, {A.py_, y_}, {A.turn_, turn_}, {A.n_, n_}, {A.size_, Arr({a_, c_})}});
	if (Truthy(E2890->V[0]))
	{
		FEnvPtr E2891 = NewEnv(E2890, 1);
		FVal B_ = Call(P1->V[13], {Get(E2890->V[0], A.id_)});
		FVal d_ = Do(F_rec, {V(A.container_), Get(B_, A.def_)});
		E2891->V[0] = (T1 = Get(d_, A.slot_names_), IsNil(T1) ? FVal() : FVal(LenN(T1)));
		double cxx_ = (Truthy(E2891->V[0]) ? FMath::FloorToDouble((Num(Get(E2890->V[0], A.py_)) / Num(P->CELL_))) : (D1 = FMath::FloorToDouble((Num(Get(E2890->V[0], A.px_)) / Num(P->CELL_))), D1 - ((Same(P0->V[2], a_)) ? JsMin({Num(P0->V[4]), (Num(a_) - 1.)}) : 0.)));
		double cyy_ = (Truthy(E2891->V[0]) ? 0. : (D2 = FMath::FloorToDouble((Num(Get(E2890->V[0], A.py_)) / Num(P->CELL_))), D2 - ((Same(P0->V[3], c_)) ? JsMin({Num(P0->V[5]), (Num(c_) - 1.)}) : 0.)));
		FVal under_ = Send(Get(B_, A.stacks_), A.find_, {Fn(F_fn_1078, E2891)});
		FVal join_ = (T2 = (Truthy(under_) ? FVal((Same(Get(under_, A.item_), Get(P0->V[1], A.item_)))) : under_), Truthy(T2) ? FVal((T3 = Get(under_, A.n_), Lt(T3, (T5 = (T4 = Do(F_rec, {V(A.item_), Get(P0->V[1], A.item_)}), IsNil(T4) ? FVal() : Get(T4, A.max_stack_)), Truthy(T5) ? T5 : FVal(1.))))) : T2);
		(o_ = FObjB().Spread(o_).Set(A.over_, Get(E2890->V[0], A.id_)).Set(A.x_, (Truthy(join_) ? Get(under_, A.x_) : FVal(cxx_))).Set(A.y_, (Truthy(join_) ? Get(under_, A.y_) : FVal(cyy_))).Set(A.why_, (Truthy(join_) ? Null : Do(F_cannotPlace, {Get(P->S_, A.world_), B_, FObjB().Spread(st_).Set(A.n_, n_).End(), FVal(cxx_), FVal(cyy_), (((Same(Get(P0->V[0], A.id_), Get(E2890->V[0], A.id_))) && (Same(n_, Get(P0->V[1], A.n_)))) ? Arr({Get(P0->V[1], A.id_)}) : NewArr())}))).Set(A.join_, join_).End());
	}
	Call(P1->V[11], {o_});
	return FVal();
}

/* key, line 3192 */
static FVal F_key_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& k_ = C[0];
	if (Is(Send(Get(k_, A.key_), A.toLowerCase_, {}), A.r_))
	{
		Send(k_, A.preventDefault_, {});
		(P0->V[7] = FVal(!Truthy(P0->V[7])));
		Call(P0->V[6], {(T1 = Get(P0->V[8], A.x_), IsNil(T1) ? Get(P0->V[8], A.clientX_) : T1), (T2 = Get(P0->V[8], A.y_), IsNil(T2) ? Get(P0->V[8], A.clientY_) : T2), P0->V[7], Get(k_, A.shiftKey_)});
	}
	return FVal();
}

/* start, line 3193 */
static FVal F_start_4(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Send(W.window_, A.addEventListener_, {V(A.keydown_), P0->V[9], FVal(true)});
}

/* move, line 3193 */
static FVal F_move_17(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	(P0->V[8] = m_);
	Call(P0->V[6], {Get(m_, A.x_), Get(m_, A.y_), P0->V[7], Get(Get(m_, A.e_), A.shiftKey_)});
	return FVal();
}

/* end, line 3193 */
static FVal F_end_7(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& m_ = C[0];
	Send(W.window_, A.removeEventListener_, {V(A.keydown_), P0->V[9], FVal(true)});
	FVal o_ = Get(P1->V[3], A.current_);
	Call(P1->V[11], {Null});
	if ((((Truthy(Get(m_, A.moved_)) && !Truthy(Get(m_, A.cancelled_))) && Truthy((T1 = o_, IsNil(T1) ? FVal() : Get(T1, A.over_)))) && !((((Same(Get(o_, A.over_), Get(o_, A.from_))) && (Same(Get(o_, A.x_), Get(P0->V[1], A.x_)))) && (Same(Get(o_, A.y_), Get(P0->V[1], A.y_)))) && (Same(Get(o_, A.turn_), FVal(!!Truthy(Get(P0->V[1], A.turn_))))))))
	{
		Call(P1->V[14], {Get(o_, A.from_), P0->V[1], Get(o_, A.over_), Get(o_, A.x_), Get(o_, A.y_), Get(o_, A.turn_), Get(o_, A.n_)});
	}
	return FVal();
}

/* start, line 3189 */
static FVal F_start_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2889 = NewEnv(P0, 10);
	const FVal& e_ = C[0];
	E2889->V[0] = C[1];
	E2889->V[1] = C[2];
	if (Truthy(Get(e_, A.button_)))
	{
		return FVal();
	}
	const FVal Q1 = (Truthy((T1 = Get(Do(F_rec, {V(A.container_), Get(E2889->V[0], A.def_)}), A.slot_names_), IsNil(T1) ? FVal() : FVal(LenN(T1)))) ? Arr({FVal(1.), FVal(1.)}) : Do(F_sizeOfStack, {E2889->V[1]}));
	const FVal Q2 = AsList(Q1);
	E2889->V[2] = ItemAt(Q2, 0);
	E2889->V[3] = ItemAt(Q2, 1);
	FVal q_ = Send(Get(e_, A.currentTarget_), A.getBoundingClientRect_, {});
	E2889->V[4] = FVal(FMath::FloorToDouble(((Num(Get(e_, A.clientX_)) - Num(Get(q_, A.left_))) / Num(P->CELL_))));
	E2889->V[5] = FVal(FMath::FloorToDouble(((Num(Get(e_, A.clientY_)) - Num(Get(q_, A.top_))) / Num(P->CELL_))));
	E2889->V[6] = Fn(F_aim_1, E2889);
	E2889->V[7] = FVal(!!Truthy(Get(E2889->V[1], A.turn_)));
	E2889->V[8] = e_;
	E2889->V[9] = Fn(F_key_2, E2889);
	Do(F_drag, {e_, Obj({{A.threshold_, FVal(4.)}, {A.cursor_, V(A.grabbing_)}, {A.start_, Fn(F_start_4, E2889)}, {A.move_, Fn(F_move_17, E2889)}, {A.end_, Fn(F_end_7, E2889)}})});
	return FVal();
}

/* line 3195 */
static FVal F_fn_1080(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& q_ = C[0];
	return (T1 = Get(q_, A.accepts_), IsNil(T1) ? FVal() : Send(T1, A.includes_, {P0->V[0]}));
}

/* line 3195 */
static FVal F_fn_1079(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E2899 = NewEnv(P0, 1);
	E2899->V[0] = C[0];
	return (T1 = Do(F_wearDef, {}), IsNil(T1) ? FVal() : (T2 = Get(T1, A.slot_names_), IsNil(T2) ? FVal() : Send(T2, A.some_, {Fn(F_fn_1080, E2899)})));
}

/* quick, line 3195 */
static FVal F_quick_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& b_ = C[0];
	const FVal& s_ = C[1];
	FVal to_ = ((Same(Get(b_, A.id_), Get(P0->V[9], A.id_))) ? P0->V[7] : ((Same(Get(b_, A.id_), Get(P0->V[8], A.id_))) ? P0->V[7] : (Truthy(Send((T2 = (T1 = Do(F_rec, {V(A.item_), Get(s_, A.item_)}), IsNil(T1) ? FVal() : Get(T1, A.tags_)), Truthy(T2) ? T2 : NewArr()), A.some_, {Fn(F_fn_1079, P0)})) ? P0->V[8] : P0->V[9])));
	FVal at_ = (T3 = Do(F_findSpot, {Get(P->S_, A.world_), to_, s_}), Truthy(T3) ? T3 : Obj({{A.x_, FVal(0.)}, {A.y_, FVal(0.)}}));
	Call(P0->V[14], {Get(b_, A.id_), s_, Get(to_, A.id_), Get(at_, A.x_), Get(at_, A.y_), Get(at_, A.turn_)});
	return FVal();
}

/* act, line 3196 */
static FVal F_act_73(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {V(A.item_), Get(P0->V[1], A.item_)});
}

/* act, line 3196 */
static FVal F_act_74(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_keep, {Do(F_commit, {(Add(V(K[2939]), Get(P0->V[2], A.title_))), Get(P->S_, A.world_), FArrB().Add(Obj({{A.do_, V(A.item_take_)}, {A.item_, Get(P0->V[1], A.item_)}, {A.count_, FVal(1.)}})).Spread(Get(Get(P0->V[2], A.traits_), A.use_)).End(), Obj({{A.who_, Get(P0->V[0], A.owner_)}}), V(A.items_)})});
}

/* act, line 3196 */
static FVal F_act_75(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Send(P1->V[15], A.quick_, {P0->V[0], P0->V[1]});
}

/* act, line 3196 */
static FVal F_act_76(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	double n_ = FMath::FloorToDouble((Num(Get(P0->V[1], A.n_)) / 2.));
	FVal at_ = Do(F_findSpot, {Get(P->S_, A.world_), P0->V[0], FObjB().Spread(P0->V[1]).Set(A.id_, V(A.x_)).Set(A.n_, FVal(n_)).End()});
	(Truthy(at_) ? Call(P1->V[14], {Get(P0->V[0], A.id_), P0->V[1], Get(P0->V[0], A.id_), Get(at_, A.x_), Get(at_, A.y_), Get(at_, A.turn_), FVal(n_)}) : Do(F_toast, {Get(P->WHY_, A.no_place_), V(A.bad_)}));
	return FVal();
}

/* line 3196 */
static FVal F_fn_1082(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return FVal((!Same(Get(k_, A.id_), Get(P0->V[1], A.id_))));
}

/* line 3196 */
static FVal F_fn_1081(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& n_ = C[0];
	(T1 = GetAt(Get(n_, A.bags_), Get(P0->V[0], A.id_)), Put(T1, A.stacks_, Send(Get(GetAt(Get(n_, A.bags_), Get(P0->V[0], A.id_)), A.stacks_), A.filter_, {Fn(F_fn_1082, P0)})));
	return FVal();
}

/* act, line 3196 */
static FVal F_act_77(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setWorld, {Fn(F_fn_1081, P0)});
}

/* menu, line 3196 */
static FVal F_menu_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2901 = NewEnv(P0, 3);
	const FVal& e_ = C[0];
	E2901->V[0] = C[1];
	E2901->V[1] = C[2];
	E2901->V[2] = Do(F_rec, {V(A.item_), Get(E2901->V[1], A.item_)});
	Call(FVal(C.Self), {Obj({{A.x_, Get(e_, A.clientX_)}, {A.y_, Get(e_, A.clientY_)}}), FArrB().Add(Obj({{A.label_, (Add(V(K[2422]), Get(E2901->V[2], A.title_)))}, {A.icon_, V(A.open_)}, {A.act_, Fn(F_act_73, E2901)}})).Spread(((Truthy((T1 = Get(E2901->V[2], A.traits_), IsNil(T1) ? FVal() : Get(T1, A.use_))) && Truthy(Get(E2901->V[0], A.owner_))) ? Arr({Obj({{A.label_, V(K[3020])}, {A.icon_, V(A.hand_)}, {A.act_, Fn(F_act_74, E2901)}})}) : NewArr())).Add(Obj({{A.label_, ((Same(Get(E2901->V[0], A.id_), Get(P0->V[9], A.id_))) ? V(K[3021]) : V(K[3022]))}, {A.icon_, V(A.arrow_)}, {A.act_, Fn(F_act_75, E2901)}})).Spread(((Gt(Get(E2901->V[1], A.n_), 1.)) ? Arr({Obj({{A.label_, V(K[3023])}, {A.icon_, V(A.branch_)}, {A.act_, Fn(F_act_76, E2901)}})}) : NewArr())).Add(V(K[192])).Add(Obj({{A.label_, V(K[3024])}, {A.icon_, V(A.trash_)}, {A.danger_, FVal(true)}, {A.act_, Fn(F_act_77, E2901)}})).End()});
	return FVal();
}

/* line 3198 */
static FVal F_fn_1084(const FCall& C)
{
	FVal T1;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	FVal x_ = Do(F_sizeOfStack, {a_});
	FVal y_ = Do(F_sizeOfStack, {b_});
	return (T1 = FVal(((Num(GetAt(y_, 0.)) * Num(GetAt(y_, 1.))) - (Num(GetAt(x_, 0.)) * Num(GetAt(x_, 1.))))), Truthy(T1) ? T1 : FVal(((Lt(Get(a_, A.item_), Get(b_, A.item_))) ? (-1.) : 1.)));
}

/* line 3198 */
static FVal F_fn_1083(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	const FVal& n_ = C[0];
	FVal B_ = GetAt(Get(n_, A.bags_), Get(P0->V[7], A.id_));
	FVal merged_ = NewArr();
	for (FIter Q1(Get(B_, A.stacks_)); Q1.Next();)
	{
		FVal s_ = Q1.Value;
		FVal m_ = (T2 = (T1 = Do(F_rec, {V(A.item_), Get(s_, A.item_)}), IsNil(T1) ? FVal() : Get(T1, A.max_stack_)), Truthy(T2) ? T2 : FVal(1.));
		FVal k_ = Get(s_, A.n_);
		for (FIter Q2(merged_); Q2.Next();)
		{
			FVal t_ = Q2.Value;
			{
				if (((Same(Get(t_, A.item_), Get(s_, A.item_))) && (Lt(Get(t_, A.n_), m_))))
				{
					double a_ = JsMin({Num(k_), (Num(m_) - Num(Get(t_, A.n_)))});
					(T3 = t_, T4 = Get(T3, A.n_), Put(T3, A.n_, Add(T4, FVal(a_))));
					(k_ = FVal((Num(k_) - a_)));
				}
			}
		}
		if (Truthy(k_))
		{
			Send(merged_, A.push_, {FObjB().Spread(s_).Set(A.n_, k_).End()});
		}
	}
	Send(merged_, A.sort_, {Fn(F_fn_1084, P0)});
	Put(B_, A.stacks_, NewArr());
	for (FIter Q3(merged_); Q3.Next();)
	{
		FVal s_ = Q3.Value;
		FVal at_ = Do(F_findSpot, {n_, B_, s_});
		if (Truthy(at_))
		{
			Send(Get(B_, A.stacks_), A.push_, {FObjB().Spread(s_).Spread(at_).End()});
		}
	}
	return FVal();
}

/* tidyUp, line 3198 */
static FVal F_tidyUp_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setWorld, {Fn(F_fn_1083, P0)});
}

/* act, line 3199 */
static FVal F_act_78(const FCall& C)
{
	Do(F_createRecord, {V(A.container_), V(A.Bag_), Obj({{A.role_, V(A.bag_)}})});
	return FVal();
}

/* line 3201 */
static FVal F_fn_1085(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[10], A.current_, el_);
}

/* line 3201 */
static FVal F_fn_1086(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_keep, {Do(F_commit, {(Add(V(K[3046]), Get(P0->V[1], A.title_))), Get(P->S_, A.world_), Arr({Obj({{A.do_, V(A.item_give_)}, {A.item_, P0->V[0]}, {A.count_, FVal(1.)}})}), NewObj(), V(A.items_)})});
}

/* line 3202 */
static FVal F_fn_1087(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& a_ = C[0];
	FVal v_ = Do(F_attrOf, {P0->V[4], P0->V[5], a_});
	return (T1 = Get(v_, A.held_), Truthy(T1) ? Do(F_html, {Tpl(408), a_, Get(Get(v_, A.def_), A.title_), Do(F_cx, {V(A.mono_), ((!Same(Get(v_, A.value_), Get(v_, A.start_))) ? V(A.live_) : FVal(false))}), Do(F_fmt, {Get(v_, A.value_)})}) : T1);
}

/* BagStage, line 3172 */
FVal F_BagStage(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16;
	FEnvPtr E2866 = NewEnv(nullptr, 16);
	const FVal Q1 = C[0];
	FVal kind_ = Get(Q1, A.kind_);
	E2866->V[0] = Get(Q1, A.id_);
	E2866->V[1] = Get(Q1, A.r_);
	const FVal Q2 = Do(F_useState, {Null});
	const FVal Q3 = AsList(Q2);
	FVal hold_ = ItemAt(Q3, 0);
	E2866->V[2] = ItemAt(Q3, 1);
	E2866->V[3] = Do(F_useRef, {Null});
	E2866->V[4] = Get(P->S_, A.world_);
	E2866->V[5] = Get(E2866->V[4], A.who_);
	FVal mine_ = Do(F_bagsOf, {E2866->V[4], E2866->V[5]});
	E2866->V[6] = Fn(F_roleOf_1, E2866);
	FVal boxes_ = Do(F_all, {V(A.container_)});
	FVal gearDef_ = Send(boxes_, A.find_, {Fn(F_fn_1066, E2866)});
	FVal bagDef_ = (T1 = Send(boxes_, A.find_, {Fn(F_fn_1067, E2866)}), Truthy(T1) ? T1 : Send(boxes_, A.find_, {Fn(F_fn_1068, E2866)}));
	E2866->V[7] = (T2 = Send(mine_, A.find_, {Fn(F_fn_1069, E2866)}), Truthy(T2) ? T2 : Obj({{A.id_, (Add(E2866->V[5], V(A._bag_)))}, {A.def_, (T3 = bagDef_, IsNil(T3) ? FVal() : Get(T3, A.id_))}, {A.owner_, E2866->V[5]}, {A.stacks_, NewArr()}}));
	E2866->V[8] = (T4 = Send(mine_, A.find_, {Fn(F_fn_1070, E2866)}), Truthy(T4) ? T4 : Obj({{A.id_, (Add(E2866->V[5], V(A._gear_)))}, {A.def_, (T5 = gearDef_, IsNil(T5) ? FVal() : Get(T5, A.id_))}, {A.owner_, E2866->V[5]}, {A.stacks_, NewArr()}}));
	E2866->V[9] = (T6 = Send(Values(Get(E2866->V[4], A.bags_)), A.find_, {Fn(F_fn_1071, E2866)}), Truthy(T6) ? T6 : Obj({{A.id_, V(A.chest_)}, {A.def_, (T8 = (T7 = Send(boxes_, A.find_, {Fn(F_fn_1072, E2866)}), Truthy(T7) ? T7 : bagDef_), IsNil(T8) ? FVal() : Get(T8, A.id_))}, {A.owner_, V(K[5])}, {A.stacks_, NewArr()}}));
	E2866->V[10] = Do(F_useRef, {Null});
	E2866->V[11] = Fn(F_put_9, E2866);
	E2866->V[12] = Fn(F_bagAt_1, E2866);
	E2866->V[13] = Fn(F_get_2, E2866);
	E2866->V[14] = Fn(F_move_16, E2866);
	E2866->V[15] = Obj({{A.start_, Fn(F_start_3, E2866)}, {A.quick_, Fn(F_quick_1, E2866)}, {A.menu_, Fn(F_menu_2, E2866)}});
	FVal tidyUp_ = Fn(F_tidyUp_1, E2866);
	if (!Truthy(Do(F_rec, {V(A.container_), Get(E2866->V[7], A.def_)})))
	{
		return Do(F_html, {Tpl(406), Do(F_icon, {V(A.bag_), V(A.l_)}), Get(P->D_, A.name_), Do(F_btn, {Obj({{A.icon_, V(A.plus_)}, {A.label_, V(K[3028])}, {A.kind_, V(A.main_)}, {A.act_, Fn(F_act_78, E2866)}})})});
	}
	FVal kg_ = Do(F_bagWeight, {E2866->V[7]});
	FVal limit_ = (T9 = Do(F_rec, {V(A.container_), Get(E2866->V[7], A.def_)}), IsNil(T9) ? FVal() : Get(T9, A.max_weight_));
	FVal G_ = Obj({{A.start_, Get(E2866->V[15], A.start_)}, {A.menu_, Get(E2866->V[15], A.menu_)}, {A.quick_, Get(E2866->V[15], A.quick_)}});
	FVal last_ = GetAt(Get(P->S_, A.ledger_), 0.);
	return Do(F_html, {Tpl(407), Fn(F_fn_1085, E2866), Fn(F_fn_1086, E2866), P->RecArt_, E2866->V[1], FVal(16.), Send(P->W_, A.name_, {E2866->V[4], E2866->V[5]}), tidyUp_, Do(F_icon, {V(A.grid_)}), P->Face_, Get(GetAt(Get(E2866->V[4], A.owners_), E2866->V[5]), A.face_), FVal(22.), Get(GetAt(Get(E2866->V[4], A.owners_), E2866->V[5]), A.name_), P->BagGrid_, E2866->V[8], hold_, G_, E2866->V[0], Send(FArrB().Spread(Do(F_valuesOf, {E2866->V[4], E2866->V[5], FVal(3.)})).Spread(Send(Arr({(T10 = Do(F_rec, {V(A.attribute_), Get(Do(F_vitals, {E2866->V[4], E2866->V[5]}), A.main_)}), IsNil(T10) ? FVal() : Get(T10, A.cap_id_))}), A.filter_, {W.Boolean_})).End(), A.map_, {Fn(F_fn_1087, E2866)}), (T11 = Do(F_rec, {V(A.container_), Get(E2866->V[7], A.def_)}), IsNil(T11) ? FVal() : Get(T11, A.title_)), Do(F_cx, {V(A.mono_), ((Gt(kg_, (Num(limit_) * 0.85))) ? V(A.warn_) : V(A.dim_))}), Do(F_fmt, {kg_, FVal(1.)}), (Truthy(limit_) ? (Add(V(K[1423]), Do(F_fmt, {limit_}))) : V(K[5])), P->BagGrid_, E2866->V[7], hold_, G_, E2866->V[0], (Truthy(limit_) ? Do(F_html, {Tpl(409), P->Meter_, kg_, limit_, ((Gt(kg_, (Num(limit_) * 0.85))) ? V(K[2498]) : FVal())}) : Null), (T12 = Do(F_rec, {V(A.container_), Get(E2866->V[9], A.def_)}), IsNil(T12) ? FVal() : Get(T12, A.title_)), P->BagGrid_, E2866->V[9], hold_, G_, E2866->V[0], (Truthy(last_) ? Do(F_html, {Tpl(410), Do(F_cx, {V(A.receipt_), (T13 = Get(last_, A.refused_), Truthy(T13) ? V(A.no_) : T13)}), Get(last_, A.id_), Do(F_icon, {(Truthy(Get(last_, A.refused_)) ? V(A.x_) : V(A.check_))}), (Truthy(Get(last_, A.refused_)) ? Cat({Get(last_, A.label_), V(K[458]), Get(last_, A.why_)}) : (T14 = Get(last_, A.text_), Truthy(T14) ? T14 : Do(F_eventText, {last_})))}) : last_), (Truthy(hold_) ? Do(F_html, {Tpl(411), Cat({V(K[3012]), Get(hold_, A.px_), V(K[3013]), Get(hold_, A.py_), V(A.px_)}), (Truthy(Get(hold_, A.turn_)) ? V(K[3051]) : V(K[5])), P->RecArt_, Do(F_rec, {V(A.item_), Get(Get(hold_, A.stack_), A.item_)}), FVal(46.), ((Gt(Get(hold_, A.n_), 1.)) ? Do(F_html, {Tpl(412), Do(F_fmt, {Get(hold_, A.n_)})}) : FVal(false)), (T15 = Get(hold_, A.why_), Truthy(T15) ? Do(F_html, {Tpl(413), GetAt(P->WHY_, Get(hold_, A.why_))}) : T15), (T16 = Get(hold_, A.join_), Truthy(T16) ? Do(F_html, {Tpl(414)}) : T16)}) : hold_)});
}

/* line 3211 */
static FVal F_fn_1089(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& t_ = C[0];
	return (T1 = Get(P0->V[0], A.tags_), IsNil(T1) ? FVal() : Send(T1, A.includes_, {t_}));
}

/* line 3211 */
static FVal F_fn_1091(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& t_ = C[0];
	return (T1 = Get(P0->V[0], A.tags_), IsNil(T1) ? FVal() : Send(T1, A.includes_, {t_}));
}

/* line 3211 */
static FVal F_fn_1090(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& q_ = C[0];
	return (!Truthy((T1 = Get(q_, A.accepts_), IsNil(T1) ? FVal() : FVal(LenN(T1)))) ? FVal(true) : Send(Get(q_, A.accepts_), A.some_, {Fn(F_fn_1091, P0)}));
}

/* line 3211 */
static FVal F_fn_1088(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2923 = NewEnv(P0, 1);
	E2923->V[0] = C[0];
	FVal s_ = Obj({{A.id_, V(A.p_)}, {A.item_, Get(E2923->V[0], A.id_)}, {A.n_, FVal(1.)}});
	FVal at_ = Do(F_findSpot, {P0->V[5], P0->V[6], s_});
	FVal why_ = Null;
	if (!Truthy(at_))
	{
		FVal d_ = P0->V[2];
		(why_ = (((Truthy((T1 = Get(d_, A.accepts_), IsNil(T1) ? FVal() : FVal(LenN(T1)))) && !Truthy(Send(Get(d_, A.accepts_), A.some_, {Fn(F_fn_1089, E2923)}))) || (Truthy(P0->V[3]) && !Truthy(Send(Get(d_, A.slot_names_), A.some_, {Fn(F_fn_1090, E2923)})))) ? V(A.not_accepted_) : ((Truthy(Get(d_, A.max_weight_)) && (Gt(Get(E2923->V[0], A.weight_), Get(d_, A.max_weight_)))) ? V(A.too_heavy_) : V(A.no_place_))));
	}
	return Obj({{A.it_, E2923->V[0]}, {A.why_, why_}});
}

/* line 3212 */
static FVal F_fn_1093(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& d_ = C[0];
	if (Is(P2->V[0], A.x_))
	{
		Put(d_, A.columns_, P0->V[0]);
		Put(d_, A.slots_, FVal((Num(P0->V[0]) * Num(P0->V[2]))));
	}
	else
	{
		Put(d_, A.columns_, P0->V[1]);
		Put(d_, A.slots_, FVal((Num(P0->V[0]) * Num(P0->V[1]))));
	}
	return FVal();
}

/* move, line 3212 */
static FVal F_move_18(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	FEnvPtr E2930 = NewEnv(P0, 3);
	const FVal& m_ = C[0];
	E2930->V[0] = Do(F_clamp, {FVal(JsRound(((Is(P1->V[0], A.x_) ? (Num(Get(m_, A.x_)) - Num(Get(P0->V[0], A.left_))) : (Num(Get(m_, A.y_)) - Num(Get(P0->V[0], A.top_)))) / Num(P2->V[4])))), FVal(1.), FVal((Is(P1->V[0], A.x_) ? 14. : 12.))});
	FVal c_ = Do(F_rec, {P2->V[0], P2->V[1]});
	E2930->V[1] = (T1 = Get(c_, A.columns_), Truthy(T1) ? T1 : FVal(1.));
	E2930->V[2] = FVal(FMath::CeilToDouble((Num(Get(c_, A.slots_)) / Num(E2930->V[1]))));
	Do(F_change, {P2->V[0], P2->V[1], V(K[3057]), Fn(F_fn_1093, E2930), (Add(P2->V[1], V(A.box_)))});
	return FVal();
}

/* line 3212 */
static FVal F_fn_1092(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2929 = NewEnv(P0, 1);
	const FVal& e_ = C[0];
	E2929->V[0] = Send(Send(Get(e_, A.currentTarget_), A.closest_, {V(K[3055])}), A.getBoundingClientRect_, {});
	Do(F_drag, {e_, Obj({{A.cursor_, (Is(P0->V[0], A.x_) ? V(K[243]) : V(K[3056]))}, {A.move_, Fn(F_move_18, E2929)}})});
	return FVal();
}

/* size, line 3212 */
static FVal F_size_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2928 = NewEnv(P0, 1);
	E2928->V[0] = C[0];
	return Fn(F_fn_1092, E2928);
}

/* line 3213 */
static FVal F_fn_1095(const FCall& C)
{
	const FVal& v_ = C[0];
	return (Truthy(Send(P->FLAT_, A.test_, {v_})) ? Null : V(K[3067]));
}

/* line 3213 */
static FVal F_fn_1097(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.slot_names_), P1->V[0]), A.name_, P0->V[0]);
	return FVal();
}

/* line 3213 */
static FVal F_fn_1096(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E2936 = NewEnv(P0, 1);
	E2936->V[0] = C[0];
	return Do(F_change, {P1->V[0], P1->V[1], V(K[3068]), Fn(F_fn_1097, E2936), (Add((Add(P1->V[1], V(A.slot_))), P0->V[0]))});
}

/* line 3213 */
static FVal F_fn_1099(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.slot_names_), P1->V[0]), A.accepts_, P0->V[0]);
	return FVal();
}

/* line 3213 */
static FVal F_fn_1098(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E2938 = NewEnv(P0, 1);
	E2938->V[0] = C[0];
	return Do(F_change, {P1->V[0], P1->V[1], V(K[3069]), Fn(F_fn_1099, E2938)});
}

/* line 3213 */
static FVal F_fn_1100(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.slot_names_), A.splice_, {P0->V[0], FVal(1.)});
	return FVal();
}

/* act, line 3213 */
static FVal F_act_79(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_change, {P1->V[0], P1->V[1], V(K[3071]), Fn(F_fn_1100, P0)});
}

/* line 3213 */
static FVal F_fn_1094(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2934 = NewEnv(P0, 1);
	const FVal& s_ = C[0];
	E2934->V[0] = C[1];
	return Do(F_html, {Tpl(417), E2934->V[0], P->Text_, Get(s_, A.name_), Fn(F_fn_1095, E2934), Fn(F_fn_1096, E2934), P->Tags_, (T1 = Get(s_, A.accepts_), Truthy(T1) ? T1 : NewArr()), Do(F_TAG_LIST, {}), Fn(F_fn_1098, E2934), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2303])}, {A.tip_, V(K[3070])}, {A.act_, Fn(F_act_79, E2934)}})})});
}

/* line 3213 */
static FVal F_fn_1102(const FCall& C)
{
	const FVal& d_ = C[0];
	Send(Get(d_, A.slot_names_), A.push_, {Obj({{A.name_, (Add(V(A.slot__), FVal((LenN(Get(d_, A.slot_names_)) + 1.))))}, {A.accepts_, NewArr()}})});
	return FVal();
}

/* line 3213 */
static FVal F_fn_1101(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_change, {P0->V[0], P0->V[1], V(K[3072]), Fn(F_fn_1102, P0)});
}

/* line 3215 */
static FVal F_fn_1103(const FCall& C)
{
	const FVal& f_ = C[0];
	return FVal(!Truthy(Get(f_, A.why_)));
}

/* line 3215 */
static FVal F_fn_1104(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((double(!!Truthy(Get(a_, A.why_))) - double(!!Truthy(Get(b_, A.why_)))));
}

/* line 3215 */
static FVal F_fn_1106(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_go, {V(A.item_), Get(P0->V[0], A.id_)});
}

/* line 3215 */
static FVal F_fn_1105(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2946 = NewEnv(P0, 1);
	const FVal Q1 = C[0];
	E2946->V[0] = Get(Q1, A.it_);
	FVal why_ = Get(Q1, A.why_);
	return Do(F_html, {Tpl(420), Get(E2946->V[0], A.id_), Do(F_cx, {V(A.fitcell_), (Truthy(why_) ? V(A.no_) : why_)}), (Truthy(why_) ? Cat({Get(E2946->V[0], A.title_), V(K[458]), Send(GetAt(P->WHY_, why_), A.toLowerCase_, {})}) : Get(E2946->V[0], A.title_)), Fn(F_fn_1106, E2946), P->RecArt_, E2946->V[0], FVal(30.)});
}

/* BoxStage, line 3209 */
FVal F_BoxStage(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E2922 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E2922->V[0] = Get(Q1, A.kind_);
	E2922->V[1] = Get(Q1, A.id_);
	E2922->V[2] = Get(Q1, A.r_);
	E2922->V[3] = FVal(!!Truthy((T1 = Get(E2922->V[2], A.slot_names_), IsNil(T1) ? FVal() : FVal(LenN(T1)))));
	E2922->V[4] = FVal(30.);
	FVal cols_ = (T2 = Get(E2922->V[2], A.columns_), Truthy(T2) ? T2 : FVal(1.));
	double rows_ = FMath::CeilToDouble((Num((T3 = Get(E2922->V[2], A.slots_), Truthy(T3) ? T3 : FVal(1.))) / Num(cols_)));
	E2922->V[5] = Get(P->S_, A.world_);
	FVal items_ = Do(F_all, {V(A.item_)});
	E2922->V[6] = Obj({{A.id_, V(A.probe_)}, {A.def_, E2922->V[1]}, {A.owner_, V(K[5])}, {A.stacks_, NewArr()}});
	FVal fit_ = Send(items_, A.map_, {Fn(F_fn_1088, E2922)});
	FVal size_ = Fn(F_size_2, E2922);
	return Do(F_html, {Tpl(415), (Truthy(E2922->V[3]) ? Do(F_html, {Tpl(416), Send(Get(E2922->V[2], A.slot_names_), A.map_, {Fn(F_fn_1094, E2922)}), Fn(F_fn_1101, E2922), Do(F_icon, {V(A.plus_), V(A.s_)})}) : (Truthy(Get(E2922->V[2], A.slots_)) ? Do(F_html, {Tpl(418), Cat({V(K[2095]), FVal((Num(cols_) * Num(E2922->V[4]))), V(K[2096]), FVal((rows_ * Num(E2922->V[4]))), V(K[2934]), E2922->V[4], V(A.px_)}), Call(size_, {V(A.x_)}), Call(size_, {V(A.y_)}), cols_, FVal(rows_), Do(F_plural, {Get(E2922->V[2], A.slots_), V(A.place_)})}) : Do(F_html, {Tpl(419)}))), FVal(LenN(Send(fit_, A.filter_, {Fn(F_fn_1103, E2922)}))), FVal(LenN(fit_)), Send(Send(fit_, A.sort_, {Fn(F_fn_1104, E2922)}), A.map_, {Fn(F_fn_1105, E2922)})});
}

/* line 3220 */
static FVal F_fn_1107(const FCall& C)
{
	FVal T1, T2;
	const FVal& x_ = C[0];
	return FVal((Num((T2 = (T1 = Do(F_rec, {V(A.item_), Get(x_, A.item_)}), IsNil(T1) ? FVal() : Get(T1, A.value_)), Truthy(T2) ? T2 : FVal(0.))) * Num(Get(x_, A.count_))));
}

/* val, line 3220 */
static FVal F_val_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return Do(F_sum, {Send(l_, A.map_, {Fn(F_fn_1107, P0)})});
}

/* line 3220 */
static FVal F_fn_1108(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal(FMath::FloorToDouble((Num(Do(F_countItem, {P0->V[3], Get(P0->V[3], A.who_), Get(x_, A.item_)})) / Num(Get(x_, A.count_)))));
}

/* line 3221 */
static FVal F_fn_1111(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& d_ = C[0];
	Put(GetAt(GetAt(d_, P2->V[0]), P1->V[1]), A.item_, P0->V[0]);
	return FVal();
}

/* line 3221 */
static FVal F_fn_1110(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E2954 = NewEnv(P0, 1);
	const FVal& __ = C[0];
	E2954->V[0] = C[1];
	return Do(F_change, {P2->V[0], P2->V[1], V(K[3090]), Fn(F_fn_1111, E2954)});
}

/* line 3221 */
static FVal F_fn_1113(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	const FVal& d_ = C[0];
	Put(GetAt(GetAt(d_, P2->V[0]), P1->V[1]), A.item_, P0->V[0]);
	return FVal();
}

/* line 3221 */
static FVal F_fn_1112(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E2956 = NewEnv(P0, 1);
	E2956->V[0] = C[0];
	return Do(F_change, {P2->V[0], P2->V[1], V(K[3090]), Fn(F_fn_1113, E2956)});
}

/* line 3221 */
static FVal F_fn_1115(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = GetAt(GetAt(d_, P2->V[0]), P1->V[1]), Put(T1, A.count_, FVal(JsMax({1., JsRound(Num(P0->V[0]))}))));
	return FVal();
}

/* line 3221 */
static FVal F_fn_1114(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FEnvPtr E2958 = NewEnv(P0, 1);
	E2958->V[0] = C[0];
	return Do(F_change, {P2->V[0], P2->V[1], V(K[3091]), Fn(F_fn_1115, E2958), (Add((Add(P2->V[1], P1->V[0])), P0->V[1]))});
}

/* line 3221 */
static FVal F_fn_1116(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Send(GetAt(d_, P1->V[0]), A.splice_, {P0->V[1], FVal(1.)});
	return FVal();
}

/* act, line 3221 */
static FVal F_act_80(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2;
	return Do(F_change, {P2->V[0], P2->V[1], (Add(V(K[303]), (T2 = (T1 = P0->V[2], IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : Get(P0->V[0], A.item_)))), Fn(F_fn_1116, P0)});
}

/* line 3221 */
static FVal F_fn_1109(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	FEnvPtr E2953 = NewEnv(P0, 3);
	E2953->V[0] = C[0];
	E2953->V[1] = C[1];
	E2953->V[2] = Do(F_rec, {V(A.item_), Get(E2953->V[0], A.item_)});
	FVal have_ = Do(F_countItem, {P1->V[3], Get(P1->V[3], A.who_), Get(E2953->V[0], A.item_)});
	return Do(F_html, {Tpl(422), E2953->V[1], Do(F_dropFor, {Arr({V(A.item_)}), Fn(F_fn_1110, E2953)}), P->RecArt_, E2953->V[2], FVal(42.), P->Ref_, Get(E2953->V[0], A.item_), Fn(F_fn_1112, E2953), P->SayNum_, Get(E2953->V[0], A.count_), Fn(F_fn_1114, E2953), (Is(P0->V[0], A.inputs_) ? Do(F_html, {Tpl(423), ((Ge(have_, (Num(Get(E2953->V[0], A.count_)) * Num(P1->V[4])))) ? V(A.live_) : V(A.bad_)), Do(F_fmt, {have_})}) : FVal(false)), (Is(P0->V[0], A.makes_) ? Do(F_html, {Tpl(424), Do(F_fmt, {FVal((Num((T2 = (T1 = E2953->V[2], IsNil(T1) ? FVal() : Get(T1, A.value_)), Truthy(T2) ? T2 : FVal(0.))) * Num(Get(E2953->V[0], A.count_))))})}) : FVal(false)), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2303])}, {A.tip_, V(A.Remove_)}, {A.act_, Fn(F_act_80, E2953)}})})});
}

/* line 3221 */
static FVal F_fn_1118(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Send(GetAt(d_, P1->V[0]), A.push_, {Obj({{A.item_, P0->V[0]}, {A.count_, FVal(1.)}})});
	return FVal();
}

/* line 3221 */
static FVal F_fn_1117(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E2962 = NewEnv(P0, 1);
	const FVal& __ = C[0];
	E2962->V[0] = C[1];
	return Do(F_change, {P1->V[0], P1->V[1], V(K[3094]), Fn(F_fn_1118, E2962)});
}

/* line 3221 */
static FVal F_fn_1120(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Send(GetAt(d_, P1->V[0]), A.push_, {Obj({{A.item_, P0->V[0]}, {A.count_, FVal(1.)}})});
	return FVal();
}

/* set, line 3221 */
static FVal F_set_7(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E2965 = NewEnv(P0, 1);
	E2965->V[0] = C[0];
	return Do(F_change, {P1->V[0], P1->V[1], V(K[3094]), Fn(F_fn_1120, E2965)});
}

/* line 3221 */
static FVal F_fn_1119(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_pickRecord, {Get(e_, A.currentTarget_), Obj({{A.kind_, V(A.item_)}, {A.create_, FVal(false)}, {A.set_, Fn(F_set_7, P0)}})});
}

/* side, line 3221 */
static FVal F_side_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2952 = NewEnv(P0, 1);
	const FVal& list_ = C[0];
	E2952->V[0] = C[1];
	const FVal& label_ = C[2];
	return Do(F_html, {Tpl(421), label_, Send(list_, A.map_, {Fn(F_fn_1109, E2952)}), Do(F_dropFor, {Arr({V(A.item_)}), Fn(F_fn_1117, E2952)}), Fn(F_fn_1119, E2952), Do(F_icon, {V(A.plus_)})});
}

/* line 3222 */
static FVal F_fn_1121(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Obj({{A.do_, V(A.item_take_)}, {A.item_, Get(x_, A.item_)}, {A.count_, FVal((Num(Get(x_, A.count_)) * Num(P0->V[4])))}});
}

/* line 3222 */
static FVal F_fn_1122(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Obj({{A.do_, V(A.item_give_)}, {A.item_, Get(x_, A.item_)}, {A.count_, FVal((Num(Get(x_, A.count_)) * Num(P0->V[4])))}});
}

/* make, line 3222 */
static FVal F_make_26(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_keep, {Do(F_commit, {Cat({Get(P0->V[2], A.title_), V(K[1470]), P0->V[4]}), P0->V[3], FArrB().Spread(Send(Get(P0->V[2], A.inputs_), A.map_, {Fn(F_fn_1121, P0)})).Spread((Truthy(Get(P0->V[2], A.fee_)) ? Arr({Obj({{A.do_, V(A.item_take_)}, {A.item_, Do(F_money, {})}, {A.count_, FVal((Num(Get(P0->V[2], A.fee_)) * Num(P0->V[4])))}})}) : NewArr())).Spread(Send(Get(P0->V[2], A.makes_), A.map_, {Fn(F_fn_1122, P0)})).End(), NewObj(), V(A.items_)})});
}

/* line 3224 */
static FVal F_fn_1123(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {P0->V[0], P0->V[1], Obj({{A.n_, v_}})});
}

/* RecipeStage, line 3219 */
FVal F_RecipeStage(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E2948 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E2948->V[0] = Get(Q1, A.kind_);
	E2948->V[1] = Get(Q1, A.id_);
	E2948->V[2] = Get(Q1, A.r_);
	E2948->V[3] = Get(P->S_, A.world_);
	FVal ui_ = Do(F_uiOf, {E2948->V[0], E2948->V[1], Obj({{A.n_, FVal(1.)}})});
	E2948->V[4] = Get(ui_, A.n_);
	FVal val_ = Fn(F_val_2, E2948);
	FVal cost_ = (Add(Call(val_, {Get(E2948->V[2], A.inputs_)}), (T1 = Get(E2948->V[2], A.fee_), Truthy(T1) ? T1 : FVal(0.))));
	FVal worth_ = Call(val_, {Get(E2948->V[2], A.makes_)});
	double max_ = JsMinOf(FArrB().Spread(Send(Get(E2948->V[2], A.inputs_), A.map_, {Fn(F_fn_1108, E2948)})).Add(FVal(99.)).List());
	FVal open_ = FVal((!Truthy(Get(E2948->V[2], A.only_when_)) || (Same(Get(Do(F_judge, {Get(E2948->V[2], A.only_when_), Obj({{A.w_, E2948->V[3]}, {A.who_, Get(E2948->V[3], A.who_)}})}), A.t_), FVal(true)))));
	FVal side_ = Fn(F_side_1, E2948);
	FVal make_ = Fn(F_make_26, E2948);
	return Do(F_html, {Tpl(425), Call(side_, {Get(E2948->V[2], A.inputs_), V(A.inputs_), V(A.Takes_)}), P->Art_, (Truthy(Send(Rx(56), A.test_, {Get(E2948->V[2], A.station_)})) ? V(A.hammer_) : (Truthy(Send(Rx(57), A.test_, {Get(E2948->V[2], A.station_)})) ? V(A.leaf_) : (Truthy(Send(Rx(58), A.test_, {Get(E2948->V[2], A.station_)})) ? V(A.honey_) : V(A.bench_)))), FVal(54.), Do(F_title, {Get(E2948->V[2], A.station_)}), Do(F_timeText, {FVal((Num(Get(E2948->V[2], A.seconds_)) * Num(E2948->V[4])))}), (Truthy(Get(E2948->V[2], A.fee_)) ? Do(F_html, {Tpl(426), P->Art_, FVal(14.), Do(F_fmt, {FVal((Num(Get(E2948->V[2], A.fee_)) * Num(E2948->V[4])))})}) : Null), (T2 = Get(E2948->V[2], A.only_when_), Truthy(T2) ? Do(F_html, {Tpl(427), (Truthy(open_) ? V(A.live_) : V(A.warn_)), (Truthy(open_) ? V(A.Learned_) : (Add(V(K[3112]), Do(F_condText, {Get(E2948->V[2], A.only_when_)}))))}) : T2), Call(side_, {Get(E2948->V[2], A.makes_), V(A.makes_), V(A.Makes_)}), P->Slider_, E2948->V[4], FVal(1.), FVal(12.), FVal(1.), Fn(F_fn_1123, E2948), E2948->V[4], FVal(((Lt(max_, E2948->V[4])) || !Truthy(open_))), ((Lt(max_, E2948->V[4])) ? Cat({Send(P->W_, A.name_, {E2948->V[3], Get(E2948->V[3], A.who_)}), V(K[3113]), Do(F_fmt, {FVal(max_)})}) : FVal()), make_, Do(F_icon, {V(A.play_)}), ((Gt(E2948->V[4], 1.)) ? (Add(E2948->V[4], V(K[3114]))) : V(K[3115])), Do(F_fmt, {FVal((Num(cost_) * Num(E2948->V[4])))}), Do(F_fmt, {FVal((Num(worth_) * Num(E2948->V[4])))}), Do(F_cx, {V(A.mono_), (((Num(worth_) - Num(cost_)) >= 0.) ? V(A.ok_) : V(A.bad_))}), Do(F_signed, {FVal(((Num(worth_) - Num(cost_)) * Num(E2948->V[4])))}), Do(F_cx, {V(A.mono_), (((Num(worth_) - Num(cost_)) >= 0.) ? V(A.ok_) : V(A.bad_))}), Do(F_signed, {FVal((((Num(worth_) - Num(cost_)) / Num((T3 = Get(E2948->V[2], A.seconds_), Truthy(T3) ? T3 : FVal(1.)))) * 60.)), FVal(1.)})});
}

/* line 3229 */
static FVal F_fn_1124(const FCall& C)
{
	double D1 = 0;
	const FVal& r_ = C[0];
	return FVal((D1 = Num(Get(r_, A.value_)), D1 / JsMax({0.05, Num(Get(r_, A.weight_))})));
}

/* line 3229 */
static FVal F_fn_1125(const FCall& C)
{
	const FVal& v_ = C[0];
	return FVal((Lt(v_, 2000.)));
}

/* shelf, line 3229 */
static FVal F_shelf_1(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (Add((T2 = (T1 = Get(r_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.shelf_)), Truthy(T2) ? T2 : V(K[5])), Get(r_, A.title_)));
}

/* title, line 3229 */
static FVal F_title_2(const FCall& C)
{
	const FVal& r_ = C[0];
	return Get(r_, A.title_);
}

/* value, line 3229 */
static FVal F_value_1(const FCall& C)
{
	const FVal& r_ = C[0];
	return Get(r_, A.value_);
}

/* weight, line 3229 */
static FVal F_weight_1(const FCall& C)
{
	const FVal& r_ = C[0];
	return Get(r_, A.weight_);
}

/* max_stack, line 3229 */
static FVal F_max_stack_1(const FCall& C)
{
	const FVal& r_ = C[0];
	return Get(r_, A.max_stack_);
}

/* size, line 3229 */
static FVal F_size_3(const FCall& C)
{
	const FVal& r_ = C[0];
	return FVal((Num(Get(r_, A.width_)) * Num(Get(r_, A.height_))));
}

/* rate, line 3229 */
static FVal F_rate_1(const FCall& C)
{
	double D1 = 0;
	const FVal& r_ = C[0];
	return FVal((D1 = Num(Get(r_, A.value_)), D1 / JsMax({0.001, Num(Get(r_, A.weight_))})));
}

/* uses, line 3229 */
static FVal F_uses_2(const FCall& C)
{
	const FVal& r_ = C[0];
	return FVal(LenN(Do(F_usesOf, {V(A.item_), Get(r_, A.id_)})));
}

/* line 3230 */
static FVal F_fn_1126(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	FVal x_ = Call(P0->V[9], {a_});
	FVal y_ = Call(P0->V[9], {b_});
	return FVal((((Lt(x_, y_)) ? (-1.) : ((Gt(x_, y_)) ? 1. : 0.)) * Num(GetAt(P0->V[1], 1.))));
}

/* line 3230 */
static FVal F_fn_1127(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[2], {Arr({P0->V[0], FVal(((Same(GetAt(P1->V[1], 0.), P0->V[0])) ? (-Num(GetAt(P1->V[1], 1.))) : ((Is(P0->V[0], A.title_) || Is(P0->V[0], A.shelf_)) ? 1. : (-1.))))})});
}

/* th, line 3230 */
static FVal F_th_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2983 = NewEnv(P0, 1);
	E2983->V[0] = C[0];
	const FVal& t_ = C[1];
	const FVal& right_ = C[2];
	return Do(F_html, {Tpl(428), (Truthy(right_) ? V(A.r_) : V(K[5])), Fn(F_fn_1127, E2983), ((Same(GetAt(P0->V[1], 0.), E2983->V[0])) ? V(A.gold_) : V(K[5])), t_, ((Same(GetAt(P0->V[1], 0.), E2983->V[0])) ? ((Gt(GetAt(P0->V[1], 1.), 0.)) ? V(K[3119]) : V(K[3120])) : V(K[5]))});
}

/* line 3231 */
static FVal F_fn_1128(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& w_ = C[0];
	for (FIter Q1(P0->V[2]); Q1.Next();)
	{
		FVal i_ = Q1.Value;
		{
			Put(Send(w_, A.rec_, {V(A.item_), i_}), P0->V[0], P0->V[1]);
		}
	}
	return FVal();
}

/* set, line 3231 */
static FVal F_set_8(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E2985 = NewEnv(P0, 3);
	const FVal& r_ = C[0];
	E2985->V[0] = C[1];
	E2985->V[1] = C[2];
	const FVal& label_ = C[3];
	E2985->V[2] = (Truthy(Send(P0->V[3], A.includes_, {Get(r_, A.id_)})) ? P0->V[3] : Arr({Get(r_, A.id_)}));
	Do(F_edit, {Cat({label_, ((LenN(E2985->V[2]) > 1.) ? (Add((Add(V(K[1423]), FVal(LenN(E2985->V[2])))), V(K[3121]))) : V(K[5]))}), Fn(F_fn_1128, E2985), (T1 = (Add(V(A.sheet_), E2985->V[0])), Add(T1, Send(E2985->V[2], A.join_, {})))});
	return FVal();
}

/* line 3232 */
static FVal F_fn_1129(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& v_ = C[0];
	return Call(P1->V[10], {P0->V[0], P0->V[1], v_, (Add(V(K[2135]), Do(F_words, {P0->V[1]})))});
}

/* cell, line 3232 */
static FVal F_cell_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2988 = NewEnv(P0, 2);
	E2988->V[0] = C[0];
	E2988->V[1] = C[1];
	const FVal& o_ = C[2];
	return Do(F_html, {Tpl(429), P->Num_, GetAt(E2988->V[0], E2988->V[1]), (Add((Add(Get(E2988->V[0], A.title_), V(K[6]))), E2988->V[1])), Fn(F_fn_1129, E2988), o_});
}

/* line 3233 */
static FVal F_fn_1131(const FCall& C)
{
	const FVal& r_ = C[0];
	return Get(r_, A.id_);
}

/* line 3233 */
static FVal F_fn_1130(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Call(P0->V[4], {(Truthy(Get(Get(e_, A.target_), A.checked_)) ? Send(P0->V[7], A.map_, {Fn(F_fn_1131, P0)}) : NewArr())});
}

/* line 3233 */
static FVal F_fn_1134(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal((!Same(x_, Get(P0->V[0], A.id_))));
}

/* line 3233 */
static FVal F_fn_1133(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Call(P1->V[4], {(Truthy(Get(Get(e_, A.target_), A.checked_)) ? FArrB().Spread(P1->V[3]).Add(Get(P0->V[0], A.id_)).End() : Send(P1->V[3], A.filter_, {Fn(F_fn_1134, P0)}))});
}

/* line 3233 */
static FVal F_fn_1132(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	double D1 = 0;
	FEnvPtr E2992 = NewEnv(P0, 1);
	E2992->V[0] = C[0];
	return Do(F_html, {Tpl(431), Get(E2992->V[0], A.id_), ToText(FVal((Same(Get(E2992->V[0], A.id_), P0->V[0])))), (Add(V(K[3137]), Get(E2992->V[0], A.title_))), Send(P0->V[3], A.includes_, {Get(E2992->V[0], A.id_)}), Fn(F_fn_1133, E2992), P->Ref_, Get(E2992->V[0], A.id_), (T1 = Get(E2992->V[0], A.desk_), IsNil(T1) ? FVal() : Get(T1, A.shelf_)), Call(P0->V[11], {E2992->V[0], V(A.max_stack_), Obj({{A.min_, FVal(1.)}, {A.whole_, FVal(true)}})}), Call(P0->V[11], {E2992->V[0], V(A.weight_), Obj({{A.min_, FVal(0.)}, {A.step_, FVal(0.05)}})}), Call(P0->V[11], {E2992->V[0], V(A.value_), Obj({{A.min_, FVal(0.)}})}), P->Meter_, FVal((D1 = Num(Get(E2992->V[0], A.value_)), D1 / JsMax({0.05, Num(Get(E2992->V[0], A.weight_))}))), P0->V[8], (Truthy(Get(E2992->V[0], A.weight_)) ? Do(F_fmt, {FVal((Num(Get(E2992->V[0], A.value_)) / Num(Get(E2992->V[0], A.weight_)))), FVal(0.)}) : V(K[22])), Get(E2992->V[0], A.width_), Get(E2992->V[0], A.height_), (T2 = FVal(LenN(Do(F_usesOf, {V(A.item_), Get(E2992->V[0], A.id_)}))), Truthy(T2) ? T2 : V(K[5]))});
}

/* line 3233 */
static FVal F_fn_1135(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[6], {(Add(P0->V[5], FVal(400.)))});
}

/* line 3233 */
static FVal F_fn_1136(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {NewArr()});
}

/* ItemSheet, line 3228 */
FVal F_ItemSheet(const FCall& C)
{
	FEnvPtr E2971 = NewEnv(nullptr, 12);
	const FVal Q1 = C[0];
	FVal kind_ = Get(Q1, A.kind_);
	E2971->V[0] = Get(Q1, A.id_);
	const FVal Q2 = Do(F_useState, {Arr({V(A.shelf_), FVal(1.)})});
	const FVal Q3 = AsList(Q2);
	E2971->V[1] = ItemAt(Q3, 0);
	E2971->V[2] = ItemAt(Q3, 1);
	const FVal Q4 = Do(F_useState, {NewArr()});
	const FVal Q5 = AsList(Q4);
	E2971->V[3] = ItemAt(Q5, 0);
	E2971->V[4] = ItemAt(Q5, 1);
	const FVal Q6 = Do(F_useState, {FVal(200.)});
	const FVal Q7 = AsList(Q6);
	E2971->V[5] = ItemAt(Q7, 0);
	E2971->V[6] = ItemAt(Q7, 1);
	E2971->V[7] = Do(F_all, {V(A.item_)});
	E2971->V[8] = FVal(JsMaxOf(FArrB().Spread(Send(Send(E2971->V[7], A.map_, {Fn(F_fn_1124, E2971)}), A.filter_, {Fn(F_fn_1125, E2971)})).List()));
	E2971->V[9] = GetAt(Obj({{A.shelf_, Fn(F_shelf_1, E2971)}, {A.title_, Fn(F_title_2, E2971)}, {A.value_, Fn(F_value_1, E2971)}, {A.weight_, Fn(F_weight_1, E2971)}, {A.max_stack_, Fn(F_max_stack_1, E2971)}, {A.size_, Fn(F_size_3, E2971)}, {A.rate_, Fn(F_rate_1, E2971)}, {A.uses_, Fn(F_uses_2, E2971)}}), GetAt(E2971->V[1], 0.));
	FVal rows_ = Send(FArrB().Spread(E2971->V[7]).End(), A.sort_, {Fn(F_fn_1126, E2971)});
	FVal th_ = Fn(F_th_1, E2971);
	E2971->V[10] = Fn(F_set_8, E2971);
	E2971->V[11] = Fn(F_cell_1, E2971);
	return Do(F_html, {Tpl(430), FVal((LenN(E2971->V[3]) == LenN(E2971->V[7]))), FVal(((LenN(E2971->V[3]) > 0.) && (LenN(E2971->V[3]) < LenN(E2971->V[7])))), Fn(F_fn_1130, E2971), Call(th_, {V(A.title_), V(A.Item_)}), Call(th_, {V(A.shelf_), V(A.Shelf_)}), Call(th_, {V(A.max_stack_), V(A.Stack_), FVal(1.)}), Call(th_, {V(A.weight_), V(A.Weight_), FVal(1.)}), Call(th_, {V(A.value_), V(A.Value_), FVal(1.)}), Call(th_, {V(A.rate_), V(K[3126])}), Call(th_, {V(A.size_), V(A.Size_)}), Call(th_, {V(A.uses_), V(K[2142]), FVal(1.)}), Send(Send(rows_, A.slice_, {FVal(0.), E2971->V[5]}), A.map_, {Fn(F_fn_1132, E2971)}), ((Gt(LenN(rows_), E2971->V[5])) ? Do(F_html, {Tpl(432), Fn(F_fn_1135, E2971), Do(F_fmt, {FVal((LenN(rows_) - Num(E2971->V[5])))})}) : FVal(false)), (Truthy(LenN(E2971->V[3])) ? Do(F_html, {Tpl(433), Do(F_plural, {FVal(LenN(E2971->V[3])), V(A.item_)}), Fn(F_fn_1136, E2971)}) : Null)});
}

/* line 3237 */
static FVal F_fn_1139(const FCall& C)
{
	const FVal& a_ = C[0];
	return FVal(!Truthy(Send(Arr({V(A.box_), V(A.bed_)}), A.includes_, {a_})));
}

/* line 3237 */
static FVal F_fn_1141(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	Call(P1->V[0], {});
	Call(P2->V[1], {P0->V[0]});
	return FVal();
}

/* line 3237 */
static FVal F_fn_1140(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E3003 = NewEnv(P0, 1);
	E3003->V[0] = C[0];
	return Do(F_html, {Tpl(436), E3003->V[0], Do(F_cx, {V(A.fitcell_), ((Same(E3003->V[0], P1->V[0])) ? V(A.on_) : FVal(false))}), Do(F_title, {E3003->V[0]}), Fn(F_fn_1141, E3003), P->Art_, E3003->V[0], FVal(26.)});
}

/* line 3237 */
static FVal F_fn_1138(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3001 = NewEnv(P0, 1);
	const FVal Q1 = C[0];
	E3001->V[0] = Get(Q1, A.close_);
	return Do(F_html, {Tpl(435), Send(Send(Keys(P->ART_), A.filter_, {Fn(F_fn_1139, E3001)}), A.map_, {Fn(F_fn_1140, E3001)})});
}

/* line 3237 */
static FVal F_fn_1137(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_popover, {Get(e_, A.currentTarget_), Fn(F_fn_1138, P0)});
}

/* ArtPick, line 3237 */
FVal F_ArtPick(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E2999 = NewEnv(nullptr, 2);
	const FVal Q1 = C[0];
	E2999->V[0] = Get(Q1, A.value_);
	FVal kind_ = Get(Q1, A.kind_);
	FVal r_ = Get(Q1, A.r_);
	E2999->V[1] = Get(Q1, A.set_);
	(IsNil(E2999->V[0]) ? (E2999->V[0] = (T1 = r_, IsNil(T1) ? FVal() : (T2 = Get(T1, A.desk_), IsNil(T2) ? FVal() : Get(T2, A.art_)))) : E2999->V[0]);
	return Do(F_html, {Tpl(434), Fn(F_fn_1137, E2999), (Truthy(r_) ? Do(F_html, {Tpl(437), P->RecArt_, kind_, r_, FVal(30.)}) : Do(F_html, {Tpl(438), P->Art_, E2999->V[0], FVal(30.)}))});
}

/* line 3239 */
static FVal F_fn_1142(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.only_when_), v_, V(K[3159])});
}

/* line 3240 */
static FVal F_fn_1143(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	double D1 = 0;
	const FVal& d_ = C[0];
	if ((Truthy(Get(d_, A.columns_)) && Truthy(Get(d_, A.slots_))))
	{
		Put(d_, A.slots_, FVal((D1 = Num(Get(d_, A.columns_)), D1 * FMath::CeilToDouble((Num(Get(P0->V[2], A.slots_)) / Num((T1 = Get(P0->V[2], A.columns_), Truthy(T1) ? T1 : FVal(1.))))))));
	}
	return FVal();
}

/* line 3240 */
static FVal F_fn_1144(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.accepts_), v_, V(K[3176])});
}

/* line 3241 */
static FVal F_fn_1145(const FCall& C)
{
	FVal T1;
	const FVal& u_ = C[0];
	return (T1 = (Is(Get(Get(u_, A.from_), A.kind_), A.loot_) ? FVal(true) : (Is(Get(Get(u_, A.from_), A.kind_), A.recipe_) ? Send(Get(u_, A.path_), A.startsWith_, {V(A.makes_)}) : FVal(false))), Truthy(T1) ? T1 : FVal(Is(Get(Get(u_, A.from_), A.kind_), A.quest_)));
}

/* line 3241 */
static FVal F_fn_1146(const FCall& C)
{
	const FVal& u_ = C[0];
	return (Is(Get(Get(u_, A.from_), A.kind_), A.recipe_) ? Send(Get(u_, A.path_), A.startsWith_, {V(A.inputs_)}) : FVal(false));
}

/* line 3243 */
static FVal F_fn_1147(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setArt, {P0->V[0], P0->V[1], v_});
}

/* line 3243 */
static FVal F_fn_1148(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], V(A.tags_), v_, V(K[3199])});
}

/* line 3243 */
static FVal F_fn_1150(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(Get(d_, A.desk_), A.shelf_, P0->V[0]);
	return FVal();
}

/* line 3243 */
static FVal F_fn_1149(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E3013 = NewEnv(P0, 1);
	E3013->V[0] = C[0];
	return Do(F_change, {P0->V[0], P0->V[1], V(K[3200]), Fn(F_fn_1150, E3013), (Add(P0->V[1], V(A.shelf_)))});
}

/* line 3244 */
static FVal F_fn_1151(const FCall& C)
{
	const FVal& u_ = C[0];
	return (Add((Add(Get(Get(u_, A.from_), A.kind_), V(K[31]))), Get(Get(u_, A.from_), A.id_)));
}

/* line 3244 */
static FVal F_fn_1152(const FCall& C)
{
	const FVal& k_ = C[0];
	return Do(F_html, {Tpl(448), P->Ref_, k_, GetAt(Send(k_, A.split_, {V(K[31])}), 0.), GetAt(Send(k_, A.split_, {V(K[31])}), 1.)});
}

/* line 3245 */
static FVal F_fn_1153(const FCall& C)
{
	const FVal& u_ = C[0];
	return Do(F_html, {Tpl(451), P->Ref_, Get(Get(u_, A.from_), A.id_), Get(Get(u_, A.from_), A.kind_), Get(Get(u_, A.from_), A.id_)});
}

/* line 3245 */
static FVal F_fn_1154(const FCall& C)
{
	const FVal& u_ = C[0];
	return (Add((Add(Get(Get(u_, A.from_), A.kind_), V(K[31]))), Get(Get(u_, A.from_), A.id_)));
}

/* ItemInspect, line 3238 */
FVal F_ItemInspect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	FEnvPtr E3005 = NewEnv(nullptr, 3);
	const FVal Q1 = C[0];
	E3005->V[0] = Get(Q1, A.kind_);
	E3005->V[1] = Get(Q1, A.id_);
	E3005->V[2] = Get(Q1, A.r_);
	FVal view_ = Get(Q1, A.view_);
	if (Is(E3005->V[0], A.recipe_))
	{
		return Do(F_html, {Tpl(439), P->InspHead_, Do(F_html, {Tpl(440), P->RecArt_, E3005->V[0], E3005->V[2], FVal(26.)}), Get(E3005->V[2], A.title_), P->Section_, P->WordF_, E3005->V[0], E3005->V[1], Do(F_stationList, {}), P->NumF_, E3005->V[0], E3005->V[1], FVal(0.), FVal(0.), P->NumF_, E3005->V[0], E3005->V[1], FVal(0.), FVal(0.), P->PickF_, E3005->V[0], E3005->V[1], Arr({Arr({V(A.reserve_), V(K[3155]), V(K[3156])}), Arr({V(A.pay_then_recheck_), V(K[3157]), V(K[3158])})}), P->Section_, P->Section_, P->CondEdit_, Get(E3005->V[2], A.only_when_), Obj({{A.w_, Get(P->S_, A.world_)}, {A.who_, Get(Get(P->S_, A.world_), A.who_)}}), Fn(F_fn_1142, E3005), P->Section_, P->UsesSect_, E3005->V[0], E3005->V[1]});
	}
	if (Is(E3005->V[0], A.container_))
	{
		return Do(F_html, {Tpl(441), P->InspHead_, Do(F_html, {Tpl(442), P->RecArt_, E3005->V[0], E3005->V[2], FVal(26.)}), Get(E3005->V[2], A.title_), P->Section_, P->PickF_, E3005->V[0], E3005->V[1], Arr({Arr({V(A.bag_), V(A.Bag_)}), Arr({V(A.storage_), V(A.Storage_)}), Arr({V(A.equipment_), V(A.Equipment_)}), Arr({V(A.socket_), V(A.Socket_)}), Arr({V(A.ammunition_), V(A.Ammunition_)}), Arr({V(A.ground_), V(A.Ground_)})}), (!Truthy((T1 = Get(E3005->V[2], A.slot_names_), IsNil(T1) ? FVal() : FVal(LenN(T1)))) ? Do(F_html, {Tpl(443), P->NumF_, E3005->V[0], E3005->V[1], FVal(1.), FVal(Endless), (T2 = Get(E3005->V[2], A.columns_), Truthy(T2) ? T2 : FVal(1.)), P->NumF_, E3005->V[0], E3005->V[1], FVal(1.), Fn(F_fn_1143, E3005)}) : FVal(false)), P->NumF_, E3005->V[0], E3005->V[1], FVal(1.), FVal(Endless), P->NumF_, E3005->V[0], E3005->V[1], FVal(1.), P->Section_, P->Section_, (!Truthy((T3 = Get(E3005->V[2], A.slot_names_), IsNil(T3) ? FVal() : FVal(LenN(T3)))) ? Do(F_html, {Tpl(444), P->Field_, P->Tags_, (T4 = Get(E3005->V[2], A.accepts_), Truthy(T4) ? T4 : NewArr()), Do(F_TAG_LIST, {}), Fn(F_fn_1144, E3005), P->Field_}) : FVal(false)), P->SwitchF_, E3005->V[0], E3005->V[1], FVal(true), P->SwitchF_, E3005->V[0], E3005->V[1], P->PickF_, E3005->V[0], E3005->V[1], Arr({Arr({V(A.all_), V(K[3177])}), Arr({V(A.server_), V(K[3178])})}), P->Section_, P->UsesSect_, E3005->V[0], E3005->V[1]});
	}
	FVal src_ = Do(F_usesOf, {V(A.item_), E3005->V[1]});
	FVal got_ = Send(src_, A.filter_, {Fn(F_fn_1145, E3005)});
	FVal spent_ = Send(src_, A.filter_, {Fn(F_fn_1146, E3005)});
	return Do(F_html, {Tpl(445), P->InspHead_, Do(F_html, {Tpl(446), P->RecArt_, E3005->V[2], FVal(26.)}), Get(E3005->V[2], A.title_), Send(Get(P->KINDS_, A.item_), A.line_, {E3005->V[2]}), P->Section_, P->NumF_, E3005->V[0], E3005->V[1], FVal(1.), (Truthy(Get(E3005->V[2], A.inner_)) ? FVal(1.) : FVal()), FVal(1.), (Truthy(Get(E3005->V[2], A.inner_)) ? V(K[3195]) : V(K[3196])), P->NumF_, E3005->V[0], E3005->V[1], FVal(0.), FVal(0.05), FVal(0.), P->NumF_, E3005->V[0], E3005->V[1], FVal(0.), FVal(0.), Do(F_fmt, {FVal((Num(Get(E3005->V[2], A.max_stack_)) * Num(Get(E3005->V[2], A.weight_)))), FVal(2.)}), Do(F_fmt, {FVal((Num(Get(E3005->V[2], A.max_stack_)) * Num(Get(E3005->V[2], A.value_))))}), P->Section_, P->Section_, P->Field_, (Truthy(P->HOST_) ? V(K[3197]) : V(K[3198])), P->ArtPick_, E3005->V[0], E3005->V[2], Fn(F_fn_1147, E3005), P->Field_, P->IconF_, E3005->V[0], E3005->V[1], P->Field_, P->Tags_, (T5 = Get(E3005->V[2], A.tags_), Truthy(T5) ? T5 : NewArr()), Do(F_TAG_LIST, {}), Fn(F_fn_1148, E3005), P->Field_, P->Field_, P->Text_, (T7 = (T6 = Get(E3005->V[2], A.desk_), IsNil(T6) ? FVal() : Get(T6, A.shelf_)), Truthy(T7) ? T7 : V(K[5])), Fn(F_fn_1149, E3005), P->Field_, P->Section_, P->Section_, (T8 = FVal(LenN(got_)), Truthy(T8) ? T8 : Null), (Truthy(LenN(got_)) ? Do(F_html, {Tpl(447), Send(Do(F_uniq, {Send(got_, A.map_, {Fn(F_fn_1151, E3005)})}), A.map_, {Fn(F_fn_1152, E3005)})}) : Do(F_html, {Tpl(449)})), P->Section_, P->Section_, (T9 = FVal(LenN(spent_)), Truthy(T9) ? T9 : Null), FVal(!Truthy(LenN(spent_))), (Truthy(LenN(spent_)) ? Do(F_html, {Tpl(450), Send(spent_, A.map_, {Fn(F_fn_1153, E3005)})}) : Do(F_html, {Tpl(452)})), P->Section_, ((LenN(src_) > (LenN(got_) + LenN(spent_))) ? Do(F_html, {Tpl(453), P->UsesSect_, E3005->V[0], E3005->V[1], Send(FArrB().Spread(got_).Spread(spent_).End(), A.map_, {Fn(F_fn_1154, E3005)})}) : FVal(false))});
}

/* has, line 3118 */
static FVal F_has_2(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return (T1 = Get(r_, A.traits_), IsNil(T1) ? FVal() : Get(T1, A.use_));
}

/* add, line 3118 */
static FVal F_add_5(const FCall& C)
{
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.traits_), Put(T1, A.use_, Arr({Obj({{A.do_, V(A.effect_apply_)}, {A.effect_, Do(F_like, {V(A.effect_), V(A.mend_)})}, {A.inputs_, Obj({{A.power_, FVal(10.)}})}})})));
	return FVal();
}

/* drop, line 3118 */
static FVal F_drop_4(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(Get(d_, A.traits_), A.use_));
	return FVal();
}

/* has, line 3119 */
static FVal F_has_3(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return (T1 = Get(r_, A.gives_), IsNil(T1) ? FVal() : FVal(LenN(T1)));
}

/* add, line 3119 */
static FVal F_add_6(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.gives_, Arr({Obj({{A.as_, V(A.bonus_)}, {A.effect_, Do(F_like, {V(A.effect_), V(A.momentum_)})}, {A.in_, Arr({V(A.equipment_)})}})}));
	return FVal();
}

/* drop, line 3119 */
static FVal F_drop_5(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.gives_, NewArr());
	return FVal();
}

/* has, line 3120 */
static FVal F_has_4(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return (T1 = Get(r_, A.traits_), IsNil(T1) ? FVal() : Get(T1, A.strikes_));
}

/* add, line 3120 */
static FVal F_add_7(const FCall& C)
{
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.traits_), Put(T1, A.strikes_, Arr({Obj({{A.do_, V(A.effect_apply_)}, {A.effect_, Do(F_like, {V(A.effect_), V(A.bleed_)})}, {A.of_, V(A.target_)}})})));
	return FVal();
}

/* drop, line 3120 */
static FVal F_drop_6(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(Get(d_, A.traits_), A.strikes_));
	return FVal();
}

/* has, line 3121 */
static FVal F_has_5(const FCall& C)
{
	const FVal& r_ = C[0];
	return Get(r_, A.lasts_);
}

/* add, line 3121 */
static FVal F_add_8(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.lasts_, FVal(86400.));
	return FVal();
}

/* drop, line 3121 */
static FVal F_drop_7(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.lasts_));
	(Del(d_, A.turns_into_));
	return FVal();
}

/* has, line 3122 */
static FVal F_has_6(const FCall& C)
{
	const FVal& r_ = C[0];
	return Get(r_, A.inner_);
}

/* add, line 3122 */
static FVal F_add_9(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.inner_, Do(F_like, {V(A.container_), V(A.backpack_)}));
	Put(d_, A.max_stack_, FVal(1.));
	return FVal();
}

/* drop, line 3122 */
static FVal F_drop_8(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.inner_));
	return FVal();
}

/* has, line 3123 */
static FVal F_has_7(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T2 = (T1 = Get(r_, A.stays_), Truthy(T1) ? FVal(!Is(Get(r_, A.stays_), A.free_)) : T1), Truthy(T2) ? T2 : Get(r_, A.most_owned_));
}

/* add, line 3123 */
static FVal F_add_10(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.stays_, V(A.player_));
	return FVal();
}

/* drop, line 3123 */
static FVal F_drop_9(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.stays_));
	(Del(d_, A.most_owned_));
	return FVal();
}

/* has, line 3124 */
static FVal F_has_8(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return (T1 = Get(r_, A.also_fills_), IsNil(T1) ? FVal() : FVal(LenN(T1)));
}

/* add, line 3124 */
static FVal F_add_11(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(d_, A.also_fills_, Arr({V(A.off_hand_)}));
	return FVal();
}

/* drop, line 3124 */
static FVal F_drop_10(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(d_, A.also_fills_));
	return FVal();
}

/* has, line 3125 */
static FVal F_has_9(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return (T1 = Get(r_, A.traits_), IsNil(T1) ? FVal() : Get(T1, A.place_));
}

/* add, line 3125 */
static FVal F_add_12(const FCall& C)
{
	const FVal& d_ = C[0];
	Put(Get(d_, A.traits_), A.place_, Obj({{A.surface_, V(A.floor_)}, {A.clear_, FVal(40.)}}));
	return FVal();
}

/* drop, line 3125 */
static FVal F_drop_11(const FCall& C)
{
	const FVal& d_ = C[0];
	(Del(Get(d_, A.traits_), A.place_));
	return FVal();
}

/* line 3161 */
static FVal F_fn_1155(const FCall& C)
{
	const FVal& s_ = C[0];
	return Do(F_html, {Tpl(455), Get(s_, A.name_), Do(F_words, {Get(s_, A.name_)})});
}

/* line 3161 */
static FVal F_fn_1156(const FCall& C)
{
	const FVal& i_ = C[0];
	return Do(F_html, {Tpl(457), i_});
}

/* MiniBox, line 3161 */
FVal F_MiniBox(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal Q1 = C[0];
	FVal d_ = Get(Q1, A.d_);
	return (!Truthy(d_) ? Null : (Truthy((T1 = Get(d_, A.slot_names_), IsNil(T1) ? FVal() : FVal(LenN(T1)))) ? Do(F_html, {Tpl(454), Send(Get(d_, A.slot_names_), A.map_, {Fn(F_fn_1155, nullptr)})}) : Do(F_html, {Tpl(456), Cat({V(K[3224]), (T2 = Get(d_, A.columns_), Truthy(T2) ? T2 : FVal(1.)), V(K[3225])}), Send(Do(F_range, {FVal(JsMin({Num((T3 = Get(d_, A.slots_), Truthy(T3) ? T3 : FVal(0.))), 80.}))}), A.map_, {Fn(F_fn_1156, nullptr)}), Do(F_plural, {(T4 = Get(d_, A.slots_), Truthy(T4) ? T4 : FVal(0.)), V(A.place_)}), (Truthy(Get(d_, A.max_weight_)) ? Cat({V(K[1346]), Do(F_fmt, {Get(d_, A.max_weight_)}), V(K[1559])}) : V(K[5]))})));
}

/* line 3236 */
static FVal F_fn_1157(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.desk_, FObjB().Spread(Get(d_, A.desk_)).Set(A.art_, P0->V[0]).End());
	(Del(Get(d_, A.desk_), A.glyph_));
	(Del(Get(d_, A.desk_), A.tone_));
	return FVal();
}

/* setArt, line 3236 */
FVal F_setArt(const FCall& C)
{
	FEnvPtr E2997 = NewEnv(nullptr, 1);
	const FVal& kind_ = C[0];
	const FVal& id_ = C[1];
	E2997->V[0] = C[2];
	return Do(F_change, {kind_, id_, V(K[3226]), Fn(F_fn_1157, E2997)});
}

/* views, line 3248 */
static FVal F_views_3(const FCall& C)
{
	const FVal& k_ = C[0];
	return (Is(k_, A.item_) ? Arr({Arr({V(A.card_), V(A.Item_), V(A.eye_)}), Arr({V(A.bag_), V(A.Bag_), V(A.bag_), V(K[3227])}), Arr({V(A.sheet_), V(K[3228]), V(A.table_), V(K[3229])})}) : Arr({Arr({V(A.card_), (Is(k_, A.recipe_) ? V(A.Recipe_) : V(A.Container_))})}));
}

void Hoist_KeysStart()
{
	P->readHash_ = Fn(F_readHash, nullptr);
	P->boot_ = Fn(F_boot, nullptr);
	P->pickFile_ = Fn(N_pickFile, nullptr);
	P->discardAll_ = Fn(F_discardAll, nullptr);
	P->rebase_ = Fn(F_rebase, nullptr);
	P->ask_ = Fn(F_ask, nullptr);
	P->QueryTab_ = Fn(F_QueryTab, nullptr);
	P->DatabaseSheet_ = Fn(F_DatabaseSheet, nullptr);
	P->PlacesSheet_ = Fn(F_PlacesSheet, nullptr);
	P->Hud_ = Fn(F_Hud, nullptr);
	P->grantDelta_ = Fn(F_grantDelta, nullptr);
	P->Behaviour_ = Fn(F_Behaviour, nullptr);
	P->ItemCard_ = Fn(F_ItemCard, nullptr);
	P->Footprint_ = Fn(F_Footprint, nullptr);
	P->ItemStage_ = Fn(F_ItemStage, nullptr);
	P->ItemMain_ = Fn(F_ItemMain, nullptr);
	P->BagGrid_ = Fn(F_BagGrid, nullptr);
	P->BagStage_ = Fn(F_BagStage, nullptr);
	P->BoxStage_ = Fn(F_BoxStage, nullptr);
	P->RecipeStage_ = Fn(F_RecipeStage, nullptr);
	P->ItemSheet_ = Fn(F_ItemSheet, nullptr);
	P->ArtPick_ = Fn(F_ArtPick, nullptr);
	P->ItemInspect_ = Fn(F_ItemInspect, nullptr);
}

#pragma optimize("", off)
void Main_KeysStart()
{
	{
		Send(W.document_, A.addEventListener_, {V(A.keydown_), Fn(F_fn_955, nullptr)});
		Send(W.document_, A.addEventListener_, {V(A.dragover_), Fn(F_fn_957, nullptr)});
		Send(W.document_, A.addEventListener_, {V(A.drop_), Fn(F_fn_958, nullptr)});
		Send(Send(W.document_, A.getElementById_, {V(A.databaseFile_)}), A.addEventListener_, {V(A.change_), Fn(F_fn_960, nullptr)});
	}
	{
		P->openSheet_ = Fn(F_openSheet, nullptr);
		P->isExample_ = Fn(F_isExample, nullptr);
		P->loadRecent_ = Fn(F_loadRecent, nullptr);
		P->waiting_ = Fn(F_waiting, nullptr);
		P->databaseMenu_ = Fn(F_databaseMenu, nullptr);
		P->patchStatements_ = Fn(F_patchStatements, nullptr);
		P->patchText_ = Fn(F_patchText, nullptr);
		P->ID_COLS_ = Fn(F_ID_COLS, nullptr);
		P->ASK_ = Obj({{A.item_, Arr({Arr({V(K[2733]), V(K[2734])}), Arr({V(K[2735]), V(K[2736])}), Arr({V(K[2737]), V(K[2738])}), Arr({V(K[2739]), V(K[2740])})})}, {A.recipe_, Arr({Arr({V(K[2733]), V(K[2741])}), Arr({V(K[2742]), V(K[2743])})})}, {A.set_, Arr({Arr({V(K[2744]), V(K[2745])}), Arr({V(K[2746]), V(K[2747])})})}, {A.attribute_, Arr({Arr({V(K[2748]), V(K[2749])}), Arr({V(K[2750]), V(K[2751])}), Arr({V(K[2752]), V(K[2753])})})}, {A.effect_, Arr({Arr({V(K[2733]), V(K[2754])}), Arr({V(K[2755]), V(K[2756])}), Arr({V(K[2757]), V(K[2758])})})}, {A.loot_, Arr({Arr({V(K[2759]), V(K[2760])}), Arr({V(K[2761]), V(K[2762])}), Arr({V(K[2763]), V(K[2764])})})}, {A.dialogue_, Arr({Arr({V(K[2765]), V(K[2766])}), Arr({V(K[2767]), V(K[2768])})})}, {A.quest_, Arr({Arr({V(K[2769]), V(K[2770])}), Arr({V(K[2771]), V(K[2772])}), Arr({V(K[2773]), V(K[2774])})})}, {A.track_, Arr({Arr({V(K[2775]), V(K[2776])}), Arr({V(K[2777]), V(K[2778])})})}, {A.rule_, Arr({Arr({V(K[2779]), V(K[2780])}), Arr({V(K[2781]), V(K[2782])})})}, {A.fact_, Arr({Arr({V(K[2783]), V(K[2784])})})}, {A.event_, Arr({Arr({V(K[2785]), V(K[2786])})})}, {A.setting_, Arr({Arr({V(K[2787]), V(K[2788])})})}, {A.group_, Arr({Arr({V(K[2789]), V(K[2790])})})}, {A.action_, Arr({Arr({V(K[2769]), V(K[2791])})})}, {A.modifier_, Arr({Arr({V(K[2792]), V(K[2793])})})}, {A.director_, Arr({Arr({V(K[2794]), V(K[2795])})})}, {A.object_, Arr({Arr({V(K[2796]), V(K[2797])}), Arr({V(K[2798]), V(K[2799])})})}, {A.scenario_, Arr({Arr({V(K[2800]), V(K[2801])})})}, {A.site_, Arr({Arr({V(K[2802]), V(K[2803])})})}});
		P->askFor_ = Fn(F_askFor, nullptr);
		P->Cell_ = Fn(F_Cell, nullptr);
		P->RowList_ = Fn(F_RowList, nullptr);
	}
	{
		P->checks_ = Fn(F_checks, nullptr);
	}
	{
		P->WHERE_ = Obj({{A.equipment_, Arr({V(A.Worn_), V(A.shield_)})}, {A.bag_, Arr({V(A.Carried_), V(A.bag_)})}, {A.socket_, Arr({V(K[3204]), V(A.ring_)})}});
		P->BEHAVE_ = Obj({{A.use_, Obj({{A.title_, V(K[3205])}, {A.icon_, V(A.hand_)}, {A.sub_, V(K[3206])}, {A.has_, Fn(F_has_2, nullptr)}, {A.add_, Fn(F_add_5, nullptr)}, {A.drop_, Fn(F_drop_4, nullptr)}})}, {A.gives_, Obj({{A.title_, V(K[3207])}, {A.icon_, V(A.shield_)}, {A.sub_, V(K[3208])}, {A.has_, Fn(F_has_3, nullptr)}, {A.add_, Fn(F_add_6, nullptr)}, {A.drop_, Fn(F_drop_5, nullptr)}})}, {A.strikes_, Obj({{A.title_, V(K[3209])}, {A.icon_, V(A.sword_)}, {A.sub_, V(K[3210])}, {A.has_, Fn(F_has_4, nullptr)}, {A.add_, Fn(F_add_7, nullptr)}, {A.drop_, Fn(F_drop_6, nullptr)}})}, {A.spoil_, Obj({{A.title_, V(K[3211])}, {A.icon_, V(A.clock_)}, {A.sub_, V(K[3212])}, {A.has_, Fn(F_has_5, nullptr)}, {A.add_, Fn(F_add_8, nullptr)}, {A.drop_, Fn(F_drop_7, nullptr)}})}, {A.inner_, Obj({{A.title_, V(K[3213])}, {A.icon_, V(A.bag_)}, {A.sub_, V(K[3214])}, {A.has_, Fn(F_has_6, nullptr)}, {A.add_, Fn(F_add_9, nullptr)}, {A.drop_, Fn(F_drop_8, nullptr)}})}, {A.keep_, Obj({{A.title_, V(K[3215])}, {A.icon_, V(A.lock_)}, {A.sub_, V(K[3216])}, {A.has_, Fn(F_has_7, nullptr)}, {A.add_, Fn(F_add_10, nullptr)}, {A.drop_, Fn(F_drop_9, nullptr)}})}, {A.hands_, Obj({{A.title_, V(K[3217])}, {A.icon_, V(A.users_)}, {A.sub_, V(K[3218])}, {A.has_, Fn(F_has_8, nullptr)}, {A.add_, Fn(F_add_11, nullptr)}, {A.drop_, Fn(F_drop_10, nullptr)}})}, {A.place_, Obj({{A.title_, V(K[3219])}, {A.icon_, V(A.pin_)}, {A.sub_, V(K[3220])}, {A.has_, Fn(F_has_9, nullptr)}, {A.add_, Fn(F_add_12, nullptr)}, {A.drop_, Fn(F_drop_11, nullptr)}})}});
		P->MiniBox_ = Fn(F_MiniBox, nullptr);
		P->CELL_ = FVal(42.);
		P->setArt_ = Fn(F_setArt, nullptr);
		Do(F_studio, {V(A.items_), Obj({{A.views_, Fn(F_views_3, nullptr)}, {A.Stage_, P->ItemStage_}, {A.Inspect_, P->ItemInspect_}})});
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
