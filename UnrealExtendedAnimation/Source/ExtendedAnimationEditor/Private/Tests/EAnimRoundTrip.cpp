// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimRecords.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimPreview.h"
#include "EAnimToolkit.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "UObject/Linker.h"
#include "UObject/LinkerInstancingContext.h"
#include "UObject/SavePackage.h"

// Editor validators resolve package paths on the next editor tick. Keep the test mount live through that tick.
class FEAnimRemoveTestMount final : public IAutomationLatentCommand
{
public:
	FEAnimRemoveTestMount(FString InMount,FString InDirectory)
		: Mount(MoveTemp(InMount)), Directory(MoveTemp(InDirectory)) {}
	virtual ~FEAnimRemoveTestMount() override
	{
		FPackageName::UnRegisterMountPoint(Mount,Directory);
		IFileManager::Get().Delete(*(Directory + TEXT("Layered.uasset")));
		IFileManager::Get().DeleteDirectory(*Directory);
	}
	virtual bool Update() override { return GFrameCounter > StartFrame + 2; }
private:
	FString Mount, Directory;
	uint64 StartFrame = GFrameCounter;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimAssetRoundTrip, "UnrealExtendedAnimation.Editor.AssetRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimAssetRoundTrip::RunTest(const FString& Parameters)
{
	const FString Id = TEXT("AnimationTest") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Mount = TEXT("/") + Id + TEXT("/");
	const FString Directory = FPaths::Combine(FPlatformProcess::UserTempDir(),Id) + TEXT("/");
	const FString Path = Mount + TEXT("Layered");
	const FString File = Directory + TEXT("Layered.uasset");
	if (!IFileManager::Get().MakeDirectory(*Directory,true)) return false;
	FPackageName::RegisterMountPoint(Mount,Directory);
	ADD_LATENT_AUTOMATION_COMMAND(FEAnimRemoveTestMount(Mount,Directory));
	auto* Package = CreatePackage(*Path);
	auto* Program = NewObject<UEAnimMotionProgram>(Package,TEXT("Layered"),RF_Public | RF_Standalone);
	auto* Bank = NewObject<UEAnimMotionBank>(Program,TEXT("Takes"));
	auto* Rig = NewObject<UEAnimRigBinding>(Program,TEXT("Skeleton"));
	FString Error;
	if (!TestTrue(TEXT("Build reference asset"),FEAnimMotion::MakeFixture(*Rig,*Bank,true,Error))) return false;
	Program->Bank = Bank;
	if (!EAnimEditor::FillStarter(*Program)) return false;
	Program->Rules.Reset();
	Program->Groups.AddDefaulted_GetRef().Id = TEXT("upper");
	Program->Groups[0].Entry = TEXT("reach");
	Program->Layers.AddDefaulted_GetRef().Id = TEXT("arm");
	Program->Layers[0].Mask = TEXT("right");
	Program->Masks.AddDefaulted_GetRef().Id = TEXT("right");
	Program->Masks[0].Weights.Add(TEXT("hand_r"),.75f);
	Program->States[1].Group = TEXT("upper");
	Program->States[1].Layer = TEXT("arm");
	FEAnimPreview Before;
	if (!TestTrue(TEXT("Compile layered action"),Before.Compile(Program,NAME_None))) return false;
	Before.Scrub(.55);
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	Args.SaveFlags = SAVE_NoError;
	if (!TestTrue(TEXT("Save layered action"), UPackage::SavePackage(Package,Program,*File,Args))) return false;
	const auto SavedRevision = EAnimEditor::AssetRevision(Program);
	TestTrue(TEXT("Save recorded a persistent revision"),SavedRevision != FDateTime::MinValue());
	if (SavedRevision != FDateTime::MinValue())
	{
		TestTrue(TEXT("Simulate a newer external revision"),IFileManager::Get().SetTimeStamp(*File,SavedRevision + FTimespan::FromMinutes(1)));
		TestTrue(TEXT("Save guard detects a conflicting revision"),EAnimEditor::AssetRevision(Program) != SavedRevision);
		IFileManager::Get().SetTimeStamp(*File,SavedRevision);
	}
	auto* Destination = CreatePackage(*(Mount + TEXT("Readback")));
	FLinkerInstancingContext Context;
	Context.AddPackageMapping(Package->GetFName(),Destination->GetFName());
	auto* Loaded = LoadPackage(Destination,*Path,LOAD_None,nullptr,&Context);
	ON_SCOPE_EXIT
	{
		ResetLoaders(Destination);
		ResetLoaders(Package);
		Program->ClearFlags(RF_Standalone);
		Package->SetDirtyFlag(false);
		Destination->SetDirtyFlag(false);
	};
	if (!TestNotNull(TEXT("Read package"),Loaded)) return false;
	auto* Readback = FindObject<UEAnimMotionProgram>(Loaded,TEXT("Layered"));
	if (!TestNotNull(TEXT("Read asset"),Readback)) return false;
	Readback->ClearFlags(RF_Standalone);
	if (!TestTrue(TEXT("Independent read"),Readback != Program && Readback->Bank != Program->Bank)) return false;
	FEAnimPreview After;
	if (!TestTrue(TEXT("Bind after loading"),After.Compile(Readback,NAME_None))) return false;
	After.Scrub(.55);
	TestTrue(TEXT("Trace after loading"),Before.Player.Trace == After.Player.Trace);
	if (!TestEqual(TEXT("Pose size after loading"),Before.Pose.Num(),After.Pose.Num())) return false;
	for (int32 i = 0; i < After.Pose.Num(); ++i)
		TestTrue(TEXT("Layered output preserved"),Before.Pose[i].Equals(After.Pose[i],.00001));

	// Transfer to a longer right arm. The old indices and derived samples are invalid until rebaked.
	auto* NewBinding = NewObject<UEAnimRigBinding>();
	auto* Alternate = NewObject<UEAnimMotionBank>();
	TArray<TArray<FTransform>> Samples;
	if (!FEAnimMotion::MakeFixture(*NewBinding,*Alternate,true,Error,&Samples)) return false;
	NewBinding->Joints[5].Rest.AddToTranslation(FVector(0,12,0));
	auto* Transfer = DuplicateObject(Readback,GetTransientPackage());
	Transfer->Bank = Alternate;
	TestFalse(TEXT("Reject stale baked rig signature"),After.Compile(Transfer,NAME_None));
	for (int32 i = 0; i < Alternate->Takes.Num(); ++i)
	{
		auto& Take = Alternate->Takes[i];
		const auto Channels = Take.Presence;
		if (!FEAnimMotion::Bake(*NewBinding,Samples[i],Channels,Take.Duration,Take,Error)) { AddError(Error); return false; }
	}
	if (!TestTrue(TEXT("Reopen on new rig after rebake"),After.Compile(Transfer,NAME_None))) return false;
	After.Scrub(.55);
	TestTrue(TEXT("Preserve layered action IDs"),After.Program->States[1].Layer == "arm" &&
		After.Program->Layers[0].Mask == "right" && After.Program->Masks[0].Weights.FindRef("hand_r") == .75f);
	TestTrue(TEXT("Same commands on the new arm"),Before.Player.Trace == After.Player.Trace &&
		!Before.Pose[5].GetLocation().Equals(After.Pose[5].GetLocation()));
	return true;
}
#endif
