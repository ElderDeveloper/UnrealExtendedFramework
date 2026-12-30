// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Core/EFBCrashlyticsBridge.h"

#if PLATFORM_ANDROID && WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_CRASHLYTICS

#include "Android/AndroidApplication.h"
#include "Android/AndroidJNI.h"
#include "Containers/StringConv.h"
#include "Misc/ScopeExit.h"

namespace
{
	// The matching GameActivity method is compiled only for AndroidCrashlytics builds.
	bool DispatchCrashlytics(const char* Operation, const FString& A = {}, const FString& B = {}, const TArray<FString>& Frames = {})
	{
		JNIEnv* Env = FAndroidApplication::GetJavaEnv();
		const jclass Activity = FJavaWrapper::GameActivityClassID;
		if (!Env || !Activity || Env->ExceptionCheck()) return false;
		if (Env->PushLocalFrame(16) < 0)
		{
			Env->ExceptionClear();
			return false;
		}
		ON_SCOPE_EXIT
		{
			// Never print Java exceptions: their messages can contain user data.
			if (Env->ExceptionCheck()) Env->ExceptionClear();
			Env->PopLocalFrame(nullptr);
		};
		const jmethodID Call = Env->GetStaticMethodID(Activity, "AndroidThunkJava_EFBCrashlytics",
			"(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;[Ljava/lang/String;)Z");
		if (!Call) return false;
		auto MakeString = [Env](const FString& Text)
		{
			const FTCHARToUTF16 Utf16(*Text);
			return Env->NewString(reinterpret_cast<const jchar*>(Utf16.Get()), Utf16.Length());
		};
		jstring Op = Env->NewStringUTF(Operation);
		if (!Op) return false;
		jstring First = MakeString(A);
		if (!First) return false;
		jstring Second = MakeString(B);
		if (!Second) return false;
		jclass StringType = Env->FindClass("java/lang/String");
		if (!StringType) return false;
		jobjectArray Stack = Env->NewObjectArray(Frames.Num(), StringType, nullptr);
		if (!Stack) return false;
		for (int32 Index = 0; Index < Frames.Num(); ++Index)
		{
			jstring Frame = MakeString(Frames[Index]);
			if (!Frame) return false;
			Env->SetObjectArrayElement(Stack, Index, Frame);
			Env->DeleteLocalRef(Frame);
			if (Env->ExceptionCheck()) return false;
		}
		const jboolean Result = Env->CallStaticBooleanMethod(Activity, Call, Op, First, Second, Stack);
		return !Env->ExceptionCheck() && Result == JNI_TRUE;
	}

	class FAndroidCrashlyticsBridge final : public IEFBCrashlyticsBridge
	{
	public:
		bool IsAvailable() const override { return DispatchCrashlytics("available"); }
		bool IsCollectionEnabled() const override { return DispatchCrashlytics("enabled"); }
		void SetCollectionEnabled(bool bEnabled) override { DispatchCrashlytics(bEnabled ? "enable" : "disable"); }
		void Log(const FString& Message) override { DispatchCrashlytics("log", Message); }
		void SetCustomKey(const FString& Key, const FString& Value) override { DispatchCrashlytics("key", Key, Value); }
		void SetUserId(const FString& UserId) override { DispatchCrashlytics("user", UserId); }
		void RecordException(const FString& Name, const FString& Reason, const TArray<FString>& Frames) override
		{
			DispatchCrashlytics("exception", Name, Reason, Frames);
		}
		bool DidCrashOnPreviousExecution() const override { return DispatchCrashlytics("previous"); }
		void SendUnsentReports() override { DispatchCrashlytics("send"); }
		void DeleteUnsentReports() override { DispatchCrashlytics("delete"); }
	};
}

TSharedPtr<IEFBCrashlyticsBridge> EFBCreateMobileCrashlyticsBridge()
{
	return MakeShared<FAndroidCrashlyticsBridge>();
}

#endif
