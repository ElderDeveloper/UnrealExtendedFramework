// Copyright Moon Punch Games. All Rights Reserved.

#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageCatalog.h"
#include "EAnimMessages.h"

namespace EAnimMessages
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Started, "Extended.Animation.Started", "A playback has begun in a live slot.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Marker, "Extended.Animation.Marker", "A playback crossed a marker or window boundary.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Terminal, "Extended.Animation.Terminal", "A playback finished or was cancelled.");
}
#endif
#include "EAnimSubsystem.h"
#include "Modules/ModuleManager.h"
#include "Status/EFServiceStatus.h"
#include "UObject/UObjectIterator.h"
#if WITH_EDITOR
#include "Misc/CommandLine.h"
#endif

EF_REQUIRE_FOUNDATION_VERSION(1, 3, "UnrealExtendedAnimation");

class FExtendedAnimationModule final : public IModuleInterface
{
	int32 Reporter = 0;
public:
	virtual void StartupModule() override
	{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		EFMessages::Register<FEAnimMarkerMessage>(TEXT("Extended.Animation.Marker"), TEXT("ExtendedAnimation"));
		EFMessages::Register<FEAnimStartedMessage>(TEXT("Extended.Animation.Started"), TEXT("ExtendedAnimation"));
		EFMessages::Register<FEAnimTerminalMessage>(TEXT("Extended.Animation.Terminal"), TEXT("ExtendedAnimation"));
#endif
#if WITH_EDITOR
		// Commandlets resolve their class before the editor's usual PostEngineInit phase.
		FString Commandlet;
		if (IsRunningCommandlet() && FParse::Value(FCommandLine::Get(),TEXT("-run="),Commandlet) &&
			Commandlet.Equals(TEXT("EAnimStudy"),ESearchCase::IgnoreCase))
		{
			FModuleManager::Get().LoadModule(TEXT("ExtendedAnimationEditor"));
		}
#endif
		Reporter = FEFServiceStatusRegistry::Register(TEXT("Animation"), []
		{
			int32 Banks = 0, Actors = 0, Invalid = 0;
			int64 Bytes = 0;
			for (TObjectIterator<UEAnimMotionBank> It; It; ++It)
			{
				++Banks;
				if (!It->Rig) ++Invalid;
				for (const auto& T : It->Takes)
					Bytes += T.Rotations.Texels.GetAllocatedSize() + T.Translations.Texels.GetAllocatedSize() + T.Scales.Texels.GetAllocatedSize();
			}
			for (TObjectIterator<UEAnimSubsystem> It; It; ++It)
			{
				TArray<FEAnimHandle> Handles;
				It->ListHandles(Handles);
				Actors += Handles.Num();
			}
			FEFServiceStatus Status;
			Status.Service = TEXT("Animation");
			Status.State = Invalid ? EEFServiceState::Degraded : EEFServiceState::Ready;
			Status.Summary = FString::Printf(TEXT("%d banks, %d handles, %lld CPU plane bytes, %d unbound"), Banks, Actors, Bytes, Invalid);
			return Status;
		});
	}
	virtual void ShutdownModule() override
	{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		EFMessages::UnregisterOwner(TEXT("ExtendedAnimation"));
#endif
		FEFServiceStatusRegistry::Unregister(Reporter);
	}
};

IMPLEMENT_MODULE(FExtendedAnimationModule, ExtendedAnimation)
