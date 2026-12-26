// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"

namespace ESGEffects
{
	// Called on the detached headers before any attribute fields are attached.
	// Only an isolated end may use this selection. CanAdvanceInWorker checks
	// every program and target generation again before execution. An end
	// withdraws its own contribution, so origin and other bindings need no
	// attribute data unless they also have a due member of their own.
	bool PickAdvanceOwners(const FJsonObject& State, int64 Now, TSet<FString>& Owners)
	{
		using namespace ESG;
		const auto* Effects = Obj(State,TEXT("effects"));
		const auto* Live = Effects ? Obj(*Effects,TEXT("live")) : nullptr;
		if (!Live || Live->Values.IsEmpty() || Effects->HasField(TEXT("watches")) || Effects->HasField(TEXT("retry_head"))) return false;
		int64 Earliest = MAX_int64;
		for (const auto& Entry : Live->Values)
		{
			const auto* M = Obj(*Live,Entry.Key);
			if (!M || M->HasField(TEXT("next")) || M->HasField(TEXT("paused_at")) || Bool(*M,TEXT("follows"),true)) return false;
			const int64 Due = Int(*M,TEXT("end"),-1);
			if (Due<0) return false;
			Earliest = FMath::Min(Earliest,Due);
			if (Due>Now) continue;
			const auto Owner = Str(*M,TEXT("owner"));
			if (!Id(Owner)) return false;
			Owners.Add(Owner);
		}
		return Earliest==Int(*Effects,TEXT("wake_at"),-1);
	}

	// Rules checks the outer command and supplies exactly two frozen native
	// handlers. Admit only isolated timer ends which can call attribute_modify.
	// Read the detached snapshot only, never the provider or module registry.
	bool CanAdvanceInWorker(const FJsonObject& State)
	{
		using namespace ESG;
		const auto* Effects = Obj(State,TEXT("effects"));
		const auto* Attributes = Obj(State,TEXT("attributes"));
		const auto* Owners = Attributes ? Obj(*Attributes,TEXT("owners")) : nullptr;
		const auto* Live = Effects ? Obj(*Effects,TEXT("live")) : nullptr;
		if (!Live || Live->Values.IsEmpty() || !Owners || !Effects->HasTypedField<EJson::Number>(TEXT("wake_at")) ||
			Effects->HasField(TEXT("retry_head")) || Effects->HasField(TEXT("watches"))) return false;
		for (const auto* Name : {TEXT("controls"),TEXT("queue"),TEXT("retry_queue"),TEXT("away")})
		{
			if (!Effects->HasField(Name)) continue;
			const auto* Rows = Obj(*Effects,Name);
			if (!Rows || !Rows->Values.IsEmpty()) return false;
		}
		for (const auto& Entry : Live->Values)
		{
			const auto* M = Obj(*Live,Entry.Key);
			const auto* D = M ? Obj(*M,TEXT("program")) : nullptr;
			if (!D || Bool(*M,TEXT("follows"),true) || Int(*M,TEXT("end"),-1)<0 || Int(*M,TEXT("sequence"))<=0 ||
				Str(*M,TEXT("handle"))!=Entry.Key || !Bool(*M,TEXT("selected"))) return false;
			for (const auto* Key : {TEXT("next"),TEXT("period"),TEXT("blocked"),TEXT("capture_retry_at"),TEXT("paused_at"),TEXT("suppressed"),
				TEXT("inhibited"),TEXT("equipment_grant"),TEXT("calculated"),TEXT("partial_hold")})
				if (M->HasField(Key)) return false;
			for (const auto* Key : {TEXT("on_tick"),TEXT("alters"),TEXT("stacking"),TEXT("starts"),TEXT("needs"),TEXT("reacts"),TEXT("shows"),TEXT("calculates"),
				TEXT("period"),TEXT("period_ms"),TEXT("at_once")})
				if (D->HasField(Key)) return false;
			if (D->HasField(TEXT("while_active")) && !D->HasTypedField<EJson::Array>(TEXT("while_active"))) return false;
			const auto* Target = Obj(*Owners,Str(*M,TEXT("owner")));
			if (!Target || Target->HasField(TEXT("quarantine")) || Int(*Target,TEXT("generation"))!=Int(*M,TEXT("generation"),-1)) return false;
			for (const auto& Part : Arr(*D,TEXT("while_active")))
			{
				if (!Part || Part->Type!=EJson::Object) return false;
				const auto& Term = *Part->AsObject();
				if (!Term.HasTypedField<EJson::Number>(TEXT("amount")) || Term.HasField(TEXT("if")) || Term.HasField(TEXT("from"))) return false;
			}
		}
		return true;
	}
}
