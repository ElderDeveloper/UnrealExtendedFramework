// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

enum class EEFBDoctorSeverity : uint8
{
	Ok,
	Info,
	Warning,
	Error
};

struct EXTENDEDFIREBASEEDITOR_API FEFBDoctorCheck
{
	EEFBDoctorSeverity Severity = EEFBDoctorSeverity::Info;
	FString Category;
	FString Message;
};

/**
 * Editor-side diagnostic doctor (§13, §15.5).
 * Produces zero-secret reports suitable for bug reports and the Firebase Doctor panel.
 */
class EXTENDEDFIREBASEEDITOR_API FEFBEditorDoctor
{
public:
	static TArray<FEFBDoctorCheck> RunAllChecks(const FString& ProjectDirOverride = FString());
	static FString FormatReport(const TArray<FEFBDoctorCheck>& Checks);
	static int32 CountBySeverity(const TArray<FEFBDoctorCheck>& Checks, EEFBDoctorSeverity Severity);

	/**
	 * Runs optional asynchronous connectivity probes (emulator ports when bUseEmulators is on,
	 * or Admin OAuth2 token exchange + server Date clock-offset check) and invokes OnDone on the game thread (§13).
	 */
	static void RunAsyncConnectivityChecks(TFunction<void(const TArray<FEFBDoctorCheck>&)> OnDone);
};
