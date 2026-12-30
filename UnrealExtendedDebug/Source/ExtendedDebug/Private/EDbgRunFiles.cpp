// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDbgRun.h"

#if EXTENDED_DEBUG_ENABLED

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EDbgSettings.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProperties.h"
#include "Json/EFJsonTypes.h"
#include "Misc/App.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/Archive.h"

namespace EDbgRun
{
	static int32 MaxBytes(EFile File)
	{
		switch (File)
		{
		case EFile::Scenario: return 16384;
		case EFile::Recording: return 512 * 1024;
		case EFile::GameplayTrace: return EFGameplayTrace::MaxFileBytes;
		default: return 4 * 1024 * 1024;
		}
	}

	static FString Path(EFile File, const FString& Id)
	{
		if (!EDbgScenario::IsIdentifier(Id)) return {};
		const FString Upper = Id.ToUpper();
		if (Upper == TEXT("AUX") || Upper == TEXT("NUL") || Upper == TEXT("PRN") || Upper == TEXT("CON")
			|| (Upper.Len() == 4 && (Upper.StartsWith(TEXT("COM")) || Upper.StartsWith(TEXT("LPT"))) && FChar::IsDigit(Upper[3])))
		{
			return {};
		}
		const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ExtendedDebug"));
		switch (File)
		{
		case EFile::Scenario: return Root / TEXT("Scenarios") / (Id + TEXT(".json"));
		case EFile::Recording: return Root / TEXT("Recordings") / (Id + TEXT(".json"));
		case EFile::GameplayTrace: return Root / TEXT("Runs") / Id / TEXT("gameplay-trace.json");
		case EFile::AssetTrace: return Root / TEXT("Runs") / Id / TEXT("asset-trace.json");
		default: return Root / TEXT("Runs") / Id / TEXT("result.json");
		}
	}

	static bool Allowed(const FString& FullPath, bool bWrite)
	{
		return IsInGameThread() && UEDbgSettings::Get()->bEnabled && !FullPath.IsEmpty()
			&& EFJson::IsFileAccessAllowed(FullPath, bWrite, TEXT("ExtendedDebug.Playtest"));
	}

	bool Read(EFile File, const FString& Id, FString& Json, FString& Error)
	{
		const FString Source = Path(File, Id);
		if (!Allowed(Source, false))
		{
			Error = TEXT("Invalid id or read access denied.");
			return false;
		}
		TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Source, FILEREAD_Silent));
		if (!Reader || Reader->TotalSize() < 1 || Reader->TotalSize() > MaxBytes(File)
			|| !FFileHelper::LoadFileToString(Json, *Reader, FFileHelper::EHashOptions::None) || Reader->IsError())
		{
			Error = TEXT("Missing, unreadable or oversized JSON document.");
			return false;
		}
		Error.Reset();
		return true;
	}

	bool CanPublish(EFile File, const FString& Id, FString& Error)
	{
		const FString Target = Path(File, Id);
		if (!Allowed(Target, true) || FPaths::FileExists(Target)
			|| ((File == EFile::Result || File == EFile::GameplayTrace || File == EFile::AssetTrace) && FPaths::DirectoryExists(FPaths::GetPath(Target))))
		{
			Error = TEXT("Use a fresh identifier and allow writes to Saved/ExtendedDebug.");
			return false;
		}
		Error.Reset();
		return true;
	}

	// CanPublish checks the fresh run directory before its first file. Recheck every destination too.
	static bool PublishFile(EFile File, const FString& Id, const FString& Json, FString& Error)
	{
		const FString Target = Path(File, Id);
		if (!Allowed(Target, true) || FPaths::FileExists(Target))
		{
			Error = TEXT("Output already exists or access denied.");
			return false;
		}
		const FString Temp = Target + TEXT(".") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".tmp");
		IFileManager& Files = IFileManager::Get();
		if (Json.IsEmpty() || FTCHARToUTF8(*Json).Length() > MaxBytes(File) || !Allowed(Temp, true)
			|| !Files.MakeDirectory(*FPaths::GetPath(Target), true))
		{
			Error = TEXT("Output too large or temporary storage unavailable.");
			return false;
		}
		if (!FFileHelper::SaveStringToFile(Json, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
			&Files, FILEWRITE_NoReplaceExisting) || !Allowed(Target, true) || !Files.Move(*Target, *Temp, false))
		{
			Files.Delete(*Temp, false, false, true);
			Error = TEXT("Failed to publish the complete document. Choose a fresh id and check write permissions.");
			return false;
		}
		return true;
	}

	bool Publish(EFile File, const FString& Id, const FString& Json, FString& Error)
	{
		return CanPublish(File, Id, Error) && PublishFile(File, Id, Json, Error);
	}

	static TSharedPtr<FJsonValue> JsonValue(const TOptional<FEDbgValue>& Value)
	{
		if (!Value.IsSet()) return MakeShared<FJsonValueNull>();
		if (Value.GetValue().Type == EEDbgObservationType::Boolean) return MakeShared<FJsonValueBoolean>(Value.GetValue().Number != 0);
		return MakeShared<FJsonValueNumber>(Value.GetValue().Number);
	}

	static TSharedPtr<FJsonValue> AttemptJson(const FEDbgAttemptResult& Attempt, int32 Number)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("attempt"), Number);
		Object->SetStringField(TEXT("outcome"), OutcomeName(Attempt.Outcome));
		Object->SetStringField(TEXT("first_mismatch"), Attempt.FirstMismatch);
		Object->SetBoolField(TEXT("cleaned"), Attempt.bCleaned);
		TArray<TSharedPtr<FJsonValue>> Blocks;
		for (const FEDbgBlockResult& Block : Attempt.Blocks)
		{
			TSharedRef<FJsonObject> Step = MakeShared<FJsonObject>();
			Step->SetNumberField(TEXT("step"), Block.Step);
			Step->SetStringField(TEXT("outcome"), OutcomeName(Block.Outcome));
			TSharedRef<FJsonObject> Checks = MakeShared<FJsonObject>();
			for (const FEDbgCheck& Check : Block.Checks)
			{
				TSharedRef<FJsonObject> Values = MakeShared<FJsonObject>();
				Values->SetField(TEXT("expected"), JsonValue(TOptional<FEDbgValue>(Check.Expected)));
				Values->SetField(TEXT("observed"), JsonValue(Check.Actual));
				Checks->SetObjectField(Check.Id, Values);
			}
			Step->SetObjectField(TEXT("checks"), Checks);
			Blocks.Add(MakeShared<FJsonValueObject>(Step));
		}
		Object->SetArrayField(TEXT("steps"), Blocks);
		return MakeShared<FJsonValueObject>(Object);
	}

	// Both traces are bounded rings. Only the oldest rows may be dropped to fit the UTF-8 budget.
	template<typename T>
	static TSharedPtr<FJsonObject> WriteTrace(EFile File, const FString& Id, const TArray<T>& Entries, int32 Dropped,
		FString (*Serialize)(const TArray<T>&, int32), int32& OutRows, int32& OutDropped)
	{
		TArray<T> Ordered;
		Ordered.Reserve(Entries.Num());
		for (int32 Index = 0; Index < Entries.Num(); ++Index)
		{
			Ordered.Add(Entries[(Dropped + Index) % Entries.Num()]);
		}
		FString Json = Serialize(Ordered, Dropped);
		while (Ordered.Num() > 1 && FTCHARToUTF8(*Json).Length() > MaxBytes(File))
		{
			const int32 Remove = Ordered.Num() / 2;
			Ordered.RemoveAt(0, Remove);
			Dropped += Remove;
			Json = Serialize(Ordered, Dropped);
		}
		// The containing run directory was checked once, before either trace was written.
		FString Error;
		if (!PublishFile(File, Id, Json, Error)) return nullptr;
		OutRows = Ordered.Num();
		OutDropped = Dropped;
		const TSharedRef<FJsonObject> Trace = MakeShared<FJsonObject>();
		Trace->SetStringField(TEXT("file"), FPaths::GetCleanFilename(Path(File, Id)));
		Trace->SetNumberField(TEXT("rows"), OutRows);
		Trace->SetNumberField(TEXT("dropped"), OutDropped);
		return Trace;
	}

	bool WriteResult(const FEDbgRun& Run, FEDbgRunResult& Result)
	{
		TSharedPtr<FJsonObject> Scenario;
		if (!EFJson::ParseObject(EDbgScenario::Serialize(Run.Plan), Scenario)) return false;
		TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetNumberField(TEXT("schema"), 1);
		Root->SetBoolField(TEXT("complete"), true);
		Root->SetStringField(TEXT("run_id"), Result.RunId);
		Root->SetStringField(TEXT("outcome"), OutcomeName(Result.Outcome));
		Root->SetStringField(TEXT("platform"), FPlatformProperties::PlatformName());
		Root->SetStringField(TEXT("build"), LexToString(FApp::GetBuildConfiguration()));
		Root->SetStringField(TEXT("engine"), FEngineVersion::Current().ToString());
		Root->SetNumberField(TEXT("player"), Run.Context.Player);
		Root->SetNumberField(TEXT("seed"), Run.Context.Seed);
		Root->SetObjectField(TEXT("scenario"), Scenario);
		Root->SetNumberField(TEXT("dropped_events"), Result.DroppedEvents);
		Root->SetStringField(TEXT("first_mismatch"), Result.FirstMismatch);
		TArray<TSharedPtr<FJsonValue>> Attempts;
		for (int32 Index = 0; Index < Run.Attempts.Num(); ++Index) Attempts.Add(AttemptJson(Run.Attempts[Index], Index + 1));
		Root->SetArrayField(TEXT("attempts"), Attempts);
		TArray<TSharedPtr<FJsonValue>> Events;
		for (int32 Seq = Result.DroppedEvents + 1; Seq <= Run.Sequence; ++Seq)
		{
			const FEDbgEvent& E = Run.BySequence(Seq);
			TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetNumberField(TEXT("sequence"), E.Sequence);
			Item->SetNumberField(TEXT("attempt"), E.Attempt);
			Item->SetNumberField(TEXT("step"), E.Step);
			Item->SetNumberField(TEXT("frame"), double(E.Frame));
			Item->SetNumberField(TEXT("ms"), E.Ms);
			Item->SetStringField(TEXT("role"), E.Role);
			Item->SetStringField(TEXT("event"), E.Kind);
			Item->SetStringField(TEXT("field"), E.Field);
			Item->SetField(TEXT("value"), JsonValue(E.Value));
			Events.Add(MakeShared<FJsonValueObject>(Item));
		}
		Root->SetArrayField(TEXT("timeline"), Events);
		FString Error;
		if (!CanPublish(EFile::Result, Result.RunId, Error)) return false;
		// Publish the report last so a partial export never looks complete.
		if (Run.bTraceRequested)
		{
			const auto Trace = WriteTrace(EFile::GameplayTrace, Result.RunId, Run.Gameplay, Run.GameplayDropped,
				EFGameplayTrace::ToJson, Result.GameplayEvents, Result.DroppedGameplayEvents);
			if (!Trace) return false;
			Result.bGameplayTraceWritten = true;
			Root->SetObjectField(TEXT("gameplay_trace"), Trace);
		}
		if (Run.bAssetTraceRequested)
		{
			const auto Trace = WriteTrace(EFile::AssetTrace, Result.RunId, Run.AssetEvents, Run.AssetDropped,
				EFAssets::ToJson, Result.AssetEvents, Result.DroppedAssetEvents);
			if (!Trace) return false;
			Result.bAssetTraceWritten = true;
			Root->SetObjectField(TEXT("asset_trace"), Trace);
		}
		return PublishFile(EFile::Result, Result.RunId, EFJson::ObjectToString(Root), Error);
	}
}

#endif
