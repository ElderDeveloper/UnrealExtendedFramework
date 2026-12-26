// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGPlan.h"
#include "ESGStorage.h"
#include "ESGOccurrences.h"
#include "ESGWorkerDispatch.h"
#include "Misc/ScopeRWLock.h"
#include "ESGNamedRules.h"
#include "ESQLAttachmentComponent.h"

namespace ESG
{
	// One revision guards all modules in a scope, including absent rows. Keep receipts
	// separately so an old operation never has to re-run its resolver after a restart.
	FString Storage::RecordSchema()
	{
		return TEXT("CREATE TABLE rule_scope(scope TEXT PRIMARY KEY,revision INTEGER NOT NULL,clock_ms INTEGER NOT NULL) STRICT, WITHOUT ROWID;")
			TEXT("CREATE TABLE rule_state(scope TEXT NOT NULL,module TEXT NOT NULL,version INTEGER NOT NULL,body TEXT NOT NULL CHECK(json_valid(body)),PRIMARY KEY(scope,module)) STRICT, WITHOUT ROWID;")
			TEXT("CREATE TABLE rule_fact(scope TEXT NOT NULL,owner TEXT NOT NULL,fact TEXT NOT NULL,amount INTEGER NOT NULL CHECK(amount BETWEEN -9007199254740991 AND 9007199254740991),PRIMARY KEY(scope,owner,fact)) STRICT, WITHOUT ROWID;")
			TEXT("CREATE TABLE rule_event(scope TEXT NOT NULL,seq INTEGER NOT NULL CHECK(seq>0),event TEXT NOT NULL,clock_ms INTEGER NOT NULL CHECK(clock_ms>=0),payload TEXT NOT NULL CHECK(json_valid(payload)),PRIMARY KEY(scope,seq)) STRICT, WITHOUT ROWID;")
			TEXT("CREATE TABLE rule_record(scope TEXT NOT NULL,module TEXT NOT NULL,family TEXT NOT NULL,entity TEXT NOT NULL,body TEXT NOT NULL CHECK(json_valid(body)),PRIMARY KEY(scope,module,family,entity)) STRICT, WITHOUT ROWID;")
			TEXT("CREATE TABLE rule_receipt(scope TEXT NOT NULL,issuer TEXT NOT NULL,request TEXT NOT NULL,input TEXT NOT NULL,outcome TEXT NOT NULL,PRIMARY KEY(scope,issuer,request)) STRICT, WITHOUT ROWID;");
	}

	FString Schema()
	{
		return Storage::RecordSchema() + FESQLAttachmentStore::Schema() + Storage::AttributeSchema();
	}

	static FESGResult EvaluateFor(const FESGRequest& Request, const FJsonObject& Plan, TSharedRef<FJsonObject>& State,
		TWeakPtr<FESQLSession> Authority, FESQLCommand* ExtraWrites = nullptr, const FJsonObject* SqlAnswers = nullptr, FWorkerDispatch* Worker = nullptr, FNoteIndex* NoteIndex = nullptr)
	{
		FESGContext C;
		C.Authority = Authority;
		C.Worker = Worker;
		C.NoteIndex = NoteIndex;
		C.ExtraWrites = ExtraWrites;
		C.SqlAnswers = SqlAnswers;
		C.Issuer = Request.Issuer;
		C.Scope = Request.Scope;
		C.Request = Request.Request;
		C.Now = Request.Now;
		// Database snapshots are owned by this attempt. No other reader retains
		// them. A failed attempt discards the image and the row diff is immutable.
		C.Root = ExtraWrites && !Request.Resolve ? State : Clone(*State);
		C.bResolvedIntent = bool(Request.Resolve);
		if (!Request.Resolve && Str(Plan,TEXT("do")) == TEXT("rule_page")) C.Page = &Plan;
		FESGResult Result;
		if (!C.Run(TEXT("rule_plan"), Plan))
		{
			Result.Reason = C.Error;
			Result.Step = C.FailedStep;
			return Result;
		}
		if (C.Events.Num() || Obj(*C.Root,TEXT("rules")))
		{
			auto& Rules = C.State(TEXT("rules"));
			auto& History = Ensure(Rules, TEXT("history"));
			int64 Seq = Int(Rules, TEXT("seq"));
			int64 Trimmed = Int(Rules,TEXT("trimmed"),FMath::Max<int64>(0,Seq-512));
			int64 Through = FMath::Max<int64>(0, Seq+C.Events.Num()-512);
			if (const auto* Readers = Obj(Rules,TEXT("readers")))
				for (const auto& Reader : Readers->Values)
					Through = FMath::Min(Through,Int(*Readers,Reader.Key));
			// Slow readers can pin older evidence. Apply backpressure instead of
			// acknowledging a write that would permanently strand an active reader.
			if (Seq + C.Events.Num() - Through > 4096)
			{
				Result.Reason = TEXT("reader_behind");
				return Result;
			}
			for (const auto& Event : C.Events)
			{
				Event->AsObject()->SetNumberField(TEXT("seq"), ++Seq);
				History.SetField(LexToString(Seq), Event);
			}
			while (Trimmed < Through) History.RemoveField(LexToString(++Trimmed));
			Rules.SetNumberField(TEXT("trimmed"),Trimmed);
			Rules.SetNumberField(TEXT("seq"), Seq);
		}
		if (!Request.bPreview) State = C.Root;
		Result.bAccepted = true;
		Result.Output = Json(*C.Output);
		Result.Events = MoveTemp(C.Events);
		return Result;
	}

	FESGResult Evaluate(const FESGRequest& Request, const FJsonObject& Plan, TSharedRef<FJsonObject>& State)
	{
		return EvaluateFor(Request,Plan,State,{});
	}

	using FBindings = TMap<FString,FESQLValue>;
	static FBindings Keys(const FESGRequest& R)
	{
		return {{TEXT("scope"),FESQLValue::Text(R.Scope)}, {TEXT("issuer"),FESQLValue::Text(R.Issuer)},
			{TEXT("request"),FESQLValue::Text(R.Request)}};
	}

	struct FFrameDraft;
	class FOperation : public TSharedFromThis<FOperation>
	{
	public:
		TWeakPtr<FESQLSession> Database;
		FESGRequest R;
		TFunction<void(FESGResult)> Reply;
		TSharedPtr<FJsonObject> Input;
		FString Canonical;
		FNoteIndex Notes;
		int32 Attempts = 0;
		int32 PageSize = 0;
		int32 ReadRetries = 0;
		FESGCost Cost;
		FString PendingRefusal;
		int64 RefusedAt = -1;
		int32 RefusedStep = 0;
		double Started = 0;
		void Measure(const FESQLCommand& Batch)
		{
			Cost.Statements += Batch.Statements.Num();
			for (const auto& Statement : Batch.Statements)
				for (const auto& Pair : Statement.Parameters)
				{
					const auto& Value=Pair.Value;
					switch (Value.Type)
					{
					case EESQLType::Text: Cost.BoundBytes+=FTCHARToUTF8(*Value.TextValue).Length(); break;
					case EESQLType::Blob: Cost.BoundBytes+=Value.BlobValue.Num(); break;
					case EESQLType::Null: break;
					default: Cost.BoundBytes+=8; break;
					}
				}
		}
		void Capacity(const FString& Reason)
		{
			if (PageSize <= 1) return Stop(Reason);
			// Re-read after rollback. The full input remains the receipt identity, including
			// the part that will be submitted separately with a new cursor and request ID.
			++Cost.Reductions;
			PageSize /= 2;
			Load();
		}
		void Finish(FESGResult Result)
		{
			if (R.Disclose && !R.Disclose())
			{
				Result.Output.Reset();
				Result.Events.Reset();
				Result.Step = 0;
				Result.Reason = TEXT("private");
			}
			else if (R.bTrace)
			{
				Cost.ElapsedMs = (FPlatformTime::Seconds()-Started)*1000.;
				Result.Cost = Cost;
			}
			Reply(MoveTemp(Result));
		}
		void Stop(FString Reason)
		{
			FESGResult Result;
			Result.Reason = MoveTemp(Reason);
			Finish(MoveTemp(Result));
		}
		void Begin()
		{
			Cost.bProjected = false;
			if (!Input && !Decode(R.Input, Input)) return Stop(TEXT("invalid_request"));
			Canonical = LexToString(R.ExpectedRevision) + TEXT("/") + Json(*Input);
			if (!R.Resolve && Str(*Input,TEXT("do")) == TEXT("rule_page"))
			{
				const auto& Units = Arr(*Input,TEXT("units"));
				if (Units.Num() > 256) return Stop(TEXT("invalid_page"));
				for (const auto& Unit : Units)
					if (!Unit || Unit->Type != EJson::Object || !Unit->AsObject()->HasField(TEXT("do")))
						return Stop(TEXT("invalid_page"));
				PageSize = Units.Num();
			}
			Load();
		}
		bool TryFrame(TSharedRef<FESQLSession> Session);
		bool TryAdvance(TSharedRef<FESQLSession> Session);
		void ReadProjection(TSharedRef<FESQLSession> Session, FESQLStatement Query,
			TSharedRef<FFrameDraft> Draft, TFunction<void(const FESQLResult&)> Prepare);
		void Load()
		{
			auto Db = Database.Pin();
			if (!Db) return Stop(TEXT("closed"));
			FESQLStatement Q;
			Q.Parameters = Keys(R);
			if (R.bReceiptOnly)
			{
				// Keep the receipt layout used by Prepare, without loading scope state.
				Q.Sql = TEXT("SELECT 0 AS kind,input,0 AS family,0 AS entity,outcome FROM rule_receipt WHERE scope=:scope AND issuer=:issuer AND request=:request");
			}
			else
			{
				Q.Sql = Storage::SnapshotSql(true);
				Notes.Include(Q);
			}
			Db->Read(MoveTemp(Q), [Self=AsShared()](FESQLResult Res) { Self->Prepare(MoveTemp(Res)); });
		}
		void Prepare(FESQLResult Res)
		{
			++Cost.Reads;
			Cost.ReadSteps += Res.Steps;
			if (Res.Status == EESQLStatus::TimedOut)
			{
				if (ReadRetries++ < 2) return Load();
				return Stop(TEXT("read_timeout"));
			}
			if (Res.Status == EESQLStatus::TooLarge || Res.Status == EESQLStatus::TooManyRows) return Stop(TEXT("scope_too_large"));
			if (!Res.IsSuccess()) return Stop(Res.Status == EESQLStatus::Busy ? TEXT("busy") : TEXT("read_failed"));
			auto Db = Database.Pin();
			if (!Db || !Db->IsOpen()) return Stop(TEXT("closed"));
			FESGResult Result;
			if (!Res.Rows.IsEmpty() && Res.Rows[0][0].IntegerValue == 0)
			{
				const auto& Row = Res.Rows[0];
				if (Res.Rows.Num()!=1 || !Row[1].TextValue.Equals(Canonical, ESearchCase::CaseSensitive)) return Stop(TEXT("request_conflict"));
				TSharedPtr<FJsonObject> Data;
				if (!Decode(Row[4].TextValue,Data) || !Data->HasTypedField<EJson::Boolean>(TEXT("accepted"))) return Stop(TEXT("outcome_unknown"));
				Result.bAccepted = Bool(*Data, TEXT("accepted"));
				Result.bReplay = Result.bTerminal = true;
				Result.Reason = Str(*Data, TEXT("reason"));
				Result.Output = Str(*Data, TEXT("output"));
				Result.Step = Int(*Data, TEXT("step"));
				Result.Revision = Int(*Data, TEXT("revision"));
				return Finish(MoveTemp(Result));
			}
			if (R.bReceiptOnly) return Stop(TEXT("outcome_unknown"));
			if (!Notes.Capture(Res)) return Stop(TEXT("incompatible_state"));
			Storage::FImage Image;
			if (!Image.DecodeRows(Res,R.Resolve ? nullptr : Input.Get())) return Stop(TEXT("incompatible_state"));
			// Never read a changing project value to replay an earlier answer. If the
			// named write rolled back, retain its denial at the same scope revision.
			if (Input->HasField(TEXT("sql_reads")) && RefusedAt!=Image.Revision)
			{
				Named::Sample(Db.ToSharedRef(),R,*Input,[Self=AsShared(),Image=MoveTemp(Image)](Named::FAnswers Answers) mutable
				{
					Self->Settle(MoveTemp(Image),MoveTemp(Answers));
				});
				return;
			}
			Settle(MoveTemp(Image),{});
		}
		void Settle(Storage::FImage Image, Named::FAnswers Answers)
		{
			Cost.Reads += Answers.Reads;
			Cost.ReadSteps += Answers.Steps;
			if (Answers.bTransient) return Stop(Answers.Failure);
			auto Db = Database.Pin();
			if (!Db || !Db->IsOpen()) return Stop(TEXT("closed"));
			FESGResult Result;
			FESQLCommand ExtraWrites;
			auto State = Image.Root;
			const int64 Revision = Image.Revision, Stamp = Image.Clock;
			if (RefusedAt==Revision) { Result.Reason = PendingRefusal; Result.Step = RefusedStep; }
			else if (!Answers.Failure.IsEmpty()) Result.Reason = Answers.Failure;
			else if (R.ExpectedRevision >= 0 && R.ExpectedRevision != Revision) Result.Reason = TEXT("stale_revision");
			else if (R.Now < Stamp) Result.Reason = TEXT("stale_clock");
			else
			{
				auto Plan = R.Resolve ? R.Resolve(*Input, *State) : Input;
				if (PageSize > 0 && PageSize < Arr(*Input,TEXT("units")).Num())
				{
					Plan = Clone(*Input);
					auto Units = Arr(*Plan,TEXT("units"));
					Units.SetNum(PageSize);
					Plan->SetArrayField(TEXT("units"),MoveTemp(Units));
				}
				if (!Plan) Result.Reason = TEXT("denied");
				else
				{
					// Even a preview goes through SQLite, exercising constraints, cost and the revision fence.
					const bool bPreview = R.bPreview;
					R.bPreview = false;
					Answers.Values.SetStringField(TEXT("@issuer"),R.Issuer);
					Result = EvaluateFor(R, *Plan, State, Database, &ExtraWrites, &Answers.Values, nullptr, &Notes);
					R.bPreview = bPreview;
				}
			}
			// A provisional attempt only discovers keys. Even its refusal must
			// be recomputed with the original occurrence receipts in the snapshot.
			if (Notes.bProbe) return Load();
			if (Result.Reason == TEXT("alarm_first")) return Stop(Result.Reason);
			if (Result.Reason == TEXT("reader_behind") || (PageSize && Result.Reason == TEXT("action_budget")))
				return Capacity(Result.Reason);
			FESQLCommand Batch;
			Batch.Statements = MoveTemp(Answers.Guards);
			// A resolver can replace the decoded root with its isolated copy.
			Image.Root = State;
			const FString Error = WriteImage(Image,Result,Batch,ExtraWrites,Db->GetLimits());
			if (Error==TEXT("plan_too_large") || Error==TEXT("scope_too_large")) return Capacity(Error);
			if (!Error.IsEmpty()) return Stop(Error);
			Commit(MoveTemp(Batch), MoveTemp(Result));
		}

		FString WriteImage(Storage::FImage& Image, FESGResult& Result, FESQLCommand& Batch,
			FESQLCommand& ExtraWrites, const FESQLLimits& Limits)
		{
			Result.Revision = Image.Revision + int64(Result.bAccepted);
			Batch.bPreview = R.bPreview;
			Batch.bFullSync = !R.bPreview;
			Batch.DebugName = TEXT("gameplay_plan");
			Fence(Batch, Result, Limits, Image.Revision, Image.Clock);
			if (Result.bAccepted)
			{
				const FString Problem = Image.AppendChanges(R.Scope,*Image.Root,Limits,Batch);
				if (!Problem.IsEmpty()) return Problem;
				if (!Notes.Append(R.Scope,Batch,Limits)) return TEXT("plan_too_large");
				for (auto& Step : ExtraWrites.Statements)
				{
					if (!Step.BeginCommandBudget && !Step.Guard && !Step.RefusalReason.StartsWith(TEXT("project_refusal/"))) Step.BeginCommandBudget = Limits.MaxCommandSteps;
					Batch.Statements.Add(MoveTemp(Step));
				}
			}
			if (Batch.Statements.Num()+1 > Limits.MaxStatements) return TEXT("plan_too_large");
			if (!Receipt(Batch, Result, Limits)) return TEXT("receipt_too_large");
			return {};
		}

		void AddOne(FESQLCommand& Batch, const TCHAR* Sql, FBindings Args, int64 Count = 1)
		{
			auto& S = Batch.Statements.AddDefaulted_GetRef();
			S.Sql = Sql;
			S.Parameters = MoveTemp(Args);
			S.Parameters.Add(TEXT("scope"), FESQLValue::Text(R.Scope));
			S.ExpectedChanges = Count;
			S.RefusalReason = TEXT("revision_conflict");
		}

		void Fence(FESQLCommand& Batch, const FESGResult& Result, const FESQLLimits& Limits, int64 Revision, int64 Stamp)
		{
			AddOne(Batch,TEXT("INSERT INTO rule_scope(scope,revision,clock_ms) SELECT :scope,:next,:clock WHERE :previous=0 OR EXISTS(SELECT 1 FROM rule_scope WHERE scope=:scope) ")
				TEXT("ON CONFLICT(scope) DO UPDATE SET revision=excluded.revision,clock_ms=excluded.clock_ms WHERE revision=:previous"),
				{{TEXT("next"),FESQLValue::Integer(Result.Revision)}, {TEXT("clock"),FESQLValue::Integer(Result.bAccepted ? R.Now : Stamp)},
				 {TEXT("previous"),FESQLValue::Integer(Revision)}});
			Batch.Statements.Last().BeginCommandBudget = Limits.MaxCommandSteps;
		}

		bool Receipt(FESQLCommand& Batch, const FESGResult& Result, const FESQLLimits& Limits)
		{
			FJsonObject Outcome;
			Outcome.SetBoolField(TEXT("accepted"), Result.bAccepted);
			Outcome.SetStringField(TEXT("reason"), Result.Reason);
			Outcome.SetNumberField(TEXT("step"), Result.Step);
			Outcome.SetNumberField(TEXT("revision"), Result.Revision);
			Outcome.SetStringField(TEXT("output"), Result.Output);
			auto Values = Keys(R);
			Values.Add(TEXT("input"), FESQLValue::Text(Canonical));
			const FString Stored = Json(Outcome);
			const int32 Size = FTCHARToUTF8(*Stored).Length(), InputSize = FTCHARToUTF8(*Canonical).Length();
			if (Size > Limits.MaxValueBytes || InputSize > Limits.MaxValueBytes || 29LL + FMath::Max(Size,1) + FMath::Max(InputSize,1) > Limits.MaxResultBytes)
				return false;
			Values.Add(TEXT("outcome"), FESQLValue::Text(Stored));
			AddOne(Batch,TEXT("INSERT INTO rule_receipt(scope,issuer,request,input,outcome) VALUES(:scope,:issuer,:request,:input,:outcome) ON CONFLICT DO NOTHING"), MoveTemp(Values));
			Batch.Statements.Last().BeginCommandBudget = Limits.MaxCommandSteps;
			return true;
		}

		void Commit(FESQLCommand Batch, FESGResult Result)
		{
			auto Db = Database.Pin();
			if (!Db || !Db->IsOpen()) return Stop(TEXT("closed"));
			// The project supplies the host simulation clock. Local plans and controller
			// intents use the same high-water mark, including after a managed-world reopen.
			if (!R.bPreview && Result.bAccepted && R.Now > Db->GetWorldTimeUs() / 1000 &&
				!Db->SetWorldTimeUs(R.Now * 1000)) return Stop(TEXT("clock_unavailable"));
			if (R.bTrace && !Cost.bProjected) Measure(Batch);
			Db->Write(MoveTemp(Batch), [Self=AsShared(), Result=MoveTemp(Result)](FESQLResult Done) mutable
			{
				Self->Cost.WriteSteps += Done.Steps;
				if (Done.Status == EESQLStatus::Refused && Done.Message == TEXT("revision_conflict") && ++Self->Attempts <= 3)
					return Self->Begin();
				if (Done.Status == EESQLStatus::Refused && Done.Message.StartsWith(TEXT("project_refusal/")) &&
					Result.bAccepted && ++Self->Attempts <= 3)
				{
					const auto Refusal = Done.Message.RightChop(FCString::Strlen(TEXT("project_refusal/")));
					FString Step;
					if (!Refusal.Split(TEXT("/"),&Step,&Self->PendingRefusal)) return Self->Stop(TEXT("write_failed"));
					Self->RefusedStep = FCString::Atoi(*Step);
					Self->RefusedAt = Result.Revision - 1;
					return Self->Load();
				}
				if (Done.IsBudgetRefusal() || Done.Status == EESQLStatus::TooLarge)
				{
					if (Self->Cost.bProjected) return Self->Begin();
					return Self->Capacity(TEXT("plan_too_large"));
				}
				if (!Done.IsSuccess()) return Self->Stop(Done.Status == EESQLStatus::OutcomeUnknown ? TEXT("outcome_unknown") :
					Done.Status == EESQLStatus::Busy || Done.Status == EESQLStatus::Refused ? TEXT("busy") : TEXT("write_failed"));
				Result.bTerminal = !Self->R.bPreview;
				if (Self->R.bPreview) Result.Events.Reset();
				Self->Finish(MoveTemp(Result));
			});
		}
	};

#include "ESGFrame.inl"

	void Submit(TSharedRef<FESQLSession> Session, FESGRequest Request, TFunction<void(FESGResult)> Reply)
	{
		check(IsInGameThread());
		auto Op = MakeShared<FOperation>();
		Op->Database = Session;
		Op->R = MoveTemp(Request);
		Op->Reply = MoveTemp(Reply);
		const auto& R = Op->R;
		if (R.bTrace) Op->Started = FPlatformTime::Seconds();
		if (!Id(R.Scope) || !Id(R.Issuer) || R.Request.IsEmpty() || R.Request.Len() > 128 ||
			R.Request.Len() != FCString::Strlen(*R.Request) || R.Now < 0 || R.Now > 9007199254740991LL ||
			R.ExpectedRevision < -1 || R.Input.Len() > 131072)
			return Op->Stop(TEXT("invalid_request"));
		if (!R.bReceiptOnly && (Op->TryFrame(Session) || Op->TryAdvance(Session))) return;
		Op->Begin();
	}
}
