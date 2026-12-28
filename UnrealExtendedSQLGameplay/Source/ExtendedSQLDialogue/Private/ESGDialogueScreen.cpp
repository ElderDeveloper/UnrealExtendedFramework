// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueScreen.h"
#include "ESGContext.h"
#include "ESGWorld.h"
#include "UObject/UObjectIterator.h"

UESGDialogueScreen* UESGDialogueScreen::OpenDialogueScreen(UESGIntentComponent* Channel, const FString& Session, const FString& Culture)
{
	// The engine writes fr-CA, a dialogue fr_ca.
	const FString Spoken = Culture.Replace(TEXT("-"), TEXT("_")).ToLower();
	if (!Channel || (!Session.IsEmpty() && !ESG::Id(Session)) || (!Spoken.IsEmpty() && !ESG::Id(Spoken)))
	{
		UE_LOG(LogExtendedSQLGameplay, Warning, TEXT("No dialogue screen for the talk %s in the culture %s: %s"), *Session, *Culture, Channel ? TEXT("the name cannot be used") : TEXT("the channel is missing"));
		return nullptr;
	}
	auto* Screen = NewObject<UESGDialogueScreen>(Channel);
	FJsonObject Question;
	Question.SetStringField(TEXT("ask"), Session.IsEmpty() ? TEXT("dialogue_lines") : TEXT("dialogue_view"));
	if (!Session.IsEmpty()) Question.SetStringField(TEXT("session"), Session);
	if (!Spoken.IsEmpty() && Spoken != TEXT("en")) Question.SetStringField(TEXT("culture"), Spoken);
	Screen->Asked = ESG::QuestionKey(ESG::Json(Question));
	Screen->Talk = Session;
	Screen->Link = Channel;
	Channel->OnNativeView.AddUObject(Screen, &UESGDialogueScreen::Receive);
	Channel->OnNativeReceipt.AddUObject(Screen, &UESGDialogueScreen::Answered);
	if (!Channel->OpenGameplayView(Screen->Asked))
	{
		Screen->CloseDialogueScreen();
		return nullptr;
	}
	// The channel may already know the content.
	if (FESGView Known; Channel->ReadGameplayView(Screen->Asked, Known)) Screen->Accept(Known);
	return Screen;
}

void UESGDialogueScreen::CloseDialogueScreen()
{
	if (auto* Channel = Link.Get())
	{
		Channel->OnNativeView.RemoveAll(this);
		Channel->OnNativeReceipt.RemoveAll(this);
		// The widget that takes the place of the last one may have opened its screen already. Both share one view.
		bool bShared = false;
		for (TObjectIterator<UESGDialogueScreen> It; It && !bShared; ++It) bShared = *It != this && IsValid(*It) && It->Link == Link && It->Asked == Asked;
		if (!bShared) Channel->CloseGameplayView(Asked);
	}
	Link.Reset();
	Accept({});
}

void UESGDialogueScreen::Receive(const FString& Question, const FESGView& View)
{
	if (Question == Asked) Accept(View);
}

static FESGData PartOf(const FJsonObject& Row, const TCHAR* Field)
{
	FESGData Out;
	if (const auto V = Row.TryGetField(Field); V && V->Type == EJson::Object) Out.Object = V->AsObject();
	return Out;
}

static FESGDialogueLine LineOf(const FJsonObject& Row)
{
	using namespace ESG;
	FESGDialogueLine Line;
	Line.Text = Str(Row, TEXT("text"));
	Line.Caption = Str(Row, TEXT("localized"));
	Line.Speaker = Str(Row, TEXT("speaker"));
	Line.Words = PartOf(Row, TEXT("words"));
	Line.Shows = PartOf(Row, TEXT("shows"));
	return Line;
}

TArray<FESGDialogueLine> UESGDialogueScreen::Lines(const FJsonObject& View)
{
	using namespace ESG;
	TArray<FESGDialogueLine> Out;
	if (const auto* Rows = Obj(View, TEXT("lines")))
	{
		for (const FString& Key : World::SortedKeys(*Rows))
		{
			const auto& Row = *Obj(*Rows, Key);
			auto& Line = Out.Add_GetRef(LineOf(Row));
			Line.Occurrence = Key;
			Line.SpeakerId = Str(Row, TEXT("speaker_id"));
			Line.Generation = Int(Row, TEXT("generation"));
			Line.Channel = Str(Row, TEXT("channel"));
			Line.Priority = Int(Row, TEXT("priority"));
		}
		// The louder one first, for a project that plays one after the other.
		Out.StableSort([](const auto& L, const auto& R) { return L.Priority > R.Priority; });
		return Out;
	}
	const FString Seat = Str(View, TEXT("session")) + TEXT("|") + Str(View, TEXT("membership")) + TEXT("|");
	if (const auto* Said = Obj(View, TEXT("said")))
	{
		auto& Line = Out.Add_GetRef(LineOf(*Said));
		Line.Player = Str(*Said, TEXT("player"));
		Line.Step = Int(*Said, TEXT("step"));
		Line.Occurrence = Seat + LexToString(Line.Step);
	}
	if (Str(View, TEXT("phase")) != TEXT("waiting") || (Str(View, TEXT("text")).IsEmpty() && !View.HasField(TEXT("shows")))) return Out;
	auto& Line = Out.Add_GetRef(LineOf(View));
	Line.Step = Int(View, TEXT("step"));
	Line.Occurrence = Seat + LexToString(Line.Step);
	const auto* Bodies = Obj(View, TEXT("speakers"));
	if (const auto* Body = Bodies ? Obj(*Bodies, Line.Speaker) : nullptr)
	{
		Line.SpeakerId = Str(*Body, TEXT("id"));
		Line.Generation = Int(*Body, TEXT("generation"));
		Line.SpeakerLost = Bool(*Body, TEXT("lost"));
		// Another body under the same name begins the line anew. What was loaded for the first one is not for it.
		Line.Occurrence += FString::Printf(TEXT("|%s|%lld%s"), *Line.SpeakerId, Line.Generation, Line.SpeakerLost ? TEXT("|lost") : TEXT(""));
	}
	return Out;
}

static FString ContentOf(const FESGDialogueLine& Line)
{
	FJsonObject Row;
	Row.SetStringField(TEXT("text"), Line.Text);
	Row.SetStringField(TEXT("caption"), Line.Caption);
	Row.SetStringField(TEXT("speaker"), Line.Speaker);
	for (const auto& Part : {TPair<const TCHAR*, const FESGData*>(TEXT("words"), &Line.Words), TPair<const TCHAR*, const FESGData*>(TEXT("shows"), &Line.Shows)})
		if (Part.Value->IsValid()) Row.SetStringField(Part.Key, ESG::SortedJson(*Part.Value->Object));
	return ESG::SortedJson(Row);
}

static FESGDialogueOption OptionOf(const FJsonObject& Row)
{
	using namespace ESG;
	FESGDialogueOption Option;
	Option.Edge = Str(Row, TEXT("edge"));
	Option.Button = Str(Row, TEXT("button"));
	Option.Caption = Str(Row, TEXT("localized"));
	Option.Reason = Str(Row, TEXT("locked"));
	Option.ReasonCaption = Str(Row, TEXT("localized_locked"));
	Option.Locked = Row.HasField(TEXT("locked"));
	Option.Words = PartOf(Row, TEXT("words"));
	Option.Shows = PartOf(Row, TEXT("shows"));
	return Option;
}

FESGDialogueView UESGDialogueScreen::ReadDialogueView(const FESGView& View)
{
	using namespace ESG;
	FESGDialogueView Out;
	const FJsonObject* Row = View.Known ? View.Data.Object.Get() : nullptr;
	if (!Row) return Out;
	Out.Known = true;
	const TPair<const TCHAR*, FString*> Names[] = {{TEXT("session"), &Out.Session}, {TEXT("dialogue"), &Out.Dialogue}, {TEXT("phase"), &Out.Phase}, {TEXT("outcome"), &Out.Outcome}, {TEXT("decides"), &Out.Decides},
		{TEXT("vote"), &Out.Vote}, {TEXT("paused"), &Out.Paused}, {TEXT("waits_for"), &Out.WaitsFor}, {TEXT("key"), &Out.PriceKey}, {TEXT("service"), &Out.Service}, {TEXT("operation"), &Out.Operation},
		{TEXT("result"), &Out.Result}, {TEXT("reason"), &Out.Reason}, {TEXT("receipt"), &Out.Receipt}};
	for (const auto& Name : Names) *Name.Value = Str(*Row, Name.Key);
	Out.Step = Int(*Row, TEXT("step"));
	Out.EndsAt = Int(*Row, TEXT("ends_at"));
	Out.Amount = Int(*Row, TEXT("amount"));
	Out.CanContinue = Bool(*Row, TEXT("can_continue"));
	Out.Leads = Bool(*Row, TEXT("leads"));
	Out.Observer = Bool(*Row, TEXT("observer"));
	Out.Affordable = Bool(*Row, TEXT("affordable"));
	Out.Lines = Lines(*Row);
	for (const auto& V : Arr(*Row, TEXT("options"))) if (const auto* Option = World::AsRow(V)) Out.Options.Add(OptionOf(*Option));
	Out.AsksConsent = Out.Phase == TEXT("confirming") && Row->HasField(TEXT("button"));
	if (Out.AsksConsent) Out.Consent = OptionOf(*Row);
	return Out;
}

float UESGDialogueScreen::GetDialogueSecondsLeft() const
{
	const FJsonObject* Row = Current.Known ? Current.Data.Object.Get() : nullptr;
	const int64 End = Row ? ESG::Int(*Row, TEXT("ends_at")) : 0;
	if (End <= 0) return -1;
	// The view says how late it was in the world when the host looked. From there on the own clock is good enough.
	return static_cast<float>(FMath::Max(0., (End * 1000 - Current.WorldTimeUs) / 1000000. - (FPlatformTime::Seconds() - KnownAt)));
}

void UESGDialogueScreen::Accept(const FESGView& View)
{
	const int64 Round = ++Rounds;
	Current = View;
	KnownAt = FPlatformTime::Seconds();
	const FJsonObject* Data = View.Known ? View.Data.Object.Get() : nullptr;
	const FString Phase = Data ? ESG::Str(*Data, TEXT("phase")) : FString();
	TArray<FESGDialogueLine> Now;
	if (Data) Now = Lines(*Data);
	// While somebody is asked for a payment, everybody still stands in front of the same line.
	const FString Same = Phase == TEXT("confirming") ? FString::Printf(TEXT("%s|%s|%lld"), *ESG::Str(*Data, TEXT("session")), *ESG::Str(*Data, TEXT("membership")), ESG::Int(*Data, TEXT("step"))) : FString();
	TArray<FString> Ended;
	for (int32 I = Active.Num() - 1; I >= 0; --I)
	{
		const FString Key = Active[I].Key;
		if (Now.ContainsByPredicate([&](const auto& Line) { return Line.Occurrence == Key; }) || (!Same.IsEmpty() && (Key == Same || Key.StartsWith(Same + TEXT("|"))))) continue;
		if (Active[I].bTold) Ended.Insert(Key, 0);
		Active.RemoveAt(I);
	}
	for (const auto& Line : Now)
	{
		const FString Content = ContentOf(Line);
		auto* Known = Active.FindByPredicate([&](const auto& Shown) { return Shown.Key == Line.Occurrence; });
		if (!Known) Known = &Active.Add_GetRef({Line.Occurrence, Content});
		Known->bAltered |= Known->Content != Content;
		Known->Content = Content;
	}
	// Tell only when everything is up to date here. A listener may close this screen or answer, and the next view can
	// arrive before this one is told. Then that one tells the rest.
	for (const FString& Key : Ended)
	{
		if (IsDialogueLineCurrent(Key)) continue;
		OnNativeStopped.Broadcast(Key);
		OnLineStopped.Broadcast(Key);
	}
	for (const auto& Line : Now)
	{
		if (Round != Rounds) return;
		auto* Shown = Active.FindByPredicate([&](const auto& One) { return One.Key == Line.Occurrence; });
		if (!Shown || (Shown->bTold && !Shown->bAltered)) continue;
		const bool bBegins = !Shown->bTold;
		Shown->bTold = true;
		Shown->bAltered = false;
		(bBegins ? OnNativeStarted : OnNativeChanged).Broadcast(Line);
		(bBegins ? OnLineStarted : OnLineChanged).Broadcast(Line);
	}
	if (Round != Rounds) return;
	OnDialogueView.Broadcast(View);
	if (Round == Rounds && bLeavesNext && Current.Known && Current.Version != LeaveVersion) LeaveAgain();
}

bool UESGDialogueScreen::IsDialogueLineCurrent(const FString& Occurrence) const
{
	return Active.ContainsByPredicate([&](const auto& Shown) { return Shown.Key == Occurrence; });
}

FGuid UESGDialogueScreen::Send(const FString& Verb, int32 Selection)
{
	auto* Channel = Link.Get();
	if (!Channel) return {};
	FESGIntent Intent;
	Intent.Verb = Verb;
	Intent.Target = Talk;
	Intent.Selection = Selection;
	Intent.View = Asked;
	// Exactly the content that this screen shows. The channel itself may already hold a newer one.
	Intent.OfferedRevision = Current.Offer;
	Intent.RequestId = FGuid::NewGuid();
	// The answer can arrive before the call returns.
	Sent.Add(Intent.RequestId);
	if (Channel->SendGameplayIntent(Intent)) return Intent.RequestId;
	Sent.Remove(Intent.RequestId);
	return {};
}

FGuid UESGDialogueScreen::AnswerDialogue(EESGDialogueAnswer Answer, int32 Option)
{
	using namespace ESG;
	const FJsonObject* Data = Current.Known ? Current.Data.Object.Get() : nullptr;
	if (!Data || Talk.IsEmpty()) return {};
	const FString Phase = Str(*Data, TEXT("phase"));
	switch (Answer)
	{
	case EESGDialogueAnswer::Choose:
	{
		const auto& Options = Arr(*Data, TEXT("options"));
		if (!Options.IsValidIndex(Option) || Options[Option]->Type != EJson::Object || Options[Option]->AsObject()->HasField(TEXT("locked"))) return {};
		return Send(TEXT("dialogue_choose"), Option);
	}
	case EESGDialogueAnswer::Continue:
		return Bool(*Data, TEXT("can_continue")) ? Send(TEXT("dialogue_continue"), 0) : FGuid();
	case EESGDialogueAnswer::Accept:
	case EESGDialogueAnswer::Decline:
		if (Phase != TEXT("confirming") || !Data->HasField(TEXT("button"))) return {};
		return Send(TEXT("dialogue_confirm"), Answer == EESGDialogueAnswer::Accept ? 1 : 0);
	default:
		if (Phase == TEXT("closed") || Phase == TEXT("left")) return {};
		LeaveTries = 0;
		bLeavesNext = false;
		LeaveVersion = Current.Version;
		return Leaving = LeavingNow = Send(TEXT("dialogue_leave"), 0);
	}
}

void UESGDialogueScreen::LeaveAgain()
{
	bLeavesNext = false;
	++LeaveTries;
	LeaveVersion = Current.Version;
	LeavingNow = Send(TEXT("dialogue_leave"), 0);
}

void UESGDialogueScreen::Answered(FGuid Request, const FESGReceipt& Receipt)
{
	if (!Sent.Contains(Request)) return;
	if (Receipt.Terminal) Sent.Remove(Request);
	const bool bLeaves = Request == LeavingNow;
	if (bLeaves && Receipt.Terminal && !Receipt.Accepted && Receipt.Reason == TEXT("stale_offer") && Current.Known && LeaveTries < 8)
	{
		// The talk went on while the player was leaving. That is no reason to stay. The new view may still be on its way.
		if (Current.Version == LeaveVersion) bLeavesNext = true;
		else LeaveAgain();
		if (bLeavesNext || LeavingNow.IsValid()) return;
	}
	OnDialogueReceipt.Broadcast(bLeaves ? Leaving : Request, Receipt);
}

FString UESGDialogueScreen::MakeDialoguePlan(const FESGIntent& Intent)
{
	using namespace ESG;
	if (!Intent.IsValid() || Intent.Version != 1 || !Id(Intent.Target) || Intent.Selection < 0) return {};
	if (!Intent.View.IsEmpty())
	{
		// Whoever names a view has to name the one that shows this talk.
		const auto Question = Parse(Intent.View);
		if (Str(*Question, TEXT("ask")) != TEXT("dialogue_view") || Str(*Question, TEXT("session")) != Intent.Target) return {};
	}
	FJsonObject Plan;
	Plan.SetStringField(TEXT("do"), TEXT("dialogue_answer"));
	Plan.SetStringField(TEXT("session"), Intent.Target);
	if (Intent.Verb == TEXT("dialogue_choose"))
	{
		Plan.SetStringField(TEXT("answer"), TEXT("choose"));
		Plan.SetNumberField(TEXT("selection"), Intent.Selection);
	}
	else if (Intent.Verb == TEXT("dialogue_confirm") && Intent.Selection <= 1) Plan.SetStringField(TEXT("answer"), Intent.Selection == 1 ? TEXT("accept") : TEXT("decline"));
	else if (Intent.Verb == TEXT("dialogue_continue") && Intent.Selection == 0) Plan.SetStringField(TEXT("answer"), TEXT("continue"));
	else if (Intent.Verb == TEXT("dialogue_leave") && Intent.Selection == 0) Plan.SetStringField(TEXT("answer"), TEXT("leave"));
	else return {};
	return Json(Plan);
}
