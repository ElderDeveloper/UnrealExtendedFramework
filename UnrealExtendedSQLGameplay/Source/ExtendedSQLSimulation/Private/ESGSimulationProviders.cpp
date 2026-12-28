// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationProviders.h"

namespace ESG::Simulation
{
static TMap<FString,FESGSimulationProvider>& Registered()
{
	static TMap<FString,FESGSimulationProvider> All;
	return All;
}

bool RegisterProvider(const FString& Name, FESGSimulationProvider Provider)
{
	check(IsInGameThread());
	if (!Id(Name) || !Provider.Answer || Provider.Version < 1 || Provider.Budget < 1 || Registered().Contains(Name)) return false;
	Registered().Add(Name, MoveTemp(Provider));
	return true;
}

void UnregisterProvider(const FString& Name)
{
	check(IsInGameThread());
	Registered().Remove(Name);
}
}

namespace ESG::Simulation::Providers
{
int32 VersionOf(const FString& Name)
{
	const auto* Known = Registered().Find(Name);
	return Known ? Known->Version : 0;
}

TOptional<int64> FQuestions::Ask(const FString& Name, const TCHAR* Purpose, FJsonObject& Question)
{
	const auto* Known = Registered().Find(Name);
	if (!Known || ++Asked.FindOrAdd(Name) > Known->Budget) return {};
	Question.SetStringField(TEXT("purpose"), Purpose);
	Question.SetNumberField(TEXT("tick"), C.Now);
	// Keep the function itself. An answer must not depend on a registration that changes below it.
	const auto Answer = Known->Answer;
	const auto Value = Answer(C, Question);
	return Value && FMath::Abs(*Value) <= 9007199254740991LL ? Value : TOptional<int64>();
}

bool Unavailable(const FJsonObject& Spec)
{
	// The fields of an operation or a question belong to its own feature.
	if (Spec.HasField(TEXT("do")) || Spec.HasField(TEXT("ask"))) return false;
	for (const TCHAR* Field : {TEXT("utility"), TEXT("skill_by"), TEXT("path"), TEXT("capacity_by"), TEXT("aggregate")})
		if (const FString Name = Str(Spec, Field); !Name.IsEmpty() && !VersionOf(Name)) return true;
	for (const auto& Pair : Spec.Values)
	{
		// A filter names the fields of an event, whatever they are called.
		if (Pair.Key == TEXT("filter")) continue;
		if (Pair.Value->Type == EJson::Object && Unavailable(*Pair.Value->AsObject())) return true;
		if (Pair.Value->Type == EJson::Array)
			for (const auto& Item : Pair.Value->AsArray())
				if (Item->Type == EJson::Object && Unavailable(*Item->AsObject())) return true;
	}
	return false;
}
}
