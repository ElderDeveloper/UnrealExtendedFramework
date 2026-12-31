// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGNamedRules.h"
#include "ESGBlueprint.h"
#include "ESQLSubsystem.h"
#include "Engine/World.h"

namespace ESG::Named
{
	struct FEntry
	{
		FESQLContractInfo Contract;
		FString Scope;
		TSet<FString> Callers;
		TMap<FString,FString> Bind;
		TMap<FString,TSet<FString>> Picks;
	};

	using FIndex = TMap<FString,FEntry>;
	static TMap<FESQLSession*,FIndex> Registry;
	using FInputs = TMap<FString,FESQLValue>;

	static bool Validate(FESQLSession& Db, const FJsonObject& Row, FIndex& Index, FString& Error)
	{
		const bool Write = Row.HasField(TEXT("command"));
		const FString Name = Str(Row,Write ? TEXT("command") : TEXT("query"));
		if (Write == Row.HasField(TEXT("query")) || !Id(Name) || Index.Contains(Name) || !OwnerOf(Name).IsEmpty() ||
			!Id(Str(Row,TEXT("owner"))) || Str(Row,TEXT("label")).IsEmpty()) return false;
		FEntry Entry;
		auto& Info = Entry.Contract;
		const auto* Params = Obj(Row,TEXT("parameters"));
		const auto* Bind = Obj(Row,TEXT("bind"));
		const auto* Choices = Obj(Row,TEXT("choices"));
		const auto* Pick = Obj(Row,TEXT("pick"));
		Entry.Scope = Str(Row,TEXT("scope"));
		const int64 Budget = Int(Row,TEXT("budget"));
		if (!Db.DescribeContract(Name,Info) || Info.bWrite != Write || Info.Version != Int(Row,TEXT("version")) ||
			Info.SourceRevision.IsEmpty() || !Info.SourceRevision.Equals(Str(Row,TEXT("gameplay_source")), ESearchCase::CaseSensitive) ||
			Info.bOptional || Info.MaxSteps > Budget || Budget > 100000 || !Params || !Bind || !Choices || !Pick ||
			Params->Values.Num() != Info.Parameters.Num() || Info.Parameters.Num()>32 ||
			Pick->Values.Num()!=Choices->Values.Num() || (Entry.Scope!=TEXT("*") && !Id(Entry.Scope))) return false;
		if (Write ? !Info.Columns.IsEmpty() : (!Info.bScalar || !Info.Columns.Contains(TEXT("answer")) ||
			Info.Columns.FindRef(TEXT("answer")) != Str(Row,TEXT("type")) ||
			(Str(Row,TEXT("type")) != TEXT("text") && Str(Row,TEXT("type")) != TEXT("int64")))) return false;
		for (const auto& Caller : Arr(Row,TEXT("callers")))
		{
			if (Caller->Type != EJson::String || !Id(Caller->AsString()) || Entry.Callers.Contains(Caller->AsString())) return false;
			Entry.Callers.Add(Caller->AsString());
		}
		if (Entry.Callers.IsEmpty()) return false;
		int32 Issuers = 0, ChoiceCount = 0;
		for (const auto& Param : Info.Parameters)
		{
			const auto& Key = Param.Key;
			if (Str(*Params,Key)!=Param.Value || (Param.Value!=TEXT("int64") && Param.Value!=TEXT("text") &&
				Param.Value!=TEXT("int32") && Param.Value!=TEXT("bool") && Param.Value!=TEXT("double"))) return false;
			if (Bind->HasField(Key))
			{
				const FString Role = Str(*Bind,Key);
				if ((Role!=TEXT("issuer") && Role!=TEXT("scope")) || Param.Value!=TEXT("text") || Pick->HasField(Key)) return false;
				Issuers += Role == TEXT("issuer");
				Entry.Bind.Add(Key,Role);
			}
			if ((Key==TEXT("issuer") || Key==TEXT("player") || Key==TEXT("player_id")) && Str(*Bind,Key)!=TEXT("issuer")) return false;
			if (Key==TEXT("scope") && Str(*Bind,Key)!=TEXT("scope")) return false;
			if (Param.Value == TEXT("text") && !Bind->HasField(Key) && !Pick->HasField(Key))
			{
				Error = FString::Printf(TEXT(". Text parameter '%s' needs an issuer or scope binding or a list of allowed choices."),*Key);
				return false;
			}
			if (Pick->HasField(Key))
			{
				const auto& List = Arr(*Choices,Key);
				ChoiceCount += List.Num();
				if (Param.Value!=TEXT("text") || ChoiceCount>4096 || !Choices->HasTypedField<EJson::Array>(Key)) return false;
				auto& Approved = Entry.Picks.Add(Key);
				for (const auto& Choice : List)
				{
					if (Choice->Type!=EJson::String || !Id(Choice->AsString()) || Approved.Contains(Choice->AsString())) return false;
					Approved.Add(Choice->AsString());
				}
			}
		}
		if (Issuers!=1 || Entry.Bind.Num()!=Bind->Values.Num() || Entry.Picks.Num()!=Pick->Values.Num()) return false;
		Index.Add(Name,MoveTemp(Entry));
		return true;
	}

	static FString BindCall(FESQLSession& Db, const FJsonObject& A, const FString& Issuer, const FString& Scope,
		const FString& Caller, bool Write, FInputs& Out)
	{
		const auto Name = Str(A,Write ? TEXT("command") : TEXT("query"));
		if (!Id(Name) || !Id(Caller)) return TEXT("sql_contract");
		const auto* Index = Registry.Find(&Db);
		const auto* Entry = Index ? Index->Find(Name) : nullptr;
		if (!Entry || Entry->Contract.bWrite!=Write || Entry->Contract.Version!=Int(A,TEXT("version"))) return TEXT("sql_contract");
		if ((Entry->Scope!=TEXT("*") && Entry->Scope!=Scope) || !Entry->Callers.Contains(Caller)) return TEXT("sql_permission");
		const auto* Args = Obj(A,TEXT("params"));
		if (!Args || Args->Values.Num() + Entry->Bind.Num()!=Entry->Contract.Parameters.Num()) return TEXT("sql_parameters");
		for (const auto& Param : Entry->Contract.Parameters)
		{
			const auto& Key = Param.Key;
			if (const auto* Role = Entry->Bind.Find(Key))
			{
				if (Args->HasField(Key)) return TEXT("sql_parameters");
				Out.Add(Key,FESQLValue::Text(*Role == TEXT("issuer") ? Issuer : Scope));
			}
			else if (Param.Value==TEXT("text") && Args->HasTypedField<EJson::String>(Key))
			{
				const auto Value = Str(*Args,Key);
				if (const auto* Allowed=Entry->Picks.Find(Key); Allowed && (!Id(Value) || !Allowed->Contains(Value))) return TEXT("sql_reference");
				Out.Add(Key,FESQLValue::Text(Value));
			}
			else if (Param.Value==TEXT("bool") && Args->HasTypedField<EJson::Boolean>(Key))
				Out.Add(Key,FESQLValue::Integer(Bool(*Args,Key)));
			else if (Param.Value==TEXT("double") && Args->HasTypedField<EJson::Number>(Key))
				Out.Add(Key,FESQLValue::Real(Num(*Args,Key)));
			else if (Param.Value==TEXT("int64") || Param.Value==TEXT("int32"))
			{
				const int64 Value = Int(*Args,Key,MIN_int64);
				if (Value==MIN_int64 || (Param.Value==TEXT("int32") && (Value<MIN_int32 || Value>MAX_int32))) return TEXT("sql_parameters");
				Out.Add(Key,FESQLValue::Integer(Value));
			}
			else return TEXT("sql_parameters");
		}
		return {};
	}

	static bool Command(FESGContext& C, const FJsonObject& A)
	{
		auto Db = C.Authority.Pin();
		if (!Db || !C.ExtraWrites || C.bResolvedIntent || !C.SqlAnswers || Str(*C.SqlAnswers,TEXT("@issuer"))!=C.Issuer) return C.Fail(TEXT("sql_permission"));
		FESQLNamedCommand Call;
		Call.Command = Str(A,TEXT("command"));
		const auto Error = BindCall(*Db,A,C.Issuer,C.Scope,C.CallingFeature,true,Call.Inputs);
		if (!Error.IsEmpty()) return C.Fail(Error);
		FESQLCommand Bound;
		if (!Db->BindBatch({Call},Bound).IsSuccess()) return C.Fail(TEXT("sql_parameters"));
		for (auto& Step : Bound.Statements)
		{
			if (Step.ExpectedChanges!=1 || Step.bAtLeast || Step.Returning) return C.Fail(TEXT("sql_contract"));
			Step.RefusalReason = TEXT("project_refusal/") + LexToString(FMath::Max(1,C.ActiveStep)) + TEXT("/") +
				(Id(Step.RefusalReason) ? Step.RefusalReason : FString(TEXT("sql_refused")));
		}
		C.ExtraWrites->Statements.Append(MoveTemp(Bound.Statements));
		return true;
	}

	static bool Scalar(FESGContext& C, const FJsonObject& A)
	{
		const auto Key = Str(A,TEXT("key"));
		const auto* Sampled = C.SqlAnswers && Id(Key) ? Obj(*C.SqlAnswers,Key) : nullptr;
		if (!Sampled || Str(*Sampled,TEXT("caller"))!=C.CallingFeature || Str(*Sampled,TEXT("issuer"))!=C.Issuer) return C.Fail(TEXT("sql_unavailable"));
		C.Output->SetField(TEXT("value"),Sampled->TryGetField(TEXT("value")));
		return true;
	}

	// Read one bounded scalar at a time. Every accepted sample becomes an equality
	// guard on the same named query, evaluated before the first write on the worker.
	struct FReader : TSharedFromThis<FReader>
	{
		TWeakPtr<FESQLSession> Db;
		FString Issuer, Scope;
		TArray<FString> Keys;
		TSharedPtr<FJsonObject> Queries;
		TFunction<void(FAnswers)> Reply;
		FAnswers Data;

		void Fail(const FString& Reason, bool Transient = false)
		{
			Data.Failure = Reason;
			Data.bTransient = Transient;
			Reply(MoveTemp(Data));
		}
		void Next()
		{
			auto Session = Db.Pin();
			if (!Session || !Session->IsOpen()) return Fail(TEXT("closed"),true);
			if (Keys.IsEmpty()) return Reply(MoveTemp(Data));
			const auto Key = Keys.Pop();
			const auto* Spec = Obj(*Queries,Key);
			if (!Id(Key) || !Spec) return Fail(TEXT("sql_parameters"));
			if (Spec->HasField(TEXT("caller")) && !Id(Str(*Spec,TEXT("caller")))) return Fail(TEXT("sql_parameters"));
			const FString Caller = Str(*Spec,TEXT("caller"),TEXT("rules"));
			FESQLPrecondition Check;
			Check.Query = Str(*Spec,TEXT("query"));
			const auto Error = BindCall(*Session,*Spec,Issuer,Scope,Caller,false,Check.Inputs);
			if (!Error.IsEmpty()) return Fail(Error);
			++Data.Reads;
			auto Inputs = Check.Inputs;
			const FString Query = Check.Query;
			Session->ReadNamed(Query,MoveTemp(Inputs),[Self=AsShared(),Key,Caller,Check=MoveTemp(Check)](FESQLResult Result) mutable
			{
				auto Session = Self->Db.Pin();
				if (!Session || !Session->IsOpen()) return Self->Fail(TEXT("closed"),true);
				Self->Data.Steps += Result.Steps;
				if (!Result.IsSuccess() || Result.Rows.Num()!=1 || Result.Rows[0].Num()!=1) return Self->Fail(TEXT("sql_unavailable"),true);
				auto& Row = Ensure(Self->Data.Values,Key);
				Row.SetStringField(TEXT("caller"),Caller);
				Row.SetStringField(TEXT("issuer"),Self->Issuer);
				const auto& Value = Result.Rows[0][0];
				if (Value.Type==EESQLType::Integer && Value.IntegerValue>=-9007199254740991LL && Value.IntegerValue<=9007199254740991LL)
					Row.SetNumberField(TEXT("value"),Value.IntegerValue);
				else if (Value.Type==EESQLType::Text && Value.TextValue.Len()<=4096) Row.SetStringField(TEXT("value"),Value.TextValue);
				else return Self->Fail(TEXT("sql_result"));
				Check.Requirement = EESQLRequirement::ScalarEquals;
				Check.Expected = Value;
				Check.Refusal = TEXT("revision_conflict");
				if (!Session->BindPrecondition(MoveTemp(Check),Self->Data.Guards.AddDefaulted_GetRef()).IsSuccess())
					return Self->Fail(TEXT("sql_contract"),true);
				Self->Next();
			});
		}
	};

	void Sample(TSharedRef<FESQLSession> Session, const FESGRequest& Request, const FJsonObject& Input,
		TFunction<void(FAnswers)> Reply)
	{
		auto Reader = MakeShared<FReader>();
		Reader->Db = Session;
		Reader->Issuer = Request.Issuer;
		Reader->Scope = Request.Scope;
		Reader->Reply = MoveTemp(Reply);
		const auto* Queries = Obj(Input,TEXT("sql_reads"));
		if (Request.Resolve || !Queries || Queries->Values.IsEmpty() || Queries->Values.Num()>16)
			return Reader->Fail(TEXT("sql_parameters"));
		Reader->Queries = Clone(*Queries);
		ESG::JsonKeys(Queries->Values, Reader->Keys);
		Reader->Keys.Sort(TGreater<FString>());
		Reader->Next();
	}
}

bool ESG::InstallSQLRules(TSharedRef<FESQLSession> Session, const FString& Registry, FString& Error)
{
	check(IsInGameThread());
	Error = TEXT("Invalid or duplicate gameplay SQL registry");
	TSharedPtr<FJsonObject> Root;
	if (!Session->IsOpen() || Session->NumPending() || Named::Registry.Contains(&Session.Get())) return false;
	// Match the generator's encoded document limit before parsing or allocating converted text.
	constexpr int32 MaxBytes = 4 * 1024 * 1024;
	if (Registry.Len()>MaxBytes || FPlatformString::ConvertedLength<UTF8CHAR>(*Registry,Registry.Len())>MaxBytes)
	{
		Error = TEXT("Gameplay SQL registry exceeds 4 MiB in UTF-8.");
		return false;
	}
	if (!Decode(Registry,Root) || Int(*Root,TEXT("version"))!=1) return false;
	Named::FIndex Index;
	const auto& Rules = Arr(*Root,TEXT("rules"));
	// This is the session registry, not a plan. The document size and
	// each rule's parameter, choice and execution limits still apply.
	constexpr int32 MaxRules = 1024;
	if (Rules.IsEmpty() || Rules.Num()>MaxRules)
	{
		Error = FString::Printf(TEXT("Gameplay SQL registry has %d entries. Expected 1 to %d."),Rules.Num(),MaxRules);
		return false;
	}
	for (int32 I=0; I<Rules.Num(); ++I)
	{
		const auto* Row = Rules[I]->Type==EJson::Object ? Rules[I]->AsObject().Get() : nullptr;
		FString Detail;
		if (!Row || !Named::Validate(Session.Get(),*Row,Index,Detail))
		{
			Error = FString::Printf(TEXT("Incompatible gameplay SQL rule at rules[%d]"),I);
			if (Row)
			{
				const FString Name=Str(*Row,Row->HasField(TEXT("command")) ? TEXT("command") : TEXT("query"));
				if (Id(Name)) Error += TEXT(" (") + Name + TEXT(")");
			}
			Error += Detail;
			return false;
		}
	}
	auto* Db = &Session.Get();
	Named::Registry.Add(Db,MoveTemp(Index));
	Session->OnClosed().AddLambda([Db](){ Named::Registry.Remove(Db); });
	Error.Reset();
	return true;
}

bool UESGBlueprint::InstallGameplaySQLRules(UObject* WorldContextObject, const FString& Profile, const FString& Registry, FString& Error)
{
	UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	const auto Session = World && World->GetNetMode()!=NM_Client ? UESQLSubsystem::FindOpenSession(World,Profile) : nullptr;
	if (!Session)
	{
		Error = TEXT("Open the profile on the authority first");
		return false;
	}
	return ESG::InstallSQLRules(Session.ToSharedRef(),Registry,Error);
}

void RegisterESGNamedRules()
{
	FESGContext::Register(TEXT("rules"),TEXT("rule_scalar"),&ESG::Named::Scalar, TEXT("ask key:id > value:any?"));
	FESGContext::Register(TEXT("rules"),TEXT("rule_command"),&ESG::Named::Command, TEXT("host command:id version:count params:object"));
}
