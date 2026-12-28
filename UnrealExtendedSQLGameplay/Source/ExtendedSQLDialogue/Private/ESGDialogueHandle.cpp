// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueHandle.h"
#include "ESGIntentComponent.h"
#include "ESGContext.h"

bool FESGDialogueHandle::Publish(const FString& Scope, const FString& Player, int64 Revision, const FJsonObject& View)
{
	using namespace ESG;
	Reset();
	const FString Phase = Str(View, TEXT("phase"));
	if (!Id(Scope) || !Id(Player) || Revision < 1 || Bool(View, TEXT("needs_refresh")) ||
		(Phase != TEXT("waiting") && Phase != TEXT("confirming") && Phase != TEXT("settled"))) return false;
	Session = Str(View, TEXT("session"));
	Membership = Str(View, TEXT("membership"));
	Step = Int(View, TEXT("step"), -1);
	Offer = Int(View, TEXT("offer"), -1);
	Service = Int(View, TEXT("service_revision"), -1);
	if (!Id(Session) || !Id(Membership) || Step < 1 || Offer < 0 || Service < 0) return false;
	for (const auto& Item : Arr(View, TEXT("options")))
	{
		if (Item->Type != EJson::Object) return false;
		const auto& Option = *Item->AsObject();
		const FString Edge = Str(Option, TEXT("edge"));
		if (!Id(Edge) || Edges.Contains(Edge) || Edges.Num() >= 32) return false;
		// A locked option keeps its place in the list, so that the numbers of the buttons fit. Nobody can press it.
		Edges.Add(Option.HasField(TEXT("locked")) ? FString() : Edge);
	}
	bConfirm = Phase == TEXT("confirming") && View.HasField(TEXT("button"));
	WorldScope = Scope;
	Viewer = Player;
	Published = Revision;
	return true;
}

FString FESGDialogueHandle::Resolve(const FString& Scope, const FString& Player, const FESGIntent& Intent) const
{
	if (!Intent.IsValid() || Intent.Version != 1 || Intent.OfferedRevision != Published || Intent.Target != Session ||
		Scope != WorldScope || Player != Viewer) return {};
	FJsonObject Plan;
	Plan.SetStringField(TEXT("do"), Intent.Verb);
	Plan.SetStringField(TEXT("session"), Session);
	Plan.SetStringField(TEXT("membership"), Membership);
	Plan.SetNumberField(TEXT("step"), Step);
	Plan.SetNumberField(TEXT("offer"), Offer);
	Plan.SetNumberField(TEXT("service_revision"), Service);
	if (Intent.Verb == TEXT("dialogue_choose") && Edges.IsValidIndex(Intent.Selection) && !Edges[Intent.Selection].IsEmpty())
		Plan.SetStringField(TEXT("edge"), Edges[Intent.Selection]);
	else if (Intent.Verb == TEXT("dialogue_confirm") && bConfirm && Intent.Selection <= 1)
		Plan.SetBoolField(TEXT("accept"), Intent.Selection == 1);
	else if (Intent.Selection != 0 || (Intent.Verb != TEXT("dialogue_continue") && Intent.Verb != TEXT("dialogue_leave")))
		return {};
	return ESG::Json(Plan);
}
