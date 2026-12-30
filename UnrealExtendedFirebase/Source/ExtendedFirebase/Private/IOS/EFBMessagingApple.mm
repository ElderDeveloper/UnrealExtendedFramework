// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Native/EFBMessagingBridge.h"

#if EFB_NATIVE_MESSAGING && PLATFORM_IOS
THIRD_PARTY_INCLUDES_START
#import <FirebaseMessaging/FIRMessaging.h>
THIRD_PARTY_INCLUDES_END

void EFBMessaging::SetAppleToken(const TArray<uint8>& Token)
{
	if (Token.IsEmpty()) return;
	NSData* DeviceToken = [NSData dataWithBytes:Token.GetData() length:Token.Num()];
	dispatch_async(dispatch_get_main_queue(), ^{
		[FIRMessaging messaging].APNSToken = DeviceToken;
	});
}
#endif
