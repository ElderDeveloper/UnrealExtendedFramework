// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBAdminSettings.h"

UEFBAdminSettings::UEFBAdminSettings()
{
	// Union of scopes requested by Google's Node and Python Admin SDKs (§9.3).
	OAuthScopes = {
		TEXT("https://www.googleapis.com/auth/cloud-platform"),
		TEXT("https://www.googleapis.com/auth/datastore"),
		TEXT("https://www.googleapis.com/auth/devstorage.read_write"),
		TEXT("https://www.googleapis.com/auth/firebase"),
		TEXT("https://www.googleapis.com/auth/firebase.database"),
		TEXT("https://www.googleapis.com/auth/firebase.messaging"),
		TEXT("https://www.googleapis.com/auth/identitytoolkit"),
		TEXT("https://www.googleapis.com/auth/userinfo.email")
	};
}
