// Copyright Moon Punch Games. All Rights Reserved.

#include "EFFoundationVersion.h"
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
	virtual void ShutdownModule() override { FEFServiceStatusRegistry::Unregister(Reporter); }
};

IMPLEMENT_MODULE(FExtendedAnimationModule, ExtendedAnimation)
