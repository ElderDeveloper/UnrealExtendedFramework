// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "UnrealExtendedGAS.h"

#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedGAS");

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "EGASMessages.h"
#include "Messages/EFMessageCatalog.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealExtendedGAS, Log, All);

namespace UnrealExtendedGASConsole
{
	void DumpAbilitySystems(const TArray<FString>& Args, UWorld* World)
	{
		(void)Args;

		if (!World)
		{
			UE_LOG(LogUnrealExtendedGAS, Warning, TEXT("EGAS.DumpAbilitySystems: no world."));
			return;
		}

		int32 DumpedCount = 0;
		for (TActorIterator<AActor> ActorIt(World); ActorIt; ++ActorIt)
		{
			AActor* Actor = *ActorIt;
			UAbilitySystemComponent* AbilitySystemComponent = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Actor);
			if (!AbilitySystemComponent)
			{
				continue;
			}

			FGameplayTagContainer OwnedTags;
			AbilitySystemComponent->GetOwnedGameplayTags(OwnedTags);

			UE_LOG(LogUnrealExtendedGAS, Display, TEXT("[%s] ASC=%s Attributes=%d Tags=%s"),
				*Actor->GetName(),
				*AbilitySystemComponent->GetName(),
				AbilitySystemComponent->GetSpawnedAttributes().Num(),
				*OwnedTags.ToStringSimple());

			++DumpedCount;
		}

		UE_LOG(LogUnrealExtendedGAS, Display, TEXT("EGAS.DumpAbilitySystems: dumped %d ability system component(s)."), DumpedCount);
	}

	FAutoConsoleCommandWithWorldAndArgs DumpAbilitySystemsCommand(
		TEXT("EGAS.DumpAbilitySystems"),
		TEXT("Logs ability system components in the current world."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&DumpAbilitySystems));
}

namespace EGASMessages
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AbilityEnded, "Extended.GAS.AbilityEnded", "An ability ended on the authority.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AbilityGranted, "Extended.GAS.AbilityGranted", "One authoritative ability spec was granted.");
}

class FUnrealExtendedGASModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		EFMessages::Register<FEGASAbilityEndedMessage>(TEXT("Extended.GAS.AbilityEnded"), TEXT("UnrealExtendedGAS"), true);
		EFMessages::Register<FEGASAbilityGrantedMessage>(TEXT("Extended.GAS.AbilityGranted"), TEXT("UnrealExtendedGAS"), true);
	}

	void ShutdownModule() override
	{
		EFMessages::UnregisterOwner(TEXT("UnrealExtendedGAS"));
	}
};

IMPLEMENT_MODULE(FUnrealExtendedGASModule, UnrealExtendedGAS);
