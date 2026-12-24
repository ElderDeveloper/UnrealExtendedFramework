// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseEditorModule.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "EFBAppSubsystem.h"
#include "EFBCookSecurityCheck.h"
#include "EFBEditorDoctor.h"
#include "EFBEditorPanel.h"
#include "EFBLog.h"
#include "EFBSettings.h"
#include "EFFoundationVersion.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "IDetailCustomization.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 4, "UnrealExtendedFirebase");

#define LOCTEXT_NAMESPACE "ExtendedFirebaseEditor"

static const FName EFBDoctorTabName(TEXT("ExtendedFirebaseDoctor"));

static IConsoleObject* EFBEditorDoctorCmd = nullptr;

/** Details customization for UEFBSettings adding quick Firebase Doctor & Config Importer shortcuts (§13). */
class FEFBSettingsDetails final : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance()
	{
		return MakeShared<FEFBSettingsDetails>();
	}

	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override
	{
		IDetailCategoryBuilder& ToolsCategory = DetailBuilder.EditCategory(TEXT("Firebase Tools"), LOCTEXT("FirebaseToolsCat", "Firebase Tools"), ECategoryPriority::Important);
		ToolsCategory.AddCustomRow(LOCTEXT("FirebaseToolsFilter", "Import Firebase Config Doctor Credentials"))
			.NameContent()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("ToolsRowLabel", "Setup & Diagnostics"))
				.Font(IDetailLayoutBuilder::GetDetailFont())
			]
			.ValueContent()
			.MinDesiredWidth(340.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 2.f, 8.f, 2.f)
				[
					SNew(SButton)
					.Text(LOCTEXT("OpenPanelBtn", "Open Firebase Doctor & Config Importer"))
					.OnClicked_Lambda([]() -> FReply
					{
						FGlobalTabmanager::Get()->TryInvokeTab(EFBDoctorTabName);
						return FReply::Handled();
					})
				]
			];
	}
};

static TSharedRef<SDockTab> SpawnEFBDoctorTab(const FSpawnTabArgs&)
{
	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		[
			SNew(SEFBEditorPanel)
		];
}

static void RegisterEFBEditorMenus(void* OwnerToken)
{
	FToolMenuOwnerScoped OwnerScoped(OwnerToken);
	UToolMenu* ToolsMenu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Tools"));
	if (!ToolsMenu)
	{
		return;
	}

	FToolMenuSection& Section = ToolsMenu->FindOrAddSection(TEXT("ExtendedFramework"));
	Section.Label = LOCTEXT("ExtendedFrameworkSection", "Extended Framework");
	Section.AddMenuEntry(
		TEXT("OpenFirebaseDoctor"),
		LOCTEXT("OpenFirebaseDoctorLabel", "Firebase Doctor"),
		LOCTEXT("OpenFirebaseDoctorTooltip", "Open the Unreal Extended Firebase Doctor, Config Importer, and Credential Store panel."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([]()
		{
			FGlobalTabmanager::Get()->TryInvokeTab(EFBDoctorTabName);
		})));
}

void FExtendedFirebaseEditorModule::StartupModule()
{
	FEFBCookSecurityCheck::RegisterCookHook();

	UEFBAppSubsystem::SetEditorDoctorReportProvider([]() -> FString
	{
		return FEFBEditorDoctor::FormatReport(FEFBEditorDoctor::RunAllChecks());
	});

	if (!IsRunningCommandlet())
	{
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(EFBDoctorTabName, FOnSpawnTab::CreateStatic(&SpawnEFBDoctorTab))
			.SetDisplayName(LOCTEXT("EFBDoctorTabTitle", "Firebase Doctor"))
			.SetMenuType(ETabSpawnerMenuType::Hidden);

		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda([this]()
		{
			RegisterEFBEditorMenus(this);
		}));

		if (FModuleManager::Get().IsModuleLoaded(TEXT("PropertyEditor")))
		{
			FPropertyEditorModule& PropertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
			PropertyModule.RegisterCustomClassLayout(
				UEFBSettings::StaticClass()->GetFName(),
				FOnGetDetailCustomizationInstance::CreateStatic(&FEFBSettingsDetails::MakeInstance));
		}
	}

	EFBEditorDoctorCmd = IConsoleManager::Get().RegisterConsoleCommand(
		TEXT("Extended.Firebase.EditorDoctor"),
		TEXT("Runs the UnrealExtendedFirebase Editor Doctor and Cook Security Check, printing the full zero-secret report."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			const FString Report = FEFBEditorDoctor::FormatReport(FEFBEditorDoctor::RunAllChecks());
			UE_LOG(LogExtendedFirebase, Display, TEXT("\n%s"), *Report);
		}),
		ECVF_Default);
}

void FExtendedFirebaseEditorModule::ShutdownModule()
{
	UEFBAppSubsystem::SetEditorDoctorReportProvider(nullptr);

	if (EFBEditorDoctorCmd)
	{
		IConsoleManager::Get().UnregisterConsoleObject(EFBEditorDoctorCmd);
		EFBEditorDoctorCmd = nullptr;
	}

	if (!IsRunningCommandlet())
	{
		if (FModuleManager::Get().IsModuleLoaded(TEXT("PropertyEditor")))
		{
			FPropertyEditorModule& PropertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
			PropertyModule.UnregisterCustomClassLayout(UEFBSettings::StaticClass()->GetFName());
		}

		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(EFBDoctorTabName);
	}

	FEFBCookSecurityCheck::UnregisterCookHook();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FExtendedFirebaseEditorModule, ExtendedFirebaseEditor)
