// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGProgressionCollections.h"
#include "ESGValidation.h"

namespace ESG::Progression
{
	static void CollectionEvent(FESGContext& C, const FRow& S, const FRow& A, const FString& Event, const FString& Subject, int64 Amount)
	{
		FRow Payload;
		Payload.SetStringField(TEXT("track"), Str(S, TEXT("track")));
		Payload.SetStringField(TEXT("collection"), Str(A, TEXT("collection")));
		Payload.SetStringField(TEXT("subject"), Subject);
		Payload.SetNumberField(TEXT("amount"), Amount);
		if (A.HasField(TEXT("occurrence"))) Payload.SetStringField(TEXT("occurrence"), Str(A, TEXT("occurrence")));
		C.Emit(Event, Payload);
	}

	bool DefineCollections(FESGContext& C, FRow& S, const FRow& A)
	{
		const auto* Definitions = Obj(A, TEXT("collections"));
		if (!Definitions) return !A.HasField(TEXT("collections")) || C.Fail(TEXT("invalid_collection"));
		for (const auto& Pair : Definitions->Values)
		{
			const auto* Def = AsRow(Pair.Value);
			if (!Def || !Id(Pair.Key) || !IdList(*Def, TEXT("seed")) ||
				!OptionalFields(*Def, EJson::Array, {TEXT("thresholds")})) return C.Fail(TEXT("invalid_collection"));
			const FString Unit = Str(*Def, TEXT("unit"), TEXT("entries"));
			if (Unit != TEXT("entries") && Unit != TEXT("sightings") && Unit != TEXT("variants"))
				return C.Fail(TEXT("invalid_collection"));
			int64 Prior = 0;
			for (const auto& V : Arr(*Def, TEXT("thresholds")))
			{
				const auto* Level = AsRow(V);
				if (!Level || Positive(*Level, TEXT("at")) <= Prior || Arr(*Level, TEXT("actions")).IsEmpty())
					return C.Fail(TEXT("invalid_collection_award"));
				Prior = Int(*Level, TEXT("at"));
			}
			auto& Progress = Ensure(Ensure(S, TEXT("collections")), Pair.Key);
			Progress.SetStringField(TEXT("unit"), Unit);
			Progress.SetArrayField(TEXT("thresholds"), Arr(*Def, TEXT("thresholds")));
			Progress.SetNumberField(TEXT("entries"), Arr(*Def, TEXT("seed")).Num());
			auto& Entries = Ensure(Ensure(S, TEXT("knowledge")), Pair.Key);
			for (const auto& V : Arr(*Def, TEXT("seed"))) Ensure(Entries, V->AsString()).SetBoolField(TEXT("seeded"), true);
		}
		return true;
	}

	bool Discover(FESGContext& C, FRow& S, const FRow& A)
	{
		const FString Entry = Str(A, TEXT("entry")), Name = Str(A, TEXT("collection")), Variant = Str(A, TEXT("variant"));
		if (!Id(Entry) || !Id(Name) || !OptionalIds(A, {TEXT("variant"), TEXT("occurrence")})) return C.Fail(TEXT("invalid_entry"));
		auto& Progress = Ensure(Ensure(S, TEXT("collections")), Name);
		if (Progress.HasField(TEXT("thresholds")) && !A.HasField(TEXT("occurrence"))) return C.Fail(TEXT("missing_occurrence"));
		if (A.HasField(TEXT("occurrence")))
		{
			auto& Seen = Ensure(Progress, TEXT("seen"));
			const FString Occurrence = Str(A, TEXT("occurrence"));
			if (Seen.HasField(Occurrence)) return C.Fail(TEXT("already_credited"));
			Seen.SetBoolField(Occurrence, true);
		}
		const FString Unit = Str(Progress, TEXT("unit"), TEXT("entries"));
		const int64 Before = Int(Progress, Unit);
		if (Int(Progress, TEXT("sightings")) >= MAX_int32) return C.Fail(TEXT("collection_limit"));
		auto& Entries = Ensure(Ensure(S, TEXT("knowledge")), Name);
		if (!Entries.HasField(Entry))
		{
			Progress.SetNumberField(TEXT("entries"), Int(Progress, TEXT("entries")) + 1);
			CollectionEvent(C, S, A, TEXT("discovery_added"), Entry, 1);
		}
		auto& Info = Ensure(Entries, Entry);
		Info.SetNumberField(TEXT("sightings"), Int(Info, TEXT("sightings")) + 1);
		Progress.SetNumberField(TEXT("sightings"), Int(Progress, TEXT("sightings")) + 1);
		if (!Variant.IsEmpty())
		{
			auto& Variants = Ensure(Info, TEXT("variants"));
			if (!Variants.HasField(Variant)) Progress.SetNumberField(TEXT("variants"), Int(Progress, TEXT("variants")) + 1);
			Variants.SetBoolField(Variant, true);
		}
		const int64 After = Int(Progress, Unit);
		for (const auto& V : Arr(Progress, TEXT("thresholds")))
		{
			const auto& Level = *AsRow(V);
			const int64 At = Int(Level, TEXT("at"));
			if (At <= Before || At > After) continue;
			Ensure(Progress, TEXT("pending")).SetObjectField(LexToString(At), Clone(Level));
			CollectionEvent(C, S, A, TEXT("milestone_reached"), Name, At);
		}
		C.Output->SetNumberField(TEXT("sightings"), Int(Info, TEXT("sightings")));
		C.Output->SetNumberField(TEXT("current"), After);
		return true;
	}

	bool Knowledge(FESGContext& C, FRow& S, const FRow& A)
	{
		const FString Name = Str(A, TEXT("collection")), Entry = Str(A, TEXT("entry")), Variant = Str(A, TEXT("variant"));
		if (!Id(Name) || !OptionalIds(A, {TEXT("entry"), TEXT("variant")}) || (!Variant.IsEmpty() && Entry.IsEmpty()))
			return C.Fail(TEXT("invalid_entry"));
		const auto* Stats = Obj(Ensure(S, TEXT("collections")), Name);
		const auto* Entries = Obj(Ensure(S, TEXT("knowledge")), Name);
		const auto* Info = Entries ? Obj(*Entries, Entry) : nullptr;
		const auto* Variants = Info ? Obj(*Info, TEXT("variants")) : nullptr;
		const bool bKnown = Entry.IsEmpty() ? Entries && !Entries->Values.IsEmpty() :
			Info && (Variant.IsEmpty() || (Variants && Variants->HasField(Variant)));
		C.Output->SetBoolField(TEXT("known"), bKnown);
		C.Output->SetBoolField(TEXT("value"), bKnown);
		C.Output->SetNumberField(TEXT("sightings"), Info ? Int(*Info, TEXT("sightings")) : 0);
		if (!Stats) return true;
		C.Output->SetNumberField(TEXT("current"), Int(*Stats, Str(*Stats, TEXT("unit"), TEXT("entries"))));
		C.Output->SetNumberField(TEXT("entries"), Int(*Stats, TEXT("entries")));
		C.Output->SetNumberField(TEXT("variants"), Int(*Stats, TEXT("variants")));
		for (const TCHAR* Field : {TEXT("pending"), TEXT("settled")})
			if (const auto* Claims = Obj(*Stats, Field))
				for (const auto& Pair : Claims->Values)
					Ensure(*C.Output, TEXT("awards")).SetBoolField(Pair.Key, FCString::Strcmp(Field, TEXT("settled")) == 0);
		return true;
	}

	bool ClaimDiscovery(FESGContext& C, FRow& S, const FRow& A)
	{
		const FString Name = Str(A, TEXT("collection")), Threshold = LexToString(Int(A, TEXT("at")));
		auto& Collections = Ensure(S, TEXT("collections"));
		if (!Obj(Collections, Name) || A.HasField(TEXT("metric"))) return C.Fail(TEXT("invalid_collection"));
		auto& Progress = Ensure(Collections, Name);
		auto& Pending = Ensure(Progress, TEXT("pending"));
		if (!Obj(Pending, Threshold)) return C.Fail(TEXT("no_claim"));
		auto Award = Clone(*Obj(Pending, Threshold));
		Pending.RemoveField(Threshold);
		Ensure(Progress, TEXT("settled")).SetStringField(Threshold, C.Request);
		if (!Steps(C, *Award, TEXT("actions"))) return false;
		CollectionEvent(C, S, A, TEXT("claim_settled"), Name, Int(A, TEXT("at")));
		return true;
	}
}
