// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGValidation.h"

namespace ESG::Quests
{
	static const FRow* OpenStep(const FRow& S, const FString& Name)
	{
		const auto* P = ProgressOf(S, Name);
		return P && Str(*P, TEXT("status")) == TEXT("open") ? StepOf(S, Name) : nullptr;
	}

	bool Track(FESGContext& C, FRow& S, const FRow& A)
	{
		const FString Focus = Str(A, TEXT("focus"));
		const bool bShared = Bool(A, TEXT("shared"));
		const bool bLeads = C.Issuer == Str(S, TEXT("owner")) || ((HasGroup(S) || Str(S, TEXT("holder")) == TEXT("world")) && (!C.bResolvedIntent || MayAct(*C.Root, S, C.Issuer)));
		if (!AllowedViewer(*C.Root, S, C.Issuer) || (bShared && (!bLeads || !Bool(S, TEXT("share"), HasGroup(S) || Str(S, TEXT("holder")) == TEXT("world")))) ||
			!OptionalFields(A, EJson::Boolean, {TEXT("follow"), TEXT("shared"), TEXT("inherit")}) ||
			!OptionalIds(A, {TEXT("focus")}) || !OptionalIntegers(A, {TEXT("order")}, 0, MAX_int32))
			return C.Fail(TEXT("tracking_denied"));
		if (!Focus.IsEmpty())
		{
			const auto* Step = OpenStep(S, Focus);
			if (!Step || Bool(*Step, TEXT("quiet")) || Bool(*Step, TEXT("hidden"))) return C.Fail(TEXT("focus_unavailable"));
		}
		auto& Preferences = Ensure(S, TEXT("tracking"));
		// Authenticated player IDs cannot collide with the reserved group key.
		const FString Who = bShared ? TEXT("$group") : C.Issuer;
		if (Bool(A, TEXT("inherit"))) Preferences.RemoveField(Who);
		else
		{
			if (!Preferences.HasField(Who) && Preferences.Values.Num() >= MaxPeople) return C.Fail(TEXT("tracking_denied"));
			auto& Pref = Ensure(Preferences, Who);
			Pref.SetBoolField(TEXT("follow"), Bool(A, TEXT("follow"), true));
			Pref.SetNumberField(TEXT("order"), Int(A, TEXT("order")));
			Pref.SetStringField(TEXT("focus"), Focus);
		}
		return true;
	}

	/** The place that a line on the screen points to: a fixed one, that of a person, or one that the host names. */
	static FString Destination(const FRow& S, const FString& Fixed, const FString& Role, const FString& Fallback, const FString& Step, const FRow& Query)
	{
		FString Point = Fixed;
		if (const auto Roles = RolesAt(S))
		{
			const FString Bound = Str(*Roles, Role);
			if (!Bound.IsEmpty())
			{
				const auto* Locations = Obj(Query, TEXT("locations"));
				Point = Locations ? Str(*Locations, Bound) : FString();
			}
		}
		if (const auto* Overrides = Obj(Query, TEXT("overrides")))
			if (const auto* Points = Obj(*Overrides, Str(S, TEXT("run")))) Point = Str(*Points, Step, Point);
		auto Available = [&](const FString& IdToCheck)
		{
			return Id(IdToCheck) && !Arr(Query, TEXT("unavailable")).ContainsByPredicate(
				[&](const FValue& V){ return V->AsString() == IdToCheck; });
		};
		return Available(Point) ? Point : Available(Fallback) ? Fallback : FString();
	}

	static void DescribeStep(FESGContext& C, const FRow& S, const FRow& Step, const FRow& P, FRow& Item)
	{
		Item.SetNumberField(TEXT("attempt"), Int(P, TEXT("attempt")));
		Item.SetNumberField(TEXT("count"), Int(P, TEXT("count")));
		Item.SetNumberField(TEXT("target"), TargetOf(Step));
		if (WaitsForRole(S, Step)) Item.SetStringField(TEXT("reason"), TEXT("role_lost"));
		for (const TCHAR* Field : {TEXT("due"), TEXT("remaining")})
			if (P.HasField(Field)) Item.SetField(Field, P.TryGetField(Field));
		for (const TCHAR* Field : {TEXT("unit"), TEXT("data"), TEXT("optional")})
			if (Step.HasField(Field)) Item.SetField(Field, Step.TryGetField(Field));
		if (Step.HasField(TEXT("measure")))
		{
			double Value = 0;
			const bool bKnown = Meter(C, S, Step, Value, {}, nullptr, HandsIn(*C.Root, S, C.Issuer));
			Item.SetBoolField(TEXT("known"), bKnown);
			if (bKnown) Item.SetNumberField(TEXT("measure"), Value);
			if (Step.HasField(TEXT("hand_in"))) Item.SetBoolField(TEXT("ready"), bKnown && Value >= double(TargetOf(Step) - Int(P, TEXT("count"))));
		}
		if (const auto* Recovery = Obj(Step, TEXT("recovery")))
		{
			const auto* Used = Obj(S, TEXT("recovered"));
			Item.SetBoolField(TEXT("replaced"), Used && Used->HasField(Str(Step, TEXT("quest_step_id"))));
			if (Recovery->HasField(TEXT("alternate"))) Item.SetStringField(TEXT("alternate"), Str(*Recovery, TEXT("alternate")));
		}
	}

	bool Journal(FESGContext& C, const FRow& A)
	{
		const bool bGuest = C.bResolvedIntent || C.VisibleQuestions;
		const int64 Limit = Positive(A, TEXT("limit"), 512, 2048);
		if (!OptionalIntegers(A, {TEXT("travel")}, 0) || !IdList(A, TEXT("unavailable")) || !Limit ||
			!OptionalFields(A, EJson::Object, {TEXT("locations"), TEXT("overrides")})) return C.Fail(TEXT("invalid_guidance"));
		// Where a person is belongs to the host. A client that names the places itself could find out who plays which role.
		if (bGuest && C.Operation == TEXT("quest_journal") && (A.HasField(TEXT("locations")) || A.HasField(TEXT("overrides")))) return C.Fail(TEXT("private"));
		auto& View = *C.Output;
		View.SetNumberField(TEXT("travel"), Int(A, TEXT("travel")));
		auto& Entries = Ensure(View, TEXT("journal"));
		auto& Markers = Ensure(View, TEXT("markers"));

		// Open runs first, then the ones that still owe something, then the latest of the past.
		struct FPlace { FString Run; const FRow* Row; int32 Class; int64 Ended; };
		TArray<FPlace> Shown;
		EachRun(*C.Root, [&](const FString& Run, const FRow& S)
		{
			const bool bOwed = Owes(S, C.Issuer);
			if (!bOwed && !AllowedViewer(*C.Root, S, C.Issuer)) return true;
			const int32 Class = IsOpen(S) ? 0 : bOwed ? 1 : 2;
			if (Class == 2 && Bool(A, TEXT("open_only"))) return true;
			Shown.Add({Run, &S, Class, Int(S, TEXT("ended_at"))});
			return true;
		});
		Shown.Sort([](const FPlace& L, const FPlace& R)
		{
			if (L.Class != R.Class) return L.Class < R.Class;
			if (L.Class == 2 && L.Ended != R.Ended) return L.Ended > R.Ended;
			return L.Run.Compare(R.Run, ESearchCase::CaseSensitive) < 0;
		});
		if (Shown.Num() > Limit)
		{
			Shown.SetNum(int32(Limit));
			View.SetBoolField(TEXT("more"), true);
		}
		TArray<FString> Tracked;
		for (const auto& Place : Shown)
		{
			const FString& Key = Place.Run;
			const auto& S = *Place.Row;
			auto& Entry = Ensure(Entries, Key);
			Entry.SetStringField(TEXT("quest_id"), Str(S, TEXT("quest_id")));
			VisibleClaims(S, C.Issuer, Entry);
			// Somebody who has left keeps what they earned, but no longer sees how the others get on.
			if (!AllowedViewer(*C.Root, S, C.Issuer)) continue;
			const FString Status = Str(S, TEXT("status"));
			Entry.SetStringField(TEXT("status"), Status);
			Entry.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")));
			for (const TCHAR* Field : {TEXT("reason"), TEXT("paused_at"), TEXT("args"), TEXT("data"), TEXT("version")})
				if (S.HasField(Field)) Entry.SetField(Field, S.TryGetField(Field));
			if (Int(S, TEXT("deadline"))) Entry.SetNumberField(TEXT("deadline"), Int(S, TEXT("deadline")));
			if (Bool(S, TEXT("can_give_up")) && IsActive(S)) Entry.SetBoolField(TEXT("can_give_up"), MayAct(*C.Root, S, C.Issuer));
			const auto* Prefs = Obj(S, TEXT("tracking"));
			const auto* Pref = Prefs ? Obj(*Prefs, C.Issuer) : nullptr;
			if (!Pref && Prefs) Pref = Obj(*Prefs, TEXT("$group"));
			// A finished quest stays on the screen until somebody hands it in.
			const bool bFollow = Pref && Bool(*Pref, TEXT("follow")) && IsOpen(S);
			Entry.SetBoolField(TEXT("tracked"), bFollow);
			if (bFollow)
			{
				Entry.SetNumberField(TEXT("order"), Int(*Pref, TEXT("order")));
				Tracked.Add(Key);
			}
			if (Status == TEXT("ready"))
			{
				Entry.SetBoolField(TEXT("turn_in"), MayAct(*C.Root, S, C.Issuer));
				const FString Point = bFollow ? Destination(S, Str(S, TEXT("turn_in_poi")), Str(S, TEXT("turn_in_role")), {}, TEXT("turn_in"), A) : FString();
				if (!Point.IsEmpty()) Entry.SetStringField(TEXT("poi"), Point);
			}
			for (const auto& V : Arr(S, TEXT("steps")))
			{
				const auto& Step = *AsRow(V);
				const FString Name = Str(Step, TEXT("quest_step_id"));
				if (Bool(Step, TEXT("hidden")) || Bool(Step, TEXT("quiet")) || !OpenStep(S, Name)) continue;
				auto& Item = Ensure(Ensure(Entry, TEXT("steps")), Name);
				DescribeStep(C, S, Step, *ProgressOf(S, Name), Item);
				if (!bFollow) continue;
				if (Name == Str(*Pref, TEXT("focus"))) Entry.SetStringField(TEXT("focus"), Name);
				const FString Point = Destination(S, Str(Step, TEXT("poi")), Str(Step, TEXT("show_role")), Str(Step, TEXT("fallback_poi")), Name, A);
				if (!Point.IsEmpty()) Item.SetStringField(TEXT("poi"), Point);
			}
		}
		Tracked.Sort([&](const FString& L, const FString& R)
		{
			const int64 Left = Int(*Obj(Entries, L), TEXT("order")), Right = Int(*Obj(Entries, R), TEXT("order"));
			return Left != Right ? Left < Right : L.Compare(R, ESearchCase::CaseSensitive) < 0;
		});
		TArray<FValue> Order;
		for (const auto& Key : Tracked)
		{
			Order.Add(MakeShared<FJsonValueString>(Key));
			auto& Entry = Ensure(Entries, Key);
			auto Mark = [&](const FString& Point, const FString& Name)
			{
				if (Point.IsEmpty()) return;
				auto& Marker = Ensure(Markers, Point);
				if (!Marker.HasField(TEXT("run")))
				{
					Marker.SetStringField(TEXT("run"), Key);
					if (Name.IsEmpty()) Marker.SetBoolField(TEXT("turn_in"), true);
					else Marker.SetStringField(TEXT("step"), Name);
				}
				Marker.SetNumberField(TEXT("count"), Int(Marker, TEXT("count")) + 1);
			};
			Mark(Str(Entry, TEXT("poi")), {});
			const auto* Items = Obj(Entry, TEXT("steps"));
			if (!Items) continue;
			for (bool bFocused : {true, false})
				for (const auto& V : Arr(*FindRun(*C.Root, Key), TEXT("steps")))
				{
					const FString Name = Str(*AsRow(V), TEXT("quest_step_id"));
					const auto* Item = Obj(*Items, Name);
					if (!Item || (Name == Str(Entry, TEXT("focus"))) != bFocused) continue;
					if (!Entry.HasField(TEXT("focus"))) Entry.SetStringField(TEXT("focus"), Name);
					Mark(Str(*Item, TEXT("poi")), Name);
				}
		}
		View.SetArrayField(TEXT("tracker"), Order);
		return true;
	}
}
