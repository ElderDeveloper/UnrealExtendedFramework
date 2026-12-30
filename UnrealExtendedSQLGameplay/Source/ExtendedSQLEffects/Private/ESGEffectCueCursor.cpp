// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectCueCursor.h"
#include "ESGContext.h"

void FESGEffectCueCursor::Reset(FESGEffectCueDelta& Delta)
{
	check(IsInGameThread());
	Delta = {};
	Active.GenerateKeyArray(Delta.Stopped);
	Delta.Stopped.Sort();
	Active.Reset();
	Pending.Reset();
	Policy.Reset();
	Owner.Reset();
	Generation = Through = -1;
}

bool FESGEffectCueCursor::Begin(const FString& Scope, const FString& Viewer, int64 ViewerGeneration,
	FJsonObject& Query, FESGEffectCueDelta& Delta)
{
	using namespace ESG;
	check(IsInGameThread());
	Delta = {};
	Query.RemoveField(TEXT("after"));
	Query.RemoveField(TEXT("cue_ticket"));
	const auto Subject = Str(Query,TEXT("owner"));
	const auto Life = Int(Query,TEXT("generation"),-1);
	if (!Id(Scope) || !Id(Viewer) || !Id(Subject) || Life<0 || ViewerGeneration<0 || ViewerGeneration>9007199254740991LL ||
		(Query.HasField(TEXT("visible")) && !Bool(Query,TEXT("visible"))))
	{
		Reset(Delta);
		return false;
	}

	// A permission change is a new view, even if the world has not advanced.
	// Drop old loops and invalidate outstanding messages before asking again.
	Query.SetStringField(TEXT("do"),TEXT("effect_cues"));
	Query.SetNumberField(TEXT("viewer_generation"),ViewerGeneration);
	auto Boundary=Clone(Query);
	Boundary->RemoveField(TEXT("socket_ready"));
	Boundary->SetStringField(TEXT("scope"),Scope);
	Boundary->SetStringField(TEXT("viewer"),Viewer);
	const auto Key=Json(*Boundary);
	if (!Key.Equals(Policy,ESearchCase::CaseSensitive)) Reset(Delta);
	Policy = Key;
	Owner = Subject;
	Generation = Life;
	Pending = TEXT("view_") + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
	Query.SetStringField(TEXT("cue_ticket"),Pending);
	if (Through>=0) Query.SetNumberField(TEXT("after"),Through);
	return true;
}

bool FESGEffectCueCursor::Accept(const FJsonObject& View, FESGEffectCueDelta& Delta, FAttachment IsAvailable)
{
	using namespace ESG;
	check(IsInGameThread());
	Delta = {};
	if (Pending.IsEmpty() || !Pending.Equals(Str(View,TEXT("cue_ticket")),ESearchCase::CaseSensitive)) return false;
	Pending.Reset();
	auto Reject = [&]() { Reset(Delta); return false; };
	const auto* Loops = Obj(View,TEXT("loops"));
	const auto Watermark = Int(View,TEXT("watermark"),-1);
	if (!Owner.Equals(Str(View,TEXT("owner")),ESearchCase::CaseSensitive) || Generation!=Int(View,TEXT("generation"),-1) ||
		Watermark<0 || Watermark<Through || !Loops || Int(View,TEXT("count"),-1)!=Loops->Values.Num() ||
		!View.HasTypedField<EJson::Array>(TEXT("impacts"))) return Reject();
	const auto& Impacts = Arr(View,TEXT("impacts"));
	if (Impacts.Num()>64 || (!Impacts.IsEmpty() && (Through<0 || Bool(View,TEXT("reset"))))) return Reject();

	auto Resolve = [&](const FJsonObject& Notice)
	{
		const auto Role=Str(Notice,TEXT("attach"));
		if (!IsAvailable || Role==TEXT("world") || IsAvailable(Role,Str(Notice,TEXT("socket")))) return Json(Notice);
		if (Str(Notice,TEXT("fallback"))!=TEXT("world")) return FString();
		auto World=Clone(Notice);
		World->SetStringField(TEXT("attach"),TEXT("world"));
		World->RemoveField(TEXT("socket"));
		return Json(*World);
	};

	int64 Sequence = Through;
	for (const auto& Event : Impacts)
	{
		if (!Event || Event->Type!=EJson::Object) return Reject();
		const auto& Cue = *Event->AsObject();
		const auto Number = Int(Cue,TEXT("seq"),-1);
		if (!Id(Str(Cue,TEXT("cue"))) || Number<=Sequence || Number>Watermark) return Reject();
		Sequence = Number;
		auto Impact=Resolve(Cue);
		if (!Impact.IsEmpty()) Delta.Impacts.Add(MoveTemp(Impact));
	}

	TMap<FString,FString> Desired;
	for (const auto& Entry : Loops->Values)
	{
		const auto* Loop=Obj(*Loops,FString(*Entry.Key));
		if (!Loop || Entry.Key.IsEmpty() || !Id(Str(*Loop,TEXT("cue")))) return Reject();
		auto Resolved=Resolve(*Loop);
		if (Resolved.IsEmpty()) continue;
		const auto& Body = Desired.Add(FString(*Entry.Key),MoveTemp(Resolved));
		if (const auto* Present=Active.Find(FString(*Entry.Key)))
		{
			if (!Body.Equals(*Present,ESearchCase::CaseSensitive)) Delta.Updated.Add(FString(*Entry.Key),Body);
		}
		else Delta.Started.Add(FString(*Entry.Key),Body);
	}
	for (const auto& Entry : Active)
		if (!Desired.Contains(Entry.Key)) Delta.Stopped.Add(Entry.Key);
	Delta.Stopped.Sort();
	Active = MoveTemp(Desired);
	Through = Watermark;
	return true;
}
