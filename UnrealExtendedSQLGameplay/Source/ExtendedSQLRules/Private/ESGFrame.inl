// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Included by ESGPlan.cpp in namespace ESG. An optional projection is a read
// optimization only. Unsupported shapes go through the complete plan evaluator.

static FFrameProjection PoolProjection;
static bool (*AdvanceProjection)(const FJsonObject&) = nullptr;

void SetAdvanceProjection(bool (*CanAdvance)(const FJsonObject&))
{
	check(IsInGameThread());
	FWriteScopeLock Lock(ProjectionLock);
	++ProjectionGeneration;
	AdvanceProjection = CanAdvance;
}

void SetAttributeFrameProjection(FFrameProjection Projection)
{
	check(IsInGameThread());
	FWriteScopeLock Lock(ProjectionLock);
	++ProjectionGeneration;
	PoolProjection = Projection;
}

struct FFrameDraft
{
	FESQLCommand Batch;
	FESGResult Settlement;
	FFrameFootprint Footprint;
	/** Set by a complete settlement on shared rows. A pool frame only knows its events. */
	Storage::FScopePtr Before, After;
	bool bPrepared = false;
	bool bSubmitted = false;
	int64 ReadSteps = 0;
	/** The rows had moved on when the worker looked. */
	bool bStale = false;
};


void FOperation::ReadProjection(TSharedRef<FESQLSession> Session, FESQLStatement Query,
	TSharedRef<FFrameDraft> Draft, TFunction<void(const FESQLResult&)> Prepare, bool (FOperation::*Again)(TSharedRef<FESQLSession>))
{
	++Projections;
	auto Complete = [Self=AsShared(),Draft,Again,Epoch=Lane->Epoch](FESQLResult Data)
	{
		++Self->Cost.Reads;
		Self->Cost.ReadSteps += Draft->bSubmitted ? Draft->ReadSteps : Data.Steps;
		const int64 Tip=Self->Lane->Revision();
		if (Draft->bSubmitted)
		{
			// No speculative rows were published. Only adopt a committed result
			// over the same predecessor, never over a replacement or a later tip.
			Self->Cost.bProjected = true;
			if (Data.IsSuccess())
			{
				if (Self->Lane->Epoch == Epoch && (Tip < 0 || Tip == Draft->Settlement.Revision-1))
				{
					if (Draft->Footprint.ScopeRevision == Draft->Settlement.Revision)
					{
						Draft->Footprint.SessionRevision = Data.Revision;
						Self->Lane->Footprint = Draft->Footprint;
					}
					Self->TrackWrite(Draft->Settlement,Draft->After);
					Self->Trim();
				}
				else if (Tip < Draft->Settlement.Revision) Self->Lane->Forget();
			}
			else if (Self->Lane->Epoch == Epoch && (Data.Message==TEXT("revision_conflict") ||
				Data.Status==EESQLStatus::OutcomeUnknown || Data.Status==EESQLStatus::StorageFailed ||
				Data.Status==EESQLStatus::Damaged)) Self->Lane->Forget();
			return Self->FinishWrite(MoveTemp(Draft->Settlement),MoveTemp(Data),true);
		}
		const bool bReady=Data.IsSuccess() && Draft->bPrepared;
		// Plans that were submitted meanwhile come first. Prepare the same work after them.
		if (Data.IsSuccess() && (Draft->bStale || (bReady && Tip>=0 && Tip!=Draft->Settlement.Revision-1)) && Self->Projections<4)
		{
			const auto Db=Self->Database.Pin();
			if (Db && Db->IsOpen() && ((*Self).*Again)(Db.ToSharedRef())) return;
		}
		if (!bReady || (Tip>=0 && Tip!=Draft->Settlement.Revision-1)) return Self->Begin();
		Self->Cost.bProjected=true;
		Self->Commit(MoveTemp(Draft->Batch),MoveTemp(Draft->Settlement),Draft->Before,Draft->After);
	};
	// An earlier plan may still be preparing its write. Live save collectors
	// need the speculative tip synchronously, and only the host can advance
	// the world clock after deciding a plan. Retain their game-thread handoff.
	if (Lane->Busy > 1 || R.Now > Session->GetWorldTimeUs()/1000)
	{
		Session->ReadProjected(MoveTemp(Query), MoveTemp(Prepare), MoveTemp(Complete));
		return;
	}
	Session->WriteProjected(MoveTemp(Query),
		[Prepare=MoveTemp(Prepare),Draft,Tip=Lane->Revision(),Budget=Steps(Session->GetLimits(), true)](const FESQLResult& Data, FESQLCommand& Command)
		{
			Prepare(Data);
			if (!Draft->bPrepared) return false;
			if (Tip >= 0 && Tip != Draft->Settlement.Revision-1)
			{
				Draft->bStale = true;
				Draft->bPrepared = false;
				return false;
			}
			Draft->ReadSteps = Data.Steps;
			Draft->bSubmitted = true;
			Command = MoveTemp(Draft->Batch);
			Command.MaxSteps = Budget;
			return true;
		}, MoveTemp(Complete));
}

bool FOperation::TryAdvance(TSharedRef<FESQLSession> Session)
{
	if (!AdvanceProjection || R.Resolve || R.bPreview || R.Input.Len()>256 || (Lane->Tip && !Opening::IsReady(*Lane->Tip->Root)) ||
		!R.Input.Contains(TEXT("effect_advance"),ESearchCase::CaseSensitive)) return false;
	TSharedPtr<FJsonObject> Plan;
	if (!Decode(R.Input,Plan) || !Str(*Plan,TEXT("do")).Equals(TEXT("effect_advance"),ESearchCase::CaseSensitive) ||
		Plan->Values.Num()!=1+int32(Plan->HasField(TEXT("limit"))) ||
		(Plan->HasField(TEXT("limit")) && (Int(*Plan,TEXT("limit"))<1 || Int(*Plan,TEXT("limit"))>64))) return false;
	FWorkerDispatch Dispatch;
	if (!Dispatch.Capture(TEXT("rule_plan"),TEXT("rules")) ||
		!Dispatch.Capture(TEXT("effect_advance"),TEXT("effects")) ||
		!Dispatch.Capture(TEXT("attribute_modify"),TEXT("attributes"))) return false;
	Dispatch.FollowUps = FollowUps();
	Input = Plan;
	Canonical = LexToString(R.ExpectedRevision) + TEXT("/") + Json(*Plan);
	// The rows of the last plan are immutable, so the worker can settle on them directly.
	// Only a scope that nobody has used yet reads its rows here.
	const Storage::FScopePtr Tip = Catch() ? Lane->Tip : nullptr;
	FESQLStatement Query;
	Query.Sql = Storage::SnapshotSql(true,!Tip);
	Query.Parameters = Keys(R);
	auto Draft = MakeShared<FFrameDraft>();
	auto Prepare = [Self=AsShared(), Draft, Tip, Limits=Session->GetLimits(), Epoch=ProjectionGeneration,
		Dispatch=MoveTemp(Dispatch)](const FESQLResult& Data) mutable
	{
		FReadScopeLock Lock(ProjectionLock);
		if (Epoch!=ProjectionGeneration || !AdvanceProjection || !PoolProjection.Prepare) return;
		const double Start = Self->R.bTrace ? FPlatformTime::Seconds() : 0.;
		if (Tip && (Data.Rows.Num()!=1 || Data.Rows[0].Num()!=10 || Data.Rows[0][0].IntegerValue!=1)) return; // A stored answer.
		if (Tip && Data.Rows[0][5].IntegerValue!=Tip->Revision) { Draft->bStale=true; return; }
		const auto Before = Tip ? Tip : Storage::DecodeScope(Data);
		if (!Before || Self->R.Now<Before->Clock || !Opening::IsReady(*Before->Root) ||
			(Self->R.ExpectedRevision>=0 && Self->R.ExpectedRevision!=Before->Revision) ||
			!AdvanceProjection(*Before->Root)) return;
		// No authority handle, custom actions, guest resolver or project readers.
		// The shared rows stay as they are and the normal receipt writer runs on this worker.
		FESQLCommand Extra;
		TSharedPtr<FJsonObject> Changed;
		Draft->Settlement = EvaluateFor(Self->R,*Self->Input,*Before->Root,Changed,{},&Extra,nullptr,&Dispatch,nullptr,Self->Entropy);
		if (Dispatch.bUnsupported || !Draft->Settlement.bAccepted || !Extra.Statements.IsEmpty() ||
			!Self->WriteScope(*Before,Changed,Draft->Settlement,Draft->Batch,Extra,Limits,Draft->After).IsEmpty()) return;
		Draft->Before = Before;
		if (Self->R.bTrace)
		{
			Self->Measure(Draft->Batch);
			Self->Cost.ProjectionUs=(FPlatformTime::Seconds()-Start)*1e6;
		}
		Draft->bPrepared=true;
	};
	ReadProjection(Session,MoveTemp(Query),Draft,MoveTemp(Prepare),&FOperation::TryAdvance);
	return true;
}

bool FOperation::TryFrame(TSharedRef<FESQLSession> Session)
{
	const auto Projection = PoolProjection;
	static const FString ChangedEvent(TEXT("attribute_changed"));
	if (!Projection.Select || !Projection.Prepare || R.Resolve || R.bPreview || (Lane->Tip && !Opening::IsReady(*Lane->Tip->Root)) ||
		!R.Input.Contains(TEXT("attribute_settle"),ESearchCase::CaseSensitive) ||
		OwnerOf(TEXT("attribute_settle")) != TEXT("attributes") || FESGContext::EventOwner(ChangedEvent) != TEXT("attributes") ||
		!SafeDepth(R.Input)) return false;
	// Work that follows a new amount belongs to the evaluator. Ask who cares about these owners before going around it.
	TArray<bool (*)(const FJsonObject&, const FString&)> Cares;
	for (const auto& Entry : FollowUps())
	{
		if (!Entry.Value.Watches.ContainsByPredicate([](const FString& Watched) { return Watched == TEXT("attributes") || Watched == TEXT("rules") || Watched == TEXT("*"); })) continue;
		if (!Entry.Value.Concerns || !Lane->Tip) return false;
		Cares.Add(Entry.Value.Concerns);
	}
	// The rows know the followers also when frames have settled since. A frame changes nothing but amounts.
	const Storage::FScopePtr Known = Cares.Num() ? Lane->Tip : nullptr;
	if (Known) Lane->bUsed = true;
	const auto Limits = Session->GetLimits();
	if (Limits.MaxStatements < 7 || R.Input.Len() > Limits.MaxValueBytes / 3) return false;
	// Session revisions also cover SQL writes that bypass rule_scope. Never
	// use published totals if a pending writer could change the snapshot.
	const auto Cached = Lane->Footprint;
	const bool bReuse = !Session->NumPending() && Cached.SessionRevision == Session->GetRevision()
		&& (!Lane->Tip || Cached.ScopeRevision == Lane->Revision());
	FESQLStatement Q;
	Q.Parameters = Keys(R);
	Q.Parameters.Add(TEXT("plan"),FESQLValue::Text(R.Input));
	static const FString Active = FString(TEXT(R"SQL(WITH active AS MATERIALIZED (
 SELECT s.revision,s.clock_ms FROM rule_scope s
 WHERE s.scope=:scope AND NOT EXISTS(
 SELECT 1 FROM rule_receipt WHERE scope=:scope AND issuer=:issuer AND request=:request)
 AND NOT EXISTS(SELECT 1 FROM rule_record WHERE scope=:scope AND module='rules' AND family='readers')
 AND NOT EXISTS(SELECT 1 FROM rule_record WHERE scope=:scope AND module='rules' AND family='event_types' AND entity='attribute_changed')
 AND NOT EXISTS(SELECT 1 FROM rule_record WHERE scope=:scope AND module='attributes' AND family='owners')
 AND NOT EXISTS(SELECT 1 FROM rule_record WHERE scope=:scope AND module='rules' AND family='sessions' AND entity='current' AND json_extract(body,'$.v.status')='opening')
 AND EXISTS(SELECT 1 FROM rule_state WHERE scope=:scope AND module='attributes' AND @layout AND json_type(body,'$.owners')='object')
))SQL")).Replace(TEXT("@layout"),*ReadsLayout(TEXT("version")));
	// Numeric changes do not alter the fixed charges for owner and value
	// counters. A custom trigger on a written table may change other rows,
	// in which case use the full evaluator instead.
	static const FString Totals = TEXT(R"SQL(, sizes AS (
 SELECT count(*) AS n,sum(octet_length(body)+octet_length(module)+octet_length(family)+octet_length(entity))+count(*)*27 AS b,max(octet_length(body)) AS largest
 FROM rule_record WHERE scope=:scope
 UNION ALL SELECT count(*),sum(octet_length(owner)+octet_length(body))+count(*)*38,max(octet_length(body)) FROM attribute_owner WHERE scope=:scope
 UNION ALL SELECT count(*),sum(octet_length(owner)+octet_length(field)+octet_length(body))+count(*)*58,max(octet_length(body)) FROM attribute_value WHERE scope=:scope
 UNION ALL SELECT count(*),sum(octet_length(owner)+octet_length(provider)+octet_length(source)+octet_length(body))+count(*)*38,max(octet_length(body)) FROM attribute_source WHERE scope=:scope
 UNION ALL SELECT count(*),sum(octet_length(body))+count(*)*93,max(octet_length(body)) FROM rule_state WHERE scope=:scope AND module<>'rules'
 UNION ALL SELECT count(*),count(*)*161,0 FROM rule_fact WHERE scope=:scope
), budget AS (
 SELECT sum(n) AS row_count,sum(b) AS bytes,max(largest) AS largest FROM sizes
 HAVING NOT EXISTS (SELECT 1 FROM main.sqlite_schema WHERE type='trigger' AND tbl_name COLLATE NOCASE IN
 ('rule_scope','rule_state','attribute_owner','attribute_value','rule_event','rule_receipt','esql_meta'))
))SQL");
	// Read the changing header and at most 512 retained events plus one
	// overflow row. An invalid or noncontiguous sequence uses the full plan.
	static const FString Tail = FString(TEXT(R"SQL(, history AS (
 SELECT count(*) AS kept,coalesce(sum(octet_length(payload)),0)+count(*)*112 AS event_bytes,
  (SELECT min(seq) FROM rule_event WHERE scope=:scope) AS oldest,
  (SELECT max(seq) FROM rule_event WHERE scope=:scope) AS latest
 FROM (SELECT payload FROM rule_event WHERE scope=:scope LIMIT 513)
 HAVING coalesce(max(octet_length(payload)),0)+256<=:value_limit
)
 SELECT -1,revision,clock_ms,r.body,row_count,bytes,largest,kept,oldest,latest,coalesce(r.version,@newest),event_bytes
 FROM active CROSS JOIN budget CROSS JOIN history LEFT JOIN rule_state r ON r.scope=:scope AND r.module='rules'
 UNION ALL )SQL")).Replace(TEXT("@newest"),*LexToString(Storage::NewestLayout));
	static const FString MeasureAll = Active + Totals + Tail;
	static const FString Reuse = Active + TEXT(", budget(row_count,bytes,largest) AS (VALUES(0,0,0))") + Tail;
	Q.Parameters.Add(TEXT("value_limit"),FESQLValue::Integer(Limits.MaxValueBytes));
	Q.Sql = (bReuse ? Reuse : MeasureAll) + Projection.Select();
	// Consume the natural json_each order without a temporary sort. Preparation
	// checks the header and every index. Any different order uses the full plan.
	auto Draft = MakeShared<FFrameDraft>();
	auto Prepare = [Self=AsShared(), Draft, Limits, Projection, Known, Cares, Cached, bReuse, Epoch=ProjectionGeneration](const FESQLResult& Data)
	{
		FReadScopeLock Lock(ProjectionLock);
		if (Epoch!=ProjectionGeneration) return;
		for (int32 I=1; Known && I<Data.Rows.Num(); ++I)
			for (const auto Care : Cares) if (Data.Rows[I].Num()>1 && Care(*Known->Root,Data.Rows[I][1].TextValue)) return;
		const double StartedAt=Self->R.bTrace ? FPlatformTime::Seconds() : 0;
		if (Data.Rows.Num() < 2 || Data.Rows.Num() > 129) return;
		const auto& Head = Data.Rows[0];
		if (Head.Num()!=12 || Head[0].IntegerValue!=-1 || Head[10].IntegerValue<Storage::OldestLayout || Head[10].IntegerValue>Storage::NewestLayout) return;
		const auto& Request = Self->R;
		const int64 Before=Head[1].IntegerValue, Stamp=Head[2].IntegerValue;
		if (Before < 1 || Before >= 9007199254740991LL || Stamp < 0 || Stamp > Request.Now ||
			(Request.ExpectedRevision>=0 && Request.ExpectedRevision!=Before)) return;
		const int64 Count = Data.Rows.Num()-1;
		// Reserve space for one extra header, all new events and six changed
		// numeric fields per owner. Fall back for a close capacity decision.
		if (bReuse && Cached.ScopeRevision != Before) { Draft->bStale = true; return; }
		auto& Size = Draft->Footprint;
		Size.ScopeRevision = Before+1;
		Size.Rows = bReuse ? Cached.Rows : Head[4].IntegerValue;
		Size.Bytes = bReuse ? Cached.Bytes : Head[5].IntegerValue;
		Size.Largest = bReuse ? Cached.Largest : Head[6].IntegerValue;
		const bool bRules = Head[3].Type == EESQLType::Text;
		const int64 RuleBytes = bRules ? Utf8Bytes(Head[3].TextValue) : 0;
		if (Size.Rows+Head[7].IntegerValue+int64(bRules)+Count+2 > Limits.MaxRows ||
			FMath::Max(Size.Largest,RuleBytes)+256 > Limits.MaxValueBytes ||
			Size.Bytes+Head[11].IntegerValue+(bRules ? RuleBytes+93 : 0)+Count*1280+512 > Limits.MaxResultBytes) return;
		TSharedPtr<FJsonObject> Rules;
		if (!bRules) Rules = MakeShared<FJsonObject>();
		if ((bRules && !Decode(Head[3].TextValue,Rules)) || Rules->HasField(TEXT("readers")) ||
			(Rules->HasField(TEXT("history")) && !Obj(*Rules,TEXT("history")))) return;
		const int64 Seq=Int(*Rules,TEXT("seq"),Rules->HasField(TEXT("seq"))?-1:0);
		const int64 Trimmed=Int(*Rules,TEXT("trimmed"),Rules->HasField(TEXT("trimmed"))?-1:FMath::Max<int64>(0,Seq-512));
		if (Trimmed < 0 || Seq < Trimmed || Seq > 9007199254740991LL-Count || Seq-Trimmed > 512 ||
			Seq-Trimmed!=Head[7].IntegerValue ||
			(Seq>Trimmed && (Head[8].IntegerValue!=Trimmed+1 || Head[9].IntegerValue!=Seq))) return;
		// The game thread checked the sole event owner. The SQL snapshot excludes
		// counted events. No handler or live provider registry is needed here.
		FWorkerDispatch Dispatch;
		FESGContext C;
		C.Worker=&Dispatch;
		C.Scope=Request.Scope;
		C.Issuer=Request.Issuer;
		C.Now=Request.Now;
		FESQLStatement Write, OwnerWrite;
		FString Plan;
		// Keep the host event and its canonical SQL payload in lockstep. Re-reading
		// nine JSON fields for each hit would copy their keys and string values.
		C.Events.Reserve(Count);
		FString Events;
		Events.Reserve(Count*180);
		Events+=TEXT("[");
		FString Prefix = TEXT("{\"actor\":\"") + Request.Issuer + TEXT("\",\"after\":");
		FString StampField = TEXT(",\"at\":");
		AppendInteger(StampField,Request.Now);
		StampField += TEXT(",\"attribute\":\"");
		auto Emit=[&](const FString& Owner,const FString& Field,const FString& Source,int64 BeforeUnits,int64 AfterUnits)
		{
			// Only flat SQL names may be appended without escaping.
			if (!Id(Owner) || !Id(Field) || (!Source.IsEmpty() && !Id(Source))) { C.Fail(TEXT("invalid_event")); return; }
			const int64 NextSeq=Seq+C.Events.Num()+1;
			auto Event=MakeShared<FJsonObject>();
			Event->Values.Reserve(9);
			Event->SetStringField(TEXT("owner"),Owner);
			Event->SetStringField(TEXT("attribute"),Field);
			Event->SetStringField(TEXT("source"),Source);
			Event->SetNumberField(TEXT("before"),BeforeUnits);
			Event->SetNumberField(TEXT("after"),AfterUnits);
			Event->SetNumberField(TEXT("seq"),NextSeq);
			if (!C.Events.IsEmpty()) Events.AppendChar(TEXT(','));
			C.EmitOwned(ChangedEvent,MoveTemp(Event));
			Events += Prefix;
			AppendInteger(Events,AfterUnits);
			Events += StampField;
			Events += Field;
			Events += TEXT("\",\"before\":");
			AppendInteger(Events,BeforeUnits);
			Events += TEXT(",\"event\":\"attribute_changed\",\"owner\":\"");
			Events += Owner;
			Events += TEXT("\",\"seq\":");
			AppendInteger(Events,NextSeq);
			Events += TEXT(",\"source\":\"");
			Events += Source;
			Events += TEXT("\"}");
		};
		if (!Projection.Prepare(Request.Input,Data,C,Write,OwnerWrite,Plan,Emit) || Dispatch.bUnsupported ||
			C.Events.Num()!=Count || !C.Error.IsEmpty()) return;
		Events.AppendChar(TEXT(']'));
		auto& Result=Draft->Settlement;
		Result.bAccepted=true;
		Result.Output=Json(*C.Output);
		Result.Revision=Before+1;
		Result.Events=MoveTemp(C.Events);
		const int64 Through=FMath::Max<int64>(Trimmed,Seq+Count-512);
		Ensure(*Rules,TEXT("history"));
		Rules->SetNumberField(TEXT("seq"),Seq+Count);
		Rules->SetNumberField(TEXT("trimmed"),Through);
		const FString Header=Json(*Rules);
		// Events contain integer literals and validated ASCII ids only. The rules
		// header can contain user text, so it still needs a UTF-8 byte count.
		if (Events.Len()>Limits.MaxValueBytes || Utf8Bytes(Header)>Limits.MaxValueBytes) return;
		Self->Canonical=LexToString(Request.ExpectedRevision)+TEXT("/")+Plan;
		auto& Batch=Draft->Batch;
		Batch.DebugName=TEXT("gameplay_frame");
		Batch.bFullSync=true;
		Batch.Statements.Reserve(7);
		Self->Fence(Batch, Result, Limits, Before, Stamp);
		Self->AddOne(Batch,TEXT("INSERT INTO rule_state(scope,module,version,body) VALUES(:scope,'rules',:layout,:body) ")
			TEXT("ON CONFLICT(scope,module) DO UPDATE SET body=excluded.body"),
			{{TEXT("body"),FESQLValue::Text(Header)},{TEXT("layout"),FESQLValue::Integer(Storage::NewestLayout)}});
		for (auto* Update : {&Write,&OwnerWrite})
		{
			Update->ExpectedChanges=Count;
			Update->RefusalReason=TEXT("revision_conflict");
			Update->Parameters.Add(TEXT("scope"),FESQLValue::Text(Request.Scope));
			Batch.Statements.Add(MoveTemp(*Update));
		}
		if (Through>Trimmed)
			Self->AddOne(Batch,TEXT("DELETE FROM rule_event WHERE scope=:scope AND seq<=:through"),
				{{TEXT("through"),FESQLValue::Integer(Through)}},Through-Trimmed);
		Self->AddOne(Batch,TEXT("INSERT INTO rule_event(scope,seq,event,clock_ms,payload) ")
			TEXT("SELECT :scope,:start+key,'attribute_changed',:at,value FROM json_each(:events)"),
			{{TEXT("start"),FESQLValue::Integer(Seq+1)}, {TEXT("at"),FESQLValue::Integer(Request.Now)},
				{TEXT("events"),FESQLValue::Text(MoveTemp(Events))}},Count);
		if (!Self->R.bTransient && !Self->Receipt(Batch, Result, Limits)) return;
		if (Request.bTrace)
		{
			Self->Measure(Batch);
			Self->Cost.ProjectionUs=(FPlatformTime::Seconds()-StartedAt)*1e6;
		}
		Draft->bPrepared=true;
	};
	ReadProjection(Session,MoveTemp(Q),Draft,MoveTemp(Prepare),&FOperation::TryFrame);
	return true;
}
