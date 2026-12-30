// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueProvider.h"
#include "ESGDialogueFlow.h"
#include "ESGValidation.h"

namespace ESG::Dialogue
{
	struct FRegistration
	{
		FGuid Handle;
		int32 Version = 0;
		FString Contract;
		FESGDialogueProvider::FBuilder Build;
	};

	static TMap<FString,TSharedPtr<FRegistration>>& Providers()
	{
		static TMap<FString,TSharedPtr<FRegistration>> Registry;
		return Registry;
	}

	bool Generate(FESGContext& C,const FJsonObject& A,TSharedPtr<FJsonObject>& Definition,FString& Contract)
	{
		if (!IsInGameThread() || C.bResolvedIntent || C.Worker || !Id(Str(A,TEXT("provider"))) ||
			!OptionalFields(A,EJson::Object,{TEXT("generator_inputs")})) return C.Fail(TEXT("invalid_generator"));
		for (const auto* Field : {TEXT("entry"),TEXT("nodes"),TEXT("texts"),TEXT("graph_version")})
			if (A.HasField(Field)) return C.Fail(TEXT("invalid_generator"));
		const auto Key=Str(A,TEXT("provider"));
		const auto Current=Providers().FindRef(Key);
		if (!Current || Current->Version!=Int(A,TEXT("provider_version"))) return C.Fail(TEXT("missing_provider"));
		static bool bGenerating=false;
		if (bGenerating) return C.Fail(TEXT("recursive_generator"));
		TGuardValue<bool> Guard(bGenerating,true);
		const auto* Inputs=Obj(A,TEXT("generator_inputs"));
		const auto Params=Inputs ? Clone(*Inputs) : MakeShared<FJsonObject>();
		// Hold the registration through callbacks. A self-removing provider can
		// finish safely, but cannot publish work under a replacement's identity.
		const FString Graph=Current->Build(*Params);
		if (Providers().FindRef(Key)!=Current) return C.Fail(TEXT("missing_provider"));
		if (Graph.Len()>131072 || !Decode(Graph,Definition) || !Obj(*Definition,TEXT("nodes")) ||
			!OptionalIds(*Definition,{TEXT("entry")}) || !OptionalIntegers(*Definition,{TEXT("graph_version")},1,MAX_int32) ||
			!OptionalFields(*Definition,EJson::Object,{TEXT("texts")})) return C.Fail(TEXT("invalid_generator"));
		for (const auto& Pair : Definition->Values)
			if (Pair.Key!=TEXT("nodes") && Pair.Key!=TEXT("entry") && Pair.Key!=TEXT("texts") && Pair.Key!=TEXT("graph_version"))
				return C.Fail(TEXT("invalid_generator"));
		Contract=Current->Contract;
		return true;
	}

	bool ProviderAvailable(const FJsonObject& S)
	{
		if (!S.HasField(TEXT("generator_contract"))) return true;
		if (!IsInGameThread()) return false;
		const auto Current=Providers().FindRef(Str(S,TEXT("provider")));
		if (!Current || Current->Version!=Int(S,TEXT("provider_version")) ||
			Current->Contract!=Str(S,TEXT("generator_contract"))) return false;
		const auto* Handlers=Obj(S,TEXT("handlers"));
		if (!Handlers) return false;
		for (const auto& Pair : Handlers->Values)
			if (!Id(Str(*Handlers,FString(*Pair.Key))) || OwnerOf(FString(*Pair.Key))!=Str(*Handlers,FString(*Pair.Key))) return false;
		return true;
	}

	/** Remember who owns every action, also inside the branches of a list. */
	static bool BindActions(FJsonObject& Handlers,const FValues& Actions)
	{
		for (const auto& Action : Actions)
		{
			if (!Action || Action->Type!=EJson::Object) return false;
			const auto& Step=*Action->AsObject();
			bool bBlock=false;
			for (const auto* Part : {TEXT("do"),TEXT("then"),TEXT("else")})
			{
				if (!Step.HasTypedField<EJson::Array>(Part)) continue;
				bBlock=true;
				if (!BindActions(Handlers,Arr(Step,Part))) return false;
			}
			if (bBlock) continue;
			const auto Name=Str(Step,TEXT("do"));
			const auto Owner=OwnerOf(Name);
			if (!Id(Name) || !Id(Owner)) return false;
			Handlers.SetStringField(Name,Owner);
		}
		return true;
	}

	bool BindProviders(FJsonObject& S,const FJsonObject& Nodes)
	{
		auto& Handlers=Ensure(S,TEXT("handlers"));
		for (const auto& Pair : Nodes.Values)
		{
			const auto& N=*Pair.Value->AsObject();
			if (Str(N,TEXT("type"))==TEXT("step") && !BindActions(Handlers,Arr(N,TEXT("actions")))) return false;
		}
		return true;
	}
}

FGuid FESGDialogueProvider::Register(const FString& Provider,int32 Version,const FString& Contract,FBuilder Build)
{
	if (!IsInGameThread() || !Build || Version<=0 || !ESG::Id(Provider) || !ESG::Id(Contract) ||
		ESG::Dialogue::Providers().Contains(Provider)) return FGuid();
	auto Binding=MakeShared<ESG::Dialogue::FRegistration>();
	Binding->Handle=FGuid::NewGuid();
	Binding->Version=Version;
	Binding->Contract=Contract;
	Binding->Build=MoveTemp(Build);
	ESG::Dialogue::Providers().Add(Provider,Binding);
	return Binding->Handle;
}

bool FESGDialogueProvider::Unregister(const FString& Provider,const FGuid& Handle)
{
	if (!IsInGameThread() || !Handle.IsValid()) return false;
	const auto Existing=ESG::Dialogue::Providers().FindRef(Provider);
	if (!Existing || Existing->Handle!=Handle) return false;
	ESG::Dialogue::Providers().Remove(Provider);
	return true;
}
