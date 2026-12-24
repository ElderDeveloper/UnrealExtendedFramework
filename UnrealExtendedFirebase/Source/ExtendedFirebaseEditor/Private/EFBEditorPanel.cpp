// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBEditorPanel.h"

#include "Core/EFBAdminClient.h"
#include "Core/EFBAdminCredentials.h"
#include "Credentials/EFCredentialStore.h"
#include "DesktopPlatformModule.h"
#include "EFBConfigImporter.h"
#include "EFBEditorDoctor.h"
#include "EFBSettings.h"
#include "Framework/Application/SlateApplication.h"
#include "IDesktopPlatform.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Services/EFBAdminServices.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "EFBEditorPanel"

void SEFBEditorPanel::Construct(const FArguments&)
{
	ChildSlot
	[
		SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(12.f)
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("Title", "Unreal Extended Firebase — Doctor, Importer & Local Credentials"))
			]

			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { return FText::FromString(StatusBannerText); })
				.AutoWrapText(true)
			]

			// ── Config Importer & Emulator Project ──
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
				[
					SNew(STextBlock).Text(LOCTEXT("EnvLabel", "Environment:"))
				]
				+ SHorizontalBox::Slot().MaxWidth(160.f).Padding(0.f, 0.f, 8.f, 0.f)
				[
					SAssignNew(EnvironmentNameBox, SEditableTextBox)
					.Text(FText::FromString(TEXT("Dev")))
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 8.f, 0.f)
				[
					SNew(SButton)
					.Text(LOCTEXT("ImportBtn", "Import Firebase Config..."))
					.OnClicked(this, &SEFBEditorPanel::HandleImportConfig)
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 8.f, 0.f)
				[
					SNew(SButton)
					.Text(LOCTEXT("CopyTemplateBtn", "Copy FirebaseProject Template..."))
					.OnClicked(this, &SEFBEditorPanel::HandleCopyEmulatorTemplate)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("DownloadRcBtn", "Download Remote Config Defaults"))
					.OnClicked(this, &SEFBEditorPanel::HandleDownloadRemoteConfigDefaults)
				]
			]

			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f) [ SNew(SSeparator) ]

			// ── Credential Store UI (§13 — never touches .ini or project files) ──
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("CredTitle", "Developer Credential Store (stored encrypted per OS user via FEFCredentialStore; never written to project files):"))
				.AutoWrapText(true)
			]

			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 8.f, 0.f)
				[
					SNew(SButton)
					.Text(LOCTEXT("SaveAdminKeyBtn", "Import Admin Service-Account JSON to Store..."))
					.OnClicked(this, &SEFBEditorPanel::HandleSaveAdminKeyFile)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("ClearAdminKeyBtn", "Clear Admin Key"))
					.OnClicked(this, &SEFBEditorPanel::HandleClearAdminKey)
				]
			]

			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 8.f, 0.f)
				[
					SAssignNew(Ga4SecretBox, SEditableTextBox)
					.HintText(LOCTEXT("Ga4Hint", "GA4 Measurement Protocol API Secret (dev only)"))
					.IsPassword(true)
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
				[
					SNew(SButton)
					.Text(LOCTEXT("SaveGa4Btn", "Save GA4 Secret"))
					.OnClicked(this, &SEFBEditorPanel::HandleSaveGa4Secret)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("ClearGa4Btn", "Clear"))
					.OnClicked(this, &SEFBEditorPanel::HandleClearGa4Secret)
				]
			]

			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 8.f, 0.f)
				[
					SAssignNew(AppCheckDebugTokenBox, SEditableTextBox)
					.HintText(LOCTEXT("AppCheckHint", "App Check Debug Token GUID (dev only)"))
					.IsPassword(true)
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
				[
					SNew(SButton)
					.Text(LOCTEXT("SaveDebugBtn", "Save Debug Token"))
					.OnClicked(this, &SEFBEditorPanel::HandleSaveAppCheckDebugToken)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("ClearDebugBtn", "Clear"))
					.OnClicked(this, &SEFBEditorPanel::HandleClearAppCheckDebugToken)
				]
			]

			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f) [ SNew(SSeparator) ]

			// ── Doctor Output ──
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 8.f, 0.f)
				[
					SNew(SButton)
					.Text(LOCTEXT("RunDoctorBtn", "Run Firebase Doctor & Cook Security Scan"))
					.OnClicked(this, &SEFBEditorPanel::HandleRunDoctor)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("TestConnBtn", "Test Emulators / Admin Connectivity"))
					.OnClicked(this, &SEFBEditorPanel::HandleTestConnectivity)
				]
			]

			+ SVerticalBox::Slot().FillHeight(1.f).MinHeight(260.f).Padding(0.f, 8.f, 0.f, 0.f)
			[
				SAssignNew(DoctorOutputBox, SMultiLineEditableTextBox)
				.IsReadOnly(true)
				.AutoWrapText(true)
			]
		]
	];

	HandleRunDoctor();
}

FString SEFBEditorPanel::ResolveActiveProjectId() const
{
	if (const UEFBSettings* Settings = UEFBSettings::Get())
	{
		const FString EnvName = EnvironmentNameBox.IsValid() ? EnvironmentNameBox->GetText().ToString().TrimStartAndEnd() : FString();
		if (const FEFBAppOptions* Found = Settings->Environments.Find(EnvName))
		{
			if (!Found->ProjectId.IsEmpty())
			{
				return Found->ProjectId;
			}
		}
		const FEFBAppOptions Active = Settings->ResolveAppOptions();
		if (!Active.ProjectId.IsEmpty())
		{
			return Active.ProjectId;
		}
	}
	return TEXT("default");
}

void SEFBEditorPanel::SetStatusBanner(const FString& Text)
{
	StatusBannerText = Text;
}

FReply SEFBEditorPanel::HandleRunDoctor()
{
	const TArray<FEFBDoctorCheck> Checks = FEFBEditorDoctor::RunAllChecks();
	const FString Report = FEFBEditorDoctor::FormatReport(Checks);
	if (DoctorOutputBox.IsValid())
	{
		DoctorOutputBox->SetText(FText::FromString(Report));
	}
	return FReply::Handled();
}

FReply SEFBEditorPanel::HandleTestConnectivity()
{
	SetStatusBanner(TEXT("Testing emulator / Admin connectivity..."));
	TWeakPtr<SEFBEditorPanel> WeakSelf = SharedThis(this);
	FEFBEditorDoctor::RunAsyncConnectivityChecks([WeakSelf](const TArray<FEFBDoctorCheck>& NetChecks)
	{
		TSharedPtr<SEFBEditorPanel> Self = WeakSelf.Pin();
		if (!Self.IsValid()) return;
		const FString NetReport = FEFBEditorDoctor::FormatReport(NetChecks);
		if (Self->DoctorOutputBox.IsValid())
		{
			const FString Existing = Self->DoctorOutputBox->GetText().ToString();
			Self->DoctorOutputBox->SetText(FText::FromString(Existing + TEXT("\n") + NetReport));
		}
		Self->SetStatusBanner(TEXT("Connectivity probe complete."));
	});
	return FReply::Handled();
}

FReply SEFBEditorPanel::HandleDownloadRemoteConfigDefaults()
{
	FEFBError InitErr;
	TSharedPtr<FEFBAdminClient> AdminClient = FEFBAdminClient::CreateFromSettings(InitErr, /*bRegisterStatusReporter=*/false);
	if (!AdminClient.IsValid())
	{
		SetStatusBanner(TEXT("Remote Config download requires Admin credentials: ") + InitErr.ToString());
		return FReply::Handled();
	}

	SetStatusBanner(TEXT("Downloading Remote Config template via Admin SDK..."));
	TWeakPtr<SEFBEditorPanel> WeakSelf = SharedThis(this);
	AdminClient->RemoteConfig().GetTemplate([WeakSelf, AdminClient](const FEFBError& Err, const FEFBRemoteConfigTemplate& Tpl)
	{
		AdminClient->Shutdown();
		TSharedPtr<SEFBEditorPanel> Self = WeakSelf.Pin();
		if (!Self.IsValid()) return;

		if (!Err.IsOk())
		{
			Self->SetStatusBanner(TEXT("Remote Config template download failed: ") + Err.ToString());
			return;
		}

		TMap<FString, FString> Defaults;
		FString ParseErr;
		if (!FEFBConfigImporter::ExtractRemoteConfigDefaultsFromTemplateJson(Tpl.TemplateJson, Defaults, ParseErr))
		{
			Self->SetStatusBanner(TEXT("Remote Config template parse failed: ") + ParseErr);
			return;
		}

		if (const UEFBSettings* Settings = UEFBSettings::Get(); Settings && !Settings->DefaultValuesAsset.IsNull())
		{
			if (UEFBRemoteConfigDefaults* Asset = Settings->DefaultValuesAsset.LoadSynchronous())
			{
				Asset->Modify();
				Asset->Values = Defaults;
				Asset->MarkPackageDirty();
				Self->SetStatusBanner(FString::Printf(TEXT("Updated UEFBRemoteConfigDefaults asset '%s' with %d parameter(s) (version %s). Save the asset to persist."),
					*Asset->GetName(), Defaults.Num(), *Tpl.VersionNumber));
				return;
			}
		}

		const FString FallbackOut = FPaths::ProjectSavedDir() / TEXT("ExtendedFirebase") / TEXT("RemoteConfigDefaults.json");
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(FallbackOut), true);
		FFileHelper::SaveStringToFile(Tpl.TemplateJson, *FallbackOut, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		Self->SetStatusBanner(FString::Printf(TEXT("Downloaded %d Remote Config default(s) to %s. Assign UEFBSettings::DefaultValuesAsset to populate a DataAsset directly."),
			Defaults.Num(), *FallbackOut));
	});
	return FReply::Handled();
}

FReply SEFBEditorPanel::HandleImportConfig()
{
	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
	{
		return FReply::Handled();
	}

	TArray<FString> SelectedFiles;
	const void* ParentHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
	if (DesktopPlatform->OpenFileDialog(
		ParentHandle,
		TEXT("Select google-services.json, GoogleService-Info.plist, or Firebase Web Config JSON"),
		FPaths::ProjectDir(),
		TEXT(""),
		TEXT("Firebase Config (*.json;*.plist)|*.json;*.plist"),
		EFileDialogFlags::None,
		SelectedFiles) && SelectedFiles.Num() > 0)
	{
		const FString EnvName = EnvironmentNameBox.IsValid() ? EnvironmentNameBox->GetText().ToString().TrimStartAndEnd() : TEXT("Dev");
		FString Summary, Error;
		if (FEFBConfigImporter::ImportFileToEnvironment(SelectedFiles[0], EnvName, Summary, Error))
		{
			SetStatusBanner(Summary);
		}
		else
		{
			SetStatusBanner(TEXT("Import failed: ") + Error);
		}
		HandleRunDoctor();
	}
	return FReply::Handled();
}

FReply SEFBEditorPanel::HandleCopyEmulatorTemplate()
{
	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
	{
		return FReply::Handled();
	}

	FString DestFolder;
	const void* ParentHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
	if (DesktopPlatform->OpenDirectoryDialog(ParentHandle, TEXT("Select destination folder for FirebaseProject template"), FPaths::ProjectDir(), DestFolder))
	{
		FString Error;
		if (FEFBConfigImporter::CopyEmulatorProjectTemplate(DestFolder, Error))
		{
			SetStatusBanner(TEXT("Copied FirebaseProject template to ") + DestFolder);
		}
		else
		{
			SetStatusBanner(TEXT("Copy failed: ") + Error);
		}
	}
	return FReply::Handled();
}

FReply SEFBEditorPanel::HandleSaveAdminKeyFile()
{
	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
	{
		return FReply::Handled();
	}

	TArray<FString> SelectedFiles;
	const void* ParentHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
	if (DesktopPlatform->OpenFileDialog(ParentHandle, TEXT("Select Firebase Service Account JSON (never saved in project)"), TEXT(""), TEXT(""), TEXT("Service Account JSON (*.json)|*.json"), EFileDialogFlags::None, SelectedFiles) && SelectedFiles.Num() > 0)
	{
		FString Json;
		if (FFileHelper::LoadFileToString(Json, *SelectedFiles[0]))
		{
			FEFBServiceAccountInfo Parsed;
			FEFBError ParseErr;
			if (!EFBAdminCredentials::ParseServiceAccountJson(Json, Parsed, ParseErr))
			{
				SetStatusBanner(TEXT("Invalid service-account JSON: ") + ParseErr.ToString());
				return FReply::Handled();
			}
			const FString ProjectId = !Parsed.ProjectId.IsEmpty() ? Parsed.ProjectId : ResolveActiveProjectId();
			const bool bOk = FEFCredentialStore::Save(TEXT("UnrealExtendedFirebaseAdmin"), ProjectId, Json);
			SetStatusBanner(bOk
				? FString::Printf(TEXT("Saved Admin service-account JSON to OS credential store for project '%s'."), *ProjectId)
				: TEXT("Failed to save Admin service-account JSON to credential store."));
			HandleRunDoctor();
		}
	}
	return FReply::Handled();
}

FReply SEFBEditorPanel::HandleClearAdminKey()
{
	const FString ProjectId = ResolveActiveProjectId();
	FEFCredentialStore::Delete(TEXT("UnrealExtendedFirebaseAdmin"), ProjectId);
	SetStatusBanner(FString::Printf(TEXT("Cleared Admin key from credential store for project '%s'."), *ProjectId));
	HandleRunDoctor();
	return FReply::Handled();
}

FReply SEFBEditorPanel::HandleSaveGa4Secret()
{
	const FString Secret = Ga4SecretBox.IsValid() ? Ga4SecretBox->GetText().ToString().TrimStartAndEnd() : FString();
	if (Secret.IsEmpty())
	{
		SetStatusBanner(TEXT("Enter a GA4 API secret before saving."));
		return FReply::Handled();
	}
	const FString ProjectId = ResolveActiveProjectId();
	bool bSaved = FEFCredentialStore::Save(TEXT("UnrealExtendedFirebaseAdmin"), TEXT("Ga4Secret.") + ProjectId, Secret);
	if (const UEFBSettings* Settings = UEFBSettings::Get(); Settings && !Settings->Ga4MeasurementId.IsEmpty())
	{
		bSaved = FEFCredentialStore::Save(TEXT("UnrealExtendedFirebaseGa4"), Settings->Ga4MeasurementId, Secret) && bSaved;
	}
	if (bSaved)
	{
		Ga4SecretBox->SetText(FText::GetEmpty());
		SetStatusBanner(FString::Printf(TEXT("Saved GA4 API secret to OS credential store for project '%s'."), *ProjectId));
	}
	else
	{
		SetStatusBanner(TEXT("Failed to save GA4 API secret to OS credential store."));
	}
	HandleRunDoctor();
	return FReply::Handled();
}

FReply SEFBEditorPanel::HandleClearGa4Secret()
{
	const FString ProjectId = ResolveActiveProjectId();
	FEFCredentialStore::Delete(TEXT("UnrealExtendedFirebaseAdmin"), TEXT("Ga4Secret.") + ProjectId);
	if (const UEFBSettings* Settings = UEFBSettings::Get(); Settings && !Settings->Ga4MeasurementId.IsEmpty())
	{
		FEFCredentialStore::Delete(TEXT("UnrealExtendedFirebaseGa4"), Settings->Ga4MeasurementId);
	}
	SetStatusBanner(FString::Printf(TEXT("Cleared GA4 API secret from credential store for project '%s'."), *ProjectId));
	HandleRunDoctor();
	return FReply::Handled();
}

FReply SEFBEditorPanel::HandleSaveAppCheckDebugToken()
{
	const FString Token = AppCheckDebugTokenBox.IsValid() ? AppCheckDebugTokenBox->GetText().ToString().TrimStartAndEnd() : FString();
	if (Token.IsEmpty())
	{
		SetStatusBanner(TEXT("Enter an App Check debug token GUID before saving."));
		return FReply::Handled();
	}
	const FString ProjectId = ResolveActiveProjectId();
	FEFCredentialStore::Save(TEXT("UnrealExtendedFirebaseAdmin"), TEXT("AppCheck.") + ProjectId, Token);
	AppCheckDebugTokenBox->SetText(FText::GetEmpty());
	SetStatusBanner(FString::Printf(TEXT("Saved App Check debug token to OS credential store for project '%s'."), *ProjectId));
	HandleRunDoctor();
	return FReply::Handled();
}

FReply SEFBEditorPanel::HandleClearAppCheckDebugToken()
{
	const FString ProjectId = ResolveActiveProjectId();
	FEFCredentialStore::Delete(TEXT("UnrealExtendedFirebaseAdmin"), TEXT("AppCheck.") + ProjectId);
	SetStatusBanner(FString::Printf(TEXT("Cleared App Check debug token from credential store for project '%s'."), *ProjectId));
	HandleRunDoctor();
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
