// Copyright Moon Punch Games. All Rights Reserved.

#include "EELocValidateCommandlet.h"

#if WITH_EDITOR
#include "EELocRelease.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/Parse.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

DEFINE_LOG_CATEGORY_STATIC(LogEELocValidate, Log, All);

int32 EELocPipeline::EncodeValidation(const FReleaseReport* Report, const FString& Target, FString& OutJson)
{
	const int32 ExitCode = !Report ? 2 : Report->bReady ? 0 : 1;
	const auto Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("schemaVersion"), 1);
	Root->SetNumberField(TEXT("exitCode"), ExitCode);
	Root->SetStringField(TEXT("status"), !Report ? TEXT("unavailable") : Report->bReady ? TEXT("ready") : TEXT("blocked"));
	if (Report)
	{
		Root->SetStringField(TEXT("target"), Target);
		Root->SetNumberField(TEXT("errors"), Report->Errors);
		Root->SetNumberField(TEXT("warnings"), Report->Issues.Num() - Report->Errors);
		Root->SetNumberField(TEXT("pending"), Report->Pending);
		Root->SetBoolField(TEXT("dirty"), Report->bDirty);
		Root->SetNumberField(TEXT("unsaved"), Report->Unsaved);
		TMap<FString, TSharedPtr<FJsonObject>> Groups;
		for (const FEELocIssue& Issue : Report->Issues)
		{
			const FString Severity = Issue.Severity == EEELocIssueSeverity::Error ? TEXT("error") : TEXT("warning");
			const FString Key = Issue.Culture + TEXT("/") + Severity + TEXT("/") + Issue.RuleId.ToString();
			auto& Group = Groups.FindOrAdd(Key);
			if (!Group)
			{
				Group = MakeShared<FJsonObject>();
				Group->SetStringField(TEXT("culture"), Issue.Culture);
				Group->SetStringField(TEXT("severity"), Severity);
				Group->SetStringField(TEXT("rule"), Issue.RuleId.ToString());
				Group->SetNumberField(TEXT("count"), 0);
			}
			Group->SetNumberField(TEXT("count"), Group->GetNumberField(TEXT("count")) + 1);
		}
		Groups.KeySort([](const FString& A, const FString& B) { return A < B; });
		TArray<TSharedPtr<FJsonValue>> Results;
		for (const auto& Group : Groups) Results.Add(MakeShared<FJsonValueObject>(Group.Value));
		Root->SetArrayField(TEXT("groups"), Results);
	}

	OutJson.Reset();
	const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutJson);
	if (!FJsonSerializer::Serialize(Root, Writer)) return 2;
	return ExitCode;
}
#endif

UEELocValidateCommandlet::UEELocValidateCommandlet(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
	ShowErrorCount = false;
}

int32 UEELocValidateCommandlet::Main(const FString& Params)
{
#if WITH_EDITOR
	FString Target, Error, Json;
	FEELocalizationSession Session;
	FEELocReviewStore Reviews;
	EELocPipeline::FReleaseReport Report;
	const bool bLoaded = FParse::Value(*Params, TEXT("Target="), Target) && !Target.IsEmpty() &&
		Session.Open(Target, Error) && Reviews.Load(Session, Error);
	if (bLoaded)
	{
		// The interactive editor may already have discovered all glossaries. Commandlets start cold.
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().SearchAllAssets(true);
		Report = EELocPipeline::ValidateRelease(Session, Reviews);
	}
	const int32 ExitCode = EELocPipeline::EncodeValidation(bLoaded ? &Report : nullptr, Target, Json);
	UE_LOG(LogEELocValidate, Display, TEXT("EELocValidation %s"), *Json);
	return ExitCode;
#else
	return 2;
#endif
}
