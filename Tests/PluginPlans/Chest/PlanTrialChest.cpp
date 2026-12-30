// Copyright Moon Punch Games. All Rights Reserved.
// Installed in the isolated PlanTrial editor module only by validate.py --chest.
#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "ESGSQLFixture.h"
#include "ESaveSettings.h"
#include "ESaveSubsystem.h"
#include "Messages/EFGameplayAction.h"
#include "Messages/EFGameplayTrace.h"
#include "Messages/EFMessageSubsystem.h"
#include "Misc/FileHelper.h"
#include "Platform/EFLocalPlatformProvider.h"
#include "Platform/EFPlatformSubsystem.h"
#include "Testing/EFTestHelpers.h"
#include "UnrealExtendedQuest/EGQuestActionRoutes.h"
#include "UnrealExtendedQuest/EGQuestComponent.h"
#include "UnrealExtendedQuest/EGQuestEdge.h"
#include "UnrealExtendedQuest/EGQuestGraph.h"
#include "UnrealExtendedQuest/EGQuestTracker.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_End.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_Objective.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_Stage.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_Start.h"

namespace PlanTrialChest
{
	static UEGQuestGraph* MakeQuest(FGameplayTag EventTag)
	{
		auto* Graph = NewObject<UEGQuestGraph>();
		Graph->RegenerateGUID();
		Graph->SetDefinitionId(TEXT("Trial.Chest"));
		auto* Start = Graph->ConstructQuestNode<UEGQuestNode_Start>();
		auto* Stage = Graph->ConstructQuestNode<UEGQuestNode_Stage>();
		auto* Objective = Graph->ConstructQuestNode<UEGQuestNode_Objective>();
		auto* End = Graph->ConstructQuestNode<UEGQuestNode_End>();
		for (UEGQuestNode* Node : TArray<UEGQuestNode*>{Start, Stage, Objective, End}) Node->RegenerateGUID();
		auto* Count = NewObject<UEGQuestTracker_EventCount>(Objective);
		Count->ExactEventTag = EventTag;
		Count->RequiredCount = 2; // Keep the objective visible after the first chest.
		Objective->SetTracker(Count);
		Graph->SetNodes({Stage, Objective, End});
		Graph->SetStartNodes({Start});
		Start->SetNodeChildren({FEGQuestEdge(0)});
		Stage->SetNodeChildren({FEGQuestEdge(1)});
		Objective->SetNodeChildren({FEGQuestEdge(2)});
		return Graph;
	}

	struct FTrial
	{
		EFTest::FScopedGameInstance Game;
		FDelegateHandle Observer;
		TArray<FEFGameplayTraceEntry> Rows;
		const FString Slot = TEXT("Trial_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		uint64 Chain = 0;
		bool bRewarded = false;
		bool bSaved = false;
		TOptional<bool> Uploaded;

		~FTrial()
		{
			EFGameplayTrace::OnRecord().Remove(Observer);
			EFGameplayTrace::ClearPlaytest(Game.Get());
		}

		int32 Count(const TCHAR* Stage, EEFTraceOutcome Outcome) const
		{
			int32 Total = 0;
			for (const auto& Row : Rows)
				if (Row.Id == Chain && Row.Stage == Stage && Row.Outcome == Outcome) ++Total;
			return Total;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlanTrialChestTest, "PlanTrial.Chest.SingleReward",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FPlanTrialChestTest::RunTest(const FString&)
{
	using namespace PlanTrialChest;
	const auto State = MakeShared<FTrial>();
	auto& Game = State->Game;
	auto* World = Game.GetWorld();
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	auto* Save = Game.GetSubsystem<UESaveSubsystem>();
	auto* Platform = Game.GetSubsystem<UEFPlatformSubsystem>();
	if (!World || !Bus || !Save || !Platform || UESaveSettings::Get()->bSaveToSteam || UESaveSettings::Get()->bUploadToCloud ||
		Platform->GetProviderName(EEFPlatformFeature::CloudStorage) != UEFLocalPlatformProvider::ProviderName)
	{
		AddError(TEXT("Use the isolated --chest project with its Local cloud provider only."));
		return false;
	}
	World->SetGameInstance(Game.Get());
	// Reuse the Quest runtime module's automation tag. Registering a native
	// tag here would give the editor module its own gameplay tag table.
	const FGameplayTag ChestOpened = FGameplayTag::RequestGameplayTag(TEXT("ExtendedQuest.Test.Action.Step"));
	if (!TestTrue(TEXT("Quest fixture event registered"), ChestOpened.IsValid())) return false;
	auto* Graph = MakeQuest(ChestOpened);
	auto* Routes = NewObject<UEGQuestActionRoutes>();
	auto& Route = Routes->Routes.AddDefaulted_GetRef();
	Route.ActionTag = EFGameplayActions::InteractionCompleted;
	Route.QuestEventTag = ChestOpened;
	Route.Audience = EEGQuestActionAudience::Instigator;
	APlayerState* Players[2];
	UEGQuestComponent* Hosts[2];
	FGuid Runs[2];
	for (int32 Index = 0; Index < 2; ++Index)
	{
		Players[Index] = World->SpawnActor<APlayerState>();
		if (!TestNotNull(TEXT("Player"), Players[Index])) return false;
		Players[Index]->SetPlayerId(Index + 1);
		Hosts[Index] = NewObject<UEGQuestComponent>(Players[Index]);
		Runs[Index] = Hosts[Index]->StartPrivateQuest(Graph).RunId;
		if (!TestTrue(TEXT("Private quest started"), Runs[Index].IsValid())) return false;
		Hosts[Index]->SetGameplayActionRoutes(Routes);
	}

	ESG::Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	// Two authoritative contenders submit against the very same unopened revision before either reply.
	// A stored claim is the recovery record. Process-local trace IDs are never used for gameplay.
	FESGRequest Claims[2];
	auto Results = MakeShared<TArray<FESGResult>>();
	Results->SetNum(2);
	const TWeakPtr<FTrial> Weak = State;
	State->Observer = EFGameplayTrace::OnRecord().AddLambda([Weak](const UGameInstance* Owner, const FEFGameplayTraceEntry& Row)
	{
		const auto Trial = Weak.Pin();
		if (Trial && Owner == Trial->Game.Get()) Trial->Rows.Add(Row);
	});
	EFGameplayTrace::SetPlaytest(Game.Get(), TEXT("ChestTrial"), 1, 1);
	for (int32 Index = 0; Index < 2; ++Index)
	{
		auto& R = Claims[Index];
		R.TraceContext = Game.Get();
		R.Scope = TEXT("chest");
		R.Request = TEXT("claim_once");
		R.Issuer = Index ? TEXT("second") : TEXT("first");
		R.ExpectedRevision = 0;
		R.Input = TEXT(R"({"do":"rule_fact","key":"claimed","value":1})");
		ESG::Submit(DB.Db.ToSharedRef(), R, [Results, Index](FESGResult Result){ (*Results)[Index] = MoveTemp(Result); });
	}
	DB.Drain();
	const int32 Winner = (*Results)[0].bAccepted ? 0 : 1;
	if (!TestTrue(TEXT("Only one claim commits"), (*Results)[Winner].bAccepted &&
		(*Results)[1 - Winner].Reason == TEXT("stale_revision"))) return false;

	// Recover after the claim and before the award, without relying on callback order.
	if (!DB.Reopen()) return false;
	const auto First = DB.Run(Claims[0]);
	const auto Second = DB.Run(Claims[1]);
	if (!TestTrue(TEXT("Reopened receipts select the same winner"), First.bReplay && Second.bReplay &&
		First.bAccepted != Second.bAccepted && First.bAccepted == (Winner == 0))) return false;

	FESGRequest Reward;
	Reward.Scope = TEXT("chest");
	Reward.Issuer = Claims[Winner].Issuer;
	Reward.Request = TEXT("pay_once");
	Reward.ExpectedRevision = 1;
	Reward.Input = FString::Printf(TEXT(R"({"do":[
		{"do":"item_define","item":"gem","max_stack":5},
		{"do":"item_container_add","container":"bag","owner":"%s","slots":4},
		{"do":"loot_roll","roll":"chest_one","seed":42,"entries":[{"id":"gift","chance":1,
		"actions":[{"do":"item_give","item":"gem","to":"bag","stack":"prize","count":1}]}]}]})"), *Reward.Issuer);

	EFGameplayTrace::SetPlaytest(Game.Get(), TEXT("ChestTrial"), 1, 2);
	auto Subscription = Bus->RegisterListener<FEFGameplayAction>(EFGameplayActions::Channel,
		[&](FGameplayTag, const FEFGameplayAction& Event)
		{
			if (Event.Instigator.Get() != Players[Winner] || Event.ActionTag != Route.ActionTag) return;
			State->Chain = EFGameplayTrace::CurrentId();
			ESG::Submit(DB.Db.ToSharedRef(), Reward, [Weak](FESGResult Result)
			{
				const auto Trial = Weak.Pin();
				if (!Trial || !Result.bAccepted || Result.bReplay) return;
				Trial->bRewarded = true;
				auto* Storage = Trial->Game.GetSubsystem<UESaveSubsystem>();
				Storage->SetSlotExtra(TEXT("ChestRevision"), LexToString(Result.Revision));
				Storage->SaveSlot(Trial->Slot, [Weak](const FEFResult& Saved)
				{
					const auto Active = Weak.Pin();
					if (!Active) return;
					Active->bSaved = Saved.IsSuccess();
					if (!Active->bSaved) { Active->Uploaded = false; return; }
					auto* Local = Active->Game.GetSubsystem<UEFPlatformSubsystem>();
					if (Local->GetProviderName(EEFPlatformFeature::CloudStorage) != UEFLocalPlatformProvider::ProviderName)
					{
						Active->Uploaded = false;
						return;
					}
					Active->Game.GetSubsystem<UESaveSubsystem>()->UploadSlotToCloud(Active->Slot, [Weak](const FEFResult& Synced)
					{
						if (const auto Done = Weak.Pin()) Done->Uploaded = Synced.IsSuccess();
					});
				});
			});
		});
	FEFGameplayAction Action;
	Action.Instigator = Players[Winner];
	Action.ActionTag = Route.ActionTag;
	Action.PublisherId = TEXT("TrialChest");
	Action.Sequence = 1;
	const bool bPublished = Action.Publish();
	Subscription.Unregister();
	if (!TestTrue(TEXT("Confirmed interaction dispatched"), bPublished && State->Chain != 0)) return false;
	DB.Drain();
	if (!TestTrue(TEXT("First payout committed"), State->bRewarded)) return false;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FEGQuestViewSnapshot View;
		TestTrue(TEXT("Only the winner earned progress"), Hosts[Index]->FindQuestSnapshot(Runs[Index], View) &&
			View.ActiveObjectives.Num() == 1 && View.ActiveObjectives[0].Count == (Index == Winner ? 1 : 0));
	}
	if (!DB.Reopen()) return false;
	{
		const auto Origin = EFGameplayTrace::Capture(Game.Get(), State->Chain);
		EFGameplayTrace::FScope Retry(Origin);
		const auto Again = DB.Run(Reward);
		TestTrue(TEXT("Lost reply replays the committed reward"), Again.bAccepted && Again.bReplay && Again.Events.IsEmpty());
	}
	FESGRequest Count;
	Count.Scope = Reward.Scope;
	Count.Issuer = Reward.Issuer;
	Count.Request = TEXT("inspect");
	Count.Input = TEXT(R"({"do":"item_count","from":"bag"})");
	Count.bPreview = true;
	const auto Bag = DB.Run(Count);
	TestTrue(TEXT("One item after reopening and retrying"), Bag.bAccepted && ESG::Int(*ESG::Parse(Bag.Output), TEXT("count")) == 1);
	EFGameplayTrace::SetPlaytest(Game.Get(), TEXT("ChestTrial"), 1, 3);

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Local cloud callback"), [State]() { return State->Uploaded.IsSet(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("Save and local sync completed"), State->bSaved && State->Uploaded.Get(false));
		TestTrue(TEXT("Single chain across asynchronous boundaries"),
			State->Count(TEXT("Quest.Objective"), EEFTraceOutcome::Changed) == 1 &&
			State->Count(TEXT("SQL.Reward"), EEFTraceOutcome::Changed) == 1 &&
			State->Count(TEXT("SQL.Inventory"), EEFTraceOutcome::Changed) >= 1 &&
			State->Count(TEXT("SQL.Result"), EEFTraceOutcome::Duplicate) == 1 &&
			State->Count(TEXT("Save.Local"), EEFTraceOutcome::Changed) == 1 &&
			State->Count(TEXT("Cloud.Result"), EEFTraceOutcome::Changed) == 1);
		for (const auto& Row : State->Rows)
			if (Row.Id == State->Chain) TestEqual(TEXT("Originating step"), Row.Step, 2);
		const FString Json = EFGameplayTrace::ToJson(State->Rows, 0);
		TArray<FEFGameplayTraceEntry> Reopened;
		int32 Dropped = 0;
		TestTrue(TEXT("Inspector reopens the complete trial trace"), EFGameplayTrace::FromJson(Json, Reopened, Dropped)
			&& Reopened.Num() == State->Rows.Num() && Dropped == 0);
		TestFalse(TEXT("No slot name or SQL request key"), Json.Contains(State->Slot) || Json.Contains(TEXT("pay_once")));
		const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ChestTrial.json"));
		TestTrue(TEXT("Open the trace in the inspector"), FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
	}));
	return true;
}
#endif
