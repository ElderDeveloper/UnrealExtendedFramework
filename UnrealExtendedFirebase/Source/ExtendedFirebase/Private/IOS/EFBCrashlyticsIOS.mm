// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Core/EFBCrashlyticsBridge.h"

#if PLATFORM_IOS && WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_CRASHLYTICS

THIRD_PARTY_INCLUDES_START
#import <FirebaseCrashlytics/FIRCrashlytics.h>
#import <FirebaseCrashlytics/FIRExceptionModel.h>
#import <FirebaseCrashlytics/FIRStackFrame.h>
THIRD_PARTY_INCLUDES_END

namespace
{
	NSString* CrashString(const FString& Text)
	{
		NSString* Value = [NSString stringWithUTF8String:TCHAR_TO_UTF8(*Text)];
		return Value ? Value : @"";
	}

	class FIOSCrashlyticsBridge final : public IEFBCrashlyticsBridge
	{
	public:
		bool IsAvailable() const override { return [FIRCrashlytics crashlytics] != nil; }
		bool IsCollectionEnabled() const override { return [[FIRCrashlytics crashlytics] isCrashlyticsCollectionEnabled]; }
		void SetCollectionEnabled(bool bEnabled) override { [[FIRCrashlytics crashlytics] setCrashlyticsCollectionEnabled:bEnabled]; }
		void Log(const FString& Message) override { [[FIRCrashlytics crashlytics] log:CrashString(Message)]; }
		void SetCustomKey(const FString& Key, const FString& Value) override
		{
			[[FIRCrashlytics crashlytics] setCustomValue:CrashString(Value) forKey:CrashString(Key)];
		}
		void SetUserId(const FString& UserId) override { [[FIRCrashlytics crashlytics] setUserID:CrashString(UserId)]; }
		void RecordException(const FString& Name, const FString& Reason, const TArray<FString>& Frames) override
		{
			@autoreleasepool
			{
				FIRExceptionModel* Model = [FIRExceptionModel exceptionModelWithName:CrashString(Name) reason:CrashString(Reason)];
				NSMutableArray<FIRStackFrame*>* Stack = [NSMutableArray arrayWithCapacity:Frames.Num()];
				for (const FString& Frame : Frames)
				{
					[Stack addObject:[FIRStackFrame stackFrameWithSymbol:CrashString(Frame) file:@"" line:0]];
				}
				Model.stackTrace = Stack;
				[[FIRCrashlytics crashlytics] recordExceptionModel:Model];
			}
		}
		bool DidCrashOnPreviousExecution() const override { return [[FIRCrashlytics crashlytics] didCrashDuringPreviousExecution]; }
		void SendUnsentReports() override { [[FIRCrashlytics crashlytics] sendUnsentReports]; }
		void DeleteUnsentReports() override { [[FIRCrashlytics crashlytics] deleteUnsentReports]; }
	};
}

TSharedPtr<IEFBCrashlyticsBridge> EFBCreateMobileCrashlyticsBridge()
{
	return MakeShared<FIOSCrashlyticsBridge>();
}

#endif
