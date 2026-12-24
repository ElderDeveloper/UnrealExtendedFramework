// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBBackendInterfaces.h"
#include "EFBEmulator.h"
#include "EFBServiceCore.h"
#include "EFBTypes.h"

/**
 * Factory functions for the optional native Firebase C++ SDK back ends (§4.3, §4.4).
 * Returns nullptr when WITH_EXTENDEDFIREBASE_SDK == 0 or the corresponding WITH_EFB_* service is compiled out.
 * Contains zero third-party SDK headers so subsystems stay decoupled from the SDK.
 */
namespace EFBNativeBackends
{
	TSharedPtr<IEFBAuthBackend> CreateAuthBackend(const FString& AppName, const FEFBEmulatorConfig& Emulator, const TSharedRef<FEFBServiceCore>& ServiceCore);

	TSharedPtr<IEFBFirestoreBackend> CreateFirestoreBackend(const FString& AppName, const FEFBEmulatorConfig& Emulator, const TSharedRef<FEFBServiceCore>& ServiceCore);

	TSharedPtr<IEFBDatabaseBackend> CreateDatabaseBackend(const FString& AppName, const FString& DatabaseUrl, const FString& ProjectId, const FEFBEmulatorConfig& Emulator, const TSharedRef<FEFBServerClock>& ServerClock, const TSharedRef<FEFBServiceCore>& ServiceCore);

	TSharedPtr<IEFBStorageBackend> CreateStorageBackend(const FString& AppName, const FString& Bucket, const FEFBEmulatorConfig& Emulator, int64 DefaultDownloadMaxBytes, const TSharedRef<FEFBServiceCore>& ServiceCore);

	TSharedPtr<IEFBFunctionsBackend> CreateFunctionsBackend(const FString& AppName, const FString& DefaultRegion, const FEFBEmulatorConfig& Emulator, const TSharedRef<FEFBServiceCore>& ServiceCore);

	TSharedPtr<IEFBRemoteConfigBackend> CreateRemoteConfigBackend(const FString& AppName, const TSharedRef<FEFBServiceCore>& ServiceCore);

	TSharedPtr<IEFBAppCheckBackend> CreateAppCheckBackend(const FString& AppName, const TSharedRef<FEFBServiceCore>& ServiceCore);
}
