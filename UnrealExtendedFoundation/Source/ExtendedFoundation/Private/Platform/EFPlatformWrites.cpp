// Copyright Moon Punch Games. All Rights Reserved.

#include "Platform/EFPlatformWrites.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

EEFPlatformFeature FEFPlatformWrite::GetFeature() const
{
	switch (Kind)
	{
	case EKind::Stats: return EEFPlatformFeature::Stats;
	case EKind::Score: return EEFPlatformFeature::Leaderboards;
	default:           return EEFPlatformFeature::Achievements;
	}
}

FString FEFPlatformWrite::Describe() const
{
	switch (Kind)
	{
	case EKind::Progress: return FString::Printf(TEXT("SetAchievementProgress %s %.2f"), *Id.ToString(), Progress);
	case EKind::Stats:    return FString::Printf(TEXT("UpdateStats (%d)"), Stats.Num());
	case EKind::Score:    return FString::Printf(TEXT("SubmitScore %s %lld"), *Id.ToString(), Score);
	default:              return FString::Printf(TEXT("UnlockAchievement %s"), *Id.ToString());
	}
}

namespace EFPlatformWritesPrivate
{
	using EKind = FEFPlatformWrite::EKind;

	const TCHAR* KindToString(EKind Kind)
	{
		switch (Kind)
		{
		case EKind::Progress: return TEXT("Progress");
		case EKind::Stats:    return TEXT("Stats");
		case EKind::Score:    return TEXT("Score");
		default:              return TEXT("Unlock");
		}
	}

	bool ReadKind(const FJsonObject& Json, EKind& OutKind)
	{
		FString Text;
		Json.TryGetStringField(TEXT("type"), Text);
		for (const EKind Kind : { EKind::Unlock, EKind::Progress, EKind::Stats, EKind::Score })
		{
			if (Text == KindToString(Kind))
			{
				OutKind = Kind;
				return true;
			}
		}
		return false;
	}

	bool ReadName(const FJsonObject& Json, const TCHAR* Field, FName& OutName)
	{
		FString Text;
		if (!Json.TryGetStringField(Field, Text) || Text.IsEmpty() || Text.Len() >= NAME_SIZE)
		{
			return false;
		}
		OutName = FName(*Text);
		return !OutName.IsNone();
	}

	// Whole numbers are text in the file: JSON numbers lose int64 precision above 2^53.
	bool ReadInteger(const FJsonObject& Json, const TCHAR* Field, int64& OutValue)
	{
		FString Text;
		return Json.TryGetStringField(Field, Text) && LexTryParseString(OutValue, *Text);
	}

	TSharedRef<FJsonObject> WriteToJson(const FEFPlatformWrite& Write)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("type"), KindToString(Write.Kind));
		if (Write.Kind != EKind::Stats)
		{
			Json->SetStringField(TEXT("id"), Write.Id.ToString());
		}
		if (Write.Kind == EKind::Progress)
		{
			Json->SetNumberField(TEXT("progress"), Write.Progress);
		}
		else if (Write.Kind == EKind::Score)
		{
			Json->SetStringField(TEXT("score"), LexToString(Write.Score));
		}
		else if (Write.Kind == EKind::Stats)
		{
			TArray<TSharedPtr<FJsonValue>> Stats;
			for (const FEFStatUpdate& Update : Write.Stats)
			{
				const TSharedRef<FJsonObject> Stat = MakeShared<FJsonObject>();
				Stat->SetStringField(TEXT("id"), Update.Id.ToString());
				Stat->SetStringField(TEXT("value"), LexToString(Update.Value));
				Stat->SetBoolField(TEXT("increment"), Update.Mode == EEFStatUpdateMode::Increment);
				Stats.Add(MakeShared<FJsonValueObject>(Stat));
			}
			Json->SetArrayField(TEXT("stats"), Stats);
		}
		return Json;
	}

	TSharedPtr<FEFPlatformWrite> WriteFromJson(const FJsonObject& Json)
	{
		const TSharedRef<FEFPlatformWrite> Write = MakeShared<FEFPlatformWrite>();
		if (!ReadKind(Json, Write->Kind))
		{
			return nullptr;
		}

		if (Write->Kind == EKind::Stats)
		{
			const TArray<TSharedPtr<FJsonValue>>* Stats = nullptr;
			if (!Json.TryGetArrayField(TEXT("stats"), Stats) || Stats->Num() == 0)
			{
				return nullptr;
			}
			for (const TSharedPtr<FJsonValue>& Value : *Stats)
			{
				const TSharedPtr<FJsonObject>* Stat = nullptr;
				FEFStatUpdate& Update = Write->Stats.AddDefaulted_GetRef();
				bool bIncrement = false;
				if (!Value.IsValid() || !Value->TryGetObject(Stat) || !ReadName(**Stat, TEXT("id"), Update.Id)
					|| !ReadInteger(**Stat, TEXT("value"), Update.Value) || !(*Stat)->TryGetBoolField(TEXT("increment"), bIncrement))
				{
					return nullptr;  // half of a batch would be another request than the game made
				}
				Update.Mode = bIncrement ? EEFStatUpdateMode::Increment : EEFStatUpdateMode::Set;
			}
			return Write;
		}

		if (!ReadName(Json, TEXT("id"), Write->Id))
		{
			return nullptr;
		}
		if (Write->Kind == EKind::Progress)
		{
			double Progress = 0.0;
			if (!Json.TryGetNumberField(TEXT("progress"), Progress) || !FMath::IsFinite(Progress))
			{
				return nullptr;
			}
			Write->Progress = FMath::Clamp(static_cast<float>(Progress), 0.f, 1.f);
		}
		if (Write->Kind == EKind::Score && !ReadInteger(Json, TEXT("score"), Write->Score))
		{
			return nullptr;
		}
		return Write;
	}
}

FString EFPlatformPrivate::WaitingWritesToJson(const TArray<FEFPlatformWaitingWrite>& Waiting)
{
	FString Text;
	if (Waiting.Num() == 0)
	{
		return Text;
	}

	TArray<TSharedPtr<FJsonValue>> Writes;
	for (const FEFPlatformWaitingWrite& Entry : Waiting)
	{
		const TSharedRef<FJsonObject> Json = EFPlatformWritesPrivate::WriteToJson(*Entry.What);
		TArray<TSharedPtr<FJsonValue>> Targets;
		for (const FEFPlatformWaitingWrite::FTarget& Target : Entry.Targets)
		{
			const TSharedRef<FJsonObject> TargetJson = MakeShared<FJsonObject>();
			if (!Target.Provider.IsNone())
			{
				TargetJson->SetStringField(TEXT("provider"), Target.Provider.ToString());
			}
			if (!Target.UserId.IsEmpty())
			{
				TargetJson->SetStringField(TEXT("user"), Target.UserId);
			}
			TargetJson->SetBoolField(TEXT("extra"), Target.bExtra);
			Targets.Add(MakeShared<FJsonValueObject>(TargetJson));
		}
		Json->SetArrayField(TEXT("targets"), Targets);

		TArray<TSharedPtr<FJsonValue>> SentTo;
		for (const FName& Provider : Entry.SentTo)
		{
			SentTo.Add(MakeShared<FJsonValueString>(Provider.ToString()));
		}
		Json->SetArrayField(TEXT("sentTo"), SentTo);
		Writes.Add(MakeShared<FJsonValueObject>(Json));
	}

	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetArrayField(TEXT("writes"), Writes);
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	FJsonSerializer::Serialize(Root, Writer);
	return Text;
}

bool EFPlatformPrivate::WaitingWritesFromJson(const FString& Text, TArray<FEFPlatformWaitingWrite>& OutWaiting)
{
	OutWaiting.Reset();
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	const TArray<TSharedPtr<FJsonValue>>* Writes = nullptr;
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid() || !Root->TryGetArrayField(TEXT("writes"), Writes))
	{
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Value : *Writes)
	{
		const TSharedPtr<FJsonObject>* Json = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Targets = nullptr;
		FEFPlatformWaitingWrite Entry;
		if (!Value.IsValid() || !Value->TryGetObject(Json) || !(*Json)->TryGetArrayField(TEXT("targets"), Targets))
		{
			continue;
		}
		Entry.What = EFPlatformWritesPrivate::WriteFromJson(**Json);

		for (const TSharedPtr<FJsonValue>& TargetValue : *Targets)
		{
			const TSharedPtr<FJsonObject>* TargetJson = nullptr;
			if (TargetValue.IsValid() && TargetValue->TryGetObject(TargetJson))
			{
				FEFPlatformWaitingWrite::FTarget Target;
				EFPlatformWritesPrivate::ReadName(**TargetJson, TEXT("provider"), Target.Provider);
				(*TargetJson)->TryGetStringField(TEXT("user"), Target.UserId);
				(*TargetJson)->TryGetBoolField(TEXT("extra"), Target.bExtra);
				// An account or a copy means nothing without its store.
				if (!Target.Provider.IsNone() || (Target.UserId.IsEmpty() && !Target.bExtra))
				{
					Entry.Targets.Add(MoveTemp(Target));
				}
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* SentTo = nullptr;
		if ((*Json)->TryGetArrayField(TEXT("sentTo"), SentTo))
		{
			for (const TSharedPtr<FJsonValue>& Provider : *SentTo)
			{
				FString Name;
				if (Provider.IsValid() && Provider->TryGetString(Name) && !Name.IsEmpty() && Name.Len() < NAME_SIZE)
				{
					Entry.SentTo.Add(FName(*Name));
				}
			}
		}

		if (Entry.What.IsValid() && Entry.Targets.Num() > 0)
		{
			OutWaiting.Add(MoveTemp(Entry));
		}
	}
	return true;
}
