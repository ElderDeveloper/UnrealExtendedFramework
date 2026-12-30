// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "NativeGameplayTags.h"
#include "InputCoreTypes.h"
#include "UObject/UnrealType.h"
#include "UnrealExtendedGameplay/InteractionSystem/EGInteractionProviderComponent.h"
#include "UnrealExtendedGameplay/InteractionSystem/EGInteractionSystemComponent.h"
#include "UnrealExtendedGameplay/InteractionSystem/Interactions/EGInteraction_Hold.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGTestInteraction, "ExtendedGameplay.Test.Interaction");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGTestOriginalInput, "ExtendedGameplay.Test.OriginalInput");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGTestUpdatedInput, "ExtendedGameplay.Test.UpdatedInput");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGInteractionRegressionTest,
	"UnrealExtendedGameplay.InteractionSystem.Regression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGInteractionRegressionTest::RunTest(const FString& Parameters)
{
	const UWorld::InitializationValues WorldOptions = UWorld::InitializationValues()
		.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(true)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false)
		.SetTransactional(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr,
		true, ERHIFeatureLevel::Num, &WorldOptions);
	if (!TestNotNull(TEXT("Test world"), World))
	{
		return false;
	}

	// Destroying the sight blocker during the test needs a registered world.
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	AActor* Interactor = World->SpawnActor<AActor>();
	UEGInteractionSystemComponent* System = NewObject<UEGInteractionSystemComponent>(Interactor);
	Interactor->AddInstanceComponent(System);
	System->RegisterComponent();

	const auto MakeBox = [World](const FVector& Location, float Extent)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
		Actor->SetRootComponent(Box);
		Actor->AddInstanceComponent(Box);
		Box->SetBoxExtent(FVector(Extent));
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Box->RegisterComponent();
		Actor->SetActorLocation(Location);
		return Box;
	};
	UBoxComponent* TargetBox = MakeBox(FVector(150, 0, 0), 25);
	AActor* Target = TargetBox->GetOwner();
	UEGInteractionProviderComponent* Provider = NewObject<UEGInteractionProviderComponent>(Target);
	Target->AddInstanceComponent(Provider);
	Provider->RegisterComponent();

	FInstancedStruct Definition;
	Definition.InitializeAs<FEGInteractionDef_Hold>();
	FEGInteractionDef_Hold& HoldDefinition = Definition.GetMutable<FEGInteractionDef_Hold>();
	HoldDefinition.Id = TAG_EGTestInteraction;
	HoldDefinition.InputTag = TAG_EGTestOriginalInput;
	HoldDefinition.InteractionClass = UEGInteraction_Hold::StaticClass();
	HoldDefinition.HoldTime = 10.0f;
	const int32 Revision = Provider->GetDefinitionsRevision();
	Provider->AddDefinition(Definition);
	TestTrue(TEXT("Adding a definition bumps its revision"), Provider->GetDefinitionsRevision() > Revision);
	const FProperty* DefinitionsProperty = FindFProperty<FProperty>(Provider->GetClass(), TEXT("Definitions"));
	TestTrue(TEXT("Blueprint cannot bypass definition mutation functions"),
		DefinitionsProperty && DefinitionsProperty->HasAnyPropertyFlags(CPF_BlueprintReadOnly));

	System->bRequiresLineOfSight = false;
	FHitResult ServerHit;
	FInstancedStruct ServerDefinition;
	const FHitResult ForgedHit(Target, TargetBox, FVector(999, 20, 0), FVector::UpVector);
	TestTrue(TEXT("Valid aim still resolves when the client reports a forged distance"),
		System->ValidateServerRequest(Provider, TAG_EGTestInteraction, ForgedHit, TargetBox, ServerHit, ServerDefinition));
	TestTrue(TEXT("Authority hit is on the actual target collision"),
		ServerHit.GetComponent() == TargetBox && FMath::IsNearlyEqual(ServerHit.ImpactPoint.X, 125.0, 0.1));
	TestFalse(TEXT("Client impact point is not forwarded"), ServerHit.ImpactPoint.Equals(ForgedHit.ImpactPoint));

	const FHitResult Miss(Target, TargetBox, FVector(150, 500, 0), FVector::UpVector);
	TestFalse(TEXT("Sideways forged aim is rejected without occlusion checks"),
		System->ValidateServerRequest(Provider, TAG_EGTestInteraction, Miss, TargetBox, ServerHit, ServerDefinition));
	Target->SetActorLocation(FVector(-150, 0, 0));
	const FHitResult Behind(Target, TargetBox, FVector(-125, 0, 0), FVector::UpVector);
	TestFalse(TEXT("A real target behind the interactor is rejected"),
		System->ValidateServerRequest(Provider, TAG_EGTestInteraction, Behind, TargetBox, ServerHit, ServerDefinition));
	Target->SetActorLocation(FVector(150, 0, 0));

	UBoxComponent* Blocker = MakeBox(FVector(75, 0, 0), 10);
	const FHitResult ValidHit(Target, TargetBox, FVector(125, 0, 0), FVector::UpVector);
	TestTrue(TEXT("Occlusion disabled permits a target behind a blocker"),
		System->ValidateServerRequest(Provider, TAG_EGTestInteraction, ValidHit, TargetBox, ServerHit, ServerDefinition));
	System->bRequiresLineOfSight = true;
	TestFalse(TEXT("Occlusion enabled rejects the same blocked target"),
		System->ValidateServerRequest(Provider, TAG_EGTestInteraction, ValidHit, TargetBox, ServerHit, ServerDefinition));
	Blocker->GetOwner()->Destroy();
	TestTrue(TEXT("Unobstructed target is accepted with occlusion enabled"),
		System->ValidateServerRequest(Provider, TAG_EGTestInteraction, ValidHit, TargetBox, ServerHit, ServerDefinition));

	FEGInteractionSpec Spec;
	Spec.Handle = 1;
	Spec.Id = TAG_EGTestInteraction;
	Spec.Provider = Provider;
	Spec.Definition = Definition;
	UEGInteraction_Hold* Hold = NewObject<UEGInteraction_Hold>(System);
	Hold->bSendProviderEvents = false;
	Hold->InitInteraction(System, Spec);
	Hold->BeginActivation(1, false);
	TestTrue(TEXT("Hold is active before definition edit"), Hold->IsActive());
	Definition.GetMutable<FEGInteractionDef_Hold>().InputTag = TAG_EGTestUpdatedInput;
	Hold->UpdateSpecDefinition(Definition);
	System->ReleaseSlot(TAG_EGTestOriginalInput);
	TestFalse(TEXT("Original input release cancels hold after definition edit"), Hold->IsActive());
	TestFalse(TEXT("Cancellation releases the target claim"), Provider->IsClaimed(TAG_EGTestInteraction));

	Hold->UpdateSpecDefinition(Spec.Definition);
	Hold->BeginServerPending(2);
	Hold->UpdateSpecDefinition(Definition);
	TestTrue(TEXT("Pending request also retains its original input slot"),
		Hold->GetActivationInputTag() == TAG_EGTestOriginalInput);
	Hold->HandleRevoked();

	// Emulate a server-side veto without calling the setter (which cancels immediately).
	System->bWantsLocalTick = false;
	Hold->BeginActivation(3, false);
	TestTrue(TEXT("Remote hold owns a claim"), Provider->IsClaimed(TAG_EGTestInteraction));
	System->bInteractionBlocked = true;
	System->TickComponent(11.f, LEVELTICK_All, &System->PrimaryComponentTick);
	TestFalse(TEXT("Veto beats completion in the same frame"), Hold->IsActive() || Hold->HasHoldCompleted());
	TestFalse(TEXT("Veto releases the provider"), Provider->IsClaimed(TAG_EGTestInteraction));
	System->bInteractionBlocked = false;

	Hold->BeginActivation(4, false);
	UEGInteraction_Hold* Pending = NewObject<UEGInteraction_Hold>(System);
	Pending->InitInteraction(System, Spec);
	Pending->BeginServerPending(5);
	System->PendingActivations.Add(5, Pending);
	System->ResetControllerInteractions();
	TestFalse(TEXT("Controller loss releases the active claim"), Hold->IsActive() || Provider->IsClaimed(TAG_EGTestInteraction));
	TestTrue(TEXT("Revoked pending request is forgotten"), System->PendingActivations.IsEmpty() && !Pending->IsServerPending());
	Hold->BeginActivation(5, false);
	System->ClientInteractionEnded_Implementation(5, true);
	TestTrue(TEXT("Stale end cannot cancel the new hold"), Hold->IsActive());
	Hold->CancelInteraction();

	System->PendingActivations.Add(6, Hold);
	System->StartingPredictions.Add(6);
	Hold->BeginActivation(6, true);
	Hold->CancelInteraction();
	System->StartingPredictions.Remove(6);
	TestFalse(TEXT("Synchronous cancellation prevents sending a stale activation"),
		System->PendingActivations.Contains(6) || Hold->IsServerPending());

	FEFInputPromptEntry EmptyPrompt;
	EmptyPrompt.Keys.Add(EKeys::E);
	TestFalse(TEXT("Unbound slot has no prompt"), System->GetSlotInputPrompt(TAG_EGTestOriginalInput, nullptr, EmptyPrompt));
	TestTrue(TEXT("Old key is not reused"), EmptyPrompt.Keys.IsEmpty());

	TargetBox->SetRenderCustomDepth(true);
	TargetBox->SetCustomDepthStencilValue(17);
	Provider->NotifyFocus(true, TargetBox);
	TestEqual(TEXT("Focus applies its stencil"), TargetBox->CustomDepthStencilValue, Provider->HighlightStencilValue);
	Provider->bHighlightOnFocus = false;
	Provider->NotifyFocus(false, TargetBox);
	TestTrue(TEXT("Blur restores preexisting custom depth after option is disabled"), bool(TargetBox->bRenderCustomDepth));
	TestEqual(TEXT("Blur restores preexisting stencil after option is disabled"), TargetBox->CustomDepthStencilValue, 17);

	// Intent mode. The interactor sits at the origin looking down +X; the first target leaves the stage.
	Target->SetActorLocation(FVector(0, 0, -5000));
	constexpr ECollisionChannel AssistTestChannel = ECC_GameTraceChannel18;
	System->TraceMode = EEGInteractionSystemTraceMode::Intent;
	System->AssistChannel = AssistTestChannel;
	System->InteractionRange = 300.0f;
	System->AssistAngle = 6.0f;
	System->AssistMinRadius = 20.0f;
	System->AssistStickiness = 0.25f;
	System->AssistReleaseScale = 1.5f;
	System->AssistDistanceWeight = 0.35f;
	System->bRequiresLineOfSight = true;

	const FVector Eye = FVector::ZeroVector;
	const FVector Ahead = FVector::ForwardVector;
	float Score = 0.0f;
	TestTrue(TEXT("Assist: a target on the crosshair is in"), System->ScoreAssistCandidate(Eye, Ahead, FVector(200, 0, 0), 10.0f, false, Score));
	TestTrue(TEXT("Assist: a centred target scores by distance alone"), FMath::IsNearlyEqual(Score, 0.35f * 200.0f / 300.0f, 0.001f));
	const double EdgeOffset = FMath::DegreesToRadians(FMath::RadiansToDegrees(FMath::Asin(20.0 / 200.0)) + 8.0);
	const FVector Wide(200.0 * FMath::Cos(EdgeOffset), 200.0 * FMath::Sin(EdgeOffset), 0.0);
	TestFalse(TEXT("Assist: an edge 8 degrees off is outside the 6 degree cone"), System->ScoreAssistCandidate(Eye, Ahead, Wide, 10.0f, false, Score));
	TestTrue(TEXT("Assist: the focused target holds inside the 9 degree release cone"), System->ScoreAssistCandidate(Eye, Ahead, Wide, 10.0f, true, Score));
	float Unfocused = 0.0f;
	float Focused = 0.0f;
	System->ScoreAssistCandidate(Eye, Ahead, FVector(200, 40, 0), 10.0f, false, Unfocused);
	System->ScoreAssistCandidate(Eye, Ahead, FVector(200, 40, 0), 10.0f, true, Focused);
	TestTrue(TEXT("Assist: the focused target is forgiven its stickiness"), FMath::IsNearlyEqual(Unfocused - Focused, 0.25f, 0.001f));
	TestFalse(TEXT("Assist: a target behind the eye is out"), System->ScoreAssistCandidate(Eye, Ahead, FVector(-100, 0, 0), 10.0f, false, Score));
	TestFalse(TEXT("Assist: a target beyond range is out"), System->ScoreAssistCandidate(Eye, Ahead, FVector(400, 0, 0), 10.0f, false, Score));

	const auto MakeTarget = [&MakeBox, &Spec](const FVector& Location, float Extent, bool bAssisted)
	{
		UBoxComponent* Box = MakeBox(Location, Extent);
		Box->SetCollisionResponseToChannel(ECC_GameTraceChannel18, bAssisted ? ECR_Overlap : ECR_Ignore);
		AActor* Owner = Box->GetOwner();
		UEGInteractionProviderComponent* NewProvider = NewObject<UEGInteractionProviderComponent>(Owner);
		Owner->AddInstanceComponent(NewProvider);
		NewProvider->RegisterComponent();
		NewProvider->AddDefinition(Spec.Definition);
		return NewProvider;
	};

	UEGInteractionProviderComponent* Cat = MakeTarget(FVector(200, 30, 0), 10.0f, true);
	System->PerformTrace();
	TestTrue(TEXT("Intent: the line misses and the assist tier focuses a target off the crosshair"), System->GetFocusedProvider() == Cat);
	UEGInteractionProviderComponent* Gem = MakeTarget(FVector(200, -8, 0), 5.0f, true);
	System->PerformTrace();
	TestTrue(TEXT("Intent: a target nearer the crosshair beats the sticky focus"), System->GetFocusedProvider() == Gem);
	UEGInteractionProviderComponent* Panel = MakeTarget(FVector(250, 0, 0), 10.0f, false);
	System->PerformTrace();
	TestTrue(TEXT("Intent: a farther exact hit leaves a nearer assisted focus in its cone"), System->GetFocusedProvider() == Gem);
	UEGInteractionProviderComponent* Button = MakeTarget(FVector(100, 0, 0), 10.0f, false);
	System->PerformTrace();
	TestTrue(TEXT("Intent: a nearer exact hit wins"), System->GetFocusedProvider() == Button);
	TestTrue(TEXT("Intent: the panel behind it stays unfocused"), System->GetFocusedProvider() != Panel);

	UEGInteractionProviderComponent* Side = MakeTarget(FVector(188, 68, 0), 10.0f, true);
	UBoxComponent* SideBox = Cast<UBoxComponent>(Side->GetOwner()->GetRootComponent());
	const FHitResult SideHit(Side->GetOwner(), SideBox, FVector(188, 68, 0), -FVector::ForwardVector);
	TestTrue(TEXT("Intent: the server widens its aim allowance for an assisted shape"),
		System->ValidateServerRequest(Side, TAG_EGTestInteraction, SideHit, SideBox, ServerHit, ServerDefinition));
	MakeTarget(FVector(150, 54.25, 0), 8.0f, true);
	TestTrue(TEXT("Intent: the server looks past another assisted shape in front"),
		System->ValidateServerRequest(Side, TAG_EGTestInteraction, SideHit, SideBox, ServerHit, ServerDefinition));
	SideBox->SetCollisionResponseToChannel(AssistTestChannel, ECR_Ignore);
	TestFalse(TEXT("Intent: the same aim is refused for a shape that takes no assist"),
		System->ValidateServerRequest(Side, TAG_EGTestInteraction, SideHit, SideBox, ServerHit, ServerDefinition));

	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	return true;
}

#endif
