// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLExpedition.h"

#include "ESQLSubsystem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"

void AESQLExpedition::StartGame()
{
	UClass* Blueprint = LoadClass<AESQLExpedition>(nullptr, TEXT("/Game/Probe/BP_Expedition.BP_Expedition_C"));
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Blueprint && Context.WorldType == EWorldType::Game && Context.World())
		{
			if (APlayerController* PC = Context.World()->GetFirstPlayerController())
			{
				PC->ClientSetHUD(Blueprint);
				if (Cast<AESQLExpedition>(PC->GetHUD())) return;
			}
		}
	}
	FPlatformMisc::RequestExitWithStatus(false, 2, TEXT("Expedition Blueprint or player missing"));
}

void AESQLExpedition::BeginPlay()
{
	Super::BeginPlay();
	Deadline = FPlatformTime::Seconds() + 30;
	Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Expedition"));
	IFileManager::Get().MakeDirectory(*Directory, true);
	bPlaying = FParse::Param(FCommandLine::Get(), TEXT("ESQLPlay"));
	bLive = FParse::Param(FCommandLine::Get(), TEXT("ESQLLive"));
	if (bLive) Deadline = FPlatformTime::Seconds() + 120;
	SavePath = Directory / (bPlaying ? TEXT("Player.db") : TEXT("Probe.db"));
	bRestoring = bPlaying ? FPaths::FileExists(SavePath) : FParse::Param(FCommandLine::Get(), TEXT("ESQLResume"));
	const FString Content = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Expedition"));
	FESQLProfile Profile;
	Profile.CatalogPath = Content / TEXT("Catalog.db");
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *(Content / TEXT("profile.json"))) ||
		!FESQLProfile::FromJson(Json, TEXT("world"), Profile).IsSuccess())
		return Finish(TEXT("Invalid profile"));
	if (bRestoring) Profile.SnapshotPath = SavePath;
	else if (FPaths::FileExists(SavePath) || !FFileHelper::LoadFileToString(Profile.InitialSchema, *(Content / TEXT("World.sql"))))
		return Finish(TEXT("New game needs a fresh save path and world schema"));
	const FESQLResult Opened = GetGameInstance()->GetSubsystem<UESQLSubsystem>()->OpenSession(Profile, Session);
	if (!Opened.IsSuccess()) return Finish(TEXT("Open failed. ") + Opened.Message);
	for (const TCHAR* Id : {TEXT("list_missions"), TEXT("buy_perk"), TEXT("mission_progress"), TEXT("set_progress")})
	{
		FString Sql, Contract;
		const FString Prefix = Content / Id;
		if (!FFileHelper::LoadFileToString(Sql, *(Prefix + TEXT(".sql"))) ||
			!FFileHelper::LoadFileToString(Contract, *(Prefix + TEXT(".contract.json"))))
			return Finish(TEXT("Missing contract files"));
		const FESQLResult Loaded = Session->LoadContract(Sql, Contract);
		if (!Loaded.IsSuccess()) return Finish(FString(Id) + TEXT(" failed. ") + Loaded.Message);
	}
	if (bLive) StartLive();
	else CompareRead(0);
}

void AESQLExpedition::CompareRead(int64 Minimum)
{
	Session->ReadNamed(TEXT("list_missions"), UESQLRead::BindInteger(TEXT("minimum"), Minimum),
		[Weak = TWeakObjectPtr<AESQLExpedition>(this), Minimum](FESQLResult R)
	{
		if (!Weak.IsValid() || Weak->bDone) return;
		if (!R.IsSuccess() || R.Rows.Num() != (Minimum == 0 ? 2 : 0))
			return Weak->Finish(TEXT("Unexpected C++ rows. ") + R.Message);
		Weak->NativeRows = MoveTemp(R.Rows);
		Weak->ListMissions(Minimum, TEXT("list_missions"));
	});
}

void AESQLExpedition::ReadFailed()
{
	Finish(TEXT("Blueprint query failed"));
}

void AESQLExpedition::ReceiveMissions(const TArray<FESQLRecord>& Rows)
{
	if (bDone) return;
	if (bLive) return VerifyLive(Rows);
	if (Rows.Num() != NativeRows.Num()) return Finish(TEXT("Blueprint result count"));
	for (int32 I = 0; I < Rows.Num(); ++I)
	{
		const auto& BP = Rows[I].Values;
		const auto& Cpp = NativeRows[I];
		if (BP.Num() != 3 || Cpp.Num() != 3) return Finish(TEXT("Column count"));
		for (int32 J = 0; J < 3; ++J)
		{
			if (BP[J].Type != Cpp[J].Type || BP[J].Type != (J == 2 ? EESQLType::Integer : EESQLType::Text) ||
				BP[J].IntegerValue != Cpp[J].IntegerValue || !BP[J].TextValue.Equals(Cpp[J].TextValue, ESearchCase::CaseSensitive))
				return Finish(TEXT("Typed results differ"));
		}
	}
	if (++PassedReads == 1)
	{
		Missions = Rows;
		return CompareRead(MAX_int64);
	}
	if (PassedReads != 2) return Finish(TEXT("Unexpected repeat callback"));
	if (bRestoring) return VerifyBalance();
	if (!bPlaying) return Buy();
	bReady = true;
	Message = TEXT("Press B to unlock Pathfinder for 75 credits and save");
}

void AESQLExpedition::Buy()
{
	bReady = false;
	Deadline = FPlatformTime::Seconds() + 30;
	Message = TEXT("Saving...");
	// Both requests leave the game thread before either completion can be delivered.
	for (int32 Request = 0; Request < 2; ++Request)
	{
		Session->WriteNamed(TEXT("buy_perk"), {{TEXT("perk_id"), FESQLValue::Text(TEXT("pathfinder"))}},
			[Weak = TWeakObjectPtr<AESQLExpedition>(this)](FESQLResult R)
		{
			if (!Weak.IsValid() || Weak->bDone) return;
			if (R.IsSuccess()) ++Weak->Purchases;
			else if (R.Status == EESQLStatus::Refused) ++Weak->Refused;
			else return Weak->Finish(TEXT("Purchase error. ") + R.Message);
			if (Weak->Purchases + Weak->Refused != 2) return;
			if (Weak->Purchases != 1) return Weak->Finish(TEXT("Expected a single purchase"));
			Weak->VerifyBalance();
		});
	}
}

void AESQLExpedition::VerifyBalance()
{
	FESQLStatement Query;
	Query.Sql = TEXT("SELECT credits,(SELECT count(*) FROM owned_perk) AS purchases,")
		TEXT("(SELECT perk_id FROM owned_perk LIMIT 1) AS perk FROM wallet WHERE id='pilot'");
	Session->Read(MoveTemp(Query), [Weak = TWeakObjectPtr<AESQLExpedition>(this)](FESQLResult R)
	{
		if (!Weak.IsValid() || Weak->bDone) return;
		if (!R.IsSuccess() || R.Rows.Num() != 1 || R.Rows[0].Num() != 3 || R.Rows[0][0].IntegerValue != 25 ||
			R.Rows[0][1].IntegerValue != 1 || R.Rows[0][2].TextValue != TEXT("pathfinder"))
			return Weak->Finish(TEXT("Balance or unlocked perk mismatch"));
		Weak->Credits = R.Rows[0][0].IntegerValue;
		if (Weak->bRestoring) return Weak->Finish();
		Weak->Session->CopyTo(Weak->SavePath, [Weak](FESQLResult Written)
		{
			if (Weak.IsValid()) Weak->Finish(Written.IsSuccess() ? FString() : TEXT("Snapshot failed. ") + Written.Message);
		});
	});
}

void AESQLExpedition::Finish(const FString& Failure)
{
	if (bDone) return;
	bDone = true;
	bReady = false;
	Message = Failure.IsEmpty() ? TEXT("Pathfinder unlocked   /   Game saved") : Failure;
	if (bPlaying) return;
	const TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("passed"), Failure.IsEmpty());
	Report->SetStringField(TEXT("failure"), Failure);
	Report->SetStringField(TEXT("blueprint"), GetClass()->GetPathName());
	Report->SetBoolField(TEXT("restored"), bRestoring);
	Report->SetNumberField(TEXT("compared_reads"), PassedReads);
	Report->SetNumberField(TEXT("credits"), Credits);
	Report->SetNumberField(TEXT("accepted"), Purchases);
	Report->SetNumberField(TEXT("refused"), Refused);
	if (bLive)
	{
		Report->SetNumberField(TEXT("seed"), 41717);
		Report->SetNumberField(TEXT("commands"), Attempt);
		Report->SetNumberField(TEXT("table_calls"), TableCalls);
		Report->SetNumberField(TEXT("row_calls"), RowCalls);
		Report->SetNumberField(TEXT("list_calls"), ListCalls);
		Report->SetNumberField(TEXT("null_fields"), Nulls);
		Report->SetNumberField(TEXT("revision"), Session ? Session->GetRevision() : -1);
		Report->SetNumberField(TEXT("resident_bytes"), Session ? Session->ResidentBytes() : 0);
	}
	TArray<TSharedPtr<FJsonValue>> Output;
	for (const auto& Row : Missions)
	{
		auto Mission = MakeShared<FJsonObject>();
		Mission->SetStringField(TEXT("mission_id"), Row.Values[0].TextValue);
		Mission->SetStringField(TEXT("title"), Row.Values[1].TextValue);
		Mission->SetStringField(TEXT("credits_int64"), LexToString(Row.Values[2].IntegerValue));
		Output.Add(MakeShared<FJsonValueObject>(Mission));
	}
	Report->SetArrayField(TEXT("missions"), Output);
	FString Text;
	const bool bSaved = FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Text)) &&
		FFileHelper::SaveStringToFile(Text, *(Directory / (bLive ? TEXT("Live.json") : bRestoring ? TEXT("Resume.json") : TEXT("Buy.json"))),
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FPlatformMisc::RequestExitWithStatus(false, bSaved && Failure.IsEmpty() ? 0 : 1, TEXT("Expedition verification"));
}

void AESQLExpedition::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bReady && PlayerOwner && PlayerOwner->WasInputKeyJustPressed(EKeys::B)) Buy();
	if (!bDone && !bReady && FPlatformTime::Seconds() > Deadline) Finish(TEXT("Timed out"));
}

void AESQLExpedition::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas) return;
	const float Scale = FMath::Max(0.5f, FMath::Min(Canvas->SizeX / 920.f, Canvas->SizeY / 580.f));
	const float X = Canvas->SizeX * .5f, Y = Canvas->SizeY * .5f;
	const FLinearColor Gold(.98f, .71f, .26f), Mint(.35f, .92f, .76f);
	DrawRect(FLinearColor(.012f,.025f,.048f), 0, 0, Canvas->SizeX, Canvas->SizeY);
	DrawRect(FLinearColor(.03f,.059f,.092f), X-360*Scale, Y-192*Scale, 720*Scale, 384*Scale);
	DrawRect(Mint, X-360*Scale, Y-192*Scale, 720*Scale, 3*Scale);
	auto Label = [&](const FString& Value, float Left, float Top, FLinearColor Color, float Size)
	{
		DrawText(Value, Color, X+Left*Scale, Y+Top*Scale, GEngine->GetMediumFont(), Size*Scale);
	};
	Label(TEXT("EXPEDITION    /    MISSIONS"), -314, -147, Mint, 1.55f);
	Label(LexToString(Credits) + TEXT(" credits"), 174, -147, Gold, 1.55f);
	for (int32 Index = 0; Index < Missions.Num(); ++Index)
	{
		const auto& Row = Missions[Index].Values;
		Label(Row[1].TextValue, -314, Index*58-65, FLinearColor::White, 1.8f);
		Label(TEXT("+") + LexToString(Row[2].IntegerValue), 174, Index*58-65, Gold, 1.8f);
	}
	Label(Message, -314, 106, Mint, 1.25f);
}
