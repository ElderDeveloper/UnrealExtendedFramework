// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectState.h"
#include "ESGEffectGrants.h"

namespace ESGEffects
{
bool Return(FEffects& E, const FRow& M, int64 Since)
{
	auto& C = E.C;
	const FString Handle = Str(*M,TEXT("handle")), Owner = Str(*M,TEXT("owner")), Group = Str(*M,TEXT("group"));
	const int64 Now = E.Time(*M);
	if (Now < Since) return C.Fail(TEXT("stale_clock"));
	auto Shift = [&](int64 Gap)
	{
		for (const TCHAR* K : {TEXT("end"),TEXT("next"),TEXT("blocked"),TEXT("retry_at")}) if (M->HasField(K)) M->SetNumberField(K,Int(*M,K) + Gap);
	};
	for (const TCHAR* K : {TEXT("capture_retry_at"),TEXT("capture_failures"),TEXT("capture_reason"),TEXT("hits"),TEXT("stacks"),TEXT("selected"),TEXT("tick_selected"),TEXT("guard_selected")}) M->RemoveField(K);
	// Time stood still for it. A named hold goes on counting from where it was.
	if (!M->HasField(TEXT("paused_at"))) Shift(Now - Since);
	auto& Freezes = Ensure(*M,TEXT("freezes"));
	const bool bAway = E.Away(Owner);
	if (bAway && !Freezes.HasField(TEXT("@owner")))
	{
		Freezes.SetBoolField(TEXT("@owner"),true);
		if (!M->HasField(TEXT("paused_at"))) M->SetNumberField(TEXT("paused_at"),Now);
	}
	else if (!bAway && Freezes.HasField(TEXT("@owner")))
	{
		// The owner came back while the effect was put aside.
		Freezes.RemoveField(TEXT("@owner"));
		if (Freezes.Values.IsEmpty() && M->HasField(TEXT("paused_at")))
		{
			Shift(Now - Int(*M,TEXT("paused_at")));
			M->RemoveField(TEXT("paused_at"));
		}
	}
	const auto* Policy = StackingOf(E.ProgramOf(*M));
	const auto Others = Policy && Str(*Policy,TEXT("by")) != TEXT("none") ? E.InGroup(Group) : TArray<FString>();
	if (!Others.IsEmpty())
	{
		// Others went on meanwhile. Their group accepts it like any new member, and a common clock is theirs.
		auto Strip = [](const FJsonObject& D) { auto P = Program(D); for (const TCHAR* K : {TEXT("revision"),TEXT("users"),TEXT("effect")}) P->RemoveField(K); return P; };
		if (!Same(FJsonValueObject(Strip(E.ProgramOf(*E.Member(Others[0])))),FJsonValueObject(Strip(E.ProgramOf(*M))))) return C.Fail(TEXT("program_conflict"));
		if (Others.Num() >= Int(*Policy,TEXT("max"),1)) return C.Fail(TEXT("stack_full"));
		const FJsonObject* First = nullptr;
		for (const FString& ID : Others) if (const auto* Other = E.Member(ID); !First || (First->HasField(TEXT("paused_at")) && !Other->HasField(TEXT("paused_at")))) First = Other;
		const int64 Base = Int(*First,TEXT("paused_at"),Now), Own = Int(*M,TEXT("paused_at"),Now);
		if (SharesClock(Policy) && First->HasField(TEXT("end"))) M->SetNumberField(TEXT("end"),Own + FMath::Max<int64>(0,Int(*First,TEXT("end")) - Base));
		if (Str(*Policy,TEXT("rhythm")) != TEXT("own") && First->HasField(TEXT("next")) && !M->HasField(TEXT("blocked"))) M->SetNumberField(TEXT("next"),Own + FMath::Max<int64>(0,Int(*First,TEXT("next")) - Base));
		M->SetStringField(TEXT("cue_group"),Str(*First,TEXT("cue_group"),Others[0]));
	}
	M->SetNumberField(TEXT("revision"),Int(*M,TEXT("revision")) + 1);
	const auto* Needs = Obj(E.ProgramOf(*M),TEXT("needs"));
	if (!Freezes.HasField(TEXT("@condition")))
	{
		// It may not be able to work here, or its number follows somebody who is not here. Then it rests until it can, like one
		// that has been running all the time.
		const auto* Work = Needs ? Obj(*Needs,TEXT("to_work")) : nullptr;
		FList Check;
		for (const TCHAR* K : {TEXT("inhibited"),TEXT("partial_hold")}) M->RemoveField(K);
		if ((Work && E.Match(*Work,*M) != 1) || !E.Capture(*M,TEXT("while_active"),Check)) M->SetBoolField(TEXT("inhibited"),true);
	}
	E.Table(TEXT("live")).SetObjectField(Handle,M);
	E.Enlist(Handle);
	if (Needs || M->HasField(TEXT("inhibited"))) E.AskAgain(*M);
	return E.Sync(Group);
}

// Unresolved payloads live outside the owner and the alarm. The public query
// returns status and revision only. Migration is an explicit trusted host input.
bool Recovery(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	TOptional<FReading> Reading;
	if (C.Operation == TEXT("effect_unresolved")) Reading.Emplace(C);
	FEffects E(C);
	if (!Reading && !E.Convert()) return E.Wait();
	const auto Key = Str(A,TEXT("recovery")), Owner = Str(A,TEXT("owner"));
	if (C.Operation == TEXT("effect_unresolved") && Key.IsEmpty())
	{
		// A list for whoever looks after the world.
		auto& List = Ensure(*C.Output,TEXT("records"));
		if (const auto* Rows = E.Family(TEXT("unresolved")))
			for (const FString& Name : World::SortedKeys(*Rows))
			{
				const auto* Known = E.Find(TEXT("unresolved"),Name);
				if (!Known) continue;
				const auto& Row = *Known;
				if (Row.HasField(TEXT("closed_at")) || (!Owner.IsEmpty() && Str(Row,TEXT("owner")) != Owner) || List.Values.Num() >= 128) continue;
				Quote(Ensure(List,Name),Row,{TEXT("owner"),TEXT("effect"),TEXT("status"),TEXT("reason"),TEXT("handle")},{TEXT("revision"),TEXT("frozen")});
			}
		C.Output->SetNumberField(TEXT("count"),List.Values.Num());
		return true;
	}
	if (!Id(Key) || !Id(Owner)) return C.Fail(TEXT("invalid_recovery"));
	auto Project = [&]()
	{
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetStringField(TEXT("recovery"),Key);
		Quote(*C.Output,*E.Find(TEXT("unresolved"),Key),{TEXT("owner"),TEXT("effect"),TEXT("status"),TEXT("handle"),TEXT("reason")},{TEXT("revision"),TEXT("generation"),TEXT("ordinal")});
	};
	const auto* Current = E.Find(TEXT("unresolved"),Key);
	const bool bImport = C.Operation == TEXT("effect_import");
	if (bImport || C.Operation == TEXT("effect_suspend"))
	{
		if (Current) return C.Fail(TEXT("duplicate_recovery"));
		if (!OptionalIds(A,{TEXT("delivery"),TEXT("provider")}) || !OptionalIntegers(A,{TEXT("version"),TEXT("generation")},1) || !OptionalFields(A,EJson::String,{TEXT("payload")})) return C.Fail(TEXT("invalid_recovery"));
		auto Record = MakeShared<FJsonObject>();
		Record->SetStringField(TEXT("recovery"),Key);
		Record->SetStringField(TEXT("owner"),Owner);
		Record->SetStringField(TEXT("issuer"),C.Issuer);
		Record->SetStringField(TEXT("status"),A.HasField(TEXT("delivery")) ? TEXT("pending") : TEXT("suspended"));
		Record->SetNumberField(TEXT("revision"),1);
		Record->SetNumberField(TEXT("frozen"),C.Now);
		for (const TCHAR* Field : {TEXT("delivery"),TEXT("provider"),TEXT("payload"),TEXT("version")}) if (A.HasField(Field)) Record->SetField(Field,A.TryGetField(Field));
		if (bImport)
		{
			if (!A.HasField(TEXT("generation")) || !A.HasField(TEXT("version")) || Str(A,TEXT("payload")).IsEmpty()) return C.Fail(TEXT("invalid_recovery"));
			Record->SetNumberField(TEXT("generation"),Int(A,TEXT("generation")));
		}
		else
		{
			const auto Handle = Str(A,TEXT("handle"));
			const auto Row = E.Hold(Handle);
			if (!Row || Str(*Row,TEXT("owner")) != Owner || Int(*Row,TEXT("revision")) != Int(A,TEXT("revision")) ||
				(A.HasField(TEXT("generation")) && Int(*Row,TEXT("generation")) != Int(A,TEXT("generation")))) return C.Fail(TEXT("changed_already"));
			if (Bool(*Row,TEXT("equipment_grant"))) return C.Fail(TEXT("active_item_grants"));
			if (A.HasField(TEXT("delivery")) && (!Row->HasField(TEXT("next")) || Int(*Row,TEXT("next")) > E.Time(*Row) || Row->HasField(TEXT("paused_at")))) return C.Fail(TEXT("invalid_delivery"));
			auto Kept = Clone(*Row);
			// The record is complete on its own. The catalog may change before anybody looks at it.
			Kept->SetObjectField(TEXT("program"),Clone(E.ProgramOf(*Row)));
			Kept->RemoveField(TEXT("pin"));
			for (const TCHAR* Field : {TEXT("handle"),TEXT("effect")}) Record->SetField(Field,Row->TryGetField(Field));
			for (const TCHAR* Field : {TEXT("generation"),TEXT("ordinal")}) Record->SetNumberField(Field,Int(*Row,Field));
			Record->SetNumberField(TEXT("frozen"),E.Time(*Row));
			if (Row->HasField(TEXT("clock"))) Record->SetField(TEXT("clock"),Row->TryGetField(TEXT("clock")));
			Record->SetObjectField(TEXT("member"),Kept);
			// Its planned controls rest with it.
			FList Controls;
			if (const auto* Steps = E.Family(TEXT("controls")))
				for (const FString& Order : World::SortedKeys(*Steps))
					if (const auto* Step = E.Find(TEXT("controls"),Order); Step && Str(*Step,TEXT("handle")) == Handle)
					{
						Controls.Add(MakeShared<FJsonValueObject>(Clone(*Step)));
						E.Erase(TEXT("controls"),Order);
						E.bQueueMoved = true;
					}
			if (!Controls.IsEmpty()) Record->SetArrayField(TEXT("controls"),Controls);
			const FString Group = Str(*Row,TEXT("group"));
			if (!E.Contribute(Handle,false)) return false;
			E.Delist(Handle);
			if (!E.Sync(Group) || !E.Reconcile()) return false;
		}
		E.Table(TEXT("unresolved")).SetObjectField(Key,Record);
		E.Index();
		Project();
		C.Emit(TEXT("effect_suspended"),*C.Output);
		return true;
	}
	if (!Current || Str(*Current,TEXT("owner")) != Owner || Str(*Current,TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("unknown_recovery"));
	if (C.Operation == TEXT("effect_unresolved")) { Project(); return true; }
	if (Int(A,TEXT("revision")) != Int(*Current,TEXT("revision"))) return C.Fail(TEXT("stale_recovery"));
	const auto Status = Str(*Current,TEXT("status"));
	if (Status == TEXT("recovered") || Status == TEXT("discarded")) return C.Fail(TEXT("settled"));
	const auto Record = Clone(*Current);
	const auto* Saved = Obj(*Record,TEXT("member"));
	FString Next;
	if (C.Operation == TEXT("effect_reconcile"))
	{
		if (Status != TEXT("pending") || Str(A,TEXT("delivery")) != Str(*Record,TEXT("delivery")) || !A.HasTypedField<EJson::Boolean>(TEXT("applied"))) return C.Fail(TEXT("invalid_delivery"));
		Record->SetBoolField(TEXT("applied"),Bool(A,TEXT("applied")));
		// An imported opaque operation confirmed as performed has no safe
		// replay. An existing member can resume after its confirmed ordinal.
		Next = !Saved && Bool(A,TEXT("applied")) ? TEXT("recovered") : TEXT("confirmed");
	}
	else if (Status == TEXT("pending")) return C.Fail(TEXT("outcome_unknown"));
	else if (C.Operation == TEXT("effect_discard"))
	{
		if (!Id(Str(A,TEXT("reason")))) return C.Fail(TEXT("invalid_reason"));
		Record->SetStringField(TEXT("reason"),Str(A,TEXT("reason")));
		if (Saved) E.Close(Str(*Saved,TEXT("chain")));
		Next = TEXT("discarded");
	}
	else
	{
		if (E.GenerationOf(Owner) != Int(*Record,TEXT("generation"))) return C.Fail(TEXT("stale_owner"));
		// What is due for the others comes first, or the returning effect would meet their past.
		if (!E.Barrier()) return false;
		if (Saved)
		{
			const auto Handle = Str(*Saved,TEXT("handle"));
			if (E.Member(Handle)) return C.Fail(TEXT("duplicate_member"));
			const auto* Rules = Obj(*Saved,TEXT("program"));
			if (!Rules || !Id(Handle) || Str(*Saved,TEXT("group")).IsEmpty() || Str(*Saved,TEXT("owner")) != Owner) return C.Fail(TEXT("invalid_member"));
			if (!CheckProgram(C,*Rules,true)) return false;
			const auto M = Clone(*Saved);
			// The present definition can be the same one. Then it is shared again.
			if (const auto* D = E.Definition(Str(*M,TEXT("effect"))); D && !M->HasField(TEXT("pin")) && Same(FJsonValueObject(MakeShared<FJsonObject>(*D)),*M->TryGetField(TEXT("program"))))
			{
				M->SetNumberField(TEXT("pin"),Int(*D,TEXT("revision")));
				M->RemoveField(TEXT("program"));
			}
			const int64 Since = Int(*Record,TEXT("frozen")), Gap = E.Time(*M) - Since;
			if (!Return(E,M,Since)) return false;
			if (Bool(*Record,TEXT("applied")))
			{
				E.Block(Handle,-1);
				auto& Live = E.Edit(Handle);
				Live.SetNumberField(TEXT("next"),Int(Live,TEXT("next")) + Int(Live,TEXT("period")));
				Live.SetNumberField(TEXT("ordinal"),Int(Live,TEXT("ordinal")) + 1);
			}
			for (const auto& V : Arr(*Record,TEXT("controls")))
			{
				auto Step = Clone(*V->AsObject());
				Step->SetNumberField(TEXT("due"),Int(*Step,TEXT("due")) + Gap);
				E.Table(TEXT("controls")).SetObjectField(LexToString(Int(*Step,TEXT("order"))),Step);
				E.bQueueMoved = true;
			}
			Record->SetStringField(TEXT("handle"),Handle);
			Record->SetNumberField(TEXT("ordinal"),Int(*E.Member(Handle),TEXT("ordinal")));
			if (!E.Reconcile()) return false;
		}
		else
		{
			const auto* Migration = Obj(A,TEXT("migrated"));
			if (!Migration || Int(A,TEXT("version")) != Int(*Record,TEXT("version"))) return C.Fail(TEXT("migration_required"));
			auto Spec = Clone(*Migration);
			Spec->SetStringField(TEXT("owner"),Owner);
			Spec->SetNumberField(TEXT("generation"),Int(*Record,TEXT("generation")));
			FAdmission How;
			How.bRestoring = true;
			if (!E.Apply(*Spec,How)) return false;
			Record->SetStringField(TEXT("handle"),Str(*C.Output,TEXT("handle")));
			Record->SetNumberField(TEXT("ordinal"),Int(*C.Output,TEXT("ordinal")));
		}
		Next = TEXT("recovered");
	}
	Record->SetStringField(TEXT("status"),Next);
	Record->SetNumberField(TEXT("revision"),Int(*Record,TEXT("revision")) + 1);
	if (Next != TEXT("confirmed"))
	{
		// Only the decision stays, and only until the host prunes it.
		for (const TCHAR* Field : {TEXT("member"),TEXT("payload"),TEXT("controls")}) Record->RemoveField(Field);
		Record->SetNumberField(TEXT("closed_at"),C.Now);
	}
	E.Table(TEXT("unresolved")).SetObjectField(Key,Record);
	E.Index();
	Project();
	C.Emit(TEXT("effect_recovery_changed"),*C.Output);
	return true;
}

/** Bring one group to the present definition. Timers, handles and what was read at the start stay. */
static bool MigrateGroup(FEffects& E, const FString& Group, const FString& To)
{
	auto& C = E.C;
	const auto Handles = E.InGroup(Group);
	const auto New = MakeShared<FJsonObject>(*E.Definition(To));
	const auto* Policy = StackingOf(*New);
	if (Lifetime(*New) == TEXT("instant")) return C.Fail(TEXT("incompatible_lifetime"));
	const auto Old = MakeShared<FJsonObject>(E.ProgramOf(*E.Member(Handles[0])));
	const auto* Before = StackingOf(*Old);
	if ((Policy != nullptr) != (Before != nullptr) || (Policy && Str(*Policy,TEXT("by"),TEXT("target")) != Str(*Before,TEXT("by"),TEXT("target")))) return C.Fail(TEXT("incompatible_group"));
	if (Policy && Handles.Num() > Int(*Policy,TEXT("max"),1)) return C.Fail(TEXT("stack_full"));
	if (Bool(*E.Member(Handles[0]),TEXT("equipment_grant")) && !SupportsItemGrant(*New)) return C.Fail(TEXT("incompatible_grant"));
	const FString From = Str(*E.Member(Handles[0]),TEXT("effect"));
	TArray<FString> Parts;
	Group.ParseIntoArray(Parts,TEXT("/"),false);
	if (Parts.Num() < 3) return C.Fail(TEXT("invalid_member"));
	Parts[2] = To;
	const FString Key = FString::Join(Parts,TEXT("/"));
	if (Key != Group && !E.InGroup(Key).IsEmpty()) return C.Fail(TEXT("incompatible_group"));
	for (const FString& Handle : Handles)
	{
		const auto M = Clone(*E.Member(Handle));
		const int64 Now = Int(*M,TEXT("paused_at"),E.Time(*M)), Revision = Int(*M,TEXT("pin"));
		E.Delist(Handle);
		M->RemoveField(TEXT("program"));
		M->SetStringField(TEXT("effect"),To);
		M->SetStringField(TEXT("group"),Key);
		M->SetNumberField(TEXT("pin"),Int(*New,TEXT("revision")));
		M->SetBoolField(TEXT("follows"),IsLiving(*New));
		for (const TCHAR* K : {TEXT("clock"),TEXT("hits"),TEXT("tick_calculated"),TEXT("selected"),TEXT("tick_selected"),TEXT("guard_selected"),TEXT("stacks"),TEXT("trouble"),TEXT("inhibited"),TEXT("partial_hold")}) M->RemoveField(K);
		if (New->HasField(TEXT("clock")) || Old->HasField(TEXT("clock")))
			if (Str(*New,TEXT("clock")) != Str(*Old,TEXT("clock"))) return C.Fail(TEXT("incompatible_clock"));
		if (New->HasField(TEXT("clock"))) M->SetField(TEXT("clock"),New->TryGetField(TEXT("clock")));
		// Keep a captured value where the new program still reads the same thing at the same place.
		auto Known = MakeShared<FJsonObject>();
		if (const auto* Taken = Obj(*M,TEXT("snapshots")))
		{
			TFunction<void(const FJsonObject&,TMap<FString,FString>&)> Slots = [&](const FJsonObject& Node, TMap<FString,FString>& Into)
			{
				if (Node.HasField(TEXT("slot"))) Into.Add(Str(Node,TEXT("slot")),Json(Node));
				for (const auto& Pair : Node.Values)
				{
					if (Pair.Value->Type == EJson::Object) Slots(*Pair.Value->AsObject(),Into);
					if (Pair.Value->Type == EJson::Array) for (const auto& V : Pair.Value->AsArray()) if (V->Type == EJson::Object) Slots(*V->AsObject(),Into);
				}
			};
			TMap<FString,FString> Then, Today;
			Slots(*Program(*Old),Then);
			Slots(*New,Today);
			for (const auto& Slot : Today)
				if (Then.FindRef(Slot.Key) == Slot.Value)
					if (const auto Value = Taken->HasField(Slot.Key) ? Taken->TryGetField(Slot.Key) : nullptr) Known->SetField(Slot.Key,Value);
		}
		M->SetObjectField(TEXT("snapshots"),Known);
		if (!E.Pin(*M)) return false;
		int64 Duration = 0, Period = 0;
		if (!E.Span(*New,TEXT("seconds"),TEXT("duration_ms"),*M,Duration) || !E.Span(*New,TEXT("period"),TEXT("period_ms"),*M,Period)) return C.Fail(TEXT("missing_number"));
		if (!Duration) { M->RemoveField(TEXT("end")); M->RemoveField(TEXT("duration")); }
		else
		{
			M->SetNumberField(TEXT("end"),M->HasField(TEXT("end")) ? FMath::Min(Int(*M,TEXT("end")),Now+Duration) : Now+Duration);
			if (Obj(*New,TEXT("seconds")) || Obj(*New,TEXT("duration_ms"))) M->SetNumberField(TEXT("duration"),Duration); else M->RemoveField(TEXT("duration"));
		}
		if (!Period) for (const TCHAR* K : {TEXT("next"),TEXT("period"),TEXT("blocked")}) M->RemoveField(K);
		else
		{
			M->SetNumberField(TEXT("next"),M->HasField(TEXT("next")) ? FMath::Min(Int(*M,TEXT("next")),Now+Period) : Now+Period);
			M->SetNumberField(TEXT("period"),Period);
		}
		if (Policy && Policy->HasField(TEXT("strength")))
		{
			double Strength;
			if (!E.Number(*Policy,TEXT("strength"),*M,Strength)) return C.Fail(TEXT("missing_strength"));
			M->SetNumberField(TEXT("strength"),Strength);
		}
		M->SetNumberField(TEXT("revision"),Int(*M,TEXT("revision"))+1);
		E.Table(TEXT("live")).SetObjectField(Handle,M);
		E.Enlist(Handle);
		auto Notice = MakeShared<FJsonObject>();
		Notice->SetStringField(TEXT("handle"),Handle);
		Notice->SetStringField(TEXT("owner"),Str(*M,TEXT("owner")));
		Notice->SetStringField(TEXT("effect"),To);
		Notice->SetStringField(TEXT("from_effect"),From);
		Notice->SetNumberField(TEXT("from"),Revision);
		Notice->SetNumberField(TEXT("to"),Int(*New,TEXT("revision")));
		C.EmitOwned(TEXT("effect_migrated"),Notice);
	}
	return E.Sync(Key) && E.Reconcile();
}

/** Running effects keep the definition that they started with. After a patch the host can bring them to the present one,
 * follow a rename, or end what the new version does not have any more. One page at a time. */
bool Migrate(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	if (!E.Barrier()) return false;
	const FString Handle = Str(A,TEXT("handle")), Owner = Str(A,TEXT("owner"));
	const auto* Named = Handle.IsEmpty() ? nullptr : E.Member(Handle);
	const FString Effect = Named ? Str(*Named,TEXT("effect")) : Str(A,TEXT("effect")), To = Str(A,TEXT("to"),Effect);
	const int64 Limit = Int(A,TEXT("limit"),16), After = Int(A,TEXT("after"));
	const bool bRetire = Bool(A,TEXT("retire"));
	if (!Handle.IsEmpty() && !Named) return C.Fail(TEXT("ended"));
	if (!Id(Effect) || !Id(To) || Limit < 1 || Limit > 64 || After < 0 || !OptionalFields(A,EJson::Boolean,{TEXT("retire")}) || !OptionalIds(A,{TEXT("owner"),TEXT("why")})) return C.Fail(TEXT("invalid_migration"));
	if (!bRetire && !E.Definition(To)) return C.Fail(TEXT("unknown_effect"));
	TArray<FString> Groups;
	TArray<int64> Marks;
	bool bMore = false;
	for (const FString& Other : Named ? TArray<FString>{Handle} : Owner.IsEmpty() ? E.Everybody() : E.Ordered(Owner))
	{
		const auto& M = *E.Member(Other);
		const int64 Order = Int(M,TEXT("sequence"));
		if (Str(M,TEXT("effect")) != Effect || (!Named && Order <= After) || Groups.Contains(Str(M,TEXT("group")))) continue;
		if (!bRetire && To == Effect && Int(M,TEXT("pin")) == Int(*E.Definition(To),TEXT("revision")) && !M.HasField(TEXT("program"))) continue;
		if (Groups.Num() >= Limit || C.Events.Num() > 128) { bMore = true; break; }
		Groups.Add(Str(M,TEXT("group")));
		Marks.Add(Order);
	}
	int32 Count = 0;
	auto Refused = MakeShared<FJsonObject>();
	int64 Through = After;
	for (int32 I=0; I<Groups.Num(); ++I)
	{
		const auto Members = E.InGroup(Groups[I]);
		FString Refusal;
		if (!Members.IsEmpty() && E.Try([&]
		{
			if (!bRetire) return MigrateGroup(E,Groups[I],To);
			for (const FString& Other : Members)
			{
				if (Bool(*E.Member(Other),TEXT("equipment_grant"))) return C.Fail(TEXT("active_item_grants"));
				if (!E.End(Other,C.Now,EEnd::Removed,Str(A,TEXT("why"),TEXT("migrated")))) return false;
			}
			return E.Reconcile();
		},Refusal)) ++Count;
		else if (IsCapacity(Refusal)) { if (!I) return C.Fail(Refusal); bMore = true; break; }
		else if (!Refusal.IsEmpty()) Refused->SetStringField(Members[0],Refusal);
		Through = Marks[I];
	}
	E.Index();
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("count"),Count);
	C.Output->SetBoolField(TEXT("more"),bMore);
	C.Output->SetNumberField(TEXT("after"),Through);
	C.Output->SetObjectField(TEXT("refused"),Refused);
	return true;
}

/** True if Value names the effect. Then it is a private copy with the new name. */
static bool FollowName(TSharedPtr<FJsonValue>& Value, const FString& From, const FString& To, bool bNamed)
{
	if (!Value) return false;
	if (Value->Type == EJson::String)
	{
		if (!bNamed || !Value->AsString().Equals(From,ESearchCase::CaseSensitive)) return false;
		Value = MakeShared<FJsonValueString>(To);
		return true;
	}
	if (Value->Type == EJson::Array)
	{
		auto Items = Value->AsArray();
		bool bFound = false;
		for (auto& Item : Items) bFound |= FollowName(Item,From,To,bNamed);
		if (bFound) Value = MakeShared<FJsonValueArray>(MoveTemp(Items));
		return bFound;
	}
	if (Value->Type != EJson::Object) return false;
	TSharedPtr<FJsonObject> Next;
	for (const auto& Pair : Value->AsObject()->Values)
	{
		auto Child = Pair.Value;
		if (!FollowName(Child,From,To,Listed(TEXT("effect effects effect_id rest_effect"),FString(*Pair.Key)))) continue;
		if (!Next) Next = MakeShared<FJsonObject>(*Value->AsObject());
		Next->SetField(Pair.Key,Child);
	}
	if (Next) Value = MakeShared<FJsonValueObject>(Next);
	return Next.IsValid();
}

/** The same effect gets another name, in one plan: its definition, everything that runs, waits or is suspended, and
 * whatever other features have written down. A definition that the project has published under the new name already
 * stays. What runs goes on with the old rules then, until effect_migrate. */
bool Rename(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	const FString From = Str(A,TEXT("effect")), To = Str(A,TEXT("to"));
	FEffects E(C);
	// A project renames together with its definitions, before a world of a former release is opened.
	if (!E.IsFormer()) E.Convert();
	const auto Held = [&](const FString& Name) { const auto* D = E.Definition(Name); return D ? TSharedPtr<FJsonObject>(MakeShared<FJsonObject>(*D)) : nullptr; };
	const auto Old = Held(From), New = Held(To);
	if (!Id(From) || !Id(To) || From == To) return C.Fail(TEXT("invalid_rename"));
	if (!Old && !New) return C.Fail(TEXT("unknown_effect"));
	if (New && UsedByItems(*C.Root,From) && !SupportsItemGrant(*New)) return C.Fail(TEXT("incompatible_grant"));
	auto Plain = [](const FJsonObject& D) { auto Copy = MakeShared<FJsonObject>(D); for (const TCHAR* K : {TEXT("effect"),TEXT("revision"),TEXT("users")}) Copy->RemoveField(K); return Copy; };
	const bool bSame = Old && New && Same(FJsonValueObject(Plain(*Old)),FJsonValueObject(Plain(*New)));
	int64 Count = 0;
	for (const FString& Handle : E.Everybody())
	{
		if (Str(*E.Member(Handle),TEXT("effect")) != From) continue;
		auto& M = E.Edit(Handle);
		if (New && M.HasField(TEXT("pin")))
		{
			if (bSame && Int(M,TEXT("pin")) == Int(*Old,TEXT("revision"))) M.SetNumberField(TEXT("pin"),Int(*New,TEXT("revision")));
			else
			{
				const auto Kept = Clone(E.ProgramOf(M));
				for (const TCHAR* K : {TEXT("revision"),TEXT("users")}) Kept->RemoveField(K);
				M.SetObjectField(TEXT("program"),Kept);
				M.RemoveField(TEXT("pin"));
			}
		}
		M.SetStringField(TEXT("effect"),To);
		M.SetNumberField(TEXT("revision"),Int(M,TEXT("revision")) + 1);
		++Count;
	}
	/** Owner, generation and effect are the first three parts of every group. */
	auto Regroup = [&](FJsonObject& M)
	{
		TArray<FString> Parts;
		Str(M,TEXT("group")).ParseIntoArray(Parts,TEXT("/"),false);
		if (Parts.Num() < 3 || Parts[2] != From) return;
		Parts[2] = To;
		M.SetStringField(TEXT("group"),FString::Join(Parts,TEXT("/")));
	};
	for (const FString& Handle : E.Everybody()) if (Str(*E.Member(Handle),TEXT("effect")) == To) Regroup(E.Edit(Handle));
	// Definitions move with their revisions, so what runs finds them again.
	for (const TCHAR* Name : {TEXT("catalog"),TEXT("programs")})
	{
		if (New || !E.Family(Name)) continue;
		for (const FString& Key : World::SortedKeys(*E.Family(Name)))
		{
			const FString Tail = Key == From ? FString() : Key.StartsWith(From + TEXT("@"),ESearchCase::CaseSensitive) ? Key.Mid(From.Len()) : FString(TEXT("-"));
			if (Tail == TEXT("-") || !E.Find(Name,Key)) continue;
			const auto D = Clone(*E.Find(Name,Key));
			E.Erase(Name,Key);
			E.Table(Name).SetObjectField(To + Tail,D);
		}
	}
	if (New)
	{
		E.Erase(TEXT("catalog"),From);
		if (E.Family(TEXT("programs")))
			for (const FString& Key : World::SortedKeys(*E.Family(TEXT("programs")))) if (Key.StartsWith(From + TEXT("@"),ESearchCase::CaseSensitive)) E.Erase(TEXT("programs"),Key);
		// Children and launches of the old definition take a copy along.
		for (const TCHAR* Name : {TEXT("queue"),TEXT("prepared")})
			if (E.Family(Name))
				for (const FString& Key : World::SortedKeys(*E.Family(Name)))
					if (const auto* Job = E.Find(Name,Key); Job && Str(*Job,TEXT("effect")) == From && Job->HasField(TEXT("pin")))
					{
						auto& Row = Ensure(E.Table(Name),Key);
						Row.RemoveField(TEXT("pin"));
						// A launch has frozen a copy of its own.
						if (Obj(Row,TEXT("program"))) continue;
						if (!bSame && Old) Row.SetObjectField(TEXT("program"),Clone(*Old)); else Row.SetNumberField(TEXT("pin"),Int(*New,TEXT("revision")));
					}
	}
	for (const TCHAR* Name : {TEXT("catalog"),TEXT("programs"),TEXT("actions"),TEXT("live"),TEXT("queue"),TEXT("prepared"),TEXT("unresolved"),TEXT("sets"),TEXT("arrivals")})
	{
		if (!E.Family(Name)) continue;
		for (const FString& Key : World::SortedKeys(*E.Family(Name)))
		{
			auto Row = E.Family(Name)->TryGetField(Key);
			if (!FollowName(Row,From,To,false)) continue;
			const auto Next = Clone(*Row->AsObject());
			// A grant without a name of its own is called like its effect. One that has such a name keeps it.
			const bool bCalled = FString(Name) == TEXT("sets") && Arr(*Next,TEXT("grants")).ContainsByPredicate([&](const auto& V)
				{ return V->Type == EJson::Object && !V->AsObject()->HasField(TEXT("grant")) && Str(*V->AsObject(),TEXT("effect")) == To; });
			if (bCalled)
				for (const TCHAR* Part : {TEXT("members"),TEXT("refused")})
				{
					const auto* Places = Obj(*Next,Part);
					if (!Places) continue;
					auto Moved = MakeShared<FJsonObject>();
					for (const auto& Pair : Places->Values)
						Moved->SetField(FString(*Pair.Key).EndsWith(TEXT("/") + From,ESearchCase::CaseSensitive) ? FString(*Pair.Key).LeftChop(From.Len()) + To : FString(*Pair.Key),Pair.Value);
					Next->SetObjectField(Part,Moved);
				}
			// The effects that it has given carry the name of the grant as well, in the key of their group too.
			if (const auto* Places = bCalled ? Obj(*Next,TEXT("members")) : nullptr)
				for (const FString& Place : World::SortedKeys(*Places))
				{
					FString Handle, Life;
					if (!Place.EndsWith(TEXT("/") + To,ESearchCase::CaseSensitive) || !Str(*Places,Place).Split(TEXT("/"),&Handle,&Life)) continue;
					if (const auto* Given = E.Member(Handle); !Given || Str(*Given,TEXT("grant")) != From) continue;
					auto& M = E.Edit(Handle);
					M.SetStringField(TEXT("grant"),To);
					TArray<FString> Parts;
					Str(M,TEXT("group")).ParseIntoArray(Parts,TEXT("/"),false);
					// Owner, life, effect, provider, source, grant.
					if (Parts.Num() < 6 || Parts[5] != From) continue;
					Parts[5] = To;
					M.SetStringField(TEXT("group"),FString::Join(Parts,TEXT("/")));
				}
			if (Obj(*Next,TEXT("member"))) Regroup(Ensure(*Next,TEXT("member")));
			E.Table(Name).SetObjectField(Key,Next);
		}
	}
	// Groups, owners and readers are written anew from the members. A former release has none that would stay.
	bool bChanged = false;
	if (!E.IsFormer() && !E.Verify(true,bChanged)) return false;
	E.Index();
	FJsonObject Others;
	Others.SetStringField(TEXT("kind"),TEXT("effect"));
	Others.SetStringField(TEXT("from"),From);
	Others.SetStringField(TEXT("to"),To);
	if (!C.Run(TEXT("rule_rename"),Others)) return false;
	Count += Int(*C.Output,TEXT("count"));
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("count"),Count);
	return true;
}
}
