// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 2803 */
static FVal F_fn_307(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return Send(P0->V[0], A.has_, {Do(F_rowKey, {x_})});
}

/* line 2804 */
static FVal F_fn_308(const FCall& C)
{
	const FVal& x_ = C[0];
	return Send(Get(P->D_, A.has_), A.has_, {Get(x_, A.table_)});
}

/* line 2804 */
static FVal F_fn_309(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(!Truthy(Get(e_, A.refused_)));
}

/* line 2804 */
static FVal F_fn_310(const FCall& C)
{
	const FVal& e_ = C[0];
	return Get(e_, A.row_);
}

/* line 2808 */
static FVal F_fn_311(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal(!Truthy(Send(P0->V[0], A.has_, {Get(e_, A.id_)})));
}

/* line 2809 */
static FVal F_fn_312(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal((!Truthy(Get(e_, A.refused_)) && !Truthy(Get(e_, A.row_))));
}

/* line 2814 */
static FVal F_fn_313(const FCall& C)
{
	const FVal& s_ = C[0];
	return FVal(!Truthy(Get(s_, A.aside_)));
}

/* syncWorld, line 2800 */
FVal F_syncWorld(const FCall& C)
{
	FVal T1;
	FEnvPtr E1088 = NewEnv(nullptr, 1);
	if (((Same(Get(P->D_, A.worldSeen_), Get(P->S_, A.world_))) && (Same(Get(P->D_, A.ledgerSeen_), Get(P->S_, A.ledger_)))))
	{
		return NewArr();
	}
	if (!Truthy(Get(P->D_, A.world_)))
	{
		FEnvPtr E1089 = NewEnv(E1088, 1);
		E1089->V[0] = NewSet(Send(Do(F_worldRows, {Get(P->S_, A.world_)}), A.map_, {P->rowKey_}));
		Put(P->D_, A.world_, Send(Do(F_worldInFile, {Do(F_reader, {Get(P->D_, A.live_)})}), A.filter_, {Fn(F_fn_307, E1089)}));
	}
	FVal next_ = Do(F_worldRows, {Get(P->S_, A.world_)});
	FVal list_ = Do(F_diffRows, {Send(Get(P->D_, A.world_), A.filter_, {Fn(F_fn_308, E1088)}), next_});
	FVal events_ = NewArr();
	E1088->V[0] = NewSet(Send(Send(Get(P->S_, A.ledger_), A.filter_, {Fn(F_fn_309, E1088)}), A.map_, {Fn(F_fn_310, E1088)}));
	Put(P->D_, A.worldError_, Null);
	FVal why_ = (Truthy(LenN(list_)) ? Do(F_attempt, {list_}) : Null);
	if (Truthy(why_))
	{
		Put(P->D_, A.worldError_, Do(F_refusal, {why_}));
	}
	else
	{
		Put(P->D_, A.world_, next_);
	}
	if (Truthy(Send(Get(P->D_, A.has_), A.has_, {V(A.attribute_work_)})))
	{
		Send(Get(P->D_, A.live_), A.exec_, {V(K[1487])});
	}
	if ((Truthy(Send(Get(P->D_, A.has_), A.has_, {V(A.rule_event_)})) && (!Same(Get(P->D_, A.ledgerSeen_), Get(P->S_, A.ledger_)))))
	{
		FVal back_ = Send(Call(Do(F_reader, {Get(P->D_, A.live_)}), {V(K[1488]), Arr({Get(P->D_, A.startEvents_)})}), A.filter_, {Fn(F_fn_311, E1088)});
		for (FIter Q1(Send(Send(Get(P->S_, A.ledger_), A.filter_, {Fn(F_fn_312, E1088)}), A.reverse_, {})); Q1.Next();)
		{
			FVal e_ = Q1.Value;
			const FVal Q2 = e_;
			FVal type_ = Get(Q2, A.type_);
			FVal who_ = Get(Q2, A.who_);
			FVal subject_ = Get(Q2, A.subject_);
			if (IsUndef(subject_)) subject_ = V(K[5]);
			FVal amount_ = Get(Q2, A.amount_);
			if (IsUndef(amount_)) amount_ = FVal(1.);
			FVal day_ = Get(Q2, A.day_);
			FVal hour_ = Get(Q2, A.hour_);
			FVal id_ = Get(Q2, A.id_);
			FVal group_ = Get(Q2, A.group_);
			FVal label_ = Get(Q2, A.label_);
			FVal row_ = Get(Q2, A.row_);
			FVal data_ = Omit(Q2, {A.type_, A.who_, A.subject_, A.amount_, A.day_, A.hour_, A.id_, A.group_, A.label_, A.row_});
			FVal s_ = Obj({{A.op_, V(A.insert_)}, {A.table_, V(A.rule_event_)}, {A.cols_, Arr({V(A.type_), V(A.player_id_), V(A.subject_), V(A.amount_), V(A.data_), V(A.at_)})}, {A.sql_, V(K[1489])}, {A.args_, Arr({type_, (Truthy((T1 = GetAt(Get(Get(P->S_, A.world_), A.owners_), who_), IsNil(T1) ? FVal() : Get(T1, A.other_))) ? V(K[5]) : (Truthy(who_) ? who_ : V(K[5]))), subject_, FVal(JsMax({1., JsRound(Num(amount_))})), JsonText(data_), FVal((((Num((Truthy(day_) ? day_ : FVal(1.))) - 1.) * 86400.) + (Num((Truthy(hour_) ? hour_ : FVal(0.))) * 3600.)))})}});
			try
			{
				Send(Get(P->D_, A.live_), A.run_, {Get(s_, A.sql_), Get(s_, A.args_)});
				Put(e_, A.row_, Get(GetAt(Call(Do(F_reader, {Get(P->D_, A.live_)}), {V(K[1490])}), 0.), A.n_));
				Put(s_, A.key_, Arr({Get(e_, A.row_)}));
				Send(events_, A.push_, {s_});
			}
			catch (const FThrow& Q3)
			{
				FVal x_ = Q3.Value;
				{
					Put(P->D_, A.worldError_, Do(F_refusal, {Get(x_, A.message_)}));
				}
			}
		}
		if (Truthy(LenN(back_)))
		{
			Send(Get(P->D_, A.live_), A.exec_, {V(A.BEGIN_)});
			for (FIter Q4(back_); Q4.Next();)
			{
				FVal e_ = Q4.Value;
				{
					Send(Get(P->D_, A.live_), A.run_, {V(K[1491]), Arr({Get(e_, A.id_)})});
				}
			}
			Send(Get(P->D_, A.live_), A.exec_, {V(K[1492])});
			for (FIter Q5(Entries(Get(Get(P->S_, A.world_), A.totals_))); Q5.Next();)
			{
				const FVal Q6 = AsList(Q5.Value);
				FVal k_ = ItemAt(Q6, 0);
				FVal v_ = ItemAt(Q6, 1);
				const FVal Q7 = Send(k_, A.split_, {V(K[1272])});
				const FVal Q8 = AsList(Q7);
				FVal type_ = ItemAt(Q8, 0);
				FVal subject_ = ItemAt(Q8, 1);
				FVal player_ = ItemAt(Q8, 2);
				Send(Get(P->D_, A.live_), A.run_, {V(K[1493]), Arr({type_, subject_, player_, Get(v_, A.times_), Get(v_, A.amount_)})});
			}
			Send(Get(P->D_, A.live_), A.exec_, {V(A.COMMIT_)});
		}
	}
	Put(P->D_, A.worldSeen_, Get(P->S_, A.world_));
	Put(P->D_, A.ledgerSeen_, Get(P->S_, A.ledger_));
	return FArrB().Spread(Send(list_, A.filter_, {Fn(F_fn_313, E1088)})).Spread(events_).End();
}

/* line 2817 */
static FVal F_fn_314(const FCall& C)
{
	const FVal& k_ = C[0];
	return FVal((!Same(GetAt(Get(P->D_, A.applied_), k_), GetAt(Get(P->S_, A.db_), k_))));
}

/* syncAll, line 2817 */
FVal F_syncAll(const FCall& C)
{
	if (!Truthy(Get(P->D_, A.live_)))
	{
		return FVal();
	}
	if ((Truthy(Send(Keys(P->LAY_), A.some_, {Fn(F_fn_314, nullptr)})) || Truthy(Get(Get(P->D_, A.refused_), A.size_))))
	{
		Do(F_syncDraft, {});
	}
	Do(F_syncWorld, {});
	return FVal();
}

/* line 2799 */
static FVal F_fn_315(const FCall& C)
{
	const FVal& t_ = C[0];
	return Send(Get(P->D_, A.has_), A.has_, {t_});
}

/* line 2799 */
static FVal F_fn_317(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& c_ = C[0];
	return GetAt(GetAt(Get(P->D_, A.cols_), P0->V[0]), c_);
}

/* line 2799 */
static FVal F_fn_318(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& row_ = C[0];
	return Obj({{A.table_, P0->V[0]}, {A.row_, row_}});
}

/* line 2799 */
static FVal F_fn_316(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E1085 = NewEnv(P0, 1);
	E1085->V[0] = C[0];
	FVal cols_ = Send(GetAt(P->WORLD_COLS_, E1085->V[0]), A.filter_, {Fn(F_fn_317, E1085)});
	return Send(Call(P0->V[0], {Cat({V(K[1494]), Send(cols_, A.join_, {V(K[1465])}), V(K[1495]), E1085->V[0], (Is(E1085->V[0], A.editor_desk_) ? V(K[1496]) : V(K[5]))})}), A.map_, {Fn(F_fn_318, E1085)});
}

/* worldInFile, line 2799 */
FVal F_worldInFile(const FCall& C)
{
	FEnvPtr E1083 = NewEnv(nullptr, 1);
	E1083->V[0] = C[0];
	return Send(Send(Keys(P->WORLD_COLS_), A.filter_, {Fn(F_fn_315, E1083)}), A.flatMap_, {Fn(F_fn_316, E1083)});
}

/* fileBytes, line 2821 */
FVal F_fileBytes(const FCall& C)
{
	Do(F_syncAll, {});
	FVal live_ = Get(P->D_, A.live_);
	FVal copy_ = Put(P->D_, A.live_, Call(Get(Get(P->D_, A.SQL_), A.Database_), {Get(P->D_, A.file_)}));
	{
		FFinally Q1([&]()
		{
			Put(P->D_, A.live_, live_);
			Send(copy_, A.close_, {});
		});
		{
			Send(copy_, A.exec_, {V(K[1303])});
			for (FIter Q2(Get(P->D_, A.added_)); Q2.Next();)
			{
				FVal s_ = Q2.Value;
				{
					Send(copy_, A.exec_, {s_});
				}
			}
			FVal why_ = Do(F_attempt, {Do(F_patchStatements, {})});
			if (Truthy(why_))
			{
				Throw(NewError(Do(F_refusal, {why_})));
			}
			return Send(copy_, A.export_, {});
		}
	}
	return FVal();
}

/* saveFile, line 2826 */
FVal F_saveFile(const FCall& C)
{
	FVal T1, T2, T3;
	if ((((Truthy(Do(F_heldBack, {})) || Truthy(P->profileLoading_)) || Truthy(P->profileSaving_)) || Truthy((T1 = Get(P->S_, A.sheet_), IsNil(T1) ? FVal() : Get(T1, A.collisions_)))))
	{
		return FVal();
	}
	if (!Truthy(Get(P->D_, A.handle_)))
	{
		return Do(F_saveFileAs, {});
	}
	(P->profileSaving_ = FVal(!!Truthy(Get(W.window_, A.esgProfile_))));
	{
		FFinally Q1([&]()
		{
			(P->profileSaving_ = FVal(false));
		});
		try
		{
			if ((!Is(Await((T2 = Get(P->D_, A.handle_), !CanSend(T2, A.queryPermission_) ? FVal() : Send(T2, A.queryPermission_, {Obj({{A.mode_, V(A.readwrite_)}})}))), A.granted_) && !Is(Await((T3 = Get(P->D_, A.handle_), !CanSend(T3, A.requestPermission_) ? FVal() : Send(T3, A.requestPermission_, {Obj({{A.mode_, V(A.readwrite_)}})}))), A.granted_)))
			{
				return Do(F_toast, {V(K[1497]), V(A.bad_)});
			}
			FVal disk_ = New(A.Uint8Array_, {Await(Send(Await(Send(Get(P->D_, A.handle_), A.getFile_, {})), A.arrayBuffer_, {}))});
			if ((Truthy(Get(W.window_, A.esgProfile_)) && (Truthy(Get(P->S_, A.profilePending_)) || (!Same(Await(Do(F_digest, {disk_})), Get(P->D_, A.hash_))))))
			{
				if (!Truthy(Await(Do(F_acceptProfile, {}))))
				{
					return FVal();
				}
			}
			else
			{
				if ((!Truthy(Get(W.window_, A.esgProfile_)) && (!Same(Await(Do(F_digest, {disk_})), Get(P->D_, A.hash_)))))
				{
					FVal theirs_ = Do(F_peek, {disk_});
					if (Truthy(LenN(Do(F_changes, {Get(P->S_, A.base_), theirs_}))))
					{
						Put(P->S_, A.sheet_, Obj({{A.type_, V(A.import_)}, {A.pack_, Obj({{A.data_, theirs_}})}, {A.name_, Get(P->D_, A.name_)}, {A.disk_, disk_}}));
						Do(F_redrawAll, {});
						return FVal();
					}
					Await(Do(F_rebase, {disk_, Get(P->S_, A.db_)}));
					return Do(F_saveFile, {});
				}
			}
			Await(Do(F_writeTo, {Get(P->D_, A.handle_)}));
			Do(F_toast, {Cat({V(K[1498]), Get(P->D_, A.name_), V(K[10]), (Truthy(Get(Get(P->D_, A.refused_), A.size_)) ? Cat({V(K[6]), Do(F_plural, {Get(Get(P->D_, A.refused_), A.size_), V(A.record_)}), V(K[1499])}) : V(K[5]))})});
		}
		catch (const FThrow& Q2)
		{
			FVal e_ = Q2.Value;
			{
				Do(F_toast, {(Add(V(K[1500]), (Is(Get(e_, A.name_), A.NoModificationAllowedError_) ? V(K[1501]) : Get(e_, A.message_)))), V(A.bad_)});
			}
		}
	}
	return FVal();
}

/* writeTo, line 2841 */
FVal F_writeTo(const FCall& C)
{
	const FVal& handle_ = C[0];
	FVal bytes_ = Do(F_fileBytes, {});
	FVal out_ = Await(Send(handle_, A.createWritable_, {}));
	Await(Send(out_, A.write_, {bytes_}));
	Await(Send(out_, A.close_, {}));
	FVal back_ = New(A.Uint8Array_, {Await(Send(Await(Send(handle_, A.getFile_, {})), A.arrayBuffer_, {}))});
	FVal hash_ = Await(Do(F_digest, {back_}));
	if ((!Same(hash_, Await(Do(F_digest, {bytes_})))))
	{
		Throw(NewError(V(K[1502])));
	}
	Do(F_settled, {hash_, bytes_});
	return FVal();
}

/* settled, line 2847 */
FVal F_settled(const FCall& C)
{
	FVal T1;
	const FVal& hash_ = C[0];
	const FVal& bytes_ = C[1];
	FVal base_ = FObjB().Spread(Get(P->S_, A.db_)).End();
	for (FIter Q1(Send(Get(P->D_, A.refused_), A.keys_, {})); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		const FVal Q2 = Send(k_, A.split_, {V(K[31])});
		const FVal Q3 = AsList(Q2);
		FVal kind_ = ItemAt(Q3, 0);
		FVal id_ = ItemAt(Q3, 1);
		Put(base_, kind_, FObjB().Spread(GetAt(base_, kind_)).End());
		if (Truthy((T1 = GetAt(Get(P->S_, A.base_), kind_), IsNil(T1) ? FVal() : GetAt(T1, id_))))
		{
			Put(GetAt(base_, kind_), id_, GetAt(GetAt(Get(P->S_, A.base_), kind_), id_));
		}
		else
		{
			(Del(GetAt(base_, kind_), id_));
		}
	}
	AssignAll({P->D_, Obj({{A.hash_, hash_}, {A.file_, bytes_}, {A.bytes_, FVal(LenN(bytes_))}, {A.savedAt_, FVal(DateNow())}, {A.added_, NewArr()}, {A.era_, (Add(Get(P->D_, A.era_), FVal(1.)))}})});
	Do(F_traceNames, {Get(P->S_, A.base_), base_});
	Put(P->S_, A.base_, base_);
	Do(F_invalidate, {});
	Put(P->S_, A.saved_, V(A.saving_));
	Do(F_saveNow, {});
	Do(F_touch, {});
	return FVal();
}

/* saveFileAs, line 2851 */
FVal F_saveFileAs(const FCall& C)
{
	FVal T1;
	if (Truthy(Get(W.window_, A.esgProfile_)))
	{
		return FVal();
	}
	if (Truthy(Get(W.window_, A.showSaveFilePicker_)))
	{
		try
		{
			FVal h_ = Await(Call(W.showSaveFilePicker_, {Obj({{A.id_, V(A.esg_)}, {A.suggestedName_, Get(P->D_, A.name_)}, {A.types_, Arr({Obj({{A.description_, V(K[1441])}, {A.accept_, Obj({{K[1442], Arr({V(K[1443])})}})}})})}})}));
			FVal bytes_ = Do(F_fileBytes, {});
			FVal was_ = Get(P->D_, A.key_);
			Await(Do(F_writeTo, {h_}));
			FVal key_ = (Add(V(A.f_), Send(FVal(DateNow()), A.toString_, {FVal(36.)})));
			for (FIter Q1(Await(Do(N_recents, {}))); Q1.Next();)
			{
				FVal r_ = Q1.Value;
				{
					if ((Truthy(Get(r_, A.handle_)) && Truthy(Await((T1 = Get(r_, A.handle_), !CanSend(T1, A.isSameEntry_) ? FVal() : Send(T1, A.isSameEntry_, {h_}))))))
					{
						(key_ = Get(r_, A.key_));
					}
				}
			}
			Send(P->store_, A.set_, {(Add(Get(P->STORE_, A.draft_), was_)), Null});
			AssignAll({P->D_, Obj({{A.handle_, h_}, {A.name_, Get(h_, A.name_)}, {A.key_, key_}})});
			Await(Do(N_remember, {Obj({{A.key_, key_}, {A.name_, Get(h_, A.name_)}, {A.handle_, h_}})}));
			Send(P->store_, A.set_, {Get(P->STORE_, A.last_), key_});
			Put(P->S_, A.saved_, V(A.saving_));
			Do(F_saveNow, {});
			Do(F_touch, {});
			return Do(F_toast, {Cat({V(K[1498]), Get(h_, A.name_), V(K[1503])})});
		}
		catch (const FThrow& Q2)
		{
			FVal e_ = Q2.Value;
			{
				if (!Is(Get(e_, A.name_), A.AbortError_))
				{
					Do(F_toast, {(Add(V(K[1500]), Get(e_, A.message_))), V(A.bad_)});
				}
				return FVal();
			}
		}
	}
	try
	{
		Do(N_download, {Get(P->D_, A.name_), Do(F_fileBytes, {}), V(K[1442])});
		Do(F_toast, {Cat({V(K[1504]), Get(P->D_, A.name_), V(K[1505])})});
	}
	catch (const FThrow& Q3)
	{
		FVal e_ = Q3.Value;
		{
			Do(F_toast, {Get(e_, A.message_), V(A.bad_)});
		}
	}
	return FVal();
}

/* autosave, line 2860 */
FVal F_autosave(const FCall& C)
{
	Put(P->S_, A.saved_, V(A.saving_));
	Call(W.clearTimeout_, {P->saveTimer_});
	(P->saveTimer_ = Call(W.setTimeout_, {P->saveNow_, FVal(400.)}));
	return FVal();
}

/* saveNow, line 2861 */
FVal F_saveNow(const FCall& C)
{
	Call(W.clearTimeout_, {P->saveTimer_});
	if ((!Is(Get(P->S_, A.saved_), A.saving_) || !Truthy(Get(P->D_, A.live_))))
	{
		return FVal();
	}
	FVal k_ = (Add(Get(P->STORE_, A.draft_), Get(P->D_, A.key_)));
	FVal disk_ = Send(P->store_, A.get_, {k_});
	if ((!IsNull(disk_) && (!Same(disk_, P->seenText_))))
	{
		Put(P->S_, A.conflict_, disk_);
		Put(P->S_, A.saved_, V(A.conflict_));
		return Do(F_touch, {});
	}
	FVal text_ = Do(F_draftText, {});
	if (Truthy(Send(P->store_, A.set_, {k_, text_})))
	{
		(P->seenText_ = text_);
		Put(P->S_, A.saved_, V(A.saved_));
	}
	else
	{
		Put(P->S_, A.saved_, V(A.memory_));
	}
	Do(F_touch, {});
	return FVal();
}

/* line 2874 */
static FVal F_fn_319(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_toast, {Cat({V(K[1506]), Do(F_plural, {FVal(LenN(P0->V[0])), V(A.record_)}), V(K[1507])}), V(A.bad_)});
}

/* restoreDraft, line 2869 */
FVal F_restoreDraft(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E1139 = NewEnv(nullptr, 1);
	FVal text_ = C[0];
	if (IsUndef(text_)) text_ = Send(P->store_, A.get_, {(Add(Get(P->STORE_, A.draft_), Get(P->D_, A.key_)))});
	(P->seenText_ = text_);
	if (!Truthy(text_))
	{
		return FVal();
	}
	FVal v_;
	try
	{
		(v_ = Do(F_parseStrict, {text_}));
		if ((!Same(Get(v_, A.v_), FVal(1.))))
		{
			return FVal();
		}
	}
	catch (const FThrow& Q1)
	{
		(void)Q1;
		{
			return FVal();
		}
	}
	Do(F_regrow, {(T1 = Get(v_, A.tables_), Truthy(T1) ? T1 : NewArr())});
	if (Truthy(Get(W.window_, A.esgProfile_)))
	{
		return Do(F_restoreProfile, {v_});
	}
	FVal db_ = FObjB().Spread(Get(P->S_, A.base_)).End();
	E1139->V[0] = NewArr();
	for (FIter Q2((T2 = Get(v_, A.changes_), Truthy(T2) ? T2 : NewArr())); Q2.Next();)
	{
		FVal c_ = Q2.Value;
		if (!Truthy(GetAt(db_, Get(c_, A.kind_))))
		{
			continue;
		}
		FVal now_ = GetAt(GetAt(Get(P->S_, A.base_), Get(c_, A.kind_)), Get(c_, A.id_));
		if ((((!Same(Get(v_, A.hash_), Get(P->D_, A.hash_))) && !Truthy(Do(F_sameRows, {Get(c_, A.kind_), now_, Get(c_, A.was_)}))) && !Truthy(Do(F_sameRows, {Get(c_, A.kind_), now_, Get(c_, A.now_)}))))
		{
			Send(E1139->V[0], A.push_, {c_});
			continue;
		}
		Put(db_, Get(c_, A.kind_), FObjB().Spread(GetAt(db_, Get(c_, A.kind_))).End());
		if (Truthy(Get(c_, A.now_)))
		{
			Put(GetAt(db_, Get(c_, A.kind_)), Get(c_, A.id_), Get(c_, A.now_));
		}
		else
		{
			(Del(GetAt(db_, Get(c_, A.kind_)), Get(c_, A.id_)));
		}
	}
	Put(P->S_, A.db_, db_);
	Do(F_invalidate, {});
	if (Truthy(LenN(E1139->V[0])))
	{
		Call(W.setTimeout_, {Fn(F_fn_319, E1139), FVal(300.)});
	}
	return FVal();
}

/* line 2859 */
static FVal F_fn_320(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& c_ = C[0];
	return Obj({{A.kind_, Get(c_, A.kind_)}, {A.id_, Get(c_, A.id_)}, {A.was_, (T2 = (T1 = GetAt(Get(P->S_, A.base_), Get(c_, A.kind_)), IsNil(T1) ? FVal() : GetAt(T1, Get(c_, A.id_))), IsNil(T2) ? Null : T2)}, {A.now_, (T4 = (T3 = GetAt(Get(P->S_, A.db_), Get(c_, A.kind_)), IsNil(T3) ? FVal() : GetAt(T3, Get(c_, A.id_))), IsNil(T4) ? Null : T4)}});
}

/* draftText, line 2859 */
FVal F_draftText(const FCall& C)
{
	FVal list_ = Do(F_changes, {});
	return ((Truthy(LenN(list_)) || Truthy(LenN(Get(P->D_, A.added_)))) ? JsonText(Obj({{A.v_, FVal(1.)}, {A.name_, Get(P->D_, A.name_)}, {A.hash_, Get(P->D_, A.hash_)}, {A.tables_, Get(P->D_, A.added_)}, {A.pending_, Get(P->S_, A.profilePending_)}, {A.changes_, Send(list_, A.map_, {Fn(F_fn_320, nullptr)})}})) : Null);
}

/* sameRows, line 2876 */
FVal F_sameRows(const FCall& C)
{
	const FVal& kind_ = C[0];
	const FVal& a_ = C[1];
	const FVal& b_ = C[2];
	return ((!Truthy(a_) && !Truthy(b_)) ? FVal(true) : ((!!Truthy(a_) && !!Truthy(b_)) ? ((Same(a_, b_)) ? FVal(true) : Do(F_same, {Do(F_rowsOf, {kind_, a_}), Do(F_rowsOf, {kind_, b_})})) : FVal(false)));
}

/* who, line 2881 */
static FVal F_who_1(const FCall& C)
{
	const FVal& w_ = C[0];
	return Get(w_, A.who_);
}

/* owner, line 2881 */
static FVal F_owner_1(const FCall& C)
{
	const FVal& w_ = C[0];
	const FVal& id_ = C[1];
	return GetAt(Get(w_, A.owners_), id_);
}

/* role, line 2882 */
static FVal F_role_1(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& w_ = C[0];
	const FVal& ctx_ = C[1];
	const FVal& r_ = C[2];
	return ((IsUndef(r_) || Is(r_, A.me_)) ? (T1 = Get(ctx_, A.who_), Truthy(T1) ? T1 : Get(w_, A.who_)) : (Is(r_, A.target_) ? (T2 = Get(ctx_, A.target_), Truthy(T2) ? T2 : Do(F_foeOf, {w_})) : (Is(r_, A.source_) ? (T4 = (T3 = Get(ctx_, A.source_), Truthy(T3) ? T3 : Get(ctx_, A.who_)), Truthy(T4) ? T4 : Get(w_, A.who_)) : (Is(r_, A.leader_) ? GetAt(Get(w_, A.party_), 0.) : r_))));
}

/* name, line 2883 */
static FVal F_name_1(const FCall& C)
{
	FVal T1, T2;
	const FVal& w_ = C[0];
	const FVal& id_ = C[1];
	return (T2 = (T1 = GetAt(Get(w_, A.owners_), id_), IsNil(T1) ? FVal() : Get(T1, A.name_)), Truthy(T2) ? T2 : Do(F_title, {(Truthy(id_) ? id_ : V(K[5]))}));
}

/* ctxOf, line 2885 */
FVal F_ctxOf(const FCall& C)
{
	const FVal& w_ = C[0];
	const FVal& extra_ = C[1];
	return FObjB().Set(A.who_, Get(w_, A.who_)).Set(A.target_, Do(F_foeOf, {w_})).Spread(extra_).End();
}

/* setAmount, line 2890 */
FVal F_setAmount(const FCall& C)
{
	const FVal& setId_ = C[0];
	const FVal& attribute_ = C[1];
	FVal level_ = C[2];
	if (IsUndef(level_)) level_ = FVal(1.);
	FVal s_ = Do(F_rec, {V(A.set_), setId_});
	return (Truthy(s_) ? Do(F_amountIn, {s_, attribute_, level_}) : FVal());
}

/* line 2895 */
static FVal F_fn_321(const FCall& C)
{
	FVal T1;
	const FVal& m_ = C[0];
	return (T1 = Get(m_, A.layer_), Truthy(T1) ? T1 : FVal(0.));
}

/* line 2895 */
static FVal F_fn_322(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(a_) - Num(b_)));
}

/* line 2896 */
static FVal F_fn_324(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& m_ = C[0];
	return FVal((Gt(Call(P1->V[1], {m_}), 0.)));
}

/* line 2896 */
static FVal F_fn_325(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	double D1 = 0;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((D1 = Num(Call(P1->V[1], {b_})), D1 - Num(Call(P1->V[1], {a_}))));
}

/* line 2896 */
static FVal F_fn_326(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& m_ = C[0];
	return FVal((Lt(Call(P1->V[1], {m_}), 0.)));
}

/* line 2896 */
static FVal F_fn_327(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	double D1 = 0;
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((D1 = Num(Call(P1->V[1], {a_})), D1 - Num(Call(P1->V[1], {b_}))));
}

/* line 2896 */
static FVal F_fn_328(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& m_ = C[0];
	return FObjB().Spread(m_).Set(A.out_, FVal(((!Same(m_, P0->V[0])) && (!Same(m_, P0->V[1]))))).End();
}

/* line 2896 */
static FVal F_fn_323(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E1162 = NewEnv(P0, 2);
	E1162->V[0] = GetAt(Send(Send(P0->V[0], A.filter_, {Fn(F_fn_324, E1162)}), A.sort_, {Fn(F_fn_325, E1162)}), 0.);
	E1162->V[1] = GetAt(Send(Send(P0->V[0], A.filter_, {Fn(F_fn_326, E1162)}), A.sort_, {Fn(F_fn_327, E1162)}), 0.);
	return Send(P0->V[0], A.map_, {Fn(F_fn_328, E1162)});
}

/* pickOf, line 2896 */
static FVal F_pickOf_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E1161 = NewEnv(P0, 2);
	E1161->V[0] = C[0];
	E1161->V[1] = C[1];
	return ((Is(Get(P0->V[1], A.counts_), A.strongest_) && (LenN(E1161->V[0]) > 1.)) ? Call(Fn(F_fn_323, E1161), {}) : E1161->V[0]);
}

/* line 2898 */
static FVal F_fn_329(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2;
	const FVal& m_ = C[0];
	return FVal(((Same((T1 = Get(m_, A.layer_), Truthy(T1) ? T1 : FVal(0.)), P1->V[0])) && (Same((T2 = Get(m_, A.op_), Truthy(T2) ? T2 : V(A.add_)), P0->V[0]))));
}

/* at, line 2898 */
static FVal F_at_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E1170 = NewEnv(P0, 1);
	E1170->V[0] = C[0];
	return Send(P1->V[0], A.filter_, {Fn(F_fn_329, E1170)});
}

/* line 2899 */
static FVal F_fn_330(const FCall& C)
{
	const FVal& m_ = C[0];
	return FVal(!Truthy(Get(m_, A.out_)));
}

/* run, line 2899 */
static FVal F_run_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& list_ = C[0];
	const FVal& label_ = C[1];
	const FVal& fn_ = C[2];
	if (!Truthy(LenN(list_)))
	{
		return FVal();
	}
	FVal before_ = P1->V[2];
	FVal live_ = Send(list_, A.filter_, {Fn(F_fn_330, P0)});
	(P1->V[2] = Call(fn_, {P1->V[2], live_}));
	Send(P1->V[3], A.push_, {Obj({{A.label_, label_}, {A.before_, before_}, {A.after_, P1->V[2]}, {A.mods_, list_}, {A.layer_, P0->V[0]}})});
	return FVal();
}

/* line 2900 */
static FVal F_fn_331(const FCall& C)
{
	const FVal& m_ = C[0];
	return Get(m_, A.amount_);
}

/* line 2900 */
static FVal F_fn_333(const FCall& C)
{
	const FVal& m_ = C[0];
	return Get(m_, A.amount_);
}

/* line 2900 */
static FVal F_fn_332(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	const FVal& l_ = C[1];
	return (Add(v_, Do(F_sum, {Send(l_, A.map_, {Fn(F_fn_333, P0)})})));
}

/* line 2901 */
static FVal F_fn_334(const FCall& C)
{
	const FVal& m_ = C[0];
	return Get(m_, A.amount_);
}

/* line 2901 */
static FVal F_fn_336(const FCall& C)
{
	const FVal& m_ = C[0];
	return Get(m_, A.amount_);
}

/* line 2901 */
static FVal F_fn_335(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	const FVal& l_ = C[1];
	return FVal((Num(v_) * Num((Add(FVal(1.), Do(F_sum, {Send(l_, A.map_, {Fn(F_fn_336, P0)})}))))));
}

/* line 2902 */
static FVal F_fn_337(const FCall& C)
{
	const FVal& m_ = C[0];
	return FVal((-Num(Get(m_, A.amount_))));
}

/* line 2902 */
static FVal F_fn_339(const FCall& C)
{
	const FVal& m_ = C[0];
	return Get(m_, A.amount_);
}

/* line 2902 */
static FVal F_fn_338(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	const FVal& l_ = C[1];
	return FVal((Num(v_) / Num((Add(FVal(1.), Do(F_sum, {Send(l_, A.map_, {Fn(F_fn_339, P0)})}))))));
}

/* line 2903 */
static FVal F_fn_340(const FCall& C)
{
	const FVal& m_ = C[0];
	return FVal((Is(Get(m_, A.op_), A.divide_) ? ((1. / Num(Get(m_, A.amount_))) - 1.) : (Num(Get(m_, A.amount_)) - 1.)));
}

/* line 2903 */
static FVal F_fn_342(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& m_ = C[1];
	return FVal((Is(Get(m_, A.op_), A.divide_) ? (Num(a_) / Num(Get(m_, A.amount_))) : (Num(a_) * Num(Get(m_, A.amount_)))));
}

/* line 2903 */
static FVal F_fn_341(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	const FVal& l_ = C[1];
	return Send(l_, A.reduce_, {Fn(F_fn_342, P0), v_});
}

/* line 2904 */
static FVal F_fn_344(const FCall& C)
{
	const FVal& m_ = C[0];
	return Get(m_, A.amount_);
}

/* line 2904 */
static FVal F_fn_343(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	const FVal& l_ = C[1];
	return (Add(v_, Do(F_sum, {Send(l_, A.map_, {Fn(F_fn_344, P0)})})));
}

/* line 2905 */
static FVal F_fn_345(const FCall& C)
{
	const FVal& v_ = C[0];
	const FVal& l_ = C[1];
	return (Truthy(LenN(l_)) ? Get(GetAt(l_, (LenN(l_) - 1.)), A.amount_) : v_);
}

/* fold, line 2893 */
FVal F_fold(const FCall& C)
{
	FEnvPtr E1158 = NewEnv(nullptr, 4);
	const FVal& base_ = C[0];
	E1158->V[0] = C[1];
	E1158->V[1] = C[2];
	if (IsUndef(E1158->V[1])) E1158->V[1] = NewObj();
	E1158->V[2] = base_;
	E1158->V[3] = NewArr();
	FVal layers_ = Send(Do(F_uniq, {Send(E1158->V[0], A.map_, {Fn(F_fn_321, E1158)})}), A.sort_, {Fn(F_fn_322, E1158)});
	FVal pickOf_ = Fn(F_pickOf_1, E1158);
	for (FIter Q1(layers_); Q1.Next();)
	{
		FEnvPtr E1168 = NewEnv(E1158, 1);
		E1168->V[0] = Q1.Value;
		FVal at_ = Fn(F_at_3, E1168);
		FVal run_ = Fn(F_run_3, E1168);
		Call(run_, {Call(pickOf_, {Call(at_, {V(A.add_)}), Fn(F_fn_331, E1168)}), V(A.Add_), Fn(F_fn_332, E1168)});
		Call(run_, {Call(pickOf_, {Call(at_, {V(A.percent_)}), Fn(F_fn_334, E1168)}), V(A.Percent_), Fn(F_fn_335, E1168)});
		Call(run_, {Call(pickOf_, {Call(at_, {V(A.percent_less_)}), Fn(F_fn_337, E1168)}), V(K[1508]), Fn(F_fn_338, E1168)});
		Call(run_, {Call(pickOf_, {FArrB().Spread(Call(at_, {V(A.multiply_)})).Spread(Call(at_, {V(A.divide_)})).End(), Fn(F_fn_340, E1168)}), V(A.Multiply_), Fn(F_fn_341, E1168)});
		Call(run_, {Call(at_, {V(A.add_last_)}), V(K[1509]), Fn(F_fn_343, E1168)});
		Call(run_, {Call(at_, {V(A.set_)}), V(A.Set_), Fn(F_fn_345, E1168)});
	}
	return Obj({{A.value_, E1158->V[2]}, {A.steps_, E1158->V[3]}});
}

/* liveOf, line 2910 */
FVal F_liveOf(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8;
	const FVal& w_ = C[0];
	const FVal& o_ = C[1];
	FVal out_ = FArrB().Spread((T2 = (T1 = GetAt(Get(w_, A.owners_), o_), IsNil(T1) ? FVal() : Get(T1, A.live_)), Truthy(T2) ? T2 : NewArr())).End();
	for (FIter Q1(Values(Get(w_, A.bags_))); Q1.Next();)
	{
		FVal b_ = Q1.Value;
		FVal role_ = (T3 = Do(F_rec, {V(A.container_), Get(b_, A.def_)}), IsNil(T3) ? FVal() : Get(T3, A.role_));
		if (((!Same(Get(b_, A.owner_), o_)) || !Is(role_, A.equipment_)))
		{
			continue;
		}
		for (FIter Q2(Get(b_, A.stacks_)); Q2.Next();)
		{
			FVal s_ = Q2.Value;
			{
				for (FIter Q3((T5 = (T4 = Do(F_rec, {V(A.item_), Get(s_, A.item_)}), IsNil(T4) ? FVal() : Get(T4, A.gives_)), Truthy(T5) ? T5 : NewArr())); Q3.Next();)
				{
					FVal g_ = Q3.Value;
					{
						if ((!Truthy(Get(g_, A.in_)) || Truthy(Send(Get(g_, A.in_), A.includes_, {role_}))))
						{
							Send(out_, A.push_, {Obj({{A.id_, (Add((Add(Get(s_, A.id_), V(K[27]))), Get(g_, A.as_)))}, {A.effect_, Get(g_, A.effect_)}, {A.source_, o_}, {A.level_, (Add((T6 = Get(s_, A.level_), Truthy(T6) ? T6 : FVal(1.)), (T8 = (T7 = Get(g_, A.level_), IsNil(T7) ? FVal() : Get(T7, A.plus_)), Truthy(T8) ? T8 : FVal(0.))))}, {A.stacks_, FVal(1.)}, {A.via_, Get(Do(F_rec, {V(A.item_), Get(s_, A.item_)}), A.title_)}, {A.gear_, Get(s_, A.id_)}})});
						}
					}
				}
			}
		}
	}
	return out_;
}

/* line 2920 */
static FVal F_fn_346(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1, T2;
	const FVal& c_ = C[0];
	const FVal& i_ = C[1];
	if ((Same(Get(c_, A.attribute_), P2->V[2])))
	{
		Send(P2->V[3], A.push_, {Obj({{A.op_, (T1 = Get(c_, A.op_), Truthy(T1) ? T1 : V(A.add_))}, {A.layer_, Get(c_, A.layer_)}, {A.amount_, Do(F_amountOf, {Get(c_, A.amount_), Obj({{A.w_, P2->V[0]}, {A.target_, P2->V[1]}, {A.source_, Get(P1->V[0], A.source_)}, {A.level_, Get(P1->V[0], A.level_)}, {A.stacks_, (T2 = Get(P1->V[0], A.stacks_), Truthy(T2) ? T2 : FVal(1.))}, {A.inputs_, Get(P1->V[0], A.inputs_)}, {A.live_, FVal(true)}})})}, {A.from_, Obj({{A.kind_, V(A.effect_)}, {A.id_, Get(P0->V[0], A.id_)}})}, {A.via_, Get(P1->V[0], A.via_)}, {A.key_, (Add((Add(Get(P1->V[0], A.id_), V(K[27]))), i_))}})});
	}
	return FVal();
}

/* modsOf, line 2915 */
FVal F_modsOf(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10;
	FEnvPtr E1194 = NewEnv(nullptr, 4);
	E1194->V[0] = C[0];
	E1194->V[1] = C[1];
	E1194->V[2] = C[2];
	FVal ctx_ = C[3];
	if (IsUndef(ctx_)) ctx_ = NewObj();
	E1194->V[3] = NewArr();
	FVal owner_ = GetAt(Get(E1194->V[0], A.owners_), E1194->V[1]);
	for (FIter Q1(Do(F_liveOf, {E1194->V[0], E1194->V[1]})); Q1.Next();)
	{
		FEnvPtr E1195 = NewEnv(E1194, 1);
		E1195->V[0] = Q1.Value;
		{
			FEnvPtr E1196 = NewEnv(E1195, 1);
			E1196->V[0] = Do(F_rec, {V(A.effect_), Get(E1195->V[0], A.effect_)});
			if ((!Truthy(E1196->V[0]) || Truthy(Get(E1195->V[0], A.held_))))
			{
				continue;
			}
			if ((Truthy((T1 = Get(E1196->V[0], A.needs_), IsNil(T1) ? FVal() : Get(T1, A.to_work_))) && (Same(Get(Do(F_judge, {Get(Get(E1196->V[0], A.needs_), A.to_work_), FObjB().Set(A.w_, E1194->V[0]).Spread(Do(F_ctxOf, {E1194->V[0]})).Set(A.who_, E1194->V[1]).End()}), A.t_), FVal(false)))))
			{
				continue;
			}
			Send((T2 = Get(E1196->V[0], A.while_active_), Truthy(T2) ? T2 : NewArr()), A.forEach_, {Fn(F_fn_346, E1196)});
		}
	}
	for (FIter Q2(Entries((T4 = (T3 = owner_, IsNil(T3) ? FVal() : Get(T3, A.ranks_)), Truthy(T4) ? T4 : NewObj()))); Q2.Next();)
	{
		const FVal Q3 = AsList(Q2.Value);
		FVal track_ = ItemAt(Q3, 0);
		FVal ranks_ = ItemAt(Q3, 1);
		FVal t_ = Do(F_rec, {V(A.track_), track_});
		for (FIter Q4(Entries(ranks_)); Q4.Next();)
		{
			const FVal Q5 = AsList(Q4.Value);
			FVal n_ = ItemAt(Q5, 0);
			FVal k_ = ItemAt(Q5, 1);
			{
				for (FIter Q6((T8 = (T5 = t_, IsNil(T5) ? FVal() : (T6 = Get(T5, A.nodes_), IsNil(T6) ? FVal() : (T7 = GetAt(T6, n_), IsNil(T7) ? FVal() : Get(T7, A.bonus_)))), Truthy(T8) ? T8 : NewArr())); Q6.Next();)
				{
					FVal b_ = Q6.Value;
					{
						if (((Same(Get(b_, A.attribute_), E1194->V[2])) && (Gt(k_, 0.))))
						{
							Send(E1194->V[3], A.push_, {Obj({{A.op_, (T9 = Get(b_, A.op_), Truthy(T9) ? T9 : V(A.add_))}, {A.amount_, FVal((Is(Get(b_, A.op_), A.multiply_) ? (FMath::Pow(Num(Get(b_, A.amount_)), Num(k_))) : (Num(Get(b_, A.amount_)) * Num(k_))))}, {A.from_, Obj({{A.kind_, V(A.track_)}, {A.id_, track_}})}, {A.via_, Get(GetAt(Get(t_, A.nodes_), n_), A.title_)}, {A.key_, (Add((Add(track_, V(K[27]))), n_))}})});
						}
					}
				}
			}
		}
	}
	for (FIter Q7((T10 = Get(ctx_, A.extra_), Truthy(T10) ? T10 : NewArr())); Q7.Next();)
	{
		FVal m_ = Q7.Value;
		{
			if ((Same(Get(m_, A.attribute_), E1194->V[2])))
			{
				Send(E1194->V[3], A.push_, {m_});
			}
		}
	}
	return E1194->V[3];
}

/* roundIf, line 2931 */
static FVal F_roundIf_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	double D1 = 0;
	const FVal& v_ = C[0];
	return (Truthy(Get(P0->V[0], A.whole_)) ? FVal((D1 = FMath::Sign(Num(v_)), D1 * JsRound(FMath::Abs(Num(v_))))) : v_);
}

/* attrOf, line 2926 */
FVal F_attrOf(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12;
	FEnvPtr E1203 = NewEnv(nullptr, 1);
	const FVal& w_ = C[0];
	const FVal& o_ = C[1];
	const FVal& a_ = C[2];
	FVal ctx_ = C[3];
	if (IsUndef(ctx_)) ctx_ = NewObj();
	FVal depth_ = C[4];
	if (IsUndef(depth_)) depth_ = FVal(0.);
	E1203->V[0] = Do(F_rec, {V(A.attribute_), a_});
	FVal owner_ = GetAt(Get(w_, A.owners_), o_);
	if ((!Truthy(E1203->V[0]) || !Truthy(owner_)))
	{
		return Obj({{A.held_, FVal(false)}});
	}
	FVal setV_ = Do(F_setAmount, {Get(owner_, A.set_), a_, (T1 = Get(owner_, A.level_), Truthy(T1) ? T1 : FVal(1.))});
	if (!Truthy(Do(F_holds, {w_, o_, a_})))
	{
		return Obj({{A.held_, FVal(false)}, {A.def_, E1203->V[0]}});
	}
	FVal roundIf_ = Fn(F_roundIf_1, E1203);
	FVal cap_ = ((Truthy(Get(E1203->V[0], A.cap_id_)) && (Lt(depth_, 6.))) ? Get(Do(F_attrOf, {w_, o_, Get(E1203->V[0], A.cap_id_), ctx_, (Add(depth_, FVal(1.)))}), A.value_) : FVal());
	FVal max_ = (T2 = (IsNil(cap_) ? Get(E1203->V[0], A.maximum_) : cap_), IsNil(T2) ? FVal(Endless) : T2);
	FVal min_ = (T3 = Get(E1203->V[0], A.minimum_), IsNil(T3) ? FVal((-Endless)) : T3);
	if (Is(Get(E1203->V[0], A.kind_), A.pool_))
	{
		FVal v_ = (T7 = (T6 = (T5 = (T4 = Get(owner_, A.pool_), IsNil(T4) ? FVal() : GetAt(T4, a_)), IsNil(T5) ? setV_ : T5), IsNil(T6) ? cap_ : T6), IsNil(T7) ? FVal(0.) : T7);
		return Obj({{A.held_, FVal(true)}, {A.def_, E1203->V[0]}, {A.base_, v_}, {A.value_, Do(F_clamp, {Call(roundIf_, {v_}), min_, max_})}, {A.min_, min_}, {A.max_, max_}, {A.cap_, cap_}, {A.steps_, NewArr()}, {A.pool_, FVal(true)}});
	}
	FVal read_ = ((Truthy(Get(E1203->V[0], A.formula_)) && (Lt(depth_, 6.))) ? Do(F_attrOf, {w_, o_, Get(Get(E1203->V[0], A.formula_), A.attribute_), ctx_, (Add(depth_, FVal(1.)))}) : Null);
	FVal start_ = (Truthy(read_) ? (Add(FVal((Num((T8 = Get(read_, A.value_), IsNil(T8) ? FVal(0.) : T8)) * Num((T9 = Get(Get(E1203->V[0], A.formula_), A.times_), IsNil(T9) ? FVal(1.) : T9)))), (T10 = Get(Get(E1203->V[0], A.formula_), A.plus_), IsNil(T10) ? FVal(0.) : T10))) : (IsNil(setV_) ? FVal(0.) : setV_));
	FVal earned_ = (T12 = (T11 = Get(owner_, A.earned_), IsNil(T11) ? FVal() : GetAt(T11, a_)), Truthy(T12) ? T12 : FVal(0.));
	FVal f_ = Do(F_fold, {(Add(start_, earned_)), Do(F_modsOf, {w_, o_, a_, ctx_}), E1203->V[0]});
	FVal v_ = Do(F_clamp, {Call(roundIf_, {Get(f_, A.value_)}), min_, max_});
	return Obj({{A.held_, FVal(true)}, {A.def_, E1203->V[0]}, {A.start_, start_}, {A.earned_, earned_}, {A.base_, (Add(start_, earned_))}, {A.value_, v_}, {A.raw_, Get(f_, A.value_)}, {A.min_, min_}, {A.max_, max_}, {A.steps_, Get(f_, A.steps_)}, {A.formula_, (Truthy(read_) ? Get(E1203->V[0], A.formula_) : Null)}});
}

/* changeAttr, line 2941 */
FVal F_changeAttr(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	double D1 = 0;
	const FVal& w_ = C[0];
	const FVal& o_ = C[1];
	const FVal& a_ = C[2];
	const FVal& by_ = C[3];
	FVal opt_ = C[4];
	if (IsUndef(opt_)) opt_ = NewObj();
	FVal now_ = Do(F_attrOf, {w_, o_, a_});
	FVal d_ = Get(now_, A.def_);
	FVal owner_ = GetAt(Get(w_, A.owners_), o_);
	if (!Truthy(Get(now_, A.held_)))
	{
		return Obj({{A.ok_, FVal(false)}, {A.why_, Cat({Send(P->W_, A.name_, {w_, o_}), V(K[1510]), (Truthy(d_) ? Get(d_, A.title_) : a_)})}});
	}
	if ((Is(Get(d_, A.writer_), A.domain_owned_) || Is(Get(d_, A.writer_), A.external_)))
	{
		return Obj({{A.ok_, FVal(false)}, {A.why_, Cat({Get(d_, A.title_), V(K[1511]), (T1 = Get(d_, A.domain_), Truthy(T1) ? T1 : V(K[1512])), V(K[1513])})}});
	}
	FVal before_ = Get(now_, A.value_);
	FVal rest_ = (Truthy(Get(d_, A.whole_)) ? FVal((D1 = FMath::Sign(Num(by_)), D1 * JsRound(FMath::Abs(Num(by_))))) : by_);
	double soaked_ = 0.;
	if (Is(Get(d_, A.kind_), A.pool_))
	{
		if (((Lt(rest_, 0.)) && !Truthy(Get(opt_, A.price_))))
		{
			{
				FVal s_ = Get(d_, A.absorbed_by_);
				double hop_ = 0.;
				for (; (Truthy(s_) && (hop_ < 4.)); void((void((s_ = (T2 = Do(F_rec, {V(A.attribute_), s_}), IsNil(T2) ? FVal() : Get(T2, A.absorbed_by_)))), FVal((hop_++)))))
				{
					FVal sh_ = Do(F_attrOf, {w_, o_, s_});
					if (!Truthy(Get(sh_, A.held_)))
					{
						break;
					}
					double take_ = JsMin({(Num(Get(sh_, A.value_)) - Num((T3 = Get(sh_, A.min_), Truthy(T3) ? T3 : FVal(0.)))), (-Num(rest_))});
					if ((take_ > 0.))
					{
						Put(owner_, A.pool_, FObjB().Spread(Get(owner_, A.pool_)).SetAt(s_, FVal((Num(Get(sh_, A.value_)) - take_))).End());
						(rest_ = (Add(rest_, FVal(take_))));
						(soaked_ += take_);
					}
				}
			}
		}
		FVal floor_ = (((Lt(rest_, 0.)) && !IsNil(Get(opt_, A.not_below_))) ? FVal(JsMin({Num(before_), JsMax({Num(Get(now_, A.min_)), Num(Get(opt_, A.not_below_))})})) : Get(now_, A.min_));
		FVal v_ = Do(F_clamp, {(Add(before_, rest_)), floor_, Get(now_, A.max_)});
		Put(owner_, A.pool_, FObjB().Spread(Get(owner_, A.pool_)).SetAt(a_, v_).End());
		return Obj({{A.ok_, FVal(true)}, {A.before_, before_}, {A.after_, v_}, {A.delta_, FVal((Num(v_) - Num(before_)))}, {A.soaked_, FVal(soaked_)}, {A.lost_, FVal(((Num(by_) - (Num(v_) - Num(before_))) + soaked_))}, {A.empty_, FVal(((Gt(before_, Get(now_, A.min_))) && (Le(v_, Get(now_, A.min_)))))}});
	}
	Put(owner_, A.earned_, FObjB().Spread(Get(owner_, A.earned_)).SetAt(a_, (Add((T5 = (T4 = Get(owner_, A.earned_), IsNil(T4) ? FVal() : GetAt(T4, a_)), Truthy(T5) ? T5 : FVal(0.)), rest_))).End());
	FVal after_ = Get(Do(F_attrOf, {w_, o_, a_}), A.value_);
	return Obj({{A.ok_, FVal(true)}, {A.before_, before_}, {A.after_, after_}, {A.delta_, FVal((Num(after_) - Num(before_)))}, {A.soaked_, FVal(0.)}});
}

/* curveAt, line 2888 */
FVal F_curveAt(const FCall& C)
{
	FVal T1;
	const FVal& pts_ = C[0];
	const FVal& x_ = C[1];
	if (!Truthy(LenN(pts_)))
	{
		return FVal(0.);
	}
	if ((Le(x_, GetAt(GetAt(pts_, 0.), 0.))))
	{
		return GetAt(GetAt(pts_, 0.), 1.);
	}
	{
		double i_ = 1.;
		for (; (i_ < LenN(pts_)); void((i_++)))
		{
			if ((Le(x_, GetAt(GetAt(pts_, i_), 0.))))
			{
				return Do(F_lerp, {GetAt(GetAt(pts_, (i_ - 1.)), 1.), GetAt(GetAt(pts_, i_), 1.), FVal(((Num(x_) - Num(GetAt(GetAt(pts_, (i_ - 1.)), 0.))) / Num((T1 = FVal((Num(GetAt(GetAt(pts_, i_), 0.)) - Num(GetAt(GetAt(pts_, (i_ - 1.)), 0.)))), Truthy(T1) ? T1 : FVal(1.)))))});
			}
		}
	}
	return GetAt(GetAt(pts_, (LenN(pts_) - 1.)), 1.);
}

/* amountIn, line 2889 */
FVal F_amountIn(const FCall& C)
{
	FVal T1;
	const FVal& s_ = C[0];
	const FVal& attribute_ = C[1];
	const FVal& level_ = C[2];
	FVal c_ = ((Gt(level_, 1.)) ? (T1 = Get(s_, A.by_level_), IsNil(T1) ? FVal() : GetAt(T1, attribute_)) : FVal(false));
	return (Truthy(c_) ? Do(F_curveAt, {c_, level_}) : GetAt(Get(s_, A.amounts_), attribute_));
}

/* holds, line 2891 */
FVal F_holds(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& w_ = C[0];
	const FVal& o_ = C[1];
	const FVal& a_ = C[2];
	FVal s_ = Do(F_rec, {V(A.set_), (T1 = GetAt(Get(w_, A.owners_), o_), IsNil(T1) ? FVal() : Get(T1, A.set_))});
	FVal d_ = Do(F_rec, {V(A.attribute_), a_});
	return ((!!Truthy(s_) && !!Truthy(d_)) ? (T3 = (T2 = ((Has(Get(s_, A.amounts_), a_)) ? FVal(true) : (!IsNil(Get(d_, A.formula_)) ? Do(F_holds, {w_, o_, Get(Get(d_, A.formula_), A.attribute_)}) : FVal(false))), Truthy(T2) ? T2 : FVal((Is(Get(d_, A.kind_), A.pool_) && (Has(Get(s_, A.amounts_), Get(d_, A.cap_id_)))))), Truthy(T3) ? T3 : FVal((Has((T4 = Get(GetAt(Get(w_, A.owners_), o_), A.earned_), Truthy(T4) ? T4 : NewObj()), a_)))) : FVal(false));
}

/* amountOf, line 2960 */
FVal F_amountOf(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15;
	const FVal& spec_ = C[0];
	const FVal& c_ = C[1];
	if (IsType(spec_, A.number_))
	{
		return spec_;
	}
	if (IsNil(spec_))
	{
		return FVal(0.);
	}
	FVal v_;
	if (!IsUndef(Get(spec_, A.given_)))
	{
		(v_ = (T3 = (T2 = (T1 = Get(c_, A.inputs_), IsNil(T1) ? FVal() : GetAt(T1, Get(spec_, A.given_))), IsNil(T2) ? Get(spec_, A.default_) : T2), IsNil(T3) ? FVal(0.) : T3));
	}
	else
	{
		if (!IsUndef(Get(spec_, A.attribute_)))
		{
			FVal who_ = ((Is(Get(spec_, A.of_), A.source_) || Is(Get(spec_, A.of_), A.striker_)) ? Get(c_, A.source_) : Get(c_, A.target_));
			FVal a_ = (Truthy(Get(c_, A.w_)) ? Do(F_attrOf, {Get(c_, A.w_), who_, Get(spec_, A.attribute_)}) : Null);
			(v_ = (!Truthy((T4 = a_, IsNil(T4) ? FVal() : Get(T4, A.held_))) ? FVal(0.) : (Is(Get(spec_, A.read_), A.share_) ? FVal((Truthy((Num(Get(a_, A.max_)) - Num((T5 = Get(a_, A.min_), Truthy(T5) ? T5 : FVal(0.))))) ? ((Num(Get(a_, A.value_)) - Num((T6 = Get(a_, A.min_), Truthy(T6) ? T6 : FVal(0.)))) / (Num(Get(a_, A.max_)) - Num((T7 = Get(a_, A.min_), Truthy(T7) ? T7 : FVal(0.))))) : 0.)) : (Is(Get(spec_, A.read_), A.base_) ? Get(a_, A.base_) : Get(a_, A.value_)))));
		}
		else
		{
			if (!IsUndef(Get(spec_, A.level_)))
			{
				(v_ = FVal((Num(Get(spec_, A.level_)) * Num((T8 = Get(c_, A.level_), Truthy(T8) ? T8 : FVal(1.))))));
			}
			else
			{
				if (!IsUndef(Get(spec_, A.stacks_)))
				{
					(v_ = FVal((Num(Get(spec_, A.stacks_)) * Num((T9 = Get(c_, A.stacks_), Truthy(T9) ? T9 : FVal(1.))))));
				}
				else
				{
					if (!IsUndef(Get(spec_, A.copies_)))
					{
						(v_ = FVal((Num(Get(spec_, A.copies_)) * Num((T10 = Get(c_, A.copies_), Truthy(T10) ? T10 : FVal(1.))))));
					}
					else
					{
						if (!IsUndef(Get(spec_, A.hit_)))
						{
							(v_ = FVal((Num((T11 = Get(c_, A.hit_), Truthy(T11) ? T11 : FVal(0.))) * Num((IsType(Get(spec_, A.hit_), A.number_) ? Get(spec_, A.hit_) : FVal(1.))))));
						}
						else
						{
							if (Truthy(Get(spec_, A.random_)))
							{
								const FVal Q1 = Get(spec_, A.random_);
								const FVal Q2 = AsList(Q1);
								FVal a_ = ItemAt(Q2, 0);
								FVal b_ = ItemAt(Q2, 1);
								FVal u_ = (Truthy(Get(c_, A.rng_)) ? Send(c_, A.rng_, {}) : FVal(0.5));
								(v_ = (Truthy(Get(spec_, A.whole_)) ? (Add(a_, FVal(FMath::FloorToDouble((Num(u_) * ((Num(b_) - Num(a_)) + 1.)))))) : Do(F_lerp, {a_, b_, u_})));
								if ((!Truthy(Get(c_, A.rng_)) && Truthy(Get(spec_, A.whole_))))
								{
									(v_ = FVal((Num((Add(a_, b_))) / 2.)));
								}
							}
							else
							{
								if (Truthy(Get(spec_, A.curve_)))
								{
									(v_ = Do(F_curveAt, {Get(spec_, A.curve_), Do(F_amountOf, {Get(spec_, A.at_), c_})}));
								}
								else
								{
									(v_ = (T12 = Get(spec_, A.amount_), IsNil(T12) ? FVal(0.) : T12));
								}
							}
						}
					}
				}
			}
		}
	}
	return Do(F_clamp, {(T14 = FVal((Num(v_) * Num((T13 = Get(spec_, A.times_), IsNil(T13) ? FVal(1.) : T13)))), Add(T14, ((Truthy(Get(spec_, A.plus_)) && IsType(Get(spec_, A.plus_), A.object_)) ? Do(F_amountOf, {Get(spec_, A.plus_), c_}) : (T15 = Get(spec_, A.plus_), IsNil(T15) ? FVal(0.) : T15)))), (IsType(Get(spec_, A.least_), A.number_) ? Get(spec_, A.least_) : FVal((-Endless))), (IsType(Get(spec_, A.most_), A.number_) ? Get(spec_, A.most_) : FVal(Endless))});
}

/* amountText, line 2976 */
FVal F_amountText(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& spec_ = C[0];
	const FVal& sign_ = C[1];
	if (IsType(spec_, A.number_))
	{
		return (Truthy(sign_) ? Do(F_signed, {spec_}) : Do(F_fmt, {spec_}));
	}
	if (IsNil(spec_))
	{
		return V(K[30]);
	}
	FVal tail_ = (T1 = ((!IsUndef(Get(spec_, A.times_)) && (!Same(Get(spec_, A.times_), FVal(1.)))) ? (Add(V(K[1514]), Do(F_fmt, {Get(spec_, A.times_)}))) : V(K[5])), Add(T1, ((IsType(Get(spec_, A.plus_), A.number_) && Truthy(Get(spec_, A.plus_))) ? (T2 = (Add(V(K[6]), ((Gt(Get(spec_, A.plus_), 0.)) ? V(K[1515]) : V(K[1516])))), Add(T2, Do(F_fmt, {FVal(FMath::Abs(Num(Get(spec_, A.plus_))))}))) : V(K[5]))));
	if (!IsUndef(Get(spec_, A.given_)))
	{
		return (Add((Add(V(K[1517]), Do(F_words, {Get(spec_, A.given_)}))), tail_));
	}
	if (!IsUndef(Get(spec_, A.attribute_)))
	{
		return (Add((Add((T3 = ((Is(Get(spec_, A.of_), A.source_) || Is(Get(spec_, A.of_), A.striker_)) ? (Add((Add(V(K[1518]), Get(spec_, A.of_))), V(K[1519]))) : V(K[5])), Add(T3, (T5 = (T4 = Do(F_rec, {V(A.attribute_), Get(spec_, A.attribute_)}), IsNil(T4) ? FVal() : Send(Get(T4, A.title_), A.toLowerCase_, {})), Truthy(T5) ? T5 : Get(spec_, A.attribute_)))), (Is(Get(spec_, A.read_), A.share_) ? V(K[1520]) : V(K[5])))), tail_));
	}
	if (!IsUndef(Get(spec_, A.level_)))
	{
		return (Add((Add(Do(F_fmt, {Get(spec_, A.level_)}), V(K[1521]))), tail_));
	}
	if (!IsUndef(Get(spec_, A.stacks_)))
	{
		return (Add((Add(Do(F_fmt, {Get(spec_, A.stacks_)}), V(K[1522]))), tail_));
	}
	if (!IsUndef(Get(spec_, A.hit_)))
	{
		return (Add(V(K[1523]), tail_));
	}
	if (Truthy(Get(spec_, A.random_)))
	{
		return (Add(Cat({Do(F_fmt, {GetAt(Get(spec_, A.random_), 0.)}), V(K[1212]), Do(F_fmt, {GetAt(Get(spec_, A.random_), 1.)})}), tail_));
	}
	if (Truthy(Get(spec_, A.curve_)))
	{
		return (Add(V(K[1524]), Do(F_amountText, {Get(spec_, A.at_)})));
	}
	return JsonText(spec_);
}

/* line 3000 */
static FVal F_fn_347(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& t_ = C[0];
	return (T1 = Get(P0->V[4], A.tags_), IsNil(T1) ? FVal() : Send(T1, A.includes_, {t_}));
}

/* line 3002 */
static FVal F_fn_348(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& o_ = C[0];
	return FVal(((!Same(Get(o_, A.id_), Get(P0->V[0], A.id_))) && !Truthy(Send(P0->V[2], A.includes_, {Get(o_, A.id_)}))));
}

/* line 3003 */
static FVal F_fn_349(const FCall& C)
{
	FVal T1, T2;
	const FVal& o_ = C[0];
	return FVal((Num((T2 = (T1 = Do(F_rec, {V(A.item_), Get(o_, A.item_)}), IsNil(T1) ? FVal() : Get(T1, A.weight_)), Truthy(T2) ? T2 : FVal(0.))) * Num(Get(o_, A.n_))));
}

/* line 3004 */
static FVal F_fn_350(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& t_ = C[0];
	return (T1 = Get(P1->V[4], A.tags_), IsNil(T1) ? FVal() : Send(T1, A.includes_, {t_}));
}

/* line 3004 */
static FVal F_fn_352(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.name_), P0->V[0])));
}

/* line 3004 */
static FVal F_fn_351(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E1231 = NewEnv(P0, 1);
	E1231->V[0] = C[0];
	return Send(Get(P1->V[3], A.slot_names_), A.findIndex_, {Fn(F_fn_352, E1231)});
}

/* line 3004 */
static FVal F_fn_354(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& n_ = C[0];
	return FVal((Same(Get(GetAt(Get(P1->V[3], A.slot_names_), P1->V[1]), A.name_), n_)));
}

/* line 3004 */
static FVal F_fn_353(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	const FVal& o_ = C[0];
	return (T1 = ((Same(Get(o_, A.x_), P1->V[1])) ? FVal(true) : Send(P0->V[0], A.includes_, {Get(o_, A.x_)})), Truthy(T1) ? T1 : Send((T3 = (T2 = Do(F_rec, {V(A.item_), Get(o_, A.item_)}), IsNil(T2) ? FVal() : Get(T2, A.also_fills_)), Truthy(T3) ? T3 : NewArr()), A.some_, {Fn(F_fn_354, P0)}));
}

/* cannotPlace, line 2997 */
FVal F_cannotPlace(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E1225 = NewEnv(nullptr, 5);
	const FVal& w_ = C[0];
	const FVal& bag_ = C[1];
	E1225->V[0] = C[2];
	E1225->V[1] = C[3];
	const FVal& y_ = C[4];
	E1225->V[2] = C[5];
	if (IsUndef(E1225->V[2])) E1225->V[2] = NewArr();
	E1225->V[3] = Do(F_rec, {V(A.container_), Get(bag_, A.def_)});
	E1225->V[4] = Do(F_rec, {V(A.item_), Get(E1225->V[0], A.item_)});
	if ((!Truthy(E1225->V[3]) || !Truthy(E1225->V[4])))
	{
		return V(A.not_known_);
	}
	if ((Truthy((T1 = Get(E1225->V[3], A.accepts_), IsNil(T1) ? FVal() : FVal(LenN(T1)))) && !Truthy(Send(Get(E1225->V[3], A.accepts_), A.some_, {Fn(F_fn_347, E1225)}))))
	{
		return V(A.not_accepted_);
	}
	if ((Truthy(Get(E1225->V[4], A.inner_)) && (Same(Get(bag_, A.inside_), Get(E1225->V[0], A.id_)))))
	{
		return V(A.not_possible_);
	}
	FVal others_ = Send(Get(bag_, A.stacks_), A.filter_, {Fn(F_fn_348, E1225)});
	if ((Truthy(Get(E1225->V[3], A.max_weight_)) && (Gt((Add(Do(F_sum, {Send(others_, A.map_, {Fn(F_fn_349, E1225)})}), FVal((Num(Get(E1225->V[4], A.weight_)) * Num(Get(E1225->V[0], A.n_)))))), (Add(Get(E1225->V[3], A.max_weight_), FVal(1e-09)))))))
	{
		return V(A.too_heavy_);
	}
	if (Truthy((T2 = Get(E1225->V[3], A.slot_names_), IsNil(T2) ? FVal() : FVal(LenN(T2)))))
	{
		FEnvPtr E1229 = NewEnv(E1225, 1);
		FVal slot_ = GetAt(Get(E1225->V[3], A.slot_names_), E1225->V[1]);
		if (!Truthy(slot_))
		{
			return V(A.no_place_);
		}
		if ((Truthy((T3 = Get(slot_, A.accepts_), IsNil(T3) ? FVal() : FVal(LenN(T3)))) && !Truthy(Send(Get(slot_, A.accepts_), A.some_, {Fn(F_fn_350, E1229)}))))
		{
			return V(A.not_accepted_);
		}
		E1229->V[0] = Send((T4 = Get(E1225->V[4], A.also_fills_), Truthy(T4) ? T4 : NewArr()), A.map_, {Fn(F_fn_351, E1229)});
		if (Truthy(Send(others_, A.some_, {Fn(F_fn_353, E1229)})))
		{
			return V(A.no_place_);
		}
		return Null;
	}
	const FVal Q1 = Do(F_sizeOfStack, {E1225->V[0]});
	const FVal Q2 = AsList(Q1);
	FVal W1_ = ItemAt(Q2, 0);
	FVal H1_ = ItemAt(Q2, 1);
	FVal cols_ = (T5 = Get(E1225->V[3], A.columns_), Truthy(T5) ? T5 : FVal(1.));
	FVal rows_ = Do(F_rowsOfBag, {E1225->V[3]});
	if (((((Lt(E1225->V[1], 0.)) || (Lt(y_, 0.))) || (Gt((Add(E1225->V[1], W1_)), cols_))) || (Gt((Add(y_, H1_)), rows_))))
	{
		return V(A.no_place_);
	}
	for (FIter Q3(others_); Q3.Next();)
	{
		FVal o_ = Q3.Value;
		const FVal Q4 = Do(F_sizeOfStack, {o_});
		const FVal Q5 = AsList(Q4);
		FVal a_ = ItemAt(Q5, 0);
		FVal b_ = ItemAt(Q5, 1);
		if (((((Lt(E1225->V[1], (Add(Get(o_, A.x_), a_)))) && (Lt(Get(o_, A.x_), (Add(E1225->V[1], W1_))))) && (Lt(y_, (Add(Get(o_, A.y_), b_))))) && (Lt(Get(o_, A.y_), (Add(y_, H1_))))))
		{
			return V(A.no_place_);
		}
	}
	return Null;
}

/* findSpot, line 3010 */
FVal F_findSpot(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	double D1 = 0;
	const FVal& w_ = C[0];
	const FVal& bag_ = C[1];
	const FVal& s_ = C[2];
	FVal d_ = Do(F_rec, {V(A.container_), Get(bag_, A.def_)});
	if (!Truthy(d_))
	{
		return Null;
	}
	if (Truthy((T1 = Get(d_, A.slot_names_), IsNil(T1) ? FVal() : FVal(LenN(T1)))))
	{
		{
			double i_ = 0.;
			for (; (i_ < LenN(Get(d_, A.slot_names_))); void((i_++)))
			{
				if (!Truthy(Do(F_cannotPlace, {w_, bag_, s_, FVal(i_), FVal(0.)})))
				{
					return Obj({{A.x_, FVal(i_)}, {A.y_, FVal(0.)}, {A.turn_, FVal(false)}});
				}
			}
		}
		return Null;
	}
	for (FIter Q1(((T3 = (T2 = Do(F_rec, {V(A.item_), Get(s_, A.item_)}), IsNil(T2) ? FVal() : Get(T2, A.width_)), Same(T3, (T4 = Do(F_rec, {V(A.item_), Get(s_, A.item_)}), IsNil(T4) ? FVal() : Get(T4, A.height_)))) ? Arr({FVal(false)}) : Arr({FVal(false), FVal(true)}))); Q1.Next();)
	{
		FVal turn_ = Q1.Value;
		{
			{
				double y_ = 0.;
				for (; (D1 = y_, Lt(D1, Do(F_rowsOfBag, {d_}))); void((y_++)))
				{
					{
						double x_ = 0.;
						for (; (Lt(x_, (T5 = Get(d_, A.columns_), Truthy(T5) ? T5 : FVal(1.)))); void((x_++)))
						{
							if (!Truthy(Do(F_cannotPlace, {w_, bag_, FObjB().Spread(s_).Set(A.turn_, turn_).End(), FVal(x_), FVal(y_)})))
							{
								return Obj({{A.x_, FVal(x_)}, {A.y_, FVal(y_)}, {A.turn_, turn_}});
							}
						}
					}
				}
			}
		}
	}
	return Null;
}

/* line 3021 */
static FVal F_fn_355(const FCall& C)
{
	FVal T1, T2;
	const FVal& b_ = C[0];
	return FVal(!Truthy((T1 = Arr({V(A.equipment_), V(A.socket_)}), Send(T1, A.includes_, {(T2 = Do(F_rec, {V(A.container_), Get(b_, A.def_)}), IsNil(T2) ? FVal() : Get(T2, A.role_))}))));
}

/* line 3022 */
static FVal F_fn_356(const FCall& C)
{
	const FVal& s_ = C[0];
	return FObjB().Spread(s_).End();
}

/* giveItem, line 3017 */
FVal F_giveItem(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& w_ = C[0];
	const FVal& o_ = C[1];
	const FVal& item_ = C[2];
	const FVal& n_ = C[3];
	FVal it_ = Do(F_rec, {V(A.item_), item_});
	if (!Truthy(it_))
	{
		return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.not_known_)}});
	}
	if ((Truthy(Get(it_, A.most_owned_)) && (Gt((Add(Do(F_countItem, {w_, o_, item_}), n_)), Get(it_, A.most_owned_)))))
	{
		return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.too_many_)}, {A.say_, Cat({Send(P->W_, A.name_, {w_, o_}), V(K[1525]), Get(it_, A.most_owned_), V(K[6]), Get(it_, A.title_)})}});
	}
	FVal why_ = V(A.no_place_);
	for (FIter Q1(Send(Do(F_bagsOf, {w_, o_}), A.filter_, {Fn(F_fn_355, nullptr)})); Q1.Next();)
	{
		FVal bag_ = Q1.Value;
		FVal t_ = FObjB().Spread(bag_).Set(A.stacks_, Send(Get(bag_, A.stacks_), A.map_, {Fn(F_fn_356, nullptr)})).End();
		FVal left_ = n_;
		for (FIter Q2(Get(t_, A.stacks_)); Q2.Next();)
		{
			FVal s_ = Q2.Value;
			{
				if ((((Same(Get(s_, A.item_), item_)) && Truthy(left_)) && !Truthy(Get(s_, A.held_))))
				{
					double add_ = JsMin({Num(left_), (Num((T1 = Get(it_, A.max_stack_), Truthy(T1) ? T1 : FVal(1.))) - Num(Get(s_, A.n_)))});
					if (((add_ > 0.) && !(Truthy(Get(Do(F_rec, {V(A.container_), Get(t_, A.def_)}), A.max_weight_)) && (T2 = (Add(Do(F_bagWeight, {t_}), FVal((add_ * Num(Get(it_, A.weight_)))))), Gt(T2, Get(Do(F_rec, {V(A.container_), Get(t_, A.def_)}), A.max_weight_))))))
					{
						(T3 = s_, T4 = Get(T3, A.n_), Put(T3, A.n_, Add(T4, FVal(add_))));
						(left_ = FVal((Num(left_) - add_)));
					}
				}
			}
		}
		while ((Gt(left_, 0.)))
		{
			FVal s_ = Obj({{A.id_, (Add(V(A.s_), FVal(Step(P->stackSeq_, 1, true))))}, {A.item_, item_}, {A.n_, FVal(JsMin({Num(left_), Num((T5 = Get(it_, A.max_stack_), Truthy(T5) ? T5 : FVal(1.)))}))}});
			FVal at_ = Do(F_findSpot, {w_, t_, s_});
			if (!Truthy(at_))
			{
				FVal d_ = Do(F_rec, {V(A.container_), Get(t_, A.def_)});
				if ((Truthy(Get(d_, A.max_weight_)) && (Gt((Add(Do(F_bagWeight, {t_}), FVal((Num(Get(s_, A.n_)) * Num(Get(it_, A.weight_)))))), Get(d_, A.max_weight_)))))
				{
					(why_ = V(A.too_heavy_));
				}
				break;
			}
			Send(Get(t_, A.stacks_), A.push_, {FObjB().Spread(s_).Spread(at_).End()});
			(left_ = FVal((Num(left_) - Num(Get(s_, A.n_)))));
		}
		if (!Truthy(left_))
		{
			Put(Get(w_, A.bags_), Get(bag_, A.id_), t_);
			return Obj({{A.ok_, FVal(true)}, {A.bag_, Get(bag_, A.id_)}});
		}
	}
	return Obj({{A.ok_, FVal(false)}, {A.why_, why_}, {A.say_, Cat({Send(P->W_, A.name_, {w_, o_}), V(K[1526]), n_, V(K[6]), Get(it_, A.title_)})}});
}

/* line 3033 */
static FVal F_fn_357(const FCall& C)
{
	const FVal& s_ = C[0];
	return FObjB().Spread(s_).End();
}

/* line 3033 */
static FVal F_fn_358(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& s_ = C[0];
	if (((!Same(Get(s_, A.item_), P0->V[0])) || !Truthy(P0->V[1])))
	{
		return FVal(true);
	}
	double t_ = JsMin({Num(P0->V[1]), Num(Get(s_, A.n_))});
	(T1 = s_, T2 = Get(T1, A.n_), Put(T1, A.n_, FVal(Num(T2) - t_)));
	(P0->V[1] = FVal((Num(P0->V[1]) - t_)));
	return FVal((Gt(Get(s_, A.n_), 0.)));
}

/* takeItem, line 3029 */
FVal F_takeItem(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E1254 = NewEnv(nullptr, 2);
	const FVal& w_ = C[0];
	const FVal& o_ = C[1];
	E1254->V[0] = C[2];
	const FVal& n_ = C[3];
	FVal have_ = Do(F_countItem, {w_, o_, E1254->V[0]});
	FVal it_ = Do(F_rec, {V(A.item_), E1254->V[0]});
	if ((Lt(have_, n_)))
	{
		return Obj({{A.ok_, FVal(false)}, {A.why_, V(A.missing_)}, {A.say_, Cat({V(K[1527]), n_, V(K[6]), (T2 = (T1 = it_, IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : E1254->V[0]), V(K[1528]), have_})}});
	}
	E1254->V[1] = n_;
	for (FIter Q1(Do(F_bagsOf, {w_, o_})); Q1.Next();)
	{
		FVal b_ = Q1.Value;
		if (!Truthy(E1254->V[1]))
		{
			break;
		}
		FVal list_ = Send(Send(Get(b_, A.stacks_), A.map_, {Fn(F_fn_357, E1254)}), A.filter_, {Fn(F_fn_358, E1254)});
		Put(Get(w_, A.bags_), Get(b_, A.id_), FObjB().Spread(b_).Set(A.stacks_, list_).End());
	}
	return Obj({{A.ok_, FVal(true)}});
}

/* line 2991 */
static FVal F_fn_359(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& b_ = C[0];
	return FVal((Same(Get(b_, A.owner_), P0->V[0])));
}

/* bagsOf, line 2991 */
FVal F_bagsOf(const FCall& C)
{
	FEnvPtr E1215 = NewEnv(nullptr, 1);
	const FVal& w_ = C[0];
	E1215->V[0] = C[1];
	return Send(Values(Get(w_, A.bags_)), A.filter_, {Fn(F_fn_359, E1215)});
}

/* line 2992 */
static FVal F_fn_360(const FCall& C)
{
	const FVal& b_ = C[0];
	return Get(b_, A.stacks_);
}

/* line 2992 */
static FVal F_fn_361(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.item_), P0->V[0])));
}

/* line 2992 */
static FVal F_fn_362(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.n_);
}

/* countItem, line 2992 */
FVal F_countItem(const FCall& C)
{
	FEnvPtr E1217 = NewEnv(nullptr, 1);
	const FVal& w_ = C[0];
	const FVal& o_ = C[1];
	E1217->V[0] = C[2];
	return Do(F_sum, {Send(Send(Send(Do(F_bagsOf, {w_, o_}), A.flatMap_, {Fn(F_fn_360, E1217)}), A.filter_, {Fn(F_fn_361, E1217)}), A.map_, {Fn(F_fn_362, E1217)})});
}

/* sizeOfStack, line 2993 */
FVal F_sizeOfStack(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& s_ = C[0];
	FVal i_ = (T1 = Do(F_rec, {V(A.item_), Get(s_, A.item_)}), Truthy(T1) ? T1 : Obj({{A.width_, FVal(1.)}, {A.height_, FVal(1.)}}));
	return (Truthy(Get(s_, A.turn_)) ? Arr({(T2 = Get(i_, A.height_), Truthy(T2) ? T2 : FVal(1.)), (T3 = Get(i_, A.width_), Truthy(T3) ? T3 : FVal(1.))}) : Arr({(T4 = Get(i_, A.width_), Truthy(T4) ? T4 : FVal(1.)), (T5 = Get(i_, A.height_), Truthy(T5) ? T5 : FVal(1.))}));
}

/* rowsOfBag, line 2994 */
FVal F_rowsOfBag(const FCall& C)
{
	FVal T1, T2;
	const FVal& d_ = C[0];
	return (Truthy(Get(d_, A.columns_)) ? FVal(FMath::CeilToDouble((Num((T1 = Get(d_, A.slots_), Truthy(T1) ? T1 : FVal(40.))) / Num(Get(d_, A.columns_))))) : (T2 = Get(d_, A.slots_), Truthy(T2) ? T2 : FVal(1.)));
}

/* line 2995 */
static FVal F_fn_363(const FCall& C)
{
	FVal T1, T2;
	const FVal& s_ = C[0];
	return FVal((Num((T2 = (T1 = Do(F_rec, {V(A.item_), Get(s_, A.item_)}), IsNil(T1) ? FVal() : Get(T1, A.weight_)), Truthy(T2) ? T2 : FVal(0.))) * Num(Get(s_, A.n_))));
}

/* bagWeight, line 2995 */
FVal F_bagWeight(const FCall& C)
{
	const FVal& b_ = C[0];
	return Do(F_sum, {Send(Get(b_, A.stacks_), A.map_, {Fn(F_fn_363, nullptr)})});
}

/* line 3043 */
static FVal F_fn_364(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Do(F_judge, {k_, P0->V[1]});
}

/* line 3043 */
static FVal F_fn_365(const FCall& C)
{
	const FVal& k_ = C[0];
	return Get(k_, A.t_);
}

/* line 3050 */
static FVal F_fn_366(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& v_ = C[0];
	return (IsNil(v_) ? Null : (Add(FVal((Num(v_) * Num((T1 = Get(GetAt(P0->V[0], P0->V[2]), A.times_), IsNil(T1) ? FVal(1.) : T1)))), (T2 = Get(GetAt(P0->V[0], P0->V[2]), A.plus_), Truthy(T2) ? T2 : FVal(0.)))));
}

/* judge, line 3040 */
FVal F_judge(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E1259 = NewEnv(nullptr, 3);
	E1259->V[0] = C[0];
	E1259->V[1] = C[1];
	if ((!Truthy(E1259->V[0]) || (IsArr(E1259->V[0]) && !Truthy(LenN(E1259->V[0])))))
	{
		return Obj({{A.t_, FVal(true)}, {A.kids_, NewArr()}});
	}
	if (IsArr(E1259->V[0]))
	{
		return Do(F_judge, {Obj({{A.all_, E1259->V[0]}}), E1259->V[1]});
	}
	if ((Truthy(Get(E1259->V[0], A.all_)) || Truthy(Get(E1259->V[0], A.any_))))
	{
		FVal kids_ = Send((T1 = Get(E1259->V[0], A.all_), Truthy(T1) ? T1 : Get(E1259->V[0], A.any_)), A.map_, {Fn(F_fn_364, E1259)});
		FVal t_ = Send(kids_, A.map_, {Fn(F_fn_365, E1259)});
		FVal any_ = FVal(!!Truthy(Get(E1259->V[0], A.any_)));
		return Obj({{A.t_, (Truthy(Send(t_, A.includes_, {any_})) ? any_ : (Truthy(Send(t_, A.includes_, {Null})) ? Null : FVal(!Truthy(any_))))}, {A.kids_, kids_}});
	}
	if (Truthy(Get(E1259->V[0], A.not_)))
	{
		FVal k_ = Do(F_judge, {Get(E1259->V[0], A.not_), E1259->V[1]});
		return Obj({{A.t_, (IsNull(Get(k_, A.t_)) ? Null : FVal(!Truthy(Get(k_, A.t_))))}, {A.kids_, Arr({k_})}, {A.have_, Get(k_, A.have_)}});
	}
	FVal q_ = GetAt(P->QUESTIONS_, Get(E1259->V[0], A.ask_));
	if (!Truthy(q_))
	{
		return Obj({{A.t_, Null}, {A.why_, V(K[1538])}});
	}
	FVal have_ = Do(F_answer, {E1259->V[0], E1259->V[1]});
	if ((IsUndef(have_) || IsNull(have_)))
	{
		return Obj({{A.t_, Null}, {A.why_, V(K[1539])}});
	}
	if (Is(Get(q_, A.cmp_), A.flag_))
	{
		return Obj({{A.t_, FVal(!!Truthy(have_))}, {A.have_, have_}});
	}
	if (Is(Get(q_, A.cmp_), A.enum_))
	{
		return Obj({{A.t_, FVal((Same(have_, Get(E1259->V[0], A.is_))))}, {A.have_, have_}, {A.need_, Get(E1259->V[0], A.is_)}});
	}
	E1259->V[2] = Do(F_opOf, {E1259->V[0]});
	FVal need_ = (Truthy(Do(F_isObj, {GetAt(E1259->V[0], E1259->V[2])})) ? Call(Fn(F_fn_366, E1259), {Do(F_answer, {GetAt(E1259->V[0], E1259->V[2]), E1259->V[1]})}) : (T2 = GetAt(E1259->V[0], E1259->V[2]), IsNil(T2) ? FVal(1.) : T2));
	if (IsNil(need_))
	{
		return Obj({{A.t_, Null}, {A.have_, have_}});
	}
	return Obj({{A.t_, FVal((Is(E1259->V[2], A.at_most_) ? (Le(have_, need_)) : (Is(E1259->V[2], A.is_) ? (Same(have_, need_)) : (Ge(have_, need_)))))}, {A.have_, have_}, {A.need_, need_}, {A.op_, E1259->V[2]}});
}

/* line 3059 */
static FVal F_fn_367(const FCall& C)
{
	const FVal& b_ = C[0];
	return Get(b_, A.stacks_);
}

/* line 3059 */
static FVal F_fn_368(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& s_ = C[0];
	return (T1 = Do(F_rec, {V(A.item_), Get(s_, A.item_)}), IsNil(T1) ? FVal() : (T2 = Get(T1, A.tags_), IsNil(T2) ? FVal() : Send(T2, A.includes_, {Get(P0->V[0], A.tag_)})));
}

/* line 3059 */
static FVal F_fn_369(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.n_);
}

/* line 3062 */
static FVal F_fn_371(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& g_ = C[0];
	return FVal((Same(Get(g_, A.label_), Get(P0->V[0], A.label_))));
}

/* line 3062 */
static FVal F_fn_370(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& L_ = C[0];
	return Send((T2 = (T1 = Do(F_rec, {V(A.effect_), Get(L_, A.effect_)}), IsNil(T1) ? FVal() : Get(T1, A.gives_)), Truthy(T2) ? T2 : NewArr()), A.some_, {Fn(F_fn_371, P0)});
}

/* line 3063 */
static FVal F_fn_372(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& L_ = C[0];
	return FVal((Same(Get(L_, A.effect_), Get(P0->V[0], A.effect_))));
}

/* line 3066 */
static FVal F_fn_373(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& r_ = C[0];
	return FVal((Same(Get(r_, A.quest_), Get(P0->V[0], A.quest_))));
}

/* answer, line 3054 */
FVal F_answer(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16, T17, T18, T19;
	FEnvPtr E1265 = NewEnv(nullptr, 1);
	E1265->V[0] = C[0];
	const FVal& x_ = C[1];
	FVal w_ = Get(x_, A.w_);
	FVal who_ = Send(P->W_, A.role_, {w_, x_, Get(E1265->V[0], A.of_)});
	FVal o_ = GetAt(Get(w_, A.owners_), who_);
	FVal guest_ = FVal((Is(Get(w_, A.view_), A.guest_) && (!Same(who_, Get(w_, A.who_)))));
	{
		const FVal Q1 = Get(E1265->V[0], A.ask_);
		switch (Same(Q1, V(A.item_count_)) ? 0 : Same(Q1, V(A.item_tagged_)) ? 1 : Same(Q1, V(A.item_room_)) ? 2 : Same(Q1, V(A.attribute_amount_)) ? 3 : Same(Q1, V(A.effect_labels_)) ? 4 : Same(Q1, V(A.effect_live_)) ? 5 : Same(Q1, V(A.loot_times_)) ? 6 : Same(Q1, V(A.dialogue_seen_)) ? 7 : Same(Q1, V(A.quest_status_)) ? 8 : Same(Q1, V(A.progression_rank_)) ? 9 : Same(Q1, V(A.progression_known_)) ? 10 : Same(Q1, V(A.rule_fact_)) ? 11 : Same(Q1, V(A.rule_times_)) ? 12 : Same(Q1, V(A.rule_members_)) ? 13 : Same(Q1, V(A.world_day_)) ? 14 : Same(Q1, V(A.world_hour_)) ? 15 : Same(Q1, V(A.chance_)) ? 16 : Same(Q1, V(A.near_)) ? 17 : -1)
		{
		case 0:
		{
			return (Truthy(guest_) ? Null : Do(F_countItem, {w_, who_, Get(E1265->V[0], A.item_)}));
		}
		break;
		case 1:
		{
			return (Truthy(guest_) ? Null : Do(F_sum, {Send(Send(Send(Do(F_bagsOf, {w_, who_}), A.flatMap_, {Fn(F_fn_367, E1265)}), A.filter_, {Fn(F_fn_368, E1265)}), A.map_, {Fn(F_fn_369, E1265)})}));
		}
		break;
		case 2:
		{
			{
				FVal t_ = Do(F_clone, {w_});
				double n_ = 0.;
				while (((n_ < 99.) && Truthy(Get(Do(F_giveItem, {t_, who_, Get(E1265->V[0], A.item_), FVal(1.)}), A.ok_))))
				{
					(n_++);
				}
				return FVal(n_);
			}
		}
		[[fallthrough]];
		case 3:
		{
			{
				FVal d_ = Do(F_rec, {V(A.attribute_), Get(E1265->V[0], A.attribute_)});
				if (!Truthy(d_))
				{
					return Null;
				}
				if ((Truthy(guest_) && !Is(Get(d_, A.seen_by_), A.everyone_)))
				{
					return Null;
				}
				FVal a_ = Do(F_attrOf, {w_, who_, Get(E1265->V[0], A.attribute_)});
				return (Truthy(Get(a_, A.held_)) ? Get(a_, A.value_) : FVal(0.));
			}
		}
		[[fallthrough]];
		case 4:
		{
			return (Truthy(guest_) ? Null : (T3 = Send((T2 = (T1 = o_, IsNil(T1) ? FVal() : Get(T1, A.labels_)), Truthy(T2) ? T2 : NewArr()), A.includes_, {Get(E1265->V[0], A.label_)}), Truthy(T3) ? T3 : Send((T5 = (T4 = o_, IsNil(T4) ? FVal() : Get(T4, A.live_)), Truthy(T5) ? T5 : NewArr()), A.some_, {Fn(F_fn_370, E1265)})));
		}
		break;
		case 5:
		{
			return Send(Do(F_liveOf, {w_, who_}), A.some_, {Fn(F_fn_372, E1265)});
		}
		break;
		case 6:
		{
			return (T7 = (T6 = Get(w_, A.opened_), IsNil(T6) ? FVal() : GetAt(T6, (Add((Add(who_, V(K[27]))), Get(E1265->V[0], A.loot_))))), Truthy(T7) ? T7 : FVal(0.));
		}
		break;
		case 7:
		{
			return FVal(!!Truthy((T8 = Get(w_, A.heard_), IsNil(T8) ? FVal() : GetAt(T8, (Add((Add(who_, V(K[27]))), Get(E1265->V[0], A.dialogue_)))))));
		}
		break;
		case 8:
		{
			{
				FVal r_ = Send(Send(Values((T9 = Get(w_, A.quests_), Truthy(T9) ? T9 : NewObj())), A.filter_, {Fn(F_fn_373, E1265)}), A.pop_, {});
				return (Truthy(r_) ? Get(r_, A.status_) : V(A.none_));
			}
		}
		[[fallthrough]];
		case 9:
		{
			return FVal((Gt((T13 = (T10 = o_, IsNil(T10) ? FVal() : (T11 = Get(T10, A.ranks_), IsNil(T11) ? FVal() : (T12 = GetAt(T11, Get(E1265->V[0], A.track_)), IsNil(T12) ? FVal() : GetAt(T12, Get(E1265->V[0], A.node_))))), Truthy(T13) ? T13 : FVal(0.)), 0.)));
		}
		break;
		case 10:
		{
			return FVal(!!Truthy((T14 = o_, IsNil(T14) ? FVal() : (T15 = Get(T14, A.known_), IsNil(T15) ? FVal() : (T16 = GetAt(T15, Get(E1265->V[0], A.track_)), IsNil(T16) ? FVal() : Send(T16, A.includes_, {Get(E1265->V[0], A.node_)}))))));
		}
		break;
		case 11:
		{
			{
				FVal f_ = Do(F_rec, {V(A.fact_), Get(E1265->V[0], A.fact_)});
				if ((!Truthy(f_) || (Is(Get(w_, A.view_), A.guest_) && Is(Get(f_, A.seen_by_), A.server_))))
				{
					return Null;
				}
				return Do(F_factOf, {w_, Get(E1265->V[0], A.fact_), who_});
			}
		}
		[[fallthrough]];
		case 12:
		{
			return Do(F_timesOf, {w_, Get(E1265->V[0], A.event_)});
		}
		break;
		case 13:
		{
			return FVal(!!Truthy(Send((T18 = (T17 = Do(F_rec, {V(A.group_), Get(E1265->V[0], A.group_)}), IsNil(T17) ? FVal() : Get(T17, A.members_)), Truthy(T18) ? T18 : NewArr()), A.includes_, {who_})));
		}
		break;
		case 14:
		{
			return Get(w_, A.day_);
		}
		break;
		case 15:
		{
			return FVal(FMath::FloorToDouble(Num(Get(w_, A.hour_))));
		}
		break;
		case 16:
		{
			return (Truthy(Get(x_, A.rng_)) ? FVal((Lt(Send(x_, A.rng_, {}), Get(E1265->V[0], A.chance_)))) : Null);
		}
		break;
		case 17:
		{
			return (Is(Get(w_, A.view_), A.guest_) ? Null : Send((T19 = Get(w_, A.near_), Truthy(T19) ? T19 : NewArr()), A.includes_, {Get(E1265->V[0], A.place_)}));
		}
		break;
		}
	}
	return Null;
}

/* line 3082 */
static FVal F_fn_374(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Do(F_condText, {k_, P0->V[0]});
}

/* line 3083 */
static FVal F_fn_375(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Do(F_condText, {k_, P0->V[0]});
}

/* line 3084 */
static FVal F_fn_376(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Do(F_condText, {k_, P0->V[0]});
}

/* condText, line 3080 */
FVal F_condText(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E1295 = NewEnv(nullptr, 1);
	const FVal& c_ = C[0];
	E1295->V[0] = C[1];
	if ((!Truthy(c_) || (IsArr(c_) && !Truthy(LenN(c_)))))
	{
		return V(A.always_);
	}
	if (IsArr(c_))
	{
		return Send(Send(c_, A.map_, {Fn(F_fn_374, E1295)}), A.join_, {V(K[213])});
	}
	if (Truthy(Get(c_, A.all_)))
	{
		return (T1 = Send(Send(Get(c_, A.all_), A.map_, {Fn(F_fn_375, E1295)}), A.join_, {V(K[213])}), Truthy(T1) ? T1 : V(A.always_));
	}
	if (Truthy(Get(c_, A.any_)))
	{
		return (Add((Add(V(K[191]), Send(Send(Get(c_, A.any_), A.map_, {Fn(F_fn_376, E1295)}), A.join_, {V(K[1540])}))), V(K[192])));
	}
	if (Truthy(Get(c_, A.not_)))
	{
		FVal q_ = GetAt(P->QUESTIONS_, Get(Get(c_, A.not_), A.ask_));
		return (Truthy((T2 = q_, IsNil(T2) ? FVal() : Get(T2, A.not_))) ? Do(F_sayText, {Get(q_, A.not_), Get(c_, A.not_), q_}) : (Add((Add(V(K[1541]), Do(F_condText, {Get(c_, A.not_), E1295->V[0]}))), V(K[192]))));
	}
	FVal q_ = GetAt(P->QUESTIONS_, Get(c_, A.ask_));
	return (Truthy(q_) ? Do(F_sayText, {Get(q_, A.say_), c_, q_}) : Do(F_words, {Get(c_, A.ask_)}));
}

/* line 3090 */
static FVal F_fn_377(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6;
	const FVal& __ = C[0];
	const FVal& k_ = C[1];
	if (Is(k_, A.cmp_))
	{
		FVal op_ = Do(F_opOf, {P0->V[0]});
		FVal v_ = GetAt(P0->V[0], op_);
		return (T1 = (Add(GetAt(P->OPS_, op_), V(K[6]))), Add(T1, (Truthy(Do(F_isObj, {v_})) ? Do(F_answerText, {v_}) : Do(F_fmt, {(IsNil(v_) ? FVal(1.) : v_)}))));
	}
	if (Is(k_, A.node_))
	{
		return (T5 = (T2 = Do(F_rec, {V(A.track_), Get(P0->V[0], A.track_)}), IsNil(T2) ? FVal() : (T3 = Get(T2, A.nodes_), IsNil(T3) ? FVal() : (T4 = GetAt(T3, Get(P0->V[0], A.node_)), IsNil(T4) ? FVal() : Get(T4, A.title_)))), Truthy(T5) ? T5 : Do(F_words, {(T6 = Get(P0->V[0], A.node_), Truthy(T6) ? T6 : V(K[1477]))}));
	}
	return Do(F_argText, {GetAt(Get(P0->V[1], A.args_), k_), GetAt(P0->V[0], k_)});
}

/* sayText, line 3089 */
FVal F_sayText(const FCall& C)
{
	FEnvPtr E1301 = NewEnv(nullptr, 2);
	const FVal& say_ = C[0];
	E1301->V[0] = C[1];
	E1301->V[1] = C[2];
	return Send(say_, A.replace_, {Rx(40), Fn(F_fn_377, E1301)});
}

/* argText, line 3088 */
FVal F_argText(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& type_ = C[0];
	const FVal& v_ = C[1];
	return (Is(type_, A.role_) ? (T1 = GetAt(P->ROLES_, (Truthy(v_) ? v_ : V(A.me_))), Truthy(T1) ? T1 : Do(F_words, {(Truthy(v_) ? v_ : V(A.me_))})) : (Is(type_, A.place_) ? Do(F_placeName, {v_}) : (Truthy(GetAt(P->KINDS_, type_)) ? (T3 = (T2 = Do(F_rec, {type_, v_}), IsNil(T2) ? FVal() : Get(T2, A.title_)), Truthy(T3) ? T3 : Do(F_words, {(Truthy(v_) ? v_ : V(K[1477]))})) : (Is(type_, A.share_) ? Do(F_pct, {v_}) : (IsType(v_, A.number_) ? Do(F_fmt, {v_}) : Do(F_words, {(IsNil(v_) ? V(K[5]) : v_)}))))));
}

/* answerText, line 3096 */
FVal F_answerText(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& v_ = C[0];
	return Cat({(T2 = (T1 = Do(F_rec, {V(A.attribute_), Get(v_, A.attribute_)}), IsNil(T1) ? FVal() : Send(Get(T1, A.title_), A.toLowerCase_, {})), Truthy(T2) ? T2 : Do(F_words, {Get(v_, A.ask_)})), V(K[1542]), GetAt(P->ROLES_, (T3 = Get(v_, A.of_), Truthy(T3) ? T3 : V(A.me_))), (Truthy(Get(v_, A.plus_)) ? (T4 = ((Gt(Get(v_, A.plus_), 0.)) ? V(K[1543]) : V(K[1544])), Add(T4, Do(F_fmt, {FVal(FMath::Abs(Num(Get(v_, A.plus_))))}))) : V(K[5]))});
}

void Hoist_Rehearsal()
{
	P->syncWorld_ = Fn(F_syncWorld, nullptr);
	P->syncAll_ = Fn(F_syncAll, nullptr);
	P->fileBytes_ = Fn(F_fileBytes, nullptr);
	P->saveFile_ = Fn(F_saveFile, nullptr);
	P->writeTo_ = Fn(F_writeTo, nullptr);
	P->settled_ = Fn(F_settled, nullptr);
	P->saveFileAs_ = Fn(F_saveFileAs, nullptr);
	P->autosave_ = Fn(F_autosave, nullptr);
	P->saveNow_ = Fn(F_saveNow, nullptr);
	P->restoreDraft_ = Fn(F_restoreDraft, nullptr);
	P->setAmount_ = Fn(F_setAmount, nullptr);
	P->fold_ = Fn(F_fold, nullptr);
	P->liveOf_ = Fn(F_liveOf, nullptr);
	P->modsOf_ = Fn(F_modsOf, nullptr);
	P->attrOf_ = Fn(F_attrOf, nullptr);
	P->changeAttr_ = Fn(F_changeAttr, nullptr);
	P->amountOf_ = Fn(F_amountOf, nullptr);
	P->amountText_ = Fn(F_amountText, nullptr);
	P->cannotPlace_ = Fn(F_cannotPlace, nullptr);
	P->findSpot_ = Fn(F_findSpot, nullptr);
	P->giveItem_ = Fn(F_giveItem, nullptr);
	P->takeItem_ = Fn(F_takeItem, nullptr);
	P->judge_ = Fn(F_judge, nullptr);
	P->answer_ = Fn(F_answer, nullptr);
	P->condText_ = Fn(F_condText, nullptr);
	P->sayText_ = Fn(F_sayText, nullptr);
}

#pragma optimize("", off)
void Main_Rehearsal()
{
	{
		P->worldInFile_ = Fn(F_worldInFile, nullptr);
	}
	{
		P->saveTimer_ = FVal(0.);
		P->seenText_ = Null;
		P->draftText_ = Fn(F_draftText, nullptr);
		P->sameRows_ = Fn(F_sameRows, nullptr);
		P->W_ = Obj({{A.who_, Fn(F_who_1, nullptr)}, {A.owner_, Fn(F_owner_1, nullptr)}, {A.role_, Fn(F_role_1, nullptr)}, {A.name_, Fn(F_name_1, nullptr)}});
		P->ctxOf_ = Fn(F_ctxOf, nullptr);
	}
	{
		P->curveAt_ = Fn(F_curveAt, nullptr);
		P->amountIn_ = Fn(F_amountIn, nullptr);
		P->holds_ = Fn(F_holds, nullptr);
	}
	{
		P->bagsOf_ = Fn(F_bagsOf, nullptr);
		P->countItem_ = Fn(F_countItem, nullptr);
		P->sizeOfStack_ = Fn(F_sizeOfStack, nullptr);
		P->rowsOfBag_ = Fn(F_rowsOfBag, nullptr);
		P->bagWeight_ = Fn(F_bagWeight, nullptr);
		P->stackSeq_ = FVal(1000.);
		P->WHY_ = Obj({{A.no_place_, V(K[1529])}, {A.too_heavy_, V(K[1530])}, {A.not_accepted_, V(K[1531])}, {A.missing_, V(K[1532])}, {A.not_known_, V(K[1533])}, {A.too_many_, V(K[1534])}, {A.not_possible_, V(K[1535])}, {A.not_free_, V(K[1536])}, {A.moved_on_, V(K[1537])}});
	}
	{
		P->argText_ = Fn(F_argText, nullptr);
		P->answerText_ = Fn(F_answerText, nullptr);
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
