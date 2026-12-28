// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGEffectState.h"

namespace ESGEffects
{
// Magnitude and the decision to show a cue can each reveal a field. Collect
// dependencies from the pinned expression even when Number used a snapshot.
// Never carry these identities or the expression into a viewer's projection.
struct FCueAccess
{
	const FEffects& E;
	const FJsonObject& Member;
	FJsonObject& Required;

	bool Field(const FString& Role, const FString& Name)
	{
		const auto Owner = RoleID(Member,Role);
		const int64 Generation = E.Bound(Member,Role);
		if (!Id(Owner) || !Id(Name) || Generation <= 0) return false;
		auto& Grant = Ensure(Ensure(Required,TEXT("owners")),Owner);
		if (Int(Grant,TEXT("generation"),Generation) != Generation) return false;
		Grant.SetNumberField(TEXT("generation"),Generation);
		Ensure(Grant,TEXT("fields")).SetBoolField(Name,true);
		return true;
	}
	void Input(const FString& Name)
	{
		Required.SetStringField(TEXT("effect"),Str(Member,TEXT("effect")));
		Ensure(Required,TEXT("inputs")).SetBoolField(Name,true);
	}

	bool Expression(const FJsonObject& Node, int32 Depth = 0)
	{
		if (Depth > 12) return false;
		if (Node.HasField(TEXT("change")))
		{
			const auto Name = Str(Node,TEXT("change"));
			if (!Field(TEXT("owner"),Name)) return false;
			Ensure(Ensure(Ensure(Required,TEXT("owners")),Str(Member,TEXT("owner"))),TEXT("deltas")).SetBoolField(Name,true);
		}
		if (Node.HasField(TEXT("attribute")) && !Field(Str(Node,TEXT("of"),TEXT("owner")),Str(Node,TEXT("attribute")))) return false;
		// Numbers inside the effect are private until the host opens them by name.
		for (const TCHAR* Key : {TEXT("given"),TEXT("component"),TEXT("call")}) if (Node.HasField(Key)) Input(Str(Node,Key));
		for (const auto& Entry : Arr(Node,TEXT("changes"))) if (!Field(TEXT("owner"),Entry->AsString())) return false;
		for (const auto& Pair : Node.Values)
		{
			if (Pair.Key == TEXT("settings")) continue;
			if (Pair.Value->Type == EJson::Object && !Expression(*Pair.Value->AsObject(),Depth+1)) return false;
			if (Pair.Value->Type == EJson::Array)
				for (const auto& Entry : Pair.Value->AsArray()) if (Entry->Type == EJson::Object && !Expression(*Entry->AsObject(),Depth+1)) return false;
		}
		return true;
	}

	bool Gather(const FJsonObject& Show)
	{
		for (const TCHAR* Key : {TEXT("amount"),TEXT("if")})
			if (const auto* Node = Obj(Show,Key); Node && !Expression(*Node)) return false;
		if (const auto* Extra = Obj(Show,TEXT("with")))
			for (const auto& Pair : Extra->Values)
				if (Pair.Value->Type == EJson::Object && !Expression(*Pair.Value->AsObject())) return false;
		if (Str(Show,TEXT("only"),TEXT("always")) != TEXT("always"))
			// "worked" and "changed" combine all the tick's target fields.
			for (const auto& Entry : Arr(E.ProgramOf(Member),TEXT("on_tick")))
				if (!Field(TEXT("owner"),Str(*Entry->AsObject(),TEXT("attribute")))) return false;
		return true;
	}
};
}
