// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLAttachmentComponent.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLAttachmentTest, "UnrealExtendedSQL.Network.Attachments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLAttachmentTest::RunTest(const FString&)
{
	FESQLProfile Profile;
	Profile.Id = TEXT("attachments");
	Profile.InitialSchema = UESQLAttachmentComponent::AttachmentSchema();
	Profile.Resident.Add({TEXT("sql_attachment_index"), {}});
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Create attachment store"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	ON_SCOPE_EXIT { Session->Close(); };

	const UWorld::InitializationValues Options = UWorld::InitializationValues()
		.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(true)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false);
	auto* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Options);
	if (!TestNotNull(TEXT("Attachment world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Controller = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Owner"), Controller)) return false;
	auto* Component = NewObject<UESQLAttachmentComponent>(Controller);
	Controller->AddInstanceComponent(Component);
	Component->RegisterComponent();
	Component->SetAttachmentSession(Session.ToSharedRef());
	for (const FName Name : {FName(TEXT("UploadAttachment")), FName(TEXT("DownloadAttachment")), FName(TEXT("ClearAttachmentCache"))})
	{
		const auto* Function = Component->FindFunction(Name);
		TestTrue(TEXT("Blueprint callable"), Function && Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	}

	TArray<FESQLAttachmentResult> Results;
	Component->OnAttachmentFinishedNative.AddLambda([&](const FESQLAttachmentResult& Result){ Results.Add(Result); });
	ON_SCOPE_EXIT { Component->OnAttachmentFinishedNative.Clear(); Component->NativePolicy = {}; };
	const auto Await = [&](int64 Request, EESQLAttachmentStatus Status)
	{
		if (!TestTrue(TEXT("Request accepted"), Request > 0)) return false;
		const double End = FPlatformTime::Seconds() + 5;
		while (Results.IsEmpty() && FPlatformTime::Seconds() < End)
		{
			Component->TickComponent(0, LEVELTICK_All, &Component->PrimaryComponentTick);
			Session->Update();
			FPlatformProcess::SleepNoStats(0.001f);
		}
		const bool bMatched = Results.Num() == 1 && Results[0].Request == Request && Results[0].Status == Status;
		if (!bMatched)
			AddError(FString::Printf(TEXT("Request %lld expected %d, received %d callbacks, first status %d"),
				Request, int32(Status), Results.Num(), Results.Num() ? int32(Results[0].Status) : -1));
		return bMatched;
	};

	const FString Key = TEXT("portrait_1");
	// A standalone controller without a net driver or ULocalPlayer is already
	// local on older engines. Newer engines need the designation from GameMode.
	if (!Controller->IsLocalController())
		TestFalse(TEXT("A remote owner cannot start a download"), Component->DownloadAttachment(Key) != 0);
	Controller->SetAsLocalPlayerController();
	TArray<uint8> Payload;
	for (int32 Index = 0; Index < 2 * 8192 + 31; ++Index) Payload.Add(uint8(Index * 13));
	TestEqual(TEXT("Require key"), Component->DownloadAttachment(TEXT("")), int64(0));
	TestEqual(TEXT("Empty upload"), Component->UploadAttachment(Key, 0, {}), int64(0));
	Component->MaxAttachmentBytes = 4096;
	TestEqual(TEXT("Enforce client limit"), Component->UploadAttachment(Key, 0, Payload), int64(0));
	Component->MaxAttachmentBytes = 512 * 1024;
	if (!Await(Component->UploadAttachment(Key, 0, Payload), EESQLAttachmentStatus::Denied)) return false;
	Results.Reset();

	int32 Checks = 0;
	int32 RevokeAt = MAX_int32;
	Component->NativePolicy = [&](APlayerController* Owner, const FString& Id, bool, int64, int32)
	{
		return Controller == Owner && Id == Key && ++Checks < RevokeAt;
	};
	const int64 First = Component->UploadAttachment(Key, 0, Payload);
	TestEqual(TEXT("Only one transfer at once"), Component->DownloadAttachment(Key), int64(0));
	if (!Await(First, EESQLAttachmentStatus::Completed)) return false;
	TestTrue(TEXT("Revision returned only after commit"), Results[0].Revision == 1 && Results[0].Bytes.IsEmpty());
	const auto* Row = Session->FindRow(TEXT("sql_attachment_index"), FESQLKey({FESQLValue::Text(Key)}));
	TestTrue(TEXT("Only metadata replicated"), Row && Row->Num() == 4 && (*Row)[3].IntegerValue == Payload.Num() &&
		!Session->ResidentColumns(TEXT("sql_attachment_data")));
	Results.Reset();

	if (!Await(Component->UploadAttachment(Key, 0, {1}), EESQLAttachmentStatus::Conflict)) return false;
	Results.Reset();
	if (!Await(Component->DownloadAttachment(Key), EESQLAttachmentStatus::Completed)) return false;
	TestTrue(TEXT("All parts survived failed overwrite"), Results[0].Bytes == Payload &&
		Results[0].Revision == 1 && !Results[0].bFromCache);
	Results.Reset();
	if (!Await(Component->DownloadAttachment(Key, 1), EESQLAttachmentStatus::Completed)) return false;
	TestTrue(TEXT("Confirmed cache stamp"), Results[0].bFromCache && Results[0].Bytes == Payload);
	Results.Reset();

	Payload[3] ^= 0xff;
	if (!Await(Component->UploadAttachment(Key, 1, Payload), EESQLAttachmentStatus::Completed)) return false;
	TestEqual(TEXT("Update revision"), Results[0].Revision, int64(2));
	Results.Reset();
	if (!Await(Component->DownloadAttachment(Key, 1), EESQLAttachmentStatus::Unavailable)) return false;
	Results.Reset();

	Checks = 0;
	RevokeAt = 3;
	if (!Await(Component->DownloadAttachment(Key), EESQLAttachmentStatus::Denied)) return false;
	TestTrue(TEXT("Revoke on second part, no partial delivery"), Checks == 3 && Results[0].Bytes.IsEmpty());
	Results.Reset();

	RevokeAt = MAX_int32;
	Component->StartWindow = 0;
	const int64 TimedOut = Component->UploadAttachment(Key, 2, Payload);
	Component->Host.Deadline = 0;
	if (!Await(TimedOut, EESQLAttachmentStatus::TimedOut)) return false;
	Results.Reset();

	const int64 Attempt = Component->UploadAttachment(Key, 2, Payload);
	const TArray<uint8> Part(Payload.GetData(), 8192);
	Component->ServerUploadPart_Implementation(TimedOut, 0, Part);
	TestTrue(TEXT("Ignore stale upload part"), Component->Host.Offset == 0 && Results.IsEmpty());
	Component->ServerUploadPart_Implementation(Attempt, 0, Part);
	Component->ServerUploadPart_Implementation(Attempt, 8192, Part);
	if (!Await(Attempt, EESQLAttachmentStatus::Invalid)) return false;
	Results.Reset();
	if (!Await(Component->DownloadAttachment(Key, 2), EESQLAttachmentStatus::Completed)) return false;
	TestTrue(TEXT("Timeout and premature second part preserved prior value"), Results[0].Bytes == Payload);
	return true;
}

#endif
