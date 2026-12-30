// Copyright Moon Punch Games. All Rights Reserved.
// This file is copied into the generated trial host, never the plugin modules.
#include "CoreMinimal.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Platform/EFPlatformCatalog.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaTrialCatalog, "MetaTrial.CatalogFixture",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMetaTrialCatalog::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("MetaTrialCatalog"))) return true;
    if (!TestEqual(TEXT("Only the isolated trial can create this package"),
        FString(FApp::GetProjectName()), FString(TEXT("MetaTrial")))) return false;

    const FString Path = TEXT("/Game/MetaTrialCatalog");
    const FString File = FPackageName::LongPackageNameToFilename(Path, FPackageName::GetAssetPackageExtension());
    if (!TestFalse(TEXT("An existing package must be preserved"), FPaths::FileExists(File) ||
        FPackageName::DoesPackageExist(Path) || FindPackage(nullptr, *Path))) return false;

    UPackage* Package = CreatePackage(*Path);
    if (!TestNotNull(TEXT("Create fixture package"), Package)) return false;
    UEFPlatformCatalog* Catalog = NewObject<UEFPlatformCatalog>(Package, TEXT("MetaTrialCatalog"),
        RF_Public | RF_Standalone);
    auto& Entry = Catalog->Achievements.AddDefaulted_GetRef();
    Entry.Id = TEXT("FirstWin");
    Entry.ProviderIds.Add(TEXT("MetaQuest"), TEXT("WIN_First"));
    FSavePackageArgs Args;
    Args.TopLevelFlags = RF_Public | RF_Standalone;
    return TestTrue(TEXT("Saved a platform catalog for a separate registry scan"),
        UPackage::SavePackage(Package, Catalog, *File, Args) && FPaths::FileExists(File));
}
#endif
