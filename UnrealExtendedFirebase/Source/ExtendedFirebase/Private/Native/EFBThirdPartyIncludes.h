// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

/**
 * Isolated include wrapper for the optional Firebase C++ SDK (§5.10).
 *
 * Never include this header from any Public/ header. Every SDK header include in the plugin
 * must go through this wrapper so engine and Windows platform macros cannot collide with the SDK.
 */

#if WITH_EXTENDEDFIREBASE_SDK

#include "HAL/Platform.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#endif

THIRD_PARTY_INCLUDES_START

#pragma push_macro("check")
#pragma push_macro("verify")
#pragma push_macro("UI")
#pragma push_macro("UpdateResource")
#pragma push_macro("SendMessage")
#pragma push_macro("GetMessage")
#pragma push_macro("CreateDirectory")
#pragma push_macro("DeleteFile")
#pragma push_macro("MoveFile")
#pragma push_macro("CopyFile")
#pragma push_macro("GetObject")
#pragma push_macro("Yield")
#pragma push_macro("MemoryBarrier")
#pragma push_macro("min")
#pragma push_macro("max")

#undef check
#undef verify
#undef UI
#undef UpdateResource
#undef SendMessage
#undef GetMessage
#undef CreateDirectory
#undef DeleteFile
#undef MoveFile
#undef CopyFile
#undef GetObject
#undef Yield
#undef MemoryBarrier
#undef min
#undef max

#include "firebase/app.h"
#include "firebase/future.h"
#include "firebase/util.h"
#include "firebase/variant.h"
#include "firebase/version.h"
#if PLATFORM_ANDROID
#include "google_play_services/availability.h"
#endif

#if WITH_EFB_AUTH
#include "firebase/auth.h"
#endif

#if WITH_EFB_FIRESTORE
#include "firebase/firestore.h"
#endif

#if WITH_EFB_DATABASE
#include "firebase/database.h"
#endif

#if WITH_EFB_STORAGE
#include "firebase/storage.h"
#endif

#if WITH_EFB_FUNCTIONS
#include "firebase/functions.h"
#endif

#if WITH_EFB_REMOTE_CONFIG
#include "firebase/remote_config.h"
#endif

#if WITH_EFB_APP_CHECK
#include "firebase/app_check.h"
#include "firebase/app_check/debug_provider.h"
#if PLATFORM_ANDROID
#include "firebase/app_check/play_integrity_provider.h"
#elif PLATFORM_IOS
#include "firebase/app_check/app_attest_provider.h"
#include "firebase/app_check/device_check_provider.h"
#endif
#endif

#if WITH_EFB_ANALYTICS
#include "firebase/analytics.h"
#endif

#if WITH_EFB_MESSAGING
#include "firebase/messaging.h"
#endif

#if WITH_EFB_INSTALLATIONS
#include "firebase/installations.h"
#endif

#pragma pop_macro("max")
#pragma pop_macro("min")
#pragma pop_macro("MemoryBarrier")
#pragma pop_macro("Yield")
#pragma pop_macro("GetObject")
#pragma pop_macro("CopyFile")
#pragma pop_macro("MoveFile")
#pragma pop_macro("DeleteFile")
#pragma pop_macro("CreateDirectory")
#pragma pop_macro("GetMessage")
#pragma pop_macro("SendMessage")
#pragma pop_macro("UpdateResource")
#pragma pop_macro("UI")
#pragma pop_macro("verify")
#pragma pop_macro("check")

THIRD_PARTY_INCLUDES_END

#if PLATFORM_WINDOWS
#include "Windows/HideWindowsPlatformTypes.h"
#endif

#endif // WITH_EXTENDEDFIREBASE_SDK
