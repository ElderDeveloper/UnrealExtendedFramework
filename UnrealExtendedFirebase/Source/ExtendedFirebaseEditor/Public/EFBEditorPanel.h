// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class SEditableTextBox;
class SMultiLineEditableTextBox;

/**
 * Firebase Doctor, Config Importer, Credential Store & Emulator Template editor panel (§13).
 * Opened via Extended Framework -> Firebase -> Firebase Doctor.
 */
class SEFBEditorPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEFBEditorPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	FReply HandleRunDoctor();
	FReply HandleTestConnectivity();
	FReply HandleImportConfig();
	FReply HandleCopyEmulatorTemplate();
	FReply HandleDownloadRemoteConfigDefaults();
	FReply HandleSaveAdminKeyFile();
	FReply HandleClearAdminKey();
	FReply HandleSaveGa4Secret();
	FReply HandleClearGa4Secret();
	FReply HandleSaveAppCheckDebugToken();
	FReply HandleClearAppCheckDebugToken();

	FString ResolveActiveProjectId() const;
	void SetStatusBanner(const FString& Text);

	TSharedPtr<SEditableTextBox> EnvironmentNameBox;
	TSharedPtr<SEditableTextBox> Ga4SecretBox;
	TSharedPtr<SEditableTextBox> AppCheckDebugTokenBox;
	TSharedPtr<SMultiLineEditableTextBox> DoctorOutputBox;
	FString StatusBannerText;
};
