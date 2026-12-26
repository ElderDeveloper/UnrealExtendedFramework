// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGValidation.h"

namespace ESG::Dialogue
{
	// Resolve approved arguments at publication time. Replaying the same text never reads live facts.
	static bool FreezeWords(FESGContext& C, const FJsonObject& S, const FString& Player, const FJsonObject& Source, FJsonObject& Out)
	{
		if (!Source.HasField(TEXT("words"))) return true;
		const auto* Words = Obj(Source, TEXT("words"));
		if (!Words || Words->Values.Num() > 32) return C.Fail(TEXT("invalid_words"));
		auto Frozen = Clone(*Words);
		if (!BindLocals(C, S, *Frozen)) return false;
		for (auto& Pair : Frozen->Values)
		{
			if (!Id(Pair.Key)) return C.Fail(TEXT("invalid_words"));
			if (Pair.Value->Type == EJson::Object)
			{
				const auto& Fact = *Pair.Value->AsObject();
				if (!Id(Str(Fact, TEXT("key"))) || !OptionalIds(Fact, {TEXT("owner")})) return C.Fail(TEXT("invalid_words"));
				FJsonObject Read;
				Read.SetStringField(TEXT("owner"), Str(Fact, TEXT("owner"), Player));
				Read.SetStringField(TEXT("key"), Str(Fact, TEXT("key")));
				if (!C.Run(TEXT("rule_read"), Read)) return false;
				Pair.Value = C.Output->TryGetField(TEXT("value"));
			}
			if (Pair.Value->Type == EJson::String && Id(Pair.Value->AsString())) continue;
			if (Pair.Value->Type != EJson::Number || Int(*Frozen, Pair.Key, MIN_int64) == MIN_int64)
				return C.Fail(TEXT("invalid_words"));
		}
		Out.SetObjectField(TEXT("words"), Frozen);
		return true;
	}

	static bool Render(const FString& Pattern, const FJsonObject* Words, FString& Result)
	{
		if (Pattern.IsEmpty() || Pattern.Len() > 4096) return false;
		TSet<FString> Seen;
		for (int32 I = 0; I < Pattern.Len(); ++I)
		{
			if (Pattern[I] == TEXT('}')) return false;
			if (Pattern[I] != TEXT('{')) { Result.AppendChar(Pattern[I]); continue; }
			const int32 End = Pattern.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, I + 1);
			if (End == INDEX_NONE || !Words) return false;
			const FString Name = Pattern.Mid(I + 1, End - I - 1);
			if (!Words->HasField(Name)) return false;
			Seen.Add(Name);
			Result += Words->HasTypedField<EJson::String>(Name) ? Str(*Words, Name) : LexToString(Int(*Words, Name));
			I = End;
		}
		return !Words || Words->Values.Num() == Seen.Num();
	}

	bool SelectText(FESGContext& C, FJsonObject& S, const FJsonObject& N, const FString& Player, FJsonObject& Out)
	{
		const auto* Members = Obj(S, TEXT("members"));
		const auto* M = Members ? Obj(*Members, Player) : nullptr;
		const FString Role = M ? Str(*M, TEXT("role")) : Str(N, TEXT("role"));
		const auto* Private = Obj(N, TEXT("by_role"));
		const auto* Override = Private ? Obj(*Private, Role) : nullptr;
		const auto& Spec = Override ? *Override : N;
		const FString Shared = Str(S, TEXT("text"), Str(N, TEXT("text")));
		const FString Key = Override ? Str(Spec, TEXT("text"), Shared) : Shared;
		if (!Key.IsEmpty() && !Id(Key)) return C.Fail(TEXT("invalid_text"));
		Out.SetStringField(TEXT("text"), Key);
		const FString Speaker = Str(Spec, TEXT("speaker"), Str(N, TEXT("speaker")));
		if (!Speaker.IsEmpty())
		{
			if (!Id(Speaker)) return C.Fail(TEXT("invalid_speaker"));
			Out.SetStringField(TEXT("speaker"), Speaker);
		}
		if (!FreezeWords(C, S, Player, Spec.HasField(TEXT("words")) ? Spec : N, Out)) return false;
		if (const auto* Catalog = Obj(S, TEXT("texts")); Catalog && !Key.IsEmpty())
		{
			const auto* Languages = Obj(*Catalog, Key);
			if (!Languages || !Languages->HasTypedField<EJson::String>(TEXT("en")) || Languages->Values.Num() > 32)
				return C.Fail(TEXT("missing_text"));
			for (const auto& Pair : Languages->Values)
			{
				FString Formatted;
				if (!Id(Pair.Key) || Pair.Value->Type != EJson::String ||
					!Render(Pair.Value->AsString(), Obj(Out, TEXT("words")), Formatted)) return C.Fail(TEXT("invalid_translation"));
			}
			Out.SetObjectField(TEXT("translations"), Clone(*Languages));
		}
		return true;
	}

	bool Caption(FESGContext& C, const FJsonObject& Frozen, const FString& Culture, FJsonObject& Out)
	{
		for (const TCHAR* Key : {TEXT("text"), TEXT("speaker"), TEXT("words")})
			if (Frozen.HasField(Key)) Out.SetField(Key, Frozen.Values[Key]);
		if (const auto* Languages = Obj(Frozen, TEXT("translations")))
		{
			const auto Pattern = Str(*Languages, Culture, Str(*Languages, TEXT("en")));
			FString Rendered;
			if (!Render(Pattern, Obj(Frozen, TEXT("words")), Rendered)) return C.Fail(TEXT("invalid_translation"));
			Out.SetStringField(TEXT("localized"), Rendered);
		}
		return true;
	}
}
