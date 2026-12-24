// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Motion/EAnimImporter.h"
#include "PackageTools.h"
#include "SkinnedAssetCompiler.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/Linker.h"
#include "UObject/SavePackage.h"

namespace EAnimPreloadTest
{
	struct FReplies
	{
		int32 CancelledCalls = 0;
		int32 SuccessfulCalls = 0;
		bool bCancelled = false;
		bool bLoaded = false;
	};

	class FExercise final : public IAutomationLatentCommand
	{
	public:
		explicit FExercise(FAutomationTestBase* InTest) : Test(InTest) {}

		~FExercise() override
		{
			Game.Reset();
			if (!bMounted) return;
			if (UPackage* Remaining = FindPackage(nullptr, *Path))
			{
				ResetLoaders(Remaining);
				if (auto* Program = FindObject<UEAnimMotionProgram>(Remaining, TEXT("Streamed")))
					Program->ClearFlags(RF_Standalone);
				Remaining->SetDirtyFlag(false);
			}
			FPackageName::UnRegisterMountPoint(Mount, Directory);
			IFileManager::Get().Delete(*File);
			IFileManager::Get().DeleteDirectory(*Directory);
		}

		bool Update() override
		{
			if (!bMounted)
			{
				const FString Id = TEXT("AnimationPreload") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
				Mount = TEXT("/") + Id + TEXT("/");
				Directory = FPaths::Combine(FPlatformProcess::UserTempDir(), Id) + TEXT("/");
				Path = Mount + TEXT("Streamed");
				File = Directory + TEXT("Streamed.uasset");
				if (!Test->TestTrue(TEXT("Create isolated fixture folder"), IFileManager::Get().MakeDirectory(*Directory, true))) return true;
				FPackageName::RegisterMountPoint(Mount, Directory);
				bMounted = true;
				bSaved = SaveProgram();
				// Validators may inspect a newly saved package on the next editor tick.
				NextFrame = GFrameCounter + 3;
				return false;
			}
			if (GFrameCounter < NextFrame) return false;
			if (!bSaved) return true;

			if (!Game)
			{
				if (!Unload()) return true;
				Game = MakeUnique<EFTest::FScopedGameInstance>();
				Runtime = Game->GetWorld()->GetSubsystem<UEAnimSubsystem>();
				if (!Test->TestNotNull(TEXT("Animation world"), Runtime.Get())) return true;
				const TSoftObjectPtr<UEAnimMotionProgram> Asset{FSoftObjectPath(Path + TEXT(".Streamed"))};
				if (!Test->TestFalse(TEXT("Cold request cannot use the inline path"), Asset.IsValid())) return true;
				const auto Counters = Replies;
				Cancelled = Runtime->Preload(Asset, [Counters](const FEFResult& Result)
				{
					++Counters->CancelledCalls;
					Counters->bCancelled = Result.IsCancelled();
				});
				Test->TestEqual(TEXT("Preload still pending"), Replies->CancelledCalls, 0);
				Kept = Runtime->Preload(Asset, [Counters](const FEFResult& Result)
				{
					++Counters->SuccessfulCalls;
					Counters->bLoaded = Result.IsSuccess();
				});
				Test->TestTrue(TEXT("Cancel first request during shared read"), Runtime->CancelPreload(Cancelled));
				Test->TestFalse(TEXT("Cannot cancel twice"), Runtime->CancelPreload(Cancelled));
				Deadline = FPlatformTime::Seconds() + 20.0;
				return false;
			}

			if (!bReleased)
			{
				if (!Replies->SuccessfulCalls && FPlatformTime::Seconds() < Deadline) return false;
				if (!Test->TestTrue(TEXT("Second preload succeeded"), Replies->bLoaded)) return true;
				auto* Program = Runtime->Loaded(Kept);
				if (!Test->TestNotNull(TEXT("Loaded program held by request"), Program)) return true;
				Test->TestTrue(TEXT("Baked data survived package reload"), Program->Validate().IsSuccess() &&
					Program->Bank->Takes[0].DerivedKey == ExpectedKey);
				Test->TestNull(TEXT("Cancelled request cannot publish"), Runtime->Loaded(Cancelled));
				Test->TestTrue(TEXT("Release completed asset"), Runtime->CancelPreload(Kept));
				Test->TestNull(TEXT("Strong hold removed"), Runtime->Loaded(Kept));
				bReleased = true;
				NextFrame = GFrameCounter + 3;
				return false;
			}

			Game.Reset();
			Unload();
			Test->TestTrue(TEXT("Cancelled caller received cancellation"), Replies->bCancelled);
			Test->TestEqual(TEXT("One cancellation reply through teardown"), Replies->CancelledCalls, 1);
			Test->TestEqual(TEXT("One success reply through teardown"), Replies->SuccessfulCalls, 1);
			return true;
		}

	private:
		bool SaveProgram()
		{
			const FString Folder = TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/");
			TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr, *(Folder + TEXT("TutorialTPP.TutorialTPP"))));
			TStrongObjectPtr<UAnimSequence> Clip(LoadObject<UAnimSequence>(nullptr, *(Folder + TEXT("Tutorial_Idle.Tutorial_Idle"))));
			if (!Test->TestTrue(TEXT("Load engine reference sources"), Mesh.IsValid() && Clip.IsValid())) return false;
			USkinnedAsset* Meshes[] = { Mesh.Get() };
			FSkinnedAssetCompilingManager::Get().FinishCompilation(Meshes);
			UPackage* Package = CreatePackage(*Path);
			auto* Program = NewObject<UEAnimMotionProgram>(Package, TEXT("Streamed"), RF_Public | RF_Standalone);
			auto* Rig = NewObject<UEAnimRigBinding>(Program, TEXT("Skeleton"));
			auto* Bank = NewObject<UEAnimMotionBank>(Program, TEXT("Takes"));
			Rig->SourceMesh = Mesh.Get();
			Bank->Rig = Rig;
			Program->Bank = Bank;
			auto& Take = Bank->Takes.AddDefaulted_GetRef();
			Take.Id = TEXT("idle");
			Take.Source = Clip.Get();
			FString Error;
			if (!FEAnimImporter::Reimport(*Rig, Error) || !FEAnimImporter::Reimport(*Bank, Error))
			{
				Test->AddError(Error);
				return false;
			}
			ExpectedKey = Bank->Takes[0].DerivedKey;
			if (!Test->TestTrue(TEXT("Compile imported program"), Program->PopulateFromBank() && Program->Validate().IsSuccess())) return false;
			FSavePackageArgs Args;
			Args.TopLevelFlags = RF_Public | RF_Standalone;
			Args.SaveFlags = SAVE_NoError;
			return Test->TestTrue(TEXT("Save imported program"), UPackage::SavePackage(Package, Program, *File, Args));
		}

		bool Unload()
		{
			UPackage* Package = FindPackage(nullptr, *Path);
			if (!Package) return true;
			UPackageTools::FUnloadPackageParams Params(TArray<UPackage*>{Package});
			// Scope the unload to the test package and leave the user's undo history alone.
			Params.bResetTransBuffer = false;
			UPackageTools::UnloadPackages(Params);
			const auto* Remaining = FindObject<UEAnimMotionProgram>(nullptr, *(Path + TEXT(".Streamed")));
			if (!Remaining) return true;
			Test->AddError(TEXT("Could not unload temporary program. ") + Params.OutErrorMessage.ToString());
			return false;
		}

		FAutomationTestBase* Test;
		TUniquePtr<EFTest::FScopedGameInstance> Game;
		TWeakObjectPtr<UEAnimSubsystem> Runtime;
		TSharedRef<FReplies> Replies = MakeShared<FReplies>();
		FString Mount, Directory, Path, File, ExpectedKey;
		int64 Cancelled = 0;
		int64 Kept = 0;
		uint64 NextFrame = 0;
		double Deadline = 0;
		bool bMounted = false;
		bool bSaved = false;
		bool bReleased = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimPreloadTest, "UnrealExtendedAnimation.Editor.PreloadCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimPreloadTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(EAnimPreloadTest::FExercise(this));
	return true;
}

#endif
