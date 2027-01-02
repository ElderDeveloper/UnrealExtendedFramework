// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseEditorModule.h"

#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedFirebase");

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "EFBAppSubsystem.h"
#include "EFBCookSecurityCheck.h"
#include "EFBEditorDoctor.h"
#include "EFBEditorPanel.h"
#include "EFBLog.h"
#include "EFBSettings.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "IDetailCustomization.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "EFEditorMenu.h"
#include "ToolMenu.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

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
			.SetTooltipText(LOCTEXT("OpenFirebaseDoctorTooltip", "Open the Unreal Extended Firebase Doctor, Config Importer, and Credential Store panel."))
			.SetMenuType(ETabSpawnerMenuType::Hidden);

		FEFEditorMenu::Register(this, TEXT("Firebase"), LOCTEXT("Menu", "Firebase"),
			LOCTEXT("MenuTip", "Configure and diagnose Firebase."),
			FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
			{
				FEFEditorMenu::AddTab(Menu->AddSection(TEXT("Tools")), EFBDoctorTabName);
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

		FEFEditorMenu::Unregister(this);
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(EFBDoctorTabName);
	}

	FEFBCookSecurityCheck::UnregisterCookHook();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FExtendedFirebaseEditorModule, ExtendedFirebaseEditor)
