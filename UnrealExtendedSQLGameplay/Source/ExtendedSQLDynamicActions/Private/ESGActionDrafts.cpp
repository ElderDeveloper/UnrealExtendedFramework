// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionLife.h"
#include "ESGValidation.h"

namespace ESG::Dynamic
{
	// Choose from the pool without putting back. Only upgrades that change one of the actions are worth offering.
	static bool RollChoices(FESGContext& C, FRow& Draft, const FString& Name)
	{
		const auto* Pool = Obj(Draft, TEXT("pool"));
		const int64 Wanted = Int(Draft, TEXT("count"), 3), Rolled = Int(Draft, TEXT("rolls")) + 1;
		Draft.SetNumberField(TEXT("rolls"), Rolled);
		TMap<FString, int64> Weights;
		for (const auto& Pair : Pool->Values) if (Int(*Pool, FString(*Pair.Key)) > 0) Weights.Add(FString(*Pair.Key), Int(*Pool, FString(*Pair.Key)));
		TArray<FString> Names;
		Weights.GenerateKeyArray(Names);
		Names.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		auto Choices = MakeShared<FRow>();
		int32 Tries = 0;
		while (Names.Num() && Choices->Values.Num() < Wanted)
		{
			int64 Total = 0;
			for (const FString& Modifier : Names) Total += Weights[Modifier];
			double Roll = C.Random(FString::Printf(TEXT("dynamic_draft|%s|%lld|%d"), *Name, Rolled, ++Tries)) * double(Total);
			int32 Pick = Names.Num() - 1;
			for (int32 I = 0; I < Names.Num(); ++I) if ((Roll -= double(Weights[Names[I]])) < 0) { Pick = I; break; }
			const FString Modifier = Names[Pick];
			Names.RemoveAt(Pick);
			FString Reason = TEXT("no_action");
			for (const auto& V : Arr(Draft, TEXT("actions")))
			{
				FString Found, Refusal;
				if (!C.Attempt([&] { return JudgeOffer(C, V->AsString(), Modifier, Found); }, Refusal))
				{
					// Nobody has looked at this upgrade, so it must not be missing in silence.
					if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
					continue;
				}
				// Unknown may be an improvement. It is offered rather than hidden.
				if (Found == TEXT("changed") || Found == TEXT("unknown")) { Reason = Found; break; }
			}
			if (Reason != TEXT("no_action")) Ensure(*Choices, Modifier).SetStringField(TEXT("effect"), Reason);
		}
		if (Choices->Values.IsEmpty()) return C.Fail(TEXT("nothing_to_offer"));
		Draft.SetObjectField(TEXT("choices"), Choices);
		return true;
	}

	static void TellDraft(FESGContext& C, const FString& Name, const FRow& Draft, const TCHAR* Event, const FString& Choice)
	{
		auto Payload = MakeShared<FRow>();
		Payload->SetStringField(TEXT("draft"), Name);
		Payload->SetStringField(TEXT("owner"), Str(Draft, TEXT("owner")));
		Payload->SetNumberField(TEXT("choices"), Obj(Draft, TEXT("choices"))->Values.Num());
		if (!Choice.IsEmpty()) Payload->SetStringField(TEXT("modifier"), Choice);
		C.EmitOwned(Event, Payload);
	}

	static bool OfferDraft(FESGContext& C, const FRow& A)
	{
		const FString Name = Str(A, TEXT("draft")), Source = Str(A, TEXT("source"), Name), Kind = Str(A, TEXT("kind"), TEXT("draft"));
		const auto* Pool = Obj(A, TEXT("pool"));
		if (C.bResolvedIntent || C.VisibleQuestions || C.IsProviderReentry()) return C.Fail(TEXT("access_denied"));
		if (!Id(Name) || !Id(Source) || !Id(Kind) || !Pool || Pool->Values.IsEmpty() || Pool->Values.Num() > 64 || !IdList(A, TEXT("actions")) || Arr(A, TEXT("actions")).IsEmpty() || Arr(A, TEXT("actions")).Num() > 8 ||
			!OptionalIntegers(A, {TEXT("count"), TEXT("picks")}, 1, 16) || !OptionalIntegers(A, {TEXT("rerolls")}, 0, 64) || !OptionalIntegers(A, {TEXT("layer")}, MIN_int32, MAX_int32) || !OptionalFields(A, EJson::Boolean, {TEXT("travels")}) || (A.HasField(TEXT("until")) && Int(A, TEXT("until")) <= C.Now)) return C.Fail(TEXT("invalid_draft"));
		for (const auto& Pair : Pool->Values) if (!Id(FString(*Pair.Key)) || !Positive(*Pool, FString(*Pair.Key), 0, 1000000)) return C.Fail(TEXT("invalid_draft"));
		// One that was picked keeps its name for a while. One whose time ran out gave nothing, so its name is free.
		if (const auto* Known = FindRow(C, TEXT("drafts"), Name); Known && !(Known->HasField(TEXT("until")) && !Known->HasField(TEXT("closed_at")) && C.Now >= Int(*Known, TEXT("until")))) return C.Fail(TEXT("draft_exists"));
		auto Draft = MakeShared<FRow>();
		Draft->SetStringField(TEXT("owner"), C.Issuer);
		Draft->SetStringField(TEXT("source"), Source);
		Draft->SetStringField(TEXT("kind"), Kind);
		Draft->SetObjectField(TEXT("pool"), Clone(*Pool));
		Draft->SetArrayField(TEXT("actions"), Arr(A, TEXT("actions")));
		for (const TCHAR* Field : {TEXT("count"), TEXT("layer"), TEXT("until"), TEXT("travels")}) if (const auto V = A.TryGetField(Field)) Draft->SetField(Field, V);
		Draft->SetNumberField(TEXT("picks"), Int(A, TEXT("picks"), 1));
		Draft->SetNumberField(TEXT("rerolls"), Int(A, TEXT("rerolls")));
		Draft->SetNumberField(TEXT("revision"), 1);
		if (!RollChoices(C, *Draft, Name)) return false;
		Ensure(C.State(TEXT("dynamic_actions")), TEXT("drafts")).SetObjectField(Name, Draft);
		TellDraft(C, Name, *Draft, TEXT("dynamic_draft_offered"), FString());
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("draft"), Name);
		C.Output->SetNumberField(TEXT("revision"), 1);
		C.Output->SetObjectField(TEXT("choices"), Clone(*Obj(*Draft, TEXT("choices"))));
		return true;
	}

	static bool TakeDraft(FESGContext& C, const FRow& A)
	{
		const FString Name = Str(A, TEXT("draft")), Choice = Str(A, TEXT("choice"));
		const auto* Known = FindRow(C, TEXT("drafts"), Name);
		if (!Known || Str(*Known, TEXT("owner")) != C.Issuer || Known->HasField(TEXT("closed_at"))) return C.Fail(TEXT("draft_unavailable"));
		if (Known->HasField(TEXT("until")) && C.Now >= Int(*Known, TEXT("until"))) return C.Fail(TEXT("draft_expired"));
		if (A.HasField(TEXT("revision")) && Int(A, TEXT("revision"), -1) != Int(*Known, TEXT("revision"))) return C.Fail(TEXT("draft_changed"));
		// The player chooses. What is worth offering is the author's question.
		FAuthor Author(C);
		auto Draft = Clone(*Known);
		Draft->SetNumberField(TEXT("revision"), Int(*Draft, TEXT("revision")) + 1);
		const bool bReroll = C.Operation == TEXT("dynamic_reroll");
		int64 Left = 0;
		if (bReroll)
		{
			if (Int(*Draft, TEXT("rerolls")) < 1) return C.Fail(TEXT("no_rerolls"));
			Draft->SetNumberField(TEXT("rerolls"), Int(*Draft, TEXT("rerolls")) - 1);
			if (!RollChoices(C, *Draft, Name)) return false;
		}
		else
		{
			if (!Id(Choice) || !Obj(*Draft, TEXT("choices"))->HasField(Choice)) return C.Fail(TEXT("invalid_choice"));
			const FString Kind = Str(*Draft, TEXT("kind")), Source = Str(*Draft, TEXT("source"));
			auto Grant = MakeShared<FRow>();
			const auto* Before = FindRow(C, TEXT("sources"), SourceKey(C.Issuer, Kind, Source));
			const auto* Owned = Before ? Obj(*Before, TEXT("grants")) : nullptr;
			auto& Grants = Ensure(*Grant, TEXT("grants"));
			if (Owned) Grants.Values = Clone(*Owned)->Values;
			Grants.SetNumberField(Choice, Int(Grants, Choice) + 1);
			Grant->SetStringField(TEXT("source"), Source);
			Grant->SetStringField(TEXT("kind"), Kind);
			Grant->SetNumberField(TEXT("layer"), Int(*Draft, TEXT("layer"), Before ? Int(*Before, TEXT("layer")) : 0));
			Grant->SetNumberField(TEXT("revision"), Before ? Int(*Before, TEXT("revision")) : 0);
			if (Bool(*Draft, TEXT("travels")) || (Before && Bool(*Before, TEXT("travels")))) Grant->SetBoolField(TEXT("travels"), true);
			if (!ReplaceSource(C, *Grant)) return false;
			Left = Int(*Draft, TEXT("picks")) - 1;
			Draft->SetNumberField(TEXT("picks"), Left);
			TellDraft(C, Name, *Draft, TEXT("dynamic_draft_picked"), Choice);
			if (Left > 0)
			{
				Ensure(*Draft, TEXT("choices")).RemoveField(Choice);
				if (Obj(*Draft, TEXT("choices"))->Values.IsEmpty()) Left = 0;
			}
		}
		auto& Rows = Ensure(C.State(TEXT("dynamic_actions")), TEXT("drafts"));
		if (bReroll || Left > 0) Rows.SetObjectField(Name, Draft);
		else
		{
			// Only the name stays for a while, so the same draft cannot be offered twice.
			auto& Row = Ensure(Rows, Name);
			Row.Values.Reset();
			Row.SetStringField(TEXT("owner"), C.Issuer);
			Row.SetStringField(TEXT("choice"), Choice);
			Row.SetNumberField(TEXT("closed_at"), C.Now);
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("draft"), Name);
		C.Output->SetNumberField(TEXT("picks"), bReroll ? Int(*Draft, TEXT("picks")) : Left);
		if (bReroll || Left > 0) C.Output->SetObjectField(TEXT("choices"), Clone(*Obj(*Draft, TEXT("choices"))));
		return true;
	}
}

void RegisterESGActionDrafts()
{
	using namespace ESG::Dynamic;
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_draft"), &OfferDraft, TEXT("host draft:id actions:ids pool:object count:count? picks:count? rerolls:int? source:id? kind:id? layer:int? until:int? travels:bool? > draft:id revision:int choices:object"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_pick"), &TakeDraft, TEXT("draft:id choice:id revision:int? > draft:id picks:int choices:object?"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_reroll"), &TakeDraft, TEXT("draft:id revision:int? > draft:id picks:int choices:object?"));
}
