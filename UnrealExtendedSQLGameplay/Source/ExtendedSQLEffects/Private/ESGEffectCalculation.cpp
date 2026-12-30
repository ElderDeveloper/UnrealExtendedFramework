// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectCalculation.h"
#include "ESGEffectCalculationPrivate.h"
#include "ESGPlan.h"
#include "ESGWorldFacts.h"
#include "ESQLSubsystem.h"
#include "Engine/World.h"

namespace ESGEffects
{
using namespace ESG;

bool ValidOutputs(const FJsonObject& Declaration, const FJsonObject& Values)
{
	const auto* Outputs = Obj(Declaration,TEXT("outputs"));
	if (!Outputs || Outputs->Values.IsEmpty() || Outputs->Values.Num()>16 || Outputs->Values.Num()!=Values.Values.Num()) return false;
	for (const auto& Pair : Outputs->Values)
	{
		const auto Type=Str(*Outputs,FString(*Pair.Key));
		if (!Id(FString(*Pair.Key)) || (Type!=TEXT("whole") && Type!=TEXT("number")) || !Values.HasTypedField<EJson::Number>(FString(*Pair.Key)) ||
			FMath::Abs(Num(Values,FString(*Pair.Key),1.e101))>1.e100) return false;
		if (Type==TEXT("whole") && Int(Values,FString(*Pair.Key),MIN_int64)==MIN_int64) return false;
	}
	return true;
}

static bool StampProvider(TSharedRef<FESQLSession> Session, const FString& Scope, const FString& Issuer,
	const FJsonObject& Call, FJsonObject& Stamp)
{
	const auto Name = Str(Call,TEXT("world")), Counter = Str(Call,TEXT("revision"));
	const int32 Version = int32(Int(Call,TEXT("version")));
	const auto Binding = UESGWorldFacts::Binding(Session,Name,Version);
	const auto Source = UESGWorldFacts::Binding(Session,Counter,Version);
	if (!Binding.IsValid() || !Source.IsValid()) return false;
	const auto Sample = UESGWorldFacts::Read(Session,Counter,Version,Scope,Issuer,Str(Call,TEXT("target")));
	if (!Sample.Known || Sample.Value<0 || Sample.Value>9007199254740991. || Sample.Value!=FMath::FloorToDouble(Sample.Value) ||
		Binding!=UESGWorldFacts::Binding(Session,Name,Version) || Source!=UESGWorldFacts::Binding(Session,Counter,Version)) return false;
	Stamp.SetStringField(TEXT("binding"),Binding.ToString(EGuidFormats::Digits));
	Stamp.SetStringField(TEXT("counter"),Source.ToString(EGuidFormats::Digits));
	Stamp.SetNumberField(TEXT("revision"),Sample.Value);
	return true;
}

bool CheckProvider(FESGContext& C, const FJsonObject& Call, const FJsonObject& Stamp)
{
	auto Session=C.Authority.Pin();
	FJsonObject Current;
	return Session && IsInGameThread() && StampProvider(Session.ToSharedRef(),C.Scope,C.Issuer,Call,Current) &&
		Json(Current)==Json(Stamp);
}

struct FResolver : TSharedFromThis<FResolver>
{
	TWeakPtr<FESQLSession> Database;
	TSharedPtr<FJsonObject> Ticket;
	FESGEffectCalculation::FReply Reply;
	FJsonObject Values, Providers;
	int32 Position = 0;

	void Fail(const FString& Reason) { Reply({},Reason); }

	void Next()
	{
		const auto Session=Database.Pin();
		if (!Session || !Session->IsOpen()) return Fail(TEXT("closed"));
		const auto& Calls=Arr(*Ticket,TEXT("calls"));
		if (Position==Calls.Num())
		{
			auto Step=Clone(*Obj(*Ticket,TEXT("step")));
			auto& Evidence=Ensure(*Step,TEXT("calculated"));
			Evidence.SetObjectField(TEXT("ticket"),Ticket);
			Evidence.SetObjectField(TEXT("values"),Clone(Values));
			Evidence.SetObjectField(TEXT("providers"),Clone(Providers));
			auto Input=Json(*Step);
			if (Input.Len()>44000) return Fail(TEXT("calculation_too_large"));
			Reply(MoveTemp(Input),{});
			return;
		}
		const auto Entry=Calls[Position++];
		if (Entry->Type!=EJson::Object) return Fail(TEXT("invalid_calculation"));
		const auto& Call=*Entry->AsObject();
		const auto Name=Str(Call,TEXT("name"));
		const int64 Version=Int(Call,TEXT("version"));
		if (!Id(Name) || Values.HasField(Name) || Version<1 || Version>MAX_int32 || !Obj(Call,TEXT("outputs"))) return Fail(TEXT("invalid_calculation"));
		if (Call.HasField(TEXT("world")))
		{
			const auto Scope=Str(*Ticket,TEXT("scope")), Issuer=Str(*Ticket,TEXT("issuer"));
			auto& Stamp=Ensure(Providers,Name);
			if (!StampProvider(Session.ToSharedRef(),Scope,Issuer,Call,Stamp)) return Fail(TEXT("missing_provider"));
			const auto Value=UESGWorldFacts::Read(Session.ToSharedRef(),Str(Call,TEXT("world")),int32(Version),
				Scope,Issuer,Str(Call,TEXT("target")));
			FJsonObject Check;
			if (!Value.Known || !StampProvider(Session.ToSharedRef(),Scope,Issuer,Call,Check) || Json(Check)!=Json(Stamp))
				return Fail(TEXT("stale_calculation"));
			auto& Output=Ensure(Values,Name);
			Output.SetNumberField(TEXT("value"),Value.Value);
			if (!ValidOutputs(Call,Output)) return Fail(TEXT("invalid_calculation_output"));
			return Next();
		}
		const auto Function=Str(Call,TEXT("call"));
		const auto* Captures=Obj(Call,TEXT("with"));
		if (!Id(Function) || !Captures || !Obj(Call,TEXT("settings"))) return Fail(TEXT("invalid_calculation"));
		FJsonObject Given;
		Given.SetNumberField(TEXT("version"),Version);
		Given.SetField(TEXT("settings"),Call.TryGetField(TEXT("settings")));
		FESQLStatement Statement;
		Statement.Sql=TEXT("SELECT esql_call(:calculation,:known,:given)");
		auto Allowed=MakeShared<TSet<FString>>();
		Allowed->Add(Function);
		Statement.Calculations=Allowed;
		Statement.Parameters.Add(TEXT("calculation"),FESQLValue::Text(Function));
		Statement.Parameters.Add(TEXT("known"),FESQLValue::Text(Json(*Captures)));
		Statement.Parameters.Add(TEXT("given"),FESQLValue::Text(Json(Given)));
		Session->Read(MoveTemp(Statement),[Self=AsShared(),Entry,Name,Version](FESQLResult Result)
		{
			if (!Result.IsSuccess() || Result.Rows.Num()!=1 || Result.Rows[0].Num()!=1 ||
				Result.Rows[0][0].Type!=EESQLType::Text) return Self->Fail(TEXT("calculation_unavailable"));
			const auto& Text=Result.Rows[0][0].TextValue;
			if (Text.Len()>4096 || !SafeDepth(Text)) return Self->Fail(TEXT("invalid_calculation_output"));
			const auto Answer=Parse(Text);
			if (Answer->Values.Num()!=2 || Int(*Answer,TEXT("version"))!=Version) return Self->Fail(TEXT("invalid_calculation_output"));
			auto& Output=Ensure(Self->Values,Name);
			for (const auto& Item : Arr(*Answer,TEXT("outputs")))
			{
				if (Item->Type!=EJson::Object) return Self->Fail(TEXT("invalid_calculation_output"));
				const auto& Field=*Item->AsObject();
				const auto Key=Str(Field,TEXT("name"));
				if (Field.Values.Num()!=2 || !Id(Key) || Output.HasField(Key) || !Field.HasTypedField<EJson::Number>(TEXT("value")))
					return Self->Fail(TEXT("invalid_calculation_output"));
				Output.SetField(Key,Field.TryGetField(TEXT("value")));
			}
			if (!ValidOutputs(*Entry->AsObject(),Output)) return Self->Fail(TEXT("invalid_calculation_output"));
			Self->Next();
		});
	}
};
}

void FESGEffectCalculation::Resolve(TSharedRef<FESQLSession> Session, const FString& Ticket, FReply Reply)
{
	check(IsInGameThread());
	if (!Reply) return;
	auto State=MakeShared<ESGEffects::FResolver>();
	State->Database=Session;
	State->Reply=MoveTemp(Reply);
	if (!Session->IsOpen() || !Session->SetWorldTimeUs(Session->GetWorldTimeUs())) return State->Fail(TEXT("access_denied"));
	if (Ticket.Len()>32768 || !ESG::Decode(Ticket,State->Ticket) || !ESG::Obj(*State->Ticket,TEXT("step")) ||
		ESG::Arr(*State->Ticket,TEXT("calls")).IsEmpty() || ESG::Arr(*State->Ticket,TEXT("calls")).Num()>8)
		return State->Fail(TEXT("invalid_calculation"));
	State->Next();
}

UESGCalculateEffect* UESGCalculateEffect::CalculateEffect(UObject* WorldContextObject, const FString& Profile, const FString& Ticket)
{
	auto* Action=NewObject<UESGCalculateEffect>();
	Action->Context=WorldContextObject;
	Action->ProfileId=Profile;
	Action->Input=Ticket;
	if (WorldContextObject) Action->RegisterWithGameInstance(WorldContextObject);
	return Action;
}

void UESGCalculateEffect::Activate()
{
	const auto* World=Context.IsValid() ? Context->GetWorld() : nullptr;
	if (!World || World->GetNetMode()==NM_Client) return Finish({},TEXT("access_denied"));
	const auto Session=UESQLSubsystem::FindOpenSession(Context.Get(),ProfileId);
	if (!Session) return Finish({},TEXT("closed"));
	FESGEffectCalculation::Resolve(Session.ToSharedRef(),Input,
		[Weak=TWeakObjectPtr<UESGCalculateEffect>(this)](FString Step,FString Reason)
		{
			if (auto* Action=Weak.Get()) Action->Finish(Step,Reason);
		});
}

void UESGCalculateEffect::Finish(const FString& Step, const FString& Reason)
{
	if (Reason.IsEmpty() && Context.IsValid()) Completed.Broadcast(Step);
	else Failed.Broadcast(Reason.IsEmpty() ? FString(TEXT("closed")) : Reason);
	SetReadyToDestroy();
}
