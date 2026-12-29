// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 4077 */
static FVal F_fn_2543(const FCall& C)
{
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	return Arr({Get(s_, A.id_), Obj({{A.st_, V(A.coming_)}, {A.at_, FVal((5. + (Num(i_) * 6.)))}, {A.bank_, NewObj()}, {A.risk_, NewObj()}, {A.life_, FVal(1.)}})});
}

/* scStart, line 4076 */
FVal F_scStart(const FCall& C)
{
	const FVal& r_ = C[0];
	FVal w_ = Obj({{A.t_, FVal(0.)}, {A.n_, FVal(0.)}, {A.ph_, NewObj()}, {A.bars_, NewArr()}, {A.log_, NewArr()}, {A.end_, Null}, {A.days_, FVal(0.)}, {A.seats_, FromEntries(Send(Get(r_, A.seats_), A.map_, {Fn(F_fn_2543, nullptr)}))}});
	Do(F_scEnter, {w_, r_, Get(r_, A.starts_)});
	return w_;
}

/* scEnter, line 4082 */
FVal F_scEnter(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	const FVal& w_ = C[0];
	const FVal& r_ = C[1];
	const FVal& id_ = C[2];
	FVal p_ = Do(F_phOf, {r_, id_});
	if (!Truthy(p_))
	{
		return FVal();
	}
	Put(Get(w_, A.ph_), id_, Obj({{A.st_, V(A.active_)}, {A.at_, Get(w_, A.t_)}, {A.tr_, FVal(1.)}, {A.round_, (Truthy(Get(p_, A.rounds_)) ? FVal(1.) : FVal())}}));
	if (!Is(Get(p_, A.kind_), A.end_))
	{
		Do(F_scBar, {w_, id_, FVal(1.)});
	}
	if (Is(Get(p_, A.kind_), A.fork_))
	{
		Do(F_scSay, {w_, Cat({V(K[5385]), Get(p_, A.need_), V(K[1423]), FVal(LenN(Do(F_kidsOf, {r_, id_}))), V(K[5386])})});
		for (FIter Q1(Do(F_kidsOf, {r_, id_})); Q1.Next();)
		{
			FVal b_ = Q1.Value;
			{
				Do(F_scEnter, {w_, r_, Get(b_, A.id_)});
			}
		}
		return FVal();
	}
	if (!Is(Get(p_, A.kind_), A.end_))
	{
		if (!Truthy(Get(p_, A.in_)))
		{
			Do(F_scSay, {w_, Cat({Get(p_, A.title_), V(K[5387])})});
		}
		return FVal();
	}
	FVal ok_ = FVal(Is(Get(p_, A.result_), A.success_));
	FVal lost_ = NewArr();
	for (FIter Q2(Get(r_, A.seats_)); Q2.Next();)
	{
		FVal s_ = Q2.Value;
		FVal q_ = GetAt(Get(w_, A.seats_), Get(s_, A.id_));
		if ((Is(Get(q_, A.st_), A.home_) || Is(Get(q_, A.st_), A.gone_)))
		{
			continue;
		}
		if (!Truthy(ok_))
		{
			for (FKeyIter Q3(Get(q_, A.risk_)); Q3.Next();)
			{
				FVal k_ = Q3.Value;
				FVal n_ = (Is(Get(r_, A.loses_), A.all_) ? GetAt(Get(q_, A.risk_), k_) : FVal((Is(Get(r_, A.loses_), A.half_) ? FMath::CeilToDouble((Num(GetAt(Get(q_, A.risk_), k_)) / 2.)) : 0.)));
				if (Truthy(n_))
				{
					Send(lost_, A.push_, {Cat({Get(s_, A.title_), V(K[5388]), (T1 = Do(F_rec, {V(A.item_), k_}), IsNil(T1) ? FVal() : Get(T1, A.title_)), V(K[1470]), n_})});
				}
				(T2 = Get(q_, A.risk_), T3 = k_, T4 = Get(T2, T3), Put(T2, T3, FVal(Num(T4) - Num(n_))));
			}
		}
		for (FKeyIter Q4(Get(q_, A.risk_)); Q4.Next();)
		{
			FVal k_ = Q4.Value;
			{
				Do(F_addTo, {Get(q_, A.bank_), k_, GetAt(Get(q_, A.risk_), k_)});
			}
		}
		Put(q_, A.risk_, NewObj());
		Put(q_, A.st_, (Truthy(ok_) ? V(A.home_) : V(A.lost_)));
	}
	Put(GetAt(Get(w_, A.ph_), id_), A.st_, V(A.done_));
	Put(w_, A.end_, Obj({{A.id_, id_}, {A.ok_, ok_}}));
	Put(w_, A.days_, (Truthy(ok_) ? (T5 = Get(r_, A.days_), Truthy(T5) ? T5 : FVal(0.)) : FVal(0.)));
	Do(F_scSay, {w_, Cat({Get(p_, A.title_), V(K[1513]), (Truthy(ok_) ? (Truthy(Get(r_, A.days_)) ? V(K[5389]) : V(K[5390])) : (Truthy(LenN(lost_)) ? (Add(Send(lost_, A.join_, {V(K[1513])}), V(K[10]))) : V(K[5391])))}), FVal(!Truthy(ok_))});
	return FVal();
}

/* line 4095 */
static FVal F_fn_2544(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return (Is(Get(GetAt(Get(P0->V[0], A.seats_), Get(s_, A.id_)), A.st_), A.aboard_) ? (!Truthy(Get(P0->V[3], A.team_)) ? FVal(true) : Send(Get(P0->V[3], A.team_), A.includes_, {Get(s_, A.id_)})) : FVal(false));
}

/* line 4099 */
static FVal F_fn_2545(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& k_ = C[0];
	return (T1 = GetAt(Get(P1->V[0], A.ph_), Get(k_, A.id_)), IsNil(T1) ? FVal() : Get(T1, A.st_));
}

/* line 4099 */
static FVal F_fn_2546(const FCall& C)
{
	const FVal& s_ = C[0];
	return FVal(Is(s_, A.done_));
}

/* line 4099 */
static FVal F_fn_2547(const FCall& C)
{
	const FVal& s_ = C[0];
	return FVal(Is(s_, A.active_));
}

/* cut, line 4099 */
static FVal F_cut_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	for (FIter Q1(P0->V[0]); Q1.Next();)
	{
		FVal k_ = Q1.Value;
		{
			if (Is(Get(GetAt(Get(P1->V[0], A.ph_), Get(k_, A.id_)), A.st_), A.active_))
			{
				Put(GetAt(Get(P1->V[0], A.ph_), Get(k_, A.id_)), A.st_, V(A.cut_));
				Do(F_scShut, {P1->V[0], Get(k_, A.id_), V(A.cut_)});
				Do(F_scSay, {P1->V[0], Cat({Get(k_, A.title_), V(K[5397])})});
			}
		}
	}
	return FVal();
}

/* line 4101 */
static FVal F_fn_2548(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal(((Same(Get(e_, A.from_), P0->V[1])) && (Same(Get(e_, A.on_), P0->V[2]))));
}

/* line 4101 */
static FVal F_fn_2549(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal(((Same(Get(e_, A.from_), P0->V[1])) && Is(Get(e_, A.on_), A.failed_)));
}

/* scFinish, line 4090 */
FVal F_scFinish(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E5112 = NewEnv(nullptr, 4);
	E5112->V[0] = C[0];
	const FVal& r_ = C[1];
	E5112->V[1] = C[2];
	E5112->V[2] = C[3];
	E5112->V[3] = Do(F_phOf, {r_, E5112->V[1]});
	FVal me_ = GetAt(Get(E5112->V[0], A.ph_), E5112->V[1]);
	if ((!Is((T1 = me_, IsNil(T1) ? FVal() : Get(T1, A.st_)), A.active_) || Truthy(Get(E5112->V[0], A.end_))))
	{
		return FVal();
	}
	if ((Is(E5112->V[2], A.failed_) && (Gt((T2 = Get(E5112->V[3], A.tries_), Truthy(T2) ? T2 : FVal(1.)), Get(me_, A.tr_)))))
	{
		Do(F_scShut, {E5112->V[0], E5112->V[1], V(A.failed_)});
		(StepAt(me_, A.tr_, 1, false));
		Put(me_, A.at_, Get(E5112->V[0], A.t_));
		Do(F_scBar, {E5112->V[0], E5112->V[1], Get(me_, A.tr_)});
		return Do(F_scSay, {E5112->V[0], Cat({Get(E5112->V[3], A.title_), V(K[5392]), Get(me_, A.tr_), V(K[1423]), Get(E5112->V[3], A.tries_), V(K[5393])}), FVal(true)});
	}
	if (((Is(E5112->V[2], A.done_) && Is(Get(E5112->V[3], A.kind_), A.rounds_)) && (Lt(Get(me_, A.round_), Get(E5112->V[3], A.rounds_)))))
	{
		Do(F_scShut, {E5112->V[0], E5112->V[1], V(A.done_)});
		(StepAt(me_, A.round_, 1, false));
		Put(me_, A.at_, Get(E5112->V[0], A.t_));
		Do(F_scBar, {E5112->V[0], E5112->V[1], Get(me_, A.round_)});
		return Do(F_scSay, {E5112->V[0], Cat({V(K[5394]), FVal((Num(Get(me_, A.round_)) - 1.)), V(K[5395]), Get(me_, A.round_), V(K[1423]), Get(E5112->V[3], A.rounds_), V(K[5387])})});
	}
	Put(me_, A.st_, E5112->V[2]);
	Do(F_scShut, {E5112->V[0], E5112->V[1], E5112->V[2]});
	FVal crew_ = Send(Get(r_, A.seats_), A.filter_, {Fn(F_fn_2544, E5112)});
	if (((Is(E5112->V[2], A.done_) && Truthy(Get(E5112->V[3], A.finds_))) && Truthy(LenN(crew_))))
	{
		Do(F_addTo, {Get(GetAt(Get(E5112->V[0], A.seats_), Get(GetAt(crew_, 0.), A.id_)), A.risk_), Get(Get(E5112->V[3], A.finds_), A.item_), Get(Get(E5112->V[3], A.finds_), A.count_)});
	}
	if ((Is(E5112->V[2], A.done_) && Is(Get(E5112->V[3], A.kind_), A.exit_)))
	{
		for (FIter Q1(Get(r_, A.seats_)); Q1.Next();)
		{
			FVal s_ = Q1.Value;
			FVal q_ = GetAt(Get(E5112->V[0], A.seats_), Get(s_, A.id_));
			if (Is(Get(q_, A.st_), A.aboard_))
			{
				for (FKeyIter Q2(Get(q_, A.risk_)); Q2.Next();)
				{
					FVal k_ = Q2.Value;
					{
						Do(F_addTo, {Get(q_, A.bank_), k_, GetAt(Get(q_, A.risk_), k_)});
					}
				}
				Put(q_, A.risk_, NewObj());
				Put(q_, A.st_, V(A.home_));
			}
		}
	}
	Do(F_scSay, {E5112->V[0], Cat({Get(E5112->V[3], A.title_), V(K[458]), Send(GetAt(GetAt(P->ENDS_, E5112->V[2]), 0.), A.toLowerCase_, {}), V(K[10]), (((Is(E5112->V[2], A.done_) && Truthy(Get(E5112->V[3], A.finds_))) && Truthy(LenN(crew_))) ? Cat({V(K[6]), Get(GetAt(crew_, 0.), A.title_), V(K[5396]), (T3 = Do(F_rec, {V(A.item_), Get(Get(E5112->V[3], A.finds_), A.item_)}), IsNil(T3) ? FVal() : Get(T3, A.title_)), V(K[1470]), Get(Get(E5112->V[3], A.finds_), A.count_), V(K[10])}) : V(K[5]))}), FVal(!Is(E5112->V[2], A.done_))});
	if (Truthy(Get(E5112->V[3], A.in_)))
	{
		FEnvPtr E5121 = NewEnv(E5112, 1);
		E5121->V[0] = Do(F_kidsOf, {r_, Get(E5112->V[3], A.in_)});
		FVal st_ = Send(E5121->V[0], A.map_, {Fn(F_fn_2545, E5121)});
		double won_ = LenN(Send(st_, A.filter_, {Fn(F_fn_2546, E5121)}));
		double left_ = LenN(Send(st_, A.filter_, {Fn(F_fn_2547, E5121)}));
		FVal f_ = Do(F_phOf, {r_, Get(E5112->V[3], A.in_)});
		FVal cut_ = Fn(F_cut_2, E5121);
		if ((Ge(won_, Get(f_, A.need_))))
		{
			Call(cut_, {});
			Do(F_scFinish, {E5112->V[0], r_, Get(f_, A.id_), V(A.done_)});
		}
		else
		{
			if ((Lt((won_ + left_), Get(f_, A.need_))))
			{
				Call(cut_, {});
				Do(F_scFinish, {E5112->V[0], r_, Get(f_, A.id_), V(A.failed_)});
			}
		}
		return FVal();
	}
	if ((Is(Get(E5112->V[3], A.kind_), A.fork_) && Is(E5112->V[2], A.expired_)))
	{
		for (FIter Q3(Do(F_kidsOf, {r_, E5112->V[1]})); Q3.Next();)
		{
			FVal k_ = Q3.Value;
			{
				if (Is(Get(GetAt(Get(E5112->V[0], A.ph_), Get(k_, A.id_)), A.st_), A.active_))
				{
					Put(GetAt(Get(E5112->V[0], A.ph_), Get(k_, A.id_)), A.st_, V(A.cut_));
					Do(F_scShut, {E5112->V[0], Get(k_, A.id_), V(A.cut_)});
				}
			}
		}
	}
	FVal e_ = (T4 = Send(Get(r_, A.edges_), A.find_, {Fn(F_fn_2548, E5112)}), Truthy(T4) ? T4 : (Is(E5112->V[2], A.expired_) ? Send(Get(r_, A.edges_), A.find_, {Fn(F_fn_2549, E5112)}) : FVal(false)));
	if (Truthy(e_))
	{
		Do(F_scEnter, {E5112->V[0], r_, Get(e_, A.to_)});
	}
	else
	{
		Put(E5112->V[0], A.end_, Obj({{A.none_, FVal(true)}}));
		Do(F_scSay, {E5112->V[0], V(K[5398]), FVal(true)});
	}
	return FVal();
}

/* line 4108 */
static FVal F_fn_2550(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return FVal(Is(Get(GetAt(Get(P1->V[0], A.seats_), Get(s_, A.id_)), A.st_), A.aboard_));
}

/* line 4108 */
static FVal F_fn_2551(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return Send(Arr({V(A.coming_), V(A.aboard_)}), A.includes_, {Get(GetAt(Get(P1->V[0], A.seats_), Get(s_, A.id_)), A.st_)});
}

/* line 4108 */
static FVal F_fn_2552(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal(((Same(Get(e_, A.from_), Get(P0->V[0], A.id_))) && Is(Get(e_, A.on_), A.expired_)));
}

/* scTick, line 4104 */
FVal F_scTick(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E5135 = NewEnv(nullptr, 1);
	E5135->V[0] = C[0];
	const FVal& r_ = C[1];
	const FVal& dt_ = C[2];
	const FVal& auto_ = C[3];
	Put(E5135->V[0], A.t_, Do(F_tidy, {(Add(Get(E5135->V[0], A.t_), dt_))}));
	for (FIter Q1(Get(r_, A.seats_)); Q1.Next();)
	{
		FVal s_ = Q1.Value;
		FVal q_ = GetAt(Get(E5135->V[0], A.seats_), Get(s_, A.id_));
		if ((Is(Get(q_, A.st_), A.coming_) && (Ge(Get(E5135->V[0], A.t_), Get(q_, A.at_)))))
		{
			Put(q_, A.st_, V(A.aboard_));
			Do(F_scSay, {E5135->V[0], Cat({Get(s_, A.title_), V(K[5399])})});
		}
		if ((Is(Get(q_, A.st_), A.away_) && (Ge(Get(E5135->V[0], A.t_), Get(q_, A.until_)))))
		{
			Put(q_, A.st_, V(A.gone_));
			Do(F_scSay, {E5135->V[0], Cat({Get(s_, A.title_), V(K[5400]), Get(r_, A.grace_), V(K[5401])}), FVal(true)});
		}
	}
	for (FIter Q2(Get(r_, A.phases_)); Q2.Next();)
	{
		FEnvPtr E5140 = NewEnv(E5135, 1);
		E5140->V[0] = Q2.Value;
		FVal me_ = GetAt(Get(E5135->V[0], A.ph_), Get(E5140->V[0], A.id_));
		if ((!Is((T1 = me_, IsNil(T1) ? FVal() : Get(T1, A.st_)), A.active_) || Truthy(Get(E5135->V[0], A.end_))))
		{
			continue;
		}
		double el_ = (Num(Get(E5135->V[0], A.t_)) - Num(Get(me_, A.at_)));
		FVal need_ = (T2 = Get(r_, A.desk_), IsNil(T2) ? FVal() : (T3 = Get(T2, A.takes_), IsNil(T3) ? FVal() : GetAt(T3, Get(E5140->V[0], A.id_))));
		if (Is(Get(E5140->V[0], A.kind_), A.gather_))
		{
			double here_ = LenN(Send(Get(r_, A.seats_), A.filter_, {Fn(F_fn_2550, E5140)}));
			double due_ = LenN(Send(Get(r_, A.seats_), A.filter_, {Fn(F_fn_2551, E5140)}));
			if (((here_ == due_) && (Ge(here_, Get(r_, A.least_)))))
			{
				Do(F_scFinish, {E5135->V[0], r_, Get(E5140->V[0], A.id_), V(A.done_)});
			}
			else
			{
				if ((Ge(el_, Get(E5140->V[0], A.seconds_))))
				{
					if ((Ge(here_, Get(r_, A.least_))))
					{
						Do(F_scSay, {E5135->V[0], Cat({V(K[5402]), FVal(here_), V(K[5403])})});
						Do(F_scFinish, {E5135->V[0], r_, Get(E5140->V[0], A.id_), V(A.done_)});
					}
					else
					{
						FVal e_ = Send(Get(r_, A.edges_), A.find_, {Fn(F_fn_2552, E5140)});
						Put(GetAt(Get(E5135->V[0], A.ph_), Get(E5140->V[0], A.id_)), A.st_, V(A.expired_));
						Do(F_scShut, {E5135->V[0], Get(E5140->V[0], A.id_), V(A.failed_)});
						Do(F_scSay, {E5135->V[0], Cat({V(K[1201]), FVal(here_), V(K[5404]), Get(r_, A.least_), V(K[5405])}), FVal(true)});
						if (Truthy(e_))
						{
							Do(F_scEnter, {E5135->V[0], r_, Get(e_, A.to_)});
						}
						else
						{
							Put(E5135->V[0], A.end_, Obj({{A.none_, FVal(true)}}));
						}
					}
				}
			}
			continue;
		}
		if ((Truthy(Get(E5140->V[0], A.seconds_)) && (Ge(el_, Get(E5140->V[0], A.seconds_)))))
		{
			Do(F_scFinish, {E5135->V[0], r_, Get(E5140->V[0], A.id_), V(A.expired_)});
		}
		else
		{
			if (((Truthy(auto_) && Truthy(need_)) && (Ge(el_, need_))))
			{
				Do(F_scFinish, {E5135->V[0], r_, Get(E5140->V[0], A.id_), V(A.done_)});
			}
		}
	}
	return FVal();
}

/* line 4114 */
static FVal F_fn_2554(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal n_ = ItemAt(Q1, 1);
	return FVal((Gt(n_, 0.)));
}

/* line 4114 */
static FVal F_fn_2555(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal item_ = ItemAt(Q1, 0);
	FVal count_ = ItemAt(Q1, 1);
	return Obj({{A.do_, V(A.item_give_)}, {A.item_, item_}, {A.count_, count_}, {A.of_, Get(P0->V[0], A.who_)}});
}

/* line 4114 */
static FVal F_fn_2553(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5151 = NewEnv(P0, 1);
	E5151->V[0] = C[0];
	return Send(Send(Entries(Get(GetAt(Get(P0->V[0], A.seats_), Get(E5151->V[0], A.id_)), A.bank_)), A.filter_, {Fn(F_fn_2554, E5151)}), A.map_, {Fn(F_fn_2555, E5151)});
}

/* scDo, line 4112 */
FVal F_scDo(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E5149 = NewEnv(nullptr, 1);
	const FVal& id_ = C[0];
	const FVal& r_ = C[1];
	const FVal& fn_ = C[2];
	const FVal& keepGoing_ = C[3];
	FVal u_ = Do(F_scUi, {id_});
	E5149->V[0] = Do(F_clone, {(T1 = Get(u_, A.run_), Truthy(T1) ? T1 : Do(F_scStart, {r_}))});
	Call(fn_, {E5149->V[0]});
	FVal hist_ = (Truthy(keepGoing_) ? Get(u_, A.hist_) : Send(Send(FArrB().Spread(Get(u_, A.hist_)).Add(Get(u_, A.run_)).End(), A.filter_, {W.Boolean_}), A.slice_, {FVal((-60.))}));
	if ((Truthy((T2 = Get(E5149->V[0], A.end_), IsNil(T2) ? FVal() : Get(T2, A.id_))) && !Truthy(Get(Get(E5149->V[0], A.end_), A.paid_))))
	{
		Put(Get(E5149->V[0], A.end_), A.paid_, FVal(true));
		FVal p_ = Do(F_phOf, {r_, Get(Get(E5149->V[0], A.end_), A.id_)});
		FVal list_ = FArrB().Spread(Send(Get(r_, A.seats_), A.flatMap_, {Fn(F_fn_2553, E5149)})).Spread((T3 = Get(p_, A.gives_), Truthy(T3) ? T3 : NewArr())).End();
		if (Truthy(LenN(list_)))
		{
			Do(F_keep, {Do(F_commit, {Cat({Get(r_, A.title_), V(K[458]), Get(p_, A.title_)}), Get(P->S_, A.world_), list_, Obj({{A.who_, Get(GetAt(Get(r_, A.seats_), 0.), A.who_)}}), V(A.scenarios_)})});
		}
	}
	Do(F_setUi, {V(A.scenario_), id_, FObjB().Set(A.run_, E5149->V[0]).Set(A.hist_, hist_).Spread((Truthy(Get(E5149->V[0], A.end_)) ? Obj({{A.play_, FVal(false)}}) : NewObj())).End()});
	return FVal();
}

/* GoalLine, line 4119 */
FVal F_GoalLine(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7;
	const FVal Q1 = C[0];
	FVal p_ = Get(Q1, A.p_);
	FVal ev_ = (T1 = Get(p_, A.event_), Truthy(T1) ? Do(F_rec, {V(A.event_), Get(p_, A.event_)}) : T1);
	FVal items_ = Send(Arr({(T2 = Get(p_, A.quest_), Truthy(T2) ? Do(F_html, {Tpl(1126), P->Ref_, Get(p_, A.quest_)}) : T2), (T3 = Get(p_, A.encounter_), Truthy(T3) ? Do(F_html, {Tpl(1127), P->Ref_, Get(p_, A.encounter_)}) : T3)}), A.filter_, {W.Boolean_});
	return Do(F_html, {Tpl(1128), (T4 = Get(p_, A.event_), Truthy(T4) ? Do(F_html, {Tpl(1129), (T6 = (T5 = ev_, IsNil(T5) ? FVal() : Get(T5, A.title_)), Truthy(T6) ? T6 : Do(F_title, {Get(p_, A.event_)})), (Truthy(Get(p_, A.subject_)) ? Cat({V(K[6]), Do(F_placeName, {Get(p_, A.subject_)})}) : V(K[5])), ((Gt(Get(p_, A.count_), 1.)) ? Do(F_html, {Tpl(1130), Get(p_, A.count_)}) : V(K[5]))}) : T4), items_, (T7 = Get(p_, A.finds_), Truthy(T7) ? Do(F_html, {Tpl(1131), P->RecArt_, Do(F_rec, {V(A.item_), Get(Get(p_, A.finds_), A.item_)}), FVal(17.), Get(Get(p_, A.finds_), A.count_)}) : T7)});
}

/* line 4126 */
static FVal F_fn_2557(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return Do(F_scFinish, {q_, P0->V[1], Get(P0->V[2], A.id_), V(A.done_)});
}

/* line 4126 */
static FVal F_fn_2556(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	Send(e_, A.stopPropagation_, {});
	Do(F_scDo, {P0->V[0], P0->V[1], Fn(F_fn_2557, P0)});
	return FVal();
}

/* line 4126 */
static FVal F_fn_2559(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return Do(F_scFinish, {q_, P0->V[1], Get(P0->V[2], A.id_), V(A.failed_)});
}

/* line 4126 */
static FVal F_fn_2558(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	Send(e_, A.stopPropagation_, {});
	Do(F_scDo, {P0->V[0], P0->V[1], Fn(F_fn_2559, P0)});
	return FVal();
}

/* line 4127 */
static FVal F_fn_2560(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	Send(e_, A.stopPropagation_, {});
	Do(F_setUi, {V(A.scenario_), P0->V[0], Obj({{A.pick_, (Add(V(K[5253]), Get(P0->V[2], A.id_)))}})});
	return FVal();
}

/* line 4127 */
static FVal F_fn_2562(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), P0->V[0])));
}

/* line 4127 */
static FVal F_fn_2561(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5181 = NewEnv(P0, 1);
	E5181->V[0] = C[0];
	FVal s_ = Send(Get(P0->V[1], A.seats_), A.find_, {Fn(F_fn_2562, E5181)});
	return (Truthy(s_) ? Do(F_html, {Tpl(1136), E5181->V[0], Get(s_, A.title_), P->Face_, Get(s_, A.who_), FVal(18.)}) : s_);
}

/* line 4131 */
static FVal F_fn_2563(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return Do(F_html, {Tpl(1145), Get(s_, A.id_), Cat({V(K[5434]), ((Truthy(P0->V[4]) && Is(Get(GetAt(Get(P0->V[4], A.seats_), Get(s_, A.id_)), A.st_), A.coming_)) ? V(K[5435]) : V(K[5]))}), P->Face_, Get(s_, A.who_), FVal(20.)});
}

/* line 4133 */
static FVal F_fn_2564(const FCall& C)
{
	const FVal& __ = C[0];
	const FVal& i_ = C[1];
	return (Add(i_, FVal(1.)));
}

/* line 4133 */
static FVal F_fn_2567(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(Do(F_phOf, {d_, Get(P1->V[2], A.id_)}), A.need_, P0->V[0]);
	return FVal();
}

/* line 4133 */
static FVal F_fn_2566(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_change, {V(A.scenario_), P1->V[0], V(K[5444]), Fn(F_fn_2567, P0)});
}

/* line 4133 */
static FVal F_fn_2565(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5185 = NewEnv(P0, 1);
	E5185->V[0] = C[0];
	return Do(F_html, {Tpl(1150), E5185->V[0], Do(F_cx, {V(A.chip_), ((Same(Get(P0->V[2], A.need_), E5185->V[0])) ? V(A.on_) : FVal(false))}), Fn(F_fn_2566, E5185), E5185->V[0]});
}

/* line 4133 */
static FVal F_fn_2568(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Do(F_html, {Tpl(1151), P->PhaseCard_, Get(k_, A.id_), P0->V[0], P0->V[1], k_, P0->V[3]});
}

/* line 4133 */
static FVal F_fn_2570(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.phases_), Send(T1, A.push_, {Obj({{A.id_, (Add(V(A.branch__), P0->V[0]))}, {A.in_, Get(P1->V[2], A.id_)}, {A.kind_, V(A.work_)}, {A.title_, V(K[5447])}, {A.event_, Do(F_like, {V(A.event_), V(A.delivered_)})}, {A.count_, FVal(1.)}})}));
	return FVal();
}

/* line 4133 */
static FVal F_fn_2569(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5189 = NewEnv(P0, 1);
	E5189->V[0] = FVal(1.);
	while (Truthy(Do(F_phOf, {P0->V[1], (Add(V(A.branch__), E5189->V[0]))})))
	{
		Step(E5189->V[0], 1, false);
	}
	Do(F_change, {V(A.scenario_), P0->V[0], V(K[5446]), Fn(F_fn_2570, E5189)});
	Do(F_setUi, {V(A.scenario_), P0->V[0], Obj({{A.pick_, (Add(V(K[5448]), E5189->V[0]))}})});
	return FVal();
}

/* line 4135 */
static FVal F_fn_2571(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& k_ = C[0];
	return Do(F_html, {Tpl(1155), k_, Cat({V(K[5011]), GetAt(GetAt(P->ENDS_, k_), 1.)}), ((Is(Get(P0->V[2], A.kind_), A.gather_) && Is(k_, A.expired_)) ? V(K[5456]) : GetAt(GetAt(P->ENDS_, k_), 0.)), (Add(V(A.out__), k_))});
}

/* PhaseCard, line 4124 */
FVal F_PhaseCard(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14;
	FEnvPtr E5175 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E5175->V[0] = Get(Q1, A.id_);
	E5175->V[1] = Get(Q1, A.r_);
	E5175->V[2] = Get(Q1, A.p_);
	E5175->V[3] = Get(Q1, A.u_);
	E5175->V[4] = Get(E5175->V[3], A.run_);
	FVal me_ = (T1 = E5175->V[4], IsNil(T1) ? FVal() : GetAt(Get(T1, A.ph_), Get(E5175->V[2], A.id_)));
	FVal live_ = FVal((Is((T2 = me_, IsNil(T2) ? FVal() : Get(T2, A.st_)), A.active_) && !Truthy(Get(E5175->V[4], A.end_))));
	const FVal Q2 = (T4 = GetAt(P->ST_, (T3 = me_, IsNil(T3) ? FVal() : Get(T3, A.st_))), Truthy(T4) ? T4 : Arr({(Truthy(E5175->V[4]) ? V(A.wait_) : V(K[5])), Null}));
	const FVal Q3 = AsList(Q2);
	FVal cls_ = ItemAt(Q3, 0);
	FVal ic_ = ItemAt(Q3, 1);
	FVal el_ = ((Truthy(live_) && Truthy(Get(E5175->V[2], A.seconds_))) ? Do(F_clamp, {FVal(((Num(Get(E5175->V[4], A.t_)) - Num(Get(me_, A.at_))) / Num(Get(E5175->V[2], A.seconds_)))), FVal(0.), FVal(1.)}) : FVal(0.));
	FVal on_ = FVal((Same(Get(E5175->V[3], A.pick_), (Add(V(K[5253]), Get(E5175->V[2], A.id_))))));
	FVal acts_ = (T5 = (Truthy(live_) ? FVal(!Truthy(Send(Arr({V(A.fork_), V(A.gather_), V(A.end_)}), A.includes_, {Get(E5175->V[2], A.kind_)}))) : live_), Truthy(T5) ? Do(F_html, {Tpl(1132), (Add(V(K[5416]), Get(E5175->V[2], A.id_))), (Add(Get(E5175->V[2], A.title_), V(K[5417]))), Fn(F_fn_2556, E5175), Do(F_icon, {V(A.check_), V(A.s_)}), (Add(V(K[5418]), Get(E5175->V[2], A.id_))), (Add(Get(E5175->V[2], A.title_), V(K[5419]))), Fn(F_fn_2558, E5175), Do(F_icon, {V(A.x_), V(A.s_)})}) : T5);
	if (Truthy(Get(E5175->V[2], A.in_)))
	{
		return Do(F_html, {Tpl(1133), Do(F_cx, {V(A.branch_), cls_, (Truthy(on_) ? V(A.on_) : on_)}), Fn(F_fn_2560, E5175), Get(E5175->V[2], A.title_), ((Gt((T6 = me_, IsNil(T6) ? FVal() : Get(T6, A.tr_)), 1.)) ? Do(F_html, {Tpl(1134), Get(me_, A.tr_)}) : FVal(false)), (Truthy(acts_) ? acts_ : (Truthy(ic_) ? Do(F_icon, {ic_, V(A.s_)}) : ic_)), P->GoalLine_, E5175->V[2], (T7 = Get(E5175->V[2], A.team_), Truthy(T7) ? Do(F_html, {Tpl(1135), Send(Get(E5175->V[2], A.team_), A.map_, {Fn(F_fn_2561, E5175)}), ((Gt(Get(E5175->V[2], A.tries_), 1.)) ? Do(F_html, {Tpl(1137), Get(E5175->V[2], A.tries_)}) : FVal(false))}) : T7)});
	}
	FVal ways_ = Do(F_waysOf, {E5175->V[2]});
	FVal kids_ = Do(F_kidsOf, {E5175->V[1], Get(E5175->V[2], A.id_)});
	return Do(F_html, {Tpl(1138), Do(F_cx, {V(A.phase_), Get(E5175->V[2], A.kind_), Get(E5175->V[2], A.result_), cls_}), (T8 = (Truthy(live_) ? Get(E5175->V[2], A.seconds_) : live_), Truthy(T8) ? Do(F_html, {Tpl(1139), Cat({V(K[2095]), FVal((Num(el_) * 100.)), V(K[29])})}) : T8), Do(F_icon, {(Is(Get(E5175->V[2], A.kind_), A.end_) ? (Is(Get(E5175->V[2], A.result_), A.success_) ? V(A.flag_) : V(A.skull_)) : GetAt(GetAt(P->PHASE_, Get(E5175->V[2], A.kind_)), 1.))}), Get(E5175->V[2], A.title_), (T10 = (T9 = me_, IsNil(T9) ? FVal() : Get(T9, A.round_)), Truthy(T10) ? Do(F_html, {Tpl(1140), Get(me_, A.round_), Get(E5175->V[2], A.rounds_)}) : T10), (Truthy(acts_) ? acts_ : (Truthy(ic_) ? Do(F_icon, {ic_, V(A.s_)}) : ic_)), (!Is(Get(E5175->V[2], A.kind_), A.end_) ? Do(F_html, {Tpl(1141), (T11 = Get(E5175->V[2], A.place_), Truthy(T11) ? Do(F_html, {Tpl(1142), Do(F_icon, {V(A.pin_), V(A.s_)}), Do(F_placeName, {Get(E5175->V[2], A.place_)})}) : T11), (T12 = Get(E5175->V[2], A.seconds_), Truthy(T12) ? Do(F_html, {Tpl(1143), Do(F_icon, {V(A.clock_), V(A.s_)}), (Truthy(live_) ? Do(F_fmt, {FVal(JsMax({0., FMath::CeilToDouble((Num(Get(E5175->V[2], A.seconds_)) - (Num(Get(E5175->V[4], A.t_)) - Num(Get(me_, A.at_)))))}))}) : Get(E5175->V[2], A.seconds_))}) : T12)}) : FVal(false)), (Is(Get(E5175->V[2], A.kind_), A.gather_) ? Do(F_html, {Tpl(1144), Send(Get(E5175->V[1], A.seats_), A.map_, {Fn(F_fn_2563, E5175)}), Get(E5175->V[1], A.least_)}) : FVal(false)), (Is(Get(E5175->V[2], A.kind_), A.work_) ? Do(F_html, {Tpl(1146), P->GoalLine_, E5175->V[2]}) : FVal(false)), (Is(Get(E5175->V[2], A.kind_), A.exit_) ? Do(F_html, {Tpl(1147)}) : FVal(false)), (Is(Get(E5175->V[2], A.kind_), A.rounds_) ? Do(F_html, {Tpl(1148), Get(E5175->V[2], A.rounds_), P->Art_, FVal(16.), (T13 = Get(E5175->V[2], A.stake_), Truthy(T13) ? T13 : FVal(0.))}) : FVal(false)), (Is(Get(E5175->V[2], A.kind_), A.fork_) ? Do(F_html, {Tpl(1149), Send(Send(kids_, A.map_, {Fn(F_fn_2564, E5175)}), A.map_, {Fn(F_fn_2565, E5175)}), FVal(LenN(kids_)), Send(kids_, A.map_, {Fn(F_fn_2568, E5175)}), Fn(F_fn_2569, E5175), Do(F_icon, {V(A.plus_), V(A.s_)})}) : FVal(false)), (Is(Get(E5175->V[2], A.kind_), A.end_) ? Do(F_html, {Tpl(1152), (Truthy((T14 = Get(E5175->V[2], A.gives_), IsNil(T14) ? FVal() : FVal(LenN(T14)))) ? Do(F_html, {Tpl(1153), P->RewardChips_, Get(E5175->V[2], A.gives_)}) : Do(F_html, {Tpl(1154), (Is(Get(E5175->V[2], A.result_), A.success_) ? V(K[5450]) : GetAt(Obj({{A.all_, V(K[5451])}, {A.half_, V(K[5452])}, {A.none_, V(K[5450])}}), Get(E5175->V[1], A.loses_)))}))}) : FVal(false)), Send(ways_, A.map_, {Fn(F_fn_2571, E5175)})});
}

/* line 4139 */
static FVal F_fn_2572(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_seatDo, {P1->V[0], P1->V[1], P0->V[1], P0->V[0]});
}

/* b, line 4139 */
static FVal F_b_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5193 = NewEnv(P0, 2);
	E5193->V[0] = C[0];
	const FVal& i_ = C[1];
	const FVal& t_ = C[2];
	E5193->V[1] = C[3];
	return Do(F_html, {Tpl(1156), E5193->V[0], (Add((Add(E5193->V[0], V(K[192]))), E5193->V[1])), t_, t_, Fn(F_fn_2572, E5193), Do(F_icon, {i_, V(A.s_)})});
}

/* line 4140 */
static FVal F_fn_2574(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Do(F_setUi, {V(A.scenario_), P1->V[0], Obj({{A.pick_, (Add(V(K[4320]), Get(P0->V[0], A.id_)))}})});
}

/* line 4140 */
static FVal F_fn_2573(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E5195 = NewEnv(P0, 1);
	E5195->V[0] = C[0];
	FVal q_ = (T1 = P0->V[3], IsNil(T1) ? FVal() : GetAt(Get(T1, A.seats_), Get(E5195->V[0], A.id_)));
	FVal live_ = (Truthy(P0->V[3]) ? FVal(!Truthy(Get(P0->V[3], A.end_))) : P0->V[3]);
	return Do(F_html, {Tpl(1158), Get(E5195->V[0], A.id_), Do(F_cx, {V(A.seatcard_), (T2 = q_, IsNil(T2) ? FVal() : Get(T2, A.st_)), ((Same(Get(P0->V[2], A.pick_), (Add(V(K[4320]), Get(E5195->V[0], A.id_))))) ? V(A.on_) : FVal(false))}), Fn(F_fn_2574, E5195), P->Face_, Get(E5195->V[0], A.who_), FVal(32.), Get(E5195->V[0], A.title_), Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(E5195->V[0], A.who_)}), (Truthy(q_) ? Cat({V(K[1346]), GetAt(P->SEAT_, Get(q_, A.st_))}) : V(K[5])), (Truthy(live_) ? Do(F_html, {Tpl(1159), (Is(Get(q_, A.st_), A.aboard_) ? Arr({Call(P0->V[4], {V(A.fall_), V(A.skull_), V(A.Falls_), Get(E5195->V[0], A.id_)}), Call(P0->V[4], {V(A.drop_), V(A.link_), V(K[5467]), Get(E5195->V[0], A.id_)}), (T3 = Get(P0->V[1], A.early_), Truthy(T3) ? Call(P0->V[4], {V(A.home_), V(A.home_), V(K[5468]), Get(E5195->V[0], A.id_)}) : T3)}) : FVal(false)), (Is(Get(q_, A.st_), A.fallen_) ? Call(P0->V[4], {V(A.rescue_), V(A.heart_), V(K[5469]), Get(E5195->V[0], A.id_)}) : FVal(false)), (Is(Get(q_, A.st_), A.away_) ? Call(P0->V[4], {V(A.back_), V(A.link_), V(K[5470]), Get(E5195->V[0], A.id_)}) : FVal(false))}) : live_), P->Pile_, (T4 = q_, IsNil(T4) ? FVal() : Get(T4, A.bank_)), P->Pile_, (T5 = q_, IsNil(T5) ? FVal() : Get(T5, A.risk_))});
}

/* Crew, line 4138 */
FVal F_Crew(const FCall& C)
{
	FEnvPtr E5192 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E5192->V[0] = Get(Q1, A.id_);
	E5192->V[1] = Get(Q1, A.r_);
	E5192->V[2] = Get(Q1, A.u_);
	E5192->V[3] = Get(E5192->V[2], A.run_);
	E5192->V[4] = Fn(F_b_1, E5192);
	return Do(F_html, {Tpl(1157), Send(Get(E5192->V[1], A.seats_), A.map_, {Fn(F_fn_2573, E5192)})});
}

/* up, line 4143 */
static FVal F_up_21(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {V(A.scenario_), P0->V[0], l_, f_, (Truthy(m_) ? (Add(P0->V[0], m_)) : m_)});
}

/* line 4144 */
static FVal F_fn_2576(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	return Do(F_scTick, {q_, P1->V[1], FVal((Num(P0->V[0]) * 6.)), FVal(true)});
}

/* line 4144 */
static FVal F_fn_2575(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5199 = NewEnv(P0, 1);
	E5199->V[0] = C[0];
	return Do(F_scDo, {P0->V[0], P0->V[1], Fn(F_fn_2576, E5199), FVal(true)});
}

/* line 4145 */
static FVal F_fn_2577(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal(!Truthy(Get(p_, A.in_)));
}

/* line 4145 */
static FVal F_fn_2578(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return Obj({{A.id_, Get(p_, A.id_)}, {A.x_, Get(p_, A.x_)}, {A.y_, Get(p_, A.y_)}, {A.w_, FVal((Is(Get(p_, A.kind_), A.fork_) ? 240. : (Is(Get(p_, A.kind_), A.end_) ? 190. : 176.)))}, {A.sel_, FVal((Same(Get(P0->V[2], A.pick_), (Add(V(K[5253]), Get(p_, A.id_))))))}, {A.tone_, (Is(Get(p_, A.result_), A.success_) ? V(K[1837]) : (Is(Get(p_, A.result_), A.failure_) ? V(K[4034]) : V(K[1671])))}, {A.el_, Do(F_html, {Tpl(1160), P->PhaseCard_, P0->V[0], P0->V[1], p_, P0->V[2]})}});
}

/* line 4146 */
static FVal F_fn_2580(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FVal(((Same(Get(x_, A.from_), Get(P0->V[0], A.from_))) && Is(Get(x_, A.on_), A.expired_)));
}

/* line 4146 */
static FVal F_fn_2579(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E5203 = NewEnv(P0, 1);
	E5203->V[0] = C[0];
	FVal a_ = (T1 = P0->V[3], IsNil(T1) ? FVal() : GetAt(Get(T1, A.ph_), Get(E5203->V[0], A.from_)));
	FVal went_ = (T3 = (T2 = (Truthy(a_) ? FVal((Same(Get(a_, A.st_), Get(E5203->V[0], A.on_)))) : a_), Truthy(T2) ? GetAt(Get(P0->V[3], A.ph_), Get(E5203->V[0], A.to_)) : T2), Truthy(T3) ? T3 : (T5 = ((Is((T4 = a_, IsNil(T4) ? FVal() : Get(T4, A.st_)), A.expired_) && Is(Get(E5203->V[0], A.on_), A.failed_)) ? GetAt(Get(P0->V[3], A.ph_), Get(E5203->V[0], A.to_)) : FVal(false)), Truthy(T5) ? FVal(!Truthy(Send(Get(P0->V[1], A.edges_), A.some_, {Fn(F_fn_2580, E5203)}))) : T5));
	return Obj({{A.id_, Get(E5203->V[0], A.id_)}, {A.a_, Get(E5203->V[0], A.from_)}, {A.b_, Get(E5203->V[0], A.to_)}, {A.ap_, (Add(V(A.out__), Get(E5203->V[0], A.on_)))}, {A.bp_, V(A.in_)}, {A.tone_, (Truthy(went_) ? V(K[4306]) : (Add(GetAt(GetAt(P->ENDS_, Get(E5203->V[0], A.on_)), 1.), (Truthy(P0->V[3]) ? V(K[5471]) : V(A.aa_)))))}, {A.cls_, (Truthy(went_) ? V(A.live_) : V(K[5]))}, {A.sel_, FVal((Same(Get(P0->V[2], A.pick_), (Add(V(K[4325]), Get(E5203->V[0], A.id_))))))}});
}

/* fresh, line 4147 */
static FVal F_fresh_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& kind_ = C[0];
	const FVal& x_ = C[1];
	const FVal& y_ = C[2];
	double n_ = 1.;
	while (Truthy(Do(F_phOf, {P0->V[1], (Add((Add(kind_, V(A.__))), FVal(n_)))})))
	{
		(n_++);
	}
	return FObjB().Set(A.id_, (Add((Add(kind_, V(A.__))), FVal(n_)))).Set(A.kind_, kind_).Set(A.title_, (Is(kind_, A.end_) ? V(K[5472]) : GetAt(GetAt(P->PHASE_, kind_), 0.))).Set(A.x_, FVal((JsRound((Num(x_) / 8.)) * 8.))).Set(A.y_, FVal((JsRound((Num(y_) / 8.)) * 8.))).Spread(GetAt(Obj({{A.gather_, Obj({{A.seconds_, FVal(45.)}})}, {A.work_, Obj({{A.event_, Do(F_like, {V(A.event_), V(A.delivered_)})}, {A.count_, FVal(1.)}, {A.seconds_, FVal(120.)}})}, {A.fork_, Obj({{A.need_, FVal(1.)}, {A.seconds_, FVal(240.)}})}, {A.rounds_, Obj({{A.rounds_, FVal(3.)}, {A.stake_, FVal(10.)}, {A.closes_, FVal(20.)}})}, {A.exit_, Obj({{A.seconds_, FVal(60.)}})}, {A.end_, Obj({{A.result_, V(A.success_)}, {A.gives_, NewArr()}})}}), kind_)).End();
}

/* line 4148 */
static FVal F_fn_2581(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& d_ = C[0];
	Send(Get(d_, A.phases_), A.push_, {P0->V[3]});
	if (Is(P0->V[0], A.fork_))
	{
		(T1 = Get(d_, A.phases_), Send(T1, A.push_, {Obj({{A.id_, (Add(Get(P0->V[3], A.id_), V(A._a_)))}, {A.in_, Get(P0->V[3], A.id_)}, {A.kind_, V(A.work_)}, {A.title_, V(K[5474])}, {A.event_, Do(F_like, {V(A.event_), V(A.delivered_)})}, {A.count_, FVal(1.)}}), Obj({{A.id_, (Add(Get(P0->V[3], A.id_), V(A._b_)))}, {A.in_, Get(P0->V[3], A.id_)}, {A.kind_, V(A.work_)}, {A.title_, V(K[5475])}, {A.event_, Do(F_like, {V(A.event_), V(A.sighting_)})}, {A.count_, FVal(1.)}})}));
	}
	if (Truthy(P0->V[1]))
	{
		Call(P1->V[7], {d_, P0->V[1], Get(P0->V[3], A.id_), P0->V[2]});
	}
	return FVal();
}

/* add, line 4148 */
static FVal F_add_26(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5206 = NewEnv(P0, 4);
	E5206->V[0] = C[0];
	const FVal& x_ = C[1];
	const FVal& y_ = C[2];
	E5206->V[1] = C[3];
	E5206->V[2] = C[4];
	E5206->V[3] = Call(P0->V[5], {E5206->V[0], x_, y_});
	Call(P0->V[4], {V(K[5473]), Fn(F_fn_2581, E5206)});
	Do(F_setUi, {V(A.scenario_), P0->V[0], Obj({{A.pick_, (Add(V(K[5253]), Get(E5206->V[3], A.id_)))}})});
	return FVal();
}

/* line 4149 */
static FVal F_fn_2582(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal(((Same(Get(e_, A.from_), P0->V[0])) && (Same(Get(e_, A.on_), P0->V[1]))));
}

/* line 4149 */
static FVal F_fn_2583(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((Same(Get(e_, A.id_), (Add(V(A.way__), P0->V[0])))));
}

/* link, line 4149 */
static FVal F_link_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5208 = NewEnv(P0, 2);
	const FVal& d_ = C[0];
	E5208->V[0] = C[1];
	const FVal& to_ = C[2];
	E5208->V[1] = C[3];
	FVal old_ = Send(Get(d_, A.edges_), A.find_, {Fn(F_fn_2582, E5208)});
	if (Truthy(old_))
	{
		Put(old_, A.to_, to_);
	}
	else
	{
		FEnvPtr E5210 = NewEnv(E5208, 1);
		E5210->V[0] = FVal(1.);
		while (Truthy(Send(Get(d_, A.edges_), A.some_, {Fn(F_fn_2583, E5210)})))
		{
			Step(E5210->V[0], 1, false);
		}
		Send(Get(d_, A.edges_), A.push_, {Obj({{A.id_, (Add(V(A.way__), E5210->V[0]))}, {A.from_, E5208->V[0]}, {A.to_, to_}, {A.on_, E5208->V[1]}})});
	}
	return FVal();
}

/* act, line 4150 */
static FVal F_act_170(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[6], {P0->V[0], P1->V[0], P1->V[1], P1->V[2], P1->V[3]});
}

/* line 4150 */
static FVal F_fn_2584(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5213 = NewEnv(P0, 1);
	const FVal Q1 = AsList(C[0]);
	E5213->V[0] = ItemAt(Q1, 0);
	const FVal Q2 = AsList(ItemAt(Q1, 1));
	FVal t_ = ItemAt(Q2, 0);
	FVal i_ = ItemAt(Q2, 1);
	return Obj({{A.label_, t_}, {A.icon_, i_}, {A.act_, Fn(F_act_170, E5213)}});
}

/* kindsMenu, line 4150 */
static FVal F_kindsMenu_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5212 = NewEnv(P0, 4);
	E5212->V[0] = C[0];
	E5212->V[1] = C[1];
	E5212->V[2] = C[2];
	E5212->V[3] = C[3];
	return Send(Entries(P->PHASE_), A.map_, {Fn(F_fn_2584, E5212)});
}

/* line 4151 */
static FVal F_fn_2586(const FCall& C)
{
	const FVal& k_ = C[0];
	return Get(k_, A.id_);
}

/* line 4151 */
static FVal F_fn_2587(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal(!Truthy(Send(P0->V[0], A.includes_, {Get(p_, A.id_)})));
}

/* line 4151 */
static FVal F_fn_2588(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((!Truthy(Send(P0->V[0], A.includes_, {Get(e_, A.from_)})) && !Truthy(Send(P0->V[0], A.includes_, {Get(e_, A.to_)}))));
}

/* line 4151 */
static FVal F_fn_2585(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E5216 = NewEnv(P0, 1);
	const FVal& d_ = C[0];
	E5216->V[0] = FArrB().Add(P0->V[0]).Spread(Send(Do(F_kidsOf, {d_, P0->V[0]}), A.map_, {Fn(F_fn_2586, E5216)})).End();
	Put(d_, A.phases_, Send(Get(d_, A.phases_), A.filter_, {Fn(F_fn_2587, E5216)}));
	Put(d_, A.edges_, Send(Get(d_, A.edges_), A.filter_, {Fn(F_fn_2588, E5216)}));
	if ((Same(Get(d_, A.starts_), P0->V[0])))
	{
		Put(d_, A.starts_, (T1 = GetAt(Get(d_, A.phases_), FVal(0.)), IsNil(T1) ? FVal() : Get(T1, A.id_)));
	}
	return FVal();
}

/* removeP, line 4151 */
static FVal F_removeP_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5215 = NewEnv(P0, 1);
	E5215->V[0] = C[0];
	Call(P0->V[4], {V(K[5476]), Fn(F_fn_2585, E5215)});
	Do(F_setUi, {V(A.scenario_), P0->V[0], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 4152 */
static FVal F_fn_2589(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal(!Truthy(Get(p_, A.in_)));
}

/* line 4152 */
static FVal F_fn_2590(const FCall& C)
{
	const FVal& p_ = C[0];
	return Get(p_, A.x_);
}

/* line 4152 */
static FVal F_fn_2591(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal(!Truthy(Get(p_, A.in_)));
}

/* line 4152 */
static FVal F_fn_2592(const FCall& C)
{
	const FVal& p_ = C[0];
	return Get(p_, A.y_);
}

/* act, line 4152 */
static FVal F_act_171(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_menu, {Get(e_, A.currentTarget_), Call(P0->V[8], {FVal((JsMaxOf(FArrB().Spread(Send(Send(Get(P0->V[1], A.phases_), A.filter_, {Fn(F_fn_2589, P0)}), A.map_, {Fn(F_fn_2590, P0)})).List()) + 20.)), FVal((JsMaxOf(FArrB().Spread(Send(Send(Get(P0->V[1], A.phases_), A.filter_, {Fn(F_fn_2591, P0)}), A.map_, {Fn(F_fn_2592, P0)})).List()) + 160.))})});
}

/* act, line 4153 */
static FVal F_act_172(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.scenario_), P0->V[0], Obj({{A.play_, FVal(!Truthy(Get(P0->V[2], A.play_)))}})});
}

/* act, line 4153 */
static FVal F_act_173(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.scenario_), P0->V[0], Obj({{A.run_, GetAt(Get(P0->V[2], A.hist_), (LenN(Get(P0->V[2], A.hist_)) - 1.))}, {A.hist_, Send(Get(P0->V[2], A.hist_), A.slice_, {FVal(0.), FVal((-1.))})}, {A.play_, FVal(false)}})});
}

/* act, line 4153 */
static FVal F_act_174(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.scenario_), P0->V[0], Obj({{A.run_, Do(F_scStart, {P0->V[1]})}, {A.hist_, NewArr()}, {A.play_, FVal(false)}})});
}

/* act, line 4153 */
static FVal F_act_175(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.scenario_), P0->V[0], Obj({{A.run_, Null}, {A.hist_, NewArr()}, {A.play_, FVal(false)}})});
}

/* act, line 4153 */
static FVal F_act_176(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.scenario_), P0->V[0], Obj({{A.run_, Do(F_scStart, {P0->V[1]})}, {A.hist_, NewArr()}, {A.play_, FVal(true)}})});
}

/* line 4154 */
static FVal F_fn_2593(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return Do(F_setUi, {V(A.scenario_), P0->V[0], Obj({{A.pick_, (Truthy(GetAt(l_, 0.)) ? (Add(V(K[5253]), GetAt(l_, 0.))) : Null)}})});
}

/* line 4154 */
static FVal F_fn_2595(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	for (FIter Q1(P0->V[0]); Q1.Next();)
	{
		FVal m_ = Q1.Value;
		{
			AssignAll({Do(F_phOf, {d_, Get(m_, A.id_)}), Obj({{A.x_, Get(m_, A.x_)}, {A.y_, Get(m_, A.y_)}})});
		}
	}
	return FVal();
}

/* line 4154 */
static FVal F_fn_2594(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5231 = NewEnv(P0, 1);
	E5231->V[0] = C[0];
	return Call(P0->V[4], {V(K[5490]), Fn(F_fn_2595, E5231), V(A.mv_)});
}

/* line 4154 */
static FVal F_fn_2596(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return Do(F_setUi, {V(A.scenario_), P0->V[0], Obj({{A.pick_, (Add(V(K[4325]), e_))}})});
}

/* line 4155 */
static FVal F_fn_2598(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	return Call(P1->V[7], {d_, P0->V[0], P0->V[1], P0->V[2]});
}

/* line 4155 */
static FVal F_fn_2597(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	FEnvPtr E5235 = NewEnv(P0, 3);
	E5235->V[0] = C[0];
	const FVal& port_ = C[1];
	E5235->V[1] = C[2];
	const FVal& pt_ = C[3];
	const FVal& scr_ = C[4];
	E5235->V[2] = Send(port_, A.slice_, {FVal(4.)});
	if (Truthy(E5235->V[1]))
	{
		Call(P0->V[4], {V(K[5491]), Fn(F_fn_2598, E5235)});
	}
	else
	{
		Do(F_menu, {Obj({{A.x_, Get(scr_, A.x_)}, {A.y_, Get(scr_, A.y_)}}), Call(P0->V[8], {(T2 = (T1 = pt_, IsNil(T1) ? FVal() : Get(T1, A.x_)), IsNil(T2) ? (Add(Get(Do(F_phOf, {P0->V[1], E5235->V[0]}), A.x_), FVal(260.))) : T2), (T4 = (T3 = pt_, IsNil(T3) ? FVal() : Get(T3, A.y_)), IsNil(T4) ? Get(Do(F_phOf, {P0->V[1], E5235->V[0]}), A.y_) : T4), E5235->V[0], E5235->V[2]})});
	}
	return FVal();
}

/* line 4155 */
static FVal F_fn_2600(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.starts_, P0->V[0]);
	return FVal();
}

/* act, line 4155 */
static FVal F_act_177(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {V(K[5351]), Fn(F_fn_2600, P0)});
}

/* act, line 4155 */
static FVal F_act_178(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[9], {P0->V[0]});
}

/* line 4155 */
static FVal F_fn_2599(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5237 = NewEnv(P0, 1);
	const FVal& pt_ = C[0];
	E5237->V[0] = C[1];
	const FVal& scr_ = C[2];
	return Do(F_menu, {Obj({{A.x_, Get(scr_, A.x_)}, {A.y_, Get(scr_, A.y_)}}), (Truthy(E5237->V[0]) ? Arr({Obj({{A.label_, V(K[5492])}, {A.icon_, V(A.start_)}, {A.act_, Fn(F_act_177, E5237)}}), Obj({{A.label_, V(A.Remove_)}, {A.icon_, V(A.trash_)}, {A.danger_, FVal(true)}, {A.act_, Fn(F_act_178, E5237)}})}) : Call(P0->V[8], {Get(pt_, A.x_), Get(pt_, A.y_)}))});
}

/* line 4156 */
static FVal F_fn_2603(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((!Same(Get(q_, A.id_), P0->V[0])));
}

/* line 4156 */
static FVal F_fn_2602(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.edges_, Send(Get(d_, A.edges_), A.filter_, {Fn(F_fn_2603, P0)}));
	return FVal();
}

/* line 4156 */
static FVal F_fn_2601(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	if ((Is(Get(e_, A.key_), A.Delete_) || Is(Get(e_, A.key_), A.Backspace_)))
	{
		FEnvPtr E5242 = NewEnv(P0, 1);
		Send(e_, A.preventDefault_, {});
		Send(e_, A.stopPropagation_, {});
		const FVal Q1 = Send((T1 = Get(P0->V[2], A.pick_), Truthy(T1) ? T1 : V(K[5])), A.split_, {V(K[31])});
		const FVal Q2 = AsList(Q1);
		FVal k_ = ItemAt(Q2, 0);
		E5242->V[0] = ItemAt(Q2, 1);
		if (Is(k_, A.p_))
		{
			Call(P0->V[9], {E5242->V[0]});
		}
		if (Is(k_, A.e_))
		{
			Call(P0->V[4], {V(K[5493]), Fn(F_fn_2602, E5242)});
			Do(F_setUi, {V(A.scenario_), P0->V[0], Obj({{A.pick_, Null}})});
		}
	}
	return FVal();
}

/* ScStage, line 4142 */
FVal F_ScStage(const FCall& C)
{
	FVal T1, T2, T3;
	FEnvPtr E5197 = NewEnv(nullptr, 10);
	const FVal Q1 = C[0];
	E5197->V[0] = Get(Q1, A.id_);
	E5197->V[1] = Get(Q1, A.r_);
	E5197->V[2] = Do(F_scUi, {E5197->V[0]});
	E5197->V[3] = Get(E5197->V[2], A.run_);
	E5197->V[4] = Fn(F_up_21, E5197);
	Do(F_useTicker, {(T1 = Get(E5197->V[2], A.play_), Truthy(T1) ? FVal(!Truthy((T2 = E5197->V[3], IsNil(T2) ? FVal() : Get(T2, A.end_)))) : T1), Fn(F_fn_2575, E5197)});
	FVal nodes_ = Send(Send(Get(E5197->V[1], A.phases_), A.filter_, {Fn(F_fn_2577, E5197)}), A.map_, {Fn(F_fn_2578, E5197)});
	FVal wires_ = Send(Get(E5197->V[1], A.edges_), A.map_, {Fn(F_fn_2579, E5197)});
	E5197->V[5] = Fn(F_fresh_2, E5197);
	E5197->V[6] = Fn(F_add_26, E5197);
	E5197->V[7] = Fn(F_link_2, E5197);
	E5197->V[8] = Fn(F_kindsMenu_1, E5197);
	E5197->V[9] = Fn(F_removeP_1, E5197);
	return Do(F_html, {Tpl(1161), P->Board_, (Add(V(K[5480]), E5197->V[0])), E5197->V[0], nodes_, wires_, FVal(false), FVal(0.55), Obj({{A.top_, FVal(54.)}, {A.side_, FVal(26.)}, {A.bottom_, FVal(20.)}}), Do(F_btn, {Obj({{A.icon_, V(A.plus_)}, {A.label_, V(A.Phase_)}, {A.id_, V(A.addPhase_)}, {A.act_, Fn(F_act_171, E5197)}})}), Do(F_html, {Tpl(1162), (Truthy(E5197->V[3]) ? Do(F_html, {Tpl(1163), Do(F_btn, {Obj({{A.icon_, (Truthy(Get(E5197->V[2], A.play_)) ? V(A.pause_) : V(A.play_))}, {A.kind_, V(K[5484])}, {A.id_, V(A.playRun_)}, {A.tip_, V(K[5485])}, {A.on_, FVal(false)}, {A.disabled_, FVal(!!Truthy(Get(E5197->V[3], A.end_)))}, {A.act_, Fn(F_act_172, E5197)}})}), Send(Do(F_clock, {Get(E5197->V[3], A.t_)}), A.replace_, {Rx(75), V(K[5486])}), Do(F_btn, {Obj({{A.icon_, V(A.back_)}, {A.kind_, V(K[2303])}, {A.id_, V(A.stepBack_)}, {A.tip_, V(K[5487])}, {A.disabled_, FVal(!Truthy(LenN(Get(E5197->V[2], A.hist_))))}, {A.act_, Fn(F_act_173, E5197)}})}), Do(F_btn, {Obj({{A.icon_, V(A.refresh_)}, {A.kind_, V(K[2303])}, {A.id_, V(A.restartRun_)}, {A.tip_, V(K[5488])}, {A.act_, Fn(F_act_174, E5197)}})}), Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(K[2303])}, {A.id_, V(A.stopRun_)}, {A.tip_, V(K[5489])}, {A.act_, Fn(F_act_175, E5197)}})}), (T3 = GetAt(Get(E5197->V[3], A.log_), FVal(0.)), IsNil(T3) ? FVal() : Get(T3, A.t_))}) : Do(F_btn, {Obj({{A.icon_, V(A.play_)}, {A.label_, V(K[5045])}, {A.kind_, V(K[5484])}, {A.id_, V(A.runIt_)}, {A.act_, Fn(F_act_176, E5197)}})}))}), Fn(F_fn_2593, E5197), Fn(F_fn_2594, E5197), Fn(F_fn_2596, E5197), Fn(F_fn_2597, E5197), Fn(F_fn_2599, E5197), Fn(F_fn_2601, E5197), P->Crew_, E5197->V[0], E5197->V[1], E5197->V[2]});
}

/* act, line 4160 */
static FVal F_act_179(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.scenario_), P0->V[0], Obj({{A.run_, Do(F_scStart, {P0->V[1]})}, {A.hist_, NewArr()}, {A.play_, FVal(true)}})});
}

/* line 4161 */
static FVal F_fn_2605(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& b_ = C[0];
	return FVal((Same(Get(b_, A.ph_), Get(P0->V[0], A.id_))));
}

/* line 4161 */
static FVal F_fn_2604(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5248 = NewEnv(P0, 1);
	E5248->V[0] = C[0];
	return Send(Get(P0->V[2], A.bars_), A.some_, {Fn(F_fn_2605, E5248)});
}

/* line 4162 */
static FVal F_fn_2606(const FCall& C)
{
	const FVal& v_ = C[0];
	return (Add(Do(F_fmt, {v_}), (Truthy(v_) ? V(K[5]) : V(K[1431]))));
}

/* line 4162 */
static FVal F_fn_2608(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& b_ = C[0];
	return FVal((Same(Get(b_, A.ph_), Get(P1->V[0], A.id_))));
}

/* line 4162 */
static FVal F_fn_2609(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	FVal T1;
	const FVal& b_ = C[0];
	return Do(F_html, {Tpl(1167), Get(b_, A.k_), Do(F_cx, {V(A.bar_), (Is(Get(b_, A.st_), A.cut_) ? V(A.ghosted_) : FVal(false))}), Obj({{A.left_, Call(P0->V[0], {Get(b_, A.a_)})}, {A.width_, Call(P0->V[1], {Get(b_, A.a_), (T1 = Get(b_, A.b_), IsNil(T1) ? Get(P2->V[2], A.t_) : T1)})}, {K[237], GetAt(P2->V[3], Get(b_, A.st_))}}), (Is(Get(b_, A.st_), A.cut_) ? V(K[5501]) : ((Gt(Get(b_, A.tr_), 1.)) ? (Add((Truthy(Get(P1->V[0], A.rounds_)) ? V(K[5502]) : V(K[5503])), Get(b_, A.tr_))) : V(K[5])))});
}

/* items, line 4162 */
static FVal F_items_14(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5252 = NewEnv(P0, 2);
	E5252->V[0] = C[0];
	E5252->V[1] = C[1];
	return Send(Send(Get(P1->V[2], A.bars_), A.filter_, {Fn(F_fn_2608, E5252)}), A.map_, {Fn(F_fn_2609, E5252)});
}

/* line 4162 */
static FVal F_fn_2607(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5251 = NewEnv(P0, 1);
	E5251->V[0] = C[0];
	return Obj({{A.id_, Get(E5251->V[0], A.id_)}, {A.h_, FVal(25.)}, {A.label_, Do(F_html, {Tpl(1166), (Truthy(Get(E5251->V[0], A.in_)) ? V(K[5499]) : V(K[5500])), Get(E5251->V[0], A.title_)})}, {A.items_, Fn(F_items_14, E5251)}});
}

/* line 4162 */
static FVal F_fn_2611(const FCall& C)
{
	const FVal& q_ = C[0];
	return Do(F_scSay, {q_, V(K[5506])});
}

/* line 4162 */
static FVal F_fn_2610(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_scDo, {P0->V[0], P0->V[1], Fn(F_fn_2611, P0)});
}

/* line 4162 */
static FVal F_fn_2612(const FCall& C)
{
	FVal T1;
	const FVal& l_ = C[0];
	return Do(F_html, {Tpl(1169), Get(l_, A.k_), Do(F_cx, {V(A.qh_), (T1 = Get(l_, A.bad_), Truthy(T1) ? V(A.bad_) : T1)}), Send(Do(F_clock, {Get(l_, A.at_)}), A.replace_, {Rx(75), V(K[5486])}), Get(l_, A.t_)});
}

/* ScRunTab, line 4159 */
FVal F_ScRunTab(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E5246 = NewEnv(nullptr, 4);
	const FVal Q1 = C[0];
	E5246->V[0] = Get(Q1, A.id_);
	E5246->V[1] = Get(Q1, A.r_);
	FVal u_ = Do(F_scUi, {E5246->V[0]});
	E5246->V[2] = Get(u_, A.run_);
	if (!Truthy(E5246->V[2]))
	{
		return Do(F_html, {Tpl(1164), Do(F_btn, {Obj({{A.icon_, V(A.play_)}, {A.label_, V(K[5045])}, {A.kind_, V(A.live_)}, {A.act_, Fn(F_act_179, E5246)}})})});
	}
	FVal seen_ = Send(Get(E5246->V[1], A.phases_), A.filter_, {Fn(F_fn_2604, E5246)});
	E5246->V[3] = Obj({{A.done_, V(K[1837])}, {A.failed_, V(K[1839])}, {A.expired_, V(K[1841])}, {A.cut_, V(K[5495])}, {A.active_, V(K[4306])}});
	return Do(F_html, {Tpl(1165), P->Timeline_, FVal(JsMax({60., (FMath::CeilToDouble((Num(Get(E5246->V[2], A.t_)) / 30.)) * 30.)})), Get(E5246->V[2], A.t_), Fn(F_fn_2606, E5246), FVal(150.), Send(seen_, A.map_, {Fn(F_fn_2607, E5246)}), (T2 = (T1 = Get(E5246->V[2], A.end_), IsNil(T1) ? FVal() : Get(T1, A.id_)), Truthy(T2) ? Do(F_html, {Tpl(1168), Fn(F_fn_2610, E5246), Do(F_icon, {V(A.refresh_)})}) : T2), Send(Get(E5246->V[2], A.log_), A.map_, {Fn(F_fn_2612, E5246)})});
}

/* line 4166 */
static FVal F_fn_2613(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal(Is(Get(p_, A.kind_), A.fork_));
}

/* line 4166 */
static FVal F_fn_2614(const FCall& C)
{
	const FVal& k_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.id_, Get(k_, A.id_)}, {A.ev_, ((Lt(i_, 3.)) ? GetAt(Arr({FVal(41.), Null, FVal(47.)}), i_) : (Add(FVal(44.), i_)))}, {A.rep_, ((Lt(i_, 3.)) ? GetAt(Arr({FVal(43.), Null, FVal(52.)}), i_) : (Add(FVal(48.), i_)))}, {A.old_, ((Gt(Get(k_, A.tries_), 1.)) ? FVal(44.) : Null)}, {A.twice_, ((Same(i_, FVal(0.))) ? FVal(45.) : Null)}, {A.late_, ((Same(i_, FVal(1.))) ? FVal(48.) : Null)}});
}

/* line 4166 */
static FVal F_fn_2616(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), Get(P0->V[0], A.id_))));
}

/* line 4166 */
static FVal F_fn_2615(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E5261 = NewEnv(P0, 1);
	E5261->V[0] = C[0];
	return (T1 = Send(Get(P0->V[3], A.rows_), A.find_, {Fn(F_fn_2616, E5261)}), Truthy(T1) ? T1 : Obj({{A.id_, Get(E5261->V[0], A.id_)}, {A.ev_, Null}, {A.rep_, Null}}));
}

/* line 4166 */
static FVal F_fn_2617(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((!IsNull(Get(q_, A.ev_)) && (Le(Get(q_, A.ev_), Get(P0->V[3], A.close_)))));
}

/* line 4166 */
static FVal F_fn_2618(const FCall& C)
{
	const FVal& a_ = C[0];
	const FVal& b_ = C[1];
	return FVal((Num(Get(a_, A.ev_)) - Num(Get(b_, A.ev_))));
}

/* line 4166 */
static FVal F_fn_2619(const FCall& C)
{
	const FVal& q_ = C[0];
	return Get(q_, A.rep_);
}

/* line 4167 */
static FVal F_fn_2620(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), P0->V[0])));
}

/* line 4167 */
static FVal F_fn_2621(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	return ((Same(Get(q_, A.id_), P1->V[0])) ? FObjB().Spread(q_).SetAt(P1->V[1], P0->V[0]).Spread((((Is(P1->V[1], A.ev_) && !IsNull(Get(q_, A.rep_))) && (Lt(Get(q_, A.rep_), P0->V[0]))) ? Obj({{A.rep_, P0->V[0]}}) : (Is(P1->V[1], A.rep_) ? Obj({{A.rep_, FVal(JsMax({Num(P0->V[0]), Num(Get(q_, A.ev_))}))}}) : NewObj()))).End() : q_);
}

/* move, line 4167 */
static FVal F_move_27(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5268 = NewEnv(P0, 1);
	const FVal& m_ = C[0];
	E5268->V[0] = Do(F_clamp, {FVal(JsRound(Num((Add(P0->V[2], FVal((Num(Get(m_, A.dx_)) / Num(P0->V[3])))))))), P1->V[7], P1->V[8]});
	Do(F_setUi, {V(A.deadline_), P1->V[0], Obj({{A.rows_, Send(P1->V[4], A.map_, {Fn(F_fn_2621, E5268)})}})});
	return FVal();
}

/* move, line 4167 */
static FVal F_move_26(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5266 = NewEnv(P0, 4);
	const FVal& e_ = C[0];
	E5266->V[0] = C[1];
	E5266->V[1] = C[2];
	Send(e_, A.stopPropagation_, {});
	FVal lane_ = Send(Send(Get(e_, A.currentTarget_), A.closest_, {V(K[5508])}), A.getBoundingClientRect_, {});
	E5266->V[2] = GetAt(Send(P0->V[4], A.find_, {Fn(F_fn_2620, E5266)}), E5266->V[1]);
	E5266->V[3] = FVal(((Num(Get(lane_, A.width_)) - 18.) / (Num(P0->V[8]) - Num(P0->V[7]))));
	Do(F_drag, {e_, Obj({{A.cursor_, V(K[243])}, {A.move_, Fn(F_move_27, E5266)}})});
	return FVal();
}

/* line 4168 */
static FVal F_fn_2622(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.deadline_), P0->V[0], Obj({{A.close_, FVal(FMath::FloorToDouble(Num(v_)))}})});
}

/* line 4168 */
static FVal F_fn_2623(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_fmt, {v_});
}

/* line 4168 */
static FVal F_fn_2625(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Call(P1->V[9], {e_, Get(P0->V[0], A.id_), V(A.ev_)});
}

/* line 4168 */
static FVal F_fn_2626(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Call(P1->V[9], {e_, Get(P0->V[0], A.id_), V(A.rep_)});
}

/* items, line 4168 */
static FVal F_items_15(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	const FVal& at_ = C[0];
	return Do(F_html, {Tpl(1172), Obj({{A.left_, Call(at_, {(Add(Get(P1->V[3], A.close_), FVal(0.5)))})}}), (T1 = Get(P0->V[0], A.old_), Truthy(T1) ? Do(F_html, {Tpl(1173), Obj({{A.left_, Call(at_, {Get(P0->V[0], A.old_)})}}), Get(P0->V[0], A.old_)}) : T1), (T2 = Get(P0->V[0], A.late_), Truthy(T2) ? Do(F_html, {Tpl(1174), Obj({{A.left_, Call(at_, {Get(P0->V[0], A.late_)})}}), Get(P0->V[0], A.late_)}) : T2), (T3 = Get(P0->V[0], A.twice_), Truthy(T3) ? Do(F_html, {Tpl(1175), Obj({{A.left_, Call(at_, {Get(P0->V[0], A.twice_)})}}), Get(P0->V[0], A.ev_)}) : T3), (!IsNull(Get(P0->V[0], A.ev_)) ? Do(F_html, {Tpl(1176), Obj({{A.left_, Call(at_, {Get(P0->V[0], A.ev_)})}, {A.width_, Cat({V(K[395]), FVal(((Num(Get(P0->V[0], A.rep_)) - Num(Get(P0->V[0], A.ev_))) / (Num(P1->V[8]) - Num(P1->V[7])))), V(K[194])})}}), Do(F_cx, {V(K[5528]), ((Gt(Get(P0->V[0], A.ev_), Get(P1->V[3], A.close_))) ? V(A.late_) : FVal(false))}), Obj({{A.left_, Call(at_, {Get(P0->V[0], A.ev_)})}}), Fn(F_fn_2625, P0), Get(P0->V[0], A.ev_), Obj({{A.left_, Call(at_, {Get(P0->V[0], A.rep_)})}}), Fn(F_fn_2626, P0), Get(P0->V[0], A.rep_)}) : FVal(false))});
}

/* line 4168 */
static FVal F_fn_2624(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5272 = NewEnv(P0, 1);
	E5272->V[0] = C[0];
	FVal k_ = Do(F_phOf, {P0->V[1], Get(E5272->V[0], A.id_)});
	FVal win_ = Send(P0->V[6], A.includes_, {E5272->V[0]});
	return Obj({{A.id_, Get(E5272->V[0], A.id_)}, {A.h_, FVal(44.)}, {A.label_, Do(F_html, {Tpl(1171), Get(k_, A.title_), ((Truthy(win_) && Truthy(P0->V[5])) ? V(A.ok_) : V(A.dim_)), ((Truthy(win_) && Truthy(P0->V[5])) ? V(A.counts_) : (!IsNull(Get(E5272->V[0], A.ev_)) ? V(K[5517]) : V(K[5501])))})}, {A.items_, Fn(F_items_15, E5272)}});
}

/* line 4168 */
static FVal F_fn_2627(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return Get(Do(F_phOf, {P0->V[1], Get(q_, A.id_)}), A.title_);
}

/* line 4168 */
static FVal F_fn_2628(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.deadline_), P0->V[0], Obj({{A.rows_, P0->V[2]}, {A.close_, FVal(47.)}})});
}

/* DeadlineTab, line 4165 */
FVal F_DeadlineTab(const FCall& C)
{
	FEnvPtr E5258 = NewEnv(nullptr, 10);
	const FVal Q1 = C[0];
	E5258->V[0] = Get(Q1, A.id_);
	E5258->V[1] = Get(Q1, A.r_);
	FVal f_ = Send(Get(E5258->V[1], A.phases_), A.find_, {Fn(F_fn_2613, E5258)});
	FVal kids_ = Do(F_kidsOf, {E5258->V[1], Get(f_, A.id_)});
	E5258->V[2] = Send(kids_, A.map_, {Fn(F_fn_2614, E5258)});
	E5258->V[3] = Do(F_uiOf, {V(A.deadline_), E5258->V[0], Obj({{A.rows_, E5258->V[2]}, {A.close_, FVal(47.)}})});
	E5258->V[4] = Send(kids_, A.map_, {Fn(F_fn_2615, E5258)});
	FVal good_ = Send(E5258->V[4], A.filter_, {Fn(F_fn_2617, E5258)});
	E5258->V[5] = FVal((Ge(LenN(good_), Get(f_, A.need_))));
	E5258->V[6] = Send(Send(FArrB().Spread(good_).End(), A.sort_, {Fn(F_fn_2618, E5258)}), A.slice_, {FVal(0.), Get(f_, A.need_)});
	FVal at__ = (Truthy(E5258->V[5]) ? FVal(JsMaxOf(FArrB().Spread(Send(E5258->V[6], A.map_, {Fn(F_fn_2619, E5258)})).List())) : Null);
	E5258->V[7] = FVal(38.);
	E5258->V[8] = FVal(56.);
	E5258->V[9] = Fn(F_move_26, E5258);
	return Do(F_html, {Tpl(1170), P->Timeline_, E5258->V[7], E5258->V[8], FVal(1.), FVal(130.), (Add(Get(E5258->V[3], A.close_), FVal(0.5))), Fn(F_fn_2622, E5258), Fn(F_fn_2623, E5258), Send(E5258->V[4], A.map_, {Fn(F_fn_2624, E5258)}), Do(F_cx, {V(A.verdict_), (Truthy(E5258->V[5]) ? V(A.yes_) : V(A.no_))}), Do(F_icon, {(Truthy(E5258->V[5]) ? V(A.check_) : V(A.x_)), V(A.l_)}), (Truthy(E5258->V[5]) ? Cat({V(K[5529]), at__}) : V(K[1838])), (Truthy(E5258->V[5]) ? Cat({Send(Send(E5258->V[6], A.map_, {Fn(F_fn_2627, E5258)}), A.join_, {V(K[215])}), V(K[1346]), Get(f_, A.need_), V(K[1423]), FVal(LenN(kids_))}) : Cat({FVal(LenN(good_)), V(K[5530]), Get(f_, A.need_), V(K[5531])})), Fn(F_fn_2628, E5258), Do(F_icon, {V(A.undo_)})});
}

/* line 4172 */
static FVal F_fn_2629(const FCall& C)
{
	const FVal& p_ = C[0];
	return Get(p_, A.finds_);
}

/* line 4172 */
static FVal F_fn_2630(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& s_ = C[0];
	return (T1 = Do(F_pile, {Get(GetAt(Get(P0->V[2], A.seats_), Get(s_, A.id_)), A.bank_)}), Add(T1, Do(F_pile, {Get(GetAt(Get(P0->V[2], A.seats_), Get(s_, A.id_)), A.risk_)})));
}

/* line 4173 */
static FVal F_fn_2631(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	return FObjB().Spread(s_).Set(A.bank_, (Truthy(P0->V[4]) ? Get(GetAt(Get(P0->V[2], A.seats_), Get(s_, A.id_)), A.bank_) : ((Same(i_, FVal(0.))) ? FObjB().SetAt(P0->V[3], FVal(3.)).End() : NewObj()))).Set(A.risk_, (Truthy(P0->V[4]) ? Get(GetAt(Get(P0->V[2], A.seats_), Get(s_, A.id_)), A.risk_) : ((Same(i_, FVal(1.))) ? FObjB().SetAt(P0->V[3], FVal(3.)).End() : NewObj()))).Set(A.tool_, FVal((Same(i_, FVal(1.))))).End();
}

/* line 4174 */
static FVal F_fn_2632(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), Get(P0->V[1], A.who_))));
}

/* line 4174 */
static FVal F_fn_2633(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return ((Is(Get(P0->V[1], A.kind_), A.phase_) || (Is(Get(P0->V[1], A.kind_), A.world_) && !Truthy(Get(P0->V[1], A.give_)))) ? s_ : FObjB().Spread(s_).Set(A.risk_, NewObj()).Set(A.lost_, Get(s_, A.risk_)).Set(A.tool_, FVal(false)).Set(A.back_, Get(s_, A.tool_)).End());
}

/* line 4174 */
static FVal F_fn_2634(const FCall& C)
{
	const FVal& s_ = C[0];
	return Do(F_pile, {Get(s_, A.lost_)});
}

/* line 4175 */
static FVal F_fn_2635(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& s_ = C[0];
	return Do(F_html, {Tpl(1178), Get(s_, A.id_), P->Face_, Get(s_, A.who_), FVal(24.), Get(s_, A.title_), P->Pile_, Get(s_, A.bank_), P->Pile_, (Truthy(Do(F_pile, {Get(s_, A.lost_)})) ? V(K[5537]) : V(A.risk_)), (Truthy(Do(F_pile, {Get(s_, A.lost_)})) ? V(A.Lost_) : V(K[5538])), (Truthy(Do(F_pile, {Get(s_, A.lost_)})) ? Get(s_, A.lost_) : Get(s_, A.risk_)), (T2 = (T1 = Get(s_, A.tool_), Truthy(T1) ? T1 : Get(s_, A.back_)), Truthy(T2) ? Do(F_html, {Tpl(1179), Do(F_cx, {V(A.pit_), (T3 = Get(s_, A.back_), Truthy(T3) ? V(A.faded_) : T3)}), (Truthy(Get(s_, A.back_)) ? V(K[5540]) : V(K[5541])), P->Art_, FVal(20.)}) : T2)});
}

/* Col, line 4175 */
static FVal F_Col_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = C[0];
	FVal t_ = Get(Q1, A.t_);
	FVal sub_ = Get(Q1, A.sub_);
	FVal l_ = Get(Q1, A.l_);
	FVal dead_ = Get(Q1, A.dead_);
	return Do(F_html, {Tpl(1177), Do(F_cx, {V(K[5533]), (Truthy(dead_) ? V(A.dead_) : dead_)}), t_, sub_, Send(l_, A.map_, {Fn(F_fn_2635, P0)})});
}

/* line 4176 */
static FVal F_fn_2636(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.saves_), P0->V[0], Obj({{A.kind_, v_}})});
}

/* line 4176 */
static FVal F_fn_2637(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.saves_), P0->V[0], Obj({{A.give_, v_}})});
}

/* line 4176 */
static FVal F_fn_2638(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setUi, {V(A.saves_), P0->V[0], Obj({{A.who_, v_}})});
}

/* line 4176 */
static FVal F_fn_2639(const FCall& C)
{
	const FVal& s_ = C[0];
	return Arr({Get(s_, A.id_), Get(s_, A.title_)});
}

/* line 4176 */
static FVal F_fn_2640(const FCall& C)
{
	const FVal& s_ = C[0];
	return Do(F_pile, {Get(s_, A.bank_)});
}

/* line 4176 */
static FVal F_fn_2641(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal i_ = ItemAt(Q1, 0);
	FVal t_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(1183), t_, (Is(i_, A.x_) ? V(A.dim_) : V(A.ok_)), Do(F_icon, {i_, V(A.s_)}), t_});
}

/* SavesTab, line 4171 */
FVal F_SavesTab(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E5278 = NewEnv(nullptr, 5);
	const FVal Q1 = C[0];
	E5278->V[0] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	E5278->V[1] = Do(F_uiOf, {V(A.saves_), E5278->V[0], Obj({{A.kind_, V(A.world_)}, {A.give_, FVal(true)}, {A.who_, (T2 = (T1 = GetAt(Get(r_, A.seats_), 1.), IsNil(T1) ? GetAt(Get(r_, A.seats_), 0.) : T1), IsNil(T2) ? FVal() : Get(T2, A.id_))}})});
	E5278->V[2] = Get(Do(F_scUi, {E5278->V[0]}), A.run_);
	E5278->V[3] = (T4 = (T3 = Send(Get(r_, A.phases_), A.find_, {Fn(F_fn_2629, E5278)}), IsNil(T3) ? FVal() : Get(Get(T3, A.finds_), A.item_)), Truthy(T4) ? T4 : Do(F_like, {V(A.item_), V(A.blue_pearl_)}));
	E5278->V[4] = (Truthy(E5278->V[2]) ? Send(Get(r_, A.seats_), A.some_, {Fn(F_fn_2630, E5278)}) : E5278->V[2]);
	FVal seats_ = Send(Get(r_, A.seats_), A.map_, {Fn(F_fn_2631, E5278)});
	FVal list_ = (Is(Get(E5278->V[1], A.kind_), A.person_) ? Send(seats_, A.filter_, {Fn(F_fn_2632, E5278)}) : seats_);
	FVal copy_ = Send(list_, A.map_, {Fn(F_fn_2633, E5278)});
	FVal lost_ = Do(F_sum, {Send(copy_, A.map_, {Fn(F_fn_2634, E5278)})});
	FVal Col_ = Fn(F_Col_1, E5278);
	return Do(F_html, {Tpl(1180), P->Seg_, Get(E5278->V[1], A.kind_), Fn(F_fn_2636, E5278), Arr({Arr({V(A.phase_), V(A.Checkpoint_)}), Arr({V(A.world_), V(K[5548])}), Arr({V(A.person_), V(K[5549])})}), (Is(Get(E5278->V[1], A.kind_), A.world_) ? Do(F_html, {Tpl(1181), P->Seg_, Get(E5278->V[1], A.give_), Fn(F_fn_2637, E5278), Arr({Arr({FVal(true), V(K[5550])}), Arr({FVal(false), V(K[5551])})})}) : FVal(false)), (Is(Get(E5278->V[1], A.kind_), A.person_) ? Do(F_html, {Tpl(1182), P->Seg_, Get(E5278->V[1], A.who_), Fn(F_fn_2638, E5278), Send(Get(r_, A.seats_), A.map_, {Fn(F_fn_2639, E5278)})}) : FVal(false)), Col_, seats_, Do(F_icon, {V(A.arrow_)}), Col_, GetAt(Obj({{A.phase_, V(K[5552])}, {A.world_, V(K[5553])}, {A.person_, V(K[5554])}}), Get(E5278->V[1], A.kind_)), (Is(Get(E5278->V[1], A.kind_), A.world_) ? (Truthy(Get(E5278->V[1], A.give_)) ? V(K[5555]) : V(K[5556])) : (Is(Get(E5278->V[1], A.kind_), A.phase_) ? V(K[5557]) : V(K[5558]))), copy_, (Truthy(lost_) ? Cat({lost_, V(K[5559]), Do(F_sum, {Send(seats_, A.map_, {Fn(F_fn_2640, E5278)})}), V(K[5560])}) : V(K[5561])), Send((Is(Get(E5278->V[1], A.kind_), A.phase_) ? Arr({Arr({V(A.check_), V(K[5562])}), Arr({V(A.check_), V(K[5563])}), Arr({V(A.x_), V(K[5564])})}) : (Is(Get(E5278->V[1], A.kind_), A.world_) ? (Truthy(Get(E5278->V[1], A.give_)) ? Arr({Arr({V(A.check_), V(K[5565])}), Arr({V(A.check_), V(K[5566])}), Arr({V(A.x_), V(K[5567])})}) : Arr({Arr({V(A.check_), V(K[5568])}), Arr({V(A.x_), V(K[5569])})})) : Arr({Arr({V(A.check_), V(K[5570])}), Arr({V(A.check_), V(K[5571])}), Arr({V(A.x_), V(K[5572])})}))), A.map_, {Fn(F_fn_2641, E5278)})});
}

/* line 4180 */
static FVal F_fn_2642(const FCall& C)
{
	const FVal& q_ = C[0];
	return FVal(Is(Get(q_, A.kind_), A.rounds_));
}

/* fresh, line 4180 */
static FVal F_fresh_3(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Obj({{A.t_, V(A.open_)}, {A.stakes_, Arr({Obj({{A.id_, FVal(1.)}, {A.who_, FVal(0.)}, {A.a_, FVal(4.)}, {A.b_, FVal(9.)}}), Obj({{A.id_, FVal(2.)}, {A.who_, FVal(1.)}, {A.a_, FVal(7.)}, {A.b_, FVal(14.)}}), Obj({{A.id_, FVal(3.)}, {A.who_, FVal(1.)}, {A.a_, FVal(15.)}, {A.b_, P0->V[1]}})})}, {A.paid_, NewObj()}, {A.log_, Null}});
}

/* stOf, line 4181 */
static FVal F_stOf_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return (Is(GetAt(Get(P0->V[4], A.paid_), Get(s_, A.id_)), A.back_) ? V(A.refunded_) : (Is(GetAt(Get(P0->V[4], A.paid_), Get(s_, A.id_)), A.done_) ? V(A.settled_) : ((Ge(Get(s_, A.b_), P0->V[1])) ? V(A.refund_due_) : V(A.held_))));
}

/* line 4181 */
static FVal F_fn_2643(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal(Is(GetAt(Get(P0->V[4], A.paid_), Get(s_, A.id_)), A.done_));
}

/* line 4182 */
static FVal F_fn_2644(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal(Is(Call(P0->V[5], {s_}), A.held_));
}

/* line 4182 */
static FVal F_fn_2645(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal(Is(Call(P0->V[5], {s_}), A.refund_due_));
}

/* line 4183 */
static FVal F_fn_2646(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	return ((Same(Get(q_, A.id_), Get(P1->V[0], A.id_))) ? FObjB().Spread(q_).Set(A.b_, P0->V[0]).End() : q_);
}

/* move, line 4183 */
static FVal F_move_28(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E5302 = NewEnv(P0, 1);
	const FVal& m_ = C[0];
	if (!Is(Get(P1->V[4], A.t_), A.open_))
	{
		return FVal();
	}
	E5302->V[0] = Do(F_clamp, {FVal(JsRound(Num((Add(P0->V[2], FVal((Num(Get(m_, A.dx_)) / Num(P0->V[1])))))))), (Add(Get(P0->V[0], A.a_), FVal(1.))), P1->V[9]});
	Do(F_setUi, {V(A.stakes_), P1->V[0], Obj({{A.stakes_, Send(Get(P1->V[4], A.stakes_), A.map_, {Fn(F_fn_2646, E5302)})}})});
	return FVal();
}

/* slide, line 4183 */
static FVal F_slide_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5301 = NewEnv(P0, 3);
	const FVal& e_ = C[0];
	E5301->V[0] = C[1];
	Send(e_, A.stopPropagation_, {});
	FVal lane_ = Send(Send(Get(e_, A.currentTarget_), A.closest_, {V(K[5508])}), A.getBoundingClientRect_, {});
	E5301->V[1] = FVal(((Num(Get(lane_, A.width_)) - 18.) / Num(P0->V[9])));
	E5301->V[2] = Get(E5301->V[0], A.b_);
	Do(F_drag, {e_, Obj({{A.cursor_, V(K[243])}, {A.move_, Fn(F_move_28, E5301)}})});
	return FVal();
}

/* line 4184 */
static FVal F_fn_2647(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return FVal((Same(Call(P1->V[5], {s_}), P0->V[0])));
}

/* line 4184 */
static FVal F_fn_2648(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return Arr({Get(s_, A.id_), ((Is(P0->V[0], A.held_) && Is(Get(P0->V[1], A.t_), A.settled_)) ? V(A.done_) : V(A.back_))});
}

/* payAll, line 4184 */
static FVal F_payAll_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5304 = NewEnv(P0, 2);
	E5304->V[0] = C[0];
	E5304->V[1] = C[1];
	const FVal& log_ = C[2];
	return Do(F_setUi, {V(A.stakes_), P0->V[0], FObjB().Spread(E5304->V[1]).Set(A.log_, log_).Set(A.paid_, FObjB().Spread(Get(P0->V[4], A.paid_)).Spread(FromEntries(Send(Send(Get(P0->V[4], A.stakes_), A.filter_, {Fn(F_fn_2647, E5304)}), A.map_, {Fn(F_fn_2648, E5304)}))).End()).End()});
}

/* line 4185 */
static FVal F_fn_2649(const FCall& C)
{
	const FVal& v_ = C[0];
	return Do(F_fmt, {v_});
}

/* line 4185 */
static FVal F_fn_2651(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	return Call(P1->V[10], {e_, P0->V[0]});
}

/* items, line 4185 */
static FVal F_items_16(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& at_ = C[0];
	const FVal& wide_ = C[1];
	return Do(F_html, {Tpl(1186), Obj({{A.left_, Call(at_, {P1->V[1]})}}), Obj({{A.left_, Call(at_, {Get(P0->V[0], A.a_)})}, {A.width_, Call(wide_, {Get(P0->V[0], A.a_), Get(P0->V[0], A.b_)})}, {K[237], GetAt(GetAt(P1->V[8], P0->V[1]), 1.)}}), Cat({V(K[5589]), Get(P0->V[0], A.a_), V(K[5590]), Get(P0->V[0], A.b_), V(K[5591])}), Fn(F_fn_2651, P0), GetAt(GetAt(P1->V[8], P0->V[1]), 0.)});
}

/* line 4185 */
static FVal F_fn_2650(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5308 = NewEnv(P0, 2);
	E5308->V[0] = C[0];
	E5308->V[1] = Call(P0->V[5], {E5308->V[0]});
	return Obj({{A.id_, (Add(V(A.s_), Get(E5308->V[0], A.id_)))}, {A.h_, FVal(34.)}, {A.label_, Do(F_html, {Tpl(1185), P->Face_, Get(GetAt(P0->V[3], Get(E5308->V[0], A.who_)), A.who_), FVal(20.), Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(GetAt(P0->V[3], Get(E5308->V[0], A.who_)), A.who_)}), P0->V[2]})}, {A.items_, Fn(F_items_16, E5308)}});
}

/* line 4185 */
static FVal F_fn_2652(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& i_ = C[0];
	return Do(F_html, {Tpl(1187), i_, Cat({V(K[5593]), FVal((Truthy(i_) ? 3. : 1.)), V(K[5594])}), P->Face_, Get(GetAt(P0->V[3], i_), A.who_), FVal(28.), GetAt(P0->V[6], i_)});
}

/* line 4185 */
static FVal F_fn_2653(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[11], {V(A.refund_due_), NewObj(), Cat({P0->V[2], V(K[5598])})});
}

/* line 4185 */
static FVal F_fn_2655(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[11], {V(A.held_), Obj({{A.t_, V(A.settled_)}, {A.win_, P0->V[1]}}), Cat({Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(P0->V[0], A.who_)}), V(K[1359]), P1->V[7], V(K[10])})});
}

/* line 4185 */
static FVal F_fn_2654(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5313 = NewEnv(P0, 2);
	E5313->V[0] = C[0];
	E5313->V[1] = C[1];
	return Do(F_html, {Tpl(1190), E5313->V[1], (Add(V(K[5600]), E5313->V[1])), FVal((!Is(Get(P0->V[4], A.t_), A.open_) || !Truthy(P0->V[7]))), Fn(F_fn_2655, E5313), Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(E5313->V[0], A.who_)})});
}

/* line 4185 */
static FVal F_fn_2656(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[11], {V(A.held_), Obj({{A.t_, V(A.void_)}}), V(K[5601])});
}

/* line 4185 */
static FVal F_fn_2657(const FCall& C)
{
	FEnv* const P0 = C.Env;
	(Del(Get(Get(P->S_, A.ui_), A.st_), (Add(V(K[5602]), P0->V[0]))));
	Do(F_redrawAll, {});
	return FVal();
}

/* StakesTab, line 4179 */
FVal F_StakesTab(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9;
	FEnvPtr E5293 = NewEnv(nullptr, 12);
	const FVal Q1 = C[0];
	E5293->V[0] = Get(Q1, A.id_);
	FVal r_ = Get(Q1, A.r_);
	FVal p_ = Send(Get(r_, A.phases_), A.find_, {Fn(F_fn_2642, E5293)});
	E5293->V[1] = (T1 = Get(p_, A.closes_), Truthy(T1) ? T1 : FVal(20.));
	E5293->V[2] = (T2 = Get(p_, A.stake_), Truthy(T2) ? T2 : FVal(10.));
	E5293->V[3] = Send(Get(r_, A.seats_), A.slice_, {FVal(0.), FVal(2.)});
	FVal fresh_ = Fn(F_fresh_3, E5293);
	E5293->V[4] = Do(F_uiOf, {V(A.stakes_), E5293->V[0], Call(fresh_, {})});
	E5293->V[5] = Fn(F_stOf_1, E5293);
	E5293->V[6] = Arr({FVal(100.), FVal(100.)});
	for (FIter Q2(Get(E5293->V[4], A.stakes_)); Q2.Next();)
	{
		FVal s_ = Q2.Value;
		{
			if (!Is(Call(E5293->V[5], {s_}), A.refunded_))
			{
				(T3 = E5293->V[6], T4 = Get(s_, A.who_), T5 = Get(T3, T4), Put(T3, T4, FVal(Num(T5) - Num(E5293->V[2]))));
			}
		}
	}
	if (!IsUndef(Get(E5293->V[4], A.win_)))
	{
		(T6 = E5293->V[6], T7 = Get(E5293->V[4], A.win_), T8 = Get(T6, T7), Put(T6, T7, Add(T8, FVal((Num(E5293->V[2]) * LenN(Send(Get(E5293->V[4], A.stakes_), A.filter_, {Fn(F_fn_2643, E5293)})))))));
	}
	E5293->V[7] = FVal((Num(E5293->V[2]) * LenN(Send(Get(E5293->V[4], A.stakes_), A.filter_, {Fn(F_fn_2644, E5293)}))));
	double due_ = (Num(E5293->V[2]) * LenN(Send(Get(E5293->V[4], A.stakes_), A.filter_, {Fn(F_fn_2645, E5293)})));
	E5293->V[8] = Obj({{A.held_, Arr({V(K[5575]), V(K[389])})}, {A.refund_due_, Arr({V(K[5576]), V(K[1841])})}, {A.refunded_, Arr({V(K[5577]), V(K[5495])})}, {A.settled_, Arr({V(A.Settled_), V(K[1837])})}});
	E5293->V[9] = (Add(E5293->V[1], FVal(10.)));
	E5293->V[10] = Fn(F_slide_1, E5293);
	E5293->V[11] = Fn(F_payAll_1, E5293);
	return Do(F_html, {Tpl(1184), P->Timeline_, E5293->V[9], FVal(140.), E5293->V[1], Fn(F_fn_2649, E5293), Send(Get(E5293->V[4], A.stakes_), A.map_, {Fn(F_fn_2650, E5293)}), Send(Arr({FVal(0.), FVal(1.)}), A.map_, {Fn(F_fn_2652, E5293)}), P->Art_, FVal(28.), E5293->V[7], (Truthy(due_) ? Do(F_html, {Tpl(1188), FVal(due_)}) : V(K[5])), ((Same((Add((Add((Add(GetAt(E5293->V[6], 0.), GetAt(E5293->V[6], 1.))), E5293->V[7])), FVal(due_))), FVal(200.))) ? V(A.ok_) : V(A.bad_)), (Add((Add((Add(GetAt(E5293->V[6], 0.), GetAt(E5293->V[6], 1.))), E5293->V[7])), FVal(due_))), ((due_ > 0.) ? Do(F_html, {Tpl(1189), Fn(F_fn_2653, E5293), Do(F_icon, {V(A.back_)})}) : FVal(false)), Send(E5293->V[3], A.map_, {Fn(F_fn_2654, E5293)}), FVal((!Is(Get(E5293->V[4], A.t_), A.open_) || !Truthy(E5293->V[7]))), Fn(F_fn_2656, E5293), Fn(F_fn_2657, E5293), Do(F_icon, {V(A.undo_)}), (T9 = Get(E5293->V[4], A.log_), Truthy(T9) ? Do(F_html, {Tpl(1191), Get(E5293->V[4], A.log_), (!Is(Get(E5293->V[4], A.t_), A.open_) ? V(K[5603]) : V(K[5]))}) : T9)});
}

/* up, line 4188 */
static FVal F_up_22(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	const FVal& f_ = C[1];
	const FVal& m_ = C[2];
	return Do(F_change, {P0->V[0], P0->V[1], l_, f_, (Truthy(m_) ? (Add(P0->V[1], m_)) : m_)});
}

/* act, line 4188 */
static FVal F_act_180(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Do(F_setUi, {V(A.scenario_), P0->V[1], Obj({{A.pick_, Null}})});
}

/* line 4188 */
static FVal F_fn_2658(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), P0->V[3])));
}

/* line 4189 */
static FVal F_fn_2660(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	Put(GetAt(Get(d_, A.phases_), P1->V[5]), A.result_, P0->V[0]);
	return FVal();
}

/* line 4189 */
static FVal F_fn_2659(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5321 = NewEnv(P0, 1);
	E5321->V[0] = C[0];
	return Call(P0->V[4], {V(K[5613]), Fn(F_fn_2660, E5321)});
}

/* line 4190 */
static FVal F_fn_2662(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	FVal q_ = GetAt(Get(d_, A.phases_), P1->V[5]);
	if (Truthy(Get(P0->V[0], A.event_)))
	{
		Put(q_, A.event_, Get(P0->V[0], A.event_));
	}
	else
	{
		(Del(q_, A.event_));
		(Del(q_, A.count_));
	}
	if (Truthy(Get(P0->V[0], A.subject_)))
	{
		Put(q_, A.subject_, Get(P0->V[0], A.subject_));
	}
	else
	{
		(Del(q_, A.subject_));
	}
	return FVal();
}

/* line 4190 */
static FVal F_fn_2661(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5323 = NewEnv(P0, 1);
	E5323->V[0] = C[0];
	return Call(P0->V[4], {V(K[5628]), Fn(F_fn_2662, E5323)});
}

/* line 4190 */
static FVal F_fn_2664(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	(Del(GetAt(Get(d_, A.phases_), P0->V[5]), A.finds_));
	return FVal();
}

/* line 4190 */
static FVal F_fn_2663(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {V(K[5633]), Fn(F_fn_2664, P0)});
}

/* line 4190 */
static FVal F_fn_2666(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& d_ = C[0];
	(T1 = GetAt(Get(d_, A.phases_), P0->V[5]), Put(T1, A.finds_, Obj({{A.item_, Do(F_like, {V(A.item_), V(A.blue_pearl_)})}, {A.count_, FVal(1.)}})));
	return FVal();
}

/* line 4190 */
static FVal F_fn_2665(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {V(K[5635]), Fn(F_fn_2666, P0)});
}

/* line 4191 */
static FVal F_fn_2670(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return FVal((!Same(z_, Get(P0->V[0], A.id_))));
}

/* line 4191 */
static FVal F_fn_2669(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& d_ = C[0];
	FVal q_ = GetAt(Get(d_, A.phases_), P1->V[5]);
	FVal t_ = (T1 = Get(q_, A.team_), Truthy(T1) ? T1 : NewArr());
	Put(q_, A.team_, (Truthy(Send(t_, A.includes_, {Get(P0->V[0], A.id_)})) ? Send(t_, A.filter_, {Fn(F_fn_2670, P0)}) : FArrB().Spread(t_).Add(Get(P0->V[0], A.id_)).End()));
	if (!Truthy(LenN(Get(q_, A.team_))))
	{
		(Del(q_, A.team_));
	}
	return FVal();
}

/* line 4191 */
static FVal F_fn_2668(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	return Call(P1->V[4], {V(K[5638]), Fn(F_fn_2669, P0)});
}

/* line 4191 */
static FVal F_fn_2667(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	FEnvPtr E5330 = NewEnv(P0, 1);
	E5330->V[0] = C[0];
	return Do(F_html, {Tpl(1203), Get(E5330->V[0], A.id_), Do(F_cx, {V(A.chip_), (T2 = (T1 = Get(P0->V[6], A.team_), IsNil(T1) ? FVal() : Send(T1, A.includes_, {Get(E5330->V[0], A.id_)})), Truthy(T2) ? V(A.on_) : T2)}), Fn(F_fn_2668, E5330), P->Face_, Get(E5330->V[0], A.who_), FVal(17.), Get(E5330->V[0], A.title_)});
}

/* line 4192 */
static FVal F_fn_2671(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return Do(F_setField, {P0->V[0], P0->V[1], (Add(P0->V[7], V(K[1850]))), l_, V(K[5643])});
}

/* line 4193 */
static FVal F_fn_2673(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.starts_, Get(P0->V[6], A.id_));
	return FVal();
}

/* line 4193 */
static FVal F_fn_2672(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[4], {V(K[5351]), Fn(F_fn_2673, P0)});
}

/* line 4193 */
static FVal F_fn_2676(const FCall& C)
{
	const FVal& q_ = C[0];
	return Get(q_, A.id_);
}

/* line 4193 */
static FVal F_fn_2677(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal(!Truthy(Send(P0->V[0], A.includes_, {Get(q_, A.id_)})));
}

/* line 4193 */
static FVal F_fn_2678(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((!Truthy(Send(P0->V[0], A.includes_, {Get(e_, A.from_)})) && !Truthy(Send(P0->V[0], A.includes_, {Get(e_, A.to_)}))));
}

/* line 4193 */
static FVal F_fn_2675(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	FEnvPtr E5338 = NewEnv(P0, 1);
	const FVal& d_ = C[0];
	E5338->V[0] = FArrB().Add(Get(P0->V[6], A.id_)).Spread(Send(Do(F_kidsOf, {d_, Get(P0->V[6], A.id_)}), A.map_, {Fn(F_fn_2676, E5338)})).End();
	Put(d_, A.phases_, Send(Get(d_, A.phases_), A.filter_, {Fn(F_fn_2677, E5338)}));
	Put(d_, A.edges_, Send(Get(d_, A.edges_), A.filter_, {Fn(F_fn_2678, E5338)}));
	if (Truthy(Send(E5338->V[0], A.includes_, {Get(d_, A.starts_)})))
	{
		Put(d_, A.starts_, (T1 = GetAt(Get(d_, A.phases_), FVal(0.)), IsNil(T1) ? FVal() : Get(T1, A.id_)));
	}
	return FVal();
}

/* line 4193 */
static FVal F_fn_2674(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[4], {V(K[5476]), Fn(F_fn_2675, P0)});
	Do(F_setUi, {V(A.scenario_), P0->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 4194 */
static FVal F_fn_2679(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((Same(Get(e_, A.id_), P0->V[3])));
}

/* line 4194 */
static FVal F_fn_2680(const FCall& C)
{
	const FVal& q_ = C[0];
	return FVal(!Truthy(Get(q_, A.in_)));
}

/* line 4194 */
static FVal F_fn_2681(const FCall& C)
{
	const FVal& q_ = C[0];
	return Arr({Get(q_, A.id_), Get(q_, A.title_)});
}

/* line 4194 */
static FVal F_fn_2683(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.edges_), A.splice_, {P0->V[8], FVal(1.)});
	return FVal();
}

/* line 4194 */
static FVal F_fn_2682(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[4], {V(K[5493]), Fn(F_fn_2683, P0)});
	Do(F_setUi, {V(A.scenario_), P0->V[1], Obj({{A.pick_, Null}})});
	return FVal();
}

/* line 4195 */
static FVal F_fn_2684(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), P0->V[3])));
}

/* line 4195 */
static FVal F_fn_2685(const FCall& C)
{
	const FVal& q_ = C[0];
	return Arr({q_, Send(P->W_, A.name_, {Get(P->S_, A.world_), q_})});
}

/* line 4195 */
static FVal F_fn_2688(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& t_ = C[0];
	return FVal((!Same(t_, Get(P0->V[10], A.id_))));
}

/* line 4195 */
static FVal F_fn_2687(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Send(Get(d_, A.seats_), A.splice_, {P0->V[9], FVal(1.)});
	for (FIter Q1(Get(d_, A.phases_)); Q1.Next();)
	{
		FVal q_ = Q1.Value;
		{
			if (Truthy(Get(q_, A.team_)))
			{
				Put(q_, A.team_, Send(Get(q_, A.team_), A.filter_, {Fn(F_fn_2688, P0)}));
				if (!Truthy(LenN(Get(q_, A.team_))))
				{
					(Del(q_, A.team_));
				}
			}
		}
	}
	return FVal();
}

/* line 4195 */
static FVal F_fn_2686(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[4], {V(K[5656]), Fn(F_fn_2687, P0)});
	Do(F_setUi, {V(A.scenario_), P0->V[1], Obj({{A.pick_, Null}, {A.run_, Null}, {A.hist_, NewArr()}})});
	return FVal();
}

/* line 4196 */
static FVal F_fn_2689(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& v_ = C[0];
	return Do(F_setArt, {P0->V[0], P0->V[1], v_});
}

/* line 4196 */
static FVal F_fn_2690(const FCall& C)
{
	const FVal& q_ = C[0];
	return FVal((!Truthy(Get(q_, A.in_)) && !Is(Get(q_, A.kind_), A.end_)));
}

/* line 4196 */
static FVal F_fn_2691(const FCall& C)
{
	const FVal& q_ = C[0];
	return Arr({Get(q_, A.id_), Get(q_, A.title_)});
}

/* line 4196 */
static FVal F_fn_2693(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	return FVal((Same(Get(q_, A.id_), (Add(V(A.seat__), P0->V[0])))));
}

/* line 4196 */
static FVal F_fn_2694(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	double D1 = 0;
	const FVal& d_ = C[0];
	(T1 = Get(d_, A.seats_), Send(T1, A.push_, {Obj({{A.id_, (Add(V(A.seat__), P0->V[0]))}, {A.title_, V(K[5670])}, {A.who_, (T2 = Do(F_people, {}), GetAt(T2, (D1 = LenN(Get(d_, A.seats_)), Mod(D1, LenN(Do(F_people, {}))))))}})}));
	return FVal();
}

/* line 4196 */
static FVal F_fn_2692(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5357 = NewEnv(P0, 1);
	E5357->V[0] = FVal(1.);
	while (Truthy(Send(Get(P0->V[2], A.seats_), A.some_, {Fn(F_fn_2693, E5357)})))
	{
		Step(E5357->V[0], 1, false);
	}
	Call(P0->V[4], {V(K[5669]), Fn(F_fn_2694, E5357)});
	Do(F_setUi, {V(A.scenario_), P0->V[1], Obj({{A.pick_, (Add(V(K[5671]), E5357->V[0]))}, {A.run_, Null}, {A.hist_, NewArr()}})});
	return FVal();
}

/* line 4196 */
static FVal F_fn_2696(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& d_ = C[0];
	Put(d_, A.loses_, P0->V[0]);
	return FVal();
}

/* line 4196 */
static FVal F_fn_2695(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5360 = NewEnv(P0, 1);
	E5360->V[0] = C[0];
	return Call(P0->V[4], {V(K[5672]), Fn(F_fn_2696, E5360)});
}

/* ScInspect, line 4187 */
FVal F_ScInspect(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6;
	FEnvPtr E5317 = NewEnv(nullptr, 11);
	const FVal Q1 = C[0];
	E5317->V[0] = Get(Q1, A.kind_);
	E5317->V[1] = Get(Q1, A.id_);
	E5317->V[2] = Get(Q1, A.r_);
	FVal u_ = Do(F_scUi, {E5317->V[1]});
	const FVal Q2 = Send((T1 = Get(u_, A.pick_), Truthy(T1) ? T1 : V(K[5])), A.split_, {V(K[31])});
	const FVal Q3 = AsList(Q2);
	FVal k_ = ItemAt(Q3, 0);
	E5317->V[3] = ItemAt(Q3, 1);
	E5317->V[4] = Fn(F_up_22, E5317);
	FVal back_ = Do(F_btn, {Obj({{A.icon_, V(A.x_)}, {A.kind_, V(A.quiet_)}, {A.tip_, V(K[5604])}, {A.act_, Fn(F_act_180, E5317)}})});
	E5317->V[5] = Send(Get(E5317->V[2], A.phases_), A.findIndex_, {Fn(F_fn_2658, E5317)});
	E5317->V[6] = (Is(k_, A.p_) ? GetAt(Get(E5317->V[2], A.phases_), E5317->V[5]) : FVal(false));
	E5317->V[7] = (Add(V(K[1845]), E5317->V[5]));
	if (Truthy(E5317->V[6]))
	{
		return Do(F_html, {Tpl(1192), P->InspHead_, Do(F_icon, {GetAt(GetAt(P->PHASE_, Get(E5317->V[6], A.kind_)), 1.)}), Get(E5317->V[6], A.title_), (Truthy(Get(E5317->V[6], A.in_)) ? (Add(V(K[5609]), (T2 = Do(F_phOf, {E5317->V[2], Get(E5317->V[6], A.in_)}), IsNil(T2) ? FVal() : Get(T2, A.title_)))) : GetAt(GetAt(P->PHASE_, Get(E5317->V[6], A.kind_)), 0.)), back_, P->Section_, P->TextF_, E5317->V[0], E5317->V[1], (Add(E5317->V[7], V(K[2684]))), (!Is(Get(E5317->V[6], A.kind_), A.end_) ? Do(F_html, {Tpl(1193), P->PickF_, E5317->V[0], E5317->V[1], (Add(E5317->V[7], V(K[1846]))), Do(F_placeList, {})}) : FVal(false)), ((!Is(Get(E5317->V[6], A.kind_), A.end_) && !Truthy(Get(E5317->V[6], A.in_))) ? Do(F_html, {Tpl(1194), P->NumF_, E5317->V[0], E5317->V[1], (Add(E5317->V[7], V(K[1528]))), FVal(5.), FVal(!Is(Get(E5317->V[6], A.kind_), A.gather_))}) : FVal(false)), (Is(Get(E5317->V[6], A.kind_), A.end_) ? Do(F_html, {Tpl(1195), P->Field_, P->Seg_, Get(E5317->V[6], A.result_), Fn(F_fn_2659, E5317), Arr({Arr({V(A.success_), V(A.Good_)}), Arr({V(A.failure_), V(A.Bad_)})}), P->Field_}) : FVal(false)), (Is(Get(E5317->V[6], A.kind_), A.fork_) ? Do(F_html, {Tpl(1196), P->NumF_, E5317->V[0], E5317->V[1], (Add(E5317->V[7], V(K[1859]))), (Add(V(K[3398]), FVal(LenN(Do(F_kidsOf, {E5317->V[2], Get(E5317->V[6], A.id_)}))))), FVal(1.)}) : FVal(false)), (Is(Get(E5317->V[6], A.kind_), A.rounds_) ? Do(F_html, {Tpl(1197), P->NumF_, E5317->V[0], E5317->V[1], (Add(E5317->V[7], V(K[5619]))), FVal(1.), FVal(99.), P->NumF_, E5317->V[0], E5317->V[1], (Add(E5317->V[7], V(K[5620]))), FVal(0.), P->NumF_, E5317->V[0], E5317->V[1], (Add(E5317->V[7], V(K[5621]))), FVal(1.)}) : FVal(false)), P->Section_, (Is(Get(E5317->V[6], A.kind_), A.work_) ? Do(F_html, {Tpl(1198), P->Section_, ((LenN(Send(Arr({Get(E5317->V[6], A.event_), Get(E5317->V[6], A.quest_), Get(E5317->V[6], A.encounter_)}), A.filter_, {W.Boolean_})) > 1.) ? V(K[5627]) : V(A.Goal_)), P->EventPick_, Obj({{A.event_, Get(E5317->V[6], A.event_)}, {A.subject_, Get(E5317->V[6], A.subject_)}}), Fn(F_fn_2661, E5317), (T3 = Get(E5317->V[6], A.event_), Truthy(T3) ? Do(F_html, {Tpl(1199), P->NumF_, E5317->V[0], E5317->V[1], (Add(E5317->V[7], V(K[5629]))), FVal(1.), FVal(1.)}) : T3), P->RefF_, E5317->V[0], E5317->V[1], (Add(E5317->V[7], V(K[1847]))), P->RefF_, E5317->V[0], E5317->V[1], (Add(E5317->V[7], V(K[1848]))), P->Section_, P->Section_, (Truthy(Get(E5317->V[6], A.finds_)) ? Do(F_html, {Tpl(1200), P->RefF_, E5317->V[0], E5317->V[1], (Add(E5317->V[7], V(K[1849]))), P->NumF_, E5317->V[0], E5317->V[1], (Add(E5317->V[7], V(K[5632]))), FVal(1.), Fn(F_fn_2663, E5317), Do(F_icon, {V(A.x_), V(A.s_)})}) : Do(F_html, {Tpl(1201), Fn(F_fn_2665, E5317), Do(F_icon, {V(A.plus_), V(A.s_)})})), P->Section_}) : FVal(false)), (T4 = Get(E5317->V[6], A.in_), Truthy(T4) ? Do(F_html, {Tpl(1202), P->Section_, Send(Get(E5317->V[2], A.seats_), A.map_, {Fn(F_fn_2667, E5317)}), P->NumF_, E5317->V[0], E5317->V[1], (Add(E5317->V[7], V(K[5639]))), FVal(1.), FVal(9.), FVal(1.), P->Section_}) : T4), (Is(Get(E5317->V[6], A.kind_), A.end_) ? Do(F_html, {Tpl(1204), P->Section_, (Is(Get(E5317->V[6], A.result_), A.success_) ? V(K[5641]) : V(K[5642])), P->PlanEdit_, (T5 = Get(E5317->V[6], A.gives_), Truthy(T5) ? T5 : NewArr()), Obj({{A.w_, Get(P->S_, A.world_)}, {A.who_, Get(GetAt(Get(E5317->V[2], A.seats_), 0.), A.who_)}}), Fn(F_fn_2671, E5317), P->Section_}) : FVal(false)), (((!Truthy(Get(E5317->V[6], A.in_)) && (!Same(Get(E5317->V[2], A.starts_), Get(E5317->V[6], A.id_)))) && !Is(Get(E5317->V[6], A.kind_), A.end_)) ? Do(F_html, {Tpl(1205), Fn(F_fn_2672, E5317), Do(F_icon, {V(A.start_)})}) : FVal(false)), Fn(F_fn_2674, E5317), Do(F_icon, {V(A.trash_)})});
	}
	E5317->V[8] = Send(Get(E5317->V[2], A.edges_), A.findIndex_, {Fn(F_fn_2679, E5317)});
	FVal e_ = (Is(k_, A.e_) ? GetAt(Get(E5317->V[2], A.edges_), E5317->V[8]) : FVal(false));
	if (Truthy(e_))
	{
		return Do(F_html, {Tpl(1206), P->InspHead_, Do(F_icon, {V(A.arrow_)}), GetAt(GetAt(P->ENDS_, Get(e_, A.on_)), 0.), (T6 = Do(F_phOf, {E5317->V[2], Get(e_, A.from_)}), IsNil(T6) ? FVal() : Get(T6, A.title_)), back_, P->Section_, P->PickF_, E5317->V[0], E5317->V[1], Cat({V(K[1515]), E5317->V[8], V(K[5648])}), Send(Send(Get(E5317->V[2], A.phases_), A.filter_, {Fn(F_fn_2680, E5317)}), A.map_, {Fn(F_fn_2681, E5317)}), P->Section_, Fn(F_fn_2682, E5317), Do(F_icon, {V(A.trash_)})});
	}
	E5317->V[9] = Send(Get(E5317->V[2], A.seats_), A.findIndex_, {Fn(F_fn_2684, E5317)});
	E5317->V[10] = (Is(k_, A.s_) ? GetAt(Get(E5317->V[2], A.seats_), E5317->V[9]) : FVal(false));
	if (Truthy(E5317->V[10]))
	{
		return Do(F_html, {Tpl(1207), P->InspHead_, Do(F_html, {Tpl(1208), P->Face_, Get(E5317->V[10], A.who_), FVal(26.)}), Get(E5317->V[10], A.title_), back_, P->Section_, P->TextF_, E5317->V[0], E5317->V[1], Cat({V(K[5654]), E5317->V[9], V(K[2684])}), P->PickF_, E5317->V[0], E5317->V[1], Cat({V(K[5654]), E5317->V[9], V(K[5655])}), Send(Do(F_people, {}), A.map_, {Fn(F_fn_2685, E5317)}), P->Section_, FVal((LenN(Get(E5317->V[2], A.seats_)) < 2.)), Fn(F_fn_2686, E5317), Do(F_icon, {V(A.trash_)})});
	}
	return Do(F_html, {Tpl(1209), P->InspHead_, Do(F_html, {Tpl(1210), P->RecArt_, E5317->V[0], E5317->V[2], FVal(26.)}), Get(E5317->V[2], A.title_), Send(Get(P->KINDS_, A.scenario_), A.line_, {E5317->V[2]}), P->Section_, P->TextF_, E5317->V[0], E5317->V[1], FVal(2.), P->Field_, P->ArtPick_, E5317->V[0], E5317->V[2], Fn(F_fn_2689, E5317), P->Field_, P->PickF_, E5317->V[0], E5317->V[1], Send(Send(Get(E5317->V[2], A.phases_), A.filter_, {Fn(F_fn_2690, E5317)}), A.map_, {Fn(F_fn_2691, E5317)}), P->NumF_, E5317->V[0], E5317->V[1], FVal(0.), FVal(0.), P->Section_, P->Section_, FVal(LenN(Get(E5317->V[2], A.seats_))), P->NumF_, E5317->V[0], E5317->V[1], FVal(1.), P->NumF_, E5317->V[0], E5317->V[1], FVal(1.), FVal(1.), P->NumF_, E5317->V[0], E5317->V[1], FVal(0.), ((LenN(Get(E5317->V[2], A.seats_)) < 8.) ? Do(F_html, {Tpl(1211), Fn(F_fn_2692, E5317), Do(F_icon, {V(A.plus_), V(A.s_)})}) : FVal(false)), P->Section_, P->Section_, P->Field_, P->Seg_, Get(E5317->V[2], A.loses_), Fn(F_fn_2695, E5317), Arr({Arr({V(A.all_), V(A.Lost_)}), Arr({V(A.half_), V(A.Half_)}), Arr({V(A.none_), V(A.Kept_)})}), P->Field_, P->SwitchF_, E5317->V[0], E5317->V[1], P->Section_, P->UsesSect_, E5317->V[0], E5317->V[1]});
}

/* scUi, line 4072 */
FVal F_scUi(const FCall& C)
{
	const FVal& id_ = C[0];
	return Do(F_uiOf, {V(A.scenario_), id_, Obj({{A.pick_, Null}, {A.run_, Null}, {A.hist_, NewArr()}, {A.play_, FVal(false)}})});
}

/* line 4073 */
static FVal F_fn_2697(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), P0->V[0])));
}

/* phOf, line 4073 */
FVal F_phOf(const FCall& C)
{
	FEnvPtr E5092 = NewEnv(nullptr, 1);
	const FVal& r_ = C[0];
	E5092->V[0] = C[1];
	return Send(Get(r_, A.phases_), A.find_, {Fn(F_fn_2697, E5092)});
}

/* pile, line 4074 */
FVal F_pile(const FCall& C)
{
	const FVal& o_ = C[0];
	return Do(F_sum, {Values((Truthy(o_) ? o_ : NewObj()))});
}

/* addTo, line 4074 */
FVal F_addTo(const FCall& C)
{
	FVal T1;
	const FVal& o_ = C[0];
	const FVal& k_ = C[1];
	const FVal& n_ = C[2];
	Put(o_, k_, (Add((T1 = GetAt(o_, k_), Truthy(T1) ? T1 : FVal(0.)), n_)));
	return FVal();
}

/* scSay, line 4075 */
FVal F_scSay(const FCall& C)
{
	FVal T1;
	const FVal& w_ = C[0];
	const FVal& t_ = C[1];
	const FVal& bad_ = C[2];
	return (T1 = Get(w_, A.log_), Send(T1, A.unshift_, {Obj({{A.t_, t_}, {A.bad_, bad_}, {A.at_, Get(w_, A.t_)}, {A.k_, FVal((StepAt(w_, A.n_, 1, true)))}})}));
}

/* scBar, line 4080 */
FVal F_scBar(const FCall& C)
{
	FVal T1;
	const FVal& w_ = C[0];
	const FVal& id_ = C[1];
	const FVal& tr_ = C[2];
	return (T1 = Get(w_, A.bars_), Send(T1, A.push_, {Obj({{A.k_, FVal((StepAt(w_, A.n_, 1, true)))}, {A.ph_, id_}, {A.a_, Get(w_, A.t_)}, {A.b_, Null}, {A.st_, V(A.active_)}, {A.tr_, tr_}})}));
}

/* line 4081 */
static FVal F_fn_2698(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& b_ = C[0];
	return FVal(((Same(Get(b_, A.ph_), P0->V[0])) && IsNull(Get(b_, A.b_))));
}

/* scShut, line 4081 */
FVal F_scShut(const FCall& C)
{
	FEnvPtr E5100 = NewEnv(nullptr, 1);
	const FVal& w_ = C[0];
	E5100->V[0] = C[1];
	const FVal& st_ = C[2];
	FVal b_ = Send(Send(FArrB().Spread(Get(w_, A.bars_)).End(), A.reverse_, {}), A.find_, {Fn(F_fn_2698, E5100)});
	if (Truthy(b_))
	{
		Put(b_, A.b_, Get(w_, A.t_));
		Put(b_, A.st_, st_);
	}
	return FVal();
}

/* line 4117 */
static FVal F_fn_2700(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return FVal((Same(Get(s_, A.id_), P1->V[1])));
}

/* line 4117 */
static FVal F_fn_2701(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return Send(Arr({V(A.aboard_), V(A.coming_), V(A.away_)}), A.includes_, {Get(GetAt(Get(P0->V[0], A.seats_), Get(s_, A.id_)), A.st_)});
}

/* line 4117 */
static FVal F_fn_2702(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1;
	const FVal& p_ = C[0];
	return FVal((Is((T1 = GetAt(Get(P1->V[0], A.ph_), Get(p_, A.id_)), IsNil(T1) ? FVal() : Get(T1, A.st_)), A.active_) && !Truthy(Get(p_, A.in_))));
}

/* line 4117 */
static FVal F_fn_2703(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal(((Same(Get(e_, A.from_), Get(P0->V[0], A.id_))) && Is(Get(e_, A.on_), A.failed_)));
}

/* line 4117 */
static FVal F_fn_2704(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& s_ = C[0];
	return FVal(Is(Get(GetAt(Get(P1->V[0], A.seats_), Get(s_, A.id_)), A.st_), A.home_));
}

/* line 4117 */
static FVal F_fn_2699(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E5155 = NewEnv(P0, 1);
	E5155->V[0] = C[0];
	FVal q_ = GetAt(Get(E5155->V[0], A.seats_), P0->V[1]);
	FVal t_ = Get(Send(Get(P0->V[0], A.seats_), A.find_, {Fn(F_fn_2700, E5155)}), A.title_);
	if (Is(P0->V[2], A.fall_))
	{
		Put(q_, A.st_, V(A.fallen_));
		Do(F_scSay, {E5155->V[0], Cat({t_, V(K[5673]), Get(q_, A.life_), V(K[1423]), Get(P0->V[0], A.lives_), V(K[5674])}), FVal(true)});
		if ((Ge(Get(q_, A.life_), Get(P0->V[0], A.lives_))))
		{
			Put(q_, A.st_, V(A.lost_));
			Put(q_, A.risk_, NewObj());
			Do(F_scSay, {E5155->V[0], Cat({t_, V(K[5675])}), FVal(true)});
		}
	}
	if (Is(P0->V[2], A.rescue_))
	{
		Put(q_, A.st_, V(A.aboard_));
		(StepAt(q_, A.life_, 1, false));
		Do(F_scSay, {E5155->V[0], Cat({t_, V(K[5676])})});
	}
	if (Is(P0->V[2], A.drop_))
	{
		Put(q_, A.was_, Get(q_, A.st_));
		Put(q_, A.st_, V(A.away_));
		Put(q_, A.until_, (Add(Get(E5155->V[0], A.t_), Get(P0->V[0], A.grace_))));
		Do(F_scSay, {E5155->V[0], Cat({t_, V(K[5677]), Get(P0->V[0], A.grace_), V(K[5226])}), FVal(true)});
	}
	if (Is(P0->V[2], A.back_))
	{
		Put(q_, A.st_, (Is(Get(q_, A.was_), A.coming_) ? V(A.aboard_) : Get(q_, A.was_)));
		Do(F_scSay, {E5155->V[0], Cat({t_, V(K[5678])})});
	}
	if (Is(P0->V[2], A.home_))
	{
		for (FKeyIter Q1(Get(q_, A.risk_)); Q1.Next();)
		{
			FVal k_ = Q1.Value;
			{
				Do(F_addTo, {Get(q_, A.bank_), k_, GetAt(Get(q_, A.risk_), k_)});
			}
		}
		FVal n_ = Do(F_pile, {Get(q_, A.bank_)});
		Put(q_, A.risk_, NewObj());
		Put(q_, A.st_, V(A.home_));
		Do(F_scSay, {E5155->V[0], Cat({t_, V(K[5679]), (Truthy(n_) ? Cat({V(K[5680]), n_}) : V(K[5])), V(K[5681])})});
	}
	if ((Truthy(Send(Arr({V(A.fall_), V(A.drop_), V(A.home_)}), A.includes_, {P0->V[2]})) && !Truthy(Send(Get(P0->V[0], A.seats_), A.some_, {Fn(F_fn_2701, E5155)}))))
	{
		FEnvPtr E5165 = NewEnv(E5155, 1);
		E5165->V[0] = Send(Get(P0->V[0], A.phases_), A.find_, {Fn(F_fn_2702, E5165)});
		FVal e_ = (Truthy(E5165->V[0]) ? Send(Get(P0->V[0], A.edges_), A.find_, {Fn(F_fn_2703, E5165)}) : E5165->V[0]);
		if (Truthy(Send(Get(P0->V[0], A.seats_), A.some_, {Fn(F_fn_2704, E5165)})))
		{
			Put(E5155->V[0], A.end_, Obj({{A.none_, FVal(true)}}));
			Do(F_scSay, {E5155->V[0], V(K[5682])});
		}
		else
		{
			if (Truthy(e_))
			{
				Put(GetAt(Get(E5155->V[0], A.ph_), Get(E5165->V[0], A.id_)), A.st_, V(A.failed_));
				Do(F_scEnter, {E5155->V[0], P0->V[0], Get(e_, A.to_)});
			}
		}
	}
	return FVal();
}

/* seatDo, line 4117 */
FVal F_seatDo(const FCall& C)
{
	FEnvPtr E5154 = NewEnv(nullptr, 3);
	const FVal& id_ = C[0];
	E5154->V[0] = C[1];
	E5154->V[1] = C[2];
	E5154->V[2] = C[3];
	return Do(F_scDo, {id_, E5154->V[0], Fn(F_fn_2699, E5154)});
}

/* line 4118 */
static FVal F_fn_2705(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal n_ = ItemAt(Q1, 1);
	return FVal((Gt(n_, 0.)));
}

/* line 4118 */
static FVal F_fn_2706(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal k_ = ItemAt(Q1, 0);
	FVal n_ = ItemAt(Q1, 1);
	return Do(F_html, {Tpl(1213), k_, P->RecArt_, Do(F_rec, {V(A.item_), k_}), FVal(20.), Do(F_fmt, {n_})});
}

/* Pile, line 4118 */
FVal F_Pile(const FCall& C)
{
	const FVal Q1 = C[0];
	FVal o_ = Get(Q1, A.o_);
	FVal cls_ = Get(Q1, A.cls_);
	FVal tip_ = Get(Q1, A.tip_);
	FVal label_ = Get(Q1, A.label_);
	FVal l_ = Send(Entries((Truthy(o_) ? o_ : NewObj())), A.filter_, {Fn(F_fn_2705, nullptr)});
	return Do(F_html, {Tpl(1212), Do(F_cx, {V(A.pilebox_), cls_}), tip_, label_, (Truthy(LenN(l_)) ? Send(l_, A.map_, {Fn(F_fn_2706, nullptr)}) : Do(F_html, {Tpl(1214)}))});
}

/* line 4198 */
static FVal F_fn_2707(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return (Is(Get(p_, A.kind_), A.fork_) ? FVal(LenN(Do(F_kidsOf, {P0->V[0], Get(p_, A.id_)}))) : FVal(false));
}

/* line 4198 */
static FVal F_fn_2708(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal(Is(Get(p_, A.kind_), A.rounds_));
}

/* dock, line 4198 */
static FVal F_dock_10(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	FEnvPtr E5362 = NewEnv(nullptr, 1);
	const FVal& k_ = C[0];
	E5362->V[0] = C[1];
	return Send(Arr({Arr({V(A.run_), V(K[5692]), V(A.history_), P->ScRunTab_}), (T2 = (T1 = E5362->V[0], IsNil(T1) ? FVal() : Send(Get(T1, A.phases_), A.some_, {Fn(F_fn_2707, E5362)})), Truthy(T2) ? Arr({V(A.deadline_), V(K[5693]), V(A.clock_), P->DeadlineTab_}) : T2), Arr({V(A.saves_), V(A.Saves_), V(A.save_), P->SavesTab_}), (T5 = (T4 = (T3 = E5362->V[0], IsNil(T3) ? FVal() : Send(Get(T3, A.phases_), A.some_, {Fn(F_fn_2708, E5362)})), Truthy(T4) ? FVal((LenN(Get(E5362->V[0], A.seats_)) > 1.)) : T4), Truthy(T5) ? Arr({V(A.stakes_), V(A.Stakes_), V(A.coin_), P->StakesTab_}) : T5)}), A.filter_, {W.Boolean_});
}

/* keys, line 4198 */
static FVal F_keys_5(const FCall& C)
{
	const FVal& e_ = C[0];
	const FVal& c_ = C[1];
	if (Is(Get(e_, A.key_), K[6]))
	{
		FVal u_ = Do(F_scUi, {Get(c_, A.id_)});
		Do(F_setUi, {V(A.scenario_), Get(c_, A.id_), ((Truthy(Get(u_, A.run_)) && !Truthy(Get(Get(u_, A.run_), A.end_))) ? Obj({{A.play_, FVal(!Truthy(Get(u_, A.play_)))}}) : Obj({{A.run_, Do(F_scStart, {Get(c_, A.r_)})}, {A.hist_, NewArr()}, {A.play_, FVal(true)}}))});
		return FVal(true);
	}
	return FVal();
}

/* reveal, line 4198 */
static FVal F_reveal_7(const FCall& C)
{
	FVal T1;
	const FVal& p_ = C[0];
	FVal m_ = Send(Rx(76), A.exec_, {Get(p_, A.path_)});
	if (Truthy(m_))
	{
		FVal q_ = (T1 = Do(F_rec, {V(A.scenario_), Get(p_, A.id_)}), IsNil(T1) ? FVal() : GetAt(Get(T1, A.phases_), GetAt(m_, 1.)));
		if (Truthy(q_))
		{
			Do(F_setUi, {V(A.scenario_), Get(p_, A.id_), Obj({{A.pick_, (Add(V(K[5253]), Get(q_, A.id_)))}})});
		}
	}
	return FVal();
}

void Hoist_Scenarios()
{
	P->scStart_ = Fn(F_scStart, nullptr);
	P->scEnter_ = Fn(F_scEnter, nullptr);
	P->scFinish_ = Fn(F_scFinish, nullptr);
	P->scTick_ = Fn(F_scTick, nullptr);
	P->scDo_ = Fn(F_scDo, nullptr);
	P->GoalLine_ = Fn(F_GoalLine, nullptr);
	P->PhaseCard_ = Fn(F_PhaseCard, nullptr);
	P->Crew_ = Fn(F_Crew, nullptr);
	P->ScStage_ = Fn(F_ScStage, nullptr);
	P->ScRunTab_ = Fn(F_ScRunTab, nullptr);
	P->DeadlineTab_ = Fn(F_DeadlineTab, nullptr);
	P->SavesTab_ = Fn(F_SavesTab, nullptr);
	P->StakesTab_ = Fn(F_StakesTab, nullptr);
	P->ScInspect_ = Fn(F_ScInspect, nullptr);
}

#pragma optimize("", off)
void Main_Scenarios()
{
	{
		P->scUi_ = Fn(F_scUi, nullptr);
		P->phOf_ = Fn(F_phOf, nullptr);
		P->pile_ = Fn(F_pile, nullptr);
		P->addTo_ = Fn(F_addTo, nullptr);
		P->scSay_ = Fn(F_scSay, nullptr);
		P->scBar_ = Fn(F_scBar, nullptr);
		P->scShut_ = Fn(F_scShut, nullptr);
		P->seatDo_ = Fn(F_seatDo, nullptr);
		P->Pile_ = Fn(F_Pile, nullptr);
		P->ST_ = Obj({{A.done_, Arr({V(A.won_), V(A.check_)})}, {A.failed_, Arr({V(A.lost_), V(A.x_)})}, {A.expired_, Arr({V(A.lost_), V(A.clock_)})}, {A.cut_, Arr({V(A.cut_), V(A.minus_)})}, {A.active_, Arr({V(A.active_), Null})}});
		P->SEAT_ = Obj({{A.coming_, V(K[5686])}, {A.aboard_, V(K[5687])}, {A.fallen_, V(K[5688])}, {A.away_, V(K[5689])}, {A.gone_, V(K[5690])}, {A.home_, V(A.home_)}, {A.lost_, V(K[5691])}});
		Do(F_studio, {V(A.scenarios_), Obj({{A.Stage_, P->ScStage_}, {A.Inspect_, P->ScInspect_}, {A.dockH_, FVal(226.)}, {A.dock_, Fn(F_dock_10, nullptr)}, {A.keys_, Fn(F_keys_5, nullptr)}, {A.reveal_, Fn(F_reveal_7, nullptr)}})});
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
