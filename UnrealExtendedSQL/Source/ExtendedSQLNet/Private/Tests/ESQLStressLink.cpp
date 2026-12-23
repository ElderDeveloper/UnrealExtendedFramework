// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStressLink.h"

#include "UObject/StructOnScope.h"

void FESQLStressWire::Send(UObject* Target, UFunction* Function, void* Params)
{
	if (Inspect && !Inspect(*Function, Params)) return;
	auto Copy = MakeShared<FStructOnScope>(Function);
	for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		It->CopyCompleteValue_InContainer(Copy->GetStructMemory(), Params);
	Calls.Add({Target, Function, Copy, Now + Delay});
}

void FESQLStressWire::Step()
{
	++Now;
	while (!Calls.IsEmpty() && Calls[0].Due <= Now)
	{
		const FCall Call = Calls[0];
		Calls.RemoveAt(0);
		if (auto* Target = Call.Target.Get()) Target->ProcessEvent(Call.Function, Call.Params->GetStructMemory());
	}
}

int32 FESQLStressWire::Callspace(const UFunction& Function, bool bHost)
{
	if (!Function.HasAnyFunctionFlags(FUNC_Net)) return FunctionCallspace::Local;
	return Function.HasAnyFunctionFlags(FUNC_NetServer) == bHost ? FunctionCallspace::Local : FunctionCallspace::Remote;
}

int32 AESQLStressChannel::GetFunctionCallspace(UFunction* Function, FFrame*)
{
	return FESQLStressWire::Callspace(*Function, bHost);
}

bool AESQLStressChannel::CallRemoteFunction(UFunction* Function, void* Params, FOutParmRec*, FFrame*)
{
	if (Wire) Wire->Send(Other.Get(), Function, Params);
	return true;
}

int32 UESQLStressAttachment::GetFunctionCallspace(UFunction* Function, FFrame*)
{
	return bInline ? int32(FunctionCallspace::Local) : FESQLStressWire::Callspace(*Function, bHost);
}

bool UESQLStressAttachment::CallRemoteFunction(UFunction* Function, void* Params, FOutParmRec*, FFrame*)
{
	if (Wire) Wire->Send(Other.Get(), Function, Params);
	return true;
}
