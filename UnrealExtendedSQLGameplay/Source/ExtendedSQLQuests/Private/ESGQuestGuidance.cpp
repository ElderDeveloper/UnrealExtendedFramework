// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGValidation.h"

namespace ESG::Quests
{
	static const FRow* OpenStep(const FRow& S, const FString& Name)
	{
		const auto* Progress = Obj(S, TEXT("progress"));
		const auto* P = Progress ? Obj(*Progress, Name) : nullptr;
		if (!P || Str(*P, TEXT("status")) != TEXT("open")) return nullptr;
		const auto* Step = Arr(S, TEXT("steps")).FindByPredicate([&](const FValue& V)
			{ return Str(*AsRow(V), TEXT("quest_step_id")) == Name; });
		return Step ? AsRow(*Step) : nullptr;
	}

	bool Track(FESGContext& C, FRow& S, const FRow& A)
	{
		const FString Focus = Str(A, TEXT("focus"));
		const bool bShared = Bool(A, TEXT("shared"));
		if (!AllowedViewer(S, C.Issuer) || (bShared && (C.Issuer != Str(S, TEXT("owner")) || !Bool(S, TEXT("share")))) ||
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
			auto& Pref = Ensure(Preferences, Who);
			Pref.SetBoolField(TEXT("follow"), Bool(A, TEXT("follow"), true));
			Pref.SetNumberField(TEXT("order"), Int(A, TEXT("order")));
			Pref.SetStringField(TEXT("focus"), Focus);
		}
		return true;
	}

	static FString Destination(const FRow& S, const FRow& Step, const FRow& Query)
	{
		FString Point = Str(Step, TEXT("poi"));
		if (const auto* Roles = Obj(S, TEXT("roles")))
		{
			const FString Bound = Str(*Roles, Str(Step, TEXT("show_role")));
			if (!Bound.IsEmpty())
			{
				const auto* Locations = Obj(Query, TEXT("locations"));
				Point = Locations ? Str(*Locations, Bound) : FString();
			}
		}
		if (const auto* Overrides = Obj(Query, TEXT("overrides")))
			if (const auto* Points = Obj(*Overrides, Str(S, TEXT("run"))))
				Point = Str(*Points, Str(Step, TEXT("quest_step_id")), Point);
		auto Available = [&](const FString& IdToCheck)
		{
			return Id(IdToCheck) && !Arr(Query, TEXT("unavailable")).ContainsByPredicate(
				[&](const FValue& V){ return V->AsString() == IdToCheck; });
		};
		if (Available(Point)) return Point;
		const FString Fallback = Str(Step, TEXT("fallback_poi"));
		return Available(Fallback) ? Fallback : FString();
	}

	bool Journal(FESGContext& C, const FRow& A)
	{
		if (!OptionalIntegers(A, {TEXT("travel")}, 0) || !IdList(A, TEXT("unavailable")) ||
			!OptionalFields(A, EJson::Object, {TEXT("locations")})) return C.Fail(TEXT("invalid_guidance"));
		auto& View = *C.Output;
		View.SetNumberField(TEXT("travel"), Int(A, TEXT("travel")));
		auto& Entries = Ensure(View, TEXT("journal"));
		auto& Markers = Ensure(View, TEXT("markers"));
		auto& Runs = RunTable(C.State(TEXT("quests")));
		TArray<FString> Tracked;
		for (const auto& Key : SortedKeys(Runs))
		{
			const auto& S = *Obj(Runs, Key);
			if (!AllowedViewer(S, C.Issuer)) continue;
			auto& Entry = Ensure(Entries, Key);
			Entry.SetStringField(TEXT("quest_id"), Str(S, TEXT("quest_id")));
			Entry.SetStringField(TEXT("status"), Str(S, TEXT("status")));
			Entry.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")));
			VisibleClaims(S, C.Issuer, Entry);
			const auto* Prefs = Obj(S, TEXT("tracking"));
			const auto* Pref = Prefs ? Obj(*Prefs, C.Issuer) : nullptr;
			if (!Pref && Prefs) Pref = Obj(*Prefs, TEXT("$group"));
			const bool bFollow = Pref && Bool(*Pref, TEXT("follow")) && Str(S, TEXT("status")) == TEXT("active");
			Entry.SetBoolField(TEXT("tracked"), bFollow);
			if (bFollow)
			{
				Entry.SetNumberField(TEXT("order"), Int(*Pref, TEXT("order")));
				Tracked.Add(Key);
			}
			for (const auto& V : Arr(S, TEXT("steps")))
			{
				const auto& Step = *AsRow(V);
				const FString Name = Str(Step, TEXT("quest_step_id"));
				if (Bool(Step, TEXT("hidden")) || Bool(Step, TEXT("quiet")) || !OpenStep(S, Name)) continue;
				auto& Item = Ensure(Ensure(Entry, TEXT("steps")), Name);
				const auto& P = *Obj(*Obj(S, TEXT("progress")), Name);
				Item.SetNumberField(TEXT("attempt"), Int(P, TEXT("attempt")));
				Item.SetNumberField(TEXT("count"), Int(P, TEXT("count")));
				if (Step.HasField(TEXT("measure")))
				{
					int64 Value = 0;
					const bool Known = Meter(C, S, Step, Value);
					Item.SetBoolField(TEXT("known"), Known);
					if (Known) Item.SetNumberField(TEXT("measure"), Value);
					Item.SetNumberField(TEXT("target"), Int(Step, TEXT("target"), 1));
				}
				if (const auto* Recovery = Obj(Step, TEXT("recovery")))
				{
					const auto* Used = Obj(S, TEXT("recovered"));
					Item.SetBoolField(TEXT("replaced"), Used && Used->HasField(Name));
					if (Recovery->HasField(TEXT("alternate"))) Item.SetStringField(TEXT("alternate"), Str(*Recovery, TEXT("alternate")));
				}
				if (!bFollow) continue;
				if (Name == Str(*Pref, TEXT("focus"))) Entry.SetStringField(TEXT("focus"), Name);
				const FString Point = Destination(S, Step, A);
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
			const auto* Items = Obj(Entry, TEXT("steps"));
			if (!Items) continue;
			for (bool bFocused : {true, false})
				for (const auto& V : Arr(*Obj(Runs, Key), TEXT("steps")))
				{
					const FString Name = Str(*AsRow(V), TEXT("quest_step_id"));
					const auto* Item = Obj(*Items, Name);
					if (!Item || (Name == Str(Entry, TEXT("focus"))) != bFocused) continue;
					if (!Entry.HasField(TEXT("focus"))) Entry.SetStringField(TEXT("focus"), Name);
					const FString Point = Str(*Item, TEXT("poi"));
					if (Point.IsEmpty()) continue;
					auto& Marker = Ensure(Markers, Point);
					if (!Marker.HasField(TEXT("run")))
					{
						Marker.SetStringField(TEXT("run"), Key);
						Marker.SetStringField(TEXT("step"), Name);
					}
					Marker.SetNumberField(TEXT("count"), Int(Marker, TEXT("count")) + 1);
				}
		}
		View.SetArrayField(TEXT("tracker"), Order);
		return true;
	}
}
