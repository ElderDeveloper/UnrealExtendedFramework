// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaMobileNative.h"
#if PLATFORM_ANDROID && EMETA_ADS && !UE_BUILD_SHIPPING
#include "Android/AndroidApplication.h"
#include "Android/AndroidJNI.h"

namespace EMetaMobile
{
    static bool CallTestAds(int64 Ticket, bool bShow, bool bRewarded, const FString& Placement)
    {
        JNIEnv* Env = FAndroidApplication::GetJavaEnv();
        if (!Env || !FJavaWrapper::GameActivityThis || Env->PushLocalFrame(6) != JNI_OK) return false;
        jclass Bridge = FAndroidApplication::FindJavaClass("com/moonpunch/extendedmeta/MetaTestAds");
        jmethodID Method = Bridge ? Env->GetStaticMethodID(Bridge, Ticket ? "submit" : "reset",
            Ticket ? "(Landroid/app/Activity;JZZLjava/lang/String;)V" : "()V") : nullptr;
        if (Method && Ticket)
        {
            FTCHARToUTF16 Text(*Placement);
            Env->CallStaticVoidMethod(Bridge, Method, FJavaWrapper::GameActivityThis, static_cast<jlong>(Ticket),
                static_cast<jboolean>(bShow), static_cast<jboolean>(bRewarded),
                Env->NewString(reinterpret_cast<const jchar*>(Text.Get()), Text.Length()));
        }
        else if (Method) Env->CallStaticVoidMethod(Bridge, Method);
        const bool bOk = Method && !Env->ExceptionCheck();
        if (Env->ExceptionCheck()) Env->ExceptionClear();
        Env->PopLocalFrame(nullptr);
        return bOk;
    }

    bool SubmitTestAd(int64 Ticket, bool bShow, bool bRewarded, const FString& Placement)
    {
        return CallTestAds(Ticket, bShow, bRewarded, Placement);
    }

    void ResetTestAds()
    {
        CallTestAds(0, false, false, {});
    }
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_moonpunch_extendedmeta_MetaTestAds_active(JNIEnv*, jclass, jlong Ticket)
{
    return EMetaMobile::IsLive(Ticket) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL Java_com_moonpunch_extendedmeta_MetaTestAds_result(JNIEnv* Env, jclass, jlong Ticket, jstring Error, jboolean Reward)
{
    // Only short ASCII status codes originate from our test adapter.
    const char* Code = Env->GetStringUTFChars(Error, nullptr);
    FString Status = Code ? FString(UTF8_TO_TCHAR(Code)) : FString(TEXT("TestAdFailed"));
    if (Code) Env->ReleaseStringUTFChars(Error, Code);
    EMetaMobile::Complete(Ticket, MoveTemp(Status), {}, {}, {}, Reward == JNI_TRUE);
}
#endif
