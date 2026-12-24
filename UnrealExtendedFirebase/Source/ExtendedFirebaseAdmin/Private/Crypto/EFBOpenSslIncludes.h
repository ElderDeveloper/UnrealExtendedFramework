// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

// Private OpenSSL include hygiene wrapper (never include from Public/ headers, §9.4).
#if WITH_EFB_ADMIN

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#endif

// Avoid collision between UE's UI macro/namespace and OpenSSL's ui.h types,
// and Windows <wincrypt.h> X509_NAME macro vs OpenSSL's X509_NAME struct.
#ifdef UI
#pragma push_macro("UI")
#undef UI
#define EFB_RESTORE_UI_MACRO 1
#endif
#define UI UI_ST

#ifdef X509_NAME
#pragma push_macro("X509_NAME")
#undef X509_NAME
#define EFB_RESTORE_X509_NAME_MACRO 1
#endif

THIRD_PARTY_INCLUDES_START
#include <openssl/bn.h>
#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/opensslv.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/sha.h>
#include <openssl/x509.h>
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
#include <openssl/core_names.h>
#include <openssl/param_build.h>
#endif
THIRD_PARTY_INCLUDES_END

#undef UI
#ifdef EFB_RESTORE_UI_MACRO
#pragma pop_macro("UI")
#undef EFB_RESTORE_UI_MACRO
#endif

#ifdef EFB_RESTORE_X509_NAME_MACRO
#pragma pop_macro("X509_NAME")
#undef EFB_RESTORE_X509_NAME_MACRO
#endif

#if PLATFORM_WINDOWS
#include "Windows/HideWindowsPlatformTypes.h"
#endif

#endif // WITH_EFB_ADMIN
