// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.

#include "ESGPage.gen.h"

PRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS

namespace ESG::Page
{
/* line 3726 */
static FVal F_fn_587(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& e_ = C[0];
	const FVal& k_ = C[1];
	return Do(F_stepRefs, {Get(e_, A.run_), Cat({P0->V[0], V(K[1906]), k_, V(K[1905])}), P1->V[1]});
}

/* line 3726 */
static FVal F_fn_586(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4;
	FEnvPtr E1936 = NewEnv(P0, 1);
	const FVal& s_ = C[0];
	const FVal& i_ = C[1];
	E1936->V[0] = Do(F_joinPath, {P0->V[0], i_});
	for (FIter Q1(Entries((T2 = (T1 = GetAt(P->STEP_, Get(s_, A.type_)), IsNil(T1) ? FVal() : Get(T1, A.args_)), Truthy(T2) ? T2 : NewObj()))); Q1.Next();)
	{
		const FVal Q2 = AsList(Q1.Value);
		FVal a_ = ItemAt(Q2, 0);
		FVal t_ = ItemAt(Q2, 1);
		{
			if ((Truthy(GetAt(P->KINDS_, t_)) && Truthy((T3 = Get(s_, A.params_), IsNil(T3) ? FVal() : GetAt(T3, a_)))))
			{
				Send(P0->V[1], A.push_, {Obj({{A.path_, (Add((Add(E1936->V[0], V(K[1904]))), a_))}, {A.kind_, t_}, {A.id_, GetAt(Get(s_, A.params_), a_)}})});
			}
		}
	}
	Do(F_stepRefs, {Get(s_, A.run_), (Add(E1936->V[0], V(K[1905]))), P0->V[1]});
	Send((T4 = Get(s_, A.entries_), Truthy(T4) ? T4 : NewArr()), A.forEach_, {Fn(F_fn_587, E1936)});
	return FVal();
}

/* stepRefs, line 3726 */
FVal F_stepRefs(const FCall& C)
{
	FEnvPtr E1935 = NewEnv(nullptr, 2);
	const FVal& list_ = C[0];
	E1935->V[0] = C[1];
	E1935->V[1] = C[2];
	Send((Truthy(list_) ? list_ : NewArr()), A.forEach_, {Fn(F_fn_586, E1935)});
	return E1935->V[1];
}

/* walkSteps, line 3727 */
FVal F_walkSteps(const FCall& C)
{
	FVal T1;
	const FVal& list_ = C[0];
	const FVal& fn_ = C[1];
	const FVal& parent_ = C[2];
	for (FIter Q1(FArrB().Spread((Truthy(list_) ? list_ : NewArr())).End()); Q1.Next();)
	{
		FVal s_ = Q1.Value;
		if (IsType(s_, A.string_))
		{
			continue;
		}
		Call(fn_, {s_, parent_, list_});
		Do(F_walkSteps, {Get(s_, A.run_), fn_, s_});
		for (FIter Q2((T1 = Get(s_, A.entries_), Truthy(T1) ? T1 : NewArr())); Q2.Next();)
		{
			FVal e_ = Q2.Value;
			{
				Do(F_walkSteps, {Get(e_, A.run_), fn_, s_});
			}
		}
	}
	return FVal();
}

/* group, line 3730 */
static FVal F_group_21(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T2 = (T1 = Get(r_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.shelf_)), Truthy(T2) ? T2 : V(A.Actions_));
}

/* make, line 3731 */
static FVal F_make_19(const FCall& C)
{
	return Obj({{A.description_, V(K[5])}, {A.tags_, NewArr()}, {A.gesture_, V(A.press_)}, {A.steps_, Arr({Obj({{A.id_, V(A.pay_)}, {A.type_, V(A.charge_)}, {A.params_, Obj({{A.attribute_, V(A.energy_)}, {A.amount_, FVal(5.)}})}}), Obj({{A.id_, V(A.core_)}, {A.type_, V(A.give_)}, {A.params_, Obj({{A.item_, V(K[5])}, {A.amount_, FVal(1.)}})}, {A.tags_, Arr({V(A.repeatable_)})}})})}, {A.desk_, Obj({{A.art_, V(A.star_)}})}});
}

/* line 3732 */
static FVal F_fn_588(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return FVal(Step(P0->V[0], 1, false));
}

/* line, line 3732 */
static FVal F_line_19(const FCall& C)
{
	FVal T1;
	FEnvPtr E1945 = NewEnv(nullptr, 1);
	const FVal& r_ = C[0];
	E1945->V[0] = FVal(0.);
	Do(F_walkSteps, {Get(r_, A.steps_), Fn(F_fn_588, E1945)});
	return (Add((Add(Do(F_plural, {E1945->V[0], V(A.step_)}), V(K[1588]))), (T1 = GetAt(Obj({{A.press_, V(A.press_)}, {A.hold_, V(A.hold_)}, {A.auto_, V(K[1910])}}), Get(r_, A.gesture_)), Truthy(T1) ? T1 : V(A.press_))));
}

/* line 3733 */
static FVal F_fn_589(const FCall& C)
{
	const FVal& m_ = C[0];
	return Obj({{A.path_, (Add(V(K[1911]), m_))}, {A.kind_, V(A.modifier_)}, {A.id_, m_}, {A.keyed_, FVal(true)}});
}

/* refs, line 3733 */
static FVal F_refs_17(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return FArrB().Spread(Do(F_stepRefs, {Get(r_, A.steps_), V(A.steps_), NewArr()})).Spread(Send(Keys((T1 = Get(r_, A.loadout_), Truthy(T1) ? T1 : NewObj())), A.map_, {Fn(F_fn_589, nullptr)})).End();
}

/* line 3734 */
static FVal F_fn_591(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& q_ = C[0];
	if (Is(Get(q_, A.type_), A.target_))
	{
		(P0->V[0] = FVal(true));
	}
	return FVal();
}

/* line 3734 */
static FVal F_fn_590(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& s_ = C[0];
	if (Truthy(Send(P0->V[2], A.has_, {Get(s_, A.id_)})))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, V(A.steps_)}, {A.msg_, Cat({V(K[1912]), Get(s_, A.id_), V(K[34])})}})});
	}
	Send(P0->V[2], A.add_, {Get(s_, A.id_)});
	if ((Truthy((T1 = GetAt(P->STEP_, Get(s_, A.type_)), IsNil(T1) ? FVal() : Get(T1, A.run_))) && !Truthy(LenN((T2 = Get(s_, A.run_), Truthy(T2) ? T2 : NewArr())))))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, V(A.steps_)}, {A.msg_, Cat({V(K[47]), Get(GetAt(P->STEP_, Get(s_, A.type_)), A.label_), V(K[1913])})}})});
	}
	if ((Is(Get(s_, A.type_), A.pool_) && !Truthy(LenN((T3 = Get(s_, A.entries_), Truthy(T3) ? T3 : NewArr())))))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, V(A.steps_)}, {A.msg_, V(K[1914])}})});
	}
	if ((Is(Get(s_, A.type_), A.effect_) && Is(Get(Get(s_, A.params_), A.whom_), K[1875])))
	{
		FEnvPtr E1951 = NewEnv(P0, 1);
		E1951->V[0] = FVal(false);
		Do(F_walkSteps, {Get(P0->V[0], A.steps_), Fn(F_fn_591, E1951)});
		if (!Truthy(E1951->V[0]))
		{
			Send(P0->V[1], A.push_, {Obj({{A.path_, V(A.steps_)}, {A.msg_, V(K[1915])}})});
		}
	}
	return FVal();
}

/* issues, line 3734 */
static FVal F_issues_16(const FCall& C)
{
	FEnvPtr E1949 = NewEnv(nullptr, 3);
	E1949->V[0] = C[0];
	E1949->V[1] = NewArr();
	E1949->V[2] = NewSet(FVal());
	Do(F_walkSteps, {Get(E1949->V[0], A.steps_), Fn(F_fn_590, E1949)});
	if (!Truthy(LenN(Get(E1949->V[0], A.steps_))))
	{
		Send(E1949->V[1], A.push_, {Obj({{A.path_, V(A.steps_)}, {A.msg_, V(K[1916])}})});
	}
	return E1949->V[1];
}

/* line 3737 */
static FVal F_fn_592(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& l_ = C[0];
	return FVal((Same(GetAt(l_, 0.), Get(P0->V[0], A.layer_))));
}

/* group, line 3737 */
static FVal F_group_22(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E1953 = NewEnv(nullptr, 1);
	E1953->V[0] = C[0];
	return (T2 = (T1 = Send(P->LAYERS_, A.find_, {Fn(F_fn_592, E1953)}), IsNil(T1) ? FVal() : GetAt(T1, FVal(1.))), Truthy(T2) ? T2 : V(A.Modifiers_));
}

/* make, line 3738 */
static FVal F_make_20(const FCall& C)
{
	return Obj({{A.description_, V(K[5])}, {A.layer_, V(A.equipment_)}, {A.priority_, FVal(10.)}, {A.applies_, Obj({{A.tag_, V(A.repeatable_)}})}, {A.ops_, Arr({Obj({{A.key_, V(A.more_)}, {A.op_, V(A.stat_)}, {A.target_, Obj({{A.type_, V(A.give_)}})}, {A.field_, V(A.amount_)}, {A.how_, V(A.add_)}, {A.base_, FVal(0.)}, {A.per_stack_, FVal(1.)}})})}, {A.desk_, Obj({{A.glyph_, V(A.star_)}, {A.tone_, V(A.gold_)}})}});
}

/* line 3738 */
static FVal F_fn_593(const FCall& C)
{
	FVal T1;
	const FVal& o_ = C[0];
	return (T1 = GetAt(P->OPKIND_, Get(o_, A.op_)), IsNil(T1) ? FVal() : GetAt(T1, FVal(0.)));
}

/* line, line 3738 */
static FVal F_line_20(const FCall& C)
{
	const FVal& r_ = C[0];
	return Send(Send(Get(r_, A.ops_), A.map_, {Fn(F_fn_593, nullptr)}), A.join_, {V(K[1465])});
}

/* line 3739 */
static FVal F_fn_595(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& x_ = C[0];
	return FObjB().Spread(x_).Set(A.path_, Send(Get(x_, A.path_), A.replace_, {Cat({V(K[1917]), P0->V[0], V(K[1919])}), Cat({V(K[1917]), P0->V[0], V(K[1918])})})).End();
}

/* line 3739 */
static FVal F_fn_594(const FCall& C)
{
	FVal T1;
	FEnvPtr E1959 = NewEnv(nullptr, 1);
	const FVal& o_ = C[0];
	E1959->V[0] = C[1];
	return FArrB().Spread(Send(Do(F_stepRefs, {(Truthy(Get(o_, A.node_)) ? Arr({Get(o_, A.node_)}) : NewArr()), Cat({V(K[1917]), E1959->V[0], V(K[1918])}), NewArr()}), A.map_, {Fn(F_fn_595, E1959)})).Spread(Do(F_stepRefs, {(T1 = Get(o_, A.entry_), IsNil(T1) ? FVal() : Get(T1, A.run_)), Cat({V(K[1917]), E1959->V[0], V(K[1920])}), NewArr()})).End();
}

/* refs, line 3739 */
static FVal F_refs_18(const FCall& C)
{
	const FVal& r_ = C[0];
	return Send(Get(r_, A.ops_), A.flatMap_, {Fn(F_fn_594, nullptr)});
}

/* line 3740 */
static FVal F_fn_596(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	if ((Is(Get(p_, A.op_), A.wrap_) && (LenN(Send(JsonText((T1 = Get(p_, A.node_), Truthy(T1) ? T1 : NewObj())), A.split_, {V(A.x24wrapped_)})) != 2.)))
	{
		Send(P0->V[0], A.push_, {Obj({{A.path_, Cat({V(K[1917]), i_})}, {A.msg_, V(K[1921])}})});
	}
	return FVal();
}

/* issues, line 3740 */
static FVal F_issues_17(const FCall& C)
{
	FEnvPtr E1961 = NewEnv(nullptr, 1);
	const FVal& r_ = C[0];
	E1961->V[0] = NewArr();
	Send(Get(r_, A.ops_), A.forEach_, {Fn(F_fn_596, E1961)});
	return E1961->V[0];
}

/* line 3756 */
static FVal F_fn_597(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return (Is(Get(z_, A.kind_), A.deny_) ? Do(F_inZone, {z_, P0->V[0]}) : FVal(false));
}

/* line 3757 */
static FVal F_fn_598(const FCall& C)
{
	const FVal& z_ = C[0];
	return FVal(Is(Get(z_, A.kind_), A.allow_));
}

/* line 3757 */
static FVal F_fn_599(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& z_ = C[0];
	return (Is(Get(z_, A.kind_), A.allow_) ? Do(F_inZone, {z_, P0->V[0]}) : FVal(false));
}

/* siteWhy, line 3754 */
FVal F_siteWhy(const FCall& C)
{
	FVal T1;
	double D1 = 0;
	FEnvPtr E1973 = NewEnv(nullptr, 1);
	const FVal& r_ = C[0];
	E1973->V[0] = C[1];
	const FVal& people_ = C[2];
	const FVal& used_ = C[3];
	FVal t_ = C[4];
	if (IsUndef(t_)) t_ = FVal(0.);
	if (Truthy(Get(E1973->V[0], A.blocked_)))
	{
		return V(K[1929]);
	}
	FVal no_ = Send(Get(r_, A.zones_), A.find_, {Fn(F_fn_597, E1973)});
	if (Truthy(no_))
	{
		return Cat({V(K[1930]), (T1 = Get(no_, A.title_), Truthy(T1) ? T1 : V(K[1931]))});
	}
	if ((Truthy(Send(Get(r_, A.zones_), A.some_, {Fn(F_fn_598, E1973)})) && !Truthy(Send(Get(r_, A.zones_), A.some_, {Fn(F_fn_599, E1973)}))))
	{
		return V(K[1932]);
	}
	for (FIter Q1(people_); Q1.Next();)
	{
		FVal p_ = Q1.Value;
		double d_ = JsHypot({(Num(Get(p_, A.x_)) - Num(Get(E1973->V[0], A.x_))), (Num(Get(p_, A.y_)) - Num(Get(E1973->V[0], A.y_)))});
		if ((Lt(d_, Get(r_, A.safe_))))
		{
			return Cat({Do(F_fmt, {FVal(d_), FVal(1.)}), V(K[1933]), Send(P->W_, A.name_, {Get(P->S_, A.world_), Get(p_, A.who_)})});
		}
	}
	if (((Truthy(used_) && !IsUndef(GetAt(used_, Get(E1973->V[0], A.id_)))) && (D1 = (Num(t_) - Num(GetAt(used_, Get(E1973->V[0], A.id_)))), D1 < JsMax({Num(Get(r_, A.gap_)), Num(Get(r_, A.warn_))}))))
	{
		return V(K[1934]);
	}
	return Null;
}

/* group, line 3746 */
static FVal F_group_23(const FCall& C)
{
	const FVal& r_ = C[0];
	return Do(F_placeName, {Get(r_, A.place_)});
}

/* make, line 3747 */
static FVal F_make_21(const FCall& C)
{
	FVal T1;
	return Obj({{A.description_, V(K[5])}, {A.place_, Do(F_firstPlace, {})}, {A.starts_, Obj({{A.event_, V(K[5])}})}, {A.seconds_, FVal(90.)}, {A.refill_, FVal(3.)}, {A.base_, FVal(6.)}, {A.intensity_, Arr({Arr({FVal(0.), FVal(0.5)}), Arr({FVal(45.), FVal(1.)}), Arr({FVal(90.), FVal(0.4)})})}, {A.pool_, NewArr()}, {A.limits_, Obj({{A.load_, FVal(8.)}, {A.heads_, FVal(8.)}})}, {A.safe_, FVal(4.)}, {A.gap_, FVal(2.)}, {A.warn_, FVal(1.5)}, {A.sites_, Arr({Obj({{A.id_, V(A.east_)}, {A.title_, V(A.East_)}, {A.x_, FVal(20.)}, {A.y_, FVal(6.)}, {A.score_, FVal(80.)}})})}, {A.zones_, Arr({Obj({{A.id_, V(A.all_)}, {A.kind_, V(A.allow_)}, {A.x_, FVal(1.)}, {A.y_, FVal(1.)}, {A.w_, FVal(22.)}, {A.h_, FVal(12.)}})})}, {A.people_, Arr({Obj({{A.who_, (T1 = GetAt(Do(F_people, {}), 0.), IsNil(T1) ? V(K[5]) : T1)}, {A.x_, FVal(9.)}, {A.y_, FVal(8.)}})})}, {A.desk_, Obj({{A.art_, V(A.flag_)}})}});
}

/* line, line 3748 */
static FVal F_line_21(const FCall& C)
{
	const FVal& r_ = C[0];
	return Cat({Do(F_plural, {FVal(LenN(Get(r_, A.sites_))), V(A.place_)}), V(K[1588]), Do(F_plural, {FVal(LenN(Get(r_, A.pool_))), V(A.arrival_)})});
}

/* line 3749 */
static FVal F_fn_600(const FCall& C)
{
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return Obj({{A.path_, Cat({V(K[1937]), i_, V(K[1861])})}, {A.kind_, V(A.set_)}, {A.id_, Get(p_, A.set_)}});
}

/* refs, line 3749 */
static FVal F_refs_19(const FCall& C)
{
	FVal T1, T2, T3;
	const FVal& r_ = C[0];
	return FArrB().Spread(Do(F_one, {V(A.place_), V(A.place_), Get(r_, A.place_), FVal(true)})).Spread(Do(F_one, {V(K[1935]), V(A.event_), (T1 = Get(r_, A.starts_), IsNil(T1) ? FVal() : Get(T1, A.event_)), FVal(true)})).Spread(Do(F_subjectRef, {V(K[1936]), (T2 = Get(r_, A.starts_), IsNil(T2) ? FVal() : Get(T2, A.event_)), (T3 = Get(r_, A.starts_), IsNil(T3) ? FVal() : Get(T3, A.subject_))})).Spread(Send(Get(r_, A.pool_), A.map_, {Fn(F_fn_600, nullptr)})).End();
}

/* line 3750 */
static FVal F_fn_601(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& s_ = C[0];
	return FVal(!Truthy(Do(F_siteWhy, {P0->V[0], s_, Get(P0->V[0], A.people_)})));
}

/* line 3750 */
static FVal F_fn_602(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Gt(Get(p_, A.cost_), Get(Get(P0->V[0], A.limits_), A.load_))));
}

/* line 3750 */
static FVal F_fn_603(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Gt(Get(p_, A.cost_), Get(Get(P0->V[0], A.limits_), A.load_))));
}

/* issues, line 3750 */
static FVal F_issues_18(const FCall& C)
{
	FEnvPtr E1968 = NewEnv(nullptr, 1);
	E1968->V[0] = C[0];
	FVal o_ = NewArr();
	FVal ok_ = Send(Get(E1968->V[0], A.sites_), A.filter_, {Fn(F_fn_601, E1968)});
	if (!Truthy(LenN(ok_)))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.sites_)}, {A.msg_, V(K[1938])}})});
	}
	if (Truthy(Send(Get(E1968->V[0], A.pool_), A.some_, {Fn(F_fn_602, E1968)})))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.pool_)}, {A.msg_, Cat({Get(Send(Get(E1968->V[0], A.pool_), A.find_, {Fn(F_fn_603, E1968)}), A.title_), V(K[1939])})}})});
	}
	if (!Truthy(LenN(Get(E1968->V[0], A.pool_))))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.pool_)}, {A.msg_, V(K[1940])}})});
	}
	if (!Truthy(Get(E1968->V[0], A.base_)))
	{
		Send(o_, A.push_, {Obj({{A.path_, V(A.base_)}, {A.msg_, V(K[1941])}, {A.level_, V(A.warning_)}})});
	}
	return o_;
}

/* inZone, line 3752 */
FVal F_inZone(const FCall& C)
{
	const FVal& z_ = C[0];
	const FVal& s_ = C[1];
	return FVal(((((Ge(Get(s_, A.x_), Get(z_, A.x_))) && (Le(Get(s_, A.x_), (Add(Get(z_, A.x_), Get(z_, A.w_)))))) && (Ge(Get(s_, A.y_), Get(z_, A.y_)))) && (Le(Get(s_, A.y_), (Add(Get(z_, A.y_), Get(z_, A.h_)))))));
}

/* group, line 3764 */
static FVal F_group_24(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T2 = (T1 = Get(r_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.shelf_)), Truthy(T2) ? T2 : V(A.Objects_));
}

/* make, line 3765 */
static FVal F_make_22(const FCall& C)
{
	return Obj({{A.description_, V(K[5])}, {A.states_, Arr({Obj({{A.id_, V(A.idle_)}, {A.title_, V(A.Idle_)}, {A.x_, FVal(60.)}, {A.y_, FVal(60.)}}), Obj({{A.id_, V(A.used_)}, {A.title_, V(A.Used_)}, {A.x_, FVal(360.)}, {A.y_, FVal(60.)}})})}, {A.starts_, V(A.idle_)}, {A.parts_, Arr({Obj({{A.id_, V(A.body_)}, {A.title_, V(A.Body_)}, {A.x_, FVal(50.)}, {A.y_, FVal(50.)}})})}, {A.verbs_, Arr({Obj({{A.id_, V(A.use_)}, {A.title_, V(A.Use_)}, {A.part_, V(A.body_)}, {A.from_, Arr({V(A.idle_)})}, {A.to_, V(A.used_)}, {A.key_, V(A.E_)}, {A.gesture_, V(A.tap_)}, {A.do_, NewArr()}})})}, {A.slots_, FVal(1.)}, {A.reach_, FVal(2.)}, {A.desk_, Obj({{A.art_, V(A.bench_)}, {A.shelf_, V(A.Objects_)}})}});
}

/* line, line 3766 */
static FVal F_line_22(const FCall& C)
{
	const FVal& r_ = C[0];
	return Cat({Do(F_plural, {FVal(LenN(Get(r_, A.states_))), V(A.state_)}), V(K[1588]), Do(F_plural, {FVal(LenN(Get(r_, A.verbs_))), V(A.verb_)})});
}

/* line 3767 */
static FVal F_fn_604(const FCall& C)
{
	const FVal& v_ = C[0];
	const FVal& i_ = C[1];
	return FArrB().Spread(Do(F_condRefs, {Get(v_, A.when_), Cat({V(K[1942]), i_, V(K[1943])}), NewArr()})).Spread(Do(F_planRefs, {Get(v_, A.do_), Cat({V(K[1942]), i_, V(K[1846])}), NewArr()})).Spread(Do(F_planRefs, {Get(v_, A.fails_), Cat({V(K[1942]), i_, V(K[1944])}), NewArr()})).End();
}

/* refs, line 3767 */
static FVal F_refs_20(const FCall& C)
{
	const FVal& r_ = C[0];
	return FArrB().Spread(Send(Get(r_, A.verbs_), A.flatMap_, {Fn(F_fn_604, nullptr)})).Spread((Truthy(Get(r_, A.stock_)) ? Arr({Obj({{A.path_, V(K[1945])}, {A.kind_, V(A.item_)}, {A.id_, Get(Get(r_, A.stock_), A.item_)}})}) : NewArr())).End();
}

/* line 3768 */
static FVal F_fn_605(const FCall& C)
{
	const FVal& s_ = C[0];
	return Get(s_, A.id_);
}

/* line 3768 */
static FVal F_fn_606(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& f_ = C[0];
	return Send(P0->V[2], A.has_, {f_});
}

/* line 3768 */
static FVal F_fn_608(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& f_ = C[0];
	return Send(Get(P0->V[0], A.from_), A.includes_, {f_});
}

/* line 3768 */
static FVal F_fn_607(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E1992 = NewEnv(P0, 1);
	E1992->V[0] = C[0];
	const FVal& i_ = C[1];
	if ((Is(Get(E1992->V[0], A.gesture_), A.hold_) && !Truthy(Get(E1992->V[0], A.seconds_))))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1942]), i_, V(K[1647])})}, {A.msg_, Cat({V(K[47]), Get(E1992->V[0], A.title_), V(K[1948])})}})});
	}
	for (FIter Q1(Get(P0->V[0], A.verbs_)); Q1.Next();)
	{
		FVal w_ = Q1.Value;
		{
			if (((((((((!Same(w_, E1992->V[0])) && (Same(Get(w_, A.key_), Get(E1992->V[0], A.key_)))) && (Same(Get(w_, A.part_), Get(E1992->V[0], A.part_)))) && (Same(Get(w_, A.gesture_), Get(E1992->V[0], A.gesture_)))) && Truthy(Send(Get(w_, A.from_), A.some_, {Fn(F_fn_608, E1992)}))) && (Lt(Get(w_, A.id_), Get(E1992->V[0], A.id_)))) && !Truthy(Get(w_, A.when_))) && !Truthy(Get(E1992->V[0], A.when_))))
			{
				Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1942]), i_, V(K[1949])})}, {A.msg_, Cat({V(K[47]), Get(E1992->V[0], A.title_), V(K[1950]), Get(w_, A.title_), V(K[1951])})}})});
			}
		}
	}
	return FVal();
}

/* issues, line 3768 */
static FVal F_issues_19(const FCall& C)
{
	FEnvPtr E1984 = NewEnv(nullptr, 3);
	E1984->V[0] = C[0];
	E1984->V[1] = NewArr();
	FVal ids_ = Send(Get(E1984->V[0], A.states_), A.map_, {Fn(F_fn_605, E1984)});
	E1984->V[2] = NewSet(Arr({Get(E1984->V[0], A.starts_)}));
	{
		double k_ = 0.;
		for (; (k_ < 20.); void((k_++)))
		{
			for (FIter Q1(Get(E1984->V[0], A.verbs_)); Q1.Next();)
			{
				FVal v_ = Q1.Value;
				{
					if (Truthy(Send(Get(v_, A.from_), A.some_, {Fn(F_fn_606, E1984)})))
					{
						if (Truthy(Get(v_, A.to_)))
						{
							Send(E1984->V[2], A.add_, {Get(v_, A.to_)});
						}
						if (Truthy(Get(v_, A.empty_)))
						{
							Send(E1984->V[2], A.add_, {Get(v_, A.empty_)});
						}
						if (Truthy(Get(v_, A.pair_)))
						{
							for (FIter Q2(ids_); Q2.Next();)
							{
								FVal q_ = Q2.Value;
								{
									if (!Truthy(Send(Get(v_, A.from_), A.includes_, {q_})))
									{
										Send(E1984->V[2], A.add_, {q_});
									}
								}
							}
						}
					}
				}
			}
		}
	}
	if (!Truthy(Send(ids_, A.includes_, {Get(E1984->V[0], A.starts_)})))
	{
		Send(E1984->V[1], A.push_, {Obj({{A.path_, V(A.starts_)}, {A.msg_, V(K[1946])}})});
	}
	for (FIter Q3(Get(E1984->V[0], A.states_)); Q3.Next();)
	{
		FVal s_ = Q3.Value;
		{
			if (!Truthy(Send(E1984->V[2], A.has_, {Get(s_, A.id_)})))
			{
				Send(E1984->V[1], A.push_, {Obj({{A.path_, V(A.states_)}, {A.msg_, Cat({V(K[1947]), Get(s_, A.title_), V(K[34])})}, {A.level_, V(A.warning_)}})});
			}
		}
	}
	Send(Get(E1984->V[0], A.verbs_), A.forEach_, {Fn(F_fn_607, E1984)});
	return E1984->V[1];
}

/* line 3774 */
static FVal F_fn_609(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.in_), P0->V[0])));
}

/* kidsOf, line 3774 */
FVal F_kidsOf(const FCall& C)
{
	FEnvPtr E1995 = NewEnv(nullptr, 1);
	const FVal& r_ = C[0];
	E1995->V[0] = C[1];
	return Send(Get(r_, A.phases_), A.filter_, {Fn(F_fn_609, E1995)});
}

/* waysOf, line 3776 */
FVal F_waysOf(const FCall& C)
{
	const FVal& p_ = C[0];
	return ((Is(Get(p_, A.kind_), A.end_) || Truthy(Get(p_, A.in_))) ? NewArr() : FArrB().Add(V(A.done_)).Spread((Is(Get(p_, A.kind_), A.gather_) ? NewArr() : Arr({V(A.failed_)}))).Spread((Truthy(Get(p_, A.seconds_)) ? Arr({V(A.expired_)}) : NewArr())).End());
}

/* group, line 3778 */
static FVal F_group_25(const FCall& C)
{
	FVal T1, T2;
	const FVal& r_ = C[0];
	return (T2 = (T1 = Get(r_, A.desk_), IsNil(T1) ? FVal() : Get(T1, A.shelf_)), Truthy(T2) ? T2 : V(A.Runs_));
}

/* make, line 3779 */
static FVal F_make_23(const FCall& C)
{
	FVal T1, T2;
	return Obj({{A.description_, V(K[5])}, {A.least_, FVal(1.)}, {A.lives_, FVal(1.)}, {A.loses_, V(A.all_)}, {A.grace_, FVal(60.)}, {A.seats_, Arr({Obj({{A.id_, V(A.one_)}, {A.title_, V(K[1960])}, {A.who_, (T1 = GetAt(Do(F_people, {}), 0.), IsNil(T1) ? V(K[5]) : T1)}}), Obj({{A.id_, V(A.two_)}, {A.title_, V(K[1961])}, {A.who_, (T2 = GetAt(Do(F_people, {}), 1.), IsNil(T2) ? V(K[5]) : T2)}})})}, {A.starts_, V(A.meet_)}, {A.phases_, Arr({Obj({{A.id_, V(A.meet_)}, {A.kind_, V(A.gather_)}, {A.title_, V(K[1952])}, {A.seconds_, FVal(45.)}, {A.x_, FVal(0.)}, {A.y_, FVal(80.)}}), Obj({{A.id_, V(A.goal_)}, {A.kind_, V(A.work_)}, {A.title_, V(K[1962])}, {A.event_, V(K[5])}, {A.count_, FVal(1.)}, {A.seconds_, FVal(180.)}, {A.x_, FVal(260.)}, {A.y_, FVal(80.)}}), Obj({{A.id_, V(A.home_)}, {A.kind_, V(A.end_)}, {A.title_, V(A.Home_)}, {A.result_, V(A.success_)}, {A.gives_, NewArr()}, {A.x_, FVal(540.)}, {A.y_, FVal(20.)}}), Obj({{A.id_, V(A.lost_)}, {A.kind_, V(A.end_)}, {A.title_, V(A.Lost_)}, {A.result_, V(A.failure_)}, {A.x_, FVal(540.)}, {A.y_, FVal(190.)}})})}, {A.edges_, Arr({Obj({{A.id_, V(A.e1_)}, {A.from_, V(A.meet_)}, {A.to_, V(A.goal_)}, {A.on_, V(A.done_)}}), Obj({{A.id_, V(A.e2_)}, {A.from_, V(A.goal_)}, {A.to_, V(A.home_)}, {A.on_, V(A.done_)}}), Obj({{A.id_, V(A.e3_)}, {A.from_, V(A.goal_)}, {A.to_, V(A.lost_)}, {A.on_, V(A.failed_)}})})}, {A.desk_, Obj({{A.art_, V(A.map_)}, {A.shelf_, V(A.Runs_)}})}});
}

/* line 3780 */
static FVal F_fn_610(const FCall& C)
{
	const FVal& p_ = C[0];
	return FVal(!Is(Get(p_, A.kind_), A.end_));
}

/* line, line 3780 */
static FVal F_line_23(const FCall& C)
{
	const FVal& r_ = C[0];
	return Cat({Do(F_plural, {FVal(LenN(Send(Get(r_, A.phases_), A.filter_, {Fn(F_fn_610, nullptr)}))), V(A.phase_)}), V(K[1588]), Get(r_, A.least_), V(K[1212]), Do(F_plural, {FVal(LenN(Get(r_, A.seats_))), V(A.seat_)})});
}

/* line 3781 */
static FVal F_fn_611(const FCall& C)
{
	FVal T1;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	return FArrB().Spread(Do(F_one, {Cat({V(K[1963]), i_, V(K[1964])}), V(A.place_), Get(p_, A.place_), FVal(true)})).Spread(Do(F_one, {Cat({V(K[1963]), i_, V(K[1801])}), V(A.event_), Get(p_, A.event_), FVal(true)})).Spread(Do(F_subjectRef, {Cat({V(K[1963]), i_, V(K[1802])}), Get(p_, A.event_), Get(p_, A.subject_)})).Spread(Do(F_one, {Cat({V(K[1963]), i_, V(K[1965])}), V(A.quest_), Get(p_, A.quest_), FVal(true)})).Spread(Do(F_one, {Cat({V(K[1963]), i_, V(K[1966])}), V(A.director_), Get(p_, A.encounter_), FVal(true)})).Spread(Do(F_one, {Cat({V(K[1963]), i_, V(K[1967])}), V(A.item_), (T1 = Get(p_, A.finds_), IsNil(T1) ? FVal() : Get(T1, A.item_)), FVal(true)})).Spread(Do(F_planRefs, {Get(p_, A.gives_), Cat({V(K[1963]), i_, V(K[1968])}), NewArr()})).End();
}

/* refs, line 3781 */
static FVal F_refs_21(const FCall& C)
{
	const FVal& r_ = C[0];
	return Send(Get(r_, A.phases_), A.flatMap_, {Fn(F_fn_611, nullptr)});
}

/* line 3783 */
static FVal F_fn_612(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	return FVal((Same(Get(p_, A.id_), P0->V[0])));
}

/* ix, line 3783 */
static FVal F_ix_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2005 = NewEnv(P0, 1);
	E2005->V[0] = C[0];
	return Send(Get(P0->V[0], A.phases_), A.findIndex_, {Fn(F_fn_612, E2005)});
}

/* line 3783 */
static FVal F_fn_613(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((Same(Get(e_, A.from_), P0->V[0])));
}

/* out, line 3783 */
static FVal F_out_5(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2007 = NewEnv(P0, 1);
	E2007->V[0] = C[0];
	return Send(Get(P0->V[0], A.edges_), A.filter_, {Fn(F_fn_613, E2007)});
}

/* line 3787 */
static FVal F_fn_614(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& id_ = C[0];
	return FVal(Is((T1 = Get(P0->V[0], A.phases_), (T2 = GetAt(T1, Call(P0->V[2], {id_})), IsNil(T2) ? FVal() : Get(T2, A.result_))), A.success_));
}

/* line 3793 */
static FVal F_fn_616(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	return FVal((Same(Get(e_, A.on_), P0->V[0])));
}

/* line 3793 */
static FVal F_fn_617(const FCall& C)
{
	const FVal& e_ = C[0];
	return FVal(Is(Get(e_, A.on_), A.failed_));
}

/* line 3788 */
static FVal F_fn_615(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& p_ = C[0];
	const FVal& i_ = C[1];
	if ((((Is(Get(p_, A.kind_), A.work_) && !Truthy(Get(p_, A.event_))) && !Truthy(Get(p_, A.quest_))) && !Truthy(Get(p_, A.encounter_))))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1963]), i_, V(K[1801])})}, {A.msg_, Cat({V(K[1973]), Get(p_, A.title_), V(K[1974])})}, {A.level_, V(A.warning_)}})});
	}
	if (Truthy(Get(p_, A.in_)))
	{
		return FVal();
	}
	if (!Truthy(Send(P0->V[3], A.has_, {Get(p_, A.id_)})))
	{
		Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1963]), i_})}, {A.msg_, Cat({V(K[1975]), Get(p_, A.title_), V(K[34])})}, {A.level_, V(A.warning_)}})});
	}
	if (Is(Get(p_, A.kind_), A.fork_))
	{
		double n_ = LenN(Do(F_kidsOf, {P0->V[0], Get(p_, A.id_)}));
		if (!Truthy(n_))
		{
			Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1963]), i_})}, {A.msg_, Cat({V(K[47]), Get(p_, A.title_), V(K[1976])})}})});
		}
		else
		{
			if ((Gt(Get(p_, A.need_), n_)))
			{
				Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1963]), i_, V(K[1977])})}, {A.msg_, Cat({V(K[47]), Get(p_, A.title_), V(K[1978]), Get(p_, A.need_), V(K[1542]), FVal(n_), V(K[1979])})}})});
			}
		}
	}
	if (!Is(Get(p_, A.kind_), A.end_))
	{
		for (FIter Q1(Do(F_waysOf, {p_})); Q1.Next();)
		{
			FEnvPtr E2014 = NewEnv(P0, 1);
			E2014->V[0] = Q1.Value;
			{
				if (((!(Is(Get(p_, A.kind_), A.gather_) && Is(E2014->V[0], A.expired_)) && !Truthy(Send(Call(P0->V[4], {Get(p_, A.id_)}), A.some_, {Fn(F_fn_616, E2014)}))) && !(Is(E2014->V[0], A.expired_) && Truthy(Send(Call(P0->V[4], {Get(p_, A.id_)}), A.some_, {Fn(F_fn_617, E2014)})))))
				{
					Send(P0->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1963]), i_})}, {A.msg_, Cat({V(K[47]), Get(p_, A.title_), V(K[1980]), Send(GetAt(GetAt(P->ENDS_, E2014->V[0]), 0.), A.toLowerCase_, {}), V(K[10])})}, {A.level_, (Is(E2014->V[0], A.done_) ? V(A.error_) : V(A.warning_))}})});
				}
			}
		}
	}
	return FVal();
}

/* walk, line 3795 */
static FVal F_walk_8(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& id_ = C[0];
	const FVal& path_ = C[1];
	if (Truthy(Send(path_, A.includes_, {id_})))
	{
		return Send(path_, A.slice_, {Send(path_, A.indexOf_, {id_})});
	}
	for (FIter Q1(Call(P0->V[4], {id_})); Q1.Next();)
	{
		FVal e_ = Q1.Value;
		FVal c_ = Call(P0->V[5], {Get(e_, A.to_), FArrB().Spread(path_).Add(id_).End()});
		if (Truthy(c_))
		{
			return c_;
		}
	}
	return Null;
}

/* line 3796 */
static FVal F_fn_618(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	const FVal& id_ = C[0];
	return (T1 = Get(P0->V[0], A.phases_), (T2 = GetAt(T1, Call(P0->V[2], {id_})), IsNil(T2) ? FVal() : Get(T2, A.title_)));
}

/* issues, line 3782 */
static FVal F_issues_20(const FCall& C)
{
	FEnvPtr E2004 = NewEnv(nullptr, 6);
	E2004->V[0] = C[0];
	E2004->V[1] = NewArr();
	E2004->V[2] = Fn(F_ix_1, E2004);
	E2004->V[3] = NewSet(Arr({Get(E2004->V[0], A.starts_)}));
	E2004->V[4] = Fn(F_out_5, E2004);
	if ((Lt(Call(E2004->V[2], {Get(E2004->V[0], A.starts_)}), 0.)))
	{
		Send(E2004->V[1], A.push_, {Obj({{A.path_, V(A.starts_)}, {A.msg_, V(K[1969])}})});
	}
	{
		double k_ = 0.;
		for (; (k_ < LenN(Get(E2004->V[0], A.phases_))); void((k_++)))
		{
			for (FIter Q1(Get(E2004->V[0], A.edges_)); Q1.Next();)
			{
				FVal e_ = Q1.Value;
				{
					if (Truthy(Send(E2004->V[3], A.has_, {Get(e_, A.from_)})))
					{
						Send(E2004->V[3], A.add_, {Get(e_, A.to_)});
					}
				}
			}
		}
	}
	if ((Gt(Get(E2004->V[0], A.least_), LenN(Get(E2004->V[0], A.seats_)))))
	{
		Send(E2004->V[1], A.push_, {Obj({{A.path_, V(A.least_)}, {A.msg_, Cat({V(K[1970]), Get(E2004->V[0], A.least_), V(K[1971]), Do(F_plural, {FVal(LenN(Get(E2004->V[0], A.seats_))), V(A.seat_)}), V(K[10])})}})});
	}
	if (!Truthy(Send(FArrB().Spread(E2004->V[3]).End(), A.some_, {Fn(F_fn_614, E2004)})))
	{
		Send(E2004->V[1], A.push_, {Obj({{A.path_, V(A.phases_)}, {A.msg_, V(K[1972])}})});
	}
	Send(Get(E2004->V[0], A.phases_), A.forEach_, {Fn(F_fn_615, E2004)});
	E2004->V[5] = Fn(F_walk_8, E2004);
	FVal loop_ = Call(E2004->V[5], {Get(E2004->V[0], A.starts_), NewArr()});
	if (Truthy(loop_))
	{
		Send(E2004->V[1], A.push_, {Obj({{A.path_, Cat({V(K[1963]), Call(E2004->V[2], {GetAt(loop_, 0.)})})}, {A.msg_, Cat({V(K[1981]), Send(Send(loop_, A.map_, {Fn(F_fn_618, E2004)}), A.join_, {V(K[1465])}), V(K[1982])})}})});
	}
	return E2004->V[1];
}

/* group, line 3801 */
static FVal F_group_26(const FCall& C)
{
	return V(A.Sites_);
}

/* make, line 3802 */
static FVal F_make_24(const FCall& C)
{
	return Obj({{A.description_, V(K[5])}, {A.walk_, FVal(0.5)}, {A.places_, Arr({Obj({{A.id_, V(A.home_)}, {A.title_, V(A.Homes_)}, {A.art_, V(A.bed_)}, {A.room_, FVal(9.)}, {A.x_, FVal(18.)}, {A.y_, FVal(30.)}}), Obj({{A.id_, V(A.work_)}, {A.title_, V(A.Workshop_)}, {A.art_, V(A.hammer_)}, {A.room_, FVal(1.)}, {A.x_, FVal(70.)}, {A.y_, FVal(26.)}})})}, {A.people_, Arr({Obj({{A.id_, V(A.one_)}, {A.title_, V(K[1983])}, {A.face_, GetAt(Keys(P->FACES_), 0.)}, {A.job_, V(A.Worker_)}, {A.wage_, FVal(10.)}, {A.duties_, Arr({Obj({{A.place_, V(A.home_)}, {A.from_, FVal(0.)}, {A.to_, FVal(420.)}}), Obj({{A.place_, V(A.work_)}, {A.from_, FVal(480.)}, {A.to_, FVal(960.)}}), Obj({{A.place_, V(A.home_)}, {A.from_, FVal(1320.)}, {A.to_, FVal(1440.)}})})}, {A.free_, Arr({Obj({{A.place_, V(A.home_)}, {A.weight_, FVal(1.)}, {A.takes_, FVal(60.)}})})}})})}, {A.line_, Obj({{A.makes_, V(K[5])}, {A.at_, V(A.work_)}, {A.every_, FVal(3.)}, {A.holds_, FVal(40.)}})}, {A.desk_, Obj({{A.art_, V(A.hammer_)}})}});
}

/* line, line 3803 */
static FVal F_line_24(const FCall& C)
{
	const FVal& r_ = C[0];
	return Cat({Do(F_plural, {FVal(LenN(Get(r_, A.people_))), V(A.person_), V(A.people_)}), V(K[1588]), Do(F_plural, {FVal(LenN(Get(r_, A.places_))), V(A.place_)})});
}

/* refs, line 3804 */
static FVal F_refs_22(const FCall& C)
{
	FVal T1;
	const FVal& r_ = C[0];
	return FArrB().Spread(Do(F_one, {V(K[1984]), V(A.item_), (T1 = Get(r_, A.line_), IsNil(T1) ? FVal() : Get(T1, A.makes_)), FVal(true)})).End();
}

/* line 3805 */
static FVal F_fn_619(const FCall& C)
{
	const FVal& p_ = C[0];
	return Get(p_, A.id_);
}

/* line 3805 */
static FVal F_fn_621(const FCall& C)
{
	const FVal& x_ = C[0];
	const FVal& y_ = C[1];
	return FVal((Num(Get(x_, A.from_)) - Num(Get(y_, A.from_))));
}

/* line 3805 */
static FVal F_fn_622(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	const FVal& k_ = C[1];
	if (!Truthy(Send(P1->V[1], A.includes_, {Get(q_, A.place_)})))
	{
		Send(P1->V[0], A.push_, {Obj({{A.path_, Cat({V(K[1985]), P0->V[1], V(K[1986])})}, {A.msg_, Cat({Get(P0->V[0], A.title_), V(K[1987])})}})});
	}
	if ((Truthy(k_) && (Gt(Get(GetAt(P0->V[2], (Num(k_) - 1.)), A.to_), Get(q_, A.from_)))))
	{
		Send(P1->V[0], A.push_, {Obj({{A.path_, Cat({V(K[1985]), P0->V[1], V(K[1986])})}, {A.msg_, Cat({Get(P0->V[0], A.title_), V(K[1988]), Do(F_clock, {Get(q_, A.from_)}), V(K[10])})}})});
	}
	return FVal();
}

/* line 3805 */
static FVal F_fn_623(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& q_ = C[0];
	if (!Truthy(Send(P1->V[1], A.includes_, {Get(q_, A.place_)})))
	{
		Send(P1->V[0], A.push_, {Obj({{A.path_, Cat({V(K[1985]), P0->V[1], V(K[1989])})}, {A.msg_, Cat({Get(P0->V[0], A.title_), V(K[1990])})}})});
	}
	return FVal();
}

/* line 3805 */
static FVal F_fn_620(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2027 = NewEnv(P0, 3);
	E2027->V[0] = C[0];
	E2027->V[1] = C[1];
	E2027->V[2] = Send(FArrB().Spread(Get(E2027->V[0], A.duties_)).End(), A.sort_, {Fn(F_fn_621, E2027)});
	Send(E2027->V[2], A.forEach_, {Fn(F_fn_622, E2027)});
	Send(Get(E2027->V[0], A.free_), A.forEach_, {Fn(F_fn_623, E2027)});
	return FVal();
}

/* line 3805 */
static FVal F_fn_625(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	const FVal& d_ = C[0];
	return FVal((((Same(Get(d_, A.place_), Get(P1->V[0], A.id_))) && (Ge(P0->V[0], Get(d_, A.from_)))) && (Lt(P0->V[0], Get(d_, A.to_)))));
}

/* line 3805 */
static FVal F_fn_624(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& a_ = C[0];
	return Send(Get(a_, A.duties_), A.some_, {Fn(F_fn_625, P0)});
}

/* line 3805 */
static FVal F_fn_626(const FCall& C)
{
	const FVal& a_ = C[0];
	return Get(a_, A.title_);
}

/* issues, line 3805 */
static FVal F_issues_21(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E2025 = NewEnv(nullptr, 2);
	const FVal& r_ = C[0];
	E2025->V[0] = NewArr();
	E2025->V[1] = Send(Get(r_, A.places_), A.map_, {Fn(F_fn_619, E2025)});
	Send(Get(r_, A.people_), A.forEach_, {Fn(F_fn_620, E2025)});
	for (FIter Q1(Get(r_, A.places_)); Q1.Next();)
	{
		FVal p_ = Q1.Value;
		{
			if ((Same((T1 = Get(p_, A.opens_), Truthy(T1) ? T1 : FVal(0.)), (T2 = Get(p_, A.closes_), IsNil(T2) ? FVal(1440.) : T2))))
			{
				Send(E2025->V[0], A.push_, {Obj({{A.path_, Cat({V(K[1842]), Send(Get(r_, A.places_), A.indexOf_, {p_}), V(K[1991])})}, {A.msg_, Cat({Get(p_, A.title_), V(K[1992])})}})});
			}
		}
	}
	for (FIter Q2(Get(r_, A.places_)); Q2.Next();)
	{
		FEnvPtr E2032 = NewEnv(E2025, 1);
		E2032->V[0] = Q2.Value;
		{
			{
				FEnvPtr E2033 = NewEnv(E2032, 1);
				E2033->V[0] = FVal(0.);
				for (; (Lt(E2033->V[0], 1440.)); E2033 = CopyEnv(E2033), void((E2033->V[0] = (Add(E2033->V[0], FVal(30.))))))
				{
					FVal n_ = Send(Get(r_, A.people_), A.filter_, {Fn(F_fn_624, E2033)});
					if ((Gt(LenN(n_), Get(E2032->V[0], A.room_))))
					{
						Send(E2025->V[0], A.push_, {Obj({{A.path_, Cat({V(K[1842]), Send(Get(r_, A.places_), A.indexOf_, {E2032->V[0]}), V(K[1993])})}, {A.level_, V(A.warning_)}, {A.msg_, Cat({Get(E2032->V[0], A.title_), V(K[1994]), Get(E2032->V[0], A.room_), V(K[1995]), Send(Send(n_, A.map_, {Fn(F_fn_626, E2033)}), A.join_, {V(K[213])}), V(K[1996]), Do(F_clock, {E2033->V[0]}), V(K[10])})}})});
						break;
					}
				}
			}
		}
	}
	return E2025->V[0];
}

/* RecArt, line 3821 */
FVal F_RecArt(const FCall& C)
{
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15, T16, T17, T18, T19, T20, T21, T22;
	const FVal Q1 = C[0];
	FVal kind_ = Get(Q1, A.kind_);
	FVal r_ = Get(Q1, A.r_);
	FVal size_ = Get(Q1, A.size_);
	if (IsUndef(size_)) size_ = FVal(24.);
	FVal d_ = (T2 = (T1 = r_, IsNil(T1) ? FVal() : Get(T1, A.desk_)), Truthy(T2) ? T2 : NewObj());
	if (((Truthy(P->HOST_) && Truthy((T3 = r_, IsNil(T3) ? FVal() : Get(T3, A.icon_)))) && Truthy(Send(P->HOST_, A.hasAsset_, {Get(r_, A.icon_)}))))
	{
		return Do(F_html, {Tpl(85), Get(r_, A.icon_), size_, size_});
	}
	if (Is(kind_, A.set_))
	{
		return (Truthy(Get(d_, A.face_)) ? Do(F_html, {Tpl(86), P->Face_, Get(d_, A.face_), size_, FVal(false)}) : Do(F_icon, {(T5 = (T4 = Call(P->ownerIcon_, {r_}), IsNil(T4) ? FVal() : GetAt(T4, FVal(0.))), Truthy(T5) ? T5 : V(A.user_))}));
	}
	if (Is(kind_, A.attribute_))
	{
		return Do(F_html, {Tpl(87), Cat({V(K[2002]), (T6 = GetAt(Obj({{A.Vitals_, V(K[2003])}, {A.Body_, V(K[2004])}, {A.Mind_, V(K[1786])}, {A.Work_, V(K[1897])}, {A.Standing_, V(K[387])}}), Get(d_, A.group_)), Truthy(T6) ? T6 : V(K[437]))}), Do(F_icon, {(T8 = (T7 = Call(P->attrIcon_, {r_}), IsNil(T7) ? FVal() : GetAt(T7, FVal(0.))), Truthy(T8) ? T8 : (Is((T9 = r_, IsNil(T9) ? FVal() : Get(T9, A.kind_)), A.pool_) ? V(A.heart_) : V(A.sliders_))), ((Lt(size_, 20.)) ? V(A.s_) : V(K[5]))})});
	}
	if (Is(kind_, A.dialogue_))
	{
		FVal f_ = (T12 = GetAt(Values((T11 = (T10 = r_, IsNil(T10) ? FVal() : Get(T10, A.speakers_)), Truthy(T11) ? T11 : NewObj())), FVal(0.)), IsNil(T12) ? FVal() : Get(T12, A.face_));
		return (Truthy(f_) ? Do(F_html, {Tpl(88), P->Face_, f_, size_, FVal(false)}) : Do(F_icon, {V(A.speech_)}));
	}
	if (Is(kind_, A.recipe_))
	{
		FVal m_ = Do(F_rec, {V(A.item_), (T13 = r_, IsNil(T13) ? FVal() : (T14 = Get(T13, A.makes_), IsNil(T14) ? FVal() : (T15 = GetAt(T14, FVal(0.)), IsNil(T15) ? FVal() : Get(T15, A.item_))))});
		return (Truthy(m_) ? Do(F_html, {Tpl(89), P->RecArt_, m_, size_}) : Do(F_icon, {V(A.flask_)}));
	}
	if (Truthy(Get(d_, A.glyph_)))
	{
		return Do(F_html, {Tpl(90), P->Tile_, Get(d_, A.glyph_), Get(d_, A.tone_), size_});
	}
	if (Truthy(Get(d_, A.art_)))
	{
		return Do(F_html, {Tpl(91), P->Art_, Get(d_, A.art_), size_});
	}
	if (((Is(kind_, A.item_) || Is(kind_, A.loot_)) || Is(kind_, A.object_)))
	{
		FVal a_ = Do(F_guessArt, {r_});
		return (Truthy(a_) ? Do(F_html, {Tpl(92), P->Art_, a_, size_}) : Do(F_html, {Tpl(93), Obj({{A.width_, (Add(size_, V(A.px_)))}, {A.height_, (Add(size_, V(A.px_)))}, {A.fontSize_, (Add(FVal((Num(size_) * 0.5)), V(A.px_)))}, {K[2009], FVal((Mod(Num(Do(F_hash32, {ToText((T18 = r_, IsNil(T18) ? FVal() : Get(T18, A.id_)))})), 360.)))}}), Send(GetAt((T20 = (T19 = r_, IsNil(T19) ? FVal() : Get(T19, A.title_)), Truthy(T20) ? T20 : V(K[1467])), 0.), A.toUpperCase_, {})}));
	}
	if (((Is(kind_, A.effect_) || Is(kind_, A.use_)) || Is(kind_, A.modifier_)))
	{
		const FVal Q2 = Do(F_guessGlyph, {r_});
		const FVal Q3 = AsList(Q2);
		FVal g_ = ItemAt(Q3, 0);
		FVal t_ = ItemAt(Q3, 1);
		return Do(F_html, {Tpl(94), P->Tile_, g_, t_, size_});
	}
	if (Truthy(Send(Arr({V(A.quest_), V(A.track_), V(A.scenario_), V(A.site_), V(A.director_), V(A.action_)}), A.includes_, {kind_})))
	{
		FVal a_ = Do(F_guessArt, {r_});
		if (Truthy(a_))
		{
			return Do(F_html, {Tpl(95), P->Art_, a_, size_});
		}
	}
	return Do(F_icon, {(T22 = (T21 = GetAt(P->KINDS_, kind_), IsNil(T21) ? FVal() : Get(T21, A.icon_)), Truthy(T22) ? T22 : V(A.box_))});
}

/* RecordCard, line 3835 */
FVal F_RecordCard(const FCall& C)
{
	FVal T1;
	const FVal Q1 = C[0];
	FVal kind_ = Get(Q1, A.kind_);
	FVal id_ = Get(Q1, A.id_);
	FVal r_ = Do(F_rec, {kind_, id_});
	FVal k_ = GetAt(P->KINDS_, kind_);
	if (!Truthy(r_))
	{
		return Do(F_html, {Tpl(96), (T1 = k_, IsNil(T1) ? FVal() : Get(T1, A.one_)), id_});
	}
	FVal text_ = (Is(kind_, A.effect_) ? Do(F_effectSay, {r_}) : Get(r_, A.description_));
	double uses_ = LenN(Do(F_usesOf, {kind_, id_}));
	return Do(F_html, {Tpl(97), P->RecArt_, kind_, r_, FVal(32.), Get(r_, A.title_), Do(F_title, {Get(k_, A.one_)}), (Truthy(Send(k_, A.line_, {r_})) ? (Add(V(K[1588]), Send(k_, A.line_, {r_}))) : V(K[5])), (Truthy(text_) ? Do(F_html, {Tpl(98), text_}) : text_), id_, (Truthy(uses_) ? (Add(V(K[2020]), Do(F_plural, {FVal(uses_), V(A.time_)}))) : V(K[2021]))});
}

/* pick, line 3842 */
static FVal F_pick_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1;
	const FVal& e_ = C[0];
	return Do(F_pickRecord, {(T1 = Send(Get(e_, A.currentTarget_), A.closest_, {V(K[2022])}), Truthy(T1) ? T1 : Get(e_, A.currentTarget_)), Obj({{A.kind_, P0->V[0]}, {A.value_, P0->V[1]}, {A.set_, P0->V[2]}, {A.optional_, P0->V[3]}, {A.filter_, P0->V[4]}, {A.create_, P0->V[5]}})});
}

/* line 3843 */
static FVal F_fn_627(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& __ = C[0];
	const FVal& x_ = C[1];
	return Call(P0->V[2], {x_});
}

/* line 3845 */
static FVal F_fn_628(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return (Truthy(P0->V[6]) ? Do(F_go, {P0->V[0], P0->V[1]}) : (Truthy(P0->V[2]) ? Do(F_pickRecord, {Null, Obj({{A.kind_, P0->V[0]}, {A.value_, P0->V[1]}, {A.set_, P0->V[2]}, {A.optional_, P0->V[3]}, {A.filter_, P0->V[4]}})}) : P0->V[2]));
}

/* Ref, line 3841 */
FVal F_Ref(const FCall& C)
{
	FVal T1, T2;
	FEnvPtr E2056 = NewEnv(nullptr, 7);
	const FVal Q1 = C[0];
	E2056->V[0] = Get(Q1, A.kind_);
	E2056->V[1] = Get(Q1, A.id_);
	E2056->V[2] = Get(Q1, A.set_);
	E2056->V[3] = Get(Q1, A.optional_);
	E2056->V[4] = Get(Q1, A.filter_);
	FVal wide_ = Get(Q1, A.wide_);
	FVal label_ = Get(Q1, A.label_);
	E2056->V[5] = Get(Q1, A.create_);
	if (IsUndef(E2056->V[5])) E2056->V[5] = FVal(true);
	E2056->V[6] = (Truthy(E2056->V[1]) ? Do(F_rec, {E2056->V[0], E2056->V[1]}) : E2056->V[1]);
	FVal k_ = GetAt(P->KINDS_, E2056->V[0]);
	FVal pick_ = Fn(F_pick_2, E2056);
	FVal drop_ = (Truthy(E2056->V[2]) ? Do(F_dropFor, {Arr({E2056->V[0]}), Fn(F_fn_627, E2056)}) : NewObj());
	if (!Truthy(E2056->V[1]))
	{
		return Do(F_html, {Tpl(99), Do(F_cx, {V(K[2024]), (Truthy(wide_) ? V(A.wide_) : wide_)}), Get(k_, A.mod_), label_, drop_, (Truthy(E2056->V[2]) ? pick_ : E2056->V[2]), (Truthy(E2056->V[2]) ? Do(F_icon, {V(A.plus_), V(A.s_)}) : Null), (Truthy(E2056->V[2]) ? (Add((Add(V(K[1201]), (Truthy(Send(Rx(22), A.test_, {Get(k_, A.one_)})) ? V(K[1202]) : V(K[1203])))), Get(k_, A.one_))) : V(A.None_))});
	}
	return Do(F_html, {Tpl(100), Do(F_cx, {V(K[2029]), (!Truthy(E2056->V[6]) ? V(A.gone_) : FVal(false)), (Truthy(wide_) ? V(A.wide_) : wide_)}), Get(k_, A.mod_), (Add((Add(E2056->V[0], V(K[31]))), E2056->V[1])), drop_, FVal((Truthy(E2056->V[2]) ? 2. : 8.)), Cat({(Truthy(label_) ? (Add(label_, V(K[456]))) : V(K[5])), V(K[2030]), (T2 = (T1 = E2056->V[6], IsNil(T1) ? FVal() : Get(T1, A.title_)), Truthy(T2) ? T2 : E2056->V[1])}), Fn(F_fn_628, E2056), P->RecArt_, E2056->V[0], E2056->V[6], FVal(17.), (Truthy(E2056->V[6]) ? Get(E2056->V[6], A.title_) : E2056->V[1]), (Truthy(E2056->V[2]) ? Do(F_html, {Tpl(101), (Add(V(K[2033]), (Truthy(label_) ? label_ : Get(k_, A.one_)))), pick_, Do(F_icon, {V(A.down_), V(A.s_)})}) : E2056->V[2])});
}

/* line 3848 */
static FVal F_fn_629(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = C[0];
	FVal close_ = Get(Q1, A.close_);
	return Do(F_html, {Tpl(102), P->RecordPick_, P0->V[0], close_});
}

/* pickRecord, line 3847 */
FVal F_pickRecord(const FCall& C)
{
	FEnvPtr E2060 = NewEnv(nullptr, 1);
	const FVal& anchor_ = C[0];
	E2060->V[0] = C[1];
	Do(F_popover, {(Truthy(anchor_) ? anchor_ : Obj({{A.left_, FVal(((Num(Get(W.window_, A.innerWidth_)) / 2.) - 160.))}, {A.top_, FVal(120.)}, {A.right_, FVal(((Num(Get(W.window_, A.innerWidth_)) / 2.) + 160.))}, {A.bottom_, FVal(120.)}})), Fn(F_fn_629, E2060), Obj({{A.width_, FVal(330.)}, {A.label_, V(K[2034])}, {A.focus_, FVal(false)}})});
	return FVal();
}

/* line 3852 */
static FVal F_fn_631(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FVal T1, T2, T3;
	const FVal& r_ = C[0];
	return (T1 = (!Truthy(P1->V[2]) ? FVal(true) : Call(P1->V[2], {r_, P0->V[0]})), Truthy(T1) ? (!Truthy(P1->V[10]) ? FVal(true) : Send(Send((T2 = (Add((Add((Add(Get(r_, A.title_), V(K[6]))), Get(r_, A.id_))), V(K[6]))), Add(T2, Send((T3 = Get(r_, A.tags_), Truthy(T3) ? T3 : NewArr()), A.join_, {V(K[6])}))), A.toLowerCase_, {}), A.includes_, {P1->V[10]})) : T1);
}

/* line 3852 */
static FVal F_fn_632(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& r_ = C[0];
	return Obj({{A.k_, P0->V[0]}, {A.r_, r_}, {A.g_, Send(GetAt(P->KINDS_, P0->V[0]), A.group_, {r_})}});
}

/* line 3852 */
static FVal F_fn_630(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2063 = NewEnv(P0, 1);
	E2063->V[0] = C[0];
	return Send(Send(Do(F_all, {E2063->V[0]}), A.filter_, {Fn(F_fn_631, E2063)}), A.map_, {Fn(F_fn_632, E2063)});
}

/* line 3853 */
static FVal F_fn_633(const FCall& C)
{
	const FVal& h_ = C[0];
	return Get(h_, A.g_);
}

/* line 3853 */
static FVal F_fn_635(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& h_ = C[0];
	return FVal((Same(Get(h_, A.g_), P0->V[0])));
}

/* line 3853 */
static FVal F_fn_634(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2067 = NewEnv(P0, 1);
	E2067->V[0] = C[0];
	return Send(P0->V[11], A.filter_, {Fn(F_fn_635, E2067)});
}

/* line 3853 */
static FVal F_fn_636(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& r_ = C[0];
	return FVal((Same(Send(Get(r_, A.title_), A.toLowerCase_, {}), P0->V[10])));
}

/* choose, line 3854 */
static FVal F_choose_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& i_ = C[0];
	Call(P0->V[3], {});
	if ((Lt(i_, LenN(P0->V[13]))))
	{
		Call(P0->V[1], {Get(Get(GetAt(P0->V[13], i_), A.r_), A.id_), Get(GetAt(P0->V[13], i_), A.k_)});
	}
	else
	{
		FVal r_ = Do(F_createRecord, {GetAt(P0->V[9], 0.), Send(P0->V[4], A.trim_, {})});
		if (Truthy(r_))
		{
			Call(P0->V[1], {Get(r_, A.id_), GetAt(P0->V[9], 0.)});
		}
	}
	return FVal();
}

/* line 3855 */
static FVal F_fn_637(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	(T1 = Get(P0->V[8], A.current_), IsNil(T1) ? FVal() : (T2 = Send(T1, A.querySelector_, {V(K[257])}), IsNil(T2) ? FVal() : Send(T2, A.scrollIntoView_, {Obj({{A.block_, V(A.nearest_)}})})));
	return FVal();
}

/* line 3856 */
static FVal F_fn_638(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	if ((Is(Get(e_, A.key_), A.ArrowDown_) || Is(Get(e_, A.key_), A.ArrowUp_)))
	{
		Send(e_, A.preventDefault_, {});
		Call(P0->V[7], {FVal((Truthy(P0->V[14]) ? (Mod(Num((Add((Add(P0->V[6], FVal((Is(Get(e_, A.key_), A.ArrowDown_) ? 1. : (-1.))))), P0->V[14]))), Num(P0->V[14]))) : 0.))});
	}
	if ((Is(Get(e_, A.key_), A.Enter_) && Truthy(P0->V[14])))
	{
		Send(e_, A.preventDefault_, {});
		Call(P0->V[15], {P0->V[6]});
	}
	return FVal();
}

/* line 3857 */
static FVal F_fn_639(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& e_ = C[0];
	Call(P0->V[5], {Get(Get(e_, A.target_), A.value_)});
	Call(P0->V[7], {FVal(0.)});
	return FVal();
}

/* line 3858 */
static FVal F_fn_640(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	return Put(P0->V[8], A.current_, el_);
}

/* line 3858 */
static FVal F_fn_641(const FCall& C)
{
	FEnv* const P0 = C.Env;
	Call(P0->V[3], {});
	Call(P0->V[1], {FVal()});
	return FVal();
}

/* line 3859 */
static FVal F_fn_643(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& h_ = C[0];
	return FVal((Same(Get(h_, A.g_), P0->V[0])));
}

/* line 3859 */
static FVal F_fn_645(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return ((!Same(P0->V[0], P2->V[6])) ? Call(P2->V[7], {P0->V[0]}) : FVal(false));
}

/* line 3859 */
static FVal F_fn_646(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnv* const P2 = P1->Up;
	return Call(P2->V[15], {P0->V[0]});
}

/* line 3859 */
static FVal F_fn_644(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnv* const P1 = P0->Up;
	FEnvPtr E2081 = NewEnv(P0, 1);
	const FVal& h_ = C[0];
	E2081->V[0] = Send(P1->V[13], A.indexOf_, {h_});
	return Do(F_html, {Tpl(107), (Add(Get(h_, A.k_), Get(Get(h_, A.r_), A.id_))), Do(F_cx, {V(A.it_), ((Same(E2081->V[0], P1->V[6])) ? V(A.at_) : FVal(false))}), Get(GetAt(P->KINDS_, Get(h_, A.k_)), A.mod_), Fn(F_fn_645, E2081), Fn(F_fn_646, E2081), P->RecArt_, Get(h_, A.k_), Get(h_, A.r_), FVal(23.), Get(Get(h_, A.r_), A.title_), Send(GetAt(P->KINDS_, Get(h_, A.k_)), A.line_, {Get(h_, A.r_)}), ((Same(Get(Get(h_, A.r_), A.id_), P1->V[0])) ? Do(F_html, {Tpl(108), Do(F_icon, {V(A.check_), V(A.s_)})}) : FVal(false))});
}

/* line 3859 */
static FVal F_fn_642(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FEnvPtr E2079 = NewEnv(P0, 1);
	E2079->V[0] = C[0];
	return Do(F_html, {Tpl(105), E2079->V[0], ((LenN(P0->V[12]) > 1.) ? Do(F_html, {Tpl(106), E2079->V[0]}) : FVal(false)), Send(Send(P0->V[11], A.filter_, {Fn(F_fn_643, E2079)}), A.map_, {Fn(F_fn_644, E2079)})});
}

/* line 3860 */
static FVal F_fn_647(const FCall& C)
{
	FEnv* const P0 = C.Env;
	return Call(P0->V[15], {FVal(LenN(P0->V[13]))});
}

/* RecordPick, line 3850 */
FVal F_RecordPick(const FCall& C)
{
	FVal T1, T2, T3, T4;
	FEnvPtr E2062 = NewEnv(nullptr, 16);
	const FVal Q1 = C[0];
	FVal kind_ = Get(Q1, A.kind_);
	FVal kinds_ = Get(Q1, A.kinds_);
	E2062->V[0] = Get(Q1, A.value_);
	E2062->V[1] = Get(Q1, A.set_);
	FVal optional_ = Get(Q1, A.optional_);
	E2062->V[2] = Get(Q1, A.filter_);
	FVal create_ = Get(Q1, A.create_);
	E2062->V[3] = Get(Q1, A.close_);
	const FVal Q2 = Do(F_useState, {V(K[5])});
	const FVal Q3 = AsList(Q2);
	E2062->V[4] = ItemAt(Q3, 0);
	E2062->V[5] = ItemAt(Q3, 1);
	const FVal Q4 = Do(F_useState, {FVal(0.)});
	const FVal Q5 = AsList(Q4);
	E2062->V[6] = ItemAt(Q5, 0);
	E2062->V[7] = ItemAt(Q5, 1);
	E2062->V[8] = Do(F_useRef, {Null});
	E2062->V[9] = (Truthy(kinds_) ? kinds_ : Arr({kind_}));
	E2062->V[10] = Send(Send(E2062->V[4], A.trim_, {}), A.toLowerCase_, {});
	E2062->V[11] = Send(E2062->V[9], A.flatMap_, {Fn(F_fn_630, E2062)});
	E2062->V[12] = Do(F_uniq, {Send(E2062->V[11], A.map_, {Fn(F_fn_633, E2062)})});
	E2062->V[13] = Send(E2062->V[12], A.flatMap_, {Fn(F_fn_634, E2062)});
	FVal can_ = (T2 = (T1 = (Truthy(create_) ? E2062->V[10] : create_), Truthy(T1) ? FVal((LenN(E2062->V[9]) == 1.)) : T1), Truthy(T2) ? FVal(!Truthy(Send(Do(F_all, {GetAt(E2062->V[9], 0.)}), A.some_, {Fn(F_fn_636, E2062)}))) : T2);
	E2062->V[14] = FVal((LenN(E2062->V[13]) + (Truthy(can_) ? 1. : 0.)));
	E2062->V[15] = Fn(F_choose_1, E2062);
	Do(F_useEffect, {Fn(F_fn_637, E2062), Arr({E2062->V[6]})});
	return Do(F_html, {Tpl(103), Fn(F_fn_638, E2062), Do(F_icon, {V(A.search_), V(A.s_)}), (Add(V(K[2037]), Send(Get(GetAt(P->KINDS_, GetAt(E2062->V[9], 0.)), A.many_), A.toLowerCase_, {}))), E2062->V[4], Fn(F_fn_639, E2062), Fn(F_fn_640, E2062), (T4 = (T3 = (Truthy(optional_) ? FVal(!Truthy(E2062->V[10])) : optional_), Truthy(T3) ? E2062->V[0] : T3), Truthy(T4) ? Do(F_html, {Tpl(104), Fn(F_fn_641, E2062), Do(F_icon, {V(A.x_)})}) : T4), Send(E2062->V[12], A.map_, {Fn(F_fn_642, E2062)}), (Truthy(can_) ? Do(F_html, {Tpl(109), Do(F_cx, {V(A.it_), ((Same(E2062->V[6], FVal(LenN(E2062->V[13])))) ? V(A.at_) : FVal(false))}), Fn(F_fn_647, E2062), Do(F_icon, {V(A.plus_)}), Send(E2062->V[4], A.trim_, {})}) : can_), (!Truthy(E2062->V[14]) ? Do(F_html, {Tpl(110)}) : FVal(false))});
}

/* ref, line 3864 */
static FVal F_ref_1(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal& el_ = C[0];
	if (Truthy(el_))
	{
		Put(el_, A._drop_, P0->V[0]);
	}
	return FVal();
}

/* dropFor, line 3864 */
FVal F_dropFor(const FCall& C)
{
	FEnvPtr E2085 = NewEnv(nullptr, 1);
	const FVal& kinds_ = C[0];
	E2085->V[0] = C[1];
	return Obj({{K[2046], Send(kinds_, A.join_, {V(K[6])})}, {A.ref_, Fn(F_ref_1, E2085)}});
}

/* start, line 3867 */
static FVal F_start_2(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2;
	Send(Get(Get(W.document_, A.documentElement_), A.classList_), A.add_, {V(A.recdrag_)});
	(P0->V[3] = Send(W.document_, A.createElement_, {V(A.div_)}));
	Put(P0->V[3], A.className_, V(K[2047]));
	Put(Get(P0->V[3], A.dataset_), A.mod_, Get(GetAt(P->KINDS_, P0->V[0]), A.mod_));
	(T1 = P0->V[3], Put(T1, A.textContent_, Get(Do(F_rec, {P0->V[0], P0->V[1]}), A.title_)));
	Send(Get(W.document_, A.body_), A.append_, {P0->V[3]});
	for (FIter Q1(Send(W.document_, A.querySelectorAll_, {V(K[2048])})); Q1.Next();)
	{
		FVal t_ = Q1.Value;
		{
			(T2 = Get(t_, A.classList_), Send(T2, A.toggle_, {V(A.may_), Send(Send(Get(Get(t_, A.dataset_), A.drop_), A.split_, {V(K[6])}), A.includes_, {P0->V[0]})}));
		}
	}
	return FVal();
}

/* move, line 3868 */
static FVal F_move_11(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& m_ = C[0];
	Put(Get(P0->V[3], A.style_), A.left_, (Add(Get(m_, A.x_), V(A.px_))));
	Put(Get(P0->V[3], A.style_), A.top_, (Add(Get(m_, A.y_), V(A.px_))));
	FVal t_ = (T1 = Send(W.document_, A.elementFromPoint_, {Get(m_, A.x_), Get(m_, A.y_)}), IsNil(T1) ? FVal() : Send(T1, A.closest_, {V(K[2049])}));
	if ((!Same(t_, P0->V[4])))
	{
		(T2 = P0->V[4], IsNil(T2) ? FVal() : Send(Get(T2, A.classList_), A.remove_, {V(A.aim_)}));
		(T3 = t_, IsNil(T3) ? FVal() : Send(Get(T3, A.classList_), A.add_, {V(A.aim_)}));
		(P0->V[4] = t_);
	}
	return FVal();
}

/* end, line 3869 */
static FVal F_end_6(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3;
	const FVal& m_ = C[0];
	Send(Get(Get(W.document_, A.documentElement_), A.classList_), A.remove_, {V(A.recdrag_)});
	(T1 = P0->V[3], IsNil(T1) ? FVal() : Send(T1, A.remove_, {}));
	for (FIter Q1(Send(W.document_, A.querySelectorAll_, {V(K[2048])})); Q1.Next();)
	{
		FVal t_ = Q1.Value;
		{
			Send(Get(t_, A.classList_), A.remove_, {V(A.may_), V(A.aim_)});
		}
	}
	if (((Truthy(Get(m_, A.moved_)) && !Truthy(Get(m_, A.cancelled_))) && Truthy((T2 = P0->V[4], IsNil(T2) ? FVal() : Get(T2, A._drop_)))))
	{
		Send(P0->V[4], A._drop_, {P0->V[0], P0->V[1], m_});
	}
	(T3 = P0->V[2], IsNil(T3) ? FVal() : Call(T3, {Get(m_, A.moved_)}));
	return FVal();
}

/* dragRecord, line 3865 */
FVal F_dragRecord(const FCall& C)
{
	FEnvPtr E2087 = NewEnv(nullptr, 5);
	const FVal& e_ = C[0];
	E2087->V[0] = C[1];
	E2087->V[1] = C[2];
	E2087->V[2] = C[3];
	E2087->V[3] = Null;
	E2087->V[4] = Null;
	Do(F_drag, {e_, Obj({{A.threshold_, FVal(6.)}, {A.cursor_, V(A.grabbing_)}, {A.start_, Fn(F_start_2, E2087)}, {A.move_, Fn(F_move_11, E2087)}, {A.end_, Fn(F_end_6, E2087)}})});
	return FVal();
}

/* line 3809 */
static FVal F_fn_648(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal w_ = ItemAt(Q1, 0);
	FVal v_ = Slice(Q1, 1);
	return Arr({Call(W.RegExp_, {Cat({V(K[2050]), w_, V(K[192])}), V(A.i_)}), v_});
}

/* line 3809 */
static FVal F_fn_650(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal w_ = ItemAt(Q1, 0);
	return Send(w_, A.test_, {P0->V[0]});
}

/* line 3809 */
static FVal F_fn_649(const FCall& C)
{
	FEnv* const P0 = C.Env;
	FVal T1, T2, T3, T4, T5, T6, T7, T8, T9, T10;
	FEnvPtr E2041 = NewEnv(P0, 1);
	const FVal& r_ = C[0];
	E2041->V[0] = Cat({Do(F_words, {(T2 = (T1 = r_, IsNil(T1) ? FVal() : Get(T1, A.id_)), Truthy(T2) ? T2 : V(K[5]))}), V(K[6]), (T4 = (T3 = r_, IsNil(T3) ? FVal() : Get(T3, A.title_)), Truthy(T4) ? T4 : V(K[5])), V(K[6]), Send(Send((T6 = (T5 = r_, IsNil(T5) ? FVal() : Get(T5, A.tags_)), Truthy(T6) ? T6 : NewArr()), A.map_, {P->words_}), A.join_, {V(K[6])}), V(K[6]), (T9 = (T7 = r_, IsNil(T7) ? FVal() : (T8 = Get(T7, A.desk_), IsNil(T8) ? FVal() : Get(T8, A.shelf_))), Truthy(T9) ? T9 : V(K[5]))});
	return (T10 = Send(P0->V[0], A.find_, {Fn(F_fn_650, E2041)}), IsNil(T10) ? FVal() : GetAt(T10, FVal(1.)));
}

/* byWords, line 3809 */
FVal F_byWords(const FCall& C)
{
	FEnvPtr E2039 = NewEnv(nullptr, 1);
	const FVal& list_ = C[0];
	E2039->V[0] = Send(list_, A.map_, {Fn(F_fn_648, E2039)});
	return Fn(F_fn_649, E2039);
}

/* guessGlyph, line 3814 */
FVal F_guessGlyph(const FCall& C)
{
	FVal T1, T2, T3, T4, T5;
	double D1 = 0;
	const FVal& r_ = C[0];
	return (T1 = Call(P->EFFECT_WORDS_, {r_}), Truthy(T1) ? T1 : Arr({V(A.star_), (T2 = Keys(P->TILE_), GetAt(T2, (D1 = Num(Do(F_hash32, {ToText((T5 = r_, IsNil(T5) ? FVal() : Get(T5, A.id_)))})), Mod(D1, LenN(Keys(P->TILE_))))))}));
}

/* line 3816 */
static FVal F_fn_651(const FCall& C)
{
	const FVal Q1 = AsList(C[0]);
	FVal w_ = ItemAt(Q1, 0);
	FVal a_ = ItemAt(Q1, 1);
	return Arr({Call(W.RegExp_, {Cat({V(K[2050]), w_, V(K[192])}), V(A.i_)}), a_});
}

/* line 3818 */
static FVal F_fn_652(const FCall& C)
{
	FEnv* const P0 = C.Env;
	const FVal Q1 = AsList(C[0]);
	FVal w_ = ItemAt(Q1, 0);
	return Send(w_, A.test_, {P0->V[0]});
}

/* guessArt, line 3818 */
FVal F_guessArt(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& r_ = C[0];
	if (!Truthy(r_))
	{
		return FVal();
	}
	if (!Truthy(Send(P->guesses_, A.has_, {r_})))
	{
		FEnvPtr E2046 = NewEnv(nullptr, 1);
		E2046->V[0] = Cat({(T1 = Get(r_, A.title_), Truthy(T1) ? T1 : V(K[5])), V(K[6]), Do(F_words, {(T2 = Get(r_, A.id_), Truthy(T2) ? T2 : V(K[5]))}), V(K[6]), Send((T3 = Get(r_, A.tags_), Truthy(T3) ? T3 : NewArr()), A.join_, {V(K[6])})});
		Send(P->guesses_, A.set_, {r_, (T4 = Send(P->ART_WORDS_, A.find_, {Fn(F_fn_652, E2046)}), IsNil(T4) ? FVal() : GetAt(T4, FVal(1.)))});
	}
	return Send(P->guesses_, A.get_, {r_});
}

/* artOf, line 3820 */
FVal F_artOf(const FCall& C)
{
	FVal T1, T2, T3, T4;
	const FVal& r_ = C[0];
	return (T4 = (T3 = (T1 = r_, IsNil(T1) ? FVal() : (T2 = Get(T1, A.desk_), IsNil(T2) ? FVal() : Get(T2, A.art_))), Truthy(T3) ? T3 : (Truthy(r_) ? Do(F_guessArt, {r_}) : r_)), Truthy(T4) ? T4 : FVal());
}

void Hoist_DynamicActions()
{
	P->siteWhy_ = Fn(F_siteWhy, nullptr);
	P->RecArt_ = Fn(F_RecArt, nullptr);
	P->RecordCard_ = Fn(F_RecordCard, nullptr);
	P->Ref_ = Fn(F_Ref, nullptr);
	P->pickRecord_ = Fn(F_pickRecord, nullptr);
	P->RecordPick_ = Fn(F_RecordPick, nullptr);
	P->dropFor_ = Fn(F_dropFor, nullptr);
	P->dragRecord_ = Fn(F_dragRecord, nullptr);
}

#pragma optimize("", off)
void Main_DynamicActions()
{
	{
		P->STEP_ = Obj({{A.charge_, Obj({{A.label_, V(A.Pay_)}, {A.icon_, V(A.coin_)}, {A.tone_, V(K[1865])}, {A.say_, V(K[1866])}, {A.args_, Obj({{A.amount_, V(A.number_)}, {A.attribute_, V(A.attribute_)}})}, {A.def_, Obj({{A.attribute_, V(A.energy_)}, {A.amount_, FVal(1.)}})}, {A.sub_, V(K[1867])}})}, {A.wait_, Obj({{A.label_, V(A.Wait_)}, {A.icon_, V(A.clock_)}, {A.tone_, V(K[1868])}, {A.say_, V(K[1869])}, {A.args_, Obj({{A.seconds_, V(A.number_)}})}, {A.def_, Obj({{A.seconds_, FVal(0.5)}})}, {A.sub_, V(K[1870])}})}, {A.give_, Obj({{A.label_, V(A.Give_)}, {A.icon_, V(A.gift_)}, {A.tone_, V(K[1871])}, {A.say_, V(K[1872])}, {A.args_, Obj({{A.amount_, V(A.number_)}, {A.item_, V(A.item_)}})}, {A.def_, Obj({{A.item_, V(K[5])}, {A.amount_, FVal(1.)}})}, {A.sub_, V(K[1873])}})}, {A.effect_, Obj({{A.label_, V(K[1146])}, {A.icon_, V(A.bolt_)}, {A.tone_, V(K[1786])}, {A.say_, V(K[1874])}, {A.args_, Obj({{A.effect_, V(A.effect_)}, {A.whom_, Arr({V(K[1875]), V(K[1081])})}})}, {A.def_, Obj({{A.effect_, V(K[5])}, {A.whom_, V(K[1875])}})}, {A.sub_, V(K[1876])}})}, {A.target_, Obj({{A.label_, V(K[1877])}, {A.icon_, V(A.target_)}, {A.tone_, V(K[1878])}, {A.say_, V(K[1879])}, {A.args_, Obj({{A.count_, V(A.whole_)}, {A.who_, Arr({V(A.allies_), V(A.enemies_), V(A.sites_)})}, {A.range_, V(A.number_)}})}, {A.def_, Obj({{A.count_, FVal(3.)}, {A.who_, V(A.allies_)}, {A.range_, FVal(8.)}})}, {A.sub_, V(K[1880])}})}, {A.send_, Obj({{A.label_, V(A.Send_)}, {A.icon_, V(A.arrow_)}, {A.tone_, V(K[1790])}, {A.say_, V(K[1881])}, {A.args_, Obj({{A.message_, Arr({V(K[1882]), V(K[1883]), V(K[1884])})}, {A.place_, V(A.place_)}})}, {A.def_, Obj({{A.message_, V(K[1882])}, {A.place_, V(K[5])}})}, {A.sub_, V(K[1885])}})}, {A.note_, Obj({{A.label_, V(A.Report_)}, {A.icon_, V(A.wave_)}, {A.tone_, V(K[1784])}, {A.say_, V(K[1886])}, {A.args_, Obj({{A.event_, V(A.event_)}})}, {A.def_, Obj({{A.event_, V(K[5])}})}, {A.sub_, V(K[1887])}})}, {A.repeat_, Obj({{A.label_, V(A.Repeat_)}, {A.icon_, V(A.refresh_)}, {A.tone_, V(K[387])}, {A.say_, V(K[1888])}, {A.args_, Obj({{A.times_, V(A.whole_)}})}, {A.def_, Obj({{A.times_, FVal(2.)}})}, {A.run_, FVal(true)}, {A.sub_, V(K[1889])}})}, {A.every_, Obj({{A.label_, V(K[1890])}, {A.icon_, V(A.hash_)}, {A.tone_, V(K[387])}, {A.say_, V(K[1891])}, {A.args_, Obj({{A.n_, V(A.whole_)}})}, {A.def_, Obj({{A.n_, FVal(2.)}})}, {A.run_, FVal(true)}, {A.sub_, V(K[1892])}})}, {A.chance_, Obj({{A.label_, V(K[1893])}, {A.icon_, V(A.dice_)}, {A.tone_, V(K[387])}, {A.say_, V(K[1894])}, {A.args_, Obj({{A.p_, V(A.share_)}})}, {A.def_, Obj({{A.p_, FVal(0.3)}})}, {A.run_, FVal(true)}, {A.sub_, V(K[1895])}})}, {A.channel_, Obj({{A.label_, V(K[1896])}, {A.icon_, V(A.hand_)}, {A.tone_, V(K[1897])}, {A.say_, V(K[1898])}, {A.args_, Obj({{A.every_, V(A.number_)}, {A.seconds_, V(A.number_)}})}, {A.def_, Obj({{A.every_, FVal(0.5)}, {A.seconds_, FVal(3.)}})}, {A.run_, FVal(true)}, {A.sub_, V(K[1899])}})}, {A.pool_, Obj({{A.label_, V(K[1900])}, {A.icon_, V(A.layers_)}, {A.tone_, V(K[1901])}, {A.say_, V(K[1902])}, {A.args_, NewObj()}, {A.def_, NewObj()}, {A.pool_, FVal(true)}, {A.sub_, V(K[1903])}})}});
		P->stepRefs_ = Fn(F_stepRefs, nullptr);
		P->walkSteps_ = Fn(F_walkSteps, nullptr);
		P->LAYERS_ = Arr({Arr({V(A.rank_), V(K[1907])}), Arr({V(A.equipment_), V(K[1908])}), Arr({V(A.effect_), V(K[1909])})});
		Do(F_defineKind, {V(A.action_), Obj({{A.mod_, V(A.dynamic_)}, {A.one_, V(A.action_)}, {A.many_, V(A.Actions_)}, {A.icon_, V(A.graph_)}, {A.group_, Fn(F_group_21, nullptr)}, {A.make_, Fn(F_make_19, nullptr)}, {A.line_, Fn(F_line_19, nullptr)}, {A.refs_, Fn(F_refs_17, nullptr)}, {A.issues_, Fn(F_issues_16, nullptr)}})});
		Do(F_defineKind, {V(A.modifier_), Obj({{A.mod_, V(A.dynamic_)}, {A.one_, V(A.modifier_)}, {A.many_, V(A.Modifiers_)}, {A.icon_, V(A.wand_)}, {A.group_, Fn(F_group_22, nullptr)}, {A.make_, Fn(F_make_20, nullptr)}, {A.line_, Fn(F_line_20, nullptr)}, {A.refs_, Fn(F_refs_18, nullptr)}, {A.issues_, Fn(F_issues_17, nullptr)}})});
		P->OPKIND_ = Obj({{A.stat_, Arr({V(K[1922]), V(A.sliders_)})}, {A.child_, Arr({V(K[1923]), V(A.plus_)})}, {A.wrap_, Arr({V(K[1924]), V(A.refresh_)})}, {A.replace_, Arr({V(K[1925]), V(A.undo_)})}, {A.entry_, Arr({V(K[1926]), V(A.layers_)})}, {A.weight_, Arr({V(K[1927]), V(A.scale_)})}, {A.rule_, Arr({V(K[1928]), V(A.bolt_)})}});
	}
	{
		Do(F_defineKind, {V(A.director_), Obj({{A.mod_, V(A.director_)}, {A.one_, V(A.encounter_)}, {A.many_, V(A.Encounters_)}, {A.icon_, V(A.radar_)}, {A.group_, Fn(F_group_23, nullptr)}, {A.make_, Fn(F_make_21, nullptr)}, {A.line_, Fn(F_line_21, nullptr)}, {A.refs_, Fn(F_refs_19, nullptr)}, {A.issues_, Fn(F_issues_18, nullptr)}})});
		P->inZone_ = Fn(F_inZone, nullptr);
		Do(F_defineKind, {V(A.object_), Obj({{A.mod_, V(A.interactions_)}, {A.one_, V(A.object_)}, {A.many_, V(A.Objects_)}, {A.icon_, V(A.hand_)}, {A.group_, Fn(F_group_24, nullptr)}, {A.make_, Fn(F_make_22, nullptr)}, {A.line_, Fn(F_line_22, nullptr)}, {A.refs_, Fn(F_refs_20, nullptr)}, {A.issues_, Fn(F_issues_19, nullptr)}})});
	}
	{
		P->PHASE_ = Obj({{A.gather_, Arr({V(K[1952]), V(A.users_)})}, {A.work_, Arr({V(A.Goal_), V(A.target_)})}, {A.fork_, Arr({V(K[1953]), V(A.branch_)})}, {A.rounds_, Arr({V(A.Rounds_), V(A.refresh_)})}, {A.exit_, Arr({V(K[1954]), V(A.door_)})}, {A.end_, Arr({V(A.Ending_), V(A.flag_)})}});
		P->ENDS_ = Obj({{A.done_, Arr({V(A.Done_), V(K[1955])})}, {A.failed_, Arr({V(K[1956]), V(K[1957])})}, {A.expired_, Arr({V(K[1958]), V(K[1959])})}});
		P->kidsOf_ = Fn(F_kidsOf, nullptr);
		P->waysOf_ = Fn(F_waysOf, nullptr);
		Do(F_defineKind, {V(A.scenario_), Obj({{A.mod_, V(A.scenarios_)}, {A.one_, V(A.scenario_)}, {A.many_, V(A.Scenarios_)}, {A.icon_, V(A.route_)}, {A.group_, Fn(F_group_25, nullptr)}, {A.make_, Fn(F_make_23, nullptr)}, {A.line_, Fn(F_line_23, nullptr)}, {A.refs_, Fn(F_refs_21, nullptr)}, {A.issues_, Fn(F_issues_20, nullptr)}})});
		Do(F_defineKind, {V(A.site_), Obj({{A.mod_, V(A.simulation_)}, {A.one_, V(A.site_)}, {A.many_, V(A.Sites_)}, {A.icon_, V(A.factory_)}, {A.group_, Fn(F_group_26, nullptr)}, {A.make_, Fn(F_make_24, nullptr)}, {A.line_, Fn(F_line_24, nullptr)}, {A.refs_, Fn(F_refs_22, nullptr)}, {A.issues_, Fn(F_issues_21, nullptr)}})});
	}
	{
		P->byWords_ = Fn(F_byWords, nullptr);
		P->attrIcon_ = Do(F_byWords, {Arr({Arr({V(K[2051]), V(A.heart_)}), Arr({V(K[2052]), V(A.shield_)}), Arr({V(K[2053]), V(A.bolt_)}), Arr({V(K[2054]), V(A.hammer_)}), Arr({V(K[2055]), V(A.run_)}), Arr({V(K[2056]), V(A.sun_)}), Arr({V(K[2057]), V(A.bag_)}), Arr({V(K[2058]), V(A.speech_)}), Arr({V(K[2059]), V(A.target_)}), Arr({V(K[2060]), V(A.dice_)}), Arr({V(K[2061]), V(A.leaf_)}), Arr({V(K[2062]), V(A.scroll_)}), Arr({V(K[2063]), V(A.crown_)}), Arr({V(K[2064]), V(A.wave_)})})});
		P->ownerIcon_ = Do(F_byWords, {Arr({Arr({V(K[2065]), V(A.pin_)}), Arr({V(K[2066]), V(A.gear_)}), Arr({V(K[2067]), V(A.skull_)})})});
		P->EFFECT_WORDS_ = Do(F_byWords, {Arr({Arr({V(K[2068]), V(A.regen_), V(A.green_)}), Arr({V(K[2069]), V(A.cleanse_), V(A.teal_)}), Arr({V(K[2070]), V(A.mend_), V(A.red_)}), Arr({V(K[2071]), V(A.fire_), V(A.orange_)}), Arr({V(K[2072]), V(A.bleed_), V(A.red_)}), Arr({V(K[2073]), V(A.curse_), V(A.violet_)}), Arr({V(K[2074]), V(A.frost_), V(A.blue_)}), Arr({V(K[2075]), V(A.slow_), V(A.blue_)}), Arr({V(K[2076]), V(A.stun_), V(A.gold_)}), Arr({V(K[2077]), V(A.fear_), V(A.violet_)}), Arr({V(K[2078]), V(A.tired_), V(A.grey_)}), Arr({V(K[2079]), V(A.winded_), V(A.grey_)}), Arr({V(K[2080]), V(A.rage_), V(A.red_)}), Arr({V(K[2081]), V(A.dash_), V(A.green_)}), Arr({V(K[2082]), V(A.speed_), V(A.green_)}), Arr({V(K[2083]), V(A.strength_), V(A.orange_)}), Arr({V(K[2084]), V(A.thorns_), V(A.green_)}), Arr({V(K[2085]), V(A.ward_), V(A.gold_)}), Arr({V(K[2086]), V(A.armor_), V(A.blue_)}), Arr({V(K[2087]), V(A.luck_), V(A.teal_)}), Arr({V(K[2088]), V(A.carry_), V(A.orange_)}), Arr({V(K[2089]), V(A.hook_), V(A.blue_)}), Arr({V(K[2090]), V(A.eye_), V(A.gold_)}), Arr({V(K[2091]), V(A.ally_), V(A.teal_)}), Arr({V(K[2092]), V(A.boon_), V(A.green_)})})});
		P->guessGlyph_ = Fn(F_guessGlyph, nullptr);
		P->ART_WORDS_ = Send(Arr({Arr({V(K[2093]), V(A.sword_)}), Arr({V(K[2094]), V(A.bow_)}), Arr({V(A.shield_), V(A.shield_)}), Arr({V(K[2095]), V(A.arrow_)}), Arr({V(K[2096]), V(A.helmet_)}), Arr({V(K[2097]), V(A.boots_)}), Arr({V(K[2098]), V(A.ring_)}), Arr({V(K[2099]), V(A.tonic_)}), Arr({V(K[2100]), V(A.oil_)}), Arr({V(K[2101]), V(A.leaf_)}), Arr({V(K[2102]), V(A.ore_)}), Arr({V(K[2103]), V(A.bar_)}), Arr({V(K[2104]), V(A.gem_)}), Arr({V(K[2105]), V(A.pearl_)}), Arr({V(A.egg_), V(A.egg_)}), Arr({V(K[2106]), V(A.coin_)}), Arr({V(K[2107]), V(A.pack_)}), Arr({V(K[2108]), V(A.lantern_)}), Arr({V(A.pick_), V(A.pick_)}), Arr({V(A.rod_), V(A.rod_)}), Arr({V(K[2109]), V(A.key_)}), Arr({V(K[2110]), V(A.badge_)}), Arr({V(K[2111]), V(A.seal_)}), Arr({V(K[2112]), V(A.crate_)}), Arr({V(K[2113]), V(A.chest_)}), Arr({V(K[2114]), V(A.map_)}), Arr({V(K[2115]), V(A.lens_)}), Arr({V(K[2116]), V(A.fish_)}), Arr({V(K[2117]), V(A.honey_)}), Arr({V(K[2118]), V(A.rope_)}), Arr({V(K[2119]), V(A.part_)}), Arr({V(K[2120]), V(A.scroll_)}), Arr({V(K[2121]), V(A.hammer_)}), Arr({V(K[2122]), V(A.bench_)}), Arr({V(K[2123]), V(A.bell_)}), Arr({V(K[2124]), V(A.beacon_)})}), A.map_, {Fn(F_fn_651, nullptr)});
		P->guesses_ = NewWeakMap(FVal());
		P->guessArt_ = Fn(F_guessArt, nullptr);
		P->artOf_ = Fn(F_artOf, nullptr);
	}
}
#pragma optimize("", on)
}

PRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS
